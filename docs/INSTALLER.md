# TuiTube Installer Guide

This document is the operational guide and implementation summary for `install.sh`
(Linux/WSL) and `install.ps1` (Windows). The one-line commands are in the README;
this page explains behavior, safety boundaries, and verification.

## Quick Start

Linux/WSL x86_64:

```bash
curl -fsSL https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh | bash
```

Windows 10/11 x86_64:

```powershell
irm -UseBasicParsing https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1 | iex
```

Both scripts are safe to pipe. `install.sh` keeps every action inside a function with a
single `main "$@"` call at the end, so a truncated download fails to parse instead of
running half an install. `install.ps1` is even safer: `irm` buffers the entire script in
memory before `iex` parses it — a dropped connection produces no output at all, so
nothing executes. Prompts never come from the pipe: `install.sh` reads `/dev/tty`, and
`install.ps1` reads `[Console]::In`, so interactive installs work normally. When piped,
`install.ps1` does not terminate the host console (it sets `$LASTEXITCODE` instead of
calling `exit`), since a bare `exit` inside `iex` would close the user's window. Both
scripts resolve the newest eligible stable release, verify the archive against
`SHA256SUMS.txt`, stage beside the destination, smoke-test, and only then swap the app
into place.

Prefer inspecting first:

```bash
curl -fsSL -o /tmp/tuitube-install.sh https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh
less /tmp/tuitube-install.sh
bash /tmp/tuitube-install.sh
```

On Windows, inspect `$env:TEMP\tuitube-install.ps1` before running it.

## Default Locations

| Platform | App directory | Command shim |
| :--- | :--- | :--- |
| Linux/WSL | `${XDG_DATA_HOME:-$HOME/.local/share}/tuitube` | `${XDG_BIN_HOME:-$HOME/.local/bin}/tuitube` symlink |
| Windows | `%LOCALAPPDATA%\TuiTube` | `%LOCALAPPDATA%\TuiTube\bin\tuitube.cmd` plus user PATH entry |

Both installers create an application entry by default:
- Linux: `${XDG_DATA_HOME:-$HOME/.local/share}/applications/tuitube.desktop` (visible in rofi, GNOME, KDE, and other XDG app menus).
- Windows: `%APPDATA%\Microsoft\Windows\Start Menu\Programs\TuiTube.lnk` (visible in Start Menu search).
Interactive installs may decline the entry. Uninstall removes the entry only when it is still installer-managed and unmodified.

The installer never edits shell rc files. On Linux it prints the exact `export PATH=...`
line when the shim directory is not already on PATH. On Windows it edits only the user
PATH, never the machine PATH, and broadcasts `WM_SETTINGCHANGE`; open a new shell afterward.

## Options

| Linux | Windows | Behavior |
| :--- | :--- | :--- |
| `--version <tag>` | `-Version <tag>` | Pin a release tag. |
| `--install-dir <dir>` | `-InstallDir <dir>` | Absolute app directory override. |
| `--bin-dir <dir>` | `-BinDir <dir>` | Absolute shim directory override. |
| `--with-ytdlp` | `-WithYtdlp` | Compatibility no-op; yt-dlp is installed when absent. |
| `--no-ytdlp` | `-NoYtdlp` | Skip yt-dlp. Windows selects the slim archive and requires mpv on PATH. |
| `--install-mpv` | `-InstallMpv` | Opt into package-manager mpv installation; Linux also requires `--yes`. |
| `--install-ffmpeg` | `-InstallFfmpeg` | Opt into package-manager ffmpeg installation; requires `--yes` / `-Yes`. |
| `--update` | `-Update` | Refresh TuiTube-managed dependencies and app files; never installs or upgrades system packages. |
| `--install-plugin` | `-InstallPlugin` | Copy the plugin into the user's mpv scripts directory. |
| `--uninstall` | `-Uninstall` | Remove installer-managed app/shim/PATH state. |
| `--dry-run` | `-DryRun` | Print planned actions without downloading archives or mutating files. |
| `--yes` | `-Yes` | Skip prompts and confirm non-interactive package-manager installation. |
| `--force` | `-Force` | Replace a non-managed install or conflicting plugin file after backup. |
| `--help` | `-Help` | Print usage and exit 0. |

