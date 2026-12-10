#ifndef TT_REGRESSION_SUPPORT_H
#define TT_REGRESSION_SUPPORT_H
#ifdef NDEBUG
#error "Regression assertions must remain enabled"
#endif
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static inline void regression_temp_dir(char *out, size_t cap) {
    const char *base=getenv("TMPDIR");
    if (!base || !*base) base="/tmp";
    int n=snprintf(out,cap,"%s/tuitube-regression-XXXXXX",base);
    assert(n>=0 && (size_t)n<cap);
    assert(mkdtemp(out));
}
static inline void regression_remove_dir(const char *dir) {
    const char *names[]={"history.sqlite3","history.sqlite3-wal","history.sqlite3-shm"};
    for(size_t i=0;i<3;i++) {
        char path[4096];int n=snprintf(path,sizeof(path),"%s/%s",dir,names[i]);
        assert(n>=0 && (size_t)n<sizeof(path));
        assert(unlink(path)==0 || errno==ENOENT);
    }
    assert(rmdir(dir)==0);
}
#endif
