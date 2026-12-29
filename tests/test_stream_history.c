/* test_stream_history.c — stored plays and airplay reports against a local
 * server: what is asked for, and what the answers become. */
#include "audd.h"
#include "audd_internal.h"
#include "mock_http_server.h"
#include "unity.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DAY 86400
#define START 1797724800 /* 2026-12-20 00:00 UTC */

#define LIVE_FAST "\"artist\":\"Alan Walker, A$AP Rocky\",\"title\":\"Live Fast (PUBGM)\"," \
    "\"album\":\"Live Fast (PUBGM)\",\"release_date\":\"2019-07-25\",\"label\":\"MER Recordings\""
#define PLAY_1 "{\"play_id\":\"pl_47960ecf3bd0259a\",\"start_time\":1797762703,\"radio_id\":7," \
    "\"timestamp\":\"2026-12-20 10:31:43\",\"play_length\":111,\"results\":[" \
    "{\"score\":100," LIVE_FAST ",\"timecode\":\"00:42\",\"song_link\":\"https://lis.tn/LiveFastPUBGM\"}," \
    "{\"score\":80,\"artist\":\"Somebody Else\",\"title\":\"Live Fast (Cover)\",\"timecode\":\"00:42\"}]}"
#define PLAY_2 "{\"play_id\":\"pl_1c05a7e2f4b8d913\",\"start_time\":1797762962,\"radio_id\":8," \
    "\"timestamp\":\"2026-12-20 10:36:02\",\"play_length\":null,\"results\":[" \
    "{\"score\":87," LIVE_FAST ",\"timecode\":\"00:09\",\"isrc\":\"NOG841903010\",\"upc\":\"886447859193\"}]}"
#define PLAY_3 "{\"play_id\":\"pl_5e21bb07c96f3a48\",\"start_time\":1797763215,\"radio_id\":7," \
    "\"timestamp\":\"2026-12-20 10:40:15\",\"play_length\":187,\"results\":[" \
    "{\"score\":100,\"timecode\":\"00:31\",\"audio_id\":146}]}"
#define ODD_PLAY "{\"play_id\":5,\"start_time\":\"1797762703\",\"radio_id\":\"7\",\"timestamp\":1," \
    "\"play_length\":\"long\",\"results\":[\"no song\",{\"score\":\"87\",\"artist\":50,\"title\":[\"x\"]}]," \
    "\"new_field\":{\"a\":1}}"
#define ROW_1 "{\"radio_id\":7,\"date\":\"2026-12-20\",\"artist\":\"Alan Walker, A$AP Rocky\"," \
    "\"title\":\"Live Fast (PUBGM)\",\"album\":\"Live Fast (PUBGM) - Single\",\"label\":\"MER Recordings\"," \
    "\"isrc\":\"NOG841903010\",\"upc\":\"886447859193\",\"plays\":14,\"play_length\":1554}"
#define ROW_2 "{\"radio_id\":7,\"date\":\"2026-12-20\",\"artist\":\"\",\"title\":\"\",\"album\":\"\"," \
    "\"label\":\"\",\"isrc\":\"\",\"upc\":\"\",\"audio_id\":146,\"plays\":2,\"play_length\":374}"

#define SUCCESS(result) "{\"status\":\"success\",\"result\":" result "}"
#define PLAYS(plays, cursor) SUCCESS("{\"plays\":[" plays "],\"next_cursor\":" cursor "}")
#define API_ERROR(code, message) \
    "{\"status\":\"error\",\"error\":{\"error_code\":" #code ",\"error_message\":\"" message "\"}}"
#define TOO_LONG "from `from_time` to `to_time` can be at most 92 days."

#define CSV_TYPE "Content-Type: text/csv; charset=utf-8\r\n"
#define XLSX_TYPE "content-type: application/vnd.openxmlformats-officedocument.spreadsheetml.sheet\r\n"

static mock_server_t  server;
static audd_client_t *client;

static void new_client(long standard_timeout_seconds)
{
    char base[64];
    audd_options_t options = audd_options_default();
    options.standard_timeout_seconds = standard_timeout_seconds;
    options.backoff_ms = 1;
    audd_client_free(client);
    client = audd_client_new("made-up-token", &options);
    snprintf(base, sizeof(base), "http://127.0.0.1:%d", server.port);
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_client_set_api_base_for_testing(client, base));
}

void setUp(void)
{
    memset(&server, 0, sizeof(server));
    TEST_ASSERT_EQUAL_INT(0, mock_server_start(&server));
    new_client(60);
}

void tearDown(void)
{
    audd_set_allocator(NULL);
    mock_server_stop(&server);
    audd_client_free(client);
    client = NULL;
}

static int blocks;    /* in use */
static int allocated; /* since the last reset */
static int fail_at;   /* the allocation that fails; 0: none */

/* NULL for 0 bytes, as malloc may do it. The memory isn't zeroed. */
static void *count_malloc(size_t size)
{
    void *p = ++allocated == fail_at || size == 0 ? NULL : malloc(size);
    if (p == NULL) return NULL;
    ++blocks;
    return memset(p, 0x55, size);
}

static void count_free(void *p)
{
    if (p != NULL) --blocks;
    free(p);
}

static void *count_realloc(void *p, size_t size)
{
    if (size == 0) {
        count_free(p);
        return NULL;
    }
    if (p == NULL) return count_malloc(size);
    return ++allocated == fail_at ? NULL : realloc(p, size);
}

static const audd_allocator_t counting = { count_malloc, count_free, count_realloc };

/* The server's next answer. The last one is repeated. */
static mock_more_t *answer(int status, const char *body)
{
    int i = server.nscript;
    TEST_ASSERT_TRUE(i < MOCK_MAX_SCRIPT);
    server.script[i].status = status;
    server.script[i].body = body;
    server.nscript = i + 1;
    return &server.more[i];
}

/* The path and the fields of a request, without the token, which has to be there once. */
static const char *asked(int request)
{
    static char text[600];
    int         tokens = 0;
    const char *p = server.reqs[request];
    TEST_ASSERT_TRUE_MESSAGE(request < mock_wait_requests(&server, request + 1, 0), "there was no such request");
    size_t n = strcspn(p + 5, " ");
    snprintf(text, sizeof(text), "%.*s", (int)n, p + 5);
    while ((p = strstr(p, "; name=\"")) != NULL) {
        const char *name = p + 8;
        const char *value = strstr(name, "\r\n\r\n") + 4;
        p = strstr(value, "\r\n--");
        if (strncmp(name, "api_token\"", 10) == 0) {
            TEST_ASSERT_EQUAL_STRING_LEN("made-up-token\r\n", value, 15);
            ++tokens;
            continue;
        }
        n = strlen(text);
        snprintf(text + n, sizeof(text) - n, " %.*s=%.*s",
                 (int)strcspn(name, "\""), name, (int)(p - value), value);
    }
    TEST_ASSERT_EQUAL_INT(1, tokens);
    return text;
}

