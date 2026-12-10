#define _GNU_SOURCE
#include "regression_support.h"
#include "app.h"
#include "util.h"
#include "wayland.h"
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
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/mpv_plugin.c"
#pragma GCC diagnostic pop
static char clipboard[256];
static int redraws;
static bool clipboard_fail;
static int links_opened, activations;
bool test_tt_open_url(const char *url,char *err,size_t cap) {
    (void)url;(void)err;(void)cap;links_opened++;return true;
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
        ROW_ORIGINAL_TITLES,ROW_ALLOW_HDR,ROW_REUSE_PLAYER,ROW_FEED_AGE,ROW_FEED_LIMIT};
    settings_open(&u);assert(ROW_COUNT==20 && u.settings.pending[ROW_FEED_AGE]==-1);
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
    assert(!cfg.allow_hdr && cfg.reuse_player && cfg.max_feed_videos_per_channel==42 && !strcmp(cfg.max_feed_age,"36 hours"));
    settings_apply(&u,ROW_HIDE_SHORTS,(SettingsValues){.options={[ROW_HIDE_SHORTS]=1}});
    settings_key(&u,0,XKB_KEY_Escape,"",true);assert(u.settings.mode==SETTINGS_CLOSED && !cfg.hide_shorts);
    settings_open(&u);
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
    settings_apply(&u,ROW_ALLOW_HDR,(SettingsValues){.options={[ROW_ALLOW_HDR]=1}});
    settings_activate(&u,ROW_COUNT+1);assert(u.settings.mode==SETTINGS_CONFIRM && !cfg.allow_hdr);
    settings_back(&u);assert(u.settings.pending[ROW_ALLOW_HDR] && !cfg.allow_hdr);
    settings_activate(&u,ROW_COUNT+1);settings_activate(&u,ROW_COUNT+1);
    assert(u.settings.mode==SETTINGS_SAVED && cfg.allow_hdr && cfg.all_codecs);
    assert(!strcmp(cfg.max_feed_age,"36 hours") && !strcmp(cfg.video_format,"bv/b"));
    settings_back(&u);settings_open(&u);assert(u.settings.pending[ROW_ALLOW_HDR]);
    /* Reach every row and footer with keyboard and render focus reveal. */
    cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,640,400);
    cairo_t *cr=cairo_create(surface);
    for(int i=0;i<ROW_COUNT+2;i++) {
        u.settings.focus=i;u.settings.reveal=true;render_settings(&u,cr);
        SettingsLayout l;settings_layout(&u,&l);
        Rect r=i<ROW_COUNT?settings_row_control(&l,l.body.y+i*l.row-u.settings.scroll):i==ROW_COUNT?l.back:l.save;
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
    Rect reset=settings_reset_rect(&l,settings_row_control(&l,l.body.y+ROW_FEED_AGE*l.row-u.settings.scroll));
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
    assert(cfg.original_titles && cfg.reuse_player && !cfg.hide_shorts);
    /* A conflicting external edit leaves pending and live values intact. */
    const char *external="{\"hide_shorts\":true}";assert(tt_write_file_atomic(path,external,strlen(external)));
    settings_activate(&u,ROW_COUNT+1);assert(u.settings.mode==SETTINGS_CONFIRM && cfg.original_titles);
    settings_activate(&u,ROW_COUNT+1);assert(u.settings.mode==SETTINGS_CONFIRM && cfg.original_titles);
    assert(u.settings.pending[ROW_HIDE_SHORTS] && u.settings.pending[ROW_FEED_LIMIT]==100);
    /* Restore the original field baseline; unrelated external additions survive. */
    const char *retry="{\"max_feed_age\":\"36 hours\",\"max_feed_videos_per_channel\":42,\"video_format\":\"bv/b\",\"all_codecs\":true,\"allow_hdr\":true,\"external\":1}";
    assert(tt_write_file_atomic(path,retry,strlen(retry)));
    settings_activate(&u,ROW_COUNT+1);settings_activate(&u,ROW_COUNT+1);
    assert(u.settings.mode==SETTINGS_SAVED);
    assert(cfg.hide_shorts && cfg.feed_hide_shorts && !cfg.hide_members_only && !cfg.original_titles);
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
    assert(loaded.options[ROW_HIDE_SHORTS] && loaded.options[ROW_FEED_HIDE_SHORTS] && loaded.options[ROW_ALLOW_HDR]);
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
    build_ctx_menu(&ui,&ui.detail_item,2,2,true);
    assert(ui.ctx_menu.count==11 && ui.ctx_menu.actions[7]==CTX_ACT_COPY_SELECTION);
    assert(!strcmp(ui.ctx_menu.labels[10],"Copy Description"));
    for(size_t i=1;i<ui.ctx_menu.count;i++)if(ui.ctx_menu.separator_before[i]){
        Rect a=ui.ctx_menu.item_rects[i-1],b=ui.ctx_menu.item_rects[i];
        assert(b.y>a.y+a.h);
    }
    ui.win_w=320;ui.win_h=220;cfg.font_size=28;
    build_ctx_menu(&ui,&ui.detail_item,310,210,true);
    assert(ui.ctx_menu.box.y+ui.ctx_menu.box.h<=220 && ui.ctx_menu.count==11);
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

static void reset_hooks(void) {
    clipboard[0]=0;redraws=0;clipboard_fail=false;links_opened=activations=disabled=callbacks=0;
    uosc_hides=uosc_restores=0;uosc_unavailable=uosc_controls_hidden=overlay_input_enabled=false;
}
int main(void) {
    reset_hooks();test_settings_overlay_controls();
    reset_hooks();test_filter_restore();
    reset_hooks();test_selection_helpers();
    reset_hooks();test_settings_resize();
    reset_hooks();test_settings_pending_preferences();
    reset_hooks();test_input_overlay();
    reset_hooks();test_history_menus();
    pango_cairo_font_map_set_default(NULL);FcFini();return 0;
}

char *mpv_get_property_string(mpv_handle *m,const char *n) {(void)m;(void)n;return NULL;}
void mpv_free(void *p) {free(p);}