## Interactive Prompts

On a real interactive terminal, a normal install prints a short welcome before any
download or mutation and asks numbered-choice questions with safe defaults. Pressing
Enter always selects option 1:

```text
TuiTube installer

Install location: <app directory>
Choose an action and review the plan before continuing.
Press Enter to accept the first option; enter q to cancel.
yt-dlp will be installed if it is missing.
A desktop app entry can be created.

Choose your operation:
  1) Install/Reinstall (recommended)
  2) Update
  3) Uninstall
Choose [1-3, Enter=1]:
```

The first question is the **operation menu**, shown only when no mode flag was passed.
Choosing **Update** or **Uninstall** behaves exactly as if `--update` / `-Update` or
`--uninstall` / `-Uninstall` had been passed on the command line; passing one of those
flags skips the menu entirely.

In **install mode** the installer then asks, skipping any question whose precondition
does not apply:

1. **mpv plugin** — only when mpv is available (Linux: on PATH; Windows: on PATH or
   supplied by the bundled archive) and the manifest does not already record an
   installer-managed plugin. `mpv was found. Install the TuiTube plugin to browse YouTube inside mpv?` — default is **Install (recommended)**; the alternative is `Skip for
   now`. `--install-plugin` / `-InstallPlugin` skips this question and means Install.
2. **ffmpeg** — only when `ffmpeg` is missing and a supported package manager is
   available. `Install ffmpeg to enable higher-quality video downloads?` — default is
   **Install (recommended)**. Skipping may limit download quality. Choosing Install
   is explicit consent to run the package manager; choosing No continues without ffmpeg.
3. **App entry** — Linux asks `Create a desktop app entry for TuiTube?`; Windows asks
   `Create a Start Menu shortcut for TuiTube?`. Default is
   **Yes**. Choosing No skips creation but does not remove an existing managed entry
   and does not drop manifest ownership of it. The question is not asked at all when a
   managed entry already exists (reinstall keeps it as-is).

In **update mode**, the installer refreshes TuiTube and offers to refresh components
it already manages:

4. **yt-dlp** — `Update TuiTube-managed yt-dlp? (<current> -> <latest>)`, default
   **Yes (recommended)**, when an update is available.
5. **mpv plugin** — `Update the TuiTube-managed mpv plugin?`, default
   **1) Yes (recommended)**. Choose **2) No** to keep the installed plugin and
   continue updating TuiTube. `--install-plugin` / `-InstallPlugin` selects Yes
   directly.

On Linux, a plugin path that is a symlink (for example, to a development build) is
left untouched. To keep using that build, decline the plugin refresh. To install
the release plugin, move the symlink aside first and rerun the installer.

Finally, every path ends with an aligned summary and the proceed confirmation:

```text
Installation summary:
  Operation       Install
  mpv plugin      Install
  ffmpeg          Skip
  Desktop entry   Yes

Proceed with installation?
  1) Yes  (recommended)
  2) No, cancel
```

```text
Update summary:
  Operation       Update
  yt-dlp          Yes (2025.12.01 -> 2026.01.01)
  mpv plugin      Yes

Proceed with update?
```

The summary shows the choices that apply to the selected operation. Windows uses
`Start Menu shortcut` in place of `Desktop entry`. Choosing No at the proceed
confirmation, or entering `q`, `quit`, `cancel`, or EOF at any prompt, prints
`Installation cancelled; nothing was changed.` and exits 0 before downloads, temp
directories, manifest work, or installation changes. Invalid input is re-asked up to
five times. Ctrl+C uses the normal POSIX interrupt path and exits 130 without applying
partial choices.

