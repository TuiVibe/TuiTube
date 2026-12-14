
#include "app.h"
#include "regression_support.h"
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <yyjson.h>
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
    if(l)candidates(l);
    return true;
}
static bool fake_get(CURL *c,const char *url,size_t max,HttpResponse *r) {
    (void)c;(void)max;assert(strstr(url,"/feeds/videos.xml?"));rss_calls++;
    if (strstr(url,"=UCoffline")) { *r=(HttpResponse){0}; return false; }
    if (strstr(url,"=UCmissing")) { *r=(HttpResponse){.status_code=200}; return true; }
    const char *xml="<feed><entry><yt:videoId>rss-short</yt:videoId><title>Unknown</title></entry></feed>";
    if (strstr(url,"=UCinvalid")) xml="upstream error";
    if (strstr(url,"=UCempty")) xml="<feed xmlns='http://www.w3.org/2005/Atom'></feed>";
    *r=(HttpResponse){.status_code=strstr(url,"=UCfail")?503:200,.data=tt_strdup(xml),.len=strlen(xml)};
    return true;
}
void http_response_free(HttpResponse *r){free(r->data);}
struct HttpPool { size_t remaining; };
bool http_pool_should_cancel(HttpPool *p,uint64_t g){
    (void)g;
    if (!p) return false;
    if (!p->remaining) return true;
    p->remaining--;
    return false;
}
bool http_pool_should_cancel_detail(HttpPool *p,uint64_t g){(void)p;(void)g;return false;}
void http_pool_post_progress(HttpPool *p,HttpJobType t,uint64_t g,const char *m){(void)p;(void)t;(void)g;(void)m;}
#define innertube_browse fake_browse
#define innertube_search fake_search
#define innertube_next fake_next
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/app.c"
#pragma GCC diagnostic pop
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
struct UiState {MediaList list; char error[256], status[256]; bool busy;};
void ui_set_list(UiState *u,MediaList *l,bool append){assert(!append);media_list_free(&u->list);u->list=*l;media_list_init(l);}
MediaList *ui_get_list(UiState *u){return &u->list;}
const MediaItem *ui_get_selected_item(const UiState *u){(void)u;return NULL;}
ssize_t ui_get_selected_index(const UiState *u){(void)u;return -1;}
double ui_get_list_scroll(const UiState *u){(void)u;return 0;}
void ui_set_busy(UiState *u,bool b){u->busy=b;}
void ui_set_error(UiState *u,const char *s){snprintf(u->error,sizeof(u->error),"%s",s?s:"");}
void ui_set_playback_notice(UiState *u, const char *s) {(void)u;(void)s;}
void ui_set_now_playing(UiState *u, uint64_t session, const char *id, const char *title) {
    (void)u; (void)session; (void)id; (void)title;
}
void ui_set_status(UiState *u,const char *fmt,...){
    va_list ap;va_start(ap,fmt);vsnprintf(u->status,sizeof(u->status),fmt,ap);va_end(ap);
}
void ui_set_nav_state(UiState *u,UiViewKind k,bool b){(void)u;(void)k;(void)b;}
void ui_set_channel_tabs(UiState *u,bool a,ChannelTab t,ChannelSort s){(void)u;(void)a;(void)t;(void)s;}
SearchFilter ui_get_filter(const UiState *u) {(void)u;return (SearchFilter){0};}
void ui_set_loading_more(UiState *u,bool b) {(void)u;(void)b;}
void ui_set_filter(UiState *u,SearchFilter f) {(void)u;(void)f;}
void ui_set_search_text(UiState *u,const char *s){(void)u;(void)s;}
void ui_clear_search_if_matches(UiState *u,const char *s){(void)u;(void)s;}
void ui_set_channel_search_text(UiState *u,const char *s){(void)u;(void)s;}
bool http_request(CURL *c,const char *url,const char *body,const char **h,size_t n,size_t max,HttpResponse *r){
    (void)c;(void)url;(void)body;(void)h;(void)n;(void)max;(void)r;assert(false);return false;
}
bool http_get(CURL *c,const char *url,size_t max,HttpResponse *r){return fake_get(c,url,max,r);}
bool http_post_json(CURL *c,const char *url,const char *body,const char *const *h,size_t n,size_t max,HttpResponse *r){
    (void)c;(void)h;(void)n;(void)max;
    assert(strstr(url,"/browse"));
    yyjson_doc *doc=yyjson_read(body,strlen(body),0);assert(doc);
    yyjson_val *root=yyjson_doc_get_root(doc);
    const char *id=yyjson_get_str(yyjson_obj_get(root,"browseId"));
    const char *params=yyjson_get_str(yyjson_obj_get(root,"params"));
    assert(id && (!strncmp(id,"UC",2) || !strncmp(id,"VL",2)));
    bool streams=params && !strcmp(params,INNERTUBE_CHAN_STREAMS_PARAMS);
    if(!strncmp(id,"UC",2))assert(streams || (params && !strcmp(params,INNERTUBE_CHAN_VIDEOS_PARAMS)));
    const char *json=streams ? "{\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"selected\":true,\"content\":{\"sectionListRenderer\":{\"contents\":[{\"itemSectionRenderer\":{\"contents\":[{\"videoRenderer\":{\"videoId\":\"live\",\"title\":{\"simpleText\":\"live\"},\"badges\":[{\"metadataBadgeRenderer\":{\"style\":\"BADGE_STYLE_TYPE_LIVE_NOW\"}}]}}]}}]}}}}]}}}" : "{\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"selected\":true,\"content\":{\"sectionListRenderer\":{\"contents\":[{\"itemSectionRenderer\":{\"contents\":[{\"videoRenderer\":{\"videoId\":\"short\",\"title\":{\"simpleText\":\"short\"},\"thumbnailOverlays\":[{\"thumbnailOverlayTimeStatusRenderer\":{\"style\":\"SHORTS\"}}]}},{\"videoRenderer\":{\"videoId\":\"member\",\"title\":{\"simpleText\":\"member\"},\"badges\":[{\"metadataBadgeRenderer\":{\"style\":\"BADGE_STYLE_TYPE_MEMBERS_ONLY\"}}]}},{\"videoRenderer\":{\"videoId\":\"normal\",\"title\":{\"simpleText\":\"normal\"}}},{\"videoRenderer\":{\"videoId\":\"old\",\"title\":{\"simpleText\":\"old\"}}}]}}]}}}}]}}}";
    ++browse_calls;
    bool failed = !strcmp(id,"UCfail") || !strcmp(id,"VLfail") ||
                  (streams && !strcmp(id,"UCvideosOnly")) || (!streams && !strcmp(id,"UCstreamsOnly"));
    if (!strcmp(id,"VLempty")) json="{\"contents\":{}}";
    *r=(HttpResponse){.status_code=failed?503:200,.data=tt_strdup(json),.len=strlen(json)};
    yyjson_doc_free(doc);assert(r->data);return true;
}

