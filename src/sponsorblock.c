#include "sponsorblock.h"
#include "http.h"

#include <glib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

bool sponsorblock_prefix(const char *id, char out[5]) {
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
    if (!id || strlen(id) != 11 || strspn(id, alphabet) != 11) return false;
    char *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, id, 11);
    if (!hash) return false;
    memcpy(out, hash, 4);
    out[4] = '\0';
    g_free(hash);
    return true;
}

SponsorSegments *sponsorblock_parse(const char *json, size_t len, const char *id) {
    yyjson_doc *doc = yyjson_read(json, len, 0);
    if (!doc) return NULL;
    size_t index, count;
    yyjson_val *bucket, *rows = NULL;
    yyjson_arr_foreach(yyjson_doc_get_root(doc), index, count, bucket) {
        const char *candidate = yyjson_get_str(yyjson_obj_get(bucket, "videoID"));
        if (candidate && yyjson_get_len(yyjson_obj_get(bucket, "videoID")) == strlen(id) &&
            strcmp(candidate, id) == 0) {
            rows = yyjson_obj_get(bucket, "segments");
            break;
        }
    }

    size_t capacity = yyjson_arr_size(rows);
    SponsorSegments *list = capacity ? calloc(1, sizeof(*list) + capacity * sizeof(SponsorSegment)) : NULL;
    yyjson_val *row;
    if (list) yyjson_arr_foreach(rows, index, count, row) {
        yyjson_val *times = yyjson_obj_get(row, "segment");
        yyjson_val *start = yyjson_arr_get(times, 0), *end = yyjson_arr_get(times, 1);
        if (!yyjson_equals_str(yyjson_obj_get(row, "actionType"), "skip") ||
            !yyjson_equals_str(yyjson_obj_get(row, "category"), "sponsor") ||
            yyjson_arr_size(times) != 2 || !yyjson_is_num(start) || !yyjson_is_num(end))
            continue;
        double a = yyjson_get_num(start), b = yyjson_get_num(end);
        if (!isfinite(a) || !isfinite(b) || a < 0 || a >= b) continue;
        double duration = yyjson_get_num(yyjson_obj_get(row, "videoDuration"));
        list->segments[list->count++] = (SponsorSegment){a, b, duration, false};
    }
    yyjson_doc_free(doc);
    return list;
}

SponsorSegments *sponsorblock_fetch(CURL *curl, const char *id) {
    char prefix[5], url[128];
    if (!sponsorblock_prefix(id, prefix)) return NULL;
    snprintf(url, sizeof(url), "https://sponsor.ajay.app/api/skipSegments/%s?category=sponsor&actionType=skip", prefix);
    HttpResponse response;
    SponsorSegments *result = NULL;
    if (http_get(curl, url, 1024 * 1024, &response) && response.status_code == 200)
        result = sponsorblock_parse(response.data, response.len, id);
    http_response_free(&response);
    return result;
}

static int compare_segments(const void *left, const void *right) {
    const SponsorSegment *a = left, *b = right;
    return (a->start > b->start) - (a->start < b->start);
}

void sponsorblock_normalize(SponsorSegments *list, double duration) {
    if (!list) return;
    qsort(list->segments, list->count, sizeof(*list->segments), compare_segments);
    size_t used = 0;
    for (size_t i = 0; i < list->count; i++) {
        SponsorSegment segment = list->segments[i];
        if (isfinite(duration) && duration > 0) {
            if (segment.duration > 0 && fabs(segment.duration - duration) > 1) continue;
            segment.end = fmin(segment.end, duration);
        }
        if (segment.start >= segment.end) continue;
        if (used && segment.start <= list->segments[used - 1].end) {
            list->segments[used - 1].end = fmax(segment.end, list->segments[used - 1].end);
        } else {
            list->segments[used++] = segment;
        }
    }
    list->count = used;
}

