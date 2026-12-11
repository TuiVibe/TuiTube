# TuiTube Architecture

TuiTube is organized as a small set of decoupled C17 modules:

## Module Map

| Module | Responsibility |
| :--- | :--- |
| `src/tt_keysyms.h` | Cross-platform `xkb_keysym_t` and `XKB_KEY_*` constants (delegating to `<xkbcommon/...>` on POSIX and providing exact self-contained hex values on `_WIN32`). |
| `src/util.{h,c}` | Dynamic string buffer (`StrBuf`), UTF-8 codepoint boundary helpers, UTF-8/UTF-16 helpers (`_WIN32`), Base64/URL encoding, XML entity unescaping, ISO-8601 UTC & age parsers, XDG / `%APPDATA%` / portable path resolution, atomic file writes, Win32 argv quoting (`tt_win32_quote_arg`), OpenType/TrueType `name` family parser (`tt_ttf_read_family_name`), and cross-platform `tt_spawn_capture_stdout`. |
| `src/config.{h,c}` | `TuiTubeConfig`, built-in palettes (`yuuka`, `dark`, `light`, `catppuccin-mocha`), JSON config & custom theme loading (with comments & trailing commas), and XKB keybinding parser/matcher. |
| `src/model.{h,c}` | `MediaItem`, `MediaList`, `FavoriteList` (`favlist.json`), and the in-memory `HistoryList` and local search. |
| `src/history_store.{h,c}` | Transactional watch history (`history.sqlite3`), per-video updates, and one-time `history.json` import. |
| `src/http.{h,c}` | `libcurl` GET/POST wrappers and a 4-thread priority `HttpPool` (interactive API jobs take priority over `JOB_THUMBNAIL`) with generation-based cancellation and a non-blocking notification `pipe` (POSIX) or manual-reset `HANDLE` event (`_WIN32`). |
| `src/innertube.{h,c}` | YouTube InnerTube v1 (`search`, `browse`, `next`, `navigation/resolve_url`), protobuf+Base64 search filter encoding, dual legacy/`lockupViewModel` JSON parsers, `yt-dlp --flat-playlist` fallback via `tt_spawn_capture_stdout`, URL/handle detection, and Atom RSS feed parsing. |
| `src/image.{h,c}` | Safe `libjpeg` (`setjmp`) and `libpng` decoding to premultiplied `CAIRO_FORMAT_ARGB32`, disk thumbnail cache, and 256-entry / 32 MiB LRU `cairo_surface_t` cache. |
| `src/player.{h,c}` | `video_format` to `yt-dlp` selector mapping, non-blocking `mpv`/`vlc` launcher and `yt-dlp` downloader (`fork`+`execvp`+`SIGCHLD` on POSIX; `CreateProcessW`+`PeekNamedPipe`+`WaitForSingleObject` on `_WIN32`), default-on owned-mpv JSON IPC reuse with fresh-launch fallback, plus `wl-copy` / `CF_UNICODETEXT` clipboard fallback. |
| `src/wayland.{h,c}` | Wayland backend (`src/wayland.c`): globals, grow/shrink single-idle `wl_shm` Cairo surfaces, `wp_fractional_scale_v1`/`wp_viewporter`, `wl_surface.frame` VSync throttling, `xdg_toplevel` + SSD/CSD negotiation, `wl_seat` + `xkbcommon`, `text-input-v3` IME, `wl_data_device` clipboard, and `poll()` loop. |
| `src/win32.c` | Native Win32 `WaylandApp` backend: Per-Monitor-DPI-v2 `HWND`, dark titlebar, top-down BGRA `DIBSection` Cairo surface, `MsgWaitForMultipleObjects` loop, mouse/cursors/`WM_KEYDOWN`+`WM_CHAR` keyboard, IMM32 IME, and `CF_UNICODETEXT` clipboard. |
| `src/ui.{h,c}` | Cairo + PangoCairo renderer, Fontconfig (POSIX) / `AddFontResourceExW`+`tt_ttf_read_family_name` (`_WIN32`) custom TTF loader, search box, collapsible filter bar, resizable split pane, virtualized thumbnail list + scrollbar, video detail and description pane, and status bar. |
| `src/app.{h,c}` | Shared pure-C17 application controller (async search/browse/next/detail/resolve/feed/thumbnail dispatch, `NavStack` management, favorites/history persistence, download polling, and pluggable video playback hook). |
| `src/mpv_cplugin.h` | Self-contained ISC-compatible `libmpv` client ABI header (uses `<mpv/client.h>` when present, with exact C ABI fallback declarations and `MPV_CPLUGIN_DYNAMIC_SYM` `pfn_mpv_*` exports on `_WIN32`). |
| `src/mpv_plugin.c` | Native `mpv` C plugin (`mpv_open_cplugin`), `WaylandApp` host shim, `memfd` `@<fd>` (POSIX) / `VirtualAlloc` `&<uintptr_t>` (`_WIN32`) `CAIRO_FORMAT_ARGB32` `overlay-add` renderer, exclusive `define-section` input & on-demand `input-ime` bridge, and `loadfile` host playback. |
| `src/main.c` | Standalone entrypoint (`./tuitube` / `tuitube.exe`): CLI argument parsing (`--config-dir`, `--help`), parent console attach on `_WIN32` CLI output, signal setup (POSIX), window creation, and event loop delegating to `src/app.{h,c}`. |

