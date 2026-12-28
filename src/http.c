#include "http.h"
#include "diagnostics.h"
#include "util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>
#endif

#define HTTP_USER_AGENT "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"
#define HTTP_JOB_QUEUE_CAP 256

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    size_t max_bytes;
    bool overflow;
} CurlWriteCtx;

typedef struct {
    HttpJobType type;
    uint64_t request_gen;
    void *arg;
    HttpWorkFn work_fn;
    HttpFreeFn free_arg;
    HttpFreeFn free_res;
    struct ResultNode *terminal;
} QueuedJob;

typedef struct ResultNode {
    HttpResult res;
    struct ResultNode *next;
} ResultNode;

struct HttpPool {
#ifdef _WIN32
    HANDLE *threads;
    CRITICAL_SECTION mu;
    CONDITION_VARIABLE cond;
    HANDLE notify_event;
#else
    pthread_t *threads;
    pthread_mutex_t mu;
    pthread_cond_t cond;
    int notify_fds[2];
#endif
    int num_threads;

    bool stop;
    uint64_t active_gen;
    uint64_t active_detail_gen;

    QueuedJob jobs[HTTP_JOB_QUEUE_CAP];
    size_t job_count;

    ResultNode *res_head;
    ResultNode *res_tail;
};

#ifdef TT_DIAGNOSTICS
/* Even path segments can identify media. Only return fixed service labels. */
static const char *http_diagnostic_endpoint(const char *url) {
    static const char *const routes[] = {
        "youtube.com/youtubei/v1/search", "youtube.com/youtubei/v1/browse",
        "youtube.com/youtubei/v1/next", "youtube.com/youtubei/v1/player",
        "youtube.com/youtubei/v1/navigation/resolve_url", "youtube.com/feeds/videos.xml",
        "youtube.com/oembed", "youtube.com/watch", "youtube.com/playlist"
    };
    if (!url || !*url) return "invalid";
    if (curl_strnequal(url, "https://", 8)) url += 8;
    else if (curl_strnequal(url, "http://", 7)) url += 7;
    if (curl_strnequal(url, "www.", 4)) url += 4;
    size_t len = strcspn(url, "?#");
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        if (len == strlen(routes[i]) && curl_strnequal(url, routes[i], len)) return routes[i];
    }
    static const char *const prefixes[] = {
        "i.ytimg.com/vi/", "i.ytimg.com/vi_webp/", "yt3.ggpht.com/",
        "yt3.googleusercontent.com/", "sponsor.ajay.app/api/skipSegments/"
    };
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        if (curl_strnequal(url, prefixes[i], strlen(prefixes[i]))) return prefixes[i];
    }
    return "external/<redacted>";
}
#endif

static void pool_lock(HttpPool *pool) {
#ifdef _WIN32
    EnterCriticalSection(&pool->mu);
#else
    pthread_mutex_lock(&pool->mu);
#endif
}

static void pool_unlock(HttpPool *pool) {
#ifdef _WIN32
    LeaveCriticalSection(&pool->mu);
#else
    pthread_mutex_unlock(&pool->mu);
#endif
}

static void pool_cond_wait(HttpPool *pool) {
#ifdef _WIN32
    SleepConditionVariableCS(&pool->cond, &pool->mu, INFINITE);
#else
    pthread_cond_wait(&pool->cond, &pool->mu);
#endif
}

static void pool_cond_signal(HttpPool *pool) {
#ifdef _WIN32
    WakeConditionVariable(&pool->cond);
#else
    pthread_cond_signal(&pool->cond);
#endif
}

static void pool_cond_broadcast(HttpPool *pool) {
#ifdef _WIN32
    WakeAllConditionVariable(&pool->cond);
#else
    pthread_cond_broadcast(&pool->cond);
#endif
}