SponsorSegment *sponsorblock_at(SponsorSegments *list, double position) {
    if (!list || !isfinite(position)) return NULL;
    for (size_t i = 0; i < list->count; i++) {
        SponsorSegment *segment = &list->segments[i];
        if (position < segment->start) break;
        if (position < segment->end) return segment;
    }
    return NULL;
}


static int compare_chapters(const void *left, const void *right) {
    const SponsorChapter *a = left, *b = right;
    return (a->time > b->time) - (a->time < b->time);
}

static bool creator_sponsor_chapter(const char *title) {
    if (!title) return false;
    for (const char *word = title; *word; word++) {
        if (word != title && g_ascii_isalnum(word[-1])) continue;
        if (g_ascii_strncasecmp(word, "sponsor", 7) == 0 ||
            g_ascii_strncasecmp(word, "ad break", 8) == 0)
            return true;
    }
    return false;
}

/* Deliberately exact: markers from other scripts remain creator-owned. */
static bool generated_chapter(const char *title) {
    if (!title) return false;
    const char *p;
    const char *start = "SponsorBlock segment start (ttsb";
    const char *end = "SponsorBlock segment end (ttsb";
    if (!strncmp(title, start, strlen(start))) p = title + strlen(start);
    else if (!strncmp(title, end, strlen(end))) p = title + strlen(end);
    else return false;
    if (*p < '1' || *p > '9') return false;
    unsigned id = 0;
    do {
        if (id > 2048) return false;
        id = id * 10 + (unsigned)(*p++ - '0');
    } while (g_ascii_isdigit(*p));
    return id <= 2048 && !strcmp(p, ")");
}

void sponsorblock_chapters_destroy(SponsorChapter *chapters) {
    free(chapters);
}

SponsorChapter *sponsorblock_merge_chapters(const SponsorSegments *segments, double duration,
                                           const SponsorChapter *chapters, size_t count,
                                           size_t *merged_count) {
    if (!merged_count) return NULL;
    *merged_count = 0;
    if (!segments || !segments->count || !isfinite(duration) || duration <= 0 ||
        count > 2048 || segments->count > 2048 || (count && !chapters)) return NULL;
    size_t capacity = count + 2 * segments->count;
    SponsorChapter *merged = calloc(1, capacity * sizeof(*merged) + 2 * segments->count * 64);
    if (!merged) return NULL;
    char *labels = (char *)(merged + capacity);
    size_t creators = 0;
    for (size_t i = 0; i < count; i++) {
        if (!isfinite(chapters[i].time) || chapters[i].time < 0 || chapters[i].time > duration) {
            free(merged);
            return NULL;
        }
        if (!generated_chapter(chapters[i].title)) merged[creators++] = chapters[i];
    }
    qsort(merged, creators, sizeof(*merged), compare_chapters);
    size_t used = creators;
    for (size_t i = 0; i < segments->count; i++) {
        double start = segments->segments[i].start, end = segments->segments[i].end;
        if (!isfinite(start) || !isfinite(end) || start < 0 || end > duration || start >= end) {
            free(merged);
            return NULL;
        }
        bool collision = false;
        for (size_t j = 0; j < creators; j++) {
            double time = merged[j].time;
            double next = j + 1 < creators ? merged[j + 1].time : duration;
            if (fabs(time - start) <= 1 || fabs(time - end) <= 1 ||
                (time < end && start < next && creator_sponsor_chapter(merged[j].title)))
                collision = true;
        }
        /* mpv 0.42 silently drops chapters at duration (live IPC readback).
           Suppress both endpoints rather than publish an open-ended range. */
        if (collision || end == duration) continue;
        char *a = labels + i * 128, *b = a + 64;
        snprintf(a, 64, "SponsorBlock segment start (ttsb%zu)", i + 1);
        snprintf(b, 64, "SponsorBlock segment end (ttsb%zu)", i + 1);
        merged[used++] = (SponsorChapter){start, a};
        merged[used++] = (SponsorChapter){end, b};
    }
    if (used == creators) { free(merged); return NULL; }
    qsort(merged, used, sizeof(*merged), compare_chapters);
    *merged_count = used;
    return merged;
}
