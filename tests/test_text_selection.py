#!/usr/bin/env python3
"""Exercise the real Pango selection helpers and verify plugin hide cleanup."""
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent

PROBE = r'''
#include "ui.c"
#include "model.c"
#define tt_open_url original_open_url
#include "util.c"
#undef tt_open_url
#include "config.c"
#include "player.c"
#include <assert.h>

static char clipboard[256];
static int redraws;
static bool clipboard_fail;
static int links_opened, activations;
bool tt_open_url(const char *url,char *err,size_t cap) {
    (void)url;(void)err;(void)cap;links_opened++;return true;
}
static void activate(void *ctx,size_t index) {(void)ctx;(void)index;activations++;}
bool wayland_clipboard_copy(WaylandApp *wl, const char *text) {
    (void)wl; if (!text || clipboard_fail) return false;
    snprintf(clipboard, sizeof(clipboard), "%s", text); return true;
}
void wayland_request_redraw(WaylandApp *wl) {(void)wl; redraws++;}
void wayland_set_cursor(WaylandApp *wl, TtCursorShape shape) {(void)wl; (void)shape;}

static void set_selection(UiState *ui, int field, size_t start, size_t end) {
    size_t len = 0;
    const char *text = detail_selection_text(ui, field, &len);
    ui->text_selection_field = field;
    ui->text_selection_anchor = start;
    ui->text_selection_extent = end;
    ui->text_selection_source_len = len;
    ui->text_selection_source_hash = detail_text_hash(text, len);
    snprintf(ui->text_selection_item_id, sizeof(ui->text_selection_item_id), "%s", ui->detail_item.id);
}

int main(void) {
    TuiTubeConfig cfg = {0};
    cfg.scale = 1.0; cfg.font_size = 13; cfg.thumb_size = 72;
    cfg.original_titles = false; cfg.theme_name = "dark"; cfg.font = tt_strdup("Sans");
    UiState ui = {0};
    ui.cfg = &cfg; ui.has_detail_item = true; ui.font_family = "Sans";
    ui.detail_item.kind = ITEM_VIDEO; snprintf(ui.detail_item.id, sizeof(ui.detail_item.id), "selection-item");
    ui.detail_item.title = tt_strdup("Alpha 世界 👩‍💻 אבג");
    ui.detail_item.description = tt_strdup("first line\nsecond 世界");
    PangoContext *pctx = pango_font_map_create_context(PANGO_FONT_MAP(pango_cairo_font_map_get_default()));
    ui.measure_pl = pango_layout_new(pctx);
    g_object_unref(pctx);

    Layout layout = {0};
    layout.detail_title = (Rect){0.0, 0.0, 92.0, 120.0};
    prepare_detail_selection_layout(&ui, &layout, TEXT_SELECTION_TITLE,
                                   ui.measure_pl, ui.detail_item.title);
    size_t world = (size_t)(strstr(ui.detail_item.title, "世界") - ui.detail_item.title);
    size_t start = 0, end = 0;
    detail_select_word(ui.measure_pl, ui.detail_item.title, strlen(ui.detail_item.title), world, &start, &end);
    assert(start < end && end <= strlen(ui.detail_item.title));
    assert(g_utf8_validate(ui.detail_item.title + start, (gssize)(end - start), NULL));

    const char *punctuation = ".\xCC\x81";
    pango_layout_set_text(ui.measure_pl, punctuation, -1);
    detail_select_word(ui.measure_pl, punctuation, strlen(punctuation), 0, &start, &end);
    assert(start == 0 && end == strlen(punctuation));

    set_selection(&ui, TEXT_SELECTION_TITLE, 0, strlen("Alpha"));
    assert(copy_text_selection(&ui));
    assert(strcmp(clipboard, "Alpha") == 0);
    size_t prior_redraws = (size_t)redraws;
    ui_clear_text_selection(&ui);
    assert(ui.text_selection_field == TEXT_SELECTION_NONE);
    assert((size_t)redraws == prior_redraws + 1);
    assert(strcmp(clipboard, "Alpha") == 0);

    set_selection(&ui, TEXT_SELECTION_DESCRIPTION, 0, strlen(ui.detail_item.description));
    assert(copy_text_selection(&ui));
    assert(strcmp(clipboard, "first line\nsecond 世界") == 0);
    ui.detail_item.description[0] = 'X';
    assert(!copy_text_selection(&ui));

    free(ui.detail_item.title); free(ui.detail_item.description); free(cfg.font);
    g_object_unref(ui.measure_pl);
    pango_cairo_font_map_set_default(NULL); FcFini();
    return 0;
}
'''

