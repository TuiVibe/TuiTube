#define _GNU_SOURCE
#include "regression_support.h"

#include "app.h"
#include "mpv_cplugin.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sanitizer/common_interface_defs.h>
#include <yyjson.h>
bool fake_next(CURL *, const char *, const char *, MediaItem *, MediaList *, char *, size_t);
bool fake_original(CURL *, const char *, char *, size_t, char **);
bool fake_title(CURL *, const char *, char *, size_t);
static int fail_alloc = -1;
static void *alloc(size_t n, size_t s) {
    if (fail_alloc == 0) { fail_alloc = -1; return NULL; }
    if (fail_alloc > 0) --fail_alloc;
    return calloc(n, s);
}
static char *duplicate(const char *s) {
    if (!s) return NULL;
    char *p = alloc(strlen(s) + 1, 1);
    if (p) strcpy(p, s);
    return p;
}
static int scripted_poll(PlayerObserver *, PlayerPlayback *);
#define player_observer_poll scripted_poll
#define calloc alloc
#define tt_strdup duplicate
#define innertube_next fake_next
#define innertube_resolve_original_metadata fake_original
#define innertube_resolve_original_title fake_title
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/app.c"
#pragma GCC diagnostic pop
#undef player_observer_poll
#undef calloc
#undef tt_strdup
#undef innertube_next
#undef innertube_resolve_original_metadata
#undef innertube_resolve_original_title
struct UiState { MediaList list; MediaItem detail; bool busy; int errors, watched, statuses; char playing[64]; };
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/mpv_plugin.c"
#pragma GCC diagnostic pop
static const char *path = "https://youtu.be/first000001";
static long long entry = 1;
static bool eof;
static mpv_node chapter_source;
static size_t published_chapters;
static double published_times[8];
static char published_titles[8][80];
static int property_fail, identity_change, position_reads;
static PlayerPlayback queue_sample;
static bool host_queue_properties;
static long long next_queue_id;
static int osd_count, replay_count, log_changes;
static char osd[128], lifetime[16];
static bool replay_reject;
static int poll_wait, poll_result=1, poll_calls;
static int scripted_poll(PlayerObserver *o, PlayerPlayback *out) {
    (void)o; ++poll_calls;
    if (poll_wait) { --poll_wait; return 0; }
    *out=queue_sample; return poll_result;
}
int mpv_get_property(mpv_handle *m, const char *name, mpv_format format, void *out) {
    (void)m; (void)format;
    if (property_fail) return -1;
    if (host_queue_properties) {
        if (!strcmp(name,"playlist-playing-pos")) {*(int64_t *)out=0;return 0;}
        if (!strcmp(name,"path")) {*(char **)out=tt_strdup(queue_sample.path);return 0;}
        if (!strcmp(name,"time-pos") && queue_sample.loaded) {*(double *)out=2;return 0;}
        if (!strncmp(name,"options/loop-",13)) {*(char **)out=tt_strdup("no");return 0;}
        if (!strcmp(name,"playlist-count")) {
            *(int64_t *)out=(int64_t)queue_sample.queue_count;return 0;
        }
        size_t index;char field[32];
        if (sscanf(name,"playlist/%zu/%31s",&index,field)==2 && index<queue_sample.queue_count) {
            if (!strcmp(field,"id")) {*(int64_t *)out=queue_sample.queue[index].id;return 0;}
            if (!strcmp(field,"filename")) {*(char **)out=tt_strdup(queue_sample.queue[index].url);return 0;}
            if (!strcmp(field,"title")) {*(char **)out=tt_strdup(queue_sample.queue[index].title);return 0;}
        }
        return -1;
    }
    if (!strcmp(name,"chapter-list")) {*(mpv_node *)out=chapter_source;return 0;}
    if (!strcmp(name, "path")) *(char **)out = tt_strdup(path);
    else if (!strcmp(name, "time-pos")) *(double *)out = 2;
    else if (!strcmp(name, "playlist-playing-pos"))
        *(int64_t *)out = identity_change && ++position_reads % 2 == 0 ? 1 : 0;
    else if (strstr(name, "/id")) *(int64_t *)out = entry;
    else if (!strcmp(name, "playlist-count")) *(int64_t *)out = 1;
    else if (format == MPV_FORMAT_STRING) *(char **)out = tt_strdup("no");
    else if (format == MPV_FORMAT_FLAG) *(int *)out = !strcmp(name,"eof-reached") && eof;
    else return -1;
    return 0;
}
void mpv_free(void *p) { free(p); }
static mpv_event events[8];
static size_t event_index;
mpv_event *mpv_wait_event(mpv_handle *m, double timeout) {
    (void)m; (void)timeout; return &events[event_index++];
}

