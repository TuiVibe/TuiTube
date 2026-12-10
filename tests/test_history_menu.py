#!/usr/bin/env python3
"""Run a small ASan/UBSan probe against the real history-menu implementation."""
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent

PROBE = r'''
#include "ui.c"
#include "model.c"
#include "util.c"
#include "config.c"
#include "player.c"
#include <assert.h>

static int callbacks;
static void callback_item(void *ctx, size_t index) {(void)ctx; (void)index; callbacks++;}
static void callback_video(void *ctx, const MediaItem *item) {(void)ctx; (void)item; callbacks++;}
static void callback_void(void *ctx) {(void)ctx; callbacks++;}
static void callback_remove(void *ctx, const char *id) {(void)ctx; (void)id; callbacks++;}
void wayland_request_redraw(WaylandApp *wl) {(void)wl;}
void wayland_set_cursor(WaylandApp *wl, TtCursorShape shape) {(void)wl; (void)shape;}

static void assert_label_order(const CtxMenu *m, const char *const *labels, size_t count) {
    assert(m->count == count);
    for (size_t i = 0; i < count; i++) assert(strcmp(m->labels[i], labels[i]) == 0);
    for (size_t i = 0; i < m->count; i++) assert(strcmp(m->labels[i], "Autoplay") != 0);
}

int main(void) {
    TuiTubeConfig cfg = {0};
    cfg.scale = 1.0; cfg.font_size = 13; cfg.thumb_size = 72;
    cfg.original_titles = false; cfg.theme_name = "dark"; cfg.font = tt_strdup("Sans");
    FavoriteList favs = {0};
    HistoryList history = {0};
    UiState ui = {0};
    ui.cfg = &cfg; ui.favs = &favs; ui.history = &history;
    PangoContext *pctx = pango_font_map_create_context(PANGO_FONT_MAP(pango_cairo_font_map_get_default()));
    ui.measure_pl = pango_layout_new(pctx);
    g_object_unref(pctx);
    UiCallbacks cbs = {
        .on_activate_item = callback_item, .on_play_separate = callback_video,
        .on_play_playlist = callback_void, .on_download_video = callback_void,
        .on_view_channel = callback_void, .on_view_recommended = callback_void,
        .on_toggle_favorite = callback_void, .on_mark_watched = callback_video,
        .on_remove_history = callback_remove,
    };
    ui.cbs = cbs;

    MediaItem video = {0};
    video.kind = ITEM_VIDEO; snprintf(video.id, sizeof(video.id), "video-menu");
    video.title = tt_strdup("Video"); video.description = tt_strdup("Description");
    video.author_id = tt_strdup("channel-menu");
    assert(media_list_append_copy(&ui.list, &video));
    media_item_free_fields(&video);

    build_ctx_menu(&ui, &ui.list.items[0], 2.0, 2.0, false);
    const char *row_labels[] = {
        "Play Video", "Open mpv in new window", "Add channel to Favorites",
        "Mark as watched", "View Channel", "Recommended Videos", "Download Video",
        "Copy URL", "Copy Title"
    };
    assert_label_order(&ui.ctx_menu, row_labels, sizeof(row_labels) / sizeof(row_labels[0]));
    assert(ui.ctx_menu.count <= CTX_MENU_CAP);
    assert(ui.ctx_menu.separator_before[2]);
    assert(ui.ctx_menu.separator_before[4]);
    assert(ui.ctx_menu.separator_before[6]);

    history.items = calloc(1, sizeof(*history.items));
    history.count = history.cap = 1;
    snprintf(history.items[0].video_id, sizeof(history.items[0].video_id), "%s", "video-menu");
    build_ctx_menu(&ui, &ui.list.items[0], 2.0, 2.0, false);
    const char *history_labels[] = {
        "Play Video", "Open mpv in new window", "Add channel to Favorites",
        "View Channel", "Recommended Videos", "Download Video", "Copy URL", "Copy Title",
        "Remove from watch history"
    };
    assert_label_order(&ui.ctx_menu, history_labels, sizeof(history_labels) / sizeof(history_labels[0]));

    MediaItem changed = {0};
    changed.kind = ITEM_VIDEO; snprintf(changed.id, sizeof(changed.id), "replacement");
    media_item_free_fields(&ui.list.items[0]);
    assert(media_list_append_copy(&ui.list, &changed));
    size_t index = 0;
    assert(ctx_target_item(&ui, &index) == NULL);

    MediaItem playlist = {0};
    playlist.kind = ITEM_PLAYLIST; snprintf(playlist.id, sizeof(playlist.id), "playlist-menu");
    playlist.title = tt_strdup("Playlist"); playlist.author_id = tt_strdup("channel-menu");
    build_ctx_menu(&ui, &playlist, 2.0, 2.0, false);
    assert(ui.ctx_menu.count >= 3);
    assert(strcmp(ui.ctx_menu.labels[0], "Open Playlist") == 0);
    assert(strcmp(ui.ctx_menu.labels[1], "Play Playlist") == 0);
    assert(strcmp(ui.ctx_menu.labels[2], "Add playlist to Favorites") == 0);

    MediaItem channel = {.kind=ITEM_CHANNEL,.id="channel-menu",.title="Channel"};
    build_ctx_menu(&ui,&channel,2,2,false);
    const char *channel_labels[]={"View Channel","Add channel to Favorites","Copy URL","Copy Title"};
    assert_label_order(&ui.ctx_menu,channel_labels,4);
    FavoriteItem fav={.kind=ITEM_CHANNEL,.id="channel-menu",.title="Channel"};
    assert(favlist_add(&favs,&fav));
    build_ctx_menu(&ui,&channel,2,2,false);
    assert(!strcmp(ui.ctx_menu.labels[1],"Remove channel from Favorites"));
    ui.cbs=(UiCallbacks){0};build_ctx_menu(&ui,&channel,2,2,false);
    const char *copy_labels[]={"Copy URL","Copy Title"};assert_label_order(&ui.ctx_menu,copy_labels,2);
    ui.cbs=cbs;

    ui.detail_item=(MediaItem){.kind=ITEM_VIDEO,.id="maximum",.title=tt_strdup("Full menu"),
        .author_id=tt_strdup("channel-menu"),.description=tt_strdup("Description")};
    ui.has_detail_item=true;
    ui.text_selection_field=TEXT_SELECTION_TITLE;
    ui.text_selection_anchor=0;ui.text_selection_extent=4;
    snprintf(ui.text_selection_item_id,sizeof(ui.text_selection_item_id),"maximum");
    ui.text_selection_source_len=strlen(ui.detail_item.title);
    ui.text_selection_source_hash=detail_text_hash(ui.detail_item.title,strlen(ui.detail_item.title));
    build_ctx_menu(&ui,&ui.detail_item,2,2,true);
    assert(ui.ctx_menu.count==11 && ui.ctx_menu.actions[7]==CTX_ACT_COPY_SELECTION);
    assert(!strcmp(ui.ctx_menu.labels[10],"Copy Description"));
    for(size_t i=1;i<ui.ctx_menu.count;i++)if(ui.ctx_menu.separator_before[i]){
        Rect a=ui.ctx_menu.item_rects[i-1],b=ui.ctx_menu.item_rects[i];
        assert(b.y>a.y+a.h);
    }
    ui.win_w=320;ui.win_h=220;cfg.font_size=28;
    build_ctx_menu(&ui,&ui.detail_item,310,210,true);
    assert(ui.ctx_menu.box.y+ui.ctx_menu.box.h<=220 && ui.ctx_menu.count==11);
    ui_mark_video_watched(&ui,"maximum");assert(ui.detail_item.watched);
    media_item_free_fields(&ui.detail_item);favlist_free(&favs);

    media_item_free_fields(&playlist); media_list_free(&ui.list); history_free(&history);
    g_object_unref(ui.measure_pl); free(cfg.font);
    pango_cairo_font_map_set_default(NULL); FcFini();
    return 0;
}
'''

