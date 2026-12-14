# Contributing to TuiTube

Thank you for helping improve TuiTube!

## Development Standards

- **Language:** Pure C17 (`-std=c17 -D_POSIX_C_SOURCE=200809L`).
- **Compiler Cleanliness:** All code in `src/` and `tests/` must compile with **zero warnings** under `make lint` (`-Wall -Wextra -Wpedantic -Werror`).
- **Memory Safety:** C changes must pass `make test`: Linux uses AddressSanitizer and UndefinedBehaviorSanitizer; Windows runs native tests and PE checks without those sanitizer flags.
- **No Unnecessary Dependencies:** Keep TuiTube free of GTK, Qt, Electron, or heavy runtime frameworks.

## Building from source

For contributors and packagers. Requires a C17 compiler and the usual dev libraries (`cairo`, `pango`, `fontconfig`, `libcurl`, `yyjson`, `libjpeg`, `libpng`, and SQLite, plus Wayland bits on Linux — no `libmpv` needed even for the plugin).

**Arch Linux:**
```bash
sudo pacman -S gcc pkgconf wayland wayland-protocols libxkbcommon cairo pango fontconfig curl yyjson libjpeg-turbo libpng sqlite mpv yt-dlp wl-clipboard
```

**Debian / Ubuntu:**
```bash
sudo apt install build-essential pkg-config libwayland-bin wayland-protocols \
  libwayland-dev libxkbcommon-dev libcairo2-dev libpango1.0-dev libfontconfig-dev \
  libcurl4-openssl-dev libjpeg-dev libpng-dev libsqlite3-dev mpv yt-dlp wl-clipboard
# Install libyyjson-dev if available in your distribution; otherwise build
# yyjson from https://github.com/ibireme/yyjson (including Ubuntu 24.04 LTS).
```

**MSYS2 UCRT64 (Windows 10/11):**
```bash
pacman -S --needed make diffutils mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-binutils \
  mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-cairo mingw-w64-ucrt-x86_64-pango \
  mingw-w64-ucrt-x86_64-curl mingw-w64-ucrt-x86_64-yyjson \
  mingw-w64-ucrt-x86_64-libjpeg-turbo mingw-w64-ucrt-x86_64-libpng mingw-w64-ucrt-x86_64-sqlite3
```

```bash
make release   # Linux: tuitube + tuitube.so; Windows: exe + loader/payload DLLs
```

Use the UCRT64 shell on Windows. The Windows plugin consists of the loader
`tuitube.dll`, payload `tuitube-plugin.dll`, and dependencies listed in
`PLUGIN-DEPS.txt`; the loader alone is not a usable plugin bundle.

**Plugin diagnostics.** `make debug` builds the standalone app. For a plugin
with debug symbols and stderr logging, run this from the repository root.
Each run uses a fresh profile and cache and loads one explicit plugin. On
Windows, stage the runtime DLLs as in the [release workflow](.github/workflows/release.yml)
and use `mpv.com` to preserve redirected stderr. Check mpv's own output for
loader errors.

```bash
make plugin-debug
profile=$(mktemp -d)
host=mpv
plugin="$PWD/build/plugin-debug/tuitube.so"
if [ "${MSYSTEM:-}" = UCRT64 ]; then
  dir="$PWD/build/win-plugin-debug"
  ldd "$dir/tuitube.dll" "$dir/tuitube-plugin.dll" | \
    awk '/\/ucrt64\/bin\// {print $3}' | sort -u | xargs -r cp -t "$dir/"
  host=mpv.com
  plugin=$(cygpath -am "$dir/tuitube.dll")
  profile=$(cygpath -am "$profile")
fi
XDG_CONFIG_HOME="$profile" XDG_CACHE_HOME="$profile/cache" \
  "$host" --no-config --load-scripts=no --idle=yes --force-window=yes \
  --script="$plugin" --script-opts="tuitube-config_dir=$profile" 2>"$profile/plugin.log"
```

For Linux ASan/UBSan, preload the runtime from the same GCC used to build
the plugin. If preloading is unavailable, use a matching sanitizer-enabled mpv.

```bash
make plugin-debug-sanitize
profile=$(mktemp -d)
asan=$(gcc -print-file-name=libasan.so)
test "${asan#/}" != "$asan" && test -f "$asan" && \
  LD_PRELOAD="$asan${LD_PRELOAD:+:$LD_PRELOAD}" \
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
  UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
  XDG_CONFIG_HOME="$profile" XDG_CACHE_HOME="$profile/cache" \
  mpv --no-config --load-scripts=no --idle=yes --force-window=yes \
  --script="$PWD/build/plugin-debug-sanitize/tuitube.so" \
  --script-opts="tuitube-config_dir=$profile" 2>"$profile/plugin.log"
```