bool http_global_init(void) {
#ifdef _WIN32
    /* Prefer Windows Schannel when multi-SSL libcurl is available; falls back cleanly otherwise */
    (void)curl_global_sslset(CURLSSLBACKEND_SCHANNEL, NULL, NULL);
#endif
    return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

void http_global_cleanup(void) {
    curl_global_cleanup();
}

static size_t write_cb(char *ptr, size_t size, size_t nmemb, void *userdata) {
    CurlWriteCtx *ctx = userdata;
    if (size != 0 && nmemb > SIZE_MAX / size) {
        ctx->overflow = true;
        return 0;
    }
    size_t total = size * nmemb;
    if (ctx->max_bytes == SIZE_MAX || ctx->len > ctx->max_bytes ||
        total > ctx->max_bytes - ctx->len) {
        ctx->overflow = true;
        return 0;
    }
    if (total == 0) return 0;
    size_t needed = ctx->len + total + 1;
    if (needed > ctx->cap) {
        size_t limit = ctx->max_bytes + 1;
        size_t new_cap = ctx->cap ? ctx->cap : (limit < 16384 ? limit : 16384);
        while (new_cap < needed) {
            new_cap = new_cap > limit / 2 ? limit : new_cap * 2;
        }
        char *nb = realloc(ctx->buf, new_cap);
        if (!nb) return 0;
        ctx->buf = nb;
        ctx->cap = new_cap;
    }
    memcpy(ctx->buf + ctx->len, ptr, total);
    ctx->len += total;
    ctx->buf[ctx->len] = '\0';
    return total;
}

static bool perform_curl(CURL *reuse_handle, const char *url,
                         const char *post_body,
                         const char *const *headers, size_t header_count,
                         size_t max_bytes, long timeout_ms, HttpResponse *out) {
    memset(out, 0, sizeof(*out));
#ifdef TT_DIAGNOSTICS
    const char *endpoint = http_diagnostic_endpoint(url);
    const char *method = post_body ? "POST" : "GET";
#endif
    if (!url || !url[0]) {
        snprintf(out->error, sizeof(out->error), "Empty URL");
        TT_DIAG("WARN", "http", "request.failed",
                "method=%s endpoint=%s reason=empty_url elapsed_ms=0 status=0 bytes=0 transport=0 size_limit=0",
                method, endpoint);
        return false;
    }

    CURL *curl = reuse_handle ? reuse_handle : curl_easy_init();
    if (!curl) {
        snprintf(out->error, sizeof(out->error), "Failed to init CURL");
        TT_DIAG("ERROR", "http", "request.failed",
                "method=%s endpoint=%s reason=curl_init elapsed_ms=0 status=0 bytes=0 transport=unavailable size_limit=0",
                method, endpoint);
        return false;
    }
    if (reuse_handle) {
        curl_easy_reset(curl);
    }

    CurlWriteCtx ctx = {0};
    ctx.max_bytes = max_bytes ? max_bytes : (16u * 1024u * 1024u);

    if (ctx.max_bytes == SIZE_MAX) {
        snprintf(out->error, sizeof(out->error), "Invalid response size limit");
        if (reuse_handle) curl_easy_reset(curl);
        else curl_easy_cleanup(curl);
        TT_DIAG("ERROR", "http", "request.failed",
                "method=%s endpoint=%s reason=invalid_size_limit elapsed_ms=0 status=0 bytes=0 transport=0 size_limit=1",
                method, endpoint);
        return false;
    }
    struct curl_slist *slist = NULL;
    for (size_t i = 0; i < header_count; i++) {
        if (headers[i]) {
            struct curl_slist *next = curl_slist_append(slist, headers[i]);
            if (!next) {
                curl_slist_free_all(slist);
                if (reuse_handle) curl_easy_reset(curl);
                else curl_easy_cleanup(curl);
                snprintf(out->error, sizeof(out->error), "Failed to allocate CURL headers");
                TT_DIAG("ERROR", "http", "request.failed",
                        "method=%s endpoint=%s reason=header_allocation elapsed_ms=0 status=0 bytes=0 transport=0 size_limit=0",
                        method, endpoint);
                return false;
            }
            slist = next;
        }
    }

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    CURLcode option_rc;
    if (timeout_ms > 0) {
        long connect_ms = timeout_ms < 10000L ? timeout_ms : 10000L;
        option_rc = curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, connect_ms);
        if (option_rc == CURLE_OK) option_rc = curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, timeout_ms);
    } else {
        option_rc = curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
        if (option_rc == CURLE_OK) option_rc = curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
    }
    if (option_rc != CURLE_OK) {
        snprintf(out->error, sizeof(out->error), "%s", curl_easy_strerror(option_rc));
        if (slist) curl_slist_free_all(slist);
        if (reuse_handle) curl_easy_reset(curl);
        else curl_easy_cleanup(curl);
        return false;
    }
    curl_easy_setopt(curl, CURLOPT_MAXCONNECTS, 2L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, HTTP_USER_AGENT);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
#ifdef _WIN32
    /* Use Windows System Certificate Store instead of MSYS2's compile-time ca-bundle path */
    long ssl_opts = 0;
#ifdef CURLSSLOPT_NATIVE_CA
    ssl_opts |= CURLSSLOPT_NATIVE_CA;
