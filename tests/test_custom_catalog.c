/* test_custom_catalog.c — the songs of a custom catalog: listing and deleting
 * them, what all of its functions have in common, and an audio_id of any size.
 *
 * Every request goes to a mock server on 127.0.0.1. As a guard, https_proxy is
 * set to a closed local port. */
#include "audd.h"
#include "audd_internal.h"
#include "unity.h"
#include "mock_http_server.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BIG 5000000000LL
#define SUCCESS(result) "{\"status\":\"success\",\"result\":" result "}"
#define FAILURE(code) "{\"status\":\"error\",\"error\":{\"error_code\":" #code ",\"error_message\":\"a reason\"}}"

static mock_server_t server;
static audd_client_t *client;

static int allocated; /* how often */
static int blocks;    /* that aren't freed yet */
static int fail_at;   /* the allocation that fails; 0: none */

/* The memory isn't zeroed, as with malloc. */
static void *count_malloc(size_t size)
{
    void *p = ++allocated == fail_at ? NULL : malloc(size ? size : 1);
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

void setUp(void) {}

void tearDown(void)
{
    audd_client_free(client);
    client = NULL;
    if (server.port != 0) mock_server_stop(&server);
    memset(&server, 0, sizeof(server));
    audd_set_allocator(NULL);
}

static void new_client(int port, long backoff_ms)
{
    audd_client_free(client);
    audd_options_t options = audd_options_default();
    options.backoff_ms = backoff_ms;
    options.standard_timeout_seconds = 1; /* a request that needs more time has its own limit */
    client = audd_client_new("unit-test-token-9f3k", &options);
    TEST_ASSERT_NOT_NULL(client);
    char base[64];
    snprintf(base, sizeof(base), "http://127.0.0.1:%d", port);
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_client_set_api_base_for_testing(client, base));
}

/* A server that always answers like this, and a client for it. */
static void serve(int status, const char *body)
{
    if (server.port != 0) mock_server_stop(&server);
    memset(&server, 0, sizeof(server));
    server.script[0].status = status;
    server.script[0].body = body;
    server.nscript = 1;
    TEST_ASSERT_EQUAL_INT(0, mock_server_start(&server));
    new_client(server.port, 1);
}

static audd_error_t add_song(void) { return audd_custom_catalog_add_bytes(client, 7, "audio", 5); }
static audd_error_t delete_song(void) { return audd_custom_catalog_delete(client, 7); }
static audd_error_t list_songs(void)
{
    audd_catalog_song_list_t *songs = NULL;
    const audd_error_t e = audd_custom_catalog_list(client, &songs);
    TEST_ASSERT_TRUE((e == AUDD_OK) == (songs != NULL));
    audd_catalog_song_list_free(songs);
    return e;
}

typedef audd_error_t (*call_fn)(void);
static const call_fn calls[] = { add_song, list_songs, delete_song };

/* ---------------- list and delete ---------------- */

void test_list_returns_the_songs(void)
{
    serve(200, SUCCESS("[{\"audio_id\":7,\"duration_ms\":238034,\"added\":\"2026-12-30\"},"
                       "{\"audio_id\":5000000000,\"duration_ms\":215102}]"));
    audd_catalog_song_list_t *songs = NULL;
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_custom_catalog_list(client, &songs));
    TEST_ASSERT_EQUAL_INT(2, (int)audd_catalog_song_list_count(songs));
    const audd_catalog_song_t *first = audd_catalog_song_list_at(songs, 0);
    const audd_catalog_song_t *second = audd_catalog_song_list_at(songs, 1);
    TEST_ASSERT_EQUAL_INT64(7, audd_catalog_song_get_audio_id(first));
    TEST_ASSERT_EQUAL_INT64(238034, audd_catalog_song_get_duration_ms(first));
    TEST_ASSERT_EQUAL_STRING("\"2026-12-30\"", audd_catalog_song_extra(first, "added"));
    TEST_ASSERT_NULL(audd_catalog_song_extra(first, "audio_id"));
    TEST_ASSERT_NULL(audd_catalog_song_extra(first, "duration_ms"));
    TEST_ASSERT_EQUAL_INT64(BIG, audd_catalog_song_get_audio_id(second));
    TEST_ASSERT_EQUAL_INT64(215102, audd_catalog_song_get_duration_ms(second));
    TEST_ASSERT_NULL(audd_catalog_song_extra(second, "added"));
    TEST_ASSERT_NULL(audd_catalog_song_list_at(songs, 2));
    audd_catalog_song_list_free(songs);

    TEST_ASSERT_EQUAL_INT(1, mock_request_count(&server));
    TEST_ASSERT_NOT_NULL(strstr(server.reqs[0], "POST /list/ HTTP/1.1"));
    TEST_ASSERT_NOT_NULL(strstr(server.reqs[0], "unit-test-token-9f3k"));
    TEST_ASSERT_NULL(strstr(server.reqs[0], "audio_id"));
}

