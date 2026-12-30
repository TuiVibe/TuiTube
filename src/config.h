#ifndef TUITUBE_CONFIG_H
#define TUITUBE_CONFIG_H

#include "tt_keysyms.h"
#include "util.h"

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
} ColorRGBA;

typedef struct {
    ColorRGBA fg;
    ColorRGBA bg;
} ThemePair;

typedef struct {
    ThemePair base;
    ThemePair text_normal;
    ThemePair text_hover;
    ThemePair text_pressed;
    ThemePair text_selected;
    ThemePair elem_normal;
    ThemePair elem_hover;
    ThemePair elem_pressed;
    ThemePair elem_selected;
    ThemePair scrollbar_normal;
    ThemePair scrollbar_hover;
    ThemePair scrollbar_pressed;
    ThemePair scrollbar_selected;
} Theme;

typedef enum {
    ACT_NONE = 0,
    ACT_QUIT,
    ACT_PLAY_VIDEO,
    ACT_DOWNLOAD_VIDEO,
    ACT_VIEW_USER_VIDEOS,
    ACT_VIEW_RECOMMENDED_VIDEOS,
    ACT_NEXT_PAGE,
    ACT_COPY_VIDEO_URL,
    ACT_COPY_VIDEO_TITLE,
    ACT_COPY_VIDEO_DESCRIPTION,
    ACT_SHOW_FAVORITES,
    ACT_SHOW_FEED,
    ACT_SHOW_HISTORY,
    ACT_ADD_FAVORITES,
    ACT_SET_DARK_THEME,
    ACT_SET_LIGHT_THEME,
    ACT_SET_YUUKA_THEME,
    ACT_SET_CUSTOM_THEME,
    ACT_CLEAR_THUMBNAIL_CACHE,
    ACT_INC_LIST_SIZE,
    ACT_DEC_LIST_SIZE,
    ACT_FOCUS_SEARCH_INPUT,
    ACT_FOCUS_PLAYLIST,
    ACT_NAV_BACK,
    ACT_TOGGLE_HELP,
    ACT_PLAY_PLAYLIST,
    ACT_SHOW_SETTINGS,
    ACT_FOCUS_DETAIL
} KeyAction;

enum {
    TT_MOD_CTRL  = 1u << 0,
    TT_MOD_SHIFT = 1u << 1,
    TT_MOD_ALT   = 1u << 2,
    TT_MOD_SUPER = 1u << 3
};

typedef struct {
    KeyAction action;
    uint32_t mods;
    xkb_keysym_t keysym;
} KeyBinding;

typedef enum {
    SPONSORBLOCK_OFF,
    SPONSORBLOCK_MANUAL,
    SPONSORBLOCK_AUTO
} SponsorBlockMode;

typedef enum {
    CONFIG_SOURCE_DEFAULTS, CONFIG_SOURCE_STANDARD, CONFIG_SOURCE_EXPLICIT,
    CONFIG_SOURCE_PORTABLE, CONFIG_SOURCE_OVERRIDE,
    CONFIG_SOURCE_FALLBACK
} ConfigSource;

#define CONFIG_DEFAULT_SCALE 0.0
#define CONFIG_DEFAULT_FONT_SIZE 13
#define CONFIG_DEFAULT_THEME "dark"
#define CONFIG_DEFAULT_THUMB_SIZE 72
#define CONFIG_DEFAULT_DIM_WATCHED true
#define CONFIG_DEFAULT_INFINITE_SCROLL false
#define CONFIG_DEFAULT_EXTRA_METADATA false
#define CONFIG_DEFAULT_SINGLE_CLICK false
#define CONFIG_DEFAULT_SAVE_HISTORY true
#define CONFIG_DEFAULT_SPONSORBLOCK SPONSORBLOCK_AUTO

#define CONFIG_DEFAULT_HIDE_SHORTS false
#define CONFIG_DEFAULT_FEED_HIDE_SHORTS false
#define CONFIG_DEFAULT_HIDE_MEMBERS_ONLY true
#define CONFIG_DEFAULT_ORIGINAL_TITLES true
#define CONFIG_DEFAULT_ALLOW_HDR false
#define CONFIG_DEFAULT_REUSE_PLAYER true
#define CONFIG_DEFAULT_FEED_AGE "1 month"
#define CONFIG_DEFAULT_FEED_LIMIT 15

typedef enum {
    SETTING_THEME, SETTING_SCALE, SETTING_FONT, SETTING_THUMB, SETTING_FORMAT,
    SETTING_SPONSOR, SETTING_HISTORY, SETTING_INFINITE, SETTING_DIM,
    SETTING_METADATA, SETTING_SINGLE_CLICK,
    SETTING_HIDE_SHORTS, SETTING_FEED_HIDE_SHORTS, SETTING_HIDE_MEMBERS_ONLY,
    SETTING_ORIGINAL_TITLES, SETTING_ALLOW_HDR, SETTING_REUSE_PLAYER,
    SETTING_FEED_AGE, SETTING_FEED_LIMIT,
    SETTING_FEED_RSS, SETTING_PLAYBACK_OSD, SETTING_AUTO_RETRY,
    SETTING_COUNT
} SettingField;
_Static_assert(SETTING_COUNT <= sizeof(unsigned) * CHAR_BIT, "Settings field mask overflow");

