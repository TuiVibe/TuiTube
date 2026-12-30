#include "app.h"
#include "diagnostics.h"
#include "player.h"
#include "sponsorblock.h"
#include "util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static bool queue_shape(const AppPlayback *play, const PlayerPlayback *state, bool appended);
static void follow_detach(AppState *app);
static void follow_confirm(AppState *app, AppPlayback *play);
static void follow_bind_route(AppState *app);
static bool in_channel(const AppState *app);

static UiViewKind view_mode_to_ui_kind(ViewMode m) {
    switch (m) {
        case MODE_SEARCH:    return UI_VIEW_SEARCH;
        case MODE_BROWSE:    return UI_VIEW_BROWSE;
        case MODE_VIDEO:
        case MODE_NEXT:      return UI_VIEW_NEXT;
        case MODE_FEED:      return UI_VIEW_FEED;
        case MODE_FAVORITES: return UI_VIEW_FAVORITES;
        case MODE_HISTORY:   return UI_VIEW_HISTORY;
        default:             return UI_VIEW_NONE;
    }
}

static void sync_ui_nav(AppState *app) {
    if (!app || !app->ui) return;
    ui_set_nav_state(app->ui,
                     app->has_view ? view_mode_to_ui_kind(app->view_mode) : UI_VIEW_NONE,
                     nav_stack_can_pop(&app->nav_stack));
    bool is_chan = app->has_view && app->view_mode == MODE_BROWSE &&
                   app->last_browse_id && strncmp(app->last_browse_id, "UC", 2) == 0;
    ui_set_channel_tabs(app->ui, is_chan, app->channel_tab, app->channel_sort);
}

static void push_current_nav(AppState *app) {
    if (!app || !app->ui) return;
    MediaList *cur = ui_get_list(app->ui);
    bool channel = app->has_view && in_channel(app);
    if (!cur || (channel && !app->channel_snapshot_valid) ||
        (cur->count == 0 && app->view_mode != MODE_HISTORY && !channel)) return;

    NavEntry snap = {0};
    snap.list = *cur;
    snap.selected_idx = ui_get_selected_index(app->ui);
    snap.scroll_y = ui_get_list_scroll(app->ui);
    snap.view_mode = (int)app->view_mode;
    snap.filter_sort = (int)app->last_filter.sort;
    snap.filter_type = (int)app->last_filter.type;
    snap.filter_live_only = app->last_filter.live_only;
    snap.channel_tab = app->channel_tab;
    snap.channel_sort = app->channel_sort;
    snap.query = app->last_query;
    snap.browse_id = app->last_browse_id;
    snap.browse_params = app->last_browse_params;
    snap.next_video_id = app->last_next_video_id;
    snap.heading = app->last_heading;
    nav_stack_push(&app->nav_stack, &snap);
}

static char *favlist_path(const AppState *app) {
    return tt_path_join(app->cfg.config_dir, "favlist.json");
}

static bool open_history(AppState *app) {
    if (!app->history_store) {
        app->history_store = history_store_open(app->cfg.config_dir);
    }
    return app->history_store != NULL;
}

static bool refresh_history(AppState *app) {
    return open_history(app) && history_store_load(app->history_store, &app->history);
}

/* Async job payloads & results */
typedef struct {
    char *query;
    SearchFilter filter;
    char *continuation;
    bool append;
    bool hide_members_only;
    bool hide_shorts;
} SearchJobReq;

typedef struct {
    bool ok;
    bool append;
    MediaList list;
    FeedFetchSummary feed;
    char error[256];
} ListJobRes;

static void free_search_req(void *p) {
    SearchJobReq *r = p;
    if (!r) return;
    free(r->query);
    free(r->continuation);
    free(r);
}

static void free_list_res(void *p) {
    ListJobRes *r = p;
    if (!r) return;
    media_list_free(&r->list);
    free(r);
}

static void *run_search_job(CURL *curl, void *arg, uint64_t gen, HttpPool *pool) {
    (void)gen; (void)pool;
    SearchJobReq *req = arg;
    ListJobRes *res = calloc(1, sizeof(ListJobRes));
    if (!res) return NULL;
    media_list_init(&res->list);
    res->append = req->append;
    res->list.heading = tt_strdup("Search Results");
    res->ok = innertube_search(curl, req->query, req->filter, req->continuation,
                               &res->list, res->error, sizeof(res->error));
    if (res->ok && req->hide_members_only) {
        media_list_filter_members_only(&res->list);
    }
    if (res->ok && req->hide_shorts) media_list_filter_shorts(&res->list);
    return res;
}

typedef struct {
    char *browse_id;
    char *params;
    char *continuation;
    char *heading;
    char *query;
    ChannelTab channel_tab;
    ChannelSort channel_sort;
    bool append;
    bool hide_members_only;
    bool hide_shorts;
} BrowseJobReq;

static void free_browse_req(void *p) {
    BrowseJobReq *r = p;
    if (!r) return;
    free(r->browse_id);
    free(r->params);
    free(r->continuation);
    free(r->heading);
    free(r->query);
    free(r);
}

static void *run_browse_job(CURL *curl, void *arg, uint64_t gen, HttpPool *pool) {
    (void)gen; (void)pool;
    BrowseJobReq *req = arg;
    ListJobRes *res = calloc(1, sizeof(ListJobRes));
    if (!res) return NULL;
    media_list_init(&res->list);
    res->append = req->append;
    if (req->browse_id && strncmp(req->browse_id, "UC", 2) == 0) {
        res->ok = innertube_browse_channel_view(curl, req->browse_id,
                                           req->channel_tab, req->channel_sort, req->query,
                                           req->continuation, req->hide_members_only,
                                           req->hide_shorts,
                                           &res->list, res->error, sizeof(res->error));
    } else {
        res->ok = innertube_browse(curl, req->browse_id, req->params, req->continuation,
                                   &res->list, res->error, sizeof(res->error));
        if (res->ok && req->hide_members_only) {
            media_list_filter_members_only(&res->list);
        }
        if (res->ok && req->hide_shorts) media_list_filter_shorts(&res->list);
    }
    if (!res->list.heading) res->list.heading = tt_strdup(req->heading ? req->heading : "Browse");
    return res;
}

typedef struct {
    char *video_id;
    char *continuation;
    bool load_list;
    bool append;
    bool hide_members_only;
    bool hide_shorts;
    bool original_titles;
    bool direct_video;
    bool direct_short;
    bool host_import;
    bool bind_route;
    uint64_t follow_session, follow_epoch, follow_detail_gen;
    long long host_entry;
} NextJobReq;

typedef struct {
    bool ok;
    bool load_list;
    bool append;
    MediaItem details;
    MediaList recommended;
    bool bind_route;
    uint64_t follow_session, follow_epoch, follow_detail_gen;
    long long host_entry;
    char host_video_id[sizeof(((MediaItem *)0)->id)];
    char error[256];
} NextJobRes;

static void free_next_req(void *p) {
    NextJobReq *r = p;
    if (!r) return;
    free(r->video_id);
    free(r->continuation);
    free(r);
}

static void free_next_res(void *p) {
    NextJobRes *r = p;
    if (!r) return;
    media_item_free_fields(&r->details);
    media_list_free(&r->recommended);
    free(r);
}

static void *run_next_job(CURL *curl, void *arg, uint64_t gen, HttpPool *pool) {
    NextJobReq *req = arg;
    NextJobRes *res = calloc(1, sizeof(NextJobRes));
    if (!res) return NULL;
    res->load_list = req->load_list;
    res->append = req->append;
    res->bind_route = req->bind_route;
    media_list_init(&res->recommended);
    res->follow_session = req->follow_session;
    res->follow_epoch = req->follow_epoch;
    res->follow_detail_gen = req->follow_detail_gen;
    res->host_entry = req->host_entry;
    if (req->host_import || req->follow_session)
        snprintf(res->host_video_id, sizeof(res->host_video_id), "%s", req->video_id);
    res->recommended.heading = tt_strdup(req->direct_video ? "Video and recommendations"
                                                           : "Recommended");
    res->ok = innertube_next(curl, req->video_id, req->continuation,
                             req->continuation ? NULL : &res->details,
                             req->load_list ? &res->recommended : NULL,
                             res->error, sizeof(res->error));
    if (res->ok && req->direct_short) res->details.is_short = true;
    if (res->ok && req->original_titles && res->details.id[0] &&
        (req->host_import || !(req->load_list ? http_pool_should_cancel(pool, gen)
                                             : http_pool_should_cancel_detail(pool, gen)))) {
        char orig[512];
        char *orig_desc = NULL;
        if (innertube_resolve_original_metadata(curl, res->details.id, orig, sizeof(orig),
                                                &orig_desc)) {
            if (orig[0]) {
                free(res->details.original_title);
                res->details.original_title = tt_strdup(orig);
            }
            if (orig_desc && orig_desc[0]) {
                free(res->details.original_description);
                res->details.original_description = orig_desc;
            } else {
                free(orig_desc);
            }
        }
    }
    if (res->ok && req->load_list && req->hide_members_only) {
        media_list_filter_members_only(&res->recommended);
    }
    if (res->ok && req->load_list && req->hide_shorts) {
        media_list_filter_shorts(&res->recommended);
    }
    if (res->ok && req->direct_video && !req->append) {
        MediaList *list = &res->recommended;
        if (strcmp(res->details.id, req->video_id) != 0) {
            res->ok = false;
            snprintf(res->error, sizeof(res->error), "Could not load the linked video");
        } else if (!media_list_append_copy(list, &res->details)) {
            res->ok = false;
            snprintf(res->error, sizeof(res->error), "Could not display the linked video");
        } else {
            MediaItem linked = list->items[list->count - 1];
            memmove(list->items + 1, list->items, (list->count - 1) * sizeof(linked));
            list->items[0] = linked;
        }
    }
    return res;
}

typedef struct {
    char *video_id;
} OriginalTitleJobReq;

typedef struct {
    bool ok;
    char video_id[32];
    char title[512];
} OriginalTitleJobRes;

static void free_original_title_req(void *p) {
    OriginalTitleJobReq *r = p;
    if (!r) return;
    free(r->video_id);
    free(r);
}

static void free_original_title_res(void *p) {
    free(p);
}

static void *run_original_title_job(CURL *curl, void *arg, uint64_t gen, HttpPool *pool) {
    OriginalTitleJobReq *req = arg;
    if (pool && http_pool_should_cancel(pool, gen)) return NULL;
    OriginalTitleJobRes *res = calloc(1, sizeof(OriginalTitleJobRes));
    if (!res) return NULL;
    snprintf(res->video_id, sizeof(res->video_id), "%s", req->video_id);
    res->ok = innertube_resolve_original_title(curl, req->video_id, res->title, sizeof(res->title));
    return res;
}

typedef struct {
    char *url;
    ChannelTab channel_tab;
    bool hide_members_only;
    bool hide_shorts;
} ResolveJobReq;

typedef struct {
    bool ok;
    ParsedUrl parsed;
    MediaList list;
    char error[256];
} ResolveJobRes;

static void free_resolve_req(void *p) {
    ResolveJobReq *r = p;
    if (!r) return;
    free(r->url);
    free(r);
}

static void free_resolve_res(void *p) {
    ResolveJobRes *r = p;
    if (!r) return;
    media_list_free(&r->list);
    free(r);
}

static void *run_resolve_job(CURL *curl, void *arg, uint64_t gen, HttpPool *pool) {
    (void)gen; (void)pool;
    ResolveJobReq *req = arg;
    ResolveJobRes *res = calloc(1, sizeof(ResolveJobRes));
    if (!res) return NULL;
    media_list_init(&res->list);
    res->ok = innertube_resolve_url(curl, req->url, &res->parsed, res->error, sizeof(res->error));
    if (res->ok && req->channel_tab != CHANNEL_TAB_VIDEOS && res->parsed.kind == URL_CHANNEL) {
        res->parsed.channel_tab = req->channel_tab;
    }
    if (res->ok && res->parsed.kind == URL_CHANNEL) {
        res->ok = innertube_browse_channel_view(curl, res->parsed.id, res->parsed.channel_tab,
                                           CHANNEL_SORT_NEWEST, NULL, NULL,
                                           req->hide_members_only, req->hide_shorts,
                                           &res->list, res->error, sizeof(res->error));
    } else if (res->ok && res->parsed.kind == URL_PLAYLIST) {
        char *vl = tt_asprintf("VL%s", res->parsed.id);
        res->ok = innertube_browse(curl, vl, NULL, NULL,
                                   &res->list, res->error, sizeof(res->error));
        if (res->ok && req->hide_members_only) {
            media_list_filter_members_only(&res->list);
        }
        if (res->ok && req->hide_shorts) media_list_filter_shorts(&res->list);
        free(vl);
    }
    return res;
}

typedef struct {
    FavoriteList favs_copy;
    bool use_rss;
    int max_per_ch;
    int64_t max_age_sec;
    bool hide_members_only;
    bool hide_shorts;
} FeedJobReq;

static void free_feed_req(void *p) {
    FeedJobReq *r = p;
    if (!r) return;
    favlist_free(&r->favs_copy);
    free(r);
}

static void *run_feed_job(CURL *curl, void *arg, uint64_t gen, HttpPool *pool) {
    FeedJobReq *req = arg;
    ListJobRes *res = calloc(1, sizeof(ListJobRes));
    if (!res) return NULL;
    media_list_init(&res->list);
    res->ok = innertube_fetch_feed(curl, &req->favs_copy, req->use_rss,
                                   req->max_per_ch, req->max_age_sec,
                                   (int64_t)time(NULL), req->hide_members_only,
                                   req->hide_shorts, &res->list, &res->feed,
                                   pool, gen, res->error, sizeof(res->error));
    return res;
}

typedef struct {
    char *key;
    ImageBuffer img;
    bool ok;
} ThumbJobRes;

typedef struct {
    ThumbCache *cache;
    char *key;
    char *url;
    ThumbJobRes *result;
} ThumbJobReq;

static void free_thumb_req(void *p) {
    ThumbJobReq *r = p;
    if (!r) return;
    free(r->key);
    free(r->url);
    if (r->result) { free(r->result->key); free(r->result); }
    free(r);
}

static void free_thumb_res(void *p) {
    ThumbJobRes *r = p;
    if (!r) return;
    free(r->key);
    image_buffer_free(&r->img);
    free(r);
}

static void *run_thumb_job(CURL *curl, void *arg, uint64_t gen, HttpPool *pool) {
    (void)gen; (void)pool;
    ThumbJobReq *req = arg;
    ThumbJobRes *res = req->result;
    req->result = NULL;

    size_t disk_len = 0;
    uint8_t *disk_bytes = thumb_disk_load(req->cache, req->key, &disk_len);
    if (disk_bytes) {
        res->ok = image_decode_bytes(disk_bytes, disk_len, &res->img);
        free(disk_bytes);
        if (res->ok) return res;
    }

    HttpResponse resp;
    if (http_get(curl, req->url, 8u * 1024u * 1024u, &resp)) {
        if (resp.status_code >= 200 && resp.status_code < 300 && resp.data && resp.len > 0) {
            res->ok = image_decode_bytes((const uint8_t *)resp.data, resp.len, &res->img);
            if (res->ok) {
                thumb_disk_save(req->cache, req->key, (const uint8_t *)resp.data, resp.len);
            }
        }
        http_response_free(&resp);
    }
    return res;
}

/* UI Callback helpers */
static uint64_t bump_list_gen(AppState *app) {
    app->browse_pending = false;
    app->list_gen++;
    http_pool_set_active_gen(app->pool, app->list_gen);
    return app->list_gen;
}

#define ORIGINAL_TITLE_LIST_CAP 30

static void submit_original_title_job(AppState *app, const char *video_id, uint64_t gen) {
    if (!app || !app->pool || !video_id || !video_id[0]) return;
    if (!app->cfg.original_titles) return;
    OriginalTitleJobReq *req = calloc(1, sizeof(OriginalTitleJobReq));
    if (!req) return;
    req->video_id = tt_strdup(video_id);
    if (!req->video_id) {
        free_original_title_req(req);
        return;
    }
    /* http_pool_submit frees `req` itself on failure; a rejected submit is a
       silent no-op and the row keeps its localized title. */
    if (!http_pool_submit(app->pool, JOB_ORIGINAL_TITLE, gen, req,
                           run_original_title_job,
                           free_original_title_req,
                           free_original_title_res)) return;
}

static void enqueue_original_title_jobs_from(AppState *app, size_t start) {
    if (!app || !app->cfg.original_titles || !app->ui) return;
    MediaList *list = ui_get_list(app->ui);
    if (!list) return;
    if (start >= list->count) return;
    size_t queued = 0;
    for (size_t i = start; i < list->count && queued < ORIGINAL_TITLE_LIST_CAP; i++) {
        MediaItem *it = &list->items[i];
        if (it->kind == ITEM_VIDEO && it->id[0] &&
            (!it->original_title || !it->original_title[0])) {
            submit_original_title_job(app, it->id, app->list_gen);
            queued++;
        }
    }
}

static void request_failed(AppState *app) {
    TT_DIAG("WARN", "app", "request.failed", "list_gen=%llu detail_gen=%llu",
            (unsigned long long)app->list_gen, (unsigned long long)app->detail_gen);
    app->browse_pending = false;
    ui_set_busy(app->ui, false);
    ui_set_loading_more(app->ui, false);
    ui_set_error(app->ui, "Could not start or complete request; retry");
    ui_set_status(app->ui, "Could not start or complete request; retry");
}

