#define _GNU_SOURCE
#include "regression_support.h"
#include "app.h"
#include "util.h"
#include "wayland.h"
#include <pango/pangocairo.h>
static int quits;
static void review_quit(WaylandApp *wl) {(void)wl;quits++;}
#define wayland_request_quit review_quit
static int font_measurements;
static bool fail_text_copy, fail_text_cache;
static void *ui_test_calloc(size_t n,size_t size);
static char *ui_test_strdup(const char *text);
static unsigned long text_layouts, text_sets, text_sizes, text_fonts;
static bool capture_help;
static char help_capture[16384];
static PangoLayout *counted_layout(cairo_t *cr) { ++text_layouts; return pango_cairo_create_layout(cr); }
static void counted_text(PangoLayout *p,const char *t,int n) {
    ++text_sets;
    if(capture_help && t) {
        size_t used=strlen(help_capture),len=n<0?strlen(t):(size_t)n;
        if(used+len+2<sizeof(help_capture)) {
            memcpy(help_capture+used,t,len);help_capture[used+len]='\n';help_capture[used+len+1]=0;
        }
    }
    pango_layout_set_text(p,t,n);
}
static void counted_size(PangoLayout *p,int *w,int *h) { ++text_sizes; pango_layout_get_pixel_size(p,w,h); }
static void counted_font(PangoLayout *p,const PangoFontDescription *f) { ++text_fonts; pango_layout_set_font_description(p,f); }
static bool simulated_download;
static bool check_theme_labels;
static bool audit_row_labels, audit_views, audit_age;
static double audit_title_alpha;
static bool audit_translucent;
static ColorRGBA audit_preferred;
static double audit_dim;
static int audit_text_count;
static bool check_playing_labels;
static int playing_labels, playing_footers;
static void checked_show_layout(cairo_t *, PangoLayout *);
static PangoFontDescription *counted_font_new(void);
static bool test_download_progress(const char *, double *);
static size_t test_download_summary(double *, char *, size_t);
#define pango_font_description_new counted_font_new
#define calloc ui_test_calloc
#define tt_strdup ui_test_strdup
#define pango_cairo_create_layout counted_layout
#define pango_layout_set_text counted_text
#define pango_layout_get_pixel_size counted_size
#define pango_layout_set_font_description counted_font
#define player_get_download_progress test_download_progress
#define player_get_active_download_summary test_download_summary
#define pango_cairo_show_layout checked_show_layout
bool test_wayland_clipboard_copy(WaylandApp *, const char *);
void test_wayland_request_redraw(WaylandApp *);
void test_wayland_set_cursor(WaylandApp *, TtCursorShape);
bool test_tt_open_url(const char *, char *, size_t);
#define wayland_clipboard_copy test_wayland_clipboard_copy
#define wayland_request_redraw test_wayland_request_redraw
#define wayland_set_cursor test_wayland_set_cursor
#define tt_open_url test_tt_open_url
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/ui.c"
#pragma GCC diagnostic pop
#undef wayland_clipboard_copy
#undef wayland_request_redraw
#undef wayland_set_cursor
#undef tt_open_url
#undef wayland_request_quit
#undef pango_font_description_new
#undef calloc
#undef tt_strdup
#undef pango_cairo_create_layout
#undef pango_layout_set_text
#undef pango_layout_get_pixel_size
#undef pango_layout_set_font_description
#undef player_get_download_progress
#undef player_get_active_download_summary
#undef pango_cairo_show_layout
static Rect playing_label, watched_label, duration_label;
/* Compose the actual text source over its painted background without relying
 * on font-specific antialiasing or comparing a helper with itself. */
static double rendered_text_contrast(cairo_t *cr) {
    double x,y;cairo_get_current_point(cr,&x,&y);
    cairo_surface_t *target=cairo_get_target(cr);
    cairo_surface_flush(target);
    int px=(int)x,py=(int)y;
    assert(px>=0 && py>=0 && px<cairo_image_surface_get_width(target) && py<cairo_image_surface_get_height(target));
    uint32_t rgb=*(uint32_t *)(cairo_image_surface_get_data(target)+py*cairo_image_surface_get_stride(target)+px*4);
    ColorRGBA bg={(rgb>>16)&255,(rgb>>8)&255,rgb&255,255};
    cairo_surface_t *pixel=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1,1);
    cairo_t *p=cairo_create(pixel);
    set_cairo_color(p,bg,1);cairo_paint(p);
    cairo_set_source(p,cairo_get_source(cr));cairo_paint(p);
    cairo_surface_flush(pixel);
    rgb=*(uint32_t *)cairo_image_surface_get_data(pixel);
    ColorRGBA fg={(rgb>>16)&255,(rgb>>8)&255,rgb&255,255};
    double ratio=theme_contrast_ratio(fg,bg);
    cairo_destroy(p);cairo_surface_destroy(pixel);
    return ratio;
}
static void checked_show_layout(cairo_t *cr,PangoLayout *layout) {
    if(audit_row_labels) {
        const char *text=pango_layout_get_text(layout);
        if(!strcmp(text,"Audit row")) {
            double r,g,b;assert(cairo_pattern_get_rgba(cairo_get_source(cr),&r,&g,&b,&audit_title_alpha)==CAIRO_STATUS_SUCCESS);
        }
        audit_views|=strstr(text,"42 views")!=NULL;
        audit_age|=strstr(text,"2 days ago")!=NULL;
        if(!strcmp(text,"Audit row") || !strcmp(text,"Audit author") ||
           strstr(text,"42 views") || strstr(text,"2 days ago")) {
            ++audit_text_count;
            if(audit_translucent) {
                double r,g,b,a;
                assert(cairo_pattern_get_rgba(cairo_get_source(cr),&r,&g,&b,&a)==CAIRO_STATUS_SUCCESS);
                assert(fabs(r-audit_preferred.r/255.0)<0.001);
                assert(fabs(g-audit_preferred.g/255.0)<0.001);
                assert(fabs(b-audit_preferred.b/255.0)<0.001);
                double factor=!strcmp(text,"Audit row")?1:strstr(text,"42 views")?0.70:0.80;
                assert(fabs(a-lround(audit_preferred.a*audit_dim*factor)/255.0)<0.001);
            } else assert(rendered_text_contrast(cr)>=4.5);
        }
    }
    if(check_theme_labels && !strncmp(pango_layout_get_text(layout),"Catppuccin Mocha",15)) {
        assert(!pango_layout_is_ellipsized(layout));
    }
    if(check_playing_labels) {
        const char *text=pango_layout_get_text(layout);
        Rect r={0};int w,h;cairo_get_current_point(cr,&r.x,&r.y);
        pango_layout_get_pixel_size(layout,&w,&h);r.w=w;r.h=h;
        if(!strcmp(text,"PLAYING")) {
            playing_label=r;++playing_labels;
            assert(rendered_text_contrast(cr)>=4.5);
        }
        if(!strcmp(text,"WATCHED")) watched_label=r;
        if(!strcmp(text,"12:34")) duration_label=r;
        if(!strncmp(text,"Now playing: ",13)) ++playing_footers;
    }
    pango_cairo_show_layout(cr,layout);
}
static PangoFontDescription *counted_font_new(void) {font_measurements++;return pango_font_description_new();}
static void *ui_test_calloc(size_t n,size_t size) {
    if(fail_text_cache && n==1 && size==sizeof(TextCache))return NULL;
    return calloc(n,size);
}
static char *ui_test_strdup(const char *text) {
    if(fail_text_copy)return NULL;
    return tt_strdup(text);
}
static bool test_download_progress(const char *id,double *progress) {
    (void)id;if(progress)*progress=0.5;return simulated_download;
}
static size_t test_download_summary(double *progress,char *title,size_t cap) {
    if(progress)*progress=0.5;
    if(title && cap)title[0]=0;
    return simulated_download ? 1 : 0;
}
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/mpv_plugin.c"
#pragma GCC diagnostic pop
static char clipboard[256];
static int redraws;
static bool clipboard_fail;
static int links_opened, activations;
static char last_url[2048];
bool test_tt_open_url(const char *url,char *err,size_t cap) {
    (void)err;(void)cap;snprintf(last_url,sizeof(last_url),"%s",url);links_opened++;return true;
}
static void activate(void *ctx,size_t index) {(void)ctx;(void)index;activations++;}
bool test_wayland_clipboard_copy(WaylandApp *wl, const char *text) {
    (void)wl; if (!text || clipboard_fail) return false;
    snprintf(clipboard, sizeof(clipboard), "%s", text); return true;
}
void test_wayland_request_redraw(WaylandApp *wl) {(void)wl; redraws++;}
void test_wayland_set_cursor(WaylandApp *wl, TtCursorShape shape) {(void)wl; (void)shape;}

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

cairo_surface_t *thumb_cache_get(ThumbCache *tc,const char *key){(void)tc;(void)key;return NULL;}
void thumb_cache_flush_ram(ThumbCache *tc){(void)tc;}
void image_resolve_thumb_url(ItemKind kind,const char *id,const char *raw,char *out,size_t cap){
    (void)kind;(void)id;(void)raw;if(cap)out[0]=0;
}

static int disabled;
static int uosc_hides, uosc_restores;
static bool uosc_unavailable, uosc_controls_hidden, overlay_input_enabled;
int mpv_get_property(mpv_handle *m, const char *n, mpv_format f, void *o) {
    (void)m;(void)n;(void)f;(void)o;return -1;
}
int mpv_command(mpv_handle *m, const char **args) {
    (void)m;
    if (!strcmp(args[0],"script-message-to") && !strcmp(args[1],"uosc")) {
        assert(!strcmp(args[2],"disable-elements") && !strcmp(args[3],"tuitube-overlay"));
        if (uosc_unavailable) return -1;
        uosc_controls_hidden=args[4][0]!=0;
        if (uosc_controls_hidden) {
            assert(strstr(args[4],"top_bar") && strstr(args[4],"timeline") &&
                   strstr(args[4],"controls") && strstr(args[4],"volume"));
            uosc_hides++;
        } else {
            assert(!overlay_input_enabled);
            uosc_restores++;
        }
    } else if (!strcmp(args[0],"enable-section")) {
        assert(uosc_unavailable || uosc_controls_hidden);
        assert(!strcmp(args[1],"tuitube_overlay") && !strcmp(args[2],"exclusive"));
        overlay_input_enabled=true;
    } else if (!strcmp(args[0],"disable-section")) {
        disabled++;overlay_input_enabled=false;
    } else {
        /* Settings input must never issue fullscreen, window, or quit commands. */
        assert(!strcmp(args[0],"overlay-remove"));
    }
    return 0;
}
int mpv_observe_property(mpv_handle *m, uint64_t u, const char *n, mpv_format f) {
    (void)m;(void)u;(void)n;(void)f;return 0;
}
int mpv_unobserve_property(mpv_handle *m, uint64_t u) {(void)m;(void)u;return 0;}
void mpv_free_node_contents(mpv_node *n) {(void)n;}
void app_release_hidden_resources(AppState *a) {(void)a;}
void app_skip_sponsor(AppState *a) {(void)a;}
int mpv_set_property(mpv_handle *m,const char *n,mpv_format f,void *v) {(void)m;(void)n;(void)f;(void)v;return 0;}
static void test_selection_helpers(void) {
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

    for (int field=0;field<3;field++) {
        clipboard_fail=false;copy_item_field_from(&ui,&ui.detail_item,field);
        assert(strstr(ui.status_text,"Copied"));
        clipboard_fail=true;copy_item_field_from(&ui,&ui.detail_item,field);
        assert(strstr(ui.status_text,"Could not copy"));
    }
    clipboard_fail=false;
    MediaItem empty={0};copy_item_field_from(&ui,&empty,2);
    assert(strstr(ui.status_text,"Could not copy"));
    str_list_add(&ui.inflight_keys,&ui.inflight_count,&ui.inflight_cap,"retry");
    ui_on_thumb_request_failed(&ui,"retry");
    assert(!ui.inflight_count && !ui.failed_count);
    str_list_add(&ui.inflight_keys,&ui.inflight_count,&ui.inflight_cap,"retry");
    assert(ui.inflight_count==1);
    str_list_free(&ui.inflight_keys,&ui.inflight_count,&ui.inflight_cap);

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

    return;
}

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

}
static void send_escape(WaylandApp *w) {
    const char *args[]={"key-binding","input","p","ESC",""};
    mpv_event_client_message msg={.num_args=5,.args=args};
    handle_client_message(w,&msg);
}
static void test_settings_overlay_controls(void) {
    TuiTubeConfig cfg;config_init_defaults(&cfg);cfg.scale=1;
    UiState ui={.cfg=&cfg,.font_family="Sans"};
    PangoContext *context=pango_font_map_create_context(pango_cairo_font_map_get_default());
    ui.measure_pl=pango_layout_new(context);g_object_unref(context);
    AppState app={.ui=&ui};
    WaylandApp w={.mpv=(mpv_handle *)1,.app=&app,.fb_fd=-1};ui.wl=&w;
    const struct {int width,height;double hidpi;} sizes[]={
        {1280,720,1},{1920,1080,1},{2560,1440,1},{3840,2160,2},{640,400,1}
    };
    for (int unavailable=0;unavailable<2;unavailable++) {
        uosc_unavailable=unavailable;
        for (size_t i=0;i<sizeof(sizes)/sizeof(sizes[0]);i++) {
            w.osd_w=sizes[i].width;w.osd_h=sizes[i].height;w.hidpi_scale=sizes[i].hidpi;
            int hides=uosc_hides,restores=uosc_restores;
            mpv_overlay_set_visible(&w,true);
            assert(w.visible && overlay_input_enabled);
            assert(uosc_controls_hidden==!unavailable);
            assert(uosc_hides==hides+!unavailable);
            mpv_overlay_set_visible(&w,true);assert(uosc_hides==hides+!unavailable);
            Layout layout;compute_layout(&ui,&layout);
            w.mouse_phys_x=(layout.btn_settings.x+layout.btn_settings.w/2)*w.osd_w/w.logical_w;
            w.mouse_phys_y=(layout.btn_settings.y+layout.btn_settings.h/2)*w.osd_h/w.logical_h;
            const char *states[]={"d","u","p"};
            for (size_t j=0;j<sizeof(states)/sizeof(states[0]);j++) {
                if (j==2) {
                    send_escape(&w);assert(ui.settings.mode==SETTINGS_CLOSED && w.visible);
                }
                const char *args[]={"key-binding","input",states[j],"MBTN_LEFT",""};
                mpv_event_client_message msg={.num_args=5,.args=args};handle_client_message(&w,&msg);
                assert(ui.settings.mode==SETTINGS_PREVIEW && w.visible);
            }
            send_escape(&w);assert(ui.settings.mode==SETTINGS_CLOSED && w.visible);
            send_escape(&w);assert(!w.visible && !overlay_input_enabled && !uosc_controls_hidden);
            assert(uosc_restores==restores+!unavailable);
            mpv_overlay_set_visible(&w,false);assert(uosc_restores==restores+!unavailable);
        }
    }
    uosc_unavailable=false;
    mpv_overlay_set_visible(&w,true);int restores=uosc_restores;
    w.quit=true;mpv_overlay_set_visible(&w,false);
    assert(!w.visible && uosc_restores==restores); /* mpv is already shutting down. */
    g_clear_object(&ui.measure_pl);config_free(&cfg);
}
static void test_settings_pending_preferences(void) {
    char dir[PATH_MAX];regression_temp_dir(dir,sizeof(dir));
    char *path=tt_path_join(dir,"tuitube.json"),*lock=tt_asprintf("%s.lock",path);
    const char *raw="{\"max_feed_age\":\"36 hours\",\"max_feed_videos_per_channel\":42,\"video_format\":\"bv/b\",\"all_codecs\":true}";
    assert(tt_write_file_atomic(path,raw,strlen(raw)));
    TuiTubeConfig cfg;assert(config_load(&cfg,dir));
    UiState u={.cfg=&cfg,.font_family="Sans",.win_w=640,.win_h=400};
    PangoContext *ctx=pango_font_map_create_context(pango_cairo_font_map_get_default());
    u.measure_pl=pango_layout_new(ctx);g_object_unref(ctx);
    AppState app={.ui=&u};WaylandApp w={.app=&app,.visible=true,.hidpi_scale=1};u.wl=&w;
    const int rows[]={ROW_HIDE_SHORTS,ROW_FEED_HIDE_SHORTS,ROW_HIDE_MEMBERS_ONLY,
        ROW_ORIGINAL_TITLES,ROW_PLAYBACK_OSD,ROW_REUSE_PLAYER,ROW_FEED_AGE,ROW_FEED_LIMIT,ROW_AUTO_RETRY};
    settings_open(&u);assert(ROW_COUNT==21 && u.settings.pending[ROW_FEED_AGE]==-1);
    SettingsValues original=settings_values(&u);
    for(size_t i=0;i<sizeof(rows)/sizeof(*rows);i++) {
        SettingsValues next=settings_values(&u);int row=rows[i];
        next.options[row]=row==ROW_FEED_AGE?0:row==ROW_FEED_LIMIT?100:!next.options[row];
        settings_apply(&u,row,next);assert(settings_changed(&u)&(1u<<row));
        settings_reset(&u,row);
        settings_apply(&u,row,original);
        assert(!settings_changed(&u));
    }
    assert(!cfg.hide_shorts && !cfg.feed_hide_shorts && cfg.hide_members_only && cfg.original_titles);
    assert(cfg.feed_use_rss);
    assert(!cfg.allow_hdr && cfg.reuse_player && cfg.max_feed_videos_per_channel==42 && !strcmp(cfg.max_feed_age,"36 hours"));
    settings_apply(&u,ROW_AUTO_RETRY,(SettingsValues){.options={[ROW_AUTO_RETRY]=0}});
    settings_apply(&u,ROW_FEED_HIDE_SHORTS,(SettingsValues){.options={[ROW_FEED_HIDE_SHORTS]=1}});
    assert(cfg.feed_use_rss && !cfg.feed_hide_shorts);
    settings_apply(&u,ROW_HIDE_SHORTS,(SettingsValues){.options={[ROW_HIDE_SHORTS]=1}});
    settings_key(&u,0,XKB_KEY_Escape,"",true);assert(u.settings.mode==SETTINGS_CLOSED && !cfg.hide_shorts);
    assert(cfg.feed_use_rss && !cfg.feed_hide_shorts);
    settings_open(&u);
    settings_apply(&u,ROW_FEED_HIDE_SHORTS,(SettingsValues){.options={[ROW_FEED_HIDE_SHORTS]=1}});
    assert(u.settings.pending[ROW_AUTO_RETRY] && cfg.mpv_auto_retry && cfg.feed_use_rss);
    assert(u.settings.focus==ROW_QUALITY && settings_row_locked(&u.settings,ROW_CODEC));
    settings_key(&u,0,XKB_KEY_Tab,"",true);assert(u.settings.focus==ROW_SPONSOR);
    settings_reset(&u,ROW_FEED_HIDE_SHORTS);
    int limits[]={1,100,0,101,-1};
    const char *numbers[]={"1","100","0","101",""};
    for(size_t i=0;i<sizeof(limits)/sizeof(*limits);i++) {
        u.settings.focus=ROW_FEED_LIMIT;settings_begin_number(&u);
        strcpy(u.settings.number,numbers[i]);
        bool valid=limits[i]>=1 && limits[i]<=100;
        assert(settings_finish_number(&u)==valid);
        if(!valid) {
            settings_activate(&u,ROW_COUNT+1);assert(u.settings.mode==SETTINGS_PREVIEW);
            assert(u.settings.focus==ROW_FEED_LIMIT && u.settings.invalid_number);
            settings_key(&u,0,XKB_KEY_Escape,"",true);
        }
        assert(cfg.max_feed_videos_per_channel==42);
    }
    u.settings.focus=ROW_FEED_LIMIT;settings_begin_number(&u);strcpy(u.settings.number,"42");
    settings_key(&u,0,XKB_KEY_Tab,"",true);assert(!u.settings.editing_number);
    assert(!settings_changed(&u));
    for(int row=ROW_FONT;row<=ROW_THUMB;row++) {
        u.settings.focus=row;settings_begin_number(&u);strcpy(u.settings.number,row==ROW_FONT?"49":"241");
        assert(!settings_finish_number(&u));settings_key(&u,0,XKB_KEY_Escape,"",true);
    }
    /* Unrelated save preserves custom age, raw selector and codec lock. */
    settings_apply(&u,ROW_PLAYBACK_OSD,(SettingsValues){.options={[ROW_PLAYBACK_OSD]=0}});
    settings_activate(&u,ROW_COUNT+1);assert(u.settings.mode==SETTINGS_CONFIRM && cfg.mpv_playback_osd);
    settings_back(&u);assert(!u.settings.pending[ROW_PLAYBACK_OSD] && cfg.mpv_playback_osd);
    settings_activate(&u,ROW_COUNT+1);settings_activate(&u,ROW_COUNT+1);
    assert(u.settings.mode==SETTINGS_SAVED && !cfg.mpv_playback_osd && cfg.all_codecs);
    assert(!strcmp(cfg.max_feed_age,"36 hours") && !strcmp(cfg.video_format,"bv/b"));
    settings_back(&u);settings_open(&u);assert(!u.settings.pending[ROW_PLAYBACK_OSD]);
    /* Reach every row and footer with keyboard and render focus reveal. */
    cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,640,400);
    cairo_t *cr=cairo_create(surface);
    for(int i=0;i<ROW_COUNT+2;i++) {
        u.settings.focus=i;u.settings.reveal=true;render_settings(&u,cr);
        SettingsLayout l;settings_layout(&u,&l);
        Rect r=i<ROW_COUNT?settings_row_control(&l,l.body.y+settings_row_top(l.row,l.control,i)-u.settings.scroll):i==ROW_COUNT?l.back:l.save;
        if(i!=ROW_CODEC && i!=ROW_COUNT+1)assert(settings_hit(&u,r.x+r.w/2,r.y+r.h/2)==i);
        settings_key(&u,0,XKB_KEY_Tab,"",true);
        settings_key(&u,TT_MOD_SHIFT,XKB_KEY_Tab,"",true);
        settings_key(&u,0,XKB_KEY_Down,"",true);settings_key(&u,0,XKB_KEY_Up,"",true);
    }
    u.settings.focus=ROW_FEED_AGE;settings_open_dropdown(&u);
    assert(settings_option_count(&u.settings,ROW_FEED_AGE)==7);
    settings_key(&u,0,XKB_KEY_End,"",true);settings_key(&u,0,XKB_KEY_Return,"",true);
    assert(u.settings.pending[ROW_FEED_AGE]==6);
    /* Mouse reset uses the same scrolling geometry as rendering. */
    u.settings.reveal=true;render_settings(&u,cr);SettingsLayout l;settings_layout(&u,&l);
    Rect reset=settings_reset_rect(&l,settings_row_control(&l,l.body.y+settings_row_top(l.row,l.control,ROW_FEED_AGE)-u.settings.scroll));
    settings_pointer(&u,true,false,reset.x+reset.w/2,reset.y+reset.h/2);
    settings_pointer(&u,false,false,reset.x+reset.w/2,reset.y+reset.h/2);
    assert(u.settings.pending[ROW_FEED_AGE]==3);
    cairo_destroy(cr);cairo_surface_destroy(surface);
    for(size_t i=0;i<sizeof(rows)/sizeof(*rows);i++) {
        int row=rows[i];SettingsValues next=settings_values(&u);
        next.options[row]=row==ROW_FEED_AGE?0:row==ROW_FEED_LIMIT?100:!u.settings.original.options[row];
        settings_apply(&u,row,next);
    }
    u.detail_item=(MediaItem){.kind=ITEM_VIDEO,.id="metadata",
        .title=tt_strdup("localized"),.original_title=tt_strdup("original"),
        .description=tt_strdup("https://example.com/local"),.original_description=tt_strdup("original description")};
    set_selection(&u,TEXT_SELECTION_TITLE,0,2);
    u.has_detail_item=true;
    surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,640,400);cr=cairo_create(surface);
    Layout detail;compute_layout(&u,&detail);render_right_pane(&u,cr,&detail);
    /* With originals enabled, use an original description containing a real link. */
    free(u.detail_item.original_description);
    u.detail_item.original_description=tt_strdup("https://example.com/original");
    detail_layout_cache_clear(&u);render_right_pane(&u,cr,&detail);
    assert(u.desc_link_rect_count>0);
    cairo_destroy(cr);cairo_surface_destroy(surface);
    settings_activate(&u,ROW_COUNT+1);
    assert(strstr(u.settings.message.data,"Previous max_feed_age\n36 hours"));
    assert(strstr(u.settings.message.data,"next Play"));
    assert(cfg.original_titles && cfg.reuse_player && !cfg.hide_shorts);
    /* A conflicting external edit leaves pending and live values intact. */
    const char *external="{\"hide_shorts\":true}";assert(tt_write_file_atomic(path,external,strlen(external)));
    settings_activate(&u,ROW_COUNT+1);assert(u.settings.mode==SETTINGS_CONFIRM && cfg.original_titles);
    settings_activate(&u,ROW_COUNT+1);assert(u.settings.mode==SETTINGS_CONFIRM && cfg.original_titles);
    assert(!cfg.mpv_playback_osd && cfg.mpv_auto_retry);
    assert(u.settings.pending[ROW_HIDE_SHORTS] && u.settings.pending[ROW_FEED_LIMIT]==100);
    /* Restore the original field baseline; unrelated external additions survive. */
    const char *retry="{\"max_feed_age\":\"36 hours\",\"max_feed_videos_per_channel\":42,\"video_format\":\"bv/b\",\"all_codecs\":true,\"mpv_playback_osd\":false,\"allow_hdr\":true,\"external\":1}";
    assert(tt_write_file_atomic(path,retry,strlen(retry)));
    settings_activate(&u,ROW_COUNT+1);settings_activate(&u,ROW_COUNT+1);
    assert(u.settings.mode==SETTINGS_SAVED);
    assert(cfg.hide_shorts && cfg.feed_hide_shorts && !cfg.hide_members_only && !cfg.original_titles);
    assert(cfg.feed_use_rss && !cfg.mpv_auto_retry && cfg.mpv_playback_osd);
    assert(!cfg.allow_hdr && !cfg.reuse_player && cfg.max_feed_videos_per_channel==100);
    assert(!strcmp(cfg.max_feed_age,"1 day") && cfg.max_feed_age_sec==86400);
    assert(u.text_selection_field==TEXT_SELECTION_NONE && !u.desc_link_rect_count && !u.has_last_layout);
    assert(!strcmp(media_item_display_title_for(&u.detail_item,cfg.original_titles),"localized"));
    settings_back(&u);settings_open(&u);
    assert(u.settings.pending[ROW_FEED_AGE]==0 && u.settings.pending[ROW_FEED_LIMIT]==100);
    settings_close(&u,true);
    /* Unknown, empty, and long Custom strings are owned and shown without truncation. */
    for(int custom=0;custom<3;custom++) {
        free(cfg.max_feed_age);
        cfg.max_feed_age=custom==0?tt_strdup(""):custom==1?tt_strdup("30 days"):malloc(2048);
        assert(cfg.max_feed_age);
        if(custom==2) {memset(cfg.max_feed_age,'x',2047);cfg.max_feed_age[2047]=0;}
        settings_open(&u);assert(u.settings.pending[ROW_FEED_AGE]==-1);
        settings_reset(&u,ROW_FEED_AGE);
        settings_activate(&u,ROW_COUNT+1);assert(u.settings.mode==SETTINGS_CONFIRM);
        assert(strstr(u.settings.message.data,"Previous max_feed_age\n"));
        assert(strstr(u.settings.message.data,cfg.max_feed_age));
        settings_back(&u);settings_back(&u);
    }
    /* Opening from nondefault booleans reflects cfg without changing it on Cancel. */
    cfg.hide_shorts=cfg.feed_hide_shorts=cfg.allow_hdr=true;
    cfg.hide_members_only=cfg.original_titles=cfg.reuse_player=false;
    settings_open(&u);SettingsValues loaded=settings_values(&u);
    assert(loaded.options[ROW_HIDE_SHORTS] && loaded.options[ROW_FEED_HIDE_SHORTS] && loaded.options[ROW_PLAYBACK_OSD]);
    assert(!loaded.options[ROW_HIDE_MEMBERS_ONLY] && !loaded.options[ROW_ORIGINAL_TITLES] && !loaded.options[ROW_REUSE_PLAYER]);
    for(size_t i=0;i<sizeof(rows)/sizeof(*rows);i++)settings_reset(&u,rows[i]);
    settings_close(&u,true);
    assert(cfg.hide_shorts && cfg.feed_hide_shorts && cfg.allow_hdr && !cfg.original_titles && !cfg.reuse_player);
    media_item_free_fields(&u.detail_item);
    detail_layout_cache_clear(&u);desc_links_reset(&u);g_clear_object(&u.measure_pl);
    UiState *owned=calloc(1,sizeof(*owned));assert(owned);
    owned->cfg=&cfg;owned->wl=&w;settings_open(owned);
    assert(owned->settings.original_age);ui_destroy(owned);
    config_free(&cfg);
    assert(unlink(path)==0 && unlink(lock)==0);free(path);free(lock);regression_remove_dir(dir);
}

