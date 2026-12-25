/* audd_http.c — libcurl-backed HTTP transport. */

#include "audd_internal.h"

#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "../vendor/cJSON/cJSON.h"

/* ------------------------------------------------------------------ */

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} buf_t;

static int buf_append(buf_t *b, const void *data, size_t n)
{
    size_t needed = b->len + n + 1;
    if (needed > b->cap) {
        size_t newcap = b->cap == 0 ? 4096 : b->cap;
        while (newcap < needed) newcap *= 2;
        char *p = (char *)audd_realloc(b->data, newcap);
        if (p == NULL) return -1;
        b->data = p;
        b->cap = newcap;
    }
    memcpy(b->data + b->len, data, n);
    b->len += n;
    b->data[b->len] = '\0';
    return 0;
}

static size_t write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    size_t total = size * nmemb;
    buf_t *b = (buf_t *)userdata;
    if (buf_append(b, ptr, total) != 0) {
        return 0; /* libcurl treats short write as error */
    }
    return total;
}

static size_t header_cb(char *buffer, size_t size, size_t nitems, void *userdata)
{
    size_t total = size * nitems;
    char **out_request_id = (char **)userdata;
    /* Look for "X-Request-Id: ..." (case-insensitive). */
    static const char k[] = "X-Request-Id:";
    const size_t klen = sizeof(k) - 1;
    if (total > klen && audd_strncasecmp(buffer, k, klen) == 0) {
        size_t start = klen;
        while (start < total && (buffer[start] == ' ' || buffer[start] == '\t')) ++start;
        size_t end = total;
        while (end > start && (buffer[end-1] == '\r' || buffer[end-1] == '\n' ||
                                buffer[end-1] == ' ' || buffer[end-1] == '\t')) --end;
        if (end > start) {
            char *rid = audd_strndup(buffer + start, end - start);
            if (rid != NULL) {
                audd_free(*out_request_id);
                *out_request_id = rid;
            }
        }
    }
    return total;
}

void audd_http_response_free(audd_http_response_t *r)
{
    if (r == NULL) return;
    audd_realloc_free(r->body); /* grown via audd_realloc (buf_t) */
    audd_free(r->request_id);
    if (r->json) cJSON_Delete(r->json);
    memset(r, 0, sizeof(*r));
}

/* Try to parse `body` as JSON; sets resp->json (may be NULL). */
static void try_parse_json(audd_http_response_t *resp)
{
    if (resp->body == NULL || resp->body_len == 0) return;
    resp->json = cJSON_ParseWithLength(resp->body, resp->body_len);
}

/* Build the User-Agent string for a client. */
static const char *user_agent_for(audd_client_t *client)
{
    return client->user_agent != NULL ? client->user_agent : "audd-c";
}

/* What the transfer progress callback checks: the client's closed flag and,
 * for a longpoll request, the subscription's own flag. */
typedef struct {
    audd_client_t *client;
    volatile int  *cancel; /* may be NULL */
} cancel_ctx_t;

static int cancel_requested(const cancel_ctx_t *c)
{
    if (audd_client_is_closed(c->client)) return 1;
    return c->cancel != NULL && AUDD_FLAG_GET(c->cancel) != 0;
}

/* libcurl calls this at least about once a second during a transfer, also
 * while it waits for the response; a non-zero return aborts the transfer. */
#if LIBCURL_VERSION_NUM >= 0x072000 /* 7.32.0: CURLOPT_XFERINFOFUNCTION */
static int progress_cb(void *userdata, curl_off_t dltotal, curl_off_t dlnow,
                       curl_off_t ultotal, curl_off_t ulnow)
#else
static int progress_cb(void *userdata, double dltotal, double dlnow,
                       double ultotal, double ulnow)
#endif
{
    (void)dltotal; (void)dlnow; (void)ultotal; (void)ulnow;
    return cancel_requested((const cancel_ctx_t *)userdata);
}

