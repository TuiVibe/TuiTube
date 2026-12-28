#ifndef TUITUBE_MPV_CPLUGIN_H
#define TUITUBE_MPV_CPLUGIN_H

#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#define TT_MPV_EXPORT __declspec(dllexport)
#define TT_MPV_SELECTANY __declspec(selectany)
#ifndef MPV_CPLUGIN_DYNAMIC_SYM
#define MPV_CPLUGIN_DYNAMIC_SYM
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define TT_MPV_EXPORT __attribute__((visibility("default")))
#define TT_MPV_SELECTANY
#else
#define TT_MPV_EXPORT
#define TT_MPV_SELECTANY
#endif

#if !defined(TT_MPV_FALLBACK) && defined(__has_include) && __has_include(<mpv/client.h>)
#include <mpv/client.h>
#else

#define MPV_MAKE_VERSION(major, minor) (((major) << 16) | (minor) | 0UL)

typedef struct mpv_handle mpv_handle;

typedef enum mpv_format {
    MPV_FORMAT_NONE       = 0,
    MPV_FORMAT_STRING     = 1,
    MPV_FORMAT_OSD_STRING = 2,
    MPV_FORMAT_FLAG       = 3,
    MPV_FORMAT_INT64      = 4,
    MPV_FORMAT_DOUBLE     = 5,
    MPV_FORMAT_NODE       = 6,
    MPV_FORMAT_NODE_ARRAY = 7,
    MPV_FORMAT_NODE_MAP   = 8,
    MPV_FORMAT_BYTE_ARRAY = 9
} mpv_format;

struct mpv_node_list;
struct mpv_byte_array;

typedef struct mpv_node {
    union {
        char *string;
        int flag;
        int64_t int64;
        double double_;
        struct mpv_node_list *list;
        struct mpv_byte_array *ba;
    } u;
    mpv_format format;
} mpv_node;

typedef struct mpv_node_list {
    int num;
    mpv_node *values;
    char **keys;
} mpv_node_list;

typedef struct mpv_byte_array {
    void *data;
    size_t size;
} mpv_byte_array;

typedef enum mpv_event_id {
    MPV_EVENT_NONE               = 0,
    MPV_EVENT_SHUTDOWN           = 1,
    MPV_EVENT_LOG_MESSAGE        = 2,
    MPV_EVENT_GET_PROPERTY_REPLY = 3,
    MPV_EVENT_SET_PROPERTY_REPLY = 4,
    MPV_EVENT_COMMAND_REPLY      = 5,
    MPV_EVENT_START_FILE         = 6,
    MPV_EVENT_END_FILE           = 7,
    MPV_EVENT_FILE_LOADED        = 8,
    MPV_EVENT_CLIENT_MESSAGE     = 16,
    MPV_EVENT_VIDEO_RECONFIG     = 17,
    MPV_EVENT_AUDIO_RECONFIG     = 18,
    MPV_EVENT_SEEK               = 20,
    MPV_EVENT_PLAYBACK_RESTART   = 21,
    MPV_EVENT_PROPERTY_CHANGE    = 22,
    MPV_EVENT_QUEUE_OVERFLOW     = 24,
    MPV_EVENT_HOOK               = 25
} mpv_event_id;

typedef struct mpv_event_start_file { int64_t playlist_entry_id; } mpv_event_start_file;
typedef enum mpv_end_file_reason {
    MPV_END_FILE_REASON_EOF = 0, MPV_END_FILE_REASON_STOP = 2, MPV_END_FILE_REASON_QUIT = 3,
    MPV_END_FILE_REASON_ERROR = 4, MPV_END_FILE_REASON_REDIRECT = 5
} mpv_end_file_reason;
typedef struct mpv_event_end_file {
    mpv_end_file_reason reason;
    int error;
    int64_t playlist_entry_id, playlist_insert_id;
    int playlist_insert_num_entries;
} mpv_event_end_file;
typedef struct mpv_event_log_message {
    const char *prefix, *level, *text;
    int log_level;
} mpv_event_log_message;

typedef struct mpv_event_property {
    const char *name;
    mpv_format format;
    void *data;
} mpv_event_property;

typedef struct mpv_event_client_message {
    int num_args;
    const char **args;
} mpv_event_client_message;

typedef struct mpv_event {
    mpv_event_id event_id;
    int error;
    uint64_t reply_userdata;
    void *data;
} mpv_event;

#ifdef MPV_CPLUGIN_DYNAMIC_SYM

