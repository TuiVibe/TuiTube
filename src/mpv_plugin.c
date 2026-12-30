#ifndef _WIN32
#define _GNU_SOURCE
#endif

#include "app.h"
#include "config.h"
#include "diagnostics.h"
#include "http.h"
#include "mpv_cplugin.h"
#include "player.h"
#include "tt_keysyms.h"
#include "ui.h"
#include "util.h"
#include "wayland.h"
#ifdef TT_DIAGNOSTICS
#include "version.h"
#endif

#include <cairo.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <inttypes.h>
#include <windows.h>
#else
#include <dlfcn.h>
#include <fcntl.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <poll.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

enum {
    TT_OVERLAY_ID = 61
};

enum {
    OBS_OSD_W = 1,
    OBS_OSD_H = 2,
    OBS_HIDPI = 3,
    OBS_MOUSE = 4
};

struct WaylandApp {
    mpv_handle *mpv;
    bool visible;
    bool dirty;
    bool quit;
    bool ime_wanted;
    bool ime_applied;
    bool saved_host_ime;
    bool has_saved_host_ime;
    int osd_w;
    int osd_h;
    double hidpi_scale;
    int logical_w;
    int logical_h;
    double mouse_phys_x;
    double mouse_phys_y;
#ifdef _WIN32
    bool overlay_active;
    HANDLE wakeup_event;
#else
    int fb_fd;
    int wakeup_pipe[2];
#endif
    void *fb_data;
    size_t fb_cap;
    AppState *app;
    char client_name[64];
    bool queue_version_known, queue_version_supported;
    long long load_entry;
    PlayerFeedback *feedback;
    bool listening;
};

#ifdef _WIN32
static INIT_ONCE g_curl_once = INIT_ONCE_STATIC_INIT;
static bool g_curl_ok = false;

static BOOL CALLBACK plugin_curl_init_once_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    g_curl_ok = http_global_init();
    return TRUE;
}
#else
static pthread_once_t g_curl_once = PTHREAD_ONCE_INIT;
static bool g_curl_ok = false;

static void plugin_curl_init_once(void) {
    g_curl_ok = http_global_init();
}
#endif

static const int s_plugin_anchor = 0;

static void sync_host_ime(WaylandApp *wl) {
    if (!wl || !wl->mpv) return;
    bool want = (wl->visible && wl->ime_wanted);
    if (want && !wl->ime_applied) {
        if (!wl->has_saved_host_ime) {
            int host_ime = 0;
            if (mpv_get_property(wl->mpv, "input-ime", MPV_FORMAT_FLAG, &host_ime) >= 0) {
                wl->saved_host_ime = (host_ime != 0);
                wl->has_saved_host_ime = true;
            }
        }
        int on = 1;
        mpv_set_property(wl->mpv, "input-ime", MPV_FORMAT_FLAG, &on);
        wl->ime_applied = true;
    } else if (!want && wl->ime_applied) {
        int restore = wl->has_saved_host_ime ? (wl->saved_host_ime ? 1 : 0) : 0;
        mpv_set_property(wl->mpv, "input-ime", MPV_FORMAT_FLAG, &restore);
        wl->ime_applied = false;
        wl->has_saved_host_ime = false;
    }
}

