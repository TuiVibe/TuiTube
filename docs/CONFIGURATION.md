# TuiTube Configuration Reference

TuiTube is configured through a JSON file named `tuitube.json` (plus optional custom theme JSON files). Both the standalone app (`./tuitube` / `tuitube.exe`) and the `mpv` C plugin (`./tuitube.so` / `tuitube.dll`) read the same configuration format and share favorites/history state by default.

---

## 1. Configuration Lookup & Portable Mode

At startup, TuiTube resolves its active directory (`config_dir`) and loads `tuitube.json` using the following precedence:

1. **Explicit CLI / Plugin Override (`cli_config_dir`):**
   - **Standalone:** `tuitube --config-dir /path/to/dir` (or `C:\path\to\dir` on Windows).
   - **`mpv` Plugin:** `mpv --script-opts=tuitube-config_dir=/path/to/dir` (or `script-opts-append=tuitube-config_dir=...` in `mpv.conf`; also accepts `tuitube_config_dir=...`, `~/...` home expansion, and mpv `%<len>%...` length-prefixed values).
2. **Portable Mode (`tuitube_portable_mode.txt`):**
   - If an empty file named `tuitube_portable_mode.txt` exists in the same directory as the binary or plugin (`<exe_dir>`), TuiTube stores `tuitube.json`, `favlist.json`, and `history.sqlite3` inside `<exe_dir>`.
   - **Standalone binary:** the thumbnail cache (`<exe_dir>/cache/thumbs`) and default downloads (`<exe_dir>/downloads`) also live inside `<exe_dir>`.
   - **`mpv` plugin:** only config/favorites/history move into the plugin folder — the thumbnail cache and default downloads stay in the standard user locations (see table below), since plugin cache/download relocation is not implemented.
   - Release archives intentionally do **not** include `tuitube_portable_mode.txt` so extracting updates does not overwrite user data or fail in read-only install directories (e.g. `C:\Program Files`, `/opt`).
3. **`mpv` Plugin `script-opts/tuitube.json` (Plugin only):**
   - When running as `tuitube.so` / `tuitube.dll` (without an explicit `tuitube-config_dir` or portable mode), TuiTube checks `mpv`'s resolved `~~/script-opts/tuitube.json` (`~/.config/mpv/script-opts/tuitube.json` on Linux, `%APPDATA%\mpv\script-opts\tuitube.json` on Windows, or `portable_config\script-opts\tuitube.json` for portable `mpv`).
   - Relative asset paths (`theme_path`, `font`) check that `script-opts/` directory first, while `favlist.json`, `history.sqlite3`, and thumbnail cache stay in the standard TuiTube user directories so they remain shared and don't clutter `mpv/script-opts/`.
4. **Standard User Config Directory:**
   - **Linux:** `$XDG_CONFIG_HOME/tuitube/tuitube.json` (if `XDG_CONFIG_HOME` is set) or `~/.config/tuitube/tuitube.json`.
   - **Windows:** `$XDG_CONFIG_HOME/tuitube/tuitube.json` (if set), `%APPDATA%\tuitube\tuitube.json`, or `%USERPROFILE%\AppData\Roaming\tuitube\tuitube.json`.
5. **Standalone `<exe_dir>/tuitube.json` Fallback:**
   - When no `--config-dir` override and no `tuitube_portable_mode.txt` are active, and `<config_dir>/tuitube.json` does not exist yet, standalone TuiTube falls back to `<exe_dir>/tuitube.json` (such as the starter `tuitube.json` shipped beside `tuitube` / `tuitube.exe`).
   - `favlist.json` and `history.sqlite3` still save to the standard `<config_dir>` so user data stays safe across upgrades.
   - Relative asset paths (`theme_path`, `font`) also fall back to `<exe_dir>/<relative_path>` when not found in `<config_dir>`.
6. **Built-in Defaults:** If no `tuitube.json` exists anywhere, built-in defaults are used cleanly.

### Settings panel

Open **Settings** from the toolbar or press **Ctrl+,** when that shortcut is free.
Each row shows the preference name and its configuration key. Click a value
box or use **Tab** and **Enter** to open it. For dropdowns, click an option or use
**Up** and **Down**, then press **Enter**. Type a number for **Font Size** (8–48),
**Thumbnail Size** (36–240), or **Videos per Channel** (1–100), then press
**Enter** or **Tab** to stage it. Invalid or empty numbers keep focus and block Save
until corrected or dismissed with Escape.
Use the wheel or **Page Up** and **Page Down** to scroll the panel.
A history icon next to a value means it differs from the built-in default.
Click the icon or press **Delete** while the row is focused to preview the
default for that row. **Unsaved changes** appears when any value differs from
the settings you opened.