static audd_stream_plays_page_t *get_page(const audd_streams_plays_page_options_t *options)
{
    audd_stream_plays_page_t *page = NULL;
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays_page(client, options, &page));
    TEST_ASSERT_NOT_NULL(page);
    return page;
}

static const audd_stream_callback_song_t *song_of(const audd_stream_play_t *play)
{
    return audd_stream_callback_match_get_song(audd_stream_play_get_match(play));
}

/* ---------------- one page of plays ---------------- */

void test_a_page_has_typed_plays(void)
{
    const int radio_ids[] = {7, 8};
    const audd_streams_plays_page_options_t options = {
        .radio_ids = radio_ids, .radio_id_count = 2, .from_time = START, .to_time = START + DAY,
        .order = "desc", .limit = 3,
    };
    answer(200, PLAYS(PLAY_1 "," PLAY_2 "," PLAY_3, "\"abc\""));
    audd_stream_plays_page_t *page = get_page(&options);
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ radio_id=7,8 from_time=1797724800 to_time=1797811200"
                             " order=desc limit=3", asked(0));
    TEST_ASSERT_EQUAL_STRING("abc", audd_stream_plays_page_get_next_cursor(page));
    TEST_ASSERT_EQUAL_INT(3, (int)audd_stream_plays_page_count(page));
    TEST_ASSERT_NULL(audd_stream_plays_page_at(page, 3));

    const audd_stream_play_t *play = audd_stream_plays_page_at(page, 0);
    const audd_stream_callback_match_t *match = audd_stream_play_get_match(play);
    const audd_stream_callback_song_t *song = audd_stream_callback_match_get_song(match);
    TEST_ASSERT_EQUAL_STRING("pl_47960ecf3bd0259a", audd_stream_play_get_play_id(play));
    TEST_ASSERT_EQUAL_INT64(1797762703, audd_stream_play_get_start_time(play));
    TEST_ASSERT_EQUAL_INT64(7, audd_stream_callback_match_get_radio_id(match));
    TEST_ASSERT_EQUAL_STRING("2026-12-20 10:31:43", audd_stream_callback_match_get_timestamp(match));
    TEST_ASSERT_EQUAL_INT(111, audd_stream_callback_match_get_play_length(match));
    TEST_ASSERT_EQUAL_STRING(PLAY_1, audd_stream_callback_match_raw_response(match));
    TEST_ASSERT_EQUAL_INT(100, audd_stream_callback_song_get_score(song));
    TEST_ASSERT_EQUAL_STRING("Alan Walker, A$AP Rocky", audd_stream_callback_song_get_artist(song));
    TEST_ASSERT_EQUAL_STRING("Live Fast (PUBGM)", audd_stream_callback_song_get_title(song));
    TEST_ASSERT_EQUAL_STRING("https://lis.tn/LiveFastPUBGM", audd_stream_callback_song_get_song_link(song));
    TEST_ASSERT_EQUAL_STRING("\"00:42\"", audd_stream_callback_song_extra(song, "timecode"));
    TEST_ASSERT_EQUAL_INT(1, (int)audd_stream_callback_match_alternatives_count(match));
    TEST_ASSERT_EQUAL_STRING("Live Fast (Cover)", audd_stream_callback_song_get_title(
        audd_stream_callback_match_get_alternative(match, 0)));

    play = audd_stream_plays_page_at(page, 1); /* a stream with callbacks=before */
    TEST_ASSERT_EQUAL_INT(0, audd_stream_callback_match_get_play_length(audd_stream_play_get_match(play)));
    TEST_ASSERT_EQUAL_STRING("NOG841903010", audd_stream_callback_song_get_isrc(song_of(play)));
    TEST_ASSERT_EQUAL_STRING("886447859193", audd_stream_callback_song_get_upc(song_of(play)));

    play = audd_stream_plays_page_at(page, 2); /* a song from the account's own catalog */
    TEST_ASSERT_EQUAL_INT(1, audd_stream_callback_song_has_audio_id(song_of(play)));
    TEST_ASSERT_EQUAL_INT(146, audd_stream_callback_song_get_audio_id(song_of(play)));
    TEST_ASSERT_NULL(audd_stream_callback_song_get_artist(song_of(play)));
    audd_stream_plays_page_free(page);
}

void test_a_page_sends_only_what_was_given(void)
{
    const audd_streams_plays_page_options_t none = {0};
    const audd_streams_plays_page_options_t empty = { .order = "", .cursor = "" };
    const audd_streams_plays_page_options_t next = { .limit = 5, .cursor = "abc" };
    const int long_ids[] = {INT_MIN, INT_MIN};
    const audd_streams_plays_page_options_t ids = { .radio_ids = long_ids, .radio_id_count = 2 };
    answer(200, PLAYS("", "null"));
    audd_stream_plays_page_free(get_page(NULL));
    audd_stream_plays_page_free(get_page(&none));
    audd_stream_plays_page_free(get_page(&empty));
    audd_stream_plays_page_free(get_page(&next));
    audd_stream_plays_page_free(get_page(&ids));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/", asked(0));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/", asked(1));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/", asked(2));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ limit=5 cursor=abc", asked(3));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ radio_id=-2147483648,-2147483648", asked(4));
}

void test_a_page_tolerates_wrong_types(void)
{
    answer(200, PLAYS("\"no play\"," ODD_PLAY ",{\"play_id\":\"pl_1\",\"start_time\":4102444800}", "7"));
    audd_stream_plays_page_t *page = get_page(NULL);
    TEST_ASSERT_EQUAL_STRING("7", audd_stream_plays_page_get_next_cursor(page));
    TEST_ASSERT_EQUAL_INT(2, (int)audd_stream_plays_page_count(page));

    const audd_stream_play_t *play = audd_stream_plays_page_at(page, 0);
    const audd_stream_callback_match_t *match = audd_stream_play_get_match(play);
    TEST_ASSERT_EQUAL_STRING("5", audd_stream_play_get_play_id(play));
    TEST_ASSERT_EQUAL_INT64(1797762703, audd_stream_play_get_start_time(play));
    TEST_ASSERT_EQUAL_INT64(7, audd_stream_callback_match_get_radio_id(match));
    TEST_ASSERT_EQUAL_STRING("1", audd_stream_callback_match_get_timestamp(match));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_callback_match_get_play_length(match));
    TEST_ASSERT_EQUAL_STRING(ODD_PLAY, audd_stream_callback_match_raw_response(match));
    TEST_ASSERT_EQUAL_INT(87, audd_stream_callback_song_get_score(song_of(play)));
    TEST_ASSERT_EQUAL_STRING("50", audd_stream_callback_song_get_artist(song_of(play)));
    TEST_ASSERT_NULL(audd_stream_callback_song_get_title(song_of(play)));
    TEST_ASSERT_EQUAL_INT(0, (int)audd_stream_callback_match_alternatives_count(match));
    TEST_ASSERT_EQUAL_STRING("{\"a\":1}", audd_stream_play_extra(play, "new_field"));
    TEST_ASSERT_NULL(audd_stream_play_extra(play, "no_field"));
    static const char *const with_getters[] = {
        "play_id", "start_time", "radio_id", "timestamp", "play_length", "results",
    };
    for (size_t i = 0; i < sizeof(with_getters) / sizeof(with_getters[0]); ++i) {
        TEST_ASSERT_NULL_MESSAGE(audd_stream_play_extra(play, with_getters[i]), with_getters[i]);
    }

    play = audd_stream_plays_page_at(page, 1); /* without a song */
    TEST_ASSERT_EQUAL_STRING("pl_1", audd_stream_play_get_play_id(play));
    TEST_ASSERT_EQUAL_INT64(4102444800, audd_stream_play_get_start_time(play)); /* in 2100 */
    TEST_ASSERT_NOT_NULL(song_of(play));
    TEST_ASSERT_NULL(audd_stream_callback_song_get_artist(song_of(play)));
    TEST_ASSERT_EQUAL_INT(0, (int)audd_stream_callback_match_alternatives_count(audd_stream_play_get_match(play)));
    audd_stream_plays_page_free(page);
}

