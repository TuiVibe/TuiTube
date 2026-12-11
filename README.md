# TuiTube

![TuiTube](assets/branding/banner.svg)

**Watch YouTube without a browser** — a fast, lightweight desktop client for Linux (Wayland) and Windows, written in pure C. No Electron, no Qt, no GTK: just a small native window that starts instantly and stays out of your way.

Use it as a **standalone app**, or as an **mpv plugin** that puts YouTube search inside the mpv player you already use.

![TuiTube showing YouTube search results and video details in the dark theme](assets/screenshots/search-and-details-dark.png)

---

## Why TuiTube?

- **Search, browse, and play YouTube** — videos, channels, playlists, and live streams, with sort/type/live filters.
- **Original titles, not auto-translated ones** — see the titles uploaders actually wrote, in any region.
- **Your subscriptions, your way** — favorite channels, a chronological subscription feed (RSS-powered, no Google account needed), and watch history with dimmed watched videos.
- **One-key downloads** — `Ctrl+S` saves any video in the background while you keep browsing.
- **YouTube search follows your language** — results and region use your OS locale automatically (Vietnamese, English, Japanese, Chinese, and more). Video titles default to the uploader's original; choose localized titles and descriptions in settings.
- **Plays through mpv** — your own `mpv.conf` settings are respected.
- **Yours to shape** — themes (dark, light, yuuka, Catppuccin Mocha, or your own JSON), custom fonts, rebindable keys, portable mode.

Press `F1` inside the app anytime to see all shortcuts.

---

## Install

**Linux / WSL:**

```bash
curl -fsSL https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh | bash
```

**Windows 10/11 (PowerShell):**

```powershell
irm -UseBasicParsing https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1 | iex
```

The installer downloads the latest release, verifies its checksum, and adds a `tuitube` command and an app-menu entry. In an interactive terminal, it asks whether to install, update, or uninstall, then offers optional components and shows a summary before making changes. Press Enter to accept the recommended choices. Open a new terminal and run `tuitube`.

**Requirements:** On Linux, install mpv first (`sudo pacman -S mpv` or `sudo apt install mpv`). The installer fetches yt-dlp and offers to install ffmpeg for merged high-resolution downloads. The Windows installer includes mpv and yt-dlp.

**Update or remove:**

```bash
tuitube --version      # show the installed version
tuitube --update       # fetch and install the newest release
tuitube --uninstall    # remove the app; your config and downloads are kept
```

`--update` and `--uninstall` were added in v0.1.1 and `--version` in v0.1.3.
On older installs where these options report `Unknown option`, update by
re-running the original install command — it upgrades in place, backs up the
previous install, and keeps your configuration.

<details>
<summary>Advanced: manual download, pinning, plugin install, offline inspection</summary>