int main(void){
    UiState u={0};AppState a={.ui=&u};
    FavoriteItem fav={.kind=ITEM_CHANNEL,.id="UCtest",.title="Channel"};
    assert(favlist_add(&a.favs,&fav));
    char dir[PATH_MAX];regression_temp_dir(dir,sizeof(dir));
    char *path=tt_path_join(dir,"tuitube.json"),*lock=tt_asprintf("%s.lock",path);
    assert(tt_write_file_atomic(path,"{}",2));assert(config_load(&a.cfg,dir));
    for(int general=0;general<2;general++)for(int feed=0;feed<2;feed++) {
        ConfigPendingSettings p={.hide_shorts=general,.feed_hide_shorts=feed,
            .hide_members_only=true,.max_feed_age="2 weeks",.max_feed_videos_per_channel=3};
        ConfigSavePlan plan;char error[256];
        unsigned fields=(1u<<SETTING_HIDE_SHORTS)|(1u<<SETTING_FEED_HIDE_SHORTS)|
            (1u<<SETTING_HIDE_MEMBERS_ONLY)|(1u<<SETTING_FEED_AGE)|(1u<<SETTING_FEED_LIMIT);
        assert(config_settings_plan(&a.cfg,&plan,error,sizeof(error)));
        assert(config_save_settings(&a.cfg,fields,&p,&plan,error,sizeof(error))==CONFIG_SAVE_OK);
        a.cfg.feed_use_rss=true;
        run_feed_internal(&a,false);
        FeedJobReq *fr=submitted;
        assert(fr->hide_shorts==(bool)feed && fr->use_rss);
        assert(fr->hide_members_only && fr->max_per_ch==3 && fr->max_age_sec==14*86400);
        p.feed_hide_shorts=!feed;p.hide_members_only=false;
        p.max_feed_age="1 day";p.max_feed_videos_per_channel=100;
        assert(config_settings_plan(&a.cfg,&plan,error,sizeof(error)));
        assert(config_save_settings(&a.cfg,fields,&p,&plan,error,sizeof(error))==CONFIG_SAVE_OK);
        assert(fr->hide_shorts==(bool)feed && fr->hide_members_only && fr->max_per_ch==3 && fr->max_age_sec==14*86400);
        browse_calls=rss_calls=0;
        ListJobRes *res=run_feed_job(NULL,fr,1,NULL);assert(res->ok);
        assert(rss_calls==(feed?0:1) && browse_calls==(feed?2:0));
        if(feed)for(size_t i=0;i<res->list.count;i++)assert(!res->list.items[i].is_short);
        assert(a.cfg.feed_use_rss);free_list_res(res);free_submitted(submitted);submitted=NULL;
        run_feed_internal(&a,false);fr=submitted;
        assert(fr->hide_shorts==!(bool)feed && !fr->hide_members_only && fr->max_per_ch==100 && fr->max_age_sec==86400);
        free_submitted(submitted);submitted=NULL;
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
        assert(((SearchJobReq *)submitted)->hide_shorts==(bool)general &&
               !((SearchJobReq *)submitted)->hide_members_only);
        free_submitted(submitted);submitted=NULL;
    }
    for(int playlist=0;playlist<2;playlist++) {
        a.favs.items[0].kind=playlist?ITEM_PLAYLIST:ITEM_CHANNEL;
        FeedJobReq fr={.favs_copy=a.favs,.hide_shorts=true,.hide_members_only=true,
            .max_per_ch=playlist?1:2,.max_age_sec=100};
        ListJobRes *res=run_feed_job(NULL,&fr,1,NULL);assert(res->ok);
        /* Verify parser-backed Feed order/caps; epoch age filtering is checked below. */
        free_list_res(res);MediaList l={0};char err[64]={0};
        FeedFetchSummary summary;
        assert(innertube_fetch_feed(NULL,&a.favs,true,playlist?1:2,100,1050,true,true,&l,&summary,NULL,0,err,sizeof(err)));
        assert(summary.total==1 && summary.complete==1 && !summary.partial && !summary.failed && !summary.cancelled);
        assert(l.count==(playlist?1:2));
        assert(!strcmp(l.items[0].id,playlist?"normal":"live"));
        if(!playlist)assert(!strcmp(l.items[1].id,"normal"));
        media_list_free(&l);
    }
    /* A failed RSS favorite does not discard a successful source or its items. */
    FavoriteList outcomes={0};FavoriteItem outcome={.kind=ITEM_CHANNEL};
    snprintf(outcome.id,sizeof(outcome.id),"UCtest");assert(favlist_add(&outcomes,&outcome));
    snprintf(outcome.id,sizeof(outcome.id),"UCoffline");assert(favlist_add(&outcomes,&outcome));
    MediaList outcome_list={0};FeedFetchSummary summary;char outcome_err[256]={0};
    assert(innertube_fetch_feed(NULL,&outcomes,true,10,0,1050,false,false,
                                &outcome_list,&summary,NULL,0,outcome_err,sizeof(outcome_err)));
    assert(summary.total==2 && summary.complete==1 && summary.partial==0 && summary.failed==1);
    assert(outcome_list.count==1 && !strcmp(outcome_list.items[0].id,"rss-short"));
    AppState result_app={.ui=&u,.list_gen=7,.view_mode=MODE_FEED,.has_view=true};
    HttpResult result={.job_type=JOB_FEED,.request_gen=7,.data=NULL};
    ListJobRes result_data={.ok=true,.list=outcome_list,.feed=summary};result.data=&result_data;
    handle_list_job_result(&result_app,&result);
    assert(u.list.count==1 && strstr(u.status,"1 complete, 0 partial, 1 failed"));
    assert(strstr(u.error,"Some subscription feed sources"));
    media_list_free(&u.list);media_list_init(&u.list);media_list_free(&result_data.list);
    favlist_free(&outcomes);

    /* One successful channel request is partial, retaining its successful items. */
    for(int fail=0;fail<2;fail++) {
        FavoriteList one={0};outcome=(FavoriteItem){.kind=ITEM_CHANNEL};
        snprintf(outcome.id,sizeof(outcome.id),"%s",fail?"UCstreamsOnly":"UCvideosOnly");
        assert(favlist_add(&one,&outcome));outcome_list=(MediaList){0};
        assert(innertube_fetch_feed(NULL,&one,false,10,0,1050,false,false,&outcome_list,
                                    &summary,NULL,0,outcome_err,sizeof(outcome_err)));
        assert(summary.complete==0 && summary.partial==1 && summary.failed==0);
        assert(outcome_list.count>0);
        media_list_free(&outcome_list);favlist_free(&one);
    }
    /* Total failure is an error; a parseable empty result is a successful empty feed. */
    for(int empty=0;empty<2;empty++) {
        FavoriteList one={0};outcome=(FavoriteItem){.kind=empty?ITEM_PLAYLIST:ITEM_CHANNEL};
        snprintf(outcome.id,sizeof(outcome.id),"%s",empty?"VLempty":"UCfail");
        assert(favlist_add(&one,&outcome));outcome_list=(MediaList){0};
        bool ok=innertube_fetch_feed(NULL,&one,false,10,0,1050,false,false,&outcome_list,
                                     &summary,NULL,0,outcome_err,sizeof(outcome_err));
        assert(ok==(bool)empty);
        assert(summary.complete==(size_t)empty && summary.failed==(size_t)!empty);
        if(empty)assert(outcome_list.count==0);
        else assert(outcome_err[0]);
        media_list_free(&outcome_list);favlist_free(&one);
    }
    /* RSS must distinguish an empty Atom document from an upstream error page. */
    for(int empty=0;empty<2;empty++) {
        FavoriteList one={0};outcome=(FavoriteItem){.kind=ITEM_CHANNEL};
        snprintf(outcome.id,sizeof(outcome.id),"%s",empty?"UCempty":"UCinvalid");
        assert(favlist_add(&one,&outcome));outcome_list=(MediaList){0};
        bool ok=innertube_fetch_feed(NULL,&one,true,10,0,1050,false,false,&outcome_list,
                                     &summary,NULL,0,outcome_err,sizeof(outcome_err));
        assert(ok==(bool)empty && summary.complete==(size_t)empty && summary.failed==(size_t)!empty);
        if(empty)assert(outcome_list.count==0);
        media_list_free(&outcome_list);favlist_free(&one);
    }
    /* Total failures take the error state without claiming a successful load. */
    FavoriteList failed_favs={0};outcome=(FavoriteItem){.kind=ITEM_CHANNEL};
    snprintf(outcome.id,sizeof(outcome.id),"UCoffline");assert(favlist_add(&failed_favs,&outcome));
    outcome_list=(MediaList){0};
    bool fetch_ok=innertube_fetch_feed(NULL,&failed_favs,true,10,0,1050,false,false,
                                       &outcome_list,&summary,NULL,0,outcome_err,sizeof(outcome_err));
    assert(!fetch_ok && summary.failed==1 && outcome_err[0]);
    result_app=(AppState){.ui=&u,.list_gen=8,.view_mode=MODE_FEED,.has_view=true,
                         .last_heading="Subscription Feed"};
    result_data=(ListJobRes){.ok=false,.feed=summary};snprintf(result_data.error,sizeof(result_data.error),"%s",outcome_err);
    result=(HttpResult){.job_type=JOB_FEED,.request_gen=8,.data=&result_data};
    handle_list_job_result(&result_app,&result);
    assert(!strstr(u.status,"Loaded 0 items") && u.error[0] && !u.list.count);
    media_list_free(&outcome_list);media_list_free(&u.list);favlist_free(&failed_favs);
    u.error[0]=u.status[0]='\0';
    /* Cancellation counts only completed favorites and is kept out of UI failures. */
    FavoriteList cancelled={0};outcome=(FavoriteItem){.kind=ITEM_CHANNEL};
    snprintf(outcome.id,sizeof(outcome.id),"UCtest");assert(favlist_add(&cancelled,&outcome));
    snprintf(outcome.id,sizeof(outcome.id),"UCoffline");assert(favlist_add(&cancelled,&outcome));
    outcome_list=(MediaList){0};struct HttpPool pool={.remaining=1};
    assert(!innertube_fetch_feed(NULL,&cancelled,true,10,0,1050,false,false,&outcome_list,
                                 &summary,&pool,1,outcome_err,sizeof(outcome_err)));
    assert(summary.cancelled && summary.total==2 && summary.complete==1 && !summary.partial && !summary.failed);
    media_list_free(&outcome_list);favlist_free(&cancelled);

    MediaList age={0};candidates(&age);
    innertube_filter_and_sort_feed(&age,1050,100);
    assert(age.count==3);
    for(size_t i=0;i<age.count;i++)assert(strcmp(age.items[i].id,"old"));
    MediaItem unknown={.kind=ITEM_VIDEO,.id="unknown"};
    MediaItem live={.kind=ITEM_VIDEO,.id="live-old",.is_live=true,.published_epoch=1};
    assert(media_list_append_copy(&age,&unknown));assert(media_list_append_copy(&age,&live));
    innertube_filter_and_sort_feed(&age,1050,100);
    bool found_unknown=false,found_live=false;
    for(size_t i=0;i<age.count;i++) {
        found_unknown|=!strcmp(age.items[i].id,"unknown");
        found_live|=!strcmp(age.items[i].id,"live-old");
    }
    /* Known old timestamps expire even for live rows; unknown dates survive. */
    assert(found_unknown && !found_live);
    media_list_free(&age);
    config_free(&a.cfg);assert(unlink(path)==0 && unlink(lock)==0);
    free(path);free(lock);regression_remove_dir(dir);
    favlist_free(&a.favs);free(a.last_query);free(a.last_heading);
    free(a.last_browse_id);free(a.last_browse_params);free(a.last_next_video_id);
    return 0;
}

void ui_present_playing(UiState *u, MediaList *list, const MediaItem *detail) {
    (void)detail; ui_set_list(u, list, false);
}
