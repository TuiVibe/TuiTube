#include "model.h"
#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <glib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

void media_item_free_fields(MediaItem *it) {
    if (!it) return;
    free(it->title);
    free(it->original_title);
    free(it->original_description);
    free(it->author);
    free(it->author_id);
    free(it->author_thumbnail_url);
    free(it->duration_text);
    free(it->view_count_text);
    free(it->published_text);
    free(it->description);
    free(it->thumbnail_url);
    memset(it, 0, sizeof(*it));
}

bool media_item_copy(MediaItem *dst, const MediaItem *src) {
    if (!dst || !src || dst == src) return false;
    memset(dst, 0, sizeof(*dst));
    dst->kind = src->kind;
    snprintf(dst->id, sizeof(dst->id), "%s", src->id);
    dst->title = src->title ? tt_strdup(src->title) : NULL;
    if (src->title && !dst->title) goto fail;
    dst->original_title = src->original_title ? tt_strdup(src->original_title) : NULL;
    if (src->original_title && !dst->original_title) goto fail;
    dst->original_description = src->original_description ? tt_strdup(src->original_description) : NULL;
    if (src->original_description && !dst->original_description) goto fail;
    dst->author = src->author ? tt_strdup(src->author) : NULL;
    if (src->author && !dst->author) goto fail;
    dst->author_id = src->author_id ? tt_strdup(src->author_id) : NULL;
    if (src->author_id && !dst->author_id) goto fail;
    dst->author_thumbnail_url = src->author_thumbnail_url ? tt_strdup(src->author_thumbnail_url) : NULL;
    if (src->author_thumbnail_url && !dst->author_thumbnail_url) goto fail;
    dst->duration_text = src->duration_text ? tt_strdup(src->duration_text) : NULL;
    if (src->duration_text && !dst->duration_text) goto fail;
    dst->view_count_text = src->view_count_text ? tt_strdup(src->view_count_text) : NULL;
    if (src->view_count_text && !dst->view_count_text) goto fail;
    dst->published_text = src->published_text ? tt_strdup(src->published_text) : NULL;
    if (src->published_text && !dst->published_text) goto fail;
    dst->description = src->description ? tt_strdup(src->description) : NULL;
    if (src->description && !dst->description) goto fail;
    dst->thumbnail_url = src->thumbnail_url ? tt_strdup(src->thumbnail_url) : NULL;
    if (src->thumbnail_url && !dst->thumbnail_url) goto fail;
    dst->published_epoch = src->published_epoch;
    dst->is_live = src->is_live;
    dst->is_members_only = src->is_members_only;
    dst->is_short = src->is_short;
    dst->watched = src->watched;
    dst->details_loaded = src->details_loaded;
    return true;
fail:
    media_item_free_fields(dst);
    return false;
}

const char *media_item_display_title_for(const MediaItem *it, bool use_original) {
    if (it && use_original && it->original_title && it->original_title[0]) {
        return it->original_title;
    }
    return it ? it->title : NULL;
}

const char *media_item_display_title(const MediaItem *it) {
    return media_item_display_title_for(it, true);
}

const char *media_item_display_description_for(const MediaItem *it, bool use_original) {
    if (it && use_original && it->original_description && it->original_description[0]) {
        return it->original_description;
    }
    return it ? it->description : NULL;
}

const char *media_item_display_description(const MediaItem *it) {
    return media_item_display_description_for(it, true);
}

bool media_item_has_description_for(const MediaItem *it, bool use_original) {
    const char *desc = media_item_display_description_for(it, use_original);
    return desc && desc[0];
}

const char *media_item_row_freshness_text(const MediaItem *it) {
    if (!it || it->kind != ITEM_VIDEO || !it->published_text || !it->published_text[0]) {
        return NULL;
    }
    const char *p = it->published_text;
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p == '\0') return NULL;
    for (const char *q = p; q[0] && q[1] && q[2] && q[3]; q++) {
        if (isdigit((unsigned char)q[0]) &&
            isdigit((unsigned char)q[1]) &&
            isdigit((unsigned char)q[2]) &&
            isdigit((unsigned char)q[3])) {
            return NULL;
        }
    }
    return it->published_text;
}

