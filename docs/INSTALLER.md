# TuiTube Installer Guide

For x86_64 Linux/WSL and Windows 10/11. Linux standalone requires Wayland.
For the quickest install, see the [README](https://github.com/TuiVibe/TuiTube#install).

## Quick Start

To inspect the installer before running it:

```sh
curl -fsSL -o /tmp/tuitube-install.sh https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh
less /tmp/tuitube-install.sh
bash /tmp/tuitube-install.sh
```

```powershell
$installer = Join-Path $env:TEMP 'tuitube-install.ps1'
Invoke-WebRequest -UseBasicParsing -Uri https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1 -OutFile $installer
Get-Content $installer
powershell -NoProfile -ExecutionPolicy Bypass -File $installer
```

Run in a terminal for prompts: Linux uses `/dev/tty`, Windows needs unredirected
console input/output. Enter accepts defaults; declining final confirmation, `q`
or EOF cancels. Without a prompt channel, unattended defaults apply.
The final review lists the app **Location**, **Command** path and selected
components, and confirms that user configuration, history and downloads are kept.
Windows distinguishes detected mpv from mpv supplied by the selected bundle.

<a id="interactive-prompts"></a>

## Default Locations

| Platform | App | Command |
| --- | --- | --- |
| Linux | `${XDG_DATA_HOME:-$HOME/.local/share}/tuitube` | `${XDG_BIN_HOME:-$HOME/.local/bin}/tuitube` |
| Windows | `%LOCALAPPDATA%\TuiTube` | `%LOCALAPPDATA%\TuiTube\bin\tuitube.cmd` |

Setup creates a launcher by default. Linux prints PATH advice; Windows changes
user PATH, so open a new shell. User config, history and downloads are retained.
The success output includes an immediate launch command. For app and plugin
controls, see [Configuration](CONFIGURATION.md#default-shortcuts-and-upgrading).

## Options

| Linux | Windows | Behavior |
| :--- | :--- | :--- |
| `--version <tag>` | `-Version <tag>` | Pin a release tag. |
| `--install-dir <dir>` | `-InstallDir <dir>` | Absolute app directory override. |
| `--bin-dir <dir>` | `-BinDir <dir>` | Absolute shim directory override. |
| `--with-ytdlp` | `-WithYtdlp` | Compatibility no-op; yt-dlp is installed when absent. |
| `--no-ytdlp` | `-NoYtdlp` | Skip yt-dlp and the Deno offer. Windows selects the slim archive and requires mpv on PATH. |
| `--install-mpv` | `-InstallMpv` | Opt into package-manager mpv installation; Linux also requires `--yes`. |
| `--install-ffmpeg` | `-InstallFfmpeg` | Opt into package-manager ffmpeg installation; requires `--yes` / `-Yes`. |
| `--install-deno --yes` | `-InstallDeno -Yes` | Install missing Deno. Both flags are required, even for a dry run. Incompatible with update, uninstall or skipping yt-dlp. |
| `--update` | `-Update` | Refresh TuiTube-managed dependencies and app files; never installs or upgrades system packages. |
| `--install-plugin` | `-InstallPlugin` | Copy the plugin into the user's mpv scripts directory. |
| `--uninstall` | `-Uninstall` | Remove installer-managed app/shim/PATH state. |
| `--dry-run` | `-DryRun` | Print planned actions without downloading archives or mutating files. |
| `--yes` | `-Yes` | Skip prompts and confirm non-interactive package-manager installation. |
| `--force` | `-Force` | Replace a non-managed install or conflicting plugin file after backup. |
| `--help` | `-Help` | Print usage and exit 0. |

`--yes` skips prompts; package installation and initial plugin installation still
require their explicit flags. Force backs up conflicts before replacement.

## Dependencies

| Dependency | Provisioning |
| --- | --- |
| mpv | Required first on Linux, or `--install-mpv --yes`. Windows normally bundles it. |
| yt-dlp | Reuse an existing copy; otherwise install into Linux's TuiTube config directory or from the Windows bundle. |
| Deno | Recommended for YouTube challenges. Setup checks PATH only. When prompted, press Enter to install Deno or choose **Skip for now**. |
| FFmpeg | Optional for merging high-quality downloads. Without it, select one muxed stream. Failed optional installation only warns. |

Updates refresh managed dependencies and plugins. A plain reinstall leaves
existing dependencies in place. Optional FFmpeg and Deno packages may require
elevation and stay installed after TuiTube rollback or removal.

Rerun setup at any time to add Deno. Linux uses pacman. Windows uses WinGet
or, if absent, Scoop. If the manager is unavailable or fails, TuiTube stays
installed. Follow the [manual Deno guide](https://docs.deno.com/runtime/getting_started/installation/).

<a id="design-notes-and-scope"></a>

## Manual archives and prerequisites

Get archives from [Releases](https://github.com/TuiVibe/TuiTube/releases).

| Archive | Contents / requirements |
| --- | --- |
| `tuitube-linux-x64.tar.gz` | App and plugin; needs mpv, yt-dlp and system libraries. |
| `tuitube-windows-x64.zip` | Slim app/plugin with runtime DLLs; provide mpv and yt-dlp. |
| `tuitube-windows-x64-bundled.zip` | Also includes mpv and yt-dlp. |

Linux installer tools: sh/bash, curl or wget, tar, awk, and sha256sum or shasum.
All archives omit Deno. Put it on PATH or place `deno.exe` beside the selected
`yt-dlp.exe` on Windows. Check [runtime and solver setup](CONFIGURATION.md#youtube-runtime)
and [yt-dlp lookup order](CONFIGURATION.md#exact-yt-dlp-lookup-order).

## Plugin Installation

Use `--install-plugin` / `-InstallPlugin`, or install manually:

| Platform | Manual layout |
| --- | --- |
| Linux | Copy `tuitube.so` to `${XDG_CONFIG_HOME:-$HOME/.config}/mpv/scripts/`. |
| Windows | Create `%APPDATA%\mpv\scripts\tuitube\`; rename `tuitube.dll` to `main.dll`, then copy `tuitube-plugin.dll` and all `PLUGIN-DEPS.txt` runtime DLLs beside it. |

Keep Windows dependency DLLs inside that bundle, outside flat `scripts\`.
Managed plugins refresh during updates. Unmanaged plugins require Force; Linux
symlinks are left untouched. Close mpv if Windows reports locked files.
Uninstall removes managed plugins; manual plugins need manual removal.

## Updates and Pinning

```sh
tuitube --update           # latest stable
tuitube --update v0.2.1    # exact tag, including prereleases
tuitube --uninstall        # remove managed install
```

Alternatively run the downloaded installer with `--version <tag>` / `-Version <tag>`.
For interrupted/conflicting installs, rerun it with `--force --yes` / `-Force -Yes`.
Inspect the reported backups if repair fails. Older apps with unknown options can
be updated by rerunning the original installer.

<a id="uninstall"></a>
<a id="transaction-and-safety"></a>

Archives are checksum-verified, staged and smoke-tested before replacement;
trust still depends on the source. Failures attempt rollback. Uninstall uses
`.tuitube-install.json` and preserves unrelated files/modified launchers. A missing
or corrupt manifest blocks destructive removal.

## Rolling back watch history

Before downgrading to a JSON-history version, close both clients and back up
`history.sqlite3` and `history.json`. The retained JSON lacks newer plays. Open a
database copy in a [SQLite CLI](https://www.sqlite.org/cli.html) with JSON support
and export to a new temporary path:

```text
.mode json
.once history-export.json
SELECT video_id, title, original_title, author, author_id,
       duration_text, thumbnail_url, watched_at
FROM watch_history
ORDER BY recency DESC;
```

`.once` writes UTF-8 without shell redirection encoding changes. Replace an empty
output file with `[]`. Validate the JSON and test it as `history.json` in a temporary
profile with the older app before replacing the active file. Keep both backups.
Upgrades import legacy JSON automatically without changing the backup; close and
update both app and plugin together.

## Troubleshooting

| Problem | Action |
| --- | --- |
| Missing mpv | Install it using the printed package command. |
| Playback keeps loading | Follow [Quick Recovery](CONFIGURATION.md#quick-recovery-when-youtube-breaks-distro-yt-dlp) to check which yt-dlp copy mpv uses and resolve runtime errors. |
| Missing `libsqlite3.so.0` | Install `sqlite` (Arch) or `libsqlite3-0` (Debian/Ubuntu). |
| Checksum mismatch | Delete the partial download and retry; do not bypass verification. |
| Install/plugin conflict | Inspect it before using Force or moving it aside. |
| Command unavailable | Follow PATH advice or open a new Windows shell. |
| Windows blocks unsigned binaries | Follow [Microsoft guidance](https://support.microsoft.com/windows/what-is-smart-app-control-285ea03d-fa88-4d56-882e-6698afdb7003) and device policy; execution-policy flags do not bypass binary trust. |

<a id="output-and-color"></a>

`TUITUBE_INSTALLER_COLOR` accepts `auto`, `always` or `never` (PowerShell uses
`$env:TUITUBE_INSTALLER_COLOR`). Invalid values exit 2.

<a id="verification"></a>

For installer development checks, see
[Contributing](https://github.com/TuiVibe/TuiTube/blob/main/CONTRIBUTING.md#before-opening-a-pull-request).