## Concurrency Model

- **Main Thread:** Owns UI/window state (`WaylandApp` / `mpv` host loop), `UiState`, `ThumbCache`, `FavoriteList`, and `HistoryList`. Never blocks on network I/O.
- **Worker Threads (4):** Own thread-local `CURL *` handles, decode images into raw `ImageBuffer` structs (never touching Cairo surfaces off-thread), and push completed results to the mutex-guarded queue before signaling the event-loop `pipe` (POSIX) or `CreateEventW` handle (`_WIN32`).
- **Generation Counter:** Rapid searches or clicks increment `list_gen` / `detail_gen`, allowing stale responses to be dropped cleanly.

With the default-off `mpv_auto_import` setting, the plugin host thread samples a
stable playlist entry and allocated, full original `path` on `FILE_LOADED` and at
startup. It calls `app_host_file_loaded` synchronously; the controller copies the
video ID before returning and the plugin frees the mpv path. `START_FILE`,
`END_FILE` and queue overflow retire pending imports. Overflow also reconciles
the current loaded snapshot. No new polling timer is needed.

`JOB_HOST_VIDEO` reuses the direct-video `next` fetch and free callbacks but has an
independent import generation, alongside independent autoplay and SponsorBlock
jobs. Workers receive owned request data and never access the host or AppState.
The host thread checks the token and freshly sampled loaded entry before any
result side effects. History acceptance is independent of browsing; list and
detail generations protect newer navigation and selections. Bounded current and
last-seen entry identities deduplicate events, while playback records and a fixed
pending provenance slot suppress TuiTube-owned loads even if tracking allocation
fails. External imports do not create playback tracking or issue player commands.

## Retained memory and idle waits

Navigation snapshots retain at most 16 entries and 16 MiB combined. Accounting
includes the copied item-array capacity and all owned strings. Push validates
sizes and completes the copy before evicting oldest entries; allocation failure
or an oversized snapshot preserves the stack. Pop transfers ownership and removes
its bytes from the stack total.

The thumbnail RAM LRU counts Cairo image stride times height, with both a
256-entry and 32 MiB limit. Invalid or oversized replacements preserve existing
entries. Disk caching keeps its independent 64 MiB limit. Non-interlaced PNGs
use one transformed row plus final premultiplied pixels; Adam7 inputs retain a
full-frame fallback. Dropping thumbnails frees both queued arguments and completed
payloads under the pool lock; executing work remains worker-owned.

Standalone event loops use `TT_PLAYBACK_POLL_MS` while playback observers, child
tracking, or downloads need polling, otherwise wait indefinitely. Existing display,
keyboard-repeat, HTTP, and Windows message wake sources remain registered.
If a backend dispatches already-pending events before waiting, it returns to the
main loop to recompute activity and the timeout. This prevents input that starts
playback or a download from being followed by a stale indefinite wait.
`python3 tests/test_idle_wait.py` exercises both backend wait functions with
deterministic event-source stubs, without a compositor or Windows runtime.
Independent players keep their observers even after autoplay becomes dormant so
IPC closure removes their playback records. Removal and shutdown destroy observers,
free current/successor media, and reset SponsorBlock segments and interval pointers.
Autoplay transfers successor ownership when advancing; stale async results are
freed by the normal result callbacks. The mpv host loop remains separate.