bool media_item_set_original_title(MediaItem *it, const char *title) {
    if (!it || !title || !title[0]) return false;
    if (it->original_title && it->original_title[0]) return false;
    free(it->original_title);
    it->original_title = tt_strdup(title);
    return it->original_title != NULL;
}

static bool is_nonblank_str(const char *s) {
    if (!s) return false;
    while (*s && isspace((unsigned char)*s)) s++;
    return *s != '\0';
}

static void replace_if_nonempty(char **dst, const char *src) {
    if (src && src[0]) {
        free(*dst);
        *dst = tt_strdup(src);
    }
}

static void set_if_empty(char **dst, const char *src) {
    if ((!(*dst) || !(*dst)[0]) && src && src[0]) {
        free(*dst);
        *dst = tt_strdup(src);
    }
}

static void sync_nonempty_pair(char **a, char **b) {
    set_if_empty(a, *b);
    set_if_empty(b, *a);
}

static void merge_media_details_internal(MediaItem *dst, const MediaItem *src,
                                         bool preserve_nonblank_published) {
    if (!dst || !src) return;
    replace_if_nonempty(&dst->title, src->title);
    replace_if_nonempty(&dst->original_title, src->original_title);
    replace_if_nonempty(&dst->original_description, src->original_description);
    replace_if_nonempty(&dst->author, src->author);
    replace_if_nonempty(&dst->author_id, src->author_id);
    set_if_empty(&dst->author_thumbnail_url, src->author_thumbnail_url);
    replace_if_nonempty(&dst->view_count_text, src->view_count_text);
    if (!preserve_nonblank_published || !is_nonblank_str(dst->published_text)) {
        replace_if_nonempty(&dst->published_text, src->published_text);
    }
    replace_if_nonempty(&dst->description, src->description);
    set_if_empty(&dst->duration_text, src->duration_text);
    set_if_empty(&dst->thumbnail_url, src->thumbnail_url);
    dst->is_live = dst->is_live || src->is_live;
    dst->is_members_only = dst->is_members_only || src->is_members_only;
    dst->is_short = dst->is_short || src->is_short;
    dst->details_loaded = dst->details_loaded || src->details_loaded;
}

void media_item_merge_details(MediaItem *dst, const MediaItem *src) {
    merge_media_details_internal(dst, src, false);
}

bool media_item_apply_detail_merge(MediaItem *selected, MediaItem *detail_item,
                                   bool has_detail_item, const MediaItem *detail) {
    if (!detail_item || !detail) return has_detail_item;
    if (selected) {
        merge_media_details_internal(selected, detail, true);
    }
    if (!has_detail_item || strcmp(detail_item->id, detail->id) != 0) {
        media_item_free_fields(detail_item);
        if (!media_item_copy(detail_item, selected ? selected : detail)) return false;
        if (selected) {
            replace_if_nonempty(&detail_item->published_text, detail->published_text);
        }
    } else {
        media_item_merge_details(detail_item, detail);
    }
    detail_item->details_loaded = true;
    if (selected) {
        sync_nonempty_pair(&selected->original_title, &detail_item->original_title);
        sync_nonempty_pair(&selected->original_description, &detail_item->original_description);
    }
    return true;
}

void media_list_init(MediaList *list) {
    memset(list, 0, sizeof(*list));
}

void media_list_clear(MediaList *list) {
    if (!list) return;
    for (size_t i = 0; i < list->count; i++) {
        media_item_free_fields(&list->items[i]);
    }
    list->count = 0;
    free(list->heading);
    free(list->continuation_token);
    free(list->source_id);
    list->heading = NULL;
    list->continuation_token = NULL;
    list->source_id = NULL;
}

