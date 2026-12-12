#!/bin/sh
#
# TuiTube one-line installer for Linux and WSL.
# Windows/MSYS2 users must run install.ps1 instead.
#
set -eu
set -f
umask 022

PROG=install.sh
DEFAULT_FALLBACK_TAG=v0.1.6
DEFAULT_RELEASES_API_URL='https://api.github.com/repos/TuiVibe/TuiTube/releases?per_page=20'
DEFAULT_RELEASES_ATOM_URL='https://github.com/TuiVibe/TuiTube/releases.atom'
DEFAULT_RELEASES_BASE_URL='https://github.com/TuiVibe/TuiTube/releases/download'
DEFAULT_YTDLP_RELEASES_BASE_URL='https://github.com/yt-dlp/yt-dlp/releases/download'
ARCHIVE_NAME=tuitube-linux-x64.tar.gz
ARCHIVE_TOP=tuitube-linux-x64

VERSION=
INSTALL_DIR_OPT=
BIN_DIR_OPT=
WITH_YTDLP=0
NO_YTDLP=0
INSTALL_MPV=0
INSTALL_FFMPEG=0
INSTALL_DENO=0
UPDATE_MODE=0
INSTALL_PLUGIN=0
UNINSTALL=0
DRY_RUN=0
ASSUME_YES=0
FORCE=0
SHOW_HELP=0
LAUNCHER_ENABLED=1
PROMPT_INPUT_FD=3
PROMPT_SUPPORTED=0
PROMPT_OPENED=0
PROMPT_RESULT=
COLOR_MODE=auto
COLOR_OUT=0
COLOR_ERR=0

OS_NAME=
ARCH_NAME=
HOME_DIR=
CONFIG_HOME=
DATA_HOME=
CACHE_HOME=
CONFIG_DIR=
CACHE_DIR=
INSTALL_DIR=
BIN_DIR=
SHIM_PATH=
PLUGIN_DIR=
PLUGIN_TARGET=
PLUGIN_SOURCE=
ICON_DIR=
ICON_PATH=
ICON_SOURCE=
ICON_MANAGED=0
ICON_CHANGED=0
ICON_EXISTED=0
ICON_BACKUP=
ICON_NEW_INSTALLED=0
YTDLP_TARGET=
TEST_ROOT=
HAVE_JQ=0

RESOLVED_VERSION=
RELEASE_BASE=
ARCHIVE_URL=
SUMS_URL=
YTDLP_BASE=
YTDLP_SUMS_URL=
YTDLP_VERSION=

TEMP_DIR=
STAGING_DIR=
STAGED_APP=
BACKUP_DIR=
MANIFEST_FILE=
OLD_MANIFEST_OK=0
OLD_VERSION=
OLD_YTDLP_MANAGED=0
OLD_YTDLP_PATH=
OLD_PLUGIN_MANAGED=0
OLD_PLUGIN_PATHS_FILE=
OLD_MANAGED_FILES_FILE=
OLD_PRESERVED_FILES_FILE=
LAUNCHER_DIR=
LAUNCHER_PATH=
LAUNCHER_MANAGED=0
LAUNCHER_CHANGED=0
LAUNCHER_EXISTED=0
LAUNCHER_OLD_TARGET=
LAUNCHER_WRITTEN=0
OLD_LAUNCHER_MANAGED=0
OLD_LAUNCHER_PATH=

MUTATION_STARTED=0
INSTALL_SUCCESS=0
ROLLBACK_DONE=0
APP_SWAPPED=0
APP_BACKED_UP=0
SHIM_CHANGED=0
SHIM_EXISTED=0
SHIM_OLD_TARGET=
YTDLP_NEW_INSTALLED=0
YTDLP_REPLACED=0
YTDLP_REPLACED_BACKUP=
PLUGIN_NEW_INSTALLED=0
PLUGIN_EXISTED=0
PLUGIN_BACKUP=
MPV_INSTALLED_BY_INSTALLER=0
FFMPEG_INSTALLED_BY_INSTALLER=0

YTDLP_MANAGED=0
YTDLP_PATH=
YTDLP_READY=0
YTDLP_FORCE_REPLACE=0
YTDLP_UPDATE_CONSENT=0
YTDLP_UPDATE_AVAILABLE=0
YTDLP_UPDATE_CURRENT=
YTDLP_UPDATE_LATEST=
MANIFEST_STATE_READY=0
PLUGIN_MANAGED=0
PLUGIN_PATHS_FILE=
MANAGED_FILES_FILE=

usage() {
    cat <<'EOF'
TuiTube installer for Linux and WSL (x86_64)

Usage:
  install.sh [options]

Options:
  --version <tag>       Install a specific release tag (for example v0.1.4)
  --install-dir <dir>   Override the application directory (absolute path)
  --bin-dir <dir>       Override the PATH shim directory (absolute path)
  --with-ytdlp          Compatibility no-op; yt-dlp is installed by default when absent
  --no-ytdlp            Do not download yt-dlp; warn when it is absent
  --install-mpv         Install mpv with the system package manager when missing
  --install-ffmpeg      Install ffmpeg with the system package manager when missing
  --install-deno        Install missing Deno with pacman (requires --yes)
  --update              Refresh TuiTube-managed dependencies and app files
  --install-plugin      Copy tuitube.so into the user's mpv/scripts directory
  --uninstall           Remove installer-managed files and the PATH shim
  --dry-run             Print planned actions without changing files or PATH
  --yes                 Skip prompts and confirm package-manager installation
  --force               Replace a manual/portable app install or conflicting plugin
  --help                Show this help and exit

Defaults:
  app:    ${XDG_DATA_HOME:-$HOME/.local/share}/tuitube
  shim:   ${XDG_BIN_HOME:-$HOME/.local/bin}/tuitube
  yt-dlp: ${XDG_CONFIG_HOME:-$HOME/.config}/tuitube/yt-dlp
  plugin: ${XDG_CONFIG_HOME:-$HOME/.config}/mpv/scripts/tuitube.so
  launcher: ${XDG_DATA_HOME:-$HOME/.local/share}/applications/tuitube.desktop

Update:
  Re-run the same command. Uninstall with --uninstall.

Environment overrides:
  TUITUBE_RELEASE_BASE_URL, TUITUBE_RELEASES_API_URL,
  TUITUBE_RELEASES_ATOM_URL, TUITUBE_FALLBACK_TAG,
  TUITUBE_YTDLP_BASE_URL, TUITUBE_YTDLP_SUMS_URL,
  TUITUBE_YTDLP_VERSION, TUITUBE_INSTALLER_COLOR.

  TUITUBE_INSTALLER_COLOR=auto|always|never controls ANSI stage colors;
  auto disables them when output is redirected, TERM=dumb, or NO_COLOR is set.

The installer verifies SHA256SUMS.txt before extracting or running anything.
EOF
}

log_line() { printf '%s\n' "$*"; }

log_styled() {
    _ls_fd=$1
    _ls_color=$2
    _ls_prefix=$3
    _ls_message=$4
    _ls_format='\033[%sm%s\033[0m %s\n'
    if [ "${5:-0}" -eq 1 ]; then
        _ls_format='\033[%sm%s %s\033[0m\n'
    fi
    if [ "$_ls_fd" -eq 1 ]; then
        _ls_use=$COLOR_OUT
    else
        _ls_use=$COLOR_ERR
    fi
    if [ "$_ls_use" -eq 1 ]; then
        if [ "$_ls_fd" -eq 1 ]; then
            printf "$_ls_format" "$_ls_color" "$_ls_prefix" "$_ls_message"
        else
            printf "$_ls_format" "$_ls_color" "$_ls_prefix" "$_ls_message" >&2
        fi
    else
        if [ "$_ls_fd" -eq 1 ]; then
            printf '%s %s\n' "$_ls_prefix" "$_ls_message"
        else
            printf '%s %s\n' "$_ls_prefix" "$_ls_message" >&2
        fi
    fi
}

log_check() { log_styled 1 36 '[check]' "$*"; }
log_download() { log_styled 1 34 '[download]' "$*"; }
log_verify() { log_styled 1 32 '[verify]' "$*"; }
log_install() { log_styled 1 32 '[install]' "$*"; }
log_success() { log_styled 1 32 '[success]' "$*" 1; }
log_rollback() { log_styled 1 35 '[rollback]' "$*"; }
log_warn() { log_styled 2 33 '[warn]' "$*"; }
log_error() { log_styled 2 31 '[error]' "$*"; }

fail() {
    _fail_code=$1
    _fail_stage=$2
    _fail_recovery=$3
    log_error "Failed stage: $_fail_stage"
    log_error "Recovery: $_fail_recovery"
    exit "$_fail_code"
}

usage_error() {
    log_error "$1"
    log_error "Run '$PROG --help' for usage."
    exit 2
}

prompt_supported() {
    [ "$ASSUME_YES" -eq 0 ] || return 1
    [ "$DRY_RUN" -eq 0 ] || return 1
    [ "$UNINSTALL" -eq 0 ] || return 1
    [ "${TUITUBE_TEST_NONINTERACTIVE:-0}" != 1 ] || return 1
    if [ "${TUITUBE_TEST_FORCE_PROMPT:-0}" = 1 ]; then
        [ -n "${TUITUBE_TEST_PROMPT_INPUT:-}" ] && [ -r "$TUITUBE_TEST_PROMPT_INPUT" ]
        return $?
    fi
    [ -t 1 ] || [ -t 2 ] || return 1
    [ -r /dev/tty ] && [ -w /dev/tty ]
}

prompt_open() {
    PROMPT_OPENED=0
    if [ "${TUITUBE_TEST_FORCE_PROMPT:-0}" = 1 ] && [ -n "${TUITUBE_TEST_PROMPT_INPUT:-}" ]; then
        if [ -r "$TUITUBE_TEST_PROMPT_INPUT" ]; then
            exec 4< "$TUITUBE_TEST_PROMPT_INPUT"
            PROMPT_INPUT_FD=4
            PROMPT_OPENED=1
            return 0
        fi
        return 1
    fi
    if (exec 3<>/dev/tty) 2>/dev/null && exec 3<>/dev/tty; then
        PROMPT_INPUT_FD=3
        PROMPT_OPENED=1
        return 0
    fi
    { exec 3<&-; } 2>/dev/null || :
    { exec 3>&-; } 2>/dev/null || :
    return 1
}

prompt_close() {
    if [ "$PROMPT_OPENED" -eq 1 ]; then
        if [ "$PROMPT_INPUT_FD" -eq 4 ]; then
            { exec 4<&-; } 2>/dev/null || :
        else
            { exec 3<&-; } 2>/dev/null || :
            { exec 3>&-; } 2>/dev/null || :
        fi
        PROMPT_OPENED=0
    fi
}

prompt_print() {
    if [ "$PROMPT_INPUT_FD" -eq 4 ]; then
        printf '%s\n' "$1"
    else
        printf '%s\n' "$1" >&3
    fi
}

print_welcome() {
    if [ "$NO_YTDLP" -eq 1 ]; then
        _pw_ytdlp='yt-dlp will not be installed; downloads/search fallback may be unavailable.'
    else
        _pw_ytdlp='yt-dlp will be installed if it is missing.'
    fi
    prompt_print 'TuiTube installer'
    prompt_print ''
    prompt_print "Install location: $INSTALL_DIR"
    prompt_print 'Choose an action and review the plan before continuing.'
    prompt_print 'Press Enter to accept the first option; enter q to cancel.'
    prompt_print "$_pw_ytdlp"
    if [ "$UPDATE_MODE" -eq 0 ]; then
        prompt_print 'A desktop app entry can be created.'
    fi
    if [ "$UPDATE_MODE" -eq 1 ]; then
        prompt_print 'Update mode: TuiTube-managed dependencies may be refreshed after confirmation.'
    fi
}

print_success() {
    _ps_outcome=$1
    log_line ''
    case $_ps_outcome in
        installed) log_success "TuiTube $RESOLVED_VERSION installed successfully." ;;
        updated) log_success "TuiTube updated successfully: $OLD_VERSION -> $RESOLVED_VERSION." ;;
        reinstalled) log_success "TuiTube $RESOLVED_VERSION reinstalled successfully." ;;
        current) log_success "TuiTube $RESOLVED_VERSION is already installed; app files were not changed." ;;
    esac
    log_line ''
    log_line "  Location  $INSTALL_DIR"
    log_line "  Command   $SHIM_PATH"
    if [ "$LAUNCHER_MANAGED" -eq 1 ] && [ -n "$LAUNCHER_PATH" ] && [ -f "$LAUNCHER_PATH" ]; then
        log_line "  App menu  $LAUNCHER_PATH"
    fi
    log_line ''
    if path_contains_bin; then
        log_line 'Run: tuitube'
    else
        _ps_quoted=$(printf '%s' "$SHIM_PATH" | sed "s/'/'\\''/g")
        log_line "Run: '$_ps_quoted'"
    fi
    if [ "$LAUNCHER_MANAGED" -eq 1 ] && [ -n "$LAUNCHER_PATH" ] && [ -f "$LAUNCHER_PATH" ]; then
        log_line 'You can also open TuiTube from your application menu.'
    fi
    log_line 'Update: tuitube --update'
    log_line 'Uninstall: tuitube --uninstall'
    log_line 'In TuiTube: F1 for shortcuts; Ctrl+, for Settings.'
    if [ "$PLUGIN_MANAGED" -eq 1 ]; then
        log_line 'In mpv: F12 opens TuiTube.'
    fi
}

# ask_menu <question> <option1> [option2 ...]
# Renders N numbered options; Enter or empty input selects option 1 everywhere.
# q/EOF cancels. Result lands in PROMPT_RESULT as the 1-based option number or 'cancel'.
ask_menu() {
    _am_question=$1
    shift
    _am_count=$#
    _am_attempt=0
    _am_line=
    PROMPT_RESULT=
    while [ "$_am_attempt" -lt 5 ]; do
        _am_attempt=$((_am_attempt + 1))
        prompt_print ''
        prompt_print "$_am_question"
        _am_n=0
        for _am_option in "$@"; do
            _am_n=$((_am_n + 1))
            prompt_print "  $_am_n) $_am_option"
        done
        prompt_print "Choose [1-$_am_count, Enter=1]:"
        if IFS= read -r _am_line <&$PROMPT_INPUT_FD; then
            _am_line=${_am_line%
}
            while [ "$_am_line" != "${_am_line# }" ] || [ "$_am_line" != "${_am_line#	}" ]; do
                _am_line=${_am_line# }
                _am_line=${_am_line#	}
            done
            while [ "$_am_line" != "${_am_line% }" ] || [ "$_am_line" != "${_am_line%	}" ]; do
                _am_line=${_am_line% }
                _am_line=${_am_line%	}
            done
            case $_am_line in
                '')
                    PROMPT_RESULT=1
                    return 0
                    ;;
                q|Q|quit|QUIT|Quit|cancel|CANCEL|Cancel)
                    PROMPT_RESULT=cancel
                    return 0
                    ;;
                *[!0-9]*)
                    prompt_print "Enter a number from 1 to $_am_count (or q to cancel)."
                    ;;
                *)
                    if [ "$_am_line" -ge 1 ] && [ "$_am_line" -le "$_am_count" ]; then
                        PROMPT_RESULT=$_am_line
                        return 0
                    fi
                    prompt_print "Enter a number from 1 to $_am_count (or q to cancel)."
                    ;;
            esac
        else
            PROMPT_RESULT=cancel
            return 0
        fi
    done
    PROMPT_RESULT=cancel
    return 0
}

# print_summary_row <label> <value> — aligned two-column row for the proceed summary.
print_summary_row() {
    prompt_print "$(printf '  %-16s%s' "$1" "$2")"
}

cancel_install() {
    prompt_close
    log_line 'Installation cancelled; nothing was changed.'
    exit 0
}

setup_color() {
    case ${TUITUBE_INSTALLER_COLOR:-auto} in
        always)
            COLOR_MODE=always
            COLOR_OUT=1
            COLOR_ERR=1
            ;;
        never)
            COLOR_MODE=never
            ;;
        auto|'')
            COLOR_MODE=auto
            if [ -n "${NO_COLOR:-}" ] || [ "${TERM:-}" = dumb ]; then
                return 0
            fi
            if [ -t 1 ]; then COLOR_OUT=1; fi
            if [ -t 2 ]; then COLOR_ERR=1; fi
            ;;
        *)
            usage_error "TUITUBE_INSTALLER_COLOR must be auto, always, or never"
            ;;
    esac
}

