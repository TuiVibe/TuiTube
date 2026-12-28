#include "player.h"
#include "diagnostics.h"
#include "util.h"

#include <yyjson.h>
#include <glib.h>
#include <math.h>

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#endif

#define MAX_ACTIVE_DOWNLOADS 8
#define TT_REUSE_TOKEN_LEN 32
#define TT_REUSE_IPC_TIMEOUT_MS 250
#define TT_REUSE_IPC_MAX_LINE 65536
#define TT_REUSE_STATE_VERSION 1
#define TT_REUSE_MAX_LOADS TT_PLAYER_REPLACEMENT_LIMIT

typedef struct {
    char endpoint[256];
    char marker[TT_REUSE_TOKEN_LEN + 1];
    char player[PATH_MAX];
    long long pid;
    int load_count;
} PlayerReuseState;

typedef struct {
#ifdef _WIN32
    int active;
    int done;
    HANDLE proc_handle;
    HANDLE out_read;
    DWORD exit_code;
#else
    volatile sig_atomic_t active;
    volatile sig_atomic_t done;
    volatile sig_atomic_t pid;
    volatile sig_atomic_t exit_status;
    int out_fd;
#endif
    char video_id[64];
    char title[128];
    char dir[PATH_MAX];
    char file_path[PATH_MAX];
    double progress;
    char line_buf[1024];
    size_t line_len;
} DownloadSlot;

static DownloadSlot g_dl_slots[MAX_ACTIVE_DOWNLOADS];

/* One-time sentinel initialization. The slots live in .bss (zero file cost),
   so out_fd/progress sentinels are installed lazily on first use rather than
   by static initializers, which would force the whole array into .data. */
static void player_dl_slots_init_once(void) {
    static bool initialized = false;
    if (initialized) return;
    initialized = true;
    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
#ifndef _WIN32
        g_dl_slots[i].out_fd = -1;
#endif
        g_dl_slots[i].progress = -1.0;
    }
}

#ifndef _WIN32
static void sigchld_handler(int sig) {
    (void)sig;
    int saved_errno = errno;
    if (!tt_child_reap_begin()) { errno = saved_errno; return; }
    int status = 0;
    pid_t pid;
    for (;;) {
        pid = waitpid(-1, &status, WNOHANG);
        if (pid < 0 && errno == EINTR) continue;
        if (pid <= 0) break;
        for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
            if (g_dl_slots[i].active == 1 && g_dl_slots[i].done == 0 &&
                g_dl_slots[i].pid == (sig_atomic_t)pid) {
                g_dl_slots[i].exit_status = (sig_atomic_t)status;
                g_dl_slots[i].done = 1;
                break;
            }
        }
    }
    tt_child_reap_end();
    errno = saved_errno;
}
#endif

void player_install_sigchld_handler(void) {
#ifndef _WIN32
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    sigaction(SIGCHLD, &sa, NULL);
#endif
}

bool player_map_video_format(const char *video_format, bool allow_hdr, bool all_codecs,
                             char *out, size_t out_cap) {
    if (!out || out_cap == 0) return false;
    const char *fmt = (video_format && video_format[0]) ? video_format : "1080p60";

    if (strchr(fmt, '[') || strchr(fmt, '/')) {
        snprintf(out, out_cap, "%s", fmt);
        return true;
    }

    char *end = NULL;
    long h = strtol(fmt, &end, 10);
    if (end == fmt || h <= 0 || h > 8640) {
        h = 1080;
        end = "";
    }

    int fps = 30;
    const char *p = end;
    if (*p == 'p' || *p == 'P') p++;
    if (strncmp(p, "60", 2) == 0) {
        fps = 60;
        p += 2;
    } else if (strncmp(p, "_60", 3) == 0) {
        fps = 60;
        p += 3;
    }

    const char *codec = NULL;
    if (tt_strcasestr(p, "av1") != NULL) {
        codec = "av01";
    } else if (tt_strcasestr(p, "vp9") != NULL) {
        codec = "vp9";
    } else if (tt_strcasecmp(p, "_avc") == 0) {
        codec = "avc1";
    }

    const char *hdr_flt = allow_hdr ? "" : "[dynamic_range!=HDR]";
    if (all_codecs || !codec) {
        snprintf(out, out_cap,
                 "bestvideo[height<=%ld][fps<=%d]%s+bestaudio/best[height<=%ld]/best",
                 h, fps, hdr_flt, h);
    } else {
        snprintf(out, out_cap,
                 "bestvideo[height<=%ld][fps<=%d]%s[vcodec^=%s]+bestaudio/"
                 "bestvideo[height<=%ld][fps<=%d]%s+bestaudio/"
                 "best[height<=%ld]/best",
                 h, fps, hdr_flt, codec,
                 h, fps, hdr_flt,
                 h);
    }
    return true;
}

bool player_is_vlc(const char *player_path) {
    if (!player_path) return false;
    const char *slash = strrchr(player_path, '/');
    const char *bslash = strrchr(player_path, '\\');
    const char *sep = slash;
    if (bslash && (!sep || bslash > sep)) sep = bslash;
    const char *base = sep ? sep + 1 : player_path;
    return tt_strcasecmp(base, "vlc") == 0 || tt_strcasecmp(base, "vlc.exe") == 0;
}

static bool reuse_hex_char(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

bool player_reuse_token_valid(const char *token) {
    if (!token) return false;
    for (size_t i = 0; i < TT_REUSE_TOKEN_LEN; i++) {
        if (!reuse_hex_char(token[i])) return false;
    }
    return token[TT_REUSE_TOKEN_LEN] == '\0';
}

static bool reuse_endpoint_valid(const char *endpoint) {
    if (!endpoint) return false;
#ifdef _WIN32
    const char *prefix = "\\\\.\\pipe\\tuitube-";
#else
    const char *prefix = "@tuitube-";
#endif
    size_t plen = strlen(prefix);
    return strncmp(endpoint, prefix, plen) == 0 &&
           player_reuse_token_valid(endpoint + plen);
}

static bool reuse_random_token(char out[TT_REUSE_TOKEN_LEN + 1]) {
    if (!out) return false;
    uint8_t bytes[TT_REUSE_TOKEN_LEN / 2];
#ifdef _WIN32
    GUID guid;
    if (FAILED(CoCreateGuid(&guid))) return false;
    for (size_t i = 0; i < sizeof(bytes); i++) {
        bytes[i] = ((const uint8_t *)&guid)[i % sizeof(guid)];
    }
#else
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    size_t off = 0;
    while (off < sizeof(bytes)) {
        ssize_t n = read(fd, bytes + off, sizeof(bytes) - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return false;
        }
        if (n == 0) {
            close(fd);
            return false;
        }
        off += (size_t)n;
    }
    close(fd);
#endif
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof(bytes); i++) {
        out[i * 2] = hex[bytes[i] >> 4];
        out[i * 2 + 1] = hex[bytes[i] & 0x0f];
    }
    out[TT_REUSE_TOKEN_LEN] = '\0';
    return true;
}

static bool reuse_state_path(const TuiTubeConfig *cfg, char *out, size_t out_cap, bool legacy) {
    if (!cfg || !out || out_cap == 0) return false;
    out[0] = '\0';
    if (!cfg->cache_dir[0]) return false;
#ifdef _WIN32
    /* The Windows installer preserves the thumbs subtree across app swaps. */
    (void)legacy;
#else
    size_t len = strlen(cfg->cache_dir);
    while (len && (cfg->cache_dir[len - 1] == '/' || cfg->cache_dir[len - 1] == '\\')) len--;
    const size_t leaf_len = sizeof("thumbs") - 1;
    if (!legacy && len > leaf_len) {
        size_t parent_len = len - leaf_len;
        char separator = cfg->cache_dir[parent_len - 1];
        if ((separator == '/' || separator == '\\') &&
            memcmp(cfg->cache_dir + parent_len, "thumbs", leaf_len) == 0) {
            int written = snprintf(out, out_cap, "%.*splayer-state.json", (int)parent_len, cfg->cache_dir);
            if (written >= 0 && (size_t)written < out_cap) return true;
            out[0] = '\0';
            return false;
        }
    }
#endif
    char *path = tt_path_join(cfg->cache_dir, "player-state.json");
    if (!path) return false;
    bool fits = strlen(path) < out_cap;
    if (fits) memcpy(out, path, strlen(path) + 1);
    free(path);
    return fits;
}

bool player_state_path_for(const TuiTubeConfig *cfg, char *out, size_t out_cap) {
    return reuse_state_path(cfg, out, out_cap, false);
}

static void reuse_state_remove_file(const char *path) {
#ifdef _WIN32
    wchar_t *wide = tt_utf8_to_wide(path);
    if (wide) {
        DeleteFileW(wide);
        free(wide);
    }
#else
    unlink(path);
#endif
}

static void reuse_state_remove_legacy(const TuiTubeConfig *cfg, const char *current) {
    char legacy[PATH_MAX];
    if (reuse_state_path(cfg, legacy, sizeof(legacy), true) && strcmp(current, legacy) != 0)
        reuse_state_remove_file(legacy);
}

static void reuse_state_clear(PlayerReuseState *st) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
}

static bool reuse_state_valid(const PlayerReuseState *st) {
    if (!st) return false;
    if (!player_reuse_token_valid(st->marker)) return false;
    if (!reuse_endpoint_valid(st->endpoint) || !st->player[0]) return false;
    if (st->pid < 0) return false;
    return true;
}

static bool reuse_state_load(const TuiTubeConfig *cfg, PlayerReuseState *out) {
    if (!out) return false;
    reuse_state_clear(out);
    char path[PATH_MAX];
    if (!player_state_path_for(cfg, path, sizeof(path))) return false;
    size_t len = 0;
    char *raw = tt_read_file(path, &len);
#ifndef _WIN32
    if (!raw && !tt_file_exists(path) && reuse_state_path(cfg, path, sizeof(path), true))
        raw = tt_read_file(path, &len);
#endif
    if (!raw) return false;
    yyjson_doc *doc = yyjson_read(raw, len, 0);
    free(raw);
    if (!doc) return false;
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *ver = yyjson_obj_get(root, "version");
    yyjson_val *endpoint = yyjson_obj_get(root, "endpoint");
    yyjson_val *marker = yyjson_obj_get(root, "marker");
    yyjson_val *player = yyjson_obj_get(root, "player");
    yyjson_val *pid = yyjson_obj_get(root, "pid");
    bool ok = yyjson_is_obj(root) &&
              yyjson_is_int(ver) && yyjson_get_sint(ver) == TT_REUSE_STATE_VERSION &&
              yyjson_is_str(endpoint) && yyjson_is_str(marker) &&
              yyjson_is_str(player) && yyjson_is_int(pid);
    if (ok) {
        const char *e = yyjson_get_str(endpoint);
        const char *m = yyjson_get_str(marker);
        const char *p = yyjson_get_str(player);
        long long process_id = (long long)yyjson_get_sint(pid);
        size_t elen = strlen(e), mlen = strlen(m), plen = strlen(p);
        ok = elen > 0 && elen < sizeof(out->endpoint) &&
             mlen == TT_REUSE_TOKEN_LEN && plen > 0 && plen < sizeof(out->player) &&
             process_id >= 0;
        if (ok) {
            snprintf(out->endpoint, sizeof(out->endpoint), "%s", e);
            snprintf(out->marker, sizeof(out->marker), "%s", m);
            snprintf(out->player, sizeof(out->player), "%s", p);
            out->pid = process_id;
            ok = reuse_state_valid(out);
            yyjson_val *loads = yyjson_obj_get(root, "load_count");
            out->load_count = yyjson_is_int(loads) ? (int)yyjson_get_sint(loads) : 0;
            if (out->load_count < 0) out->load_count = 0;
        }
    }
    yyjson_doc_free(doc);
    if (!ok) reuse_state_clear(out);
    return ok;
}

static bool reuse_state_save(const TuiTubeConfig *cfg, const PlayerReuseState *st) {
    if (!cfg || !reuse_state_valid(st)) return false;
    char path[PATH_MAX];
    if (!player_state_path_for(cfg, path, sizeof(path))) return false;
    tt_mkdir_p(cfg->cache_dir, 0700);
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return false;
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    bool ok = root &&
              yyjson_mut_obj_add_int(doc, root, "version", TT_REUSE_STATE_VERSION) &&
              yyjson_mut_obj_add_str(doc, root, "endpoint", st->endpoint) &&
              yyjson_mut_obj_add_str(doc, root, "marker", st->marker) &&
              yyjson_mut_obj_add_str(doc, root, "player", st->player) &&
              yyjson_mut_obj_add_int(doc, root, "pid", st->pid) &&
              yyjson_mut_obj_add_int(doc, root, "load_count", st->load_count);
    size_t len = 0;
    char *json = ok ? yyjson_mut_write(doc, 0, &len) : NULL;
    yyjson_mut_doc_free(doc);
    if (!json) return false;
    ok = tt_write_file_atomic(path, json, len);
    free(json);
#ifndef _WIN32
    if (ok) chmod(path, 0600);
#endif
    if (ok) reuse_state_remove_legacy(cfg, path);
    return ok;
}

static void reuse_state_remove(const TuiTubeConfig *cfg) {
    char path[PATH_MAX];
    if (!player_state_path_for(cfg, path, sizeof(path))) return;
    reuse_state_remove_file(path);
    reuse_state_remove_legacy(cfg, path);
}

bool player_reuse_state_write_for_test(const TuiTubeConfig *cfg, const char *endpoint,
                                       const char *marker, const char *player, long long pid) {
    PlayerReuseState st;
    reuse_state_clear(&st);
    if (!endpoint || !marker || !player) return false;
    snprintf(st.endpoint, sizeof(st.endpoint), "%s", endpoint);
    snprintf(st.marker, sizeof(st.marker), "%s", marker);
    snprintf(st.player, sizeof(st.player), "%s", player);
    st.pid = pid;
    return reuse_state_save(cfg, &st);
}

bool player_reuse_state_read_for_test(const TuiTubeConfig *cfg, char *endpoint, size_t endpoint_cap,
                                      char *marker, size_t marker_cap, char *player, size_t player_cap,
                                      long long *out_pid) {
    PlayerReuseState st;
    if (!reuse_state_load(cfg, &st)) return false;
    if (endpoint && endpoint_cap) snprintf(endpoint, endpoint_cap, "%s", st.endpoint);
    if (marker && marker_cap) snprintf(marker, marker_cap, "%s", st.marker);
    if (player && player_cap) snprintf(player, player_cap, "%s", st.player);
    if (out_pid) *out_pid = st.pid;
    return true;
}

static bool build_ipc_load_command(const MediaItem *video, const TuiTubeConfig *cfg,
                                   int request_id, char *out, size_t out_cap) {
    if (out && out_cap > 0) out[0] = '\0';
    if (!video || !video->id[0] || !cfg || !out || out_cap == 0) return false;

    const char *title = player_video_title_for(video, cfg->original_titles);
    if (!title || !title[0]) title = video->id;
    char ytdl_fmt[512];
    player_map_video_format(cfg->video_format, cfg->allow_hdr, cfg->all_codecs,
                            ytdl_fmt, sizeof(ytdl_fmt));
    char ytdl_script_opt[PATH_MAX + 64];
    bool has_script_opt = player_build_mpv_ytdl_script_opt(cfg, ytdl_script_opt,
                                                          sizeof(ytdl_script_opt));

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return false;
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_val *cmd = yyjson_mut_arr(doc);
    yyjson_mut_val *opts = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    if (!root || !cmd || !opts) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    char url[128];
    bool ok = player_build_playback_url(video, url, sizeof(url)) &&
              yyjson_mut_arr_add_str(doc, cmd, "loadfile") &&
              yyjson_mut_arr_add_strcpy(doc, cmd, url) &&
              yyjson_mut_arr_add_str(doc, cmd, "replace") &&
              yyjson_mut_arr_add_int(doc, cmd, -1);
    if (ok) {
        yyjson_mut_arr_append(cmd, opts);
        ok = yyjson_mut_obj_add_str(doc, opts, "force-media-title", title) &&
             yyjson_mut_obj_add_str(doc, opts, "ytdl-format", ytdl_fmt);
    }
    if (ok && cfg->sub_language && cfg->sub_language[0]) {
        ok = yyjson_mut_obj_add_str(doc, opts, "slang", cfg->sub_language);
    }
    if (ok && has_script_opt) {
        ok = yyjson_mut_obj_add_str(doc, opts, "script-opts-append", ytdl_script_opt);
    }
    if (ok && video->kind == ITEM_PLAYLIST) {
        ok = yyjson_mut_obj_add_str(doc, opts, "ytdl-raw-options-append", "yes-playlist=");
        /* mpv honors duplicate keys in the loadfile node-map (verified: the
           key/value arrays are positional); two entries append as two raw
           options. A comma-merged single value does NOT work — mpv passes
           the whole string as the first option's value. */
        if (ok) {
            ok = yyjson_mut_obj_add_str(doc, opts, "ytdl-raw-options-append",
                                        "playlist-end=" TT_PLAYLIST_ENTRY_CAP_STR);
        }
    }
    if (!ok) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    if (!yyjson_mut_obj_add_val(doc, root, "command", cmd)) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    if (!yyjson_mut_obj_add_int(doc, root, "request_id", request_id)) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    size_t len = 0;
    char *json = yyjson_mut_write(doc, YYJSON_WRITE_NOFLAG, &len);
    yyjson_mut_doc_free(doc);
    if (!json) return false;
    if (len == 0 || len >= out_cap || strchr(json, '\n') || strchr(json, '\r')) {
        free(json);
        return false;
    }
    memcpy(out, json, len + 1);
    free(json);
    return true;
}

bool player_build_reuse_load_command(const MediaItem *video, const TuiTubeConfig *cfg,
                                     char *out, size_t out_cap) {
    return build_ipc_load_command(video, cfg, 4, out, out_cap);
}

