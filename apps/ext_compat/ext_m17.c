#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE       ((uint32_t)-11)
#define MEM_COMMIT              0x00001000U
#define MEM_RESERVE             0x00002000U
#define MEM_RELEASE             0x00008000U
#define PAGE_READWRITE          0x04U
#define HEAP_ZERO_MEMORY        0x00000008U
#define INFINITE                0xFFFFFFFFU
#define ERROR_INVALID_HANDLE    6U
#define ERROR_DLL_INIT_FAILED   1114U
#define M17_RV_VA               0x0000000068000000ULL

typedef struct _CRIT_SEC_BUF {
    uint8_t opaque[40];
} CRIT_SEC_BUF;

__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const void *buf, uint32_t n, uint32_t *w, void *res);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetLastError(void);
__declspec(dllimport) void     __attribute__((ms_abi)) ExitProcess(uint32_t code);
__declspec(dllimport) void *   __attribute__((ms_abi)) VirtualAlloc(void *addr, size_t sz, uint32_t type, uint32_t prot);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) VirtualFree(void *addr, size_t sz, uint32_t type);
__declspec(dllimport) void *   __attribute__((ms_abi)) GetProcessHeap(void);
__declspec(dllimport) void *   __attribute__((ms_abi)) HeapAlloc(void *h, uint32_t flags, size_t sz);
__declspec(dllimport) void *   __attribute__((ms_abi)) HeapReAlloc(void *h, uint32_t flags, void *mem, size_t sz);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) HeapFree(void *h, uint32_t flags, void *mem);
__declspec(dllimport) void *   __attribute__((ms_abi)) LoadLibraryA(const char *name);
__declspec(dllimport) void *   __attribute__((ms_abi)) GetProcAddress(void *hmod, const char *name);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) FreeLibrary(void *hmod);
__declspec(dllimport) void     __attribute__((ms_abi)) InitializeCriticalSection(void *cs);
__declspec(dllimport) void     __attribute__((ms_abi)) EnterCriticalSection(void *cs);
__declspec(dllimport) void     __attribute__((ms_abi)) LeaveCriticalSection(void *cs);
__declspec(dllimport) void     __attribute__((ms_abi)) DeleteCriticalSection(void *cs);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateThread(void *attr, size_t stack, void *fn, void *param, uint32_t flags, uint32_t *tid);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) WaitForSingleObject(void *h, uint32_t ms);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CloseHandle(void *h);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetCurrentThreadId(void);

typedef uint32_t (__attribute__((ms_abi)) *FN_GET_ATTACH)(void);
typedef uint32_t (__attribute__((ms_abi)) *FN_EXT_COMPUTE)(uint32_t a, uint32_t b);

typedef struct _M17_RENDEZVOUS {
    volatile uint32_t arm_attach_barrier;
    volatile uint32_t a_in_attach;
    volatile uint32_t b_entering_load;
    volatile uint32_t a_attach_count;
    volatile uint32_t arm_detach_barrier;
    volatile uint32_t a_in_detach;
    volatile uint32_t b_probed_unloading;
    volatile uint32_t a_detach_count;
    volatile uint32_t fail_in_attach;
    volatile uint32_t mod_loaded;
    volatile uint32_t fail_returned;
    volatile uint32_t pad;
    volatile uint64_t unload_hmod;
} M17_RENDEZVOUS;

static void write_str(const char *s) {
    void *h = GetStdHandle(STD_OUTPUT_HANDLE);
    uint32_t len = 0;
    while (s[len]) len++;
    uint32_t w = 0;
    WriteConsoleA(h, s, len, &w, NULL);
}

static void write_hex(uint64_t v) {
    static const char hx[] = "0123456789ABCDEF";
    char buf[19];
    buf[0] = '0'; buf[1] = 'x';
    for (int i = 0; i < 16; ++i) {
        buf[2 + i] = hx[(v >> ((15 - i) * 4)) & 0xFULL];
    }
    buf[18] = '\0';
    write_str(buf);
}

/* ===== Sub-test 1: Preemptive two-thread heap stress (distinct + shared) ===== */
#define MAX_TRACKED 16U
typedef struct _LIVE_ALLOC {
    uintptr_t Ptr;
    size_t    Size;
} LIVE_ALLOC;

static CRIT_SEC_BUF      g_HeapCs;
static LIVE_ALLOC        g_Live[MAX_TRACKED];
static void * volatile   g_SharedBuf   = NULL;
static volatile uint32_t g_SharedReady = 0U;
static volatile uint32_t g_SharedDone  = 0U;
static volatile uint32_t g_HeapErr     = 0U;
static volatile uint32_t g_Worker1Tid  = 0U;

