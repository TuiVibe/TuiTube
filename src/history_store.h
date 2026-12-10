#ifndef TUITUBE_HISTORY_STORE_H
#define TUITUBE_HISTORY_STORE_H

#include "model.h"

typedef struct HistoryStore HistoryStore;

HistoryStore *history_store_open(const char *config_dir);
void history_store_close(HistoryStore *store);
bool history_store_load(HistoryStore *store, HistoryList *history);
bool history_store_record(HistoryStore *store, const MediaItem *video, int64_t watched_at);
bool history_store_remove(HistoryStore *store, const char *video_id);
bool history_store_fill_original_title(HistoryStore *store, const char *video_id,
                                       const char *title, bool *changed);

#endif
