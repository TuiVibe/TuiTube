**Watch YouTube without a browser** — a lightweight, pure-C17 client for **Linux (Wayland)** and **Windows**, as a standalone desktop app or a native `mpv` plugin.

### One-Line Install
**Linux / WSL (`x86_64`):**
```bash
curl -fsSLo /tmp/tuitube-install.sh https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh
bash /tmp/tuitube-install.sh
```
**Windows 10/11 (`x86_64` PowerShell):**
```powershell
$installer = Join-Path $env:TEMP 'tuitube-install.ps1'
Invoke-WebRequest -UseBasicParsing -Uri https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1 -OutFile $installer
powershell -NoProfile -ExecutionPolicy Bypass -File $installer
```

### What's New in v0.1.3

- **YouTube Mix playlists play again** — Mixes (`RD…` ids) failed YouTube's playlist API with an "unviewable playlist" error and showed up empty. TuiTube now falls back to yt-dlp for system-generated playlists, so Mixes load with their `Mix - …` title and play through. Playlists that are genuinely gone surface the server's error (private/deleted) instead of silently showing nothing.
- **Installers verify the running build** — after staging and after the app swap, both installers require the binary to report the resolved release tag. Pre-`--version` builds remain compatible only when their help advertises `--update` and `--uninstall`.
- **Same-version reinstall repairs stale files** — if the manifest says a release is installed but the binary reports a different version, the installer re-downloads and replaces the app tree instead of reporting success.
- **`tuitube --version`** — support reports can now identify the running build directly. On Windows, `--version` / `--help` output lands in your pipe or file as expected instead of vanishing into a hidden console.
- **Download-then-run install commands** — the README and release notes fetch the installer completely before executing it, avoiding partial-script execution on a dropped stream.

If an upgrade was interrupted, run the current installer with `--force --yes`; your
configuration and downloads are preserved. See `docs/INSTALLER.md` for the recovery
commands.

### What's New in v0.1.2

- **App icons everywhere** — Linux desktop entries and Windows Start Menu shortcuts now use the TuiTube logo instead of a generic icon.
- **ffmpeg install prompt** — when ffmpeg is missing, the installer offers to install it (default Yes) so `Ctrl+S` downloads can merge high-resolution video and audio. `--install-ffmpeg --yes` / `-InstallFfmpeg -Yes` is the non-interactive opt-in.
- **Accurate download fallback** — without ffmpeg, TuiTube now explicitly requests YouTube's best single-file muxed format and shows `(no ffmpeg; often 360p)` in the status bar instead of silently producing a lower-quality file.
- **Ownership-aware `tuitube --update`** — update mode checks whether yt-dlp, mpv, and ffmpeg are TuiTube-managed, package-manager-managed, external, or missing. It prompts before updating a managed yt-dlp and never invokes a package manager or requires root.
- **Reusable mpv window** — TuiTube can reuse its own mpv instance for the next video through JSON IPC, reducing window churn while leaving user-owned mpv/VLC instances untouched.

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