Other bounded stores include 256 fixed original-title cache entries (ring eviction
and explicit reset), 500 history entries, eight download slots, fixed observer IPC
buffers, and the existing autoplay visited-ID/reuse-load limits. Download completion
consumption clears the slot and closes its pipe/process handles. SponsorBlock HTTP
responses remain capped at 1 MiB, with existing segment and chapter validation.

## Owned playback queues and UI snapshots

Each explicitly launched single-video session selects native queue mode only
for a recognized running mpv release >=0.42.0 and an acknowledged, identity-guarded
playlist title probe. Version detection is cached per connection. Detection/probe
has a 2500 ms deadline; older/unknown or title-incompatible players retain the
replacement autoplay state machine. Queue mode never switches to replacement
following a title failure: it stops extension and preserves retained entries.

Host and IPC snapshots include a bounded ordered list of positive entry IDs,
URLs and titles, separate from loaded/current identity and loop guards. Append,
title, remove and late-EOF advance use separate acknowledgements from SponsorBlock.
Title writes verify their target entry even if EOF changes the playing position;
transport mutations still require the expected current entry. During loading,
an unchanged owned queue keeps observation alive while Now playing stays clear.
The controller owns up to 41 MediaItem snapshots, retains the 40-forward-load and
reuse guards, requests only the tail's designated successor, and confirms loaded
ID plus URL before publishing history or current state. Replays preserve the
forward path. Foreign queue mutations relinquish control. Autoplay off cancels
work and removes only an owned unplayed tail, preserving played history. Extension
suppression after a title failure does not suppress that cleanup. Removal waits
for outstanding mutations, verifies entry identity, and records attempted tails
to avoid repeated failed commands. Terminal/empty successor requests and extension
failures restore the saved keep-open value after owned mutations settle; retained
queues remain observable and navigable.

UI now-playing state owns copies keyed by explicit launch sequence; automatic
transitions update the same session. All publication runs on the main/host thread
and updates browsing only for the transient session-bound video presentation.
Explicit Now playing navigation pushes a snapshot once; confirmed automatic
advancement replaces the destination without pushing. Matching explicit launches
and unambiguous owned current-video routes may bind; other browsing stays static.
Selection, user scrolling, paging, links, destination navigation and Back detach.
No follow identity is persisted in NavStack or configuration.

Owned presentation uses JOB_NEXT's video-first layout, independently of autoplay
and external import. Staged current metadata replaces obsolete recommendations
only after submission succeeds. Session, positive entry, video, epoch, list/detail
generations and a fresh owned loaded sample guard acceptance. Standalone IPC
validation waits for completion through the regular playback poll; callbacks and
HTTP ingress do not consume competing samples. One latest explicit intent and
one owned result envelope (including NULL failure completions) wait for validation.
Route binding waits for every candidate in its route-scoped round, so a pending
second window cannot produce an early binding. Host callbacks may provide a fresh
synchronous sample through the same dispatch path. Detachment cancels
pending presentation, including selection races. Fetch failures retain the basic
row and Retry refreshes the bound confirmed identity without transport/history
side effects. Automatic presentation preserves overlays and focus regions.
Polling continues while
owned playback can be displayed, even with autoplay disabled. Removal/disconnect
clears the session and releases retained metadata.

The shared chapter merger borrows creator title storage and allocates synthetic
paired labels in the result allocation. Both serializers must call
`sponsorblock_chapters_destroy` after consuming it, while keeping creator input
storage alive. Exact TuiTube labels are stripped on republication. Boundary
collisions suppress complete pairs; creator chapter times and labels remain
unchanged. uosc recognizes paired alphanumeric IDs before its sponsor heuristic;
color is optional presentation, independent of skip behavior.