static void trim_process_heap(void) {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

static void release_fb(WaylandApp *wl) {
    if (!wl) return;
#ifdef _WIN32
    if (wl->overlay_active && wl->mpv && !wl->quit) {
        char id_str[16];
        snprintf(id_str, sizeof(id_str), "%d", TT_OVERLAY_ID);
        const char *rem_cmd[] = {"overlay-remove", id_str, NULL};
        mpv_command(wl->mpv, rem_cmd);
        wl->overlay_active = false;
    }
    if (wl->fb_data) {
        VirtualFree(wl->fb_data, 0, MEM_RELEASE);
        wl->fb_data = NULL;
    }
    wl->fb_cap = 0;
#else
    if (wl->fb_data && wl->fb_data != MAP_FAILED && wl->fb_cap > 0) {
        munmap(wl->fb_data, wl->fb_cap);
    }
    wl->fb_data = NULL;
    wl->fb_cap = 0;
    if (wl->fb_fd >= 0) {
        close(wl->fb_fd);
        wl->fb_fd = -1;
    }
#endif
}

static bool ensure_fb_capacity(WaylandApp *wl, size_t needed) {
    size_t target_cap = tt_shm_pool_capacity(needed);
    if (target_cap == 0) return false;

#ifdef _WIN32
    if (wl->fb_data && needed <= wl->fb_cap && !tt_shm_should_shrink(needed, wl->fb_cap)) {
        return true;
    }
    release_fb(wl);
    void *data = VirtualAlloc(NULL, target_cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!data) return false;
    wl->fb_data = data;
    wl->fb_cap = target_cap;
    return true;
#else
    if (wl->fb_fd >= 0 && wl->fb_data && !tt_shm_should_shrink(needed, wl->fb_cap)) {
        if (needed <= wl->fb_cap) {
            return true;
        }
        if (ftruncate(wl->fb_fd, (off_t)target_cap) == 0) {
            void *remapped = mremap(wl->fb_data, wl->fb_cap, target_cap, MREMAP_MAYMOVE);
            if (remapped != MAP_FAILED) {
                wl->fb_data = remapped;
                wl->fb_cap = target_cap;
                return true;
            }
        }
    }

    release_fb(wl);
    int fd = memfd_create("tuitube-osd", MFD_CLOEXEC);
    if (fd < 0) return false;
    if (ftruncate(fd, (off_t)target_cap) != 0) {
        close(fd);
        return false;
    }
    void *data = mmap(NULL, target_cap, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return false;
    }
    wl->fb_fd = fd;
    wl->fb_data = data;
    wl->fb_cap = target_cap;
    return true;
#endif
}

static void update_mouse_pos_node(WaylandApp *wl, const mpv_node *node) {
    if (!wl || !node || node->format != MPV_FORMAT_NODE_MAP || !node->u.list) return;
    double x = wl->mouse_phys_x;
    double y = wl->mouse_phys_y;
    bool has_x = false;
    bool has_y = false;
    bool hover = true;

    const mpv_node_list *map = node->u.list;
    for (int i = 0; i < map->num; i++) {
        const char *k = map->keys ? map->keys[i] : NULL;
        const mpv_node *v = &map->values[i];
        if (!k) continue;
        if (strcmp(k, "x") == 0) {
            if (v->format == MPV_FORMAT_DOUBLE) { x = v->u.double_; has_x = true; }
            else if (v->format == MPV_FORMAT_INT64) { x = (double)v->u.int64; has_x = true; }
        } else if (strcmp(k, "y") == 0) {
            if (v->format == MPV_FORMAT_DOUBLE) { y = v->u.double_; has_y = true; }
            else if (v->format == MPV_FORMAT_INT64) { y = (double)v->u.int64; has_y = true; }
        } else if (strcmp(k, "hover") == 0) {
            if (v->format == MPV_FORMAT_FLAG) hover = (v->u.flag != 0);
        }
    }

    if (has_x) wl->mouse_phys_x = x;
    if (has_y) wl->mouse_phys_y = y;

    if (!wl->visible || !wl->app || !wl->app->ui) return;
    if (!hover) {
        ui_on_pointer_leave(wl->app->ui);
        return;
    }
    if ((has_x || has_y) &&
        wl->osd_w > 0 && wl->osd_h > 0 &&
        wl->logical_w > 0 && wl->logical_h > 0) {
        double mx = wl->mouse_phys_x * ((double)wl->logical_w / (double)wl->osd_w);
        double my = wl->mouse_phys_y * ((double)wl->logical_h / (double)wl->osd_h);
        ui_on_pointer_motion(wl->app->ui, mx, my);
    }
}

static void mpv_overlay_set_visible(WaylandApp *wl, bool show) {
    if (!wl || !wl->mpv) return;
    if (show && !wl->visible) {
        int64_t ow = 0, oh = 0;
        double hs = 1.0;
        if (mpv_get_property(wl->mpv, "osd-width", MPV_FORMAT_INT64, &ow) >= 0 && ow > 0) {
            wl->osd_w = (int)ow;
        }
        if (mpv_get_property(wl->mpv, "osd-height", MPV_FORMAT_INT64, &oh) >= 0 && oh > 0) {
            wl->osd_h = (int)oh;
        }
        if (mpv_get_property(wl->mpv, "display-hidpi-scale", MPV_FORMAT_DOUBLE, &hs) >= 0 &&
            isfinite(hs) && hs > 0.0) {
            wl->hidpi_scale = hs;
        }

        int pw = 0, ph = 0, lw = 0, lh = 0;
        if (tt_mpv_osd_dims(wl->osd_w, wl->osd_h, wl->hidpi_scale, &pw, &ph, &lw, &lh)) {
            if (lw != wl->logical_w || lh != wl->logical_h) {
                wl->logical_w = lw;
                wl->logical_h = lh;
                if (wl->app && wl->app->ui) {
                    ui_on_resize(wl->app->ui, lw, lh);
                }
            }
        }

        wl->visible = true;
        TT_DIAG("INFO", "mpv", "overlay.show", "state=visible");
        wl->dirty = true;

        mpv_node mnode;
        memset(&mnode, 0, sizeof(mnode));
        if (mpv_get_property(wl->mpv, "mouse-pos", MPV_FORMAT_NODE, &mnode) >= 0) {
            update_mouse_pos_node(wl, &mnode);
            mpv_free_node_contents(&mnode);
        }

        mpv_observe_property(wl->mpv, OBS_MOUSE, "mouse-pos", MPV_FORMAT_NODE);
        /* uosc can enable mouse sections above our exclusive section on hover.
         * Its fullscreen window buttons overlap our toolbar. Disable interactive
         * elements only for this client; uosc preserves user/other-client disables. */
        const char *uosc_cmd[] = {"script-message-to", "uosc", "disable-elements",
                                  "tuitube-overlay", "top_bar,timeline,controls,volume", NULL};
        (void)mpv_command(wl->mpv, uosc_cmd);
        const char *en_cmd[] = {"enable-section", "tuitube_overlay", "exclusive", NULL};
        mpv_command(wl->mpv, en_cmd);
        sync_host_ime(wl);
    } else if (!show && wl->visible) {
        if (wl->app && wl->app->ui) ui_clear_text_selection(wl->app->ui);
        wl->visible = false;
        TT_DIAG("INFO", "mpv", "overlay.hide", "state=hidden");
        wl->dirty = false;

        if (!wl->quit) {
            const char *dis_cmd[] = {"disable-section", "tuitube_overlay", NULL};
            mpv_command(wl->mpv, dis_cmd);
            const char *uosc_cmd[] = {"script-message-to", "uosc", "disable-elements",
                                      "tuitube-overlay", "", NULL};
            (void)mpv_command(wl->mpv, uosc_cmd);
            mpv_unobserve_property(wl->mpv, OBS_MOUSE);
            sync_host_ime(wl);

            char id_str[16];
            snprintf(id_str, sizeof(id_str), "%d", TT_OVERLAY_ID);
            const char *rem_cmd[] = {"overlay-remove", id_str, NULL};
            mpv_command(wl->mpv, rem_cmd);
        }
#ifdef _WIN32
        wl->overlay_active = false;
#endif
        release_fb(wl);
        if (!wl->quit) {
            if (wl->app) {
                app_release_hidden_resources(wl->app);
            }
            trim_process_heap();
        }
    }
}

static void sync_input_geometry(WaylandApp *wl) {
    int pw, ph, lw, lh;
    if (!wl || !wl->app || !wl->app->ui ||
        !tt_mpv_osd_dims(wl->osd_w, wl->osd_h, wl->hidpi_scale, &pw, &ph, &lw, &lh)) return;
    if (lw != wl->logical_w || lh != wl->logical_h) {
        wl->logical_w = lw;
        wl->logical_h = lh;
        ui_on_resize(wl->app->ui, lw, lh);
    }
}

static void mpv_overlay_render_if_needed(WaylandApp *wl) {
    if (!wl || !wl->visible || !wl->dirty || !wl->app || !wl->app->ui) return;

    int pw = 0, ph = 0, lw = 0, lh = 0;
    if (!tt_mpv_osd_dims(wl->osd_w, wl->osd_h, wl->hidpi_scale, &pw, &ph, &lw, &lh)) {
        return;
    }

    if (lw != wl->logical_w || lh != wl->logical_h) {
        wl->logical_w = lw;
        wl->logical_h = lh;
        ui_on_resize(wl->app->ui, lw, lh);
    }

    size_t stride = (size_t)pw * 4u;
    size_t needed = stride * (size_t)ph;
    if (!ensure_fb_capacity(wl, needed)) {
        return;
    }

    cairo_surface_t *surf = cairo_image_surface_create_for_data(
        (unsigned char *)wl->fb_data, CAIRO_FORMAT_ARGB32, pw, ph, (int)stride);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        return;
    }

    cairo_t *cr = cairo_create(surf);
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
    cairo_paint(cr);
    cairo_restore(cr);

    cairo_scale(cr, (double)pw / (double)lw, (double)ph / (double)lh);
    ui_on_render(wl->app->ui, cr, lw, lh);

    cairo_surface_flush(surf);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    wl->dirty = false;

    char id_arg[16], fd_arg[48], pw_arg[16], ph_arg[16], stride_arg[32];
    snprintf(id_arg, sizeof(id_arg), "%d", TT_OVERLAY_ID);
#ifdef _WIN32
    snprintf(fd_arg, sizeof(fd_arg), "&%" PRIuPTR, (uintptr_t)wl->fb_data);
#else
    if (lseek(wl->fb_fd, 0, SEEK_SET) < 0) {
        return;
    }
    snprintf(fd_arg, sizeof(fd_arg), "@%d", wl->fb_fd);
#endif
    snprintf(pw_arg, sizeof(pw_arg), "%d", pw);
    snprintf(ph_arg, sizeof(ph_arg), "%d", ph);
    snprintf(stride_arg, sizeof(stride_arg), "%zu", stride);

    const char *cmd[] = {
        "overlay-add", id_arg, "0", "0", fd_arg, "0", "bgra",
        pw_arg, ph_arg, stride_arg, NULL
    };
    mpv_command(wl->mpv, cmd);
#ifdef _WIN32
    wl->overlay_active = true;
#endif
}

/* Host WaylandApp shim functions required by ui.c / app.c */
bool wayland_needs_csd(const WaylandApp *wl) {
    (void)wl;
    return false;
}

bool wayland_is_maximized(const WaylandApp *wl) {
    (void)wl;
    return true;
}

bool wayland_should_quit(const WaylandApp *wl) {
    return wl ? wl->quit : true;
}

void wayland_request_quit(WaylandApp *wl) {
    mpv_overlay_set_visible(wl, false);
}

void wayland_request_redraw(WaylandApp *wl) {
    if (wl) wl->dirty = true;
}

void wayland_set_opaque(WaylandApp *wl, bool opaque) {
    (void)wl; (void)opaque;
}

void wayland_set_cursor(WaylandApp *wl, TtCursorShape shape) {
    (void)wl; (void)shape;
}

void wayland_start_move(WaylandApp *wl) {
    (void)wl;
}

void wayland_start_resize(WaylandApp *wl, uint32_t edges) {
    (void)wl; (void)edges;
}

void wayland_toggle_maximize(WaylandApp *wl) {
    (void)wl;
}

void wayland_minimize(WaylandApp *wl) {
    (void)wl;
}

bool wayland_clipboard_copy(WaylandApp *wl, const char *text) {
    if (!text) return false;
    if (wl && wl->mpv &&
        mpv_set_property_string(wl->mpv, "clipboard/text", text) >= 0) {
        return true;
    }
    return player_copy_wl_copy(text);
}

char *wayland_clipboard_paste(WaylandApp *wl) {
    if (!wl || !wl->mpv) return NULL;
    const char *upd_cmd[] = {"update-clipboard", "text", NULL};
    (void)mpv_command(wl->mpv, upd_cmd);
    char *s = mpv_get_property_string(wl->mpv, "clipboard/text");
    if (!s) return NULL;
    char *dup = tt_strdup(s);
    mpv_free(s);
    return dup;
}

void wayland_ime_set_enabled(WaylandApp *wl, bool enabled) {
    if (!wl) return;
    wl->ime_wanted = enabled;
    sync_host_ime(wl);
}

void wayland_ime_set_surrounding(WaylandApp *wl, const char *text,
                                 int32_t cursor_byte, int32_t anchor_byte,
                                 bool external_change) {
    (void)wl; (void)text; (void)cursor_byte; (void)anchor_byte; (void)external_change;
}

void wayland_ime_set_cursor_rect(WaylandApp *wl, int32_t x, int32_t y,
                                 int32_t w, int32_t h) {
    (void)wl; (void)x; (void)y; (void)w; (void)h;
}