void test_an_answer_without_plays_is_an_empty_page(void)
{
    static const char *const bodies[] = {
        PLAYS("", "null"), PLAYS("", "\"\""), SUCCESS("{\"plays\":\"none\",\"next_cursor\":{\"a\":1}}"),
        SUCCESS("{\"plays\":{\"a\":{}}}"), SUCCESS("{}"), SUCCESS("[]"), SUCCESS("null"), "{\"status\":\"success\"}",
    };
    audd_set_allocator(&counting);
    for (size_t i = 0; i < sizeof(bodies) / sizeof(bodies[0]); ++i) {
        answer(200, bodies[i]);
        audd_stream_plays_page_t *page = get_page(NULL);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, (int)audd_stream_plays_page_count(page), bodies[i]);
        TEST_ASSERT_NULL_MESSAGE(audd_stream_plays_page_at(page, 0), bodies[i]);
        TEST_ASSERT_NULL_MESSAGE(audd_stream_plays_page_get_next_cursor(page), bodies[i]);
        audd_stream_plays_page_free(page);
    }
}

void test_the_errors_of_the_api(void)
{
    char no_page = 0;
    audd_stream_plays_page_t *page = (audd_stream_plays_page_t *)(void *)&no_page;
    answer(200, API_ERROR(612, "Getting stream plays failed: " TOO_LONG));
    answer(200, API_ERROR(904, "Getting stream plays failed: getStreamPlays is not available with your api_token."));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_REQUEST, audd_streams_plays_page(client, NULL, &page));
    TEST_ASSERT_NULL(page);
    TEST_ASSERT_EQUAL_INT(612, audd_last_error_code(client));
    TEST_ASSERT_NOT_NULL(strstr(audd_last_error_message(client), "at most 92 days"));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_SUBSCRIPTION, audd_streams_plays_page(client, NULL, &page));
    TEST_ASSERT_EQUAL_INT(904, audd_last_error_code(client));
}

/* ---------------- all plays ---------------- */

typedef struct {
    char seen[600]; /* for each play: its ID, "@", and how many requests there were by then */
    int  count;
    int  stop_at;   /* the play that ends it; 0: none */
    int  close_at;  /* the play at which the client is closed; 0: none */
} plays_t;

static int on_play(const audd_stream_play_t *play, void *user_data)
{
    plays_t *plays = (plays_t *)user_data;
    size_t n = strlen(plays->seen);
    TEST_ASSERT_TRUE_MESSAGE(plays->stop_at == 0 || plays->count < plays->stop_at, "a play after the end");
    snprintf(plays->seen + n, sizeof(plays->seen) - n, "%s@%d ",
             audd_stream_play_get_play_id(play), mock_request_count(&server));
    ++plays->count;
    if (plays->count == plays->close_at) audd_client_close(client);
    return plays->count == plays->stop_at ? -1 : 0;
}

void test_all_plays_come_page_by_page(void)
{
    const int radio_id = 7;
    const audd_streams_plays_options_t options = {
        .radio_ids = &radio_id, .radio_id_count = 1, .from_time = START, .to_time = START + DAY, .page_size = 2,
    };
    plays_t plays = {0};
    answer(200, PLAYS(PLAY_1 "," PLAY_2, "\"one\""));
    answer(200, PLAYS("", "\"two\"")); /* not the end */
    answer(200, PLAYS(PLAY_3, "null"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    TEST_ASSERT_EQUAL_STRING("pl_47960ecf3bd0259a@1 pl_1c05a7e2f4b8d913@1 pl_5e21bb07c96f3a48@3 ", plays.seen);
    TEST_ASSERT_EQUAL_INT(3, mock_request_count(&server));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ radio_id=7 from_time=1797724800 to_time=1797811200"
                             " order=asc limit=2", asked(0));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ limit=2 cursor=one", asked(1));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ limit=2 cursor=two", asked(2));
}

void test_all_plays_without_options(void)
{
    const audd_streams_plays_options_t none = {0};
    plays_t plays = {0};
    answer(200, PLAYS(PLAY_1 "," PLAY_2 "," PLAY_3, "null"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, NULL, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &none, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(6, plays.count);
    TEST_ASSERT_EQUAL_INT(2, mock_request_count(&server));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ order=asc limit=100", asked(0));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ order=asc limit=100", asked(1));
}

void test_on_play_can_stop(void)
{
    const audd_streams_plays_options_t year = { .from_time = START, .to_time = START + 365 * DAY };
    plays_t at_once = { .stop_at = 1 }, after_the_page = { .stop_at = 2 };
    answer(200, PLAYS(PLAY_1 "," PLAY_2, "\"one\""));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &year, on_play, &at_once));
    TEST_ASSERT_EQUAL_INT(1, at_once.count);
    TEST_ASSERT_EQUAL_INT(1, mock_request_count(&server));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &year, on_play, &after_the_page));
    TEST_ASSERT_EQUAL_INT(2, after_the_page.count);
    TEST_ASSERT_EQUAL_INT(2, mock_request_count(&server)); /* none for a page that nobody needs */
}

void test_an_error_ends_it(void)
{
    plays_t plays = {0};
    answer(200, PLAYS(PLAY_1 "," PLAY_2, "\"one\""));
    answer(200, API_ERROR(903, "Getting stream plays failed: the api_token is disabled."));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_AUTHENTICATION, audd_streams_plays(client, NULL, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(903, audd_last_error_code(client));
    TEST_ASSERT_EQUAL_INT(2, plays.count);
    TEST_ASSERT_EQUAL_INT(2, mock_request_count(&server));
}

void test_closing_the_client_ends_it(void)
{
    plays_t plays = { .close_at = 1 };
    answer(200, PLAYS(PLAY_1 "," PLAY_2, "null"));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_CLOSED, audd_streams_plays(client, NULL, on_play, &plays));
    TEST_ASSERT_EQUAL_STRING("audd: client closed", audd_last_error_message(client));
    TEST_ASSERT_EQUAL_INT(1, plays.count);
}