normalize_path() {
    _np_path=$1
    case $_np_path in
        /*) ;;
        *) return 1 ;;
    esac
    _np_old_ifs=$IFS
    IFS=/
    set -- $_np_path
    IFS=$_np_old_ifs
    _np_out=
    for _np_comp do
        case $_np_comp in
            ''|.) ;;
            ..) _np_out=${_np_out%/*} ;;
            *) _np_out=$_np_out/$_np_comp ;;
        esac
    done
    [ -n "$_np_out" ] || _np_out=/
    printf '%s\n' "$_np_out"
}

path_within() {
    _pw_child=$(normalize_path "$1") || return 1
    _pw_parent=$(normalize_path "$2") || return 1
    [ "$_pw_child" = "$_pw_parent" ] && return 0
    [ "$_pw_parent" = / ] && return 0
    case $_pw_child in
        "$_pw_parent"/*) return 0 ;;
    esac
    return 1
}

path_is_ancestor_or_same() {
    _pa_child=$(normalize_path "$1") || return 1
    _pa_parent=$(normalize_path "$2") || return 1
    [ "$_pa_parent" = "$_pa_child" ] && return 0
    [ "$_pa_child" = / ] && return 0
    case $_pa_parent in
        "$_pa_child"/*) return 0 ;;
    esac
    return 1
}

validate_tag() {
    _vt_tag=$1
    case $_vt_tag in
        ''|*..*|*[!0-9A-Za-z._-]*) return 1 ;;
        v*) _vt_rest=${_vt_tag#v} ;;
        *) _vt_rest=$_vt_tag ;;
    esac
    [ -n "$_vt_rest" ] || return 1
    return 0
}

validate_source() {
    case $1 in
        http://*|https://*|file:///*|/*) return 0 ;;
        *) return 1 ;;
    esac
}

json_array_from_file() {
    _jaf_file=$1
    if [ ! -s "$_jaf_file" ]; then
        printf '[]'
        return 0
    fi
    awk '
        function esc(s) {
            gsub(/\\/, "\\\\\\\\", s)
            gsub(/"/, "\\\"", s)
            gsub(/\t/, "\\t", s)
            gsub(/\r/, "\\r", s)
            return s
        }
        BEGIN { ORS = ""; printf "["; first = 1 }
        {
            if (!first) printf ","
            printf "\"%s\"", esc($0)
            first = 0
        }
        END { print "]" }
    ' "$_jaf_file"
}

parse_args() {
    while [ "$#" -gt 0 ]; do
        case $1 in
            --help|-h) SHOW_HELP=1; shift ;;
            --version)
                [ "$#" -ge 2 ] || usage_error "--version requires a tag"
                VERSION=$2; shift 2 ;;
            --version=*) VERSION=${1#--version=}; shift ;;
            --install-dir)
                [ "$#" -ge 2 ] || usage_error "--install-dir requires a path"
                INSTALL_DIR_OPT=$2; shift 2 ;;
            --install-dir=*) INSTALL_DIR_OPT=${1#--install-dir=}; shift ;;
            --bin-dir)
                [ "$#" -ge 2 ] || usage_error "--bin-dir requires a path"
                BIN_DIR_OPT=$2; shift 2 ;;
            --bin-dir=*) BIN_DIR_OPT=${1#--bin-dir=}; shift ;;
            --with-ytdlp) WITH_YTDLP=1; shift ;;
            --no-ytdlp) NO_YTDLP=1; shift ;;
            --install-mpv) INSTALL_MPV=1; shift ;;
            --install-ffmpeg) INSTALL_FFMPEG=1; shift ;;
            --install-deno) INSTALL_DENO=1; shift ;;
            --update) UPDATE_MODE=1; shift ;;
            --install-plugin) INSTALL_PLUGIN=1; shift ;;
            --uninstall) UNINSTALL=1; shift ;;
            --dry-run) DRY_RUN=1; shift ;;
            --yes) ASSUME_YES=1; shift ;;
            --force) FORCE=1; shift ;;
            *) usage_error "Unknown option: $1" ;;
        esac
    done

    [ "$SHOW_HELP" -eq 1 ] && return 0
    [ -n "$VERSION" ] && ! validate_tag "$VERSION" && usage_error "Invalid release tag: $VERSION"
    [ "$WITH_YTDLP" -eq 1 ] && [ "$NO_YTDLP" -eq 1 ] &&
        usage_error "--with-ytdlp and --no-ytdlp cannot be combined"
    [ "$INSTALL_MPV" -eq 1 ] && [ "$ASSUME_YES" -eq 0 ] &&
        usage_error "--install-mpv requires --yes to consent to package-manager installation"
    [ "$INSTALL_FFMPEG" -eq 1 ] && [ "$ASSUME_YES" -eq 0 ] &&
        usage_error "--install-ffmpeg requires --yes to consent to package-manager installation"
    if [ "$INSTALL_DENO" -eq 1 ]; then
        [ "$ASSUME_YES" -eq 1 ] || usage_error "--install-deno requires --yes"
        [ "$UPDATE_MODE" -eq 0 ] && [ "$UNINSTALL" -eq 0 ] && [ "$NO_YTDLP" -eq 0 ] ||
            usage_error "--install-deno cannot be combined with --update, --uninstall or --no-ytdlp"
    fi
    if [ "$UPDATE_MODE" -eq 1 ]; then
        [ "$INSTALL_MPV" -eq 0 ] ||
            usage_error "--update cannot be combined with --install-mpv"
        [ "$INSTALL_FFMPEG" -eq 0 ] ||
            usage_error "--update cannot be combined with --install-ffmpeg"
        [ "$NO_YTDLP" -eq 0 ] ||
            usage_error "--update cannot be combined with --no-ytdlp"
    fi
    if [ "$UNINSTALL" -eq 1 ]; then
        [ "$INSTALL_PLUGIN" -eq 0 ] ||
            usage_error "--uninstall cannot be combined with --install-plugin"
        [ "$INSTALL_MPV" -eq 0 ] ||
            usage_error "--uninstall cannot be combined with --install-mpv"
        [ "$INSTALL_FFMPEG" -eq 0 ] ||
            usage_error "--uninstall cannot be combined with --install-ffmpeg"
        [ "$UPDATE_MODE" -eq 0 ] ||
            usage_error "--uninstall cannot be combined with --update"
        [ "$NO_YTDLP" -eq 0 ] ||
            usage_error "--uninstall cannot be combined with --no-ytdlp"
    fi
}

detect_platform() {
    OS_NAME=$(uname -s 2>/dev/null || true)
    ARCH_NAME=$(uname -m 2>/dev/null || true)
    case $OS_NAME in
        Linux) ;;
        MINGW*|MSYS*|CYGWIN*)
            fail 3 "Unsupported shell environment: $OS_NAME" \
                "Run install.ps1 from Windows PowerShell instead."
            ;;
        *)
            fail 3 "Unsupported operating system: ${OS_NAME:-unknown}" \
                "TuiTube installs on Linux x86_64 and Windows x86_64 only."
            ;;
    esac
    case $ARCH_NAME in
        x86_64|amd64) ;;
        *)
            fail 3 "Unsupported architecture: ${ARCH_NAME:-unknown}" \
                "Use the x86_64 release archive; ARM and 32-bit builds are not provided."
            ;;
    esac
}

setup_paths() {
    TEST_ROOT=${TUITUBE_TEST_ROOT:-}
    if [ -n "$TEST_ROOT" ]; then
        case $TEST_ROOT in
            /*) ;;
            *) usage_error "TUITUBE_TEST_ROOT must be an absolute path" ;;
        esac
        TEST_ROOT=$(normalize_path "$TEST_ROOT") ||
            usage_error "TUITUBE_TEST_ROOT is not a valid path"
        [ "$TEST_ROOT" != / ] ||
            usage_error "TUITUBE_TEST_ROOT cannot be /"
        [ -d "$TEST_ROOT" ] ||
            usage_error "TUITUBE_TEST_ROOT must already exist"
        HOME_DIR=$TEST_ROOT/home
        CONFIG_HOME=$TEST_ROOT/config
        DATA_HOME=$TEST_ROOT/data
        CACHE_HOME=$TEST_ROOT/cache
        CONFIG_DIR=$CONFIG_HOME/tuitube
        CACHE_DIR=$CACHE_HOME/tuitube
        INSTALL_DIR=$DATA_HOME/tuitube
        BIN_DIR=$TEST_ROOT/bin
        PLUGIN_DIR=$CONFIG_HOME/mpv/scripts
        LAUNCHER_DIR=$TEST_ROOT/data/applications
        ICON_DIR=$TEST_ROOT/data/icons/hicolor/256x256/apps
    else
        HOME_DIR=${HOME:-}
        [ -n "$HOME_DIR" ] ||
            fail 4 "HOME is not set" "Set HOME and re-run the installer."
        case $HOME_DIR in
            /*) ;;
            *) fail 4 "HOME is not an absolute path" "Set HOME to an absolute directory." ;;
        esac
        HOME_DIR=$(normalize_path "$HOME_DIR") ||
            fail 4 "HOME is not a valid path" "Set HOME to an absolute directory."
        CONFIG_HOME=${XDG_CONFIG_HOME:-$HOME_DIR/.config}
        DATA_HOME=${XDG_DATA_HOME:-$HOME_DIR/.local/share}
        CACHE_HOME=${XDG_CACHE_HOME:-$HOME_DIR/.cache}
        case $CONFIG_HOME in /*) ;; *) fail 4 "XDG_CONFIG_HOME must be absolute" "Unset it or use an absolute path." ;; esac
        case $DATA_HOME in /*) ;; *) fail 4 "XDG_DATA_HOME must be absolute" "Unset it or use an absolute path." ;; esac
        case $CACHE_HOME in /*) ;; *) fail 4 "XDG_CACHE_HOME must be absolute" "Unset it or use an absolute path." ;; esac
        CONFIG_HOME=$(normalize_path "$CONFIG_HOME")
        DATA_HOME=$(normalize_path "$DATA_HOME")
        CACHE_HOME=$(normalize_path "$CACHE_HOME")
        CONFIG_DIR=$CONFIG_HOME/tuitube
        CACHE_DIR=$CACHE_HOME/tuitube
        INSTALL_DIR=$DATA_HOME/tuitube
        BIN_DIR=${XDG_BIN_HOME:-$HOME_DIR/.local/bin}
        case $BIN_DIR in /*) ;; *) fail 4 "XDG_BIN_HOME must be absolute" "Unset it or use an absolute path." ;; esac
        BIN_DIR=$(normalize_path "$BIN_DIR")
        PLUGIN_DIR=$CONFIG_HOME/mpv/scripts
        LAUNCHER_DIR=$DATA_HOME/applications
        ICON_DIR=$DATA_HOME/icons/hicolor/256x256/apps
    fi

    if [ -n "$INSTALL_DIR_OPT" ]; then
        case $INSTALL_DIR_OPT in /*) ;; *) usage_error "--install-dir must be absolute" ;; esac
        INSTALL_DIR=$(normalize_path "$INSTALL_DIR_OPT") ||
            usage_error "--install-dir is not a valid path"
    fi
    if [ -n "$BIN_DIR_OPT" ]; then
        case $BIN_DIR_OPT in /*) ;; *) usage_error "--bin-dir must be absolute" ;; esac
        BIN_DIR=$(normalize_path "$BIN_DIR_OPT") ||
            usage_error "--bin-dir is not a valid path"
    fi

    [ "$INSTALL_DIR" != / ] || usage_error "--install-dir cannot be /"
    [ "$INSTALL_DIR" != "$HOME_DIR" ] || usage_error "--install-dir cannot be the home directory"
    [ "$BIN_DIR" != / ] || usage_error "--bin-dir cannot be /"
    [ "$BIN_DIR" != "$HOME_DIR" ] || usage_error "--bin-dir cannot be the home directory"
    [ "$BIN_DIR" != "$INSTALL_DIR" ] || usage_error "--bin-dir cannot equal --install-dir"

    path_is_ancestor_or_same "$INSTALL_DIR" "$CONFIG_DIR" &&
        usage_error "--install-dir cannot contain the TuiTube config directory"
    path_is_ancestor_or_same "$INSTALL_DIR" "$CACHE_DIR" &&
        usage_error "--install-dir cannot contain the TuiTube cache directory"
    path_is_ancestor_or_same "$INSTALL_DIR" "$CONFIG_HOME" &&
        usage_error "--install-dir cannot contain the config home directory"
    path_is_ancestor_or_same "$INSTALL_DIR" "$CACHE_HOME" &&
        usage_error "--install-dir cannot contain the cache home directory"
    path_is_ancestor_or_same "$INSTALL_DIR" "$DATA_HOME" &&
        usage_error "--install-dir cannot contain the data home directory"
    path_is_ancestor_or_same "$INSTALL_DIR" "$LAUNCHER_DIR" &&
        usage_error "--install-dir cannot contain the desktop launcher directory"

    if [ -n "$TEST_ROOT" ]; then
        path_within "$INSTALL_DIR" "$TEST_ROOT" ||
            usage_error "--install-dir must be beneath TUITUBE_TEST_ROOT"
        path_within "$BIN_DIR" "$TEST_ROOT" ||
            usage_error "--bin-dir must be beneath TUITUBE_TEST_ROOT"
        path_within "$CONFIG_DIR" "$TEST_ROOT" ||
            usage_error "config directory escapes TUITUBE_TEST_ROOT"
        path_within "$PLUGIN_DIR" "$TEST_ROOT" ||
            usage_error "plugin directory escapes TUITUBE_TEST_ROOT"
        path_within "$LAUNCHER_DIR" "$TEST_ROOT" ||
            usage_error "launcher directory escapes TUITUBE_TEST_ROOT"
    fi

    SHIM_PATH=$BIN_DIR/tuitube
    LAUNCHER_PATH=$LAUNCHER_DIR/tuitube.desktop
    PLUGIN_TARGET=$PLUGIN_DIR/tuitube.so
    ICON_PATH=$ICON_DIR/tuitube.png
    YTDLP_TARGET=$CONFIG_DIR/yt-dlp
}

detect_tools() {
    DOWNLOADER=
    if command -v curl >/dev/null 2>&1; then
        DOWNLOADER=curl
    elif command -v wget >/dev/null 2>&1; then
        DOWNLOADER=wget
    fi
    [ -n "$DOWNLOADER" ] ||
        fail 4 "Neither curl nor wget is available" \
            "Install curl (for example: sudo apt install curl) and re-run."
    command -v awk >/dev/null 2>&1 ||
        fail 4 "awk is required" "Install awk (usually provided by gawk or mawk) and re-run."
    command -v tar >/dev/null 2>&1 ||
        fail 4 "tar is required" "Install tar and re-run."
    if command -v sha256sum >/dev/null 2>&1; then
        SHA256_TOOL=sha256sum
    elif command -v shasum >/dev/null 2>&1; then
        SHA256_TOOL=shasum
    else
        fail 4 "No SHA-256 tool is available" \
            "Install coreutils (sha256sum) or Perl shasum and re-run."
    fi
    command -v mktemp >/dev/null 2>&1 ||
        fail 4 "mktemp is required" "Install coreutils and re-run."
    command -v jq >/dev/null 2>&1 && HAVE_JQ=1 || HAVE_JQ=0
}

sha256_file() {
    if [ "$SHA256_TOOL" = sha256sum ]; then
        sha256sum "$1" | awk '{ print tolower($1) }'
    else
        shasum -a 256 "$1" | awk '{ print tolower($1) }'
    fi
}

file_url_to_path() {
    awk -v url="$1" '
        function hexval(c) {
            c = tolower(c)
            if (c >= "0" && c <= "9") return c + 0
            return index("abcdef", c) + 9
        }
        BEGIN {
            s = substr(url, 8)
            if (substr(s, 1, 10) == "localhost/") s = substr(s, 10)
            out = ""
            i = 1
            while (i <= length(s)) {
                c = substr(s, i, 1)
                if (c == "%" && i + 2 <= length(s)) {
                    out = out sprintf("%c", hexval(substr(s, i + 1, 1)) * 16 + hexval(substr(s, i + 2, 1)))
                    i += 3
                } else {
                    out = out c
                    i++
                }
            }
            print out
        }
    '
}

fetch_once() {
    _fo_url=$1
    _fo_dest=$2
    _fo_rc=0
    _fo_code=
    case $_fo_url in
        file:///*)
            _fo_path=$(file_url_to_path "$_fo_url")
            if [ -f "$_fo_path" ]; then
                cp "$_fo_path" "$_fo_dest"
                return 0
            fi
            return 2
            ;;
        /*)
            if [ -f "$_fo_url" ]; then
                cp "$_fo_url" "$_fo_dest"
                return 0
            fi
            return 2
            ;;
    esac
    case $_fo_url in
        http://*|https://*|file://*) ;;
        *) return 2 ;;
    esac
    if [ "$DOWNLOADER" = curl ]; then
        _fo_code=$(curl -sS -L --connect-timeout 10 --max-time 300 \
            -o "$_fo_dest" -w '%{http_code}' "$_fo_url" 2>"$TEMP_DIR/fetch.err") ||
            _fo_rc=$?
        if [ "$_fo_rc" -ne 0 ]; then
            rm -f "$_fo_dest"
            case $_fo_code in 404|410) return 2 ;; esac
            return 1
        fi
        case $_fo_code in
            2??|000) return 0 ;;
            404|410) rm -f "$_fo_dest"; return 2 ;;
            *) rm -f "$_fo_dest"; return 1 ;;
        esac
    fi
    wget -q -O "$_fo_dest" "$_fo_url" 2>"$TEMP_DIR/fetch.err" || _fo_rc=$?
    if [ "$_fo_rc" -ne 0 ]; then
        if grep -q '404' "$TEMP_DIR/fetch.err" 2>/dev/null; then
            rm -f "$_fo_dest"
            return 2
        fi
        rm -f "$_fo_dest"
        return 1
    fi
    return 0
}

fetch_retry() {
    _fr_url=$1
    _fr_dest=$2
    _fr_attempts=${3:-3}
    _fr_i=1
    while [ "$_fr_i" -le "$_fr_attempts" ]; do
        _fr_rc=0
        fetch_once "$_fr_url" "$_fr_dest" || _fr_rc=$?
        [ "$_fr_rc" -eq 0 ] && return 0
        [ "$_fr_rc" -eq 2 ] && return 2
        [ "$_fr_rc" -eq 4 ] && return 4
        if [ "$_fr_i" -lt "$_fr_attempts" ]; then
            case $_fr_i in
                1) sleep 2 ;;
                2) sleep 4 ;;
                *) sleep 8 ;;
            esac
        fi
        _fr_i=$((_fr_i + 1))
    done
    return 1
}

fetch_required() {
    _fq_url=$1
    _fq_dest=$2
    _fq_label=$3
    _fq_attempts=${4:-3}
    _fq_rc=0
    log_download "Downloading $_fq_label: $_fq_url"
    fetch_retry "$_fq_url" "$_fq_dest" "$_fq_attempts" || _fq_rc=$?
    case $_fq_rc in
        0) return 0 ;;
        2) fail 5 "$_fq_label was not found" "Check the tag or URL, then re-run." ;;
        4) fail 4 "Download tool is unavailable" "Install curl or wget and re-run." ;;
        *) fail 5 "$_fq_label download failed" "Check your network/proxy and re-run, or pass --version <tag>." ;;
    esac
}

fetch_release_api() {
    _fra_url=$1
    _fra_dest=$2
    case $_fra_url in
        file:///*|/*)
            fetch_once "$_fra_url" "$_fra_dest"
            return $?
            ;;
    esac
    case $_fra_url in
        http://*|https://*) ;;
        *) return 2 ;;
    esac
    if [ "$DOWNLOADER" = curl ]; then
        _fra_rc=0
        _fra_code=
        _fra_code=$(curl -sS -L --connect-timeout 10 --max-time 60 \
            -H 'User-Agent: TuiTube-Installer' \
            -H 'Accept: application/vnd.github+json' \
            -o "$_fra_dest" -w '%{http_code}' "$_fra_url" 2>"$TEMP_DIR/fetch.err") ||
            _fra_rc=$?
        if [ "$_fra_rc" -ne 0 ]; then
            rm -f "$_fra_dest"
            case $_fra_code in
                404|410) return 2 ;;
            esac
            return 1
        fi
        case $_fra_code in
            2??|000) return 0 ;;
            404|410) rm -f "$_fra_dest"; return 2 ;;
            *) rm -f "$_fra_dest"; return 1 ;;
        esac
    fi
    wget -q --header='User-Agent: TuiTube-Installer' \
        --header='Accept: application/vnd.github+json' \
        -O "$_fra_dest" "$_fra_url" 2>"$TEMP_DIR/fetch.err" || _fra_rc=$?
    if [ "$_fra_rc" -ne 0 ]; then
        rm -f "$_fra_dest"
        return 1
    fi
    return 0
}

checksum_lookup() {
    _cl_file=$1
    _cl_target=$2
    [ -f "$_cl_file" ] || return 1
    awk -v target="$_cl_target" '
        { sub(/\r$/, "") }
        {
            if (match($0, /^[0-9A-Fa-f]+/)) {
                digest = substr($0, RSTART, RLENGTH)
                rest = substr($0, RLENGTH + 1)
                if (rest ~ /^[ \t]/) {
                    sub(/^[ \t]+/, "", rest)
                    if (substr(rest, 1, 1) == "*") rest = substr(rest, 2)
                    if (rest == target) {
                        count++
                        if (length(digest) == 64) print tolower(digest)
                        else invalid = 1
                    }
                }
            }
        }
        END { if (count != 1 || invalid) exit 1 }
    ' "$_cl_file"
}

verify_checksum() {
    _vc_file=$1
    _vc_sums=$2
    _vc_name=$3
    _vc_label=$4
    _vc_expected=
    _vc_rc=0
    _vc_expected=$(checksum_lookup "$_vc_sums" "$_vc_name") || _vc_rc=$?
    [ "$_vc_rc" -eq 0 ] && [ -n "$_vc_expected" ] ||
        fail 6 "No unique valid checksum for $_vc_name" \
            "Verify SHA256SUMS.txt was published for this release; do not bypass verification."
    _vc_actual=$(sha256_file "$_vc_file")
    _vc_actual=$(printf '%s' "$_vc_actual" | tr 'A-F' 'a-f')
    if [ "$_vc_actual" != "$_vc_expected" ]; then
        fail 6 "$_vc_label checksum mismatch" \
            "Delete the partial download and re-run; report the release if this persists."
    fi
    log_verify "$_vc_label checksum verified."
}

json_tag_from_file() {
    _jt_file=$1
    if [ "$HAVE_JQ" -eq 1 ]; then
        jq -r '.tag_name // empty' "$_jt_file" 2>/dev/null || true
    else
        awk '
            function skipws(s, i) {
                while (i <= length(s)) {
                    c = substr(s, i, 1)
                    if (c == " " || c == "\t" || c == "\n" || c == "\r") i++
                    else break
                }
                return i
            }
            function get_string(s, key,    pat, pos, i, c, esc, out) {
                pat = "\"" key "\""
                pos = index(s, pat)
                if (!pos) return ""
                i = skipws(s, pos + length(pat))
                if (substr(s, i, 1) != ":") return ""
                i = skipws(s, i + 1)
                if (substr(s, i, 1) != "\"") return ""
                i++
                out = ""
                esc = 0
                while (i <= length(s)) {
                    c = substr(s, i, 1)
                    if (esc) { out = out c; esc = 0 }
                    else if (c == "\\") esc = 1
                    else if (c == "\"") break
                    else out = out c
                    i++
                }
                return out
            }
            BEGIN {
                while ((getline line < ARGV[1]) > 0) data = data line "\n"
                close(ARGV[1])
                print get_string(data, "tag_name")
            }
        ' "$_jt_file"
    fi
}

resolve_release_from_api() {
    _ra_file=$1
    _ra_archive=$2
    if [ "$HAVE_JQ" -eq 1 ]; then
        jq -r --arg archive "$_ra_archive" '
            map(select(.draft != true and .prerelease != true))
            | map(select(((.assets // []) | any(.name == $archive))
                and ((.assets // []) | any(.name == "SHA256SUMS.txt"))))
            | sort_by(.published_at // .created_at // "")
            | reverse
            | .[0].tag_name // empty
        ' "$_ra_file" 2>/dev/null || true
        return 0
    fi
    awk -v archive="$_ra_archive" -v sums="SHA256SUMS.txt" '
        function skipws(s, i) {
            while (i <= length(s)) {
                c = substr(s, i, 1)
                if (c == " " || c == "\t" || c == "\n" || c == "\r") i++
                else break
            }
            return i
        }
        function get_string(s, key,    pat, pos, i, c, esc, out) {
            pat = "\"" key "\""
            pos = index(s, pat)
            if (!pos) return ""
            i = skipws(s, pos + length(pat))
            if (substr(s, i, 1) != ":") return ""
            i = skipws(s, i + 1)
            if (substr(s, i, 1) != "\"") return ""
            i++
            out = ""
            esc = 0
            while (i <= length(s)) {
                c = substr(s, i, 1)
                if (esc) {
                    if (c == "n") out = out "\n"
                    else if (c == "t") out = out "\t"
                    else if (c == "r") out = out "\r"
                    else out = out c
                    esc = 0
                } else if (c == "\\") esc = 1
                else if (c == "\"") break
                else out = out c
                i++
            }
            return out
        }
        function get_bool(s, key,    pat, pos, i, token) {
            pat = "\"" key "\""
            pos = index(s, pat)
            if (!pos) return 0
            i = skipws(s, pos + length(pat))
            if (substr(s, i, 1) != ":") return 0
            i = skipws(s, i + 1)
            token = substr(s, i, 4)
            return token == "true"
        }
        function has_asset(s, target,    apos, i, c, esc, instr, val) {
            apos = index(s, "\"assets\"")
            if (!apos) return 0
            i = apos + 8
            instr = 0
            esc = 0
            val = ""
            while (i <= length(s)) {
                c = substr(s, i, 1)
                if (instr) {
                    if (esc) { val = val c; esc = 0 }
                    else if (c == "\\") esc = 1
                    else if (c == "\"") {
                        if (val == target) return 1
                        instr = 0
                        val = ""
                    } else val = val c
                } else if (c == "\"") {
                    instr = 1
                    val = ""
                }
                i++
            }
            return 0
        }
        function consider(s,    tag, date) {
            if (get_bool(s, "draft") || get_bool(s, "prerelease")) return
            if (!has_asset(s, archive) || !has_asset(s, sums)) return
            tag = get_string(s, "tag_name")
            if (tag == "" || tag !~ /^v?[0-9A-Za-z._-]+$/ || index(tag, "..") > 0) return
            date = get_string(s, "published_at")
            if (date == "") date = get_string(s, "created_at")
            if (best == "" || date > best_date) {
                best = tag
                best_date = date
            }
        }
        BEGIN {
            brace = 0
            instr = 0
            esc = 0
            obj = ""
            best = ""
            best_date = ""
        }
        {
            line = $0 "\n"
            for (i = 1; i <= length(line); i++) {
                c = substr(line, i, 1)
                if (instr) {
                    if (brace > 0) obj = obj c
                    if (esc) esc = 0
                    else if (c == "\\") esc = 1
                    else if (c == "\"") instr = 0
                    continue
                }
                if (c == "\"") {
                    instr = 1
                    if (brace > 0) obj = obj c
                    continue
                }
                if (c == "{") {
                    if (brace == 0) obj = ""
                    brace++
                    obj = obj c
                    continue
                }
                if (c == "}") {
                    if (brace > 0) {
                        obj = obj c
                        brace--
                        if (brace == 0) {
                            consider(obj)
                            obj = ""
                        }
                    }
                    continue
                }
                if (brace > 0) obj = obj c
            }
        }
        END {
            if (best == "") exit 1
            print best
        }
    ' "$_ra_file"
}

resolve_release_from_atom() {
    _aa_file=$1
    sed -n 's/.*releases\/tag\/\([^"<]*\).*/\1/p' "$_aa_file" |
        while IFS= read -r _aa_tag; do
            # The Atom feed has no prerelease flag. Our prerelease tags contain a hyphen.
            case $_aa_tag in *-*) continue ;; esac
            if validate_tag "$_aa_tag"; then
                printf '%s\n' "$_aa_tag"
                break
            fi
        done
}

