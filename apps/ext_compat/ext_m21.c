/*
 * apps/ext_compat/ext_m21.c
 *
 * Milestone 21 / hardened in Milestone 22 — Integrated Application Workflow
 * Orchestrator (EXTM21.EXE). Externally compiled amd64 MinGW-w64 PE32+ Windows
 * GUI executable:
 *   -Wl,--subsystem,windows -e WinMainCRTStartup -lkernel32 -luser32 -lgdi32
 *
 * Combines:
 *   - M16 unmodified third-party XXD.EXE (real dual-CR3 child process)
 *   - M17 preemptive worker thread + CRITICAL_SECTION + Process Heap stress
 *         with verified live overlap while XXD.EXE is actively blocked on pipe
 *   - M18 writable FAT32 multi-cluster file I/O + injected write failure rollback
 *   - M19 isolated dual-CR3 child process + redirected anonymous stdout pipe
 *         (204 B M16FIX.TXT exact oracle + 4,352 B M21IN.BIN > 2,048 B pipe
 *          buffer and > 4,096 B FAT32 cluster boundary, with explicit
 *          APEX64_PROC_INFO_PIPE_BUFSZ and BlockWriteCount > 0 assertions)
 *   - M20 pure Ring 3 USER32.DLL + GDI32.DLL summary GUI window verified via
 *         serial-synced headless QMP screendump (zero KeUserModeCallback)
 *
 * Also supports `--verify-persist` for fresh-boot FAT32 persistence checking.
 */

#include <stdint.h>
#include <stddef.h>

#define NULL_PTR                ((void *)0)

#define STD_OUTPUT_HANDLE       ((uint32_t)-11)
#define STD_ERROR_HANDLE        ((uint32_t)-12)

#define GENERIC_READ            0x80000000U
#define GENERIC_WRITE           0x40000000U
#define CREATE_ALWAYS           2U
#define OPEN_EXISTING           3U
#define FILE_ATTRIBUTE_NORMAL   0x00000080U
#define INVALID_HANDLE_VALUE    ((void *)(intptr_t)-1)

#define FILE_TYPE_PIPE          0x0003U
#define HANDLE_FLAG_INHERIT     0x00000001U
#define STARTF_USESTDHANDLES    0x00000100U
#define INFINITE                0xFFFFFFFFU
#define STILL_ACTIVE_CODE       259U
#define HEAP_ZERO_MEMORY        0x00000008U

#define ERROR_FILE_NOT_FOUND    2U
#define ERROR_WRITE_FAULT       29U
#define ERROR_BROKEN_PIPE       109U

#define WS_OVERLAPPEDWINDOW     0x00CF0000U
#define WS_VISIBLE              0x10000000U
#define SW_SHOW                 5
#define CS_HREDRAW              0x0002U
#define CS_VREDRAW              0x0001U
#define IDC_ARROW_VAL           ((const uint16_t *)(uintptr_t)32512U)

#define WM_CREATE               0x0001U
#define WM_DESTROY              0x0002U
#define WM_PAINT                0x000FU
#define WM_CLOSE                0x0010U
#define WM_KEYDOWN              0x0100U
#define WM_CHAR                 0x0102U

#define VK_RETURN               0x0DU
#define VK_ESCAPE               0x1BU

#define TRANSPARENT_MODE        1

#define SYSCALL64_FS_INJECT_FAIL     0x0019ULL
#define SYSCALL64_QUERY_PROC_INFO    0x001DULL
#define SYSCALL64_GDI_QUERY_STATS    0x1015ULL

#define APEX64_PROC_INFO_ACTIVE_PFN   0ULL
#define APEX64_PROC_INFO_CR3          1ULL
#define APEX64_PROC_INFO_XCR3_SWITCH  2ULL
#define APEX64_PROC_INFO_PIPE_BLK_WR  3ULL
#define APEX64_PROC_INFO_PIPE_BLK_RD  4ULL
#define APEX64_PROC_INFO_PIPE_BUFSZ   5ULL
#define APEX64_PROC_INFO_OPEN_FILES   6ULL
#define APEX64_PROC_INFO_ACTIVE_PIPES 7ULL
#define APEX64_PROC_INFO_ACTIVE_PROCS 8ULL

#define RGB_CR(r, g, b)         ((uint32_t)(((uint32_t)(r) & 0xFFU) | \
                                 (((uint32_t)(g) & 0xFFU) << 8) | \
                                 (((uint32_t)(b) & 0xFFU) << 16)))

#define M16_IN_LEN              48U
#define M16_OUT_LEN             204U
#define M21_IN_LINES            64U
#define M21_IN_LEN              (M21_IN_LINES * 16U)   /* 1,024 B */
#define M21_BIG_LEN             (M21_IN_LINES * 68U)   /* 4,352 B (> 2048B pipe, > 4096B cluster) */
#define M21_INJ_LEN             16U
#define M21_REPEAT_COUNT        3U
#define M21_MIN_OVERLAP_ITERS   4U
#define M21_MIN_WORKER_ITERS    64U

typedef struct _POINT64 {
    int32_t x;
    int32_t y;
} POINT64;

typedef struct _RECT64 {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} RECT64;

typedef struct _MSG64 {
    void     *hwnd;
    uint32_t  message;
    uint32_t  _pad0;
    uint64_t  wParam;
    int64_t   lParam;
    uint32_t  time;
    POINT64   pt;
    uint32_t  _pad1;
} MSG64;

typedef int64_t (__attribute__((ms_abi)) *WNDPROC64)(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);

typedef struct _WNDCLASSW64 {
    uint32_t        style;
    uint32_t        _pad0;
    WNDPROC64       lpfnWndProc;
    int32_t         cbClsExtra;
    int32_t         cbWndExtra;
    void           *hInstance;
    void           *hIcon;
    void           *hCursor;
    void           *hbrBackground;
    const uint16_t *lpszMenuName;
    const uint16_t *lpszClassName;
} WNDCLASSW64;

typedef struct _PAINTSTRUCT64 {
    void     *hdc;
    int32_t   fErase;
    RECT64    rcPaint;
    int32_t   fRestore;
    int32_t   fIncUpdate;
    uint8_t   rgbReserved[32];
    uint32_t  _pad;
} PAINTSTRUCT64;

