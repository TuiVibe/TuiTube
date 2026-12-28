#include "app.h"
#include "regression_support.h"
#include <stdarg.h>
#include <yyjson.h>

/* Allocation injection affects controller requests only, never dependencies. */
static int allocations, fail_allocation = -1;
static void *request_calloc(size_t n, size_t size) {
    if (allocations++ == fail_allocation) return NULL;
    return calloc(n, size);
}
static char *request_strdup(const char *s) {
    if (s && allocations++ == fail_allocation) return NULL;
    return tt_strdup(s);
}
#define calloc request_calloc
#define tt_strdup request_strdup
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/app.c"
#pragma GCC diagnostic pop
#undef calloc
#undef tt_strdup

#define VIDEO(id) "{\"videoRenderer\":{\"videoId\":\"" id "\",\"title\":{\"simpleText\":\"Video\"}}}"
#define PAGE(token) "{\"continuationItemViewModel\":{\"continuationCommand\":{\"innertubeCommand\":{\"continuationCommand\":{\"token\":\"" token "\"}}}}}"
#define SELECTED(rows) "{\"metadata\":{\"channelMetadataRenderer\":{\"title\":\"Fixture channel\"}},\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"selected\":true,\"content\":{\"richGridRenderer\":{\"contents\":[" rows "]}}}}]}}}"
#define RELOAD(rows) "{\"onResponseReceivedActions\":[{\"reloadContinuationItemsCommand\":{\"continuationItems\":[{\"chipBarViewModel\":{\"chips\":[]}}]}},{\"reloadContinuationItemsCommand\":{\"continuationItems\":[" rows "]}}]}"
#define CHIP(label, token) "{\"chipViewModel\":{\"text\":\"" label "\",\"tapCommand\":{\"innertubeCommand\":{\"continuationCommand\":{\"token\":\"" token "\"}}}}}"
static const char discovery[] =
    "{\"metadata\":{\"channelMetadataRenderer\":{\"title\":\"Fixture channel\"}},"
    "\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":["
    "{\"tabRenderer\":{\"content\":{\"richGridRenderer\":{\"header\":{\"chipBarViewModel\":{\"chips\":["
    CHIP("Popular", "wrong-tab") "]}}}}}},"
    "{\"tabRenderer\":{\"selected\":true,\"content\":{\"richGridRenderer\":{\"header\":{\"chipBarViewModel\":{\"chips\":["
    CHIP("Oldest", "sort-oldest") "," CHIP("Latest", "sort-latest") "," CHIP("Popular", "sort-popular")
    "]}},\"contents\":[" VIDEO("discovery-only") "," PAGE("discovery-page") "]}}}}]}}}";
static const char legacy_discovery[] =
    "{\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"selected\":true,\"content\":{"
    "\"richGridRenderer\":{\"header\":{\"chipCloudRenderer\":{\"chips\":[{\"chipCloudChipRenderer\":{"
    "\"text\":{\"simpleText\":\"Popular\"},\"navigationEndpoint\":{\"continuationCommand\":{\"token\":\"legacy-popular\"}}}}]}}}}}}]}}}";
static const char sorted[] = RELOAD(VIDEO("server-first") "," VIDEO("server-second") "," PAGE("sorted-page"));
static const char playlist[] = SELECTED(
    "{\"lockupViewModel\":{\"contentType\":\"LOCKUP_CONTENT_TYPE_PLAYLIST\",\"contentId\":\"PLcurated\","
    "\"metadata\":{\"lockupMetadataViewModel\":{\"title\":{\"content\":\"Curated\"},\"metadata\":{\"contentMetadataViewModel\":{"
    "\"metadataRows\":[{\"metadataParts\":[{\"text\":{\"content\":\"Actual creator\",\"commandRuns\":[{\"onTap\":{"
    "\"innertubeCommand\":{\"browseEndpoint\":{\"browseId\":\"UCother\"}}}}]}}]}]}}}},"
    "\"contentImage\":{\"thumbnailViewModel\":{\"image\":{\"sources\":[{\"url\":\"https://example.com/cover.jpg\"}]},"
    "\"overlays\":[{\"thumbnailBottomOverlayViewModel\":{\"badges\":[{\"thumbnailBadgeViewModel\":{\"text\":\"SHORTS\"}}]}}]}}}}"
    "," VIDEO("not-a-playlist") "," PAGE("playlist-page"));

typedef struct {
    const char *id, *params, *query, *continuation, *hl, *response;
    bool fail;
} ExpectedPost;
static ExpectedPost posts[8];
static size_t post_count, post_at;
static void expect_posts(const ExpectedPost *p, size_t n) {
    assert(post_at == post_count && n <= 8);
    memcpy(posts, p, n * sizeof(*p)); post_count = n; post_at = 0;
}
static void field(yyjson_val *root, const char *key, const char *expected) {
    yyjson_val *v = yyjson_obj_get(root, key);
    if (!expected) assert(!v);
    else { const char *s = yyjson_get_str(v); assert(s && !strcmp(s, expected)); }
}
bool http_post_json(CURL *c, const char *url, const char *body, const char *const *h,
                    size_t n, size_t max, long timeout_ms, HttpResponse *r) {
    (void)c; (void)h; (void)n; (void)max;
    assert(timeout_ms == 0);
    assert(strstr(url, "/browse?") && post_at < post_count);
    ExpectedPost *p = &posts[post_at++];
    yyjson_doc *doc = yyjson_read(body, strlen(body), 0); assert(doc);
    yyjson_val *root = yyjson_doc_get_root(doc);
    field(root, "browseId", p->id); field(root, "params", p->params);
    field(root, "query", p->query); field(root, "continuation", p->continuation);
    yyjson_val *client = yyjson_obj_get(yyjson_obj_get(root, "context"), "client");
    field(client, "hl", p->hl ? p->hl : "en");
    field(client, "gl", "US"); field(client, "clientVersion", "2.20260708.00.00");
    yyjson_doc_free(doc);
    *r = (HttpResponse){0};
    if (p->fail) { snprintf(r->error, sizeof(r->error), "synthetic transport failure"); return false; }
    r->status_code = 200; r->data = tt_strdup(p->response); r->len = strlen(p->response);
    assert(r->data); return true;
}
bool http_get(CURL *c, const char *url, size_t max, HttpResponse *r) {
    (void)c; (void)url; (void)max; (void)r; assert(false); return false;
}
bool http_request(CURL *c, const char *url, const char *body, const char **h,
                   size_t n, size_t max, HttpResponse *r) {
    (void)c; (void)url; (void)body; (void)h; (void)n; (void)max; (void)r; assert(false); return false;
}
void http_response_free(HttpResponse *r) { free(r->data); memset(r, 0, sizeof(*r)); }
bool http_pool_should_cancel(HttpPool *p, uint64_t g) { (void)p; (void)g; return false; }
bool http_pool_should_cancel_detail(HttpPool *p, uint64_t g) { (void)p; (void)g; return false; }
void http_pool_post_progress(HttpPool *p, HttpJobType t, uint64_t g, const char *s) {
    (void)p; (void)t; (void)g; (void)s;
}

struct UiState {
    MediaList list;
    ssize_t selected;
    double scroll;
    char search[512], local[512], error[256], status[256];
    bool busy, loading, channel;
    ChannelTab tab;
    ChannelSort sort;
    SearchFilter filter;
};
static void *submitted;
static HttpFreeFn free_submitted;
static HttpJobType submitted_type;
static uint64_t submitted_gen;
static int submissions;
static bool reject_submission;
static void discard_job(void) {
    if (submitted) free_submitted(submitted);
    submitted = NULL;
}
bool http_pool_submit(HttpPool *p, HttpJobType t, uint64_t g, void *arg,
                      HttpWorkFn f, HttpFreeFn fa, HttpFreeFn fr) {
    (void)p; (void)f; (void)fr;
    submissions++;
    if (t == JOB_DETAIL || reject_submission) { fa(arg); return !reject_submission; }
    discard_job(); submitted = arg; free_submitted = fa;
    submitted_type = t; submitted_gen = g; return true;
}
void http_pool_set_active_gen(HttpPool *p, uint64_t g) { (void)p; (void)g; }
void http_pool_set_active_detail_gen(HttpPool *p, uint64_t g) { (void)p; (void)g; }
void wayland_request_redraw(WaylandApp *w) { (void)w; }
void ui_set_status(UiState *u, const char *fmt, ...) {
    va_list a; va_start(a, fmt); vsnprintf(u->status, sizeof(u->status), fmt, a); va_end(a);
}
void ui_set_error(UiState *u, const char *e) { snprintf(u->error, sizeof(u->error), "%s", e ? e : ""); }
void ui_set_busy(UiState *u, bool b) { u->busy = b; }
void ui_set_loading_more(UiState *u, bool b) { u->loading = b; }
void ui_set_nav_state(UiState *u, UiViewKind k, bool b) { (void)u; (void)k; (void)b; }
void ui_set_channel_tabs(UiState *u, bool show, ChannelTab t, ChannelSort s) {
    u->channel = show; u->tab = t; u->sort = s;
}
void ui_set_search_text(UiState *u, const char *s) { snprintf(u->search, sizeof(u->search), "%s", s ? s : ""); }
void ui_clear_search_if_matches(UiState *u, const char *s) {
    if (s && *s && !strcmp(u->search,s)) ui_set_search_text(u,"");
}
void ui_set_channel_search_text(UiState *u, const char *s) { snprintf(u->local, sizeof(u->local), "%s", s ? s : ""); }
void ui_set_filter(UiState *u, SearchFilter f) { u->filter = f; }
SearchFilter ui_get_filter(const UiState *u) { return u->filter; }
MediaList *ui_get_list(UiState *u) { return &u->list; }
ssize_t ui_get_selected_index(const UiState *u) { return u->selected; }
double ui_get_list_scroll(const UiState *u) { return u->scroll; }
const MediaItem *ui_get_selected_item(const UiState *u) {
    return u->selected >= 0 && (size_t)u->selected < u->list.count ? &u->list.items[u->selected] : NULL;
}
const MediaItem *ui_get_detail_item(const UiState *u) { return ui_get_selected_item(u); }
void ui_set_detail_item(UiState *u, const MediaItem *d) { (void)u; (void)d; }
void ui_refresh_watched(UiState *u) { (void)u; }
void ui_mark_video_watched(UiState *u, const char *id) { (void)u; (void)id; }
void ui_set_now_playing(UiState *u, uint64_t session, const char *id, const char *title) {
    (void)u; (void)session; (void)id; (void)title;
}
void ui_set_list(UiState *u, MediaList *l, bool append) {
    if (!append) { media_list_free(&u->list); u->list = *l; memset(l, 0, sizeof(*l)); u->selected = u->list.count ? 0 : -1; }
    else {
        for (size_t i = 0; i < l->count; i++) assert(media_list_append_copy(&u->list, &l->items[i]));
        free(u->list.continuation_token); u->list.continuation_token = l->continuation_token;
        l->continuation_token = NULL;
    }
    u->loading = false;
}
void ui_restore_list_state(UiState *u, MediaList *l, ssize_t selected, double scroll) {
    ui_set_list(u, l, false); u->selected = selected; u->scroll = scroll;
}
void ui_present_playing(UiState *u, MediaList *l, const MediaItem *d) {
    (void)d; ui_set_list(u, l, false);
}

static void test_requests(void) {
    char error[256] = {0}; MediaList l = {0};
    innertube_set_locale("ja", "US");
    for (int s = CHANNEL_SORT_POPULAR; s <= CHANNEL_SORT_OLDEST; s++) {
        ExpectedPost p[] = {
            {.id="UCfixture", .params=INNERTUBE_CHAN_VIDEOS_PARAMS, .response=discovery},
            {.continuation=s == CHANNEL_SORT_POPULAR ? "sort-popular" : "sort-oldest", .hl="ja", .response=sorted}
        };
        expect_posts(p, 2);
        assert(innertube_browse_channel_view(NULL, "UCfixture", CHANNEL_TAB_VIDEOS, (ChannelSort)s,
            NULL, NULL, true, true, &l, error, sizeof(error)));
        assert(post_at == 2 && l.count == 2 && !strcmp(l.items[0].id, "server-first"));
        assert(!strcmp(l.items[1].id, "server-second") && !strcmp(l.continuation_token, "sorted-page"));
        assert(!strcmp(l.heading, "Fixture channel") && !strcmp(l.source_id, "UCfixture"));
        media_list_free(&l);
        ExpectedPost next = {.continuation="sorted-page", .hl="ja", .response=RELOAD(VIDEO("next"))};
        expect_posts(&next, 1);
        assert(innertube_browse_channel_view(NULL, "UCfixture", CHANNEL_TAB_VIDEOS, (ChannelSort)s,
            NULL, "sorted-page", false, false, &l, error, sizeof(error)));
        assert(post_at == 1 && l.count == 1 && !strcmp(l.items[0].id, "next"));
        media_list_free(&l);
    }
    ExpectedPost legacy[] = {
        {.id="UCfixture", .params=INNERTUBE_CHAN_VIDEOS_PARAMS, .response=legacy_discovery},
        {.continuation="legacy-popular", .hl="ja", .response=sorted}
    };
    expect_posts(legacy, 2);
    assert(innertube_browse_channel_view(NULL,"UCfixture",CHANNEL_TAB_VIDEOS,CHANNEL_SORT_POPULAR,NULL,NULL,false,false,&l,error,sizeof(error)));
    media_list_free(&l);
    ExpectedPost missing = {.id="UCfixture", .params=INNERTUBE_CHAN_VIDEOS_PARAMS, .response=SELECTED(VIDEO("unsorted"))};
    expect_posts(&missing, 1);
    assert(!innertube_browse_channel_view(NULL,"UCfixture",CHANNEL_TAB_VIDEOS,CHANNEL_SORT_OLDEST,NULL,NULL,false,false,&l,error,sizeof(error)));
    assert(!l.count && strstr(error,"unavailable") && post_at == 1); media_list_free(&l);
    const char *query = "teaser \"世界\" \\ newline\n";
    ExpectedPost search = {.id="UCfixture", .params=INNERTUBE_CHAN_SEARCH_PARAMS, .query=query, .hl="ja",
        .response=SELECTED(VIDEO("match") ",{\"playlistRenderer\":{\"playlistId\":\"PLexclude\"}}," PAGE("search-page"))};
    expect_posts(&search, 1);
    assert(innertube_browse_channel_view(NULL,"UCfixture",CHANNEL_TAB_SEARCH,CHANNEL_SORT_NEWEST,query,NULL,true,true,&l,error,sizeof(error)));
    assert(l.count==1 && !strcmp(l.items[0].id,"match") && !strcmp(l.continuation_token,"search-page")); media_list_free(&l);
    ExpectedPost empty = {.continuation="search-page", .hl="ja", .response=RELOAD(
        "{\"videoRenderer\":{\"videoId\":\"short\",\"thumbnailOverlays\":[{\"thumbnailOverlayTimeStatusRenderer\":{\"style\":\"SHORTS\"}}]}}," PAGE("more-search"))};
    expect_posts(&empty, 1);
    assert(innertube_browse_channel_view(NULL,"UCfixture",CHANNEL_TAB_SEARCH,CHANNEL_SORT_NEWEST,query,"search-page",true,true,&l,error,sizeof(error)));
    assert(!l.count && !strcmp(l.continuation_token,"more-search")); media_list_free(&l);
    ExpectedPost pl = {.id="UCfixture", .params=INNERTUBE_CHAN_PLAYLISTS_PARAMS, .hl="ja", .response=playlist};
    expect_posts(&pl, 1);
    assert(innertube_browse_channel_view(NULL,"UCfixture",CHANNEL_TAB_PLAYLISTS,CHANNEL_SORT_NEWEST,NULL,NULL,true,true,&l,error,sizeof(error)));
    assert(l.count==1 && l.items[0].kind==ITEM_PLAYLIST && !strcmp(l.items[0].id,"PLcurated"));
    assert(!strcmp(l.items[0].author_id,"UCother") && !strcmp(l.continuation_token,"playlist-page"));
    assert(l.items[0].thumbnail_url && !l.items[0].view_count_text); media_list_free(&l);
    ExpectedPost fail = {.id="UCfixture", .params=INNERTUBE_CHAN_SEARCH_PARAMS, .query="fail", .hl="ja", .fail=true};
    expect_posts(&fail, 1);
    assert(!innertube_browse_channel_view(NULL,"UCfixture",CHANNEL_TAB_SEARCH,CHANNEL_SORT_NEWEST,"fail",NULL,false,false,&l,error,sizeof(error)));
    assert(strstr(error,"Network error") && post_at==1); media_list_free(&l);
    char hl[32], gl[32]; innertube_get_locale(hl,sizeof(hl),gl,sizeof(gl)); assert(!strcmp(hl,"ja"));
    innertube_set_locale("en","US");
    ExpectedPost newest[] = {
        {.id="UCfixture", .params=INNERTUBE_CHAN_VIDEOS_PARAMS, .response=SELECTED(VIDEO("upload"))},
        {.id="UCfixture", .params=INNERTUBE_CHAN_STREAMS_PARAMS, .response=SELECTED(
            "{\"videoRenderer\":{\"videoId\":\"live\",\"badges\":[{\"metadataBadgeRenderer\":{\"style\":\"BADGE_STYLE_TYPE_LIVE_NOW\"}}]}}")}
    };
    expect_posts(newest, 2);
    assert(innertube_browse_channel_view(NULL,"UCfixture",CHANNEL_TAB_SEARCH,CHANNEL_SORT_NEWEST," \t\n",NULL,false,false,&l,error,sizeof(error)));
    assert(l.count==2 && !strcmp(l.items[0].id,"live") && !strcmp(l.items[1].id,"upload")); media_list_free(&l);
    assert(post_at==post_count);
}

static void complete(AppState *a, const char *id, ItemKind kind, const char *token) {
    assert(submitted_type==JOB_BROWSE && submitted);
    BrowseJobReq *req = submitted;
    ListJobRes result = {.ok=true, .append=req->append};
    result.list.heading=tt_strdup("Fixture channel");
    result.list.continuation_token=tt_strdup(token);
    if (id) { MediaItem it={.kind=kind,.title="Row",.details_loaded=true};
        snprintf(it.id,sizeof(it.id),"%s",id); assert(media_list_append_copy(&result.list,&it)); }
    HttpResult r={.request_gen=submitted_gen,.job_type=JOB_BROWSE,.data=&result};
    discard_job(); handle_list_job_result(a,&r); media_list_free(&result.list);
}
static void destroy_route(AppState *a) {
    discard_job(); media_list_free(&a->ui->list); nav_stack_free(&a->nav_stack);
    free(a->last_query); free(a->last_heading); free(a->last_browse_id); free(a->last_browse_params); free(a->last_next_video_id);
}
static void fail_browse(AppState *a, bool missing) {
    assert(submitted && submitted_type==JOB_BROWSE);
    ListJobRes failure={.append=((BrowseJobReq *)submitted)->append,.error="synthetic failure"};
    HttpResult r={.request_gen=submitted_gen,.job_type=JOB_BROWSE,.data=missing ? NULL : &failure};
    discard_job(); handle_list_job_result(a,&r);
    assert(!a->browse_pending && !a->ui->busy && !a->ui->loading);
}

static void test_channel_back(void) {
    for (int empty=0;empty<2;empty++) {
        UiState u={.selected=-1}; AppState a={.ui=&u};
        run_search_query(&a,"https://www.youtube.com/channel/UCfixture",u.filter,true);
        complete(&a,"first",ITEM_VIDEO,"page");
        cb_next_page(&a); complete(&a,"selected",ITEM_VIDEO,"more");
        u.scroll=77; u.selected=1;
        cb_next_page(&a); fail_browse(&a,false);
        assert(a.nav_stack.count==0 && u.list.count==2 && !strcmp(u.list.continuation_token,"more"));
        cb_channel_sort(&a,CHANNEL_SORT_POPULAR);
        assert(a.nav_stack.count==1 && a.browse_pending);
        u.scroll=0;
        if (empty) complete(&a,NULL,ITEM_VIDEO,NULL);
        else {
            fail_browse(&a,false);
            assert(u.error[0] && a.channel_sort==CHANNEL_SORT_POPULAR);
        }
        cb_switch_channel_tab(&a,CHANNEL_TAB_LIVE);
        assert(a.nav_stack.count==(empty ? 2u : 1u));
        complete(&a,"live",ITEM_VIDEO,NULL);
        int before=submissions;
        cb_navigate_back(&a);
        assert(!u.error[0] && a.channel_tab==CHANNEL_TAB_VIDEOS);
        if (empty) {
            assert(!u.list.count && !u.list.continuation_token && a.channel_sort==CHANNEL_SORT_POPULAR);
            cb_navigate_back(&a);
        }
        assert(submissions==before && !a.nav_stack.count && a.channel_sort==CHANNEL_SORT_NEWEST);
        assert(u.selected==1 && u.scroll==77 && u.list.count==2);
        assert(!strcmp(u.list.items[1].id,"selected") && !strcmp(u.list.continuation_token,"more"));

        /* A restored view qualifies. Superseded, missing and rejected pages do not. */
        cb_channel_sort(&a,CHANNEL_SORT_POPULAR);
        uint64_t stale_gen=submitted_gen;
        cb_channel_sort(&a,CHANNEL_SORT_OLDEST);
        assert(a.nav_stack.count==1 && a.browse_pending);
        ListJobRes late={.ok=true};
        HttpResult old={.request_gen=stale_gen,.job_type=JOB_BROWSE,.data=&late};
        handle_list_job_result(&a,&old);
        assert(a.browse_pending && a.nav_stack.count==1);
        fail_browse(&a,true);
        assert(u.error[0] && a.nav_stack.count==1);
        reject_submission=true;
        cb_channel_sort(&a,CHANNEL_SORT_POPULAR);
        reject_submission=false;
        assert(a.nav_stack.count==1 && !a.browse_pending && u.error[0]);
        cb_switch_channel_tab(&a,CHANNEL_TAB_LIVE);
        assert(a.nav_stack.count==1);
        fail_browse(&a,false);
        cb_retry(&a);
        assert(a.nav_stack.count==1 && ((BrowseJobReq *)submitted)->channel_tab==CHANNEL_TAB_LIVE);
        complete(&a,NULL,ITEM_VIDEO,"filtered");
        cb_next_page(&a);
        cb_switch_channel_tab(&a,CHANNEL_TAB_PLAYLISTS);
        assert(a.nav_stack.count==2);
        cb_navigate_back(&a);
        assert(a.channel_tab==CHANNEL_TAB_LIVE && !u.list.count && !strcmp(u.list.continuation_token,"filtered"));
        destroy_route(&a);
    }
}

static void test_controller(void) {
    UiState u={.selected=-1}; AppState a={.ui=&u};
    SearchFilter global={SORT_VIEW_COUNT,TYPE_CHANNEL,true}; a.last_filter=global; u.filter=global;
    run_search_query(&a,"https://www.youtube.com/channel/UCfixture",global,true);
    assert(a.channel_tab==CHANNEL_TAB_VIDEOS && a.channel_sort==CHANNEL_SORT_NEWEST && u.channel && !u.search[0]);
    complete(&a,"upload",ITEM_VIDEO,"uploads-page");
    int before=submissions; size_t depth=a.nav_stack.count;
    cb_switch_channel_tab(&a,CHANNEL_TAB_VIDEOS); cb_channel_sort(&a,CHANNEL_SORT_NEWEST);
    assert(submissions==before && a.nav_stack.count==depth);
    cb_switch_channel_tab(&a,CHANNEL_TAB_PLAYLISTS); assert(!u.list.count && !u.list.continuation_token);
    complete(&a,"PLcurated",ITEM_PLAYLIST,"playlists-page"); u.scroll=77; u.selected=0;
    cb_activate_item(&a,0);
    assert(!strcmp(a.last_browse_id,"VLPLcurated") && !u.channel && !a.last_query);
    complete(&a,"playlist-video",ITEM_VIDEO,"playlist-videos-page");
    before=submissions; cb_navigate_back(&a);
    assert(submissions==before && u.channel && a.channel_tab==CHANNEL_TAB_PLAYLISTS);
    assert(u.scroll==77 && u.selected==0 && !strcmp(u.list.continuation_token,"playlists-page"));
    cb_switch_channel_tab(&a,CHANNEL_TAB_VIDEOS); complete(&a,"upload",ITEM_VIDEO,"uploads-page");
    for (int s=CHANNEL_SORT_POPULAR;s<=CHANNEL_SORT_OLDEST;s++) {
        cb_channel_sort(&a,(ChannelSort)s); assert(a.channel_sort==(ChannelSort)s && !u.list.count);
        BrowseJobReq *req=submitted; assert(req->channel_sort==(ChannelSort)s && !req->continuation);
        complete(&a,"ordered",ITEM_VIDEO,"sort-page"); depth=a.nav_stack.count;
        cb_next_page(&a); req=submitted;
        assert(req->append && req->channel_sort==(ChannelSort)s && !strcmp(req->continuation,"sort-page"));
        before=submissions; cb_next_page(&a); assert(submissions==before);
        complete(&a,"next",ITEM_VIDEO,NULL); assert(u.list.count==2 && a.nav_stack.count==depth);
        cb_retry(&a); req=submitted; assert(!req->append && !req->continuation && req->channel_sort==(ChannelSort)s);
        complete(&a,"retry",ITEM_VIDEO,"retry-page"); assert(a.nav_stack.count==depth);
    }
    cb_channel_search(&a,"teaser 世界"); assert(a.channel_tab==CHANNEL_TAB_SEARCH && !strcmp(a.last_query,"teaser 世界"));
    complete(&a,NULL,ITEM_VIDEO,"filtered-page");
    depth=a.nav_stack.count; cb_channel_search(&a,"teaser 世界"); assert(a.nav_stack.count==depth);
    cb_switch_channel_tab(&a,CHANNEL_TAB_PLAYLISTS); complete(&a,NULL,ITEM_PLAYLIST,NULL);
    before=submissions; cb_navigate_back(&a);
    assert(submissions==before && !u.list.count && a.channel_tab==CHANNEL_TAB_SEARCH);
    assert(!strcmp(u.local,"teaser 世界") && !strcmp(u.list.continuation_token,"filtered-page"));
    cb_channel_search(&a," \t\r\n\v\f"); assert(a.channel_tab==CHANNEL_TAB_VIDEOS && a.channel_sort==CHANNEL_SORT_NEWEST && !u.local[0]);
    uint64_t stale_gen=submitted_gen;
    cb_switch_channel_tab(&a,CHANNEL_TAB_PLAYLISTS);
    ListJobRes stale={.ok=true,.append=true}; MediaItem late={.kind=ITEM_VIDEO,.id="stale"};
    assert(media_list_append_copy(&stale.list,&late));
    HttpResult old={.request_gen=stale_gen,.data=&stale}; handle_list_job_result(&a,&old);
    assert(!u.list.count && a.browse_pending); media_list_free(&stale.list);
    complete(&a,"PLcurated",ITEM_PLAYLIST,NULL);
    cb_channel_search(&a,"https://www.youtube.com/playlist?list=PLdirect");
    assert(!strcmp(a.last_browse_id,"VLPLdirect") && !u.channel);
    complete(&a,"direct",ITEM_VIDEO,NULL);
    run_search_query(&a,"https://www.youtube.com/channel/UCfixture/playlists",global,true);
    assert(a.channel_tab==CHANNEL_TAB_PLAYLISTS); complete(&a,NULL,ITEM_PLAYLIST,NULL);
    cb_search(&a,"global query",global);
    assert(a.view_mode==MODE_SEARCH && !u.channel && a.last_filter.sort==global.sort && a.last_filter.type==global.type);
    discard_job();
    const char *handle="https://www.youtube.com/@fixture/playlists";
    ui_set_search_text(&u,handle);
    ui_set_channel_search_text(&u,"local");
    run_search_query(&a,u.search,global,true);
    assert(submitted_type==JOB_RESOLVE_URL && ((ResolveJobReq *)submitted)->channel_tab==CHANNEL_TAB_PLAYLISTS);
    ResolveJobRes resolved={.ok=true,.parsed={.kind=URL_CHANNEL,.id="UCresolved",.channel_tab=CHANNEL_TAB_PLAYLISTS}};
    resolved.list.heading=tt_strdup("Resolved channel");
    HttpResult resolution={.request_gen=submitted_gen,.data=&resolved}; discard_job(); handle_resolve_job_result(&a,&resolution);
    assert(a.channel_tab==CHANNEL_TAB_PLAYLISTS && !strcmp(a.last_browse_id,"UCresolved") && !u.search[0]);
    assert(!strcmp(u.local,"local"));
    media_list_free(&resolved.list);

    ui_set_search_text(&u,handle);
    run_search_query(&a,u.search,global,true);
    resolution.request_gen=submitted_gen-1;
    handle_resolve_job_result(&a,&resolution);
    assert(!strcmp(u.search,handle) && u.busy && !u.channel);
    resolution.request_gen=submitted_gen;
    resolved.ok=false;
    discard_job(); handle_resolve_job_result(&a,&resolution);
    assert(!strcmp(u.search,handle) && !u.busy && u.error[0]);
    cb_retry(&a);
    assert(submitted && submitted_type==JOB_RESOLVE_URL);
    ui_set_search_text(&u,"new draft");
    resolution.request_gen=submitted_gen;
    resolved.ok=true;
    resolved.list.heading=tt_strdup("Resolved channel");
    discard_job(); handle_resolve_job_result(&a,&resolution);
    assert(u.channel && !strcmp(u.search,"new draft") && !strcmp(u.local,"local"));
    media_list_free(&resolved.list);
    /* Every controller allocation fails before the prior usable route changes. */
    for (int failure=0;failure<8;failure++) {
        allocations=0; fail_allocation=failure; before=submissions; uint64_t gen=a.list_gen;
        cb_channel_search(&a,"request copy");
        assert(submissions==before && a.list_gen==gen && a.channel_tab==CHANNEL_TAB_PLAYLISTS);
        assert(!strcmp(a.last_browse_id,"UCresolved"));
    }
    depth=a.nav_stack.count;
    fail_allocation=-1; reject_submission=true;
    cb_channel_search(&a,"retry me"); assert(!u.busy && !u.loading && u.error[0]);
    assert(a.nav_stack.count==depth+1);
    reject_submission=false; cb_retry(&a);
    assert(submitted && !strcmp(((BrowseJobReq *)submitted)->query,"retry me"));
    complete(&a,NULL,ITEM_VIDEO,NULL);
    MediaItem keep={.kind=ITEM_VIDEO,.id="kept",.title="Kept"};
    assert(media_list_append_copy(&u.list,&keep));
    cb_search(&a,"",global);
    assert(u.channel && a.view_mode==MODE_BROWSE && a.has_view && u.list.count==1 &&
           !strcmp(u.list.items[0].id,"kept") && strstr(u.status,"Enter a search query"));
    destroy_route(&a);
}

int main(void) {
    test_requests(); test_controller(); test_channel_back();
    puts("Channel request and controller regressions passed");
    return 0;
}
