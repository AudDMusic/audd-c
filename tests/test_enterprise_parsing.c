/* test_enterprise_parsing.c — flatten chunks + read ISRC/UPC + thumbnail. */
#include "audd.h"
#include "audd_internal.h"
#include "unity.h"

#include "../vendor/cJSON/cJSON.h"

void setUp(void) {}
void tearDown(void) {}

void test_flattens_chunks(void)
{
    const char *json = "["
        "{\"songs\":[{\"score\":100,\"artist\":\"A1\",\"title\":\"T1\",\"isrc\":\"US001\",\"upc\":\"000\"}],\"offset\":\"0:00\"},"
        "{\"songs\":[{\"score\":90,\"artist\":\"A2\",\"title\":\"T2\",\"start_offset\":10,\"end_offset\":30}],\"offset\":\"0:30\"}"
    "]";
    cJSON *obj = cJSON_Parse(json);
    TEST_ASSERT_NOT_NULL(obj);
    audd_enterprise_result_t *r = audd_enterprise_from_json(obj);
    cJSON_Delete(obj);
    TEST_ASSERT_NOT_NULL(r);
    TEST_ASSERT_EQUAL_INT(2, (int)audd_enterprise_result_count(r));

    const audd_enterprise_match_t *m1 = audd_enterprise_result_at(r, 0);
    TEST_ASSERT_NOT_NULL(m1);
    TEST_ASSERT_EQUAL_INT(100, audd_enterprise_match_get_score(m1));
    TEST_ASSERT_EQUAL_STRING("A1", audd_enterprise_match_get_artist(m1));
    TEST_ASSERT_EQUAL_STRING("US001", audd_enterprise_match_get_isrc(m1));
    TEST_ASSERT_EQUAL_STRING("000", audd_enterprise_match_get_upc(m1));

    const audd_enterprise_match_t *m2 = audd_enterprise_result_at(r, 1);
    TEST_ASSERT_NOT_NULL(m2);
    TEST_ASSERT_EQUAL_INT(10, audd_enterprise_match_get_start_offset(m2));
    TEST_ASSERT_EQUAL_INT(30, audd_enterprise_match_get_end_offset(m2));

    audd_enterprise_result_free(r);
}

void test_thumbnail_url(void)
{
    const char *json = "[{\"songs\":[{\"score\":1,\"artist\":\"A\",\"title\":\"T\",\"song_link\":\"https://lis.tn/abc\"}],\"offset\":\"0:00\"}]";
    cJSON *obj = cJSON_Parse(json);
    audd_enterprise_result_t *r = audd_enterprise_from_json(obj);
    cJSON_Delete(obj);
    const audd_enterprise_match_t *m = audd_enterprise_result_at(r, 0);
    TEST_ASSERT_EQUAL_STRING("https://lis.tn/abc?thumb",
        audd_enterprise_match_thumbnail_url(m));
    TEST_ASSERT_EQUAL_STRING("https://lis.tn/abc?spotify",
        audd_enterprise_match_streaming_url(m, AUDD_PROVIDER_SPOTIFY));
    TEST_ASSERT_EQUAL_STRING("https://lis.tn/abc?apple",
        audd_enterprise_match_streaming_url(m, AUDD_PROVIDER_APPLE_MUSIC));
    /* lis.tn has no Napster redirect. */
    TEST_ASSERT_NULL(audd_enterprise_match_streaming_url(m, AUDD_PROVIDER_NAPSTER));
    audd_enterprise_result_free(r);
}

void test_song_without_score_parses(void)
{
    /* Enterprise legitimately returns songs with no score (and no
     * isrc/upc/label). Parsing must succeed; missing fields default. */
    const char *json = "[{\"songs\":[{"
        "\"artist\":\"A\",\"title\":\"T\",\"album\":\"Alb\","
        "\"release_date\":\"2020-01-01\",\"song_link\":\"https://lis.tn/x\""
    "}],\"offset\":\"0:00\"}]";
    cJSON *obj = cJSON_Parse(json);
    TEST_ASSERT_NOT_NULL(obj);
    audd_enterprise_result_t *r = audd_enterprise_from_json(obj);
    cJSON_Delete(obj);

    /* No error path exists: a valid response always yields a result. */
    TEST_ASSERT_NOT_NULL(r);
    TEST_ASSERT_EQUAL_INT(1, (int)audd_enterprise_result_count(r));

    const audd_enterprise_match_t *m = audd_enterprise_result_at(r, 0);
    TEST_ASSERT_NOT_NULL(m);
    /* score absent -> defaults to 0, not an error */
    TEST_ASSERT_EQUAL_INT(0, audd_enterprise_match_get_score(m));
    /* absent string fields -> NULL */
    TEST_ASSERT_NULL(audd_enterprise_match_get_isrc(m));
    TEST_ASSERT_NULL(audd_enterprise_match_get_upc(m));
    TEST_ASSERT_NULL(audd_enterprise_match_get_label(m));
    /* present fields still read */
    TEST_ASSERT_EQUAL_STRING("A", audd_enterprise_match_get_artist(m));
    TEST_ASSERT_EQUAL_STRING("T", audd_enterprise_match_get_title(m));

    audd_enterprise_result_free(r);
}