static void test_settings_mocha(void) {
    char dir[PATH_MAX];regression_temp_dir(dir,sizeof(dir));
    char *path=tt_path_join(dir,"tuitube.json"),*lock=tt_asprintf("%s.lock",path);
    const char *original="{/* keep */ \"theme\":\"yuuka\", \"extra\": [1, 2]}\n";
    const char *saved="{/* keep */ \"theme\":\"catppuccin-mocha\", \"extra\": [1, 2]}\n";
    assert(path && lock && tt_write_file_atomic(path,original,strlen(original)));
    TuiTubeConfig cfg;assert(config_load(&cfg,dir));cfg.scale=1;
    UiState u={.cfg=&cfg,.font_family="Sans",.win_w=640,.win_h=400};
    PangoContext *ctx=pango_font_map_create_context(pango_cairo_font_map_get_default());
    u.measure_pl=pango_layout_new(ctx);g_object_unref(ctx);
    AppState app={.ui=&u};WaylandApp w={.app=&app,.visible=true,.hidpi_scale=1};u.wl=&w;
    Theme opening=cfg.theme;
    settings_open(&u);
    assert(settings_option_count(&u.settings,ROW_THEME)==4);
    assert(settings_theme_index("CuStOm")==4 && settings_theme_index("CaTpPuCcIn-MoChA")==3);
    u.settings.focus=ROW_THEME;
    settings_key(&u,0,XKB_KEY_Return,"",true);
    assert(u.settings.dropdown);
    settings_key(&u,0,XKB_KEY_End,"",true);
    int before=redraws;
    settings_key(&u,0,XKB_KEY_Return,"",true);
    assert(!strcmp(cfg.theme_name,"catppuccin-mocha") && redraws>before);
    char value[64];settings_value_text(settings_values(&u),ROW_THEME,value,sizeof(value));
    assert(!strcmp(value,"Catppuccin Mocha"));
    settings_choose(&u,4);assert(!strcmp(cfg.theme_name,"catppuccin-mocha"));
    settings_key(&u,0,XKB_KEY_Escape,"",true);
    assert(u.settings.mode==SETTINGS_CLOSED && !strcmp(cfg.theme_name,"yuuka"));
    assert(!memcmp(&opening,&cfg.theme,sizeof(opening)));
    size_t len;char *bytes=tt_read_file(path,&len);
    assert(bytes && len==strlen(original) && !memcmp(bytes,original,len));free(bytes);

    const int sizes[][3]={{640,400,13},{640,400,20},{1366,900,13},{1366,900,20}};
    char *fonts[]={"Sans","Monospace"};
    check_theme_labels=true;
    for(size_t font=0;font<sizeof(fonts)/sizeof(*fonts);font++) {
        u.font_family=fonts[font];
        for(size_t i=0;i<sizeof(sizes)/sizeof(*sizes);i++) {
            cfg.font_size=sizes[i][2];u.win_w=sizes[i][0];u.win_h=sizes[i][1];
            settings_open(&u);u.settings.focus=ROW_THEME;u.settings.reveal=true;
            cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,u.win_w,u.win_h);
            cairo_t *cr=cairo_create(surface);render_settings(&u,cr);
            SettingsLayout l;settings_layout(&u,&l);
            Rect row=settings_row_control(&l,l.body.y+settings_row_top(l.row,l.control,ROW_THEME)-u.settings.scroll);
            pointer(&u,TT_BTN_LEFT,true,false,row.x+row.w/2,row.y+row.h/2);
            pointer(&u,TT_BTN_LEFT,false,false,row.x+row.w/2,row.y+row.h/2);
            assert(u.settings.dropdown);render_settings(&u,cr);
            SettingsDropdown menu=settings_dropdown_layout(&u.settings,&l);
            assert(menu.visible==4 && menu.box.y>=l.body.y && menu.box.y+menu.box.h<=l.body.y+l.body.h);
            PangoLayout *label=pango_layout_new(pango_layout_get_context(u.measure_pl));
            Rect option=settings_option_rect(&menu,3);
            double scale=settings_theme_text_scale(&u,&l,option,"Catppuccin Mocha");
            settings_style_text(label,&u,"Catppuccin Mocha",option.w,scale,true);
            pango_layout_set_single_paragraph_mode(label,TRUE);
            pango_layout_set_ellipsize(label,PANGO_ELLIPSIZE_END);
            assert(!pango_layout_is_ellipsized(label));
            scale=settings_theme_text_scale(&u,&l,row,"Catppuccin Mocha  ▾");
            settings_style_text(label,&u,"Catppuccin Mocha  ▾",row.w,scale,true);
            assert(!pango_layout_is_ellipsized(label));g_object_unref(label);
            pointer(&u,TT_BTN_LEFT,true,false,option.x+option.w/2,option.y+option.h/2);
            pointer(&u,TT_BTN_LEFT,false,false,option.x+option.w/2,option.y+option.h/2);
            assert(!u.settings.dropdown && !strcmp(cfg.theme_name,"catppuccin-mocha"));
            render_settings(&u,cr);
            settings_activate(&u,ROW_COUNT+1);assert(u.settings.mode==SETTINGS_CONFIRM);
            assert(strstr(u.settings.message.data,"Catppuccin Mocha"));render_settings(&u,cr);
            PangoLayout *summary=u.settings.message_layout;
            assert(summary && !pango_layout_is_ellipsized(summary));
            int width;pango_layout_get_pixel_size(summary,&width,NULL);assert(width<=l.body.w);
            settings_back(&u);settings_back(&u);
            assert(!strcmp(cfg.theme_name,"yuuka") && !memcmp(&opening,&cfg.theme,sizeof(opening)));
            cairo_destroy(cr);cairo_surface_destroy(surface);
        }
    }
    check_theme_labels=false;
    settings_open(&u);u.settings.focus=ROW_THEME;settings_choose(&u,3);
    settings_activate(&u,ROW_COUNT+1);settings_activate(&u,ROW_COUNT+1);
    assert(u.settings.mode==SETTINGS_SAVED);settings_back(&u);
    bytes=tt_read_file(path,&len);assert(bytes && !strcmp(bytes,saved));free(bytes);
    config_free(&cfg);assert(config_load(&cfg,dir));
    assert(!strcmp(cfg.theme_name,"catppuccin-mocha"));opening=cfg.theme;
    settings_open(&u);settings_reset(&u,ROW_THEME);
    assert(!strcmp(cfg.theme_name,CONFIG_DEFAULT_THEME));settings_close(&u,true);
    assert(!strcmp(cfg.theme_name,"catppuccin-mocha") && !memcmp(&opening,&cfg.theme,sizeof(opening)));
    bytes=tt_read_file(path,&len);assert(bytes && !strcmp(bytes,saved));free(bytes);
    config_free(&cfg);
    const char *custom="{\"theme\":\"CuStOm\",\"theme_path\":\"missing.json\"}";
    assert(tt_write_file_atomic(path,custom,strlen(custom)) && config_load(&cfg,dir));
    settings_open(&u);assert(u.settings.focus==ROW_QUALITY && u.settings.theme_locked && !settings_option_count(&u.settings,ROW_THEME));
    u.settings.focus=ROW_THEME;settings_choose(&u,3);
    assert(!strcmp(cfg.theme_name,"CuStOm"));settings_close(&u,true);
    detail_layout_cache_clear(&u);desc_links_reset(&u);g_clear_object(&u.measure_pl);
    config_free(&cfg);assert(unlink(path)==0 && unlink(lock)==0);
    free(path);free(lock);regression_remove_dir(dir);
}

static void test_settings_resize(void) {
    TuiTubeConfig cfg;config_init_defaults(&cfg);
    UiState u={.cfg=&cfg,.font_family="Sans",.win_w=1100,.win_h=850};
    PangoContext *context=pango_font_map_create_context(pango_cairo_font_map_get_default());
    u.measure_pl=pango_layout_new(context);g_object_unref(context);
    AppState app={.ui=&u};
    WaylandApp w={.app=&app,.visible=true,.osd_w=1100,.osd_h=850,.hidpi_scale=1};u.wl=&w;
    for(int dropdown=0;dropdown<2;dropdown++) {
        settings_open(&u);
        int original=cfg.font_size;cfg.font_size++;
        u.settings.dropdown=dropdown;u.settings.focus=ROW_FEED_AGE;
        ui_on_resize(&u,320,200);
        assert(u.settings.max_scroll>0);
        settings_scroll(&u,100000);assert(u.settings.scroll==u.settings.max_scroll);
        settings_scroll(&u,-100000);assert(u.settings.scroll==0);
        SettingsLayout wheel_layout;settings_layout(&u,&wheel_layout);
        SettingsDropdown menu=settings_dropdown_layout(&u.settings,&wheel_layout);
        int expected_offset=(int)fmin(settings_option_count(&u.settings,u.settings.focus)-menu.visible,
                                      u.settings.option_offset+1);
        ui_on_pointer_axis(&u,0,40);
        assert(dropdown ? u.settings.option_offset==expected_offset : u.settings.scroll>0);
        settings_scroll(&u,-100000);
        ui_on_key(&u,0,XKB_KEY_Page_Down,"",true);
        ui_on_key(&u,0,XKB_KEY_Page_Up,"",true);
        cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,320,200);
        cairo_t *cr=cairo_create(surface);render_settings(&u,cr);
        assert(u.settings.scroll>=0 && u.settings.scroll<=u.settings.max_scroll);
        cairo_destroy(cr);cairo_surface_destroy(surface);
        SettingsLayout layout;settings_layout(&u,&layout);
        double x=layout.back.x+layout.back.w/2,y=layout.back.y+layout.back.h/2;
        pointer(&u,TT_BTN_LEFT,true,false,x,y);
        ui_on_resize(&u,640,400);
        settings_layout(&u,&layout);x=layout.back.x+layout.back.w/2;y=layout.back.y+layout.back.h/2;
        pointer(&u,TT_BTN_LEFT,false,false,x,y);
        assert(u.settings.mode==SETTINGS_PREVIEW);
        settings_layout(&u,&wheel_layout);
        menu=settings_dropdown_layout(&u.settings,&wheel_layout);
        expected_offset=(int)fmin(settings_option_count(&u.settings,u.settings.focus)-menu.visible,
                                  u.settings.option_offset+1);
        ui_on_pointer_axis(&u,0,40);
        assert(dropdown ? u.settings.option_offset==expected_offset : u.settings.scroll>0);
        ui_on_key(&u,0,XKB_KEY_Page_Up,"",true);
        double sx=layout.save.x+layout.save.w/2,sy=layout.save.y+layout.save.h/2;
        pointer(&u,TT_BTN_LEFT,true,true,sx,sy);pointer(&u,TT_BTN_LEFT,false,false,sx,sy);
        assert(u.settings.mode==SETTINGS_PREVIEW);
        pointer(&u,TT_BTN_LEFT,true,false,x,y);pointer(&u,TT_BTN_LEFT,false,false,x,y);
        assert(u.settings.mode==SETTINGS_CLOSED && cfg.font_size==original);
    }
    settings_open(&u);int original=cfg.font_size;cfg.font_size++;
    w.logical_w=640;w.logical_h=400;w.osd_w=320;w.osd_h=200;
    /* Determine the new Cancel coordinates, then restore stale dimensions. */
    ui_on_resize(&u,320,200);SettingsLayout l;settings_layout(&u,&l);
    w.mouse_phys_x=l.back.x+l.back.w/2;w.mouse_phys_y=l.back.y+l.back.h/2;
    ui_on_resize(&u,640,400);
    const char *args[]={"key-binding","input","p","MBTN_LEFT",""};
    mpv_event_client_message msg={.num_args=5,.args=args};handle_client_message(&w,&msg);
    assert(w.logical_w==320 && w.logical_h==200);
    assert(u.settings.mode==SETTINGS_CLOSED && cfg.font_size==original);
    g_clear_object(&u.measure_pl);config_free(&cfg);
}

static void test_input_overlay(void) {
    TuiTubeConfig cfg={0};config_init_defaults(&cfg);
    UiState ui={0};ui.cfg=&cfg;ui.focus_zone=FOCUS_DETAIL;
    AppState app={0};app.ui=&ui;
    WaylandApp w={.mpv=(mpv_handle *)1,.app=&app,.visible=true,.fb_fd=-1,.wakeup_pipe={-1,-1}};ui.wl=&w;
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
    free(ui.search_buf);config_free(&cfg);return;
}
static int callbacks;
static void callback_item(void *ctx, size_t index) {(void)ctx; (void)index; callbacks++;}
static void callback_video(void *ctx, const MediaItem *item) {(void)ctx; (void)item; callbacks++;}
static void callback_void(void *ctx) {(void)ctx; callbacks++;}
static void callback_remove(void *ctx, const char *id) {(void)ctx; (void)id; callbacks++;}

static long long menu_entry=7;
static int queued;
static long long available_entry(void *ctx,uint64_t session) {
    (void)ctx;return session==42 ? menu_entry : 0;
}
static void choose_next(void *ctx,uint64_t session,long long entry,const MediaItem *item) {
    (void)ctx;assert(session==42 && entry==7 && item->kind==ITEM_VIDEO);
    assert(!strcmp(item->id,"maximum") || !strcmp(item->id,"review"));++queued;
}
static void assert_label_order(const CtxMenu *m, const char *const *labels, size_t count) {
    assert(m->count == count);
    for (size_t i = 0; i < count; i++) assert(strcmp(m->labels[i], labels[i]) == 0);
    for (size_t i = 0; i < m->count; i++) assert(strcmp(m->labels[i], "Autoplay") != 0);
}

