#ifndef TUITUBE_SPONSORBLOCK_H
#define TUITUBE_SPONSORBLOCK_H

#include <curl/curl.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    double start, end, duration;
    bool skipped;
} SponsorSegment;

typedef struct {
    size_t count;
    SponsorSegment segments[];
} SponsorSegments;

bool sponsorblock_prefix(const char *id, char out[5]);
SponsorSegments *sponsorblock_parse(const char *json, size_t len, const char *id);
SponsorSegments *sponsorblock_fetch(CURL *curl, const char *id);
void sponsorblock_normalize(SponsorSegments *list, double duration);
SponsorSegment *sponsorblock_at(SponsorSegments *list, double position);

typedef struct {
    double time;
    const char *title;
} SponsorChapter;

/* Creator titles borrow input storage. Generated titles live in the same
   allocation as the result, including across sorting; destroy with this helper. */
void sponsorblock_chapters_destroy(SponsorChapter *chapters);
SponsorChapter *sponsorblock_merge_chapters(const SponsorSegments *segments, double duration,
                                           const SponsorChapter *chapters, size_t count,
                                           size_t *merged_count);

#endif