static void *request;
static HttpWorkFn work;
static HttpFreeFn request_free, result_free;
static HttpJobType job_type;
static uint64_t generation;
static int submissions, reject, metadata_error, wrong_id, recommendations;
static int originals;
static bool original_success;
static char autoplay_body[2048];
static const char *autoplay_expected_id;
static int autoplay_posts;
static CURLcode transfer_failure;
static long http_failure, last_timeout;
static int failures_left;
static bool pool_stopping;
static void *title_request;
static HttpWorkFn title_work;
static HttpFreeFn title_free;
static HttpResult title_result;
bool http_pool_submit(HttpPool *p, HttpJobType t, uint64_t g, void *a,
                      HttpWorkFn fn, HttpFreeFn fa, HttpFreeFn fr) {
    (void)p;
    if (reject) { fa(a); return false; }
    if(t==JOB_AUTOPLAY_TITLE) {
        assert(!title_request);title_request=a;title_work=fn;title_free=fa;
        title_result=(HttpResult){.job_type=t,.request_gen=g,.free_data=fr};
        return true;
    }
    assert(!request); request=a; work=fn; request_free=fa; result_free=fr;
    job_type=t; generation=g; ++submissions; return true;
}
void http_pool_set_active_gen(HttpPool *p, uint64_t g) {(void)p;(void)g;}
void http_pool_set_active_detail_gen(HttpPool *p, uint64_t g) {(void)p;(void)g;}
bool http_pool_should_cancel(HttpPool *p, uint64_t g) {(void)p;(void)g;return true;}
bool http_pool_should_cancel_detail(HttpPool *p, uint64_t g) {(void)p;(void)g;return true;}
bool http_pool_should_stop(HttpPool *p) {(void)p;return pool_stopping;}
bool fake_original(CURL *c, const char *id, char *o, size_t n, char **d) {
    (void)c;(void)id;snprintf(o,n,"Original");*d=NULL;++originals;return true;
}
bool fake_title(CURL *c, const char *id, char *o, size_t n) {
    (void)c;(void)id;if(original_success)snprintf(o,n,"Original autoplay");return original_success;
}
bool fake_next(CURL *c, const char *id, const char *cont, MediaItem *d,
               MediaList *l, char *err, size_t cap) {
    (void)c;(void)cont;(void)err;(void)cap;
    if (metadata_error) return false;
    if (d) {
        d->kind=ITEM_VIDEO; d->details_loaded=true; d->is_members_only=true;
        snprintf(d->id,sizeof(d->id),"%s",wrong_id ? "wrong" : id);
        d->title=tt_strdup("Current video");
    }
    if (l) {
        l->continuation_token=tt_strdup("continue");
        for (int i=0;i<recommendations;i++) {
            MediaItem rec={.kind=ITEM_VIDEO,.is_members_only=true};
            snprintf(rec.id,sizeof(rec.id),"rec%d",i);
            assert(media_list_append_copy(l,&rec));
        }
    }
    return true;
}
void ui_set_busy(UiState *u, bool b) {u->busy=b;}
void ui_set_error(UiState *u, const char *s) {if(s)u->errors++;}
void ui_set_playback_notice(UiState *u, const char *s) {(void)u;(void)s;}
void ui_set_now_playing(UiState *u, uint64_t session, const char *id, const char *title) {
    (void)session; (void)title;
    if(u) snprintf(u->playing,sizeof(u->playing),"%s",id ? id : "");
}
static char last_status[256];
void ui_set_status(UiState *u, const char *fmt, ...) {
    ++u->statuses;
    va_list args;va_start(args,fmt);vsnprintf(last_status,sizeof(last_status),fmt,args);va_end(args);
}
void ui_set_nav_state(UiState *u, UiViewKind k, bool b) {(void)u;(void)k;(void)b;}
void ui_set_channel_tabs(UiState *u, bool a, ChannelTab t, ChannelSort s) {(void)u;(void)a;(void)t;(void)s;}
SearchFilter ui_get_filter(const UiState *u) {(void)u;return (SearchFilter){0};}
void ui_set_loading_more(UiState *u, bool b) {(void)u;(void)b;}
MediaList *ui_get_list(UiState *u) {return &u->list;}
ssize_t ui_get_selected_index(const UiState *u) {return u->list.count ? 0 : -1;}
double ui_get_list_scroll(const UiState *u) {(void)u;return 0;}
const MediaItem *ui_get_selected_item(const UiState *u) {return u->list.count ? &u->list.items[0] : NULL;}
const MediaItem *ui_get_detail_item(const UiState *u) {
    return u->detail.id[0] ? &u->detail : ui_get_selected_item(u);
}
void ui_set_list(UiState *u, MediaList *l, bool append) {
    if (append) {
        for (size_t i=0;i<l->count;i++) assert(media_list_append_copy(&u->list,&l->items[i]));
        free(u->list.continuation_token);u->list.continuation_token=tt_strdup(l->continuation_token);
        media_list_free(l);
    } else {media_list_free(&u->list);u->list=*l;memset(l,0,sizeof(*l));}
}
void ui_set_filter(UiState *u,SearchFilter f) {(void)u;(void)f;}
void ui_set_search_text(UiState *u, const char *s) {(void)u;(void)s;}
void ui_clear_search_if_matches(UiState *u, const char *s) {(void)u;(void)s;}
void ui_set_channel_search_text(UiState *u, const char *s) {(void)u;(void)s;}
void ui_restore_list_state(UiState *u, MediaList *l, ssize_t i, double scroll) {
    (void)i;(void)scroll;ui_set_list(u,l,false);
}
void ui_set_detail_item(UiState *u, const MediaItem *d) {
    media_item_free_fields(&u->detail); assert(media_item_copy(&u->detail,d));
}
void ui_mark_video_watched(UiState *u, const char *id) {
    ++u->watched;
    for(size_t i=0;i<u->list.count;i++)
        if(!strcmp(id,u->list.items[i].id)) u->list.items[i].watched=true;
}
void ui_refresh_watched(UiState *u) {(void)u;}
static HttpResult fetch(void) {
    assert(request);
    HttpResult r={.job_type=job_type,.request_gen=generation,.free_data=result_free};
    r.data=work(NULL,request,generation,NULL); request_free(request);request=NULL;
    return r;
}
static void finish(AppState *a) {
    HttpResult r=fetch();handle_next_job_result(a,&r);http_result_free(&r);
}
static void event(WaylandApp *w, int id) {
    memset(events,0,sizeof(events));event_index=0;events[0].event_id=id;drain_mpv_events(w);
}
static int commands;
static bool command(void *ctx, const TuiTubeConfig *cfg, const MediaItem *it, char *err, size_t cap) {
    (void)ctx;(void)cfg;(void)it;(void)err;(void)cap;
    ++commands;fail_alloc=0;return true;
}
bool http_get(CURL *c, const char *url, size_t max, HttpResponse *r) {
    (void)c;(void)url;(void)max;(void)r;assert(false);return false;
}
static void script_autoplay(const char *source, const char *target, const char *cards) {
    assert(!autoplay_expected_id);
    int n;
    if (target) {
        n=snprintf(autoplay_body,sizeof(autoplay_body),
            "{\"contents\":{\"twoColumnWatchNextResults\":{"
            "\"autoplay\":{\"autoplay\":{\"sets\":[{\"autoplayVideo\":{\"watchEndpoint\":{\"videoId\":\"%s\"}}}]}},"
            "\"secondaryResults\":{\"secondaryResults\":{\"results\":[%s]}}}}}",target,cards);
    } else {
        n=snprintf(autoplay_body,sizeof(autoplay_body),
            "{\"contents\":{\"twoColumnWatchNextResults\":{"
            "\"secondaryResults\":{\"secondaryResults\":{\"results\":[%s]}}}}}",cards);
    }
    assert(n>0 && (size_t)n<sizeof(autoplay_body));
    autoplay_expected_id=source;
}
bool http_post_json(CURL *c, const char *url, const char *body, const char *const *h,
                    size_t count, size_t max, long timeout_ms, HttpResponse *r) {
    (void)c;(void)h;(void)count;(void)max;
    assert(timeout_ms >= 1000 && timeout_ms <= 9000);
    last_timeout=timeout_ms;
    assert(autoplay_expected_id && !strcmp(url,"https://www.youtube.com/youtubei/v1/next?prettyPrint=false"));
    yyjson_doc *doc=yyjson_read(body,strlen(body),0);assert(doc);
    yyjson_val *root=yyjson_doc_get_root(doc);
    assert(yyjson_obj_size(root)==2 && yyjson_obj_get(root,"context"));
    assert(yyjson_equals_str(yyjson_obj_get(root,"videoId"),autoplay_expected_id));
    yyjson_doc_free(doc);
    ++autoplay_posts;
    if (failures_left) {
        --failures_left;
        *r=(HttpResponse){.transfer_code=transfer_failure,.status_code=http_failure};
        return transfer_failure==CURLE_OK;
    }
    *r=(HttpResponse){.status_code=200,.data=tt_strdup(autoplay_body),.len=strlen(autoplay_body)};
    assert(r->data);
    autoplay_expected_id=NULL;
    return true;
}
void http_response_free(HttpResponse *r) {free(r->data);}
void http_pool_post_progress(HttpPool *p, HttpJobType t, uint64_t g, const char *s) {
    (void)p;(void)t;(void)g;(void)s;
}
static int queue_commands[PLAYER_QUEUE_INSERT+1], queue_failure, fail_action=-1, action_ack=1;
static bool sample_queue(void *ctx, PlayerPlayback *out, bool sponsor) {
    (void)ctx; (void)sponsor; *out=queue_sample; return true;
}
static int fake_queue(void *ctx, const TuiTubeConfig *cfg, const PlayerQueueCommand *cmd) {
    (void)ctx; (void)cfg; ++queue_commands[cmd->action];
    if(queue_failure) return -1;
    if ((int)cmd->action==fail_action) {
        if (!action_ack) queue_sample.queue_result=0;
        return action_ack;
    }
    if(cmd->action!=PLAYER_QUEUE_TITLE) assert(cmd->current==queue_sample.entry);
    size_t i=0;while(i<queue_sample.queue_count && queue_sample.queue[i].id!=cmd->entry)++i;
    assert(i<queue_sample.queue_count);
    if(cmd->action==PLAYER_QUEUE_TITLE) snprintf(queue_sample.queue[i].title,512,"%s",cmd->title);
    if(cmd->action==PLAYER_QUEUE_APPEND || cmd->action==PLAYER_QUEUE_INSERT) {
        size_t at=cmd->action==PLAYER_QUEUE_APPEND ? queue_sample.queue_count : i+1;
        if(cmd->action==PLAYER_QUEUE_INSERT)
            assert(cmd->expected_count==queue_sample.queue_count && cmd->expected[i].id==cmd->current);
        assert(queue_sample.queue_count<TT_PLAYER_QUEUE_CAP);
        PlayerQueueEntry *row=&queue_sample.queue[at];
        memmove(row+1,row,(queue_sample.queue_count-at)*sizeof(*row));
        ++queue_sample.queue_count;
        *row=(PlayerQueueEntry){.id=++next_queue_id};
        assert(player_build_playback_url(cmd->item,row->url,sizeof(row->url)));
    }
    if(cmd->action==PLAYER_QUEUE_REMOVE) {
        assert(i+1==queue_sample.queue_count && cmd->entry!=queue_sample.entry);
        --queue_sample.queue_count;
    }
    return 1;
}
static void test_host_chapter_serialization(void) {
    char *keys[]={"time","title"};
    mpv_node fields[3][2]={
        {{.format=MPV_FORMAT_DOUBLE,.u.double_=0},{.format=MPV_FORMAT_STRING,.u.string="Creator"}},
        {{.format=MPV_FORMAT_DOUBLE,.u.double_=15},{.format=MPV_FORMAT_STRING,.u.string="Interior"}},
        {{.format=MPV_FORMAT_DOUBLE,.u.double_=30},{.format=MPV_FORMAT_STRING,.u.string="Content"}}};
    mpv_node_list maps[3];mpv_node values[3];
    for(size_t i=0;i<3;++i) {maps[i]=(mpv_node_list){.num=2,.values=fields[i],.keys=keys};
        values[i]=(mpv_node){.format=MPV_FORMAT_NODE_MAP,.u.list=&maps[i]};}
    mpv_node_list array={.num=3,.values=values};
    chapter_source=(mpv_node){.format=MPV_FORMAT_NODE_ARRAY,.u.list=&array};
    SponsorSegments *segments=calloc(1,sizeof(*segments)+sizeof(SponsorSegment));assert(segments);
    segments->count=1;segments->segments[0]=(SponsorSegment){.start=10,.end=20};
    WaylandApp wl={0};published_chapters=0;
    host_sponsor_markers(&wl,segments,60,entry);
    const double expected[]={0,10,15,20,30};
    assert(published_chapters==5);
    for(size_t i=0;i<5;++i)assert(published_times[i]==expected[i]);
    assert(!strcmp(published_titles[1],"SponsorBlock segment start (ttsb1)"));
    assert(!strcmp(published_titles[2],"Interior"));
    assert(!strcmp(published_titles[3],"SponsorBlock segment end (ttsb1)"));
    published_chapters=0;host_sponsor_markers(&wl,segments,60,entry+1);assert(!published_chapters);
    chapter_source=(mpv_node){0};free(segments);
}
static void test_autoplay_retry(void) {
    AutoplayRequest req={.id="first000001",.deadline=player_clock_ms()+20000};
    const struct {CURLcode code; long status; int failures, attempts; bool stop;} cases[]={
        {CURLE_OPERATION_TIMEDOUT,0,1,2,false},{CURLE_COULDNT_RESOLVE_HOST,0,1,2,false},
        {CURLE_COULDNT_CONNECT,0,1,2,false},{CURLE_SEND_ERROR,0,1,2,false},
        {CURLE_RECV_ERROR,0,1,2,false},{CURLE_GOT_NOTHING,0,1,2,false},
        {CURLE_OK,408,1,2,false},{CURLE_OK,500,1,2,false},{CURLE_OK,502,1,2,false},
        {CURLE_OK,503,1,2,false},{CURLE_OK,504,2,2,false},{CURLE_OK,429,1,1,false},
        {CURLE_OK,403,1,1,false},{CURLE_PEER_FAILED_VERIFICATION,0,1,1,false},
        {CURLE_WRITE_ERROR,0,1,1,false},{CURLE_OUT_OF_MEMORY,0,1,1,false},
        {CURLE_RECV_ERROR,429,1,1,false},{CURLE_OPERATION_TIMEDOUT,0,1,1,true}
    };
    for(size_t i=0;i<sizeof(cases)/sizeof(*cases);++i) {
        int before=autoplay_posts;
        transfer_failure=cases[i].code;http_failure=cases[i].status;
        failures_left=cases[i].failures;pool_stopping=cases[i].stop;
        script_autoplay(req.id,"second00001","");
        MediaItem *item=run_autoplay(NULL,&req,1,NULL);
        assert(autoplay_posts==before+cases[i].attempts && last_timeout==9000);
        assert((item!=NULL)==(cases[i].attempts>cases[i].failures));
        if(item) assert(!strcmp(item->id,"second00001"));
        free_autoplay_result(item);autoplay_expected_id=NULL;
    }
    pool_stopping=false;
    int before=autoplay_posts;
    req.deadline=0;assert(!run_autoplay(NULL,&req,1,NULL));
    req.deadline=player_clock_ms()+1400;assert(!run_autoplay(NULL,&req,1,NULL));
    assert(autoplay_posts==before);
    req.deadline=player_clock_ms()+4000;
    script_autoplay(req.id,NULL,"");assert(!run_autoplay(NULL,&req,1,NULL));
    assert(last_timeout<=3500 && autoplay_posts==before+1);
    script_autoplay(req.id,NULL,"");strcpy(autoplay_body,"{");
    assert(!run_autoplay(NULL,&req,1,NULL) && autoplay_posts==before+2);
}
static void finish_title(AppState *a) {
    assert(title_request);
    title_result.data=title_work(NULL,title_request,title_result.request_gen,NULL);
    title_free(title_request);title_request=NULL;
    handle_autoplay_title_result(a,&title_result);http_result_free(&title_result);
}
static AppPlayback *queue_setup(AppState *a, UiState *ui) {
    *a=(AppState){.ui=ui};a->cfg.autoplay=true;
    a->host.sample=sample_queue;a->host.queue=fake_queue;
    MediaItem item={.kind=ITEM_VIDEO,.title="Initial"};strcpy(item.id,"first000001");
    AppPlayback *p=calloc(1,sizeof(*p));assert(p);assert(media_item_copy(&p->current,&item));
    a->playback=p;p->session=1;p->entry=1;p->deadline=player_clock_ms()+20000;
    p->sponsor_mode=SPONSORBLOCK_OFF;
    queue_sample=(PlayerPlayback){.entry=1,.loaded=true,.single=true,.loops_off=true,
        .queue_valid=true,.queue_count=1,.version_known=true,.version_supported=true,.queue_result=1};
    strcpy(queue_sample.keep_open,"yes");strcpy(queue_sample.queue[0].title,"Initial");
    queue_sample.queue[0].id=1;assert(player_build_playback_url(&item,queue_sample.path,sizeof(queue_sample.path)));
    strcpy(queue_sample.queue[0].url,queue_sample.path);
    memset(queue_commands,0,sizeof(queue_commands));queue_failure=0;
    next_queue_id=101;
    return p;
}
static void discard_autoplay(void) {
    if(request){request_free(request);request=NULL;}
}
static void queue_successor(AppState *a, AppPlayback *p, const char *id) {
    discard_autoplay();
    MediaItem item={.kind=ITEM_VIDEO,.title="Queued title"};snprintf(item.id,sizeof(item.id),"%s",id);
    HttpResult r={.request_gen=p->generation,.data=&item};
    handle_autoplay_result(a,&r);
}
static void queue_select(size_t index) {
    queue_sample.entry=queue_sample.queue[index].id;
    strcpy(queue_sample.path,queue_sample.queue[index].url);
}
static void queue_ticks(AppState *a, int n) {
    bool restore;
    while(n--) assert(playback_tick(a,a->playback,&restore));
}

static void test_manual_queue(void) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);
    MediaItem b={.kind=ITEM_VIDEO,.id="second00001",.title="Second"};
    MediaItem c={.kind=ITEM_VIDEO,.id="third000001",.title="Third"};
    char directory[4096];regression_temp_dir(directory,sizeof(directory));
    snprintf(a.cfg.config_dir,sizeof(a.cfg.config_dir),"%s",directory);a.cfg.save_history=true;
    a.cfg.autoplay=false;queue_sample.paused=true;queue_ticks(&a,1);
    assert(!queue_commands[PLAYER_QUEUE_TITLE]);
    AppPlayback other={.session=2,.entry=99,.next=p};a.playback=&other;
    p->capability_deadline=1;
    cb_play_next(&a,1,1,&b);assert(p->manual.title!=b.title);
    assert(!other.manual_entry && !a.follow_session);a.playback=p;
    cb_play_next(&a,1,1,&c);assert(!strcmp(last_status,"Play Next is busy"));
    queue_ticks(&a,4);assert(!strcmp(last_status,"Playing next: Second"));
    cb_play_next(&a,1,1,&c);queue_ticks(&a,1);
    p->queue_ack=0;queue_sample.queue_result=-1;queue_ticks(&a,2);
    assert(p->retained_count==3 && !strcmp(p->visited[1],c.id) && !strcmp(p->visited[2],b.id));
    assert(!strcmp(queue_sample.queue[1].title,c.title) && !strcmp(queue_sample.queue[2].title,b.title));
    assert(!ui.watched && queue_sample.paused && !request && !p->keep_open[0]);
    cb_play_next(&a,1,1,&b);queue_ticks(&a,1);assert(!strcmp(last_status,"Already in queue"));
    cb_play_next(&a,1,1,&c);queue_ticks(&a,1);assert(queue_commands[PLAYER_QUEUE_INSERT]==2);
    queue_select(1);queue_ticks(&a,1);assert(!strcmp(ui.playing,c.id) && ui.watched==1);
    cb_play_next(&a,1,p->entry,&p->retained[0]);queue_ticks(&a,3);
    assert(p->retained_ids[0]!=p->retained_ids[2] && !strcmp(p->visited[0],p->visited[2]));
    queue_select(0);queue_ticks(&a,1);
    MediaItem d={.kind=ITEM_VIDEO,.id="fourth00001"};
    cb_play_next(&a,1,1,&d);queue_ticks(&a,3);
    assert(!strcmp(p->visited[1],d.id) && !strcmp(p->visited[2],c.id));
    p->forward_count=40;d.id[0]='x';cb_play_next(&a,1,1,&d);queue_ticks(&a,1);
    assert(strstr(last_status,"full") && !queue_commands[PLAYER_QUEUE_REMOVE]);
    playback_remove(&a,&a.playback,false);
    history_free(&a.history);history_store_close(a.history_store);regression_remove_dir(directory);

    for(int mode=0;mode<9;++mode) {
        p=queue_setup(&a,&ui);a.cfg.autoplay=false;cb_play_next(&a,1,1,&b);
        if(mode==0) queue_sample.loops_off=false;
        if(mode==1) queue_sample.version_supported=false;
        if(mode==2) p->manual_deadline=0;
        if(mode==3) queue_sample.eof=true;
        if(mode==4) {fail_action=PLAYER_QUEUE_INSERT;action_ack=-1;}
        queue_ticks(&a,2);fail_action=-1;
        if(mode==5) queue_sample.queue[1].id=1;
        if(mode==6) strcpy(queue_sample.queue[1].url,"foreign");
        if(mode==7) {
            queue_select(1);queue_sample.loaded=false;
            strcpy(a.player_label,"mpv");a.cfg.mpv_auto_import=true;
            app_host_file_loaded(&a,queue_sample.entry,queue_sample.path);
            assert(!request && a.owned_entry==queue_sample.entry);
        }
        if(mode==8) {playback_remove(&a,&a.playback,false);continue;}
        bool restore;
        assert(playback_tick(&a,p,&restore)==(mode!=5 && mode!=6));
        if(mode==7) {
            assert(p->entry==1);queue_sample.loaded=true;queue_ticks(&a,2);assert(p->entry!=1);
        }
        assert(queue_commands[PLAYER_QUEUE_INSERT]==(mode>=4));
        playback_remove(&a,&a.playback,false);
    }
    for(int mode=0;mode<4;++mode) {
        p=queue_setup(&a,&ui);queue_ticks(&a,2);
        uint64_t gen=p->generation;
        if(mode) {queue_successor(&a,p,b.id);queue_ticks(&a,mode==1 ? 1 : 3);}
        else discard_autoplay();
        cb_play_next(&a,1,1,mode==2 ? &b : &c);
        handle_autoplay_result(&a,&(HttpResult){.request_gen=gen,.data=&b});
        if(mode==1) a.cfg.autoplay=false;
        queue_ticks(&a,7);a.cfg.autoplay=false;queue_ticks(&a,2);
        assert(p->retained_count==2 && !p->automatic_tail && !request);
        assert(!strcmp(p->visited[1],mode==2 ? b.id : c.id));
        assert(queue_commands[PLAYER_QUEUE_REMOVE]==(mode==1 || mode==3));
        a.cfg.autoplay=true;queue_select(1);queue_ticks(&a,1);assert(p->pending);
        discard_autoplay();playback_remove(&a,&a.playback,false);
    }
}

