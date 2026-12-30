# TuiTube Configuration Reference

Open **Settings** for common preferences. Edit `tuitube.json` for the full reference
below. The standalone app and mpv plugin use the same format and normally share
favorites and history.

## 1. Configuration Lookup & Portable Mode

Configuration is loaded in this order:

1. Explicit directory: `tuitube --config-dir /path/to/dir`, or mpv's
   `--script-opts=tuitube-config_dir=/path/to/dir`. The plugin also accepts
   `tuitube_config_dir`, `~/...` and mpv length-prefixed values.
2. Portable mode: create an empty `tuitube_portable_mode.txt` beside the app or
   plugin. Config, favorites and history move there. Standalone also moves cache
   and default downloads; the plugin keeps those in the standard locations.
3. Plugin only: mpv's `~~/script-opts/tuitube.json`. Relative themes/fonts check
   that directory first; shared state stays in TuiTube's standard directory.
4. Standard directory: `$XDG_CONFIG_HOME/tuitube` or `~/.config/tuitube` on Linux;
   `$XDG_CONFIG_HOME/tuitube`, `%APPDATA%\tuitube`, then
   `%USERPROFILE%\AppData\Roaming\tuitube` on Windows.
5. Standalone only: `tuitube.json` beside the executable when the standard file
   is absent. Favorites/history still use the standard directory.
6. Built-in defaults.

Relative themes/fonts check the loaded file directory, then the config directory;
executable-directory fallback is disabled in portable mode. Release archives
omit the portable marker; create it yourself if you want portable storage.

### Settings panel

Open **Settings** from the toolbar or **Ctrl+,** (remappable). Changes preview
before saving; **Cancel** discards them. Save confirms the destination and keeps
unrelated JSON keys/comments. Invalid values or conflicting disk edits block save.
Filters affect future requests; other running instances keep their loaded settings.
The panel opens on Playback Quality and Video Codec. Scroll through Playback,
Browsing, Watch History, Appearance, Feed and Playback Help. Saving message
or retry preferences affects the next Play, including a new window. Existing
queues and scheduled retries keep their original settings.

Settings saves to the loaded file, except the standalone executable fallback,
which creates a user-directory file. Configure custom themes in JSON.

### State, Cache, and Download Locations

| Artifact | Standard Mode (Linux) | Standard Mode (Windows) | Portable Mode |
| :--- | :--- | :--- | :--- |
| Config, Favorites, History | `~/.config/tuitube/{tuitube.json,favlist.json,history.sqlite3}` | `%APPDATA%\tuitube\{tuitube.json,favlist.json,history.sqlite3}` | `<exe_dir>/{tuitube.json,favlist.json,history.sqlite3}` |
| Thumbnail Cache | `$XDG_CACHE_HOME/tuitube/thumbs` or `~/.cache/tuitube/thumbs` | `%LOCALAPPDATA%\tuitube\thumbs` | `<exe_dir>/cache/thumbs` *(standalone only — plugin uses the standard location)* |
| Default Downloads (`download_dir: ""`) | `$XDG_DOWNLOAD_DIR` or `~/Downloads` | `%USERPROFILE%\Downloads` | `<exe_dir>/downloads` *(standalone only — plugin uses the standard location)* |

## 2. Runtime Binaries (`yt-dlp` & `mpv`) Placement & Lookup

