/* audd_custom_catalog.c — the songs in the private fingerprint database. */
#include "audd_internal.h"
#include "audd.h"

#include <stdio.h>
#include <string.h>

#include "../vendor/cJSON/cJSON.h"

struct audd_catalog_song {
    cJSON  *raw; /* the song as received; belongs to the list */
    int64_t audio_id;
    int64_t duration_ms;
};

struct audd_catalog_song_list {
    cJSON               *result;
    audd_catalog_song_t *items;
    size_t               count;
};

typedef struct {
    int64_t audio_id;
    const char *url;        /* http(s) source, sent as the `url` field */
    const char *file_path;  /* local file, uploaded as the `file` part */
    const void *bytes;
    size_t bytes_size;
} cc_ctx_t;

static int cc_attempt(audd_client_t *client,
                       audd_http_response_t *resp,
                       int *body_was_uploaded,
                       void *ud)
{
    cc_ctx_t *ctx = (cc_ctx_t *)ud;
    char *url = audd_aprintf("%s/upload/", audd_client_api_base(client));
    if (url == NULL) {
        audd_client_set_error(client, "audd: out of memory", 0);
        return -1;
    }
    int rc;
    const long timeout = audd_streams_timeout("/upload/", client->options.standard_timeout_seconds);
    char id_buf[24];
    snprintf(id_buf, sizeof(id_buf), "%lld", (long long)ctx->audio_id);
    audd_http_form_t form = {0};
    if (ctx->url != NULL) {
        const char *fields[] = { "audio_id", id_buf, "url", ctx->url, NULL };
        form.fields = fields;
        rc = audd_http_post(client, url, &form, timeout, resp, body_was_uploaded);
        audd_free(url);
        return rc;
    }
    const char *fields[] = { "audio_id", id_buf, NULL };
    form.fields = fields;
    audd_http_file_t file = {0};
    file.name = "file";
    file.content_type = "application/octet-stream";
    if (ctx->file_path) {
        file.filename = audd_base_name(ctx->file_path);
        file.path = ctx->file_path;
    } else {
        file.filename = "upload.bin";
        file.data = ctx->bytes;
        file.size = ctx->bytes_size;
    }
    form.file = &file;
    rc = audd_http_post(client, url, &form, timeout, resp, body_was_uploaded);
    audd_free(url);
    return rc;
}

/* One attempt only: an upload is never retried automatically, so the caller
 * checks the error before sending it again (an upload to an audio_id that
 * already holds a song replaces it). */
static audd_error_t cc_send(audd_client_t *client, cc_ctx_t *ctx)
{
    audd_http_response_t resp = {0};
    int rc = audd_retry_do(client, AUDD_RETRY_NONE, cc_attempt, ctx, &resp);
    if (rc != 0) { audd_http_response_free(&resp); return audd_transport_error(client); }
    audd_error_t e = audd_decode_or_raise(client, &resp, /*custom_catalog_context=*/1);
    audd_http_response_free(&resp);
    return e;
}

audd_error_t audd_custom_catalog_add64(audd_client_t *client, int64_t audio_id, const char *source)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (source == NULL) return AUDD_FAIL_NULL(client, "source");
    cc_ctx_t ctx = { audio_id, NULL, NULL, NULL, 0 };
    if (audd_url_is_http(source)) {
        ctx.url = source;
    } else {
        audd_file_state_t state = audd_file_state(source);
        if (state != AUDD_FILE_READABLE) {
            audd_client_set_error(client, state == AUDD_FILE_UNREADABLE
                ? "audd: the file can't be read"
                : "audd: source must be an HTTP URL (http:// or https://) or an existing file path", 0);
            return AUDD_ERR_INVALID_ARGUMENT;
        }
        ctx.file_path = source;
    }
    return cc_send(client, &ctx);
}

audd_error_t audd_custom_catalog_add(audd_client_t *client, int audio_id, const char *source)
{
    return audd_custom_catalog_add64(client, audio_id, source);
}

audd_error_t audd_custom_catalog_add_bytes64(audd_client_t *client, int64_t audio_id,
                                              const void *data, size_t size)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (data == NULL) return AUDD_FAIL_NULL(client, "data");
    if (size == 0) return audd_client_fail(client, AUDD_ERR_INVALID_ARGUMENT, "audd: size must not be 0");
    cc_ctx_t ctx = { audio_id, NULL, NULL, data, size };
    return cc_send(client, &ctx);
}

