/* test_pre_upload_classification.c — pre-upload failure classification.
 *
 * Recognition requests are metered and mutating requests change state; the
 * retry layer may only re-send them when the failure provably happened
 * before any request-body byte reached the server.
 * audd_failure_is_pre_upload gates that decision: a failure counts as
 * pre-upload only when the curl probes show zero uploaded body bytes AND no
 * HTTP status line. test_post_upload_timeout.c has the same cases with a real
 * server. */
#include "audd.h"
#include "audd_internal.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

void test_nothing_sent_and_nothing_received_is_pre_upload(void)
{
    TEST_ASSERT_EQUAL_INT(1, audd_failure_is_pre_upload(0, 0));
}

/* The server may already have done (and billed) the metered work. */
void test_a_sent_body_is_not_pre_upload(void)
{
    TEST_ASSERT_EQUAL_INT(0, audd_failure_is_pre_upload(1, 0));
    TEST_ASSERT_EQUAL_INT(0, audd_failure_is_pre_upload(48213, 0));
    TEST_ASSERT_EQUAL_INT(0, audd_failure_is_pre_upload(48213, 200));
}

/* A status line arrived, so a server has the request. After a redirect, the
 * count of the body bytes starts again. */
void test_a_status_line_is_not_pre_upload(void)
{
    TEST_ASSERT_EQUAL_INT(0, audd_failure_is_pre_upload(0, 200));
    TEST_ASSERT_EQUAL_INT(0, audd_failure_is_pre_upload(0, 307));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_nothing_sent_and_nothing_received_is_pre_upload);
    RUN_TEST(test_a_sent_body_is_not_pre_upload);
    RUN_TEST(test_a_status_line_is_not_pre_upload);
    return UNITY_END();
}