bool player_build_launch_argv_for_test(const TuiTubeConfig *cfg, const MediaItem *video,
                                       const char *player, bool is_vlc, char **argv,
                                       size_t argv_cap, size_t *out_count) {
    if (out_count) *out_count = 0;
    if (!cfg || !video || !player || !argv || argv_cap == 0) return false;
    char url[128];
    if (!player_build_playback_url(video, url, sizeof(url))) return false;
    char ytdl_fmt[512];
    player_map_video_format(cfg->video_format, cfg->allow_hdr, cfg->all_codecs,
                            ytdl_fmt, sizeof(ytdl_fmt));
    char *arg_fmt = tt_asprintf("--ytdl-format=%s", ytdl_fmt);
    char *arg_title_mpv = NULL;
    char *arg_title_vlc = NULL;
    if (!arg_fmt || !player_build_title_args_for(video, cfg->original_titles,
                                                 &arg_title_mpv, &arg_title_vlc)) {
        free(arg_fmt);
        free(arg_title_mpv);
        free(arg_title_vlc);
        return false;
    }
    char *arg_slang = (cfg->sub_language && cfg->sub_language[0])
                          ? tt_asprintf("--slang=%s", cfg->sub_language) : NULL;
    char ytdl_script_opt[PATH_MAX + 64];
    char *arg_ytdl_path = player_build_mpv_ytdl_script_opt(cfg, ytdl_script_opt, sizeof(ytdl_script_opt))
                              ? tt_asprintf("--script-opts-append=%s", ytdl_script_opt) : NULL;
    size_t idx = 0;
    bool ok = true;
    if (is_vlc) {
        if (idx + 4 > argv_cap) ok = false;
        if (ok) argv[idx++] = tt_strdup(player);
        if (ok) argv[idx++] = tt_strdup(arg_title_vlc);
        if (ok) argv[idx++] = tt_strdup(url);
        if (ok) argv[idx] = NULL;
    } else {
        if (idx + 11 > argv_cap) ok = false;
        if (ok) argv[idx++] = tt_strdup(player);
        if (ok) argv[idx++] = tt_strdup("--ytdl=yes");
        if (ok) argv[idx++] = tt_strdup("--force-window=immediate");
        if (ok) argv[idx++] = tt_strdup(arg_fmt);
        if (ok) argv[idx++] = tt_strdup(arg_title_mpv);
        if (ok && arg_slang) argv[idx++] = tt_strdup(arg_slang);
        if (ok && arg_ytdl_path) argv[idx++] = tt_strdup(arg_ytdl_path);
        if (ok && video->kind == ITEM_PLAYLIST) {
            argv[idx++] = tt_strdup("--ytdl-raw-options-append=yes-playlist=");
            argv[idx++] = tt_strdup("--ytdl-raw-options-append=playlist-end=" TT_PLAYLIST_ENTRY_CAP_STR);
        }
        if (ok) argv[idx++] = tt_strdup(url);
        if (ok) argv[idx] = NULL;
    }
    free(arg_fmt);
    free(arg_title_mpv);
    free(arg_title_vlc);
    free(arg_slang);
    free(arg_ytdl_path);
    if (!ok) {
        for (size_t i = 0; i < idx; i++) free(argv[i]);
        return false;
    }
    if (out_count) *out_count = idx;
    return true;
}

static bool reuse_reply_matches(const char *line, long long expected_id, bool tolerate_unavailable,
                                bool *out_ok) {
    if (out_ok) *out_ok = false;
    if (!line || !line[0]) return false;
    yyjson_doc *doc = yyjson_read(line, strlen(line), 0);
    if (!doc) return false;
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *rid = yyjson_obj_get(root, "request_id");
    yyjson_val *err = yyjson_obj_get(root, "error");
    bool matched = yyjson_is_obj(root) && yyjson_is_int(rid) &&
                   yyjson_get_sint(rid) == expected_id && yyjson_is_str(err);
    if (matched && out_ok) {
        *out_ok = strcmp(yyjson_get_str(err), "success") == 0 ||
                  (tolerate_unavailable && strcmp(yyjson_get_str(err), "property unavailable") == 0);
    }
    yyjson_doc_free(doc);
    return matched;
}

static bool reuse_reply_data_string(const char *line, char *out, size_t out_cap) {
    if (!line || !out || out_cap == 0) return false;
    out[0] = '\0';
    yyjson_doc *doc = yyjson_read(line, strlen(line), 0);
    if (!doc) return false;
    yyjson_val *data = yyjson_obj_get(yyjson_doc_get_root(doc), "data");
    bool ok = yyjson_is_str(data) && strlen(yyjson_get_str(data)) < out_cap;
    if (ok) snprintf(out, out_cap, "%s", yyjson_get_str(data));
    yyjson_doc_free(doc);
    return ok;
}

static bool reuse_reply_script_opt_matches(const char *line, const char *marker) {
    if (!line || !marker) return false;
    yyjson_doc *doc = yyjson_read(line, strlen(line), 0);
    if (!doc) return false;
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *data = yyjson_obj_get(root, "data");
    yyjson_val *owned = yyjson_is_obj(data) ? yyjson_obj_get(data, "tuitube_owned") : NULL;
    bool ok = yyjson_is_str(owned) && strcmp(yyjson_get_str(owned), marker) == 0;
    yyjson_doc_free(doc);
    return ok;
}

#ifdef _WIN32
typedef struct {
    HANDLE pipe;
    char buf[TT_REUSE_IPC_MAX_LINE];
    size_t len;
} ReuseIpc;

static void reuse_ipc_close(ReuseIpc *ipc) {
    if (!ipc) return;
    if (ipc->pipe && ipc->pipe != INVALID_HANDLE_VALUE) CloseHandle(ipc->pipe);
    ipc->pipe = INVALID_HANDLE_VALUE;
    ipc->len = 0;
}

static bool reuse_ipc_connect(ReuseIpc *ipc, const char *endpoint, bool wait) {
    if (!ipc || !endpoint || !endpoint[0]) return false;
    memset(ipc, 0, sizeof(*ipc));
    ipc->pipe = INVALID_HANDLE_VALUE;
    wchar_t *wpath = tt_utf8_to_wide(endpoint);
    if (!wpath) return false;
    if (wait && !WaitNamedPipeW(wpath, TT_REUSE_IPC_TIMEOUT_MS)) {
        free(wpath);
        return false;
    }
    ipc->pipe = CreateFileW(wpath, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                            OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    free(wpath);
    if (ipc->pipe == INVALID_HANDLE_VALUE) return false;
    return true;
}

static bool reuse_ipc_send(ReuseIpc *ipc, const char *line) {
    if (!ipc || ipc->pipe == INVALID_HANDLE_VALUE || !line) return false;
    size_t len = strlen(line);
    if (len == 0 || len > TT_REUSE_IPC_MAX_LINE - 2) return false;
    char *msg = tt_asprintf("%s\n", line);
    if (!msg) return false;
    size_t total = len + 1;
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent) {
        free(msg);
        return false;
    }
    DWORD written = 0;
    bool ok = WriteFile(ipc->pipe, msg, (DWORD)total, &written, &ov) != 0;
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        ok = WaitForSingleObject(ov.hEvent, TT_REUSE_IPC_TIMEOUT_MS) == WAIT_OBJECT_0 &&
             GetOverlappedResult(ipc->pipe, &ov, &written, FALSE) != 0;
    }
    ok = ok && written == total;
    CloseHandle(ov.hEvent);
    free(msg);
    return ok;
}

static bool reuse_ipc_read_line(ReuseIpc *ipc, char *out, size_t out_cap) {
    if (!ipc || ipc->pipe == INVALID_HANDLE_VALUE || !out || out_cap == 0) return false;
    out[0] = '\0';
    ULONGLONG deadline = GetTickCount64() + TT_REUSE_IPC_TIMEOUT_MS;
    while (1) {
        char *nl = memchr(ipc->buf, '\n', ipc->len);
        if (nl) {
            size_t n = (size_t)(nl - ipc->buf);
            if (n >= out_cap) return false;
            memcpy(out, ipc->buf, n);
            out[n] = '\0';
            if (n > 0 && out[n - 1] == '\r') out[n - 1] = '\0';
            size_t rest = ipc->len - n - 1;
            memmove(ipc->buf, nl + 1, rest);
            ipc->len = rest;
            return true;
        }
        if (ipc->len >= sizeof(ipc->buf)) return false;
        DWORD avail = 0;
        if (!PeekNamedPipe(ipc->pipe, NULL, 0, NULL, &avail, NULL)) return false;
        if (avail == 0) {
            ULONGLONG now = GetTickCount64();
            if (now >= deadline) return false;
            Sleep((DWORD)(deadline - now > 10 ? 10 : deadline - now));
            continue;
        }
        OVERLAPPED ov;
        memset(&ov, 0, sizeof(ov));
        ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!ov.hEvent) return false;
        DWORD got = 0;
        bool ok = ReadFile(ipc->pipe, ipc->buf + ipc->len,
                           (DWORD)(sizeof(ipc->buf) - ipc->len), &got, &ov) != 0;
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            ok = WaitForSingleObject(ov.hEvent, TT_REUSE_IPC_TIMEOUT_MS) == WAIT_OBJECT_0 &&
                 GetOverlappedResult(ipc->pipe, &ov, &got, FALSE) != 0;
        }
        CloseHandle(ov.hEvent);
        if (!ok || got == 0) return false;
        ipc->len += got;
    }
}
#else
typedef struct {
    int fd;
    char buf[TT_REUSE_IPC_MAX_LINE];
    size_t len;
} ReuseIpc;

static void reuse_ipc_close(ReuseIpc *ipc) {
    if (!ipc) return;
    if (ipc->fd >= 0) close(ipc->fd);
    ipc->fd = -1;
    ipc->len = 0;
}

static bool reuse_ipc_connect(ReuseIpc *ipc, const char *endpoint, bool wait) {
    if (!ipc || !endpoint || !endpoint[0]) return false;
    memset(ipc, 0, sizeof(*ipc));
    ipc->fd = -1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    const char *path = endpoint;
    size_t plen = strlen(path);
    socklen_t addr_len = 0;
    if (path[0] == '@') {
        if (plen >= sizeof(addr.sun_path)) return false;
        addr.sun_path[0] = '\0';
        memcpy(addr.sun_path + 1, path + 1, plen - 1);
        addr_len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + plen);
    } else {
        if (plen >= sizeof(addr.sun_path)) return false;
        memcpy(addr.sun_path, path, plen);
        addr_len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + plen + 1);
    }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int rc = connect(fd, (struct sockaddr *)&addr, addr_len);
    if (wait && rc != 0 && errno == EINPROGRESS) {
        struct pollfd pfd = {.fd = fd, .events = POLLOUT};
        rc = poll(&pfd, 1, TT_REUSE_IPC_TIMEOUT_MS);
        if (rc > 0) {
            int err = 0;
            socklen_t elen = sizeof(err);
            rc = getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &elen) == 0 && err == 0 ? 0 : -1;
        } else {
            rc = -1;
        }
    }
    if (rc != 0) {
        close(fd);
        return false;
    }
    ipc->fd = fd;
    return true;
}

static bool reuse_ipc_send(ReuseIpc *ipc, const char *line) {
    if (!ipc || ipc->fd < 0 || !line) return false;
    size_t len = strlen(line);
    if (len == 0 || len > TT_REUSE_IPC_MAX_LINE - 2) return false;
    char *msg = tt_asprintf("%s\n", line);
    if (!msg) return false;
    size_t total = len + 1, off = 0;
    bool ok = true;
    while (off < total) {
        ssize_t n = write(ipc->fd, msg + off, total - off);
        if (n > 0) {
            off += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd pfd = {.fd = ipc->fd, .events = POLLOUT};
            if (poll(&pfd, 1, TT_REUSE_IPC_TIMEOUT_MS) <= 0) {
                ok = false;
                break;
            }
        } else {
            ok = false;
            break;
        }
    }
    free(msg);
    return ok;
}

static bool reuse_ipc_read_line(ReuseIpc *ipc, char *out, size_t out_cap) {
    if (!ipc || ipc->fd < 0 || !out || out_cap == 0) return false;
    out[0] = '\0';
    while (1) {
        char *nl = memchr(ipc->buf, '\n', ipc->len);
        if (nl) {
            size_t n = (size_t)(nl - ipc->buf);
            if (n >= out_cap) return false;
            memcpy(out, ipc->buf, n);
            out[n] = '\0';
            if (n > 0 && out[n - 1] == '\r') out[n - 1] = '\0';
            size_t rest = ipc->len - n - 1;
            memmove(ipc->buf, nl + 1, rest);
            ipc->len = rest;
            return true;
        }
        if (ipc->len >= sizeof(ipc->buf)) return false;
        struct pollfd pfd = {.fd = ipc->fd, .events = POLLIN};
        int pr = poll(&pfd, 1, TT_REUSE_IPC_TIMEOUT_MS);
        if (pr <= 0) return false;
        ssize_t n = read(ipc->fd, ipc->buf + ipc->len, sizeof(ipc->buf) - ipc->len);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        ipc->len += (size_t)n;
    }
}
#endif

static bool reuse_wait_reply(ReuseIpc *ipc, long long expected_id, bool tolerate_unavailable,
                             char *out, size_t out_cap) {
#ifdef _WIN32
    ULONGLONG deadline = GetTickCount64() + TT_REUSE_IPC_TIMEOUT_MS;
#else
    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);
#endif
    for (;;) {
#ifdef _WIN32
        if (GetTickCount64() >= deadline) return false;
#else
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        long elapsed_ms = (now.tv_sec - start.tv_sec) * 1000L +
                          (now.tv_nsec - start.tv_nsec) / 1000000L;
        if (elapsed_ms >= TT_REUSE_IPC_TIMEOUT_MS) return false;
#endif
        if (!reuse_ipc_read_line(ipc, out, out_cap)) return false;
        bool ok = false;
        if (!reuse_reply_matches(out, expected_id, tolerate_unavailable, &ok)) continue;
        return ok;
    }
}

static bool reuse_probe_owned(ReuseIpc *ipc, const PlayerReuseState *st) {
    char line[TT_REUSE_IPC_MAX_LINE];
    char value[512];
    if (!reuse_ipc_send(ipc, "{\"command\":[\"get_property_string\",\"mpv-version\"],\"request_id\":1}") ||
        !reuse_wait_reply(ipc, 1, false, line, sizeof(line))) {
        return false;
    }
    if (!reuse_ipc_send(ipc, "{\"command\":[\"get_property_string\",\"options/input-ipc-server\"],\"request_id\":2}") ||
        !reuse_wait_reply(ipc, 2, false, line, sizeof(line))) {
        return false;
    }
    if (!reuse_reply_data_string(line, value, sizeof(value))) return false;
#ifdef _WIN32
    const char *a = value, *b = st->endpoint;
    if (tt_strncasecmp(a, "\\\\.\\pipe\\", 9) == 0) a += 9;
    if (tt_strncasecmp(b, "\\\\.\\pipe\\", 9) == 0) b += 9;
    if (tt_strcasecmp(a, b) != 0) return false;
#else
    if (strcmp(value, st->endpoint) != 0) return false;
#endif
    if (!reuse_ipc_send(ipc, "{\"command\":[\"get_property\",\"options/script-opts\"],\"request_id\":3}") ||
        !reuse_wait_reply(ipc, 3, false, line, sizeof(line))) {
        return false;
    }
    return reuse_reply_script_opt_matches(line, st->marker);
}

static bool reuse_try_load(const TuiTubeConfig *cfg, const MediaItem *video,
                           const PlayerReuseState *st, long long *entry_id) {
    ReuseIpc ipc;
    memset(&ipc, 0, sizeof(ipc));
#ifdef _WIN32
    ipc.pipe = INVALID_HANDLE_VALUE;
#else
    ipc.fd = -1;
#endif
    bool ok = false;
    char command[TT_REUSE_IPC_MAX_LINE];
    char line[TT_REUSE_IPC_MAX_LINE];
    if (!reuse_ipc_connect(&ipc, st->endpoint, true)) goto done;
    if (!reuse_probe_owned(&ipc, st)) goto done;
    if (!player_build_reuse_load_command(video, cfg, command, sizeof(command))) goto done;
    if (!reuse_ipc_send(&ipc, command)) goto done;
    if (!reuse_wait_reply(&ipc, 4, false, line, sizeof(line))) goto done;
    if (entry_id) {
        yyjson_doc *doc = yyjson_read(line, strlen(line), 0);
        if (doc) {
            yyjson_val *result = yyjson_obj_get(yyjson_doc_get_root(doc), "data");
            *entry_id = yyjson_get_sint(yyjson_obj_get(result, "playlist_entry_id"));
            yyjson_doc_free(doc);
        }
    }
    ok = true;
    if (reuse_ipc_send(&ipc, "{\"command\":[\"set_property\",\"pause\",false],\"request_id\":5}")) {
        (void)reuse_wait_reply(&ipc, 5, true, line, sizeof(line));
    }
done:
    reuse_ipc_close(&ipc);
    return ok;
}

bool player_reuse_try_load_for_test(const TuiTubeConfig *cfg, const MediaItem *video,
                                    const char *endpoint, const char *marker, const char *player) {
    PlayerReuseState st;
    reuse_state_clear(&st);
    if (!endpoint || !marker || !player) return false;
    snprintf(st.endpoint, sizeof(st.endpoint), "%s", endpoint);
    snprintf(st.marker, sizeof(st.marker), "%s", marker);
    snprintf(st.player, sizeof(st.player), "%s", player);
    return reuse_try_load(cfg, video, &st, NULL);
}



#ifdef _WIN32
static bool win32_file_is_gui_exe(const wchar_t *wpath) {
    if (!wpath || !wpath[0]) return false;
    FILE *f = _wfopen(wpath, L"rb");
    if (!f) return false;
    uint8_t buf[1024];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    return tt_pe_is_gui_subsystem(buf, n);
}

static bool win32_has_path_sep_char(const char *s) {
    if (!s) return false;
    for (const char *p = s; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':') return true;
    }
    return false;
}

