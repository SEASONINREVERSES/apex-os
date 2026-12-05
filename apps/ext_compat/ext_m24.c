/*
 * Apex OS Milestone 24 — Blocking Synchronization & Complete Console Redirection
 * External Integration Harness (EXTM24.EXE)
 *
 * Externally compiled MinGW-w64 PE32+ console executable:
 *   x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin
 *     -fno-asynchronous-unwind-tables -e mainCRTStartup
 *     -Wl,--subsystem,console -Wl,--image-base,0x140000000 -lkernel32
 *
 * Verifies:
 *   1. Bounded kernel sync primitives: Event (manual broadcast + ResetEvent +
 *      auto single-wake), Mutex (recursion, ERROR_NOT_OWNER=288, abandoned
 *      WAIT_ABANDONED_0=0x80), Semaphore (bad params=87, lpPreviousCount,
 *      overflow ERROR_TOO_MANY_POSTS=298 without corrupting count).
 *   2. WaitForMultipleObjects: WaitAny lowest-index return, atomic bWaitAll
 *      (partial signal preserves auto-reset event & semaphore), duplicate
 *      handle rejection on bWaitAll (87), finite timeout (WAIT_TIMEOUT=0x102),
 *      named object rejection (ERROR_NOT_SUPPORTED=50), invalid/closed handle (6).
 *   3. Kernel blocking yield & idle halt: timed Sleep(20) + timed wait verify
 *      idle_hlt >= 1 and block_switches >= 1; single-thread infinite wait
 *      returns WAIT_FAILED + ERROR_POSSIBLE_DEADLOCK (1131).
 *   4. Negative console-redirection & inheritance checks: unredirected stdin
 *      returns clean 0-byte EOF; wrong-direction pipe handles, non-inheritable
 *      handles, and missing executables fail cleanly without leaking pipes.
 *   5. 2x simultaneous stdin (6,144 B > 2,048 B pipe) + stdout (XOR 0x5A) +
 *      stderr (CRT fprintf/perror/_write(2)) against CRT-linked EXTM24C.EXE
 *      with verified blocking write backpressure and strict stream isolation.
 *   6. Broken-pipe, early reader close (--flood -> exit 13), and early child
 *      exit (--early-exit -> exit 7, parent writer ERROR_BROKEN_PIPE=109).
 *   7. Unmodified upstream third-party XXD.EXE invoked with NO filename
 *      argument, fed M16FIX.TXT (48 B) strictly via redirected stdin pipe and
 *      captured via stdout pipe, verified byte-for-byte against 204 B oracle.
 *   8. Zero leaked sync objects, pipes, files, child processes, and PFN pages.
 */
#include <stdint.h>
#include <stddef.h>

#define STD_INPUT_HANDLE              ((uint32_t)-10)
#define STD_OUTPUT_HANDLE             ((uint32_t)-11)
#define STD_ERROR_HANDLE              ((uint32_t)-12)
#define INVALID_HANDLE_VAL            ((void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL)

#define GENERIC_READ                  0x80000000U
#define FILE_SHARE_READ               0x00000001U
#define OPEN_EXISTING                 3U
#define FILE_ATTRIBUTE_NORMAL         0x00000080U
#define FILE_TYPE_PIPE                3U

#define HANDLE_FLAG_INHERIT           0x00000001U
#define STARTF_USESTDHANDLES          0x00000100U

#define INFINITE_WAIT                 0xFFFFFFFFU
#define WAIT_OBJECT_0                 0x00000000U
#define WAIT_ABANDONED_0              0x00000080U
#define WAIT_TIMEOUT                  0x00000102U
#define WAIT_FAILED                   0xFFFFFFFFU

#define ERROR_FILE_NOT_FOUND          2U
#define ERROR_INVALID_HANDLE          6U
#define ERROR_NOT_SUPPORTED           50U
#define ERROR_INVALID_PARAMETER       87U
#define ERROR_BROKEN_PIPE             109U
#define ERROR_NOT_OWNER               288U
#define ERROR_TOO_MANY_POSTS          298U
#define ERROR_POSSIBLE_DEADLOCK       1131U

#define SYSCALL64_QUERY_PROC_INFO     0x001DULL
#define APEX64_PROC_INFO_ACTIVE_PFN   0ULL
#define APEX64_PROC_INFO_PIPE_BLK_WR  3ULL
#define APEX64_PROC_INFO_PIPE_BLK_RD  4ULL
#define APEX64_PROC_INFO_PIPE_BUFSZ   5ULL
#define APEX64_PROC_INFO_OPEN_FILES   6ULL
#define APEX64_PROC_INFO_ACTIVE_PIPES 7ULL
#define APEX64_PROC_INFO_ACTIVE_PROCS 8ULL
#define APEX64_PROC_INFO_ACTIVE_SYNC  9ULL
#define APEX64_PROC_INFO_BLOCK_SWITCH 10ULL
#define APEX64_PROC_INFO_IDLE_HLT     11ULL

#define STREAM_LEN                    6144U
#define PIPE_CAP_EXPECTED             2048U

typedef struct _SEC_ATTR64 {
    uint32_t nLength;
    uint32_t Pad0;
    void    *lpSecurityDescriptor;
    int32_t  bInheritHandle;
    uint32_t Pad1;
} SEC_ATTR64;

typedef struct _SI64A {
    uint32_t cb;
    uint32_t Pad0;
    char    *lpReserved;
    char    *lpDesktop;
    char    *lpTitle;
    uint32_t dwX;
    uint32_t dwY;
    uint32_t dwXSize;
    uint32_t dwYSize;
    uint32_t dwXCountChars;
    uint32_t dwYCountChars;
    uint32_t dwFillAttribute;
    uint32_t dwFlags;
    uint16_t wShowWindow;
    uint16_t cbReserved2;
    uint32_t Pad1;
    uint8_t *lpReserved2;
    void    *hStdInput;
    void    *hStdOutput;
    void    *hStdError;
} SI64A;

typedef struct _PI64 {
    void    *hProcess;
    void    *hThread;
    uint32_t dwProcessId;
    uint32_t dwThreadId;
} PI64;

_Static_assert(sizeof(SEC_ATTR64) == 24, "SEC_ATTR64 size mismatch");
_Static_assert(sizeof(SI64A) == 104, "SI64A size mismatch");
_Static_assert(sizeof(PI64) == 24, "PI64 size mismatch");

typedef uint32_t (__attribute__((ms_abi)) *LPTHREAD_START)(void *);

