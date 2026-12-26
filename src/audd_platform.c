/* audd_platform.c - see audd_platform.h. */

/* nanosleep is POSIX, not ISO C: a strict -std=c99 build with glibc declares
 * it only when asked. macOS declares it either way. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE) && !defined(__APPLE__)
#define _POSIX_C_SOURCE 200809L
#endif

#include "audd_platform.h"
#include "audd_internal.h"

#include <curl/curl.h>
#include <string.h>

#ifdef _WIN32

int  audd_mutex_init(audd_mutex_t *m) { InitializeSRWLock(m); return 0; }
void audd_mutex_destroy(audd_mutex_t *m) { (void)m; }
void audd_mutex_lock(audd_mutex_t *m) { AcquireSRWLockExclusive(m); }
void audd_mutex_unlock(audd_mutex_t *m) { ReleaseSRWLockExclusive(m); }

audd_thread_t audd_thread_self(void) { return GetCurrentThreadId(); }
int audd_thread_equal(audd_thread_t a, audd_thread_t b) { return a == b; }

static BOOL CALLBACK curl_init(PINIT_ONCE once, PVOID parameter, PVOID *context)
{
    (void)once; (void)parameter; (void)context;
    curl_global_init(CURL_GLOBAL_DEFAULT);
    return TRUE;
}

void audd_curl_init_once(void)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once, curl_init, NULL, NULL);
}

void audd_sleep_ms(long ms) { if (ms > 0) Sleep((DWORD)ms); }

int audd_strncasecmp(const char *a, const char *b, size_t n) { return _strnicmp(a, b, n); }

/* `path` in UTF-16, to be freed with audd_free. NULL if it isn't valid in the
 * code page. */
static wchar_t *widen(UINT code_page, DWORD flags, const char *path)
{
    int      n = MultiByteToWideChar(code_page, flags, path, -1, NULL, 0);
    wchar_t *wide = n > 0 ? (wchar_t *)audd_malloc((size_t)n * sizeof(*wide)) : NULL;
    if (wide != NULL) (void)MultiByteToWideChar(code_page, flags, path, -1, wide, n);
    return wide;
}

/* The attributes of the file, and an open file if it can be read. */
static DWORD open_wide(const char *path, FILE **out)
{
    DWORD    attributes = INVALID_FILE_ATTRIBUTES;
    wchar_t *wide = NULL;
    *out = NULL;
    for (int attempt = 0; attempt < 2 && attributes == INVALID_FILE_ATTRIBUTES; ++attempt) {
        wide = attempt == 0 ? widen(CP_UTF8, MB_ERR_INVALID_CHARS, path) : widen(CP_ACP, 0, path);
        if (wide == NULL) continue;
        attributes = GetFileAttributesW(wide);
        if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            *out = _wfopen(wide, L"rb");
        }
        audd_free(wide);
    }
    return attributes;
}

FILE *audd_open_file(const char *path)
{
    FILE *file;
    (void)open_wide(path, &file);
    return file;
}

audd_file_state_t audd_file_state(const char *path)
{
    FILE *file;
    DWORD attributes = open_wide(path, &file);
    if (file != NULL) {
        fclose(file);
        return AUDD_FILE_READABLE;
    }
    return attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)
        ? AUDD_FILE_MISSING : AUDD_FILE_UNREADABLE;
}

#else /* POSIX */

#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int  audd_mutex_init(audd_mutex_t *m) { return pthread_mutex_init(m, NULL); }
void audd_mutex_destroy(audd_mutex_t *m) { pthread_mutex_destroy(m); }
void audd_mutex_lock(audd_mutex_t *m) { pthread_mutex_lock(m); }
void audd_mutex_unlock(audd_mutex_t *m) { pthread_mutex_unlock(m); }

audd_thread_t audd_thread_self(void) { return pthread_self(); }
int audd_thread_equal(audd_thread_t a, audd_thread_t b) { return pthread_equal(a, b) != 0; }

static void curl_init(void) { curl_global_init(CURL_GLOBAL_DEFAULT); }

void audd_curl_init_once(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, curl_init);
}

void audd_sleep_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

int audd_strncasecmp(const char *a, const char *b, size_t n) { return strncasecmp(a, b, n); }

FILE *audd_open_file(const char *path) { return fopen(path, "rb"); }

audd_file_state_t audd_file_state(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0 || S_ISDIR(st.st_mode)) return AUDD_FILE_MISSING;
    /* Not opened to find out: a pipe can only be read once. */
    return access(path, R_OK) == 0 ? AUDD_FILE_READABLE : AUDD_FILE_UNREADABLE;
}

#endif

const char *audd_base_name(const char *path)
{
    const char *base = path;
    for (const char *p = path; *p != '\0'; ++p) {
#ifdef _WIN32
        if (*p == '\\' || *p == ':') base = p + 1;
#endif
        if (*p == '/') base = p + 1;
    }
    return base;
}