static int track_register_and_check(uintptr_t ptr, size_t sz) {
    int ok = 1;
    EnterCriticalSection(&g_HeapCs);
    uint32_t free_idx = MAX_TRACKED;
    for (uint32_t i = 0; i < MAX_TRACKED; ++i) {
        if (g_Live[i].Ptr != 0) {
            uintptr_t a0 = g_Live[i].Ptr, a1 = a0 + g_Live[i].Size;
            uintptr_t b0 = ptr,           b1 = b0 + sz;
            if (!(b1 <= a0 || a1 <= b0)) ok = 0;
        } else if (free_idx == MAX_TRACKED) {
            free_idx = i;
        }
    }
    if (ok && free_idx < MAX_TRACKED) {
        g_Live[free_idx].Ptr  = ptr;
        g_Live[free_idx].Size = sz;
    } else {
        ok = 0;
    }
    LeaveCriticalSection(&g_HeapCs);
    return ok;
}

static void track_unregister(uintptr_t ptr) {
    EnterCriticalSection(&g_HeapCs);
    for (uint32_t i = 0; i < MAX_TRACKED; ++i) {
        if (g_Live[i].Ptr == ptr) {
            g_Live[i].Ptr  = 0;
            g_Live[i].Size = 0;
            break;
        }
    }
    LeaveCriticalSection(&g_HeapCs);
}

static void heap_stress_loop(uint8_t tag) {
    void *heap = GetProcessHeap();
    if (!heap) { g_HeapErr = 1U; return; }
    for (uint32_t iter = 0; iter < 64U; ++iter) {
        size_t sz1 = 32U + ((iter * 19U) % 240U);
        uint8_t *p = (uint8_t *)HeapAlloc(heap, HEAP_ZERO_MEMORY, sz1);
        if (!p || !track_register_and_check((uintptr_t)p, sz1)) {
            g_HeapErr = 2U; return;
        }
        uint8_t pat = (uint8_t)(tag ^ (iter & 0xFFU));
        for (size_t k = 0; k < sz1; ++k) p[k] = (uint8_t)(pat + (uint8_t)k);

        /* Compute burst so PIT IRQ0 preempts while holding live blocks */
        for (volatile uint32_t s = 0; s < 4000U; ++s) {}

        for (size_t k = 0; k < sz1; ++k) {
            if (p[k] != (uint8_t)(pat + (uint8_t)k)) { g_HeapErr = 3U; return; }
        }

        size_t sz2 = sz1 + 64U;
        track_unregister((uintptr_t)p);
        uint8_t *q = (uint8_t *)HeapReAlloc(heap, HEAP_ZERO_MEMORY, p, sz2);
        if (!q || !track_register_and_check((uintptr_t)q, sz2)) {
            g_HeapErr = 4U; return;
        }
        for (size_t k = 0; k < sz1; ++k) {
            if (q[k] != (uint8_t)(pat + (uint8_t)k)) { g_HeapErr = 5U; return; }
        }
        track_unregister((uintptr_t)q);
        if (!HeapFree(heap, 0U, q)) { g_HeapErr = 6U; return; }
    }
}

static uint32_t __attribute__((ms_abi)) heap_worker_fn(void *param) {
    (void)param;
    g_Worker1Tid = GetCurrentThreadId();
    heap_stress_loop(0xA5U);

    /* Controlled shared workload: consume buffers produced by main thread */
    void *heap = GetProcessHeap();
    for (uint32_t r = 0; r < 16U; ++r) {
        while (g_SharedReady == 0U) { __asm__ __volatile__ ("pause" ::: "memory"); }
        uint8_t *buf = (uint8_t *)g_SharedBuf;
        for (uint32_t k = 0; k < 64U; ++k) {
            if (buf[k] != (uint8_t)(0x30U + r + k)) g_HeapErr = 7U;
        }
        uint8_t *grown = (uint8_t *)HeapReAlloc(heap, 0U, buf, 128U);
        if (!grown) { g_HeapErr = 8U; }
        else {
            for (uint32_t k = 0; k < 64U; ++k) {
                if (grown[k] != (uint8_t)(0x30U + r + k)) g_HeapErr = 9U;
            }
            if (!HeapFree(heap, 0U, grown)) g_HeapErr = 10U;
        }
        g_SharedBuf   = NULL;
        g_SharedReady = 0U;
        g_SharedDone  = r + 1U;
    }
    return 0U;
}

/* ===== Sub-test 2: Coordinated same-DLL concurrent LoadLibraryA ===== */
static void * volatile g_SameDllHmodB = NULL;
static uint32_t __attribute__((ms_abi)) same_dll_worker_fn(void *param) {
    volatile M17_RENDEZVOUS *rv = (volatile M17_RENDEZVOUS *)param;
    while (rv->a_in_attach == 0U) { __asm__ __volatile__ ("pause" ::: "memory"); }
    rv->b_entering_load = 1U;
    g_SameDllHmodB = LoadLibraryA("EXTM17A.DLL");
    return 0U;
}

