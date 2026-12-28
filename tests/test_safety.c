/* Substitutions are confined to this translation unit, never dependencies. */
#include <assert.h>
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <jpeglib.h>
#include "ui.h"
#include <string.h>
#include "http.h"
#include "model.h"

static int create_calls, fail_create, started, joined;
static pthread_t handles[8];
static int test_create(pthread_t *t, const pthread_attr_t *a,
                       void *(*fn)(void *), void *arg) {
    int n = create_calls++;
    if (fail_create == -2 || n == fail_create) return 11;
    int rc = pthread_create(t, a, fn, arg);
    if (!rc) handles[started++] = *t;
    return rc;
}
static int test_join(pthread_t t, void **result) {
    assert(joined < started && pthread_equal(t, handles[joined]));
    joined++;
    return pthread_join(t, result);
}
static int fail_mutex, fail_cond, fail_fd, fd_calls;
static int mutex_calls, cond_calls, mutex_destroys, cond_destroys;
static int test_mutex(pthread_mutex_t *m, const pthread_mutexattr_t *a) {
    mutex_calls++;
    return fail_mutex ? 12 : pthread_mutex_init(m, a);
}
static int test_cond(pthread_cond_t *c, const pthread_condattr_t *a) {
    cond_calls++;
    return fail_cond ? 12 : pthread_cond_init(c, a);
}
static int test_mutex_destroy(pthread_mutex_t *m) {
    mutex_destroys++;
    return pthread_mutex_destroy(m);
}
static int test_cond_destroy(pthread_cond_t *c) {
    cond_destroys++;
    return pthread_cond_destroy(c);
}
static int test_fcntl(int fd, int cmd, ...) {
    va_list ap;
    va_start(ap, cmd);
    int arg = va_arg(ap, int);
    va_end(ap);
    if (fd_calls++ == fail_fd) return -1;
    return fcntl(fd, cmd, arg);
}
static int header_calls;
static struct curl_slist *test_append(struct curl_slist *list, const char *s) {
    if (++header_calls == 2) return NULL;
    return curl_slist_append(list, s);
}
static int observed_fds[2] = {-1, -1};
static int test_pipe(int fds[2]) {
    int rc = pipe(fds);
    if (!rc) { observed_fds[0] = fds[0]; observed_fds[1] = fds[1]; }
    return rc;
}
static void assert_fds_closed(void) {
    for (int i = 0; i < 2; i++) {
        errno = 0;
        assert(fcntl(observed_fds[i], F_GETFD) == -1 && errno == EBADF);
    }
}
#define pipe test_pipe
static int perform_calls, freed_headers, pool_alloc_calls, fail_pool_alloc = -1;
static int curl_cleanups, curl_resets;
static long connect_timeout, total_timeout;
static bool reject_timeout;
static CURLcode test_setopt(CURL *curl, CURLoption option, ...) {
    (void)curl;
    va_list args;
    va_start(args, option);
    if (option == CURLOPT_CONNECTTIMEOUT || option == CURLOPT_CONNECTTIMEOUT_MS)
        connect_timeout = va_arg(args, long) * (option == CURLOPT_CONNECTTIMEOUT ? 1000 : 1);
    if (option == CURLOPT_TIMEOUT || option == CURLOPT_TIMEOUT_MS)
        total_timeout = va_arg(args, long) * (option == CURLOPT_TIMEOUT ? 1000 : 1);
    va_end(args);
    return reject_timeout && option == CURLOPT_TIMEOUT_MS ? CURLE_UNKNOWN_OPTION : CURLE_OK;
}
static void test_cleanup(CURL *curl) { curl_cleanups++; curl_easy_cleanup(curl); }
static void test_reset(CURL *curl) { curl_resets++; curl_easy_reset(curl); }
static size_t requested_capacity;
static int fail_realloc;
static void *test_realloc(void *ptr, size_t size) {
    requested_capacity = size;
    return fail_realloc ? NULL : realloc(ptr, size);
}
static CURLcode test_perform(CURL *curl) {
    (void)curl; perform_calls++; return CURLE_FAILED_INIT;
}
static void test_headers_free(struct curl_slist *list) {
    if (list) freed_headers++;
    curl_slist_free_all(list);
}
static void *test_pool_calloc(size_t n, size_t size) {
    if (pool_alloc_calls++ == fail_pool_alloc) return NULL;
    return calloc(n, size);
}
#define realloc test_realloc
#define curl_easy_cleanup test_cleanup
#define curl_easy_reset test_reset
#define pthread_mutex_destroy test_mutex_destroy
#define pthread_cond_destroy test_cond_destroy
#define calloc test_pool_calloc
#undef curl_easy_setopt
#define curl_easy_setopt test_setopt
#define curl_easy_perform test_perform
#define curl_slist_free_all test_headers_free
#define pthread_create test_create
#define pthread_join test_join
#define pthread_mutex_init test_mutex
#define pthread_cond_init test_cond
#define fcntl test_fcntl
#define curl_slist_append test_append
#include "../src/http.c"
#undef pipe
#undef realloc
#undef curl_easy_cleanup
#undef curl_easy_reset
#undef pthread_mutex_destroy
#undef pthread_cond_destroy
#undef calloc
#undef curl_easy_perform
#undef curl_easy_setopt
#undef curl_slist_free_all
#undef pthread_create
#undef pthread_join
#undef pthread_mutex_init
#undef pthread_cond_init
#undef fcntl
#undef curl_slist_append

