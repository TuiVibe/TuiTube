#!/bin/sh
#
# Hermetic tests for install.sh. Everything is generated under TUITUBE_TEST_ROOT;
# no network, real home directory, or release binary is used.
#
set -u

TEST_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO_ROOT=$(CDPATH= cd -- "$TEST_DIR/../.." && pwd)
INSTALLER=$REPO_ROOT/install.sh

if [ -n "${TUITUBE_TEST_ROOT:-}" ]; then
    ROOT=$TUITUBE_TEST_ROOT
else
    ROOT=$(mktemp -d "${TMPDIR:-/tmp}/tuitube-install-test.XXXXXX")
fi
mkdir -p "$ROOT"
ROOT=$(CDPATH= cd -- "$ROOT" && pwd)
export TUITUBE_TEST_ROOT=$ROOT
rm -rf "$ROOT"
mkdir -p "$ROOT"

PASS=0
FAIL=0
CASE=

say() {
    printf '%s\n' "$*"
}

ok() {
    PASS=$((PASS + 1))
    printf 'ok %d - %s\n' "$PASS" "$1"
}

not_ok() {
    FAIL=$((FAIL + 1))
    printf 'not ok %d - %s\n' "$((PASS + FAIL))" "$1" >&2
}

check() {
    _ck_label=$1
    shift
    if "$@"; then
        ok "$_ck_label"
    else
        not_ok "$_ck_label"
        return 1
    fi
}

check_eq() {
    _ce_label=$1
    _ce_expected=$2
    _ce_actual=$3
    if [ "$_ce_expected" = "$_ce_actual" ]; then
        ok "$_ce_label"
    else
        not_ok "$_ce_label (expected [$_ce_expected], got [$_ce_actual])"
        return 1
    fi
}

check_fails() {
    _cf_label=$1
    _cf_expected=$2
    shift 2
    set +e
    "$@" >"$CASE/out" 2>"$CASE/err"
    _cf_rc=$?
    set -e
    if [ "$_cf_rc" -eq "$_cf_expected" ]; then
        ok "$_cf_label"
    else
        not_ok "$_cf_label (expected exit $_cf_expected, got $_cf_rc)"
        sed -n '1,80p' "$CASE/out" >&2
        sed -n '1,80p' "$CASE/err" >&2
        return 1
    fi
}

check_ok() {
    _co_label=$1
    shift
    check_fails "$_co_label" 0 "$@"
}

write_executable() {
    _we_path=$1
    _we_body=$2
    mkdir -p "$(dirname "$_we_path")"
    printf '%s\n' "$_we_body" > "$_we_path"
    chmod 0755 "$_we_path"
}

make_release() {
    _mr_version=$1
    _mr_dir=$2
    _mr_src=$CASE/src-$_mr_version
    mkdir -p "$_mr_src/tuitube-linux-x64/docs" "$_mr_src/tuitube-linux-x64/examples"
    write_executable "$_mr_src/tuitube-linux-x64/tuitube" '#!/bin/sh
case "${1:-}" in
    --help) printf "TuiTube fixture '"$_mr_version"'\n"; exit 0 ;;
    --version) printf "TuiTube '"$_mr_version"'\n"; exit 0 ;;
esac
exit 0'
    printf 'plugin-%s\n' "$_mr_version" > "$_mr_src/tuitube-linux-x64/tuitube.so"
    cp "$REPO_ROOT/assets/icons/tuitube-256.png" "$_mr_src/tuitube-linux-x64/tuitube.png"
    printf '{"fixture":"%s"}\n' "$_mr_version" > "$_mr_src/tuitube-linux-x64/tuitube.json"
    printf '# fixture docs\n' > "$_mr_src/tuitube-linux-x64/docs/CONFIGURATION.md"
    printf '{}\n' > "$_mr_src/tuitube-linux-x64/examples/tuitube.json"
    mkdir -p "$_mr_dir"
    ( cd "$_mr_src" && tar -czf "$_mr_dir/tuitube-linux-x64.tar.gz" tuitube-linux-x64 )
    ( cd "$_mr_dir" && sha256sum tuitube-linux-x64.tar.gz > SHA256SUMS.txt )
}

make_release_custom() {
    _mrc_version=$1
    _mrc_dir=$2
    _mrc_help=$3
    _mrc_version_out=$4
    _mrc_version_rc=$5
    _mrc_src=$CASE/src-$_mrc_version
    mkdir -p "$_mrc_src/tuitube-linux-x64/docs" "$_mrc_src/tuitube-linux-x64/examples"
    write_executable "$_mrc_src/tuitube-linux-x64/tuitube" "#!/bin/sh
case \"\${1:-}\" in
    --help) printf '%s\\n' '$_mrc_help'; exit 0 ;;
    --version) printf '%s\\n' '$_mrc_version_out'; exit $_mrc_version_rc ;;
esac
exit 0"
    printf 'plugin-%s\n' "$_mrc_version" > "$_mrc_src/tuitube-linux-x64/tuitube.so"
    cp "$REPO_ROOT/assets/icons/tuitube-256.png" "$_mrc_src/tuitube-linux-x64/tuitube.png"
    printf '{"fixture":"%s"}\n' "$_mrc_version" > "$_mrc_src/tuitube-linux-x64/tuitube.json"
    printf '# fixture docs\n' > "$_mrc_src/tuitube-linux-x64/docs/CONFIGURATION.md"
    printf '{}\n' > "$_mrc_src/tuitube-linux-x64/examples/tuitube.json"
    mkdir -p "$_mrc_dir"
    ( cd "$_mrc_src" && tar -czf "$_mrc_dir/tuitube-linux-x64.tar.gz" tuitube-linux-x64 )
    ( cd "$_mrc_dir" && sha256sum tuitube-linux-x64.tar.gz > SHA256SUMS.txt )
}

setup_case() {
    CASE=$ROOT/case-$1
    rm -rf "$CASE"
    mkdir -p "$CASE/root" "$CASE/bin" "$CASE/release" "$CASE/release-ytdlp" "$CASE/fakebin"
    TUITUBE_TEST_ROOT=$CASE/root
    export TUITUBE_TEST_ROOT
    TUITUBE_RELEASE_BASE_URL=file://$CASE/release
    TUITUBE_YTDLP_BASE_URL=file://$CASE/release-ytdlp
    TUITUBE_YTDLP_SUMS_URL=file://$CASE/release-ytdlp/SHA2-256SUMS
    TUITUBE_RELEASES_API_URL=file://$CASE/releases.json
    TUITUBE_RELEASES_ATOM_URL=file://$CASE/releases.atom
    export TUITUBE_RELEASE_BASE_URL TUITUBE_YTDLP_BASE_URL TUITUBE_YTDLP_SUMS_URL
    export TUITUBE_RELEASES_API_URL TUITUBE_RELEASES_ATOM_URL
    make_release v0.1.0-test "$CASE/release"
    write_executable "$CASE/fakebin/mpv" '#!/bin/sh
exit 0'
    write_executable "$CASE/fakebin/ffmpeg" '#!/bin/sh
exit 0'
    write_executable "$CASE/fakebin/deno" '#!/bin/sh
echo ran > "$TUITUBE_TEST_ROOT/deno-ran"'
    write_executable "$CASE/release-ytdlp/yt-dlp_linux" '#!/bin/sh
[ "${1:-}" = "--version" ] && printf "2026.01.01\n"
exit 0'
    ( cd "$CASE/release-ytdlp" && sha256sum yt-dlp_linux > SHA2-256SUMS )
    cat > "$CASE/releases.json" <<'JSON'
[
  {
    "tag_name": "v0.0.9-old",
    "published_at": "2025-01-01T00:00:00Z",
    "draft": false,
    "assets": [
      {"name": "tuitube-linux-x64.tar.gz", "url": "ignored"},
      {"name": "SHA256SUMS.txt", "url": "ignored"}
    ]
  },
  {
    "tag_name": "v0.1.0-test",
    "published_at": "2026-01-02T00:00:00Z",
    "draft": false,
    "assets": [
      {"name": "tuitube-linux-x64.tar.gz", "url": "ignored"},
      {"name": "SHA256SUMS.txt", "url": "ignored"}
    ]
  },
  {
    "tag_name": "v0.1.1-1",
    "published_at": "2026-01-03T00:00:00Z",
    "draft": false,
    "prerelease": true,
    "assets": [
      {"name": "tuitube-linux-x64.tar.gz"},
      {"name": "SHA256SUMS.txt"}
    ]
  },
  {
    "tag_name": "v9.9.9-draft",
    "published_at": "2027-01-01T00:00:00Z",
    "draft": true,
    "assets": [
      {"name": "tuitube-linux-x64.tar.gz", "url": "ignored"},
      {"name": "SHA256SUMS.txt", "url": "ignored"}
    ]
  },
  {
    "tag_name": "v9.9.9-slim-only",
    "published_at": "2028-01-01T00:00:00Z",
    "draft": false,
    "assets": [
      {"name": "tuitube-windows-x64-bundled.zip", "url": "ignored"}
    ]
  }
]
JSON
    cat > "$CASE/releases.atom" <<'ATOM'
<?xml version="1.0" encoding="UTF-8"?>
<feed>
  <entry><link rel="alternate" href="https://github.com/TuiVibe/TuiTube/releases/tag/v0.1.0-test"/></entry>
</feed>
ATOM
}

make_tool_bin() {
    _mt_dir=$1
    if [ -d "$_mt_dir" ]; then return 0; fi
    mkdir -p "$_mt_dir"
    for _mt_tool in sh uname awk tar gzip sha256sum mktemp curl wget cp mv rm mkdir ln readlink dirname basename find sed grep head sort uniq cmp date chmod tr cat sleep id printf env; do
        _mt_full=$(command -v "$_mt_tool" 2>/dev/null || true)
        [ -n "$_mt_full" ] && ln -sf "$_mt_full" "$_mt_dir/$_mt_tool"
    done
}

run_installer() {
    make_tool_bin "$CASE/system-bin"
    PATH=$CASE/fakebin:$CASE/system-bin HOME=$CASE/home TUITUBE_TEST_NONINTERACTIVE=1 sh "$INSTALLER" "$@"
}

run_installer_with_bin_on_path() {
    make_tool_bin "$CASE/system-bin"
    PATH=$CASE/root/bin:$CASE/fakebin:$CASE/system-bin HOME=$CASE/home TUITUBE_TEST_NONINTERACTIVE=1 sh "$INSTALLER" "$@"
}

