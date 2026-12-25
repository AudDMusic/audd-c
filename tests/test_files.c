/* test_files.c - a file is sent with its name and its bytes, whatever letters
 * the name has, and a file that can't be read is refused before anything is
 * sent. */
#include "audd.h"
#include "audd_internal.h"
#include "mock_http_server.h"
#include "unity.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* "Bjo:rk - To:kyo:.mp3" with its real letters, in UTF-8: \xC3\xB6 is a letter
 * of Latin-1, \xE6\x9D\xB1\xE4\xBA\xAC are two Japanese ones. */
#define NAME "Bj\xC3\xB6rk - \xE6\x9D\xB1\xE4\xBA\xAC.mp3"

/* Bytes that a file opened as a text would lose or end at. */
static const char kStart[] = "ID3\0\x1A\r\n\r\n";
#define START_LEN (sizeof(kStart) - 1)

static mock_server_t  server;
static audd_client_t *client;

void setUp(void)
{
    char base[64];
    memset(&server, 0, sizeof(server));
    server.script[0].status = 200;
    server.script[0].body = "{\"status\":\"success\",\"result\":null}";
    server.nscript = 1;
    TEST_ASSERT_EQUAL_INT(0, mock_server_start(&server));
    snprintf(base, sizeof(base), "http://127.0.0.1:%d", server.port);
    client = audd_client_new("made-up-token", NULL);
    TEST_ASSERT_EQUAL(AUDD_OK, audd_client_set_api_base_for_testing(client, base));
}

void tearDown(void)
{
    mock_server_stop(&server);
    audd_client_free(client);
}

/* A file with kStart and `more` other bytes. */
static void write_file(const char *name, size_t more)
{
    test_remove(name); /* from a run that was broken off */
    FILE *f = test_fopen(name, "wb");
    TEST_ASSERT_NOT_NULL_MESSAGE(f, name);
    TEST_ASSERT_EQUAL_UINT(START_LEN, fwrite(kStart, 1, START_LEN, f));
    for (size_t i = 0; i < more; ++i) fputc('x', f);
    TEST_ASSERT_EQUAL_INT(0, fclose(f));
}

/* The beginning of request `i` has these bytes somewhere. */
static int request_has(int i, const char *bytes, size_t n)
{
    for (size_t at = 0; at + n <= MOCK_REQ_MAX; ++at) {
        if (memcmp(server.reqs[i] + at, bytes, n) == 0) return 1;
    }
    return 0;
}

static long content_length(int i)
{
    const char *p = strstr(server.reqs[i], "Content-Length: ");
    TEST_ASSERT_NOT_NULL_MESSAGE(p, "the length of the upload isn't known");
    return strtol(p + 16, NULL, 10);
}

/* The two uploads differ in 1,000 bytes of the file, and in nothing else. */
static void check_uploads(void)
{
    static const char name[] = "filename=\"" NAME "\"";
    TEST_ASSERT_EQUAL_INT(2, mock_wait_requests(&server, 2, 2000));
    for (int i = 0; i < 2; ++i) {
        TEST_ASSERT_TRUE_MESSAGE(request_has(i, name, sizeof(name) - 1), server.reqs[i]);
        TEST_ASSERT_TRUE_MESSAGE(request_has(i, kStart, START_LEN), "the beginning of the file is another one");
    }
    TEST_ASSERT_TRUE(content_length(0) > 300000);
    TEST_ASSERT_EQUAL_INT(1000, content_length(1) - content_length(0));
}

void test_a_file_is_sent_with_its_name_and_its_bytes(void)
{
    audd_recognition_t *r = NULL;
    for (size_t more = 300000; more <= 301000; more += 1000) {
        write_file(NAME, more);
        TEST_ASSERT_EQUAL_MESSAGE(AUDD_OK, audd_recognize(client, "./" NAME, NULL, &r), audd_last_error_message(client));
        test_remove(NAME);
        TEST_ASSERT_NULL(r);
    }
    check_uploads();
}

void test_a_file_is_uploaded_to_the_own_catalog(void)
{
    for (size_t more = 300000; more <= 301000; more += 1000) {
        write_file(NAME, more);
        TEST_ASSERT_EQUAL_MESSAGE(AUDD_OK, audd_custom_catalog_add(client, 7, NAME), audd_last_error_message(client));
        test_remove(NAME);
    }
    check_uploads();
}