static bool win32_is_in_process_path_env(const char *exe_name) {
    DWORD need = GetEnvironmentVariableW(L"PATH", NULL, 0);
    if (need == 0) return false;
    wchar_t *env_path = malloc(((size_t)need + 1u) * sizeof(wchar_t));
    if (!env_path) return false;
    DWORD got = GetEnvironmentVariableW(L"PATH", env_path, need + 1u);
    if (got == 0 || got > need) {
        free(env_path);
        return false;
    }
    env_path[got] = L'\0';
    if (!env_path[0]) {
        free(env_path);
        return false;
    }

    const char *name = (exe_name && exe_name[0]) ? exe_name : "yt-dlp";
    wchar_t *wname = tt_utf8_to_wide(name);
    if (!wname) {
        free(env_path);
        return false;
    }

    static const wchar_t *const exts[] = {L".exe", L".com"};
    bool found = false;
    for (size_t i = 0; i < 2 && !found; i++) {
        DWORD sz = SearchPathW(env_path, wname, exts[i], 0, NULL, NULL);
        if (sz == 0) continue;
        wchar_t *buf = malloc(((size_t)sz + 1u) * sizeof(wchar_t));
        if (!buf) continue;
        DWORD r = SearchPathW(env_path, wname, exts[i], sz + 1u, buf, NULL);
        if (r > 0 && r <= sz) {
            DWORD attr = GetFileAttributesW(buf);
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                found = true;
            }
        }
        free(buf);
    }

    free(wname);
    free(env_path);
    return found;
}
#else
static char *posix_resolve_exe(const char *name) {
    if (!name || !name[0]) return NULL;
    if (strchr(name, '/') != NULL) {
        if (tt_dir_exists(name)) {
            char *cand = tt_path_join(name, "yt-dlp");
            if (cand && tt_file_exists(cand) && access(cand, X_OK) == 0) {
                return cand;
            }
            free(cand);
            return NULL;
        }
        if (tt_file_exists(name) && access(name, X_OK) == 0) {
            return tt_strdup(name);
        }
        return NULL;
    }
    const char *path_env = getenv("PATH");
    if (!path_env || !path_env[0]) {
        path_env = "/usr/local/bin:/usr/bin:/bin";
    }
    const char *p = path_env;
    while (*p) {
        const char *colon = strchr(p, ':');
        size_t slen = colon ? (size_t)(colon - p) : strlen(p);
        char *seg = (slen > 0) ? tt_strndup(p, slen) : tt_strdup(".");
        if (seg) {
            char *cand = tt_path_join(seg, name);
            free(seg);
            if (cand) {
                if (tt_file_exists(cand) && access(cand, X_OK) == 0) {
                    return cand;
                }
                free(cand);
            }
        }
        if (!colon) break;
        p = colon + 1;
    }
    return NULL;
}

static bool posix_dir_is_in_path_env(const char *dir) {
    if (!dir || !dir[0]) return false;
    const char *path_env = getenv("PATH");
    if (!path_env || !path_env[0]) return false;

    size_t dlen = strlen(dir);
    while (dlen > 1 && dir[dlen - 1] == '/') dlen--;

    const char *p = path_env;
    while (*p) {
        const char *colon = strchr(p, ':');
        size_t slen = colon ? (size_t)(colon - p) : strlen(p);
        while (slen > 1 && p[slen - 1] == '/') slen--;
        if (slen == dlen && strncmp(p, dir, dlen) == 0) {
            return true;
        }
        if (!colon) break;
        p = colon + 1;
    }
    return false;
}
#endif

static char *normalize_ytdlp_spec(const char *raw) {
    if (!raw) return tt_strdup("");
    const char *s = raw;
    size_t len = strlen(s);
    size_t start = 0;
    while (start < len && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        start++;
    }
    while (len > start && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        len--;
    }
    if (len - start >= 2 && s[start] == '"' && s[len - 1] == '"') {
        start++;
        len--;
        while (start < len && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
            start++;
        }
        while (len > start && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
            len--;
        }
    }
    for (size_t i = start; i < len; i++) {
        if (s[i] == '\r' || s[i] == '\n') return NULL;
    }
    return tt_strndup(s + start, len - start);
}

static char *expand_home_spec(const char *spec) {
    if (!spec) return NULL;
    if (strcmp(spec, "~") == 0 ||
        (spec[0] == '~' && (spec[1] == '/' || spec[1] == '\\'))) {
        const char *env_home = getenv("HOME");
#ifdef _WIN32
        if (!env_home || !env_home[0]) env_home = getenv("USERPROFILE");
        if (!env_home || !env_home[0]) env_home = getenv("TEMP");
#endif
        const char *home = (env_home && env_home[0]) ? env_home : "/tmp";
        if (spec[1] == '\0') return tt_strdup(home);
        return tt_path_join(home, spec + 2);
    }
    return tt_strdup(spec);
}

static bool spec_has_path_sep(const char *s) {
    if (!s) return false;
#ifdef _WIN32
    return win32_has_path_sep_char(s);
#else
    return strchr(s, '/') != NULL;
#endif
}

static char *probe_ytdlp_in_dir(const char *dir) {
    if (!dir || !dir[0]) return NULL;
#ifdef _WIN32
    static const char *const bins[] = {"yt-dlp.exe", "yt-dlp.com"};
    for (size_t i = 0; i < 2; i++) {
        char *cand = tt_path_join(dir, bins[i]);
        if (!cand) continue;
        if (tt_file_exists(cand)) {
            char *res = tt_win32_resolve_exe(cand);
            free(cand);
            if (res) return res;
        } else {
            free(cand);
        }
    }
    return NULL;
#else
    char *cand = tt_path_join(dir, "yt-dlp");
    if (cand && tt_file_exists(cand) && access(cand, X_OK) == 0) {
        return cand;
    }
    free(cand);
    return NULL;
#endif
}

static char *probe_ytdlp_candidate(const char *cand) {
    if (!cand || !cand[0]) return NULL;
    if (tt_dir_exists(cand)) {
        return probe_ytdlp_in_dir(cand);
    }
#ifdef _WIN32
    if (win32_has_path_sep_char(cand)) {
        return tt_win32_resolve_exe(cand);
    }
    if (tt_file_exists(cand)) {
        return tt_strdup(cand);
    }
    return NULL;
#else
    if (tt_file_exists(cand) && access(cand, X_OK) == 0) {
        return tt_strdup(cand);
    }
    return NULL;
#endif
}

static char *extract_parent_dir(const char *path) {
    if (!path || !path[0]) return NULL;
    const char *last_sep = NULL;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') last_sep = p;
    }
    if (!last_sep) return NULL;
    if (last_sep == path) return tt_strdup("/");
    size_t dlen = (size_t)(last_sep - path);
#ifdef _WIN32
    if (dlen == 2 && isalpha((unsigned char)path[0]) && path[1] == ':') {
        dlen = 3;
    }
#endif
    return tt_strndup(path, dlen);
}

char *player_resolve_ytdlp_path(const TuiTubeConfig *cfg, bool *out_needs_mpv_opt) {
    if (out_needs_mpv_opt) *out_needs_mpv_opt = false;

    char *explicit_spec = normalize_ytdlp_spec(cfg ? cfg->ytdlp_path : NULL);
    if (!explicit_spec) return NULL;

    char exe_dir[PATH_MAX];
    bool have_exe_dir = tt_get_exe_dir(exe_dir, sizeof(exe_dir));

    /* Case A: Explicit ytdlp_path */
    if (explicit_spec[0] != '\0') {
        char *expanded = expand_home_spec(explicit_spec);
        free(explicit_spec);
        if (!expanded) return NULL;

        char *resolved = NULL;
        if (spec_has_path_sep(expanded)) {
            if (tt_is_abs_path(expanded)) {
                resolved = probe_ytdlp_candidate(expanded);
            } else if (cfg && cfg->config_dir[0]) {
                char *cand = config_resolve_asset_path(cfg, expanded);
                resolved = probe_ytdlp_candidate(cand);
                free(cand);
                if (!resolved && !cfg->portable_mode && have_exe_dir) {
                    char *exe_cand = tt_path_join(exe_dir, expanded);
                    resolved = probe_ytdlp_candidate(exe_cand);
                    free(exe_cand);
                }
            } else {
                resolved = probe_ytdlp_candidate(expanded);
                if (!resolved && have_exe_dir) {
                    char *exe_cand = tt_path_join(exe_dir, expanded);
                    resolved = probe_ytdlp_candidate(exe_cand);
                    free(exe_cand);
                }
            }
        } else {
            if (cfg && cfg->config_dir[0]) {
                char *cfg_cand = tt_path_join(cfg->config_dir, expanded);
                resolved = probe_ytdlp_candidate(cfg_cand);
                free(cfg_cand);
            }
            if (!resolved && have_exe_dir) {
                char *exe_cand = tt_path_join(exe_dir, expanded);
                resolved = probe_ytdlp_candidate(exe_cand);
                free(exe_cand);
            }
            if (!resolved) {
#ifdef _WIN32
                resolved = tt_win32_resolve_exe(expanded);
#else
                resolved = posix_resolve_exe(expanded);
#endif
            }
        }
        free(expanded);
        if (resolved) {
            if (out_needs_mpv_opt) *out_needs_mpv_opt = true;
        }
        return resolved;
    }
    free(explicit_spec);

    /* Case B: Default auto-discovery */
    /* 1. <config_dir> drop-in binary */
    if (cfg && cfg->config_dir[0]) {
        char *found = probe_ytdlp_in_dir(cfg->config_dir);
        if (found) {
            if (out_needs_mpv_opt) *out_needs_mpv_opt = true;
            return found;
        }
    }

#ifdef _WIN32
    /* 3. Standard PATH & Windows package-manager discovery (includes <exe_dir>) */
    char *win_found = tt_win32_resolve_exe("yt-dlp");
    if (win_found) {
        if (out_needs_mpv_opt) {
            *out_needs_mpv_opt = !win32_is_in_process_path_env("yt-dlp");
        }
        return win_found;
    }
#else
    /* 2. Standalone <exe_dir> drop-in binary (POSIX non-PATH dir) */
    if (have_exe_dir && !posix_dir_is_in_path_env(exe_dir)) {
        char *found = probe_ytdlp_in_dir(exe_dir);
        if (found) {
            if (out_needs_mpv_opt) *out_needs_mpv_opt = true;
            return found;
        }
    }

    /* 3. Standard PATH */
    char *posix_found = posix_resolve_exe("yt-dlp");
    if (posix_found) {
        if (out_needs_mpv_opt) *out_needs_mpv_opt = false;
        return posix_found;
    }
    if (have_exe_dir) {
        char *found = probe_ytdlp_in_dir(exe_dir);
        if (found) {
            if (out_needs_mpv_opt) *out_needs_mpv_opt = true;
            return found;
        }
    }
#endif

    /* 4. Player sibling directory fallback */
    const char *player = (cfg && cfg->player_path && cfg->player_path[0]) ? cfg->player_path : "mpv";
#ifdef _WIN32
    char *resolved_player = tt_win32_resolve_exe(player);
#else
    char *resolved_player = posix_resolve_exe(player);
#endif
    if (resolved_player) {
        char *player_dir = extract_parent_dir(resolved_player);
        free(resolved_player);
        if (player_dir) {
            char *found = probe_ytdlp_in_dir(player_dir);
            free(player_dir);
            if (found) {
                if (out_needs_mpv_opt) *out_needs_mpv_opt = true;
                return found;
            }
        }
    }

    return NULL;
}

const char *player_video_title_for(const MediaItem *video, bool use_original) {
    if (!video) return NULL;
    const char *title = media_item_display_title_for(video, use_original);
    return (title && title[0]) ? title : video->id;
}

static char *player_resolve_ffmpeg_path(const char *resolved_ytdlp) {
#ifdef _WIN32
    char *found = tt_win32_resolve_exe("ffmpeg");
    if (found) return found;
#else
    char *found = posix_resolve_exe("ffmpeg");
    if (found) return found;
#endif
    if (resolved_ytdlp && resolved_ytdlp[0]) {
        char *ytdlp_dir = extract_parent_dir(resolved_ytdlp);
        if (ytdlp_dir) {
#ifdef _WIN32
            char *cand = tt_path_join(ytdlp_dir, "ffmpeg.exe");
#else
            char *cand = tt_path_join(ytdlp_dir, "ffmpeg");
#endif
            free(ytdlp_dir);
            if (cand) {
                if (tt_file_exists(cand)) return cand;
                free(cand);
            }
        }
    }
    return NULL;
}

void player_map_download_format(const char *video_format, bool allow_hdr, bool all_codecs,
                                bool ffmpeg_present, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    if (ffmpeg_present) {
        player_map_video_format(video_format, allow_hdr, all_codecs, out, out_cap);
        return;
    }
    const char *fmt = (video_format && video_format[0]) ? video_format : "1080p60";
    if (strchr(fmt, '[') || strchr(fmt, '/')) {
        snprintf(out, out_cap, "%s", fmt);
        return;
    }
    char *end = NULL;
    long h = strtol(fmt, &end, 10);
    if (end == fmt || h <= 0 || h > 8640) {
        h = 1080;
    }
    snprintf(out, out_cap, "best[height<=%ld][ext=mp4]/best[height<=%ld]/best", h, h);
}

const char *player_video_title(const MediaItem *video) {
    return player_video_title_for(video, true);
}

bool player_build_title_args_for(const MediaItem *video, bool use_original,
                                 char **out_mpv, char **out_vlc) {
    if (out_mpv) *out_mpv = NULL;
    if (out_vlc) *out_vlc = NULL;
    if (!video || !out_mpv || !out_vlc) return false;
    const char *title = player_video_title_for(video, use_original);
    if (!title) return false;
    *out_mpv = tt_asprintf("--force-media-title=%s", title);
    *out_vlc = tt_asprintf("--meta-title=%s", title);
    if (!*out_mpv || !*out_vlc) {
        free(*out_mpv);
        free(*out_vlc);
        *out_mpv = NULL;
        *out_vlc = NULL;
        return false;
    }
    return true;
}

bool player_build_title_args(const MediaItem *video, char **out_mpv, char **out_vlc) {
    return player_build_title_args_for(video, true, out_mpv, out_vlc);
}

bool player_build_mpv_ytdl_script_opt(const TuiTubeConfig *cfg, char *out, size_t out_cap) {
    if (out && out_cap > 0) out[0] = '\0';
    if (!cfg || !out || out_cap == 0) return false;

    char *explicit_spec = normalize_ytdlp_spec(cfg->ytdlp_path);
    if (!explicit_spec) return false;

    bool needs_opt = false;
    char *resolved = player_resolve_ytdlp_path(cfg, &needs_opt);
    const char *target = NULL;
    if (resolved && needs_opt) {
        target = resolved;
    } else if (!resolved && explicit_spec[0] != '\0') {
        target = explicit_spec;
    } else {
        free(resolved);
        free(explicit_spec);
        return false;
    }

#ifdef _WIN32
    const char forbidden_delim = ';';
#else
    const char forbidden_delim = ':';
#endif
    for (const char *p = target; *p; p++) {
        if (*p == '\r' || *p == '\n' || *p == forbidden_delim) {
            free(resolved);
            free(explicit_spec);
            return false;
        }
    }

    int n = snprintf(out, out_cap, "ytdl_hook-ytdl_path=%s", target);
    free(resolved);
    free(explicit_spec);
    if (n <= 0 || (size_t)n >= out_cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}

void player_check_deps(const TuiTubeConfig *cfg, bool *out_has_player, bool *out_has_ytdlp) {
    const char *player = (cfg && cfg->player_path && cfg->player_path[0]) ? cfg->player_path : "mpv";
    if (out_has_player) {
#ifdef _WIN32
        char *resolved_player = tt_win32_resolve_exe(player);
#else
        char *resolved_player = posix_resolve_exe(player);
#endif
        *out_has_player = (resolved_player != NULL);
        free(resolved_player);
    }
    if (out_has_ytdlp) {
        char *ytdlp = player_resolve_ytdlp_path(cfg, NULL);
        *out_has_ytdlp = (ytdlp != NULL);
        free(ytdlp);
    }
}

#ifndef _WIN32
static bool make_cloexec_pipe(int fds[2]) {
    if (pipe(fds) != 0) return false;
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    return true;
}
#endif

static bool playback_system_playlist_seed(const char *playlist_id, const char **out_seed) {
    if (!playlist_id || !playlist_id[0] || !playlist_id[1]) return false;
    if (strncmp(playlist_id, "LL", 2) == 0) return false;
    if (strncmp(playlist_id, "RD", 2) != 0 && strncmp(playlist_id, "OL", 2) != 0 &&
        strncmp(playlist_id, "UL", 2) != 0) {
        return false;
    }
    const char *seed = playlist_id + 2;
    if (strlen(seed) < 6) return false;
    for (const char *p = seed; *p; p++) {
        char c = *p;
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_')) {
            return false;
        }
    }
    if (out_seed) *out_seed = seed;
    return true;
}

