/*
 * Auberon-OS Milestone 12 — External MinGW-w64 PE32+ Dynamic Memory & DLL Target (EXTM12.EXE)
 * Exercises VirtualAlloc/VirtualProtect/VirtualFree, Process Heap, LoadLibraryA,
 * GetProcAddress, FreeLibrary, repeated loads, missing exports, and DllMain failure rollback.
 */
#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE       0xFFFFFFF5U
#define MEM_COMMIT              0x00001000U
#define MEM_RESERVE             0x00002000U
#define MEM_RELEASE             0x00008000U
#define PAGE_READONLY           0x02U
#define PAGE_READWRITE          0x04U
#define PAGE_EXECUTE_READ       0x20U
#define PAGE_EXECUTE_READWRITE  0x40U
#define HEAP_ZERO_MEMORY        0x00000008U

#define ERROR_INVALID_PARAMETER 87U
#define ERROR_MOD_NOT_FOUND     126U
#define ERROR_PROC_NOT_FOUND    127U
#define ERROR_DLL_INIT_FAILED   1114U

__declspec(dllimport) void    *__stdcall GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __stdcall WriteConsoleA(void *hConsoleOutput, const void *lpBuffer, uint32_t nChars, uint32_t *lpWritten, void *lpReserved);
__declspec(dllimport) uint32_t __stdcall GetLastError(void);
__declspec(dllimport) void     __stdcall SetLastError(uint32_t dwErrCode);
__declspec(dllimport) void     __stdcall ExitProcess(uint32_t uExitCode);

__declspec(dllimport) void    *__stdcall VirtualAlloc(void *lpAddress, size_t dwSize, uint32_t flAllocationType, uint32_t flProtect);
__declspec(dllimport) int32_t  __stdcall VirtualFree(void *lpAddress, size_t dwSize, uint32_t dwFreeType);
__declspec(dllimport) int32_t  __stdcall VirtualProtect(void *lpAddress, size_t dwSize, uint32_t flNewProtect, uint32_t *lpflOldProtect);

__declspec(dllimport) void    *__stdcall GetProcessHeap(void);
__declspec(dllimport) void    *__stdcall HeapCreate(uint32_t flOptions, size_t dwInitialSize, size_t dwMaximumSize);
__declspec(dllimport) int32_t  __stdcall HeapDestroy(void *hHeap);
__declspec(dllimport) void    *__stdcall HeapAlloc(void *hHeap, uint32_t dwFlags, size_t dwBytes);
__declspec(dllimport) void    *__stdcall HeapReAlloc(void *hHeap, uint32_t dwFlags, void *lpMem, size_t dwBytes);
__declspec(dllimport) int32_t  __stdcall HeapFree(void *hHeap, uint32_t dwFlags, void *lpMem);

__declspec(dllimport) void    *__stdcall LoadLibraryA(const char *lpLibFileName);
__declspec(dllimport) void    *__stdcall GetProcAddress(void *hModule, const char *lpProcName);
__declspec(dllimport) int32_t  __stdcall FreeLibrary(void *hLibModule);

typedef uint32_t (__stdcall *STUB_FN)(void);
typedef uint32_t (__stdcall *EXTMOD_ATTACH_FN)(void);
typedef uint32_t (__stdcall *EXTMOD_COMPUTE_FN)(uint32_t, uint32_t);

static void print_str(void *hout, const char *s) {
    uint32_t len = 0U;
    while (s[len]) len++;
    uint32_t written = 0U;
    WriteConsoleA(hout, s, len, &written, NULL);
}

static void fail_exit(void *hout, const char *msg, uint32_t code) {
    print_str(hout, "[EXTM12] FAIL: ");
    print_str(hout, msg);
    print_str(hout, "\n");
    ExitProcess(code);
}