static long long host_load_entry(void *ctx) {
    return ((WaylandApp *)ctx)->load_entry;
}

static void host_show(void *ctx, const char *text, const char *duration) {
    WaylandApp *wl = ctx;
    if (!wl->quit) mpv_command(wl->mpv, (const char *[]){"show-text", text, duration, NULL});
}

static void host_feedback(void *ctx, PlayerFeedback *f) {
    WaylandApp *wl = ctx;
    wl->feedback = f;
    bool listen = player_feedback_listening(f);
    if (wl->quit || listen == wl->listening) return;
    wl->listening = listen;
#if defined(MPV_CPLUGIN_DYNAMIC_SYM) || defined(__GNUC__) || defined(__clang__)
    if (!mpv_request_log_messages) return;
#endif
    mpv_request_log_messages(wl->mpv, listen ? "error" : "no");
}

/* Playback hook */
static bool mpv_host_load(void *play_ctx, const TuiTubeConfig *cfg,
                                const MediaItem *video,
                                char *err_buf, size_t err_cap, PlayerLoadMode load) {
    WaylandApp *wl = play_ctx;
    const char *mode = player_load_flag(load);
    if (!wl || !wl->mpv || !cfg || !video || !video->id[0]) {
        TT_DIAG("WARN", "mpv", "load.failed", "mode=%s reason=invalid_input", mode);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "No video selected");
        return false;
    }

    char url[128];
    if (!player_build_playback_url(video, url, sizeof(url))) {
        TT_DIAG("WARN", "mpv", "load.failed", "mode=%s reason=invalid_item", mode);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Invalid item");
        return false;
    }

    const char *title = player_video_title_for(video, cfg->original_titles);
    if (!title || !title[0]) title = video->id;
    char ytdl_fmt[512];
    char ytdl_script_opt[PATH_MAX + 64];

#ifdef _WIN32
    char *resolved_ytdlp = player_resolve_ytdlp_path(cfg, NULL);
    if (resolved_ytdlp) {
        tt_win32_ensure_dir_in_path(resolved_ytdlp);
        free(resolved_ytdlp);
    }
#endif

    char *opt_keys[6];
    mpv_node opt_vals[6];
    int opt_count = 0;

    opt_keys[opt_count] = "force-media-title";
    opt_vals[opt_count].format = MPV_FORMAT_STRING;
    opt_vals[opt_count].u.string = (char *)title;
    opt_count++;

    if (cfg->has_video_format && cfg->video_format && cfg->video_format[0]) {
        player_map_video_format(cfg->video_format, cfg->allow_hdr, cfg->all_codecs,
                                ytdl_fmt, sizeof(ytdl_fmt));
        opt_keys[opt_count] = "ytdl-format";
        opt_vals[opt_count].format = MPV_FORMAT_STRING;
        opt_vals[opt_count].u.string = ytdl_fmt;
        opt_count++;
    }

    if (cfg->has_sub_language && cfg->sub_language && cfg->sub_language[0]) {
        opt_keys[opt_count] = "slang";
        opt_vals[opt_count].format = MPV_FORMAT_STRING;
        opt_vals[opt_count].u.string = cfg->sub_language;
        opt_count++;
    }

    if (player_build_mpv_ytdl_script_opt(cfg, ytdl_script_opt, sizeof(ytdl_script_opt))) {
        opt_keys[opt_count] = "script-opts-append";
        opt_vals[opt_count].format = MPV_FORMAT_STRING;
        opt_vals[opt_count].u.string = ytdl_script_opt;
        opt_count++;
    }

    if (video->kind == ITEM_PLAYLIST) {
        opt_keys[opt_count] = "ytdl-raw-options-append";
        opt_vals[opt_count].format = MPV_FORMAT_STRING;
        opt_vals[opt_count].u.string = "yes-playlist=";
        opt_count++;
        /* Duplicate keys are positional in the node-map arrays; mpv appends
           each entry as a separate raw option (comma-merging into one value
           does not work — the whole string becomes the first option's value). */
        opt_keys[opt_count] = "ytdl-raw-options-append";
        opt_vals[opt_count].format = MPV_FORMAT_STRING;
        opt_vals[opt_count].u.string = "playlist-end=" TT_PLAYLIST_ENTRY_CAP_STR;
        opt_count++;
    }

    mpv_node_list opts_list = {
        .num = opt_count,
        .values = opt_vals,
        .keys = opt_keys
    };

    mpv_node cmd_vals[5];
    int cmd_num = 0;
    cmd_vals[cmd_num].format = MPV_FORMAT_STRING;
    cmd_vals[cmd_num].u.string = "loadfile";
    cmd_num++;

    cmd_vals[cmd_num].format = MPV_FORMAT_STRING;
    cmd_vals[cmd_num].u.string = url;
    cmd_num++;

    cmd_vals[cmd_num].format = MPV_FORMAT_STRING;
    cmd_vals[cmd_num].u.string = (char *)mode;
    cmd_num++;

    if (mpv_client_api_version() >= MPV_MAKE_VERSION(2, 3)) {
        cmd_vals[cmd_num].format = MPV_FORMAT_INT64;
        cmd_vals[cmd_num].u.int64 = -1;
        cmd_num++;
    }

    cmd_vals[cmd_num].format = MPV_FORMAT_NODE_MAP;
    cmd_vals[cmd_num].u.list = &opts_list;
    cmd_num++;

    mpv_node_list cmd_list = {
        .num = cmd_num,
        .values = cmd_vals,
        .keys = NULL
    };
    mpv_node cmd_node = {
        .format = MPV_FORMAT_NODE_ARRAY,
        .u.list = &cmd_list
    };

    mpv_node result = {0};
    bool feedback = load == PLAYER_LOAD_REPLACE && video->kind == ITEM_VIDEO && (cfg->mpv_playback_osd || cfg->mpv_auto_retry);
    int rc = mpv_command_node(wl->mpv, &cmd_node, feedback ? &result : NULL);
    if (rc < 0) {
        TT_DIAG("WARN", "mpv", "load.failed", "mode=%s reason=command error=%d", mode, rc);
        if (feedback && cfg->mpv_playback_osd)
            host_show(wl, player_feedback_text(&(PlayerFeedback){.phase=FEEDBACK_FINAL}), "5000");
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "mpv loadfile failed: %s", mpv_error_string(rc));
        }
        return false;
    }

    if (feedback) {
        wl->load_entry = 0;
        mpv_node_list *map = result.format == MPV_FORMAT_NODE_MAP ? result.u.list : NULL;
        for (int i = 0; map && map->keys && map->values && i < map->num; ++i) {
            if (map->keys[i] && !strcmp(map->keys[i], "playlist_entry_id") &&
                map->values[i].format == MPV_FORMAT_INT64 && map->values[i].u.int64 > 0)
                wl->load_entry = map->values[i].u.int64;
        }
        mpv_free_node_contents(&result);
    }
    TT_DIAG("INFO", "mpv", "load.accepted", "mode=%s", mode);
    int pause_flag = 0;
    if (load == PLAYER_LOAD_REPLACE) mpv_set_property(wl->mpv, "pause", MPV_FORMAT_FLAG, &pause_flag);
    return true;
}

static bool mpv_host_advance(void *ctx, const TuiTubeConfig *cfg, const MediaItem *item,
                             char *error, size_t cap) {
    return mpv_host_load(ctx, cfg, item, error, cap, PLAYER_LOAD_REPLACE);
}

static bool mpv_host_play_video(void *ctx, const TuiTubeConfig *cfg, const MediaItem *item,
                                char *error, size_t cap) {
    if (!mpv_host_advance(ctx, cfg, item, error, cap)) return false;
    mpv_overlay_set_visible(ctx, false);
    return true;
}

static bool host_string(WaylandApp *wl, const char *name, char *out, size_t cap) {
    char *value = NULL;
    if (mpv_get_property(wl->mpv, name, MPV_FORMAT_STRING, &value) < 0 || !value) return false;
    bool fits = strlen(value) < cap;
    if (fits) memcpy(out, value, strlen(value) + 1);
    mpv_free(value);
    return fits;
}