void media_list_free(MediaList *list) {
    if (!list) return;
    media_list_clear(list);
    free(list->items);
    list->items = NULL;
    list->cap = 0;
}

bool media_list_append_move(MediaList *list, MediaItem *item) {
    if (!list || !item) return false;
    if (list->count == list->cap) {
        size_t new_cap = list->cap ? list->cap * 2 : 32;
        MediaItem *arr = realloc(list->items, new_cap * sizeof(MediaItem));
        if (!arr) return false;
        list->items = arr;
        list->cap = new_cap;
    }
    list->items[list->count++] = *item;
    memset(item, 0, sizeof(*item));
    return true;
}

bool media_list_append_copy(MediaList *list, const MediaItem *item) {
    MediaItem copy;
    if (!media_item_copy(&copy, item)) return false;
    if (!media_list_append_move(list, &copy)) {
        media_item_free_fields(&copy);
        return false;
    }
    return true;
}

void media_list_filter_members_only(MediaList *list) {
    if (!list || list->count == 0) return;
    size_t write_idx = 0;
    for (size_t i = 0; i < list->count; i++) {
        if (list->items[i].is_members_only) {
            media_item_free_fields(&list->items[i]);
        } else {
            if (write_idx != i) {
                list->items[write_idx] = list->items[i];
                memset(&list->items[i], 0, sizeof(MediaItem));
            }
            write_idx++;
        }
    }
    list->count = write_idx;
}

void media_list_filter_shorts(MediaList *list) {
    if (!list || list->count == 0) return;
    size_t write_idx = 0;
    for (size_t i = 0; i < list->count; i++) {
        if (list->items[i].is_short) {
            media_item_free_fields(&list->items[i]);
        } else {
            if (write_idx != i) {
                list->items[write_idx] = list->items[i];
                memset(&list->items[i], 0, sizeof(MediaItem));
            }
            write_idx++;
        }
    }
    list->count = write_idx;
}

static void fav_item_free_fields(FavoriteItem *it) {
    if (!it) return;
    free(it->title);
    free(it->thumbnail_url);
    free(it->extra_info);
    memset(it, 0, sizeof(*it));
}

void favlist_init(FavoriteList *fl) {
    memset(fl, 0, sizeof(*fl));
}

void favlist_free(FavoriteList *fl) {
    if (!fl) return;
    for (size_t i = 0; i < fl->count; i++) {
        fav_item_free_fields(&fl->items[i]);
    }
    free(fl->items);
    memset(fl, 0, sizeof(*fl));
}

static const char *kind_to_str(ItemKind k) {
    switch (k) {
        case ITEM_CHANNEL: return "channel";
        case ITEM_PLAYLIST: return "playlist";
        default: return "video";
    }
}

static ItemKind str_to_fav_kind(const char *s, const char *id) {
    if (s && tt_strcasecmp(s, "playlist") == 0) return ITEM_PLAYLIST;
    if (s && tt_strcasecmp(s, "channel") == 0) return ITEM_CHANNEL;
    if (id && strncmp(id, "UC", 2) != 0) return ITEM_PLAYLIST;
    return ITEM_CHANNEL;
}