/* The request asks for a new range; without `to` if that's 0. */
static void expect_range(int request, long long from, long long to, const char *order)
{
    char expected[200], until[40] = "";
    if (to != 0) snprintf(until, sizeof(until), " to_time=%lld", to);
    snprintf(expected, sizeof(expected), "/getStreamPlays/ from_time=%lld%s order=%s limit=100", from, until, order);
    TEST_ASSERT_EQUAL_STRING(expected, asked(request));
}

void test_a_long_range_is_asked_for_in_parts(void)
{
    const long long part = 90 * DAY, end = START + 400 * DAY + 5;
    audd_streams_plays_options_t options = { .from_time = START, .to_time = end };
    plays_t plays = {0};
    answer(200, PLAYS(PLAY_1, "\"one\""));
    answer(200, PLAYS(PLAY_2, "null"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(6, plays.count);
    TEST_ASSERT_EQUAL_INT(6, mock_request_count(&server));
    expect_range(0, START, START + part, "asc");
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ limit=100 cursor=one", asked(1));
    expect_range(2, START + part, START + 2 * part, "asc");
    expect_range(3, START + 2 * part, START + 3 * part, "asc");
    expect_range(4, START + 3 * part, START + 4 * part, "asc");
    expect_range(5, START + 4 * part, end, "asc");

    options.order = "desc"; /* the newest part first */
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(11, mock_request_count(&server));
    expect_range(6, START + 4 * part, end, "desc");
    expect_range(7, START + 3 * part, START + 4 * part, "desc");
    expect_range(8, START + 2 * part, START + 3 * part, "desc");
    expect_range(9, START + part, START + 2 * part, "desc");
    expect_range(10, START, START + part, "desc");
}

/* After a split, the last part is longer than a day: it begins in the past even
 * if the clock here is fast. */
void test_a_range_of_up_to_91_days_is_not_split(void)
{
    const long long part = 90 * DAY;
    audd_streams_plays_options_t options = { .from_time = START, .to_time = START + 91 * DAY };
    plays_t plays = {0};
    answer(200, PLAYS("", "null"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(1, mock_request_count(&server));
    expect_range(0, START, START + 91 * DAY, "asc");

    ++options.to_time;
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(3, mock_request_count(&server));
    expect_range(1, START, START + part, "asc");
    expect_range(2, START + part, START + 91 * DAY + 1, "asc");

    options.to_time = START + part + 91 * DAY;
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(5, mock_request_count(&server));
    expect_range(3, START, START + part, "asc");
    expect_range(4, START + part, START + part + 91 * DAY, "asc");

    options.to_time = START - 1; /* wrong, and the API says so */
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(6, mock_request_count(&server));
    expect_range(5, START, START - 1, "asc");
}

/* Without to_time, the API's own clock says when it's now. */
void test_a_range_until_now(void)
{
    const long long part = 90 * DAY, since = (long long)time(NULL) - 2 * part - 5;
    audd_streams_plays_options_t options = { .from_time = since };
    plays_t plays = {0};
    answer(200, PLAYS("", "null"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    options.order = "desc";
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    options.from_time = since + part; /* 90 days and 5 seconds */
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    TEST_ASSERT_EQUAL_INT(5, mock_request_count(&server));
    expect_range(0, since, since + part, "asc");
    expect_range(1, since + part, 0, "asc");
    expect_range(2, since + part, 0, "desc");
    expect_range(3, since, since + part, "desc");
    expect_range(4, since + part, 0, "desc");
}

void test_the_longest_range(void)
{
    const long long largest = 100000000000, years_100 = 36525LL * DAY;
    audd_streams_plays_options_t options = { .from_time = START, .to_time = START + years_100, .order = "desc" };
    plays_t to_the_end = { .stop_at = 1 }, from_the_end = {0};
    answer(200, PLAYS(PLAY_1, "null"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &to_the_end));
    expect_range(0, START + 405LL * 90 * DAY, START + years_100, "desc");

    options.from_time = largest;
    options.to_time = 1; /* wrong, and the API says so */
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &from_the_end));
    TEST_ASSERT_EQUAL_INT(2, mock_request_count(&server));
    expect_range(1, largest, 1, "desc");
}

/* ---------------- the report ---------------- */

static const audd_streams_report_options_t ONE_DAY = { .from_time = START, .to_time = START + DAY };

void test_a_report_has_typed_rows(void)
{
    const int radio_id = 7;
    audd_streams_report_options_t options = ONE_DAY;
    options.radio_ids = &radio_id;
    options.radio_id_count = 1;
    options.group_by = "stream,song,day";
    options.timezone = "Europe/Berlin";
    audd_stream_report_t *report = NULL;
    answer(200, SUCCESS("{\"rows\":[" ROW_1 "," ROW_2 "]}"));
    audd_set_allocator(&counting);
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_report(client, &options, &report));
    TEST_ASSERT_EQUAL_STRING("/getStreamReport/ radio_id=7 from_time=1797724800 to_time=1797811200"
                             " group_by=stream,song,day timezone=Europe/Berlin", asked(0));
    TEST_ASSERT_EQUAL_INT(2, (int)audd_stream_report_count(report));
    TEST_ASSERT_NULL(audd_stream_report_at(report, 2));

    const audd_stream_report_row_t *row = audd_stream_report_at(report, 0);
    TEST_ASSERT_EQUAL_INT64(7, audd_stream_report_row_get_radio_id(row));
    TEST_ASSERT_EQUAL_STRING("2026-12-20", audd_stream_report_row_get_date(row));
    TEST_ASSERT_EQUAL_STRING("Alan Walker, A$AP Rocky", audd_stream_report_row_get_artist(row));
    TEST_ASSERT_EQUAL_STRING("Live Fast (PUBGM)", audd_stream_report_row_get_title(row));
    TEST_ASSERT_EQUAL_STRING("Live Fast (PUBGM) - Single", audd_stream_report_row_get_album(row));
    TEST_ASSERT_EQUAL_STRING("MER Recordings", audd_stream_report_row_get_label(row));
    TEST_ASSERT_EQUAL_STRING("NOG841903010", audd_stream_report_row_get_isrc(row));
    TEST_ASSERT_EQUAL_STRING("886447859193", audd_stream_report_row_get_upc(row));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_report_row_has_audio_id(row));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_report_row_get_audio_id(row));
    TEST_ASSERT_EQUAL_INT(14, audd_stream_report_row_get_plays(row));
    TEST_ASSERT_EQUAL_INT(1554, audd_stream_report_row_get_play_length(row));

    row = audd_stream_report_at(report, 1);
    TEST_ASSERT_EQUAL_STRING("", audd_stream_report_row_get_artist(row));
    TEST_ASSERT_EQUAL_INT(1, audd_stream_report_row_has_audio_id(row));
    TEST_ASSERT_EQUAL_INT(146, audd_stream_report_row_get_audio_id(row));
    TEST_ASSERT_EQUAL_INT(2, audd_stream_report_row_get_plays(row));
    audd_stream_report_free(report);
}

void test_a_report_sends_only_what_was_given(void)
{
    audd_stream_report_t *report = NULL;
    answer(200, SUCCESS("{\"rows\":[]}"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_report(client, &ONE_DAY, &report));
    TEST_ASSERT_EQUAL_STRING("/getStreamReport/ from_time=1797724800 to_time=1797811200", asked(0));
    audd_stream_report_free(report);
}

void test_a_report_tolerates_wrong_types(void)
{
    audd_stream_report_t *report = NULL;
    answer(200, SUCCESS("{\"rows\":[{\"radio_id\":\"4102444800\",\"artist\":50,\"title\":[1],\"upc\":886447859193,"
                        "\"audio_id\":\"146\",\"plays\":\"3\",\"play_length\":null,\"new_field\":[1]},\"no row\",{}]}"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_report(client, &ONE_DAY, &report));
    TEST_ASSERT_EQUAL_INT(2, (int)audd_stream_report_count(report));

    const audd_stream_report_row_t *row = audd_stream_report_at(report, 0);
    TEST_ASSERT_EQUAL_INT64(4102444800, audd_stream_report_row_get_radio_id(row));
    TEST_ASSERT_EQUAL_STRING("50", audd_stream_report_row_get_artist(row));
    TEST_ASSERT_EQUAL_STRING("", audd_stream_report_row_get_title(row));
    TEST_ASSERT_EQUAL_STRING("886447859193", audd_stream_report_row_get_upc(row));
    TEST_ASSERT_EQUAL_INT(146, audd_stream_report_row_get_audio_id(row));
    TEST_ASSERT_EQUAL_INT(3, audd_stream_report_row_get_plays(row));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_report_row_get_play_length(row));
    TEST_ASSERT_EQUAL_STRING("[1]", audd_stream_report_row_extra(row, "new_field"));
    static const char *const with_getters[] = {
        "radio_id", "artist", "title", "upc", "audio_id", "plays", "play_length",
    };
    for (size_t i = 0; i < sizeof(with_getters) / sizeof(with_getters[0]); ++i) {
        TEST_ASSERT_NULL_MESSAGE(audd_stream_report_row_extra(row, with_getters[i]), with_getters[i]);
    }

    row = audd_stream_report_at(report, 1); /* a text without a value is "" */
    TEST_ASSERT_EQUAL_INT64(0, audd_stream_report_row_get_radio_id(row));
    TEST_ASSERT_EQUAL_STRING("", audd_stream_report_row_get_date(row));
    TEST_ASSERT_EQUAL_STRING("", audd_stream_report_row_get_artist(row));
    TEST_ASSERT_EQUAL_STRING("", audd_stream_report_row_get_album(row));
    TEST_ASSERT_EQUAL_STRING("", audd_stream_report_row_get_label(row));
    TEST_ASSERT_EQUAL_STRING("", audd_stream_report_row_get_isrc(row));
    TEST_ASSERT_EQUAL_STRING("", audd_stream_report_row_get_upc(row));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_report_row_get_plays(row));
    audd_stream_report_free(report);

    static const char *const bodies[] = { SUCCESS("{\"rows\":{\"a\":{}}}"), SUCCESS("{}"), SUCCESS("null") };
    for (size_t i = 0; i < sizeof(bodies) / sizeof(bodies[0]); ++i) {
        answer(200, bodies[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(AUDD_OK, audd_streams_report(client, &ONE_DAY, &report), bodies[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, (int)audd_stream_report_count(report), bodies[i]);
        TEST_ASSERT_NULL_MESSAGE(audd_stream_report_at(report, 0), bodies[i]);
        audd_stream_report_free(report);
    }
}

void test_a_report_that_fails(void)
{
    char no_report = 0;
    audd_stream_report_t *report = (audd_stream_report_t *)(void *)&no_report;
    answer(200, API_ERROR(612, "Getting the airplay report failed: " TOO_LONG));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_REQUEST, audd_streams_report(client, &ONE_DAY, &report));
    TEST_ASSERT_NULL(report);
    TEST_ASSERT_EQUAL_INT(612, audd_last_error_code(client));
}

/* ---------------- the report as a file ---------------- */

static audd_stream_report_file_t *get_file(const audd_streams_report_options_t *options, const char *format)
{
    audd_stream_report_file_t *file = NULL;
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_report_file(client, options, format, &file));
    TEST_ASSERT_NOT_NULL(file);
    return file;
}

void test_a_report_file(void)
{
    static const char csv[] = "radio_id,artist\r\n7,\"Bj\xc3\xb6rk\"\r\n";
    static const char xlsx[] = "PK\003\004\377\0\0more\0";
    static const audd_allocator_t without_realloc = { count_malloc, count_free, NULL };
    const int radio_ids[] = {7, 8};
    audd_streams_report_options_t options = ONE_DAY;
    options.timezone = "UTC";
    answer(200, csv)->headers =
        CSV_TYPE "Content-Disposition: attachment; filename=\"audd-airplay-20261220-20261220.csv\"\r\n";
    mock_more_t *more = answer(200, xlsx);
    more->headers = XLSX_TYPE;
    more->length = sizeof(xlsx);
    audd_set_allocator(&without_realloc); /* the bytes are then freed in another way than the rest */

    audd_stream_report_file_t *file = get_file(&options, "csv");
    TEST_ASSERT_EQUAL_STRING("/getStreamReport/ from_time=1797724800 to_time=1797811200"
                             " timezone=UTC format=csv", asked(0));
    TEST_ASSERT_EQUAL_STRING("audd-airplay-20261220-20261220.csv", audd_stream_report_file_get_filename(file));
    TEST_ASSERT_EQUAL_INT(sizeof(csv) - 1, (int)audd_stream_report_file_get_size(file));
    TEST_ASSERT_EQUAL_MEMORY(csv, audd_stream_report_file_get_data(file), sizeof(csv) - 1);
    audd_stream_report_file_free(file);

    options = ONE_DAY;
    options.radio_ids = radio_ids;
    options.radio_id_count = 2;
    options.group_by = "song";
    file = get_file(&options, "xlsx");
    TEST_ASSERT_EQUAL_STRING("/getStreamReport/ radio_id=7,8 from_time=1797724800 to_time=1797811200"
                             " group_by=song format=xlsx", asked(1));
    TEST_ASSERT_EQUAL_STRING("audd-airplay.xlsx", audd_stream_report_file_get_filename(file));
    TEST_ASSERT_EQUAL_INT(sizeof(xlsx), (int)audd_stream_report_file_get_size(file));
    TEST_ASSERT_EQUAL_MEMORY(xlsx, audd_stream_report_file_get_data(file), sizeof(xlsx));
    audd_stream_report_file_free(file);
}

void test_the_name_of_a_report_file(void)
{
    static const struct { const char *header, *name; } cases[] = {
        { "attachment; filename=plain.csv", "plain.csv" },
        { "attachment; filename=plain.csv; size=1", "plain.csv" },
        { "attachment; filename=\"with a space.csv\"; size=1", "with a space.csv" },
        { "attachment; filename=\"../../etc/name.csv\"", "name.csv" },
        { "attachment; filename=\"C:\\folder\\name.csv\"", "name.csv" },
        { "attachment; filename=\"..name.csv. \"", "name.csv" },
        { "attachment; filename=\"folder/\"", "audd-airplay.csv" },
        { "attachment; filename=\"..\"", "audd-airplay.csv" },
        { "attachment; filename=\"\"", "audd-airplay.csv" },
        { "attachment; filename=", "audd-airplay.csv" },
        { "attachment", "audd-airplay.csv" },
    };
    char headers[200];
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        snprintf(headers, sizeof(headers), CSV_TYPE "Content-Disposition: %s\r\n", cases[i].header);
        answer(200, "x")->headers = headers;
        audd_stream_report_file_t *file = get_file(&ONE_DAY, "csv");
        TEST_ASSERT_EQUAL_STRING_MESSAGE(cases[i].name, audd_stream_report_file_get_filename(file), cases[i].header);
        audd_stream_report_file_free(file);
    }
}

void test_what_is_no_report_file(void)
{
    static const struct { int status; const char *headers, *body; audd_error_t error; int code; } cases[] = {
        { 200, NULL, API_ERROR(612, TOO_LONG), AUDD_ERR_INVALID_REQUEST, 612 },
        { 200, "X-Other: 1\r\n", API_ERROR(904, "x"), AUDD_ERR_SUBSCRIPTION, 904 },
        { 200, NULL, SUCCESS("{\"rows\":[" ROW_1 "]}"), AUDD_ERR_SERIALIZATION, 0 },
        { 200, "Content-Type: Application/JSON;charset=utf-8\r\n", SUCCESS("{}"), AUDD_ERR_SERIALIZATION, 0 },
        { 200, "Content-Type: application/json\r\n", "radio_id,artist\r\n", AUDD_ERR_SERIALIZATION, 0 },
        { 200, "Content-Type: text/html\r\n", "<html>Sign in to this network</html>", AUDD_ERR_SERIALIZATION, 0 },
        { 200, "Content-Type: text/html; charset=utf-8\r\n", "<html></html>", AUDD_ERR_SERIALIZATION, 0 },
        { 200, "X-Other: 1\r\n", "radio_id,artist\r\n", AUDD_ERR_SERIALIZATION, 0 },
        { 404, CSV_TYPE, "radio_id,artist\r\n", AUDD_ERR_SERVER, 0 },
    };
    char no_file = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        audd_stream_report_file_t *file = (audd_stream_report_file_t *)(void *)&no_file;
        answer(cases[i].status, cases[i].body)->headers = cases[i].headers;
        TEST_ASSERT_EQUAL_INT_MESSAGE(cases[i].error, audd_streams_report_file(client, &ONE_DAY, "csv", &file),
                                      cases[i].body);
        TEST_ASSERT_NULL_MESSAGE(file, cases[i].body);
        TEST_ASSERT_EQUAL_INT_MESSAGE(cases[i].code, audd_last_error_code(client), cases[i].body);
        TEST_ASSERT_TRUE_MESSAGE(audd_last_error_message(client)[0] != '\0', cases[i].body);
    }
}

