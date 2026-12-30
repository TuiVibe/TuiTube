#include "config.h"
#include "util.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

static ThemePair make_pair(uint8_t fr, uint8_t fg, uint8_t fb, uint8_t fa,
                           uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba) {
    ThemePair p;
    p.fg = (ColorRGBA){fr, fg, fb, fa};
    p.bg = (ColorRGBA){br, bg, bb, ba};
    return p;
}

static double linearize_srgb(double s) {
    return (s <= 0.04045) ? (s / 12.92) : pow((s + 0.055) / 1.055, 2.4);
}

double theme_contrast_ratio(ColorRGBA fg, ColorRGBA bg) {
    double br = bg.r / 255.0;
    double bg_g = bg.g / 255.0;
    double bb = bg.b / 255.0;

    double fa = fg.a / 255.0;
    double fr = (fg.r / 255.0) * fa + br * (1.0 - fa);
    double fg_g = (fg.g / 255.0) * fa + bg_g * (1.0 - fa);
    double fb = (fg.b / 255.0) * fa + bb * (1.0 - fa);

    double l_fg = 0.2126 * linearize_srgb(fr) + 0.7152 * linearize_srgb(fg_g) + 0.0722 * linearize_srgb(fb);
    double l_bg = 0.2126 * linearize_srgb(br) + 0.7152 * linearize_srgb(bg_g) + 0.0722 * linearize_srgb(bb);

    double hi = l_fg > l_bg ? l_fg : l_bg;
    double lo = l_fg > l_bg ? l_bg : l_fg;
    return (hi + 0.05) / (lo + 0.05);
}

void theme_init_builtin(Theme *t, const char *name) {
    if (!t) return;
    if (name && tt_strcasecmp(name, "light") == 0) {
        t->base               = make_pair( 68,  75,  90, 255, 241, 244, 249, 255);
        t->text_normal        = make_pair( 23,  27,  36, 255, 255, 255, 255, 255);
        t->text_hover         = make_pair( 17,  20,  28, 255, 235, 240, 248, 255);
        t->text_pressed       = make_pair( 12,  14,  20, 255, 218, 226, 240, 255);
        t->text_selected      = make_pair(255, 255, 255, 255,  29,  92, 180, 255);
        t->elem_normal        = make_pair( 30,  35,  46, 255, 230, 235, 243, 255);
        t->elem_hover         = make_pair( 18,  22,  30, 255, 214, 222, 236, 255);
        t->elem_pressed       = make_pair( 12,  15,  22, 255, 196, 207, 226, 255);
        t->elem_selected      = make_pair(255, 255, 255, 255,  29,  92, 180, 255);
        t->scrollbar_normal   = make_pair(100, 110, 128, 255, 230, 235, 243, 255);
        t->scrollbar_hover    = make_pair( 76,  86, 104, 255, 222, 228, 238, 255);
        t->scrollbar_pressed  = make_pair( 54,  62,  78, 255, 214, 222, 236, 255);
        t->scrollbar_selected = make_pair( 29,  92, 180, 255, 214, 222, 236, 255);
    } else if (name && tt_strcasecmp(name, "yuuka") == 0) {
        t->base               = make_pair( 58,  66, 102, 255, 218, 225, 244, 255);
        t->text_normal        = make_pair( 28,  32,  50, 255, 244, 247, 253, 255);
        t->text_hover         = make_pair( 20,  24,  40, 255, 228, 234, 249, 255);
        t->text_pressed       = make_pair( 16,  18,  32, 255, 206, 215, 239, 255);
        t->text_selected      = make_pair(255, 255, 255, 255,  72,  88, 152, 255);
        t->elem_normal        = make_pair( 36,  42,  68, 255, 232, 237, 250, 255);
        t->elem_hover         = make_pair( 24,  30,  52, 255, 212, 220, 243, 255);
        t->elem_pressed       = make_pair( 18,  22,  40, 255, 190, 201, 232, 255);
        t->elem_selected      = make_pair(255, 255, 255, 255,  72,  88, 152, 255);
        t->scrollbar_normal   = make_pair( 92, 104, 148, 255, 226, 232, 246, 255);
        t->scrollbar_hover    = make_pair( 72,  84, 128, 255, 216, 224, 242, 255);
        t->scrollbar_pressed  = make_pair( 54,  66, 108, 255, 206, 216, 238, 255);
        t->scrollbar_selected = make_pair( 72,  88, 152, 255, 206, 216, 238, 255);
    } else if (name && tt_strcasecmp(name, "catppuccin-mocha") == 0) {
        /* Official Mocha palette: https://github.com/catppuccin/palette */
        t->base               = make_pair(186, 194, 222, 255,  24,  24,  37, 255);
        t->text_normal        = make_pair(205, 214, 244, 255,  30,  30,  46, 255);
        t->text_hover         = make_pair(205, 214, 244, 255,  49,  50,  68, 255);
        t->text_pressed       = make_pair(205, 214, 244, 255,  69,  71,  90, 255);
        t->text_selected      = make_pair( 17,  17,  27, 255, 203, 166, 247, 255);
        t->elem_normal        = make_pair(205, 214, 244, 255,  49,  50,  68, 255);
        t->elem_hover         = make_pair(205, 214, 244, 255,  69,  71,  90, 255);
        t->elem_pressed       = make_pair(205, 214, 244, 255,  88,  91, 112, 255);
        t->elem_selected      = make_pair( 17,  17,  27, 255, 203, 166, 247, 255);
        t->scrollbar_normal   = make_pair(127, 132, 156, 255,  24,  24,  37, 255);
        t->scrollbar_hover    = make_pair(147, 153, 178, 255,  30,  30,  46, 255);
        t->scrollbar_pressed  = make_pair(186, 194, 222, 255,  49,  50,  68, 255);
        t->scrollbar_selected = make_pair(203, 166, 247, 255,  49,  50,  68, 255);
    } else {
        /* Default: "dark" (Cinema Dark) */
        t->base               = make_pair(166, 174, 194, 255,  15,  17,  23, 255);
        t->text_normal        = make_pair(236, 240, 248, 255,  22,  25,  34, 255);
        t->text_hover         = make_pair(248, 250, 255, 255,  34,  39,  54, 255);
        t->text_pressed       = make_pair(255, 255, 255, 255,  44,  51,  70, 255);
        t->text_selected      = make_pair(255, 255, 255, 255,  37,  84, 199, 255);
        t->elem_normal        = make_pair(226, 232, 244, 255,  30,  35,  48, 255);
        t->elem_hover         = make_pair(248, 250, 255, 255,  45,  52,  70, 255);
        t->elem_pressed       = make_pair(255, 255, 255, 255,  58,  67,  90, 255);
        t->elem_selected      = make_pair(255, 255, 255, 255,  37,  84, 199, 255);
        t->scrollbar_normal   = make_pair(118, 128, 150, 255,  20,  23,  32, 255);
        t->scrollbar_hover    = make_pair(154, 165, 190, 255,  24,  28,  38, 255);
        t->scrollbar_pressed  = make_pair(192, 202, 224, 255,  28,  33,  45, 255);
        t->scrollbar_selected = make_pair( 88, 140, 244, 255,  28,  33,  45, 255);
    }
}

/* Compare in the JSON storage type before narrowing; real settings truncate. */
static int bounded_number(yyjson_val *v, int lo, int hi) {
    if (yyjson_is_uint(v)) {
        uint64_t n = yyjson_get_uint(v);
        return n > (uint64_t)hi ? hi : n < (uint64_t)lo ? lo : (int)n;
    }
    if (yyjson_is_sint(v)) {
        int64_t n = yyjson_get_sint(v);
        return n > hi ? hi : n < lo ? lo : (int)n;
    }
    double n = yyjson_get_real(v);
    if (!isfinite(n)) return lo;
    return n > hi ? hi : n < lo ? lo : (int)n;
}

static bool parse_theme_pair(yyjson_val *obj, const char *key, ThemePair *out) {
    yyjson_val *arr = yyjson_obj_get(obj, key);
    if (!arr || !yyjson_is_arr(arr) || yyjson_arr_size(arr) < 8) return false;
    uint8_t vals[8];
    for (size_t i = 0; i < 8; i++) {
        yyjson_val *elem = yyjson_arr_get(arr, i);
        if (!elem || !yyjson_is_int(elem)) return false;
        vals[i] = (uint8_t)bounded_number(elem, 0, 255);
    }
    *out = make_pair(vals[0], vals[1], vals[2], vals[3],
                     vals[4], vals[5], vals[6], vals[7]);
    return true;
}

bool theme_load_file(Theme *t, const char *path) {
    if (!t || !path || !path[0]) return false;
    size_t len = 0;
    char *raw = tt_read_file(path, &len);
    if (!raw) return false;

    yyjson_read_flag flags = YYJSON_READ_ALLOW_TRAILING_COMMAS | YYJSON_READ_ALLOW_COMMENTS;
    yyjson_doc *doc = yyjson_read_opts(raw, len, flags, NULL, NULL);
    free(raw);
    if (!doc) return false;

    yyjson_val *root = yyjson_doc_get_root(doc);
    if (!root || !yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        return false;
    }

    int parsed = 0;
    parsed += parse_theme_pair(root, "base", &t->base);
    parsed += parse_theme_pair(root, "text_normal", &t->text_normal);
    parsed += parse_theme_pair(root, "text_hover", &t->text_hover);
    parsed += parse_theme_pair(root, "text_pressed", &t->text_pressed);
    parsed += parse_theme_pair(root, "text_selected", &t->text_selected);
    parsed += parse_theme_pair(root, "elem_normal", &t->elem_normal);
    parsed += parse_theme_pair(root, "elem_hover", &t->elem_hover);
    parsed += parse_theme_pair(root, "elem_pressed", &t->elem_pressed);
    parsed += parse_theme_pair(root, "elem_selected", &t->elem_selected);
    parsed += parse_theme_pair(root, "scrollbar_normal", &t->scrollbar_normal);
    parsed += parse_theme_pair(root, "scrollbar_hover", &t->scrollbar_hover);
    parsed += parse_theme_pair(root, "scrollbar_pressed", &t->scrollbar_pressed);
    parsed += parse_theme_pair(root, "scrollbar_selected", &t->scrollbar_selected);

    yyjson_doc_free(doc);
    return parsed > 0;
}