run_installer_no_mpv() {
    _ri_path=$CASE/no-mpv-bin
    mkdir -p "$_ri_path"
    _ri_ytdlp=$(command -v yt-dlp 2>/dev/null || true)
    [ -n "$_ri_ytdlp" ] && ln -sf "$_ri_ytdlp" "$_ri_path/yt-dlp"
    for _ri_tool in sh uname awk tar gzip sha256sum mktemp curl wget cp mv rm mkdir ln readlink dirname basename find sed grep head sort uniq cmp date chmod tr cat sleep id printf env; do
        _ri_full=$(command -v "$_ri_tool" 2>/dev/null || true)
        [ -n "$_ri_full" ] && ln -sf "$_ri_full" "$_ri_path/$_ri_tool"
    done
    PATH=$_ri_path HOME=$CASE/home TUITUBE_TEST_NONINTERACTIVE=1 sh "$INSTALLER" "$@"
}

write_prompt_input() {
    _wpi_content=$1
    rm -f "$CASE/prompt-input"
    printf '%s\n' "$_wpi_content" > "$CASE/prompt-input"
}

run_installer_prompt() {
    make_tool_bin "$CASE/system-bin"
    PATH=$CASE/fakebin:$CASE/system-bin HOME=$CASE/home \
        TUITUBE_TEST_FORCE_PROMPT=1 TUITUBE_TEST_PROMPT_INPUT="$CASE/prompt-input" \
        sh "$INSTALLER" "$@"
}

run_installer_no_seam() {
    make_tool_bin "$CASE/system-bin"
    PATH=$CASE/fakebin:$CASE/system-bin HOME=$CASE/home sh "$INSTALLER" "$@"
}

run_installer_no_mpv_prompt() {
    _rnmp_path=$CASE/no-mpv-bin
    mkdir -p "$_rnmp_path"
    _rnmp_ytdlp=$(command -v yt-dlp 2>/dev/null || true)
    [ -n "$_rnmp_ytdlp" ] && ln -sf "$_rnmp_ytdlp" "$_rnmp_path/yt-dlp"
    for _rnmp_tool in sh uname awk tar gzip sha256sum mktemp curl wget cp mv rm mkdir ln readlink dirname basename find sed grep head sort uniq cmp date chmod tr cat sleep id printf env; do
        _rnmp_full=$(command -v "$_rnmp_tool" 2>/dev/null || true)
        [ -n "$_rnmp_full" ] && ln -sf "$_rnmp_full" "$_rnmp_path/$_rnmp_tool"
    done
    PATH=$_rnmp_path HOME=$CASE/home \
        TUITUBE_TEST_FORCE_PROMPT=1 TUITUBE_TEST_PROMPT_INPUT="$CASE/prompt-input" \
        sh "$INSTALLER" "$@"
}

test_help() {
    setup_case help
    check_ok "help exits zero" run_installer --help
    grep -q '^Usage:' "$CASE/out" || { not_ok "help prints usage"; return 1; }
    ok "help prints usage"
    check "help does not report install success" test "$(grep -c '^\[success\]' "$CASE/out" || true)" -eq 0
}

test_unsupported_arch() {
    setup_case unsupported-arch
    write_executable "$CASE/fakebin/uname" '#!/bin/sh
case "${1:-}" in
    -s) printf "Linux\n" ;;
    -m) printf "aarch64\n" ;;
    *) printf "Linux\n" ;;
esac'
    check_fails "unsupported architecture exits 3" 3 run_installer --version v0.1.0-test
    [ ! -e "$CASE/root/data" ] || { not_ok "unsupported architecture creates no data dir"; return 1; }
    ok "unsupported architecture creates no data dir"
}

test_color_modes() {
    setup_case color
    check_ok "color help exits zero" env TUITUBE_INSTALLER_COLOR=always sh "$INSTALLER" --help
    check_fails "invalid color mode exits 2" 2 env TUITUBE_INSTALLER_COLOR=bogus sh "$INSTALLER" --help
    env TUITUBE_INSTALLER_COLOR=always TUITUBE_TEST_ROOT="$CASE/root" sh "$INSTALLER" --install-mpv > "$CASE/color-always.out" 2> "$CASE/color-always.err" || true
    if LC_ALL=C grep -Fq "$(printf '\033[31m')" "$CASE/color-always.err"; then
        ok "always mode emits ANSI color"
    else
        not_ok "always mode emits ANSI color"
    fi
    env TUITUBE_TEST_ROOT="$CASE/root" sh "$INSTALLER" --install-mpv > "$CASE/color-auto.out" 2> "$CASE/color-auto.err" || true
    if LC_ALL=C grep -Fq "$(printf '\033[')" "$CASE/color-auto.err"; then
        not_ok "auto mode stays plain when redirected"
    else
        ok "auto mode stays plain when redirected"
    fi
    TUITUBE_INSTALLER_COLOR=always check_ok "forced-color install exits zero" run_installer --version v0.1.0-test
    check "entire success line is green without bold and resets at the end" grep -Fxq "$(printf '\033[32m')[success] TuiTube v0.1.0-test installed successfully.$(printf '\033[0m')" "$CASE/out"
    TUITUBE_INSTALLER_COLOR=never check_ok "plain same-version install exits zero" run_installer --version v0.1.0-test
    check "never mode keeps success line plain" grep -Fxq '[success] TuiTube v0.1.0-test is already installed; app files were not changed.' "$CASE/out"
}

test_dry_run_no_write() {
    setup_case dry-run
    mkdir -p "$CASE/root/home"
    printf 'seed\n' > "$CASE/root/home/keep"
    before=$(find "$CASE/root" -mindepth 1 -print | sort)
    check_ok "dry run exits zero" run_installer --version v0.1.0-test --dry-run
    after=$(find "$CASE/root" -mindepth 1 -print | sort)
    check_eq "dry run leaves test root unchanged" "$before" "$after"
}

test_happy_path_and_idempotency() {
    setup_case happy
    check_ok "happy path install exits zero" run_installer --version v0.1.0-test
    check_eq "fresh install prints one success result" 1 "$(grep -Fxc '[success] TuiTube v0.1.0-test installed successfully.' "$CASE/out")"
    check "fresh result includes actual install location" grep -Fq "  Location  $CASE/root/data/tuitube" "$CASE/out"
    check "fresh result includes actual command path" grep -Fq "  Command   $CASE/root/bin/tuitube" "$CASE/out"
    check "fresh result includes app menu entry" grep -Fq "  App menu  $CASE/root/data/applications/tuitube.desktop" "$CASE/out"
    check "fresh result gives immediate command when PATH is missing" grep -Fq "Run: '$CASE/root/bin/tuitube'" "$CASE/out"
    if LC_ALL=C grep -Fq "$(printf '\033[')" "$CASE/out"; then
        not_ok "redirected success output has no ANSI escapes"
    else
        ok "redirected success output has no ANSI escapes"
    fi
    awk 'prev == "" && /^\[success\]/ { found=1 } { prev=$0 } END { exit !found }' "$CASE/out" || { not_ok "success result has a blank line before it"; return 1; }
    ok "success result has a blank line before it"
    check "app binary installed" test -x "$CASE/root/data/tuitube/tuitube"
    check "plugin shipped" test -f "$CASE/root/data/tuitube/tuitube.so"
    check "manifest written" test -f "$CASE/root/data/tuitube/.tuitube-install.json"
    check "PATH shim created" test -L "$CASE/root/bin/tuitube"
    check_eq "PATH shim target" "$CASE/root/data/tuitube/tuitube" "$(readlink "$CASE/root/bin/tuitube")"
    check "managed yt-dlp installed" test -x "$CASE/root/config/tuitube/yt-dlp"
    check "desktop icon installed" test -f "$CASE/root/data/icons/hicolor/256x256/apps/tuitube.png"
    check "desktop icon matches shipped asset" cmp -s "$REPO_ROOT/assets/icons/tuitube-256.png" "$CASE/root/data/icons/hicolor/256x256/apps/tuitube.png"
    check "desktop launcher created" test -f "$CASE/root/data/applications/tuitube.desktop"
    sed "s|__EXEC__|$CASE/root/data/tuitube/tuitube|" "$TEST_DIR/fixtures/tuitube.desktop.expected" > "$CASE/expected.desktop"
    check "desktop launcher content matches fixture" cmp -s "$CASE/expected.desktop" "$CASE/root/data/applications/tuitube.desktop"
    if command -v desktop-file-validate >/dev/null 2>&1; then
        check "generated desktop entry validates" desktop-file-validate "$CASE/root/data/applications/tuitube.desktop"
    fi
    shim_before=$(readlink "$CASE/root/bin/tuitube")
    check_ok "second identical install exits zero" run_installer --version v0.1.0-test
    check_eq "same-version install prints one current result" 1 "$(grep -Fxc '[success] TuiTube v0.1.0-test is already installed; app files were not changed.' "$CASE/out")"
    check_ok "same-version run with command directory on PATH" run_installer_with_bin_on_path --version v0.1.0-test
    check "PATH result uses the short command" grep -Fxq 'Run: tuitube' "$CASE/out"
    check_eq "second install keeps one shim target" "$shim_before" "$(readlink "$CASE/root/bin/tuitube")"
    backups=$(find "$CASE/root/data" -maxdepth 1 -name 'tuitube.bak.*' -print | wc -l | tr -d ' ')
    check_eq "no nested backups after idempotent reinstall" 0 "$backups"
    check "desktop launcher unchanged after reinstall" cmp -s "$CASE/expected.desktop" "$CASE/root/data/applications/tuitube.desktop"
    check_ok "uninstall after icon test exits zero" run_installer --uninstall
    check "uninstall does not report install success" test "$(grep -c '^\[success\]' "$CASE/out" || true)" -eq 0
    check "managed desktop icon removed" test ! -e "$CASE/root/data/icons/hicolor/256x256/apps/tuitube.png"
}