__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const void *buf, uint32_t n, uint32_t *w, void *res);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetLastError(void);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetFileType(void *h);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateFileA(const char *name, uint32_t acc, uint32_t share, void *sa, uint32_t disp, uint32_t attr, void *tmpl);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ReadFile(void *h, void *buf, uint32_t n, uint32_t *got, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteFile(void *h, const void *buf, uint32_t n, uint32_t *wrote, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CloseHandle(void *h);
__declspec(dllimport) void     __attribute__((ms_abi)) Sleep(uint32_t ms);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateThread(void *sa, size_t stack, LPTHREAD_START fn, void *param, uint32_t flags, uint32_t *tid);
__declspec(dllimport) void     __attribute__((ms_abi)) ExitThread(uint32_t code);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) WaitForSingleObject(void *h, uint32_t ms);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) WaitForMultipleObjects(uint32_t count, void *const *handles, int32_t bWaitAll, uint32_t ms);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateEventA(void *sa, int32_t bManualReset, int32_t bInitialState, const char *name);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetEvent(void *h);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ResetEvent(void *h);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateMutexA(void *sa, int32_t bInitialOwner, const char *name);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ReleaseMutex(void *h);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateSemaphoreA(void *sa, int32_t lInit, int32_t lMax, const char *name);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ReleaseSemaphore(void *h, int32_t lRel, int32_t *lpPrev);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreatePipe(void **hRd, void **hWr, SEC_ATTR64 *sa, uint32_t sz);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetHandleInformation(void *h, uint32_t mask, uint32_t flags);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreateProcessA(const char *app, char *cmd, void *pa, void *ta, int32_t inh, uint32_t flags, void *env, const char *cwd, SI64A *si, PI64 *pi);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) GetExitCodeProcess(void *h, uint32_t *code);
__declspec(dllimport) void     __attribute__((ms_abi)) ExitProcess(uint32_t code);

/* Static buffers keep per-function stack usage well below 1024 bytes */
static uint8_t g_InBuf[STREAM_LEN];
static uint8_t g_OutBuf[STREAM_LEN + 256U];
static uint8_t g_ErrBuf[1024];
static uint8_t g_XxdIn[64];
static uint8_t g_XxdOut[512];

static const char g_ExpectedXxd[] =
    "00000000: 4170 6578 204f 5320 2d2d 204d 3136 210a  Apex OS -- M16!.\n"
    "00000010: 556e 6d6f 6469 6669 6564 2078 7864 200a  Unmodified xxd .\n"
    "00000020: 5269 6e67 3320 4352 5420 7465 7374 2e0a  Ring3 CRT test..\n";
_Static_assert(sizeof(g_ExpectedXxd) == 205U, "XXD expected oracle must be 204 bytes + NUL");

static const char g_ExpectedStderr[] =
    "[M24C_ERR_START] types=3/3/3\n"
    "[M24C_ERR_END] bytes=6144 eof=1 err=0\n"
    "m24c: error\n"
    "[M24C_FD2] isolated\n";

/* Shared worker contexts */
typedef struct _EVENT_WORK_CTX {
    void             *hReady;
    void             *hGate;
    volatile uint32_t *pCount;
    volatile uint32_t  status;
} EVENT_WORK_CTX;

typedef struct _MUTEX_WORK_CTX {
    void             *hMutex;
    void             *hHeld;
    volatile uint32_t notOwnerErr;
    volatile uint32_t status;
} MUTEX_WORK_CTX;

typedef struct _PIPE_WR_CTX {
    void             *hPipeWr;
    const uint8_t    *buf;
    uint32_t          len;
    uint32_t          chunk;
    int32_t           closeAfter;
    volatile uint32_t written;
    volatile uint32_t ok;
    volatile uint32_t err;
} PIPE_WR_CTX;

typedef struct _PIPE_RD_CTX {
    void             *hPipeRd;
    uint8_t          *buf;
    uint32_t          cap;
    volatile uint32_t total;
    volatile uint32_t ok;
    volatile uint32_t err;
} PIPE_RD_CTX;

static EVENT_WORK_CTX g_EvCtx[2];
static volatile uint32_t g_EvWoken;
static MUTEX_WORK_CTX g_MtxCtx;
static PIPE_WR_CTX g_WrCtx;
static PIPE_RD_CTX g_RdCtx;
static void *g_SemHandle;
static volatile uint32_t g_SemConsumed;

static void zero_mem(void *p, size_t n) {
    uint8_t *b = (uint8_t *)p;
    for (size_t i = 0U; i < n; ++i) b[i] = 0U;
}

static uint32_t cstr_len(const char *s) {
    uint32_t n = 0U;
    while (s[n]) n++;
    return n;
}

static void write_str(const char *s) {
    void *h = GetStdHandle(STD_OUTPUT_HANDLE);
    uint32_t w = 0U;
    WriteConsoleA(h, s, cstr_len(s), &w, NULL);
}