Prompting is skipped in explicit non-interactive modes: `--yes` / `-Yes`, `--dry-run` /
`-DryRun`, `--uninstall` / `-Uninstall`, and `--help` / `-Help`. `--yes` / `-Yes` means
"skip prompts and accept recommended defaults" and is also the consent flag required by
`--install-mpv` / `-InstallMpv` and `--install-ffmpeg` / `-InstallFfmpeg`; it does not
install either package without its explicit flag. On a fresh unattended install, use
the plugin flag to opt in. Unattended updates refresh a managed plugin by default.
When no prompt channel is available, the installer prints
`Non-interactive input; using recommended defaults.` once as a warning and proceeds.

Linux prompts use `/dev/tty`, not stdin, so `curl ... | bash` can still prompt when run
from a terminal. If `/dev/tty` is unavailable or neither stdout nor stderr is a terminal,
the installer falls back to the defaults. Windows has no equivalent safe prompt channel
for `irm ... | iex`, so that one-liner normally falls back to non-interactive defaults;
download `install.ps1` and run it from a PowerShell console to answer prompts.

## Dependencies

- `mpv`: required on Linux before install. If missing, the installer prints distro
  commands and exits. `--install-mpv --yes` opts into package-manager installation.
  Windows defaults to the bundled archive, which supplies `mpv.exe`; no PATH mpv is required.
- `yt-dlp`: Linux downloads the official `yt-dlp_linux` into the TuiTube config directory
  when no usable copy exists, after checksum verification. Windows uses the bundled
  `yt-dlp.exe` beside `tuitube.exe` only when no usable copy exists: an installer-managed
  copy wins first, then a `yt-dlp.exe` dropped into the install directory, then a `yt-dlp`
  on PATH. A PATH copy is reused in place and never replaced or duplicated; when it is
  reused, the bundled `yt-dlp.exe` is dropped from the staged archive so no second copy
  lands beside `tuitube.exe` (the bundled `mpv.exe` is always installed).
- `ffmpeg`: optional; the interactive installer asks before installing it, defaulting to
  Yes. `--install-ffmpeg --yes` / `-InstallFfmpeg -Yes` is the non-interactive opt-in.
  A failed ffmpeg install warns but does not fail the TuiTube install.
  When ffmpeg is discoverable, TuiTube passes `--ffmpeg-location` to yt-dlp so
  high-resolution downloads are merged into one file; without ffmpeg, downloads fall back
  to a single muxed (lower-quality) stream instead of leaving unmerged `.f*` fragments.

Plain reinstall does not update dependencies. `tuitube --update` is ownership-aware:
it prompts before updating a TuiTube-managed yt-dlp, prints a skip line and command for
package-manager-managed yt-dlp, and leaves external copies untouched. It never invokes a
package manager or requires root.

## Transaction and Safety

1. Detect platform, architecture, tools, destination writability, PATH conflicts, and
   `mpv` policy before mutation. Interactive installs then show the welcome and prompt
   choices before any download or mutation.
2. Download the checksum file and archive into an installer-owned temp directory.
3. Verify the archive checksum before extraction or execution.
4. Extract into a staging directory beside the app directory; reject absolute paths,
   `..` traversal, duplicate entries, symlinks, and unexpected top-level names.
5. Run `--help` smoke tests in staging and after the swap.
6. Move an existing install to a sibling backup, rename the staged tree into place,
   then create/repair the shim, PATH entry, and application entry when enabled.
7. Write `.tuitube-install.json` only after the app swap, shim, launcher handling, and
   smoke checks succeed.
8. On failure, restore the previous app, shim, PATH value, and managed yt-dlp/plugin
   state. Print the backup path if automatic recovery is incomplete.

The installer never deletes user config/state:

- `~/.config/tuitube` / `%APPDATA%\tuitube`
- favorites, history, downloads, thumbnail cache
- unmanaged files inside the app directory (moved to `*.preserved.<timestamp>` on uninstall)

