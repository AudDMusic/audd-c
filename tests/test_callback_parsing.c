/* test_callback_parsing.c — callbacks, and bodies that aren't one. */
#include "audd.h"
#include "unity.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <pthread.h>
#endif

void setUp(void) {}
void tearDown(void) {}

static void parse(const char *body, audd_stream_callback_match_t **m,
                  audd_stream_callback_notification_t **n, char **err)
{
    audd_error_t e = audd_parse_callback(body, strlen(body), m, n, err);
    TEST_ASSERT_EQUAL(AUDD_OK, e);
}

void test_parse_match(void)
{
    const char *body = "{\"status\":\"success\",\"result\":"
                       "{\"radio_id\":7,\"timestamp\":\"2020-04-13 10:31:43\","
                       "\"play_length\":111,"
                       "\"results\":[{\"artist\":\"A\",\"title\":\"T\",\"score\":100}]}}";
    audd_stream_callback_match_t *m = NULL;
    audd_stream_callback_notification_t *n = NULL;
    char *err = NULL;
    parse(body, &m, &n, &err);
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_NULL(n);
    TEST_ASSERT_EQUAL_INT64(7, audd_stream_callback_match_get_radio_id(m));
    TEST_ASSERT_EQUAL_INT(111, audd_stream_callback_match_get_play_length(m));
    const audd_stream_callback_song_t *song = audd_stream_callback_match_get_song(m);
    TEST_ASSERT_EQUAL_STRING("A", audd_stream_callback_song_get_artist(song));
    TEST_ASSERT_EQUAL_STRING("T", audd_stream_callback_song_get_title(song));
    TEST_ASSERT_EQUAL_INT(100, audd_stream_callback_song_get_score(song));
    TEST_ASSERT_EQUAL_INT(0, (int)audd_stream_callback_match_alternatives_count(m));
    audd_stream_callback_match_free(m);
}

void test_parse_match_with_alternatives(void)
{
    const char *body = "{\"status\":\"success\",\"result\":"
                       "{\"radio_id\":7,\"timestamp\":\"x\","
                       "\"results\":[{\"artist\":\"A\",\"title\":\"T\",\"score\":100},"
                                    "{\"artist\":\"A2\",\"title\":\"T2\",\"score\":80}]}}";
    audd_stream_callback_match_t *m = NULL;
    audd_stream_callback_notification_t *n = NULL;
    char *err = NULL;
    parse(body, &m, &n, &err);
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_EQUAL_STRING("A", audd_stream_callback_song_get_artist(audd_stream_callback_match_get_song(m)));
    TEST_ASSERT_EQUAL_INT(1, (int)audd_stream_callback_match_alternatives_count(m));
    const audd_stream_callback_song_t *alt = audd_stream_callback_match_get_alternative(m, 0);
    TEST_ASSERT_EQUAL_STRING("A2", audd_stream_callback_song_get_artist(alt));
    audd_stream_callback_match_free(m);
}

void test_parse_notification(void)
{
    const char *body = "{\"status\":\"-\",\"notification\":"
                       "{\"radio_id\":3,\"stream_running\":false,"
                       "\"notification_code\":650,\"notification_message\":\"can't connect\"},"
                       "\"time\":1587939136}";
    audd_stream_callback_match_t *m = NULL;
    audd_stream_callback_notification_t *n = NULL;
    char *err = NULL;
    parse(body, &m, &n, &err);
    TEST_ASSERT_NULL(m);
    TEST_ASSERT_NOT_NULL(n);
    TEST_ASSERT_EQUAL_INT(3, audd_stream_callback_notification_get_radio_id(n));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_callback_notification_get_stream_running(n));
    TEST_ASSERT_EQUAL_INT(650, audd_stream_callback_notification_get_code(n));
    TEST_ASSERT_EQUAL_INT(1587939136, audd_stream_callback_notification_get_time(n));
    audd_stream_callback_notification_free(n);
}