resolve_release() {
    _rr_api=${TUITUBE_RELEASES_API_URL:-$DEFAULT_RELEASES_API_URL}
    _rr_atom=${TUITUBE_RELEASES_ATOM_URL:-$DEFAULT_RELEASES_ATOM_URL}
    if [ "${TUITUBE_FALLBACK_TAG+x}" = x ]; then
        _rr_fallback=$TUITUBE_FALLBACK_TAG
    else
        _rr_fallback=$DEFAULT_FALLBACK_TAG
    fi
    validate_source "$_rr_api" ||
        usage_error "TUITUBE_RELEASES_API_URL must be an HTTP(S), file://, or absolute path"
    validate_source "$_rr_atom" ||
        usage_error "TUITUBE_RELEASES_ATOM_URL must be an HTTP(S), file://, or absolute path"

    if [ -n "$VERSION" ]; then
        RESOLVED_VERSION=$VERSION
        return 0
    fi

    _rr_rc=0
    log_check "Resolving the newest stable release with a Linux archive"
    fetch_release_api "$_rr_api" "$TEMP_DIR/releases.json" || _rr_rc=$?
    if [ "$_rr_rc" -eq 0 ]; then
        RESOLVED_VERSION=$(resolve_release_from_api "$TEMP_DIR/releases.json" "$ARCHIVE_NAME" || true)
        validate_tag "$RESOLVED_VERSION" || RESOLVED_VERSION=
    fi

    if [ -z "$RESOLVED_VERSION" ]; then
        log_warn "Release API unavailable or unusable; trying the Atom feed"
        _rr_rc=0
        fetch_release_api "$_rr_atom" "$TEMP_DIR/releases.atom" || _rr_rc=$?
        if [ "$_rr_rc" -eq 0 ]; then
            RESOLVED_VERSION=$(resolve_release_from_atom "$TEMP_DIR/releases.atom" || true)
        fi
    fi

    if [ -z "$RESOLVED_VERSION" ] && [ -n "$_rr_fallback" ]; then
        if validate_tag "$_rr_fallback" && [ "${_rr_fallback#*-}" = "$_rr_fallback" ]; then
            RESOLVED_VERSION=$_rr_fallback
            log_warn "Using embedded fallback tag $RESOLVED_VERSION"
        fi
    fi

    [ -n "$RESOLVED_VERSION" ] ||
        fail 5 "Could not resolve a TuiTube release" \
            "Re-run with --version <tag> after checking your network."
}

setup_release_urls() {
    if [ -n "${TUITUBE_RELEASE_BASE_URL:-}" ]; then
        validate_source "$TUITUBE_RELEASE_BASE_URL" ||
            usage_error "TUITUBE_RELEASE_BASE_URL must be an HTTP(S), file://, or absolute path"
        RELEASE_BASE=${TUITUBE_RELEASE_BASE_URL%/}
    else
        RELEASE_BASE=$DEFAULT_RELEASES_BASE_URL/$RESOLVED_VERSION
    fi
    ARCHIVE_URL=$RELEASE_BASE/$ARCHIVE_NAME
    SUMS_URL=$RELEASE_BASE/SHA256SUMS.txt
}

ytdlp_resolve_urls() {
    _yu_base=${TUITUBE_YTDLP_BASE_URL:-}
    _yu_sums=${TUITUBE_YTDLP_SUMS_URL:-}
    YTDLP_VERSION=${TUITUBE_YTDLP_VERSION:-}
    if [ -n "$YTDLP_VERSION" ]; then
        validate_tag "$YTDLP_VERSION" ||
            usage_error "TUITUBE_YTDLP_VERSION is not a valid tag"
    fi
    if [ -n "$_yu_base" ]; then
        validate_source "$_yu_base" ||
            usage_error "TUITUBE_YTDLP_BASE_URL must be an HTTP(S), file://, or absolute path"
        YTDLP_BASE=${_yu_base%/}
    else
        if [ -z "$YTDLP_VERSION" ]; then
            _yu_rc=0
            fetch_release_api 'https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest' \
                "$TEMP_DIR/ytdlp-release.json" || _yu_rc=$?
            if [ "$_yu_rc" -eq 0 ]; then
                YTDLP_VERSION=$(json_tag_from_file "$TEMP_DIR/ytdlp-release.json" | head -n 1)
                validate_tag "$YTDLP_VERSION" || YTDLP_VERSION=
            fi
        fi
        if [ -n "$YTDLP_VERSION" ]; then
            YTDLP_BASE=$DEFAULT_YTDLP_RELEASES_BASE_URL/$YTDLP_VERSION
        else
            YTDLP_BASE=https://github.com/yt-dlp/yt-dlp/releases/latest/download
        fi
    fi
    if [ -n "$_yu_sums" ]; then
        validate_source "$_yu_sums" ||
            usage_error "TUITUBE_YTDLP_SUMS_URL must be an HTTP(S), file://, or absolute path"
        YTDLP_SUMS_URL=$_yu_sums
    else
        YTDLP_SUMS_URL=$YTDLP_BASE/SHA2-256SUMS
    fi
}

nearest_existing_parent() {
    _nep_path=$1
    _nep_dir=$(dirname "$_nep_path")
    while [ ! -e "$_nep_dir" ]; do
        _nep_next=$(dirname "$_nep_dir")
        [ "$_nep_next" = "$_nep_dir" ] && break
        _nep_dir=$_nep_next
    done
    printf '%s\n' "$_nep_dir"
}

check_writable_target() {
    _cwt_path=$1
    _cwt_label=$2
    if [ -e "$_cwt_path" ] && [ ! -w "$_cwt_path" ]; then
        fail 4 "$_cwt_label is not writable: $_cwt_path" \
            "Fix ownership/permissions or choose another directory with --install-dir/--bin-dir."
    fi
    _cwt_parent=$(nearest_existing_parent "$_cwt_path")
    [ -d "$_cwt_parent" ] && [ -w "$_cwt_parent" ] ||
        fail 4 "$_cwt_label parent is not writable: $_cwt_parent" \
            "Fix ownership/permissions or choose another directory."
}