/* ---------------- repeating, time limits, memory ---------------- */

void test_reads_are_repeated(void)
{
    audd_stream_report_t *report = NULL;
    answer(429, "");
    answer(200, PLAYS(PLAY_1, "null"));
    audd_stream_plays_page_free(get_page(NULL));
    TEST_ASSERT_EQUAL_INT(2, mock_request_count(&server));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/", asked(1));

    answer(429, "");
    answer(200, SUCCESS("{\"rows\":[]}"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_report(client, &ONE_DAY, &report));
    audd_stream_report_free(report);
    TEST_ASSERT_EQUAL_INT(4, mock_request_count(&server));

    answer(429, "");
    answer(200, "x")->headers = CSV_TYPE;
    audd_stream_report_file_free(get_file(&ONE_DAY, "csv"));
    TEST_ASSERT_EQUAL_INT(6, mock_request_count(&server));
}

/* The API gives up after 1 minute for plays and after 2 minutes for a report. */
void test_the_time_limits_are_above_the_api_s_own(void)
{
    TEST_ASSERT_EQUAL_INT(90, (int)audd_streams_timeout("/getStreamPlays/", 60));
    TEST_ASSERT_EQUAL_INT(150, (int)audd_streams_timeout("/getStreamReport/", 60));
    TEST_ASSERT_EQUAL_INT(300, (int)audd_streams_timeout("/getStreamPlays/", 300));
    TEST_ASSERT_EQUAL_INT(60, (int)audd_streams_timeout("/getStreams/", 60));

    new_client(1); /* seconds, and the answers need longer */
    answer(200, PLAYS("", "null"))->delay_ms = 1500;
    mock_more_t *more = answer(200, "x");
    more->headers = CSV_TYPE;
    more->delay_ms = 1500;
    audd_stream_plays_page_free(get_page(NULL));
    audd_stream_report_file_free(get_file(&ONE_DAY, "csv"));
    TEST_ASSERT_EQUAL_INT(2, mock_request_count(&server));
}

/* Lets each allocation of a call fail once. `call` checks and frees its result.
 * The last `own` allocations are the ones that come after the answer was read. */
static void without_memory(audd_error_t (*call)(void), int own)
{
    int out_of_memory = 0; /* times in a row */
    audd_set_allocator(&counting);
    for (int n = 1;; ++n) {
        const int before = blocks;
        allocated = 0;
        fail_at = n;
        const audd_error_t error = call();
        fail_at = 0;
        TEST_ASSERT_EQUAL_INT_MESSAGE(before, blocks, "a block wasn't freed");
        if (allocated < n) {
            TEST_ASSERT_EQUAL_INT(AUDD_OK, error);
            break;
        }
        out_of_memory = error == AUDD_ERR_OUT_OF_MEMORY ? out_of_memory + 1 : 0;
        if (error == AUDD_ERR_OUT_OF_MEMORY) {
            TEST_ASSERT_EQUAL_STRING("audd: out of memory", audd_last_error_message(client));
        }
    }
    TEST_ASSERT_GREATER_OR_EQUAL_INT(own, out_of_memory);
}

static int check_play(const audd_stream_play_t *play, void *count)
{
    const audd_stream_callback_match_t *match = audd_stream_play_get_match(play);
    const audd_stream_callback_song_t *song = song_of(play);
    TEST_ASSERT_TRUE_MESSAGE(*(int *)count < 3, "a play after the end");
    if (*(int *)count % 2 == 0) {
        TEST_ASSERT_EQUAL_STRING("pl_47960ecf3bd0259a", audd_stream_play_get_play_id(play));
        TEST_ASSERT_EQUAL_STRING("2026-12-20 10:31:43", audd_stream_callback_match_get_timestamp(match));
        TEST_ASSERT_EQUAL_STRING(PLAY_1, audd_stream_callback_match_raw_response(match));
        TEST_ASSERT_EQUAL_STRING("Live Fast (PUBGM)", audd_stream_callback_song_get_album(song));
        TEST_ASSERT_EQUAL_STRING("MER Recordings", audd_stream_callback_song_get_label(song));
        TEST_ASSERT_EQUAL_INT(1, (int)audd_stream_callback_match_alternatives_count(match));
        TEST_ASSERT_EQUAL_STRING("Live Fast (Cover)", audd_stream_callback_song_get_title(
            audd_stream_callback_match_get_alternative(match, 0)));
    } else {
        TEST_ASSERT_EQUAL_STRING("5", audd_stream_play_get_play_id(play));
        TEST_ASSERT_EQUAL_STRING("1", audd_stream_callback_match_get_timestamp(match));
        TEST_ASSERT_EQUAL_STRING("50", audd_stream_callback_song_get_artist(song));
    }
    return ++*(int *)count == 3; /* the first one of the second page */
}

static audd_error_t call_plays(void)
{
    const int radio_id = 7;
    const char *extra[] = { "new", "1", NULL };
    const audd_streams_plays_options_t options = {
        .radio_ids = &radio_id, .radio_id_count = 1, .extra_parameters = extra,
    };
    int count = 0;
    const audd_error_t error = audd_streams_plays(client, &options, check_play, &count);
    if (error == AUDD_OK) TEST_ASSERT_EQUAL_INT(3, count);
    return error;
}

/* Keeps how many blocks there were with the first play of each page. */
static int count_blocks(const audd_stream_play_t *play, void *user_data)
{
    int *seen = (int *)user_data;
    TEST_ASSERT_TRUE_MESSAGE(seen[0] < 3, "a play after the end");
    if (strcmp(audd_stream_play_get_play_id(play), "5") != 0) seen[1 + seen[0]++] = blocks;
    return seen[0] == 3;
}

void test_only_one_page_is_in_memory(void)
{
    int seen[4] = {0};
    answer(200, PLAYS(PLAY_1 "," ODD_PLAY, "\"one\""));
    audd_set_allocator(&counting);
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, NULL, count_blocks, seen));
    TEST_ASSERT_EQUAL_INT(3, mock_request_count(&server));
    TEST_ASSERT_EQUAL_INT(seen[1], seen[2]);
    TEST_ASSERT_EQUAL_INT(seen[1], seen[3]);
}

