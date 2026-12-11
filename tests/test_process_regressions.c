#define _GNU_SOURCE
#include "regression_support.h"
#include "util.h"
#include "player.h"
#include <sys/wait.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <pthread.h>
static int wait_mode, read_mode;
static volatile sig_atomic_t reap_eintr;
static bool alloc_fail;
static bool inject_wait, inject_fork, inject_poll, fail_fork, fail_sigpipe;
static _Thread_local int owner_index = -1;
static pthread_mutex_t owner_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t owner_changed = PTHREAD_COND_INITIALIZER;
static bool owner_ready[2], owner_release[2];
static bool waitable(pid_t pid) {
    siginfo_t info;
    int rc;
    do { rc=waitid(P_PID,(id_t)pid,&info,WEXITED|WNOWAIT); } while(rc<0 && errno==EINTR);
    if(rc<0 && errno==ECHILD) return false;
    assert(rc==0 && info.si_pid==pid);
    return true;
}
static void *deliver_handler(void *unused) {
    (void)unused;
    sigset_t set; sigemptyset(&set); sigaddset(&set,SIGCHLD);
    assert(pthread_sigmask(SIG_UNBLOCK,&set,NULL)==0);
    assert(raise(SIGCHLD)==0); return NULL;
}
static void deliver_other_thread(void) {
    pthread_t thread;
    assert(pthread_create(&thread,NULL,deliver_handler,NULL)==0);
    assert(pthread_join(thread,NULL)==0);
}
static pid_t process_fork(void) {
    if(fail_fork) { errno=EAGAIN; return -1; }
    pid_t pid=fork();
    if(pid>0 && inject_fork) { assert(waitable(pid)); deliver_other_thread(); }
    return pid;
}
static pid_t process_wait(pid_t pid, int *status, int options) {
    if(pid==-1 && reap_eintr) { reap_eintr=0; errno=EINTR; return -1; }
    if(pid>0 && options==0 && (inject_wait || owner_index>=0)) {
        (void)waitable(pid);
        if(owner_index>=0) {
            assert(pthread_mutex_lock(&owner_lock)==0);
            owner_ready[owner_index]=true;
            assert(pthread_cond_broadcast(&owner_changed)==0);
            while(!owner_release[owner_index])
                assert(pthread_cond_wait(&owner_changed,&owner_lock)==0);
            assert(pthread_mutex_unlock(&owner_lock)==0);
        } else assert(raise(SIGCHLD)==0);
    }
    if(pid>0 && options==WNOHANG && inject_poll) {
        (void)waitable(pid); deliver_other_thread();
    }
    if (wait_mode == 1) { wait_mode=0; errno=EINTR; return -1; }
    pid_t result=waitpid(pid,status,options);
    if (wait_mode == 2) { errno=ECHILD; return -1; }
    return result;
}
static ssize_t process_read(int fd, void *buffer, size_t size) {
    if (read_mode == 1) { read_mode=0; errno=EINTR; return -1; }
    if (read_mode == 2) { errno=EIO; return -1; }
    return read(fd,buffer,size);
}
static void *process_realloc(void *p,size_t size) { return alloc_fail ? NULL : realloc(p,size); }
static int process_sigmask(int how,const sigset_t *set,sigset_t *old) {
    if(fail_sigpipe && how==SIG_BLOCK && sigismember(set,SIGPIPE)==1) return EINVAL;
    return pthread_sigmask(how,set,old);
}
#define fork process_fork
#define waitpid process_wait
#define read process_read
#define realloc process_realloc
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/util.c"
#pragma GCC diagnostic pop
#undef read
#undef realloc
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define pthread_sigmask process_sigmask
#include "../src/player.c"
#undef pthread_sigmask
#pragma GCC diagnostic pop
#undef fork
#undef waitpid