void test_list_is_empty_without_a_list(void)
{
    static const char *const answers[] = {
        SUCCESS("[]"), SUCCESS("null"), SUCCESS("\"nothing\""), SUCCESS("7"), SUCCESS("{}"),
        SUCCESS("{\"a\":{\"audio_id\":7}}"), "{\"status\":\"success\"}",
    };
    for (size_t i = 0; i < sizeof(answers) / sizeof(*answers); ++i) {
        serve(200, answers[i]);
        audd_catalog_song_list_t *songs = NULL;
        TEST_ASSERT_EQUAL_INT_MESSAGE(AUDD_OK, audd_custom_catalog_list(client, &songs), answers[i]);
        TEST_ASSERT_NOT_NULL(songs);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, (int)audd_catalog_song_list_count(songs), answers[i]);
        TEST_ASSERT_NULL(audd_catalog_song_list_at(songs, 0));
        audd_catalog_song_list_free(songs);
    }
}

void test_list_never_fails_over_an_odd_entry(void)
{
    serve(200, SUCCESS("[{\"audio_id\":\"7\",\"duration_ms\":\"238034\"},\"?\",null,[],{\"audio_id\":8,\"duration_ms\":{}}]"));
    audd_catalog_song_list_t *songs = NULL;
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_custom_catalog_list(client, &songs));
    TEST_ASSERT_EQUAL_INT(2, (int)audd_catalog_song_list_count(songs));
    const audd_catalog_song_t *first = audd_catalog_song_list_at(songs, 0);
    const audd_catalog_song_t *second = audd_catalog_song_list_at(songs, 1);
    TEST_ASSERT_EQUAL_INT64(7, audd_catalog_song_get_audio_id(first));
    TEST_ASSERT_EQUAL_INT64(238034, audd_catalog_song_get_duration_ms(first));
    TEST_ASSERT_EQUAL_INT64(8, audd_catalog_song_get_audio_id(second));
    TEST_ASSERT_EQUAL_INT64(0, audd_catalog_song_get_duration_ms(second));
    audd_catalog_song_list_free(songs);
}

void test_delete_sends_the_id(void)
{
    serve(200, SUCCESS("null"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_custom_catalog_delete(client, BIG));
    TEST_ASSERT_EQUAL_INT(1, mock_wait_requests(&server, 1, 2000));
    TEST_ASSERT_NOT_NULL(strstr(server.reqs[0], "POST /delete/ HTTP/1.1"));
    TEST_ASSERT_NOT_NULL(strstr(server.reqs[0], "name=\"audio_id\"\r\n\r\n5000000000\r\n"));
}

void test_nothing_to_read_is_not_a_crash(void)
{
    audd_catalog_song_list_free(NULL);
    TEST_ASSERT_EQUAL_INT(0, (int)audd_catalog_song_list_count(NULL));
    TEST_ASSERT_NULL(audd_catalog_song_list_at(NULL, 0));
    TEST_ASSERT_EQUAL_INT64(0, audd_catalog_song_get_audio_id(NULL));
    TEST_ASSERT_EQUAL_INT64(0, audd_catalog_song_get_duration_ms(NULL));
    TEST_ASSERT_NULL(audd_catalog_song_extra(NULL, "added"));
    TEST_ASSERT_EQUAL_INT64(0, audd_recognition_get_audio_id64(NULL));
    TEST_ASSERT_EQUAL_INT64(0, audd_enterprise_match_get_audio_id64(NULL));
    TEST_ASSERT_EQUAL_INT64(0, audd_stream_callback_song_get_audio_id64(NULL));

    audd_catalog_song_list_t *songs = NULL;
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_custom_catalog_list(NULL, &songs));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_custom_catalog_delete(NULL, 7));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_custom_catalog_add64(NULL, 7, "x"));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_custom_catalog_add_bytes64(NULL, 7, "x", 1));
    new_client(9, 1);
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_custom_catalog_list(client, NULL));
    TEST_ASSERT_NOT_NULL(strstr(audd_last_error_message(client), "out_list"));
}