static void submit_browse_view(AppState *app, const char *browse_id, const char *params,
                           const char *continuation, const char *heading,
                           bool append, bool push_nav, ChannelTab tab,
                           ChannelSort sort, const char *query) {
    if (append && app->browse_pending) return;
    BrowseJobReq *req = calloc(1, sizeof(BrowseJobReq));
    if (!req) { request_failed(app); return; }
    req->browse_id = tt_strdup(browse_id);
    req->params = tt_strdup(params);
    req->continuation = tt_strdup(continuation);
    req->heading = tt_strdup(heading);
    req->query = tt_strdup(query);
    req->channel_tab = tab;
    req->channel_sort = sort;
    if ((browse_id && !req->browse_id) || (params && !req->params) || (continuation && !req->continuation) || (heading && !req->heading) || (query && !req->query)) { free_browse_req(req); request_failed(app); return; }
    req->append = append;
    req->hide_members_only = app->cfg.hide_members_only;
    req->hide_shorts = app->cfg.hide_shorts;

    char *retry_id = append ? NULL : tt_strdup(req->browse_id);
    char *retry_params = append ? NULL : tt_strdup(req->params);
    char *retry_heading = append ? NULL : tt_strdup(req->heading);
    char *retry_query = append ? NULL : tt_strdup(req->query);
    MediaList pending = {0};
    if (!append) pending.heading = tt_strdup(req->heading);
    if (!append && ((req->browse_id && !retry_id) || (req->params && !retry_params) ||
                    (req->heading && (!retry_heading || !pending.heading)) ||
                    (req->query && !retry_query))) {
        free(retry_id); free(retry_params); free(retry_heading); free(retry_query);
        media_list_free(&pending);
        free_browse_req(req); request_failed(app); return;
    }
    if (!append && push_nav) push_current_nav(app);
    uint64_t gen = bump_list_gen(app);
    app->view_mode = MODE_BROWSE;
    app->has_view = true;
    app->browse_pending = true;
    if (!append) {
        app->channel_snapshot_valid = false;
        free(app->last_browse_id); app->last_browse_id = retry_id;
        free(app->last_browse_params); app->last_browse_params = retry_params;
        free(app->last_heading); app->last_heading = retry_heading;
        free(app->last_query); app->last_query = retry_query;
        app->channel_tab = tab;
        app->channel_sort = sort;
        ui_set_channel_search_text(app->ui, tab == CHANNEL_TAB_SEARCH ? req->query : "");
        ui_set_list(app->ui, &pending, false);
        http_pool_set_active_detail_gen(app->pool, ++app->detail_gen);
        ui_set_error(app->ui, NULL);
        ui_set_busy(app->ui, true);
    }
    sync_ui_nav(app);

    ui_set_status(app->ui, append ? "Loading more..." : "Loading %s...",
                  req->heading ? req->heading : "list");
    if (!http_pool_submit(app->pool, JOB_BROWSE, gen, req, run_browse_job, free_browse_req, free_list_res)) request_failed(app);
}

static void submit_browse(AppState *app, const char *id, const char *params,
                           const char *continuation, const char *heading,
                           bool append, bool push_nav) {
    submit_browse_view(app, id, params, continuation, heading, append, push_nav,
                       CHANNEL_TAB_VIDEOS, CHANNEL_SORT_NEWEST, NULL);
}

static void submit_next(AppState *app, const char *video_id, const char *continuation,
                        bool load_list, bool append, bool push_nav, ViewMode mode,
                        bool direct_short) {
    NextJobReq *req = calloc(1, sizeof(NextJobReq));
    if (!req) { request_failed(app); return; }
    req->video_id = tt_strdup(video_id);
    req->continuation = tt_strdup(continuation);
    if ((video_id && !req->video_id) || (continuation && !req->continuation)) { free_next_req(req); request_failed(app); return; }
    req->load_list = load_list;
    req->append = append;
    req->hide_members_only = app->cfg.hide_members_only;
    req->hide_shorts = app->cfg.hide_shorts;
    req->original_titles = app->cfg.original_titles;
    req->direct_video = mode == MODE_VIDEO;
    req->direct_short = direct_short;
    req->bind_route = load_list && !append && push_nav;

    char *retry_id = load_list && !append ? tt_strdup(req->video_id) : NULL;
    char *retry_heading = load_list && !append ? tt_strdup(req->direct_video ?
        "Video and recommendations" : "Recommended") : NULL;
    if (load_list && !append && ((req->video_id && !retry_id) || !retry_heading)) {
        free(retry_id); free(retry_heading); free_next_req(req); request_failed(app); return;
    }
    MediaList pending = {0};
    if (load_list && !append && req->direct_video) {
        pending.heading = tt_strdup(retry_heading);
        if (!pending.heading) {
            free(retry_id); free(retry_heading); free_next_req(req); request_failed(app); return;
        }
    }
    if (load_list && !append && push_nav) push_current_nav(app);
    uint64_t gen = load_list ? bump_list_gen(app) : ++app->detail_gen;
    if (!load_list) {
        http_pool_set_active_detail_gen(app->pool, gen);
    }
    if (load_list) {
        app->view_mode = mode;
        app->has_view = true;
        if (!append) {
            free(app->last_next_video_id);
            app->last_next_video_id = retry_id;
            free(app->last_heading);
            app->last_heading = retry_heading;
            ui_set_error(app->ui, NULL);
            if (req->direct_video) {
                ui_set_list(app->ui, &pending, false);
                http_pool_set_active_detail_gen(app->pool, ++app->detail_gen);
            }
            ui_set_busy(app->ui, true);
        }
        sync_ui_nav(app);
        ui_set_status(app->ui, req->direct_video && !append ? "Opening linked video..."
                                                          : "Loading recommended videos...");
    }

    if (!http_pool_submit(app->pool, load_list ? JOB_NEXT : JOB_DETAIL, gen, req,
                     run_next_job, free_next_req, free_next_res)) request_failed(app);
}

static void sync_selected_item_details(AppState *app) {
    if (!app || !app->ui) return;
    const MediaItem *sel = ui_get_selected_item(app->ui);
    if (sel && sel->kind == ITEM_VIDEO && sel->id[0] && !sel->details_loaded) {
        submit_next(app, sel->id, NULL, false, false, false, MODE_NEXT, false);
    } else {
        app->detail_gen++;
        http_pool_set_active_detail_gen(app->pool, app->detail_gen);
    }
}

static void run_search_query(AppState *app, const char *query, SearchFilter filter, bool push_nav) {
    if (!query || !query[0]) {
        ui_set_status(app->ui, "Enter a search query or YouTube URL");
        return;
    }

    ParsedUrl parsed;
    if (innertube_parse_input_url(query, &parsed)) {
        if (parsed.kind == URL_VIDEO && parsed.list_id[0]) {
            /* Shared playlist links (e.g. YouTube Mixes) are watch+list URLs:
               open the playlist view instead of just the single video. */
            char *vl = tt_asprintf("VL%s", parsed.list_id);
            if (!vl) { request_failed(app); return; }
            submit_browse(app, vl, NULL, NULL, "Playlist", false, push_nav);
            free(vl);
            return;
        } else if (parsed.kind == URL_VIDEO) {
            submit_next(app, parsed.id, NULL, true, false, push_nav, MODE_VIDEO, parsed.is_short);
            return;
        } else if (parsed.kind == URL_PLAYLIST) {
            char *vl = tt_asprintf("VL%s", parsed.id);
            if (!vl) { request_failed(app); return; }
            submit_browse(app, vl, NULL, NULL, "Playlist", false, push_nav);
            free(vl);
            return;
        } else if (parsed.kind == URL_CHANNEL) {
            submit_browse_view(app, parsed.id, NULL, NULL, "Channel", false, push_nav,
                               parsed.channel_tab, CHANNEL_SORT_NEWEST, NULL);
            return;
        } else if (parsed.kind == URL_HANDLE) {
            char *qcopy = tt_strdup(query);
            char *heading_copy = tt_strdup(parsed.id);
            ResolveJobReq *req = calloc(1, sizeof(*req));
            if (req) req->url = tt_strdup(parsed.resolved_url);
            if (!qcopy || !heading_copy || !req || !req->url) {
                free(qcopy); free(heading_copy); free_resolve_req(req); request_failed(app); return;
            }
            if (push_nav) push_current_nav(app);
            uint64_t gen = bump_list_gen(app);
            app->view_mode = MODE_SEARCH;
            app->has_view = true;
            free(app->last_query); app->last_query = qcopy;
            app->last_filter = filter;
            free(app->last_heading); app->last_heading = heading_copy;
            ui_set_error(app->ui, NULL);
            ui_set_busy(app->ui, true);
            sync_ui_nav(app);
            req->channel_tab = parsed.channel_tab;
            req->hide_members_only = app->cfg.hide_members_only;
            req->hide_shorts = app->cfg.hide_shorts;
            ui_set_status(app->ui, "Resolving %s...", parsed.id);
            if (!http_pool_submit(app->pool, JOB_RESOLVE_URL, gen, req,
                             run_resolve_job, free_resolve_req, free_resolve_res)) request_failed(app);
            return;
        }
    }

    SearchJobReq *req = calloc(1, sizeof(SearchJobReq));
    if (!req) { request_failed(app); return; }
    req->query = tt_strdup(query);
    if ((query && !req->query)) { free_search_req(req); request_failed(app); return; }
    req->filter = filter;
    req->hide_members_only = app->cfg.hide_members_only;
    req->hide_shorts = app->cfg.hide_shorts;

    char *retry_query = tt_strdup(req->query);
    char *retry_heading = tt_strdup("Search Results");
    if ((req->query && !retry_query) || !retry_heading) {
        free(retry_query); free(retry_heading); free_search_req(req); request_failed(app); return;
    }
    if (push_nav) push_current_nav(app);
    uint64_t gen = bump_list_gen(app);
    app->view_mode = MODE_SEARCH;
    app->has_view = true;
    free(app->last_query); app->last_query = retry_query;
    app->last_filter = filter;
    free(app->last_heading); app->last_heading = retry_heading;
    ui_set_error(app->ui, NULL);
    ui_set_busy(app->ui, true);
    sync_ui_nav(app);

    ui_set_status(app->ui, "Searching: %s...", req->query ? req->query : "");
    if (!http_pool_submit(app->pool, JOB_SEARCH, gen, req, run_search_job, free_search_req, free_list_res)) request_failed(app);
}

static void cb_search(void *ctx, const char *query, SearchFilter filter) {
    AppState *app = ctx;
    follow_detach(app);
    if (in_channel(app) && query[0]) ui_set_search_text(app->ui, query);
    if (app->view_mode == MODE_HISTORY && !query[0]) {
        push_current_nav(app);
        bump_list_gen(app);
        app->has_view = false;
        app->view_mode = MODE_SEARCH;
        free(app->last_query); app->last_query = NULL;
        MediaList empty;
        media_list_init(&empty);
        ui_set_list(app->ui, &empty, false);
        sync_ui_nav(app);
        ui_set_status(app->ui, "Enter a search query or YouTube URL");
        return;
    }
    run_search_query(app, query, filter, true);
}

static void cb_next_page(void *ctx) {
    AppState *app = ctx;
    follow_detach(app);
    MediaList *cur = ui_get_list(app->ui);
    if (!cur || !cur->continuation_token || !cur->continuation_token[0]) {
        ui_set_loading_more(app->ui, false);
        return;
    }

    if (app->view_mode == MODE_SEARCH) {
        SearchJobReq *req = calloc(1, sizeof(SearchJobReq));
        if (!req) { request_failed(app); return; }
        req->query = tt_strdup(app->last_query);
        req->filter = app->last_filter;
        req->continuation = tt_strdup(cur->continuation_token);
        if ((app->last_query && !req->query) || !req->continuation) {
            free_search_req(req); request_failed(app); return;
        }
        uint64_t gen = bump_list_gen(app);
        req->append = true;
        req->hide_members_only = app->cfg.hide_members_only;
        req->hide_shorts = app->cfg.hide_shorts;
        ui_set_status(app->ui, "Loading next page...");
        if (!http_pool_submit(app->pool, JOB_SEARCH, gen, req, run_search_job, free_search_req, free_list_res)) request_failed(app);
    } else if (app->view_mode == MODE_BROWSE) {
        submit_browse_view(app, app->last_browse_id, app->last_browse_params,
                      cur->continuation_token, app->last_heading, true, false,
                      app->channel_tab, app->channel_sort, app->last_query);
    } else if (app->view_mode == MODE_NEXT || app->view_mode == MODE_VIDEO) {
        submit_next(app, app->last_next_video_id, cur->continuation_token,
                    true, true, false, app->view_mode, false);
    } else {
        ui_set_loading_more(app->ui, false);
    }
}

static bool build_favorites(const FavoriteList *favs, MediaList *list) {
    list->heading = tt_strdup("Favorites");
    if (!list->heading) return false;
    for (size_t i = 0; i < favs->count; i++) {
        const FavoriteItem *f = &favs->items[i];
        MediaItem item = {.kind=f->kind, .title=f->title ? f->title : (char *)f->id,
            .author=f->kind == ITEM_CHANNEL ? "Channel" : "Playlist",
            .view_count_text=f->extra_info, .thumbnail_url=f->thumbnail_url};
        snprintf(item.id, sizeof(item.id), "%s", f->id);
        if (!media_list_append_copy(list, &item)) {
            media_list_free(list);
            return false;
        }
    }
    return true;
}

static void restore_favorites(AppState *app, MediaList *list, const char *selected_id,
                              ItemKind kind, ssize_t selected, double scroll) {
    for (size_t i = 0; i < list->count; i++) {
        if (selected_id && list->items[i].kind == kind &&
            !strcmp(list->items[i].id, selected_id)) { selected = (ssize_t)i; break; }
    }
    ui_restore_list_state(app->ui, list, selected, scroll);
}

static void refresh_favorites(AppState *app, const char *selected_id,
                              ItemKind kind, ssize_t selected, double scroll) {
    MediaList list = {0};
    if (!build_favorites(&app->favs, &list)) {
        ui_set_status(app->ui, "Could not refresh favorites");
        return;
    }
    restore_favorites(app, &list, selected_id, kind, selected, scroll);
}

static void cb_show_favorites(void *ctx) {
    AppState *app = ctx;
    follow_detach(app);
    if (!(app->has_view && app->view_mode == MODE_FAVORITES)) {
        push_current_nav(app);
    }
    bump_list_gen(app);
    app->view_mode = MODE_FAVORITES;
    app->has_view = true;
    free(app->last_heading);
    app->last_heading = tt_strdup("Favorites");
    ui_set_error(app->ui, NULL);
    ui_set_busy(app->ui, false);

    refresh_favorites(app, NULL, ITEM_CHANNEL, 0, 0);
    sync_ui_nav(app);
    sync_selected_item_details(app);
    enqueue_original_title_jobs_from(app, 0);
    ui_set_status(app->ui, "Favorites (%zu items)", app->favs.count);
}

static void run_feed_internal(AppState *app, bool push_nav) {
    if (app->favs.count == 0) {
        ui_set_status(app->ui, "Favorites list is empty — add channels or playlists first");
        return;
    }
    FeedJobReq *req = calloc(1, sizeof(*req));
    if (!req) { request_failed(app); return; }
    for (size_t i = 0; i < app->favs.count; i++) {
        if (!favlist_add(&req->favs_copy, &app->favs.items[i])) {
            free_feed_req(req); request_failed(app); return;
        }
    }
    char *heading = tt_strdup("Subscription Feed");
    if (!heading) { free_feed_req(req); request_failed(app); return; }
    if (push_nav) push_current_nav(app);
    uint64_t gen = bump_list_gen(app);
    app->view_mode = MODE_FEED;
    app->has_view = true;
    free(app->last_heading);
    app->last_heading = heading;
    ui_set_error(app->ui, NULL);
    ui_set_busy(app->ui, true);
    sync_ui_nav(app);

    req->use_rss = app->cfg.feed_use_rss;
    req->max_per_ch = app->cfg.max_feed_videos_per_channel;
    req->max_age_sec = app->cfg.max_feed_age_sec;
    req->hide_members_only = app->cfg.hide_members_only;
    req->hide_shorts = app->cfg.feed_hide_shorts;

    ui_set_status(app->ui, "loading feed... (%zu items left)", app->favs.count);
    if (!http_pool_submit(app->pool, JOB_FEED, gen, req, run_feed_job, free_feed_req, free_list_res)) request_failed(app);
}

static void cb_show_feed(void *ctx) {
    follow_detach(ctx);
    run_feed_internal((AppState *)ctx, true);
}

static void show_history_results(AppState *app, const char *query) {
    MediaList list;
    media_list_init(&list);
    list.heading = tt_strdup("History");
    history_build_media_list(&app->history, query, app->cfg.original_titles, &list);
    ui_set_list(app->ui, &list, false);
    ui_set_status(app->ui, "History (%zu of %zu videos)",
                  ui_get_list(app->ui)->count, app->history.count);
}

static ssize_t history_index_for_id(const MediaList *list, const char *video_id) {
    if (!list || !video_id || !video_id[0]) return -1;
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->items[i].id, video_id) == 0) return (ssize_t)i;
    }
    return -1;
}

static void show_history_results_preserving(AppState *app, const char *query,
                                            const char *selected_id,
                                            ssize_t old_selected_idx, double scroll_y) {
    MediaList list;
    media_list_init(&list);
    list.heading = tt_strdup("History");
    history_build_media_list(&app->history, query, app->cfg.original_titles, &list);

    ssize_t selected_idx = history_index_for_id(&list, selected_id);
    if (selected_idx < 0) selected_idx = old_selected_idx;
    http_pool_set_active_detail_gen(app->pool, ++app->detail_gen);
    ui_restore_list_state(app->ui, &list, selected_idx, scroll_y);
    ui_set_status(app->ui, "History (%zu of %zu videos)",
                  ui_get_list(app->ui)->count, app->history.count);
}

static void cb_filter_history(void *ctx, const char *query) {
    AppState *app = ctx;
    follow_detach(app);
    if (app->view_mode != MODE_HISTORY ||
        (app->last_query && strcmp(app->last_query, query) == 0)) return;
    char *copy = tt_strdup(query);
    if (!copy) return;
    free(app->last_query);
    app->last_query = copy;
    http_pool_set_active_detail_gen(app->pool, ++app->detail_gen);
    show_history_results(app, query);
}

static void cb_mark_watched(void *ctx, const MediaItem *item) {
    AppState *app = ctx;
    if (!app || !item || item->kind != ITEM_VIDEO || !item->id[0]) return;

    const MediaList *current = ui_get_list(app->ui);
    const ssize_t old_selected_idx = ui_get_selected_index(app->ui);
    char selected_id[sizeof(item->id)] = {0};
    if (current && old_selected_idx >= 0 && (size_t)old_selected_idx < current->count) {
        snprintf(selected_id, sizeof(selected_id), "%s", current->items[old_selected_idx].id);
    }
    const double scroll_y = ui_get_list_scroll(app->ui);

    if (!open_history(app)) {
        ui_set_status(app->ui, "Could not save watch history");
        return;
    }
    if (history_contains(&app->history, item->id)) {
        ui_mark_video_watched(app->ui, item->id);
        ui_set_status(app->ui, "Already in watch history");
        return;
    }
    if (!history_store_record(app->history_store, item, (int64_t)time(NULL))) {
        ui_set_status(app->ui, "Could not save watch history");
        return;
    }

    bool refreshed = refresh_history(app);
    ui_mark_video_watched(app->ui, item->id);
    if (app->view_mode == MODE_HISTORY) {
        show_history_results_preserving(app, app->last_query, selected_id,
                                        old_selected_idx, scroll_y);
        sync_selected_item_details(app);
    } else if (refreshed) {
        ui_refresh_watched(app->ui);
    }
    if (!refreshed) {
        ui_set_status(app->ui, "Saved watch history; could not refresh history");
    } else if (app->view_mode != MODE_HISTORY) {
        ui_set_status(app->ui, "Marked as watched");
    }
}