bool player_build_playback_url(const MediaItem *item, char *out, size_t out_cap) {
    if (out && out_cap > 0) out[0] = '\0';
    if (!item || !item->id[0] || !out || out_cap == 0) return false;
    const char *id = item->id;
    int n;
    if (item->kind == ITEM_PLAYLIST) {
        if (strncmp(id, "VL", 2) == 0) id += 2;
        if (!id[0]) return false;
        /* YouTube marks system-generated playlists (RD/OL/UL mixes) as
           "unviewable" for the bare playlist?list= form; yt-dlp only expands
           them from a seeded watch URL (with --yes-playlist, which callers
           pass via ytdl-raw-options). Mirror the innertube fallback logic. */
        const char *seed = NULL;
        if (playback_system_playlist_seed(id, &seed)) {
            n = snprintf(out, out_cap, "https://www.youtube.com/watch?v=%s&list=%s", seed, id);
        } else {
            n = snprintf(out, out_cap, "https://www.youtube.com/playlist?list=%s", id);
        }
    } else {
        n = snprintf(out, out_cap, "https://www.youtube.com/watch?v=%s", id);
    }
    if (n <= 0 || (size_t)n >= out_cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}

static void player_target_set(PlayerTarget *target, const char *endpoint, const char *marker,
                              long long pid, bool reusable, int load_count) {
    if (!target) return;
    snprintf(target->endpoint, sizeof(target->endpoint), "%s", endpoint);
    snprintf(target->marker, sizeof(target->marker), "%s", marker);
    target->child_pid = pid;
    target->reusable = reusable;
    target->load_count = load_count;
}

bool player_launch(const TuiTubeConfig *cfg, const MediaItem *video,
                   char *err_buf, size_t err_cap) {
    return player_launch_target(cfg, video, false, false, NULL, err_buf, err_cap);
}

bool player_launch_target(const TuiTubeConfig *cfg, const MediaItem *video,
                          bool separate, bool monitor, PlayerTarget *target,
                          char *err_buf, size_t err_cap) {
    TT_DIAG("INFO", "player", "launch.attempt", "type=player");
    if (target) memset(target, 0, sizeof(*target));
    if (!cfg || !video || !video->id[0]) {
        TT_DIAG("WARN", "player", "launch.failed", "type=player reason=no_selection");
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "No video selected");
        return false;
    }

    const char *player = (cfg->player_path && cfg->player_path[0]) ? cfg->player_path : "mpv";
#ifdef _WIN32
    char *resolved_player = tt_win32_resolve_exe(player);
    const char *launch_exe = (resolved_player && resolved_player[0]) ? resolved_player : player;
    bool is_vlc = player_is_vlc(launch_exe);
    char reuse_identity[PATH_MAX];
    snprintf(reuse_identity, sizeof(reuse_identity), "%s", launch_exe);
#else
    bool is_vlc = player_is_vlc(player);
    char reuse_identity[PATH_MAX];
    snprintf(reuse_identity, sizeof(reuse_identity), "%s", player);
#endif
    PlayerReuseState reuse_state;
    char reuse_endpoint[256] = {0};
    char reuse_marker[TT_REUSE_TOKEN_LEN + 1] = {0};
    bool reuse_requested = !separate && cfg->reuse_player && !is_vlc && cfg->cache_dir[0];
    if (reuse_requested) {
        bool have_state = reuse_state_load(cfg, &reuse_state);
        if (have_state && strcmp(reuse_state.player, reuse_identity) == 0 &&
            reuse_state.load_count < TT_REUSE_MAX_LOADS &&
            reuse_try_load(cfg, video, &reuse_state, target ? &target->entry_id : NULL)) {
#ifdef _WIN32
            free(resolved_player);
#endif
            reuse_state.load_count++;
            if (!reuse_state_save(cfg, &reuse_state)) reuse_state_remove(cfg);
            player_target_set(target, reuse_state.endpoint, reuse_state.marker,
                              0, true, reuse_state.load_count);
            TT_DIAG("INFO", "player", "launch.complete", "type=player result=reused");
            return true;
        }
        if (have_state) reuse_state_remove(cfg);
    }
    if (reuse_requested || (monitor && !is_vlc)) {
        char token[TT_REUSE_TOKEN_LEN + 1];
        if (!reuse_random_token(token)) {
            reuse_requested = false;
        } else {
            snprintf(reuse_marker, sizeof(reuse_marker), "%s", token);
            snprintf(reuse_endpoint, sizeof(reuse_endpoint), "@tuitube-%s", token);
#ifdef _WIN32
            snprintf(reuse_endpoint, sizeof(reuse_endpoint), "\\\\.\\pipe\\tuitube-%s", token);
#endif
        }
    }
    char url[128];
    if (!player_build_playback_url(video, url, sizeof(url))) {
        TT_DIAG("WARN", "player", "launch.failed", "type=player reason=invalid_item");
#ifdef _WIN32
        free(resolved_player);
#endif
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Invalid item");
        return false;
    }
    const bool is_playlist = (video->kind == ITEM_PLAYLIST);

    char ytdl_fmt[512];
    player_map_video_format(cfg->video_format, cfg->allow_hdr, cfg->all_codecs,
                            ytdl_fmt, sizeof(ytdl_fmt));

    char *arg_fmt = tt_asprintf("--ytdl-format=%s", ytdl_fmt);
    char *arg_title_mpv = NULL;
    char *arg_title_vlc = NULL;
    if (!player_build_title_args_for(video, cfg->original_titles,
                                     &arg_title_mpv, &arg_title_vlc)) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=player reason=allocation");
        free(arg_fmt);
        if (reuse_requested) reuse_state_remove(cfg);
#ifdef _WIN32
        free(resolved_player);
#endif
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Out of memory");
        return false;
    }
    char *arg_slang = (cfg->sub_language && cfg->sub_language[0])
                          ? tt_asprintf("--slang=%s", cfg->sub_language)
                          : NULL;
    char ytdl_script_opt[PATH_MAX + 64];
    char *arg_ytdl_path = player_build_mpv_ytdl_script_opt(cfg, ytdl_script_opt, sizeof(ytdl_script_opt))
                              ? tt_asprintf("--script-opts-append=%s", ytdl_script_opt)
                              : NULL;
    char *arg_ipc = reuse_endpoint[0] ? tt_asprintf("--input-ipc-server=%s", reuse_endpoint) : NULL;
    char *arg_marker = reuse_marker[0] ? tt_asprintf("--script-opts-append=tuitube_owned=%s", reuse_marker) : NULL;
    if (reuse_endpoint[0] && (!arg_ipc || !arg_marker)) {
        free(arg_ipc);
        free(arg_marker);
        arg_ipc = NULL;
        arg_marker = NULL;
        if (reuse_requested) reuse_state_remove(cfg);
        reuse_requested = false;
        reuse_endpoint[0] = reuse_marker[0] = 0;
    }

#ifdef _WIN32
    if (!is_vlc) {
        char *resolved_ytdlp = player_resolve_ytdlp_path(cfg, NULL);
        if (resolved_ytdlp) {
            tt_win32_ensure_dir_in_path(resolved_ytdlp);
            free(resolved_ytdlp);
        }
    }
    char *cmdline = NULL;
    if (is_vlc) {
        const char *argv_vlc[] = {launch_exe, arg_title_vlc, url, NULL};
        cmdline = tt_win32_build_cmdline(argv_vlc);
    } else {
        const char *argv_mpv[16];
        int idx = 0;
        argv_mpv[idx++] = launch_exe;
        argv_mpv[idx++] = "--ytdl=yes";
        argv_mpv[idx++] = "--force-window=immediate";
        argv_mpv[idx++] = arg_fmt;
        argv_mpv[idx++] = arg_title_mpv;
        if (arg_slang) argv_mpv[idx++] = arg_slang;
        if (arg_ytdl_path) argv_mpv[idx++] = arg_ytdl_path;
        if (arg_ipc) argv_mpv[idx++] = arg_ipc;
        if (arg_marker) argv_mpv[idx++] = arg_marker;
        if (is_playlist) {
            argv_mpv[idx++] = "--ytdl-raw-options-append=yes-playlist=";
            argv_mpv[idx++] = "--ytdl-raw-options-append=playlist-end=" TT_PLAYLIST_ENTRY_CAP_STR;
        }
        argv_mpv[idx++] = url;
        argv_mpv[idx] = NULL;
        cmdline = tt_win32_build_cmdline(argv_mpv);
    }

    free(arg_fmt);
    free(arg_title_mpv);
    free(arg_title_vlc);
    free(arg_slang);
    free(arg_ytdl_path);
    free(arg_ipc);
    free(arg_marker);

    if (!cmdline) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=player reason=command_line");
        free(resolved_player);
        if (reuse_requested) reuse_state_remove(cfg);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Out of memory");
        return false;
    }

    wchar_t *wapp = (resolved_player && tt_file_exists(resolved_player))
                        ? tt_utf8_to_wide(resolved_player)
                        : NULL;
    wchar_t *wcmd = tt_utf8_to_wide(cmdline);
    free(cmdline);
    free(resolved_player);
    if (!wcmd) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=player reason=conversion");
        free(wapp);
        if (reuse_requested) reuse_state_remove(cfg);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Out of memory");
        return false;
    }

    wchar_t *wcwd = NULL;
    if (wapp) {
        const wchar_t *last_sep = NULL;
        for (const wchar_t *p = wapp; *p; p++) {
            if (*p == L'\\' || *p == L'/') last_sep = p;
        }
        if (last_sep && last_sep > wapp) {
            size_t dlen = (size_t)(last_sep - wapp);
            if (dlen == 2 && wapp[1] == L':') dlen = 3;
            wcwd = malloc((dlen + 1u) * sizeof(wchar_t));
            if (wcwd) {
                memcpy(wcwd, wapp, dlen * sizeof(wchar_t));
                wcwd[dlen] = L'\0';
            }
        }
    }

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWNORMAL;

    /* Omit CREATE_NO_WINDOW for GUI subsystem binaries (e.g., mpv.exe); retain it
       for console wrappers/shims so no stray console window flashes. */
    DWORD create_flags = CREATE_UNICODE_ENVIRONMENT |
                         ((wapp && win32_file_is_gui_exe(wapp)) ? 0 : CREATE_NO_WINDOW);
    BOOL ok = CreateProcessW(wapp, wcmd, NULL, NULL, FALSE,
                             create_flags,
                             NULL, wcwd, &si, &pi);
    DWORD last_err = ok ? 0 : GetLastError();
    free(wcwd);
    free(wapp);
    free(wcmd);
    if (!ok) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=player platform_error=%lu",
                (unsigned long)last_err);
        if (reuse_requested) reuse_state_remove(cfg);
        if (err_buf && err_cap) {
            if (last_err == ERROR_FILE_NOT_FOUND || last_err == ERROR_PATH_NOT_FOUND) {
                snprintf(err_buf, err_cap, "Failed to launch player: %s (not found in PATH)", player);
            } else {
                snprintf(err_buf, err_cap, "Failed to launch player: %s (error %lu)",
                         player, (unsigned long)last_err);
            }
        }
        return false;
    }

    if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) {
        DWORD ec = 0;
        BOOL have_exit = GetExitCodeProcess(pi.hProcess, &ec);
        if (have_exit && ec >= 0xC0000000u) {
            TT_DIAG("ERROR", "player", "launch.failed", "type=player platform_error=0x%08lX",
                    (unsigned long)ec);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            if (reuse_requested) reuse_state_remove(cfg);
            if (err_buf && err_cap) {
                snprintf(err_buf, err_cap, "Failed to start player: %s (error 0x%08lX)",
                         player, (unsigned long)ec);
            }
            return false;
        }
        TT_DIAG(have_exit && !ec ? "INFO" : "WARN", "player", "process.exit",
                have_exit ? "type=player exit_status=%lu" : "type=player platform_error=%lu",
                (unsigned long)(have_exit ? ec : GetLastError()));
    }

    DWORD child_pid = pi.dwProcessId;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (reuse_requested && reuse_endpoint[0]) {
        PlayerReuseState st;
        reuse_state_clear(&st);
        snprintf(st.endpoint, sizeof(st.endpoint), "%s", reuse_endpoint);
        snprintf(st.marker, sizeof(st.marker), "%s", reuse_marker);
        snprintf(st.player, sizeof(st.player), "%s", reuse_identity);
        st.pid = (long long)child_pid;
        st.load_count = 0;
        if (!reuse_state_save(cfg, &st)) reuse_state_remove(cfg);
    }
    player_target_set(target, reuse_endpoint, reuse_marker, (long long)child_pid, reuse_requested, 0);
    TT_DIAG("INFO", "player", "launch.complete", "type=player result=started");
    return true;
#else
    int err_pipe[2];
    if (!make_cloexec_pipe(err_pipe)) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=player reason=pipe platform_error=%d", errno);
        free(arg_fmt);
        free(arg_title_mpv);
        free(arg_title_vlc);
        free(arg_slang);
        free(arg_ytdl_path);
        free(arg_ipc);
        free(arg_marker);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Failed to create pipe");
        return false;
    }

    pid_t pid = fork();
    if (pid < 0) {
        int saved = errno;
        TT_DIAG("ERROR", "player", "launch.failed", "type=player platform_error=%d", saved);
        close(err_pipe[0]);
        close(err_pipe[1]);
        free(arg_fmt);
        free(arg_title_mpv);
        free(arg_title_vlc);
        free(arg_slang);
        free(arg_ytdl_path);
        free(arg_ipc);
        free(arg_marker);
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Failed to launch player: %s", strerror(saved));
        }
        return false;
    }

    if (pid == 0) {
        setsid();
        close(err_pipe[0]);

        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) close(devnull);
        }

        if (player_is_vlc(player)) {
            char *argv_vlc[] = {
                (char *)player,
                arg_title_vlc,
                url,
                NULL
            };
            execvp(player, argv_vlc);
        } else {
            char *argv_mpv[16];
            int idx = 0;
            argv_mpv[idx++] = (char *)player;
            argv_mpv[idx++] = "--ytdl=yes";
            argv_mpv[idx++] = "--force-window=immediate";
            argv_mpv[idx++] = arg_fmt;
            argv_mpv[idx++] = arg_title_mpv;
            if (arg_slang) argv_mpv[idx++] = arg_slang;
            if (arg_ytdl_path) argv_mpv[idx++] = arg_ytdl_path;
            if (arg_ipc) argv_mpv[idx++] = arg_ipc;
            if (arg_marker) argv_mpv[idx++] = arg_marker;
            if (is_playlist) {
                argv_mpv[idx++] = (char *)"--ytdl-raw-options-append=yes-playlist=";
                argv_mpv[idx++] = (char *)"--ytdl-raw-options-append=playlist-end=" TT_PLAYLIST_ENTRY_CAP_STR;
            }
            argv_mpv[idx++] = url;
            argv_mpv[idx] = NULL;
            execvp(player, argv_mpv);
        }

        int err_no = errno;
        ssize_t wr = write(err_pipe[1], &err_no, sizeof(err_no));
        (void)wr;
        _exit(127);
    }

    close(err_pipe[1]);
    free(arg_fmt);
    free(arg_title_mpv);
    free(arg_title_vlc);
    free(arg_slang);
    free(arg_ytdl_path);
    free(arg_ipc);
    free(arg_marker);

    int child_errno = 0;
    ssize_t n = read(err_pipe[0], &child_errno, sizeof(child_errno));
    close(err_pipe[0]);

    if (n > 0) {
        waitpid(pid, NULL, 0);
        TT_DIAG("ERROR", "player", "launch.failed", "type=player platform_error=%d", child_errno);
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Failed to launch player: %s", player);
        }
        return false;
    }

    if (reuse_requested && reuse_endpoint[0]) {
        PlayerReuseState st;
        reuse_state_clear(&st);
        snprintf(st.endpoint, sizeof(st.endpoint), "%s", reuse_endpoint);
        snprintf(st.marker, sizeof(st.marker), "%s", reuse_marker);
        snprintf(st.player, sizeof(st.player), "%s", reuse_identity);
        st.pid = (long long)pid;
        st.load_count = 0;
        if (!reuse_state_save(cfg, &st)) reuse_state_remove(cfg);
    }
    player_target_set(target, reuse_endpoint, reuse_marker, (long long)pid, reuse_requested, 0);

    TT_DIAG("INFO", "player", "launch.complete", "type=player result=started");
    return true;
#endif
}

bool player_is_downloading(const char *video_id) {
    if (!video_id || !video_id[0]) return false;
    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
        if (g_dl_slots[i].active == 1 && g_dl_slots[i].done == 0 &&
            strcmp(g_dl_slots[i].video_id, video_id) == 0) {
            return true;
        }
    }
    return false;
}

bool player_get_download_progress(const char *video_id, double *out_progress) {
    if (!video_id || !video_id[0]) return false;
    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
        if (g_dl_slots[i].active == 1 && g_dl_slots[i].done == 0 &&
            strcmp(g_dl_slots[i].video_id, video_id) == 0) {
            if (out_progress) *out_progress = g_dl_slots[i].progress;
            return true;
        }
    }
    return false;
}

size_t player_get_active_download_summary(double *out_progress, char *out_title, size_t title_cap) {
    size_t count = 0;
    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
        if (g_dl_slots[i].active == 1 && g_dl_slots[i].done == 0) {
            if (count == 0) {
                if (out_progress) *out_progress = g_dl_slots[i].progress;
                if (out_title && title_cap > 0) {
                    snprintf(out_title, title_cap, "%s", g_dl_slots[i].title);
                }
            }
            count++;
        }
    }
    return count;
}

static bool parse_nonneg_ll(const char *s, long long *out) {
    if (!s) return false;
    while (*s == ' ') s++;
    if (!isdigit((unsigned char)*s)) return false;
    char *end = NULL;
    long long v = strtoll(s, &end, 10);
    if (end == s || v < 0) return false;
    *out = v;
    return true;
}

bool player_parse_ytdlp_progress_line(const char *line, double *out_progress) {
    if (!line || !out_progress || strncmp(line, "TT_DL:", 6) != 0) return false;
    const char *p = line + 6;
    const char *c1 = strchr(p, ':');
    const char *c2 = c1 ? strchr(c1 + 1, ':') : NULL;
    const char *c3 = c2 ? strchr(c2 + 1, ':') : NULL;

    double val = -1.0;
    if (c1 && c2 && c3) {
        char f1[32] = {0}, f2[32] = {0}, f3[32] = {0};
        size_t l1 = (size_t)(c1 - p); if (l1 >= sizeof(f1)) l1 = sizeof(f1) - 1;
        size_t l2 = (size_t)(c2 - (c1 + 1)); if (l2 >= sizeof(f2)) l2 = sizeof(f2) - 1;
        size_t l3 = (size_t)(c3 - (c2 + 1)); if (l3 >= sizeof(f3)) l3 = sizeof(f3) - 1;
        memcpy(f1, p, l1);
        memcpy(f2, c1 + 1, l2);
        memcpy(f3, c2 + 1, l3);

        long long dl = -1, tot = -1, est = -1;
        if (parse_nonneg_ll(f1, &dl)) {
            if (parse_nonneg_ll(f2, &tot) && tot > 0) {
                val = (double)dl / (double)tot;
            } else if (parse_nonneg_ll(f3, &est) && est > 0) {
                val = (double)dl / (double)est;
            }
        }
        p = c3 + 1;
    }

    if (val < 0.0) {
        while (*p && !isdigit((unsigned char)*p) && *p != '.') p++;
        if (isdigit((unsigned char)*p) || *p == '.') {
            char *end = NULL;
            double pct = strtod(p, &end);
            if (end != p) {
                val = pct / 100.0;
            }
        }
    }

    if (val < 0.0) return false;
    if (val > 1.0) val = 1.0;
    *out_progress = val;
    return true;
}

