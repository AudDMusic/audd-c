/* audd_streams.c — stream-management methods + longpoll category derivation. */
#include "audd_internal.h"
#include "audd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../vendor/cJSON/cJSON.h"

struct audd_stream {
    int   radio_id;
    char *url;
    int   stream_running;
    char *longpoll_category;
};

struct audd_stream_list {
    audd_stream_t *items;
    size_t count;
};

/* ---------------- common: POST a stream-management request ---------------- */

typedef struct {
    const char *url;
    const char **fields;       /* NULL-terminated alternating key/value */
    long timeout_seconds;
} streams_post_ctx_t;

static int streams_attempt(audd_client_t *client,
                            audd_http_response_t *resp,
                            int *body_was_uploaded,
                            void *ud)
{
    streams_post_ctx_t *ctx = (streams_post_ctx_t *)ud;
    audd_http_form_t form = {0};
    form.fields = ctx->fields;
    return audd_http_post(client, ctx->url, &form, ctx->timeout_seconds,
                          resp, body_was_uploaded);
}

long audd_streams_timeout(const char *path, long standard_timeout_seconds)
{
    long needed = 0;
    /* The API gives up after 1 minute for plays and after 2 minutes for a report. */
    if (strcmp(path, "/getStreamPlays/") == 0) needed = 90;
    if (strcmp(path, "/getStreamReport/") == 0) needed = 150;
    /* It can take a minute to answer about a custom catalog. For an upload, the
     * time also includes sending the file. */
    if (strcmp(path, "/list/") == 0 || strcmp(path, "/delete/") == 0) needed = 90;
    if (strcmp(path, "/upload/") == 0) needed = 300;
    return needed > standard_timeout_seconds ? needed : standard_timeout_seconds;
}

audd_error_t audd_streams_send(audd_client_t *client,
                               const char *path,
                               const char **fields,
                               audd_retry_class_t class,
                               audd_http_response_t *resp)
{
    char *url = audd_aprintf("%s%s", audd_client_api_base(client), path);
    if (url == NULL) return AUDD_FAIL_MEMORY(client);
    streams_post_ctx_t ctx = {
        url, fields, audd_streams_timeout(path, client->options.standard_timeout_seconds)
    };
    int rc = audd_retry_do(client, class, streams_attempt, &ctx, resp);
    audd_free(url);
    if (rc == 0) return AUDD_OK;
    audd_http_response_free(resp);
    return audd_transport_error(client);
}

audd_error_t audd_streams_post(audd_client_t *client,
                               const char *path,
                               const char **fields,
                               audd_retry_class_t class,
                               cJSON **out_result,
                               int *out_code)
{
    if (out_result) *out_result = NULL;
    if (out_code) *out_code = 0;
    audd_http_response_t resp = {0};
    audd_error_t e = audd_streams_send(client, path, fields, class, &resp);
    if (e != AUDD_OK) return e;
    e = audd_decode_or_raise(client, &resp, 0);
    if (e != AUDD_OK) {
        if (out_code) *out_code = audd_response_error_code(resp.json);
    } else if (out_result) {
        *out_result = cJSON_DetachItemFromObjectCaseSensitive(resp.json, "result");
    }
    audd_http_response_free(&resp);
    return e;
}

/* ---------------- set callback url ---------------- */

audd_error_t audd_streams_set_callback_url(audd_client_t *client,
                                             const char *url,
                                             const audd_streams_set_callback_url_options_t *options)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (url == NULL) return AUDD_FAIL_NULL(client, "url");
    char *final_url = NULL;
    audd_error_t e = audd_url_append_return(url,
        options ? options->return_metadata : NULL, &final_url);
    if (e != AUDD_OK) {
        if (e == AUDD_ERR_INVALID_ARGUMENT) {
            audd_client_set_error(client,
                "audd: callback URL already contains a `return` query parameter; "
                "pass return_metadata=NULL or remove the parameter from the URL", 0);
            return e;
        }
        return AUDD_FAIL_MEMORY(client);
    }
    /* extras first; typed params (url) win on collision via later writes */
    size_t extras_pairs = 0;
    const char **extras = options ? options->extra_parameters : NULL;
    if (extras) {
        for (size_t i = 0; extras[i] != NULL && extras[i + 1] != NULL; i += 2) extras_pairs++;
    }
    const size_t total = extras_pairs * 2 + 3; /* + "url", final_url, NULL */
    const char **fields = (const char **)audd_malloc(total * sizeof(*fields));
    if (fields == NULL) { audd_free(final_url); return AUDD_FAIL_MEMORY(client); }
    size_t f = 0;
    if (extras) {
        for (size_t i = 0; extras[i] != NULL && extras[i + 1] != NULL; i += 2) {
            fields[f++] = extras[i];
            fields[f++] = extras[i + 1];
        }
    }
    fields[f++] = "url";
    fields[f++] = final_url;
    fields[f] = NULL;
    e = audd_streams_post(client, "/setCallbackUrl/", fields, AUDD_RETRY_MUTATING, NULL, NULL);
    audd_free((void *)fields);
    audd_free(final_url);
    return e;
}

