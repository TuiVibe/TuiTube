#include "history_store.h"
#include "util.h"

#include <errno.h>
#include <glib/gstdio.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

struct HistoryStore {
    sqlite3 *db;
    char *path;
};

static const char history_schema[] =
    "CREATE TABLE watch_history (video_id TEXT NOT NULL PRIMARY KEY,"
    "title TEXT NOT NULL, original_title TEXT NOT NULL, author TEXT NOT NULL,"
    "author_id TEXT NOT NULL, duration_text TEXT NOT NULL, thumbnail_url TEXT NOT NULL,"
    "watched_at INTEGER NOT NULL, recency INTEGER NOT NULL UNIQUE)";

static const char schema_query[] =
    "SELECT sql FROM sqlite_master WHERE name NOT GLOB 'sqlite_*'";

#define HISTORY_COLUMNS "video_id, title, original_title, author, author_id, " \
                        "duration_text, thumbnail_url, watched_at"
#define HISTORY_INSERT "INSERT INTO watch_history (" HISTORY_COLUMNS ", recency) "

static bool db_ok(HistoryStore *store, int actual, int expected, const char *action) {
    if (actual == expected) return true;
    fprintf(stderr, "Watch history: %s (%s): %s\n", action, store->path,
            sqlite3_errmsg(store->db));
    return false;
}

static bool exec_sql(HistoryStore *store, const char *sql) {
    return db_ok(store, sqlite3_exec(store->db, sql, NULL, NULL, NULL), SQLITE_OK, sql);
}

static sqlite3_stmt *prepare(HistoryStore *store, const char *sql) {
    sqlite3_stmt *stmt = NULL;
    if (!db_ok(store, sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL),
               SQLITE_OK, "prepare statement")) return NULL;
    return stmt;
}

static bool finish_transaction(HistoryStore *store, bool ok) {
    if (ok && exec_sql(store, "COMMIT")) return true;
    if (!sqlite3_get_autocommit(store->db)) exec_sql(store, "ROLLBACK");
    return false;
}

static int schema_version(HistoryStore *store) {
    sqlite3_stmt *stmt = prepare(store, "PRAGMA user_version");
    if (!stmt) return -1;
    int version = -1;
    if (db_ok(store, sqlite3_step(stmt), SQLITE_ROW, "read schema version"))
        version = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return version;
}

static bool verify_schema(HistoryStore *store, int version) {
    sqlite3_stmt *stmt = prepare(store, schema_query);
    if (!stmt) return false;
    int result = sqlite3_step(stmt);
    bool ok = version == 0 && result == SQLITE_DONE;
    if (version == 1 && result == SQLITE_ROW) {
        const char *sql = (const char *)sqlite3_column_text(stmt, 0);
        ok = sql && strcmp(sql, history_schema) == 0 && sqlite3_step(stmt) == SQLITE_DONE;
    }
    sqlite3_finalize(stmt);
    if (!ok) fprintf(stderr, "Watch history: unexpected schema in %s\n", store->path);
    return ok;
}

static bool bind_text(HistoryStore *store, sqlite3_stmt *stmt, int index,
                      const char *text) {
    return db_ok(store, sqlite3_bind_text(stmt, index, text ? text : "", -1, SQLITE_TRANSIENT),
                 SQLITE_OK, "bind text");
}

static bool bind_number(HistoryStore *store, sqlite3_stmt *stmt, int index, int64_t value) {
    return db_ok(store, sqlite3_bind_int64(stmt, index, value), SQLITE_OK, "bind number");
}

static const char *legacy_text(yyjson_val *row, const char *key) {
    return yyjson_get_str(yyjson_obj_get(row, key));
}

