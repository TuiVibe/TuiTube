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

static void *chapter_test_calloc(size_t n, size_t size) {
    return alloc_fail ? NULL : calloc(n,size);
}
#define calloc chapter_test_calloc
#include "../src/sponsorblock.c"
#undef calloc

static void test_observer_pending_sample(void) {
    int sockets[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,sockets)==0);
    assert(fcntl(sockets[0],F_SETFL,O_NONBLOCK)==0);
    PlayerObserver *o=calloc(1,sizeof(*o));assert(o);
    o->owned=o->connected=true;o->ipc.fd=sockets[0];
    PlayerPlayback state={0};
    assert(player_observer_poll(o,&state)==0);
    assert(player_observer_poll(o,&state)==0);
    const char *data[]={"\"url\"","\"no\"","[{\"id\":7,\"playing\":true,\"filename\":\"url\"}]",
        "false","1","\"no\"","\"no\"","2"};
    for(size_t i=0;i<8;++i) {
        char reply[512];int n=snprintf(reply,sizeof(reply),
            "{\"request_id\":%zu,\"error\":\"success\",\"data\":%s}\n",i+OBS_PATH,data[i]);
        assert(n>0 && write(sockets[1],reply,(size_t)n)==n);
    }
    assert(player_observer_poll(o,&state)>0 && state.loaded && state.entry==7);
    assert(state.queue_valid && state.queue_count==1 && !strcmp(state.path,"url"));
    assert(player_observer_poll(o,&state)==0);
    close(sockets[1]);player_observer_destroy(o);
}

