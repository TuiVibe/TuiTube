# TuiTube

![TuiTube](assets/branding/banner.svg)

**Watch YouTube without a browser** — a fast, lightweight desktop client for Linux (Wayland) and Windows, written in pure C. No Electron, no Qt, no GTK: a small native window for browsing and playback.

Use it as a **standalone app**, or as an **mpv plugin** that puts YouTube search inside the mpv player you already use.

![TuiTube showing YouTube search results and video details in the dark theme](assets/screenshots/search-and-details-dark.png)

---

## Why TuiTube?

- **Search, browse, and play YouTube** — videos, channels, playlists, and live streams, with sort/type/live filters.
- **Your subscriptions, your way** — favorite channels and playlists, an account-free subscription feed, and local watch history.
- **Browse in your language** — YouTube results follow your locale; original titles and descriptions are resolved best-effort. The app UI is English.
- **Play and download** — mpv playback, optional Autoplay and SponsorBlock, and background downloads with `Ctrl+S`.
- **Yours to shape** — built-in or custom themes, fonts, keybindings, and portable mode.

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

The installer downloads the latest stable release, verifies its archive checksum,
and creates a `tuitube` command and app-menu entry by default. Open a new terminal
and run `tuitube`. Linux needs mpv installed first; yt-dlp is fetched when absent.
Windows defaults to an archive bundling mpv and yt-dlp. FFmpeg is optional for
merging higher-quality downloads. Linux standalone needs a Wayland session;
WSL also needs a working Wayland display such as WSLg.

See the [installer guide](docs/INSTALLER.md) for manual downloads, plugin setup,
pinning and recovery.

```sh
tuitube --version      # show the installed version
tuitube --update       # install the newest stable release
tuitube --uninstall    # remove managed files; keep config and downloads
```

Manual archives are available from [GitHub Releases](https://github.com/TuiVibe/TuiTube/releases).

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



### The mpv plugin

With the plugin installed, press `F12` inside mpv to browse YouTube as an overlay
and play in the host window. Your mpv configuration remains in effect, with
TuiTube's explicit playback preferences applied when set.
See [plugin installation](docs/INSTALLER.md#plugin-installation) for the installer
option and the required Linux/Windows bundle layout.

---

## Configuration

Open **Settings** from the toolbar or with `Ctrl+,` when unbound. Preview changes,
then review and save them. For advanced preferences, edit `tuitube.json`.

The [configuration reference](docs/CONFIGURATION.md) covers every key and default,
lookup/storage paths, themes, remapping, and portable mode.
For authenticated extraction, see [YouTube cookie setup](docs/CONFIGURATION.md#youtube-cookie-setup).

## Building from source

See [CONTRIBUTING.md](CONTRIBUTING.md#building-from-source) for C17 dependencies,
platform build recipes, verification, and release procedures.

### How it's built

A shared C17 application core serves native Wayland and Win32 windows and an mpv
plugin. Read the [architecture guide](docs/ARCHITECTURE.md) for module and ownership
boundaries, or [upstream maintenance](docs/UPSTREAM_MAINTENANCE.md) to diagnose
YouTube extraction changes.

---

## Credits

- **[ikatube](https://chino-chan.gitlab.io/programs.html#s2)** by **chino-chan** — UX, layout, theme, and config inspiration.
- **[mpv](https://mpv.io/)** & **[yt-dlp](https://github.com/yt-dlp/yt-dlp)** — playback, stream extraction, and downloads.
- **C libraries:** Wayland, libxkbcommon, Cairo, Pango, Fontconfig, libcurl, yyjson, libjpeg-turbo, libpng, SQLite.
