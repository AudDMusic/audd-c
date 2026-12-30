/* audd_history.c — stored plays and airplay reports. */
#include "audd_internal.h"
#include "audd.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../vendor/cJSON/cJSON.h"

/* One request can ask for at most 93 days, so a longer range is split: as long
 * as more than 91 days are left, 90 days are cut off. The last part then has
 * more than 1 day and at most 91, so a clock that is wrong by some hours
 * doesn't matter. */
static const int64_t kDaySeconds = 86400;
static const int64_t kPartSeconds = 90 * 86400;

/* As seconds, more than this is after the year 5000; as milliseconds, it's any
 * time since 1973. */
static const int64_t kMaxTime = 100000000000;

/* A longer range for all plays is a mistake, such as a date that means "no
 * end". It would be more than a thousand requests. */
static const int64_t kMaxRange = 36525LL * 86400; /* 100 years */

static const int kDefaultPageSize = 100;

struct audd_stream_play {
    cJSON      *raw;     /* the play as received; belongs to the page */
    const char *play_id; /* in `raw` */
    int64_t     start_time;
    audd_stream_callback_match_t *match;
};

struct audd_stream_plays_page {
    cJSON              *result;
    audd_stream_play_t *items;
    size_t              count;
    char               *next_cursor;
};

struct audd_stream_report_row {
    cJSON      *raw; /* the row as received; belongs to the report, and the texts are in it */
    int64_t     radio_id;
    const char *date;
    const char *artist;
    const char *title;
    const char *album;
    const char *label;
    const char *isrc;
    const char *upc;
    int         has_audio_id;
    int64_t     audio_id;
    int         plays;
    int         play_length;
};

struct audd_stream_report {
    cJSON                    *result;
    audd_stream_report_row_t *items;
    size_t                    count;
};

struct audd_stream_report_file {
    char  *data; /* the body of the response, from audd_realloc */
    size_t size;
    char  *filename;
};

/* ---------------- the form fields ---------------- */

/* Up to six typed fields, the extra ones, and room for the numbers in them. */
typedef struct {
    const char **fields;    /* heap; NULL-terminated alternating key/value */
    size_t       count;
    char        *radio_ids; /* heap */
    char         from_time[24];
    char         to_time[24];
    char         limit[24];
} query_t;

static void free_query(query_t *q)
{
    audd_free((void *)q->fields);
    audd_free(q->radio_ids);
}

static void add(query_t *q, const char *key, const char *value)
{
    if (value == NULL || value[0] == '\0') return;
    q->fields[q->count++] = key;
    q->fields[q->count++] = value;
}

static void add_number(query_t *q, const char *key, int64_t value, char room[24])
{
    if (value == 0) return;
    snprintf(room, 24, "%lld", (long long)value);
    add(q, key, room);
}

static int is_in(const char *const *keys, size_t count, size_t step, const char *key)
{
    for (size_t i = 0; i < count; i += step) {
        if (strcmp(keys[i], key) == 0) return 1;
    }
    return 0;
}

/* The last ones to add: the caller's extra parameters, without those that
 * were typed as well. */
static void add_extra(query_t *q, const char **extra, int with_cursor)
{
    /* The cursor stands for these. The API refuses another value. */
    static const char *const in_cursor[] = { "radio_id", "from_time", "to_time", "order" };
    const size_t typed = q->count;
    for (size_t i = 0; extra != NULL && extra[i] != NULL && extra[i + 1] != NULL; i += 2) {
        if (is_in(q->fields, typed, 2, extra[i])) continue;
        if (with_cursor && is_in(in_cursor, 4, 1, extra[i])) continue;
        add(q, extra[i], extra[i + 1]);
    }
}

/* Refuses what can't be a time. */
static audd_error_t check_times(audd_client_t *client, int64_t from_time, int64_t to_time)
{
    const int from_is_wrong = from_time < 0 || from_time > kMaxTime;
    const int64_t value = from_is_wrong ? from_time : to_time;
    if (value >= 0 && value <= kMaxTime) return AUDD_OK;
    char message[160];
    snprintf(message, sizeof(message), "audd: %s is %lld: it must be in seconds since 1970 (UTC)%s",
             from_is_wrong ? "from_time" : "to_time", (long long)value,
             value < -kMaxTime || value > kMaxTime ? ". Is it in milliseconds?" : "");
    return audd_client_fail(client, AUDD_ERR_INVALID_ARGUMENT, message);
}

/* The streams and the times, which all requests have, and room for the rest.
 * On AUDD_OK, the caller frees the query. */
