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

### What's New in v0.1.5

- **Independent mpv windows and YouTube Autoplay.** Open a video in a new mpv window from TuiTube or the F12 overlay. With Autoplay enabled, each window independently follows YouTube's Up next.
- **Windows mpv plugin repair.** Updates migrate installer-managed flat DLLs into the `scripts\tuitube` bundle. The installer preserves user-added files and can restore the previous plugin files if the update fails.
- **Linux installer repair.** A same-version update fetches the verified archive again if the installed executable cannot report its version.
- **Bounded thumbnail storage.** TuiTube trims the thumbnail cache to 64 MiB at startup and checks its size periodically while running.

### What's New in v0.1.4

- **Play whole playlists in your player** — a new *Play Playlist* button (plus context-menu entry and bindable `play_playlist` key) sends the full playlist to mpv instead of a single video. YouTube Mixes (`RD…`/`OL…`/`UL…` ids), which are unviewable in browsers and yt-dlp alike, are routed through seeded watch URLs so they play through too.
- **Playlist playback starts faster** — expansion is capped at 100 entries (~5 hours of continuous playback). Endless auto-generated Mixes otherwise paginated through dozens of serial requests for 12+ seconds before the first frame.
- **Nearly half the download size** — release binaries are built with size-optimized compiler/linker flags: the Linux app shrank from 536KB to 288KB (−46%) and the mpv plugin from 494KB to 254KB (−49%), with Windows builds shrinking similarly. Same features, same runtime memory.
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