static void test_feedback_ipc(void) {
    PlayerFeedback f[2]={{0}};
    PlayerObserver *obs[2]; int peer[2];
    char line[4096]; PlayerPlayback sample;
    for (int i=0;i<2;++i) {
        int pair[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
        assert(!fcntl(pair[0],F_SETFL,O_NONBLOCK) && !fcntl(pair[1],F_SETFL,O_NONBLOCK));
        PlayerObserver *o=obs[i]=calloc(1,sizeof(*o));assert(o);
        o->ipc.fd=pair[0];peer[i]=pair[1];o->connected=true;
        f[i]=(PlayerFeedback){.phase=FEEDBACK_PENDING,.entry=7,.validated=true};
        player_observer_feedback(o,&f[i]);
        assert(!player_observer_show(o,"Loading video…","1250") && !o->output_len);
        o->owned=true;player_observer_feedback(o,&f[i]);
        ssize_t n=read(peer[i],line,sizeof(line)-1);assert(n>0);line[n]=0;
        assert(strstr(line,"request_log_messages") && strstr(line,"error"));
    }
    PlayerObserver *o=obs[0];
    memset(o->ipc.buf,'x',sizeof(o->ipc.buf));o->ipc.len=sizeof(o->ipc.buf);
    const char *events="ignored tail\n{\"event\":\"start-file\",\"playlist_entry_id\":7}\n"
        "{\"event\":\"log-message\",\"level\":\"error\",\"prefix\":\"ytdl_hook\",\"text\":\"HTTP 503\"}\n"
        "{\"event\":\"end-file\",\"reason\":\"error\",\"playlist_entry_id\":7,\"file_error\":\"failed\"}\n";
    assert(write(peer[0],events,strlen(events))==(ssize_t)strlen(events));
    assert(!player_observer_poll(o,&sample) && !o->discard_line && o->invalid_sample);
    assert(f[0].phase==FEEDBACK_ERROR && f[0].cause==PLAYER_TRANSIENT);
    assert(f[1].phase==FEEDBACK_PENDING && !f[1].cause && !f[1].started);
    f[0].phase=FEEDBACK_WAIT;
    events="{\"event\":\"log-message\",\"level\":\"error\",\"prefix\":\"ytdl_hook\",\"text\":\"HTTP 429\"}\n";
    assert(write(peer[0],events,strlen(events))==(ssize_t)strlen(events));
    assert(!player_observer_poll(o,&sample) && f[0].cause==PLAYER_LIMIT);
    f[0].phase=FEEDBACK_FINAL;
    assert(player_observer_show(o,player_feedback_text(&f[0]),"5000"));
    player_observer_feedback(o,&f[0]);
    ssize_t n=read(peer[0],line,sizeof(line)-1);assert(n>0);line[n]=0;
    assert(strstr(line,"Too many requests. Try again later.") && strstr(line,"5000") &&
           strstr(line,"request_log_messages") && !strstr(line,"playlist-play-index"));
    assert(read(peer[1],line,sizeof(line))<0 && errno==EAGAIN);
    o=obs[1];o->sample.queue_valid=true;o->sample.queue_count=1;
    o->sample.queue[0].id=7;strcpy(o->sample.queue[0].url,"original");
    assert(!player_observer_replay(o,0,7,"original"));
    strcpy(o->target.marker,"owner");
    snprintf(line,sizeof(line),"{\"request_id\":%d,\"data\":{\"tuitube_owned\":\"owner\"}}",OBS_RECHECK);
    yyjson_doc *doc=yyjson_read(line,strlen(line),0);assert(doc);
    assert(!observer_reply(o,yyjson_doc_get_root(doc),line) && o->replay_verified);
    yyjson_doc_free(doc);
    o->sample.selected=8;assert(!player_observer_replay(o,0,7,"original"));o->sample.selected=7;
    assert(!player_observer_replay(o,0,8,"original") && !player_observer_replay(o,0,7,"changed"));
    assert(player_observer_replay(o,0,7,"original"));
    assert(!player_observer_replay(o,0,7,"original"));
    n=read(peer[1],line,sizeof(line)-1);assert(n>0);line[n]=0;
    assert(strstr(line,"playlist-play-index") && !strstr(line,"loadfile"));
    snprintf(line,sizeof(line),"{\"request_id\":%d,\"data\":{\"tuitube_owned\":\"other\"}}",OBS_RECHECK);
    doc=yyjson_read(line,strlen(line),0);assert(doc);
    assert(observer_reply(o,yyjson_doc_get_root(doc),line)<0 && !o->owned && f[1].phase==FEEDBACK_CANCELLED);
    yyjson_doc_free(doc);
    for(int i=0;i<2;i++) {close(peer[i]);player_observer_destroy(obs[i]);}
}

static void check_queue_ipc(PlayerQueueAction action, const char *flag) {
    int sockets[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,sockets)==0);
    PlayerObserver *o=calloc(1,sizeof(*o));assert(o);
    o->owned=true;o->connected=true;o->ipc.fd=sockets[0];
    o->sample.queue_valid=true;o->sample.queue_count=1;o->sample.entry=7;
    o->sample.queue[0].id=7;strcpy(o->sample.queue[0].url,"original");
    TuiTubeConfig cfg;config_init_defaults(&cfg);
    MediaItem item={.kind=ITEM_VIDEO,.title="Quoted \"title\""};strcpy(item.id,"second00001");
    PlayerQueueCommand cmd={action,7,7,&item,NULL,NULL,0};
    assert(player_observer_queue(o,&cfg,&cmd));
    char line[8192];ssize_t n=read(sockets[1],line,sizeof(line)-1);assert(n>0);line[n]=0;
    yyjson_doc *doc=yyjson_read(line,(size_t)n,0);assert(doc);
    yyjson_val *root=yyjson_doc_get_root(doc),*args=yyjson_obj_get(root,"command");
    assert(yyjson_equals_str(yyjson_arr_get(args,0),"get_property"));
    yyjson_doc_free(doc);
    char guard[256];snprintf(guard,sizeof(guard),
        "{\"request_id\":%d,\"error\":\"success\",\"data\":[{\"id\":7,\"filename\":\"original\",\"playing\":true}]}",o->queue_request);
    doc=yyjson_read(guard,strlen(guard),0);assert(doc);
    assert(observer_reply(o,yyjson_doc_get_root(doc),guard)==0 && o->queue_pending && !o->queue_guard);
    yyjson_doc_free(doc);assert(observer_flush(o)>=0);
    n=read(sockets[1],line,sizeof(line)-1);assert(n>0);line[n]=0;
    doc=yyjson_read(line,(size_t)n,0);assert(doc);
    root=yyjson_doc_get_root(doc);args=yyjson_obj_get(root,"command");
    assert(yyjson_equals_str(yyjson_arr_get(args,2),flag));
    assert(yyjson_get_sint(yyjson_arr_get(args,3))==-1 && yyjson_is_obj(yyjson_arr_get(args,4)));
    assert(!strcmp(yyjson_get_str(yyjson_arr_get(args,1)),"https://www.youtube.com/watch?v=second00001"));
    assert(o->queue_pending && !player_observer_queue(o,&cfg,&cmd));
    yyjson_doc_free(doc);
    const char *stale="{\"request_id\":-99,\"error\":\"success\"}";
    doc=yyjson_read(stale,strlen(stale),0);assert(doc);
    assert(observer_reply(o,yyjson_doc_get_root(doc),stale)==0 && o->queue_pending);
    yyjson_doc_free(doc);
    char reply[128];snprintf(reply,sizeof(reply),"{\"request_id\":%d,\"error\":\"success\"}",o->queue_request);
    doc=yyjson_read(reply,strlen(reply),0);assert(doc);
    assert(observer_reply(o,yyjson_doc_get_root(doc),reply)==0 && !o->queue_pending && o->queue_result==1);
    yyjson_doc_free(doc);
    cmd.action=PLAYER_QUEUE_TITLE;cmd.title="Initial";
    assert(player_observer_queue(o,&cfg,&cmd));
    cmd.current=999;assert(!player_observer_queue(o,&cfg,&cmd));
    n=read(sockets[1],line,sizeof(line)-1);assert(n>0);
    snprintf(guard,sizeof(guard),
        "{\"request_id\":%d,\"error\":\"success\",\"data\":[{\"id\":8,\"filename\":\"foreign\",\"playing\":true}]}",o->queue_request);
    doc=yyjson_read(guard,strlen(guard),0);assert(doc);
    assert(observer_reply(o,yyjson_doc_get_root(doc),guard)==0 && !o->queue_pending && o->queue_result==-1);
    assert(o->output_len==0);yyjson_doc_free(doc);
    close(sockets[1]);player_observer_destroy(o);config_free(&cfg);
}