#endif
#ifdef CURLSSLOPT_REVOKE_BEST_EFFORT
    ssl_opts |= CURLSSLOPT_REVOKE_BEST_EFFORT;
#endif
    if (ssl_opts != 0) {
        curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, ssl_opts);
    }
    curl_easy_setopt(curl, CURLOPT_CAINFO, NULL);
    curl_easy_setopt(curl, CURLOPT_CAPATH, NULL);
#endif

    if (slist) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, slist);
    }
    if (post_body) {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_body);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)strlen(post_body));
    }

    CURLcode rc = curl_easy_perform(curl);
    out->transfer_code = rc;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &out->status_code);
#ifdef TT_DIAGNOSTICS
    double elapsed_seconds = 0.0;
    curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &elapsed_seconds);
#endif

    if (slist) curl_slist_free_all(slist);
    if (reuse_handle) {
        curl_easy_reset(curl);
    } else {
        curl_easy_cleanup(curl);
    }

    if (rc != CURLE_OK) {
        if (ctx.overflow) {
            snprintf(out->error, sizeof(out->error), "Response exceeded size limit");
        } else {
            snprintf(out->error, sizeof(out->error), "%s", curl_easy_strerror(rc));
        }
        TT_DIAG("WARN", "http", "request.failed",
                "method=%s endpoint=%s elapsed_ms=%.0f status=%ld bytes=%zu transport=%d size_limit=%d",
                method, endpoint, elapsed_seconds * 1000.0, out->status_code,
                ctx.len, (int)rc, ctx.overflow ? 1 : 0);
        free(ctx.buf);
        return false;
    }

    if (!ctx.buf) {
        ctx.buf = tt_strdup("");
        ctx.len = 0;
    }
    out->data = ctx.buf;
    out->len = ctx.len;
    TT_DIAG("INFO", "http", "request.complete",
            "method=%s endpoint=%s elapsed_ms=%.0f status=%ld bytes=%zu",
            method, endpoint, elapsed_seconds * 1000.0, out->status_code, out->len);
    return true;
}

bool http_get(CURL *reuse_handle, const char *url, size_t max_bytes, HttpResponse *out) {
    return perform_curl(reuse_handle, url, NULL, NULL, 0, max_bytes, 0, out);
}

bool http_post_json(CURL *reuse_handle, const char *url, const char *json_body,
                    const char *const *headers, size_t header_count,
                    size_t max_bytes, long timeout_ms, HttpResponse *out) {
    return perform_curl(reuse_handle, url, json_body ? json_body : "{}",
                        headers, header_count, max_bytes, timeout_ms, out);
}

void http_response_free(HttpResponse *res) {
    if (!res) return;
    free(res->data);
    memset(res, 0, sizeof(*res));
}

#ifndef _WIN32
static bool set_nonblock_cloexec(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) return false;
    int fdfl = fcntl(fd, F_GETFD, 0);
    if (fdfl < 0 || fcntl(fd, F_SETFD, fdfl | FD_CLOEXEC) < 0) return false;
    return true;
}
#endif

static void push_result_locked(HttpPool *pool, HttpResult res, ResultNode *node) {
    if (!node) {
        http_result_free(&res);
        return;
    }
    node->res = res;
    node->next = NULL;
    if (pool->res_tail) {
        pool->res_tail->next = node;
    } else {
        pool->res_head = node;
    }
    pool->res_tail = node;

#ifdef _WIN32
    if (pool->notify_event) {
        SetEvent(pool->notify_event);
    }
#else
    char byte = 1;
    ssize_t wr = write(pool->notify_fds[1], &byte, 1);
    (void)wr;
#endif
}