KeyAction config_action_from_string(const char *s) {
    if (!s) return ACT_NONE;
    static const struct { const char *name; KeyAction act; } map[] = {
        {"quit", ACT_QUIT},
        {"play_video", ACT_PLAY_VIDEO},
        {"download_video", ACT_DOWNLOAD_VIDEO},
        {"view_user_videos", ACT_VIEW_USER_VIDEOS},
        {"view_recommended_videos", ACT_VIEW_RECOMMENDED_VIDEOS},
        {"next_page", ACT_NEXT_PAGE},
        {"copy_video_url", ACT_COPY_VIDEO_URL},
        {"copy_video_title", ACT_COPY_VIDEO_TITLE},
        {"copy_video_description", ACT_COPY_VIDEO_DESCRIPTION},
        {"show_favorites", ACT_SHOW_FAVORITES},
        {"show_feed", ACT_SHOW_FEED},
        {"show_history", ACT_SHOW_HISTORY},
        {"add_favorites", ACT_ADD_FAVORITES},
        {"set_dark_theme", ACT_SET_DARK_THEME},
        {"set_light_theme", ACT_SET_LIGHT_THEME},
        {"set_yuuka_theme", ACT_SET_YUUKA_THEME},
        {"set_custom_theme", ACT_SET_CUSTOM_THEME},
        {"clear_thumbnail_cache", ACT_CLEAR_THUMBNAIL_CACHE},
        {"inc_list_size", ACT_INC_LIST_SIZE},
        {"dec_list_size", ACT_DEC_LIST_SIZE},
        {"focus_search_input", ACT_FOCUS_SEARCH_INPUT},
        {"focus_playlist", ACT_FOCUS_PLAYLIST},
        {"navigate_back", ACT_NAV_BACK},
        {"toggle_help", ACT_TOGGLE_HELP},
        {"play_playlist", ACT_PLAY_PLAYLIST},
        {"show_settings", ACT_SHOW_SETTINGS},
        {"focus_detail", ACT_FOCUS_DETAIL},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (strcmp(s, map[i].name) == 0) return map[i].act;
    }
    return ACT_NONE;
}

bool config_mods_from_string(const char *s, uint32_t *out_mods) {
    if (!out_mods) return false;
    *out_mods = 0;
    if (!s || !s[0]) return true;

    const char *p = s;
    while (*p) {
        while (*p == '-' || *p == '+' || isspace((unsigned char)*p)) p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != '-' && *p != '+' && !isspace((unsigned char)*p)) p++;
        size_t len = (size_t)(p - start);
        if (len == 4 && tt_strncasecmp(start, "CTRL", 4) == 0) *out_mods |= TT_MOD_CTRL;
        else if (len == 5 && tt_strncasecmp(start, "SHIFT", 5) == 0) *out_mods |= TT_MOD_SHIFT;
        else if (len == 3 && tt_strncasecmp(start, "ALT", 3) == 0) *out_mods |= TT_MOD_ALT;
        else if (len == 5 && tt_strncasecmp(start, "SUPER", 5) == 0) *out_mods |= TT_MOD_SUPER;
        else return false;
    }
    return true;
}

bool config_key_from_string(const char *s, xkb_keysym_t *out_sym) {
    if (!s || !out_sym || !s[0]) return false;
    if (s[1] == '\0') {
        unsigned char c = (unsigned char)s[0];
        if (c >= 'A' && c <= 'Z') { *out_sym = (xkb_keysym_t)c; return true; }
        if (c >= 'a' && c <= 'z') { *out_sym = (xkb_keysym_t)toupper(c); return true; }
        if (c >= '0' && c <= '9') { *out_sym = (xkb_keysym_t)c; return true; }
        switch (c) {
            case ' ':  *out_sym = XKB_KEY_space; return true;
            case '\'': *out_sym = XKB_KEY_apostrophe; return true;
            case ',':  *out_sym = XKB_KEY_comma; return true;
            case '-':  *out_sym = XKB_KEY_minus; return true;
            case '.':  *out_sym = XKB_KEY_period; return true;
            case '/':  *out_sym = XKB_KEY_slash; return true;
            case '?':  *out_sym = XKB_KEY_question; return true;
            case ';':  *out_sym = XKB_KEY_semicolon; return true;
            case '=':  *out_sym = XKB_KEY_equal; return true;
            case '[':  *out_sym = XKB_KEY_bracketleft; return true;
            case ']':  *out_sym = XKB_KEY_bracketright; return true;
            case '\\': *out_sym = XKB_KEY_backslash; return true;
            case '`':  *out_sym = XKB_KEY_grave; return true;
            default:   return false;
        }
    }
    if ((s[0] == 'F' || s[0] == 'f') && isdigit((unsigned char)s[1])) {
        char *end = NULL;
        long fn = strtol(s + 1, &end, 10);
        if (end && *end == '\0' && fn >= 1 && fn <= 12) {
            *out_sym = (xkb_keysym_t)(XKB_KEY_F1 + (fn - 1));
            return true;
        }
    }
    static const struct { const char *name; xkb_keysym_t sym; } named[] = {
        {"SPACE", XKB_KEY_space},
        {"ESCAPE", XKB_KEY_Escape},
        {"ENTER", XKB_KEY_Return},
        {"RETURN", XKB_KEY_Return},
        {"TAB", XKB_KEY_Tab},
        {"BACKSPACE", XKB_KEY_BackSpace},
        {"INSERT", XKB_KEY_Insert},
        {"DELETE", XKB_KEY_Delete},
        {"LEFT", XKB_KEY_Left},
        {"RIGHT", XKB_KEY_Right},
        {"UP", XKB_KEY_Up},
        {"DOWN", XKB_KEY_Down},
        {"PAGEUP", XKB_KEY_Page_Up},
        {"PAGEDOWN", XKB_KEY_Page_Down},
        {"HOME", XKB_KEY_Home},
        {"END", XKB_KEY_End},
    };
    for (size_t i = 0; i < sizeof(named) / sizeof(named[0]); i++) {
        if (tt_strcasecmp(s, named[i].name) == 0) {
            *out_sym = named[i].sym;
            return true;
        }
    }
    return false;
}

static xkb_keysym_t normalize_keysym(xkb_keysym_t sym) {
    if (sym >= XKB_KEY_a && sym <= XKB_KEY_z) {
        return sym - (XKB_KEY_a - XKB_KEY_A);
    }
    if (sym == XKB_KEY_KP_Enter) return XKB_KEY_Return;
    return sym;
}

KeyAction config_match_keybinding(const TuiTubeConfig *cfg, uint32_t mods, xkb_keysym_t sym) {
    if (!cfg) return ACT_NONE;
    xkb_keysym_t norm = normalize_keysym(sym);
    for (size_t i = cfg->key_binding_count; i > 0; i--) {
        const KeyBinding *kb = &cfg->key_bindings[i - 1];
        if (kb->mods == mods && kb->keysym == norm) {
            return kb->action;
        }
    }
    if (norm == XKB_KEY_question && (mods & TT_MOD_SHIFT)) {
        uint32_t unshifted = mods & ~TT_MOD_SHIFT;
        for (size_t i = cfg->key_binding_count; i > 0; i--) {
            const KeyBinding *kb = &cfg->key_bindings[i - 1];
            if (kb->mods == unshifted && kb->keysym == norm) {
                return kb->action;
            }
        }
    }
    return ACT_NONE;
}

static const char *keysym_label(xkb_keysym_t sym, char *buf, size_t cap) {
    if (sym >= XKB_KEY_A && sym <= XKB_KEY_Z) {
        snprintf(buf, cap, "%c", (char)sym);
        return buf;
    }
    if (sym >= XKB_KEY_0 && sym <= XKB_KEY_9) {
        snprintf(buf, cap, "%c", (char)sym);
        return buf;
    }
    if (sym >= XKB_KEY_F1 && sym <= XKB_KEY_F12) {
        snprintf(buf, cap, "F%u", (unsigned)(sym - XKB_KEY_F1 + 1));
        return buf;
    }
    switch (sym) {
        case XKB_KEY_space:        return "Space";
        case XKB_KEY_Escape:       return "Escape";
        case XKB_KEY_Return:       return "Enter";
        case XKB_KEY_Tab:          return "Tab";
        case XKB_KEY_BackSpace:    return "BackSpace";
        case XKB_KEY_Insert:       return "Insert";
        case XKB_KEY_Delete:       return "Delete";
        case XKB_KEY_Left:         return "Left";
        case XKB_KEY_Right:        return "Right";
        case XKB_KEY_Up:           return "Up";
        case XKB_KEY_Down:         return "Down";
        case XKB_KEY_Page_Up:      return "PageUp";
        case XKB_KEY_Page_Down:    return "PageDown";
        case XKB_KEY_Home:         return "Home";
        case XKB_KEY_End:          return "End";
        case XKB_KEY_apostrophe:   return "'";
        case XKB_KEY_comma:        return ",";
        case XKB_KEY_minus:        return "-";
        case XKB_KEY_period:       return ".";
        case XKB_KEY_slash:        return "/";
        case XKB_KEY_question:     return "?";
        case XKB_KEY_semicolon:    return ";";
        case XKB_KEY_equal:        return "=";
        case XKB_KEY_bracketleft:  return "[";
        case XKB_KEY_bracketright: return "]";
        case XKB_KEY_backslash:    return "\\";
        case XKB_KEY_grave:        return "`";
        default:                   return "?";
    }
}

