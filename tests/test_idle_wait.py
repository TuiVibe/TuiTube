#!/usr/bin/env python3
"""Exercise actual backend wait functions with deterministic event-source stubs."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def function(path, name):
    source = (ROOT / path).read_text()
    start = source.index(f"int {name}(")
    end = source.index("\n}\n", start) + 3
    return source[start:end]


HARNESS = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#include <poll.h>
#include <unistd.h>
typedef struct {
    void *display;
    int repeat_timer_fd, repeat_keycode;
    bool repeating, quit, dirty;
} WaylandApp;
static int pending, dispatch_error, dispatches, cancels, waits, last_timeout;
static int prepare(void *d) { (void)d; return pending ? -1 : 0; }
static int dispatch(void *d) {
    (void)d; dispatches++; pending = 0; return dispatch_error ? -1 : 1;
}
static void cancel(void *d) { (void)d; cancels++; }
static int display_fd(void *d) { (void)d; return 10; }
static int flush(void *d) { (void)d; return 0; }
static int test_poll(struct pollfd *fds, nfds_t n, int timeout) {
    waits++; last_timeout = timeout;
    for (nfds_t i = 0; i < n; i++) fds[i].revents = 0;
    if (n > 1) fds[n - 1].revents = POLLIN;
    return n > 1 ? 1 : 0;
}
static void dispatch_xkb_key(WaylandApp *w, int key, bool repeat) {
    (void)w; (void)key; (void)repeat;
}
#define wl_display_prepare_read prepare
#define wl_display_dispatch_pending dispatch
#define wl_display_flush flush
#define wl_display_cancel_read cancel
#define wl_display_get_fd display_fd
#define wl_display_read_events flush
#define poll test_poll
"""

WINDOWS = r"""
typedef void *HANDLE;
typedef unsigned long DWORD;
typedef struct { int message; } MSG;
#define NULL_HANDLE ((HANDLE)0)
#define NULL_WINDOW ((void *)0)
#define WM_QUIT 18
#define PM_REMOVE 1
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 258
#define WAIT_FAILED 0xffffffffUL
#define INFINITE 0xffffffffUL
#define QS_ALLINPUT 1
#define FALSE 0
static bool notified;
static int peek(MSG *msg, void *window, int low, int high, int flags) {
    (void)window; (void)low; (void)high; (void)flags;
    if (!pending) return 0;
    pending--; msg->message = 1; return 1;
}
static void translate(MSG *msg) { (void)msg; }
static void dispatch_message(MSG *msg) { (void)msg; dispatches++; }
static DWORD wait_one(HANDLE h, DWORD timeout) {
    (void)h; (void)timeout; return notified ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}
static DWORD wait_messages(DWORD n, HANDLE *h, int all, DWORD timeout, DWORD mask) {
    (void)n; (void)h; (void)all; (void)mask;
    waits++; last_timeout = timeout == INFINITE ? -1 : (int)timeout;
    return WAIT_TIMEOUT;
}
#define PeekMessageW peek
#define TranslateMessage translate
#define DispatchMessageW dispatch_message
#define WaitForSingleObject wait_one
#define MsgWaitForMultipleObjects wait_messages
"""

CHECKS = r"""
int main(void) {
    WaylandApp wl = {.repeat_timer_fd = -1};
    bool ready = true;
    /* A pending callback starts work without necessarily dirtying the UI. */
    pending = 1;
    assert(wayland_poll_once(&wl, -1, -1, &ready) == 0);
    assert(dispatches == 1 && waits == 0 && cancels == 1 && !ready);
    assert(wayland_poll_once(&wl, -1, 250, &ready) == 0);
    assert(waits == 1 && last_timeout == 250);
    assert(wayland_poll_once(&wl, -1, -1, &ready) == 0);
    assert(waits == 2 && last_timeout == -1);
    assert(wayland_poll_once(&wl, 11, -1, &ready) == 1 && ready);
    pending = 1; dispatch_error = 1;
    assert(wayland_poll_once(&wl, -1, -1, &ready) == -1);
    assert(waits == 3);
    dispatch_error = 0; waits = dispatches = 0;
    pending = 1;
    assert(win32_poll_once(&wl, NULL_HANDLE, -1, &ready) == 0);
    assert(dispatches == 1 && waits == 0 && !ready);
    assert(win32_poll_once(&wl, NULL_HANDLE, 250, &ready) == 0);
    assert(waits == 1 && last_timeout == 250);
    assert(win32_poll_once(&wl, NULL_HANDLE, -1, &ready) == 0);
    assert(waits == 2 && last_timeout == -1);
    pending = 1; notified = true;
    assert(win32_poll_once(&wl, (HANDLE)1, -1, &ready) == 0 && ready);
    assert(waits == 2);
    return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="tuitube-idle-wait-") as directory:
    source = Path(directory) / "test.c"
    binary = Path(directory) / "test"
    source.write_text(
        HARNESS + function("src/wayland.c", "wayland_poll_once")
        + WINDOWS + function("src/win32.c", "win32_poll_once") + CHECKS
    )
    subprocess.run(shlex.split(os.environ.get("CC", "cc")) + [
        "-std=c17", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(binary)
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Idle wait regressions passed (Wayland and Windows stubs)")
