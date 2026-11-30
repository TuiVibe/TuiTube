#include "app.h"
#include "http.h"
#include "player.h"
#include "ui.h"
#include "util.h"
#include "wayland.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>

static void attach_parent_console(void) {
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        (void)freopen("CONOUT$", "w", stdout);
        (void)freopen("CONOUT$", "w", stderr);
    }
}

#define TT_INSTALLER_PS1_URL "https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.ps1"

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

static int run_installer_passthrough(bool uninstall) {
    attach_parent_console();

    char exe_dir[PATH_MAX];
    bool have_exe_dir = tt_get_exe_dir(exe_dir, sizeof(exe_dir));

    wchar_t *wscript = NULL;
    wchar_t *downloaded_tmp = NULL;
    if (have_exe_dir) {
        char *local = tt_path_join(exe_dir, "install.ps1");
        if (local && tt_file_exists(local)) {
            wscript = tt_utf8_to_wide(local);
        }
        free(local);
    }

    if (!wscript) {
        wchar_t wtmp[MAX_PATH];
        DWORD tn = GetTempPathW(MAX_PATH, wtmp);
        if (tn == 0 || tn >= MAX_PATH) {
            fprintf(stderr, "Error: cannot locate a temporary directory\n");
            return 1;
        }
        wchar_t wpath[MAX_PATH];
        if (GetTempFileNameW(wtmp, L"tti", 0, wpath) == 0) {
            fprintf(stderr, "Error: cannot create a temporary installer file\n");
            return 1;
        }
        wchar_t wps1[MAX_PATH];
        wcscpy(wps1, wpath);
        wchar_t *dot = wcsrchr(wps1, L'.');
        if (!dot || wcslen(wps1) + 2 >= MAX_PATH) {
            DeleteFileW(wpath);
            fprintf(stderr, "Error: cannot create a temporary installer file\n");
            return 1;
        }
        wcscpy(dot, L".ps1");
        if (!MoveFileW(wpath, wps1)) {
            DeleteFileW(wpath);
            fprintf(stderr, "Error: cannot create a temporary installer file\n");
            return 1;
        }
        wcscpy(wpath, wps1);
        wchar_t *wurl = tt_utf8_to_wide(TT_INSTALLER_PS1_URL);
        if (!wurl) {
            DeleteFileW(wpath);
            fprintf(stderr, "Error: out of memory\n");
            return 1;
        }
        HMODULE wininet = LoadLibraryW(L"wininet.dll");
        typedef BOOL (WINAPI *UrlDownloadFn)(void *, LPCWSTR, LPCWSTR, DWORD, void *);
        UrlDownloadFn download_fn = NULL;
        if (wininet) {
            download_fn = (UrlDownloadFn)(void *)GetProcAddress(wininet, "URLDownloadToFileW");
        }
        HRESULT hr = E_FAIL;
        if (download_fn) {
            hr = download_fn(NULL, wurl, wpath, 0, NULL);
        }
        free(wurl);
        if (wininet) FreeLibrary(wininet);
        if (FAILED(hr)) {
            DeleteFileW(wpath);
            fprintf(stderr, "Error: failed to download install.ps1 (check your network connection)\n");
            return 1;
        }
        wscript = malloc((wcslen(wpath) + 1) * sizeof(wchar_t));
        if (!wscript) {
            DeleteFileW(wpath);
            fprintf(stderr, "Error: out of memory\n");
            return 1;
        }
        wcscpy(wscript, wpath);
        downloaded_tmp = wscript;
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

    wchar_t *qscript = win32_quote_arg(wscript);
    if (!qscript) {
        free(wps);
        free(wscript);
        fprintf(stderr, "Error: out of memory\n");
        return 1;
    }
    wchar_t *qps = win32_quote_arg(wps);
    if (!qps) {
        free(qscript);
        free(wps);
        free(wscript);
        fprintf(stderr, "Error: out of memory\n");
        return 1;
    }
    const wchar_t *extra = uninstall ? L" -Uninstall" : L"";
    size_t clen = wcslen(qps) + wcslen(L" -NoProfile -ExecutionPolicy Bypass -File ") + wcslen(qscript) + wcslen(extra) + 1;
    wchar_t *cmdline = malloc(clen * sizeof(wchar_t));
    if (!cmdline) {
        free(qps);
        free(qscript);
        free(wps);
        free(wscript);
        fprintf(stderr, "Error: out of memory\n");
        return 1;
    }
    wcscpy(cmdline, qps);
    wcscat(cmdline, L" -NoProfile -ExecutionPolicy Bypass -File ");
    wcscat(cmdline, qscript);
    wcscat(cmdline, extra);
    free(qps);
    free(qscript);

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
        if (downloaded_tmp) DeleteFileW(downloaded_tmp);
        free(wscript);
        fprintf(stderr, "Error: failed to launch PowerShell (error %lu)\n", (unsigned long)last_err);
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (downloaded_tmp) DeleteFileW(downloaded_tmp);
    free(wscript);
    return (int)exit_code;
}
#else
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#define TT_INSTALLER_SH_URL "https://raw.githubusercontent.com/TuiVibe/TuiTube/main/install.sh"

static int run_installer_passthrough(bool uninstall) {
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
            const char *flag = uninstall ? "--uninstall" : NULL;
            if (flag) {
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
                "if [ \"$TTUNINSTALL\" = 1 ]; then\n"
                "  sh \"$tmp\" --uninstall\n"
                "else\n"
                "  sh \"$tmp\"\n"
                "fi\n";
            setenv("TTURL", TT_INSTALLER_SH_URL, 1);
            setenv("TTUNINSTALL", uninstall ? "1" : "0", 1);
            execl("/bin/sh", "sh", "-c", script, (char *)NULL);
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
           "  --update             Re-run the platform installer to update TuiTube\n"
           "  --uninstall          Re-run the platform installer to remove TuiTube\n"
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
            return run_installer_passthrough(false);
        } else if (strcmp(argv[i], "--uninstall") == 0) {
            return run_installer_passthrough(true);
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
    tt_win32_refresh_path();
#else
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, handle_stop_sig);
    signal(SIGTERM, handle_stop_sig);
#endif
    player_install_sigchld_handler();

    if (!http_global_init()) {
        fprintf(stderr, "Failed to initialize libcurl\n");
        return 1;
    }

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
        fprintf(stderr, "Error: %s\n", err[0] ? err : "Failed to initialize Wayland");
        http_global_cleanup();
        return 1;
    }

    if (!app_init(&app, cli_config_dir, wl, standalone_play_video, NULL, NULL)) {
        fprintf(stderr, "Error: failed to initialize application\n");
        wayland_destroy(wl);
        http_global_cleanup();
        return 1;
    }

#ifdef _WIN32
    void *notify_handle = app_notify_handle(&app);
    while (!wayland_should_quit(wl)) {
        app_poll_downloads(&app);
        wayland_render_if_needed(wl);
        bool extra_ready = false;
        int pr = win32_poll_once(wl, notify_handle, 250, &extra_ready);
        if (pr < 0) break;
        if (extra_ready) {
            app_process_async_results(&app);
        }
        app_poll_downloads(&app);
    }
#else
    int notify_fd = app_notify_fd(&app);
    while (!g_sig_stop && !wayland_should_quit(wl)) {
        app_poll_downloads(&app);
        wayland_render_if_needed(wl);
        bool extra_ready = false;
        int pr = wayland_poll_once(wl, notify_fd, 250, &extra_ready);
        if (pr < 0) break;
        if (extra_ready) {
            app_process_async_results(&app);
        }
        app_poll_downloads(&app);
    }
#endif

    app_destroy(&app);
    wayland_destroy(wl);
    http_global_cleanup();
    return 0;
}