bool config_format_action_shortcut(const TuiTubeConfig *cfg, KeyAction act, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return false;
    out[0] = '\0';
    if (!cfg || act == ACT_NONE) return false;

    for (size_t i = cfg->key_binding_count; i > 0; i--) {
        const KeyBinding *kb = &cfg->key_bindings[i - 1];
        if (kb->action == act && config_match_keybinding(cfg, kb->mods, kb->keysym) == act) {
            char kbuf[16];
            const char *kname = keysym_label(kb->keysym, kbuf, sizeof(kbuf));
            int len = snprintf(out, out_cap, "%s%s%s%s%s",
                     (kb->mods & TT_MOD_CTRL) ? "Ctrl+" : "",
                     (kb->mods & TT_MOD_ALT) ? "Alt+" : "",
                     (kb->mods & TT_MOD_SHIFT) ? "Shift+" : "",
                     (kb->mods & TT_MOD_SUPER) ? "Super+" : "",
                     kname);
            if (len < 0 || (size_t)len >= out_cap) { out[0] = '\0'; return false; }
            return true;
        }
    }
    return false;
}

bool config_format_action_aliases(const TuiTubeConfig *cfg, KeyAction act, char *out, size_t out_cap) {
    if (!out || !out_cap) return false;
    out[0] = '\0';
    if (!cfg || act == ACT_NONE) return false;
    size_t used = 0;
    for (size_t i = cfg->key_binding_count; i > 0; i--) {
        const KeyBinding *kb = &cfg->key_bindings[i - 1];
        if (kb->action != act || config_match_keybinding(cfg, kb->mods, kb->keysym) != act) continue;
        bool duplicate = false;
        for (size_t j = i; j < cfg->key_binding_count; j++) {
            if (cfg->key_bindings[j].mods == kb->mods && cfg->key_bindings[j].keysym == kb->keysym) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        char key[16], chord[64];
        const char *name = keysym_label(kb->keysym, key, sizeof(key));
        int len = snprintf(chord, sizeof(chord), "%s%s%s%s%s",
                           kb->mods & TT_MOD_CTRL ? "Ctrl+" : "",
                           kb->mods & TT_MOD_ALT ? "Alt+" : "",
                           kb->mods & TT_MOD_SHIFT ? "Shift+" : "",
                           kb->mods & TT_MOD_SUPER ? "Super+" : "", name);
        size_t separator = used ? 3 : 0;
        if (len < 0 || (size_t)len >= sizeof(chord) || separator + (size_t)len >= out_cap - used)
            return false;
        if (separator) { memcpy(out + used, " / ", 3); used += 3; }
        memcpy(out + used, chord, (size_t)len + 1);
        used += (size_t)len;
    }
    return used != 0;
}

static void add_keybinding(TuiTubeConfig *cfg, KeyAction act, uint32_t mods, xkb_keysym_t sym) {
    if (act == ACT_NONE) return;
    KeyBinding *arr = realloc(cfg->key_bindings, (cfg->key_binding_count + 1) * sizeof(KeyBinding));
    if (!arr) return;
    cfg->key_bindings = arr;
    cfg->key_bindings[cfg->key_binding_count++] = (KeyBinding){act, mods, normalize_keysym(sym)};
}

static void add_default_keybindings(TuiTubeConfig *cfg) {
    add_keybinding(cfg, ACT_QUIT,               TT_MOD_CTRL, XKB_KEY_Q);
    add_keybinding(cfg, ACT_FOCUS_SEARCH_INPUT, TT_MOD_CTRL, XKB_KEY_L);
    add_keybinding(cfg, ACT_FOCUS_SEARCH_INPUT, TT_MOD_CTRL, XKB_KEY_F);
    add_keybinding(cfg, ACT_FOCUS_SEARCH_INPUT, 0,           XKB_KEY_slash);
    add_keybinding(cfg, ACT_PLAY_VIDEO,         0,           XKB_KEY_Return);
    add_keybinding(cfg, ACT_PLAY_PLAYLIST,      TT_MOD_SHIFT, XKB_KEY_Return);
    add_keybinding(cfg, ACT_DOWNLOAD_VIDEO,     TT_MOD_CTRL, XKB_KEY_S);
    add_keybinding(cfg, ACT_SHOW_FEED,          TT_MOD_CTRL, XKB_KEY_1);
    add_keybinding(cfg, ACT_SHOW_FAVORITES,     TT_MOD_CTRL, XKB_KEY_2);
    add_keybinding(cfg, ACT_SHOW_HISTORY,       TT_MOD_CTRL, XKB_KEY_3);
    add_keybinding(cfg, ACT_ADD_FAVORITES,      TT_MOD_CTRL, XKB_KEY_D);
    add_keybinding(cfg, ACT_COPY_VIDEO_URL,     0, XKB_KEY_Y);
    add_keybinding(cfg, ACT_NEXT_PAGE,          0, XKB_KEY_N);
    add_keybinding(cfg, ACT_FOCUS_PLAYLIST,     0, XKB_KEY_H);
    add_keybinding(cfg, ACT_FOCUS_DETAIL,       0, XKB_KEY_L);
    add_keybinding(cfg, ACT_SHOW_SETTINGS,      TT_MOD_CTRL, XKB_KEY_comma);
    add_keybinding(cfg, ACT_NAV_BACK,           0,           XKB_KEY_BackSpace);
    add_keybinding(cfg, ACT_NAV_BACK,           TT_MOD_ALT,  XKB_KEY_Left);
    add_keybinding(cfg, ACT_TOGGLE_HELP,        0,           XKB_KEY_question);
    add_keybinding(cfg, ACT_TOGGLE_HELP,        0,           XKB_KEY_F1);
}

static const char *default_country_for_hl(const char *hl, const char *fallback_gl) {
    static const struct { const char *hl; const char *gl; } map[] = {
        {"vi",    "VN"},
        {"en",    "US"},
        {"ja",    "JP"},
        {"ko",    "KR"},
        {"zh-TW", "TW"},
        {"zh-HK", "HK"},
        {"zh-CN", "CN"},
        {"fr",    "FR"},
        {"de",    "DE"},
        {"es",    "ES"},
        {"pt-BR", "BR"},
        {"pt-PT", "PT"},
        {"ru",    "RU"},
        {"id",    "ID"},
        {"th",    "TH"},
    };
    if (hl) {
        for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
            if (strcmp(hl, map[i].hl) == 0) return map[i].gl;
        }
    }
    return (fallback_gl && fallback_gl[0]) ? fallback_gl : "US";
}

