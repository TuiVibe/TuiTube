**Watch YouTube without a browser** — a lightweight, pure-C17 client for **Linux (Wayland)** and **Windows**, as a standalone desktop app or a native `mpv` plugin.

### One-Line Install
**Linux / WSL (`x86_64`):**
```bash
curl -fsSL https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh | bash
```
**Windows 10/11 (`x86_64` PowerShell):**
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -Command "irm https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1 | iex"
```

### What's New in v0.1.1

- **`tuitube --update` / `tuitube --uninstall`** — update or remove TuiTube straight from the app; no need to remember the install one-liner.
- **Smarter Windows installs** — if you already have `yt-dlp` on your PATH, the installer reuses it instead of dropping a duplicate beside `tuitube.exe` (and never touches it on uninstall).
- **Interactive installer prompts** — the installer now asks a few yes/no questions (mpv plugin, app-menu entry) with sane defaults before changing anything; `--yes` / `-Yes` still skips them for automation.
- **App-menu entries** — TuiTube now appears in your Linux application launcher (rofi/GNOME/KDE search) and the Windows Start Menu automatically.
- **Downloads that actually merge** — when `ffmpeg` is installed, high-quality `Ctrl+S` downloads are merged into a single file via `--ffmpeg-location`; without it you get one playable muxed file instead of orphaned `.f137`/`.f251` fragments.
- **Garbled filenames fixed** — non-ASCII (e.g. Vietnamese) filenames in the download "Saved: …" status now render correctly on Windows.

Plus the v0.1.0 feature set: original (untranslated) video titles & descriptions, clickable description links, relative publish age in list rows, localized UI following your OS language, subscription feed, favorites, watch history, and background downloads.

### Included Bundles
- **`tuitube-windows-x64-bundled.zip`** — all-in-one Windows bundle (`tuitube.exe`, `tuitube.dll`, runtime DLLs, `mpv.exe`, `yt-dlp.exe`); extract and run.
- **`tuitube-windows-x64.zip`** — slim Windows bundle; bring your own `mpv` & `yt-dlp`.
- **`tuitube-linux-x64.tar.gz`** — standalone `tuitube` + `tuitube.so` plugin; bring your own `mpv` & `yt-dlp`.
- **`SHA256SUMS.txt`** — checksums for all archives.

> [!NOTE]
> **Runtime dependencies for slim/manual installs:** install mpv + yt-dlp (+ optional ffmpeg) with your package manager — `winget install shinchiro.mpv yt-dlp.yt-dlp Gyan.FFmpeg`, `scoop install mpv yt-dlp ffmpeg`, `sudo pacman -S mpv yt-dlp ffmpeg`, or `sudo apt install mpv yt-dlp ffmpeg` — or drop the binaries beside `tuitube` or in its config directory. See [docs/CONFIGURATION.md](https://github.com/TuiVibe/TuiTube/blob/main/docs/CONFIGURATION.md) for lookup order and the `"ytdlp_path"` override.

> **Windows unsigned-binary note:** release binaries are unsigned. SmartScreen: click *More info → Run anyway* (or `Unblock-File` the zip first). Windows 11 Smart App Control must be **Off** to run unsigned builds.

