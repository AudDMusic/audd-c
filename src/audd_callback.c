/* audd_callback.c — parse stream callback bodies into typed structs. */
#include "audd_internal.h"
#include "audd.h"

#include <stdlib.h>
#include <string.h>

#include "../vendor/cJSON/cJSON.h"

struct audd_stream_callback_song {
    int   score;
    int   has_audio_id;
    int64_t audio_id;
    cJSON *raw;   /* the song object as received, for _extra */
    char *artist;
    char *title;
    char *album;
    char *release_date;
    char *label;
    char *song_link;
    char *isrc;
    char *upc;
};

struct audd_stream_callback_match {
    int64_t radio_id;
    char   *timestamp;
    int     play_length;
    audd_stream_callback_song_t  song;
    audd_stream_callback_song_t *alternatives;
    size_t  alt_count;
    char   *raw_response; /* heap copy of body */
};

struct audd_stream_callback_notification {
    int   radio_id;
    int   stream_running; /* -1 absent, 0 false, 1 true */
    int   notification_code;
    char *notification_message;
    int   time;
    char *raw_response;
};

static char *sdup(const char *s) { return s ? audd_strdup(s) : NULL; }

/* The number of objects in a match's `results`; anything else is no song. */
static size_t count_songs(const cJSON *results)
{
    size_t n = 0;
    if (!cJSON_IsArray(results)) return 0;
    for (const cJSON *it = results->child; it != NULL; it = it->next) {
        if (cJSON_IsObject(it)) ++n;
    }
    return n;
}

/* obj[key] as a heap string, NULL without one. Sets *failed to 1 when there's
 * no memory for it. */
static char *copy_text(const cJSON *o, const char *key, int *failed)
{
    const char *text = audd_json_get_text(o, key, failed);
    char *copy = sdup(text);
    if (text != NULL && copy == NULL) *failed = 1;
    return copy;
}

/* `out` is zeroed, and takes `o` over. */
static void parse_song(audd_stream_callback_song_t *out, cJSON *o, int *failed)
{
    out->raw = o;
    out->score = audd_json_get_int(o, "score", 0);
    out->has_audio_id = audd_json_get_id(o, "audio_id", &out->audio_id);
    out->artist = copy_text(o, "artist", failed);
    out->title = copy_text(o, "title", failed);
    out->album = copy_text(o, "album", failed);
    out->release_date = copy_text(o, "release_date", failed);
    out->label = copy_text(o, "label", failed);
    out->song_link = copy_text(o, "song_link", failed);
    out->isrc = copy_text(o, "isrc", failed);
    out->upc = copy_text(o, "upc", failed);
}

static void free_song_inner(audd_stream_callback_song_t *s)
{
    audd_free(s->artist);
    audd_free(s->title);
    audd_free(s->album);
    audd_free(s->release_date);
    audd_free(s->label);
    audd_free(s->song_link);
    audd_free(s->isrc);
    audd_free(s->upc);
    if (s->raw) cJSON_Delete(s->raw);
    memset(s, 0, sizeof(*s));
}

void audd_stream_callback_match_free(audd_stream_callback_match_t *m)
{
    if (m == NULL) return;
    free_song_inner(&m->song);
    if (m->alternatives) {
        for (size_t i = 0; i < m->alt_count; ++i) free_song_inner(&m->alternatives[i]);
        audd_free(m->alternatives);
    }
    audd_free(m->timestamp);
    audd_free(m->raw_response);
    audd_free(m);
}

audd_stream_callback_match_t *audd_match_from_json(cJSON *result, char *raw_response)
{
    audd_stream_callback_match_t *m =
        (audd_stream_callback_match_t *)audd_malloc(sizeof(*m));
    if (m == NULL) {
        audd_free(raw_response);
        return NULL;
    }
    memset(m, 0, sizeof(*m));
    int failed = raw_response == NULL;
    m->raw_response = raw_response;
    m->radio_id = audd_json_get_int64(result, "radio_id", 0);
    m->timestamp = copy_text(result, "timestamp", &failed);
    m->play_length = audd_json_get_int(result, "play_length", 0);

    cJSON *results = cJSON_GetObjectItemCaseSensitive(result, "results");
    size_t count = count_songs(results);
    if (count > 1) {
        m->alternatives = (audd_stream_callback_song_t *)audd_malloc(
            (count - 1) * sizeof(*m->alternatives));
        if (m->alternatives == NULL) {
            audd_stream_callback_match_free(m);
            return NULL;
        }
        memset(m->alternatives, 0, (count - 1) * sizeof(*m->alternatives));
        m->alt_count = count - 1;
    }
    cJSON *it = count > 0 ? results->child : NULL;
    for (size_t i = 0; it != NULL;) {
        cJSON *next = it->next;
        if (cJSON_IsObject(it)) {
            parse_song(i == 0 ? &m->song : &m->alternatives[i - 1],
                       cJSON_DetachItemViaPointer(results, it), &failed);
            ++i;
        }
        it = next;
    }
    if (failed) {
        audd_stream_callback_match_free(m);
        return NULL;
    }
    return m;
}

void audd_stream_callback_notification_free(audd_stream_callback_notification_t *n)
{
    if (n == NULL) return;
    audd_free(n->notification_message);
    audd_free(n->raw_response);
    audd_free(n);
}