test_prompt_defaults_enter() {
    setup_case prompt-defaults
    # Answers: operation menu, plugin, launcher, proceed — all Enter (defaults).
    write_prompt_input '



'
    check_ok "prompt defaults install exits zero" run_installer_prompt --version v0.1.0-test
    grep -q 'Choose your operation:' "$CASE/out" || { not_ok "default prompt asks operation menu"; return 1; }
    ok "default prompt asks operation menu"
    grep -q 'mpv was found. Install the TuiTube plugin to browse YouTube inside mpv?' "$CASE/out" || { not_ok "default prompt asks plugin question"; return 1; }
    ok "default prompt asks plugin question"
    grep -q 'Press Enter to accept the first option; enter q to cancel.' "$CASE/out" || { not_ok "welcome explains defaults and cancellation"; return 1; }
    ok "welcome explains defaults and cancellation"
    grep -q 'Create a desktop app entry for TuiTube?' "$CASE/out" || { not_ok "default prompt asks launcher question"; return 1; }
    ok "default prompt asks launcher question"
    grep -q 'Installation summary:' "$CASE/out" || { not_ok "default prompt prints installation summary"; return 1; }
    ok "default prompt prints installation summary"
    grep -q 'Operation       Install' "$CASE/out" || { not_ok "summary shows operation row"; return 1; }
    ok "summary shows operation row"
    grep -q 'mpv plugin      Install' "$CASE/out" || { not_ok "summary defaults plugin to Install"; return 1; }
    ok "summary defaults plugin to Install"
    grep -q 'Desktop entry   Yes' "$CASE/out" || { not_ok "summary shows desktop entry row"; return 1; }
    ok "summary shows desktop entry row"
    grep -q 'Proceed with installation?' "$CASE/out" || { not_ok "default prompt asks proceed question"; return 1; }
    ok "default prompt asks proceed question"
    check "default prompt installs plugin" test -f "$CASE/root/config/mpv/scripts/tuitube.so"
    check "default prompt creates launcher" test -f "$CASE/root/data/applications/tuitube.desktop"
    check "summary includes location" grep -Fq "Location        $CASE/root/data/tuitube" "$CASE/out"
    check "summary includes command" grep -Fq 'Command' "$CASE/out"
    check "summary explains retained data" grep -Fq 'User configuration, history and downloads are kept.' "$CASE/out"
    check "success includes app guidance" grep -Fq 'In TuiTube: F1 for shortcuts; Ctrl+, for Settings.' "$CASE/out"
    check "installed plugin includes F12 guidance" grep -Fq 'In mpv: F12 opens TuiTube.' "$CASE/out"
}

test_prompt_plugin_declined() {
    setup_case prompt-plugin-no
    # Answers: menu=Enter, plugin=2 (Skip), launcher=Enter, proceed=Enter.
    write_prompt_input '
2


'
    check_ok "plugin Skip prompt install exits zero" run_installer_prompt --version v0.1.0-test
    check "plugin Skip does not install plugin" test ! -e "$CASE/root/config/mpv/scripts/tuitube.so"
    grep -q 'mpv plugin      Skip' "$CASE/out" || { not_ok "plugin Skip appears in summary"; return 1; }
    ok "plugin Skip appears in summary"
    check "declined plugin omits F12 guidance" sh -c '! grep -Fq "In mpv: F12 opens TuiTube." "$1"' sh "$CASE/out"
}

test_prompt_launcher_declined_fresh() {
    setup_case prompt-launcher-no
    # Answers: menu=Enter, plugin=Enter, launcher=2 (No), proceed=Enter.
    write_prompt_input '

2
'
    check_ok "launcher No prompt install exits zero" run_installer_prompt --version v0.1.0-test
    check "launcher No skips launcher" test ! -e "$CASE/root/data/applications/tuitube.desktop"
    check "app still installs when launcher declined" test -x "$CASE/root/data/tuitube/tuitube"
    check "declined launcher is not advertised in result" test "$(grep -Fc 'App menu ' "$CASE/out" || true)" -eq 0
    grep -q 'Desktop entry   No' "$CASE/out" || { not_ok "declined launcher appears in summary"; return 1; }
    ok "declined launcher appears in summary"
    if grep -q '"launcher_managed": false' "$CASE/root/data/tuitube/.tuitube-install.json"; then
        ok "fresh declined launcher manifest is unmanaged"
    else
        not_ok "fresh declined launcher manifest is unmanaged"
    fi
}

test_prompt_cancel_proceed_no_changes() {
    setup_case prompt-cancel
    # Answers: menu=Enter, plugin=Enter, launcher=Enter, proceed=2 (cancel).
    write_prompt_input '


2
'
    check_ok "cancel at proceed exits zero" run_installer_prompt --version v0.1.0-test
    grep -q 'Installation cancelled; nothing was changed\.' "$CASE/out" || { not_ok "cancel prints cancellation line"; return 1; }
    ok "cancel prints cancellation line"
    check "cancel does not report install success" test "$(grep -c '^\[success\]' "$CASE/out" || true)" -eq 0
    check "cancel makes no app install" test ! -e "$CASE/root/data/tuitube"
    check "cancel makes no launcher" test ! -e "$CASE/root/data/applications/tuitube.desktop"
    check "cancel makes no PATH shim" test ! -e "$CASE/root/bin/tuitube"
    check "cancel creates no temp dirs in test root" test ! -e "$CASE/root/tmp"
}

test_prompt_invalid_then_valid() {
    setup_case prompt-invalid
    # Answers: menu=bogus then Enter (default), plugin=Enter, launcher=Enter, proceed=Enter.
    write_prompt_input 'bogus



'
    check_ok "invalid then valid prompt install exits zero" run_installer_prompt --version v0.1.0-test
    grep -q 'Enter a number from 1 to 3 (or q to cancel)\.' "$CASE/out" || { not_ok "invalid input reprints guidance"; return 1; }
    ok "invalid input reprints guidance"
    check "invalid then valid still installs app" test -x "$CASE/root/data/tuitube/tuitube"
    check "invalid then valid launcher uses default" test -f "$CASE/root/data/applications/tuitube.desktop"
    check "invalid then valid installs plugin by default" test -f "$CASE/root/config/mpv/scripts/tuitube.so"
}

test_prompt_yes_skips_prompts() {
    setup_case prompt-yes
    check_ok "--yes install exits zero" run_installer --version v0.1.0-test --yes
    if grep -q 'Choose \[1-' "$CASE/out"; then
        not_ok "--yes skips prompts"
    else
        ok "--yes skips prompts"
    fi
    check "--yes still creates launcher" test -f "$CASE/root/data/applications/tuitube.desktop"
    check "--yes does not install plugin" test ! -e "$CASE/root/config/mpv/scripts/tuitube.so"
}

test_prompt_dry_run_and_uninstall_no_prompts() {
    setup_case prompt-modes
    write_prompt_input '

'
    check_ok "forced-prompt dry run exits zero" run_installer_prompt --version v0.1.0-test --dry-run
    if grep -q 'Choose \[1-' "$CASE/out"; then
        not_ok "dry run skips prompts"
    else
        ok "dry run skips prompts"
    fi
    check_ok "normal install before uninstall prompt check" run_installer --version v0.1.0-test
    write_prompt_input '

'
    check_ok "forced-prompt uninstall exits zero" run_installer_prompt --uninstall
    if grep -q 'Choose \[1-' "$CASE/out"; then
        not_ok "uninstall skips prompts"
    else
        ok "uninstall skips prompts"
    fi
}

test_prompt_missing_mpv_no_prompt() {
    setup_case prompt-missing-mpv
    write_prompt_input '

'
    check_fails "missing mpv with prompt seam exits 4" 4 run_installer_no_mpv_prompt --version v0.1.0-test
    if grep -q 'mpv-plugin' "$CASE/out"; then
        not_ok "missing mpv does not ask plugin question"
    else
        ok "missing mpv does not ask plugin question"
    fi
}

test_prompt_fallback_line_once() {
    setup_case prompt-fallback
    write_prompt_input '

'
    TUITUBE_TEST_FORCE_PROMPT=1 TUITUBE_TEST_PROMPT_INPUT="$CASE/missing-prompt-input" \
        run_installer_no_seam --version v0.1.0-test > "$CASE/out" 2> "$CASE/err"
    _pfl_rc=$?
    check_eq "unreadable forced prompt falls back and exits zero" 0 "$_pfl_rc"
    count=$(grep -c 'Non-interactive input; using recommended defaults\.' "$CASE/err" 2>/dev/null || true)
    check_eq "fallback line printed once" 1 "$count"
    check "fallback install completes" test -x "$CASE/root/data/tuitube/tuitube"
}

test_no_seam_redirected_no_prompt() {
    setup_case prompt-no-seam
    check_ok "redirected no-seam install exits zero" run_installer_no_seam --version v0.1.0-test
    if grep -q 'Choose \[1-2' "$CASE/out"; then
        not_ok "redirected no-seam install does not prompt"
    else
        ok "redirected no-seam install does not prompt"
    fi
    grep -q 'Non-interactive input; using recommended defaults\.' "$CASE/err" || { not_ok "redirected no-seam prints fallback"; return 1; }
    ok "redirected no-seam prints fallback"
}

test_prompt_reinstall_skips_launcher_question() {
    setup_case prompt-reinstall-launcher
    check_ok "seed install for launcher preservation" run_installer --version v0.1.0-test
    launcher_before=$(cat "$CASE/root/data/applications/tuitube.desktop")
    # Reinstall with a managed launcher present: the shortcut question must not be
    # asked at all, and the existing entry stays untouched.
    # Answers: menu=Enter, plugin=Enter, proceed=Enter (no launcher question consumes input).
    write_prompt_input '


'
    check_ok "reinstall prompt exits zero" run_installer_prompt --version v0.1.0-test
    if grep -q 'Create a desktop app entry' "$CASE/out"; then
        not_ok "reinstall skips launcher question when managed entry exists"
    else
        ok "reinstall skips launcher question when managed entry exists"
    fi
    check_eq "reinstall leaves existing launcher unchanged" "$launcher_before" "$(cat "$CASE/root/data/applications/tuitube.desktop")"
    if grep -q '"launcher_managed": true' "$CASE/root/data/tuitube/.tuitube-install.json"; then
        ok "reinstall preserves managed ownership"
    else
        not_ok "reinstall preserves managed ownership"
    fi
}

test_prompt_reinstall_managed_plugin_no_row() {
    setup_case prompt-reinstall-managed-plugin
    check_ok "seed install with managed plugin" run_installer --install-plugin --version v0.1.0-test
    check "seed installs plugin" test -f "$CASE/root/config/mpv/scripts/tuitube.so"
    # Reinstall with an installer-managed plugin present: the plugin question must
    # not be asked, and the summary must omit the plugin row entirely (a 'Skip'
    # row would be misleading since the plugin stays installed).
    # Answers: menu=Enter, proceed=Enter (plugin and launcher questions suppressed).
    write_prompt_input '

'
    check_ok "managed-plugin reinstall prompt exits zero" run_installer_prompt --version v0.1.0-test
    if grep -Fq 'mpv was found. Install the TuiTube plugin to browse YouTube inside mpv?' "$CASE/out"; then
        not_ok "reinstall skips plugin question when plugin already managed"
    else
        ok "reinstall skips plugin question when plugin already managed"
    fi
    if grep -q 'mpv plugin      ' "$CASE/out"; then
        not_ok "summary omits plugin row when plugin already managed"
    else
        ok "summary omits plugin row when plugin already managed"
    fi
    check "plugin still installed after reinstall" test -f "$CASE/root/config/mpv/scripts/tuitube.so"
    check "reinstall explains managed plugin" grep -Fq 'The TuiTube mpv plugin is already managed; keeping it installed.' "$CASE/out"
    if grep -q '"plugin_managed": true' "$CASE/root/data/tuitube/.tuitube-install.json"; then
        ok "reinstall preserves plugin ownership"
    else
        not_ok "reinstall preserves plugin ownership"
    fi
}