## Before Opening a Pull Request

For C changes on Linux, run:

```sh
make clean && make release && make debug && make lint && make test && make test-safety
```

On Windows use the same sequence without the Linux-only `make test-safety`.
See [AGENTS.md](AGENTS.md#how-to-verify) for checks by change type and runtime gaps.
Documentation-only changes need factual/link review and `git diff --check`.

For plugin changes, [launch mpv with diagnostics](#building-from-source) and
check `plugin.log` alongside the visible overlay.

- Use F12 and send `script-message tuitube-open`, `script-message tuitube-close`
  and `script-message tuitube-toggle` via the console or IPC. Run 20 cycles
  with duplicate opens and closes. Expect one show/hide pair per cycle and
  no new idle records during 10 seconds hidden.
- Quit hidden and visible in separate runs. Expect one `mpv.startup.complete`
  and one `mpv.shutdown.complete` per run. Repeat with `make plugin` and
  the release artifact. Verify F12 works and TuiTube emits no diagnostics.
- When online, quit during a search and try playing a result in another run.
  Match worker records by `op` and `gen`. Check that search terms, titles and
  URLs stay out of TuiTube records. `mpv.load.accepted` confirms that mpv
  accepted the command. Verify playback in the player.
- For leak reports, compare mpv alone, release and sanitized plugins under
  the same runtime and options after zero, one and 20 cycles. Record exit
  codes, stacks and growth. Compare a normal standalone window close with
  `./tuitube-debug --config-dir "$profile"`.

For installer changes, run `sh -n install.sh` and
`sh tests/install/test_install.sh` on Linux. On Windows, parse both scripts and
run the harness under the PowerShell versions you support:

```powershell
powershell -NoProfile -Command "[void][scriptblock]::Create((Get-Content -Raw .\install.ps1)); [void][scriptblock]::Create((Get-Content -Raw .\tests\install\test_install.ps1))"
powershell -NoProfile -File .\tests\install\test_install.ps1
pwsh -NoProfile -File .\tests\install\test_install.ps1
.\install.ps1 -Help
```

The installer harnesses use temporary profiles and local release fixtures. The
PowerShell harness skips on non-Windows; that exit is not Windows validation.

## Documentation changes

Choose the canonical guide by reader/task: README for introduction and first use,
Configuration for settings, Installer for release management,
Architecture for developer invariants, and Upstream Maintenance for diagnosis.
Edit existing sections and remove superseded claims instead of appending a feature
essay; link from other entry points. Keep prose only when it helps the reader act
or understand a lasting constraint; leave implementation walkthroughs in source.
Keep each guide within that purpose: explain options in tables; avoid feature
tours, duplicated shortcuts and a new section for every setting or behavior.
Keep release history in RELEASE_NOTES.md.
Verify claims against source/tests, links and anchors against their destinations,
and packaged access: archives ship only Configuration and Installer under `docs/`.
Use repository URLs for developer references from those shipped guides.

## Preparing a Release

1. Review the changes since the previous stable tag. Add a `### What's New in vX.Y.Z` section to `RELEASE_NOTES.md` and check that the heading matches the intended tag exactly.
2. Review versioned examples in the README and installer guide, plus the fallback tag in both installers. Keep the fallback on a known-good release unless this release deliberately updates it.
3. Put the release preparation changes in one commit named `release: prepare vX.Y.Z`, following the v0.1.2–v0.1.4 pattern. Push the commit and wait for CI to pass on that exact commit.
4. Create an annotated `vX.Y.Z` tag on the verified commit and push the tag to start the Release workflow. Confirm the published release has the expected notes, archives, and checksums.

## Updating YouTube Parsers

When YouTube updates InnerTube JSON structures (such as adding new `lockupViewModel` variants or changing renderer fields):

1. Capture a minimal, sanitized JSON snippet demonstrating the new payload.
2. Update the relevant parser in `src/innertube.c`.
3. Add an offline regression test in `tests/test_runner.c` covering both the previous and new payload shapes so existing support never regresses.
4. Update `docs/UPSTREAM_MAINTENANCE.md` if new endpoints, headers, or `clientVersion` values are required.