/* Each allocation of a call fails once: nothing is left behind. Two of them make
 * the list, after the answer was read. */
void test_out_of_memory(void)
{
    static const int own[] = { 0, 2, 0 };
    audd_set_allocator(&counting);
    serve(200, SUCCESS("[{\"audio_id\":7,\"duration_ms\":238034},{\"audio_id\":8,\"duration_ms\":1}]"));
    for (size_t c = 0; c < sizeof(calls) / sizeof(*calls); ++c) {
        TEST_ASSERT_EQUAL_INT(AUDD_OK, calls[c]());
        const int before = blocks;
        int said = 0; /* times in a row */
        for (int n = 1; n < 500; ++n) {
            allocated = 0;
            fail_at = n;
            const audd_error_t e = calls[c]();
            fail_at = 0;
            TEST_ASSERT_EQUAL_INT_MESSAGE(before, blocks, "a block wasn't freed");
            if (allocated < n) {
                TEST_ASSERT_EQUAL_INT(AUDD_OK, e);
                break;
            }
            said = e == AUDD_ERR_OUT_OF_MEMORY ? said + 1 : 0;
        }
        TEST_ASSERT_GREATER_OR_EQUAL_INT(own[c], said);
    }
}

/* ---------------- what the three calls have in common ---------------- */

/* A list is sent again like every read, a deletion only if nothing was sent, and
 * an upload never. */
void test_what_is_sent_again(void)
{
    static const int after_a_502[] = { 1, 3, 1 };
    for (size_t c = 0; c < sizeof(calls) / sizeof(*calls); ++c) {
        serve(502, "<html></html>");
        TEST_ASSERT_EQUAL_INT(AUDD_ERR_SERVER, calls[c]());
        TEST_ASSERT_EQUAL_INT(after_a_502[c], mock_request_count(&server));
    }
    const int port = server.port;
    mock_server_stop(&server);
    memset(&server, 0, sizeof(server));

    /* Without a connection, only the pauses between the attempts take time. */
    new_client(port, 100);
    for (size_t c = 1; c < sizeof(calls) / sizeof(*calls); ++c) {
        const long start = test_now_ms();
        TEST_ASSERT_EQUAL_INT(AUDD_ERR_CONNECTION, calls[c]());
        TEST_ASSERT_GREATER_OR_EQUAL_INT(290, (int)(test_now_ms() - start));
    }
    new_client(port, 20000);
    const long start = test_now_ms();
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_CONNECTION, add_song());
    TEST_ASSERT_LESS_THAN_INT(20000, (int)(test_now_ms() - start));
}

void test_every_call_says_that_the_account_has_no_access(void)
{
    static const char *const answers[] = { FAILURE(904), FAILURE(905) };
    for (size_t c = 0; c < sizeof(calls) / sizeof(*calls); ++c) {
        for (int i = 0; i < 2; ++i) {
            serve(200, answers[i]);
            TEST_ASSERT_EQUAL_INT(AUDD_ERR_CUSTOM_CATALOG_ACCESS, calls[c]());
            TEST_ASSERT_EQUAL_INT(904 + i, audd_last_error_code(client));
            const char *message = audd_last_error_message(client);
            TEST_ASSERT_NOT_NULL(strstr(message, "Using a custom catalog requires"));
            TEST_ASSERT_NOT_NULL(strstr(message, "api@audd.io"));
            TEST_ASSERT_NOT_NULL(strstr(message, "a reason"));
        }
    }
}

void test_an_upload_explains_that_the_file_is_too_large(void)
{
    serve(413, "<html>413 Request Entity Too Large</html>");
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_AUDIO, add_song());
    TEST_ASSERT_NOT_NULL(strstr(audd_last_error_message(client), "HTTP 413: the file is too large to upload. Pass its URL"));
}