static void test_queue_ipc(void) {
    check_queue_ipc(PLAYER_QUEUE_APPEND,"append");
    check_queue_ipc(PLAYER_QUEUE_INSERT,"insert-next");
}

static void test_queue_transition_guard(void) {
    TuiTubeConfig cfg;config_init_defaults(&cfg);
    MediaItem item={.kind=ITEM_VIDEO,.id="third000001"};
    for(int action=0;action<6;++action) {
        int sockets[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,sockets)==0);
        PlayerObserver *o=calloc(1,sizeof(*o));assert(o);
        o->owned=true;o->connected=true;o->ipc.fd=sockets[0];
        o->sample.entry=7;o->sample.queue_valid=true;o->sample.queue_count=2;
        o->sample.queue[0].id=7;strcpy(o->sample.queue[0].url,"first");
        o->sample.queue[1].id=8;strcpy(o->sample.queue[1].url,"second");
        PlayerQueueAction kind=action==5 ? PLAYER_QUEUE_TITLE : (PlayerQueueAction)action;
        PlayerQueueCommand cmd={kind,7,kind==PLAYER_QUEUE_TITLE || kind==PLAYER_QUEUE_REMOVE ? 8 : 7,&item,"Second",NULL,0};
        assert(player_observer_queue(o,&cfg,&cmd));
        char line[1024];assert(read(sockets[1],line,sizeof(line))>0);
        const char *event="{\"event\":\"start-file\"}";
        yyjson_doc *doc=yyjson_read(event,strlen(event),0);assert(doc);
        assert(observer_reply(o,yyjson_doc_get_root(doc),event)==0);yyjson_doc_free(doc);
        char reply[512];snprintf(reply,sizeof(reply),
            "{\"request_id\":%d,\"error\":\"success\",\"data\":[{\"id\":7,\"filename\":\"first\"},"
            "{\"id\":%d,\"filename\":\"second\",\"playing\":true}]}",o->queue_request,action==5 ? 9 : 8);
        doc=yyjson_read(reply,strlen(reply),0);assert(doc);
        assert(observer_reply(o,yyjson_doc_get_root(doc),reply)==0);yyjson_doc_free(doc);
        if(action==0) {
            assert(o->queue_pending && !o->queue_guard && observer_flush(o)>=0);
            ssize_t n=read(sockets[1],line,sizeof(line)-1);assert(n>0);line[n]=0;
            doc=yyjson_read(line,(size_t)n,0);assert(doc);
            yyjson_val *args=yyjson_obj_get(yyjson_doc_get_root(doc),"command");
            assert(yyjson_equals_str(yyjson_arr_get(args,1),"playlist/1/title"));
            assert(yyjson_equals_str(yyjson_arr_get(args,2),"Second"));yyjson_doc_free(doc);
        } else assert(!o->queue_pending && o->queue_result==-1 && !o->output_len);
        if(kind==PLAYER_QUEUE_NEXT) {
            assert(observer_flush(o)>=0 && recv(sockets[1],line,sizeof(line),MSG_DONTWAIT)<0);
            assert(errno==EAGAIN || errno==EWOULDBLOCK);
            assert(fcntl(sockets[0],F_SETFL,O_NONBLOCK)==0);
            PlayerPlayback state={0};assert(player_observer_poll(o,&state)==0);
            const char *data[]={"\"second\"","\"yes\"",
                "[{\"id\":7,\"filename\":\"first\"},{\"id\":8,\"filename\":\"second\",\"playing\":true}]",
                "false","2","\"no\"","\"no\"","1"};
            for(size_t i=0;i<8;++i) {
                int n=snprintf(reply,sizeof(reply),"{\"request_id\":%zu,\"error\":\"success\",\"data\":%s}\n",
                               i+OBS_PATH,data[i]);
                assert(n>0 && (size_t)n<sizeof(reply) && write(sockets[1],reply,(size_t)n)==n);
            }
            assert(player_observer_poll(o,&state)==1 && state.loaded && state.queue_result==-1);
            assert(state.queue_valid && state.queue_count==2 && state.entry==8 && !strcmp(state.path,"second"));
        }
        close(sockets[1]);player_observer_destroy(o);
    }
    config_free(&cfg);
}