## Rolling back watch history

Prebuilt Linux releases use the system SQLite runtime library (`sqlite` on Arch and `libsqlite3-0` on Ubuntu). Windows releases bundle it, including for the mpv plugin.

If you need to downgrade to a version that writes `history.json`, close both clients and back up `history.sqlite3` and the retained `history.json` first. The retained JSON only contains plays from before the upgrade. Export the current database as a UTF-8 JSON array using the following query in a SQLite client.

```sql
SELECT video_id, title, original_title, author, author_id,
       duration_text, thumbnail_url, watched_at
FROM watch_history
ORDER BY recency DESC;
```

Use `[]` for an empty result. Save the export as `history.json` in a temporary test profile and open that profile with the older version. Confirm that plays recorded after the upgrade are present and in order. Once verified, copy the export to the active profile as `history.json` and start the downgraded app and plugin.

## Plugin Installation

Initial plugin installation is opt-in.

- Linux target: `${XDG_CONFIG_HOME:-$HOME/.config}/mpv/scripts/tuitube.so`
- Windows target: `%APPDATA%\mpv\scripts\tuitube\main.dll` plus archive runtime DLLs in the same folder (an mpv script-bundle subdirectory, so mpv auto-loads exactly one plugin and never scans the dependency DLLs)

Linux and Windows offer to refresh a managed plugin during updates. Windows reinstalls
refresh it automatically. On Windows, migration moves legacy managed files out of
`mpv\scripts` and installs the bundle in `mpv\scripts\tuitube`. It saves an
unmanaged flat `tuitube.dll` under an inactive `.bak.<id>` name and leaves other
unowned DLLs alone. If a running mpv process locks a plugin file, close mpv and
retry. The installer reports the affected path.

Existing unmanaged plugin files are not overwritten unless `--force` / `-Force` is used;
the previous file is backed up first. Uninstall removes plugin files only when the manifest
records them as managed. A hand-installed plugin predating the manifest is left alone.

There is no plugin-only uninstall flag. Either run full `--uninstall` (managed plugin
only) or remove the plugin file manually.

## Updates and Pinning

Run `tuitube --update` to update to the newest eligible stable release. To update to
a specific release or prerelease, pass its exact tag.

```sh
tuitube --update v0.1.7-1
```

Older TuiTube builds can pin the installer directly with `--version v0.1.7-1` on
Linux or `-Version v0.1.7-1` on Windows. Both update and uninstall invoke the
platform installer and download it when a local copy is unavailable.

On Linux, a same-version run can skip the archive when the installed executable
successfully reports the requested tag with `tuitube --version`. That path still repairs
the shim and preserves manifest ownership. If the local version check fails or reports
a different tag, the installer fetches and verifies the archive again, including for
a pinned release.

On Windows, a same-version run skips the download when the installed executable
reports the requested tag and any requested plugin has a complete managed source
inventory. Otherwise the installer downloads and verifies the release archive.
User files in the app directory are carried forward. When forced replacement
displaces a user file or a manual installation, the installer reports the
recovery directory next to the app. Plugin force backups sit beside their
original files.

The published `v0.1.2` archive predates `tuitube --version`. Once the archive checksum
is verified, the installer can accept a legacy executable when its help advertises
both `--update` and `--uninstall`. An executable that fails both the version and legacy
smoke checks exits the installer with code 8.

If a machine still runs an older binary after an interrupted upgrade, recover it with the
command below — `bash -s --` forwards flags through the pipe. `--force` replaces the
stale app tree after backing it up, and `--yes` skips prompts; configuration and
downloads are preserved.

```bash
curl -fsSL https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh | bash -s -- --force --yes 2>&1 | tee /tmp/tuitube-install.log
echo "exit=${PIPESTATUS[1]}"
hash -r
tuitube --version
```