static bool host_playback_sample(void *ctx, PlayerPlayback *out, bool sponsor_fields) {
    WaylandApp *wl = ctx;
    if (!wl->queue_version_known) {
        char version[256];
        wl->queue_version_supported = host_string(wl, "mpv-version", version, sizeof(version)) &&
            player_queue_version_supported(version);
        wl->queue_version_known = true;
    }
    out->version_known = true;
    out->version_supported = wl->queue_version_supported;
    out->queue_result = 1;
    int64_t count = 0, position = -1;
    int eof = 0;
    double time_pos;
    char property[64], loop_file[8], loop_playlist[8];
    mpv_get_property(wl->mpv, "playlist-count", MPV_FORMAT_INT64, &count);
    mpv_get_property(wl->mpv, "playlist-playing-pos", MPV_FORMAT_INT64, &position);
    if (position >= 0) {
        snprintf(property, sizeof(property), "playlist/%lld/id", (long long)position);
        int64_t entry = 0;
        mpv_get_property(wl->mpv, property, MPV_FORMAT_INT64, &entry);
        out->entry = entry;
    }
    host_string(wl, "path", out->path, sizeof(out->path));
    host_string(wl, "options/keep-open", out->keep_open, sizeof(out->keep_open));
    mpv_get_property(wl->mpv, "eof-reached", MPV_FORMAT_FLAG, &eof);
    out->eof = eof != 0;
    out->loaded = mpv_get_property(wl->mpv, "time-pos", MPV_FORMAT_DOUBLE, &time_pos) >= 0;
    out->position = out->loaded ? time_pos : NAN;
    if (sponsor_fields) {
        int flag = 0;
        mpv_get_property(wl->mpv, "duration", MPV_FORMAT_DOUBLE, &out->duration);
        out->paused = mpv_get_property(wl->mpv, "pause", MPV_FORMAT_FLAG, &flag) < 0 || flag;
        out->seeking = mpv_get_property(wl->mpv, "seeking", MPV_FORMAT_FLAG, &flag) < 0 || flag;
        out->seekable = mpv_get_property(wl->mpv, "seekable", MPV_FORMAT_FLAG, &flag) >= 0 && flag;
    }
    out->queue_valid = count > 0 && count <= TT_PLAYER_QUEUE_CAP;
    if (out->queue_valid) for (int64_t i = 0; i < count; ++i) {
        PlayerQueueEntry *row = &out->queue[i];
        char key[64];
        int64_t id = 0;
        snprintf(key, sizeof(key), "playlist/%lld/id", (long long)i);
        if (mpv_get_property(wl->mpv, key, MPV_FORMAT_INT64, &id) < 0 || id <= 0)
            out->queue_valid = false;
        row->id = id;
        snprintf(key, sizeof(key), "playlist/%lld/filename", (long long)i);
        if (!host_string(wl, key, row->url, sizeof(row->url))) out->queue_valid = false;
        snprintf(key, sizeof(key), "playlist/%lld/title", (long long)i);
        char *title = NULL;
        if (mpv_get_property(wl->mpv, key, MPV_FORMAT_STRING, &title) >= 0 && title) {
            if (strlen(title) >= sizeof(row->title)) out->queue_valid = false;
            else memcpy(row->title, title, strlen(title) + 1);
            mpv_free(title);
        }
        ++out->queue_count;
    }
    int64_t confirmed_position = -1, confirmed_entry = 0;
    if (out->entry && (mpv_get_property(wl->mpv, "playlist-playing-pos", MPV_FORMAT_INT64, &confirmed_position) < 0 ||
                       confirmed_position != position ||
                       mpv_get_property(wl->mpv, property, MPV_FORMAT_INT64, &confirmed_entry) < 0 ||
                       confirmed_entry != out->entry))
        return false;
    out->loops_off =
                  host_string(wl, "options/loop-file", loop_file, sizeof(loop_file)) &&
                  host_string(wl, "options/loop-playlist", loop_playlist, sizeof(loop_playlist)) &&
                  strcmp(loop_file, "no") == 0 && strcmp(loop_playlist, "no") == 0;
    out->single = count == 1 && out->loops_off;
    return true;
}

static bool host_replay(void *ctx, size_t index, long long entry, const char *url) {
    WaylandApp *wl = ctx;
    PlayerPlayback fresh = {0};
    int64_t selected = -1;
    if (wl->quit || !host_playback_sample(ctx, &fresh, false) || !fresh.queue_valid ||
        index >= fresh.queue_count || entry <= 0 || (fresh.entry && fresh.entry != entry) ||
        fresh.queue[index].id != entry || strcmp(fresh.queue[index].url, url) || fresh.loaded ||
        (mpv_get_property(wl->mpv, "playlist-pos", MPV_FORMAT_INT64, &selected) >= 0 &&
         selected >= 0 && (size_t)selected != index)) return false;
    char number[32];
    snprintf(number, sizeof(number), "%zu", index);
    return mpv_command(wl->mpv, (const char *[]){"playlist-play-index", number, NULL}) >= 0;
}

static int host_queue(void *ctx, const TuiTubeConfig *cfg, const PlayerQueueCommand *cmd) {
    WaylandApp *wl = ctx;
    PlayerPlayback state = {0};
    bool title = cmd->action == PLAYER_QUEUE_TITLE;
    if (title) {
        /* A title is tied to its entry, not the playing position. EOF may
           advance between the controller sample and this command. */
        int64_t count = 0;
        bool owned_current = false;
        if (mpv_get_property(wl->mpv, "playlist-count", MPV_FORMAT_INT64, &count) < 0 ||
            count <= 0 || count > TT_PLAYER_QUEUE_CAP) return -1;
        for (int64_t n = 0; n < count; ++n) {
            char key[64];
            int64_t id = 0;
            snprintf(key, sizeof(key), "playlist/%lld/id", (long long)n);
            if (mpv_get_property(wl->mpv, key, MPV_FORMAT_INT64, &id) < 0 || id <= 0) return -1;
            state.queue[n].id = id;
            if (id == cmd->current) owned_current = true;
        }
        if (!owned_current) return -1;
        state.queue_count = (size_t)count;
    } else if (!host_playback_sample(ctx, &state, false) || !state.queue_valid ||
               state.entry != cmd->current) return -1;
    size_t i = 0;
    while (i < state.queue_count && state.queue[i].id != cmd->entry) ++i;
    if (i == state.queue_count) return -1;
    if (cmd->action == PLAYER_QUEUE_APPEND)
        return mpv_host_load(ctx, cfg, cmd->item, NULL, 0, PLAYER_LOAD_APPEND) ? 1 : -1;
    if (cmd->action == PLAYER_QUEUE_INSERT) {
        if (!cmd->expected || cmd->expected_count != state.queue_count || !state.loaded ||
            state.eof || !state.loops_off || cmd->current != cmd->entry ||
            strcmp(state.path, state.queue[i].url)) return -1;
        for (size_t j = 0; j < state.queue_count; ++j)
            if (state.queue[j].id != cmd->expected[j].id ||
                strcmp(state.queue[j].url, cmd->expected[j].url)) return -1;
        return mpv_host_load(ctx, cfg, cmd->item, NULL, 0, PLAYER_LOAD_INSERT) ? 1 : -1;
    }
    char property[64];
    int64_t verified_id = 0, verified_position = -1;
    snprintf(property, sizeof(property), "playlist/%zu/id", i);
    if (mpv_get_property(wl->mpv, property, MPV_FORMAT_INT64, &verified_id) < 0 ||
        verified_id != cmd->entry ||
        (!title && (mpv_get_property(wl->mpv, "playlist-playing-pos", MPV_FORMAT_INT64, &verified_position) < 0 ||
        verified_position < 0 || (size_t)verified_position >= state.queue_count ||
        state.queue[verified_position].id != cmd->current))) return -1;
    snprintf(property, sizeof(property), "playlist/%zu/title", i);
    if (title) {
        const char *value = cmd->title;
        if (!value || mpv_set_property(wl->mpv, property, MPV_FORMAT_STRING, &value) < 0)
            return -1;
        char value_title[512];
        return host_string(wl, property, value_title, sizeof(value_title)) && !strcmp(value_title, cmd->title) ? 1 : -1;
    }
    if (cmd->action == PLAYER_QUEUE_REMOVE) {
        char number[32];
        snprintf(number, sizeof(number), "%zu", i);
        return cmd->entry != cmd->current &&
            mpv_command(wl->mpv, (const char *[]){"playlist-remove", number, NULL}) >= 0 ? 1 : -1;
    }
    if (cmd->action != PLAYER_QUEUE_NEXT) return -1;
    return mpv_command(wl->mpv, (const char *[]){"playlist-next", "weak", NULL}) >= 0 ? 1 : -1;
}

