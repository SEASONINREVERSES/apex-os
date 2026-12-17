/*
 * Apex OS M48 — Thin Apex-Wine Heap Helper Shim (MIT License)
 * Maps Wine's heap_alloc / heap_realloc / heap_free / heap_strdupAtoW
 * directly onto Apex's locked KERNEL32.DLL process heap exports.
 */
#ifndef APEX_WINE_HEAP_H
#define APEX_WINE_HEAP_H

#include <windows.h>

static inline void *heap_alloc(SIZE_T len)
{
    return HeapAlloc(GetProcessHeap(), 0, len);
}

static inline void *heap_alloc_zero(SIZE_T len)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, len);
}

static inline void *heap_realloc(void *mem, SIZE_T len)
{
    if (!mem) return HeapAlloc(GetProcessHeap(), 0, len);
    return HeapReAlloc(GetProcessHeap(), 0, mem, len);
}

static inline BOOL heap_free(void *mem)
{
    if (!mem) return TRUE;
    return HeapFree(GetProcessHeap(), 0, mem);
}

static inline WCHAR *heap_strdupAtoW(const char *str)
{
    int len;
    WCHAR *ret;
    if (!str) return NULL;
    len = MultiByteToWideChar(CP_ACP, 0, str, -1, NULL, 0);
    if (len <= 0) return NULL;
    ret = (WCHAR *)heap_alloc((SIZE_T)len * sizeof(WCHAR));
    if (ret) MultiByteToWideChar(CP_ACP, 0, str, -1, ret, len);
    return ret;
}

#endif /* APEX_WINE_HEAP_H */
