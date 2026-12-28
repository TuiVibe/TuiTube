#include "diagnostics.h"

#ifdef TT_DIAGNOSTICS

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
static SRWLOCK g_diagnostics_lock = SRWLOCK_INIT;
#define diagnostics_lock() AcquireSRWLockExclusive(&g_diagnostics_lock)
#define diagnostics_unlock() ReleaseSRWLockExclusive(&g_diagnostics_lock)
#else
#include <pthread.h>
static pthread_mutex_t g_diagnostics_lock = PTHREAD_MUTEX_INITIALIZER;
#define diagnostics_lock() ((void)pthread_mutex_lock(&g_diagnostics_lock))
#define diagnostics_unlock() ((void)pthread_mutex_unlock(&g_diagnostics_lock))
#endif

static _Thread_local const char *g_operation;
static _Thread_local uint64_t g_generation;

static const char *job_operation(HttpJobType type) {
    switch (type) {
        case JOB_SEARCH: return "search";
        case JOB_BROWSE: return "browse";
        case JOB_NEXT: return "next";
        case JOB_DETAIL: return "metadata";
        case JOB_FEED: return "feed";
        case JOB_RESOLVE_URL: return "resolve";
        case JOB_AUTOPLAY: return "autoplay";
        case JOB_AUTOPLAY_TITLE: return "autoplay_title";
        case JOB_SPONSORBLOCK: return "sponsorblock";
        case JOB_HOST_VIDEO: return "host_video";
        case JOB_ORIGINAL_TITLE: return "original_title";
        case JOB_THUMBNAIL: return "thumbnail";
    }
    return "unknown";
}

void diagnostics_set_context(HttpJobType type, uint64_t generation) {
    g_operation = job_operation(type);
    g_generation = generation;
}

void diagnostics_clear_context(void) {
    g_operation = NULL;
}

void diagnostics_job(const char *severity, const char *event, HttpJobType type,
                     uint64_t generation, const char *reason) {
    diagnostics_log(severity, "app", event, "op=%s gen=%llu%s%s", job_operation(type),
                    (unsigned long long)generation, reason ? " reason=" : "", reason ? reason : "");
}

void diagnostics_log(const char *severity, const char *module, const char *event,
                    const char *format, ...) {
#ifdef _WIN32
    DWORD last_error = GetLastError();
#endif
    int saved_errno = errno;
    time_t now = time(NULL);
    struct tm local;
    char timestamp[32] = "0000-00-00T00:00:00";
    char message[768] = "";
#ifdef _WIN32
    if (localtime_s(&local, &now) == 0) {
#else
    if (localtime_r(&now, &local) != NULL) {
#endif
        (void)strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%S", &local);
    }

    va_list args;
    va_start(args, format);
    if (vsnprintf(message, sizeof(message), format, args) < 0) message[0] = '\0';
    va_end(args);
    for (char *p = message; *p; p++) {
        if (*p == '\n' || *p == '\r') *p = ' ';
    }

    diagnostics_lock();
    if (g_operation) {
        (void)fprintf(stderr, "%s [%s] %s.%s op=%s gen=%llu %s\n",
                      timestamp, severity, module, event,
                      g_operation, (unsigned long long)g_generation, message);
    } else {
        (void)fprintf(stderr, "%s [%s] %s.%s %s\n", timestamp, severity, module, event, message);
    }
    (void)fflush(stderr);
    diagnostics_unlock();
    errno = saved_errno;
#ifdef _WIN32
    SetLastError(last_error);
#endif
}

#endif
