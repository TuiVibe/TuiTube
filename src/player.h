#ifndef TUITUBE_PLAYER_H
#define TUITUBE_PLAYER_H

#include "config.h"
#include "model.h"
#include "sponsorblock.h"

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    bool ok;
    int exit_code;
    char video_id[64];
    char title[128];
    char saved_path[PATH_MAX];
} DownloadEvent;

/* Cap on playlist entries passed to the player. Fetching an entire playlist
   (auto-generated Mixes are effectively endless) costs many serial yt-dlp
   requests, and most entries go unwatched. 100 mirrors the innertube open
   playlist cap (50) with comfortable headroom. */
#define TT_PLAYLIST_ENTRY_CAP 100
#define TT_PLAYLIST_ENTRY_CAP_STR "100"

void player_install_sigchld_handler(void);
void player_check_deps(const TuiTubeConfig *cfg, bool *out_has_player, bool *out_has_ytdlp);
char *player_resolve_ytdlp_path(const TuiTubeConfig *cfg, bool *out_needs_mpv_opt);
bool player_build_mpv_ytdl_script_opt(const TuiTubeConfig *cfg, char *out, size_t out_cap);

bool player_build_playback_url(const MediaItem *item, char *out, size_t out_cap);

bool player_reuse_token_valid(const char *token);
bool player_state_path_for(const TuiTubeConfig *cfg, char *out, size_t out_cap);
bool player_reuse_state_write_for_test(const TuiTubeConfig *cfg, const char *endpoint,
                                       const char *marker, const char *player, long long pid);
bool player_reuse_state_read_for_test(const TuiTubeConfig *cfg, char *endpoint, size_t endpoint_cap,
                                      char *marker, size_t marker_cap, char *player, size_t player_cap,
                                      long long *out_pid);
bool player_build_reuse_load_command(const MediaItem *video, const TuiTubeConfig *cfg,
                                     char *out, size_t out_cap);
bool player_build_launch_argv_for_test(const TuiTubeConfig *cfg, const MediaItem *video,
                                       const char *player, bool is_vlc, char **argv,
                                       size_t argv_cap, size_t *out_count);
bool player_reuse_try_load_for_test(const TuiTubeConfig *cfg, const MediaItem *video,
                                    const char *endpoint, const char *marker, const char *player);

bool player_map_video_format(const char *video_format, bool allow_hdr, bool all_codecs,
                             char *out, size_t out_cap);
void player_map_download_format(const char *video_format, bool allow_hdr, bool all_codecs,
                                bool ffmpeg_present, char *out, size_t out_cap);

const char *player_video_title(const MediaItem *video);
const char *player_video_title_for(const MediaItem *video, bool use_original);
bool player_build_title_args(const MediaItem *video, char **out_mpv, char **out_vlc);
bool player_build_title_args_for(const MediaItem *video, bool use_original,
                                 char **out_mpv, char **out_vlc);

#define TT_PLAYER_REPLACEMENT_LIMIT 40

typedef struct {
    char endpoint[256];
    char marker[33];
    long long child_pid;
    long long entry_id;
    bool reusable;
    int load_count;
} PlayerTarget;

typedef enum { PLAYER_MODE_PENDING, PLAYER_MODE_FALLBACK, PLAYER_MODE_QUEUE } PlayerMode;
#define TT_PLAYER_QUEUE_CAP (TT_PLAYER_REPLACEMENT_LIMIT + 1)
typedef struct {
    long long id;
    char url[256];
    char title[512];
} PlayerQueueEntry;
typedef enum { PLAYER_QUEUE_TITLE, PLAYER_QUEUE_APPEND, PLAYER_QUEUE_REMOVE,
               PLAYER_QUEUE_NEXT, PLAYER_QUEUE_INSERT } PlayerQueueAction;
typedef enum { PLAYER_LOAD_REPLACE, PLAYER_LOAD_APPEND, PLAYER_LOAD_INSERT } PlayerLoadMode;
static inline const char *player_load_flag(PlayerLoadMode mode) {
    return mode == PLAYER_LOAD_INSERT ? "insert-next" : mode == PLAYER_LOAD_APPEND ? "append" : "replace";
}
/* 0 = accepted/pending, 1 = acknowledged, -1 = rejected/unknown. A fresh
   snapshot is required after any completed operation, including failures. */
typedef struct {
    PlayerQueueAction action;
    long long current, entry;
    const MediaItem *item;
    const char *title;
    const PlayerQueueEntry *expected; /* borrowed during synchronous host insertion */
    size_t expected_count;
} PlayerQueueCommand;
bool player_queue_version_supported(const char *version);
typedef struct PlayerObserver PlayerObserver;
typedef enum {
    PLAYER_UNKNOWN, PLAYER_TRANSIENT, PLAYER_UNAVAILABLE, PLAYER_LOGIN,
    PLAYER_VERIFY, PLAYER_PRIVATE, PLAYER_EXTRACTOR, PLAYER_LIMIT
} PlayerFailure;

