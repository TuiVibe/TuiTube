# TuiTube Architecture

TuiTube is organized as a small set of decoupled C17 modules:

## Module Map

| Module | Responsibility |
| --- | --- |
| `src/tt_keysyms.h` | Platform-neutral keyboard symbols. |
| `src/util.{h,c}` | Paths, strings, encoding, atomic files and platform process/quoting helpers. |
| `src/config.{h,c}` | Configuration lookup, settings transactions, palettes and keybindings. |
| `src/model.{h,c}` | Media lists, favorites, local history views and bounded navigation snapshots. |
| `src/history_store.{h,c}` | SQLite watch history and one-time legacy JSON import. |
| `src/http.{h,c}` | Priority worker pool, borrowed CURL requests, cancellation and event-loop notification. |
| `src/innertube.{h,c}` | YouTube requests/parsers, URL resolution, original metadata and feed sources. |
| `src/image.{h,c}` | Raw image decoding, disk thumbnails and main-thread surface LRU. |
| `src/player.{h,c}` | Runtime discovery, playback/download processes, owned mpv IPC and clipboard fallback. |
| `src/wayland.{h,c}` | Host interface and Wayland window, input, rendering buffers and event loop. |
| `src/win32.c` | Win32 implementation of the shared host interface, DPI/input/IME and event loop. |
| `src/ui.{h,c}` | Cairo/Pango rendering, virtualized lists, focus, detail and settings interactions. |
| `src/app.{h,c}` | Shared controller, async dispatch, navigation, persistence and owned playback lifecycle. |
| `src/mpv_cplugin.h` | mpv client ABI declarations and Windows dynamic symbol boundary. |
| `src/mpv_plugin_win_loader.c` | Windows plugin loader isolates the payload's runtime dependencies from mpv entry. |
| `src/mpv_plugin.c` | mpv host shim, overlay/input, host playback and external-load observation. |
| `src/main.c` | Standalone CLI, platform setup and application loop. |

## Concurrency Model

The main/host thread owns application state, UI and Cairo surfaces. Four HTTP
workers own request data and decode raw pixels; completion wakes the host loop.
Generation and loaded-identity checks reject stale results. Workers never access
UI/host state. Join them before freeing shared storage; reset borrowed CURL handles
without destroying them.

## Retained memory and idle waits

Navigation and image caches are bounded; failed copies/replacements preserve
existing data. Cancellation releases queued/completed payloads; running jobs keep
ownership until completion. Backends poll only while playback/download tracking
requires it and recompute activity after dispatching events.

## Owned playback queues and UI snapshots

Only owned playback sessions may receive transport mutations. Validate fresh
entry IDs/URLs before commands or history publication; foreign queue changes
relinquish control. Native queues require a compatible mpv title probe, otherwise
use replacement autoplay. Play Next can request the probe with autoplay off.
Bind each choice to the displayed session and playing entry. Confirm insertion
by matching the new ID and URL immediately after the original position and
checking both sides against the retained queue. The 41-entry limit includes
played history, explicit choices and at most one unplayed automatic tail.
Only that automatic entry may be removed when superseded or autoplay turns off.
Playback messages and retry policy belong to the session, including its queue.
Session-bound views detach on browsing; stale results
cannot replace newer navigation. Disconnect/shutdown releases observers and media.
External imports publish metadata/history without taking playback ownership.

### SponsorBlock chapter ownership

The merger borrows creator labels and owns synthetic labels in its result.
Keep creator storage alive until serialization finishes, then call
`sponsorblock_chapters_destroy`. Display collisions suppress whole synthetic pairs
without changing creator chapters or exact skip ranges.