static bool import_rows(HistoryStore *store, yyjson_val *root) {
    sqlite3_stmt *stmt = prepare(store, HISTORY_INSERT
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(video_id) DO NOTHING");
    if (!stmt) return false;
    bool ok = true;
    size_t idx, max;
    int64_t recency = HISTORY_MAX_ENTRIES;
    yyjson_val *row;
    yyjson_arr_foreach(root, idx, max, row) {
        const char *raw_id = legacy_text(row, "video_id");
        if (!raw_id || !raw_id[0]) continue;
        char id[sizeof(((HistoryEntry *)0)->video_id)];
        snprintf(id, sizeof(id), "%s", raw_id);
        ok = bind_text(store, stmt, 1, id) &&
             bind_text(store, stmt, 2, legacy_text(row, "title")) &&
             bind_text(store, stmt, 3, legacy_text(row, "original_title")) &&
             bind_text(store, stmt, 4, legacy_text(row, "author")) &&
             bind_text(store, stmt, 5, legacy_text(row, "author_id")) &&
             bind_text(store, stmt, 6, legacy_text(row, "duration_text")) &&
             bind_text(store, stmt, 7, legacy_text(row, "thumbnail_url")) &&
             bind_number(store, stmt, 8, yyjson_get_sint(yyjson_obj_get(row, "watched_at"))) &&
             bind_number(store, stmt, 9, recency) &&
             db_ok(store, sqlite3_step(stmt), SQLITE_DONE, "import entry");
        if (!ok) break;
        if (sqlite3_changes(store->db) && --recency == 0) break;
        if (!db_ok(store, sqlite3_reset(stmt), SQLITE_OK, "reset import statement")) {
            ok = false;
            break;
        }
    }
    sqlite3_finalize(stmt);
    return ok;
}

static bool import_legacy(HistoryStore *store, const char *path) {
    GStatBuf st;
    if (g_stat(path, &st) != 0) {
        if (errno == ENOENT) return true;
        fprintf(stderr, "Watch history: cannot access %s: %s\n", path, strerror(errno));
        return false;
    }
    size_t len = 0;
    char *raw = S_ISREG(st.st_mode) ? tt_read_file(path, &len) : NULL;
    yyjson_doc *doc = raw ? yyjson_read(raw, len, YYJSON_READ_ALLOW_TRAILING_COMMAS |
                                                YYJSON_READ_ALLOW_COMMENTS) : NULL;
    free(raw);
    yyjson_val *root = doc ? yyjson_doc_get_root(doc) : NULL;
    bool ok = yyjson_is_arr(root) && import_rows(store, root);
    yyjson_doc_free(doc);
    if (!ok) fprintf(stderr, "Watch history: could not import %s; repair it or move it aside after backing it up\n",
                     path);
    return ok;
}

static bool initialize(HistoryStore *store, const char *config_dir) {
    int version = schema_version(store);
    if (version == 1) return verify_schema(store, version);
    if (version != 0) {
        if (version >= 0) fprintf(stderr, "Watch history: unsupported schema version %d in %s\n",
                                  version, store->path);
        return false;
    }
    if (!exec_sql(store, "BEGIN IMMEDIATE")) return false;
    version = schema_version(store);
    if (version == 1) return finish_transaction(store, verify_schema(store, version));
    char *legacy = tt_path_join(config_dir, "history.json");
    bool ok = version == 0 && verify_schema(store, version) && legacy &&
              exec_sql(store, history_schema) && import_legacy(store, legacy) &&
              exec_sql(store, "PRAGMA user_version=1");
    free(legacy);
    return finish_transaction(store, ok);
}

HistoryStore *history_store_open(const char *config_dir) {
    if (!config_dir || !config_dir[0]) {
        fprintf(stderr, "Watch history: configuration directory unavailable\n");
        return NULL;
    }
    HistoryStore *store = calloc(1, sizeof(*store));
    if (!store) return NULL;
    store->path = tt_path_join(config_dir, "history.sqlite3");
    if (!store->path ||
        !db_ok(store, sqlite3_open_v2(store->path, &store->db,
                                     SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL),
               SQLITE_OK, "open database") ||
        !db_ok(store, sqlite3_busy_timeout(store->db, 100), SQLITE_OK, "set busy timeout") ||
        !initialize(store, config_dir)) {
        history_store_close(store);
        return NULL;
    }
    return store;
}

void history_store_close(HistoryStore *store) {
    if (!store) return;
    sqlite3_close(store->db);
    free(store->path);
    free(store);
}

static char *copy_text(sqlite3_stmt *stmt, int col) {
    const unsigned char *text = sqlite3_column_text(stmt, col);
    return text ? tt_strdup((const char *)text) : NULL;
}

bool history_store_load(HistoryStore *store, HistoryList *history) {
    sqlite3_stmt *stmt = prepare(store, "SELECT " HISTORY_COLUMNS
        " FROM watch_history ORDER BY recency DESC LIMIT ?");
    if (!stmt) return false;
    HistoryList next = {0};
    bool ok = bind_number(store, stmt, 1, HISTORY_MAX_ENTRIES);
    while (ok) {
        int result = sqlite3_step(stmt);
        if (result == SQLITE_DONE) break;
        if (!db_ok(store, result, SQLITE_ROW, "read entry")) {
            ok = false;
            break;
        }
        if (!next.items) {
            next.items = calloc(HISTORY_MAX_ENTRIES, sizeof(*next.items));
            if (!next.items) {
                ok = false;
                break;
            }
            next.cap = HISTORY_MAX_ENTRIES;
        }
        HistoryEntry *entry = &next.items[next.count++];
        const unsigned char *id = sqlite3_column_text(stmt, 0);
        if (id) snprintf(entry->video_id, sizeof(entry->video_id), "%s", (const char *)id);
        entry->title = copy_text(stmt, 1);
        entry->original_title = copy_text(stmt, 2);
        entry->author = copy_text(stmt, 3);
        entry->author_id = copy_text(stmt, 4);
        entry->duration_text = copy_text(stmt, 5);
        entry->thumbnail_url = copy_text(stmt, 6);
        entry->watched_at = sqlite3_column_int64(stmt, 7);
        ok = id && entry->title && entry->original_title && entry->author &&
             entry->author_id && entry->duration_text && entry->thumbnail_url;
    }
    sqlite3_finalize(stmt);
    if (!ok) {
        history_free(&next);
        return false;
    }
    history_free(history);
    *history = next;
    return true;
}

bool history_store_record(HistoryStore *store, const MediaItem *video, int64_t watched_at) {
    if (!video->id[0] || !exec_sql(store, "BEGIN IMMEDIATE")) return false;
    sqlite3_stmt *stmt = prepare(store, HISTORY_INSERT
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, (SELECT COALESCE(MAX(recency), 0) + 1 FROM watch_history))"
        " ON CONFLICT(video_id) DO UPDATE SET title=excluded.title,"
        " original_title=COALESCE(NULLIF(excluded.original_title,''),watch_history.original_title),"
        " author=excluded.author, author_id=excluded.author_id, duration_text=excluded.duration_text,"
        " thumbnail_url=excluded.thumbnail_url, watched_at=excluded.watched_at, recency=excluded.recency");
    char id[sizeof(((HistoryEntry *)0)->video_id)];
    snprintf(id, sizeof(id), "%.31s", video->id);
    bool ok = stmt && bind_text(store, stmt, 1, id) &&
              bind_text(store, stmt, 2, video->title) &&
              bind_text(store, stmt, 3, video->original_title) &&
              bind_text(store, stmt, 4, video->author) &&
              bind_text(store, stmt, 5, video->author_id) &&
              bind_text(store, stmt, 6, video->duration_text) &&
              bind_text(store, stmt, 7, video->thumbnail_url) &&
              bind_number(store, stmt, 8, watched_at) &&
              db_ok(store, sqlite3_step(stmt), SQLITE_DONE, "record play");
    sqlite3_finalize(stmt);
    if (ok) {
        stmt = prepare(store, "DELETE FROM watch_history WHERE recency IN"
            " (SELECT recency FROM watch_history ORDER BY recency DESC LIMIT -1 OFFSET ?)");
        ok = stmt && bind_number(store, stmt, 1, HISTORY_MAX_ENTRIES) &&
             db_ok(store, sqlite3_step(stmt), SQLITE_DONE, "trim history");
        sqlite3_finalize(stmt);
    }
    return finish_transaction(store, ok);
}

bool history_store_remove(HistoryStore *store, const char *video_id) {
    if (!store || !video_id || !video_id[0]) return false;
    sqlite3_stmt *stmt = prepare(store, "DELETE FROM watch_history WHERE video_id=?");
    if (!stmt) return false;
    bool ok = bind_text(store, stmt, 1, video_id) &&
              db_ok(store, sqlite3_step(stmt), SQLITE_DONE, "remove history entry");
    sqlite3_finalize(stmt);
    return ok;
}

bool history_store_fill_original_title(HistoryStore *store, const char *video_id,
                                       const char *title, bool *changed) {
    *changed = false;
    if (!title || !title[0]) return true;
    sqlite3_stmt *stmt = prepare(store, "UPDATE watch_history SET original_title=?"
        " WHERE video_id=? AND original_title=''");
    if (!stmt) return false;
    bool ok = bind_text(store, stmt, 1, title) && bind_text(store, stmt, 2, video_id) &&
              db_ok(store, sqlite3_step(stmt), SQLITE_DONE, "save original title");
    sqlite3_finalize(stmt);
    if (ok) *changed = sqlite3_changes(store->db) != 0;
    return ok;
}