static void test_history_menus(void) {
    TuiTubeConfig cfg = {0};
    cfg.scale = 1.0; cfg.font_size = 13; cfg.thumb_size = 72;
    cfg.original_titles = false; cfg.theme_name = "dark"; cfg.font = tt_strdup("Sans");
    FavoriteList favs = {0};
    HistoryList history = {0};
    UiState ui = {0};
    ui.cfg = &cfg; ui.favs = &favs; ui.history = &history;
    PangoContext *pctx = pango_font_map_create_context(PANGO_FONT_MAP(pango_cairo_font_map_get_default()));
    ui.measure_pl = pango_layout_new(pctx);
    g_object_unref(pctx);
    UiCallbacks cbs = {
        .on_activate_item = callback_item, .on_play_separate = callback_video,
        .on_play_playlist = callback_void, .on_download_video = callback_void,
        .on_view_channel = callback_void, .on_view_recommended = callback_void,
        .on_toggle_favorite = callback_void, .on_mark_watched = callback_video,
        .on_remove_history = callback_remove,
    };
    ui.cbs = cbs;

    MediaItem video = {0};
    video.kind = ITEM_VIDEO; snprintf(video.id, sizeof(video.id), "video-menu");
    video.title = tt_strdup("Video"); video.description = tt_strdup("Description");
    video.author_id = tt_strdup("channel-menu");
    assert(media_list_append_copy(&ui.list, &video));
    media_item_free_fields(&video);

    build_ctx_menu(&ui, &ui.list.items[0], 2.0, 2.0, false);
    const char *row_labels[] = {
        "Play Video", "Open mpv in new window", "Add channel to Favorites",
        "Mark as watched", "View Channel", "Recommended Videos", "Download Video",
        "Copy URL", "Copy Title"
    };
    assert_label_order(&ui.ctx_menu, row_labels, sizeof(row_labels) / sizeof(row_labels[0]));
    assert(ui.ctx_menu.count <= CTX_MENU_CAP);
    assert(ui.ctx_menu.separator_before[2]);
    assert(ui.ctx_menu.separator_before[4]);
    assert(ui.ctx_menu.separator_before[6]);

    history.items = calloc(1, sizeof(*history.items));
    history.count = history.cap = 1;
    snprintf(history.items[0].video_id, sizeof(history.items[0].video_id), "%s", "video-menu");
    build_ctx_menu(&ui, &ui.list.items[0], 2.0, 2.0, false);
    const char *history_labels[] = {
        "Play Video", "Open mpv in new window", "Add channel to Favorites",
        "View Channel", "Recommended Videos", "Download Video", "Copy URL", "Copy Title",
        "Remove from watch history"
    };
    assert_label_order(&ui.ctx_menu, history_labels, sizeof(history_labels) / sizeof(history_labels[0]));

    MediaItem changed = {0};
    changed.kind = ITEM_VIDEO; snprintf(changed.id, sizeof(changed.id), "replacement");
    media_item_free_fields(&ui.list.items[0]);
    assert(media_list_append_copy(&ui.list, &changed));
    size_t index = 0;
    assert(ctx_target_item(&ui, &index) == NULL);

    MediaItem playlist = {0};
    playlist.kind = ITEM_PLAYLIST; snprintf(playlist.id, sizeof(playlist.id), "playlist-menu");
    playlist.title = tt_strdup("Playlist"); playlist.author_id = tt_strdup("channel-menu");
    build_ctx_menu(&ui, &playlist, 2.0, 2.0, false);
    assert(ui.ctx_menu.count >= 3);
    assert(strcmp(ui.ctx_menu.labels[0], "Open Playlist") == 0);
    assert(strcmp(ui.ctx_menu.labels[1], "Play Playlist") == 0);
    assert(strcmp(ui.ctx_menu.labels[2], "Add playlist to Favorites") == 0);

    MediaItem channel = {.kind=ITEM_CHANNEL,.id="channel-menu",.title="Channel"};
    build_ctx_menu(&ui,&channel,2,2,false);
    const char *channel_labels[]={"View Channel","Add channel to Favorites","Copy URL","Copy Title"};
    assert_label_order(&ui.ctx_menu,channel_labels,4);
    FavoriteItem fav={.kind=ITEM_CHANNEL,.id="channel-menu",.title="Channel"};
    assert(favlist_add(&favs,&fav));
    build_ctx_menu(&ui,&channel,2,2,false);
    assert(!strcmp(ui.ctx_menu.labels[1],"Remove channel from Favorites"));
    ui.cbs=(UiCallbacks){0};build_ctx_menu(&ui,&channel,2,2,false);
    const char *copy_labels[]={"Copy URL","Copy Title"};assert_label_order(&ui.ctx_menu,copy_labels,2);
    ui.cbs=cbs;

    ui.detail_item=(MediaItem){.kind=ITEM_VIDEO,.id="maximum",.title=tt_strdup("Full menu"),
        .author_id=tt_strdup("channel-menu"),.description=tt_strdup("Description")};
    ui.has_detail_item=true;
    ui.text_selection_field=TEXT_SELECTION_TITLE;
    ui.text_selection_anchor=0;ui.text_selection_extent=4;
    snprintf(ui.text_selection_item_id,sizeof(ui.text_selection_item_id),"maximum");
    ui.text_selection_source_len=strlen(ui.detail_item.title);
    ui.text_selection_source_hash=detail_text_hash(ui.detail_item.title,strlen(ui.detail_item.title));
    ui.cbs.queue_entry=available_entry;ui.cbs.on_play_next=choose_next;
    UiPlaying playing={.id="other",.session=42};ui.playing=&playing;
    build_ctx_menu(&ui,&ui.detail_item,2,2,true);
    assert(ui.ctx_menu.count==12 && ui.ctx_menu.actions[8]==CTX_ACT_COPY_SELECTION);
    assert(!strcmp(ui.ctx_menu.labels[11],"Copy Description"));
    assert(ui.ctx_menu.actions[1]==CTX_ACT_PLAY_NEXT && ui.ctx_menu.actions[2]==CTX_ACT_NEW_WINDOW);
    int prior=queued;execute_ctx_action(&ui,CTX_ACT_PLAY_NEXT);assert(queued==prior+1);
    for(size_t i=1;i<ui.ctx_menu.count;i++)if(ui.ctx_menu.separator_before[i]){
        Rect a=ui.ctx_menu.item_rects[i-1],b=ui.ctx_menu.item_rects[i];
        assert(b.y>a.y+a.h);
    }
    ui.win_w=320;ui.win_h=220;cfg.font_size=28;
    build_ctx_menu(&ui,&ui.detail_item,310,210,true);
    assert(ui.ctx_menu.box.y+ui.ctx_menu.box.h<=220 && ui.ctx_menu.count==12);
    ui_mark_video_watched(&ui,"maximum");assert(ui.detail_item.watched);
    media_item_free_fields(&ui.detail_item);favlist_free(&favs);

    media_item_free_fields(&playlist); media_list_free(&ui.list); history_free(&history);
    g_object_unref(ui.measure_pl); free(cfg.font);

    return;
}

static int searches;
static SearchFilter received_filter;
static void capture_search(void *ctx, const char *query, SearchFilter filter) {
    (void)ctx; assert(!strcmp(query,"query")); searches++; received_filter=filter;
}
static void test_filter_restore(void) {
    TuiTubeConfig cfg={.font_size=16, .scale=1.0};
    UiState u={.cfg=&cfg, .show_filters=true, .search_buf="query", .search_len=5,
        .view_kind=UI_VIEW_SEARCH, .win_w=1100, .win_h=850, .font_family="Sans"};
    u.cbs.on_search=capture_search;
    SearchFilter filters[]={{SORT_RELEVANCE,TYPE_ALL,false},{SORT_UPLOAD_DATE,TYPE_VIDEO,true}};
    for (size_t i=0;i<2;i++) {
        int before=searches;
        ui_set_filter(&u,filters[i]);
        assert(searches==before);
        SearchFilter restored=ui_get_filter(&u);
        assert(restored.sort==filters[i].sort && restored.type==filters[i].type &&
               restored.live_only==filters[i].live_only);
        Layout layout; compute_layout(&u,&layout);
        assert(layout.btn_sort.w>0 && layout.btn_type.w>0 && layout.btn_live.w>0);
        trigger_filter_search_if_active(&u);
        assert(searches==before+1 && received_filter.sort==filters[i].sort &&
               received_filter.type==filters[i].type && received_filter.live_only==filters[i].live_only);
    }
}

static int ux_toggles, ux_retries;
static void reset_hooks(void) {
    ux_toggles=ux_retries=0;
    clipboard[0]=0;redraws=0;clipboard_fail=false;links_opened=activations=disabled=callbacks=0;
    uosc_hides=uosc_restores=0;uosc_unavailable=uosc_controls_hidden=overlay_input_enabled=false;
}
static void ux_toggle(void *ctx) { (void)ctx; ux_toggles++; }
static void ux_retry(void *ctx) { (void)ctx; ux_retries++; }
static void ux_key(UiState *u, uint32_t mods, xkb_keysym_t key) {
    ui_on_key(u, mods, key, "", true);
}
static void ux_render(UiState *u) {
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, u->win_w, u->win_h);
    cairo_t *cr = cairo_create(surface);
    ui_on_render(u, cr, u->win_w, u->win_h);
    assert(cairo_status(cr) == CAIRO_STATUS_SUCCESS);
    cairo_destroy(cr); cairo_surface_destroy(surface);
}
static int shortcut_view;
static void shortcut_feed(void *ctx) {(void)ctx;shortcut_view=1;}
static void shortcut_favorites(void *ctx) {(void)ctx;shortcut_view=2;}
static void shortcut_history(void *ctx) {(void)ctx;shortcut_view=3;}
static void test_keyboard_controls(void) {
    TuiTubeConfig cfg; config_init_defaults(&cfg); cfg.scale = 1; cfg.infinite_scroll = false;
    UiCallbacks cbs = {.on_activate_item=activate, .on_toggle_autoplay=ux_toggle, .on_retry=ux_retry};
    UiState *u = ui_create(&cfg, NULL, NULL, NULL, NULL, &cbs, NULL);
    assert(u);
    u->cbs.on_show_feed=shortcut_feed;u->cbs.on_show_favorites=shortcut_favorites;
    u->cbs.on_show_history=shortcut_history;
    for(int i=1;i<=3;i++) {
        set_focus_zone(u,FOCUS_SEARCH);ux_key(u,TT_MOD_CTRL,XKB_KEY_0+i);
        assert(shortcut_view==i && u->focus_zone==FOCUS_LIST);
    }
    MediaItem item = {.kind=ITEM_VIDEO, .id="keyboard", .title="Keyboard", .author_id="author",
        .description="Description https://example.org/one\nhttps://example.org/two"};
    MediaList list; media_list_init(&list); assert(media_list_append_copy(&list, &item));
    ui_set_list(u, &list, false);
    u->win_w=1366; u->win_h=900; ux_render(u);
    set_focus_zone(u, FOCUS_LIST);
    int before=activations;
    ux_key(u,0,XKB_KEY_Tab); assert(u->focus_id==HIT_ACT_PLAY && activations==before);
    ux_key(u,0,XKB_KEY_Tab); assert(u->focus_id==HIT_ACT_AUTOPLAY);
    ux_key(u,0,XKB_KEY_Return); assert(ux_toggles==1 && activations==before);
    ui_on_key(u,0,XKB_KEY_Return,"",false); assert(ux_toggles==1);
    ux_key(u,0,XKB_KEY_space); assert(ux_toggles==2);
    ux_key(u,TT_MOD_SHIFT,XKB_KEY_ISO_Left_Tab); assert(u->focus_id==HIT_ACT_PLAY);
    ux_key(u,0,XKB_KEY_Return); assert(activations==before+1);
    ux_key(u,TT_MOD_SHIFT,XKB_KEY_F10); assert(u->ctx_menu.open && ui_can_escape_internally(u));
    ssize_t row=u->selected_idx;
    ux_key(u,0,XKB_KEY_End); assert(u->ctx_menu.keyboard_idx==u->ctx_menu.count-1);
    ux_key(u,0,XKB_KEY_Down); assert(u->ctx_menu.keyboard_idx==0 && u->selected_idx==row);
    ux_key(u,0,XKB_KEY_Return); assert(!u->ctx_menu.open && activations==before+2);
    ux_key(u,TT_MOD_SHIFT,XKB_KEY_F10);
    ux_key(u,0,XKB_KEY_Tab); assert(!u->ctx_menu.open && u->focus_id==HIT_ACT_AUTOPLAY);
    ux_key(u,TT_MOD_SHIFT,XKB_KEY_F10);
    pointer(u,TT_BTN_LEFT,true,false,u->last_layout.act_play.x+2,u->last_layout.act_play.y+2);
    assert(!u->ctx_menu.open && activations==before+2);
    ux_key(u,TT_MOD_SHIFT,XKB_KEY_F10);
    strcpy(u->detail_item.id,"replacement");
    ux_key(u,0,XKB_KEY_Return); assert(activations==before+2);
    ux_key(u,0,XKB_KEY_Return); assert(activations==before+2); /* stale focused control */
    strcpy(u->detail_item.id,"keyboard"); ux_render(u);
    set_focus_zone(u,FOCUS_LIST);
    ux_key(u,0,XKB_KEY_Tab); ux_key(u,0,XKB_KEY_Tab);
    settings_open(u); ux_key(u,0,XKB_KEY_Escape); assert(u->focus_id==HIT_ACT_AUTOPLAY);
    toggle_help_modal(u,true); ux_key(u,0,XKB_KEY_Escape); assert(u->focus_id==HIT_ACT_AUTOPLAY);
    KeyBinding conflict={.action=ACT_COPY_VIDEO_URL,.mods=TT_MOD_SHIFT,.keysym=XKB_KEY_F10};
    KeyBinding *saved=cfg.key_bindings; size_t count=cfg.key_binding_count;
    cfg.key_bindings=&conflict; cfg.key_binding_count=1;
    ux_key(u,TT_MOD_SHIFT,XKB_KEY_F10); assert(!u->ctx_menu.open);
    conflict.mods=0; conflict.keysym=XKB_KEY_F6;
    FocusZone zone=u->focus_zone; ux_key(u,0,XKB_KEY_F6); assert(u->focus_zone==zone);
    cfg.key_bindings=saved; cfg.key_binding_count=count;
    AppState app={.ui=u,.cfg=cfg}; WaylandApp w={.app=&app,.mpv=(mpv_handle *)1,.fb_fd=-1,.visible=true};
    const char *args[]={"key-binding","input","p","F6",""};
    mpv_event_client_message msg={.num_args=5,.args=args}; handle_client_message(&w,&msg);
    assert(u->focus_zone==zone); /* F6 no longer cycles. */
    args[3]="Ctrl+f";handle_client_message(&w,&msg);assert(u->focus_zone==FOCUS_SEARCH);
    const char *views[]={"Ctrl+1","Ctrl+2","Ctrl+3"};
    for(int i=0;i<3;i++) {
        args[3]=views[i];handle_client_message(&w,&msg);assert(shortcut_view==i+1);
    }
    set_focus_zone(u,FOCUS_LIST); args[3]="Shift+F10"; handle_client_message(&w,&msg); assert(u->ctx_menu.open);
    send_escape(&w); assert(!u->ctx_menu.open && w.visible);
    send_escape(&w); assert(!w.visible);
    /* Geometry, link focus, contrast and text labels at the requested sizes. */
    const int sizes[][3]={{800,600,13},{1024,768,13},{1366,768,13},{1366,900,24},{640,480,13}};
    for(size_t k=0;k<sizeof(sizes)/sizeof(*sizes);k++) {
        cfg.font_size=sizes[k][2]; ui_on_resize(u,sizes[k][0],sizes[k][1]); ux_render(u);
        set_focus_zone(u,FOCUS_LIST);
        for(int j=0;j<40;j++) {
            ux_key(u,0,XKB_KEY_Tab); ux_render(u);
            FocusTarget targets[100]; size_t n=focus_targets(u,targets); bool found=false;
            for(size_t t=0;t<n;t++) if(targets[t].id==u->focus_id && targets[t].link==u->focus_link) {
                found=true;
                Rect r=targets[t].rect;
                assert(r.w>1 && r.h>1 && r.x>=0 && r.y>=0);
                assert(r.x+r.w<=sizes[k][0] && r.y+r.h<=sizes[k][1]);
                if(u->focus_id!=HIT_LIST_AREA && u->focus_id!=HIT_DETAIL_DESCRIPTION && u->focus_id!=HIT_DESC_LINK)
                    assert(hit_test(u,&u->last_layout,r.x+r.w/2,r.y+r.h/2)==u->focus_id);
            }
            assert(found);
            assert(!strcmp(primary_label(&u->detail_item),"Play"));
            assert(!strcmp(favorite_label(u,&u->detail_item),"Favorite channel"));
        }
    }
    /* A visible thumbnail remains clickable even when its action row is below the pane. */
    ui_on_resize(u,640,200); ux_render(u);
    assert(u->last_layout.act_play.y+u->last_layout.act_play.h>
           u->last_layout.right_pane.y+u->last_layout.right_pane.h);
    Rect thumb=u->last_layout.detail_thumb;
    assert(hit_test(u,&u->last_layout,thumb.x+2,thumb.y+2)==HIT_DETAIL_THUMB);
    before=activations;
    pointer(u,TT_BTN_LEFT,true,false,thumb.x+2,thumb.y+2);
    pointer(u,TT_BTN_LEFT,false,false,thumb.x+2,thumb.y+2);
    assert(activations==before+1);
    const char *themes[]={"dark","light","yuuka","catppuccin-mocha"};
    for(size_t k=0;k<sizeof(themes)/sizeof(*themes);k++) {
        assert(config_apply_theme(&cfg,themes[k])); Theme *t=&cfg.theme;
        if (!strcmp(themes[k],"catppuccin-mocha")) {
            ColorRGBA selected=t->elem_selected.bg, fg=t->elem_selected.fg;
            ColorRGBA states[]={selected,
                mix_color(selected,(ColorRGBA){255,255,255,255},0.14),
                mix_color(selected,(ColorRGBA){0,0,0,255},0.18)};
            for(size_t j=0;j<sizeof(states)/sizeof(*states);j++)
                assert(theme_contrast_ratio(fg,states[j])>=4.5);
            const double opacity[]={0.80,0.70};
            for(size_t j=0;j<sizeof(opacity)/sizeof(*opacity);j++) {
                /* Render using the same alpha multiplication as row metadata. */
                cairo_surface_t *pixel=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1,1);
                cairo_t *cr=cairo_create(pixel);
                set_cairo_color(cr,selected,1);cairo_paint(cr);
                set_cairo_color(cr,fg,opacity[j]);cairo_paint(cr);
                cairo_surface_flush(pixel);
                uint32_t rgb=*(uint32_t *)cairo_image_surface_get_data(pixel);
                ColorRGBA composed={(rgb>>16)&255,(rgb>>8)&255,rgb&255,255};
                assert(theme_contrast_ratio(composed,selected)>=4.5);
                cairo_destroy(cr);cairo_surface_destroy(pixel);
            }
        }
        ColorRGBA base=opaque_over(t->base.bg,(ColorRGBA){0,0,0,255});
        ColorRGBA bg=opaque_over(t->text_normal.bg,base);
        ColorRGBA link=readable_color(t,t->elem_selected.bg,t->text_normal.bg,4.5);
        assert(color_contrast(link,bg)>=4.5);
        ColorRGBA surfaces[]={t->base.bg,t->text_normal.bg,t->elem_normal.bg,t->elem_hover.bg,t->elem_selected.bg,
            mix_color(t->elem_selected.bg,(ColorRGBA){255,255,255,255},0.14)};
        for(size_t j=0;j<sizeof(surfaces)/sizeof(*surfaces);j++) {
            ColorRGBA fg=readable_color(t,t->text_normal.fg,surfaces[j],3);
            assert(color_contrast(fg,opaque_over(surfaces[j],base))>=3);
        }
    }
    cfg.font_size=13; ui_on_resize(u,1366,900); ux_render(u); set_focus_zone(u,FOCUS_LIST);
    bool linked=false;
    for(int i=0;i<30;i++) { ux_key(u,0,XKB_KEY_Tab); if(u->focus_id==HIT_DESC_LINK) { linked=true; break; } }
    assert(linked); int opened=links_opened; ux_key(u,0,XKB_KEY_Return); assert(links_opened==opened+1);
    desc_links_reset(u); ux_key(u,0,XKB_KEY_Return); assert(links_opened==opened+1);
    /* A URL initially below the viewport is revealed without opening it on Tab. */
    StrBuf desc; sb_init(&desc);
    for(int i=0;i<70;i++) assert(sb_append(&desc,"A description line before the link.\n"));
    assert(sb_append(&desc,"https://example.org/a/very/long/path/that/wraps/across/multiple/lines/in/the/detail/pane"));
    free(u->detail_item.description); u->detail_item.description=sb_take(&desc);
    ux_render(u); set_focus_zone(u,FOCUS_LIST); opened=links_opened;
    for(int i=0;i<30 && u->focus_id!=HIT_DESC_LINK;i++) ux_key(u,0,XKB_KEY_Tab);
    assert(u->focus_id==HIT_DESC_LINK && u->desc_scroll_y>0 && links_opened==opened);
    ux_render(u);
    bool visible=false;
    for(size_t i=0;i<u->desc_link_rect_count;i++) {
        TtLinkRect r=u->desc_link_rects[i];
        if(r.link==(size_t)u->focus_link && r.rect.y>=u->desc_scroll_y &&
            r.rect.y+r.rect.h<=u->desc_scroll_y+u->last_layout.desc_area.h) visible=true;
    }
    assert(visible);
    ui_set_status(u,"Operation remains visible");
    motion(u,u->last_layout.btn_favs.x+2,u->last_layout.btn_favs.y+2); ux_render(u);
    assert(!strcmp(u->status_text,"Operation remains visible"));
    ui_on_pointer_leave(u); ux_render(u); assert(!strcmp(u->status_text,"Operation remains visible"));
    assert(!control_enabled(u,HIT_ACT_DOWNLOAD));
    MediaItem channel={.kind=ITEM_CHANNEL,.id="channel"}, playlist={.kind=ITEM_PLAYLIST,.id="playlist"};
    assert(!strcmp(primary_label(&channel),"Open channel"));
    assert(!strcmp(primary_label(&playlist),"Open playlist"));
    assert(!strcmp(favorite_label(u,&playlist),"Favorite playlist"));
    media_list_init(&list); ui_set_list(u,&list,false); strcpy(u->error_text,"offline"); ux_render(u);
    set_focus_zone(u,FOCUS_LIST); ux_key(u,TT_MOD_SHIFT,XKB_KEY_ISO_Left_Tab); assert(u->focus_id==HIT_BTN_RETRY);
    ux_key(u,0,XKB_KEY_Return); assert(ux_retries==1);
    ui_destroy(u); config_free(&cfg);
}