CONTROLLER = r'''
#include "app.h"
#include <assert.h>
#include <stdarg.h>
static bool fail_load, fail_write;
static bool load_history(HistoryStore *s, HistoryList *h) {
    return !fail_load && history_store_load(s, h);
}
static bool record_history(HistoryStore *s, const MediaItem *i, int64_t t) {
    return !fail_write && history_store_record(s, i, t);
}
static bool remove_history(HistoryStore *s, const char *id) {
    return !fail_write && history_store_remove(s, id);
}
#define history_store_load load_history
#define history_store_record record_history
#define history_store_remove remove_history
#include "app.c"
#undef history_store_load
#undef history_store_record
#undef history_store_remove
struct UiState {
    MediaList list; MediaItem detail; ssize_t selected; double scroll;
    char status[256], search[128]; int detail_updates;
};
static uint64_t active_detail;
static int submissions;
static char requested_detail[72];
void http_pool_set_active_gen(HttpPool *p, uint64_t g) {(void)p;(void)g;}
void http_pool_set_active_detail_gen(HttpPool *p, uint64_t g) {(void)p;active_detail=g;}
bool http_pool_submit(HttpPool *p,HttpJobType t,uint64_t g,void *a,HttpWorkFn f,HttpFreeFn fa,HttpFreeFn fr) {
    (void)p;(void)g;(void)f;(void)fr; submissions++;
    if(t==JOB_DETAIL)snprintf(requested_detail,sizeof(requested_detail),"%s",((NextJobReq *)a)->video_id);
    fa(a);return true;
}
bool http_pool_should_cancel(HttpPool *p,uint64_t g) {(void)p;(void)g;return false;}
bool http_pool_should_cancel_detail(HttpPool *p,uint64_t g) {(void)p;(void)g;return false;}
void http_pool_post_progress(HttpPool *p,HttpJobType t,uint64_t g,const char *s) {(void)p;(void)t;(void)g;(void)s;}
bool http_request(CURL *c,const char *url,const char *body,const char **h,size_t n,size_t max,HttpResponse *r) {
    (void)c;(void)url;(void)body;(void)h;(void)n;(void)max;(void)r;assert(false);return false;
}
bool http_get(CURL *c,const char *url,size_t max,HttpResponse *r) {
    (void)c;(void)url;(void)max;(void)r;assert(false);return false;
}
bool http_post_json(CURL *c,const char *url,const char *body,const char *const *h,size_t n,size_t max,HttpResponse *r) {
    (void)c;(void)url;(void)body;(void)h;(void)n;(void)max;(void)r;assert(false);return false;
}
void http_response_free(HttpResponse *r) {free(r->data);}
void wayland_request_redraw(WaylandApp *w) {(void)w;}
void ui_set_status(UiState *u,const char *fmt,...) {
    va_list a;va_start(a,fmt);vsnprintf(u->status,sizeof(u->status),fmt,a);va_end(a);
}
void ui_set_busy(UiState *u,bool b) {(void)u;(void)b;}
void ui_set_error(UiState *u,const char *e) {(void)u;(void)e;}
void ui_set_nav_state(UiState *u,UiViewKind k,bool b) {(void)u;(void)k;(void)b;}
void ui_set_channel_tabs(UiState *u,bool a,bool b) {(void)u;(void)a;(void)b;}
void ui_set_loading_more(UiState *u,bool b) {(void)u;(void)b;}
MediaList *ui_get_list(UiState *u) {return &u->list;}
ssize_t ui_get_selected_index(const UiState *u) {return u->selected;}
double ui_get_list_scroll(const UiState *u) {return u->scroll;}
const MediaItem *ui_get_selected_item(const UiState *u) {
    return u->selected >= 0 && (size_t)u->selected < u->list.count ? &u->list.items[u->selected] : NULL;
}
void ui_set_search_text(UiState *u,const char *s) {snprintf(u->search,sizeof(u->search),"%s",s?s:"");}
void ui_set_list(UiState *u,MediaList *l,bool append) {
    assert(!append);media_list_free(&u->list);u->list=*l;memset(l,0,sizeof(*l));
}
void ui_restore_list_state(UiState *u,MediaList *l,ssize_t i,double scroll) {
    ui_set_list(u,l,false);
    u->selected=u->list.count ? (i<0 ? 0 : i>=(ssize_t)u->list.count ? (ssize_t)u->list.count-1:i) : -1;
    u->scroll=scroll;
}
void ui_mark_video_watched(UiState *u,const char *id) {
    for(size_t i=0;i<u->list.count;i++) if(!strcmp(u->list.items[i].id,id))u->list.items[i].watched=true;
}
void ui_refresh_watched(UiState *u) {(void)u;}
void ui_set_detail_item(UiState *u,const MediaItem *d) {(void)d;u->detail_updates++;}
bool ui_set_detail_original_title(UiState *u,const char *id,const char *t) {(void)u;(void)id;(void)t;return false;}

int main(int argc,char **argv) {
    assert(argc==2);UiState u={0};AppState a={.ui=&u,.has_view=true};
    snprintf(a.cfg.config_dir,sizeof(a.cfg.config_dir),"%s",argv[1]);
    a.cfg.save_history=false;a.view_mode=MODE_SEARCH;
    MediaItem one={.kind=ITEM_VIDEO,.id="one",.title="Match one"};
    MediaItem two={.kind=ITEM_VIDEO,.id="two",.title="Match two"};
    MediaItem other={.kind=ITEM_VIDEO,.id="other",.title="Other"};
    assert(media_list_append_copy(&u.list,&one));
    cb_mark_watched(&a,&u.list.items[0]);
    assert(history_contains(&a.history,"one") && u.list.items[0].watched);
    assert(!a.playback && submissions==0 && !a.cfg.save_history);
    int64_t watched=a.history.items[0].watched_at;
    cb_mark_watched(&a,&u.list.items[0]);
    assert(a.history.count==1 && a.history.items[0].watched_at==watched);
    cb_mark_watched(&a,&two);cb_mark_watched(&a,&other);
    a.view_mode=MODE_HISTORY;a.last_query=tt_strdup("Match");
    ui_set_search_text(&u,"Match");show_history_results_preserving(&a,a.last_query,"two",0,25);
    assert(u.list.count==2 && !strcmp(u.list.items[u.selected].id,"two"));
    push_current_nav(&a);
    size_t depth=a.nav_stack.count;
    uint64_t old_generation=a.detail_gen;
    int before_remove=submissions;
    cb_remove_history(&a,u.list.items[u.selected].id);
    assert(submissions==before_remove+1);
    assert(!strcmp(requested_detail,"one"));
    assert(!history_contains(&a.history,"two") && u.list.count==1);
    assert(!strcmp(u.search,"Match") && u.scroll==25 && a.nav_stack.count==depth);
    assert(a.detail_gen>old_generation && active_detail==a.detail_gen);
    NextJobRes stale={.ok=true};snprintf(stale.details.id,sizeof(stale.details.id),"two");
    HttpResult late={.data=&stale,.request_gen=old_generation};
    handle_next_job_result(&a,&late);assert(!u.detail_updates);
    cb_navigate_back(&a);assert(u.list.count==1 && !history_contains(&a.history,"two"));
    assert(!strcmp(a.last_query,"Match") && a.nav_stack.count==0);
    fail_write=true;cb_remove_history(&a,"one");
    assert(history_contains(&a.history,"one") && !strcmp(u.status,"Could not remove from watch history"));
    fail_write=false;fail_load=true;cb_remove_history(&a,"one");
    assert(!history_contains(&a.history,"one") && !u.list.count && u.selected==-1);
    assert(!strcmp(u.status,"Removed from watch history; could not refresh history"));
    cb_mark_watched(&a,&one);
    assert(!strcmp(u.status,"Saved watch history; could not refresh history"));
    fail_load=false;assert(refresh_history(&a) && history_contains(&a.history,"one"));
    fail_write=true;cb_mark_watched(&a,&two);
    assert(!strcmp(u.status,"Could not save watch history") && !history_contains(&a.history,"two"));
    HistoryList persisted={0};assert(history_store_load(a.history_store,&persisted));
    assert(history_contains(&persisted,"one") && history_contains(&persisted,"other"));
    assert(!history_contains(&persisted,"two"));
    history_free(&persisted);history_free(&a.history);history_store_close(a.history_store);
    nav_stack_free(&a.nav_stack);media_list_free(&u.list);free(a.last_query);
    free(a.last_browse_id);free(a.last_browse_params);free(a.last_next_video_id);free(a.last_heading);
    return 0;
}
'''