static void cb_remove_history(void *ctx, const char *video_id) {
    AppState *app = ctx;
    if (!app || !video_id || !video_id[0]) return;

    const MediaList *current = ui_get_list(app->ui);
    const ssize_t old_selected_idx = ui_get_selected_index(app->ui);
    char selected_id[sizeof(((MediaItem *)0)->id)] = {0};
    if (current && old_selected_idx >= 0 && (size_t)old_selected_idx < current->count) {
        snprintf(selected_id, sizeof(selected_id), "%s", current->items[old_selected_idx].id);
    }
    const double scroll_y = ui_get_list_scroll(app->ui);

    if (!open_history(app) || !history_store_remove(app->history_store, video_id)) {
        ui_set_status(app->ui, "Could not remove from watch history");
        return;
    }

    history_remove(&app->history, video_id);
    bool refreshed = refresh_history(app);
    if (!refreshed) history_remove(&app->history, video_id);

    if (app->view_mode == MODE_HISTORY) {
        show_history_results_preserving(app, app->last_query, selected_id,
                                        old_selected_idx, scroll_y);
        sync_selected_item_details(app);
    } else {
        ui_refresh_watched(app->ui);
    }
    if (!refreshed) {
        ui_set_status(app->ui, "Removed from watch history; could not refresh history");
    } else {
        ui_set_status(app->ui, "Removed from watch history");
    }
}

static void cb_show_history(void *ctx) {
    AppState *app = ctx;
    follow_detach(app);
    if (!(app->has_view && app->view_mode == MODE_HISTORY)) {
        push_current_nav(app);
    }
    bump_list_gen(app);
    app->view_mode = MODE_HISTORY;
    app->has_view = true;
    free(app->last_query);
    app->last_query = NULL;
    free(app->last_heading);
    app->last_heading = tt_strdup("History");
    ui_set_error(app->ui, NULL);
    ui_set_busy(app->ui, false);
    ui_set_search_text(app->ui, "");
    bool history_loaded = refresh_history(app);
    show_history_results(app, "");
    if (!history_loaded) ui_set_status(app->ui, "Could not load watch history");
    sync_ui_nav(app);
    sync_selected_item_details(app);
    enqueue_original_title_jobs_from(app, 0);
}

static void cb_select_item(void *ctx, size_t index) {
    AppState *app = ctx;
    MediaList *ml = ui_get_list(app->ui);
    if (!ml || index >= ml->count) return;
    follow_detach(app);
    const MediaItem *it = &ml->items[index];
    if (it->kind == ITEM_VIDEO && it->id[0]) {
        submit_next(app, it->id, NULL, false, false, false, MODE_NEXT, false);
    } else {
        app->detail_gen++;
        http_pool_set_active_detail_gen(app->pool, app->detail_gen);
    }
}

struct AppPlayback {
    PlayerFeedback feedback;
    bool failure_status, playback_osd, auto_retry;
    AppPlayback *next;
    PlayerObserver *observer;
    PlayerTarget target;
    MediaItem current;
    MediaItem successor;
    MediaItem manual;
    long long manual_entry, automatic_tail, obsolete_tail, title_entry;
    size_t insert_at;
    uint64_t manual_deadline;
    bool mutation_failed, unsupported_version;
    PlayerMode mode;
    MediaItem retained[TT_PLAYER_QUEUE_CAP];
    long long retained_ids[TT_PLAYER_QUEUE_CAP];
    size_t retained_count;
    unsigned forward_count;
    /* 0 idle, 1 probe, 2 append, 3 title, 4 removal, 5 advance, 6 insertion. */
    int queue_stage, queue_ack;
    long long queue_entry, mutation_current;
    uint64_t capability_deadline, mutation_deadline, session;
    char probe_title[512];
    bool extension_stopped, compatibility_noticed;
    uint64_t route_round;
    bool route_done, route_valid;
    long long cleanup_entry;
    bool retained_played[TT_PLAYER_QUEUE_CAP];
    long long late_advance_entry, late_successor;

    char visited[TT_PLAYER_REPLACEMENT_LIMIT + 1][sizeof(((MediaItem *)0)->id)];
    size_t visited_count;
    long long entry;
    long long previous_entry;
    long long host_load_entry;
    char keep_open[8];
    uint64_t generation;
    uint64_t deadline;
    bool pending;
    bool automatic;
    bool eof;
    bool dormant;
    bool sponsor_done;
    SponsorBlockMode sponsor_mode;
    bool sponsor_normalized;
    bool sponsor_markers_added;
    bool sponsor_prompt;
    bool sponsor_attempted;
    bool sponsor_key_pending;
    uint64_t sponsor_generation;
    SponsorSegments *sponsor_segments;
    SponsorSegment *sponsor_interval;
    SponsorSegment *sponsor_seek_interval;
};

static void follow_drop_result(AppState *app) {
    if (app->follow_result_present && app->follow_result.data && app->follow_result.free_data)
        app->follow_result.free_data(app->follow_result.data);
    memset(&app->follow_result, 0, sizeof(app->follow_result));
    app->follow_result_present = false;
}

static void follow_detach(AppState *app) {
    app->follow_intent_session = 0;
    app->follow_round_active = false;
    follow_drop_result(app);
    ++app->follow_epoch;
    if (!app->follow_session) return;
    app->follow_session = 0;
    /* Also cancel a route request bound before its initial response. */
    bump_list_gen(app);
    http_pool_set_active_detail_gen(app->pool, ++app->detail_gen);
    app->follow_pending = false;
    app->follow_attempted = false;
    app->follow_entry = 0;
    app->follow_video_id[0] = 0;
    ui_set_busy(app->ui, false);
    ui_set_loading_more(app->ui, false);
}

static void cb_browse(void *ctx) { follow_detach(ctx); }

static AppPlayback *follow_find(AppState *app, uint64_t session) {
    for (AppPlayback *p = app->playback; p; p = p->next)
        if (p->session == session) return p;
    return NULL;
}

static long long cb_queue_entry(void *ctx, uint64_t session) {
    AppPlayback *p = follow_find(ctx, session);
    return p && !p->unsupported_version && p->mode != PLAYER_MODE_FALLBACK && p->entry > 0 ? p->entry : 0;
}

static void manual_finish(AppState *app, AppPlayback *p, const char *error) {
    if (!p->manual_entry) return;
    if (error) ui_set_status(app->ui, "%s", error);
    media_item_free_fields(&p->manual);
    p->manual_entry = 0;
}

static void cb_play_next(void *ctx, uint64_t session, long long entry, const MediaItem *item) {
    AppState *app = ctx;
    AppPlayback *p = follow_find(app, session);
    if (!p || entry <= 0 || entry != cb_queue_entry(ctx, session) || !item ||
        item->kind != ITEM_VIDEO || !item->id[0] || !strcmp(item->id, p->current.id)) {
        ui_set_status(app->ui, "Playback changed");
    } else if (p->manual_entry) {
        ui_set_status(app->ui, "Play Next is busy");
    } else if (p->mutation_failed || player_feedback_listening(&p->feedback)) {
        ui_set_status(app->ui, "Play Next unavailable");
    } else if (!media_item_copy(&p->manual, item)) {
        media_item_free_fields(&p->manual);
        ui_set_status(app->ui, "Play Next failed");
    } else {
        p->manual_entry = entry;
        p->manual_deadline = player_clock_ms() + 7500;
        p->generation = 0;
        p->pending = false;
        if (p->queue_stage != 2) media_item_free_fields(&p->successor);
        if (p->mode == PLAYER_MODE_PENDING && !p->queue_stage && !app->cfg.autoplay)
            p->capability_deadline = 0;
        ui_set_status(app->ui, "Queuing next…");
    }
}

static bool follow_live(const AppPlayback *play, const PlayerPlayback *state) {
    char url[128];
    return play && play->entry > 0 && state->loaded && state->entry == play->entry &&
        player_build_playback_url(&play->current, url, sizeof(url)) && !strcmp(url, state->path) &&
        (play->mode != PLAYER_MODE_QUEUE || queue_shape(play, state, false) ||
         ((play->queue_stage == 2 || play->queue_stage == 6) && queue_shape(play, state, true)));
}

static bool queue_confirm_current(AppState *app, AppPlayback *play, const PlayerPlayback *state, size_t current);
static void follow_sample(AppState *app, AppPlayback *play, const PlayerPlayback *state);
static void follow_host_sample(AppState *app, AppPlayback *play);
static void follow_finish_round(AppState *app);
static void apply_next_job_result(AppState *app, const HttpResult *res);

static bool follow_route_matches(AppState *app, const char *id) {
    const MediaItem *it = ui_get_detail_item(app->ui);
    return (app->view_mode == MODE_VIDEO || app->view_mode == MODE_NEXT) &&
        app->last_next_video_id && !strcmp(app->last_next_video_id, id) &&
        it && !strcmp(it->id, id);
}

static void follow_bind_route(AppState *app) {
    if (app->follow_session || app->follow_intent_session) return;
    ++app->follow_round;
    app->follow_round_active = true;
    app->follow_round_list = app->list_gen;
    app->follow_round_detail = app->detail_gen;
    for (AppPlayback *p = app->playback; p; p = p->next) {
        if (!p->session || !follow_route_matches(app, p->current.id)) continue;
        p->route_round = app->follow_round;
        p->route_done = p->route_valid = false;
    }
    for (AppPlayback *p = app->playback; p; p = p->next)
        if (p->route_round == app->follow_round) follow_host_sample(app, p);
    follow_finish_round(app);
}

static void follow_present(AppState *app, AppPlayback *play, bool push) {
    follow_drop_result(app);
    ++app->follow_epoch;
    if (app->follow_pending) {
        bump_list_gen(app);
        http_pool_set_active_detail_gen(app->pool, ++app->detail_gen);
        app->follow_pending = false;
        ui_set_busy(app->ui, false);
    }
    NextJobReq *req = calloc(1, sizeof(*req));
    MediaList basic = {0};
    char *id = tt_strdup(play->current.id);
    char *heading = tt_strdup("Video and recommendations");
    if (req) req->video_id = tt_strdup(play->current.id);
    basic.heading = tt_strdup("Video and recommendations");
    if (!req || !req->video_id || !id || !heading || !basic.heading ||
        !media_list_append_copy(&basic, &play->current)) {
        free_next_req(req); free(id); free(heading); media_list_free(&basic);
        request_failed(app); return;
    }
    if (!basic.items[0].title) basic.items[0].title = tt_strdup(play->current.id);
    if (!basic.items[0].title) {
        free_next_req(req); free(id); free(heading); media_list_free(&basic);
        request_failed(app); return;
    }
    req->load_list = req->direct_video = true;
    req->direct_short = play->current.is_short;
    req->hide_members_only = app->cfg.hide_members_only;
    req->hide_shorts = app->cfg.hide_shorts;
    req->original_titles = app->cfg.original_titles;
    req->follow_session = play->session;
    req->follow_epoch = app->follow_epoch;
    req->host_entry = play->entry;
    req->follow_detail_gen = app->detail_gen + 1;
    uint64_t gen = app->list_gen + 1;
    /* Submission owns req even on failure. Stage everything before changing the page. */
    if (!http_pool_submit(app->pool, JOB_NEXT, gen, req, run_next_job,
                          free_next_req, free_next_res)) {
        free(id); free(heading); media_list_free(&basic); request_failed(app); return;
    }
    if (push) push_current_nav(app);
    bump_list_gen(app);
    http_pool_set_active_detail_gen(app->pool, ++app->detail_gen);
    app->follow_list_gen = gen;
    app->follow_detail_gen = app->detail_gen;
    app->follow_pending = true;
    app->view_mode = MODE_VIDEO;
    app->has_view = true;
    free(app->last_next_video_id); app->last_next_video_id = id;
    free(app->last_heading); app->last_heading = heading;
    sync_ui_nav(app);
    ui_present_playing(app->ui, &basic, &play->current);
    ui_set_error(app->ui, NULL);
    ui_set_busy(app->ui, true);
    ui_set_status(app->ui, "Loading playing video's recommendations...");
}

static void follow_confirm(AppState *app, AppPlayback *play) {
    if (app->follow_intent_session || !app->follow_session || app->follow_session != play->session || play->entry <= 0) return;
    if (app->follow_entry == play->entry && !strcmp(app->follow_video_id, play->current.id) &&
        app->follow_attempted) return;
    /* Dedup even staging failures; Retry explicitly refreshes the latest identity. */
    app->follow_entry = play->entry;
    snprintf(app->follow_video_id, sizeof(app->follow_video_id), "%s", play->current.id);
    app->follow_attempted = true;
    follow_present(app, play, false);
}

static void follow_finish_round(AppState *app) {
    if (!app->follow_round_active) return;
    if (app->follow_round_list != app->list_gen || app->follow_round_detail != app->detail_gen) {
        app->follow_round_active = false;
        return;
    }
    AppPlayback *match = NULL;
    size_t count = 0;
    for (AppPlayback *p = app->playback; p; p = p->next) {
        if (p->route_round != app->follow_round) continue;
        if (!p->route_done) return;
        if (p->route_valid && follow_route_matches(app, p->current.id)) { match = p; ++count; }
    }
    app->follow_round_active = false;
    if (count == 1) {
        app->follow_session = match->session;
        app->follow_entry = match->entry;
        snprintf(app->follow_video_id, sizeof(app->follow_video_id), "%s", match->current.id);
        app->follow_attempted = true;
    }
}

static void follow_sample(AppState *app, AppPlayback *play, const PlayerPlayback *state) {
    bool valid = follow_live(play, state);
    if (app->follow_round_active && play->route_round == app->follow_round) {
        play->route_done = true;
        play->route_valid = valid;
    }
    if (app->follow_intent_session == play->session) {
        bool current = app->follow_intent_epoch == app->follow_epoch &&
            app->follow_intent_list == app->list_gen && app->follow_intent_detail == app->detail_gen;
        bool retry = app->follow_retry;
        app->follow_intent_session = 0;
        if (current && valid) {
            bool same = app->follow_session == play->session &&
                follow_route_matches(app, play->current.id) && app->follow_entry == play->entry &&
                app->follow_attempted;
            bool push = !retry && !follow_route_matches(app, play->current.id);
            app->follow_session = play->session;
            app->follow_entry = play->entry;
            snprintf(app->follow_video_id, sizeof(app->follow_video_id), "%s", play->current.id);
            app->follow_attempted = true;
            if (retry || !same) follow_present(app, play, push);
        } else if (current) ui_set_status(app->ui, "Playing session is no longer available");
    }
    if (app->follow_intent_session || app->follow_session != play->session) return;
    if (!valid) {
        follow_drop_result(app);
        if (app->follow_pending) {
            app->follow_pending = false;
            app->follow_attempted = false;
            ++app->follow_epoch;
            ui_set_busy(app->ui, false);
        }
        return;
    }
    follow_confirm(app, play);
    if (app->follow_result_present) {
        HttpResult result = app->follow_result;
        memset(&app->follow_result, 0, sizeof(app->follow_result));
        app->follow_result_present = false;
        apply_next_job_result(app, &result);
        if (result.data && result.free_data) result.free_data(result.data);
    }
}

/* Host callbacks can supply one fresh synchronous sample. IPC is consumed only
   by playback_tick; a pending demand keeps its scalar identity until then. */
static void follow_host_sample(AppState *app, AppPlayback *play) {
    if (!play || play->observer || !app->host.sample) return;
    PlayerPlayback state = {0};
    if (!app->host.sample(app->play_ctx, &state, false)) return;
    if (play->mode == PLAYER_MODE_QUEUE && state.loaded &&
        (queue_shape(play, &state, false) || ((play->queue_stage == 2 || play->queue_stage == 6) &&
                                             queue_shape(play, &state, true)))) {
        for (size_t i = 0; i < play->retained_count; ++i) {
            if (play->retained_ids[i] != state.entry || state.entry == play->entry) continue;
            if (queue_confirm_current(app, play, &state, i)) return;
            break;
        }
    }
    follow_sample(app, play, &state);
}

static void follow_intent(AppState *app, uint64_t session, bool retry) {
    AppPlayback *play = follow_find(app, session);
    if (!play) {
        app->follow_intent_session = 0;
        ui_set_status(app->ui, "Playing session is no longer available"); return;
    }
    if (app->follow_result_present) app->follow_attempted = false;
    follow_drop_result(app);
    app->follow_round_active = false;
    app->follow_intent_session = session;
    app->follow_intent_epoch = app->follow_epoch;
    app->follow_intent_list = app->list_gen;
    app->follow_intent_detail = app->detail_gen;
    app->follow_retry = retry;
    follow_host_sample(app, play);
}

static void cb_now_playing(void *ctx, uint64_t session) {
    follow_intent(ctx, session, false);
}

struct AppChild {
    AppChild *next;
    long long pid;
};

static void record_play_reporting(AppState *app, const MediaItem *item, bool report) {
    if (!app->cfg.save_history) return;
    if (!open_history(app) ||
        !history_store_record(app->history_store, item, (int64_t)time(NULL))) {
        if (report) ui_set_status(app->ui, "Could not save watch history");
        return;
    }
    if (!refresh_history(app) && report) ui_set_status(app->ui, "Could not refresh watch history");
    else ui_refresh_watched(app->ui);
    ui_mark_video_watched(app->ui, item->id);
}

static void record_play(AppState *app, const MediaItem *item) {
    record_play_reporting(app, item, true);
}

void app_host_file_invalidated(AppState *app) {
    if (!app || !app->cfg.mpv_auto_import) return;
    if (app->import_entry && app->list_gen == app->import_list_gen)
        ui_set_busy(app->ui, false);
    if (app->import_entry && !app->import_finished)
        app->import_seen_entry = 0;
    ++app->import_gen;
    app->import_entry = 0;
}

static void remember_owned_host(AppState *app, const MediaItem *item, long long previous) {
    app->owned_previous_entry = previous;
    app->owned_entry = 0;
    snprintf(app->owned_video_id, sizeof(app->owned_video_id), "%s", item->id);
}

