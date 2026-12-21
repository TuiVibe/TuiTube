/* Maintainer tool. Build and run from the repository root; see docs/UPSTREAM_MAINTENANCE.md. */
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include <string.h>
#include <yyjson.h>

#define CLDR_VERSION "48.0.0"
#define CLDR_SHA256 "72fece9f1c86dc2a5e5ae71fdece65f0dc9907ce4371453b3033cb6ed0c2438b"
#define OUTPUT "src/feed_date_patterns.h"

enum { LABEL_CAP = 256, LOCALE_COUNT = 766, VARIABLE = -1, CONFLICT = -1 };
static const char *const units[] = {"second", "minute", "hour", "day", "week", "month", "year"};

static gint compare_strings(gconstpointer a, gconstpointer b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static char *pattern_key(GRegex *space, yyjson_val *value) {
    const char *text = yyjson_get_str(value);
    if (!text || strlen(text) != yyjson_get_len(value)) return NULL;
    g_autofree char *collapsed = g_regex_replace_literal(space, text, -1, 0, " ", 0, NULL);
    if (!collapsed) return NULL;
    char *trimmed = g_strstrip(collapsed);
    if (!*trimmed || strlen(trimmed) >= LABEL_CAP) return NULL;
    char *hole = strstr(trimmed, "{0}");
    if (!hole) {
        if (strpbrk(trimmed, "{}")) return NULL;
        return g_ascii_strdown(trimmed, -1);
    }
    *hole = '\0';
    const char *suffix = hole + 3;
    g_strchomp(trimmed);
    while (*suffix == ' ') suffix++;
    if (!*trimmed && !*suffix) return NULL;
    if (strpbrk(trimmed, "{}") || strpbrk(suffix, "{}")) return NULL;
    g_autofree char *joined = g_strconcat(trimmed, "{0}", suffix, NULL);
    return g_ascii_strdown(joined, -1);
}

static void add_past(GHashTable *past, char *key, unsigned unit, int count) {
    /* Zero counts mean zero seconds, independent of the source field. */
    int meaning = (count ? (int)unit * 4 : 0) + count + 2;
    int previous = GPOINTER_TO_INT(g_hash_table_lookup(past, key));
    g_hash_table_replace(past, key, GINT_TO_POINTER(previous && previous != meaning ? CONFLICT : meaning));
}

static void add_exact(GHashTable *past, GRegex *space, yyjson_val *field, const char *name,
                      unsigned unit, int count, unsigned *skipped) {
    yyjson_val *value = yyjson_obj_get(field, name);
    if (!value) return;
    char *key = pattern_key(space, value);
    if (key && !strstr(key, "{0}")) add_past(past, key, unit, count);
    else {
        g_free(key);
        (*skipped)++;
    }
}

static bool read_patterns(yyjson_val *fields, GRegex *space, GRegex *digit_run,
                          GPtrArray *patterns, unsigned *skipped) {
    g_autoptr(GHashTable) past = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_autoptr(GHashTable) future = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_autoptr(GHashTable) future_shapes = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (unsigned unit = 0; unit < G_N_ELEMENTS(units); unit++) {
        yyjson_val *field = yyjson_obj_get(fields, units[unit]);
        if (unit == 0 || unit == 3) add_exact(past, space, field, "relative-type-0", unit, 0, skipped);
        if (unit == 3 || unit == 4) add_exact(past, space, field, "relative-type--1", unit, 1, skipped);
        size_t i, max;
        yyjson_val *key, *value;
        yyjson_obj_foreach(field, i, max, key, value) {
            const char *name = yyjson_get_str(key);
            if (g_str_has_prefix(name, "relative-type-") &&
                g_ascii_strtoll(name + strlen("relative-type-"), NULL, 10) > 0) {
                char *shape = pattern_key(space, value);
                if (shape) g_hash_table_add(future, shape);
            }
        }
        for (unsigned is_future = 0; is_future <= 1; is_future++) {
            yyjson_val *forms = yyjson_obj_get(field, is_future ? "relativeTime-type-future" :
                                               "relativeTime-type-past");
            if (!yyjson_is_str(yyjson_obj_get(forms, "relativeTimePattern-count-other"))) return false;
            yyjson_obj_foreach(forms, i, max, key, value) {
                const char *name = yyjson_get_str(key);
                const char prefix[] = "relativeTimePattern-count-";
                if (!g_str_has_prefix(name, prefix) || !yyjson_is_str(value)) return false;
                const char *plural = name + sizeof(prefix) - 1;
                const int fixed = !strcmp(plural, "one") ? 1 : !strcmp(plural, "two") ? 2 : 0;
                char *shape = pattern_key(space, value);
                if (!shape) {
                    (*skipped)++;
                } else if (is_future) {
                    g_hash_table_add(future, shape);
                } else if (strstr(shape, "{0}")) {
                    add_past(past, shape, unit, VARIABLE);
                } else if (fixed) {
                    add_past(past, shape, unit, fixed);
                } else {
                    g_free(shape);
                    (*skipped)++;
                }
            }
        }
    }
    GHashTableIter iter;
    gpointer key, value;
    g_hash_table_iter_init(&iter, future);
    while (g_hash_table_iter_next(&iter, &key, NULL)) {
        if (!strstr(key, "{0}") && g_regex_match(digit_run, key, 0, NULL)) {
            g_hash_table_add(future_shapes, g_regex_replace_literal(digit_run, key, -1, 0, "{0}", 0, NULL));
        }
    }
    g_hash_table_iter_init(&iter, past);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        int meaning = GPOINTER_TO_INT(value);
        g_autofree char *numeric = g_regex_replace_literal(digit_run, key, -1, 0, "{0}", 0, NULL);
        if (meaning == CONFLICT || g_hash_table_contains(future, key) ||
            g_hash_table_contains(future, numeric) || g_hash_table_contains(future_shapes, key)) {
            (*skipped)++;
        } else {
            g_ptr_array_add(patterns, g_strdup_printf("%s\t%02d", (const char *)key, meaning));
        }
    }
    g_ptr_array_sort(patterns, compare_strings);
    return true;
}