void test_chunk_offset_to_seconds(void)
{
    /* Chunk "00:01:00" (60s) carries a song at fragment-relative 4200ms-
     * 11800ms; the SDK places it at 64.2s-71.8s in the user's file. A chunk
     * without an offset leaves the seconds fields at the -1.0 sentinel. */
    const char *json = "["
        "{\"offset\":\"00:01:00\",\"songs\":[{"
            "\"score\":100,\"artist\":\"A\",\"title\":\"T\","
            "\"start_offset\":4200,\"end_offset\":11800}]},"
        "{\"songs\":[{\"score\":80,\"artist\":\"B\",\"title\":\"U\","
            "\"start_offset\":1000,\"end_offset\":2000}]}"
    "]";
    cJSON *obj = cJSON_Parse(json);
    TEST_ASSERT_NOT_NULL(obj);
    audd_enterprise_result_t *r = audd_enterprise_from_json(obj);
    cJSON_Delete(obj);
    TEST_ASSERT_NOT_NULL(r);
    TEST_ASSERT_EQUAL_INT(2, (int)audd_enterprise_result_count(r));

    const audd_enterprise_match_t *m1 = audd_enterprise_result_at(r, 0);
    TEST_ASSERT_NOT_NULL(m1);
    /* Compare in tenths to stay in integer space (Unity double assertions are
     * disabled in this build). 64.2s and 71.8s. */
    TEST_ASSERT_INT_WITHIN(1, 642,
        (int)(audd_enterprise_match_get_start_seconds(m1) * 10.0 + 0.5));
    TEST_ASSERT_INT_WITHIN(1, 718,
        (int)(audd_enterprise_match_get_end_seconds(m1) * 10.0 + 0.5));
    /* raw fragment-relative ms are preserved behind the seconds fields */
    TEST_ASSERT_EQUAL_INT(4200, audd_enterprise_match_get_start_offset(m1));
    TEST_ASSERT_EQUAL_INT(11800, audd_enterprise_match_get_end_offset(m1));

    const audd_enterprise_match_t *m2 = audd_enterprise_result_at(r, 1);
    TEST_ASSERT_NOT_NULL(m2);
    /* sentinel: chunk had no offset, so seconds stay unknown */
    TEST_ASSERT_EQUAL_INT(-10,
        (int)(audd_enterprise_match_get_start_seconds(m2) * 10.0));
    TEST_ASSERT_EQUAL_INT(-10,
        (int)(audd_enterprise_match_get_end_seconds(m2) * 10.0));

    audd_enterprise_result_free(r);
}

/* 24 + 9.02 is 33.019999999999996 in floating point. */
void test_positions_are_exact_to_the_millisecond(void)
{
    cJSON *obj = cJSON_Parse("[{\"offset\":\"00:24\",\"songs\":[{"
        "\"title\":\"T\",\"start_offset\":9020,\"end_offset\":9980}]}]");
    audd_enterprise_result_t *r = audd_enterprise_from_json(obj);
    cJSON_Delete(obj);
    const audd_enterprise_match_t *m = audd_enterprise_result_at(r, 0);
    TEST_ASSERT_TRUE(audd_enterprise_match_get_start_seconds(m) == 33.02);
    TEST_ASSERT_TRUE(audd_enterprise_match_get_end_seconds(m) == 33.98);
    audd_enterprise_result_free(r);
}

/* A match from a custom catalog can come without an end_offset. An end of 0
 * would be before the start. */