static void test_queue_loading_transition(void) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
    p->playback_osd=true;
    p->feedback=(PlayerFeedback){.phase=FEEDBACK_LOADED,.entry=1};
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
    queue_successor(&a,p,"second00001");assert(playback_tick(&a,p,&restore));
    /* The append is pending while mpv unloads the old file. */
    queue_sample.loaded=false;queue_sample.entry=0;queue_sample.path[0]=0;
    --queue_sample.queue_count;
    assert(playback_tick(&a,p,&restore));assert(!ui.playing[0]);
    ++queue_sample.queue_count;
    assert(playback_tick(&a,p,&restore));assert(p->retained_count==2);
    assert(playback_tick(&a,p,&restore));assert(!p->extension_stopped);
    assert(p->feedback.phase==FEEDBACK_LOADED);
    queue_select(1);player_feedback_start(&p->feedback,queue_sample.entry,player_clock_ms());
    assert(playback_tick(&a,p,&restore) && p->feedback.validated && p->feedback.phase==FEEDBACK_PENDING);
    queue_select(1);queue_sample.loaded=true;
    assert(playback_tick(&a,p,&restore));
    assert(p->feedback.phase==FEEDBACK_LOADED);
    assert(!strcmp(ui.playing,"second00001") && p->pending);
    queue_successor(&a,p,"third000001");
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
    assert(playback_tick(&a,p,&restore));assert(p->retained_count==3);
    /* The path can switch before the playing-entry property catches up. */
    queue_sample.loaded=false;strcpy(queue_sample.path,queue_sample.queue[2].url);
    assert(playback_tick(&a,p,&restore));assert(!ui.playing[0]);
    queue_select(2);queue_sample.loaded=true;
    assert(playback_tick(&a,p,&restore));assert(!strcmp(ui.playing,"third000001"));
    discard_autoplay();
    queue_sample.loaded=false;queue_sample.queue[0].id=999;
    assert(!playback_tick(&a,p,&restore) && !restore);
    playback_remove(&a,&a.playback,false);
}
static void test_host_title_during_advance(void) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);
    WaylandApp wl={0};
    queue_sample.queue_count=2;queue_sample.queue[1].id=2;queue_sample.entry=2;
    host_queue_properties=true;
    PlayerQueueCommand cmd={PLAYER_QUEUE_TITLE,1,2,NULL,"Second",NULL,0};
    assert(host_queue(&wl,&a.cfg,&cmd)==1);
    assert(!strcmp(queue_sample.queue[1].title,"Second"));
    queue_sample.queue[1].id=3;
    assert(host_queue(&wl,&a.cfg,&cmd)==-1);
    queue_sample.queue[1].id=2;queue_sample.queue[0].id=4;
    assert(host_queue(&wl,&a.cfg,&cmd)==-1);
    host_queue_properties=false;
    assert(p==a.playback);playback_remove(&a,&a.playback,false);
}
static void test_queue_modes(void) {
    for(int mode=0;mode<4;++mode) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        if(mode==0) queue_sample.version_supported=false;
        if(mode==1) {queue_sample.version_known=false;queue_sample.version_supported=false;p->capability_deadline=1;}
        if(mode==2) queue_failure=1;
        if(mode==3) {
            assert(playback_tick(&a,p,&restore));p->queue_ack=0;
            queue_sample.queue_result=0;p->capability_deadline=1;
        }
        assert(playback_tick(&a,p,&restore));
        assert(p->mode==PLAYER_MODE_FALLBACK);
        assert(!queue_commands[PLAYER_QUEUE_APPEND]);
        if(mode<2) assert(!queue_commands[PLAYER_QUEUE_TITLE]);
        discard_autoplay();playback_remove(&a,&a.playback,false);
    }
    queue_failure=0;
}
static void test_queue_bounds_and_navigation(void) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
    MediaItem browsing={.kind=ITEM_VIDEO,.id="browse00001",.title="Browsing detail"};
    assert(media_list_append_copy(&ui.list,&browsing));assert(media_item_copy(&ui.detail,&browsing));
    NavEntry back={.list=ui.list,.selected_idx=0,.scroll_y=125,.query="Browse query"};
    assert(nav_stack_push(&a.nav_stack,&back));
    NavStack saved_nav=a.nav_stack;
    MediaItem *saved_list=ui.list.items;char *saved_detail=ui.detail.title;
    char directory[4096];regression_temp_dir(directory,sizeof(directory));
    snprintf(a.cfg.config_dir,sizeof(a.cfg.config_dir),"%s",directory);a.cfg.save_history=true;
    snprintf(a.cfg.cache_dir,sizeof(a.cfg.cache_dir),"%s",directory);
#ifdef _WIN32
    snprintf(p->target.endpoint,sizeof(p->target.endpoint),"%s","\\\\.\\pipe\\tuitube-0123456789abcdef0123456789abcdef");
#else
    snprintf(p->target.endpoint,sizeof(p->target.endpoint),"%s","@tuitube-0123456789abcdef0123456789abcdef");