static void worker_main_impl(HttpPool *pool) {
    CURL *curl = curl_easy_init();

    for (;;) {
        pool_lock(pool);
        while (!pool->stop && pool->job_count == 0) {
            pool_cond_wait(pool);
        }
        if (pool->stop) {
            pool_unlock(pool);
            break;
        }

        /* Priority: interactive > optional title enrichment > thumbnail */
        size_t pick = 0;
        size_t title_pick = 0;
        bool has_title = false;
        bool has_interactive = false;
        for (size_t i = 0; i < pool->job_count; i++) {
            HttpJobType t = pool->jobs[i].type;
            if (t != JOB_ORIGINAL_TITLE && t != JOB_AUTOPLAY_TITLE && t != JOB_THUMBNAIL) {
                pick = i;
                has_interactive = true;
                break;
            }
            if (!has_title && (t == JOB_ORIGINAL_TITLE || t == JOB_AUTOPLAY_TITLE)) {
                title_pick = i;
                has_title = true;
            }
        }
        if (!has_interactive && has_title) {
            pick = title_pick;
        }

        QueuedJob job = pool->jobs[pick];
        if (pick + 1 < pool->job_count) {
            memmove(&pool->jobs[pick], &pool->jobs[pick + 1],
                    (pool->job_count - pick - 1) * sizeof(QueuedJob));
        }
        pool->job_count--;
        uint64_t active_gen = pool->active_gen;
        uint64_t active_detail_gen = pool->active_detail_gen;
        pool_unlock(pool);

        /* Skip already-superseded jobs */
        bool stale = false;
        if (job.type == JOB_DETAIL) {
            stale = (job.request_gen < active_detail_gen);
        } else if (job.type != JOB_THUMBNAIL && job.type != JOB_AUTOPLAY &&
                   job.type != JOB_AUTOPLAY_TITLE && job.type != JOB_SPONSORBLOCK &&
                   job.type != JOB_HOST_VIDEO) {
            stale = (job.request_gen < active_gen);
        }
        if (stale) {
            TT_DIAG_JOB("INFO", "request.discarded", job.type, job.request_gen, "stale_before_run");
            if (job.free_arg) job.free_arg(job.arg);
            free(job.terminal);
            continue;
        }

        TT_DIAG_CONTEXT(job.type, job.request_gen);
        void *out_data = NULL;
        if (job.work_fn) {
            out_data = job.work_fn(curl, job.arg, job.request_gen, pool);
        }
        TT_DIAG_CONTEXT_CLEAR();
        if (job.free_arg) job.free_arg(job.arg);

        pool_lock(pool);
        if (!pool->stop) {
            HttpResult res = {0};
            res.kind = RES_JOB_DONE;
            res.job_type = job.type;
            res.request_gen = job.request_gen;
            res.data = out_data;
            res.free_data = job.free_res;
            push_result_locked(pool, res, job.terminal);
        } else if (out_data && job.free_res) {
            job.free_res(out_data);
        }
        if (pool->stop) free(job.terminal);
        pool_unlock(pool);
    }

    if (curl) curl_easy_cleanup(curl);
}

#ifdef _WIN32
static unsigned __stdcall win32_worker_tramp(void *arg) {
    worker_main_impl((HttpPool *)arg);
    return 0;
}
#else
static void *posix_worker_tramp(void *arg) {
    worker_main_impl((HttpPool *)arg);
    return NULL;
}
#endif

HttpPool *http_pool_create(int num_threads) {
    if (num_threads <= 0) num_threads = 4;
    HttpPool *pool = calloc(1, sizeof(HttpPool));
    if (!pool) return NULL;

#ifdef _WIN32
    pool->notify_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!pool->notify_event) {
        free(pool);
        return NULL;
    }
    InitializeCriticalSection(&pool->mu);
    InitializeConditionVariable(&pool->cond);

    pool->threads = calloc((size_t)num_threads, sizeof(HANDLE));
    if (!pool->threads) {
        CloseHandle(pool->notify_event);
        DeleteCriticalSection(&pool->mu);
        free(pool);
        return NULL;
    }

    pool->num_threads = 0;
    for (int i = 0; i < num_threads; i++) {
        uintptr_t h = _beginthreadex(NULL, 0, win32_worker_tramp, pool, 0, NULL);
        if (h != 0) {
            pool->threads[pool->num_threads++] = (HANDLE)h;
        }
    }
#else
    if (pipe(pool->notify_fds) != 0) {
        free(pool);
        return NULL;
    }
    if (!set_nonblock_cloexec(pool->notify_fds[0]) ||
        !set_nonblock_cloexec(pool->notify_fds[1])) goto fail_fds;
    if (pthread_mutex_init(&pool->mu, NULL) != 0) goto fail_fds;
    if (pthread_cond_init(&pool->cond, NULL) != 0) goto fail_mutex;

    pool->threads = calloc((size_t)num_threads, sizeof(pthread_t));
    if (!pool->threads) {
        close(pool->notify_fds[0]);
        close(pool->notify_fds[1]);
        pthread_mutex_destroy(&pool->mu);
        pthread_cond_destroy(&pool->cond);
        free(pool);
        return NULL;
    }

    pool->num_threads = 0;
    for (int i = 0; i < num_threads; i++) {
        if (pthread_create(&pool->threads[pool->num_threads], NULL, posix_worker_tramp, pool) == 0) {
            pool->num_threads++;
        }
    }
