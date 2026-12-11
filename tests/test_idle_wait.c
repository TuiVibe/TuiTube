/* No OS event loop, compositor, polling headers, or source extraction needed. */
#ifdef NDEBUG
#error "Idle-wait regressions require assertions"
#endif
#include "wayland.h"
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

struct WaylandApp {
    void *display;
    int repeat_timer_fd, repeat_keycode;
    bool repeating, quit, dirty;
};
typedef unsigned int nfds_t;
struct pollfd { int fd; short events, revents; };
enum { POLLIN = 1, POLLERR = 8, POLLHUP = 16 };
static int pending, dispatch_error, dispatches, cancels, waits, last_timeout;
static int poll_error;
static int prepare(void *d) { (void)d; return pending ? -1 : 0; }
static int dispatch(void *d) {
    (void)d; ++dispatches; pending = 0; return dispatch_error ? -1 : 1;
}
static void cancel(void *d) { (void)d; ++cancels; }
static int display_fd(void *d) { (void)d; return 10; }
static int flush(void *d) { (void)d; return 0; }
static int test_poll(struct pollfd *fds, nfds_t n, int timeout) {
    ++waits; last_timeout = timeout;
    if (poll_error) { errno = poll_error; return -1; }
    for (nfds_t i = 0; i < n; ++i) fds[i].revents = 0;
    if (n > 1) fds[n - 1].revents = POLLIN;
    return n > 1 ? 1 : 0;
}
static ssize_t test_read(int fd, void *out, size_t n) {
    (void)fd; memset(out, 0, n); return (ssize_t)n;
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
#define read test_read
#include "../src/wayland_wait.inc"
#undef poll
#undef read

typedef void *HANDLE;
typedef uint32_t DWORD;
typedef struct { uint32_t message; } MSG;
#define WM_QUIT 18
#define PM_REMOVE 1
#define WAIT_OBJECT_0 UINT32_C(0)
#define WAIT_TIMEOUT UINT32_C(258)
#define WAIT_FAILED UINT32_MAX
#define INFINITE UINT32_MAX
#define QS_ALLINPUT 1
#ifndef FALSE
#define FALSE 0
#endif
static bool notified, quit_message, wait_error;
static int peek(MSG *msg, void *window, int low, int high, int flags) {
    (void)window; (void)low; (void)high; (void)flags;
    if (!pending) return 0;
    --pending; msg->message = quit_message ? WM_QUIT : 1; return 1;
}
static void translate(MSG *msg) { (void)msg; }
static void dispatch_message(MSG *msg) { (void)msg; ++dispatches; }
static DWORD wait_one(HANDLE h, DWORD timeout) {
    (void)h; assert(timeout == 0); return notified ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}
static DWORD wait_messages(DWORD n, HANDLE *h, int all, DWORD timeout, DWORD mask) {
    (void)n; (void)h; (void)all; (void)mask;
    ++waits; last_timeout = timeout == INFINITE ? -1 : (int)timeout;
    return wait_error ? WAIT_FAILED : WAIT_TIMEOUT;
}
#define PeekMessageW peek
#define TranslateMessage translate
#define DispatchMessageW dispatch_message
#define WaitForSingleObject wait_one
#define MsgWaitForMultipleObjects wait_messages
#include "../src/win32_wait.inc"

int main(void) {
    WaylandApp wl = {.repeat_timer_fd = -1};
    bool ready = true;
    assert(wayland_poll_once(NULL, -1, -1, &ready) == -1 && !ready);
    pending = 1;
    assert(wayland_poll_once(&wl, -1, -1, &ready) == 0);
    assert(dispatches == 1 && waits == 0 && cancels == 1 && !ready);
    assert(wayland_poll_once(&wl, -1, 250, &ready) == 0);
    assert(waits == 1 && last_timeout == 250);
    assert(wayland_poll_once(&wl, -1, -1, &ready) == 0);
    assert(waits == 2 && last_timeout == -1);
    assert(wayland_poll_once(&wl, 11, -1, &ready) == 1 && ready);
    pending = 1; dispatch_error = 1;
    assert(wayland_poll_once(&wl, -1, -1, &ready) == -1 && waits == 3);
    dispatch_error = 0; poll_error = EIO;
    assert(wayland_poll_once(&wl, -1, 250, NULL) == -1);
    poll_error = EINTR;
    assert(wayland_poll_once(&wl, -1, 250, NULL) == 0);

    pending = dispatches = cancels = waits = poll_error = 0;
    wl = (WaylandApp){.repeat_timer_fd = -1};
    assert(win32_poll_once(NULL, NULL, -1, &ready) == -1 && !ready);
    pending = 1;
    assert(win32_poll_once(&wl, NULL, -1, &ready) == 0);
    assert(dispatches == 1 && waits == 0 && !ready);
    assert(win32_poll_once(&wl, NULL, 250, &ready) == 0);
    assert(waits == 1 && last_timeout == 250);
    assert(win32_poll_once(&wl, NULL, -1, &ready) == 0);
    assert(waits == 2 && last_timeout == -1);
    pending = 1; notified = true;
    assert(win32_poll_once(&wl, &wl, -1, &ready) == 0 && ready && waits == 2);
    notified = false; pending = 1; quit_message = true;
    assert(win32_poll_once(&wl, NULL, -1, NULL) == 0 && wl.quit && waits == 2);
    wl.quit = false; wl.dirty = true;
    assert(win32_poll_once(&wl, NULL, -1, NULL) == 0 && waits == 2);
    wl.dirty = false; wait_error = true;
    assert(win32_poll_once(&wl, NULL, -1, NULL) == -1 && waits == 3);
    puts("Idle wait regressions passed (Wayland and Windows stubs)");
    return 0;
}