static bool host_sponsor_prompt(void *ctx, const char *configured) {
    WaylandApp *wl = ctx;
    if (wl->visible) return false;
    char binding[160];
    snprintf(binding, sizeof(binding), "%s script-message-to %s " TT_SPONSOR_SKIP,
             configured, wl->client_name);
    mpv_command(wl->mpv, (const char *[]){"define-section", "tuitube_sponsor_host", binding, "default", NULL});
    mpv_command(wl->mpv, (const char *[]){"enable-section", "tuitube_sponsor_host", NULL});
    char label[128] = "Sponsor segment";
    mpv_node node = {0};
    if (mpv_get_property(wl->mpv, "input-bindings", MPV_FORMAT_NODE, &node) >= 0) {
        if (node.format == MPV_FORMAT_NODE_ARRAY && node.u.list && node.u.list->num > 0) {
            size_t count = (size_t)node.u.list->num;
            PlayerBinding *rows = calloc(count, sizeof(*rows));
            if (rows) {
                for (size_t i = 0; i < count; i++) {
                    const mpv_node *item = &node.u.list->values[i];
                    rows[i].priority = -1;
                    if (item->format != MPV_FORMAT_NODE_MAP || !item->u.list) continue;
                    const mpv_node_list *map = item->u.list;
                    for (int j = 0; j < map->num; j++) {
                        const char *name = map->keys[j];
                        const mpv_node *value = &map->values[j];
                        if (strcmp(name, "key") == 0 && value->format == MPV_FORMAT_STRING)
                            rows[i].key = value->u.string;
                        else if (strcmp(name, "cmd") == 0 && value->format == MPV_FORMAT_STRING)
                            rows[i].command = value->u.string;
                        else if (strcmp(name, "is_weak") == 0 && value->format == MPV_FORMAT_FLAG)
                            rows[i].weak = value->u.flag != 0;
                        else if (strcmp(name, "priority") == 0 && value->format == MPV_FORMAT_INT64)
                            rows[i].priority = value->u.int64;
                    }
                }
                const char *key = player_sponsor_binding(rows, count, wl->client_name, configured);
                if (key && strlen(key) < 64) snprintf(label, sizeof(label), "Sponsor · %s to skip", key);
                free(rows);
            }
        }
        mpv_free_node_contents(&node);
    }
    mpv_command(wl->mpv, (const char *[]){"show-text", label, "3000", NULL});
    return true;
}

static void host_sponsor_markers(void *ctx, const SponsorSegments *segments, double duration,
                                 long long entry) {
    WaylandApp *wl = ctx;
    mpv_node source = {0};
    if (mpv_get_property(wl->mpv, "chapter-list", MPV_FORMAT_NODE, &source) < 0) return;
    if (source.format != MPV_FORMAT_NODE_ARRAY || !source.u.list ||
        source.u.list->num < 0 || source.u.list->num > 2048) {
        mpv_free_node_contents(&source);
        return;
    }

    size_t count = (size_t)source.u.list->num;
    SponsorChapter *chapters = count ? calloc(count, sizeof(*chapters)) : NULL;
    if (count && !chapters) {
        mpv_free_node_contents(&source);
        return;
    }
    for (size_t i = 0; i < count; i++) {
        chapters[i].time = NAN;
        const mpv_node *value = &source.u.list->values[i];
        if (value->format != MPV_FORMAT_NODE_MAP || !value->u.list) continue;
        const mpv_node_list *map = value->u.list;
        for (int j = 0; j < map->num; j++) {
            const mpv_node *field = &map->values[j];
            if (strcmp(map->keys[j], "time") == 0 && field->format == MPV_FORMAT_DOUBLE)
                chapters[i].time = field->u.double_;
            else if (strcmp(map->keys[j], "title") == 0 && field->format == MPV_FORMAT_STRING)
                chapters[i].title = field->u.string;
        }
    }

    size_t merged_count;
    SponsorChapter *merged = sponsorblock_merge_chapters(segments, duration, chapters, count, &merged_count);
    free(chapters);
    if (merged) {
        struct ChapterNode {
            mpv_node_list map;
            mpv_node fields[2];
        };
        struct ChapterNode *rows = calloc(merged_count, sizeof(*rows));
        mpv_node *values = calloc(merged_count, sizeof(*values));
        if (rows && values) {
            char *keys[] = {"time", "title"};
            for (size_t i = 0; i < merged_count; i++) {
                rows[i].fields[0] = (mpv_node){.format = MPV_FORMAT_DOUBLE, .u.double_ = merged[i].time};
                rows[i].fields[1] = (mpv_node){.format = MPV_FORMAT_STRING, .u.string = (char *)merged[i].title};
                rows[i].map = (mpv_node_list){
                    .num = merged[i].title ? 2 : 1, .values = rows[i].fields, .keys = keys
                };
                values[i] = (mpv_node){.format = MPV_FORMAT_NODE_MAP, .u.list = &rows[i].map};
            }
            PlayerPlayback current = {0};
            if (host_playback_sample(wl, &current, false) && current.entry == entry) {
                mpv_node_list array = {.num = (int)merged_count, .values = values};
                mpv_node result = {.format = MPV_FORMAT_NODE_ARRAY, .u.list = &array};
                mpv_set_property(wl->mpv, "chapter-list", MPV_FORMAT_NODE, &result);
            }
        }
        free(rows);
        free(values);
        sponsorblock_chapters_destroy(merged);
    }
    mpv_free_node_contents(&source);
}

static void host_sponsor_clear(void *ctx) {
    WaylandApp *wl = ctx;
    mpv_command(wl->mpv, (const char *[]){"disable-section", "tuitube_sponsor_host", NULL});
    mpv_command(wl->mpv, (const char *[]){"define-section", "tuitube_sponsor_host", "", NULL});
}

static bool host_sponsor_seek(void *ctx, double end) {
    WaylandApp *wl = ctx;
    char value[64];
    player_sponsor_seek_arg(end, value);
    if (mpv_command(wl->mpv, (const char *[]){"seek", value, "absolute+exact", NULL}) < 0)
        return false;
    mpv_command(wl->mpv, (const char *[]){"show-text", "Sponsor skipped", "1500", NULL});
    return true;
}

static bool host_keep_open(void *ctx, const char *value, bool resume) {
    WaylandApp *wl = ctx;
    const char *args[] = {"set", "file-local-options/keep-open", value, NULL};
    if (mpv_command(wl->mpv, args) < 0) return false;
    if (resume) {
        int paused = 0;
        mpv_set_property(wl->mpv, "pause", MPV_FORMAT_FLAG, &paused);
    }
    return true;
}

static void find_mpv_script_opts_config(mpv_handle *mpv, char *out_file, size_t out_cap) {
    if (!out_file || out_cap == 0) return;
    out_file[0] = '\0';
    if (!mpv) return;
#ifdef MPV_CPLUGIN_DYNAMIC_SYM
    if (!mpv_command_ret || !mpv_free_node_contents) return;
#endif
    const char *args[] = {"expand-path", "~~/script-opts", NULL};
    mpv_node res;
    memset(&res, 0, sizeof(res));
    if (mpv_command_ret(mpv, args, &res) >= 0) {
        if (res.format == MPV_FORMAT_STRING && res.u.string && res.u.string[0]) {
            char *cand = tt_path_join(res.u.string, "tuitube.json");
            if (cand && tt_file_exists(cand) && strlen(cand) < out_cap) {
                snprintf(out_file, out_cap, "%s", cand);
            }
            free(cand);
        }
        mpv_free_node_contents(&res);
    }
}