static int dup_calls, fail_dup;
char *safety_strdup(const char *s);
char *safety_strdup(const char *s) {
    if (dup_calls++ == fail_dup) return NULL;
    return s ? strdup(s) : NULL;
}

static int alloc_calls, fail_alloc;
void *safety_calloc(size_t n, size_t size);
void *safety_calloc(size_t n, size_t size) {
    if (alloc_calls++ == fail_alloc) return NULL;
    return calloc(n, size);
}
void wayland_ime_set_enabled(WaylandApp *wl, bool enabled) {
    (void)wl; (void)enabled; assert(0);
}
void wayland_set_opaque(WaylandApp *wl, bool opaque) {
    (void)wl; (void)opaque; assert(0);
}
void wayland_request_redraw(WaylandApp *wl) { (void)wl; assert(0); }
void wayland_ime_set_surrounding(WaylandApp *wl, const char *s,
        int32_t cursor, int32_t anchor, bool external) {
    (void)wl; (void)s; (void)cursor; (void)anchor; (void)external; assert(0);
}
static int jpeg_fail, jpeg_hits;
static JDIMENSION test_scanlines(j_decompress_ptr c, JSAMPARRAY rows, JDIMENSION n) {
    if (jpeg_fail == 1) { jpeg_hits++; c->err->error_exit((j_common_ptr)c); }
    return jpeg_read_scanlines(c, rows, n);
}
static boolean test_finish(j_decompress_ptr c) {
    if (jpeg_fail == 2) { jpeg_hits++; c->err->error_exit((j_common_ptr)c); }
    return jpeg_finish_decompress(c);
}
#define jpeg_read_scanlines test_scanlines
#define jpeg_finish_decompress test_finish
#include "../src/image.c"
#undef jpeg_read_scanlines
#undef jpeg_finish_decompress