void app_host_file_loaded(AppState *app, long long entry, const char *original_path) {
    if (!app || !app->player_label[0] ||
        !app->host.sample || entry <= 0 || !original_path ||
        (app->cfg.mpv_auto_import && entry == app->import_seen_entry))
        return;
    app_host_file_invalidated(app);
    if (app->cfg.mpv_auto_import) app->import_seen_entry = entry;
    ParsedUrl parsed;
    bool valid = innertube_parse_input_url(original_path, &parsed) && parsed.kind == URL_VIDEO &&
        parsed.id[0] && strlen(parsed.id) < sizeof(app->import_video_id);
    for (const char *p = parsed.id; *p; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '_' || *p == '-')) valid = false;

    bool owned = valid && (app->owned_entry == entry ||
        (app->owned_video_id[0] && !app->owned_entry && entry != app->owned_previous_entry &&
         strcmp(parsed.id, app->owned_video_id) == 0));
    for (AppPlayback *play = app->playback; play; play = play->next) {
        if (play->target.endpoint[0] || play->observer) continue;
        bool pending = valid && !play->entry && !play->host_load_entry &&
            player_clock_ms() < play->deadline && entry != play->previous_entry &&
            strcmp(parsed.id, play->current.id) == 0;
        bool retained = false;
        for (size_t i = 0; i < play->retained_count; ++i)
            retained |= valid && play->retained_ids[i] == entry && !strcmp(play->retained[i].id, parsed.id);
        bool appending = valid && play->queue_stage == 2 && !strcmp(play->successor.id, parsed.id);
        appending |= valid && play->queue_stage == 6 && !strcmp(play->manual.id, parsed.id);
        owned |= play->entry == entry || play->host_load_entry == entry || pending || retained || appending;
        if (!play->entry && !play->host_load_entry && entry != play->previous_entry)
            play->host_load_entry = pending ? entry : -1;
    }
    if (owned) {
        app->owned_entry = entry;
        return;
    }
    app->owned_entry = 0;
    app->owned_video_id[0] = 0;
    if (!valid || !app->cfg.mpv_auto_import) return;
    NextJobReq *req = calloc(1, sizeof(*req));
    char *video_id = tt_strdup(parsed.id);
    char *heading = tt_strdup("Video and recommendations");
    char *pending_heading = tt_strdup("Video and recommendations");
    if (!req || !video_id || !heading || !pending_heading) {
        free(req); free(video_id); free(heading); free(pending_heading);
        return;
    }
    req->video_id = tt_strdup(parsed.id);
    if (!req->video_id) {
        free_next_req(req); free(video_id); free(heading); free(pending_heading);
        return;
    }
    req->load_list = req->direct_video = req->host_import = true;
    req->host_entry = entry;
    req->hide_members_only = app->cfg.hide_members_only;
    req->original_titles = app->cfg.original_titles;
    if (!http_pool_submit(app->pool, JOB_HOST_VIDEO, app->import_gen, req,
                          run_next_job, free_next_req, free_next_res)) {
        free(video_id); free(heading); free(pending_heading);
        return;
    }
    push_current_nav(app);
    app->import_list_gen = bump_list_gen(app);
    app->import_detail_gen = ++app->detail_gen;
    http_pool_set_active_detail_gen(app->pool, app->detail_gen);
    app->import_entry = entry;
    app->import_recorded = false;
    app->import_finished = false;
    memcpy(app->import_video_id, parsed.id, strlen(parsed.id) + 1);
    app->view_mode = MODE_VIDEO;
    app->has_view = true;
    free(app->last_next_video_id); app->last_next_video_id = video_id;
    free(app->last_heading); app->last_heading = heading;
    MediaList pending;
    media_list_init(&pending);
    pending.heading = pending_heading;
    ui_set_list(app->ui, &pending, false);
    ui_set_error(app->ui, NULL);
    ui_set_busy(app->ui, true);
    sync_ui_nav(app);
    ui_set_status(app->ui, "Opening linked video...");
}

static bool playback_keep_open(AppState *app, AppPlayback *play, const char *value, bool resume) {
    if (play->observer) return player_observer_keep_open(play->observer, value, resume);
    return app->host.keep_open(app->play_ctx, value, resume);
}

static bool sponsor_tracking(const AppPlayback *play) {
    return play->sponsor_mode != SPONSORBLOCK_OFF && !play->sponsor_done;
}

static void sponsor_clear_prompt(AppState *app, AppPlayback *play) {
    if (play->sponsor_prompt) {
        if (play->observer) player_observer_sponsor_clear(play->observer);
        else if (app->host.sponsor_clear) app->host.sponsor_clear(app->play_ctx);
    }
    play->sponsor_prompt = play->sponsor_key_pending = false;
}

static void sponsor_reset(AppState *app, AppPlayback *play) {
    sponsor_clear_prompt(app, play);
    if (play->observer) player_observer_sponsor_markers(play->observer, NULL, 0);
    free(play->sponsor_segments);
    play->sponsor_segments = NULL;
    play->sponsor_interval = play->sponsor_seek_interval = NULL;
    play->sponsor_generation = 0;
    play->sponsor_done = play->sponsor_normalized = play->sponsor_attempted = false;
    play->sponsor_markers_added = false;
}

static void release_idle_observer(AppPlayback *play) {
    /* Independent players must remain observable until their IPC closes. */
    if (play->dormant && !sponsor_tracking(play) && !play->target.endpoint[0]) {
        player_observer_destroy(play->observer);
        play->observer = NULL;
    }
}

static void *run_sponsorblock(CURL *curl, void *arg, uint64_t gen, HttpPool *pool) {
    (void)gen;
    (void)pool;
    return sponsorblock_fetch(curl, arg);
}

static void handle_sponsorblock_result(AppState *app, HttpResult *result) {
    for (AppPlayback *play = app->playback; play; play = play->next) {
        if (play->sponsor_generation != result->request_gen) continue;
        play->sponsor_segments = result->data;
        result->data = NULL;
        play->sponsor_done = !play->sponsor_segments || !play->sponsor_segments->count;
        return;
    }
    TT_DIAG_JOB("INFO", "result.discarded", result->job_type, result->request_gen, "stale_sponsor_generation");
}

void app_skip_sponsor(AppState *app) {
    if (!app) return;
    for (AppPlayback *play = app->playback; play; play = play->next) {
        if (play->sponsor_mode == SPONSORBLOCK_MANUAL &&
            !play->target.endpoint[0] && play->entry && play->sponsor_prompt) {
            play->sponsor_key_pending = true;
            return;
        }
    }
}

static void sponsor_tick(AppState *app, AppPlayback *play, const PlayerPlayback *state) {
    if (!sponsor_tracking(play)) return;
    if (!play->sponsor_generation) {
        char *id = tt_strdup(play->current.id);
        play->sponsor_generation = ++app->play_gen;
        play->sponsor_done = !id || !http_pool_submit(app->pool, JOB_SPONSORBLOCK,
            play->sponsor_generation, id, run_sponsorblock, free, free);
        return;
    }
    if (!play->sponsor_segments) return;
    if (!play->sponsor_normalized) {
        sponsorblock_normalize(play->sponsor_segments, state->duration);
        play->sponsor_normalized = true;
        if (!play->sponsor_segments->count) {
            play->sponsor_done = true;
            return;
        }
    }

    if (!play->sponsor_markers_added && isfinite(state->duration) && state->duration > 0) {
        play->sponsor_markers_added = true;
        if (play->observer)
            player_observer_sponsor_markers(play->observer, play->sponsor_segments, state->duration);
        else if (app->host.sponsor_markers)
            app->host.sponsor_markers(app->play_ctx, play->sponsor_segments, state->duration, state->entry);
    }

    if (state->sponsor_seek_succeeded && play->sponsor_seek_interval) {
        play->sponsor_seek_interval->skipped = true;
        play->sponsor_seek_interval = NULL;
    }
    bool key = state->skip_requested || play->sponsor_key_pending;
    play->sponsor_key_pending = false;
    if (state->seeking) return;
    SponsorSegment *segment = state->loaded && !state->eof ?
        sponsorblock_at(play->sponsor_segments, state->position) : NULL;
    if (segment != play->sponsor_interval) {
        sponsor_clear_prompt(app, play);
        play->sponsor_interval = segment;
        play->sponsor_attempted = false;
        key = false;
    }
    if (!segment || !state->seekable) return;

    bool manual = play->sponsor_mode == SPONSORBLOCK_MANUAL;
    if (manual && !play->sponsor_prompt) {
        play->sponsor_prompt = play->observer ?
            player_observer_sponsor_prompt(play->observer, app->cfg.sponsorblock_key) :
            app->host.sponsor_prompt && app->host.sponsor_prompt(app->play_ctx, app->cfg.sponsorblock_key);
    }
    if (play->sponsor_attempted || (manual ? !key : state->paused || segment->skipped)) return;
    play->sponsor_attempted = true;
    bool accepted = play->observer ? player_observer_sponsor_seek(play->observer, segment->end) :
        app->host.sponsor_seek && app->host.sponsor_seek(app->play_ctx, segment->end);
    if (accepted && !manual) {
        if (play->observer) play->sponsor_seek_interval = segment;
        else segment->skipped = true;
    }
}

static void playback_suspend(AppState *app, AppPlayback *play, bool restore) {
    if (restore && play->keep_open[0]) {
        PlayerPlayback snapshot = {0};
        if (!play->observer && app->host.sample(app->play_ctx, &snapshot, false)) {
            restore = snapshot.entry == play->entry;
            play->eof = snapshot.eof;
        }
        if (restore) playback_keep_open(app, play, play->keep_open, play->eof);
    }
    play->keep_open[0] = 0;
    play->generation = 0;
    play->pending = false;
    play->visited_count = 0;
    play->dormant = true;
    release_idle_observer(play);
    media_item_free_fields(&play->successor);
}

static void playback_remove(AppState *app, AppPlayback **link, bool restore) {
    AppPlayback *play = *link;
    manual_finish(app, play, "Playback changed or closed");
    if (!play->target.endpoint[0] && !play->observer && app->host.feedback)
        app->host.feedback(app->play_ctx, NULL);
    if (app->follow_intent_session == play->session) {
        app->follow_intent_session = 0;
        ui_set_status(app->ui, "Playing session is no longer available");
    }
    if (app->follow_session == play->session) follow_detach(app);
    *link = play->next;
    sponsor_reset(app, play);
    play->sponsor_done = true;
    playback_suspend(app, play, restore);
    player_observer_destroy(play->observer);
    play->observer = NULL;
    ui_set_now_playing(app->ui, play->session, NULL, NULL);
    for (size_t i = 0; i < play->retained_count; ++i) media_item_free_fields(&play->retained[i]);
    media_item_free_fields(&play->current);
    free(play);
}

typedef struct {
    char id[sizeof(((MediaItem *)0)->id)];
    char visited[TT_PLAYER_QUEUE_CAP][sizeof(((MediaItem *)0)->id)];
    size_t visited_count;
    bool hide_members_only, hide_shorts;
    uint64_t deadline;
} AutoplayRequest;

static void free_autoplay_result(void *data) {
    MediaItem *item = data;
    if (item) media_item_free_fields(item);
    free(item);
}

typedef struct {
    char id[sizeof(((MediaItem *)0)->id)];
    bool need_title;
    bool original_titles;
} AutoplayTitleRequest;

typedef struct {
    char id[sizeof(((MediaItem *)0)->id)];
    char *title;
    char *original_title;
} AutoplayTitleResult;

static void free_autoplay_title_result(void *data) {
    AutoplayTitleResult *result = data;
    if (!result) return;
    free(result->title);
    free(result->original_title);
    free(result);
}

static void *run_autoplay_title(CURL *curl, void *data, uint64_t gen, HttpPool *pool) {
    (void)gen;
    (void)pool;
    AutoplayTitleRequest *req = data;
    AutoplayTitleResult *result = calloc(1, sizeof(*result));
    if (!result) return NULL;
    snprintf(result->id, sizeof(result->id), "%s", req->id);
    if (req->need_title) {
        MediaItem detail = {0};
        if (innertube_next(curl, req->id, NULL, &detail, NULL, NULL, 0) &&
            !strcmp(detail.id, req->id) && detail.title && detail.title[0]) {
            result->title = detail.title;
            detail.title = NULL;
        }
        media_item_free_fields(&detail);
    }
    if (req->original_titles) {
        char title[4096];
        if (innertube_resolve_original_title(curl, req->id, title, sizeof(title)))
            result->original_title = tt_strdup(title);
    }
    if (!result->title && !result->original_title) {
        free_autoplay_title_result(result);
        return NULL;
    }
    return result;
}

static void request_autoplay_title(AppState *app, AppPlayback *play) {
    bool need_title = !play->successor.title || !play->successor.title[0];
    if (!need_title && !app->cfg.original_titles) return;
    AutoplayTitleRequest *req = calloc(1, sizeof(*req));
    if (!req) return;
    snprintf(req->id, sizeof(req->id), "%s", play->successor.id);
    req->need_title = need_title;
    req->original_titles = app->cfg.original_titles;
    (void)http_pool_submit(app->pool, JOB_AUTOPLAY_TITLE, play->generation, req,
                           run_autoplay_title, free, free_autoplay_title_result);
}

static void apply_autoplay_title(MediaItem *item, const AutoplayTitleResult *result) {
    if (result->title) {
        char *copy = tt_strdup(result->title);
        if (copy) { free(item->title); item->title = copy; }
    }
    if (result->original_title) {
        char *copy = tt_strdup(result->original_title);
        if (copy) { free(item->original_title); item->original_title = copy; }
    }
}

static void handle_autoplay_title_result(AppState *app, const HttpResult *res) {
    const AutoplayTitleResult *result = res->data;
    if (!result || !app->cfg.autoplay) return;
    for (AppPlayback *play = app->playback; play; play = play->next) {
        if (!play->generation || play->generation != res->request_gen) continue;
        if (play->successor.id[0] && !strcmp(play->successor.id, result->id)) {
            apply_autoplay_title(&play->successor, result);
            return;
        }
    }
}

static void *run_autoplay(CURL *curl, void *data, uint64_t gen, HttpPool *pool) {
    (void)gen;
    AutoplayRequest *req = data;
    const char *visited[TT_PLAYER_QUEUE_CAP];
    for (size_t i = 0; i < req->visited_count; ++i) visited[i] = req->visited[i];
    for (int attempt = 0; attempt < 2; ++attempt) {
        uint64_t now = player_clock_ms();
        if (now >= req->deadline || req->deadline - now < 1500) {
            TT_DIAG_JOB("WARN", "request.failed", JOB_AUTOPLAY, gen, "selection_timeout");
            break;
        }
        uint64_t usable = req->deadline - now - 500;
        long timeout_ms = (long)(usable < 9000 ? usable : 9000);
        MediaItem *item = calloc(1, sizeof(*item));
        if (!item) break;
        bool retryable = false;
        if (attempt) TT_DIAG_JOB("INFO", "request.retry", JOB_AUTOPLAY, gen, "transient_failure");
        if (innertube_autoplay(curl, req->id, visited, req->visited_count,
                               req->hide_members_only, req->hide_shorts,
                               timeout_ms, &retryable, item)) return item;
        free_autoplay_result(item);
        if (!retryable || attempt != 0 || http_pool_should_stop(pool)) break;
    }
    return NULL;
}

static bool request_autoplay(AppState *app, AppPlayback *play) {
    if (play->visited_count > TT_PLAYER_QUEUE_CAP) return false;
    AutoplayRequest *req = calloc(1, sizeof(*req));
    if (!req) return false;
    snprintf(req->id, sizeof(req->id), "%s", play->current.id);
    req->visited_count = play->visited_count;
    memcpy(req->visited, play->visited, req->visited_count * sizeof(req->visited[0]));
    req->hide_members_only = app->cfg.hide_members_only;
    req->hide_shorts = app->cfg.hide_shorts;
    play->generation = ++app->play_gen;
    uint64_t now = player_clock_ms();
    play->deadline = now + 20000;
    req->deadline = play->deadline;
    return http_pool_submit(app->pool, JOB_AUTOPLAY, play->generation, req,
                            run_autoplay, free, free_autoplay_result);
}

static void handle_autoplay_result(AppState *app, const HttpResult *res) {
    for (AppPlayback *play = app->playback; play; play = play->next) {
        if (play->generation != res->request_gen || !play->pending) continue;
        play->pending = false;
        if (!app->cfg.autoplay) {
            play->generation = 0;
            return;
        }
        if (player_clock_ms() >= play->deadline) {
            play->extension_stopped = true;
            TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen,
                        "expired_autoplay_selection");
            return;
        }
        const MediaItem *next = res->data;
        if (!next) {
            play->extension_stopped = true;
            TT_DIAG_JOB("WARN", "request.failed", res->job_type, res->request_gen, "empty_autoplay_result");
            return;
        }
        for (size_t i = 0; i < play->visited_count; i++) {
            if (strcmp(play->visited[i], next->id) == 0) {
                play->extension_stopped = true;
                TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "duplicate_autoplay_item");
                return;
            }
        }
        if (!media_item_copy(&play->successor, next)) {
            media_item_free_fields(&play->successor);
            play->extension_stopped = true;
            TT_DIAG_JOB("WARN", "request.failed", res->job_type, res->request_gen, "copy_failed");
        } else {
            request_autoplay_title(app, play);
        }
        return;
    }
    TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "stale_playback_generation");
}

static bool queue_send(AppState *app, AppPlayback *play, PlayerQueueAction action,
                       long long entry, const MediaItem *item, const char *title, int stage,
                       const PlayerPlayback *snapshot) {
    PlayerQueueCommand cmd = {action, play->mutation_current ? play->mutation_current : play->entry,
                              entry, item, title, snapshot ? snapshot->queue : NULL,
                              snapshot ? snapshot->queue_count : 0};
    int result = play->observer ?
        (player_observer_queue(play->observer, &app->cfg, &cmd) ? 0 : -1) :
        (app->host.queue ? app->host.queue(app->play_ctx, &app->cfg, &cmd) : -1);
    /* Next and insertion may have taken effect despite an unsuccessful reply. */
    if (result < 0 && stage != 5 && stage != 6) return false;
    play->queue_stage = stage;
    play->queue_ack = result;
    play->queue_entry = entry;
    play->mutation_deadline = player_clock_ms() + 2500;
    return true;
}