typedef struct {
    const char *source, *destination;
    TtFileIdentity source_id, destination_id;
    bool create;
} ConfigSavePlan;

typedef struct {
    /* Borrowed inputs, consumed synchronously only for changed fields.
     * Owned committed strings are copied before replacing the file. */
    const char *max_feed_age;
    int max_feed_videos_per_channel;
    bool hide_shorts, feed_hide_shorts, hide_members_only, original_titles, allow_hdr, reuse_player;
    const char *video_format;
    SponsorBlockMode sponsorblock;
    bool save_history;
    bool feed_use_rss;
    bool mpv_playback_osd, mpv_auto_retry;
} ConfigPendingSettings;

typedef enum { CONFIG_SAVE_ERROR, CONFIG_SAVE_CONFIRM, CONFIG_SAVE_OK } ConfigSaveResult;

typedef struct {
    char *language;
    char *region;
    char resolved_hl[16];
    char resolved_gl[8];
    double scale;
    char *font;
    int font_size;
    int thumb_size;
    int playlist_width;
    char *player_path;
    bool reuse_player;
    bool autoplay;
    bool mpv_auto_import;
    bool mpv_playback_osd;
    bool mpv_auto_retry;
    SponsorBlockMode sponsorblock;
    char sponsorblock_key[48];
    char *ytdlp_path;
    bool has_ytdlp_path;
    char *video_format;
    bool has_video_format;
    char *sub_language;
    bool has_sub_language;
    char *theme_name;
    char *theme_path;
    bool single_click_select;
    bool show_extra_metadata;
    bool infinite_scroll;
    bool save_history;
    bool dim_watched_videos;
    bool feed_use_rss;
    int max_feed_videos_per_channel;
    char *max_feed_age;
    int64_t max_feed_age_sec;
    bool allow_hdr;
    bool all_codecs;
    bool hide_members_only;
    bool hide_shorts;
    bool feed_hide_shorts;
    bool original_titles;
    char *download_dir;

    KeyBinding *key_bindings;
    size_t key_binding_count;

    char config_dir[PATH_MAX];
    char config_file_dir[PATH_MAX];
    char cache_dir[PATH_MAX];
    bool portable_mode;
    Theme theme;
    ConfigSource source_kind, standard_source_kind;
    char *source_path;
    char *save_path;
    struct yyjson_doc *settings_baseline;
    bool source_invalid;
} TuiTubeConfig;

void theme_init_builtin(Theme *t, const char *name);
bool theme_load_file(Theme *t, const char *path);
double theme_contrast_ratio(ColorRGBA fg, ColorRGBA bg);

KeyAction config_action_from_string(const char *s);
bool config_mods_from_string(const char *s, uint32_t *out_mods);
bool config_key_from_string(const char *s, xkb_keysym_t *out_sym);
KeyAction config_match_keybinding(const TuiTubeConfig *cfg, uint32_t mods, xkb_keysym_t sym);
bool config_format_action_shortcut(const TuiTubeConfig *cfg, KeyAction act, char *out, size_t out_cap);
/* False means unbound or insufficient capacity; output contains only complete chords. */
bool config_format_action_aliases(const TuiTubeConfig *cfg, KeyAction act, char *out, size_t out_cap);
bool config_mpv_key_name(xkb_keysym_t sym, char *out, size_t out_cap);
bool config_build_mpv_overlay_section(const TuiTubeConfig *cfg,
                                      const char *client_name,
                                      const char *close_win_cmd,
                                      StrBuf *out);

void config_init_defaults(TuiTubeConfig *cfg);
void config_resolve_locale(TuiTubeConfig *cfg);
bool config_load(TuiTubeConfig *cfg, const char *cli_config_dir);
bool config_load_from(TuiTubeConfig *cfg, const char *cli_config_dir,
                      const char *override_config_file);
bool config_apply_theme(TuiTubeConfig *cfg, const char *theme_name);
bool config_settings_theme_locked(const TuiTubeConfig *cfg);
double config_effective_ui_scale(const TuiTubeConfig *cfg);
char *config_resolve_asset_path(const TuiTubeConfig *cfg, const char *rel_or_abs);
char *config_resolve_download_dir(const TuiTubeConfig *cfg);
bool config_save_autoplay(const TuiTubeConfig *cfg);
bool config_settings_plan(const TuiTubeConfig *cfg, ConfigSavePlan *plan,
                          char *error, size_t error_cap);
ConfigSaveResult config_save_settings(TuiTubeConfig *cfg, unsigned changed,
                                      const ConfigPendingSettings *pending,
                                      ConfigSavePlan *plan, char *error, size_t error_cap);
bool config_edit_settings(const TuiTubeConfig *cfg, unsigned changed,
                          const char *raw, size_t len, StrBuf *out,
                          char *error, size_t error_cap);
void config_free(TuiTubeConfig *cfg);

#endif