#endif
    snprintf(p->target.marker,sizeof(p->target.marker),"%s","0123456789abcdef0123456789abcdef");
    p->target.reusable=true;
    assert(player_reuse_state_write_for_test(&a.cfg,p->target.endpoint,p->target.marker,"mpv",0));
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
    for(unsigned i=1;i<TT_PLAYER_QUEUE_CAP;++i) {
        char id[12];snprintf(id,sizeof(id),"queue%06u",i);queue_successor(&a,p,id);
        assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
        assert(playback_tick(&a,p,&restore));
        assert(p->retained_count==i+1 && queue_sample.queue_count==i+1);
        int append=queue_commands[PLAYER_QUEUE_APPEND];
        int watched=ui.watched;
        assert(playback_tick(&a,p,&restore));assert(queue_commands[PLAYER_QUEUE_APPEND]==append);
        assert(ui.watched==watched); /* Prefetch and repeated polls are not watches. */
        queue_select(i);assert(playback_tick(&a,p,&restore));
        assert(ui.watched==watched+1);
    }
    assert(p->forward_count==40 && p->target.load_count==40 && !p->pending && !request);
    int before=submissions;
    const size_t indices[]={1,2,1,2,0,40};
    for(size_t i=0;i<sizeof(indices)/sizeof(*indices);++i) {
        queue_select(indices[i]);assert(playback_tick(&a,p,&restore));
        assert(!strcmp(p->current.id,p->retained[indices[i]].id));
        assert(!memcmp(&a.nav_stack,&saved_nav,sizeof(saved_nav)));
        assert(ui.list.items==saved_list && ui.detail.title==saved_detail);
        assert(!strcmp(ui.detail.id,"browse00001") && !strcmp(ui.detail.title,"Browsing detail"));
    }
    assert(submissions==before && queue_commands[PLAYER_QUEUE_APPEND]==40 && p->target.load_count==40);
    assert(ui.watched==46); /* Forty forward transitions plus six retained replays. */
    playback_remove(&a,&a.playback,false);
    assert(!ui.playing[0]);history_free(&a.history);history_store_close(a.history_store);
    nav_stack_free(&a.nav_stack);media_list_free(&ui.list);media_item_free_fields(&ui.detail);
    char state_path[4096];assert(player_state_path_for(&a.cfg,state_path,sizeof(state_path)));
    assert(!unlink(state_path));
    regression_remove_dir(directory);
}
static bool fallback_advance(void *ctx, const TuiTubeConfig *cfg, const MediaItem *item,
                             char *error, size_t cap) {
    (void)ctx;(void)cfg;(void)error;(void)cap;
    assert(!strcmp(item->id,"second00001"));++commands;return true;
}
static void test_fallback_confirmation(void) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
    queue_sample.version_supported=false;a.host.advance=fallback_advance;
    assert(playback_tick(&a,p,&restore));assert(p->mode==PLAYER_MODE_FALLBACK);
    assert(!strcmp(ui.playing,"first000001"));queue_successor(&a,p,"second00001");
    queue_sample.eof=true;int before=commands;
    assert(playback_tick(&a,p,&restore));assert(commands==before+1 && !p->entry);
    assert(playback_tick(&a,p,&restore));assert(!ui.playing[0]);
    queue_sample.entry=2;queue_sample.eof=false;
    assert(player_build_playback_url(&p->current,queue_sample.path,sizeof(queue_sample.path)));
    assert(playback_tick(&a,p,&restore));assert(!strcmp(ui.playing,"second00001"));
    assert(!queue_commands[PLAYER_QUEUE_APPEND] && !queue_commands[PLAYER_QUEUE_TITLE]);
    discard_autoplay();playback_remove(&a,&a.playback,false);commands=0;
}
static void test_queue_toggles_and_failures(void) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
    queue_successor(&a,p,"second00001");
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
    a.cfg.autoplay=false;assert(playback_tick(&a,p,&restore));
    assert(queue_commands[PLAYER_QUEUE_REMOVE]==1);assert(playback_tick(&a,p,&restore));
    assert(p->retained_count==1);
    a.cfg.autoplay=true;assert(playback_tick(&a,p,&restore));
    queue_successor(&a,p,"second00001");assert(p->successor.id[0]);
    assert(playback_tick(&a,p,&restore));queue_failure=1;
    assert(playback_tick(&a,p,&restore));assert(!p->extension_stopped && p->retained_count==2);
    queue_select(1);assert(playback_tick(&a,p,&restore));
    assert(!strcmp(p->current.id,"second00001") && p->pending);
    discard_autoplay();
    queue_select(0);assert(playback_tick(&a,p,&restore));
    playback_remove(&a,&a.playback,false);queue_failure=0;
    p=queue_setup(&a,&ui);assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
    queue_successor(&a,p,"second00001");queue_sample.loops_off=false;
    assert(playback_tick(&a,p,&restore));assert(p->extension_stopped && !queue_commands[PLAYER_QUEUE_APPEND]);
    playback_remove(&a,&a.playback,false);
}
static void test_title_failures(void) {
    for(int failure=0;failure<5;++failure) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        assert(playback_tick(&a,p,&restore) && playback_tick(&a,p,&restore));
        queue_successor(&a,p,"second00001");assert(playback_tick(&a,p,&restore));
        int sent=submissions;
        fail_action=PLAYER_QUEUE_TITLE;action_ack=failure==0 ? -1 : failure==3 ? 1 : 0;
        assert(playback_tick(&a,p,&restore));fail_action=-1;
        if(failure==2) p->mutation_deadline=0;
        if(failure==1 || failure==4) queue_sample.queue_result=-1;
        queue_sample.loaded=false;
        assert(playback_tick(&a,p,&restore) && !request && !p->queue_stage);
        assert(p->compatibility_noticed && !p->extension_stopped);
        queue_select(1);queue_sample.loaded=true;
        if(failure==4) {
            queue_sample.queue[0].id=99;assert(!playback_tick(&a,p,&restore) && !restore && !request);
        } else {
            assert(playback_tick(&a,p,&restore) && playback_tick(&a,p,&restore));
            assert(p->pending && submissions==sent+1 && !strcmp(ui.playing,"second00001"));
            discard_autoplay();
        }
        assert(queue_commands[PLAYER_QUEUE_TITLE]==2 && queue_commands[PLAYER_QUEUE_APPEND]==1);
        playback_remove(&a,&a.playback,false);
    }
}
static void test_late_next(void) {
    enum { LOADED, LOADING, SOURCE, WRONG_ENTRY, WRONG_PATH, EDITED, OFF, UNRESOLVED };
    for(int failure=0;failure<3;++failure) for(int mode=LOADED;mode<=UNRESOLVED;++mode) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        char directory[4096];regression_temp_dir(directory,sizeof(directory));
        snprintf(a.cfg.config_dir,sizeof(a.cfg.config_dir),"%s",directory);a.cfg.save_history=true;
        assert(playback_tick(&a,p,&restore) && playback_tick(&a,p,&restore));
        queue_successor(&a,p,"second00001");
        for(int i=0;i<3;++i) assert(playback_tick(&a,p,&restore));
        int sent=submissions;
        queue_sample.eof=true;fail_action=PLAYER_QUEUE_NEXT;action_ack=failure==0 ? -1 : 0;
        assert(playback_tick(&a,p,&restore) && p->queue_stage==5);fail_action=-1;
        assert(p->late_advance_entry==1 && p->late_successor==queue_sample.queue[1].id);
        if(failure==1) queue_sample.queue_result=-1;
        if(mode==LOADING || mode==UNRESOLVED) {
            queue_sample.loaded=false;queue_sample.entry=0;
            assert(playback_tick(&a,p,&restore) && p->queue_stage==5 && !request && !ui.watched);
            queue_sample.queue_result=0;
        }
        if(failure==2 || mode==UNRESOLVED) p->mutation_deadline=0;
        if(mode!=SOURCE && mode!=UNRESOLVED) {
            queue_select(1);queue_sample.loaded=true;queue_sample.eof=false;
        }
        if(mode==WRONG_ENTRY) queue_sample.entry=777;
        if(mode==WRONG_PATH) strcpy(queue_sample.path,"foreign");
        if(mode==EDITED) strcpy(queue_sample.queue[0].url,"foreign");
        if(mode==OFF) a.cfg.autoplay=false;
        if(mode==WRONG_ENTRY || mode==WRONG_PATH || mode==EDITED) {
            assert(!playback_tick(&a,p,&restore) && !restore && !ui.watched && !request);
        } else {
            assert(playback_tick(&a,p,&restore) && playback_tick(&a,p,&restore));
            bool recovered=mode==LOADED || mode==LOADING;
            assert(!p->late_successor && p->pending==recovered && submissions==sent+recovered);
            assert(ui.watched==(recovered || mode==OFF));
            if(recovered) assert(!strcmp(ui.playing,"second00001") && !p->extension_stopped);
            else assert(!request && p->extension_stopped);
        }
        assert(queue_commands[PLAYER_QUEUE_NEXT]==1 && queue_commands[PLAYER_QUEUE_APPEND]==1);
        assert(p->forward_count==1 && p->visited_count==2);
        discard_autoplay();playback_remove(&a,&a.playback,false);
        history_free(&a.history);history_store_close(a.history_store);regression_remove_dir(directory);
    }
}
static void test_owned_queue(void) {
    memset(queue_commands,0,sizeof(queue_commands));
    UiState ui={0};AppState a={.ui=&ui};
    a.cfg.autoplay=true;a.host.sample=sample_queue;a.host.queue=fake_queue;
    MediaItem item={.kind=ITEM_VIDEO,.title="Initial"};strcpy(item.id,"first000001");
    AppPlayback *p=calloc(1,sizeof(*p));assert(p);assert(media_item_copy(&p->current,&item));
    a.playback=p;p->session=1;p->entry=1;p->deadline=player_clock_ms()+20000;
    p->sponsor_mode=SPONSORBLOCK_OFF;
    queue_sample=(PlayerPlayback){.entry=1,.loaded=true,.single=true,.loops_off=true,
        .queue_valid=true,.queue_count=1,.version_known=true,.version_supported=true,.queue_result=1};
    strcpy(queue_sample.keep_open,"yes");strcpy(queue_sample.queue[0].title,"Initial");
    queue_sample.queue[0].id=1;assert(player_build_playback_url(&item,queue_sample.path,sizeof(queue_sample.path)));
    strcpy(queue_sample.queue[0].url,queue_sample.path);
    bool restore=false;
    assert(playback_tick(&a,p,&restore));assert(p->queue_stage==1);
    assert(playback_tick(&a,p,&restore));assert(p->mode==PLAYER_MODE_QUEUE && p->pending);
    assert(request && job_type==JOB_AUTOPLAY);request_free(request);request=NULL;
    p->pending=false;strcpy(p->successor.id,"second00001");p->successor.kind=ITEM_VIDEO;
    p->successor.title=tt_strdup("Second");
    assert(playback_tick(&a,p,&restore));assert(queue_commands[PLAYER_QUEUE_APPEND]==1);
    assert(playback_tick(&a,p,&restore));assert(p->retained_count==2);
    assert(!strcmp(queue_sample.queue[1].title,"Second"));
    assert(playback_tick(&a,p,&restore));assert(queue_commands[PLAYER_QUEUE_APPEND]==1);
    queue_sample.entry=queue_sample.queue[1].id;strcpy(queue_sample.path,queue_sample.queue[1].url);
    a.cfg.autoplay=false;
    assert(playback_tick(&a,p,&restore));assert(!strcmp(p->current.id,"second00001"));
    queue_sample.entry=1;strcpy(queue_sample.path,queue_sample.queue[0].url);
    assert(playback_tick(&a,p,&restore));assert(!strcmp(p->current.id,"first000001"));
    assert(!queue_commands[PLAYER_QUEUE_REMOVE]);
    queue_sample.queue[0].id=999;assert(!playback_tick(&a,p,&restore) && !restore);
    playback_remove(&a,&a.playback,false);
    memset(queue_commands,0,sizeof(queue_commands));
}

static void follow_test_cleanup(AppState *a, UiState *ui) {
    discard_autoplay();
    while(a->playback) playback_remove(a,&a->playback,false);
    media_list_free(&ui->list);media_item_free_fields(&ui->detail);
    nav_stack_free(&a->nav_stack);free(a->last_heading);free(a->last_next_video_id);
}

static void test_follow_presentation(void) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);
    a.cfg.autoplay=false;p->mode=PLAYER_MODE_QUEUE;
    p->retained_count=3;
    const char *ids[]={"first000001","second00001","third000001"};
    for(size_t i=0;i<3;++i) {
        MediaItem it={.kind=ITEM_VIDEO,.title="Confirmed"};strcpy(it.id,ids[i]);
        assert(media_item_copy(&p->retained[i],&it));p->retained_ids[i]=(long long)i+1;
        queue_sample.queue[i].id=(long long)i+1;
        assert(player_build_playback_url(&it,queue_sample.queue[i].url,512));
    }
    queue_sample.queue_count=3;
    MediaItem browse={.kind=ITEM_VIDEO,.id="browse00001",.title="Browsing"};
    assert(media_list_append_copy(&ui.list,&browse));a.has_view=true;a.view_mode=MODE_SEARCH;
    int transport=commands, watches=ui.watched;
    cb_now_playing(&a,999);assert(!request && a.view_mode==MODE_SEARCH);
    cb_now_playing(&a,1);assert(request && a.follow_session==1 && ui.list.count==1);
    assert(nav_stack_can_pop(&a.nav_stack) && !strcmp(ui.list.items[0].id,ids[0]));
    size_t nav_count=a.nav_stack.count;
    int submitted=submissions;cb_now_playing(&a,1);assert(submissions==submitted);
    HttpResult first=fetch();
    queue_select(1);assert(queue_confirm_current(&a,p,&queue_sample,1));
    assert(!strcmp(ui.list.items[0].id,ids[1]));HttpResult second=fetch();
    queue_select(2);assert(queue_confirm_current(&a,p,&queue_sample,2));
    assert(!strcmp(ui.list.items[0].id,ids[2]));
    handle_next_job_result(&a,&first);http_result_free(&first);
    ((NextJobRes *)second.data)->ok=false;handle_next_job_result(&a,&second);
    http_result_free(&second);assert(ui.busy);
    finish(&a);assert(!ui.busy && !strcmp(ui.list.items[0].id,ids[2]));
    submitted=submissions;assert(queue_confirm_current(&a,p,&queue_sample,2));
    assert(submissions==submitted && a.nav_stack.count==nav_count);
    assert(commands==transport && ui.watched==watches && !a.history_store);
    /* Retained Previous/replay follow identically with autoplay enabled. */
    a.cfg.autoplay=true;
    queue_select(0);assert(queue_confirm_current(&a,p,&queue_sample,0));finish(&a);
    queue_select(2);assert(queue_confirm_current(&a,p,&queue_sample,2));finish(&a);
    a.cfg.autoplay=false;
    /* An unrelated session's transition cannot retarget this view. */
    AppPlayback other={.session=2,.entry=9,.current={.id="other000001"}};
    follow_confirm(&a,&other);assert(!request && a.follow_session==1);
    /* Loading gaps cannot accept metadata, even if the entry has not changed yet. */
    cb_retry(&a);HttpResult gap=fetch();queue_sample.loaded=false;
    handle_next_job_result(&a,&gap);assert(!ui.busy && !a.follow_pending);http_result_free(&gap);
    queue_sample.loaded=true;follow_confirm(&a,p);assert(request);metadata_error=1;finish(&a);metadata_error=0;
    assert(!ui.busy && ui.errors && ui.list.count==1 && !strcmp(ui.list.items[0].id,ids[2]));
    cb_retry(&a);HttpResult stale=fetch();cb_browse(&a);
    assert(!a.follow_session && !ui.busy);
    ui.busy=true;int errors=ui.errors;handle_next_job_result(&a,&stale);http_result_free(&stale);
    HttpResult null={.job_type=JOB_NEXT,.request_gen=stale.request_gen};handle_next_job_result(&a,&null);
    assert(ui.busy && ui.errors==errors);ui.busy=false;
    /* Retry and navigation never issue transport/history commands. */
    cb_now_playing(&a,1);finish(&a);
    cb_navigate_back(&a);assert(!a.follow_session && a.view_mode==MODE_SEARCH);
    assert(!strcmp(ui.list.items[0].id,"browse00001") && commands==transport && ui.watched==watches);
    discard_autoplay();
    /* Even an unavailable Feed destination suspends the pending presentation. */
    cb_now_playing(&a,1);HttpResult feed_stale=fetch();cb_show_feed(&a);
    assert(!a.follow_session && !ui.busy);
    handle_next_job_result(&a,&feed_stale);http_result_free(&feed_stale);
    /* A loaded route binds without refetching; matching windows are ambiguous. */
    AppPlayback twin={.session=2,.entry=p->entry,.mode=PLAYER_MODE_FALLBACK};
    assert(media_item_copy(&twin.current,&p->current));p->next=&twin;
    submitted=submissions;follow_bind_route(&a);assert(!a.follow_session);
    p->next=NULL;media_item_free_fields(&twin.current);
    follow_bind_route(&a);assert(a.follow_session==1 && submissions==submitted);
    cb_browse(&a);
    /* Allocation and submission failures preserve the coherent old page. */
    for(int i=0;i<5;++i) {
        MediaItem *old=ui.list.items;fail_alloc=i;cb_now_playing(&a,1);fail_alloc=-1;
        assert(!request && ui.list.items==old && !ui.busy);cb_browse(&a);
    }
    reject=1;MediaItem *old=ui.list.items;cb_now_playing(&a,1);reject=0;
    assert(!request && old==ui.list.items);cb_retry(&a);assert(request);finish(&a);
    cb_retry(&a);HttpResult removed=fetch();playback_remove(&a,&a.playback,false);
    assert(!a.follow_session && !ui.busy);handle_next_job_result(&a,&removed);
    http_result_free(&removed);assert(!ui.busy);
    follow_test_cleanup(&a,&ui);
}