static bool queue_command(AppState *app, AppPlayback *play, PlayerQueueAction action,
                          long long entry, const MediaItem *item, const char *title, int stage) {
    return queue_send(app, play, action, entry, item, title, stage, NULL);
}

static void manual_confirm(AppState *app, AppPlayback *p, const MediaItem *item) {
    const char *title = player_video_title_for(item, app->cfg.original_titles);
    ui_set_status(app->ui, "Playing next: %s", title && *title ? title : item->id);
    manual_finish(app, p, NULL);
    p->extension_stopped = false;
}

static void manual_dispatch(AppState *app, AppPlayback *p, const PlayerPlayback *s, size_t current) {
    if (!s->loops_off || p->mutation_failed || player_feedback_listening(&p->feedback)) {
        manual_finish(app, p, "Play Next unavailable");
        return;
    }
    for (size_t i = current + 1; i < p->retained_count; ++i) {
        if (strcmp(p->manual.id, p->retained[i].id)) continue;
        if (i != current + 1) manual_finish(app, p, "Already in queue");
        else {
            if (p->automatic_tail == p->retained_ids[i]) p->automatic_tail = p->obsolete_tail = 0;
            manual_confirm(app, p, &p->manual);
        }
        return;
    }
    if (p->retained_count >= TT_PLAYER_QUEUE_CAP || p->visited_count >= TT_PLAYER_QUEUE_CAP ||
        p->forward_count >= TT_PLAYER_REPLACEMENT_LIMIT ||
        (p->target.reusable && p->target.load_count >= TT_PLAYER_REPLACEMENT_LIMIT)) {
        manual_finish(app, p, "Play Next queue is full");
        return;
    }
    if (p->target.reusable && !player_target_count_load(&p->target, &app->cfg)) {
        manual_finish(app, p, "Play Next failed");
        return;
    }
    p->insert_at = current + 1;
    queue_send(app, p, PLAYER_QUEUE_INSERT, p->entry, &p->manual, NULL, 6, s);
}

static void queue_notice(AppState *app, AppPlayback *play, bool titles) {
    if (play->compatibility_noticed || !app->cfg.autoplay) return;
    play->compatibility_noticed = true;
    ui_set_playback_notice(app->ui, titles ? "Autoplay on; playlist titles unavailable" :
                  "Autoplay on; playlist history requires mpv 0.42+");
}

static bool queue_shape(const AppPlayback *play, const PlayerPlayback *state, bool appended) {
    if (!state->queue_valid || state->queue_count > TT_PLAYER_QUEUE_CAP ||
        state->queue_count != play->retained_count + (appended ? 1 : 0))
        return false;
    size_t at = play->queue_stage == 6 ? play->insert_at : play->retained_count;
    if (appended) {
        char url[128];
        const MediaItem *item = play->queue_stage == 6 ? &play->manual : &play->successor;
        if (at >= state->queue_count || state->queue[at].id <= 0 ||
            !player_build_playback_url(item, url, sizeof(url)) || strcmp(state->queue[at].url, url)) return false;
    }
    for (size_t i = 0; i < play->retained_count; ++i) {
        char url[128];
        size_t j = i + (appended && i >= at);
        if (appended && state->queue[at].id == play->retained_ids[i]) return false;
        if (!player_build_playback_url(&play->retained[i], url, sizeof(url)) ||
            state->queue[j].id != play->retained_ids[i] || strcmp(state->queue[j].url, url)) return false;
    }
    return true;
}

static bool queue_confirm_current(AppState *app, AppPlayback *play,
                                  const PlayerPlayback *state, size_t current) {
    char url[128];
    if (!player_build_playback_url(&play->retained[current], url, sizeof(url)) ||
        strcmp(state->path, url)) return false;
    if (play->entry != state->entry) {
        MediaItem copy = {0};
        if (!media_item_copy(&copy, &play->retained[current])) return false;
        media_item_free_fields(&play->current);
        play->current = copy;
        sponsor_reset(app, play);
        play->entry = state->entry;
        play->generation = 0;
        play->pending = false;
        if (play->queue_stage != 2) media_item_free_fields(&play->successor);
        play->retained_played[current] = true;
        if (play->automatic_tail == state->entry) play->automatic_tail = play->obsolete_tail = 0;
        record_play(app, &play->current);
        if (!play->observer) app->owned_entry = state->entry;
    }
    ui_set_now_playing(app->ui, play->session, play->current.id,
                       player_video_title_for(&play->current, app->cfg.original_titles));
    follow_sample(app, play, state);
    sponsor_tick(app, play, state);
    return true;
}

/* Only call after ownership reconciliation and with no mutation outstanding.
   A rejected restore keeps the saved value for a later coherent snapshot. */
static void queue_restore(AppState *app, AppPlayback *play, const PlayerPlayback *state) {
    if (!play->queue_stage && follow_live(play, state) && play->keep_open[0] &&
        playback_keep_open(app, play, play->keep_open, state->eof)) play->keep_open[0] = 0;
}

static void retain_insertion(AppState *app, AppPlayback *p, const PlayerPlayback *s) {
    size_t i = p->insert_at;
    if (i < p->retained_count && p->retained_ids[i] == p->automatic_tail)
        p->obsolete_tail = p->automatic_tail;
    for (size_t j = p->retained_count; j > i; --j) {
        p->retained[j] = p->retained[j - 1];
        p->retained_ids[j] = p->retained_ids[j - 1];
        p->retained_played[j] = p->retained_played[j - 1];
        memcpy(p->visited[j], p->visited[j - 1], sizeof(p->visited[j]));
    }
    p->retained[i] = p->manual;
    memset(&p->manual, 0, sizeof(p->manual));
    p->retained_ids[i] = p->title_entry = s->queue[i].id;
    p->retained_played[i] = false;
    memcpy(p->visited[i], p->retained[i].id, sizeof(p->visited[i]));
    ++p->visited_count;
    ++p->retained_count;
    ++p->forward_count;
    manual_confirm(app, p, &p->retained[i]);
}

static bool queue_tick(AppState *app, AppPlayback *play, const PlayerPlayback *state, uint64_t now) {
    int stage = play->queue_stage;
    play->eof = state->eof;
    play->mutation_current = state->entry;
    if (stage == 6) {
        int ack = play->queue_ack ? play->queue_ack : state->queue_result;
        if (ack) play->queue_ack = ack;
        if (!state->loaded) ui_set_now_playing(app->ui, play->session, NULL, NULL);
        if (queue_shape(play, state, true)) {
            if (!ack && now < play->mutation_deadline) return true;
            retain_insertion(app, play, state);
        } else if (queue_shape(play, state, false)) {
            if (ack >= 0 && now < play->mutation_deadline) return true;
            manual_finish(app, play, "Play Next failed");
            play->mutation_failed = play->extension_stopped = true;
        } else return false;
        play->queue_stage = stage = 0;
    }
    if (!queue_shape(play, state, stage == 2)) {
        /* An append can still be pending. Never issue a second mutation. */
        if (stage == 2 && queue_shape(play, state, false)) {
            if (now >= play->mutation_deadline) {
                play->queue_stage = 0;
                play->mutation_failed = play->extension_stopped = true;
            }
            if (!state->loaded) {
                ui_set_now_playing(app->ui, play->session, NULL, NULL);
                return true;
            }
            for (size_t i = 0; i < play->retained_count; ++i)
                if (play->retained_ids[i] == state->entry && state->loaded)
                    {
                        bool valid = queue_confirm_current(app, play, state, i);
                        if (valid && play->extension_stopped) queue_restore(app, play, state);
                        return valid;
                    }
            return false;
        }
        if (stage == 4 && state->queue_count + 1 == play->retained_count &&
            play->automatic_tail == play->queue_entry &&
            state->entry != play->queue_entry) {
            if (!play->queue_ack && !state->queue_result && now < play->mutation_deadline) return true;
            play->automatic_tail = play->obsolete_tail = 0;
            --play->retained_count;
            if (play->visited_count) --play->visited_count;
            media_item_free_fields(&play->retained[play->retained_count]);
            play->queue_stage = 0;
            if (!queue_shape(play, state, false)) return false;
        } else return false;
    }
    if (stage == 4 && state->entry == play->queue_entry) {
        /* It began playing before removal: retain it and stop mutations. */
        play->extension_stopped = true;
    }
    if (stage == 5) {
        int ack = play->queue_ack ? play->queue_ack : state->queue_result;
        if (ack) play->queue_ack = ack;
        if (!app->cfg.autoplay) play->late_successor = 0;
        bool advanced = state->loaded && state->entry == play->late_successor &&
                        play->late_successor && play->entry == play->late_advance_entry;
        if (now < play->mutation_deadline &&
            (!ack || !state->loaded || (ack > 0 && state->entry == play->late_advance_entry))) {
            if (!state->loaded) ui_set_now_playing(app->ui, play->session, NULL, NULL);
            return true;
        }
        play->queue_stage = 0;
        play->late_successor = 0;
        if (!advanced) {
            play->mutation_failed = play->extension_stopped = true;
        } else {
            /* queue_shape verified every retained ID and URL. Check the loaded path too. */
            size_t i = 0;
            while (i < state->queue_count && state->queue[i].id != state->entry) ++i;
            if (i == state->queue_count || strcmp(state->path, state->queue[i].url)) return false;
            TT_DIAG("INFO", "autoplay", "advance.confirmed", "ack=%d", ack);
        }
    }
    bool published = false;
    for (size_t i = 0; i < play->retained_count; ++i) {
        if (play->retained_ids[i] == state->entry && state->loaded) {
            if (!queue_confirm_current(app, play, state, i)) return false;
            published = true;
        }
    }
    if (!state->loaded) {
        ui_set_now_playing(app->ui, play->session, NULL, NULL);
        follow_sample(app, play, state);
    }
    if (play->queue_stage) {
        int ack = play->queue_ack ? play->queue_ack : state->queue_result;
        if (!ack && now < play->mutation_deadline) return true;
        if (stage == 4) {
            if (state->entry != play->queue_entry) {
                if (ack > 0 && now < play->mutation_deadline) return true;
                ui_set_status(app->ui, "Could not remove the remaining suggestion");
                play->mutation_failed = play->extension_stopped = true;
            }
        } else if (stage == 3) {
            size_t index = 0;
            while (index < play->retained_count && play->retained_ids[index] != play->queue_entry) ++index;
            if (index == play->retained_count) return false;
            const char *title = player_video_title_for(&play->retained[index], app->cfg.original_titles);
            if (ack < 1 || strcmp(state->queue[index].title, title)) {
                TT_DIAG("WARN", "autoplay", "title.degraded", "reason=unconfirmed");
                queue_notice(app, play, true);
            }
        } else if (ack < 1) {
            play->extension_stopped = true;
            queue_notice(app, play, true);
            play->queue_stage = 0;
            if (stage != 2 || !queue_shape(play, state, true)) {
                queue_restore(app, play, state);
                return true;
            }
        }
        if (stage == 2) {
            size_t i = play->retained_count;
            long long appended = state->queue[i].id;
            if (state->loaded && !published &&
                (state->entry != appended || strcmp(state->path, state->queue[i].url))) return false;
            if (!media_item_copy(&play->retained[i], &play->successor)) return false;
            play->retained_ids[i] = appended;
            play->automatic_tail = appended;
            play->retained_played[i] = false;
            ++play->retained_count;
            ++play->forward_count;
            memcpy(play->visited[play->visited_count++], play->retained[i].id, sizeof(play->visited[0]));
            media_item_free_fields(&play->successor);
            const char *title = player_video_title_for(&play->retained[i], app->cfg.original_titles);
            play->queue_stage = 0;
            if (!play->extension_stopped && state->loaded && app->cfg.autoplay &&
                !queue_command(app, play, PLAYER_QUEUE_TITLE, play->retained_ids[i], NULL, title, 3)) {
                TT_DIAG("WARN", "autoplay", "title.degraded", "reason=rejected");
                queue_notice(app, play, true);
            }
            if (play->extension_stopped) queue_restore(app, play, state);
            return true;
        }
        play->queue_stage = 0;
    }
    /* During loading, path and playing-entry properties can describe different
       files. The unchanged owned queue is sufficient to keep observing; only
       a loaded, matching entry may publish metadata or extend the queue. */
    if (!state->loaded) return true;
    size_t current = 0;
    while (current < play->retained_count && play->retained_ids[current] != state->entry) ++current;
    if (current == play->retained_count) return false;
    char url[128];
    if (!player_build_playback_url(&play->retained[current], url, sizeof(url)) || strcmp(state->path, url))
        return false;
    if (!published && !queue_confirm_current(app, play, state, current)) return false;
    if (play->title_entry) {
        long long id = play->title_entry;
        play->title_entry = 0;
        const MediaItem *item = &play->retained[play->insert_at];
        const char *title = player_video_title_for(item, app->cfg.original_titles);
        if (!queue_command(app, play, PLAYER_QUEUE_TITLE, id, NULL, title && *title ? title : item->id, 3))
            queue_notice(app, play, true);
        return true;
    }
    if (play->manual_entry) {
        manual_dispatch(app, play, state, current);
        return true;
    }
    if (!state->loops_off) play->extension_stopped = true;
    if (!app->cfg.autoplay || play->obsolete_tail) {
        play->generation = 0; play->pending = false;
        media_item_free_fields(&play->successor);
        long long tail = play->retained_ids[play->retained_count - 1];
        if (tail == play->automatic_tail && !play->retained_played[play->retained_count - 1] && current + 1 < play->retained_count &&
            play->cleanup_entry != tail) {
            play->cleanup_entry = tail; /* A failed attempt must not storm each poll. */
            if (!queue_command(app, play, PLAYER_QUEUE_REMOVE, tail, NULL, NULL, 4))
                ui_set_status(app->ui, "Could not remove the remaining suggestion");
        }
        queue_restore(app, play, state);
        return true;
    }
    if (play->generation && !play->pending && !play->successor.id[0] && current + 1 == play->retained_count)
        play->extension_stopped = true;
    if (play->extension_stopped) { queue_restore(app, play, state); return true; }
    if (current + 1 < play->retained_count) {
        if (state->eof && play->automatic_tail == play->retained_ids[current + 1] && play->late_advance_entry != play->entry) {
            play->late_advance_entry = play->entry;
            play->late_successor = play->retained_ids[current + 1];
            queue_command(app, play, PLAYER_QUEUE_NEXT, play->entry, NULL, NULL, 5);
        }
        return true;
    }
    if (play->retained_count >= TT_PLAYER_QUEUE_CAP || play->forward_count >= TT_PLAYER_REPLACEMENT_LIMIT ||
        play->visited_count >= TT_PLAYER_QUEUE_CAP) {
        play->extension_stopped = true;
        queue_restore(app, play, state);
        return true;
    }
    if (play->pending && now >= play->deadline) {
        TT_DIAG_JOB("WARN", "request.failed", JOB_AUTOPLAY, play->generation, "selection_timeout");
        play->pending = false; play->extension_stopped = true;
        queue_restore(app, play, state);
        return true;
    }
    if (!play->generation) {
        if (strcmp(state->keep_open, "yes") && state->keep_open[0]) {
            if (!playback_keep_open(app, play, "yes", false)) return false;
            snprintf(play->keep_open, sizeof(play->keep_open), "%s", state->keep_open);
        }
        play->pending = request_autoplay(app, play);
        if (!play->pending) play->extension_stopped = true;
    } else if (!play->pending && play->successor.id[0]) {
        if (play->target.reusable && !player_target_count_load(&play->target, &app->cfg)) {
            play->extension_stopped = true;
            queue_restore(app, play, state);
            return true;
        }
        if (!queue_command(app, play, PLAYER_QUEUE_APPEND, play->entry, &play->successor, NULL, 2))
            play->mutation_failed = play->extension_stopped = true;
    }
    if (play->extension_stopped) queue_restore(app, play, state);
    return true;
}

static void feedback_bind(AppState *app, AppPlayback *play) {
    if (play->observer) player_observer_feedback(play->observer, &play->feedback);
    else if (app->host.feedback) app->host.feedback(app->play_ctx, &play->feedback);
}

static void feedback_begin(AppState *app, AppPlayback *play, uint64_t now) {
    if (!play->playback_osd && !play->auto_retry) return;
    long long id = play->target.entry_id;
    if (!play->observer && app->host.load_entry) {
        id = app->host.load_entry(app->play_ctx);
        play->target.entry_id = id;
    }
    play->feedback = (PlayerFeedback){.phase=FEEDBACK_PENDING, .entry=id, .previous=play->previous_entry,
                                     .validated=id > 0, .began=now};
    feedback_bind(app, play);
}

static void feedback_show(AppState *app, AppPlayback *play, bool final, uint64_t now) {
    PlayerFeedback *f = &play->feedback;
    if (!play->playback_osd) return;
    const char *text = player_feedback_text(f), *duration = final ? "5000" : "1250";
    if (play->observer) {
        if (!player_observer_show(play->observer, text, duration) && final) {
            ui_set_status(app->ui, "%s", text);
            play->failure_status = true;
        }
    } else if (app->host.show) app->host.show(app->play_ctx, text, duration);
    if (!final) f->refresh = now + 1000;
}

/* Return true while startup must hold the ordinary playback state machine.
   Only a coherent playlist can authorize replay, even for a known load ID. */
