
#include "regression_support.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/http.c"
#pragma GCC diagnostic pop
#include <assert.h>
static int ran, freed;
static void cleanup(void *p) {freed++;free(p);}
static void *run(CURL *c, void *a, uint64_t g, HttpPool *p) {
    (void)c;(void)a;(void)g;(void)p;ran++;return malloc(1);
}
static void *stop(CURL *c, void *a, uint64_t g, HttpPool *p) {
    (void)c;(void)a;(void)g;p->stop=true;return malloc(1);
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
    http_global_cleanup();return 0;
}
