/* test_recognize_http.c — audd_recognize against a local server: which answers
 * are "no match", and where the warning about a deprecated parameter goes. */
#include "audd.h"
#include "audd_internal.h"
#include "mock_http_server.h"
#include "unity.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define WARNING_51 "\"warning\":{\"error_code\":51,\"error_message\":\"use another one\"}"

static mock_server_t  server;
static audd_client_t *client;
static int            warnings;
static char           last_warning[200];

static void on_deprecation(const char *message, void *user_data)
{
    TEST_ASSERT_EQUAL_PTR(&warnings, user_data);
    ++warnings;
    snprintf(last_warning, sizeof(last_warning), "%s", message);
}

void setUp(void)
{
    char base[64];
    memset(&server, 0, sizeof(server));
    TEST_ASSERT_EQUAL_INT(0, mock_server_start(&server));
    snprintf(base, sizeof(base), "http://127.0.0.1:%d", server.port);
    client = audd_client_new("made-up-token", NULL);
    TEST_ASSERT_EQUAL(AUDD_OK, audd_client_set_api_base_for_testing(client, base));
    warnings = 0;
    last_warning[0] = '\0';
}

void tearDown(void)
{
    mock_server_stop(&server);
    audd_client_free(client);
}

/* One recognition that the server answers with `body`. */
static audd_recognition_t *recognize(const char *body)
{
    audd_recognition_t *r = NULL;
    int before = mock_request_count(&server);
    server.script[0].status = 200;
    server.script[0].body = body;
    server.nscript = 1;
    TEST_ASSERT_EQUAL_MESSAGE(AUDD_OK,
        audd_recognize(client, "https://example.com/a.mp3", NULL, &r), body);
    TEST_ASSERT_EQUAL_INT_MESSAGE(before + 1, mock_wait_requests(&server, before + 1, 2000), body);
    return r;
}

void test_a_result_that_is_no_object_is_no_match(void)
{
    static const char *const bodies[] = {
        "{\"status\":\"success\",\"result\":null}",
        "{\"status\":\"success\"}",
        "{\"status\":\"success\",\"result\":[]}",
        "{\"status\":\"success\",\"result\":[{\"title\":\"T\"}]}",
        "{\"status\":\"success\",\"result\":\"x\"}",
        "{\"status\":\"success\",\"result\":7}",
        "{\"status\":\"success\",\"result\":true}",
    };
    for (size_t i = 0; i < sizeof(bodies) / sizeof(bodies[0]); ++i) {
        TEST_ASSERT_NULL_MESSAGE(recognize(bodies[i]), bodies[i]);
    }
}

void test_the_warning_about_a_deprecated_parameter_reaches_the_function(void)
{
    audd_client_set_on_deprecation(client, on_deprecation, &warnings);
    audd_recognition_t *r = recognize("{\"status\":\"success\",\"result\":{\"title\":\"T\"}," WARNING_51 "}");
    TEST_ASSERT_EQUAL_STRING("T", audd_recognition_get_title(r));
    audd_recognition_free(r);
    TEST_ASSERT_EQUAL_INT(1, warnings);
    TEST_ASSERT_EQUAL_STRING("use another one", last_warning);

    TEST_ASSERT_NULL(recognize("{\"status\":\"success\",\"result\":null," WARNING_51 "}"));
    TEST_ASSERT_EQUAL_INT(2, warnings);

    r = recognize("{\"status\":\"error\",\"error\":{\"error_code\":51,\"error_message\":\"old form\"},"
                  "\"result\":{\"title\":\"T\"}}");
    TEST_ASSERT_EQUAL_STRING("T", audd_recognition_get_title(r));
    audd_recognition_free(r);
    TEST_ASSERT_EQUAL_INT(3, warnings);
    TEST_ASSERT_EQUAL_STRING("old form", last_warning);
}

void test_other_warnings_are_no_deprecation(void)
{
    static const char *const bodies[] = {
        "{\"status\":\"success\",\"result\":null}",
        "{\"status\":\"success\",\"result\":null,\"warning\":{\"error_code\":52,\"error_message\":\"x\"}}",
        "{\"status\":\"success\",\"result\":null,\"warning\":{\"error_code\":[51]}}",
        "{\"status\":\"success\",\"result\":null,\"warning\":\"text\"}",
        "{\"status\":\"success\",\"result\":null,\"warning\":null}",
    };
    audd_client_set_on_deprecation(client, on_deprecation, &warnings);
    for (size_t i = 0; i < sizeof(bodies) / sizeof(bodies[0]); ++i) {
        TEST_ASSERT_NULL(recognize(bodies[i]));
    }
    TEST_ASSERT_EQUAL_INT(0, warnings);
}

void test_without_a_function_the_warning_goes_to_stderr(void)
{
    char text[200] = "";
    FILE *file = tmpfile();
    TEST_ASSERT_NOT_NULL(file);
    fflush(stderr);
    int saved = dup(STDERR_FILENO);
    dup2(fileno(file), STDERR_FILENO);
    audd_recognition_t *r = recognize("{\"status\":\"success\",\"result\":null," WARNING_51 "}");
    fflush(stderr);
    dup2(saved, STDERR_FILENO);
    close(saved);
    rewind(file);
    TEST_ASSERT_NOT_NULL(fgets(text, sizeof(text), file));
    fclose(file);
    TEST_ASSERT_NULL(r);
    TEST_ASSERT_EQUAL_STRING("audd: deprecation: use another one\n", text);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_result_that_is_no_object_is_no_match);
    RUN_TEST(test_the_warning_about_a_deprecated_parameter_reaches_the_function);
    RUN_TEST(test_other_warnings_are_no_deprecation);
    RUN_TEST(test_without_a_function_the_warning_goes_to_stderr);
    return UNITY_END();
}