static void write_u64(uint64_t v) {
    char rev[24];
    char out[24];
    uint32_t n = 0U;
    if (v == 0ULL) { write_str("0"); return; }
    while (v > 0ULL && n < sizeof(rev)) {
        rev[n++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    for (uint32_t i = 0U; i < n; ++i) out[i] = rev[n - 1U - i];
    out[n] = '\0';
    write_str(out);
}

static void write_hex64(uint64_t v) {
    static const char hx[] = "0123456789ABCDEF";
    char buf[19];
    buf[0] = '0';
    buf[1] = 'x';
    for (int i = 0; i < 16; ++i) {
        buf[2 + i] = hx[(v >> ((15 - i) * 4)) & 0xFULL];
    }
    buf[18] = '\0';
    write_str(buf);
}

static void __attribute__((noreturn)) fail_at(const char *tag, uint64_t a, uint64_t b) {
    write_str("[EXTM24] FAIL: ");
    write_str(tag);
    write_str(" a=");
    write_hex64(a);
    write_str(" b=");
    write_hex64(b);
    write_str("\n");
    ExitProcess(1U);
    for (;;) {}
}

static uint64_t query_info(uint64_t kind, uint64_t arg) {
    uint64_t val = 0ULL;
    int64_t ret;
    register uint64_t r10 __asm__("r10") = kind;
    register uint64_t rdx __asm__("rdx") = arg;
    register uint64_t r8  __asm__("r8")  = (uint64_t)(uintptr_t)&val;
    register uint64_t r9  __asm__("r9")  = 0ULL;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(SYSCALL64_QUERY_PROC_INFO), "r"(r10), "r"(rdx), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    if (ret < 0) fail_at("query_info", kind, (uint64_t)ret);
    return val;
}

static uint32_t __attribute__((ms_abi)) event_worker(void *param) {
    EVENT_WORK_CTX *ctx = (EVENT_WORK_CTX *)param;
    SetEvent(ctx->hReady);
    uint32_t w = WaitForSingleObject(ctx->hGate, 5000U);
    ctx->status = w;
    if (w == WAIT_OBJECT_0) {
        __sync_fetch_and_add(ctx->pCount, 1U);
    }
    ExitThread(w);
    return w;
}

static uint32_t __attribute__((ms_abi)) mutex_not_owner_worker(void *param) {
    MUTEX_WORK_CTX *ctx = (MUTEX_WORK_CTX *)param;
    int32_t ok = ReleaseMutex(ctx->hMutex);
    ctx->status = (uint32_t)ok;
    ctx->notOwnerErr = GetLastError();
    ExitThread(0U);
    return 0U;
}

static uint32_t __attribute__((ms_abi)) mutex_abandon_worker(void *param) {
    MUTEX_WORK_CTX *ctx = (MUTEX_WORK_CTX *)param;
    uint32_t w = WaitForSingleObject(ctx->hMutex, 5000U);
    ctx->status = w;
    if (w == WAIT_OBJECT_0) {
        SetEvent(ctx->hHeld);
        /* Give parent a brief window to block on hMutex before abandonment */
        Sleep(15U);
    }
    /* Deliberately exit while holding mutex to trigger abandonment */
    ExitThread(0U);
    return 0U;
}

static uint32_t __attribute__((ms_abi)) sem_consumer_worker(void *param) {
    (void)param;
    for (uint32_t i = 0U; i < 3U; ++i) {
        if (WaitForSingleObject(g_SemHandle, 5000U) != WAIT_OBJECT_0) {
            ExitThread(1U);
        }
        __sync_fetch_and_add(&g_SemConsumed, 1U);
    }
    ExitThread(0U);
    return 0U;
}

static uint32_t __attribute__((ms_abi)) pipe_writer_worker(void *param) {
    PIPE_WR_CTX *ctx = (PIPE_WR_CTX *)param;
    uint32_t off = 0U;
    ctx->ok = 1U;
    ctx->err = 0U;
    while (off < ctx->len) {
        uint32_t want = ctx->len - off;
        if (want > ctx->chunk) want = ctx->chunk;
        uint32_t wrote = 0U;
        if (!WriteFile(ctx->hPipeWr, ctx->buf + off, want, &wrote, NULL)) {
            ctx->ok = 0U;
            ctx->err = GetLastError();
            break;
        }
        if (wrote == 0U) {
            ctx->ok = 0U;
            ctx->err = ERROR_BROKEN_PIPE;
            break;
        }
        off += wrote;
    }
    ctx->written = off;
    if (ctx->closeAfter && ctx->hPipeWr) {
        CloseHandle(ctx->hPipeWr);
        ctx->hPipeWr = NULL;
    }
    ExitThread(0U);
    return 0U;
}

static uint32_t __attribute__((ms_abi)) pipe_reader_worker(void *param) {
    PIPE_RD_CTX *ctx = (PIPE_RD_CTX *)param;
    uint32_t total = 0U;
    ctx->ok = 1U;
    ctx->err = 0U;
    for (;;) {
        uint32_t space = ctx->cap - total;
        if (space == 0U) {
            ctx->ok = 0U;
            ctx->err = 0xE001U;
            break;
        }
        uint32_t want = (space > 256U) ? 256U : space;
        uint32_t got = 0U;
        if (!ReadFile(ctx->hPipeRd, ctx->buf + total, want, &got, NULL)) {
            uint32_t e = GetLastError();
            if (e == ERROR_BROKEN_PIPE) {
                break;
            }
            ctx->ok = 0U;
            ctx->err = e;
            break;
        }
        if (got == 0U) {
            break;
        }
        total += got;
    }
    ctx->total = total;
    ExitThread(0U);
    return 0U;
}

static uint32_t drain_pipe(void *hRd, uint8_t *buf, uint32_t cap) {
    uint32_t total = 0U;
    for (;;) {
        if (total >= cap) fail_at("drain_overflow", total, cap);
        uint32_t want = cap - total;
        if (want > 512U) want = 512U;
        uint32_t got = 0U;
        if (!ReadFile(hRd, buf + total, want, &got, NULL)) {
            uint32_t e = GetLastError();
            if (e == ERROR_BROKEN_PIPE) break;
            fail_at("drain_read_err", e, total);
        }
        if (got == 0U) break;
        total += got;
    }
    return total;
}

static void make_inherit_pipe(void **hRd, void **hWr, int32_t keepRdInherit, int32_t keepWrInherit) {
    SEC_ATTR64 sa;
    zero_mem(&sa, sizeof(sa));
    sa.nLength = (uint32_t)sizeof(sa);
    sa.bInheritHandle = 1;
    if (!CreatePipe(hRd, hWr, &sa, 0U)) {
        fail_at("CreatePipe", GetLastError(), 0ULL);
    }
    if (!keepRdInherit) {
        if (!SetHandleInformation(*hRd, HANDLE_FLAG_INHERIT, 0U)) {
            fail_at("SetHandleInfo_rd", GetLastError(), 0ULL);
        }
    }
    if (!keepWrInherit) {
        if (!SetHandleInformation(*hWr, HANDLE_FLAG_INHERIT, 0U)) {
            fail_at("SetHandleInfo_wr", GetLastError(), 0ULL);
        }
    }
}

static void test_sync_primitives(void) {
    /* 1a. Manual-reset Event broadcast (2 workers woken by single SetEvent) */
    void *hManual = CreateEventA(NULL, 1, 0, NULL);
    void *hRdy[2];
    void *hWrk[2];
    if (!hManual) fail_at("ev_manual_create", GetLastError(), 0ULL);
    hRdy[0] = CreateEventA(NULL, 0, 0, NULL);
    hRdy[1] = CreateEventA(NULL, 0, 0, NULL);
    if (!hRdy[0] || !hRdy[1]) fail_at("ev_rdy_create", GetLastError(), 0ULL);

    g_EvWoken = 0U;
    for (uint32_t i = 0U; i < 2U; ++i) {
        g_EvCtx[i].hReady = hRdy[i];
        g_EvCtx[i].hGate  = hManual;
        g_EvCtx[i].pCount = &g_EvWoken;
        g_EvCtx[i].status = WAIT_FAILED;
        hWrk[i] = CreateThread(NULL, 0x8000U, event_worker, &g_EvCtx[i], 0U, NULL);
        if (!hWrk[i]) fail_at("ev_bcast_thr", i, GetLastError());
    }
    if (WaitForMultipleObjects(2U, hRdy, 1, 5000U) != WAIT_OBJECT_0) {
        fail_at("ev_bcast_rdy_wait", GetLastError(), 0ULL);
    }
    Sleep(10U);
    if (g_EvWoken != 0U) fail_at("ev_bcast_premature", g_EvWoken, 0ULL);
    if (!SetEvent(hManual)) fail_at("ev_manual_set", GetLastError(), 0ULL);
    if (WaitForMultipleObjects(2U, hWrk, 1, 5000U) != WAIT_OBJECT_0) {
        fail_at("ev_bcast_join", GetLastError(), 0ULL);
    }
    if (g_EvWoken != 2U) fail_at("ev_bcast_count", g_EvWoken, 2ULL);
    /* Manual-reset stays signaled until ResetEvent */
    if (WaitForSingleObject(hManual, 0U) != WAIT_OBJECT_0) fail_at("ev_manual_sticky", 0ULL, 0ULL);
    if (!ResetEvent(hManual)) fail_at("ev_manual_reset", GetLastError(), 0ULL);
    if (WaitForSingleObject(hManual, 0U) != WAIT_TIMEOUT) fail_at("ev_manual_cleared", 0ULL, 0ULL);
    CloseHandle(hWrk[0]);
    CloseHandle(hWrk[1]);
    CloseHandle(hManual);

    /* 1b. Auto-reset Event single-wake */
    void *hAuto = CreateEventA(NULL, 0, 0, NULL);
    if (!hAuto) fail_at("ev_auto_create", GetLastError(), 0ULL);
    g_EvWoken = 0U;
    for (uint32_t i = 0U; i < 2U; ++i) {
        g_EvCtx[i].hReady = hRdy[i];
        g_EvCtx[i].hGate  = hAuto;
        g_EvCtx[i].pCount = &g_EvWoken;
        g_EvCtx[i].status = WAIT_FAILED;
        hWrk[i] = CreateThread(NULL, 0x8000U, event_worker, &g_EvCtx[i], 0U, NULL);
        if (!hWrk[i]) fail_at("ev_auto_thr", i, GetLastError());
    }
    if (WaitForMultipleObjects(2U, hRdy, 1, 5000U) != WAIT_OBJECT_0) {
        fail_at("ev_auto_rdy_wait", GetLastError(), 0ULL);
    }
    Sleep(10U);
    if (!SetEvent(hAuto)) fail_at("ev_auto_set1", GetLastError(), 0ULL);
    Sleep(15U);
    uint32_t after_one = g_EvWoken;
    if (after_one != 1U) fail_at("ev_auto_single", after_one, 1ULL);
    if (!SetEvent(hAuto)) fail_at("ev_auto_set2", GetLastError(), 0ULL);
    if (WaitForMultipleObjects(2U, hWrk, 1, 5000U) != WAIT_OBJECT_0) {
        fail_at("ev_auto_join", GetLastError(), 0ULL);
    }
    if (g_EvWoken != 2U) fail_at("ev_auto_count", g_EvWoken, 2ULL);
    if (WaitForSingleObject(hAuto, 0U) != WAIT_TIMEOUT) fail_at("ev_auto_consumed", 0ULL, 0ULL);
    CloseHandle(hWrk[0]);
    CloseHandle(hWrk[1]);
    CloseHandle(hAuto);
    CloseHandle(hRdy[0]);
    CloseHandle(hRdy[1]);

    /* 1c. Mutex: recursion + non-owner ReleaseMutex + abandoned mutex */
    void *hMtx = CreateMutexA(NULL, 1, NULL);
    if (!hMtx) fail_at("mtx_create", GetLastError(), 0ULL);
    if (WaitForSingleObject(hMtx, 0U) != WAIT_OBJECT_0) fail_at("mtx_rec_acq", GetLastError(), 0ULL);

    g_MtxCtx.hMutex = hMtx;
    g_MtxCtx.hHeld  = NULL;
    g_MtxCtx.status = 99U;
    g_MtxCtx.notOwnerErr = 0U;
    void *hNoOwn = CreateThread(NULL, 0x8000U, mutex_not_owner_worker, &g_MtxCtx, 0U, NULL);
    if (!hNoOwn) fail_at("mtx_noown_thr", GetLastError(), 0ULL);
    if (WaitForSingleObject(hNoOwn, 5000U) != WAIT_OBJECT_0) fail_at("mtx_noown_join", GetLastError(), 0ULL);
    CloseHandle(hNoOwn);
    if (g_MtxCtx.status != 0U || g_MtxCtx.notOwnerErr != ERROR_NOT_OWNER) {
        fail_at("mtx_not_owner", g_MtxCtx.status, g_MtxCtx.notOwnerErr);
    }
    if (!ReleaseMutex(hMtx)) fail_at("mtx_rel1", GetLastError(), 0ULL);
    if (!ReleaseMutex(hMtx)) fail_at("mtx_rel2", GetLastError(), 0ULL);
    if (ReleaseMutex(hMtx) != 0 || GetLastError() != ERROR_NOT_OWNER) {
        fail_at("mtx_rel_extra", GetLastError(), 0ULL);
    }

    void *hHeld = CreateEventA(NULL, 1, 0, NULL);
    if (!hHeld) fail_at("mtx_held_ev", GetLastError(), 0ULL);
    g_MtxCtx.hMutex = hMtx;
    g_MtxCtx.hHeld  = hHeld;
    g_MtxCtx.status = WAIT_FAILED;
    void *hAb = CreateThread(NULL, 0x8000U, mutex_abandon_worker, &g_MtxCtx, 0U, NULL);
    if (!hAb) fail_at("mtx_ab_thr", GetLastError(), 0ULL);
    if (WaitForSingleObject(hHeld, 5000U) != WAIT_OBJECT_0) fail_at("mtx_ab_held", GetLastError(), 0ULL);
    uint32_t ab_rc = WaitForSingleObject(hMtx, 5000U);
    if (ab_rc != WAIT_ABANDONED_0) fail_at("mtx_abandoned", ab_rc, WAIT_ABANDONED_0);
    if (WaitForSingleObject(hAb, 5000U) != WAIT_OBJECT_0) fail_at("mtx_ab_join", GetLastError(), 0ULL);
    CloseHandle(hAb);
    CloseHandle(hHeld);
    if (!ReleaseMutex(hMtx)) fail_at("mtx_ab_rel", GetLastError(), 0ULL);
    /* Abandoned state must be cleared once acquired */
    if (WaitForSingleObject(hMtx, 0U) != WAIT_OBJECT_0) fail_at("mtx_ab_clear", GetLastError(), 0ULL);
    if (!ReleaseMutex(hMtx)) fail_at("mtx_ab_rel2", GetLastError(), 0ULL);
    CloseHandle(hMtx);

    /* 1d. Semaphore: bad params, prev count, overflow rejection, consumer */
    if (CreateSemaphoreA(NULL, 3, 2, NULL) != NULL) fail_at("sem_bad_init", 0ULL, 0ULL);
    uint32_t sem_bad_err = GetLastError();
    if (sem_bad_err != ERROR_INVALID_PARAMETER) fail_at("sem_bad_err", sem_bad_err, 0ULL);
    if (CreateSemaphoreA(NULL, 0, 0, NULL) != NULL || GetLastError() != ERROR_INVALID_PARAMETER) {
        fail_at("sem_zero_max", GetLastError(), 0ULL);
    }

    void *hSem = CreateSemaphoreA(NULL, 1, 3, NULL);
    if (!hSem) fail_at("sem_create", GetLastError(), 0ULL);
    int32_t prev = -1;
    if (!ReleaseSemaphore(hSem, 2, &prev) || prev != 1) {
        fail_at("sem_rel_prev", (uint64_t)(int64_t)prev, GetLastError());
    }
    /* Overflow: count is 3/3; releasing 1 must fail with ERROR_TOO_MANY_POSTS and keep count=3 */
    if (ReleaseSemaphore(hSem, 1, &prev) != 0) fail_at("sem_overflow_ok", 0ULL, 0ULL);
    uint32_t ov_err = GetLastError();
    if (ov_err != ERROR_TOO_MANY_POSTS) fail_at("sem_overflow_err", ov_err, 0ULL);

    g_SemHandle = hSem;
    g_SemConsumed = 0U;
    void *hCons = CreateThread(NULL, 0x8000U, sem_consumer_worker, NULL, 0U, NULL);
    if (!hCons) fail_at("sem_cons_thr", GetLastError(), 0ULL);
    if (WaitForSingleObject(hCons, 5000U) != WAIT_OBJECT_0) fail_at("sem_cons_join", GetLastError(), 0ULL);
    CloseHandle(hCons);
    if (g_SemConsumed != 3U) fail_at("sem_cons_cnt", g_SemConsumed, 3ULL);
    if (WaitForSingleObject(hSem, 0U) != WAIT_TIMEOUT) fail_at("sem_empty", 0ULL, 0ULL);
    CloseHandle(hSem);

    write_str("[M24_SYNC] event_bcast=2 auto_single=1 mutex_rec=OK mutex_not_owner=288 mutex_abandoned=0x80 sem_prev=1 sem_overflow=298 sem_bad=87\n");
}

static void test_wait_and_blocking(uint64_t *out_idle_delta, uint64_t *out_blk_delta) {
    /* 2. WaitForMultipleObjects: WaitAny, atomic bWaitAll, duplicates, timeout, named/invalid */
    void *hA = CreateEventA(NULL, 0, 1, NULL);   /* auto-reset, signaled */
    void *hS = CreateSemaphoreA(NULL, 1, 2, NULL); /* count 1 */
    void *hB = CreateEventA(NULL, 1, 0, NULL);   /* manual-reset, unsignaled */
    if (!hA || !hS || !hB) fail_at("wfmo_create", GetLastError(), 0ULL);

    void *any_arr[3] = { hB, hA, hS };
    uint32_t any_rc = WaitForMultipleObjects(3U, any_arr, 0, 0U);
    if (any_rc != (WAIT_OBJECT_0 + 1U)) fail_at("wfmo_any_idx", any_rc, 1ULL);
    /* Re-signal hA for atomic bWaitAll check */
    if (!SetEvent(hA)) fail_at("wfmo_resig_a", GetLastError(), 0ULL);

    /* Partial signal: hA=sig, hS=1, hB=unsig -> MUST timeout without consuming hA or hS */
    void *all_arr[3] = { hA, hS, hB };
    uint32_t part_rc = WaitForMultipleObjects(3U, all_arr, 1, 0U);
    if (part_rc != WAIT_TIMEOUT) fail_at("wfmo_all_partial", part_rc, WAIT_TIMEOUT);

    /* Now signal hB: atomic acquire succeeds ONLY if hA & hS were preserved */
    if (!SetEvent(hB)) fail_at("wfmo_sig_b", GetLastError(), 0ULL);
    uint32_t all_rc = WaitForMultipleObjects(3U, all_arr, 1, 0U);
    if (all_rc != WAIT_OBJECT_0) fail_at("wfmo_all_ok", all_rc, WAIT_OBJECT_0);
    if (WaitForSingleObject(hA, 0U) != WAIT_TIMEOUT) fail_at("wfmo_a_not_consumed", 0ULL, 0ULL);
    if (WaitForSingleObject(hS, 0U) != WAIT_TIMEOUT) fail_at("wfmo_s_not_consumed", 0ULL, 0ULL);

    /* Duplicate handle rejection on bWaitAll */
    void *dup_arr[2] = { hB, hB };
    uint32_t dup_rc = WaitForMultipleObjects(2U, dup_arr, 1, 0U);
    uint32_t dup_err = GetLastError();
    if (dup_rc != WAIT_FAILED || dup_err != ERROR_INVALID_PARAMETER) {
        fail_at("wfmo_dup", dup_rc, dup_err);
    }

    /* Named object rejection (all 3 primitives) */
    if (CreateEventA(NULL, 0, 0, "Global\\M24") != NULL || GetLastError() != ERROR_NOT_SUPPORTED) {
        fail_at("named_event", GetLastError(), 0ULL);
    }
    if (CreateMutexA(NULL, 0, "M24Mtx") != NULL || GetLastError() != ERROR_NOT_SUPPORTED) {
        fail_at("named_mutex", GetLastError(), 0ULL);
    }
    if (CreateSemaphoreA(NULL, 0, 1, "M24Sem") != NULL || GetLastError() != ERROR_NOT_SUPPORTED) {
        fail_at("named_sem", GetLastError(), 0ULL);
    }

    /* Invalid / closed handle wait failure */
    CloseHandle(hB);
    uint32_t bad_rc = WaitForSingleObject(hB, 0U);
    uint32_t bad_err = GetLastError();
    if (bad_rc != WAIT_FAILED || bad_err != ERROR_INVALID_HANDLE) {
        fail_at("closed_handle_wait", bad_rc, bad_err);
    }

    /* 3. Timed Sleep(20) + timed WaitForSingleObject(hA, 20) -> verify idle_hlt & blk_sw */
    uint64_t idle_before = query_info(APEX64_PROC_INFO_IDLE_HLT, 0ULL);
    uint64_t blk_before  = query_info(APEX64_PROC_INFO_BLOCK_SWITCH, 0ULL);
    Sleep(20U);
    uint32_t to_rc = WaitForSingleObject(hA, 20U);
    uint64_t idle_after = query_info(APEX64_PROC_INFO_IDLE_HLT, 0ULL);
    uint64_t blk_after  = query_info(APEX64_PROC_INFO_BLOCK_SWITCH, 0ULL);
    if (to_rc != WAIT_TIMEOUT) fail_at("timed_wait_rc", to_rc, WAIT_TIMEOUT);
    uint64_t idle_delta = idle_after - idle_before;
    uint64_t blk_delta  = blk_after - blk_before;
    if (idle_delta < 1ULL || blk_delta < 1ULL) {
        fail_at("idle_hlt_or_blk_zero", idle_delta, blk_delta);
    }

    /* Single-thread infinite wait deadlock rejection */
    uint32_t dl_rc = WaitForSingleObject(hA, INFINITE_WAIT);
    uint32_t dl_err = GetLastError();
    if (dl_rc != WAIT_FAILED || dl_err != ERROR_POSSIBLE_DEADLOCK) {
        fail_at("deadlock_reject", dl_rc, dl_err);
    }

    CloseHandle(hA);
    CloseHandle(hS);

    *out_idle_delta = idle_delta;
    *out_blk_delta  = blk_delta;

    write_str("[M24_WAIT] any_idx=1 all_partial_preserved=1 all_ok=0 dup_err=87 timeout=0x102 named_err=50 bad_handle=6\n");
    write_str("[M24_BLOCK] sleep_ms=20 wait_ms=20 idle_hlt=");
    write_u64(idle_delta);
    write_str(" blk_sw=");
    write_u64(blk_delta);
    write_str(" deadlock_err=1131\n");
}

static void test_redir_negative(void) {
    /* Unredirected stdin returns TRUE with 0 bytes (clean EOF) */
    uint8_t probe[8];
    uint32_t got = 99U;
    if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), probe, sizeof(probe), &got, NULL) || got != 0U) {
        fail_at("unredir_stdin", got, GetLastError());
    }

    uint64_t pipes_before = query_info(APEX64_PROC_INFO_ACTIVE_PIPES, 0ULL);
    void *hRd = NULL, *hWr = NULL;
    make_inherit_pipe(&hRd, &hWr, 1, 1);

    SI64A si;
    PI64 pi;

    /* Wrong direction: write end as hStdInput */
    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hWr;
    if (CreateProcessA("\\APEX\\EXTM24C.EXE", NULL, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi) != 0 ||
        GetLastError() != ERROR_INVALID_HANDLE) {
        fail_at("bad_in_dir", GetLastError(), 0ULL);
    }

    /* Wrong direction: read end as hStdOutput */
    zero_mem(&si, sizeof(si));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = hRd;
    if (CreateProcessA("\\APEX\\EXTM24C.EXE", NULL, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi) != 0 ||
        GetLastError() != ERROR_INVALID_HANDLE) {
        fail_at("bad_out_dir", GetLastError(), 0ULL);
    }

    /* Wrong direction: read end as hStdError */
    zero_mem(&si, sizeof(si));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdError = hRd;
    if (CreateProcessA("\\APEX\\EXTM24C.EXE", NULL, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi) != 0 ||
        GetLastError() != ERROR_INVALID_HANDLE) {
        fail_at("bad_err_dir", GetLastError(), 0ULL);
    }

    /* Non-inheritable hStdInput handle */
    if (!SetHandleInformation(hRd, HANDLE_FLAG_INHERIT, 0U)) {
        fail_at("clear_inh_rd", GetLastError(), 0ULL);
    }
    zero_mem(&si, sizeof(si));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hRd;
    if (CreateProcessA("\\APEX\\EXTM24C.EXE", NULL, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi) != 0 ||
        GetLastError() != ERROR_INVALID_HANDLE) {
        fail_at("non_inherit_in", GetLastError(), 0ULL);
    }

    /* Partial process-creation failure (missing executable) leaves pipe counts clean */
    if (!SetHandleInformation(hRd, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) {
        fail_at("restore_inh_rd", GetLastError(), 0ULL);
    }
    zero_mem(&si, sizeof(si));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hRd;
    si.hStdOutput = hWr;
    si.hStdError = hWr;
    if (CreateProcessA("\\APEX\\NOPE_M24.EXE", NULL, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi) != 0 ||
        GetLastError() != ERROR_FILE_NOT_FOUND) {
        fail_at("missing_exe", GetLastError(), 0ULL);
    }

    CloseHandle(hRd);
    CloseHandle(hWr);
    uint64_t pipes_after = query_info(APEX64_PROC_INFO_ACTIVE_PIPES, 0ULL);
    if (pipes_after != pipes_before) fail_at("neg_pipe_leak", pipes_before, pipes_after);

    write_str("[M24_REDIR_NEG] unredir_stdin_eof=0 bad_in_dir=6 bad_out_dir=6 bad_err_dir=6 non_inherit=6 missing_exe=2 pipe_leak=0\n");
}