preflight_destination() {
    check_writable_target "$INSTALL_DIR" "Install directory"
    check_writable_target "$BIN_DIR" "PATH shim directory"
    check_writable_target "$CONFIG_DIR" "yt-dlp config directory"
    if [ "$INSTALL_PLUGIN" -eq 1 ]; then
        check_writable_target "$PLUGIN_DIR" "mpv plugin directory"
    fi
    if [ -e "$BIN_DIR" ] && [ ! -d "$BIN_DIR" ]; then
        fail 4 "PATH shim directory exists but is not a directory: $BIN_DIR" \
            "Move it aside or choose another --bin-dir."
    fi
    if [ -e "$INSTALL_DIR" ] && [ ! -d "$INSTALL_DIR" ]; then
        fail 4 "Install path exists but is not a directory: $INSTALL_DIR" \
            "Move it aside or choose another --install-dir."
    fi
    if [ -f "$INSTALL_DIR/tuitube_portable_mode.txt" ]; then
        fail 4 "Portable TuiTube install detected: $INSTALL_DIR" \
            "Update that portable install manually, or remove tuitube_portable_mode.txt and re-run."
    fi
    if [ -L "$SHIM_PATH" ]; then
        _pd_target=$(readlink "$SHIM_PATH")
        case $_pd_target in
            /*) _pd_target=$(normalize_path "$_pd_target") ;;
            *) _pd_target=$(normalize_path "$BIN_DIR/$_pd_target") ;;
        esac
        if [ "$_pd_target" != "$INSTALL_DIR/tuitube" ]; then
            fail 4 "PATH shim points to an unrelated executable: $SHIM_PATH -> $_pd_target" \
                "Remove or rename that symlink, then re-run."
        fi
    elif [ -e "$SHIM_PATH" ]; then
        fail 4 "PATH shim path is an unrelated file or directory: $SHIM_PATH" \
            "Move it aside, then re-run."
    fi

    _pd_resolved=$(command -v tuitube 2>/dev/null || true)
    if [ -n "$_pd_resolved" ]; then
        case $_pd_resolved in
            /*) ;;
            *)
                fail 4 "PATH already resolves tuitube to a shell alias/function: $_pd_resolved" \
                    "Remove the conflicting alias/function or adjust PATH, then re-run."
                ;;
        esac
        _pd_resolved=$(normalize_path "$_pd_resolved" 2>/dev/null || true)
        if [ "$_pd_resolved" != "$SHIM_PATH" ] &&
            ! path_within "$_pd_resolved" "$INSTALL_DIR"; then
            fail 4 "PATH already resolves tuitube to an unrelated executable: $_pd_resolved" \
                "Move the conflicting executable or adjust PATH; --force does not override this conflict."
        fi
    fi
}

json_escape() {
    printf '%s' "$1" | awk '
        BEGIN { ORS = "" }
        {
            gsub(/\\/, "\\\\\\\\")
            gsub(/"/, "\\\"")
            gsub(/\t/, "\\t")
            gsub(/\r/, "\\r")
            print
        }
    '
}

manifest_get() {
    _mg_file=$1
    _mg_key=$2
    _mg_kind=$3
    if [ "$HAVE_JQ" -eq 1 ]; then
        case $_mg_kind in
            string)
                jq -r --arg key "$_mg_key" '.[$key] // ""' "$_mg_file" 2>/dev/null || return 1
                ;;
            bool)
                jq -r --arg key "$_mg_key" '.[$key] == true' "$_mg_file" 2>/dev/null || return 1
                ;;
            array)
                jq -r --arg key "$_mg_key" '.[$key][]? // empty' "$_mg_file" 2>/dev/null || return 1
                ;;
            *)
                return 1
                ;;
        esac
        return 0
    fi
    awk -v key="$_mg_key" -v kind="$_mg_kind" '
        function skipws(s, i) {
            while (i <= length(s)) {
                c = substr(s, i, 1)
                if (c == " " || c == "\t" || c == "\n" || c == "\r") i++
                else break
            }
            return i
        }
        function unescape(s,    i, c, esc, out) {
            out = ""
            esc = 0
            for (i = 1; i <= length(s); i++) {
                c = substr(s, i, 1)
                if (esc) {
                    if (c == "n") out = out "\n"
                    else if (c == "t") out = out "\t"
                    else if (c == "r") out = out "\r"
                    else if (c == "b") out = out "\b"
                    else if (c == "f") out = out "\f"
                    else out = out c
                    esc = 0
                } else if (c == "\\") {
                    esc = 1
                } else {
                    out = out c
                }
            }
            return out
        }
        function string_after(s, start,    i, c, esc, out) {
            i = skipws(s, start)
            if (substr(s, i, 1) != "\"") return ""
            i++
            out = ""
            esc = 0
            while (i <= length(s)) {
                c = substr(s, i, 1)
                if (esc) {
                    out = out "\\" c
                    esc = 0
                } else if (c == "\\") {
                    esc = 1
                } else if (c == "\"") {
                    break
                } else {
                    out = out c
                }
                i++
            }
            return unescape(out)
        }
        BEGIN {
            while ((getline line < ARGV[1]) > 0) data = data line "\n"
            close(ARGV[1])
            pat = "\"" key "\""
            pos = index(data, pat)
            if (!pos) exit 1
            i = skipws(data, pos + length(pat))
            if (substr(data, i, 1) != ":") exit 1
            i = skipws(data, i + 1)
            if (kind == "string") {
                print string_after(data, i)
            } else if (kind == "bool") {
                if (substr(data, i, 4) == "true") print "true"
                else print "false"
            } else if (kind == "array") {
                if (substr(data, i, 1) != "[") exit 1
                i++
                while (i <= length(data)) {
                    i = skipws(data, i)
                    c = substr(data, i, 1)
                    if (c == "]") break
                    if (c == ",") {
                        i++
                        continue
                    }
                    if (c == "\"") {
                        print string_after(data, i)
                        i++
                        while (i <= length(data)) {
                            c = substr(data, i, 1)
                            if (c == "\\") i += 2
                            else if (c == "\"") {
                                i++
                                break
                            } else {
                                i++
                            }
                        }
                    } else {
                        i++
                    }
                }
            }
        }
    ' "$_mg_file"
}

read_manifest() {
    _rm_file=$1
    [ -f "$_rm_file" ] || return 1
    if [ "$HAVE_JQ" -eq 1 ]; then
        jq -e '.schema_version == 1 and (.install_dir | type == "string")' \
            "$_rm_file" >/dev/null 2>&1 || return 1
    else
        grep -q '"schema_version"[[:space:]]*:[[:space:]]*1' "$_rm_file" ||
            return 1
    fi
    OLD_VERSION=$(manifest_get "$_rm_file" version string || true)
    _rm_install=$(manifest_get "$_rm_file" install_dir string || true)
    [ -n "$OLD_VERSION" ] || return 1
    [ -n "$_rm_install" ] || return 1
    _rm_install=$(normalize_path "$_rm_install") || return 1
    [ "$_rm_install" = "$INSTALL_DIR" ] || return 1
    OLD_MANIFEST_OK=1
    OLD_YTDLP_MANAGED=$(manifest_get "$_rm_file" ytdlp_managed bool || true)
    [ "$OLD_YTDLP_MANAGED" = true ] && OLD_YTDLP_MANAGED=1 || OLD_YTDLP_MANAGED=0
    OLD_YTDLP_PATH=$(manifest_get "$_rm_file" ytdlp_path string || true)
    OLD_PLUGIN_MANAGED=$(manifest_get "$_rm_file" plugin_managed bool || true)
    [ "$OLD_PLUGIN_MANAGED" = true ] && OLD_PLUGIN_MANAGED=1 || OLD_PLUGIN_MANAGED=0
    OLD_LAUNCHER_MANAGED=$(manifest_get "$_rm_file" launcher_managed bool || true)
    [ "$OLD_LAUNCHER_MANAGED" = true ] && OLD_LAUNCHER_MANAGED=1 || OLD_LAUNCHER_MANAGED=0
    OLD_LAUNCHER_PATH=$(manifest_get "$_rm_file" launcher_path string || true)
    if [ -n "$OLD_LAUNCHER_PATH" ]; then
        OLD_LAUNCHER_PATH=$(normalize_path "$OLD_LAUNCHER_PATH" 2>/dev/null || true)
    fi
    if [ -z "$OLD_LAUNCHER_PATH" ]; then
        OLD_LAUNCHER_MANAGED=0
    fi
    OLD_PLUGIN_PATHS_FILE=
    OLD_MANAGED_FILES_FILE=
    OLD_PRESERVED_FILES_FILE=
    if [ -n "$TEMP_DIR" ]; then
        OLD_PLUGIN_PATHS_FILE=$TEMP_DIR/old-plugin-paths
        manifest_get "$_rm_file" plugin_paths array > "$OLD_PLUGIN_PATHS_FILE" 2>/dev/null || :
        OLD_MANAGED_FILES_FILE=$TEMP_DIR/old-managed-files
        manifest_get "$_rm_file" managed_files array > "$OLD_MANAGED_FILES_FILE" 2>/dev/null || :
        OLD_PRESERVED_FILES_FILE=$TEMP_DIR/old-preserved-files
        manifest_get "$_rm_file" preserved_files array > "$OLD_PRESERVED_FILES_FILE" 2>/dev/null || :
    fi
    return 0
}

create_temp() {
    [ -z "$TEMP_DIR" ] || return 0
    if [ -n "$TEST_ROOT" ]; then
        mkdir -p "$TEST_ROOT/tmp" ||
            fail 9 "Could not create test temporary directory" \
                "Ensure TUITUBE_TEST_ROOT is writable."
        TEMP_DIR=$(mktemp -d "$TEST_ROOT/tmp/tuitube.XXXXXX") ||
            fail 9 "Could not create a temporary directory" \
                "Ensure TUITUBE_TEST_ROOT/tmp is writable."
    else
        TEMP_DIR=$(mktemp -d "${TMPDIR:-/tmp}/tuitube.XXXXXX") ||
            fail 9 "Could not create a temporary directory" \
                "Set TMPDIR to a writable directory or fix /tmp permissions."
    fi
    PRESERVED_FILES_FILE=$TEMP_DIR/preserved-install-files
    MANAGED_FILES_FILE=$TEMP_DIR/managed-files
    PLUGIN_PATHS_FILE=$TEMP_DIR/plugin-paths
    : > "$PRESERVED_FILES_FILE"
    : > "$MANAGED_FILES_FILE"
    : > "$PLUGIN_PATHS_FILE"
}

prepare_manifest_state() {
    [ "$MANIFEST_STATE_READY" -eq 0 ] || return 0
    MANIFEST_STATE_READY=1
    MANIFEST_FILE=$INSTALL_DIR/.tuitube-install.json
    OLD_MANIFEST_OK=0
    if [ -f "$MANIFEST_FILE" ]; then
        if read_manifest "$MANIFEST_FILE"; then
            :
        elif [ "$FORCE" -eq 1 ]; then
            log_warn "Existing install manifest is invalid; --force will back it up with the app"
            OLD_MANIFEST_OK=0
        else
            fail 4 "Existing install manifest is invalid: $MANIFEST_FILE" \
                "Re-run with --force to back up the directory and reinstall."
        fi
    fi

    if [ -d "$INSTALL_DIR" ]; then
        if [ -f "$INSTALL_DIR/tuitube_portable_mode.txt" ]; then
            fail 4 "Portable TuiTube install detected: $INSTALL_DIR" \
                "Update that portable install manually, or remove tuitube_portable_mode.txt and re-run."
        fi
        if [ "$OLD_MANIFEST_OK" -eq 0 ]; then
            _pms_nonempty=
            _pms_nonempty=$(find "$INSTALL_DIR" -mindepth 1 -maxdepth 1 -print 2>/dev/null | head -n 1)
            if [ -e "$INSTALL_DIR/tuitube" ] || [ -n "$_pms_nonempty" ]; then
                if [ "$FORCE" -eq 1 ]; then
                    log_warn "Replacing a non-managed install because --force was supplied: $INSTALL_DIR"
                else
                    fail 4 "Existing non-managed install directory: $INSTALL_DIR" \
                        "Move it aside, or re-run with --force to back it up and replace it."
                fi
            fi
        fi
    fi
}

detect_mpv_initial() {
    MPV_PRESENT=0
    MPV_PENDING=0
    if command -v mpv >/dev/null 2>&1; then
        MPV_PRESENT=1
        log_check "mpv found at $(command -v mpv)"
        return 0
    fi
    if command -v vlc >/dev/null 2>&1; then
        log_warn "vlc is present, but mpv is still required for TuiTube's plugin and default playback"
    fi
    if [ "$INSTALL_MPV" -eq 1 ]; then
        MPV_PENDING=1
        log_check "mpv is missing; package-manager installation was explicitly requested"
        return 0
    fi
    log_error "mpv is required but was not found on PATH"
    log_error "  Arch Linux:      sudo pacman -S mpv"
    log_error "  Debian/Ubuntu:   sudo apt install mpv"
    log_error "  Fedora:          sudo dnf install mpv"
    log_error "  openSUSE:        sudo zypper install mpv"
    log_error "  Or set \"player_path\" in tuitube.json to an existing mpv/vlc binary."
    log_error "Re-run with --install-mpv --yes to opt into package-manager installation."
    fail 4 "Missing mpv" "Install mpv with the command above, then re-run the installer."
}

ffmpeg_package_manager() {
    _fpm_manager=
    for _fpm_candidate in pacman apt-get dnf zypper; do
        if command -v "$_fpm_candidate" >/dev/null 2>&1; then
            _fpm_manager=$_fpm_candidate
            break
        fi
    done
    printf '%s' "$_fpm_manager"
}

ffmpeg_manual_command() {
    _fmc_manager=$1
    case $_fmc_manager in
        pacman) printf '%s' 'sudo pacman -S ffmpeg' ;;
        apt-get) printf '%s' 'sudo apt install ffmpeg' ;;
        dnf) printf '%s' 'sudo dnf install ffmpeg' ;;
        zypper) printf '%s' 'sudo zypper install ffmpeg' ;;
        *) printf '%s' 'install ffmpeg with your package manager' ;;
    esac
}

install_ffmpeg_package() {
    [ "$INSTALL_FFMPEG" -eq 1 ] || return 0
    if command -v ffmpeg >/dev/null 2>&1; then
        log_check "ffmpeg found at $(command -v ffmpeg)"
        return 0
    fi
    _ifp_manager=$(ffmpeg_package_manager)
    if [ -z "$_ifp_manager" ]; then
        log_warn "No supported package manager found for ffmpeg; skipping"
        log_warn "Install it manually, then re-run: $(ffmpeg_manual_command '')"
        return 0
    fi
    _ifp_prefix=
    _ifp_uid=$(id -u)
    if [ "$_ifp_uid" -ne 0 ]; then
        if command -v sudo >/dev/null 2>&1; then
            _ifp_prefix=sudo
        else
            log_warn "Root privileges are required to install ffmpeg and sudo is unavailable; skipping"
            log_warn "Install it manually: $(ffmpeg_manual_command "$_ifp_manager")"
            return 0
        fi
    fi
    log_install "Installing ffmpeg with $_ifp_manager (explicit consent)"
    _ifp_rc=0
    case $_ifp_manager in
        pacman)
            if [ -n "$_ifp_prefix" ]; then
                "$_ifp_prefix" pacman -S --needed --noconfirm ffmpeg || _ifp_rc=$?
            else
                pacman -S --needed --noconfirm ffmpeg || _ifp_rc=$?
            fi
            ;;
        apt-get)
            if [ -n "$_ifp_prefix" ]; then
                DEBIAN_FRONTEND=noninteractive "$_ifp_prefix" apt-get update || _ifp_rc=$?
                if [ "$_ifp_rc" -eq 0 ]; then
                    DEBIAN_FRONTEND=noninteractive "$_ifp_prefix" apt-get install -y ffmpeg || _ifp_rc=$?
                fi
            else
                DEBIAN_FRONTEND=noninteractive apt-get update || _ifp_rc=$?
                if [ "$_ifp_rc" -eq 0 ]; then
                    DEBIAN_FRONTEND=noninteractive apt-get install -y ffmpeg || _ifp_rc=$?
                fi
            fi
            ;;
        dnf)
            if [ -n "$_ifp_prefix" ]; then
                "$_ifp_prefix" dnf install -y ffmpeg || _ifp_rc=$?
            else
                dnf install -y ffmpeg || _ifp_rc=$?
            fi
            ;;
        zypper)
            if [ -n "$_ifp_prefix" ]; then
                "$_ifp_prefix" zypper --non-interactive install ffmpeg || _ifp_rc=$?
            else
                zypper --non-interactive install ffmpeg || _ifp_rc=$?
            fi
            ;;
    esac
    if [ "$_ifp_rc" -ne 0 ]; then
        log_warn "ffmpeg installation failed; downloads will use the single-file fallback"
        log_warn "Install it manually: $(ffmpeg_manual_command "$_ifp_manager")"
        return 0
    fi
    if command -v ffmpeg >/dev/null 2>&1; then
        FFMPEG_INSTALLED_BY_INSTALLER=1
        log_install "ffmpeg installed at $(command -v ffmpeg)"
    else
        log_warn "ffmpeg is still missing after package installation; downloads will use the single-file fallback"
    fi
}

# Search PATH directly so a shell function cannot hide an installed executable.
external_on_path() (
    IFS=:
    _eop_dirs=$PATH:
    for _eop_dir in $_eop_dirs; do
        _eop_path=${_eop_dir:-.}/$1
        [ -f "$_eop_path" ] && [ -x "$_eop_path" ] && return 0
    done
    return 1
)

setup_deno() {
    [ "$UPDATE_MODE" -eq 0 ] && [ "$NO_YTDLP" -eq 0 ] || return 0
    _deno_guide=https://docs.deno.com/runtime/getting_started/installation/
    if external_on_path deno; then
        log_check 'Deno found on PATH'
    elif [ "$INSTALL_DENO" -eq 0 ]; then
        log_warn "Deno not found on PATH. For YouTube, use a configured JS runtime or install Deno from $_deno_guide"
    elif ! external_on_path pacman; then
        log_warn "pacman unavailable. Install Deno manually from $_deno_guide"
    elif [ "$DRY_RUN" -eq 1 ]; then
        log_check 'Deno not found on PATH. Setup would install Deno with pacman.'
    else
        set -- pacman -S --needed --noconfirm deno
        if [ "$(id -u)" != 0 ]; then
            if ! external_on_path sudo; then
                log_warn "Root privileges required and sudo unavailable. Install Deno manually from $_deno_guide"
                return 0
            fi
            set -- sudo "$@"
        fi
        log_install 'Installing Deno with pacman (explicit consent)'
        if ! command "$@"; then
            log_warn "Deno installation failed. Install manually from $_deno_guide"
        elif external_on_path deno; then
            log_check 'Deno found on PATH'
        else
            log_warn "Deno still missing from PATH. Reopen the terminal or desktop session and restart mpv. See $_deno_guide"
        fi
    fi
}

dependency_class_for_path() {
    _dcp_path=$1
    _dcp_managed=$2
    if [ "$_dcp_managed" -eq 1 ]; then
        printf '%s' tuitube-managed
        return 0
    fi
    if [ -z "$_dcp_path" ] || { [ ! -f "$_dcp_path" ] && [ ! -L "$_dcp_path" ]; }; then
        printf '%s' missing
        return 0
    fi
    case $_dcp_path in
        /usr/bin/*|/usr/local/bin/*|/opt/*|/nix/store/*|/snap/*|/var/lib/flatpak/*|/app/*)
            printf '%s' package-manager-managed
            ;;
        *)
            printf '%s' external
            ;;
    esac
}

# probe_ytdlp_update — read-only check, run before the interactive prompt batch so the
# yt-dlp question can be asked (and answered) up front, before any mutation. When a
# TuiTube-managed yt-dlp update is available, sets YTDLP_UPDATE_AVAILABLE=1 plus the
# current/latest version strings used in the question and the summary.
probe_ytdlp_update() {
    YTDLP_UPDATE_AVAILABLE=0
    YTDLP_UPDATE_CURRENT=
    YTDLP_UPDATE_LATEST=
    [ "$OLD_MANIFEST_OK" -eq 1 ] || return 0
    _pu_managed=$OLD_YTDLP_MANAGED
    if [ "$_pu_managed" -eq 1 ] &&
        [ "$(normalize_path "$OLD_YTDLP_PATH" 2>/dev/null || true)" != "$YTDLP_TARGET" ]; then
        _pu_managed=0
    fi
    [ "$(dependency_class_for_path "$OLD_YTDLP_PATH" "$_pu_managed")" = tuitube-managed ] || return 0
    _pu_current=$("$OLD_YTDLP_PATH" --version 2>/dev/null | head -n 1)
    ytdlp_resolve_urls
    _pu_latest=${TUITUBE_YTDLP_VERSION:-$(printf '%s\n' "${YTDLP_BASE##*/}")}
    case $_pu_latest in
        download) _pu_latest=unknown ;;
    esac
    if [ -n "$_pu_current" ] && [ "$_pu_current" = "$_pu_latest" ]; then
        return 0
    fi
    YTDLP_UPDATE_AVAILABLE=1
    YTDLP_UPDATE_CURRENT=${_pu_current:-unknown}
    YTDLP_UPDATE_LATEST=$_pu_latest
}

update_managed_ytdlp() {
    [ "$OLD_MANIFEST_OK" -eq 1 ] || return 0
    _umy_managed=$OLD_YTDLP_MANAGED
    if [ "$_umy_managed" -eq 1 ] &&
        [ "$(normalize_path "$OLD_YTDLP_PATH" 2>/dev/null || true)" != "$YTDLP_TARGET" ]; then
        _umy_managed=0
    fi
    _umy_class=$(dependency_class_for_path "$OLD_YTDLP_PATH" "$_umy_managed")
    case $_umy_class in
        tuitube-managed)
            _umy_current=$("$OLD_YTDLP_PATH" --version 2>/dev/null | head -n 1)
            ytdlp_resolve_urls
            _umy_latest=${TUITUBE_YTDLP_VERSION:-$(printf '%s\n' "${YTDLP_BASE##*/}")}
            case $_umy_latest in
                download) _umy_latest=unknown ;;
            esac
            if [ -n "$_umy_current" ] && [ "$_umy_current" = "$_umy_latest" ]; then
                log_check "yt-dlp is already current ($_umy_current)"
                return 0
            fi
            # Consent is collected up front in the interactive prompt batch;
            # this function never prompts itself.
            if [ "$YTDLP_UPDATE_CONSENT" -ne 1 ]; then
                if [ "$PROMPT_SUPPORTED" -eq 1 ]; then
                    log_check "yt-dlp update declined"
                else
                    log_check "yt-dlp update skipped in non-interactive mode"
                fi
                return 0
            fi
            fetch_required "$YTDLP_BASE/yt-dlp_linux" "$TEMP_DIR/yt-dlp_linux" "yt-dlp" 3
            fetch_required "$YTDLP_SUMS_URL" "$TEMP_DIR/SHA2-256SUMS" "yt-dlp checksums" 3
            verify_checksum "$TEMP_DIR/yt-dlp_linux" "$TEMP_DIR/SHA2-256SUMS" "yt-dlp_linux" "yt-dlp"
            YTDLP_READY=1
            YTDLP_FORCE_REPLACE=1
            install_prepared_ytdlp
            ;;
        package-manager-managed)
            _umy_manager=$(ffmpeg_package_manager)
            case $_umy_manager in
                pacman) _umy_cmd='sudo pacman -S yt-dlp' ;;
                apt-get) _umy_cmd='sudo apt install yt-dlp' ;;
                dnf) _umy_cmd='sudo dnf install yt-dlp' ;;
                zypper) _umy_cmd='sudo zypper install yt-dlp' ;;
                *) _umy_cmd='update yt-dlp with your package manager' ;;
            esac
            log_check "yt-dlp is managed by the package manager; skipping update. Update it with: $_umy_cmd"
            ;;
        external)
            log_check "yt-dlp: external copy left unchanged at $OLD_YTDLP_PATH"
            ;;
        missing)
            log_warn "yt-dlp is missing; skipping. Run the installer to install it."
            ;;
    esac
}

