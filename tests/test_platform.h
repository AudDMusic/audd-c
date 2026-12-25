/* test_platform.h - sockets, threads, time and environment variables for the
 * tests. On Windows, the POSIX functions that the tests use are written here
 * in a few lines each. */
#ifndef AUDD_TEST_PLATFORM_H
#define AUDD_TEST_PLATFORM_H

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define TEST_FN static __inline /* no warning about the ones that a test doesn't use */
#else
#define TEST_FN static inline
#endif

#ifdef _WIN32

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>

#ifdef _MSC_VER
typedef SSIZE_T ssize_t;
#define strncasecmp _strnicmp
#endif
#ifndef STDERR_FILENO
#define STDERR_FILENO 2
#endif

typedef HANDLE  pthread_t;
typedef SRWLOCK pthread_mutex_t;

typedef struct {
    void *(*run)(void *);
    void *arg;
} test_thread_t;

TEST_FN unsigned __stdcall test_thread_main(void *thread)
{
    test_thread_t t = *(test_thread_t *)thread;
    free(thread);
    (void)t.run(t.arg);
    return 0;
}

TEST_FN int pthread_create(pthread_t *out, const void *attr, void *(*run)(void *), void *arg)
{
    test_thread_t *t = (test_thread_t *)malloc(sizeof(*t));
    (void)attr;
    *out = NULL;
    if (t == NULL) return -1;
    t->run = run;
    t->arg = arg;
    *out = (HANDLE)_beginthreadex(NULL, 0, test_thread_main, t, 0, NULL);
    if (*out == NULL) free(t);
    return *out == NULL ? -1 : 0;
}

TEST_FN int pthread_join(pthread_t thread, void **result)
{
    (void)result;
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    return 0;
}

TEST_FN int pthread_mutex_init(pthread_mutex_t *m, const void *attr) { (void)attr; InitializeSRWLock(m); return 0; }
TEST_FN int pthread_mutex_destroy(pthread_mutex_t *m) { (void)m; return 0; }
TEST_FN int pthread_mutex_lock(pthread_mutex_t *m) { AcquireSRWLockExclusive(m); return 0; }
TEST_FN int pthread_mutex_unlock(pthread_mutex_t *m) { ReleaseSRWLockExclusive(m); return 0; }

TEST_FN int setenv(const char *name, const char *value, int overwrite) { (void)overwrite; return _putenv_s(name, value); }
TEST_FN int unsetenv(const char *name) { return _putenv_s(name, ""); }

/* A pointer that another thread writes. */
#define TEST_LOAD_POINTER(p) InterlockedCompareExchangePointer((PVOID volatile *)(p), NULL, NULL)

TEST_FN long test_now_ms(void) { return (long)GetTickCount64(); }
TEST_FN void test_sleep_ms(long ms) { Sleep((DWORD)ms); }

TEST_FN void test_sockets_start(void) { WSADATA data; (void)WSAStartup(MAKEWORD(2, 2), &data); }
TEST_FN int  test_poll(struct pollfd *p, int ms) { return WSAPoll(p, 1, ms); }
TEST_FN void test_close_socket(int fd) { closesocket((SOCKET)fd); }
TEST_FN ssize_t test_recv(int fd, char *buf, size_t n) { return recv((SOCKET)fd, buf, (int)n, 0); }
TEST_FN ssize_t test_send(int fd, const char *buf, size_t n) { return send((SOCKET)fd, buf, (int)n, 0); }

/* Files whose names are written in UTF-8. */
TEST_FN FILE *test_fopen(const char *name, const char *mode)
{
    wchar_t wname[512], wmode[8];
    if (MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 512) == 0) return NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, 8) == 0) return NULL;
    return _wfopen(wname, wmode);
}

TEST_FN void test_remove(const char *name)
{
    wchar_t wname[512];
    if (MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 512) != 0) (void)_wremove(wname);
}

#else /* POSIX */

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* A pointer that another thread writes. */
#define TEST_LOAD_POINTER(p) __atomic_load_n((p), __ATOMIC_SEQ_CST)

TEST_FN long test_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

TEST_FN void test_sleep_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

TEST_FN void test_sockets_start(void) {}
TEST_FN int  test_poll(struct pollfd *p, int ms) { return poll(p, 1, ms); }
TEST_FN void test_close_socket(int fd) { close(fd); }
TEST_FN ssize_t test_recv(int fd, char *buf, size_t n) { return recv(fd, buf, n, 0); }
TEST_FN ssize_t test_send(int fd, const char *buf, size_t n) { return send(fd, buf, n, 0); }

TEST_FN FILE *test_fopen(const char *name, const char *mode) { return fopen(name, mode); }
TEST_FN void  test_remove(const char *name) { (void)remove(name); }

#endif

/* A write to a connection that the other side already closed must not end the
 * test program. (Windows has no such signal.) */
TEST_FN void test_ignore_sigpipe(void)
{
#ifdef SIGPIPE
    signal(SIGPIPE, SIG_IGN);
#endif
}

#endif /* AUDD_TEST_PLATFORM_H */
