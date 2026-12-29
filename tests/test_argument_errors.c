/* test_argument_errors.c — a call that can't be made says why, and never shows
 * the message of an earlier call. Nothing here is sent. */
#include "audd.h"
#include "audd_internal.h"
#include "unity.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static audd_client_t *g_client;

static void an_earlier_error(void) { audd_client_set_error(g_client, "the error of an earlier call", 900); }

void setUp(void)
{
    g_client = audd_client_new("your-api-token", NULL);
    audd_client_set_api_base_for_testing(g_client, "http://127.0.0.1:9");
    an_earlier_error();
}

void tearDown(void)
{
    audd_set_allocator(NULL);
    audd_client_free(g_client);
}

/* `error` is the result of a call with a wrong argument; the message has its name. */
static void expect(int line, audd_error_t error, const char *name)
{
    char seen[300];
    snprintf(seen, sizeof(seen), "%s isn't in: %s", name, audd_last_error_message(g_client));
    UNITY_TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, error, line, name);
    UNITY_TEST_ASSERT(strstr(audd_last_error_message(g_client), name) != NULL, line, seen);
    UNITY_TEST_ASSERT_EQUAL_INT(0, audd_last_error_code(g_client), line, name);
    an_earlier_error();
}
#define EXPECT(call, name) expect(__LINE__, (call), (name))

static void on_match(const audd_stream_callback_match_t *m, void *user_data) { (void)m; (void)user_data; }
static int  on_play(const audd_stream_play_t *play, void *user_data) { (void)play; (void)user_data; return 0; }

void test_recognitions(void)
{
    audd_recognition_t       *song = NULL;
    audd_enterprise_result_t *songs = NULL;
    EXPECT(audd_recognize(g_client, NULL, NULL, &song), "source");
    EXPECT(audd_recognize(g_client, "song.mp3", NULL, NULL), "out_result");
    EXPECT(audd_recognize_bytes(g_client, NULL, 5, NULL, &song), "data");
    EXPECT(audd_recognize_bytes(g_client, "12345", 0, NULL, &song), "size");
    EXPECT(audd_recognize_bytes(g_client, "12345", 5, NULL, NULL), "out_result");
    EXPECT(audd_recognize_enterprise(g_client, NULL, NULL, &songs), "source");
    EXPECT(audd_recognize_enterprise(g_client, "song.mp3", NULL, NULL), "out_result");
    EXPECT(audd_recognize_enterprise_bytes(g_client, NULL, 5, NULL, &songs), "data");
    EXPECT(audd_recognize_enterprise_bytes(g_client, "12345", 0, NULL, &songs), "size");
    EXPECT(audd_recognize_enterprise_bytes(g_client, "12345", 5, NULL, NULL), "out_result");
}

void test_streams(void)
{
    audd_add_stream_request_t radio = {0};
    audd_longpoll_callbacks_t callbacks = {0};
    audd_longpoll_t *handle = audd_longpoll_new();
    callbacks.on_match = on_match;
    EXPECT(audd_streams_add(g_client, NULL), "req");
    EXPECT(audd_streams_add(g_client, &radio), "url");
    EXPECT(audd_streams_set_url(g_client, 1, NULL), "url");
    EXPECT(audd_streams_list(g_client, NULL), "out_list");
    EXPECT(audd_streams_set_callback_url(g_client, NULL, NULL), "url");
    EXPECT(audd_streams_get_callback_url(g_client, NULL), "out_url");
    EXPECT(audd_longpoll_run(g_client, NULL, NULL, &callbacks, NULL), "category");
    EXPECT(audd_longpoll_run(g_client, "abbccdeee", NULL, NULL, NULL), "callbacks");
    EXPECT(audd_longpoll_run_with_handle(NULL, g_client, "abbccdeee", NULL, &callbacks), "handle");
    EXPECT(audd_longpoll_run_with_handle(handle, g_client, NULL, NULL, &callbacks), "category");
    EXPECT(audd_longpoll_run_with_handle(handle, g_client, "abbccdeee", NULL, NULL), "callbacks");
    EXPECT(audd_longpoll_run_by_radio_id(g_client, 1, NULL, NULL, NULL), "callbacks");
    EXPECT(audd_longpoll_run_by_radio_id_with_handle(NULL, g_client, 1, NULL, &callbacks), "handle");
    EXPECT(audd_longpoll_run_by_radio_id_with_handle(handle, g_client, 1, NULL, NULL), "callbacks");
    EXPECT(audd_streams_derive_longpoll_category(g_client, 1, NULL), "out_category");
    audd_longpoll_free(handle);
}

