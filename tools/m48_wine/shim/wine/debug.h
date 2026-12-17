/*
 * Apex OS M48 — Thin Apex-Wine Debug Channel Shim (MIT License)
 * Bridges Wine's WINE_DEFAULT_DEBUG_CHANNEL / TRACE / WARN / FIXME / ERR
 * without pulling in wineserver or Linux Unix-lib dependencies.
 */
#ifndef APEX_WINE_DEBUG_H
#define APEX_WINE_DEBUG_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#ifndef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(ch) \
    static const char *const __apex_wine_dbg_channel __attribute__((unused)) = #ch
#endif

#ifndef WINE_DECLARE_DEBUG_CHANNEL
#define WINE_DECLARE_DEBUG_CHANNEL(ch) \
    static const char *const __apex_wine_dbg_##ch __attribute__((unused)) = #ch
#endif

static inline const char *apex_wine_dbg_nop_a(const char *s) { return s ? s : "(null)"; }
static inline const char *apex_wine_dbg_nop_w(const void *s) { return s ? "(wstr)" : "(null)"; }
static inline const char *apex_wine_dbg_nop_wn(const void *s, int n) {
    (void)n;
    return s ? "(wstrn)" : "(null)";
}

#define debugstr_a(s)      apex_wine_dbg_nop_a(s)
#define debugstr_w(s)      apex_wine_dbg_nop_w(s)
#define debugstr_wn(s, n)  apex_wine_dbg_nop_wn(s, n)
#define debugstr_an(s, n)  apex_wine_dbg_nop_wn(s, n)

#define TRACE_ON(ch) (0)
#define TRACE(...) do { } while (0)
#define WARN(...)  do { } while (0)
#define FIXME(...) do { } while (0)
#define ERR(...)   do { } while (0)

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#endif

#ifndef DECLSPEC_HOTPATCH
#define DECLSPEC_HOTPATCH
#endif

#ifndef C_ASSERT
#define C_ASSERT(e) _Static_assert(e, #e)
#endif

#endif /* APEX_WINE_DEBUG_H */