static audd_error_t begin_query(audd_client_t *client, query_t *q,
                                const int *radio_ids, size_t radio_id_count,
                                int64_t from_time, int64_t to_time,
                                const char **extra)
{
    if (radio_ids == NULL && radio_id_count > 0) return AUDD_FAIL_NULL(client, "radio_ids");
    if (radio_ids != NULL && radio_id_count == 0) {
        return audd_client_fail(client, AUDD_ERR_INVALID_ARGUMENT,
            "audd: radio_id_count is 0; to ask for all of your streams, set radio_ids to NULL");
    }
    audd_error_t e = check_times(client, from_time, to_time);
    if (e != AUDD_OK) return e;
    if (radio_id_count > 0) {
        const size_t size = radio_id_count * sizeof("-2147483648"); /* each with a comma or the end */
        q->radio_ids = (char *)audd_malloc(size);
        if (q->radio_ids == NULL) return AUDD_FAIL_MEMORY(client);
        size_t n = 0;
        for (size_t i = 0; i < radio_id_count; ++i) {
            n += (size_t)snprintf(q->radio_ids + n, size - n, i == 0 ? "%d" : ",%d", radio_ids[i]);
        }
    }
    size_t room = 2 * 6 + 1;
    for (size_t i = 0; extra != NULL && extra[i] != NULL; ++i) ++room;
    q->fields = (const char **)audd_malloc(room * sizeof(*q->fields));
    if (q->fields == NULL) {
        free_query(q);
        return AUDD_FAIL_MEMORY(client);
    }
    memset((void *)q->fields, 0, room * sizeof(*q->fields));
    add(q, "radio_id", q->radio_ids);
    add_number(q, "from_time", from_time, q->from_time);
    add_number(q, "to_time", to_time, q->to_time);
    return AUDD_OK;
}

/* ---------------- plays ---------------- */

void audd_stream_plays_page_free(audd_stream_plays_page_t *page)
{
    if (page == NULL) return;
    for (size_t i = 0; i < page->count; ++i) audd_stream_callback_match_free(page->items[i].match);
    audd_free(page->items);
    audd_free(page->next_cursor);
    cJSON_Delete(page->result);
    audd_free(page);
}

/* Room for the objects in obj[key], and for one more, so that it's never
 * empty; zeroed. *first is the first entry, NULL without one. */
static void *room_for(const cJSON *obj, const char *key, size_t item_size, cJSON **first)
{
    const cJSON *array = cJSON_GetObjectItemCaseSensitive(obj, key);
    *first = cJSON_IsArray(array) ? array->child : NULL;
    const size_t size = ((size_t)cJSON_GetArraySize(array) + 1) * item_size;
    void *room = audd_malloc(size);
    if (room != NULL) memset(room, 0, size);
    return room;
}

/* Takes `result` over, which may be NULL. NULL on out-of-memory. */
static audd_stream_plays_page_t *page_from_json(cJSON *result)
{
    audd_stream_plays_page_t *page = (audd_stream_plays_page_t *)audd_malloc(sizeof(*page));
    if (page == NULL) {
        cJSON_Delete(result);
        return NULL;
    }
    memset(page, 0, sizeof(*page));
    page->result = result;
    int failed = 0;
    const char *cursor = audd_json_get_text(result, "next_cursor", &failed);
    if (cursor != NULL && cursor[0] != '\0') {
        page->next_cursor = audd_strdup(cursor);
        if (page->next_cursor == NULL) failed = 1;
    }
    cJSON *it = NULL;
    page->items = (audd_stream_play_t *)room_for(result, "plays", sizeof(*page->items), &it);
    if (page->items == NULL) failed = 1;
    for (; it != NULL && !failed; it = it->next) {
        if (!cJSON_IsObject(it)) continue;
        audd_stream_play_t *play = &page->items[page->count++];
        play->raw = it;
        /* Before the getters below: they convert wrong-typed fields in place. */
        play->match = audd_match_from_json(it, cJSON_PrintUnformatted(it));
        if (play->match == NULL) failed = 1;
        play->play_id = audd_json_get_text(it, "play_id", &failed);
        play->start_time = audd_json_get_int64(it, "start_time", 0);
    }
    if (failed) {
        audd_stream_plays_page_free(page);
        return NULL;
    }
    return page;
}

/* later_page: o->extra_parameters were given for the first page, and this is a
 * page after it. */