void test_plays_and_reports(void)
{
    const int radio_id = 7;
    audd_streams_plays_options_t      all = {0};
    audd_streams_plays_page_options_t one = {0};
    audd_streams_report_options_t     options = {0};
    audd_stream_plays_page_t  *page = NULL;
    audd_stream_report_t      *report = NULL;
    audd_stream_report_file_t *file = NULL;
    EXPECT(audd_streams_plays(g_client, NULL, NULL, NULL), "on_play");
    EXPECT(audd_streams_plays_page(g_client, NULL, NULL), "out_page");

    /* An empty list of streams would mean all streams. */
    all.radio_ids = one.radio_ids = &radio_id;
    EXPECT(audd_streams_plays(g_client, &all, on_play, NULL), "radio_id_count is 0");
    EXPECT(audd_streams_plays_page(g_client, &one, &page), "radio_id_count is 0");
    all.radio_ids = one.radio_ids = NULL;
    all.radio_id_count = one.radio_id_count = 1;
    EXPECT(audd_streams_plays(g_client, &all, on_play, NULL), "radio_ids must not be NULL");
    EXPECT(audd_streams_plays_page(g_client, &one, &page), "radio_ids must not be NULL");

    /* mktime and timegm return -1 for a date that isn't one. */
    all.radio_id_count = one.radio_id_count = 0;
    all.from_time = one.from_time = -1;
    all.order = "desc";
    EXPECT(audd_streams_plays(g_client, &all, on_play, NULL), "from_time");
    EXPECT(audd_streams_plays_page(g_client, &one, &page), "from_time");
    all.from_time = one.from_time = 1;
    all.to_time = one.to_time = -1;
    EXPECT(audd_streams_plays(g_client, &all, on_play, NULL), "to_time");
    EXPECT(audd_streams_plays_page(g_client, &one, &page), "to_time");

    /* Each part of a longer range is a request, so "no end" would be a thousand of them. */
    all.order = NULL;
    all.to_time = 36525LL * 86400 + 2;
    EXPECT(audd_streams_plays(g_client, &all, on_play, NULL), "more than 100 years apart");
    all.to_time = 9999999999;
    EXPECT(audd_streams_plays(g_client, &all, on_play, NULL), "set to_time to 0");

    EXPECT(audd_streams_report(g_client, NULL, &report), "options");
    EXPECT(audd_streams_report_file(g_client, NULL, "csv", &file), "options");
    options.to_time = 2;
    EXPECT(audd_streams_report(g_client, &options, &report), "from_time");
    EXPECT(audd_streams_report_file(g_client, &options, "csv", &file), "from_time");
    options.from_time = 1;
    options.to_time = 0;
    EXPECT(audd_streams_report(g_client, &options, &report), "to_time");
    options.to_time = 2;
    options.radio_ids = &radio_id;
    EXPECT(audd_streams_report(g_client, &options, &report), "radio_id_count is 0");
    options.radio_id_count = 1;
    EXPECT(audd_streams_report(g_client, &options, NULL), "out_report");
    EXPECT(audd_streams_report_file(g_client, &options, "csv", NULL), "out_file");
    EXPECT(audd_streams_report_file(g_client, &options, NULL, &file), "format");
}

static void expect_wrong_time(int line, audd_error_t error, const char *name)
{
    char seen[300];
    snprintf(seen, sizeof(seen), "%s", audd_last_error_message(g_client));
    expect(line, error, name);
    UNITY_TEST_ASSERT(strstr(seen, "Is it in milliseconds?") != NULL, line, seen);
}

/* A wrong unit would be a range of thousands of years. */
void test_times_that_are_no_seconds(void)
{
    static const int64_t wrong[] = { 1797724800000, 100000000001, -100000000001 };
    audd_stream_plays_page_t  *page = NULL;
    audd_stream_report_t      *report = NULL;
    audd_stream_report_file_t *file = NULL;
    for (size_t i = 0; i < 2 * sizeof(wrong) / sizeof(wrong[0]); ++i) {
        const int64_t from = i % 2 == 0 ? wrong[i / 2] : 1;
        const int64_t to = i % 2 == 0 ? 2 : wrong[i / 2];
        const char *name = i % 2 == 0 ? "from_time" : "to_time";
        audd_streams_plays_options_t all = { .from_time = from, .to_time = to };
        const audd_streams_plays_page_options_t one = { .from_time = from, .to_time = to };
        const audd_streams_report_options_t options = { .from_time = from, .to_time = to };
        expect_wrong_time(__LINE__, audd_streams_plays(g_client, &all, on_play, NULL), name);
        all.order = "desc";
        expect_wrong_time(__LINE__, audd_streams_plays(g_client, &all, on_play, NULL), name);
        expect_wrong_time(__LINE__, audd_streams_plays_page(g_client, &one, &page), name);
        expect_wrong_time(__LINE__, audd_streams_report(g_client, &options, &report), name);
        expect_wrong_time(__LINE__, audd_streams_report_file(g_client, &options, "csv", &file), name);
    }
}

