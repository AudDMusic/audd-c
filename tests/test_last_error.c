/* test_last_error.c — the last error of a client that several threads use.
 *
 * Each thread reads the error of its own call, and a text that was returned
 * can be read while other threads use the client. Run this with the address
 * and the thread sanitizer, too: they should report nothing. */
#include "audd.h"
#include "audd_internal.h"
#include "unity.h"

#include "test_platform.h"
#include <stdio.h>
#include <string.h>

static audd_client_t *g_client;

void setUp(void) { g_client = audd_client_new("your-api-token", NULL); }

void tearDown(void)
{
    audd_set_allocator(NULL);
    audd_client_free(g_client);
}

/* ---- calls in another thread, one after the other ---- */

static const char *g_text_from_the_other_thread;

static void *fail_there(void *client)
{
    audd_client_set_request_id((audd_client_t *)client, "request-of-the-other-thread");
    audd_client_set_error((audd_client_t *)client, "the error of the other thread", 902);
    g_text_from_the_other_thread = audd_last_error_message((audd_client_t *)client);
    return NULL;
}

static void *succeed_there(void *client)
{
    audd_client_set_request_id((audd_client_t *)client, "successful-request-of-the-other-thread");
    audd_client_clear_error((audd_client_t *)client);
    return NULL;
}

static void in_another_thread(void *(*run)(void *))
{
    pthread_t t;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&t, NULL, run, g_client));
    pthread_join(t, NULL);
}

void test_a_thread_reads_the_error_of_its_own_call(void)
{
    audd_client_set_request_id(g_client, "my-request");
    audd_client_set_error(g_client, "my error", 900);
    in_another_thread(fail_there);
    TEST_ASSERT_EQUAL_STRING("my error", audd_last_error_message(g_client));
    TEST_ASSERT_EQUAL_INT(900, audd_last_error_code(g_client));
    TEST_ASSERT_EQUAL_STRING("my-request", audd_last_request_id(g_client));
    in_another_thread(succeed_there);
    TEST_ASSERT_EQUAL_STRING("my error", audd_last_error_message(g_client));
    TEST_ASSERT_EQUAL_INT(900, audd_last_error_code(g_client));
    TEST_ASSERT_EQUAL_STRING("my-request", audd_last_request_id(g_client));
}

void test_a_returned_text_can_be_read_while_other_threads_use_the_client(void)
{
    audd_client_set_request_id(g_client, "my-request");
    audd_client_set_error(g_client, "my error", 900);
    const char *message = audd_last_error_message(g_client);
    const char *request_id = audd_last_request_id(g_client);
    for (int i = 0; i < 20; ++i) in_another_thread(i % 2 ? succeed_there : fail_there);
    TEST_ASSERT_EQUAL_STRING("my error", message);
    TEST_ASSERT_EQUAL_STRING("my-request", request_id);
}

void test_without_an_error_of_its_own_a_thread_reads_the_clients_last_one(void)
{
    in_another_thread(fail_there);
    TEST_ASSERT_EQUAL_STRING("the error of the other thread", audd_last_error_message(g_client));
    TEST_ASSERT_EQUAL_INT(902, audd_last_error_code(g_client));
    TEST_ASSERT_EQUAL_STRING("request-of-the-other-thread", audd_last_request_id(g_client));

    in_another_thread(succeed_there);
    TEST_ASSERT_EQUAL_STRING("", audd_last_error_message(g_client));
    TEST_ASSERT_EQUAL_INT(0, audd_last_error_code(g_client));
    TEST_ASSERT_EQUAL_STRING("successful-request-of-the-other-thread", audd_last_request_id(g_client));

    /* the same after a call of its own that worked */
    audd_client_set_request_id(g_client, "my-request");
    audd_client_clear_error(g_client);
    TEST_ASSERT_EQUAL_STRING("", audd_last_error_message(g_client));
    TEST_ASSERT_EQUAL_STRING("my-request", audd_last_request_id(g_client));
    in_another_thread(fail_there);
    TEST_ASSERT_EQUAL_STRING("the error of the other thread", audd_last_error_message(g_client));
    TEST_ASSERT_EQUAL_INT(902, audd_last_error_code(g_client));
    TEST_ASSERT_EQUAL_STRING("request-of-the-other-thread", audd_last_request_id(g_client));
}

void test_a_text_outlives_the_thread_that_asked_for_it(void)
{
    in_another_thread(fail_there);
    audd_client_set_error(g_client, "my error", 900);
    TEST_ASSERT_EQUAL_STRING("the error of the other thread", g_text_from_the_other_thread);
}

void test_the_texts_of_several_clients(void)
{
    audd_client_t *clients[6];
    const char    *texts[6];
    char           text[32];
    for (int i = 0; i < 6; ++i) {
        clients[i] = audd_client_new("your-api-token", NULL);
        TEST_ASSERT_EQUAL_STRING("", audd_last_error_message(clients[i]));
        TEST_ASSERT_EQUAL_INT(0, audd_last_error_code(clients[i]));
        TEST_ASSERT_EQUAL_STRING("", audd_last_request_id(clients[i]));
        snprintf(text, sizeof(text), "error of client %d", i);
        audd_client_set_error(clients[i], text, 900 + i);
        texts[i] = audd_last_error_message(clients[i]);
    }
    for (int i = 0; i < 6; ++i) {
        snprintf(text, sizeof(text), "error of client %d", i);
        TEST_ASSERT_EQUAL_STRING(text, texts[i]);
        TEST_ASSERT_EQUAL_STRING(text, audd_last_error_message(clients[i]));
        TEST_ASSERT_EQUAL_INT(900 + i, audd_last_error_code(clients[i]));
        audd_client_free(clients[i]);
    }
}