void config_resolve_locale(TuiTubeConfig *cfg) {
    if (!cfg) return;

    char sys_hl[16] = "en";
    char sys_gl[8] = "US";
    tt_detect_system_locale(sys_hl, sizeof(sys_hl), sys_gl, sizeof(sys_gl));

    if (!cfg->language || !cfg->language[0] || tt_strcasecmp(cfg->language, "auto") == 0) {
        snprintf(cfg->resolved_hl, sizeof(cfg->resolved_hl), "%s", sys_hl);
        snprintf(cfg->resolved_gl, sizeof(cfg->resolved_gl), "%s", sys_gl);
    } else {
        char parsed_hl[16] = {0};
        char parsed_gl[8] = {0};
        if (tt_parse_locale_tag(cfg->language, parsed_hl, sizeof(parsed_hl),
                                parsed_gl, sizeof(parsed_gl))) {
            snprintf(cfg->resolved_hl, sizeof(cfg->resolved_hl), "%s", parsed_hl);
            const char *gl = parsed_gl[0] ? parsed_gl : default_country_for_hl(parsed_hl, sys_gl);
            snprintf(cfg->resolved_gl, sizeof(cfg->resolved_gl), "%s", gl);
        } else {
            snprintf(cfg->resolved_hl, sizeof(cfg->resolved_hl), "%s", sys_hl);
            snprintf(cfg->resolved_gl, sizeof(cfg->resolved_gl), "%s", sys_gl);
        }
    }

    if (cfg->region && cfg->region[0] && tt_strcasecmp(cfg->region, "auto") != 0) {
        const char *p = cfg->region;
        while (*p == ' ' || *p == '\t') p++;
        size_t len = strlen(p);
        while (len > 0 && (p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
        if (len == 2 &&
            isalpha((unsigned char)p[0]) &&
            isalpha((unsigned char)p[1])) {
            cfg->resolved_gl[0] = (char)toupper((unsigned char)p[0]);
            cfg->resolved_gl[1] = (char)toupper((unsigned char)p[1]);
            cfg->resolved_gl[2] = '\0';
        }
    }
}

void config_init_defaults(TuiTubeConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->language = tt_strdup("auto");
    cfg->region = tt_strdup("");
    cfg->scale = CONFIG_DEFAULT_SCALE;
    cfg->font = tt_strdup("");
    cfg->font_size = CONFIG_DEFAULT_FONT_SIZE;
    cfg->thumb_size = CONFIG_DEFAULT_THUMB_SIZE;
    cfg->playlist_width = 380;
    cfg->player_path = tt_strdup("mpv");
    cfg->reuse_player = CONFIG_DEFAULT_REUSE_PLAYER;
    cfg->autoplay = false;
    cfg->mpv_auto_import = false;
    cfg->mpv_playback_osd = true;
    cfg->mpv_auto_retry = true;
    cfg->sponsorblock = CONFIG_DEFAULT_SPONSORBLOCK;
    snprintf(cfg->sponsorblock_key, sizeof(cfg->sponsorblock_key), "F9");
    cfg->ytdlp_path = tt_strdup("");
    cfg->has_ytdlp_path = false;
    cfg->video_format = tt_strdup("1080p60");
    cfg->has_video_format = false;
    cfg->sub_language = tt_strdup("en");
    cfg->has_sub_language = false;
    cfg->theme_name = tt_strdup(CONFIG_DEFAULT_THEME);
    cfg->theme_path = tt_strdup("");
    cfg->single_click_select = CONFIG_DEFAULT_SINGLE_CLICK;
    cfg->show_extra_metadata = CONFIG_DEFAULT_EXTRA_METADATA;
    cfg->infinite_scroll = CONFIG_DEFAULT_INFINITE_SCROLL;
    cfg->save_history = CONFIG_DEFAULT_SAVE_HISTORY;
    cfg->dim_watched_videos = CONFIG_DEFAULT_DIM_WATCHED;
    cfg->feed_use_rss = true;
    cfg->max_feed_videos_per_channel = CONFIG_DEFAULT_FEED_LIMIT;
    cfg->max_feed_age = tt_strdup(CONFIG_DEFAULT_FEED_AGE);
    tt_parse_age_seconds(cfg->max_feed_age, &cfg->max_feed_age_sec);
    cfg->allow_hdr = CONFIG_DEFAULT_ALLOW_HDR;
    cfg->all_codecs = false;
    cfg->hide_members_only = CONFIG_DEFAULT_HIDE_MEMBERS_ONLY;
    cfg->hide_shorts = CONFIG_DEFAULT_HIDE_SHORTS;
    cfg->feed_hide_shorts = CONFIG_DEFAULT_FEED_HIDE_SHORTS;
    cfg->original_titles = CONFIG_DEFAULT_ORIGINAL_TITLES;
    cfg->download_dir = tt_strdup("");
    add_default_keybindings(cfg);
    theme_init_builtin(&cfg->theme, CONFIG_DEFAULT_THEME);
    config_resolve_locale(cfg);
}

double config_effective_ui_scale(const TuiTubeConfig *cfg) {
    if (!cfg || cfg->scale <= 0.0) return 1.0;
    if (cfg->scale < 0.5) return 0.5;
    if (cfg->scale > 3.0) return 3.0;
    return cfg->scale;
}

char *config_resolve_asset_path(const TuiTubeConfig *cfg, const char *rel_or_abs) {
    if (!cfg || !rel_or_abs || !rel_or_abs[0]) return NULL;
    if (!tt_is_abs_path(rel_or_abs) && cfg->config_file_dir[0]) {
        char *from_cfg_file = tt_path_join(cfg->config_file_dir, rel_or_abs);
        if (from_cfg_file && tt_file_exists(from_cfg_file)) {
            return from_cfg_file;
        }
        free(from_cfg_file);
    }
    char *primary = tt_path_join(cfg->config_dir, rel_or_abs);
    if (!tt_is_abs_path(rel_or_abs) && (!primary || !tt_file_exists(primary)) && !cfg->portable_mode) {
        char exe_dir[PATH_MAX];
        if (tt_get_exe_dir(exe_dir, sizeof(exe_dir))) {
            char *fallback = tt_path_join(exe_dir, rel_or_abs);
            if (fallback && tt_file_exists(fallback)) {
                free(primary);
                return fallback;
            }
            free(fallback);
        }
    }
    return primary;
}

char *config_resolve_download_dir(const TuiTubeConfig *cfg) {
    const char *env_home = getenv("HOME");
#ifdef _WIN32
    if (!env_home || !env_home[0]) env_home = getenv("USERPROFILE");
    if (!env_home || !env_home[0]) env_home = getenv("TEMP");
#endif
    const char *home = (env_home && env_home[0]) ? env_home : "/tmp";

    if (cfg && cfg->download_dir && cfg->download_dir[0]) {
        if (strcmp(cfg->download_dir, "~") == 0) {
            return tt_strdup(home);
        }
        if (cfg->download_dir[0] == '~' &&
            (cfg->download_dir[1] == '/' || cfg->download_dir[1] == '\\')) {
            return tt_path_join(home, cfg->download_dir + 2);
        }
        if (tt_is_abs_path(cfg->download_dir)) {
            return tt_strdup(cfg->download_dir);
        }
        return tt_path_join(cfg->config_dir, cfg->download_dir);
    }

    if (cfg && cfg->portable_mode) {
        return tt_path_join(cfg->config_dir, "downloads");
    }

    const char *xdg_dl = getenv("XDG_DOWNLOAD_DIR");
    if (xdg_dl && tt_is_abs_path(xdg_dl)) {
        return tt_strdup(xdg_dl);
    }
    return tt_path_join(home, "Downloads");
}

bool config_apply_theme(TuiTubeConfig *cfg, const char *theme_name) {
    if (!cfg || !theme_name) return false;
    if (tt_strcasecmp(theme_name, "custom") == 0) {
        char *resolved = config_resolve_asset_path(cfg, cfg->theme_path);
        Theme loaded = cfg->theme;
        theme_init_builtin(&loaded, "dark");
        bool ok = resolved && theme_load_file(&loaded, resolved);
        free(resolved);
        if (!ok) return false;
        char *copy = tt_strdup("custom");
        if (!copy) return false;
        cfg->theme = loaded;
        free(cfg->theme_name);
        cfg->theme_name = copy;
        return true;
    }
    if (tt_strcasecmp(theme_name, "light") == 0 ||
        tt_strcasecmp(theme_name, "dark") == 0 ||
        tt_strcasecmp(theme_name, "yuuka") == 0 ||
        tt_strcasecmp(theme_name, "catppuccin-mocha") == 0) {
        char *copy = tt_strdup(theme_name);
        if (!copy) return false;
        theme_init_builtin(&cfg->theme, theme_name);
        free(cfg->theme_name);
        cfg->theme_name = copy;
        return true;
    }
    return false;
}

static void replace_str_field(yyjson_val *obj, const char *key, char **dst) {
    yyjson_val *v = yyjson_obj_get(obj, key);
    if (v && yyjson_is_str(v)) {
        const char *s = yyjson_get_str(v);
        char *copy = tt_strdup(s ? s : "");
        if (copy) {
            free(*dst);
            *dst = copy;
        }
    }
}

static void trim_ascii_and_outer_quotes_inplace(char *s) {
    if (!s) return;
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
    size_t out_len = len - start;
    if (start > 0 && out_len > 0) {
        memmove(s, s + start, out_len);
    }
    s[out_len] = '\0';
}

static void read_bool_field(yyjson_val *obj, const char *key, bool *dst) {
    yyjson_val *v = yyjson_obj_get(obj, key);
    if (v && yyjson_is_bool(v)) {
        *dst = yyjson_get_bool(v);
    }
}

static void copy_parent_dir(const char *path, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!path || !path[0]) return;
    const char *last_sep = NULL;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') last_sep = p;
    }
    if (!last_sep) return;
    size_t dlen = (size_t)(last_sep - path);
    if (dlen == 0) {
        if (out_cap >= 2) {
            out[0] = '/';
            out[1] = '\0';
        }
        return;
    }
#ifdef _WIN32
    if (dlen == 2 && isalpha((unsigned char)path[0]) && path[1] == ':') {
        dlen = 3;
    }
#endif
    if (dlen >= out_cap) return;
    memcpy(out, path, dlen);
    out[dlen] = '\0';
}

static char *playback_state_path(const TuiTubeConfig *cfg) {
    return cfg->config_dir[0] ? tt_path_join(cfg->config_dir, "playback-state.json") : NULL;
}

static bool load_saved_autoplay(TuiTubeConfig *cfg) {
    char *path = playback_state_path(cfg);
    if (!path) return false;
    size_t len = 0;
    char *raw = tt_read_file(path, &len);
    free(path);
    if (!raw) return false;

    yyjson_doc *doc = yyjson_read(raw, len, 0);
    free(raw);
    if (!doc) return false;
    yyjson_val *value = yyjson_obj_get(yyjson_doc_get_root(doc), "autoplay");
    bool found = yyjson_is_bool(value);
    if (found) cfg->autoplay = yyjson_get_bool(value);
    yyjson_doc_free(doc);
    return found;
}

bool config_save_autoplay(const TuiTubeConfig *cfg) {
    char *path = playback_state_path(cfg);
    if (!path) return false;
    const char *json = cfg->autoplay ? "{\"autoplay\":true}\n" : "{\"autoplay\":false}\n";
    bool saved = tt_write_file_atomic(path, json, strlen(json));
    free(path);
    return saved;
}

#define CONFIG_JSON_FLAGS (YYJSON_READ_ALLOW_TRAILING_COMMAS | YYJSON_READ_ALLOW_COMMENTS)

static yyjson_doc *read_config_object(const char *raw, size_t len) {
    yyjson_doc *doc = yyjson_read(raw, len, CONFIG_JSON_FLAGS);
    if (doc && !yyjson_is_obj(yyjson_doc_get_root(doc))) {
        yyjson_doc_free(doc);
        return NULL;
    }
    return doc;
}

static const char *const setting_keys[SETTING_COUNT] = {
    [SETTING_THEME] = "theme", [SETTING_SCALE] = "scale",
    [SETTING_FONT] = "font_size", [SETTING_THUMB] = "thumb_size",
    [SETTING_FORMAT] = "video_format", [SETTING_SPONSOR] = "sponsorblock",
    [SETTING_HISTORY] = "save_history", [SETTING_INFINITE] = "infinite_scroll",
    [SETTING_DIM] = "dim_watched_videos", [SETTING_METADATA] = "show_extra_metadata",
    [SETTING_SINGLE_CLICK] = "single_click_select",
    [SETTING_HIDE_SHORTS] = "hide_shorts",
    [SETTING_FEED_HIDE_SHORTS] = "feed_hide_shorts",
    [SETTING_HIDE_MEMBERS_ONLY] = "hide_members_only",
    [SETTING_ORIGINAL_TITLES] = "original_titles",
    [SETTING_ALLOW_HDR] = "allow_hdr",
    [SETTING_REUSE_PLAYER] = "reuse_player",
    [SETTING_FEED_AGE] = "max_feed_age",
    [SETTING_FEED_LIMIT] = "max_feed_videos_per_channel",
    [SETTING_FEED_RSS] = "feed_use_rss",
    [SETTING_PLAYBACK_OSD] = "mpv_playback_osd",
    [SETTING_AUTO_RETRY] = "mpv_auto_retry"
};

