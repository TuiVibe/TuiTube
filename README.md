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

**Linux x86-64 / WSL** (Wayland or WSLg for the standalone app)

Install mpv first. The installer downloads yt-dlp if it’s missing.

```bash
curl -fsSL https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh | bash
```

<details>
<summary>Dependencies</summary>

**Arch Linux**

```bash
sudo pacman -S --needed mpv yt-dlp curl wl-clipboard wayland libxkbcommon \
  cairo pango fontconfig glib2 libjpeg-turbo libpng sqlite
```

**Ubuntu**

```bash
sudo apt update && sudo apt install mpv yt-dlp curl wl-clipboard \
  libwayland-client0 libwayland-cursor0 libxkbcommon0 libpangocairo-1.0-0 \
  libjpeg-turbo8 libsqlite3-0
```

FFmpeg is optional for merging higher-quality downloads. We recommend
[Deno](docs/INSTALLER.md#dependencies) to help yt-dlp solve YouTube challenges.

</details>

**Windows 10/11 (PowerShell):**

```powershell
irm -UseBasicParsing https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1 | iex
```

Windows defaults to an archive bundling mpv and yt-dlp.

The installer downloads the latest stable release, verifies its archive checksum,
and creates a `tuitube` command and app-menu entry by default. Open a new terminal
and run `tuitube`.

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

Open TuiTube from your app menu or run `tuitube` in a terminal. Type a search
or paste a YouTube URL and press `Enter`. Use the arrow keys to select a result,
then press `Enter` to play a video or open a channel or playlist.

While a video plays, right-click another video or press `Shift+F10` and choose
**Play Next**. This targets the window shown in **Now playing**, even while
you browse elsewhere. Choosing B then C during A gives A → C → B. You can
use mpv’s Previous and Next with Autoplay off. This works in the app and F12
overlay for single videos started by TuiTube on compatible mpv 0.42+ releases.

On a channel page, choose **Search this channel** to search its videos.
Press `Ctrl+Enter` in that field to search all of YouTube with the same query.
On the **Videos** tab, you can sort by **Newest**, **Popular**, or **Oldest**.

Press `F1` or `?` to see your current shortcuts. The
[configuration guide](docs/CONFIGURATION.md#default-shortcuts-and-upgrading)
lists the defaults and explains how to change them.

### The mpv plugin

After [installing the plugin](docs/INSTALLER.md#plugin-installation), press
`F12` in mpv to show or hide TuiTube. Videos play in the same mpv window.

---

## Configuration

Open **Settings** from the toolbar or with `Ctrl+,`. Preview changes,
then review and save them. For advanced preferences, edit `tuitube.json`.

The [configuration reference](docs/CONFIGURATION.md) covers every key and default,
lookup/storage paths, themes, remapping, and portable mode.
The [complete example](examples/tuitube.json) is also the release starter; merge
the keys you need into your existing file.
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