static void test_simultaneous_stream_2x(uint64_t *out_blk_wr, uint64_t *out_blk_rd, uint64_t *out_blk_sw, uint64_t *out_pfn_steady) {
    uint64_t buf_sz = query_info(APEX64_PROC_INFO_PIPE_BUFSZ, 0ULL);
    if (buf_sz != PIPE_CAP_EXPECTED) fail_at("pipe_bufsz", buf_sz, PIPE_CAP_EXPECTED);

    uint64_t wr_before = query_info(APEX64_PROC_INFO_PIPE_BLK_WR, 0ULL);
    uint64_t rd_before = query_info(APEX64_PROC_INFO_PIPE_BLK_RD, 0ULL);
    uint64_t sw_before = query_info(APEX64_PROC_INFO_BLOCK_SWITCH, 0ULL);

    uint32_t exp_err_len = cstr_len(g_ExpectedStderr);

    for (uint32_t cycle = 0U; cycle < 2U; ++cycle) {
        /* Deterministic non-trivial binary payload including 0x00, 0x1A (^Z), 0x0A, 0x0D */
        for (uint32_t i = 0U; i < STREAM_LEN; ++i) {
            g_InBuf[i] = (uint8_t)((i * 37U + cycle * 19U) & 0xFFU);
        }
        zero_mem(g_OutBuf, sizeof(g_OutBuf));
        zero_mem(g_ErrBuf, sizeof(g_ErrBuf));

        void *hInRd = NULL, *hInWr = NULL;
        void *hOutRd = NULL, *hOutWr = NULL;
        void *hErrRd = NULL, *hErrWr = NULL;
        make_inherit_pipe(&hInRd, &hInWr, 1, 0);
        make_inherit_pipe(&hOutRd, &hOutWr, 0, 1);
        make_inherit_pipe(&hErrRd, &hErrWr, 0, 1);

        if (GetFileType(hInRd) != FILE_TYPE_PIPE || GetFileType(hInWr) != FILE_TYPE_PIPE) {
            fail_at("pipe_ftype", GetFileType(hInRd), GetFileType(hInWr));
        }

        SI64A si;
        PI64 pi;
        zero_mem(&si, sizeof(si));
        zero_mem(&pi, sizeof(pi));
        si.cb = (uint32_t)sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput  = hInRd;
        si.hStdOutput = hOutWr;
        si.hStdError  = hErrWr;

        char cmd[] = "EXTM24C.EXE";
        if (!CreateProcessA("\\APEX\\EXTM24C.EXE", cmd, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi)) {
            fail_at("spawn_m24c", cycle, GetLastError());
        }
        /* Close parent copies of child-owned ends so EOF works cleanly */
        CloseHandle(hInRd);
        CloseHandle(hOutWr);
        CloseHandle(hErrWr);

        /* Spawn stdin writer worker (closes hInWr on completion to signal EOF) */
        g_WrCtx.hPipeWr    = hInWr;
        g_WrCtx.buf        = g_InBuf;
        g_WrCtx.len        = STREAM_LEN;
        g_WrCtx.chunk      = 3072U;
        g_WrCtx.closeAfter = 1;
        g_WrCtx.written    = 0U;
        void *hWrThr = CreateThread(NULL, 0x8000U, pipe_writer_worker, &g_WrCtx, 0U, NULL);
        if (!hWrThr) fail_at("spawn_wr_thr", cycle, GetLastError());

        /* Spawn stderr reader worker for concurrent independent collection */
        g_RdCtx.hPipeRd = hErrRd;
        g_RdCtx.buf     = g_ErrBuf;
        g_RdCtx.cap     = (uint32_t)sizeof(g_ErrBuf);
        g_RdCtx.total   = 0U;
        void *hErrThr = CreateThread(NULL, 0x8000U, pipe_reader_worker, &g_RdCtx, 0U, NULL);
        if (!hErrThr) fail_at("spawn_err_thr", cycle, GetLastError());

        /* Parent drains stdout pipe concurrently */
        uint32_t out_len = drain_pipe(hOutRd, g_OutBuf, (uint32_t)sizeof(g_OutBuf));

        void *join_arr[3] = { hWrThr, hErrThr, pi.hProcess };
        if (WaitForMultipleObjects(3U, join_arr, 1, 10000U) != WAIT_OBJECT_0) {
            fail_at("stream_join", cycle, GetLastError());
        }
        uint32_t exit_code = 0xFFFFFFFFU;
        if (!GetExitCodeProcess(pi.hProcess, &exit_code) || exit_code != 0U) {
            fail_at("m24c_exit", cycle, exit_code);
        }

        CloseHandle(hWrThr);
        CloseHandle(hErrThr);
        CloseHandle(hOutRd);
        CloseHandle(hErrRd);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);

        if (!g_WrCtx.ok || g_WrCtx.written != STREAM_LEN) {
            fail_at("stdin_wr_short", g_WrCtx.written, g_WrCtx.err);
        }
        if (!g_RdCtx.ok || g_RdCtx.total != exp_err_len) {
            fail_at("stderr_len", g_RdCtx.total, exp_err_len);
        }
        for (uint32_t i = 0U; i < exp_err_len; ++i) {
            if (g_ErrBuf[i] != (uint8_t)g_ExpectedStderr[i]) {
                fail_at("stderr_mismatch", i, ((uint64_t)g_ErrBuf[i] << 8) | (uint8_t)g_ExpectedStderr[i]);
            }
        }
        if (out_len != STREAM_LEN) {
            fail_at("stdout_len", out_len, STREAM_LEN);
        }
        for (uint32_t i = 0U; i < STREAM_LEN; ++i) {
            uint8_t want = (uint8_t)(g_InBuf[i] ^ 0x5AU);
            if (g_OutBuf[i] != want) {
                fail_at("stdout_xor_mismatch", i, ((uint64_t)g_OutBuf[i] << 8) | want);
            }
        }
        /* Capture steady-state PFN baseline once peak worker slots (1..3) have run */
        if (cycle == 0U) {
            *out_pfn_steady = query_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
        } else {
            uint64_t pfn_c1 = query_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
            if (pfn_c1 != *out_pfn_steady) fail_at("stream_pfn_leak", *out_pfn_steady, pfn_c1);
        }
    }

    uint64_t blk_wr = query_info(APEX64_PROC_INFO_PIPE_BLK_WR, 0ULL) - wr_before;
    uint64_t blk_rd = query_info(APEX64_PROC_INFO_PIPE_BLK_RD, 0ULL) - rd_before;
    uint64_t blk_sw = query_info(APEX64_PROC_INFO_BLOCK_SWITCH, 0ULL) - sw_before;
    if (blk_wr < 1ULL || blk_sw < 1ULL) {
        fail_at("stream_no_backpressure", blk_wr, blk_sw);
    }

    *out_blk_wr = blk_wr;
    *out_blk_rd = blk_rd;
    *out_blk_sw = blk_sw;

    write_str("[M24_STREAM] cycles=2 bytes=6144 buf_sz=2048 blk_wr=");
    write_u64(blk_wr);
    write_str(" blk_rd=");
    write_u64(blk_rd);
    write_str(" blk_sw=");
    write_u64(blk_sw);
    write_str(" stdout_xor=OK stderr_iso=OK exit=0\n");
}

