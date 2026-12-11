/* Shared production implementation, also compiled by the offline wait regression. */
int wayland_poll_once(WaylandApp *wl, int extra_fd, int timeout_ms, bool *out_extra_ready) {
    if (out_extra_ready) *out_extra_ready = false;
    if (!wl) return -1;

    bool dispatched = false;
    while (wl_display_prepare_read(wl->display) != 0) {
        if (wl_display_dispatch_pending(wl->display) < 0) return -1;
        dispatched = true;
    }
    wl_display_flush(wl->display);
    if (dispatched) {
        /* Input callbacks may have started playback or downloads since the
         * caller chose its timeout. Recompute it before blocking. */
        wl_display_cancel_read(wl->display);
        return 0;
    }

    struct pollfd pfds[3];
    nfds_t nfds = 0;

    int wl_idx = (int)nfds;
    pfds[nfds++] = (struct pollfd){.fd = wl_display_get_fd(wl->display), .events = POLLIN};

    int timer_idx = -1;
    if (wl->repeat_timer_fd >= 0) {
        timer_idx = (int)nfds;
        pfds[nfds++] = (struct pollfd){.fd = wl->repeat_timer_fd, .events = POLLIN};
    }

    int extra_idx = -1;
    if (extra_fd >= 0) {
        extra_idx = (int)nfds;
        pfds[nfds++] = (struct pollfd){.fd = extra_fd, .events = POLLIN};
    }

    int ret = poll(pfds, nfds, timeout_ms);
    if (ret < 0) {
        wl_display_cancel_read(wl->display);
        if (errno == EINTR) return 0;
        return -1;
    }

    if (pfds[wl_idx].revents & POLLIN) {
        if (wl_display_read_events(wl->display) < 0) {
            return -1;
        }
        wl_display_dispatch_pending(wl->display);
    } else {
        wl_display_cancel_read(wl->display);
    }

    if (pfds[wl_idx].revents & (POLLERR | POLLHUP)) {
        return -1;
    }

    if (timer_idx >= 0 && (pfds[timer_idx].revents & POLLIN)) {
        uint64_t exp = 0;
        ssize_t r = read(wl->repeat_timer_fd, &exp, sizeof(exp));
        (void)r;
        if (wl->repeating) {
            dispatch_xkb_key(wl, wl->repeat_keycode, true);
        }
    }

    if (extra_idx >= 0 && (pfds[extra_idx].revents & POLLIN)) {
        if (out_extra_ready) *out_extra_ready = true;
    }

    return ret;
}