The panel follows the order in the [Settings option reference](#settings-options).
Theme, UI scale, font size, thumbnail height, watched-video dimming, and extra
metadata preview immediately. Infinite Scroll and Single-Click to Open apply on
the next relevant browsing gesture after you close Settings. Playback Quality,
Video Codec, SponsorBlock, Save History, and the eight browsing/feed/playback
preferences below apply only after a successful save. Cancel discards these staged
values; Back from confirmation keeps them for further editing.

UI Scale offers Auto and 0.5–3.0 in quarter steps. A hand-entered scale stays as
written until you adjust the row. Theme offers **Dark**, **Light**, **Yuuka**, and **Catppuccin Mocha**.
A configuration with `"theme": "custom"` shows **Custom** as read-only. Set the
custom theme and its `theme_path` in `tuitube.json`. If the theme file cannot be
loaded at startup, TuiTube uses Dark colors and keeps the Custom setting.

**Cancel** restores the values from when you opened Settings. **Escape** first
closes an open dropdown or discards a number you are typing. Press it again
to cancel the preview.

**Save** shows the changed values and the full destination path. Review the
summary, then select **Save changes** to write the file. **Back** or **Escape**
returns to the live preview. If saving fails, the preview stays active and you
can retry. If an edited field changed on disk, restart TuiTube to load the latest
value before editing it again.

| Configuration loaded at startup | Settings save destination |
| --- | --- |
| Explicit config directory, portable mode or standard user directory | The selected directory's `tuitube.json`. |
| mpv `script-opts/tuitube.json` | That exact file, even when shared state is stored elsewhere. |
| Standalone executable fallback | A new `tuitube.json` in the standard user directory. The prompt shows both paths and the save carries over the fallback's comments and other keys. |
| Built-in defaults | A new `tuitube.json` in the resolved config directory containing only the preferences you changed. |

Saves preserve unrelated settings, comments and key bindings. Favorites, history,
playback state and caches keep their existing locations.

### State, Cache, and Download Locations

| Artifact | Standard Mode (Linux) | Standard Mode (Windows) | Portable Mode |
| :--- | :--- | :--- | :--- |
| Config, Favorites, History | `~/.config/tuitube/{tuitube.json,favlist.json,history.sqlite3}` | `%APPDATA%\tuitube\{tuitube.json,favlist.json,history.sqlite3}` | `<exe_dir>/{tuitube.json,favlist.json,history.sqlite3}` |
| Thumbnail Cache | `$XDG_CACHE_HOME/tuitube/thumbs` or `~/.cache/tuitube/thumbs` | `%LOCALAPPDATA%\tuitube\thumbs` | `<exe_dir>/cache/thumbs` *(standalone only — plugin uses the standard location)* |
| Default Downloads (`download_dir: ""`) | `$XDG_DOWNLOAD_DIR` or `~/Downloads` | `%USERPROFILE%\Downloads` | `<exe_dir>/downloads` *(standalone only — plugin uses the standard location)* |

TuiTube trims thumbnail files to 64 MiB at startup and checks again after every
32 thumbnail writes. It evicts the oldest writes first. On Linux,
the desktop player stores mpv reuse state in `player-state.json` beside the
`thumbs` directory.

### Upgrading watch history

If you use both the standalone app and the mpv plugin, close both and update both before launching either. On first use, TuiTube imports `history.json` from the active config directory into `history.sqlite3`. It keeps the JSON file unchanged as a backup. The import preserves the order of the most recent 500 unique videos and runs even when Save History is off.

If TuiTube reports an import error, keep a backup of the legacy file. Repair it or move it outside the profile, then reopen History or restart TuiTube to retry. Moving a malformed file starts fresh if there is no database history yet. See the [rollback procedure](INSTALLER.md#rolling-back-watch-history) before downgrading after recording new plays.

---

## 2. Runtime Binaries (`yt-dlp` & `mpv`) Placement & Lookup

The manual release archives do not bundle `mpv` or `yt-dlp`; the Windows installer uses a bundled archive that includes them. Both standalone and `mpv` plugin targets share a unified `yt-dlp` resolver across startup checks, video playback (`--script-opts-append=ytdl_hook-ytdl_path=...` for standalone `mpv` and file-local `script-opts-append` for the `mpv` plugin), `Ctrl+S` background downloads, and `yt-dlp` search fallback.

> **Installer note:** `install.sh` (Linux/WSL) and `install.ps1` (Windows) set up these runtime binaries for you. Linux downloads the official `yt-dlp_linux` into `~/.config/tuitube/yt-dlp` (or `$XDG_CONFIG_HOME/tuitube/yt-dlp`) when absent. Windows uses the bundled `yt-dlp.exe` beside `tuitube.exe`, unless a usable `yt-dlp` already exists on PATH — that copy is reused in place and the bundled duplicate is dropped during install. See the README's “Install (one line)” section for flags, update, and uninstall behavior.
>
> **Download merging:** `Ctrl+S` downloads pass `--ffmpeg-location` to `yt-dlp` when `ffmpeg` is discoverable (on `PATH` or beside the resolved `yt-dlp`), so `bestvideo+bestaudio` selections merge cleanly. Without `ffmpeg`, the download uses `best[height<=H][ext=mp4]/best[height<=H]/best`, producing one playable pre-muxed file (commonly 360p) instead of orphaned `.f*` fragments. The status bar shows the fallback when a download starts.

### Placement Matrix

| Target | System `PATH` / Package Manager | App / Host Directory | TuiTube Config Directory | Explicit `"ytdlp_path"` in `tuitube.json` |
| :--- | :--- | :--- | :--- | :--- |
| **Linux Standalone (`./tuitube`)** | `yt-dlp` & `mpv` in `PATH` (`pacman`, `apt`, `~/.local/bin`) | `./yt-dlp` beside `./tuitube` (`chmod +x yt-dlp`) | `~/.config/tuitube/yt-dlp` (`chmod +x`) | Custom file, dir, `~/...`, relative path, or binary name |
| **Windows Standalone (`tuitube.exe`)** | `yt-dlp.exe` & `mpv.exe` in `PATH`, WinGet, Scoop, or Chocolatey | `yt-dlp.exe` & `mpv.exe` beside `tuitube.exe` | `%APPDATA%\tuitube\yt-dlp.exe` | Custom `.exe`, dir, relative path, or binary name |
| **Linux `mpv` Plugin (`tuitube.so`)** | Host `mpv` uses `yt-dlp` in `PATH` (respects `mpv.conf`) | `<plugin_dir>/yt-dlp` when portable mode is active | `~/.config/tuitube/yt-dlp` (`chmod +x`) | Forwarded to host `mpv` via `ytdl_hook-ytdl_path` |
| **Windows `mpv` Plugin (`tuitube.dll`)** | Host `mpv.exe` uses `yt-dlp.exe` in `PATH`, WinGet, Scoop, or Chocolatey | `yt-dlp.exe` beside `mpv.exe` (or `<plugin_dir>\yt-dlp.exe` in portable mode) | `%APPDATA%\tuitube\yt-dlp.exe` | Forwarded to host `mpv.exe` via `ytdl_hook-ytdl_path` |

### Exact `yt-dlp` Lookup Order

1. **Explicit `"ytdlp_path"` in `tuitube.json` (when non-empty):**
   - Strictly resolves the configured target (`~` / `~/...`, absolute file or directory, relative path against `<config_dir>` then `<exe_dir>`, or bare executable name).
   - **Never silently falls back** to a different system `yt-dlp` if the configured target is missing or non-executable.
2. **TuiTube Config Directory (`<config_dir>`):**
   - Checks `~/.config/tuitube/yt-dlp` (Linux) or `%APPDATA%\tuitube\yt-dlp.exe` / `.com` (Windows), or `<exe_dir>` in portable mode.
3. **Standalone App Directory (`<exe_dir>`):**
   - Checks `yt-dlp` (`chmod +x`) beside `./tuitube` on Linux (prioritized before `PATH` when `<exe_dir>` is not already on `PATH`) or `yt-dlp.exe` beside `tuitube.exe` on Windows.
4. **System `PATH` & Windows Package Managers:**
   - Searches `PATH`, plus Windows Registry `PATH`, WinGet (`WinGet\Links` and `WinGet\Packages`), Scoop (`scoop\shims` and `scoop\apps\yt-dlp\current\yt-dlp.exe`), and Chocolatey (`chocolatey\bin`).
   - When `ytdlp_path` is `""` and `yt-dlp` is found directly on `PATH`, TuiTube does **not** inject `ytdl_hook-ytdl_path`, preserving your `mpv.conf` / `ytdl_hook.conf` settings. When `yt-dlp` is found only in a local/non-`PATH` location, TuiTube passes `ytdl_hook-ytdl_path=<resolved>` automatically.
5. **Sibling Directory of `player_path`:**
   - Resolves `player_path` (default `mpv`) and checks for `yt-dlp` / `yt-dlp.exe` in that player's directory.

### Quick Recovery When YouTube Breaks Distro `yt-dlp`

If a distribution package becomes outdated and YouTube stream extraction fails, drop the latest official standalone binary into TuiTube's config directory (no `PATH` changes or root privileges needed):

```bash
# Linux (standalone ./tuitube and mpv plugin tuitube.so)
mkdir -p ~/.config/tuitube
curl -L https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux -o ~/.config/tuitube/yt-dlp
chmod +x ~/.config/tuitube/yt-dlp
```

```powershell
# Windows (standalone tuitube.exe and mpv plugin tuitube.dll)
New-Item -ItemType Directory -Force "$env:APPDATA\tuitube" | Out-Null
Invoke-WebRequest https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe -OutFile "$env:APPDATA\tuitube\yt-dlp.exe"
```

Alternatively, save the binary anywhere and point `"ytdlp_path"` in `tuitube.json` to that file or directory.

### YouTube Cookie Setup

To use an existing YouTube session for mpv playback, downloads, and yt-dlp search and playlist fallbacks, add this line to your yt-dlp user config. On Linux, use `~/.config/yt-dlp/config` or `$XDG_CONFIG_HOME/yt-dlp/config` if that variable is set. On Windows, use `%APPDATA%/yt-dlp/config`.

```text
--cookies-from-browser firefox
```

Use a browser profile where you are signed in to YouTube. If you already have a Netscape-format cookie file, you can use this line instead. Keep the file private because it contains session credentials.

```text
--cookies "/path/to/cookies.txt"
```

For mpv playback only, add the following line to your active `mpv.conf`. This applies to standalone playback in mpv and playback inside the plugin host.

```ini
ytdl-raw-options-append=cookies-from-browser=firefox
```

Your video, account, and format settings determine whether yt-dlp can select a higher-bitrate stream. Premium and paid channel memberships grant different benefits. TuiTube still browses InnerTube and RSS anonymously. To show marked members-only videos, set `"hide_members_only": false`. For the favorites feed, also set `"feed_use_rss": false` to use public channel browsing. The public listing must expose the video, and playback requires the appropriate channel membership.

See [yt-dlp configuration](https://github.com/yt-dlp/yt-dlp#configuration) and the [mpv manual](https://mpv.io/manual/stable/#options-ytdl-raw-options).

---

## 3. JSON Syntax

`tuitube.json` and custom theme files are parsed with `yyjson` using relaxed JSON flags:

- Single-line comments (`// ...`) and block comments (`/* ... */`) are allowed.
- Trailing commas in objects and arrays are allowed.

---

## 4. Complete `tuitube.json` Option Reference

All configuration keys are optional. Omitted keys use built-in defaults.

### Settings options

The 20 rows appear in this order: Theme, UI Scale, Font Size, Thumbnail Size,
Playback Quality, Video Codec, Allow HDR, Reuse Player Window, SponsorBlock,
Save History, Infinite Scroll, Dim Watched Videos, Hide Shorts, Hide Shorts in
Feed, Feed Age Limit, Videos per Channel, Hide Members-Only Videos, Original
Titles and Descriptions, Show Extra Metadata, Single-Click to Open.

Feed Age Limit offers **1 day**, **1 week**, **2 weeks**, **1 month**, **3 months**,
**6 months**, and **1 year**, in that order; the reset value is **1 month**.
Any other loaded string, including `36 hours` or `30 days`, displays **Custom**.
An unrelated save preserves that string exactly. Choosing a preset or resetting
replaces it, with the full previous string shown in confirmation. There is no
Unlimited preset. Videos per Channel resets to **15** and accepts **1–100**.

Saved visibility policies apply to the next search, browse, recommendations,
pagination, or Feed request; age and channel caps apply on the next Feed load.
Saving does not reload lists or rewrite existing results, running requests, or
Back snapshots. General and Feed Shorts policies are independent. Fast RSS feeds
return at most 15 items per channel and lack members-only markers; raising the
saved cap does not lift that source limit. Feed Shorts filtering selects InnerTube
without changing `feed_use_rss`.

Original Titles and Descriptions switches already-cached metadata immediately
after saving, clearing stale text selection and link geometry. Originals remain
best effort with localized fallback. Enabling does not start network lookups by
itself; subsequent normal browsing/detail requests resolve missing originals.
Allow HDR affects future shorthand format choices for playback and downloads;
raw yt-dlp selectors remain unchanged. Reuse Player Window affects subsequent
ordinary standalone mpv launches, leaving current playback running. Ordinary
Play in the mpv overlay continues in its host. Other running TuiTube instances
retain their loaded preferences.

| Key | Type | Default | Valid Values / Clamping | Notes |
| :--- | :--- | :--- | :--- | :--- |
| `theme` (**Theme**) | `string` | `"dark"` | `"dark"`, `"light"`, `"yuuka"`, `"catppuccin-mocha"`, `"custom"` | `"custom"` loads colors from `theme_path` (falls back to `"dark"` on error). |
| `scale` (**UI Scale**) | `number` | `0.0` | `0.0` (auto) or `0.5`–`3.0` (parsed up to `8.0`, clamped by UI scale to `[0.5, 3.0]`) | `0.0` uses compositor/DPI scaling (`1.0` fallback). |
| `font_size` (**Font Size**) | `integer` | `13` | Clamped `[8, 48]` | Base UI font size in logical pixels. |
| `thumb_size` (**Thumbnail Size**) | `integer` | `72` | Clamped `[36, 240]` | Thumbnail row height in logical pixels (16:9 width derived automatically). |
| `video_format` (**Playback Quality and Video Codec**) | `string` | `""` *(starter)* / `"1080p60"` *(internal)* | Shorthand like `"1080p60"`, `"1080p60_avc"`, `"720p_vp9"`, `"2160p60_av1"`, or raw `yt-dlp` format string containing `[` or `/` | Both controls share this key. See the format combinations below. Standalone uses `"1080p60"` for an empty setting. The mpv plugin inherits the host format for an empty setting and applies an explicit format when given. |
| `allow_hdr` (**Allow HDR**) | `boolean` | `false` | `true` / `false` | When `false`, shorthand `video_format` appends `[dynamic_range!=HDR]`. |
| `reuse_player` (**Reuse Player Window**) | `boolean` | `true` | `true` / `false` | **Standalone mpv only.** When `true`, TuiTube remembers its own mpv JSON IPC endpoint and loads the next video into that same window. Only a TuiTube-owned mpv is reused; user-owned mpv/VLC instances are never touched. After 40 replacements TuiTube retires that mpv and launches a fresh one to bound mpv's memory growth. Set `false` to restore one-process-per-play. Stale endpoints fall back to a fresh launch. |
| `sponsorblock` (**SponsorBlock**) | `string` | `"auto"` | `"manual"`, `"auto"`, `"off"` | A saved change applies to the next video. Manual shows a skip prompt in mpv. Auto skips sponsors on first encounter and lets you rewind to watch them. Off disables SponsorBlock lookups. Manual and auto send your IP address and a four-character hash prefix of the video ID to SponsorBlock. |
| `save_history` (**Save History**) | `boolean` | `true` | `true` / `false` | Record future plays in `history.sqlite3`. Existing history stays available. |
| `infinite_scroll` (**Infinite Scroll**) | `boolean` | `false` | `true` / `false` | Automatically fetch the next page when scrolling near the end of a list. |
| `dim_watched_videos` (**Dim Watched Videos**) | `boolean` | `true` | `true` / `false` | Dim list rows for videos present in watch history. |
| `hide_shorts` (**Hide Shorts**) | `boolean` | `false` | `true` / `false` | Hide items explicitly classified as Shorts in general discovery, including search, browse, recommendations and direct list results. Explicit video URLs and History remain accessible. |
| `feed_hide_shorts` (**Hide Shorts in Feed**) | `boolean` | `false` | `true` / `false` | Independently hide classified Shorts from Subscription Feed. When enabled, Feed uses the InnerTube source even if `feed_use_rss` is `true`, because RSS entries do not carry reliable Shorts markers. |
| `max_feed_age` (**Feed Age Limit**) | `string` | `"1 month"` | `"<N> hour(s)\|day(s)\|week(s)\|month(s)\|year(s)"` | Filter out feed videos older than this age. Settings offers seven presets and preserves Custom values until explicitly changed. |
| `max_feed_videos_per_channel` (**Videos per Channel**) | `integer` | `15` | Settings accepts `[1, 100]` | Maximum items fetched per favorite channel/playlist for Subscription Feed. Fast RSS feeds return at most 15 items per channel. |
| `hide_members_only` (**Hide Members-Only Videos**) | `boolean` | `true` | `true` / `false` | Hides marked members-only videos in search, browse, recommendations and the InnerTube feed. Set to `false` to show marked entries regardless of the signed-in account. Also accepts the alias `"hide_member_videos"`. |
| `original_titles` (**Original Titles and Descriptions**) | `boolean` | `true` | `true` / `false` | When `true` (default), video titles show the uploader's **original** title instead of the locale-translated one, resolved lazily and best-effort. For the selected detail video, the original title **and description** come from neutral `youtubei/v1/player` metadata. Set `false` to explicitly keep metadata localized to `language`. |
| `show_extra_metadata` (**Show Extra Metadata**) | `boolean` | `false` | `true` / `false` | Show the extra metadata line (view counts and publish dates) in list rows. Video rows always show YouTube's relative publish age when available, regardless of this setting. |
| `single_click_select` (**Single-Click to Open**) | `boolean` | `false` | `true` / `false` | Activate (play video / open channel or playlist) on single click instead of double click. |

**Playback Quality** offers Default, 480p, 720p, 1080p, 1080p60, 1440p60, and
2160p60. The 480p, 720p, and 1080p presets prefer up to 30 fps. The presets
ending in 60 prefer up to 60 fps. **Video Codec** offers Auto, Prefer AV1,
Prefer VP9, and Prefer H.264. For example, `"1080p_avc"` displays as 1080p
and Prefer H.264. Preferred
codecs fall back to other codecs when unavailable. Downloads also use the
format preference, subject to the FFmpeg fallback.

Default + Auto inherits the host format in the mpv overlay. External mpv and
downloads use the 1080p60 preference. Choosing a codec when quality is Default
selects 1080p60 explicitly. Selecting Default again returns the codec to Auto.
The two controls preserve the other choice when editing an explicit preset.

A raw yt-dlp selector or any value outside the offered combinations appears as
**Custom** in both rows. Saving other settings preserves that value. If you
choose to replace it, the confirmation shows the previous format. With
`"all_codecs": true`, recognized formats show Auto and codec selection is
disabled. Raw selectors retain their own behavior.

### Autoplay

| Key | Type | Default | Valid Values / Clamping | Notes |
| :--- | :--- | :--- | :--- | :--- |
| `autoplay` | `boolean` | `false` | `true` / `false` | Startup choice. The Autoplay button in video details saves the current value in `playback-state.json` in the resolved TuiTube config directory. A saved boolean there takes precedence on startup. |

Use the **Autoplay** button beside **Play**. Autoplay is retained as a detail control and is not an item context-menu action.
For mpv 0.42+ releases, TuiTube checks the running player's version and tests
playlist-title support before enabling a native queue. It retains at most 41
entries and follows only YouTube's designated Up next, with one unplayed successor.
Playlist entries have titles and watch URLs; mpv Previous/Next and Playlist
selection replay the retained path. The existing 40-forward-load/reused-player
limits still apply. Older, unknown, prerelease or title-incompatible players use
EOF replacement autoplay; a one-time status explains the compatibility limit.
Turning it off cancels pending extensions and removes only a still-owned unplayed
prefetched tail. Played history remains manually navigable with Previous/Next.
Turning it back on can extend the current tail. Foreign playlist edits or loop
settings stop extension; TuiTube does not replace a foreign queue.

Rows show **PLAYING** independently of selection and **WATCHED**. The footer's
**Now playing** shows confirmed playback. Activate it by pointer release or with
Tab/Shift+Tab and Enter/Space to show that exact window's current video and
recommendations, without restarting playback. It resumes following that session,
even with autoplay off. A matching Play from a video/recommendations route also
binds that view. Opening an owned current-video route binds only if one live
session matches; ambiguous windows require the explicit Now playing action.

Following replaces the current video and recommendations after a confirmed load;
it does not add Back entries on automatic transitions. Selecting another result,
scrolling the list or description, paging, opening a link/destination, or Back
suspends following and cancels pending presentation. Search, channels, history,
favorites and unrelated video views remain available while playback continues.
Back restores the existing static browsing snapshot. A closed session detaches
without jumping to another window. Failed recommendations retain basic current
metadata and offer Retry; playback continues. Modals retain input and focus.

The most recent active explicit launch has footer priority, and other active
windows are counted. Automatic transitions do not reorder that priority or retarget
a view following another window. Autoplay controls queue extension independently;
external import remains a separate, default-off feature. Action/status feedback
keeps its own footer space.
Each window advances independently while its originating TuiTube app or F12
plugin is running.

### Edit tuitube.json directly

`mpv_auto_import` is a plugin-only boolean, default `false`. Set it to JSON `true`
in the resolved plugin configuration and restart mpv to import YouTube videos
opened directly in that mpv instance. Standalone applications parse this setting
but never attach to other players. Absent or non-boolean values leave it disabled.

An imported video appears first and selected in **Video and recommendations**,
with existing download, favorite, channel and recommendation actions. Back returns
to the previous populated view. The overlay stays closed if it was closed.
Successful metadata lookup records local watch history only with `save_history`
enabled, even if you browse elsewhere before it finishes. Metadata failures leave
playback running and show the existing retry action in the import view.

Watch links containing a playlist import the current video; mpv's queue is
preserved. Import does not reload, seek or advance playback, change player
options, or enable autoplay or SponsorBlock for external videos. Playing through
TuiTube later uses the usual playback controls. Disabling the setting and
restarting restores the default behavior.

TuiTube reads hand-edited settings at startup.

| Key | Type | Default | Valid Values / Clamping | Notes |
| :--- | :--- | :--- | :--- | :--- |
| `mpv_auto_import` | `boolean` | `false` | JSON `true` / `false` | Plugin only; import external YouTube playback as Video and recommendations. Restart mpv after changing. History follows `save_history`; playback controls and queue are preserved. |
| `sub_language` | `string` | `""` *(starter)* / `"en"` *(internal)* | Language list like `"en"`, `"vi,en"`, `"ja,en"`, or `""` | **Standalone:** non-empty passes `--slang=...`; empty disables `--slang` (omitting key defaults to `"en"`). **`mpv` plugin:** empty respects `mpv.conf`. |
| `download_dir` | `string` | `""` | Directory path (`~`, `~/...`, absolute, or relative to `config_dir`) | Target folder for `yt-dlp` downloads (`Ctrl+S`). |
| `language` | `string` | `"auto"` | `"auto"` or BCP-47 / POSIX locale tag (e.g. `"vi"`, `"en"`, `"en-GB"`, `"ja"`, `"ko"`, `"zh-CN"`, `"zh-TW"`, `"zh-HK"`, `"pt-BR"`, `"pt-PT"`, `"es-419"`) | `"auto"` detects OS locale (`GetUserDefaultLocaleName` on Windows; `LC_ALL` / `LC_MESSAGES` / `LANG` on POSIX, fallback `"en"` / `"US"`). Wired into InnerTube `context.client.hl` and `Accept-Language`. |
| `region` | `string` | `""` | `""`, `"auto"`, or 2-letter ISO-3166 country code (e.g. `"US"`, `"VN"`, `"JP"`) | Overrides `context.client.gl`. When empty or `"auto"`, `gl` is derived from `language` or the OS locale. |
| `playlist_width` | `integer` | `380` | Clamped `[200, 1200]` | Width of the video list pane in logical pixels. Adjust it for the session with `Ctrl+]`, `Ctrl+[`, or the splitter. |
| `player_path` | `string` | `"mpv"` | Executable name or path (e.g. `"mpv"`, `"mpv.exe"`, `"vlc"`, `"C:\\mpv\\mpv.exe"`) | Used for ordinary desktop playback and for the overlay’s **Open mpv in new window** action. The overlay uses its host for ordinary Play and resolves mpv for a new window if this setting points to VLC. |
| `all_codecs` | `boolean` | `false` | `true` / `false` | When `false`, an explicit `_avc`, `_vp9` or `_av1` suffix prefers that codec and falls back to any codec. When `true`, yt-dlp ranks eligible codecs even with a suffix. |
| `feed_use_rss` | `boolean` | `true` | `true` / `false` | `true` uses fast YouTube Atom RSS feeds (max 15 items/channel); `false` uses InnerTube `browse` (enables `hide_members_only` in Feed). `feed_hide_shorts=true` temporarily selects InnerTube for classification without changing this saved preference. |
| `font` | `string` | `""` | Font family name or `.ttf`/`.otf`/`.ttc` file path | Empty uses the platform sans-serif font. Relative paths check `<config_dir>` then `<exe_dir>`. |
| `theme_path` | `string` | `""` | Path to custom theme JSON | Used when `"theme": "custom"`. Relative paths check `<config_dir>` then `<exe_dir>`. |
| `key_bindings` | `array` | `[]` *(appends over defaults)* | Array of `{"action", "mod", "key"}` objects | Custom bindings override earlier/default bindings on matching `mod` + `key`. |
| `ytdlp_path` | `string` | `""` | `""` (auto-detect), `~`/`~/...`, file path, directory path (auto-appends `yt-dlp` / `yt-dlp.exe`), relative path (`<config_dir>` then `<exe_dir>`), or binary name. On Windows JSON, use forward slashes `"C:/Tools/yt-dlp.exe"` or escaped backslashes `"C:\\Tools\\yt-dlp.exe"`. | Used by dependency checks, standalone `mpv` (`--script-opts-append=ytdl_hook-ytdl_path=...`), `mpv` plugin (`loadfile` file-local `script-opts-append`), `Ctrl+S` downloads, and `yt-dlp` search fallback. Non-empty values are strict (no silent fallback to system `yt-dlp` on error). |

### Note on Language Localization (`language` / `hl`)

`language` affects **YouTube metadata only** — the app's own UI (buttons, menus, status messages, help) is English-only and not localized.

YouTube's InnerTube API returns localized video titles and descriptions according to the request's `context.client.hl` and `Accept-Language` header. Because YouTube does not provide an unauthenticated *"original uploader language only"* parameter, videos that have creator-provided or auto-translated metadata will match your configured `"language"`:
- `"language": "auto"` (default) aligns YouTube results with your OS language (e.g., Vietnamese `"vi"` / `"VN"`, Japanese `"ja"` / `"JP"`, English `"en"` / `"US"`).
- To force a consistent language regardless of OS settings, set `"language": "en"` or `"language": "vi"`, etc.

By default, video titles and the selected video's description use the uploader's **original** metadata; when `original_titles` is `false`, metadata stays localized to your `language` setting. Originals are resolved lazily and best-effort:
- List-row titles are resolved first via YouTube's public **oEmbed** endpoint (`https://www.youtube.com/oembed?url=...&format=json`), with a `youtubei/v1/player` fallback using an English/neutral request context when oEmbed fails.
- The selected detail video additionally fetches `youtubei/v1/player` once to restore `videoDetails.title` and `videoDetails.shortDescription`, which are less affected by the configured locale than `next`.
- Resolution is **lazy, non-blocking, and best-effort**: lists render immediately, then originals are filled in on background workers (first ~30 unresolved video rows per list, with a bounded success-only cache). Failed/private/deleted lookups silently keep the localized text — no error is surfaced.
- If the player metadata lacks a title or description, the existing original-title lookup and localized `next` description remain as fallbacks.
- Resolved originals are used consistently for list rows, the detail pane, player window titles, download status, Favorites and History; history persistence keeps the original so it survives a restart.
- URLs in the displayed description are underlined and clickable; HTTP(S), `www.`, and conservative bare-domain links open in the default browser. Bare-domain links are limited to a curated set of common generic and country-code TLDs, so ordinary file names such as `README.md` or `image.png` are not linkified. Unbroken tokens longer than 2048 bytes are not linkified. Unsupported schemes and truncated `...` links are ignored. Copy Description always copies the displayed description text.
- Channel and playlist names are uploader-authored and already unlocalized, so they are shown as-is. RSS-feed and `yt-dlp` search results are natively original and need no extra lookup.
- Set `"original_titles": false` to explicitly opt back into locale-translated titles/descriptions and avoid the extra lookups. Already-resolved or history-persisted originals are then ignored (not displayed) everywhere, and description links stay clickable on the localized text.

---

For the built-in **Catppuccin Mocha** palette, set `"theme": "catppuccin-mocha"`
or choose it in Settings. It uses the [official Mocha colors](https://github.com/catppuccin/palette)
with a Mauve accent for selection and primary actions. No `theme_path` is required;
Dark remains the default.

## 5. Custom Themes (`theme_path` + `"theme": "custom"`)

Set `"theme": "custom"` and `"theme_path": "my_theme.json"` in `tuitube.json`. A custom theme JSON defines up to 13 `ThemePair` entries (see [examples/sample_theme.json](../examples/sample_theme.json)).

Each entry is an 8-element integer array `[fg_r, fg_g, fg_b, fg_a, bg_r, bg_g, bg_b, bg_a]` with channel values clamped to `0`–`255`:

- `base` — Window/panel background & secondary labels
- `text_normal`, `text_hover`, `text_pressed`, `text_selected` — Text & list item states
- `elem_normal`, `elem_hover`, `elem_pressed`, `elem_selected` — Interactive controls & buttons
- `scrollbar_normal`, `scrollbar_hover`, `scrollbar_pressed`, `scrollbar_selected` — Scrollbar track/thumb states

Any omitted keys fall back to the built-in `"dark"` theme.

---

## 6. Custom Keybindings (`key_bindings`)

Each entry in `"key_bindings"` has the form:

```json
{ "action": "show_feed", "mod": "CTRL-SHIFT", "key": "F" }
```

### Built-in Default Bindings

Custom entries are appended over these defaults; the last binding matching a `mod` + `key` pair wins.

| Key | Action |
| :--- | :--- |
| `Ctrl+Q` | `quit` |
| `Ctrl+L` / `/` | `focus_search_input` |
| `Enter` | `play_video` (play video / open channel or playlist) |
| `Shift+Enter` | `play_playlist` (play whole playlist in player) |
| `Ctrl+S` | `download_video` |
| `Ctrl+F` / `Ctrl+R` / `Ctrl+H` | `show_favorites` / `show_feed` / `show_history` |
| `Ctrl+D` | `add_favorites` |
| `Ctrl+Y` | `copy_video_url` |
| `Ctrl+N` | `next_page` |
| `Ctrl+]` / `Ctrl+[` | `inc_list_size` / `dec_list_size` |
| `Backspace` / `Alt+Left` | `navigate_back` |
| `?` / `F1` | `toggle_help` |

### Supported `action` Names (25)

- **App & Playback:** `quit`, `play_video`, `play_playlist`, `download_video`
- **Navigation & Views:** `view_user_videos`, `view_recommended_videos`, `next_page`, `show_favorites`, `show_feed`, `show_history`, `navigate_back`, `focus_search_input`, `focus_playlist`, `toggle_help`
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

Press **F9** during a sponsor segment to skip it in manual mode. You can add
`{"action":"skip_sponsor","mod":"Ctrl","key":"j"}` to the `key_bindings` array
in `tuitube.json`, or add this line to mpv's `input.conf`:

```text
Ctrl+j script-message tuitube-skip-sponsor
```

The prompt shows an active mpv skip binding when available and prefers an
explicit mpv remap over the TuiTube shortcut. If the shortcut is occupied by
another action and no skip binding is active, the prompt shows “Sponsor segment”.

Manual and auto modes add **Ad break start** and **Ad break end** chapter markers
to mpv's timeline. Creator chapters keep their labels and timestamps. If a creator
chapter already marks the sponsor, or a boundary lies within a second of an existing
chapter, TuiTube skips the overlapping marker. mpv includes these markers in chapter
navigation. Custom seek bars choose how to render chapters.

SponsorBlock covers single videos started from the standalone app or the F12
overlay, including independent mpv windows and autoplay successors. Keep the
originating app or plugin host running. The feature is scoped to mpv playback
of individual YouTube videos.

SponsorBlock publishes matched `SponsorBlock segment start (ttsbN)` and
`SponsorBlock segment end (ttsbN)` chapters. Stock mpv exposes both navigation
points. Optional uosc colors the exact interval when `ads` is enabled in its
`chapter_ranges`; TuiTube does not change that setting or user colors. Creator
chapters keep their labels/timestamps, including chapters inside a segment.
If either boundary is within one second of a creator chapter, the whole synthetic
pair is omitted. Existing creator sponsor chapters also suppress overlapping
pairs. These display limitations do not change exact SponsorBlock skip ranges.
mpv 0.42 silently drops chapter points at the exact duration, so a segment ending
there also omits its whole display pair; skipping still reaches the exact end.
