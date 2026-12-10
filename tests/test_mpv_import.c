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
#define calloc alloc
#define tt_strdup duplicate
#define innertube_next fake_next
#define innertube_resolve_original_metadata fake_original
#define innertube_resolve_original_title fake_title
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/app.c"
#pragma GCC diagnostic pop
#undef calloc
#undef tt_strdup
#undef innertube_next
#undef innertube_resolve_original_metadata
#undef innertube_resolve_original_title
struct UiState { MediaList list; MediaItem detail; bool busy; int errors, watched, statuses; };
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/mpv_plugin.c"
#pragma GCC diagnostic pop
static const char *path = "https://youtu.be/first000001";
static long long entry = 1;
static bool eof;
static int property_fail, identity_change, position_reads;
int mpv_get_property(mpv_handle *m, const char *name, mpv_format format, void *out) {
    (void)m; (void)format;
    if (property_fail) return -1;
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
bool http_pool_submit(HttpPool *p, HttpJobType t, uint64_t g, void *a,
                      HttpWorkFn fn, HttpFreeFn fa, HttpFreeFn fr) {
    (void)p;
    if (reject) { fa(a); return false; }
    assert(!request); request=a; work=fn; request_free=fa; result_free=fr;
    job_type=t; generation=g; ++submissions; return true;
}
void http_pool_set_active_gen(HttpPool *p, uint64_t g) {(void)p;(void)g;}
void http_pool_set_active_detail_gen(HttpPool *p, uint64_t g) {(void)p;(void)g;}
bool http_pool_should_cancel(HttpPool *p, uint64_t g) {(void)p;(void)g;return true;}
bool http_pool_should_cancel_detail(HttpPool *p, uint64_t g) {(void)p;(void)g;return true;}
bool fake_original(CURL *c, const char *id, char *o, size_t n, char **d) {
    (void)c;(void)id;snprintf(o,n,"Original");*d=NULL;++originals;return true;
}
bool fake_title(CURL *c, const char *id, char *o, size_t n) {
    (void)c;(void)id;(void)o;(void)n;return false;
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
void ui_set_status(UiState *u, const char *fmt, ...) {++u->statuses;(void)fmt;}
void ui_set_nav_state(UiState *u, UiViewKind k, bool b) {(void)u;(void)k;(void)b;}
void ui_set_channel_tabs(UiState *u, bool a, bool b) {(void)u;(void)a;(void)b;}
void ui_set_loading_more(UiState *u, bool b) {(void)u;(void)b;}
MediaList *ui_get_list(UiState *u) {return &u->list;}
ssize_t ui_get_selected_index(const UiState *u) {return u->list.count ? 0 : -1;}
double ui_get_list_scroll(const UiState *u) {(void)u;return 0;}
const MediaItem *ui_get_selected_item(const UiState *u) {return u->list.count ? &u->list.items[0] : NULL;}
void ui_set_list(UiState *u, MediaList *l, bool append) {
    if (append) {
        for (size_t i=0;i<l->count;i++) assert(media_list_append_copy(&u->list,&l->items[i]));
        free(u->list.continuation_token);u->list.continuation_token=tt_strdup(l->continuation_token);
        media_list_free(l);
    } else {media_list_free(&u->list);u->list=*l;memset(l,0,sizeof(*l));}
}
void ui_set_filter(UiState *u,SearchFilter f) {(void)u;(void)f;}
void ui_set_search_text(UiState *u, const char *s) {(void)u;(void)s;}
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
    HttpResult r=fetch();handle_next_job_result(a,&r);if(r.data)r.free_data(r.data);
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
bool http_post_json(CURL *c, const char *url, const char *body, const char *const *h,
                    size_t count, size_t max, HttpResponse *r) {
    (void)c;(void)url;(void)body;(void)h;(void)count;(void)max;(void)r;assert(false);return false;
}
void http_response_free(HttpResponse *r) {free(r->data);}
void http_pool_post_progress(HttpPool *p, HttpJobType t, uint64_t g, const char *s) {
    (void)p;(void)t;(void)g;(void)s;
}
int main(int argc, char **argv) {
    if(argc==2 && !strcmp(argv[1],"--assert-failure")) {assert(false);}
    assert(argc==1);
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
    event(&wl,MPV_EVENT_QUEUE_OVERFLOW);assert(request);finish(&a);
    int overflow_watched=ui.watched;handle_next_job_result(&a,&overflow);
    overflow.free_data(overflow.data);assert(ui.watched==overflow_watched);
    /* Out-of-order completion and a local transition before its events drain. */
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);HttpResult old=fetch();
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);finish(&a);
    watched=ui.watched;handle_next_job_result(&a,&old);old.free_data(old.data);assert(ui.watched==watched);
    entry++;event(&wl,MPV_EVENT_FILE_LOADED);old=fetch();entry++;
    handle_next_job_result(&a,&old);old.free_data(old.data);assert(ui.watched==watched);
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
    (void)m;(void)n;(void)f;(void)v;return 0;
}
int mpv_command(mpv_handle *m,const char **a) {(void)m;(void)a;assert(false);return -1;}
int mpv_observe_property(mpv_handle *m,uint64_t u,const char *n,mpv_format f) {
    (void)m;(void)u;(void)n;(void)f;return 0;
}
int mpv_unobserve_property(mpv_handle *m,uint64_t u) {(void)m;(void)u;return 0;}
void mpv_free_node_contents(mpv_node *n) {(void)n;}