/* ===== Sub-test 3: Interleaved DllMain failure vs unrelated successful load ===== */
static volatile uint32_t g_InterleaveOk = 0U;
static uint32_t __attribute__((ms_abi)) interleave_worker_fn(void *param) {
    volatile M17_RENDEZVOUS *rv = (volatile M17_RENDEZVOUS *)param;
    while (rv->fail_in_attach == 0U) { __asm__ __volatile__ ("pause" ::: "memory"); }
    void *hMod = LoadLibraryA("EXTMOD.DLL");
    if (!hMod) { rv->mod_loaded = 1U; return 1U; }
    FN_EXT_COMPUTE comp_fn = (FN_EXT_COMPUTE)GetProcAddress(hMod, "ExtModCompute");
    int32_t ok1 = (comp_fn != NULL && comp_fn(20U, 22U) == ((20U * 31U) ^ (22U + 0x1337U)));
    rv->mod_loaded = 1U;
    while (rv->fail_returned == 0U) { __asm__ __volatile__ ("pause" ::: "memory"); }
    /* After EXTM17F.DLL rolled back, EXTMOD.DLL must still be loaded and callable */
    FN_EXT_COMPUTE comp_fn2 = (FN_EXT_COMPUTE)GetProcAddress(hMod, "ExtModCompute");
    int32_t ok2 = (comp_fn2 != NULL && comp_fn2(100U, 23U) == ((100U * 31U) ^ (23U + 0x1337U)));
    int32_t ok3 = FreeLibrary(hMod);
    if (ok1 && ok2 && ok3) g_InterleaveOk = 1U;
    return 0U;
}

/* ===== Sub-test 4: Coordinated Unload-versus-Lookup ===== */
static volatile uint32_t g_UnloadLookupOk = 0U;
static uint32_t __attribute__((ms_abi)) unload_probe_worker_fn(void *param) {
    volatile M17_RENDEZVOUS *rv = (volatile M17_RENDEZVOUS *)param;
    while (rv->a_in_detach == 0U) { __asm__ __volatile__ ("pause" ::: "memory"); }
    void *hMod = (void *)(uintptr_t)rv->unload_hmod;
    void *p = GetProcAddress(hMod, "ExtM17GetAttachCount");
    uint32_t err1 = GetLastError();
    int32_t fl2 = FreeLibrary(hMod);
    uint32_t err2 = GetLastError();
    if (p == NULL && err1 == ERROR_INVALID_HANDLE && fl2 == 0 && err2 == ERROR_INVALID_HANDLE) {
        g_UnloadLookupOk = 1U;
    }
    rv->b_probed_unloading = 1U;
    return 0U;
}