typedef unsigned long (*tt_pfn_mpv_client_api_version)(void);
typedef int (*tt_pfn_mpv_request_log_messages)(mpv_handle *, const char *);
typedef const char *(*tt_pfn_mpv_error_string)(int error);
typedef void (*tt_pfn_mpv_free)(void *data);
typedef const char *(*tt_pfn_mpv_client_name)(mpv_handle *ctx);
typedef void (*tt_pfn_mpv_free_node_contents)(mpv_node *node);
typedef int (*tt_pfn_mpv_command)(mpv_handle *ctx, const char **args);
typedef int (*tt_pfn_mpv_command_node)(mpv_handle *ctx, mpv_node *args, mpv_node *result);
typedef int (*tt_pfn_mpv_command_ret)(mpv_handle *ctx, const char **args, mpv_node *result);
typedef int (*tt_pfn_mpv_set_property)(mpv_handle *ctx, const char *name, mpv_format format, void *data);
typedef int (*tt_pfn_mpv_set_property_string)(mpv_handle *ctx, const char *name, const char *data);
typedef int (*tt_pfn_mpv_get_property)(mpv_handle *ctx, const char *name, mpv_format format, void *data);
typedef char *(*tt_pfn_mpv_get_property_string)(mpv_handle *ctx, const char *name);
typedef int (*tt_pfn_mpv_observe_property)(mpv_handle *mpv, uint64_t registered_reply_userdata,
                                           const char *name, mpv_format format);
typedef int (*tt_pfn_mpv_unobserve_property)(mpv_handle *mpv, uint64_t registered_reply_userdata);
typedef mpv_event *(*tt_pfn_mpv_wait_event)(mpv_handle *ctx, double timeout);
typedef void (*tt_pfn_mpv_set_wakeup_callback)(mpv_handle *ctx, void (*cb)(void *d), void *d);

#define TT_MPV_DYNAMIC_FUNCTIONS(X) \
    X(mpv_client_api_version) \
    X(mpv_error_string) \
    X(mpv_free) \
    X(mpv_client_name) \
    X(mpv_free_node_contents) \
    X(mpv_command) \
    X(mpv_command_node) \
    X(mpv_command_ret) \
    X(mpv_set_property) \
    X(mpv_set_property_string) \
    X(mpv_get_property) \
    X(mpv_get_property_string) \
    X(mpv_observe_property) \
    X(mpv_unobserve_property) \
    X(mpv_wait_event) \
    X(mpv_set_wakeup_callback)

#define TT_MPV_DECLARE(name) TT_MPV_SELECTANY TT_MPV_EXPORT tt_pfn_##name pfn_##name = NULL;
TT_MPV_DYNAMIC_FUNCTIONS(TT_MPV_DECLARE)
TT_MPV_DECLARE(mpv_request_log_messages)
#undef TT_MPV_DECLARE

#define mpv_client_api_version  pfn_mpv_client_api_version
#define mpv_request_log_messages pfn_mpv_request_log_messages
#define mpv_error_string        pfn_mpv_error_string
#define mpv_free                pfn_mpv_free
#define mpv_client_name         pfn_mpv_client_name
#define mpv_free_node_contents  pfn_mpv_free_node_contents
#define mpv_command             pfn_mpv_command
#define mpv_command_node        pfn_mpv_command_node
#define mpv_command_ret         pfn_mpv_command_ret
#define mpv_set_property        pfn_mpv_set_property
#define mpv_set_property_string pfn_mpv_set_property_string
#define mpv_get_property        pfn_mpv_get_property
#define mpv_get_property_string pfn_mpv_get_property_string
#define mpv_observe_property    pfn_mpv_observe_property
#define mpv_unobserve_property  pfn_mpv_unobserve_property
#define mpv_wait_event          pfn_mpv_wait_event
#define mpv_set_wakeup_callback pfn_mpv_set_wakeup_callback

#else

extern unsigned long mpv_client_api_version(void);
extern int mpv_request_log_messages(mpv_handle *, const char *);
extern const char *mpv_error_string(int error);
extern void mpv_free(void *data);
extern const char *mpv_client_name(mpv_handle *ctx);
extern void mpv_free_node_contents(mpv_node *node);
extern int mpv_command(mpv_handle *ctx, const char **args);
extern int mpv_command_node(mpv_handle *ctx, mpv_node *args, mpv_node *result);
extern int mpv_command_ret(mpv_handle *ctx, const char **args, mpv_node *result);
extern int mpv_set_property(mpv_handle *ctx, const char *name, mpv_format format, void *data);
extern int mpv_set_property_string(mpv_handle *ctx, const char *name, const char *data);
extern int mpv_get_property(mpv_handle *ctx, const char *name, mpv_format format, void *data);
extern char *mpv_get_property_string(mpv_handle *ctx, const char *name);
extern int mpv_observe_property(mpv_handle *mpv, uint64_t registered_reply_userdata,
                                const char *name, mpv_format format);
extern int mpv_unobserve_property(mpv_handle *mpv, uint64_t registered_reply_userdata);
extern mpv_event *mpv_wait_event(mpv_handle *ctx, double timeout);
extern void mpv_set_wakeup_callback(mpv_handle *ctx, void (*cb)(void *d), void *d);

#endif

#endif

#if !defined(MPV_CPLUGIN_DYNAMIC_SYM) && (defined(__GNUC__) || defined(__clang__))
#pragma weak mpv_request_log_messages
#endif

TT_MPV_EXPORT int mpv_open_cplugin(mpv_handle *handle);

#endif