static yyjson_doc *copy_settings_baseline(yyjson_val *root) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *object = doc ? yyjson_mut_obj(doc) : NULL;
    yyjson_doc *copy = NULL;
    if (object) {
        yyjson_mut_doc_set_root(doc, object);
        yyjson_obj_iter iter = yyjson_obj_iter_with(root);
        yyjson_val *key;
        bool ok = true;
        while (ok && (key = yyjson_obj_iter_next(&iter))) {
            for (int i = 0; i < SETTING_COUNT; i++) {
                if (!yyjson_equals_str(key, setting_keys[i]) &&
                    !(i == SETTING_HIDE_MEMBERS_ONLY && yyjson_equals_str(key, "hide_member_videos"))) continue;
                ok = yyjson_mut_obj_add(object, yyjson_val_mut_copy(doc, key),
                                      yyjson_val_mut_copy(doc, yyjson_obj_iter_get_val(key)));
                break;
            }
        }
        if (ok) copy = yyjson_mut_doc_imut_copy(doc, NULL);
    }
    yyjson_mut_doc_free(doc);
    return copy;
}

static char *load_config_source(TuiTubeConfig *cfg, const char *path,
                                ConfigSource kind, size_t *len) {
    TtFileIdentity id;
    bool accessible = tt_config_file_identity(path, &id);
    if (accessible && !id.exists) return NULL;
    cfg->source_path = tt_strdup(path);
    cfg->source_kind = kind;
    char *raw = accessible && cfg->source_path ? tt_read_file(path, len) : NULL;
    cfg->source_invalid = raw == NULL;
    return raw;
}

bool config_load(TuiTubeConfig *cfg, const char *cli_config_dir) {
    return config_load_from(cfg, cli_config_dir, NULL);
}

bool config_load_from(TuiTubeConfig *cfg, const char *cli_config_dir,
                      const char *override_config_file) {
    config_init_defaults(cfg);
    if (!tt_resolve_paths(cli_config_dir,
                          cfg->config_dir, sizeof(cfg->config_dir),
                          cfg->cache_dir, sizeof(cfg->cache_dir),
                          &cfg->portable_mode)) return false;
    bool saved_autoplay = load_saved_autoplay(cfg);
    cfg->standard_source_kind = cli_config_dir && cli_config_dir[0] ? CONFIG_SOURCE_EXPLICIT :
                                cfg->portable_mode ? CONFIG_SOURCE_PORTABLE : CONFIG_SOURCE_STANDARD;

    char *user_path = tt_path_join(cfg->config_dir, "tuitube.json");
    cfg->save_path = user_path ? tt_absolute_path(user_path) : NULL;
    free(user_path);
    if (!cfg->save_path) return false;

    size_t len = 0;
    char *raw = NULL;
    if (override_config_file && override_config_file[0]) {
        char *path = tt_absolute_path(override_config_file);
        if (!path) return false;
        raw = load_config_source(cfg, path, CONFIG_SOURCE_OVERRIDE, &len);
        if (cfg->source_kind == CONFIG_SOURCE_OVERRIDE) {
            free(cfg->save_path);
            cfg->save_path = path;
            copy_parent_dir(path, cfg->config_file_dir, sizeof(cfg->config_file_dir));
        } else {
            free(path);
        }
    }
    if (cfg->source_kind == CONFIG_SOURCE_DEFAULTS) {
        raw = load_config_source(cfg, cfg->save_path, cfg->standard_source_kind, &len);
    }
    if (cfg->source_kind == CONFIG_SOURCE_DEFAULTS &&
        (!cli_config_dir || !cli_config_dir[0]) && !cfg->portable_mode) {
        char exe_dir[PATH_MAX];
        if (tt_get_exe_dir(exe_dir, sizeof(exe_dir))) {
            char *path = tt_path_join(exe_dir, "tuitube.json");
            if (path) raw = load_config_source(cfg, path, CONFIG_SOURCE_FALLBACK, &len);
            free(path);
        }
    }
    if (!raw) return !cfg->source_invalid;

    yyjson_doc *doc = read_config_object(raw, len);
    free(raw);
    cfg->source_invalid = doc == NULL;
    if (!doc) return false;
    yyjson_val *root = yyjson_doc_get_root(doc);
    cfg->settings_baseline = copy_settings_baseline(root);
    if (!cfg->settings_baseline) {
        yyjson_doc_free(doc);
        return false;
    }

    replace_str_field(root, "language", &cfg->language);
    replace_str_field(root, "region", &cfg->region);

    yyjson_val *v = yyjson_obj_get(root, "scale");
    if (v && yyjson_is_num(v)) {
        double sc = yyjson_get_num(v);
        if (sc >= 0.0 && sc <= 8.0) cfg->scale = sc;
    }
    replace_str_field(root, "font", &cfg->font);

    v = yyjson_obj_get(root, "font_size");
    if (v && yyjson_is_num(v)) cfg->font_size = bounded_number(v, 8, 48);

    v = yyjson_obj_get(root, "thumb_size");
    if (v && yyjson_is_num(v)) cfg->thumb_size = bounded_number(v, 36, 240);

    v = yyjson_obj_get(root, "playlist_width");
    if (v && yyjson_is_num(v)) cfg->playlist_width = bounded_number(v, 200, 1200);

    replace_str_field(root, "player_path", &cfg->player_path);
    read_bool_field(root, "reuse_player", &cfg->reuse_player);
    if (!saved_autoplay) read_bool_field(root, "autoplay", &cfg->autoplay);
    read_bool_field(root, "mpv_auto_import", &cfg->mpv_auto_import);
    read_bool_field(root, "mpv_playback_osd", &cfg->mpv_playback_osd);
    read_bool_field(root, "mpv_auto_retry", &cfg->mpv_auto_retry);
    yyjson_val *sponsorblock = yyjson_obj_get(root, "sponsorblock");
    if (sponsorblock) {
        const char *mode = yyjson_get_str(sponsorblock);
        if (mode && strcmp(mode, "manual") == 0) cfg->sponsorblock = SPONSORBLOCK_MANUAL;
        else if (mode && strcmp(mode, "auto") == 0) cfg->sponsorblock = SPONSORBLOCK_AUTO;
        else cfg->sponsorblock = SPONSORBLOCK_OFF;
    }
    replace_str_field(root, "ytdlp_path", &cfg->ytdlp_path);
    trim_ascii_and_outer_quotes_inplace(cfg->ytdlp_path);
    cfg->has_ytdlp_path = (cfg->ytdlp_path && cfg->ytdlp_path[0] != '\0');
    yyjson_val *vf = yyjson_obj_get(root, "video_format");
    if (vf && yyjson_is_str(vf) && yyjson_get_str(vf)[0] != '\0') {
        cfg->has_video_format = true;
    }
    replace_str_field(root, "video_format", &cfg->video_format);
    yyjson_val *sl = yyjson_obj_get(root, "sub_language");
    if (sl && yyjson_is_str(sl) && yyjson_get_str(sl)[0] != '\0') {
        cfg->has_sub_language = true;
    }
    replace_str_field(root, "sub_language", &cfg->sub_language);
    replace_str_field(root, "theme", &cfg->theme_name);
    replace_str_field(root, "theme_path", &cfg->theme_path);

    read_bool_field(root, "single_click_select", &cfg->single_click_select);
    read_bool_field(root, "show_extra_metadata", &cfg->show_extra_metadata);
    read_bool_field(root, "infinite_scroll", &cfg->infinite_scroll);
    read_bool_field(root, "save_history", &cfg->save_history);
    read_bool_field(root, "dim_watched_videos", &cfg->dim_watched_videos);
    read_bool_field(root, "feed_use_rss", &cfg->feed_use_rss);
    read_bool_field(root, "allow_hdr", &cfg->allow_hdr);
    read_bool_field(root, "all_codecs", &cfg->all_codecs);
    if (yyjson_obj_get(root, "hide_members_only")) {
        read_bool_field(root, "hide_members_only", &cfg->hide_members_only);
    } else {
        read_bool_field(root, "hide_member_videos", &cfg->hide_members_only);
    }
    read_bool_field(root, "hide_shorts", &cfg->hide_shorts);
    read_bool_field(root, "feed_hide_shorts", &cfg->feed_hide_shorts);
    read_bool_field(root, "original_titles", &cfg->original_titles);
    replace_str_field(root, "download_dir", &cfg->download_dir);

    v = yyjson_obj_get(root, "max_feed_videos_per_channel");
    if (v && yyjson_is_num(v)) {
        cfg->max_feed_videos_per_channel = bounded_number(v, 1, 100);
    }

    replace_str_field(root, "max_feed_age", &cfg->max_feed_age);
    int64_t age_sec = 0;
    if (tt_parse_age_seconds(cfg->max_feed_age, &age_sec)) {
        cfg->max_feed_age_sec = age_sec;
    }

    yyjson_val *kbarr = yyjson_obj_get(root, "key_bindings");
    if (kbarr && yyjson_is_arr(kbarr)) {
        size_t idx, max;
        yyjson_val *elem;
        yyjson_arr_foreach(kbarr, idx, max, elem) {
            if (!yyjson_is_obj(elem)) continue;
            yyjson_val *va = yyjson_obj_get(elem, "action");
            yyjson_val *vm = yyjson_obj_get(elem, "mod");
            yyjson_val *vk = yyjson_obj_get(elem, "key");
            if (!va || !yyjson_is_str(va) || !vk || !yyjson_is_str(vk)) continue;
            KeyAction act = config_action_from_string(yyjson_get_str(va));
            uint32_t mods = 0;
            const char *mstr = (vm && yyjson_is_str(vm)) ? yyjson_get_str(vm) : "";
            xkb_keysym_t sym = XKB_KEY_NoSymbol;
            if (strcmp(yyjson_get_str(va), "skip_sponsor") == 0) {
                char key[16];
                if ((!vm || yyjson_is_str(vm)) && config_mods_from_string(mstr, &mods) &&
                    config_key_from_string(yyjson_get_str(vk), &sym) &&
                    config_mpv_key_name(sym, key, sizeof(key))) {
                    snprintf(cfg->sponsorblock_key, sizeof(cfg->sponsorblock_key), "%s%s%s%s%s",
                             (mods & TT_MOD_CTRL) ? "Ctrl+" : "",
                             (mods & TT_MOD_ALT) ? "Alt+" : "",
                             (mods & TT_MOD_SHIFT) ? "Shift+" : "",
                             (mods & TT_MOD_SUPER) ? "Meta+" : "", key);
                }
            } else if (act != ACT_NONE &&
                config_mods_from_string(mstr, &mods) &&
                config_key_from_string(yyjson_get_str(vk), &sym)) {
                add_keybinding(cfg, act, mods, sym);
            }
        }
    }

    yyjson_doc_free(doc);
    if (!config_apply_theme(cfg, cfg->theme_name)) {
        theme_init_builtin(&cfg->theme, "dark");
    }
    config_resolve_locale(cfg);
    return true;
}

