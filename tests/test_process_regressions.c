#define _GNU_SOURCE
#include "regression_support.h"
#include "util.h"
#include "player.h"
#include <sys/wait.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/resource.h>
static int wait_mode, read_mode;
static bool alloc_fail;
static pid_t process_wait(pid_t pid, int *status, int options) {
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
#define waitpid process_wait
#define read process_read
#define realloc process_realloc
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/util.c"
#pragma GCC diagnostic pop
#undef waitpid
#undef read
#undef realloc
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/player.c"
#pragma GCC diagnostic pop
int main(int argc,char **argv) {
    if (argc>1) {
        if (!strcmp(argv[1],"zero")) return 0;
        if (!strcmp(argv[1],"nonzero")) return 7;
        if (!strcmp(argv[1],"output")) { assert(write(1,"hello",5)==5); return 0; }
    }
    if (strstr(argv[0],"wl-copy")) {
        if (getenv("TT_COPY_FAIL")) return 1;
        char buffer[1024];while(read(0,buffer,sizeof(buffer))>0) {}
        return 0;
    }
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
    assert(player_copy_wl_copy("text"));
    assert(setenv("TT_COPY_FAIL","1",1)==0);
    char *large=malloc(1024*1024);assert(large);memset(large,'x',1024*1024-1);large[1024*1024-1]=0;
    assert(!player_copy_wl_copy(large));free(large);unsetenv("TT_COPY_FAIL");
    assert(unlink(link)==0);
    assert(!player_copy_wl_copy("missing executable"));
    if(saved)assert(setenv("PATH",saved,1)==0);else unsetenv("PATH");free(saved);
    assert(rmdir(dir)==0);return 0;
}