bool favlist_load(FavoriteList *fl, const char *path) {
    if (!fl) return false;
    FavoriteList staged = {0};
    if (!path) { favlist_free(fl); return true; }
    errno = 0;
#ifdef _WIN32
    wchar_t *wide_path = tt_utf8_to_wide(path);
    if (!wide_path) return false;
    FILE *probe = _wfopen(wide_path, L"rb");
    free(wide_path);
#else
    FILE *probe = fopen(path, "rb");
#endif
    if (!probe) {
        if (errno != ENOENT) return false;
        favlist_free(fl);
        return true;
    }
    if (fclose(probe) != 0) return false;

    size_t len = 0;
    char *raw = tt_read_file(path, &len);
    if (!raw) return false;

    yyjson_read_flag flags = YYJSON_READ_ALLOW_TRAILING_COMMAS | YYJSON_READ_ALLOW_COMMENTS;
    yyjson_doc *doc = yyjson_read_opts(raw, len, flags, NULL, NULL);
    free(raw);
    if (!doc) return false;

    yyjson_val *root = yyjson_doc_get_root(doc);
    if (!root || !yyjson_is_arr(root)) {
        yyjson_doc_free(doc);
        return false;
    }

    size_t idx, max;
    yyjson_val *elem;
    yyjson_arr_foreach(root, idx, max, elem) {
        if (!elem || yyjson_is_null(elem) || !yyjson_is_obj(elem)) continue;
        yyjson_val *vid = yyjson_obj_get(elem, "id");
        if (!vid || !yyjson_is_str(vid)) continue;
        const char *id = yyjson_get_str(vid);
        if (!id || !id[0]) continue;

        yyjson_val *vk = yyjson_obj_get(elem, "kind");
        yyjson_val *vt = yyjson_obj_get(elem, "title");
        yyjson_val *vu = yyjson_obj_get(elem, "thumbnail_url");
        yyjson_val *ve = yyjson_obj_get(elem, "extra_info");

        FavoriteItem fi = {0};
        fi.kind = str_to_fav_kind(vk && yyjson_is_str(vk) ? yyjson_get_str(vk) : NULL, id);
        snprintf(fi.id, sizeof(fi.id), "%s", id);
        fi.title = (char *)((vt && yyjson_is_str(vt)) ? yyjson_get_str(vt) : id);
        fi.thumbnail_url = (vu && yyjson_is_str(vu)) ? (char *)yyjson_get_str(vu) : NULL;
        fi.extra_info = (ve && yyjson_is_str(ve)) ? (char *)yyjson_get_str(ve) : NULL;

        if (!favlist_add(&staged, &fi)) {
            favlist_free(&staged);
            yyjson_doc_free(doc);
            return false;
        }
    }

    yyjson_doc_free(doc);
    favlist_free(fl);
    *fl = staged;
    return true;
}

bool favlist_save(const FavoriteList *fl, const char *path) {
    if (!fl || !path) return false;
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return false;
    yyjson_mut_val *arr = yyjson_mut_arr(doc);
    if (!arr) { yyjson_mut_doc_free(doc); return false; }
    yyjson_mut_doc_set_root(doc, arr);

    for (size_t i = 0; i < fl->count; i++) {
        const FavoriteItem *it = &fl->items[i];
        yyjson_mut_val *obj = yyjson_mut_obj(doc);
        if (!obj ||
            !yyjson_mut_obj_add_str(doc, obj, "kind", kind_to_str(it->kind)) ||
            !yyjson_mut_obj_add_str(doc, obj, "id", it->id) ||
            !yyjson_mut_obj_add_str(doc, obj, "title", it->title ? it->title : "") ||
            (it->thumbnail_url && !yyjson_mut_obj_add_str(doc, obj, "thumbnail_url", it->thumbnail_url)) ||
            (it->extra_info && !yyjson_mut_obj_add_str(doc, obj, "extra_info", it->extra_info)) ||
            !yyjson_mut_arr_append(arr, obj)) {
            yyjson_mut_doc_free(doc);
            return false;
        }
    }

    size_t out_len = 0;
    char *json = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, &out_len);
    yyjson_mut_doc_free(doc);
    if (!json) return false;

    bool ok = tt_write_file_atomic(path, json, out_len);
    free(json);
    return ok;
}

bool favlist_contains(const FavoriteList *fl, const char *id) {
    if (!fl || !id || !id[0]) return false;
    for (size_t i = 0; i < fl->count; i++) {
        if (strcmp(fl->items[i].id, id) == 0) return true;
    }
    return false;
}