packages = ["cairo", "pangocairo", "fontconfig", "glib-2.0", "libcurl", "yyjson", "sqlite3", "xkbcommon"]
flags = shlex.split(subprocess.check_output(["pkg-config", "--cflags", "--libs", *packages], text=True))
with tempfile.TemporaryDirectory(prefix="tuitube-selection-", dir=ROOT / "build") as directory:
    source = Path(directory) / "probe.c"
    binary = Path(directory) / "probe"
    source.write_text(PROBE)
    subprocess.run([
        "cc", "-std=c17", "-D_POSIX_C_SOURCE=200809L", "-D_XOPEN_SOURCE=700", "-Isrc", "-Ibuild", "-Ibuild/gen",
        "-O1", "-g", "-ffunction-sections", "-fdata-sections", "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer", "-Wl,--gc-sections", str(source), "-o", str(binary),
        *flags, "-lpthread", "-lm", "-ldl",
    ], cwd=ROOT, check=True)
    subprocess.run([str(binary)], cwd=ROOT, check=True)

def function(name):
    source = (ROOT / "src/mpv_plugin.c").read_text()
    start = source.rfind("\n", 0, source.index(f" {name}(")) + 1
    return source[start:source.index("\n}\n", start) + 3]


HOST = r'''
#include "app.h"
#include "mpv_cplugin.h"
cairo_surface_t *thumb_cache_get(ThumbCache *tc,const char *key){(void)tc;(void)key;return NULL;}
void image_resolve_thumb_url(ItemKind kind,const char *id,const char *raw,char *out,size_t cap){
    (void)kind;(void)id;(void)raw;if(cap)out[0]=0;
}
struct WaylandApp {
    mpv_handle *mpv; AppState *app;
    bool visible, dirty, quit;
    int osd_w, osd_h, logical_w, logical_h;
    double hidpi_scale, mouse_phys_x, mouse_phys_y;
};
enum { OBS_MOUSE = 4, TT_OVERLAY_ID = 61 };
static int disabled;
int mpv_get_property(mpv_handle *m, const char *n, mpv_format f, void *o) {
    (void)m;(void)n;(void)f;(void)o;return -1;
}
int mpv_command(mpv_handle *m, const char **args) {
    (void)m;if (!strcmp(args[0],"disable-section")) disabled++; return 0;
}
int mpv_observe_property(mpv_handle *m, uint64_t u, const char *n, mpv_format f) {
    (void)m;(void)u;(void)n;(void)f;return 0;
}
int mpv_unobserve_property(mpv_handle *m, uint64_t u) {(void)m;(void)u;return 0;}
void mpv_free_node_contents(mpv_node *n) {(void)n;}
static void update_mouse_pos_node(WaylandApp *w, const mpv_node *n) {(void)w;(void)n;}
static void sync_host_ime(WaylandApp *w) {(void)w;}
static void release_fb(WaylandApp *w) {(void)w;}
static void trim_process_heap(void) {}
void app_release_hidden_resources(AppState *a) {(void)a;}
void app_skip_sponsor(AppState *a) {(void)a;}
bool wayland_needs_csd(const WaylandApp *w) {(void)w;return false;}
bool wayland_is_maximized(const WaylandApp *w) {(void)w;return false;}
void wayland_set_opaque(WaylandApp *w, bool b) {(void)w;(void)b;}
void wayland_request_quit(WaylandApp *w) {(void)w;}
void wayland_start_move(WaylandApp *w) {(void)w;}
void wayland_start_resize(WaylandApp *w, uint32_t e) {(void)w;(void)e;}
void wayland_toggle_maximize(WaylandApp *w) {(void)w;}
void wayland_minimize(WaylandApp *w) {(void)w;}
char *wayland_clipboard_paste(WaylandApp *w) {(void)w;return NULL;}
void wayland_ime_set_enabled(WaylandApp *w, bool b) {(void)w;(void)b;}
void wayland_ime_set_surrounding(WaylandApp *w,const char *s,int32_t c,int32_t a,bool e) {
    (void)w;(void)s;(void)c;(void)a;(void)e;
}
void wayland_ime_set_cursor_rect(WaylandApp *w,int32_t x,int32_t y,int32_t a,int32_t b) {
    (void)w;(void)x;(void)y;(void)a;(void)b;
}
'''
ESCAPE = r'''
static void pointer(UiState *u,TtMouseButton b,bool down,bool twice,double x,double y) {
    double sc=config_effective_ui_scale(u->cfg);
    ui_on_pointer_button(u,b,down,twice,x*sc,y*sc);
}
static void motion(UiState *u,double x,double y) {
    double sc=config_effective_ui_scale(u->cfg);ui_on_pointer_motion(u,x*sc,y*sc);
}
static void input_regressions(UiState *u) {
    u->cfg->infinite_scroll=false;u->win_w=1100;u->win_h=850;
    u->font_family="Sans";u->focus_zone=FOCUS_DETAIL;u->selected_idx=0;
    u->cbs.on_activate_item=activate;
    MediaItem item={.kind=ITEM_VIDEO,.id="input",.title="Alpha beta 世界 👩‍💻 אבג é",
        .description="first line\nhttps://example.org/path\nsecond 世界\nthird line"};
    assert(media_list_append_copy(&u->list,&item));
    assert(media_item_copy(&u->detail_item,&item));u->has_detail_item=true;
    PangoContext *ctx=pango_font_map_create_context(PANGO_FONT_MAP(pango_cairo_font_map_get_default()));
    u->measure_pl=pango_layout_new(ctx);g_object_unref(ctx);
    for(int scale=0;scale<2;scale++) {
        u->cfg->scale=scale?1.25:1.0;
        cairo_surface_t *s=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1100,850);
        cairo_t *cr=cairo_create(s);cairo_scale(cr,u->cfg->scale,u->cfg->scale);
        Layout l;compute_layout(u,&l);
        render_right_pane(u,cr,&l);u->last_layout=l;u->has_last_layout=true;
        PangoLayout *reference=pango_cairo_create_layout(cr);
        desc_layout_apply(u,reference,item.description,desc_text_width(u,&l));
        PangoRectangle second={0};pango_layout_index_to_pos(reference,11,&second);
        size_t second_line = detail_pos_from_point(u,&l,TEXT_SELECTION_DESCRIPTION,
            l.desc_area.x+second.x/(double)PANGO_SCALE+0.1,
            l.desc_area.y+(second.y+second.height/2)/(double)PANGO_SCALE);
        assert(second_line==11);g_object_unref(reference);
        cairo_set_source_rgb(cr,0.11,0.22,0.33);
        set_selection(u,TEXT_SELECTION_TITLE,0,5);
        draw_detail_selection(cr,u,&l,u->measure_pl,TEXT_SELECTION_TITLE);
        double red=0.0,green=0.0,blue=0.0,alpha=0.0;
        cairo_pattern_get_rgba(cairo_get_source(cr),&red,&green,&blue,&alpha);
        assert(red > 0.10 && red < 0.12 && green > 0.21 && green < 0.23 &&
               blue > 0.32 && blue < 0.34 && alpha > 0.99);
        ui_clear_text_selection(u);
        double x=l.detail_title.x,y=l.detail_title.y+5;
        pointer(u,TT_BTN_LEFT,true,false,x+1,y);
        assert(u->text_selection_dragging && u->focus_zone==FOCUS_DETAIL);
        motion(u,x+45,y);assert(detail_selection_valid(u));
        int before=redraws;motion(u,x+45,y);assert(redraws==before);
        pointer(u,TT_BTN_LEFT,false,false,x+45,y);assert(!u->text_selection_dragging);
        assert(copy_text_selection(u));char saved[256];snprintf(saved,sizeof(saved),"%s",clipboard);
        pointer(u,TT_BTN_RIGHT,true,false,x+20,y);
        bool found=false;for(size_t i=0;i<u->ctx_menu.count;i++)
            if(u->ctx_menu.actions[i]==CTX_ACT_COPY_SELECTION)found=true;
        assert(found && detail_selection_valid(u));
        assert(copy_ctx_selection(u) && !strcmp(clipboard,saved));u->ctx_menu.open=false;
        pointer(u,TT_BTN_LEFT,true,false,x+45,y);motion(u,x+1,y);
        pointer(u,TT_BTN_LEFT,false,false,x+1,y);assert(detail_selection_valid(u));
        assert(copy_text_selection(u) && !strcmp(clipboard,saved));
        pointer(u,TT_BTN_LEFT,true,true,x+10,y);
        pointer(u,TT_BTN_LEFT,false,true,x+10,y);
        assert(copy_text_selection(u) && !strcmp(clipboard,"Alpha"));
        clipboard_fail=true;assert(!copy_text_selection(u) && !strcmp(clipboard,"Alpha"));clipboard_fail=false;
        ui_on_key(u,TT_MOD_CTRL,XKB_KEY_c,"",true);assert(!strcmp(clipboard,"Alpha"));
        int plays=activations;ui_on_key(u,0,XKB_KEY_Return,"",true);assert(activations==plays+1);
        ui_on_key(u,0,XKB_KEY_Tab,"",true);assert(!u->text_selection_field);
        set_focus_zone(u,FOCUS_DETAIL);
        set_selection(u,TEXT_SELECTION_TITLE,0,5);
        KeyBinding remap={.action=ACT_COPY_VIDEO_URL,.mods=TT_MOD_CTRL,.keysym=XKB_KEY_C};
        KeyBinding *bindings=u->cfg->key_bindings;size_t n=u->cfg->key_binding_count;
        u->cfg->key_bindings=&remap;u->cfg->key_binding_count=1;
        ui_on_key(u,TT_MOD_CTRL,XKB_KEY_c,"",true);assert(strstr(clipboard,"input"));
        u->cfg->key_bindings=bindings;u->cfg->key_binding_count=n;
        set_focus_zone(u,FOCUS_SEARCH);strcpy(u->search_buf,"search text");u->search_len=11;u->search_sel_all=true;
        ui_on_key(u,TT_MOD_CTRL,XKB_KEY_c,"",true);assert(!strcmp(clipboard,"search text"));
        set_focus_zone(u,FOCUS_DETAIL);u->search_len=0;u->search_buf[0]=0;
        /* Release without motion ends the gesture; leave cancels a missing release. */
        pointer(u,TT_BTN_LEFT,true,false,x+5,y);ui_on_pointer_leave(u);
        assert(!u->text_selection_dragging && !u->text_selection_pending_link);
        /* Use the real rendered hyperlink rectangle for click-vs-drag. */
        assert(u->desc_link_rect_count>0);
        TtRectF link=u->desc_link_rects[0].rect;
        double lx=l.desc_area.x+link.x+1,ly=l.desc_area.y+link.y+link.h/2-u->desc_scroll_y;
        int opened=links_opened;
        pointer(u,TT_BTN_LEFT,true,false,lx,ly);assert(links_opened==opened);
        pointer(u,TT_BTN_LEFT,false,false,lx,ly);assert(links_opened==opened+1);
        pointer(u,TT_BTN_LEFT,true,false,lx,ly);motion(u,lx+50,ly);
        pointer(u,TT_BTN_LEFT,false,false,lx+50,ly);assert(links_opened==opened+1);
        assert(detail_selection_valid(u));
        set_selection(u,TEXT_SELECTION_DESCRIPTION,0,strlen(u->detail_item.description));
        assert(copy_text_selection(u) && !strcmp(clipboard,item.description));
        /* Reflow retains byte offsets and cancels pending link presses. */
        ui_on_resize(u,1000,750);assert(detail_selection_valid(u) && !u->text_selection_dragging);
        set_selection(u,TEXT_SELECTION_TITLE,0,5);
        MediaItem same={0};assert(media_item_copy(&same,&u->detail_item));
        ui_set_detail_item(u,&same);assert(!u->text_selection_field);media_item_free_fields(&same);
        cairo_destroy(cr);cairo_surface_destroy(s);
        ui_clear_text_selection(u);
    }
    /* Every grapheme maps to cursor boundaries at narrow wrap widths. */
    const char *unicode[]={"é","👩‍💻","世界","אבג"};
    for(size_t i=0;i<4;i++) {
        pango_layout_set_text(u->measure_pl,unicode[i],-1);pango_layout_set_width(u->measure_pl,30*PANGO_SCALE);
        for(size_t j=0;j<=strlen(unicode[i]);j++) {
            size_t b=detail_cursor_boundary(u->measure_pl,unicode[i],strlen(unicode[i]),j);
            assert(b<=strlen(unicode[i]) && g_utf8_validate(unicode[i],b,NULL));
        }
    }
    /* Probe character positions across actual scaled wraps, not just line starts. */
    const char *wrapped="Alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu "
        "nu xi omicron pi rho sigma tau upsilon phi chi psi omega "
        "Alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu";
    free(u->detail_item.title);u->detail_item.title=tt_strdup(wrapped);
    free(u->detail_item.description);u->detail_item.description=tt_strdup(wrapped);
    const double scales[]={1.0,1.25,1.5};
    for(size_t si=0;si<3;si++) {
        u->cfg->scale=scales[si];u->win_w=1100;u->win_h=1100;
        cairo_surface_t *s=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1100,1100);
        cairo_t *cr=cairo_create(s);cairo_scale(cr,scales[si],scales[si]);
        Layout l;compute_layout(u,&l);render_right_pane(u,cr,&l);
        for(int field=TEXT_SELECTION_TITLE;field<=TEXT_SELECTION_DESCRIPTION;field++) {
            PangoLayout *reference=field==TEXT_SELECTION_TITLE
                ? u->detail_title_layout : u->detail_desc_layout;
            Rect r=field==TEXT_SELECTION_TITLE ? l.detail_title : l.desc_area;
            assert(reference && pango_layout_get_line_count(reference)>1);
            for(size_t byte=0;byte<strlen(wrapped);byte++) {
                if(wrapped[byte]==' ')continue;
                PangoRectangle pos;pango_layout_index_to_pos(reference,(int)byte,&pos);
                double x=r.x+(pos.x+pos.width/4)/(double)PANGO_SCALE;
                double y=r.y+(pos.y+pos.height/2)/(double)PANGO_SCALE;
                if(field==TEXT_SELECTION_DESCRIPTION)y-=u->desc_scroll_y;
                assert(detail_pos_from_point(u,&l,field,x,y)==byte);
            }
        }
        cairo_destroy(cr);cairo_surface_destroy(s);
    }
    const char *rtl="אבגדה";
    free(u->detail_item.title);u->detail_item.title=tt_strdup(rtl);
    u->cfg->scale=1.0;u->win_w=1100;u->win_h=850;
    cairo_surface_t *rtl_surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1100,850);
    cairo_t *rtl_cr=cairo_create(rtl_surface);cairo_scale(rtl_cr,u->cfg->scale,u->cfg->scale);
    Layout rtl_layout;compute_layout(u,&rtl_layout);
    render_right_pane(u,rtl_cr,&rtl_layout);
    PangoLayout *rtl_ref=u->detail_title_layout;
    assert(rtl_ref);
    for(int i=0;i<5;i++) {
        size_t byte=(size_t)(g_utf8_offset_to_pointer(rtl,i)-rtl);
        PangoRectangle pos; pango_layout_index_to_pos(rtl_ref,(int)byte,&pos);
        size_t hit=detail_pos_from_point(u,&rtl_layout,TEXT_SELECTION_TITLE,
            rtl_layout.detail_title.x+(pos.x+pos.width/2)/(double)PANGO_SCALE,
            rtl_layout.detail_title.y+pos.y/(double)PANGO_SCALE+2.0);
        assert(hit==byte);
    }
    cairo_destroy(rtl_cr);cairo_surface_destroy(rtl_surface);
    g_clear_object(&u->detail_title_layout);g_clear_object(&u->detail_desc_layout);
    desc_links_reset(u);g_clear_object(&u->measure_pl);
    media_item_free_fields(&u->detail_item);media_list_free(&u->list);u->has_detail_item=false;
    free(u->search_buf);u->search_buf=NULL;u->search_len=u->search_cap=0;
    pango_cairo_font_map_set_default(NULL);FcFini();
}
static void send_escape(WaylandApp *w) {
    const char *args[]={"key-binding","input","p","ESC",""};
    mpv_event_client_message msg={.num_args=5,.args=args};
    handle_client_message(w,&msg);
}
int main(void) {
    TuiTubeConfig cfg={0};config_init_defaults(&cfg);
    UiState ui={0};ui.cfg=&cfg;ui.focus_zone=FOCUS_DETAIL;
    AppState app={0};app.ui=&ui;
    WaylandApp w={.mpv=(mpv_handle *)1,.app=&app,.visible=true};ui.wl=&w;
    ui.search_buf=calloc(128,1);ui.search_cap=128;
    input_regressions(&ui);
    ui.search_buf=calloc(128,1);ui.search_cap=128;
    for (int selected=0;selected<2;selected++) {
        w.visible=true;
        ui.text_selection_field=selected ? TEXT_SELECTION_TITLE : TEXT_SELECTION_NONE;
        int before=disabled;send_escape(&w);
        assert(!w.visible && disabled==before+1);
        assert(ui.text_selection_field==TEXT_SELECTION_NONE);
    }
    for (int mode=0;mode<4;mode++) {
        for (int selected=0;selected<2;selected++) {
            w.visible=true;ui.focus_zone=mode==0 ? FOCUS_SEARCH : FOCUS_DETAIL;
            ui.show_help=mode==1;ui.ctx_menu.open=mode==2;
            if(mode==3)settings_open(&ui);
            ui.search_len=mode==0 ? 1 : 0;
            ui.text_selection_field=selected ? TEXT_SELECTION_TITLE : TEXT_SELECTION_NONE;
            send_escape(&w);
            assert(w.visible && ui.text_selection_field==TEXT_SELECTION_NONE);
            assert(!ui.show_help && !ui.ctx_menu.open);
            send_escape(&w);assert(!w.visible);
        }
    }
    w.visible=true;ui.text_selection_field=TEXT_SELECTION_TITLE;
    const char *args[]={"tuitube-toggle"};mpv_event_client_message msg={.num_args=1,.args=args};
    handle_client_message(&w,&msg);assert(!w.visible && !ui.text_selection_field);
    handle_client_message(&w,&msg);assert(w.visible && !ui.text_selection_field);
    free(ui.search_buf);config_free(&cfg);return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="tuitube-escape-", dir=ROOT / "build") as directory:
    source = Path(directory) / "probe.c"
    binary = Path(directory) / "probe"
    prelude = PROBE[:PROBE.index("int main(void)")]
    source.write_text(prelude + HOST + "\n".join(function(name) for name in
        ["mpv_overlay_set_visible", "has_binding_suffix", "handle_client_message"]) + ESCAPE)
    subprocess.run([
        "cc", "-std=c17", "-D_POSIX_C_SOURCE=200809L", "-D_XOPEN_SOURCE=700", "-Isrc", "-Ibuild", "-Ibuild/gen",
        "-O1", "-g", "-ffunction-sections", "-fdata-sections", "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer", "-Wl,--gc-sections", str(source), str(ROOT / "src/innertube.c"), "-o", str(binary),
        *flags, "-lpthread", "-lm", "-ldl",
    ], cwd=ROOT, check=True)
    subprocess.run([str(binary)], cwd=ROOT, check=True)
print("Pango selection and real overlay Escape dispatch regression passed")