static audd_error_t get_page(audd_client_t *client,
                             const audd_streams_plays_page_options_t *o,
                             int later_page,
                             audd_stream_plays_page_t **out_page)
{
    query_t q = {0};
    audd_error_t e = begin_query(client, &q, o->radio_ids, o->radio_id_count, o->from_time, o->to_time,
                                 o->extra_parameters);
    if (e != AUDD_OK) return e;
    add(&q, "order", o->order);
    add_number(&q, "limit", o->limit, q.limit);
    add(&q, "cursor", o->cursor);
    add_extra(&q, o->extra_parameters, later_page);
    cJSON *result = NULL;
    e = audd_streams_post(client, "/getStreamPlays/", q.fields, AUDD_RETRY_READ, &result, NULL);
    free_query(&q);
    if (e != AUDD_OK) return e;
    *out_page = page_from_json(result);
    return *out_page != NULL ? AUDD_OK : AUDD_FAIL_MEMORY(client);
}

audd_error_t audd_streams_plays_page(audd_client_t *client,
                                     const audd_streams_plays_page_options_t *options,
                                     audd_stream_plays_page_t **out_page)
{
    static const audd_streams_plays_page_options_t none = {0};
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (out_page == NULL) return AUDD_FAIL_NULL(client, "out_page");
    *out_page = NULL;
    return get_page(client, options != NULL ? options : &none, 0, out_page);
}

audd_error_t audd_streams_plays(audd_client_t *client,
                                const audd_streams_plays_options_t *options,
                                audd_on_play_fn on_play,
                                void *user_data)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (on_play == NULL) return AUDD_FAIL_NULL(client, "on_play");
    audd_streams_plays_options_t o = {0};
    if (options != NULL) o = *options;
    if (o.order == NULL) o.order = "asc";
    if (o.page_size == 0) o.page_size = kDefaultPageSize;
    audd_error_t e = check_times(client, o.from_time, o.to_time); /* a wrong unit would be thousands of parts */
    if (e != AUDD_OK) return e;

    /* The parts of the range share their borders: from_time is included, and
     * to_time isn't. */
    const int64_t end = o.to_time != 0 ? o.to_time : (int64_t)time(NULL);
    if (o.from_time > 0 && end - o.from_time > kMaxRange) {
        return audd_client_fail(client, AUDD_ERR_INVALID_ARGUMENT,
            "audd: from_time and to_time are more than 100 years apart; "
            "to get the plays until now, set to_time to 0");
    }
    const int newest_first = strcmp(o.order, "desc") == 0;
    int64_t parts = 1;
    if (o.from_time > 0 && end > o.from_time) parts += (end - o.from_time - kDaySeconds - 1) / kPartSeconds;

    char *cursor = NULL;
    for (int64_t done = 0; done < parts;) {
        audd_streams_plays_page_options_t ask = {0};
        ask.limit = o.page_size;
        ask.extra_parameters = o.extra_parameters;
        if (cursor != NULL) {
            ask.cursor = cursor; /* the streams, the times and the order are in it */
        } else {
            const int64_t part = newest_first ? parts - 1 - done : done;
            ask.radio_ids = o.radio_ids;
            ask.radio_id_count = o.radio_id_count;
            ask.from_time = o.from_time + part * kPartSeconds;
            ask.to_time = part == parts - 1 ? o.to_time : ask.from_time + kPartSeconds;
            ask.order = o.order;
        }
        audd_stream_plays_page_t *page = NULL;
        e = get_page(client, &ask, cursor != NULL, &page);
        audd_free(cursor);
        if (e != AUDD_OK) return e;
        cursor = page->next_cursor;
        page->next_cursor = NULL;
        int stopped = 0;
        for (size_t i = 0; i < page->count && !stopped; ++i) {
            if (audd_client_is_closed(client)) {
                e = audd_client_fail(client, AUDD_ERR_CLOSED, "audd: client closed");
                stopped = 1;
            } else {
                stopped = on_play(&page->items[i], user_data);
            }
        }
        audd_stream_plays_page_free(page);
        if (stopped) {
            audd_free(cursor);
            return e;
        }
        if (cursor == NULL) ++done;
    }
    return AUDD_OK;
}

size_t audd_stream_plays_page_count(const audd_stream_plays_page_t *page)
{ return page ? page->count : 0; }
const audd_stream_play_t *audd_stream_plays_page_at(const audd_stream_plays_page_t *page, size_t i)
{
    if (page == NULL || i >= page->count) return NULL;
    return &page->items[i];
}
const char *audd_stream_plays_page_get_next_cursor(const audd_stream_plays_page_t *page)
{ return page ? page->next_cursor : NULL; }