test_upgrade_preserves_user_files() {
    setup_case upgrade
    check_ok "initial install for upgrade" run_installer --version v0.1.0-test
    printf '{"user":true}\n' > "$CASE/root/data/tuitube/tuitube.json"
    printf 'fav\n' > "$CASE/root/config/tuitube/favlist.json"
    printf 'hist\n' > "$CASE/root/config/tuitube/history.json"
    printf 'database\n' > "$CASE/root/config/tuitube/history.sqlite3"
    make_release v0.2.0-test "$CASE/release"
    check_ok "upgrade exits zero" run_installer --version v0.2.0-test
    check_eq "upgrade preserves install-dir tuitube.json" '{"user":true}' "$(cat "$CASE/root/data/tuitube/tuitube.json")"
    check_eq "upgrade preserves favlist.json" fav "$(cat "$CASE/root/config/tuitube/favlist.json")"
    check_eq "upgrade preserves history.json" hist "$(cat "$CASE/root/config/tuitube/history.json")"
    check_eq "upgrade preserves history.sqlite3" database "$(cat "$CASE/root/config/tuitube/history.sqlite3")"
    grep -q '0.2.0-test' "$CASE/root/data/tuitube/.tuitube-install.json" || { not_ok "upgrade manifest version"; return 1; }
    ok "upgrade manifest version"
}

test_success_result_modes() {
    setup_case success-result-modes
    check_ok "initial app install for forced reinstall" run_installer --version v0.1.0-test
    check_ok "forced same-version replacement exits zero" run_installer --version v0.1.0-test --force
    check_eq "forced replacement reports reinstalled" 1 "$(grep -Fxc '[success] TuiTube v0.1.0-test reinstalled successfully.' "$CASE/out")"
    setup_case update-no-existing-app
    check_ok "update mode without existing app installs" run_installer --update --version v0.1.0-test
    check_eq "first update invocation reports installed" 1 "$(grep -Fxc '[success] TuiTube v0.1.0-test installed successfully.' "$CASE/out")"
}

test_checksum_mismatch() {
    setup_case checksum
    check_ok "seed install for checksum test" run_installer --version v0.1.0-test
    sha_before=$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')
    make_release v0.2.0-test "$CASE/release"
    printf '0000000000000000000000000000000000000000000000000000000000000000  tuitube-linux-x64.tar.gz\n' > "$CASE/release/SHA256SUMS.txt"
    check_fails "checksum mismatch exits 6" 6 run_installer --version v0.2.0-test
    check_eq "checksum mismatch preserves app" "$sha_before" "$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')"
    check "checksum failure does not report success" test "$(grep -c '^\[success\]' "$CASE/out" || true)" -eq 0
}

test_missing_archive() {
    setup_case missing-archive
    check_ok "seed install for 404 test" run_installer --version v0.1.0-test
    sha_before=$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')
    make_release v0.2.0-test "$CASE/release"
    rm -f "$CASE/release/tuitube-linux-x64.tar.gz"
    check_fails "missing archive exits 5" 5 run_installer --version v0.2.0-test
    check_eq "missing archive preserves app" "$sha_before" "$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')"
    check "download failure does not report success" test "$(grep -c '^\[success\]' "$CASE/out" || true)" -eq 0
}

test_corrupt_archive() {
    setup_case corrupt-archive
    check_ok "seed install for corrupt test" run_installer --version v0.1.0-test
    sha_before=$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')
    make_release v0.2.0-test "$CASE/release"
    printf 'not a tarball\n' > "$CASE/release/tuitube-linux-x64.tar.gz"
    ( cd "$CASE/release" && sha256sum tuitube-linux-x64.tar.gz > SHA256SUMS.txt )
    check_fails "corrupt archive exits 7" 7 run_installer --version v0.2.0-test
    check_eq "corrupt archive preserves app" "$sha_before" "$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')"
}

test_missing_mpv() {
    setup_case missing-mpv
    check_fails "missing mpv exits 4" 4 run_installer_no_mpv --version v0.1.0-test
    [ ! -e "$CASE/root/data" ] || { not_ok "missing mpv creates no data dir"; return 1; }
    ok "missing mpv creates no data dir"
}

test_no_ytdlp() {
    setup_case no-ytdlp
    rm -f "$CASE/fakebin/yt-dlp"
    check_ok "no-ytdlp install exits zero" run_installer --version v0.1.0-test --no-ytdlp
    check "no-ytdlp does not install yt-dlp" test ! -e "$CASE/root/config/tuitube/yt-dlp"
}

test_smoke_failure_rolls_back() {
    setup_case smoke-failure
    check_ok "seed install for smoke failure" run_installer --version v0.1.0-test
    sha_before=$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')
    shim_before=$(readlink "$CASE/root/bin/tuitube")
    make_release v0.2.0-test "$CASE/release"
    write_executable "$CASE/fail-smoke" '#!/bin/sh
exit 42'
    set +e
    TUITUBE_TEST_SMOKE_COMMAND=$CASE/fail-smoke run_installer --version v0.2.0-test --force >"$CASE/out" 2>"$CASE/err"
    rc=$?
    set -e
    check_eq "smoke failure exits 8" 8 "$rc"
    check_eq "smoke failure restores app" "$sha_before" "$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')"
    check_eq "smoke failure preserves shim" "$shim_before" "$(readlink "$CASE/root/bin/tuitube")"
    backups=$(find "$CASE/root/data" -maxdepth 1 -name 'tuitube.bak.*' -print | wc -l | tr -d ' ')
    check_eq "smoke failure removes backup after rollback" 0 "$backups"
    check "smoke rollback does not report success" test "$(grep -c '^\[success\]' "$CASE/out" || true)" -eq 0
}

test_uninstall_dry_run_no_write() {
    setup_case uninstall-dry-run
    check_ok "install before uninstall dry-run" run_installer --version v0.1.0-test
    before=$(find "$CASE/root" -mindepth 1 -print | sort)
    check_ok "uninstall dry-run exits zero" run_installer --uninstall --dry-run
    after=$(find "$CASE/root" -mindepth 1 -print | sort)
    check_eq "uninstall dry-run leaves test root unchanged" "$before" "$after"
}

test_post_swap_smoke_rollback() {
    setup_case post-swap
    check_ok "seed install for post-swap rollback" run_installer --version v0.1.0-test
    sha_before=$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')
    shim_before=$(readlink "$CASE/root/bin/tuitube")
    rm -rf "$CASE/src-v0.2.0-test"
    mkdir -p "$CASE/src-v0.2.0-test/tuitube-linux-x64"
    cat > "$CASE/src-v0.2.0-test/tuitube-linux-x64/tuitube" <<'BIN'
#!/bin/sh
case "$(pwd)" in
    *.staging.*) exit 0 ;;
esac
exit 1
BIN
    chmod 0755 "$CASE/src-v0.2.0-test/tuitube-linux-x64/tuitube"
    printf 'plugin
' > "$CASE/src-v0.2.0-test/tuitube-linux-x64/tuitube.so"
    printf '{}
' > "$CASE/src-v0.2.0-test/tuitube-linux-x64/tuitube.json"
    ( cd "$CASE/src-v0.2.0-test" && tar -czf "$CASE/release/tuitube-linux-x64.tar.gz" tuitube-linux-x64 )
    ( cd "$CASE/release" && sha256sum tuitube-linux-x64.tar.gz > SHA256SUMS.txt )
    fake_deno_manager
    check_fails "post-swap smoke failure exits 8" 8 run_installer --version v0.2.0-test --install-deno --yes
    check "failed app leaves Deno alone" test ! -e "$CASE/pacman.log"
    check_eq "post-swap smoke failure restores app" "$sha_before" "$(sha256sum "$CASE/root/data/tuitube/tuitube" | awk '{print $1}')"
    check_eq "post-swap smoke failure preserves shim" "$shim_before" "$(readlink "$CASE/root/bin/tuitube")"
    check_eq "post-swap smoke failure restores manifest version" v0.1.0-test "$(jq -r .version "$CASE/root/data/tuitube/.tuitube-install.json")"
    backups=$(find "$CASE/root/data" -maxdepth 1 -name 'tuitube.bak.*' -print | wc -l | tr -d ' ')
    check_eq "post-swap rollback removes backup" 0 "$backups"
}

test_same_version_preserves_ownership() {
    setup_case same-version
    check_ok "install before same-version repair" run_installer --version v0.1.0-test
    check_eq "initial yt-dlp is managed" true "$(jq -r .ytdlp_managed "$CASE/root/data/tuitube/.tuitube-install.json")"
    check_ok "same-version repair exits zero" run_installer --version v0.1.0-test
    check_eq "same-version repair preserves yt-dlp ownership" true "$(jq -r .ytdlp_managed "$CASE/root/data/tuitube/.tuitube-install.json")"
    check_eq "same-version repair preserves yt-dlp path" "$CASE/root/config/tuitube/yt-dlp" "$(jq -r .ytdlp_path "$CASE/root/data/tuitube/.tuitube-install.json")"
}

test_same_version_repairs_stale_binary() {
    setup_case stale-same-version
    check_ok "seed install for stale repair" run_installer --version v0.1.0-test
    write_executable "$CASE/root/data/tuitube/tuitube" '#!/bin/sh
printf "TuiTube v0.0.1-old\n"'
    check_ok "same-version stale binary repairs" run_installer --version v0.1.0-test
    grep -q 'reinstalling v0.1.0-test' "$CASE/out" || { not_ok "stale repair reports reinstall"; return 1; }
    ok "stale repair reports reinstall"
    check_eq "stale repair installs expected binary" "TuiTube v0.1.0-test" "$("$CASE/root/data/tuitube/tuitube" --version)"
}