POLICY = r'''
#include "app.h"
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#define INNERTUBE_MAX_JSON (16u * 1024u * 1024u)
static int browse_calls, rss_calls;
static void candidates(MediaList *l) {
    const char *ids[]={"short","member","normal","old"};
    for(int i=0;i<4;i++) {
        MediaItem it={.kind=ITEM_VIDEO,.is_short=i==0,.is_members_only=i==1,
            .published_epoch=i==3 ? 1:1000};
        snprintf(it.id,sizeof(it.id),"%s",ids[i]);assert(media_list_append_copy(l,&it));
    }
    l->continuation_token=tt_strdup("next-page");
}
static bool fake_browse(CURL *c,const char *id,const char *params,const char *cont,
    MediaList *l,char *err,size_t cap) {
    (void)c;(void)id;(void)cont;(void)err;(void)cap;browse_calls++;
    if(params && !strcmp(params,INNERTUBE_CHAN_STREAMS_PARAMS)) {
        MediaItem live={.kind=ITEM_VIDEO,.id="live",.is_live=true,.published_epoch=1000};
        assert(media_list_append_copy(l,&live));
    } else candidates(l);
    return true;
}
static bool fake_search(CURL *c,const char *q,SearchFilter f,const char *cont,
    MediaList *l,char *err,size_t cap) {
    (void)c;(void)q;(void)f;(void)cont;(void)err;(void)cap;candidates(l);return true;
}
static bool fake_next(CURL *c,const char *id,const char *cont,MediaItem *d,
    MediaList *l,char *err,size_t cap) {
    (void)c;(void)cont;(void)err;(void)cap;
    if(d){d->kind=ITEM_VIDEO;snprintf(d->id,sizeof(d->id),"%s",id);}
    if(l)candidates(l);return true;
}
static bool fake_get(CURL *c,const char *url,size_t max,HttpResponse *r) {
    (void)c;(void)url;(void)max;rss_calls++;
    const char *xml="<feed><entry><yt:videoId>rss-short</yt:videoId><title>Unknown</title></entry></feed>";
    *r=(HttpResponse){.status_code=200,.data=tt_strdup(xml),.len=strlen(xml)};return true;
}
void http_response_free(HttpResponse *r){free(r->data);}
bool http_pool_should_cancel(HttpPool *p,uint64_t g){(void)p;(void)g;return false;}
bool http_pool_should_cancel_detail(HttpPool *p,uint64_t g){(void)p;(void)g;return false;}
void http_pool_post_progress(HttpPool *p,HttpJobType t,uint64_t g,const char *m){(void)p;(void)t;(void)g;(void)m;}
#define innertube_browse fake_browse
#define http_get fake_get
FEED_FUNCTION
#undef http_get
#define innertube_search fake_search
#define innertube_next fake_next
#include "app.c"
#undef innertube_browse
#undef innertube_search
#undef innertube_next
static void *submitted;
static HttpFreeFn free_submitted;
bool http_pool_submit(HttpPool *p,HttpJobType t,uint64_t g,void *a,HttpWorkFn f,HttpFreeFn fa,HttpFreeFn fr){
    (void)p;(void)t;(void)g;(void)f;(void)fr;assert(!submitted);submitted=a;free_submitted=fa;return true;
}
void http_pool_set_active_gen(HttpPool *p,uint64_t g){(void)p;(void)g;}
void http_pool_set_active_detail_gen(HttpPool *p,uint64_t g){(void)p;(void)g;}
struct UiState {MediaList list;};
void ui_set_list(UiState *u,MediaList *l,bool append){assert(!append);media_list_free(&u->list);u->list=*l;media_list_init(l);}
MediaList *ui_get_list(UiState *u){return &u->list;}
ssize_t ui_get_selected_index(const UiState *u){(void)u;return -1;}
double ui_get_list_scroll(const UiState *u){(void)u;return 0;}
void ui_set_busy(UiState *u,bool b){(void)u;(void)b;}
void ui_set_error(UiState *u,const char *s){(void)u;(void)s;}
void ui_set_status(UiState *u,const char *fmt,...){(void)u;(void)fmt;}
void ui_set_nav_state(UiState *u,UiViewKind k,bool b){(void)u;(void)k;(void)b;}
void ui_set_channel_tabs(UiState *u,bool a,bool b){(void)u;(void)a;(void)b;}
void ui_set_search_text(UiState *u,const char *s){(void)u;(void)s;}
bool http_request(CURL *c,const char *url,const char *body,const char **h,size_t n,size_t max,HttpResponse *r){
    (void)c;(void)url;(void)body;(void)h;(void)n;(void)max;(void)r;assert(false);return false;
}
bool http_get(CURL *c,const char *url,size_t max,HttpResponse *r){return fake_get(c,url,max,r);}
bool http_post_json(CURL *c,const char *url,const char *body,const char *const *h,size_t n,size_t max,HttpResponse *r){
    (void)c;(void)url;(void)body;(void)h;(void)n;(void)max;(void)r;assert(false);return false;
}
int main(void){
    UiState u={0};AppState a={.ui=&u};
    FavoriteItem fav={.kind=ITEM_CHANNEL,.id="UCtest",.title="Channel"};
    assert(favlist_add(&a.favs,&fav));
    for(int general=0;general<2;general++)for(int feed=0;feed<2;feed++) {
        a.cfg.hide_shorts=general;a.cfg.feed_hide_shorts=feed;
        a.cfg.feed_use_rss=true;a.cfg.max_feed_videos_per_channel=3;
        run_feed_internal(&a,false);
        FeedJobReq *fr=submitted;
        assert(fr->hide_shorts==(bool)feed && fr->use_rss);
        browse_calls=rss_calls=0;
        ListJobRes *res=run_feed_job(NULL,fr,1,NULL);assert(res->ok);
        assert(rss_calls==(feed?0:1) && browse_calls==(feed?2:0));
        if(feed)for(size_t i=0;i<res->list.count;i++)assert(!res->list.items[i].is_short);
        assert(a.cfg.feed_use_rss);free_list_res(res);free_submitted(submitted);submitted=NULL;
        for(int continuation=0;continuation<2;continuation++) {
            SearchJobReq sr={.hide_shorts=general,.hide_members_only=true,.append=continuation,
                .continuation=continuation?"next":NULL};
            res=run_search_job(NULL,&sr,1,NULL);assert(res->ok && res->append==(bool)continuation);
            assert(res->list.count==(general?2:3));
            assert(!strcmp(res->list.continuation_token,"next-page"));free_list_res(res);
            BrowseJobReq br={.browse_id="VLtest",.hide_shorts=general,.hide_members_only=true,
                .continuation=continuation?"next":NULL};
            res=run_browse_job(NULL,&br,1,NULL);assert(res->ok && res->list.count==(general?2:3));free_list_res(res);
            NextJobReq nr={.video_id="direct-short",.direct_video=true,.direct_short=true,
                .load_list=true,.hide_shorts=general,.hide_members_only=true};
            NextJobRes *next=run_next_job(NULL,&nr,1,NULL);
            assert(next->ok && next->recommended.count==(general?3:4));
            assert(next->recommended.items[0].is_short && !strcmp(next->recommended.items[0].id,"direct-short"));
            free_next_res(next);
        }
        run_search_query(&a,"query",(SearchFilter){0},false);
        assert(((SearchJobReq *)submitted)->hide_shorts==(bool)general);
        free_submitted(submitted);submitted=NULL;
    }
    for(int playlist=0;playlist<2;playlist++) {
        a.favs.items[0].kind=playlist?ITEM_PLAYLIST:ITEM_CHANNEL;
        FeedJobReq fr={.favs_copy=a.favs,.hide_shorts=true,.hide_members_only=true,
            .max_per_ch=playlist?1:2,.max_age_sec=100};
        ListJobRes *res=run_feed_job(NULL,&fr,1,NULL);assert(res->ok);
        /* Use fixed now to verify age without the worker clock. */
        free_list_res(res);MediaList l={0};char err[64]={0};
        assert(innertube_fetch_feed(NULL,&a.favs,true,playlist?1:2,100,1050,true,true,&l,NULL,0,err,sizeof(err)));
        assert(l.count==(playlist?1:2));
        assert(!strcmp(l.items[0].id,playlist?"normal":"live"));
        if(!playlist)assert(!strcmp(l.items[1].id,"normal"));
        media_list_free(&l);
    }
    favlist_free(&a.favs);free(a.last_query);free(a.last_heading);
    free(a.last_browse_id);free(a.last_browse_params);free(a.last_next_video_id);
    return 0;
}
'''