const char *audd_stream_play_get_play_id(const audd_stream_play_t *p)
{ return p ? p->play_id : NULL; }
int64_t audd_stream_play_get_start_time(const audd_stream_play_t *p)
{ return p ? p->start_time : 0; }
const audd_stream_callback_match_t *audd_stream_play_get_match(const audd_stream_play_t *p)
{ return p ? p->match : NULL; }
const char *audd_stream_play_extra(const audd_stream_play_t *p, const char *key)
{
    static const char *const typed[] = {
        "play_id", "start_time", "radio_id", "timestamp", "play_length", "results", NULL
    };
    return p ? audd_json_extra(p->raw, key, typed) : NULL;
}

/* ---------------- the report ---------------- */

void audd_stream_report_free(audd_stream_report_t *report)
{
    if (report == NULL) return;
    audd_free(report->items);
    cJSON_Delete(report->result);
    audd_free(report);
}

/* obj[key] as text, which stays in `obj`; "" without one. */
static const char *text(const cJSON *obj, const char *key, int *failed)
{
    const char *s = audd_json_get_text(obj, key, failed);
    return s ? s : "";
}

/* Takes `result` over, which may be NULL. NULL on out-of-memory. */
static audd_stream_report_t *report_from_json(cJSON *result)
{
    audd_stream_report_t *report = (audd_stream_report_t *)audd_malloc(sizeof(*report));
    if (report == NULL) {
        cJSON_Delete(result);
        return NULL;
    }
    memset(report, 0, sizeof(*report));
    report->result = result;
    cJSON *it = NULL;
    report->items = (audd_stream_report_row_t *)room_for(result, "rows", sizeof(*report->items), &it);
    int failed = report->items == NULL;
    for (; it != NULL && !failed; it = it->next) {
        if (!cJSON_IsObject(it)) continue;
        audd_stream_report_row_t *row = &report->items[report->count++];
        row->raw = it;
        row->radio_id = audd_json_get_int64(it, "radio_id", 0);
        row->date = text(it, "date", &failed);
        row->artist = text(it, "artist", &failed);
        row->title = text(it, "title", &failed);
        row->album = text(it, "album", &failed);
        row->label = text(it, "label", &failed);
        row->isrc = text(it, "isrc", &failed);
        row->upc = text(it, "upc", &failed);
        row->has_audio_id = audd_json_get_id(it, "audio_id", &row->audio_id);
        row->plays = audd_json_get_int(it, "plays", 0);
        row->play_length = audd_json_get_int(it, "play_length", 0);
    }
    if (failed) {
        audd_stream_report_free(report);
        return NULL;
    }
    return report;
}

/* The fields that both kinds of report have. On AUDD_OK, the caller frees the
 * query. */
static audd_error_t add_report_fields(audd_client_t *client, query_t *q,
                                      const audd_streams_report_options_t *options)
{
    if (options == NULL) return AUDD_FAIL_NULL(client, "options");
    if (options->from_time == 0 || options->to_time == 0) {
        return audd_client_fail(client, AUDD_ERR_INVALID_ARGUMENT,
                                "audd: a report needs from_time and to_time");
    }
    audd_error_t e = begin_query(client, q, options->radio_ids, options->radio_id_count,
                                 options->from_time, options->to_time, options->extra_parameters);
    if (e != AUDD_OK) return e;
    add(q, "group_by", options->group_by);
    add(q, "timezone", options->timezone);
    return AUDD_OK;
}

audd_error_t audd_streams_report(audd_client_t *client,
                                 const audd_streams_report_options_t *options,
                                 audd_stream_report_t **out_report)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (out_report == NULL) return AUDD_FAIL_NULL(client, "out_report");
    *out_report = NULL;
    query_t q = {0};
    audd_error_t e = add_report_fields(client, &q, options);
    if (e != AUDD_OK) return e;
    add_extra(&q, options->extra_parameters, 0);
    cJSON *result = NULL;
    e = audd_streams_post(client, "/getStreamReport/", q.fields, AUDD_RETRY_READ, &result, NULL);
    free_query(&q);
    if (e != AUDD_OK) return e;
    *out_report = report_from_json(result);
    return *out_report != NULL ? AUDD_OK : AUDD_FAIL_MEMORY(client);
}

size_t audd_stream_report_count(const audd_stream_report_t *report)
{ return report ? report->count : 0; }
const audd_stream_report_row_t *audd_stream_report_at(const audd_stream_report_t *report, size_t i)
{
    if (report == NULL || i >= report->count) return NULL;
    return &report->items[i];
}

#define ROW_GETTER_STR(field) \
    const char *audd_stream_report_row_get_##field(const audd_stream_report_row_t *r) \
    { return r ? r->field : NULL; }