static bool settings_error(char *error, size_t cap, const char *message) {
    snprintf(error, cap, "%s", message);
    return false;
}

/* The document has already been validated. Walk the original bytes alongside
 * yyjson's ordered object iterator so escaped key names are decoded once. */
static const char *skip_json_trivia(const char *p, const char *end) {
    while (p < end) {
        if (isspace((unsigned char)*p)) p++;
        else if (end - p >= 2 && p[0] == '/' && p[1] == '/') {
            p += 2;
            while (p < end && *p != '\r' && *p != '\n') p++;
        } else if (end - p >= 2 && p[0] == '/' && p[1] == '*') {
            p += 2;
            while (end - p >= 2 && (p[0] != '*' || p[1] != '/')) p++;
            p = end - p >= 2 ? p + 2 : end;
        } else break;
    }
    return p;
}

static const char *skip_json_string(const char *p, const char *end) {
    while (++p < end) {
        if (*p == '"') return p + 1;
        if (*p == '\\' && end - p >= 2) p++;
    }
    return end;
}

static const char *skip_json_value(const char *p, const char *end) {
    if (p < end && *p == '"') return skip_json_string(p, end);
    size_t depth = 0;
    while (p < end) {
        if (depth == 0 && (isspace((unsigned char)*p) || *p == '/' ||
                          *p == ',' || *p == '}')) break;
        if (*p == '[' || *p == '{') {
            depth++;
        } else if (*p == ']' || *p == '}') {
            if (--depth == 0) return p + 1;
        } else if (*p == '"') {
            p = skip_json_string(p, end);
            continue;
        } else if (*p == '/') {
            const char *after = skip_json_trivia(p, end);
            if (after == p) return p;
            p = after;
            continue;
        }
        p++;
    }
    return p;
}

static yyjson_mut_val *setting_value(yyjson_mut_doc *doc, const TuiTubeConfig *cfg,
                                    SettingField field) {
    switch (field) {
        case SETTING_SCALE: return yyjson_mut_real(doc, cfg->scale);
        case SETTING_FONT: return yyjson_mut_int(doc, cfg->font_size);
        case SETTING_THEME: return yyjson_mut_str(doc, cfg->theme_name);
        case SETTING_THUMB: return yyjson_mut_int(doc, cfg->thumb_size);
        case SETTING_DIM: return yyjson_mut_bool(doc, cfg->dim_watched_videos);
        case SETTING_FEED_RSS: return yyjson_mut_bool(doc, cfg->feed_use_rss);
        case SETTING_PLAYBACK_OSD: return yyjson_mut_bool(doc, cfg->mpv_playback_osd);
        case SETTING_AUTO_RETRY: return yyjson_mut_bool(doc, cfg->mpv_auto_retry);
        case SETTING_FORMAT: return yyjson_mut_str(doc, cfg->has_video_format ? cfg->video_format : "");
        case SETTING_SPONSOR:
            return yyjson_mut_str(doc, cfg->sponsorblock == SPONSORBLOCK_AUTO ? "auto" :
                                      cfg->sponsorblock == SPONSORBLOCK_MANUAL ? "manual" : "off");
        case SETTING_HISTORY: return yyjson_mut_bool(doc, cfg->save_history);
        case SETTING_INFINITE: return yyjson_mut_bool(doc, cfg->infinite_scroll);
        case SETTING_METADATA: return yyjson_mut_bool(doc, cfg->show_extra_metadata);
        case SETTING_SINGLE_CLICK: return yyjson_mut_bool(doc, cfg->single_click_select);
        case SETTING_HIDE_SHORTS: return yyjson_mut_bool(doc, cfg->hide_shorts);
        case SETTING_FEED_HIDE_SHORTS: return yyjson_mut_bool(doc, cfg->feed_hide_shorts);
        case SETTING_HIDE_MEMBERS_ONLY: return yyjson_mut_bool(doc, cfg->hide_members_only);
        case SETTING_ORIGINAL_TITLES: return yyjson_mut_bool(doc, cfg->original_titles);
        case SETTING_ALLOW_HDR: return yyjson_mut_bool(doc, cfg->allow_hdr);
        case SETTING_REUSE_PLAYER: return yyjson_mut_bool(doc, cfg->reuse_player);
        case SETTING_FEED_AGE: return yyjson_mut_str(doc, cfg->max_feed_age);
        case SETTING_FEED_LIMIT: return yyjson_mut_int(doc, cfg->max_feed_videos_per_channel);
        default: return NULL;
    }
}

static unsigned count_setting(yyjson_val *root, const char *name, yyjson_val **value) {
    yyjson_obj_iter iter = yyjson_obj_iter_with(root);
    unsigned count = 0;
    yyjson_val *key;
    *value = NULL;
    while ((key = yyjson_obj_iter_next(&iter))) {
        if (yyjson_equals_str(key, name)) {
            count++;
            *value = yyjson_obj_iter_get_val(key);
        }
    }
    return count;
}

bool config_settings_theme_locked(const TuiTubeConfig *cfg) {
    if (cfg->theme_name && tt_strcasecmp(cfg->theme_name, "custom") == 0) return true;
    if (!cfg->settings_baseline) return false;
    yyjson_val *root = yyjson_doc_get_root(cfg->settings_baseline);
    const char *name = yyjson_get_str(yyjson_obj_get(root, "theme"));
    return name && tt_strcasecmp(name, "custom") == 0;
}

bool config_edit_settings(const TuiTubeConfig *cfg, unsigned changed,
                          const char *raw, size_t len, StrBuf *out,
                          char *error, size_t cap) {
    if ((changed & (1u << SETTING_THEME)) && config_settings_theme_locked(cfg)) {
        return settings_error(error, cap, "Edit the custom theme in tuitube.json.");
    }
    yyjson_doc *doc = read_config_object(raw, len);
    if (!doc) return settings_error(error, cap, "Expected a readable JSON object.");
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *baseline = cfg->settings_baseline ? yyjson_doc_get_root(cfg->settings_baseline) : NULL;
    yyjson_mut_doc *values = yyjson_mut_doc_new(NULL);
    char *tokens[SETTING_COUNT] = {0};
    const char *effective_keys[SETTING_COUNT];
    memcpy(effective_keys, setting_keys, sizeof(effective_keys));
    bool ok = false;
    settings_error(error, cap, "Could not prepare or verify the settings edit.");
    if (!values) goto done;

    unsigned missing = 0;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (!(changed & (1u << i))) continue;
        yyjson_val *old, *current;
        unsigned old_count = count_setting(baseline, setting_keys[i], &old);
        unsigned current_count = count_setting(root, setting_keys[i], &current);
        if (old_count > 1) {
            snprintf(error, cap, "Remove duplicate '%s' entries and restart TuiTube.", setting_keys[i]);
            goto done;
        }
        if (current_count > 1) {
            snprintf(error, cap, "Remove duplicate '%s' entries and retry.", setting_keys[i]);
            goto done;
        }
        if (old_count != current_count || (old && !yyjson_equals(old, current))) {
            snprintf(error, cap, "'%s' changed on disk. Restart TuiTube to reload it.", setting_keys[i]);
            goto done;
        }
        if (i == SETTING_HIDE_MEMBERS_ONLY) {
            yyjson_val *old_alias, *current_alias;
            unsigned old_alias_count = count_setting(baseline, "hide_member_videos", &old_alias);
            unsigned alias_count = count_setting(root, "hide_member_videos", &current_alias);
            if (old_alias_count > 1 || alias_count > 1) {
                settings_error(error, cap, "Remove duplicate 'hide_member_videos' entries and reload.");
                goto done;
            }
            if (old_alias_count != alias_count || (old_alias && !yyjson_equals(old_alias, current_alias))) {
                settings_error(error, cap, "'hide_member_videos' changed on disk. Restart TuiTube to reload it.");
                goto done;
            }
            if (!current_count && alias_count) {
                effective_keys[i] = "hide_member_videos";
                current_count = alias_count;
            }
        }
        if (!current_count) missing |= 1u << i;
        tokens[i] = yyjson_mut_val_write(setting_value(values, cfg, i), 0, NULL);
        if (!tokens[i]) goto done;
    }

    const char *end = raw + len;
    const char *copied = raw;
    const char *p = skip_json_trivia(raw, end) + 1;
    yyjson_obj_iter iter = yyjson_obj_iter_with(root);
    yyjson_val *key;
    while ((key = yyjson_obj_iter_next(&iter))) {
        p = skip_json_trivia(p, end);
        if (p >= end || *p != '"') goto done;
        p = skip_json_trivia(skip_json_string(p, end), end);
        if (p >= end || *p != ':') goto done;
        const char *start = skip_json_trivia(p + 1, end);
        p = skip_json_value(start, end);
        if (p <= start || p >= end) goto done;
        for (int i = 0; i < SETTING_COUNT; i++) {
            if (tokens[i] && yyjson_equals_str(key, effective_keys[i])) {
                if (!sb_append_n(out, copied, (size_t)(start - copied)) ||
                    !sb_append(out, tokens[i])) goto done;
                copied = p;
                break;
            }
        }
        if (yyjson_obj_iter_has_next(&iter)) {
            p = skip_json_trivia(p, end);
            if (p >= end || *p != ',') goto done;
            p++;
        }
    }

    if (!sb_append_n(out, copied, (size_t)(p - copied))) goto done;
    bool comma = yyjson_obj_size(root) != 0;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (!(missing & (1u << i))) continue;
        if ((comma && !sb_append(out, ", ")) ||
            !sb_appendf(out, "\"%s\": %s", setting_keys[i], tokens[i])) goto done;
        comma = true;
    }
    if (!sb_append_n(out, p, (size_t)(end - p))) goto done;

    yyjson_doc *verified = read_config_object(out->data, out->len);
    if (!verified) goto done;
    ok = true;
    for (int i = 0; i < SETTING_COUNT && ok; i++) {
        if (!tokens[i]) continue;
        yyjson_doc *value = yyjson_read(tokens[i], strlen(tokens[i]), 0);
        yyjson_val *actual = yyjson_obj_get(yyjson_doc_get_root(verified), effective_keys[i]);
        ok = value && yyjson_equals(actual, yyjson_doc_get_root(value));
        yyjson_doc_free(value);
    }
    yyjson_doc_free(verified);