static char submitted[256];
static int submitted_count, filtered_count;
static char filtered[256];
static void observe_search(void *ctx,const char *query,SearchFilter f) {
    (void)ctx;(void)f;snprintf(submitted,sizeof(submitted),"%s",query);submitted_count++;
}
static void observe_filter(void *ctx,const char *query) {(void)ctx;snprintf(filtered,sizeof(filtered),"%s",query);filtered_count++;}
static UiState *review_ui(TuiTubeConfig *cfg) {
    config_init_defaults(cfg);cfg->scale=1;cfg->infinite_scroll=false;
    UiCallbacks cbs={.on_search=observe_search,.on_filter_history=observe_filter,
        .on_activate_item=activate,.on_toggle_autoplay=ux_toggle};
    UiState *u=ui_create(cfg,NULL,NULL,NULL,NULL,&cbs,NULL);assert(u);
    MediaItem item={.id="review",.kind=ITEM_VIDEO,.title="Review",.author_id="author",
        .description="https://example.org/original"};
    MediaList list;media_list_init(&list);assert(media_list_append_copy(&list,&item));
    ui_set_list(u,&list,false);u->win_w=1366;u->win_h=900;ux_render(u);return u;
}
static void composition(UiState *u,const char *text,size_t cursor,const char *preedit) {
    bool channel=u->focus_id==HIT_CHANNEL_SEARCH_BOX;
    focus_search_editor(u,channel);
    if(channel) ui_set_channel_search_text(u,text); else ui_set_search_text(u,text);
    u->search_cursor=cursor;u->search_sel_all=false;
    ime_clear_preedit(u);u->ime_preedit=tt_strdup(preedit);u->ime_preedit_len=strlen(preedit);
}
static void test_go_composition(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    const char *text[]={"start","a世界z"}, *pre[]={"_END","é"}, *want[]={"start_END","aé世界z"};
    for(size_t i=0;i<2;i++) {
        composition(u,text[i],i ? 1 : 5,pre[i]);ux_render(u);int before=submitted_count;
        Rect r=u->last_layout.btn_go;pointer(u,TT_BTN_LEFT,true,false,r.x+2,r.y+2);
        assert(submitted_count==before+1 && !strcmp(submitted,want[i]));
        composition(u,text[i],i ? 1 : 5,pre[i]);before=submitted_count;
        ux_key(u,0,XKB_KEY_Return);assert(submitted_count==before+1 && !strcmp(submitted,want[i]));
    }
    u->view_kind=UI_VIEW_HISTORY;composition(u,"start",5,"_END");int before=submitted_count;
    ux_key(u,0,XKB_KEY_Return);assert(submitted_count==before && filtered_count>0);
    composition(u,"start",5,"_END");activate_control(u,HIT_BTN_GO);
    assert(submitted_count==before+1 && !strcmp(submitted,"start_END"));
    ui_destroy(u);config_free(&cfg);
}

static char observed_id[128], observed_author[128];
static ItemKind observed_kind;
static int observed_calls;
static void observe_detail(void *ctx) {
    const MediaItem *it=ui_get_detail_item(ctx);
    assert(it); observed_calls++;
    snprintf(observed_id,sizeof(observed_id),"%s",it->id);
    snprintf(observed_author,sizeof(observed_author),"%s",it->author_id ? it->author_id : "");
    observed_kind=it->kind;
}
static int channel_searches, channel_tabs, channel_sorts;
static void review_focus(UiState *u,HitId id);
static char channel_submitted[256];
static ChannelTab observed_tab;
static ChannelSort observed_sort;
static void observe_channel_search(void *ctx, const char *query) {
    (void)ctx; channel_searches++; snprintf(channel_submitted,sizeof(channel_submitted),"%s",query);
}
static void observe_channel_tab(void *ctx, ChannelTab tab) {
    (void)ctx; channel_tabs++; observed_tab=tab;
}
static void observe_channel_sort(void *ctx, ChannelSort sort) {
    (void)ctx; channel_sorts++; observed_sort=sort;
}
static UiState *channel_ui(TuiTubeConfig *cfg) {
    UiState *u=review_ui(cfg);
    u->cbs.on_channel_search=observe_channel_search;
    u->cbs.on_switch_channel_tab=observe_channel_tab;
    u->cbs.on_channel_sort=observe_channel_sort;
    ui_set_nav_state(u,UI_VIEW_BROWSE,false);
    ui_set_channel_tabs(u,true,CHANNEL_TAB_VIDEOS,CHANNEL_SORT_NEWEST);
    return u;
}

static void test_channel_hide(void) {
    TuiTubeConfig cfg; UiState *u=channel_ui(&cfg);
    for (int mode=0;mode<5;mode++) {
        ui_set_channel_tabs(u,true,CHANNEL_TAB_VIDEOS,CHANNEL_SORT_NEWEST);
        ui_set_search_text(u,"global");
        assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
        composition(u,"local",2,"!");
        if (mode==0) assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
        if (mode==1) assert(activate_control(u,HIT_BTN_CHANNEL_CLOSE));
        if (mode==2) ux_key(u,0,XKB_KEY_Escape);
        if (mode==3) ui_set_channel_tabs(u,true,CHANNEL_TAB_LIVE,CHANNEL_SORT_NEWEST);
        if (mode==4) {
            ux_key(u,TT_MOD_CTRL,XKB_KEY_Return);
            assert(!strcmp(submitted,"lo!cal"));
            ui_set_nav_state(u,UI_VIEW_SEARCH,true);
            ui_set_channel_tabs(u,false,CHANNEL_TAB_VIDEOS,CHANNEL_SORT_NEWEST);
        }
        assert(!u->channel_search_open && !u->editing_channel && !u->ime_preedit_len);
        assert(u->focus_id!=HIT_CHANNEL_SEARCH_BOX && !strcmp(u->search_buf,"global"));
        if (mode!=3) assert(u->focus_id==HIT_LIST_AREA);
        set_focus_zone(u,FOCUS_LIST);
        ux_key(u,0,XKB_KEY_slash);
        ui_on_key(u,0,XKB_KEY_x,"x",true);
        assert(u->focus_id==HIT_SEARCH_BOX && !strcmp(u->search_buf,"x"));
        set_focus_zone(u,FOCUS_LIST);
        ux_key(u,TT_MOD_CTRL,XKB_KEY_l);
        ui_on_key(u,0,XKB_KEY_y,"y",true);
        assert(u->focus_id==HIT_SEARCH_BOX && !strcmp(u->search_buf,"y"));
        if (mode==4) {
            composition(u,"y",1,"z");
            ui_set_channel_tabs(u,false,CHANNEL_TAB_VIDEOS,CHANNEL_SORT_NEWEST);
            assert(u->focus_id==HIT_SEARCH_BOX && !strcmp(u->ime_preedit,"z"));
            ui_set_nav_state(u,UI_VIEW_BROWSE,true);
            ui_set_channel_tabs(u,true,CHANNEL_TAB_VIDEOS,CHANNEL_SORT_NEWEST);
        }
        assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
        bool committed=mode==0 || mode==4;
        assert(!strcmp(u->search_buf,committed ? "lo!cal" : "local"));
        assert(u->search_cursor==(committed ? 3u : 2u));
        ux_key(u,0,XKB_KEY_Escape);
        assert(!u->editing_channel && !strcmp(u->search_buf,"y"));
    }
    ui_destroy(u); config_free(&cfg);
}

static bool has_target(UiState *u, HitId id) {
    FocusTarget targets[100]; size_t n=focus_targets(u,targets);
    for (size_t i=0;i<n;i++) if (targets[i].id==id) return true;
    return false;
}

static void test_channel_drafts(void) {
    TuiTubeConfig cfg; UiState *u=channel_ui(&cfg);
    assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
    int global=submitted_count, local=channel_searches;
    for (int channel=0;channel<2;channel++) {
        HitId input=channel ? HIT_CHANNEL_SEARCH_BOX : HIT_SEARCH_BOX;
        HitId clear=channel ? HIT_BTN_CHANNEL_CLEAR : HIT_BTN_SEARCH_CLEAR;
        HitId other_clear=channel ? HIT_BTN_SEARCH_CLEAR : HIT_BTN_CHANNEL_CLEAR;
        const char *draft=channel ? "local" : "global";
        const char *placeholder=channel ? "Search YouTube or paste URL..." : "Search this channel...";
        for (int populated=0;populated<2;populated++) {
            const char *other=populated ? "opposite" : "";
            if (channel) ui_set_search_text(u,other);
            else ui_set_channel_search_text(u,other);
            focus_search_editor(u,channel);
            composition(u,draft,strlen(draft),"世界");
            help_capture[0]=0; capture_help=true; ux_render(u); capture_help=false;
            const char *match=strstr(help_capture,"世界");
            assert(match && !strstr(match+1,"世界"));
            assert(strstr(help_capture,channel ? "local世界" : "global世界"));
            assert(strstr(help_capture,populated ? other : placeholder));
            assert(u->focus_id==input && u->editing_channel==channel && !strcmp(u->ime_preedit,"世界"));
            assert(!strcmp(u->search_buf,draft) && !strcmp(u->other_search.buf,other));
            composition(u,"",0,"世界");
            help_capture[0]=0; capture_help=true; ux_render(u); capture_help=false;
            match=strstr(help_capture,"世界");
            assert(match && !strstr(match+1,"世界") && has_target(u,clear));
            assert(has_target(u,other_clear)==populated);
        }

        /* The other editor is active when the pointer enters this field. */
        for (int populated=0;populated<2;populated++) {
            if (channel) ui_set_channel_search_text(u,populated ? draft : "");
            else ui_set_search_text(u,populated ? draft : "");
            focus_search_editor(u,!channel);
            const char *other=populated ? "" : "keep";
            if (channel) ui_set_search_text(u,other);
            else ui_set_channel_search_text(u,other);
            ux_render(u);
            Rect r=channel ? u->last_layout.btn_channel_clear : u->last_layout.btn_search_clear;
            double x=r.x+r.w/2, y=r.y+r.h/2;
            assert(hit_test(u,&u->last_layout,x,y)==(populated ? clear : input));
            assert(has_target(u,clear)==populated);
            pointer(u,TT_BTN_LEFT,true,false,x,y);
            assert(u->focus_id==input && !u->search_len && !strcmp(u->other_search.buf,other));
            ux_key(u,0,XKB_KEY_Tab);
            assert(u->focus_id==(channel ? HIT_BTN_CHANNEL_GO : HIT_BTN_GO));
        }
        ui_set_search_text(u,"global"); ui_set_channel_search_text(u,"local");
        focus_search_editor(u,!channel); ux_render(u);
        Rect r=channel ? u->last_layout.btn_channel_clear : u->last_layout.btn_search_clear;
        pointer(u,TT_BTN_LEFT,true,false,r.x+r.w/2,r.y+r.h/2);
        assert(!u->search_len && !strcmp(u->other_search.buf,channel ? "global" : "local"));
    }
    assert(submitted_count==global && channel_searches==local);
    ui_destroy(u); config_free(&cfg);
}

static MediaList channel_rows(void) {
    MediaList list={0};
    for (int i=0;i<40;i++) {
        MediaItem row={.kind=ITEM_VIDEO,.title="Row"};
        snprintf(row.id,sizeof(row.id),"row%d",i);
        assert(media_list_append_copy(&list,&row));
    }
    return list;
}

static void test_channel_scroll(void) {
    TuiTubeConfig cfg; UiState *u=channel_ui(&cfg);
    for (int mode=0;mode<7;mode++) {
        MediaList rows=channel_rows();
        ui_restore_list_state(u,&rows,6,350);
        ui_set_channel_search_text(u,"accepted");
        assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
        ux_render(u);
        u->list_scroll_y=410;
        if (mode==1) {
            rows=channel_rows();
            ui_set_list(u,&rows,true);
        } else if (mode==2) {
            assert(activate_control(u,HIT_BTN_CHANNEL_GO));
        } else if (mode==3) {
            rows=channel_rows();
            ui_restore_list_state(u,&rows,4,190);
        } else if (mode>=4) {
            int before=channel_searches;
            ui_on_key(u,0,XKB_KEY_x,"x",true);
            if (mode==4) ux_key(u,0,XKB_KEY_Return);
            if (mode==5) ux_key(u,0,XKB_KEY_KP_Enter);
            if (mode==6) assert(activate_control(u,HIT_BTN_CHANNEL_GO));
            assert(channel_searches==before+1 && !strcmp(channel_submitted,"acceptedx"));
            assert(!strcmp(u->channel_query,"accepted"));
            rows=channel_rows();
            ui_set_list(u,&rows,false);
        }
        assert(activate_control(u,HIT_BTN_CHANNEL_CLOSE));
        ux_render(u);
        assert(!u->channel_search_saved_scroll);
        assert(u->selected_idx==(mode<3 ? 6 : mode==3 ? 4 : 0));
        assert(u->list_scroll_y==(mode<3 ? 350 : mode==3 ? 190 : 0));
    }
    ui_destroy(u); config_free(&cfg);
}

static void test_empty_channel_escape(void) {
    TuiTubeConfig cfg; UiState *u=channel_ui(&cfg);
    MediaList empty={0}; ui_set_list(u,&empty,false);
    AppState app={.ui=u,.cfg=cfg};
    WaylandApp w={.app=&app,.mpv=(mpv_handle *)1,.fb_fd=-1,.visible=true};
    assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
    send_escape(&w);
    assert(w.visible && !u->channel_search_open && u->focus_id==HIT_LIST_AREA);
    send_escape(&w);
    assert(!w.visible);
    assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
    ux_key(u,0,XKB_KEY_Escape);
    assert(!u->channel_search_open && !u->editing_channel && u->focus_id==HIT_LIST_AREA);
    ui_destroy(u); config_free(&cfg);
}

static void test_handle_draft(void) {
    TuiTubeConfig cfg; UiState *u=channel_ui(&cfg);
    focus_search_editor(u,false);
    composition(u,"@fixture",8,"世界");
    ui_set_channel_search_text(u,"local");
    ui_clear_search_if_matches(u,"@fixture");
    assert(u->focus_id==HIT_SEARCH_BOX && !strcmp(u->search_buf,"@fixture"));
    assert(u->ime_preedit_len && !strcmp(u->ime_preedit,"世界"));
    assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
    composition(u,"local",2,"世界");
    ui_clear_search_if_matches(u,"@Fixture");
    assert(!strcmp(u->other_search.buf,"@fixture"));
    ui_clear_search_if_matches(u,"@fixture");
    assert(!u->other_search.len && !u->other_search.buf[0]);
    assert(u->focus_id==HIT_CHANNEL_SEARCH_BOX && u->search_cursor==2);
    assert(!strcmp(u->search_buf,"local") && u->ime_preedit_len && !strcmp(u->ime_preedit,"世界"));
    ui_destroy(u); config_free(&cfg);
}

static void test_channel_actions(void) {
    TuiTubeConfig cfg; UiState *u=channel_ui(&cfg);
    u->show_filters=false;
    u->cbs.on_download_video=callback_void;
    u->cbs.on_view_channel=callback_void;
    u->cbs.on_view_recommended=callback_void;
    u->cbs.on_toggle_favorite=callback_void;
    MediaItem item={.id="review",.kind=ITEM_VIDEO,.title="A video with a title",
        .author="Channel author",.author_id="UCfixture",.view_count_text="123 views"};
    for (int long_text=0;long_text<2;long_text++) {
        if (long_text) {
            item.title="A long title that wraps across several lines in a narrow detail pane "
                       "and would push the action buttons below the viewport. "
                       "This extra text forces a single line even after removing the thumbnail "
                       "and reducing all of the vertical gaps to their minimum sizes.";
            item.author="A channel name long enough to push metadata onto its own line";
        }
        MediaList list={0}; assert(media_list_append_copy(&list,&item)); ui_set_list(u,&list,false);
        for (int wide=0;wide<2;wide++) {
            ui_on_resize(u,wide ? 1366 : 640,wide ? 900 : 480);
            for (int open=0;open<2;open++) {
                if (open) assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
                ux_render(u); Layout l=u->last_layout;
                Rect actions[]={l.act_play,l.act_autoplay,l.act_download,l.act_channel,
                                l.act_recommended,l.act_fav,l.act_copy};
                HitId ids[]={HIT_ACT_PLAY,HIT_ACT_AUTOPLAY,HIT_ACT_DOWNLOAD,HIT_ACT_CHANNEL,
                             HIT_ACT_RECOMMENDED,HIT_ACT_FAVORITE,HIT_ACT_COPY_URL};
                for (size_t i=0;i<sizeof(ids)/sizeof(*ids);i++) {
                    Rect r=actions[i];
                    assert(rect_inside(r,l.right_pane) && has_target(u,ids[i]));
                    assert(hit_test(u,&l,r.x+r.w/2,r.y+r.h/2)==ids[i]);
                }
                assert(l.desc_area.y>=l.act_copy.y+l.act_copy.h);
                assert(l.detail_title.y+l.detail_title.h<=l.detail_author.y);
                assert(l.detail_author.y+l.detail_author.h<=l.act_play.y);
                if (wide) assert(l.detail_thumb.h>=90);
                if (!wide && long_text && open) {
                    assert(!l.detail_thumb.w && !l.detail_thumb.h);
                    assert(pango_layout_get_line_count(u->detail_title_layout)==1);
                }
                clipboard[0]=0;
                pointer(u,TT_BTN_LEFT,true,false,l.act_copy.x+l.act_copy.w/2,l.act_copy.y+l.act_copy.h/2);
                assert(strstr(clipboard,"review"));
                if (open) assert(activate_control(u,HIT_BTN_CHANNEL_CLOSE));
            }
        }
    }
    ui_destroy(u); config_free(&cfg);
}

static void test_channel_traversal(void) {
    TuiTubeConfig cfg; UiState *u=channel_ui(&cfg);
    u->cbs.on_search=NULL;
    for (int narrow=0;narrow<2;narrow++) {
        ui_on_resize(u,narrow ? 400 : 1366,narrow ? 600 : 900);
        for (int tab=CHANNEL_TAB_VIDEOS;tab<=CHANNEL_TAB_SEARCH;tab++) {
            ui_set_channel_tabs(u,true,(ChannelTab)tab,CHANNEL_SORT_NEWEST);
            for (int state=0;state<3;state++) {
                if (state==1) assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
                ui_set_channel_search_text(u,state==2 ? "query" : "");
                ux_render(u);
                HitId order[10]={HIT_BTN_CHAN_VIDEOS,HIT_BTN_CHAN_LIVE,
                                 HIT_BTN_CHAN_PLAYLISTS,HIT_BTN_SEARCH_YOUTUBE};
                size_t n=4;
                if (tab==CHANNEL_TAB_VIDEOS) order[n++]=HIT_BTN_CHAN_SORT;
                if (state) {
                    order[n++]=HIT_CHANNEL_SEARCH_BOX;
                    if (state==2) order[n++]=HIT_BTN_CHANNEL_CLEAR;
                    order[n++]=HIT_BTN_CHANNEL_GO;
                    order[n++]=HIT_BTN_CHANNEL_CLOSE;
                }
                order[n++]=HIT_LIST_AREA;
                review_focus(u,order[0]);
                for (size_t i=1;i<n;i++) {
                    ux_key(u,0,XKB_KEY_Tab); assert(u->focus_id==order[i]);
                }
                for (size_t i=n-1;i>0;i--) {
                    ux_key(u,TT_MOD_SHIFT,XKB_KEY_Tab); assert(u->focus_id==order[i-1]);
                }
            }
            assert(activate_control(u,HIT_BTN_CHANNEL_CLOSE));
        }
    }
    u->cbs.on_search=observe_search;
    u->cbs.on_channel_search=NULL;
    assert(!has_target(u,HIT_BTN_SEARCH_YOUTUBE));
    ui_destroy(u); config_free(&cfg);
}