bool favlist_add(FavoriteList *fl, const FavoriteItem *item) {
    if (!fl || !item || !item->id[0]) return false;
    size_t index = fl->count;
    for (size_t i = 0; i < fl->count; i++) {
        if (strcmp(fl->items[i].id, item->id) == 0) { index = i; break; }
    }
    bool existing = index < fl->count;
    FavoriteItem copy = {0};
    copy.kind = existing ? fl->items[index].kind :
        (item->kind == ITEM_PLAYLIST ? ITEM_PLAYLIST : ITEM_CHANNEL);
    snprintf(copy.id, sizeof(copy.id), "%s", item->id);
    const char *title = existing && (!item->title || !item->title[0]) ?
        fl->items[index].title : item->title;
    const char *thumb = existing && (!item->thumbnail_url || !item->thumbnail_url[0]) ?
        fl->items[index].thumbnail_url : item->thumbnail_url;
    const char *extra = existing && (!item->extra_info || !item->extra_info[0]) ?
        fl->items[index].extra_info : item->extra_info;
    if (!existing && !title) title = item->id;
    copy.title = tt_strdup(title);
    copy.thumbnail_url = tt_strdup(thumb);
    copy.extra_info = tt_strdup(extra);
    if ((title && !copy.title) || (thumb && !copy.thumbnail_url) ||
        (extra && !copy.extra_info)) {
        fav_item_free_fields(&copy);
        return false;
    }
    if (!existing && fl->count == fl->cap) {
        size_t new_cap = fl->cap ? fl->cap * 2 : 16;
        if (new_cap < fl->cap || new_cap > SIZE_MAX / sizeof(FavoriteItem)) {
            fav_item_free_fields(&copy);
            return false;
        }
        FavoriteItem *arr = realloc(fl->items, new_cap * sizeof(FavoriteItem));
        if (!arr) { fav_item_free_fields(&copy); return false; }
        fl->items = arr;
        fl->cap = new_cap;
    }
    if (existing) fav_item_free_fields(&fl->items[index]);
    else fl->count++;
    fl->items[index] = copy;
    return true;
}

bool favlist_remove(FavoriteList *fl, const char *id) {
    if (!fl || !id || !id[0]) return false;
    for (size_t i = 0; i < fl->count; i++) {
        if (strcmp(fl->items[i].id, id) == 0) {
            fav_item_free_fields(&fl->items[i]);
            if (i + 1 < fl->count) {
                memmove(&fl->items[i], &fl->items[i + 1],
                        (fl->count - i - 1) * sizeof(FavoriteItem));
            }
            fl->count--;
            return true;
        }
    }
    return false;
}

static void history_entry_free_fields(HistoryEntry *e) {
    if (!e) return;
    free(e->title);
    free(e->original_title);
    free(e->author);
    free(e->author_id);
    free(e->duration_text);
    free(e->thumbnail_url);
    memset(e, 0, sizeof(*e));
}

void history_init(HistoryList *hl) {
    memset(hl, 0, sizeof(*hl));
}

void history_free(HistoryList *hl) {
    if (!hl) return;
    for (size_t i = 0; i < hl->count; i++) {
        history_entry_free_fields(&hl->items[i]);
    }
    free(hl->items);
    memset(hl, 0, sizeof(*hl));
}

static char *history_search_key(const char *text) {
    char *folded = g_utf8_casefold(text ? text : "", -1);
    char *key = g_utf8_normalize(folded, -1, G_NORMALIZE_DEFAULT_COMPOSE);
    g_free(folded);
    return key;
}

static bool history_field_matches(const char *field, const char *needle) {
    if (!field || !field[0]) return false;
    char *key = history_search_key(field);
    bool matches = key && strstr(key, needle);
    g_free(key);
    return matches;
}