static audd_error_t call_plays_page(void)
{
    int count = 0;
    audd_stream_plays_page_t *page = NULL;
    const audd_error_t error = audd_streams_plays_page(client, NULL, &page);
    if (error != AUDD_OK) {
        TEST_ASSERT_NULL(page);
        return error;
    }
    TEST_ASSERT_EQUAL_STRING("one", audd_stream_plays_page_get_next_cursor(page));
    TEST_ASSERT_EQUAL_INT(2, (int)audd_stream_plays_page_count(page));
    (void)check_play(audd_stream_plays_page_at(page, 0), &count);
    (void)check_play(audd_stream_plays_page_at(page, 1), &count);
    audd_stream_plays_page_free(page);
    return AUDD_OK;
}

static audd_error_t call_report(void)
{
    audd_stream_report_t *report = NULL;
    const audd_error_t error = audd_streams_report(client, &ONE_DAY, &report);
    if (error != AUDD_OK) {
        TEST_ASSERT_NULL(report);
        return error;
    }
    TEST_ASSERT_EQUAL_INT(2, (int)audd_stream_report_count(report));
    TEST_ASSERT_EQUAL_STRING("50", audd_stream_report_row_get_artist(audd_stream_report_at(report, 1)));
    TEST_ASSERT_EQUAL_STRING("", audd_stream_report_row_get_title(audd_stream_report_at(report, 1)));
    audd_stream_report_free(report);
    return AUDD_OK;
}