bool player_utf8_valid(const char *s) {
    if (!s) return false;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (*p < 0x80) {
            p++;
        } else if (*p >= 0xC2 && *p <= 0xDF) {
            if ((p[1] & 0xC0) != 0x80) return false;
            p += 2;
        } else if (*p >= 0xE0 && *p <= 0xEF) {
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80) return false;
            if (*p == 0xE0 && p[1] < 0xA0) return false;
            if (*p == 0xED && p[1] >= 0xA0) return false;
            p += 3;
        } else if (*p >= 0xF0 && *p <= 0xF4) {
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80 || (p[3] & 0xC0) != 0x80) return false;
            if (*p == 0xF0 && p[1] < 0x90) return false;
            if (*p == 0xF4 && p[1] >= 0x90) return false;
            p += 4;
        } else {
            return false;
        }
    }
    return true;
}

#ifdef _WIN32
static char *win32_acp_to_utf8(const char *acp) {
    if (!acp) return NULL;
    int wlen = MultiByteToWideChar(CP_ACP, 0, acp, -1, NULL, 0);
    if (wlen <= 0) return NULL;
    wchar_t *wide = malloc((size_t)wlen * sizeof(wchar_t));
    if (!wide) return NULL;
    if (MultiByteToWideChar(CP_ACP, 0, acp, -1, wide, wlen) <= 0) {
        free(wide);
        return NULL;
    }
    char *utf8 = tt_wide_to_utf8(wide);
    free(wide);
    return utf8;
}
#endif

static bool process_download_line(DownloadSlot *slot, const char *line) {
    if (!line || !line[0]) return false;
    const char *dl_tag = strstr(line, "TT_DL:");
    if (dl_tag) {
        double p = -1.0;
        if (player_parse_ytdlp_progress_line(dl_tag, &p)) {
            double diff = p - slot->progress;
            if (diff < 0.0) diff = -diff;
            if (slot->progress < 0.0 || diff >= 0.005 || p == 1.0) {
                slot->progress = p;
                return true;
            }
        }
        return false;
    }
    const char *file_tag = strstr(line, "TT_FILE:");
    if (file_tag) {
        const char *fp = file_tag + 8;
        while (*fp == ' ') fp++;
        if (fp[0]) {
#ifdef _WIN32
            char *converted = NULL;
            const char *src = fp;
            if (!player_utf8_valid(fp)) {
                converted = win32_acp_to_utf8(fp);
                if (converted) src = converted;
            }
            snprintf(slot->file_path, sizeof(slot->file_path), "%s", src);
            free(converted);
#else
            snprintf(slot->file_path, sizeof(slot->file_path), "%s", fp);
#endif
            size_t fl = strlen(slot->file_path);
            while (fl > 0 && (slot->file_path[fl - 1] == '\r' ||
                              slot->file_path[fl - 1] == '\n' ||
                              slot->file_path[fl - 1] == ' ')) {
                slot->file_path[--fl] = '\0';
            }
        }
    }
    return false;
}

static bool feed_slot_bytes(DownloadSlot *slot, const char *buf, size_t n) {
    bool changed = false;
    for (size_t k = 0; k < n; k++) {
        char c = buf[k];
        if (c == '\n' || c == '\r') {
            slot->line_buf[slot->line_len] = '\0';
            if (process_download_line(slot, slot->line_buf)) {
                changed = true;
            }
            slot->line_len = 0;
        } else if (slot->line_len + 1 < sizeof(slot->line_buf)) {
            slot->line_buf[slot->line_len++] = c;
        }
    }
    return changed;
}

static bool flush_slot_line(DownloadSlot *slot) {
    if (slot->line_len == 0) return false;
    slot->line_buf[slot->line_len] = '\0';
    bool changed = process_download_line(slot, slot->line_buf);
    slot->line_len = 0;
    return changed;
}

static bool drain_slot_stdout(DownloadSlot *slot) {
#ifdef _WIN32
    if (!slot || slot->out_read == NULL) return false;
    bool changed = false;
    char buf[512];
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(slot->out_read, NULL, 0, NULL, &avail, NULL)) {
            if (flush_slot_line(slot)) changed = true;
            CloseHandle(slot->out_read);
            slot->out_read = NULL;
            break;
        }
        if (avail == 0) {
            break;
        }
        DWORD to_read = avail < (DWORD)sizeof(buf) ? avail : (DWORD)sizeof(buf);
        DWORD nread = 0;
        if (!ReadFile(slot->out_read, buf, to_read, &nread, NULL) || nread == 0) {
            if (flush_slot_line(slot)) changed = true;
            CloseHandle(slot->out_read);
            slot->out_read = NULL;
            break;
        }
        if (feed_slot_bytes(slot, buf, (size_t)nread)) {
            changed = true;
        }
    }
    return changed;
#else
    if (!slot || slot->out_fd < 0) return false;
    bool changed = false;
    char buf[512];
    for (;;) {
        ssize_t n = read(slot->out_fd, buf, sizeof(buf));
        if (n > 0) {
            if (feed_slot_bytes(slot, buf, (size_t)n)) {
                changed = true;
            }
        } else if (n == 0) {
            if (flush_slot_line(slot)) changed = true;
            close(slot->out_fd);
            slot->out_fd = -1;
            break;
        } else {
            if (errno == EINTR) continue;
            break;
        }
    }
    return changed;
#endif
}

bool player_poll_download_progress(void) {
    bool changed = false;
    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
#ifdef _WIN32
        if (g_dl_slots[i].active == 1 && g_dl_slots[i].out_read != NULL) {
            if (drain_slot_stdout(&g_dl_slots[i])) {
                changed = true;
            }
        }
#else
        if (g_dl_slots[i].active == 1 && g_dl_slots[i].out_fd >= 0) {
            if (drain_slot_stdout(&g_dl_slots[i])) {
                changed = true;
            }
        }
#endif
    }
    return changed;
}

bool player_download_start(const TuiTubeConfig *cfg, const MediaItem *video,
                           char *out_dir_buf, size_t out_dir_cap,
                           bool *out_ffmpeg_present,
                           char *err_buf, size_t err_cap) {
    player_dl_slots_init_once();
    if (out_dir_buf && out_dir_cap > 0) out_dir_buf[0] = '\0';
    TT_DIAG("INFO", "player", "launch.attempt", "type=download");
    if (out_ffmpeg_present) *out_ffmpeg_present = false;
    if (!cfg || !video || video->kind != ITEM_VIDEO || !video->id[0]) {
        TT_DIAG("WARN", "player", "launch.failed", "type=download reason=no_selection");
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "No video selected");
        return false;
    }

    const char *title = player_video_title_for(video, cfg->original_titles);
    if (player_is_downloading(video->id)) {
        TT_DIAG("WARN", "player", "launch.failed", "type=download reason=duplicate");
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Already downloading: %s", title);
        return false;
    }

    int slot = -1;
    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
        if (g_dl_slots[i].active == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        TT_DIAG("WARN", "player", "launch.failed", "type=download reason=slot_limit");
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Too many active downloads (max %d)", MAX_ACTIVE_DOWNLOADS);
        }
        return false;
    }

    char *explicit_spec = normalize_ytdlp_spec(cfg->ytdlp_path);
    char *resolved_ytdlp = player_resolve_ytdlp_path(cfg, NULL);
    if (!resolved_ytdlp && (!explicit_spec || explicit_spec[0] != '\0')) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=download reason=executable_unavailable");
        if (err_buf && err_cap) {
            const char *display_spec = (explicit_spec && explicit_spec[0])
                                           ? explicit_spec
                                           : (cfg->ytdlp_path ? cfg->ytdlp_path : "");
#ifndef _WIN32
            char *expanded = explicit_spec ? expand_home_spec(explicit_spec) : NULL;
            const char *check_path = expanded;
            char *rel_cand = NULL;
            if (expanded && !tt_is_abs_path(expanded) && cfg->config_dir[0]) {
                rel_cand = tt_path_join(cfg->config_dir, expanded);
                if (rel_cand && tt_file_exists(rel_cand)) check_path = rel_cand;
            }
            if (check_path && tt_file_exists(check_path) && access(check_path, X_OK) != 0) {
                snprintf(err_buf, err_cap,
                         "Failed to launch yt-dlp: '%s' is not executable (run chmod +x)",
                         display_spec);
            } else {
                snprintf(err_buf, err_cap,
                         "Failed to launch yt-dlp: ytdlp_path '%s' not found",
                         display_spec);
            }
            free(rel_cand);
            free(expanded);
#else
            snprintf(err_buf, err_cap,
                     "Failed to launch yt-dlp: ytdlp_path '%s' not found",
                     display_spec);
#endif
        }
        free(explicit_spec);
        return false;
    }
    free(explicit_spec);

    char *dir = config_resolve_download_dir(cfg);
    if (!dir || !tt_mkdir_p(dir, 0755)) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=download reason=directory");
        free(resolved_ytdlp);
        free(dir);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Failed to create download directory");
        return false;
    }
    if (out_dir_buf && out_dir_cap > 0) {
        snprintf(out_dir_buf, out_dir_cap, "%s", dir);
    }

    char url[128];
    snprintf(url, sizeof(url), "https://www.youtube.com/watch?v=%s", video->id);

    char *resolved_ffmpeg = player_resolve_ffmpeg_path(resolved_ytdlp);
    char *ffmpeg_dir = NULL;
    if (resolved_ffmpeg) {
        ffmpeg_dir = extract_parent_dir(resolved_ffmpeg);
        if (!ffmpeg_dir) {
            ffmpeg_dir = resolved_ffmpeg;
            resolved_ffmpeg = NULL;
        }
    }

    char ytdl_fmt[512];
    player_map_download_format(cfg->video_format, cfg->allow_hdr, cfg->all_codecs,
                               ffmpeg_dir != NULL, ytdl_fmt, sizeof(ytdl_fmt));
    if (out_ffmpeg_present) *out_ffmpeg_present = (ffmpeg_dir != NULL);

#ifdef _WIN32
    if (resolved_ytdlp) {
        tt_win32_ensure_dir_in_path(resolved_ytdlp);
    }
    const char *ytdlp_exe = (resolved_ytdlp && resolved_ytdlp[0]) ? resolved_ytdlp : "yt-dlp";
    const char *argv[24];
    int argc = 0;
    argv[argc++] = ytdlp_exe;
    argv[argc++] = "--no-playlist";
    argv[argc++] = "--no-simulate";
    argv[argc++] = "--progress";
    argv[argc++] = "--newline";
    argv[argc++] = "--progress-template";
    argv[argc++] = "download:TT_DL:%(progress.downloaded_bytes)s:%(progress.total_bytes)s:%(progress.total_bytes_estimate)s:%(progress._percent_str)s";
    argv[argc++] = "--print";
    argv[argc++] = "after_move:TT_FILE:%(filepath)s";
    if (ffmpeg_dir) {
        argv[argc++] = "--ffmpeg-location";
        argv[argc++] = ffmpeg_dir;
    }
    argv[argc++] = "-f";
    argv[argc++] = ytdl_fmt;
    argv[argc++] = "-P";
    argv[argc++] = dir;
    argv[argc++] = "-o";
    argv[argc++] = "%(title).200B [%(id)s].%(ext)s";
    argv[argc++] = "--";
    argv[argc++] = url;
    argv[argc] = NULL;
    char *cmdline = tt_win32_build_cmdline(argv);
    if (!cmdline) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=download reason=command_line");
        free(resolved_ytdlp);
        free(resolved_ffmpeg);
        free(ffmpeg_dir);
        free(dir);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Out of memory");
        return false;
    }
    wchar_t *wapp = (resolved_ytdlp && tt_file_exists(resolved_ytdlp))
                        ? tt_utf8_to_wide(resolved_ytdlp)
                        : NULL;
    wchar_t *wcmd = tt_utf8_to_wide(cmdline);
    free(cmdline);
    free(resolved_ytdlp);
    free(resolved_ffmpeg);
    free(ffmpeg_dir);
    if (!wcmd) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=download reason=conversion");
        free(wapp);
        free(dir);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Out of memory");
        return false;
    }

    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE out_read = NULL, out_write = NULL;
    if (!CreatePipe(&out_read, &out_write, &sa, 0)) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=download reason=pipe platform_error=%lu",
                (unsigned long)GetLastError());
        free(wapp);
        free(wcmd);
        free(dir);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Failed to create output pipe");
        return false;
    }
    SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);

    HANDLE h_nul = CreateFileW(L"NUL", GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

    SetEnvironmentVariableW(L"PYTHONUNBUFFERED", L"1");
    SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out_write;
    si.hStdError = out_write;
    si.hStdInput = (h_nul != INVALID_HANDLE_VALUE) ? h_nul : NULL;

    BOOL ok = CreateProcessW(wapp, wcmd, NULL, NULL, TRUE,
                             CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                             NULL, NULL, &si, &pi);
    DWORD last_err = ok ? 0 : GetLastError();
    free(wapp);
    free(wcmd);
    CloseHandle(out_write);
    if (h_nul != INVALID_HANDLE_VALUE) CloseHandle(h_nul);
    if (!ok) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=download platform_error=%lu",
                (unsigned long)last_err);
        CloseHandle(out_read);
        free(dir);
        if (err_buf && err_cap) {
            if (last_err == ERROR_FILE_NOT_FOUND || last_err == ERROR_PATH_NOT_FOUND) {
                snprintf(err_buf, err_cap,
                         "Failed to launch yt-dlp (install yt-dlp or set ytdlp_path in tuitube.json)");
            } else {
                snprintf(err_buf, err_cap, "Failed to launch yt-dlp (error %lu)",
                         (unsigned long)last_err);
            }
        }
        return false;
    }
    CloseHandle(pi.hThread);

    g_dl_slots[slot].proc_handle = pi.hProcess;
    g_dl_slots[slot].exit_code = 0;
    g_dl_slots[slot].done = 0;
    snprintf(g_dl_slots[slot].video_id, sizeof(g_dl_slots[slot].video_id), "%s", video->id);
    snprintf(g_dl_slots[slot].title, sizeof(g_dl_slots[slot].title), "%s", title);
    snprintf(g_dl_slots[slot].dir, sizeof(g_dl_slots[slot].dir), "%s", dir);
    g_dl_slots[slot].file_path[0] = '\0';
    g_dl_slots[slot].out_read = out_read;
    g_dl_slots[slot].progress = -1.0;
    g_dl_slots[slot].line_len = 0;
    g_dl_slots[slot].active = 1;

    free(dir);
    TT_DIAG("INFO", "player", "launch.complete", "type=download result=started");
    return true;
#else
    int err_pipe[2];
    if (!make_cloexec_pipe(err_pipe)) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=download reason=pipe platform_error=%d", errno);
        free(resolved_ytdlp);
        free(resolved_ffmpeg);
        free(ffmpeg_dir);
        free(dir);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Failed to create pipe");
        return false;
    }

    int out_pipe[2];
    if (!make_cloexec_pipe(out_pipe)) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=download reason=output_pipe platform_error=%d", errno);
        close(err_pipe[0]);
        close(err_pipe[1]);
        free(resolved_ytdlp);
        free(resolved_ffmpeg);
        free(ffmpeg_dir);
        free(dir);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Failed to create output pipe");
        return false;
    }

    if (!tt_child_wait_begin()) {
        TT_DIAG("ERROR", "player", "launch.failed", "type=download reason=child_limit");
        close(err_pipe[0]);
        close(err_pipe[1]);
        close(out_pipe[0]);
        close(out_pipe[1]);
        free(resolved_ytdlp);
        free(resolved_ffmpeg);
        free(ffmpeg_dir);
        free(dir);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Child ownership limit reached");
        return false;
    }

    sigset_t blk, oldmask;
    sigemptyset(&blk);
    sigaddset(&blk, SIGCHLD);
    bool masked = sigprocmask(SIG_BLOCK, &blk, &oldmask) == 0;

    pid_t pid = fork();
    if (pid < 0) {
        int saved = errno;
        TT_DIAG("ERROR", "player", "launch.failed", "type=download platform_error=%d", saved);
        tt_child_wait_end();
        if (masked) sigprocmask(SIG_SETMASK, &oldmask, NULL);
        close(err_pipe[0]);
        close(err_pipe[1]);
        close(out_pipe[0]);
        close(out_pipe[1]);
        free(resolved_ytdlp);
        free(resolved_ffmpeg);
        free(ffmpeg_dir);
        free(dir);
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Failed to launch yt-dlp: %s", strerror(saved));
        }
        return false;
    }

    if (pid == 0) {
        if (masked) sigprocmask(SIG_SETMASK, &oldmask, NULL);
        setsid();
        close(err_pipe[0]);
        close(out_pipe[0]);

        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(out_pipe[1], STDERR_FILENO);
        close(out_pipe[1]);

        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            if (devnull > STDIN_FILENO) close(devnull);
        }

        setenv("PYTHONUNBUFFERED", "1", 1);

        const char *ytdlp_exe = (resolved_ytdlp && resolved_ytdlp[0]) ? resolved_ytdlp : "yt-dlp";
        char *argv[24];
        int argc = 0;
        argv[argc++] = (char *)ytdlp_exe;
        argv[argc++] = "--no-playlist";
        argv[argc++] = "--no-simulate";
        argv[argc++] = "--progress";
        argv[argc++] = "--newline";
        argv[argc++] = "--progress-template";
        argv[argc++] = "download:TT_DL:%(progress.downloaded_bytes)s:%(progress.total_bytes)s:%(progress.total_bytes_estimate)s:%(progress._percent_str)s";
        argv[argc++] = "--print";
        argv[argc++] = "after_move:TT_FILE:%(filepath)s";
        if (ffmpeg_dir) {
            argv[argc++] = "--ffmpeg-location";
            argv[argc++] = ffmpeg_dir;
        }
        argv[argc++] = "-f";
        argv[argc++] = ytdl_fmt;
        argv[argc++] = "-P";
        argv[argc++] = dir;
        argv[argc++] = "-o";
        argv[argc++] = "%(title).200B [%(id)s].%(ext)s";
        argv[argc++] = "--";
        argv[argc++] = url;
        argv[argc] = NULL;
        execvp(ytdlp_exe, argv);

        int err_no = errno;
        ssize_t wr = write(err_pipe[1], &err_no, sizeof(err_no));
        (void)wr;
        _exit(127);
    }

    close(err_pipe[1]);
    close(out_pipe[1]);
    free(resolved_ytdlp);
    free(resolved_ffmpeg);
    free(ffmpeg_dir);
    int child_errno = 0;
    ssize_t n = read(err_pipe[0], &child_errno, sizeof(child_errno));
    close(err_pipe[0]);

    if (n > 0) {
        waitpid(pid, NULL, 0);
        TT_DIAG("ERROR", "player", "launch.failed", "type=download platform_error=%d", child_errno);
        close(out_pipe[0]);
        memset(&g_dl_slots[slot], 0, sizeof(g_dl_slots[slot]));
        g_dl_slots[slot].out_fd = -1;
        g_dl_slots[slot].progress = -1.0;
        tt_child_wait_end();
        if (masked) sigprocmask(SIG_SETMASK, &oldmask, NULL);
        free(dir);
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap,
                     "Failed to launch yt-dlp (install yt-dlp or set ytdlp_path in tuitube.json)");
        }
        return false;
    }

    int fl = fcntl(out_pipe[0], F_GETFL, 0);
    if (fl >= 0) fcntl(out_pipe[0], F_SETFL, fl | O_NONBLOCK);

    g_dl_slots[slot].pid = (sig_atomic_t)pid;
    g_dl_slots[slot].exit_status = 0;
    g_dl_slots[slot].done = 0;
    snprintf(g_dl_slots[slot].video_id, sizeof(g_dl_slots[slot].video_id), "%s", video->id);
    snprintf(g_dl_slots[slot].title, sizeof(g_dl_slots[slot].title), "%s", title);
    snprintf(g_dl_slots[slot].dir, sizeof(g_dl_slots[slot].dir), "%s", dir);
    g_dl_slots[slot].file_path[0] = '\0';
    g_dl_slots[slot].out_fd = out_pipe[0];
    g_dl_slots[slot].progress = -1.0;
    g_dl_slots[slot].line_len = 0;
    g_dl_slots[slot].active = 1;
    tt_child_wait_end();
    if (masked) sigprocmask(SIG_SETMASK, &oldmask, NULL);

    free(dir);
    TT_DIAG("INFO", "player", "launch.complete", "type=download result=started");
    return true;