Windows PowerShell recovery keeps the download-first form: piped `iex` cannot forward
`-Force -Yes`, and recovery is exactly when you want the script on disk for retries:

```powershell
$installer = Join-Path $env:TEMP 'tuitube-install.ps1'
Invoke-WebRequest -UseBasicParsing -Uri https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1 -OutFile $installer
powershell -NoProfile -ExecutionPolicy Bypass -File $installer -Force -Yes
```

`tuitube --update` additionally checks dependency ownership. A TuiTube-managed yt-dlp is
prompted for update when upstream changed (default Yes); a package-manager-managed copy is
reported with the command to run and is never modified; external copies are left alone.
Update mode never installs or upgrades system packages, including missing dependencies.

The embedded stable fallback (`v0.1.6`) is used when neither the releases API nor the Atom feed yields a stable tag. The Atom fallback skips hyphenated tags because the release workflow marks them as prereleases.

## Uninstall

```bash
./install.sh --uninstall
./install.sh --uninstall --dry-run
```

```powershell
.\install.ps1 -Uninstall
.\install.ps1 -Uninstall -DryRun
```

Uninstall uses the manifest, not filename guessing. It refuses destructive deletion when
the manifest is missing or corrupt, and preserves unrelated PATH/shim state. The desktop
launcher entry is removed only when the manifest records it as managed and the file still
matches the generated content (Linux) or still targets the installed executable (Windows).

## Output and Color

Progress lines use stage prefixes:

```text
[check] [download] [verify] [install] [rollback] [warn] [error] [success]
```

The entire `[success]` line is green without bold and has a blank line before it so the
completed result is easy to distinguish from the installation details above. Other
prefixes retain their stage colors. On interactive terminals the prefixes are colored. Color is disabled when output is
redirected, `TERM=dumb`, or `NO_COLOR` is set. Override with:

```bash
TUITUBE_INSTALLER_COLOR=auto|always|never
```

The same variable works in PowerShell. An invalid value exits 2.

After a successful install or update, one green `[success]` line identifies whether the
app was installed, updated, reinstalled, or already current. A compact result block shows
the install location, command path, and managed app-menu/Start Menu shortcut when
available, followed by platform-specific launch instructions and the app's update and
uninstall commands. A successful app installation may still include a separate `[warn]`
line when optional ffmpeg is unavailable. The app success line is emitted only after the
installer completes its required smoke checks, integration work, and manifest write.

Example Linux result (the app-menu row appears only when a managed entry exists):

```text
[success] TuiTube updated successfully: v0.1.9 -> v0.2.0.
  Location  /home/alex/.local/share/tuitube
  Command   /home/alex/.local/bin/tuitube
  App menu  /home/alex/.local/share/applications/tuitube.desktop

Run: tuitube
You can also open TuiTube from your application menu.
Update: tuitube --update
Uninstall: tuitube --uninstall
```

If the shim directory is not on PATH, the installer prints a shell-quoted full command
for immediate use and retains the PATH setup advice. An unchanged verified install says
`TuiTube <version> is already installed; app files were not changed.` A same-version
replacement says `TuiTube <version> reinstalled successfully.` Updates report the exact
old and new tags without assuming that the requested tag is newer. An optional
component can fail while the TuiTube app still installs successfully:

```text
[warn] ffmpeg installation failed; downloads will use the single-file fallback
[warn] ffmpeg is not installed; downloads may be limited to a single video file. Install ffmpeg with your package manager for higher-quality downloads.
[success] TuiTube v0.2.0 installed successfully.
```

Example Windows result:

```text
[success] TuiTube v0.2.0 installed successfully.
  Location             C:\Users\Alex\AppData\Local\TuiTube
  Command              C:\Users\Alex\AppData\Local\TuiTube\bin\tuitube.cmd
  Start Menu shortcut  <actual shortcut path>

Open a new PowerShell window, then run: tuitube
To start now: & 'C:\Users\Alex\AppData\Local\TuiTube\bin\tuitube.cmd'
Update: tuitube --update
Uninstall: tuitube --uninstall
```