static bool resolve_plugin_config_dir(mpv_handle *mpv, char *out_dir, size_t out_cap,
                                      char *out_override_cfg, size_t out_override_cap) {
    if (!out_dir || out_cap == 0) return false;
    out_dir[0] = '\0';
    if (out_override_cfg && out_override_cap > 0) out_override_cfg[0] = '\0';

    char *sopts = mpv_get_property_string(mpv, "script-opts");
    if (sopts) {
        bool ok = tt_mpv_parse_script_opt_config_dir(sopts, out_dir, out_cap);
        mpv_free(sopts);
        if (ok) return true;
    }

#ifdef _WIN32
    HMODULE hm = NULL;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(const void *)&s_plugin_anchor, &hm) && hm) {
        wchar_t wdll[4096];
        DWORD n = GetModuleFileNameW(hm, wdll, (DWORD)(sizeof(wdll) / sizeof(wdll[0])));
        if (n > 0 && n < (DWORD)(sizeof(wdll) / sizeof(wdll[0]))) {
            char *dll_path = tt_wide_to_utf8(wdll);
            if (dll_path) {
                char *slash = NULL;
                for (char *p = dll_path; *p; p++) {
                    if (*p == '/' || *p == '\\') slash = p;
                }
                if (slash) {
                    if ((size_t)(slash - dll_path) == 2 &&
                        isalpha((unsigned char)dll_path[0]) && dll_path[1] == ':') {
                        slash[1] = '\0';
                    } else if (slash == dll_path) {
                        slash[1] = '\0';
                    } else {
                        *slash = '\0';
                    }
                    char *marker = tt_path_join(dll_path, "tuitube_portable_mode.txt");
                    bool exists = marker && tt_file_exists(marker);
                    free(marker);
                    if (exists && strlen(dll_path) < out_cap) {
                        snprintf(out_dir, out_cap, "%s", dll_path);
                        free(dll_path);
                        return true;
                    }
                }
                free(dll_path);
            }
        }
    }

    find_mpv_script_opts_config(mpv, out_override_cfg, out_override_cap);

    const char *xdg_cfg = getenv("XDG_CONFIG_HOME");
    const char *appdata = getenv("APPDATA");
    const char *userprofile = getenv("USERPROFILE");
    if (!userprofile || !userprofile[0]) userprofile = getenv("HOME");
    if (!userprofile || !userprofile[0]) userprofile = getenv("TEMP");
    if (!userprofile || !userprofile[0]) userprofile = ".";
    if (xdg_cfg && xdg_cfg[0]) {
        snprintf(out_dir, out_cap, "%s/tuitube", xdg_cfg);
    } else if (appdata && appdata[0]) {
        snprintf(out_dir, out_cap, "%s/tuitube", appdata);
    } else {
        snprintf(out_dir, out_cap, "%s/AppData/Roaming/tuitube", userprofile);
    }
    return true;
#else
    Dl_info dli;
    if (dladdr(&s_plugin_anchor, &dli) != 0 && dli.dli_fname && dli.dli_fname[0]) {
        const char *slash = strrchr(dli.dli_fname, '/');
        if (slash) {
            size_t dir_len = (size_t)(slash - dli.dli_fname);
            if (dir_len == 0) dir_len = 1;
            if (dir_len < out_cap) {
                char so_dir[PATH_MAX];
                if (dir_len < sizeof(so_dir)) {
                    memcpy(so_dir, dli.dli_fname, dir_len);
                    so_dir[dir_len] = '\0';
                    char *marker = tt_path_join(so_dir, "tuitube_portable_mode.txt");
                    bool exists = marker && tt_file_exists(marker);
                    free(marker);
                    if (exists) {
                        snprintf(out_dir, out_cap, "%s", so_dir);
                        return true;
                    }
                }
            }
        }
    }

    find_mpv_script_opts_config(mpv, out_override_cfg, out_override_cap);

    const char *xdg_cfg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (!home || !home[0]) home = "/tmp";
    if (xdg_cfg && xdg_cfg[0]) {
        snprintf(out_dir, out_cap, "%s/tuitube", xdg_cfg);
    } else {
        snprintf(out_dir, out_cap, "%s/.config/tuitube", home);
    }
    return true;
#endif
}

static void sanitize_client_name(const char *raw, char *out, size_t cap) {
    if (!out || cap == 0) return;
    if (!raw || !raw[0]) {
        snprintf(out, cap, "tuitube");
        return;
    }
    size_t j = 0;
    for (size_t i = 0; raw[i] != '\0' && j + 1 < cap; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (isalnum(c) || c == '-' || c == '_') {
            out[j++] = (char)c;
        } else {
            out[j++] = '_';
        }
    }
    out[j] = '\0';
    if (j == 0) snprintf(out, cap, "tuitube");
}

static bool lookup_default_close_win_cmd(mpv_handle *mpv, char *out, size_t out_cap) {
    if (!mpv || !out || out_cap == 0) return false;
    out[0] = '\0';
#ifdef MPV_CPLUGIN_DYNAMIC_SYM
    if (!mpv_get_property || !mpv_free_node_contents) return false;
#endif

    mpv_node bnode;
    memset(&bnode, 0, sizeof(bnode));
    if (mpv_get_property(mpv, "input-bindings", MPV_FORMAT_NODE, &bnode) < 0) {
        return false;
    }

    bool found = false;
    if (bnode.format == MPV_FORMAT_NODE_ARRAY && bnode.u.list) {
        const char *best_cmd = NULL;
        bool best_is_weak = true;
        int64_t best_priority = INT64_MIN;
        bool has_best = false;

        for (int i = 0; i < bnode.u.list->num; i++) {
            const mpv_node *entry = &bnode.u.list->values[i];
            if (entry->format != MPV_FORMAT_NODE_MAP || !entry->u.list) continue;

            const char *key = NULL;
            const char *cmd = NULL;
            const char *section = NULL;
            bool has_priority = false;
            int64_t priority = 0;
            bool is_weak = false;

            const mpv_node_list *map = entry->u.list;
            for (int j = 0; j < map->num; j++) {
                const char *mk = map->keys ? map->keys[j] : NULL;
                const mpv_node *mv = &map->values[j];
                if (!mk) continue;
                if (strcmp(mk, "key") == 0 && mv->format == MPV_FORMAT_STRING) {
                    key = mv->u.string;
                } else if (strcmp(mk, "cmd") == 0 && mv->format == MPV_FORMAT_STRING) {
                    cmd = mv->u.string;
                } else if (strcmp(mk, "section") == 0 && mv->format == MPV_FORMAT_STRING) {
                    section = mv->u.string;
                } else if (strcmp(mk, "priority") == 0 && mv->format == MPV_FORMAT_INT64) {
                    has_priority = true;
                    priority = mv->u.int64;
                } else if (strcmp(mk, "is_weak") == 0 && mv->format == MPV_FORMAT_FLAG) {
                    is_weak = (mv->u.flag != 0);
                }
            }

            if (!key || tt_strcasecmp(key, "CLOSE_WIN") != 0) continue;
            if (section && section[0] != '\0' && strcmp(section, "default") != 0) continue;
            if (!cmd || !cmd[0]) continue;
            if (has_priority && priority < 0) continue;

            bool bad_nl = false;
            for (const char *p = cmd; *p != '\0'; p++) {
                if (*p == '\n' || *p == '\r') {
                    bad_nl = true;
                    break;
                }
            }
            if (bad_nl) continue;

            const char *tstart = cmd;
            while (*tstart == ' ' || *tstart == '\t') tstart++;
            size_t tlen = strlen(tstart);
            while (tlen > 0 && (tstart[tlen - 1] == ' ' || tstart[tlen - 1] == '\t')) tlen--;
            if (tlen == 0) continue;
            if (tlen == 6 && tt_strncasecmp(tstart, "ignore", 6) == 0) continue;

            if (!has_best ||
                (!is_weak && best_is_weak) ||
                (is_weak == best_is_weak && priority >= best_priority)) {
                best_cmd = cmd;
                best_is_weak = is_weak;
                best_priority = priority;
                has_best = true;
            }
        }

        if (has_best && best_cmd) {
            int n = snprintf(out, out_cap, "%s", best_cmd);
            if (n >= 0 && (size_t)n < out_cap) {
                found = true;
            } else {
                out[0] = '\0';
            }
        }
    }

    mpv_free_node_contents(&bnode);
    return found;
}

static void setup_input_sections(WaylandApp *wl, const TuiTubeConfig *cfg) {
    const char *cname = wl->client_name;

    StrBuf def_sb;
    sb_init(&def_sb);
    sb_appendf(&def_sb, "F12 script-binding %s/toggle\n", cname);
    const char *def_cmd[] = {"define-section", "tuitube_default", def_sb.data ? def_sb.data : "", "default", NULL};
    mpv_command(wl->mpv, def_cmd);
    sb_free(&def_sb);

    const char *en_def_cmd[] = {"enable-section", "tuitube_default", NULL};
    mpv_command(wl->mpv, en_def_cmd);

    char close_cmd[512];
    lookup_default_close_win_cmd(wl->mpv, close_cmd, sizeof(close_cmd));

    StrBuf ov_sb;
    sb_init(&ov_sb);
    config_build_mpv_overlay_section(cfg, cname, close_cmd[0] ? close_cmd : NULL, &ov_sb);

    const char *ov_cmd[] = {"define-section", "tuitube_overlay", ov_sb.data ? ov_sb.data : "", "force", NULL};
    mpv_command(wl->mpv, ov_cmd);
    sb_free(&ov_sb);
}

