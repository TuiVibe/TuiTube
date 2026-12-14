#ifndef TUITUBE_DIAGNOSTICS_H
#define TUITUBE_DIAGNOSTICS_H

#ifdef TT_DIAGNOSTICS
#include "http.h"
#include <stdio.h>

/* Worker context follows a synchronous job through InnerTube and libcurl. */
void diagnostics_set_context(HttpJobType type, uint64_t generation);
void diagnostics_clear_context(void);
void diagnostics_job(const char *severity, const char *event, HttpJobType type,
                     uint64_t generation, const char *reason);
#if defined(__MINGW_PRINTF_FORMAT)
/* Match MinGW's vsnprintf dialect so UCRT size_t formats are checked correctly. */
__attribute__((format(__MINGW_PRINTF_FORMAT, 4, 5)))
#elif defined(__GNUC__)
__attribute__((format(printf, 4, 5)))
#endif
void diagnostics_log(const char *severity, const char *module, const char *event,
                    const char *format, ...);
#define TT_DIAG(...) diagnostics_log(__VA_ARGS__)
#define TT_DIAG_JOB(...) diagnostics_job(__VA_ARGS__)
#define TT_DIAG_CONTEXT(...) diagnostics_set_context(__VA_ARGS__)
#define TT_DIAG_CONTEXT_CLEAR() diagnostics_clear_context()
#else
#define TT_DIAG(...) ((void)0)
#define TT_DIAG_JOB(...) ((void)0)
#define TT_DIAG_CONTEXT(...) ((void)0)
#define TT_DIAG_CONTEXT_CLEAR() ((void)0)
#endif

#endif
