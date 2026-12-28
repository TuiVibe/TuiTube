**Watch YouTube without a browser** — a lightweight, pure-C17 client for **Linux (Wayland)** and **Windows**, as a standalone desktop app or a native `mpv` plugin.

### One-Line Install
**Linux / WSL (`x86_64`):**
```bash
curl -fsSL https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh | bash
```
**Windows 10/11 (`x86_64` PowerShell):**
```powershell
irm -UseBasicParsing https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1 | iex
```

### What's New in v0.2.3

- **Playback feedback in mpv.** If a video takes more than half a second to start, mpv shows “Loading video…”. When playback fails, TuiTube explains the cause when it can. Set `mpv_playback_osd` to `false` to hide these messages.
- **One automatic retry.** TuiTube retries a failed start after 5 seconds for a YouTube verification challenge or 3 seconds for a connection timeout, reset or HTTP 5xx error. It never retries rate limits. Set `mpv_auto_retry` to `false` to disable retries.
- **More reliable autoplay.** When Up next is missing, repeated or filtered out, TuiTube looks for another eligible recommendation. A missing playlist title no longer stops autoplay.
- **Better feed ordering across languages.** When you use YouTube as your feed source, TuiTube now understands more localized publication times when sorting videos and applying the age filter.

### What's New in v0.2.2

- **More reliable subscriptions.** Partial feed results are retained and reported when some channel requests fail.
- **Autoplay recovery.** When YouTube repeats a video already played in the session, TuiTube tries an eligible unplayed recommendation.
- **Smoother result scrolling.** Scrolling follows result row height for more consistent movement.
- **Debug diagnostics.** Optional debug builds record troubleshooting details for the standalone app and mpv plugin. Release builds remain quiet.

### What's New in v0.2.1

- **Channel browsing.** Search a channel’s videos, sort by newest, oldest, or most popular, and browse its playlists.
- **Updated shortcuts.** `Ctrl+F` now opens search. Use `Ctrl+1`, `Ctrl+2`, and `Ctrl+3` for Feed, Favorites, and History. Press `F1` for the full list.
- **Clearer results.** Channel avatars are more reliable, and watched videos and the **PLAYING** badge are easier to read.
- **Feed settings.** Choose RSS or YouTube as your subscription feed source in Settings.
- **Performance and fixes.** TuiTube reuses text layouts and now applies custom font families and numeric settings correctly.
- **Easier setup.** Clearer installer prompts and summaries include an option to install Deno to help yt-dlp solve YouTube challenges.

### What's New in v0.2.0

- **Navigable autoplay queues.** Compatible mpv 0.42+ releases retain titled videos for Previous/Next and playlist selection, following YouTube's designated Up next with up to 41 entries. Turning Autoplay off removes only an unplayed prefetched tail and keeps played history available. Older or incompatible players retain replacement autoplay.
- **Now Playing without losing your place.** The footer opens the current video's details and recommendations without restarting playback, and results show a separate **PLAYING** badge. The video view can follow confirmed playback even with Autoplay off; browsing elsewhere suspends following, and Back restores your previous view.
- **Better SponsorBlock chapter ranges.** Paired chapter markers expose segment boundaries in mpv and support optional uosc range coloring while preserving creator chapters. Boundary collisions omit the display pair without changing exact skip ranges.
- **More preferences in Settings.** Adjust Shorts and members-only visibility, original titles and descriptions, HDR, player-window reuse, feed age, and videos per channel without editing JSON. These preferences apply after Save; Cancel discards them.
- **Keyboard navigation throughout the app.** Use Tab and Shift+Tab to visit visible controls, results, detail actions, and description links. F6 and Shift+F6 cycle Search, Results, and Detail; Shift+F10 opens the item menu. Focus indicators and contextual hints make the current target clearer, and configured bindings retain priority.
- **Catppuccin Mocha theme.** Choose the new dark palette with its Mauve accent in Settings, or set `"theme": "catppuccin-mocha"`. Dark remains the default.
- **More reliable browsing and saved data.** Back restores search filters, failed Favorites saves preserve existing data and views, and rejected or failed background requests report errors instead of leaving loading indicators active.
- **Safer Settings and mpv interaction.** Settings clicks follow resized windows, and the mpv overlay prevents overlapping uosc controls from intercepting clicks while visible. Search composition is committed before default F6 navigation.
- **Clipboard, subprocess, and Windows fixes.** Copy and download failures are reported more accurately, child exit statuses are preserved, Windows title bars use the app icon, and oversized Windows installer menu input prompts again instead of terminating installation.

