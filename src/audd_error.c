/* audd_error.c — error sentinel mapping + last-error scratch. */
#include "audd_internal.h"
#include "audd.h"

#include <string.h>

audd_error_t audd_sentinel_for_code(int code)
{
    switch (code) {
    case 900:
    case 901:
    case 903:
        return AUDD_ERR_AUTHENTICATION;
    case 902:
        return AUDD_ERR_QUOTA;
    case 904:
    case 905:
        return AUDD_ERR_SUBSCRIPTION;
    case 50:
    case 51:
    case 600:
    case 601:
    case 602:
    case 612:
    case 700:
    case 701:
    case 702:
    case 906:
        return AUDD_ERR_INVALID_REQUEST;
    case 300:
    case 400:
    case 500:
        return AUDD_ERR_INVALID_AUDIO;
    case 610:
        return AUDD_ERR_STREAM_LIMIT;
    case 611:
    case 613:
    case 614:
        return AUDD_ERR_RATE_LIMIT;
    case 907:
        return AUDD_ERR_NOT_RELEASED;
    case 19:
    case 31337:
        return AUDD_ERR_BLOCKED;
    case 20:
        return AUDD_ERR_NEEDS_UPDATE;
    default:
        return AUDD_ERR_SERVER;
    }
}

const char *audd_error_string(audd_error_t err)
{
    switch (err) {
    case AUDD_OK:                        return "ok";
    case AUDD_ERR_AUTHENTICATION:        return "audd: authentication error";
    case AUDD_ERR_QUOTA:                 return "audd: quota exceeded";
    case AUDD_ERR_SUBSCRIPTION:          return "audd: endpoint not enabled on token";
    case AUDD_ERR_CUSTOM_CATALOG_ACCESS: return "audd: custom catalog access denied";
    case AUDD_ERR_INVALID_REQUEST:       return "audd: invalid request";
    case AUDD_ERR_INVALID_AUDIO:         return "audd: invalid audio";
    case AUDD_ERR_RATE_LIMIT:            return "audd: rate limit reached";
    case AUDD_ERR_STREAM_LIMIT:          return "audd: stream slot limit reached";
    case AUDD_ERR_NOT_RELEASED:          return "audd: song not yet released";
    case AUDD_ERR_BLOCKED:               return "audd: blocked by audd security";
    case AUDD_ERR_NEEDS_UPDATE:          return "audd: client update required";
    case AUDD_ERR_SERVER:                return "audd: server error";
    case AUDD_ERR_CONNECTION:            return "audd: connection error";
    case AUDD_ERR_SERIALIZATION:         return "audd: serialization error";
    case AUDD_ERR_INVALID_ARGUMENT:      return "audd: invalid argument";
    case AUDD_ERR_OUT_OF_MEMORY:         return "audd: out of memory";
    case AUDD_ERR_IO:                    return "audd: I/O error";
    case AUDD_ERR_CLOSED:                return "audd: client closed";
    case AUDD_ERR_NOT_FOUND:             return "audd: not found";
    }
    return "audd: unknown error";
}

/* ------------------------------------------------------------------ *
 * The last error of a client, for each thread that uses it.           *
 * ------------------------------------------------------------------ */

/* If more threads than this use one client, the one whose last call is the
 * longest ago makes room for a new one. */
#define MAX_THREAD_ERRORS 256

/* This thread's own, or NULL. With the lock held. */
static audd_thread_error_t *find_own(audd_client_t *client)
{
    const audd_thread_t self = audd_thread_self();
    for (audd_thread_error_t *e = &client->errors; e != NULL; e = e->next) {
        if (e->used != 0 && audd_thread_equal(e->thread, self)) return e;
    }
    return NULL;
}

/* A new one for this thread. Never NULL: without memory, too, there's one that
 * can be reused. With the lock held. */