typedef enum {
    FEEDBACK_OFF, FEEDBACK_PENDING, FEEDBACK_ERROR, FEEDBACK_WAIT,
    FEEDBACK_REPLAY, FEEDBACK_LOADED, FEEDBACK_CANCELLED, FEEDBACK_FINAL
} PlayerPhase;

/* Owned by one AppPlayback. Both transports report events here, outside
   their disposable playback samples. */
typedef struct {
    PlayerPhase phase;
    PlayerFailure cause;
    long long entry, previous;
    uint64_t began, failed, retry_at, refresh;
    bool started, validated, spent, rejected;
    /* Borrowed from the owning AppPlayback for retained-entry transitions. */
    const long long *retained_ids;
    const size_t *retained_count;
} PlayerFeedback;

PlayerFailure player_classify(PlayerFailure prior, const char *prefix, const char *level,
                              const char *text);
const char *player_feedback_text(const PlayerFeedback *f);
void player_feedback_start(PlayerFeedback *f, long long entry, uint64_t now);
void player_feedback_end(PlayerFeedback *f, long long entry, bool error, uint64_t now);
void player_feedback_loaded(PlayerFeedback *f);
void player_feedback_cancel(PlayerFeedback *f);
void player_feedback_log(PlayerFeedback *f, const char *prefix, const char *level, const char *text);
bool player_feedback_listening(const PlayerFeedback *f);
void player_observer_feedback(PlayerObserver *obs, PlayerFeedback *feedback);
bool player_observer_show(PlayerObserver *obs, const char *text, const char *duration);
bool player_observer_replay(PlayerObserver *obs, size_t index, long long entry, const char *url);
bool player_observer_flushed(PlayerObserver *obs);
typedef struct {
    PlayerQueueEntry queue[TT_PLAYER_QUEUE_CAP];
    size_t queue_count;
    bool queue_valid, loops_off;
    bool version_known, version_supported;
    int queue_result;
    char path[256];
    char keep_open[8];
    long long entry;
    long long selected;
    bool eof;
    bool single;
    bool loaded;
    double position, duration;
    bool paused, seeking, seekable;
    bool skip_requested;
    bool sponsor_seek_succeeded;
} PlayerPlayback;

#define TT_SPONSOR_SKIP "tuitube-skip-sponsor"
typedef struct {
    const char *key, *command;
    long long priority;
    bool weak;
} PlayerBinding;

const char *player_sponsor_binding(const PlayerBinding *rows, size_t count,
                                  const char *client, const char *configured);
void player_sponsor_seek_arg(double end, char out[64]);
void player_observer_sponsor_enable(PlayerObserver *observer);
bool player_observer_sponsor_prompt(PlayerObserver *observer, const char *key);
void player_observer_sponsor_clear(PlayerObserver *observer);
void player_observer_sponsor_markers(PlayerObserver *observer, const SponsorSegments *segments,
                                     double duration);
bool player_observer_sponsor_seek(PlayerObserver *observer, double end);
uint64_t player_clock_ms(void);
PlayerObserver *player_observer_create(const PlayerTarget *target);
void player_observer_destroy(PlayerObserver *observer);
bool player_observer_queue(PlayerObserver *observer, const TuiTubeConfig *cfg,
                           const PlayerQueueCommand *command);
int player_observer_poll(PlayerObserver *observer, PlayerPlayback *playback);
bool player_observer_keep_open(PlayerObserver *observer, const char *value, bool resume);
bool player_observer_load(PlayerObserver *observer, const TuiTubeConfig *cfg,
                          const MediaItem *video);
bool player_target_count_load(PlayerTarget *target, const TuiTubeConfig *cfg);
bool player_child_running(long long child_pid);

bool player_is_vlc(const char *path);
bool player_launch_target(const TuiTubeConfig *cfg, const MediaItem *video,
                          bool separate, bool monitor, PlayerTarget *target,
                          char *err_buf, size_t err_cap);

bool player_launch(const TuiTubeConfig *cfg, const MediaItem *video,
                   char *err_buf, size_t err_cap);

bool player_download_start(const TuiTubeConfig *cfg, const MediaItem *video,
                           char *out_dir_buf, size_t out_dir_cap,
                           bool *out_ffmpeg_present,
                           char *err_buf, size_t err_cap);
bool player_is_downloading(const char *video_id);
bool player_get_download_progress(const char *video_id, double *out_progress);
size_t player_get_active_download_summary(double *out_progress, char *out_title, size_t title_cap);
bool player_poll_download_progress(void);
bool player_poll_download_event(DownloadEvent *out_ev);
bool player_parse_ytdlp_progress_line(const char *line, double *out_progress);
bool player_utf8_valid(const char *s);

bool player_copy_wl_copy(const char *text);

#endif
