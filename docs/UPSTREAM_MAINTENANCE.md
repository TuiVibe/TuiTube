# Upstream Maintenance Guide

Reproduce failures and inspect the actual response before changing parsers or
adding dependencies. Add sanitized offline payloads covering old and new shapes;
see [Contributing](../CONTRIBUTING.md#updating-youtube-parsers).

## Diagnosis

| Failure | Inspect |
| --- | --- |
| YouTube HTTP errors | `src/innertube.c`: `INNERTUBE_CLIENT_VER`, `add_innertube_context`, `INNERTUBE_HEADERS`. |
| Missing results or fields | Check `parse_*`, `innertube_parse_browse_json` and `innertube_parse_next_json` against the response. |
| Missing channel tabs or playlists | Inspect the selected `tabRenderer` or `expandableTabRenderer` and playlist rows in `lockupViewModel`. |
| Wrong search scope or filters | Check `innertube_encode_search_params` and the channel parameters in `innertube_browse_channel_view`. Only global search uses `search_ytdlp_fallback`. |
| Wrong channel order | For Popular and Oldest, `channel_sort_command` reads the selected Videos grid’s chip header in English. Fetch results in the configured locale. Report missing commands as errors. |
| Pagination stops early | Check `extract_continuation_token` and `parse_continuation_array` for legacy tokens and `continuationItemViewModel`. Keep the next token even if filters hide every row. |
| Wrong next page | Inspect append and reload commands in response actions, commands and endpoints. Ignore tokens from header replacements. |
| Localized originals | `innertube_resolve_original_title` and player metadata; failed best-effort lookups retain localized text. |
| Shorts classification | Explicit Shorts URLs / supported `SHORTS` markers; duration alone is insufficient. Unknown shapes stay visible. |
| Empty RSS Feed | `innertube_parse_rss_xml`, `innertube_fetch_feed`; `feed_use_rss: false` selects InnerTube. |
| Blank thumbnails | `src/image.c`: `image_resolve_thumb_url`, `image_decode_bytes`; inspect JPEG/PNG response bytes. |
| Playback/extraction | yt-dlp diagnostics, then `src/player.c`: `player_resolve_ytdlp_path`, `player_map_video_format`, `player_launch`. Updates cannot resolve every authentication restriction. |
| Wayland build/window/input | Makefile protocol XML paths and `src/wayland.c` bindings versus compositor protocol support. |

For binary selection and recovery, see
[Configuration](CONFIGURATION.md#exact-yt-dlp-lookup-order).

<a id="1-youtube-innertube-api-srcinnertubec"></a>
<a id="symptoms"></a>
<a id="where-to-fix"></a>
<a id="original-metadata-diagnostics"></a>
<a id="shorts-classification-limits"></a>
<a id="2-youtube-atom-rss-feed-srcinnertubec"></a>
<a id="3-thumbnails-srcimagec"></a>
<a id="4-yt-dlp--media-players-srcplayerc"></a>
<a id="5-wayland-protocols-makefile-srcwaylandc"></a>
<a id="symptoms-1"></a>
<a id="where-to-fix-1"></a>
<a id="symptoms-2"></a>
<a id="where-to-fix-2"></a>
<a id="symptoms-3"></a>
<a id="where-to-fix-3"></a>
<a id="symptoms-4"></a>
<a id="where-to-fix-4"></a>