static bool has_binding_suffix(const char *arg, const char *suffix) {
    if (!arg || !suffix) return false;
    if (strcmp(arg, suffix) == 0) return true;
    size_t alen = strlen(arg);
    size_t slen = strlen(suffix);
    if (alen > slen + 1 && arg[alen - slen - 1] == '/' &&
        strcmp(arg + (alen - slen), suffix) == 0) {
        return true;
    }
    return false;
}

static void handle_client_message(WaylandApp *wl, const mpv_event_client_message *msg) {
    if (!wl || !msg || msg->num_args < 1 || !msg->args || !msg->args[0]) return;
    const char *cmd = msg->args[0];

    if (strcmp(cmd, TT_SPONSOR_SKIP) == 0 && msg->num_args == 1) {
        if (!wl->visible) app_skip_sponsor(wl->app);
        return;
    }
    if (strcmp(cmd, "tuitube-toggle") == 0) {
        mpv_overlay_set_visible(wl, !wl->visible);
        return;
    }
    if (strcmp(cmd, "tuitube-open") == 0) {
        mpv_overlay_set_visible(wl, true);
        return;
    }
    if (strcmp(cmd, "tuitube-close") == 0) {
        mpv_overlay_set_visible(wl, false);
        return;
    }

    if (strcmp(cmd, "key-binding") == 0 && msg->num_args >= 3 && msg->args[1] && msg->args[2]) {
        const char *bname = msg->args[1];
        const char *state = msg->args[2];

        if (has_binding_suffix(bname, "toggle")) {
            if (state[0] == 'd' || state[0] == 'p') {
                mpv_overlay_set_visible(wl, !wl->visible);
            }
            return;
        }

        if (!wl->visible || !wl->app || !wl->app->ui) return;
        if (has_binding_suffix(bname, "noop")) return;

        if (has_binding_suffix(bname, "mouse_move")) {
            mpv_node mnode;
            memset(&mnode, 0, sizeof(mnode));
            if (mpv_get_property(wl->mpv, "mouse-pos", MPV_FORMAT_NODE, &mnode) >= 0) {
                update_mouse_pos_node(wl, &mnode);
                mpv_free_node_contents(&mnode);
            }
            return;
        }

        if (has_binding_suffix(bname, "mouse_leave")) {
            if (state[0] == 'd' || state[0] == 'p') {
                ui_on_pointer_leave(wl->app->ui);
            }
            return;
        }

        if (has_binding_suffix(bname, "input") && msg->num_args >= 5) {
            TtMpvKeyEvent kev;
            const char *kname = msg->args[3];
            const char *ktext = msg->args[4];
            const char *scale = (msg->num_args >= 6) ? msg->args[5] : NULL;
            if (!tt_mpv_parse_key_event(state, kname, ktext, scale, &kev)) {
                return;
            }

            sync_input_geometry(wl);
            double mx = 0.0, my = 0.0;
            if (wl->osd_w > 0 && wl->osd_h > 0 && wl->logical_w > 0 && wl->logical_h > 0) {
                mx = wl->mouse_phys_x * ((double)wl->logical_w / (double)wl->osd_w);
                my = wl->mouse_phys_y * ((double)wl->logical_h / (double)wl->osd_h);
            }

            UiState *ui = wl->app->ui;
            if (kev.kind == TT_MPV_INPUT_BUTTON) {
                ui_on_pointer_button(ui, (TtMouseButton)kev.mouse_btn,
                                     kev.pressed, kev.double_click, mx, my);
                if (kev.is_press_pulse) {
                    ui_on_pointer_button(ui, (TtMouseButton)kev.mouse_btn,
                                         false, false, mx, my);
                }
            } else if (kev.kind == TT_MPV_INPUT_WHEEL) {
                ui_on_pointer_axis(ui, kev.wheel_dx, kev.wheel_dy);
            } else if (kev.kind == TT_MPV_INPUT_KEY) {
                if (kev.pressed && kev.keysym == XKB_KEY_Escape && kev.mods == 0 &&
                    !ui_can_escape_internally(ui)) {
                    mpv_overlay_set_visible(wl, false);
                } else {
                    ui_on_key(ui, kev.mods, (xkb_keysym_t)kev.keysym,
                              kev.utf8[0] ? kev.utf8 : NULL, kev.pressed);
                }
            }
        }
    }
}

static void mpv_wakeup_cb(void *d) {
    WaylandApp *wl = d;
#ifdef _WIN32
    if (!wl || !wl->wakeup_event) return;
    SetEvent(wl->wakeup_event);
#else
    if (!wl || wl->wakeup_pipe[1] < 0) return;
    char b = 1;
    ssize_t r = write(wl->wakeup_pipe[1], &b, 1);
    (void)r;
#endif
}

/* Read the original path without PlayerPlayback's fixed-size path buffer. */
static void reconcile_host_file(WaylandApp *wl) {
    if (!wl->app) return;
    int64_t position = -1, confirmed_position = -1, entry = 0, confirmed_entry = 0;
    double time_pos;
    char property[64];
    char *path = NULL;
    if (mpv_get_property(wl->mpv, "playlist-playing-pos", MPV_FORMAT_INT64, &position) < 0 ||
        position < 0) return;
    snprintf(property, sizeof(property), "playlist/%lld/id", (long long)position);
    if (mpv_get_property(wl->mpv, property, MPV_FORMAT_INT64, &entry) < 0 || entry <= 0)
        return;
    bool loaded = mpv_get_property(wl->mpv, "path", MPV_FORMAT_STRING, &path) >= 0 && path &&
        mpv_get_property(wl->mpv, "time-pos", MPV_FORMAT_DOUBLE, &time_pos) >= 0 &&
        mpv_get_property(wl->mpv, "playlist-playing-pos", MPV_FORMAT_INT64, &confirmed_position) >= 0 &&
        confirmed_position == position &&
        mpv_get_property(wl->mpv, property, MPV_FORMAT_INT64, &confirmed_entry) >= 0 &&
        confirmed_entry == entry;
    if (loaded) app_host_file_loaded(wl->app, entry, path);
    mpv_free(path);
}

static void drain_mpv_events(WaylandApp *wl) {
    for (;;) {
        mpv_event *ev = mpv_wait_event(wl->mpv, 0);
        if (!ev || ev->event_id == MPV_EVENT_NONE) break;

        PlayerFeedback *f = wl->feedback;
        if (f) {
            if (ev->event_id == MPV_EVENT_START_FILE && ev->data) {
                mpv_event_start_file *start = ev->data;
                player_feedback_start(f, start->playlist_entry_id, player_clock_ms());
                host_feedback(wl, f);
            } else if (ev->event_id == MPV_EVENT_END_FILE && ev->data) {
                mpv_event_end_file *end = ev->data;
                player_feedback_end(f, end->playlist_entry_id, end->reason == MPV_END_FILE_REASON_ERROR,
                                    player_clock_ms());
            } else if (ev->event_id == MPV_EVENT_LOG_MESSAGE && ev->data) {
                mpv_event_log_message *log = ev->data;
                player_feedback_log(f, log->prefix, log->level, log->text);
            } else if (ev->event_id == MPV_EVENT_FILE_LOADED) {
                player_feedback_loaded(f);
            } else if (ev->event_id == MPV_EVENT_QUEUE_OVERFLOW || ev->event_id == MPV_EVENT_SHUTDOWN) {
                player_feedback_cancel(f);
            }
        }
        if (ev->event_id == MPV_EVENT_SHUTDOWN) {
            TT_DIAG("INFO", "mpv", "shutdown.requested", "source=host");
            wl->quit = true;
            break;
        }

        if (ev->event_id == MPV_EVENT_START_FILE || ev->event_id == MPV_EVENT_END_FILE) {
            app_host_file_invalidated(wl->app);
        } else if (ev->event_id == MPV_EVENT_QUEUE_OVERFLOW) {
            TT_DIAG("WARN", "mpv", "queue.overflow", "source=host");
            app_host_file_invalidated(wl->app);
            reconcile_host_file(wl);
        } else if (ev->event_id == MPV_EVENT_FILE_LOADED) {
            reconcile_host_file(wl);
        } else if (ev->event_id == MPV_EVENT_PROPERTY_CHANGE && ev->data) {
            mpv_event_property *prop = ev->data;
            if (ev->reply_userdata == OBS_OSD_W && prop->format == MPV_FORMAT_INT64 && prop->data) {
                int nw = (int)(*(int64_t *)prop->data);
                if (nw != wl->osd_w) {
                    wl->osd_w = nw;
                    if (wl->visible) wl->dirty = true;
                }
            } else if (ev->reply_userdata == OBS_OSD_H && prop->format == MPV_FORMAT_INT64 && prop->data) {
                int nh = (int)(*(int64_t *)prop->data);
                if (nh != wl->osd_h) {
                    wl->osd_h = nh;
                    if (wl->visible) wl->dirty = true;
                }
            } else if (ev->reply_userdata == OBS_HIDPI && prop->format == MPV_FORMAT_DOUBLE && prop->data) {
                double ns = *(double *)prop->data;
                if (isfinite(ns) && ns > 0.0 && ns != wl->hidpi_scale) {
                    wl->hidpi_scale = ns;
                    if (wl->visible) wl->dirty = true;
                }
            } else if (ev->reply_userdata == OBS_MOUSE && prop->format == MPV_FORMAT_NODE && prop->data) {
                update_mouse_pos_node(wl, (const mpv_node *)prop->data);
            }
        } else if (ev->event_id == MPV_EVENT_CLIENT_MESSAGE && ev->data) {
            handle_client_message(wl, (const mpv_event_client_message *)ev->data);
        }
    }
}