static void test_broken_pipes_and_early_exits(void) {
    /* 6a. Direct broken pipe write after closing read end */
    void *hRd = NULL, *hWr = NULL;
    make_inherit_pipe(&hRd, &hWr, 0, 0);
    CloseHandle(hRd);
    uint8_t b = 0x42U;
    uint32_t wrote = 0U;
    if (WriteFile(hWr, &b, 1U, &wrote, NULL) != 0 || GetLastError() != ERROR_BROKEN_PIPE) {
        fail_at("direct_broken", GetLastError(), wrote);
    }
    CloseHandle(hWr);

    /* 6b. Early reader close against flooding child (--flood -> exit 13) */
    void *hOutRd = NULL, *hOutWr = NULL;
    make_inherit_pipe(&hOutRd, &hOutWr, 0, 1);
    SI64A si;
    PI64 pi;
    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = hOutWr;
    char cmd_flood[] = "EXTM24C.EXE --flood";
    if (!CreateProcessA("\\APEX\\EXTM24C.EXE", cmd_flood, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi)) {
        fail_at("spawn_flood", GetLastError(), 0ULL);
    }
    CloseHandle(hOutWr);
    uint8_t sample[64];
    uint32_t sgot = 0U;
    if (!ReadFile(hOutRd, sample, sizeof(sample), &sgot, NULL) || sgot == 0U) {
        fail_at("flood_first_read", sgot, GetLastError());
    }
    /* Close reader early while child is trying to push 32 KiB */
    CloseHandle(hOutRd);
    if (WaitForSingleObject(pi.hProcess, 10000U) != WAIT_OBJECT_0) {
        fail_at("flood_wait", GetLastError(), 0ULL);
    }
    uint32_t flood_rc = 0U;
    if (!GetExitCodeProcess(pi.hProcess, &flood_rc) || flood_rc != 13U) {
        fail_at("flood_exit", flood_rc, 13ULL);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    /* 6c. Early child exit (--early-exit reads 16 B and exits 7) breaks parent stdin writer */
    void *hInRd = NULL, *hInWr = NULL;
    make_inherit_pipe(&hInRd, &hInWr, 1, 0);
    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hInRd;
    char cmd_early[] = "EXTM24C.EXE --early-exit";
    if (!CreateProcessA("\\APEX\\EXTM24C.EXE", cmd_early, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi)) {
        fail_at("spawn_early", GetLastError(), 0ULL);
    }
    CloseHandle(hInRd);

    g_WrCtx.hPipeWr    = hInWr;
    g_WrCtx.buf        = g_InBuf;
    g_WrCtx.len        = STREAM_LEN;
    g_WrCtx.chunk      = 512U;
    g_WrCtx.closeAfter = 1;
    g_WrCtx.written    = 0U;
    void *hWrThr = CreateThread(NULL, 0x8000U, pipe_writer_worker, &g_WrCtx, 0U, NULL);
    if (!hWrThr) fail_at("early_wr_thr", GetLastError(), 0ULL);
    void *j2[2] = { hWrThr, pi.hProcess };
    if (WaitForMultipleObjects(2U, j2, 1, 10000U) != WAIT_OBJECT_0) {
        fail_at("early_join", GetLastError(), 0ULL);
    }
    uint32_t early_rc = 0U;
    if (!GetExitCodeProcess(pi.hProcess, &early_rc) || early_rc != 7U) {
        fail_at("early_exit_code", early_rc, 7ULL);
    }
    CloseHandle(hWrThr);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (g_WrCtx.ok != 0U || g_WrCtx.err != ERROR_BROKEN_PIPE) {
        fail_at("early_wr_err", g_WrCtx.ok, g_WrCtx.err);
    }

    write_str("[M24_BROKEN] direct_err=109 early_reader_exit=13 early_child_exit=7 early_child_wr_err=109\n");
}

static void test_xxd_stdin_pipe(void) {
    /* Load 48-byte M16FIX.TXT from disk */
    void *hf = CreateFileA("\\APEX\\M16FIX.TXT", GENERIC_READ, FILE_SHARE_READ,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VAL) fail_at("xxd_open_fix", GetLastError(), 0ULL);
    uint32_t fix_len = 0U;
    if (!ReadFile(hf, g_XxdIn, (uint32_t)sizeof(g_XxdIn), &fix_len, NULL) || fix_len != 48U) {
        CloseHandle(hf);
        fail_at("xxd_read_fix", fix_len, GetLastError());
    }
    CloseHandle(hf);

    void *hInRd = NULL, *hInWr = NULL;
    void *hOutRd = NULL, *hOutWr = NULL;
    make_inherit_pipe(&hInRd, &hInWr, 1, 0);
    make_inherit_pipe(&hOutRd, &hOutWr, 0, 1);

    SI64A si;
    PI64 pi;
    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput  = hInRd;
    si.hStdOutput = hOutWr;
    si.hStdError  = hOutWr;

    /* Unmodified upstream XXD.EXE with NO filename argument: reads strictly from stdin */
    char cmd_xxd[] = "XXD.EXE";
    if (!CreateProcessA("\\APEX\\XXD.EXE", cmd_xxd, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi)) {
        fail_at("spawn_xxd", GetLastError(), 0ULL);
    }
    CloseHandle(hInRd);
    CloseHandle(hOutWr);

    /* Feed all 48 bytes into stdin pipe (fits in 2,048 B buffer) and close write end for EOF */
    uint32_t wrote = 0U;
    if (!WriteFile(hInWr, g_XxdIn, fix_len, &wrote, NULL) || wrote != fix_len) {
        fail_at("xxd_write_in", wrote, GetLastError());
    }
    CloseHandle(hInWr);

    zero_mem(g_XxdOut, sizeof(g_XxdOut));
    uint32_t out_len = drain_pipe(hOutRd, g_XxdOut, (uint32_t)sizeof(g_XxdOut));
    if (WaitForSingleObject(pi.hProcess, 10000U) != WAIT_OBJECT_0) {
        fail_at("xxd_wait", GetLastError(), 0ULL);
    }
    uint32_t xxd_rc = 0xFFFFFFFFU;
    if (!GetExitCodeProcess(pi.hProcess, &xxd_rc) || xxd_rc != 0U) {
        fail_at("xxd_exit", xxd_rc, 0ULL);
    }
    CloseHandle(hOutRd);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (out_len != 204U) fail_at("xxd_out_len", out_len, 204ULL);
    for (uint32_t i = 0U; i < 204U; ++i) {
        if (g_XxdOut[i] != (uint8_t)g_ExpectedXxd[i]) {
            fail_at("xxd_oracle_mismatch", i, ((uint64_t)g_XxdOut[i] << 8) | (uint8_t)g_ExpectedXxd[i]);
        }
    }

    write_str("[M24_XXD_STDIN] in_bytes=48 out_bytes=204 exact=OK exit=0\n");
}

void __attribute__((ms_abi)) mainCRTStartup(void) {
    uint64_t pfn_steady = 0ULL;

    test_sync_primitives();

    uint64_t idle_hlt = 0ULL;
    uint64_t blk_sw_wait = 0ULL;
    test_wait_and_blocking(&idle_hlt, &blk_sw_wait);

    test_redir_negative();

    uint64_t blk_wr = 0ULL;
    uint64_t blk_rd = 0ULL;
    uint64_t blk_sw_stream = 0ULL;
    test_simultaneous_stream_2x(&blk_wr, &blk_rd, &blk_sw_stream, &pfn_steady);

    test_broken_pipes_and_early_exits();

    test_xxd_stdin_pipe();

    uint64_t sync_cnt  = query_info(APEX64_PROC_INFO_ACTIVE_SYNC, 0ULL);
    uint64_t pipe_cnt  = query_info(APEX64_PROC_INFO_ACTIVE_PIPES, 0ULL);
    uint64_t file_cnt  = query_info(APEX64_PROC_INFO_OPEN_FILES, 0ULL);
    uint64_t proc_cnt  = query_info(APEX64_PROC_INFO_ACTIVE_PROCS, 0ULL);
    uint64_t pfn_end   = query_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
    uint64_t total_hlt = query_info(APEX64_PROC_INFO_IDLE_HLT, 0ULL);
    uint64_t total_sw  = query_info(APEX64_PROC_INFO_BLOCK_SWITCH, 0ULL);

    if (sync_cnt != 0ULL || pipe_cnt != 0ULL || file_cnt != 0ULL || proc_cnt != 0ULL) {
        fail_at("resource_leak", (sync_cnt << 16) | pipe_cnt, (file_cnt << 16) | proc_cnt);
    }
    if (pfn_end != pfn_steady) {
        fail_at("pfn_leak", pfn_steady, pfn_end);
    }

    write_str("[EXTM24] Blocking sync & console redirection PASS (sync=0, pipes=0, files=0, procs=0, leaked_pfn=0, idle_hlt=");
    write_u64(total_hlt);
    write_str(", blk_wr=");
    write_u64(blk_wr);
    write_str(", blk_sw=");
    write_u64(total_sw);
    write_str(")\n");
    ExitProcess(0U);
}