#endif
}

bool player_poll_download_event(DownloadEvent *out_ev) {
    if (!out_ev) return false;
#ifdef _WIN32
    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
        if (g_dl_slots[i].active == 1 && g_dl_slots[i].done == 0 &&
            g_dl_slots[i].proc_handle != NULL) {
            if (WaitForSingleObject(g_dl_slots[i].proc_handle, 0) == WAIT_OBJECT_0) {
                DWORD ec = 1;
                GetExitCodeProcess(g_dl_slots[i].proc_handle, &ec);
                CloseHandle(g_dl_slots[i].proc_handle);
                g_dl_slots[i].proc_handle = NULL;
                g_dl_slots[i].exit_code = ec;
                g_dl_slots[i].done = 1;
            }
        }
    }

    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
        if (g_dl_slots[i].active == 1 && g_dl_slots[i].done == 1) {
            drain_slot_stdout(&g_dl_slots[i]);
            if (g_dl_slots[i].out_read != NULL) {
                CloseHandle(g_dl_slots[i].out_read);
                g_dl_slots[i].out_read = NULL;
            }
            DWORD ec = g_dl_slots[i].exit_code;
            memset(out_ev, 0, sizeof(*out_ev));
            snprintf(out_ev->video_id, sizeof(out_ev->video_id), "%s", g_dl_slots[i].video_id);
            snprintf(out_ev->title, sizeof(out_ev->title), "%s", g_dl_slots[i].title);
            snprintf(out_ev->saved_path, sizeof(out_ev->saved_path), "%s",
                     g_dl_slots[i].file_path[0] ? g_dl_slots[i].file_path : g_dl_slots[i].dir);
            g_dl_slots[i].active = 0;
            g_dl_slots[i].done = 0;
            g_dl_slots[i].proc_handle = NULL;
            g_dl_slots[i].exit_code = 0;
            g_dl_slots[i].dir[0] = '\0';
            g_dl_slots[i].file_path[0] = '\0';
            g_dl_slots[i].progress = -1.0;
            g_dl_slots[i].line_len = 0;

            out_ev->ok = (ec == 0);
            out_ev->exit_code = (int)ec;
            TT_DIAG(ec == 0 ? "INFO" : "WARN", "player", "process.exit",
                    "type=download exit_status=%lu", (unsigned long)ec);
            return true;
        }
    }
    return false;
#else
    if (!tt_child_wait_begin()) return false;
    sigset_t blk, oldmask;
    sigemptyset(&blk);
    sigaddset(&blk, SIGCHLD);
    bool masked = sigprocmask(SIG_BLOCK, &blk, &oldmask) == 0;

    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
        if (g_dl_slots[i].active == 1 && g_dl_slots[i].done == 0 && g_dl_slots[i].pid > 0) {
            int wstatus = 0;
            pid_t wp = waitpid((pid_t)g_dl_slots[i].pid, &wstatus, WNOHANG);
            if (wp == (pid_t)g_dl_slots[i].pid) {
                g_dl_slots[i].exit_status = (sig_atomic_t)wstatus;
                g_dl_slots[i].done = 1;
            } else if (wp < 0 && errno == ECHILD) {
                g_dl_slots[i].exit_status = 1 << 8; /* Status lost: fail closed. */
                g_dl_slots[i].done = 1;
            }
        }
    }

    for (int i = 0; i < MAX_ACTIVE_DOWNLOADS; i++) {
        if (g_dl_slots[i].active == 1 && g_dl_slots[i].done == 1) {
            drain_slot_stdout(&g_dl_slots[i]);
            if (g_dl_slots[i].out_fd >= 0) {
                close(g_dl_slots[i].out_fd);
                g_dl_slots[i].out_fd = -1;
            }
            int st = (int)g_dl_slots[i].exit_status;
            memset(out_ev, 0, sizeof(*out_ev));
            snprintf(out_ev->video_id, sizeof(out_ev->video_id), "%s", g_dl_slots[i].video_id);
            snprintf(out_ev->title, sizeof(out_ev->title), "%s", g_dl_slots[i].title);
            snprintf(out_ev->saved_path, sizeof(out_ev->saved_path), "%s",
                     g_dl_slots[i].file_path[0] ? g_dl_slots[i].file_path : g_dl_slots[i].dir);
            g_dl_slots[i].active = 0;
            g_dl_slots[i].done = 0;
            g_dl_slots[i].pid = 0;
            g_dl_slots[i].exit_status = 0;
            g_dl_slots[i].dir[0] = '\0';
            g_dl_slots[i].file_path[0] = '\0';
            g_dl_slots[i].progress = -1.0;
            g_dl_slots[i].line_len = 0;
            tt_child_wait_end();
            if (masked) sigprocmask(SIG_SETMASK, &oldmask, NULL);

            out_ev->ok = WIFEXITED(st) && WEXITSTATUS(st) == 0;
            out_ev->exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#ifdef TT_DIAGNOSTICS
            if (WIFEXITED(st)) {
                TT_DIAG(out_ev->ok ? "INFO" : "WARN", "player", "process.exit",
                        "type=download exit_status=%d", WEXITSTATUS(st));
            } else {
                TT_DIAG("WARN", "player", "process.exit", "type=download signal=%d",
                        WIFSIGNALED(st) ? WTERMSIG(st) : 0);
            }
#endif
            return true;
        }
    }

    tt_child_wait_end();
    if (masked) sigprocmask(SIG_SETMASK, &oldmask, NULL);
    return false;
#endif
}

bool player_copy_wl_copy(const char *text) {
    if (!text) return false;
#ifdef _WIN32
    wchar_t *w = tt_utf8_to_wide(text);
    if (!w) return false;
    if (!OpenClipboard(NULL)) {
        free(w);
        return false;
    }
    EmptyClipboard();
    size_t bytes = (wcslen(w) + 1u) * sizeof(wchar_t);
    HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hmem) {
        CloseClipboard();
        free(w);
        return false;
    }
    void *dst = GlobalLock(hmem);
    if (!dst) {
        GlobalFree(hmem);
        CloseClipboard();
        free(w);
        return false;
    }
    memcpy(dst, w, bytes);
    GlobalUnlock(hmem);
    free(w);
    if (!SetClipboardData(CF_UNICODETEXT, hmem)) {
        GlobalFree(hmem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
#else
    int pfd[2];
    if (!make_cloexec_pipe(pfd)) return false;

    if (!tt_child_wait_begin()) {
        close(pfd[0]);
        close(pfd[1]);
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        tt_child_wait_end();
        close(pfd[0]);
        close(pfd[1]);
        return false;
    }

    if (pid == 0) {
        setsid();
        close(pfd[1]);
        if (dup2(pfd[0], STDIN_FILENO) < 0) _exit(127);
        if (pfd[0] != STDIN_FILENO) close(pfd[0]);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) close(devnull);
        }
        char *argv[] = {"wl-copy", NULL};
        execvp("wl-copy", argv);
        _exit(127);
    }

    close(pfd[0]);
    sigset_t blocked, previous, pending;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGPIPE);
    if (pthread_sigmask(SIG_BLOCK, &blocked, &previous) != 0) {
        close(pfd[1]);
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
        tt_child_wait_end();
        return false;
    }
    sigpending(&pending);
    bool was_pending = sigismember(&pending, SIGPIPE) == 1;
    size_t len = strlen(text), off = 0;
    bool broken = false;
    while (off < len) {
        ssize_t w = write(pfd[1], text + off, len - off);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { broken = errno == EPIPE; break; }
        off += (size_t)w;
    }
    close(pfd[1]);
    if (broken && !was_pending) {
        struct timespec zero = {0};
        while (sigtimedwait(&blocked, NULL, &zero) < 0 && errno == EINTR) {}
    }
    pthread_sigmask(SIG_SETMASK, &previous, NULL);
    int status = 0;
    pid_t waited;
    do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    tt_child_wait_end();
    return off == len && waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

static bool sponsor_command_matches(const char *command, const char *expected) {
    while (*expected) {
        while (*command == ' ' || *command == '\t') command++;
        size_t token = strcspn(expected, " ");
        if (strncmp(command, expected, token) != 0) return false;
        command += token;
        if (*command && *command != ' ' && *command != '\t') return false;
        expected += token;
        if (*expected) expected++;
    }
    return command[strspn(command, " \t")] == '\0';
}

const char *player_sponsor_binding(const PlayerBinding *rows, size_t count,
                                  const char *client, const char *configured) {
    char direct[128];
    snprintf(direct, sizeof(direct), "script-message-to %s " TT_SPONSOR_SKIP, client);
    const char *configured_key = configured;
    for (size_t i = 0; i < count; i++) {
        if (rows[i].key && rows[i].command && sponsor_command_matches(rows[i].command, direct)) {
            configured_key = rows[i].key;
            break;
        }
    }
    const PlayerBinding *preferred = NULL;
    for (size_t i = 0; i < count; i++) {
        const PlayerBinding *candidate = &rows[i];
        if (!candidate->key || !candidate->command || candidate->priority < 0) continue;
        bool explicit = sponsor_command_matches(candidate->command, "script-message " TT_SPONSOR_SKIP);
        if (!explicit && !sponsor_command_matches(candidate->command, direct)) continue;
        bool active = true;
        for (size_t j = 0; j < count; j++) {
            const PlayerBinding *other = &rows[j];
            if (i == j || !other->key || !other->command || other->priority < 0 ||
                strcmp(candidate->key, other->key) != 0) continue;
            if ((candidate->weak && !other->weak) ||
                (candidate->weak == other->weak &&
                 (other->priority > candidate->priority ||
                  (other->priority == candidate->priority &&
                   strcmp(candidate->command, other->command) != 0)))) {
                active = false;
                break;
            }
        }
        if (!active) continue;
        bool preferred_explicit = preferred &&
            sponsor_command_matches(preferred->command, "script-message " TT_SPONSOR_SKIP);
        if (!preferred || (explicit && !preferred_explicit) ||
            (explicit == preferred_explicit && strcmp(preferred->key, configured_key) != 0 &&
             (strcmp(candidate->key, configured_key) == 0 || strcmp(candidate->key, preferred->key) < 0)))
            preferred = candidate;
    }
    return preferred ? preferred->key : NULL;
}

void player_sponsor_seek_arg(double end, char out[64]) {
    g_ascii_dtostr(out, 64, end);
}

enum {
    OBS_OWNER = 1, OBS_PATH, OBS_KEEP, OBS_ENTRY, OBS_EOF, OBS_COUNT,
    OBS_LOOP_FILE, OBS_LOOP_PLAYLIST, OBS_LOADED, OBS_KEEP_SET, OBS_LOAD, OBS_RESUME,
    OBS_DURATION, OBS_PAUSE, OBS_SEEKING, OBS_SEEKABLE, OBS_CLIENT, OBS_VERSION,
    OBS_LOGS, OBS_SHOW, OBS_REPLAY, OBS_RECHECK,
    OBS_SPONSOR_FIRST_REQUEST = 100,
};

static bool http_status(const char *text, int code) {
    for (const char *p = text; (p = tt_strcasestr(p, "http ")); ) {
        p += 5;
        if (!g_ascii_strncasecmp(p, "error ", 6)) p += 6;
        if (!g_ascii_isdigit(p[0]) || !g_ascii_isdigit(p[1]) || !g_ascii_isdigit(p[2]) ||
            g_ascii_isdigit(p[3])) continue;
        int status = (p[0]-'0')*100 + (p[1]-'0')*10 + p[2]-'0';
        if (code == status || (code == 500 && status >= 500 && status < 600)) return true;
    }
    return false;
}

PlayerFailure player_classify(PlayerFailure prior, const char *prefix, const char *level,
                              const char *text) {
    if (!prefix || strcmp(prefix, "ytdl_hook") || !level || strcmp(level, "error") || !text ||
        prior == PLAYER_LIMIT) return prior;
    size_t n = 0;
    while (n < 8192 && text[n]) ++n;
    if (n == 8192) return prior;
    PlayerFailure reason = PLAYER_UNKNOWN;
    if (http_status(text, 429) || tt_strcasestr(text, "too many requests") ||
        tt_strcasestr(text, "rate limit") || tt_strcasestr(text, "rate-limit")) return PLAYER_LIMIT;
    if (tt_strcasestr(text, "youtube-dl failed: not found or not enough permissions")) reason = PLAYER_EXTRACTOR;
    else if (tt_strcasestr(text, "private video") || tt_strcasestr(text, "video is private")) reason = PLAYER_PRIVATE;
    else if (tt_strcasestr(text, "confirm you're not a bot") || tt_strcasestr(text, "confirm you’re not a bot")) reason = PLAYER_VERIFY;
    else if (tt_strcasestr(text, "sign in to") || tt_strcasestr(text, "sign in required") ||
             tt_strcasestr(text, "login required") || tt_strcasestr(text, "sign-in required") ||
             tt_strcasestr(text, "must sign in")) reason = PLAYER_LOGIN;
    else if (tt_strcasestr(text, "video unavailable") || tt_strcasestr(text, "video has been removed") ||
             tt_strcasestr(text, "video was removed")) reason = PLAYER_UNAVAILABLE;
    else if (http_status(text, 500) || tt_strcasestr(text, "connection timed out") ||
             tt_strcasestr(text, "connection timeout") || tt_strcasestr(text, "connection reset by peer"))
        reason = PLAYER_TRANSIENT;
    /* Enum order preserves stronger evidence across split diagnostics. */
    return reason > prior ? reason : prior;
}

const char *player_feedback_text(const PlayerFeedback *f) {
    if (f->phase == FEEDBACK_WAIT && f->cause == PLAYER_VERIFY)
        return "YouTube verification failed. Retrying…";
    if (f->phase == FEEDBACK_WAIT || f->phase == FEEDBACK_REPLAY ||
        (f->phase == FEEDBACK_PENDING && f->spent)) return "Retrying…";
    if (f->phase == FEEDBACK_PENDING) return "Loading video…";
    switch (f->cause) {
        case PLAYER_LIMIT: return "Too many requests. Try again later.";
        case PLAYER_VERIFY: return "YouTube requires verification.";
        case PLAYER_LOGIN: return "Sign in required.";
        case PLAYER_PRIVATE: return "This video is private.";
        case PLAYER_UNAVAILABLE: return "Video unavailable.";
        case PLAYER_EXTRACTOR: return "Check your yt-dlp installation.";
        default: return "Couldn’t load video. Try again.";
    }
}

bool player_feedback_listening(const PlayerFeedback *f) {
    return f && (f->phase == FEEDBACK_PENDING || f->phase == FEEDBACK_REPLAY ||
                 f->phase == FEEDBACK_WAIT || f->phase == FEEDBACK_ERROR);
}

void player_feedback_cancel(PlayerFeedback *f) {
    f->phase = FEEDBACK_CANCELLED;
    f->cause = PLAYER_UNKNOWN;
    f->retry_at = f->refresh = 0;
    f->started = f->validated = false;
}

void player_feedback_start(PlayerFeedback *f, long long entry, uint64_t now) {
    if (!f || f->phase == FEEDBACK_OFF || entry <= 0) return;
    if (f->phase == FEEDBACK_REPLAY && entry == f->entry) {
        f->phase = FEEDBACK_PENDING;
    } else if (f->retained_ids && entry != f->entry) {
        size_t i = 0;
        while (i < *f->retained_count && f->retained_ids[i] != entry) ++i;
        if (i == *f->retained_count) {
            player_feedback_cancel(f);
            return;
        }
        *f = (PlayerFeedback){.phase=FEEDBACK_PENDING, .entry=entry, .began=now,
                              .retained_ids=f->retained_ids, .retained_count=f->retained_count};
    } else if (f->phase != FEEDBACK_PENDING || (f->entry && f->entry != entry) || entry == f->previous) {
        if (entry != f->previous && (f->started || f->phase != FEEDBACK_PENDING))
            player_feedback_cancel(f);
        return;
    }
    f->entry = entry;
    f->started = true;
}