static void test_channel_controls(void) {
    TuiTubeConfig cfg; UiState *u=channel_ui(&cfg);
    u->show_filters=true;
    SearchFilter global={SORT_VIEW_COUNT,TYPE_PLAYLIST,true}; ui_set_filter(u,global);
    int original=submitted_count, local=channel_searches;
    ui_set_search_text(u,"global draft");
    activate_control(u,HIT_BTN_SEARCH_YOUTUBE);
    assert(u->channel_search_open && u->editing_channel && u->list.count==1);
    composition(u,"teaser",6," 世界"); ux_render(u);
    assert(u->editing_channel && !strcmp(u->search_buf,"teaser") &&
           !strcmp(u->other_search.buf,"global draft"));
    ux_key(u,0,XKB_KEY_Return);
    assert(channel_searches==local+1 && !strcmp(channel_submitted,"teaser 世界") && submitted_count==original);
    focus_search_editor(u,true); ui_set_channel_search_text(u,"global query"); ux_key(u,TT_MOD_CTRL,XKB_KEY_Return);
    assert(submitted_count==original+1 && !strcmp(submitted,"global query"));
    ui_set_search_text(u,"toolbar query");
    assert(u->editing_channel && !strcmp(u->other_search.buf,"toolbar query"));
    activate_control(u,HIT_BTN_GO);
    assert(submitted_count==original+2 && !strcmp(submitted,"toolbar query"));
    MediaList retained={0}; retained.heading=tt_strdup("retained");
    MediaItem kept={.kind=ITEM_VIDEO,.id="kept",.title="Kept"};
    assert(media_list_append_copy(&retained,&kept)); ui_set_list(u,&retained,false);
    ui_set_search_text(u,""); activate_control(u,HIT_BTN_GO);
    assert(submitted_count==original+3 && !submitted[0] && u->list.count==1 && !strcmp(u->list.items[0].id,"kept"));
    assert(u->filter.sort==global.sort && u->filter.type==global.type && u->filter.live_only);
    assert(activate_control(u,HIT_BTN_SORT) && activate_control(u,HIT_BTN_TYPE));
    assert(u->filter.sort!=global.sort && u->filter.type!=global.type);
    assert(submitted_count==original+3);
    ux_render(u); review_focus(u,HIT_BTN_CHAN_VIDEOS); ux_key(u,0,XKB_KEY_Tab);
    assert(u->focus_id==HIT_BTN_CHAN_LIVE); ux_key(u,0,XKB_KEY_space); assert(observed_tab==CHANNEL_TAB_LIVE);
    ux_key(u,0,XKB_KEY_Tab); assert(u->focus_id==HIT_BTN_CHAN_PLAYLISTS);
    ux_key(u,0,XKB_KEY_Return); assert(observed_tab==CHANNEL_TAB_PLAYLISTS);
    ux_key(u,0,XKB_KEY_Tab); assert(u->focus_id==HIT_BTN_SEARCH_YOUTUBE);
    review_focus(u,HIT_BTN_CHAN_SORT);
    ux_key(u,0,XKB_KEY_space); assert(observed_sort==CHANNEL_SORT_POPULAR);
    for (int s=0;s<3;s++) {
        ui_set_channel_tabs(u,true,CHANNEL_TAB_VIDEOS,(ChannelSort)s); ux_render(u);
        Rect sort=u->last_layout.btn_chan_sort; pointer(u,TT_BTN_LEFT,true,false,sort.x+2,sort.y+2);
        assert(observed_sort==(ChannelSort)((s+1)%3));
    }
    KeyAction action; assert(strstr(control_hint(u,HIT_BTN_CHAN_SORT,&action),"YouTube"));
    ui_set_channel_tabs(u,true,CHANNEL_TAB_VIDEOS,CHANNEL_SORT_NEWEST);
    assert(strstr(control_hint(u,HIT_BTN_CHAN_SORT,&action),"active live streams first"));
    /* All measured controls are reachable, disjoint, and precede the list header. */
    if (!u->channel_search_open) assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
    focus_search_editor(u,true); ui_set_channel_search_text(u,"visible");
    int dimensions[][3]={{1366,900,13},{800,600,13},{640,480,13},{400,600,13},
                         {640,640,22},{640,640,24},{800,700,28},{320,800,22}};
    for (size_t d=0;d<sizeof(dimensions)/sizeof(dimensions[0]);d++) {
        cfg.font_size=dimensions[d][2]; ui_on_resize(u,dimensions[d][0],dimensions[d][1]); ux_render(u);
        Layout l=u->last_layout;
        Rect box=l.channel_search_box, clear=l.btn_channel_clear;
        double icon=fmin(box.h-12.0,fmax(13.0,cfg.font_size));
        assert(box.w<=360 && clear.x-4-(box.x+18+icon)>=4*cfg.font_size);
        assert(rect_inside(clear,box) && clear.y+clear.h/2==box.y+box.h/2);
        assert(hit_test(u,&l,clear.x+clear.w/2,clear.y+clear.h/2)==HIT_BTN_CHANNEL_CLEAR);
        assert(has_target(u,HIT_BTN_CHANNEL_CLEAR));
        if (dimensions[d][0]==320) assert(l.btn_channel_go.y>=box.y+box.h);
        Rect controls[]={l.btn_chan_videos,l.btn_chan_live,l.btn_chan_playlists,l.btn_search_youtube,
                         l.btn_chan_sort,box,l.btn_channel_go,l.btn_channel_close};
        HitId ids[]={HIT_BTN_CHAN_VIDEOS,HIT_BTN_CHAN_LIVE,HIT_BTN_CHAN_PLAYLISTS,HIT_BTN_SEARCH_YOUTUBE,
                     HIT_BTN_CHAN_SORT,HIT_CHANNEL_SEARCH_BOX,HIT_BTN_CHANNEL_GO,HIT_BTN_CHANNEL_CLOSE};
        for (size_t i=0;i<sizeof(ids)/sizeof(ids[0]);i++) {
            Rect r=controls[i]; assert(r.w>20 && r.h>20 && r.x>=0 && r.x+r.w<=dimensions[d][0]);
            assert(r.y>=l.toolbar.y+l.toolbar.h && r.y+r.h<=l.left_header.y);
            assert(has_target(u,ids[i]) && hit_test(u,&l,r.x+r.w/2,r.y+r.h/2)==ids[i]);
            for(size_t j=0;j<i;j++) {
                Rect q=controls[j]; assert(r.x>=q.x+q.w || q.x>=r.x+r.w || r.y>=q.y+q.h || q.y>=r.y+r.h);
            }
        }
        assert(l.btn_sort.w>0 && l.btn_filters.w>0);
    }
    ui_on_resize(u,1366,900); cfg.font_size=13;
    ui_set_channel_tabs(u,true,CHANNEL_TAB_VIDEOS,CHANNEL_SORT_NEWEST);
    if (u->channel_search_open) assert(activate_control(u,HIT_BTN_CHANNEL_CLOSE));
    assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE)); ux_render(u);
    Layout search_layout=u->last_layout;
    assert(search_layout.channel_search_box.w<=360.0 && search_layout.channel_search_box.x==SP_SM);
    assert(search_layout.btn_search_youtube.w>=measure_btn_width(u,false,"Hide channel search",44.0));
    assert(fabs(search_layout.btn_channel_go.x-(search_layout.channel_search_box.x+
           search_layout.channel_search_box.w+SP_SM))<0.01);
    assert(fabs(search_layout.btn_channel_close.x-(search_layout.btn_channel_go.x+
           search_layout.btn_channel_go.w+SP_SM))<0.01);
    double controls_right=search_layout.btn_chan_sort.w ?
        search_layout.btn_chan_sort.x+search_layout.btn_chan_sort.w :
        search_layout.btn_search_youtube.x+search_layout.btn_search_youtube.w;
    assert(fabs(search_layout.btn_channel_close.x+search_layout.btn_channel_close.w-
           controls_right)<0.01);
    ui_on_resize(u,640,480); ux_render(u); search_layout=u->last_layout;
    controls_right=search_layout.btn_chan_sort.w ?
        search_layout.btn_chan_sort.x+search_layout.btn_chan_sort.w :
        search_layout.btn_search_youtube.x+search_layout.btn_search_youtube.w;
    assert(search_layout.channel_search_box.w<=360.0 &&
           search_layout.btn_search_youtube.w>=measure_btn_width(u,false,"Hide channel search",44.0) &&
           fabs(search_layout.btn_channel_close.x+search_layout.btn_channel_close.w-
                controls_right)<0.01);
    assert(activate_control(u,HIT_BTN_CHANNEL_CLOSE));
    ui_on_resize(u,1366,900);
    for (int t=CHANNEL_TAB_LIVE;t<=CHANNEL_TAB_SEARCH;t++) {
        ui_set_channel_tabs(u,true,(ChannelTab)t,CHANNEL_SORT_NEWEST); ux_render(u);
        assert(!u->last_layout.btn_chan_sort.w && !activate_control(u,HIT_BTN_CHAN_SORT));
    }
    ui_set_channel_search_text(u,"submitted query"); ui_set_channel_tabs(u,true,CHANNEL_TAB_SEARCH,CHANNEL_SORT_NEWEST);
    local=channel_searches; ui_set_channel_search_text(u,"draft"); assert(channel_searches==local);
    assert(activate_control(u,HIT_BTN_SEARCH_YOUTUBE));
    activate_control(u,HIT_BTN_CHANNEL_CLEAR); assert(channel_searches==local && !u->search_len);
    activate_control(u,HIT_BTN_CHANNEL_GO); assert(channel_searches==local+1 && !channel_submitted[0]);
    ui_set_channel_tabs(u,true,CHANNEL_TAB_VIDEOS,CHANNEL_SORT_NEWEST);
    ui_set_channel_search_text(u,"draft"); local=channel_searches; activate_control(u,HIT_BTN_CHANNEL_CLEAR);
    assert(channel_searches==local);
    MediaList empty={0}; empty.heading=tt_strdup("Fixture channel"); ui_set_list(u,&empty,false);
    const char *messages[]={"No public videos","No live videos","No public playlists","No matching videos"};
    for (int t=0;t<4;t++) {
        ui_set_channel_search_text(u,"teaser"); ui_set_channel_tabs(u,true,(ChannelTab)t,CHANNEL_SORT_NEWEST);
        text_cache_clear(u->text_cache);
        help_capture[0]=0; capture_help=true; ux_render(u); capture_help=false;
        assert(strstr(help_capture,messages[t]) && strstr(help_capture,"Fixture channel"));
        assert(!strstr(help_capture,"Welcome to TuiTube"));
        if(t==CHANNEL_TAB_SEARCH) assert(strstr(help_capture,"Channel video search") && strstr(help_capture,"teaser"));
    }
    int tabs=channel_tabs, sorts=channel_sorts;
    ui_set_channel_tabs(u,false,CHANNEL_TAB_VIDEOS,CHANNEL_SORT_NEWEST); ux_render(u);
    assert(!activate_control(u,HIT_BTN_CHAN_PLAYLISTS) && !activate_control(u,HIT_BTN_CHAN_SORT));
    assert(channel_tabs==tabs && channel_sorts==sorts && u->last_layout.btn_sort.w>0);
    ui_destroy(u); config_free(&cfg);
}

static void test_menu_identity(void) {
    TuiTubeConfig cfg; config_init_defaults(&cfg); cfg.scale=1;
    UiCallbacks cbs={.on_play_playlist=observe_detail,.on_download_video=observe_detail,
        .on_view_channel=observe_detail,.on_view_recommended=observe_detail,.on_toggle_favorite=observe_detail};
    UiState *u=ui_create(&cfg,NULL,NULL,NULL,NULL,&cbs,NULL); assert(u); u->user_ctx=u;
    u->win_w=1366; u->win_h=900; u->view_kind=UI_VIEW_NEXT;
    MediaItem a={.id="source",.kind=ITEM_VIDEO,.title="A",.author_id="author-A"};
    MediaItem b={.id="selected",.kind=ITEM_VIDEO,.title="B",.author_id="author-B"};
    assert(media_list_append_copy(&u->list,&b)); u->selected_idx=0;
    const CtxAction actions[]={CTX_ACT_PLAYLIST,CTX_ACT_DOWNLOAD,CTX_ACT_CHANNEL,CTX_ACT_RECOMMENDED,CTX_ACT_FAVORITE};
    for(size_t i=0;i<sizeof(actions)/sizeof(*actions);i++) {
        u->list.items[0].kind=i==0 ? ITEM_PLAYLIST : ITEM_VIDEO;
        ui_set_detail_item(u,&a);
        build_ctx_menu(u,&u->list.items[0],2,2,false);
        int before=observed_calls; execute_ctx_action(u,actions[i]);
        assert(observed_calls==before+1 && !strcmp(observed_id,"selected"));
        assert(!strcmp(observed_author,"author-B") && observed_kind==u->list.items[0].kind);
        ui_set_detail_item(u,&a); build_ctx_menu(u,ui_get_detail_item(u),2,2,true);
        execute_ctx_action(u,actions[i]); assert(!strcmp(observed_id,"source"));
        build_ctx_menu(u,&u->list.items[0],2,2,false); before=observed_calls;
        strcpy(u->list.items[0].id,"replaced"); execute_ctx_action(u,actions[i]);
        assert(observed_calls==before); strcpy(u->list.items[0].id,"selected");
        build_ctx_menu(u,&u->list.items[0],2,2,false); size_t count=u->list.count; u->list.count=0;
        execute_ctx_action(u,actions[i]); assert(observed_calls==before); u->list.count=count;
    }
    ui_destroy(u); config_free(&cfg);
}

static void review_focus(UiState *u,HitId id) {
    FocusTarget targets[100];size_t n=focus_targets(u,targets);
    for(size_t i=0;i<n;i++)if(targets[i].id==id){focus_target(u,targets[i]);return;}
    assert(!"requested test target absent");
}
static void test_suspended_links(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    review_focus(u,HIT_DESC_LINK);toggle_help_modal(u,true);toggle_help_modal(u,false);
    ux_key(u,0,XKB_KEY_Return);assert(!strcmp(last_url,"https://example.org/original"));
    for(int settings=0;settings<2;settings++) {
        ux_render(u);review_focus(u,HIT_DESC_LINK);
        if(settings) settings_open(u);else toggle_help_modal(u,true);
        MediaItem replacement={.id="review",.kind=ITEM_VIDEO,.description="https://example.org/replacement"};
        ui_set_detail_item(u,&replacement);ux_render(u);
        if(settings) settings_close(u,true);else toggle_help_modal(u,false);
        ux_render(u);int before=links_opened;ux_key(u,0,XKB_KEY_Return);
        assert(links_opened==before);
    }
    ui_destroy(u);config_free(&cfg);
}
static void test_link_visibility(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);int before=links_opened;
    review_focus(u,HIT_DESC_LINK);ui_on_resize(u,640,200);
    ux_key(u,0,XKB_KEY_Return);assert(links_opened==before);
    ui_on_resize(u,1366,900);ux_render(u);
    review_focus(u,HIT_DESC_LINK);u->last_layout.desc_area.h=2;
    ux_key(u,0,XKB_KEY_Return);assert(links_opened==before);
    ux_render(u);
    /* A span taller than the viewport cannot carry a fully visible outline. */
    size_t spans=u->desc_link_rect_count;
    for(size_t i=0;i<spans;i++)u->desc_link_rects[i].rect.h=u->last_layout.desc_area.h+1;
    FocusTarget targets[100];size_t n=focus_targets(u,targets);
    for(size_t i=0;i<n;i++)assert(targets[i].id!=HIT_DESC_LINK);
    detail_layout_cache_clear(u);desc_links_reset(u);ux_render(u);
    StrBuf text;sb_init(&text);sb_append(&text,"https://example.org/first\n");
    for(int i=0;i<90;i++)sb_append(&text,"Line of description text.\n");
    sb_append(&text,"https://example.org/a/long/url/that/wraps/across/the/available/width/of/the/description/pane");
    free(u->detail_item.description);u->detail_item.description=sb_take(&text);ux_render(u);
    review_focus(u,HIT_DESC_LINK);ux_key(u,0,XKB_KEY_End);ux_key(u,0,XKB_KEY_Return);
    assert(links_opened==before);
    set_focus_zone(u,FOCUS_LIST);
    for(int i=0;i<40 && !(u->focus_id==HIT_DESC_LINK && u->focus_link==1);i++) ux_key(u,0,XKB_KEY_Tab);
    assert(u->focus_link==1 && u->desc_scroll_y>0 && links_opened==before);
    ux_render(u);assert(desc_link_visible(u,1));ux_key(u,0,XKB_KEY_Return);
    assert(links_opened==before+1 && strstr(last_url,"/a/long/url"));
    review_focus(u,HIT_DESC_LINK);u->dragging_desc_scrollbar=true;
    Rect track=u->last_layout.desc_scrollbar;
    motion(u,track.x+1,track.y+track.h);
    assert(u->focus_id==HIT_SEARCH_BOX);u->dragging_desc_scrollbar=false;
    ui_destroy(u);config_free(&cfg);
}
static void test_menu_consumption(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    KeyBinding *saved=cfg.key_bindings;size_t count=cfg.key_binding_count;
    xkb_keysym_t keys[]={XKB_KEY_Return,XKB_KEY_KP_Enter,XKB_KEY_space,XKB_KEY_Up,
        XKB_KEY_Down,XKB_KEY_Home,XKB_KEY_End,XKB_KEY_Escape,XKB_KEY_Tab,XKB_KEY_ISO_Left_Tab};
    for(int action=0;action<2;action++)for(size_t i=0;i<sizeof(keys)/sizeof(*keys);i++) {
        KeyBinding binding={.action=action ? ACT_QUIT : ACT_TOGGLE_HELP,.keysym=keys[i]};
        cfg.key_bindings=&binding;cfg.key_binding_count=1;
        set_focus_zone(u,FOCUS_LIST);build_ctx_menu(u,&u->list.items[0],2,2,false);
        int before=activations,q=quits;
        ui_on_key(u,0,keys[i],"",false);assert(u->ctx_menu.open && activations==before);
        ux_key(u,0,keys[i]);assert(!u->show_help && quits==q);
        assert(activations==before+(i<3));
        if(i>=3 && i<=6)assert(u->ctx_menu.open);
        else assert(!u->ctx_menu.open);
    }
    for(int action=0;action<2;action++) {
        KeyBinding binding={.action=action ? ACT_QUIT : ACT_TOGGLE_HELP,.keysym=XKB_KEY_F8};
        cfg.key_bindings=&binding;cfg.key_binding_count=1;
        build_ctx_menu(u,&u->list.items[0],2,2,false);int q=quits;ux_key(u,0,XKB_KEY_F8);
        if(action) assert(quits==q+1);else {assert(u->show_help);toggle_help_modal(u,false);}
    }
    cfg.key_bindings=saved;cfg.key_binding_count=count;
    build_ctx_menu(u,&u->list.items[0],2,2,false);ux_key(u,TT_MOD_CTRL,XKB_KEY_comma);
    assert(u->ctx_menu.open && u->settings.mode==SETTINGS_CLOSED);
    ui_destroy(u);config_free(&cfg);
}
static void test_modal_geometry(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    char dir[PATH_MAX];regression_temp_dir(dir,sizeof(dir));
    char *path=tt_path_join(dir,"tuitube.json"),*lock=tt_asprintf("%s.lock",path);
    cfg.save_path=tt_strdup(path);
    for(int variant=0;variant<6;variant++) {
        ux_render(u);review_focus(u,HIT_ACT_AUTOPLAY);int before=activations,toggle=ux_toggles;
        ux_key(u,TT_MOD_CTRL,XKB_KEY_comma);assert(u->settings.mode==SETTINGS_PREVIEW);
        if(variant==0)cfg.font_size+=2;
        if(variant==1)cfg.scale=1.25;
        if(variant==2)cfg.thumb_size+=8;
        if(variant==3)cfg.show_extra_metadata=!cfg.show_extra_metadata;
        settings_refresh_geometry(u);
        if(variant==4) {
            cfg.font_size+=2;
            settings_activate(u,ROW_COUNT+1);assert(u->settings.mode==SETTINGS_CONFIRM);
            settings_activate(u,ROW_COUNT+1);assert(u->settings.mode==SETTINGS_SAVED);
            settings_back(u);
        } else settings_close(u,true);
        ux_key(u,0,XKB_KEY_Return);assert(ux_toggles==toggle && activations==before);
        ux_render(u);assert(u->focus_id==HIT_ACT_AUTOPLAY);
        ux_key(u,0,XKB_KEY_Return);assert(ux_toggles==toggle+1 && activations==before);
    }
    cfg.scale=1;ux_render(u);review_focus(u,HIT_ACT_AUTOPLAY);toggle_help_modal(u,true);
    ui_on_resize(u,1366,850);toggle_help_modal(u,false);ux_render(u);
    assert(u->focus_id==HIT_ACT_AUTOPLAY);
    toggle_help_modal(u,true);strcpy(u->detail_item.id,"changed");u->has_last_layout=false;
    toggle_help_modal(u,false);ux_render(u);assert(u->focus_id==HIT_SEARCH_BOX);
    ui_destroy(u);config_free(&cfg);
    unlink(path);unlink(lock);rmdir(dir);free(lock);free(path);
}
static void test_sponsorblock_help(void) {
    char dir[PATH_MAX];regression_temp_dir(dir,sizeof(dir));
    char *path=tt_path_join(dir,"tuitube.json");assert(path);
    const char *configs[]={"{}",
        "{\"sponsorblock\":\"manual\",\"key_bindings\":[{\"action\":\"skip_sponsor\",\"mod\":\"Ctrl\",\"key\":\"j\"}]}",
        "{}"};
    for(size_t i=0;i<sizeof(configs)/sizeof(*configs);i++) {
        assert(tt_write_file_atomic(path,configs[i],strlen(configs[i])));
        TuiTubeConfig cfg;assert(config_load_from(&cfg,dir,path));
        UiState *u=ui_create(&cfg,NULL,NULL,NULL,NULL,NULL,NULL);assert(u);
        ux_key(u,0,XKB_KEY_F1);assert(u->show_help);
        capture_help=true;help_capture[0]=0;ux_render(u);capture_help=false;
        assert(strstr(help_capture,i==1?"Ctrl+j (mpv playback)":"F9 (mpv playback)"));
        if(i==1)assert(!strstr(help_capture,"F9 (mpv playback)"));
        assert(strstr(help_capture,"Playback control: SponsorBlock skip"));
        help_capture[0]=0;
        ui_destroy(u);config_free(&cfg);
    }
    assert(unlink(path)==0);free(path);assert(rmdir(dir)==0);
}

