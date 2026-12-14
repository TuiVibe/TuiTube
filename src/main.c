#include "app.h"
#include "diagnostics.h"
#include "http.h"
#include "player.h"
#include "ui.h"
#include "util.h"
#include "version.h"
#include "wayland.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool valid_update_tag(const char *tag) {
    return tag[0] && tag[0] != '-' && strcmp(tag, "v") != 0 &&
           !strstr(tag, "..") &&
           tag[strspn(tag, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._-")] == '\0';
}

#ifdef _WIN32
#include <windows.h>

typedef enum {
    INSTALLER_MODE_INSTALL = 0,
    INSTALLER_MODE_UPDATE,
    INSTALLER_MODE_UNINSTALL
} InstallerMode;

static const char *installer_flag_for_mode(InstallerMode mode) {
    switch (mode) {
        case INSTALLER_MODE_UPDATE: return "--update";
        case INSTALLER_MODE_UNINSTALL: return "--uninstall";
        default: return "";
    }
}

/* GUI-subsystem binaries start without a console. When stdout is already
   redirected (pipe/file) the inherited handle works as-is — and MUST be used,
   because reopening CONOUT$ would write to the console screen buffer and
   bypass the pipe entirely, leaving callers that capture output (the
   installer's version probe, CI smoke tests) with nothing. Only attach to
   the parent console for interactive use, when stdout is not redirected. */
static bool std_stream_redirected(DWORD std_handle) {
    HANDLE h = GetStdHandle(std_handle);
    if (!h || h == INVALID_HANDLE_VALUE) return false;
    return GetFileType(h) != FILE_TYPE_CHAR;
}

static void attach_parent_console(void) {
    bool out_redirected = std_stream_redirected(STD_OUTPUT_HANDLE);
    bool err_redirected = std_stream_redirected(STD_ERROR_HANDLE);
    if (out_redirected && err_redirected) return;
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    if (!out_redirected) (void)freopen("CONOUT$", "w", stdout);
    if (!err_redirected) (void)freopen("CONOUT$", "w", stderr);
}

#define TT_INSTALLER_PS1_URL_W L"https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1"

static wchar_t *win32_quote_arg(const wchar_t *arg) {
    size_t len = wcslen(arg);
    size_t extra = 2;
    for (const wchar_t *p = arg; *p; p++) {
        if (*p == L'"') extra += 1;
    }
    wchar_t *out = malloc((len + extra + 1) * sizeof(wchar_t));
    if (!out) return NULL;
    wchar_t *w = out;
    *w++ = L'"';
    for (const wchar_t *p = arg; *p; p++) {
        if (*p == L'"') *w++ = L'\\';
        *w++ = *p;
    }
    *w++ = L'"';
    *w = L'\0';
    return out;
}

static int run_installer_passthrough(InstallerMode mode, const char *tag) {
    attach_parent_console();

    char exe_dir[PATH_MAX];
    bool have_exe_dir = tt_get_exe_dir(exe_dir, sizeof(exe_dir));

    wchar_t *wscript = NULL;
    if (have_exe_dir) {
        char *local = tt_path_join(exe_dir, "install.ps1");
        if (local && tt_file_exists(local)) {
            wscript = tt_utf8_to_wide(local);
        }
        free(local);
    }

    wchar_t *wps = NULL;
    wchar_t system32[MAX_PATH];
    UINT sn = GetSystemDirectoryW(system32, MAX_PATH);
    if (sn > 0 && sn < MAX_PATH) {
        size_t need = wcslen(system32) + wcslen(L"\\WindowsPowerShell\\v1.0\\powershell.exe") + 1;
        wps = malloc(need * sizeof(wchar_t));
        if (wps) {
            wcscpy(wps, system32);
            wcscat(wps, L"\\WindowsPowerShell\\v1.0\\powershell.exe");
        }
    }
    if (!wps || GetFileAttributesW(wps) == INVALID_FILE_ATTRIBUTES) {
        free(wps);
        wps = NULL;
        const wchar_t *fallback = L"C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
        wps = malloc((wcslen(fallback) + 1) * sizeof(wchar_t));
        if (wps) wcscpy(wps, fallback);
    }
    if (!wps) {
        free(wscript);
        fprintf(stderr, "Error: out of memory\n");
        return 1;
    }

    wchar_t *wtag = tag ? tt_utf8_to_wide(tag) : NULL;
    if (tag && !wtag) {
        free(wscript);
        free(wps);
        fprintf(stderr, "Error: out of memory\n");
        return 1;
    }

    const wchar_t *action = mode == INSTALLER_MODE_UNINSTALL ? L" -Uninstall"
                          : mode == INSTALLER_MODE_UPDATE ? L" -Update" : L"";
    const wchar_t *pin = wtag ? L" -Version " : L"";
    size_t args_len = wcslen(action) + wcslen(pin) + (wtag ? wcslen(wtag) : 0);
    wchar_t *cmdline = NULL;
    if (wscript) {
        wchar_t *qscript = win32_quote_arg(wscript);
        wchar_t *qps = win32_quote_arg(wps);
        if (qscript && qps) {
            size_t clen = wcslen(qps) + wcslen(L" -NoProfile -ExecutionPolicy Bypass -File ") +
                          wcslen(qscript) + args_len + 1;
            cmdline = malloc(clen * sizeof(wchar_t));
            if (cmdline) {
                wcscpy(cmdline, qps);
                wcscat(cmdline, L" -NoProfile -ExecutionPolicy Bypass -File ");
                wcscat(cmdline, qscript);
                wcscat(cmdline, action);
                if (wtag) {
                    wcscat(cmdline, pin);
                    wcscat(cmdline, wtag);
                }
            }
        }
        free(qscript);
        free(qps);
    } else {
        wchar_t *qps = win32_quote_arg(wps);
        if (qps) {
            const wchar_t *boot =
                L" -NoProfile -ExecutionPolicy Bypass -Command \""
                L"$ErrorActionPreference='Stop';"
                L"$tmp=Join-Path $env:TEMP ('tuitube-install-'+[Guid]::NewGuid().ToString('N')+'.ps1');"
                L"try {"
                L"Invoke-WebRequest -Uri '" TT_INSTALLER_PS1_URL_W L"' -UseBasicParsing -OutFile $tmp;"
                L"& $tmp";
            const wchar_t *boot_end =
                L"; exit $LASTEXITCODE"
                L"} finally { Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue }\"";
            size_t clen = wcslen(qps) + wcslen(boot) + args_len +
                          (wtag ? 2 : 0) + wcslen(boot_end) + 1;
            cmdline = malloc(clen * sizeof(wchar_t));
            if (cmdline) {
                wcscpy(cmdline, qps);
                wcscat(cmdline, boot);
                wcscat(cmdline, action);
                if (wtag) {
                    wcscat(cmdline, pin);
                    wcscat(cmdline, L"'");
                    wcscat(cmdline, wtag);
                    wcscat(cmdline, L"'");
                }
                wcscat(cmdline, boot_end);
            }
        }
        free(qps);
    }
    free(wscript);
    free(wtag);

    if (!cmdline) {
        free(wps);
        fprintf(stderr, "Error: out of memory\n");
        return 1;
    }

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);

    BOOL ok = CreateProcessW(NULL, cmdline, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
    DWORD last_err = ok ? 0 : GetLastError();
    free(cmdline);
    free(wps);
    if (!ok) {
        fprintf(stderr, "Error: failed to launch PowerShell (error %lu)\n", (unsigned long)last_err);
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)exit_code;
}
#else
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

typedef enum {
    INSTALLER_MODE_INSTALL = 0,
    INSTALLER_MODE_UPDATE,
    INSTALLER_MODE_UNINSTALL
} InstallerMode;

static const char *installer_flag_for_mode(InstallerMode mode) {
    switch (mode) {
        case INSTALLER_MODE_UPDATE: return "--update";
        case INSTALLER_MODE_UNINSTALL: return "--uninstall";
        default: return "";
    }
}

#define TT_INSTALLER_SH_URL "https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh"

static int run_installer_passthrough(InstallerMode mode, const char *tag) {
    char exe_dir[PATH_MAX];
    char *local = NULL;
    if (tt_get_exe_dir(exe_dir, sizeof(exe_dir))) {
        local = tt_path_join(exe_dir, "install.sh");
        if (local && !tt_file_exists(local)) {
            free(local);
            local = NULL;
        }
    }

    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "Error: failed to start the installer: %s\n", strerror(errno));
        free(local);
        return 1;
    }
    if (pid == 0) {
        if (local) {
            const char *flag = installer_flag_for_mode(mode);
            if (tag) {
                execl("/bin/sh", "sh", local, flag, "--version", tag, (char *)NULL);
            } else if (flag[0]) {
                execl("/bin/sh", "sh", local, flag, (char *)NULL);
            } else {
                execl("/bin/sh", "sh", local, (char *)NULL);
            }
        } else {
            const char *script =
                "set -e\n"
                "tmp=\"${TMPDIR:-/tmp}/tuitube-install.$$.sh\"\n"
                "trap 'rm -f \"$tmp\"' EXIT\n"
                "curl -fsSL \"$TTURL\" -o \"$tmp\"\n"
                "if [ \"$TTMODE\" = uninstall ]; then\n"
                "  sh \"$tmp\" --uninstall\n"
                "elif [ \"$TTMODE\" = update ]; then\n"
                "  if [ \"$#\" -gt 0 ]; then\n"
                "    sh \"$tmp\" --update --version \"$1\"\n"
                "  else\n"
                "    sh \"$tmp\" --update\n"
                "  fi\n"
                "else\n"
                "  sh \"$tmp\"\n"
                "fi\n";
            setenv("TTURL", TT_INSTALLER_SH_URL, 1);
            setenv("TTMODE", mode == INSTALLER_MODE_UNINSTALL ? "uninstall"
                           : mode == INSTALLER_MODE_UPDATE ? "update" : "install", 1);
            execl("/bin/sh", "sh", "-c", script, "sh", tag, (char *)NULL);
        }
        _exit(127);
    }
    free(local);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            fprintf(stderr, "Error: failed to wait for the installer: %s\n", strerror(errno));
            return 1;
        }
    }
    if (WIFEXITED(status)) {
        if (WEXITSTATUS(status) == 127) {
            fprintf(stderr, "Error: failed to launch the installer shell\n");
            return 1;
        }
        return WEXITSTATUS(status);
    }
    fprintf(stderr, "Error: installer terminated abnormally\n");
    return 1;
}