audd_error_t audd_custom_catalog_add_bytes(audd_client_t *client, int audio_id,
                                            const void *data, size_t size)
{
    return audd_custom_catalog_add_bytes64(client, audio_id, data, size);
}

/* The caller frees *out_result; it's NULL without a result. */
static audd_error_t cc_post(audd_client_t *client, const char *path, const char **fields,
                            audd_retry_class_t class, cJSON **out_result)
{
    audd_http_response_t resp = {0};
    audd_error_t e = audd_streams_send(client, path, fields, class, &resp);
    if (e != AUDD_OK) return e;
    e = audd_decode_or_raise(client, &resp, /*custom_catalog_context=*/1);
    if (e == AUDD_OK && out_result != NULL) {
        *out_result = cJSON_DetachItemFromObjectCaseSensitive(resp.json, "result");
    }
    audd_http_response_free(&resp);
    return e;
}

audd_error_t audd_custom_catalog_delete(audd_client_t *client, int64_t audio_id)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    char id_buf[24];
    snprintf(id_buf, sizeof(id_buf), "%lld", (long long)audio_id);
    const char *fields[] = { "audio_id", id_buf, NULL };
    return cc_post(client, "/delete/", fields, AUDD_RETRY_MUTATING, NULL);
}

void audd_catalog_song_list_free(audd_catalog_song_list_t *list)
{
    if (list == NULL) return;
    audd_free(list->items);
    cJSON_Delete(list->result);
    audd_free(list);
}

/* Takes `result` over, which may be NULL. NULL on out-of-memory. */
static audd_catalog_song_list_t *songs_from_json(cJSON *result)
{
    audd_catalog_song_list_t *list = (audd_catalog_song_list_t *)audd_malloc(sizeof(*list));
    if (list == NULL) {
        cJSON_Delete(result);
        return NULL;
    }
    memset(list, 0, sizeof(*list));
    list->result = result;
    const int n = cJSON_IsArray(result) ? cJSON_GetArraySize(result) : 0;
    if (n == 0) return list;
    list->items = (audd_catalog_song_t *)audd_malloc((size_t)n * sizeof(*list->items));
    if (list->items == NULL) {
        audd_catalog_song_list_free(list);
        return NULL;
    }
    for (cJSON *it = result->child; it != NULL; it = it->next) {
        if (!cJSON_IsObject(it)) continue;
        audd_catalog_song_t *song = &list->items[list->count++];
        song->raw = it;
        song->audio_id = audd_json_get_int64(it, "audio_id", 0);
        song->duration_ms = audd_json_get_int64(it, "duration_ms", 0);
    }
    return list;
}

audd_error_t audd_custom_catalog_list(audd_client_t *client, audd_catalog_song_list_t **out_list)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (out_list == NULL) return AUDD_FAIL_NULL(client, "out_list");
    *out_list = NULL;
    const char *fields[] = { NULL };
    cJSON *result = NULL;
    audd_error_t e = cc_post(client, "/list/", fields, AUDD_RETRY_READ, &result);
    if (e != AUDD_OK) return e;
    *out_list = songs_from_json(result);
    return *out_list != NULL ? AUDD_OK : AUDD_FAIL_MEMORY(client);
}

size_t audd_catalog_song_list_count(const audd_catalog_song_list_t *list)
{ return list ? list->count : 0; }
const audd_catalog_song_t *audd_catalog_song_list_at(const audd_catalog_song_list_t *list, size_t i)
{
    if (list == NULL || i >= list->count) return NULL;
    return &list->items[i];
}

int64_t audd_catalog_song_get_audio_id(const audd_catalog_song_t *s)
{ return s ? s->audio_id : 0; }
int64_t audd_catalog_song_get_duration_ms(const audd_catalog_song_t *s)
{ return s ? s->duration_ms : 0; }
const char *audd_catalog_song_extra(const audd_catalog_song_t *s, const char *key)
{
    static const char *const typed[] = { "audio_id", "duration_ms", NULL };
    return s ? audd_json_extra(s->raw, key, typed) : NULL;
}