void history_build_media_list(const HistoryList *history, const char *query,
                              bool original_titles, MediaList *out) {
    char *needle = history_search_key(query);
    if (!needle) return;
    g_strstrip(needle);
    for (size_t i = 0; i < history->count; i++) {
        const HistoryEntry *entry = &history->items[i];
        if (needle[0] && !history_field_matches(entry->title, needle) &&
            !history_field_matches(entry->original_title, needle) &&
            !history_field_matches(entry->author, needle)) continue;

        MediaItem item = {
            .kind = ITEM_VIDEO, .title = entry->title,
            .original_title = original_titles ? entry->original_title : NULL,
            .author = entry->author, .author_id = entry->author_id,
            .duration_text = entry->duration_text, .thumbnail_url = entry->thumbnail_url,
            .watched = true
        };
        snprintf(item.id, sizeof(item.id), "%s", entry->video_id);
        if (!media_list_append_copy(out, &item)) break;
    }
    g_free(needle);
}

bool history_contains(const HistoryList *hl, const char *video_id) {
    if (!hl || !video_id || !video_id[0]) return false;
    for (size_t i = 0; i < hl->count; i++) {
        if (strcmp(hl->items[i].video_id, video_id) == 0) return true;
    }
    return false;
}

bool history_remove(HistoryList *history, const char *video_id) {
    if (!history || !video_id || !video_id[0]) return false;
    for (size_t i = 0; i < history->count; i++) {
        if (strcmp(history->items[i].video_id, video_id) != 0) continue;
        history_entry_free_fields(&history->items[i]);
        if (i + 1 < history->count) {
            memmove(&history->items[i], &history->items[i + 1],
                    (history->count - i - 1) * sizeof(HistoryEntry));
        }
        history->count--;
        memset(&history->items[history->count], 0, sizeof(HistoryEntry));
        return true;
    }
    return false;
}

void nav_entry_free_fields(NavEntry *e) {
    if (!e) return;
    media_list_free(&e->list);
    free(e->query);
    free(e->browse_id);
    free(e->browse_params);
    free(e->next_video_id);
    free(e->heading);
    memset(e, 0, sizeof(*e));
}

void nav_stack_init(NavStack *ns) {
    if (!ns) return;
    memset(ns, 0, sizeof(*ns));
}

void nav_stack_clear(NavStack *ns) {
    if (!ns) return;
    for (size_t i = 0; i < ns->count; i++) {
        nav_entry_free_fields(&ns->entries[i]);
    }
    ns->count = 0;
    ns->bytes = 0;
}

void nav_stack_free(NavStack *ns) {
    nav_stack_clear(ns);
}

bool nav_stack_can_pop(const NavStack *ns) {
    return ns && ns->count > 0;
}

/* Count the capacity allocated by snapshot copying, not the source capacity. */
static bool nav_snapshot_bytes(const NavEntry *e, size_t *out) {
    size_t cap = e->list.count ? 32 : 0;
    while (cap < e->list.count) {
        if (cap > SIZE_MAX / 2) return false;
        cap *= 2;
    }
    if (cap > SIZE_MAX / sizeof(MediaItem)) return false;
    size_t bytes = cap * sizeof(MediaItem);
#define COUNT_STRING(s) do { if (s) { size_t n = strlen(s); \
    if (n == SIZE_MAX || bytes > SIZE_MAX - n - 1) return false; \
    bytes += n + 1; } } while (0)
    for (size_t i = 0; i < e->list.count; i++) {
        const MediaItem *it = &e->list.items[i];
        COUNT_STRING(it->title);
        COUNT_STRING(it->original_title);
        COUNT_STRING(it->original_description);
        COUNT_STRING(it->author);
        COUNT_STRING(it->author_id);
        COUNT_STRING(it->author_thumbnail_url);
        COUNT_STRING(it->duration_text);
        COUNT_STRING(it->view_count_text);
        COUNT_STRING(it->published_text);
        COUNT_STRING(it->description);
        COUNT_STRING(it->thumbnail_url);
    }
    COUNT_STRING(e->list.heading);
    COUNT_STRING(e->list.continuation_token);
    COUNT_STRING(e->list.source_id);
    COUNT_STRING(e->query);
    COUNT_STRING(e->browse_id);
    COUNT_STRING(e->browse_params);
    COUNT_STRING(e->next_video_id);
    COUNT_STRING(e->heading);