done:
    for (int i = 0; i < SETTING_COUNT; i++) free(tokens[i]);
    yyjson_mut_doc_free(values);
    yyjson_doc_free(doc);
    if (ok && cap) error[0] = '\0';
    return ok;
}

bool config_settings_plan(const TuiTubeConfig *cfg, ConfigSavePlan *plan,
                          char *error, size_t cap) {
    *plan = (ConfigSavePlan){.source = cfg->source_path, .destination = cfg->save_path};
    if (!plan->destination || !tt_config_file_identity(plan->destination, &plan->destination_id)) {
        return settings_error(error, cap, "Cannot access the destination. Check permissions and retry.");
    }
    if (plan->source && !tt_config_file_identity(plan->source, &plan->source_id)) {
        return settings_error(error, cap, "Cannot access the source. Check permissions and retry.");
    }
    plan->create = !plan->destination_id.exists;
    return true;
}

static bool same_save_plan(const ConfigSavePlan *a, const ConfigSavePlan *b) {
    return a->source == b->source && a->destination == b->destination &&
           tt_same_file_identity(a->source_id, b->source_id) &&
           tt_same_file_identity(a->destination_id, b->destination_id);
}

ConfigSaveResult config_save_settings(TuiTubeConfig *cfg, unsigned changed,
                                      const ConfigPendingSettings *pending,
                                      ConfigSavePlan *plan, char *error, size_t cap) {
    ConfigSavePlan latest;
    if (!changed || !config_settings_plan(cfg, &latest, error, cap)) return CONFIG_SAVE_ERROR;
    if (!same_save_plan(plan, &latest)) {
        *plan = latest;
        return CONFIG_SAVE_CONFIRM;
    }

    char *dir = malloc(strlen(cfg->save_path) + 1);
    if (!dir) {
        settings_error(error, cap, "Out of memory.");
        return CONFIG_SAVE_ERROR;
    }
    copy_parent_dir(cfg->save_path, dir, strlen(cfg->save_path) + 1);
    bool have_dir = tt_dir_exists(dir) || (latest.create && tt_mkdir_p(dir, 0700));
    free(dir);
    TtFileLock *lock = have_dir ? tt_config_file_lock(cfg->save_path) : NULL;
    if (!lock) {
        settings_error(error, cap, "Could not lock the configuration. Check permissions and retry.");
        return CONFIG_SAVE_ERROR;
    }

    ConfigSaveResult result = CONFIG_SAVE_ERROR;
    StrBuf edited;
    sb_init(&edited);
    char *raw = NULL, *source = NULL, *format = NULL, *age = NULL;
    yyjson_doc *baseline = NULL;
    size_t len = 2;
    if (!config_settings_plan(cfg, &latest, error, cap)) goto done;
    if (!same_save_plan(plan, &latest)) {
        *plan = latest;
        result = CONFIG_SAVE_CONFIRM;
        goto done;
    }
    bool promote = latest.create && cfg->source_kind == CONFIG_SOURCE_FALLBACK;
    const char *read_path = promote ? latest.source : latest.destination;
    if (!latest.create || promote) {
        raw = tt_read_file(read_path, &len);
        if (!raw) {
            snprintf(error, cap, "Could not read %s. Check permissions and retry.", read_path);
            goto done;
        }
    }
    TuiTubeConfig values = *cfg;
    if (pending) {
        if (changed & (1u << SETTING_FORMAT)) {
            format = tt_strdup(pending->video_format);
            if (!format) {
                settings_error(error, cap, "Could not prepare the video format.");
                goto done;
            }
            values.video_format = format;
            values.has_video_format = format[0] != '\0';
        }
        if (changed & (1u << SETTING_HISTORY)) values.save_history = pending->save_history;
        if (changed & (1u << SETTING_PLAYBACK_OSD)) values.mpv_playback_osd = pending->mpv_playback_osd;
        if (changed & (1u << SETTING_AUTO_RETRY)) values.mpv_auto_retry = pending->mpv_auto_retry;
        if (changed & (1u << SETTING_SPONSOR)) values.sponsorblock = pending->sponsorblock;
    }
    if (pending && (changed & (1u << SETTING_HIDE_SHORTS))) values.hide_shorts = pending->hide_shorts;
    if (pending && (changed & (1u << SETTING_FEED_HIDE_SHORTS))) values.feed_hide_shorts = pending->feed_hide_shorts;
    if (pending && (changed & (1u << SETTING_FEED_RSS))) values.feed_use_rss = pending->feed_use_rss;
    if (pending && (changed & (1u << SETTING_HIDE_MEMBERS_ONLY))) values.hide_members_only = pending->hide_members_only;
    if (pending && (changed & (1u << SETTING_ORIGINAL_TITLES))) values.original_titles = pending->original_titles;
    if (pending && (changed & (1u << SETTING_ALLOW_HDR))) values.allow_hdr = pending->allow_hdr;
    if (pending && (changed & (1u << SETTING_REUSE_PLAYER))) values.reuse_player = pending->reuse_player;
    if (changed & (1u << SETTING_FEED_LIMIT)) {
        if (pending) values.max_feed_videos_per_channel = pending->max_feed_videos_per_channel;
        if (values.max_feed_videos_per_channel < 1 || values.max_feed_videos_per_channel > 100) {
            settings_error(error, cap, "Videos per Channel must be between 1 and 100.");
            goto done;
        }
    }
    if (changed & (1u << SETTING_FEED_AGE)) {
        const char *input = pending ? pending->max_feed_age : cfg->max_feed_age;
        if (!input || !tt_parse_age_seconds(input, &values.max_feed_age_sec)) {
            settings_error(error, cap, "Feed Age Limit must be a positive duration.");
            goto done;
        }
        age = tt_strdup(input);
        if (!age) {
            settings_error(error, cap, "Could not prepare the feed age.");
            goto done;
        }
        values.max_feed_age = age;
    }
    if (!config_edit_settings(&values, changed, raw ? raw : "{}", len, &edited, error, cap)) goto done;
    yyjson_doc *saved = read_config_object(edited.data, edited.len);
    if (saved) baseline = copy_settings_baseline(yyjson_doc_get_root(saved));
    yyjson_doc_free(saved);
    source = tt_strdup(cfg->save_path);
    if (!baseline || !source) {
        settings_error(error, cap, "Could not prepare the saved baseline.");
        goto done;
    }
    if (promote) {
        size_t check_len = 0;
        char *check = tt_read_file(read_path, &check_len);
        bool unchanged = check && check_len == len && memcmp(check, raw, len) == 0;
        free(check);
        if (!unchanged) {
            settings_error(error, cap, "The fallback was edited during save. Retry.");
            goto done;
        }
    }
    if (!config_settings_plan(cfg, &latest, error, cap)) goto done;
    if (!same_save_plan(plan, &latest)) {
        *plan = latest;
        result = CONFIG_SAVE_CONFIRM;
        goto done;
    }
    if (!tt_replace_config_file(lock, latest.destination_id, raw, len, edited.data, edited.len)) {
        settings_error(error, cap, "Could not replace the file safely. Check permissions or recent edits and retry.");
        goto done;
    }
    if (format) {
        free(cfg->video_format);
        cfg->video_format = format;
        cfg->has_video_format = values.has_video_format;
        format = NULL;
    }
    if (age) {
        free(cfg->max_feed_age);
        cfg->max_feed_age = age;
        cfg->max_feed_age_sec = values.max_feed_age_sec;
        age = NULL;
    }
    cfg->hide_shorts = values.hide_shorts;
    cfg->feed_hide_shorts = values.feed_hide_shorts;
    cfg->feed_use_rss = values.feed_use_rss;
    cfg->hide_members_only = values.hide_members_only;
    cfg->original_titles = values.original_titles;
    cfg->allow_hdr = values.allow_hdr;
    cfg->reuse_player = values.reuse_player;
    cfg->max_feed_videos_per_channel = values.max_feed_videos_per_channel;
    cfg->save_history = values.save_history;
    cfg->mpv_playback_osd = values.mpv_playback_osd;
    cfg->mpv_auto_retry = values.mpv_auto_retry;
    cfg->sponsorblock = values.sponsorblock;
    free(cfg->source_path);
    yyjson_doc_free(cfg->settings_baseline);
    cfg->source_path = source;
    cfg->settings_baseline = baseline;
    cfg->source_invalid = false;
    if (cfg->source_kind == CONFIG_SOURCE_DEFAULTS || cfg->source_kind == CONFIG_SOURCE_FALLBACK) {
        cfg->source_kind = cfg->standard_source_kind;
    }
    source = NULL;
    baseline = NULL;
    result = CONFIG_SAVE_OK;
done:
    free(age);
    free(format);
    yyjson_doc_free(baseline);
    free(source);
    free(raw);
    sb_free(&edited);
    tt_config_file_unlock(lock);
    return result;
}