void player_feedback_end(PlayerFeedback *f, long long entry, bool error, uint64_t now) {
    if (!f || entry <= 0 || f->entry != entry || (error && f->phase == FEEDBACK_REPLAY)) return;
    if (!error) player_feedback_cancel(f);
    else if (f->phase == FEEDBACK_PENDING) {
        f->phase = FEEDBACK_ERROR;
        f->failed = now;
    }
}

void player_feedback_loaded(PlayerFeedback *f) {
    if (f && f->started && player_feedback_listening(f)) {
        f->phase = FEEDBACK_LOADED;
        f->cause = PLAYER_UNKNOWN;
        f->retry_at = f->refresh = 0;
    }
}

void player_feedback_log(PlayerFeedback *f, const char *prefix, const char *level, const char *text) {
    if (!player_feedback_listening(f) || !f->started) return;
    PlayerFailure cause = player_classify(f->cause, prefix, level, text);
    if (f->phase == FEEDBACK_PENDING || cause == PLAYER_LIMIT) f->cause = cause;
}

struct PlayerObserver {
    PlayerFeedback *feedback;
    bool listening;
    bool replay_verified;
    PlayerTarget target;
    ReuseIpc ipc;
    uint64_t deadline;
    bool connected;
    bool owned;
    bool sampling;
    bool sponsor;
    bool discard_line;
    bool invalid_sample;
    bool skip_requested;
    bool prompt_pending;
    bool seek_pending;
    bool seek_succeeded;
    bool section_active;
    long long section_entry;
    int sponsor_request;
    int binding_request;
    int chapter_request;
    const SponsorSegments *chapter_segments;
    double chapter_duration;
    long long chapter_entry;
    int chapter_guard_request;
    char *chapter_command;
    int seek_request;
    uint64_t prompt_deadline;
    uint64_t seek_deadline;
    char client[48];
    char section[80];
    char key[48];
    PlayerPlayback sample;
    bool version_known, version_supported;
    bool queue_pending;
    int queue_result, queue_request;
    bool queue_guard;
    long long queue_current;
    char queue_command[8192];
    uint64_t queue_deadline;
    char output[8192];
    size_t output_len;
    size_t sent;
#ifdef _WIN32
    OVERLAPPED write_op;
    OVERLAPPED read_op;
    char read_buf[4096];
    bool writing;
    bool reading;
#endif
};

bool player_queue_version_supported(const char *version) {
    if (!version || strncmp(version, "mpv ", 4)) return false;
    const char *p = version + 4;
    if (*p == 'v') ++p;
    unsigned parts[3] = {0};
    for (int i = 0; i < 3; ++i) {
        if (!g_ascii_isdigit(*p)) return false;
        do {
            unsigned digit = (unsigned)(*p++ - '0');
            if (parts[i] > (UINT_MAX - digit) / 10) return false;
            parts[i] = parts[i] * 10 + digit;
        } while (g_ascii_isdigit(*p));
        if (i < 2 && *p++ != '.') return false;
    }
    if (*p && *p != '-' && *p != '+' && *p != ' ') return false;
    if (*p && !g_ascii_isalnum(p[1])) return false;
    char *suffix = g_ascii_strdown(p, -1);
    if (!suffix) return false;
    bool release = !strstr(suffix, "rc") && !strstr(suffix, "dev") &&
        !strstr(suffix, "alpha") && !strstr(suffix, "beta") &&
        !strstr(suffix, "pre") && !strstr(suffix, "git") &&
        !strstr(suffix, "nightly") && !strstr(suffix, "snapshot");
    g_free(suffix);
    return release && (parts[0] > 0 || parts[1] >= 42);
}

uint64_t player_clock_ms(void) {
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
#endif
}

bool player_child_running(long long child_pid) {
#ifdef _WIN32
    (void)child_pid;
    return false;
#else
    int status;
    if (child_pid <= 0) return false;
    pid_t result = waitpid((pid_t)child_pid, &status, WNOHANG);
#ifdef TT_DIAGNOSTICS
    if (result == (pid_t)child_pid) {
        if (WIFEXITED(status)) {
            TT_DIAG(WEXITSTATUS(status) == 0 ? "INFO" : "WARN", "player", "process.exit",
                    "type=player exit_status=%d", WEXITSTATUS(status));
        } else {
            TT_DIAG("WARN", "player", "process.exit", "type=player signal=%d",
                    WIFSIGNALED(status) ? WTERMSIG(status) : 0);
        }
    }
#endif
    return result == 0 || (result < 0 && errno == EINTR);
#endif
}

bool player_target_count_load(PlayerTarget *target, const TuiTubeConfig *cfg) {
    if (!target->reusable) return true;
    PlayerReuseState st;
    if (!reuse_state_load(cfg, &st) || strcmp(st.endpoint, target->endpoint) != 0 ||
        strcmp(st.marker, target->marker) != 0 || st.load_count >= TT_REUSE_MAX_LOADS)
        return false;
    target->load_count = ++st.load_count;
    return reuse_state_save(cfg, &st);
}

PlayerObserver *player_observer_create(const PlayerTarget *target) {
    if (!reuse_endpoint_valid(target->endpoint) || !player_reuse_token_valid(target->marker))
        return NULL;
    PlayerObserver *observer = calloc(1, sizeof(*observer));
    if (!observer) return NULL;
    observer->target = *target;
    observer->deadline = player_clock_ms() + 2500;
    return observer;
}

void player_observer_destroy(PlayerObserver *observer) {
    if (!observer) return;
    if (observer->connected) {
        player_observer_sponsor_clear(observer);
#ifdef _WIN32
        if (observer->writing) {
            DWORD done;
            CancelIoEx(observer->ipc.pipe, &observer->write_op);
            GetOverlappedResult(observer->ipc.pipe, &observer->write_op, &done, TRUE);
        }
        if (observer->reading) {
            DWORD done;
            CancelIoEx(observer->ipc.pipe, &observer->read_op);
            GetOverlappedResult(observer->ipc.pipe, &observer->read_op, &done, TRUE);
        }
#endif
        reuse_ipc_close(&observer->ipc);
    }
    free(observer->chapter_command);
    free(observer);
}

/* Returns zero when the stream would block. Buffer storage stays valid until
   any outstanding Windows I/O completes. */
static int observer_flush(PlayerObserver *obs) {
    if (obs->sent == obs->output_len) {
        obs->sent = obs->output_len = 0;
        return 1;
    }
    size_t left = obs->output_len - obs->sent;
#ifdef _WIN32
    DWORD sent;
    if (obs->writing) {
        if (!GetOverlappedResult(obs->ipc.pipe, &obs->write_op, &sent, FALSE))
            return GetLastError() == ERROR_IO_INCOMPLETE ? 0 : -1;
        obs->writing = false;
    } else if (!WriteFile(obs->ipc.pipe, obs->output + obs->sent, (DWORD)left, &sent,
                          &obs->write_op)) {
        if (GetLastError() != ERROR_IO_PENDING) return -1;
        obs->writing = true;
        return 0;
    }
#else
    ssize_t sent = send(obs->ipc.fd, obs->output + obs->sent, left, MSG_NOSIGNAL);
    if (sent < 0) return errno == EAGAIN || errno == EINTR ? 0 : -1;
#endif
    obs->sent += (size_t)sent;
    if (obs->sent != obs->output_len) return 0;
    obs->sent = obs->output_len = 0;
    return 1;
}

static int observer_read(PlayerObserver *obs) {
    ReuseIpc *ipc = &obs->ipc;
    size_t cap = sizeof(ipc->buf) - ipc->len;
    if (!cap) return -1;
#ifdef _WIN32
    DWORD got;
    if (obs->reading) {
        if (!GetOverlappedResult(ipc->pipe, &obs->read_op, &got, FALSE))
            return GetLastError() == ERROR_IO_INCOMPLETE ? 0 : -1;
        obs->reading = false;
    } else {
        DWORD available;
        if (!PeekNamedPipe(ipc->pipe, NULL, 0, NULL, &available, NULL)) return -1;
        if (!available) return 0;
        if (available > cap) available = (DWORD)cap;
        if (available > sizeof(obs->read_buf)) available = sizeof(obs->read_buf);
        if (!ReadFile(ipc->pipe, obs->read_buf, available, &got, &obs->read_op)) {
            if (GetLastError() != ERROR_IO_PENDING) return -1;
            obs->reading = true;
            return 0;
        }
    }
    memcpy(ipc->buf + ipc->len, obs->read_buf, got);
#else
    ssize_t got = recv(ipc->fd, ipc->buf + ipc->len, cap, 0);
    if (got < 0) return errno == EAGAIN || errno == EINTR ? 0 : -1;
#endif
    ipc->len += (size_t)got;
    return got > 0 ? 1 : -1;
}

static bool observer_queue(PlayerObserver *obs, const char *line) {
    size_t len = strlen(line);
    if (len + 1 > sizeof(obs->output) - obs->output_len) return false;
    memcpy(obs->output + obs->output_len, line, len);
    obs->output_len += len;
    obs->output[obs->output_len++] = '\n';
    return true;
}

static bool observer_command(PlayerObserver *obs, int id, const char *const args[]) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return false;
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_val *command = yyjson_mut_obj_add_arr(doc, root, "command");
    bool ok = command && yyjson_mut_obj_add_int(doc, root, "request_id", id);
    for (size_t i = 0; ok && args[i]; i++)
        ok = yyjson_mut_arr_add_str(doc, command, args[i]);
    char *line = ok ? yyjson_mut_write(doc, 0, NULL) : NULL;
    ok = line && observer_queue(obs, line);
    free(line);
    yyjson_mut_doc_free(doc);
    return ok;
}

void player_observer_feedback(PlayerObserver *obs, PlayerFeedback *f) {
    obs->feedback = f;
    bool listen = player_feedback_listening(f);
    if (!obs->owned || listen == obs->listening) return;
    if (observer_command(obs, OBS_LOGS, (const char *[]){"request_log_messages", listen ? "error" : "no", NULL})) {
        obs->listening = listen;
        observer_flush(obs);
    }
}

bool player_observer_show(PlayerObserver *obs, const char *text, const char *duration) {
    return obs->owned && obs->connected &&
        observer_command(obs, OBS_SHOW, (const char *[]){"show-text", text, duration, NULL}) &&
        observer_flush(obs) >= 0;
}

bool player_observer_flushed(PlayerObserver *obs) {
    return obs->output_len == 0;
}

bool player_observer_replay(PlayerObserver *obs, size_t index, long long entry, const char *url) {
    /* Called only on completion of this tick's playlist sample. Never queue
       a replay behind an outstanding mutation or partially sent command. */
    const PlayerPlayback *s = &obs->sample;
    if (!obs->owned || !obs->connected || !obs->replay_verified || obs->sampling || obs->invalid_sample || obs->queue_pending ||
        obs->output_len || !s->queue_valid || index >= s->queue_count || entry <= 0 ||
        s->loaded || (s->selected && s->selected != entry) ||
        (s->entry && s->entry != entry) || s->queue[index].id != entry || strcmp(s->queue[index].url, url))
        return false;
    obs->replay_verified = false;
    char number[32];
    snprintf(number, sizeof(number), "%zu", index);
    return observer_command(obs, OBS_REPLAY, (const char *[]){"playlist-play-index", number, NULL}) &&
           observer_flush(obs) >= 0;
}

static void observer_prompt(PlayerObserver *obs, yyjson_val *data) {
    if (!obs->prompt_pending) return;
    obs->prompt_pending = false;
    size_t count = yyjson_arr_size(data), i, max;
    PlayerBinding *rows = count ? calloc(count, sizeof(*rows)) : NULL;
    yyjson_val *row;
    if (rows) yyjson_arr_foreach(data, i, max, row) {
        yyjson_val *priority = yyjson_obj_get(row, "priority");
        rows[i] = (PlayerBinding){
            yyjson_get_str(yyjson_obj_get(row, "key")),
            yyjson_get_str(yyjson_obj_get(row, "cmd")),
            yyjson_is_int(priority) ? yyjson_get_sint(priority) : -1,
            yyjson_get_bool(yyjson_obj_get(row, "is_weak"))
        };
    }
    if (obs->section_active && !obs->invalid_sample) {
        const char *key = rows ? player_sponsor_binding(rows, count, obs->client, obs->key) : NULL;
        char label[128] = "Sponsor segment";
        if (key && strlen(key) < 64) snprintf(label, sizeof(label), "Sponsor · %s to skip", key);
        observer_command(obs, 0, (const char *[]){"show-text", label, "3000", NULL});
    }
    free(rows);
}

void player_observer_sponsor_enable(PlayerObserver *obs) {
    if (!obs || obs->sponsor) return;
    obs->sponsor = true;
    observer_command(obs, OBS_CLIENT, (const char *[]){"client_name", NULL});
    observer_queue(obs, "{\"command\":[\"enable_event\",\"client-message\"]}");
}

static int observer_sponsor_request(PlayerObserver *obs) {
    if (obs->sponsor_request < OBS_SPONSOR_FIRST_REQUEST || obs->sponsor_request == INT_MAX)
        obs->sponsor_request = OBS_SPONSOR_FIRST_REQUEST;
    else
        obs->sponsor_request++;
    return obs->sponsor_request;
}

void player_observer_sponsor_markers(PlayerObserver *obs, const SponsorSegments *segments,
                                     double duration) {
    obs->chapter_segments = NULL;
    free(obs->chapter_command);
    obs->chapter_command = NULL;
    if (!obs->owned || !segments) return;
    obs->chapter_entry = obs->sample.entry;
    obs->chapter_request = observer_sponsor_request(obs);
    if (observer_command(obs, obs->chapter_request, (const char *[]){"get_property", "chapter-list", NULL})) {
        obs->chapter_segments = segments;
        obs->chapter_duration = duration;
    }
}

static void observer_chapter_reply(PlayerObserver *obs, yyjson_val *data) {
    const SponsorSegments *segments = obs->chapter_segments;
    obs->chapter_segments = NULL;
    if (!segments || obs->invalid_sample || !yyjson_is_arr(data)) return;
    size_t count = yyjson_arr_size(data), i, max;
    if (count > 2048) return;
    SponsorChapter *chapters = count ? calloc(count, sizeof(*chapters)) : NULL;
    if (count && !chapters) return;
    yyjson_val *row;
    yyjson_arr_foreach(data, i, max, row) {
        yyjson_val *time = yyjson_obj_get(row, "time");
        chapters[i] = (SponsorChapter){
            yyjson_is_num(time) ? yyjson_get_num(time) : NAN,
            yyjson_get_str(yyjson_obj_get(row, "title"))
        };
    }
    size_t merged_count;
    SponsorChapter *merged = sponsorblock_merge_chapters(segments, obs->chapter_duration,
                                                          chapters, count, &merged_count);
    yyjson_mut_doc *doc = merged ? yyjson_mut_doc_new(NULL) : NULL;
    if (doc) {
        yyjson_mut_val *root = yyjson_mut_obj(doc);
        yyjson_mut_doc_set_root(doc, root);
        yyjson_mut_val *command = yyjson_mut_obj_add_arr(doc, root, "command");
        bool ok = command && yyjson_mut_arr_add_str(doc, command, "set_property") &&
            yyjson_mut_arr_add_str(doc, command, "chapter-list");
        yyjson_mut_val *list = ok ? yyjson_mut_arr_add_arr(doc, command) : NULL;
        ok = list != NULL;
        for (size_t j = 0; ok && j < merged_count; j++) {
            yyjson_mut_val *map = yyjson_mut_arr_add_obj(doc, list);
            ok = map && yyjson_mut_obj_add_real(doc, map, "time", merged[j].time) &&
                (!merged[j].title || yyjson_mut_obj_add_str(doc, map, "title", merged[j].title));
        }
        char *encoded = ok ? yyjson_mut_write(doc, 0, NULL) : NULL;
        if (encoded) {
            obs->chapter_guard_request = observer_sponsor_request(obs);
            if (observer_command(obs, obs->chapter_guard_request,
                                 (const char *[]){"get_property", "playlist", NULL})) {
                obs->chapter_command = encoded;
                encoded = NULL;
            }
        }
        free(encoded);
        yyjson_mut_doc_free(doc);
    }
    sponsorblock_chapters_destroy(merged);
    free(chapters);
}

bool player_observer_sponsor_prompt(PlayerObserver *obs, const char *key) {
    if (!obs->owned || !obs->client[0] || obs->prompt_pending) return false;
    char binding[160];
    snprintf(binding, sizeof(binding), "%s script-message-to %s " TT_SPONSOR_SKIP,
             key, obs->client);
    snprintf(obs->key, sizeof(obs->key), "%s", key);
    obs->section_active = true;
    obs->section_entry = obs->sample.entry;
    obs->prompt_pending = true;
    obs->binding_request = observer_sponsor_request(obs);
    /* The event loop must get turns both to send the query and read the reply. */
    obs->prompt_deadline = player_clock_ms() + 1000;
    if (!observer_command(obs, 0, (const char *[]){"define-section", obs->section, binding, "default", NULL}) ||
        !observer_command(obs, 0, (const char *[]){"enable-section", obs->section, NULL}) ||
        !observer_command(obs, obs->binding_request, (const char *[]){"get_property", "input-bindings", NULL}))
        observer_prompt(obs, NULL);
    return true;
}

void player_observer_sponsor_clear(PlayerObserver *obs) {
    if (!obs || !obs->section_active) return;
    obs->section_active = obs->prompt_pending = obs->skip_requested = false;
    observer_command(obs, 0, (const char *[]){"disable-section", obs->section, NULL});
    observer_command(obs, 0, (const char *[]){"define-section", obs->section, "", NULL});
    observer_flush(obs);
}