static void test_regions(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    const char *letters="/?hlyn";
    ui_set_search_text(u,"");set_focus_zone(u,FOCUS_SEARCH);
    for(const char *p=letters;*p;p++) {char text[]={*p,0};ui_on_key(u,0,(xkb_keysym_t)*p,text,true);}
    assert(!strcmp(u->search_buf,letters) && !u->show_help);
    ux_key(u,0,XKB_KEY_Escape);assert(u->focus_id==HIT_LIST_AREA);
    ux_key(u,TT_MOD_CTRL,XKB_KEY_F);assert(u->focus_id==HIT_SEARCH_BOX);
    ux_key(u,0,XKB_KEY_Down);assert(u->focus_id==HIT_LIST_AREA);
    ux_key(u,TT_MOD_CTRL,XKB_KEY_comma);assert(u->settings.mode==SETTINGS_PREVIEW);
    ux_key(u,0,XKB_KEY_l);assert(u->settings.mode==SETTINGS_PREVIEW);
    ux_key(u,0,XKB_KEY_Escape);ux_render(u);
    ux_key(u,0,XKB_KEY_F1);capture_help=true;help_capture[0]=0;ux_render(u);capture_help=false;
    assert(strstr(help_capture,"/ / Ctrl+F / Ctrl+L") && strstr(help_capture,"Ctrl+,"));
    assert(!strstr(help_capture,"F6 / Shift+F6") && strstr(help_capture,"Search & navigation"));
    ux_key(u,0,XKB_KEY_Escape);ux_render(u);
    KeyBinding *saved=cfg.key_bindings;size_t count=cfg.key_binding_count;
    KeyBinding only={ACT_TOGGLE_HELP,0,XKB_KEY_F1};cfg.key_bindings=&only;cfg.key_binding_count=1;
    ux_key(u,0,XKB_KEY_F1);capture_help=true;help_capture[0]=0;ux_render(u);capture_help=false;
    assert(strstr(help_capture,"(unbound)") && !strstr(help_capture,"Ctrl+F"));
    ux_key(u,0,XKB_KEY_Escape);cfg.key_bindings=saved;cfg.key_binding_count=count;ux_render(u);
    free(u->detail_item.description);u->detail_item.description=tt_strdup("");ux_render(u);
    set_focus_zone(u,FOCUS_LIST);ux_key(u,0,XKB_KEY_l);assert(u->focus_id==HIT_ACT_PLAY);
    ux_key(u,0,XKB_KEY_h);assert(u->focus_id==HIT_LIST_AREA);
    ux_key(u,0,XKB_KEY_F6);assert(u->focus_id==HIT_LIST_AREA);
    ux_key(u,TT_MOD_SHIFT,XKB_KEY_F6);assert(u->focus_id==HIT_LIST_AREA);
    ux_key(u,TT_MOD_CTRL,XKB_KEY_Tab);assert(u->focus_id==HIT_LIST_AREA);
    ui_on_resize(u,640,200);ux_render(u);set_focus_zone(u,FOCUS_LIST);
    ux_key(u,0,XKB_KEY_l);assert(u->focus_id==HIT_LIST_AREA);
    ui_destroy(u);config_free(&cfg);
}
static void test_play_next_menu(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    u->cbs.queue_entry=available_entry;u->cbs.on_play_next=choose_next;
    ui_set_now_playing(u,42,"another","Another");ux_render(u);set_focus_zone(u,FOCUS_LIST);
    int before=queued;
    ux_key(u,TT_MOD_SHIFT,XKB_KEY_F10);assert(u->ctx_menu.actions[1]==CTX_ACT_PLAY_NEXT);
    ux_key(u,0,XKB_KEY_Down);ux_key(u,0,XKB_KEY_Return);assert(queued==before+1 && !u->ctx_menu.open);
    Rect area=u->last_layout.list_area;
    pointer(u,TT_BTN_RIGHT,true,false,area.x+15,area.y+15);assert(u->ctx_menu.open);
    Rect target=u->ctx_menu.item_rects[1];
    pointer(u,TT_BTN_LEFT,true,false,target.x+5,target.y+5);assert(queued==before+2 && !u->ctx_menu.open);
    for(int stale=0;stale<3;stale++) {
        set_focus_zone(u,FOCUS_LIST);ux_key(u,TT_MOD_SHIFT,XKB_KEY_F10);ux_key(u,0,XKB_KEY_Down);
        if(stale==0) menu_entry=8;
        if(stale==1) strcpy(u->list.items[0].id,"changed");
        if(stale==2) ui_set_now_playing(u,43,"third","Third");
        ux_key(u,0,XKB_KEY_Return);assert(queued==before+2 && !u->ctx_menu.open);
        menu_entry=7;strcpy(u->list.items[0].id,"review");
    }
    ui_destroy(u);config_free(&cfg);
}

static void test_grouped_settings_geometry(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    const char *labels[]={"Playback Quality","Video Codec","SponsorBlock","Reuse Player Window",
        "Hide Shorts","Hide Members-Only Videos","Original Titles and Descriptions","Single-Click to Open",
        "Infinite Scroll","Save History","Dim Watched Videos","Theme","UI Scale","Font Size","Thumbnail Size",
        "Show Extra Metadata","Hide Shorts in Feed","Feed Age Limit","Videos per Channel",
        "Show Playback Messages","Retry Failed Playback Once"};
    assert(ROW_COUNT==21 && ROW_CODEC==1);
    for(int i=0;i<ROW_COUNT;i++) assert(!strcmp(settings_rows[i].label,labels[i]));
    free(cfg.video_format);cfg.video_format=tt_strdup("720p_vp9");cfg.has_video_format=true;settings_open(u);
    settings_choose(u,3);assert(u->settings.pending_quality==3 && u->settings.pending_codec==2);
    u->settings.focus=ROW_CODEC;
    const char *formats[]={"1080p","1080p_av1","1080p_vp9","1080p_avc"};
    for(int i=0;i<4;i++) {
        settings_choose(u,i);char text[32];
        settings_format_text(u->settings.pending_quality,u->settings.pending_codec,text,sizeof(text));
        assert(!strcmp(text,formats[i]));
    }
    settings_reset(u,ROW_CODEC);assert(!u->settings.pending_codec);
    u->settings.focus=ROW_QUALITY;settings_choose(u,0);assert(!u->settings.pending_quality);
    u->settings.focus=ROW_CODEC;settings_choose(u,2);assert(u->settings.pending_quality==SETTINGS_QUALITY_1080P60);
    settings_close(u,true);
    free(cfg.video_format);cfg.video_format=tt_strdup("bv[height<=1080]/b");settings_open(u);
    assert(u->settings.pending_quality<0);u->settings.focus=ROW_CODEC;settings_choose(u,1);
    assert(u->settings.pending_quality==SETTINGS_QUALITY_1080P60);settings_close(u,true);
    const int sizes[][2]={{640,480},{800,600},{1366,768}};
    const int fonts[]={8,13,24,48};const double scales[]={1,1.5,2};
    for(size_t v=0;v<3;v++) for(size_t f=0;f<4;f++) for(size_t z=0;z<3;z++) {
        cfg.scale=scales[z];cfg.font_size=fonts[f];ui_on_resize(u,sizes[v][0],sizes[v][1]);
        settings_open(u);ux_render(u);
        for(int i=0;i<ROW_COUNT;i++) {
            assert(u->settings.focus==i);
            u->settings.reveal=true;ux_render(u);SettingsLayout l;settings_layout(u,&l);
            double top=l.body.y+settings_row_top(l.row,l.control,i)-u->settings.scroll;
            Rect r=settings_row_control(&l,top);
            assert(r.y>=l.body.y-0.01 && r.y+r.h<=l.body.y+l.body.h+0.01);
            assert(settings_hit(u,r.x+r.w/2,r.y+r.h/2)==i);
            if(settings_rows[i].section && top-l.control/2>=l.body.y)
                assert(settings_hit(u,r.x+r.w/2,top-l.control/2)==-1);
            ux_key(u,0,XKB_KEY_Tab);
        }
        assert(u->settings.focus==ROW_COUNT);settings_close(u,true);
    }
    ui_destroy(u);config_free(&cfg);
}
static void test_toolbar_navigation(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);u->show_filters=true;ux_render(u);
    MediaItem b={.id="second",.kind=ITEM_VIDEO,.title="Second"};assert(media_list_append_copy(&u->list,&b));
    HitId ids[]={HIT_BTN_FILTERS,HIT_BTN_HELP,HIT_BTN_SETTINGS,HIT_BTN_SORT,HIT_BTN_TYPE,HIT_BTN_LIVE};
    xkb_keysym_t keys[]={XKB_KEY_Down,XKB_KEY_j,XKB_KEY_Home,XKB_KEY_End,XKB_KEY_Page_Down};
    for(size_t i=0;i<sizeof(ids)/sizeof(*ids);i++) {
        review_focus(u,ids[i]);ssize_t before=u->selected_idx;
        for(size_t k=0;k<sizeof(keys)/sizeof(*keys);k++)ux_key(u,0,keys[k]);
        assert(u->selected_idx==before);ux_key(u,TT_MOD_SHIFT,XKB_KEY_F10);assert(!u->ctx_menu.open);
    }
    ui_destroy(u);config_free(&cfg);
}

static uint32_t perimeter_pixel(UiState *u,Rect r) {
    cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,u->win_w,u->win_h);
    cairo_t *cr=cairo_create(surface);ui_on_render(u,cr,u->win_w,u->win_h);
    cairo_surface_flush(surface);int x=(int)r.x+1,y=(int)(r.y+r.h/2);
    uint32_t pixel;memcpy(&pixel,cairo_image_surface_get_data(surface)+
        y*cairo_image_surface_get_stride(surface)+x*4,4);
    cairo_destroy(cr);cairo_surface_destroy(surface);return pixel;
}
static void check_indicator_pixels(HitId id) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    cfg.theme.base.bg=(ColorRGBA){255,255,255,255};
    cfg.theme.text_normal.fg=(ColorRGBA){255,255,255,255};
    cfg.theme.text_normal.bg=(ColorRGBA){0,0,0,255};
    ui_set_search_text(u,"text");ux_render(u);
    Rect r=id==HIT_LIST_AREA ? u->last_layout.list_area : u->last_layout.btn_search_clear;
    set_focus_zone(u,FOCUS_DETAIL);uint32_t plain=perimeter_pixel(u,r);
    review_focus(u,id);uint32_t focus=perimeter_pixel(u,r);
    assert(focus!=plain);
    ColorRGBA color={(focus>>16)&255,(focus>>8)&255,focus&255,255};
    assert(color_contrast(color,cfg.theme.text_normal.bg)>=3);
    ui_destroy(u);config_free(&cfg);
}
static void test_clear_indicator(void) {check_indicator_pixels(HIT_BTN_SEARCH_CLEAR);}
static void test_results_indicator(void) {check_indicator_pixels(HIT_LIST_AREA);}
static void test_hint_ownership(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);KeyAction action;
    motion(u,u->last_layout.btn_help.x+2,u->last_layout.btn_help.y+2);
    assert(!strcmp(current_control_hint(u,&action),"Help"));
    set_focus_zone(u,FOCUS_SEARCH);ux_key(u,0,XKB_KEY_Tab);
    assert(!strcmp(current_control_hint(u,&action),"Search YouTube"));int before=redraws;
    motion(u,u->last_layout.btn_help.x+3,u->last_layout.btn_help.y+3);
    assert(redraws>before && !strcmp(current_control_hint(u,&action),"Help"));
    ui_on_pointer_leave(u);assert(!strcmp(current_control_hint(u,&action),"Search YouTube"));
    ui_destroy(u);config_free(&cfg);
}
static void test_hint_bindings(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);KeyAction action;
    KeyBinding *saved=cfg.key_bindings;size_t count=cfg.key_binding_count;
    KeyBinding bindings[]={{.action=ACT_QUIT,.keysym=XKB_KEY_F6},
        {.action=ACT_QUIT,.keysym=XKB_KEY_F10,.mods=TT_MOD_SHIFT}};
    cfg.key_bindings=bindings;cfg.key_binding_count=2;
    char text[128];region_shortcuts(u,text,sizeof(text));assert(!text[0]);
    const char *hint=control_hint(u,HIT_LIST_AREA,&action);
    assert(!strstr(hint,"F6") && !strstr(hint,"Shift+F10") && strstr(hint,"Right-Click"));
    bindings[0].action=ACT_FOCUS_DETAIL;region_shortcuts(u,text,sizeof(text));assert(!strcmp(text,"F6 details"));
    cfg.key_bindings=saved;cfg.key_binding_count=count;
    region_shortcuts(u,text,sizeof(text));assert(!strcmp(text,"H results / L details"));
    control_hint(u,HIT_BTN_SETTINGS,&action);assert(action==ACT_SHOW_SETTINGS);
    ui_destroy(u);config_free(&cfg);
}
static void test_typing_measurements(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    composition(u,"",0,"");font_measurements=0;
    ui_on_key(u,0,XKB_KEY_a,"a",true);ux_key(u,0,XKB_KEY_Left);ux_key(u,0,XKB_KEY_Delete);
    ux_key(u,TT_MOD_SHIFT,XKB_KEY_Shift_L);ux_key(u,TT_MOD_CTRL,XKB_KEY_Control_L);
    assert(font_measurements==0);
    ux_key(u,0,XKB_KEY_Tab);assert(u->focus_id==HIT_BTN_GO);
    int before=submitted_count;ux_key(u,0,XKB_KEY_Return);
    assert(submitted_count==before+1 && u->last_layout.search_box.w>0);
    ui_destroy(u);config_free(&cfg);
}
static void test_traversal_composition(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    for(int history=0;history<2;history++) {
        u->view_kind=history ? UI_VIEW_HISTORY : UI_VIEW_SEARCH;
        composition(u,"start",5,"_END");int before=submitted_count;
        ux_key(u,0,XKB_KEY_Tab);assert(u->focus_id==HIT_BTN_SEARCH_CLEAR && !strcmp(u->search_buf,"start_END"));
        ux_key(u,0,XKB_KEY_Tab);assert(u->focus_id==HIT_BTN_GO && submitted_count==before);
        ux_key(u,0,XKB_KEY_Return);assert(submitted_count==before+1 && !strcmp(submitted,"start_END"));
        composition(u,"",0,"世界");ux_key(u,0,XKB_KEY_Tab);
        assert(u->focus_id==HIT_BTN_SEARCH_CLEAR && !strcmp(u->search_buf,"世界"));
        ux_key(u,0,XKB_KEY_Return);assert(u->search_len==0 && u->ime_preedit_len==0);
        composition(u,"a世界z",1,"é");ux_key(u,TT_MOD_SHIFT,XKB_KEY_ISO_Left_Tab);
        assert(!strcmp(u->search_buf,"aé世界z") && !u->ime_preedit_len);
    }
    ui_destroy(u);config_free(&cfg);
}
static void test_region_composition(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    const char *text[]={"start","a世界z","","start"};
    const char *pre[]={"_END","é","世界",""};
    const char *want[]={"start","a世界z","","start"};
    for(int history=0;history<2;history++) for(int reverse=0;reverse<2;reverse++) {
        u->view_kind=history ? UI_VIEW_HISTORY : UI_VIEW_SEARCH;
        uint32_t mods=0;
        xkb_keysym_t exit_key=reverse ? XKB_KEY_Down : XKB_KEY_Escape;
        for(size_t i=0;i<4;i++) for(int legacy=0;legacy<2;legacy++) {
            /* Compare destination with a freshly rendered, already committed buffer. */
            composition(u,want[i],strlen(want[i]),"");ux_render(u);
            ux_key(u,mods,exit_key);HitId destination=u->focus_id;
            composition(u,text[i],i==1 ? 1 : strlen(text[i]),pre[i]);ux_render(u);
            if(legacy) u->focus_id=HIT_NONE;
            int before=submitted_count, filters=filtered_count;
            ux_key(u,mods,exit_key);
            assert(u->focus_id==destination && !strcmp(u->search_buf,want[i]));
            assert(!u->ime_preedit_len && u->search_len==strlen(want[i]));
            assert(u->search_cursor==(i==1 ? 1 : strlen(want[i])));
            assert(submitted_count==before);
            assert(filtered_count==filters);
            ux_key(u,mods,XKB_KEY_h);
            assert(!strcmp(u->search_buf,want[i]) && submitted_count==before);
            assert(filtered_count==filters);
        }
        /* Explicit F6 bindings still dispatch during text entry. */
        KeyBinding *saved=cfg.key_bindings;size_t count=cfg.key_binding_count;
        KeyBinding binding={.mods=mods,.keysym=XKB_KEY_F6,.action=ACT_TOGGLE_HELP};
        cfg.key_bindings=&binding;cfg.key_binding_count=1;
        composition(u,"start",5,"_END");ux_key(u,mods,XKB_KEY_F6);
        assert(u->show_help && !strcmp(u->search_buf,"start"));
        toggle_help_modal(u,false);cfg.key_bindings=saved;cfg.key_binding_count=count;
        /* Direct detail focus cannot land on hidden controls. */
        ui_on_resize(u,640,200);composition(u,"start",5,"_END");ux_render(u);
        ux_key(u,0,XKB_KEY_Escape);ux_key(u,0,XKB_KEY_l);
        assert(u->focus_id==HIT_LIST_AREA && !strcmp(u->search_buf,"start"));
        ui_on_resize(u,1366,900);ux_render(u);
    }
    ui_destroy(u);config_free(&cfg);
}
static int page_requests, downloads;
static void pending_page(void *ctx){(void)ctx;page_requests++;}
static void pending_download(void *ctx){(void)ctx;downloads++;simulated_download=true;}
static void test_disabled_focus(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    u->cbs.on_next_page=pending_page;u->cbs.on_download_video=pending_download;
    u->list.continuation_token=tt_strdup("next");ux_render(u);review_focus(u,HIT_BTN_NEXT_PAGE);
    int play=activations;ux_key(u,0,XKB_KEY_Return);assert(page_requests==1 && u->loading_more);
    xkb_keysym_t keys[]={XKB_KEY_Return,XKB_KEY_KP_Enter,XKB_KEY_space};
    for(int i=0;i<9;i++)ux_key(u,0,keys[i%3]);
    assert(page_requests==1 && activations==play && u->focus_id==HIT_BTN_NEXT_PAGE);
    ux_render(u);Rect r=u->last_layout.btn_next_page;uint32_t focused=perimeter_pixel(u,r);
    set_focus_zone(u,FOCUS_SEARCH);assert(perimeter_pixel(u,r)!=focused);
    u->loading_more=false;ux_render(u);review_focus(u,HIT_BTN_NEXT_PAGE);
    ux_key(u,0,XKB_KEY_Return);assert(page_requests==2);ux_key(u,0,XKB_KEY_Tab);
    assert(u->focus_id!=HIT_BTN_NEXT_PAGE);u->loading_more=false;ux_render(u);
    review_focus(u,HIT_BTN_NEXT_PAGE);free(u->list.continuation_token);u->list.continuation_token=NULL;
    int before=redraws;ux_key(u,0,XKB_KEY_Return);
    assert(u->focus_id==HIT_SEARCH_BOX && redraws>before && activations==play);
    ux_render(u);assert(u->focus_id==HIT_SEARCH_BOX);
    review_focus(u,HIT_ACT_DOWNLOAD);ux_key(u,0,XKB_KEY_Return);assert(downloads==1);
    for(int i=0;i<9;i++)ux_key(u,0,keys[i%3]);
    assert(downloads==1 && activations==play && u->focus_id==HIT_ACT_DOWNLOAD);
    ux_render(u);r=u->last_layout.act_download;focused=perimeter_pixel(u,r);
    set_focus_zone(u,FOCUS_SEARCH);assert(perimeter_pixel(u,r)!=focused);
    simulated_download=false;ux_render(u);review_focus(u,HIT_ACT_DOWNLOAD);
    ux_key(u,0,XKB_KEY_Return);assert(downloads==2);simulated_download=false;
    ui_destroy(u);config_free(&cfg);
}