static volatile sig_atomic_t g_sig_stop = 0;

static void handle_stop_sig(int sig) {
    (void)sig;
    g_sig_stop = 1;
}
#endif

static void print_help(const char *prog) {
#ifdef _WIN32
    const char *tagline = "Lightweight native Windows YouTube client.";
#else
    const char *tagline = "Lightweight native Wayland YouTube client.";
#endif
    printf("Usage: %s [OPTIONS]\n\n"
           "%s\n\n"
           "Options:\n"
           "  --config-dir <dir>   Override configuration directory\n"
           "  --update [<tag>]     Update to the latest stable release or an exact tag\n"
           "  --uninstall          Re-run the platform installer to remove TuiTube\n"
           "  --version            Print the TuiTube version and exit\n"
           "  -h, --help           Show this help message and exit\n",
           prog, tagline);
}

static bool standalone_play_video(void *play_ctx, const TuiTubeConfig *cfg,
                                  const MediaItem *video,
                                  char *err_buf, size_t err_cap) {
    (void)play_ctx;
    return player_launch(cfg, video, err_buf, err_cap);
}

static void wl_tramp_render(void *ctx, cairo_t *cr, int w, int h) {
    AppState *app = ctx;
    if (app->ui) ui_on_render(app->ui, cr, w, h);
}
static void wl_tramp_resize(void *ctx, int w, int h) {
    AppState *app = ctx;
    if (app->ui) ui_on_resize(app->ui, w, h);
}
static void wl_tramp_motion(void *ctx, double x, double y) {
    AppState *app = ctx;
    if (app->ui) ui_on_pointer_motion(app->ui, x, y);
}
static void wl_tramp_button(void *ctx, TtMouseButton btn, bool pressed, bool dbl, double x, double y) {
    AppState *app = ctx;
    if (app->ui) ui_on_pointer_button(app->ui, btn, pressed, dbl, x, y);
}
static void wl_tramp_axis(void *ctx, double dx, double dy) {
    AppState *app = ctx;
    if (app->ui) ui_on_pointer_axis(app->ui, dx, dy);
}
static void wl_tramp_leave(void *ctx) {
    AppState *app = ctx;
    if (app->ui) ui_on_pointer_leave(app->ui);
}
static void wl_tramp_key(void *ctx, uint32_t mods, xkb_keysym_t sym, const char *utf8, bool pressed) {
    AppState *app = ctx;
    if (app->ui) ui_on_key(app->ui, mods, sym, utf8, pressed);
}
static void wl_tramp_ime(void *ctx, const WaylandImeEvent *ev) {
    AppState *app = ctx;
    if (app->ui) ui_on_ime(app->ui, ev);
}

