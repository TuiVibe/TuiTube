/* Shared production implementation, also compiled by the offline wait regression. */
int win32_poll_once(WaylandApp *wl, void *extra_event, int timeout_ms, bool *out_extra_ready) {
    if (out_extra_ready) *out_extra_ready = false;
    if (!wl) return -1;

    MSG msg;
    bool dispatched = false;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        dispatched = true;
        if (msg.message == WM_QUIT) {
            wl->quit = true;
        } else {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (extra_event && WaitForSingleObject((HANDLE)extra_event, 0) == WAIT_OBJECT_0) {
        if (out_extra_ready) *out_extra_ready = true;
        return 0;
    }

    /* Message callbacks can change the caller's playback/download activity. */
    if (dispatched || wl->quit || wl->dirty) {
        return 0;
    }

    HANDLE handles[1];
    DWORD count = 0;
    if (extra_event) {
        handles[0] = (HANDLE)extra_event;
        count = 1;
    }
    DWORD wait_ms = (timeout_ms < 0) ? INFINITE : (DWORD)timeout_ms;
    DWORD res = MsgWaitForMultipleObjects(count, count ? handles : NULL,
                                          FALSE, wait_ms, QS_ALLINPUT);
    if (res == WAIT_FAILED) {
        return -1;
    }

    if (extra_event && (res == WAIT_OBJECT_0 ||
                        WaitForSingleObject((HANDLE)extra_event, 0) == WAIT_OBJECT_0)) {
        if (out_extra_ready) *out_extra_ready = true;
    }

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            wl->quit = true;
        } else {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return 0;
}