void test_too_many_uploads_at_the_same_time(void)
{
    serve(200, FAILURE(614));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_RATE_LIMIT, add_song());
    TEST_ASSERT_EQUAL_INT(614, audd_last_error_code(client));
}

/* The API can take a minute to answer, and an upload also has to get there. */
void test_every_call_waits_longer_than_the_server(void)
{
    TEST_ASSERT_EQUAL_INT(300, (int)audd_streams_timeout("/upload/", 60));
    TEST_ASSERT_EQUAL_INT(90, (int)audd_streams_timeout("/list/", 60));
    TEST_ASSERT_EQUAL_INT(90, (int)audd_streams_timeout("/delete/", 60));
    TEST_ASSERT_EQUAL_INT(400, (int)audd_streams_timeout("/upload/", 400));

    serve(200, SUCCESS("null"));
    server.more[0].delay_ms = 1500; /* the client's own limit is 1 second */
    for (size_t c = 0; c < sizeof(calls) / sizeof(*calls); ++c) {
        TEST_ASSERT_EQUAL_INT(AUDD_OK, calls[c]());
        TEST_ASSERT_EQUAL_INT((int)c + 1, mock_request_count(&server));
    }
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_custom_catalog_add(client, 7, "https://example.com/song.mp3"));
}

/* ---------------- an audio_id of any size ---------------- */

void test_an_upload_sends_a_large_id(void)
{
    serve(200, SUCCESS("null"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_custom_catalog_add64(client, BIG, "https://example.com/song.mp3"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_custom_catalog_add_bytes64(client, INT64_MAX, "audio", 5));
    TEST_ASSERT_NOT_NULL(strstr(server.reqs[0], "name=\"audio_id\"\r\n\r\n5000000000\r\n"));
    TEST_ASSERT_NOT_NULL(strstr(server.reqs[1], "name=\"audio_id\"\r\n\r\n9223372036854775807\r\n"));
}

void test_a_match_has_an_id_of_any_size(void)
{
    static const int64_t ids[] = { 1, 146, 2147483647LL, 2147483648LL, BIG, 9007199254740991LL };
    char body[400];
    for (size_t i = 0; i < sizeof(ids) / sizeof(*ids); ++i) {
        const int small = ids[i] <= 2147483647LL ? (int)ids[i] : 0;
        const long long id = (long long)ids[i];

        snprintf(body, sizeof(body), SUCCESS("{\"timecode\":\"01:03\",\"title\":\"T\",\"audio_id\":%lld}"), id);
        serve(200, body);
        audd_recognition_t *r = NULL;
        TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_recognize(client, "https://example.com/clip.mp3", NULL, &r));
        TEST_ASSERT_TRUE(audd_recognition_has_audio_id(r));
        TEST_ASSERT_EQUAL_INT64(ids[i], audd_recognition_get_audio_id64(r));
        TEST_ASSERT_EQUAL_INT(small, audd_recognition_get_audio_id(r));
        TEST_ASSERT_TRUE(audd_recognition_is_custom_match(r));
        TEST_ASSERT_FALSE(audd_recognition_is_public_match(r));
        audd_recognition_free(r);

        snprintf(body, sizeof(body), "[{\"offset\":\"00:00\",\"songs\":[{\"title\":\"T\",\"audio_id\":%lld}]}]", id);
        cJSON *chunks = cJSON_Parse(body);
        audd_enterprise_result_t *found = audd_enterprise_from_json(chunks);
        const audd_enterprise_match_t *match = audd_enterprise_result_at(found, 0);
        TEST_ASSERT_TRUE(audd_enterprise_match_has_audio_id(match));
        TEST_ASSERT_EQUAL_INT64(ids[i], audd_enterprise_match_get_audio_id64(match));
        TEST_ASSERT_EQUAL_INT(small, audd_enterprise_match_get_audio_id(match));
        TEST_ASSERT_TRUE(audd_enterprise_match_is_custom_match(match));
        TEST_ASSERT_FALSE(audd_enterprise_match_is_public_match(match));
        audd_enterprise_result_free(found);
        cJSON_Delete(chunks);

        snprintf(body, sizeof(body), "{\"result\":{\"radio_id\":7,\"results\":[{\"audio_id\":%lld}]}}", id);
        audd_stream_callback_match_t *play = NULL;
        audd_stream_callback_notification_t *none = NULL;
        TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_parse_callback(body, strlen(body), &play, &none, NULL));
        const audd_stream_callback_song_t *song = audd_stream_callback_match_get_song(play);
        TEST_ASSERT_TRUE(audd_stream_callback_song_has_audio_id(song));
        TEST_ASSERT_EQUAL_INT64(ids[i], audd_stream_callback_song_get_audio_id64(song));
        TEST_ASSERT_EQUAL_INT(small, audd_stream_callback_song_get_audio_id(song));
        audd_stream_callback_match_free(play);

        snprintf(body, sizeof(body), SUCCESS("{\"rows\":[{\"audio_id\":%lld,\"plays\":3}]}"), id);
        serve(200, body);
        audd_streams_report_options_t day = {0};
        day.from_time = 1797724800;
        day.to_time = 1797811200;
        audd_stream_report_t *report = NULL;
        TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_streams_report(client, &day, &report));
        TEST_ASSERT_TRUE(audd_stream_report_row_has_audio_id(audd_stream_report_at(report, 0)));
        TEST_ASSERT_EQUAL_INT64(ids[i], audd_stream_report_row_get_audio_id(audd_stream_report_at(report, 0)));
        audd_stream_report_free(report);
    }
}