For installing mpv/yt-dlp and optional FFmpeg, see
[Dependencies](INSTALLER.md#dependencies). FFmpeg merges separate download streams;
without it, downloads use a single muxed stream, often at lower quality.

<a id="youtube-runtime"></a>

For YouTube challenges, yt-dlp enables **Deno 2.3.0+** by default. Check
`deno --version` and the [EJS requirements](https://github.com/yt-dlp/yt-dlp/wiki/EJS).
Official `yt-dlp_linux` and `yt-dlp.exe` include solver scripts. Other builds
may need matching `yt-dlp-ejs`.

Put Deno on the PATH inherited by TuiTube and mpv, or place `deno.exe` beside
the selected `yt-dlp.exe` on Windows. For a custom path, set
`--js-runtimes "deno:/absolute/path/to/deno"` in yt-dlp's config. Keep any
working alternative runtime, `ytdlp_path` and mpv settings.

<a id="placement-matrix"></a>

### Exact `yt-dlp` Lookup Order

1. Non-empty `ytdlp_path` is strict: resolve its file/directory, home expansion,
   relative asset path or executable name. A missing/non-executable target does
   not fall back to another yt-dlp. Relative assets check the loaded config file's
   directory, config directory, then executable directory where applicable.
2. Check `<config_dir>/yt-dlp` (Windows: `yt-dlp.exe` / `.com`).
3. On POSIX, check the executable directory first if it is not on PATH, then PATH,
   then the executable directory as fallback. On Windows, executable discovery
   uses the process search path (including application directory), executable
   directory fallback, registry PATH, and WinGet/Scoop/Chocolatey locations.
4. Finally, check beside the resolved `player_path` executable.

In plugin mode the executable directory is mpv's, while a portable plugin folder
is the config directory. Explicit/local yt-dlp choices override mpv's extractor;
automatic PATH discovery preserves `mpv.conf` / `ytdl_hook.conf` settings.

### Quick Recovery When YouTube Breaks Distro `yt-dlp`

If playback stalls, run `mpv -v "URL"` with the affected video. Check which
yt-dlp executable `ytdl_hook` uses. If the log reports a missing JavaScript
runtime or solver, check the [Deno and EJS setup](#youtube-runtime).
After changing PATH, reopen your terminal or desktop session and restart mpv.

For an outdated extractor, update yt-dlp or download an official binary for
[Linux x64](https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux)
or [Windows x64](https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe),
verify upstream checksums, make it executable on Linux, and set `ytdlp_path` to it.

### YouTube Cookie Setup

To use a signed-in browser session for playback/downloads, add this to the yt-dlp
config (`~/.config/yt-dlp/config`, respecting XDG overrides, or
`%APPDATA%/yt-dlp/config`):

```text
--cookies-from-browser firefox
```

Alternatively use `--cookies "/path/to/cookies.txt"` with a Netscape-format cookie
file; keep it private. For mpv playback only, put this in `mpv.conf`:

```ini
ytdl-raw-options-append=cookies-from-browser=firefox
```

Browsing remains anonymous. Members-only listings need `hide_members_only: false`
and, for Feed, `feed_use_rss: false`; playback still requires account access.
See [yt-dlp configuration](https://github.com/yt-dlp/yt-dlp#configuration) and the
[mpv manual](https://mpv.io/manual/stable/#options-ytdl-raw-options).

## 3. JSON Syntax

Comments (`//` and `/* ... */`) and trailing commas are accepted in config/theme JSON.

## 4. Complete `tuitube.json` Option Reference

All configuration keys are optional. Omitted keys use built-in defaults.
The [complete starter/reference example](https://github.com/TuiVibe/TuiTube/blob/main/examples/tuitube.json)
contains every canonical key. Merge the keys you need; do not replace an existing
configuration wholesale. Its empty format/subtitle preferences intentionally differ
from omitted-key internal defaults, as described below.
Numeric size/feed limits clamp before conversion; fractional numbers truncate
toward zero. Wrong JSON types keep defaults, except an invalid `sponsorblock`
value disables it.

### Settings options

Common preferences are below; Autoplay uses the button beside Play. Custom
values survive unrelated saves. Hand-edited JSON is loaded at startup.

| Key | Default | Values / limits | Purpose |
| --- | --- | --- | --- |
| `theme` (**Theme**) | `"dark"` | `"dark"`, `"light"`, `"yuuka"`, `"catppuccin-mocha"`, `"custom"` | Built-ins or `custom` with `theme_path`; failed custom loads use Dark colors. |
| `scale` (**UI Scale**) | `0.0` | `0.0` (auto) or `0.5`–`3.0` (parsed up to `8.0`, clamped by UI scale to `[0.5, 3.0]`) | Auto follows compositor/DPI. Settings adjusts in quarter steps. |
| `font_size` (**Font Size**) | `13` | Clamped `[8, 48]` | Base UI font size in logical pixels. |
| `thumb_size` (**Thumbnail Size**) | `72` | Clamped `[36, 240]` | Row height; thumbnail width follows 16:9. |
| `video_format` (**Playback Quality and Video Codec**) | `""` *(starter)* / `"1080p60"` *(internal)* | Shorthand like `"1080p60"`, `"1080p60_avc"`, `"720p_vp9"`, `"2160p60_av1"`, or raw `yt-dlp` format string containing `[` or `/` | Quality/codec preference for playback and downloads. Empty inherits plugin host format; standalone uses 1080p60. |
| `reuse_player` (**Reuse Player Window**) | `true` | Boolean | Reuse TuiTube-owned standalone mpv; false starts a player per video. Current playback is unaffected. |
| `sponsorblock` (**SponsorBlock**) | `"auto"` | `"manual"`, `"auto"`, `"off"` | mpv single videos launched by TuiTube: auto skips once per segment, manual uses F9, off disables lookup. Applies next video; keep the app/host running. Lookups expose your IP and a four-character video-ID hash prefix to SponsorBlock. |
| `save_history` (**Save History**) | `true` | Boolean | Record future plays; existing history remains available. Legacy JSON is imported automatically and kept as backup. |
| `infinite_scroll` (**Infinite Scroll**) | `false` | Boolean | Automatically fetch the next page when scrolling near the end of a list. |
| `dim_watched_videos` (**Dim Watched Videos**) | `true` | Boolean | Dim list rows for videos present in watch history. |
| `hide_shorts` (**Hide Shorts**) | `false` | Boolean | Hide classified Shorts in discovery. Direct video URLs and History remain accessible. |
| `feed_hide_shorts` (**Hide Shorts in Feed**) | `false` | Boolean | Hide Shorts in Feed; selects InnerTube even with RSS enabled. |
| `max_feed_age` (**Feed Age Limit**) | `"1 month"` | `"<N> hour(s)\|day(s)\|week(s)\|month(s)\|year(s)"` | Drops known ages older than the limit (30-day months, 365-day years). Unknown dates remain visible. Invalid strings keep the one-month default. Settings offers 1 day, 1/2 weeks, 1/3/6 months and 1 year; preserves Custom values. |
| `max_feed_videos_per_channel` (**Videos per Channel**) | `15` | Clamped `[1, 100]` | Feed cap per channel/playlist within available first-page data; RSS supplies at most 15/channel. The cap is applied before the combined Feed's age filter, without backfill. |
| `hide_members_only` (**Hide Members-Only Videos**) | `true` | Boolean | Hide marked members-only entries. Alias: `hide_member_videos`; canonical key presence takes precedence. |
| `original_titles` (**Original Titles and Descriptions**) | `true` | Boolean | Best-effort original titles/selected descriptions; false uses localized metadata. App UI remains English. |
| `show_extra_metadata` (**Show Extra Metadata**) | `false` | Boolean | Show view counts/dates in rows. Available relative publish age always appears. |
| `single_click_select` (**Single-Click to Open**) | `false` | Boolean | Activate (play video / open channel or playlist) on single click instead of double click. |
| `mpv_playback_osd` (**Show Playback Messages**) | `true` | Boolean | Show loading, retry and failure messages in mpv for videos started by TuiTube, including autoplay. Loading appears after 500 ms. Turning messages off leaves retry enabled if configured. |
| `mpv_auto_retry` (**Retry Failed Playback Once**) | `true` | Boolean | Retry a failed start once in the same open player: after 5 seconds for a YouTube verification challenge or 3 seconds for a connection timeout, reset or HTTP 5xx error. TuiTube never retries rate limits (HTTP 429), sign-in requirements or unknown failures. External files and whole-playlist launches are excluded. |
| `autoplay` | `false` | Boolean | Follow YouTube’s Up next in mpv while the app or host runs. For repeated, omitted, or members-only-filtered choices, TuiTube tries the first eligible unplayed recommendation from the same response. Titles are best-effort; autoplay stops when the ranking is exhausted or no eligible choice remains. Compatible mpv keeps Previous/Next history. Older mpv replaces the video at EOF. Turning autoplay off keeps played history. The detail button saves `playback-state.json`, which overrides this startup default. |

Feed shows surviving live items first, then dated uploads newest first, then
items with unknown dates. Live items, date ties, and undated items keep their
fetch order. InnerTube's relative labels are rounded, so its dates are approximate.

Quality presets: Default, 480p, 720p, 1080p, 1080p60, 1440p60, 2160p60.
Presets without `60` prefer up to 30 fps, others 60 fps. Codec preferences fall
back when unavailable. Default inherits the plugin host format; standalone and
downloads use 1080p60. Raw selectors remain Custom; `all_codecs` disables codec selection.
Choosing a codec from Default or Custom selects 1080p60. Choosing Default clears
the override. Other quality presets preserve the selected codec.

**Play Next** targets the **Now playing** window with Autoplay on or off.
It requires a TuiTube-started single video, a compatible mpv 0.42+ release,
working playlist titles and looping off. The latest choice goes first.
Choosing the next suggestion keeps it even if you turn Autoplay off. A video
farther ahead stays in place; a past video can be queued again.

<a id="autoplay-preference"></a>
<a id="autoplay"></a>

### Edit tuitube.json directly

TuiTube reads hand-edited settings at startup. Restart TuiTube or the plugin's mpv host after editing them.

| Key | Default | Values / limits | Purpose |
| --- | --- | --- | --- |
| `mpv_auto_import` | `false` | Boolean | Plugin only; restart mpv. Show external YouTube video metadata; respect Save History and leave playback/queues unchanged. |
| `allow_hdr` (**Allow HDR**) | `false` | Boolean | When `false`, preferred shorthand video streams exclude HDR. Raw selectors, muxed/final fallbacks and downloads without FFmpeg can still select HDR. |
| `feed_use_rss` (**Feed Source**) | `true` | Boolean: `true` = RSS (fast), `false` = YouTube (InnerTube) | RSS uses the original publication date when present. Hide Shorts in Feed selects InnerTube without changing the saved preference. InnerTube estimates dates from recognized labels in the configured metadata language, with English as a fallback. Browsing remains anonymous. |
| `sub_language` | `""` *(starter)* / `"en"` *(internal)* | Language list like `"en"`, `"vi,en"`, `"ja,en"`, or `""` | **Standalone:** non-empty passes `--slang=...`; empty disables `--slang` (omitting key defaults to `"en"`). **`mpv` plugin:** omitted or empty inherits host settings; only explicit non-empty values override them. |
| `download_dir` | `""` | Directory path (`~`, `~/...`, absolute, or relative to `config_dir`) | Target folder for `yt-dlp` downloads (`Ctrl+S`). |
| `language` | `"auto"` | `"auto"` or BCP-47 / POSIX locale tag (e.g. `"vi"`, `"en"`, `"en-GB"`, `"ja"`, `"ko"`, `"zh-CN"`, `"zh-TW"`, `"zh-HK"`, `"pt-BR"`, `"pt-PT"`, `"es-419"`) | YouTube metadata locale. Auto uses OS locale, falling back to English/US. |
| `region` | `""` | `""`, `"auto"`, or 2-letter country code (alphabetic syntax checked, no ISO database validation) (e.g. `"US"`, `"VN"`, `"JP"`) | YouTube country; empty/auto derives from language or OS locale. |
| `playlist_width` | `380` | Clamped `[200, 1200]` | Width of the video list pane in logical pixels. Adjust with the splitter or explicitly bind `inc_list_size` / `dec_list_size`. |
| `player_path` | `"mpv"` | Executable name or path (e.g. `"mpv"`, `"mpv.exe"`, `"vlc"`, `"C:\\mpv\\mpv.exe"`) | Standalone player executable. Plugin Play uses its host; independent plugin playback requires mpv. |
| `all_codecs` | `false` | Boolean | When `false`, an explicit `_avc`, `_vp9` or `_av1` suffix prefers that codec and falls back to any codec. When `true`, yt-dlp ranks eligible codecs even with a suffix. |
| `font` | `""` | Font family name or `.ttf`/`.otf`/`.ttc` file path | Empty or missing/invalid font files use the platform sans-serif font. Unavailable family names use Pango fallback. Relative files follow the asset lookup above. |
| `theme_path` | `""` | Path to custom theme JSON | Used when `"theme": "custom"`. Relative files follow the asset lookup above. |
| `key_bindings` | `[]` *(appends over defaults)* | Array of `{"action", "mod", "key"}` objects | Custom bindings override earlier/default bindings on matching `mod` + `key`. |
| `ytdlp_path` | `""` | `""` (auto-detect), `~`/`~/...`, file path, directory path (auto-appends `yt-dlp` / `yt-dlp.exe`), relative path (`<config_dir>` then `<exe_dir>`), or binary name. On Windows JSON, use forward slashes `"C:/Tools/yt-dlp.exe"` or escaped backslashes `"C:\\Tools\\yt-dlp.exe"`. | Extractor for playback/downloads/fallbacks. Non-empty values are strict; no silent system fallback. |

<a id="note-on-language-localization-language--hl"></a>
<a id="operating-tuitube"></a>
<a id="keyboard-navigation-and-item-menus"></a>
<a id="history-favorites-and-copying"></a>
<a id="independent-playback-and-now-playing"></a>
<a id="external-playback-import"></a>

## 5. Custom Themes (`theme_path` + `"theme": "custom"`)

Choose built-in themes in Settings; Catppuccin Mocha needs no file. For custom
colors, set `"theme": "custom"` and `"theme_path": "my_theme.json"`.
See [sample_theme.json](https://github.com/TuiVibe/TuiTube/blob/main/examples/sample_theme.json).

Each entry is an 8-element integer array `[fg_r, fg_g, fg_b, fg_a, bg_r, bg_g, bg_b, bg_a]` with channel values clamped to `0`–`255`:

- `base` — Window/panel background & secondary labels
- `text_normal`, `text_hover`, `text_pressed`, `text_selected` — Text & list item states
- `elem_normal`, `elem_hover`, `elem_pressed`, `elem_selected` — Interactive controls & buttons
- `scrollbar_normal`, `scrollbar_hover`, `scrollbar_pressed`, `scrollbar_selected` — Scrollbar track/thumb states

Omitted or malformed pairs fall back to the built-in `"dark"` theme. Real-valued
channels invalidate the whole pair; extra array entries are ignored.

---

## 6. Custom Keybindings (`key_bindings`)

Each entry in `"key_bindings"` has the form:

```json
{ "action": "show_feed", "mod": "CTRL-SHIFT", "key": "F" }
```

Custom bindings override matching default keys; the last entry wins. Press F1
in the app for effective shortcuts, including surviving aliases. An overridden
action with no remaining chord appears as `(unbound)`.

### Default shortcuts and upgrading

| Action | Default |
| --- | --- |
| Search | `/`, `Ctrl+F`, `Ctrl+L` |
| Feed / Favorites / History | `Ctrl+1` / `Ctrl+2` / `Ctrl+3` |
| Focus results / details | `h` / `l` |
| Copy URL / next page | `y` / `n` |
| Settings / Help / Quit | `Ctrl+,` / `F1` or `?` / `Ctrl+Q` |
| Play / play playlist / download / Favorite | `Enter` / `Shift+Enter` / `Ctrl+S` / `Ctrl+D` |
| Back | `Alt+Left`, `Backspace` |
| Resize list | Splitter; optional action bindings |

Plain `/`, `?`, `h`, `l`, `y`, and `n` type normally in search. Enter submits;
Escape leaves search and Down enters results when available. Arrows/j/k scroll or
move selection, PageUp/PageDown/Home/End navigate, Tab/Shift+Tab visit controls,
Shift+Up/Down scroll the description, and Shift+F10/right-click opens an item menu.
These contextual controls are not fully remappable. F9 SponsorBlock and plugin
F12 visibility are playback/host controls. No Ctrl+Tab region cycle is provided.

Only explicitly configured old bindings survive a default change; upgrades never
rewrite user files. To restore old chords, merge these entries into `key_bindings`:

```json
[
  {"action":"show_favorites","mod":"Ctrl","key":"F"},
  {"action":"show_feed","mod":"Ctrl","key":"R"},
  {"action":"show_history","mod":"Ctrl","key":"H"},
  {"action":"copy_video_url","mod":"Ctrl","key":"Y"},
  {"action":"next_page","mod":"Ctrl","key":"N"},
  {"action":"dec_list_size","mod":"Ctrl","key":"["},
  {"action":"inc_list_size","mod":"Ctrl","key":"]"}
]
```

Entries append by chord: new aliases remain available. There is no profile
replacement or unbind syntax. Region cycling has no configurable action; bind
`focus_playlist` or `focus_detail` to focus a specific region, including with F6.
Theme/cache actions are available through explicit bindings.

<a id="built-in-default-bindings"></a>
<a id="supported-action-names-25"></a>

### Supported `action` Names

- **App & Playback:** `quit`, `play_video`, `play_playlist`, `download_video`, `show_settings`
- **Navigation & Views:** `view_user_videos`, `view_recommended_videos`, `next_page`, `show_favorites`, `show_feed`, `show_history`, `navigate_back`, `focus_search_input`, `focus_playlist`, `focus_detail`, `toggle_help`
- **Favorites & Clipboard:** `add_favorites`, `copy_video_url`, `copy_video_title`, `copy_video_description`
- **Themes & Cache:** `set_dark_theme`, `set_light_theme`, `set_yuuka_theme`, `set_custom_theme`, `clear_thumbnail_cache`
- **Layout:** `inc_list_size`, `dec_list_size`

### Modifiers (`mod`)

Combine zero or more of `CTRL`, `SHIFT`, `ALT`, `SUPER` (case-insensitive), separated by `-`, `+`, or spaces (for example `""`, `"CTRL"`, `"CTRL-ALT"`, `"Ctrl+Shift"`).

### Supported Key Strings (`key`)

- **Letters & Digits:** `"A"`–`"Z"` (or `"a"`–`"z"`), `"0"`–`"9"`
- **Function Keys:** `"F1"`–`"F12"`
- **Named Keys (case-insensitive):** `"SPACE"`, `"ESCAPE"`, `"ENTER"`, `"RETURN"`, `"TAB"`, `"BACKSPACE"`, `"INSERT"`, `"DELETE"`, `"LEFT"`, `"RIGHT"`, `"UP"`, `"DOWN"`, `"PAGEUP"`, `"PAGEDOWN"`, `"HOME"`, `"END"`
- **Punctuation:** `"'"`, `","`, `"-"`, `"."`, `"/"`, `"?"`, `";"`, `"="`, `"["`, `"]"`, `"\\"`, ``"`"``

### SponsorBlock shortcut

To remap manual skip (default F9), add
`{"action":"skip_sponsor","mod":"Ctrl","key":"j"}` to `key_bindings`, or put
`Ctrl+j script-message tuitube-skip-sponsor` in mpv's `input.conf`.
An explicit mpv remap takes precedence.

<a id="upgrading-watch-history"></a>