void test_a_longpoll_category_needs_a_token(void)
{
    char category[10];
    audd_client_t *client = audd_client_new(NULL, NULL); /* the checks have no AUDD_API_TOKEN */
    TEST_ASSERT_NULL(audd_client_api_token(client));
    audd_client_set_error(client, "the error of an earlier call", 0);
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_AUTHENTICATION, audd_streams_derive_longpoll_category(client, 1, category));
    TEST_ASSERT_EQUAL_STRING("audd: the client has no API token", audd_last_error_message(client));
    audd_client_free(client);
}

void test_the_others(void)
{
    char *response = NULL;
    audd_lyrics_list_t *list = NULL;
    EXPECT(audd_client_set_api_token(g_client, NULL), "new_token");
    EXPECT(audd_client_set_api_token(g_client, ""), "new_token");
    EXPECT(audd_custom_catalog_add(g_client, 1, NULL), "source");
    EXPECT(audd_custom_catalog_add_bytes(g_client, 1, NULL, 5), "data");
    EXPECT(audd_custom_catalog_add_bytes(g_client, 1, "12345", 0), "size");
    EXPECT(audd_advanced_raw_request(g_client, NULL, NULL, &response), "method");
    EXPECT(audd_advanced_raw_request(g_client, "method", NULL, NULL), "out_response");
    EXPECT(audd_advanced_find_lyrics(g_client, NULL, &list), "query");
    EXPECT(audd_advanced_find_lyrics(g_client, "words", NULL), "out_results");
}

/* Without a client there's no place for a message, but it's no crash either. */
void test_without_a_client(void)
{
    audd_recognition_t        *song = NULL;
    audd_stream_plays_page_t  *page = NULL;
    audd_stream_report_t      *report = NULL;
    audd_stream_report_file_t *file = NULL;
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_recognize(NULL, "song.mp3", NULL, &song));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_recognize_bytes(NULL, "12345", 0, NULL, &song));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_streams_set_url(NULL, 1, NULL));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_streams_plays(NULL, NULL, on_play, NULL));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_streams_plays_page(NULL, NULL, &page));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_streams_report(NULL, NULL, &report));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_streams_report_file(NULL, NULL, "csv", &file));
    TEST_ASSERT_EQUAL_INT(AUDD_ERR_INVALID_ARGUMENT, audd_client_set_api_token(NULL, "token"));
    TEST_ASSERT_EQUAL_STRING("", audd_last_error_message(NULL));
}

static void *no_memory(size_t n) { (void)n; return NULL; }
static void  free_nothing(void *p) { (void)p; }

static void expect_out_of_memory(int line, audd_error_t error)
{
    UNITY_TEST_ASSERT_EQUAL_INT(AUDD_ERR_OUT_OF_MEMORY, error, line, "the error");
    UNITY_TEST_ASSERT_EQUAL_STRING("audd: out of memory", audd_last_error_message(g_client), line, "the message");
    UNITY_TEST_ASSERT_EQUAL_INT(0, audd_last_error_code(g_client), line, "the code");
    an_earlier_error();
}

void test_without_memory(void)
{
    audd_allocator_t none = { no_memory, free_nothing, NULL };
    audd_add_stream_request_t radio = {0};
    radio.url = "https://example.com/stream";
    const audd_streams_report_options_t options = { .from_time = 1, .to_time = 2 };
    audd_stream_plays_page_t  *page = NULL;
    audd_stream_report_t      *report = NULL;
    audd_stream_report_file_t *file = NULL;
    audd_set_allocator(&none);
    expect_out_of_memory(__LINE__, audd_streams_add(g_client, &radio));
    expect_out_of_memory(__LINE__, audd_streams_set_callback_url(g_client, "https://example.com/audd", NULL));
    expect_out_of_memory(__LINE__, audd_client_set_api_token(g_client, "another-token"));
    expect_out_of_memory(__LINE__, audd_streams_plays(g_client, NULL, on_play, NULL));
    expect_out_of_memory(__LINE__, audd_streams_plays_page(g_client, NULL, &page));
    expect_out_of_memory(__LINE__, audd_streams_report(g_client, &options, &report));
    expect_out_of_memory(__LINE__, audd_streams_report_file(g_client, &options, "csv", &file));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_recognitions);
    RUN_TEST(test_streams);
    RUN_TEST(test_plays_and_reports);
    RUN_TEST(test_times_that_are_no_seconds);
    RUN_TEST(test_a_longpoll_category_needs_a_token);
    RUN_TEST(test_the_others);
    RUN_TEST(test_without_a_client);
    RUN_TEST(test_without_memory);
    return UNITY_END();
}
