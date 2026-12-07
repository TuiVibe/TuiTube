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

SponsorChapter *sponsorblock_merge_chapters(const SponsorSegments *segments, double duration,
                                           const SponsorChapter *chapters, size_t count,
                                           size_t *merged_count) {
    *merged_count = 0;
    if (!segments || !segments->count || !isfinite(duration) || duration <= 0 ||
        count > 2048 || segments->count > 2048)
        return NULL;

    SponsorChapter *merged = calloc(count + 2 * segments->count, sizeof(*merged));
    if (!merged) return NULL;
    for (size_t i = 0; i < count; i++) {
        if (!isfinite(chapters[i].time)) {
            free(merged);
            return NULL;
        }
        merged[i] = chapters[i];
    }
    qsort(merged, count, sizeof(*merged), compare_chapters);

    size_t used = count;
    for (size_t i = 0; i < segments->count; i++) {
        const SponsorSegment *segment = &segments->segments[i];
        double start = segment->start, end = fmin(segment->end, duration);
        if (start >= end) continue;
        bool start_free = true, end_free = end < duration, author_marked = false;
        for (size_t j = 0; j < count; j++) {
            double time = merged[j].time;
            double next = j + 1 < count ? merged[j + 1].time : duration;
            if (fabs(time - start) <= 1) start_free = false;
            if (fabs(time - end) <= 1) end_free = false;
            if (time < end && start < next && creator_sponsor_chapter(merged[j].title))
                author_marked = true;
        }
        if (author_marked) continue;
        /* uosc treats any chapter starting with "Sponsor" as an ad range. */
        if (start_free) merged[used++] = (SponsorChapter){start, "Ad break start"};
        if (end_free) merged[used++] = (SponsorChapter){end, "Ad break end"};
    }

    if (used == count) {
        free(merged);
        return NULL;
    }
    qsort(merged, used, sizeof(*merged), compare_chapters);
    *merged_count = used;
    return merged;
}