typedef struct _SEC_ATTR64 {
    uint32_t nLength;
    uint32_t _pad0;
    void    *lpSecurityDescriptor;
    int32_t  bInheritHandle;
    uint32_t _pad1;
} SEC_ATTR64;

typedef struct _SI64A {
    uint32_t  cb;
    uint32_t  _pad0;
    char     *lpReserved;
    char     *lpDesktop;
    char     *lpTitle;
    uint32_t  dwX;
    uint32_t  dwY;
    uint32_t  dwXSize;
    uint32_t  dwYSize;
    uint32_t  dwXCountChars;
    uint32_t  dwYCountChars;
    uint32_t  dwFillAttribute;
    uint32_t  dwFlags;
    uint16_t  wShowWindow;
    uint16_t  cbReserved2;
    uint32_t  _pad1;
    uint8_t  *lpReserved2;
    void     *hStdInput;
    void     *hStdOutput;
    void     *hStdError;
} SI64A;

typedef struct _PI64 {
    void    *hProcess;
    void    *hThread;
    uint32_t dwProcessId;
    uint32_t dwThreadId;
} PI64;

typedef struct _CRIT_SEC_BUF {
    uint8_t opaque[40];
} CRIT_SEC_BUF;

typedef struct _APEX64_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} APEX64_GUI_STATS;

_Static_assert(sizeof(POINT64) == 8, "POINT64 size");
_Static_assert(sizeof(RECT64) == 16, "RECT64 size");
_Static_assert(sizeof(MSG64) == 48, "MSG64 size");
_Static_assert(sizeof(WNDCLASSW64) == 72, "WNDCLASSW64 size");
_Static_assert(sizeof(PAINTSTRUCT64) == 72, "PAINTSTRUCT64 size");
_Static_assert(sizeof(SEC_ATTR64) == 24, "SEC_ATTR64 size");
_Static_assert(sizeof(SI64A) == 104, "SI64A size");
_Static_assert(sizeof(PI64) == 24, "PI64 size");
_Static_assert(sizeof(APEX64_GUI_STATS) == 24, "APEX64_GUI_STATS size");

/* KERNEL32.DLL imports */
__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const void *buf, uint32_t n, uint32_t *w, void *res);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetLastError(void);
__declspec(dllimport) void     __attribute__((ms_abi)) ExitProcess(uint32_t code);
__declspec(dllimport) char *   __attribute__((ms_abi)) GetCommandLineA(void);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateFileA(const char *fn, uint32_t acc, uint32_t share, void *sa, uint32_t disp, uint32_t attr, void *tmpl);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ReadFile(void *h, void *buf, uint32_t n, uint32_t *got, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteFile(void *h, const void *buf, uint32_t n, uint32_t *wr, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CloseHandle(void *h);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetFileType(void *h);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreatePipe(void **hRd, void **hWr, SEC_ATTR64 *sa, uint32_t sz);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetHandleInformation(void *h, uint32_t mask, uint32_t flags);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreateProcessA(const char *app, char *cmd, void *pa, void *ta, int32_t inh, uint32_t flags, void *env, const char *cwd, SI64A *si, PI64 *pi);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) WaitForSingleObject(void *h, uint32_t ms);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) GetExitCodeProcess(void *h, uint32_t *code);
__declspec(dllimport) void *   __attribute__((ms_abi)) GetProcessHeap(void);
__declspec(dllimport) void *   __attribute__((ms_abi)) HeapAlloc(void *h, uint32_t flags, size_t sz);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) HeapFree(void *h, uint32_t flags, void *mem);
__declspec(dllimport) void     __attribute__((ms_abi)) InitializeCriticalSection(void *cs);
__declspec(dllimport) void     __attribute__((ms_abi)) EnterCriticalSection(void *cs);
__declspec(dllimport) void     __attribute__((ms_abi)) LeaveCriticalSection(void *cs);
__declspec(dllimport) void     __attribute__((ms_abi)) DeleteCriticalSection(void *cs);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateThread(void *attr, size_t stack, void *fn, void *param, uint32_t flags, uint32_t *tid);

/* USER32.DLL imports */
__declspec(dllimport) uint16_t __attribute__((ms_abi)) RegisterClassW(const WNDCLASSW64 *wc);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) UnregisterClassW(const uint16_t *cls, void *hinst);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateWindowExW(uint32_t ex, const uint16_t *cls, const uint16_t *title, uint32_t style, int32_t x, int32_t y, int32_t w, int32_t h, void *parent, void *menu, void *hinst, void *param);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) DestroyWindow(void *hwnd);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ShowWindow(void *hwnd, int32_t cmd);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) UpdateWindow(void *hwnd);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) GetMessageW(MSG64 *msg, void *hwnd, uint32_t minf, uint32_t maxf);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) TranslateMessage(const MSG64 *msg);
__declspec(dllimport) int64_t  __attribute__((ms_abi)) DispatchMessageW(const MSG64 *msg);
__declspec(dllimport) int64_t  __attribute__((ms_abi)) DefWindowProcW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);
__declspec(dllimport) void     __attribute__((ms_abi)) PostQuitMessage(int32_t code);
__declspec(dllimport) void *   __attribute__((ms_abi)) BeginPaint(void *hwnd, PAINTSTRUCT64 *ps);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) EndPaint(void *hwnd, const PAINTSTRUCT64 *ps);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) InvalidateRect(void *hwnd, const RECT64 *rc, int32_t erase);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) FillRect(void *hdc, const RECT64 *rc, void *hbr);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) GetClientRect(void *hwnd, RECT64 *rc);
__declspec(dllimport) void *   __attribute__((ms_abi)) LoadCursorW(void *hinst, const uint16_t *name);

/* GDI32.DLL imports */
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateSolidBrush(uint32_t cr);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) DeleteObject(void *obj);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) SetTextColor(void *hdc, uint32_t cr);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetBkMode(void *hdc, int32_t mode);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) TextOutW(void *hdc, int32_t x, int32_t y, const uint16_t *s, int32_t c);