static void test_queue_endpoint_isolation(void) {
    int sockets[2][2];
    PlayerObserver *observers[2];
    TuiTubeConfig cfg;config_init_defaults(&cfg);
    for(size_t i=0;i<2;++i) {
        assert(socketpair(AF_UNIX,SOCK_STREAM,0,sockets[i])==0);
        observers[i]=calloc(1,sizeof(*observers[i]));assert(observers[i]);
        PlayerObserver *o=observers[i];
        o->owned=true;o->connected=true;o->ipc.fd=sockets[i][0];
        o->sample.entry=7;o->sample.queue_valid=true;o->sample.queue_count=1;
        o->sample.queue[0].id=7;strcpy(o->sample.queue[0].url,"original");
        PlayerQueueCommand cmd={PLAYER_QUEUE_TITLE,7,7,NULL,i ? "Window B" : "Window A",NULL,0};
        assert(player_observer_queue(o,&cfg,&cmd));
        char line[512];assert(read(sockets[i][1],line,sizeof(line))>0);
    }
    /* Request and playlist IDs overlap across connections, but outcomes must not. */
    assert(observers[0]->queue_request==observers[1]->queue_request);
    for(size_t i=0;i<2;++i) {
        PlayerObserver *o=observers[i];
        char reply[256];snprintf(reply,sizeof(reply),
            "{\"request_id\":%d,\"error\":\"success\",\"data\":[{\"id\":%d,\"filename\":\"original\",\"playing\":true}]}",
            o->queue_request,i ? 7 : 8);
        yyjson_doc *doc=yyjson_read(reply,strlen(reply),0);assert(doc);
        assert(observer_reply(o,yyjson_doc_get_root(doc),reply)==0);yyjson_doc_free(doc);
        if(!i) {
            assert(o->queue_result==-1 && !o->queue_pending && !o->output_len);
            assert(observers[1]->queue_pending && observers[1]->queue_guard);
        } else {
            assert(o->queue_pending && !o->queue_guard && observer_flush(o)>=0);
            char line[512];ssize_t n=read(sockets[i][1],line,sizeof(line)-1);assert(n>0);line[n]=0;
            doc=yyjson_read(line,(size_t)n,0);assert(doc);
            yyjson_val *args=yyjson_obj_get(yyjson_doc_get_root(doc),"command");
            assert(yyjson_equals_str(yyjson_arr_get(args,2),"Window B"));yyjson_doc_free(doc);
            snprintf(reply,sizeof(reply),"{\"request_id\":%d,\"error\":\"success\"}",o->queue_request);
            doc=yyjson_read(reply,strlen(reply),0);assert(doc);
            assert(observer_reply(o,yyjson_doc_get_root(doc),reply)==0);yyjson_doc_free(doc);
            assert(o->queue_result==1 && !o->queue_pending && observers[0]->queue_result==-1);
        }
    }
    for(size_t i=0;i<2;++i) {close(sockets[i][1]);player_observer_destroy(observers[i]);}
    config_free(&cfg);
}

