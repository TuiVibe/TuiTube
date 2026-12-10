
#include "app.h"
#include "regression_support.h"
#include <stdarg.h>
#include <sys/stat.h>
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
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/app.c"
#pragma GCC diagnostic pop
#undef history_store_load
#undef history_store_record
#undef history_store_remove
struct UiState {
    MediaList list; MediaItem detail; ssize_t selected; double scroll;
    char status[256], search[128]; int detail_updates; SearchFilter filter;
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
void ui_set_filter(UiState *u,SearchFilter f) {u->filter=f;}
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

const MediaItem *ui_get_detail_item(const UiState *u) { return ui_get_selected_item(u); }

int main(void) {
    char directory[4096];regression_temp_dir(directory,sizeof(directory));UiState u={0};AppState a={.ui=&u,.has_view=true};
    int path_len=snprintf(a.cfg.config_dir,sizeof(a.cfg.config_dir),"%s",directory);
    assert(path_len>=0 && (size_t)path_len<sizeof(a.cfg.config_dir));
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
    MediaItem search_channel={.kind=ITEM_CHANNEL,.id="UCsearch",.title="Search"};
    assert(media_list_append_copy(&u.list,&search_channel));
    a.view_mode=MODE_SEARCH;
    a.last_filter=(SearchFilter){SORT_UPLOAD_DATE,TYPE_VIDEO,true};
    push_current_nav(&a);
    a.last_filter=(SearchFilter){SORT_RELEVANCE,TYPE_ALL,false};
    int before_back=submissions;
    cb_navigate_back(&a);
    assert(submissions==before_back);
    assert(u.filter.sort==SORT_UPLOAD_DATE && u.filter.type==TYPE_VIDEO && u.filter.live_only);
    FavoriteItem favorite = {.kind=ITEM_CHANNEL, .id="UCfavorite", .title="Favorite"};
    FavoriteItem second = {.kind=ITEM_PLAYLIST, .id="PLsecond", .title="Second"};
    assert(favlist_add(&a.favs, &favorite) && favlist_add(&a.favs, &second));
    a.view_mode=MODE_FAVORITES;
    refresh_favorites(&a, second.id, second.kind, 0, 0);
    assert(u.selected==1);
    push_current_nav(&a);
    size_t favorite_depth=a.nav_stack.count;
    a.favorites_load_failed=true;
    cb_toggle_favorite(&a);
    assert(a.favs.count==2 && u.list.count==2);
    a.favorites_load_failed=false;
    char *favorite_file=favlist_path(&a);
    assert(favorite_file);
    assert(mkdir(favorite_file,0700)==0);
    cb_toggle_favorite(&a);
    assert(a.favs.count==2 && u.list.count==2);
    assert(strstr(u.status,"Could not save"));
    assert(rmdir(favorite_file)==0);
    cb_toggle_favorite(&a);
    assert(a.favs.count==1 && u.list.count==1 && u.selected==0);
    assert(a.nav_stack.count==favorite_depth);
    cb_navigate_back(&a);
    assert(u.list.count==1 && u.selected==0 && !strcmp(u.list.items[0].id,favorite.id));
    cb_toggle_favorite(&a);
    assert(!a.favs.count && !u.list.count && u.selected==-1);
    FavoriteList disk={0};
    assert(favlist_load(&disk,favorite_file) && !disk.count);
    favlist_free(&disk);favlist_free(&a.favs);assert(unlink(favorite_file)==0);free(favorite_file);
    history_free(&persisted);history_free(&a.history);history_store_close(a.history_store);
    nav_stack_free(&a.nav_stack);media_list_free(&u.list);free(a.last_query);
    free(a.last_browse_id);free(a.last_browse_params);free(a.last_next_video_id);free(a.last_heading);
    regression_remove_dir(directory);
    return 0;
}