static void check_refused(const char *source, const char *why)
{
    audd_recognition_t *r = NULL;
    audd_enterprise_result_t *e = NULL;
    TEST_ASSERT_EQUAL(AUDD_ERR_INVALID_ARGUMENT, audd_recognize(client, source, NULL, &r));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(audd_last_error_message(client), why), audd_last_error_message(client));
    TEST_ASSERT_EQUAL(AUDD_ERR_INVALID_ARGUMENT, audd_recognize_enterprise(client, source, NULL, &e));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(audd_last_error_message(client), why), audd_last_error_message(client));
    TEST_ASSERT_EQUAL(AUDD_ERR_INVALID_ARGUMENT, audd_custom_catalog_add(client, 7, source));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(audd_last_error_message(client), why), audd_last_error_message(client));
    test_sleep_ms(100);
    TEST_ASSERT_EQUAL_INT(0, mock_request_count(&server));
}

void test_a_file_that_is_not_there_is_refused(void)
{
    check_refused("no " NAME, "existing file");
}

void test_a_folder_is_refused(void)
{
    check_refused(".", "existing file");
}

void test_a_file_that_cannot_be_read_is_refused(void)
{
    static const char name[] = "closed-" NAME;
    write_file(name, 10);
#ifdef _WIN32
    /* Another program has it open and lets nobody in. */
    wchar_t wide[512];
    TEST_ASSERT_TRUE(MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, 512) > 0);
    HANDLE other = CreateFileW(wide, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    TEST_ASSERT_TRUE(other != INVALID_HANDLE_VALUE);
    check_refused(name, "can't be read");
    CloseHandle(other);
#else
    TEST_ASSERT_EQUAL_INT(0, chmod(name, 0));
    FILE *f = fopen(name, "rb");
    if (f == NULL) check_refused(name, "can't be read");
    else fclose(f); /* root can read every file */
#endif
    test_remove(name);
}

/* The file was there when the source was checked, and is gone when it's sent. */
void test_an_upload_without_its_file_is_not_sent(void)
{
    char                 url[64];
    int                  body_was_uploaded = 1;
    audd_http_file_t     file = { "file", "a.mp3", NULL, "no " NAME, NULL, 0 };
    audd_http_form_t     form = { NULL, &file };
    audd_http_response_t resp;
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/", server.port);
    TEST_ASSERT_EQUAL_INT(-1, audd_http_post(client, url, &form, 5, &resp, &body_was_uploaded));
    TEST_ASSERT_EQUAL_INT(0, body_was_uploaded);
    TEST_ASSERT_EQUAL_STRING("audd: the file can't be read", audd_last_error_message(client));
    test_sleep_ms(100);
    TEST_ASSERT_EQUAL_INT(0, mock_request_count(&server));
}

#ifdef _WIN32
void test_a_folder_with_backslashes_is_not_a_part_of_the_name(void)
{
    audd_recognition_t *r = NULL;
    for (size_t more = 300000; more <= 301000; more += 1000) {
        write_file(NAME, more);
        TEST_ASSERT_EQUAL_MESSAGE(AUDD_OK, audd_recognize(client, ".\\" NAME, NULL, &r), audd_last_error_message(client));
        test_remove(NAME);
    }
    check_uploads();
}

void test_a_name_in_the_code_page_of_the_system_is_found_too(void)
{
    audd_recognition_t *r = NULL;
    if (GetACP() != 1252) TEST_IGNORE_MESSAGE("for the code page of Western Europe and the Americas");
    write_file("Bj\xC3\xB6rk.mp3", 10);
    TEST_ASSERT_EQUAL_MESSAGE(AUDD_OK, audd_recognize(client, "Bj\xF6rk.mp3", NULL, &r), audd_last_error_message(client));
    test_remove("Bj\xC3\xB6rk.mp3");
    TEST_ASSERT_EQUAL_INT(1, mock_wait_requests(&server, 1, 2000));
    TEST_ASSERT_TRUE(request_has(0, kStart, START_LEN));
}
#endif

int main(void)
{
    test_ignore_sigpipe();
    UNITY_BEGIN();
    RUN_TEST(test_a_file_is_sent_with_its_name_and_its_bytes);
    RUN_TEST(test_a_file_is_uploaded_to_the_own_catalog);
    RUN_TEST(test_a_file_that_is_not_there_is_refused);
    RUN_TEST(test_a_folder_is_refused);
    RUN_TEST(test_a_file_that_cannot_be_read_is_refused);
    RUN_TEST(test_an_upload_without_its_file_is_not_sent);
#ifdef _WIN32
    RUN_TEST(test_a_folder_with_backslashes_is_not_a_part_of_the_name);
    RUN_TEST(test_a_name_in_the_code_page_of_the_system_is_found_too);
#endif
    return UNITY_END();
}