test_update_repairs_unverifiable_binary() {
    setup_case update-unverifiable-binary
    check_ok "seed install for unverifiable binary" run_installer
    write_executable "$CASE/root/data/tuitube/tuitube" '#!/bin/sh
case "${1:-}" in
    --version) exit 2 ;;
    --help) printf "%s\n" "TuiTube fixture" "  --update" "  --uninstall" ;;
esac'
    check_ok "update of unverifiable binary exits zero" run_installer --update
    check_eq "update repairs unverifiable binary through shim" "TuiTube v0.1.0-test" "$("$CASE/root/bin/tuitube" --version)"
    check_ok "second update of current release exits zero" run_installer --update
    check "current release takes the same-version shortcut" grep -Fq \
        '[success] TuiTube v0.1.0-test is already installed; app files were not changed.' "$CASE/out"
}

test_staged_version_mismatch_rejected() {
    setup_case staged-version-mismatch
    make_release_custom v0.1.0-test "$CASE/release" 'TuiTube fixture
  --update
  --uninstall' 'TuiTube v0.0.1-old' 0
    check_fails "staged version mismatch exits 8" 8 run_installer --version v0.1.0-test
    [ ! -e "$CASE/root/data/tuitube/tuitube" ] || { not_ok "staged version mismatch installs nothing"; return 1; }
    ok "staged version mismatch installs nothing"
}

test_legacy_binary_accepted() {
    setup_case legacy-binary
    make_release_custom v0.1.0-test "$CASE/release" 'TuiTube fixture
  --update
  --uninstall' 'Unknown option: --version' 2
    check_ok "legacy binary install exits zero" run_installer --version v0.1.0-test
    grep -q 'predates --version' "$CASE/out" || { not_ok "legacy binary reports compatibility"; return 1; }
    ok "legacy binary reports compatibility"
    check_ok "pinned legacy reinstall exits zero" run_installer --version v0.1.0-test
    check "legacy reinstall verifies archive checksum" grep -Fq \
        'TuiTube archive checksum verified.' "$CASE/out"
    check "legacy reinstall passes installed smoke check" grep -Fq \
        'Installed TuiTube predates --version; CLI update/uninstall support confirmed' "$CASE/out"
}

test_incompatible_binary_rejected() {
    setup_case incompatible-binary
    make_release_custom v0.1.0-test "$CASE/release" 'TuiTube fixture' 'Unknown option: --version' 2
    check_fails "incompatible binary exits 8" 8 run_installer --version v0.1.0-test
    [ ! -e "$CASE/root/data/tuitube/tuitube" ] || { not_ok "incompatible binary installs nothing"; return 1; }
    ok "incompatible binary installs nothing"
}

test_update_skips_external_ytdlp() {
    setup_case update-external
    check_ok "seed install for external yt-dlp" run_installer --version v0.1.0-test
    write_executable "$CASE/fakebin/yt-dlp" '#!/bin/sh
[ "${1:-}" = "--version" ] && printf "external-2026\n"
exit 0'
    if jq -e '.ytdlp_managed = false | .ytdlp_path = "'"$CASE"'/fakebin/yt-dlp"' \
        "$CASE/root/data/tuitube/.tuitube-install.json" > "$CASE/manifest.json"; then
        cp "$CASE/manifest.json" "$CASE/root/data/tuitube/.tuitube-install.json"
    fi
    check_ok "update with external yt-dlp exits zero" run_installer --update --version v0.1.0-test
    grep -q 'external copy left unchanged' "$CASE/out" || { not_ok "update reports external yt-dlp"; return 1; }
    ok "update reports external yt-dlp"
}

test_update_prompt_flow() {
    setup_case update-prompt
    check_ok "seed install for update prompt" run_installer --version v0.1.0-test
    make_release v0.2.0-test "$CASE/release"
    # Interactive update: only yt-dlp + proceed questions, no upsell prompts.
    # Answers: yt-dlp=Enter (Yes), proceed=Enter.
    write_prompt_input '

'
    check_ok "interactive update exits zero" run_installer_prompt --update --version v0.2.0-test
    if grep -q 'Choose your operation:' "$CASE/out"; then
        not_ok "update flag skips operation menu"
    else
        ok "update flag skips operation menu"
    fi
    if grep -q 'Install ffmpeg\|Install the TuiTube plugin\|desktop app entry' "$CASE/out"; then
        not_ok "update never suggests installing additional packages"
    else
        ok "update never suggests installing additional packages"
    fi
    _up_questions=$(grep -c 'Choose \[1-' "$CASE/out" || true)
    check_eq "update asks exactly two questions" 2 "$_up_questions"
    grep -q 'Update TuiTube-managed yt-dlp?' "$CASE/out" || { not_ok "update asks yt-dlp question"; return 1; }
    ok "update asks yt-dlp question"
    grep -q 'Update summary:' "$CASE/out" || { not_ok "update prints update summary"; return 1; }
    ok "update prints update summary"
    grep -q 'Operation       Update' "$CASE/out" || { not_ok "update summary shows operation row"; return 1; }
    ok "update summary shows operation row"
    grep -q 'Proceed with update?' "$CASE/out" || { not_ok "update asks proceed-with-update question"; return 1; }
    ok "update asks proceed-with-update question"
    if grep -q 'Proceed with installation?' "$CASE/out"; then
        not_ok "update does not reuse installation wording"
    else
        ok "update does not reuse installation wording"
    fi
    check "update applied new version" grep -q '0.2.0-test' "$CASE/root/data/tuitube/.tuitube-install.json"
    check_eq "version update prints one truthful result" 1 "$(grep -Fxc '[success] TuiTube updated successfully: v0.1.0-test -> v0.2.0-test.' "$CASE/out")"
}

test_update_prompt_ytdlp_decline() {
    setup_case update-prompt-no
    check_ok "seed install for yt-dlp decline" run_installer --version v0.1.0-test
    make_release v0.2.0-test "$CASE/release"
    # Answers: yt-dlp=2 (No), proceed=Enter.
    write_prompt_input '2
'
    check_ok "update decline yt-dlp exits zero" run_installer_prompt --update --version v0.2.0-test
    grep -q 'yt-dlp          Skip' "$CASE/out" || { not_ok "declined yt-dlp shows Skip in summary"; return 1; }
    ok "declined yt-dlp shows Skip in summary"
}

test_update_menu_operation() {
    setup_case update-menu
    check_ok "seed install for menu update" run_installer --version v0.1.0-test
    make_release v0.2.0-test "$CASE/release"
    # Interactive run with no mode flag: pick Update from the operation menu.
    # Answers: menu=2 (Update), yt-dlp=Enter (Yes), proceed=Enter.
    write_prompt_input '2


'
    check_ok "menu-driven update exits zero" run_installer_prompt --version v0.2.0-test
    grep -q 'Update summary:' "$CASE/out" || { not_ok "menu update shows update summary"; return 1; }
    ok "menu update shows update summary"
    if grep -q 'Install ffmpeg\|Install the TuiTube plugin' "$CASE/out"; then
        not_ok "menu update never upsells packages"
    else
        ok "menu update never upsells packages"
    fi
}

test_menu_uninstall_operation() {
    setup_case menu-uninstall
    check_ok "seed install for menu uninstall" run_installer --version v0.1.0-test
    # Interactive run with no mode flag: pick Uninstall from the operation menu.
    # Only one question (the menu) is consumed; uninstall never re-prompts.
    write_prompt_input '3'
    check_ok "menu-driven uninstall exits zero" run_installer_prompt --version v0.1.0-test
    check "menu uninstall removes app directory" test ! -e "$CASE/root/data/tuitube"
    check "menu uninstall removes PATH shim" test ! -L "$CASE/root/bin/tuitube"
    check "menu uninstall removes managed desktop launcher" test ! -e "$CASE/root/data/applications/tuitube.desktop"
    _mu_questions=$(grep -c 'Choose \[1-' "$CASE/out" || true)
    check_eq "menu uninstall asks exactly one question" 1 "$_mu_questions"
    if grep -q 'Proceed with installation?\|Proceed with update?' "$CASE/out"; then
        not_ok "menu uninstall never shows proceed confirmation"
    else
        ok "menu uninstall never shows proceed confirmation"
    fi
}

test_update_never_invokes_package_manager() {
    setup_case update-no-pm
    rm -f "$CASE/fakebin/ffmpeg"
    write_executable "$CASE/fakebin/pacman" '#!/bin/sh
printf "%s\n" "$*" >> "'"$CASE"'/pacman.log"'
    write_executable "$CASE/fakebin/sudo" '#!/bin/sh
exec "$@"'
    check_ok "seed install for update no-pm" run_installer --version v0.1.0-test
    check_ok "update never invokes package manager" run_installer --update --version v0.1.0-test
    check "update made no package-manager call" test ! -s "$CASE/pacman.log"
}

test_update_rejects_install_flags() {
    setup_case update-flags
    check_fails "update with install-ffmpeg exits 2" 2 run_installer --update --install-ffmpeg --yes
    check_fails "update with no-ytdlp exits 2" 2 run_installer --update --no-ytdlp
}

test_uninstall_preserves_unrelated_shim() {
    setup_case unrelated-shim
    check_ok "install before unrelated-shim test" run_installer --version v0.1.0-test
    rm -f "$CASE/root/bin/tuitube"
    ln -s /bin/true "$CASE/root/bin/tuitube"
    check_ok "uninstall with unrelated shim exits zero" run_installer --uninstall
    check "uninstall preserves unrelated shim" test -L "$CASE/root/bin/tuitube"
    check_eq "unrelated shim target unchanged" /bin/true "$(readlink "$CASE/root/bin/tuitube")"
}

test_uninstall_preserves_user_data() {
    setup_case uninstall
    check_ok "install before uninstall" run_installer --version v0.1.0-test
    printf '{"user":true}\n' > "$CASE/root/config/tuitube/tuitube.json"
    printf 'fav\n' > "$CASE/root/config/tuitube/favlist.json"
    printf 'hist\n' > "$CASE/root/config/tuitube/history.json"
    printf 'database\n' > "$CASE/root/config/tuitube/history.sqlite3"
    printf 'media\n' > "$CASE/root/config/tuitube/downloads.txt"
    check_ok "uninstall exits zero" run_installer --uninstall
    check "uninstall does not report install success" test "$(grep -c '^\[success\]' "$CASE/out" || true)" -eq 0
    check "app directory removed" test ! -e "$CASE/root/data/tuitube"
    check "PATH shim removed" test ! -L "$CASE/root/bin/tuitube"
    check "uninstall removes managed desktop launcher" test ! -e "$CASE/root/data/applications/tuitube.desktop"
    check_eq "uninstall preserves config" '{"user":true}' "$(cat "$CASE/root/config/tuitube/tuitube.json")"
    check_eq "uninstall preserves favorites" fav "$(cat "$CASE/root/config/tuitube/favlist.json")"
    check_eq "uninstall preserves history" hist "$(cat "$CASE/root/config/tuitube/history.json")"
    check_eq "uninstall preserves history.sqlite3" database "$(cat "$CASE/root/config/tuitube/history.sqlite3")"
    check "uninstall removes managed yt-dlp" test ! -e "$CASE/root/config/tuitube/yt-dlp"
}