static void test_playing_state(void) {
    TuiTubeConfig cfg; UiState *u=review_ui(&cfg);
    ssize_t selected=u->selected_idx; double scroll=u->list_scroll_y;
    FocusZone focus=u->focus_zone; MediaItem *items=u->list.items;
    char *detail_title=u->detail_item.title,*detail_description=u->detail_item.description;
    double detail_scroll=u->desc_scroll_y;
    UiViewKind view=u->view_kind;bool back=u->can_go_back;
    SearchFilter filter=u->filter;
    ui_set_status(u,"Actionable error");
    ui_set_playback_notice(u,"Autoplay compatibility");
    ui_set_now_playing(u,1,"video-one","First");
    ui_set_now_playing(u,2,"video-two","Second");
    ui_set_now_playing(u,1,"video-three","Automatic");
    assert(u->playing->session==2 && !strcmp(u->playing->title,"Second"));
    assert(!strcmp(u->playing->next->title,"Automatic"));
    ux_render(u);
    assert(u->selected_idx==selected && u->list_scroll_y==scroll && u->focus_zone==focus);
    assert(u->list.items==items && !strcmp(u->status_text,"Actionable error"));
    assert(u->detail_item.title==detail_title && u->detail_item.description==detail_description);
    assert(u->desc_scroll_y==detail_scroll && u->view_kind==view && u->can_go_back==back);
    assert(!memcmp(&u->filter,&filter,sizeof(filter)));
    ui_set_now_playing(u,2,NULL,NULL);
    assert(u->playing->session==1);
    ui_set_now_playing(u,1,NULL,NULL);assert(!u->playing);
    ui_set_status(u,"Launched mpv: Review");
    ui_set_playback_notice(u,"Autoplay compatibility");
    assert(!strcmp(u->status_text,"Autoplay compatibility"));
    ui_set_status(u,"Launched mpv: Review (warning: yt-dlp not found)");
    ui_set_playback_notice(u,"Autoplay compatibility");
    assert(strstr(u->status_text,"warning:"));
    ui_set_now_playing(u,3,"review","A long playing title that must fit at narrow widths");
    u->list.items[0].watched=true;u->list.items[0].duration_text=tt_strdup("12:34");
    cfg.dim_watched_videos=true;
    const int sizes[][4]={{1366,900,96,13},{640,480,36,13},{900,600,36,24}};
    check_playing_labels=true;
    const char *themes[]={"dark","light","yuuka","catppuccin-mocha"};
    for(size_t k=0;k<sizeof(themes)/sizeof(*themes)+1;++k) {
        assert(config_apply_theme(&cfg,themes[k%4]));
        if(k==4) {
            /* Custom translucent theme with an unreadable preferred label. */
            cfg.theme.elem_selected.bg=(ColorRGBA){128,128,128,96};
            cfg.theme.elem_selected.fg=cfg.theme.text_normal.fg=cfg.theme.elem_selected.bg;
        }
        for(size_t i=0;i<sizeof(sizes)/sizeof(*sizes);++i) {
            cfg.thumb_size=sizes[i][2];cfg.font_size=sizes[i][3];
            ui_on_resize(u,sizes[i][0],sizes[i][1]);
            playing_labels=playing_footers=0;ux_render(u);
            assert(playing_labels==1 && playing_footers==1);
            const Rect others[]={watched_label,duration_label};
            for(size_t j=0;j<2;++j)
                assert(playing_label.x+playing_label.w<=others[j].x ||
                       others[j].x+others[j].w<=playing_label.x ||
                       playing_label.y+playing_label.h<=others[j].y ||
                       others[j].y+others[j].h<=playing_label.y);
            assert(u->selected_idx==selected && u->list.items==items);
        }
    }
    check_playing_labels=false;
    ui_destroy(u);config_free(&cfg);
}

static uint64_t navigated_session;
static int playing_navigations, browsing_notices;
static void playing_navigate(void *ctx,uint64_t session) {
    (void)ctx;navigated_session=session;++playing_navigations;
}
static void browsing_notice(void *ctx) {(void)ctx;++browsing_notices;}
static void test_playing_navigation(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    u->cbs.on_now_playing=playing_navigate;u->cbs.on_browse=browsing_notice;
    cfg.font_size=24;ui_on_resize(u,640,480);
    ui_set_now_playing(u,1,"review","Very long current title that needs truncation");
    simulated_download=true;ux_render(u);simulated_download=false;
    Layout l;compute_layout(u,&l);assert(rect_inside(l.now_playing,l.status_bar));
    assert(l.now_playing.w>cfg.font_size*8);
    double x=l.now_playing.x+10,y=l.now_playing.y+10;
    assert(hit_test(u,&l,x,y)==HIT_NOW_PLAYING);
    FocusTarget targets[100];size_t n=focus_targets(u,targets);assert(n<100);
    assert(targets[n-1].id==HIT_NOW_PLAYING);
    focus_target(u,targets[n-1]);traverse_focus(u,false);traverse_focus(u,true);
    assert(u->focus_id==HIT_NOW_PLAYING);
    ui_on_pointer_button(u,TT_BTN_LEFT,true,false,x,y);assert(!playing_navigations);
    ui_on_pointer_button(u,TT_BTN_LEFT,false,false,x,y);
    assert(playing_navigations==1 && navigated_session==1);
    ui_on_pointer_button(u,TT_BTN_LEFT,true,false,x,y);
    ui_set_now_playing(u,2,"second","Second");
    ui_on_pointer_button(u,TT_BTN_LEFT,false,false,x,y);assert(playing_navigations==1);
    for(size_t i=0;i<2;++i) {
        xkb_keysym_t key=i?XKB_KEY_space:XKB_KEY_Return;
        u->focus_id=HIT_NOW_PLAYING;
        ui_on_key(u,0,key,NULL,true);assert(playing_navigations==(int)i+1);
        ui_on_key(u,0,key,NULL,false);assert(playing_navigations==(int)i+2);
    }
    ui_on_key(u,0,XKB_KEY_space,NULL,true);ui_set_now_playing(u,2,NULL,NULL);
    ui_on_key(u,0,XKB_KEY_space,NULL,false);assert(playing_navigations==3);
    u->show_help=true;ui_on_pointer_button(u,TT_BTN_LEFT,true,false,x,y);
    ui_on_pointer_button(u,TT_BTN_LEFT,false,false,x,y);assert(playing_navigations==3);
    u->show_help=false;
    ui_set_now_playing(u,3,"third","Third");
    u->ctx_menu.open=true;
    ui_on_pointer_button(u,TT_BTN_LEFT,true,false,x,y);
    ui_on_pointer_button(u,TT_BTN_LEFT,false,false,x,y);assert(playing_navigations==3);
    settings_open(u);
    ui_on_pointer_button(u,TT_BTN_LEFT,true,false,x,y);
    ui_on_pointer_button(u,TT_BTN_LEFT,false,false,x,y);assert(playing_navigations==3);
    settings_close(u,true);
    int notices=browsing_notices;ui_on_pointer_motion(u,20,200);
    assert(browsing_notices==notices);
    compute_layout(u,&l);u->ptr_x=l.list_area.x+10;u->ptr_y=l.list_area.y+10;
    ui_on_pointer_axis(u,0,1);assert(browsing_notices==notices+1);
    scroll_desc(u,1);assert(browsing_notices==notices+2);
    /* Automatic presentation keeps overlays and the active region. */
    set_focus_zone(u,FOCUS_DETAIL);u->focus_id=HIT_ACT_PLAY;u->show_help=true;
    u->modal_zone=FOCUS_DETAIL;u->modal_focus=HIT_ACT_PLAY;
    MediaList basic={0};MediaItem row={.kind=ITEM_VIDEO,.id="next",.title="Next"};
    assert(media_list_append_copy(&basic,&row));ui_present_playing(u,&basic,&row);
    assert(u->show_help && u->focus_zone==FOCUS_DETAIL && u->modal_zone==FOCUS_DETAIL);
    u->modal_focus=HIT_DESC_LINK;u->modal_link=0;
    assert(media_list_append_copy(&basic,&row));ui_present_playing(u,&basic,&row);
    assert(u->modal_zone==FOCUS_DETAIL && u->modal_focus==HIT_ACT_PLAY);
    u->focus_zone=FOCUS_LIST;u->focus_id=HIT_NOW_PLAYING;
    assert(media_list_append_copy(&basic,&row));ui_present_playing(u,&basic,&row);
    assert(u->focus_id==HIT_NOW_PLAYING);
    u->show_help=false;ux_render(u);
    ui_destroy(u);config_free(&cfg);
}

static void test_list_pointer_axis(void) {
    TuiTubeConfig cfg;
    UiState *u = review_ui(&cfg);
    ui_set_nav_state(u, UI_VIEW_SEARCH, false);
    Layout l;
    compute_layout(u, &l);
    u->ptr_x = l.list_area.x + l.list_area.w / 2;
    u->ptr_y = l.list_area.y + l.list_area.h / 2;
    ui_on_pointer_axis(u, 0.0, 15.0);
    assert(u->list_scroll_y == 0.0); /* The initial single row fits. */

    MediaItem item = {.kind = ITEM_VIDEO, .id = "scroll", .title = "Scroll result"};
    for (size_t i = 0; i < 24; ++i) assert(media_list_append_copy(&u->list, &item));
    ssize_t selected = u->selected_idx;
    const struct { int thumb_size; double notch, small; } cases[] = {
        {cfg.thumb_size, 110.0, 11.0}, {144, 200.0, 20.0}
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
        cfg.thumb_size = cases[i].thumb_size;
        compute_layout(u, &l);
        double notch = cases[i].notch;
        ui_on_pointer_axis(u, 0.0, 15.0);
        assert(fabs(u->list_scroll_y - notch) < 1e-9);
        ui_on_pointer_axis(u, 0.0, 1.5);
        assert(fabs(u->list_scroll_y - (notch + cases[i].small)) < 1e-9);
        ui_on_pointer_axis(u, 0.0, -1.5);
        assert(fabs(u->list_scroll_y - notch) < 1e-9);
        ui_on_pointer_axis(u, 15.0, 0.0);
        assert(fabs(u->list_scroll_y - notch) < 1e-9);

        ui_on_pointer_axis(u, 0.0, 10000.0);
        assert(u->list_scroll_y == u->list.count * row_height(u) - l.list_area.h);
        ui_on_pointer_axis(u, 0.0, -10000.0);
        assert(u->list_scroll_y == 0.0 && u->selected_idx == selected);
    }

    cfg.infinite_scroll = true;
    u->list.continuation_token = tt_strdup("next");
    assert(u->list.continuation_token);
    u->cbs.on_next_page = pending_page;
    int before = page_requests;
    compute_layout(u, &l);
    double threshold = (u->list.count - 2) * row_height(u) - l.list_area.h;
    /* Stop just short of the two-row threshold, then cross it. */
    u->list_scroll_y = threshold - 1.0 - cases[1].small;
    ui_on_pointer_axis(u, 0.0, 1.5);
    assert(page_requests == before && !u->loading_more);
    ui_on_pointer_axis(u, 0.0, 1.5);
    assert(page_requests == before + 1 && u->loading_more);
    ui_on_pointer_axis(u, 0.0, 15.0);
    assert(page_requests == before + 1);
    page_requests = before;

    u->desc_max_scroll = 500.0;
    u->ptr_x = l.right_pane.x + l.right_pane.w / 2;
    u->ptr_y = l.right_pane.y + l.right_pane.h / 2;
    double list_scroll = u->list_scroll_y;
    ui_on_pointer_axis(u, 0.0, 15.0);
    assert(fabs(u->desc_scroll_y - 67.5) < 1e-9);
    assert(u->list_scroll_y == list_scroll && u->selected_idx == selected);

    ui_destroy(u);
    config_free(&cfg);
}

static void test_row_preferences(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    media_list_free(&u->list);
    MediaItem row={.kind=ITEM_VIDEO,.id="row",.title="Audit row",.author="Audit author",.view_count_text="42 views",.published_text="2 days ago"};
    assert(media_list_append_copy(&u->list,&row));
    cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1366,900);
    cairo_t *cr=cairo_create(surface);Layout l;compute_layout(u,&l);
    audit_row_labels=true;
    const char *themes[]={"dark","light","yuuka","catppuccin-mocha"};
    for(size_t k=0;k<sizeof(themes)/sizeof(*themes)+2;++k) {
        assert(config_apply_theme(&cfg,themes[k%4]));
        if(k>=4) {
            /* Exercise source alpha, layered surfaces, and fallback when the
             * preferred RGB itself cannot reach the readability threshold. */
            cfg.theme.base.bg=(ColorRGBA){20,30,40,255};
            cfg.theme.text_normal.bg=(ColorRGBA){100,110,120,128};
            cfg.theme.text_hover.bg=(ColorRGBA){70,80,90,128};
            cfg.theme.elem_selected.bg=(ColorRGBA){130,140,150,128};
            ColorRGBA fg=k==4?(ColorRGBA){240,245,250,64}:(ColorRGBA){100,110,120,64};
            cfg.theme.text_normal.fg=cfg.theme.text_hover.fg=cfg.theme.elem_selected.fg=fg;
        }
        for(int watched=0;watched<2;watched++)for(int dim=0;dim<2;dim++)for(int state=0;state<3;state++)for(int extra=0;extra<2;extra++) {
            u->list.items[0].watched=watched;cfg.dim_watched_videos=dim;
            u->selected_idx=state==2?0:-1;u->hover_idx=state==1?0:-1;
            cfg.show_extra_metadata=extra;audit_views=audit_age=false;audit_text_count=0;
            cairo_set_source_rgb(cr,0,0,0);cairo_paint(cr);
            set_cairo_color(cr,cfg.theme.base.bg,1);cairo_paint(cr);
            set_cairo_color(cr,cfg.theme.text_normal.bg,1);cairo_paint(cr);
            audit_title_alpha=-1;
            render_list_row(u,cr,&l,0,row_height(u),128,72);
            assert(audit_title_alpha>0 && audit_title_alpha<=1);
            if(k<4 && (!watched || !dim || state==2)) assert(fabs(audit_title_alpha-1)<0.001);
            /* Keep the preferred title dimming when it already passes. */
            if(k==0 && watched && dim && state==0) assert(fabs(audit_title_alpha-0.56)<0.005);
            assert(audit_text_count==3+extra);
            assert(audit_views==(bool)extra && audit_age);
        }
    }
    /* A bright/dark host backdrop must not cause translucent themes to lose
     * their chosen foreground or watched/metadata dimming. An opaque layer at
     * any level makes contrast correction valid again. */
    cfg.show_extra_metadata=true;
    for(int light=0;light<2;light++)for(int opaque=0;opaque<4;opaque++)
    for(int watched=0;watched<2;watched++)for(int dim=0;dim<2;dim++)for(int state=0;state<3;state++) {
        uint8_t shade=light?255:0;
        cfg.theme.base.bg=(ColorRGBA){shade,shade,shade,opaque==1?255:0};
        cfg.theme.text_normal.bg=(ColorRGBA){shade,shade,shade,opaque==2?255:64};
        cfg.theme.text_hover.bg=cfg.theme.elem_selected.bg=(ColorRGBA){shade,shade,shade,opaque==3?255:64};
        audit_preferred=(ColorRGBA){255-shade,255-shade,255-shade,light?255:160};
        cfg.theme.text_normal.fg=cfg.theme.text_hover.fg=cfg.theme.elem_selected.fg=audit_preferred;
        u->list.items[0].watched=watched;cfg.dim_watched_videos=dim;
        u->selected_idx=state==2?0:-1;u->hover_idx=state==1?0:-1;
        audit_dim=watched && dim && state!=2?0.56:1;
        audit_translucent=opaque==0 || (opaque==3 && state==0);
        audit_text_count=0;
        cairo_set_source_rgb(cr,light,light,light);cairo_paint(cr);
        set_cairo_color(cr,cfg.theme.base.bg,1);cairo_paint(cr);
        set_cairo_color(cr,cfg.theme.text_normal.bg,1);cairo_paint(cr);
        render_list_row(u,cr,&l,0,row_height(u),128,72);
        assert(audit_text_count==4);
    }
    audit_translucent=false;
    audit_row_labels=false;cairo_destroy(cr);cairo_surface_destroy(surface);
    ui_destroy(u);config_free(&cfg);
}

static int audit_pages;
static void audit_next_page(void *ctx) {(void)ctx;++audit_pages;}
static void test_settings_geometry_and_activation(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);
    u->cbs.on_activate_item=activate;u->cbs.on_next_page=audit_next_page;
    MediaItem row={.kind=ITEM_VIDEO,.id="audit",.title="Audit"};
    assert(media_list_append_copy(&u->list,&row));
    const double scales[]={0.5,1.37,3};
    for(size_t i=0;i<3;i++) {
        cfg.scale=scales[i];u->win_w=2400;u->win_h=1800;
        cfg.font_size=i==0?8:48;cfg.thumb_size=i==0?36:240;
        PangoFontDescription *desc=make_font_desc_w(u,1,PANGO_WEIGHT_NORMAL);
        assert(pango_font_description_get_size(desc)==cfg.font_size*PANGO_SCALE);pango_font_description_free(desc);
        double height=row_height(u);cfg.show_extra_metadata=true;
        assert(row_height(u)>=height);cfg.show_extra_metadata=false;
        Layout l;compute_layout(u,&l);
        double x=l.list_area.x+20,y=l.list_area.y+row_height(u)/2;
        assert(hit_test(u,&l,x,y)==HIT_LIST_ITEM);
        cfg.single_click_select=false;int before=activations;
        pointer(u,TT_BTN_LEFT,true,false,x,y);pointer(u,TT_BTN_LEFT,false,false,x,y);
        assert(activations==before);
        cfg.single_click_select=true;
        pointer(u,TT_BTN_LEFT,true,false,x,y);pointer(u,TT_BTN_LEFT,false,false,x,y);
        assert(activations==before+1);
        cfg.single_click_select=false;
        pointer(u,TT_BTN_LEFT,true,true,x,y);pointer(u,TT_BTN_LEFT,false,false,x,y);
        assert(activations==before+2);
    }
    cfg.scale=1;cfg.font_size=13;cfg.thumb_size=72;
    u->focus_zone=FOCUS_LIST;
    Layout l;
    const int widths[]={200,380,1200};
    for(size_t i=0;i<3;i++) {
        cfg.playlist_width=widths[i];compute_layout(u,&l);
        assert(l.left_pane.w==widths[i]);
    }
    ui_on_key(u,TT_MOD_CTRL,XKB_KEY_bracketright,"",true);assert(cfg.playlist_width==1200);
    cfg.playlist_width=200;
    ui_on_key(u,TT_MOD_CTRL,XKB_KEY_bracketleft,"",true);assert(cfg.playlist_width==200);
    ui_on_key(u,TT_MOD_CTRL,XKB_KEY_bracketright,"",true);assert(cfg.playlist_width==200);
    KeyBinding *old_bindings=cfg.key_bindings;size_t old_count=cfg.key_binding_count;
    KeyBinding resize_binding={ACT_INC_LIST_SIZE,TT_MOD_CTRL,XKB_KEY_bracketright};
    cfg.key_bindings=&resize_binding;cfg.key_binding_count=1;
    ui_on_key(u,TT_MOD_CTRL,XKB_KEY_bracketright,"",true);assert(cfg.playlist_width==224);
    cfg.key_bindings=old_bindings;cfg.key_binding_count=old_count;
    compute_layout(u,&l);
    pointer(u,TT_BTN_LEFT,true,false,l.splitter.x+2,l.splitter.y+10);
    assert(u->dragging_splitter);motion(u,402,l.splitter.y+10);
    pointer(u,TT_BTN_LEFT,false,false,402,l.splitter.y+10);
    assert(cfg.playlist_width==400 && !u->dragging_splitter);
    u->win_w=600;compute_layout(u,&l);assert(l.left_pane.w<=312);
    u->win_w=2400;
    compute_layout(u,&l);u->list.continuation_token=tt_strdup("next");
    cfg.infinite_scroll=false;maybe_infinite_scroll(u,&l);assert(!audit_pages);
    cfg.infinite_scroll=true;maybe_infinite_scroll(u,&l);assert(audit_pages==1 && u->loading_more);
    maybe_infinite_scroll(u,&l);assert(audit_pages==1);
    u->loading_more=false;free(u->list.continuation_token);u->list.continuation_token=NULL;
    maybe_infinite_scroll(u,&l);assert(audit_pages==1);
    settings_open(u);double scale=cfg.scale;int font=cfg.font_size,thumb=cfg.thumb_size;
    bool dim=cfg.dim_watched_videos,extra=cfg.show_extra_metadata;
    settings_reset(u,ROW_SCALE);settings_reset(u,ROW_FONT);settings_reset(u,ROW_THUMB);
    settings_apply(u,ROW_DIM,(SettingsValues){.options={[ROW_DIM]=!dim}});
    settings_apply(u,ROW_METADATA,(SettingsValues){.options={[ROW_METADATA]=!extra}});
    settings_close(u,true);
    assert(cfg.scale==scale && cfg.font_size==font && cfg.thumb_size==thumb);
    assert(cfg.dim_watched_videos==dim && cfg.show_extra_metadata==extra);
    ui_destroy(u);config_free(&cfg);
}