static void test_follow_fallback(void) {
    for(int autoplay=0;autoplay<2;++autoplay) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        p->mode=PLAYER_MODE_FALLBACK;a.cfg.autoplay=autoplay!=0;
        /* Keep autoplay's independent request pending: this harness captures one job at a time. */
        p->generation=1;p->pending=true;
        a.follow_session=p->session;
        assert(playback_tick(&a,p,&restore));assert(request && job_type==JOB_NEXT);
        finish(&a);
        int submitted=submissions;assert(playback_tick(&a,p,&restore));
        assert(submissions==submitted);
        /* Simulate a submitted replacement; only its later loaded confirmation presents it. */
        discard_autoplay();p->entry=0;p->previous_entry=1;
        media_item_free_fields(&p->current);
        p->current=(MediaItem){.kind=ITEM_VIDEO,.id="second00001"};
        queue_sample.loaded=false;
        assert(playback_tick(&a,p,&restore) && !request);
        queue_sample.loaded=true;queue_sample.entry=2;
        assert(player_build_playback_url(&p->current,queue_sample.path,sizeof(queue_sample.path)));
        assert(playback_tick(&a,p,&restore));assert(request && job_type==JOB_NEXT);finish(&a);
        assert(!strcmp(ui.list.items[0].id,"second00001"));
        follow_test_cleanup(&a,&ui);
    }
}

static PlayerTarget observer_test_target(void) {
    PlayerTarget target={.marker="0123456789abcdef0123456789abcdef"};
#ifdef _WIN32
    strcpy(target.endpoint,"\\\\.\\pipe\\tuitube-0123456789abcdef0123456789abcdef");
#else
    strcpy(target.endpoint,"@tuitube-0123456789abcdef0123456789abcdef");
#endif
    return target;
}
static int result_destroys;
static void counted_next(void *data) { ++result_destroys; free_next_res(data); }
static void deferred_result(AppState *a, bool null) {
    HttpResult r=fetch();
    if (null) { http_result_free(&r); r=(HttpResult){.job_type=JOB_NEXT,.request_gen=a->follow_list_gen}; }
    else r.free_data=counted_next;
    int calls=poll_calls;
    handle_next_job_result(a,&r);
    assert(!r.data && a->follow_result_present && poll_calls==calls);
    http_result_free(&r); /* Same lifetime as the production dispatcher. */
}
static void test_pending_follow(void) {
    UiState ui={0}; AppState a; AppPlayback *p=queue_setup(&a,&ui); bool restore;
    a.cfg.autoplay=false;p->mode=PLAYER_MODE_FALLBACK;
    PlayerTarget target=observer_test_target(); p->target=target;p->observer=player_observer_create(&target);assert(p->observer);
    poll_wait=2;poll_result=1;poll_calls=0;
    int statuses=ui.statuses;
    cb_now_playing(&a,1);assert(!request && poll_calls==0 && ui.statuses==statuses);
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));assert(!request);
    assert(playback_tick(&a,p,&restore));assert(request && a.follow_session==1);
    int sent=submissions, destroyed=result_destroys;
    deferred_result(&a,false);poll_wait=2;
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));assert(ui.busy);
    assert(playback_tick(&a,p,&restore));assert(!ui.busy && result_destroys==destroyed+1);
    assert(submissions==sent);
    cb_retry(&a);assert(playback_tick(&a,p,&restore));deferred_result(&a,false);
    cb_now_playing(&a,1);assert(playback_tick(&a,p,&restore));assert(request);
    deferred_result(&a,false);assert(playback_tick(&a,p,&restore));assert(!ui.busy);
    sent=submissions;
    cb_now_playing(&a,1);cb_now_playing(&a,1);
    assert(playback_tick(&a,p,&restore));assert(submissions==sent && !request);
    cb_retry(&a);assert(playback_tick(&a,p,&restore));
    metadata_error=1;deferred_result(&a,false);metadata_error=0;
    assert(ui.busy);assert(playback_tick(&a,p,&restore));assert(!ui.busy && ui.errors);
    cb_retry(&a);assert(playback_tick(&a,p,&restore));deferred_result(&a,false);
    destroyed=result_destroys;
    /* A loaded replacement supersedes the retained A response exactly once. */
    media_item_free_fields(&p->current);
    p->current=(MediaItem){.kind=ITEM_VIDEO,.id="second00001"};p->entry=0;
    queue_sample.entry=2;assert(player_build_playback_url(&p->current,queue_sample.path,sizeof(queue_sample.path)));
    cb_retry(&a);assert(result_destroys==destroyed+1);
    assert(playback_tick(&a,p,&restore));assert(request && !strcmp(((NextJobReq *)request)->video_id,"second00001"));
    deferred_result(&a,false);assert(playback_tick(&a,p,&restore));assert(!ui.busy);
    cb_retry(&a);assert(!request);assert(playback_tick(&a,p,&restore));assert(request);
    deferred_result(&a,true);assert(ui.busy);assert(playback_tick(&a,p,&restore));assert(!ui.busy && ui.errors);
    cb_retry(&a);assert(playback_tick(&a,p,&restore));deferred_result(&a,false);
    destroyed=result_destroys; cb_retry(&a);assert(result_destroys==destroyed+1);
    assert(playback_tick(&a,p,&restore));deferred_result(&a,false);
    destroyed=result_destroys;cb_browse(&a);assert(result_destroys==destroyed+1);
    cb_now_playing(&a,1);cb_browse(&a);assert(playback_tick(&a,p,&restore));assert(!request && !a.follow_session);
    cb_now_playing(&a,1);assert(playback_tick(&a,p,&restore));deferred_result(&a,false);
    queue_sample.loaded=false;assert(playback_tick(&a,p,&restore));assert(!ui.busy && !a.follow_pending);
    queue_sample.loaded=true;assert(playback_tick(&a,p,&restore));deferred_result(&a,false);
    destroyed=result_destroys;playback_remove(&a,&a.playback,false);assert(result_destroys==destroyed+1);
    follow_test_cleanup(&a,&ui);
}
static void test_pending_shutdown_and_disconnect(void) {
    for(int failure=0;failure<3;++failure) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        a.cfg.autoplay=false;p->mode=PLAYER_MODE_FALLBACK;
        p->target=observer_test_target();p->observer=player_observer_create(&p->target);assert(p->observer);
        cb_now_playing(&a,1);assert(playback_tick(&a,p,&restore));deferred_result(&a,false);
        int destroyed=result_destroys;
        if(failure==0) app_destroy(&a);
        else {
            if(failure==1) poll_result=-1;
            else strcpy(queue_sample.path,"foreign");
            assert(!app_poll_playback(&a));assert(!a.playback && !ui.busy);
            poll_result=1;follow_test_cleanup(&a,&ui);
        }
        assert(result_destroys==destroyed+1);
    }
}
static void test_pending_routes(void) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
    a.cfg.autoplay=false;p->mode=PLAYER_MODE_FALLBACK;
    a.view_mode=MODE_VIDEO;a.last_next_video_id=tt_strdup(p->current.id);
    assert(media_item_copy(&ui.detail,&p->current));
    PlayerTarget target=observer_test_target();p->target=target;p->observer=player_observer_create(&target);assert(p->observer);
    AppPlayback *t=calloc(1,sizeof(*t));assert(t);t->session=2;t->entry=1;
    t->mode=PLAYER_MODE_FALLBACK;t->target=target;t->observer=player_observer_create(&target);assert(t->observer);
    assert(media_item_copy(&t->current,&p->current));p->next=t;
    follow_bind_route(&a);assert(!a.follow_session);
    assert(playback_tick(&a,p,&restore));follow_finish_round(&a);assert(!a.follow_session);
    assert(playback_tick(&a,t,&restore));follow_finish_round(&a);assert(!a.follow_session && !request);
    follow_bind_route(&a);assert(playback_tick(&a,p,&restore));
    queue_sample.loaded=false;assert(playback_tick(&a,t,&restore));follow_finish_round(&a);
    assert(a.follow_session==1 && !request);queue_sample.loaded=true;cb_browse(&a);
    follow_bind_route(&a);cb_browse(&a);assert(!a.follow_round_active);
    follow_bind_route(&a);assert(playback_tick(&a,p,&restore));
    playback_remove(&a,&p->next,false);follow_finish_round(&a);assert(a.follow_session==1 && !request);
    follow_test_cleanup(&a,&ui);
}
static int keep_calls;static bool keep_resume;static char keep_value[8];
static bool keep_capture(void *ctx,const char *value,bool resume) {
    (void)ctx;++keep_calls;keep_resume=resume;snprintf(keep_value,8,"%s",value);
    snprintf(queue_sample.keep_open,8,"%s",value);return true;
}
static const char repeat_cards[]=
    "{\"compactVideoRenderer\":{\"videoId\":\"first000001\"}},"
    "{\"compactVideoRenderer\":{\"videoId\":\"video000004\",\"title\":{\"simpleText\":\"Fourth\"}}},"
    "{\"compactVideoRenderer\":{\"videoId\":\"members0001\","
    "\"badges\":[{\"metadataBadgeRenderer\":{\"style\":\"BADGE_STYLE_TYPE_MEMBERS_ONLY\"}}]}},"
    "{\"compactVideoRenderer\":{\"videoId\":\"short000001\","
    "\"thumbnailOverlays\":[{\"thumbnailOverlayTimeStatusRenderer\":{\"style\":\"SHORTS\"}}]}},"
    "{\"compactVideoRenderer\":{\"videoId\":\"video000008\",\"title\":{\"simpleText\":\"Eighth\"}}},"
    "{\"compactVideoRenderer\":{\"videoId\":\"video000009\",\"title\":{\"simpleText\":\"Ninth\"}}}";

static void deliver_autoplay(AppState *a, const char *source, const char *target, const char *cards) {
    assert(request && job_type==JOB_AUTOPLAY);
    script_autoplay(source,target,cards);
    HttpResult result=fetch();
    handle_autoplay_result(a,&result);
    http_result_free(&result);
}

static void test_autoplay_metadata(void) {
    enum { DETAIL, FAILED, WRONG, ORIGINAL, STALE, DISABLED, REJECTED, EXPIRED, APPENDING, LATE, OTHER_ID, OFF };
    for(int mode=DETAIL;mode<=OFF;++mode) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        metadata_error=mode==FAILED;wrong_id=mode==WRONG;
        a.cfg.original_titles=original_success=mode==ORIGINAL;
        assert(playback_tick(&a,p,&restore) && playback_tick(&a,p,&restore));
        assert(((AutoplayRequest *)request)->deadline==p->deadline);
        if(mode==EXPIRED) p->deadline=0;
        if(mode==OFF) a.cfg.autoplay=false;
        reject=mode==REJECTED;
        deliver_autoplay(&a,"first000001","second00001","");reject=0;
        if(mode==EXPIRED || mode==OFF) {
            assert(!p->successor.id[0] && !title_request && !p->pending);
        } else {
            assert(!strcmp(p->successor.id,"second00001") && !p->successor.title);
            if(mode==STALE) ++title_result.request_gen;
            if(mode==DISABLED) a.cfg.autoplay=false;
            if(mode==OTHER_ID) strcpy(((AutoplayTitleRequest *)title_request)->id,"third000001");
            if(mode==APPENDING || mode==LATE) assert(playback_tick(&a,p,&restore));
            if(mode==LATE) {
                queue_sample.eof=true;
                assert(playback_tick(&a,p,&restore));
                assert(!strcmp(queue_sample.queue[1].title,"second00001"));
                AutoplayTitleResult late={.id="second00001",.title="Too late"};
                HttpResult r={.request_gen=p->generation,.data=&late};
                handle_autoplay_title_result(&a,&r);assert(!p->retained[1].title);
                queue_select(1);queue_sample.eof=false;
                assert(playback_tick(&a,p,&restore) && p->pending);
                discard_autoplay();
            }
            if(mode!=REJECTED) finish_title(&a);
            else assert(!title_request);
            if(mode==LATE) {
                assert(!p->retained[1].title && !p->current.title && queue_commands[PLAYER_QUEUE_TITLE]==2);
            } else {
                const char *expected=mode==ORIGINAL ? "Original autoplay" :
                    mode==DETAIL || mode==APPENDING ? "Current video" : "second00001";
                assert(!strcmp(player_video_title_for(&p->successor,a.cfg.original_titles),expected));
            }
        }
        playback_remove(&a,&a.playback,false);
    }
    metadata_error=wrong_id=0;original_success=false;
}
static void test_repeat_recovery_queue(const char *target) {
    const double durations[]={360,420,1800};
    for(size_t d=0;d<sizeof(durations)/sizeof(*durations);++d) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        char directory[4096];regression_temp_dir(directory,sizeof(directory));
        snprintf(a.cfg.config_dir,sizeof(a.cfg.config_dir),"%s",directory);
        a.cfg.save_history=d!=0;
        a.cfg.hide_members_only=a.cfg.hide_shorts=true;
        queue_sample.duration=durations[d];
        a.host.keep_open=keep_capture;keep_calls=0;strcpy(queue_sample.keep_open,"no");
        int sent=submissions,posts=autoplay_posts;
        assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
        unsigned last=target ? 9 : 8;
        for(unsigned tail=1;tail<=last;++tail) {
            char next[12],cards[256];
            snprintf(next,sizeof(next),"video%06u",tail+1);
            assert(p->pending && submissions==sent+(int)tail);
            int watches=ui.watched;
            if(tail==7 || tail==8) {
                deliver_autoplay(&a,p->current.id,target,repeat_cards);
            } else {
                snprintf(cards,sizeof(cards),
                    "{\"compactVideoRenderer\":{\"videoId\":\"unrelated01\"}},"
                    "{\"compactVideoRenderer\":{\"videoId\":\"%s\",\"title\":{\"simpleText\":\"Up next\"}}}",next);
                deliver_autoplay(&a,p->current.id,next,cards);
            }
            assert(!p->pending && !strcmp(p->successor.id,next));
            /* Append, confirm the entry, confirm its title, then poll the same entry again. */
            for(int poll=0;poll<4;++poll) assert(playback_tick(&a,p,&restore));
            assert(!request && autoplay_posts==posts+(int)tail && submissions==sent+(int)tail);
            assert(queue_commands[PLAYER_QUEUE_APPEND]==(int)tail && ui.watched==watches);
            assert(!strcmp(ui.playing,p->current.id));
            assert(queue_sample.queue_count==tail+1 && p->retained_count==tail+1);
            assert(!p->retained_played[tail] && !strcmp(p->retained[tail].id,next));
            const char *title=tail==7 ? "Eighth" : tail==8 ? "Ninth" : "Up next";
            assert(!strcmp(queue_sample.queue[tail].title,title));
            queue_select(tail);assert(playback_tick(&a,p,&restore));
            assert(!strcmp(ui.playing,next) && ui.watched==watches+a.cfg.save_history);
        }
        assert(p->visited_count==last+1 && p->forward_count==last);
        int appends=queue_commands[PLAYER_QUEUE_APPEND];
        assert(playback_tick(&a,p,&restore) && p->pending);
        int watches=ui.watched;
        deliver_autoplay(&a,p->current.id,target,repeat_cards);
        assert(!p->pending && p->extension_stopped && !p->successor.id[0]);
        queue_sample.eof=true;
        assert(playback_tick(&a,p,&restore) && !request);
        assert(queue_commands[PLAYER_QUEUE_APPEND]==appends && ui.watched==watches);
        assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
        assert(p->extension_stopped && !request && submissions==sent+(int)last+1 && autoplay_posts==posts+(int)last+1);
        assert(keep_calls==2 && keep_resume && !strcmp(queue_sample.keep_open,"no"));
        assert(queue_commands[PLAYER_QUEUE_APPEND]==(int)last);
        playback_remove(&a,&a.playback,false);
        history_free(&a.history);history_store_close(a.history_store);regression_remove_dir(directory);
    }
}