test_uninstall_unmanaged_files_preserved() {
    setup_case uninstall-unmanaged
    check_ok "install before unmanaged preservation" run_installer --version v0.1.0-test
    printf 'user file\n' > "$CASE/root/data/tuitube/notes.txt"
    check_ok "uninstall with unmanaged file exits zero" run_installer --uninstall
    preserved=$(find "$CASE/root/data" -maxdepth 1 -name 'tuitube.preserved.*' -print | head -n 1)
    check "unmanaged install moved to preserved directory" test -n "$preserved"
    check_eq "unmanaged file survives uninstall" 'user file' "$(cat "$preserved/notes.txt")"
}

test_plugin_install_and_uninstall() {
    setup_case plugin
    check_ok "plugin install exits zero" run_installer --version v0.1.0-test --install-plugin
    check "plugin copied to mpv scripts" test -f "$CASE/root/config/mpv/scripts/tuitube.so"
    check_ok "plugin uninstall exits zero" run_installer --uninstall
    check "managed plugin removed" test ! -e "$CASE/root/config/mpv/scripts/tuitube.so"
}

test_update_refreshes_managed_plugin() {
    setup_case update-managed-plugin
    plugin_target=$CASE/root/config/mpv/scripts/tuitube.so
    write_executable "$CASE/fakebin/yt-dlp" '#!/bin/sh
exit 0'
    check_ok "seed install with managed plugin for update" run_installer --install-plugin --version v0.1.0-test
    make_release v0.2.0-test "$CASE/release"
    write_prompt_input '2
'
    check_ok "declining plugin refresh still updates the app" run_installer_prompt --update --version v0.2.0-test
    check "update asks about refreshing the managed plugin" grep -Fq 'Update the TuiTube-managed mpv plugin?' "$CASE/out"
    check "declined plugin refresh shows Skip in summary" grep -Fq 'mpv plugin      Skip' "$CASE/out"
    check_eq "update applied the new app version" 'TuiTube v0.2.0-test' "$("$CASE/root/bin/tuitube" --version)"
    check_eq "declining plugin refresh preserves the mpv scripts copy" plugin-v0.1.0-test "$(cat "$plugin_target")"

    write_prompt_input '
'
    check_ok "accepting the default refreshes the stale plugin" run_installer_prompt --update --version v0.2.0-test
    check "plugin refresh recommends option 1" grep -Fxq '  1) Yes (recommended)' "$CASE/out"
    check_eq "same-version update repairs the mpv scripts copy" plugin-v0.2.0-test "$(cat "$plugin_target")"
    check "same-version plugin repair skips the app swap" grep -Fq '[success] TuiTube v0.2.0-test is already installed; app files were not changed.' "$CASE/out"

    make_release v0.3.0-test "$CASE/release"
    check_ok "unattended update with managed plugin exits zero" run_installer --update --yes --version v0.3.0-test
    check_eq "unattended update refreshes the mpv scripts copy" plugin-v0.3.0-test "$(cat "$plugin_target")"
    check_ok "uninstall after plugin update exits zero" run_installer --uninstall
    check "updated plugin remains managed" test ! -e "$plugin_target"
}

test_update_preserves_unmanaged_plugin() {
    setup_case update-unmanaged-plugin
    plugin_target=$CASE/root/config/mpv/scripts/tuitube.so
    check_ok "seed install without a managed plugin" run_installer --version v0.1.0-test
    mkdir -p "$(dirname "$plugin_target")"
    printf 'manual plugin\n' > "$plugin_target"
    make_release v0.2.0-test "$CASE/release"
    check_ok "update with a manually installed plugin exits zero" run_installer --update --version v0.2.0-test
    check_eq "update preserves the manually installed plugin" 'manual plugin' "$(cat "$plugin_target")"
}

test_interactive_update_reports_plugin_symlink() {
    setup_case update-plugin-symlink
    write_executable "$CASE/fakebin/yt-dlp" '#!/bin/sh
exit 0'
    check_ok "seed managed plugin before symlink conflict" run_installer --install-plugin --version v0.1.0-test
    plugin_target=$CASE/root/config/mpv/scripts/tuitube.so
    plugin_source=$CASE/development-plugin.so
    printf 'development plugin\n' > "$plugin_source"
    rm -f "$plugin_target"
    ln -s "$plugin_source" "$plugin_target"
    # Operation=Update, refresh managed plugin=Yes, proceed=Yes.
    write_prompt_input '2


'
    check_fails "interactive update rejects plugin symlink with exit 9" 9 run_installer_prompt --version v0.1.0-test
    check "plugin conflict explains the link" grep -Fq 'Cannot update the mpv plugin: the plugin location is a link to another file.' "$CASE/err"
    check "plugin conflict identifies the plugin location" grep -Fq "Plugin location: $plugin_target" "$CASE/err"
    check "plugin conflict identifies the linked file" grep -Fq "Links to: $plugin_source" "$CASE/err"
    check "plugin conflict explains how to keep the existing plugin" grep -Fq 'choose No when asked to update the mpv plugin.' "$CASE/err"
    check "plugin conflict explains how to install the release plugin" grep -Fq 'rename the link shown above, then run the installer again and choose Yes.' "$CASE/err"
    check "conflicting development symlink is preserved" test -L "$plugin_target"
    check_eq "development plugin contents are preserved" 'development plugin' "$(cat "$plugin_source")"
    check "failed interactive update reports rollback" grep -Fq '[rollback] Previous app and PATH state restored' "$CASE/out"
    check "failed interactive update does not report success" test "$(grep -c '^\[success\]' "$CASE/out" || true)" -eq 0
}

test_manifest_special_paths() {
    setup_case special-paths
    special="$CASE/root/data/with space \"quote\" ü"
    special_bin="$CASE/root/bin special 'quoted'"
    check_ok "special-character install path exits zero" run_installer --version v0.1.0-test --install-dir "$special" --bin-dir "$special_bin"
    expected_command=$(printf '%s' "$special_bin/tuitube" | sed "s/'/'\\''/g")
    check "shell command quotes spaces and single quotes" grep -Fq "Run: '$expected_command'" "$CASE/out"
    check "manifest exists under special path" test -f "$special/.tuitube-install.json"
    if command -v jq >/dev/null 2>&1; then
        check_eq "manifest preserves special install path" "$special" "$(jq -r .install_dir "$special/.tuitube-install.json")"
    fi
}

test_launcher_special_character_path() {
    setup_case launcher-special
    special="$CASE/root/data/with space \"quote\" ü"
    check_ok "special-character install exits zero" run_installer --version v0.1.0-test --install-dir "$special"
    check "desktop launcher exists for special path" test -f "$CASE/root/data/applications/tuitube.desktop"
    grep -F "Exec=" "$CASE/root/data/applications/tuitube.desktop" | grep -F 'with space' >/dev/null 2>&1 &&
        ok "desktop launcher Exec contains the special path" ||
        not_ok "desktop launcher Exec contains the special path"
    if command -v desktop-file-validate >/dev/null 2>&1; then
        check "special-path desktop entry validates" desktop-file-validate "$CASE/root/data/applications/tuitube.desktop"
    fi
}

test_launcher_unwritable_dir_nonfatal() {
    setup_case launcher-unwritable
    mkdir -p "$CASE/root/data"
    printf 'not a directory\n' > "$CASE/root/data/applications"
    check_ok "install with unwritable launcher dir exits zero" run_installer --version v0.1.0-test
    check "app installed despite launcher failure" test -x "$CASE/root/data/tuitube/tuitube"
    check_eq "launcher failure leaves no entry" 'not a directory' "$(cat "$CASE/root/data/applications")"
}

test_uninstall_preserves_modified_launcher() {
    setup_case launcher-modified
    check_ok "install for modified launcher test" run_installer --version v0.1.0-test
    printf '[Desktop Entry]\nType=Application\nName=Custom\nExec=/usr/bin/other\n' > "$CASE/root/data/applications/tuitube.desktop"
    check_ok "uninstall with modified launcher exits zero" run_installer --uninstall
    check "modified launcher preserved" test -f "$CASE/root/data/applications/tuitube.desktop"
    check_eq "modified launcher content unchanged" 'Name=Custom' "$(sed -n '3p' "$CASE/root/data/applications/tuitube.desktop")"
}

test_uninstall_preserves_foreign_launcher() {
    setup_case launcher-foreign
    check_ok "install for foreign launcher test" run_installer --version v0.1.0-test
    printf '[Desktop Entry]\nType=Application\nName=Foreign\nExec=/usr/bin/foreign\n' > "$CASE/root/data/applications/foreign.desktop"
    check_ok "uninstall with foreign launcher exits zero" run_installer --uninstall
    check "foreign launcher preserved" test -f "$CASE/root/data/applications/foreign.desktop"
    check "managed launcher removed" test ! -e "$CASE/root/data/applications/tuitube.desktop"
}

test_uninstall_preserves_outside_launcher_path() {
    setup_case launcher-outside
    check_ok "install for outside launcher test" run_installer --version v0.1.0-test
    mkdir -p "$CASE/outside"
    cp "$CASE/root/data/applications/tuitube.desktop" "$CASE/outside/tuitube.desktop"
    if command -v jq >/dev/null 2>&1; then
        _ol_json=$(cat "$CASE/root/data/tuitube/.tuitube-install.json")
        printf '%s\n' "$_ol_json" | jq --arg lp "$CASE/outside/tuitube.desktop" '.launcher_path = $lp' > "$CASE/manifest-edit.json"
        cp "$CASE/manifest-edit.json" "$CASE/root/data/tuitube/.tuitube-install.json"
        check_ok "uninstall with outside launcher path exits zero" run_installer --uninstall
        check "outside launcher preserved" test -f "$CASE/outside/tuitube.desktop"
    else
        say "skip: outside launcher path test requires jq"
    fi
}