/* Configure common options on a curl handle. */
static void apply_common_opts(audd_client_t *client, CURL *eh, long timeout_seconds,
                              buf_t *body, char **request_id_out,
                              cancel_ctx_t *cancel)
{
    curl_easy_setopt(eh, CURLOPT_USERAGENT, user_agent_for(client));
    curl_easy_setopt(eh, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(eh, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(eh, CURLOPT_TIMEOUT, (long)timeout_seconds);
    curl_easy_setopt(eh, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(eh, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(eh, CURLOPT_WRITEDATA, body);
    curl_easy_setopt(eh, CURLOPT_HEADERFUNCTION, header_cb);
    curl_easy_setopt(eh, CURLOPT_HEADERDATA, request_id_out);
    if (client->ca_bundle_path != NULL) {
        curl_easy_setopt(eh, CURLOPT_CAINFO, client->ca_bundle_path);
    }
    curl_easy_setopt(eh, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(eh, CURLOPT_NOPROGRESS, 0L);
#if LIBCURL_VERSION_NUM >= 0x072000
    curl_easy_setopt(eh, CURLOPT_XFERINFOFUNCTION, progress_cb);
    curl_easy_setopt(eh, CURLOPT_XFERINFODATA, cancel);
#else
    curl_easy_setopt(eh, CURLOPT_PROGRESSFUNCTION, progress_cb);
    curl_easy_setopt(eh, CURLOPT_PROGRESSDATA, cancel);
#endif
}

/* The error message for a failed transfer. Never includes the URL. */
static char *transfer_error_message(const cancel_ctx_t *cancel, CURLcode rc)
{
    if (rc == CURLE_ABORTED_BY_CALLBACK && cancel_requested(cancel)) {
        return audd_aprintf("%s", audd_client_is_closed(cancel->client)
                                      ? "audd: client closed"
                                      : "audd: longpoll closed");
    }
    return audd_aprintf("audd: connection error: %s", curl_easy_strerror(rc));
}

#ifdef _WIN32
/* libcurl's own way opens the file in the code page of the system, which has
 * only some of the letters that names of music files are made of. */
static size_t file_read(char *buffer, size_t size, size_t nitems, void *file)
{
    size_t n = fread(buffer, size, nitems, (FILE *)file);
    return n == 0 && ferror((FILE *)file) ? CURL_READFUNC_ABORT : n * size;
}

static int file_seek(void *file, curl_off_t offset, int origin)
{
    return _fseeki64((FILE *)file, offset, origin) == 0 ? CURL_SEEKFUNC_OK : CURL_SEEKFUNC_CANTSEEK;
}

static void file_close(void *file) { fclose((FILE *)file); }

static int attach_file(curl_mimepart *part, const char *path)
{
    curl_off_t size = -1;
    FILE      *file = audd_open_file(path);
    if (file == NULL) return 0;
    if (_fseeki64(file, 0, SEEK_END) == 0) {
        size = (curl_off_t)_ftelli64(file);
        rewind(file);
    }
    if (curl_mime_data_cb(part, size, file_read, size >= 0 ? file_seek : NULL, file_close, file) == CURLE_OK) return 1;
    fclose(file);
    return 0;
}
#else
static int attach_file(curl_mimepart *part, const char *path)
{
    return curl_mime_filedata(part, path) == CURLE_OK;
}
#endif

int audd_failure_is_pre_upload(int curl_code,
                               long long uploaded_body_bytes,
                               long http_status)
{
    switch ((CURLcode)curl_code) {
    /* These can only occur before the transfer starts — the request body
     * was never sent, so a retry cannot double-submit metered work. */
    case CURLE_UNSUPPORTED_PROTOCOL:
    case CURLE_URL_MALFORMAT:
    case CURLE_COULDNT_RESOLVE_PROXY:
    case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_COULDNT_CONNECT:
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_SSL_CIPHER:
    case CURLE_SSL_CACERT_BADFILE:
    case CURLE_INTERFACE_FAILED:
        return 1;
    default:
        /* Ambiguous codes — CURLE_OPERATION_TIMEDOUT in particular can fire
         * either while connecting or while waiting for the response after a
         * completed upload. Classify as pre-upload only when the probes
         * prove nothing was sent: zero request-body bytes handed to the
         * transport and no HTTP status line received. */
        return uploaded_body_bytes == 0 && http_status == 0;
    }
}

/* Probe the easy handle after a failed curl_easy_perform and classify the
 * failure via audd_failure_is_pre_upload. `status` is the already-fetched
 * CURLINFO_RESPONSE_CODE. */
static int perform_failed_before_upload(CURL *eh, CURLcode rc, long status)
{
    long long uploaded = 0;
#if LIBCURL_VERSION_NUM >= 0x073700 /* 7.55.0: CURLINFO_SIZE_UPLOAD_T */
    curl_off_t uploaded_t = 0;
    if (curl_easy_getinfo(eh, CURLINFO_SIZE_UPLOAD_T, &uploaded_t) == CURLE_OK) {
        uploaded = (long long)uploaded_t;
    }
#else
    double uploaded_d = 0.0;
    if (curl_easy_getinfo(eh, CURLINFO_SIZE_UPLOAD, &uploaded_d) == CURLE_OK) {
        uploaded = (long long)uploaded_d;
    }
#endif
    return audd_failure_is_pre_upload((int)rc, uploaded, status);
}

int audd_http_post(audd_client_t *client,
                   const char *url,
                   const audd_http_form_t *form,
                   long timeout_seconds,
                   audd_http_response_t *resp,
                   int *body_was_uploaded)
{
    if (client == NULL || url == NULL || resp == NULL) {
        return -1;
    }
    memset(resp, 0, sizeof(*resp));
    if (body_was_uploaded) *body_was_uploaded = 1; /* assume uploaded; reset on early curl error */

    CURL *eh = curl_easy_init();
    if (eh == NULL) {
        audd_client_set_error(client, "curl_easy_init failed", 0);
        return -1;
    }

    buf_t body = {0};
    char *request_id = NULL;
    cancel_ctx_t cancel = { client, NULL };
    apply_common_opts(client, eh, timeout_seconds, &body, &request_id, &cancel);
    curl_easy_setopt(eh, CURLOPT_URL, url);
    curl_easy_setopt(eh, CURLOPT_POST, 1L);

    /* Always use multipart MIME — AudD endpoints accept it for both
     * recognize uploads and form-only requests (set callback url, etc). */
    curl_mime *mime = curl_mime_init(eh);

    /* Snapshot the token under the client lock so a concurrent
     * audd_client_set_api_token can't free it out from under this request. */
    char *api_token = audd_client_copy_api_token(client);
    if (api_token != NULL) {
        curl_mimepart *part = curl_mime_addpart(mime);
        curl_mime_name(part, "api_token");
        curl_mime_data(part, api_token, CURL_ZERO_TERMINATED);
    }

    /* Form fields. */
    if (form != NULL && form->fields != NULL) {
        for (size_t i = 0; form->fields[i] != NULL && form->fields[i+1] != NULL; i += 2) {
            const char *k = form->fields[i];
            const char *v = form->fields[i+1];
            if (k == NULL || v == NULL) continue;
            curl_mimepart *part = curl_mime_addpart(mime);
            curl_mime_name(part, k);
            curl_mime_data(part, v, CURL_ZERO_TERMINATED);
        }
    }

    /* File part. */
    int attached = 1;
    if (form != NULL && form->file != NULL) {
        curl_mimepart *part = curl_mime_addpart(mime);
        curl_mime_name(part, form->file->name ? form->file->name : "file");
        curl_mime_filename(part, form->file->filename ? form->file->filename : "upload.bin");
        if (form->file->content_type != NULL) {
            curl_mime_type(part, form->file->content_type);
        } else {
            curl_mime_type(part, "application/octet-stream");
        }
        if (form->file->path != NULL) {
            attached = attach_file(part, form->file->path);
        } else {
            curl_mime_data(part, (const char *)form->file->data, form->file->size);
        }
    }
    curl_easy_setopt(eh, CURLOPT_MIMEPOST, mime);
    /* curl_mime_data copied the token bytes into the mime part; the snapshot
     * is no longer needed. */
    audd_free(api_token);

    if (!attached) {
        /* Without its file, the request would be one for an empty recording. */
        if (body_was_uploaded) *body_was_uploaded = 0;
        audd_client_set_error(client, "audd: the file can't be read", 0);
        audd_free(request_id);
        curl_mime_free(mime);
        curl_easy_cleanup(eh);
        return -1;
    }

    CURLcode rc = curl_easy_perform(eh);
    long status = 0;
    curl_easy_getinfo(eh, CURLINFO_RESPONSE_CODE, &status);

    if (rc != CURLE_OK) {
        if (body_was_uploaded) {
            *body_was_uploaded = perform_failed_before_upload(eh, rc, status) ? 0 : 1;
        }
        char *msg = transfer_error_message(&cancel, rc);
        audd_client_set_error(client, msg ? msg : "connection error", 0);
        audd_free(msg);
        audd_realloc_free(body.data);
        audd_free(request_id);
        curl_mime_free(mime);
        curl_easy_cleanup(eh);
        return -1;
    }

    resp->status = status;
    resp->body = body.data;
    resp->body_len = body.len;
    resp->request_id = request_id;
    audd_client_set_request_id(client, request_id);
    try_parse_json(resp);

    curl_mime_free(mime);
    curl_easy_cleanup(eh);
    return 0;
}

int audd_http_get(audd_client_t *client,
                  const char *url,
                  const char **query_kv,
                  long timeout_seconds,
                  audd_http_response_t *resp)
{
    return audd_http_get_ex(client, url, query_kv, timeout_seconds, NULL, resp, NULL, 0);
}

/* Record a GET failure: into the client's last-error state and, when given,
 * into errbuf. */
static void get_failed(audd_client_t *client, const char *msg,
                       char *errbuf, size_t errbuf_len)
{
    audd_client_set_error(client, msg, 0);
    if (errbuf != NULL && errbuf_len > 0) {
        snprintf(errbuf, errbuf_len, "%s", msg);
    }
}

int audd_http_get_ex(audd_client_t *client,
                     const char *url,
                     const char **query_kv,
                     long timeout_seconds,
                     volatile int *cancel_flag,
                     audd_http_response_t *resp,
                     char *errbuf,
                     size_t errbuf_len)
{
    if (errbuf != NULL && errbuf_len > 0) errbuf[0] = '\0';
    if (client == NULL || url == NULL || resp == NULL) return -1;
    memset(resp, 0, sizeof(*resp));

    /* Build URL with query string. */
    char *full_url = NULL;
    if (query_kv != NULL && query_kv[0] != NULL) {
        size_t total = strlen(url) + 1; /* '?' */
        for (size_t i = 0; query_kv[i] != NULL && query_kv[i+1] != NULL; i += 2) {
            total += strlen(query_kv[i]) * 3 + 1 + strlen(query_kv[i+1]) * 3 + 1;
        }
        full_url = (char *)audd_malloc(total + 16);
        if (full_url == NULL) {
            get_failed(client, "audd: out of memory", errbuf, errbuf_len);
            return -1;
        }
        /* One curl handle for all escapes in this build. */
        CURL *esc = curl_easy_init();
        if (esc == NULL) {
            audd_free(full_url);
            get_failed(client, "audd: curl_easy_init failed", errbuf, errbuf_len);
            return -1;
        }
        size_t off = 0;
        memcpy(full_url + off, url, strlen(url));
        off += strlen(url);
        full_url[off++] = (strchr(url, '?') == NULL) ? '?' : '&';
        int first = 1;
        for (size_t i = 0; query_kv[i] != NULL && query_kv[i+1] != NULL; i += 2) {
            char *kk = curl_easy_escape(esc, query_kv[i], 0);
            char *vv = curl_easy_escape(esc, query_kv[i+1], 0);
            if (kk == NULL || vv == NULL) {
                curl_free(kk); curl_free(vv);
                curl_easy_cleanup(esc);
                audd_free(full_url);
                get_failed(client, "audd: curl_easy_escape failed", errbuf, errbuf_len);
                return -1;
            }
            if (!first) full_url[off++] = '&';
            first = 0;
            size_t kl = strlen(kk), vl = strlen(vv);
            memcpy(full_url + off, kk, kl); off += kl;
            full_url[off++] = '=';
            memcpy(full_url + off, vv, vl); off += vl;
            curl_free(kk); curl_free(vv);
        }
        full_url[off] = '\0';
        curl_easy_cleanup(esc);
    } else {
        full_url = audd_strdup(url);
        if (full_url == NULL) {
            get_failed(client, "audd: out of memory", errbuf, errbuf_len);
            return -1;
        }
    }

    CURL *eh = curl_easy_init();
    if (eh == NULL) {
        audd_free(full_url);
        get_failed(client, "audd: curl_easy_init failed", errbuf, errbuf_len);
        return -1;
    }
    buf_t body = {0};
    char *request_id = NULL;
    cancel_ctx_t cancel = { client, cancel_flag };
    apply_common_opts(client, eh, timeout_seconds, &body, &request_id, &cancel);
    curl_easy_setopt(eh, CURLOPT_URL, full_url);
    curl_easy_setopt(eh, CURLOPT_HTTPGET, 1L);

    CURLcode rc = curl_easy_perform(eh);
    long status = 0;
    curl_easy_getinfo(eh, CURLINFO_RESPONSE_CODE, &status);
    if (rc != CURLE_OK) {
        char *msg = transfer_error_message(&cancel, rc);
        get_failed(client, msg ? msg : "audd: connection error", errbuf, errbuf_len);
        audd_free(msg);
        audd_realloc_free(body.data);
        audd_free(request_id);
        audd_free(full_url);
        curl_easy_cleanup(eh);
        return -1;
    }
    resp->status = status;
    resp->body = body.data;
    resp->body_len = body.len;
    resp->request_id = request_id;
    audd_client_set_request_id(client, request_id);
    try_parse_json(resp);

    audd_free(full_url);
    curl_easy_cleanup(eh);
    return 0;
}

/* ------------------------------------------------------------------ *
 * Retry-driven runner.                                                 *
 * ------------------------------------------------------------------ */

/* Longest single sleep inside an interruptible wait, so a close takes effect
 * within this many milliseconds. */
static const long kWaitSliceMs = 50;

int audd_wait_ms(audd_client_t *client, volatile int *cancel, long ms)
{
    for (;;) {
        if (audd_client_is_closed(client)) return 0;
        if (cancel != NULL && AUDD_FLAG_GET(cancel) != 0) return 0;
        if (ms <= 0) return 1;
        long slice = ms < kWaitSliceMs ? ms : kWaitSliceMs;
        audd_sleep_ms(slice);
        ms -= slice;
    }
}

/* Should we retry given (attempt outcome, class)?
 * Returns 1 if retry permitted, 0 otherwise. */
static int should_retry(audd_retry_class_t class, int rc, long status, int body_uploaded)
{
    if (rc == 0) {
        /* Got an HTTP response. */
        if (status < 400) return 0;
        switch (class) {
        case AUDD_RETRY_READ:
            return (status == 408 || status == 429 || status >= 500);
        case AUDD_RETRY_RECOGNITION:
            return (status >= 500);
        case AUDD_RETRY_MUTATING:
            return 0;
        case AUDD_RETRY_NONE:
            return 0;
        }
        return 0;
    }
    /* Connection-class error. */
    switch (class) {
    case AUDD_RETRY_READ:
        return 1;
    case AUDD_RETRY_RECOGNITION:
    case AUDD_RETRY_MUTATING:
        return body_uploaded == 0;
    case AUDD_RETRY_NONE:
        return 0;
    }
    return 0;
}

int audd_retry_do(audd_client_t *client,
                  audd_retry_class_t class,
                  audd_attempt_fn attempt,
                  void *ud,
                  audd_http_response_t *resp)
{
    int max_attempts = client->options.max_attempts > 0 ? client->options.max_attempts : 3;
    long backoff_ms = client->options.backoff_ms > 0 ? client->options.backoff_ms : 500;

    for (int attempt_n = 1; attempt_n <= max_attempts; ++attempt_n) {
        if (audd_client_is_closed(client)) {
            audd_client_set_error(client, "audd: client closed", 0);
            return -1;
        }
        audd_http_response_free(resp);
        int body_uploaded = 1;
        int rc = attempt(client, resp, &body_uploaded, ud);
        if (rc != 0 && audd_client_is_closed(client)) {
            audd_client_set_error(client, "audd: client closed", 0);
            return -1;
        }
        if (attempt_n == max_attempts) return rc;
        if (!should_retry(class, rc, resp->status, body_uploaded)) {
            return rc;
        }
        /* An interrupted wait means the client was closed: the next
         * iteration reports it. */
        (void)audd_wait_ms(client, NULL, backoff_ms * (long)(1 << (attempt_n - 1)));
    }
    return 0;
}
