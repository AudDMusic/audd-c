/* audd_platform.h - what differs between POSIX systems and Windows: locks, threads,
 * waiting, comparing without case, and the names of files. */
#ifndef AUDD_PLATFORM_H
#define AUDD_PLATFORM_H

#include <stddef.h>
#include <stdio.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN /* or else, windows.h brings winsock.h along, which curl.h doesn't get on with */
#  endif
#  include <windows.h>
#else
#  include <pthread.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _WIN32
typedef SRWLOCK         audd_mutex_t;
typedef DWORD           audd_thread_t;
#else
typedef pthread_mutex_t audd_mutex_t;
typedef pthread_t       audd_thread_t;
#endif

int  audd_mutex_init(audd_mutex_t *m); /* 0 ok */
void audd_mutex_destroy(audd_mutex_t *m);
void audd_mutex_lock(audd_mutex_t *m);
void audd_mutex_unlock(audd_mutex_t *m);

audd_thread_t audd_thread_self(void);
int           audd_thread_equal(audd_thread_t a, audd_thread_t b);

/* Runs curl_global_init, once per process, whichever thread comes first. */
void audd_curl_init_once(void);

void audd_sleep_ms(long ms);
int  audd_strncasecmp(const char *a, const char *b, size_t n);

/* ------------------------------------------------------------------ *
 * Files. On Windows, a path is UTF-8, like every other text here; one *
 * that isn't valid UTF-8 is read in the code page of the system.      *
 * ------------------------------------------------------------------ */

typedef enum {
    AUDD_FILE_MISSING,    /* there's no such file, or it's a folder */
    AUDD_FILE_UNREADABLE, /* it's there, but it can't be opened */
    AUDD_FILE_READABLE
} audd_file_state_t;

audd_file_state_t audd_file_state(const char *path);

/* The name without the folders. */
const char *audd_base_name(const char *path);

/* Opens a file for reading its bytes. NULL if that fails. */
FILE *audd_open_file(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* AUDD_PLATFORM_H */
