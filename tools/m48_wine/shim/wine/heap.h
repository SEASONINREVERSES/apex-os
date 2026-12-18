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

#endif /* APEX_WINE_HEAP_H */