static audd_stream_callback_match_t *parse_match(const char *body)
{
    audd_stream_callback_match_t *m = NULL;
    audd_stream_callback_notification_t *n = NULL;
    char *err = NULL;
    parse(body, &m, &n, &err);
    TEST_ASSERT_NOT_NULL_MESSAGE(m, body);
    TEST_ASSERT_NULL_MESSAGE(n, body);
    return m;
}

/* A field of the wrong type is empty and costs nothing else; an entry of
 * `results` that isn't an object is no song. */
void test_match_with_wrong_types(void)
{
    audd_stream_callback_match_t *m = parse_match(
        "{\"result\":{\"radio_id\":[7],\"timestamp\":{\"a\":1},\"play_length\":[1],"
        "\"results\":[1,null,\"x\",{\"title\":7,\"score\":\"85\"},[],{\"title\":\"B\"}]}}");
    TEST_ASSERT_EQUAL_INT64(0, audd_stream_callback_match_get_radio_id(m));
    TEST_ASSERT_NULL(audd_stream_callback_match_get_timestamp(m));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_callback_match_get_play_length(m));
    const audd_stream_callback_song_t *song = audd_stream_callback_match_get_song(m);
    TEST_ASSERT_EQUAL_STRING("7", audd_stream_callback_song_get_title(song));
    TEST_ASSERT_EQUAL_INT(85, audd_stream_callback_song_get_score(song));
    TEST_ASSERT_EQUAL_INT(1, (int)audd_stream_callback_match_alternatives_count(m));
    TEST_ASSERT_EQUAL_STRING("B", audd_stream_callback_song_get_title(
        audd_stream_callback_match_get_alternative(m, 0)));
    audd_stream_callback_match_free(m);
}

void test_notification_with_wrong_types(void)
{
    audd_stream_callback_match_t *m = NULL;
    audd_stream_callback_notification_t *n = NULL;
    char *err = NULL;
    parse("{\"notification\":{\"radio_id\":[3],\"notification_code\":{\"a\":1},"
          "\"notification_message\":\"can't connect\"},\"time\":{\"a\":1}}", &m, &n, &err);
    TEST_ASSERT_NULL(m);
    TEST_ASSERT_NOT_NULL(n);
    TEST_ASSERT_EQUAL_INT(0, audd_stream_callback_notification_get_radio_id(n));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_callback_notification_get_code(n));
    TEST_ASSERT_EQUAL_INT(0, audd_stream_callback_notification_get_time(n));
    TEST_ASSERT_EQUAL_STRING("can't connect", audd_stream_callback_notification_get_message(n));
    audd_stream_callback_notification_free(n);
}

/* A number that doesn't fit the field's type leaves only that field at 0. */
void test_numbers_that_do_not_fit(void)
{
    static const char *const numbers[] = {
        "2147483648", "-2147483649", "5000000000", "\"5000000000\"", "1e19", "-1e19",
        "99999999999999999999", "\"99999999999999999999\"",
    };
    for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); ++i) {
        const char *x = numbers[i];
        char body[512];
        snprintf(body, sizeof(body),
                 "{\"result\":{\"radio_id\":7,\"play_length\":%s,"
                 "\"results\":[{\"title\":\"T\",\"score\":%s,\"audio_id\":%s}]}}", x, x, x);
        audd_stream_callback_match_t *m = parse_match(body);
        const audd_stream_callback_song_t *song = audd_stream_callback_match_get_song(m);
        TEST_ASSERT_EQUAL_INT64(7, audd_stream_callback_match_get_radio_id(m));
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, audd_stream_callback_match_get_play_length(m), x);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, audd_stream_callback_song_get_score(song), x);
        TEST_ASSERT_EQUAL_STRING("T", audd_stream_callback_song_get_title(song));
        audd_stream_callback_match_free(m);

        audd_stream_callback_notification_t *n = NULL;
        char *err = NULL;
        m = NULL;
        snprintf(body, sizeof(body),
                 "{\"notification\":{\"radio_id\":%s,\"notification_code\":%s,"
                 "\"notification_message\":\"can't connect\"},\"time\":%s}", x, x, x);
        parse(body, &m, &n, &err);
        TEST_ASSERT_NOT_NULL_MESSAGE(n, body);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, audd_stream_callback_notification_get_radio_id(n), x);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, audd_stream_callback_notification_get_code(n), x);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, audd_stream_callback_notification_get_time(n), x);
        TEST_ASSERT_EQUAL_STRING("can't connect", audd_stream_callback_notification_get_message(n));
        audd_stream_callback_notification_free(n);
    }
}