typedef struct { const char *const *argv; int index; } Owner;
static void *capture_owner(void *arg) {
    Owner *owner=arg; owner_index=owner->index;
    StrBuf out; sb_init(&out);
    assert(tt_spawn_capture_stdout(owner->argv,100,&out));
    assert(out.len==5 && !strcmp(out.data,"hello")); sb_free(&out);
    owner_index=-1; return NULL;
}
static void test_owners(const char *const *output) {
    pthread_t threads[2]; Owner owners[2]={{output,0},{output,1}};
    for(int i=0;i<2;i++) assert(pthread_create(&threads[i],NULL,capture_owner,&owners[i])==0);
    assert(pthread_mutex_lock(&owner_lock)==0);
    while(!owner_ready[0] || !owner_ready[1]) assert(pthread_cond_wait(&owner_changed,&owner_lock)==0);
    assert(pthread_mutex_unlock(&owner_lock)==0);
    /* Main receives the signal while both worker-owned children are waitable. */
    assert(raise(SIGCHLD)==0);
    for(int i=0;i<2;i++) {
        assert(pthread_mutex_lock(&owner_lock)==0);
        owner_release[i]=true; assert(pthread_cond_broadcast(&owner_changed)==0);
        assert(pthread_mutex_unlock(&owner_lock)==0);
        assert(pthread_join(threads[i],NULL)==0);
        assert(raise(SIGCHLD)==0);
    }
}
static void test_deferred(void) {
    assert(tt_child_wait_begin());
    pid_t pid=fork(); assert(pid>=0); if(!pid) _exit(0);
    assert(waitable(pid)); errno=EDOM; assert(raise(SIGCHLD)==0); assert(errno==EDOM);
    assert(atomic_load(&child_wait_state)&CHILD_DEFERRED);
    reap_eintr=1;
    tt_child_wait_end();
    assert(!reap_eintr);
    assert(waitpid(pid,NULL,WNOHANG)==-1 && errno==ECHILD);
    assert(atomic_load(&child_wait_state)==0);
    assert(tt_child_reap_begin());
    assert(!tt_child_reap_begin());
    errno=ERANGE; tt_child_reap_end(); assert(errno==ERANGE);
    assert(atomic_load(&child_wait_state)==0);
    atomic_store(&child_wait_state,CHILD_OWNERS);
    assert(!tt_child_wait_begin());
    atomic_store(&child_wait_state,0);
}
static void test_downloads(const char *self,const char *dir) {
    TuiTubeConfig cfg; config_init_defaults(&cfg);
    free(cfg.ytdlp_path); cfg.ytdlp_path=tt_strdup(self);
    free(cfg.download_dir); cfg.download_dir=tt_strdup(dir);
    MediaItem video={.id="regression",.kind=ITEM_VIDEO,.title="Test"};
    char error[256]; DownloadEvent event;
    for(int fail=0;fail<2;fail++) {
        if(fail) assert(setenv("TT_DOWNLOAD_FAIL","1",1)==0);
        if(fail) assert(tt_child_wait_begin());
        inject_fork=true;
        assert(player_download_start(&cfg,&video,NULL,0,NULL,error,sizeof(error)));
        inject_fork=false;
        if(!fail) assert(tt_child_wait_begin());
        assert(raise(SIGCHLD)==0);
        inject_poll=true;
        assert(player_poll_download_event(&event));
        inject_poll=false;
        assert(event.ok==!fail && event.exit_code==(fail ? 7 : 0));
        assert(!player_poll_download_event(&event));
        tt_child_wait_end();
        unsetenv("TT_DOWNLOAD_FAIL");
    }
    /* No outer owner: force delivery on a second thread between the poll's
     * slot check and waitpid. Only polling's own guard protects that interval. */
    sigset_t set,previous;sigemptyset(&set);sigaddset(&set,SIGCHLD);
    assert(pthread_sigmask(SIG_BLOCK,&set,&previous)==0);
    assert(player_download_start(&cfg,&video,NULL,0,NULL,error,sizeof(error)));
    assert(waitable((pid_t)g_dl_slots[0].pid));
    inject_poll=true;
    assert(player_poll_download_event(&event) && event.ok && event.exit_code==0);
    inject_poll=false;
    assert(!player_poll_download_event(&event));
    assert(pthread_sigmask(SIG_SETMASK,&previous,NULL)==0);
    fail_fork=true;
    assert(!player_download_start(&cfg,&video,NULL,0,NULL,error,sizeof(error)));
    fail_fork=false;
    assert(atomic_load(&child_wait_state)==0);
    config_free(&cfg);
}