static bool advance_recovered(void *ctx, const TuiTubeConfig *cfg, const MediaItem *item,
                              char *error, size_t cap) {
    (void)cfg;(void)error;(void)cap;
    assert(!strcmp(item->id,"video000008") && !strcmp(item->title,"Eighth"));
    ++*(int *)ctx;
    return true;
}

static void test_blocked_retry(void) {
    for(int native=0;native<=1;++native) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        int advances=0,posts=autoplay_posts,sent=submissions;
        a.play_ctx=&advances;a.host.advance=advance_recovered;
        a.cfg.hide_members_only=a.cfg.hide_shorts=true;
        queue_sample.version_supported=native;
        strcpy(p->visited[p->visited_count++],"video000004");
        assert(playback_tick(&a,p,&restore) && playback_tick(&a,p,&restore));
        failures_left=1;transfer_failure=CURLE_OK;http_failure=503;
        deliver_autoplay(&a,"first000001","members0001",repeat_cards);
        assert(autoplay_posts==posts+2 && submissions==sent+1 && !strcmp(p->successor.id,"video000008"));
        queue_sample.eof=true;
        assert(playback_tick(&a,p,&restore));
        if(native) {
            assert(playback_tick(&a,p,&restore));queue_select(1);queue_sample.eof=false;
            assert(playback_tick(&a,p,&restore) && p->pending && queue_commands[PLAYER_QUEUE_APPEND]==1);
            discard_autoplay();
        } else assert(advances==1);
        assert(!strcmp(p->current.id,"video000008"));
        playback_remove(&a,&a.playback,false);
    }
}
static void test_repeat_recovery_fallback(const char *target) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
    int advances=0;
    a.play_ctx=&advances;a.host.advance=advance_recovered;a.host.keep_open=keep_capture;
    a.cfg.hide_members_only=a.cfg.hide_shorts=true;
    queue_sample.version_supported=false;
    strcpy(p->visited[p->visited_count++],"video000004");
    a.cfg.original_titles=original_success=true;
    assert(playback_tick(&a,p,&restore) && p->mode==PLAYER_MODE_FALLBACK);
    deliver_autoplay(&a,"first000001",target,repeat_cards);
    assert(playback_tick(&a,p,&restore) && !advances);
    queue_sample.eof=true;
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
    assert(advances==1 && !p->entry && !queue_commands[PLAYER_QUEUE_APPEND]);
    finish_title(&a);assert(!p->current.original_title);original_success=false;

    queue_sample.eof=false;queue_sample.entry=2;
    assert(player_build_playback_url(&p->current,queue_sample.path,sizeof(queue_sample.path)));
    strcpy(queue_sample.keep_open,"always");keep_calls=0;
    assert(playback_tick(&a,p,&restore) && !strcmp(ui.playing,"video000008"));
    assert(!strcmp(queue_sample.keep_open,"yes"));
    deliver_autoplay(&a,"video000008",target,
        "{\"compactVideoRenderer\":{\"videoId\":\"first000001\"}},"
        "{\"compactVideoRenderer\":{\"videoId\":\"video000008\"}}");
    int sent=submissions;
    queue_sample.eof=true;
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
    assert(p->dormant && !request && submissions==sent && advances==1);
    assert(keep_calls==2 && keep_resume && !strcmp(queue_sample.keep_open,"always"));
    playback_remove(&a,&a.playback,false);
}

static void test_repeat_recovery_sessions(void) {
    UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
    a.cfg.hide_members_only=a.cfg.hide_shorts=true;
    assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
    deliver_autoplay(&a,"first000001","video000004",repeat_cards);
    for(int i=0;i<3;++i) assert(playback_tick(&a,p,&restore));
    queue_select(1);assert(playback_tick(&a,p,&restore));
    assert(p->pending && !strcmp(p->current.id,"video000004"));

    /* The queued worker owns a snapshot even after disabling autoplay and changing filters. */
    a.cfg.autoplay=a.cfg.hide_members_only=a.cfg.hide_shorts=false;
    assert(playback_tick(&a,p,&restore) && !p->pending);
    script_autoplay("video000004","video000004",repeat_cards);
    HttpResult late=fetch();
    assert(late.data && !strcmp(((MediaItem *)late.data)->id,"video000008"));
    handle_autoplay_result(&a,&late);http_result_free(&late);
    assert(playback_tick(&a,p,&restore) && !p->successor.id[0]);
    assert(queue_commands[PLAYER_QUEUE_APPEND]==1 && !request);

    /* The first session still owns entry 4. A second session may select it. */
    a.cfg.autoplay=true;
    AppPlayback other={.session=2,.current={.id="first000001"},.visited={"first000001"},.visited_count=1};
    p->next=&other;
    other.pending=request_autoplay(&a,&other);assert(other.pending);
    deliver_autoplay(&a,"first000001","first000001",repeat_cards);
    assert(!strcmp(other.successor.id,"video000004") && !p->successor.id[0]);
    p->next=NULL;media_item_free_fields(&other.successor);
    playback_remove(&a,&a.playback,false);
}

static void test_queue_restore_and_cleanup(void) {
    const char *values[]={"no","always","yes"};
    for (size_t v=0;v<3;++v) for(int failure=0;failure<4;++failure) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        a.host.keep_open=keep_capture;keep_calls=0;strcpy(queue_sample.keep_open,values[v]);
        assert(playback_tick(&a,p,&restore));
        if (failure==2) reject=1;
        assert(playback_tick(&a,p,&restore));reject=0;
        if(failure!=2) {
            discard_autoplay();
            if(failure==3) p->deadline=0;
            else {
                MediaItem visited={.kind=ITEM_VIDEO,.id="first000001"};
                HttpResult r={.request_gen=p->generation,.data=failure==1 ? &visited : NULL};
                handle_autoplay_result(&a,&r);
            }
        }
        queue_sample.eof=true;assert(playback_tick(&a,p,&restore));
        assert(!strcmp(queue_sample.keep_open,values[v]) && !p->keep_open[0]);
        if(v<2) assert(keep_calls==2 && (failure==2 || keep_resume));
        else assert(keep_calls==0);
        int sent=submissions,calls=keep_calls;
        assert(playback_tick(&a,p,&restore));assert(submissions==sent && keep_calls==calls);
        playback_remove(&a,&a.playback,false);
    }
    for(int failure=0;failure<5;++failure) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
        queue_successor(&a,p,"second00001");assert(playback_tick(&a,p,&restore));
        fail_action=PLAYER_QUEUE_TITLE;action_ack=failure==0 ? -1 : failure==1 ? 0 : 1;
        assert(playback_tick(&a,p,&restore));fail_action=-1;
        if(failure==1) p->mutation_deadline=0;
        if(failure==4) p->queue_ack=-1;
        if(failure==3) {queue_select(1);p->retained_played[1]=true;}
        a.cfg.autoplay=false;
        assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
        if(failure==1 || failure==4) assert(playback_tick(&a,p,&restore));
        if(failure==3) assert(!queue_commands[PLAYER_QUEUE_REMOVE]);
        else assert(queue_commands[PLAYER_QUEUE_REMOVE]==1 && p->retained_count==1);
        assert(playback_tick(&a,p,&restore));
        playback_remove(&a,&a.playback,false);
    }
    /* The original override survives advancing into the retained successor. */
    {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        a.host.keep_open=keep_capture;strcpy(queue_sample.keep_open,"no");
        assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
        queue_successor(&a,p,"second00001");assert(playback_tick(&a,p,&restore));
        assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
        queue_select(1);assert(playback_tick(&a,p,&restore));discard_autoplay();
        HttpResult empty={.request_gen=p->generation};handle_autoplay_result(&a,&empty);
        queue_sample.eof=true;assert(playback_tick(&a,p,&restore));
        assert(!strcmp(queue_sample.keep_open,"no") && keep_resume);
        playback_remove(&a,&a.playback,false);
    }
    /* Failed and outstanding removals are independent of extension suppression. */
    for(int race=0;race<3;++race) {
        UiState ui={0};AppState a;AppPlayback *p=queue_setup(&a,&ui);bool restore;
        assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
        queue_successor(&a,p,"second00001");assert(playback_tick(&a,p,&restore));
        assert(playback_tick(&a,p,&restore));assert(playback_tick(&a,p,&restore));
        p->extension_stopped=true;a.cfg.autoplay=false;
        fail_action=PLAYER_QUEUE_REMOVE;action_ack=race==0 ? -1 : 0;
        assert(playback_tick(&a,p,&restore));assert(queue_commands[PLAYER_QUEUE_REMOVE]==1);
        assert(playback_tick(&a,p,&restore));assert(queue_commands[PLAYER_QUEUE_REMOVE]==1);
        if(race==1) {queue_select(1);p->mutation_deadline=0;}
        if(race==2) {queue_sample.queue[0].id=999;assert(!playback_tick(&a,p,&restore));}
        else {assert(playback_tick(&a,p,&restore));assert(p->retained_count==2);}
        assert(queue_commands[PLAYER_QUEUE_REMOVE]==1);
        fail_action=-1;playback_remove(&a,&a.playback,false);
    }

}

static bool capture_host_load, host_format_seen, host_slang_seen;
static int host_load_result, host_replaces, host_appends;

/* Keep fatal sanitizer reports on the original stderr during capture. */
static int saved_stderr;
static FILE *capture_mpv_records(void) {
    FILE *file = tmpfile();
    assert(file && fflush(stderr) == 0);
    saved_stderr = dup(STDERR_FILENO);
    assert(saved_stderr >= 0);
    __sanitizer_set_report_fd((void *)(intptr_t)saved_stderr);
    assert(dup2(fileno(file), STDERR_FILENO) >= 0);
    return file;
}

static void check_mpv_records(FILE *file, const char *const expected[], size_t count) {
    int flush_result = fflush(stderr);
    int restored = dup2(saved_stderr, STDERR_FILENO);
    __sanitizer_set_report_fd((void *)(intptr_t)STDERR_FILENO);
    assert(restored >= 0 && flush_result == 0);
    assert(close(saved_stderr) == 0);
#ifndef TT_DIAGNOSTICS
    count = 0;
#endif
    rewind(file);
    char line[1024];
    size_t seen = 0;
    while (fgets(line, sizeof(line), file)) {
        assert(!strstr(line, "host0000001") && !strstr(line, "PrivateTitle"));
        assert(!strstr(line, "ja,en") && !strstr(line, "PrivateError"));
        if (!strstr(line, "] mpv.")) continue;
        const char *record = strchr(line, '[');
        assert(record && seen < count && !strcmp(record, expected[seen]));
        ++seen;
    }
    assert(!ferror(file) && seen == count);
    assert(fclose(file) == 0);
}