## Verification

Linux:

```bash
sh -n install.sh
sh tests/install/test_install.sh
make lint && make test
git diff --check
```

Windows:

```powershell
powershell -NoProfile -Command "[void][scriptblock]::Create((Get-Content -Raw .\install.ps1)); [void][scriptblock]::Create((Get-Content -Raw .\tests\install\test_install.ps1))"
powershell -NoProfile -File .\tests\install\test_install.ps1
pwsh -NoProfile -File .\tests\install\test_install.ps1
.\install.ps1 -Help
```

The harnesses generate archives, checksums, and fake tools under `TUITUBE_TEST_ROOT` and
use `file://` release bases. No network or real user directory is touched. On non-Windows,
the PowerShell harness prints an explicit skip and exits 0.

Coverage includes happy path, idempotent reinstall, upgrades, checksum mismatch, missing
archive, corrupt/unsafe archives, missing mpv, `--no-ytdlp`, yt-dlp checksum failure,
PATH conflicts, post-swap rollback, unrelated-shim preservation, plugin install/conflict,
manifest special characters, uninstall preservation, prompt defaults/cancellation,
declined launcher ownership preservation, invalid input, non-interactive fallback,
staged/installed version mismatch, legacy `v0.1.2` compatibility, and same-version stale
binary repair.

## Troubleshooting

- `[error] Missing mpv`: install mpv with the printed distro command, then re-run.
- `[error] ... checksum mismatch`: delete the partial download and re-run; do not bypass.
- `[error] ... non-managed install directory`: move it aside, or use `--force` after review.
- `[error] ... plugin target already exists`: inspect the file, then use `--force` to back it up.
- `[error] ... manifest is missing/corrupt`: uninstall refuses; remove only paths you recognize.
- Windows PATH changes affect new shells only.
- Windows unsigned binaries may be blocked by SmartScreen or Smart App Control; the
  installer cannot bypass that.
- The desktop launcher entry may not appear in GNOME/KDE until the next login or
  `update-desktop-database`; rofi reads it live.
- If an upgrade stops after staging, re-run the downloaded script with `--force --yes`.
  The installer re-downloads the archive and replaces the stale app tree after backup.
- Run the downloaded script from a terminal so `/dev/tty` is available for prompts;
  `q`/EOF exits 0 unchanged and Ctrl+C exits 130. On Windows, run the downloaded
  `install.ps1` interactively to answer prompts.
- If `XDG_DATA_HOME` or `APPDATA` changed between install and uninstall, the old launcher
  entry is left in place with a warning because it falls outside the managed directory.

## Design Notes and Scope

- POSIX installer uses `sh`/`bash`, `curl` or `wget`, `tar`, and `sha256sum` or `shasum`.
  `jq` is optional; the mandatory `awk` fallback parses the releases list.
- Release resolution tries the releases API, then the Atom feed, then the fallback tag.
- Linux installs yt-dlp to the TuiTube config directory so standalone and plugin modes
  both discover it.
- Windows defaults to the bundled archive so mpv and yt-dlp arrive together.
- Both installers use dependency-free numbered-choice prompts on real interactive
  terminals and fall back to recommended defaults in redirected/CI contexts. The Linux
  prompt path deliberately uses `/dev/tty` so stdin remains the script stream for
  `curl | bash`. No public non-interactive launcher opt-out is added.
- Both installers create a desktop application entry by default (Linux `.desktop`,
  Windows Start Menu `.lnk`); interactive users may decline it. New releases ship a PNG
  icon for Linux and an ICO for Windows shortcuts; older icon-less archives fall back to
  the previous generic icon behavior without failing.
- Out of scope: macOS/BSD/ARM/32-bit, package-manager distribution, GUI installer,
  auto-update daemon, and `--update-deps`.