Grab an archive directly from [GitHub Releases](https://github.com/TuiVibe/TuiTube/releases):

- **`tuitube-windows-x64-bundled.zip`** — everything included; extract and run `tuitube.exe`.
- **`tuitube-windows-x64.zip`** — slim; bring your own mpv and yt-dlp.
- **`tuitube-linux-x64.tar.gz`** — standalone `tuitube` and `tuitube.so` plugin. Install mpv and yt-dlp separately.

Both Windows archives include the SQLite DLL. If Linux reports `libsqlite3.so.0` missing during install, update, or launch, install `sqlite` on Arch or `libsqlite3-0` on Debian/Ubuntu, then retry.

Installer flags:

```bash
sh install.sh --version v0.1.8      # replace with the release tag you want
sh install.sh --install-plugin      # also install the mpv plugin
sh install.sh --install-ffmpeg --yes # install ffmpeg non-interactively
sh install.sh --yes                 # skip all prompts, accept defaults
```

You can fetch `install.sh` / `install.ps1` first and inspect them before running; see [docs/INSTALLER.md](docs/INSTALLER.md). The full installer reference — flags, prompts, custom directories, rollback behavior, troubleshooting — lives there too.

> **Windows unsigned-binary note:** release binaries are unsigned. SmartScreen: click *More info → Run anyway* (or `Unblock-File` the zip first). Windows 11 Smart App Control must be **Off** to run unsigned builds.

</details>

---

## Usage

Launch `tuitube` (or find it in your app menu), type a search, and press `Enter` to submit it. Select a result with the arrow keys, then press `Enter` to play the video or open its channel/playlist.

| Key | Action |
| :--- | :--- |
| `Enter` / double-click | Play video, or open channel/playlist |
| `Shift+Enter` | Play the whole playlist directly |
| `Ctrl+S` | Download video in the background |
| `Ctrl+F` / `Ctrl+R` / `Ctrl+H` | Favorites / subscription feed / watch history |
| `Ctrl+D` | Add or remove channel/playlist in Favorites |
| `/` or `Ctrl+L` | Jump to search |
| Right-click a video | Play/open, download, copy details, or manage history |
| `Alt+←` / `Backspace` | Back |
| `Ctrl+Q` | Quit |
| `F1` or `?` | Full shortcut list |

Use **Tab / Shift+Tab** to visit visible controls, results, detail actions and description links. **Enter / Space** activates a focused button; Enter opens a focused link. **F6 / Shift+F6** cycles Search, Results and Detail quickly. Configured bindings take precedence over the F6 and Shift+F10 defaults.

Use **Shift+F10** on results or detail to open the item menu, then arrows, Home/End and Enter/Space to choose an action. Escape dismisses it; Tab continues through the controls. Right-click also opens this menu, including playback in a new mpv window.

Favorites saves **channels and playlists**. On a video, **Favorite channel** saves its author’s channel. Use **Play playlist** for playback of an entire playlist.

Open **History** with **Ctrl+H** and type in the search bar to filter saved titles and channels. Clear the field to see all history. Right-click a video to mark it watched or remove it from local watch history. Use **Search YouTube** or **Ctrl+Enter** in the search field to switch back to online search.

Right-click detail text to copy a selected title or description fragment. Drag across wrapped text, then choose **Copy selection** or press `Ctrl+C`; the existing full-title and full-description copy actions remain available.

In TuiTube or its F12 mpv overlay, **Open mpv in new window** keeps the current video playing. Ordinary Play targets the usual window. **Autoplay** follows YouTube’s Up next choice in each window. Use the **Autoplay** button beside **Play**; the toggle applies immediately to videos playing in the current TuiTube instance and is remembered across restarts. Keep the originating TuiTube app or mpv host running. The overlay can stay hidden.

**SponsorBlock** marks sponsor boundaries on the mpv timeline and skips each sponsor segment once per playback by default. Rewind to watch a skipped segment. Set `"sponsorblock": "manual"` to skip with **F9** or `"sponsorblock": "off"` to disable the lookup. [Remap the skip key](docs/CONFIGURATION.md#sponsorblock-shortcut).


Downloads merge to a single file automatically when `ffmpeg` is installed; without it you still get one playable file from YouTube's muxed formats, commonly 360p.

### The mpv plugin

TuiTube also builds as a native mpv plugin — press `F12` inside mpv and the full YouTube browser appears as an overlay, playing videos in the mpv window you already have, with your `mpv.conf` in effect.

```bash
# Linux
cp ./tuitube.so ~/.config/mpv/scripts/tuitube.so

# Windows — create %APPDATA%\mpv\scripts\tuitube\ and copy tuitube.dll
# renamed to main.dll there, plus every DLL listed in PLUGIN-DEPS.txt, including tuitube-plugin.dll:
#   %APPDATA%\mpv\scripts\tuitube\main.dll
#   %APPDATA%\mpv\scripts\tuitube\<runtime DLLs>
```

The Windows subdirectory layout matters: mpv treats every `*.dll` directly in `scripts\`
as a plugin, so the dependency DLLs must live inside the `tuitube\` bundle folder instead.

Or ask the installer to do it: `sh install.sh --install-plugin` / `install.ps1 -InstallPlugin`. Bind a different toggle key in mpv's `input.conf`, e.g. `Tab script-message tuitube-toggle`.

---

## Configuration

Everything is optional — TuiTube works out of the box. To customize, edit `tuitube.json` (Linux `~/.config/tuitube/`, Windows `%APPDATA%\tuitube\`; a starter file ships with every archive):

| Key | What it does | Default |
| :--- | :--- | :--- |
| `language` | YouTube metadata language (`"vi"`, `"en"`, `"ja"`, …) | `"auto"` (OS locale) |
| `original_titles` | Show uploader-original video titles instead of locale-translated titles | `true` |
| `theme` | `"dark"`, `"light"`, `"yuuka"`, `"catppuccin-mocha"`, or `"custom"` | `"dark"` |
| `video_format` | Quality preference, e.g. `"720p"`, `"1080p60"` | `""` (1080p60) |
| `reuse_player` | Reuse the TuiTube-owned standalone mpv window for the next video | `true` |
| `download_dir` | Where `Ctrl+S` downloads go | system Downloads |
| `ytdlp_path` | Point at a custom/nightly yt-dlp if YouTube changes break playback | `""` (auto) |

Configuration options, custom themes, keybinding remapping, and yt-dlp lookup rules: **[docs/CONFIGURATION.md](docs/CONFIGURATION.md)**.

To use your YouTube session for Premium formats or paid channel videos, see [YouTube cookie setup](docs/CONFIGURATION.md#youtube-cookie-setup).

**Portable mode:** drop an empty `tuitube_portable_mode.txt` beside the binary. The standalone app stores config, favorites, history, thumbnail cache, and default downloads there. For the mpv plugin, only config, favorites, and history move into the plugin folder; cache and downloads stay in their standard user locations.

**Where things live:** config, favorites (`favlist.json`), and history (`history.sqlite3`) in the config directory above; thumbnails cached in `~/.cache/tuitube/thumbs` / `%LOCALAPPDATA%\tuitube\thumbs`. The standalone app and the mpv plugin share history when they use the same config directory. On upgrade, TuiTube imports the existing `history.json` once and keeps it as a backup.

---

## Building from source

For contributors and packagers. Requires a C17 compiler and the usual dev libraries (`cairo`, `pango`, `fontconfig`, `libcurl`, `yyjson`, `libjpeg`, `libpng`, and SQLite, plus Wayland bits on Linux — no `libmpv` needed even for the plugin).

<details>
<summary>Dependency install commands (Arch / Debian / Ubuntu / MSYS2)</summary>

**Arch Linux:**
```bash
sudo pacman -S gcc pkgconf wayland wayland-protocols libxkbcommon cairo pango fontconfig curl yyjson libjpeg-turbo libpng sqlite mpv yt-dlp wl-clipboard
```

**Debian / Ubuntu (24.04+):**
```bash
sudo apt install build-essential pkg-config libwayland-bin wayland-protocols \
  libwayland-dev libxkbcommon-dev libcairo2-dev libpango1.0-dev libfontconfig-dev \
  libcurl4-openssl-dev libjpeg-dev libpng-dev libsqlite3-dev mpv yt-dlp wl-clipboard
# On Debian 13+ / Ubuntu 25.04+, also install libyyjson-dev;
# on Ubuntu 24.04 LTS, build yyjson from https://github.com/ibireme/yyjson
```

**MSYS2 UCRT64 (Windows 10/11):**
```bash
pacman -S --needed make diffutils mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-binutils \
  mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-cairo mingw-w64-ucrt-x86_64-pango \
  mingw-w64-ucrt-x86_64-curl mingw-w64-ucrt-x86_64-yyjson \
  mingw-w64-ucrt-x86_64-libjpeg-turbo mingw-w64-ucrt-x86_64-libpng mingw-w64-ucrt-x86_64-sqlite3
```

</details>

```bash
make release   # ./tuitube + ./tuitube.so  (Windows: tuitube.exe + tuitube.dll)
make test      # offline unit tests, ASan/UBSan on Linux debug builds
make lint      # strict -Wall -Wextra -Wpedantic -Werror check
```

### How it's built

Two native targets from one C17 codebase: a Wayland client on Linux (`wl_shm`, fractional scaling, `text-input-v3` IME) and a Win32 app on Windows (DPI-aware, IMM32 IME) — plus the mpv C plugin sharing the same app core through a small backend abstraction. YouTube data comes from the InnerTube v1 API with an Atom RSS subscription feed; playback and downloads go through mpv/yt-dlp with a unified binary resolver. Rendering is Cairo/PangoCairo with a virtualized list, a 4-thread priority HTTP pool for thumbnails, and generation-cancelled async jobs.

Deep dives:

- **[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)** — module map and concurrency model
- **[docs/UPSTREAM_MAINTENANCE.md](docs/UPSTREAM_MAINTENANCE.md)** — where to fix things when YouTube changes break extraction
- **[docs/INSTALLER.md](docs/INSTALLER.md)** — installer internals, safety model, transactional rollback
- **[CONTRIBUTING.md](CONTRIBUTING.md)** — contribution guidelines

---

## Credits

- **[ikatube](https://chino-chan.gitlab.io/programs.html#s2)** by **chino-chan** — UX, layout, theme, and config inspiration.
- **[mpv](https://mpv.io/)** & **[yt-dlp](https://github.com/yt-dlp/yt-dlp)** — playback, stream extraction, and downloads.
- **C libraries:** Wayland, libxkbcommon, Cairo, Pango, Fontconfig, libcurl, yyjson, libjpeg-turbo, libpng, SQLite.