void test_without_an_end_offset_the_end_is_unknown(void)
{
    cJSON *obj = cJSON_Parse("[{\"offset\":\"00:24\",\"songs\":["
        "{\"audio_id\":7,\"start_offset\":1},"
        "{\"audio_id\":8,\"start_offset\":1,\"end_offset\":0}]}]");
    audd_enterprise_result_t *r = audd_enterprise_from_json(obj);
    cJSON_Delete(obj);
    TEST_ASSERT_EQUAL_INT(2, (int)audd_enterprise_result_count(r));
    for (size_t i = 0; i < 2; ++i) {
        const audd_enterprise_match_t *m = audd_enterprise_result_at(r, i);
        TEST_ASSERT_TRUE(audd_enterprise_match_get_start_seconds(m) == 24.001);
        TEST_ASSERT_TRUE(audd_enterprise_match_get_end_seconds(m) == -1.0);
    }
    audd_enterprise_result_free(r);
}

void test_custom_catalog_match_audio_id(void)
{
    /* Full enterprise response for a custom-catalog match (fixture
     * enterprise_custom_match.json): audio_id instead of artist/title. */
    const char *body = "{\"status\":\"success\",\"result\":[{\"songs\":[{"
        "\"score\":100,\"timecode\":\"01:45\",\"audio_id\":146,"
        "\"start_offset\":0,\"end_offset\":11960}],\"offset\":\"00:24\"}],"
        "\"execution_time\":\"143.512004ms\"}";
    cJSON *root = cJSON_Parse(body);
    TEST_ASSERT_NOT_NULL(root);
    audd_enterprise_result_t *r =
        audd_enterprise_from_json(cJSON_GetObjectItemCaseSensitive(root, "result"));
    cJSON_Delete(root);
    TEST_ASSERT_NOT_NULL(r);
    TEST_ASSERT_EQUAL_INT(1, (int)audd_enterprise_result_count(r));

    const audd_enterprise_match_t *m = audd_enterprise_result_at(r, 0);
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_TRUE(audd_enterprise_match_has_audio_id(m));
    TEST_ASSERT_EQUAL_INT(146, audd_enterprise_match_get_audio_id(m));
    TEST_ASSERT_TRUE(audd_enterprise_match_is_custom_match(m));
    TEST_ASSERT_FALSE(audd_enterprise_match_is_public_match(m));
    TEST_ASSERT_EQUAL_STRING("01:45", audd_enterprise_match_get_timecode(m));
    TEST_ASSERT_NULL(audd_enterprise_match_get_artist(m));
    audd_enterprise_result_free(r);
}

void test_public_match_has_no_audio_id(void)
{
    const char *json = "[{\"songs\":[{\"score\":100,\"artist\":\"A\",\"title\":\"T\","
        "\"isrc\":\"US001\",\"upc\":\"000\"}],\"offset\":\"0:00\"}]";
    cJSON *obj = cJSON_Parse(json);
    audd_enterprise_result_t *r = audd_enterprise_from_json(obj);
    cJSON_Delete(obj);
    const audd_enterprise_match_t *m = audd_enterprise_result_at(r, 0);
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_FALSE(audd_enterprise_match_has_audio_id(m));
    TEST_ASSERT_EQUAL_INT(0, audd_enterprise_match_get_audio_id(m));
    TEST_ASSERT_FALSE(audd_enterprise_match_is_custom_match(m));
    TEST_ASSERT_TRUE(audd_enterprise_match_is_public_match(m));
    audd_enterprise_result_free(r);

    /* NULL-safe getters. */
    TEST_ASSERT_FALSE(audd_enterprise_match_has_audio_id(NULL));
    TEST_ASSERT_EQUAL_INT(0, audd_enterprise_match_get_audio_id(NULL));
    TEST_ASSERT_FALSE(audd_enterprise_match_is_custom_match(NULL));
    TEST_ASSERT_FALSE(audd_enterprise_match_is_public_match(NULL));
}

void test_empty_result(void)
{
    cJSON *obj = cJSON_CreateArray();
    audd_enterprise_result_t *r = audd_enterprise_from_json(obj);
    cJSON_Delete(obj);
    TEST_ASSERT_NOT_NULL(r);
    TEST_ASSERT_EQUAL_INT(0, (int)audd_enterprise_result_count(r));
    TEST_ASSERT_NULL(audd_enterprise_result_at(r, 0));
    audd_enterprise_result_free(r);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_flattens_chunks);
    RUN_TEST(test_thumbnail_url);
    RUN_TEST(test_song_without_score_parses);
    RUN_TEST(test_chunk_offset_to_seconds);
    RUN_TEST(test_positions_are_exact_to_the_millisecond);
    RUN_TEST(test_without_an_end_offset_the_end_is_unknown);
    RUN_TEST(test_custom_catalog_match_audio_id);
    RUN_TEST(test_public_match_has_no_audio_id);
    RUN_TEST(test_empty_result);
    return UNITY_END();
}