/* A text of up to 2,047 bytes is kept whole; a longer one is cut, but never in
 * the middle of a letter. */
void test_a_long_message(void)
{
    char text[4001];
    memset(text, 'a', sizeof(text));
    text[2047] = '\0';
    audd_client_set_error(g_client, text, 900);
    TEST_ASSERT_EQUAL_STRING(text, audd_last_error_message(g_client));

    for (int i = 1; i + 1 < (int)sizeof(text) - 1; i += 2) memcpy(text + i, "\xC3\xA9", 2); /* a, then é é é ... */
    text[3999] = '\0';
    audd_client_set_error(g_client, text, 900);
    const char *message = audd_last_error_message(g_client);
    TEST_ASSERT_EQUAL_INT(2047, (int)strlen(message));
    TEST_ASSERT_EQUAL_MEMORY(text, message, 2047);

    memmove(text + 1, text, 4000); /* a a, then é é é ...: the 2,047th byte is the first half of a letter */
    audd_client_set_error(g_client, text, 900);
    message = audd_last_error_message(g_client);
    TEST_ASSERT_EQUAL_INT(2046, (int)strlen(message));
    TEST_ASSERT_EQUAL_MEMORY(text, message, 2046);
}

/* ---- many threads at the same time ---- */

#define THREADS 100
#define ROUNDS  200

static pthread_mutex_t g_mu;
static int g_ready, g_wrong;

typedef struct { int number; } worker_t;

static void *worker(void *arg)
{
    int  number = ((worker_t *)arg)->number, wrong = 0;
    char text[64], id[32];
    /* first, all of them have an error at the same time */
    snprintf(text, sizeof(text), "error of thread %d", number);
    audd_client_set_error(g_client, text, number + 1);
    const char *message = audd_last_error_message(g_client);
    pthread_mutex_lock(&g_mu); g_ready++; pthread_mutex_unlock(&g_mu);
    for (int waited = 0; waited < 20000; ++waited) {
        pthread_mutex_lock(&g_mu); int n = g_ready; pthread_mutex_unlock(&g_mu);
        if (n == THREADS) break;
        test_sleep_ms(1);
    }
    wrong += strcmp(message, text) != 0 || audd_last_error_code(g_client) != number + 1;
    /* then, each one calls and reads as fast as it can */
    for (int i = 0; i < ROUNDS; ++i) {
        snprintf(text, sizeof(text), "error %d of thread %d", i, number);
        snprintf(id, sizeof(id), "request-%d-%d", number, i);
        if (i % 3 == 0) audd_client_clear_error(g_client);
        audd_client_set_request_id(g_client, id);
        audd_client_set_error(g_client, text, i);
        message = audd_last_error_message(g_client);
        wrong += strcmp(message, text) != 0;
        wrong += audd_last_error_code(g_client) != i;
        wrong += strcmp(audd_last_request_id(g_client), id) != 0;
        wrong += strcmp(message, text) != 0;
    }
    pthread_mutex_lock(&g_mu); g_wrong += wrong; pthread_mutex_unlock(&g_mu);
    return NULL;
}

void test_many_threads_at_the_same_time(void)
{
    static pthread_t threads[THREADS];
    static worker_t  workers[THREADS];
    pthread_mutex_init(&g_mu, NULL);
    g_ready = g_wrong = 0;
    for (int i = 0; i < THREADS; ++i) {
        workers[i].number = i;
        TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[i], NULL, worker, &workers[i]));
    }
    for (int i = 0; i < THREADS; ++i) pthread_join(threads[i], NULL);
    pthread_mutex_destroy(&g_mu);
    TEST_ASSERT_EQUAL_INT(0, g_wrong);
}

/* ---- without memory ---- */

static void *no_memory(size_t n) { (void)n; return NULL; }
static void  free_nothing(void *p) { (void)p; }

void test_an_error_is_kept_without_memory(void)
{
    audd_allocator_t none = { no_memory, free_nothing, NULL };
    audd_client_set_error(g_client, "an older error", 900);
    audd_set_allocator(&none);
    audd_client_set_error(g_client, "audd: out of memory", 0);
    TEST_ASSERT_EQUAL_STRING("audd: out of memory", audd_last_error_message(g_client));
    in_another_thread(fail_there); /* there's no memory for what the other thread has to say, either */
    TEST_ASSERT_EQUAL_STRING("the error of the other thread", g_text_from_the_other_thread);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_thread_reads_the_error_of_its_own_call);
    RUN_TEST(test_a_returned_text_can_be_read_while_other_threads_use_the_client);
    RUN_TEST(test_without_an_error_of_its_own_a_thread_reads_the_clients_last_one);
    RUN_TEST(test_a_text_outlives_the_thread_that_asked_for_it);
    RUN_TEST(test_the_texts_of_several_clients);
    RUN_TEST(test_a_long_message);
    RUN_TEST(test_many_threads_at_the_same_time);
    RUN_TEST(test_an_error_is_kept_without_memory);
    return UNITY_END();
}