static void test_host_config_inheritance(void) {
    char directory[PATH_MAX];regression_temp_dir(directory,sizeof(directory));
    char *file=tt_path_join(directory,"tuitube.json");
    const char *inputs[]={"{}","{\"video_format\":\"\",\"sub_language\":\"\"}",
        "{\"video_format\":\"720p\",\"sub_language\":\"ja,en\"}"};
    MediaItem item={.kind=ITEM_VIDEO,.id="host0000001",.title="PrivateTitle"};
    WaylandApp wl={.mpv=(mpv_handle *)1};char error[256];
    for(size_t i=0;i<3;i++) {
        assert(tt_write_file_atomic(file,inputs[i],strlen(inputs[i])));
        TuiTubeConfig cfg;assert(config_load(&cfg,directory));
        capture_host_load=true;host_format_seen=host_slang_seen=false;
        FILE *log = capture_mpv_records();
        bool loaded = mpv_host_advance(&wl,&cfg,&item,error,sizeof(error));
        const char *accepted[] = {"[INFO] mpv.load.accepted mode=replace\n"};
        check_mpv_records(log, accepted, 1);
        assert(loaded && host_replaces == 1 && !host_appends);
        assert(host_load_entry(&wl)==73);
        assert(host_format_seen==(i==2) && host_slang_seen==(i==2));
        host_replaces = 0;
        if (i == 2) {
            PlayerQueueCommand cmd = {PLAYER_QUEUE_APPEND,entry,entry,&item,NULL,NULL,0};
            MediaItem invalid = {.kind=ITEM_PLAYLIST,.id="VL"};
            char missing[256], bad_item[256];
            log = capture_mpv_records();
            host_load_result = 1;
            int appended = host_queue(&wl, &cfg, &cmd);
            bool empty = mpv_host_advance(&wl, &cfg, NULL, missing, sizeof(missing));
            bool bad = mpv_host_advance(&wl, &cfg, &invalid, bad_item, sizeof(bad_item));
            host_load_result = -17;
            bool replaced = mpv_host_advance(&wl, &cfg, &item, error, sizeof(error));
            int rejected = host_queue(&wl, &cfg, &cmd);
            host_load_result = 0;
            const char *records[] = {
                "[INFO] mpv.load.accepted mode=append\n",
                "[WARN] mpv.load.failed mode=replace reason=invalid_input\n",
                "[WARN] mpv.load.failed mode=replace reason=invalid_item\n",
                "[WARN] mpv.load.failed mode=replace reason=command error=-17\n",
                "[WARN] mpv.load.failed mode=append reason=command error=-17\n",
            };
            check_mpv_records(log, records, sizeof(records)/sizeof(records[0]));
            assert(appended == 1 && rejected == -1 && !replaced);
            assert(host_replaces == 1 && host_appends == 2);
            assert(!empty && !strcmp(missing, "No video selected"));
            assert(!bad && !strcmp(bad_item, "Invalid item"));
            assert(!strcmp(error, "mpv loadfile failed: PrivateError"));
            AppState a;UiState ui={0};queue_setup(&a,&ui);host_queue_properties=true;
            PlayerQueueEntry expected=queue_sample.queue[0];
            cmd=(PlayerQueueCommand){PLAYER_QUEUE_INSERT,1,1,&item,NULL,&expected,1};
            host_format_seen=host_slang_seen=false;
            assert(host_queue(&wl,&cfg,&cmd)==1 && host_format_seen && host_slang_seen);
            expected.id=2;assert(host_queue(&wl,&cfg,&cmd)==-1);
            expected.id=1;expected.url[0]='x';assert(host_queue(&wl,&cfg,&cmd)==-1);
            host_queue_properties=false;playback_remove(&a,&a.playback,false);
        }
        capture_host_load=false;
        config_free(&cfg);
    }
    assert(unlink(file)==0);free(file);regression_remove_dir(directory);
}

static void test_feedback_events(void) {
    UiState ui={0}; AppState a;
    AppPlayback *p=queue_setup(&a,&ui);
    WaylandApp wl={.app=&a,.mpv=(mpv_handle *)1,.load_entry=1};
    a.play_ctx=&wl; a.host.feedback=host_feedback; a.host.show=host_show;
    a.host.replay=host_replay; a.host.load_entry=host_load_entry;
    p->entry=0; queue_sample.loaded=false; host_queue_properties=true;
    PlayerFeedback *f=&p->feedback;
    feedback_begin(&a,p,100);assert(!wl.feedback && !log_changes);
    p->playback_osd=p->auto_retry=true;
    feedback_begin(&a,p,100);assert(wl.feedback==f && log_changes==1);
    osd_count=0;
    assert(!feedback_tick(&a,p,&queue_sample,1,599) && !osd_count);
    for (unsigned i=0;i<5;i++) {
        assert(!feedback_tick(&a,p,&queue_sample,1,600+i*1000));
        assert(osd_count==(int)i+1 && !strcmp(osd,"Loading video…") && !strcmp(lifetime,"1250"));
    }
    event(&wl,MPV_EVENT_FILE_LOADED);
    assert(!feedback_tick(&a,p,&queue_sample,1,6000) && osd_count==5);
    feedback_bind(&a,p);assert(!wl.listening && log_changes==2);
    feedback_begin(&a,p,7000);osd_count=0;
    player_feedback_end(f,99,true,7010);
    player_feedback_start(f,1,7020);
    player_feedback_log(f,"ytdl_hook","error","HTTP 503");
    queue_sample.loaded=true;
    assert(!feedback_tick(&a,p,&queue_sample,1,7100) && !osd_count && f->phase==FEEDBACK_LOADED);
    queue_sample.loaded=false;
    feedback_begin(&a,p,8000);
    assert(!feedback_tick(&a,p,&queue_sample,1,23000) && !osd_count && f->phase==FEEDBACK_CANCELLED);
    mpv_event_start_file start={.playlist_entry_id=1};
    mpv_event_end_file end={.playlist_entry_id=1,.reason=MPV_END_FILE_REASON_ERROR};
    mpv_event_log_message log={.prefix="ytdl_hook",.level="error"};
    for (int i=0;i<9;i++) {
        p->auto_retry=i!=5; p->playback_osd=i!=6;
        a.cfg.mpv_auto_retry=!p->auto_retry; a.cfg.mpv_playback_osd=!p->playback_osd;
        feedback_begin(&a,p,100);osd_count=replay_count=0;
        log.text=i==0 ? "confirm you're not a bot" : i==1 ? "HTTP 429" : "HTTP Error 503";
        memset(events,0,sizeof(events)); event_index=0;
        events[0]=(mpv_event){.event_id=MPV_EVENT_START_FILE,.data=&start};
        events[1]=(mpv_event){.event_id=MPV_EVENT_LOG_MESSAGE,.data=&log};
        events[2]=(mpv_event){.event_id=MPV_EVENT_END_FILE,.data=&end};
        drain_mpv_events(&wl);
        assert(f->phase==FEEDBACK_ERROR);
        uint64_t now=f->failed, due=now+(i==0?5000:3000);
        bool waiting=feedback_tick(&a,p,&queue_sample,1,now);
        if (i==1 || i==5) {
            assert(!waiting && !f->retry_at && osd_count==1 && !strcmp(lifetime,"5000"));
            assert(!strcmp(osd,i==1 ? "Too many requests. Try again later." : "Couldn’t load video. Try again."));
            feedback_tick(&a,p,&queue_sample,1,due+5000);assert(!replay_count && osd_count==1);
            continue;
        }
        assert(waiting && f->retry_at==due && !replay_count);
        if (i==0) assert(!strcmp(osd,"YouTube verification failed. Retrying…"));
        assert(feedback_tick(&a,p,&queue_sample,1,due-1) && !replay_count);
        if (i==2) player_feedback_log(f,"ytdl_hook","error","HTTP Error 429");
        if (i==3) player_feedback_end(f,1,false,due);
        if (i==4) queue_sample.queue[0].id=2;
        replay_reject=i==7;
        waiting=feedback_tick(&a,p,&queue_sample,1,due);
        queue_sample.queue[0].id=1;
        if (i>=2 && i<=4) {
            assert(!waiting && !replay_count);
            if(i==2) assert(!strcmp(osd,"Too many requests. Try again later.") && !f->retry_at);
            continue;
        }
        assert(replay_count==1 && f->spent);
        if (i==7) {assert(!waiting && f->phase==FEEDBACK_FINAL);continue;}
        assert(waiting && f->phase==FEEDBACK_REPLAY);
        player_feedback_end(f,1,true,due+1);assert(f->phase==FEEDBACK_REPLAY);
        player_feedback_start(f,1,due+2);
        if (i==6) {
            player_feedback_loaded(f);assert(!osd_count && f->phase==FEEDBACK_LOADED);
        } else {
            player_feedback_log(f,"ytdl_hook","error",i==8?"HTTP 429":"connection timed out");
            player_feedback_end(f,1,true,due+3);
            assert(!feedback_tick(&a,p,&queue_sample,1,due+3));
            assert(!strcmp(osd,i==8?"Too many requests. Try again later.":"Couldn’t load video. Try again."));
            assert(!feedback_tick(&a,p,&queue_sample,1,due+10000) && replay_count==1);
        }
    }
    feedback_begin(&a,p,100);player_feedback_start(f,1,120);
    player_feedback_log(f,"ytdl_hook","error","connection timeout");
    player_feedback_end(f,1,true,125);
    assert(feedback_tick(&a,p,&queue_sample,1,125));
    event(&wl,MPV_EVENT_QUEUE_OVERFLOW);
    assert(f->phase==FEEDBACK_CANCELLED && !f->retry_at && !f->cause);
    host_queue_properties=false; playback_remove(&a,&a.playback,false);assert(!wl.feedback);
    MediaItem item={.kind=ITEM_VIDEO,.id="first000001"};
    for(int flags=0;flags<4;flags++) {
        a.cfg.mpv_auto_retry=(flags&1)!=0;a.cfg.mpv_playback_osd=(flags&2)!=0;
        track_playback(&a,&item,NULL,true,0,100);
        p=a.playback;assert(p && p->auto_retry==a.cfg.mpv_auto_retry && p->playback_osd==a.cfg.mpv_playback_osd);
        a.cfg.mpv_auto_retry=!a.cfg.mpv_auto_retry;a.cfg.mpv_playback_osd=!a.cfg.mpv_playback_osd;
        assert(p->auto_retry!=a.cfg.mpv_auto_retry && p->playback_osd!=a.cfg.mpv_playback_osd);
        assert((p->feedback.phase==FEEDBACK_PENDING)==(flags!=0));
        playback_remove(&a,&a.playback,false);
    }
}

