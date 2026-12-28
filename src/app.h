#ifndef TUITUBE_APP_H
#define TUITUBE_APP_H

#include "config.h"
#include "history_store.h"
#include "http.h"
#include "image.h"
#include "innertube.h"
#include "model.h"
#include "player.h"
#include "ui.h"
#include "wayland.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    MODE_SEARCH = 0,
    MODE_BROWSE,
    MODE_NEXT,
    MODE_FEED,
    MODE_FAVORITES,
    MODE_HISTORY,
    MODE_VIDEO
} ViewMode;

typedef bool (*AppPlayVideoFn)(void *play_ctx, const TuiTubeConfig *cfg,
                               const MediaItem *video,
                               char *err_buf, size_t err_cap);

typedef struct AppPlayback AppPlayback;
typedef struct AppChild AppChild;

typedef struct {
    bool (*sample)(void *ctx, PlayerPlayback *out, bool sponsor_fields);
    bool (*keep_open)(void *ctx, const char *value, bool resume);
    AppPlayVideoFn advance;
    long long (*load_entry)(void *ctx);
    void (*feedback)(void *ctx, PlayerFeedback *attempt);
    void (*show)(void *ctx, const char *text, const char *duration);
    bool (*replay)(void *ctx, size_t index, long long entry, const char *url);
    int (*queue)(void *ctx, const TuiTubeConfig *cfg, const PlayerQueueCommand *command);
    bool (*sponsor_prompt)(void *ctx, const char *key);
    void (*sponsor_clear)(void *ctx);
    void (*sponsor_markers)(void *ctx, const SponsorSegments *segments, double duration,
                            long long entry);
    bool (*sponsor_seek)(void *ctx, double end);

} AppHostPlayback;

typedef struct {
    TuiTubeConfig cfg;
    FavoriteList favs;
    bool favorites_load_failed;
    HistoryList history;
    HistoryStore *history_store;
    ThumbCache *thumbs;
    HttpPool *pool;
    WaylandApp *wl;
    UiState *ui;

    AppPlayVideoFn play_fn;
    void *play_ctx;
    char player_label[64];
    AppHostPlayback host;
    AppPlayback *playback;
    AppChild *children;
    uint64_t play_gen;

    /* Host-thread-only identities, independent of browsing generations. */
    uint64_t import_gen, import_list_gen, import_detail_gen;
    long long import_entry, import_seen_entry;
    char import_video_id[sizeof(((MediaItem *)0)->id)];
    bool import_recorded;
    bool import_finished;
    long long owned_previous_entry, owned_entry;
    char owned_video_id[sizeof(((MediaItem *)0)->id)];

    /* Transient presentation identity; never stored in navigation snapshots. */
    uint64_t follow_session, follow_epoch, follow_list_gen, follow_detail_gen;
    long long follow_entry;
    char follow_video_id[sizeof(((MediaItem *)0)->id)];
    bool follow_pending, follow_attempted;
    /* One main-thread validation demand/result; route markers live on sessions. */
    uint64_t follow_intent_session, follow_intent_epoch;
    uint64_t follow_intent_list, follow_intent_detail;
    bool follow_retry, follow_result_present;
    HttpResult follow_result;
    uint64_t follow_round, follow_round_list, follow_round_detail;
    bool follow_round_active;

    uint64_t list_gen;
    uint64_t detail_gen;

    ViewMode view_mode;
    bool has_view;
    NavStack nav_stack;
    char *last_query;
    SearchFilter last_filter;
    char *last_browse_id;
    char *last_browse_params;
    ChannelTab channel_tab;
    ChannelSort channel_sort;
    bool browse_pending;
    bool channel_snapshot_valid; /* A completed page, including empty results. */
    char *last_next_video_id;
    char *last_heading;
} AppState;

bool app_init(AppState *app, const char *cli_config_dir, WaylandApp *wl,
              AppPlayVideoFn play_fn, void *play_ctx, const char *player_display_name);
bool app_init_ex(AppState *app, const char *cli_config_dir, const char *override_config_file,
                 WaylandApp *wl, AppPlayVideoFn play_fn, void *play_ctx,
                 const char *player_display_name);
void app_destroy(AppState *app);
int app_notify_fd(const AppState *app);
void *app_notify_handle(const AppState *app);
void app_process_async_results(AppState *app);
enum { TT_PLAYBACK_POLL_MS = 250 };
bool app_poll_playback(AppState *app);
/* The full original path is borrowed and consumed before returning. */
void app_host_file_loaded(AppState *app, long long entry, const char *original_path);
void app_host_file_invalidated(AppState *app);
void app_skip_sponsor(AppState *app);
void app_poll_downloads(AppState *app);
void app_release_hidden_resources(AppState *app);

#endif
