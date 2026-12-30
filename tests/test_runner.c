#include "config.h"
#include "history_store.h"
#include "http.h"
#include "image.h"
#include "innertube.h"
#include "model.h"
#include "player.h"
#include "sponsorblock.h"
#include "util.h"

#include <assert.h>
#include <glib.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <sqlite3.h>
#include <stdio.h>
#include <jpeglib.h>
#include <png.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#ifdef _WIN32
#include <windows.h>
#include "win32_resources.h"
#else
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <stddef.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utime.h>
#endif

static int g_tests_run = 0;

/*
 * The wrapped-link geometry test needs a real Pango layout, which on Linux
 * makes libpangoft2 call FcInit(). fontconfig 2.15 on Ubuntu parses its XML
 * config through libexpat on an internal thread and intentionally retains those
 * allocations for the process lifetime; LeakSanitizer reports them as direct
 * leaks even though none of the bytes belong to TuiTube. Suppress only those
 * two third-party modules so leaks in our own code are still fatal.
 */
#if defined(__SANITIZE_ADDRESS__)
const char *__lsan_default_suppressions(void);
const char *__lsan_default_suppressions(void) {
    return "leak:libfontconfig\n"
           "leak:libexpat\n";
}
#endif

static void test_temp_base(char *out, size_t cap) {
#ifdef _WIN32
    wchar_t wtmp[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, wtmp);
    if (n > 0 && n < MAX_PATH) {
        char *utf8 = tt_wide_to_utf8(wtmp);
        if (utf8) {
            size_t len = strlen(utf8);
            while (len > 1 && (utf8[len - 1] == '\\' || utf8[len - 1] == '/')) {
                if (len == 3 && utf8[1] == ':') break;
                utf8[--len] = '\0';
            }
            snprintf(out, cap, "%s", utf8);
            free(utf8);
            return;
        }
    }
    snprintf(out, cap, ".");
#else
    const char *tmp = getenv("TMPDIR");
    snprintf(out, cap, "%s", tmp && tmp[0] ? tmp : "/tmp");
#endif
}

static void test_make_temp_dir(const char *prefix, char *out, size_t cap) {
#ifdef _WIN32
    static unsigned long seq = 0;
    char base[PATH_MAX];
    test_temp_base(base, sizeof(base));
    snprintf(out, cap, "%s/%s_%lu_%lu", base, prefix,
             (unsigned long)GetCurrentProcessId(), ++seq);
    assert(tt_mkdir_p(out, 0755));
#else
    char base[PATH_MAX];
    test_temp_base(base, sizeof(base));
    snprintf(out, cap, "%s/%s_XXXXXX", base, prefix);
    assert(mkdtemp(out) != NULL);
#endif
}

static void test_make_temp_file(const char *name, char *out, size_t cap) {
    char base[PATH_MAX];
    test_temp_base(base, sizeof(base));
    snprintf(out, cap, "%s/%s", base, name);
}

static void test_unlink_file(const char *path) {
#ifdef _WIN32
    wchar_t *w = tt_utf8_to_wide(path);
    if (w) {
        DeleteFileW(w);
        free(w);
    }
#else
    unlink(path);
#endif
}

static void test_rmdir(const char *path) {
#ifdef _WIN32
    wchar_t *w = tt_utf8_to_wide(path);
    if (w) {
        RemoveDirectoryW(w);
        free(w);
    }
#else
    rmdir(path);
#endif
}

static bool test_same_file_path(const char *a, const char *b) {
    if (!a || !b) return false;
#ifdef _WIN32
    wchar_t *wa = tt_utf8_to_wide(a);
    wchar_t *wb = tt_utf8_to_wide(b);
    if (!wa || !wb) {
        free(wa);
        free(wb);
        return false;
    }
    HANDLE ha = CreateFileW(wa, 0,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE hb = CreateFileW(wb, 0,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wa);
    free(wb);
    if (ha == INVALID_HANDLE_VALUE || hb == INVALID_HANDLE_VALUE) {
        if (ha != INVALID_HANDLE_VALUE) CloseHandle(ha);
        if (hb != INVALID_HANDLE_VALUE) CloseHandle(hb);
        return false;
    }
    BY_HANDLE_FILE_INFORMATION ia, ib;
    bool ok = GetFileInformationByHandle(ha, &ia) &&
              GetFileInformationByHandle(hb, &ib) &&
              ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber &&
              ia.nFileIndexHigh == ib.nFileIndexHigh &&
              ia.nFileIndexLow == ib.nFileIndexLow;
    CloseHandle(ha);
    CloseHandle(hb);
    return ok;
#else
    return strcmp(a, b) == 0;
#endif
}

#define RUN_TEST(fn) do { \
    printf("Running %-42s ... ", #fn); \
    fflush(stdout); \
    fn(); \
    g_tests_run++; \
    printf("PASS\n"); \
} while (0)

static void test_util_utf8_and_entities(void) {
    /* UTF-8 boundary stepping: "A" (1B) + "é" (2B) + "あ" (3B) + "🎵" (4B) */
    const char *s = "A\xC3\xA9\xE3\x81\x82\xF0\x9F\x8E\xB5";
    size_t len = strlen(s);
    assert(len == 10);

    size_t p = 0;
    p = utf8_next_char(s, p, len); assert(p == 1);
    p = utf8_next_char(s, p, len); assert(p == 3);
    p = utf8_next_char(s, p, len); assert(p == 6);
    p = utf8_next_char(s, p, len); assert(p == 10);

    p = utf8_prev_char(s, p); assert(p == 6);
    p = utf8_prev_char(s, p); assert(p == 3);
    p = utf8_prev_char(s, p); assert(p == 1);
    p = utf8_prev_char(s, p); assert(p == 0);

    assert(utf8_clamp_pos(s, 8, len) == 6);

    /* Vietnamese multi-byte UTF-8 ("Tiếng Việt"):
       'T'(1) 'i'(1) 'ế'(3) 'n'(1) 'g'(1) ' '(1) 'V'(1) 'i'(1) 'ệ'(3) 't'(1) = 14 bytes */
    const char *vi = "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t";
    size_t vi_len = strlen(vi);
    assert(vi_len == 14);
    assert(utf8_next_char(vi, 2, vi_len) == 5);
    assert(utf8_prev_char(vi, 5) == 2);
    assert(utf8_clamp_pos(vi, 4, vi_len) == 2);
    assert(utf8_clamp_pos(vi, 12, vi_len) == 10);

    char *unesc = tt_xml_unescape("Rock &amp; Roll &lt;3 &quot;Hi&quot; &#39;ok&#39; &#x2605;");
    assert(unesc != NULL);
    assert(strcmp(unesc, "Rock & Roll <3 \"Hi\" 'ok' \xE2\x98\x85") == 0);
    free(unesc);

    int64_t sec = 0;
    assert(tt_parse_age_seconds("2 hours", &sec) && sec == 7200);
    assert(tt_parse_age_seconds("1 week", &sec) && sec == 7 * 86400);
    assert(tt_parse_age_seconds("3 months", &sec) && sec == 90 * 86400);
    assert(tt_parse_age_seconds("1 year", &sec) && sec == 365 * 86400);
    assert(!tt_parse_age_seconds("invalid", &sec));

    int64_t ep = 0;
    assert(tt_parse_iso8601_utc("2026-07-08T12:30:00+00:00", &ep));
    int64_t ep_z = 0;
    assert(tt_parse_iso8601_utc("2026-07-08T12:30:00Z", &ep_z));
    assert(ep == ep_z && ep > 0);
}

static void test_search_params_encoding(void) {
    char buf[64];

    /* [0x08, 0x00] -> "CAA=" */
    assert(innertube_encode_search_params((SearchFilter){SORT_RELEVANCE, TYPE_ALL, false}, buf, sizeof(buf)));
    assert(strcmp(buf, "CAA=") == 0);

    /* [0x08, 0x02, 0x12, 0x02, 0x10, 0x01] -> "CAISAhAB" */
    assert(innertube_encode_search_params((SearchFilter){SORT_UPLOAD_DATE, TYPE_VIDEO, false}, buf, sizeof(buf)));
    assert(strcmp(buf, "CAISAhAB") == 0);

    /* [0x08, 0x03, 0x12, 0x02, 0x40, 0x01] -> "CAMSAnAB"? Let's verify:
       0x08 0x03 0x12 -> 00001000 00000011 00010010 -> CA M S
       0x02 0x40 0x01 -> 00000010 01000000 00000001 -> A k A B */
    assert(innertube_encode_search_params((SearchFilter){SORT_VIEW_COUNT, TYPE_ALL, true}, buf, sizeof(buf)));
    assert(strcmp(buf, "CAMSAkAB") == 0);

    /* [0x08, 0x01, 0x12, 0x04, 0x10, 0x02, 0x40, 0x01] */
    assert(innertube_encode_search_params((SearchFilter){SORT_RATING, TYPE_CHANNEL, true}, buf, sizeof(buf)));
    assert(strlen(buf) > 4);

    /* SORT_RELEVANCE with live_only omits 0x08,0x00 -> "EgJAAQ==" */
    assert(innertube_encode_search_params((SearchFilter){SORT_RELEVANCE, TYPE_ALL, true}, buf, sizeof(buf)));
    assert(strcmp(buf, "EgJAAQ==") == 0);

    /* SORT_RELEVANCE with TYPE_VIDEO + live_only -> "EgQQAUAB" */
    assert(innertube_encode_search_params((SearchFilter){SORT_RELEVANCE, TYPE_VIDEO, true}, buf, sizeof(buf)));
    assert(strcmp(buf, "EgQQAUAB") == 0);
}

static void test_url_parsing(void) {
    ParsedUrl u;

    assert(innertube_parse_input_url("https://www.youtube.com/watch?v=dQw4w9WgXcQ&t=42", &u));
    assert(u.kind == URL_VIDEO && strcmp(u.id, "dQw4w9WgXcQ") == 0);
    assert(u.list_id[0] == '\0');

    assert(innertube_parse_input_url("https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=RDdQw4w9WgXcQ&start_radio=1", &u));
    assert(u.kind == URL_VIDEO && strcmp(u.id, "dQw4w9WgXcQ") == 0);
    assert(strcmp(u.list_id, "RDdQw4w9WgXcQ") == 0);

    assert(innertube_parse_input_url("https://www.youtube.com/watch?list=RDdQw4w9WgXcQ&v=dQw4w9WgXcQ", &u));
    assert(u.kind == URL_VIDEO && strcmp(u.id, "dQw4w9WgXcQ") == 0);
    assert(strcmp(u.list_id, "RDdQw4w9WgXcQ") == 0);

    assert(innertube_parse_input_url("https://www.youtube.com/watch?v=dQw4w9WgXcQ", &u));
    assert(u.kind == URL_VIDEO && strcmp(u.id, "dQw4w9WgXcQ") == 0);
    assert(u.list_id[0] == '\0');

    assert(innertube_parse_input_url("https://youtu.be/abc123XYZ_-?si=foo", &u));
    assert(u.kind == URL_VIDEO && strcmp(u.id, "abc123XYZ_-") == 0);
    assert(u.list_id[0] == '\0');

    assert(innertube_parse_input_url("https://youtube.com/shorts/shortVid123", &u));
    assert(u.kind == URL_VIDEO && strcmp(u.id, "shortVid123") == 0);
    assert(u.is_short);

    assert(innertube_parse_input_url("https://m.youtube.com/live/liveVid4567", &u));
    assert(u.kind == URL_VIDEO && strcmp(u.id, "liveVid4567") == 0);
    assert(!u.is_short);

    assert(innertube_parse_input_url("https://www.youtube.com/playlist?list=PL1234567890", &u));
    assert(u.kind == URL_PLAYLIST && strcmp(u.id, "PL1234567890") == 0);

    assert(innertube_parse_input_url("https://www.youtube.com/channel/UCabcdef123456", &u));
    assert(u.kind == URL_CHANNEL && strcmp(u.id, "UCabcdef123456") == 0);
    assert(u.channel_tab == CHANNEL_TAB_VIDEOS);

    assert(innertube_parse_input_url("https://www.youtube.com/channel/UCabcdef123456/streams", &u));
    assert(u.kind == URL_CHANNEL && strcmp(u.id, "UCabcdef123456") == 0);
    assert(u.channel_tab == CHANNEL_TAB_LIVE);

    assert(innertube_parse_input_url("https://www.youtube.com/channel/UCabcdef123456/live", &u));
    assert(u.kind == URL_CHANNEL && strcmp(u.id, "UCabcdef123456") == 0);
    assert(u.channel_tab == CHANNEL_TAB_LIVE);

    assert(innertube_parse_input_url("https://www.youtube.com/@BocchiTheRock", &u));
    assert(u.kind == URL_HANDLE && strcmp(u.id, "@BocchiTheRock") == 0);
    assert(u.channel_tab == CHANNEL_TAB_VIDEOS);
    assert(strcmp(u.resolved_url, "https://www.youtube.com/@BocchiTheRock") == 0);

    assert(innertube_parse_input_url("https://www.youtube.com/@BocchiTheRock/streams", &u));
    assert(u.kind == URL_HANDLE && strcmp(u.id, "@BocchiTheRock") == 0);
    assert(u.channel_tab == CHANNEL_TAB_LIVE);
    assert(strcmp(u.resolved_url, "https://www.youtube.com/@BocchiTheRock") == 0);

    assert(innertube_parse_input_url("https://www.youtube.com/@BocchiTheRock/live", &u));
    assert(u.kind == URL_HANDLE && strcmp(u.id, "@BocchiTheRock") == 0);
    assert(u.channel_tab == CHANNEL_TAB_LIVE);
    assert(strcmp(u.resolved_url, "https://www.youtube.com/@BocchiTheRock/live") == 0);

    const char *res_json =
        "{\"endpoint\":{\"browseEndpoint\":{\"browseId\":\"UCstreamChan\",\"params\":\"EgdzdHJlYW1z8gYECgJ6AA==\"}}}";
    assert(innertube_parse_resolve_url_json(res_json, strlen(res_json), &u));
    assert(u.kind == URL_CHANNEL && strcmp(u.id, "UCstreamChan") == 0);
    assert(u.channel_tab == CHANNEL_TAB_LIVE);

    assert(innertube_parse_input_url("https://www.youtube.com/channel/UCfixture/playlists", &u));
    assert(u.kind == URL_CHANNEL && u.channel_tab == CHANNEL_TAB_PLAYLISTS);
    assert(innertube_parse_input_url("https://www.youtube.com/@fixture/playlists", &u));
    assert(u.kind == URL_HANDLE && u.channel_tab == CHANNEL_TAB_PLAYLISTS);
    assert(!strcmp(u.resolved_url, "https://www.youtube.com/@fixture"));
    assert(innertube_parse_input_url("https://www.youtube.com/@fixture/videos", &u));
    assert(u.channel_tab == CHANNEL_TAB_VIDEOS);
    const char *playlist_tab = "{\"endpoint\":{\"browseEndpoint\":{\"browseId\":\"UCfixture\",\"params\":\"EglwbGF5bGlzdHPyBgoKCEIGCgIQaCIA\"}}}";
    assert(innertube_parse_resolve_url_json(playlist_tab, strlen(playlist_tab), &u));
    assert(u.kind == URL_CHANNEL && u.channel_tab == CHANNEL_TAB_PLAYLISTS);

    assert(!innertube_parse_input_url("c programming wayland tutorial", &u));
    assert(u.kind == URL_NONE);
}

static void test_shorts_classification_and_filter(void) {
    const char *json =
        "{\"contents\":{\"twoColumnSearchResultsRenderer\":{\"primaryContents\":{"
        "\"sectionListRenderer\":{\"contents\":[{\"itemSectionRenderer\":{\"contents\":["
        "{\"videoRenderer\":{\"videoId\":\"short-marked\","
        "\"title\":{\"simpleText\":\"Marked short\"},"
        "\"lengthText\":{\"simpleText\":\"0:20\"},"
        "\"thumbnailOverlays\":[{\"thumbnailOverlayTimeStatusRenderer\":{"
        "\"style\":\"SHORTS\",\"text\":{\"simpleText\":\"0:20\"}}}]}},"
        "{\"videoRenderer\":{\"videoId\":\"normal-short\","
        "\"title\":{\"simpleText\":\"Normal short video\"},"
        "\"lengthText\":{\"simpleText\":\"0:20\"}}}"
        "]}}]}}}}}";
    MediaList list;
    media_list_init(&list);
    char err[128] = {0};
    assert(innertube_parse_search_json(json, strlen(json), &list, err, sizeof(err)));
    assert(list.count == 2);
    assert(list.items[0].is_short && !list.items[1].is_short);
    MediaItem marked = {0}, sparse = {.kind = ITEM_VIDEO};
    assert(media_item_copy(&marked, &list.items[0]) && marked.is_short);
    media_item_merge_details(&marked, &sparse);
    assert(marked.is_short);
    media_item_free_fields(&marked);
    list.heading = tt_strdup("Shorts fixture");
    list.continuation_token = tt_strdup("next-page");
    media_list_filter_shorts(&list);
    assert(list.count == 1 && strcmp(list.items[0].id, "normal-short") == 0);
    assert(!strcmp(list.heading, "Shorts fixture") && !strcmp(list.continuation_token, "next-page"));
    MediaItem copy = {0};
    assert(media_item_copy(&copy, &list.items[0]));
    assert(!copy.is_short);
    media_item_free_fields(&copy);
    media_list_free(&list);
}

static void test_innertube_search_browse_next_json(void) {
    const char *search_json =
        "{"
        "  \"contents\": {\"twoColumnSearchResultsRenderer\": {\"primaryContents\": {\"sectionListRenderer\": {\"contents\": ["
        "    {\"itemSectionRenderer\": {\"contents\": ["
        "      {\"videoRenderer\": {"
        "        \"videoId\": \"vid00000001\","
        "        \"title\": {\"runs\": [{\"text\": \"Legacy Video\"}]},"
        "        \"ownerText\": {\"runs\": [{\"text\": \"Ch One\", \"navigationEndpoint\": {\"browseEndpoint\": {\"browseId\": \"UC111\"}}}]},"
        "        \"channelThumbnailSupportedRenderers\": {\"channelThumbnailWithLinkRenderer\": {\"thumbnail\": {\"thumbnails\": [{\"url\": \"https://yt3.googleusercontent.com/ch-one\"}]}}},"
        "        \"lengthText\": {\"simpleText\": \"12:34\"},"
        "        \"shortViewCountText\": {\"simpleText\": \"10K views\"},"
        "        \"publishedTimeText\": {\"simpleText\": \"2 days ago\"},"
        "        \"badges\": [{\"metadataBadgeRenderer\": {\"style\": \"BADGE_STYLE_TYPE_LIVE_NOW\"}}]"
        "      }},"
        "      {\"channelRenderer\": {"
        "        \"channelId\": \"UC2222222222\","
        "        \"title\": {\"simpleText\": \"Channel Two\"},"
        "        \"subscriberCountText\": {\"simpleText\": \"50K subscribers\"}"
        "      }},"
        "      {\"lockupViewModel\": {"
        "        \"contentId\": \"PL999888\","
        "        \"contentType\": \"LOCKUP_CONTENT_TYPE_PLAYLIST\","
        "        \"metadata\": {\"lockupMetadataViewModel\": {"
        "          \"title\": {\"content\": \"Modern Playlist Lockup\"},"
        "          \"metadata\": {\"contentMetadataViewModel\": {\"metadataRows\": ["
        "            {\"metadataParts\": [{\"text\": {\"content\": \"Creator X\"}}, {\"text\": {\"content\": \"25 videos\"}}]}"
        "          ]}}"
        "        }},"
        "        \"contentImage\": {\"collectionThumbnailViewModel\": {\"primaryThumbnail\": {\"thumbnailViewModel\": {"
        "          \"image\": {\"sources\": [{\"url\": \"//i.ytimg.com/vi/abc/mqdefault.jpg\"}]},"
        "          \"overlays\": [{\"thumbnailOverlayBadgeViewModel\": {\"thumbnailBadges\": [{\"thumbnailBadgeViewModel\": {\"text\": \"25\"}}]}}]"
        "        }}}}"
        "      }},"
        "      {\"lockupViewModel\": {"
        "        \"contentId\": \"UCAVATAR123\","
        "        \"contentType\": \"LOCKUP_CONTENT_TYPE_CHANNEL\","
        "        \"metadata\": {\"lockupMetadataViewModel\": {"
        "          \"title\": {\"content\": \"Kurzgesagt\"},"
        "          \"image\": {\"decoratedAvatarViewModel\": {\"avatar\": {\"avatarViewModel\": {"
        "            \"image\": {\"sources\": [{\"url\": \"//yt3.googleusercontent.com/kurzgesagt\"}]}}}}}"
        "        }},"
        "        \"contentImage\": {\"thumbnailViewModel\": {\"image\": {\"sources\": [{\"url\": \"//i.ytimg.com/vi/fallback/mqdefault.jpg\"}]}}}"
        "      }}"
        "    ]}},"
        "    {\"continuationItemRenderer\": {\"continuationEndpoint\": {\"continuationCommand\": {\"token\": \"CONT_TOK_1\"}}}}"
        "  ]}}}}"
        "}";

    MediaList ml;
    media_list_init(&ml);
    char err[128] = {0};
    assert(innertube_parse_search_json(search_json, strlen(search_json), &ml, err, sizeof(err)));
    assert(ml.count == 4);
    assert(ml.items[0].kind == ITEM_VIDEO && strcmp(ml.items[0].id, "vid00000001") == 0);
    assert(strcmp(ml.items[0].title, "Legacy Video") == 0);
    assert(strcmp(ml.items[0].author_id, "UC111") == 0);
    assert(strcmp(ml.items[0].author_thumbnail_url, "https://yt3.googleusercontent.com/ch-one") == 0);
    assert(ml.items[0].view_count_text && strcmp(ml.items[0].view_count_text, "10K views") == 0);
    assert(ml.items[0].published_text && strcmp(ml.items[0].published_text, "2 days ago") == 0);
    assert(ml.items[0].is_live == true);

    assert(ml.items[1].kind == ITEM_CHANNEL && strcmp(ml.items[1].id, "UC2222222222") == 0);
    assert(ml.items[2].kind == ITEM_PLAYLIST && strcmp(ml.items[2].id, "PL999888") == 0);
    assert(strcmp(ml.items[2].title, "Modern Playlist Lockup") == 0);
    assert(ml.items[2].author && strcmp(ml.items[2].author, "Creator X") == 0);
    assert(ml.items[2].view_count_text && strcmp(ml.items[2].view_count_text, "25 videos") == 0);
    assert(strcmp(ml.items[2].thumbnail_url, "https://i.ytimg.com/vi/abc/mqdefault.jpg") == 0);
    assert(ml.items[3].kind == ITEM_CHANNEL && !strcmp(ml.items[3].id, "UCAVATAR123"));
    assert(!strcmp(ml.items[3].title, "Kurzgesagt"));
    assert(!strcmp(ml.items[3].thumbnail_url, "https://yt3.googleusercontent.com/kurzgesagt"));
    assert(ml.continuation_token && strcmp(ml.continuation_token, "CONT_TOK_1") == 0);
    media_list_free(&ml);

    /* Continuation search JSON */
    const char *cont_json =
        "{\"onResponseReceivedCommands\": [{\"appendContinuationItemsAction\": {\"continuationItems\": ["
        "  {\"videoRenderer\": {\"videoId\": \"vid00000002\", \"title\": {\"simpleText\": \"Page 2 Video\"}}}"
        "]}}]}";
    media_list_init(&ml);
    assert(innertube_parse_search_json(cont_json, strlen(cont_json), &ml, err, sizeof(err)));
    assert(ml.count == 1 && strcmp(ml.items[0].id, "vid00000002") == 0);
    media_list_free(&ml);

    /* Browse playlist JSON */
    const char *browse_json =
        "{"
        "  \"header\": {\"playlistHeaderRenderer\": {\"title\": {\"simpleText\": \"My Fav Mix\"}}},"
        "  \"contents\": {\"twoColumnBrowseResultsRenderer\": {\"tabs\": [{\"tabRenderer\": {\"selected\": true, \"content\": {"
        "    \"sectionListRenderer\": {\"contents\": [{\"itemSectionRenderer\": {\"contents\": [{\"playlistVideoListRenderer\": {\"contents\": ["
        "      {\"playlistVideoRenderer\": {\"videoId\": \"pv111\", \"title\": {\"runs\": [{\"text\": \"Track 1\"}]}, \"lengthText\": {\"simpleText\": \"3:45\"}}}"
        "    ]}} ]}} ]}"
        "  }}}]}}"
        "}";
    media_list_init(&ml);
    assert(innertube_parse_browse_json(browse_json, strlen(browse_json), &ml, err, sizeof(err)));
    assert(ml.heading && strcmp(ml.heading, "My Fav Mix") == 0);
    assert(ml.count == 1 && strcmp(ml.items[0].id, "pv111") == 0);
    media_list_free(&ml);

    /* Next JSON */
    const char *next_json =
        "{"
        "  \"contents\": {\"twoColumnWatchNextResults\": {"
        "    \"results\": {\"results\": {\"contents\": ["
        "      {\"videoPrimaryInfoRenderer\": {"
        "        \"title\": {\"runs\": [{\"text\": \"Main Title\"}]},"
        "        \"viewCount\": {\"videoViewCountRenderer\": {\"viewCount\": {\"simpleText\": \"1,234 views\"}}},"
        "        \"dateText\": {\"simpleText\": \"Jul 8, 2026\"}"
        "      }},"
        "      {\"videoSecondaryInfoRenderer\": {"
        "        \"owner\": {\"videoOwnerRenderer\": {\"title\": {\"runs\": [{\"text\": \"OwnerName\", \"navigationEndpoint\": {\"browseEndpoint\": {\"browseId\": \"UCOWNER\"}}}]}, \"thumbnail\": {\"thumbnails\": [{\"url\": \"https://yt3.googleusercontent.com/owner\"}]}}},"
        "        \"attributedDescription\": {\"content\": \"Full description text here.\"}"
        "      }}"
        "    ]}},"
        "    \"secondaryResults\": {\"secondaryResults\": {\"results\": ["
        "      {\"compactVideoRenderer\": {\"videoId\": \"rec01\", \"title\": {\"simpleText\": \"Rec One\"}}},"
        "      {\"lockupViewModel\": {\"contentId\": \"rec02\", \"contentType\": \"LOCKUP_CONTENT_TYPE_VIDEO\", \"metadata\": {\"lockupMetadataViewModel\": {\"title\": {\"content\": \"Rec Two\"}}}}}"
        "    ]}}"
        "  }}"
        "}";
    MediaItem det = {0};
    media_list_init(&ml);
    assert(innertube_parse_next_json(next_json, strlen(next_json), "main01", &det, &ml, err, sizeof(err)));
    assert(strcmp(det.title, "Main Title") == 0);
    assert(strcmp(det.author, "OwnerName") == 0);
    assert(strcmp(det.author_id, "UCOWNER") == 0);
    assert(strcmp(det.author_thumbnail_url, "https://yt3.googleusercontent.com/owner") == 0);
    MediaItem merged = {.kind=ITEM_VIDEO};
    media_item_merge_details(&merged, &det);
    assert(merged.author_thumbnail_url != det.author_thumbnail_url);
    assert(!strcmp(merged.author_thumbnail_url, "https://yt3.googleusercontent.com/owner"));
    media_item_free_fields(&merged);
    assert(strcmp(det.description, "Full description text here.") == 0);
    assert(ml.count == 2);
    assert(strcmp(ml.items[0].id, "rec01") == 0);
    assert(strcmp(ml.items[1].id, "rec02") == 0);
    media_item_free_fields(&det);
    media_list_free(&ml);
}

static void test_shared_video_renderer_fields(void) {
    const char *search_json =
        "{\"contents\":{\"twoColumnSearchResultsRenderer\":{\"primaryContents\":{"
        "\"sectionListRenderer\":{\"contents\":[{\"itemSectionRenderer\":{\"contents\":["
        "{\"videoRenderer\":{"
        "\"videoId\":\"main-shared\","
        "\"title\":{\"runs\":[{\"text\":\"Main title\"}]},"
        "\"ownerText\":{\"runs\":[{\"text\":\"Preferred owner\",\"navigationEndpoint\":{\"browseEndpoint\":{\"browseId\":\"UC_PREFERRED\"}}}]},"
        "\"longBylineText\":{\"runs\":[{\"text\":\"Fallback owner\"}]},"
        "\"shortBylineText\":{\"runs\":[{\"text\":\"Short owner\"}]},"
        "\"channelThumbnailSupportedRenderers\":{\"channelThumbnailWithLinkRenderer\":{\"thumbnail\":{\"thumbnails\":[{\"url\":\"https://yt3.googleusercontent.com/shared-author\"}]}}},"
        "\"shortViewCountText\":{\"simpleText\":\"4.2K watching\"},"
        "\"viewCountText\":{\"simpleText\":\"10K views\"},"
        "\"publishedTimeText\":{\"simpleText\":\"yesterday\"},"
        "\"detailedMetadataSnippets\":[{\"snippetText\":{\"runs\":[{\"text\":\"Description fallback\"}]}}],"
        "\"badges\":[{\"metadataBadgeRenderer\":{\"style\":\"BADGE_STYLE_TYPE_MEMBERS_ONLY\"}}],"
        "\"thumbnailOverlays\":[{\"thumbnailOverlayTimeStatusRenderer\":{\"style\":\"SHORTS\"}}]"
        "}}]}}]}}}}}";
    const char *browse_json =
        "{\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"selected\":true,\"content\":{"
        "\"sectionListRenderer\":{\"contents\":[{\"itemSectionRenderer\":{\"contents\":[{\"playlistVideoListRenderer\":{\"contents\":["
        "{\"playlistVideoRenderer\":{"
        "\"videoId\":\"playlist-shared\","
        "\"title\":{\"simpleText\":\"Playlist title\"},"
        "\"ownerText\":{\"runs\":[{\"text\":\"Wrong owner\"}]},"
        "\"longBylineText\":{\"runs\":[{\"text\":\"Also wrong owner\"}]},"
        "\"shortBylineText\":{\"runs\":[{\"text\":\"Playlist owner\",\"navigationEndpoint\":{\"browseEndpoint\":{\"browseId\":\"UC_SHORT\"}}}]},"
        "\"channelThumbnailSupportedRenderers\":{\"channelThumbnailWithLinkRenderer\":{\"thumbnail\":{\"thumbnails\":[{\"url\":\"https://yt3.googleusercontent.com/shared-author\"}]}}},"
        "\"shortViewCountText\":{\"simpleText\":\"9K views\"},"
        "\"publishedTimeText\":{\"simpleText\":\"last week\"},"
        "\"descriptionSnippet\":{\"simpleText\":\"Must remain unset\"},"
        "\"badges\":[{\"metadataBadgeRenderer\":{\"style\":\"BADGE_STYLE_TYPE_LIVE_NOW\"}},{\"metadataBadgeRenderer\":{\"style\":\"BADGE_STYLE_TYPE_MEMBERS_ONLY\"}}],"
        "\"thumbnailOverlays\":[{\"thumbnailOverlayTimeStatusRenderer\":{\"style\":\"SHORTS\",\"text\":{\"simpleText\":\"0:15\"}}}],"
        "\"thumbnail\":{\"thumbnails\":[{\"url\":\"https://img.youtube.com/playlist-thumb\"}]}"
        "}},"
        "{\"playlistVideoRenderer\":{\"videoId\":\"playlist-live\",\"title\":{\"simpleText\":\"Live fallback\"},\"shortBylineText\":{\"simpleText\":\"Live owner\"},\"badges\":[{\"metadataBadgeRenderer\":{\"style\":\"BADGE_STYLE_TYPE_LIVE_NOW\"}}]}}"
        "]}}]}}]}}}}]}}}";

    MediaList list;
    char err[128] = {0};
    media_list_init(&list);
    assert(innertube_parse_search_json(search_json, strlen(search_json), &list, err, sizeof(err)));
    assert(list.count == 1);
    const MediaItem *main = &list.items[0];
    assert(main->kind == ITEM_VIDEO && strcmp(main->id, "main-shared") == 0);
    assert(strcmp(main->title, "Main title") == 0);
    assert(strcmp(main->author, "Preferred owner") == 0);
    assert(strcmp(main->author_id, "UC_PREFERRED") == 0);
    assert(strcmp(main->author_thumbnail_url, "https://yt3.googleusercontent.com/shared-author") == 0);
    assert(strcmp(main->view_count_text, "4.2K watching") == 0);
    assert(strcmp(main->published_text, "yesterday") == 0);
    assert(strcmp(main->description, "Description fallback") == 0);
    assert(main->is_live && main->is_members_only && main->is_short);
    assert(strcmp(main->duration_text, "LIVE") == 0);
    assert(strcmp(main->thumbnail_url, "https://i.ytimg.com/vi/main-shared/mqdefault.jpg") == 0);
    media_list_free(&list);

    media_list_init(&list);
    assert(innertube_parse_browse_json(browse_json, strlen(browse_json), &list, err, sizeof(err)));
    assert(list.count == 2);
    const MediaItem *playlist = &list.items[0];
    assert(playlist->kind == ITEM_VIDEO && strcmp(playlist->id, "playlist-shared") == 0);
    assert(strcmp(playlist->title, "Playlist title") == 0);
    assert(strcmp(playlist->author, "Playlist owner") == 0);
    assert(strcmp(playlist->author_id, "UC_SHORT") == 0);
    assert(strcmp(playlist->author_thumbnail_url, "https://yt3.googleusercontent.com/shared-author") == 0);
    assert(playlist->view_count_text == NULL && playlist->published_text == NULL && playlist->description == NULL);
    assert(playlist->is_live && playlist->is_members_only && playlist->is_short);
    assert(strcmp(playlist->duration_text, "0:15") == 0);
    assert(strcmp(playlist->thumbnail_url, "https://img.youtube.com/playlist-thumb") == 0);
    assert(strcmp(list.items[1].duration_text, "LIVE") == 0);
    assert(strcmp(list.items[1].thumbnail_url, "https://i.ytimg.com/vi/playlist-live/mqdefault.jpg") == 0);
    media_list_free(&list);
}

static void test_channel_browse_shapes(void) {
    /* Minimal public response shapes; all IDs and commands are synthetic. */
    const char *search =
        "{\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":["
        "{\"tabRenderer\":{\"content\":{\"richGridRenderer\":{\"contents\":["
        "{\"videoRenderer\":{\"videoId\":\"unselected\"}}]}}}},"
        "{\"expandableTabRenderer\":{\"selected\":true,\"content\":{\"sectionListRenderer\":{\"contents\":["
        "{\"itemSectionRenderer\":{\"contents\":[{\"videoRenderer\":{\"videoId\":\"match\",\"title\":{\"simpleText\":\"Match\"}}}]}},"
        "{\"continuationItemRenderer\":{\"continuationEndpoint\":{\"continuationCommand\":{\"token\":\"search-page\"}}}}]}}}}]}}}";
    const char *playlists =
        "{\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"selected\":true,"
        "\"content\":{\"sectionListRenderer\":{\"contents\":[{\"itemSectionRenderer\":{\"contents\":[{\"gridRenderer\":{\"items\":["
        "{\"lockupViewModel\":{\"contentType\":\"LOCKUP_CONTENT_TYPE_PLAYLIST\",\"contentId\":\"VLPLfixture\","
        "\"metadata\":{\"lockupMetadataViewModel\":{\"title\":{\"content\":\"Playlist\"}}},"
        "\"contentImage\":{\"collectionThumbnailViewModel\":{\"primaryThumbnail\":{\"thumbnailViewModel\":{"
        "\"image\":{\"sources\":[{\"url\":\"https://example.com/playlist.jpg\"}]}}}}}}}"
        "]}}]}}]}}}}]}}}";
    const char *reload =
        "{\"onResponseReceivedActions\":[{\"reloadContinuationItemsCommand\":{\"continuationItems\":["
        "{\"chipBarViewModel\":{\"chips\":[{\"chipViewModel\":{\"tapCommand\":{\"innertubeCommand\":{"
        "\"continuationCommand\":{\"token\":\"sort-command-not-a-page\"}}}}}]}}]}},"
        "{\"reloadContinuationItemsCommand\":{\"continuationItems\":["
        "{\"richItemRenderer\":{\"content\":{\"lockupViewModel\":{\"contentId\":\"ordered-first\",\"contentType\":\"LOCKUP_CONTENT_TYPE_VIDEO\"}}}},"
        "{\"videoRenderer\":{\"videoId\":\"ordered-second\"}},"
        "{\"continuationItemViewModel\":{\"continuationCommand\":{\"innertubeCommand\":{\"continuationCommand\":{\"token\":\"grid-page\"}}}}}"
        "]}}]}";
    const char *append =
        "{\"onResponseReceivedEndpoints\":[{\"appendContinuationItemsAction\":{\"continuationItems\":["
        "{\"videoRenderer\":{\"videoId\":\"next-video\"}},"
        "{\"continuationItemViewModel\":{\"continuationCommand\":{\"innertubeCommand\":{\"continuationCommand\":{\"token\":\"next-page\"}}}}}"
        "]}}]}";
    const char *malformed =
        "{\"onResponseReceivedCommands\":[{\"reloadContinuationItemsCommand\":{\"continuationItems\":["
        "{\"continuationItemViewModel\":{\"continuationCommand\":null}},"
        "{\"continuationItemRenderer\":{\"continuationEndpoint\":{\"continuationCommand\":{\"token\":42}}}}]}}]}";
    MediaList list = {0}; char err[256] = {0};
    assert(innertube_parse_browse_json(search, strlen(search), &list, err, sizeof(err)));
    assert(list.count == 1 && !strcmp(list.items[0].id, "match"));
    assert(!strcmp(list.continuation_token, "search-page"));
    media_list_free(&list);
    assert(innertube_parse_browse_json(playlists, strlen(playlists), &list, err, sizeof(err)));
    assert(list.count == 1 && list.items[0].kind == ITEM_PLAYLIST);
    assert(!strcmp(list.items[0].id, "PLfixture") && !strcmp(list.items[0].title, "Playlist"));
    assert(!strcmp(list.items[0].thumbnail_url, "https://example.com/playlist.jpg"));
    media_list_free(&list);
    assert(innertube_parse_browse_json(reload, strlen(reload), &list, err, sizeof(err)));
    assert(list.count == 2 && !strcmp(list.items[0].id, "ordered-first"));
    assert(!strcmp(list.items[1].id, "ordered-second") && !strcmp(list.continuation_token, "grid-page"));
    media_list_free(&list);
    assert(innertube_parse_browse_json(append, strlen(append), &list, err, sizeof(err)));
    assert(list.count == 1 && !strcmp(list.continuation_token, "next-page"));
    media_list_free(&list);
    assert(innertube_parse_browse_json(malformed, strlen(malformed), &list, err, sizeof(err)));
    assert(!list.count && !list.continuation_token);
    media_list_free(&list);
}

static void test_browse_alerts_and_ytdlp_title(void) {
    char err[256] = {0};
    MediaList ml;

    /* ERROR alert with no contents: parse fails and surfaces the alert text */
    const char *alert_err_json =
        "{"
        "  \"alerts\": [{\"alertRenderer\": {"
        "    \"type\": \"ERROR\","
        "    \"text\": {\"runs\": [{\"text\": \"This playlist type is \"}, {\"text\": \"unviewable.\"}]}"
        "  }}]"
        "}";
    media_list_init(&ml);
    err[0] = '\0';
    assert(!innertube_parse_browse_json(alert_err_json, strlen(alert_err_json), &ml, err, sizeof(err)));
    assert(ml.count == 0);
    assert(strstr(err, "unviewable") != NULL);
    media_list_free(&ml);

    /* ERROR alert with simpleText form */
    const char *alert_simple_json =
        "{"
        "  \"alerts\": [{\"alertRenderer\": {"
        "    \"type\": \"ERROR\","
        "    \"text\": {\"simpleText\": \"This playlist is private.\"}"
        "  }}]"
        "}";
    media_list_init(&ml);
    err[0] = '\0';
    assert(!innertube_parse_browse_json(alert_simple_json, strlen(alert_simple_json), &ml, err, sizeof(err)));
    assert(strcmp(err, "This playlist is private.") == 0);
    media_list_free(&ml);

    /* INFO alert: parse behavior unchanged (success, empty list, no error) */
    const char *alert_info_json =
        "{"
        "  \"alerts\": [{\"alertRenderer\": {"
        "    \"type\": \"INFO\","
        "    \"text\": {\"runs\": [{\"text\": \"Some info message\"}]}"
        "  }}]"
        "}";
    media_list_init(&ml);
    err[0] = '\0';
    assert(innertube_parse_browse_json(alert_info_json, strlen(alert_info_json), &ml, err, sizeof(err)));
    assert(ml.count == 0);
    assert(err[0] == '\0');
    media_list_free(&ml);

    /* ERROR alert plus valid contents: items win, parse succeeds, no error */
    const char *alert_with_items_json =
        "{"
        "  \"alerts\": [{\"alertRenderer\": {"
        "    \"type\": \"ERROR\","
        "    \"text\": {\"simpleText\": \"Partial failure\"}"
        "  }}],"
        "  \"contents\": {\"twoColumnBrowseResultsRenderer\": {\"tabs\": [{\"tabRenderer\": {\"selected\": true, \"content\": {"
        "    \"richGridRenderer\": {\"contents\": ["
        "      {\"richItemRenderer\": {\"content\": {\"videoRenderer\": {\"videoId\": \"avc01\", \"title\": {\"simpleText\": \"Alert Content Video\"}}}}}"
        "    ]}"
        "  }}}]}}"
        "}";
    media_list_init(&ml);
    err[0] = '\0';
    assert(innertube_parse_browse_json(alert_with_items_json, strlen(alert_with_items_json), &ml, err, sizeof(err)));
    assert(ml.count == 1);
    assert(strcmp(ml.items[0].id, "avc01") == 0);
    assert(err[0] == '\0');
    media_list_free(&ml);

    /* yt-dlp JSON with root title: heading adopted when NULL */
    const char *ytdlp_title_json =
        "{"
        "  \"title\": \"Mix - Seed Artist - Seed Song\","
        "  \"entries\": ["
        "    {\"id\": \"mix01\", \"title\": \"Mix Entry One\"},"
        "    {\"id\": \"mix02\", \"title\": \"Mix Entry Two\"}"
        "  ]"
        "}";
    media_list_init(&ml);
    assert(innertube_parse_ytdlp_json(ytdlp_title_json, strlen(ytdlp_title_json), &ml));
    assert(ml.count == 2);
    assert(ml.heading && strcmp(ml.heading, "Mix - Seed Artist - Seed Song") == 0);
    media_list_free(&ml);

    /* Pre-set heading is not overridden */
    media_list_init(&ml);
    ml.heading = tt_strdup("Preset Heading");
    assert(innertube_parse_ytdlp_json(ytdlp_title_json, strlen(ytdlp_title_json), &ml));
    assert(ml.heading && strcmp(ml.heading, "Preset Heading") == 0);
    media_list_free(&ml);

    /* yt-dlp JSON without root title: no heading fabricated */
    const char *ytdlp_no_title_json =
        "{\"entries\": [{\"id\": \"nt01\", \"title\": \"No Title Entry\"}]}";
    media_list_init(&ml);
    assert(innertube_parse_ytdlp_json(ytdlp_no_title_json, strlen(ytdlp_no_title_json), &ml));
    assert(ml.heading == NULL);
    media_list_free(&ml);
}

static void test_rss_and_feed_filtering(void) {
    const char *xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<feed>"
        "  <entry>"
        "    <yt:videoId>newVid1</yt:videoId>"
        "    <title>New &amp; Shiny &lt;1&gt;</title>"
        "    <author><name>Ch&#39;s Name</name></author>"
        "    <yt:channelId>UC_A</yt:channelId>"
        "    <updated>2026-07-10T12:00:00+00:00</updated>"
        "    <published>2026-07-08T10:00:00+00:00</published>"
        "    <media:group>"
        "      <media:description>Desc &quot;A&quot;</media:description>"
        "      <media:thumbnail url=\"https://i.ytimg.com/vi/newVid1/hqdefault.jpg\"/>"
        "      <media:community><media:statistics views=\"4200\"/></media:community>"
        "    </media:group>"
        "  </entry>"
        "  <entry>"
        "    <yt:videoId>oldVid2</yt:videoId>"
        "    <title>Old Video</title>"
        "    <author><name>Ch B</name></author>"
        "    <yt:channelId>UC_B</yt:channelId>"
        "    <published>2026-01-01T00:00:00+00:00</published>"
        "  </entry>"
        "  <entry>"
        "    <yt:videoId>newerVid3</yt:videoId>"
        "    <title>Newer Video</title>"
        "    <author><name>Ch C</name></author>"
        "    <yt:channelId>UC_C</yt:channelId>"
        "    <published>2026-07-09T10:00:00+00:00</published>"
        "  </entry>"
        "  <entry>"
        "    <yt:videoId>newVid1</yt:videoId>"
        "    <title>Duplicate</title>"
        "    <published>2026-07-08T10:00:00+00:00</published>"
        "  </entry>"
        "  <entry>"
        "    <yt:videoId>oldVid2</yt:videoId>"
        "    <title>First surviving copy</title>"
        "    <published>2026-07-08T10:00:00+00:00</published>"
        "  </entry>"
        "  <entry>"
        "    <yt:videoId>undatedZ</yt:videoId>"
        "    <title>Updated only</title>"
        "    <updated>2026-07-10T12:00:00+00:00</updated>"
        "  </entry>"
        "  <entry><yt:videoId>undatedA</yt:videoId><title>No dates</title></entry>"
        "</feed>";

    MediaList ml;
    media_list_init(&ml);
    assert(innertube_parse_rss_xml(xml, strlen(xml), &ml, 15));
    assert(ml.count == 7);
    assert(strcmp(ml.items[0].title, "New & Shiny <1>") == 0);
    assert(strcmp(ml.items[0].author, "Ch's Name") == 0);
    assert(strcmp(ml.items[0].description, "Desc \"A\"") == 0);
    assert(strcmp(ml.items[0].view_count_text, "4200 views") == 0);
    int64_t published = 0;
    assert(tt_parse_iso8601_utc("2026-07-08T10:00:00Z", &published));
    assert(ml.items[0].published_epoch == published && ml.items[5].published_epoch == 0);

    int64_t now_ep = 0;
    assert(tt_parse_iso8601_utc("2026-07-10T00:00:00Z", &now_ep));
    int64_t max_age = 0;
    assert(tt_parse_age_seconds("1 month", &max_age));

    innertube_filter_and_sort_feed(&ml, now_ep, max_age);
    const char *const expected[] = {"newerVid3", "newVid1", "oldVid2", "undatedZ", "undatedA"};
    assert(ml.count == sizeof(expected) / sizeof(expected[0]));
    for (size_t i = 0; i < ml.count; i++) assert(strcmp(ml.items[i].id, expected[i]) == 0);
    assert(strcmp(ml.items[1].title, "New & Shiny <1>") == 0);
    assert(strcmp(ml.items[2].title, "First surviving copy") == 0);
    MediaItem live_unknown = {.id = "liveZ", .is_live = true};
    MediaItem live_dated = {.id = "liveA", .is_live = true, .published_epoch = published};
    MediaItem live_expired = {.id = "liveExpired", .is_live = true, .published_epoch = 1};
    assert(media_list_append_copy(&ml, &live_unknown));
    assert(media_list_append_copy(&ml, &live_dated));
    assert(media_list_append_copy(&ml, &live_expired));
    innertube_filter_and_sort_feed(&ml, now_ep, max_age);
    assert(ml.count == 2 + sizeof(expected) / sizeof(expected[0]));
    assert(strcmp(ml.items[0].id, "liveZ") == 0 && strcmp(ml.items[1].id, "liveA") == 0);
    for (size_t i = 2; i < ml.count; i++) assert(strcmp(ml.items[i].id, expected[i - 2]) == 0);
    media_list_free(&ml);
}

static void test_config_theme_and_keybindings(void) {
    /* Load sample custom theme directly (has comments & trailing comma!) */
    Theme custom_theme;
    theme_init_builtin(&custom_theme, "yuuka");
    assert(theme_load_file(&custom_theme, "examples/sample_theme.json"));
    assert(custom_theme.base.fg.r == 156 && custom_theme.base.fg.g == 178 && custom_theme.base.fg.b == 168);
    assert(custom_theme.base.bg.r == 16 && custom_theme.base.bg.g == 24 && custom_theme.base.bg.b == 21);
    assert(theme_contrast_ratio(custom_theme.text_normal.fg, custom_theme.text_normal.bg) >= 4.5);

    /* Temporary config directory */
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_cfg", tmpdir, sizeof(tmpdir));

    char cfg_file[PATH_MAX + 32];
    snprintf(cfg_file, sizeof(cfg_file), "%s/tuitube.json", tmpdir);
    const char *cfg_json =
        "{\n"
        "  // comment allowed\n"
        "  \"font_size\": 99,\n"
        "  \"thumb_size\": 108,\n"
        "  \"playlist_width\": 420,\n"
        "  \"theme\": \"dark\",\n"
        "  \"max_feed_age\": \"2 weeks\",\n"
        "  \"key_bindings\": [\n"
        "    {\"action\": \"set_light_theme\", \"mod\": \"\", \"key\": \"F2\"},\n"
        "    {\"action\": \"clear_thumbnail_cache\", \"mod\": \"CTRL-ALT\", \"key\": \"C\"},\n"
        "  ],\n"
        "}\n";
    assert(tt_write_file_atomic(cfg_file, cfg_json, strlen(cfg_json)));

    TuiTubeConfig cfg;
    assert(config_load(&cfg, tmpdir));
    assert(cfg.font_size == 48); /* clamped */
    assert(cfg.thumb_size == 108);
    assert(cfg.playlist_width == 420);
    assert(strcmp(cfg.theme_name, "dark") == 0);
    assert(cfg.max_feed_age_sec == 14 * 86400);

    assert(config_match_keybinding(&cfg, 0, XKB_KEY_F2) == ACT_SET_LIGHT_THEME);
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL | TT_MOD_ALT, XKB_KEY_c) == ACT_CLEAR_THUMBNAIL_CACHE);
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL, XKB_KEY_q) == ACT_QUIT);

    config_free(&cfg);
    test_unlink_file(cfg_file);
    test_rmdir(tmpdir);
}

static void test_asset_lookup_portable_contract(void) {
    char dir[PATH_MAX],exe[PATH_MAX];test_make_temp_dir("tuitube_assets",dir,sizeof(dir));
    assert(tt_get_exe_dir(exe,sizeof(exe)));
#ifdef _WIN32
    const char *name="test_runner.exe";
#else
    const char *name="test_runner";
#endif
    TuiTubeConfig cfg;config_init_defaults(&cfg);snprintf(cfg.config_dir,sizeof(cfg.config_dir),"%s",dir);
    char *expected=tt_path_join(exe,name),*local=tt_path_join(dir,name);
    assert(tt_file_exists(expected));
    char *resolved=config_resolve_asset_path(&cfg,name);assert(test_same_file_path(resolved,expected));free(resolved);
    cfg.portable_mode=true;resolved=config_resolve_asset_path(&cfg,name);
    assert(!strcmp(resolved,local) && !tt_file_exists(resolved));free(resolved);
    assert(tt_write_file_atomic(local,"asset",5));
    for(int portable=0;portable<2;portable++) {
        cfg.portable_mode=portable;resolved=config_resolve_asset_path(&cfg,name);
        assert(test_same_file_path(resolved,local));free(resolved);
    }
    test_unlink_file(local);free(local);free(expected);config_free(&cfg);test_rmdir(dir);
}

#ifndef _WIN32
/* Invoked from a copied executable so marker/fallback probes touch only /tmp. */
static void test_lookup_profile(const char *dir) {
    assert(setenv("XDG_CONFIG_HOME",dir,1)==0 && setenv("XDG_CACHE_HOME",dir,1)==0);
    char *standard_dir=tt_path_join(dir,"tuitube"),*explicit_dir=tt_path_join(dir,"explicit");
    char *standard=tt_path_join(standard_dir,"tuitube.json"),*fallback=tt_path_join(dir,"tuitube.json");
    char *override=tt_path_join(dir,"override.json"),*marker=tt_path_join(dir,"tuitube_portable_mode.txt");
    char *explicit_file=tt_path_join(explicit_dir,"tuitube.json");
    TuiTubeConfig cfg;
    assert(config_load(&cfg,NULL) && cfg.source_kind==CONFIG_SOURCE_DEFAULTS);config_free(&cfg);
    const char *raw="{\"font_size\":18}";
    assert(tt_write_file_atomic(fallback,raw,strlen(raw)));
    assert(config_load(&cfg,NULL) && cfg.source_kind==CONFIG_SOURCE_FALLBACK && cfg.font_size==18);
    assert(!strcmp(cfg.config_dir,standard_dir));config_free(&cfg);
    raw="{\"font_size\":19}";assert(tt_write_file_atomic(standard,raw,strlen(raw)));
    assert(config_load_from(&cfg,NULL,override) && cfg.source_kind==CONFIG_SOURCE_STANDARD && cfg.font_size==19);
    config_free(&cfg);
    assert(tt_write_file_atomic(override,"{broken",7));
    assert(!config_load_from(&cfg,NULL,override) && cfg.source_kind==CONFIG_SOURCE_OVERRIDE);
    config_free(&cfg);
    raw="{\"font_size\":20}";assert(tt_write_file_atomic(override,raw,strlen(raw)));
    assert(config_load_from(&cfg,NULL,override) && cfg.source_kind==CONFIG_SOURCE_OVERRIDE && cfg.font_size==20);
    assert(!strcmp(cfg.config_file_dir,dir) && !strcmp(cfg.config_dir,standard_dir));
    char *asset=config_resolve_asset_path(&cfg,"tuitube.json");assert(!strcmp(asset,fallback));free(asset);config_free(&cfg);
    assert(tt_write_file_atomic(standard,"{broken",7));
    assert(!config_load(&cfg,NULL) && cfg.source_kind==CONFIG_SOURCE_STANDARD);config_free(&cfg);
    assert(tt_write_file_atomic(marker,"",0));
    assert(config_load(&cfg,NULL) && cfg.source_kind==CONFIG_SOURCE_PORTABLE && cfg.font_size==18 && cfg.portable_mode);
    char *portable_cache=tt_path_join(dir,"cache/thumbs");
    assert(!strcmp(cfg.config_dir,dir) && !strcmp(cfg.cache_dir,portable_cache));config_free(&cfg);
    assert(tt_mkdir_p(explicit_dir,0755));raw="{\"font_size\":21}";
    assert(tt_write_file_atomic(explicit_file,raw,strlen(raw)));
    assert(config_load(&cfg,explicit_dir) && cfg.source_kind==CONFIG_SOURCE_EXPLICIT && cfg.font_size==21 && !cfg.portable_mode);
    config_free(&cfg);
    assert(!config_load_from(&cfg,NULL,explicit_dir) && cfg.source_invalid && cfg.source_kind==CONFIG_SOURCE_OVERRIDE);
    config_free(&cfg);
    assert(unlink(standard)==0 && unlink(fallback)==0 && unlink(override)==0 && unlink(marker)==0 && unlink(explicit_file)==0);
    char *standard_cache=tt_path_join(standard_dir,"thumbs"),*cache_dir=tt_path_join(dir,"cache");
    assert(rmdir(standard_cache)==0 && rmdir(standard_dir)==0 && rmdir(portable_cache)==0 && rmdir(cache_dir)==0 && rmdir(explicit_dir)==0);
    free(standard_cache);free(cache_dir);free(portable_cache);free(standard_dir);free(explicit_dir);
    free(standard);free(fallback);free(override);free(marker);free(explicit_file);
}

static void test_config_lookup_precedence(void) {
    char dir[PATH_MAX];test_make_temp_dir("tuitube_lookup",dir,sizeof(dir));
    char *copy=tt_path_join(dir,"probe");size_t len=0;char *bytes=tt_read_file("/proc/self/exe",&len);
    assert(bytes && tt_write_file_atomic(copy,bytes,len) && chmod(copy,0755)==0);free(bytes);
    pid_t child=fork();assert(child>=0);
    if(!child) {execl(copy,copy,"--lookup-contract",dir,(char *)NULL);_exit(127);}
    int status;assert(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0);
    assert(unlink(copy)==0 && rmdir(dir)==0);free(copy);
}
#endif

static void test_binding_vocabulary(void) {
    const struct {const char *name;KeyAction action;} actions[]={
        {"quit",ACT_QUIT},{"play_video",ACT_PLAY_VIDEO},{"play_playlist",ACT_PLAY_PLAYLIST},
        {"download_video",ACT_DOWNLOAD_VIDEO},{"view_user_videos",ACT_VIEW_USER_VIDEOS},
        {"view_recommended_videos",ACT_VIEW_RECOMMENDED_VIDEOS},{"next_page",ACT_NEXT_PAGE},
        {"show_favorites",ACT_SHOW_FAVORITES},{"show_feed",ACT_SHOW_FEED},{"show_history",ACT_SHOW_HISTORY},
        {"navigate_back",ACT_NAV_BACK},{"focus_search_input",ACT_FOCUS_SEARCH_INPUT},
        {"focus_playlist",ACT_FOCUS_PLAYLIST},{"toggle_help",ACT_TOGGLE_HELP},
        {"add_favorites",ACT_ADD_FAVORITES},{"copy_video_url",ACT_COPY_VIDEO_URL},
        {"copy_video_title",ACT_COPY_VIDEO_TITLE},{"copy_video_description",ACT_COPY_VIDEO_DESCRIPTION},
        {"set_dark_theme",ACT_SET_DARK_THEME},{"set_light_theme",ACT_SET_LIGHT_THEME},
        {"set_yuuka_theme",ACT_SET_YUUKA_THEME},{"set_custom_theme",ACT_SET_CUSTOM_THEME},
        {"clear_thumbnail_cache",ACT_CLEAR_THUMBNAIL_CACHE},{"inc_list_size",ACT_INC_LIST_SIZE},
        {"dec_list_size",ACT_DEC_LIST_SIZE}};
    for(size_t i=0;i<sizeof(actions)/sizeof(actions[0]);i++)
        assert(config_action_from_string(actions[i].name)==actions[i].action);
    assert(config_action_from_string("skip_sponsor")==ACT_NONE);
    assert(config_action_from_string("invalid")==ACT_NONE);
    xkb_keysym_t sym;
    for(char c='A';c<='Z';c++) {
        char key[]={c,0};assert(config_key_from_string(key,&sym) && sym==(xkb_keysym_t)c);
        key[0]=c+'a'-'A';assert(config_key_from_string(key,&sym) && sym==(xkb_keysym_t)c);
    }
    for(char c='0';c<='9';c++) {char key[]={c,0};assert(config_key_from_string(key,&sym) && sym==(xkb_keysym_t)c);}
    for(int i=1;i<=12;i++) {char key[16];snprintf(key,sizeof(key),"F%d",i);assert(config_key_from_string(key,&sym) && sym==XKB_KEY_F1+(unsigned)i-1);}
    const char *keys[]={"SPACE","ESCAPE","ENTER","RETURN","TAB","BACKSPACE","INSERT","DELETE",
        "LEFT","RIGHT","UP","DOWN","PAGEUP","PAGEDOWN","HOME","END","'",",","-",".","/","?",";","=","[","]","\\","`"};
    for(size_t i=0;i<sizeof(keys)/sizeof(keys[0]);i++)assert(config_key_from_string(keys[i],&sym));
    const char *invalid[]={"","F0","F13","CTRL","unknown"};
    for(size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++)assert(!config_key_from_string(invalid[i],&sym));
    uint32_t mods;
    assert(config_mods_from_string("",&mods) && !mods);
    assert(config_mods_from_string("cTrL-Shift+alt SUPER",&mods) && mods==(TT_MOD_CTRL|TT_MOD_SHIFT|TT_MOD_ALT|TT_MOD_SUPER));
    assert(!config_mods_from_string("CTRL-META",&mods));
    char dir[PATH_MAX];test_make_temp_dir("tuitube_binding",dir,sizeof(dir));
    char *path=tt_path_join(dir,"tuitube.json");
    const char *raw="{\"key_bindings\":[{\"action\":\"show_feed\",\"mod\":\"CTRL\",\"key\":\"q\"},{\"action\":\"show_history\",\"mod\":\"CTRL\",\"key\":\"Q\"}]}";
    assert(tt_write_file_atomic(path,raw,strlen(raw)));TuiTubeConfig cfg;assert(config_load(&cfg,dir));
    assert(config_match_keybinding(&cfg,TT_MOD_CTRL,XKB_KEY_q)==ACT_SHOW_HISTORY);
    config_free(&cfg);test_unlink_file(path);free(path);test_rmdir(dir);
}

static void test_palette_and_age_contracts(void) {
    char path[PATH_MAX];test_make_temp_file("tuitube_palette",path,sizeof(path));
    Theme t;theme_init_builtin(&t,"dark");
    const char *names[]={"base","text_normal","text_hover","text_pressed","text_selected",
        "elem_normal","elem_hover","elem_pressed","elem_selected","scrollbar_normal",
        "scrollbar_hover","scrollbar_pressed","scrollbar_selected"};
    ThemePair *pairs[]={&t.base,&t.text_normal,&t.text_hover,&t.text_pressed,&t.text_selected,
        &t.elem_normal,&t.elem_hover,&t.elem_pressed,&t.elem_selected,&t.scrollbar_normal,
        &t.scrollbar_hover,&t.scrollbar_pressed,&t.scrollbar_selected};
    char raw[2048]="{/*comments*/";
    for(size_t i=0;i<13;i++) {
        char entry[128];snprintf(entry,sizeof(entry),"\"%s\":[%zu,2,3,4,5,6,7,8],",names[i],i+1);strcat(raw,entry);
    }
    strcat(raw,"}");assert(tt_write_file_atomic(path,raw,strlen(raw)));assert(theme_load_file(&t,path));
    for(size_t i=0;i<13;i++)assert(pairs[i]->fg.r==i+1 && pairs[i]->bg.a==8);
    const char *invalid[]={"[]","null","{broken","{}","{\"base\":[1,2]}"};
    for(size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++) {
        Theme previous=t;assert(tt_write_file_atomic(path,invalid[i],strlen(invalid[i])));
        assert(!theme_load_file(&t,path));assert(!memcmp(&previous,&t,sizeof(t)));
    }
    test_unlink_file(path);assert(!theme_load_file(&t,path));
    int64_t seconds;
    assert(tt_parse_age_seconds(" 2 DAYS ",&seconds) && seconds==2*86400);
    const char *ages[]={"0 days","-1 hour","9223372036854775807 years","1 minute",""};
    for(size_t i=0;i<sizeof(ages)/sizeof(ages[0]);i++)assert(!tt_parse_age_seconds(ages[i],&seconds));
}

static void test_config_defaults_and_wrong_types(void) {
    char dir[PATH_MAX];test_make_temp_dir("tuitube_types",dir,sizeof(dir));
    char *path=tt_path_join(dir,"tuitube.json");
    const char *keys[]={"reuse_player","autoplay","mpv_auto_import","single_click_select","show_extra_metadata","infinite_scroll","save_history","dim_watched_videos","feed_use_rss","allow_hdr","all_codecs","hide_members_only","hide_shorts","feed_hide_shorts","original_titles","language","region","font","player_path","ytdlp_path","video_format","sub_language","theme","theme_path","max_feed_age","download_dir","scale","font_size","thumb_size","playlist_width","max_feed_videos_per_channel","key_bindings","sponsorblock"};
    const char *types[]={"null","[]","{}","true","17","\"wrong\""};
    /* Omission, then an object as the wrong type for every documented option. */
    for(size_t pass=0;pass<2;pass++) {
        char json[2048]="{";
        for(size_t i=0;pass && i<sizeof(keys)/sizeof(keys[0]);i++) {
            strcat(json,i?",\"":"\"");strcat(json,keys[i]);strcat(json,"\":{}");
        }
        strcat(json,"}");assert(tt_write_file_atomic(path,json,strlen(json)));
        TuiTubeConfig cfg;assert(config_load(&cfg,dir));
        assert(cfg.reuse_player==1);
        assert(cfg.autoplay==0);
        assert(cfg.mpv_auto_import==0);
        assert(cfg.single_click_select==0);
        assert(cfg.show_extra_metadata==0);
        assert(cfg.infinite_scroll==0);
        assert(cfg.save_history==1);
        assert(cfg.dim_watched_videos==1);
        assert(cfg.feed_use_rss==1);
        assert(cfg.allow_hdr==0);
        assert(cfg.all_codecs==0);
        assert(cfg.hide_members_only==1);
        assert(cfg.hide_shorts==0);
        assert(cfg.feed_hide_shorts==0);
        assert(cfg.original_titles==1);
        assert(!strcmp(cfg.language,"auto"));
        assert(!strcmp(cfg.region,""));
        assert(!strcmp(cfg.font,""));
        assert(!strcmp(cfg.player_path,"mpv"));
        assert(!strcmp(cfg.ytdlp_path,""));
        assert(!strcmp(cfg.video_format,"1080p60"));
        assert(!strcmp(cfg.sub_language,"en"));
        assert(!strcmp(cfg.theme_name,"dark"));
        assert(!strcmp(cfg.theme_path,""));
        assert(!strcmp(cfg.max_feed_age,"1 month"));
        assert(!strcmp(cfg.download_dir,""));
        assert(cfg.scale==0 && cfg.font_size==13 && cfg.thumb_size==72 && cfg.playlist_width==380);
        assert(cfg.max_feed_videos_per_channel==15 && cfg.max_feed_age_sec==30*86400);
        assert(!cfg.has_video_format && !cfg.has_sub_language && !cfg.has_ytdlp_path);
        assert(cfg.key_binding_count>0);
        assert(cfg.sponsorblock==(pass?SPONSORBLOCK_OFF:SPONSORBLOCK_AUTO));config_free(&cfg);
    }
    /* Canonical presence wins even when malformed; alias never takes over. */
    const char *alias="{\"hide_members_only\":null,\"hide_member_videos\":false}";
    assert(tt_write_file_atomic(path,alias,strlen(alias)));
    TuiTubeConfig cfg;assert(config_load(&cfg,dir));assert(cfg.hide_members_only);config_free(&cfg);
    for(size_t i=0;i<sizeof(types)/sizeof(types[0]);i++) {
        char *raw=tt_asprintf("{\"sponsorblock\":%s}",types[i]);
        assert(tt_write_file_atomic(path,raw,strlen(raw)));free(raw);
        assert(config_load(&cfg,dir));assert(cfg.sponsorblock==SPONSORBLOCK_OFF);config_free(&cfg);
    }
    const double scales[]={0,0.2,0.5,1.37,3,8,-1,9};
    for(size_t i=0;i<sizeof(scales)/sizeof(scales[0]);i++) {
        char *raw=tt_asprintf("{\"scale\":%.2f}",scales[i]);
        assert(tt_write_file_atomic(path,raw,strlen(raw)));free(raw);assert(config_load(&cfg,dir));
        double expected=i<6?scales[i]:0;assert(cfg.scale==expected);
        assert(config_effective_ui_scale(&cfg)==(expected==0?1:expected<0.5?0.5:expected>3?3:expected));
        config_free(&cfg);
    }
    test_unlink_file(path);free(path);test_rmdir(dir);
}

static void test_config_numeric_boundaries(void) {
    char dir[PATH_MAX];
    test_make_temp_dir("tuitube_numeric", dir, sizeof(dir));
    char *path = tt_path_join(dir, "tuitube.json");
    const char *keys[] = {"font_size", "thumb_size", "playlist_width", "max_feed_videos_per_channel"};
    const int lo[] = {8,36,200,1}, hi[] = {48,240,1200,100}, def[] = {13,72,380,15};
    for (size_t k=0;k<4;k++) {
        char low[32], high[32], below[32], above[32], real[32], exponent[32], fraction[32];
        snprintf(low,sizeof(low),"%d",lo[k]);snprintf(high,sizeof(high),"%d",hi[k]);
        snprintf(below,sizeof(below),"%d",lo[k]-1);snprintf(above,sizeof(above),"%d",hi[k]+1);
        snprintf(real,sizeof(real),"%d.0",def[k]);snprintf(exponent,sizeof(exponent),"%de0",def[k]);
        snprintf(fraction,sizeof(fraction),"%d.75",def[k]);
        const char *values[]={low,high,below,above,real,exponent,fraction,
            "-9223372036854775808","9223372036854775807","18446744073709551615",
            "null","true","[]","{}","\"20\""};
        const int expected[]={lo[k],hi[k],lo[k],hi[k],def[k],def[k],def[k],lo[k],hi[k],hi[k],
            def[k],def[k],def[k],def[k],def[k]};
        for(size_t i=0;i<sizeof(values)/sizeof(values[0]);i++) {
            char *json=tt_asprintf("{\"%s\":%s}",keys[k],values[i]);
            assert(tt_write_file_atomic(path,json,strlen(json)));free(json);
            TuiTubeConfig cfg;assert(config_load(&cfg,dir));
            int actual[]={cfg.font_size,cfg.thumb_size,cfg.playlist_width,cfg.max_feed_videos_per_channel};
            if(actual[k]!=expected[i]) fprintf(stderr,"%s=%s: got %d expected %d\n",keys[k],values[i],actual[k],expected[i]);
            assert(actual[k]==expected[i]);config_free(&cfg);
        }
    }
    test_unlink_file(path);free(path);test_rmdir(dir);
}

static void test_theme_channel_contract(void) {
    char path[PATH_MAX];test_make_temp_file("tuitube_channels",path,sizeof(path));
    Theme t, dark;theme_init_builtin(&dark,"dark");
    const char *json="{\"base\":[-9223372036854775808,9223372036854775807,18446744073709551615,255,1,2,3,4,99]}";
    assert(tt_write_file_atomic(path,json,strlen(json)));t=dark;
    assert(theme_load_file(&t,path));assert(t.base.fg.r==0 && t.base.fg.g==255 && t.base.fg.b==255);
    const char *invalid[]={"1.0","null","true","\"1\"","[]","{}"};
    for(size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++) {
        char *raw=tt_asprintf("{\"base\":[1,2,3,4,5,6,7,%s]}",invalid[i]);
        assert(tt_write_file_atomic(path,raw,strlen(raw)));free(raw);t=dark;
        assert(!theme_load_file(&t,path));assert(!memcmp(&t.base,&dark.base,sizeof(t.base)));
    }
    test_unlink_file(path);
}

static void test_player_format_mapping(void) {
    char out[512];

    assert(player_map_video_format("1080p60", false, false, out, sizeof(out)));
    const char *neutral = "bestvideo[height<=1080][fps<=60][dynamic_range!=HDR]"
                          "+bestaudio/best[height<=1080]/best";
    assert(strcmp(out, neutral) == 0);
    assert(player_map_video_format("", false, false, out, sizeof(out)));
    assert(strcmp(out, neutral) == 0);
    assert(player_map_video_format("1080p60_unknown", false, false, out, sizeof(out)));
    assert(strcmp(out, neutral) == 0);

    assert(player_map_video_format("1080p60_avc", false, false, out, sizeof(out)));
    assert(strcmp(out, "bestvideo[height<=1080][fps<=60][dynamic_range!=HDR][vcodec^=avc1]"
                       "+bestaudio/bestvideo[height<=1080][fps<=60][dynamic_range!=HDR]"
                       "+bestaudio/best[height<=1080]/best") == 0);

    assert(player_map_video_format("720p_vp9", true, false, out, sizeof(out)));
    assert(strcmp(out, "bestvideo[height<=720][fps<=30][vcodec^=vp9]"
                       "+bestaudio/bestvideo[height<=720][fps<=30]"
                       "+bestaudio/best[height<=720]/best") == 0);

    assert(player_map_video_format("2160p60_av1", false, false, out, sizeof(out)));
    assert(strcmp(out, "bestvideo[height<=2160][fps<=60][dynamic_range!=HDR][vcodec^=av01]"
                       "+bestaudio/bestvideo[height<=2160][fps<=60][dynamic_range!=HDR]"
                       "+bestaudio/best[height<=2160]/best") == 0);

    assert(player_map_video_format("2160p60_av1", false, true, out, sizeof(out)));
    assert(strstr(out, "height<=2160") != NULL);
    assert(strstr(out, "vcodec") == NULL);

    assert(player_map_video_format("bestvideo[height<=480]/best", false, false, out, sizeof(out)));
    assert(strcmp(out, "bestvideo[height<=480]/best") == 0);
}

static void test_player_utf8_validation(void) {
    assert(player_utf8_valid(""));
    assert(player_utf8_valid("plain ascii path"));
    assert(player_utf8_valid("C:\\Videos\\Ph\xC3\xADm \xC4\x90\xE1\xBB\x8F.mp4"));
    assert(player_utf8_valid("Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t"));
    assert(player_utf8_valid("\xF0\x9F\x98\x80 emoji"));
    assert(player_utf8_valid("\xE2\x82\xAC"));

    assert(!player_utf8_valid(NULL));
    assert(!player_utf8_valid("\xC3"));
    assert(!player_utf8_valid("\xC3\x28"));
    assert(!player_utf8_valid("\x80"));
    assert(!player_utf8_valid("\xE1\xBA"));
    assert(!player_utf8_valid("\xED\xA0\x80"));
    assert(!player_utf8_valid("\xF0\x9F\x98"));
    assert(!player_utf8_valid("\xC0\xAF"));
    assert(!player_utf8_valid("Ph\xEDm \xD0\xE1\xBB\x8F"));

    char dl[512];
    player_map_download_format("1080p60", false, false, true, dl, sizeof(dl));
    assert(strcmp(dl, "bestvideo[height<=1080][fps<=60][dynamic_range!=HDR]"
                      "+bestaudio/best[height<=1080]/best") == 0);
    player_map_download_format("1080p60", false, false, false, dl, sizeof(dl));
    assert(strstr(dl, "bestvideo") == NULL);
    assert(strcmp(dl, "best[height<=1080][ext=mp4]/best[height<=1080]/best") == 0);
    player_map_download_format("720p", false, false, false, dl, sizeof(dl));
    assert(strcmp(dl, "best[height<=720][ext=mp4]/best[height<=720]/best") == 0);
    player_map_download_format("bestvideo[height<=480]/best", false, false, false, dl, sizeof(dl));
    assert(strcmp(dl, "bestvideo[height<=480]/best") == 0);
    player_map_download_format("", false, false, false, dl, sizeof(dl));
    assert(strcmp(dl, "best[height<=1080][ext=mp4]/best[height<=1080]/best") == 0);
}

static void test_model_favlist_and_history_persistence(void) {
    /* Load favlist containing [null] entries cleanly */
    char null_fav_path[PATH_MAX];
    test_make_temp_file("tuitube_test_fav_null.json", null_fav_path, sizeof(null_fav_path));
    const char *null_json = "[\n  null\n]\n";
    assert(tt_write_file_atomic(null_fav_path, null_json, strlen(null_json)));
    FavoriteList fl;
    favlist_init(&fl);
    assert(favlist_load(&fl, null_fav_path));
    assert(fl.count == 0);
    test_unlink_file(null_fav_path);

    FavoriteItem f1 = {.kind = ITEM_CHANNEL, .title = "Ch One", .thumbnail_url = "https://x/1.jpg"};
    snprintf(f1.id, sizeof(f1.id), "UC123");
    assert(favlist_add(&fl, &f1));
    assert(favlist_contains(&fl, "UC123"));

    char fav_path[PATH_MAX];
    test_make_temp_file("tuitube_test_fav.json", fav_path, sizeof(fav_path));
    assert(favlist_save(&fl, fav_path));
    favlist_free(&fl);

    favlist_init(&fl);
    assert(favlist_load(&fl, fav_path));
    assert(fl.count == 1 && strcmp(fl.items[0].id, "UC123") == 0);
    assert(tt_write_file_atomic(fav_path, "{broken", 7));
    assert(!favlist_load(&fl, fav_path));
    assert(fl.count == 1 && !strcmp(fl.items[0].title, "Ch One"));
    size_t malformed_len = 0;
    char *malformed = tt_read_file(fav_path, &malformed_len);
    assert(malformed && malformed_len == 7 && !memcmp(malformed, "{broken", 7));
    free(malformed);
    assert(favlist_remove(&fl, "UC123"));
    assert(!favlist_contains(&fl, "UC123"));
    favlist_free(&fl);
    test_unlink_file(fav_path);

    /* History deduplication & round-trip */
    HistoryList hl;
    history_init(&hl);
    MediaItem v1 = {.kind = ITEM_VIDEO, .title = "First", .author = "Science Channel"};
    snprintf(v1.id, sizeof(v1.id), "vidA");
    MediaItem v2 = {.kind = ITEM_VIDEO, .title = "Second",
                    .original_title = "Caf\xC3\xA9", .author = "Science Channel"};
    snprintf(v2.id, sizeof(v2.id), "vidB");

    char dir[PATH_MAX];
    test_make_temp_dir("tuitube_history", dir, sizeof(dir));
    HistoryStore *store = history_store_open(dir);
    assert(store);
    assert(history_store_record(store, &v1, 100));
    assert(history_store_record(store, &v2, 200));
    assert(history_store_record(store, &v1, 300));
    history_store_close(store);
    store = history_store_open(dir);
    assert(store && history_store_load(store, &hl));
    assert(hl.count == 2);
    assert(strcmp(hl.items[0].video_id, "vidA") == 0);
    assert(hl.items[0].watched_at == 300);
    assert(history_contains(&hl, "vidB"));

    MediaList results;
    media_list_init(&results);
    history_build_media_list(&hl, "  CHANNEL ", true, &results);
    assert(results.count == 2 && strcmp(results.items[0].id, "vidA") == 0);
    assert(strcmp(results.items[1].id, "vidB") == 0);
    media_list_clear(&results);
    history_build_media_list(&hl, "CAFE\xCC\x81", false, &results);
    assert(results.count == 1 && strcmp(results.items[0].id, "vidB") == 0);
    assert(results.items[0].watched && !results.items[0].original_title);
    media_list_clear(&results);
    history_build_media_list(&hl, "fIRsT", true, &results);
    assert(results.count == 1 && strcmp(results.items[0].id, "vidA") == 0);
    media_list_clear(&results);
    history_build_media_list(&hl, "missing", true, &results);
    assert(results.count == 0);
    history_build_media_list(&hl, "", true, &results);
    assert(results.count == 2);
    media_list_free(&results);

    history_free(&hl);
    history_store_close(store);
    char *db_path = tt_path_join(dir, "history.sqlite3");
    assert(db_path);
    test_unlink_file(db_path);
    free(db_path);
    test_rmdir(dir);
}

static void test_image_decoding(void) {
    /* Corrupt bytes must return false without aborting */
    const uint8_t garbage[] = {0xFF, 0xD8, 0x00, 0x01, 0x02, 0x03};
    ImageBuffer buf;
    assert(!image_decode_bytes(garbage, sizeof(garbage), &buf));

    const uint8_t png_bad[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00};
    assert(!image_decode_bytes(png_bad, sizeof(png_bad), &buf));

    /* Generate a valid 2x2 PNG via Cairo and verify round-trip decoding */
    char png_path[PATH_MAX];
    test_make_temp_file("tuitube_test_icon.png", png_path, sizeof(png_path));
    cairo_surface_t *gen = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 2, 2);
    assert(cairo_surface_write_to_png(gen, png_path) == CAIRO_STATUS_SUCCESS);
    cairo_surface_destroy(gen);

    size_t png_len = 0;
    char *png = tt_read_file(png_path, &png_len);
    assert(png && image_decode_bytes((const uint8_t *)png, png_len, &buf));
    free(png);
    cairo_surface_t *surf = image_buffer_to_cairo(&buf);
    assert(surf != NULL);
    assert(cairo_image_surface_get_width(surf) == 2);
    assert(cairo_image_surface_get_height(surf) == 2);
    cairo_surface_destroy(surf);
    test_unlink_file(png_path);

    /* Palette transparency must survive transformation and Cairo ownership. */
    for (int interlace = 0; interlace < 2; interlace++) {
        FILE *fp = fopen(png_path, "wb");
        assert(fp);
        png_structp writer = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
        png_infop info = png_create_info_struct(writer);
        assert(writer && info);
        if (setjmp(png_jmpbuf(writer))) {
            assert(!"Unexpected libpng writer failure");
            abort();
        }
        png_init_io(writer, fp);
        png_set_IHDR(writer, info, 2, 1, 8, PNG_COLOR_TYPE_PALETTE,
                     interlace ? PNG_INTERLACE_ADAM7 : PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
        png_color palette[] = {{255, 0, 0}, {0, 255, 0}};
        png_byte alpha[] = {128, 0}, indices[] = {0, 1};
        png_set_PLTE(writer, info, palette, 2);
        png_set_tRNS(writer, info, alpha, 2, NULL);
        png_write_info(writer, info);
        png_bytep rows[] = {indices};
        png_write_image(writer, rows);
        png_write_end(writer, info);
        png_destroy_write_struct(&writer, &info);
        fclose(fp);
        png = tt_read_file(png_path, &png_len);
        assert(png && image_decode_bytes((const uint8_t *)png, png_len, &buf));
        assert(buf.width == 2 && buf.height == 1);
        uint32_t pixel;
        memcpy(&pixel, buf.pixels, sizeof(pixel));
        assert(pixel == 0x80800000u);
        memcpy(&pixel, buf.pixels + 4, sizeof(pixel));
        assert(pixel == 0);
        surf = image_buffer_to_cairo(&buf);
        assert(surf && !buf.pixels);
        cairo_surface_destroy(surf);
        assert(!image_decode_bytes((const uint8_t *)png, png_len / 2, &buf));
        free(png);
        test_unlink_file(png_path);
    }

    struct jpeg_compress_struct jpeg;
    struct jpeg_error_mgr errors;
    jpeg.err = jpeg_std_error(&errors);
    jpeg_create_compress(&jpeg);
    unsigned char *bytes = NULL;
    unsigned long count = 0;
    jpeg_mem_dest(&jpeg, &bytes, &count);
    jpeg.image_width = 2; jpeg.image_height = 1;
    jpeg.input_components = 3; jpeg.in_color_space = JCS_RGB;
    jpeg_set_defaults(&jpeg);
    jpeg_start_compress(&jpeg, TRUE);
    unsigned char rgb[] = {255, 0, 0, 255, 0, 0};
    JSAMPROW row = rgb;
    jpeg_write_scanlines(&jpeg, &row, 1);
    jpeg_finish_compress(&jpeg);
    jpeg_destroy_compress(&jpeg);
    assert(image_decode_bytes(bytes, count, &buf));
    assert(buf.width == 2 && buf.height == 1);
    image_buffer_free(&buf);
    assert(!image_decode_bytes(bytes, 10, &buf));
    /* Patch SOF dimensions to exceed the decoder cap. */
    bool patched = false;
    for (size_t i = 0; i + 8 < count; i++) {
        if (bytes[i] == 255 && bytes[i + 1] == 192) {
            bytes[i + 5] = 0x10; bytes[i + 6] = 0x01;
            patched = true;
            break;
        }
    }
    assert(patched);
    assert(!image_decode_bytes(bytes, count, &buf));
    free(bytes);
}

static void assert_theme_wcag_aa(const char *name) {
    Theme th;
    theme_init_builtin(&th, name);
    assert(theme_contrast_ratio(th.base.fg, th.base.bg) >= 4.5);
    assert(theme_contrast_ratio(th.text_normal.fg, th.text_normal.bg) >= 4.5);
    assert(theme_contrast_ratio(th.text_hover.fg, th.text_hover.bg) >= 4.5);
    assert(theme_contrast_ratio(th.text_pressed.fg, th.text_pressed.bg) >= 4.5);
    assert(theme_contrast_ratio(th.text_selected.fg, th.text_selected.bg) >= 4.5);
    assert(theme_contrast_ratio(th.elem_normal.fg, th.elem_normal.bg) >= 4.5);
    assert(theme_contrast_ratio(th.elem_hover.fg, th.elem_hover.bg) >= 4.5);
    assert(theme_contrast_ratio(th.elem_pressed.fg, th.elem_pressed.bg) >= 4.5);
    assert(theme_contrast_ratio(th.elem_selected.fg, th.elem_selected.bg) >= 4.5);
    assert(theme_contrast_ratio(th.scrollbar_normal.fg, th.scrollbar_normal.bg) >= 3.0);
    assert(theme_contrast_ratio(th.scrollbar_hover.fg, th.scrollbar_hover.bg) >= 3.0);
    assert(theme_contrast_ratio(th.scrollbar_pressed.fg, th.scrollbar_pressed.bg) >= 3.0);
    assert(theme_contrast_ratio(th.scrollbar_selected.fg, th.scrollbar_selected.bg) >= 3.0);
}

static void test_wcag_themes_and_default_dark(void) {
    assert_theme_wcag_aa("dark");
    assert_theme_wcag_aa("light");
    assert_theme_wcag_aa("yuuka");
    assert_theme_wcag_aa("catppuccin-mocha");

    Theme mocha, overwritten;
    theme_init_builtin(&mocha, "catppuccin-mocha");
    memset(&overwritten, 0x5a, sizeof(overwritten));
    theme_init_builtin(&overwritten, "CaTpPuCcIn-MoChA");
    assert(memcmp(&mocha, &overwritten, sizeof(mocha)) == 0);
    assert(mocha.base.bg.r == 24 && mocha.base.bg.g == 24 && mocha.base.bg.b == 37);
    assert(mocha.text_normal.fg.r == 205 && mocha.text_normal.fg.g == 214 && mocha.text_normal.fg.b == 244);
    assert(mocha.text_selected.fg.r == 17 && mocha.text_selected.fg.g == 17 && mocha.text_selected.fg.b == 27);
    assert(mocha.elem_selected.bg.r == 203 && mocha.elem_selected.bg.g == 166 && mocha.elem_selected.bg.b == 247);

    /* Missing config directory defaults to "dark" */
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_def", tmpdir, sizeof(tmpdir));
    TuiTubeConfig cfg;
    assert(config_load(&cfg, tmpdir));
    assert(strcmp(cfg.theme_name, "dark") == 0);
    assert(cfg.theme.base.bg.r == 15 && cfg.theme.base.bg.g == 17 && cfg.theme.base.bg.b == 23);

    /* UI scale clamping */
    assert(config_effective_ui_scale(NULL) == 1.0);
    cfg.scale = 0.0;  assert(config_effective_ui_scale(&cfg) == 1.0);
    cfg.scale = 0.2;  assert(config_effective_ui_scale(&cfg) == 0.5);
    cfg.scale = 1.25; assert(config_effective_ui_scale(&cfg) == 1.25);
    cfg.scale = 5.0;  assert(config_effective_ui_scale(&cfg) == 3.0);

    config_free(&cfg);
    test_rmdir(tmpdir);
}

static void test_new_keybindings_and_formatting(void) {
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);

    xkb_keysym_t qsym = XKB_KEY_NoSymbol;
    assert(config_key_from_string("?", &qsym) && qsym == XKB_KEY_question);
    assert(config_action_from_string("navigate_back") == ACT_NAV_BACK);
    assert(config_action_from_string("toggle_help") == ACT_TOGGLE_HELP);
    assert(config_action_from_string("show_settings") == ACT_SHOW_SETTINGS);
    assert(config_action_from_string("focus_detail") == ACT_FOCUS_DETAIL);
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL, XKB_KEY_comma) == ACT_SHOW_SETTINGS);
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL, XKB_KEY_F) == ACT_FOCUS_SEARCH_INPUT);
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL, XKB_KEY_1) == ACT_SHOW_FEED);
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL, XKB_KEY_3) == ACT_SHOW_HISTORY);
    assert(config_match_keybinding(&cfg, 0, XKB_KEY_h) == ACT_FOCUS_PLAYLIST);
    assert(config_match_keybinding(&cfg, 0, XKB_KEY_l) == ACT_FOCUS_DETAIL);
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL, XKB_KEY_R) == ACT_NONE);
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL, XKB_KEY_bracketleft) == ACT_NONE);

    assert(config_match_keybinding(&cfg, TT_MOD_ALT, XKB_KEY_Left) == ACT_NAV_BACK);
    assert(config_match_keybinding(&cfg, 0, XKB_KEY_BackSpace) == ACT_NAV_BACK);
    assert(config_match_keybinding(&cfg, 0, XKB_KEY_F1) == ACT_TOGGLE_HELP);
    assert(config_match_keybinding(&cfg, 0, XKB_KEY_question) == ACT_TOGGLE_HELP);
    assert(config_match_keybinding(&cfg, TT_MOD_SHIFT, XKB_KEY_question) == ACT_TOGGLE_HELP);

    char out[64];
    assert(config_format_action_shortcut(&cfg, ACT_SHOW_FAVORITES, out, sizeof(out)));
    assert(strcmp(out, "Ctrl+2") == 0);
    assert(config_format_action_shortcut(&cfg, ACT_NAV_BACK, out, sizeof(out)));
    assert(strcmp(out, "Alt+Left") == 0);
    assert(config_format_action_shortcut(&cfg, ACT_TOGGLE_HELP, out, sizeof(out)));
    assert(strcmp(out, "F1") == 0);
    assert(config_format_action_shortcut(&cfg, ACT_FOCUS_SEARCH_INPUT, out, sizeof(out)));
    assert(strcmp(out, "/") == 0);
    assert(config_format_action_shortcut(&cfg, ACT_PLAY_VIDEO, out, sizeof(out)));
    assert(strcmp(out, "Enter") == 0);
    assert(!config_format_action_shortcut(&cfg, ACT_VIEW_USER_VIDEOS, out, sizeof(out)));
    assert(out[0] == '\0');
    assert(!config_format_action_shortcut(&cfg, ACT_NONE, out, sizeof(out)));

    assert(config_format_action_aliases(&cfg, ACT_FOCUS_SEARCH_INPUT, out, sizeof(out)));
    assert(!strcmp(out, "/ / Ctrl+F / Ctrl+L"));
    assert(!config_format_action_aliases(&cfg, ACT_FOCUS_SEARCH_INPUT, out, 2));
    assert(!strcmp(out, "/")); /* Complete first chord, explicit overflow. */
    assert(!config_format_action_shortcut(&cfg, ACT_SHOW_SETTINGS, out, 3) && !out[0]);
    KeyBinding *bindings = realloc(cfg.key_bindings, (cfg.key_binding_count + 5) * sizeof(*bindings));
    assert(bindings);
    cfg.key_bindings = bindings;
    cfg.key_bindings[cfg.key_binding_count++] = (KeyBinding){ACT_FOCUS_SEARCH_INPUT, 0, XKB_KEY_slash};
    assert(config_format_action_aliases(&cfg, ACT_FOCUS_SEARCH_INPUT, out, sizeof(out)));
    assert(!strcmp(out, "/ / Ctrl+F / Ctrl+L"));
    cfg.key_bindings[cfg.key_binding_count++] = (KeyBinding){ACT_QUIT, 0, XKB_KEY_slash};
    assert(config_format_action_shortcut(&cfg, ACT_FOCUS_SEARCH_INPUT, out, sizeof(out)) && !strcmp(out,"Ctrl+F"));
    cfg.key_bindings[cfg.key_binding_count++] = (KeyBinding){ACT_QUIT, TT_MOD_CTRL, XKB_KEY_F};
    assert(config_format_action_aliases(&cfg, ACT_FOCUS_SEARCH_INPUT, out, sizeof(out)) && !strcmp(out,"Ctrl+L"));
    cfg.key_bindings[cfg.key_binding_count++] = (KeyBinding){ACT_QUIT, TT_MOD_CTRL, XKB_KEY_L};
    assert(!config_format_action_aliases(&cfg, ACT_FOCUS_SEARCH_INPUT, out, sizeof(out)) && !out[0]);
    assert(!config_format_action_shortcut(&cfg, ACT_FOCUS_SEARCH_INPUT, out, sizeof(out)) && !out[0]);
    cfg.key_bindings[cfg.key_binding_count++] = (KeyBinding){ACT_TOGGLE_HELP, TT_MOD_CTRL, XKB_KEY_comma};
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL, XKB_KEY_comma) == ACT_TOGGLE_HELP);
    assert(!config_format_action_shortcut(&cfg, ACT_SHOW_SETTINGS, out, sizeof(out)) && !out[0]);

    config_free(&cfg);
}

static void test_starter_config(void) {
    char dir[PATH_MAX];test_make_temp_dir("tuitube_starter",dir,sizeof(dir));
    TuiTubeConfig cfg;
    assert(config_load_from(&cfg,dir,"examples/tuitube.json"));
    assert(!cfg.autoplay && !cfg.has_video_format && !cfg.has_sub_language);
    assert(!strcmp(cfg.video_format,"") && !strcmp(cfg.sub_language,""));
    assert(config_match_keybinding(&cfg,TT_MOD_CTRL,XKB_KEY_F)==ACT_FOCUS_SEARCH_INPUT);
    assert(config_match_keybinding(&cfg,0,XKB_KEY_h)==ACT_FOCUS_PLAYLIST);
    for(xkb_keysym_t key=XKB_KEY_F2;key<=XKB_KEY_F4;key++)
        assert(config_match_keybinding(&cfg,0,key)==ACT_NONE);
    assert(config_match_keybinding(&cfg,TT_MOD_CTRL|TT_MOD_ALT,XKB_KEY_C)==ACT_NONE);
    config_free(&cfg);
    const char *raw="{\"key_bindings\":[{\"action\":\"set_light_theme\",\"key\":\"F2\"},{\"action\":\"show_favorites\",\"mod\":\"Ctrl\",\"key\":\"F\"}]}";
    char *path=tt_path_join(dir,"tuitube.json");
    assert(tt_write_file_atomic(path,raw,strlen(raw)) && config_load(&cfg,dir));
    assert(config_match_keybinding(&cfg,0,XKB_KEY_F2)==ACT_SET_LIGHT_THEME);
    assert(config_match_keybinding(&cfg,TT_MOD_CTRL,XKB_KEY_F)==ACT_SHOW_FAVORITES);
    config_free(&cfg);test_unlink_file(path);free(path);test_rmdir(dir);
}

static void test_nav_stack_push_pop_and_eviction(void) {
    NavStack ns;
    nav_stack_init(&ns);
    assert(!nav_stack_can_pop(&ns));

    for (int i = 0; i < NAV_STACK_MAX + 2; i++) {
        NavEntry snap = {0};
        media_list_init(&snap.list);
        snap.list.heading = tt_asprintf("Heading %d", i);
        snap.list.continuation_token = tt_asprintf("tok_%d", i);

        MediaItem it = {0};
        it.kind = ITEM_VIDEO;
        snprintf(it.id, sizeof(it.id), "vid_%d", i);
        it.title = tt_asprintf("Title %d", i);
        media_list_append_move(&snap.list, &it);

        snap.selected_idx = i;
        snap.scroll_y = (double)i * 12.5;
        snap.view_mode = i % 3;
        snap.channel_tab = (ChannelTab)(i % 4);
        snap.channel_sort = (ChannelSort)(i % 3);
        snap.query = tt_asprintf("query_%d", i);
        snap.heading = tt_asprintf("Heading %d", i);

        assert(nav_stack_push(&ns, &snap));
        nav_entry_free_fields(&snap);
    }

    assert(ns.count == NAV_STACK_MAX);
    assert(nav_stack_can_pop(&ns));

    /* Entries 0 and 1 were evicted; popping yields 17 down to 2 */
    for (int expected = NAV_STACK_MAX + 1; expected >= 2; expected--) {
        NavEntry popped = {0};
        assert(nav_stack_pop(&ns, &popped));
        assert(popped.selected_idx == expected);
        assert(popped.channel_tab == (ChannelTab)(expected % 4));
        assert(popped.channel_sort == (ChannelSort)(expected % 3));
        char exp_query[32];
        snprintf(exp_query, sizeof(exp_query), "query_%d", expected);
        assert(!strcmp(popped.query, exp_query));
        assert(popped.list.count == 1);
        char exp_id[32];
        snprintf(exp_id, sizeof(exp_id), "vid_%d", expected);
        assert(strcmp(popped.list.items[0].id, exp_id) == 0);
        nav_entry_free_fields(&popped);
    }

    assert(!nav_stack_can_pop(&ns));
    assert(ns.count == 0 && ns.bytes == 0);
    nav_stack_free(&ns);
}

static void test_memory_budgets(void) {
    NavStack ns;
    nav_stack_init(&ns);
    char *text = malloc(NAV_STACK_MAX_BYTES + 1);
    assert(text);
    memset(text, 120, NAV_STACK_MAX_BYTES);
    text[NAV_STACK_MAX_BYTES] = 0;
    NavEntry snapshot = {.query = text};
    assert(!nav_stack_push(&ns, &snapshot) && !ns.count && !ns.bytes);
    text[NAV_STACK_MAX_BYTES / 2] = 0;
    assert(nav_stack_push(&ns, &snapshot));
    size_t bytes = ns.bytes;
    snapshot.selected_idx = 2;
    assert(nav_stack_push(&ns, &snapshot));
    assert(ns.count == 1 && ns.bytes == bytes && ns.entries[0].selected_idx == 2);
    text[NAV_STACK_MAX_BYTES / 2] = 120;
    assert(!nav_stack_push(&ns, &snapshot));
    assert(ns.count == 1 && ns.bytes == bytes && ns.entries[0].selected_idx == 2);
    NavEntry popped = {0};
    assert(nav_stack_pop(&ns, &popped) && !ns.bytes);
    nav_entry_free_fields(&popped);
    text[NAV_STACK_MAX_BYTES - 1] = 0;
    assert(nav_stack_push(&ns, &snapshot) && ns.bytes == NAV_STACK_MAX_BYTES);
    nav_stack_clear(&ns);
    assert(!ns.count && !ns.bytes);
    free(text);

    ThumbCache *cache = thumb_cache_create(NULL);
    assert(cache);
    cairo_surface_t *half = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 2048, 2048);
    cairo_surface_t *full = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 4096, 2048);
    cairo_surface_t *huge = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 4096, 2049);
    thumb_cache_put(cache, "a", half);
    thumb_cache_put(cache, "b", half);
    assert(thumb_cache_get(cache, "a"));
    thumb_cache_put(cache, "c", half);
    assert(!thumb_cache_get(cache, "b") && thumb_cache_get(cache, "a"));
    thumb_cache_put(cache, "a", huge);
    assert(thumb_cache_get(cache, "a") == half);
    thumb_cache_put(cache, "a", full);
    assert(thumb_cache_get(cache, "a") == full && !thumb_cache_get(cache, "c"));
    thumb_cache_put(cache, "oversize", huge);
    assert(!thumb_cache_get(cache, "oversize"));
    thumb_cache_flush_ram(cache);
    assert(!thumb_cache_get(cache, "a"));
    thumb_cache_put(cache, "new", full);
    assert(thumb_cache_get(cache, "new") == full);
    thumb_cache_clear(cache);
    assert(!thumb_cache_get(cache, "new"));
    cairo_surface_t *invalid = cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, NULL);
    thumb_cache_put(cache, "invalid", invalid);
    assert(!thumb_cache_get(cache, "invalid"));
    cairo_surface_destroy(invalid);
    cairo_surface_t *tiny = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    for (int i = 0; i <= 256; i++) {
        char key[16];
        snprintf(key, sizeof(key), "key%d", i);
        thumb_cache_put(cache, key, tiny);
    }
    assert(!thumb_cache_get(cache, "key0") && thumb_cache_get(cache, "key1"));
    cairo_surface_destroy(tiny);
    thumb_cache_destroy(cache);
    cairo_surface_destroy(half);
    cairo_surface_destroy(full);
    cairo_surface_destroy(huge);
}

typedef struct {
    int id;
    int *ran_flag;
} PoolTestArg;

static void *pool_test_work(CURL *curl, void *arg, uint64_t gen, HttpPool *pool) {
    (void)curl;
    (void)gen;
    (void)pool;
    PoolTestArg *a = arg;
    if (a->ran_flag) *a->ran_flag = 1;
    int *out = malloc(sizeof(int));
    *out = a->id;
    return out;
}

static void test_live_shelf_lockup_engagement_and_members_only(void) {
    /* Shelves, richSection/richShelf, thumbnailOverlayTimeStatusRenderer, lockupViewModel live & channel-tab */
    const char *search_json =
        "{"
        "  \"contents\": {\"twoColumnSearchResultsRenderer\": {\"primaryContents\": {\"sectionListRenderer\": {\"contents\": ["
        "    {\"itemSectionRenderer\": {\"contents\": ["
        "      {\"shelfRenderer\": {\"content\": {\"verticalListRenderer\": {\"items\": ["
        "        {\"videoRenderer\": {"
        "          \"videoId\": \"liveShelf01\","
        "          \"title\": {\"simpleText\": \"Live In Shelf\"},"
        "          \"ownerText\": {\"runs\": [{\"text\": \"Streamer A\", \"navigationEndpoint\": {\"browseEndpoint\": {\"browseId\": \"UCSTREAM1\"}}}]},"
        "          \"shortViewCountText\": {\"simpleText\": \"4.2K watching\"},"
        "          \"descriptionSnippet\": {\"runs\": [{\"text\": \"Snippet preview\"}]},"
        "          \"thumbnailOverlays\": [{\"thumbnailOverlayTimeStatusRenderer\": {\"style\": \"LIVE\", \"text\": {\"simpleText\": \"LIVE\"}}}],"
        "          \"badges\": [{\"metadataBadgeRenderer\": {\"style\": \"BADGE_STYLE_TYPE_MEMBERS_ONLY\"}}]"
        "        }}"
        "      ]}}}},"
        "      {\"lockupViewModel\": {"
        "        \"contentId\": \"liveLockup02\","
        "        \"contentType\": \"LOCKUP_CONTENT_TYPE_VIDEO\","
        "        \"metadata\": {\"lockupMetadataViewModel\": {"
        "          \"title\": {\"content\": \"Modern Live Lockup\"},"
        "          \"metadata\": {\"contentMetadataViewModel\": {\"metadataRows\": ["
        "            {\"metadataParts\": [{\"text\": {\"content\": \"Ch Lockup\", \"commandRuns\": [{\"onTap\": {\"innertubeCommand\": {\"browseEndpoint\": {\"browseId\": \"UCLOCKUP1\"}}}}]}}]},"
        "            {\"metadataParts\": [{\"text\": {\"content\": \"1.5K watching\"}}]}"
        "          ]}}"
        "        }},"
        "        \"contentImage\": {\"thumbnailViewModel\": {"
        "          \"overlays\": [{\"thumbnailBottomOverlayViewModel\": {\"badges\": [{\"thumbnailBadgeViewModel\": {\"badgeStyle\": \"THUMBNAIL_OVERLAY_BADGE_STYLE_LIVE\", \"text\": \"LIVE\"}}]}}]"
        "        }}"
        "      }}"
        "    ]}}"
        "  ]}}}}"
        "}";

    MediaList ml;
    media_list_init(&ml);
    char err[128] = {0};
    assert(innertube_parse_search_json(search_json, strlen(search_json), &ml, err, sizeof(err)));
    assert(ml.count == 2);

    assert(strcmp(ml.items[0].id, "liveShelf01") == 0);
    assert(ml.items[0].is_live == true);
    assert(ml.items[0].is_members_only == true);
    assert(ml.items[0].details_loaded == false);
    assert(ml.items[0].description && strcmp(ml.items[0].description, "Snippet preview") == 0);
    assert(ml.items[0].duration_text && strcmp(ml.items[0].duration_text, "LIVE") == 0);

    assert(strcmp(ml.items[1].id, "liveLockup02") == 0);
    assert(ml.items[1].is_live == true);
    assert(ml.items[1].author && strcmp(ml.items[1].author, "Ch Lockup") == 0);
    assert(ml.items[1].author_id && strcmp(ml.items[1].author_id, "UCLOCKUP1") == 0);
    assert(ml.items[1].duration_text && strcmp(ml.items[1].duration_text, "LIVE") == 0);

    media_list_filter_members_only(&ml);
    assert(ml.count == 1);
    assert(strcmp(ml.items[0].id, "liveLockup02") == 0);
    media_list_free(&ml);

    /* Browse JSON: pageHeaderViewModel heading, richSectionRenderer/richShelfRenderer,
       channel-tab lockupViewModel without author row, and continuationContents */
    const char *browse_json =
        "{"
        "  \"header\": {\"pageHeaderRenderer\": {\"content\": {\"pageHeaderViewModel\": {\"title\": {\"dynamicTextViewModel\": {\"text\": {\"content\": \"Stream Channel\"}}}}}}},"
        "  \"contents\": {\"twoColumnBrowseResultsRenderer\": {\"tabs\": [{\"tabRenderer\": {\"selected\": true, \"content\": {"
        "    \"richGridRenderer\": {\"contents\": ["
        "      {\"richSectionRenderer\": {\"content\": {\"richShelfRenderer\": {\"contents\": ["
        "        {\"richItemRenderer\": {\"content\": {\"lockupViewModel\": {"
        "          \"contentId\": \"chanStream01\","
        "          \"contentType\": \"LOCKUP_CONTENT_TYPE_VIDEO\","
        "          \"metadata\": {\"lockupMetadataViewModel\": {"
        "            \"title\": {\"content\": \"Channel Tab Stream\"},"
        "            \"badges\": [{\"badgeViewModel\": {\"badgeStyle\": \"BADGE_MEMBERS_ONLY\", \"badgeText\": \"Members only\"}}],"
        "            \"metadata\": {\"contentMetadataViewModel\": {\"metadataRows\": ["
        "              {\"metadataParts\": [{\"text\": {\"content\": \"4.2K watching\"}}, {\"text\": {\"content\": \"Streamed 2 days ago\"}}]}"
        "            ]}}"
        "          }},"
        "          \"contentImage\": {\"thumbnailViewModel\": {"
        "            \"overlays\": [{\"thumbnailBottomOverlayViewModel\": {\"badges\": [{\"thumbnailBadgeViewModel\": {\"badgeStyle\": \"THUMBNAIL_OVERLAY_BADGE_STYLE_LIVE\", \"text\": \"LIVE\"}}]}}]"
        "          }}"
        "        }}}}"
        "      ]}}}}"
        "    ]}"
        "  }}}]}},"
        "  \"continuationContents\": {\"richGridContinuation\": {\"contents\": ["
        "    {\"richItemRenderer\": {\"content\": {\"videoRenderer\": {\"videoId\": \"contVid01\", \"title\": {\"simpleText\": \"Cont Video\"}}}}}"
        "  ], \"continuations\": [{\"nextContinuationData\": {\"continuation\": \"LEGACY_CONT_2\"}}]}}"
        "}";
    media_list_init(&ml);
    assert(innertube_parse_browse_json(browse_json, strlen(browse_json), &ml, err, sizeof(err)));
    assert(ml.heading && strcmp(ml.heading, "Stream Channel") == 0);
    assert(ml.count == 2);
    assert(strcmp(ml.items[0].id, "chanStream01") == 0);
    assert(ml.items[0].author == NULL);
    assert(ml.items[0].view_count_text && strcmp(ml.items[0].view_count_text, "4.2K watching") == 0);
    assert(ml.items[0].is_live == true);
    assert(ml.items[0].is_members_only == true);
    assert(strcmp(ml.items[1].id, "contVid01") == 0);
    assert(ml.continuation_token && strcmp(ml.continuation_token, "LEGACY_CONT_2") == 0);
    media_list_free(&ml);

    /* engagementPanels structured description extraction */
    const char *next_eng_json =
        "{"
        "  \"contents\": {\"twoColumnWatchNextResults\": {\"results\": {\"results\": {\"contents\": ["
        "    {\"videoPrimaryInfoRenderer\": {\"title\": {\"simpleText\": \"Eng Title\"}}},"
        "    {\"videoSecondaryInfoRenderer\": {\"attributedDescription\": {\"content\": \"\"}}}"
        "  ]}}}},"
        "  \"engagementPanels\": [{\"engagementPanelSectionListRenderer\": {\"content\": {\"structuredDescriptionContentRenderer\": {\"items\": ["
        "    {\"videoDescriptionHeaderRenderer\": {"
        "      \"channel\": {\"simpleText\": \"Eng Channel\"},"
        "      \"channelNavigationEndpoint\": {\"browseEndpoint\": {\"browseId\": \"UCENG999\"}},"
        "      \"publishDate\": {\"simpleText\": \"Nov 26, 2026\"},"
        "      \"views\": {\"simpleText\": \"999 views\"}"
        "    }},"
        "    {\"expandableVideoDescriptionBodyRenderer\": {\"attributedDescriptionBodyText\": {\"content\": \"Structured description body\"}}}"
        "  ]}}}}]"
        "}";
    MediaItem det = {0};
    assert(innertube_parse_next_json(next_eng_json, strlen(next_eng_json), "eng01", &det, NULL, err, sizeof(err)));
    assert(det.details_loaded == true);
    assert(det.description && strcmp(det.description, "Structured description body") == 0);
    assert(det.author && strcmp(det.author, "Eng Channel") == 0);
    assert(det.author_id && strcmp(det.author_id, "UCENG999") == 0);
    assert(det.published_text && strcmp(det.published_text, "Nov 26, 2026") == 0);
    assert(det.view_count_text && strcmp(det.view_count_text, "999 views") == 0);
    media_item_free_fields(&det);

    /* yt-dlp subscriber_only & is_live */
    const char *ytdlp_json =
        "{\"entries\": ["
        "  {\"id\": \"yd1\", \"title\": \"Members\", \"availability\": \"subscriber_only\"},"
        "  {\"id\": \"yd2\", \"title\": \"Live\", \"live_status\": \"is_live\"}"
        "]}";
    media_list_init(&ml);
    assert(innertube_parse_ytdlp_json(ytdlp_json, strlen(ytdlp_json), &ml));
    assert(ml.count == 2);
    assert(ml.items[0].is_members_only == true);
    assert(ml.items[1].is_members_only == false && ml.items[1].is_live == true);
    assert(ml.items[1].duration_text && strcmp(ml.items[1].duration_text, "LIVE") == 0);
    media_list_free(&ml);
}

static void test_lockup_relative_publish_classification(void) {
    const char *search_json =
        "{"
        "  \"contents\": {\"twoColumnSearchResultsRenderer\": {\"primaryContents\": {\"sectionListRenderer\": {\"contents\": ["
        "    {\"itemSectionRenderer\": {\"contents\": ["
        "      {\"lockupViewModel\": {"
        "        \"contentId\": \"relOnly01\","
        "        \"contentType\": \"LOCKUP_CONTENT_TYPE_VIDEO\","
        "        \"metadata\": {\"lockupMetadataViewModel\": {"
        "          \"title\": {\"content\": \"Relative Only\"},"
        "          \"metadata\": {\"contentMetadataViewModel\": {\"metadataRows\": ["
        "            {\"metadataParts\": [{\"text\": {\"content\": \"Creator\"}}, {\"text\": {\"content\": \"3 days ago\"}}]}"
        "          ]}}"
        "        }}"
        "      }},"
        "      {\"lockupViewModel\": {"
        "        \"contentId\": \"relViews02\","
        "        \"contentType\": \"LOCKUP_CONTENT_TYPE_VIDEO\","
        "        \"metadata\": {\"lockupMetadataViewModel\": {"
        "          \"title\": {\"content\": \"Views And Age\"},"
        "          \"metadata\": {\"contentMetadataViewModel\": {\"metadataRows\": ["
        "            {\"metadataParts\": [{\"text\": {\"content\": \"Creator\"}}, {\"text\": {\"content\": \"12K views\"}}, {\"text\": {\"content\": \"4 hours ago\"}}]}"
        "          ]}}"
        "        }}"
        "      }},"
        "      {\"lockupViewModel\": {"
        "        \"contentId\": \"relVi03\","
        "        \"contentType\": \"LOCKUP_CONTENT_TYPE_VIDEO\","
        "        \"metadata\": {\"lockupMetadataViewModel\": {"
        "          \"title\": {\"content\": \"Tieng Viet\"},"
        "          \"metadata\": {\"contentMetadataViewModel\": {\"metadataRows\": ["
        "            {\"metadataParts\": [{\"text\": {\"content\": \"K\\u00eanh\"}}, {\"text\": {\"content\": \"3 ng\\u00e0y tr\\u01b0\\u1edbc\"}}]}"
        "          ]}}"
        "        }}"
        "      }}"
        "    ]}}"
        "  ]}}}}"
        "}";

    MediaList ml;
    media_list_init(&ml);
    char err[128] = {0};
    assert(innertube_parse_search_json(search_json, strlen(search_json), &ml, err, sizeof(err)));
    assert(ml.count == 3);

    assert(strcmp(ml.items[0].id, "relOnly01") == 0);
    assert(ml.items[0].author && strcmp(ml.items[0].author, "Creator") == 0);
    assert(ml.items[0].published_text && strcmp(ml.items[0].published_text, "3 days ago") == 0);
    assert(ml.items[0].view_count_text == NULL);

    assert(strcmp(ml.items[1].id, "relViews02") == 0);
    assert(ml.items[1].author && strcmp(ml.items[1].author, "Creator") == 0);
    assert(ml.items[1].view_count_text && strcmp(ml.items[1].view_count_text, "12K views") == 0);
    assert(ml.items[1].published_text && strcmp(ml.items[1].published_text, "4 hours ago") == 0);

    assert(strcmp(ml.items[2].id, "relVi03") == 0);
    assert(ml.items[2].author && strcmp(ml.items[2].author, "K\xC3\xAA" "nh") == 0);
    assert(ml.items[2].published_text &&
           strcmp(ml.items[2].published_text, "3 ng\xC3\xA0y tr\xC6\xB0\xE1\xBB\x9B" "c") == 0);
    assert(ml.items[2].view_count_text == NULL);
    media_list_free(&ml);

    /* Channel browse samples use both old renderers and two-part lockups. */
    static const struct {
        const char *locale;
        const char *views;
        const char *age;
    } samples[] = {
        {"en", "51K views", "3 days ago"},
        {"ja", "5.1万回視聴", "3 日前"},
        {"fr", "51 k vues", "il y a 3 jours"},
    };
    char saved_hl[16], saved_gl[4];
    innertube_get_locale(saved_hl, sizeof(saved_hl), saved_gl, sizeof(saved_gl));
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
        innertube_set_locale(samples[i].locale, "US");
        char *browse_json = tt_asprintf(
            "{\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":"
            "{\"selected\":true,\"content\":{\"richGridRenderer\":{\"contents\":["
            "{\"richItemRenderer\":{\"content\":{\"videoRenderer\":{\"videoId\":\"renderer\","
            "\"title\":{\"simpleText\":\"Video\"},\"viewCountText\":{\"simpleText\":\"%s\"},"
            "\"publishedTimeText\":{\"simpleText\":\"%s\"}}}}},"
            "{\"richItemRenderer\":{\"content\":{\"lockupViewModel\":{\"contentId\":\"lockup\","
            "\"contentType\":\"LOCKUP_CONTENT_TYPE_VIDEO\",\"metadata\":{\"lockupMetadataViewModel\":"
            "{\"title\":{\"content\":\"Localized Title\"},\"metadata\":{\"contentMetadataViewModel\":"
            "{\"metadataRows\":[{\"metadataParts\":[{\"text\":{\"content\":\"%s\"}},"
            "{\"text\":{\"content\":\"%s\"}}]}]}}}}}}}},"
            "{\"richItemRenderer\":{\"content\":{\"lockupViewModel\":{\"contentId\":\"linked\","
            "\"contentType\":\"LOCKUP_CONTENT_TYPE_VIDEO\",\"metadata\":{\"lockupMetadataViewModel\":"
            "{\"title\":{\"content\":\"Linked Creator\"},\"metadata\":{\"contentMetadataViewModel\":"
            "{\"metadataRows\":[{\"metadataParts\":[{\"text\":{\"content\":\"%s\","
            "\"commandRuns\":[{\"onTap\":{\"innertubeCommand\":{\"browseEndpoint\":"
            "{\"browseId\":\"UCcreator\"}}}}]}}]},"
            "{\"metadataParts\":[{\"text\":{\"content\":\"%s\"}},{\"text\":{\"content\":\"%s\"}}]}]"
            "}}}}}}}}]}}}}]}}}",
            samples[i].views, samples[i].age, samples[i].views, samples[i].age,
            samples[i].age, samples[i].views, samples[i].age);
        assert(browse_json);
        assert(innertube_parse_browse_json(browse_json, strlen(browse_json), &ml, err, sizeof(err)));
        free(browse_json);
        assert(ml.count == 3);
        for (size_t j = 0; j < ml.count; j++) {
            assert(ml.items[j].view_count_text && strcmp(ml.items[j].view_count_text, samples[i].views) == 0);
            assert(ml.items[j].published_text && strcmp(ml.items[j].published_text, samples[i].age) == 0);
            assert(ml.items[j].published_epoch == 0);
        }
        assert(ml.items[1].author == NULL && strcmp(ml.items[1].title, "Localized Title") == 0);
        assert(ml.items[2].author_id && strcmp(ml.items[2].author_id, "UCcreator") == 0);
        assert(ml.items[2].author && strcmp(ml.items[2].author, samples[i].age) == 0);
        media_list_free(&ml);
    }
    innertube_set_locale(saved_hl, saved_gl);
}

static void test_drop_completed_thumbnails(void) {
    HttpPool *pool = http_pool_create(1);
    assert(pool);
    http_pool_post_progress(pool, JOB_THUMBNAIL, 1, "obsolete");
    http_pool_post_progress(pool, JOB_SEARCH, 2, "keep");
    http_pool_post_progress(pool, JOB_THUMBNAIL, 3, "obsolete tail");
    http_pool_drop_thumbnails(pool);
    HttpResult result;
    assert(http_pool_pop_result(pool, &result));
    assert(result.job_type == JOB_SEARCH && result.request_gen == 2);
    assert(strcmp(result.progress_text, "keep") == 0);
    http_result_free(&result);
    assert(!http_pool_pop_result(pool, &result));
    http_pool_post_progress(pool, JOB_SEARCH, 4, "new tail");
    assert(http_pool_pop_result(pool, &result) && result.request_gen == 4);
    http_result_free(&result);
    http_pool_destroy(pool);
}

static void test_http_pool_detail_gen_independence(void) {
    HttpPool *pool = http_pool_create(1);
    assert(pool != NULL);

    http_pool_set_active_gen(pool, 10);
    http_pool_set_active_detail_gen(pool, 1);

    assert(http_pool_should_cancel_detail(pool, 0));
    assert(!http_pool_should_cancel_detail(pool, 1));
    assert(!http_pool_should_cancel_detail(NULL, 0));

    int ran_stale_search = 0;
    int ran_stale_detail = 0;
    int ran_valid_detail = 0;
    int ran_playback_lookup = 0;

    PoolTestArg *a1 = calloc(1, sizeof(PoolTestArg));
    a1->id = 101;
    a1->ran_flag = &ran_stale_search;
    PoolTestArg *a2 = calloc(1, sizeof(PoolTestArg));
    a2->id = 102;
    a2->ran_flag = &ran_stale_detail;
    PoolTestArg *a3 = calloc(1, sizeof(PoolTestArg));
    a3->id = 103;
    a3->ran_flag = &ran_valid_detail;
    PoolTestArg *playback_lookup = calloc(1, sizeof(*playback_lookup));
    playback_lookup->id = 104;
    playback_lookup->ran_flag = &ran_playback_lookup;

    assert(http_pool_submit(pool, JOB_SEARCH, 9, a1, pool_test_work, free, free));
    assert(http_pool_submit(pool, JOB_DETAIL, 0, a2, pool_test_work, free, free));
    assert(http_pool_submit(pool, JOB_DETAIL, 1, a3, pool_test_work, free, free));
    assert(http_pool_submit(pool, JOB_SPONSORBLOCK, 1, playback_lookup, pool_test_work, free, free));
    bool got_sponsorblock = false;

#ifdef _WIN32
    HANDLE nh = (HANDLE)http_pool_notify_handle(pool);
    assert(nh != NULL);
    bool got_valid = false;
    for (int iter = 0; iter < 50 && (!got_valid || !got_sponsorblock); iter++) {
        WaitForSingleObject(nh, 100);
        http_pool_drain_notify(pool);
#else
    int nfd = http_pool_notify_fd(pool);
    bool got_valid = false;
    for (int iter = 0; iter < 50 && (!got_valid || !got_sponsorblock); iter++) {
        struct pollfd pfd = {.fd = nfd, .events = POLLIN};
        poll(&pfd, 1, 100);
        http_pool_drain_notify(pool);
#endif
        HttpResult res;
        while (http_pool_pop_result(pool, &res)) {
            if (res.kind == RES_JOB_DONE && res.job_type == JOB_DETAIL && res.request_gen == 1) {
                assert(res.data != NULL && *(int *)res.data == 103);
                got_valid = true;
            } else if (res.kind == RES_JOB_DONE && res.job_type == JOB_SPONSORBLOCK) {
                assert(res.request_gen == 1 && res.data && *(int *)res.data == 104);
                got_sponsorblock = true;
            }
            http_result_free(&res);
        }
    }
    assert(got_valid && got_sponsorblock);
    assert(ran_playback_lookup == 1);
    assert(ran_valid_detail == 1);
    assert(ran_stale_search == 0);
    assert(ran_stale_detail == 0);

    http_pool_destroy(pool);
}

static void test_config_members_only_and_download(void) {
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_dl", tmpdir, sizeof(tmpdir));

    char cfg_file[PATH_MAX + 32];
    snprintf(cfg_file, sizeof(cfg_file), "%s/tuitube.json", tmpdir);
    const char *cfg_json =
        "{\n"
        "  \"download_dir\": \"~/MyVideos\"\n"
        "}\n";
    assert(tt_write_file_atomic(cfg_file, cfg_json, strlen(cfg_json)));

    TuiTubeConfig cfg;
    assert(config_load(&cfg, tmpdir));
    assert(cfg.hide_members_only == true);
    assert(cfg.hide_shorts == false && cfg.feed_hide_shorts == false);
    assert(cfg.download_dir && strcmp(cfg.download_dir, "~/MyVideos") == 0);

    char *resolved = config_resolve_download_dir(&cfg);
    assert(resolved != NULL);
    assert(strstr(resolved, "/MyVideos") != NULL);
    free(resolved);

    assert(config_action_from_string("download_video") == ACT_DOWNLOAD_VIDEO);
    assert(config_match_keybinding(&cfg, TT_MOD_CTRL, XKB_KEY_s) == ACT_DOWNLOAD_VIDEO);

    char shortcut[32];
    assert(config_format_action_shortcut(&cfg, ACT_DOWNLOAD_VIDEO, shortcut, sizeof(shortcut)));
    assert(strcmp(shortcut, "Ctrl+S") == 0);

    config_free(&cfg);

    /* Alias "hide_member_videos" + relative download_dir */
    const char *alias_json =
        "{\n"
        "  \"hide_member_videos\": false,\n"
        "  \"download_dir\": \"saved\"\n"
        "}\n";
    assert(tt_write_file_atomic(cfg_file, alias_json, strlen(alias_json)));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.hide_members_only == false);
    resolved = config_resolve_download_dir(&cfg);
    char expected_rel[PATH_MAX + 16];
    snprintf(expected_rel, sizeof(expected_rel), "%s/saved", cfg.config_dir);
    assert(resolved && strcmp(resolved, expected_rel) == 0);
    free(resolved);
    config_free(&cfg);

    const char *visibility_json = "{\"hide_members_only\": false}";
    assert(tt_write_file_atomic(cfg_file, visibility_json, strlen(visibility_json)));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.hide_members_only == false);
    config_free(&cfg);

    const char *shorts_json = "{\"hide_shorts\": true, \"feed_hide_shorts\": false}";
    assert(tt_write_file_atomic(cfg_file, shorts_json, strlen(shorts_json)));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.hide_shorts == true && cfg.feed_hide_shorts == false);
    config_free(&cfg);

    char override_file[PATH_MAX + 32];
    snprintf(override_file, sizeof(override_file), "%s/override.json", tmpdir);
    for (int general = 0; general < 2; general++) {
        for (int feed = 0; feed < 2; feed++) {
            char json[96];
            snprintf(json, sizeof(json), "{\"hide_shorts\":%s,\"feed_hide_shorts\":%s}",
                     general ? "true" : "false", feed ? "true" : "false");
            assert(tt_write_file_atomic(override_file, json, strlen(json)));
            assert(config_load_from(&cfg, tmpdir, override_file));
            assert(cfg.hide_shorts == (bool)general && cfg.feed_hide_shorts == (bool)feed);
            config_free(&cfg);
        }
    }
    test_unlink_file(override_file);

    const char *invalid_shorts_json = "{\"hide_shorts\": \"yes\", \"feed_hide_shorts\": 1}";
    assert(tt_write_file_atomic(cfg_file, invalid_shorts_json, strlen(invalid_shorts_json)));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.hide_shorts == false && cfg.feed_hide_shorts == false);
    config_free(&cfg);

    const char *conflict_json = "{\"hide_members_only\": true, \"hide_member_videos\": false}";
    assert(tt_write_file_atomic(cfg_file, conflict_json, strlen(conflict_json)));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.hide_members_only == true);
    config_free(&cfg);

    test_unlink_file(cfg_file);
    test_rmdir(tmpdir);

    /* Download progress template parsing */
    double p = -1.0;
    assert(player_parse_ytdlp_progress_line("TT_DL:524288:1048576:NA: 50.0%", &p));
    assert(p > 0.49 && p < 0.51);
    assert(player_parse_ytdlp_progress_line("TT_DL:250:NA:1000: 25.0%", &p));
    assert(p > 0.24 && p < 0.26);
    assert(player_parse_ytdlp_progress_line("TT_DL:NA:NA:NA: 73.5%", &p));
    assert(p > 0.73 && p < 0.74);
    assert(!player_parse_ytdlp_progress_line("other line", &p));
}

static void test_wayland_shm_sizing_and_scaling(void) {
    int pw = 0, ph = 0;

    /* 4K @ 125% (scale_120 = 150) -> exact 3840 x 2160 */
    assert(tt_shm_target_dims(3072, 1728, 150u, 2, &pw, &ph));
    assert(pw == 3840 && ph == 2160);

    /* 1440p @ 125% (scale_120 = 150) -> exact 2560 x 1440 */
    assert(tt_shm_target_dims(2048, 1152, 150u, 2, &pw, &ph));
    assert(pw == 2560 && ph == 1440);

    /* 1440p @ 150% (scale_120 = 180) and 175% (scale_120 = 210) */
    assert(tt_shm_target_dims(1707, 960, 180u, 2, &pw, &ph));
    assert(pw == 2561 && ph == 1440);
    assert(tt_shm_target_dims(1463, 823, 210u, 2, &pw, &ph));
    assert(pw == 2560 && ph == 1440);

    /* Halfway-away-from-zero rounding: 102*1.25 = 127.5 -> 128, 50*1.25 = 62.5 -> 63 */
    assert(tt_shm_target_dims(102, 50, 150u, 1, &pw, &ph));
    assert(pw == 128 && ph == 63);

    /* Scale_120 clamping: [60, 480] */
    assert(tt_shm_target_dims(100, 100, 10u, 2, &pw, &ph));
    assert(pw == 50 && ph == 50);
    assert(tt_shm_target_dims(100, 100, 999u, 1, &pw, &ph));
    assert(pw == 400 && ph == 400);

    /* Integer fallback (scale_120 == 0) with int_scale clamped to [1, 4] */
    assert(tt_shm_target_dims(1024, 640, 0u, 0, &pw, &ph));
    assert(pw == 1024 && ph == 640);
    assert(tt_shm_target_dims(1024, 640, 0u, 2, &pw, &ph));
    assert(pw == 2048 && ph == 1280);
    assert(tt_shm_target_dims(500, 300, 0u, 8, &pw, &ph));
    assert(pw == 2000 && ph == 1200);

    /* Invalid & INT32_MAX overflow bounds */
    assert(!tt_shm_target_dims(0, 640, 120u, 1, &pw, &ph));
    assert(!tt_shm_target_dims(640, -1, 120u, 1, &pw, &ph));
    assert(!tt_shm_target_dims(640, 480, 120u, 1, NULL, &ph));
    assert(!tt_shm_target_dims(640, 480, 120u, 1, &pw, NULL));
    assert(!tt_shm_target_dims(32768, 100, 0u, 1, &pw, &ph));
    assert(!tt_shm_target_dims(25000, 25000, 0u, 1, &pw, &ph));

    /* 256 KiB alignment without power-of-two bloat */
    assert(tt_shm_pool_capacity(0) == 0);
    assert(tt_shm_pool_capacity((size_t)INT32_MAX + 1u) == 0);
    assert(tt_shm_pool_capacity(1) == TT_SHM_ALIGN_BYTES);
    assert(tt_shm_pool_capacity(TT_SHM_ALIGN_BYTES) == TT_SHM_ALIGN_BYTES);
    assert(tt_shm_pool_capacity(TT_SHM_ALIGN_BYTES + 1u) == 2u * TT_SHM_ALIGN_BYTES);
    size_t uhd_bytes = 3840u * 2160u * 4u; /* 33,177,600 bytes */
    size_t uhd_cap = tt_shm_pool_capacity(uhd_bytes);
    assert(uhd_cap >= uhd_bytes);
    assert(uhd_cap % TT_SHM_ALIGN_BYTES == 0);
    assert(uhd_cap - uhd_bytes < TT_SHM_ALIGN_BYTES);
    assert(tt_shm_pool_capacity((size_t)INT32_MAX) == (size_t)INT32_MAX);

    /* 512 KiB shrink threshold */
    assert(!tt_shm_should_shrink(0, 1024u * 1024u));
    assert(!tt_shm_should_shrink(1024u * 1024u, 1024u * 1024u));
    assert(!tt_shm_should_shrink(512u * 1024u + 1u, 1024u * 1024u));
    assert(tt_shm_should_shrink(512u * 1024u, 1024u * 1024u));
    assert(tt_shm_should_shrink(1024u * 640u * 4u, uhd_cap));
}

static void test_mpv_osd_dims_and_script_opts(void) {
    int pw = 0, ph = 0, lw = 0, lh = 0;

    /* 1080p @ 1.0x */
    assert(tt_mpv_osd_dims(1920, 1080, 1.0, &pw, &ph, &lw, &lh));
    assert(pw == 1920 && ph == 1080 && lw == 1920 && lh == 1080);

    /* 4K @ 1.5x -> logical 2560x1440 */
    assert(tt_mpv_osd_dims(3840, 2160, 1.5, &pw, &ph, &lw, &lh));
    assert(pw == 3840 && ph == 2160 && lw == 2560 && lh == 1440);

    /* Clamping [0.5, 4.0] and NaN/Inf/non-positive fallback to 1.0 */
    assert(tt_mpv_osd_dims(1000, 500, 0.1, &pw, &ph, &lw, &lh));
    assert(lw == 2000 && lh == 1000);
    assert(tt_mpv_osd_dims(1000, 500, 10.0, &pw, &ph, &lw, &lh));
    assert(lw == 250 && lh == 125);
    assert(tt_mpv_osd_dims(1000, 500, -2.0, &pw, &ph, &lw, &lh));
    assert(lw == 1000 && lh == 500);
    assert(tt_mpv_osd_dims(1000, 500, NAN, &pw, &ph, &lw, &lh));
    assert(lw == 1000 && lh == 500);
    assert(tt_mpv_osd_dims(1000, 500, INFINITY, &pw, &ph, &lw, &lh));
    assert(lw == 1000 && lh == 500);

    /* Bounds rejections */
    assert(!tt_mpv_osd_dims(0, 720, 1.0, &pw, &ph, &lw, &lh));
    assert(!tt_mpv_osd_dims(1280, -1, 1.0, &pw, &ph, &lw, &lh));
    assert(!tt_mpv_osd_dims(32768, 100, 1.0, &pw, &ph, &lw, &lh));
    assert(!tt_mpv_osd_dims(25000, 25000, 1.0, &pw, &ph, &lw, &lh));
    assert(!tt_mpv_osd_dims(1280, 720, 1.0, NULL, &ph, &lw, &lh));

    /* script-opts parsing */
    char dir[PATH_MAX];
    assert(!tt_mpv_parse_script_opt_config_dir(NULL, dir, sizeof(dir)));
    assert(!tt_mpv_parse_script_opt_config_dir("uosc-color=fg,other=1", dir, sizeof(dir)));
    assert(tt_mpv_parse_script_opt_config_dir("uosc-color=1,tuitube-config_dir=/tmp/tt_cfg,other=2", dir, sizeof(dir)));
    assert(strcmp(dir, "/tmp/tt_cfg") == 0);

    /* Length-prefixed %<len>% value with embedded comma */
    assert(tt_mpv_parse_script_opt_config_dir("foo=bar,tuitube-config_dir=%12%/a,b/tuitube,baz=9", dir, sizeof(dir)));
    assert(strcmp(dir, "/a,b/tuitube") == 0);

    /* Underscore key & ~ expansion */
    assert(tt_mpv_parse_script_opt_config_dir("tuitube_config_dir=~/my_tuitube", dir, sizeof(dir)));
    assert(strstr(dir, "/my_tuitube") != NULL && tt_is_abs_path(dir));

    /* Buffer too small */
    char tiny[8];
    assert(!tt_mpv_parse_script_opt_config_dir("tuitube-config_dir=/very/long/path", tiny, sizeof(tiny)));
    assert(tiny[0] == '\0');
}

static void test_mpv_key_mouse_and_unicode_parsing(void) {
    TtMpvKeyEvent ev;

    /* Invalid states / args */
    assert(!tt_mpv_parse_key_event(NULL, "ESC", "", NULL, &ev));
    assert(!tt_mpv_parse_key_event("x-m", "ESC", "", NULL, &ev));
    assert(!tt_mpv_parse_key_event("d-m", "", "", NULL, &ev));

    /* Named key & canceled state */
    assert(tt_mpv_parse_key_event("d-m", "ESC", "", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_KEY && ev.pressed && !ev.repeat && ev.keysym == XKB_KEY_Escape && ev.mods == 0);

    assert(tt_mpv_parse_key_event("d-c", "ESC", "", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_KEY && !ev.pressed);

    /* Modifiers & shifted uppercase letter */
    assert(tt_mpv_parse_key_event("d-m", "Ctrl+Alt+f", "", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_KEY && ev.pressed);
    assert(ev.mods == (TT_MOD_CTRL | TT_MOD_ALT) && ev.keysym == 'f' && ev.utf8[0] == '\0');

    assert(tt_mpv_parse_key_event("r-m", "J", "J", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_KEY && ev.pressed && ev.repeat);
    assert((ev.mods & TT_MOD_SHIFT) != 0 && ev.keysym == 'J' && strcmp(ev.utf8, "J") == 0);

    assert(tt_mpv_parse_key_event("d-m", "Meta+Left", "", NULL, &ev));
    assert(ev.mods == TT_MOD_SUPER && ev.keysym == XKB_KEY_Left);

    assert(tt_mpv_parse_key_event("d-m", "SHARP", "", NULL, &ev));
    assert(ev.keysym == '#' && strcmp(ev.utf8, "#") == 0);

    assert(tt_mpv_parse_key_event("d-m", "KP_DIVIDE", "", NULL, &ev));
    assert(ev.keysym == XKB_KEY_slash && strcmp(ev.utf8, "/") == 0);

    /* Mouse buttons & press pulse */
    assert(tt_mpv_parse_key_event("p-m", "MBTN_LEFT", "", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_BUTTON && ev.mouse_btn == 1 && ev.pressed && ev.is_press_pulse && !ev.double_click);

    assert(tt_mpv_parse_key_event("d-m", "MBTN_LEFT_DBL", "", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_BUTTON && ev.mouse_btn == 1 && ev.double_click);
    assert(!tt_mpv_parse_key_event("u-m", "MBTN_LEFT_DBL", "", NULL, &ev));

    assert(tt_mpv_parse_key_event("d-m", "MBTN_BACK", "", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_BUTTON && ev.mouse_btn == 4);

    /* Wheel direction & scale */
    assert(tt_mpv_parse_key_event("d-m", "WHEEL_DOWN", "", "2.0", &ev));
    assert(ev.kind == TT_MPV_INPUT_WHEEL && ev.wheel_dy > 0.0 && ev.wheel_dy == 30.0);
    assert(tt_mpv_parse_key_event("d-m", "WHEEL_UP", "", "1.0", &ev));
    assert(ev.kind == TT_MPV_INPUT_WHEEL && ev.wheel_dy < 0.0 && ev.wheel_dy == -15.0);
    assert(!tt_mpv_parse_key_event("u-m", "WHEEL_DOWN", "", "1.0", &ev));

    /* ANY_UNICODE: single ASCII shortcut vs multi-byte Vietnamese UTF-8 */
    assert(tt_mpv_parse_key_event("d-m", "ANY_UNICODE", "?", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_KEY && ev.keysym == XKB_KEY_question && strcmp(ev.utf8, "?") == 0);

    assert(tt_mpv_parse_key_event("d-m", "ANY_UNICODE", "\xE1\xBA\xBF", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_KEY && ev.keysym == XKB_KEY_NoSymbol);
    assert(strcmp(ev.utf8, "\xE1\xBA\xBF") == 0);

    assert(tt_mpv_parse_key_event("d-m", "ANY_UNICODE", "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t", NULL, &ev));
    assert(ev.kind == TT_MPV_INPUT_KEY && ev.keysym == XKB_KEY_NoSymbol);
    assert(strcmp(ev.utf8, "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t") == 0);
}

static void test_config_explicit_format_and_slang_flags(void) {
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_mpvcfg", tmpdir, sizeof(tmpdir));

    char cfg_file[PATH_MAX + 32];
    snprintf(cfg_file, sizeof(cfg_file), "%s/tuitube.json", tmpdir);

    /* Absent -> has_video_format == false, has_sub_language == false */
    const char *empty_cfg = "{ \"theme\": \"dark\" }\n";
    assert(tt_write_file_atomic(cfg_file, empty_cfg, strlen(empty_cfg)));
    TuiTubeConfig cfg;
    assert(config_load(&cfg, tmpdir));
    assert(!cfg.has_video_format);
    assert(!cfg.has_sub_language);
    config_free(&cfg);

    /* Empty strings -> still false */
    const char *blank_cfg = "{ \"video_format\": \"\", \"sub_language\": \"\" }\n";
    assert(tt_write_file_atomic(cfg_file, blank_cfg, strlen(blank_cfg)));
    assert(config_load(&cfg, tmpdir));
    assert(!cfg.has_video_format);
    assert(!cfg.has_sub_language);
    config_free(&cfg);

    /* Explicit non-empty strings -> true */
    const char *set_cfg = "{ \"video_format\": \"720p\", \"sub_language\": \"ja,en\" }\n";
    assert(tt_write_file_atomic(cfg_file, set_cfg, strlen(set_cfg)));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.has_video_format);
    assert(cfg.has_sub_language);
    assert(strcmp(cfg.video_format, "720p") == 0);
    assert(strcmp(cfg.sub_language, "ja,en") == 0);
    config_free(&cfg);

    test_unlink_file(cfg_file);
    test_rmdir(tmpdir);
}

static void test_thumb_cache_flush_ram_and_drop_jobs(void) {
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_tc", tmpdir, sizeof(tmpdir));

    ThumbCache *tc = thumb_cache_create(tmpdir);
    assert(tc != NULL);

    const uint8_t dummy[] = {1, 2, 3, 4};
    assert(thumb_disk_save(tc, "k1", dummy, sizeof(dummy)));

    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 16, 16);
    thumb_cache_put(tc, "k1", s);
    cairo_surface_destroy(s);
    assert(thumb_cache_get(tc, "k1") != NULL);

    /* Flush RAM only: in-memory surface evicted, disk cache preserved */
    thumb_cache_flush_ram(tc);
    assert(thumb_cache_get(tc, "k1") == NULL);

    size_t dlen = 0;
    uint8_t *disk = thumb_disk_load(tc, "k1", &dlen);
    assert(disk != NULL && dlen == sizeof(dummy));
    free(disk);

    char *other = tt_path_join(tmpdir, "player-state.json");
    assert(other && tt_write_file_atomic(other, "metadata", 8));
    thumb_disk_prune(tmpdir, sizeof(dummy));
    assert(tt_file_exists(other));
    disk = thumb_disk_load(tc, "k1", &dlen);
    assert(disk && dlen == sizeof(dummy));
    free(disk);
    thumb_disk_prune(tmpdir, sizeof(dummy) - 1);
    assert(thumb_disk_load(tc, "k1", &dlen) == NULL);
    assert(tt_file_exists(other));
#ifndef _WIN32
    assert(thumb_disk_save(tc, "new", dummy, sizeof(dummy)));
    assert(thumb_disk_save(tc, "old", dummy, sizeof(dummy)));
    char *old_thumb = tt_path_join(tmpdir, "old.img");
    const struct utimbuf old_time = {1, 1};
    assert(old_thumb && utime(old_thumb, &old_time) == 0);
    thumb_disk_prune(tmpdir, sizeof(dummy));
    assert(!tt_file_exists(old_thumb));
    disk = thumb_disk_load(tc, "new", &dlen);
    assert(disk && dlen == sizeof(dummy));
    free(disk);
    free(old_thumb);
#endif
    test_unlink_file(other);
    free(other);
    thumb_cache_clear(tc);
    thumb_cache_destroy(tc);
    test_rmdir(tmpdir);

    /* Drop queued thumbnail jobs cleanly */
    HttpPool *pool = http_pool_create(1);
    assert(pool != NULL);
    http_pool_drop_thumbnails(pool);
    http_pool_destroy(pool);
}

#ifdef _WIN32
static void test_win32_executable_icons(void) {
    const wchar_t *paths[] = {L"./tuitube.exe", L"./tuitube-debug.exe"};
    const int sizes[] = {16, 32};
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        HMODULE module = LoadLibraryExW(paths[i], NULL,
                                      LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        assert(module != NULL);
        HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(IDI_TUITUBE), RT_GROUP_ICON);
        assert(resource != NULL);
        assert(SizeofResource(module, resource) > 0);
        for (size_t j = 0; j < sizeof(sizes) / sizeof(sizes[0]); j++) {
            HICON icon = (HICON)LoadImageW(module, MAKEINTRESOURCEW(IDI_TUITUBE),
                                         IMAGE_ICON, sizes[j], sizes[j], 0);
            assert(icon != NULL);
            assert(DestroyIcon(icon));
        }
        assert(FreeLibrary(module));
    }
}
#endif

static void test_win32_cmdline_quoting(void) {
    StrBuf sb;
    sb_init(&sb);

    assert(tt_win32_quote_arg("yt-dlp", &sb));
    assert(strcmp(sb.data, "yt-dlp") == 0);

    sb_clear(&sb);
    assert(tt_win32_quote_arg("", &sb));
    assert(strcmp(sb.data, "\"\"") == 0);

    sb_clear(&sb);
    assert(tt_win32_quote_arg("hello world", &sb));
    assert(strcmp(sb.data, "\"hello world\"") == 0);

    sb_clear(&sb);
    assert(tt_win32_quote_arg("say \"hi\"", &sb));
    assert(strcmp(sb.data, "\"say \\\"hi\\\"\"") == 0);

    sb_clear(&sb);
    assert(tt_win32_quote_arg("C:\\Users\\test\\file.mp4", &sb));
    assert(strcmp(sb.data, "C:\\Users\\test\\file.mp4") == 0);

    sb_clear(&sb);
    assert(tt_win32_quote_arg("C:\\Program Files\\mpv\\mpv.exe", &sb));
    assert(strcmp(sb.data, "\"C:\\Program Files\\mpv\\mpv.exe\"") == 0);

    sb_clear(&sb);
    assert(tt_win32_quote_arg("a\\\"b", &sb));
    assert(strcmp(sb.data, "\"a\\\\\\\"b\"") == 0);

    sb_clear(&sb);
    assert(tt_win32_quote_arg("C:\\my dir\\", &sb));
    assert(strcmp(sb.data, "\"C:\\my dir\\\\\"") == 0);
    sb_free(&sb);

    const char *argv[] = {
        "C:\\Program Files\\mpv\\mpv.exe",
        "--force-media-title=a \"b\"\\",
        "",
        "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
        NULL
    };
    char *cmd = tt_win32_build_cmdline(argv);
    assert(cmd != NULL);
    assert(strcmp(cmd,
                  "\"C:\\Program Files\\mpv\\mpv.exe\" "
                  "\"--force-media-title=a \\\"b\\\"\\\\\" "
                  "\"\" "
                  "https://www.youtube.com/watch?v=dQw4w9WgXcQ") == 0);
    free(cmd);
}

static void test_windows_paths_and_script_opts(void) {
    assert(tt_is_abs_path("/usr/local/bin"));
    assert(tt_is_abs_path("C:/Users/alice"));
    assert(tt_is_abs_path("D:\\Media\\yt"));
    assert(tt_is_abs_path("C:"));
    assert(tt_is_abs_path("\\\\server\\share\\folder"));
    assert(!tt_is_abs_path(""));
    assert(!tt_is_abs_path("relative/path"));
    assert(!tt_is_abs_path("C:relative"));

    char *j1 = tt_path_join("C:\\Users\\alice", "tuitube.json");
    assert(j1 && strcmp(j1, "C:\\Users\\alice/tuitube.json") == 0);
    free(j1);

    char *j2 = tt_path_join("C:\\", "tuitube.json");
    assert(j2 && strcmp(j2, "C:\\tuitube.json") == 0);
    free(j2);

    char *j3 = tt_path_join("C:\\Users\\alice", "D:\\override\\cfg.json");
    assert(j3 && strcmp(j3, "D:\\override\\cfg.json") == 0);
    free(j3);

    char dir[PATH_MAX];
    assert(tt_mpv_parse_script_opt_config_dir(
        "foo=1,tuitube-config_dir=C:\\Users\\alice\\tuitube,bar=2", dir, sizeof(dir)));
    assert(strcmp(dir, "C:\\Users\\alice\\tuitube") == 0);

    assert(tt_mpv_parse_script_opt_config_dir(
        "tuitube_config_dir=~\\win_cfg", dir, sizeof(dir)));
    assert(strstr(dir, "\\win_cfg") != NULL && tt_is_abs_path(dir));
}

static void write_u16be(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFFu);
}

static void write_u32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static void test_ttf_family_name_parser(void) {
    char fam[128];

    /* Invalid / corrupt / truncated inputs must fail safely */
    assert(!tt_ttf_read_family_name(NULL, 100, fam, sizeof(fam)));
    const uint8_t tiny[8] = {0};
    assert(!tt_ttf_read_family_name(tiny, sizeof(tiny), fam, sizeof(fam)));
    const uint8_t bad_magic[16] = {'B', 'A', 'D', '!'};
    assert(!tt_ttf_read_family_name(bad_magic, sizeof(bad_magic), fam, sizeof(fam)));

    /* Minimal SFNT with nameID=1 (Mac Roman) + nameID=16 (Win UTF-16BE English) */
    uint8_t sfnt[256];
    memset(sfnt, 0, sizeof(sfnt));
    write_u32be(sfnt + 0, 0x00010000u);
    write_u16be(sfnt + 4, 1); /* numTables */
    /* Table record at offset 12: 'name' */
    write_u32be(sfnt + 12, 0x6E616D65u);
    write_u32be(sfnt + 20, 28);  /* offset */
    write_u32be(sfnt + 24, 128); /* length */

    /* 'name' header at 28 */
    uint8_t *nt = sfnt + 28;
    write_u16be(nt + 0, 0);
    write_u16be(nt + 2, 2);  /* count */
    write_u16be(nt + 4, 30); /* stringOffset = 6 + 2*12 */

    /* Record 0: Mac Roman nameID=1 ("OldFam") */
    write_u16be(nt + 6 + 0, 1);  /* platformID */
    write_u16be(nt + 6 + 2, 0);  /* encodingID */
    write_u16be(nt + 6 + 4, 0);  /* languageID */
    write_u16be(nt + 6 + 6, 1);  /* nameID */
    write_u16be(nt + 6 + 8, 6);  /* length */
    write_u16be(nt + 6 + 10, 0); /* offset */
    memcpy(nt + 30, "OldFam", 6);

    /* Record 1: Windows Unicode BMP English nameID=16 ("JetBrains") */
    const char *pref = "JetBrains";
    size_t plen = strlen(pref);
    write_u16be(nt + 18 + 0, 3);
    write_u16be(nt + 18 + 2, 1);
    write_u16be(nt + 18 + 4, 0x0409u);
    write_u16be(nt + 18 + 6, 16);
    write_u16be(nt + 18 + 8, (uint16_t)(plen * 2u));
    write_u16be(nt + 18 + 10, 6);
    for (size_t i = 0; i < plen; i++) {
        write_u16be(nt + 30 + 6 + i * 2u, (uint16_t)(unsigned char)pref[i]);
    }

    assert(tt_ttf_read_family_name(sfnt, 28 + 128, fam, sizeof(fam)));
    assert(strcmp(fam, "JetBrains") == 0);

    /* Corrupt name table length past buffer -> must fail safely */
    write_u32be(sfnt + 24, 99999u);
    assert(!tt_ttf_read_family_name(sfnt, 28 + 128, fam, sizeof(fam)));
    write_u32be(sfnt + 24, 128);

    /* TTC ('ttcf') container pointing to an OTTO font with surrogate pair + UTF-8 */
    uint8_t ttc[320];
    memset(ttc, 0, sizeof(ttc));
    write_u32be(ttc + 0, 0x74746366u); /* 'ttcf' */
    write_u32be(ttc + 4, 0x00010000u);
    write_u32be(ttc + 8, 1);  /* numFonts */
    write_u32be(ttc + 12, 32); /* offset to font 0 */

    uint8_t *f0 = ttc + 32;
    write_u32be(f0 + 0, 0x4F54544Fu); /* 'OTTO' */
    write_u16be(f0 + 4, 1);
    write_u32be(f0 + 12, 0x6E616D65u);
    write_u32be(f0 + 20, 32 + 28);
    write_u32be(f0 + 24, 64);

    uint8_t *nt2 = f0 + 28;
    write_u16be(nt2 + 2, 1);
    write_u16be(nt2 + 4, 18);
    write_u16be(nt2 + 6 + 0, 3);
    write_u16be(nt2 + 6 + 2, 10);
    write_u16be(nt2 + 6 + 4, 0x0409u);
    write_u16be(nt2 + 6 + 6, 1);
    write_u16be(nt2 + 6 + 8, 6); /* 3 UTF-16 code units: U+1F3B5 + 'A' */
    write_u16be(nt2 + 6 + 10, 0);
    write_u16be(nt2 + 18 + 0, 0xD83Cu);
    write_u16be(nt2 + 18 + 2, 0xDFB5u);
    write_u16be(nt2 + 18 + 4, 'A');

    assert(tt_ttf_read_family_name(ttc, sizeof(ttc), fam, sizeof(fam)));
    assert(strcmp(fam, "\xF0\x9F\x8E\xB5" "A") == 0);
}

static bool binding_line_matches(const char *buffer, const char *line) {
    size_t len = strlen(line);
    assert(len && line[len - 1] == '\n');
    for (const char *p = buffer; (p = strstr(p, line)) != NULL; p++)
        if (p == buffer || p[-1] == '\n') return true;
    return false;
}

static void test_mpv_overlay_section_close_win_and_bindings(void) {
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);

    StrBuf sb;
    sb_init(&sb);

    /* 1. Default config & CLOSE_WIN fallback */
    assert(config_build_mpv_overlay_section(&cfg, "tuitube", NULL, &sb));
    assert(sb.data != NULL);
    assert(strncmp(sb.data, "CLOSE_WIN quit\n", 15) == 0 ||
           strstr(sb.data, "\nCLOSE_WIN quit\n") != NULL);

    const char *navigation[]={"Shift+F10", "F6", "Shift+F6", "TAB", "Shift+TAB", "UP", "DOWN", "HOME", "END"};
    for(size_t i=0;i<sizeof(navigation)/sizeof(*navigation);i++) {
        char line[128];
        snprintf(line,sizeof(line),"%s%s script-binding tuitube/input\n",navigation[i],
            (!strcmp(navigation[i],"UP") || !strcmp(navigation[i],"DOWN")) ? " repeatable" : "");
        assert(binding_line_matches(sb.data,line));
    }

    const char *modified = "Shift+F6 script-binding tuitube/input\nShift+TAB script-binding tuitube/input\n";
    assert(!binding_line_matches(modified, "F6 script-binding tuitube/input\n"));
    assert(!binding_line_matches(modified, "TAB script-binding tuitube/input\n"));
    assert(binding_line_matches(modified, "Shift+F6 script-binding tuitube/input\n"));
    assert(binding_line_matches(modified, "Shift+TAB script-binding tuitube/input\n"));
    assert(!binding_line_matches("UP script-binding tuitube/input\n", "UP repeatable script-binding tuitube/input\n"));

    /* Sanitization fallbacks */
    static const char *const invalid_cmds[] = {
        "",
        "   \t  ",
        "ignore",
        "IGNORE",
        "# comment",
        "quit\nset pause yes",
        "quit\r\nset pause yes",
        "noop",
        "script-binding tuitube/noop"
    };
    for (size_t i = 0; i < sizeof(invalid_cmds) / sizeof(invalid_cmds[0]); i++) {
        assert(config_build_mpv_overlay_section(&cfg, "tuitube", invalid_cmds[i], &sb));
        assert(strncmp(sb.data, "CLOSE_WIN quit\n", 15) == 0 ||
               strstr(sb.data, "\nCLOSE_WIN quit\n") != NULL);
    }

    /* CLOSE_WIN appears before UNMAPPED, and UNMAPPED is the final line */
    const char *close_pos = strstr(sb.data, "CLOSE_WIN quit\n");
    const char *unmapped_line = "UNMAPPED repeatable script-binding tuitube/noop\n";
    const char *unmapped_pos = strstr(sb.data, unmapped_line);
    assert(close_pos != NULL && unmapped_pos != NULL);
    assert(close_pos < unmapped_pos);
    assert(unmapped_pos + strlen(unmapped_line) == sb.data + sb.len);

    /* No WM-specific shortcut hardcoded under default config */
    assert(strstr(sb.data, "Meta+q") == NULL);
    assert(strstr(sb.data, "Meta+Q") == NULL);
    assert(strstr(sb.data, "Super+q") == NULL);
    assert(strstr(sb.data, "Super+Q") == NULL);

    /* Core overlay bindings remain present */
    assert(strstr(sb.data, "F12 script-binding tuitube/toggle\n") != NULL);
    assert(strstr(sb.data, "Ctrl+q script-binding tuitube/input\n") != NULL);
    assert(strstr(sb.data, "ANY_UNICODE repeatable script-binding tuitube/input\n") != NULL);

    /* 2. Custom host CLOSE_WIN command preservation */
    assert(config_build_mpv_overlay_section(&cfg, "tuitube", "  quit-watch-later  ", &sb));
    assert(strstr(sb.data, "CLOSE_WIN quit-watch-later\n") != NULL);

    assert(config_build_mpv_overlay_section(&cfg, "tuitube", "quit 4", &sb));
    assert(strstr(sb.data, "CLOSE_WIN quit 4\n") != NULL);

    /* 3. config_mpv_key_name() & custom tuitube.json modifier keybindings */
    char kname[16];
    assert(config_mpv_key_name(XKB_KEY_Q, kname, sizeof(kname)) && strcmp(kname, "q") == 0);
    assert(config_mpv_key_name(XKB_KEY_F4, kname, sizeof(kname)) && strcmp(kname, "F4") == 0);
    assert(config_mpv_key_name(XKB_KEY_Return, kname, sizeof(kname)) && strcmp(kname, "ENTER") == 0);
    assert(config_mpv_key_name(XKB_KEY_BackSpace, kname, sizeof(kname)) && strcmp(kname, "BS") == 0);
    assert(config_mpv_key_name(XKB_KEY_bracketright, kname, sizeof(kname)) && strcmp(kname, "]") == 0);
    assert(!config_mpv_key_name(XKB_KEY_NoSymbol, kname, sizeof(kname)));

    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_ovsec", tmpdir, sizeof(tmpdir));
    char cfg_file[PATH_MAX + 32];
    snprintf(cfg_file, sizeof(cfg_file), "%s/tuitube.json", tmpdir);
    const char *json_cfg =
        "{ \"key_bindings\": [ { \"action\": \"show_feed\", \"mod\": \"SUPER\", \"key\": \"R\" } ] }\n";
    assert(tt_write_file_atomic(cfg_file, json_cfg, strlen(json_cfg)));

    TuiTubeConfig cfg2;
    assert(config_load(&cfg2, tmpdir));
    assert(config_build_mpv_overlay_section(&cfg2, "custom_client", NULL, &sb));
    assert(strstr(sb.data, "Meta+r script-binding custom_client/input\n") != NULL);
    assert(strstr(sb.data, "CLOSE_WIN quit\n") != NULL);

    config_free(&cfg2);
    test_unlink_file(cfg_file);
    test_rmdir(tmpdir);
    sb_free(&sb);
    config_free(&cfg);
}

static void test_player_launch_and_exe_resolution(void) {
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);

    MediaItem vid = {0};
    vid.kind = ITEM_VIDEO;
    snprintf(vid.id, sizeof(vid.id), "dQw4w9WgXcQ");
    vid.title = tt_strdup("Launch Test");

    char err[256] = {0};

    /* Nonexistent player must fail with a clear diagnostic */
    free(cfg.player_path);
    cfg.player_path = tt_strdup("tuitube_definitely_missing_player_99999");
    assert(!player_launch(&cfg, &vid, err, sizeof(err)));
    assert(strstr(err, "Failed to launch player:") != NULL);

    /* Real executable must spawn cleanly (catches invalid CreateProcessW flags on Windows) */
    free(cfg.player_path);
#ifdef _WIN32
    char *cmd_exe = tt_win32_resolve_exe("cmd");
    assert(cmd_exe != NULL && tt_file_exists(cmd_exe));
    free(cmd_exe);
    cfg.player_path = tt_strdup("where");
#else
    cfg.player_path = tt_strdup("true");
#endif
    err[0] = '\0';
    assert(player_launch(&cfg, &vid, err, sizeof(err)));

    media_item_free_fields(&vid);
    config_free(&cfg);
}

static void test_player_reuse_helpers(void) {
    assert(player_reuse_token_valid("0123456789abcdef0123456789abcdef"));
    assert(!player_reuse_token_valid("0123456789abcdef0123456789abcde"));
    assert(!player_reuse_token_valid("0123456789abcdef0123456789abcdef0"));
    assert(!player_reuse_token_valid("0123456789ABCDEF0123456789abcdef"));
    assert(!player_reuse_token_valid("0123456789abcdef0123456789abcde;"));
    assert(!player_reuse_token_valid(NULL));

    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_reuse", tmpdir, sizeof(tmpdir));
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);
    snprintf(cfg.cache_dir, sizeof(cfg.cache_dir), "%s", tmpdir);
    size_t cache_len = strlen(cfg.cache_dir);
    if (cache_len + 1 < sizeof(cfg.cache_dir)) {
        cfg.cache_dir[cache_len] = '/';
        cfg.cache_dir[cache_len + 1] = '\0';
    }
    char state_path[PATH_MAX];
    assert(player_state_path_for(&cfg, state_path, sizeof(state_path)));
    assert(strstr(state_path, "//") == NULL);
    assert(strstr(state_path, "player-state.json") != NULL);

    cfg.cache_dir[0] = '\0';
    assert(!player_state_path_for(&cfg, state_path, sizeof(state_path)));
    config_free(&cfg);
    test_rmdir(tmpdir);
}

static void test_autoplay_target(void) {
    const char *body =
        "{\"contents\":{\"twoColumnWatchNextResults\":{"
        "\"autoplay\":{\"autoplay\":{\"sets\":[{}, {\"autoplayVideo\":{"
        "\"watchEndpoint\":{\"videoId\":\"upnext00001\"}}}]}},"
        "\"secondaryResults\":{\"secondaryResults\":{\"results\":["
        "{\"compactVideoRenderer\":{\"videoId\":\"unrelated01\","
        "\"title\":{\"simpleText\":\"First recommendation\"}}}]}}}}}";
    MediaItem item = {0};
    assert(innertube_parse_autoplay_json(body, strlen(body), "current0001", NULL, 0, true, false, &item));
    assert(!strcmp(item.id, "unrelated01") && item.title &&
           !strcmp(item.title, "First recommendation"));
    media_item_free_fields(&item);
    assert(innertube_parse_autoplay_json(body, strlen(body), "current0001", NULL, 0, false, false, &item));
    assert(strcmp(item.id, "upnext00001") == 0 && !item.title);
    media_item_free_fields(&item);
    assert(!innertube_parse_autoplay_json(body, strlen(body), "upnext00001", NULL, 0, true, false, &item));
    const char *no_target =
        "{\"contents\":{\"twoColumnWatchNextResults\":{"
        "\"secondaryResults\":{\"secondaryResults\":{\"results\":["
        "{\"compactVideoRenderer\":{\"videoId\":\"unrelated01\"}}]}}}}}";
    assert(innertube_parse_autoplay_json(no_target, strlen(no_target), "current0001", NULL, 0, true, false, &item));
    assert(!strcmp(item.id, "unrelated01"));
    media_item_free_fields(&item);

    const char *visited[] = {"earlier0001", "upnext00001", "current0001", "choice00001", "choice00002"};
    const char *response =
        "{\"contents\":{\"twoColumnWatchNextResults\":{"
        "\"autoplay\":{\"autoplay\":{\"sets\":[{\"autoplayVideo\":{"
        "\"watchEndpoint\":{\"videoId\":\"%s\"}}}]}},"
        "\"secondaryResults\":{\"secondaryResults\":{\"results\":["
        "{\"lockupViewModel\":{\"contentType\":\"LOCKUP_CONTENT_TYPE_PLAYLIST\",\"contentId\":\"playlist001\"}},"
        "{\"compactVideoRenderer\":{\"videoId\":\"invalid/id\"}},"
        "{\"compactVideoRenderer\":{\"videoId\":\"current0001\"}},"
        "{\"compactVideoRenderer\":{\"videoId\":\"earlier0001\"}},"
        "{\"compactVideoRenderer\":{\"videoId\":\"members0001\",\"title\":{\"simpleText\":\"Members\"},"
        "\"badges\":[{\"metadataBadgeRenderer\":{\"style\":\"BADGE_STYLE_TYPE_MEMBERS_ONLY\"}}]}},"
        "{\"compactVideoRenderer\":{\"videoId\":\"short000001\",\"title\":{\"simpleText\":\"Short\"},"
        "\"thumbnailOverlays\":[{\"thumbnailOverlayTimeStatusRenderer\":{\"style\":\"SHORTS\"}}]}},"
        "{\"lockupViewModel\":{\"contentType\":\"LOCKUP_CONTENT_TYPE_VIDEO\",\"contentId\":\"choice00001\","
        "\"metadata\":{\"lockupMetadataViewModel\":{\"title\":{\"content\":\"First choice\"}}}}},"
        "{\"compactVideoRenderer\":{\"videoId\":\"choice00002\",\"title\":{\"simpleText\":\"Second choice\"},"
        "\"lengthText\":{\"simpleText\":\"0:15\"}}},"
        "{\"compactVideoRenderer\":{\"videoId\":\"members0001\",\"title\":{\"simpleText\":\"Duplicate without badge\"}}}]}}}}}";
    const struct {
        const char *designation;
        size_t count;
        bool hide_members, hide_shorts;
        const char *id, *title;
    } cases[] = {
        {"choice00002", 3, true, true, "choice00002", "Second choice"},
        {"upnext00001", 2, true, true, "choice00001", "First choice"},
        {"current0001", 3, true, true, "choice00001", "First choice"},
        {"upnext00001", 4, true, true, "choice00002", "Second choice"},
        {"upnext00001", 3, false, true, "members0001", "Members"},
        {"upnext00001", 3, true, false, "short000001", "Short"},
        {"short000001", 3, true, true, "short000001", "Short"},
        {"members0001", 3, true, true, "choice00001", "First choice"},
        {"members0001", 4, true, true, "choice00002", "Second choice"},
        {"upnext00001", 5, true, true, NULL, NULL},
        {"bad/id", 3, true, true, NULL, NULL},
        {"", 3, true, true, NULL, NULL},
        {"upnext00001\\u0000extra", 3, true, true, NULL, NULL},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
        char json[2048];
        int len = snprintf(json, sizeof(json), response, cases[i].designation);
        assert(len > 0 && (size_t)len < sizeof(json));
        bool ok = innertube_parse_autoplay_json(json, (size_t)len, "current0001", visited,
            cases[i].count, cases[i].hide_members, cases[i].hide_shorts, &item);
        assert(ok == (cases[i].id != NULL));
        if (ok) {
            assert(item.kind == ITEM_VIDEO && !strcmp(item.id, cases[i].id));
            assert(item.title && !strcmp(item.title, cases[i].title));
        } else {
            assert(!item.id[0] && !item.title && !item.thumbnail_url);
        }
        media_item_free_fields(&item);
    }
    assert(!innertube_parse_autoplay_json("{", 1, "current0001", visited, 3, true, true, &item));
    assert(innertube_parse_autoplay_json(no_target, strlen(no_target), "current0001",
                                         visited, 3, true, true, &item));
    assert(!strcmp(item.id, "unrelated01"));
    media_item_free_fields(&item);

    const char *missing_forms[] = {
        "{\"contents\":{\"twoColumnWatchNextResults\":{\"autoplay\":{\"autoplay\":{\"sets\":[]}},"
        "\"secondaryResults\":{\"secondaryResults\":{\"results\":[{\"compactVideoRenderer\":{\"videoId\":\"fallback0001\"}}]}}}}}",
        "{\"contents\":{\"twoColumnWatchNextResults\":{\"autoplay\":{\"autoplay\":{\"sets\":[{},{}]}},"
        "\"secondaryResults\":{\"secondaryResults\":{\"results\":[{\"compactVideoRenderer\":{\"videoId\":\"fallback0001\"}}]}}}}}",
        "{\"contents\":{\"twoColumnWatchNextResults\":{\"secondaryResults\":{\"secondaryResults\":{\"results\":["
        "{\"compactVideoRenderer\":{\"videoId\":\"fallback0001\"}},"
        "{\"lockupViewModel\":{\"contentType\":\"LOCKUP_CONTENT_TYPE_VIDEO\",\"contentId\":\"fallback0002\"}}]}}}}}"
    };
    for (size_t i = 0; i < sizeof(missing_forms) / sizeof(*missing_forms); ++i) {
        assert(innertube_parse_autoplay_json(missing_forms[i], strlen(missing_forms[i]),
                                             "current0001", NULL, 0, true, true, &item));
        assert(item.kind == ITEM_VIDEO && !strcmp(item.id, "fallback0001"));
        media_item_free_fields(&item);
    }
    const char *malformed[] = {
        "{\"contents\":{\"twoColumnWatchNextResults\":{\"autoplay\":[],\"secondaryResults\":{\"secondaryResults\":{\"results\":[{\"compactVideoRenderer\":{\"videoId\":\"fallback0001\"}}]}}}}}",
        "{\"contents\":{\"twoColumnWatchNextResults\":{\"autoplay\":{\"autoplay\":{\"sets\":{}}},\"secondaryResults\":{\"secondaryResults\":{\"results\":[{\"compactVideoRenderer\":{\"videoId\":\"fallback0001\"}}]}}}}}",
        "{\"contents\":{\"twoColumnWatchNextResults\":{\"autoplay\":{\"autoplay\":{\"sets\":[{\"autoplayVideo\":{\"watchEndpoint\":{}}}]}},\"secondaryResults\":{\"secondaryResults\":{\"results\":[{\"compactVideoRenderer\":{\"videoId\":\"fallback0001\"}}]}}}}}",
        "{\"contents\":{\"twoColumnWatchNextResults\":{\"autoplay\":{\"autoplay\":{\"sets\":[{\"autoplayVideo\":{\"watchEndpoint\":{\"videoId\":7}}}]}},\"secondaryResults\":{\"secondaryResults\":{\"results\":[{\"compactVideoRenderer\":{\"videoId\":\"fallback0001\"}}]}}}}}",
        "{\"contents\":{\"twoColumnWatchNextResults\":{\"autoplay\":{\"autoplay\":{\"sets\":[{\"autoplayVideo\":{\"watchEndpoint\":{\"videoId\":\"bad/id\"}}}]}},\"secondaryResults\":{\"secondaryResults\":{\"results\":[{\"compactVideoRenderer\":{\"videoId\":\"fallback0001\"}}]}}}}}",
        "{\"contents\":{\"twoColumnWatchNextResults\":{\"secondaryResults\":{\"secondaryResults\":{\"results\":[]}}},\"onResponseReceivedEndpoints\":[{\"appendContinuationItemsAction\":{\"continuationItems\":[{\"compactVideoRenderer\":{\"videoId\":\"fallback0001\"}}]}}]}}"
    };
    for (size_t i = 0; i < sizeof(malformed) / sizeof(*malformed); ++i) {
        assert(!innertube_parse_autoplay_json(malformed[i], strlen(malformed[i]),
                                              "current0001", NULL, 0, false, false, &item));
        assert(!item.id[0] && !item.title && !item.thumbnail_url);
    }
}

static void test_sponsorblock_config(void) {
    char dir[PATH_MAX], path[PATH_MAX + 32];
    test_make_temp_dir("tuitube_test_sponsorblock", dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/tuitube.json", dir);
    const struct {
        const char *json;
        SponsorBlockMode mode;
        const char *key;
    } cases[] = {
        {"{}", SPONSORBLOCK_AUTO, "F9"},
        {"{\"sponsorblock\":true}", SPONSORBLOCK_OFF, "F9"},
        {"{\"sponsorblock\":\"unknown\"}", SPONSORBLOCK_OFF, "F9"},
        {"{\"sponsorblock\":\"off\"}", SPONSORBLOCK_OFF, "F9"},
        {"{\"sponsorblock\":\"manual\",\"key_bindings\":["
         "{\"action\":\"skip_sponsor\",\"key\":\"F8\"},"
         "{\"action\":\"skip_sponsor\",\"mod\":\"Ctrl\",\"key\":\"j\"},"
         "{\"action\":\"skip_sponsor\",\"mod\":\"Invalid\",\"key\":\"F7\"}]}",
         SPONSORBLOCK_MANUAL, "Ctrl+j"},
        {"{\"sponsorblock\":\"auto\"}", SPONSORBLOCK_AUTO, "F9"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); i++) {
        TuiTubeConfig config;
        assert(tt_write_file_atomic(path, cases[i].json, strlen(cases[i].json)));
        assert(config_load(&config, dir));
        assert(config.sponsorblock == cases[i].mode);
        assert(strcmp(config.sponsorblock_key, cases[i].key) == 0);
        assert(config_match_keybinding(&config, TT_MOD_CTRL, XKB_KEY_J) == ACT_NONE);
        config_free(&config);
        assert(config_load_from(&config, dir, path));
        assert(config.sponsorblock == cases[i].mode);
        assert(strcmp(config.sponsorblock_key, cases[i].key) == 0);
        config_free(&config);
    }
    test_unlink_file(path);
    test_rmdir(dir);
}

static void test_sponsorblock_segments(void) {
    const char *id = "dQw4w9WgXcQ";
    char prefix[5];
    assert(sponsorblock_prefix(id, prefix) && strcmp(prefix, "5f6b") == 0);
    assert(!sponsorblock_prefix("bad?v=abcde", prefix));
    const char *json =
        "[{\"videoID\":\"different01\",\"segments\":["
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[0,100]}]},"
        "{\"videoID\":\"dQw4w9WgXcQ\",\"segments\":["
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[3,9]},"
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[2,4]},"
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[2,4]},"
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[0,4],\"videoDuration\":99},"
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[-1,4]},"
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[0,\"4\"]},"
        "{\"category\":\"intro\",\"actionType\":\"skip\",\"segment\":[0,9]},"
        "{\"category\":\"sponsor\",\"actionType\":\"mute\",\"segment\":[0,9]}]}]";
    SponsorSegments *list = sponsorblock_parse(json, strlen(json), id);
    assert(list && list->count == 4);
    sponsorblock_normalize(list, 8);
    assert(list->count == 1 && list->segments[0].start == 2 && list->segments[0].end == 8);
    assert(!sponsorblock_at(list, 1.99));
    assert(sponsorblock_at(list, 2) == &list->segments[0]);
    assert(!sponsorblock_at(list, 8));
    free(list);
    assert(!sponsorblock_parse("[]", 2, id));
    assert(!sponsorblock_parse("[", 1, id));
}

static void test_queue_versions(void) {
    const char *yes[] = {"mpv 0.42.0", "mpv v0.42.0", "mpv 0.43.1", "mpv 1.0.0", "mpv 0.42.0+packaged"};
    const char *no[] = {NULL, "", "mpv 0.41.0", "mpv 0.42", "mpv 0.42.0rc1", "mpv 0.42.0-rc1",
        "mpv 0.42.0-dev", "mpv 0.42.0-git", "mpv 999999999999999999999.0.0", "other 1.0.0", "mpv .42.0"};
    for (size_t i = 0; i < sizeof(yes)/sizeof(*yes); ++i) assert(player_queue_version_supported(yes[i]));
    for (size_t i = 0; i < sizeof(no)/sizeof(*no); ++i) assert(!player_queue_version_supported(no[i]));
}

static void test_sponsorblock_chapters(void) {
    const char *json = "[{\"videoID\":\"dQw4w9WgXcQ\",\"segments\":["
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[10,20]},"
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[30,40]},"
        "{\"category\":\"sponsor\",\"actionType\":\"skip\",\"segment\":[50,59]}]}]";
    SponsorSegments *segments = sponsorblock_parse(json, strlen(json), "dQw4w9WgXcQ");
    assert(segments);
    sponsorblock_normalize(segments, 60);
    const SponsorChapter creator[] = {
        {21, "Review"}, {0, "Introduction"}, {29, "A word from our SPONSOR"},
        {39, "Main topic"}, {55, "Credits"}
    };
    size_t count;
    SponsorChapter *merged = sponsorblock_merge_chapters(
        segments, 60, creator, sizeof(creator) / sizeof(*creator), &count);
    assert(merged && count == 7);
    const SponsorChapter expected[] = {
        {0, "Introduction"}, {21, "Review"},
        {29, "A word from our SPONSOR"}, {39, "Main topic"},
        {50, "SponsorBlock segment start (ttsb3)"}, {55, "Credits"},
        {59, "SponsorBlock segment end (ttsb3)"}
    };
    for (size_t i = 0; i < count; i++) {
        assert(merged[i].time == expected[i].time);
        assert(strcmp(merged[i].title, expected[i].title) == 0);
    }
    sponsorblock_chapters_destroy(merged);

    merged = sponsorblock_merge_chapters(segments, 60, NULL, 0, &count);
    const SponsorChapter unchaptered[] = {
        {10, "SponsorBlock segment start (ttsb1)"}, {20, "SponsorBlock segment end (ttsb1)"},
        {30, "SponsorBlock segment start (ttsb2)"}, {40, "SponsorBlock segment end (ttsb2)"},
        {50, "SponsorBlock segment start (ttsb3)"}, {59, "SponsorBlock segment end (ttsb3)"}
    };
    assert(merged && count == sizeof(unchaptered) / sizeof(*unchaptered));
    for (size_t i = 0; i < count; i++) {
        assert(merged[i].time == unchaptered[i].time);
        assert(strcmp(merged[i].title, unchaptered[i].title) == 0);
    }
    sponsorblock_chapters_destroy(merged);
    const SponsorChapter interior[] = {{0, "Intro"}, {15, "Inside"}, {25, "Normal"}};
    size_t first_count;
    merged = sponsorblock_merge_chapters(segments, 60, interior, 3, &first_count);
    assert(merged);
    size_t repeat_count;
    SponsorChapter *repeat = sponsorblock_merge_chapters(segments, 60, merged, first_count, &repeat_count);
    assert(repeat && first_count == repeat_count);
    for (size_t i = 0; i < first_count; ++i) {
        assert(merged[i].time == repeat[i].time);
        assert(!strcmp(merged[i].title, repeat[i].title));
    }
    sponsorblock_chapters_destroy(repeat);
    sponsorblock_chapters_destroy(merged);
    const SponsorChapter collisions[] = {{10.5, "Keep start"}, {19.5, "Keep end"}};
    SponsorSegments *one = calloc(1, sizeof(*one) + sizeof(SponsorSegment));
    assert(one); one->count = 1; one->segments[0] = (SponsorSegment){10,20,60,false};
    assert(!sponsorblock_merge_chapters(one,60,collisions,1,&count));
    assert(!sponsorblock_merge_chapters(one,60,collisions+1,1,&count));
    one->segments[0] = (SponsorSegment){50,60,60,false};
    assert(!sponsorblock_merge_chapters(one,60,NULL,0,&count));
    one->segments[0].end = NAN;
    assert(!sponsorblock_merge_chapters(one,60,NULL,0,&count));
    free(one);
    assert(!sponsorblock_merge_chapters(segments, 0, NULL, 0, &count));
    free(segments);
}

static void test_sponsorblock_bindings(void) {
    PlayerBinding bindings[] = {
        {"F9", "script-message-to ipc_0 " TT_SPONSOR_SKIP, 20, true},
        {"F9", "ignore", 10, false},
        {"Ctrl+j", "script-message  " TT_SPONSOR_SKIP, 10, false},
        {"Ctrl+J", "ignore", 10, false},
        {"F1", "script-message " TT_SPONSOR_SKIP, -1, false},
        {"F3", "script-message " TT_SPONSOR_SKIP, 10, false},
    };
    assert(!player_sponsor_binding(NULL, 0, "ipc_0", "F9"));
    assert(strcmp(player_sponsor_binding(bindings, 1, "ipc_0", "F9"), "F9") == 0);
    assert(!player_sponsor_binding(bindings, 2, "ipc_0", "F9"));
    assert(strcmp(player_sponsor_binding(bindings, 6, "ipc_0", "F9"), "Ctrl+j") == 0);
    assert(strcmp(player_sponsor_binding(bindings + 1, 5, "ipc_0", "F3"), "F3") == 0);
    bindings[2].command = "show-text hello; script-message " TT_SPONSOR_SKIP;
    assert(strcmp(player_sponsor_binding(bindings, 6, "ipc_0", "F9"), "F3") == 0);
}

static void test_playback_feedback(void) {
    const struct { const char *line; PlayerFailure reason; const char *message; } cases[] = {
        {"HTTP Error 403", PLAYER_UNKNOWN, "Couldn’t load video. Try again."},
        {"HTTP Error 503", PLAYER_TRANSIENT, "Couldn’t load video. Try again."},
        {"HTTP 5000", PLAYER_UNKNOWN, "Couldn’t load video. Try again."},
        {"Connection timed out", PLAYER_TRANSIENT, "Couldn’t load video. Try again."},
        {"connection reset by peer", PLAYER_TRANSIENT, "Couldn’t load video. Try again."},
        {"Sign in to confirm you’re not a bot", PLAYER_VERIFY, "YouTube requires verification."},
        {"Confirm you're not a bot", PLAYER_VERIFY, "YouTube requires verification."},
        {"Video unavailable: Private video", PLAYER_PRIVATE, "This video is private."},
        {"This video has been removed", PLAYER_UNAVAILABLE, "Video unavailable."},
        {"LOGIN REQUIRED", PLAYER_LOGIN, "Sign in required."},
        {"youtube-dl failed: not found or not enough permissions", PLAYER_EXTRACTOR, "Check your yt-dlp installation."},
        {"HTTP 429", PLAYER_LIMIT, "Too many requests. Try again later."},
        {"Too Many Requests", PLAYER_LIMIT, "Too many requests. Try again later."}
    };
    for (size_t i=0; i<sizeof(cases)/sizeof(*cases); ++i) {
        PlayerFailure reason = player_classify(PLAYER_UNKNOWN,"ytdl_hook","error",cases[i].line);
        assert(reason == cases[i].reason);
        assert(!strcmp(player_feedback_text(&(PlayerFeedback){.phase=FEEDBACK_FINAL,.cause=reason}),cases[i].message));
        assert(player_classify(reason,"ytdl_hook","error","failed") == reason);
        assert(player_classify(reason,"ytdl_hook","error","HTTP Error 429") == PLAYER_LIMIT);
        assert(player_classify(PLAYER_LIMIT,"ytdl_hook","error",cases[i].line) == PLAYER_LIMIT);
        assert(!player_classify(PLAYER_UNKNOWN,"ytdl_hook","warn",cases[i].line));
        assert(!player_classify(PLAYER_UNKNOWN,"ffmpeg","error",cases[i].line));
    }
}

static void test_mpv_auto_import_config(void) {
    char dir[PATH_MAX], path[PATH_MAX + 32], override[PATH_MAX + 32];
    test_make_temp_dir("tuitube_test_import", dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/tuitube.json", dir);
    snprintf(override, sizeof(override), "%s/plugin.json", dir);
    TuiTubeConfig cfg;
    assert(config_load(&cfg, dir) && !cfg.mpv_auto_import);
    assert(cfg.mpv_playback_osd && cfg.mpv_auto_retry);
    config_free(&cfg);
    const char *values[] = {"false", "true", "null", "1", "\"true\"", "{}"};
    for (size_t i = 0; i < sizeof(values) / sizeof(*values); ++i) {
        char json[128];
        snprintf(json, sizeof(json), "{\"mpv_auto_import\":%s,\"mpv_auto_retry\":%s,\"mpv_playback_osd\":%s}",
                 values[i], values[i], values[i]);
        assert(tt_write_file_atomic(path, json, strlen(json)));
        assert(config_load(&cfg, dir) && cfg.mpv_auto_import == (i == 1));
        assert(cfg.mpv_auto_retry == (i != 0) && cfg.mpv_playback_osd == (i != 0));
        config_free(&cfg);
    }
    const char *enabled = "{\"mpv_auto_import\":true}";
    assert(tt_write_file_atomic(override, enabled, strlen(enabled)));
    assert(config_load_from(&cfg, dir, override) && cfg.mpv_auto_import);
    config_free(&cfg);
    assert(tt_write_file_atomic(path, enabled, strlen(enabled)));
    assert(tt_write_file_atomic(override, "{}", 2));
    assert(config_load_from(&cfg, dir, override) && !cfg.mpv_auto_import);
    config_free(&cfg);
    test_unlink_file(override);
    test_unlink_file(path);
    test_rmdir(dir);
}

static void test_autoplay_preference(void) {
    char dir[PATH_MAX], state[PATH_MAX + 32], settings[PATH_MAX + 32];
    test_make_temp_dir("tuitube_test_autoplay_state", dir, sizeof(dir));
    snprintf(state, sizeof(state), "%s/playback-state.json", dir);
    snprintf(settings, sizeof(settings), "%s/tuitube.json", dir);

    TuiTubeConfig cfg;
    assert(config_load(&cfg, dir) && !cfg.autoplay);
    assert(!tt_file_exists(state));
    config_free(&cfg);

    const char *legacy = "{\"autoplay\":true}";
    assert(tt_write_file_atomic(settings, legacy, strlen(legacy)));
    assert(config_load(&cfg, dir) && cfg.autoplay);
    cfg.autoplay = false;
    assert(config_save_autoplay(&cfg));
    config_free(&cfg);

    assert(config_load_from(&cfg, dir, settings) && !cfg.autoplay);
    cfg.autoplay = true;
    assert(config_save_autoplay(&cfg));
    config_free(&cfg);
    size_t len;
    char *contents = tt_read_file(settings, &len);
    assert(contents && strcmp(contents, legacy) == 0);
    free(contents);

    test_unlink_file(settings);
    assert(config_load(&cfg, dir) && cfg.autoplay);
    config_free(&cfg);

    const char *invalid[] = {"{\"autoplay\":\"true\"}", "{"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); i++) {
        assert(tt_write_file_atomic(state, invalid[i], strlen(invalid[i])));
        assert(config_load(&cfg, dir) && !cfg.autoplay);
        config_free(&cfg);
    }
    test_unlink_file(state);
    test_rmdir(dir);
}

static void test_player_reuse_command_and_config(void) {
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);
    assert(cfg.reuse_player && !cfg.autoplay);

    char cfg_dir[PATH_MAX];
    test_make_temp_dir("tuitube_test_reuse_cfg", cfg_dir, sizeof(cfg_dir));
    char cfg_file[PATH_MAX + 32];
    snprintf(cfg_file, sizeof(cfg_file), "%s/tuitube.json", cfg_dir);
    const char *json_cfg = "{\"reuse_player\": false, \"autoplay\": true}\n";
    assert(tt_write_file_atomic(cfg_file, json_cfg, strlen(json_cfg)));
    TuiTubeConfig loaded;
    assert(config_load(&loaded, cfg_dir));
    assert(!loaded.reuse_player && loaded.autoplay);
    config_free(&loaded);

    json_cfg = "{\"reuse_player\": \"yes\", \"autoplay\": \"yes\"}\n";
    assert(tt_write_file_atomic(cfg_file, json_cfg, strlen(json_cfg)));
    assert(config_load(&loaded, cfg_dir));
    assert(loaded.reuse_player && !loaded.autoplay);
    config_free(&loaded);
    test_unlink_file(cfg_file);
    test_rmdir(cfg_dir);

    MediaItem vid = {0};
    vid.kind = ITEM_VIDEO;
    snprintf(vid.id, sizeof(vid.id), "dQw4w9WgXcQ");
    vid.title = tt_strdup("Quote \" backslash \\ and Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t");
    char command[4096];
    assert(player_build_reuse_load_command(&vid, &cfg, command, sizeof(command)));
    assert(strstr(command, "\"loadfile\"") != NULL);
    assert(strstr(command, "\"replace\"") != NULL);
    assert(strstr(command, "\"request_id\":4") != NULL);
    assert(strstr(command, "force-media-title") != NULL);
    assert(strstr(command, "ytdl-format") != NULL);
    assert(strchr(command, '\n') == NULL && strchr(command, '\r') == NULL);
    yyjson_doc *doc = yyjson_read(command, strlen(command), 0);
    assert(doc != NULL);
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *cmd = yyjson_obj_get(root, "command");
    assert(yyjson_is_arr(cmd) && yyjson_arr_size(cmd) == 5);
    yyjson_val *opts = yyjson_arr_get(cmd, 4);
    assert(yyjson_is_obj(opts));
    yyjson_val *title = yyjson_obj_get(opts, "force-media-title");
    assert(yyjson_is_str(title));
    assert(strcmp(yyjson_get_str(title), vid.title) == 0);
    yyjson_doc_free(doc);

    free(cfg.sub_language);
    cfg.sub_language = tt_strdup("");
    assert(player_build_reuse_load_command(&vid, &cfg, command, sizeof(command)));
    assert(strstr(command, "slang") == NULL);
    media_item_free_fields(&vid);
    config_free(&cfg);
}

#ifndef _WIN32
static void test_player_reuse_owned_ipc(void) {
    char path[128];
    snprintf(path, sizeof(path), "@tuitube-fake-%ld", (long)getpid());
    int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(srv >= 0);
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    memcpy(addr.sun_path + 1, path + 1, strlen(path) - 1);
    socklen_t addr_len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + strlen(path));
    assert(bind(srv, (struct sockaddr *)&addr, addr_len) == 0);
    assert(listen(srv, 1) == 0);

    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        int c = accept(srv, NULL, NULL);
        if (c < 0) _exit(2);
        char buf[8192];
        size_t len = 0;
        for (;;) {
            ssize_t n = read(c, buf + len, sizeof(buf) - len - 1);
            if (n <= 0) break;
            len += (size_t)n;
            buf[len] = '\0';
            char *nl = strchr(buf, '\n');
            if (!nl) continue;
            *nl = '\0';
            char out[1024];
            if (strstr(buf, "mpv-version")) {
                snprintf(out, sizeof(out), "{\"data\":\"mpv v0.42.0\",\"request_id\":1,\"error\":\"success\"}\n");
            } else if (strstr(buf, "options/input-ipc-server")) {
                snprintf(out, sizeof(out), "{\"data\":\"%s\",\"request_id\":2,\"error\":\"success\"}\n", path);
            } else if (strstr(buf, "options/script-opts")) {
                snprintf(out, sizeof(out), "{\"data\":{\"tuitube_owned\":\"0123456789abcdef0123456789abcdef\"},\"request_id\":3,\"error\":\"success\"}\n");
            } else if (strstr(buf, "loadfile")) {
                snprintf(out, sizeof(out), "{\"data\":{\"playlist_entry_id\":1},\"request_id\":4,\"error\":\"success\"}\n");
            } else if (strstr(buf, "set_property")) {
                snprintf(out, sizeof(out), "{\"error\":\"success\",\"request_id\":5}\n");
            } else {
                snprintf(out, sizeof(out), "{\"error\":\"success\"}\n");
            }
            if (write(c, out, strlen(out)) < 0) _exit(3);
            size_t used = (size_t)(nl + 1 - buf);
            memmove(buf, nl + 1, len - used);
            len -= used;
        }
        close(c);
        close(srv);
        _exit(0);
    }

    TuiTubeConfig cfg;
    config_init_defaults(&cfg);
    MediaItem vid = {0};
    vid.kind = ITEM_VIDEO;
    snprintf(vid.id, sizeof(vid.id), "dQw4w9WgXcQ");
    vid.title = tt_strdup("Fake IPC");
    assert(player_reuse_try_load_for_test(&cfg, &vid, path,
                                          "0123456789abcdef0123456789abcdef", "mpv"));
    assert(!player_reuse_try_load_for_test(&cfg, &vid, path,
                                           "ffffffffffffffffffffffffffffffff", "mpv"));
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);
    close(srv);
    media_item_free_fields(&vid);
    config_free(&cfg);
}

static void test_player_autoplay_observer(void) {
    PlayerTarget target = {0};
    snprintf(target.marker, sizeof(target.marker), "%032lx", (unsigned long)getpid());
    snprintf(target.endpoint, sizeof(target.endpoint), "@tuitube-%s", target.marker);
    PlayerObserver *obs = player_observer_create(&target);
    assert(obs);
    PlayerPlayback sample = {0};
    assert(player_observer_poll(obs, &sample) == 0);

    int server = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(server >= 0);
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    size_t len = strlen(target.endpoint);
    memcpy(addr.sun_path + 1, target.endpoint + 1, len - 1);
    assert(bind(server, (struct sockaddr *)&addr,
                (socklen_t)(offsetof(struct sockaddr_un, sun_path) + len)) == 0);
    assert(listen(server, 1) == 0);
    assert(player_observer_poll(obs, &sample) == 0);
    int peer = accept(server, NULL, NULL);
    assert(peer >= 0);
    char reply[256];
    int n = snprintf(reply, sizeof(reply),
                     "{\"request_id\":1,\"data\":{\"tuitube_owned\":\"%s\"}}\n", target.marker);
    assert(write(peer, reply, (size_t)n) == n);
    assert(player_observer_poll(obs, &sample) == 0);
    assert(player_observer_poll(obs, &sample) == 0);
    const char *start =
        "{\"event\":\"start-file\",\"playlist_entry_id\":7}\n"
        "{\"request_id\":18,\"data\":\"mpv 0.42.0\"}\n"
        "{\"request_id\":2,\"data\":\"https://www.youtube.com/watch?v=current0001\"}\n"
        "{\"request_id\":3,\"data\":\"no\"}\n"
        "{\"request_id\":4,\"data\":[{\"playing\":true,\"id\":7,\"filename\":\"https://www.youtube.com/watch?v=current0001\",\"title\":\"Current\"}]}\n"
        "{\"request_id\":5,\"data\":true}\n"
        "{\"request_id\":6,\"data\":1}\n"
        "{\"request_id\":7,\"data\":\"no\"}\n"
        "{\"request_id\":8,\"data\":\"no\"}\n"
        "{\"request_id\":9,";
    const char *end = "\"data\":5.0}\n";
    assert(write(peer, start, strlen(start)) == (ssize_t)strlen(start));
    assert(player_observer_poll(obs, &sample) == 0);
    assert(write(peer, end, strlen(end)) == (ssize_t)strlen(end));
    /* A transition invalidates even the initial sample. Read a fresh cycle. */
    assert(player_observer_poll(obs, &sample) == 0);
    assert(player_observer_poll(obs, &sample) == 0);
    const char *stable = strchr(start, '\n') + 1;
    assert(write(peer, stable, strlen(stable)) == (ssize_t)strlen(stable));
    assert(write(peer, end, strlen(end)) == (ssize_t)strlen(end));
    assert(player_observer_poll(obs, &sample) == 1);
    assert(sample.entry == 7 && sample.eof && sample.loaded && sample.single);
    assert(sample.version_known && sample.version_supported && sample.queue_valid && sample.queue_count == 1);
    assert(strcmp(sample.keep_open, "no") == 0);
    close(peer);
    assert(player_observer_poll(obs, &sample) == -1);
    player_observer_destroy(obs);

    obs = player_observer_create(&target);
    assert(obs && player_observer_poll(obs, &sample) == 0);
    peer = accept(server, NULL, NULL);
    assert(peer >= 0);
    const char *invalid = "{\"request_id\":1,\"data\":{}}\n";
    assert(write(peer, invalid, strlen(invalid)) == (ssize_t)strlen(invalid));
    assert(player_observer_poll(obs, &sample) == -1);
    player_observer_destroy(obs);
    close(peer);
    close(server);
}

#endif

static void test_player_reuse_disabled_state_cleanup(void) {
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_reuse_disabled", tmpdir, sizeof(tmpdir));
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);
    snprintf(cfg.cache_dir, sizeof(cfg.cache_dir), "%s", tmpdir);
    free(cfg.player_path);
#ifdef _WIN32
    char *cmd_exe = tt_win32_resolve_exe("cmd");
    assert(cmd_exe != NULL && tt_file_exists(cmd_exe));
    free(cmd_exe);
    cfg.player_path = tt_strdup("where");
#else
    cfg.player_path = tt_strdup("true");
#endif
    cfg.reuse_player = false;
#ifdef _WIN32
    const char *endpoint_fixture = "\\\\.\\pipe\\tuitube-0123456789abcdef0123456789abcdef";
#else
    const char *endpoint_fixture = "@tuitube-0123456789abcdef0123456789abcdef";
#endif
    assert(player_reuse_state_write_for_test(&cfg, endpoint_fixture,
                                             "0123456789abcdef0123456789abcdef",
                                             "mpv", 1));
    MediaItem vid = {0};
    vid.kind = ITEM_VIDEO;
    snprintf(vid.id, sizeof(vid.id), "dQw4w9WgXcQ");
    vid.title = tt_strdup("Disabled reuse");
    char err[256] = {0};
    assert(player_launch(&cfg, &vid, err, sizeof(err)));
    char endpoint[256], marker[64], player[PATH_MAX];
    long long pid = 0;
    assert(player_reuse_state_read_for_test(&cfg, endpoint, sizeof(endpoint),
                                            marker, sizeof(marker),
                                            player, sizeof(player), &pid));
    cfg.reuse_player = true;
    PlayerTarget separate;
    assert(player_launch_target(&cfg, &vid, true, true, &separate, err, sizeof(err)));
    assert(!separate.reusable && separate.endpoint[0] && strcmp(separate.endpoint, endpoint_fixture) != 0);
    assert(player_reuse_state_read_for_test(&cfg, endpoint, sizeof(endpoint),
                                            marker, sizeof(marker), player, sizeof(player), &pid));
    assert(strcmp(endpoint, endpoint_fixture) == 0 && pid == 1);
    TuiTubeConfig empty_cache = cfg;
    char *empty_path = tt_path_join(tmpdir, "empty-cache");
    assert(empty_path);
    snprintf(empty_cache.cache_dir, sizeof(empty_cache.cache_dir), "%s", empty_path);
    free(empty_path);
    assert(player_launch_target(&empty_cache, &vid, true, false, &separate, err, sizeof(err)));
    char record[PATH_MAX];
    assert(player_state_path_for(&empty_cache, record, sizeof(record)));
    assert(!tt_file_exists(record));
    free(cfg.player_path);
    cfg.player_path = tt_path_join(tmpdir, "missing-mpv-executable");
    assert(!player_launch_target(&cfg, &vid, true, true, &separate, err, sizeof(err)));
    assert(player_reuse_state_read_for_test(&cfg, endpoint, sizeof(endpoint),
                                            marker, sizeof(marker), player, sizeof(player), &pid));
    assert(strcmp(endpoint, endpoint_fixture) == 0 && pid == 1);
    media_item_free_fields(&vid);
    config_free(&cfg);
    test_rmdir(tmpdir);
}

static void test_player_reuse_vlc_no_state(void) {
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_reuse_vlc", tmpdir, sizeof(tmpdir));
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);
    snprintf(cfg.cache_dir, sizeof(cfg.cache_dir), "%s", tmpdir);
    free(cfg.player_path);
#ifndef _WIN32
    char fake_vlc[PATH_MAX + 32];
    snprintf(fake_vlc, sizeof(fake_vlc), "%s/vlc", tmpdir);
    assert(tt_write_file_atomic(fake_vlc, "#!/bin/sh\nexit 0\n", 17));
    assert(chmod(fake_vlc, 0755) == 0);
    cfg.player_path = tt_strdup(fake_vlc);
#else
    cfg.player_path = tt_strdup("vlc.exe");
#endif
    cfg.reuse_player = true;
#ifdef _WIN32
    const char *endpoint_fixture = "\\\\.\\pipe\\tuitube-0123456789abcdef0123456789abcdef";
#else
    const char *endpoint_fixture = "@tuitube-0123456789abcdef0123456789abcdef";
#endif
    assert(player_reuse_state_write_for_test(&cfg, endpoint_fixture,
                                             "0123456789abcdef0123456789abcdef",
                                             "vlc", 1));
    MediaItem vid = {0};
    vid.kind = ITEM_VIDEO;
    snprintf(vid.id, sizeof(vid.id), "dQw4w9WgXcQ");
    vid.title = tt_strdup("VLC reuse");
#ifndef _WIN32
    char err[256] = {0};
    assert(player_launch(&cfg, &vid, err, sizeof(err)));
#endif
    char endpoint[256], marker[64], player[PATH_MAX];
    long long pid = 0;
    assert(player_reuse_state_read_for_test(&cfg, endpoint, sizeof(endpoint),
                                            marker, sizeof(marker),
                                            player, sizeof(player), &pid));
    media_item_free_fields(&vid);
    config_free(&cfg);
#ifndef _WIN32
    test_unlink_file(fake_vlc);
#endif
    test_rmdir(tmpdir);
}

static void test_player_launch_argv_has_no_ipc_when_disabled(void) {
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);
    cfg.reuse_player = false;
    MediaItem vid = {0};
    vid.kind = ITEM_VIDEO;
    snprintf(vid.id, sizeof(vid.id), "dQw4w9WgXcQ");
    vid.title = tt_strdup("No IPC");
    char *argv[16] = {0};
    size_t count = 0;
    assert(player_build_launch_argv_for_test(&cfg, &vid, "mpv", false, argv, 16, &count));
    for (size_t i = 0; i < count; i++) {
        assert(strstr(argv[i], "--input-ipc-server") == NULL);
        assert(strstr(argv[i], "tuitube_owned") == NULL);
        free(argv[i]);
    }
    memset(argv, 0, sizeof(argv));
    assert(player_build_launch_argv_for_test(&cfg, &vid, "vlc", true, argv, 16, &count));
    for (size_t i = 0; i < count; i++) {
        assert(strstr(argv[i], "--input-ipc-server") == NULL);
        assert(strstr(argv[i], "tuitube_owned") == NULL);
        free(argv[i]);
    }
    media_item_free_fields(&vid);
    config_free(&cfg);
}

static void test_player_playlist_playback_url(void) {
    char url[128];

    MediaItem vid = {0};
    vid.kind = ITEM_VIDEO;
    snprintf(vid.id, sizeof(vid.id), "dQw4w9WgXcQ");
    assert(player_build_playback_url(&vid, url, sizeof(url)));
    assert(strcmp(url, "https://www.youtube.com/watch?v=dQw4w9WgXcQ") == 0);

    MediaItem pl = {0};
    pl.kind = ITEM_PLAYLIST;
    snprintf(pl.id, sizeof(pl.id), "PLrAXtmErZgOeiKm4sgNOknGvNjby9efdf");
    assert(player_build_playback_url(&pl, url, sizeof(url)));
    assert(strcmp(url, "https://www.youtube.com/playlist?list=PLrAXtmErZgOeiKm4sgNOknGvNjby9efdf") == 0);

    /* Defensive: VL-prefixed id is stripped. */
    snprintf(pl.id, sizeof(pl.id), "VLPLabc123");
    assert(player_build_playback_url(&pl, url, sizeof(url)));
    assert(strcmp(url, "https://www.youtube.com/playlist?list=PLabc123") == 0);

    /* Mixes use the seeded watch+list form (bare playlist?list= is unviewable). */
    snprintf(pl.id, sizeof(pl.id), "RDdQw4w9WgXcQ");
    assert(player_build_playback_url(&pl, url, sizeof(url)));
    assert(strcmp(url, "https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=RDdQw4w9WgXcQ") == 0);

    /* System playlists without a valid seed fall back to the playlist form. */
    snprintf(pl.id, sizeof(pl.id), "LLabcdef12345");
    assert(player_build_playback_url(&pl, url, sizeof(url)));
    assert(strcmp(url, "https://www.youtube.com/playlist?list=LLabcdef12345") == 0);
    snprintf(pl.id, sizeof(pl.id), "RDab");
    assert(player_build_playback_url(&pl, url, sizeof(url)));
    assert(strcmp(url, "https://www.youtube.com/playlist?list=RDab") == 0);

    /* Failure modes. */
    assert(!player_build_playback_url(NULL, url, sizeof(url)));
    MediaItem empty = {0};
    empty.kind = ITEM_VIDEO;
    assert(!player_build_playback_url(&empty, url, sizeof(url)));
    char tiny[8];
    assert(!player_build_playback_url(&vid, tiny, sizeof(tiny)));
    assert(tiny[0] == '\0');

    /* mpv argv for a playlist carries the playlist URL and yes-playlist. */
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);
    cfg.reuse_player = false;
    snprintf(pl.id, sizeof(pl.id), "PLtest123");
    pl.title = tt_strdup("Test Playlist");
    char *argv[16] = {0};
    size_t count = 0;
    assert(player_build_launch_argv_for_test(&cfg, &pl, "mpv", false, argv, 16, &count));
    bool saw_url = false, saw_yes_playlist = false, saw_playlist_end = false;
    for (size_t i = 0; i < count; i++) {
        if (strcmp(argv[i], "https://www.youtube.com/playlist?list=PLtest123") == 0) saw_url = true;
        if (strcmp(argv[i], "--ytdl-raw-options-append=yes-playlist=") == 0) saw_yes_playlist = true;
        if (strcmp(argv[i], "--ytdl-raw-options-append=playlist-end=100") == 0) saw_playlist_end = true;
        free(argv[i]);
    }
    assert(saw_url);
    assert(saw_yes_playlist);
    assert(saw_playlist_end);

    /* Video argv unchanged: no playlist URL, no yes-playlist arg. */
    memset(argv, 0, sizeof(argv));
    vid.title = tt_strdup("Video");
    assert(player_build_launch_argv_for_test(&cfg, &vid, "mpv", false, argv, 16, &count));
    saw_url = false;
    saw_yes_playlist = false;
    bool saw_pl_end_video = false;
    for (size_t i = 0; i < count; i++) {
        if (strcmp(argv[i], "https://www.youtube.com/watch?v=dQw4w9WgXcQ") == 0) saw_url = true;
        if (strstr(argv[i], "yes-playlist") != NULL) saw_yes_playlist = true;
        if (strstr(argv[i], "playlist-end") != NULL) saw_pl_end_video = true;
        free(argv[i]);
    }
    assert(saw_url);
    assert(!saw_yes_playlist);
    assert(!saw_pl_end_video);

    /* Reuse load command for a playlist uses the playlist URL + opts entry. */
    char command[4096];
    assert(player_build_reuse_load_command(&pl, &cfg, command, sizeof(command)));
    assert(strstr(command, "https://www.youtube.com/playlist?list=PLtest123") != NULL);
    assert(strstr(command, "yes-playlist=") != NULL);
    assert(strstr(command, "playlist-end=100") != NULL);
    yyjson_doc *doc = yyjson_read(command, strlen(command), 0);
    assert(doc != NULL);
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *cmd = yyjson_obj_get(root, "command");
    assert(yyjson_is_arr(cmd));
    yyjson_val *opts = yyjson_arr_get(cmd, 4);
    assert(yyjson_is_obj(opts));
    yyjson_val *raw = yyjson_obj_get(opts, "ytdl-raw-options-append");
    assert(yyjson_is_str(raw));
    assert(strcmp(yyjson_get_str(raw), "yes-playlist=") == 0);
    yyjson_doc_free(doc);

    /* Video reuse command must not carry yes-playlist. */
    assert(player_build_reuse_load_command(&vid, &cfg, command, sizeof(command)));
    assert(strstr(command, "yes-playlist") == NULL);
    assert(strstr(command, "playlist-end") == NULL);
    assert(strstr(command, "https://www.youtube.com/watch?v=dQw4w9WgXcQ") != NULL);

    media_item_free_fields(&pl);
    media_item_free_fields(&vid);
    config_free(&cfg);
}

static void test_player_reuse_state_roundtrip(void) {
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_reuse_state", tmpdir, sizeof(tmpdir));
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);
    snprintf(cfg.cache_dir, sizeof(cfg.cache_dir), "%s", tmpdir);
    const char *marker = "0123456789abcdef0123456789abcdef";
#ifdef _WIN32
    const char *endpoint_fixture = "\\\\.\\pipe\\tuitube-0123456789abcdef0123456789abcdef";
#else
    const char *endpoint_fixture = "@tuitube-0123456789abcdef0123456789abcdef";
#endif
    assert(player_reuse_state_write_for_test(&cfg, endpoint_fixture, marker, "mpv", 1234));
    char endpoint[256], got_marker[64], player[PATH_MAX];
    long long pid = -1;
    assert(player_reuse_state_read_for_test(&cfg, endpoint, sizeof(endpoint),
                                            got_marker, sizeof(got_marker),
                                            player, sizeof(player), &pid));
    assert(strcmp(endpoint, endpoint_fixture) == 0);
    assert(strcmp(got_marker, marker) == 0);
    assert(strcmp(player, "mpv") == 0);
    assert(pid == 1234);
#ifndef _WIN32
    char *thumbs = tt_path_join(tmpdir, "thumbs");
    char *legacy = tt_path_join(thumbs, "player-state.json");
    assert(thumbs && legacy && tt_mkdir_p(thumbs, 0700));
    char new_path[PATH_MAX];
    assert(player_state_path_for(&cfg, new_path, sizeof(new_path)));
    size_t legacy_len = 0;
    char *legacy_json = tt_read_file(new_path, &legacy_len);
    assert(legacy_json && tt_write_file_atomic(legacy, legacy_json, legacy_len));
    free(legacy_json);
    test_unlink_file(new_path);
    snprintf(cfg.cache_dir, sizeof(cfg.cache_dir), "%s", thumbs);
    assert(player_reuse_state_read_for_test(&cfg, endpoint, sizeof(endpoint),
                                           got_marker, sizeof(got_marker),
                                           player, sizeof(player), &pid));
    assert(pid == 1234 && strcmp(endpoint, endpoint_fixture) == 0);
    assert(player_reuse_state_write_for_test(&cfg, endpoint_fixture, marker, "mpv", 1234));
    assert(tt_file_exists(new_path));
    assert(!tt_file_exists(legacy));
    test_rmdir(thumbs);
    free(thumbs);
    free(legacy);
    snprintf(cfg.cache_dir, sizeof(cfg.cache_dir), "%s", tmpdir);
#endif

    assert(player_reuse_state_write_for_test(&cfg, endpoint_fixture,
                                             marker, "mpv", 1234));
    char state_path_early[PATH_MAX];
    assert(player_state_path_for(&cfg, state_path_early, sizeof(state_path_early)));
    size_t state_json_len = 0;
    char *state_json = tt_read_file(state_path_early, &state_json_len);
    assert(state_json != NULL);
    assert(strstr(state_json, "\"load_count\":0") != NULL);
    free(state_json);
#ifndef _WIN32
    char state_path[PATH_MAX];
    assert(player_state_path_for(&cfg, state_path, sizeof(state_path)));
    struct stat st;
    assert(stat(state_path, &st) == 0);
    assert((st.st_mode & 0777) == 0600);
    assert(tt_write_file_atomic(state_path, "{not json", 9));
    assert(!player_reuse_state_read_for_test(&cfg, endpoint, sizeof(endpoint),
                                             got_marker, sizeof(got_marker),
                                             player, sizeof(player), &pid));
    assert(tt_write_file_atomic(state_path, "{\"version\":2,\"endpoint\":\"@x\",\"marker\":\"0123456789abcdef0123456789abcdef\",\"player\":\"mpv\",\"pid\":1}", 96));
    assert(!player_reuse_state_read_for_test(&cfg, endpoint, sizeof(endpoint),
                                             got_marker, sizeof(got_marker),
                                             player, sizeof(player), &pid));
#endif
    config_free(&cfg);
    char state_path_cleanup[PATH_MAX];
    char *joined = tt_path_join(tmpdir, "player-state.json");
    assert(joined != NULL);
    snprintf(state_path_cleanup, sizeof(state_path_cleanup), "%s", joined);
    free(joined);
    test_unlink_file(state_path_cleanup);
    test_rmdir(tmpdir);
}

static void test_locale_parsing_and_innertube_headers(void) {
    char hl[16], gl[8];

    assert(tt_parse_locale_tag("vi_VN.UTF-8", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "vi") == 0 && strcmp(gl, "VN") == 0);

    assert(tt_parse_locale_tag("vi-VN", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "vi") == 0 && strcmp(gl, "VN") == 0);

    assert(tt_parse_locale_tag("vi", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "vi") == 0 && gl[0] == '\0');

    assert(tt_parse_locale_tag("en_US.utf8@modern", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "en") == 0 && strcmp(gl, "US") == 0);

    assert(tt_parse_locale_tag("en-GB", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "en-GB") == 0 && strcmp(gl, "GB") == 0);

    assert(tt_parse_locale_tag("zh_TW.UTF-8", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "zh-TW") == 0 && strcmp(gl, "TW") == 0);

    assert(tt_parse_locale_tag("zh-Hant-HK", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "zh-HK") == 0 && strcmp(gl, "HK") == 0);

    assert(tt_parse_locale_tag("zh-Hans-CN", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "zh-CN") == 0 && strcmp(gl, "CN") == 0);

    assert(tt_parse_locale_tag("pt_BR", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "pt-BR") == 0 && strcmp(gl, "BR") == 0);

    assert(tt_parse_locale_tag("es-419", hl, sizeof(hl), gl, sizeof(gl)));
    assert(strcmp(hl, "es-419") == 0 && gl[0] == '\0');

    static const char *const invalid_locales[] = {
        "", "C", "C.UTF-8", "POSIX", "auto",
        "vi\r\nX-Injected: 1", "en;q=0.9", "123", "toolongsubtagvalue"
    };
    for (size_t i = 0; i < sizeof(invalid_locales) / sizeof(invalid_locales[0]); i++) {
        assert(!tt_parse_locale_tag(invalid_locales[i], hl, sizeof(hl), gl, sizeof(gl)));
    }

    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_loc", tmpdir, sizeof(tmpdir));
    char cfg_file[PATH_MAX + 32];
    snprintf(cfg_file, sizeof(cfg_file), "%s/tuitube.json", tmpdir);

    const char *vi_cfg = "{ \"language\": \"vi\" }\n";
    assert(tt_write_file_atomic(cfg_file, vi_cfg, strlen(vi_cfg)));
    TuiTubeConfig cfg;
    assert(config_load(&cfg, tmpdir));
    assert(strcmp(cfg.resolved_hl, "vi") == 0);
    assert(strcmp(cfg.resolved_gl, "VN") == 0);
    config_free(&cfg);

    const char *vi_us_cfg = "{ \"language\": \"vi\", \"region\": \"us\" }\n";
    assert(tt_write_file_atomic(cfg_file, vi_us_cfg, strlen(vi_us_cfg)));
    assert(config_load(&cfg, tmpdir));
    assert(strcmp(cfg.resolved_hl, "vi") == 0);
    assert(strcmp(cfg.resolved_gl, "US") == 0);
    config_free(&cfg);

    /* Load examples/tuitube.json via temp copy */
    size_t ex_len = 0;
    char *ex_raw = tt_read_file("examples/tuitube.json", &ex_len);
    assert(ex_raw != NULL && ex_len > 0);
    assert(tt_write_file_atomic(cfg_file, ex_raw, ex_len));
    free(ex_raw);
    assert(config_load(&cfg, tmpdir));
    assert(!cfg.has_video_format);
    assert(!cfg.has_sub_language);
    assert(!cfg.has_ytdlp_path);
    assert(cfg.ytdlp_path && cfg.ytdlp_path[0] == '\0');
    assert(cfg.language && strcmp(cfg.language, "auto") == 0);
    config_free(&cfg);

    test_unlink_file(cfg_file);
    test_rmdir(tmpdir);

    innertube_set_locale("vi", "VN");
    innertube_get_locale(hl, sizeof(hl), gl, sizeof(gl));
    assert(strcmp(hl, "vi") == 0 && strcmp(gl, "VN") == 0);

    char hdr[64];
    assert(innertube_format_accept_language("vi", hdr, sizeof(hdr)));
    assert(strcmp(hdr, "Accept-Language: vi,en;q=0.8") == 0);
    assert(innertube_format_accept_language("en", hdr, sizeof(hdr)));
    assert(strcmp(hdr, "Accept-Language: en-US,en;q=0.9") == 0);

    innertube_set_locale("en", "US");
}

static void test_original_titles(void) {
    /* (a) Config parsing: true / false / omitted / non-bool */
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_orig_cfg", tmpdir, sizeof(tmpdir));
    char cfg_file[PATH_MAX + 32];
    snprintf(cfg_file, sizeof(cfg_file), "%s/tuitube.json", tmpdir);

    const char *cfg_true = "{ \"original_titles\": true }\n";
    assert(tt_write_file_atomic(cfg_file, cfg_true, strlen(cfg_true)));
    TuiTubeConfig cfg;
    assert(config_load(&cfg, tmpdir));
    assert(cfg.original_titles == true);
    config_free(&cfg);

    const char *cfg_false = "{ \"original_titles\": false }\n";
    assert(tt_write_file_atomic(cfg_file, cfg_false, strlen(cfg_false)));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.original_titles == false);
    config_free(&cfg);

    const char *cfg_omitted = "{ \"language\": \"vi\" }\n";
    assert(tt_write_file_atomic(cfg_file, cfg_omitted, strlen(cfg_omitted)));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.original_titles == true);
    config_free(&cfg);

    const char *cfg_nonbool = "{ \"original_titles\": \"yes\" }\n";
    assert(tt_write_file_atomic(cfg_file, cfg_nonbool, strlen(cfg_nonbool)));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.original_titles == true);
    config_free(&cfg);

    assert(tt_write_file_atomic(cfg_file, "{}\n", 3));
    assert(config_load(&cfg, tmpdir));
    assert(cfg.original_titles == true);
    config_free(&cfg);

    test_unlink_file(cfg_file);
    test_rmdir(tmpdir);

    /* (b) display helper prefers original_title, copies/frees it */
    MediaItem src = {0};
    src.kind = ITEM_VIDEO;
    snprintf(src.id, sizeof(src.id), "abc123XYZ");
    src.title = tt_strdup("Vietnamese title");
    src.original_title = tt_strdup("Original English Title");

    assert(strcmp(media_item_display_title(&src), "Original English Title") == 0);

    MediaItem copy;
    assert(media_item_copy(&copy, &src));
    assert(copy.original_title && strcmp(copy.original_title, "Original English Title") == 0);
    assert(strcmp(media_item_display_title(&copy), "Original English Title") == 0);
    media_item_free_fields(&copy);
    assert(copy.title == NULL && copy.original_title == NULL);

    /* Empty original_title falls back to the localized title */
    MediaItem empty_orig = {0};
    empty_orig.title = tt_strdup("Localized");
    empty_orig.original_title = tt_strdup("");
    assert(strcmp(media_item_display_title(&empty_orig), "Localized") == 0);
    media_item_free_fields(&empty_orig);

    /* NULL original_title falls back too, and NULL item is safe */
    MediaItem no_orig = {0};
    no_orig.title = tt_strdup("Only Title");
    assert(strcmp(media_item_display_title(&no_orig), "Only Title") == 0);
    media_item_free_fields(&no_orig);
    assert(media_item_display_title(NULL) == NULL);
    media_item_free_fields(&src);

    /* (c) oEmbed JSON title extraction */
    char out[128];
    const char *valid =
        "{\"title\":\"I Survived 100 Days in a Cave\","
        "\"author_name\":\"MrBeast\",\"type\":\"video\"}";
    assert(innertube_parse_oembed_json(valid, strlen(valid), out, sizeof(out)));
    assert(strcmp(out, "I Survived 100 Days in a Cave") == 0);

    const char *empty_obj = "{}";
    out[0] = 'x';
    assert(!innertube_parse_oembed_json(empty_obj, strlen(empty_obj), out, sizeof(out)));
    assert(out[0] == '\0');

    const char *empty_title = "{\"title\":\"\"}";
    assert(!innertube_parse_oembed_json(empty_title, strlen(empty_title), out, sizeof(out)));
    assert(out[0] == '\0');

    const char *malformed = "{\"title\": ";
    assert(!innertube_parse_oembed_json(malformed, strlen(malformed), out, sizeof(out)));
    assert(out[0] == '\0');

    const char *non_string_title = "{\"title\": 42}";
    assert(!innertube_parse_oembed_json(non_string_title, strlen(non_string_title), out, sizeof(out)));

    /* (d) player-endpoint fallback JSON title extraction */
    const char *player_valid =
        "{\"videoDetails\":{\"videoId\":\"abc123XYZ\","
        "\"title\":\"Uploader Original Title\"},\"playabilityStatus\":{\"status\":\"OK\"}}";
    assert(innertube_parse_player_title_json(player_valid, strlen(player_valid), out, sizeof(out)));
    assert(strcmp(out, "Uploader Original Title") == 0);

    const char *player_no_details = "{\"playabilityStatus\":{\"status\":\"OK\"}}";
    out[0] = 'x';
    assert(!innertube_parse_player_title_json(player_no_details, strlen(player_no_details),
                                              out, sizeof(out)));
    assert(out[0] == '\0');

    const char *player_no_title = "{\"videoDetails\":{\"videoId\":\"abc123XYZ\"}}";
    assert(!innertube_parse_player_title_json(player_no_title, strlen(player_no_title),
                                              out, sizeof(out)));
    assert(out[0] == '\0');

    const char *player_empty_title = "{\"videoDetails\":{\"title\":\"\"}}";
    assert(!innertube_parse_player_title_json(player_empty_title, strlen(player_empty_title),
                                              out, sizeof(out)));
    assert(out[0] == '\0');

    const char *player_non_string = "{\"videoDetails\":{\"title\":42}}";
    assert(!innertube_parse_player_title_json(player_non_string, strlen(player_non_string),
                                              out, sizeof(out)));
    assert(out[0] == '\0');

    const char *player_malformed = "{\"videoDetails\":{\"title\": ";
    assert(!innertube_parse_player_title_json(player_malformed, strlen(player_malformed),
                                              out, sizeof(out)));
    assert(out[0] == '\0');

    const char *oembed_missing_title = "{\"author_name\":\"Nobody\"}";
    assert(!innertube_parse_oembed_json(oembed_missing_title, strlen(oembed_missing_title),
                                        out, sizeof(out)));

    /* oEmbed failure triggers the player fallback; oEmbed success wins. */
    assert(innertube_parse_original_title_fallback(NULL, 0, false,
                                                   player_valid, strlen(player_valid), true,
                                                   out, sizeof(out)));
    assert(strcmp(out, "Uploader Original Title") == 0);
    assert(innertube_parse_original_title_fallback(valid, strlen(valid), true,
                                                   player_valid, strlen(player_valid), true,
                                                   out, sizeof(out)));
    assert(strcmp(out, "I Survived 100 Days in a Cave") == 0);
    out[0] = 'x';
    assert(!innertube_parse_original_title_fallback(NULL, 0, false,
                                                    player_malformed, strlen(player_malformed), true,
                                                    out, sizeof(out)));
    assert(out[0] == '\0');
    assert(innertube_parse_original_title_fallback(oembed_missing_title,
                                                   strlen(oembed_missing_title), true,
                                                   player_valid, strlen(player_valid), true,
                                                   out, sizeof(out)));
    assert(strcmp(out, "Uploader Original Title") == 0);

    /* (e) Cache reset is callable and idempotent */
    innertube_original_title_cache_reset();
    innertube_original_title_cache_reset();
    innertube_original_title_cache_reset();
}

static void test_original_title_detail_merge(void) {
    MediaItem selected = {0};
    selected.kind = ITEM_VIDEO;
    snprintf(selected.id, sizeof(selected.id), "mergeVid1");
    selected.title = tt_strdup("Localized listed title");
    selected.original_title = tt_strdup("Resolved original title");

    MediaItem detail_item;
    assert(media_item_copy(&detail_item, &selected));

    MediaItem localized_detail = {0};
    localized_detail.kind = ITEM_VIDEO;
    snprintf(localized_detail.id, sizeof(localized_detail.id), "mergeVid1");
    localized_detail.title = tt_strdup("Localized detail title");
    localized_detail.author = tt_strdup("Channel");
    localized_detail.description = tt_strdup("Description");
    localized_detail.details_loaded = true;

    assert(media_item_apply_detail_merge(&selected, &detail_item, true, &localized_detail));
    assert(strcmp(selected.title, "Localized detail title") == 0);
    assert(selected.original_title && strcmp(selected.original_title, "Resolved original title") == 0);
    assert(detail_item.original_title &&
           strcmp(detail_item.original_title, "Resolved original title") == 0);
    assert(strcmp(media_item_display_title(&detail_item), "Resolved original title") == 0);

    MediaItem fresh_original = {0};
    fresh_original.kind = ITEM_VIDEO;
    snprintf(fresh_original.id, sizeof(fresh_original.id), "mergeVid1");
    fresh_original.title = tt_strdup("Localized detail title");
    fresh_original.original_title = tt_strdup("New original from detail");
    assert(media_item_apply_detail_merge(&selected, &detail_item, true, &fresh_original));
    assert(strcmp(media_item_display_title(&selected), "New original from detail") == 0);
    assert(strcmp(media_item_display_title(&detail_item), "New original from detail") == 0);

    /* Detail refresh without an original must not discard the resolved one. */
    MediaItem localized_refresh = {0};
    localized_refresh.kind = ITEM_VIDEO;
    snprintf(localized_refresh.id, sizeof(localized_refresh.id), "mergeVid1");
    localized_refresh.title = tt_strdup("Localized again");
    assert(media_item_apply_detail_merge(&selected, &detail_item, true, &localized_refresh));
    assert(strcmp(media_item_display_title(&selected), "New original from detail") == 0);
    assert(strcmp(media_item_display_title(&detail_item), "New original from detail") == 0);

    /* A resolved original already in the detail pane must reach the row. */
    MediaItem pane_only = {0};
    pane_only.kind = ITEM_VIDEO;
    snprintf(pane_only.id, sizeof(pane_only.id), "mergeVid2");
    pane_only.title = tt_strdup("Pane localized");
    pane_only.original_title = tt_strdup("Pane resolved original");

    MediaItem row_without_original = {0};
    row_without_original.kind = ITEM_VIDEO;
    snprintf(row_without_original.id, sizeof(row_without_original.id), "mergeVid2");
    row_without_original.title = tt_strdup("Row localized");

    MediaItem detail_without_original = {0};
    detail_without_original.kind = ITEM_VIDEO;
    snprintf(detail_without_original.id, sizeof(detail_without_original.id), "mergeVid2");
    detail_without_original.title = tt_strdup("Detail localized");
    assert(media_item_apply_detail_merge(&row_without_original, &pane_only, true,
                                         &detail_without_original));
    assert(strcmp(media_item_display_title(&row_without_original),
                  "Pane resolved original") == 0);
    assert(strcmp(media_item_display_title(&pane_only), "Pane resolved original") == 0);

    media_item_free_fields(&selected);
    media_item_free_fields(&detail_item);
    media_item_free_fields(&localized_detail);
    media_item_free_fields(&fresh_original);
    media_item_free_fields(&localized_refresh);
    media_item_free_fields(&pane_only);
    media_item_free_fields(&row_without_original);
    media_item_free_fields(&detail_without_original);
}

static void test_original_opt_out_display_and_merge(void) {
    MediaItem row = {0};
    row.kind = ITEM_VIDEO;
    snprintf(row.id, sizeof(row.id), "optOut01");
    row.title = tt_strdup("Localized row title");
    row.original_title = tt_strdup("Original row title");
    row.description = tt_strdup("Localized row description");
    row.original_description = tt_strdup("Original row description");

    /* Display selection only honours originals when explicitly enabled. */
    assert(strcmp(media_item_display_title_for(&row, true), "Original row title") == 0);
    assert(strcmp(media_item_display_title_for(&row, false), "Localized row title") == 0);
    assert(strcmp(media_item_display_description_for(&row, true),
                  "Original row description") == 0);
    assert(strcmp(media_item_display_description_for(&row, false),
                  "Localized row description") == 0);
    assert(media_item_has_description_for(&row, true));
    assert(media_item_has_description_for(&row, false));
    assert(media_item_display_title(NULL) == NULL);
    assert(media_item_display_title_for(NULL, false) == NULL);
    assert(media_item_display_description_for(NULL, true) == NULL);

    /* A localized detail refresh after an original response keeps both the
       localized metadata and the resolved original; only display selection
       decides which one is shown. */
    MediaItem pane;
    assert(media_item_copy(&pane, &row));
    MediaItem localized_refresh = {0};
    localized_refresh.kind = ITEM_VIDEO;
    snprintf(localized_refresh.id, sizeof(localized_refresh.id), "optOut01");
    localized_refresh.title = tt_strdup("Newer localized detail title");
    localized_refresh.description = tt_strdup("Newer localized detail description");
    assert(media_item_apply_detail_merge(&row, &pane, true, &localized_refresh));
    assert(strcmp(row.title, "Newer localized detail title") == 0);
    assert(strcmp(row.description, "Newer localized detail description") == 0);
    assert(strcmp(media_item_display_title_for(&row, true), "Original row title") == 0);
    assert(strcmp(media_item_display_title_for(&row, false),
                  "Newer localized detail title") == 0);
    assert(strcmp(media_item_display_description_for(&row, false),
                  "Newer localized detail description") == 0);

    /* Empty originals never leak through the opt-out path. */
    free(row.original_title);
    row.original_title = tt_strdup("");
    free(row.original_description);
    row.original_description = tt_strdup("");
    assert(strcmp(media_item_display_title_for(&row, false),
                  "Newer localized detail title") == 0);
    assert(strcmp(media_item_display_title_for(&row, true),
                  "Newer localized detail title") == 0);

    media_item_free_fields(&row);
    media_item_free_fields(&pane);
    media_item_free_fields(&localized_refresh);
}

static void test_background_title_patch_is_field_only(void) {
    MediaItem detail = {0};
    detail.kind = ITEM_VIDEO;
    snprintf(detail.id, sizeof(detail.id), "patchVid1");
    detail.title = tt_strdup("Newest detail title");
    detail.author = tt_strdup("Channel");
    detail.description = tt_strdup("Newest detail description");

    assert(media_item_set_original_title(&detail, "Late original title"));
    assert(strcmp(detail.original_title, "Late original title") == 0);
    assert(strcmp(detail.title, "Newest detail title") == 0);
    assert(strcmp(detail.description, "Newest detail description") == 0);
    assert(strcmp(detail.author, "Channel") == 0);

    /* A resolved original is never overwritten by a later background result. */
    assert(!media_item_set_original_title(&detail, "Stale original title"));
    assert(strcmp(detail.original_title, "Late original title") == 0);
    assert(!media_item_set_original_title(&detail, ""));
    assert(!media_item_set_original_title(NULL, "x"));

    /* media_item_merge_details treats its source as the newer, authoritative
       detail response for localized fields, while preserving a non-empty
       original when the source has none. Stale-response rejection belongs to
       the request_gen checks in app_process_async_results(), not this helper. */
    MediaItem incoming = {0};
    incoming.kind = ITEM_VIDEO;
    snprintf(incoming.id, sizeof(incoming.id), "patchVid1");
    incoming.title = tt_strdup("Newer detail title");
    incoming.description = tt_strdup("Newer detail description");
    media_item_merge_details(&detail, &incoming);
    assert(strcmp(detail.title, "Newer detail title") == 0);
    assert(strcmp(detail.description, "Newer detail description") == 0);
    assert(strcmp(detail.original_title, "Late original title") == 0);
    assert(strcmp(detail.author, "Channel") == 0);

    media_item_free_fields(&detail);
    media_item_free_fields(&incoming);
}

static void test_detail_merge_preserves_relative_publish_text(void) {
    MediaItem row = {0};
    row.kind = ITEM_VIDEO;
    snprintf(row.id, sizeof(row.id), "ageVid01");
    row.title = tt_strdup("Old row title");
    row.published_text = tt_strdup("3 days ago");
    row.published_epoch = 123;

    MediaItem pane;
    assert(media_item_copy(&pane, &row));

    MediaItem detail = {0};
    detail.kind = ITEM_VIDEO;
    snprintf(detail.id, sizeof(detail.id), "ageVid01");
    detail.title = tt_strdup("New detail title");
    detail.description = tt_strdup("New detail description");
    detail.published_text = tt_strdup("Nov 26, 2026");
    detail.published_epoch = 456;
    detail.details_loaded = true;

    assert(media_item_apply_detail_merge(&row, &pane, true, &detail));
    assert(row.published_text && strcmp(row.published_text, "3 days ago") == 0);
    assert(pane.published_text && strcmp(pane.published_text, "Nov 26, 2026") == 0);
    assert(detail.published_text && strcmp(detail.published_text, "Nov 26, 2026") == 0);
    assert(strcmp(row.title, "New detail title") == 0);
    assert(strcmp(row.description, "New detail description") == 0);

    MediaItem fresh_pane;
    assert(media_item_copy(&fresh_pane, &row));
    MediaItem other_detail = {0};
    other_detail.kind = ITEM_VIDEO;
    snprintf(other_detail.id, sizeof(other_detail.id), "otherVid02");
    other_detail.title = tt_strdup("Other detail title");
    other_detail.published_text = tt_strdup("Nov 27, 2026");
    other_detail.published_epoch = 789;
    other_detail.details_loaded = true;
    assert(media_item_apply_detail_merge(&row, &fresh_pane, true, &other_detail));
    assert(row.published_text && strcmp(row.published_text, "3 days ago") == 0);
    assert(fresh_pane.published_text && strcmp(fresh_pane.published_text, "Nov 27, 2026") == 0);

    MediaItem row_without_age = {0};
    row_without_age.kind = ITEM_VIDEO;
    snprintf(row_without_age.id, sizeof(row_without_age.id), "ageVid03");
    row_without_age.title = tt_strdup("No age row");
    MediaItem pane_without_age;
    assert(media_item_copy(&pane_without_age, &row_without_age));
    MediaItem dated_detail = {0};
    dated_detail.kind = ITEM_VIDEO;
    snprintf(dated_detail.id, sizeof(dated_detail.id), "ageVid03");
    dated_detail.title = tt_strdup("Dated detail");
    dated_detail.published_text = tt_strdup("Nov 28, 2026");
    dated_detail.details_loaded = true;
    assert(media_item_apply_detail_merge(&row_without_age, &pane_without_age, true, &dated_detail));
    assert(row_without_age.published_text &&
           strcmp(row_without_age.published_text, "Nov 28, 2026") == 0);
    assert(pane_without_age.published_text &&
           strcmp(pane_without_age.published_text, "Nov 28, 2026") == 0);

    MediaItem whitespace_row = {0};
    whitespace_row.kind = ITEM_VIDEO;
    snprintf(whitespace_row.id, sizeof(whitespace_row.id), "ageVid04");
    whitespace_row.title = tt_strdup("Whitespace row");
    whitespace_row.published_text = tt_strdup("   ");
    MediaItem whitespace_pane;
    assert(media_item_copy(&whitespace_pane, &whitespace_row));
    MediaItem whitespace_detail = {0};
    whitespace_detail.kind = ITEM_VIDEO;
    snprintf(whitespace_detail.id, sizeof(whitespace_detail.id), "ageVid04");
    whitespace_detail.title = tt_strdup("Whitespace detail");
    whitespace_detail.published_text = tt_strdup("Nov 29, 2026");
    whitespace_detail.details_loaded = true;
    assert(media_item_apply_detail_merge(&whitespace_row, &whitespace_pane, true,
                                         &whitespace_detail));
    assert(whitespace_row.published_text &&
           strcmp(whitespace_row.published_text, "Nov 29, 2026") == 0);
    assert(whitespace_pane.published_text &&
           strcmp(whitespace_pane.published_text, "Nov 29, 2026") == 0);

    media_item_free_fields(&row);
    media_item_free_fields(&pane);
    media_item_free_fields(&detail);
    media_item_free_fields(&fresh_pane);
    media_item_free_fields(&other_detail);
    media_item_free_fields(&row_without_age);
    media_item_free_fields(&pane_without_age);
    media_item_free_fields(&dated_detail);
    media_item_free_fields(&whitespace_row);
    media_item_free_fields(&whitespace_pane);
    media_item_free_fields(&whitespace_detail);
}

static void test_copy_description_gating_and_player_opt_out(void) {
    MediaItem item = {0};
    item.kind = ITEM_VIDEO;
    snprintf(item.id, sizeof(item.id), "copyVid01");
    item.title = tt_strdup("Localized copy title");
    item.original_title = tt_strdup("Original copy title");
    item.original_description = tt_strdup("Only original description");

    /* "Copy Description" is offered when only original_description exists and
       copies exactly the displayed text. */
    assert(media_item_has_description_for(&item, true));
    assert(strcmp(media_item_display_description_for(&item, true),
                  "Only original description") == 0);
    /* With originals opted out the localized path is empty, so the menu entry
       must not appear. */
    assert(!media_item_has_description_for(&item, false));
    assert(media_item_display_description_for(&item, false) == NULL);

    item.description = tt_strdup("Localized description only");
    free(item.original_description);
    item.original_description = NULL;
    assert(media_item_has_description_for(&item, true));
    assert(strcmp(media_item_display_description_for(&item, true),
                  "Localized description only") == 0);
    assert(media_item_has_description_for(&item, false));
    assert(strcmp(media_item_display_description_for(&item, false),
                  "Localized description only") == 0);

    /* Player titles follow the same config flag. */
    assert(strcmp(player_video_title_for(&item, true), "Original copy title") == 0);
    assert(strcmp(player_video_title_for(&item, false), "Localized copy title") == 0);
    assert(player_video_title_for(NULL, true) == NULL);

    char *mpv_arg = NULL;
    char *vlc_arg = NULL;
    assert(player_build_title_args_for(&item, false, &mpv_arg, &vlc_arg));
    assert(strcmp(mpv_arg, "--force-media-title=Localized copy title") == 0);
    assert(strcmp(vlc_arg, "--meta-title=Localized copy title") == 0);
    free(mpv_arg);
    free(vlc_arg);
    assert(player_build_title_args_for(&item, true, &mpv_arg, &vlc_arg));
    assert(strcmp(mpv_arg, "--force-media-title=Original copy title") == 0);
    assert(strcmp(vlc_arg, "--meta-title=Original copy title") == 0);
    free(mpv_arg);
    free(vlc_arg);

    media_item_free_fields(&item);
}

static void test_row_freshness_text_filtering(void) {
    assert(media_item_row_freshness_text(NULL) == NULL);

    MediaItem it = {0};
    it.kind = ITEM_VIDEO;
    assert(media_item_row_freshness_text(&it) == NULL);

    it.published_text = tt_strdup("");
    assert(media_item_row_freshness_text(&it) == NULL);

    free(it.published_text);
    it.published_text = tt_strdup("   \t ");
    assert(media_item_row_freshness_text(&it) == NULL);

    free(it.published_text);
    it.published_text = tt_strdup("Nov 26, 2026");
    assert(media_item_row_freshness_text(&it) == NULL);

    free(it.published_text);
    it.published_text = tt_strdup("2026-07-08");
    assert(media_item_row_freshness_text(&it) == NULL);

    free(it.published_text);
    it.published_text = tt_strdup("3 days ago");
    assert(media_item_row_freshness_text(&it) == it.published_text);

    free(it.published_text);
    it.published_text = tt_strdup("  20 minutes ago");
    assert(media_item_row_freshness_text(&it) == it.published_text);

    free(it.published_text);
    it.published_text = tt_strdup("3 ng\xC3\xA0y tr\xC6\xB0\xE1\xBB\x9B" "c");
    assert(media_item_row_freshness_text(&it) == it.published_text);

    it.kind = ITEM_CHANNEL;
    assert(media_item_row_freshness_text(&it) == NULL);

    it.kind = ITEM_PLAYLIST;
    assert(media_item_row_freshness_text(&it) == NULL);

    media_item_free_fields(&it);
}

static void test_player_title_selection_opt_out(void) {
    MediaItem row = {0};
    row.kind = ITEM_VIDEO;
    snprintf(row.id, sizeof(row.id), "viewVid01");
    row.title = tt_strdup("Localized view title");
    row.original_title = tt_strdup("Original view title");

    assert(strcmp(player_video_title_for(&row, false), "Localized view title") == 0);
    assert(strcmp(player_video_title_for(&row, true), "Original view title") == 0);

    char *mpv_arg = NULL;
    char *vlc_arg = NULL;
    assert(player_build_title_args_for(&row, false, &mpv_arg, &vlc_arg));
    assert(strcmp(mpv_arg, "--force-media-title=Localized view title") == 0);
    assert(strcmp(vlc_arg, "--meta-title=Localized view title") == 0);
    free(mpv_arg);
    free(vlc_arg);

    assert(player_build_title_args_for(&row, true, &mpv_arg, &vlc_arg));
    assert(strcmp(mpv_arg, "--force-media-title=Original view title") == 0);
    assert(strcmp(vlc_arg, "--meta-title=Original view title") == 0);
    free(mpv_arg);
    free(vlc_arg);

    free(row.title);
    row.title = NULL;
    assert(strcmp(player_video_title_for(&row, false), "viewVid01") == 0);
    assert(strcmp(player_video_title_for(&row, true), "Original view title") == 0);

    assert(player_video_title_for(NULL, true) == NULL);
    assert(player_video_title_for(NULL, false) == NULL);
    assert(!player_build_title_args_for(NULL, true, &mpv_arg, &vlc_arg));
    assert(mpv_arg == NULL && vlc_arg == NULL);

    media_item_free_fields(&row);
}

static void test_desc_link_hit_translation_and_clipping(void) {
    TtLinkRect rects[4] = {0};
    rects[0].rect = (TtRectF){10.0, 30.0, 40.0, 15.0};
    rects[0].link = 0;
    rects[1].rect = (TtRectF){100.0, 10.0, 50.0, 15.0};
    rects[1].link = 1;
    TtRectF area = {50.0, 100.0, 200.0, 50.0};

    assert(tt_desc_link_hit(NULL, 0, area, 0.0, 60.0, 140.0) == -1);

    /* Outside the description viewport horizontally/vertically. */
    assert(tt_desc_link_hit(rects, 2, area, 0.0, 49.0, 110.0) == -1);
    assert(tt_desc_link_hit(rects, 2, area, 0.0, 50.0, 99.0) == -1);
    assert(tt_desc_link_hit(rects, 2, area, 0.0, 250.0, 110.0) == -1);
    assert(tt_desc_link_hit(rects, 2, area, 0.0, 100.0, 150.0) == -1);

    /* Link 0 is at layout y=30, so unscrolled it maps to viewport y=130. */
    assert(tt_desc_link_hit(rects, 2, area, 0.0, 65.0, 140.0) == 0);
    assert(tt_desc_link_hit(rects, 2, area, 0.0, 49.0, 140.0) == -1);

    /* Scrolling by 20 moves the rect above the viewport: no stale hit. */
    assert(tt_desc_link_hit(rects, 2, area, 20.0, 65.0, 110.0) == 0);
    assert(tt_desc_link_hit(rects, 2, area, 20.0, 65.0, 140.0) == -1);
    assert(tt_desc_link_hit(rects, 2, area, 40.0, 65.0, 90.0) == -1);

    /* Link 1 is partly above the viewport; only its clipped part is hittable. */
    assert(tt_desc_link_hit(rects, 2, area, 0.0, 160.0, 112.0) == 1);
    assert(tt_desc_link_hit(rects, 2, area, 0.0, 160.0, 150.0) == -1);
    assert(tt_desc_link_hit(rects, 2, area, 5.0, 160.0, 108.0) == 1);
    assert(tt_desc_link_hit(rects, 2, area, 5.0, 160.0, 103.0) == -1);

    /* Overlapping rectangles resolve topmost-first. */
    TtLinkRect overlap[2] = {0};
    overlap[0].rect = (TtRectF){20.0, 20.0, 60.0, 20.0};
    overlap[0].link = 0;
    overlap[1].rect = (TtRectF){30.0, 22.0, 60.0, 20.0};
    overlap[1].link = 1;
    assert(tt_desc_link_hit(overlap, 2, area, 0.0, 85.0, 130.0) == 1);
    assert(tt_desc_link_hit(overlap, 2, area, 0.0, 75.0, 132.0) == 0);
}

static void test_original_description_and_url_links(void) {
    char title[128];
    char *desc = NULL;
    const char *player =
        "{\"videoDetails\":{\"title\":\"Vinh Xo goc\","
        "\"shortDescription\":\"Dong 1\\nXem https://youtube.com/@VinhXo (nguon).\"}}";
    assert(innertube_parse_player_metadata_json(player, strlen(player), title, sizeof(title), &desc));
    assert(strcmp(title, "Vinh Xo goc") == 0);
    assert(desc && strcmp(desc, "Dong 1\nXem https://youtube.com/@VinhXo (nguon).") == 0);
    free(desc);
    desc = NULL;

    const char *desc_only =
        "{\"videoDetails\":{\"title\":\"\",\"shortDescription\":\"Only description\"}}";
    assert(innertube_parse_player_metadata_json(desc_only, strlen(desc_only), title,
                                                sizeof(title), &desc));
    assert(title[0] == '\0');
    assert(desc && strcmp(desc, "Only description") == 0);
    free(desc);
    desc = NULL;

    const char *no_details = "{\"playabilityStatus\":{\"status\":\"OK\"}}";
    assert(!innertube_parse_player_metadata_json(no_details, strlen(no_details), title,
                                                 sizeof(title), &desc));
    assert(desc == NULL);
    const char *empty_meta = "{\"videoDetails\":{\"title\":\"\",\"shortDescription\":\"\"}}";
    assert(!innertube_parse_player_metadata_json(empty_meta, strlen(empty_meta), title,
                                                 sizeof(title), &desc));
    assert(desc == NULL);
    const char *malformed = "{\"videoDetails\":";
    assert(!innertube_parse_player_metadata_json(malformed, strlen(malformed), title,
                                                 sizeof(title), &desc));
    assert(desc == NULL);

    MediaItem item = {0};
    item.kind = ITEM_VIDEO;
    snprintf(item.id, sizeof(item.id), "descVid01");
    item.title = tt_strdup("Localized title");
    item.description = tt_strdup("Localized description");
    item.original_description = tt_strdup("Original description");
    assert(strcmp(media_item_display_description(&item), "Original description") == 0);

    MediaItem copy;
    assert(media_item_copy(&copy, &item));
    assert(copy.original_description &&
           strcmp(copy.original_description, "Original description") == 0);
    assert(strcmp(media_item_display_description(&copy), "Original description") == 0);
    media_item_free_fields(&copy);
    assert(copy.original_description == NULL);

    MediaItem localized = {0};
    localized.kind = ITEM_VIDEO;
    snprintf(localized.id, sizeof(localized.id), "descVid01");
    localized.description = tt_strdup("Localized refresh");
    MediaItem pane;
    assert(media_item_copy(&pane, &item));
    assert(media_item_apply_detail_merge(&item, &pane, true, &localized));
    assert(strcmp(media_item_display_description(&item), "Original description") == 0);
    assert(strcmp(media_item_display_description(&pane), "Original description") == 0);

    item.original_description[0] = '\0';
    assert(strcmp(media_item_display_description(&item), "Localized refresh") == 0);
    media_item_free_fields(&item);
    media_item_free_fields(&pane);
    media_item_free_fields(&localized);

    const char *text =
        "Read https://Example.com/a_(b), www.youtube.com/@chan and youtu.be/x. "
        "Wiki en.wikipedia.org/wiki/Test. Not ftp://example.com or a@b.com or https://x.com/...";
    TtTextSpan spans[8];
    size_t n = tt_find_url_spans(text, spans, 8);
    assert(n == 4);
    char url[256];
    assert(tt_url_from_span(text, spans[0], url, sizeof(url)));
    assert(strcmp(url, "https://Example.com/a_(b)") == 0);
    assert(tt_url_from_span(text, spans[1], url, sizeof(url)));
    assert(strcmp(url, "https://www.youtube.com/@chan") == 0);
    assert(tt_url_from_span(text, spans[2], url, sizeof(url)));
    assert(strcmp(url, "https://youtu.be/x") == 0);
    assert(tt_url_from_span(text, spans[3], url, sizeof(url)));
    assert(strcmp(url, "https://en.wikipedia.org/wiki/Test") == 0);

    const char *shortener = "Mirror: bit.ly/abc123 and t.co/x";
    n = tt_find_url_spans(shortener, spans, 8);
    assert(n == 2);
    assert(tt_url_from_span(shortener, spans[0], url, sizeof(url)));
    assert(strcmp(url, "https://bit.ly/abc123") == 0);
    assert(tt_url_from_span(shortener, spans[1], url, sizeof(url)));
    assert(strcmp(url, "https://t.co/x") == 0);

    const char *filenames =
        "README.md (README.md) config.json Node.js libfoo.so image.png www.foo";
    assert(tt_find_url_spans(filenames, spans, 8) == 0);

    const char *explicit_file = "https://README.md";
    n = tt_find_url_spans(explicit_file, spans, 8);
    assert(n == 1);
    assert(tt_url_from_span(explicit_file, spans[0], url, sizeof(url)));
    assert(strcmp(url, "https://README.md") == 0);

    TtTextSpan none[4];
    assert(tt_find_url_spans("mail me at a@b.com or ftp://x", none, 4) == 0);
    const char *caps = "HTTP://Example.COM/path";
    assert(tt_find_url_spans(caps, spans, 8) == 1);
    assert(tt_url_from_span(caps, spans[0], url, sizeof(url)));
    assert(strcmp(url, "HTTP://Example.COM/path") == 0);

    char err[64] = {0};
    assert(!tt_open_url("ftp://example.com", err, sizeof(err)));
    assert(err[0] != '\0');
    assert(!tt_open_url("javascript:alert(1)", err, sizeof(err)));
    assert(!tt_open_url("https://exa mple.com", err, sizeof(err)));
    assert(!tt_open_url("", err, sizeof(err)));
}

static void test_url_scan_long_token(void) {
    enum { LONG_TOKEN_BYTES = 64 * 1024 };
    char *long_token = malloc((size_t)LONG_TOKEN_BYTES + 1);
    assert(long_token);
    for (size_t i = 0; i < LONG_TOKEN_BYTES; i++) {
        long_token[i] = (i % 2 == 0) ? 'a' : ',';
    }
    long_token[LONG_TOKEN_BYTES] = '\0';

    TtTextSpan spans[4];
    assert(tt_find_url_spans(long_token, spans, 4) == 0);

    char *with_url = tt_asprintf("%s https://example.com/ok", long_token);
    assert(with_url);
    size_t n = tt_find_url_spans(with_url, spans, 4);
    assert(n == 1);
    char url[64];
    assert(tt_url_from_span(with_url, spans[0], url, sizeof(url)));
    assert(strcmp(url, "https://example.com/ok") == 0);
    free(with_url);
    free(long_token);

    char explicit_url[400];
    size_t pos = (size_t)snprintf(explicit_url, sizeof(explicit_url),
                                  "https://example.com/");
    while (pos < 300) explicit_url[pos++] = 'a';
    explicit_url[pos] = '\0';
    n = tt_find_url_spans(explicit_url, spans, 4);
    assert(n == 1);
    assert(spans[0].start == 0);
    assert(spans[0].end == strlen(explicit_url));

    enum { CAP_BYTES = 2048 };
    char *at_cap = malloc(CAP_BYTES + 1);
    assert(at_cap);
    size_t prefix = (size_t)snprintf(at_cap, CAP_BYTES + 1, "https://example.com/");
    memset(at_cap + prefix, 'a', CAP_BYTES - prefix);
    at_cap[CAP_BYTES] = '\0';
    assert(tt_find_url_spans(at_cap, spans, 4) == 1);
    free(at_cap);

    assert(tt_find_url_spans("https://example.com/path?u=other.com...", spans, 4) == 0);
    n = tt_find_url_spans("https://example.com/path?u=other.com... https://good.example/ok",
                          spans, 4);
    assert(n == 1);
    assert(tt_url_from_span("https://example.com/path?u=other.com... https://good.example/ok",
                            spans[0], url, sizeof(url)));
    assert(strcmp(url, "https://good.example/ok") == 0);
}

static void test_url_link_rect_geometry(void) {
    /*
     * Two long URLs separated by prose. At this narrow width every URL must
     * wrap across multiple visual lines regardless of font metrics, so the
     * assertions below do not depend on which font "Sans" resolves to.
     */
    const char *text =
        "See https://example.com/a/very/long/path/that/must/wrap/across/lines/for/testing "
        "and https://www.youtube.com/@channel/with/a/long/vanity/name too.";
    TtTextSpan spans[8];
    size_t span_count = tt_find_url_spans(text, spans, 8);
    assert(span_count == 2);

    /* Use a private font map/context so Pango's global default map (and its
       fontconfig caches) is never created inside the sanitizer run. */
    PangoFontMap *fm = pango_cairo_font_map_new();
    assert(fm != NULL);
    PangoContext *ctx = pango_font_map_create_context(fm);
    assert(ctx != NULL);
    PangoLayout *layout = pango_layout_new(ctx);
    assert(layout != NULL);

    PangoFontDescription *fd = pango_font_description_new();
    pango_font_description_set_family(fd, "Sans");
    pango_font_description_set_absolute_size(fd, 13.0 * PANGO_SCALE);
    pango_layout_set_font_description(layout, fd);
    pango_font_description_free(fd);
    pango_layout_set_text(layout, text, -1);
    pango_layout_set_width(layout, (int)(120 * PANGO_SCALE));
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);

    TtLinkRect rects[32];
    size_t rect_count = tt_layout_link_rects(layout, spans, span_count, rects, 32);
    assert(rect_count > 0);

    /* Every rectangle must be a plausible, positive-size hit target. */
    for (size_t i = 0; i < rect_count; i++) {
        assert(rects[i].link < span_count);
        assert(rects[i].rect.w > 0.5);
        assert(rects[i].rect.h > 0.5);
    }

    /* Both links must produce at least one rectangle. */
    bool seen[2] = {false, false};
    for (size_t i = 0; i < rect_count; i++) seen[rects[i].link] = true;
    assert(seen[0] && seen[1]);

    /* The URLs are longer than the width, so each spans several visual lines. */
    size_t per_link[2] = {0, 0};
    for (size_t i = 0; i < rect_count; i++) per_link[rects[i].link]++;
    assert(per_link[0] >= 2 && per_link[1] >= 2);

    /*
     * Cross-check every rectangle against Pango's own index-to-position
     * oracle for the first byte of its link. This catches passing
     * line-relative byte indexes to Pango, which shifts later-line links.
     */
    for (size_t i = 0; i < rect_count; i++) {
        const TtTextSpan *span = &spans[rects[i].link];
        PangoRectangle pos;
        pango_layout_index_to_pos(layout, (int)span->start, &pos);
        double want_x = (double)pos.x / PANGO_SCALE;
        double want_y = (double)pos.y / PANGO_SCALE;
        /* Only the first rectangle of each link starts at the link's first byte. */
        bool first_of_link = true;
        for (size_t j = 0; j < i; j++) {
            if (rects[j].link == rects[i].link) first_of_link = false;
        }
        if (first_of_link) {
            assert(fabs(rects[i].rect.x - want_x) < 2.0);
            assert(fabs(rects[i].rect.y - want_y) < 2.0);
        }
    }

    /*
     * Rect heights must describe one line, not the line's absolute bottom
     * offset. With the yrange API misread as a height, rectangles further down
     * the layout grow progressively taller; every rect height here is one
     * line pitch, so all heights must be equal within a tolerance.
     */
    double h0 = rects[0].rect.h;
    for (size_t i = 1; i < rect_count; i++) {
        assert(fabs(rects[i].rect.h - h0) < 0.5);
    }

    g_object_unref(layout);
    g_object_unref(ctx);
    g_object_unref(fm);
}

/* Capture a test connection through SQLite's supported extension hook rather
 * than exposing HistoryStore internals or depending on thread scheduling. */
static sqlite3 *history_retry_db;
static int capture_history_db(sqlite3 *db, char **err, const sqlite3_api_routines *api) {
    (void)err; (void)api;
    history_retry_db = db;
    return SQLITE_OK;
}

static int release_history_lock(void *data, int attempts) {
    assert(attempts == 0);
    assert(sqlite3_exec(data, "COMMIT", NULL, NULL, NULL) == SQLITE_OK);
    return 1;
}

static void test_history_remove(void) {
    char dir[PATH_MAX];
    test_make_temp_dir("tuitube_history_remove", dir, sizeof(dir));
    char *profile = tt_path_join(dir, "profile");
    assert(profile && tt_mkdir_p(profile, 0700));

    HistoryStore *store = history_store_open(profile);
    HistoryStore *other = history_store_open(profile);
    assert(store && other);
    MediaItem a = {.id = "history-a", .title = "A"};
    MediaItem b = {.id = "history-b", .title = "B"};
    MediaItem c = {.id = "history-c", .title = "C"};
    assert(history_store_record(store, &a, 10));
    assert(history_store_record(store, &b, 20));
    assert(history_store_record(store, &c, 30));
    assert(!history_store_remove(NULL, "history-a"));
    assert(!history_store_remove(store, NULL));
    assert(!history_store_remove(store, ""));
    assert(history_store_remove(store, "missing"));
    char *db_path = tt_path_join(profile, "history.sqlite3");
    assert(db_path);
    sqlite3 *locker = NULL;
    assert(sqlite3_open(db_path, &locker) == SQLITE_OK);
    assert(sqlite3_exec(locker, "BEGIN IMMEDIATE", NULL, NULL, NULL) == SQLITE_OK);
    assert(!history_store_remove(store, "history-b"));
    assert(sqlite3_exec(locker, "ROLLBACK", NULL, NULL, NULL) == SQLITE_OK);
    assert(sqlite3_close(locker) == SQLITE_OK);
    assert(history_store_remove(store, "history-b"));
    assert(history_store_remove(other, "history-b"));
    bool changed = true;
    assert(history_store_fill_original_title(store, "history-b", "Deleted", &changed));
    assert(!changed);
    history_store_close(other);
    other = history_store_open(profile);
    assert(other);

    HistoryList history = {0};
    assert(history_store_load(store, &history));
    assert(history.count == 2);
    assert(strcmp(history.items[0].video_id, "history-c") == 0);
    assert(strcmp(history.items[1].video_id, "history-a") == 0);
    assert(history_remove(&history, "history-c"));
    assert(history.count == 1 && strcmp(history.items[0].video_id, "history-a") == 0);
    assert(history_remove(&history, "history-a"));
    assert(history.count == 0);
    assert(!history_remove(&history, "history-a"));
    assert(!history_remove(&history, NULL));
    history_free(&history);

    history_init(&history);
    assert(history_store_load(other, &history) && history.count == 2);
    assert(history_store_record(store, &b, 40));
    assert(history_store_load(other, &history) && history.count == 3);
    assert(strcmp(history.items[0].video_id, "history-b") == 0);
    assert(history_contains(&history, "history-a"));
    assert(history_contains(&history, "history-c"));
    history_free(&history);
    history_store_close(other);
    history_store_close(store);
    test_unlink_file(db_path);
    test_rmdir(profile);
    test_rmdir(dir);
    free(db_path);
    free(profile);
}

static void test_history_original_title_roundtrip(void) {
    char dir[PATH_MAX];
    test_make_temp_dir("tuitube_history", dir, sizeof(dir));
    char *profile = tt_path_join(dir, "profile caf\xC3\xA9");
    assert(profile && tt_mkdir_p(profile, 0700));
    char *legacy_path = tt_path_join(profile, "history.json");
    char *db_path = tt_path_join(profile, "history.sqlite3");
    assert(legacy_path && db_path);

    const char *legacy = "[/* old history */ null, {},"
        "{\"video_id\":\"legacy01\",\"title\":\"Legacy title\",\"author\":\"Old\"},"
        "{\"video_id\":\"oldest\",\"watched_at\":9223372036854770000},"
        "{\"video_id\":\"legacy01\",\"title\":\"duplicate\"},]";
    assert(tt_write_file_atomic(legacy_path, "[bad", 4));
    assert(!history_store_open(profile)); /* Schema creation must roll back with the import. */
    assert(tt_write_file_atomic(legacy_path, legacy, strlen(legacy)));
    HistoryStore *app = history_store_open(profile);
    HistoryStore *plugin = history_store_open(profile);
    assert(app && plugin);
    char *backup = tt_read_file(legacy_path, NULL);
    assert(backup && strcmp(backup, legacy) == 0);
    free(backup);

    HistoryList hl = {0}, other = {0};
    assert(history_store_load(app, &hl));
    assert(history_store_load(plugin, &other));
    assert(hl.count == 2 && other.count == 2);
    assert(strcmp(hl.items[0].video_id, "legacy01") == 0);
    assert(strcmp(hl.items[0].title, "Legacy title") == 0);
    assert(!hl.items[0].original_title[0]);
    assert(hl.items[1].watched_at == INT64_C(9223372036854770000));

    MediaItem first = {.id = "app", .title = "App"};
    MediaItem second = {.id = "plugin", .title = "Plugin"};
    assert(history_store_record(app, &first, 1000));
    assert(history_store_record(plugin, &second, 1000));
    bool changed;
    assert(history_store_fill_original_title(app, second.id, "Original", &changed) && changed);
    assert(history_store_fill_original_title(plugin, second.id, "Stale", &changed) && !changed);
    assert(history_store_fill_original_title(app, "missing", "Original", &changed) && !changed);
    assert(history_store_load(app, &hl) && hl.count == 4);
    assert(strcmp(hl.items[0].video_id, second.id) == 0 && hl.items[0].watched_at == 1000);
    assert(strcmp(hl.items[0].original_title, "Original") == 0);
    assert(strcmp(hl.items[1].video_id, first.id) == 0);
    assert(history_store_record(plugin, &second, 500));
    assert(history_store_load(app, &hl) && hl.count == 4);
    assert(strcmp(hl.items[0].original_title, "Original") == 0 && hl.items[0].watched_at == 500);

    sqlite3 *locker = NULL;
    assert(sqlite3_open(db_path, &locker) == SQLITE_OK);
    assert(sqlite3_exec(locker, "BEGIN IMMEDIATE", NULL, NULL, NULL) == SQLITE_OK);
    MediaItem delayed = {.id = "delayed"};
    assert(!history_store_record(app, &delayed, 1010));
    assert(history_store_load(plugin, &hl) && hl.count == 4);
    assert(sqlite3_exec(locker, "ROLLBACK", NULL, NULL, NULL) == SQLITE_OK);

    assert(sqlite3_auto_extension((void (*)(void))capture_history_db) == SQLITE_OK);
    HistoryStore *retry = history_store_open(profile);
    assert(sqlite3_cancel_auto_extension((void (*)(void))capture_history_db));
    assert(retry && history_retry_db);
    /* Release only once SQLite observes contention. The previous case above
     * retains the production timeout and verifies failure under a held lock. */
    assert(sqlite3_busy_handler(history_retry_db, release_history_lock, locker) == SQLITE_OK);
    assert(sqlite3_exec(locker, "BEGIN EXCLUSIVE", NULL, NULL, NULL) == SQLITE_OK);
    assert(sqlite3_exec(locker,
        "INSERT INTO watch_history SELECT 'contender','','','','','','',1010,MAX(recency)+1"
        " FROM watch_history", NULL, NULL, NULL) == SQLITE_OK);
    assert(history_store_record(retry, &delayed, 1010));
    history_store_close(retry);
    history_retry_db = NULL;
    history_store_close(plugin);
    plugin = history_store_open(profile);
    assert(plugin && history_store_load(plugin, &hl) && hl.count == 6);
    assert(strcmp(hl.items[0].video_id, delayed.id) == 0);
    assert(strcmp(hl.items[1].video_id, "contender") == 0);
    assert(history_contains(&hl, first.id) && history_contains(&hl, second.id));

    for (int i = 0; i < HISTORY_MAX_ENTRIES; i++) {
        MediaItem video = {0};
        snprintf(video.id, sizeof(video.id), "entry-%d", i);
        assert(history_store_record(app, &video, 1000));
    }
    assert(history_store_fill_original_title(app, second.id, "Evicted", &changed) && !changed);
    history_store_close(app);
    history_store_close(plugin);
    assert(tt_write_file_atomic(legacy_path, "[bad", 4));
    app = history_store_open(profile); /* Version 1 skips even a broken legacy file. */
    assert(app && history_store_load(app, &hl));
    assert(hl.count == HISTORY_MAX_ENTRIES && !history_contains(&hl, first.id));
    assert(strcmp(hl.items[0].video_id, "entry-499") == 0);
    history_free(&hl);
    history_free(&other);
    history_store_close(app);
    assert(sqlite3_exec(locker, "PRAGMA user_version=2", NULL, NULL, NULL) == SQLITE_OK);
    assert(!history_store_open(profile));
    assert(sqlite3_close(locker) == SQLITE_OK);
    test_unlink_file(legacy_path);
    test_unlink_file(db_path);
    test_rmdir(profile);
    test_rmdir(dir);
    free(legacy_path);
    free(db_path);
    free(profile);
}

static void test_player_original_title_selection(void) {
    MediaItem video = {0};
    video.kind = ITEM_VIDEO;
    snprintf(video.id, sizeof(video.id), "titleVid01");
    video.title = tt_strdup("Localized player title");

    assert(strcmp(player_video_title(&video), "Localized player title") == 0);

    video.original_title = tt_strdup("Original player title");
    assert(strcmp(player_video_title(&video), "Original player title") == 0);

    char *mpv_arg = NULL;
    char *vlc_arg = NULL;
    assert(player_build_title_args(&video, &mpv_arg, &vlc_arg));
    assert(strcmp(mpv_arg, "--force-media-title=Original player title") == 0);
    assert(strcmp(vlc_arg, "--meta-title=Original player title") == 0);
    free(mpv_arg);
    free(vlc_arg);

    /* Missing titles fall back to the video id. */
    media_item_free_fields(&video);
    video.kind = ITEM_VIDEO;
    snprintf(video.id, sizeof(video.id), "titleVid01");
    assert(strcmp(player_video_title(&video), "titleVid01") == 0);
    assert(player_build_title_args(&video, &mpv_arg, &vlc_arg));
    assert(strcmp(mpv_arg, "--force-media-title=titleVid01") == 0);
    assert(strcmp(vlc_arg, "--meta-title=titleVid01") == 0);
    free(mpv_arg);
    free(vlc_arg);
    assert(player_video_title(NULL) == NULL);
    media_item_free_fields(&video);
}

static void test_non_english_lockup_and_badges(void) {
    const char *vi_browse =
        "{"
        "  \"header\": {\"pageHeaderRenderer\": {\"content\": {\"pageHeaderViewModel\": {\"title\": {\"dynamicTextViewModel\": {\"text\": {\"content\": \"Kenh Viet\"}}}}}}},"
        "  \"contents\": {\"twoColumnBrowseResultsRenderer\": {\"tabs\": [{\"tabRenderer\": {\"selected\": true, \"content\": {"
        "    \"richGridRenderer\": {\"contents\": ["
        "      {\"richItemRenderer\": {\"content\": {\"lockupViewModel\": {"
        "        \"contentId\": \"viMem01\","
        "        \"contentType\": \"LOCKUP_CONTENT_TYPE_VIDEO\","
        "        \"metadata\": {\"lockupMetadataViewModel\": {"
        "          \"title\": {\"content\": \"Video Hoi Vien\"},"
        "          \"badges\": [{\"badgeViewModel\": {\"badgeText\": \"D\\u00e0nh ri\\u00eang cho h\\u1ed9i vi\\u00ean\"}}],"
        "          \"metadata\": {\"contentMetadataViewModel\": {\"metadataRows\": ["
        "            {\"metadataParts\": ["
        "              {\"text\": {\"content\": \"12 N l\\u01b0\\u1ee3t xem\"}},"
        "              {\"text\": {\"content\": \"3 ng\\u00e0y tr\\u01b0\\u1edbc\"}}"
        "            ]}"
        "          ]}}"
        "        }}"
        "      }}}},"
        "      {\"richItemRenderer\": {\"content\": {\"lockupViewModel\": {"
        "        \"contentId\": \"viLive02\","
        "        \"contentType\": \"LOCKUP_CONTENT_TYPE_VIDEO\","
        "        \"metadata\": {\"lockupMetadataViewModel\": {"
        "          \"title\": {\"content\": \"Phat Truc Tiep\"},"
        "          \"badges\": [{\"badgeViewModel\": {\"badgeText\": \"TR\\u1ef0C TI\\u1ebeP\"}}],"
        "          \"metadata\": {\"contentMetadataViewModel\": {\"metadataRows\": ["
        "            {\"metadataParts\": ["
        "              {\"text\": {\"content\": \"1,5 N ng\\u01b0\\u1eddi \\u0111ang xem\"}}"
        "            ]}"
        "          ]}}"
        "        }}"
        "      }}}}"
        "    ]}"
        "  }}}]}}"
        "}";

    MediaList ml;
    media_list_init(&ml);
    char err[128] = {0};
    assert(innertube_parse_browse_json(vi_browse, strlen(vi_browse), &ml, err, sizeof(err)));
    assert(ml.count == 2);

    assert(strcmp(ml.items[0].id, "viMem01") == 0);
    assert(ml.items[0].author == NULL);
    assert(ml.items[0].view_count_text &&
           strcmp(ml.items[0].view_count_text, "12 N l\xC6\xB0\xE1\xBB\xA3t xem") == 0);
    assert(ml.items[0].published_text &&
           strcmp(ml.items[0].published_text, "3 ng\xC3\xA0y tr\xC6\xB0\xE1\xBB\x9B" "c") == 0);
    assert(ml.items[0].is_members_only == true);

    assert(strcmp(ml.items[1].id, "viLive02") == 0);
    assert(ml.items[1].author == NULL);
    assert(ml.items[1].is_live == true);

    media_list_free(&ml);
}

static void write_u16le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

static void write_u32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)(v >> 24);
}

static void test_pe_subsystem_and_runtime_dep_checks(void) {
    uint8_t pe[160];
    memset(pe, 0, sizeof(pe));
    pe[0] = 'M';
    pe[1] = 'Z';
    write_u32le(pe + 0x3C, 64u);
    pe[64] = 'P';
    pe[65] = 'E';
    pe[66] = 0;
    pe[67] = 0;

    /* PE32+ GUI (Subsystem = 2) -> true; CUI (Subsystem = 3) -> false */
    write_u16le(pe + 64u + 24u, 0x020Bu);
    write_u16le(pe + 64u + 24u + 68u, 2u);
    assert(tt_pe_is_gui_subsystem(pe, sizeof(pe)));

    write_u16le(pe + 64u + 24u + 68u, 3u);
    assert(!tt_pe_is_gui_subsystem(pe, sizeof(pe)));

    /* PE32 GUI -> true */
    write_u16le(pe + 64u + 24u, 0x010Bu);
    write_u16le(pe + 64u + 24u + 68u, 2u);
    assert(tt_pe_is_gui_subsystem(pe, sizeof(pe)));

    /* Truncated / corrupt headers -> false */
    assert(!tt_pe_is_gui_subsystem(pe, 150u));
    assert(!tt_pe_is_gui_subsystem(NULL, sizeof(pe)));
    pe[64] = 'X';
    assert(!tt_pe_is_gui_subsystem(pe, sizeof(pe)));
    pe[64] = 'P';
    pe[0] = 'X';
    assert(!tt_pe_is_gui_subsystem(pe, sizeof(pe)));

    /* Runtime dependency checks */
    TuiTubeConfig cfg;
    config_init_defaults(&cfg);

    bool has_player = true;
    bool has_ytdlp = false;
    free(cfg.player_path);
    cfg.player_path = tt_strdup("tuitube_definitely_missing_player_99999");
    player_check_deps(&cfg, &has_player, &has_ytdlp);
    assert(!has_player);

    free(cfg.player_path);
#ifdef _WIN32
    tt_win32_refresh_path();
    char *cmd_exe = tt_win32_resolve_exe("cmd");
    assert(cmd_exe != NULL && tt_file_exists(cmd_exe));
    free(cmd_exe);
    cfg.player_path = tt_strdup("where");
#else
    cfg.player_path = tt_strdup("true");
#endif
    has_player = false;
    player_check_deps(&cfg, &has_player, NULL);
    assert(has_player);

    config_free(&cfg);
}

static void test_ytdlp_path_resolution_and_mpv_opts(void) {
    char tmpdir[PATH_MAX];
    test_make_temp_dir("tuitube_test_ytdlp", tmpdir, sizeof(tmpdir));

    char subdir[PATH_MAX + 32];
    snprintf(subdir, sizeof(subdir), "%s/sub", tmpdir);
    assert(tt_mkdir_p(subdir, 0755));

    char missing_path[PATH_MAX + 64];
    snprintf(missing_path, sizeof(missing_path), "%s/definitely_missing_ytdlp_99999", tmpdir);

    /* 1. tt_dir_exists() checks */
    assert(tt_dir_exists(tmpdir));
    assert(tt_dir_exists(subdir));
    assert(!tt_dir_exists(missing_path));

    char dummy_file[PATH_MAX + 64];
    snprintf(dummy_file, sizeof(dummy_file), "%s/regular.txt", tmpdir);
    assert(tt_write_file_atomic(dummy_file, "hello", 5));
    assert(tt_file_exists(dummy_file));
    assert(!tt_dir_exists(dummy_file));
    test_unlink_file(dummy_file);

    /* 2. Config JSON parsing & trimming of ytdlp_path */
    char cfg_file[PATH_MAX + 32];
    snprintf(cfg_file, sizeof(cfg_file), "%s/tuitube.json", tmpdir);
    const char *json_cfg = "{ \"ytdlp_path\": \"  \\\"/tmp/custom-ytdlp\\\"  \" }\n";
    assert(tt_write_file_atomic(cfg_file, json_cfg, strlen(json_cfg)));
    TuiTubeConfig loaded;
    assert(config_load(&loaded, tmpdir));
    assert(loaded.has_ytdlp_path);
    assert(loaded.ytdlp_path && strcmp(loaded.ytdlp_path, "/tmp/custom-ytdlp") == 0);
    config_free(&loaded);

    /* 2b. Override config file (e.g., mpv/script-opts/tuitube.json) & relative asset resolution */
    char override_cfg[PATH_MAX + 64];
    snprintf(override_cfg, sizeof(override_cfg), "%s/tuitube.json", subdir);
    char override_theme[PATH_MAX + 64];
    snprintf(override_theme, sizeof(override_theme), "%s/mpv_theme.json", subdir);
    const char *ov_json = "{ \"language\": \"ja\", \"theme_path\": \"mpv_theme.json\" }\n";
    assert(tt_write_file_atomic(override_cfg, ov_json, strlen(ov_json)));
    assert(tt_write_file_atomic(override_theme, "{}\n", 3));
    assert(config_load_from(&loaded, tmpdir, override_cfg));
    assert(strcmp(loaded.config_dir, tmpdir) == 0);
    char *absolute_subdir = tt_absolute_path(subdir);
    assert(absolute_subdir && strcmp(loaded.config_file_dir, absolute_subdir) == 0);
    free(absolute_subdir);
    assert(strcmp(loaded.resolved_hl, "ja") == 0);
    char *resolved_asset = config_resolve_asset_path(&loaded, "mpv_theme.json");
    assert(resolved_asset != NULL && test_same_file_path(resolved_asset, override_theme));
    free(resolved_asset);
    config_free(&loaded);
    test_unlink_file(override_theme);
    test_unlink_file(override_cfg);
    test_unlink_file(cfg_file);

    TuiTubeConfig cfg;
    config_init_defaults(&cfg);
    snprintf(cfg.config_dir, sizeof(cfg.config_dir), "%s", tmpdir);

    /* 3. Auto <config_dir> discovery (ytdlp_path: "") */
    char cfg_bin[PATH_MAX + 64];
#ifdef _WIN32
    snprintf(cfg_bin, sizeof(cfg_bin), "%s/yt-dlp.exe", tmpdir);
    assert(tt_write_file_atomic(cfg_bin, "MZ", 2));
#else
    snprintf(cfg_bin, sizeof(cfg_bin), "%s/yt-dlp", tmpdir);
    assert(tt_write_file_atomic(cfg_bin, "#!/bin/sh\nexit 0\n", 17));
    assert(chmod(cfg_bin, 0755) == 0);
#endif

    bool needs_opt = false;
    char *resolved = player_resolve_ytdlp_path(&cfg, &needs_opt);
    assert(resolved != NULL);
    assert(needs_opt);
    assert(test_same_file_path(resolved, cfg_bin));

    bool has_ytdlp = false;
    player_check_deps(&cfg, NULL, &has_ytdlp);
    assert(has_ytdlp);

    char opt[PATH_MAX + 64];
    assert(player_build_mpv_ytdl_script_opt(&cfg, opt, sizeof(opt)));
    char expected_opt[PATH_MAX + 128];
    snprintf(expected_opt, sizeof(expected_opt), "ytdl_hook-ytdl_path=%s", resolved);
    assert(strcmp(opt, expected_opt) == 0);
    free(resolved);
    test_unlink_file(cfg_bin);

    /* 4. Explicit ytdlp_path file (with whitespace) & directory expansion */
    char sub_custom[PATH_MAX + 64];
#ifdef _WIN32
    snprintf(sub_custom, sizeof(sub_custom), "%s/my-ytdlp.exe", subdir);
    assert(tt_write_file_atomic(sub_custom, "MZ", 2));
#else
    snprintf(sub_custom, sizeof(sub_custom), "%s/my-ytdlp", subdir);
    assert(tt_write_file_atomic(sub_custom, "#!/bin/sh\nexit 0\n", 17));
    assert(chmod(sub_custom, 0755) == 0);
#endif
    free(cfg.ytdlp_path);
    cfg.ytdlp_path = tt_asprintf("  %s  ", sub_custom);
    needs_opt = false;
    resolved = player_resolve_ytdlp_path(&cfg, &needs_opt);
    assert(resolved != NULL && needs_opt);
    assert(test_same_file_path(resolved, sub_custom));
    assert(player_build_mpv_ytdl_script_opt(&cfg, opt, sizeof(opt)));
    snprintf(expected_opt, sizeof(expected_opt), "ytdl_hook-ytdl_path=%s", resolved);
    assert(strcmp(opt, expected_opt) == 0);
    free(resolved);

    char sub_std[PATH_MAX + 64];
#ifdef _WIN32
    snprintf(sub_std, sizeof(sub_std), "%s/yt-dlp.exe", subdir);
    assert(tt_write_file_atomic(sub_std, "MZ", 2));
#else
    snprintf(sub_std, sizeof(sub_std), "%s/yt-dlp", subdir);
    assert(tt_write_file_atomic(sub_std, "#!/bin/sh\nexit 0\n", 17));
    assert(chmod(sub_std, 0755) == 0);
#endif
    free(cfg.ytdlp_path);
    cfg.ytdlp_path = tt_strdup(subdir);
    needs_opt = false;
    resolved = player_resolve_ytdlp_path(&cfg, &needs_opt);
    assert(resolved != NULL && needs_opt);
    assert(test_same_file_path(resolved, sub_std));
    free(resolved);

    /* 5. Relative ytdlp_path under <config_dir> */
    free(cfg.ytdlp_path);
#ifdef _WIN32
    cfg.ytdlp_path = tt_strdup("sub/my-ytdlp.exe");
#else
    cfg.ytdlp_path = tt_strdup("sub/my-ytdlp");
#endif
    needs_opt = false;
    resolved = player_resolve_ytdlp_path(&cfg, &needs_opt);
    assert(resolved != NULL && needs_opt);
    assert(test_same_file_path(resolved, sub_custom));
    free(resolved);

    test_unlink_file(sub_custom);
    test_unlink_file(sub_std);

    /* 6. Missing explicit ytdlp_path (strict no-fallback) */
    MediaItem vid = {0};
    vid.kind = ITEM_VIDEO;
    snprintf(vid.id, sizeof(vid.id), "dQw4w9WgXcQ");
    vid.title = tt_strdup("Test Video");

    free(cfg.ytdlp_path);
    cfg.ytdlp_path = tt_strdup(missing_path);
    assert(player_resolve_ytdlp_path(&cfg, NULL) == NULL);
    has_ytdlp = true;
    player_check_deps(&cfg, NULL, &has_ytdlp);
    assert(!has_ytdlp);

    char err[256] = {0};
    assert(!player_download_start(&cfg, &vid, NULL, 0, NULL, err, sizeof(err)));
    assert(strstr(err, "ytdlp_path") != NULL);

#ifndef _WIN32
    /* 7. POSIX non-executable ytdlp_path */
    char nonexec[PATH_MAX + 64];
    snprintf(nonexec, sizeof(nonexec), "%s/nonexec_ytdlp", tmpdir);
    assert(tt_write_file_atomic(nonexec, "#!/bin/sh\nexit 0\n", 17));
    assert(chmod(nonexec, 0644) == 0);
    free(cfg.ytdlp_path);
    cfg.ytdlp_path = tt_strdup(nonexec);
    assert(player_resolve_ytdlp_path(&cfg, NULL) == NULL);
    memset(err, 0, sizeof(err));
    assert(!player_download_start(&cfg, &vid, NULL, 0, NULL, err, sizeof(err)));
    assert(strstr(err, "not executable") != NULL);
    test_unlink_file(nonexec);
#endif

    /* 8. Delimiter / newline sanitization in player_build_mpv_ytdl_script_opt() */
    free(cfg.ytdlp_path);
    cfg.ytdlp_path = tt_strdup("bad\npath");
    assert(!player_build_mpv_ytdl_script_opt(&cfg, opt, sizeof(opt)));

    free(cfg.ytdlp_path);
#ifdef _WIN32
    cfg.ytdlp_path = tt_strdup("C:\\Tools\\a;b\\yt-dlp.exe");
#else
    cfg.ytdlp_path = tt_strdup("/tmp/a:b/yt-dlp");
#endif
    assert(!player_build_mpv_ytdl_script_opt(&cfg, opt, sizeof(opt)));

    /* 9. InnerTube ytdlp_path setter / getter */
    char it_buf[PATH_MAX];
    innertube_set_ytdlp_path("/custom/yt-dlp");
    innertube_get_ytdlp_path(it_buf, sizeof(it_buf));
    assert(strcmp(it_buf, "/custom/yt-dlp") == 0);

    innertube_set_ytdlp_path("bad\npath");
    innertube_get_ytdlp_path(it_buf, sizeof(it_buf));
    assert(strcmp(it_buf, "yt-dlp") == 0);

    innertube_set_ytdlp_path(NULL);
    innertube_get_ytdlp_path(it_buf, sizeof(it_buf));
    assert(strcmp(it_buf, "yt-dlp") == 0);

    media_item_free_fields(&vid);
    config_free(&cfg);
    test_rmdir(subdir);
    test_rmdir(tmpdir);
}

static void assert_settings_file(const char *path, const char *expected) {
    size_t len;
    char *raw = tt_read_file(path, &len);
    assert(raw && len == strlen(expected) && memcmp(raw, expected, len) == 0);
    free(raw);
}

static void test_settings_documents(void) {
    char dir[PATH_MAX], error[256];
    test_make_temp_dir("tuitube_settings", dir, sizeof(dir));
    char *path = tt_path_join(dir, "tuitube.json");
    const char *original =
        "{\r\n// \"scale\": 42\r\n \"sc\\u0061le\": /*before*/ 1.37,\r\n"
        " \"mpv_playback_osd\":false, \"mpv_auto_retry\":true,\r\n"
        " \"key_bindings\": [{\"key\": \"F8\", \"action\": \"copy_url\"}],\r\n"
        " \"nested\": {\"font_size\": [\"}\\\"\", /* ] */ 90,],},\r\n}\r\n";
    const char *expected =
        "{\r\n// \"scale\": 42\r\n \"sc\\u0061le\": /*before*/ 1.5,\r\n"
        " \"mpv_playback_osd\":false, \"mpv_auto_retry\":true,\r\n"
        " \"key_bindings\": [{\"key\": \"F8\", \"action\": \"copy_url\"}],\r\n"
        " \"nested\": {\"font_size\": [\"}\\\"\", /* ] */ 90,],}, \"font_size\": 20,\r\n}\r\n";
    assert(path && tt_write_file_atomic(path, original, strlen(original)));
    TuiTubeConfig cfg;
    assert(config_load(&cfg, dir) && cfg.scale == 1.37);
    assert(cfg.source_kind == CONFIG_SOURCE_EXPLICIT);
    assert(strcmp(cfg.source_path, cfg.save_path) == 0);
    cfg.scale = 1.5;
    cfg.font_size = 20;
    unsigned changed = (1u << SETTING_SCALE) | (1u << SETTING_FONT);
    ConfigSavePlan plan;
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)) && !plan.create);
    assert_settings_file(path, original);
    assert(config_save_settings(&cfg, changed, NULL, &plan, error, sizeof(error)) == CONFIG_SAVE_OK);
    assert_settings_file(path, expected);
    config_free(&cfg);
    assert(config_load(&cfg, dir) && cfg.scale == 1.5 && cfg.font_size == 20);
    assert(!cfg.mpv_playback_osd && cfg.mpv_auto_retry);
    cfg.scale = 2;
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    const char *duplicate = "{\"scale\":1.5,\"sc\\u0061le\":1.5,\"font_size\":20}";
    assert(tt_write_file_atomic(path, duplicate, strlen(duplicate)));
    assert(config_save_settings(&cfg, 1u << SETTING_SCALE, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_CONFIRM);
    assert(config_save_settings(&cfg, 1u << SETTING_SCALE, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_ERROR);
    assert(strstr(error, "duplicate"));
    assert_settings_file(path, duplicate);
    config_free(&cfg);

    const char *broken = "{ // missing brace";
    assert(tt_write_file_atomic(path, broken, strlen(broken)));
    assert(!config_load(&cfg, dir) && cfg.source_invalid);
    cfg.font_size = 19;
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    assert(config_save_settings(&cfg, 1u << SETTING_FONT, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_ERROR);
    assert_settings_file(path, broken);
    assert(tt_write_file_atomic(path, "{ /*empty*/ }", 13));
    assert(config_save_settings(&cfg, 1u << SETTING_FONT, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_CONFIRM);
    assert(config_save_settings(&cfg, 1u << SETTING_FONT, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_OK);
    assert_settings_file(path, "{\"font_size\": 19 /*empty*/ }");
    config_free(&cfg);
    char *lock = tt_asprintf("%s.lock", path);
    test_unlink_file(lock);
    free(lock);
    test_unlink_file(path);
#ifndef _WIN32
    if (geteuid() != 0) {
        assert(tt_write_file_atomic(path, "{}", 2) && chmod(path, 0000) == 0);
        assert(!config_load(&cfg, dir) && cfg.source_invalid);
        assert(cfg.source_kind == CONFIG_SOURCE_EXPLICIT);
        assert(config_settings_plan(&cfg, &plan, error, sizeof(error)) && !plan.create);
        cfg.font_size = 19;
        assert(config_save_settings(&cfg, 1u << SETTING_FONT, NULL, &plan, error, sizeof(error)) ==
               CONFIG_SAVE_ERROR);
        assert(strstr(error, path));
        assert(chmod(path, 0600) == 0);
        assert_settings_file(path, "{}");
        char *unreadable_lock = tt_asprintf("%s.lock", path);
        test_unlink_file(unreadable_lock);
        free(unreadable_lock);
        test_unlink_file(path);
        config_free(&cfg);
    }
#endif
    free(path);
    test_rmdir(dir);
}

static void test_settings_promoted_fields(void) {
    char dir[PATH_MAX], error[256];
    test_make_temp_dir("tuitube_promoted_settings", dir, sizeof(dir));
    char *path = tt_path_join(dir, "tuitube.json");
    const char *original = "{/*keep*/ \"show_extra_metadata\":false, \"extra\":{\"keep\":true}}";
    const char *expected = "{/*keep*/ \"show_extra_metadata\":true, \"extra\":{\"keep\":true}, "
                           "\"video_format\": \"1080p60\", \"sponsorblock\": \"manual\", "
                           "\"save_history\": false, \"infinite_scroll\": true, \"single_click_select\": true}";
    assert(path && tt_write_file_atomic(path, original, strlen(original)));
    TuiTubeConfig cfg;
    assert(config_load(&cfg, dir));
    assert(!cfg.has_video_format && cfg.save_history && cfg.sponsorblock == SPONSORBLOCK_AUTO);
    ConfigPendingSettings pending = {
        .video_format = "1080p60", .sponsorblock = SPONSORBLOCK_MANUAL, .save_history = false,
    };
    cfg.show_extra_metadata = cfg.infinite_scroll = cfg.single_click_select = true;
    unsigned changed = (1u << SETTING_FORMAT) | (1u << SETTING_SPONSOR) |
                       (1u << SETTING_HISTORY) | (1u << SETTING_INFINITE) |
                       (1u << SETTING_METADATA) | (1u << SETTING_SINGLE_CLICK);
    ConfigSavePlan plan;
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    assert(config_save_settings(&cfg, changed, &pending, &plan, error, sizeof(error)) == CONFIG_SAVE_OK);
    assert(cfg.has_video_format && !cfg.save_history && cfg.sponsorblock == SPONSORBLOCK_MANUAL);
    assert_settings_file(path, expected);
    config_free(&cfg);

    const char *formats[] = {"720p_avc", "720p_vp9", "1080p60_av1", ""};
    for (size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        assert(config_load(&cfg, dir));
        assert(cfg.show_extra_metadata && cfg.infinite_scroll && cfg.single_click_select);
        assert(!cfg.save_history && cfg.sponsorblock == SPONSORBLOCK_MANUAL);
        pending.video_format = formats[i];
        assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
        assert(config_save_settings(&cfg, 1u << SETTING_FORMAT, &pending, &plan,
                                    error, sizeof(error)) == CONFIG_SAVE_OK);
        config_free(&cfg);
        assert(config_load(&cfg, dir));
        assert(cfg.has_video_format == (formats[i][0] != '\0') &&
               strcmp(cfg.video_format, formats[i]) == 0);
        config_free(&cfg);
    }

    const char *external = "{\"video_format\":\"bv[vcodec^=avc1]/b\",\"save_history\":true}";
    assert(config_load(&cfg, dir) && !cfg.save_history);
    assert(tt_write_file_atomic(path, external, strlen(external)));
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    pending.video_format = "2160p60_av1";
    pending.sponsorblock = SPONSORBLOCK_OFF;
    assert(config_save_settings(&cfg, changed, &pending, &plan, error, sizeof(error)) == CONFIG_SAVE_ERROR);
    assert(!cfg.has_video_format && !cfg.save_history && cfg.sponsorblock == SPONSORBLOCK_MANUAL);
    assert_settings_file(path, external);
    config_free(&cfg);

    assert(config_load(&cfg, dir));
    cfg.infinite_scroll = true;
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    assert(config_save_settings(&cfg, 1u << SETTING_INFINITE, NULL, &plan,
                                error, sizeof(error)) == CONFIG_SAVE_OK);
    assert_settings_file(path, "{\"video_format\":\"bv[vcodec^=avc1]/b\",\"save_history\":true, "
                               "\"infinite_scroll\": true}");
    config_free(&cfg);
    char *lock = tt_asprintf("%s.lock", path);
    test_unlink_file(lock);
    free(lock);
    test_unlink_file(path);
    free(path);
    test_rmdir(dir);
}

static void test_settings_browsing_fields(void) {
    char dir[PATH_MAX], error[256];
    test_make_temp_dir("tuitube_browsing_settings", dir, sizeof(dir));
    char *path = tt_path_join(dir, "tuitube.json");
    char *lock = tt_asprintf("%s.lock", path);
    const unsigned fields = (1u<<SETTING_HIDE_SHORTS) | (1u<<SETTING_FEED_HIDE_SHORTS) |
        (1u<<SETTING_HIDE_MEMBERS_ONLY) | (1u<<SETTING_ORIGINAL_TITLES) | (1u<<SETTING_ALLOW_HDR) |
        (1u<<SETTING_REUSE_PLAYER) | (1u<<SETTING_FEED_AGE) | (1u<<SETTING_FEED_LIMIT) | (1u<<SETTING_FEED_RSS);
    const char *preserved="/*keep*/\"allow_hdr\": true, \"feed_use_rss\" :false, \"video_format\":\"bv/b\"";
    char document[256];snprintf(document,sizeof(document),"{%s}",preserved);
    assert(tt_write_file_atomic(path,document,strlen(document)));
    TuiTubeConfig feedback;assert(config_load(&feedback,dir));
    assert(feedback.mpv_playback_osd && feedback.mpv_auto_retry);
    for(int i=0;i<4;i++) {
        ConfigPendingSettings prefs={.mpv_playback_osd=i>=2,.mpv_auto_retry=i==0 || i==3};
        unsigned mask=1u<<(i%2 ? SETTING_AUTO_RETRY : SETTING_PLAYBACK_OSD);
        ConfigSavePlan save;
        TuiTubeConfig previous;assert(config_load(&previous,dir));
        assert(config_settings_plan(&feedback,&save,error,sizeof(error)));
        assert(config_save_settings(&feedback,mask,&prefs,&save,error,sizeof(error))==CONFIG_SAVE_OK);
        assert(config_settings_plan(&previous,&save,error,sizeof(error)));
        assert(config_save_settings(&previous,mask,&prefs,&save,error,sizeof(error))==CONFIG_SAVE_ERROR);
        config_free(&previous);config_free(&feedback);assert(config_load(&feedback,dir));
        assert(feedback.mpv_playback_osd==prefs.mpv_playback_osd && feedback.mpv_auto_retry==prefs.mpv_auto_retry);
        size_t bytes;char *text=tt_read_file(path,&bytes);assert(text && strstr(text,preserved));free(text);
    }
    config_free(&feedback);
    const char *raw = "{/*keep*/\"nested\":{\"a\":[1,]},\"video_format\":\"bv/b\",\"max_feed_age\":\"36 hours\"}";
    assert(tt_write_file_atomic(path, raw, strlen(raw)));
    TuiTubeConfig cfg;
    assert(config_load_from(&cfg, dir, path));
    ConfigPendingSettings p = {.hide_shorts=true, .feed_hide_shorts=true,
        .hide_members_only=false, .original_titles=false, .allow_hdr=true,
        .reuse_player=false, .max_feed_age="2 weeks", .max_feed_videos_per_channel=100};
    ConfigSavePlan plan;
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    char *old_age = cfg.max_feed_age, *old_format = cfg.video_format;
    const char *invalid_ages[] = {NULL, "", "nonsense", "0 days"};
    for (size_t i=0; i<sizeof(invalid_ages)/sizeof(*invalid_ages); i++) {
        p.max_feed_age=invalid_ages[i];
        assert(config_save_settings(&cfg, fields, &p, &plan, error, sizeof(error))==CONFIG_SAVE_ERROR);
        assert(cfg.max_feed_age==old_age && cfg.video_format==old_format && !cfg.hide_shorts && cfg.feed_use_rss);
        assert_settings_file(path, raw);
    }
    p.max_feed_age="2 weeks";
    int invalid_limits[]={0,101,999};
    for (size_t i=0;i<sizeof(invalid_limits)/sizeof(*invalid_limits);i++) {
        p.max_feed_videos_per_channel=invalid_limits[i];
        assert(config_save_settings(&cfg, fields, &p, &plan, error, sizeof(error))==CONFIG_SAVE_ERROR);
        assert_settings_file(path, raw);
    }
    p.max_feed_videos_per_channel=100;
    assert(config_save_settings(&cfg, fields, &p, &plan, error, sizeof(error))==CONFIG_SAVE_OK);
    assert(cfg.hide_shorts && cfg.feed_hide_shorts && !cfg.hide_members_only && !cfg.original_titles);
    assert(cfg.allow_hdr && !cfg.reuse_player && cfg.max_feed_videos_per_channel==100);
    assert(!cfg.feed_use_rss);
    int64_t seconds;assert(tt_parse_age_seconds("2 weeks", &seconds));
    assert(!strcmp(cfg.max_feed_age,"2 weeks") && cfg.max_feed_age_sec==seconds);
    size_t len;char *saved=tt_read_file(path,&len);
    assert(saved && strstr(saved,"/*keep*/\"nested\":{\"a\":[1,]},\"video_format\":\"bv/b\""));free(saved);
    config_free(&cfg);assert(config_load(&cfg,dir));
    assert(cfg.hide_shorts && cfg.feed_hide_shorts && !cfg.hide_members_only && !cfg.original_titles);
    assert(cfg.allow_hdr && !cfg.reuse_player && cfg.max_feed_age_sec==seconds);
    p=(ConfigPendingSettings){.hide_members_only=true,.original_titles=true,.reuse_player=true,
        .max_feed_age="1 day",.max_feed_videos_per_channel=1,.feed_use_rss=true};
    assert(config_settings_plan(&cfg,&plan,error,sizeof(error)));
    assert(config_save_settings(&cfg,fields,&p,&plan,error,sizeof(error))==CONFIG_SAVE_OK);
    config_free(&cfg);assert(config_load(&cfg,dir));
    assert(!cfg.hide_shorts && !cfg.feed_hide_shorts && cfg.hide_members_only && cfg.original_titles);
    assert(!cfg.allow_hdr && cfg.reuse_player && cfg.max_feed_videos_per_channel==1);
    assert(cfg.feed_use_rss);
    config_free(&cfg);

    assert(tt_write_file_atomic(path,"{}",2));assert(config_load(&cfg,dir));
    p.hide_shorts=true;assert(config_settings_plan(&cfg,&plan,error,sizeof(error)));
    assert(config_save_settings(&cfg,1u<<SETTING_HIDE_SHORTS,&p,&plan,error,sizeof(error))==CONFIG_SAVE_OK);
    assert_settings_file(path,"{\"hide_shorts\": true}");
    TuiTubeConfig stale;assert(config_load(&stale,dir));
    p.hide_shorts=false;assert(config_settings_plan(&cfg,&plan,error,sizeof(error)));
    assert(config_save_settings(&cfg,1u<<SETTING_HIDE_SHORTS,&p,&plan,error,sizeof(error))==CONFIG_SAVE_OK);
    assert(config_settings_plan(&stale,&plan,error,sizeof(error)));
    p.video_format="720p";p.max_feed_age="1 week";
    old_age=stale.max_feed_age;old_format=stale.video_format;
    assert(config_save_settings(&stale,fields|(1u<<SETTING_FORMAT),&p,&plan,error,sizeof(error))==CONFIG_SAVE_ERROR);
    assert(stale.max_feed_age==old_age && stale.video_format==old_format && stale.hide_shorts);
    config_free(&cfg);config_free(&stale);

    assert(tt_write_file_atomic(path,raw,strlen(raw)));assert(config_load(&cfg,dir));
    assert(config_settings_plan(&cfg,&plan,error,sizeof(error)));
    const char *external="{/*keep*/\"nested\":{\"a\":[1,]},\"video_format\":\"bv/b\",\"max_feed_age\":\"36 hours\",\"external\":7}";
    assert(tt_write_file_atomic(path,external,strlen(external)));
    cfg.font_size=20;
    assert(config_save_settings(&cfg,1u<<SETTING_FONT,NULL,&plan,error,sizeof(error))==CONFIG_SAVE_CONFIRM);
    assert(config_save_settings(&cfg,1u<<SETTING_FONT,NULL,&plan,error,sizeof(error))==CONFIG_SAVE_OK);
    saved=tt_read_file(path,&len);assert(saved && strstr(saved,"\"external\":7") && strstr(saved,"\"max_feed_age\":\"36 hours\"") && strstr(saved,"\"video_format\":\"bv/b\""));free(saved);
    config_free(&cfg);
    const char *rss_inputs[]={"{\"feed_use_rss\":true,\"feed_use_rss\":false}","{\"feed_use_rss\":true}"};
    for(size_t i=0;i<2;i++) {
        assert(tt_write_file_atomic(path,rss_inputs[i],strlen(rss_inputs[i])) && config_load(&cfg,dir));
        if(i) assert(tt_write_file_atomic(path,"{\"feed_use_rss\":false}",strlen("{\"feed_use_rss\":false}")));
        assert(config_settings_plan(&cfg,&plan,error,sizeof(error)));
        p.feed_use_rss=false;
        assert(config_save_settings(&cfg,1u<<SETTING_FEED_RSS,&p,&plan,error,sizeof(error))==CONFIG_SAVE_ERROR);
        assert(cfg.feed_use_rss);
        config_free(&cfg);
    }
    test_unlink_file(lock);test_unlink_file(path);free(lock);free(path);test_rmdir(dir);
}

static void test_settings_member_aliases(void) {
    char dir[PATH_MAX],error[256];test_make_temp_dir("tuitube_alias_settings",dir,sizeof(dir));
    char *path=tt_path_join(dir,"tuitube.json"),*lock=tt_asprintf("%s.lock",path);
    const char *inputs[]={"{\"hide_members_only\":true}","{\"hide_member_videos\":true}",
        "{\"hide_members_only\":true,\"hide_member_videos\":false}","{}",
        "{\"hide_member_videos\":true,\"hide_member_vide\\u006fs\":true}",
        "{\"hide_members_only\":true,\"hide_members_onl\\u0079\":true}"};
    const char *outputs[]={"{\"hide_members_only\":false}","{\"hide_member_videos\":false}",
        "{\"hide_members_only\":false,\"hide_member_videos\":false}","{\"hide_members_only\": false}"};
    for(size_t i=0;i<sizeof(inputs)/sizeof(*inputs);i++) {
        assert(tt_write_file_atomic(path,inputs[i],strlen(inputs[i])));
        TuiTubeConfig cfg;assert(config_load(&cfg,dir));assert(cfg.hide_members_only);
        ConfigPendingSettings p={.hide_members_only=false};ConfigSavePlan plan;
        assert(config_settings_plan(&cfg,&plan,error,sizeof(error)));
        assert(config_save_settings(&cfg,1u<<SETTING_HIDE_MEMBERS_ONLY,&p,&plan,error,sizeof(error))==
            (i<4?CONFIG_SAVE_OK:CONFIG_SAVE_ERROR));
        assert_settings_file(path,i<4?outputs[i]:inputs[i]);
        config_free(&cfg);
    }
    /* Add/remove/change either decoded spelling while the preview is open. */
    for(size_t from=0;from<4;from++)for(size_t to=0;to<4;to++) {
        if(from==to)continue;
        assert(tt_write_file_atomic(path,inputs[from],strlen(inputs[from])));
        TuiTubeConfig cfg;assert(config_load(&cfg,dir));
        assert(tt_write_file_atomic(path,inputs[to],strlen(inputs[to])));
        ConfigSavePlan plan;assert(config_settings_plan(&cfg,&plan,error,sizeof(error)));
        ConfigPendingSettings p={.hide_members_only=false};
        assert(config_save_settings(&cfg,1u<<SETTING_HIDE_MEMBERS_ONLY,&p,&plan,error,sizeof(error))==CONFIG_SAVE_ERROR);
        assert(cfg.hide_members_only);assert_settings_file(path,inputs[to]);
        cfg.font_size=21;
        assert(config_save_settings(&cfg,1u<<SETTING_FONT,NULL,&plan,error,sizeof(error))==CONFIG_SAVE_OK);
        config_free(&cfg);
    }
    const char *changed_values[]={"{\"hide_members_only\":false}","{\"hide_member_videos\":false}",
        "{\"hide_members_only\":true,\"hide_member_videos\":true}"};
    for(size_t i=0;i<3;i++) {
        assert(tt_write_file_atomic(path,inputs[i],strlen(inputs[i])));
        TuiTubeConfig cfg;assert(config_load(&cfg,dir));
        assert(tt_write_file_atomic(path,changed_values[i],strlen(changed_values[i])));
        ConfigSavePlan plan;assert(config_settings_plan(&cfg,&plan,error,sizeof(error)));
        ConfigPendingSettings p={.hide_members_only=false};
        assert(config_save_settings(&cfg,1u<<SETTING_HIDE_MEMBERS_ONLY,&p,&plan,error,sizeof(error))==CONFIG_SAVE_ERROR);
        assert(cfg.hide_members_only);assert_settings_file(path,changed_values[i]);config_free(&cfg);
    }
    test_unlink_file(lock);test_unlink_file(path);free(lock);free(path);test_rmdir(dir);
}

static void test_settings_mocha_persistence(void) {
    char dir[PATH_MAX], error[256];
    test_make_temp_dir("tuitube_settings_mocha", dir, sizeof(dir));
    char *path = tt_path_join(dir, "tuitube.json");
    char *lock = tt_asprintf("%s.lock", path);
    const char *original = "{/* keep spacing */ \"theme\": \"catppuccin-mocha\", \"extra\": [1, 2]}\n";
    const char *light = "{/* keep spacing */ \"theme\": \"light\", \"extra\": [1, 2]}\n";
    assert(path && lock && tt_write_file_atomic(path, original, strlen(original)));
    TuiTubeConfig cfg;
    assert(config_load(&cfg, dir));
    Theme mocha; theme_init_builtin(&mocha, "catppuccin-mocha");
    assert(strcmp(cfg.theme_name, "catppuccin-mocha") == 0);
    assert(memcmp(&cfg.theme, &mocha, sizeof(mocha)) == 0);
    assert(config_apply_theme(&cfg, "CaTpPuCcIn-MoChA"));
    assert(strcmp(cfg.theme_name, "CaTpPuCcIn-MoChA") == 0);
    char *name = cfg.theme_name;
    const char *unknown[] = {"unknown", "mocha", "catppuccin", "Catppuccin Mocha"};
    for (size_t i = 0; i < sizeof(unknown) / sizeof(unknown[0]); i++) {
        assert(!config_apply_theme(&cfg, unknown[i]));
        assert(cfg.theme_name == name && memcmp(&cfg.theme, &mocha, sizeof(mocha)) == 0);
    }
    assert(config_apply_theme(&cfg, "light"));
    ConfigSavePlan plan;
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    assert(config_save_settings(&cfg, 1u << SETTING_THEME, NULL, &plan, error, sizeof(error)) == CONFIG_SAVE_OK);
    assert_settings_file(path, light);
    assert(config_apply_theme(&cfg, "catppuccin-mocha"));
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    assert(config_save_settings(&cfg, 1u << SETTING_THEME, NULL, &plan, error, sizeof(error)) == CONFIG_SAVE_OK);
    assert_settings_file(path, original);
    config_free(&cfg);
    assert(config_load(&cfg, dir));
    assert(strcmp(cfg.theme_name, "catppuccin-mocha") == 0);
    assert(memcmp(&cfg.theme, &mocha, sizeof(mocha)) == 0);
    config_free(&cfg);
    test_unlink_file(lock); test_unlink_file(path);
    free(lock); free(path); test_rmdir(dir);
}

static void test_settings_custom_theme_is_read_only(void) {
    char dir[PATH_MAX], error[256];
    test_make_temp_dir("tuitube_settings_custom", dir, sizeof(dir));
    char *path = tt_path_join(dir, "tuitube.json");
    char *lock = tt_asprintf("%s.lock", path);
    const char *original =
        "{/* manual theme */\"theme\":\"CuStOm\",\"theme_path\":\"missing-theme.json\",\"font_size\":16}";
    assert(path && lock && tt_write_file_atomic(path, original, strlen(original)));
    TuiTubeConfig cfg;
    assert(config_load(&cfg, dir));
    assert(strcmp(cfg.theme_name, "CuStOm") == 0 && config_settings_theme_locked(&cfg));
    Theme dark;
    theme_init_builtin(&dark, "dark");
    assert(cfg.theme.base.bg.r == dark.base.bg.r && cfg.theme.base.bg.g == dark.base.bg.g &&
           cfg.theme.base.bg.b == dark.base.bg.b && cfg.theme.base.bg.a == dark.base.bg.a);

    assert(config_apply_theme(&cfg, "light") && config_settings_theme_locked(&cfg));
    ConfigSavePlan plan;
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    assert(config_save_settings(&cfg, 1u << SETTING_THEME, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_ERROR);
    assert_settings_file(path, original);
    cfg.font_size = 20;
    assert(config_save_settings(&cfg, 1u << SETTING_FONT, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_OK);
    assert_settings_file(path,
        "{/* manual theme */\"theme\":\"CuStOm\",\"theme_path\":\"missing-theme.json\",\"font_size\":20}");
    config_free(&cfg);
    assert(config_load(&cfg, dir) && config_settings_theme_locked(&cfg) && cfg.font_size == 20);
    config_free(&cfg);
    test_unlink_file(lock);
    test_unlink_file(path);
    free(lock);
    free(path);
    test_rmdir(dir);
}

static void test_settings_destinations_and_conflicts(void) {
    char dir[PATH_MAX], elsewhere[PATH_MAX], error[256];
    test_make_temp_dir("tuitube_settings_state", dir, sizeof(dir));
    test_make_temp_dir("tuitube_settings_override", elsewhere, sizeof(elsewhere));
    char *user = tt_path_join(dir, "tuitube.json");
    char *override = tt_path_join(elsewhere, "tuitube.json");
    assert(user && override);
    TuiTubeConfig cfg, other;
    ConfigSavePlan plan, other_plan;
    assert(config_load(&cfg, dir) && cfg.source_kind == CONFIG_SOURCE_DEFAULTS);
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)) && plan.create);
    cfg.thumb_size = 90;
    assert(config_save_settings(&cfg, 1u << SETTING_THUMB, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_OK);
    assert_settings_file(user, "{\"thumb_size\": 90}");
    config_free(&cfg);

    const char *original = "{/* keep */\"scale\":1,\"font_size\":16}";
    assert(tt_write_file_atomic(override, original, strlen(original)));
    assert(config_load_from(&cfg, dir, override));
    assert(config_load_from(&other, dir, override));
    char *absolute_override = tt_absolute_path(override);
    assert(absolute_override && cfg.source_kind == CONFIG_SOURCE_OVERRIDE &&
           strcmp(cfg.save_path, absolute_override) == 0);
    free(absolute_override);
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    assert(config_settings_plan(&other, &other_plan, error, sizeof(error)));
    cfg.scale = 2;
    other.font_size = 18;
    assert(config_save_settings(&cfg, 1u << SETTING_SCALE, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_OK);
    assert(config_save_settings(&other, 1u << SETTING_FONT, NULL, &other_plan, error, sizeof(error)) ==
           CONFIG_SAVE_CONFIRM);
    other.scale = 3;
    assert(config_save_settings(&other, (1u << SETTING_SCALE) | (1u << SETTING_FONT),
                                NULL, &other_plan, error, sizeof(error)) == CONFIG_SAVE_ERROR);
    assert(strstr(error, "changed on disk"));
    assert(config_save_settings(&other, 1u << SETTING_FONT, NULL, &other_plan, error, sizeof(error)) ==
           CONFIG_SAVE_OK);
    assert_settings_file(override, "{/* keep */\"scale\":2.0,\"font_size\":18}");
    assert_settings_file(user, "{\"thumb_size\": 90}");
    config_free(&cfg);
    config_free(&other);

    test_unlink_file(user);
    assert(config_load_from(&cfg, dir, override));
    cfg.source_kind = CONFIG_SOURCE_FALLBACK;
    free(cfg.save_path);
    cfg.save_path = tt_strdup(user);
    cfg.dim_watched_videos = false;
    assert(config_settings_plan(&cfg, &plan, error, sizeof(error)) && plan.create);
    assert(config_save_settings(&cfg, 1u << SETTING_DIM, NULL, &plan, error, sizeof(error)) ==
           CONFIG_SAVE_OK);
    assert_settings_file(user, "{/* keep */\"scale\":2.0,\"font_size\":18, \"dim_watched_videos\": false}");
    assert_settings_file(override, "{/* keep */\"scale\":2.0,\"font_size\":18}");
    config_free(&cfg);
    char *lock = tt_asprintf("%s.lock", user);
    test_unlink_file(lock);
    free(lock);
    lock = tt_asprintf("%s.lock", override);
    test_unlink_file(lock);
    free(lock);
    test_unlink_file(user);
    test_unlink_file(override);
    free(user);
    free(override);
    test_rmdir(dir);
    test_rmdir(elsewhere);
}

#ifndef _WIN32
static void test_settings_coordinated_replacement(void) {
    char dir[PATH_MAX], error[256];
    test_make_temp_dir("tuitube_settings_race", dir, sizeof(dir));
    char *path = tt_path_join(dir, "tuitube.json");
    char *target = tt_path_join(dir, "private.json");
    char *lock_path = tt_asprintf("%s.lock", target);
    const char *original = "{\"scale\":1,\"font_size\":16}";
    assert(path && target && lock_path && tt_write_file_atomic(target, original, strlen(original)));
    assert(chmod(target, 0600) == 0 && symlink("private.json", path) == 0);

    TuiTubeConfig cfg;
    ConfigSavePlan plan;
    assert(config_load(&cfg, dir) && config_settings_plan(&cfg, &plan, error, sizeof(error)));
    TtFileLock *lock = tt_config_file_lock(path);
    assert(lock);
    pid_t fail = fork();
    assert(fail >= 0);
    if (fail == 0) {
        struct rlimit limit = {1, 1};
        assert(signal(SIGXFSZ, SIG_IGN) != SIG_ERR && setrlimit(RLIMIT_FSIZE, &limit) == 0);
        assert(!tt_replace_config_file(lock, plan.destination_id, original, strlen(original),
                                       "longer than one byte", 20));
        _exit(0);
    }
    int status;
    assert(waitpid(fail, &status, 0) == fail && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    tt_config_file_unlock(lock);
    assert_settings_file(path, original);

    for (int same = 0; same <= 1; same++) {
        int start[2];
        assert(pipe(start) == 0);
        pid_t children[2];
        for (int i = 0; i < 2; i++) {
            children[i] = fork();
            assert(children[i] >= 0);
            if (!children[i]) {
                close(start[1]);
                char token;
                assert(read(start[0], &token, 1) == 1);
                close(start[0]);
                cfg.scale = 1.5 + 0.5 * i;
                cfg.font_size = 19;
                unsigned changed = 1u << (same || i == 0 ? SETTING_SCALE : SETTING_FONT);
                ConfigSaveResult result = config_save_settings(&cfg, changed, NULL, &plan,
                                                               error, sizeof(error));
                if (result == CONFIG_SAVE_CONFIRM) {
                    result = config_save_settings(&cfg, changed, NULL, &plan, error, sizeof(error));
                }
                if (result == CONFIG_SAVE_OK) _exit(0);
                assert(same && result == CONFIG_SAVE_ERROR && strstr(error, "changed on disk"));
                _exit(1);
            }
        }
        close(start[0]);
        assert(write(start[1], "xx", 2) == 2);
        close(start[1]);
        int failures = 0;
        for (int i = 0; i < 2; i++) {
            assert(waitpid(children[i], &status, 0) == children[i] && WIFEXITED(status));
            failures += WEXITSTATUS(status);
        }
        assert(failures == same);
        struct stat st;
        assert(lstat(path, &st) == 0 && S_ISLNK(st.st_mode));
        assert(stat(target, &st) == 0 && (st.st_mode & 0777) == 0600);
        TuiTubeConfig saved;
        assert(config_load(&saved, dir));
        assert(saved.font_size == (same ? 16 : 19));
        assert(saved.scale == 1.5 || (same && saved.scale == 2.0));
        config_free(&saved);
        assert(tt_write_file_atomic(target, original, strlen(original)) && chmod(target, 0600) == 0);
        assert(config_settings_plan(&cfg, &plan, error, sizeof(error)));
    }

    config_free(&cfg);
    assert(unlink(path) == 0 && unlink(target) == 0 && unlink(lock_path) == 0);
    assert(rmdir(dir) == 0);
    free(path);
    free(target);
    free(lock_path);
}
#endif

int main(int argc, char **argv) {
#ifndef _WIN32
    if(argc==3 && !strcmp(argv[1],"--lookup-contract")) {test_lookup_profile(argv[2]);return 0;}
#else
    (void)argv;
#endif
    assert(argc==1);
    RUN_TEST(test_util_utf8_and_entities);
    RUN_TEST(test_search_params_encoding);
    RUN_TEST(test_url_parsing);
    RUN_TEST(test_innertube_search_browse_next_json);
    RUN_TEST(test_shared_video_renderer_fields);
    RUN_TEST(test_browse_alerts_and_ytdlp_title);
    RUN_TEST(test_channel_browse_shapes);
    RUN_TEST(test_rss_and_feed_filtering);
    RUN_TEST(test_asset_lookup_portable_contract);
#ifndef _WIN32
    RUN_TEST(test_config_lookup_precedence);
#endif
    RUN_TEST(test_binding_vocabulary);
    RUN_TEST(test_palette_and_age_contracts);
    RUN_TEST(test_config_defaults_and_wrong_types);
    RUN_TEST(test_config_numeric_boundaries);
    RUN_TEST(test_theme_channel_contract);
    RUN_TEST(test_config_theme_and_keybindings);
    RUN_TEST(test_settings_documents);
    RUN_TEST(test_settings_promoted_fields);
    RUN_TEST(test_settings_browsing_fields);
    RUN_TEST(test_settings_member_aliases);
    RUN_TEST(test_settings_mocha_persistence);
    RUN_TEST(test_settings_custom_theme_is_read_only);
    RUN_TEST(test_settings_destinations_and_conflicts);
#ifndef _WIN32
    RUN_TEST(test_settings_coordinated_replacement);
#endif
    RUN_TEST(test_player_format_mapping);
    RUN_TEST(test_player_utf8_validation);
    RUN_TEST(test_model_favlist_and_history_persistence);
    RUN_TEST(test_image_decoding);
    RUN_TEST(test_wcag_themes_and_default_dark);
    RUN_TEST(test_new_keybindings_and_formatting);
    RUN_TEST(test_starter_config);
    RUN_TEST(test_nav_stack_push_pop_and_eviction);
    RUN_TEST(test_memory_budgets);
    RUN_TEST(test_shorts_classification_and_filter);
    RUN_TEST(test_live_shelf_lockup_engagement_and_members_only);
    RUN_TEST(test_lockup_relative_publish_classification);
    RUN_TEST(test_http_pool_detail_gen_independence);
    RUN_TEST(test_drop_completed_thumbnails);
    RUN_TEST(test_config_members_only_and_download);
    RUN_TEST(test_wayland_shm_sizing_and_scaling);
    RUN_TEST(test_mpv_osd_dims_and_script_opts);
    RUN_TEST(test_mpv_key_mouse_and_unicode_parsing);
    RUN_TEST(test_config_explicit_format_and_slang_flags);
    RUN_TEST(test_thumb_cache_flush_ram_and_drop_jobs);
#ifdef _WIN32
    RUN_TEST(test_win32_executable_icons);
#endif
    RUN_TEST(test_win32_cmdline_quoting);
    RUN_TEST(test_windows_paths_and_script_opts);
    RUN_TEST(test_ttf_family_name_parser);
    RUN_TEST(test_mpv_overlay_section_close_win_and_bindings);
    RUN_TEST(test_player_launch_and_exe_resolution);
    RUN_TEST(test_player_reuse_helpers);
    RUN_TEST(test_player_reuse_command_and_config);
    RUN_TEST(test_sponsorblock_config);
    RUN_TEST(test_sponsorblock_segments);
    RUN_TEST(test_sponsorblock_bindings);
    RUN_TEST(test_sponsorblock_chapters);
    RUN_TEST(test_queue_versions);
    RUN_TEST(test_autoplay_target);
    RUN_TEST(test_mpv_auto_import_config);
    RUN_TEST(test_playback_feedback);
    RUN_TEST(test_autoplay_preference);
    RUN_TEST(test_player_playlist_playback_url);
    RUN_TEST(test_player_reuse_state_roundtrip);
#ifndef _WIN32
    RUN_TEST(test_player_reuse_owned_ipc);
    RUN_TEST(test_player_autoplay_observer);
#endif
    RUN_TEST(test_player_reuse_disabled_state_cleanup);
    RUN_TEST(test_player_reuse_vlc_no_state);
    RUN_TEST(test_player_launch_argv_has_no_ipc_when_disabled);
    RUN_TEST(test_locale_parsing_and_innertube_headers);
    RUN_TEST(test_original_titles);
    RUN_TEST(test_original_title_detail_merge);
    RUN_TEST(test_original_description_and_url_links);
    RUN_TEST(test_url_scan_long_token);
    RUN_TEST(test_original_opt_out_display_and_merge);
    RUN_TEST(test_background_title_patch_is_field_only);
    RUN_TEST(test_detail_merge_preserves_relative_publish_text);
    RUN_TEST(test_row_freshness_text_filtering);
    RUN_TEST(test_copy_description_gating_and_player_opt_out);
    RUN_TEST(test_player_title_selection_opt_out);
    RUN_TEST(test_desc_link_hit_translation_and_clipping);
    RUN_TEST(test_url_link_rect_geometry);
    RUN_TEST(test_history_remove);
    RUN_TEST(test_history_original_title_roundtrip);
    RUN_TEST(test_player_original_title_selection);
    RUN_TEST(test_non_english_lockup_and_badges);
    RUN_TEST(test_pe_subsystem_and_runtime_dep_checks);
    RUN_TEST(test_ytdlp_path_resolution_and_mpv_opts);

    printf("\nAll %d tests passed!\n", g_tests_run);
    return 0;
}
