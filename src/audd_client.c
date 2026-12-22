/* audd_client.c — client lifecycle, options, last-error accessors. */
#include "audd_internal.h"
#include "audd.h"
#include "../include/audd_version.h"

#include <curl/curl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *kEnvToken = "AUDD_API_TOKEN";

audd_options_t audd_options_default(void)
{
    audd_options_t o;
    o.standard_timeout_seconds = 60;
    o.enterprise_timeout_seconds = 3600;
    o.max_attempts = 3;
    o.backoff_ms = 500;
    o.user_agent_suffix = NULL;
    o.ca_bundle_path = NULL;
    return o;
}

static char *make_user_agent(const char *suffix)
{
    if (suffix == NULL || suffix[0] == '\0') {
        return audd_aprintf("audd-c/%s", AUDD_VERSION);
    }
    return audd_aprintf("audd-c/%s %s", AUDD_VERSION, suffix);
}

static pthread_once_t g_curl_once = PTHREAD_ONCE_INIT;

static void curl_global_init_once(void)
{
    curl_global_init(CURL_GLOBAL_DEFAULT);
}

audd_client_t *audd_client_new(const char *api_token, const audd_options_t *options)
{
    pthread_once(&g_curl_once, curl_global_init_once);
    audd_client_t *c = (audd_client_t *)audd_malloc(sizeof(*c));
    if (c == NULL) return NULL;
    memset(c, 0, sizeof(*c));
    if (pthread_mutex_init(&c->lock, NULL) != 0) {
        audd_free(c);
        return NULL;
    }
    c->options = options ? *options : audd_options_default();
    if (c->options.standard_timeout_seconds <= 0) c->options.standard_timeout_seconds = 60;
    if (c->options.enterprise_timeout_seconds <= 0) c->options.enterprise_timeout_seconds = 3600;
    if (c->options.max_attempts <= 0) c->options.max_attempts = 3;
    if (c->options.backoff_ms <= 0) c->options.backoff_ms = 500;

    const char *token = api_token;
    if (token == NULL || token[0] == '\0') {
        token = getenv(kEnvToken);
    }
    if (token != NULL && token[0] != '\0') {
        c->api_token = audd_strdup(token);
        if (c->api_token == NULL) {
            audd_client_free(c);
            return NULL;
        }
    }

    c->user_agent = make_user_agent(c->options.user_agent_suffix);
    if (c->user_agent == NULL) {
        audd_client_free(c);
        return NULL;
    }
    if (c->options.ca_bundle_path != NULL) {
        c->ca_bundle_path = audd_strdup(c->options.ca_bundle_path);
        if (c->ca_bundle_path == NULL) {
            audd_client_free(c);
            return NULL;
        }
    }
    return c;
}

audd_client_t *audd_client_new_strict(const char *api_token,
                                       const audd_options_t *options,
                                       audd_error_t *err)
{
    const char *token = api_token;
    if (token == NULL || token[0] == '\0') {
        token = getenv(kEnvToken);
    }
    if (token == NULL || token[0] == '\0') {
        if (err) *err = AUDD_ERR_AUTHENTICATION;
        return NULL;
    }
    audd_client_t *c = audd_client_new(api_token, options);
    if (c == NULL) {
        if (err) *err = AUDD_ERR_OUT_OF_MEMORY;
        return NULL;
    }
    if (err) *err = AUDD_OK;
    return c;
}

void audd_client_close(audd_client_t *client)
{
    if (client == NULL) return;
    AUDD_FLAG_SET(&client->closed);
}

int audd_client_is_closed(audd_client_t *client)
{
    return client != NULL && AUDD_FLAG_GET(&client->closed) != 0;
}

audd_error_t audd_transport_error(audd_client_t *client)
{
    return audd_client_is_closed(client) ? AUDD_ERR_CLOSED : AUDD_ERR_CONNECTION;
}

const char *audd_client_api_base(const audd_client_t *client)
{
    if (client != NULL && client->api_base != NULL) return client->api_base;
    return "https://api.audd.io";
}

audd_error_t audd_client_set_api_base_for_testing(audd_client_t *client, const char *base)
{
    if (client == NULL) return AUDD_ERR_INVALID_ARGUMENT;
    char *copy = NULL;
    if (base != NULL) {
        copy = audd_strdup(base);
        if (copy == NULL) return AUDD_ERR_OUT_OF_MEMORY;
    }
    audd_free(client->api_base);
    client->api_base = copy;
    return AUDD_OK;
}

void audd_client_free(audd_client_t *client)
{
    if (client == NULL) return;
    AUDD_FLAG_SET(&client->closed);
    audd_free(client->api_token);
    audd_free(client->user_agent);
    audd_free(client->ca_bundle_path);
    audd_free(client->api_base);
    audd_free(client->last_error_message);
    audd_free(client->last_request_id);
    pthread_mutex_destroy(&client->lock);
    audd_free(client);
}

void audd_client_set_on_deprecation(audd_client_t *client,
                                    audd_on_deprecation_fn on_deprecation,
                                    void *user_data)
{
    if (client == NULL) return;
    client->on_deprecation = on_deprecation;
    client->on_deprecation_user_data = user_data;
}

audd_error_t audd_client_set_api_token(audd_client_t *client, const char *new_token)
{
    if (client == NULL || new_token == NULL || new_token[0] == '\0') {
        return AUDD_ERR_INVALID_ARGUMENT;
    }
    char *dup = audd_strdup(new_token);
    if (dup == NULL) return AUDD_ERR_OUT_OF_MEMORY;
    pthread_mutex_lock(&client->lock);
    char *old = client->api_token;
    client->api_token = dup;
    pthread_mutex_unlock(&client->lock);
    /* Free the old token outside the lock — no reader can reach it now, and
     * request builders always snapshot the token under the lock before use. */
    audd_free(old);
    return AUDD_OK;
}

char *audd_client_copy_api_token(audd_client_t *client)
{
    if (client == NULL) return NULL;
    pthread_mutex_lock(&client->lock);
    char *copy = (client->api_token != NULL) ? audd_strdup(client->api_token) : NULL;
    pthread_mutex_unlock(&client->lock);
    return copy;
}

const char *audd_client_api_token(const audd_client_t *client)
{
    if (client == NULL) return NULL;
    return client->api_token;
}

void audd_string_free(char *s)
{
    audd_free(s);
}