static void test_jpeg_failures(void) {
    struct jpeg_compress_struct c;
    struct jpeg_error_mgr err;
    c.err = jpeg_std_error(&err);
    jpeg_create_compress(&c);
    unsigned char *data = NULL;
    unsigned long len = 0;
    jpeg_mem_dest(&c, &data, &len);
    c.image_width = 2; c.image_height = 2;
    c.input_components = 3; c.in_color_space = JCS_RGB;
    jpeg_set_defaults(&c);
    jpeg_start_compress(&c, TRUE);
    unsigned char rgb[] = {255, 0, 0, 255, 0, 0};
    JSAMPROW row = rgb;
    while (c.next_scanline < c.image_height) jpeg_write_scanlines(&c, &row, 1);
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
    ImageBuffer image;
    for (int i = 0; i <= 2; i++) {
        jpeg_fail = i; jpeg_hits = 0;
        assert(image_decode_bytes(data, len, &image) == (i == 0));
        if (i) assert(jpeg_hits == 1);
        else {
            assert(image.width == 2 && image.height == 2);
            uint32_t pixel;
            memcpy(&pixel, image.pixels, sizeof(pixel));
            assert((pixel >> 24) == 255 && ((pixel >> 16) & 255) >= 250);
            assert(((pixel >> 8) & 255) <= 5 && (pixel & 255) <= 5);
            image_buffer_free(&image);
        }
    }
    free(data);
}

static int result_frees;
static void count_result_free(void *ptr) {
    result_frees++;
    free(ptr);
}

static void test_completed_payload_cleanup(void) {
    HttpPool *pool = http_pool_create(1);
    assert(pool);
    pool_lock(pool);
    for (int i = 0; i < 3; i++) {
        HttpResult res = {.kind = RES_JOB_DONE,
            .job_type = i == 1 ? JOB_SEARCH : JOB_THUMBNAIL,
            .data = malloc(1), .free_data = count_result_free};
        assert(res.data);
        push_result_locked(pool, res, malloc(sizeof(ResultNode)));
    }
    pool_unlock(pool);
    http_pool_drop_thumbnails(pool);
    assert(result_frees == 2);
    HttpResult res;
    assert(http_pool_pop_result(pool, &res) && res.job_type == JOB_SEARCH);
    http_result_free(&res);
    assert(result_frees == 3 && !http_pool_pop_result(pool, &res));
    http_pool_destroy(pool);
}