### What's New in v0.1.8

- **Select and copy detail text.** Drag across a video title or description, then use **Copy selection** or `Ctrl+C`. Selection supports wrapped text and Unicode, including CJK and right-to-left text.
- **Manage watch history from video menus.** Mark a video watched or remove it from local history. History removals preserve the current filter and navigation state.
- **Independent Shorts filters.** Use **Hide Shorts** for general discovery and **Hide Shorts in Feed** for subscriptions. Both default to off. Feed filtering uses InnerTube instead of RSS while enabled, preserving your saved RSS preference.
- **Optional import of external mpv playback.** Set `"mpv_auto_import": true` to show details and recommendations for YouTube videos opened outside TuiTube in the same mpv host. The option defaults to off; history follows your existing setting, and playback and the queue are preserved.
- **Reliability and memory improvements.** Navigation snapshots and decoded thumbnails now have memory budgets. Playback tracking survives idle waits, and worker, HTTP, image-decoder, and allocation-failure handling have additional safety coverage.
- **Clearer installer prompts and results.** Installation choices and completion messages are easier to follow.

### What's New in v0.1.7

- **Settings in the app.** Adjust appearance, playback quality and codec, SponsorBlock, and watch history from the Settings panel.
- **Shared watch history.** The standalone app and mpv plugin can record plays in the same profile without overwriting each other's entries. TuiTube imports your existing `history.json` on first launch and keeps it as a backup. Use the search box in History to find saved videos by title or channel.
- **Stable updates and pasted links.** Automatic updates select stable releases, and pasting a video link selects the video you meant to open.

> **Linux:** If install, update, or launch reports that `libsqlite3.so.0` is missing, install `sqlite` on Arch or `libsqlite3-0` on Debian/Ubuntu, then retry.

### What's New in v0.1.7-1

- **Pasted video links open the right video.** The linked video is selected above its recommendations, and Play opens the video shown in the details pane.
- **Stable updates by default.** The updated installers skip prereleases during automatic selection. To try this build, use `--version v0.1.7-1` on Linux or `-Version v0.1.7-1` on Windows. Older local installers can still select this prerelease automatically.

### What's New in v0.1.6