static bool feedback_tick(AppState *app, AppPlayback *play, const PlayerPlayback *state,
                          int ready, uint64_t now) {
    PlayerFeedback *f = &play->feedback;
    if (f->phase == FEEDBACK_OFF) return false;
    bool queue = play->mode == PLAYER_MODE_QUEUE;
    if (!player_feedback_listening(f) && (!queue || ready <= 0 || state->loaded ||
        state->entry <= 0 || state->entry == play->entry || state->entry == f->entry)) return false;
    bool shape = ready > 0 && (queue ? queue_shape(play, state, false) :
                               state->queue_valid && state->queue_count == 1);
    if (queue && shape && !player_feedback_listening(f))
        player_feedback_start(f, state->entry, now);
    if (!player_feedback_listening(f)) return false;

    size_t index = 0;
    if (queue) {
        while (index < play->retained_count && play->retained_ids[index] != f->entry) ++index;
        if (index == play->retained_count) {
            if (play->queue_stage != 2 && play->queue_stage != 6) player_feedback_cancel(f);
            return false;
        }
    }
    char url[128];
    if (!player_build_playback_url(queue ? &play->retained[index] : &play->current, url, sizeof(url))) {
        player_feedback_cancel(f);
        return false;
    }
    if (ready < 0) {
        if (play->playback_osd && f->validated && f->phase == FEEDBACK_ERROR) {
            f->phase = FEEDBACK_FINAL;
            ui_set_status(app->ui, "%s", player_feedback_text(f));
            play->failure_status = true;
        } else player_feedback_cancel(f);
        return false;
    }
    if (f->rejected) {
        f->phase = FEEDBACK_FINAL;
        feedback_show(app, play, true, now);
        return false;
    }
    if (ready > 0 && state->entry == play->previous_entry && state->entry > 0 && !queue)
        return false;
    bool matches = shape && state->queue[index].id > 0 &&
        (!f->entry || f->entry == state->queue[index].id) && !strcmp(state->queue[index].url, url) &&
        (!state->entry || state->entry == state->queue[index].id) &&
        (!state->selected || state->selected == state->queue[index].id);
    if (ready > 0 && !matches && (state->entry > 0 || state->queue_count || f->phase == FEEDBACK_WAIT)) {
        player_feedback_cancel(f);
        return false;
    }
    /* mpv can clear the playing flag between start-file and the first
       post-error sample. Validate the started ID against its original row. */
    if (matches && f->started && f->phase == FEEDBACK_ERROR) f->validated = true;
    if (matches && state->entry && f->phase != FEEDBACK_REPLAY &&
        (!state->path[0] || !strcmp(state->path, url))) {
        f->entry = state->entry;
        f->validated = f->started = true;
        if (state->loaded && !strcmp(state->path, url)) player_feedback_loaded(f);
    }
    if (!player_feedback_listening(f)) return false;
    if ((f->phase == FEEDBACK_WAIT && (!matches || state->loaded) && now >= f->retry_at + 2500) ||
        (f->phase != FEEDBACK_WAIT && (f->phase != FEEDBACK_ERROR || !f->validated) && now >= f->began + 15000)) {
        player_feedback_cancel(f);
        return false;
    }
    if (!f->validated) return false;
    if (f->phase == FEEDBACK_ERROR) {
        unsigned delay = f->cause == PLAYER_VERIFY ? 5000 : f->cause == PLAYER_TRANSIENT ? 3000 : 0;
        if (delay && play->auto_retry && !f->spent) {
            f->phase = FEEDBACK_WAIT;
            f->retry_at = f->failed + delay;
            f->refresh = 0;
        } else f->phase = FEEDBACK_FINAL;
    }
    if (f->phase == FEEDBACK_WAIT && f->cause == PLAYER_LIMIT) f->phase = FEEDBACK_FINAL;
    if (f->phase == FEEDBACK_WAIT && now >= f->retry_at && matches && !state->loaded) {
        f->spent = true;
        f->retry_at = 0;
        f->cause = PLAYER_UNKNOWN;
        f->started = false;
        f->phase = FEEDBACK_REPLAY;
        f->began = now;
        f->refresh = 0;
        if (!queue) play->deadline = now + 15000;
        bool sent = play->observer ? player_observer_replay(play->observer, index, f->entry, url) :
                    app->host.replay && app->host.replay(app->play_ctx, index, f->entry, url);
        if (!sent) f->phase = FEEDBACK_FINAL;
    }
    if (f->phase == FEEDBACK_FINAL) {
        f->retry_at = 0;
        feedback_show(app, play, true, now);
        return false;
    }
    if (play->playback_osd && now >= f->refresh &&
        (f->phase != FEEDBACK_PENDING || f->spent || now >= f->began + 500))
        feedback_show(app, play, false, now);
    return f->phase == FEEDBACK_WAIT || f->phase == FEEDBACK_REPLAY;
}

static bool playback_tick(AppState *app, AppPlayback *play, bool *restore) {
    PlayerPlayback state = {0};
    int ready = play->observer ? player_observer_poll(play->observer, &state) :
                (int)app->host.sample(app->play_ctx, &state, sponsor_tracking(play));
    uint64_t now = player_clock_ms();
    *restore = play->entry != 0 && ready >= 0;
    /* IPC enforces its own sample timeout and may still return the changed
       playlist after a lost reply. A host with no sample has no such timer. */
    if (!ready && !play->observer && play->queue_stage == 6 && now >= play->mutation_deadline) {
        manual_finish(app, play, "Play Next timed out");
        *restore = false;
        return false;
    }
    if (play->manual_entry && play->queue_stage != 6) {
        if (now >= play->manual_deadline) manual_finish(app, play, "Play Next timed out");
        else if (ready > 0 && (!state.loaded || state.entry != play->manual_entry || state.eof))
            manual_finish(app, play, "Playback changed");
        else if (ready > 0 && !state.loops_off) manual_finish(app, play, "Play Next unavailable with loops");
    }
    if (play->feedback.phase != FEEDBACK_OFF) {
        bool hold = feedback_tick(app, play, &state, ready, now);
        feedback_bind(app, play);
        if (hold) return true;
        if (play->feedback.phase == FEEDBACK_FINAL && !play->entry)
            return ready >= 0 && play->observer && !player_observer_flushed(play->observer);
    }
    if (ready < 0) return false;
    if (ready == 0) return play->entry != 0 || now < play->deadline;
    if (state.version_known) play->unsupported_version = !state.version_supported;

    char expected[128];
    if (!player_build_playback_url(&play->current, expected, sizeof(expected))) return false;
    if (!play->entry) {
        if (state.entry <= 0 || state.entry == play->previous_entry ||
            (play->target.entry_id > 0 && state.entry != play->target.entry_id) ||
            strcmp(state.path, expected) != 0 || !state.loaded) {
            ui_set_now_playing(app->ui, play->session, NULL, NULL);
            return now < play->deadline;
        }
        record_play(app, &play->current);
        play->entry = state.entry;
    }

    if (play->mode == PLAYER_MODE_QUEUE) {
        bool valid = queue_tick(app, play, &state, now);
        if (!valid) *restore = false;
        return valid;
    }
    if (state.entry != play->entry || strcmp(state.path, expected) != 0) {
        *restore = false;
        return false;
    }
    if (!state.loaded) { ui_set_now_playing(app->ui, play->session, NULL, NULL); follow_sample(app, play, &state); return true; }
    ui_set_now_playing(app->ui, play->session, play->current.id,
                       player_video_title_for(&play->current, app->cfg.original_titles));
    follow_sample(app, play, &state);
    if (play->mode == PLAYER_MODE_PENDING && (app->cfg.autoplay || play->manual_entry || play->queue_stage == 1)) {
        if (!play->capability_deadline) play->capability_deadline = now + 2500;
        if (!state.single) return false;
        if (play->queue_stage == 1) {
            int ack = play->queue_ack ? play->queue_ack : state.queue_result;
            if (!ack && now < play->capability_deadline) return true;
            bool confirmed = ack == 1 && state.queue_valid && state.queue_count == 1 &&
                state.queue[0].id == play->entry && !strcmp(state.queue[0].title, play->probe_title);
            play->queue_stage = 0;
            if (confirmed && media_item_copy(&play->retained[0], &play->current)) {
                play->retained_ids[0] = play->entry;
                play->retained_count = 1;
                play->retained_played[0] = true;
                play->mode = PLAYER_MODE_QUEUE;
                play->feedback.retained_ids = play->retained_ids;
                play->feedback.retained_count = &play->retained_count;
                snprintf(play->visited[play->visited_count++], sizeof(play->visited[0]), "%s", play->current.id);
                return queue_tick(app, play, &state, now);
            }
            play->mode = PLAYER_MODE_FALLBACK;
            queue_notice(app, play, true);
        } else if (now >= play->capability_deadline || (state.version_known && !state.version_supported)) {
            play->mode = PLAYER_MODE_FALLBACK;
            queue_notice(app, play, false);
        } else if (state.version_supported && state.queue_valid && state.queue_count == 1 &&
                   state.queue[0].id == play->entry && !strcmp(state.queue[0].url, expected)) {
            const char *title = state.queue[0].title[0] ? state.queue[0].title :
                player_video_title_for(&play->current, app->cfg.original_titles);
            if (!title || !*title) title = play->current.id;
            snprintf(play->probe_title, sizeof(play->probe_title), "%s", title);
            if (queue_command(app, play, PLAYER_QUEUE_TITLE, play->entry, NULL, play->probe_title, 1)) return true;
            play->mode = PLAYER_MODE_FALLBACK;
            queue_notice(app, play, true);
        } else if (now >= play->capability_deadline) {
            play->mode = PLAYER_MODE_FALLBACK;
            queue_notice(app, play, false);
        } else return true;
        manual_finish(app, play, "Play Next unavailable on this player");
    }
    play->eof = state.eof;
    *restore = true;
    sponsor_tick(app, play, &state);
    if (play->dormant) {
        release_idle_observer(play);
        return true;
    }
    if (play->pending && now >= play->deadline)
        TT_DIAG_JOB("WARN", "request.failed", JOB_AUTOPLAY, play->generation, "selection_timeout");
    if (!app->cfg.autoplay || !state.single || !state.keep_open[0] ||
        (play->pending && now >= play->deadline) ||
        (play->generation && !play->pending && !play->successor.id[0])) {
        playback_suspend(app, play, true);
        return true;
    }

    if (!play->generation) {
        if (play->visited_count >= TT_PLAYER_REPLACEMENT_LIMIT + 1 ||
            (play->target.reusable && play->target.load_count >= TT_PLAYER_REPLACEMENT_LIMIT)) {
            playback_suspend(app, play, true);
            return true;
        }
        if (strcmp(state.keep_open, "yes") != 0) {
            if (!playback_keep_open(app, play, "yes", false)) return false;
            snprintf(play->keep_open, sizeof(play->keep_open), "%s", state.keep_open);
        }
        snprintf(play->visited[play->visited_count++], sizeof(play->visited[0]), "%s", play->current.id);
        play->pending = request_autoplay(app, play);
        if (!play->pending) playback_suspend(app, play, true);
        return true;
    }

    if (play->pending) return true;
    if (!state.eof) return true;

    if (play->target.reusable && !player_target_count_load(&play->target, &app->cfg)) return false;
    TuiTubeConfig options = app->cfg;
    options.mpv_playback_osd = play->playback_osd;
    options.mpv_auto_retry = play->auto_retry;
    bool loaded = play->observer ? player_observer_load(play->observer, &options, &play->successor) :
                  app->host.advance(app->play_ctx, &options, &play->successor, NULL, 0);
    if (!loaded) {
        if (!play->observer) app->owned_video_id[0] = 0;
        return false;
    }
    if (!play->observer) remember_owned_host(app, &play->successor, play->entry);
    sponsor_reset(app, play);
    play->sponsor_mode = app->cfg.sponsorblock;
    if (sponsor_tracking(play)) player_observer_sponsor_enable(play->observer);
    media_item_free_fields(&play->current);
    play->current = play->successor;
    memset(&play->successor, 0, sizeof(play->successor));
    play->previous_entry = play->entry;
    play->host_load_entry = 0;
    play->target.entry_id = 0;
    play->generation = 0;
    play->entry = 0;
    play->keep_open[0] = 0;
    play->deadline = now + 15000;
    play->automatic = true;
    feedback_begin(app, play, now);
    play->eof = false;
    return true;
}

bool app_poll_playback(AppState *app) {
    bool tracking = false;
    for (AppPlayback **link = &app->playback; *link;) {
        AppPlayback *play = *link;
        bool restore = false;
        if (playback_tick(app, play, &restore)) {
            release_idle_observer(play);
            tracking = true;
            link = &play->next;
        } else {
            if (app->cfg.autoplay && !play->entry && !play->automatic && !play->failure_status)
                ui_set_status(app->ui, "Autoplay is unavailable for this video");
            playback_remove(app, link, restore);
        }
    }
    follow_finish_round(app);
    for (AppChild **link = &app->children; *link;) {
        AppChild *child = *link;
        if (player_child_running(child->pid)) link = &child->next;
        else {
            *link = child->next;
            free(child);
        }
    }
    return tracking || app->children;
}

static void track_playback(AppState *app, const MediaItem *item, const PlayerTarget *target,
                           bool host, long long previous_entry, uint64_t accepted) {
    AppPlayback *play = calloc(1, sizeof(*play));
    if (!play) return;
    if (target) {
        play->target = *target;
        play->observer = player_observer_create(target);
    }
    if ((!host && !play->observer) || !media_item_copy(&play->current, item)) {
        player_observer_destroy(play->observer);
        media_item_free_fields(&play->current);
        free(play);
        if (app->cfg.autoplay) ui_set_status(app->ui, "Autoplay is unavailable");
        return;
    }
    play->session = ++app->play_gen;
    play->sponsor_mode = app->cfg.sponsorblock;
    if (target && sponsor_tracking(play)) player_observer_sponsor_enable(play->observer);
    play->deadline = accepted + 15000;
    play->previous_entry = previous_entry;
    play->playback_osd = app->cfg.mpv_playback_osd;
    play->auto_retry = app->cfg.mpv_auto_retry;
    feedback_begin(app, play, accepted);
    play->next = app->playback;
    app->playback = play;
    if (follow_route_matches(app, item->id)) {
        follow_detach(app);
        app->follow_session = play->session;
    }
}

static void cancel_target(AppState *app, const char *endpoint) {
    for (AppPlayback **link = &app->playback; *link;) {
        AppPlayback *play = *link;
        bool same = endpoint ? strcmp(play->target.endpoint, endpoint) == 0 : !play->target.endpoint[0];
        if (same) playback_remove(app, link, false);
        else link = &play->next;
    }
}

static void cb_toggle_autoplay(void *ctx) {
    AppState *app = ctx;
    app->cfg.autoplay = !app->cfg.autoplay;
    for (AppPlayback **link = &app->playback; *link;) {
        AppPlayback *play = *link;
        if (play->mode == PLAYER_MODE_QUEUE) {
            play->generation = 0;
            play->pending = false;
            play->late_successor = 0;
            if (play->queue_stage != 2) media_item_free_fields(&play->successor);
        } else if (!app->cfg.autoplay) {
            if (play->entry && !play->dormant) playback_suspend(app, play, true);
        } else if (play->dormant) {
            if (play->target.endpoint[0] && !play->observer) {
                play->observer = player_observer_create(&play->target);
                if (!play->observer) {
                    playback_remove(app, link, false);
                    continue;
                }
            }
            play->deadline = player_clock_ms() + 15000;
            play->dormant = false;
        }
        link = &play->next;
    }
    bool saved = config_save_autoplay(&app->cfg);
    ui_set_status(app->ui, "Autoplay %s%s", app->cfg.autoplay ? "on" : "off",
                  saved ? "" : " for this session (could not save setting)");
}

static void play_video(AppState *app, const MediaItem *it, bool separate) {
    char err[256] = {0};
    const bool plugin = app->player_label[0] != 0;
    const bool host = plugin && !separate;
    PlayerTarget target = {0};
    PlayerPlayback previous = {0};
    bool played;
    if (host || (!separate && player_is_vlc(app->cfg.player_path) && app->play_fn)) {
        if (host && app->host.sample) app->host.sample(app->play_ctx, &previous, false);
        played = app->play_fn && app->play_fn(app->play_ctx, &app->cfg, it, err, sizeof(err));
    } else {
        TuiTubeConfig cfg = app->cfg;
        if (plugin && player_is_vlc(cfg.player_path)) cfg.player_path = NULL;
        AppChild *child = plugin ? calloc(1, sizeof(*child)) : NULL;
        if (plugin && !child) {
            ui_set_status(app->ui, "Out of memory");
            return;
        }
        played = player_launch_target(&cfg, it, separate, true, &target, err, sizeof(err));
        if (played && child && target.child_pid > 0) {
            child->pid = target.child_pid;
            child->next = app->children;
            app->children = child;
        } else {
            free(child);
        }
    }

    if (played) {
        uint64_t accepted = player_clock_ms();
        if (host) {
            remember_owned_host(app, it, previous.entry);
            cancel_target(app, NULL);
        } else if (target.reusable) {
            for (AppPlayback *old = app->playback; old; old = old->next) {
                if (!strcmp(old->target.endpoint, target.endpoint) && !strcmp(old->target.marker, target.marker)) {
                    previous.entry = old->entry ? old->entry : old->feedback.entry;
                    break;
                }
            }
            cancel_target(app, target.endpoint);
        }
        const char *pname = app->player_label[0]
                                ? app->player_label
                                : (app->cfg.player_path ? app->cfg.player_path : "mpv");
        const char *vtitle = player_video_title_for(it, app->cfg.original_titles);
        bool warn_ytdlp = false;
        bool has_custom_ytdlp = (app->cfg.ytdlp_path && app->cfg.ytdlp_path[0] != '\0');
        if ((!app->player_label[0] && !player_is_vlc(pname)) || has_custom_ytdlp) {
            bool has_ytdlp = true;
            player_check_deps(&app->cfg, NULL, &has_ytdlp);
            warn_ytdlp = !has_ytdlp;
        }
        if (warn_ytdlp && has_custom_ytdlp) {
            ui_set_status(app->ui,
                          "Launched %s: %s (warning: ytdlp_path '%s' not found)",
                          pname, vtitle, app->cfg.ytdlp_path);
        } else if (warn_ytdlp) {
            ui_set_status(app->ui,
                          "Launched %s: %s (warning: yt-dlp not found — install yt-dlp or set ytdlp_path)",
                          pname, vtitle);
        } else {
            ui_set_status(app->ui, "Launched %s: %s", pname, vtitle);
        }
        if (!host && player_is_vlc(app->cfg.player_path) && !separate) record_play(app, it);
        if ((host && app->host.sample) || (!host && !player_is_vlc(app->cfg.player_path)) || separate)
            track_playback(app, it, host ? NULL : &target, host, previous.entry, accepted);
    } else {
        if (host) app->owned_video_id[0] = 0;
        ui_set_status(app->ui, "%s", err[0] ? err : "Playback unavailable");
    }
}

static void cb_play_separate(void *ctx, const MediaItem *item) {
    if (item && item->kind == ITEM_VIDEO && item->id[0]) play_video(ctx, item, true);
}

static void cb_activate_item(void *ctx, size_t index) {
    AppState *app = ctx;
    MediaList *ml = ui_get_list(app->ui);
    if (!ml || index >= ml->count) return;
    MediaItem *it = &ml->items[index];
    if (it->kind == ITEM_VIDEO) {
        play_video(app, it, false);
    } else if (it->kind == ITEM_CHANNEL) {
        follow_detach(app);
        submit_browse(app, it->id, INNERTUBE_CHAN_VIDEOS_PARAMS, NULL, it->title, false, true);
    } else if (it->kind == ITEM_PLAYLIST) {
        follow_detach(app);
        char *vl = (strncmp(it->id, "VL", 2) == 0) ? tt_strdup(it->id) : tt_asprintf("VL%s", it->id);
        submit_browse(app, vl, NULL, NULL, it->title, false, true);
        free(vl);
    }
}