static void test_queue_partial_writes(void) {
    int sockets[2];assert(socketpair(AF_UNIX,SOCK_STREAM,0,sockets)==0);
    int size=1024;assert(setsockopt(sockets[0],SOL_SOCKET,SO_SNDBUF,&size,sizeof(size))==0);
    assert(fcntl(sockets[0],F_SETFL,O_NONBLOCK)==0);
    assert(fcntl(sockets[1],F_SETFL,O_NONBLOCK)==0);
    PlayerObserver *o=calloc(1,sizeof(*o));assert(o);
    o->connected=true;o->ipc.fd=sockets[0];
    memset(o->output,'x',sizeof(o->output));o->output_len=sizeof(o->output);
    assert(observer_flush(o)==0 && o->sent>0 && o->sent<o->output_len);
    size_t received=0;char buffer[8192];
    for(int i=0;i<20 && received<sizeof(o->output);++i) {
        ssize_t n=read(sockets[1],buffer,sizeof(buffer));
        if(n>0) {for(ssize_t j=0;j<n;++j)assert(buffer[j]=='x');received+=(size_t)n;}
        assert(observer_flush(o)>=0);
    }
    assert(received==sizeof(o->output) && !o->output_len);
    o->owned=true;
    memset(o->output,'x',7000);o->output_len=7000;
    assert(player_observer_show(o,"Retrying…","1250") && !player_observer_flushed(o));
    received=0;
    for(int i=0;i<20 && !player_observer_flushed(o);++i) {
        ssize_t n=read(sockets[1],buffer+received,sizeof(buffer)-received-1);
        if(n>0) received+=(size_t)n;
        assert(observer_flush(o)>=0);
    }
    ssize_t last=read(sockets[1],buffer+received,sizeof(buffer)-received-1);assert(last>0);
    buffer[received+(size_t)last]=0;assert(strstr(buffer+7000,"Retrying…") && strstr(buffer+7000,"1250"));
    TuiTubeConfig cfg;config_init_defaults(&cfg);
    MediaItem item={.kind=ITEM_VIDEO,.id="second00001",.title="Second"};
    PlayerQueueCommand cmd={.action=PLAYER_QUEUE_INSERT,.entry=7,.current=7,.item=&item};
    o->sample.queue_valid=true;o->sample.queue_count=1;o->sample.entry=o->sample.queue[0].id=7;
    strcpy(o->sample.queue[0].url,"original");
    assert(player_observer_queue(o,&cfg,&cmd));assert(read(sockets[1],buffer,sizeof(buffer))>0);
    char guard[256];snprintf(guard,sizeof(guard),
        "{\"request_id\":%d,\"error\":\"success\",\"data\":[{\"id\":7,\"filename\":\"original\",\"playing\":true}]}",o->queue_request);
    yyjson_doc *doc=yyjson_read(guard,strlen(guard),0);assert(doc);
    memset(o->output,'x',7000);o->output_len=7000;
    assert(!observer_reply(o,yyjson_doc_get_root(doc),guard));yyjson_doc_free(doc);
    assert(observer_flush(o)==0 && o->sent && o->sent<o->output_len);
    received=0;
    for(int i=0;i<20;i++) {
        ssize_t n=read(sockets[1],buffer+received,sizeof(buffer)-received-1);
        if(n>0) received+=(size_t)n;
        if(n<0 && player_observer_flushed(o)) break;
        assert(observer_flush(o)>=0);
    }
    buffer[received]=0;
    assert(received==7001+strlen(o->queue_command) && !memcmp(buffer+7000,o->queue_command,received-7001));
    assert(strstr(buffer+7000,"insert-next"));config_free(&cfg);
    close(sockets[1]);assert(observer_read(o)==-1);player_observer_destroy(o);
}
static void test_ipc_chapter_serialization(void) {
    PlayerObserver *o=calloc(1,sizeof(*o));assert(o);o->owned=true;o->sample.entry=7;
    SponsorSegments *segments=calloc(1,sizeof(*segments)+sizeof(SponsorSegment));assert(segments);
    segments->count=1;segments->segments[0]=(SponsorSegment){.start=10,.end=20};
    o->chapter_segments=segments;o->chapter_entry=7;o->chapter_duration=60;
    const char *input="[{\"time\":0,\"title\":\"Creator\"},{\"time\":15,\"title\":\"Interior\"},{\"time\":30,\"title\":\"Content\"}]";
    yyjson_doc *doc=yyjson_read(input,strlen(input),0);assert(doc);
    observer_chapter_reply(o,yyjson_doc_get_root(doc));yyjson_doc_free(doc);
    assert(o->chapter_command);
    doc=yyjson_read(o->chapter_command,strlen(o->chapter_command),0);assert(doc);
    yyjson_val *args=yyjson_obj_get(yyjson_doc_get_root(doc),"command"),*rows=yyjson_arr_get(args,2);
    const double expected[]={0,10,15,20,30};assert(yyjson_arr_size(rows)==5);
    for(size_t i=0;i<5;++i)assert(yyjson_get_num(yyjson_obj_get(yyjson_arr_get(rows,i),"time"))==expected[i]);
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(rows,1),"title"),"SponsorBlock segment start (ttsb1)"));
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(rows,2),"title"),"Interior"));
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(rows,3),"title"),"SponsorBlock segment end (ttsb1)"));
    yyjson_doc_free(doc);o->output_len=0;
    char reply[128];snprintf(reply,sizeof(reply),"{\"request_id\":%d,\"data\":[{\"id\":8,\"playing\":true}]}",o->chapter_guard_request);
    doc=yyjson_read(reply,strlen(reply),0);assert(doc);
    observer_reply(o,yyjson_doc_get_root(doc),reply);assert(!o->output_len && !o->chapter_command);
    yyjson_doc_free(doc);player_observer_destroy(o);free(segments);
}

static void test_chapter_allocation_failure(void) {
    SponsorSegments *segments=calloc(1,sizeof(*segments)+sizeof(SponsorSegment));assert(segments);
    segments->count=1;segments->segments[0]=(SponsorSegment){.start=10,.end=20};
    SponsorChapter chapters[]={{0,"Creator"},{15,"Interior"}};size_t count=123;
    alloc_fail=true;
    assert(!sponsorblock_merge_chapters(segments,60,chapters,2,&count) && !count);
    alloc_fail=false;
    assert(chapters[1].time==15 && !strcmp(chapters[1].title,"Interior"));free(segments);
}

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
    test_observer_pending_sample();
    test_feedback_ipc();
    test_queue_ipc();
    test_queue_transition_guard();
    test_queue_endpoint_isolation();
    test_queue_partial_writes();
    test_chapter_allocation_failure();
    test_ipc_chapter_serialization();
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