- **SponsorBlock for mpv.** TuiTube marks sponsor segments on the timeline and skips each one on first encounter by default. Rewind to watch a skipped segment, set `"sponsorblock": "manual"` to skip with **F9**, or set it to `"off"` to disable lookups.
- **Remembered Autoplay.** TuiTube saves your Autoplay setting across restarts. Toggling it also updates videos already playing in the current instance.
- **Codec-neutral quality selection.** Plain settings like `1080p60` let yt-dlp rank eligible streams. Use `1080p60_avc` to keep the previous H.264 preference.
- **Members-only videos hidden by default.** Set `"hide_members_only": false` to show marked videos. The [configuration guide](https://github.com/TuiVibe/TuiTube/blob/v0.1.6/docs/CONFIGURATION.md#youtube-cookie-setup) explains how to use an existing YouTube session with yt-dlp or mpv.
- **Managed mpv plugin updates.** The installer offers to refresh an already managed plugin during an update.

### What's New in v0.1.5

- **Independent mpv windows and YouTube Autoplay.** Open a video in a new mpv window from TuiTube or the F12 overlay. With Autoplay enabled, each window independently follows YouTube's Up next.
- **Windows mpv plugin repair.** Updates migrate installer-managed flat DLLs into the `scripts\tuitube` bundle. The installer preserves user-added files and can restore the previous plugin files if the update fails.
- **Linux installer repair.** A same-version update fetches the verified archive again if the installed executable cannot report its version.
- **Bounded thumbnail storage.** TuiTube trims the thumbnail cache to 64 MiB at startup and checks its size periodically while running.

### What's New in v0.1.4

- **Play whole playlists in your player** — a new *Play Playlist* button (plus context-menu entry and bindable `play_playlist` key) sends the full playlist to mpv instead of a single video. YouTube Mixes (`RD…`/`OL…`/`UL…` ids), which are unviewable in browsers and yt-dlp alike, are routed through seeded watch URLs so they play through too.
- **Playlist playback starts faster** — expansion is capped at 100 entries (~5 hours of continuous playback). Endless auto-generated Mixes otherwise paginated through dozens of serial requests for 12+ seconds before the first frame.
- **Smaller Linux release** — size-optimized builds reduced the published Linux download by 17% compared with v0.1.3. After unpacking, the Linux app is 28% smaller and the mpv plugin is 29% smaller.
- **Installer operation menu** — interactive runs now offer a numbered menu (install/reinstall / update / uninstall) instead of a chain of yes/no questions, with clearer handling of managed reinstalls. Reinstalling the same version doubles as a repair: stale or mismatched files are re-downloaded and replaced.

Plus the v0.1.4-beta.1 fixes: shared `watch?v=…&list=RD…` Mix links open as full playlists, capped Mix extraction (~3s instead of 12+s), Windows updates repaired on older PowerShell (checksums without `Get-FileHash`), and streamlined one-line `curl | bash` / `irm | iex` installers that are structurally safe to pipe.

If an upgrade was interrupted, run the current installer with `--force --yes`; your
configuration and downloads are preserved. See `docs/INSTALLER.md` for the recovery
commands.

### What's New in v0.1.3

- **YouTube Mix playlists play again** — Mixes (`RD…` ids) failed YouTube's playlist API with an "unviewable playlist" error and showed up empty. TuiTube now falls back to yt-dlp for system-generated playlists, so Mixes load with their `Mix - …` title and play through. Playlists that are genuinely gone surface the server's error (private/deleted) instead of silently showing nothing.
- **Installers verify the running build** — after staging and after the app swap, both installers require the binary to report the resolved release tag. Pre-`--version` builds remain compatible only when their help advertises `--update` and `--uninstall`.
- **Same-version reinstall repairs stale files** — if the manifest says a release is installed but the binary reports a different version, the installer re-downloads and replaces the app tree instead of reporting success.
- **`tuitube --version`** — support reports can now identify the running build directly. On Windows, `--version` / `--help` output lands in your pipe or file as expected instead of vanishing into a hidden console.

Plus the v0.1.2 improvements: app icons in desktop entries and the Start Menu, the ffmpeg install prompt, the accurate no-ffmpeg download fallback, ownership-aware `tuitube --update`, and the reusable mpv window.

Plus the v0.1.1 installer improvements: interactive prompts, desktop/Start Menu entries, `--update` / `--uninstall`, PATH yt-dlp reuse, and UTF-8 download-status fixes.

Plus the v0.1.0 feature set: original (untranslated) video titles & descriptions, clickable description links, relative publish age in list rows, localized UI following your OS language, subscription feed, favorites, watch history, and background downloads.

### Included Bundles
- **`tuitube-windows-x64-bundled.zip`** — all-in-one Windows bundle (`tuitube.exe`, `tuitube.dll`, runtime DLLs, `mpv.exe`, `yt-dlp.exe`); extract and run.
- **`tuitube-windows-x64.zip`** — slim Windows bundle; bring your own `mpv` & `yt-dlp`.
- **`tuitube-linux-x64.tar.gz`** — standalone `tuitube` + `tuitube.so` plugin; bring your own `mpv` & `yt-dlp`.
- **`SHA256SUMS.txt`** — checksums for all archives.

> [!NOTE]
> **Runtime dependencies for slim/manual installs:** install mpv + yt-dlp (+ optional ffmpeg) with your package manager — `winget install shinchiro.mpv yt-dlp.yt-dlp Gyan.FFmpeg`, `scoop install mpv yt-dlp ffmpeg`, `sudo pacman -S mpv yt-dlp ffmpeg`, or `sudo apt install mpv yt-dlp ffmpeg` — or drop the binaries beside `tuitube` or in its config directory. See [docs/CONFIGURATION.md](https://github.com/TuiVibe/TuiTube/blob/main/docs/CONFIGURATION.md) for lookup order and the `"ytdlp_path"` override.

> **Windows unsigned-binary note:** release binaries are unsigned. SmartScreen: click *More info → Run anyway* (or `Unblock-File` the zip first). Windows 11 Smart App Control must be **Off** to run unsigned builds.