static bool regular_file(const char *path) {
    struct stat st;
    return g_lstat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool remove_tree(const char *path) {
    struct stat st;
    if (g_lstat(path, &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) return g_unlink(path) == 0;
    GDir *dir = g_dir_open(path, 0, NULL);
    if (!dir) return false;
    bool ok = true;
    const char *name;
    while ((name = g_dir_read_name(dir))) {
        g_autofree char *child = g_build_filename(path, name, NULL);
        if (!remove_tree(child)) ok = false;
    }
    g_dir_close(dir);
    return g_rmdir(path) == 0 && ok;
}

static GString *render(GPtrArray *names, GPtrArray *groups, const char *license, GError **error) {
    g_autoptr(GHashTable) unique = g_hash_table_new(g_str_hash, g_str_equal);
    g_autoptr(GHashTable) group_ids = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_autoptr(GPtrArray) patterns = g_ptr_array_new();
    g_autoptr(GString) pool = g_string_new(NULL);
    g_autoptr(GString) rows = g_string_new(NULL);
    g_autoptr(GString) refs = g_string_new(NULL);
    g_autoptr(GString) ends = g_string_new(NULL);
    g_autoptr(GString) locale_rows = g_string_new(NULL);
    for (guint i = 0; i < groups->len; i++) {
        GPtrArray *group = groups->pdata[i];
        for (guint j = 0; j < group->len; j++) {
            if (g_hash_table_add(unique, group->pdata[j])) g_ptr_array_add(patterns, group->pdata[j]);
        }
    }
    g_ptr_array_sort(patterns, compare_strings);
    unsigned keys = patterns->len, groups_count = 0, ref_count = 0;
    for (guint i = 0; i < patterns->len; i++) {
        const char *pattern = patterns->pdata[i];
        const char *tab = strrchr(pattern, '\t');
        unsigned meaning = (unsigned)g_ascii_strtoull(tab + 1, NULL, 10) - 1;
        if (pool->len > G_MAXUINT16 || i > G_MAXUINT16) goto overflow;
        g_hash_table_replace(unique, (gpointer)pattern, GUINT_TO_POINTER(i + 1));
        g_string_append_printf(rows, "    {%u, %u, %d},\n", (unsigned)pool->len,
                               meaning / 4, (int)(meaning % 4) - 1);
        g_string_append_len(pool, pattern, tab - pattern);
        g_string_append_c(pool, '\0');
    }
    for (guint i = 0; i < names->len; i++) {
        GPtrArray *group = groups->pdata[i];
        g_autoptr(GString) signature = g_string_new(NULL);
        for (guint j = 0; j < group->len; j++) {
            unsigned id = GPOINTER_TO_UINT(g_hash_table_lookup(unique, group->pdata[j]));
            if (!id) goto overflow;
            g_string_append_printf(signature, "%u,", id - 1);
        }
        unsigned group_id = GPOINTER_TO_UINT(g_hash_table_lookup(group_ids, signature->str));
        if (!group_id) {
            if (groups_count > G_MAXUINT16 || group->len > G_MAXUINT16 - ref_count) goto overflow;
            group_id = ++groups_count;
            g_hash_table_insert(group_ids, g_strdup(signature->str), GUINT_TO_POINTER(group_id));
            for (guint j = 0; j < group->len; j++) {
                unsigned id = GPOINTER_TO_UINT(g_hash_table_lookup(unique, group->pdata[j]));
                g_string_append_printf(refs, "%s%u,%s", ref_count % 12 == 0 ? "    " : " ", id - 1,
                                       ref_count % 12 == 11 ? "\n" : "");
                ref_count++;
            }
            g_string_append_printf(ends, "    %u,\n", ref_count);
        }
        if (pool->len > G_MAXUINT16) goto overflow;
        g_string_append_printf(locale_rows, "    {%u, %u},\n", (unsigned)pool->len, group_id - 1);
        g_string_append(pool, names->pdata[i]);
        g_string_append_c(pool, '\0');
    }
    if (pool->len == 0 || pool->len - 1 > G_MAXUINT16 || !ref_count) goto overflow;
    GString *out = g_string_new(
        "/* Generated from Unicode CLDR cldr-dates-full " CLDR_VERSION ". Do not edit.\n"
        " * SHA-256: " CLDR_SHA256 "\n"
        " * Regenerate after compiling the tool: generate_feed_dates --archive \"$CLDR_ARCHIVE\"\n"
        " * See docs/UPSTREAM_MAINTENANCE.md for the maintainer workflow.\n */\n\n/*\n");
    g_string_append(out, license);
    if (!g_str_has_suffix(license, "\n")) g_string_append_c(out, '\n');
    g_string_append(out, "*/\n\n#ifndef TT_FEED_DATE_PATTERNS_H\n#define TT_FEED_DATE_PATTERNS_H\n\n"
        "#include <stdint.h>\n\n"
        "typedef struct { uint16_t key; uint8_t unit; int8_t count; } FeedDatePattern;\n"
        "typedef struct { uint16_t name, group; } FeedDateLocale;\n\n");
    g_string_append_printf(out, "enum { FEED_DATE_LABEL_CAP = %d, FEED_DATE_VARIABLE = %d };\n\n",
                           LABEL_CAP, VARIABLE);
    g_string_append(out, "/* NUL-terminated UTF-8 keys and locale names, addressed by byte offset. */\n"
                         "static const unsigned char feed_date_strings[] = {\n");
    for (gsize i = 0; i < pool->len; i++) {
        g_string_append_printf(out, "%s0x%02x,%s", i % 16 == 0 ? "    " : " ",
                               (unsigned char)pool->str[i], i % 16 == 15 ? "\n" : "");
    }
    if (pool->len % 16) g_string_append_c(out, '\n');
    g_string_append_printf(out, "};\n\nstatic const FeedDatePattern feed_date_patterns[] = {\n%s};\n\n"
        "/* Each locale group is a sorted span of pattern IDs, delimited by cumulative ends. */\n"
        "static const uint16_t feed_date_group_patterns[] = {\n%s%s};\n\n"
        "static const uint16_t feed_date_group_ends[] = {\n%s};\n\n"
        "static const FeedDateLocale feed_date_locales[] = {\n%s};\n\n#endif\n",
        rows->str, refs->str, ref_count % 12 ? "\n" : "", ends->str, locale_rows->str);
    g_print("CLDR %s: %u locales, %u distinct groups, %u distinct patterns\n",
            CLDR_VERSION, names->len, groups_count, keys);
    return out;

overflow:
    g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "invalid generated index or table size");
    return NULL;
}

static GString *generate(const char *archive, const char *dir, GError **error) {
    g_autofree char *bytes = NULL;
    gsize length;
    if (!g_file_get_contents(archive, &bytes, &length, error)) return NULL;
    g_autofree char *digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)bytes, length);
    if (strcmp(digest, CLDR_SHA256)) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "SHA-256 mismatch for %s: expected %s, got %s",
                    archive, CLDR_SHA256, digest);
        return NULL;
    }
    g_autofree char *input = g_build_filename(dir, "input.tgz", NULL);
    if (!g_file_set_contents(input, bytes, (gssize)length, error)) return NULL;
    char *tar_args[] = {"tar", "-xzf", "input.tgz", "--wildcards", "--no-wildcards-match-slash",
                        "package/main/*/dateFields.json", "package/LICENSE", NULL};
    int status;
    if (!g_spawn_sync(dir, tar_args, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL, &status, error) ||
        !g_spawn_check_wait_status(status, error)) return NULL;

    g_autofree char *license_path = g_build_filename(dir, "package", "LICENSE", NULL);
    g_autofree char *license = NULL;
    if (!regular_file(license_path)) {
        g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "missing regular package/LICENSE");
        return NULL;
    }
    if (!g_file_get_contents(license_path, &license, NULL, error)) return NULL;
    if (strstr(license, "*/")) {
        g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "invalid Unicode license comment");
        return NULL;
    }
    g_autofree char *main_dir = g_build_filename(dir, "package", "main", NULL);
    GDir *locales = g_dir_open(main_dir, 0, error);
    if (!locales) return NULL;
    g_autoptr(GPtrArray) names = g_ptr_array_new_with_free_func(g_free);
    const char *name;
    while ((name = g_dir_read_name(locales))) g_ptr_array_add(names, g_strdup(name));
    g_dir_close(locales);
    if (names->len != LOCALE_COUNT) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "expected %d locale files, found %u",
                    LOCALE_COUNT, names->len);
        return NULL;
    }
    g_ptr_array_sort(names, compare_strings);
    g_autoptr(GRegex) space = g_regex_new("[ \\t\\r\\n\\v\\f\\x{00a0}\\x{202f}]+", 0, 0, NULL);
    g_autoptr(GRegex) digit_run = g_regex_new(" ?[0-9\\x{0660}-\\x{0669}\\x{06f0}-\\x{06f9}]+ ?", 0, 0, NULL);
    g_autoptr(GPtrArray) groups = g_ptr_array_new_with_free_func((GDestroyNotify)g_ptr_array_unref);
    unsigned skipped = 0;
    for (guint i = 0; i < names->len; i++) {
        const char *locale = names->pdata[i];
        g_autofree char *path = g_build_filename(main_dir, locale, "dateFields.json", NULL);
        yyjson_doc *doc = regular_file(path) ? yyjson_read_file(path, 0, NULL, NULL) : NULL;
        if (!doc) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "invalid or missing regular file %s", path);
            return NULL;
        }
        yyjson_val *main = yyjson_obj_get(yyjson_doc_get_root(doc), "main");
        yyjson_val *dates = yyjson_obj_get(yyjson_obj_get(main, locale), "dates");
        GPtrArray *patterns = g_ptr_array_new_with_free_func(g_free);
        g_ptr_array_add(groups, patterns);
        bool ok = read_patterns(yyjson_obj_get(dates, "fields"), space, digit_run, patterns, &skipped);
        yyjson_doc_free(doc);
        if (!ok) {
            g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "invalid date fields for %s", locale);
            return NULL;
        }
    }
    g_print("Skipped %u unsupported, conflicting, unquantified, or direction-ambiguous forms\n", skipped);
    return render(names, groups, license, error);
}