#endif
    if (pool->num_threads == 0) {
        http_pool_destroy(pool);
        return NULL;
    }
    return pool;
#ifndef _WIN32
fail_mutex:
    pthread_mutex_destroy(&pool->mu);
fail_fds:
    close(pool->notify_fds[0]);
    close(pool->notify_fds[1]);
    free(pool);
    return NULL;
#endif
}

void http_pool_destroy(HttpPool *pool) {
    if (!pool) return;

    pool_lock(pool);
    pool->stop = true;
    pool_cond_broadcast(pool);
    pool_unlock(pool);

    for (int i = 0; i < pool->num_threads; i++) {
#ifdef _WIN32
        WaitForSingleObject(pool->threads[i], INFINITE);
        CloseHandle(pool->threads[i]);
#else
        pthread_join(pool->threads[i], NULL);
#endif
    }

    for (size_t i = 0; i < pool->job_count; i++) {
        if (pool->jobs[i].free_arg) pool->jobs[i].free_arg(pool->jobs[i].arg);
        free(pool->jobs[i].terminal);
    }
    ResultNode *n = pool->res_head;
    while (n) {
        ResultNode *next = n->next;
        http_result_free(&n->res);
        free(n);
        n = next;
    }

#ifdef _WIN32
    if (pool->notify_event) CloseHandle(pool->notify_event);
    DeleteCriticalSection(&pool->mu);
#else
    close(pool->notify_fds[0]);
    close(pool->notify_fds[1]);
    pthread_mutex_destroy(&pool->mu);
    pthread_cond_destroy(&pool->cond);
#endif
    free(pool->threads);
    free(pool);
}

int http_pool_notify_fd(const HttpPool *pool) {
#ifdef _WIN32
    (void)pool;
    return -1;
#else
    return pool ? pool->notify_fds[0] : -1;
#endif
}

void *http_pool_notify_handle(const HttpPool *pool) {
#ifdef _WIN32
    return pool ? (void *)pool->notify_event : NULL;
#else
    (void)pool;
    return NULL;
#endif
}

void http_pool_drain_notify(HttpPool *pool) {
    if (!pool) return;
#ifdef _WIN32
    if (pool->notify_event) {
        ResetEvent(pool->notify_event);
    }
#else
    char buf[128];
    while (read(pool->notify_fds[0], buf, sizeof(buf)) > 0) {
    }
#endif
}

static void remove_queued_job_locked(HttpPool *pool, size_t idx) {
    if (pool->jobs[idx].free_arg) pool->jobs[idx].free_arg(pool->jobs[idx].arg);
    free(pool->jobs[idx].terminal);
    if (idx + 1 < pool->job_count) {
        memmove(&pool->jobs[idx], &pool->jobs[idx + 1],
                (pool->job_count - idx - 1) * sizeof(QueuedJob));
    }
    pool->job_count--;
}

static bool evict_one_job_locked(HttpPool *pool) {
    for (size_t i = 0; i < pool->job_count; i++) {
        if (pool->jobs[i].type == JOB_THUMBNAIL) {
            remove_queued_job_locked(pool, i);
            return true;
        }
    }
    for (size_t i = 0; i < pool->job_count; i++) {
        if (pool->jobs[i].type == JOB_AUTOPLAY_TITLE) {
            remove_queued_job_locked(pool, i);
            return true;
        }
    }
    for (size_t i = 0; i < pool->job_count; i++) {
        if (pool->jobs[i].type == JOB_DETAIL &&
            pool->jobs[i].request_gen < pool->active_detail_gen) {
            remove_queued_job_locked(pool, i);
            return true;
        }
    }
    for (size_t i = 0; i < pool->job_count; i++) {
        if (pool->jobs[i].type == JOB_ORIGINAL_TITLE &&
            pool->jobs[i].request_gen < pool->active_gen) {
            remove_queued_job_locked(pool, i);
            return true;
        }
    }
    return false;
}