static void cb_play_playlist(void *ctx) {
    AppState *app = ctx;
    const MediaItem *it = ui_get_detail_item(app->ui);
    if (!it || it->kind != ITEM_PLAYLIST || !it->id[0]) {
        ui_set_status(app->ui, "Select a playlist to play");
        return;
    }
    char err[256] = {0};
    bool host = app->player_label[0] != 0;
    PlayerTarget target = {0};
    bool use_hook = host || (player_is_vlc(app->cfg.player_path) && app->play_fn);
    bool played = use_hook ? app->play_fn && app->play_fn(app->play_ctx, &app->cfg, it, err, sizeof(err))
                           : player_launch_target(&app->cfg, it, false, false, &target, err, sizeof(err));
    if (played) {
        if (host) cancel_target(app, NULL);
        else if (target.reusable) cancel_target(app, target.endpoint);
        const char *pname = app->player_label[0]
                                ? app->player_label
                                : (app->cfg.player_path ? app->cfg.player_path : "mpv");
        const char *ptitle = (it->title && it->title[0]) ? it->title : it->id;
        bool warn_ytdlp = false;
        bool has_custom_ytdlp = (app->cfg.ytdlp_path && app->cfg.ytdlp_path[0] != '\0');
        if ((!app->player_label[0] && !player_is_vlc(pname)) || has_custom_ytdlp) {
            bool has_ytdlp = true;
            player_check_deps(&app->cfg, NULL, &has_ytdlp);
            warn_ytdlp = !has_ytdlp;
        }
        if (warn_ytdlp && has_custom_ytdlp) {
            ui_set_status(app->ui,
                          "Launched %s: playlist %s (warning: ytdlp_path '%s' not found)",
                          pname, ptitle, app->cfg.ytdlp_path);
        } else if (warn_ytdlp) {
            ui_set_status(app->ui,
                          "Launched %s: playlist %s (warning: yt-dlp not found — install yt-dlp or set ytdlp_path)",
                          pname, ptitle);
        } else {
            ui_set_status(app->ui, "Launched %s: playlist %s", pname, ptitle);
        }
    } else {
        ui_set_status(app->ui, "%s", err[0] ? err : "Playback unavailable");
    }
}

static void cb_download_video(void *ctx) {
    AppState *app = ctx;
    const MediaItem *it = ui_get_detail_item(app->ui);
    if (!it || it->kind != ITEM_VIDEO || !it->id[0]) {
        ui_set_status(app->ui, "Select a video to download");
        return;
    }
    char dir[PATH_MAX] = {0};
    char err[256] = {0};
    bool ffmpeg_present = false;
    if (player_download_start(&app->cfg, it, dir, sizeof(dir), &ffmpeg_present, err, sizeof(err))) {
        if (ffmpeg_present) {
            ui_set_status(app->ui, "Downloading to %s: %s",
                          dir, player_video_title_for(it, app->cfg.original_titles));
        } else {
            ui_set_status(app->ui, "Downloading to %s: %s (no ffmpeg; often 360p)",
                          dir, player_video_title_for(it, app->cfg.original_titles));
        }
        wayland_request_redraw(app->wl);
    } else {
        ui_set_status(app->ui, "%s", err[0] ? err : "Failed to start download");
    }
}

static void cb_view_channel(void *ctx) {
    AppState *app = ctx;
    follow_detach(app);
    const MediaItem *it = ui_get_detail_item(app->ui);
    if (!it) return;
    const char *cid = (it->kind == ITEM_CHANNEL) ? it->id : it->author_id;
    const char *name = (it->kind == ITEM_CHANNEL) ? it->title : it->author;
    if (!cid || !cid[0]) {
        ui_set_status(app->ui, "No channel ID available for this item");
        return;
    }
    submit_browse(app, cid, INNERTUBE_CHAN_VIDEOS_PARAMS, NULL, name ? name : "Channel", false, true);
}

static bool in_channel(const AppState *app) {
    return app && app->view_mode == MODE_BROWSE && app->last_browse_id &&
        !strncmp(app->last_browse_id, "UC", 2);
}

static void cb_switch_channel_tab(void *ctx, ChannelTab tab) {
    AppState *app = ctx;
    if (!in_channel(app) || tab < CHANNEL_TAB_VIDEOS || tab > CHANNEL_TAB_PLAYLISTS ||
        app->channel_tab == tab) return;
    follow_detach(app);
    submit_browse_view(app, app->last_browse_id, NULL, NULL, app->last_heading,
                       false, true, tab, CHANNEL_SORT_NEWEST, NULL);
}

static void cb_channel_sort(void *ctx, ChannelSort sort) {
    AppState *app = ctx;
    if (!in_channel(app) || app->channel_tab != CHANNEL_TAB_VIDEOS ||
        sort < CHANNEL_SORT_NEWEST || sort > CHANNEL_SORT_OLDEST || app->channel_sort == sort) return;
    follow_detach(app);
    submit_browse_view(app, app->last_browse_id, NULL, NULL, app->last_heading,
                       false, true, CHANNEL_TAB_VIDEOS, sort, NULL);
}

static void cb_channel_search(void *ctx, const char *query) {
    AppState *app = ctx;
    if (!in_channel(app) || !query) return;
    ParsedUrl parsed;
    if (innertube_parse_input_url(query, &parsed)) {
        cb_search(app, query, ui_get_filter(app->ui));
        return;
    }
    const char *p = query + strspn(query, " \t\r\n\v\f");
    ChannelTab tab = *p ? CHANNEL_TAB_SEARCH : CHANNEL_TAB_VIDEOS;
    if (tab == app->channel_tab &&
        (tab == CHANNEL_TAB_SEARCH ? (app->last_query && !strcmp(app->last_query, query)) :
                                    app->channel_sort == CHANNEL_SORT_NEWEST)) return;
    follow_detach(app);
    submit_browse_view(app, app->last_browse_id, NULL, NULL, app->last_heading,
                       false, true, tab, CHANNEL_SORT_NEWEST, *p ? query : NULL);
}

static void cb_view_recommended(void *ctx) {
    AppState *app = ctx;
    follow_detach(app);
    const MediaItem *it = ui_get_detail_item(app->ui);
    if (!it || it->kind != ITEM_VIDEO || !it->id[0]) return;
    submit_next(app, it->id, NULL, true, false, true, MODE_NEXT, false);
}

static void cb_navigate_back(void *ctx) {
    AppState *app = ctx;
    follow_detach(app);
    NavEntry entry = {0};
    if (!nav_stack_pop(&app->nav_stack, &entry)) {
        sync_ui_nav(app);
        ui_set_status(app->ui, "Nothing to go back to");
        return;
    }

    bump_list_gen(app);
    app->view_mode = (ViewMode)entry.view_mode;
    app->has_view = true;
    app->last_filter = (SearchFilter){
        (SearchSort)entry.filter_sort,
        (SearchType)entry.filter_type,
        entry.filter_live_only
    };
    app->channel_tab = entry.channel_tab;
    app->channel_sort = entry.channel_sort;
    if (app->view_mode == MODE_SEARCH) ui_set_filter(app->ui, app->last_filter);
    free(app->last_query); app->last_query = entry.query; entry.query = NULL;
    free(app->last_browse_id); app->last_browse_id = entry.browse_id; entry.browse_id = NULL;
    free(app->last_browse_params); app->last_browse_params = entry.browse_params; entry.browse_params = NULL;
    free(app->last_next_video_id); app->last_next_video_id = entry.next_video_id; entry.next_video_id = NULL;
    free(app->last_heading); app->last_heading = entry.heading; entry.heading = NULL;

    ui_set_error(app->ui, NULL);
    ui_set_busy(app->ui, false);
    app->channel_snapshot_valid = in_channel(app);
    if (app->channel_snapshot_valid) ui_set_channel_search_text(app->ui,
        app->channel_tab == CHANNEL_TAB_SEARCH ? app->last_query : "");
    else if (app->view_mode == MODE_HISTORY || app->view_mode == MODE_SEARCH)
        ui_set_search_text(app->ui, app->last_query);
    bool history_loaded = true;
    if (app->view_mode == MODE_HISTORY) {
        char selected_id[sizeof(((MediaItem *)0)->id)] = {0};
        if (entry.selected_idx >= 0 && (size_t)entry.selected_idx < entry.list.count) {
            snprintf(selected_id, sizeof(selected_id), "%s",
                     entry.list.items[entry.selected_idx].id);
        }
        history_loaded = refresh_history(app);
        show_history_results_preserving(app, app->last_query, selected_id,
                                        entry.selected_idx, entry.scroll_y);
    } else if (app->view_mode == MODE_FAVORITES) {
        const MediaItem *selected = entry.selected_idx >= 0 &&
            (size_t)entry.selected_idx < entry.list.count ?
            &entry.list.items[entry.selected_idx] : NULL;
        refresh_favorites(app, selected ? selected->id : NULL,
                          selected ? selected->kind : ITEM_CHANNEL,
                          entry.selected_idx, entry.scroll_y);
    } else {
        ui_restore_list_state(app->ui, &entry.list, entry.selected_idx, entry.scroll_y);
    }
    sync_ui_nav(app);
    sync_selected_item_details(app);

    const MediaList *cur = ui_get_list(app->ui);
    if (app->view_mode == MODE_HISTORY && !history_loaded) {
        ui_set_status(app->ui, "Back to %s; could not refresh watch history",
                      (cur && cur->heading && cur->heading[0]) ? cur->heading : "History");
    } else {
        ui_set_status(app->ui, "Back to %s",
                      (cur && cur->heading && cur->heading[0]) ? cur->heading : "previous view");
    }
    nav_entry_free_fields(&entry);
}

static void cb_retry(void *ctx) {
    AppState *app = ctx;
    if (app->follow_session) {
        follow_intent(app, app->follow_session, true);
        return;
    }
    if (!app->has_view) return;
    switch (app->view_mode) {
        case MODE_SEARCH:
            if (app->last_query && app->last_query[0]) {
                run_search_query(app, app->last_query, app->last_filter, false);
            }
            break;
        case MODE_BROWSE:
            if (app->last_browse_id && app->last_browse_id[0]) {
                submit_browse_view(app, app->last_browse_id, app->last_browse_params,
                              NULL, app->last_heading, false, false,
                              app->channel_tab, app->channel_sort, app->last_query);
            }
            break;
        case MODE_VIDEO:
        case MODE_NEXT:
            if (app->last_next_video_id && app->last_next_video_id[0]) {
                submit_next(app, app->last_next_video_id, NULL, true, false, false, app->view_mode, false);
            }
            break;
        case MODE_FEED:
            run_feed_internal(app, false);
            break;
        default:
            break;
    }
}

static void cb_toggle_favorite(void *ctx) {
    AppState *app = ctx;
    if (app->favorites_load_failed) {
        ui_set_status(app->ui, "Cannot save favorites: repair the unreadable favorites file first");
        return;
    }
    const MediaItem *it = ui_get_detail_item(app->ui);
    if (!it) return;

    FavoriteItem fi = {0};
    if (it->kind == ITEM_CHANNEL || it->kind == ITEM_PLAYLIST) {
        fi.kind = it->kind;
        snprintf(fi.id, sizeof(fi.id), "%s", it->id);
        fi.title = tt_strdup((it->title && it->title[0]) ? it->title : it->id);
        fi.thumbnail_url = it->thumbnail_url;
        fi.extra_info = it->view_count_text;
    } else if (it->author_id && it->author_id[0]) {
        fi.kind = ITEM_CHANNEL;
        snprintf(fi.id, sizeof(fi.id), "%s", it->author_id);
        fi.title = tt_strdup((it->author && it->author[0]) ? it->author : it->author_id);
        fi.thumbnail_url = it->author_thumbnail_url;
    } else {
        ui_set_status(app->ui, "Cannot favorite: missing channel/playlist ID");
        return;
    }

    if (!fi.title) { ui_set_status(app->ui, "Could not save favorites"); return; }
    FavoriteList candidate = {0};
    bool ok = true;
    for (size_t i = 0; ok && i < app->favs.count; i++)
        ok = favlist_add(&candidate, &app->favs.items[i]);
    bool removing = favlist_contains(&app->favs, fi.id);
    if (ok) ok = removing ? favlist_remove(&candidate, fi.id) : favlist_add(&candidate, &fi);
    MediaList view = {0};
    if (ok && app->view_mode == MODE_FAVORITES) ok = build_favorites(&candidate, &view);
    char *fp = favlist_path(app);
    if (ok) ok = fp && favlist_save(&candidate, fp);
    free(fp);
    if (ok) {
        ssize_t selected = ui_get_selected_index(app->ui);
        const MediaItem *current = ui_get_selected_item(app->ui);
        char selected_id[sizeof(fi.id)] = {0};
        ItemKind kind = current ? current->kind : ITEM_CHANNEL;
        if (current) snprintf(selected_id, sizeof(selected_id), "%s", current->id);
        double scroll = ui_get_list_scroll(app->ui);
        favlist_free(&app->favs);
        app->favs = candidate;
        memset(&candidate, 0, sizeof(candidate));
        if (app->view_mode == MODE_FAVORITES) {
            restore_favorites(app, &view, selected_id, kind, selected, scroll);
            sync_selected_item_details(app);
        }
        ui_set_status(app->ui, "%s favorites: %s", removing ? "Removed from" : "Added to", fi.title);
    } else ui_set_status(app->ui, "Could not save favorites");
    media_list_free(&view);
    favlist_free(&candidate);
    free(fi.title);

    wayland_request_redraw(app->wl);
}

static void cb_clear_cache(void *ctx) {
    AppState *app = ctx;
    thumb_cache_clear(app->thumbs);
    ui_set_status(app->ui, "Thumbnail cache cleared");
}

static void cb_request_thumb(void *ctx, const char *key, const char *url) {
    AppState *app = ctx;
    ThumbJobReq *req = calloc(1, sizeof(ThumbJobReq));
    if (req) {
        req->cache = app->thumbs;
        req->key = tt_strdup(key);
        req->url = tt_strdup(url);
        req->result = calloc(1, sizeof(*req->result));
        if (req->result) req->result->key = tt_strdup(key);
    }
    if (!req || !req->key || !req->url || !req->result || !req->result->key) {
        free_thumb_req(req);
        ui_on_thumb_request_failed(app->ui, key);
        return;
    }
    if (!http_pool_submit(app->pool, JOB_THUMBNAIL, 0, req,
                          run_thumb_job, free_thumb_req, free_thumb_res))
        ui_on_thumb_request_failed(app->ui, key);
}

bool app_init(AppState *app, const char *cli_config_dir, WaylandApp *wl,
              AppPlayVideoFn play_fn, void *play_ctx, const char *player_display_name) {
    return app_init_ex(app, cli_config_dir, NULL, wl, play_fn, play_ctx, player_display_name);
}

bool app_init_ex(AppState *app, const char *cli_config_dir, const char *override_config_file,
                 WaylandApp *wl, AppPlayVideoFn play_fn, void *play_ctx,
                 const char *player_display_name) {
    if (!app) return false;
    memset(app, 0, sizeof(*app));
    app->wl = wl;
    app->play_fn = play_fn;
    app->play_ctx = play_ctx;
    if (player_display_name && player_display_name[0]) {
        snprintf(app->player_label, sizeof(app->player_label), "%s", player_display_name);
    }

    nav_stack_init(&app->nav_stack);
    if (!config_load_from(&app->cfg, cli_config_dir, override_config_file)) {
        TT_DIAG("WARN", "app", "config.fallback", "reason=parse_failed");
        fprintf(stderr, "Warning: failed to parse config file, using defaults\n");
    }
    innertube_set_locale(app->cfg.resolved_hl, app->cfg.resolved_gl);
    innertube_original_title_cache_reset();
    char *resolved_ytdlp = player_resolve_ytdlp_path(&app->cfg, NULL);
    if (resolved_ytdlp) {
        innertube_set_ytdlp_path(resolved_ytdlp);
    } else if (app->cfg.ytdlp_path && app->cfg.ytdlp_path[0]) {
        innertube_set_ytdlp_path(app->cfg.ytdlp_path);
    } else {
        innertube_set_ytdlp_path(NULL);
    }
    free(resolved_ytdlp);

    favlist_init(&app->favs);
    char *fp = favlist_path(app);
    app->favorites_load_failed = !fp;
    if (fp) {
        app->favorites_load_failed = !favlist_load(&app->favs, fp);
        free(fp);
    }

    history_init(&app->history);
    refresh_history(app);

    app->thumbs = thumb_cache_create(app->cfg.cache_dir);
    app->pool = http_pool_create(4);
    if (!app->thumbs || !app->pool) {
        TT_DIAG("ERROR", "app", "init.failed", "stage=%s", !app->thumbs ? "thumbnail_cache" : "worker_pool");
        app_destroy(app);
        return false;
    }

    UiCallbacks ui_cbs = {
        .on_search = cb_search,
        .on_next_page = cb_next_page,
        .on_show_favorites = cb_show_favorites,
        .on_show_feed = cb_show_feed,
        .on_show_history = cb_show_history,
        .on_filter_history = cb_filter_history,
        .on_mark_watched = cb_mark_watched,
        .on_remove_history = cb_remove_history,
        .on_select_item = cb_select_item,
        .on_activate_item = cb_activate_item,
        .on_play_playlist = cb_play_playlist,
        .on_play_separate = app->player_label[0] || !player_is_vlc(app->cfg.player_path)
                                ? cb_play_separate : NULL,
        .queue_entry = cb_queue_entry,
        .on_play_next = cb_play_next,
        .on_toggle_autoplay = app->player_label[0] || !player_is_vlc(app->cfg.player_path)
                                ? cb_toggle_autoplay : NULL,
        .on_download_video = cb_download_video,
        .on_view_channel = cb_view_channel,
        .on_view_recommended = cb_view_recommended,
        .on_toggle_favorite = cb_toggle_favorite,
        .on_clear_cache = cb_clear_cache,
        .on_request_thumb = cb_request_thumb,
        .on_navigate_back = cb_navigate_back,
        .on_retry = cb_retry,
        .on_browse = cb_browse,
        .on_now_playing = cb_now_playing,
        .on_switch_channel_tab = cb_switch_channel_tab,
        .on_channel_search = cb_channel_search,
        .on_channel_sort = cb_channel_sort,
    };

    app->ui = ui_create(&app->cfg, app->wl, app->thumbs, &app->favs, &app->history, &ui_cbs, app);
    if (!app->ui) {
        TT_DIAG("ERROR", "app", "init.failed", "stage=ui");
        app_destroy(app);
        return false;
    }

    sync_ui_nav(app);

    bool has_player = true;
    bool has_ytdlp = true;
    player_check_deps(&app->cfg, &has_player, &has_ytdlp);
    bool is_plugin = (app->player_label[0] != '\0');
    const char *pname = is_plugin
                            ? app->player_label
                            : ((app->cfg.player_path && app->cfg.player_path[0]) ? app->cfg.player_path : "mpv");
    bool is_vlc = !is_plugin && player_is_vlc(pname);
    bool has_custom_ytdlp = (app->cfg.ytdlp_path && app->cfg.ytdlp_path[0] != '\0');

    if (has_custom_ytdlp && !has_ytdlp) {
        if (!is_plugin && !has_player) {
            ui_set_status(app->ui,
                          "Warning: %s and ytdlp_path '%s' not found — check tuitube.json",
                          pname, app->cfg.ytdlp_path);
        } else {
            ui_set_status(app->ui,
                          "Warning: ytdlp_path '%s' not found — check tuitube.json",
                          app->cfg.ytdlp_path);
        }
    } else if (!is_plugin && !has_player && !has_ytdlp) {
        ui_set_status(app->ui,
                      "Warning: %s and yt-dlp not found — install both to play and download videos",
                      pname);
    } else if (!is_plugin && !has_player) {
        ui_set_status(app->ui,
                      "Warning: player '%s' not found in PATH — install mpv or set player_path in tuitube.json",
                      pname);
    } else if (!has_ytdlp && (is_plugin || !is_vlc)) {
        ui_set_status(app->ui,
                      "Warning: yt-dlp not found — install yt-dlp or set ytdlp_path in tuitube.json");
    }

    if (app->favorites_load_failed)
        ui_set_status(app->ui, "Could not load favorites; favorites changes are disabled until the file is repaired");
    return true;
}