int main(void) {
    test_jpeg_failures();
    alloc_calls = 0; fail_alloc = 1;
    assert(!ui_create(NULL, NULL, NULL, NULL, NULL, NULL, NULL));
    assert(alloc_calls == 2);
    assert(http_global_init());
    fail_fd = -1;
    const int failures[] = {0, 1, -2, -1};
    for (size_t i = 0; i < sizeof(failures)/sizeof(failures[0]); i++) {
        create_calls = started = joined = 0;
        fail_create = failures[i];
        HttpPool *p = http_pool_create(3);
        assert((p != NULL) == (fail_create != -2));
        http_pool_destroy(p);
        int expected = fail_create == -2 ? 0 : (fail_create == -1 ? 3 : 2);
        assert(started == expected && joined == expected && create_calls == 3);
        assert_fds_closed();
    }
    for (int i = 0; i < 2; i++) {
        pool_alloc_calls = 0; fail_pool_alloc = i;
        assert(!http_pool_create(1));
        assert(pool_alloc_calls == i + 1);
    }
    fail_pool_alloc = -1;
    test_completed_payload_cleanup();
    mutex_calls = cond_calls = mutex_destroys = cond_destroys = 0;
    create_calls = 0;
    fail_mutex = 1;
    assert(!http_pool_create(1));
    assert_fds_closed();
    assert(mutex_calls == 1 && cond_calls == 0 && mutex_destroys == 0 && cond_destroys == 0);
    assert(create_calls == 0);
    mutex_calls = cond_calls = mutex_destroys = cond_destroys = 0;
    fail_mutex = 0; fail_cond = 1;
    assert(!http_pool_create(1));
    assert_fds_closed();
    assert(mutex_calls == 1 && cond_calls == 1 && mutex_destroys == 1 && cond_destroys == 0);
    assert(create_calls == 0);
    fail_cond = 0;
    for (int i = 0; i < 8; i++) {
        fail_fd = i; fd_calls = 0;
        mutex_calls = cond_calls = 0;
        assert(!http_pool_create(1));
        assert(fd_calls == i + 1);
        assert(mutex_calls == 0 && cond_calls == 0 && create_calls == 0);
        assert_fds_closed();
    }
    fail_fd = -1;
    CurlWriteCtx ctx = {.max_bytes = 3};
    assert(write_cb("abc", 1, 3, &ctx) == 3);
    assert(ctx.len == 3 && !strcmp(ctx.buf, "abc"));
    assert(!write_cb("d", 1, 1, &ctx) && ctx.overflow);
    free(ctx.buf);
    ctx = (CurlWriteCtx){.max_bytes = SIZE_MAX};
    assert(!write_cb("", 1, 1, &ctx) && ctx.overflow);
    ctx = (CurlWriteCtx){.max_bytes = 3, .len = 4};
    assert(!write_cb("", 1, 1, &ctx) && ctx.overflow);
    ctx = (CurlWriteCtx){.max_bytes = 3};
    assert(!write_cb("", SIZE_MAX, 2, &ctx) && ctx.overflow);
    /* Reach saturated growth without allocating or copying huge buffers. */
    fail_realloc = 1;
    ctx = (CurlWriteCtx){.max_bytes = SIZE_MAX - 1,
        .len = SIZE_MAX - 3, .cap = SIZE_MAX / 2 + 1};
    assert(!write_cb("x", 1, 1, &ctx));
    assert(requested_capacity == SIZE_MAX && !ctx.overflow && !ctx.buf);
    fail_realloc = 0;
    ctx = (CurlWriteCtx){.max_bytes = SIZE_MAX - 1, .len = SIZE_MAX - 2};
    assert(!write_cb("xx", 1, 2, &ctx) && ctx.overflow);
    const char *headers[] = {"A: a", "B: b"};
    CURL *curl = curl_easy_init();
    HttpResponse response;
    curl_cleanups = curl_resets = 0;
    assert(!http_post_json(curl, "http://invalid.invalid", "{}", headers, 2, 10, 0, &response));
    assert(header_calls == 2 && freed_headers == 1 && perform_calls == 0);
    assert(strstr(response.error, "allocate"));
    assert(curl_cleanups == 0 && curl_resets == 2);
    header_calls = curl_cleanups = curl_resets = 0;
    assert(!http_post_json(NULL, "http://invalid.invalid", "{}", headers, 2, 10, 0, &response));
    assert(header_calls == 2 && freed_headers == 2 && perform_calls == 0);
    assert(curl_cleanups == 1 && curl_resets == 0);
    assert(!http_get(curl, "http://invalid.invalid", SIZE_MAX, &response));
    assert(perform_calls == 0 && strstr(response.error, "size limit"));
    assert(!http_get(curl, "http://invalid.invalid", 10, &response));
    assert(connect_timeout == 10000 && total_timeout == 25000 && response.transfer_code == CURLE_FAILED_INIT);
    assert(!http_post_json(NULL, "http://invalid.invalid", "{}", NULL, 0, 10, 12000, &response));
    assert(connect_timeout == 10000 && total_timeout == 12000 && perform_calls == 2);
    reject_timeout = true;
    curl_cleanups = curl_resets = 0;
    for (int borrowed = 0; borrowed < 2; ++borrowed) {
        assert(!http_post_json(borrowed ? curl : NULL, "http://invalid.invalid", "{}", headers, 1, 10, 1500, &response));
        assert(connect_timeout == 1500 && total_timeout == 1500 && response.transfer_code == CURLE_OK);
    }
    assert(curl_cleanups == 1 && curl_resets == 2 && freed_headers == 4 && perform_calls == 2);
    reject_timeout = false;
    curl_easy_reset(curl);
    curl_easy_cleanup(curl);
    MediaItem source = {.title="title", .original_title="original", .original_description="desc",
        .author="author", .author_id="id", .author_thumbnail_url="author-thumb", .duration_text="duration", .view_count_text="views",
        .published_text="published", .description="description", .thumbnail_url="url"};
    MediaItem original = source;
    MediaItem empty = {0}, copy;
    for (int i = 0; i < 11; i++) {
        dup_calls = 0; fail_dup = i;
        assert(!media_item_copy(&copy, &source));
        assert(dup_calls == i + 1 && !memcmp(&copy, &empty, sizeof(copy)));
        assert(!memcmp(&source, &original, sizeof(source)));
        assert(!strcmp(source.title, "title") && !strcmp(source.thumbnail_url, "url"));
        media_item_free_fields(&copy);
    }
    dup_calls = 0; fail_dup = 0;
    assert(!media_item_apply_detail_merge(NULL, &copy, false, &source));
    assert(!memcmp(&copy, &empty, sizeof(copy)));
    fail_dup = -1;
    assert(media_item_copy(&copy, &source));
    assert(copy.author_thumbnail_url != source.author_thumbnail_url && !strcmp(copy.author_thumbnail_url,"author-thumb"));
    media_item_free_fields(&copy);
    assert(!media_item_copy(&source, &source));
    assert(!memcmp(&source, &original, sizeof(source)));
    assert(media_item_copy(&copy, &empty));
    assert(!memcmp(&copy, &empty, sizeof(copy)));
    FavoriteList favs = {0};
    FavoriteItem favorite = {.id="UCtest", .title="title",
        .thumbnail_url="thumb", .extra_info="extra"};
    for (int i = 0; i < 3; i++) {
        dup_calls = 0; fail_dup = i;
        assert(!favlist_add(&favs, &favorite));
        assert(!favs.count && !favs.items && !favs.cap);
    }
    fail_dup = -1;
    assert(favlist_add(&favs, &favorite));
    FavoriteItem saved = favs.items[0];
    FavoriteItem replacement = {.id="UCtest", .title="new",
        .thumbnail_url="new thumb", .extra_info="new extra"};
    for (int i = 0; i < 3; i++) {
        dup_calls = 0; fail_dup = i;
        assert(!favlist_add(&favs, &replacement));
        assert(favs.count == 1 && !memcmp(&saved, &favs.items[0], sizeof(saved)));
        assert(!strcmp(favs.items[0].title, "title"));
    }
    char favorite_path[] = "/tmp/tuitube-fav-safety-XXXXXX";
    int favorite_fd = mkstemp(favorite_path);
    assert(favorite_fd >= 0);
    const char favorite_json[] = "[{\"id\":\"UCnew\",\"title\":\"new\","
        "\"thumbnail_url\":\"thumb\",\"extra_info\":\"extra\"}]";
    assert(write(favorite_fd, favorite_json, sizeof(favorite_json)-1) == sizeof(favorite_json)-1);
    assert(close(favorite_fd) == 0);
    for (int i = 0; i < 3; i++) {
        dup_calls = 0; fail_dup = i;
        assert(!favlist_load(&favs, favorite_path));
        assert(favs.count == 1 && !memcmp(&saved, &favs.items[0], sizeof(saved)));
    }
    assert(unlink(favorite_path) == 0);
    fail_dup = -1;
    assert(favlist_add(&favs, &favs.items[0]));
    assert(!strcmp(favs.items[0].title, "title"));
    favlist_free(&favs);
    NavEntry snapshot = {.list = {.items = &source, .count = 1,
        .heading = "list", .continuation_token = "token", .source_id = "source"},
        .query = "query", .browse_id = "browse", .browse_params = "params",
        .next_video_id = "next", .heading = "heading"};
    NavStack stack;
    nav_stack_init(&stack);
    fail_dup = -1;
    assert(nav_stack_push(&stack, &snapshot));
    size_t retained = stack.bytes;
    for (int i = 0; i < 18; i++) {
        dup_calls = 0; fail_dup = i;
        assert(!nav_stack_push(&stack, &snapshot));
        assert(stack.count == 1 && stack.bytes == retained);
        assert(!strcmp(stack.entries[0].query, "query"));
        assert(!memcmp(&source, &original, sizeof(source)));
    }
    fail_dup = -1;
    nav_stack_free(&stack);
    assert(!stack.count && !stack.bytes);
    http_global_cleanup();
    return 0;
}