int main(int argc, char **argv) {
    bool check = argc == 4 && !strcmp(argv[3], "--check");
    if ((argc != 3 && !check) || strcmp(argv[1], "--archive")) {
        g_printerr("Usage: %s --archive PATH [--check]\n", argv[0]);
        return 1;
    }
    g_autoptr(GError) error = NULL;
    g_autofree char *dir = g_dir_make_tmp("tuitube-cldr-XXXXXX", &error);
    g_autoptr(GString) out = dir ? generate(argv[2], dir, &error) : NULL;
    if (dir && !remove_tree(dir) && !error) {
        g_set_error(&error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "could not clean up %s", dir);
    }
    if (out && !error) {
        if (check) {
            g_autofree char *current = NULL;
            gsize length;
            if (g_file_get_contents(OUTPUT, &current, &length, &error) &&
                (length != out->len || memcmp(current, out->str, length))) {
                g_set_error_literal(&error, G_FILE_ERROR, G_FILE_ERROR_FAILED, OUTPUT " differs from regenerated data");
            }
        } else {
            g_file_set_contents_full(OUTPUT, out->str, (gssize)out->len,
                                     G_FILE_SET_CONTENTS_CONSISTENT, 0644, &error);
        }
    }
    if (!error && out) return 0;
    g_printerr("%s\n", error ? error->message : "could not generate date patterns");
    return 1;
}