static void test_font_reload_contract(void) {
    TuiTubeConfig cfg;config_init_defaults(&cfg);
    char dir[PATH_MAX];regression_temp_dir(dir,sizeof(dir));
    snprintf(cfg.config_dir,sizeof(cfg.config_dir),"%s",dir);
    UiState ui={.cfg=&cfg};
    PangoContext *ctx=pango_font_map_create_context(pango_cairo_font_map_get_default());
    ui.measure_pl=pango_layout_new(ctx);g_object_unref(ctx);
    const char *values[]={"monospace","Family With Spaces","Phông chữ", "missing.TTF",
        "missing.otf","missing.ttc","./missing","/missing/font.ttf",""};
    for(size_t i=0;i<sizeof(values)/sizeof(values[0]);i++) {
        free(cfg.font);cfg.font=tt_strdup(values[i]);ui_reload_font(&ui);
        const char *expected=i<3 ? values[i] : "Sans";
        PangoFontDescription *desc=make_font_desc_w(&ui,1,PANGO_WEIGHT_NORMAL);
        assert(!strcmp(pango_font_description_get_family(desc),expected));
        assert(pango_font_description_get_size(desc)==cfg.font_size*PANGO_SCALE);
        pango_font_description_free(desc);
    }
    char *bad=tt_path_join(dir,"broken.ttf");assert(tt_write_file_atomic(bad,"bad",3));
    free(cfg.font);cfg.font=tt_strdup("broken.ttf");ui_reload_font(&ui);
    assert(!strcmp(ui.font_family,"Sans"));assert(unlink(bad)==0);free(bad);
    /* Reuse the font already selected by Fontconfig as a deterministic file fixture. */
    FcPattern *query=FcNameParse((const FcChar8 *)"sans");
    FcConfigSubstitute(NULL,query,FcMatchPattern);FcDefaultSubstitute(query);
    FcResult result;FcPattern *match=FcFontMatch(NULL,query,&result);FcChar8 *file=NULL,*family=NULL;
    assert(match && FcPatternGetString(match,FC_FILE,0,&file)==FcResultMatch);
    assert(FcPatternGetString(match,FC_FAMILY,0,&family)==FcResultMatch);
    char *local=tt_path_join(dir,"fixture.ttf");size_t len=0;char *bytes=tt_read_file((const char *)file,&len);
    assert(bytes && tt_write_file_atomic(local,bytes,len));free(bytes);
    free(cfg.font);cfg.font=tt_strdup("fixture.ttf");ui_reload_font(&ui);
    PangoFontDescription *desc=make_font_desc_w(&ui,1,PANGO_WEIGHT_NORMAL);
    assert(!strcmp(pango_font_description_get_family(desc),(const char *)family));pango_font_description_free(desc);
    FcPatternDestroy(match);FcPatternDestroy(query);
    FcConfigAppFontClear(NULL);
    assert(unlink(local)==0);free(local);
    free(ui.font_family);g_clear_object(&ui.measure_pl);config_free(&cfg);
    regression_remove_dir(dir);
}

static void cache_bounds(const TextCache *c) {
    size_t render_bytes=0,measure_bytes=0;
    for(size_t i=0;i<TEXT_RENDER_CAP;++i)if(c->render[i].layout) {
        assert(c->render[i].bytes<=4096);render_bytes+=c->render[i].bytes;
        assert(c->render[i].bytes==strlen(pango_layout_get_text(c->render[i].layout))+1);
    }
    for(size_t i=0;i<TEXT_MEASURE_CAP;++i)if(c->measure[i].text) {
        assert(c->measure[i].bytes<=1024);measure_bytes+=c->measure[i].bytes;
    }
    assert(render_bytes==c->render_bytes && render_bytes<=64*1024);
    assert(measure_bytes==c->measure_bytes && measure_bytes<=16*1024);
}

static void test_text_cache(void) {
    TuiTubeConfig cfg;UiState *u=review_ui(&cfg);assert(u->text_cache);
    const char *texts[]={"Wrapped title with many words 日本語 العربية é אבג", "é", "مرحبا بالعالم", "Title"};
    const double scales[]={1,1.25,1.5,2,1.37};
    for(size_t s=0;s<5;++s)for(size_t t=0;t<4;++t)for(int title=0;title<2;++title)
    for(int align=0;align<3;++align)for(int options=0;options<2;++options) {
        cfg.font_size=t%2?19:13;
        int dims[2][2];cairo_surface_t *surfaces[2];
        /* A different Cairo context/surface each time; alternate cached and
         * fresh layout construction in the same machine/font environment. */
        for(int fresh=0;fresh<2;++fresh) {
            surfaces[fresh]=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,700,220);
            cairo_surface_set_device_scale(surfaces[fresh],s%2?1.25:1,s%2?1.25:1);
            cairo_t *cr=cairo_create(surfaces[fresh]);cairo_scale(cr,scales[s],scales[(s+2)%5]);
            cairo_font_options_t *fo=cairo_font_options_create();
            cairo_font_options_set_antialias(fo,options?CAIRO_ANTIALIAS_GRAY:CAIRO_ANTIALIAS_NONE);
            cairo_font_options_set_hint_metrics(fo,options?CAIRO_HINT_METRICS_OFF:CAIRO_HINT_METRICS_ON);
            cairo_set_font_options(cr,fo);cairo_font_options_destroy(fo);
            TextCache *saved=u->text_cache;if(fresh)u->text_cache=NULL;
            bool owned;PangoLayout *p=text_render_acquire(u,cr,texts[t],title?0.96:0.85,
                title?PANGO_WEIGHT_SEMIBOLD:PANGO_WEIGHT_NORMAL,137*PANGO_SCALE+31,(PangoAlignment)align,title,&owned);
            pango_layout_get_pixel_size(p,&dims[fresh][0],&dims[fresh][1]);
            cairo_set_source_rgb(cr,1,1,1);cairo_move_to(cr,2,2);pango_cairo_show_layout(cr,p);
            if(owned)g_object_unref(p);
            u->text_cache=saved;
            cairo_destroy(cr);cairo_surface_flush(surfaces[fresh]);
        }
        assert(dims[0][0]==dims[1][0] && dims[0][1]==dims[1][1]);
        assert(!memcmp(cairo_image_surface_get_data(surfaces[0]),cairo_image_surface_get_data(surfaces[1]),
            (size_t)cairo_image_surface_get_stride(surfaces[0])*220));
        for(int j=0;j<2;++j)cairo_surface_destroy(surfaces[j]);
        cache_bounds(u->text_cache);
    }
    cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,400,100);
    cairo_t *cr=cairo_create(surface);
    ui_release_hidden_caches(u);ui_release_hidden_caches(u);
    for(int pass=0;pass<3;++pass) {
        unsigned long layouts=text_layouts;int fonts=font_measurements;
        for(int title=0;title<2;++title) {
            bool owned;PangoLayout *p=text_render_acquire(u,cr,"warm 日本語",0.96,PANGO_WEIGHT_SEMIBOLD,
                100*PANGO_SCALE,PANGO_ALIGN_LEFT,title,&owned);
            assert(!owned);pango_layout_get_pixel_size(p,NULL,NULL);
        }
        if(pass)assert(text_layouts==layouts && font_measurements==fonts);
    }
    double w,h;
    for(int pass=0;pass<3;++pass) {
        unsigned long sizes=text_sizes;int fonts=font_measurements;
        for(int i=0;i<3;++i) {
            const char *text=i==0?"Toolbar one":i==1?"Toolbar two":"Toolbar three";
            measure_text_size(u,text,0.92,PANGO_WEIGHT_BOLD,&w,&h);
            assert(w>0 && h>0 && !strcmp(pango_layout_get_text(u->measure_pl),text));
            assert(pango_layout_get_width(u->measure_pl)==-1);
            assert(pango_layout_get_single_paragraph_mode(u->measure_pl));
        }
        if(pass)assert(text_sizes==sizes && font_measurements==fonts);
    }
    /* External search-layout mutation and context changes must restore state. */
    pango_layout_set_text(u->measure_pl,"mutated",-1);pango_layout_set_width(u->measure_pl,1);
    pango_layout_set_single_paragraph_mode(u->measure_pl,FALSE);
    measure_text_size(u,"Toolbar one",0.92,PANGO_WEIGHT_BOLD,&w,&h);
    assert(!strcmp(pango_layout_get_text(u->measure_pl),"Toolbar one") && pango_layout_get_width(u->measure_pl)==-1);
    unsigned long sizes=text_sizes;
    pango_cairo_context_set_resolution(pango_layout_get_context(u->measure_pl),120);
    measure_text_size(u,"Toolbar one",0.92,PANGO_WEIGHT_BOLD,&w,&h);assert(text_sizes>sizes);
    double old_w=w;cfg.font_size=30;measure_text_size(u,"Toolbar one",0.92,PANGO_WEIGHT_BOLD,&w,&h);assert(w>old_w);
    cfg.font_size=13;
    /* Changing text for the same media ID, and previewing/cancelling size and
     * application scale, must agree with a wholly uncached frame. */
    for(size_t s=0;s<5;++s) {
        cfg.scale=scales[s];cfg.font_size=s%2?20:13;
        free(u->list.items[0].title);u->list.items[0].title=tt_strdup(s%2?"Updated title 日本語":"Original title é");
        cairo_surface_t *frames[2];
        for(int fresh=0;fresh<2;++fresh) {
            frames[fresh]=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,u->win_w,u->win_h);
            cairo_t *frame=cairo_create(frames[fresh]);TextCache *saved=u->text_cache;
            if(fresh)u->text_cache=NULL;
            ui_on_render(u,frame,u->win_w,u->win_h);u->text_cache=saved;cairo_destroy(frame);
            cairo_surface_flush(frames[fresh]);
        }
        assert(!memcmp(cairo_image_surface_get_data(frames[0]),cairo_image_surface_get_data(frames[1]),
            (size_t)cairo_image_surface_get_stride(frames[0])*u->win_h));
        for(int j=0;j<2;++j)cairo_surface_destroy(frames[j]);
    }
    cfg.scale=1;cfg.font_size=13;
    char *source=tt_strdup("owned source");bool owned;
    PangoLayout *p=text_render_acquire(u,cr,source,1,PANGO_WEIGHT_NORMAL,10000,PANGO_ALIGN_LEFT,false,&owned);
    assert(!owned);source[0]='X';free(source);assert(!strcmp(pango_layout_get_text(p),"owned source"));
    size_t before=u->text_cache->measure_bytes;
    fail_text_copy=true;measure_text_size(u,"copy failure",1,PANGO_WEIGHT_NORMAL,&w,&h);fail_text_copy=false;
    assert(w>0 && u->text_cache->measure_bytes==before);
    char large[5000];memset(large,'x',sizeof(large)-1);large[sizeof(large)-1]=0;
    before=u->text_cache->render_bytes;
    p=text_render_acquire(u,cr,large,1,PANGO_WEIGHT_NORMAL,10000,PANGO_ALIGN_LEFT,false,&owned);
    assert(owned && u->text_cache->render_bytes==before);g_object_unref(p);
    before=u->text_cache->measure_bytes;measure_text_size(u,large,1,PANGO_WEIGHT_NORMAL,&w,&h);
    assert(u->text_cache->measure_bytes==before);
    /* Pressure both byte and entry limits, then verify a recently touched
     * entry survives while old entries are rebuilt. */
    for(int i=0;i<300;++i) {
        memset(large,'a'+i%20,3500);snprintf(large,32,"entry-%d",i);large[strlen(large)]=' ';large[3500]=0;
        p=text_render_acquire(u,cr,large,1,PANGO_WEIGHT_NORMAL,10000,PANGO_ALIGN_LEFT,false,&owned);assert(!owned);
        large[900]=0;measure_text_size(u,large,1,PANGO_WEIGHT_NORMAL,&w,&h);cache_bounds(u->text_cache);
    }
    text_cache_clear(u->text_cache);
    for(int i=0;i<129;++i) {
        char key[32];snprintf(key,sizeof(key),"LRU-%d",i);
        p=text_render_acquire(u,cr,key,1,PANGO_WEIGHT_NORMAL,10000,PANGO_ALIGN_LEFT,false,&owned);
        if(i==127) {
            p=text_render_acquire(u,cr,"LRU-0",1,PANGO_WEIGHT_NORMAL,10000,PANGO_ALIGN_LEFT,false,&owned);
            assert(!strcmp(pango_layout_get_text(p),"LRU-0"));
        }
    }
    unsigned long layouts=text_layouts;
    text_render_acquire(u,cr,"LRU-0",1,PANGO_WEIGHT_NORMAL,10000,PANGO_ALIGN_LEFT,false,&owned);
    assert(text_layouts==layouts);
    text_render_acquire(u,cr,"LRU-1",1,PANGO_WEIGHT_NORMAL,10000,PANGO_ALIGN_LEFT,false,&owned);
    assert(text_layouts==layouts+1);
    ui_reload_font(u);assert(!u->text_cache->render_bytes && !u->text_cache->measure_bytes);
    measure_text_size(u,NULL,1,PANGO_WEIGHT_NORMAL,&w,&h);assert(w==0 && h==0);
    measure_text_size(u,"",1,PANGO_WEIGHT_NORMAL,NULL,NULL);
    cairo_destroy(cr);cairo_surface_destroy(surface);ui_destroy(u);config_free(&cfg);
    config_init_defaults(&cfg);fail_text_cache=true;
    u=ui_create(&cfg,NULL,NULL,NULL,NULL,NULL,NULL);fail_text_cache=false;
    assert(u && !u->text_cache);ux_render(u);ui_destroy(u);config_free(&cfg);
}

static double bench_now(void) {
    struct timespec t;assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);
    return t.tv_sec*1e3+t.tv_nsec/1e6;
}
static int bench_compare(const void *a,const void *b) {
    double x=*(const double *)a,y=*(const double *)b;return (x>y)-(x<y);
}
static void bench_text(bool uncached) {
    const int views[][2]={{640,480},{1366,900}};
    const char *names[]={"cold","fixed","hover","pointer","warm-scroll","new-scroll"};
    for(size_t v=0;v<2;++v)for(int hi=0;hi<2;++hi) {
        TuiTubeConfig cfg;UiState *u=review_ui(&cfg);cfg.show_extra_metadata=true;
        if(uncached) {text_cache_clear(u->text_cache);free(u->text_cache);u->text_cache=NULL;}
        media_list_free(&u->list);media_list_init(&u->list);
        for(int i=0;i<1000;++i) {
            char id[32],title[256],author[64],age[64];
            snprintf(id,sizeof(id),"bench-%d",i);
            snprintf(title,sizeof(title),"Video %d: multilingual 日本語 العربية é — a wrapped title with enough words to ellipsize",i);
            snprintf(author,sizeof(author),"Channel %d",i);
            snprintf(age,sizeof(age),"%d days ago",i+1);
            MediaItem item={.title=title,.author=author,.kind=ITEM_VIDEO,
                .published_text=age,.view_count_text="42 views",.duration_text="12:34",.watched=i%3==0};
            snprintf(item.id,sizeof(item.id),"%s",id);
            assert(media_list_append_copy(&u->list,&item));
        }
        StrBuf description;sb_init(&description);
        for(int i=0;i<60;++i)sb_append(&description,"A long selected description with https://example.org/detail and multilingual 日本語 text.\n");
        free(u->detail_item.description);u->detail_item.description=sb_take(&description);
        u->selected_idx=0;ui_set_now_playing(u,1,u->list.items[0].id,"Bench");
        ui_on_resize(u,views[v][0],views[v][1]);double outer=hi?1.5:1;
        cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,(int)(u->win_w*outer),(int)(u->win_h*outer));
        for(int mode=0;mode<6;++mode) {
            double samples[200];unsigned long checksum=0;
            size_t peak_render=0,peak_measure=0,peak_entries=0;
            u->list_scroll_y=0;
            /* Warm identical fixtures before resetting counters. Cold includes cache release. */
            for(int warm=0;warm<2;++warm) {
                cairo_t *cr=cairo_create(surface);cairo_scale(cr,outer,outer);
                ui_on_render(u,cr,u->win_w,u->win_h);cairo_destroy(cr);
            }
            text_layouts=text_sets=text_sizes=text_fonts=0;font_measurements=0;
            for(int i=0;i<200;++i) {
                if(mode==0)ui_release_hidden_caches(u);
                double start=bench_now();
                if(mode==2)u->hover_idx=i%2;
                if(mode==3)ui_on_pointer_motion(u,20+(i%2),u->last_layout.list_area.y+20);
                if(mode==4)u->list_scroll_y=(i%2)*4;
                if(mode==5)u->list_scroll_y=i*row_height(u);
                if(mode!=3) {
                    cairo_t *cr=cairo_create(surface);cairo_scale(cr,outer,outer);
                    ui_on_render(u,cr,u->win_w,u->win_h);
                    assert(cairo_status(cr)==CAIRO_STATUS_SUCCESS);cairo_destroy(cr);
                }
                samples[i]=bench_now()-start;
                if(u->text_cache) {
                    cache_bounds(u->text_cache);
                    size_t entries=0;
                    for(size_t e=0;e<TEXT_RENDER_CAP;++e)entries+=u->text_cache->render[e].layout!=NULL;
                    if(entries>peak_entries)peak_entries=entries;
                    if(u->text_cache->render_bytes>peak_render)peak_render=u->text_cache->render_bytes;
                    if(u->text_cache->measure_bytes>peak_measure)peak_measure=u->text_cache->measure_bytes;
                }
                cairo_surface_flush(surface);
                unsigned char *pixels=cairo_image_surface_get_data(surface);
                size_t n=(size_t)cairo_image_surface_get_stride(surface)*cairo_image_surface_get_height(surface);
                for(size_t p=0;p<n;p+=4093)checksum=checksum*33+pixels[p];
            }
            qsort(samples,200,sizeof(*samples),bench_compare);
            printf("text-bench %dx%d outer=%.2f %s median=%.4f p95=%.4f ms layouts=%lu desc=%d text=%lu font=%lu size=%lu checksum=%lu entries=%zu render-bytes=%zu measure-bytes=%zu\n",
                u->win_w,u->win_h,outer,names[mode],samples[100],samples[189],text_layouts,font_measurements,text_sets,text_fonts,text_sizes,checksum,peak_entries,peak_render,peak_measure);
        }
        cairo_surface_destroy(surface);ui_destroy(u);config_free(&cfg);
    }
}

int main(int argc,char **argv) {
    if(argc==2 && (!strcmp(argv[1],"--bench-text") || !strcmp(argv[1],"--bench-text-uncached"))) {
        bench_text(!strcmp(argv[1],"--bench-text-uncached"));pango_cairo_font_map_set_default(NULL);FcFini();return 0;
    }
    assert(argc==1);
    test_text_cache();
    test_settings_geometry_and_activation();
    test_list_pointer_axis();
    test_row_preferences();
    test_playing_navigation();
    test_playing_state();
    test_clear_indicator();test_results_indicator();test_hint_ownership();test_hint_bindings();
    test_typing_measurements();test_traversal_composition();test_region_composition();test_disabled_focus();
    test_menu_identity();test_go_composition();
    test_channel_hide(); test_channel_controls(); test_channel_drafts(); test_channel_scroll();
    test_suspended_links();test_link_visibility();test_menu_consumption();test_modal_geometry();
    test_sponsorblock_help();test_regions();test_play_next_menu();test_grouped_settings_geometry();test_toolbar_navigation();
    test_handle_draft(); test_channel_actions(); test_channel_traversal();
    reset_hooks();test_empty_channel_escape();
    reset_hooks();test_keyboard_controls();
    reset_hooks();test_settings_overlay_controls();
    reset_hooks();test_filter_restore();
    reset_hooks();test_selection_helpers();
    reset_hooks();test_settings_mocha();
    reset_hooks();test_settings_resize();
    reset_hooks();test_settings_pending_preferences();
    reset_hooks();test_input_overlay();
    reset_hooks();test_history_menus();
    test_font_reload_contract();
    pango_cairo_font_map_set_default(NULL);FcFini();return 0;
}

char *mpv_get_property_string(mpv_handle *m,const char *n) {(void)m;(void)n;return NULL;}
void mpv_free(void *p) {free(p);}