void config_free(TuiTubeConfig *cfg) {
    if (!cfg) return;
    free(cfg->language);
    free(cfg->region);
    free(cfg->font);
    free(cfg->player_path);
    free(cfg->ytdlp_path);
    free(cfg->video_format);
    free(cfg->sub_language);
    free(cfg->theme_name);
    free(cfg->theme_path);
    free(cfg->max_feed_age);
    free(cfg->download_dir);
    free(cfg->key_bindings);
    free(cfg->source_path);
    free(cfg->save_path);
    yyjson_doc_free(cfg->settings_baseline);
    memset(cfg, 0, sizeof(*cfg));
}

bool config_mpv_key_name(xkb_keysym_t sym, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return false;
    out[0] = '\0';

    int n = -1;
    if (sym >= XKB_KEY_A && sym <= XKB_KEY_Z) {
        n = snprintf(out, out_cap, "%c", (char)(sym - XKB_KEY_A + 'a'));
    } else if (sym >= XKB_KEY_a && sym <= XKB_KEY_z) {
        n = snprintf(out, out_cap, "%c", (char)sym);
    } else if (sym >= XKB_KEY_0 && sym <= XKB_KEY_9) {
        n = snprintf(out, out_cap, "%c", (char)sym);
    } else if (sym >= XKB_KEY_F1 && sym <= XKB_KEY_F12) {
        n = snprintf(out, out_cap, "F%u", (unsigned)(sym - XKB_KEY_F1 + 1));
    } else {
        const char *named = NULL;
        switch (sym) {
            case XKB_KEY_Escape:       named = "ESC"; break;
            case XKB_KEY_Return:
            case XKB_KEY_KP_Enter:     named = "ENTER"; break;
            case XKB_KEY_Tab:          named = "TAB"; break;
            case XKB_KEY_BackSpace:    named = "BS"; break;
            case XKB_KEY_Delete:       named = "DEL"; break;
            case XKB_KEY_Insert:       named = "INS"; break;
            case XKB_KEY_Left:         named = "LEFT"; break;
            case XKB_KEY_Right:        named = "RIGHT"; break;
            case XKB_KEY_Up:           named = "UP"; break;
            case XKB_KEY_Down:         named = "DOWN"; break;
            case XKB_KEY_Page_Up:      named = "PGUP"; break;
            case XKB_KEY_Page_Down:    named = "PGDWN"; break;
            case XKB_KEY_Home:         named = "HOME"; break;
            case XKB_KEY_End:          named = "END"; break;
            case XKB_KEY_space:        named = "SPACE"; break;
            case XKB_KEY_apostrophe:   named = "'"; break;
            case XKB_KEY_comma:        named = ","; break;
            case XKB_KEY_minus:        named = "-"; break;
            case XKB_KEY_period:       named = "."; break;
            case XKB_KEY_slash:        named = "/"; break;
            case XKB_KEY_question:     named = "?"; break;
            case XKB_KEY_semicolon:    named = ";"; break;
            case XKB_KEY_equal:        named = "="; break;
            case XKB_KEY_bracketleft:  named = "["; break;
            case XKB_KEY_bracketright: named = "]"; break;
            case XKB_KEY_backslash:    named = "\\"; break;
            case XKB_KEY_grave:        named = "`"; break;
            default:                   return false;
        }
        n = snprintf(out, out_cap, "%s", named);
    }

    if (n < 0 || (size_t)n >= out_cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}

static void sanitize_close_win_cmd(const char *close_win_cmd,
                                   const char **out_start,
                                   size_t *out_len) {
    static const char fallback[] = "quit";
    *out_start = fallback;
    *out_len = sizeof(fallback) - 1u;

    if (!close_win_cmd) return;

    for (const char *p = close_win_cmd; *p != '\0'; p++) {
        if (*p == '\n' || *p == '\r') return;
    }

    const char *start = close_win_cmd;
    while (*start == ' ' || *start == '\t') start++;

    size_t len = strlen(start);
    while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t')) {
        len--;
    }

    if (len == 0 || start[0] == '#') return;
    if (len == 6 && tt_strncasecmp(start, "ignore", 6) == 0) return;
    if (len == 4 && tt_strncasecmp(start, "noop", 4) == 0) return;
    if (len >= 5 && tt_strncasecmp(start + (len - 5), "/noop", 5) == 0) return;

    *out_start = start;
    *out_len = len;
}

bool config_build_mpv_overlay_section(const TuiTubeConfig *cfg,
                                      const char *client_name,
                                      const char *close_win_cmd,
                                      StrBuf *out) {
    if (!out) return false;
    sb_clear(out);

    const char *cname = (client_name && client_name[0]) ? client_name : "tuitube";

    const char *close_slice = NULL;
    size_t close_len = 0;
    sanitize_close_win_cmd(close_win_cmd, &close_slice, &close_len);

    bool ok = sb_append(out, "CLOSE_WIN ") &&
              sb_append_n(out, close_slice, close_len) &&
              sb_append_char(out, '\n');

    /* Mouse bindings */
    ok = ok && sb_appendf(out, "MOUSE_MOVE script-binding %s/mouse_move\n", cname);
    ok = ok && sb_appendf(out, "MOUSE_LEAVE script-binding %s/mouse_leave\n", cname);

    static const char *const mouse_btns[] = {
        "MBTN_LEFT", "MBTN_LEFT_DBL", "MBTN_RIGHT",
        "MBTN_MID", "MBTN_BACK", "MBTN_FORWARD"
    };
    for (size_t i = 0; ok && i < sizeof(mouse_btns) / sizeof(mouse_btns[0]); i++) {
        ok = sb_appendf(out, "%s script-binding %s/input\n", mouse_btns[i], cname);
    }

    static const char *const wheel_btns[] = {
        "WHEEL_UP", "WHEEL_DOWN", "WHEEL_LEFT", "WHEEL_RIGHT"
    };
    for (size_t i = 0; ok && i < sizeof(wheel_btns) / sizeof(wheel_btns[0]); i++) {
        ok = sb_appendf(out, "%s repeatable script-binding %s/input\n", wheel_btns[i], cname);
    }

    /* Toggle shortcut inside overlay */
    ok = ok && sb_appendf(out, "F12 script-binding %s/toggle\n", cname);

    /* Printable / Unicode / IME */
    ok = ok && sb_appendf(out, "ANY_UNICODE repeatable script-binding %s/input\n", cname);
    ok = ok && sb_appendf(out, "SPACE repeatable script-binding %s/input\n", cname);
    ok = ok && sb_appendf(out, "SHARP repeatable script-binding %s/input\n", cname);
    ok = ok && sb_appendf(out, "KP_DIVIDE repeatable script-binding %s/input\n", cname);

    /* Navigation & editing keys across modifier prefixes */
    static const char *const mod_prefixes[] = {
        "", "Shift+", "Ctrl+", "Alt+", "Ctrl+Shift+", "Ctrl+Alt+"
    };
    static const struct { const char *key; bool rep; } nav_keys[] = {
        {"ESC", false}, {"ENTER", false}, {"KP_ENTER", false}, {"TAB", false},
        {"BS", true}, {"DEL", true}, {"INS", false},
        {"UP", true}, {"DOWN", true}, {"LEFT", true}, {"RIGHT", true},
        {"PGUP", true}, {"PGDWN", true}, {"HOME", false}, {"END", false},
        {"F1", false}, {"F2", false}, {"F3", false}, {"F4", false},
        {"F5", false}, {"F6", false}, {"F7", false}, {"F8", false},
        {"F9", false}, {"F10", false}, {"F11", false}
    };
    for (size_t m = 0; ok && m < sizeof(mod_prefixes) / sizeof(mod_prefixes[0]); m++) {
        for (size_t k = 0; ok && k < sizeof(nav_keys) / sizeof(nav_keys[0]); k++) {
            ok = sb_appendf(out, "%s%s%s script-binding %s/input\n",
                            mod_prefixes[m], nav_keys[k].key,
                            nav_keys[k].rep ? " repeatable" : "", cname);
        }
    }

    /* Modified printable shortcuts */
    for (char c = 'a'; ok && c <= 'z'; c++) {
        ok = sb_appendf(out, "Ctrl+%c script-binding %s/input\n", c, cname) &&
             sb_appendf(out, "Ctrl+Shift+%c script-binding %s/input\n", c, cname);
    }
    static const char *const ctrl_punct[] = {
        "[", "]", "/", "-", "=", "\\", ";", "'", ",", "."
    };
    for (size_t i = 0; ok && i < sizeof(ctrl_punct) / sizeof(ctrl_punct[0]); i++) {
        ok = sb_appendf(out, "Ctrl+%s script-binding %s/input\n", ctrl_punct[i], cname);
    }

    /* Additional configured modifier+key combinations (no WM shortcuts hardcoded) */
    if (cfg) {
        for (size_t i = 0; ok && i < cfg->key_binding_count; i++) {
            const KeyBinding *kb = &cfg->key_bindings[i];
            if (kb->mods == 0) continue;
            char kname[16];
            if (!config_mpv_key_name(kb->keysym, kname, sizeof(kname))) continue;
            ok = sb_appendf(out, "%s%s%s%s%s script-binding %s/input\n",
                            (kb->mods & TT_MOD_CTRL) ? "Ctrl+" : "",
                            (kb->mods & TT_MOD_ALT) ? "Alt+" : "",
                            (kb->mods & TT_MOD_SHIFT) ? "Shift+" : "",
                            (kb->mods & TT_MOD_SUPER) ? "Meta+" : "",
                            kname, cname);
        }
    }

    /* Catch-all so unmapped keys never leak to mpv while exclusive */
    ok = ok && sb_appendf(out, "UNMAPPED repeatable script-binding %s/noop\n", cname);

    if (!ok || !out->data) {
        sb_free(out);
        return false;
    }
    return true;
}