int main(int argc, char **argv) {
    const char *cli_config_dir = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
#ifdef _WIN32
            attach_parent_console();
#endif
            print_help(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--config-dir") == 0) {
            if (i + 1 >= argc) {
#ifdef _WIN32
                attach_parent_console();
#endif
                fprintf(stderr, "Error: --config-dir requires an argument\n");
                return 1;
            }
            cli_config_dir = argv[++i];
        } else if (strcmp(argv[i], "--update") == 0) {
            if (i + 1 == argc) return run_installer_passthrough(INSTALLER_MODE_UPDATE, NULL);
            if (i + 2 == argc && valid_update_tag(argv[i + 1])) {
                return run_installer_passthrough(INSTALLER_MODE_UPDATE, argv[i + 1]);
            }
#ifdef _WIN32
            attach_parent_console();
#endif
            fprintf(stderr, "Usage: tuitube --update [<tag>]\n");
            return 1;
        } else if (strcmp(argv[i], "--uninstall") == 0) {
            return run_installer_passthrough(INSTALLER_MODE_UNINSTALL, NULL);
        } else if (strcmp(argv[i], "--version") == 0) {
#ifdef _WIN32
            attach_parent_console();
#endif
            printf("TuiTube %s\n", TT_VERSION);
            return 0;
        } else {
#ifdef _WIN32
            attach_parent_console();
#endif
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_help(argv[0]);
            return 1;
        }
    }