packages = ["cairo", "pangocairo", "fontconfig", "glib-2.0", "libcurl", "yyjson", "sqlite3", "xkbcommon"]
flags = shlex.split(subprocess.check_output(["pkg-config", "--cflags", "--libs", *packages], text=True))
with tempfile.TemporaryDirectory(prefix="tuitube-menu-", dir=ROOT / "build") as directory:
    source = Path(directory) / "probe.c"
    binary = Path(directory) / "probe"
    source.write_text(PROBE)
    subprocess.run([
        "cc", "-std=c17", "-D_POSIX_C_SOURCE=200809L", "-D_XOPEN_SOURCE=700", "-Isrc", "-Ibuild", "-Ibuild/gen",
        "-O1", "-g", "-ffunction-sections", "-fdata-sections", "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer", "-Wl,--gc-sections", str(source), "-o", str(binary),
        *flags, "-lpthread", "-lm", "-ldl",
    ], cwd=ROOT, check=True)
    subprocess.run([str(binary)], cwd=ROOT, check=True)
with tempfile.TemporaryDirectory(prefix="tuitube-history-controller-", dir=ROOT / "build") as directory:
    source, binary = Path(directory)/"controller.c", Path(directory)/"controller"
    source.write_text(CONTROLLER)
    subprocess.run([
        "cc", "-std=c17", "-D_POSIX_C_SOURCE=200809L", "-Isrc", "-O1", "-g",
        "-ffunction-sections", "-fdata-sections", "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer", "-Wl,--gc-sections", str(source),
        *[str(ROOT/"src"/s) for s in ["model.c","util.c","history_store.c","innertube.c","config.c","player.c","sponsorblock.c"]],
        "-o", str(binary), *flags, "-lpthread", "-lm", "-ldl",
    ], cwd=ROOT, check=True)
    subprocess.run([str(binary),directory],cwd=ROOT,check=True)