audd_error_t audd_streams_get_callback_url_ex(audd_client_t *client,
                                              char **out_url,
                                              int *out_code)
{
    if (out_code) *out_code = 0;
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (out_url == NULL) return AUDD_FAIL_NULL(client, "out_url");
    *out_url = NULL;
    cJSON *result = NULL;
    const char *fields[] = { NULL };
    int code = 0;
    audd_error_t e = audd_streams_post(client, "/getCallbackUrl/", fields, AUDD_RETRY_READ,
                                       &result, &code);
    if (out_code) *out_code = code;
    if (e != AUDD_OK) {
        if (code == AUDD_NO_CALLBACK_URL_CODE) {
            /* The API answers code 19 when the account has no callback URL
             * configured; say so, and keep the server's text in case the 19
             * means something else (19 also covers maintenance and blocks). */
            char *server_msg = audd_strdup(audd_last_error_message(client));
            char *m = audd_aprintf(
                "audd: no callback URL is configured for this account; set one with "
                "audd_streams_set_callback_url. [Server message: %s]",
                server_msg ? server_msg : "");
            if (m != NULL) audd_client_set_error(client, m, code);
            audd_free(m);
            audd_free(server_msg);
        }
        return e;
    }
    if (result != NULL && cJSON_IsString(result) && result->valuestring != NULL) {
        *out_url = audd_strdup(result->valuestring);
    }
    if (result) cJSON_Delete(result);
    return AUDD_OK;
}

audd_error_t audd_streams_get_callback_url(audd_client_t *client, char **out_url)
{
    return audd_streams_get_callback_url_ex(client, out_url, NULL);
}

/* The API answers addStream with this code when the account is at its stream
 * limit; everywhere else 902 means the token's request quota. */
static const int kStreamLimitOnAddCode = 902;

audd_error_t audd_streams_add(audd_client_t *client, const audd_add_stream_request_t *req)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (req == NULL) return AUDD_FAIL_NULL(client, "req");
    if (req->url == NULL) return AUDD_FAIL_NULL(client, "url");
    char rid_buf[16];
    snprintf(rid_buf, sizeof(rid_buf), "%d", req->radio_id);
    size_t extras_pairs = 0;
    if (req->extra_parameters) {
        for (size_t i = 0; req->extra_parameters[i] != NULL && req->extra_parameters[i + 1] != NULL; i += 2) extras_pairs++;
    }
    const size_t total = extras_pairs * 2 + 7; /* url+rid+callbacks (6) + NULL */
    const char **fields = (const char **)audd_malloc(total * sizeof(*fields));
    if (fields == NULL) return AUDD_FAIL_MEMORY(client);
    size_t f = 0;
    if (req->extra_parameters) {
        for (size_t i = 0; req->extra_parameters[i] != NULL && req->extra_parameters[i + 1] != NULL; i += 2) {
            fields[f++] = req->extra_parameters[i];
            fields[f++] = req->extra_parameters[i + 1];
        }
    }
    fields[f++] = "url";       fields[f++] = req->url;
    fields[f++] = "radio_id";  fields[f++] = rid_buf;
    if (req->callbacks && req->callbacks[0]) {
        fields[f++] = "callbacks"; fields[f++] = req->callbacks;
    }
    fields[f] = NULL;
    int code = 0;
    audd_error_t e = audd_streams_post(client, "/addStream/", fields, AUDD_RETRY_MUTATING, NULL, &code);
    audd_free((void *)fields);
    if (e != AUDD_OK && code == kStreamLimitOnAddCode) return AUDD_ERR_STREAM_LIMIT;
    return e;
}

audd_error_t audd_streams_set_url(audd_client_t *client, int radio_id, const char *url)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (url == NULL) return AUDD_FAIL_NULL(client, "url");
    char rid_buf[16]; snprintf(rid_buf, sizeof(rid_buf), "%d", radio_id);
    const char *fields[] = { "radio_id", rid_buf, "url", url, NULL };
    return audd_streams_post(client, "/setStreamUrl/", fields, AUDD_RETRY_MUTATING, NULL, NULL);
}