audd_error_t audd_parse_callback(const void *body, size_t size,
                                 audd_stream_callback_match_t **out_match,
                                 audd_stream_callback_notification_t **out_notification,
                                 char **out_error_message)
{
    if (out_match == NULL || out_notification == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    *out_match = NULL;
    *out_notification = NULL;
    if (out_error_message) *out_error_message = NULL;
    if (body == NULL || size == 0) {
        if (out_error_message) *out_error_message = audd_strdup("audd: empty callback body");
        return AUDD_ERR_SERIALIZATION;
    }
    cJSON *root = cJSON_ParseWithLength((const char *)body, size);
    if (root == NULL) {
        if (out_error_message) *out_error_message = audd_strdup("audd: callback body is not valid JSON");
        return AUDD_ERR_SERIALIZATION;
    }

    cJSON *notif = cJSON_GetObjectItemCaseSensitive(root, "notification");
    if (cJSON_IsObject(notif)) {
        audd_stream_callback_notification_t *n =
            (audd_stream_callback_notification_t *)audd_malloc(sizeof(*n));
        if (n == NULL) {
            cJSON_Delete(root);
            return AUDD_ERR_OUT_OF_MEMORY;
        }
        memset(n, 0, sizeof(*n));
        n->radio_id = audd_json_get_int(notif, "radio_id", 0);
        cJSON *sr = cJSON_GetObjectItemCaseSensitive(notif, "stream_running");
        if (sr == NULL || cJSON_IsNull(sr)) n->stream_running = -1;
        else n->stream_running = audd_json_get_bool(notif, "stream_running", 0);
        n->notification_code = audd_json_get_int(notif, "notification_code", 0);
        n->notification_message = sdup(audd_json_get_string(notif, "notification_message"));
        n->time = audd_json_get_int(root, "time", 0);
        n->raw_response = audd_strndup((const char *)body, size);
        *out_notification = n;
        cJSON_Delete(root);
        return AUDD_OK;
    }

    cJSON *result = cJSON_GetObjectItemCaseSensitive(root, "result");
    if (cJSON_IsObject(result)) {
        if (count_songs(cJSON_GetObjectItemCaseSensitive(result, "results")) == 0) {
            if (out_error_message) *out_error_message = audd_strdup("audd: callback result.results is empty");
            cJSON_Delete(root);
            return AUDD_ERR_SERIALIZATION;
        }
        *out_match = audd_match_from_json(result, audd_strndup((const char *)body, size));
        cJSON_Delete(root);
        return *out_match != NULL ? AUDD_OK : AUDD_ERR_OUT_OF_MEMORY;
    }

    if (out_error_message) *out_error_message = audd_strdup("audd: callback body has neither result nor notification");
    cJSON_Delete(root);
    return AUDD_ERR_SERIALIZATION;
}

/* ---------------- match getters ---------------- */

int64_t audd_stream_callback_match_get_radio_id(const audd_stream_callback_match_t *m)
{ return m ? m->radio_id : 0; }
const char *audd_stream_callback_match_get_timestamp(const audd_stream_callback_match_t *m)
{ return m ? m->timestamp : NULL; }
int audd_stream_callback_match_get_play_length(const audd_stream_callback_match_t *m)
{ return m ? m->play_length : 0; }
const audd_stream_callback_song_t *audd_stream_callback_match_get_song(const audd_stream_callback_match_t *m)
{ return m ? &m->song : NULL; }
size_t audd_stream_callback_match_alternatives_count(const audd_stream_callback_match_t *m)
{ return m ? m->alt_count : 0; }
const audd_stream_callback_song_t *audd_stream_callback_match_get_alternative(const audd_stream_callback_match_t *m, size_t i)
{
    if (m == NULL || i >= m->alt_count) return NULL;
    return &m->alternatives[i];
}
const char *audd_stream_callback_match_raw_response(const audd_stream_callback_match_t *m)
{ return m ? m->raw_response : NULL; }

#define SONG_GETTER_STR(field) \
    const char *audd_stream_callback_song_get_##field(const audd_stream_callback_song_t *s) \
    { return s ? s->field : NULL; }

int audd_stream_callback_song_get_score(const audd_stream_callback_song_t *s)
{ return s ? s->score : 0; }
int audd_stream_callback_song_has_audio_id(const audd_stream_callback_song_t *s)
{ return s && s->has_audio_id; }
int64_t audd_stream_callback_song_get_audio_id64(const audd_stream_callback_song_t *s)
{ return s ? s->audio_id : 0; }
int audd_stream_callback_song_get_audio_id(const audd_stream_callback_song_t *s)
{ return s ? audd_id_as_int(s->audio_id) : 0; }

const char *audd_stream_callback_song_extra(const audd_stream_callback_song_t *s,
                                            const char *key)
{
    static const char *const typed[] = {
        "score", "audio_id", "artist", "title", "album", "release_date", "label",
        "song_link", "isrc", "upc", NULL
    };
    return s ? audd_json_extra(s->raw, key, typed) : NULL;
}
SONG_GETTER_STR(artist)
SONG_GETTER_STR(title)
SONG_GETTER_STR(album)
SONG_GETTER_STR(release_date)
SONG_GETTER_STR(label)
SONG_GETTER_STR(song_link)
SONG_GETTER_STR(isrc)
SONG_GETTER_STR(upc)

/* ---------------- notification getters ---------------- */

int audd_stream_callback_notification_get_radio_id(const audd_stream_callback_notification_t *n)
{ return n ? n->radio_id : 0; }
int audd_stream_callback_notification_get_stream_running(const audd_stream_callback_notification_t *n)
{ return n ? n->stream_running : -1; }
int audd_stream_callback_notification_get_code(const audd_stream_callback_notification_t *n)
{ return n ? n->notification_code : 0; }
const char *audd_stream_callback_notification_get_message(const audd_stream_callback_notification_t *n)
{ return n ? n->notification_message : NULL; }
int audd_stream_callback_notification_get_time(const audd_stream_callback_notification_t *n)
{ return n ? n->time : 0; }
const char *audd_stream_callback_notification_raw_response(const audd_stream_callback_notification_t *n)
{ return n ? n->raw_response : NULL; }