/* UTF-16 static GUI strings */
static const uint16_t kClassName[]   = u"ApexM21WorkflowWnd";
static const uint16_t kWindowTitle[] = u"Auberon-OS M21 Integrated Workflow";
static const uint16_t kS0Line1[]     = u"M21 PASS: XXD.EXE -> PIPE -> FAT32";
static const uint16_t kS0Line2[]     = u"M21OUT=204B M21BIG=4352B REP=3X";
static const uint16_t kS1Line1[]     = u"M21 AUDIT: INJ=OK LEAKS=0 PRESS ESC";
static const uint16_t kS1Line2[]     = u"PFN=0 FILE=0 PIPE=0 PROC=0 GDI=0";
static const uint16_t kS1Line3[]     = u"INJ_CHILD=ERR2 INJ_FS=ERR29 BLK=OK";

static const uint8_t kM16ExpectedIn[M16_IN_LEN] =
    "Auberon-OS M16!\nUnmodified xxd \nRing3 CRT test.\n";
static const uint8_t kInjBaseline[M21_INJ_LEN] = "M21-INJ-SAFE-OK!";

/* Static BSS buffers (keeps stack frames tiny, zero chkstk needed) */
static uint8_t  g_M16Exp[M16_OUT_LEN + 4U];
static uint8_t  g_M21In[M21_IN_LEN + 4U];
static uint8_t  g_M21BigExp[M21_BIG_LEN + 4U];
static uint8_t  g_Capture[8192];
static uint8_t  g_ReadBack[8192];
static uint16_t g_HexLineW[40];

/* GUI state */
static volatile int32_t  g_State        = 0;
static volatile int32_t  g_WorkflowDone = 0;
static volatile uint32_t g_Painted0     = 0U;
static volatile uint32_t g_Painted1     = 0U;
static volatile uint32_t g_CreateCount  = 0U;
static volatile uint32_t g_DestroyCount = 0U;
static volatile uint32_t g_VkRetCount   = 0U;
static volatile uint32_t g_WmCharCount  = 0U;
static volatile uint32_t g_GdiError     = 0U;

/* Concurrent worker thread state (M17 integration, hardened in M22) */
static CRIT_SEC_BUF      g_WorkCs;
static volatile uint32_t g_WorkDone         = 0U;
static volatile uint32_t g_WorkFail         = 0U;
static volatile uint32_t g_WorkSum          = 0U;
static volatile uint32_t g_WorkIters        = 0U;
static volatile uint32_t g_WorkOverlapIters = 0U;
static volatile uint32_t g_ChildActive      = 0U;
static volatile uint32_t g_WorkerStop       = 0U;

static inline int64_t raw_syscall3(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = 0ULL;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret), "+r"(r10), "+r"(rdx), "+r"(r8), "+r"(r9)
        : "a"(num)
        : "rcx", "r11", "memory"
    );
    return ret;
}

static inline void cpu_relax(void) {
    __asm__ __volatile__ ("pause" ::: "memory");
}

static uint64_t query_proc_info(uint64_t kind, uint64_t arg) {
    uint64_t val = 0ULL;
    (void)raw_syscall3(SYSCALL64_QUERY_PROC_INFO, kind, arg, (uint64_t)(uintptr_t)&val);
    return val;
}

static void zero_bytes(void *p, size_t n) {
    volatile uint8_t *b = (volatile uint8_t *)p;
    for (size_t i = 0; i < n; ++i) b[i] = 0U;
}