#ifdef _WIN32
#ifdef TT_DIAGNOSTICS
    attach_parent_console();
    const char *host = "win32";
#endif
    TT_DIAG("INFO", "app", "startup", "version=%s platform=windows build=debug", TT_VERSION);
    tt_win32_refresh_path();
#else
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, handle_stop_sig);
    signal(SIGTERM, handle_stop_sig);
#ifdef TT_DIAGNOSTICS
    const char *host = "wayland";
#endif
    TT_DIAG("INFO", "app", "startup", "version=%s platform=linux build=debug", TT_VERSION);
#endif
    player_install_sigchld_handler();

    if (!http_global_init()) {
        TT_DIAG("ERROR", "app", "startup.failed", "stage=libcurl_init");
        fprintf(stderr, "Failed to initialize libcurl\n");
        return 1;
    }
    TT_DIAG("INFO", "app", "startup.complete", "stage=libcurl_init");

    AppState app = {0};

    WaylandCallbacks wl_cbs = {
        .on_render = wl_tramp_render,
        .on_resize = wl_tramp_resize,
        .on_pointer_motion = wl_tramp_motion,
        .on_pointer_button = wl_tramp_button,
        .on_pointer_axis = wl_tramp_axis,
        .on_pointer_leave = wl_tramp_leave,
        .on_key = wl_tramp_key,
        .on_ime = wl_tramp_ime,
    };

    char err[256] = {0};
    WaylandApp *wl = wayland_create(1024, 640, "TuiTube", &wl_cbs, &app, err, sizeof(err));
    if (!wl) {
        TT_DIAG("ERROR", "app", "startup.failed", "stage=host_create host=%s", host);
        fprintf(stderr, "Error: %s\n", err[0] ? err : "Failed to initialize Wayland");
        http_global_cleanup();
        return 1;
    }
    TT_DIAG("INFO", "app", "startup.complete", "stage=host_create host=%s", host);

    if (!app_init(&app, cli_config_dir, wl, standalone_play_video, NULL, NULL)) {
        TT_DIAG("ERROR", "app", "startup.failed", "stage=application_config_init");
        fprintf(stderr, "Error: failed to initialize application\n");
        wayland_destroy(wl);
        http_global_cleanup();
        return 1;
    }
    TT_DIAG("INFO", "app", "startup.complete", "stage=application_config_init");

#ifdef _WIN32
    void *notify_handle = app_notify_handle(&app);
    while (!wayland_should_quit(wl)) {
        app_poll_downloads(&app);
        bool playback_active = app_poll_playback(&app);
        int timeout = (playback_active || player_get_active_download_summary(NULL, NULL, 0))
                      ? TT_PLAYBACK_POLL_MS : -1;
        wayland_render_if_needed(wl);
        bool extra_ready = false;
        int pr = win32_poll_once(wl, notify_handle, timeout, &extra_ready);
        if (pr < 0) {
            TT_DIAG("WARN", "app", "poll.failed", "host=%s", host);
            break;
        }
        if (extra_ready) {
            app_process_async_results(&app);
        }
        app_poll_downloads(&app);
    }
#else
    int notify_fd = app_notify_fd(&app);
    while (!g_sig_stop && !wayland_should_quit(wl)) {
        app_poll_downloads(&app);
        bool playback_active = app_poll_playback(&app);
        int timeout = (playback_active || player_get_active_download_summary(NULL, NULL, 0))
                      ? TT_PLAYBACK_POLL_MS : -1;
        wayland_render_if_needed(wl);
        bool extra_ready = false;
        int pr = wayland_poll_once(wl, notify_fd, timeout, &extra_ready);
        if (pr < 0) {
            TT_DIAG("WARN", "app", "poll.failed", "host=%s", host);
            break;
        }
        if (extra_ready) {
            app_process_async_results(&app);
        }
        app_poll_downloads(&app);
    }
#endif

    app_destroy(&app);
    TT_DIAG("INFO", "app", "shutdown", "stage=application_destroyed");
    wayland_destroy(wl);
    http_global_cleanup();
    TT_DIAG("INFO", "app", "shutdown", "stage=complete");
    return 0;
}