#undef COUNT_STRING
    *out = bytes;
    return true;
}

bool nav_stack_push(NavStack *ns, const NavEntry *snapshot) {
    if (!ns || !snapshot) return false;

    size_t bytes;
    if (!nav_snapshot_bytes(snapshot, &bytes) || bytes > NAV_STACK_MAX_BYTES) return false;
    NavEntry copy = {0};
    media_list_init(&copy.list);
    for (size_t i = 0; i < snapshot->list.count; i++) {
        if (!media_list_append_copy(&copy.list, &snapshot->list.items[i])) {
            nav_entry_free_fields(&copy);
            return false;
        }
    }
    copy.list.heading = tt_strdup(snapshot->list.heading);
    if (snapshot->list.heading && !copy.list.heading) { nav_entry_free_fields(&copy); return false; }
    copy.list.continuation_token = tt_strdup(snapshot->list.continuation_token);
    if (snapshot->list.continuation_token && !copy.list.continuation_token) { nav_entry_free_fields(&copy); return false; }
    copy.list.source_id = tt_strdup(snapshot->list.source_id);
    if (snapshot->list.source_id && !copy.list.source_id) { nav_entry_free_fields(&copy); return false; }

    copy.selected_idx = snapshot->selected_idx;
    copy.scroll_y = snapshot->scroll_y;
    copy.view_mode = snapshot->view_mode;
    copy.filter_sort = snapshot->filter_sort;
    copy.filter_type = snapshot->filter_type;
    copy.filter_live_only = snapshot->filter_live_only;
    copy.channel_tab = snapshot->channel_tab;
    copy.channel_sort = snapshot->channel_sort;
    copy.query = tt_strdup(snapshot->query);
    if (snapshot->query && !copy.query) { nav_entry_free_fields(&copy); return false; }
    copy.browse_id = tt_strdup(snapshot->browse_id);
    if (snapshot->browse_id && !copy.browse_id) { nav_entry_free_fields(&copy); return false; }
    copy.browse_params = tt_strdup(snapshot->browse_params);
    if (snapshot->browse_params && !copy.browse_params) { nav_entry_free_fields(&copy); return false; }
    copy.next_video_id = tt_strdup(snapshot->next_video_id);
    if (snapshot->next_video_id && !copy.next_video_id) { nav_entry_free_fields(&copy); return false; }
    copy.heading = tt_strdup(snapshot->heading);
    if (snapshot->heading && !copy.heading) { nav_entry_free_fields(&copy); return false; }

    while (ns->count && (ns->count == NAV_STACK_MAX || ns->bytes > NAV_STACK_MAX_BYTES - bytes)) {
        size_t removed = 0;
        nav_snapshot_bytes(&ns->entries[0], &removed);
        ns->bytes -= removed;
        nav_entry_free_fields(&ns->entries[0]);
        ns->count--;
        memmove(&ns->entries[0], &ns->entries[1], ns->count * sizeof(NavEntry));
    }
    ns->entries[ns->count++] = copy;
    ns->bytes += bytes;
    return true;
}

bool nav_stack_pop(NavStack *ns, NavEntry *out) {
    if (!nav_stack_can_pop(ns) || !out) return false;
    size_t bytes = 0;
    nav_snapshot_bytes(&ns->entries[ns->count - 1], &bytes);
    ns->bytes -= bytes;
    *out = ns->entries[--ns->count];
    memset(&ns->entries[ns->count], 0, sizeof(NavEntry));
    return true;
}