void mainCRTStartup(void) {
    volatile M17_RENDEZVOUS *rv = (volatile M17_RENDEZVOUS *)VirtualAlloc(
        (void *)(uintptr_t)M17_RV_VA, 4096U, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!rv || (uintptr_t)rv != M17_RV_VA) {
        write_str("[EXTM17] FAIL: VirtualAlloc rendezvous page\n");
        ExitProcess(1U);
    }

    /* 1. Preemptive Heap Test */
    InitializeCriticalSection(&g_HeapCs);
    for (uint32_t i = 0; i < MAX_TRACKED; ++i) { g_Live[i].Ptr = 0; g_Live[i].Size = 0; }
    uint32_t main_tid = GetCurrentThreadId();
    uint32_t w1_tid = 0U;
    void *t1 = CreateThread(NULL, 0, (void *)heap_worker_fn, NULL, 0, &w1_tid);
    if (!t1) { write_str("[EXTM17] FAIL: CreateThread(heap)\n"); ExitProcess(2U); }
    heap_stress_loop(0x5AU);
    void *heap = GetProcessHeap();
    for (uint32_t r = 0; r < 16U; ++r) {
        uint8_t *buf = (uint8_t *)HeapAlloc(heap, 0U, 64U);
        if (!buf) { g_HeapErr = 11U; break; }
        for (uint32_t k = 0; k < 64U; ++k) buf[k] = (uint8_t)(0x30U + r + k);
        g_SharedBuf   = buf;
        g_SharedReady = 1U;
        while (g_SharedDone < r + 1U) { __asm__ __volatile__ ("pause" ::: "memory"); }
    }
    WaitForSingleObject(t1, INFINITE);
    CloseHandle(t1);
    DeleteCriticalSection(&g_HeapCs);
    if (g_HeapErr != 0U || g_Worker1Tid == 0U || g_Worker1Tid == main_tid) {
        write_str("[EXTM17] FAIL: preemptive heap stress\n");
        ExitProcess(3U);
    }

    /* 2. Coordinated Same-DLL Concurrent Load */
    rv->arm_attach_barrier = 1U;
    rv->a_in_attach        = 0U;
    rv->b_entering_load    = 0U;
    rv->a_attach_count     = 0U;
    rv->arm_detach_barrier = 0U;
    rv->a_detach_count     = 0U;
    g_SameDllHmodB         = NULL;
    void *t2 = CreateThread(NULL, 0, (void *)same_dll_worker_fn, (void *)rv, 0, NULL);
    if (!t2) { write_str("[EXTM17] FAIL: CreateThread(same_dll)\n"); ExitProcess(4U); }
    void *hA = LoadLibraryA("EXTM17A.DLL");
    WaitForSingleObject(t2, INFINITE);
    CloseHandle(t2);
    FN_GET_ATTACH get_att = hA ? (FN_GET_ATTACH)GetProcAddress(hA, "ExtM17GetAttachCount") : NULL;
    int32_t same_ok = (hA != NULL && g_SameDllHmodB == hA &&
                       get_att != NULL && get_att() == 1U && rv->a_attach_count == 1U);
    if (hA) {
        int32_t f1 = FreeLibrary(hA);
        uint32_t det_after_1 = rv->a_detach_count;
        int32_t f2 = FreeLibrary(hA);
        uint32_t det_after_2 = rv->a_detach_count;
        if (!f1 || det_after_1 != 0U || !f2 || det_after_2 != 1U) same_ok = 0;
    }
    if (!same_ok) {
        write_str("[EXTM17] FAIL: coordinated same-DLL load hA=");
        write_hex((uint64_t)(uintptr_t)hA);
        write_str(" hB=");
        write_hex((uint64_t)(uintptr_t)g_SameDllHmodB);
        write_str(" att=");
        write_hex((uint64_t)rv->a_attach_count);
        write_str(" det=");
        write_hex((uint64_t)rv->a_detach_count);
        write_str("\n");
        ExitProcess(5U);
    }

    /* 3. Interleaved DllMain Failure vs Unrelated Successful Load */
    rv->fail_in_attach = 0U;
    rv->mod_loaded     = 0U;
    rv->fail_returned  = 0U;
    g_InterleaveOk     = 0U;
    void *t3 = CreateThread(NULL, 0, (void *)interleave_worker_fn, (void *)rv, 0, NULL);
    if (!t3) { write_str("[EXTM17] FAIL: CreateThread(interleave)\n"); ExitProcess(6U); }
    void *hFail = LoadLibraryA("EXTM17F.DLL");
    uint32_t fail_err = GetLastError();
    rv->fail_returned = 1U;
    WaitForSingleObject(t3, INFINITE);
    CloseHandle(t3);
    if (hFail != NULL || fail_err != ERROR_DLL_INIT_FAILED || g_InterleaveOk == 0U) {
        write_str("[EXTM17] FAIL: interleaved DllMain failure rollback\n");
        ExitProcess(7U);
    }

    /* 4. Coordinated Unload-versus-Lookup */
    rv->arm_attach_barrier = 0U;
    rv->arm_detach_barrier = 0U;
    rv->a_in_detach        = 0U;
    rv->b_probed_unloading = 0U;
    rv->a_detach_count     = 0U;
    g_UnloadLookupOk       = 0U;
    void *hU = LoadLibraryA("EXTM17A.DLL");
    if (!hU) { write_str("[EXTM17] FAIL: reload EXTM17A for unload test\n"); ExitProcess(8U); }
    rv->unload_hmod        = (uint64_t)(uintptr_t)hU;
    rv->arm_detach_barrier = 1U;
    void *t4 = CreateThread(NULL, 0, (void *)unload_probe_worker_fn, (void *)rv, 0, NULL);
    if (!t4) { write_str("[EXTM17] FAIL: CreateThread(unload)\n"); ExitProcess(9U); }
    int32_t fu = FreeLibrary(hU);
    WaitForSingleObject(t4, INFINITE);
    CloseHandle(t4);
    if (!fu || g_UnloadLookupOk == 0U || rv->a_detach_count != 1U) {
        write_str("[EXTM17] FAIL: unload-vs-lookup policy\n");
        ExitProcess(10U);
    }

    VirtualFree((void *)rv, 0U, MEM_RELEASE);
    write_str("[EXTM17] Preemptive heap & coordinated DLL concurrency PASS (heap=OK, same_dll=OK, fail_interleave=OK, unload_vs_lookup=OK)\n");
    ExitProcess(0U);
}