bool http_pool_submit(HttpPool *pool, HttpJobType type, uint64_t request_gen,
                      void *arg, HttpWorkFn work_fn,
                      HttpFreeFn free_arg, HttpFreeFn free_res) {
    if (!pool || !work_fn) {
        TT_DIAG_JOB("WARN", "request.rejected", type, request_gen, "invalid_pool_or_worker");
        if (free_arg && arg) free_arg(arg);
        return false;
    }

    ResultNode *terminal = malloc(sizeof(*terminal));
    if (!terminal) {
        TT_DIAG_JOB("WARN", "request.rejected", type, request_gen, "allocation");
        if (free_arg && arg) free_arg(arg);
        return false;
    }
    pool_lock(pool);
    if (pool->stop) {
        pool_unlock(pool);
        free(terminal);
        if (free_arg && arg) free_arg(arg);
        TT_DIAG_JOB("WARN", "request.rejected", type, request_gen, "pool_stopping");
        return false;
    }

    if (pool->job_count >= HTTP_JOB_QUEUE_CAP && !evict_one_job_locked(pool)) {
        pool_unlock(pool);
        free(terminal);
        if (free_arg && arg) free_arg(arg);
        TT_DIAG_JOB("WARN", "request.rejected", type, request_gen, "queue_full");
        return false;
    }

    pool->jobs[pool->job_count++] = (QueuedJob){
        .type = type,
        .request_gen = request_gen,
        .arg = arg,
        .work_fn = work_fn,
        .free_arg = free_arg,
        .free_res = free_res,
        .terminal = terminal,
    };
    pool_cond_signal(pool);
    pool_unlock(pool);
    TT_DIAG_JOB("INFO", "request.submitted", type, request_gen, NULL);
    return true;
}

void http_pool_set_active_gen(HttpPool *pool, uint64_t gen) {
    if (!pool) return;
    pool_lock(pool);
    pool->active_gen = gen;
    pool_unlock(pool);
}

void http_pool_drop_thumbnails(HttpPool *pool) {
    if (!pool) return;
    pool_lock(pool);
    size_t w = 0;
    for (size_t i = 0; i < pool->job_count; i++) {
        if (pool->jobs[i].type == JOB_THUMBNAIL) {
            if (pool->jobs[i].free_arg) pool->jobs[i].free_arg(pool->jobs[i].arg);
        } else {
            if (w != i) pool->jobs[w] = pool->jobs[i];
            w++;
        }
    }
    pool->job_count = w;
    ResultNode **link = &pool->res_head;
    pool->res_tail = NULL;
    while (*link) {
        ResultNode *node = *link;
        if (node->res.job_type == JOB_THUMBNAIL) {
            *link = node->next;
            http_result_free(&node->res);
            free(node);
        } else {
            pool->res_tail = node;
            link = &node->next;
        }
    }
    pool_unlock(pool);
}

void http_pool_set_active_detail_gen(HttpPool *pool, uint64_t gen) {
    if (!pool) return;
    pool_lock(pool);
    pool->active_detail_gen = gen;
    pool_unlock(pool);
}

bool http_pool_should_cancel(HttpPool *pool, uint64_t request_gen) {
    if (!pool) return false;
    pool_lock(pool);
    bool cancel = pool->stop || (request_gen < pool->active_gen);
    pool_unlock(pool);
    return cancel;
}

bool http_pool_should_cancel_detail(HttpPool *pool, uint64_t detail_gen) {
    if (!pool) return false;
    pool_lock(pool);
    bool cancel = pool->stop || (detail_gen < pool->active_detail_gen);
    pool_unlock(pool);
    return cancel;
}

bool http_pool_should_stop(HttpPool *pool) {
    if (!pool) return false;
    pool_lock(pool);
    bool stop = pool->stop;
    pool_unlock(pool);
    return stop;
}

void http_pool_post_progress(HttpPool *pool, HttpJobType type, uint64_t gen, const char *msg) {
    if (!pool || !msg) return;
    pool_lock(pool);
    if (!pool->stop) {
        HttpResult res = {0};
        res.kind = RES_PROGRESS;
        res.job_type = type;
        res.request_gen = gen;
        res.progress_text = tt_strdup(msg);
        push_result_locked(pool, res, malloc(sizeof(ResultNode)));
    }
    pool_unlock(pool);
}

bool http_pool_pop_result(HttpPool *pool, HttpResult *out) {
    if (!pool || !out) return false;
    pool_lock(pool);
    ResultNode *node = pool->res_head;
    if (!node) {
        pool_unlock(pool);
        return false;
    }
    pool->res_head = node->next;
    if (!pool->res_head) pool->res_tail = NULL;
    pool_unlock(pool);

    *out = node->res;
    free(node);
    return true;
}

void http_result_free(HttpResult *res) {
    if (!res) return;
    if (res->data && res->free_data) {
        res->free_data(res->data);
    }
    free(res->progress_text);
    memset(res, 0, sizeof(*res));
}