test_uninstall_pre_launcher_manifest() {
    setup_case launcher-old-manifest
    check_ok "install for old manifest test" run_installer --version v0.1.0-test
    if command -v jq >/dev/null 2>&1; then
        printf '%s\n' "$(cat "$CASE/root/data/tuitube/.tuitube-install.json")" |
            jq 'del(.launcher_managed, .launcher_path)' > "$CASE/manifest-old.json"
        cp "$CASE/manifest-old.json" "$CASE/root/data/tuitube/.tuitube-install.json"
    else
        sed -i '/"launcher_managed"/d;/"launcher_path"/d' "$CASE/root/data/tuitube/.tuitube-install.json"
    fi
    check_ok "uninstall with pre-launcher manifest exits zero" run_installer --uninstall
    check "pre-launcher uninstall leaves launcher" test -f "$CASE/root/data/applications/tuitube.desktop"
}

test_checksum_formats() {
    setup_case checksum-format
    make_release v0.1.0-test "$CASE/release"
    hash=$(sha256sum "$CASE/release/tuitube-linux-x64.tar.gz" | awk '{print $1}')
    printf '%s *tuitube-linux-x64.tar.gz\r\n' "$hash" > "$CASE/release/SHA256SUMS.txt"
    check_ok "one-space asterisk CRLF checksum accepted" run_installer --version v0.1.0-test
}

test_duplicate_checksum() {
    setup_case duplicate-checksum
    check_ok "seed install for duplicate checksum" run_installer --version v0.1.0-test
    make_release v0.2.0-test "$CASE/release"
    hash=$(sha256sum "$CASE/release/tuitube-linux-x64.tar.gz" | awk '{print $1}')
    printf '%s  tuitube-linux-x64.tar.gz\n%s  tuitube-linux-x64.tar.gz\n' "$hash" "$hash" > "$CASE/release/SHA256SUMS.txt"
    check_fails "duplicate checksum exits 6" 6 run_installer --version v0.2.0-test
}

test_archive_traversal() {
    setup_case traversal
    mkdir -p "$CASE/evil/tuitube-linux-x64"
    printf 'bad\n' > "$CASE/evil/tuitube-linux-x64/../escape"
    ( cd "$CASE/evil/tuitube-linux-x64" && tar -czf "$CASE/release/tuitube-linux-x64.tar.gz" --transform='s|^\.\./escape|../escape|' ../escape )
    ( cd "$CASE/release" && sha256sum tuitube-linux-x64.tar.gz > SHA256SUMS.txt )
    check_fails "archive traversal exits 7" 7 run_installer --version v0.1.0-test
}

test_manifest_missing_refuses_uninstall() {
    setup_case missing-manifest
    check_ok "install for missing-manifest test" run_installer --version v0.1.0-test
    rm -f "$CASE/root/data/tuitube/.tuitube-install.json"
    check_fails "uninstall without manifest exits 9" 9 run_installer --uninstall
    check "uninstall without manifest preserves app" test -x "$CASE/root/data/tuitube/tuitube"
}

test_api_resolution_without_jq() {
    setup_case no-jq
    make_tool_bin "$CASE/jqless-bin"
    ln -sf "$CASE/fakebin/mpv" "$CASE/jqless-bin/mpv"
    PATH=$CASE/jqless-bin HOME=$CASE/home sh "$INSTALLER" > "$CASE/out" 2> "$CASE/err" || {
        not_ok "API resolution without jq exits zero"
        sed -n '1,80p' "$CASE/out" >&2
        sed -n '1,80p' "$CASE/err" >&2
        return 0
    }
    ok "API resolution without jq exits zero"
    if grep -q 'v0.1.0-test installed' "$CASE/out"; then
        ok "API resolver picks newest eligible release without jq"
    else
        not_ok "API resolver picks newest eligible release without jq"
    fi
}

test_atom_fallback() {
    setup_case atom-fallback
    make_release v0.1.0 "$CASE/release"
    cat > "$CASE/releases.atom" <<'ATOM'
<feed>
  <entry><link href="https://github.com/TuiVibe/TuiTube/releases/tag/v0.1.1-1"/></entry>
  <entry><link href="https://github.com/TuiVibe/TuiTube/releases/tag/v0.1.0"/></entry>
</feed>
ATOM
    rm -f "$CASE/releases.json"
    if make_tool_bin "$CASE/system-bin"
    PATH=$CASE/fakebin:$CASE/system-bin HOME=$CASE/home TUITUBE_FALLBACK_TAG= sh "$INSTALLER" > "$CASE/out" 2> "$CASE/err"; then
        ok "Atom fallback exits zero"
        if grep -q 'v0.1.0 installed' "$CASE/out"; then
            ok "Atom fallback selects valid tag"
        else
            not_ok "Atom fallback selects valid tag"
        fi
    else
        not_ok "Atom fallback exits zero"
        sed -n '1,80p' "$CASE/out" >&2
        sed -n '1,80p' "$CASE/err" >&2
    fi
}

test_embedded_fallback() {
    setup_case embedded-fallback
    make_release v0.1.0 "$CASE/release"
    rm -f "$CASE/releases.json" "$CASE/releases.atom"
    if make_tool_bin "$CASE/system-bin"
    PATH=$CASE/fakebin:$CASE/system-bin HOME=$CASE/home TUITUBE_FALLBACK_TAG=v0.1.0 sh "$INSTALLER" > "$CASE/out" 2> "$CASE/err"; then
        ok "embedded fallback exits zero"
        if grep -q 'v0.1.0 installed' "$CASE/out"; then
            ok "embedded fallback selects valid tag"
        else
            not_ok "embedded fallback selects valid tag"
        fi
    else
        not_ok "embedded fallback exits zero"
        sed -n '1,80p' "$CASE/out" >&2
        sed -n '1,80p' "$CASE/err" >&2
    fi
}

test_unsafe_archive_paths() {
    setup_case unsafe-archive
    mkdir -p "$CASE/unsafe/tuitube-linux-x64"
    printf 'exe\n' > "$CASE/unsafe/tuitube-linux-x64/tuitube"
    printf 'plugin\n' > "$CASE/unsafe/tuitube-linux-x64/tuitube.so"
    printf '{}\n' > "$CASE/unsafe/tuitube-linux-x64/tuitube.json"
    printf 'evil\n' > "$CASE/unsafe/evil"
    ( cd "$CASE/unsafe" && tar -czf "$CASE/release/tuitube-linux-x64.tar.gz" --transform='s|^evil$|tuitube-linux-x64/../../evil|' evil tuitube-linux-x64 )
    ( cd "$CASE/release" && sha256sum tuitube-linux-x64.tar.gz > SHA256SUMS.txt )
    check_fails "archive path traversal exits 7" 7 run_installer --version v0.1.0-test
}

test_ytdlp_checksum_mismatch() {
    setup_case ytdlp-checksum
    printf '0000000000000000000000000000000000000000000000000000000000000000  yt-dlp_linux\n' > "$CASE/release-ytdlp/SHA2-256SUMS"
    check_fails "yt-dlp checksum mismatch exits 6" 6 run_installer --version v0.1.0-test
    check "yt-dlp checksum failure installs no app" test ! -e "$CASE/root/data/tuitube"
}

test_path_conflict() {
    setup_case path-conflict
    write_executable "$CASE/fakebin/tuitube" '#!/bin/sh
exit 0'
    check_fails "unrelated PATH tuitube conflict exits 4" 4 run_installer --version v0.1.0-test
    check "PATH conflict creates no install dir" test ! -e "$CASE/root/data/tuitube"
}

test_icon_preserved_when_modified() {
    setup_case icon-modified
    check_ok "icon install exits zero" run_installer --version v0.1.0-test
    printf 'custom icon\n' > "$CASE/root/data/icons/hicolor/256x256/apps/tuitube.png"
    check_ok "uninstall with modified icon exits zero" run_installer --uninstall
    check_eq "modified icon preserved" 'custom icon' "$(cat "$CASE/root/data/icons/hicolor/256x256/apps/tuitube.png")"
}

test_iconless_release_compatible() {
    setup_case iconless
    rm -f "$CASE/src-v0.1.0-test/tuitube-linux-x64/tuitube.png"
    ( cd "$CASE/src-v0.1.0-test" && tar -czf "$CASE/release/tuitube-linux-x64.tar.gz" tuitube-linux-x64 )
    ( cd "$CASE/release" && sha256sum tuitube-linux-x64.tar.gz > SHA256SUMS.txt )
    check_ok "icon-less release install exits zero" run_installer --version v0.1.0-test
    check "icon-less release installs app" test -x "$CASE/root/data/tuitube/tuitube"
    check "icon-less release creates launcher" test -f "$CASE/root/data/applications/tuitube.desktop"
    if grep -q '^Icon=' "$CASE/root/data/applications/tuitube.desktop"; then
        not_ok "icon-less launcher omits Icon key"
    else
        ok "icon-less launcher omits Icon key"
    fi
}

fake_deno_manager() {
    rm -f "$CASE/fakebin/deno"
    write_executable "$CASE/fakebin/id" '#!/bin/sh
echo 1000'
    write_executable "$CASE/fakebin/sudo" '#!/bin/sh
exec "$@"'
    write_executable "$CASE/fakebin/pacman" '#!/bin/sh
base=$TUITUBE_TEST_ROOT/..
echo "$*" >> "$base/pacman.log"
test -f "$TUITUBE_TEST_ROOT/data/tuitube/.tuitube-install.json" || exit 1
cp "$base/fakebin/mpv" "$base/fakebin/deno"'
}