void test_notification_of_the_wrong_kind_never_hides_a_result(void)
{
    static const char *const bodies[] = {
        "{\"notification\":null,\"result\":{\"results\":[{\"title\":\"T\"}]}}",
        "{\"notification\":\"x\",\"result\":{\"results\":[{\"title\":\"T\"}]}}",
        "{\"notification\":[1],\"result\":{\"results\":[{\"title\":\"T\"}]}}",
    };
    for (size_t i = 0; i < sizeof(bodies) / sizeof(bodies[0]); ++i) {
        audd_stream_callback_match_t *m = parse_match(bodies[i]);
        TEST_ASSERT_EQUAL_STRING("T", audd_stream_callback_song_get_title(
            audd_stream_callback_match_get_song(m)));
        audd_stream_callback_match_free(m);
    }
}

static void assert_not_a_callback(const char *body, size_t size)
{
    audd_stream_callback_match_t *m = NULL;
    audd_stream_callback_notification_t *n = NULL;
    char *err = NULL;
    TEST_ASSERT_EQUAL_MESSAGE(AUDD_ERR_SERIALIZATION,
        audd_parse_callback(body, size, &m, &n, &err), body);
    TEST_ASSERT_NULL_MESSAGE(m, body);
    TEST_ASSERT_NULL_MESSAGE(n, body);
    TEST_ASSERT_NOT_NULL_MESSAGE(err, body);
    audd_string_free(err);
}

void test_not_a_callback(void)
{
    static const char *const bodies[] = {
        "", "not json", "hello", "null", "7", "\"x\"", "[]", "{}", "a=1",
        "{\"notification\":null}", "{\"notification\":[]}", "{\"notification\":\"x\"}",
        "{\"result\":null}", "{\"result\":[]}", "{\"result\":\"x\"}", "{\"result\":{}}",
        "{\"result\":{\"results\":[]}}", "{\"result\":{\"results\":\"x\"}}",
        "{\"result\":{\"results\":[1,null,\"x\",[]]}}",
    };
    for (size_t i = 0; i < sizeof(bodies) / sizeof(bodies[0]); ++i) {
        assert_not_a_callback(bodies[i], strlen(bodies[i]));
    }
    static char nested[100001];
    memset(nested, '[', sizeof(nested) - 1);
    assert_not_a_callback(nested, sizeof(nested) - 1);
}

/* Whether a callback is read whose song has a field with this many nested lists, each of them closed. */
static int accepted(int levels)
{
    static char body[8192];
    char *at = body;
    at += sprintf(at, "{\"result\":{\"radio_id\":1,\"results\":[{\"artist\":\"A\",\"title\":\"T\",\"x\":");
    memset(at, '[', (size_t)levels);
    at += levels;
    memset(at, ']', (size_t)levels);
    at += levels;
    at += sprintf(at, "}]}}");
    audd_stream_callback_match_t *m = NULL;
    audd_stream_callback_notification_t *n = NULL;
    char *err = NULL;
    audd_error_t e = audd_parse_callback(body, (size_t)(at - body), &m, &n, &err);
    audd_stream_callback_match_free(m);
    audd_stream_callback_notification_free(n);
    audd_string_free(err);
    return e == AUDD_OK;
}

static void *small_stack(void *arg)
{
    int *results = arg;
    results[0] = accepted(50);
    results[1] = accepted(150);
    if (results[1] == 0) results[2] = accepted(900);
    return NULL;
}