int main(int argc,char **argv) {
    if (argc>1) {
        if (!strcmp(argv[1],"--no-playlist")) return getenv("TT_DOWNLOAD_FAIL") ? 7 : 0;
        if (!strcmp(argv[1],"zero")) return 0;
        if (!strcmp(argv[1],"nonzero")) return 7;
        if (!strcmp(argv[1],"output")) { assert(write(1,"hello",5)==5); return 0; }
    }
    if (strstr(argv[0],"wl-copy")) {
        if (getenv("TT_COPY_FAIL")) return 1;
        char buffer[1024];while(read(0,buffer,sizeof(buffer))>0) {}
        return 0;
    }
    char *copy_env=tt_strdup(getenv("TT_COPY_FAIL"));
    char *download_env=tt_strdup(getenv("TT_DOWNLOAD_FAIL"));
    unsetenv("TT_COPY_FAIL");unsetenv("TT_DOWNLOAD_FAIL");
    alarm(60);
    pid_t child=fork();assert(child>=0);
    if (!child) _exit(0);
    assert(waitpid(child,NULL,0)==child);
    g_dl_slots[0].active=1;g_dl_slots[0].pid=child;g_dl_slots[0].out_fd=-1;
    DownloadEvent event;
    assert(player_poll_download_event(&event) && !event.ok && event.exit_code!=0);
    struct rlimit descriptors;
    assert(getrlimit(RLIMIT_NOFILE,&descriptors)==0);
    struct rlimit unavailable=descriptors;unavailable.rlim_cur=0;
    assert(setrlimit(RLIMIT_NOFILE,&unavailable)==0);
    assert(!player_copy_wl_copy("no pipe available"));
    assert(setrlimit(RLIMIT_NOFILE,&descriptors)==0);
    StrBuf out;sb_init(&out);
    const char *zero[]={argv[0],"zero",NULL};
    const char *nonzero[]={argv[0],"nonzero",NULL};
    const char *output[]={argv[0],"output",NULL};
    assert(tt_spawn_capture_stdout(zero,100,&out));
    assert(!tt_spawn_capture_stdout(nonzero,100,&out));
    wait_mode=1;assert(tt_spawn_capture_stdout(zero,100,&out));
    wait_mode=2;assert(!tt_spawn_capture_stdout(zero,100,&out));wait_mode=0;
    read_mode=1;assert(tt_spawn_capture_stdout(output,100,&out));sb_free(&out);
    read_mode=2;assert(!tt_spawn_capture_stdout(zero,100,&out));read_mode=0;
    assert(!tt_spawn_capture_stdout(output,2,&out));sb_free(&out);
    alloc_fail=true;assert(!tt_spawn_capture_stdout(output,100,&out));alloc_fail=false;sb_free(&out);
    char dir[4096],link[4096],self[4096];regression_temp_dir(dir,sizeof(dir));
    assert(realpath(argv[0],self));
    assert(snprintf(link,sizeof(link),"%s/wl-copy",dir)>0);
    assert(symlink(self,link)==0);
    const char *path=getenv("PATH");char *saved=tt_strdup(path);
    assert(setenv("PATH",dir,1)==0);
    struct sigaction previous;
    assert(sigaction(SIGCHLD,NULL,&previous)==0);
    player_install_sigchld_handler();
    inject_wait=true;
    assert(tt_spawn_capture_stdout(output,100,&out));
    assert(out.len==5 && !strcmp(out.data,"hello")); sb_free(&out);
    assert(player_copy_wl_copy("text"));
    assert(!tt_spawn_capture_stdout(nonzero,100,&out));
    inject_wait=false;
    fail_fork=true;
    assert(!tt_spawn_capture_stdout(zero,100,&out));
    assert(!player_copy_wl_copy("fork failure"));
    fail_fork=false;
    fail_sigpipe=true;assert(!player_copy_wl_copy("mask failure"));fail_sigpipe=false;
    wait_mode=1;assert(tt_spawn_capture_stdout(zero,100,&out));
    wait_mode=2;assert(!tt_spawn_capture_stdout(zero,100,&out));wait_mode=0;
    read_mode=2;assert(!tt_spawn_capture_stdout(zero,100,&out));read_mode=0;
    alloc_fail=true;assert(!tt_spawn_capture_stdout(output,100,&out));alloc_fail=false;sb_free(&out);
    assert(!tt_spawn_capture_stdout(output,2,&out));sb_free(&out);
    const char *missing[]={"/nonexistent/tuitube-regression-child",NULL};
    assert(!tt_spawn_capture_stdout(missing,100,&out));
    assert(atomic_load(&child_wait_state)==0);
    test_owners(output);
    test_deferred();
    test_downloads(self,dir);
    for(int i=0;i<200;i++) {
        assert(tt_spawn_capture_stdout(output,100,&out));
        assert(out.len==5 && !strcmp(out.data,"hello"));
        assert(player_copy_wl_copy("text"));
    }
    sb_free(&out);
    assert(setenv("TT_COPY_FAIL","1",1)==0);
    char *large=malloc(1024*1024);assert(large);memset(large,'x',1024*1024-1);large[1024*1024-1]=0;
    assert(!player_copy_wl_copy(large));free(large);unsetenv("TT_COPY_FAIL");
    assert(player_copy_wl_copy("recovered"));
    assert(tt_spawn_capture_stdout(zero,100,&out));
    sb_free(&out);
    assert(unlink(link)==0);
    assert(!player_copy_wl_copy("missing executable"));
    if(saved)assert(setenv("PATH",saved,1)==0);else unsetenv("PATH");free(saved);
    assert(sigaction(SIGCHLD,&previous,NULL)==0);
    if(copy_env) assert(setenv("TT_COPY_FAIL",copy_env,1)==0);
    if(download_env) assert(setenv("TT_DOWNLOAD_FAIL",download_env,1)==0);
    free(copy_env);free(download_env);
    alarm(0);
    assert(rmdir(dir)==0);return 0;
}