static audd_thread_error_t *add_own(audd_client_t *client)
{
    audd_thread_error_t *e = NULL;
    if (client->errors.used == 0) {
        e = &client->errors;
        client->nerrors = 1;
    } else if (client->nerrors < MAX_THREAD_ERRORS) {
        e = (audd_thread_error_t *)audd_malloc(sizeof(*e));
        if (e != NULL) {
            e->next = client->errors.next;
            client->errors.next = e;
            client->nerrors++;
        }
    }
    if (e == NULL) {
        e = &client->errors;
        for (audd_thread_error_t *other = e->next; other != NULL; other = other->next) {
            if (other->used < e->used) e = other;
        }
    }
    e->thread = audd_thread_self();
    e->failed = 0;
    e->code = 0;
    e->message[0] = '\0';
    e->request_id[0] = '\0';
    return e;
}

/* This thread's own, to be written by its call. With the lock held. */
static audd_thread_error_t *own(audd_client_t *client)
{
    audd_thread_error_t *e = find_own(client);
    if (e == NULL) e = add_own(client);
    e->used = ++client->ncalls;
    client->latest_error = e;
    return e;
}

/* What the getters return: the error of this thread's last call if it failed,
 * and otherwise whatever the client's latest call, in any thread, has left.
 * NULL before the first call. With the lock held. */
static const audd_thread_error_t *last(audd_client_t *client)
{
    const audd_thread_error_t *e = find_own(client);
    return e != NULL && e->failed ? e : client->latest_error;
}

/* Copies a UTF-8 text, or as many whole letters of it as there's room for. */
static void copy_text(char *to, size_t room, const char *text)
{
    size_t n = text != NULL ? strlen(text) : 0;
    if (n >= room) {
        n = room - 1;
        while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) --n;
    }
    if (n > 0) memmove(to, text, n);
    to[n] = '\0';
}

void audd_client_set_error(audd_client_t *client, const char *message, int api_code)
{
    if (client == NULL) return;
    audd_mutex_lock(&client->lock);
    audd_thread_error_t *e = own(client);
    e->failed = 1;
    e->code = api_code;
    copy_text(e->message, sizeof(e->message), message);
    audd_mutex_unlock(&client->lock);
}

void audd_client_set_request_id(audd_client_t *client, const char *rid)
{
    if (client == NULL) return;
    audd_mutex_lock(&client->lock);
    audd_thread_error_t *e = own(client);
    copy_text(e->request_id, sizeof(e->request_id), rid);
    audd_mutex_unlock(&client->lock);
}

void audd_client_clear_error(audd_client_t *client)
{
    if (client == NULL) return;
    audd_mutex_lock(&client->lock);
    audd_thread_error_t *e = own(client);
    e->failed = 0;
    e->code = 0;
    e->message[0] = '\0';
    audd_mutex_unlock(&client->lock);
}

audd_error_t audd_client_fail(audd_client_t *client, audd_error_t error, const char *message)
{
    audd_client_set_error(client, message, 0);
    return error;
}

const char *audd_last_error_message(const audd_client_t *client)
{
    audd_client_t *c = (audd_client_t *)client;
    if (c == NULL) return "";
    audd_mutex_lock(&c->lock);
    const audd_thread_error_t *e = last(c);
    audd_mutex_unlock(&c->lock);
    return e != NULL ? e->message : "";
}

int audd_last_error_code(const audd_client_t *client)
{
    audd_client_t *c = (audd_client_t *)client;
    if (c == NULL) return 0;
    audd_mutex_lock(&c->lock);
    const audd_thread_error_t *e = last(c);
    int code = e != NULL ? e->code : 0;
    audd_mutex_unlock(&c->lock);
    return code;
}

const char *audd_last_request_id(const audd_client_t *client)
{
    audd_client_t *c = (audd_client_t *)client;
    if (c == NULL) return "";
    audd_mutex_lock(&c->lock);
    const audd_thread_error_t *e = last(c);
    audd_mutex_unlock(&c->lock);
    return e != NULL ? e->request_id : "";
}