static int bytes_eq(const uint8_t *a, const uint8_t *b, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

static void write_str(const char *s) {
    void *h = GetStdHandle(STD_OUTPUT_HANDLE);
    uint32_t len = 0U;
    while (s[len]) len++;
    uint32_t w = 0U;
    (void)WriteConsoleA(h, s, len, &w, NULL_PTR);
}

static void write_u64(uint64_t v) {
    char rev[24];
    char out[24];
    uint32_t n = 0U;
    if (v == 0ULL) {
        write_str("0");
        return;
    }
    while (v > 0ULL && n < sizeof(rev)) {
        rev[n++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    for (uint32_t i = 0; i < n; ++i) out[i] = rev[n - 1U - i];
    out[n] = '\0';
    write_str(out);
}

static void fail_exit(const char *msg, uint32_t code) {
    uint32_t saved_err = GetLastError();
    write_str("[EXTM21] FAIL: ");
    write_str(msg);
    write_str(" (code=");
    write_u64(code);
    write_str(", err=");
    write_u64(saved_err);
    write_str(")\n");
    ExitProcess(code);
}

static int str_contains(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return 0;
    for (uint32_t i = 0; hay[i]; ++i) {
        uint32_t j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (!needle[j]) return 1;
    }
    return 0;
}

static uint32_t compute_checksum(const uint8_t *buf, uint32_t n) {
    uint32_t h = 2166136261U;
    for (uint32_t i = 0; i < n; ++i) {
        h ^= (uint32_t)buf[i];
        h *= 16777619U;
    }
    return h;
}

static void format_xxd_exact(const uint8_t *in, uint32_t in_len, uint8_t *out) {
    static const char hx[] = "0123456789abcdef";
    uint32_t pos = 0U;
    for (uint32_t off = 0U; off < in_len; off += 16U) {
        for (int s = 28; s >= 0; s -= 4) {
            out[pos++] = (uint8_t)hx[(off >> (uint32_t)s) & 0xFU];
        }
        out[pos++] = ':';
        out[pos++] = ' ';
        for (uint32_t i = 0U; i < 16U; i += 2U) {
            uint8_t b0 = in[off + i];
            uint8_t b1 = in[off + i + 1U];
            out[pos++] = (uint8_t)hx[b0 >> 4];
            out[pos++] = (uint8_t)hx[b0 & 0xFU];
            out[pos++] = (uint8_t)hx[b1 >> 4];
            out[pos++] = (uint8_t)hx[b1 & 0xFU];
            out[pos++] = ' ';
        }
        out[pos++] = ' ';
        for (uint32_t i = 0U; i < 16U; ++i) {
            uint8_t b = in[off + i];
            out[pos++] = (b >= 0x20U && b <= 0x7EU) ? b : (uint8_t)'.';
        }
        out[pos++] = '\n';
    }
    out[pos] = '\0';
}

static void build_expected_buffers(void) {
    /* Deterministic 1,024-byte M21IN.BIN: 64 lines of "M21R00_APEX_OK!\n" */
    static const char kTmpl[16] = "M21R00_APEX_OK!\n";
    for (uint32_t line = 0U; line < M21_IN_LINES; ++line) {
        uint8_t *dst = g_M21In + (line * 16U);
        for (uint32_t k = 0U; k < 16U; ++k) dst[k] = (uint8_t)kTmpl[k];
        dst[4] = (uint8_t)('0' + (line / 10U));
        dst[5] = (uint8_t)('0' + (line % 10U));
    }
    format_xxd_exact(kM16ExpectedIn, M16_IN_LEN, g_M16Exp);
    format_xxd_exact(g_M21In, M21_IN_LEN, g_M21BigExp);
}

static int write_whole_file(const char *path, const uint8_t *data, uint32_t len) {
    void *h = CreateFileA(path, GENERIC_WRITE, 0U, NULL_PTR, CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL, NULL_PTR);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint32_t off = 0U;
    while (off < len) {
        uint32_t chunk = len - off;
        if (chunk > 2048U) chunk = 2048U;
        uint32_t wr = 0U;
        if (!WriteFile(h, data + off, chunk, &wr, NULL_PTR) || wr != chunk) {
            CloseHandle(h);
            return 0;
        }
        off += wr;
    }
    return CloseHandle(h) ? 1 : 0;
}

static int verify_file_exact(const char *path, const uint8_t *expected, uint32_t exp_len) {
    void *h = CreateFileA(path, GENERIC_READ, 0U, NULL_PTR, OPEN_EXISTING,
                          FILE_ATTRIBUTE_NORMAL, NULL_PTR);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint32_t total = 0U;
    for (;;) {
        uint32_t cap = (uint32_t)sizeof(g_ReadBack) - total;
        if (cap == 0U) {
            uint8_t extra = 0U;
            uint32_t got_e = 0U;
            if (ReadFile(h, &extra, 1U, &got_e, NULL_PTR) && got_e > 0U) {
                CloseHandle(h);
                return 0;
            }
            break;
        }
        uint32_t req = (cap > 1024U) ? 1024U : cap;
        uint32_t got = 0U;
        if (!ReadFile(h, g_ReadBack + total, req, &got, NULL_PTR)) {
            CloseHandle(h);
            return 0;
        }
        if (got == 0U) break;
        total += got;
    }
    if (!CloseHandle(h)) return 0;
    if (total != exp_len) return 0;
    return bytes_eq(g_ReadBack, expected, exp_len);
}

static int spawn_xxd_capture(char *cmdline, uint32_t chunk_sz,
                             int wait_worker_overlap, int require_backpressure,
                             uint32_t *out_len, uint32_t *out_exit,
                             uint64_t *out_blk_wr, uint64_t *out_blk_rd) {
    SEC_ATTR64 sa;
    zero_bytes(&sa, sizeof(sa));
    sa.nLength        = (uint32_t)sizeof(sa);
    sa.bInheritHandle = 1;

    void *hRd = NULL_PTR;
    void *hWr = NULL_PTR;
    if (!CreatePipe(&hRd, &hWr, &sa, 0U)) return 0;
    if (GetFileType(hRd) != FILE_TYPE_PIPE || GetFileType(hWr) != FILE_TYPE_PIPE) {
        CloseHandle(hRd);
        CloseHandle(hWr);
        return 0;
    }
    if (!SetHandleInformation(hRd, HANDLE_FLAG_INHERIT, 0U)) {
        CloseHandle(hRd);
        CloseHandle(hWr);
        return 0;
    }

    SI64A si;
    PI64  pi;
    zero_bytes(&si, sizeof(si));
    zero_bytes(&pi, sizeof(pi));
    si.cb         = (uint32_t)sizeof(si);
    si.dwFlags    = STARTF_USESTDHANDLES;
    si.hStdOutput = hWr;
    si.hStdError  = GetStdHandle(STD_ERROR_HANDLE);

    if (!CreateProcessA("\\APEX\\XXD.EXE", cmdline, NULL_PTR, NULL_PTR, 1, 0U,
                        NULL_PTR, NULL_PTR, &si, &pi)) {
        CloseHandle(hRd);
        CloseHandle(hWr);
        return 0;
    }

    if (!CloseHandle(hWr)) {
        CloseHandle(hRd);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }

    /*
     * Hold off draining hRd until explicit backpressure (BlockWriteCount > 0)
     * and, when requested, concurrent worker heap/lock overlap iterations are
     * both observed while XXD.EXE is still running (STILL_ACTIVE).
     * Because the child emits 4,352 B into a 2,048 B kernel pipe buffer and
     * the worker thread never touches the pipe, round-robin IRQ0 preemption
     * guarantees deadlock-free progress across parent, worker, and child.
     */
    if (wait_worker_overlap) {
        g_ChildActive = 1U;
    }
    if (wait_worker_overlap || require_backpressure) {
        for (;;) {
            int bp_ok = !require_backpressure ||
                        (query_proc_info(APEX64_PROC_INFO_PIPE_BLK_WR, (uint64_t)(uintptr_t)hRd) > 0ULL);
            int ov_ok = !wait_worker_overlap ||
                        (g_WorkOverlapIters >= M21_MIN_OVERLAP_ITERS);
            if (bp_ok && ov_ok) {
                break;
            }
            if (wait_worker_overlap && g_WorkFail != 0U) {
                g_ChildActive = 0U;
                CloseHandle(hRd);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                return 0;
            }
            uint32_t poll_ex = STILL_ACTIVE_CODE;
            if (!GetExitCodeProcess(pi.hProcess, &poll_ex) || poll_ex != STILL_ACTIVE_CODE) {
                break;
            }
            for (uint32_t sp = 0U; sp < 64U; ++sp) {
                cpu_relax();
            }
        }
    }

    uint32_t total = 0U;
    for (;;) {
        uint32_t cap = (uint32_t)(sizeof(g_Capture) - 1U) - total;
        uint32_t req = (cap < chunk_sz) ? cap : chunk_sz;
        if (req == 0U) {
            uint8_t sink[16];
            uint32_t got_s = 0U;
            if (!ReadFile(hRd, sink, sizeof(sink), &got_s, NULL_PTR)) {
                if (GetLastError() == ERROR_BROKEN_PIPE && got_s == 0U) break;
                if (wait_worker_overlap) g_ChildActive = 0U;
                CloseHandle(hRd);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                return 0;
            }
            continue;
        }
        uint32_t got = 0U;
        if (!ReadFile(hRd, g_Capture + total, req, &got, NULL_PTR)) {
            if (GetLastError() == ERROR_BROKEN_PIPE && got == 0U) break;
            if (wait_worker_overlap) g_ChildActive = 0U;
            CloseHandle(hRd);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return 0;
        }
        total += got;
    }
    g_Capture[total] = 0U;
    if (wait_worker_overlap) {
        g_ChildActive = 0U;
    }

    uint64_t blk_wr = query_proc_info(APEX64_PROC_INFO_PIPE_BLK_WR, (uint64_t)(uintptr_t)hRd);
    uint64_t blk_rd = query_proc_info(APEX64_PROC_INFO_PIPE_BLK_RD, (uint64_t)(uintptr_t)hRd);
    if (!CloseHandle(hRd)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }

    (void)WaitForSingleObject(pi.hProcess, INFINITE);
    uint32_t ex = 0xFFFFFFFFU;
    int32_t got_ex = GetExitCodeProcess(pi.hProcess, &ex);
    int32_t c_thr = CloseHandle(pi.hThread);
    int32_t c_prc = CloseHandle(pi.hProcess);
    if (!got_ex || !c_thr || !c_prc) return 0;

    if (out_len)    *out_len    = total;
    if (out_exit)   *out_exit   = ex;
    if (out_blk_wr) *out_blk_wr = blk_wr;
    if (out_blk_rd) *out_blk_rd = blk_rd;
    return 1;
}

static uint32_t __attribute__((ms_abi)) concurrent_worker_fn(void *param) {
    (void)param;
    void *heap = GetProcessHeap();
    if (!heap) {
        g_WorkFail = 1U;
        g_WorkDone = 1U;
        return 1U;
    }
    uint32_t i = 0U;
    while (!g_WorkerStop || i < M21_MIN_WORKER_ITERS) {
        uint32_t sz = 64U + ((i & 7U) * 32U);
        uint8_t *blk = (uint8_t *)HeapAlloc(heap, HEAP_ZERO_MEMORY, sz);
        if (!blk) {
            g_WorkFail = 2U;
            g_WorkDone = 1U;
            return 2U;
        }
        for (uint32_t k = 0U; k < sz; ++k) blk[k] = (uint8_t)((i + k) & 0xFFU);
        EnterCriticalSection(&g_WorkCs);
        g_WorkSum ^= compute_checksum(blk, sz);
        if (g_ChildActive) {
            g_WorkOverlapIters++;
        }
        g_WorkIters++;
        LeaveCriticalSection(&g_WorkCs);
        if (!HeapFree(heap, 0U, blk)) {
            g_WorkFail = 3U;
            g_WorkDone = 1U;
            return 3U;
        }
        i++;
        if (i >= M21_MIN_WORKER_ITERS && g_WorkOverlapIters >= 16U) {
            for (uint32_t sp = 0U; sp < 128U; ++sp) {
                cpu_relax();
            }
        }
    }
    uint32_t fix_sum = compute_checksum(kM16ExpectedIn, M16_IN_LEN);
    EnterCriticalSection(&g_WorkCs);
    g_WorkSum ^= fix_sum;
    LeaveCriticalSection(&g_WorkCs);
    g_WorkDone = 1U;
    return 0U;
}

static void fill_rect_solid(void *hdc, int32_t l, int32_t t, int32_t r, int32_t b, uint32_t cr, uint32_t err_tag) {
    void *br = CreateSolidBrush(cr);
    if (!br) {
        g_GdiError = err_tag;
        return;
    }
    RECT64 rc;
    rc.left   = l;
    rc.top    = t;
    rc.right  = r;
    rc.bottom = b;
    if (!FillRect(hdc, &rc, br)) g_GdiError = err_tag + 10U;
    if (!DeleteObject(br))       g_GdiError = err_tag + 20U;
}

static int64_t __attribute__((ms_abi)) m21_wnd_proc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    switch (msg) {
        case WM_CREATE:
            g_CreateCount++;
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT64 ps;
            zero_bytes(&ps, sizeof(ps));
            void *hdc = BeginPaint(hwnd, &ps);
            if (!hdc) {
                g_GdiError = 1U;
                return 0;
            }
            RECT64 cli;
            zero_bytes(&cli, sizeof(cli));
            if (!GetClientRect(hwnd, &cli) || cli.right != 588 || cli.bottom != 387) {
                g_GdiError = 2U;
            }

            if (g_State == 0) {
                fill_rect_solid(hdc, 0, 0, 588, 387, RGB_CR(0x16, 0x22, 0x38), 3U);
                fill_rect_solid(hdc, 24, 24, 564, 116, RGB_CR(0x18, 0xA8, 0x58), 4U);
                fill_rect_solid(hdc, 24, 140, 276, 232, RGB_CR(0x20, 0xC0, 0xD8), 5U);
                fill_rect_solid(hdc, 312, 140, 564, 232, RGB_CR(0xE8, 0xB0, 0x18), 6U);
            } else {
                fill_rect_solid(hdc, 0, 0, 588, 387, RGB_CR(0x14, 0x2E, 0x28), 3U);
                fill_rect_solid(hdc, 24, 24, 564, 116, RGB_CR(0x28, 0x68, 0xE0), 4U);
                fill_rect_solid(hdc, 24, 140, 276, 232, RGB_CR(0x98, 0x48, 0xE8), 5U);
                fill_rect_solid(hdc, 312, 140, 564, 232, RGB_CR(0xE8, 0x58, 0x38), 6U);
            }

            (void)SetBkMode(hdc, TRANSPARENT_MODE);
            (void)SetTextColor(hdc, RGB_CR(0xFF, 0xFF, 0xFF));
            if (g_State == 0) {
                if (!TextOutW(hdc, 36, 260, kS0Line1, 34))   g_GdiError = 31U;
                if (!TextOutW(hdc, 36, 292, kS0Line2, 31))   g_GdiError = 32U;
                if (!TextOutW(hdc, 36, 324, g_HexLineW, 34)) g_GdiError = 33U;
            } else {
                if (!TextOutW(hdc, 36, 260, kS1Line1, 35))   g_GdiError = 34U;
                if (!TextOutW(hdc, 36, 292, kS1Line2, 32))   g_GdiError = 35U;
                if (!TextOutW(hdc, 36, 324, kS1Line3, 34))   g_GdiError = 36U;
            }

            if (!EndPaint(hwnd, &ps)) g_GdiError = 37U;

            if (g_WorkflowDone) {
                if (g_State == 0 && !g_Painted0) {
                    g_Painted0 = 1U;
                    write_str("[M21_PAINTED] frame=1 state=0 out=204 big=4352 rep=3 client=588x387\n");
                } else if (g_State == 1 && !g_Painted1) {
                    g_Painted1 = 1U;
                    write_str("[M21_INPUT_ACK] frame=2 state=1 vk=0x0D\n");
                }
            }
            return 0;
        }

        case WM_KEYDOWN:
            if ((wp & 0xFFULL) == VK_RETURN && g_State == 0) {
                g_VkRetCount++;
                g_State = 1;
                (void)InvalidateRect(hwnd, NULL_PTR, 1);
            } else if ((wp & 0xFFULL) == VK_ESCAPE) {
                (void)DestroyWindow(hwnd);
            }
            return 0;

        case WM_CHAR:
            if (wp == (uint64_t)'\r') {
                g_WmCharCount++;
            }
            return 0;

        case WM_CLOSE:
            (void)DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            g_DestroyCount++;
            PostQuitMessage(0);
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static void assert_zero_handles(const char *tag, uint32_t code_base) {
    uint64_t f  = query_proc_info(APEX64_PROC_INFO_OPEN_FILES, 0ULL);
    uint64_t pi = query_proc_info(APEX64_PROC_INFO_ACTIVE_PIPES, 0ULL);
    uint64_t pr = query_proc_info(APEX64_PROC_INFO_ACTIVE_PROCS, 0ULL);
    if (f != 0ULL || pi != 0ULL || pr != 0ULL) {
        write_str("[EXTM21] FAIL handle leak at ");
        write_str(tag);
        write_str(" files="); write_u64(f);
        write_str(" pipes="); write_u64(pi);
        write_str(" procs="); write_u64(pr);
        write_str("\n");
        ExitProcess(code_base);
    }
}

void __attribute__((ms_abi)) WinMainCRTStartup(void) {
    build_expected_buffers();

    char *cmdline = GetCommandLineA();
    if (str_contains(cmdline, "--verify-persist")) {
        uint64_t pfn_b = query_proc_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
        if (!verify_file_exact("\\APEX\\M21OUT.TXT", g_M16Exp, M16_OUT_LEN)) {
            fail_exit("persist M21OUT.TXT mismatch", 81U);
        }
        if (!verify_file_exact("\\APEX\\M21BIG.TXT", g_M21BigExp, M21_BIG_LEN)) {
            fail_exit("persist M21BIG.TXT mismatch", 82U);
        }
        if (!verify_file_exact("\\APEX\\M21IN.BIN", g_M21In, M21_IN_LEN)) {
            fail_exit("persist M21IN.BIN mismatch", 83U);
        }
        if (!verify_file_exact("\\APEX\\M21INJ.TXT", kInjBaseline, M21_INJ_LEN)) {
            fail_exit("persist M21INJ.TXT mismatch", 84U);
        }
        assert_zero_handles("persist", 85U);
        uint64_t pfn_a = query_proc_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
        if (pfn_a != pfn_b) {
            fail_exit("persist PFN leak", 86U);
        }
        write_str("[EXTM21_PERSIST] Fresh-boot XXD workflow persistence PASS (M21OUT=204B, M21BIG=4352B, M21IN=1024B, M21INJ=16B)\n");
        ExitProcess(0U);
    }

    /* 0. Verify kernel anonymous pipe buffer size is strictly smaller than M21_BIG_LEN */
    uint64_t pipe_bufsz = query_proc_info(APEX64_PROC_INFO_PIPE_BUFSZ, 0ULL);
    if (pipe_bufsz == 0ULL || (uint64_t)M21_BIG_LEN <= pipe_bufsz) {
        fail_exit("pipe buffer size invariant violated", 11U);
    }

    /* 1. Verify input fixture \APEX\M16FIX.TXT on FAT32 and seed deterministic \APEX\M21IN.BIN */
    if (!verify_file_exact("\\APEX\\M16FIX.TXT", kM16ExpectedIn, M16_IN_LEN)) {
        fail_exit("read M16FIX.TXT mismatch", 1U);
    }
    if (!write_whole_file("\\APEX\\M21IN.BIN", g_M21In, M21_IN_LEN)) {
        fail_exit("write M21IN.BIN failed", 2U);
    }
    if (!verify_file_exact("\\APEX\\M21IN.BIN", g_M21In, M21_IN_LEN)) {
        fail_exit("readback M21IN.BIN mismatch", 3U);
    }

    /* 2. Register & create Ring 3 GUI window BEFORE spawning children (proves parent window survives child exit) */
    WNDCLASSW64 wc;
    zero_bytes(&wc, sizeof(wc));
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = m21_wnd_proc;
    wc.hCursor       = LoadCursorW(NULL_PTR, IDC_ARROW_VAL);
    wc.lpszClassName = kClassName;
    if (!RegisterClassW(&wc)) {
        fail_exit("RegisterClassW failed", 4U);
    }

    void *hwnd = CreateWindowExW(
        0U, kClassName, kWindowTitle, WS_OVERLAPPEDWINDOW,
        100, 80, 600, 420,
        NULL_PTR, NULL_PTR, NULL_PTR, NULL_PTR
    );
    if (!hwnd || g_CreateCount != 1U) {
        fail_exit("CreateWindowExW failed", 5U);
    }

    /*
     * 3. Concurrent M17 worker thread (CRITICAL_SECTION + Process Heap) forced to
     *    overlap with live dual-CR3 XXD.EXE \APEX\M21IN.BIN (4,352 B > 2,048 B pipe)
     *    while the child is actively hitting kernel pipe write backpressure.
     */
    g_WorkDone         = 0U;
    g_WorkFail         = 0U;
    g_WorkSum          = 0U;
    g_WorkIters        = 0U;
    g_WorkOverlapIters = 0U;
    g_ChildActive      = 0U;
    g_WorkerStop       = 0U;

    uint64_t xcr3_before = query_proc_info(APEX64_PROC_INFO_XCR3_SWITCH, 0ULL);
    InitializeCriticalSection(&g_WorkCs);
    void *hWork = CreateThread(NULL_PTR, 0x8000U, (void *)(uintptr_t)concurrent_worker_fn, NULL_PTR, 0U, NULL_PTR);
    if (!hWork) {
        fail_exit("CreateThread failed", 6U);
    }

    uint32_t warm_len = 0U, warm_ex = 0xFFFFFFFFU;
    uint64_t warm_blk_wr = 0ULL, warm_blk_rd = 0ULL;
    char cmd_big_warm[] = "XXD.EXE \\APEX\\M21IN.BIN";
    if (!spawn_xxd_capture(cmd_big_warm, 64U, 1, 1,
                           &warm_len, &warm_ex, &warm_blk_wr, &warm_blk_rd) ||
        warm_ex != 0U || warm_len != M21_BIG_LEN || !bytes_eq(g_Capture, g_M21BigExp, M21_BIG_LEN)) {
        g_WorkerStop = 1U;
        fail_exit("concurrent XXD.EXE M21IN.BIN overlap run failed", 7U);
    }
    if (warm_blk_wr == 0ULL) {
        g_WorkerStop = 1U;
        fail_exit("concurrent XXD.EXE M21IN.BIN did not trigger pipe backpressure", 12U);
    }
    if (g_WorkOverlapIters < M21_MIN_OVERLAP_ITERS) {
        g_WorkerStop = 1U;
        fail_exit("worker/child overlap count below threshold", 13U);
    }

    g_WorkerStop = 1U;
    if (WaitForSingleObject(hWork, INFINITE) != 0U) {
        fail_exit("WaitForSingleObject worker failed", 8U);
    }
    if (!CloseHandle(hWork)) {
        fail_exit("CloseHandle worker failed", 8U);
    }
    if (CloseHandle(hWork) != 0) {
        fail_exit("double CloseHandle worker succeeded", 8U);
    }
    DeleteCriticalSection(&g_WorkCs);
    if (!g_WorkDone || g_WorkFail != 0U || g_WorkSum == 0U || g_WorkIters < M21_MIN_WORKER_ITERS) {
        fail_exit("worker thread failed", 9U);
    }

    /* Snapshot steady-state baseline after one-time heap initialization and worker exit */
    assert_zero_handles("post-worker", 10U);
    uint64_t pfn_steady   = query_proc_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
    uint64_t total_blk_wr = warm_blk_wr;
    uint64_t total_blk_rd = warm_blk_rd;
    uint64_t repeat_big_blk_wr = 0ULL;

    /* 4. Repeat full integrated workflow 3x with strict per-iteration backpressure & 0-leak verification */
    for (uint32_t iter = 0U; iter < M21_REPEAT_COUNT; ++iter) {
        uint32_t cap_len = 0U, ch_ex = 0xFFFFFFFFU;
        uint64_t blk_wr = 0ULL, blk_rd = 0ULL;
        char cmd_small[] = "XXD.EXE \\APEX\\M16FIX.TXT";
        if (!spawn_xxd_capture(cmd_small, 128U, 0, 0, &cap_len, &ch_ex, &blk_wr, &blk_rd)) {
            fail_exit("spawn XXD M16FIX failed", 20U + iter);
        }
        if (ch_ex != 0U || cap_len != M16_OUT_LEN || !bytes_eq(g_Capture, g_M16Exp, M16_OUT_LEN)) {
            fail_exit("XXD M16FIX output mismatch", 24U + iter);
        }
        total_blk_wr += blk_wr;
        total_blk_rd += blk_rd;

        /* Capture first 34 live ASCII bytes of XXD.EXE output into UTF-16 summary line */
        for (uint32_t k = 0U; k < 34U; ++k) {
            g_HexLineW[k] = (uint16_t)g_Capture[k];
        }
        g_HexLineW[34] = 0U;

        if (!write_whole_file("\\APEX\\M21OUT.TXT", g_Capture, cap_len)) {
            fail_exit("write M21OUT.TXT failed", 28U + iter);
        }
        if (!verify_file_exact("\\APEX\\M21OUT.TXT", g_M16Exp, M16_OUT_LEN)) {
            fail_exit("readback M21OUT.TXT mismatch", 32U + iter);
        }

        /* Large input (>2048B pipe buffer + >4096B FAT32 cluster boundary): assert backpressure */
        cap_len = 0U; ch_ex = 0xFFFFFFFFU; blk_wr = 0ULL; blk_rd = 0ULL;
        char cmd_big[] = "XXD.EXE \\APEX\\M21IN.BIN";
        if (!spawn_xxd_capture(cmd_big, 256U, 0, 1, &cap_len, &ch_ex, &blk_wr, &blk_rd)) {
            fail_exit("spawn XXD M21IN.BIN failed", 36U + iter);
        }
        if (ch_ex != 0U || cap_len != M21_BIG_LEN || !bytes_eq(g_Capture, g_M21BigExp, M21_BIG_LEN)) {
            fail_exit("XXD M21IN.BIN output mismatch", 40U + iter);
        }
        if (blk_wr == 0ULL) {
            fail_exit("repeat XXD M21IN.BIN missing pipe backpressure", 43U);
        }
        total_blk_wr += blk_wr;
        total_blk_rd += blk_rd;
        repeat_big_blk_wr += blk_wr;

        if (!write_whole_file("\\APEX\\M21BIG.TXT", g_Capture, cap_len)) {
            fail_exit("write M21BIG.TXT failed", 44U + iter);
        }
        if (!verify_file_exact("\\APEX\\M21BIG.TXT", g_M21BigExp, M21_BIG_LEN)) {
            fail_exit("readback M21BIG.TXT mismatch", 48U + iter);
        }

        assert_zero_handles("repeat-iter", 52U + iter);
        uint64_t pfn_now = query_proc_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
        if (pfn_now != pfn_steady) {
            write_str("[EXTM21] FAIL PFN leak iter="); write_u64(iter + 1U);
            write_str(" pfn="); write_u64(pfn_steady);
            write_str("->"); write_u64(pfn_now);
            write_str("\n");
            ExitProcess(56U + iter);
        }
    }
    if (repeat_big_blk_wr < (uint64_t)M21_REPEAT_COUNT) {
        fail_exit("aggregate repeat pipe backpressure too low", 59U);
    }

    /* 5a. Injected failure check: missing child executable */
    {
        SEC_ATTR64 sa;
        zero_bytes(&sa, sizeof(sa));
        sa.nLength = (uint32_t)sizeof(sa);
        sa.bInheritHandle = 1;
        void *hRd = NULL_PTR, *hWr = NULL_PTR;
        if (!CreatePipe(&hRd, &hWr, &sa, 0U)) {
            fail_exit("inj child pipe failed", 60U);
        }
        SI64A si; PI64 pi;
        zero_bytes(&si, sizeof(si));
        zero_bytes(&pi, sizeof(pi));
        si.cb = (uint32_t)sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = hWr;
        char cmd_miss[] = "NO_SUCH.EXE";
        int32_t ok = CreateProcessA("\\APEX\\NO_SUCH.EXE", cmd_miss, NULL_PTR, NULL_PTR,
                                    1, 0U, NULL_PTR, NULL_PTR, &si, &pi);
        uint32_t miss_err = GetLastError();
        CloseHandle(hRd);
        CloseHandle(hWr);
        if (ok != 0 || miss_err != ERROR_FILE_NOT_FOUND) {
            fail_exit("missing child did not return ERROR_FILE_NOT_FOUND", 61U);
        }
        assert_zero_handles("post-inj-child", 62U);
    }

    /* 5b. Injected failure check: FAT32 sector write fault rollback */
    if (!write_whole_file("\\APEX\\M21INJ.TXT", kInjBaseline, M21_INJ_LEN)) {
        fail_exit("seed M21INJ.TXT failed", 63U);
    }
    {
        void *hInj = CreateFileA("\\APEX\\M21INJ.TXT", GENERIC_WRITE, 0U, NULL_PTR,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL_PTR);
        if (hInj == INVALID_HANDLE_VALUE) {
            fail_exit("reopen M21INJ.TXT failed", 64U);
        }
        (void)raw_syscall3(SYSCALL64_FS_INJECT_FAIL, 1ULL, 0ULL, 0ULL);
        uint32_t wInj = 0U;
        int32_t inj_rc = WriteFile(hInj, g_M21BigExp, M21_BIG_LEN, &wInj, NULL_PTR);
        uint32_t inj_err = GetLastError();
        (void)raw_syscall3(SYSCALL64_FS_INJECT_FAIL, 0ULL, 0ULL, 0ULL);
        (void)CloseHandle(hInj);
        if (inj_rc != 0 || inj_err != ERROR_WRITE_FAULT) {
            fail_exit("injected FS failure did not return ERROR_WRITE_FAULT", 65U);
        }
    }
    if (!verify_file_exact("\\APEX\\M21INJ.TXT", kInjBaseline, M21_INJ_LEN)) {
        fail_exit("M21INJ.TXT corrupted after injected fault", 66U);
    }
    if (!verify_file_exact("\\APEX\\M21OUT.TXT", g_M16Exp, M16_OUT_LEN)) {
        fail_exit("M21OUT.TXT corrupted after injected fault", 67U);
    }
    if (!verify_file_exact("\\APEX\\M21BIG.TXT", g_M21BigExp, M21_BIG_LEN)) {
        fail_exit("M21BIG.TXT corrupted after injected fault", 68U);
    }
    assert_zero_handles("post-inj-fs", 69U);
    uint64_t pfn_post_inj = query_proc_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
    if (pfn_post_inj != pfn_steady) {
        fail_exit("PFN leak after injected fault", 70U);
    }

    uint64_t xcr3_after = query_proc_info(APEX64_PROC_INFO_XCR3_SWITCH, 0ULL);
    uint64_t xcr3_delta = xcr3_after - xcr3_before;
    if (xcr3_delta < 7ULL) {
        fail_exit("insufficient cross-CR3 switches", 71U);
    }

    /* 6. Present Ring 3 GUI summary window and run pure Ring 3 message pump */
    g_WorkflowDone = 1;
    (void)ShowWindow(hwnd, SW_SHOW);
    (void)InvalidateRect(hwnd, NULL_PTR, 1);
    (void)UpdateWindow(hwnd);

    MSG64 msg;
    zero_bytes(&msg, sizeof(msg));
    while (GetMessageW(&msg, NULL_PTR, 0U, 0U) > 0) {
        (void)TranslateMessage(&msg);
        (void)DispatchMessageW(&msg);
    }

    if (!UnregisterClassW(kClassName, NULL_PTR)) {
        fail_exit("UnregisterClassW failed", 72U);
    }

    if (g_GdiError != 0U || !g_Painted0 || !g_Painted1 ||
        g_VkRetCount != 1U || g_WmCharCount != 1U || g_DestroyCount != 1U || msg.wParam != 0ULL) {
        fail_exit("GUI lifecycle assertion failed", 73U);
    }

    APEX64_GUI_STATS gstats;
    zero_bytes(&gstats, sizeof(gstats));
    if (raw_syscall3(SYSCALL64_GDI_QUERY_STATS, (uint64_t)(uintptr_t)&gstats, 0ULL, 0ULL) != 0) {
        fail_exit("GDI stats syscall failed", 74U);
    }
    if (gstats.ActiveWindows != 0U || gstats.ActiveBrushes != 0U || gstats.ActiveDcs != 0U) {
        fail_exit("GUI resource leak detected", 75U);
    }

    assert_zero_handles("final", 76U);
    uint64_t pfn_final = query_proc_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
    if (pfn_final != pfn_steady) {
        fail_exit("final PFN mismatch", 77U);
    }

    write_str("[EXTM21] Telemetry: rep=3 overlap=");
    write_u64((uint64_t)g_WorkOverlapIters);
    write_str(" work_iters=");
    write_u64((uint64_t)g_WorkIters);
    write_str(" xcr3_delta=");
    write_u64(xcr3_delta);
    write_str(" pipe_buf=");
    write_u64(pipe_bufsz);
    write_str(" blk_wr=");
    write_u64(total_blk_wr);
    write_str(" blk_rd=");
    write_u64(total_blk_rd);
    write_str(" pfn=");
    write_u64(pfn_steady);
    write_str("->");
    write_u64(pfn_final);
    write_str(" files=0 pipes=0 procs=0 win=0 gdi=0 dc=0\n");
    write_str("[EXTM21] Integrated workflow PASS (xxd=204B+4352B, fat32=OK, thread=OK, repeat=3x, inj_child=ERR2, inj_fs=ERR29, gui=OK, leaks=0)\n");
    ExitProcess(0U);
}
