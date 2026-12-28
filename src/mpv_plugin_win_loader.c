#include <windows.h>
#include <wchar.h>

/* Use the small forwarding table even when the SDK headers are installed. */
#define TT_MPV_FALLBACK
#include "mpv_cplugin.h"

typedef int (*PluginEntry)(mpv_handle *);
static const int loader_anchor = 0;

TT_MPV_EXPORT int mpv_open_cplugin(mpv_handle *mpv) {
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)(const void *)&loader_anchor, &self)) {
        return -1;
    }

    wchar_t path[4096];
    DWORD len = GetModuleFileNameW(self, path, ARRAYSIZE(path));
    if (len == 0 || len >= ARRAYSIZE(path)) return -1;
    wchar_t *leaf = wcsrchr(path, L'\\');
    if (!leaf) return -1;
    const wchar_t payload_name[] = L"tuitube-plugin.dll";
    if (ARRAYSIZE(path) - (size_t)(leaf + 1 - path) < ARRAYSIZE(payload_name)) return -1;
    wmemcpy(leaf + 1, payload_name, ARRAYSIZE(payload_name));

    // mpv uses LoadLibraryW on main.dll. Resolve the payload's imports beside it
    // without changing how the host process searches for other DLLs.
    HMODULE payload = LoadLibraryExW(path, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                                                LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!payload) return -1;
    PluginEntry entry = (PluginEntry)(uintptr_t)GetProcAddress(payload, "mpv_open_cplugin");
    if (!entry) {
        FreeLibrary(payload);
        return -1;
    }

#define TT_MPV_FORWARD(name) do {                                               \
        tt_pfn_##name *slot = (tt_pfn_##name *)(uintptr_t)                       \
            GetProcAddress(payload, "pfn_" #name);                              \
        if (!slot) {                                                            \
            FreeLibrary(payload);                                               \
            return -1;                                                          \
        }                                                                       \
        *slot = pfn_##name;                                                      \
    } while (0);
    TT_MPV_DYNAMIC_FUNCTIONS(TT_MPV_FORWARD)
#undef TT_MPV_FORWARD
    tt_pfn_mpv_request_log_messages *logs = (tt_pfn_mpv_request_log_messages *)(uintptr_t)
        GetProcAddress(payload, "pfn_mpv_request_log_messages");
    if (logs) *logs = pfn_mpv_request_log_messages;

    // Keep the payload loaded for the host's lifetime, like mpv does for scripts.
    return entry(mpv);
}