audd_error_t audd_streams_delete(audd_client_t *client, int radio_id)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    char rid_buf[16]; snprintf(rid_buf, sizeof(rid_buf), "%d", radio_id);
    const char *fields[] = { "radio_id", rid_buf, NULL };
    return audd_streams_post(client, "/deleteStream/", fields, AUDD_RETRY_MUTATING, NULL, NULL);
}

audd_error_t audd_streams_list(audd_client_t *client, audd_stream_list_t **out_list)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (out_list == NULL) return AUDD_FAIL_NULL(client, "out_list");
    *out_list = NULL;
    cJSON *result = NULL;
    const char *fields[] = { NULL };
    audd_error_t e = audd_streams_post(client, "/getStreams/", fields, AUDD_RETRY_READ, &result, NULL);
    if (e != AUDD_OK) return e;
    audd_stream_list_t *list = (audd_stream_list_t *)audd_malloc(sizeof(*list));
    if (list == NULL) {
        if (result) cJSON_Delete(result);
        return AUDD_FAIL_MEMORY(client);
    }
    memset(list, 0, sizeof(*list));
    if (result != NULL && cJSON_IsArray(result)) {
        int n = cJSON_GetArraySize(result);
        if (n > 0) {
            list->items = (audd_stream_t *)audd_malloc((size_t)n * sizeof(*list->items));
            if (list->items == NULL) {
                audd_free(list);
                if (result) cJSON_Delete(result);
                return AUDD_FAIL_MEMORY(client);
            }
            memset(list->items, 0, (size_t)n * sizeof(*list->items));
            for (int i = 0; i < n; ++i) {
                cJSON *it = cJSON_GetArrayItem(result, i);
                if (!cJSON_IsObject(it)) continue;
                audd_stream_t *s = &list->items[list->count];
                s->radio_id = audd_json_get_int(it, "radio_id", 0);
                const char *u = audd_json_get_string(it, "url");
                s->url = u ? audd_strdup(u) : NULL;
                s->stream_running = audd_json_get_bool(it, "stream_running", 0);
                const char *lc = audd_json_get_string(it, "longpoll_category");
                s->longpoll_category = lc ? audd_strdup(lc) : NULL;
                list->count++;
            }
        }
    }
    if (result) cJSON_Delete(result);
    *out_list = list;
    return AUDD_OK;
}

void audd_stream_list_free(audd_stream_list_t *list)
{
    if (list == NULL) return;
    for (size_t i = 0; i < list->count; ++i) {
        audd_free(list->items[i].url);
        audd_free(list->items[i].longpoll_category);
    }
    audd_free(list->items);
    audd_free(list);
}

size_t audd_stream_list_count(const audd_stream_list_t *list)
{
    return list ? list->count : 0;
}

const audd_stream_t *audd_stream_list_at(const audd_stream_list_t *list, size_t i)
{
    if (list == NULL || i >= list->count) return NULL;
    return &list->items[i];
}

int audd_stream_get_radio_id(const audd_stream_t *s) { return s ? s->radio_id : 0; }
const char *audd_stream_get_url(const audd_stream_t *s) { return s ? s->url : NULL; }
int audd_stream_get_running(const audd_stream_t *s) { return s ? s->stream_running : 0; }
const char *audd_stream_get_longpoll_category(const audd_stream_t *s) { return s ? s->longpoll_category : NULL; }

/* ---------------- longpoll category derivation ---------------- */

audd_error_t audd_derive_longpoll_category(const char *api_token, int radio_id, char *out_category)
{
    if (api_token == NULL || out_category == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    char inner[33];
    audd_md5_hex(api_token, strlen(api_token), inner);
    char concat[64];
    int n = snprintf(concat, sizeof(concat), "%s%d", inner, radio_id);
    if (n < 0 || (size_t)n >= sizeof(concat)) return AUDD_ERR_INVALID_ARGUMENT;
    char outer[33];
    audd_md5_hex(concat, (size_t)n, outer);
    memcpy(out_category, outer, 9);
    out_category[9] = '\0';
    return AUDD_OK;
}

audd_error_t audd_streams_derive_longpoll_category(const audd_client_t *client,
                                                     int radio_id,
                                                     char *out_category)
{
    audd_client_t *c = (audd_client_t *)client;
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (out_category == NULL) return AUDD_FAIL_NULL(c, "out_category");
    char *token = audd_client_copy_api_token(c);
    if (token == NULL) return audd_client_fail(c, AUDD_ERR_AUTHENTICATION, "audd: the client has no API token");
    audd_error_t e = audd_derive_longpoll_category(token, radio_id, out_category);
    audd_free(token);
    return e;
}
