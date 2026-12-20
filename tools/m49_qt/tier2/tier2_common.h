/*
 * Apex OS M49 — Shared Freestanding Win64 Header for Tier 2 PE64 OS DLLs
 *
 * Original MIT-licensed implementation for Apex OS.
 * Links strictly against Apex's locked KERNEL32.DLL / MSVCRT.DLL contracts.
 * Unavailable optional OS/hardware services return documented Win32 / HRESULT
 * failure codes (zero fake-success stubs).
 */
#ifndef APEX_M49_TIER2_COMMON_H
#define APEX_M49_TIER2_COMMON_H

#include <stdint.h>
#include <stddef.h>

typedef int32_t   BOOL;
typedef uint8_t   BYTE;
typedef uint16_t  WORD;
typedef uint32_t  DWORD;
typedef int32_t   LONG;
typedef uint32_t  ULONG;
typedef int64_t   LONGLONG;
typedef uint64_t  ULONGLONG;
typedef uint16_t  WCHAR;
typedef char      CHAR;
typedef void     *HANDLE;
typedef void     *HINSTANCE;
typedef void     *HMODULE;
typedef void     *HWND;
typedef void     *HDC;
typedef void     *HKEY;
typedef void     *HIMC;
typedef void     *HTHEME;
typedef void     *HGLOBAL;
typedef int32_t   HRESULT;
typedef uint32_t  UINT;
typedef int32_t   INT;
typedef uintptr_t WPARAM;
typedef intptr_t  LPARAM;
typedef intptr_t  LRESULT;
typedef WCHAR    *LPWSTR;
typedef const WCHAR *LPCWSTR;
typedef CHAR     *LPSTR;
typedef const CHAR *LPCSTR;
typedef void     *LPVOID;
typedef const void *LPCVOID;
typedef DWORD    *LPDWORD;
typedef BOOL     *LPBOOL;

#ifndef TRUE
#define TRUE  1
#define FALSE 0
#endif

#ifndef NULL
#define NULL ((void *)0)
#endif

/* Standard Win32 error codes */
#define ERROR_SUCCESS           0UL
#define ERROR_FILE_NOT_FOUND    2UL
#define ERROR_ACCESS_DENIED     5UL
#define ERROR_INVALID_HANDLE    6UL
#define ERROR_NOT_ENOUGH_MEMORY 8UL
#define ERROR_NOT_SUPPORTED     50UL
#define ERROR_INVALID_PARAMETER 87UL
#define ERROR_INSUFFICIENT_BUFFER 122UL
#define ERROR_CALL_NOT_IMPLEMENTED 120UL
#define ERROR_NO_MORE_ITEMS     259UL
#define ERROR_NOT_CONNECTED     2250UL

/* Standard HRESULT codes */
#define S_OK                     ((HRESULT)0x00000000L)
#define S_FALSE                  ((HRESULT)0x00000001L)
#define E_NOTIMPL                ((HRESULT)0x80004001L)
#define E_OUTOFMEMORY            ((HRESULT)0x8007000EL)
#define E_INVALIDARG             ((HRESULT)0x80070057L)
#define E_HANDLE                 ((HRESULT)0x80070006L)
#define E_FAIL                   ((HRESULT)0x80004005L)
#define REGDB_E_CLASSNOTREG      ((HRESULT)0x80040154L)
#define DWM_E_COMPOSITIONDISABLED ((HRESULT)0x80263001L)
#define DXGI_ERROR_UNSUPPORTED   ((HRESULT)0x887A0004L)

#define LMEM_FIXED 0x0000U
#define LMEM_ZEROINIT 0x0040U
#define HEAP_ZERO_MEMORY 0x00000008UL

typedef struct {
    DWORD Data1;
    WORD  Data2;
    WORD  Data3;
    BYTE  Data4[8];
} APEX_GUID;

#ifdef __MINGW32__
#define APEX_WINAPI __stdcall
#define APEX_DLLIMPORT __declspec(dllimport)
#define APEX_DLLEXPORT __declspec(dllexport)
#else
#define APEX_WINAPI
#define APEX_DLLIMPORT
#define APEX_DLLEXPORT
#endif

/* Locked KERNEL32.DLL imports */
APEX_DLLIMPORT HANDLE APEX_WINAPI GetProcessHeap(void);
APEX_DLLIMPORT LPVOID APEX_WINAPI HeapAlloc(HANDLE hHeap, DWORD dwFlags, size_t dwBytes);
APEX_DLLIMPORT BOOL   APEX_WINAPI HeapFree(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem);
APEX_DLLIMPORT LPVOID APEX_WINAPI LocalAlloc(UINT uFlags, size_t uBytes);
APEX_DLLIMPORT LPVOID APEX_WINAPI LocalFree(LPVOID hMem);
APEX_DLLIMPORT void   APEX_WINAPI SetLastError(DWORD dwErrCode);
APEX_DLLIMPORT BOOL   APEX_WINAPI QueryPerformanceCounter(LONGLONG *lpPerformanceCount);
APEX_DLLIMPORT DWORD  APEX_WINAPI GetCurrentProcessId(void);
APEX_DLLIMPORT DWORD  APEX_WINAPI GetCurrentThreadId(void);
APEX_DLLIMPORT void   APEX_WINAPI OutputDebugStringA(LPCSTR lpOutputString);

static inline void apex_t2_stub_hit(LPCSTR dll, LPCSTR func) {
    char buf[160];
    size_t i = 0;
    const char *p = "[STUB_HIT] ";
    while (*p && i + 1 < sizeof(buf)) buf[i++] = *p++;
    if (dll)  { while (*dll  && i + 1 < sizeof(buf)) buf[i++] = *dll++; }
    if (i + 1 < sizeof(buf)) buf[i++] = '!';
    if (func) { while (*func && i + 1 < sizeof(buf)) buf[i++] = *func++; }
    if (i + 1 < sizeof(buf)) buf[i++] = '\n';
    buf[i] = '\0';
    OutputDebugStringA(buf);
}

static inline uint64_t apex_t2_prng_next(uint64_t *state) {
    uint64_t x = *state;
    if (x == 0) {
        LONGLONG qpc = 0;
        QueryPerformanceCounter(&qpc);
        x = (uint64_t)qpc ^ ((uint64_t)GetCurrentProcessId() << 32) ^
            ((uint64_t)GetCurrentThreadId() * 0x9E3779B97F4A7C15ULL) ^ 0xA5A55A5AF00D1234ULL;
        if (x == 0) x = 0x9E3779B97F4A7C15ULL;
    }
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1DULL;
}

#define APEX_TIER2_DLLMAIN() \
    BOOL APEX_WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved); \
    static void * volatile _apex_reloc_anchor = (void *)(uintptr_t)&DllMain; \
    BOOL APEX_WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) { \
        (void)hinst; (void)reserved; \
        if (reason == 0x7FFFFFFFUL) return (BOOL)(uintptr_t)_apex_reloc_anchor; \
        return TRUE; \
    }

#endif /* APEX_M49_TIER2_COMMON_H */