void app_destroy(AppState *app) {
    if (!app) return;
    follow_drop_result(app);
    while (app->playback) playback_remove(app, &app->playback, true);
    while (app->children) {
        AppChild *child = app->children;
        app->children = child->next;
        player_child_running(child->pid);
        free(child);
    }
    if (app->ui) {
        ui_destroy(app->ui);
        app->ui = NULL;
    }
    if (app->pool) {
        http_pool_destroy(app->pool);
        app->pool = NULL;
    }
    if (app->thumbs) {
        thumb_cache_destroy(app->thumbs);
        app->thumbs = NULL;
    }
    history_store_close(app->history_store);
    app->history_store = NULL;
    history_free(&app->history);
    favlist_free(&app->favs);
    nav_stack_free(&app->nav_stack);
    config_free(&app->cfg);
    free(app->last_query); app->last_query = NULL;
    free(app->last_browse_id); app->last_browse_id = NULL;
    free(app->last_browse_params); app->last_browse_params = NULL;
    free(app->last_next_video_id); app->last_next_video_id = NULL;
    free(app->last_heading); app->last_heading = NULL;
}

int app_notify_fd(const AppState *app) {
    if (!app || !app->pool) return -1;
    return http_pool_notify_fd(app->pool);
}

void *app_notify_handle(const AppState *app) {
    if (!app || !app->pool) return NULL;
    return http_pool_notify_handle(app->pool);
}

static void handle_list_job_result(AppState *app, const HttpResult *res) {
    if (res->request_gen != app->list_gen) {
        TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "stale_generation");
        return;
    }
    if (!res->data) { request_failed(app); return; }
    ListJobRes *lr = res->data;
    if (res->job_type == JOB_FEED && lr->feed.cancelled) {
        TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "cancelled");
        return;
    }
    TT_DIAG_JOB(lr->ok ? "INFO" : "WARN", lr->ok ? "request.completed" : "request.failed",
                res->job_type, res->request_gen, NULL);
    app->browse_pending = false;
    ui_set_busy(app->ui, false);
    if (lr->ok) {
        ui_set_error(app->ui, NULL);
        size_t title_start = 0;
        if (lr->append) {
            MediaList *cur = ui_get_list(app->ui);
            if (cur) title_start = cur->count;
        }
        ui_set_list(app->ui, &lr->list, lr->append);
        if (!lr->append) app->channel_snapshot_valid = in_channel(app);
        if (!lr->append && app->view_mode == MODE_BROWSE) {
            const MediaList *current = ui_get_list(app->ui);
            char *heading = tt_strdup(current->heading);
            if (heading) { free(app->last_heading); app->last_heading = heading; }
        }
        if (!lr->append) {
            sync_selected_item_details(app);
        }
        enqueue_original_title_jobs_from(app, title_start);
        size_t count = ui_get_list(app->ui)->count;
        if (res->job_type == JOB_FEED && (lr->feed.partial || lr->feed.failed)) {
            TT_DIAG("WARN", "app", "feed.partial", "gen=%llu complete=%zu partial=%zu failed=%zu",
                    (unsigned long long)res->request_gen, lr->feed.complete, lr->feed.partial, lr->feed.failed);
            ui_set_error(app->ui, "Some subscription feed sources could not be fully loaded");
            ui_set_status(app->ui, "Loaded %zu items · Sources: %zu complete, %zu partial, %zu failed",
                          count, lr->feed.complete, lr->feed.partial, lr->feed.failed);
        } else {
            ui_set_status(app->ui, "Loaded %zu items", count);
        }
    } else {
        const char *emsg = lr->error[0] ? lr->error : "Request failed";
        ui_set_loading_more(app->ui, false);
        if (!lr->append) {
            MediaList empty;
            media_list_init(&empty);
            empty.heading = tt_strdup(app->last_heading ? app->last_heading : "Error");
            ui_set_list(app->ui, &empty, false);
            sync_selected_item_details(app);
            ui_set_error(app->ui, emsg);
        }
        ui_set_status(app->ui, "%s", emsg);
    }
}

static void handle_original_title_result(AppState *app, const HttpResult *res) {
    OriginalTitleJobRes *ot = res->data;
    if (!ot || !ot->ok || res->request_gen != app->list_gen ||
        !ot->video_id[0] || !ot->title[0]) {
        TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen,
                    res->request_gen != app->list_gen ? "stale_generation" : "missing_title");
        return;
    }
    bool applied = false;
    MediaList *list = ui_get_list(app->ui);
    if (list) {
        for (size_t i = 0; i < list->count; i++) {
            MediaItem *it = &list->items[i];
            if (it->kind == ITEM_VIDEO && strcmp(it->id, ot->video_id) == 0) {
                if (media_item_set_original_title(it, ot->title)) {
                    applied = true;
                }
                break;
            }
        }
    }
    if (ui_set_detail_original_title(app->ui, ot->video_id, ot->title)) {
        applied = true;
    }
    bool changed;
    if (app->history_store &&
        history_store_fill_original_title(app->history_store, ot->video_id, ot->title, &changed) &&
        changed) {
        refresh_history(app);
    }
    if (applied) wayland_request_redraw(app->wl);
}

static void apply_next_job_result(AppState *app, const HttpResult *res) {
    NextJobRes *nr = res->data;
    bool followed = res->job_type == JOB_NEXT && app->follow_pending &&
        res->request_gen == app->follow_list_gen;
    if (nr && nr->follow_session && !followed) {
        TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "stale_follow_session");
        return;
    }
    if (followed) {
        AppPlayback *play = follow_find(app, app->follow_session);
        if (res->request_gen != app->list_gen || app->detail_gen != app->follow_detail_gen ||
            !play || play->entry != app->follow_entry ||
            strcmp(play->current.id, app->follow_video_id) ||
            !follow_route_matches(app, play->current.id)) {
            TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "stale_follow_state");
            return;
        }
        if (nr && (nr->follow_session != app->follow_session ||
            nr->follow_epoch != app->follow_epoch || nr->follow_detail_gen != app->detail_gen ||
            nr->host_entry != play->entry || strcmp(nr->host_video_id, play->current.id))) {
            TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "stale_follow_result");
            return;
        }
        app->follow_pending = false;
        ui_set_busy(app->ui, false);
        if (!nr || !nr->ok) {
            TT_DIAG_JOB("WARN", "request.failed", res->job_type, res->request_gen, "follow");
            const char *message = nr && nr->error[0] ? nr->error :
                "Could not load recommendations; retry";
            ui_set_error(app->ui, message);
            ui_set_status(app->ui, "%s", message);
            return;
        }
        ui_present_playing(app->ui, &nr->recommended, &nr->details);
        TT_DIAG_JOB("INFO", "request.completed", res->job_type, res->request_gen, NULL);
        enqueue_original_title_jobs_from(app, 0);
        ui_set_error(app->ui, NULL);
        ui_set_status(app->ui, "Playing video selected");
        return;
    }
    bool imported = res->job_type == JOB_HOST_VIDEO;
    HttpResult presentation = *res;
    NextJobRes failed = {.load_list = true};
    if (imported) {
        PlayerPlayback current = {0};
        if (!app->import_entry || res->request_gen != app->import_gen ||
            !app->host.sample(app->play_ctx, &current, false) || !current.loaded ||
            current.entry != app->import_entry) {
            TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "stale_host_import");
            return;
        }
        if (!nr) nr = &failed;
        if (nr != &failed && (nr->host_entry != app->import_entry ||
            strcmp(nr->host_video_id, app->import_video_id) != 0)) {
            TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "stale_host_result");
            return;
        }
        app->import_finished = true;
        if (nr->ok && strcmp(nr->details.id, app->import_video_id) != 0) {
            nr->ok = false;
            snprintf(nr->error, sizeof(nr->error), "Could not load the linked video");
        }
        if (nr->ok && !app->import_recorded) {
            app->import_recorded = true;
            record_play_reporting(app, &nr->details, app->list_gen == app->import_list_gen);
        }
        presentation.request_gen = app->import_list_gen;
        res = &presentation;
    }
    if (!nr) {
        if ((res->job_type == JOB_NEXT && res->request_gen == app->list_gen) ||
            (res->job_type == JOB_DETAIL && res->request_gen == app->detail_gen)) request_failed(app);
        return;
    }
    if (nr->load_list && res->request_gen == app->list_gen) {
        TT_DIAG_JOB(nr->ok ? "INFO" : "WARN", nr->ok ? "request.completed" : "request.failed",
                    res->job_type, res->request_gen, NULL);
        ui_set_busy(app->ui, false);
        if (nr->ok) {
            ui_set_error(app->ui, NULL);
            size_t title_start = 0;
            if (nr->append) {
                MediaList *cur = ui_get_list(app->ui);
                if (cur) title_start = cur->count;
            }
            ui_set_list(app->ui, &nr->recommended, nr->append);
            if (!nr->append && nr->details.id[0]) {
                if (!imported || app->detail_gen == app->import_detail_gen)
                    ui_set_detail_item(app->ui, &nr->details);
                else
                    sync_selected_item_details(app);
            }
            if (imported && app->cfg.save_history)
                ui_mark_video_watched(app->ui, nr->details.id);
            if (!imported && nr->bind_route) follow_bind_route(app);
            enqueue_original_title_jobs_from(app, title_start);
            if (app->view_mode == MODE_VIDEO && !nr->append) {
                ui_set_status(app->ui, "Linked video selected");
            } else {
                size_t count = ui_get_list(app->ui)->count;
                if (app->view_mode == MODE_VIDEO && count > 0) count--;
                ui_set_status(app->ui, "Loaded %zu recommended videos", count);
            }
        } else {
            const char *emsg = nr->error[0] ? nr->error : "Failed loading video";
            ui_set_loading_more(app->ui, false);
            if (!nr->append) {
                MediaList empty;
                media_list_init(&empty);
                empty.heading = tt_strdup(app->last_heading);
                ui_set_list(app->ui, &empty, false);
                sync_selected_item_details(app);
                ui_set_error(app->ui, emsg);
            }
            ui_set_status(app->ui, "%s", emsg);
        }
    } else if (!nr->load_list && res->request_gen == app->detail_gen) {
        if (nr->ok && nr->details.id[0]) {
            TT_DIAG_JOB("INFO", "request.completed", res->job_type, res->request_gen, NULL);
            ui_set_detail_item(app->ui, &nr->details);
        } else {
            TT_DIAG_JOB("WARN", "request.failed", res->job_type, res->request_gen, "missing_details");
        }
    } else {
        TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "stale_generation");
    }
}

static void handle_next_job_result(AppState *app, HttpResult *res) {
    if (res->job_type == JOB_NEXT && app->follow_pending && res->request_gen == app->follow_list_gen) {
        follow_drop_result(app);
        app->follow_result = *res;
        app->follow_result.progress_text = NULL;
        app->follow_result_present = true; /* NULL is also a completed response. */
        res->data = NULL;
        res->free_data = NULL;
        follow_host_sample(app, follow_find(app, app->follow_session));
        return;
    }
    apply_next_job_result(app, res);
}

static void handle_resolve_job_result(AppState *app, const HttpResult *res) {
    ResolveJobRes *rr = res->data;
    if (res->request_gen != app->list_gen) {
        TT_DIAG_JOB("INFO", "result.discarded", res->job_type, res->request_gen, "stale_generation");
        return;
    }
    if (!rr) { request_failed(app); return; }
    TT_DIAG_JOB(rr->ok ? "INFO" : "WARN", rr->ok ? "request.completed" : "request.failed",
                res->job_type, res->request_gen, NULL);
    if (rr->ok) {
        if (rr->parsed.kind == URL_VIDEO) {
            submit_next(app, rr->parsed.id, NULL, true, false, false, MODE_VIDEO, rr->parsed.is_short);
        } else {
            char *id = rr->parsed.kind == URL_PLAYLIST ? tt_asprintf("VL%s", rr->parsed.id) : tt_strdup(rr->parsed.id);
            char *heading = tt_strdup(rr->list.heading ? rr->list.heading : app->last_heading);
            if (!id || !heading) { free(id); free(heading); request_failed(app); return; }
            ui_set_busy(app->ui, false);
            ui_set_error(app->ui, NULL);
            app->view_mode = MODE_BROWSE;
            app->has_view = true;
            free(app->last_browse_id);
            app->last_browse_id = id;
            free(app->last_browse_params);
            app->last_browse_params = NULL;
            free(app->last_heading); app->last_heading = heading;
            ui_clear_search_if_matches(app->ui, app->last_query);
            free(app->last_query); app->last_query = NULL;
            app->channel_tab = rr->parsed.kind == URL_CHANNEL ? rr->parsed.channel_tab : CHANNEL_TAB_VIDEOS;
            app->channel_sort = CHANNEL_SORT_NEWEST;
            app->browse_pending = false;
            ui_set_list(app->ui, &rr->list, false);
            app->channel_snapshot_valid = in_channel(app);
            sync_ui_nav(app);
            sync_selected_item_details(app);
            enqueue_original_title_jobs_from(app, 0);
            ui_set_status(app->ui, "Loaded %zu items", ui_get_list(app->ui)->count);
        }
    } else {
        const char *emsg = rr->error[0] ? rr->error : "URL resolve failed";
        ui_set_busy(app->ui, false);
        MediaList empty;
        media_list_init(&empty);
        empty.heading = tt_strdup(app->last_heading ? app->last_heading : "Error");
        ui_set_list(app->ui, &empty, false);
        sync_selected_item_details(app);
        ui_set_error(app->ui, emsg);
        ui_set_status(app->ui, "%s", emsg);
    }
}

void app_process_async_results(AppState *app) {
    if (!app || !app->pool || !app->ui) return;
    http_pool_drain_notify(app->pool);
    HttpResult res;
    while (http_pool_pop_result(app->pool, &res)) {
        if (res.kind == RES_PROGRESS) {
            if (res.request_gen == app->list_gen && res.progress_text) {
                ui_set_status(app->ui, "%s", res.progress_text);
            }
            http_result_free(&res);
            continue;
        }

        TT_DIAG_JOB(res.data ? "INFO" : "WARN", "result.dispatched", res.job_type,
                    res.request_gen, res.data ? NULL : "empty_result");
        switch (res.job_type) {
            case JOB_THUMBNAIL: {
                ThumbJobRes *tr = res.data;
                if (tr && tr->key) {
                    cairo_surface_t *surf = tr->ok ? image_buffer_to_cairo(&tr->img) : NULL;
                    ui_on_thumb_loaded(app->ui, tr->key, surf);
                    if (surf) cairo_surface_destroy(surf);
                }
                break;
            }
            case JOB_SEARCH:
            case JOB_BROWSE:
            case JOB_FEED:
                handle_list_job_result(app, &res);
                break;
            case JOB_DETAIL:
            case JOB_NEXT:
            case JOB_HOST_VIDEO:
                handle_next_job_result(app, &res);
                break;
            case JOB_SPONSORBLOCK:
                handle_sponsorblock_result(app, &res);
                break;
            case JOB_AUTOPLAY:
                handle_autoplay_result(app, &res);
                break;
            case JOB_AUTOPLAY_TITLE:
                handle_autoplay_title_result(app, &res);
                break;
            case JOB_ORIGINAL_TITLE:
                handle_original_title_result(app, &res);
                break;
            case JOB_RESOLVE_URL:
                handle_resolve_job_result(app, &res);
                break;
        }
        http_result_free(&res);
    }
}

void app_poll_downloads(AppState *app) {
    if (!app || !app->ui) return;
    if (player_poll_download_progress()) {
        wayland_request_redraw(app->wl);
    }
    DownloadEvent ev;
    while (player_poll_download_event(&ev)) {
        if (ev.ok) {
            if (ev.saved_path[0]) {
                ui_set_status(app->ui, "Saved: %s", ev.saved_path);
            } else {
                ui_set_status(app->ui, "Download complete: %s",
                              ev.title[0] ? ev.title : ev.video_id);
            }
        } else {
            ui_set_status(app->ui, "Download failed (code %d): %s",
                          ev.exit_code, ev.title[0] ? ev.title : ev.video_id);
        }
        wayland_request_redraw(app->wl);
    }
}

void app_release_hidden_resources(AppState *app) {
    if (!app) return;
    http_pool_drop_thumbnails(app->pool);
    ui_release_hidden_caches(app->ui);
}