static audd_error_t call_report_file(void)
{
    audd_stream_report_file_t *file = NULL;
    const audd_error_t error = audd_streams_report_file(client, &ONE_DAY, "csv", &file);
    if (error != AUDD_OK) {
        TEST_ASSERT_NULL(file);
        return error;
    }
    TEST_ASSERT_EQUAL_STRING("name.csv", audd_stream_report_file_get_filename(file));
    TEST_ASSERT_EQUAL_INT(1, (int)audd_stream_report_file_get_size(file));
    audd_stream_report_file_free(file);
    return AUDD_OK;
}

void test_every_allocation_can_fail(void)
{
    answer(200, PLAYS(PLAY_1 "," ODD_PLAY, "\"one\""));
    without_memory(call_plays_page, 25);
    without_memory(call_plays, 25);
}

void test_every_allocation_for_a_report_can_fail(void)
{
    answer(200, SUCCESS("{\"rows\":[" ROW_1 ",{\"artist\":50}]}"));
    without_memory(call_report, 3);
}

void test_every_allocation_for_a_report_file_can_fail(void)
{
    answer(200, "x")->headers =
        CSV_TYPE "Content-Disposition: attachment; filename=\"name.csv\"\r\nX-Request-Id: 1\r\n";
    without_memory(call_report_file, 2);
}

/* ---------------- the others ---------------- */

void test_extra_parameters(void)
{
    const int radio_id = 7;
    const char *extra[] = {
        "new", "1", "radio_id", "9", "from_time", "5", "to_time", "6", "order", "up", "limit", "5",
        "timezone", "Asia/Tokyo", "new", "2", "7", "a name like a value", NULL
    };
    audd_streams_plays_options_t all = {
        .radio_ids = &radio_id, .radio_id_count = 1, .from_time = START, .to_time = START + 100 * DAY,
        .extra_parameters = extra,
    };
    const audd_streams_plays_page_options_t one = { .cursor = "abc", .extra_parameters = extra };
    audd_streams_report_options_t options = ONE_DAY;
    audd_stream_report_t *report = NULL;
    plays_t plays = {0};
    options.timezone = "Europe/Berlin";
    options.extra_parameters = extra;
    answer(200, PLAYS(PLAY_1, "\"one\""));
    answer(200, PLAYS("", "null"));
    answer(200, PLAYS("", "null"));
    answer(200, PLAYS("", "null"));
    answer(200, SUCCESS("{\"rows\":[]}"));
    answer(200, "x")->headers = CSV_TYPE;
    audd_set_allocator(&counting);
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &all, on_play, &plays));
    audd_stream_plays_page_free(get_page(&one));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_report(client, &options, &report));
    audd_stream_report_free(report);
    audd_stream_report_file_free(get_file(&options, "csv"));

    /* Typed fields win. */
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ radio_id=7 from_time=1797724800 to_time=1805500800 order=asc limit=100"
                             " new=1 timezone=Asia/Tokyo new=2 7=a name like a value", asked(0));
    /* The cursor stands for the streams, the times and the order: the API refuses other values. */
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ limit=100 cursor=one new=1 timezone=Asia/Tokyo new=2"
                             " 7=a name like a value", asked(1));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ radio_id=7 from_time=1805500800 to_time=1806364800 order=asc limit=100"
                             " new=1 timezone=Asia/Tokyo new=2 7=a name like a value", asked(2));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ cursor=abc new=1 radio_id=9 from_time=5 to_time=6 order=up limit=5"
                             " timezone=Asia/Tokyo new=2 7=a name like a value", asked(3));
    TEST_ASSERT_EQUAL_STRING("/getStreamReport/ from_time=1797724800 to_time=1797811200 timezone=Europe/Berlin"
                             " new=1 radio_id=9 order=up limit=5 new=2 7=a name like a value", asked(4));
    TEST_ASSERT_EQUAL_STRING("/getStreamReport/ from_time=1797724800 to_time=1797811200 timezone=Europe/Berlin"
                             " format=csv new=1 radio_id=9 order=up limit=5 new=2 7=a name like a value", asked(5));
}