void mainCRTStartup(void) {
    void *hout = GetStdHandle(STD_OUTPUT_HANDLE);

    /* 1. VirtualAlloc: RWX must be rejected (strict W^X) */
    if (VirtualAlloc(NULL, 4096U, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE) != NULL ||
        GetLastError() != ERROR_INVALID_PARAMETER) {
        fail_exit(hout, "RWX VirtualAlloc was not rejected", 1U);
    }

    /* 2. VirtualAlloc RW + zero-init check + VirtualProtect RW->RO->RW->RX + execute */
    uint8_t *buf = (uint8_t *)VirtualAlloc(NULL, 8192U, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) fail_exit(hout, "VirtualAlloc RW failed", 2U);
    for (uint32_t i = 0; i < 64U; ++i) {
        if (buf[i] != 0U) fail_exit(hout, "VirtualAlloc memory not zeroed", 3U);
    }

    /* Write tiny x64 stub: mov eax, 0x42; ret */
    buf[0] = 0xB8U; buf[1] = 0x42U; buf[2] = 0x00U; buf[3] = 0x00U; buf[4] = 0x00U; buf[5] = 0xC3U;

    uint32_t old_prot = 0U;
    if (VirtualProtect(buf, 4096U, PAGE_EXECUTE_READWRITE, &old_prot) != 0) {
        fail_exit(hout, "RWX VirtualProtect was not rejected", 4U);
    }
    if (!VirtualProtect(buf, 4096U, PAGE_READONLY, &old_prot) || old_prot != PAGE_READWRITE) {
        fail_exit(hout, "VirtualProtect RW->RO failed", 5U);
    }
    if (!VirtualProtect(buf, 4096U, PAGE_EXECUTE_READ, &old_prot) || old_prot != PAGE_READONLY) {
        fail_exit(hout, "VirtualProtect RO->RX failed", 6U);
    }
    STUB_FN fn = (STUB_FN)(void *)buf;
    if (fn() != 0x42U) {
        fail_exit(hout, "RX stub returned wrong value", 7U);
    }
    if (!VirtualFree(buf, 0U, MEM_RELEASE)) {
        fail_exit(hout, "VirtualFree failed", 8U);
    }
    if (VirtualFree(buf, 0U, MEM_RELEASE) != 0) {
        fail_exit(hout, "Double VirtualFree was not rejected", 9U);
    }

    /* 3. Process Heap + Private Heap */
    void *pheap = GetProcessHeap();
    if (!pheap) fail_exit(hout, "GetProcessHeap failed", 10U);
    uint8_t *p1 = (uint8_t *)HeapAlloc(pheap, HEAP_ZERO_MEMORY, 128U);
    if (!p1 || p1[0] != 0U || p1[127] != 0U) fail_exit(hout, "HeapAlloc failed", 11U);
    for (uint32_t i = 0; i < 128U; ++i) p1[i] = (uint8_t)(i ^ 0x5AU);
    uint8_t *p2 = (uint8_t *)HeapReAlloc(pheap, HEAP_ZERO_MEMORY, p1, 512U);
    if (!p2 || p2[0] != 0x5AU || p2[127] != (uint8_t)(127U ^ 0x5AU) || p2[511] != 0U) {
        fail_exit(hout, "HeapReAlloc failed", 12U);
    }
    if (!HeapFree(pheap, 0U, p2)) fail_exit(hout, "HeapFree failed", 13U);

    void *priv_heap = HeapCreate(0U, 65536U, 65536U);
    if (!priv_heap) fail_exit(hout, "HeapCreate failed", 14U);
    void *p3 = HeapAlloc(priv_heap, HEAP_ZERO_MEMORY, 256U);
    if (!p3 || !HeapFree(priv_heap, 0U, p3) || !HeapDestroy(priv_heap)) {
        fail_exit(hout, "Private Heap lifecycle failed", 15U);
    }

    /* 4. Runtime DLL loading: LoadLibraryA + DllMain(DLL_PROCESS_ATTACH) + GetProcAddress */
    void *hmod = LoadLibraryA("EXTMOD.DLL");
    if (!hmod) fail_exit(hout, "LoadLibraryA(EXTMOD.DLL) failed", 16U);

    EXTMOD_ATTACH_FN get_cnt = (EXTMOD_ATTACH_FN)GetProcAddress(hmod, "ExtModGetAttachCount");
    EXTMOD_COMPUTE_FN compute = (EXTMOD_COMPUTE_FN)GetProcAddress(hmod, "ExtModCompute");
    if (!get_cnt || !compute) fail_exit(hout, "GetProcAddress on EXTMOD.DLL failed", 17U);
    if (get_cnt() != 1U) fail_exit(hout, "DllMain attach count != 1", 18U);
    if (compute(10U, 5U) != ((10U * 31U) ^ (5U + 0x1337U))) {
        fail_exit(hout, "ExtModCompute returned wrong value", 19U);
    }

    /* 5. Repeated LoadLibraryA increments refcount without re-running DllMain */
    void *hmod2 = LoadLibraryA("EXTMOD.DLL");
    if (hmod2 != hmod || get_cnt() != 1U) {
        fail_exit(hout, "Repeated LoadLibraryA refcount/DllMain check failed", 20U);
    }

    /* 6. Error cases: missing export, missing DLL, and failing DllMain rollback */
    if (GetProcAddress(hmod, "DoesNotExistExport") != NULL || GetLastError() != ERROR_PROC_NOT_FOUND) {
        fail_exit(hout, "Missing export error check failed", 21U);
    }
    if (LoadLibraryA("NO_SUCH.DLL") != NULL || GetLastError() != ERROR_MOD_NOT_FOUND) {
        fail_exit(hout, "Missing DLL error check failed", 22U);
    }
    if (LoadLibraryA("EXTFAIL.DLL") != NULL || GetLastError() != ERROR_DLL_INIT_FAILED) {
        fail_exit(hout, "Failing DllMain rollback check failed", 23U);
    }
    if (GetProcAddress((void *)0x192000000ULL, "ExtFailDummy") != NULL) {
        fail_exit(hout, "Stale EXTFAIL.DLL remained registered after DllMain failure", 28U);
    }

    /* 7. FreeLibrary refcount 2 -> 1 (still usable) -> 0 (unloaded) */
    if (!FreeLibrary(hmod2)) fail_exit(hout, "First FreeLibrary failed", 24U);
    if (compute(3U, 7U) != ((3U * 31U) ^ (7U + 0x1337U))) {
        fail_exit(hout, "Module unloaded prematurely while refcount == 1", 25U);
    }
    if (!FreeLibrary(hmod)) fail_exit(hout, "Final FreeLibrary failed", 26U);
    if (FreeLibrary(hmod) != 0) fail_exit(hout, "Double FreeLibrary was not rejected", 27U);

    print_str(hout, "[EXTM12] External MinGW-w64 Milestone 12 dynamic memory & DLL loading PASS\n");
    ExitProcess(0U);
}
