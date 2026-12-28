
#include "regression_support.h"
#include <stdbool.h>
static bool deny_result_alloc;
static int result_allocations;
static void *result_malloc(size_t size) {
    result_allocations++;
    return deny_result_alloc ? NULL : malloc(size);
}
#define malloc result_malloc
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/http.c"
#pragma GCC diagnostic pop
#undef malloc
#include <assert.h>
static int ran, freed;
static void cleanup(void *p) {freed++;free(p);}
static void *run(CURL *c, void *a, uint64_t g, HttpPool *p) {
    (void)c;(void)a;(void)g;(void)p;ran++;return malloc(1);
}
static void *stop(CURL *c, void *a, uint64_t g, HttpPool *p) {
    (void)c;(void)a;(void)g;p->stop=true;return malloc(1);
}
static void *null_run(CURL *c, void *a, uint64_t g, HttpPool *p) {
    (void)c;(void)a;(void)g;(void)p;deny_result_alloc=true;return NULL;
}
static void test_autoplay_titles(void) {
    HttpPool *p=calloc(1,sizeof(*p));assert(p);
    p->notify_fds[0]=p->notify_fds[1]=-1;
    assert(!pthread_mutex_init(&p->mu,NULL) && !pthread_cond_init(&p->cond,NULL));
    assert(!http_pool_should_stop(NULL) && !http_pool_should_stop(p));
    assert(http_pool_submit(p,JOB_THUMBNAIL,1,NULL,stop,NULL,cleanup));
    assert(http_pool_submit(p,JOB_AUTOPLAY_TITLE,1,malloc(1),run,cleanup,cleanup));
    assert(http_pool_submit(p,JOB_AUTOPLAY,1,NULL,run,NULL,cleanup));
    http_pool_set_active_gen(p,99);http_pool_set_active_detail_gen(p,99);
    worker_main_impl(p);
    assert(http_pool_should_stop(p));
    HttpResult r;
    assert(http_pool_pop_result(p,&r) && r.job_type==JOB_AUTOPLAY);http_result_free(&r);
    assert(http_pool_pop_result(p,&r) && r.job_type==JOB_AUTOPLAY_TITLE);http_result_free(&r);
    p->stop=false;
    int before=freed;
    for(size_t i=0;i<HTTP_JOB_QUEUE_CAP;++i)
        assert(http_pool_submit(p,JOB_AUTOPLAY_TITLE,1,malloc(1),run,cleanup,cleanup));
    assert(http_pool_submit(p,JOB_AUTOPLAY,2,NULL,run,NULL,cleanup));
    assert(freed==before+1 && p->job_count==HTTP_JOB_QUEUE_CAP);
    http_pool_destroy(p);
    assert(freed==before+HTTP_JOB_QUEUE_CAP);
}
int main(void) {
    assert(http_global_init());
    HttpPool pool={.notify_fds={-1,-1}};
    assert(!pthread_mutex_init(&pool.mu,NULL));assert(!pthread_cond_init(&pool.cond,NULL));
    assert(http_pool_submit(&pool,JOB_NEXT,1,malloc(1),run,cleanup,cleanup));
    assert(http_pool_submit(&pool,JOB_HOST_VIDEO,1,malloc(1),run,cleanup,cleanup));
    assert(http_pool_submit(&pool,JOB_HOST_VIDEO,1,malloc(1),stop,cleanup,cleanup));
    http_pool_set_active_gen(&pool,99);worker_main_impl(&pool);
    assert(ran==1 && freed==4);
    HttpResult r;while(http_pool_pop_result(&pool,&r))http_result_free(&r);
    assert(freed==5);
    pthread_cond_destroy(&pool.cond);pthread_mutex_destroy(&pool.mu);
    HttpPool *real=http_pool_create(1);assert(real);http_pool_destroy(real);
    HttpPool pressure={.notify_fds={-1,-1}};
    assert(!pthread_mutex_init(&pressure.mu,NULL));assert(!pthread_cond_init(&pressure.cond,NULL));
    assert(http_pool_submit(&pressure,JOB_NEXT,1,NULL,null_run,NULL,cleanup));
    assert(http_pool_submit(&pressure,JOB_HOST_VIDEO,1,NULL,stop,NULL,cleanup));
    int reserved=result_allocations;
    worker_main_impl(&pressure);
    assert(result_allocations==reserved);
    assert(http_pool_pop_result(&pressure,&r) && r.kind==RES_JOB_DONE && !r.data);
    http_result_free(&r);
    deny_result_alloc=false;
    pthread_cond_destroy(&pressure.cond);pthread_mutex_destroy(&pressure.mu);
    test_autoplay_titles();
    http_global_cleanup();return 0;
}