report_update_dependencies() {
    _rud_mpv=$(command -v mpv 2>/dev/null || true)
    if [ -n "$_rud_mpv" ]; then
        case $_rud_mpv in
            /usr/bin/*|/usr/local/bin/*|/opt/*|/nix/store/*|/snap/*)
                log_check "mpv is package-manager-managed; update it with your package manager" ;;
            *) log_check "mpv: external copy left unchanged at $_rud_mpv" ;;
        esac
    else
        log_warn "mpv is missing; skipping. Run the installer to install it."
    fi
    _rud_ffmpeg=$(command -v ffmpeg 2>/dev/null || true)
    if [ -n "$_rud_ffmpeg" ]; then
        case $_rud_ffmpeg in
            /usr/bin/*|/usr/local/bin/*|/opt/*|/nix/store/*|/snap/*)
                log_check "ffmpeg is package-manager-managed; update it with your package manager" ;;
            *) log_check "ffmpeg: external copy left unchanged at $_rud_ffmpeg" ;;
        esac
    else
        log_warn "ffmpeg is missing; downloads will use the single-file fallback (often 360p)"
    fi
}

install_mpv_package() {
    [ "$MPV_PENDING" -eq 1 ] || return 0
    _imp_manager=
    for _imp_candidate in pacman apt-get dnf zypper; do
        if command -v "$_imp_candidate" >/dev/null 2>&1; then
            _imp_manager=$_imp_candidate
            break
        fi
    done
    [ -n "$_imp_manager" ] ||
        fail 4 "No supported package manager found for mpv" \
            "Install mpv manually with your distro package manager, then re-run."

    _imp_prefix=
    _imp_uid=$(id -u)
    if [ "$_imp_uid" -ne 0 ]; then
        if command -v sudo >/dev/null 2>&1; then
            _imp_prefix=sudo
        else
            log_error "Root privileges are required to install mpv and sudo is unavailable."
            case $_imp_manager in
                pacman) log_error "Run as root: pacman -S --needed --noconfirm mpv" ;;
                apt-get) log_error "Run as root: apt-get update && apt-get install -y mpv" ;;
                dnf) log_error "Run as root: dnf install -y mpv" ;;
                zypper) log_error "Run as root: zypper --non-interactive install mpv" ;;
            esac
            fail 4 "Cannot elevate for mpv installation" \
                "Run the printed command as root, then re-run the installer."
        fi
    fi

    log_install "Installing mpv with $_imp_manager (explicit --install-mpv --yes)"
    _imp_rc=0
    case $_imp_manager in
        pacman)
            if [ -n "$_imp_prefix" ]; then
                "$_imp_prefix" pacman -S --needed --noconfirm mpv || _imp_rc=$?
            else
                pacman -S --needed --noconfirm mpv || _imp_rc=$?
            fi
            ;;
        apt-get)
            if [ -n "$_imp_prefix" ]; then
                DEBIAN_FRONTEND=noninteractive "$_imp_prefix" apt-get update || _imp_rc=$?
                if [ "$_imp_rc" -eq 0 ]; then
                    DEBIAN_FRONTEND=noninteractive "$_imp_prefix" apt-get install -y mpv || _imp_rc=$?
                fi
            else
                DEBIAN_FRONTEND=noninteractive apt-get update || _imp_rc=$?
                if [ "$_imp_rc" -eq 0 ]; then
                    DEBIAN_FRONTEND=noninteractive apt-get install -y mpv || _imp_rc=$?
                fi
            fi
            ;;
        dnf)
            if [ -n "$_imp_prefix" ]; then
                "$_imp_prefix" dnf install -y mpv || _imp_rc=$?
            else
                dnf install -y mpv || _imp_rc=$?
            fi
            ;;
        zypper)
            if [ -n "$_imp_prefix" ]; then
                "$_imp_prefix" zypper --non-interactive install mpv || _imp_rc=$?
            else
                zypper --non-interactive install mpv || _imp_rc=$?
            fi
            ;;
    esac
    if [ "$_imp_rc" -ne 0 ]; then
        log_error "mpv installation failed. System package state may have changed."
        fail 4 "mpv package-manager installation failed" \
            "Run the package-manager command manually, then re-run the installer."
    fi
    MPV_INSTALLED_BY_INSTALLER=1
    command -v mpv >/dev/null 2>&1 ||
        fail 4 "mpv is still missing after package installation" \
            "Check your package manager output, then re-run the installer."
    log_install "mpv installed at $(command -v mpv)"
}

prepare_ytdlp() {
    YTDLP_READY=0
    YTDLP_MANAGED=0
    YTDLP_PATH=
    YTDLP_FORCE_REPLACE=0
    if [ "$OLD_MANIFEST_OK" -eq 1 ] && [ "$OLD_YTDLP_MANAGED" -eq 1 ] &&
        [ -n "$OLD_YTDLP_PATH" ] &&
        [ "$(normalize_path "$OLD_YTDLP_PATH" 2>/dev/null || true)" = "$YTDLP_TARGET" ] &&
        [ -f "$YTDLP_TARGET" ] && [ -x "$YTDLP_TARGET" ] &&
        "$YTDLP_TARGET" --version >/dev/null 2>&1; then
        YTDLP_MANAGED=1
        YTDLP_PATH=$YTDLP_TARGET
        log_check "Using installer-managed yt-dlp at $YTDLP_TARGET"
        return 0
    fi
    if { [ -e "$YTDLP_TARGET" ] || [ -L "$YTDLP_TARGET" ]; } && [ "$YTDLP_FORCE_REPLACE" -eq 0 ]; then
        if [ -L "$YTDLP_TARGET" ] || [ ! -f "$YTDLP_TARGET" ] || [ ! -x "$YTDLP_TARGET" ]; then
            fail 4 "Existing yt-dlp is not an executable regular file: $YTDLP_TARGET" \
                "Remove or fix it explicitly, then re-run."
        fi
        if ! "$YTDLP_TARGET" --version >/dev/null 2>&1; then
            fail 4 "Existing yt-dlp failed its --version smoke check: $YTDLP_TARGET" \
                "Remove or fix that file explicitly, then re-run."
        fi
        YTDLP_PATH=$YTDLP_TARGET
        if [ "$OLD_MANIFEST_OK" -eq 1 ] && [ "$OLD_YTDLP_MANAGED" -eq 1 ] &&
            [ -n "$OLD_YTDLP_PATH" ] &&
            [ "$(normalize_path "$OLD_YTDLP_PATH" 2>/dev/null || true)" = "$YTDLP_TARGET" ]; then
            YTDLP_MANAGED=1
        else
            YTDLP_MANAGED=0
        fi
        log_check "Using existing yt-dlp at $YTDLP_TARGET"
        return 0
    fi
    if command -v yt-dlp >/dev/null 2>&1; then
        YTDLP_PATH=$(command -v yt-dlp)
        log_check "yt-dlp found at $YTDLP_PATH"
        return 0
    fi
    if [ "$NO_YTDLP" -eq 1 ]; then
        log_warn "yt-dlp is not installed and --no-ytdlp was supplied; downloads/search fallback will be unavailable"
        return 0
    fi

    ytdlp_resolve_urls
    fetch_required "$YTDLP_BASE/yt-dlp_linux" "$TEMP_DIR/yt-dlp_linux" "yt-dlp" 3
    fetch_required "$YTDLP_SUMS_URL" "$TEMP_DIR/SHA2-256SUMS" "yt-dlp checksums" 3
    verify_checksum "$TEMP_DIR/yt-dlp_linux" "$TEMP_DIR/SHA2-256SUMS" "yt-dlp_linux" "yt-dlp"
    chmod 0755 "$TEMP_DIR/yt-dlp_linux" ||
        fail 9 "Could not make the downloaded yt-dlp executable" \
            "Check temporary-directory permissions and re-run."
    YTDLP_READY=1
    YTDLP_PATH=$YTDLP_TARGET
}

install_prepared_ytdlp() {
    [ "$YTDLP_READY" -eq 1 ] || return 0
    mkdir -p "$CONFIG_DIR" ||
        fail 9 "Could not create the TuiTube config directory" \
            "Fix permissions for $CONFIG_DIR and re-run."
    if [ -e "$YTDLP_TARGET" ] || [ -L "$YTDLP_TARGET" ]; then
        if [ -L "$YTDLP_TARGET" ] || [ ! -f "$YTDLP_TARGET" ] || [ ! -x "$YTDLP_TARGET" ]; then
            fail 4 "Existing yt-dlp appeared at $YTDLP_TARGET and is not executable" \
                "Remove or fix it explicitly, then re-run."
        fi
        if ! "$YTDLP_TARGET" --version >/dev/null 2>&1; then
            fail 4 "Existing yt-dlp failed its --version smoke check: $YTDLP_TARGET" \
                "Remove or fix that file explicitly, then re-run."
        fi
        YTDLP_PATH=$YTDLP_TARGET
        YTDLP_MANAGED=0
        return 0
    fi
    _ipy_tmp=$CONFIG_DIR/.yt-dlp.download.$$
    cp "$TEMP_DIR/yt-dlp_linux" "$_ipy_tmp" ||
        fail 9 "Could not copy yt-dlp into the config directory" \
            "Check permissions for $CONFIG_DIR and re-run."
    chmod 0755 "$_ipy_tmp" || {
        rm -f "$_ipy_tmp"
        fail 9 "Could not chmod the downloaded yt-dlp" \
            "Check filesystem permissions and re-run."
    }
    if [ -e "$YTDLP_TARGET" ]; then
        YTDLP_REPLACED_BACKUP=$TEMP_DIR/yt-dlp.previous
        cp -p "$YTDLP_TARGET" "$YTDLP_REPLACED_BACKUP" ||
            fail 9 "Could not back up the existing managed yt-dlp" \
                "Check temporary-directory permissions and re-run."
        YTDLP_REPLACED=1
    fi
    mv "$_ipy_tmp" "$YTDLP_TARGET" || {
        rm -f "$_ipy_tmp"
        fail 9 "Could not move yt-dlp into place" \
            "Check permissions for $CONFIG_DIR and re-run."
    }
    YTDLP_NEW_INSTALLED=1
    YTDLP_MANAGED=1
    YTDLP_PATH=$YTDLP_TARGET
    if ! "$YTDLP_TARGET" --version >/dev/null 2>&1; then
        rm -f "$YTDLP_TARGET"
        YTDLP_NEW_INSTALLED=0
        YTDLP_MANAGED=0
        YTDLP_PATH=
        fail 4 "The downloaded yt-dlp failed its --version smoke check" \
            "Re-run the installer; if this persists, report the yt-dlp release."
    fi
    log_install "yt-dlp installed at $YTDLP_TARGET"
}

create_staging() {
    _cs_parent=$(dirname "$INSTALL_DIR")
    mkdir -p "$_cs_parent" ||
        fail 9 "Could not create the install parent directory" \
            "Fix permissions for $_cs_parent and re-run."
    STAGING_DIR=$(mktemp -d "$INSTALL_DIR.staging.$$.XXXXXX") ||
        fail 9 "Could not create a staging directory beside the install directory" \
            "Fix permissions for $_cs_parent and re-run."
    STAGED_APP=$STAGING_DIR/$ARCHIVE_TOP
}

validate_archive() {
    _va_archive=$1
    _va_list=$TEMP_DIR/archive.list
    _va_verbose=$TEMP_DIR/archive.verbose
    tar -tzf "$_va_archive" > "$_va_list" 2>"$TEMP_DIR/tar.err" ||
        fail 7 "Archive is corrupt or unreadable" \
            "Delete the cached download and re-run; report the release if it persists."
    [ -s "$_va_list" ] ||
        fail 7 "Archive is empty" "Report the release; the archive is not usable."
    tar -tvzf "$_va_archive" > "$_va_verbose" 2>"$TEMP_DIR/tar.err" ||
        fail 7 "Archive metadata is unreadable" \
            "Report the release; the archive is not usable."
    awk '
        BEGIN { bad = 0 }
        {
            type = substr($0, 1, 1)
            if (type != "-" && type != "d") bad = 1
        }
        END { exit bad }
    ' "$_va_verbose" ||
        fail 7 "Archive contains symlinks, hard links, or unsupported entry types" \
            "Report the release; the installer only accepts regular files and directories."
    awk -v top="$ARCHIVE_TOP" '
        BEGIN { bad = 0 }
        {
            line = $0
            sub(/\r$/, "", line)
            if (line == "") next
            if (substr(line, 1, 1) == "/") { bad = 1; next }
            sub(/^\.\//, "", line)
            if (line == "") { bad = 1; next }
            n = split(line, parts, "/")
            for (i = 1; i <= n; i++) {
                if (parts[i] == "..") bad = 1
            }
            if (parts[1] != top) bad = 1
        }
        END { exit bad }
    ' "$_va_list" ||
        fail 7 "Archive has an unsafe path or unexpected top-level directory" \
            "Report the release; the archive layout does not match the installer contract."
    _va_duplicate=$(sort "$_va_list" | uniq -d | head -n 1)
    [ -z "$_va_duplicate" ] ||
        fail 7 "Archive contains duplicate entry: $_va_duplicate" \
            "Report the release; the archive layout does not match the installer contract."
    for _va_required in tuitube tuitube.so tuitube.json; do
        grep -Fx "$ARCHIVE_TOP/$_va_required" "$_va_list" >/dev/null 2>&1 ||
            fail 7 "Archive is missing required entry: $ARCHIVE_TOP/$_va_required" \
                "Report the release; the archive is incomplete."
    done
}

extract_archive() {
    _ea_archive=$1
    tar -xzf "$_ea_archive" -C "$STAGING_DIR" 2>"$TEMP_DIR/tar.err" ||
        fail 7 "Archive extraction failed" \
            "Delete the cached download and re-run; report the release if it persists."
    [ -d "$STAGED_APP" ] ||
        fail 7 "Archive did not produce $ARCHIVE_TOP/" \
            "Report the release; the archive layout does not match the installer contract."
    _ea_extra=$(find "$STAGING_DIR" -mindepth 1 -maxdepth 1 ! -name "$ARCHIVE_TOP" -print 2>/dev/null | head -n 1)
    [ -z "$_ea_extra" ] ||
        fail 7 "Archive produced unexpected files outside $ARCHIVE_TOP/" \
            "Report the release; the archive layout does not match the installer contract."
    _ea_links=$(find "$STAGED_APP" -type l -print 2>/dev/null | head -n 1)
    [ -z "$_ea_links" ] ||
        fail 7 "Archive contains a symlink after extraction" \
            "Report the release; the installer only accepts regular files and directories."
    for _ea_required in tuitube tuitube.so tuitube.json; do
        [ -f "$STAGED_APP/$_ea_required" ] ||
            fail 7 "Extracted archive is missing $_ea_required" \
                "Report the release; the archive is incomplete."
    done
    chmod 0755 "$STAGED_APP/tuitube" ||
        fail 9 "Could not make the staged tuitube executable" \
            "Check filesystem permissions and re-run."
}

preserve_install_files() {
    [ -d "$INSTALL_DIR" ] || return 0
    for _pif_name in tuitube.json yt-dlp yt-dlp.exe; do
        if [ -f "$INSTALL_DIR/$_pif_name" ]; then
            cp -p "$INSTALL_DIR/$_pif_name" "$STAGED_APP/$_pif_name" ||
                fail 9 "Could not preserve existing $_pif_name" \
                    "Check permissions for $INSTALL_DIR and re-run."
            printf '%s\n' "$_pif_name" >> "$PRESERVED_FILES_FILE"
            log_check "Preserving existing install-dir $_pif_name across the upgrade"
        fi
    done
}

run_staged_smoke() {
    if [ -n "${TUITUBE_TEST_SMOKE_COMMAND:-}" ]; then
        ( cd "$STAGED_APP" && "$TUITUBE_TEST_SMOKE_COMMAND" ) \
            >"$TEMP_DIR/smoke.out" 2>"$TEMP_DIR/smoke.err" || {
            log_error "Staged smoke command failed: $TUITUBE_TEST_SMOKE_COMMAND"
            cat "$TEMP_DIR/smoke.err" >&2 2>/dev/null || true
            fail 8 "Staged smoke test failed" \
                "Inspect the binary/loader error above, then re-run with a compatible release."
        }
    else
        ( cd "$STAGED_APP" && ./tuitube --help ) \
            >"$TEMP_DIR/smoke.out" 2>"$TEMP_DIR/smoke.err" || {
            log_error "Staged TuiTube smoke test failed:"
            cat "$TEMP_DIR/smoke.err" >&2 2>/dev/null || true
            fail 8 "Staged smoke test failed" \
                "Inspect the binary/loader error above, then re-run with a compatible release."
        }
        if ( cd "$STAGED_APP" && ./tuitube --version ) \
            >"$TEMP_DIR/version.out" 2>"$TEMP_DIR/version.err"; then
            _rss_version=$(head -n 1 "$TEMP_DIR/version.out" | tr -d '\r')
            [ "$_rss_version" = "TuiTube $RESOLVED_VERSION" ] || {
                log_error "Staged TuiTube reports '$_rss_version', expected 'TuiTube $RESOLVED_VERSION'."
                fail 8 "Staged binary does not match release $RESOLVED_VERSION" \
                    "Report the release; the archive binary is not the requested version."
            }
            log_verify "Staged TuiTube version matches $RESOLVED_VERSION"
        elif grep -Fq -- '--update' "$TEMP_DIR/smoke.out" && grep -Fq -- '--uninstall' "$TEMP_DIR/smoke.out"; then
            log_check "Staged TuiTube predates --version; CLI update/uninstall support confirmed"
        else
            log_error "Staged TuiTube lacks --version and does not advertise --update/--uninstall."
            fail 8 "Staged binary is not a compatible TuiTube build" \
                "Report the release; the archive binary is stale or incomplete."
        fi
    fi
    log_verify "Staged TuiTube --help smoke test passed"
}

run_installed_smoke() {
    if [ -n "${TUITUBE_TEST_SMOKE_COMMAND:-}" ]; then
        ( cd "$INSTALL_DIR" && "$TUITUBE_TEST_SMOKE_COMMAND" ) \
            >"$TEMP_DIR/smoke.out" 2>"$TEMP_DIR/smoke.err" || {
            log_error "Installed smoke command failed: $TUITUBE_TEST_SMOKE_COMMAND"
            cat "$TEMP_DIR/smoke.err" >&2 2>/dev/null || true
            fail 8 "Installed smoke test failed" \
                "The previous install will be restored; inspect the smoke failure."
        }
    else
        ( cd "$INSTALL_DIR" && ./tuitube --help ) \
            >"$TEMP_DIR/smoke.out" 2>"$TEMP_DIR/smoke.err" || {
            log_error "Installed TuiTube smoke test failed:"
            cat "$TEMP_DIR/smoke.err" >&2 2>/dev/null || true
            fail 8 "Installed smoke test failed" \
                "The previous install will be restored; report the release if the binary cannot run."
        }
        if ( cd "$INSTALL_DIR" && ./tuitube --version ) \
            >"$TEMP_DIR/version.out" 2>"$TEMP_DIR/version.err"; then
            _ris_version=$(head -n 1 "$TEMP_DIR/version.out" | tr -d '\r')
            [ "$_ris_version" = "TuiTube $RESOLVED_VERSION" ] || {
                log_error "Installed TuiTube reports '$_ris_version', expected 'TuiTube $RESOLVED_VERSION'."
                fail 8 "Installed binary does not match release $RESOLVED_VERSION" \
                    "The previous install will be restored; report the release if the binary cannot run."
            }
            log_verify "Installed TuiTube version matches $RESOLVED_VERSION"
        elif grep -Fq -- '--update' "$TEMP_DIR/smoke.out" && grep -Fq -- '--uninstall' "$TEMP_DIR/smoke.out"; then
            log_check "Installed TuiTube predates --version; CLI update/uninstall support confirmed"
        else
            log_error "Installed TuiTube lacks --version and does not advertise --update/--uninstall."
            fail 8 "Installed binary is not a compatible TuiTube build" \
                "The previous install will be restored; report the release if the binary cannot run."
        fi
    fi
    log_verify "Installed TuiTube --help smoke test passed"
}

plugin_target_is_managed() {
    [ "$OLD_MANIFEST_OK" -eq 1 ] && [ "$OLD_PLUGIN_MANAGED" -eq 1 ] &&
        [ -s "$OLD_PLUGIN_PATHS_FILE" ] &&
        grep -Fxq -- "$PLUGIN_TARGET" "$OLD_PLUGIN_PATHS_FILE"
}

prepare_plugin() {
    PLUGIN_SKIP_COPY=0
    PLUGIN_ALLOW_REPLACE=0
    PLUGIN_FORCE_BACKUP=0
    PLUGIN_KEEP_BACKUP=0
    PLUGIN_EXISTED=0
    PLUGIN_MANAGED=0
    : > "$PLUGIN_PATHS_FILE"
    if [ "$INSTALL_PLUGIN" -eq 0 ]; then
        if [ "$OLD_MANIFEST_OK" -eq 1 ] && [ "$OLD_PLUGIN_MANAGED" -eq 1 ] &&
            [ -s "$OLD_PLUGIN_PATHS_FILE" ]; then
            _pp_carry=1
            while IFS= read -r _pp_old_path; do
                [ -n "$_pp_old_path" ] || continue
                _pp_old_path=$(normalize_path "$_pp_old_path" 2>/dev/null || true)
                if [ -z "$_pp_old_path" ] ||
                    ! path_within "$_pp_old_path" "$PLUGIN_DIR" ||
                    { [ ! -f "$_pp_old_path" ] && [ ! -L "$_pp_old_path" ]; }; then
                    _pp_carry=0
                    break
                fi
            done < "$OLD_PLUGIN_PATHS_FILE"
            if [ "$_pp_carry" -eq 1 ]; then
                PLUGIN_MANAGED=1
                cp "$OLD_PLUGIN_PATHS_FILE" "$PLUGIN_PATHS_FILE" ||
                    fail 9 "Could not carry forward the managed plugin manifest" \
                        "Check temporary-directory permissions and re-run."
                log_check "Carrying forward managed mpv plugin ownership"
            fi
        fi
        return 0
    fi
    command -v mpv >/dev/null 2>&1 ||
        fail 4 "mpv is required before installing the TuiTube plugin" \
            "Install mpv or re-run with --install-mpv --yes, then re-run the installer."
    [ -n "$PLUGIN_SOURCE" ] && [ -f "$PLUGIN_SOURCE" ] ||
        fail 7 "Staged archive is missing tuitube.so" \
            "Report the release; the plugin cannot be installed."
    if [ -e "$PLUGIN_TARGET" ] || [ -L "$PLUGIN_TARGET" ]; then
        if [ -L "$PLUGIN_TARGET" ]; then
            log_error 'Cannot update the mpv plugin: the plugin location is a link to another file.'
            log_error "Plugin location: $PLUGIN_TARGET"
            log_error "Links to: $(readlink "$PLUGIN_TARGET")"
            log_error 'To keep using that plugin, run the installer again and choose No when asked to update the mpv plugin.'
            log_error 'To use the release plugin instead, rename the link shown above, then run the installer again and choose Yes.'
            exit 9
        elif [ ! -f "$PLUGIN_TARGET" ]; then
            fail 9 "Cannot install the mpv plugin: $PLUGIN_TARGET is a directory or another unsupported file type." \
                'Rename that item to keep a backup, then run the installer again.'
        fi
        _pp_managed=0
        if plugin_target_is_managed; then
            _pp_managed=1
        fi
        PLUGIN_EXISTED=1
        if cmp -s "$PLUGIN_SOURCE" "$PLUGIN_TARGET"; then
            PLUGIN_SKIP_COPY=1
            if [ "$_pp_managed" -eq 1 ]; then
                PLUGIN_MANAGED=1
                printf '%s\n' "$PLUGIN_TARGET" > "$PLUGIN_PATHS_FILE"
                log_check "Managed mpv plugin is already up to date: $PLUGIN_TARGET"
            else
                PLUGIN_MANAGED=0
                log_check "Existing unmanaged mpv plugin already matches; leaving it unmanaged"
            fi
            return 0
        fi
        if [ "$_pp_managed" -eq 1 ]; then
            PLUGIN_ALLOW_REPLACE=1
            log_check "Updating installer-managed mpv plugin: $PLUGIN_TARGET"
            return 0
        fi
        if [ "$FORCE" -ne 1 ]; then
            log_error "Conflicting mpv plugin file: $PLUGIN_TARGET"
            fail 9 "Plugin target already exists with different content" \
                "Re-run with --force to back up the existing plugin and replace it."
        fi
        PLUGIN_ALLOW_REPLACE=1
        PLUGIN_FORCE_BACKUP=1
        log_warn "Replacing conflicting mpv plugin because --force was supplied"
        return 0
    fi
}

install_prepared_plugin() {
    [ "$INSTALL_PLUGIN" -eq 1 ] || return 0
    if [ "$PLUGIN_SKIP_COPY" -eq 1 ]; then
        if [ "$PLUGIN_MANAGED" -eq 1 ]; then
            printf '%s\n' "$PLUGIN_TARGET" > "$PLUGIN_PATHS_FILE"
        fi
        return 0
    fi
    mkdir -p "$PLUGIN_DIR" ||
        fail 9 "Could not create the mpv plugin directory" \
            "Fix permissions for $PLUGIN_DIR and re-run."
    if [ "$PLUGIN_EXISTED" -eq 1 ]; then
        PLUGIN_BACKUP=$PLUGIN_TARGET.bak.$(date +%Y%m%d%H%M%S)
        _ipp_i=1
        while [ -e "$PLUGIN_BACKUP" ]; do
            PLUGIN_BACKUP=$PLUGIN_TARGET.bak.$(date +%Y%m%d%H%M%S).$_ipp_i
            _ipp_i=$((_ipp_i + 1))
        done
        cp -p "$PLUGIN_TARGET" "$PLUGIN_BACKUP" ||
            fail 9 "Could not back up the existing mpv plugin" \
                "Check permissions for $PLUGIN_DIR and re-run."
    fi
    _ipp_tmp=$PLUGIN_DIR/.tuitube.so.download.$$
    cp "$PLUGIN_SOURCE" "$_ipp_tmp" ||
        fail 9 "Could not copy the mpv plugin into place" \
            "Check permissions for $PLUGIN_DIR and re-run."
    chmod 0755 "$_ipp_tmp" || {
        rm -f "$_ipp_tmp"
        fail 9 "Could not chmod the staged mpv plugin" \
            "Check filesystem permissions and re-run."
    }
    mv -f "$_ipp_tmp" "$PLUGIN_TARGET" || {
        rm -f "$_ipp_tmp"
        fail 9 "Could not move the mpv plugin into place" \
            "Check permissions for $PLUGIN_DIR and re-run."
    }
    PLUGIN_NEW_INSTALLED=1
    PLUGIN_MANAGED=1
    printf '%s\n' "$PLUGIN_TARGET" > "$PLUGIN_PATHS_FILE"
    if [ "$PLUGIN_FORCE_BACKUP" -eq 1 ]; then
        PLUGIN_KEEP_BACKUP=1
        log_install "Previous mpv plugin backed up at $PLUGIN_BACKUP"
    fi
    log_install "mpv plugin installed at $PLUGIN_TARGET"
}

install_app_swap() {
    if [ -n "$PLUGIN_SOURCE" ] && [ "$PLUGIN_SOURCE" = "$STAGED_APP/tuitube.so" ]; then
        PLUGIN_SOURCE=$TEMP_DIR/tuitube.so.plugin-source
        cp "$STAGED_APP/tuitube.so" "$PLUGIN_SOURCE" ||
            fail 9 "Could not retain the staged plugin for installation" \
                "Check temporary-directory permissions and re-run."
    fi
    MUTATION_STARTED=1
    if [ -e "$INSTALL_DIR" ]; then
        BACKUP_DIR=$INSTALL_DIR.bak.$(date +%Y%m%d%H%M%S)
        _ias_i=1
        while [ -e "$BACKUP_DIR" ]; do
            BACKUP_DIR=$INSTALL_DIR.bak.$(date +%Y%m%d%H%M%S).$_ias_i
            _ias_i=$((_ias_i + 1))
        done
        mv "$INSTALL_DIR" "$BACKUP_DIR" ||
            fail 9 "Could not back up the existing install directory" \
                "Check permissions for $INSTALL_DIR and re-run."
        APP_BACKED_UP=1
        log_install "Backed up existing install to $BACKUP_DIR"
    fi
    mv "$STAGED_APP" "$INSTALL_DIR" ||
        fail 9 "Could not move the staged app into place" \
            "Check permissions for $INSTALL_DIR and re-run."
    APP_SWAPPED=1
    log_install "Installing application files at $INSTALL_DIR"
}

path_contains_bin() {
    _pcb_old_ifs=$IFS
    IFS=:
    for _pcb_entry in $PATH; do
        if [ "$_pcb_entry" = "$BIN_DIR" ]; then
            IFS=$_pcb_old_ifs
            return 0
        fi
    done
    IFS=$_pcb_old_ifs
    return 1
}

create_shim() {
    mkdir -p "$BIN_DIR" ||
        fail 9 "Could not create the PATH shim directory" \
            "Fix permissions for $BIN_DIR and re-run."
    if [ -L "$SHIM_PATH" ]; then
        _cs_current=$(readlink "$SHIM_PATH" || true)
        case $_cs_current in
            /*) _cs_current_norm=$(normalize_path "$_cs_current" || true) ;;
            *) _cs_current_norm=$(normalize_path "$BIN_DIR/$_cs_current" || true) ;;
        esac
        if [ "$_cs_current_norm" = "$INSTALL_DIR/tuitube" ]; then
            log_check "The tuitube command already points to $INSTALL_DIR/tuitube"
            return 0
        fi
        SHIM_EXISTED=1
        SHIM_OLD_TARGET=$_cs_current
    elif [ -e "$SHIM_PATH" ]; then
        fail 9 "PATH shim path is not a symlink: $SHIM_PATH" \
            "Move it aside and re-run."
    fi
    _cs_tmp=$BIN_DIR/.tuitube.link.$$
    ln -s "$INSTALL_DIR/tuitube" "$_cs_tmp" ||
        fail 9 "Could not create the PATH symlink" \
            "Check permissions for $BIN_DIR and re-run."
    mv -f "$_cs_tmp" "$SHIM_PATH" || {
        rm -f "$_cs_tmp"
        fail 9 "Could not move the PATH symlink into place" \
            "Check permissions for $BIN_DIR and re-run."
    }
    SHIM_CHANGED=1
    log_install "Creating the tuitube command at $SHIM_PATH"
}

verify_shim() {
    [ -L "$SHIM_PATH" ] ||
        fail 4 "PATH shim is missing: $SHIM_PATH" \
            "Re-run the installer or create the symlink manually."
    _vs_target=$(readlink "$SHIM_PATH" || true)
    case $_vs_target in
        /*) _vs_norm=$(normalize_path "$_vs_target" || true) ;;
        *) _vs_norm=$(normalize_path "$BIN_DIR/$_vs_target" || true) ;;
    esac
    [ "$_vs_norm" = "$INSTALL_DIR/tuitube" ] ||
        fail 4 "PATH shim points to an unexpected target: $SHIM_PATH -> $_vs_target" \
            "Remove the shim and re-run the installer."
    if path_contains_bin; then
        _vs_resolved=$(command -v tuitube 2>/dev/null || true)
        if [ -z "$_vs_resolved" ]; then
            fail 4 "PATH contains $BIN_DIR but 'tuitube' does not resolve" \
                "Open a new shell or check for a broken PATH entry."
        fi
        _vs_resolved=$(normalize_path "$_vs_resolved" 2>/dev/null || true)
        [ "$_vs_resolved" = "$SHIM_PATH" ] ||
            fail 4 "PATH resolves tuitube to $_vs_resolved instead of $_SHIM_PATH" \
                "Move the conflicting executable or put $BIN_DIR earlier in PATH."
    else
        log_warn "$BIN_DIR is not on PATH"
        log_warn "Add it with: export PATH=\"$BIN_DIR:\$PATH\""
    fi
}

escape_desktop_exec() {
    _ede_out=
    _ede_rest=$1
    while [ -n "$_ede_rest" ]; do
        _ede_c=${_ede_rest%"${_ede_rest#?}"}
        _ede_rest=${_ede_rest#?}
        case $_ede_c in
            '"') _ede_out=$_ede_out'\"' ;;
            '`') _ede_out=$_ede_out'\`' ;;
            '$') _ede_out=$_ede_out'\$' ;;
            '%') _ede_out=$_ede_out'%%' ;;
            *) _ede_out=$_ede_out$_ede_c ;;
        esac
    done
    printf '%s' "$_ede_out"
}

preserve_failed_launcher_ownership() {
    [ "$LAUNCHER_WRITTEN" -eq 1 ] && return 0
    if [ "$OLD_LAUNCHER_MANAGED" -eq 1 ] && [ -n "$OLD_LAUNCHER_PATH" ]; then
        LAUNCHER_MANAGED=1
        LAUNCHER_PATH=$OLD_LAUNCHER_PATH
        log_check "Preserving managed desktop launcher: $LAUNCHER_PATH"
    fi
}

prepare_icon() {
    ICON_SOURCE=$STAGED_APP/tuitube.png
    ICON_MANAGED=0
    ICON_CHANGED=0
    ICON_EXISTED=0
    ICON_NEW_INSTALLED=0
    ICON_BACKUP=
    [ -f "$ICON_SOURCE" ] || {
        log_warn "Release has no tuitube.png; keeping the existing desktop icon"
        return 0
    }
    mkdir -p "$ICON_DIR" 2>/dev/null || {
        log_warn "Could not create icon directory: $ICON_DIR"
        return 0
    }
    if [ -L "$ICON_PATH" ] || { [ -e "$ICON_PATH" ] && [ ! -f "$ICON_PATH" ]; }; then
        log_warn "Icon path is not a regular file: $ICON_PATH"
        return 0
    fi
    if [ -f "$ICON_PATH" ] && cmp -s "$ICON_SOURCE" "$ICON_PATH"; then
        ICON_MANAGED=1
        log_check "Desktop icon already up to date: $ICON_PATH"
        return 0
    fi
    if [ -f "$ICON_PATH" ]; then
        _pi_old_managed=0
        if [ "$OLD_MANIFEST_OK" -eq 1 ]; then
            _pi_old_managed=$(manifest_get "$MANIFEST_FILE" icon_managed bool 2>/dev/null || true)
        fi
        if [ "$_pi_old_managed" != true ] && [ "$FORCE" -eq 0 ]; then
            log_warn "Existing desktop icon is not installer-managed: $ICON_PATH"
            log_warn "Re-run with --force to replace it after backup"
            return 0
        fi
        ICON_BACKUP=$TEMP_DIR/tuitube.png.previous
        cp -p "$ICON_PATH" "$ICON_BACKUP" 2>/dev/null || {
            log_warn "Could not back up the existing desktop icon: $ICON_PATH"
            return 0
        }
        ICON_EXISTED=1
    fi
    _pi_tmp=$ICON_DIR/.tuitube.png.tmp.$$
    cp "$ICON_SOURCE" "$_pi_tmp" 2>/dev/null || {
        rm -f "$_pi_tmp"
        log_warn "Could not stage the desktop icon: $ICON_PATH"
        return 0
    }
    chmod 0644 "$_pi_tmp" 2>/dev/null || :
    if ! mv -f "$_pi_tmp" "$ICON_PATH" 2>/dev/null; then
        rm -f "$_pi_tmp"
        log_warn "Could not install the desktop icon: $ICON_PATH"
        return 0
    fi
    ICON_NEW_INSTALLED=1
    ICON_CHANGED=1
    ICON_MANAGED=1
    log_install "Desktop icon installed at $ICON_PATH"
}

verify_icon() {
    [ "$ICON_MANAGED" -eq 1 ] || return 0
    [ -f "$ICON_PATH" ] || log_warn "Desktop icon verification failed: $ICON_PATH"
}

create_launcher_entry() {
    if [ -L "$LAUNCHER_PATH" ] || { [ -e "$LAUNCHER_PATH" ] && [ ! -f "$LAUNCHER_PATH" ]; }; then
        log_warn "Desktop launcher path is not a regular file: $LAUNCHER_PATH"
        preserve_failed_launcher_ownership
        return 0
    fi
    if ! mkdir -p "$LAUNCHER_DIR" 2>/dev/null; then
        log_warn "Could not create desktop launcher directory: $LAUNCHER_DIR"
        preserve_failed_launcher_ownership
        return 0
    fi
    _cl_exec=$(escape_desktop_exec "$INSTALL_DIR/tuitube")
    _cl_content=$(cat <<EOF
[Desktop Entry]
Type=Application
Version=1.0
Name=TuiTube
GenericName=YouTube Client
Comment=Lightweight native Wayland YouTube client
Exec="$_cl_exec"
Terminal=false
Categories=AudioVideo;Video;
Keywords=youtube;video;
StartupNotify=true
X-TuiTube-Managed=true
EOF
)
    if [ "$ICON_MANAGED" -eq 1 ]; then
        _cl_content=$(printf '%s\n' "$_cl_content" | awk '
            /^Exec=/ { print; print "Icon=tuitube"; next }
            { print }
        ')
    fi
    if [ -f "$LAUNCHER_PATH" ]; then
        _cl_existing=$(cat "$LAUNCHER_PATH" 2>/dev/null || true)
        if [ "$_cl_existing" = "$_cl_content" ]; then
            LAUNCHER_MANAGED=1
            LAUNCHER_WRITTEN=1
            log_check "Desktop launcher already up to date: $LAUNCHER_PATH"
            return 0
        fi
        cp "$LAUNCHER_PATH" "$TEMP_DIR/launcher.previous" 2>/dev/null || :
        LAUNCHER_EXISTED=1
        LAUNCHER_OLD_TARGET=$TEMP_DIR/launcher.previous
    fi
    _cl_tmp=$LAUNCHER_DIR/.tuitube.desktop.tmp.$$
    if ! printf '%s\n' "$_cl_content" > "$_cl_tmp" 2>/dev/null; then
        rm -f "$_cl_tmp" 2>/dev/null || :
        log_warn "Could not write desktop launcher entry: $LAUNCHER_PATH"
        preserve_failed_launcher_ownership
        return 0
    fi
    chmod 0644 "$_cl_tmp" 2>/dev/null || :
    if ! mv -f "$_cl_tmp" "$LAUNCHER_PATH" 2>/dev/null; then
        rm -f "$_cl_tmp" 2>/dev/null || :
        log_warn "Could not write desktop launcher entry: $LAUNCHER_PATH"
        preserve_failed_launcher_ownership
        return 0
    fi
    LAUNCHER_CHANGED=1
    LAUNCHER_MANAGED=1
    LAUNCHER_WRITTEN=1
    log_install "Desktop launcher created at $LAUNCHER_PATH"
}

verify_launcher_entry() {
    [ "$LAUNCHER_WRITTEN" -eq 1 ] || return 0
    if [ ! -f "$LAUNCHER_PATH" ]; then
        log_warn "Desktop launcher verification failed: $LAUNCHER_PATH"
        return 0
    fi
    _vl_exec=$(escape_desktop_exec "$INSTALL_DIR/tuitube")
    if ! grep -Fqx "Exec=\"$_vl_exec\"" "$LAUNCHER_PATH" 2>/dev/null; then
        log_warn "Desktop launcher verification failed: $LAUNCHER_PATH"
    fi
    if [ "$ICON_MANAGED" -eq 1 ] && ! grep -Fqx 'Icon=tuitube' "$LAUNCHER_PATH" 2>/dev/null; then
        log_warn "Desktop launcher verification failed: $LAUNCHER_PATH"
    fi
}

rollback() {
    [ "$ROLLBACK_DONE" -eq 1 ] && return 0
    ROLLBACK_DONE=1
    [ "$MUTATION_STARTED" -eq 1 ] || return 0
    log_rollback "Restoring previous app and PATH state"
    _rb_failed=0
    if [ "$SHIM_CHANGED" -eq 1 ]; then
        rm -f "$SHIM_PATH" || _rb_failed=1
        if [ "$SHIM_EXISTED" -eq 1 ] && [ -n "$SHIM_OLD_TARGET" ]; then
            ln -s "$SHIM_OLD_TARGET" "$SHIM_PATH" || _rb_failed=1
        fi
    fi
    if [ "$LAUNCHER_CHANGED" -eq 1 ]; then
        if [ "$LAUNCHER_EXISTED" -eq 1 ] && [ -n "$LAUNCHER_OLD_TARGET" ] && [ -f "$LAUNCHER_OLD_TARGET" ]; then
            mkdir -p "$LAUNCHER_DIR" 2>/dev/null || :
            cp -p "$LAUNCHER_OLD_TARGET" "$LAUNCHER_PATH" || _rb_failed=1
        else
            rm -f "$LAUNCHER_PATH" || _rb_failed=1
        fi
    fi
    if [ "$ICON_NEW_INSTALLED" -eq 1 ] && [ -e "$ICON_PATH" ]; then
        rm -f "$ICON_PATH" || _rb_failed=1
    fi
    if [ "$ICON_EXISTED" -eq 1 ] && [ -n "$ICON_BACKUP" ] && [ -f "$ICON_BACKUP" ]; then
        mkdir -p "$ICON_DIR" 2>/dev/null || :
        cp -p "$ICON_BACKUP" "$ICON_PATH" || _rb_failed=1
    fi
    if [ "$PLUGIN_NEW_INSTALLED" -eq 1 ] && [ -e "$PLUGIN_TARGET" ]; then
        rm -f "$PLUGIN_TARGET" || _rb_failed=1
    fi
    if [ -n "$PLUGIN_BACKUP" ] && [ -e "$PLUGIN_BACKUP" ]; then
        mv -f "$PLUGIN_BACKUP" "$PLUGIN_TARGET" || _rb_failed=1
    fi
    if [ "$YTDLP_NEW_INSTALLED" -eq 1 ] && [ -e "$YTDLP_TARGET" ]; then
        rm -f "$YTDLP_TARGET" || _rb_failed=1
    fi
    if [ "$YTDLP_REPLACED" -eq 1 ] && [ -n "$YTDLP_REPLACED_BACKUP" ] &&
        [ -e "$YTDLP_REPLACED_BACKUP" ]; then
        cp -p "$YTDLP_REPLACED_BACKUP" "$YTDLP_TARGET" || _rb_failed=1
    fi
    if [ "$APP_SWAPPED" -eq 1 ] && [ -e "$INSTALL_DIR" ]; then
        rm -rf "$INSTALL_DIR" || _rb_failed=1
    fi
    if [ "$APP_BACKED_UP" -eq 1 ] && [ -n "$BACKUP_DIR" ] && [ -e "$BACKUP_DIR" ]; then
        mv "$BACKUP_DIR" "$INSTALL_DIR" || _rb_failed=1
    fi
    if [ "$_rb_failed" -ne 0 ]; then
        log_error "Automatic rollback was incomplete. Manual recovery may be required."
        [ -n "$BACKUP_DIR" ] && log_error "Previous app backup: $BACKUP_DIR"
        [ -n "$PLUGIN_BACKUP" ] && log_error "Previous plugin backup: $PLUGIN_BACKUP"
        return 1
    fi
    log_rollback "Previous app and PATH state restored"
    return 0
}

cleanup() {
    _cleanup_status=${1:-$?}
    if [ "$CLEANED" -eq 1 ]; then
        return 0
    fi
    CLEANED=1
    trap - EXIT INT TERM
    if [ "$INSTALL_SUCCESS" -ne 1 ] && [ "$MUTATION_STARTED" -eq 1 ]; then
        if ! rollback; then
            _cleanup_status=9
        fi
    fi
    if [ "$INSTALL_SUCCESS" -ne 1 ] && [ "$MPV_INSTALLED_BY_INSTALLER" -eq 1 ]; then
        log_warn "System package state changed: mpv was installed and will not be rolled back"
    fi
    if [ -n "$STAGING_DIR" ] && [ -e "$STAGING_DIR" ]; then
        rm -rf "$STAGING_DIR" 2>/dev/null || true
    fi
    if [ -n "$TEMP_DIR" ] && [ -e "$TEMP_DIR" ]; then
        rm -rf "$TEMP_DIR" 2>/dev/null || true
    fi
    # Remove the now-empty test tmp parent so cancelled/failed runs leave nothing behind.
    # (rm -d only removes empty directories; a non-empty tmp parent is left untouched.)
    if [ -n "$TEST_ROOT" ]; then
        rm -d "$TEST_ROOT/tmp" 2>/dev/null || true
    fi
    prompt_close
    exit "$_cleanup_status"
}

generate_managed_files() {
    ( cd "$INSTALL_DIR" && find . -type f -print 2>/dev/null |
        sed 's|^\./||' | sort ) > "$TEMP_DIR/all-install-files" ||
        fail 9 "Could not enumerate installed files" \
            "Check permissions for $INSTALL_DIR and re-run."
    if [ -s "$PRESERVED_FILES_FILE" ]; then
        grep -Fvx -f "$PRESERVED_FILES_FILE" "$TEMP_DIR/all-install-files" \
            > "$MANAGED_FILES_FILE" 2>/dev/null || :
    else
        cp "$TEMP_DIR/all-install-files" "$MANAGED_FILES_FILE" ||
            fail 9 "Could not prepare the managed-file manifest" \
                "Check temporary-directory permissions and re-run."
    fi
}

write_manifest() {
    _wm_tmp=$INSTALL_DIR/.tuitube-install.json.tmp.$$
    {
        printf '{\n'
        printf '  "schema_version": 1,\n'
        printf '  "version": "%s",\n' "$(json_escape "$RESOLVED_VERSION")"
        printf '  "platform": "linux-x64",\n'
        printf '  "installed_at": "%s",\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
        printf '  "install_dir": "%s",\n' "$(json_escape "$INSTALL_DIR")"
        printf '  "bin_dir": "%s",\n' "$(json_escape "$BIN_DIR")"
        printf '  "shim_path": "%s",\n' "$(json_escape "$SHIM_PATH")"
        printf '  "path_entry_added": false,\n'
        if [ "$YTDLP_MANAGED" -eq 1 ]; then
            printf '  "ytdlp_managed": true,\n'
        else
            printf '  "ytdlp_managed": false,\n'
        fi
        printf '  "ytdlp_path": "%s",\n' "$(json_escape "$YTDLP_PATH")"
        if [ "$PLUGIN_MANAGED" -eq 1 ]; then
            printf '  "plugin_managed": true,\n'
        else
            printf '  "plugin_managed": false,\n'
        fi
        printf '  "plugin_paths": %s,\n' "$(json_array_from_file "$PLUGIN_PATHS_FILE")"
        if [ "$LAUNCHER_MANAGED" -eq 1 ]; then
            printf '  "launcher_managed": true,\n'
            printf '  "launcher_path": "%s",\n' "$(json_escape "$LAUNCHER_PATH")"
        else
            printf '  "launcher_managed": false,\n'
            printf '  "launcher_path": "",\n'
        fi
        if [ "$ICON_MANAGED" -eq 1 ]; then
            printf '  "icon_managed": true,\n'
            printf '  "icon_path": "%s",\n' "$(json_escape "$ICON_PATH")"
            printf '  "icon_sha256": "%s",\n' "$(sha256_file "$ICON_PATH" 2>/dev/null || printf '')"
        else
            printf '  "icon_managed": false,\n'
            printf '  "icon_path": "",\n'
            printf '  "icon_sha256": "",\n'
        fi
        printf '  "managed_runtime_dlls": [],\n'
        printf '  "managed_files": %s,\n' "$(json_array_from_file "$MANAGED_FILES_FILE")"
        printf '  "preserved_files": %s\n' "$(json_array_from_file "$PRESERVED_FILES_FILE")"
        printf '}\n'
    } > "$_wm_tmp" ||
        fail 9 "Could not write the install manifest" \
            "Check permissions for $INSTALL_DIR and re-run."
    mv -f "$_wm_tmp" "$MANIFEST_FILE" || {
        rm -f "$_wm_tmp"
        fail 9 "Could not move the install manifest into place" \
            "Check permissions for $INSTALL_DIR and re-run."
    }
    log_install "Saving installation details to $MANIFEST_FILE"
}

finalize_success() {
    INSTALL_SUCCESS=1
    if [ -n "$BACKUP_DIR" ] && [ -e "$BACKUP_DIR" ]; then
        rm -rf "$BACKUP_DIR" 2>/dev/null || log_warn "Could not remove backup: $BACKUP_DIR"
    fi
    _fs_parent=$(dirname "$INSTALL_DIR")
    _fs_base=$(basename "$INSTALL_DIR")
    find "$_fs_parent" -mindepth 1 -maxdepth 1 -type d -name "$_fs_base.bak.*" \
        -exec rm -rf {} + 2>/dev/null || true
    if [ -n "$PLUGIN_BACKUP" ] && [ -e "$PLUGIN_BACKUP" ] && [ "$PLUGIN_KEEP_BACKUP" -ne 1 ]; then
        rm -f "$PLUGIN_BACKUP" 2>/dev/null || log_warn "Could not remove plugin backup: $PLUGIN_BACKUP"
    fi
    if [ "$YTDLP_MANAGED" -eq 1 ]; then
        log_install "TuiTube download helper (yt-dlp): $YTDLP_PATH"
    elif [ -n "$YTDLP_PATH" ]; then
        log_install "Using existing yt-dlp: $YTDLP_PATH"
    fi
    if [ "$PLUGIN_MANAGED" -eq 1 ]; then
        log_install "TuiTube plugin for mpv: $PLUGIN_TARGET"
    fi
    if [ "$PLUGIN_KEEP_BACKUP" -eq 1 ] && [ -n "$PLUGIN_BACKUP" ]; then
        log_install "Previous mpv plugin kept at $PLUGIN_BACKUP"
    fi
    if [ "$MPV_INSTALLED_BY_INSTALLER" -eq 1 ]; then
        log_warn "System package state changed: mpv was installed and will not be rolled back"
    fi
    if [ "$FFMPEG_INSTALLED_BY_INSTALLER" -eq 1 ] && [ "$INSTALL_SUCCESS" -ne 1 ]; then
        log_warn "System package state changed: ffmpeg was installed and will not be rolled back"
    fi
    if ! path_contains_bin; then
        log_warn "Add the tuitube command directory to PATH for new shells:"
        log_warn "  export PATH=\"$BIN_DIR:\$PATH\""
    fi
    if ! command -v ffmpeg >/dev/null 2>&1; then
        log_warn 'ffmpeg is not installed; downloads may be limited to a single video file. Install ffmpeg with your package manager for higher-quality downloads.'
    fi
    setup_deno
    if [ "$OLD_MANIFEST_OK" -eq 1 ] && [ -n "$OLD_VERSION" ]; then
        if [ "$OLD_VERSION" != "$RESOLVED_VERSION" ]; then
            print_success updated
        else
            print_success reinstalled
        fi
    else
        print_success installed
    fi
}

already_installed() {
    [ "$OLD_MANIFEST_OK" -eq 1 ] || return 1
    [ "$OLD_VERSION" = "$RESOLVED_VERSION" ] || return 1
    [ "$FORCE" -eq 0 ] || return 1
    [ -x "$INSTALL_DIR/tuitube" ] || return 1
    if ! ( cd "$INSTALL_DIR" && ./tuitube --version ) \
        >"$TEMP_DIR/installed-version.out" 2>/dev/null; then
        log_check "Could not verify installed TuiTube version, reinstalling $RESOLVED_VERSION"
        return 1
    fi
    _ai_version=$(head -n 1 "$TEMP_DIR/installed-version.out" | tr -d '\r')
    if [ "$_ai_version" != "TuiTube $RESOLVED_VERSION" ]; then
        log_check "Installed tuitube reports '$_ai_version', reinstalling $RESOLVED_VERSION"
        return 1
    fi
    log_check "TuiTube $RESOLVED_VERSION is already installed at $INSTALL_DIR"
    run_installed_smoke
    if [ "$MPV_PENDING" -eq 1 ]; then
        install_mpv_package
    fi
    if [ "$UPDATE_MODE" -eq 1 ]; then
        log_check "Dependency refresh already completed for this update"
    fi
    MUTATION_STARTED=1
    if [ "$OLD_YTDLP_MANAGED" -eq 1 ] && [ -n "$OLD_YTDLP_PATH" ]; then
        YTDLP_MANAGED=1
        YTDLP_PATH=$OLD_YTDLP_PATH
    fi
    if [ "$OLD_PLUGIN_MANAGED" -eq 1 ]; then
        PLUGIN_MANAGED=1
        PLUGIN_PATHS_FILE=$TEMP_DIR/plugin-paths-carry
        if [ -n "$OLD_PLUGIN_PATHS_FILE" ]; then
            cp "$OLD_PLUGIN_PATHS_FILE" "$PLUGIN_PATHS_FILE" 2>/dev/null || :
        fi
    fi
    if [ "$OLD_MANIFEST_OK" -eq 1 ]; then
        _ai_old_icon=$(manifest_get "$MANIFEST_FILE" icon_managed bool 2>/dev/null || true)
        _ai_old_icon_path=$(manifest_get "$MANIFEST_FILE" icon_path string 2>/dev/null || true)
        if [ "$_ai_old_icon" = true ] && [ -n "$_ai_old_icon_path" ]; then
            _ai_old_icon_path=$(normalize_path "$_ai_old_icon_path" 2>/dev/null || true)
            if [ "$_ai_old_icon_path" = "$ICON_PATH" ] && [ -f "$ICON_PATH" ]; then
                ICON_MANAGED=1
                log_check "Keeping managed desktop icon: $ICON_PATH"
            fi
        fi
    fi
    create_shim
    verify_shim
    if [ "$LAUNCHER_ENABLED" -eq 1 ]; then
        create_launcher_entry
        verify_launcher_entry
        verify_icon
    elif [ "$OLD_LAUNCHER_MANAGED" -eq 1 ] && [ -n "$OLD_LAUNCHER_PATH" ]; then
        preserve_failed_launcher_ownership
    fi
    if [ "$LAUNCHER_WRITTEN" -eq 1 ] && [ "$OLD_LAUNCHER_MANAGED" -eq 1 ] && [ -n "$OLD_LAUNCHER_PATH" ] && [ "$OLD_LAUNCHER_PATH" != "$LAUNCHER_PATH" ]; then
        log_warn "Previous desktop launcher left in place: $OLD_LAUNCHER_PATH"
    fi
    if [ "$INSTALL_PLUGIN" -eq 1 ]; then
        [ -f "$INSTALL_DIR/tuitube.so" ] ||
            fail 4 "The installed app is missing tuitube.so" \
                "Re-run with --force to reinstall the archive before installing the plugin."
        PLUGIN_SOURCE=$INSTALL_DIR/tuitube.so
        prepare_plugin
        install_prepared_plugin
    fi
    if [ -n "$OLD_MANAGED_FILES_FILE" ] && [ -s "$OLD_MANAGED_FILES_FILE" ]; then
        cp "$OLD_MANAGED_FILES_FILE" "$MANAGED_FILES_FILE" ||
            fail 9 "Could not carry forward the managed-file manifest" \
                "Check temporary-directory permissions and re-run."
    else
        generate_managed_files
    fi
    if [ -n "$OLD_PRESERVED_FILES_FILE" ] && [ -s "$OLD_PRESERVED_FILES_FILE" ]; then
        cp "$OLD_PRESERVED_FILES_FILE" "$PRESERVED_FILES_FILE" ||
            fail 9 "Could not carry forward the preserved-file manifest" \
                "Check temporary-directory permissions and re-run."
    fi
    write_manifest
    INSTALL_SUCCESS=1
    if ! command -v ffmpeg >/dev/null 2>&1; then
        log_warn 'ffmpeg is not installed; downloads may be limited to a single video file. Install ffmpeg with your package manager for higher-quality downloads.'
    fi
    setup_deno
    print_success current
    return 0
}

print_mpv_dry_run() {
    if command -v mpv >/dev/null 2>&1; then
        log_check "mpv: present at $(command -v mpv)"
    elif [ "$INSTALL_MPV" -eq 1 ]; then
        log_check "mpv: missing; would install with the system package manager (--install-mpv --yes)"
    else
        log_warn "mpv: missing; the real install would fail until mpv is installed or --install-mpv --yes is used"
        log_warn "  Arch: sudo pacman -S mpv | Debian/Ubuntu: sudo apt install mpv | Fedora: sudo dnf install mpv"
    fi
}

print_dry_run() {
    log_check "Platform: $OS_NAME $ARCH_NAME"
    log_check "Install directory: $INSTALL_DIR"
    log_check "PATH shim: $SHIM_PATH"
    log_check "Desktop launcher: $LAUNCHER_PATH"
    log_check "yt-dlp config path: $YTDLP_TARGET"
    if [ "$INSTALL_PLUGIN" -eq 1 ]; then
        log_check "mpv plugin target: $PLUGIN_TARGET"
    fi
    if [ -n "$VERSION" ]; then
        log_check "Version: $VERSION"
    else
        log_check "Version: latest available release (resolved during the real install)"
    fi
    log_check "Download tool: $DOWNLOADER"
    log_check "Archive extractor: tar"
    log_check "Checksum tool: $SHA256_TOOL"
    print_mpv_dry_run
    if command -v yt-dlp >/dev/null 2>&1; then
        log_check "yt-dlp: present at $(command -v yt-dlp)"
    elif [ "$NO_YTDLP" -eq 1 ]; then
        log_check "yt-dlp: missing; --no-ytdlp would skip installation"
    else
        log_check "yt-dlp: missing; would download and checksum-verify it into $YTDLP_TARGET"
    fi
    if [ "$INSTALL_PLUGIN" -eq 1 ] && ! command -v mpv >/dev/null 2>&1; then
        log_warn "The mpv plugin would fail until mpv is present"
    fi
    if ! command -v ffmpeg >/dev/null 2>&1; then
        if [ "$INSTALL_FFMPEG" -eq 1 ]; then
            log_check "ffmpeg: missing; would install with the system package manager (--install-ffmpeg --yes)"
        else
            log_warn "ffmpeg: missing; downloads will use the single-file fallback (often 360p)"
            log_warn "  Install with --install-ffmpeg --yes or your package manager"
        fi
    fi
    setup_deno
    log_install "Would prepare files beside $INSTALL_DIR, verify them, check that TuiTube starts, then install them"
    log_install "Would create or update the tuitube command after the startup check passes"
    log_check "Dry run complete; no files or PATH entries were changed"
}

print_manual_cleanup_paths() {
    log_error "Managed app directory: $INSTALL_DIR"
    log_error "PATH shim: $SHIM_PATH"
    log_error "Desktop launcher: $LAUNCHER_PATH"
    log_error "Installer yt-dlp path: $YTDLP_TARGET"
    log_error "mpv plugin path: $PLUGIN_TARGET"
    log_error "Remove only paths you recognize; user config/state and downloads must be preserved."
}

print_uninstall_dry_run() {
    MANIFEST_FILE=$INSTALL_DIR/.tuitube-install.json
    if [ ! -f "$MANIFEST_FILE" ]; then
        if [ -e "$INSTALL_DIR" ] || [ -L "$SHIM_PATH" ]; then
            log_error "Install manifest is missing: $MANIFEST_FILE"
            print_manual_cleanup_paths
            exit 9
        fi
        log_check "TuiTube is not installed under $INSTALL_DIR"
        exit 0
    fi
    if ! read_manifest "$MANIFEST_FILE"; then
        log_error "Install manifest is corrupt or does not match $INSTALL_DIR"
        print_manual_cleanup_paths
        exit 9
    fi
    log_check "Would uninstall using manifest: $MANIFEST_FILE"
    log_install "Would remove installer-managed app files and PATH shim: $SHIM_PATH"
    log_install "Would remove only manifest-managed yt-dlp/plugin paths"
    log_install "Would preserve user config/state, downloads, and unmanaged files"
    log_check "Dry run complete; no files or PATH entries were changed"
}

uninstall_main() {
    MANIFEST_FILE=$INSTALL_DIR/.tuitube-install.json
    if [ ! -f "$MANIFEST_FILE" ]; then
        if [ -e "$INSTALL_DIR" ] || [ -L "$SHIM_PATH" ]; then
            log_error "Install manifest is missing: $MANIFEST_FILE"
            print_manual_cleanup_paths
            exit 9
        fi
        log_check "TuiTube is not installed under $INSTALL_DIR"
        exit 0
    fi
    if ! read_manifest "$MANIFEST_FILE"; then
        log_error "Install manifest is corrupt or does not match $INSTALL_DIR"
        print_manual_cleanup_paths
        exit 9
    fi
    log_check "Uninstalling TuiTube $OLD_VERSION"
    _um_ytdlp=$(manifest_get "$MANIFEST_FILE" ytdlp_path string || true)
    _um_ytdlp_managed=$(manifest_get "$MANIFEST_FILE" ytdlp_managed bool || true)
    if [ "$_um_ytdlp_managed" = true ] && [ -n "$_um_ytdlp" ]; then
        _um_ytdlp=$(normalize_path "$_um_ytdlp" 2>/dev/null || true)
        if [ -n "$_um_ytdlp" ] && path_within "$_um_ytdlp" "$CONFIG_DIR"; then
            if [ -f "$_um_ytdlp" ]; then
                rm -f "$_um_ytdlp" ||
                    fail 9 "Could not remove managed yt-dlp" \
                        "Remove it manually: $_um_ytdlp"
                log_install "Removed managed yt-dlp: $_um_ytdlp"
            fi
        elif [ -n "$_um_ytdlp" ] && path_within "$_um_ytdlp" "$INSTALL_DIR"; then
            :
        else
            log_warn "Leaving yt-dlp outside managed paths: $_um_ytdlp"
        fi
    fi

    _um_launcher_managed=$(manifest_get "$MANIFEST_FILE" launcher_managed bool || true)
    _um_launcher=$(manifest_get "$MANIFEST_FILE" launcher_path string || true)
    _um_launcher_install_dir=$(manifest_get "$MANIFEST_FILE" install_dir string || true)
    _um_icon_managed=$(manifest_get "$MANIFEST_FILE" icon_managed bool || true)
    _um_icon_path=$(manifest_get "$MANIFEST_FILE" icon_path string || true)
    _um_icon_sha=$(manifest_get "$MANIFEST_FILE" icon_sha256 string || true)

    _um_plugin_managed=$(manifest_get "$MANIFEST_FILE" plugin_managed bool || true)
    if [ "$_um_plugin_managed" = true ]; then
        _um_plugin_paths=$TEMP_DIR/uninstall-plugin-paths
        manifest_get "$MANIFEST_FILE" plugin_paths array > "$_um_plugin_paths" 2>/dev/null || :
        if [ ! -s "$_um_plugin_paths" ]; then
            log_warn "Manifest marks the plugin as managed but records no plugin paths"
            log_warn "Remove the plugin manually if desired: $PLUGIN_TARGET"
        else
            while IFS= read -r _um_plugin; do
                [ -n "$_um_plugin" ] || continue
                _um_plugin=$(normalize_path "$_um_plugin" 2>/dev/null || true)
                [ -n "$_um_plugin" ] || continue
                if path_within "$_um_plugin" "$PLUGIN_DIR"; then
                    if [ -e "$_um_plugin" ] || [ -L "$_um_plugin" ]; then
                        rm -f "$_um_plugin" ||
                            fail 9 "Could not remove managed mpv plugin" \
                                "Remove it manually: $_um_plugin"
                        log_install "Removed managed mpv plugin: $_um_plugin"
                    fi
                else
                    log_warn "Leaving plugin outside the managed plugin directory: $_um_plugin"
                fi
            done < "$_um_plugin_paths"
        fi
    fi

    if [ -d "$INSTALL_DIR" ]; then
        _um_unmanaged=0
        if [ ! -s "$OLD_MANAGED_FILES_FILE" ]; then
            _um_unmanaged=1
        else
            ( cd "$INSTALL_DIR" && find . \( -type f -o -type l \) -print 2>/dev/null |
                sed 's|^\./||' | sort ) > "$TEMP_DIR/uninstall-current-files" ||
                fail 9 "Could not enumerate installed files" \
                    "Check permissions for $INSTALL_DIR and re-run uninstall."
            while IFS= read -r _um_file; do
                [ -n "$_um_file" ] || continue
                [ "$_um_file" = ".tuitube-install.json" ] && continue
                if ! grep -Fx "$_um_file" "$OLD_MANAGED_FILES_FILE" >/dev/null 2>&1; then
                    _um_unmanaged=1
                    break
                fi
            done < "$TEMP_DIR/uninstall-current-files"
        fi
        if [ "$_um_unmanaged" -eq 1 ]; then
            _um_preserved=$INSTALL_DIR.preserved.$(date +%Y%m%d%H%M%S)
            _um_i=1
            while [ -e "$_um_preserved" ]; do
                _um_preserved=$INSTALL_DIR.preserved.$(date +%Y%m%d%H%M%S).$_um_i
                _um_i=$((_um_i + 1))
            done
            mv "$INSTALL_DIR" "$_um_preserved" ||
                fail 9 "Could not preserve the install directory with unmanaged files" \
                    "Move it manually and remove the shim: $INSTALL_DIR"
            log_install "Preserved install directory with unmanaged files: $_um_preserved"
        else
            rm -rf "$INSTALL_DIR" ||
                fail 9 "Could not remove the managed install directory" \
                    "Remove it manually after verifying its contents: $INSTALL_DIR"
            log_install "Removed managed install directory: $INSTALL_DIR"
        fi
    else
        log_check "Install directory already absent: $INSTALL_DIR"
    fi

    if [ -L "$SHIM_PATH" ]; then
        _um_shim_target=$(readlink "$SHIM_PATH" || true)
        case $_um_shim_target in
            /*) _um_shim_norm=$(normalize_path "$_um_shim_target" 2>/dev/null || true) ;;
            *) _um_shim_norm=$(normalize_path "$BIN_DIR/$_um_shim_target" 2>/dev/null || true) ;;
        esac
        if [ "$_um_shim_norm" = "$INSTALL_DIR/tuitube" ]; then
            rm -f "$SHIM_PATH" ||
                fail 9 "Could not remove the managed PATH shim" \
                    "Remove it manually: $SHIM_PATH"
            log_install "Removed managed PATH shim: $SHIM_PATH"
        else
            log_warn "Leaving unrelated PATH shim: $SHIM_PATH -> $_um_shim_target"
        fi
    elif [ -e "$SHIM_PATH" ]; then
        log_warn "Leaving non-symlink PATH entry: $SHIM_PATH"
    fi

    if [ "$_um_launcher_managed" = true ]; then
        if [ -z "$_um_launcher" ]; then
            _um_launcher=$LAUNCHER_PATH
        fi
        _um_launcher=$(normalize_path "$_um_launcher" 2>/dev/null || true)
        if [ -z "$_um_launcher" ]; then
            log_warn "Manifest launcher path is invalid; leaving it in place"
        elif [ "$_um_launcher" != "$LAUNCHER_PATH" ] && ! path_within "$_um_launcher" "$LAUNCHER_DIR"; then
            log_warn "Leaving desktop launcher outside the managed directory: $_um_launcher"
        elif [ ! -f "$_um_launcher" ]; then
            log_check "Desktop launcher already absent: $_um_launcher"
        elif [ -L "$_um_launcher" ]; then
            log_warn "Leaving symlinked desktop launcher: $_um_launcher"
        else
            _um_install_dir=$(normalize_path "$_um_launcher_install_dir" 2>/dev/null || true)
            _um_expected_exec=$(escape_desktop_exec "$_um_install_dir/tuitube")
            _um_expected=$(cat <<EOF
[Desktop Entry]
Type=Application
Version=1.0
Name=TuiTube
GenericName=YouTube Client
Comment=Lightweight native Wayland YouTube client
Exec="$_um_expected_exec"
Icon=tuitube
Terminal=false
Categories=AudioVideo;Video;
Keywords=youtube;video;
StartupNotify=true
X-TuiTube-Managed=true
EOF
)
            _um_actual=$(cat "$_um_launcher" 2>/dev/null || true)
            _um_expected_no_icon=$(printf '%s\n' "$_um_expected" | grep -Fvx 'Icon=tuitube' || true)
            if [ "$_um_actual" = "$_um_expected" ] || [ "$_um_actual" = "$_um_expected_no_icon" ]; then
                rm -f "$_um_launcher" ||
                    fail 9 "Could not remove the managed desktop launcher"                         "Remove it manually: $_um_launcher"
                log_install "Removed managed desktop launcher: $_um_launcher"
            else
                log_warn "Leaving modified desktop launcher: $_um_launcher"
            fi
        fi
    fi
    if [ "$_um_icon_managed" = true ] && [ -n "$_um_icon_path" ]; then
        _um_icon_path=$(normalize_path "$_um_icon_path" 2>/dev/null || true)
        _um_icon_expected=$(normalize_path "$ICON_PATH" 2>/dev/null || true)
        if [ -z "$_um_icon_path" ]; then
            log_warn "Manifest icon path is invalid; leaving it in place"
        elif [ "$_um_icon_path" != "$_um_icon_expected" ]; then
            log_warn "Leaving desktop icon outside the managed directory: $_um_icon_path"
        elif [ ! -e "$_um_icon_path" ]; then
            log_check "Desktop icon already absent: $_um_icon_path"
        elif [ -L "$_um_icon_path" ] || [ ! -f "$_um_icon_path" ]; then
            log_warn "Leaving non-regular desktop icon: $_um_icon_path"
        else
            _um_icon_actual=$(sha256_file "$_um_icon_path" 2>/dev/null || true)
            if [ -n "$_um_icon_sha" ] && [ "$_um_icon_actual" = "$_um_icon_sha" ]; then
                rm -f "$_um_icon_path" ||
                    fail 9 "Could not remove the managed desktop icon" \
                        "Remove it manually: $_um_icon_path"
                log_install "Removed managed desktop icon: $_um_icon_path"
                rmdir "$ICON_DIR" 2>/dev/null || :
            else
                log_warn "Leaving modified desktop icon: $_um_icon_path"
            fi
        fi
    fi
    log_install "Uninstall complete. User config/state and downloads were preserved."
}

# run_uninstall_flow — shared by the --uninstall flag and the interactive operation menu.
# Assumes trap/parse_args are done; performs its own preflight then uninstalls.
run_uninstall_flow() {
    detect_platform
    setup_paths
    command -v awk >/dev/null 2>&1 ||
        fail 4 "awk is required" "Install awk (usually provided by gawk or mawk) and re-run."
    if command -v sha256sum >/dev/null 2>&1; then
        SHA256_TOOL=sha256sum
    elif command -v shasum >/dev/null 2>&1; then
        SHA256_TOOL=shasum
    else
        fail 4 "No SHA-256 tool is available" \
            "Install coreutils (sha256sum) or Perl shasum and re-run."
    fi
    command -v jq >/dev/null 2>&1 && HAVE_JQ=1 || HAVE_JQ=0
    if [ "$DRY_RUN" -eq 1 ]; then
        print_uninstall_dry_run
        exit 0
    fi
    create_temp
    uninstall_main
    exit 0
}

main() {
    CLEANED=0
    ROLLBACK_DONE=0
    trap 'cleanup $?' EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    setup_color
    parse_args "$@"
    if [ "$SHOW_HELP" -eq 1 ]; then
        usage
        exit 0
    fi
    if [ "$UNINSTALL" -eq 1 ]; then
        run_uninstall_flow
    fi
    if [ -n "${TUITUBE_TEST_SMOKE_COMMAND:-}" ]; then
        case $TUITUBE_TEST_SMOKE_COMMAND in
            /*) ;;
            *) usage_error "TUITUBE_TEST_SMOKE_COMMAND must be an absolute executable path" ;;
        esac
        [ -x "$TUITUBE_TEST_SMOKE_COMMAND" ] ||
            usage_error "TUITUBE_TEST_SMOKE_COMMAND is not executable"
    fi
    detect_platform
    setup_paths
    detect_tools
    preflight_destination
    if [ "$DRY_RUN" -eq 1 ]; then
        print_dry_run
        exit 0
    fi
    detect_mpv_initial
    PROMPT_SUPPORTED=0
    if prompt_supported; then
        if prompt_open; then
            PROMPT_SUPPORTED=1
        fi
    fi
    if [ "$PROMPT_SUPPORTED" -eq 1 ]; then
        print_welcome
        # Manifest state is needed early: the launcher question is skipped when a
        # managed entry already exists, and the yt-dlp question needs ownership info.
        create_temp
        prepare_manifest_state
        if [ "$UPDATE_MODE" -eq 1 ]; then
            probe_ytdlp_update
        fi

        # Question 1: operation menu — only when no mode flag was passed on the CLI.
        # (install/update/uninstall selection here behaves exactly like the flags.)
        if [ "$UPDATE_MODE" -eq 0 ]; then
            ask_menu 'Choose your operation:' \
                'Install/Reinstall (recommended)' 'Update' 'Uninstall'
            case $PROMPT_RESULT in
                1) ;;
                2) UPDATE_MODE=1
                   probe_ytdlp_update
                   ;;
                3) prompt_close
                   run_uninstall_flow ;;
                cancel) cancel_install ;;
            esac
        fi

        # HARD RULE: update mode never suggests installing additional packages.
        # New plugin, ffmpeg and shortcut installation prompts are install-mode only.
        if [ "$UPDATE_MODE" -eq 0 ]; then
            # Question 2: mpv plugin — default flipped to Install; skipped when the
            # manifest already records an installer-managed plugin (nothing to decide).
            if [ "$MPV_PRESENT" -eq 1 ] && [ "$INSTALL_PLUGIN" -eq 0 ] && [ "$OLD_PLUGIN_MANAGED" -ne 1 ]; then
                ask_menu 'mpv was found. Install the TuiTube plugin to browse YouTube inside mpv?' \
                    'Install (recommended)' 'Skip for now'
                case $PROMPT_RESULT in
                    1) INSTALL_PLUGIN=1 ;;
                    cancel) cancel_install ;;
                esac
            elif [ "$OLD_PLUGIN_MANAGED" -eq 1 ] && [ "$INSTALL_PLUGIN" -eq 0 ]; then
                log_check 'The TuiTube mpv plugin is already managed; keeping it installed.'
            fi
            # Question 3: ffmpeg — install mode only, only when missing and a
            # package manager is available.
            if ! command -v ffmpeg >/dev/null 2>&1 && [ "$INSTALL_FFMPEG" -eq 0 ] && [ -n "$(ffmpeg_package_manager)" ]; then
                ask_menu 'Install ffmpeg to enable higher-quality video downloads?' \
                    'Install (recommended)' 'No'
                case $PROMPT_RESULT in
                    1) INSTALL_FFMPEG=1 ;;
                    cancel) cancel_install ;;
                esac
            fi
            if [ "$NO_YTDLP" -eq 0 ] && ! external_on_path deno && external_on_path pacman; then
                ask_menu 'Deno helps yt-dlp solve YouTube challenges. Install it with pacman?' \
                    'Install (recommended)' 'Skip for now'
                case $PROMPT_RESULT in
                    1) INSTALL_DENO=1 ;;
                    cancel) cancel_install ;;
                esac
            fi
            # Desktop entry — skipped when a managed launcher already
            # exists (reinstall/update of an existing install keeps it as-is).
            if [ "$OLD_LAUNCHER_MANAGED" -ne 1 ]; then
                ask_menu 'Create a desktop app entry for TuiTube?' \
                    'Yes  (recommended)' 'No'
                case $PROMPT_RESULT in
                    2) LAUNCHER_ENABLED=0 ;;
                    cancel) cancel_install ;;
                esac
            fi
        else
            # Question 5 (update mode only): managed yt-dlp refresh, asked up front.
            if [ "$YTDLP_UPDATE_AVAILABLE" -eq 1 ]; then
                ask_menu "Update TuiTube-managed yt-dlp? ($YTDLP_UPDATE_CURRENT -> $YTDLP_UPDATE_LATEST)" \
                    'Yes  (recommended)' 'No'
                case $PROMPT_RESULT in
                    1) YTDLP_UPDATE_CONSENT=1 ;;
                    cancel) cancel_install ;;
                esac
            fi
            plugin_update_choice=
            if [ "$INSTALL_PLUGIN" -eq 0 ] && plugin_target_is_managed; then
                ask_menu 'Update the TuiTube-managed mpv plugin?' 'Yes (recommended)' 'No'
                plugin_update_choice=$PROMPT_RESULT
                case $plugin_update_choice in
                    1) INSTALL_PLUGIN=1 ;;
                    cancel) cancel_install ;;
                esac
            fi
        fi

        # Question 6: aligned two-column summary + proceed confirmation.
        if [ "$UPDATE_MODE" -eq 1 ]; then
            prompt_print ''
            prompt_print 'Update summary:'
            print_summary_row 'Operation' 'Update'
            print_summary_row 'Location' "$INSTALL_DIR"
            print_summary_row 'Command' "$SHIM_PATH"
            prompt_print 'User configuration, history and downloads are kept.'
            if [ "$YTDLP_UPDATE_AVAILABLE" -eq 1 ]; then
                if [ "$YTDLP_UPDATE_CONSENT" -eq 1 ]; then
                    print_summary_row 'yt-dlp' "Yes ($YTDLP_UPDATE_CURRENT -> $YTDLP_UPDATE_LATEST)"
                else
                    print_summary_row 'yt-dlp' 'Skip'
                fi
            fi
            if [ "$INSTALL_PLUGIN" -eq 1 ]; then
                print_summary_row 'mpv plugin' 'Yes'
            elif [ "$plugin_update_choice" = 2 ]; then
                print_summary_row 'mpv plugin' 'Skip'
            fi
            ask_menu 'Proceed with update?' 'Yes  (recommended)' 'No, cancel'
        else
            prompt_print ''
            prompt_print 'Installation summary:'
            print_summary_row 'Operation' 'Install'
            print_summary_row 'Location' "$INSTALL_DIR"
            print_summary_row 'Command' "$SHIM_PATH"
            prompt_print 'User configuration, history and downloads are kept.'
            # No plugin row when the manifest already records an installer-managed
            # plugin: there is nothing to decide and 'Skip' would be misleading
            # (the plugin stays installed).
            if [ "$MPV_PRESENT" -eq 1 ] && [ "$OLD_PLUGIN_MANAGED" -ne 1 ]; then
                if [ "$INSTALL_PLUGIN" -eq 1 ]; then
                    print_summary_row 'mpv plugin' 'Install'
                else
                    print_summary_row 'mpv plugin' 'Skip'
                fi
            fi
            if ! command -v ffmpeg >/dev/null 2>&1; then
                if [ "$INSTALL_FFMPEG" -eq 1 ]; then
                    print_summary_row 'ffmpeg' 'Install'
                    prompt_print "FFmpeg uses the detected system package manager ($(ffmpeg_package_manager)); it may request elevation."
                    prompt_print 'System package changes are separate from app rollback.'
                else
                    print_summary_row 'ffmpeg' 'Skip'
                fi
            fi
            if [ "$NO_YTDLP" -eq 0 ] && ! external_on_path deno; then
                if [ "$INSTALL_DENO" -eq 1 ]; then
                    print_summary_row 'Deno' 'Install with pacman (may request elevation)'
                    prompt_print 'Deno is managed separately and stays installed after TuiTube removal.'
                else
                    print_summary_row 'Deno' 'Skip'
                fi
            fi
            if [ "$LAUNCHER_ENABLED" -eq 1 ]; then
                print_summary_row 'Desktop entry' 'Yes'
            else
                print_summary_row 'Desktop entry' 'No'
            fi
            ask_menu 'Proceed with installation?' 'Yes  (recommended)' 'No, cancel'
        fi
        case $PROMPT_RESULT in
            1) ;;
            *) cancel_install ;;
        esac
        prompt_close
    else
        if [ "$ASSUME_YES" -eq 0 ] && [ "${TUITUBE_TEST_NONINTERACTIVE:-0}" != 1 ]; then
            log_warn 'Non-interactive input; using recommended defaults.'
        fi
    fi
    create_temp
    prepare_manifest_state
    if [ "$UPDATE_MODE" -eq 1 ] && [ "$PROMPT_SUPPORTED" -eq 0 ] &&
        plugin_target_is_managed; then
        INSTALL_PLUGIN=1
    fi
    if [ "$INSTALL_PLUGIN" -eq 1 ]; then
        check_writable_target "$PLUGIN_DIR" "mpv plugin directory"
    fi
    if [ "$UPDATE_MODE" -eq 1 ]; then
        INSTALL_FFMPEG=0
        update_managed_ytdlp
        report_update_dependencies
    fi
    resolve_release
    setup_release_urls
    if already_installed; then
        exit 0
    fi
    fetch_required "$SUMS_URL" "$TEMP_DIR/SHA256SUMS.txt" "TuiTube checksums" 3
    fetch_required "$ARCHIVE_URL" "$TEMP_DIR/$ARCHIVE_NAME" "TuiTube archive" 3
    verify_checksum "$TEMP_DIR/$ARCHIVE_NAME" "$TEMP_DIR/SHA256SUMS.txt" "$ARCHIVE_NAME" "TuiTube archive"
    prepare_ytdlp
    if [ "$MPV_PENDING" -eq 1 ]; then
        install_mpv_package
    fi
    if [ "$INSTALL_FFMPEG" -eq 1 ]; then
        install_ffmpeg_package
    fi
    create_staging
    validate_archive "$TEMP_DIR/$ARCHIVE_NAME"
    extract_archive "$TEMP_DIR/$ARCHIVE_NAME"
    PLUGIN_SOURCE=$STAGED_APP/tuitube.so
    preserve_install_files
    prepare_icon
    run_staged_smoke
    prepare_plugin
    install_app_swap
    install_prepared_ytdlp
    run_installed_smoke
    create_shim
    verify_shim
    if [ "$LAUNCHER_ENABLED" -eq 1 ]; then
        create_launcher_entry
        verify_launcher_entry
        verify_icon
    elif [ "$OLD_LAUNCHER_MANAGED" -eq 1 ] && [ -n "$OLD_LAUNCHER_PATH" ]; then
        preserve_failed_launcher_ownership
    fi
    if [ "$LAUNCHER_WRITTEN" -eq 1 ] && [ "$OLD_LAUNCHER_MANAGED" -eq 1 ] && [ -n "$OLD_LAUNCHER_PATH" ] && [ "$OLD_LAUNCHER_PATH" != "$LAUNCHER_PATH" ]; then
        log_warn "Previous desktop launcher left in place: $OLD_LAUNCHER_PATH"
    fi
    install_prepared_plugin
    generate_managed_files
    write_manifest
    finalize_success
    exit 0
}

main "$@"
