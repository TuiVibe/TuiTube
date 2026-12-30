#include "ui.h"
#include "player.h"
#include "util.h"

#include <ctype.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <fontconfig/fontconfig.h>
#include <fontconfig/fcfreetype.h>
#endif
#include <math.h>
#include <pango/pangocairo.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SP_XS 4.0
#define SP_SM 8.0
#define SP_MD 12.0
#define SP_LG 16.0
#define SP_XL 24.0

typedef struct {
    double x, y, w, h;
} Rect;

typedef enum {
    FOCUS_SEARCH = 0,
    FOCUS_LIST,
    FOCUS_DETAIL
} FocusZone;

typedef enum {
    ICON_NONE = 0,
    ICON_BACK,
    ICON_SEARCH,
    ICON_CLEAR,
    ICON_SLIDERS,
    ICON_RSS,
    ICON_STAR,
    ICON_STAR_FILLED,
    ICON_HISTORY,
    ICON_HELP,
    ICON_SETTINGS,
    ICON_PLAY,
    ICON_DOWNLOAD,
    ICON_CHANNEL,
    ICON_SPARKLE,
    ICON_COPY,
    ICON_RETRY,
    ICON_PLAYLIST
} UiIcon;

typedef enum {
    HIT_NONE = 0,
    HIT_CSD_MIN,
    HIT_CSD_MAX,
    HIT_CSD_CLOSE,
    HIT_CSD_TITLEBAR,
    HIT_BTN_BACK,
    HIT_BTN_SEARCH_CLEAR,
    HIT_SEARCH_BOX,
    HIT_BTN_GO,
    HIT_BTN_FILTERS,
    HIT_BTN_FEED,
    HIT_BTN_FAVS,
    HIT_BTN_HISTORY,
    HIT_BTN_HELP,
    HIT_BTN_SETTINGS,
    HIT_BTN_SORT,
    HIT_BTN_TYPE,
    HIT_BTN_LIVE,
    HIT_BTN_CHAN_VIDEOS,
    HIT_BTN_CHAN_LIVE,
    HIT_BTN_CHAN_PLAYLISTS,
    HIT_BTN_CHAN_SORT,
    HIT_BTN_SEARCH_YOUTUBE,
    HIT_CHANNEL_SEARCH_BOX,
    HIT_BTN_CHANNEL_CLEAR,
    HIT_BTN_CHANNEL_GO,
    HIT_BTN_CHANNEL_CLOSE,
    HIT_BTN_NEXT_PAGE,
    HIT_BTN_RETRY,
    HIT_NOW_PLAYING,
    HIT_SPLITTER,
    HIT_SCROLLBAR,
    HIT_LIST_ITEM,
    HIT_LIST_AREA,
    HIT_DETAIL_THUMB,
    HIT_DETAIL_AUTHOR,
    HIT_DETAIL_TITLE,
    HIT_DETAIL_DESCRIPTION,
    HIT_ACT_PLAY,
    HIT_ACT_AUTOPLAY,
    HIT_ACT_PLAYLIST,
    HIT_ACT_DOWNLOAD,
    HIT_ACT_CHANNEL,
    HIT_ACT_RECOMMENDED,
    HIT_ACT_FAVORITE,
    HIT_ACT_COPY_URL,
    HIT_DESC_SCROLLBAR,
    HIT_DESC_LINK,
    HIT_RIGHT_PANE,
    HIT_CTX_ITEM,
    HIT_CTX_MENU,
    HIT_HELP_CLOSE,
    HIT_HELP_MODAL,
    HIT_HELP_BACKDROP
} HitId;

typedef enum {
    CTX_ACT_PLAY = 0,
    CTX_ACT_PLAY_NEXT,
    CTX_ACT_PLAYLIST,
    CTX_ACT_NEW_WINDOW,
    CTX_ACT_DOWNLOAD,
    CTX_ACT_CHANNEL,
    CTX_ACT_RECOMMENDED,
    CTX_ACT_FAVORITE,
    CTX_ACT_COPY_URL,
    CTX_ACT_COPY_TITLE,
    CTX_ACT_COPY_DESC,
    CTX_ACT_COPY_SELECTION,
    CTX_ACT_MARK_WATCHED,
    CTX_ACT_REMOVE_HISTORY
} CtxAction;

static void detail_selection_clear_state(UiState *ui);

enum {
    TEXT_SELECTION_NONE = 0,
    TEXT_SELECTION_TITLE = 1,
    TEXT_SELECTION_DESCRIPTION = 2
};

enum { CTX_MENU_CAP = 12 };

typedef struct {
    bool open;
    bool detail;
    size_t row;
    uint64_t session;
    long long entry;
    char video_id[sizeof(((MediaItem *)0)->id)];
    double x;
    double y;
    CtxAction actions[CTX_MENU_CAP];
    char labels[CTX_MENU_CAP][48];
    UiIcon icons[CTX_MENU_CAP];
    bool separator_before[CTX_MENU_CAP];
    int selection_field;
    size_t selection_start;
    size_t selection_end;
    size_t selection_source_len;
    uint64_t selection_source_hash;
    char selection_item_id[sizeof(((MediaItem *)0)->id)];
    Rect item_rects[CTX_MENU_CAP];
    Rect box;
    size_t count;
    ssize_t hover_idx;
    size_t keyboard_idx;
} CtxMenu;

typedef struct {
    bool has_csd;
    bool compact_toolbar;
    Rect csd_bar, csd_min, csd_max, csd_close;
    Rect toolbar, toolbar_sep;
    Rect btn_back, search_box, btn_search_clear;
    Rect btn_go, btn_filters, btn_feed, btn_favs, btn_history, btn_help, btn_settings;
    Rect filter_bar, btn_sort, btn_type, btn_live;
    Rect channel_bar, channel_scope;
    Rect btn_chan_videos, btn_chan_live, btn_chan_playlists, btn_chan_sort, btn_search_youtube;
    Rect channel_search_box, btn_channel_clear, btn_channel_go, btn_channel_close;
    bool channel_search_input;
    Rect left_pane, left_header, btn_next_page, list_area, scrollbar;
    Rect btn_retry;
    Rect splitter;
    Rect right_pane;
    Rect detail_thumb, detail_title, detail_author;
    Rect act_play, act_autoplay, act_playlist, act_download, act_channel, act_recommended, act_fav, act_copy;
    Rect desc_area, desc_scrollbar;
    Rect status_bar, now_playing;
    Rect help_modal_box, help_close_btn;
} Layout;

static void update_detail_selection(UiState *ui, const Layout *L, double x, double y);

typedef enum { SETTINGS_CLOSED, SETTINGS_PREVIEW, SETTINGS_CONFIRM, SETTINGS_SAVED } SettingsMode;

typedef enum {
    ROW_QUALITY, ROW_CODEC, ROW_SPONSOR, ROW_REUSE_PLAYER,
    ROW_HIDE_SHORTS, ROW_HIDE_MEMBERS_ONLY, ROW_ORIGINAL_TITLES, ROW_SINGLE_CLICK, ROW_INFINITE,
    ROW_HISTORY, ROW_DIM,
    ROW_THEME, ROW_SCALE, ROW_FONT, ROW_THUMB, ROW_METADATA,
    ROW_FEED_HIDE_SHORTS, ROW_FEED_AGE, ROW_FEED_LIMIT,
    ROW_PLAYBACK_OSD, ROW_AUTO_RETRY, ROW_COUNT
} SettingsRow;
_Static_assert(ROW_COUNT <= sizeof(unsigned) * CHAR_BIT, "Settings row mask overflow");

typedef struct {
    double scale;
    int font, thumb;
    char *theme;
    int options[ROW_COUNT];
} SettingsValues;

typedef struct {
    SettingsMode mode;
    SettingsValues original;
    int pending_quality, pending_codec, pending_sponsor, original_codec;
    bool pending_history, codec_locked;
    char *original_format, *original_age;
    int pending[ROW_COUNT];
    Theme palette;
    double list_scroll, desc_scroll;
    double scroll, max_scroll;
    int focus, pressed;
    bool dropdown, editing_number, select_number, invalid_number, theme_locked;
    int option, option_offset;
    char number[4];
    bool reveal;
    ConfigSavePlan plan;
    StrBuf message;
    PangoLayout *message_layout;
    double message_width, message_font;
} SettingsPanel;

typedef struct {
    Rect box, body, heading, back, save;
    double row, row_content, control, pad, text_scale;
} SettingsLayout;

typedef struct UiPlaying {
    struct UiPlaying *next;
    uint64_t session;
    char *id, *title;
} UiPlaying;

enum { TEXT_RENDER_CAP = 128, TEXT_MEASURE_CAP = 64, TEXT_FONT_CAP = 16 };
typedef struct {
    double size;
    PangoWeight weight;
    int width;
    PangoAlignment align;
    bool title;
} TextStyle;
typedef struct {
    PangoLayout *layout;
    TextStyle style;
    size_t bytes;
    uint64_t used;
} TextRenderEntry;
typedef struct {
    char *text;
    double size;
    PangoWeight weight;
    int w, h;
    size_t bytes;
    uint64_t used;
} TextMeasureEntry;
typedef struct {
    PangoFontDescription *desc;
    double size;
    PangoWeight weight;
    uint64_t used;
} TextFontEntry;
typedef struct {
    TextRenderEntry render[TEXT_RENDER_CAP];
    TextMeasureEntry measure[TEXT_MEASURE_CAP];
    TextFontEntry fonts[TEXT_FONT_CAP];
    size_t render_bytes, measure_bytes;
    uint64_t clock;
    guint context_serial;
    PangoContext *measure_context; /* borrowed from measure_pl */
    double measure_resolution;
    cairo_font_options_t *measure_options;
} TextCache;

struct UiState {
    TuiTubeConfig *cfg;
    WaylandApp *wl;
    ThumbCache *thumbs;
    FavoriteList *favs;
    HistoryList *history;
    UiCallbacks cbs;
    void *user_ctx;

    int win_w;
    int win_h;

    char *font_family;
#ifdef _WIN32
    wchar_t *win_loaded_font_path;
#endif
    PangoLayout *measure_pl;
    TextCache *text_cache;
    PangoLayout *detail_title_layout;
    PangoLayout *detail_desc_layout;
    double detail_layout_scale;

    /* The existing editor operates on the focused input; park the other draft. */
    struct {
        char *buf;
        size_t len, cap, cursor;
        bool sel_all;
        double tx;
    } other_search;
    bool editing_channel;
    bool channel_search_open;
    bool channel_search_saved_scroll;
    double channel_search_scroll;
    char *search_buf;
    size_t search_len;
    size_t search_cap;
    size_t search_cursor;
    bool search_sel_all;
    double last_search_tx;

    char *ime_preedit;
    size_t ime_preedit_len;
    int32_t ime_cursor_begin;
    int32_t ime_cursor_end;

    FocusZone focus_zone;
    HitId focus_id;
    ssize_t focus_link;
    char focus_item_id[sizeof(((MediaItem *)0)->id)];
    bool focus_invalidated;
    bool restore_focus_pending;
    bool keyboard_hints;
    FocusZone modal_zone;
    HitId modal_focus;
    ssize_t modal_link;
    char modal_item_id[sizeof(((MediaItem *)0)->id)];
    bool show_filters;
    SearchFilter filter;

    UiViewKind view_kind;
    bool can_go_back;
    bool show_channel_tabs;
    ChannelTab channel_tab;
    ChannelSort channel_sort;
    char channel_query[512];
    bool busy;
    char error_text[256];

    MediaList list;
    ssize_t selected_idx;
    ssize_t hover_idx;
    MediaItem detail_item;
    bool has_detail_item;

    double list_scroll_y;
    double desc_scroll_y;
    double desc_max_scroll;
    TtTextSpan desc_link_spans[64];
    size_t desc_link_count;
    TtLinkRect desc_link_rects[512];
    size_t desc_link_rect_count;
    char *desc_link_cache_text;
    double desc_link_cache_w;
    double desc_link_cache_dh;
    ssize_t hover_desc_link;
    bool loading_more;

    char status_text[256];
    UiPlaying *playing;

    double ptr_x;
    double ptr_y;
    HitId hover_id;
    HitId pressed_id;
    uint64_t pressed_session, key_session;
    xkb_keysym_t playing_key;
    bool dragging_splitter;
    double splitter_drag_offset;
    bool dragging_scrollbar;
    double scrollbar_drag_offset;
    bool dragging_desc_scrollbar;
    double desc_sb_drag_offset;

    int text_selection_field;
    size_t text_selection_anchor;
    size_t text_selection_extent;
    size_t text_selection_source_len;
    uint64_t text_selection_source_hash;
    char text_selection_item_id[sizeof(((MediaItem *)0)->id)];
    bool text_selection_dragging;
    bool text_selection_moved;
    bool text_selection_pending_link;
    ssize_t text_selection_link;
    double text_selection_press_x;
    double text_selection_press_y;

    SettingsPanel settings;
    bool show_help;
    double help_scroll_y;
    double help_max_scroll;
    double help_body_height;
    CtxMenu ctx_menu;

    Layout last_layout;
    bool has_last_layout;

    char **inflight_keys;
    size_t inflight_count;
    size_t inflight_cap;
    char **failed_keys;
    size_t failed_count;
    size_t failed_cap;
};

static bool validate_focus(UiState *ui);
static bool rect_inside(Rect r, Rect clip);
static bool control_enabled(const UiState *ui, HitId id);
static bool desc_link_visible(const UiState *ui, ssize_t link);

static void detail_layout_cache_clear(UiState *ui) {
    if (!ui) return;
    g_clear_object(&ui->detail_title_layout);
    g_clear_object(&ui->detail_desc_layout);
    ui->detail_layout_scale = 0.0;
}

static bool pt_in_rect(double x, double y, Rect r) {
    return r.w > 0 && r.h > 0 && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static void set_cairo_color(cairo_t *cr, ColorRGBA c, double alpha_mult) {
    cairo_set_source_rgba(cr, c.r / 255.0, c.g / 255.0, c.b / 255.0,
                          (c.a / 255.0) * alpha_mult);
}

static ColorRGBA mix_color(ColorRGBA a, ColorRGBA b, double t) {
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    ColorRGBA out;
    out.r = (uint8_t)lround(a.r * (1.0 - t) + b.r * t);
    out.g = (uint8_t)lround(a.g * (1.0 - t) + b.g * t);
    out.b = (uint8_t)lround(a.b * (1.0 - t) + b.b * t);
    out.a = (uint8_t)lround(a.a * (1.0 - t) + b.a * t);
    return out;
}

static double align4(double v) {
    return ceil(v / 4.0) * 4.0;
}

static void logical_viewport(const UiState *ui, double *out_w, double *out_h) {
    double sc = config_effective_ui_scale(ui->cfg);
    double raw_w = ui->win_w > 0 ? (double)ui->win_w : 1024.0;
    double raw_h = ui->win_h > 0 ? (double)ui->win_h : 640.0;
    *out_w = raw_w / sc;
    *out_h = raw_h / sc;
}

static void draw_rounded_rect(cairo_t *cr, Rect r, double rad) {
    if (r.w <= 0 || r.h <= 0) return;
    double rx = rad;
    if (rx * 2.0 > r.w) rx = r.w / 2.0;
    if (rx * 2.0 > r.h) rx = r.h / 2.0;
    cairo_new_sub_path(cr);
    cairo_arc(cr, r.x + r.w - rx, r.y + rx, rx, -M_PI / 2.0, 0);
    cairo_arc(cr, r.x + r.w - rx, r.y + r.h - rx, rx, 0, M_PI / 2.0);
    cairo_arc(cr, r.x + rx, r.y + r.h - rx, rx, M_PI / 2.0, M_PI);
    cairo_arc(cr, r.x + rx, r.y + rx, rx, M_PI, 3.0 * M_PI / 2.0);
    cairo_close_path(cr);
}

static PangoFontDescription *make_font_desc_w(const UiState *ui, double scale_mult, PangoWeight weight) {
    PangoFontDescription *desc = pango_font_description_new();
    pango_font_description_set_family(desc, ui->font_family ? ui->font_family : "Sans");
    double sz = (double)ui->cfg->font_size * scale_mult;
    if (sz < 7.0) sz = 7.0;
    pango_font_description_set_absolute_size(desc, sz * PANGO_SCALE);
    pango_font_description_set_weight(desc, weight);
    return desc;
}

static PangoFontDescription *make_font_desc(const UiState *ui, double scale_mult, bool bold) {
    return make_font_desc_w(ui, scale_mult, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
}

static double text_font_size(const UiState *ui, double mult) {
    double size = ui->cfg->font_size * mult;
    return (size < 7.0 ? 7.0 : size) * PANGO_SCALE;
}

static void text_cache_clear(TextCache *cache) {
    if (!cache) return;
    for (size_t i = 0; i < TEXT_RENDER_CAP; ++i) g_clear_object(&cache->render[i].layout);
    for (size_t i = 0; i < TEXT_MEASURE_CAP; ++i) free(cache->measure[i].text);
    for (size_t i = 0; i < TEXT_FONT_CAP; ++i)
        if (cache->fonts[i].desc) pango_font_description_free(cache->fonts[i].desc);
    if (cache->measure_options) cairo_font_options_destroy(cache->measure_options);
    memset(cache, 0, sizeof(*cache));
}

/* The public-to-this-file font builders still return owned descriptions. */
static const PangoFontDescription *text_measure_font(const UiState *ui, double mult,
                                                    PangoWeight weight) {
    TextCache *c = ui->text_cache;
    double size = text_font_size(ui, mult);
    size_t slot = 0;
    for (size_t i = 0; i < TEXT_FONT_CAP; ++i) {
        TextFontEntry *e = &c->fonts[i];
        if (e->desc && e->size == size && e->weight == weight) {
            e->used = ++c->clock;
            return e->desc;
        }
        if (e->used < c->fonts[slot].used) slot = i;
    }
    PangoFontDescription *desc = make_font_desc_w(ui, mult, weight);
    if (!desc) return NULL;
    if (c->fonts[slot].desc) pango_font_description_free(c->fonts[slot].desc);
    c->fonts[slot] = (TextFontEntry){desc, size, weight, ++c->clock};
    return desc;
}

static bool text_style_equal(TextStyle a, TextStyle b) {
    return a.size == b.size && a.weight == b.weight && a.width == b.width &&
           a.align == b.align && a.title == b.title;
}

/* Returned layouts are borrowed only when *owned is false. Each entry has its
 * own Pango context; update it from the current Cairo environment on every use. */
static PangoLayout *text_render_acquire(const UiState *ui, cairo_t *cr, const char *text,
                                       double mult, PangoWeight weight, int width,
                                       PangoAlignment align, bool title, bool *owned) {
    TextCache *c = ui->text_cache;
    TextStyle style = {text_font_size(ui, mult), weight, width, align, title};
    size_t bytes = strlen(text) + 1;
    *owned = true;
    if (c && bytes <= 4096) {
        for (size_t i = 0; i < TEXT_RENDER_CAP; ++i) {
            TextRenderEntry *e = &c->render[i];
            if (e->layout && text_style_equal(e->style, style) &&
                !strcmp(pango_layout_get_text(e->layout), text)) {
                e->used = ++c->clock;
                pango_cairo_update_layout(cr, e->layout);
                *owned = false;
                return e->layout;
            }
        }
    }
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *desc = make_font_desc_w(ui, mult, weight);
    pango_layout_set_font_description(layout, desc);
    pango_font_description_free(desc);
    pango_layout_set_text(layout, text, -1);
    pango_layout_set_width(layout, width);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    if (title) {
        pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_height(layout, -2);
    } else {
        pango_layout_set_single_paragraph_mode(layout, TRUE);
        pango_layout_set_alignment(layout, align);
    }
    pango_cairo_update_layout(cr, layout);
    if (!c || bytes > 4096) return layout;
    /* Build first, then evict enough old entries for both independent bounds. */
    size_t slot = 0;
    for (;;) {
        slot = 0;
        for (size_t i = 1; i < TEXT_RENDER_CAP; ++i)
            if (c->render[i].used < c->render[slot].used) slot = i;
        TextRenderEntry *e = &c->render[slot];
        if (e->layout) {
            c->render_bytes -= e->bytes;
            g_clear_object(&e->layout);
            memset(e, 0, sizeof(*e));
        }
        if (c->render_bytes + bytes <= 64 * 1024) break;
        /* Empty slots must not mask the next resident LRU victim. */
        c->render[slot].used = UINT64_MAX;
    }
    for (size_t i = 0; i < TEXT_RENDER_CAP; ++i)
        if (!c->render[i].layout) c->render[i].used = 0;
    c->render[slot] = (TextRenderEntry){layout, style, bytes, ++c->clock};
    c->render_bytes += bytes;
    *owned = false;
    return layout;
}

static void measure_text_size(const UiState *ui, const char *text, double scale_mult,
                              PangoWeight weight, double *out_w, double *out_h) {
    if (!ui || !ui->measure_pl || !text || !text[0]) {
        if (out_w) *out_w = 0.0;
        if (out_h) *out_h = 0.0;
        return;
    }
    TextCache *c = ui->text_cache;
    PangoContext *context = pango_layout_get_context(ui->measure_pl);
    const cairo_font_options_t *options = pango_cairo_context_get_font_options(context);
    double resolution = pango_cairo_context_get_resolution(context);
    if (c && (c->measure_context != context || c->context_serial != pango_context_get_serial(context) ||
              c->measure_resolution != resolution ||
              (options && (!c->measure_options || !cairo_font_options_equal(options, c->measure_options))) ||
              (!options && c->measure_options))) {
        text_cache_clear(c);
        c->measure_context = context;
        c->context_serial = pango_context_get_serial(context);
        c->measure_resolution = resolution;
        if (options) c->measure_options = cairo_font_options_copy(options);
        pango_layout_context_changed(ui->measure_pl);
    }
    double size = text_font_size(ui, scale_mult);
    TextMeasureEntry *hit = NULL;
    size_t bytes = strlen(text) + 1;
    if (c && bytes <= 1024) for (size_t i = 0; i < TEXT_MEASURE_CAP; ++i) {
        TextMeasureEntry *e = &c->measure[i];
        if (e->text && e->size == size && e->weight == weight && !strcmp(e->text, text)) {
            hit = e;
            e->used = ++c->clock;
            break;
        }
    }
    const PangoFontDescription *desc = c ? text_measure_font(ui, scale_mult, weight) : NULL;
    bool owned_desc = !desc;
    if (!desc) desc = make_font_desc_w(ui, scale_mult, weight);
    pango_layout_set_font_description(ui->measure_pl, desc);
    if (owned_desc) pango_font_description_free((PangoFontDescription *)desc);
    pango_layout_set_width(ui->measure_pl, -1);
    pango_layout_set_single_paragraph_mode(ui->measure_pl, TRUE);
    pango_layout_set_text(ui->measure_pl, text, -1);
    int pw = 0, ph = 0;
    if (hit) {
        pw = hit->w;
        ph = hit->h;
    } else {
        pango_layout_get_pixel_size(ui->measure_pl, &pw, &ph);
        char *copy = c && bytes <= 1024 ? tt_strdup(text) : NULL;
        if (copy) {
            size_t slot;
            for (;;) {
                slot = 0;
                for (size_t i = 1; i < TEXT_MEASURE_CAP; ++i)
                    if (c->measure[i].used < c->measure[slot].used) slot = i;
                TextMeasureEntry *e = &c->measure[slot];
                if (e->text) {
                    c->measure_bytes -= e->bytes;
                    free(e->text);
                    memset(e, 0, sizeof(*e));
                }
                if (c->measure_bytes + bytes <= 16 * 1024) break;
                c->measure[slot].used = UINT64_MAX;
            }
            for (size_t i = 0; i < TEXT_MEASURE_CAP; ++i)
                if (!c->measure[i].text) c->measure[i].used = 0;
            c->measure[slot] = (TextMeasureEntry){copy, size, weight, pw, ph, bytes, ++c->clock};
            c->measure_bytes += bytes;
        }
    }
    if (out_w) *out_w = (double)pw;
    if (out_h) *out_h = (double)ph;
}

static void draw_text_line(cairo_t *cr, const UiState *ui, const char *text,
                           double x, double y, double max_w, double max_h,
                           ColorRGBA col, double alpha_mult, double scale_mult,
                           bool bold, PangoAlignment align, bool vcenter) {
    if (!text || !text[0] || max_w <= 2 || max_h <= 2) return;
    bool owned;
    PangoLayout *layout = text_render_acquire(ui, cr, text, scale_mult,
        bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL, (int)(max_w * PANGO_SCALE), align, false, &owned);

    int lw = 0, lh = 0;
    pango_layout_get_pixel_size(layout, &lw, &lh);
    double ty = vcenter ? y + (max_h - lh) * 0.5 : y;

    set_cairo_color(cr, col, alpha_mult);
    cairo_move_to(cr, x, ty);
    pango_cairo_show_layout(cr, layout);
    cairo_new_path(cr);
    if (owned) g_object_unref(layout);
}

static void draw_icon(cairo_t *cr, UiIcon icon, Rect box, ColorRGBA col, double alpha) {
    if (icon == ICON_NONE || box.w <= 1.0 || box.h <= 1.0) return;

    cairo_save(cr);
    cairo_new_path(cr);
    cairo_translate(cr, box.x, box.y);
    cairo_scale(cr, box.w / 16.0, box.h / 16.0);
    set_cairo_color(cr, col, alpha);
    cairo_set_line_width(cr, 1.6);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);

    switch (icon) {
        case ICON_BACK:
            cairo_move_to(cr, 13.0, 8.0);
            cairo_line_to(cr, 3.0, 8.0);
            cairo_move_to(cr, 7.5, 3.5);
            cairo_line_to(cr, 3.0, 8.0);
            cairo_line_to(cr, 7.5, 12.5);
            cairo_stroke(cr);
            break;
        case ICON_SEARCH:
            cairo_new_sub_path(cr);
            cairo_arc(cr, 7.0, 7.0, 4.5, 0.0, 2.0 * M_PI);
            cairo_move_to(cr, 10.3, 10.3);
            cairo_line_to(cr, 13.8, 13.8);
            cairo_stroke(cr);
            break;
        case ICON_CLEAR:
            cairo_move_to(cr, 4.0, 4.0);
            cairo_line_to(cr, 12.0, 12.0);
            cairo_move_to(cr, 12.0, 4.0);
            cairo_line_to(cr, 4.0, 12.0);
            cairo_stroke(cr);
            break;
        case ICON_SLIDERS:
            cairo_move_to(cr, 2.5, 4.0);  cairo_line_to(cr, 13.5, 4.0);
            cairo_move_to(cr, 2.5, 8.0);  cairo_line_to(cr, 13.5, 8.0);
            cairo_move_to(cr, 2.5, 12.0); cairo_line_to(cr, 13.5, 12.0);
            cairo_move_to(cr, 6.0, 2.5);  cairo_line_to(cr, 6.0, 5.5);
            cairo_move_to(cr, 10.5, 6.5); cairo_line_to(cr, 10.5, 9.5);
            cairo_move_to(cr, 5.0, 10.5); cairo_line_to(cr, 5.0, 13.5);
            cairo_stroke(cr);
            break;
        case ICON_RSS:
            cairo_new_sub_path(cr);
            cairo_arc(cr, 4.0, 12.0, 1.3, 0.0, 2.0 * M_PI);
            cairo_fill(cr);
            cairo_new_sub_path(cr);
            cairo_arc(cr, 4.0, 12.0, 5.2, -M_PI / 2.0, 0.0);
            cairo_stroke(cr);
            cairo_new_sub_path(cr);
            cairo_arc(cr, 4.0, 12.0, 9.2, -M_PI / 2.0, 0.0);
            cairo_stroke(cr);
            break;
        case ICON_STAR:
        case ICON_STAR_FILLED: {
            for (int i = 0; i < 10; i++) {
                double ang = -M_PI / 2.0 + i * (M_PI / 5.0);
                double rad = (i % 2 == 0) ? 6.2 : 2.8;
                double px = 8.0 + cos(ang) * rad;
                double py = 8.2 + sin(ang) * rad;
                if (i == 0) cairo_move_to(cr, px, py);
                else cairo_line_to(cr, px, py);
            }
            cairo_close_path(cr);
            if (icon == ICON_STAR_FILLED) cairo_fill_preserve(cr);
            cairo_stroke(cr);
            break;
        }
        case ICON_HISTORY:
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8.3, 8.0, 5.5, -2.5, 2.5);
            cairo_stroke(cr);
            cairo_move_to(cr, 2.5, 3.8);
            cairo_line_to(cr, 3.0, 7.2);
            cairo_line_to(cr, 6.4, 6.4);
            cairo_stroke(cr);
            cairo_move_to(cr, 8.3, 5.0);
            cairo_line_to(cr, 8.3, 8.2);
            cairo_line_to(cr, 10.6, 9.6);
            cairo_stroke(cr);
            break;
        case ICON_SETTINGS:
            for (int i = 0; i < 8; i++) {
                double angle = i * M_PI / 4.0;
                cairo_move_to(cr, 8.0 + 4.5 * cos(angle), 8.0 + 4.5 * sin(angle));
                cairo_line_to(cr, 8.0 + 6.5 * cos(angle), 8.0 + 6.5 * sin(angle));
            }
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8.0, 8.0, 4.5, 0.0, 2.0 * M_PI);
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8.0, 8.0, 1.65, 0.0, 2.0 * M_PI);
            cairo_stroke(cr);
            break;
        case ICON_HELP:
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8.0, 8.0, 6.2, 0.0, 2.0 * M_PI);
            cairo_stroke(cr);
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8.0, 6.3, 1.9, M_PI, 0.35);
            cairo_line_to(cr, 8.0, 9.4);
            cairo_stroke(cr);
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8.0, 11.7, 0.8, 0.0, 2.0 * M_PI);
            cairo_fill(cr);
            break;
        case ICON_PLAY:
            cairo_move_to(cr, 4.5, 2.6);
            cairo_line_to(cr, 13.5, 8.0);
            cairo_line_to(cr, 4.5, 13.4);
            cairo_close_path(cr);
            cairo_fill(cr);
            break;
        case ICON_DOWNLOAD:
            cairo_move_to(cr, 8.0, 2.5);
            cairo_line_to(cr, 8.0, 10.5);
            cairo_move_to(cr, 4.8, 7.5);
            cairo_line_to(cr, 8.0, 10.8);
            cairo_line_to(cr, 11.2, 7.5);
            cairo_move_to(cr, 3.0, 11.5);
            cairo_line_to(cr, 3.0, 13.5);
            cairo_line_to(cr, 13.0, 13.5);
            cairo_line_to(cr, 13.0, 11.5);
            cairo_stroke(cr);
            break;
        case ICON_CHANNEL:
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8.0, 5.2, 2.7, 0.0, 2.0 * M_PI);
            cairo_stroke(cr);
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8.0, 14.5, 5.2, M_PI * 1.15, M_PI * 1.85);
            cairo_stroke(cr);
            break;
        case ICON_SPARKLE:
            cairo_move_to(cr, 8.0, 2.0);
            cairo_line_to(cr, 9.6, 6.4);
            cairo_line_to(cr, 14.0, 8.0);
            cairo_line_to(cr, 9.6, 9.6);
            cairo_line_to(cr, 8.0, 14.0);
            cairo_line_to(cr, 6.4, 9.6);
            cairo_line_to(cr, 2.0, 8.0);
            cairo_line_to(cr, 6.4, 6.4);
            cairo_close_path(cr);
            cairo_stroke(cr);
            break;
        case ICON_COPY:
            cairo_rectangle(cr, 5.5, 5.5, 8.0, 8.5);
            cairo_stroke(cr);
            cairo_move_to(cr, 3.5, 10.5);
            cairo_line_to(cr, 2.5, 10.5);
            cairo_line_to(cr, 2.5, 2.5);
            cairo_line_to(cr, 10.5, 2.5);
            cairo_line_to(cr, 10.5, 3.5);
            cairo_stroke(cr);
            break;
        case ICON_RETRY:
            cairo_new_sub_path(cr);
            cairo_arc(cr, 8.0, 8.0, 5.2, -0.4, 1.5 * M_PI);
            cairo_stroke(cr);
            cairo_move_to(cr, 8.0, 1.4);
            cairo_line_to(cr, 11.4, 3.2);
            cairo_line_to(cr, 8.4, 5.2);
            cairo_stroke(cr);
            break;
        case ICON_PLAYLIST:
            cairo_move_to(cr, 3.0, 4.5);  cairo_line_to(cr, 13.0, 4.5);
            cairo_move_to(cr, 3.0, 8.0);  cairo_line_to(cr, 13.0, 8.0);
            cairo_move_to(cr, 3.0, 11.5); cairo_line_to(cr, 9.5, 11.5);
            cairo_stroke(cr);
            break;
        default:
            break;
    }

    cairo_restore(cr);
}

static void draw_download_progress_button(cairo_t *cr, const UiState *ui, Rect r,
                                          const char *label, double progress) {
    if (r.w <= 1.0 || r.h <= 1.0) return;
    const Theme *t = &ui->cfg->theme;
    ThemePair tp = t->elem_normal;

    /* 1. Base button background */
    draw_rounded_rect(cr, r, 6.0);
    set_cairo_color(cr, tp.bg, 1.0);
    cairo_fill(cr);

    /* 2. Crisp bottom progress track + fill clipped to button corners */
    double track_h = 3.0;
    cairo_save(cr);
    draw_rounded_rect(cr, r, 6.0);
    cairo_clip(cr);
    set_cairo_color(cr, t->base.bg, 0.75);
    cairo_rectangle(cr, r.x, r.y + r.h - track_h, r.w, track_h);
    cairo_fill(cr);
    if (progress >= 0.0 && progress <= 1.0) {
        double fw = r.w * progress;
        if (fw > 0.5) {
            set_cairo_color(cr, t->elem_selected.bg, 1.0);
            cairo_rectangle(cr, r.x, r.y + r.h - track_h, fw, track_h);
            cairo_fill(cr);
        }
    }
    cairo_restore(cr);

    /* 3. Crisp accent border */
    draw_rounded_rect(cr, r, 6.0);
    set_cairo_color(cr, t->elem_selected.bg, 0.65);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);

    /* 4. Icon and label centered cleanly above the bottom track */
    double content_h = r.h - track_h;
    double icon_sz = fmin(content_h - 8.0, fmax(13.0, ui->cfg->font_size * 1.05));
    double tw = 0.0;
    measure_text_size(ui, label, 0.92, PANGO_WEIGHT_BOLD, &tw, NULL);
    double gap = 6.0;
    double total = icon_sz + gap + tw;
    if (total > r.w - 12.0) total = r.w - 12.0;
    double sx = r.x + (r.w - total) * 0.5;
    Rect ib = {sx, r.y + (content_h - icon_sz) * 0.5, icon_sz, icon_sz};
    draw_icon(cr, ICON_DOWNLOAD, ib, tp.fg, 1.0);
    double tx = sx + icon_sz + gap;
    double avail = (r.x + r.w - 6.0) - tx;
    draw_text_line(cr, ui, label, tx, r.y, avail, content_h,
                   tp.fg, 1.0, 0.92, true, PANGO_ALIGN_LEFT, true);
}

static ColorRGBA opaque_over(ColorRGBA fg, ColorRGBA bg) {
    double a = fg.a / 255.0;
    ColorRGBA c = mix_color(bg, fg, a);
    c.a = 255;
    return c;
}

static double luminance(ColorRGBA c) {
    double v[3] = {c.r / 255.0, c.g / 255.0, c.b / 255.0};
    for (int i = 0; i < 3; i++) v[i] = v[i] <= 0.04045 ? v[i] / 12.92 : pow((v[i] + 0.055) / 1.055, 2.4);
    return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
}

static double color_contrast(ColorRGBA a, ColorRGBA b) {
    double x = luminance(a), y = luminance(b);
    return (fmax(x, y) + 0.05) / (fmin(x, y) + 0.05);
}

static ColorRGBA readable_color(const Theme *t, ColorRGBA accent, ColorRGBA surface, double ratio) {
    ColorRGBA base = opaque_over(t->base.bg, (ColorRGBA){0, 0, 0, 255});
    surface = opaque_over(surface, base);
    for (int i = 0; i <= 32; i++) {
        ColorRGBA c = mix_color(accent, t->text_normal.fg, i / 32.0);
        c.a = 255;
        if (color_contrast(c, surface) >= ratio) return c;
    }
    ColorRGBA black = {0, 0, 0, 255}, white = {255, 255, 255, 255};
    return color_contrast(black, surface) > color_contrast(white, surface) ? black : white;
}

/* Correct contrast only over a known opaque row surface. Translucent rows
 * retain the theme's colors and dimming over the host's unknown backdrop. */
static ColorRGBA row_text_color(const Theme *t, ColorRGBA fg, ColorRGBA bg, double alpha) {
    fg.a = (uint8_t)lround(fg.a * alpha);
    if (bg.a != 255) return fg;
    if (color_contrast(opaque_over(fg, bg), bg) >= 4.5) return fg;
    int low = fg.a, high = 255;
    fg.a = 255;
    /* Leave room for Cairo's 8-bit compositing quantization. */
    if (color_contrast(fg, bg) < 4.55) return readable_color(t, fg, bg, 4.55);
    while (high - low > 1) {
        int mid = (low + high) / 2;
        fg.a = (uint8_t)mid;
        if (color_contrast(opaque_over(fg, bg), bg) >= 4.55) high = mid;
        else low = mid;
    }
    fg.a = (uint8_t)high;
    return fg;
}

static void focus_outline(cairo_t *cr, const UiState *ui, Rect r, ColorRGBA bg) {
    if (r.w <= 2 || r.h <= 2 || ui->show_help || ui->settings.mode != SETTINGS_CLOSED) return;
    double x1, y1, x2, y2;
    cairo_clip_extents(cr, &x1, &y1, &x2, &y2);
    if (!rect_inside(r, (Rect){x1, y1, x2 - x1, y2 - y1})) return;
    ColorRGBA color = readable_color(&ui->cfg->theme, ui->cfg->theme.text_normal.fg, bg, 3.0);
    set_cairo_color(cr, color, 1.0);
    cairo_set_line_width(cr, 2.0);
    cairo_rectangle(cr, r.x + 1, r.y + 1, r.w - 2, r.h - 2);
    cairo_stroke(cr);
}

static void draw_button_ex(cairo_t *cr, const UiState *ui, Rect r,
                           UiIcon icon, const char *label, HitId id,
                           bool active, bool enabled, bool primary_cta) {
    if (r.w <= 1.0 || r.h <= 1.0) return;
    enabled = enabled && control_enabled(ui, id);
    const Theme *t = &ui->cfg->theme;
    ThemePair tp = t->elem_normal;
    if (primary_cta) {
        tp = t->elem_selected;
        if (enabled && ui->pressed_id == id) {
            tp.bg = mix_color(t->elem_selected.bg, (ColorRGBA){0, 0, 0, 255}, 0.18);
        } else if (enabled && ui->hover_id == id) {
            tp.bg = mix_color(t->elem_selected.bg, (ColorRGBA){255, 255, 255, 255}, 0.14);
        }
    } else if (active) {
        tp = t->elem_selected;
    } else if (enabled && ui->pressed_id == id) {
        tp = t->elem_pressed;
    } else if (enabled && ui->hover_id == id) {
        tp = t->elem_hover;
    }

    double alpha = enabled ? 1.0 : 0.4;
    draw_rounded_rect(cr, r, 6.0);
    set_cairo_color(cr, tp.bg, alpha);
    cairo_fill_preserve(cr);
    set_cairo_color(cr, (active || primary_cta) ? tp.bg : t->base.fg,
                    (active || primary_cta) ? alpha * 0.9 : alpha * 0.25);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);

    double icon_sz = fmin(r.h - 10.0, fmax(13.0, ui->cfg->font_size * 1.05));
    if (icon != ICON_NONE && (!label || !label[0])) {
        Rect ib = {r.x + (r.w - icon_sz) * 0.5, r.y + (r.h - icon_sz) * 0.5, icon_sz, icon_sz};
        draw_icon(cr, icon, ib, tp.fg, alpha);
    } else if (icon != ICON_NONE && label && label[0]) {
        double tw = 0.0;
        measure_text_size(ui, label, 0.92, (active || primary_cta) ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_NORMAL, &tw, NULL);
        double gap = 5.0;
        double total = icon_sz + gap + tw;
        if (total > r.w - 10.0) total = r.w - 10.0;
        double sx = r.x + (r.w - total) * 0.5;
        Rect ib = {sx, r.y + (r.h - icon_sz) * 0.5, icon_sz, icon_sz};
        draw_icon(cr, icon, ib, tp.fg, alpha);
        double tx = sx + icon_sz + gap;
        double avail = (r.x + r.w - 4.0) - tx;
        draw_text_line(cr, ui, label, tx, r.y, avail, r.h,
                       tp.fg, alpha, 0.92, active || primary_cta, PANGO_ALIGN_LEFT, true);
    } else if (label && label[0]) {
        draw_text_line(cr, ui, label, r.x + 6.0, r.y, r.w - 12.0, r.h,
                       tp.fg, alpha, 0.92, active || primary_cta, PANGO_ALIGN_CENTER, true);
    }
    const MediaItem *focused_item = ui_get_detail_item(ui);
    bool same_item = id < HIT_ACT_PLAY || !ui->focus_item_id[0] ||
                     (focused_item && !strcmp(focused_item->id, ui->focus_item_id));
    if (same_item && ui->focus_id == id) focus_outline(cr, ui, r, tp.bg);
}

static double row_height(const UiState *ui) {
    int th = ui->cfg->thumb_size;
    double min_text_h = ui->cfg->font_size * (ui->cfg->show_extra_metadata ? 4.5 : 3.5) + 16.0;
    double h = (double)th + 16.0;
    return h > min_text_h ? h : min_text_h;
}

static double measure_btn_width(const UiState *ui, bool with_icon, const char *label, double min_w) {
    double icon_sz = fmax(13.0, ui->cfg->font_size * 1.05);
    double tw = 0.0;
    if (label && label[0]) {
        measure_text_size(ui, label, 0.92, PANGO_WEIGHT_SEMIBOLD, &tw, NULL);
    }
    double w = 14.0 + (with_icon ? icon_sz : 0.0) + (with_icon && label && label[0] ? 6.0 : 0.0) + tw;
    w = align4(w);
    return w > min_w ? w : min_w;
}

static const char *sort_label(SearchSort s) {
    switch (s) {
        case SORT_UPLOAD_DATE: return "Sort: Date";
        case SORT_VIEW_COUNT:  return "Sort: Views";
        case SORT_RATING:      return "Sort: Rating";
        default:               return "Sort: Relevance";
    }
}

static const char *type_label(SearchType t) {
    switch (t) {
        case TYPE_VIDEO:    return "Type: Video";
        case TYPE_CHANNEL:  return "Type: Channel";
        case TYPE_PLAYLIST: return "Type: Playlist";
        default:            return "Type: All";
    }
}

static const char *channel_sort_label(ChannelSort sort) {
    switch (sort) {
        case CHANNEL_SORT_POPULAR: return "Sort: Popular";
        case CHANNEL_SORT_OLDEST: return "Sort: Oldest";
        default: return "Sort: Newest";
    }
}

static Rect modal_frame(const UiState *ui, double w, double h) {
    double width = fmin(ui->cfg->font_size * 48.0 + 2.0 * SP_LG,
                        w - 2.0 * fmin(SP_LG, w * 0.04));
    double height = h - 2.0 * fmin(SP_LG, h * 0.04);
    return (Rect){(w - width) * 0.5, (h - height) * 0.5, width, height};
}

static double search_icon_size(const UiState *ui, double height) {
    return fmin(height - 12.0, fmax(13.0, ui->cfg->font_size));
}

static void compute_layout(const UiState *ui, Layout *L) {
    Layout prev = ui->last_layout;
    bool had_prev = ui->has_last_layout;
    memset(L, 0, sizeof(*L));

    double W = 1024.0, H = 640.0;
    logical_viewport(ui, &W, &H);
    double y = 0.0;

    L->has_csd = wayland_needs_csd(ui->wl);
    if (L->has_csd) {
        double csd_h = fmax(28.0, align4(ui->cfg->font_size * 2.1));
        double bw = csd_h - 2.0;
        double bh = csd_h - 8.0;
        L->csd_bar = (Rect){0, 0, W, csd_h};
        L->csd_close = (Rect){W - bw - 6.0, 4.0, bw, bh};
        L->csd_max   = (Rect){W - (bw + 4.0) * 2.0 - 2.0, 4.0, bw, bh};
        L->csd_min   = (Rect){W - (bw + 4.0) * 3.0 - 2.0, 4.0, bw, bh};
        y += csd_h;
    }

    double tb_h = fmax(42.0, align4(ui->cfg->font_size * 2.7));
    L->toolbar = (Rect){0, y, W, tb_h};
    double pad = SP_SM;
    double btn_h = tb_h - SP_SM - 2.0;
    double by = y + (tb_h - btn_h) * 0.5;

    bool history = ui->view_kind == UI_VIEW_HISTORY;
    bool scoped = ui->show_channel_tabs;
    bool compact = (W < 760.0);
    double w_back = btn_h;
    double w_help = btn_h;
    double w_settings = compact ? btn_h : measure_btn_width(ui, true, "Settings", 76.0);
    double w_go = history || !compact ? measure_btn_width(ui, false, "Search YouTube", 60.0) : btn_h;
    double w_flt = history ? 0.0 : compact ? btn_h : measure_btn_width(ui, true, "Filters", 64.0);
    double w_feed = compact ? btn_h : measure_btn_width(ui, true, "Feed", 58.0);
    double w_fav  = compact ? btn_h : measure_btn_width(ui, true, "Favorites", 78.0);
    double w_hist = compact ? btn_h : measure_btn_width(ui, true, "History", 68.0);

    double sep_gap = SP_SM + 1.0;
    double right_block = w_go + (history ? 0.0 : SP_XS) + w_flt + sep_gap + w_feed + SP_XS + w_fav + SP_XS + w_hist + SP_XS + w_help + SP_XS + w_settings;
    if (!compact && (W - pad * 2.0 - w_back - SP_XS - right_block) < 150.0) {
        compact = true;
        if (!history) {
            w_go = btn_h;
            w_flt = btn_h;
        }
        w_feed = btn_h;
        w_fav  = btn_h;
        w_hist = btn_h;
        w_settings = btn_h;
    }
    if (compact) {
        double fit = fmax(4.0, (W - 2.0 * pad - 8.0 * SP_XS - 2.0 * SP_SM - 26.0) / 8.0);
        w_back = w_help = w_settings = w_feed = w_fav = w_hist = fmin(btn_h, fit);
        w_go = fmin(w_go, fit);
        w_flt = fmin(w_flt, fit);
    }
    L->compact_toolbar = compact;

    L->btn_back = (Rect){pad, by, w_back, btn_h};

    double rx = W - pad;
    L->btn_settings = (Rect){rx - w_settings, by, w_settings, btn_h};
    rx -= w_settings + SP_XS;
    L->btn_help    = (Rect){rx - w_help, by, w_help, btn_h}; rx -= w_help + SP_XS;
    L->btn_history = (Rect){rx - w_hist, by, w_hist, btn_h}; rx -= w_hist + SP_XS;
    L->btn_favs    = (Rect){rx - w_fav,  by, w_fav,  btn_h}; rx -= w_fav + SP_XS;
    L->btn_feed    = (Rect){rx - w_feed, by, w_feed, btn_h}; rx -= w_feed + SP_SM;
    L->toolbar_sep = (Rect){rx, by + 4.0, 1.0, btn_h - 8.0}; rx -= SP_SM;
    if (!history) {
        L->btn_filters = (Rect){rx - w_flt, by, w_flt, btn_h};
        rx -= w_flt + SP_XS;
    }
    L->btn_go      = (Rect){rx - w_go,   by, w_go,   btn_h}; rx -= w_go + SP_XS;

    double sb_x = L->btn_back.x + L->btn_back.w + SP_XS;
    double sb_w = rx - sb_x;
    sb_w = fmax(1.0, sb_w);
    L->search_box = (Rect){sb_x, by, sb_w, btn_h};
    double clr_sz = fmin(sb_w * 0.45, btn_h - 6.0);
    L->btn_search_clear = (Rect){L->search_box.x + L->search_box.w - clr_sz - 4.0,
                                 L->search_box.y + (L->search_box.h - clr_sz) * 0.5,
                                 clr_sz, clr_sz};
    y += tb_h;

    if (ui->show_filters && ui->view_kind != UI_VIEW_HISTORY) {
        double fb_h = fmax(34.0, align4(ui->cfg->font_size * 2.2));
        L->filter_bar = (Rect){0, y, W, fb_h};
        double fy = y + SP_XS, fh = fb_h - SP_SM;
        double fx = pad;
        double w_sort = measure_btn_width(ui, false, sort_label(ui->filter.sort), 120.0);
        double w_type = measure_btn_width(ui, false, type_label(ui->filter.type), 108.0);
        double w_live = measure_btn_width(ui, false, ui->filter.live_only ? "Live: On" : "Live: Off", 80.0);
        L->btn_sort = (Rect){fx, fy, w_sort, fh}; fx += w_sort + SP_SM;
        L->btn_type = (Rect){fx, fy, w_type, fh}; fx += w_type + SP_SM;
        L->btn_live = (Rect){fx, fy, w_live, fh};
        y += fb_h;
    }

    double lw = (double)ui->cfg->playlist_width;
    double max_lw = W - 240.0;
    if (W < 720.0) {
        double lim = W * 0.52;
        if (lim < max_lw) max_lw = lim;
    }
    if (max_lw < 180.0) max_lw = W * 0.5;
    if (lw < 180.0) lw = 180.0;
    if (lw > max_lw) lw = max_lw;
    double sb_bar_w = 12.0;

    if (scoped) {
        double start = y;
        double scope_h = fmax(24.0, align4(ui->cfg->font_size * 1.6));
        L->channel_scope = (Rect){pad, y, W - 2 * pad, scope_h};
        y += scope_h + SP_XS;
        Rect *buttons[] = {&L->btn_chan_videos, &L->btn_chan_live, &L->btn_chan_playlists,
                           &L->btn_search_youtube, &L->btn_chan_sort};
        const char *labels[] = {"Videos", "Live", "Playlists",
                                ui->channel_search_open ? "Hide channel search" : "Search this channel",
                                channel_sort_label(ui->channel_sort)};
        double x = pad;
        size_t count = ui->channel_tab == CHANNEL_TAB_VIDEOS ? 5 : 4;
        for (size_t i = 0; i < count; i++) {
            double width = fmin(W - 2 * pad, measure_btn_width(ui, false, labels[i], 44.0));
            if (x > pad && x + width > W - pad) { x = pad; y += btn_h + SP_SM; }
            *buttons[i] = (Rect){x, y, width, btn_h};
            x += width + SP_SM;
        }
        y += btn_h + SP_SM;
        if (ui->channel_search_open) {
            double budget = fmax(1.0, W - 2 * pad);
            double go_w = fmin(budget, measure_btn_width(ui, false, "Search", 60.0));
            double close_w = fmin(budget, measure_btn_width(ui, false, "Close", 44.0));
            double actions = go_w + close_w + 2 * SP_SM;
            double clear = btn_h - 6.0;
            double min_box = 18.0 + search_icon_size(ui, btn_h) + 4 * ui->cfg->font_size + clear + 8.0;
            Rect last = *buttons[count - 1];
            double aligned = last.x + last.w - pad - actions;
            double box_w = last.y == buttons[0]->y && aligned >= min_box ? aligned : budget - actions;
            bool inline_buttons = box_w >= min_box;
            box_w = fmin(360.0, inline_buttons ? box_w : budget);
            L->channel_search_box = (Rect){pad, y, box_w, btn_h};
            clear = fmin(clear, box_w * 0.45);
            L->btn_channel_clear = (Rect){pad + box_w - clear - fmin(4.0, box_w - clear),
                y + (btn_h - clear) * 0.5, clear, clear};
            x = pad;
            if (inline_buttons) x += box_w + SP_SM;
            else y += btn_h + SP_SM;
            L->btn_channel_go = (Rect){x, y, go_w, btn_h};
            x += go_w + SP_SM;
            if (x + close_w > W - pad) { x = pad; y += btn_h + SP_SM; }
            L->btn_channel_close = (Rect){x, y, close_w, btn_h};
            y += btn_h + SP_SM;
        }
        L->channel_bar = (Rect){0, start, W, y - start};
    }

    double status_h = fmax(26.0, align4(ui->cfg->font_size * 1.8));
    L->status_bar = (Rect){0, H - status_h, W, status_h};
    if (ui->playing) {
        double pw = fmin(W - SP_MD * 2, fmax(W * 0.48, ui->cfg->font_size * 9.0));
        L->now_playing = (Rect){SP_MD, H - status_h, pw, status_h};
    }
    double body_h = H - y - status_h;
    if (body_h < 60.0) body_h = 60.0;

    double split_w = 5.0;
    L->left_pane = (Rect){0, y, lw, body_h};
    double hdr_h = fmax(32.0, align4(ui->cfg->font_size * 2.1));
    L->left_header = (Rect){0, y, lw, hdr_h};
    double hdr_right = lw - SP_SM;
    if (ui->list.continuation_token && ui->list.continuation_token[0]) {
        double nw = measure_btn_width(ui, false, "Next Page", 76.0);
        if (nw > lw * 0.42) nw = lw * 0.42;
        L->btn_next_page = (Rect){hdr_right - nw, y + 3.0, nw, hdr_h - 6.0};
        hdr_right = L->btn_next_page.x - SP_XS;
    }

    L->list_area = (Rect){0, y + hdr_h, lw - sb_bar_w, body_h - hdr_h};
    L->scrollbar = (Rect){lw - sb_bar_w, y + hdr_h, sb_bar_w, body_h - hdr_h};

    if (ui->error_text[0] != '\0') {
        double rw = measure_btn_width(ui, true, "Retry", 92.0);
        double rh_btn = fmax(32.0, align4(ui->cfg->font_size * 2.1));
        L->btn_retry = (Rect){
            L->list_area.x + (L->list_area.w - rw) * 0.5,
            L->list_area.y + L->list_area.h * 0.5 + SP_LG,
            rw, rh_btn
        };
    }

    L->splitter = (Rect){lw, y, split_w, body_h};
    L->right_pane = (Rect){lw + split_w, y, W - (lw + split_w), body_h};
    if (L->right_pane.w < 0.0) L->right_pane.w = 0.0;

    if (ui->show_help) {
        L->help_modal_box = modal_frame(ui, W, H);
        double mw = L->help_modal_box.w;
        double mh = L->help_modal_box.h;
        double close_size = fmin(fmax(24.0, ui->cfg->font_size * 1.6), fmin(mw, mh) * 0.25);
        double pad = fmin(SP_LG, fmin(mw, mh) * 0.10);
        L->help_close_btn = (Rect){L->help_modal_box.x + mw - pad - close_size,
                                   L->help_modal_box.y + pad, close_size, close_size};
    }

    if (had_prev && fabs(prev.right_pane.x - L->right_pane.x) < 0.5 &&
        fabs(prev.right_pane.w - L->right_pane.w) < 0.5 &&
        fabs(prev.right_pane.y - L->right_pane.y) < 0.5 &&
        fabs(prev.right_pane.h - L->right_pane.h) < 0.5) {
        L->detail_thumb = prev.detail_thumb;
        L->detail_title = prev.detail_title;
        L->detail_author = prev.detail_author;
        L->act_play = prev.act_play;
        L->act_autoplay = prev.act_autoplay;
        L->act_playlist = prev.act_playlist;
        L->act_download = prev.act_download;
        L->act_channel = prev.act_channel;
        L->act_recommended = prev.act_recommended;
        L->act_fav = prev.act_fav;
        L->act_copy = prev.act_copy;
        L->desc_area = prev.desc_area;
        L->desc_scrollbar = prev.desc_scrollbar;
    }
}

static bool str_list_contains(char **arr, size_t n, const char *s) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(arr[i], s) == 0) return true;
    }
    return false;
}

static void str_list_add(char ***arr, size_t *n, size_t *cap, const char *s) {
    if (str_list_contains(*arr, *n, s)) return;
    if (*n == *cap) {
        size_t nc = *cap ? (*cap * 2) : 32;
        char **na = realloc(*arr, nc * sizeof(char *));
        if (!na) return;
        *arr = na;
        *cap = nc;
    }
    (*arr)[(*n)++] = tt_strdup(s);
}

static void str_list_remove(char **arr, size_t *n, const char *s) {
    for (size_t i = 0; i < *n; i++) {
        if (strcmp(arr[i], s) == 0) {
            free(arr[i]);
            if (i + 1 < *n) memmove(&arr[i], &arr[i + 1], (*n - i - 1) * sizeof(char *));
            (*n)--;
            return;
        }
    }
}

static void str_list_free(char ***arr, size_t *n, size_t *cap) {
    for (size_t i = 0; i < *n; i++) free((*arr)[i]);
    free(*arr);
    *arr = NULL;
    *n = 0;
    *cap = 0;
}

static void make_thumb_key(const MediaItem *it, char *out, size_t cap) {
    if (it->kind == ITEM_VIDEO) snprintf(out, cap, "vid_%s", it->id);
    else if (it->kind == ITEM_CHANNEL) snprintf(out, cap, "ch_%s", it->id);
    else snprintf(out, cap, "pl_%s", it->id);
}

static cairo_surface_t *acquire_thumb(UiState *ui, const MediaItem *it) {
    if (!it || !it->id[0]) return NULL;
    char key[96];
    make_thumb_key(it, key, sizeof(key));

    cairo_surface_t *s = thumb_cache_get(ui->thumbs, key);
    if (s) return s;

    if (!str_list_contains(ui->inflight_keys, ui->inflight_count, key) &&
        !str_list_contains(ui->failed_keys, ui->failed_count, key) &&
        ui->cbs.on_request_thumb) {
        char url[512];
        image_resolve_thumb_url(it->kind, it->id, it->thumbnail_url, url, sizeof(url));
        if (url[0]) {
            str_list_add(&ui->inflight_keys, &ui->inflight_count, &ui->inflight_cap, key);
            ui->cbs.on_request_thumb(ui->user_ctx, key, url);
        }
    }
    return NULL;
}

static void draw_thumbnail_surface(cairo_t *cr, cairo_surface_t *surf, Rect box, double radius) {
    if (!surf || box.w <= 1 || box.h <= 1) return;
    int sw = cairo_image_surface_get_width(surf);
    int sh = cairo_image_surface_get_height(surf);
    if (sw <= 0 || sh <= 0) return;

    double sx = box.w / sw;
    double sy = box.h / sh;
    double sc = fmax(sx, sy);
    double dw = sw * sc;
    double dh = sh * sc;
    double dx = box.x + (box.w - dw) * 0.5;
    double dy = box.y + (box.h - dh) * 0.5;

    cairo_save(cr);
    if (radius > 0.0) draw_rounded_rect(cr, box, radius);
    else cairo_rectangle(cr, box.x, box.y, box.w, box.h);
    cairo_clip(cr);
    cairo_translate(cr, dx, dy);
    cairo_scale(cr, sc, sc);
    cairo_set_source_surface(cr, surf, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
}

static UiIcon placeholder_icon_for_kind(ItemKind kind) {
    if (kind == ITEM_CHANNEL) return ICON_CHANNEL;
    if (kind == ITEM_PLAYLIST) return ICON_PLAYLIST;
    return ICON_PLAY;
}

static void draw_thumb_placeholder(cairo_t *cr, const Theme *t, Rect box, ItemKind kind) {
    double isz = fmin(box.w, box.h) * 0.42;
    if (isz > 36.0) isz = 36.0;
    if (isz < 12.0) isz = 12.0;
    Rect ib = {box.x + (box.w - isz) * 0.5, box.y + (box.h - isz) * 0.5, isz, isz};
    draw_icon(cr, placeholder_icon_for_kind(kind), ib, t->base.fg, 0.28);
}

static void ime_clear_preedit(UiState *ui) {
    if (!ui) return;
    free(ui->ime_preedit);
    ui->ime_preedit = NULL;
    ui->ime_preedit_len = 0;
    ui->ime_cursor_begin = 0;
    ui->ime_cursor_end = 0;
}

static void ime_sync_surrounding(UiState *ui, bool external_change) {
    if (!ui || !ui->wl) return;
    int32_t cursor = ui->search_sel_all ? (int32_t)ui->search_len : (int32_t)ui->search_cursor;
    int32_t anchor = ui->search_sel_all ? 0 : (int32_t)ui->search_cursor;
    wayland_ime_set_surrounding(ui->wl, ui->search_buf ? ui->search_buf : "",
                                cursor, anchor, external_change);
}

static void set_focus_zone(UiState *ui, FocusZone zone);

static void swap_search_editors(UiState *ui) {
    char *buf = ui->search_buf; ui->search_buf = ui->other_search.buf; ui->other_search.buf = buf;
    size_t value = ui->search_len; ui->search_len = ui->other_search.len; ui->other_search.len = value;
    value = ui->search_cap; ui->search_cap = ui->other_search.cap; ui->other_search.cap = value;
    value = ui->search_cursor; ui->search_cursor = ui->other_search.cursor; ui->other_search.cursor = value;
    bool selected = ui->search_sel_all; ui->search_sel_all = ui->other_search.sel_all; ui->other_search.sel_all = selected;
    double tx = ui->last_search_tx; ui->last_search_tx = ui->other_search.tx; ui->other_search.tx = tx;
    ui->editing_channel = !ui->editing_channel;
}

static void focus_search_editor(UiState *ui, bool channel) {
    if (ui->editing_channel != channel) {
        ime_clear_preedit(ui);
        swap_search_editors(ui);
    }
    set_focus_zone(ui, FOCUS_SEARCH);
    ui->focus_id = channel ? HIT_CHANNEL_SEARCH_BOX : HIT_SEARCH_BOX;
}

static void set_focus_zone(UiState *ui, FocusZone zone) {
    if (!ui) return;
    ui->focus_invalidated = false;
    ui->focus_id = zone == FOCUS_SEARCH ? (ui->editing_channel ? HIT_CHANNEL_SEARCH_BOX : HIT_SEARCH_BOX) :
                   zone == FOCUS_LIST ? HIT_LIST_AREA : HIT_DETAIL_DESCRIPTION;
    ui->focus_link = -1;
    FocusZone prev = ui->focus_zone;
    if (zone != FOCUS_DETAIL && ui->text_selection_field != TEXT_SELECTION_NONE)
        detail_selection_clear_state(ui);
    if (prev == FOCUS_SEARCH && zone != FOCUS_SEARCH) {
        ime_clear_preedit(ui);
        wayland_ime_set_enabled(ui->wl, false);
    }
    ui->focus_zone = zone;
    if (zone == FOCUS_SEARCH && !ui->show_help && ui->settings.mode == SETTINGS_CLOSED) {
        wayland_ime_set_enabled(ui->wl, true);
        ime_sync_surrounding(ui, true);
    }
}

UiState *ui_create(TuiTubeConfig *cfg, WaylandApp *wl, ThumbCache *thumbs,
                   FavoriteList *favs, HistoryList *history,
                   const UiCallbacks *cbs, void *user_ctx) {
    UiState *ui = calloc(1, sizeof(UiState));
    if (!ui) return NULL;
    ui->cfg = cfg;
    ui->wl = wl;
    ui->thumbs = thumbs;
    ui->favs = favs;
    ui->history = history;
    if (cbs) ui->cbs = *cbs;
    ui->user_ctx = user_ctx;

    ui->win_w = 1024;
    ui->win_h = 640;
    ui->selected_idx = -1;
    ui->hover_idx = -1;
    ui->ctx_menu.hover_idx = -1;
    ui->search_cap = 256;
    ui->search_buf = calloc(1, ui->search_cap);
    if (!ui->search_buf) {
        free(ui);
        return NULL;
    }
    ui->other_search.cap = 256;
    ui->other_search.buf = calloc(1, ui->other_search.cap);
    if (!ui->other_search.buf) {
        free(ui->search_buf);
        free(ui);
        return NULL;
    }
    ui->focus_zone = FOCUS_SEARCH;
    ui->focus_id = HIT_SEARCH_BOX;
    ui->focus_link = -1;
    media_list_init(&ui->list);
    snprintf(ui->status_text, sizeof(ui->status_text), "Ready");

    PangoFontMap *fm = pango_cairo_font_map_get_default();
    PangoContext *pctx = pango_font_map_create_context(fm);
    ui->measure_pl = pango_layout_new(pctx);
    g_object_unref(pctx);

    ui->text_cache = calloc(1, sizeof(TextCache));
    ui_reload_font(ui);
    wayland_ime_set_enabled(ui->wl, true);
    ime_sync_surrounding(ui, false);
    if (ui->cfg) {
        wayland_set_opaque(ui->wl, ui->cfg->theme.base.bg.a == 255);
    }
    return ui;
}

static void desc_links_reset(UiState *ui) {
    if (!ui) return;
    if (ui->modal_focus == HIT_DESC_LINK) {
        ui->modal_link = -1;
        ui->modal_focus = HIT_SEARCH_BOX;
        ui->modal_zone = FOCUS_SEARCH;
    }
    ui->focus_link = -1;
    if (ui->focus_id == HIT_DESC_LINK) {
        ui->focus_id = HIT_DETAIL_DESCRIPTION;
        ui->focus_invalidated = true;
    }
    ui->desc_link_count = 0;
    ui->desc_link_rect_count = 0;
    ui->desc_link_cache_w = 0.0;
    ui->desc_link_cache_dh = 0.0;
    free(ui->desc_link_cache_text);
    ui->desc_link_cache_text = NULL;
    ui->hover_desc_link = -1;
}

void ui_destroy(UiState *ui) {
    if (ui) while (ui->playing) ui_set_now_playing(ui, ui->playing->session, NULL, NULL);
    if (!ui) return;
    text_cache_clear(ui->text_cache);
    free(ui->text_cache);
    detail_layout_cache_clear(ui);
    if (ui->measure_pl) g_object_unref(ui->measure_pl);
#ifdef _WIN32
    if (ui->win_loaded_font_path) {
        RemoveFontResourceExW(ui->win_loaded_font_path, FR_PRIVATE, NULL);
        free(ui->win_loaded_font_path);
        ui->win_loaded_font_path = NULL;
    }
#endif
    free(ui->font_family);
    free(ui->settings.original.theme);
    free(ui->settings.original_format);
    free(ui->settings.original_age);
    sb_free(&ui->settings.message);
    g_clear_object(&ui->settings.message_layout);
    desc_links_reset(ui);
    free(ui->search_buf);
    free(ui->other_search.buf);
    ime_clear_preedit(ui);
    media_list_free(&ui->list);
    media_item_free_fields(&ui->detail_item);
    str_list_free(&ui->inflight_keys, &ui->inflight_count, &ui->inflight_cap);
    str_list_free(&ui->failed_keys, &ui->failed_count, &ui->failed_cap);
    free(ui);
}

static bool font_value_is_path(const char *value) {
    if (tt_is_abs_path(value) || strchr(value, '/') || strchr(value, '\\')) return true;
    const char *ext = strrchr(value, '.');
    return ext && (!tt_strcasecmp(ext, ".ttf") || !tt_strcasecmp(ext, ".otf") ||
                   !tt_strcasecmp(ext, ".ttc"));
}

void ui_reload_font(UiState *ui) {
    if (!ui) return;
    text_cache_clear(ui->text_cache);
    detail_layout_cache_clear(ui);
    free(ui->font_family);
    ui->font_family = NULL;

#ifdef _WIN32
    if (ui->win_loaded_font_path) {
        RemoveFontResourceExW(ui->win_loaded_font_path, FR_PRIVATE, NULL);
        free(ui->win_loaded_font_path);
        ui->win_loaded_font_path = NULL;
    }
    if (ui->cfg->font && ui->cfg->font[0]) {
        char *resolved = config_resolve_asset_path(ui->cfg, ui->cfg->font);
        if (resolved && tt_file_exists(resolved)) {
            size_t flen = 0;
            char *fdata = tt_read_file(resolved, &flen);
            char fam[128] = {0};
            if (fdata && tt_ttf_read_family_name((const uint8_t *)fdata, flen, fam, sizeof(fam))) {
                wchar_t *wpath = tt_utf8_to_wide(resolved);
                if (wpath && AddFontResourceExW(wpath, FR_PRIVATE, NULL) > 0) {
                    ui->win_loaded_font_path = wpath;
                    ui->font_family = tt_strdup(fam);
                } else {
                    free(wpath);
                }
            }
            free(fdata);
        }
        free(resolved);
    }
    if (!ui->font_family && ui->cfg->font && ui->cfg->font[0] &&
        !font_value_is_path(ui->cfg->font)) ui->font_family = tt_strdup(ui->cfg->font);
    if (!ui->font_family) ui->font_family = tt_strdup("Segoe UI");
#else
    if (ui->cfg->font && ui->cfg->font[0]) {
        char *resolved = config_resolve_asset_path(ui->cfg, ui->cfg->font);
        if (resolved && tt_file_exists(resolved)) {
            FcInit();
            FcConfigAppFontAddFile(NULL, (const FcChar8 *)resolved);
            int count = 0;
            FcPattern *pat = FcFreeTypeQuery((const FcChar8 *)resolved, 0, NULL, &count);
            if (pat) {
                FcChar8 *fam = NULL;
                if (FcPatternGetString(pat, FC_FAMILY, 0, &fam) == FcResultMatch && fam) {
                    ui->font_family = tt_strdup((const char *)fam);
                }
                FcPatternDestroy(pat);
            }
        }
        free(resolved);
    }
    if (!ui->font_family && ui->cfg->font && ui->cfg->font[0] &&
        !font_value_is_path(ui->cfg->font)) ui->font_family = tt_strdup(ui->cfg->font);
    if (!ui->font_family) ui->font_family = tt_strdup("Sans");
#endif
    if (ui->measure_pl) pango_layout_context_changed(ui->measure_pl);
}

void ui_set_now_playing(UiState *ui, uint64_t session, const char *id, const char *title) {
    if (!ui || !session) return;
    UiPlaying **link = &ui->playing;
    while (*link && (*link)->session > session) link = &(*link)->next;
    UiPlaying *old = *link && (*link)->session == session ? *link : NULL;
    if (!id || !*id) {
        if (!old) return;
        *link = old->next;
        free(old->id); free(old->title); free(old);
    } else {
        if (!title || !*title) title = id;
        if (old && !strcmp(old->id, id) && !strcmp(old->title, title)) return;
        char *new_id = tt_strdup(id), *new_title = tt_strdup(title);
        UiPlaying *row = old ? old : calloc(1, sizeof(*row));
        if (!new_id || !new_title || !row) {
            free(new_id); free(new_title);
            if (!old) free(row);
            return;
        }
        if (!old) { row->next = *link; *link = row; row->session = session; }
        free(row->id); free(row->title);
        row->id = new_id; row->title = new_title;
    }
    if (!ui->playing || ui->playing->session != ui->pressed_session) ui->pressed_session = 0;
    if (!ui->playing || ui->playing->session != ui->key_session) ui->key_session = 0;
    if (!ui->playing && ui->focus_id == HIT_NOW_PLAYING) set_focus_zone(ui, FOCUS_LIST);
    wayland_request_redraw(ui->wl);
}

void ui_set_playback_notice(UiState *ui, const char *notice) {
    if (!ui || !notice || ui->error_text[0]) return;
    if (!ui->status_text[0] || !strcmp(ui->status_text, "Ready") ||
        !strncmp(ui->status_text, "Autoplay ", 9) ||
        !strncmp(ui->status_text, "Playing ", 8) ||
        (!strncmp(ui->status_text, "Launched ", 9) && !strstr(ui->status_text, "(warning:")))
        ui_set_status(ui, "%s", notice);
}

void ui_set_status(UiState *ui, const char *fmt, ...) {
    if (!ui || !fmt) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ui->status_text, sizeof(ui->status_text), fmt, ap);
    va_end(ap);
    wayland_request_redraw(ui->wl);
}

static void sync_detail_from_selection(UiState *ui) {
    ui->has_last_layout = false;
    detail_layout_cache_clear(ui);
    detail_selection_clear_state(ui);
    desc_links_reset(ui);
    media_item_free_fields(&ui->detail_item);
    ui->has_detail_item = false;
    ui->desc_scroll_y = 0.0;
    if (ui->selected_idx >= 0 && (size_t)ui->selected_idx < ui->list.count) {
        ui->has_detail_item = media_item_copy(
            &ui->detail_item, &ui->list.items[ui->selected_idx]);
    }
}

static void mark_watched_from_history(UiState *ui, MediaItem *items, size_t count) {
    if (!ui || !ui->history) return;
    for (size_t i = 0; i < count; i++) {
        if (items[i].kind == ITEM_VIDEO) {
            items[i].watched = history_contains(ui->history, items[i].id);
        }
    }
}

void ui_refresh_watched(UiState *ui) {
    if (!ui || !ui->history) return;
    mark_watched_from_history(ui, ui->list.items, ui->list.count);
    if (ui->has_detail_item && ui->detail_item.kind == ITEM_VIDEO) {
        ui->detail_item.watched = history_contains(ui->history, ui->detail_item.id);
    }
    wayland_request_redraw(ui->wl);
}

void ui_set_list(UiState *ui, MediaList *new_list, bool append) {
    if (!ui || !new_list) return;
    ui->loading_more = false;
    ui->ctx_menu.open = false;
    detail_selection_clear_state(ui);

    if (append) {
        for (size_t i = 0; i < new_list->count; i++) {
            MediaItem *it = &new_list->items[i];
            if (it->kind == ITEM_VIDEO && ui->history)
                it->watched = history_contains(ui->history, it->id);
            media_list_append_move(&ui->list, it);
        }
        free(ui->list.continuation_token);
        ui->list.continuation_token = tt_strdup(new_list->continuation_token);
        media_list_free(new_list);
    } else {
        ui->channel_search_saved_scroll = false;
        media_list_free(&ui->list);
        ui->list = *new_list;
        memset(new_list, 0, sizeof(*new_list));
        mark_watched_from_history(ui, ui->list.items, ui->list.count);
        ui->list_scroll_y = 0.0;
        ui->selected_idx = ui->list.count > 0 ? 0 : -1;
        ui->hover_idx = -1;
        sync_detail_from_selection(ui);
    }
    if (append) mark_watched_from_history(ui, ui->list.items, ui->list.count);
    wayland_request_redraw(ui->wl);
}

void ui_present_playing(UiState *ui, MediaList *list, const MediaItem *detail) {
    FocusZone zone = ui->focus_zone;
    HitId focus = ui->focus_id;
    CtxMenu menu = ui->ctx_menu;
    FocusZone modal_zone = ui->modal_zone;
    HitId modal_focus = ui->modal_focus;
    ui_set_list(ui, list, false);
    if (detail && detail->id[0]) ui_set_detail_item(ui, detail);
    ui->ctx_menu = menu;
    ui->modal_zone = modal_zone;
    ui->modal_focus = modal_focus == HIT_DESC_LINK ? HIT_ACT_PLAY : modal_focus;
    if (modal_focus == HIT_DESC_LINK) ui->modal_link = -1;
    ui->focus_zone = zone;
    bool list_focus_valid = focus == HIT_LIST_AREA || focus == HIT_BTN_RETRY ||
        focus == HIT_BTN_NEXT_PAGE || focus == HIT_BTN_BACK || focus == HIT_NOW_PLAYING;
    bool detail_focus_valid = (focus >= HIT_ACT_PLAY && focus <= HIT_ACT_COPY_URL) ||
        focus == HIT_DETAIL_DESCRIPTION;
    if (!control_enabled(ui, focus) && focus != HIT_ACT_DOWNLOAD)
        detail_focus_valid = false;
    if (focus == HIT_DETAIL_DESCRIPTION) {
        const MediaItem *item = ui_get_detail_item(ui);
        const char *desc = media_item_display_description_for(item, ui->cfg->original_titles);
        detail_focus_valid = desc && desc[0];
    }
    if (modal_zone == FOCUS_DETAIL && !control_enabled(ui, ui->modal_focus)) {
        ui->modal_focus = HIT_ACT_PLAY;
        ui->modal_link = -1;
    }
    ui->focus_id = focus == HIT_DESC_LINK ? HIT_ACT_PLAY :
        zone == FOCUS_LIST && !list_focus_valid ? HIT_LIST_AREA :
        zone == FOCUS_DETAIL && !detail_focus_valid ? HIT_ACT_PLAY : focus;
    ui->focus_link = -1;
    ui->focus_invalidated = false;
    const MediaItem *it = ui_get_detail_item(ui);
    snprintf(ui->focus_item_id, sizeof(ui->focus_item_id), "%s", it ? it->id : "");
    snprintf(ui->modal_item_id, sizeof(ui->modal_item_id), "%s", it ? it->id : "");
}

void ui_set_detail_item(UiState *ui, const MediaItem *detail) {
    if (!ui || !detail) return;
    bool sel_matches = (ui->selected_idx >= 0 && (size_t)ui->selected_idx < ui->list.count &&
                        strcmp(ui->list.items[ui->selected_idx].id, detail->id) == 0);
    if (ui->view_kind != UI_VIEW_NEXT && !sel_matches) {
        return;
    }

    ui->has_last_layout = false;
    detail_layout_cache_clear(ui);
    detail_selection_clear_state(ui);
    desc_links_reset(ui);
    MediaItem *sel = sel_matches ? &ui->list.items[ui->selected_idx] : NULL;
    ui->has_detail_item = media_item_apply_detail_merge(sel, &ui->detail_item,
                                                        ui->has_detail_item, detail);
    if (ui->has_detail_item && ui->detail_item.kind == ITEM_VIDEO && ui->history) {
        ui->detail_item.watched = history_contains(ui->history, ui->detail_item.id);
        if (sel) sel->watched = ui->detail_item.watched;
    }
    ui->desc_scroll_y = 0.0;
    wayland_request_redraw(ui->wl);
}

bool ui_set_detail_original_title(UiState *ui, const char *video_id, const char *title) {
    if (!ui || !video_id || !video_id[0] || !title || !title[0]) return false;
    bool changed = false;
    if (ui->has_detail_item && strcmp(ui->detail_item.id, video_id) == 0) {
        changed = media_item_set_original_title(&ui->detail_item, title) || changed;
    }
    if (ui->selected_idx >= 0 && (size_t)ui->selected_idx < ui->list.count) {
        MediaItem *sel = &ui->list.items[ui->selected_idx];
        if (strcmp(sel->id, video_id) == 0) {
            changed = media_item_set_original_title(sel, title) || changed;
        }
    }
    if (!changed) return false;
    detail_layout_cache_clear(ui);
    wayland_request_redraw(ui->wl);
    return true;
}

void ui_mark_video_watched(UiState *ui, const char *video_id) {
    if (!ui || !video_id) return;
    if (ui->has_detail_item && ui->detail_item.kind == ITEM_VIDEO &&
        strcmp(ui->detail_item.id, video_id) == 0) {
        ui->detail_item.watched = true;
    }
    for (size_t i = 0; i < ui->list.count; i++) {
        if (ui->list.items[i].kind == ITEM_VIDEO && strcmp(ui->list.items[i].id, video_id) == 0) {
            ui->list.items[i].watched = true;
        }
    }
    wayland_request_redraw(ui->wl);
}

void ui_on_thumb_request_failed(UiState *ui, const char *key) {
    if (!ui || !key) return;
    str_list_remove(ui->inflight_keys, &ui->inflight_count, key);
}

void ui_on_thumb_loaded(UiState *ui, const char *key, cairo_surface_t *surf) {
    if (!ui || !key) return;
    str_list_remove(ui->inflight_keys, &ui->inflight_count, key);
    if (surf) {
        thumb_cache_put(ui->thumbs, key, surf);
    } else {
        str_list_add(&ui->failed_keys, &ui->failed_count, &ui->failed_cap, key);
    }
    wayland_request_redraw(ui->wl);
}

void ui_set_loading_more(UiState *ui, bool loading) {
    if (!ui) return;
    ui->loading_more = loading;
    wayland_request_redraw(ui->wl);
}

void ui_set_nav_state(UiState *ui, UiViewKind view_kind, bool can_go_back) {
    if (!ui) return;
    ui->view_kind = view_kind;
    ui->can_go_back = can_go_back;
    wayland_request_redraw(ui->wl);
}

static void close_channel_search(UiState *ui, bool dismiss) {
    ui->channel_search_open = false;
    if (dismiss && ui->channel_search_saved_scroll)
        ui->list_scroll_y = ui->channel_search_scroll;
    ui->channel_search_saved_scroll = false;
    if (ui->editing_channel) {
        ime_clear_preedit(ui);
        swap_search_editors(ui);
    }
    if (dismiss || ui->focus_id == HIT_CHANNEL_SEARCH_BOX)
        set_focus_zone(ui, FOCUS_LIST);
}

void ui_set_channel_tabs(UiState *ui, bool show_tabs, ChannelTab tab, ChannelSort sort) {
    if (!ui) return;
    if (!show_tabs || !ui->show_channel_tabs ||
        (tab != ui->channel_tab && tab != CHANNEL_TAB_SEARCH))
        close_channel_search(ui, false);
    ui->show_channel_tabs = show_tabs;
    ui->channel_tab = tab;
    ui->channel_sort = sort;
    validate_focus(ui);
    wayland_request_redraw(ui->wl);
}

void ui_set_busy(UiState *ui, bool busy) {
    if (!ui) return;
    ui->busy = busy;
    wayland_request_redraw(ui->wl);
}

void ui_set_error(UiState *ui, const char *err_msg) {
    if (!ui) return;
    if (err_msg && err_msg[0]) {
        snprintf(ui->error_text, sizeof(ui->error_text), "%s", err_msg);
    } else {
        ui->error_text[0] = '\0';
    }
    wayland_request_redraw(ui->wl);
}

MediaList *ui_get_list(UiState *ui) { return ui ? &ui->list : NULL; }

const MediaItem *ui_get_selected_item(const UiState *ui) {
    if (!ui || ui->selected_idx < 0 || (size_t)ui->selected_idx >= ui->list.count) return NULL;
    return &ui->list.items[ui->selected_idx];
}

const MediaItem *ui_get_detail_item(const UiState *ui) {
    if (!ui) return NULL;
    if (ui->has_detail_item) return &ui->detail_item;
    return ui_get_selected_item(ui);
}

SearchFilter ui_get_filter(const UiState *ui) {
    return ui ? ui->filter : (SearchFilter){0};
}

void ui_set_filter(UiState *ui, SearchFilter filter) {
    if (!ui) return;
    ui->filter = filter;
    wayland_request_redraw(ui->wl);
}

void ui_set_search_text(UiState *ui, const char *text) {
    if (!ui) return;
    bool restore_channel = ui->editing_channel;
    if (restore_channel) swap_search_editors(ui);
    const char *s = text ? text : "";
    size_t len = strlen(s);
    if (len + 1 > ui->search_cap) {
        size_t nc = len + 64;
        char *nb = realloc(ui->search_buf, nc);
        if (!nb) { if (restore_channel) swap_search_editors(ui); return; }
        ui->search_buf = nb;
        ui->search_cap = nc;
    }
    memcpy(ui->search_buf, s, len + 1);
    ui->search_len = len;
    ui->search_cursor = len;
    ui->search_sel_all = false;
    if (restore_channel) swap_search_editors(ui);
    else {
        ime_clear_preedit(ui);
        ime_sync_surrounding(ui, true);
    }
    wayland_request_redraw(ui->wl);
}

void ui_clear_search_if_matches(UiState *ui, const char *submitted) {
    if (!ui || !submitted || !submitted[0]) return;
    if (!ui->editing_channel && ui->ime_preedit_len) return;
    const char *draft = ui->editing_channel ? ui->other_search.buf : ui->search_buf;
    if (draft && !strcmp(draft, submitted)) ui_set_search_text(ui, "");
}

void ui_set_channel_search_text(UiState *ui, const char *text) {
    if (!ui) return;
    bool restore_global = !ui->editing_channel;
    if (restore_global) swap_search_editors(ui);
    const char *s = text ? text : "";
    size_t len = strlen(s);
    if (len + 1 > ui->search_cap) {
        size_t nc = len + 64;
        char *nb = realloc(ui->search_buf, nc);
        if (!nb) { if (restore_global) swap_search_editors(ui); return; }
        ui->search_buf = nb;
        ui->search_cap = nc;
    }
    memcpy(ui->search_buf, s, len + 1);
    ui->search_len = ui->search_cursor = len;
    ui->search_sel_all = false;
    snprintf(ui->channel_query, sizeof(ui->channel_query), "%s", s);
    if (restore_global) swap_search_editors(ui);
    else {
        ime_clear_preedit(ui);
        ime_sync_surrounding(ui, true);
    }
    wayland_request_redraw(ui->wl);
}

double ui_get_list_scroll(const UiState *ui) {
    return ui ? ui->list_scroll_y : 0.0;
}

ssize_t ui_get_selected_index(const UiState *ui) {
    return ui ? ui->selected_idx : -1;
}

static void clamp_list_scroll(UiState *ui, const Layout *L) {
    double total_h = (double)ui->list.count * row_height(ui);
    double max_s = total_h - L->list_area.h;
    if (max_s < 0.0) max_s = 0.0;
    if (ui->list_scroll_y < 0.0) ui->list_scroll_y = 0.0;
    if (ui->list_scroll_y > max_s) ui->list_scroll_y = max_s;
}

void ui_restore_list_state(UiState *ui, MediaList *restored, ssize_t selected_idx, double scroll_y) {
    if (!ui || !restored) return;
    ui->channel_search_saved_scroll = false;
    if (ui->modal_focus == HIT_DESC_LINK) {
        ui->modal_link = -1;
        ui->modal_focus = HIT_SEARCH_BOX;
        ui->modal_zone = FOCUS_SEARCH;
    }
    ui->focus_link = -1;
    if (ui->focus_id == HIT_DESC_LINK) {
        ui->focus_id = HIT_DETAIL_DESCRIPTION;
        ui->focus_invalidated = true;
    }
    ui->desc_link_count = 0;
    ui->desc_link_rect_count = 0;
    free(ui->desc_link_cache_text);
    ui->desc_link_cache_text = NULL;
    ui->hover_desc_link = -1;
    ui->loading_more = false;
    ui->busy = false;
    ui->error_text[0] = '\0';
    ui->ctx_menu.open = false;

    media_list_free(&ui->list);
    ui->list = *restored;
    memset(restored, 0, sizeof(*restored));
    mark_watched_from_history(ui, ui->list.items, ui->list.count);

    if (ui->list.count == 0) {
        ui->selected_idx = -1;
    } else if (selected_idx < 0) {
        ui->selected_idx = 0;
    } else if ((size_t)selected_idx >= ui->list.count) {
        ui->selected_idx = (ssize_t)ui->list.count - 1;
    } else {
        ui->selected_idx = selected_idx;
    }

    ui->hover_idx = -1;
    ui->list_scroll_y = scroll_y < 0.0 ? 0.0 : scroll_y;
    Layout L;
    compute_layout(ui, &L);
    clamp_list_scroll(ui, &L);
    sync_detail_from_selection(ui);
    wayland_request_redraw(ui->wl);
}

static void ensure_selected_visible(UiState *ui, const Layout *L) {
    if (ui->selected_idx < 0 || L->list_area.h <= 0) return;
    double rh = row_height(ui);
    double top = (double)ui->selected_idx * rh;
    double bot = top + rh;
    if (top < ui->list_scroll_y) ui->list_scroll_y = top;
    else if (bot > ui->list_scroll_y + L->list_area.h) ui->list_scroll_y = bot - L->list_area.h;
    clamp_list_scroll(ui, L);
}

static Rect scrollbar_thumb_rect(const UiState *ui, const Layout *L) {
    double total_h = (double)ui->list.count * row_height(ui);
    if (total_h <= L->list_area.h || L->scrollbar.h <= 4) {
        return (Rect){L->scrollbar.x + 2, L->scrollbar.y + 2, L->scrollbar.w - 4, L->scrollbar.h - 4};
    }
    double ratio = L->list_area.h / total_h;
    double th = L->scrollbar.h * ratio;
    if (th < 24.0) th = 24.0;
    double max_s = total_h - L->list_area.h;
    double pos = (max_s > 0) ? (ui->list_scroll_y / max_s) : 0.0;
    double ty = L->scrollbar.y + pos * (L->scrollbar.h - th);
    return (Rect){L->scrollbar.x + 2, ty, L->scrollbar.w - 4, th};
}

static Rect desc_scrollbar_thumb_rect(const UiState *ui, Rect track) {
    double total_h = track.h + ui->desc_max_scroll;
    if (total_h <= track.h || ui->desc_max_scroll <= 0.0 || track.h <= 4.0) {
        return track;
    }
    double ratio = track.h / total_h;
    double th = track.h * ratio;
    if (th < 24.0) th = 24.0;
    double pos = ui->desc_scroll_y / ui->desc_max_scroll;
    double ty = track.y + pos * (track.h - th);
    return (Rect){track.x, ty, track.w, th};
}

static const char *autoplay_label(const UiState *ui) {
    return ui->cfg->autoplay ? "Autoplay: On" : "Autoplay: Off";
}

static const char *primary_label(const MediaItem *item) {
    return item->kind == ITEM_VIDEO ? "Play" :
           item->kind == ITEM_CHANNEL ? "Open channel" : "Open playlist";
}

static const char *favorite_label(const UiState *ui, const MediaItem *item) {
    const char *id = item->kind == ITEM_VIDEO ? item->author_id : item->id;
    bool saved = id && favlist_contains(ui->favs, id);
    return item->kind == ITEM_PLAYLIST ?
        (saved ? "Unfavorite playlist" : "Favorite playlist") :
        (saved ? "Unfavorite channel" : "Favorite channel");
}

static void compute_right_action_rects(const UiState *ui, const Layout *L, const MediaItem *item,
                                       double top_y, Rect *play_r, Rect *autoplay_r,
                                       Rect *playlist_r, Rect *dl_r,
                                       Rect *chan_r,
                                       Rect *rec_r, Rect *fav_r, Rect *copy_r, double *out_next_y) {
    double rx = L->right_pane.x + SP_LG;
    double rw = L->right_pane.w - SP_LG * 2.0;
    double bh = fmax(30.0, align4(ui->cfg->font_size * 2.0));
    double y = top_y;
    double x = rx;
    double gap = SP_SM;

    const char *play_lbl = primary_label(item);
    double w_play = measure_btn_width(ui, true, play_lbl, 76.0);
    *play_r = (Rect){x, y, w_play, bh};
    x += w_play + gap;

    *autoplay_r = (Rect){0};
    if (item->kind == ITEM_VIDEO && item->id[0] && ui->cbs.on_toggle_autoplay && rw > 0.0) {
        double width = fmax(measure_btn_width(ui, false, "Autoplay: On", 0.0),
                            measure_btn_width(ui, false, "Autoplay: Off", 0.0));
        width = fmin(width, rw);
        if (x + width > rx + rw) {
            x = rx;
            y += bh + gap;
        }
        *autoplay_r = (Rect){x, y, width, bh};
        x += width + gap;
    }

    if (item->kind == ITEM_PLAYLIST) {
        double w_pll = measure_btn_width(ui, true, "Play playlist", 76.0);
        if (x + w_pll > rx + rw) { x = rx; y += bh + gap; }
        *playlist_r = (Rect){x, y, w_pll, bh};
        x += w_pll + gap;
    } else {
        *playlist_r = (Rect){0};
    }

    if (item->kind == ITEM_VIDEO) {
        double dl_prog = -1.0;
        bool dl_active = player_get_download_progress(item->id, &dl_prog);
        double w_dl = 0.0;
        if (dl_active) {
            double icon_sz = fmax(13.0, ui->cfg->font_size * 1.05);
            double tw_dl = 0.0;
            measure_text_size(ui, "Downloading 100%", 0.92, PANGO_WEIGHT_BOLD, &tw_dl, NULL);
            w_dl = align4(18.0 + icon_sz + 6.0 + tw_dl);
            if (w_dl < 136.0) w_dl = 136.0;
        } else {
            w_dl = measure_btn_width(ui, true, "Download", 94.0);
        }
        if (x + w_dl > rx + rw) { x = rx; y += bh + gap; }
        *dl_r = (Rect){x, y, w_dl, bh};
        x += w_dl + gap;
    } else {
        *dl_r = (Rect){0};
    }

    if (item->kind == ITEM_CHANNEL || (item->author_id && item->author_id[0])) {
        double w_ch = measure_btn_width(ui, true, "Channel", 88.0);
        if (x + w_ch > rx + rw) { x = rx; y += bh + gap; }
        *chan_r = (Rect){x, y, w_ch, bh};
        x += w_ch + gap;
    } else {
        *chan_r = (Rect){0};
    }

    if (item->kind == ITEM_VIDEO) {
        double w_rec = measure_btn_width(ui, true, "Recommended", 118.0);
        if (x + w_rec > rx + rw) { x = rx; y += bh + gap; }
        *rec_r = (Rect){x, y, w_rec, bh};
        x += w_rec + gap;
    } else {
        *rec_r = (Rect){0};
    }

    if (item->kind == ITEM_CHANNEL || item->kind == ITEM_PLAYLIST ||
        (item->author_id && item->author_id[0])) {
        const char *flbl = favorite_label(ui, item);
        double w_fav = measure_btn_width(ui, true, flbl, 76.0);
        if (x + w_fav > rx + rw) { x = rx; y += bh + gap; }
        *fav_r = (Rect){x, y, w_fav, bh};
        x += w_fav + gap;
    } else {
        *fav_r = (Rect){0};
    }

    double w_copy = measure_btn_width(ui, true, "Copy URL", 94.0);
    if (x + w_copy > rx + rw) { x = rx; y += bh + gap; }
    *copy_r = (Rect){x, y, w_copy, bh};
    *out_next_y = y + bh + SP_MD;
}

static void draw_badge_pill(cairo_t *cr, const UiState *ui, double x, double y,
                            double max_w, const char *text,
                            double r, double g, double b, double a,
                            bool align_right_edge, double right_x, ColorRGBA fg) {
    if (!text || !text[0] || max_w < 14.0) return;
    double tw = 0.0, th = 0.0;
    measure_text_size(ui, text, 0.78, PANGO_WEIGHT_BOLD, &tw, &th);
    double bw = tw + 10.0;
    if (bw > max_w) bw = max_w;
    double bh = th + 4.0;
    double bx = align_right_edge ? (right_x - bw) : x;
    Rect br = {bx, y, bw, bh};
    draw_rounded_rect(cr, br, 4.0);
    cairo_set_source_rgba(cr, r, g, b, a);
    cairo_fill(cr);
    draw_text_line(cr, ui, text, br.x + 4.0, br.y, br.w - 8.0, br.h,
                   fg, 1.0, 0.78, true,
                   PANGO_ALIGN_CENTER, true);
}

static void desc_links_sync(UiState *ui, const char *desc) {
    if (!ui) return;
    if (!desc) desc = "";
    if (ui->desc_link_cache_text && strcmp(ui->desc_link_cache_text, desc) == 0) return;
    if (ui->modal_focus == HIT_DESC_LINK) {
        ui->modal_link = -1;
        ui->modal_focus = HIT_SEARCH_BOX;
        ui->modal_zone = FOCUS_SEARCH;
    }
    ui->focus_link = -1;
    if (ui->focus_id == HIT_DESC_LINK) {
        ui->focus_id = HIT_DETAIL_DESCRIPTION;
        ui->focus_invalidated = true;
    }
    free(ui->desc_link_cache_text);
    ui->desc_link_cache_text = tt_strdup(desc);
    ui->desc_link_count = tt_find_url_spans(desc, ui->desc_link_spans,
                                            sizeof(ui->desc_link_spans) / sizeof(ui->desc_link_spans[0]));
    ui->desc_link_rect_count = 0;
    ui->desc_link_cache_w = 0.0;
    ui->desc_link_cache_dh = 0.0;
    ui->hover_desc_link = -1;
}

static PangoAttrList *desc_links_attrs(const UiState *ui) {
    if (!ui || ui->desc_link_count == 0) return NULL;
    PangoAttrList *attrs = pango_attr_list_new();
    if (!attrs) return NULL;
    ColorRGBA accent = readable_color(&ui->cfg->theme, ui->cfg->theme.elem_selected.bg,
                                      ui->cfg->theme.text_normal.bg, 4.5);
    for (size_t i = 0; i < ui->desc_link_count; i++) {
        TtTextSpan span = ui->desc_link_spans[i];
        PangoAttribute *u = pango_attr_underline_new(PANGO_UNDERLINE_SINGLE);
        u->start_index = (guint)span.start;
        u->end_index = (guint)span.end;
        pango_attr_list_insert(attrs, u);
        PangoAttribute *fg = pango_attr_foreground_new(
            (guint16)(accent.r * 257u), (guint16)(accent.g * 257u),
            (guint16)(accent.b * 257u));
        fg->start_index = (guint)span.start;
        fg->end_index = (guint)span.end;
        pango_attr_list_insert(attrs, fg);
        PangoAttribute *fa = pango_attr_foreground_alpha_new((guint16)(accent.a * 257u));
        fa->start_index = (guint)span.start;
        fa->end_index = (guint)span.end;
        pango_attr_list_insert(attrs, fa);
    }
    return attrs;
}

static void desc_links_update_rects(UiState *ui, PangoLayout *layout) {
    ui->desc_link_rect_count = 0;
    if (!ui || !layout || ui->desc_link_count == 0) return;
    ui->desc_link_rect_count = tt_layout_link_rects(
        layout, ui->desc_link_spans, ui->desc_link_count,
        ui->desc_link_rects,
        sizeof(ui->desc_link_rects) / sizeof(ui->desc_link_rects[0]));
}

static void desc_layout_apply(UiState *ui, PangoLayout *layout, const char *desc, double text_w) {
    PangoFontDescription *dd = make_font_desc(ui, 0.95, false);
    pango_layout_set_font_description(layout, dd);
    pango_font_description_free(dd);
    pango_layout_set_text(layout, desc, -1);
    pango_layout_set_width(layout, (int)(text_w * PANGO_SCALE));
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_spacing(layout, (int)(ui->cfg->font_size * 0.35 * PANGO_SCALE));
    PangoAttrList *attrs = desc_links_attrs(ui);
    if (attrs) {
        pango_layout_set_attributes(layout, attrs);
        pango_attr_list_unref(attrs);
    }
}

static double desc_text_width(const UiState *ui, const Layout *L);

static uint64_t detail_text_hash(const char *text, size_t len) {
    uint64_t hash = UINT64_C(1469598103934665603);
    for (size_t i = 0; i < len; i++) {
        hash ^= (unsigned char)text[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static const char *detail_selection_text(const UiState *ui, int field, size_t *out_len) {
    const MediaItem *item = ui_get_detail_item(ui);
    const char *text = NULL;
    if (field == TEXT_SELECTION_TITLE)
        text = media_item_display_title_for(item, ui->cfg->original_titles);
    else if (field == TEXT_SELECTION_DESCRIPTION)
        text = media_item_display_description_for(item, ui->cfg->original_titles);
    if (!text) text = "";
    if (out_len) *out_len = strlen(text);
    return text;
}

static bool detail_selection_valid(const UiState *ui) {
    if (!ui || ui->text_selection_field == TEXT_SELECTION_NONE ||
        !ui->has_detail_item || !ui->text_selection_item_id[0]) return false;
    const MediaItem *item = ui_get_detail_item(ui);
    if (!item || strcmp(item->id, ui->text_selection_item_id) != 0) return false;
    size_t len = 0;
    const char *text = detail_selection_text(ui, ui->text_selection_field, &len);
    if (len != ui->text_selection_source_len ||
        detail_text_hash(text, len) != ui->text_selection_source_hash) return false;
    return ui->text_selection_anchor != ui->text_selection_extent &&
           ui->text_selection_anchor <= len && ui->text_selection_extent <= len;
}

static bool detail_selection_identity_valid(const UiState *ui) {
    if (!ui || ui->text_selection_field == TEXT_SELECTION_NONE ||
        !ui->has_detail_item || !ui->text_selection_item_id[0]) return false;
    const MediaItem *item = ui_get_detail_item(ui);
    if (!item || strcmp(item->id, ui->text_selection_item_id) != 0) return false;
    size_t len = 0;
    const char *text = detail_selection_text(ui, ui->text_selection_field, &len);
    return len == ui->text_selection_source_len &&
           detail_text_hash(text, len) == ui->text_selection_source_hash;
}

static void detail_selection_clear_state(UiState *ui) {
    ui->text_selection_field = TEXT_SELECTION_NONE;
    ui->text_selection_anchor = 0;
    ui->text_selection_extent = 0;
    ui->text_selection_source_len = 0;
    ui->text_selection_source_hash = 0;
    ui->text_selection_item_id[0] = '\0';
    ui->text_selection_dragging = false;
    ui->text_selection_moved = false;
    ui->text_selection_pending_link = false;
    ui->text_selection_link = -1;
    ui->text_selection_press_x = 0.0;
    ui->text_selection_press_y = 0.0;
}

void ui_clear_text_selection(UiState *ui) {
    if (!ui) return;
    bool changed = ui->text_selection_field != TEXT_SELECTION_NONE ||
                   ui->text_selection_dragging || ui->text_selection_pending_link;
    detail_selection_clear_state(ui);
    if (changed) wayland_request_redraw(ui->wl);
}

static void prepare_detail_selection_layout(UiState *ui, const Layout *L, int field,
                                            PangoLayout *layout, const char *text) {
    pango_layout_set_single_paragraph_mode(layout, FALSE);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_height(layout, -1);
    pango_layout_set_spacing(layout, 0);
    pango_layout_set_attributes(layout, NULL);
    if (field == TEXT_SELECTION_TITLE) {
        PangoFontDescription *font = make_font_desc(ui, 1.22, true);
        pango_layout_set_font_description(layout, font);
        pango_font_description_free(font);
        pango_layout_set_text(layout, text, -1);
        pango_layout_set_width(layout, (int)(L->detail_title.w * PANGO_SCALE));
        pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_attributes(layout, NULL);
    } else {
        desc_links_sync(ui, text);
        desc_layout_apply(ui, layout, text, desc_text_width(ui, L));
    }
}

static size_t detail_cursor_boundary(PangoLayout *layout, const char *text,
                                     size_t len, size_t pos) {
    pos = utf8_clamp_pos(text, pos, len);
    int chars = g_utf8_strlen(text, (gssize)len);
    int byte_pos = 0;
    int char_pos = 0;
    while ((size_t)byte_pos < pos && char_pos < chars) {
        byte_pos = (int)utf8_next_char(text, (size_t)byte_pos, len);
        char_pos++;
    }
    int attr_count = 0;
    const PangoLogAttr *attrs = pango_layout_get_log_attrs_readonly(layout, &attr_count);
    if (!attrs || char_pos >= attr_count) return (size_t)byte_pos;
    while (char_pos > 0 && !attrs[char_pos].is_cursor_position) char_pos--;
    byte_pos = 0;
    for (int i = 0; i < char_pos && (size_t)byte_pos < len; i++)
        byte_pos = (int)utf8_next_char(text, (size_t)byte_pos, len);
    return (size_t)byte_pos;
}

static PangoLayout *detail_selection_cached_layout(UiState *ui, const Layout *L,
                                                    int field, const char *text) {
    PangoLayout *layout = field == TEXT_SELECTION_TITLE
        ? ui->detail_title_layout : ui->detail_desc_layout;
    if (!layout || ui->detail_layout_scale != config_effective_ui_scale(ui->cfg))
        return NULL;
    const char *layout_text = pango_layout_get_text(layout);
    if (!layout_text || strcmp(layout_text, text) != 0) return NULL;
    double width = field == TEXT_SELECTION_TITLE
        ? L->detail_title.w : desc_text_width(ui, L);
    return pango_layout_get_width(layout) == (int)(width * PANGO_SCALE)
        ? layout : NULL;
}

static size_t detail_pos_from_point(UiState *ui, const Layout *L, int field,
                                    double x, double y) {
    size_t len = 0;
    const char *text = detail_selection_text(ui, field, &len);
    if (!text[0]) return 0;
    double sc = config_effective_ui_scale(ui->cfg);
    PangoLayout *layout = detail_selection_cached_layout(ui, L, field, text);
    bool owns_layout = false;
    cairo_surface_t *surface = NULL;
    cairo_t *measure_cr = NULL;
    if (!layout) {
        PangoLayout *cached = field == TEXT_SELECTION_TITLE
            ? ui->detail_title_layout : ui->detail_desc_layout;
        if (cached && ui->detail_layout_scale == sc) {
            layout = pango_layout_new(pango_layout_get_context(cached));
        } else {
            surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
            if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
                cairo_surface_destroy(surface);
                return 0;
            }
            measure_cr = cairo_create(surface);
            if (cairo_status(measure_cr) != CAIRO_STATUS_SUCCESS) {
                cairo_destroy(measure_cr);
                cairo_surface_destroy(surface);
                return 0;
            }
            cairo_scale(measure_cr, sc, sc);
            layout = pango_cairo_create_layout(measure_cr);
        }
        if (!layout) {
            if (measure_cr) cairo_destroy(measure_cr);
            if (surface) cairo_surface_destroy(surface);
            return 0;
        }
        owns_layout = true;
        prepare_detail_selection_layout(ui, L, field, layout, text);
    }
    Rect r = field == TEXT_SELECTION_TITLE ? L->detail_title : L->desc_area;
    double rel_x = x - r.x;
    double rel_y = y - r.y;
    if (field == TEXT_SELECTION_DESCRIPTION) rel_y += ui->desc_scroll_y;
    int index = 0, trailing = 0;
    pango_layout_xy_to_index(layout, (int)(rel_x * PANGO_SCALE),
                             (int)(rel_y * PANGO_SCALE), &index, &trailing);
    size_t pos = utf8_clamp_pos(text, index < 0 ? 0 : (size_t)index, len);
    for (int i = 0; i < trailing && pos < len; i++)
        pos = utf8_next_char(text, pos, len);
    size_t result = detail_cursor_boundary(layout, text, len, pos);
    if (owns_layout) g_object_unref(layout);
    if (measure_cr) cairo_destroy(measure_cr);
    if (surface) cairo_surface_destroy(surface);
    return result;
}

static void detail_select_word(PangoLayout *layout, const char *text, size_t len,
                               size_t pos, size_t *start, size_t *end) {
    int count = 0;
    const PangoLogAttr *attrs = pango_layout_get_log_attrs_readonly(layout, &count);
    int index = (int)g_utf8_pointer_to_offset(text, text + pos);
    int a = index, b = index;
    if (attrs && index < count) {
        while (a > 0 && !attrs[a].is_word_start) a--;
        while (b < count - 1 && !attrs[b].is_word_end) b++;
        if (a < b && attrs[a].is_word_start && attrs[b].is_word_end) {
            *start = (size_t)(g_utf8_offset_to_pointer(text, a) - text);
            *end = (size_t)(g_utf8_offset_to_pointer(text, b) - text);
            return;
        }
    }
    *start = detail_cursor_boundary(layout, text, len, pos);
    int next = (int)g_utf8_pointer_to_offset(text, text + *start) + 1;
    while (attrs && next < count && !attrs[next].is_cursor_position) next++;
    *end = attrs && next < count
        ? (size_t)(g_utf8_offset_to_pointer(text, next) - text) : len;
}

static void draw_detail_selection(cairo_t *cr, UiState *ui, const Layout *L,
                                  PangoLayout *layout, int field) {
    if (!detail_selection_valid(ui) || ui->text_selection_field != field) return;
    cairo_save(cr);
    size_t a = ui->text_selection_anchor, b = ui->text_selection_extent;
    if (a > b) { size_t t = a; a = b; b = t; }
    Rect r = field == TEXT_SELECTION_TITLE ? L->detail_title : L->desc_area;
    PangoLayoutIter *iter = pango_layout_get_iter(layout);
    do {
        PangoLayoutLine *line = pango_layout_iter_get_line_readonly(iter);
        int from = (int)fmax(line->start_index, (double)a);
        int to = (int)fmin(line->start_index + line->length, (double)b);
        if (from < to) {
            int *ranges = NULL, range_count = 0;
            pango_layout_line_get_x_ranges(line, from, to, &ranges, &range_count);
            PangoRectangle logical = {0};
            pango_layout_iter_get_line_extents(iter, NULL, &logical);
            double y = r.y + logical.y / (double)PANGO_SCALE;
            if (field == TEXT_SELECTION_DESCRIPTION) y -= ui->desc_scroll_y;
            for (int j = 0; j < range_count; j++) {
                double x = r.x + ranges[j * 2] / (double)PANGO_SCALE;
                double w = (ranges[j * 2 + 1] - ranges[j * 2]) / (double)PANGO_SCALE;
                set_cairo_color(cr, ui->cfg->theme.elem_selected.bg, 0.42);
                cairo_rectangle(cr, x, y, fmax(1.0, w),
                                fmax(1.0, logical.height / (double)PANGO_SCALE));
                cairo_fill(cr);
            }
            g_free(ranges);
        }
    } while (pango_layout_iter_next_line(iter));
    pango_layout_iter_free(iter);
    cairo_restore(cr);
}

static double desc_text_width(const UiState *ui, const Layout *L)
{
    double pad = SP_LG;
    double cw = L->right_pane.w - pad * 2.0;
    double text_w = cw - 12.0;
    if (text_w < 40.0) text_w = cw;
    (void)ui;
    return text_w;
}

static void desc_clamp_scroll(UiState *ui, double desc_h) {
    ui->desc_max_scroll = fmax(0.0, ui->desc_link_cache_dh - desc_h);
    if (ui->desc_scroll_y > ui->desc_max_scroll) ui->desc_scroll_y = ui->desc_max_scroll;
    if (ui->desc_scroll_y < 0.0) ui->desc_scroll_y = 0.0;
}

static bool desc_link_cache_needs_measure(const UiState *ui, double text_w) {
    if (ui->desc_link_cache_dh <= 0.0) return true;
    if (fabs(ui->desc_link_cache_w - text_w) > 0.5) return true;
    if (ui->desc_link_count > 0 && ui->desc_link_rect_count == 0) return true;
    return false;
}

static void desc_measure_and_cache_links(UiState *ui, PangoLayout *layout,
                                         const char *desc, double text_w, double desc_h) {
    desc_links_sync(ui, desc);
    if (desc_link_cache_needs_measure(ui, text_w)) {
        int dw = 0, dh = 0;
        pango_layout_get_pixel_size(layout, &dw, &dh);
        ui->desc_link_cache_w = text_w;
        ui->desc_link_cache_dh = (double)dh;
        desc_links_update_rects(ui, layout);
    }
    desc_clamp_scroll(ui, desc_h);
}

static bool desc_links_ensure_rects(UiState *ui, const Layout *L) {
    if (!ui || !L) return false;
    const MediaItem *item = ui_get_detail_item(ui);
    const char *desc = media_item_display_description_for(item, ui->cfg->original_titles);
    if (!desc || !desc[0] || L->desc_area.h <= 10.0) return false;

    desc_links_sync(ui, desc);
    if (ui->desc_link_count == 0) return false;

    double text_w = desc_text_width(ui, L);
    if (text_w < 10.0) return false;
    if (!desc_link_cache_needs_measure(ui, text_w)) {
        desc_clamp_scroll(ui, L->desc_area.h);
        return ui->desc_link_rect_count > 0;
    }

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    if (!surf) return false;
    cairo_t *cr = cairo_create(surf);
    if (!cr) {
        cairo_surface_destroy(surf);
        return false;
    }
    PangoLayout *layout = pango_cairo_create_layout(cr);
    if (layout) {
        desc_layout_apply(ui, layout, desc, text_w);
        desc_measure_and_cache_links(ui, layout, desc, text_w, L->desc_area.h);
        g_object_unref(layout);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    return ui->desc_link_rect_count > 0;
}

static PangoLayout *measure_detail_author(UiState *ui, cairo_t *cr, const MediaItem *item,
                                          double pad_x, double *width, double *line_h) {
    if (!item->author || !item->author[0]) return NULL;
    /* Measure with the same Cairo/Pango context that draws the text.
       The shared measurement layout can differ slightly from the scaled
       render context, which makes Pango ellipsize a name that fits. */
    PangoLayout *al = pango_cairo_create_layout(cr);
    PangoFontDescription *ad = make_font_desc_w(ui, 0.95, PANGO_WEIGHT_BOLD);
    pango_layout_set_font_description(al, ad);
    pango_font_description_free(ad);
    pango_layout_set_text(al, item->author, -1);
    pango_layout_set_width(al, -1);
    pango_layout_set_single_paragraph_mode(al, TRUE);
    int aw = 0, ah = 0;
    pango_layout_get_pixel_size(al, &aw, &ah);

    *width = aw + pad_x * 2.0 + 1.0;
    *line_h = fmax(*line_h, ah + 4.0);
    return al;
}

static void render_detail_author_pill(UiState *ui, cairo_t *cr, Layout *L, PangoLayout *al,
                                      Rect pill, double pad_x, bool fits) {
    const Theme *t = &ui->cfg->theme;
    bool has_author_link = pad_x > 0;
    bool ahot = false;
    if (has_author_link) {
        Rect ar = pill;
        L->detail_author = ar;
        ahot = (ui->hover_id == HIT_DETAIL_AUTHOR || ui->pressed_id == HIT_DETAIL_AUTHOR);
        draw_rounded_rect(cr, ar, 4.0);
        set_cairo_color(cr, ahot ? t->elem_hover.bg : t->elem_normal.bg, ahot ? 1.0 : 0.85);
        cairo_fill(cr);
    }

    if (!fits) {
        double text_max_w = fmax(1.0, pill.w - pad_x * 2.0);
        pango_layout_set_width(al, (int)(text_max_w * PANGO_SCALE));
        pango_layout_set_ellipsize(al, PANGO_ELLIPSIZE_END);
    }
    int lw = 0, lh = 0;
    pango_layout_get_pixel_size(al, &lw, &lh);
    double ty = pill.y + (pill.h - lh) * 0.5;
    set_cairo_color(cr,
                    has_author_link ? (ahot ? t->elem_hover.fg : t->elem_normal.fg)
                                    : t->text_normal.fg,
                    has_author_link ? 1.0 : 0.88);
    cairo_move_to(cr, pill.x + pad_x, ty);
    pango_cairo_show_layout(cr, al);
    cairo_new_path(cr);

    if (has_author_link && ahot) {
        Rect ar = L->detail_author;
        set_cairo_color(cr, t->elem_selected.bg, 0.9);
        cairo_set_line_width(cr, 1.0);
        cairo_move_to(cr, ar.x + 7.0, ar.y + ar.h - 2.0);
        cairo_line_to(cr, ar.x + ar.w - 7.0, ar.y + ar.h - 2.0);
        cairo_stroke(cr);
    }

    g_object_unref(al);
}

static void render_detail_thumbnail(UiState *ui, cairo_t *cr, const MediaItem *item, Rect thumb_box) {
    const Theme *t = &ui->cfg->theme;
    draw_rounded_rect(cr, thumb_box, 8.0);
    set_cairo_color(cr, t->base.bg, 1.0);
    cairo_fill(cr);

    cairo_surface_t *thumb = acquire_thumb(ui, item);
    if (thumb) {
        draw_thumbnail_surface(cr, thumb, thumb_box, 8.0);
    } else {
        draw_thumb_placeholder(cr, t, thumb_box, item->kind);
    }

    if (item->kind == ITEM_VIDEO) {
        bool thumb_hot = (ui->hover_id == HIT_DETAIL_THUMB || ui->pressed_id == HIT_DETAIL_THUMB);
        double diam = thumb_hot ? 44.0 : 36.0;
        double cx = thumb_box.x + thumb_box.w * 0.5;
        double cy = thumb_box.y + thumb_box.h * 0.5;
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx, cy, diam * 0.5, 0.0, 2.0 * M_PI);
        cairo_set_source_rgba(cr, 0.05, 0.06, 0.09, thumb_hot ? 0.86 : 0.72);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, thumb_hot ? 0.75 : 0.35);
        cairo_set_line_width(cr, thumb_hot ? 1.5 : 1.0);
        cairo_stroke(cr);

        double isz = diam * 0.44;
        draw_icon(cr, ICON_PLAY, (Rect){cx - isz * 0.44, cy - isz * 0.5, isz, isz},
                  (ColorRGBA){255, 255, 255, 255}, thumb_hot ? 1.0 : 0.92);
    }

    draw_rounded_rect(cr, thumb_box, 8.0);
    set_cairo_color(cr, ui->hover_id == HIT_DETAIL_THUMB ? t->elem_selected.bg : t->base.fg,
                    ui->hover_id == HIT_DETAIL_THUMB ? 0.85 : 0.25);
    cairo_set_line_width(cr, ui->hover_id == HIT_DETAIL_THUMB ? 1.5 : 1.0);
    cairo_stroke(cr);
}

static void render_right_pane(UiState *ui, cairo_t *cr, Layout *L) {
    detail_layout_cache_clear(ui);
    ui->detail_layout_scale = config_effective_ui_scale(ui->cfg);
    const Theme *t = &ui->cfg->theme;
    Rect rp = L->right_pane;
    L->detail_thumb = (Rect){0};
    L->detail_title = (Rect){0};
    L->detail_author = (Rect){0};
    L->act_play = (Rect){0};
    L->act_autoplay = (Rect){0};
    L->act_playlist = (Rect){0};
    L->act_download = (Rect){0};
    L->act_channel = (Rect){0};
    L->act_recommended = (Rect){0};
    L->act_fav = (Rect){0};
    L->act_copy = (Rect){0};
    L->desc_area = (Rect){0};
    L->desc_scrollbar = (Rect){0};

    if (rp.w <= 2 || rp.h <= 2) return;

    cairo_save(cr);
    cairo_rectangle(cr, rp.x, rp.y, rp.w, rp.h);
    cairo_clip(cr);

    set_cairo_color(cr, t->text_normal.bg, 1.0);
    cairo_rectangle(cr, rp.x, rp.y, rp.w, rp.h);
    cairo_fill(cr);

    const MediaItem *item = ui_get_detail_item(ui);
    if (!item) {
        double isz = 36.0;
        draw_icon(cr, ICON_PLAY,
                  (Rect){rp.x + (rp.w - isz) * 0.5, rp.y + rp.h * 0.5 - isz - SP_SM, isz, isz},
                  t->base.fg, 0.25);
        draw_text_line(cr, ui, "Select a video or search YouTube",
                       rp.x + SP_LG, rp.y + rp.h * 0.5, rp.w - SP_LG * 2.0, ui->cfg->font_size * 2.0,
                       t->text_normal.fg, 0.60, 1.05, false, PANGO_ALIGN_CENTER, false);
        cairo_restore(cr);
        return;
    }

    double pad = SP_LG;
    double cw = rp.w - pad * 2.0;

    /* Measure wrapped actions once, then translate the entire group below the content. */
    double desc_y;
    compute_right_action_rects(ui, L, item, 0,
                               &L->act_play, &L->act_autoplay, &L->act_playlist,
                               &L->act_download, &L->act_channel, &L->act_recommended,
                               &L->act_fav, &L->act_copy, &desc_y);

    /* Title (wrapped, 1.22x bold) */
    const char *disp_title = media_item_display_title_for(item, ui->cfg->original_titles);
    PangoLayout *tl = NULL;
    int title_h = 0;
    if (disp_title && disp_title[0]) {
        tl = pango_cairo_create_layout(cr);
        PangoFontDescription *td = make_font_desc(ui, 1.22, true);
        pango_layout_set_font_description(tl, td);
        pango_font_description_free(td);
        pango_layout_set_text(tl, disp_title, -1);
        pango_layout_set_width(tl, (int)(cw * PANGO_SCALE));
        pango_layout_set_wrap(tl, PANGO_WRAP_WORD_CHAR);
        pango_layout_get_pixel_size(tl, NULL, &title_h);
    }

    bool linked = (item->author_id && item->author_id[0]) || item->kind == ITEM_CHANNEL;
    double author_pad = linked ? 7.0 : 0.0;
    double line_h = ui->cfg->font_size * 1.6, author_w = 0;
    PangoLayout *al = measure_detail_author(ui, cr, item, author_pad, &author_w, &line_h);
    double pill_w = fmin(cw, author_w);
    StrBuf meta;
    sb_init(&meta);
    if (item->view_count_text && item->view_count_text[0]) sb_append(&meta, item->view_count_text);
    if (item->published_text && item->published_text[0]) {
        if (meta.len > 0) sb_append(&meta, "  •  ");
        sb_append(&meta, item->published_text);
    }
    if (item->duration_text && item->duration_text[0]) {
        if (meta.len > 0) sb_append(&meta, "  •  ");
        sb_append(&meta, item->duration_text);
    }
    bool wrap_meta = al && meta.len && cw - pill_w - SP_SM < 120.0;
    double meta_h = (al || meta.len) ? line_h : 0;
    if (wrap_meta) meta_h += line_h + SP_XS;

    double top = pad, gap = SP_SM, thumb_gap = SP_MD;
    double thumb_h = fmin(cw * 9.0 / 16.0, fmax(90.0, fmin(210.0, rp.h * 0.34)));
    if (ui->show_channel_tabs) {
        /* desc_y includes the gap after the final action row. */
        double available = rp.h - SP_SM - (desc_y - SP_MD);
        int gaps = (tl != NULL) + (meta_h > 0);
        double spare = available - title_h - meta_h - top - gaps * gap;
        const double overlay = 44.0; /* Hovered play button diameter. */
        if (spare - thumb_gap < overlay) {
            top = gap = thumb_gap = SP_XS;
            spare = available - title_h - meta_h - top - gaps * gap;
        }
        thumb_h = fmin(thumb_h, spare - thumb_gap);
        if (thumb_h < overlay) thumb_h = 0;
        if (spare < 0) {
            if (tl) {
                pango_layout_set_single_paragraph_mode(tl, TRUE);
                pango_layout_set_ellipsize(tl, PANGO_ELLIPSIZE_END);
                pango_layout_set_height(tl, -1);
                pango_layout_get_pixel_size(tl, NULL, &title_h);
            }
            if (wrap_meta) {
                wrap_meta = false;
                pill_w = fmin(pill_w, (cw - SP_SM) * 0.5);
            }
        }
    }

    double y = rp.y + top;
    if (thumb_h > 0) {
        L->detail_thumb = (Rect){rp.x + pad, y, thumb_h * 16.0 / 9.0, thumb_h};
        render_detail_thumbnail(ui, cr, item, L->detail_thumb);
        y += thumb_h + thumb_gap;
    }
    if (tl) {
        L->detail_title = (Rect){rp.x + pad, y, cw, title_h};
        ui->detail_title_layout = tl;
        set_cairo_color(cr, t->text_normal.fg, 1.0);
        draw_detail_selection(cr, ui, L, tl, TEXT_SELECTION_TITLE);
        cairo_move_to(cr, rp.x + pad, y);
        pango_cairo_show_layout(cr, tl);
        cairo_new_path(cr);
        y += title_h + gap;
    }

    double meta_x = rp.x + pad;
    if (al) {
        Rect pill = {meta_x, y, pill_w, line_h};
        render_detail_author_pill(ui, cr, L, al, pill, author_pad, author_w <= pill_w);
        if (wrap_meta) y += line_h + SP_XS;
        else meta_x += pill_w + SP_SM;
    }
    if (meta.len) {
        draw_text_line(cr, ui, meta.data, meta_x, y, rp.x + pad + cw - meta_x, line_h,
                       t->text_normal.fg, 0.78, 0.92, false, PANGO_ALIGN_LEFT, true);
    }
    if (meta_h > 0) y += line_h + gap;
    sb_free(&meta);

    Rect *actions[] = {&L->act_play, &L->act_autoplay, &L->act_playlist, &L->act_download,
                       &L->act_channel, &L->act_recommended, &L->act_fav, &L->act_copy};
    for (size_t i = 0; i < sizeof(actions) / sizeof(actions[0]); i++)
        if (actions[i]->h > 0) actions[i]->y += y;
    desc_y += y;

    draw_button_ex(cr, ui, L->act_play, ICON_PLAY,
                   primary_label(item),
                   HIT_ACT_PLAY, false, true, true);
    if (L->act_autoplay.w > 0) {
        draw_button_ex(cr, ui, L->act_autoplay, ICON_NONE, autoplay_label(ui),
                       HIT_ACT_AUTOPLAY, ui->cfg->autoplay, true, false);
    }
    if (L->act_playlist.w > 0) {
        draw_button_ex(cr, ui, L->act_playlist, ICON_PLAYLIST, "Play playlist",
                       HIT_ACT_PLAYLIST, false, true, false);
    }
    if (L->act_download.w > 0) {
        double dl_prog = -1.0;
        bool dl_active = player_get_download_progress(item->id, &dl_prog);
        if (dl_active) {
            char dl_lbl[32];
            if (dl_prog >= 0.0) {
                int pct = (int)lround(dl_prog * 100.0);
                if (pct < 0) pct = 0;
                if (pct > 100) pct = 100;
                snprintf(dl_lbl, sizeof(dl_lbl), "Downloading %d%%", pct);
            } else {
                snprintf(dl_lbl, sizeof(dl_lbl), "Downloading...");
            }
            draw_download_progress_button(cr, ui, L->act_download, dl_lbl, dl_prog);
            if (ui->focus_id == HIT_ACT_DOWNLOAD &&
                (!ui->focus_item_id[0] || !strcmp(ui->focus_item_id, item->id)))
                focus_outline(cr, ui, L->act_download, t->elem_normal.bg);
        } else {
            draw_button_ex(cr, ui, L->act_download, ICON_DOWNLOAD,
                           "Download", HIT_ACT_DOWNLOAD, false, true, false);
        }
    }
    if (L->act_channel.w > 0) {
        draw_button_ex(cr, ui, L->act_channel, ICON_CHANNEL, "Channel",
                       HIT_ACT_CHANNEL, false, true, false);
    }
    if (L->act_recommended.w > 0) {
        draw_button_ex(cr, ui, L->act_recommended, ICON_SPARKLE, "Recommended",
                       HIT_ACT_RECOMMENDED, false, true, false);
    }
    if (L->act_fav.w > 0) {
        const char *fid = (item->kind == ITEM_VIDEO) ? item->author_id : item->id;
        bool is_fav = fid && favlist_contains(ui->favs, fid);
        draw_button_ex(cr, ui, L->act_fav,
                       is_fav ? ICON_STAR_FILLED : ICON_STAR,
                       favorite_label(ui, item),
                       HIT_ACT_FAVORITE, is_fav, true, false);
    }
    draw_button_ex(cr, ui, L->act_copy, ICON_COPY, "Copy URL",
                   HIT_ACT_COPY_URL, false, true, false);

    /* Scrollable description */
    double desc_h = (rp.y + rp.h - SP_SM) - desc_y;
    L->desc_area = (Rect){rp.x + pad, desc_y, cw, desc_h > 0 ? desc_h : 0};
    if (desc_h > 10.0) {
        if (ui->focus_zone == FOCUS_DETAIL && (ui->focus_id == HIT_DETAIL_DESCRIPTION || ui->focus_id == HIT_NONE)) {
            Rect fr = {L->desc_area.x - 4.0, L->desc_area.y - 2.0, L->desc_area.w + 8.0, L->desc_area.h + 4.0};
            draw_rounded_rect(cr, fr, 6.0);
            set_cairo_color(cr, readable_color(t, t->text_normal.fg, t->text_normal.bg, 3), 1.0);
            cairo_set_line_width(cr, 2.0);
            cairo_stroke(cr);
        }

        const char *desc = media_item_display_description_for(item, ui->cfg->original_titles);
        desc_links_sync(ui, desc ? desc : "");
        if (desc && desc[0]) {
            double text_w = desc_text_width(ui, L);

            PangoLayout *dl = pango_cairo_create_layout(cr);
            desc_layout_apply(ui, dl, desc, text_w);
            desc_measure_and_cache_links(ui, dl, desc, text_w, desc_h);
            ui->detail_desc_layout = dl;

            cairo_save(cr);
            cairo_rectangle(cr, L->desc_area.x, L->desc_area.y, text_w, L->desc_area.h);
            cairo_clip(cr);
            set_cairo_color(cr, t->text_normal.fg, 0.92);
            draw_detail_selection(cr, ui, L, dl, TEXT_SELECTION_DESCRIPTION);
            cairo_move_to(cr, L->desc_area.x, L->desc_area.y - ui->desc_scroll_y);
            pango_cairo_show_layout(cr, dl);
            cairo_new_path(cr);
            if (ui->focus_id == HIT_DESC_LINK && ui->focus_link >= 0) {
                for (size_t j = 0; j < ui->desc_link_rect_count; j++) {
                    TtLinkRect r = ui->desc_link_rects[j];
                    if (r.link == (size_t)ui->focus_link)
                        focus_outline(cr, ui, (Rect){L->desc_area.x + r.rect.x,
                            L->desc_area.y + r.rect.y - ui->desc_scroll_y, r.rect.w, r.rect.h}, t->text_normal.bg);
                }
            }
            cairo_restore(cr);

            if (ui->desc_max_scroll > 0.0) {
                Rect track = {L->desc_area.x + L->desc_area.w - 6.0, L->desc_area.y, 6.0, L->desc_area.h};
                L->desc_scrollbar = track;
                draw_rounded_rect(cr, track, 3.0);
                set_cairo_color(cr, t->scrollbar_normal.bg, 1.0);
                cairo_fill(cr);

                Rect thumb_r = desc_scrollbar_thumb_rect(ui, track);
                ThemePair sbp = t->scrollbar_normal;
                if (ui->dragging_desc_scrollbar || ui->pressed_id == HIT_DESC_SCROLLBAR) sbp = t->scrollbar_pressed;
                else if (ui->hover_id == HIT_DESC_SCROLLBAR) sbp = t->scrollbar_hover;
                draw_rounded_rect(cr, thumb_r, 3.0);
                set_cairo_color(cr, sbp.fg, 1.0);
                cairo_fill(cr);
            }
        } else {
            ui->desc_max_scroll = 0.0;
        }
    } else {
        ui->desc_max_scroll = 0.0;
    }

    cairo_restore(cr);
}

static bool search_focused(const UiState *ui, bool channel) {
    return ui->focus_zone == FOCUS_SEARCH &&
        ui->focus_id == (channel ? HIT_CHANNEL_SEARCH_BOX : HIT_SEARCH_BOX);
}

static bool search_has_content(const UiState *ui, bool channel) {
    size_t len = channel == ui->editing_channel ? ui->search_len : ui->other_search.len;
    return len || (search_focused(ui, channel) && ui->ime_preedit_len);
}

static void render_search_box(UiState *ui, cairo_t *cr, const Layout *L) {
    const Theme *t = &ui->cfg->theme;
    Rect sb = L->search_box;
    bool focused = search_focused(ui, L->channel_search_input);
    bool composing = focused && ui->ime_preedit_len > 0;
    bool has_text = search_has_content(ui, L->channel_search_input);

    draw_rounded_rect(cr, sb, 6.0);
    set_cairo_color(cr, t->text_normal.bg, 1.0);
    cairo_fill_preserve(cr);
    set_cairo_color(cr, focused ? readable_color(t, t->text_normal.fg, t->text_normal.bg, 3) : t->base.fg, focused ? 1.0 : 0.35);
    cairo_set_line_width(cr, focused ? 2.0 : 1.0);
    cairo_stroke(cr);

    double icon_sz = search_icon_size(ui, sb.h);
    draw_icon(cr, ICON_SEARCH,
              (Rect){sb.x + 10.0, sb.y + (sb.h - icon_sz) * 0.5, icon_sz, icon_sz},
              t->base.fg, focused ? 0.9 : 0.6);

    double text_left = sb.x + 10.0 + icon_sz + 8.0;
    double text_right = has_text ? (L->btn_search_clear.x - 4.0) : (sb.x + sb.w - 8.0);
    double inner_w = text_right - text_left;
    if (inner_w < 10.0) inner_w = 10.0;

    cairo_save(cr);
    cairo_rectangle(cr, text_left, sb.y + 2.0, inner_w, sb.h - 4.0);
    cairo_clip(cr);

    StrBuf composed;
    sb_init(&composed);
    const char *disp = L->channel_search_input ? "Search this channel..." :
        ui->view_kind == UI_VIEW_HISTORY ? "Search watch history..." : "Search YouTube or paste URL...";
    bool is_placeholder = !has_text;
    size_t preedit_start = ui->search_cursor;
    size_t preedit_end = ui->search_cursor;
    size_t caret_byte = ui->search_cursor;
    bool hide_caret = false;
    size_t preedit_sel_a = 0;
    size_t preedit_sel_b = 0;

    if (has_text) {
        if (composing && ui->ime_preedit) {
            sb_append_n(&composed, ui->search_buf, ui->search_cursor);
            preedit_start = composed.len;
            sb_append_n(&composed, ui->ime_preedit, ui->ime_preedit_len);
            preedit_end = composed.len;
            sb_append_n(&composed, ui->search_buf + ui->search_cursor,
                        ui->search_len - ui->search_cursor);
            disp = composed.data ? composed.data : "";

            if (ui->ime_cursor_begin < 0 && ui->ime_cursor_end < 0) {
                hide_caret = true;
                caret_byte = preedit_end;
            } else {
                size_t cb = ui->ime_cursor_begin < 0 ? 0 : (size_t)ui->ime_cursor_begin;
                size_t ce = ui->ime_cursor_end < 0 ? cb : (size_t)ui->ime_cursor_end;
                if (cb > ui->ime_preedit_len) cb = ui->ime_preedit_len;
                if (ce > ui->ime_preedit_len) ce = ui->ime_preedit_len;
                cb = utf8_clamp_pos(ui->ime_preedit, cb, ui->ime_preedit_len);
                ce = utf8_clamp_pos(ui->ime_preedit, ce, ui->ime_preedit_len);
                caret_byte = preedit_start + cb;
                if (cb != ce) {
                    preedit_sel_a = preedit_start + (cb < ce ? cb : ce);
                    preedit_sel_b = preedit_start + (cb < ce ? ce : cb);
                }
            }
        } else {
            disp = ui->search_buf;
            caret_byte = ui->search_cursor;
        }
    }

    PangoLayout *pl = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = make_font_desc(ui, 1.0, false);
    pango_layout_set_font_description(pl, fd);
    pango_font_description_free(fd);
    pango_layout_set_text(pl, disp, -1);

    int tw = 0, th = 0;
    pango_layout_get_pixel_size(pl, &tw, &th);
    double ty = sb.y + (sb.h - th) * 0.5;
    double tx = text_left;

    int cursor_x_px = 0;
    if (!is_placeholder) {
        PangoRectangle pos;
        pango_layout_get_cursor_pos(pl, (int)caret_byte, &pos, NULL);
        cursor_x_px = pos.x / PANGO_SCALE;
        if (cursor_x_px > inner_w - 2.0) {
            tx -= (cursor_x_px - (inner_w - 2.0));
        }
    }
    ui->last_search_tx = tx;

    if (!is_placeholder && ui->search_sel_all && focused && !composing) {
        set_cairo_color(cr, t->text_selected.bg, 0.35);
        cairo_rectangle(cr, tx, sb.y + 4.0, tw, sb.h - 8.0);
        cairo_fill(cr);
    }

    if (composing && preedit_sel_b > preedit_sel_a) {
        PangoRectangle pa, pb;
        pango_layout_get_cursor_pos(pl, (int)preedit_sel_a, &pa, NULL);
        pango_layout_get_cursor_pos(pl, (int)preedit_sel_b, &pb, NULL);
        double sx = tx + (double)pa.x / PANGO_SCALE;
        double sw = (double)(pb.x - pa.x) / PANGO_SCALE;
        if (sw > 0.5) {
            set_cairo_color(cr, t->text_selected.bg, 0.30);
            cairo_rectangle(cr, sx, sb.y + 4.0, sw, sb.h - 8.0);
            cairo_fill(cr);
        }
    }

    set_cairo_color(cr, t->text_normal.fg, is_placeholder ? 0.50 : 1.0);
    cairo_move_to(cr, tx, ty);
    pango_cairo_show_layout(cr, pl);
    cairo_new_path(cr);

    if (composing && preedit_end > preedit_start) {
        PangoRectangle p1, p2;
        pango_layout_get_cursor_pos(pl, (int)preedit_start, &p1, NULL);
        pango_layout_get_cursor_pos(pl, (int)preedit_end, &p2, NULL);
        double ux1 = tx + (double)p1.x / PANGO_SCALE;
        double ux2 = tx + (double)p2.x / PANGO_SCALE;
        if (ux2 > ux1 + 0.5) {
            double uy = ty + th + 1.0;
            if (uy > sb.y + sb.h - 3.0) uy = sb.y + sb.h - 3.0;
            set_cairo_color(cr, t->elem_selected.bg, 0.95);
            cairo_set_line_width(cr, 1.5);
            cairo_move_to(cr, ux1, uy);
            cairo_line_to(cr, ux2, uy);
            cairo_stroke(cr);
        }
    }

    g_object_unref(pl);
    sb_free(&composed);

    double cx = tx + (is_placeholder ? 0.0 : (double)cursor_x_px);
    if (focused && !hide_caret) {
        set_cairo_color(cr, t->text_normal.fg, 0.92);
        cairo_set_line_width(cr, 1.5);
        cairo_move_to(cr, cx, sb.y + 6.0);
        cairo_line_to(cr, cx, sb.y + sb.h - 6.0);
        cairo_stroke(cr);
    }

    if (focused) {
        double sc = config_effective_ui_scale(ui->cfg);
        double clamped_cx = cx;
        if (clamped_cx < text_left) clamped_cx = text_left;
        if (clamped_cx > text_right) clamped_cx = text_right;
        wayland_ime_set_cursor_rect(
            ui->wl,
            (int32_t)lround(clamped_cx * sc),
            (int32_t)lround(sb.y * sc),
            1,
            (int32_t)lround(sb.h * sc));
    }

    cairo_restore(cr);

    if (has_text) {
        Rect cr_btn = L->btn_search_clear;
        HitId clear_id = L->channel_search_input ? HIT_BTN_CHANNEL_CLEAR : HIT_BTN_SEARCH_CLEAR;
        bool hot = (ui->hover_id == clear_id || ui->pressed_id == clear_id);
        if (hot) {
            draw_rounded_rect(cr, cr_btn, 4.0);
            set_cairo_color(cr, ui->pressed_id == clear_id ? t->elem_pressed.bg : t->elem_hover.bg, 1.0);
            cairo_fill(cr);
        }
        double csz = fmin(cr_btn.w, cr_btn.h) * 0.58;
        draw_icon(cr, ICON_CLEAR,
                  (Rect){cr_btn.x + (cr_btn.w - csz) * 0.5, cr_btn.y + (cr_btn.h - csz) * 0.5, csz, csz},
                  hot ? t->elem_hover.fg : t->base.fg, hot ? 1.0 : 0.75);
        if (ui->focus_id == clear_id)
            focus_outline(cr, ui, cr_btn, hot ? (ui->pressed_id == clear_id ?
                t->elem_pressed.bg : t->elem_hover.bg) : t->text_normal.bg);
    }
}

static void render_empty_or_error_list(UiState *ui, cairo_t *cr, const Layout *L) {
    const Theme *t = &ui->cfg->theme;
    Rect la = L->list_area;
    if (la.w <= 20.0 || la.h <= 20.0) return;

    if (ui->error_text[0] != '\0') {
        double cy = la.y + la.h * 0.5 - 32.0;
        draw_text_line(cr, ui, "Unable to Load Content", la.x + SP_LG, cy - 22.0,
                       la.w - SP_LG * 2.0, ui->cfg->font_size * 1.8,
                       t->text_normal.fg, 0.95, 1.05, true, PANGO_ALIGN_CENTER, false);

        PangoLayout *el = pango_cairo_create_layout(cr);
        PangoFontDescription *ed = make_font_desc(ui, 0.92, false);
        pango_layout_set_font_description(el, ed);
        pango_font_description_free(ed);
        pango_layout_set_text(el, ui->error_text, -1);
        pango_layout_set_width(el, (int)((la.w - SP_XL * 2.0) * PANGO_SCALE));
        pango_layout_set_wrap(el, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_alignment(el, PANGO_ALIGN_CENTER);
        set_cairo_color(cr, t->base.fg, 0.9);
        cairo_move_to(cr, la.x + SP_XL, cy + 4.0);
        pango_cairo_show_layout(cr, el);
        cairo_new_path(cr);
        g_object_unref(el);

        draw_button_ex(cr, ui, L->btn_retry, ICON_RETRY, "Retry",
                       HIT_BTN_RETRY, false, true, true);
        return;
    }

    if (ui->busy) {
        draw_text_line(cr, ui, "Loading...", la.x + SP_LG, la.y,
                       la.w - SP_LG * 2.0, la.h,
                       t->base.fg, 0.8, 1.0, false, PANGO_ALIGN_CENTER, true);
        return;
    }

    const char *title = "Welcome to TuiTube";
    const char *sub = "Type a query or paste a YouTube URL above to begin.";
    char tip1[96] = {0}, tip2[96] = {0}, tip3[96] = {0}, tip4[96] = {0};

    if (ui->show_channel_tabs) {
        title = ui->channel_tab == CHANNEL_TAB_SEARCH ? "No matching videos" :
                ui->channel_tab == CHANNEL_TAB_PLAYLISTS ? "No public playlists" :
                ui->channel_tab == CHANNEL_TAB_LIVE ? "No live videos" : "No public videos";
        sub = ui->list.continuation_token ? "More results may be available on the next page." :
              ui->channel_tab == CHANNEL_TAB_SEARCH ? "Try another channel query or choose Videos." :
                                                    "Choose another channel tab or search this channel.";
    } else if (ui->view_kind == UI_VIEW_FAVORITES) {
        title = "No favorite channels or playlists";
        sub = "Select an item and favorite its channel or playlist.";
    } else if (ui->view_kind == UI_VIEW_HISTORY) {
        title = ui->search_len ? "No Matching History" : "Watch History is Empty";
        sub = ui->search_len ? "Try a different title or channel."
                             : ui->cfg->save_history ? "Videos you play will be recorded here automatically."
                             : "Saving history is off. Enable it in Settings.";
    } else if (ui->view_kind == UI_VIEW_SEARCH) {
        title = "No Results Found";
        sub = "Try different keywords or adjust your Search Filters.";
    } else if (ui->view_kind == UI_VIEW_FEED) {
        title = "No Recent Feed Videos";
        sub = "Feed uses favorite channels/playlists. Adjust Feed Age Limit in Settings.";
    } else {
        char k_search[24], k_feed[24], k_fav[24], k_help[24];
        if (!config_format_action_shortcut(ui->cfg, ACT_FOCUS_SEARCH_INPUT, k_search, sizeof(k_search)))
            snprintf(k_search, sizeof(k_search), "(unbound)");
        if (!config_format_action_shortcut(ui->cfg, ACT_SHOW_FEED, k_feed, sizeof(k_feed)))
            snprintf(k_feed, sizeof(k_feed), "(unbound)");
        if (!config_format_action_shortcut(ui->cfg, ACT_SHOW_FAVORITES, k_fav, sizeof(k_fav)))
            snprintf(k_fav, sizeof(k_fav), "(unbound)");
        if (!config_format_action_shortcut(ui->cfg, ACT_TOGGLE_HELP, k_help, sizeof(k_help)))
            snprintf(k_help, sizeof(k_help), "(unbound)");
        snprintf(tip1, sizeof(tip1), "%s  Focus Search", k_search);
        snprintf(tip2, sizeof(tip2), "%s  Subscription Feed", k_feed);
        snprintf(tip3, sizeof(tip3), "%s  Favorites", k_fav);
        snprintf(tip4, sizeof(tip4), "%s  All Shortcuts", k_help);
    }

    double cy = la.y + la.h * 0.36;
    draw_text_line(cr, ui, title, la.x + SP_LG, cy,
                   la.w - SP_LG * 2.0, ui->cfg->font_size * 1.8,
                   t->text_normal.fg, 0.95, 1.12, true, PANGO_ALIGN_CENTER, false);
    draw_text_line(cr, ui, sub, la.x + SP_LG, cy + ui->cfg->font_size * 2.0,
                   la.w - SP_LG * 2.0, ui->cfg->font_size * 1.6,
                   t->base.fg, 0.90, 0.92, false, PANGO_ALIGN_CENTER, false);

    if (tip1[0]) {
        double ty = cy + ui->cfg->font_size * 4.4;
        const char *tips[4] = {tip1, tip2, tip3, tip4};
        for (int i = 0; i < 4; i++) {
            draw_text_line(cr, ui, tips[i], la.x + SP_LG, ty,
                           la.w - SP_LG * 2.0, ui->cfg->font_size * 1.6,
                           t->base.fg, 0.85, 0.88, false, PANGO_ALIGN_CENTER, false);
            ty += ui->cfg->font_size * 1.7;
        }
    }
}

static void build_ctx_menu(UiState *ui, const MediaItem *item, double x, double y, bool detail) {
    CtxMenu *m = &ui->ctx_menu;
    memset(m, 0, sizeof(*m));
    m->hover_idx = -1;
    if (!item) return;
    m->detail = detail;
    m->row = ui->list.count;
    for (size_t i = 0; i < ui->list.count; i++) {
        if (&ui->list.items[i] == item || strcmp(ui->list.items[i].id, item->id) == 0) {
            m->row = i;
            break;
        }
    }
    snprintf(m->video_id, sizeof(m->video_id), "%s", item->id);

    size_t c = 0;
    size_t separators = 0;
#define CTX_ADD(action_, label_, icon_, separator_) do { \
        if (c < CTX_MENU_CAP) { \
            m->actions[c] = (action_); \
            snprintf(m->labels[c], sizeof(m->labels[c]), "%s", (label_)); \
            m->icons[c] = (icon_); \
            m->separator_before[c] = (separator_) && c > 0; \
            if (m->separator_before[c]) separators++; \
            c++; \
        } \
    } while (0)

    bool has_playback = false;
    if (item->kind == ITEM_VIDEO && item->id[0] && ui->cbs.on_activate_item) {
        CTX_ADD(CTX_ACT_PLAY, "Play Video", ICON_PLAY, false);
        if (ui->playing && strcmp(ui->playing->id, item->id) && ui->cbs.queue_entry && ui->cbs.on_play_next) {
            m->session = ui->playing->session;
            m->entry = ui->cbs.queue_entry(ui->user_ctx, m->session);
            if (m->entry > 0) CTX_ADD(CTX_ACT_PLAY_NEXT, "Play Next", ICON_PLAYLIST, false);
        }
        has_playback = true;
        if (ui->cbs.on_play_separate)
            CTX_ADD(CTX_ACT_NEW_WINDOW, "Open mpv in new window", ICON_PLAY, false);
    } else if (item->kind == ITEM_PLAYLIST) {
        if (ui->cbs.on_activate_item) {
            CTX_ADD(CTX_ACT_PLAY, "Open Playlist", ICON_PLAYLIST, false);
            has_playback = true;
        }
        if (ui->cbs.on_play_playlist)
            CTX_ADD(CTX_ACT_PLAYLIST, "Play Playlist", ICON_PLAY, false);
    } else if (item->kind == ITEM_CHANNEL && ui->cbs.on_view_channel && item->id[0]) {
        CTX_ADD(CTX_ACT_CHANNEL, "View Channel", ICON_CHANNEL, false);
        has_playback = true;
    }

    bool has_state = false;
    const char *fid = item->kind == ITEM_VIDEO ? item->author_id : item->id;
    if (ui->cbs.on_toggle_favorite &&
        ((item->kind == ITEM_VIDEO && item->author_id && item->author_id[0]) ||
         (item->kind != ITEM_VIDEO && item->id[0]))) {
        bool is_fav = favlist_contains(ui->favs, fid);
        CTX_ADD(CTX_ACT_FAVORITE,
                is_fav ? (item->kind == ITEM_VIDEO ? "Remove channel from Favorites" :
                          item->kind == ITEM_PLAYLIST ? "Remove playlist from Favorites" :
                          "Remove channel from Favorites") :
                         (item->kind == ITEM_VIDEO ? "Add channel to Favorites" :
                          item->kind == ITEM_PLAYLIST ? "Add playlist to Favorites" :
                          "Add channel to Favorites"),
                is_fav ? ICON_STAR_FILLED : ICON_STAR, !has_state && has_playback);
        has_state = true;
    }
    if (item->kind == ITEM_VIDEO && item->id[0] && ui->cbs.on_mark_watched &&
        !history_contains(ui->history, item->id)) {
        CTX_ADD(CTX_ACT_MARK_WATCHED, "Mark as watched", ICON_HISTORY, !has_state && has_playback);
        has_state = true;
    }

    bool has_navigation = false;
    if (item->kind == ITEM_VIDEO && item->author_id && item->author_id[0] && ui->cbs.on_view_channel) {
        CTX_ADD(CTX_ACT_CHANNEL, "View Channel", ICON_CHANNEL, !has_navigation && (has_playback || has_state));
        has_navigation = true;
    }
    if (item->kind == ITEM_PLAYLIST && item->author_id && item->author_id[0] && ui->cbs.on_view_channel) {
        CTX_ADD(CTX_ACT_CHANNEL, "View Channel", ICON_CHANNEL, !has_navigation && (has_playback || has_state));
        has_navigation = true;
    }
    if (item->kind == ITEM_VIDEO && ui->cbs.on_view_recommended) {
        CTX_ADD(CTX_ACT_RECOMMENDED, "Recommended Videos", ICON_SPARKLE,
                !has_navigation && (has_playback || has_state));
        has_navigation = true;
    }

    bool has_export = false;
    if (item->kind == ITEM_VIDEO && ui->cbs.on_download_video) {
        CTX_ADD(CTX_ACT_DOWNLOAD, "Download Video", ICON_DOWNLOAD,
                has_playback || has_state || has_navigation);
        has_export = true;
    }
    if (detail && detail_selection_valid(ui)) {
        CTX_ADD(CTX_ACT_COPY_SELECTION, "Copy selection", ICON_COPY,
                !has_export && (has_playback || has_state || has_navigation));
        has_export = true;
    }
    CTX_ADD(CTX_ACT_COPY_URL, "Copy URL", ICON_COPY,
            !has_export && (has_playback || has_state || has_navigation));
    has_export = true;
    const char *ctx_disp_title = media_item_display_title_for(item, ui->cfg->original_titles);
    if (ctx_disp_title && ctx_disp_title[0]) {
        CTX_ADD(CTX_ACT_COPY_TITLE, "Copy Title", ICON_COPY, false);
        has_export = true;
    }
    if (detail && media_item_has_description_for(item, ui->cfg->original_titles))
        CTX_ADD(CTX_ACT_COPY_DESC, "Copy Description", ICON_COPY, false);

    if (item->kind == ITEM_VIDEO && item->id[0] && ui->cbs.on_remove_history &&
        history_contains(ui->history, item->id)) {
        CTX_ADD(CTX_ACT_REMOVE_HISTORY, "Remove from watch history", ICON_CLEAR, true);
    }

#undef CTX_ADD

    m->count = c;
    m->selection_field = ui->text_selection_field;
    m->selection_start = ui->text_selection_anchor;
    m->selection_end = ui->text_selection_extent;
    m->selection_source_len = ui->text_selection_source_len;
    m->selection_source_hash = ui->text_selection_source_hash;
    snprintf(m->selection_item_id, sizeof(m->selection_item_id), "%s", ui->text_selection_item_id);

    double W = 1024.0, H = 640.0;
    logical_viewport(ui, &W, &H);
    double row_h = fmax(28.0, align4(ui->cfg->font_size * 2.0));
    double max_tw = 160.0;
    for (size_t i = 0; i < c; i++) {
        double tw = 0.0;
        measure_text_size(ui, m->labels[i], 0.92, PANGO_WEIGHT_NORMAL, &tw, NULL);
        if (tw + 48.0 > max_tw) max_tw = tw + 48.0;
    }
    if (c == 0) return;
    double gap_h = fmax(2.0, fmin(SP_XS, row_h * 0.35));
    row_h = fmin(row_h, fmax(1.0, (H - SP_SM * 3.0 - separators * gap_h) / (double)c));
    double mw = fmin(ceil(max_tw), fmax(1.0, W - SP_SM * 2.0));
    double mh = (double)c * row_h + separators * gap_h + SP_SM;

    double mx = x;
    double my = y;
    if (mx + mw > W - SP_SM) mx = W - SP_SM - mw;
    if (my + mh > H - SP_SM) my = H - SP_SM - mh;
    if (mx < SP_SM) mx = SP_SM;
    if (my < SP_SM) my = SP_SM;

    m->box = (Rect){mx, my, mw, mh};
    double iy = my + SP_XS;
    for (size_t i = 0; i < c; i++) {
        if (m->separator_before[i]) iy += gap_h;
        m->item_rects[i] = (Rect){mx + SP_XS, iy, mw - SP_SM, row_h};
        iy += row_h;
    }
    m->x = mx;
    m->y = my;
    m->open = true;
}

static void region_shortcuts(const UiState *ui, char *out, size_t cap) {
    char results[48], detail[48];
    bool a = config_format_action_shortcut(ui->cfg, ACT_FOCUS_PLAYLIST, results, sizeof(results));
    bool b = config_format_action_shortcut(ui->cfg, ACT_FOCUS_DETAIL, detail, sizeof(detail));
    snprintf(out, cap, "%s%s%s%s%s", a ? results : "", a ? " results" : "",
             a && b ? " / " : "", b ? detail : "", b ? " details" : "");
}

static void menu_shortcuts(const UiState *ui, char *out, size_t cap) {
    snprintf(out, cap, "Right-Click%s", config_match_keybinding(ui->cfg, TT_MOD_SHIFT,
        XKB_KEY_F10) == ACT_NONE ? " / Shift+F10" : "");
}

static const char *control_hint(const UiState *ui, HitId id, KeyAction *action) {
    *action = ACT_NONE;
    switch (id) {
        case HIT_BTN_BACK: *action = ACT_NAV_BACK; return "Back";
        case HIT_SEARCH_BOX: *action = ACT_FOCUS_SEARCH_INPUT; return "Search input";
        case HIT_CHANNEL_SEARCH_BOX: *action = ACT_FOCUS_SEARCH_INPUT; return "Search this channel";
        case HIT_BTN_SEARCH_CLEAR: return "Clear search";
        case HIT_BTN_CHANNEL_CLEAR: return "Clear channel search";
        case HIT_BTN_GO: return "Search YouTube";
        case HIT_BTN_CHANNEL_GO: return "Search this channel";
        case HIT_BTN_CHANNEL_CLOSE: return "Close channel search";
        case HIT_BTN_FILTERS: return "Search filters";
        case HIT_BTN_FEED: *action = ACT_SHOW_FEED; return "Feed";
        case HIT_BTN_FAVS: *action = ACT_SHOW_FAVORITES; return "Favorites — channels and playlists";
        case HIT_BTN_HISTORY: *action = ACT_SHOW_HISTORY; return "Watch history";
        case HIT_BTN_HELP: *action = ACT_TOGGLE_HELP; return "Help";
        case HIT_BTN_SETTINGS: *action = ACT_SHOW_SETTINGS; return "Settings";
        case HIT_BTN_SORT: return "Sort results";
        case HIT_BTN_TYPE: return "Result type";
        case HIT_BTN_LIVE: return "Live filter";
        case HIT_BTN_CHAN_VIDEOS: return "Channel videos";
        case HIT_BTN_CHAN_LIVE: return "Channel live streams";
        case HIT_BTN_CHAN_PLAYLISTS: return "Channel playlists";
        case HIT_BTN_SEARCH_YOUTUBE: return ui->channel_search_open ? "Hide channel search" : "Search this channel";
        case HIT_BTN_CHAN_SORT: return ui->channel_sort == CHANNEL_SORT_NEWEST ?
            "Newest uploads; active live streams first" : "Channel video order from YouTube";
        case HIT_BTN_NEXT_PAGE: *action = ACT_NEXT_PAGE; return "Next page";
        case HIT_BTN_RETRY: return "Retry";
        case HIT_NOW_PLAYING: return "Show playing video";
        case HIT_LIST_AREA: {
            static char hint[256];
            char regions[128], menu[48];
            region_shortcuts(ui, regions, sizeof(regions));
            menu_shortcuts(ui, menu, sizeof(menu));
            snprintf(hint, sizeof(hint), "Results%s%s — %s menu", regions[0] ? " — " : "",
                     regions, menu);
            return hint;
        }
        case HIT_DETAIL_DESCRIPTION: return "Description — arrows scroll";
        case HIT_DESC_LINK: return "Open description URL";
        case HIT_ACT_AUTOPLAY: return "Autoplay";
        case HIT_ACT_PLAYLIST: *action = ACT_PLAY_PLAYLIST; return "Play playlist";
        case HIT_ACT_DOWNLOAD: *action = ACT_DOWNLOAD_VIDEO; return "Download";
        case HIT_ACT_CHANNEL: *action = ACT_VIEW_USER_VIDEOS; return "Channel";
        case HIT_ACT_RECOMMENDED: *action = ACT_VIEW_RECOMMENDED_VIDEOS; return "Recommended";
        case HIT_ACT_COPY_URL: *action = ACT_COPY_VIDEO_URL; return "Copy URL";
        case HIT_ACT_PLAY: { *action = ACT_PLAY_VIDEO; const MediaItem *it = ui_get_detail_item(ui); return it ? primary_label(it) : NULL; }
        case HIT_ACT_FAVORITE: {
            *action = ACT_ADD_FAVORITES;
            const MediaItem *it = ui_get_detail_item(ui);
            return it ? favorite_label(ui, it) : NULL;
        }
        default: return NULL;
    }
}

static const char *current_control_hint(const UiState *ui, KeyAction *action) {
    const char *hint = control_hint(ui, ui->keyboard_hints ? ui->focus_id : ui->hover_id, action);
    return hint ? hint : control_hint(ui, ui->focus_id, action);
}

static void render_ctx_menu(const UiState *ui, cairo_t *cr) {
    const CtxMenu *m = &ui->ctx_menu;
    if (!m->open || m->count == 0) return;
    const Theme *t = &ui->cfg->theme;

    /* Soft drop shadow */
    draw_rounded_rect(cr, (Rect){m->box.x + 2.0, m->box.y + 4.0, m->box.w, m->box.h}, 8.0);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.28);
    cairo_fill(cr);

    draw_rounded_rect(cr, m->box, 8.0);
    set_cairo_color(cr, t->elem_normal.bg, 1.0);
    cairo_fill_preserve(cr);
    set_cairo_color(cr, t->base.fg, 0.30);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);

    double isz = fmax(13.0, ui->cfg->font_size * 0.95);
    for (size_t i = 0; i < m->count; i++) {
        if (m->separator_before[i] && i > 0) {
            double sy = m->item_rects[i].y - SP_XS * 0.5;
            set_cairo_color(cr, t->base.fg, 0.18);
            cairo_set_line_width(cr, 1.0);
            cairo_move_to(cr, m->box.x + SP_SM, sy);
            cairo_line_to(cr, m->box.x + m->box.w - SP_SM, sy);
            cairo_stroke(cr);
        }
        Rect r = m->item_rects[i];
        bool hot = ((ssize_t)i == m->hover_idx || i == m->keyboard_idx);
        ThemePair tp = hot ? t->elem_hover : t->elem_normal;
        if (hot) {
            draw_rounded_rect(cr, r, 5.0);
            set_cairo_color(cr, tp.bg, 1.0);
            cairo_fill(cr);
        }
        if (i == m->keyboard_idx) focus_outline(cr, ui, r, tp.bg);
        draw_icon(cr, m->icons[i],
                  (Rect){r.x + SP_SM, r.y + (r.h - isz) * 0.5, isz, isz},
                  tp.fg, hot ? 1.0 : 0.85);
        draw_text_line(cr, ui, m->labels[i], r.x + SP_SM + isz + SP_SM, r.y,
                       r.w - (SP_SM * 2.0 + isz + SP_XS), r.h,
                       tp.fg, 1.0, 0.92, false, PANGO_ALIGN_LEFT, true);
    }
}

static PangoLayout *help_text_layout(cairo_t *cr, const UiState *ui,
                                    const char *text, double width, double scale, bool bold) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = make_font_desc(ui, scale, bold);
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_text(layout, text, -1);
    pango_layout_set_width(layout, (int)(fmax(1.0, width) * PANGO_SCALE));
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    return layout;
}

static const struct {
    const char *label, *help;
    SettingField field;
    const char *section;
} settings_rows[ROW_COUNT] = {
    [ROW_QUALITY] = {"Playback Quality", "Applies to the next video", SETTING_FORMAT, "Playback"},
    [ROW_CODEC] = {"Video Codec", "Preferred codec for future playback", SETTING_FORMAT, NULL},
    [ROW_SPONSOR] = {"SponsorBlock", "Auto and Manual look up skips with a third party", SETTING_SPONSOR, NULL},
    [ROW_REUSE_PLAYER] = {"Reuse Player Window", "Reuses standalone mpv for the next video", SETTING_REUSE_PLAYER, NULL},
    [ROW_HIDE_SHORTS] = {"Hide Shorts", "Filters Shorts from discovery results", SETTING_HIDE_SHORTS, "Browsing"},
    [ROW_HIDE_MEMBERS_ONLY] = {"Hide Members-Only Videos", "Filters marked members-only items", SETTING_HIDE_MEMBERS_ONLY, NULL},
    [ROW_ORIGINAL_TITLES] = {"Original Titles and Descriptions", "Prefers original text when available", SETTING_ORIGINAL_TITLES, NULL},
    [ROW_SINGLE_CLICK] = {"Single-Click to Open", "Single click plays or opens an item", SETTING_SINGLE_CLICK, NULL},
    [ROW_INFINITE] = {"Infinite Scroll", "Loads more results near the end", SETTING_INFINITE, NULL},
    [ROW_HISTORY] = {"Save History", "Turning off keeps existing history", SETTING_HISTORY, "Watch History"},
    [ROW_DIM] = {"Dim Watched Videos", "Makes watched items less prominent", SETTING_DIM, NULL},
    [ROW_THEME] = {"Theme", "Custom themes are read-only here", SETTING_THEME, "Appearance"},
    [ROW_SCALE] = {"UI Scale", "Auto follows display scaling", SETTING_SCALE, NULL},
    [ROW_FONT] = {"Font Size", "Text size in logical pixels", SETTING_FONT, NULL},
    [ROW_THUMB] = {"Thumbnail Size", "Adjusts result row density", SETTING_THUMB, NULL},
    [ROW_METADATA] = {"Show Extra Metadata", "Adds details to result rows", SETTING_METADATA, NULL},
    [ROW_FEED_HIDE_SHORTS] = {"Hide Shorts in Feed", "Filters Shorts from new Feed results", SETTING_FEED_HIDE_SHORTS, "Feed"},
    [ROW_FEED_AGE] = {"Feed Age Limit", "Filters older videos on future requests", SETTING_FEED_AGE, NULL},
    [ROW_FEED_LIMIT] = {"Videos per Channel", "Limits videos from each channel", SETTING_FEED_LIMIT, NULL},
    [ROW_PLAYBACK_OSD] = {"Show Playback Messages", "Show loading, retry and error messages in mpv.", SETTING_PLAYBACK_OSD, "Playback Help"},
    [ROW_AUTO_RETRY] = {"Retry Failed Playback Once", "Try once more after certain startup errors.", SETTING_AUTO_RETRY, NULL},
};

/* Shared content coordinates: headings add space without becoming row identities. */
static double settings_row_top(double row_height, double heading_height, int row) {
    double top = row * row_height;
    for (int i = 0; i <= row && i < ROW_COUNT; i++) {
        if (settings_rows[i].section) top += heading_height;
    }
    return top;
}

static double settings_rows_height(double row_height, double heading_height) {
    return settings_row_top(row_height, heading_height, ROW_COUNT);
}

enum { SETTINGS_QUALITY_1080P60 = 4 };
static const char *const settings_quality[] = {
    "Default", "480p", "720p", "1080p",
    [SETTINGS_QUALITY_1080P60] = "1080p60", "1440p60", "2160p60"
};
enum { SETTINGS_QUALITY_COUNT = sizeof(settings_quality) / sizeof(settings_quality[0]) };
static const char *const settings_codec[] = {"Auto", "Prefer AV1", "Prefer VP9", "Prefer H.264"};
static const char *const settings_suffix[] = {"", "_av1", "_vp9", "_avc"};
static const char *const settings_sponsor[] = {
    [SPONSORBLOCK_OFF] = "Off", [SPONSORBLOCK_MANUAL] = "Manual", [SPONSORBLOCK_AUTO] = "Auto"
};

enum { SETTINGS_AGE_DEFAULT = 3 };
static const char *const settings_ages[] = {
    "1 day", "1 week", "2 weeks", [SETTINGS_AGE_DEFAULT] = CONFIG_DEFAULT_FEED_AGE,
    "3 months", "6 months", "1 year"
};

static int settings_age_index(const char *age) {
    for (int i = 0; age && i < 7; i++) if (!strcmp(age, settings_ages[i])) return i;
    return -1;
}

static bool settings_numeric(int row) {
    return row == ROW_FONT || row == ROW_THUMB || row == ROW_FEED_LIMIT;
}

static bool settings_row_locked(const SettingsPanel *s, int row) {
    return (row == ROW_THEME && s->theme_locked) || (row == ROW_CODEC && s->codec_locked);
}

static const char *const settings_themes[] = {"dark", "light", "yuuka", "catppuccin-mocha", "custom"};
static const char *const settings_theme_labels[] = {"Dark", "Light", "Yuuka", "Catppuccin Mocha", "Custom"};
enum {
    SETTINGS_THEME_COUNT = sizeof(settings_themes) / sizeof(settings_themes[0]),
    SETTINGS_BUILTIN_THEME_COUNT = SETTINGS_THEME_COUNT - 1 /* Custom stays read-only. */
};
_Static_assert(SETTINGS_THEME_COUNT == sizeof(settings_theme_labels) / sizeof(settings_theme_labels[0]),
               "Theme identifiers and labels must stay aligned");

static int settings_option_count(const SettingsPanel *s, int row) {
    if (settings_row_locked(s, row)) return 0;
    switch (row) {
        case ROW_FEED_AGE: return 7;
        case ROW_SCALE: return 12;
        case ROW_THEME: return SETTINGS_BUILTIN_THEME_COUNT;
        case ROW_QUALITY: return SETTINGS_QUALITY_COUNT;
        case ROW_CODEC: return 4;
        case ROW_SPONSOR: return 3;
        case ROW_HISTORY: case ROW_INFINITE: case ROW_DIM: case ROW_METADATA:
        case ROW_HIDE_SHORTS: case ROW_FEED_HIDE_SHORTS: case ROW_HIDE_MEMBERS_ONLY:
        case ROW_ORIGINAL_TITLES: case ROW_PLAYBACK_OSD: case ROW_REUSE_PLAYER:
        case ROW_SINGLE_CLICK: case ROW_AUTO_RETRY: return 2;
        default: return 0;
    }
}

static double settings_scale_option(int option) {
    return option ? (option + 1) * 0.25 : 0.0;
}

static int settings_theme_index(const char *name) {
    for (int i = 0; name && i < SETTINGS_THEME_COUNT; i++) {
        if (tt_strcasecmp(name, settings_themes[i]) == 0) return i;
    }
    return -1;
}

static void settings_format_text(int quality, int codec, char *out, size_t cap) {
    snprintf(out, cap, "%s%s", quality ? settings_quality[quality] : "", settings_suffix[codec]);
}

static void settings_read_format(SettingsPanel *s, const char *format) {
    if (!format || !format[0]) return;
    for (int quality = 1; quality < SETTINGS_QUALITY_COUNT; quality++) {
        for (int codec = 0; codec < 4; codec++) {
            char candidate[32];
            settings_format_text(quality, codec, candidate, sizeof(candidate));
            if (strcmp(format, candidate) != 0) continue;
            s->pending_quality = quality;
            s->pending_codec = codec;
            return;
        }
    }
    s->pending_quality = s->pending_codec = -1;
}

static SettingsValues settings_values(const UiState *ui) {
    const TuiTubeConfig *cfg = ui->cfg;
    const SettingsPanel *s = &ui->settings;
    return (SettingsValues){
        .scale = cfg->scale, .font = cfg->font_size, .thumb = cfg->thumb_size,
        .theme = cfg->theme_name,
        .options = {
            [ROW_HIDE_SHORTS] = s->pending[ROW_HIDE_SHORTS],
            [ROW_FEED_HIDE_SHORTS] = s->pending[ROW_FEED_HIDE_SHORTS],
            [ROW_AUTO_RETRY] = s->pending[ROW_AUTO_RETRY],
            [ROW_HIDE_MEMBERS_ONLY] = s->pending[ROW_HIDE_MEMBERS_ONLY],
            [ROW_ORIGINAL_TITLES] = s->pending[ROW_ORIGINAL_TITLES],
            [ROW_PLAYBACK_OSD] = s->pending[ROW_PLAYBACK_OSD],
            [ROW_REUSE_PLAYER] = s->pending[ROW_REUSE_PLAYER],
            [ROW_FEED_AGE] = s->pending[ROW_FEED_AGE],
            [ROW_FEED_LIMIT] = s->pending[ROW_FEED_LIMIT],
            [ROW_QUALITY] = s->pending_quality,
            [ROW_CODEC] = s->codec_locked && s->pending_codec >= 0 ? 0 : s->pending_codec,
            [ROW_SPONSOR] = s->pending_sponsor, [ROW_HISTORY] = s->pending_history,
            [ROW_INFINITE] = cfg->infinite_scroll, [ROW_DIM] = cfg->dim_watched_videos,
            [ROW_METADATA] = cfg->show_extra_metadata, [ROW_SINGLE_CLICK] = cfg->single_click_select,
        },
    };
}

static const SettingsValues settings_defaults = {
    .scale = CONFIG_DEFAULT_SCALE, .font = CONFIG_DEFAULT_FONT_SIZE,
    .thumb = CONFIG_DEFAULT_THUMB_SIZE, .theme = CONFIG_DEFAULT_THEME,
    .options = {
        [ROW_HIDE_SHORTS] = CONFIG_DEFAULT_HIDE_SHORTS,
        [ROW_FEED_HIDE_SHORTS] = CONFIG_DEFAULT_FEED_HIDE_SHORTS,
        [ROW_AUTO_RETRY] = true,
        [ROW_HIDE_MEMBERS_ONLY] = CONFIG_DEFAULT_HIDE_MEMBERS_ONLY,
        [ROW_ORIGINAL_TITLES] = CONFIG_DEFAULT_ORIGINAL_TITLES,
        [ROW_PLAYBACK_OSD] = true,
        [ROW_REUSE_PLAYER] = CONFIG_DEFAULT_REUSE_PLAYER,
        [ROW_FEED_AGE] = SETTINGS_AGE_DEFAULT,
        [ROW_FEED_LIMIT] = CONFIG_DEFAULT_FEED_LIMIT,
        [ROW_SPONSOR] = CONFIG_DEFAULT_SPONSORBLOCK, [ROW_HISTORY] = CONFIG_DEFAULT_SAVE_HISTORY,
        [ROW_INFINITE] = CONFIG_DEFAULT_INFINITE_SCROLL, [ROW_DIM] = CONFIG_DEFAULT_DIM_WATCHED,
        [ROW_METADATA] = CONFIG_DEFAULT_EXTRA_METADATA, [ROW_SINGLE_CLICK] = CONFIG_DEFAULT_SINGLE_CLICK,
    },
};

static unsigned settings_diff(const UiState *ui, SettingsValues reference) {
    SettingsValues current = settings_values(ui);
    unsigned changed = 0;
    if (reference.scale != current.scale) changed |= 1u << ROW_SCALE;
    if (reference.font != current.font) changed |= 1u << ROW_FONT;
    if (!ui->settings.theme_locked &&
        tt_strcasecmp(reference.theme ? reference.theme : "", current.theme ? current.theme : "") != 0) {
        changed |= 1u << ROW_THEME;
    }
    if (reference.thumb != current.thumb) changed |= 1u << ROW_THUMB;
    for (int row = 0; row < ROW_COUNT; row++) {
        if (!settings_row_locked(&ui->settings, row) &&
            reference.options[row] != current.options[row]) changed |= 1u << row;
    }
    return changed;
}

static unsigned settings_changed(const UiState *ui) {
    return settings_diff(ui, ui->settings.original);
}

static void settings_value_text(SettingsValues v, int row, char *out, size_t cap) {
    int option = v.options[row];
    switch (row) {
        case ROW_SCALE:
            if (v.scale == 0.0) snprintf(out, cap, "Auto");
            else {
                snprintf(out, cap, "%.15g", v.scale);
                if (strtod(out, NULL) != v.scale) snprintf(out, cap, "%.17g", v.scale);
            }
            break;
        case ROW_FONT: snprintf(out, cap, "%d", v.font); break;
        case ROW_THEME: {
            int i = settings_theme_index(v.theme);
            snprintf(out, cap, "%s", i >= 0 ? settings_theme_labels[i] : v.theme ? v.theme : "");
            break;
        }
        case ROW_THUMB: snprintf(out, cap, "%d", v.thumb); break;
        case ROW_QUALITY:
            snprintf(out, cap, "%s", option < 0 ? "Custom" : settings_quality[option]);
            break;
        case ROW_CODEC:
            snprintf(out, cap, "%s", option < 0 ? "Custom" : settings_codec[option]);
            break;
        case ROW_FEED_AGE: snprintf(out, cap, "%s", option < 0 ? "Custom" : settings_ages[option]); break;
        case ROW_FEED_LIMIT: snprintf(out, cap, "%d", option); break;
        case ROW_SPONSOR: snprintf(out, cap, "%s", settings_sponsor[option]); break;
        default: snprintf(out, cap, "%s", option ? "On" : "Off"); break;
    }
}

static PangoLayout *settings_message_layout(UiState *ui, double width, double scale);

static void settings_layout(UiState *ui, SettingsLayout *layout) {
    double w, h;
    logical_viewport(ui, &w, &h);
    Rect box = modal_frame(ui, w, h);
    box.h = fmin(box.h, h * 0.85);
    box.y = (h - box.h) * 0.5;
    double text_width_limit = fmax(box.w / 19.0, 11.0 / config_effective_ui_scale(ui->cfg));
    double text = fmin(ui->cfg->font_size * 1.20, fmin(text_width_limit, box.h / 8.5));
    double control = fmax(1.0, text * 1.75);
    double pad = fmin(SP_LG, fmin(box.w, box.h) * 0.05);
    double row_content = 2.80 * control + pad * 0.5;
    double row = row_content + fmin(SP_SM, text * 0.45);
    bool preview = ui->settings.mode == SETTINGS_PREVIEW;
    double width = box.w - 2.0 * pad;
    double text_scale = text / ui->cfg->font_size;
    PangoLayout *message = settings_message_layout(ui, width - pad, text_scale);
    int message_h = 0;
    if (message) pango_layout_get_pixel_size(message, NULL, &message_h);
    double content_h = (preview ? settings_rows_height(row, control) : 0.0) + message_h;
    double height = fmin(box.h, content_h + 2.0 * control + 4.0 * pad);
    box.y += (box.h - height) * 0.5;
    box.h = height;
    Rect body = {box.x + pad, box.y + control + 2.0 * pad, box.w - 2.0 * pad,
                 fmax(1.0, box.h - 2.0 * control - 4.0 * pad)};
    double button_w = (body.w - pad) / 2.0;
    *layout = (SettingsLayout){
        .box = box, .body = body, .heading = {body.x, box.y + pad, body.w, control},
        .back = {body.x, box.y + box.h - pad - control, button_w, control},
        .save = {body.x + button_w + pad, box.y + box.h - pad - control, button_w, control},
        .row = row, .row_content = row_content, .control = control, .pad = pad,
        .text_scale = text_scale
    };
    ui->settings.max_scroll = fmax(0.0, content_h - body.h);
    ui->settings.scroll = fmax(0.0, fmin(ui->settings.scroll, ui->settings.max_scroll));
}

static Rect settings_row_control(const SettingsLayout *l, double y) {
    double w = l->body.w * 0.38;
    return (Rect){l->body.x + l->body.w - w - 4.0, y + (l->row_content - l->control) * 0.5,
                  w, l->control};
}

static Rect settings_reset_rect(const SettingsLayout *l, Rect value) {
    double gap = fmin(SP_SM, l->pad * 0.5);
    return (Rect){value.x - gap - l->control, value.y, l->control, l->control};
}

typedef struct {
    Rect box;
    int visible;
    double item_h;
} SettingsDropdown;

static SettingsDropdown settings_dropdown_layout(const SettingsPanel *s, const SettingsLayout *l) {
    double y = l->body.y + settings_row_top(l->row, l->control, s->focus) - s->scroll;
    Rect anchor = settings_row_control(l, y);
    double item_h = fmin(l->control, l->body.h);
    int count = settings_option_count(s, s->focus);
    int visible = (int)fmin(count, floor(l->body.h / item_h));
    double height = visible * item_h;
    double bottom = l->body.y + l->body.h;
    double top = anchor.y + anchor.h;
    if (top + height > bottom && anchor.y - height >= l->body.y) top = anchor.y - height;
    top = fmax(l->body.y, fmin(top, bottom - height));
    return (SettingsDropdown){{anchor.x, top, anchor.w, height}, visible, item_h};
}

static Rect settings_option_rect(const SettingsDropdown *menu, int index) {
    return (Rect){menu->box.x, menu->box.y + index * menu->item_h,
                  menu->box.w, menu->item_h};
}

static void settings_style_text(PangoLayout *layout, const UiState *ui, const char *text,
                                double width, double scale, bool bold) {
    PangoFontDescription *font = make_font_desc(ui, scale, bold);
    // Cairo scales these logical font sizes, including on very small windows at 3×.
    pango_font_description_set_absolute_size(font, fmax(1.0, ui->cfg->font_size * scale) * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_text(layout, text, -1);
    pango_layout_set_width(layout, (int)(fmax(1.0, width) * PANGO_SCALE));
}

static PangoLayout *settings_message_layout(UiState *ui, double width, double scale) {
    SettingsPanel *s = &ui->settings;
    if (!s->message.len) return NULL;
    if (!s->message_layout) {
        s->message_layout = pango_layout_new(pango_layout_get_context(ui->measure_pl));
        pango_layout_set_wrap(s->message_layout, PANGO_WRAP_WORD_CHAR);
    } else if (s->message_width == width && s->message_font == scale * ui->cfg->font_size) {
        return s->message_layout;
    }
    s->message_width = width;
    s->message_font = scale * ui->cfg->font_size;
    settings_style_text(s->message_layout, ui, s->message.data, width, scale, false);
    return s->message_layout;
}

static void settings_clear_message(SettingsPanel *s) {
    sb_clear(&s->message);
    g_clear_object(&s->message_layout);
}

static void settings_text_line(cairo_t *cr, const UiState *ui, Rect r, const char *text,
                               ColorRGBA fg, double opacity, double scale, bool bold,
                               PangoAlignment align) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    settings_style_text(layout, ui, text, r.w, scale, bold);
    pango_layout_set_single_paragraph_mode(layout, TRUE);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_alignment(layout, align);
    int height;
    pango_layout_get_pixel_size(layout, NULL, &height);
    set_cairo_color(cr, fg, opacity);
    cairo_move_to(cr, r.x, r.y + (r.h - height) * 0.5);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

static void settings_button(cairo_t *cr, const UiState *ui, const SettingsLayout *l,
                            Rect r, const char *text, bool focused, bool enabled, bool primary) {
    const Theme *t = &ui->cfg->theme;
    ThemePair colors = primary || (focused && enabled) ? t->elem_selected : t->elem_normal;
    draw_rounded_rect(cr, r, 5.0);
    set_cairo_color(cr, colors.bg, enabled ? 1.0 : 0.4);
    cairo_fill(cr);
    if (focused && enabled) {
        draw_rounded_rect(cr, r, 5.0);
        set_cairo_color(cr, colors.fg, 1.0);
        cairo_set_line_width(cr, 1.0);
        cairo_stroke(cr);
    }
    settings_text_line(cr, ui, r, text, colors.fg, enabled ? 1.0 : 0.58,
                       l->text_scale, enabled && (focused || primary), PANGO_ALIGN_CENTER);
}

/* Fit theme labels and the closed control caption using the current font. */
static double settings_theme_text_scale(const UiState *ui, const SettingsLayout *l,
                                        Rect box, const char *caption) {
    PangoLayout *text = pango_layout_new(pango_layout_get_context(ui->measure_pl));
    double scale = l->text_scale;
    double available = fmax(1.0, box.w - 8.0);
    for (;;) {
        settings_style_text(text, ui, caption, box.w, scale, true);
        pango_layout_set_width(text, -1);
        int width;
        pango_layout_get_pixel_size(text, &width, NULL);
        if (width <= available || ui->cfg->font_size * scale <= 1.0) break;
        // Hinting can change glyph widths in steps; remeasure after shrinking.
        scale *= available / width;
    }
    g_object_unref(text);
    return scale;
}

static void render_settings_dropdown(UiState *ui, cairo_t *cr, const SettingsLayout *l) {
    SettingsPanel *s = &ui->settings;
    SettingsDropdown menu = settings_dropdown_layout(s, l);
    int count = settings_option_count(s, s->focus);
    if (s->reveal && s->option >= 0) {
        if (s->option < s->option_offset) s->option_offset = s->option;
        if (s->option >= s->option_offset + menu.visible) {
            s->option_offset = s->option - menu.visible + 1;
        }
    }
    s->option_offset = (int)fmin(s->option_offset, count - menu.visible);
    ColorRGBA bg = ui->cfg->theme.text_normal.bg;
    bg.a = 255;
    draw_rounded_rect(cr, menu.box, 5.0);
    set_cairo_color(cr, bg, 1.0);
    cairo_fill_preserve(cr);
    set_cairo_color(cr, ui->cfg->theme.base.fg, 0.6);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);
    for (int i = 0; i < menu.visible; i++) {
        int choice = s->option_offset + i;
        SettingsValues value = {0};
        if (s->focus == ROW_SCALE) value.scale = settings_scale_option(choice);
        value.options[s->focus] = s->focus == ROW_SPONSOR ? SPONSORBLOCK_AUTO - choice : choice;
        char label[64];
        if (s->focus == ROW_THEME) {
            snprintf(label, sizeof(label), "%s", settings_theme_labels[choice]);
        } else {
            settings_value_text(value, s->focus, label, sizeof(label));
        }
        Rect option = settings_option_rect(&menu, i);
        SettingsLayout option_style = *l;
        if (s->focus == ROW_THEME) {
            option_style.text_scale = settings_theme_text_scale(ui, l, option, label);
        }
        settings_button(cr, ui, &option_style, option, label, s->option == choice, true, false);
    }
    if (menu.visible < count) {
        double thumb = menu.box.h * menu.visible / count;
        double y = menu.box.y + (menu.box.h - thumb) * s->option_offset / (count - menu.visible);
        cairo_rectangle(cr, menu.box.x + menu.box.w - 3.0, y, 2.0, thumb);
        set_cairo_color(cr, ui->cfg->theme.base.fg, 0.65);
        cairo_fill(cr);
    }
}

static void render_settings(UiState *ui, cairo_t *cr) {
    SettingsPanel *s = &ui->settings;
    if (s->mode == SETTINGS_CLOSED) return;
    SettingsLayout l;
    settings_layout(ui, &l);
    const Theme *t = &ui->cfg->theme;
    cairo_save(cr);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.55);
    cairo_paint(cr);
    draw_rounded_rect(cr, l.box, 10.0);
    set_cairo_color(cr, t->text_normal.bg, 1.0);
    cairo_fill_preserve(cr);
    set_cairo_color(cr, t->base.fg, 0.45);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);
    bool preview = s->mode == SETTINGS_PREVIEW;
    bool saved = s->mode == SETTINGS_SAVED;
    bool unsaved = preview && settings_changed(ui);
    Rect heading = l.heading;
    if (unsaved) {
        double width = heading.w * 0.58;
        Rect badge = {heading.x + heading.w - width, heading.y, width, heading.h};
        heading.w -= width + l.pad;
        draw_rounded_rect(cr, badge, 5.0);
        set_cairo_color(cr, t->elem_normal.bg, 1.0);
        cairo_fill(cr);
        settings_text_line(cr, ui, badge, "Unsaved changes", t->elem_normal.fg,
                           1.0, l.text_scale, true, PANGO_ALIGN_CENTER);
    }
    settings_text_line(cr, ui, heading,
        preview ? "Settings" : saved ? "Settings saved" : "Save settings changes?",
        t->base.fg, 1.0, l.text_scale, true, PANGO_ALIGN_LEFT);

    cairo_save(cr);
    cairo_rectangle(cr, l.body.x, l.body.y, l.body.w, l.body.h);
    cairo_clip(cr);
    PangoLayout *message = s->message.len ? s->message_layout : NULL;
    int message_h = 0;
    if (message) pango_layout_get_pixel_size(message, NULL, &message_h);
    double rows_h = preview ? settings_rows_height(l.row, l.control) : 0.0;
    s->max_scroll = fmax(0.0, rows_h + message_h - l.body.h);
    s->scroll = fmin(s->scroll, s->max_scroll);
    if (preview && s->reveal && !s->dropdown && s->focus >= 0 && s->focus < ROW_COUNT) {
        double top = settings_row_top(l.row, l.control, s->focus);
        double height = l.row;
        if (top + height > s->scroll + l.body.h) s->scroll = top + height - l.body.h;
        s->scroll = fmax(0.0, fmin(top, fmin(s->scroll, s->max_scroll)));
    }
    if (preview) {
        SettingsValues current = settings_values(ui);
        unsigned modified = settings_diff(ui, settings_defaults);
        for (int i = 0; i < ROW_COUNT; i++) {
            double y = l.body.y + settings_row_top(l.row, l.control, i) - s->scroll;
            if (settings_rows[i].section) {
                Rect section = {l.body.x, y - l.control, l.body.w, l.control};
                settings_text_line(cr, ui, section, settings_rows[i].section, t->base.fg,
                                   1.0, l.text_scale, true, PANGO_ALIGN_LEFT);
            }
            bool locked = settings_row_locked(s, i);
            bool focus = s->focus == i && !locked;
            bool dropdown_open = focus && s->dropdown;
            Rect box = settings_row_control(&l, y);
            if (y + l.row > l.body.y && y < l.body.y + l.body.h) {
                Rect reset = settings_reset_rect(&l, box);
                double label_right = (modified & (1u << i)) ? reset.x : box.x;
                Rect label = {l.body.x + 2.0, y, label_right - l.body.x - l.pad,
                              l.control};
                settings_text_line(cr, ui, label, settings_rows[i].label, t->base.fg,
                                   1.0, l.text_scale, true, PANGO_ALIGN_LEFT);
                label.y += label.h;
                const char *help = i == ROW_CODEC && locked
                    ? "Codec locked: set all_codecs to false in tuitube.json" : settings_rows[i].help;
                PangoLayout *explanation = pango_cairo_create_layout(cr);
                settings_style_text(explanation, ui, help, label.w, l.text_scale * 0.82, false);
                pango_layout_set_wrap(explanation, PANGO_WRAP_WORD_CHAR);
                set_cairo_color(cr, t->base.fg, 1.0);
                cairo_move_to(cr, label.x, label.y);
                pango_cairo_show_layout(cr, explanation);
                g_object_unref(explanation);
                char value[64], caption[80];
                settings_value_text(current, i, value, sizeof(value));
                if (locked) {
                    snprintf(caption, sizeof(caption), "%s", i == ROW_THEME ? "Custom (read-only)" : value);
                } else if (focus && s->editing_number) {
                    if (s->invalid_number) {
                        snprintf(caption, sizeof(caption), "%s  ·  %s", s->number,
                                 i == ROW_FONT ? "8–48" : i == ROW_THUMB ? "36–240" : "1–100");
                    } else {
                        snprintf(caption, sizeof(caption), "%s%s", s->number,
                                 s->select_number ? "" : "│");
                    }
                } else if (settings_numeric(i)) {
                    snprintf(caption, sizeof(caption), "%s", value);
                } else {
                    snprintf(caption, sizeof(caption), "%s  %s", value,
                             dropdown_open ? "▴" : "▾");
                }
                SettingsLayout value_style = l;
                if (i == ROW_THEME) value_style.text_scale = settings_theme_text_scale(ui, &l, box, caption);
                settings_button(cr, ui, &value_style, box, caption, focus && !dropdown_open, !locked, false);
                if (modified & (1u << i)) {
                    draw_rounded_rect(cr, reset, 5.0);
                    set_cairo_color(cr, t->elem_normal.bg, 1.0);
                    cairo_fill(cr);
                    double inset = reset.w * 0.20;
                    Rect icon = {reset.x + inset, reset.y + inset, reset.w - 2.0 * inset,
                                 reset.h - 2.0 * inset};
                    draw_icon(cr, ICON_HISTORY, icon, t->elem_normal.fg, 1.0);
                }
            }
        }
    }
    if (message) {
        set_cairo_color(cr, t->base.fg, 1.0);
        cairo_move_to(cr, l.body.x, l.body.y + rows_h - s->scroll);
        pango_cairo_show_layout(cr, message);
    }
    if (s->max_scroll > 0.0) {
        double thumb = l.body.h * l.body.h / (s->max_scroll + l.body.h);
        double y = l.body.y + (l.body.h - thumb) * s->scroll / s->max_scroll;
        cairo_rectangle(cr, l.body.x + l.body.w - 2.0, y, 2.0, thumb);
        set_cairo_color(cr, t->base.fg, 0.65);
        cairo_fill(cr);
    }
    if (preview && s->dropdown) render_settings_dropdown(ui, cr, &l);
    s->reveal = false;
    cairo_restore(cr);
    if (saved) {
        settings_button(cr, ui, &l, l.save, "Close", s->focus == ROW_COUNT, true, true);
    } else {
        settings_button(cr, ui, &l, l.back, preview ? "Cancel" : "Back",
                        s->focus == ROW_COUNT, true, false);
        settings_button(cr, ui, &l, l.save, preview ? "Save" : "Save changes",
                        s->focus == ROW_COUNT + 1, !preview || unsaved || s->editing_number, true);
    }
    cairo_restore(cr);
}

static void render_help_modal(UiState *ui, cairo_t *cr, Layout *L) {
    if (!ui->show_help) return;
    const Theme *t = &ui->cfg->theme;
    double W = 1024.0, H = 640.0;
    logical_viewport(ui, &W, &H);

    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.55);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_fill(cr);

    Rect box = L->help_modal_box;
    Rect cb = L->help_close_btn;
    double pad = cb.y - box.y;
    Rect title = {box.x + pad, cb.y, cb.x - box.x - 2.0 * pad, 0.0};
    PangoLayout *heading = help_text_layout(cr, ui, "Keyboard & Mouse Shortcuts",
                                           title.w, 1.45, true);
    int heading_h;
    pango_layout_get_pixel_size(heading, NULL, &heading_h);
    bool compact_title = heading_h > box.h * 0.5;
    title.h = compact_title ? cb.h : fmax(cb.h, heading_h);

    struct HelpRow {
        KeyAction act;
        const char *fallback_key;
        const char *desc;
    };
    char sponsorblock_label[sizeof(ui->cfg->sponsorblock_key) + sizeof(" (mpv playback)")];
    snprintf(sponsorblock_label, sizeof(sponsorblock_label), "%s (mpv playback)",
             ui->cfg->sponsorblock_key);
    const struct HelpRow rows[] = {
        {ACT_NONE, "Search & navigation", "Effective bindings outside text entry"},
        {ACT_FOCUS_SEARCH_INPUT, "", "Focus search bar"},
        {ACT_FOCUS_PLAYLIST, "", "Focus results"},
        {ACT_FOCUS_DETAIL, "", "Focus visible details"},
        {ACT_NONE, "Escape / Down", "Leave search for results (Down needs results)"},
        {ACT_NAV_BACK, "", "Navigate back in history"},
        {ACT_NEXT_PAGE, "", "Load next page"},
        {ACT_NONE, "j / k / Up / Down", "Contextual: move selection or scroll details"},
        {ACT_NONE, "PageUp / PageDown / Home / End", "Contextual: move selection or scroll"},
        {ACT_NONE, "Shift+Up / Down", "Contextual: scroll description while in List"},
        {ACT_NONE, "Playback & library", "Enter submits while editing search"},
        {ACT_PLAY_VIDEO, "Enter", "Play video / Open channel or playlist"},
        {ACT_PLAY_PLAYLIST, "", "Play whole playlist in player"},
        {ACT_DOWNLOAD_VIDEO, "Ctrl+S", "Download selected video"},
        {ACT_SHOW_FEED, "", "Open Subscription Feed"},
        {ACT_SHOW_FAVORITES, "", "Open Favorites"},
        {ACT_SHOW_HISTORY, "", "Open Watch History"},
        {ACT_ADD_FAVORITES, "Ctrl+D", "Toggle Favorite channel / playlist"},
        {ACT_VIEW_USER_VIDEOS, "", "Open item's Channel"},
        {ACT_VIEW_RECOMMENDED_VIDEOS, "", "Load Recommended videos"},
        {ACT_COPY_VIDEO_URL, "", "Copy item URL"},
        {ACT_NONE, "App & layout", "/, ?, h, l, y and n type normally in search"},
        {ACT_SHOW_SETTINGS, "", "Open Settings"},
        {ACT_TOGGLE_HELP, "F1 / ?", "Toggle this shortcut guide"},
        {ACT_QUIT, "Ctrl+Q", "Quit TuiTube"},
        {ACT_NONE, "Tab / Shift+Tab", "Visit controls, results and description links"},
        {ACT_NONE, "Right-Click / Shift+F10", "Open focused item's menu (arrows, Enter, Escape)"},
        {ACT_NONE, "Escape", "Close overlay or leave search box"},
        {ACT_NONE, "F12 (mpv plugin)", "Host control: show or hide TuiTube"},
        {ACT_NONE, sponsorblock_label, "Playback control: SponsorBlock skip"},
    };

    Rect body = {box.x + pad, title.y + title.h + pad * 0.5, box.w - 2.0 * pad, 0.0};
    body.h = box.y + box.h - pad - body.y;
    double gap = fmin(SP_MD, body.w * 0.06);
    double inset = gap * 0.5;
    double key_w = body.w * 0.40 - gap;
    double desc_x = body.x + key_w + gap;
    double desc_w = body.x + body.w - desc_x;
    enum { ROW_COUNT = sizeof(rows) / sizeof(rows[0]) };
    struct {
        PangoLayout *key, *desc;
        int key_h, desc_h;
        double height;
    } text[ROW_COUNT];
    double total_h = 0.0;
    for (size_t i = 0; i < ROW_COUNT; i++) {
        char kbuf[512] = {0};
        if (rows[i].act != ACT_NONE) {
            if (!config_format_action_aliases(ui->cfg, rows[i].act, kbuf, sizeof(kbuf))) {
                bool overflow = kbuf[0] != '\0';
                snprintf(kbuf, sizeof(kbuf), "%s", overflow ? "(too many aliases to display)" : "(unbound)");
            }
        } else {
            if (!strcmp(rows[i].fallback_key, "Right-Click / Shift+F10")) {
                menu_shortcuts(ui, kbuf, sizeof(kbuf));
            } else snprintf(kbuf, sizeof(kbuf), "%s", rows[i].fallback_key);
        }

        text[i].key = help_text_layout(cr, ui, kbuf, key_w - 2.0 * inset, 1.20, true);
        text[i].desc = help_text_layout(cr, ui, rows[i].desc, desc_w, 1.20, false);
        pango_layout_get_pixel_size(text[i].key, NULL, &text[i].key_h);
        pango_layout_get_pixel_size(text[i].desc, NULL, &text[i].desc_h);
        text[i].height = fmax(text[i].key_h, text[i].desc_h) + SP_SM;
        total_h += text[i].height;
    }

    double unused_h = fmax(0.0, body.h - total_h);
    box.y += unused_h * 0.5;
    box.h -= unused_h;
    cb.y += unused_h * 0.5;
    title.y += unused_h * 0.5;
    body.y += unused_h * 0.5;
    body.h -= unused_h;
    L->help_modal_box = box;
    L->help_close_btn = cb;

    draw_rounded_rect(cr, box, 10.0);
    set_cairo_color(cr, t->text_normal.bg, 1.0);
    cairo_fill_preserve(cr);
    set_cairo_color(cr, t->base.fg, 0.35);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);

    if (compact_title) {
        double title_scale = fmin(1.45, cb.h * 0.75 / ui->cfg->font_size);
        draw_text_line(cr, ui, "Shortcuts", title.x, title.y, title.w, title.h,
                       t->text_normal.fg, 1.0, title_scale, true, PANGO_ALIGN_LEFT, true);
    } else {
        set_cairo_color(cr, t->text_normal.fg, 1.0);
        cairo_move_to(cr, title.x, title.y + (title.h - heading_h) * 0.5);
        pango_cairo_show_layout(cr, heading);
    }
    g_object_unref(heading);

    bool chot = (ui->hover_id == HIT_HELP_CLOSE || ui->pressed_id == HIT_HELP_CLOSE);
    if (chot) {
        draw_rounded_rect(cr, cb, 5.0);
        set_cairo_color(cr, t->elem_hover.bg, 1.0);
        cairo_fill(cr);
    }
    draw_icon(cr, ICON_CLEAR, (Rect){cb.x + cb.w * 0.2, cb.y + cb.h * 0.2, cb.w * 0.6, cb.h * 0.6},
              chot ? t->elem_hover.fg : t->base.fg, 1.0);

    ui->help_body_height = body.h;
    ui->help_max_scroll = fmax(0.0, total_h - body.h);
    ui->help_scroll_y = fmin(ui->help_scroll_y, ui->help_max_scroll);
    cairo_save(cr);
    cairo_rectangle(cr, body.x, body.y, body.w, body.h);
    cairo_clip(cr);
    double ry = body.y - ui->help_scroll_y;
    for (size_t i = 0; i < ROW_COUNT; i++) {
        double row_h = text[i].height;
        if (ry + row_h > body.y && ry < body.y + body.h) {
            draw_rounded_rect(cr, (Rect){body.x, ry + 2.0, key_w, row_h - 4.0}, 4.0);
            set_cairo_color(cr, t->elem_normal.bg, 1.0);
            cairo_fill(cr);
            set_cairo_color(cr, t->elem_normal.fg, 1.0);
            cairo_move_to(cr, body.x + inset, ry + (row_h - text[i].key_h) * 0.5);
            pango_cairo_show_layout(cr, text[i].key);
            set_cairo_color(cr, t->text_normal.fg, 1.0);
            cairo_move_to(cr, desc_x, ry + (row_h - text[i].desc_h) * 0.5);
            pango_cairo_show_layout(cr, text[i].desc);
        }
        g_object_unref(text[i].key);
        g_object_unref(text[i].desc);
        ry += row_h;
    }
    cairo_restore(cr);

    if (ui->help_max_scroll > 0.0) {
        double thumb_h = fmin(body.h, fmax(16.0, body.h * body.h / total_h));
        double thumb_y = body.y + (body.h - thumb_h) * ui->help_scroll_y / ui->help_max_scroll;
        double thumb_w = fmin(4.0, pad * 0.5);
        draw_rounded_rect(cr, (Rect){body.x + body.w + (pad - thumb_w) * 0.5,
                                     thumb_y, thumb_w, thumb_h}, thumb_w * 0.5);
        set_cairo_color(cr, t->scrollbar_normal.fg, 1.0);
        cairo_fill(cr);
    }
}

static void render_list_row(UiState *ui, cairo_t *cr, const Layout *L,
                            size_t idx, double rh, int tw, int th) {
    const Theme *t = &ui->cfg->theme;
    const MediaItem *it = &ui->list.items[idx];
    double ry = L->list_area.y + (double)idx * rh - ui->list_scroll_y;
    bool selected = ((ssize_t)idx == ui->selected_idx);
    bool hovered = (!selected && (ssize_t)idx == ui->hover_idx);

    ThemePair rp = selected ? t->elem_selected : (hovered ? t->text_hover : t->text_normal);
    ColorRGBA bg = opaque_over(t->text_normal.bg,
        opaque_over(t->base.bg, (ColorRGBA){0, 0, 0, 255}));
    if (selected || hovered) bg = opaque_over(rp.bg, bg);
    /* opaque_over discards alpha; its RGB is valid only if an actual painted
     * layer hides the backdrop completely. Do not infer opacity by rounding. */
    if (t->base.bg.a != 255 && t->text_normal.bg.a != 255 &&
        (!(selected || hovered) || rp.bg.a != 255)) bg.a = 0;
    Rect card = {L->list_area.x + 6.0, ry + 2.0, L->list_area.w - 12.0, rh - 4.0};

    if (selected || hovered) {
        draw_rounded_rect(cr, card, 6.0);
        set_cairo_color(cr, rp.bg, 1.0);
        cairo_fill(cr);
    }
    if (selected) {
        Rect bar = {card.x + 2.0, card.y + 4.0, 3.0, card.h - 8.0};
        draw_rounded_rect(cr, bar, 1.5);
        set_cairo_color(cr, t->elem_selected.fg, 0.85);
        cairo_fill(cr);
    }

    double dim = (!selected && ui->cfg->dim_watched_videos && it->watched) ? 0.56 : 1.0;

    Rect tb = {card.x + 8.0, ry + (rh - th) * 0.5, (double)tw, (double)th};
    draw_rounded_rect(cr, tb, 6.0);
    set_cairo_color(cr, t->base.bg, dim);
    cairo_fill(cr);

    cairo_surface_t *surf = acquire_thumb(ui, it);
    if (surf) {
        draw_thumbnail_surface(cr, surf, tb, 6.0);
        if (dim < 1.0) {
            draw_rounded_rect(cr, tb, 6.0);
            set_cairo_color(cr, t->text_normal.bg, 1.0 - dim);
            cairo_fill(cr);
        }
    } else {
        draw_thumb_placeholder(cr, t, tb, it->kind);
    }

    /* Watched pill (top-left) */
    if (it->watched && ui->cfg->dim_watched_videos) {
        draw_badge_pill(cr, ui, tb.x + 4.0, tb.y + 4.0, tb.w - 8.0,
                        "WATCHED", 0.06, 0.06, 0.08, 0.80, false, 0.0,
                        (ColorRGBA){255, 255, 255, 255});
    }

    /* Bottom-right Duration / LIVE / Kind badge */
    const char *badge = it->is_live ? "LIVE"
                      : (it->duration_text && it->duration_text[0]) ? it->duration_text
                      : (it->kind == ITEM_CHANNEL) ? "CHANNEL"
                      : (it->kind == ITEM_PLAYLIST) ? "PLAYLIST" : NULL;
    if (badge && badge[0]) {
        double bh_est = ui->cfg->font_size * 0.95 + 4.0;
        if (it->is_live) {
            draw_badge_pill(cr, ui, tb.x + 4.0, tb.y + tb.h - bh_est - 4.0, tb.w - 8.0,
                            badge, 0.85, 0.16, 0.16, 0.94, true, tb.x + tb.w - 4.0,
                            (ColorRGBA){255, 255, 255, 255});
        } else {
            draw_badge_pill(cr, ui, tb.x + 4.0, tb.y + tb.h - bh_est - 4.0, tb.w - 8.0,
                            badge, 0.06, 0.06, 0.08, 0.84, true, tb.x + tb.w - 4.0,
                            (ColorRGBA){255, 255, 255, 255});
        }
    }

    bool playing = false;
    for (UiPlaying *row = ui->playing; row; row = row->next)
        playing |= it->kind == ITEM_VIDEO && !strcmp(row->id, it->id);
    double tx = tb.x + tb.w + SP_SM;
    double avail_w = (card.x + card.w) - tx - SP_SM;
    if (playing) {
        double by = tb.y + 4.0;
        if (it->watched && ui->cfg->dim_watched_videos) by += ui->cfg->font_size + 8.0;
        double pw = 0.0, ph = 0.0;
        measure_text_size(ui, "PLAYING", 0.78, PANGO_WEIGHT_BOLD, &pw, &ph);
        double bx = tb.x + 4.0, bw = tb.w - 8.0;
        double bottom = tb.y + tb.h - 4.0;
        if (badge) bottom -= ui->cfg->font_size * 0.95 + 8.0;
        if (by + ph + 4.0 > bottom) {
            /* Small thumbnails cannot fit watched, playing and duration pills. */
            bw = fmin(pw + 10.0, fmax(0.0, avail_w));
            bx = tx + avail_w - bw;
            by = ry + 6.0;
            avail_w -= bw + SP_SM;
        }
        draw_badge_pill(cr, ui, bx, by, bw, "PLAYING",
                        t->elem_selected.bg.r / 255.0, t->elem_selected.bg.g / 255.0,
                        t->elem_selected.bg.b / 255.0,
                        1.0, false, 0.0,
                        readable_color(t, t->elem_selected.fg,
                                       (ColorRGBA){t->elem_selected.bg.r, t->elem_selected.bg.g,
                                                   t->elem_selected.bg.b, 255}, 4.55));
    }

    /* Title (constant SEMIBOLD weight for zero reflow jitter) */
    if (avail_w > 10.0) {
        double ty = ry + 6.0;
        const char *disp_title = media_item_display_title_for(it, ui->cfg->original_titles);
        if (disp_title && disp_title[0]) {
            bool owned;
            PangoLayout *tl = text_render_acquire(ui, cr, disp_title, 0.96,
                PANGO_WEIGHT_SEMIBOLD, (int)(avail_w * PANGO_SCALE), PANGO_ALIGN_LEFT, true, &owned);

            set_cairo_color(cr, row_text_color(t, rp.fg, bg, dim), 1.0);
            cairo_move_to(cr, tx, ty);
            pango_cairo_show_layout(cr, tl);
            cairo_new_path(cr);
            int pw = 0, ph = 0;
            pango_layout_get_pixel_size(tl, &pw, &ph);
            if (owned) g_object_unref(tl);
            ty += ph + 3.0;
        }

        const char *fresh_text = media_item_row_freshness_text(it);

        double meta_line_h = ui->cfg->font_size * 1.35;
        double meta_advance = ui->cfg->font_size * 1.25;
        double fresh_w = 0.0;
        double fresh_draw_w = 0.0;
        bool fresh_shown = false;
        bool has_author = it->author && it->author[0];
        double min_author_w = has_author ? ui->cfg->font_size * 3.0 : 0.0;
        if (fresh_text) {
            measure_text_size(ui, fresh_text, 0.85, PANGO_WEIGHT_NORMAL, &fresh_w, NULL);
            double fresh_avail = avail_w - (has_author ? min_author_w + SP_SM : 0.0);
            fresh_shown = fresh_w > 2.0 && fresh_avail > 2.0;
            fresh_draw_w = fmin(fresh_w, fresh_avail);
        }

        double author_w = avail_w;
        if (fresh_shown) {
            author_w = avail_w - fresh_draw_w - SP_SM;
            if (author_w < min_author_w) author_w = 0.0;
        }
        bool meta_drawn = false;
        if (has_author && author_w > 2.0) {
            draw_text_line(cr, ui, it->author, tx, ty, author_w, meta_line_h,
                           row_text_color(t, rp.fg, bg, dim * 0.80), 1.0, 0.85, false, PANGO_ALIGN_LEFT, false);
            meta_drawn = true;
        }
        if (fresh_shown) {
            draw_text_line(cr, ui, fresh_text, tx + avail_w - fresh_draw_w, ty,
                           fresh_draw_w, meta_line_h,
                           row_text_color(t, rp.fg, bg, dim * 0.80), 1.0, 0.85, false, PANGO_ALIGN_RIGHT, false);
            meta_drawn = true;
        }
        if (meta_drawn) ty += meta_advance;

        if (ui->cfg->show_extra_metadata) {
            const char *extra_view = (it->view_count_text && it->view_count_text[0])
                                         ? it->view_count_text : NULL;
            const char *extra_pub = (!fresh_shown && it->published_text &&
                                     it->published_text[0]) ? it->published_text : NULL;
            if (extra_view || extra_pub) {
                char extra[192] = {0};
                if (extra_view && extra_pub) {
                    snprintf(extra, sizeof(extra), "%s • %s", extra_view, extra_pub);
                } else if (extra_view) {
                    snprintf(extra, sizeof(extra), "%s", extra_view);
                } else {
                    snprintf(extra, sizeof(extra), "%s", extra_pub);
                }
                draw_text_line(cr, ui, extra, tx, ty, avail_w, ui->cfg->font_size * 1.3,
                               row_text_color(t, rp.fg, bg, dim * 0.70), 1.0, 0.80, false, PANGO_ALIGN_LEFT, false);
            }
        }
    }

    if (!selected && !hovered) {
        set_cairo_color(cr, t->base.fg, 0.12);
        cairo_set_line_width(cr, 1.0);
        cairo_move_to(cr, card.x + 6.0, ry + rh - 0.5);
        cairo_line_to(cr, card.x + card.w - 6.0, ry + rh - 0.5);
        cairo_stroke(cr);
    }
}

void ui_on_render(void *ctx, cairo_t *cr, int width, int height) {
    UiState *ui = ctx;
    ui->win_w = width;
    ui->win_h = height;

    double sc = config_effective_ui_scale(ui->cfg);
    double W = 1024.0, H = 640.0;
    logical_viewport(ui, &W, &H);

    cairo_save(cr);
    cairo_scale(cr, sc, sc);

    Layout L;
    compute_layout(ui, &L);
    clamp_list_scroll(ui, &L);

    const Theme *t = &ui->cfg->theme;
    set_cairo_color(cr, t->base.bg, 1.0);
    cairo_paint(cr);

    /* CSD titlebar */
    if (L.has_csd) {
        set_cairo_color(cr, t->elem_normal.bg, 1.0);
        cairo_rectangle(cr, L.csd_bar.x, L.csd_bar.y, L.csd_bar.w, L.csd_bar.h);
        cairo_fill(cr);
        draw_text_line(cr, ui, "TuiTube", SP_MD, L.csd_bar.y, L.csd_bar.w - 120.0, L.csd_bar.h,
                       t->elem_normal.fg, 1.0, 0.95, true, PANGO_ALIGN_LEFT, true);
        draw_button_ex(cr, ui, L.csd_min, ICON_NONE, "-", HIT_CSD_MIN, false, true, false);
        draw_button_ex(cr, ui, L.csd_max, ICON_NONE,
                       wayland_is_maximized(ui->wl) ? "o" : "+", HIT_CSD_MAX, false, true, false);
        draw_button_ex(cr, ui, L.csd_close, ICON_CLEAR, NULL, HIT_CSD_CLOSE, false, true, false);
    }

    /* Toolbar */
    set_cairo_color(cr, t->base.bg, 1.0);
    cairo_rectangle(cr, L.toolbar.x, L.toolbar.y, L.toolbar.w, L.toolbar.h);
    cairo_fill(cr);

    draw_button_ex(cr, ui, L.btn_back, ICON_BACK, NULL, HIT_BTN_BACK,
                   false, ui->can_go_back, false);
    bool restore_channel_editor = ui->editing_channel;
    if (restore_channel_editor) swap_search_editors(ui);
    render_search_box(ui, cr, &L);
    if (restore_channel_editor) swap_search_editors(ui);
    bool history = ui->view_kind == UI_VIEW_HISTORY;
    bool compact_search = L.compact_toolbar && !history;
    draw_button_ex(cr, ui, L.btn_go, compact_search ? ICON_SEARCH : ICON_NONE,
                   history ? "Search YouTube" : compact_search ? NULL : "Search YouTube",
                   HIT_BTN_GO, false, true, true);
    if (!history) {
        draw_button_ex(cr, ui, L.btn_filters, ICON_SLIDERS,
                       L.compact_toolbar ? NULL : "Filters", HIT_BTN_FILTERS,
                       ui->show_filters, true, false);
    }

    bool filters_active = (ui->filter.sort != SORT_RELEVANCE ||
                           ui->filter.type != TYPE_ALL ||
                           ui->filter.live_only);
    if (!history && !ui->show_filters && filters_active) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, L.btn_filters.x + L.btn_filters.w - 6.0, L.btn_filters.y + 6.0,
                  2.5, 0.0, 2.0 * M_PI);
        set_cairo_color(cr, t->elem_selected.bg, 1.0);
        cairo_fill(cr);
    }

    set_cairo_color(cr, t->base.fg, 0.22);
    cairo_rectangle(cr, L.toolbar_sep.x, L.toolbar_sep.y, L.toolbar_sep.w, L.toolbar_sep.h);
    cairo_fill(cr);

    draw_button_ex(cr, ui, L.btn_feed, ICON_RSS,
                   L.compact_toolbar ? NULL : "Feed", HIT_BTN_FEED,
                   ui->view_kind == UI_VIEW_FEED, true, false);
    draw_button_ex(cr, ui, L.btn_favs, ICON_STAR,
                   L.compact_toolbar ? NULL : "Favorites", HIT_BTN_FAVS,
                   ui->view_kind == UI_VIEW_FAVORITES, true, false);
    draw_button_ex(cr, ui, L.btn_history, ICON_HISTORY,
                   L.compact_toolbar ? NULL : "History", HIT_BTN_HISTORY,
                   ui->view_kind == UI_VIEW_HISTORY, true, false);
    draw_button_ex(cr, ui, L.btn_help, ICON_HELP, NULL, HIT_BTN_HELP,
                   ui->show_help, true, false);

    draw_button_ex(cr, ui, L.btn_settings, ICON_SETTINGS,
                   L.compact_toolbar ? NULL : "Settings", HIT_BTN_SETTINGS,
                   ui->settings.mode != SETTINGS_CLOSED, true, false);

    /* Filter bar */
    if (ui->show_filters && ui->view_kind != UI_VIEW_HISTORY) {
        draw_button_ex(cr, ui, L.btn_sort, ICON_NONE, sort_label(ui->filter.sort),
                       HIT_BTN_SORT, ui->filter.sort != SORT_RELEVANCE, true, false);
        draw_button_ex(cr, ui, L.btn_type, ICON_NONE, type_label(ui->filter.type),
                       HIT_BTN_TYPE, ui->filter.type != TYPE_ALL, true, false);
        draw_button_ex(cr, ui, L.btn_live, ICON_NONE,
                       ui->filter.live_only ? "Live: On" : "Live: Off",
                       HIT_BTN_LIVE, ui->filter.live_only, true, false);
    }

    if (ui->show_channel_tabs) {
        char scope[1024];
         snprintf(scope, sizeof(scope), ui->channel_tab == CHANNEL_TAB_SEARCH ?
                  "Channel video search: %s — %s" : "Channel: %s",
                 ui->list.heading ? ui->list.heading : "Channel", ui->channel_query);
        draw_text_line(cr, ui, scope, L.channel_scope.x, L.channel_scope.y,
                       L.channel_scope.w, L.channel_scope.h, t->base.fg,
                       1.0, 0.92, false, PANGO_ALIGN_LEFT, true);
        draw_button_ex(cr, ui, L.btn_chan_videos, ICON_NONE, "Videos",
                       HIT_BTN_CHAN_VIDEOS, ui->channel_tab == CHANNEL_TAB_VIDEOS, true, false);
        draw_button_ex(cr, ui, L.btn_chan_live, ICON_NONE, "Live",
                       HIT_BTN_CHAN_LIVE, ui->channel_tab == CHANNEL_TAB_LIVE, true, false);
        draw_button_ex(cr, ui, L.btn_chan_playlists, ICON_NONE, "Playlists",
                       HIT_BTN_CHAN_PLAYLISTS, ui->channel_tab == CHANNEL_TAB_PLAYLISTS, true, false);
        draw_button_ex(cr, ui, L.btn_search_youtube, ICON_NONE,
                       ui->channel_search_open ? "Hide channel search" : "Search this channel",
                       HIT_BTN_SEARCH_YOUTUBE, ui->channel_search_open, true, false);
        if (L.btn_chan_sort.w > 0) draw_button_ex(cr, ui, L.btn_chan_sort, ICON_NONE,
            channel_sort_label(ui->channel_sort), HIT_BTN_CHAN_SORT, false, true, false);
        if (ui->channel_search_open && L.channel_search_box.w > 0) {
            Layout channel_layout = L;
            channel_layout.search_box = L.channel_search_box;
            channel_layout.btn_search_clear = L.btn_channel_clear;
            channel_layout.channel_search_input = true;
            bool restore_global_editor = !ui->editing_channel;
            if (restore_global_editor) swap_search_editors(ui);
            render_search_box(ui, cr, &channel_layout);
            draw_button_ex(cr, ui, L.btn_channel_go, ICON_NONE, "Search",
                           HIT_BTN_CHANNEL_GO, false, true, false);
            draw_button_ex(cr, ui, L.btn_channel_close, ICON_NONE, "Close",
                           HIT_BTN_CHANNEL_CLOSE, false, true, false);
            if (restore_global_editor) swap_search_editors(ui);
        }
    }

    /* Left pane header */
    set_cairo_color(cr, t->elem_normal.bg, 1.0);
    cairo_rectangle(cr, L.left_header.x, L.left_header.y, L.left_header.w, L.left_header.h);
    cairo_fill(cr);

    const char *hdr = (ui->list.heading && ui->list.heading[0]) ? ui->list.heading : "Results";
    double hdr_right_edge = L.left_header.x + L.left_header.w - SP_SM;
    if (L.btn_next_page.w > 0) {
        hdr_right_edge = L.btn_next_page.x - SP_SM;
    }
    double hdr_text_w = hdr_right_edge - (L.left_header.x + SP_SM);
    if (hdr_text_w < 0.0) hdr_text_w = 0.0;
    draw_text_line(cr, ui, hdr, L.left_header.x + SP_SM, L.left_header.y, hdr_text_w, L.left_header.h,
                   t->elem_normal.fg, 1.0, 0.95, true, PANGO_ALIGN_LEFT, true);
    if (L.btn_next_page.w > 0) {
        draw_button_ex(cr, ui, L.btn_next_page, ICON_NONE,
                       ui->loading_more ? "Loading..." : "Next Page",
                       HIT_BTN_NEXT_PAGE, ui->loading_more, !ui->loading_more, false);
    }
    if (ui->busy || ui->loading_more) {
        set_cairo_color(cr, t->elem_selected.bg, 1.0);
        cairo_rectangle(cr, L.left_header.x, L.left_header.y + L.left_header.h - 2.5,
                        L.left_header.w, 2.5);
        cairo_fill(cr);
    }

    /* Left list (virtualized cards) */
    cairo_save(cr);
    cairo_rectangle(cr, L.list_area.x, L.list_area.y, L.list_area.w, L.list_area.h);
    cairo_clip(cr);

    set_cairo_color(cr, t->text_normal.bg, 1.0);
    cairo_rectangle(cr, L.list_area.x, L.list_area.y, L.list_area.w, L.list_area.h);
    cairo_fill(cr);

    double rh = row_height(ui);
    if (ui->list.count > 0) {
        size_t first = (size_t)floor(ui->list_scroll_y / rh);
        size_t last = (size_t)ceil((ui->list_scroll_y + L.list_area.h) / rh);
        if (last >= ui->list.count) last = ui->list.count - 1;

        int th = ui->cfg->thumb_size;
        int tw = th * 16 / 9;

        for (size_t i = first; i <= last; i++) {
            render_list_row(ui, cr, &L, i, rh, tw, th);
        }
    } else {
        render_empty_or_error_list(ui, cr, &L);
    }

    if (ui->focus_zone == FOCUS_LIST && (ui->focus_id == HIT_LIST_AREA || ui->focus_id == HIT_NONE)) {
        Rect fr = {L.list_area.x + 1.0, L.list_area.y + 1.0,
                   L.list_area.w - 2.0, L.list_area.h - 2.0};
        set_cairo_color(cr, readable_color(t, t->text_normal.fg, t->text_normal.bg, 3), 1.0);
        cairo_set_line_width(cr, 2.0);
        cairo_rectangle(cr, fr.x, fr.y, fr.w, fr.h);
        cairo_stroke(cr);
    }
    cairo_restore(cr);

    if (ui->list.count && ui->error_text[0])
        draw_button_ex(cr, ui, L.btn_retry, ICON_RETRY, "Retry",
                       HIT_BTN_RETRY, false, true, true);

    /* List Scrollbar */
    set_cairo_color(cr, t->scrollbar_normal.bg, 1.0);
    cairo_rectangle(cr, L.scrollbar.x, L.scrollbar.y, L.scrollbar.w, L.scrollbar.h);
    cairo_fill(cr);
    Rect thumb_r = scrollbar_thumb_rect(ui, &L);
    ThemePair sbp = t->scrollbar_normal;
    if (ui->dragging_scrollbar || ui->pressed_id == HIT_SCROLLBAR) sbp = t->scrollbar_pressed;
    else if (ui->hover_id == HIT_SCROLLBAR) sbp = t->scrollbar_hover;
    draw_rounded_rect(cr, thumb_r, 4.0);
    set_cairo_color(cr, sbp.fg, 1.0);
    cairo_fill(cr);

    /* Splitter */
    set_cairo_color(cr, t->base.fg,
                    ui->dragging_splitter || ui->hover_id == HIT_SPLITTER ? 0.6 : 0.25);
    cairo_rectangle(cr, L.splitter.x, L.splitter.y, L.splitter.w, L.splitter.h);
    cairo_fill(cr);

    /* Right pane */
    render_right_pane(ui, cr, &L);

    /* Status bar */
    Rect st = L.status_bar;
    set_cairo_color(cr, t->elem_normal.bg, 1.0);
    cairo_rectangle(cr, st.x, st.y, st.w, st.h);
    cairo_fill(cr);

    char right_info[160] = {0};
    if (W >= 780.0) {
        if (ui->list.count > 0) {
            snprintf(right_info, sizeof(right_info),
                     "%zu items  •  / Search  •  Enter Play  •  F1 Help", ui->list.count);
        } else {
            snprintf(right_info, sizeof(right_info), "/ Search  •  F1 Help");
        }
    } else if (ui->list.count > 0) {
        snprintf(right_info, sizeof(right_info), "%zu items", ui->list.count);
    }

    KeyAction hint_action;
    const char *hint = current_control_hint(ui, &hint_action);
    if (hint) {
        char shortcut[32] = {0};
        bool bound = hint_action != ACT_NONE && config_format_action_shortcut(ui->cfg, hint_action, shortcut, sizeof(shortcut));
        snprintf(right_info, sizeof(right_info), "%s%s%s", hint, bound ? " — " : "", bound ? shortcut : "");
    }
    double footer_start = ui->playing ? L.now_playing.x + L.now_playing.w + SP_SM : SP_MD;
    double footer_room = fmax(0, st.w - footer_start - SP_SM);
    double rw_info = 0.0;
    if (right_info[0]) {
        measure_text_size(ui, right_info, 0.85, PANGO_WEIGHT_NORMAL, &rw_info, NULL);
        rw_info = fmin(rw_info + SP_MD, footer_room * 0.55);
        draw_text_line(cr, ui, right_info, st.w - rw_info - SP_SM, st.y, rw_info, st.h,
                       t->elem_normal.fg, 0.78, 0.85, false, PANGO_ALIGN_RIGHT, true);
    }

    double dl_prog = -1.0;
    size_t dl_cnt = player_get_active_download_summary(&dl_prog, NULL, 0);
    double dl_block_w = 0.0;
    if (dl_cnt > 0 && footer_room - rw_info > 180.0) {
        char dl_txt[48];
        if (dl_prog >= 0.0) {
            int pct = (int)lround(dl_prog * 100.0);
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            if (dl_cnt > 1) snprintf(dl_txt, sizeof(dl_txt), "DL %d%% (%zu)", pct, dl_cnt);
            else snprintf(dl_txt, sizeof(dl_txt), "DL %d%%", pct);
        } else {
            if (dl_cnt > 1) snprintf(dl_txt, sizeof(dl_txt), "DL... (%zu)", dl_cnt);
            else snprintf(dl_txt, sizeof(dl_txt), "DL...");
        }
        double tw_dl = 0.0;
        measure_text_size(ui, dl_txt, 0.85, PANGO_WEIGHT_SEMIBOLD, &tw_dl, NULL);
        double bar_w = 88.0;
        double bar_h = 8.0;
        dl_block_w = bar_w + SP_XS + tw_dl + SP_MD;
        double dx = st.w - rw_info - SP_SM - dl_block_w;
        Rect bar_r = {dx, st.y + (st.h - bar_h) * 0.5, bar_w, bar_h};
        draw_rounded_rect(cr, bar_r, 4.0);
        set_cairo_color(cr, t->base.bg, 1.0);
        cairo_fill_preserve(cr);
        set_cairo_color(cr, t->base.fg, 0.25);
        cairo_set_line_width(cr, 1.0);
        cairo_stroke(cr);
        if (dl_prog >= 0.0 && dl_prog <= 1.0) {
            Rect fill_r = {bar_r.x, bar_r.y, bar_r.w * dl_prog, bar_r.h};
            if (fill_r.w > 1.0) {
                draw_rounded_rect(cr, fill_r, 4.0);
                set_cairo_color(cr, t->elem_selected.bg, 1.0);
                cairo_fill(cr);
            }
        }
        draw_text_line(cr, ui, dl_txt, bar_r.x + bar_w + SP_XS, st.y,
                       tw_dl + SP_XS, st.h, t->elem_normal.fg, 0.92, 0.85,
                       true, PANGO_ALIGN_LEFT, true);
    }

    double status_w = footer_room - rw_info - dl_block_w - SP_SM;
    if (ui->playing) {
        size_t count = 0;
        for (UiPlaying *row = ui->playing->next; row; row = row->next) ++count;
        char text[1024], extra[64] = "";
        if (count) snprintf(extra, sizeof(extra), " (+%zu windows)", count);
        snprintf(text, sizeof(text), "Now playing:%s %s", extra, ui->playing->title);
        draw_button_ex(cr, ui, L.now_playing, ICON_NONE, text, HIT_NOW_PLAYING,
                       false, control_enabled(ui, HIT_NOW_PLAYING), false);
    }
    if (status_w > 40.0) {
        draw_text_line(cr, ui, ui->status_text, footer_start, st.y, status_w, st.h,
                       t->elem_normal.fg, 0.92, 0.88, false, PANGO_ALIGN_LEFT, true);
    }

    /* Floating overlays */
    render_ctx_menu(ui, cr);
    render_help_modal(ui, cr, &L);
    render_settings(ui, cr);

    ui->last_layout = L;
    ui->has_last_layout = true;
    if (ui->restore_focus_pending && !ui->show_help && ui->settings.mode == SETTINGS_CLOSED) {
        ui->restore_focus_pending = false;
        HitId previous = ui->focus_id;
        ssize_t link = ui->focus_link;
        validate_focus(ui);
        if (previous != ui->focus_id || link != ui->focus_link)
            wayland_request_redraw(ui->wl);
    }

    cairo_restore(cr);
}

void ui_on_resize(void *ctx, int width, int height) {
    UiState *ui = ctx;
    ui->win_w = width;
    ui->win_h = height;
    ui->ctx_menu.open = false;
    ui->has_last_layout = false;
    ui->pressed_id = HIT_NONE;
    if (ui->settings.mode != SETTINGS_CLOSED) {
        SettingsLayout layout;
        settings_layout(ui, &layout);
        ui->settings.pressed = -1;
    }
    ui->text_selection_pending_link = false;
    ui->text_selection_dragging = false;
    wayland_request_redraw(ui->wl);
}

static HitId hit_test(UiState *ui, const Layout *L, double x, double y) {
    ui->hover_desc_link = -1;
    if (ui->show_help) {
        const Layout *help = ui->help_body_height > 0.0 ? &ui->last_layout : L;
        if (pt_in_rect(x, y, help->help_close_btn)) return HIT_HELP_CLOSE;
        if (pt_in_rect(x, y, help->help_modal_box)) return HIT_HELP_MODAL;
        return HIT_HELP_BACKDROP;
    }

    if (ui->ctx_menu.open) {
        ui->ctx_menu.hover_idx = -1;
        for (size_t i = 0; i < ui->ctx_menu.count; i++) {
            if (pt_in_rect(x, y, ui->ctx_menu.item_rects[i])) {
                ui->ctx_menu.hover_idx = (ssize_t)i;
                return HIT_CTX_ITEM;
            }
        }
        if (pt_in_rect(x, y, ui->ctx_menu.box)) return HIT_CTX_MENU;
    }

    if (L->has_csd) {
        if (pt_in_rect(x, y, L->csd_close)) return HIT_CSD_CLOSE;
        if (pt_in_rect(x, y, L->csd_max)) return HIT_CSD_MAX;
        if (pt_in_rect(x, y, L->csd_min)) return HIT_CSD_MIN;
        if (pt_in_rect(x, y, L->csd_bar)) return HIT_CSD_TITLEBAR;
    }
    if (ui->playing && pt_in_rect(x, y, L->now_playing)) return HIT_NOW_PLAYING;
    if (pt_in_rect(x, y, L->btn_back)) return HIT_BTN_BACK;
    if (pt_in_rect(x, y, L->btn_search_clear) && control_enabled(ui, HIT_BTN_SEARCH_CLEAR))
        return HIT_BTN_SEARCH_CLEAR;
    if (pt_in_rect(x, y, L->btn_channel_clear) && control_enabled(ui, HIT_BTN_CHANNEL_CLEAR))
        return HIT_BTN_CHANNEL_CLEAR;
    if (ui->channel_search_open && pt_in_rect(x, y, L->channel_search_box)) return HIT_CHANNEL_SEARCH_BOX;
    if (ui->channel_search_open && pt_in_rect(x, y, L->btn_channel_go)) return HIT_BTN_CHANNEL_GO;
    if (ui->channel_search_open && pt_in_rect(x, y, L->btn_channel_close)) return HIT_BTN_CHANNEL_CLOSE;
    if (pt_in_rect(x, y, L->search_box)) return HIT_SEARCH_BOX;
    if (pt_in_rect(x, y, L->btn_go)) return HIT_BTN_GO;
    if (ui->view_kind != UI_VIEW_HISTORY && pt_in_rect(x, y, L->btn_filters)) return HIT_BTN_FILTERS;
    if (pt_in_rect(x, y, L->btn_feed)) return HIT_BTN_FEED;
    if (pt_in_rect(x, y, L->btn_favs)) return HIT_BTN_FAVS;
    if (pt_in_rect(x, y, L->btn_history)) return HIT_BTN_HISTORY;
    if (pt_in_rect(x, y, L->btn_settings)) return HIT_BTN_SETTINGS;
    if (pt_in_rect(x, y, L->btn_help)) return HIT_BTN_HELP;
    if (ui->show_filters && ui->view_kind != UI_VIEW_HISTORY) {
        if (pt_in_rect(x, y, L->btn_sort)) return HIT_BTN_SORT;
        if (pt_in_rect(x, y, L->btn_type)) return HIT_BTN_TYPE;
        if (pt_in_rect(x, y, L->btn_live)) return HIT_BTN_LIVE;
    }
    if (pt_in_rect(x, y, L->btn_chan_videos)) return HIT_BTN_CHAN_VIDEOS;
    if (pt_in_rect(x, y, L->btn_chan_live)) return HIT_BTN_CHAN_LIVE;
    if (pt_in_rect(x, y, L->btn_chan_playlists)) return HIT_BTN_CHAN_PLAYLISTS;
    if (pt_in_rect(x, y, L->btn_chan_sort)) return HIT_BTN_CHAN_SORT;
    if (pt_in_rect(x, y, L->btn_search_youtube)) return HIT_BTN_SEARCH_YOUTUBE;
    if (pt_in_rect(x, y, L->btn_next_page)) return HIT_BTN_NEXT_PAGE;
    if (pt_in_rect(x, y, L->btn_retry)) return HIT_BTN_RETRY;
    if (pt_in_rect(x, y, L->splitter)) return HIT_SPLITTER;
    if (pt_in_rect(x, y, L->scrollbar)) return HIT_SCROLLBAR;
    if (pt_in_rect(x, y, L->list_area)) {
        double rh = row_height(ui);
        double rel_y = y - L->list_area.y + ui->list_scroll_y;
        if (rel_y >= 0.0) {
            size_t idx = (size_t)(rel_y / rh);
            if (idx < ui->list.count) {
                ui->hover_idx = (ssize_t)idx;
                return HIT_LIST_ITEM;
            }
        }
        return HIT_LIST_AREA;
    }

    if (pt_in_rect(x, y, L->right_pane)) {
        if (pt_in_rect(x, y, L->detail_thumb)) return HIT_DETAIL_THUMB;
        if (pt_in_rect(x, y, L->detail_author)) return HIT_DETAIL_AUTHOR;
        if (pt_in_rect(x, y, L->detail_title) && ui_get_detail_item(ui)) return HIT_DETAIL_TITLE;
        if (rect_inside(L->act_play, L->right_pane) && pt_in_rect(x, y, L->act_play)) return HIT_ACT_PLAY;
        if (rect_inside(L->act_autoplay, L->right_pane) && pt_in_rect(x, y, L->act_autoplay)) return HIT_ACT_AUTOPLAY;
        if (rect_inside(L->act_playlist, L->right_pane) && pt_in_rect(x, y, L->act_playlist)) return HIT_ACT_PLAYLIST;
        if (rect_inside(L->act_download, L->right_pane) && pt_in_rect(x, y, L->act_download)) return HIT_ACT_DOWNLOAD;
        if (rect_inside(L->act_channel, L->right_pane) && pt_in_rect(x, y, L->act_channel)) return HIT_ACT_CHANNEL;
        if (rect_inside(L->act_recommended, L->right_pane) && pt_in_rect(x, y, L->act_recommended)) return HIT_ACT_RECOMMENDED;
        if (rect_inside(L->act_fav, L->right_pane) && pt_in_rect(x, y, L->act_fav)) return HIT_ACT_FAVORITE;
        if (rect_inside(L->act_copy, L->right_pane) && pt_in_rect(x, y, L->act_copy)) return HIT_ACT_COPY_URL;
        if (ui->desc_max_scroll > 0.0 && pt_in_rect(x, y, L->desc_scrollbar)) {
            return HIT_DESC_SCROLLBAR;
        }
        if (pt_in_rect(x, y, L->desc_area)) {
            desc_links_ensure_rects(ui, L);
            TtRectF area = {L->desc_area.x, L->desc_area.y, L->desc_area.w, L->desc_area.h};
            ssize_t link = tt_desc_link_hit(ui->desc_link_rects, ui->desc_link_rect_count,
                                            area, ui->desc_scroll_y, x, y);
            if (link >= 0) {
                ui->hover_desc_link = link;
                return HIT_DESC_LINK;
            }
            if (ui_get_detail_item(ui)) return HIT_DETAIL_DESCRIPTION;
        }
        return HIT_RIGHT_PANE;
    }
    return HIT_NONE;
}

static uint32_t csd_edge_at(const UiState *ui, double lx, double ly) {
    if (!wayland_needs_csd(ui->wl) || wayland_is_maximized(ui->wl)) return TT_RESIZE_NONE;
    double W = 1024.0, H = 640.0;
    logical_viewport(ui, &W, &H);
    double m = 5.0;
    bool left = lx < m;
    bool right = lx >= W - m;
    bool top = ly < m;
    bool bottom = ly >= H - m;
    if (top && left) return TT_RESIZE_TOP_LEFT;
    if (top && right) return TT_RESIZE_TOP_RIGHT;
    if (bottom && left) return TT_RESIZE_BOTTOM_LEFT;
    if (bottom && right) return TT_RESIZE_BOTTOM_RIGHT;
    if (top) return TT_RESIZE_TOP;
    if (bottom) return TT_RESIZE_BOTTOM;
    if (left) return TT_RESIZE_LEFT;
    if (right) return TT_RESIZE_RIGHT;
    return TT_RESIZE_NONE;
}

static void maybe_infinite_scroll(UiState *ui, const Layout *L) {
    if (!ui->cfg->infinite_scroll || ui->loading_more || !ui->list.continuation_token) return;
    double total_h = (double)ui->list.count * row_height(ui);
    if (ui->list_scroll_y + L->list_area.h >= total_h - row_height(ui) * 2.0) {
        if (ui->cbs.on_next_page) {
            ui->loading_more = true;
            ui->cbs.on_next_page(ui->user_ctx);
        }
    }
}

static TtCursorShape cursor_for_hit(const UiState *ui, HitId h) {
    switch (h) {
        case HIT_SEARCH_BOX:
        case HIT_DETAIL_TITLE:
        case HIT_DETAIL_DESCRIPTION:
            return TT_CURSOR_TEXT;
        case HIT_SPLITTER:
            return TT_CURSOR_COL_RESIZE;
        case HIT_BTN_BACK:
            return ui->can_go_back ? TT_CURSOR_POINTER : TT_CURSOR_DEFAULT;
        case HIT_CSD_MIN:
        case HIT_CSD_MAX:
        case HIT_CSD_CLOSE:
        case HIT_BTN_SEARCH_CLEAR:
        case HIT_BTN_GO:
        case HIT_BTN_FILTERS:
        case HIT_BTN_FEED:
        case HIT_BTN_FAVS:
        case HIT_BTN_HISTORY:
        case HIT_BTN_HELP:
        case HIT_BTN_SETTINGS:
        case HIT_BTN_SORT:
        case HIT_BTN_TYPE:
        case HIT_BTN_LIVE:
        case HIT_BTN_CHAN_VIDEOS:
        case HIT_BTN_CHAN_LIVE:
        case HIT_BTN_NEXT_PAGE:
        case HIT_NOW_PLAYING:
        case HIT_BTN_RETRY:
        case HIT_LIST_ITEM:
        case HIT_DETAIL_THUMB:
        case HIT_DETAIL_AUTHOR:
        case HIT_ACT_PLAY:
        case HIT_ACT_AUTOPLAY:
        case HIT_ACT_PLAYLIST:
        case HIT_ACT_CHANNEL:
        case HIT_ACT_RECOMMENDED:
        case HIT_ACT_FAVORITE:
        case HIT_ACT_COPY_URL:
        case HIT_CTX_ITEM:
        case HIT_HELP_CLOSE:
        case HIT_DESC_LINK:
            return TT_CURSOR_POINTER;
        case HIT_ACT_DOWNLOAD: {
            const MediaItem *it = ui_get_detail_item(ui);
            bool dl = (it && it->kind == ITEM_VIDEO && player_is_downloading(it->id));
            return dl ? TT_CURSOR_DEFAULT : TT_CURSOR_POINTER;
        }
        default:
            return TT_CURSOR_DEFAULT;
    }
}

static int settings_hit(UiState *ui, double x, double y);

void ui_on_pointer_motion(void *ctx, double x, double y) {
    UiState *ui = ctx;
    if (ui->keyboard_hints) wayland_request_redraw(ui->wl);
    ui->keyboard_hints = false;
    double sc = config_effective_ui_scale(ui->cfg);
    double lx = x / sc;
    double ly = y / sc;
    ui->ptr_x = lx;
    ui->ptr_y = ly;

    if (ui->settings.mode != SETTINGS_CLOSED) {
        int hit = settings_hit(ui, lx, ly);
        TtCursorShape cursor = settings_numeric(hit) ? TT_CURSOR_TEXT :
                               hit >= 0 ? TT_CURSOR_POINTER : TT_CURSOR_DEFAULT;
        wayland_set_cursor(ui->wl, cursor);
        return;
    }

    Layout L;
    compute_layout(ui, &L);

    if (ui->dragging_splitter) {
        double W = 1024.0, H = 640.0;
        logical_viewport(ui, &W, &H);
        int nw = (int)(lx - ui->splitter_drag_offset);
        double max_w = W - 240.0;
        if (W < 720.0) {
            double lim = W * 0.52;
            if (lim < max_w) max_w = lim;
        }
        if (max_w < 180.0) max_w = W * 0.5;
        if (nw < 180) nw = 180;
        if (nw > (int)max_w) nw = (int)max_w;
        if (nw != ui->cfg->playlist_width) {
            ui->cfg->playlist_width = nw;
            wayland_request_redraw(ui->wl);
        }
        return;
    }

    if (ui->dragging_scrollbar) {
        double total_h = (double)ui->list.count * row_height(ui);
        if (total_h > L.list_area.h) {
            Rect tr = scrollbar_thumb_rect(ui, &L);
            double avail = L.scrollbar.h - tr.h;
            if (avail > 0) {
                double rel = (ly - ui->scrollbar_drag_offset - L.scrollbar.y) / avail;
                if (rel < 0.0) rel = 0.0;
                if (rel > 1.0) rel = 1.0;
                ui->list_scroll_y = rel * (total_h - L.list_area.h);
                maybe_infinite_scroll(ui, &L);
                wayland_request_redraw(ui->wl);
            }
        }
        return;
    }

    if (ui->dragging_desc_scrollbar && ui->desc_max_scroll > 0.0 && L.desc_scrollbar.h > 4.0) {
        Rect tr = desc_scrollbar_thumb_rect(ui, L.desc_scrollbar);
        double avail = L.desc_scrollbar.h - tr.h;
        if (avail > 0.0) {
            double rel = (ly - ui->desc_sb_drag_offset - L.desc_scrollbar.y) / avail;
            if (rel < 0.0) rel = 0.0;
            if (rel > 1.0) rel = 1.0;
            ui->desc_scroll_y = rel * ui->desc_max_scroll;
            if (ui->focus_id == HIT_DESC_LINK && !desc_link_visible(ui, ui->focus_link))
                set_focus_zone(ui, FOCUS_SEARCH);
            wayland_request_redraw(ui->wl);
        }
        return;
    }

    if (ui->text_selection_dragging) {
        update_detail_selection(ui, &L, lx, ly);
        wayland_set_cursor(ui->wl, TT_CURSOR_TEXT);
        return;
    }

    uint32_t edge = csd_edge_at(ui, lx, ly);
    if (edge != TT_RESIZE_NONE) {
        TtCursorShape sh = TT_CURSOR_DEFAULT;
        if (edge == TT_RESIZE_TOP_LEFT) sh = TT_CURSOR_NW_RESIZE;
        else if (edge == TT_RESIZE_TOP_RIGHT) sh = TT_CURSOR_NE_RESIZE;
        else if (edge == TT_RESIZE_TOP) sh = TT_CURSOR_N_RESIZE;
        else if (edge == TT_RESIZE_BOTTOM) sh = TT_CURSOR_S_RESIZE;
        else if (edge == TT_RESIZE_LEFT) sh = TT_CURSOR_W_RESIZE;
        else if (edge == TT_RESIZE_RIGHT) sh = TT_CURSOR_E_RESIZE;
        wayland_set_cursor(ui->wl, sh);
        return;
    }

    ssize_t prev_hover_idx = ui->hover_idx;
    ssize_t prev_ctx_hover = ui->ctx_menu.hover_idx;
    ui->hover_idx = -1;
    HitId h = hit_test(ui, &L, lx, ly);
    if (h != ui->hover_id || ui->hover_idx != prev_hover_idx ||
        ui->ctx_menu.hover_idx != prev_ctx_hover) {
        ui->hover_id = h;
        wayland_request_redraw(ui->wl);
    }
    wayland_set_cursor(ui->wl, cursor_for_hit(ui, h));
}

void ui_on_pointer_leave(void *ctx) {
    UiState *ui = ctx;
    ui->text_selection_dragging = false;
    ui->text_selection_pending_link = false;
    ui->text_selection_moved = false;
    ui->text_selection_link = -1;
    ui->hover_id = HIT_NONE;
    ui->hover_idx = -1;
    ui->hover_desc_link = -1;
    ui->ctx_menu.hover_idx = -1;
    wayland_request_redraw(ui->wl);
}

static void copy_item_field_from(UiState *ui, const MediaItem *it, int which) {
    const char *text = NULL, *label = "field";
    char url[160];
    if (it && which == 0 && it->id[0]) {
        label = "URL";
        if (it->kind == ITEM_CHANNEL) {
            snprintf(url, sizeof(url), "https://www.youtube.com/channel/%s", it->id);
            text = url;
        } else if (player_build_playback_url(it, url, sizeof(url))) text = url;
    } else if (it && which == 1) {
        label = "title";
        text = media_item_display_title_for(it, ui->cfg->original_titles);
    } else if (it && which == 2) {
        label = "description";
        text = media_item_display_description_for(it, ui->cfg->original_titles);
    }
    bool ok = text && text[0] && wayland_clipboard_copy(ui->wl, text);
    ui_set_status(ui, ok ? "Copied %s to clipboard" : "Could not copy %s to clipboard", label);
}

static void copy_item_field(UiState *ui, int which) {
    copy_item_field_from(ui, ui_get_detail_item(ui), which);
}

static bool desc_link_visible(const UiState *ui, ssize_t link) {
    if (!ui->has_last_layout || link < 0) return false;
    Layout l; compute_layout(ui, &l);
    const MediaItem *it = ui_get_detail_item(ui);
    const char *desc = media_item_display_description_for(it, ui->cfg->original_titles);
    if (l.desc_area.h <= 10.0 || !desc || !ui->desc_link_cache_text ||
        strcmp(desc, ui->desc_link_cache_text) ||
        desc_link_cache_needs_measure(ui, desc_text_width(ui, &l))) return false;
    Rect clip = {0, ui->desc_scroll_y, desc_text_width(ui, &l), l.desc_area.h};
    for (size_t i = 0; i < ui->desc_link_rect_count; i++) {
        TtLinkRect r = ui->desc_link_rects[i];
        Rect span = {r.rect.x, r.rect.y, r.rect.w, r.rect.h};
        if (r.link == (size_t)link && span.w > 2 && span.h > 2 && rect_inside(span, clip)) return true;
    }
    return false;
}

static void open_desc_link_index(UiState *ui, ssize_t link_index) {
    const MediaItem *it = ui_get_detail_item(ui);
    const char *desc = media_item_display_description_for(it, ui->cfg->original_titles);
    if (!desc || !desc[0] || link_index < 0 ||
        (size_t)link_index >= ui->desc_link_count) {
        return;
    }
    char url[2048];
    TtTextSpan span = ui->desc_link_spans[link_index];
    if (!tt_url_from_span(desc, span, url, sizeof(url))) return;
    if (ui->cbs.on_browse) ui->cbs.on_browse(ui->user_ctx);
    char err[256] = {0};
    if (!tt_open_url(url, err, sizeof(err))) {
        ui_set_status(ui, "Could not open link: %s", err[0] ? err : "unknown error");
    }
}

static void select_list_row(UiState *ui, size_t idx) {
    if (idx >= ui->list.count) return;
    bool changed = ((ssize_t)idx != ui->selected_idx);
    ui->selected_idx = (ssize_t)idx;
    const MediaItem *it = &ui->list.items[idx];
    if (changed) {
        if (ui->cbs.on_browse) ui->cbs.on_browse(ui->user_ctx);
        sync_detail_from_selection(ui);
    }
    if ((changed || (it->kind == ITEM_VIDEO && !it->details_loaded)) &&
        ui->cbs.on_select_item) {
        ui->cbs.on_select_item(ui->user_ctx, idx);
    }
}

static const MediaItem *ctx_target_item(UiState *ui, size_t *out_index) {
    CtxMenu *m = &ui->ctx_menu;
    const MediaItem *item = NULL;
    size_t index = ui->list.count;
    if (m->detail) {
        item = ui_get_detail_item(ui);
        if (item) {
            for (size_t i = 0; i < ui->list.count; i++) {
                if (strcmp(ui->list.items[i].id, m->video_id) == 0) {
                    index = i;
                    break;
                }
            }
        }
    } else if (m->row < ui->list.count) {
        item = &ui->list.items[m->row];
        index = m->row;
    }
    if (!item || strcmp(item->id, m->video_id) != 0) return NULL;
    if (out_index) *out_index = index;
    return item;
}

static bool ctx_selection_matches(const UiState *ui, const CtxMenu *m,
                                  size_t *out_start, size_t *out_end) {
    if (!ui || !m || !m->detail || m->selection_field == 0 ||
        !detail_selection_valid(ui) || ui->text_selection_field != m->selection_field ||
        strcmp(ui->text_selection_item_id, m->selection_item_id) != 0 ||
        ui->text_selection_source_len != m->selection_source_len ||
        ui->text_selection_source_hash != m->selection_source_hash) return false;
    size_t start = m->selection_start;
    size_t end = m->selection_end;
    if (start > end) { size_t t = start; start = end; end = t; }
    if (start == end || end > ui->text_selection_source_len) return false;
    if (out_start) *out_start = start;
    if (out_end) *out_end = end;
    return true;
}

static bool copy_text_selection(UiState *ui) {
    if (!detail_selection_valid(ui)) {
        ui_set_status(ui, "Could not copy selection");
        return false;
    }
    size_t start = ui->text_selection_anchor;
    size_t end = ui->text_selection_extent;
    if (start > end) { size_t t = start; start = end; end = t; }
    size_t source_len = 0;
    const char *source = detail_selection_text(ui, ui->text_selection_field, &source_len);
    if (end > source_len) {
        ui_set_status(ui, "Could not copy selection");
        return false;
    }
    size_t len = end - start;
    char *copy = malloc(len + 1);
    if (!copy) {
        ui_set_status(ui, "Could not copy selection");
        return false;
    }
    memcpy(copy, source + start, len);
    copy[len] = '\0';
    bool ok = wayland_clipboard_copy(ui->wl, copy);
    free(copy);
    ui_set_status(ui, ok ? "Copied selection to clipboard" : "Could not copy selection");
    return ok;
}

static void arm_detail_selection(UiState *ui, const Layout *L, int field,
                                 double x, double y, bool double_click, ssize_t link) {
    size_t len = 0;
    const char *text = detail_selection_text(ui, field, &len);
    if (!text[0]) {
        ui_clear_text_selection(ui);
        return;
    }
    size_t pos = detail_pos_from_point(ui, L, field, x, y);
    size_t start = pos, end = pos;
    bool moved = false;
    if (double_click) {
        PangoLayout *layout = ui->measure_pl;
        prepare_detail_selection_layout(ui, L, field, layout, text);
        detail_select_word(layout, text, len, pos, &start, &end);
        if (start == end) end = utf8_next_char(text, start, len);
        moved = start != end;
    }
    const MediaItem *item = ui_get_detail_item(ui);
    ui->text_selection_field = field;
    ui->text_selection_anchor = start;
    ui->text_selection_extent = end;
    ui->text_selection_source_len = len;
    ui->text_selection_source_hash = detail_text_hash(text, len);
    snprintf(ui->text_selection_item_id, sizeof(ui->text_selection_item_id), "%s", item->id);
    ui->text_selection_dragging = true;
    ui->text_selection_moved = moved;
    ui->text_selection_pending_link = link >= 0 && !double_click;
    ui->text_selection_link = link;
    ui->text_selection_press_x = x;
    ui->text_selection_press_y = y;
    set_focus_zone(ui, FOCUS_DETAIL);
    wayland_request_redraw(ui->wl);
}

static void update_detail_selection(UiState *ui, const Layout *L, double x, double y) {
    if (!ui->text_selection_dragging) return;
    double dx = x - ui->text_selection_press_x;
    double dy = y - ui->text_selection_press_y;
    if (!ui->text_selection_moved && hypot(dx, dy) >= 4.0)
        ui->text_selection_moved = true;
    size_t pos = detail_pos_from_point(ui, L, ui->text_selection_field, x, y);
    if (pos == ui->text_selection_extent && !ui->text_selection_moved) return;
    if (pos != ui->text_selection_extent) {
        ui->text_selection_extent = pos;
        ui->text_selection_moved = true;
        wayland_request_redraw(ui->wl);
    }
}

static bool copy_ctx_selection(UiState *ui) {
    CtxMenu *m = &ui->ctx_menu;
    size_t start = 0, end = 0;
    if (!ctx_selection_matches(ui, m, &start, &end)) {
        ui_set_status(ui, "Could not copy selection");
        return false;
    }
    const MediaItem *item = ui_get_detail_item(ui);
    const char *text = m->selection_field == 1
        ? media_item_display_title_for(item, ui->cfg->original_titles)
        : media_item_display_description_for(item, ui->cfg->original_titles);
    if (!text || end > strlen(text)) {
        ui_set_status(ui, "Could not copy selection");
        return false;
    }
    size_t len = end - start;
    char *copy = malloc(len + 1);
    if (!copy) {
        ui_set_status(ui, "Could not copy selection");
        return false;
    }
    memcpy(copy, text + start, len);
    copy[len] = '\0';
    bool ok = wayland_clipboard_copy(ui->wl, copy);
    free(copy);
    ui_set_status(ui, ok ? "Copied selection to clipboard" : "Could not copy selection");
    return ok;
}

static void execute_ctx_action(UiState *ui, CtxAction act) {
    size_t index = ui->list.count;
    const MediaItem *item = ctx_target_item(ui, &index);
    if (!item && act != CTX_ACT_COPY_SELECTION) return;
    bool needs_detail = act == CTX_ACT_PLAYLIST || act == CTX_ACT_DOWNLOAD ||
        act == CTX_ACT_CHANNEL || act == CTX_ACT_RECOMMENDED || act == CTX_ACT_FAVORITE;
    if (needs_detail && !ui->ctx_menu.detail) {
        if (ui->selected_idx < 0 || (size_t)ui->selected_idx != index) return;
        sync_detail_from_selection(ui);
        item = ui_get_detail_item(ui);
        if (!item || strcmp(item->id, ui->ctx_menu.video_id)) return;
    }

    switch (act) {
        case CTX_ACT_PLAY_NEXT: {
            const CtxMenu *m = &ui->ctx_menu;
            if (item->kind != ITEM_VIDEO || !item->id[0] || !ui->playing ||
                ui->playing->session != m->session || !strcmp(ui->playing->id, item->id) ||
                !ui->cbs.queue_entry || !ui->cbs.on_play_next || m->entry <= 0 ||
                ui->cbs.queue_entry(ui->user_ctx, m->session) != m->entry)
                ui_set_status(ui, "Playback changed");
            else ui->cbs.on_play_next(ui->user_ctx, m->session, m->entry, item);
            break;
        }
        case CTX_ACT_PLAY:
            if (index < ui->list.count && ui->cbs.on_activate_item)
                ui->cbs.on_activate_item(ui->user_ctx, index);
            break;
        case CTX_ACT_NEW_WINDOW: {
            if (item && ui->cbs.on_play_separate)
                ui->cbs.on_play_separate(ui->user_ctx, item);
            break;
        }
        case CTX_ACT_PLAYLIST:
            if (ui->cbs.on_play_playlist) ui->cbs.on_play_playlist(ui->user_ctx);
            break;
        case CTX_ACT_DOWNLOAD:
            if (ui->cbs.on_download_video) ui->cbs.on_download_video(ui->user_ctx);
            break;
        case CTX_ACT_CHANNEL:
            if (ui->cbs.on_view_channel) ui->cbs.on_view_channel(ui->user_ctx);
            break;
        case CTX_ACT_RECOMMENDED:
            if (ui->cbs.on_view_recommended) ui->cbs.on_view_recommended(ui->user_ctx);
            break;
        case CTX_ACT_FAVORITE:
            if (ui->cbs.on_toggle_favorite) ui->cbs.on_toggle_favorite(ui->user_ctx);
            break;
        case CTX_ACT_COPY_URL:
            copy_item_field_from(ui, item, 0);
            break;
        case CTX_ACT_COPY_TITLE:
            copy_item_field_from(ui, item, 1);
            break;
        case CTX_ACT_COPY_DESC:
            copy_item_field_from(ui, item, 2);
            break;
        case CTX_ACT_COPY_SELECTION:
            copy_ctx_selection(ui);
            break;
        case CTX_ACT_MARK_WATCHED:
            if (ui->cbs.on_mark_watched) ui->cbs.on_mark_watched(ui->user_ctx, item);
            break;
        case CTX_ACT_REMOVE_HISTORY:
            if (ui->cbs.on_remove_history) ui->cbs.on_remove_history(ui->user_ctx, item->id);
            break;
    }
}

static void notify_history_search(UiState *ui) {
    if (ui->view_kind == UI_VIEW_HISTORY && ui->cbs.on_filter_history) {
        ui->cbs.on_filter_history(ui->user_ctx, ui->search_buf);
    }
}

static void submit_search(UiState *ui, bool global) {
    if (!global && ui->editing_channel && ui->show_channel_tabs) {
        if (ui->cbs.on_channel_search) ui->cbs.on_channel_search(ui->user_ctx, ui->search_buf);
    } else if (ui->cbs.on_search) {
        ui->cbs.on_search(ui->user_ctx, ui->search_buf, ui->filter);
    }
}

static void trigger_filter_search_if_active(UiState *ui) {
    if (ui->show_channel_tabs || ui->view_kind == UI_VIEW_HISTORY || ui->search_len == 0 || !ui->cbs.on_search) return;
    ParsedUrl pu;
    if (innertube_parse_input_url(ui->search_buf, &pu)) return;
    ui->cbs.on_search(ui->user_ctx, ui->search_buf, ui->filter);
}

static size_t search_cursor_from_click(const UiState *ui, double lx) {
    if (!ui->measure_pl || ui->search_len == 0) return 0;
    PangoFontDescription *fd = make_font_desc(ui, 1.0, false);
    pango_layout_set_font_description(ui->measure_pl, fd);
    pango_font_description_free(fd);
    pango_layout_set_width(ui->measure_pl, -1);
    pango_layout_set_single_paragraph_mode(ui->measure_pl, TRUE);
    pango_layout_set_text(ui->measure_pl, ui->search_buf, -1);

    int rel_x = (int)((lx - ui->last_search_tx) * PANGO_SCALE);
    if (rel_x < 0) return 0;
    int idx = 0, trailing = 0;
    pango_layout_xy_to_index(ui->measure_pl, rel_x, 0, &idx, &trailing);
    size_t pos = utf8_clamp_pos(ui->search_buf, (size_t)(idx < 0 ? 0 : idx), ui->search_len);
    for (int i = 0; i < trailing && pos < ui->search_len; i++) {
        pos = utf8_next_char(ui->search_buf, pos, ui->search_len);
    }
    return pos;
}

static void search_insert_utf8(UiState *ui, const char *utf8);

static void ime_commit_preedit_locally(UiState *ui) {
    if (!ui || !ui->ime_preedit || ui->ime_preedit_len == 0) return;
    char *tmp = ui->ime_preedit;
    ui->ime_preedit = NULL;
    ui->ime_preedit_len = 0;
    ui->ime_cursor_begin = 0;
    ui->ime_cursor_end = 0;
    search_insert_utf8(ui, tmp);
    free(tmp);
}

static void save_modal_focus(UiState *ui) {
    ui->modal_zone = ui->focus_zone;
    ui->modal_focus = ui->focus_id;
    ui->modal_link = ui->focus_link;
    snprintf(ui->modal_item_id, sizeof(ui->modal_item_id), "%s", ui->focus_item_id);
}

static void restore_modal_focus(UiState *ui) {
    set_focus_zone(ui, ui->modal_zone);
    ui->focus_id = ui->modal_focus;
    ui->focus_link = ui->modal_link;
    snprintf(ui->focus_item_id, sizeof(ui->focus_item_id), "%s", ui->modal_item_id);
    ui->restore_focus_pending = !ui->has_last_layout;
    if (!ui->restore_focus_pending) validate_focus(ui);
    wayland_request_redraw(ui->wl);
}

static void toggle_help_modal(UiState *ui, bool open) {
    ui->show_help = open;
    if (open) {
        save_modal_focus(ui);
        ui->help_scroll_y = 0.0;
        ui->help_max_scroll = 0.0;
        ui->help_body_height = 0.0;
        ui->ctx_menu.open = false;
        ime_clear_preedit(ui);
        wayland_ime_set_enabled(ui->wl, false);
    } else {
        restore_modal_focus(ui);
    }
}

static void scroll_help(UiState *ui, double delta) {
    double next = fmax(0.0, fmin(ui->help_max_scroll, ui->help_scroll_y + delta));
    if (next == ui->help_scroll_y) return;
    ui->help_scroll_y = next;
    wayland_request_redraw(ui->wl);
}

static void settings_refresh_geometry(UiState *ui) {
    Layout layout;
    detail_layout_cache_clear(ui);
    desc_links_reset(ui);
    compute_layout(ui, &layout);
    clamp_list_scroll(ui, &layout);
    ui->has_last_layout = false;
    ui->settings.reveal = true;
}

static void settings_open(UiState *ui) {
    TuiTubeConfig *cfg = ui->cfg;
    char *theme = tt_strdup(cfg->theme_name ? cfg->theme_name : "");
    char *format = tt_strdup(cfg->has_video_format && cfg->video_format ? cfg->video_format : "");
    char *age = tt_strdup(cfg->max_feed_age ? cfg->max_feed_age : "");
    if (!theme || !format || !age) {
        free(age);
        free(theme);
        free(format);
        return;
    }
    bool theme_locked = config_settings_theme_locked(cfg);
    save_modal_focus(ui);
    ui->settings = (SettingsPanel){
        .mode = SETTINGS_PREVIEW, .palette = cfg->theme,
        .list_scroll = ui->list_scroll_y, .desc_scroll = ui->desc_scroll_y,
        .theme_locked = theme_locked, .focus = ROW_QUALITY,
        .pressed = -1, .pending_sponsor = cfg->sponsorblock, .pending_history = cfg->save_history,
        .codec_locked = cfg->all_codecs, .original_format = format, .original_age = age,
        .pending = {
            [ROW_HIDE_SHORTS] = cfg->hide_shorts,
            [ROW_FEED_HIDE_SHORTS] = cfg->feed_hide_shorts,
            [ROW_AUTO_RETRY] = cfg->mpv_auto_retry,
            [ROW_HIDE_MEMBERS_ONLY] = cfg->hide_members_only,
            [ROW_ORIGINAL_TITLES] = cfg->original_titles,
            [ROW_PLAYBACK_OSD] = cfg->mpv_playback_osd,
            [ROW_REUSE_PLAYER] = cfg->reuse_player,
            [ROW_FEED_AGE] = settings_age_index(age),
            [ROW_FEED_LIMIT] = cfg->max_feed_videos_per_channel,
        },
    };
    settings_read_format(&ui->settings, format);
    ui->settings.original_codec = ui->settings.pending_codec;
    ui->settings.original = settings_values(ui);
    ui->settings.original.theme = theme;
    ui->ctx_menu.open = false;
    ui->hover_id = ui->pressed_id = HIT_NONE;
    ui->dragging_splitter = ui->dragging_scrollbar = ui->dragging_desc_scrollbar = false;
    ime_clear_preedit(ui);
    wayland_ime_set_enabled(ui->wl, false);
}

static void settings_close(UiState *ui, bool restore) {
    SettingsPanel *s = &ui->settings;
    TuiTubeConfig *cfg = ui->cfg;
    if (restore) {
        unsigned changed = settings_changed(ui);
        cfg->scale = s->original.scale;
        cfg->font_size = s->original.font;
        cfg->thumb_size = s->original.thumb;
        cfg->dim_watched_videos = s->original.options[ROW_DIM];
        cfg->infinite_scroll = s->original.options[ROW_INFINITE];
        cfg->show_extra_metadata = s->original.options[ROW_METADATA];
        cfg->single_click_select = s->original.options[ROW_SINGLE_CLICK];
        cfg->theme = s->palette;
        free(cfg->theme_name);
        cfg->theme_name = s->original.theme;
        s->original.theme = NULL;
        ui->list_scroll_y = s->list_scroll;
        ui->desc_scroll_y = s->desc_scroll;
        if (changed & ((1u << ROW_SCALE) | (1u << ROW_FONT) | (1u << ROW_THUMB) | (1u << ROW_METADATA))) {
            settings_refresh_geometry(ui);
        }
        wayland_set_opaque(ui->wl, cfg->theme.base.bg.a == 255);
    }
    free(s->original.theme);
    free(s->original_format);
    free(s->original_age);
    sb_free(&s->message);
    g_clear_object(&s->message_layout);
    *s = (SettingsPanel){0};
    restore_modal_focus(ui);
}

static void settings_scroll(UiState *ui, double delta) {
    SettingsPanel *s = &ui->settings;
    double next = fmax(0.0, fmin(s->max_scroll, s->scroll + delta));
    if (next == s->scroll) return;
    s->scroll = next;
    wayland_request_redraw(ui->wl);
}

static void settings_show_summary(UiState *ui, const char *notice) {
    SettingsPanel *s = &ui->settings;
    unsigned changed = settings_changed(ui);
    settings_clear_message(s);
    if (notice) sb_appendf(&s->message, "%s\n\n", notice);
    sb_appendf(&s->message, "%s\n%s",
               s->plan.create ? "Create this configuration file" : "Write these changes to",
               s->plan.destination);
    if (s->plan.create && ui->cfg->source_kind == CONFIG_SOURCE_FALLBACK && s->plan.source) {
        sb_appendf(&s->message, "\n\nCopy configuration from\n%s", s->plan.source);
    }
    sb_append_char(&s->message, '\n');
    for (int i = 0; i < ROW_COUNT; i++) {
        if (!(changed & (1u << i))) continue;
        char old[80], new_value[80];
        settings_value_text(s->original, i, old, sizeof(old));
        settings_value_text(settings_values(ui), i, new_value, sizeof(new_value));
        sb_appendf(&s->message, "\n%s  %s → %s", settings_rows[i].label, old, new_value);
    }
    if ((changed & ((1u << ROW_QUALITY) | (1u << ROW_CODEC))) &&
        s->original.options[ROW_QUALITY] < 0) {
        sb_appendf(&s->message, "\n\nPrevious video_format\n%s", s->original_format);
    }
    if ((changed & (1u << ROW_FEED_AGE)) && s->original.options[ROW_FEED_AGE] < 0) {
        sb_appendf(&s->message, "\n\nPrevious max_feed_age\n%s", s->original_age);
    }
    if (changed & ((1u << ROW_HIDE_SHORTS) | (1u << ROW_FEED_HIDE_SHORTS) |
                   (1u << ROW_HIDE_MEMBERS_ONLY) | (1u << ROW_FEED_AGE) | (1u << ROW_FEED_LIMIT))) {
        sb_append(&s->message, "\n\nFiltering and feed limits apply to subsequent requests.");
    }
    if (changed & ((1u << ROW_PLAYBACK_OSD) | (1u << ROW_AUTO_RETRY) | (1u << ROW_REUSE_PLAYER))) {
        sb_append(&s->message, "\n\nPlayback changes apply on the next Play. Window reuse applies to standalone mpv only.");
    }
    s->scroll = 0;
    s->focus = -1;
}

static void settings_apply(UiState *ui, int field, SettingsValues value) {
    SettingsPanel *s = &ui->settings;
    TuiTubeConfig *cfg = ui->cfg;
    unsigned changed = settings_diff(ui, value) & (1u << field);
    if (changed) {
        switch (field) {
            case ROW_SCALE: cfg->scale = value.scale; break;
            case ROW_FONT: cfg->font_size = value.font; break;
            case ROW_THUMB: cfg->thumb_size = value.thumb; break;
            case ROW_DIM: cfg->dim_watched_videos = value.options[field]; break;
            case ROW_INFINITE: cfg->infinite_scroll = value.options[field]; break;
            case ROW_METADATA: cfg->show_extra_metadata = value.options[field]; break;
            case ROW_SINGLE_CLICK: cfg->single_click_select = value.options[field]; break;
            case ROW_HIDE_SHORTS:
            case ROW_FEED_HIDE_SHORTS:
            case ROW_AUTO_RETRY:
            case ROW_HIDE_MEMBERS_ONLY:
            case ROW_ORIGINAL_TITLES:
            case ROW_PLAYBACK_OSD:
            case ROW_REUSE_PLAYER:
            case ROW_FEED_AGE:
            case ROW_FEED_LIMIT:
                s->pending[field] = value.options[field]; break;
            case ROW_HISTORY: s->pending_history = value.options[field]; break;
            case ROW_SPONSOR: s->pending_sponsor = value.options[field]; break;
            case ROW_QUALITY:
                s->pending_quality = value.options[field];
                if (!s->pending_quality || s->pending_codec < 0) s->pending_codec = 0;
                else if (s->codec_locked && s->original_codec > 0) s->pending_codec = s->original_codec;
                break;
            case ROW_CODEC:
                s->pending_codec = value.options[field];
                if (s->pending_quality <= 0) s->pending_quality = SETTINGS_QUALITY_1080P60;
                break;
            case ROW_THEME:
                if (config_apply_theme(cfg, value.theme)) {
                    wayland_set_opaque(ui->wl, cfg->theme.base.bg.a == 255);
                }
                break;
        }
        if (field == ROW_SCALE || field == ROW_METADATA || field == ROW_FONT || field == ROW_THUMB) settings_refresh_geometry(ui);
    }
    settings_clear_message(s);
    s->reveal = true;
    wayland_request_redraw(ui->wl);
}

static void settings_choose(UiState *ui, int option) {
    SettingsPanel *s = &ui->settings;
    s->dropdown = false;
    if (option < 0 || option >= settings_option_count(s, s->focus)) return;
    SettingsValues value = settings_values(ui);
    if (s->focus == ROW_SCALE) value.scale = settings_scale_option(option);
    value.options[s->focus] = s->focus == ROW_SPONSOR ? SPONSORBLOCK_AUTO - option : option;
    if (s->focus == ROW_THEME) value.theme = (char *)settings_themes[option];
    settings_apply(ui, s->focus, value);
}

static void settings_reset(UiState *ui, int field) {
    if (!(settings_diff(ui, settings_defaults) & (1u << field))) return;
    SettingsPanel *s = &ui->settings;
    s->focus = field;
    s->editing_number = false;
    settings_apply(ui, field, settings_defaults);
}

static void settings_open_dropdown(UiState *ui) {
    SettingsPanel *s = &ui->settings;
    int selected = -1;
    if (s->focus == ROW_THEME) selected = settings_theme_index(ui->cfg->theme_name);
    if (s->focus >= 0 && s->focus < ROW_COUNT && s->focus != ROW_THEME && s->focus != ROW_SCALE)
        selected = settings_values(ui).options[s->focus];
    if (s->focus == ROW_SPONSOR) selected = SPONSORBLOCK_AUTO - selected;
    if (s->focus == ROW_SCALE) {
        for (int i = 0; i < settings_option_count(s, ROW_SCALE); i++) {
            if (settings_scale_option(i) == ui->cfg->scale) selected = i;
        }
    }
    if (!settings_option_count(s, s->focus)) return;
    s->dropdown = true;
    s->option = selected;
    s->option_offset = 0;
    s->reveal = true;
    wayland_request_redraw(ui->wl);
}

static void settings_begin_number(UiState *ui) {
    SettingsPanel *s = &ui->settings;
    settings_value_text(settings_values(ui), s->focus, s->number, sizeof(s->number));
    s->editing_number = s->select_number = true;
    s->invalid_number = false;
}

static bool settings_finish_number(UiState *ui) {
    SettingsPanel *s = &ui->settings;
    if (!s->editing_number) return true;
    bool font = s->focus == ROW_FONT;
    int min = font ? 8 : s->focus == ROW_THUMB ? 36 : 1;
    int max = font ? 48 : s->focus == ROW_THUMB ? 240 : 100;
    int value = atoi(s->number);
    s->invalid_number = value < min || value > max;
    if (s->invalid_number) {
        s->select_number = true;
        s->reveal = true;
        wayland_request_redraw(ui->wl);
        return false;
    }
    s->editing_number = false;
    SettingsValues next = settings_values(ui);
    if (font) next.font = value;
    else if (s->focus == ROW_THUMB) next.thumb = value;
    else next.options[ROW_FEED_LIMIT] = value;
    settings_apply(ui, s->focus, next);
    return true;
}

static void settings_back(UiState *ui) {
    SettingsPanel *s = &ui->settings;
    if (s->mode == SETTINGS_CONFIRM) {
        s->mode = SETTINGS_PREVIEW;
        s->scroll = 0;
        s->focus = -1;
        settings_clear_message(s);
    } else {
        settings_close(ui, s->mode == SETTINGS_PREVIEW);
    }
    wayland_request_redraw(ui->wl);
}

static void settings_activate(UiState *ui, int control) {
    SettingsPanel *s = &ui->settings;
    if (control == ROW_COUNT) {
        settings_back(ui);
        return;
    }
    if (control != ROW_COUNT + 1 || s->mode == SETTINGS_SAVED) return;
    if (!settings_finish_number(ui)) return;

    char error[PATH_MAX + 128];
    if (s->mode == SETTINGS_PREVIEW) {
        if (!settings_changed(ui)) return;
        if (!config_settings_plan(ui->cfg, &s->plan, error, sizeof(error))) {
            settings_clear_message(s);
            sb_appendf(&s->message, "%s\n%s", error,
                       ui->cfg->save_path ? ui->cfg->save_path : "Configuration path unavailable");
            if (ui->cfg->source_path) sb_appendf(&s->message, "\n%s", ui->cfg->source_path);
            s->scroll = HUGE_VAL;
            s->focus = -1;
        } else {
            s->mode = SETTINGS_CONFIRM;
            settings_show_summary(ui, NULL);
        }
    } else {
        unsigned rows = settings_changed(ui);
        unsigned fields = 0;
        for (int row = 0; row < ROW_COUNT; row++) {
            if (rows & (1u << row)) fields |= 1u << settings_rows[row].field;
        }
        char format[32];
        if (fields & (1u << SETTING_FORMAT)) {
            settings_format_text(s->pending_quality, s->pending_codec, format, sizeof(format));
        }
        ConfigPendingSettings pending = {
            .hide_shorts = s->pending[ROW_HIDE_SHORTS],
            .feed_hide_shorts = s->pending[ROW_FEED_HIDE_SHORTS],
            .mpv_auto_retry = s->pending[ROW_AUTO_RETRY],
            .hide_members_only = s->pending[ROW_HIDE_MEMBERS_ONLY],
            .original_titles = s->pending[ROW_ORIGINAL_TITLES],
            .mpv_playback_osd = s->pending[ROW_PLAYBACK_OSD],
            .reuse_player = s->pending[ROW_REUSE_PLAYER],
            .max_feed_age = (s->pending[ROW_FEED_AGE] < 0 ? s->original_age : settings_ages[s->pending[ROW_FEED_AGE]]),
            .max_feed_videos_per_channel = s->pending[ROW_FEED_LIMIT],
            .video_format = format, .sponsorblock = s->pending_sponsor, .save_history = s->pending_history
        };
        ConfigSaveResult result = config_save_settings(ui->cfg, fields, &pending,
                                                       &s->plan, error, sizeof(error));
        if (result == CONFIG_SAVE_OK) {
            if (fields & (1u << SETTING_ORIGINAL_TITLES)) {
                ui_clear_text_selection(ui);
                settings_refresh_geometry(ui);
            }
            s->mode = SETTINGS_SAVED;
            s->scroll = 0;
            s->focus = ROW_COUNT;
            settings_clear_message(s);
            sb_appendf(&s->message, "Saved to\n%s", ui->cfg->save_path);
        } else {
            settings_show_summary(ui, result == CONFIG_SAVE_CONFIRM
                ? "The source or destination changed. Review and confirm again." : error);
        }
    }
    wayland_request_redraw(ui->wl);
}

enum { SETTINGS_RESET = ROW_COUNT + 2, SETTINGS_OPTION = SETTINGS_RESET + ROW_COUNT };

static int settings_hit(UiState *ui, double x, double y) {
    const SettingsPanel *s = &ui->settings;
    SettingsLayout l;
    settings_layout(ui, &l);
    if (s->mode == SETTINGS_SAVED) return pt_in_rect(x, y, l.save) ? ROW_COUNT : -1;
    if (pt_in_rect(x, y, l.back)) return ROW_COUNT;
    if (pt_in_rect(x, y, l.save) &&
        (s->mode != SETTINGS_PREVIEW || settings_changed(ui) || s->editing_number)) {
        return ROW_COUNT + 1;
    }
    if (s->mode != SETTINGS_PREVIEW || !pt_in_rect(x, y, l.body)) return -1;
    if (s->dropdown) {
        SettingsDropdown menu = settings_dropdown_layout(s, &l);
        int offset = (int)fmin(s->option_offset, settings_option_count(s, s->focus) - menu.visible);
        for (int i = 0; i < menu.visible; i++) {
            if (pt_in_rect(x, y, settings_option_rect(&menu, i))) return SETTINGS_OPTION + offset + i;
        }
        return -1;
    }
    unsigned modified = settings_diff(ui, settings_defaults);
    for (int i = 0; i < ROW_COUNT; i++) {
        if (settings_row_locked(s, i)) continue;
        double top = l.body.y + settings_row_top(l.row, l.control, i) - s->scroll;
        Rect value = settings_row_control(&l, top);
        if (pt_in_rect(x, y, value)) return i;
        if ((modified & (1u << i)) && pt_in_rect(x, y, settings_reset_rect(&l, value))) {
            return SETTINGS_RESET + i;
        }
    }
    return -1;
}

static void settings_pointer(UiState *ui, bool pressed, bool double_click, double x, double y) {
    SettingsPanel *s = &ui->settings;
    int hit = settings_hit(ui, x, y);
    if (pressed) {
        s->pressed = double_click && hit == ROW_COUNT + 1 ? -1 : hit;
        return;
    }
    int start = s->pressed;
    s->pressed = -1;
    if (hit != start) return;
    if (hit >= SETTINGS_OPTION) {
        settings_choose(ui, hit - SETTINGS_OPTION);
        return;
    }
    if (hit >= SETTINGS_RESET) {
        settings_reset(ui, hit - SETTINGS_RESET);
        return;
    }
    if (hit == ROW_COUNT) {
        settings_back(ui);
        return;
    }
    if (hit != s->focus && !settings_finish_number(ui)) return;
    s->dropdown = false;
    if (hit >= 0 && hit < ROW_COUNT) {
        s->focus = hit;
        s->reveal = true;
        if (settings_numeric(hit)) {
            if (!s->editing_number) settings_begin_number(ui);
            s->select_number = true;
        } else {
            settings_open_dropdown(ui);
        }
    } else if (hit == ROW_COUNT + 1) {
        settings_activate(ui, hit);
    }
    wayland_request_redraw(ui->wl);
}

static void settings_key(UiState *ui, uint32_t mods, xkb_keysym_t sym, const char *utf8,
                         bool pressed) {
    if (!pressed) return;
    SettingsPanel *s = &ui->settings;
    if (sym == XKB_KEY_Escape) {
        if (s->dropdown || s->editing_number) {
            s->dropdown = s->editing_number = false;
            s->reveal = true;
            settings_clear_message(s);
            wayland_request_redraw(ui->wl);
        } else {
            settings_back(ui);
        }
        return;
    }
    bool enter = !mods && (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter);
    bool activate = enter || (!mods && sym == XKB_KEY_space);
    if (s->dropdown && !mods && (sym == XKB_KEY_Up || sym == XKB_KEY_Down ||
                                 sym == XKB_KEY_Home || sym == XKB_KEY_End || activate)) {
        int count = settings_option_count(s, s->focus);
        if (activate) {
            if (s->option >= 0) settings_choose(ui, s->option);
        } else {
            if (sym == XKB_KEY_Home) s->option = 0;
            else if (sym == XKB_KEY_End || (s->option < 0 && sym == XKB_KEY_Up)) s->option = count - 1;
            else s->option = (s->option + count + (sym == XKB_KEY_Down ? 1 : -1)) % count;
            s->reveal = true;
            wayland_request_redraw(ui->wl);
        }
        return;
    }
    bool preview = s->mode == SETTINGS_PREVIEW;
    if (preview && !mods && sym == XKB_KEY_Delete && !s->dropdown && !s->editing_number &&
        s->focus >= 0 && s->focus < ROW_COUNT) {
        settings_reset(ui, s->focus);
        return;
    }
    int direction = 0;
    if ((sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab) && !(mods & ~TT_MOD_SHIFT)) {
        direction = sym == XKB_KEY_ISO_Left_Tab || mods & TT_MOD_SHIFT ? -1 : 1;
    } else if (!mods && preview && (sym == XKB_KEY_Up || sym == XKB_KEY_Down)) {
        direction = sym == XKB_KEY_Down ? 1 : -1;
    }
    if (direction) {
        if (!settings_finish_number(ui)) return;
        s->dropdown = false;
        int first = preview ? 0 : ROW_COUNT;
        int last = s->mode == SETTINGS_SAVED || (preview && !settings_changed(ui))
                 ? ROW_COUNT : ROW_COUNT + 1;
        do {
            s->focus += direction;
            if (s->focus < first) s->focus = direction > 0 ? first : last;
            if (s->focus > last) s->focus = first;
        } while (preview && settings_row_locked(s, s->focus));
        s->reveal = true;
        wayland_request_redraw(ui->wl);
        return;
    }
    if (preview && settings_numeric(s->focus)) {
        if (enter) {
            if (s->editing_number) settings_finish_number(ui);
            else {
                settings_begin_number(ui);
                wayland_request_redraw(ui->wl);
            }
            return;
        }
        if (s->editing_number && mods == TT_MOD_CTRL && (sym == XKB_KEY_a || sym == XKB_KEY_A)) {
            s->select_number = true;
            wayland_request_redraw(ui->wl);
            return;
        }
        char digit = sym >= XKB_KEY_0 && sym <= XKB_KEY_9 ? (char)sym :
                     utf8 && utf8[0] >= '0' && utf8[0] <= '9' && !utf8[1] ? utf8[0] : '\0';
        if (!mods && (digit || (s->editing_number && sym == XKB_KEY_BackSpace))) {
            if (!s->editing_number) settings_begin_number(ui);
            size_t len = s->select_number ? 0 : strlen(s->number);
            if (digit && len + 1 < sizeof(s->number)) s->number[len++] = digit;
            if (!digit && len) len--;
            s->number[len] = '\0';
            s->select_number = false;
            s->invalid_number = false;
            settings_clear_message(s);
            s->reveal = true;
            wayland_request_redraw(ui->wl);
            return;
        }
    }
    if (mods) return;
    SettingsLayout l;
    settings_layout(ui, &l);
    switch (sym) {
        case XKB_KEY_Page_Up: settings_scroll(ui, -l.body.h); return;
        case XKB_KEY_Page_Down: settings_scroll(ui, l.body.h); return;
        case XKB_KEY_Home: settings_scroll(ui, -s->max_scroll); return;
        case XKB_KEY_End: settings_scroll(ui, s->max_scroll); return;
        case XKB_KEY_Up: settings_scroll(ui, -l.control); return;
        case XKB_KEY_Down: settings_scroll(ui, l.control); return;
    }
    if (activate) {
        if (preview && settings_option_count(s, s->focus)) settings_open_dropdown(ui);
        else settings_activate(ui, s->focus);
    }
}

typedef struct { HitId id; Rect rect; ssize_t link; } FocusTarget;

static bool rect_inside(Rect r, Rect clip) {
    return r.w > 1 && r.h > 1 && r.x >= clip.x && r.y >= clip.y &&
           r.x + r.w <= clip.x + clip.w && r.y + r.h <= clip.y + clip.h;
}

static bool control_enabled(const UiState *ui, HitId id) {
    const MediaItem *it = ui_get_detail_item(ui);
    switch (id) {
        case HIT_BTN_BACK: return ui->can_go_back && ui->cbs.on_navigate_back;
        case HIT_BTN_GO: return ui->cbs.on_search != NULL;
        case HIT_BTN_CHANNEL_GO: return ui->show_channel_tabs && ui->channel_search_open && ui->cbs.on_channel_search;
        case HIT_BTN_CHANNEL_CLOSE: return ui->show_channel_tabs && ui->channel_search_open;
        case HIT_BTN_SEARCH_CLEAR: return search_has_content(ui, false);
        case HIT_BTN_CHANNEL_CLEAR: return ui->show_channel_tabs && ui->channel_search_open &&
            search_has_content(ui, true);
        case HIT_BTN_FILTERS: return ui->view_kind != UI_VIEW_HISTORY;
        case HIT_BTN_SORT: case HIT_BTN_TYPE: case HIT_BTN_LIVE:
            return ui->show_filters && ui->view_kind != UI_VIEW_HISTORY;
        case HIT_BTN_FEED: return ui->cbs.on_show_feed != NULL;
        case HIT_BTN_FAVS: return ui->cbs.on_show_favorites != NULL;
        case HIT_BTN_HISTORY: return ui->cbs.on_show_history != NULL;
        case HIT_BTN_CHAN_VIDEOS: case HIT_BTN_CHAN_LIVE: case HIT_BTN_CHAN_PLAYLISTS:
            return ui->show_channel_tabs && ui->cbs.on_switch_channel_tab != NULL;
        case HIT_BTN_CHAN_SORT: return ui->show_channel_tabs && ui->channel_tab == CHANNEL_TAB_VIDEOS && ui->cbs.on_channel_sort;
        case HIT_BTN_SEARCH_YOUTUBE: return ui->show_channel_tabs && ui->cbs.on_channel_search;
        case HIT_BTN_NEXT_PAGE: return !ui->loading_more && ui->cbs.on_next_page;
        case HIT_NOW_PLAYING: return ui->playing && ui->cbs.on_now_playing;
        case HIT_BTN_RETRY: return ui->cbs.on_retry != NULL;
        case HIT_ACT_PLAY: return it && it->id[0] && ui->cbs.on_activate_item && ui->selected_idx >= 0 &&
            (size_t)ui->selected_idx < ui->list.count && !strcmp(ui->list.items[ui->selected_idx].id, it->id);
        case HIT_ACT_AUTOPLAY: return it && it->kind == ITEM_VIDEO && it->id[0] && ui->cbs.on_toggle_autoplay;
        case HIT_ACT_PLAYLIST: return it && it->kind == ITEM_PLAYLIST && it->id[0] && ui->cbs.on_play_playlist;
        case HIT_ACT_DOWNLOAD: return it && it->kind == ITEM_VIDEO && it->id[0] && ui->cbs.on_download_video && !player_get_download_progress(it->id, NULL);
        case HIT_ACT_CHANNEL: return it && ui->cbs.on_view_channel && (it->kind == ITEM_CHANNEL ? it->id[0] : it->author_id && it->author_id[0]);
        case HIT_ACT_RECOMMENDED: return it && it->kind == ITEM_VIDEO && it->id[0] && ui->cbs.on_view_recommended;
        case HIT_ACT_FAVORITE: return it && ui->cbs.on_toggle_favorite && (it->kind == ITEM_VIDEO ? it->author_id && it->author_id[0] : it->id[0]);
        case HIT_ACT_COPY_URL: return it && it->id[0];
        default: return true;
    }
}

static size_t focus_targets_mode(UiState *ui, FocusTarget *out, bool include_disabled) {
    Layout l;
    compute_layout(ui, &l);
    const MediaItem *current = ui_get_detail_item(ui);
    /* Channel actions and the description share the height reserved at render time. */
    if (!ui->show_channel_tabs && current && l.act_play.h > 0) {
        double next_y;
        compute_right_action_rects(ui, &l, current, l.act_play.y,
            &l.act_play, &l.act_autoplay, &l.act_playlist, &l.act_download,
            &l.act_channel, &l.act_recommended, &l.act_fav, &l.act_copy, &next_y);
        l.desc_area.y = next_y;
        l.desc_area.h = fmax(0, l.right_pane.y + l.right_pane.h - SP_SM - next_y);
    }
    size_t n = 0;
    double w, h;
    logical_viewport(ui, &w, &h);
    Rect clip = {0, 0, w, h};
#define ADD(id_, rect_, enabled_) do { \
    bool retained = include_disabled && \
        (((id_) == HIT_BTN_NEXT_PAGE && ui->cbs.on_next_page) || \
         ((id_) == HIT_ACT_DOWNLOAD && current && current->kind == ITEM_VIDEO && ui->cbs.on_download_video)); \
    if ((enabled_) && (control_enabled(ui, (id_)) || retained) && rect_inside((rect_), clip)) \
        out[n++] = (FocusTarget){(id_), (rect_), -1}; \
} while (0)
    ADD(HIT_BTN_BACK, l.btn_back, ui->can_go_back && ui->cbs.on_navigate_back);
    ADD(HIT_SEARCH_BOX, l.search_box, true);
    ADD(HIT_BTN_SEARCH_CLEAR, l.btn_search_clear, true);
    ADD(HIT_BTN_GO, l.btn_go, ui->cbs.on_search);
    ADD(HIT_BTN_FILTERS, l.btn_filters, ui->view_kind != UI_VIEW_HISTORY);
    ADD(HIT_BTN_FEED, l.btn_feed, ui->cbs.on_show_feed);
    ADD(HIT_BTN_FAVS, l.btn_favs, ui->cbs.on_show_favorites);
    ADD(HIT_BTN_HISTORY, l.btn_history, ui->cbs.on_show_history);
    ADD(HIT_BTN_HELP, l.btn_help, true);
    ADD(HIT_BTN_SETTINGS, l.btn_settings, true);
    ADD(HIT_BTN_SORT, l.btn_sort, ui->show_filters);
    ADD(HIT_BTN_TYPE, l.btn_type, ui->show_filters);
    ADD(HIT_BTN_LIVE, l.btn_live, ui->show_filters);
    ADD(HIT_BTN_CHAN_VIDEOS, l.btn_chan_videos, ui->show_channel_tabs && ui->cbs.on_switch_channel_tab);
    ADD(HIT_BTN_CHAN_LIVE, l.btn_chan_live, ui->show_channel_tabs && ui->cbs.on_switch_channel_tab);
    ADD(HIT_BTN_CHAN_PLAYLISTS, l.btn_chan_playlists, ui->show_channel_tabs && ui->cbs.on_switch_channel_tab);
    ADD(HIT_BTN_SEARCH_YOUTUBE, l.btn_search_youtube, true);
    ADD(HIT_BTN_CHAN_SORT, l.btn_chan_sort, true);
    ADD(HIT_CHANNEL_SEARCH_BOX, l.channel_search_box, ui->show_channel_tabs && ui->channel_search_open);
    ADD(HIT_BTN_CHANNEL_CLEAR, l.btn_channel_clear, true);
    ADD(HIT_BTN_CHANNEL_GO, l.btn_channel_go, ui->show_channel_tabs && ui->channel_search_open && ui->cbs.on_channel_search);
    ADD(HIT_BTN_CHANNEL_CLOSE, l.btn_channel_close, ui->show_channel_tabs && ui->channel_search_open);
    ADD(HIT_BTN_NEXT_PAGE, l.btn_next_page, ui->cbs.on_next_page);
    clip = l.list_area;
    ADD(HIT_BTN_RETRY, l.btn_retry, ui->cbs.on_retry);
    ADD(HIT_LIST_AREA, l.list_area, true);
    const MediaItem *it = ui_get_detail_item(ui);
    if (it && it->id[0]) {
        clip = l.right_pane;
        ADD(HIT_ACT_PLAY, l.act_play, true);
        ADD(HIT_ACT_AUTOPLAY, l.act_autoplay, true);
        ADD(HIT_ACT_PLAYLIST, l.act_playlist, true);
        ADD(HIT_ACT_DOWNLOAD, l.act_download, true);
        ADD(HIT_ACT_CHANNEL, l.act_channel, true);
        ADD(HIT_ACT_RECOMMENDED, l.act_recommended, true);
        ADD(HIT_ACT_FAVORITE, l.act_fav, true);
        ADD(HIT_ACT_COPY_URL, l.act_copy, true);
        const char *desc = media_item_display_description_for(it, ui->cfg->original_titles);
        ADD(HIT_DETAIL_DESCRIPTION, l.desc_area, desc && desc[0] && l.desc_area.h > 10.0);
        if (ui->has_last_layout && l.desc_area.h > 10.0 &&
            !desc_link_cache_needs_measure(ui, desc_text_width(ui, &l)) &&
            rect_inside(l.desc_area, clip) && desc && ui->desc_link_cache_text &&
            !strcmp(desc, ui->desc_link_cache_text)) {
            for (size_t i = 0; i < ui->desc_link_count; i++) {
                for (size_t j = 0; j < ui->desc_link_rect_count; j++) {
                    TtLinkRect span = ui->desc_link_rects[j];
                    if (span.link == i && span.rect.w > 2 && span.rect.h > 2 &&
                        span.rect.h <= l.desc_area.h && span.rect.x >= 0 &&
                        span.rect.x + span.rect.w <= desc_text_width(ui, &l)) {
                        out[n++] = (FocusTarget){HIT_DESC_LINK, l.desc_area, (ssize_t)i};
                        break;
                    }
                }
            }
        }
    }
    clip = (Rect){0, 0, w, h};
    ADD(HIT_NOW_PLAYING, l.now_playing, ui->playing && ui->cbs.on_now_playing);
#undef ADD
    return n;
}

static size_t focus_targets(UiState *ui, FocusTarget *out) {
    return focus_targets_mode(ui, out, false);
}

static void focus_target(UiState *ui, FocusTarget t) {
    FocusZone zone = (t.id == HIT_SEARCH_BOX || t.id == HIT_CHANNEL_SEARCH_BOX) ? FOCUS_SEARCH :
                     t.id >= HIT_ACT_PLAY || t.id == HIT_DETAIL_DESCRIPTION ? FOCUS_DETAIL : FOCUS_LIST;
    if (t.id == HIT_SEARCH_BOX) focus_search_editor(ui, false);
    else if (t.id == HIT_CHANNEL_SEARCH_BOX) focus_search_editor(ui, true);
    else set_focus_zone(ui, zone);
    ui->focus_id = t.id;
    ui->focus_link = t.link;
    const MediaItem *it = ui_get_detail_item(ui);
    snprintf(ui->focus_item_id, sizeof(ui->focus_item_id), "%s", it ? it->id : "");
    if (t.link >= 0) {
        for (size_t j = 0; j < ui->desc_link_rect_count; j++) {
            TtLinkRect r = ui->desc_link_rects[j];
            if (r.link != (size_t)t.link || r.rect.h <= 2 || r.rect.w <= 2 ||
                r.rect.h > t.rect.h || r.rect.x < 0 ||
                r.rect.x + r.rect.w > desc_text_width(ui, &ui->last_layout)) continue;
            double top = r.rect.y, bottom = top + r.rect.h;
            if (top < ui->desc_scroll_y) ui->desc_scroll_y = top;
            else if (bottom > ui->desc_scroll_y + t.rect.h)
                ui->desc_scroll_y = bottom - t.rect.h;
            ui->desc_scroll_y = fmax(0, fmin(ui->desc_max_scroll, ui->desc_scroll_y));
            break;
        }
    }
}

static bool validate_focus(UiState *ui) {
    if (ui->focus_invalidated) {
        ui->focus_invalidated = false;
        set_focus_zone(ui, FOCUS_SEARCH);
        wayland_request_redraw(ui->wl);
        return false;
    }
    if (ui->focus_id == HIT_NONE) return true; /* Legacy region-only callers. */
    FocusTarget targets[100];
    size_t n = focus_targets_mode(ui, targets, true);
    const MediaItem *it = ui_get_detail_item(ui);
    bool identity = ui->focus_id < HIT_ACT_PLAY || !ui->focus_item_id[0] ||
                    (it && !strcmp(it->id, ui->focus_item_id));
    for (size_t i = 0; identity && i < n; i++)
        if (targets[i].id == ui->focus_id && targets[i].link == ui->focus_link &&
            (ui->focus_id != HIT_DESC_LINK || desc_link_visible(ui, ui->focus_link))) return true;
    set_focus_zone(ui, FOCUS_SEARCH);
    wayland_request_redraw(ui->wl);
    return false;
}

static void traverse_focus(UiState *ui, bool reverse) {
    ui->keyboard_hints = true;
    if (ui->focus_id == HIT_SEARCH_BOX || ui->focus_id == HIT_CHANNEL_SEARCH_BOX ||
        (ui->focus_id == HIT_NONE && ui->focus_zone == FOCUS_SEARCH))
        ime_commit_preedit_locally(ui);
    ui_clear_text_selection(ui);
    validate_focus(ui);
    FocusTarget targets[100];
    size_t n = focus_targets(ui, targets);
    if (!n) return;
    size_t at = reverse ? 0 : n - 1;
    for (size_t i = 0; i < n; i++)
        if (targets[i].id == ui->focus_id && targets[i].link == ui->focus_link) { at = i; break; }
    focus_target(ui, targets[(at + (reverse ? n - 1 : 1)) % n]);
    wayland_request_redraw(ui->wl);
}

static bool activate_control(UiState *ui, HitId id) {
    bool button = (id >= HIT_BTN_BACK && id <= HIT_NOW_PLAYING && id != HIT_SEARCH_BOX) ||
                  (id >= HIT_ACT_PLAY && id <= HIT_ACT_COPY_URL);
    if (!button || !control_enabled(ui, id)) return false;
    if ((id == HIT_BTN_GO || id == HIT_BTN_SEARCH_CLEAR) && !ui->editing_channel)
        ime_commit_preedit_locally(ui);
    if ((id == HIT_BTN_CHANNEL_GO || id == HIT_BTN_CHANNEL_CLEAR) && ui->editing_channel)
        ime_commit_preedit_locally(ui);
    if (id == HIT_BTN_SEARCH_YOUTUBE && ui->editing_channel) ime_commit_preedit_locally(ui);
    if (id == HIT_BTN_GO || id == HIT_BTN_SEARCH_CLEAR) {
        if (ui->editing_channel) swap_search_editors(ui);
    } else if (id == HIT_BTN_CHANNEL_GO || id == HIT_BTN_CHANNEL_CLEAR) {
        if (!ui->editing_channel) swap_search_editors(ui);
    }
    FocusTarget targets[100];
    size_t n = focus_targets(ui, targets), i;
    for (i = 0; i < n && targets[i].id != id; i++) {}
    if (i < n) focus_target(ui, targets[i]);
    else set_focus_zone(ui, id >= HIT_ACT_PLAY ? FOCUS_DETAIL : FOCUS_LIST);
    switch (id) {
        case HIT_BTN_BACK:
            if (ui->can_go_back && ui->cbs.on_navigate_back) {
                ui->cbs.on_navigate_back(ui->user_ctx);
            }
            break;
        case HIT_BTN_SEARCH_CLEAR:
        case HIT_BTN_CHANNEL_CLEAR: {
            bool channel = id == HIT_BTN_CHANNEL_CLEAR;
            if (channel != ui->editing_channel) swap_search_editors(ui);
            ime_clear_preedit(ui);
            ui->search_len = 0;
            ui->search_cursor = 0;
            ui->search_buf[0] = '\0';
            ui->search_sel_all = false;
            focus_search_editor(ui, channel);
            notify_history_search(ui);
            ime_sync_surrounding(ui, true);
            break;
        }
        case HIT_BTN_GO:
            ime_commit_preedit_locally(ui);
            ui->search_sel_all = false;
            if (ui->editing_channel) swap_search_editors(ui);
            set_focus_zone(ui, FOCUS_LIST);
            submit_search(ui, true);
            break;
        case HIT_BTN_FILTERS:
            ui->show_filters = !ui->show_filters;
            break;
        case HIT_BTN_FEED:
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            if (ui->cbs.on_show_feed) ui->cbs.on_show_feed(ui->user_ctx);
            break;
        case HIT_BTN_FAVS:
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            if (ui->cbs.on_show_favorites) ui->cbs.on_show_favorites(ui->user_ctx);
            break;
        case HIT_BTN_HISTORY:
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            if (ui->cbs.on_show_history) ui->cbs.on_show_history(ui->user_ctx);
            break;
        case HIT_BTN_SETTINGS:
            settings_open(ui);
            break;
        case HIT_BTN_HELP:
            toggle_help_modal(ui, !ui->show_help);
            break;
        case HIT_BTN_SORT:
            ui->filter.sort = (SearchSort)(((int)ui->filter.sort + 1) % 4);
            trigger_filter_search_if_active(ui);
            break;
        case HIT_BTN_TYPE:
            ui->filter.type = (SearchType)(((int)ui->filter.type + 1) % 4);
            trigger_filter_search_if_active(ui);
            break;
        case HIT_BTN_LIVE:
            ui->filter.live_only = !ui->filter.live_only;
            trigger_filter_search_if_active(ui);
            break;
        case HIT_BTN_CHAN_VIDEOS:
            if (ui->cbs.on_switch_channel_tab) ui->cbs.on_switch_channel_tab(ui->user_ctx, CHANNEL_TAB_VIDEOS);
            break;
        case HIT_BTN_CHAN_LIVE:
            if (ui->cbs.on_switch_channel_tab) ui->cbs.on_switch_channel_tab(ui->user_ctx, CHANNEL_TAB_LIVE);
            break;
        case HIT_BTN_CHAN_PLAYLISTS:
            ui->cbs.on_switch_channel_tab(ui->user_ctx, CHANNEL_TAB_PLAYLISTS);
            break;
        case HIT_BTN_SEARCH_YOUTUBE:
            if (!ui->channel_search_open) {
                ui->channel_search_scroll = ui->list_scroll_y;
                ui->channel_search_saved_scroll = true;
                ui->channel_search_open = true;
                focus_search_editor(ui, true);
            } else {
                close_channel_search(ui, true);
            }
            break;
        case HIT_BTN_CHANNEL_GO:
            ime_commit_preedit_locally(ui);
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            submit_search(ui, false);
            break;
        case HIT_BTN_CHANNEL_CLOSE:
            close_channel_search(ui, true);
            break;
        case HIT_BTN_CHAN_SORT:
            ui->cbs.on_channel_sort(ui->user_ctx, (ChannelSort)((ui->channel_sort + 1) % 3));
            break;
        case HIT_BTN_NEXT_PAGE:
            if (!ui->loading_more && ui->cbs.on_next_page) {
                ui->loading_more = true;
                ui->cbs.on_next_page(ui->user_ctx);
            }
            break;
        case HIT_NOW_PLAYING:
            ui->cbs.on_now_playing(ui->user_ctx, ui->playing->session);
            break;
        case HIT_BTN_RETRY:
            if (ui->cbs.on_retry) ui->cbs.on_retry(ui->user_ctx);
            break;
        case HIT_ACT_PLAY:
            if (ui->selected_idx >= 0 && ui->cbs.on_activate_item) {
                ui->cbs.on_activate_item(ui->user_ctx, (size_t)ui->selected_idx);
            }
            break;
        case HIT_ACT_AUTOPLAY:
            if (ui->cbs.on_toggle_autoplay) ui->cbs.on_toggle_autoplay(ui->user_ctx);
            break;
        case HIT_ACT_PLAYLIST:
            if (ui->cbs.on_play_playlist) ui->cbs.on_play_playlist(ui->user_ctx);
            break;
        case HIT_ACT_DOWNLOAD:
            if (ui->cbs.on_download_video) ui->cbs.on_download_video(ui->user_ctx);
            break;
        case HIT_ACT_CHANNEL:
            if (ui->cbs.on_view_channel) ui->cbs.on_view_channel(ui->user_ctx);
            break;
        case HIT_ACT_RECOMMENDED:
            if (ui->cbs.on_view_recommended) ui->cbs.on_view_recommended(ui->user_ctx);
            break;
        case HIT_ACT_FAVORITE:
            if (ui->cbs.on_toggle_favorite) ui->cbs.on_toggle_favorite(ui->user_ctx);
            break;
        case HIT_ACT_COPY_URL:
            copy_item_field(ui, 0);
            break;
        default: return false;
    }
    wayland_request_redraw(ui->wl);
    return true;
}

void ui_on_pointer_button(void *ctx, TtMouseButton btn, bool pressed,
                          bool double_click, double x, double y) {
    UiState *ui = ctx;
    if (ui->keyboard_hints) wayland_request_redraw(ui->wl);
    ui->keyboard_hints = false;
    double sc = config_effective_ui_scale(ui->cfg);
    double lx = x / sc;
    double ly = y / sc;
    ui->ptr_x = lx;
    ui->ptr_y = ly;

    if (ui->settings.mode != SETTINGS_CLOSED) {
        if (btn == TT_BTN_LEFT) settings_pointer(ui, pressed, double_click, lx, ly);
        return;
    }

    if (btn == TT_BTN_BACK) {
        if (pressed && ui->cbs.on_navigate_back) {
            ui->ctx_menu.open = false;
            ui->cbs.on_navigate_back(ui->user_ctx);
        }
        return;
    }

    if (btn == TT_BTN_RIGHT) {
        if (!pressed) return;
        if (ui->show_help) {
            toggle_help_modal(ui, false);
            wayland_request_redraw(ui->wl);
            return;
        }
        Layout L;
        compute_layout(ui, &L);
        if (pt_in_rect(lx, ly, L.list_area)) {
            double rh = row_height(ui);
            double rel_y = ly - L.list_area.y + ui->list_scroll_y;
            size_t idx = rel_y >= 0.0 ? (size_t)(rel_y / rh) : ui->list.count;
            if (idx < ui->list.count) {
                set_focus_zone(ui, FOCUS_LIST);
                select_list_row(ui, idx);
                build_ctx_menu(ui, &ui->list.items[idx], lx, ly, false);
            } else {
                ui->ctx_menu.open = false;
            }
        } else if (pt_in_rect(lx, ly, L.right_pane)) {
            const MediaItem *item = ui_get_detail_item(ui);
            if (item) {
                set_focus_zone(ui, FOCUS_DETAIL);
                build_ctx_menu(ui, item, lx, ly, true);
            }
            else ui->ctx_menu.open = false;
        } else {
            ui->ctx_menu.open = false;
        }
        wayland_request_redraw(ui->wl);
        return;
    }

    if (btn != TT_BTN_LEFT) return;

    if (!pressed) {
        if (ui->pressed_id == HIT_NOW_PLAYING) {
            Layout release; compute_layout(ui, &release);
            if (!ui->show_help && !ui->ctx_menu.open && ui->playing &&
                ui->playing->session == ui->pressed_session &&
                hit_test(ui, &release, lx, ly) == HIT_NOW_PLAYING)
                activate_control(ui, HIT_NOW_PLAYING);
            ui->pressed_session = 0;
        }
        if (ui->text_selection_dragging) {
            Layout release_layout;
            compute_layout(ui, &release_layout);
            bool link_click = false;
            if (ui->text_selection_pending_link && !ui->text_selection_moved &&
                detail_selection_identity_valid(ui)) {
                HitId release_hit = hit_test(ui, &release_layout, lx, ly);
                link_click = release_hit == HIT_DESC_LINK &&
                             ui->hover_desc_link == ui->text_selection_link;
            }
            ssize_t link = ui->text_selection_link;
            bool moved = ui->text_selection_moved;
            ui->text_selection_dragging = false;
            ui->text_selection_pending_link = false;
            ui->text_selection_moved = false;
            ui->text_selection_link = -1;
            if (link_click) {
                open_desc_link_index(ui, link);
                detail_selection_clear_state(ui);
            } else if (!moved) {
                detail_selection_clear_state(ui);
            }
            wayland_request_redraw(ui->wl);
        }
        ui->dragging_splitter = false;
        ui->dragging_scrollbar = false;
        ui->dragging_desc_scrollbar = false;
        if (ui->pressed_id != HIT_NONE) {
            ui->pressed_id = HIT_NONE;
            wayland_request_redraw(ui->wl);
        }
        return;
    }

    if (!ui->show_help && !ui->ctx_menu.open) {
        uint32_t edge = csd_edge_at(ui, lx, ly);
        if (edge != 0) {
            wayland_start_resize(ui->wl, edge);
            return;
        }
    }

    Layout L;
    compute_layout(ui, &L);
    HitId h = hit_test(ui, &L, lx, ly);

    if (ui->text_selection_field != TEXT_SELECTION_NONE &&
        h != HIT_DETAIL_TITLE && h != HIT_DETAIL_DESCRIPTION && h != HIT_DESC_LINK &&
        h != HIT_CTX_ITEM && h != HIT_CTX_MENU) {
        ui_clear_text_selection(ui);
    }

    if (ui->ctx_menu.open && h != HIT_CTX_ITEM && h != HIT_CTX_MENU) {
        ui->ctx_menu.open = false;
        wayland_request_redraw(ui->wl);
        return;
    }

    ui->pressed_id = h;
    if (h == HIT_NOW_PLAYING) {
        ui->pressed_session = ui->playing ? ui->playing->session : 0;
        wayland_request_redraw(ui->wl);
        return;
    }
    if (activate_control(ui, h)) return;

    switch (h) {
        case HIT_HELP_CLOSE:
        case HIT_HELP_BACKDROP:
            toggle_help_modal(ui, false);
            break;
        case HIT_HELP_MODAL:
            break;
        case HIT_CTX_ITEM:
            if (ui->ctx_menu.hover_idx >= 0 &&
                (size_t)ui->ctx_menu.hover_idx < ui->ctx_menu.count) {
                CtxAction act = ui->ctx_menu.actions[ui->ctx_menu.hover_idx];
                ui->ctx_menu.open = false;
                execute_ctx_action(ui, act);
            }
            break;
        case HIT_CTX_MENU:
            break;
        case HIT_CSD_CLOSE:
            wayland_request_quit(ui->wl);
            break;
        case HIT_CSD_MAX:
            wayland_toggle_maximize(ui->wl);
            break;
        case HIT_CSD_MIN:
            wayland_minimize(ui->wl);
            break;
        case HIT_CSD_TITLEBAR:
            wayland_start_move(ui->wl);
            break;
        case HIT_SEARCH_BOX:
            ime_commit_preedit_locally(ui);
            focus_search_editor(ui, false);
            if (double_click) {
                ui->search_sel_all = true;
                ui->search_cursor = ui->search_len;
            } else {
                ui->search_sel_all = false;
                ui->search_cursor = search_cursor_from_click(ui, lx);
            }
            break;
        case HIT_CHANNEL_SEARCH_BOX:
            ime_commit_preedit_locally(ui);
            focus_search_editor(ui, true);
            if (double_click) {
                ui->search_sel_all = true;
                ui->search_cursor = ui->search_len;
            } else {
                ui->search_sel_all = false;
                ui->search_cursor = search_cursor_from_click(ui, lx);
            }
            break;
        case HIT_SPLITTER:
            ui->dragging_splitter = true;
            ui->splitter_drag_offset = lx - L.splitter.x;
            break;
        case HIT_SCROLLBAR: {
            if (ui->cbs.on_browse) ui->cbs.on_browse(ui->user_ctx);
            Rect tr = scrollbar_thumb_rect(ui, &L);
            ui->dragging_scrollbar = true;
            ui->scrollbar_drag_offset = pt_in_rect(lx, ly, tr) ? (ly - tr.y) : (tr.h * 0.5);
            break;
        }
        case HIT_DESC_SCROLLBAR: {
            if (ui->cbs.on_browse) ui->cbs.on_browse(ui->user_ctx);
            Rect tr = desc_scrollbar_thumb_rect(ui, L.desc_scrollbar);
            ui->dragging_desc_scrollbar = true;
            ui->desc_sb_drag_offset = pt_in_rect(lx, ly, tr) ? (ly - tr.y) : (tr.h * 0.5);
            set_focus_zone(ui, FOCUS_DETAIL);
            break;
        }
        case HIT_LIST_ITEM: {
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            double rh = row_height(ui);
            size_t idx = (size_t)((ly - L.list_area.y + ui->list_scroll_y) / rh);
            if (idx < ui->list.count) {
                select_list_row(ui, idx);
                if ((double_click || ui->cfg->single_click_select) && ui->cbs.on_activate_item) {
                    ui->cbs.on_activate_item(ui->user_ctx, idx);
                }
            }
            break;
        }
        case HIT_LIST_AREA:
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            break;
        case HIT_DETAIL_THUMB:
            activate_control(ui, HIT_ACT_PLAY);
            break;
        case HIT_DETAIL_AUTHOR:
            activate_control(ui, HIT_ACT_CHANNEL);
            break;
        case HIT_DETAIL_TITLE:
            arm_detail_selection(ui, &L, TEXT_SELECTION_TITLE, lx, ly, double_click, -1);
            break;
        case HIT_DETAIL_DESCRIPTION:
            arm_detail_selection(ui, &L, TEXT_SELECTION_DESCRIPTION, lx, ly, double_click, -1);
            break;
        case HIT_DESC_LINK:
            arm_detail_selection(ui, &L, TEXT_SELECTION_DESCRIPTION, lx, ly,
                                 double_click, ui->hover_desc_link);
            break;
        case HIT_RIGHT_PANE:
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_DETAIL);
            break;
        default:
            break;
    }

    wayland_request_redraw(ui->wl);
}

void ui_on_pointer_axis(void *ctx, double dx, double dy) {
    (void)dx;
    UiState *ui = ctx;
    double step = dy * 4.5;
    if (ui->settings.mode != SETTINGS_CLOSED) {
        SettingsPanel *s = &ui->settings;
        if (s->dropdown && dy != 0.0) {
            SettingsLayout l;
            settings_layout(ui, &l);
            SettingsDropdown menu = settings_dropdown_layout(s, &l);
            int max_offset = settings_option_count(s, s->focus) - menu.visible;
            int next = (int)fmax(0, fmin(max_offset, s->option_offset + (dy > 0.0 ? 1 : -1)));
            if (next != s->option_offset) {
                s->option_offset = next;
                s->reveal = false;
                wayland_request_redraw(ui->wl);
            }
        } else if (!s->dropdown) {
            settings_scroll(ui, step);
        }
        return;
    }
    if (ui->show_help) {
        double page = ui->help_body_height;
        scroll_help(ui, fmax(-page, fmin(page, step)));
        return;
    }
    if (ui->ctx_menu.open) {
        ui->ctx_menu.open = false;
        wayland_request_redraw(ui->wl);
    }

    Layout L;
    compute_layout(ui, &L);

    if (dy && (pt_in_rect(ui->ptr_x, ui->ptr_y, L.right_pane) ||
               pt_in_rect(ui->ptr_x, ui->ptr_y, L.left_pane)) && ui->cbs.on_browse)
        ui->cbs.on_browse(ui->user_ctx);
    if (pt_in_rect(ui->ptr_x, ui->ptr_y, L.right_pane)) {
        ui->desc_scroll_y += step;
        if (ui->desc_scroll_y < 0.0) ui->desc_scroll_y = 0.0;
        if (ui->desc_scroll_y > ui->desc_max_scroll) ui->desc_scroll_y = ui->desc_max_scroll;
        if (ui->focus_id == HIT_DESC_LINK && !desc_link_visible(ui, ui->focus_link))
            set_focus_zone(ui, FOCUS_SEARCH);
        wayland_request_redraw(ui->wl);
    } else if (pt_in_rect(ui->ptr_x, ui->ptr_y, L.left_pane)) {
        /* 15 units matches one Windows wheel notch and the scale-1 mpv event. */
        const double wheel_axis_units = 15.0;
        const double rows_per_wheel_notch = 1.25;
        ui->list_scroll_y += (dy / wheel_axis_units) * rows_per_wheel_notch * row_height(ui);
        clamp_list_scroll(ui, &L);
        maybe_infinite_scroll(ui, &L);
        wayland_request_redraw(ui->wl);
    }
}

static void search_insert_utf8(UiState *ui, const char *utf8) {
    if (!utf8 || !utf8[0]) return;
    if (ui->search_sel_all) {
        ui->search_len = 0;
        ui->search_cursor = 0;
        ui->search_buf[0] = '\0';
        ui->search_sel_all = false;
    }
    size_t add = strlen(utf8);
    if (ui->search_len + add + 1 > ui->search_cap) {
        size_t nc = (ui->search_len + add + 1) * 2;
        char *nb = realloc(ui->search_buf, nc);
        if (!nb) return;
        ui->search_buf = nb;
        ui->search_cap = nc;
    }
    memmove(ui->search_buf + ui->search_cursor + add,
            ui->search_buf + ui->search_cursor,
            ui->search_len - ui->search_cursor + 1);
    memcpy(ui->search_buf + ui->search_cursor, utf8, add);
    ui->search_len += add;
    ui->search_cursor += add;
    notify_history_search(ui);
}

static size_t search_prev_word_pos(const UiState *ui) {
    size_t pos = ui->search_cursor;
    while (pos > 0 && isspace((unsigned char)ui->search_buf[pos - 1])) {
        pos = utf8_prev_char(ui->search_buf, pos);
    }
    while (pos > 0 && !isspace((unsigned char)ui->search_buf[pos - 1])) {
        pos = utf8_prev_char(ui->search_buf, pos);
    }
    return pos;
}

static size_t search_next_word_pos(const UiState *ui) {
    size_t pos = ui->search_cursor;
    while (pos < ui->search_len && isspace((unsigned char)ui->search_buf[pos])) {
        pos = utf8_next_char(ui->search_buf, pos, ui->search_len);
    }
    while (pos < ui->search_len && !isspace((unsigned char)ui->search_buf[pos])) {
        pos = utf8_next_char(ui->search_buf, pos, ui->search_len);
    }
    return pos;
}

static void search_delete_prev_word(UiState *ui) {
    if (ui->search_sel_all) {
        ui->search_len = 0;
        ui->search_cursor = 0;
        ui->search_buf[0] = '\0';
        ui->search_sel_all = false;
        return;
    }
    if (ui->search_cursor == 0) return;
    size_t pos = search_prev_word_pos(ui);
    memmove(ui->search_buf + pos, ui->search_buf + ui->search_cursor,
            ui->search_len - ui->search_cursor + 1);
    ui->search_len -= (ui->search_cursor - pos);
    ui->search_cursor = pos;
}

static void search_delete_next_word(UiState *ui) {
    if (ui->search_sel_all) {
        ui->search_len = 0;
        ui->search_cursor = 0;
        ui->search_buf[0] = '\0';
        ui->search_sel_all = false;
        return;
    }
    if (ui->search_cursor >= ui->search_len) return;
    size_t pos = search_next_word_pos(ui);
    memmove(ui->search_buf + ui->search_cursor, ui->search_buf + pos,
            ui->search_len - pos + 1);
    ui->search_len -= (pos - ui->search_cursor);
}

static void execute_action(UiState *ui, KeyAction act) {
    switch (act) {
        case ACT_QUIT:
            wayland_request_quit(ui->wl);
            break;
        case ACT_PLAY_VIDEO:
            if (ui->selected_idx >= 0 && ui->cbs.on_activate_item) {
                ui->cbs.on_activate_item(ui->user_ctx, (size_t)ui->selected_idx);
            }
            break;
        case ACT_PLAY_PLAYLIST:
            if (ui->cbs.on_play_playlist) ui->cbs.on_play_playlist(ui->user_ctx);
            break;
        case ACT_DOWNLOAD_VIDEO:
            if (ui->cbs.on_download_video) ui->cbs.on_download_video(ui->user_ctx);
            break;
        case ACT_VIEW_USER_VIDEOS:
            if (ui->cbs.on_view_channel) ui->cbs.on_view_channel(ui->user_ctx);
            break;
        case ACT_VIEW_RECOMMENDED_VIDEOS:
            if (ui->cbs.on_view_recommended) ui->cbs.on_view_recommended(ui->user_ctx);
            break;
        case ACT_NEXT_PAGE:
            if (!ui->loading_more && ui->list.continuation_token && ui->cbs.on_next_page) {
                ui->loading_more = true;
                ui->cbs.on_next_page(ui->user_ctx);
            }
            break;
        case ACT_COPY_VIDEO_URL:
            copy_item_field(ui, 0);
            break;
        case ACT_COPY_VIDEO_TITLE:
            copy_item_field(ui, 1);
            break;
        case ACT_COPY_VIDEO_DESCRIPTION:
            copy_item_field(ui, 2);
            break;
        case ACT_SHOW_FAVORITES:
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            if (ui->cbs.on_show_favorites) ui->cbs.on_show_favorites(ui->user_ctx);
            break;
        case ACT_SHOW_FEED:
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            if (ui->cbs.on_show_feed) ui->cbs.on_show_feed(ui->user_ctx);
            break;
        case ACT_SHOW_HISTORY:
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            if (ui->cbs.on_show_history) ui->cbs.on_show_history(ui->user_ctx);
            break;
        case ACT_ADD_FAVORITES:
            if (ui->cbs.on_toggle_favorite) ui->cbs.on_toggle_favorite(ui->user_ctx);
            break;
        case ACT_SET_DARK_THEME:
            config_apply_theme(ui->cfg, "dark");
            wayland_set_opaque(ui->wl, ui->cfg->theme.base.bg.a == 255);
            ui_set_status(ui, "Theme: dark");
            break;
        case ACT_SET_LIGHT_THEME:
            config_apply_theme(ui->cfg, "light");
            wayland_set_opaque(ui->wl, ui->cfg->theme.base.bg.a == 255);
            ui_set_status(ui, "Theme: light");
            break;
        case ACT_SET_YUUKA_THEME:
            config_apply_theme(ui->cfg, "yuuka");
            wayland_set_opaque(ui->wl, ui->cfg->theme.base.bg.a == 255);
            ui_set_status(ui, "Theme: yuuka");
            break;
        case ACT_SET_CUSTOM_THEME:
            if (config_apply_theme(ui->cfg, "custom")) {
                wayland_set_opaque(ui->wl, ui->cfg->theme.base.bg.a == 255);
                ui_set_status(ui, "Theme: custom");
            } else {
                ui_set_status(ui, "Custom theme not configured or invalid");
            }
            break;
        case ACT_CLEAR_THUMBNAIL_CACHE:
            if (ui->cbs.on_clear_cache) ui->cbs.on_clear_cache(ui->user_ctx);
            break;
        case ACT_INC_LIST_SIZE:
            ui->cfg->playlist_width += 24;
            if (ui->cfg->playlist_width > 1200) ui->cfg->playlist_width = 1200;
            break;
        case ACT_DEC_LIST_SIZE:
            ui->cfg->playlist_width -= 24;
            if (ui->cfg->playlist_width < 200) ui->cfg->playlist_width = 200;
            break;
        case ACT_FOCUS_SEARCH_INPUT:
            ui->search_sel_all = (ui->search_len > 0);
            ui->search_cursor = ui->search_len;
            set_focus_zone(ui, FOCUS_SEARCH);
            break;
        case ACT_FOCUS_PLAYLIST:
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            break;
        case ACT_FOCUS_DETAIL: {
            FocusTarget targets[100];
            size_t n = focus_targets(ui, targets);
            ssize_t first = -1;
            for (size_t i = 0; i < n; i++) {
                if (targets[i].id >= HIT_ACT_PLAY || targets[i].id == HIT_DETAIL_DESCRIPTION) {
                    if (first < 0) first = (ssize_t)i;
                    if (targets[i].id == HIT_DETAIL_DESCRIPTION) { first = (ssize_t)i; break; }
                }
            }
            if (first >= 0) focus_target(ui, targets[first]);
            break;
        }
        case ACT_SHOW_SETTINGS:
            settings_open(ui);
            break;
        case ACT_NAV_BACK:
            if (ui->cbs.on_navigate_back) ui->cbs.on_navigate_back(ui->user_ctx);
            break;
        case ACT_TOGGLE_HELP:
            toggle_help_modal(ui, !ui->show_help);
            break;
        default:
            break;
    }
    wayland_request_redraw(ui->wl);
}

static void move_selection(UiState *ui, ssize_t delta) {
    if (ui->list.count == 0) return;
    ssize_t next = ui->selected_idx + delta;
    if (next < 0) next = 0;
    if ((size_t)next >= ui->list.count) next = (ssize_t)ui->list.count - 1;
    if (next != ui->selected_idx) {
        select_list_row(ui, (size_t)next);
    }
    Layout L;
    compute_layout(ui, &L);
    ensure_selected_visible(ui, &L);
    maybe_infinite_scroll(ui, &L);
    wayland_request_redraw(ui->wl);
}

static void scroll_desc(UiState *ui, double delta) {
    if (delta && ui->cbs.on_browse) ui->cbs.on_browse(ui->user_ctx);
    ui->desc_scroll_y += delta;
    if (ui->desc_scroll_y < 0.0) ui->desc_scroll_y = 0.0;
    if (ui->desc_scroll_y > ui->desc_max_scroll) ui->desc_scroll_y = ui->desc_max_scroll;
    if (ui->focus_id == HIT_DESC_LINK && !desc_link_visible(ui, ui->focus_link)) {
        set_focus_zone(ui, FOCUS_SEARCH);
    }
    wayland_request_redraw(ui->wl);
}

void ui_on_ime(void *ctx, const WaylandImeEvent *ev) {
    UiState *ui = ctx;
    if (!ui || !ev) return;

    if (ev->reset) {
        ime_clear_preedit(ui);
        wayland_request_redraw(ui->wl);
        return;
    }

    if (ui->focus_zone != FOCUS_SEARCH || ui->show_help ||
        ui->settings.mode != SETTINGS_CLOSED) {
        ime_clear_preedit(ui);
        return;
    }

    /* 1. Clear existing preedit string */
    ime_clear_preedit(ui);

    bool text_modified = false;
    bool has_commit = (ev->commit_text && ev->commit_text[0]);
    bool has_preedit = (ev->preedit_text && ev->preedit_text[0]);

    /* 2. Delete requested surrounding text (UTF-8 byte counts around cursor) */
    if (ev->delete_before > 0 || ev->delete_after > 0) {
        if (ui->search_sel_all) {
            ui->search_len = 0;
            ui->search_cursor = 0;
            ui->search_buf[0] = '\0';
            ui->search_sel_all = false;
            text_modified = true;
        }
        size_t before = ev->delete_before > ui->search_cursor ? ui->search_cursor : ev->delete_before;
        size_t after = ev->delete_after > (ui->search_len - ui->search_cursor)
                       ? (ui->search_len - ui->search_cursor) : ev->delete_after;
        size_t del_start = utf8_clamp_pos(ui->search_buf, ui->search_cursor - before, ui->search_len);
        size_t del_end = ui->search_cursor + after;
        while (del_end < ui->search_len && ((unsigned char)ui->search_buf[del_end] & 0xC0u) == 0x80u) {
            del_end++;
        }
        if (del_end > del_start) {
            memmove(ui->search_buf + del_start, ui->search_buf + del_end,
                    ui->search_len - del_end + 1);
            ui->search_len -= (del_end - del_start);
            ui->search_cursor = del_start;
            text_modified = true;
        }
    }

    /* 3. Insert committed UTF-8 string */
    if (has_commit) {
        char *clean = tt_strdup(ev->commit_text);
        if (clean) {
            for (char *p = clean; *p; p++) {
                if (*p == '\r' || *p == '\n') *p = ' ';
            }
            search_insert_utf8(ui, clean);
            free(clean);
            text_modified = true;
        }
    }

    /* 4. Sync updated surrounding text back to IME */
    if (text_modified) {
        notify_history_search(ui);
        ime_sync_surrounding(ui, false);
    }

    /* 5. Set new inline preedit string */
    if (has_preedit) {
        if (ui->search_sel_all) {
            ui->search_len = 0;
            ui->search_cursor = 0;
            ui->search_buf[0] = '\0';
            ui->search_sel_all = false;
            ime_sync_surrounding(ui, false);
        }
        ui->ime_preedit = tt_strdup(ev->preedit_text);
        if (ui->ime_preedit) {
            ui->ime_preedit_len = strlen(ui->ime_preedit);
            ui->ime_cursor_begin = ev->preedit_cursor_begin;
            ui->ime_cursor_end = ev->preedit_cursor_end;
        }
    }

    wayland_request_redraw(ui->wl);
}

void ui_on_key(void *ctx, uint32_t mods, xkb_keysym_t sym,
               const char *utf8, bool pressed) {
    UiState *ui = ctx;
    if (pressed && mods == 0 && sym == XKB_KEY_Escape)
        ui_clear_text_selection(ui);
    if (ui->settings.mode != SETTINGS_CLOSED) {
        settings_key(ui, mods, sym, utf8, pressed);
        return;
    }
    if (!pressed && ui->playing_key == sym) {
        if (!ui->show_help && !ui->ctx_menu.open && ui->focus_id == HIT_NOW_PLAYING &&
            ui->playing && ui->playing->session == ui->key_session)
            activate_control(ui, HIT_NOW_PLAYING);
        ui->playing_key = 0; ui->key_session = 0;
        return;
    }
    if (!pressed) return;
    if (!mods && !ui->show_help && !ui->ctx_menu.open && ui->focus_id == HIT_NOW_PLAYING &&
        (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter || sym == XKB_KEY_space)) {
        if (!ui->playing_key) {
            ui->playing_key = sym;
            ui->key_session = ui->playing ? ui->playing->session : 0;
        }
        return;
    }

    if (ui->show_help) {
        if (sym == XKB_KEY_Escape ||
            config_match_keybinding(ui->cfg, mods, sym) == ACT_TOGGLE_HELP) {
            toggle_help_modal(ui, false);
            wayland_request_redraw(ui->wl);
        } else if (mods == 0) {
            double line = fmin(ui->cfg->font_size * 1.6 + SP_SM, ui->help_body_height * 0.5);
            double page = ui->help_body_height - line;
            switch (sym) {
                case XKB_KEY_Up:        scroll_help(ui, -line); break;
                case XKB_KEY_Down:      scroll_help(ui, line); break;
                case XKB_KEY_Page_Up:   scroll_help(ui, -page); break;
                case XKB_KEY_Page_Down: scroll_help(ui, page); break;
                case XKB_KEY_Home:      scroll_help(ui, -ui->help_max_scroll); break;
                case XKB_KEY_End:       scroll_help(ui, ui->help_max_scroll); break;
                default: break;
            }
        }
        return;
    }

    KeyAction binding = config_match_keybinding(ui->cfg, mods, sym);
    bool tab = (sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab) && !(mods & ~TT_MOD_SHIFT);
    bool reverse = sym == XKB_KEY_ISO_Left_Tab || (mods & TT_MOD_SHIFT);
    bool activate_key = mods == 0 && (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter || sym == XKB_KEY_space);
    if (ui->ctx_menu.open) {
        CtxMenu *m = &ui->ctx_menu;
        bool handled = sym == XKB_KEY_Escape || tab || (mods == 0 &&
            (sym == XKB_KEY_Up || sym == XKB_KEY_Down || sym == XKB_KEY_Home ||
             sym == XKB_KEY_End || activate_key));
        ui->keyboard_hints = true;
        if (sym == XKB_KEY_Escape || tab) {
            m->open = false;
            if (tab) traverse_focus(ui, reverse);
        } else if (mods == 0 && m->count) {
            if (sym == XKB_KEY_Up) m->keyboard_idx = (m->keyboard_idx + m->count - 1) % m->count;
            else if (sym == XKB_KEY_Down) m->keyboard_idx = (m->keyboard_idx + 1) % m->count;
            else if (sym == XKB_KEY_Home) m->keyboard_idx = 0;
            else if (sym == XKB_KEY_End) m->keyboard_idx = m->count - 1;
            else if (activate_key) {
                CtxAction action = m->actions[m->keyboard_idx];
                m->open = false;
                execute_ctx_action(ui, action);
            }
        }
        if (!handled && (binding == ACT_QUIT || binding == ACT_TOGGLE_HELP)) execute_action(ui, binding);
        wayland_request_redraw(ui->wl);
        return;
    }
    if (tab) { traverse_focus(ui, reverse); return; }
    if (binding != ACT_NONE && sym == XKB_KEY_F10) {
        execute_action(ui, binding);
        return;
    }
    if (binding == ACT_NONE && sym == XKB_KEY_F10 && mods == TT_MOD_SHIFT &&
        (ui->focus_zone == FOCUS_DETAIL || ui->focus_id == HIT_LIST_AREA ||
         (ui->focus_zone == FOCUS_LIST && ui->focus_id == HIT_NONE))) {
        const MediaItem *it = ui->focus_zone == FOCUS_DETAIL ? ui_get_detail_item(ui) :
            ui->selected_idx >= 0 && (size_t)ui->selected_idx < ui->list.count ? &ui->list.items[ui->selected_idx] : NULL;
        Layout l; compute_layout(ui, &l);
        if (it) build_ctx_menu(ui, it, ui->focus_zone == FOCUS_DETAIL ? l.right_pane.x + SP_LG : l.list_area.x,
            ui->focus_zone == FOCUS_DETAIL ? l.right_pane.y + SP_LG :
            fmax(l.list_area.y, fmin(l.list_area.y + l.list_area.h,
                l.list_area.y + ui->selected_idx * row_height(ui) - ui->list_scroll_y)),
            ui->focus_zone == FOCUS_DETAIL);
        wayland_request_redraw(ui->wl);
        return;
    }
    if (ui->restore_focus_pending) return;
    bool valid = !activate_key || validate_focus(ui);
    if (activate_key && ui->focus_id != HIT_NONE && ui->focus_id != HIT_SEARCH_BOX &&
        ui->focus_id != HIT_CHANNEL_SEARCH_BOX &&
        ui->focus_id != HIT_LIST_AREA && ui->focus_id != HIT_DETAIL_DESCRIPTION) {
        if (valid) {
            if (ui->focus_id == HIT_DESC_LINK) {
                if (desc_link_visible(ui, ui->focus_link)) open_desc_link_index(ui, ui->focus_link);
            }
            else activate_control(ui, ui->focus_id);
        }
        return;
    }
    if (!valid && activate_key) return;

    if (ui->focus_zone == FOCUS_SEARCH) {
        if (sym == XKB_KEY_Escape) {
            ui->search_sel_all = false;
            if (ui->editing_channel) close_channel_search(ui, true);
            else set_focus_zone(ui, FOCUS_LIST);
            wayland_request_redraw(ui->wl);
            return;
        }
        if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
            ime_commit_preedit_locally(ui);
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            if (ui->view_kind == UI_VIEW_HISTORY && !(mods & TT_MOD_CTRL)) {
                notify_history_search(ui);
            } else {
                submit_search(ui, (mods & TT_MOD_CTRL) != 0);
            }
            wayland_request_redraw(ui->wl);
            return;
        }
        if (sym == XKB_KEY_Down && (mods == 0) && ui->list.count > 0) {
            ui->search_sel_all = false;
            set_focus_zone(ui, FOCUS_LIST);
            if (ui->selected_idx < 0) select_list_row(ui, 0);
            wayland_request_redraw(ui->wl);
            return;
        }
        if ((mods & TT_MOD_CTRL) && (sym == XKB_KEY_a || sym == XKB_KEY_A)) {
            ime_commit_preedit_locally(ui);
            ui->search_sel_all = (ui->search_len > 0);
            ui->search_cursor = ui->search_len;
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if ((mods & TT_MOD_CTRL) && (sym == XKB_KEY_c || sym == XKB_KEY_C)) {
            if (ui->search_len > 0) wayland_clipboard_copy(ui->wl, ui->search_buf);
            return;
        }
        if ((mods & TT_MOD_CTRL) && (sym == XKB_KEY_x || sym == XKB_KEY_X)) {
            ime_commit_preedit_locally(ui);
            if (ui->search_len > 0) {
                wayland_clipboard_copy(ui->wl, ui->search_buf);
                ui->search_len = 0;
                ui->search_cursor = 0;
                ui->search_buf[0] = '\0';
                ui->search_sel_all = false;
                notify_history_search(ui);
                ime_sync_surrounding(ui, true);
                wayland_request_redraw(ui->wl);
            }
            return;
        }
        if ((mods & TT_MOD_CTRL) && (sym == XKB_KEY_v || sym == XKB_KEY_V)) {
            ime_clear_preedit(ui);
            char *pasted = wayland_clipboard_paste(ui->wl);
            if (pasted) {
                for (char *p = pasted; *p; p++) {
                    if (*p == '\r' || *p == '\n') *p = ' ';
                }
                search_insert_utf8(ui, pasted);
                free(pasted);
                ime_sync_surrounding(ui, true);
                wayland_request_redraw(ui->wl);
            }
            return;
        }
        if ((mods & TT_MOD_CTRL) && (sym == XKB_KEY_u || sym == XKB_KEY_U)) {
            ime_clear_preedit(ui);
            if (ui->search_sel_all) {
                ui->search_len = 0;
                ui->search_cursor = 0;
                ui->search_buf[0] = '\0';
                ui->search_sel_all = false;
            } else if (ui->search_cursor > 0) {
                memmove(ui->search_buf, ui->search_buf + ui->search_cursor,
                        ui->search_len - ui->search_cursor + 1);
                ui->search_len -= ui->search_cursor;
                ui->search_cursor = 0;
            }
            notify_history_search(ui);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if ((mods & TT_MOD_CTRL) && (sym == XKB_KEY_k || sym == XKB_KEY_K)) {
            ime_clear_preedit(ui);
            if (ui->search_sel_all) {
                ui->search_len = 0;
                ui->search_cursor = 0;
                ui->search_buf[0] = '\0';
                ui->search_sel_all = false;
            } else if (ui->search_cursor < ui->search_len) {
                ui->search_len = ui->search_cursor;
                ui->search_buf[ui->search_len] = '\0';
            }
            notify_history_search(ui);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if (((mods & TT_MOD_CTRL) && sym == XKB_KEY_BackSpace) ||
            ((mods & TT_MOD_CTRL) && (sym == XKB_KEY_w || sym == XKB_KEY_W))) {
            ime_clear_preedit(ui);
            search_delete_prev_word(ui);
            notify_history_search(ui);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if ((mods & TT_MOD_CTRL) && sym == XKB_KEY_Delete) {
            ime_clear_preedit(ui);
            search_delete_next_word(ui);
            notify_history_search(ui);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if ((mods & TT_MOD_CTRL) && sym == XKB_KEY_Left) {
            ime_commit_preedit_locally(ui);
            ui->search_sel_all = false;
            ui->search_cursor = search_prev_word_pos(ui);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if ((mods & TT_MOD_CTRL) && sym == XKB_KEY_Right) {
            ime_commit_preedit_locally(ui);
            ui->search_sel_all = false;
            ui->search_cursor = search_next_word_pos(ui);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if ((mods != 0 && (mods & ~TT_MOD_SHIFT) != 0) ||
            (sym >= XKB_KEY_F1 && sym <= XKB_KEY_F12)) {
            KeyAction act = config_match_keybinding(ui->cfg, mods, sym);
            if (act != ACT_NONE) {
                execute_action(ui, act);
                return;
            }
        }
        if (sym == XKB_KEY_BackSpace) {
            if (ui->search_sel_all) {
                ui->search_len = 0;
                ui->search_cursor = 0;
                ui->search_buf[0] = '\0';
                ui->search_sel_all = false;
            } else if (ui->search_cursor > 0) {
                size_t prev = utf8_prev_char(ui->search_buf, ui->search_cursor);
                memmove(ui->search_buf + prev, ui->search_buf + ui->search_cursor,
                        ui->search_len - ui->search_cursor + 1);
                ui->search_len -= (ui->search_cursor - prev);
                ui->search_cursor = prev;
            }
            notify_history_search(ui);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if (sym == XKB_KEY_Delete) {
            if (ui->search_sel_all) {
                ui->search_len = 0;
                ui->search_cursor = 0;
                ui->search_buf[0] = '\0';
                ui->search_sel_all = false;
            } else if (ui->search_cursor < ui->search_len) {
                size_t next = utf8_next_char(ui->search_buf, ui->search_cursor, ui->search_len);
                memmove(ui->search_buf + ui->search_cursor, ui->search_buf + next,
                        ui->search_len - next + 1);
                ui->search_len -= (next - ui->search_cursor);
            }
            notify_history_search(ui);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if (sym == XKB_KEY_Left) {
            ui->search_sel_all = false;
            ui->search_cursor = utf8_prev_char(ui->search_buf, ui->search_cursor);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if (sym == XKB_KEY_Right) {
            ui->search_sel_all = false;
            ui->search_cursor = utf8_next_char(ui->search_buf, ui->search_cursor, ui->search_len);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if (sym == XKB_KEY_Home) {
            ui->search_sel_all = false;
            ui->search_cursor = 0;
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if (sym == XKB_KEY_End) {
            ui->search_sel_all = false;
            ui->search_cursor = ui->search_len;
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        if (utf8 && utf8[0] && (unsigned char)utf8[0] >= 0x20 && utf8[0] != 0x7f &&
            (mods & (TT_MOD_CTRL | TT_MOD_ALT | TT_MOD_SUPER)) == 0) {
            search_insert_utf8(ui, utf8);
            ime_sync_surrounding(ui, true);
            wayland_request_redraw(ui->wl);
            return;
        }
        return;
    }

    KeyAction act = config_match_keybinding(ui->cfg, mods, sym);
    if (act != ACT_NONE) {
        execute_action(ui, act);
        return;
    }

    if (ui->focus_zone == FOCUS_DETAIL &&
        (mods & TT_MOD_CTRL) && (sym == XKB_KEY_c || sym == XKB_KEY_C)) {
        copy_text_selection(ui);
        return;
    }

    if (ui->focus_zone == FOCUS_DETAIL) {
        Layout L;
        compute_layout(ui, &L);
        double page_step = L.desc_area.h > 40.0 ? L.desc_area.h * 0.85 : 160.0;
        double line_step = ui->cfg->font_size * 2.5;
        if (sym == XKB_KEY_Up || sym == XKB_KEY_k || sym == XKB_KEY_K) scroll_desc(ui, -line_step);
        else if (sym == XKB_KEY_Down || sym == XKB_KEY_j || sym == XKB_KEY_J) scroll_desc(ui, line_step);
        else if (sym == XKB_KEY_Page_Up) scroll_desc(ui, -page_step);
        else if (sym == XKB_KEY_Page_Down) scroll_desc(ui, page_step);
        else if (sym == XKB_KEY_Home) scroll_desc(ui, -ui->desc_max_scroll - 1.0);
        else if (sym == XKB_KEY_End) scroll_desc(ui, ui->desc_max_scroll + 1.0);
        return;
    }

    if (ui->focus_id != HIT_LIST_AREA && ui->focus_id != HIT_NONE) return;
    if ((mods & TT_MOD_SHIFT) && (sym == XKB_KEY_Up || sym == XKB_KEY_K || sym == XKB_KEY_k)) {
        scroll_desc(ui, -ui->cfg->font_size * 3.0);
    } else if ((mods & TT_MOD_SHIFT) && (sym == XKB_KEY_Down || sym == XKB_KEY_J || sym == XKB_KEY_j)) {
        scroll_desc(ui, ui->cfg->font_size * 3.0);
    } else if (sym == XKB_KEY_Up || sym == XKB_KEY_k || sym == XKB_KEY_K) {
        move_selection(ui, -1);
    } else if (sym == XKB_KEY_Down || sym == XKB_KEY_j || sym == XKB_KEY_J) {
        move_selection(ui, 1);
    } else if (sym == XKB_KEY_Page_Up) {
        move_selection(ui, -8);
    } else if (sym == XKB_KEY_Page_Down) {
        move_selection(ui, 8);
    } else if (sym == XKB_KEY_Home) {
        move_selection(ui, -(ssize_t)ui->list.count);
    } else if (sym == XKB_KEY_End) {
        move_selection(ui, (ssize_t)ui->list.count);
    }
}

bool ui_can_escape_internally(const UiState *ui) {
    if (!ui) return false;
    if (ui->show_help || ui->ctx_menu.open || ui->settings.mode != SETTINGS_CLOSED) return true;
    if (ui->channel_search_open && search_focused(ui, true)) return true;
    if (ui->focus_zone == FOCUS_SEARCH &&
        (ui->search_len > 0 || ui->ime_preedit_len > 0 || ui->list.count > 0)) {
        return true;
    }
    return false;
}

void ui_release_hidden_caches(UiState *ui) {
    if (!ui) return;
    text_cache_clear(ui->text_cache);
    detail_layout_cache_clear(ui);
    thumb_cache_flush_ram(ui->thumbs);
    str_list_free(&ui->inflight_keys, &ui->inflight_count, &ui->inflight_cap);
    str_list_free(&ui->failed_keys, &ui->failed_count, &ui->failed_cap);
}