ROW_GETTER_STR(date)
ROW_GETTER_STR(artist)
ROW_GETTER_STR(title)
ROW_GETTER_STR(album)
ROW_GETTER_STR(label)
ROW_GETTER_STR(isrc)
ROW_GETTER_STR(upc)

int64_t audd_stream_report_row_get_radio_id(const audd_stream_report_row_t *r)
{ return r ? r->radio_id : 0; }
int audd_stream_report_row_has_audio_id(const audd_stream_report_row_t *r)
{ return r && r->has_audio_id; }
int64_t audd_stream_report_row_get_audio_id(const audd_stream_report_row_t *r)
{ return r ? r->audio_id : 0; }
int audd_stream_report_row_get_plays(const audd_stream_report_row_t *r)
{ return r ? r->plays : 0; }
int audd_stream_report_row_get_play_length(const audd_stream_report_row_t *r)
{ return r ? r->play_length : 0; }
const char *audd_stream_report_row_extra(const audd_stream_report_row_t *r, const char *key)
{
    static const char *const typed[] = {
        "radio_id", "date", "artist", "title", "album", "label", "isrc", "upc",
        "audio_id", "plays", "play_length", NULL
    };
    return r ? audd_json_extra(r->raw, key, typed) : NULL;
}

/* ---------------- the report as a file ---------------- */

void audd_stream_report_file_free(audd_stream_report_file_t *file)
{
    if (file == NULL) return;
    audd_realloc_free(file->data);
    audd_free(file->filename);
    audd_free(file);
}

/* Whether a Content-Type is `type`, with or without parameters after it. */
static int is_type(const char *content_type, const char *type)
{
    return audd_strncasecmp(content_type, type, strlen(type)) == 0;
}

/* The name in a Content-Disposition as a heap string. NULL on out-of-memory. */
static char *file_name(const char *disposition, const char *format)
{
    const char *name = strstr(disposition, "filename=");
    const char *end = name;
    if (name != NULL) {
        name += strlen("filename=");
        if (*name == '"') ++name;
        end = name + strcspn(name, "\";");
        /* Only the name: a folder in it would be a surprise for somebody who saves the file. */
        for (const char *p = name; p < end; ++p) {
            if (*p == '/' || *p == '\\') name = p + 1;
        }
        while (name < end && strchr(". ", *name) != NULL) ++name;
        while (name < end && strchr(". ", end[-1]) != NULL) --end;
    }
    if (name == end) return audd_aprintf("audd-airplay.%s", format);
    return audd_strndup(name, (size_t)(end - name));
}

audd_error_t audd_streams_report_file(audd_client_t *client,
                                      const audd_streams_report_options_t *options,
                                      const char *format,
                                      audd_stream_report_file_t **out_file)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    if (out_file == NULL) return AUDD_FAIL_NULL(client, "out_file");
    *out_file = NULL;
    if (format == NULL) return AUDD_FAIL_NULL(client, "format");
    query_t q = {0};
    audd_error_t e = add_report_fields(client, &q, options);
    if (e != AUDD_OK) return e;
    add(&q, "format", format);
    add_extra(&q, options->extra_parameters, 0);
    audd_http_response_t resp = {0};
    e = audd_streams_send(client, "/getStreamReport/", q.fields, AUDD_RETRY_READ, &resp);
    free_query(&q);
    if (e != AUDD_OK) return e;
    if (resp.status >= 400 || resp.content_type[0] == '\0' ||
        is_type(resp.content_type, "application/json") || is_type(resp.content_type, "text/html")) {
        e = audd_decode_or_raise(client, &resp, 0);
        if (e == AUDD_OK) {
            e = audd_client_fail(client, AUDD_ERR_SERIALIZATION, "audd: the answer isn't a report file");
        }
        audd_http_response_free(&resp);
        return e;
    }
    audd_stream_report_file_t *file = (audd_stream_report_file_t *)audd_malloc(sizeof(*file));
    char *filename = file_name(resp.content_disposition, format);
    if (file == NULL || filename == NULL) {
        audd_free(file);
        audd_free(filename);
        audd_http_response_free(&resp);
        return AUDD_FAIL_MEMORY(client);
    }
    file->data = resp.body;
    file->size = resp.body_len;
    file->filename = filename;
    resp.body = NULL;
    audd_http_response_free(&resp);
    *out_file = file;
    return AUDD_OK;
}

const void *audd_stream_report_file_get_data(const audd_stream_report_file_t *file)
{ return file ? file->data : NULL; }
size_t audd_stream_report_file_get_size(const audd_stream_report_file_t *file)
{ return file ? file->size : 0; }
const char *audd_stream_report_file_get_filename(const audd_stream_report_file_t *file)
{ return file ? file->filename : NULL; }