TT_MPV_EXPORT int mpv_open_cplugin(mpv_handle *mpv) {
#ifdef _WIN32
    TT_DIAG("INFO", "mpv", "startup", "version=%s platform=windows build=debug", TT_VERSION);
#else
    TT_DIAG("INFO", "mpv", "startup", "version=%s platform=linux build=debug", TT_VERSION);
#endif
#ifdef MPV_CPLUGIN_DYNAMIC_SYM
    if (!mpv_wait_event || !mpv_command || !mpv_command_node) {
        TT_DIAG("ERROR", "mpv", "startup.failed", "stage=dynamic_symbols");
        return -1;
    }
#endif
    if (!mpv) {
        TT_DIAG("ERROR", "mpv", "startup.failed", "stage=null_handle");
        return -1;
    }

#ifdef _WIN32
    InitOnceExecuteOnce(&g_curl_once, plugin_curl_init_once_cb, NULL, NULL);
#else
    pthread_once(&g_curl_once, plugin_curl_init_once);
#endif
    if (!g_curl_ok) {
        TT_DIAG("ERROR", "mpv", "startup.failed", "stage=libcurl_init");
        return -1;
    }

    WaylandApp wl;
    memset(&wl, 0, sizeof(wl));
    wl.mpv = mpv;
    wl.hidpi_scale = 1.0;
#ifdef _WIN32
    wl.wakeup_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!wl.wakeup_event) {
        TT_DIAG("ERROR", "mpv", "startup.failed", "stage=wakeup_create");
        return -1;
    }
#else
    wl.fb_fd = -1;
    wl.wakeup_pipe[0] = -1;
    wl.wakeup_pipe[1] = -1;

    if (pipe2(wl.wakeup_pipe, O_NONBLOCK | O_CLOEXEC) != 0) {
        TT_DIAG("ERROR", "mpv", "startup.failed", "stage=wakeup_create");
        return -1;
    }
#endif

    sanitize_client_name(mpv_client_name(mpv), wl.client_name, sizeof(wl.client_name));

    char cfg_dir[PATH_MAX] = {0};
    char override_cfg_file[PATH_MAX] = {0};
    resolve_plugin_config_dir(mpv, cfg_dir, sizeof(cfg_dir),
                              override_cfg_file, sizeof(override_cfg_file));

    AppState app;
    if (!app_init_ex(&app, cfg_dir, override_cfg_file[0] ? override_cfg_file : NULL,
                     &wl, mpv_host_play_video, &wl, "mpv")) {
        TT_DIAG("ERROR", "mpv", "startup.failed", "stage=app_init");
#ifdef _WIN32
        CloseHandle(wl.wakeup_event);
#else
        close(wl.wakeup_pipe[0]);
        close(wl.wakeup_pipe[1]);
#endif
        return -1;
    }
    wl.app = &app;
    app.host = (AppHostPlayback){
        .sample = host_playback_sample,
        .keep_open = host_keep_open,
        .advance = mpv_host_advance,
        .load_entry = host_load_entry,
        .feedback = host_feedback,
        .show = host_show,
        .replay = host_replay,
        .queue = host_queue,
        .sponsor_prompt = host_sponsor_prompt,
        .sponsor_clear = host_sponsor_clear,
        .sponsor_markers = host_sponsor_markers,
        .sponsor_seek = host_sponsor_seek,
    };

    mpv_observe_property(mpv, OBS_OSD_W, "osd-width", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, OBS_OSD_H, "osd-height", MPV_FORMAT_INT64);
    mpv_observe_property(mpv, OBS_HIDPI, "display-hidpi-scale", MPV_FORMAT_DOUBLE);

    setup_input_sections(&wl, &app.cfg);
    mpv_set_wakeup_callback(mpv, mpv_wakeup_cb, &wl);
    TT_DIAG("INFO", "mpv", "startup.complete", "stage=ready");
    drain_mpv_events(&wl);
    reconcile_host_file(&wl);

#ifdef _WIN32
    HANDLE notify_h = (HANDLE)app_notify_handle(&app);
#else
    int notify_fd = app_notify_fd(&app);
#endif

    while (!wl.quit) {
        drain_mpv_events(&wl);
        if (wl.quit) break;

        app_poll_downloads(&app);
        bool tracking = app_poll_playback(&app);
        mpv_overlay_render_if_needed(&wl);

#ifdef _WIN32
        HANDLE handles[2];
        DWORD hcount = 0;
        handles[hcount++] = wl.wakeup_event;
        if (notify_h) {
            handles[hcount++] = notify_h;
        }
        DWORD timeout_ms = tracking ? TT_PLAYBACK_POLL_MS :
            ((player_get_active_download_summary(NULL, NULL, 0) > 0) ? 250u : INFINITE);
        DWORD wr = WaitForMultipleObjects(hcount, handles, FALSE, timeout_ms);
        if (wr == WAIT_FAILED) {
#ifdef TT_DIAGNOSTICS
            DWORD error = GetLastError();
            TT_DIAG("ERROR", "mpv", "wait.failed", "error=%lu", (unsigned long)error);
#endif
            break;
        }
        if (notify_h && ((hcount > 1 && wr == WAIT_OBJECT_0 + 1) ||
                         WaitForSingleObject(notify_h, 0) == WAIT_OBJECT_0)) {
            app_process_async_results(&app);
            if (!wl.visible) {
                ui_release_hidden_caches(app.ui);
                trim_process_heap();
            }
        }
        app_poll_downloads(&app);
#else
        struct pollfd pfds[2];
        nfds_t nfds = 0;
        pfds[nfds].fd = wl.wakeup_pipe[0];
        pfds[nfds].events = POLLIN;
        pfds[nfds].revents = 0;
        nfds++;

        if (notify_fd >= 0) {
            pfds[nfds].fd = notify_fd;
            pfds[nfds].events = POLLIN;
            pfds[nfds].revents = 0;
            nfds++;
        }

        int timeout_ms = tracking ? TT_PLAYBACK_POLL_MS :
            ((player_get_active_download_summary(NULL, NULL, 0) > 0) ? 250 : -1);
        int pr = poll(pfds, nfds, timeout_ms);
        if (pr < 0) {
            if (errno == EINTR) continue;
            TT_DIAG("ERROR", "mpv", "wait.failed", "error=%d", errno);
            break;
        }

        if (pfds[0].revents & POLLIN) {
            char drain[64];
            while (read(wl.wakeup_pipe[0], drain, sizeof(drain)) > 0) {
            }
        }
        if (nfds > 1 && (pfds[1].revents & POLLIN)) {
            app_process_async_results(&app);
            if (!wl.visible) {
                ui_release_hidden_caches(app.ui);
                trim_process_heap();
            }
        }
        app_poll_downloads(&app);
#endif
    }

    mpv_set_wakeup_callback(mpv, NULL, NULL);
    mpv_overlay_set_visible(&wl, false);
    if (!wl.quit) {
        mpv_unobserve_property(mpv, OBS_OSD_W);
        mpv_unobserve_property(mpv, OBS_OSD_H);
        mpv_unobserve_property(mpv, OBS_HIDPI);
    }
    app_destroy(&app);
#ifdef _WIN32
    CloseHandle(wl.wakeup_event);
#else
    close(wl.wakeup_pipe[0]);
    close(wl.wakeup_pipe[1]);
#endif
    TT_DIAG("INFO", "mpv", "shutdown.complete", "reason=%s", wl.quit ? "shutdown" : "wait_failed");
    return 0;
}