feed_source = (ROOT/"src/innertube.c").read_text()
feed_start = feed_source.index("bool innertube_fetch_feed(")
feed_function = feed_source[feed_start:feed_source.index("\n}\n",feed_start)+3]
with tempfile.TemporaryDirectory(prefix="tuitube-policy-",dir=ROOT/"build") as directory:
    source,binary=Path(directory)/"policy.c",Path(directory)/"policy"
    source.write_text(POLICY.replace("FEED_FUNCTION",feed_function))
    original=Path(directory)/"innertube-original.c"
    original.write_text('#define innertube_fetch_feed baseline_fetch_feed\n#include "innertube.c"\n')
    subprocess.run([
        "cc","-std=c17","-D_POSIX_C_SOURCE=200809L","-Isrc","-O1","-g",
        "-ffunction-sections","-fdata-sections","-fsanitize=address,undefined",
        "-fno-omit-frame-pointer","-Wl,--gc-sections",str(source),
        str(original),*[str(ROOT/"src"/s) for s in ["model.c","util.c","config.c","player.c","history_store.c"]],
        "-o",str(binary),*flags,"-lpthread","-lm","-ldl",
    ],cwd=ROOT,check=True)
    subprocess.run([str(binary)],cwd=ROOT,check=True)
print("history/menu UI, controller, and Shorts/Feed policy regressions passed")