int main(int argc, char **argv) {
    if(argc==2 && !strcmp(argv[1],"--assert-failure")) {assert(false);}
    assert(argc==1);
    test_host_config_inheritance();
    test_feedback_events();
    test_pending_follow();
    test_pending_shutdown_and_disconnect();
    test_pending_routes();
    test_queue_restore_and_cleanup();
    test_follow_presentation();
    test_follow_fallback();
    test_host_chapter_serialization();
    test_autoplay_retry();
    test_autoplay_metadata();
    test_blocked_retry();
    test_repeat_recovery_queue("video000004");
    test_repeat_recovery_queue(NULL);
    test_repeat_recovery_fallback("video000004");
    test_repeat_recovery_fallback(NULL);
    test_repeat_recovery_sessions();
    test_queue_modes();
    test_manual_queue();
    test_queue_loading_transition();
    test_host_title_during_advance();
    test_queue_bounds_and_navigation();
    test_fallback_confirmation();
    test_queue_toggles_and_failures();
    test_title_failures();
    test_late_next();
    test_owned_queue();
    submissions=0;
    char directory[4096];regression_temp_dir(directory,sizeof(directory));
    UiState ui={0}; AppState a={.ui=&ui};
    WaylandApp wl={.app=&a,.fb_fd=-1,.wakeup_pipe={-1,-1}}; a.play_ctx=&wl;a.host.sample=host_playback_sample;
    snprintf(a.player_label,sizeof(a.player_label),"mpv");
    int path_len=snprintf(a.cfg.config_dir,sizeof(a.cfg.config_dir),"%s",directory);
    assert(path_len>=0 && (size_t)path_len<sizeof(a.cfg.config_dir));
    reconcile_host_file(&wl);assert(submissions==0);
    a.cfg.mpv_auto_import=true;
    reconcile_host_file(&wl);assert(submissions==1 && job_type==JOB_HOST_VIDEO);
    event(&wl,MPV_EVENT_FILE_LOADED);assert(submissions==1);
    finish(&a);assert(ui.list.count==1 && !ui.busy && !wl.visible);
    assert(!strcmp(ui.list.items[0].id,"first000001"));
    assert(!strcmp(ui.detail.id,"first000001") && !a.playback);
    assert(!a.history_store && ui.watched==0);
    event(&wl,MPV_EVENT_PROPERTY_CHANGE);assert(submissions==1);
    /* Same video, new playlist entry: refresh history and preserve Back. */
    a.cfg.save_history=true;entry++;
    event(&wl,MPV_EVENT_START_FILE);event(&wl,MPV_EVENT_FILE_LOADED);
    assert(submissions==2 && nav_stack_can_pop(&a.nav_stack));
    finish(&a);assert(a.history.count==1 && ui.list.items[0].watched);
    cb_navigate_back(&a);assert(ui.list.count==1 && a.view_mode==MODE_VIDEO && !request);
    recommendations=1;cb_next_page(&a);assert(job_type==JOB_NEXT);
    assert(((NextJobReq *)request)->append && !strcmp(((NextJobReq *)request)->continuation,"continue"));
    finish(&a);assert(ui.list.count==2);recommendations=0;
    int watched=ui.watched;event(&wl,MPV_EVENT_FILE_LOADED);assert(ui.watched==watched);
    const char *forms[]={"https://www.youtube.com/watch?v=abc123&list=PL1",
        "https://m.youtube.com/shorts/abc123?t=5", "https://music.youtube.com/live/abc123",
        "https://youtube.com/embed/abc123", "https://youtu.be/abc123#t=2"};
    for(size_t i=0;i<sizeof(forms)/sizeof(*forms);i++) {
        entry++;path=forms[i];event(&wl,MPV_EVENT_FILE_LOADED);finish(&a);
        assert(!strcmp(ui.list.items[0].id,"abc123"));
    }
    int before=submissions;
    const char *invalid[]={"/tmp/local.mp4","https://example.com/watch?v=abc",
        "https://youtube.com/playlist?list=PL1","https://youtube.com/@channel",
        "https://cdn.googlevideo.com/video", "https://youtu.be/", "https://youtu.be/bad%20id",
        "https://youtu.be/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"};
    for(size_t i=0;i<sizeof(invalid)/sizeof(*invalid);i++) {
        path=invalid[i];entry++;event(&wl,MPV_EVENT_FILE_LOADED);
    }
    assert(submissions==before);
    char long_url[2048];memset(long_url,'x',sizeof(long_url));long_url[sizeof(long_url)-1]=0;
    memcpy(long_url,"https://youtube.com/watch?v=abc123&tracking=",42);
    path=long_url;entry++;event(&wl,MPV_EVENT_FILE_LOADED);finish(&a);
    assert(!strcmp(ui.list.items[0].id,"abc123"));
    property_fail=1;entry++;reconcile_host_file(&wl);assert(!request);property_fail=0;
    identity_change=1;position_reads=0;reconcile_host_file(&wl);assert(!request);identity_change=0;
    path=forms[0];reject=1;entry++;before=submissions;
    event(&wl,MPV_EVENT_FILE_LOADED);assert(!ui.busy && submissions==before);reject=0;
    for(int i=0;i<5;i++) {
        entry++;fail_alloc=i;event(&wl,MPV_EVENT_FILE_LOADED);fail_alloc=-1;
        assert(!request && !ui.busy);
    }
    /* Bound and pending owned records, including dormant ones. */
    MediaItem owned={.kind=ITEM_VIDEO};strcpy(owned.id,"abc123");
    remember_owned_host(&a,&owned,entry);entry++;
    event(&wl,MPV_EVENT_FILE_LOADED);assert(!request);
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);assert(request);finish(&a);
    /* Successful command provenance survives actual track_playback allocation failure. */
    a.cfg.save_history=false;a.play_fn=command;play_video(&a,&owned,false);
    assert(commands==1 && !a.playback);entry++;
    event(&wl,MPV_EVENT_FILE_LOADED);assert(!request);
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);assert(request);finish(&a);
    a.cfg.save_history=true;
    AppPlayback play={.current=owned,.dormant=true,.deadline=UINT64_MAX};
    a.playback=&play;play.previous_entry=entry;entry++;
    event(&wl,MPV_EVENT_FILE_LOADED);assert(!request);
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);assert(request);finish(&a);a.playback=NULL;
    /* Actual autoplay advancement also publishes pending command provenance. */
    path="https://www.youtube.com/watch?v=abc123";
    play=(AppPlayback){.current=owned,.entry=entry,.generation=1,.deadline=UINT64_MAX};
    strcpy(play.successor.id,"successor01");play.successor.kind=ITEM_VIDEO;
    a.cfg.autoplay=true;a.host.advance=command;a.playback=&play;eof=true;
    bool restore=false;assert(playback_tick(&a,&play,&restore));
    fail_alloc=-1;eof=false;a.cfg.autoplay=false;
    assert(commands==2 && play.automatic && !play.entry);
    path="https://youtu.be/successor01";entry++;event(&wl,MPV_EVENT_FILE_LOADED);assert(!request);
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);assert(request);finish(&a);a.playback=NULL;
    /* Overflow retires in-flight work, then reconciles the loaded snapshot. */
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);HttpResult overflow=fetch();
    FILE *log = capture_mpv_records();
    event(&wl,MPV_EVENT_QUEUE_OVERFLOW);
    const char *overflow_records[] = {"[WARN] mpv.queue.overflow source=host\n"};
    check_mpv_records(log, overflow_records, 1);
    assert(request);finish(&a);
    int overflow_watched=ui.watched;handle_next_job_result(&a,&overflow);
    http_result_free(&overflow);assert(ui.watched==overflow_watched);
    /* Out-of-order completion and a local transition before its events drain. */
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);HttpResult old=fetch();
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);finish(&a);
    watched=ui.watched;handle_next_job_result(&a,&old);http_result_free(&old);assert(ui.watched==watched);
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);old=fetch();entry++;
    handle_next_job_result(&a,&old);http_result_free(&old);assert(ui.watched==watched);
    event(&wl,MPV_EVENT_END_FILE);assert(!ui.busy);
    /* Browsing away suppresses presentation but still records history. */
    path="https://youtu.be/newhistory1";entry++;event(&wl,MPV_EVENT_FILE_LOADED);
    bump_list_gen(&a);a.view_mode=MODE_HISTORY;watched=ui.watched;
    int statuses=ui.statuses;finish(&a);assert(ui.statuses==statuses);
    assert(a.view_mode==MODE_HISTORY && a.history.count>=2 && ui.watched==watched+1);
    wrong_id=1;entry++;event(&wl,MPV_EVENT_FILE_LOADED);finish(&a);
    assert(!ui.busy && ui.errors);wrong_id=0;
    metadata_error=1;entry++;event(&wl,MPV_EVENT_FILE_LOADED);finish(&a);assert(!ui.busy);metadata_error=0;
    recommendations=2;a.cfg.hide_members_only=true;entry++;
    event(&wl,MPV_EVENT_FILE_LOADED);++a.detail_gen;finish(&a);
    assert(ui.list.count==1 && ui.list.items[0].is_members_only);
    recommendations=0;a.cfg.original_titles=true;entry++;
    event(&wl,MPV_EVENT_FILE_LOADED);finish(&a);assert(originals==1 && !request);
    assert(!strcmp(ui.detail.original_title,"Original"));a.cfg.original_titles=false;
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);fail_alloc=0;finish(&a);assert(!ui.busy);
    assert(!a.playback && !a.children && !wl.visible);
    assert(commands==2);
    media_list_free(&ui.list);media_item_free_fields(&ui.detail);
    nav_stack_free(&a.nav_stack);history_free(&a.history);history_store_close(a.history_store);
    free(a.last_heading);free(a.last_next_video_id);
    regression_remove_dir(directory);
    return 0;
}

/* Inert host/UI boundaries retained by the complete event dispatcher. */
void http_pool_drop_thumbnails(HttpPool *p) {(void)p;}
void ui_release_hidden_caches(UiState *u) {(void)u;}
void ui_clear_text_selection(UiState *u) {(void)u;}
void ui_on_resize(void *u,int w,int h) {(void)u;(void)w;(void)h;}
void ui_on_pointer_leave(void *u) {(void)u;}
void ui_on_pointer_motion(void *u,double x,double y) {(void)u;(void)x;(void)y;}
void ui_on_pointer_axis(void *u,double x,double y) {(void)u;(void)x;(void)y;}
void ui_on_pointer_button(void *u,TtMouseButton b,bool p,bool d,double x,double y) {
    (void)u;(void)b;(void)p;(void)d;(void)x;(void)y;
}
void ui_on_key(void *u,uint32_t m,xkb_keysym_t k,const char *t,bool p) {
    (void)u;(void)m;(void)k;(void)t;(void)p;
}
bool ui_can_escape_internally(const UiState *u) {(void)u;return false;}
int mpv_set_property(mpv_handle *m,const char *n,mpv_format f,void *v) {
    (void)m;
    if (host_queue_properties) {
        size_t index;char field[32];
        assert(f==MPV_FORMAT_STRING && sscanf(n,"playlist/%zu/%31s",&index,field)==2);
        assert(index<queue_sample.queue_count && !strcmp(field,"title"));
        snprintf(queue_sample.queue[index].title,512,"%s",*(const char **)v);
        return 0;
    }
    if (!strcmp(n,"chapter-list")) {
        assert(f==MPV_FORMAT_NODE);mpv_node *root=v;
        published_chapters=(size_t)root->u.list->num;assert(published_chapters<=8);
        for(size_t i=0;i<published_chapters;++i) {
            mpv_node_list *map=root->u.list->values[i].u.list;
            published_times[i]=map->values[0].u.double_;
            snprintf(published_titles[i],80,"%s",map->values[1].u.string);
        }
    }
    return 0;
}
int mpv_request_log_messages(mpv_handle *m,const char *level) {
    (void)m;assert(!strcmp(level,"error") || !strcmp(level,"no"));++log_changes;return 0;
}
int mpv_command(mpv_handle *m,const char **a) {
    (void)m;
    if (!strcmp(a[0],"playlist-play-index")) {
        assert(!strcmp(a[1],"0") && !a[2]);++replay_count;return replay_reject?-1:0;
    }
    assert(!strcmp(a[0],"show-text") && a[1][0] && !a[3]);++osd_count;
    snprintf(osd,sizeof(osd),"%s",a[1]);snprintf(lifetime,sizeof(lifetime),"%s",a[2]);return 0;
}
unsigned long mpv_client_api_version(void) {assert(capture_host_load);return MPV_MAKE_VERSION(2,3);}
const char *mpv_error_string(int error) {assert(error == -17);return "PrivateError";}
int mpv_command_node(mpv_handle *m,mpv_node *args,mpv_node *result) {
    (void)m;assert(capture_host_load);
    if (result && host_load_result>=0) {
        static char *keys[]={"playlist_entry_id"};
        static mpv_node value={.format=MPV_FORMAT_INT64,.u.int64=73};
        static mpv_node_list map={.num=1,.keys=keys,.values=&value};
        *result=(mpv_node){.format=MPV_FORMAT_NODE_MAP,.u.list=&map};
    }
    assert(args->format==MPV_FORMAT_NODE_ARRAY && args->u.list->num==5);
    assert(!strcmp(args->u.list->values[0].u.string, "loadfile"));
    const char *mode = args->u.list->values[2].u.string;
    assert(args->u.list->values[3].format==MPV_FORMAT_INT64 && args->u.list->values[3].u.int64==-1);
    if (!strcmp(mode, "append")) ++host_appends;
    else if (!strcmp(mode,"insert-next")) assert(!result);
    else if (!strcmp(mode, "replace")) ++host_replaces;
    else assert(false);
    mpv_node_list *opts=args->u.list->values[4].u.list;
    for(int i=0;i<opts->num;i++) {
        if(!strcmp(opts->keys[i],"ytdl-format")) {
            host_format_seen=true;assert(strstr(opts->values[i].u.string,"height<=720"));
        }
        if(!strcmp(opts->keys[i],"slang")) {
            host_slang_seen=true;assert(!strcmp(opts->values[i].u.string,"ja,en"));
        }
    }
    return host_load_result;
}
int mpv_observe_property(mpv_handle *m,uint64_t u,const char *n,mpv_format f) {
    (void)m;(void)u;(void)n;(void)f;return 0;
}
int mpv_unobserve_property(mpv_handle *m,uint64_t u) {(void)m;(void)u;return 0;}
void mpv_free_node_contents(mpv_node *n) {(void)n;}

void ui_present_playing(UiState *u, MediaList *list, const MediaItem *detail) {
    ui_set_list(u, list, false); if (detail) ui_set_detail_item(u, detail);
}

void http_result_free(HttpResult *r) {
    if (r->data && r->free_data) r->free_data(r->data);
    free(r->progress_text);
    memset(r,0,sizeof(*r));
}

void ui_destroy(UiState *u) {media_list_free(&u->list);media_item_free_fields(&u->detail);}
void http_pool_destroy(HttpPool *p) {(void)p;assert(false);}
void thumb_cache_destroy(ThumbCache *p) {(void)p;assert(false);}