/* A thread can have a stack of 128 KB, for example with musl. */
void test_nested_lists_with_a_small_stack(void)
{
    int results[3] = {-1, -1, -1};
#ifdef _WIN32
    small_stack(results);
#else
    pthread_attr_t attr;
    pthread_t thread;
    TEST_ASSERT_EQUAL(0, pthread_attr_init(&attr));
    TEST_ASSERT_EQUAL(0, pthread_attr_setstacksize(&attr, 128 * 1024));
    TEST_ASSERT_EQUAL(0, pthread_create(&thread, &attr, small_stack, results));
    TEST_ASSERT_EQUAL(0, pthread_join(thread, NULL));
    pthread_attr_destroy(&attr);
#endif
    TEST_ASSERT_EQUAL(1, results[0]);
    TEST_ASSERT_EQUAL(0, results[1]);
    TEST_ASSERT_EQUAL(0, results[2]);
}

static int g_allocated, g_fail_at;

static void *failing_malloc(size_t size) { return ++g_allocated == g_fail_at ? NULL : malloc(size); }

/* Without memory for a part of it, there's no match, rather than one with something missing. */
void test_every_allocation_for_a_match_can_fail(void)
{
    static const char body[] = "{\"result\":{\"radio_id\":7,\"timestamp\":\"t\",\"results\":["
                               "{\"artist\":50,\"title\":\"T\",\"x\":[1]},{\"title\":\"U\"}]}}";
    static const audd_allocator_t failing = { failing_malloc, free, NULL };
    int out_of_memory = 0; /* times in a row, after the ones in which the JSON wasn't read */
    audd_set_allocator(&failing);
    for (int i = 1;; ++i) {
        audd_stream_callback_match_t *m = NULL;
        audd_stream_callback_notification_t *n = NULL;
        g_allocated = 0;
        g_fail_at = i;
        const audd_error_t e = audd_parse_callback(body, sizeof(body) - 1, &m, &n, NULL);
        g_fail_at = 0;
        if (e != AUDD_OK) {
            TEST_ASSERT_NULL(m);
            out_of_memory = e == AUDD_ERR_OUT_OF_MEMORY ? out_of_memory + 1 : 0;
            continue;
        }
        const audd_stream_callback_song_t *song = audd_stream_callback_match_get_song(m);
        TEST_ASSERT_TRUE(g_allocated < i);
        TEST_ASSERT_EQUAL_STRING("t", audd_stream_callback_match_get_timestamp(m));
        TEST_ASSERT_EQUAL_STRING(body, audd_stream_callback_match_raw_response(m));
        TEST_ASSERT_EQUAL_STRING("50", audd_stream_callback_song_get_artist(song));
        TEST_ASSERT_EQUAL_STRING("T", audd_stream_callback_song_get_title(song));
        TEST_ASSERT_EQUAL_STRING("[1]", audd_stream_callback_song_extra(song, "x"));
        TEST_ASSERT_EQUAL_STRING("U", audd_stream_callback_song_get_title(
            audd_stream_callback_match_get_alternative(m, 0)));
        audd_stream_callback_match_free(m);
        break;
    }
    audd_set_allocator(NULL);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(8, out_of_memory);
}

void test_neither_result_nor_notification(void)
{
    audd_stream_callback_match_t *m = NULL;
    audd_stream_callback_notification_t *n = NULL;
    char *err = NULL;
    audd_error_t e = audd_parse_callback("{\"foo\":\"bar\"}", 13, &m, &n, &err);
    TEST_ASSERT_NOT_EQUAL(AUDD_OK, e);
    TEST_ASSERT_NULL(m);
    TEST_ASSERT_NULL(n);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_NOT_NULL(strstr(err, "neither"));
    audd_string_free(err);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_parse_match);
    RUN_TEST(test_parse_match_with_alternatives);
    RUN_TEST(test_parse_notification);
    RUN_TEST(test_match_with_wrong_types);
    RUN_TEST(test_notification_with_wrong_types);
    RUN_TEST(test_numbers_that_do_not_fit);
    RUN_TEST(test_notification_of_the_wrong_kind_never_hides_a_result);
    RUN_TEST(test_not_a_callback);
    RUN_TEST(test_nested_lists_with_a_small_stack);
    RUN_TEST(test_every_allocation_for_a_match_can_fail);
    RUN_TEST(test_neither_result_nor_notification);
    return UNITY_END();
}
