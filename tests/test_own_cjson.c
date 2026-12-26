/* test_own_cjson.c — a program can have a cJSON of its own, of any version,
 * next to the SDK's copy: neither of them gets in the way of the other. */
#include "audd.h"
#include "unity.h"

#include <stddef.h>
#include <string.h>

void setUp(void) {}
void tearDown(void) {}

/* This program's own cJSON, as far as it matters here. If the SDK's functions
 * had the same names, this program couldn't be linked, or the SDK would end up
 * in these ones. */
static int g_calls;
void *cJSON_Parse(const char *text);
void *cJSON_ParseWithLength(const char *text, size_t length);
void *cJSON_GetObjectItemCaseSensitive(const void *object, const char *name);
char *cJSON_PrintUnformatted(const void *item);
void  cJSON_Delete(void *item);
void  cJSON_InitHooks(void *hooks);
void *cJSON_Parse(const char *text) { (void)text; ++g_calls; return NULL; }
void *cJSON_ParseWithLength(const char *text, size_t length) { (void)text; (void)length; ++g_calls; return NULL; }
void *cJSON_GetObjectItemCaseSensitive(const void *object, const char *name) { (void)object; (void)name; ++g_calls; return NULL; }
char *cJSON_PrintUnformatted(const void *item) { (void)item; ++g_calls; return NULL; }
void  cJSON_Delete(void *item) { (void)item; ++g_calls; }
void  cJSON_InitHooks(void *hooks) { (void)hooks; ++g_calls; }

void test_the_sdk_uses_its_own_copy(void)
{
    static const char body[] =
        "{\"status\":\"success\",\"result\":{\"radio_id\":7,\"timestamp\":\"2026-04-13 10:31:43\","
        "\"play_length\":111,\"results\":[{\"artist\":\"Alan Walker, A$AP Rocky\",\"title\":\"Live Fast\",\"score\":100}]}}";
    audd_stream_callback_match_t *match = NULL;
    audd_stream_callback_notification_t *notification = NULL;
    char *problem = NULL;
    TEST_ASSERT_EQUAL_INT(AUDD_OK, audd_parse_callback(body, strlen(body), &match, &notification, &problem));
    TEST_ASSERT_NOT_NULL(match);
    TEST_ASSERT_EQUAL_INT(7, (int)audd_stream_callback_match_get_radio_id(match));
    audd_stream_callback_match_free(match);
    TEST_ASSERT_NULL(cJSON_Parse(body));
    TEST_ASSERT_EQUAL_INT(1, g_calls);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_the_sdk_uses_its_own_copy);
    return UNITY_END();
}