/* With all=true, a custom catalog returns a list: the first match counts. */
void test_recognize_takes_the_first_of_several_matches(void)
{
    const char *all[] = { "all", "true", NULL };
    audd_recognize_options_t options = {0};
    options.extra_parameters = all;
    audd_recognition_t *r = NULL;
    serve(200, SUCCESS("[{\"score\":100,\"timecode\":\"01:03\",\"audio_id\":51885},{\"score\":90,\"audio_id\":7}]"));
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_recognize(client, "https://example.com/clip.mp3", &options, &r));
    TEST_ASSERT_EQUAL_INT(51885, audd_recognition_get_audio_id(r));
    TEST_ASSERT_EQUAL_STRING("01:03", audd_recognition_get_timecode(r));
    audd_recognition_free(r);

    static const char *const none[] = { SUCCESS("[]"), SUCCESS("[\"?\"]"), SUCCESS("[null]"), SUCCESS("[[]]") };
    for (size_t i = 0; i < sizeof(none) / sizeof(*none); ++i) {
        serve(200, none[i]);
        r = NULL;
        TEST_ASSERT_EQUAL_INT_MESSAGE(AUDD_OK, audd_recognize(client, "https://example.com/clip.mp3", &options, &r), none[i]);
        TEST_ASSERT_NULL_MESSAGE(r, none[i]);
    }
}

int main(void)
{
    test_ignore_sigpipe();
    unsetenv("AUDD_API_TOKEN");
    unsetenv("http_proxy");
    unsetenv("HTTP_PROXY");
    unsetenv("all_proxy");
    unsetenv("ALL_PROXY");
    setenv("https_proxy", "http://127.0.0.1:1", 1);
    setenv("HTTPS_PROXY", "http://127.0.0.1:1", 1);
    setenv("no_proxy", "127.0.0.1", 1);
    setenv("NO_PROXY", "127.0.0.1", 1);

    UNITY_BEGIN();
    RUN_TEST(test_list_returns_the_songs);
    RUN_TEST(test_list_is_empty_without_a_list);
    RUN_TEST(test_list_never_fails_over_an_odd_entry);
    RUN_TEST(test_delete_sends_the_id);
    RUN_TEST(test_nothing_to_read_is_not_a_crash);
    RUN_TEST(test_out_of_memory);
    RUN_TEST(test_what_is_sent_again);
    RUN_TEST(test_every_call_says_that_the_account_has_no_access);
    RUN_TEST(test_an_upload_explains_that_the_file_is_too_large);
    RUN_TEST(test_too_many_uploads_at_the_same_time);
    RUN_TEST(test_every_call_waits_longer_than_the_server);
    RUN_TEST(test_an_upload_sends_a_large_id);
    RUN_TEST(test_a_match_has_an_id_of_any_size);
    RUN_TEST(test_recognize_takes_the_first_of_several_matches);
    return UNITY_END();
}