test_deno_consent() {
    setup_case deno-consent
    cp "$CASE/fakebin/deno" "$CASE/fakebin/pacman"
    check_ok "present Deno is left alone" run_installer --install-deno --yes
    check "reports presence only" grep -Fq 'Deno found on PATH' "$CASE/out"
    check "neither Deno nor manager executed" test ! -e "$CASE/root/deno-ran"

    setup_case deno-recheck
    fake_deno_manager
    write_executable "$CASE/add-deno" '#!/bin/sh
bin=$TUITUBE_TEST_ROOT/../fakebin
cp "$bin/mpv" "$bin/deno"'
    TUITUBE_TEST_SMOKE_COMMAND=$CASE/add-deno check_ok "Deno appears during setup" run_installer --install-deno --yes
    check "recheck prevents unnecessary package call" test ! -e "$CASE/pacman.log"

    setup_case deno-default
    fake_deno_manager
    check_fails "Deno requires confirmation" 2 run_installer --install-deno
    for flag in --update --uninstall --no-ytdlp; do
        check_fails "Deno rejects $flag even in dry runs" 2 run_installer --install-deno --yes --dry-run "$flag"
    done
    check_ok "Deno preview" run_installer --dry-run --install-deno --yes
    check "preview names pacman" grep -Fq 'would install Deno with pacman' "$CASE/out"
    check "preview leaves app absent" test ! -e "$CASE/root/data/tuitube"
    check_ok "default dry run" run_installer --dry-run
    check "preview offers manual setup" grep -Fq 'https://docs.deno.com/' "$CASE/err"
    for answers in '1\n2\nq' '1\n2' '1\n2\n1\n1\n2'; do
        printf '%b\n' "$answers" > "$CASE/prompt-input"
        check_ok "cancel, EOF or final refusal exits cleanly" run_installer_prompt
        check "cancelled before app install" test ! -e "$CASE/root/data/tuitube"
        check "Deno prompt reached" grep -Fq 'Deno helps yt-dlp' "$CASE/out"
    done
    printf '1\n2\n2\n1\n1\n' > "$CASE/prompt-input"
    check_ok "option 2 skips Deno" run_installer_prompt
    check "summary skips Deno" grep -Eq 'Deno +Skip' "$CASE/out"
    check "skipping gives manual setup" grep -Fq 'https://docs.deno.com/' "$CASE/err"
    check_ok "yes alone skips Deno" run_installer --yes
    check_ok "redirected input skips Deno" run_installer_no_seam </dev/null
    check_ok "no yt-dlp suppresses Deno" run_installer --no-ytdlp
    check_eq "no Deno advice" '' "$(grep -h 'Deno' "$CASE/out" "$CASE/err" || true)"
    check_ok "update skips Deno" run_installer --update
    write_prompt_input '2

'
    check_ok "menu update skips Deno" run_installer_prompt
    check_eq "no Deno prompt on update" '' "$(grep 'Deno' "$CASE/out" || true)"
    write_prompt_input '3'
    check_ok "menu uninstall skips Deno" run_installer_prompt
    check "no Deno package calls without consent" test ! -e "$CASE/pacman.log"
}

test_deno_install() {
    setup_case deno-install
    fake_deno_manager
    cp "$CASE/release-ytdlp/yt-dlp_linux" "$CASE/fakebin/yt-dlp"
    rm -f "$CASE/fakebin/ffmpeg"
    # Install, skip plugin and FFmpeg, install Deno, accept launcher and proceed.
    printf '1\n2\n2\n\n1\n1\n' > "$CASE/prompt-input"
    check_ok "Enter installs Deno with external yt-dlp" run_installer_prompt
    check "summary discloses Deno manager and elevation" grep -Eiq 'Deno.*pacman.*elevation' "$CASE/out"
    check "summary explains Deno ownership" grep -Fq 'managed separately' "$CASE/out"
    check "detect newly installed Deno" grep -Fq 'Deno found on PATH' "$CASE/out"
    check_eq "one pacman invocation" '-S --needed --noconfirm deno' "$(cat "$CASE/pacman.log")"
    rm -f "$CASE/fakebin/deno" "$CASE/pacman.log"
    write_executable "$CASE/fakebin/id" '#!/bin/sh
echo 0'
    rm -f "$CASE/fakebin/sudo"
    check_ok "same-version root Deno repair" run_installer --install-deno --yes
    check "repair skips app replacement" grep -Fq 'app files were not changed' "$CASE/out"
    check_eq "repair calls pacman once" '-S --needed --noconfirm deno' "$(cat "$CASE/pacman.log")"
    check_ok "uninstall after Deno install" run_installer --uninstall
    check "external Deno survives" test -x "$CASE/fakebin/deno"
}

test_deno_warnings() {
    for reason in unsupported privileges failure stale; do
        setup_case "deno-$reason"
        fake_deno_manager
        case $reason in
            unsupported) mv "$CASE/fakebin/pacman" "$CASE/fakebin/apt-get" ;;
            privileges) rm -f "$CASE/fakebin/sudo" ;;
            failure) write_executable "$CASE/fakebin/pacman" '#!/bin/sh
exit 1' ;;
            stale) write_executable "$CASE/fakebin/pacman" '#!/bin/sh
exit 0' ;;
        esac
        check_ok "Deno $reason preserves app result" run_installer --install-deno --yes
        check_eq "one app success" 1 "$(grep -c '^\[success\]' "$CASE/out")"
        check "no false Deno success" test "$(grep -Fc 'Deno found on PATH' "$CASE/out" || true)" -eq 0
        check "Deno $reason manual recovery" grep -Fq 'https://docs.deno.com/' "$CASE/err"
        check "no unsupported manager or elevation bypass" test ! -e "$CASE/pacman.log"
        if [ "$reason" = stale ]; then
            check "stale PATH advice" grep -Fq 'restart mpv' "$CASE/err"
        fi
    done
}

test_ffmpeg_prompt_default_yes() {
    setup_case ffmpeg-default
    rm -f "$CASE/fakebin/ffmpeg"
    write_executable "$CASE/fakebin/sudo" '#!/bin/sh
exec "$@"'
    write_executable "$CASE/fakebin/pacman" "#!/bin/sh
printf '%s\\n' \"\$*\" >> '$CASE/pacman.log'"
    # Answers: menu=Enter, plugin=Enter, ffmpeg=Enter (Install), launcher=Enter, proceed=Enter.
    write_prompt_input '




'
    check_ok "ffmpeg default prompt install exits zero" run_installer_prompt --version v0.1.0-test
    check "ffmpeg prompt shown" grep -q 'Install ffmpeg to enable higher-quality video downloads?' "$CASE/out"
    check "ffmpeg install invoked" test -s "$CASE/pacman.log"
    check "ffmpeg row in summary" grep -q 'ffmpeg          Install' "$CASE/out"
    check "ffmpeg discloses package manager and elevation" grep -Fq 'system package manager (pacman); it may request elevation.' "$CASE/out"
    check "ffmpeg explains separate rollback" grep -Fq 'System package changes are separate from app rollback.' "$CASE/out"
}

test_ffmpeg_failure_does_not_hide_app_success() {
    setup_case ffmpeg-failure
    rm -f "$CASE/fakebin/ffmpeg"
    write_executable "$CASE/fakebin/sudo" '#!/bin/sh
exec "$@"'
    write_executable "$CASE/fakebin/pacman" '#!/bin/sh
exit 1'
    check_ok "failed optional ffmpeg install does not fail TuiTube" run_installer --version v0.1.0-test --install-ffmpeg --yes
    check_eq "app success is still reported" 1 "$(grep -Fxc '[success] TuiTube v0.1.0-test installed successfully.' "$CASE/out")"
    check "optional ffmpeg failure is explained on stderr" grep -Fq '[warn] ffmpeg is not installed; downloads may be limited' "$CASE/err"
    check "false ffmpeg success claim is absent" test "$(grep -Fc 'ffmpeg installed for merged downloads' "$CASE/out" || true)" -eq 0
}

test_ffmpeg_prompt_no_and_yes_flag() {
    setup_case ffmpeg-no
    rm -f "$CASE/fakebin/ffmpeg"
    write_executable "$CASE/fakebin/sudo" '#!/bin/sh
exec "$@"'
    write_executable "$CASE/fakebin/pacman" "#!/bin/sh
printf '%s\\n' \"\$*\" >> '$CASE/pacman.log'"
    # Answers: menu=Enter, plugin=Enter, ffmpeg=2 (No), launcher=Enter, proceed=Enter.
    write_prompt_input '

2


'
    check_ok "ffmpeg No prompt install exits zero" run_installer_prompt --version v0.1.0-test
    check "ffmpeg No skips package manager" test ! -s "$CASE/pacman.log"
    check "ffmpeg Skip row in summary" grep -q 'ffmpeg          Skip' "$CASE/out"
    check_fails "install-ffmpeg without yes exits 2" 2 run_installer --install-ffmpeg
}

cleanup_root() {
    rm -rf "$ROOT"
}

trap cleanup_root EXIT
say "TAP version 13"
test_help
test_unsupported_arch
test_color_modes
test_dry_run_no_write
test_happy_path_and_idempotency
test_success_result_modes
test_prompt_defaults_enter
test_prompt_plugin_declined
test_prompt_launcher_declined_fresh
test_prompt_cancel_proceed_no_changes
test_prompt_invalid_then_valid
test_prompt_yes_skips_prompts
test_prompt_dry_run_and_uninstall_no_prompts
test_prompt_missing_mpv_no_prompt
test_prompt_fallback_line_once
test_no_seam_redirected_no_prompt
test_prompt_reinstall_skips_launcher_question
test_prompt_reinstall_managed_plugin_no_row
test_upgrade_preserves_user_files
test_checksum_mismatch
test_missing_archive
test_corrupt_archive
test_missing_mpv
test_no_ytdlp
test_smoke_failure_rolls_back
test_uninstall_dry_run_no_write
test_post_swap_smoke_rollback
test_same_version_preserves_ownership
test_same_version_repairs_stale_binary
test_update_repairs_unverifiable_binary
test_staged_version_mismatch_rejected
test_legacy_binary_accepted
test_incompatible_binary_rejected
test_update_skips_external_ytdlp
test_update_prompt_flow
test_update_prompt_ytdlp_decline
test_update_menu_operation
test_menu_uninstall_operation
test_update_never_invokes_package_manager
test_update_rejects_install_flags
test_uninstall_preserves_unrelated_shim
test_uninstall_preserves_user_data
test_uninstall_unmanaged_files_preserved
test_plugin_install_and_uninstall
test_update_refreshes_managed_plugin
test_update_preserves_unmanaged_plugin
test_interactive_update_reports_plugin_symlink
test_manifest_special_paths
test_launcher_special_character_path
test_launcher_unwritable_dir_nonfatal
test_uninstall_preserves_modified_launcher
test_uninstall_preserves_foreign_launcher
test_uninstall_preserves_outside_launcher_path
test_uninstall_pre_launcher_manifest
test_checksum_formats
test_duplicate_checksum
test_archive_traversal
test_manifest_missing_refuses_uninstall
test_api_resolution_without_jq
test_atom_fallback
test_embedded_fallback
test_unsafe_archive_paths
test_ytdlp_checksum_mismatch
test_path_conflict
test_icon_preserved_when_modified
test_iconless_release_compatible
test_ffmpeg_prompt_default_yes
test_ffmpeg_prompt_no_and_yes_flag
test_ffmpeg_failure_does_not_hide_app_success
test_deno_consent
test_deno_install
test_deno_warnings
say ""
say "$PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