bool player_observer_sponsor_seek(PlayerObserver *obs, double end) {
    if (!obs->owned || obs->seek_pending || !isfinite(end)) return false;
    char value[64];
    player_sponsor_seek_arg(end, value);
    obs->seek_request = observer_sponsor_request(obs);
    obs->seek_pending = observer_command(obs, obs->seek_request,
                                         (const char *[]){"seek", value, "absolute+exact", NULL});
    obs->seek_deadline = player_clock_ms() + 2500;
    return obs->seek_pending;
}

static int observer_reply(PlayerObserver *obs, yyjson_val *root, const char *line) {
    const char *event = yyjson_get_str(yyjson_obj_get(root, "event"));
    PlayerFeedback *f = obs->feedback;
    if (event && !strcmp(event, "queue-overflow")) {
        if (f) player_feedback_cancel(f);
        return -1;
    }
    if (event && !strcmp(event, "shutdown")) return -1;
    if (event) {
        if (f && obs->owned) {
            long long entry = yyjson_get_sint(yyjson_obj_get(root, "playlist_entry_id"));
            if (!strcmp(event, "start-file")) {
                player_feedback_start(f, entry, player_clock_ms());
                player_observer_feedback(obs, f);
            } else if (!strcmp(event, "end-file")) {
                yyjson_val *reason = yyjson_obj_get(root, "reason");
                player_feedback_end(f, entry, yyjson_equals_str(reason, "error"), player_clock_ms());
            } else if (!strcmp(event, "file-loaded")) player_feedback_loaded(f);
            else if (!strcmp(event, "log-message")) {
                player_feedback_log(f, yyjson_get_str(yyjson_obj_get(root, "prefix")),
                    yyjson_get_str(yyjson_obj_get(root, "level")), yyjson_get_str(yyjson_obj_get(root, "text")));
            }
        }
        if (strcmp(event, "start-file") == 0 || strcmp(event, "end-file") == 0) {
            obs->invalid_sample = true;
            obs->chapter_segments = NULL;
            free(obs->chapter_command);
            obs->chapter_command = NULL;
            obs->seek_pending = obs->seek_succeeded = false;
            player_observer_sponsor_clear(obs);
        } else if (strcmp(event, "client-message") == 0 && obs->section_active &&
                   yyjson_arr_size(yyjson_obj_get(root, "args")) == 1 &&
                   yyjson_equals_str(yyjson_arr_get_first(yyjson_obj_get(root, "args")), TT_SPONSOR_SKIP)) {
            obs->skip_requested = true;
        }
    }
    int64_t id = yyjson_get_sint(yyjson_obj_get(root, "request_id"));
    yyjson_val *data = yyjson_obj_get(root, "data");
    const char *value = yyjson_get_str(data);
    if (id < 0) {
        if (id == obs->queue_request && obs->queue_pending) {
            bool success = yyjson_equals_str(yyjson_obj_get(root, "error"), "success");
            if (obs->queue_guard) {
                bool matches = success && yyjson_is_arr(data) &&
                    yyjson_arr_size(data) == obs->sample.queue_count;
                long long current = 0;
                for (size_t i = 0; matches && i < obs->sample.queue_count; ++i) {
                    yyjson_val *row = yyjson_arr_get(data, i);
                    const char *url = yyjson_get_str(yyjson_obj_get(row, "filename"));
                    matches = yyjson_get_sint(yyjson_obj_get(row, "id")) == obs->sample.queue[i].id &&
                        url && !strcmp(url, obs->sample.queue[i].url);
                    if (yyjson_get_bool(yyjson_obj_get(row, "playing")))
                        current = yyjson_get_sint(yyjson_obj_get(row, "id"));
                }
                obs->queue_guard = false;
                /* Titles belong to stable entries, regardless of which owned
                   entry starts while this guard is in flight. Transport still
                   requires the original current entry and a valid sample. */
                if (matches && (!obs->queue_current ||
                    (!obs->invalid_sample && current == obs->queue_current)) &&
                    observer_queue(obs, obs->queue_command)) return 0;
                success = false;
            }
            obs->queue_pending = false;
            obs->queue_result = success ? 1 : -1;
        }
        return 0;
    }
    if (id >= OBS_SPONSOR_FIRST_REQUEST) {
        if (id == obs->binding_request) observer_prompt(obs, data);
        if (id == obs->chapter_request) observer_chapter_reply(obs, data);
        if (id == obs->chapter_guard_request && obs->chapter_command) {
            long long current = 0;
            size_t i, count; yyjson_val *row;
            yyjson_arr_foreach(data, i, count, row)
                if (yyjson_get_bool(yyjson_obj_get(row, "playing")))
                    current = yyjson_get_sint(yyjson_obj_get(row, "id"));
            if (!obs->invalid_sample && current == obs->chapter_entry)
                observer_queue(obs, obs->chapter_command);
            free(obs->chapter_command);
            obs->chapter_command = NULL;
        }
        if (id == obs->seek_request && obs->seek_pending) {
            obs->seek_pending = false;
            if (!obs->invalid_sample && yyjson_equals_str(yyjson_obj_get(root, "error"), "success")) {
                obs->seek_succeeded = true;
                observer_command(obs, 0, (const char *[]){"show-text", "Sponsor skipped", "1500", NULL});
            }
        }
        return 0;
    }
    switch (id) {
        case OBS_VERSION:
            obs->version_known = true;
            obs->version_supported = player_queue_version_supported(value);
            break;
        case OBS_RECHECK:
            obs->replay_verified = obs->owned && reuse_reply_script_opt_matches(line, obs->target.marker);
            if (!obs->replay_verified) {
                obs->owned = false;
                if (f) player_feedback_cancel(f);
                return -1;
            }
            break;
        case OBS_OWNER:
            obs->owned = reuse_reply_script_opt_matches(line, obs->target.marker);
            if (obs->owned && f) player_observer_feedback(obs, f);
            return obs->owned ? 0 : -1;
        case OBS_PATH:
            if (value) snprintf(obs->sample.path, sizeof(obs->sample.path), "%s", value);
            break;
        case OBS_KEEP:
            if (value) snprintf(obs->sample.keep_open, sizeof(obs->sample.keep_open), "%s", value);
            break;
        case OBS_ENTRY: {
            size_t idx, count;
            yyjson_val *item;
            obs->sample.queue_valid = yyjson_is_arr(data) && yyjson_arr_size(data) <= TT_PLAYER_QUEUE_CAP;
            yyjson_arr_foreach(data, idx, count, item) {
                if (yyjson_get_bool(yyjson_obj_get(item, "current")))
                    obs->sample.selected = yyjson_get_sint(yyjson_obj_get(item, "id"));
                if (yyjson_get_bool(yyjson_obj_get(item, "playing")))
                    obs->sample.entry = yyjson_get_sint(yyjson_obj_get(item, "id"));
                if (!obs->sample.queue_valid) continue;
                PlayerQueueEntry *row = &obs->sample.queue[idx];
                row->id = yyjson_get_sint(yyjson_obj_get(item, "id"));
                const char *url = yyjson_get_str(yyjson_obj_get(item, "filename"));
                const char *title = yyjson_get_str(yyjson_obj_get(item, "title"));
                if (row->id <= 0 || !url || strlen(url) >= sizeof(row->url) ||
                    (title && strlen(title) >= sizeof(row->title))) {
                    obs->sample.queue_valid = false;
                    continue;
                }
                snprintf(row->url, sizeof(row->url), "%s", url);
                snprintf(row->title, sizeof(row->title), "%s", title ? title : "");
                obs->sample.queue_count = idx + 1;
            }
            break;
        }
        case OBS_COUNT:
            obs->sample.single = yyjson_get_sint(data) == 1;
            break;
        case OBS_LOOP_FILE:
        case OBS_LOOP_PLAYLIST:
            if (!value || strcmp(value, "no") != 0) obs->sample.single = obs->sample.loops_off = false;
            break;
        case OBS_EOF:
            obs->sample.eof = yyjson_get_bool(data);
            break;
        case OBS_CLIENT:
            if (value && strlen(value) < sizeof(obs->client) &&
                strspn(value, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == strlen(value)) {
                snprintf(obs->client, sizeof(obs->client), "%s", value);
                snprintf(obs->section, sizeof(obs->section), "tuitube_sponsor_%s", value);
            }
            break;
        case OBS_DURATION: obs->sample.duration = yyjson_get_num(data); break;
        case OBS_PAUSE: obs->sample.paused = !yyjson_is_bool(data) || yyjson_get_bool(data); break;
        case OBS_SEEKING: obs->sample.seeking = !yyjson_is_bool(data) || yyjson_get_bool(data); break;
        case OBS_SEEKABLE: obs->sample.seekable = yyjson_get_bool(data); break;
        case OBS_LOADED:
            obs->sample.loaded = yyjson_is_num(data);
            obs->sampling = false;
            obs->sample.position = obs->sample.loaded ? yyjson_get_num(data) : NAN;
            if (obs->invalid_sample) return 0;
            obs->sample.version_known = obs->version_known;
            obs->sample.version_supported = obs->version_supported;
            obs->sample.queue_result = obs->queue_pending ? 0 : obs->queue_result;
            obs->sample.skip_requested = obs->skip_requested && obs->sample.entry == obs->section_entry;
            obs->skip_requested = false;
            obs->sample.sponsor_seek_succeeded = obs->seek_succeeded;
            obs->seek_succeeded = false;
            return 1;
        case OBS_LOAD:
        case OBS_REPLAY:
            if (f && obs->owned && (id == OBS_LOAD ? !f->spent : f->phase == FEEDBACK_REPLAY)) {
                if (!yyjson_equals_str(yyjson_obj_get(root, "error"), "success")) {
                    f->phase = FEEDBACK_ERROR;
                    f->cause = PLAYER_UNKNOWN;
                    f->validated = f->spent = f->rejected = true;
                } else if (id == OBS_LOAD) {
                    long long entry = yyjson_get_sint(yyjson_obj_get(data, "playlist_entry_id"));
                    if (entry > 0) {
                        if (entry != f->entry) f->started = false;
                        f->entry = entry;
                        f->validated = true;
                    }
                }
                break;
            }
            if (!yyjson_equals_str(yyjson_obj_get(root, "error"), "success")) return -1;
            break;
        case OBS_KEEP_SET:
        case OBS_RESUME: {
            const char *error = yyjson_get_str(yyjson_obj_get(root, "error"));
            if (!error || strcmp(error, "success") != 0) return -1;
            break;
        }
    }
    return 0;
}

int player_observer_poll(PlayerObserver *obs, PlayerPlayback *playback) {
    uint64_t now = player_clock_ms();
    if (!obs->connected) {
        obs->connected = reuse_ipc_connect(&obs->ipc, obs->target.endpoint, false);
        if (!obs->connected) return now < obs->deadline ? 0 : -1;
        observer_queue(obs, "{\"command\":[\"get_property\",\"options/script-opts\"],\"request_id\":1}");
        observer_command(obs, OBS_VERSION, (const char *[]){"get_property", "mpv-version", NULL});
    }
    if (obs->queue_pending && now >= obs->queue_deadline) {
        obs->queue_pending = false;
        obs->queue_guard = false;
        obs->queue_result = -1;
    }
    if (obs->seek_pending && now >= obs->seek_deadline) obs->seek_pending = false;
    if (obs->prompt_pending && now >= obs->prompt_deadline) observer_prompt(obs, NULL);
    if ((!obs->owned || obs->sampling) && now >= obs->deadline) return -1;
    if (obs->owned && !obs->sampling && !obs->queue_guard) {
        static const char *const properties[] = {
            "path", "options/keep-open", "playlist", "eof-reached", "playlist-count",
            "options/loop-file", "options/loop-playlist", "time-pos",
        };
        memset(&obs->sample, 0, sizeof(obs->sample));
        obs->replay_verified = false;
        if (obs->feedback && obs->feedback->phase == FEEDBACK_WAIT &&
            !observer_command(obs, OBS_RECHECK, (const char *[]){"get_property", "options/script-opts", NULL}))
            player_feedback_cancel(obs->feedback);
        obs->invalid_sample = false;
        obs->sample.loops_off = true;
        if (obs->sponsor) {
            observer_command(obs, OBS_DURATION, (const char *[]){"get_property", "duration", NULL});
            observer_command(obs, OBS_PAUSE, (const char *[]){"get_property", "pause", NULL});
            observer_command(obs, OBS_SEEKING, (const char *[]){"get_property", "seeking", NULL});
            observer_command(obs, OBS_SEEKABLE, (const char *[]){"get_property", "seekable", NULL});
        }
        for (size_t i = 0; i < sizeof(properties) / sizeof(properties[0]); i++) {
            char command[128];
            snprintf(command, sizeof(command),
                     "{\"command\":[\"%s\",\"%s\"],\"request_id\":%zu}",
                     strncmp(properties[i], "options/", 8) == 0 ? "get_property_string" : "get_property",
                     properties[i], i + OBS_PATH);
            if (!observer_queue(obs, command)) return -1;
        }
        obs->sampling = true;
        obs->deadline = now + 2500;
    }
    if (observer_flush(obs) < 0) return -1;
    int completed = 0;
    for (int i = 0; i < 64; i++) {
        char *nl = memchr(obs->ipc.buf, '\n', obs->ipc.len);
        if (!nl) {
            if (obs->ipc.len == sizeof(obs->ipc.buf)) {
                obs->ipc.len = 0;
                obs->discard_line = true;
                observer_prompt(obs, NULL);
            }
            int received = observer_read(obs);
            if (received <= 0) return received < 0 || obs->invalid_sample ? received : completed;
            continue;
        }
        *nl = '\0';
        size_t len = (size_t)(nl - obs->ipc.buf);
        yyjson_doc *doc = obs->discard_line ? NULL : yyjson_read(obs->ipc.buf, len, 0);
        int result = obs->discard_line ? 0 :
            (doc ? observer_reply(obs, yyjson_doc_get_root(doc), obs->ipc.buf) : -1);
        obs->discard_line = false;
        yyjson_doc_free(doc);
        obs->ipc.len -= len + 1;
        memmove(obs->ipc.buf, nl + 1, obs->ipc.len);
        if (result < 0) return result;
        if (result > 0) {
            *playback = obs->sample;
            if (!obs->feedback || !player_feedback_listening(obs->feedback)) return result;
            /* Process queued replacement and rate-limit evidence before replay. */
            completed = result;
        }
    }
    return 0;
}

bool player_observer_keep_open(PlayerObserver *obs, const char *value, bool resume) {
    char command[160];
    if (!obs->owned || (strcmp(value, "yes") && strcmp(value, "no") && strcmp(value, "always")))
        return false;
    snprintf(command, sizeof(command),
             "{\"command\":[\"set_property_string\",\"file-local-options/keep-open\",\"%s\"],\"request_id\":10}",
             value);
    if (!observer_queue(obs, command)) return false;
    if (resume && !observer_queue(obs, "{\"command\":[\"set_property\",\"pause\",false],\"request_id\":12}"))
        return false;
    return observer_flush(obs) >= 0;
}

bool player_observer_load(PlayerObserver *obs, const TuiTubeConfig *cfg, const MediaItem *video) {
    char command[4096];
    if (!obs->owned || !build_ipc_load_command(video, cfg, OBS_LOAD, command, sizeof(command)))
        return false;
    return observer_queue(obs, command) &&
           observer_queue(obs, "{\"command\":[\"set_property\",\"pause\",false],\"request_id\":12}") &&
           observer_flush(obs) >= 0;
}

bool player_observer_queue(PlayerObserver *obs, const TuiTubeConfig *cfg,
                           const PlayerQueueCommand *cmd) {
    if (!obs->owned || obs->sampling || obs->invalid_sample || obs->queue_pending ||
        !obs->sample.queue_valid || obs->sample.entry != cmd->current) return false;
    size_t index = 0;
    while (index < obs->sample.queue_count && obs->sample.queue[index].id != cmd->entry) ++index;
    if (index == obs->sample.queue_count) return false;
    if (obs->queue_request == INT_MIN) return false;
    --obs->queue_request;
    char command[8192], property[64];
    size_t original_len = obs->output_len;
    bool ok = false;
    snprintf(property, sizeof(property), "playlist/%zu/title", index);
    if (cmd->action == PLAYER_QUEUE_TITLE) {
        ok = cmd->title && observer_command(obs, obs->queue_request,
            (const char *[]){"set_property", property, cmd->title, NULL});
    } else if (cmd->action == PLAYER_QUEUE_APPEND) {
        ok = build_ipc_load_command(cmd->item, cfg, obs->queue_request, command, sizeof(command));
        if (ok) {
            char *flag = strstr(command, "\"replace\"");
            if (!flag) return false;
            /* Shorten the flag by one byte, retaining the options position. */
            memmove(flag + 8, flag + 9, strlen(flag + 9) + 1);
            memcpy(flag, "\"append\"", 8);
            ok = observer_queue(obs, command);
        }
    } else if (cmd->action == PLAYER_QUEUE_REMOVE) {
        char number[32];
        snprintf(number, sizeof(number), "%zu", index);
        ok = cmd->entry != cmd->current && observer_command(obs, obs->queue_request,
            (const char *[]){"playlist-remove", number, NULL});
    } else if (cmd->action == PLAYER_QUEUE_NEXT) {
        ok = observer_command(obs, obs->queue_request,
            (const char *[]){"playlist-next", "weak", NULL});
    }
    if (!ok) return false;
    size_t length = obs->output_len - original_len - 1; /* omit newline; observer_queue adds it */
    if (length >= sizeof(obs->queue_command)) { obs->output_len = original_len; return false; }
    memcpy(obs->queue_command, obs->output + original_len, length);
    obs->queue_command[length] = 0;
    obs->output_len = original_len;
    if (!observer_command(obs, obs->queue_request,
                          (const char *[]){"get_property", "playlist", NULL})) return false;
    obs->queue_guard = true;
    obs->queue_current = cmd->action == PLAYER_QUEUE_TITLE ? 0 : cmd->current;
    obs->queue_pending = true;
    obs->queue_result = 0;
    obs->queue_deadline = player_clock_ms() + 2500;
    return observer_flush(obs) >= 0;
}