void test_extra_parameters_instead_of_typed_ones(void)
{
    const char *extra[] = { "radio_id", "9", NULL };
    const audd_streams_plays_options_t options = { .extra_parameters = extra };
    plays_t plays = {0};
    answer(200, PLAYS(PLAY_1, "\"one\""));
    answer(200, PLAYS("", "null"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_plays(client, &options, on_play, &plays));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ order=asc limit=100 radio_id=9", asked(0));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ limit=100 cursor=one", asked(1));
}

void test_extra_parameters_that_are_the_only_ones(void)
{
    const char *none[] = { NULL }, *a_key_without_value[] = { "new", "1", "other", NULL };
    audd_streams_plays_page_options_t options = { .extra_parameters = none };
    answer(200, PLAYS("", "null"));
    audd_set_allocator(&counting);
    audd_stream_plays_page_free(get_page(&options));
    options.extra_parameters = a_key_without_value;
    audd_stream_plays_page_free(get_page(&options));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/", asked(0));
    TEST_ASSERT_EQUAL_STRING("/getStreamPlays/ new=1", asked(1));
}

void test_nothing_is_no_crash(void)
{
    TEST_ASSERT_EQUAL_INT(0, (int)audd_stream_plays_page_count(NULL));
    TEST_ASSERT_NULL(audd_stream_plays_page_at(NULL, 0));
    TEST_ASSERT_NULL(audd_stream_plays_page_get_next_cursor(NULL));
    audd_stream_plays_page_free(NULL);
    TEST_ASSERT_NULL(audd_stream_play_get_play_id(NULL));
    TEST_ASSERT_EQUAL_INT64(0, audd_stream_play_get_start_time(NULL));
    TEST_ASSERT_NULL(audd_stream_play_get_match(NULL));
    TEST_ASSERT_NULL(audd_stream_play_extra(NULL, "new_field"));
    TEST_ASSERT_EQUAL_INT(0, (int)audd_stream_report_count(NULL));
    TEST_ASSERT_NULL(audd_stream_report_at(NULL, 0));
    audd_stream_report_free(NULL);
    TEST_ASSERT_EQUAL_INT64(0, audd_stream_report_row_get_radio_id(NULL));
    TEST_ASSERT_NULL(audd_stream_report_row_get_artist(NULL));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_report_row_has_audio_id(NULL));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_report_row_get_audio_id(NULL));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_report_row_get_plays(NULL));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_report_row_get_play_length(NULL));
    TEST_ASSERT_NULL(audd_stream_report_row_extra(NULL, "new_field"));
    TEST_ASSERT_NULL(audd_stream_report_file_get_data(NULL));
    TEST_ASSERT_EQUAL_INT(0, (int)audd_stream_report_file_get_size(NULL));
    TEST_ASSERT_NULL(audd_stream_report_file_get_filename(NULL));
    audd_stream_report_file_free(NULL);
}

void test_the_list_of_streams(void)
{
    audd_stream_list_t *list = NULL;
    answer(200, SUCCESS("[{\"radio_id\":7,\"url\":\"https://example.com/7\",\"stream_running\":true,"
                        "\"longpoll_category\":\"abbccdeee\"},\"no stream\",{\"radio_id\":8}]"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_list(client, &list));
    TEST_ASSERT_EQUAL_STRING("/getStreams/", asked(0));
    TEST_ASSERT_EQUAL_INT(2, (int)audd_stream_list_count(list));
    const audd_stream_t *stream = audd_stream_list_at(list, 0);
    TEST_ASSERT_EQUAL_INT(7, audd_stream_get_radio_id(stream));
    TEST_ASSERT_EQUAL_STRING("https://example.com/7", audd_stream_get_url(stream));
    TEST_ASSERT_EQUAL_INT(1, audd_stream_get_running(stream));
    TEST_ASSERT_EQUAL_STRING("abbccdeee", audd_stream_get_longpoll_category(stream));
    TEST_ASSERT_EQUAL_INT(8, audd_stream_get_radio_id(audd_stream_list_at(list, 1)));
    audd_stream_list_free(list);
}

int main(void)
{
    test_ignore_sigpipe();
    UNITY_BEGIN();
    RUN_TEST(test_a_page_has_typed_plays);
    RUN_TEST(test_a_page_sends_only_what_was_given);
    RUN_TEST(test_a_page_tolerates_wrong_types);
    RUN_TEST(test_an_answer_without_plays_is_an_empty_page);
    RUN_TEST(test_the_errors_of_the_api);
    RUN_TEST(test_all_plays_come_page_by_page);
    RUN_TEST(test_all_plays_without_options);
    RUN_TEST(test_on_play_can_stop);
    RUN_TEST(test_an_error_ends_it);
    RUN_TEST(test_closing_the_client_ends_it);
    RUN_TEST(test_a_long_range_is_asked_for_in_parts);
    RUN_TEST(test_a_range_of_up_to_91_days_is_not_split);
    RUN_TEST(test_a_range_until_now);
    RUN_TEST(test_the_longest_range);
    RUN_TEST(test_extra_parameters);
    RUN_TEST(test_extra_parameters_instead_of_typed_ones);
    RUN_TEST(test_extra_parameters_that_are_the_only_ones);
    RUN_TEST(test_a_report_has_typed_rows);
    RUN_TEST(test_a_report_sends_only_what_was_given);
    RUN_TEST(test_a_report_tolerates_wrong_types);
    RUN_TEST(test_a_report_that_fails);
    RUN_TEST(test_a_report_file);
    RUN_TEST(test_the_name_of_a_report_file);
    RUN_TEST(test_what_is_no_report_file);
    RUN_TEST(test_reads_are_repeated);
    RUN_TEST(test_the_time_limits_are_above_the_api_s_own);
    RUN_TEST(test_only_one_page_is_in_memory);
    RUN_TEST(test_every_allocation_can_fail);
    RUN_TEST(test_every_allocation_for_a_report_can_fail);
    RUN_TEST(test_every_allocation_for_a_report_file_can_fail);
    RUN_TEST(test_nothing_is_no_crash);
    RUN_TEST(test_the_list_of_streams);
    return UNITY_END();
}
