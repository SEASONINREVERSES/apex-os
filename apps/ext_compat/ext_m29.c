/*
 * apps/ext_compat/ext_m29.c — Milestone 29 (v0.4.0) Release Hardening Suite
 *
 * Exercises negative paths, invalid handles & user pointers at supported
 * Win32/syscall boundaries, utility error handling, pipe closure/EOF,
 * child leak-on-exit reclamation, faulting-child isolation, repeated
 * launch/operation/teardown cycles, and cold-boot sentinel integrity.
 *
 * Modes:
 *   (default)          : full 6-group release hardening suite (writes C:\M29\SENTINEL.TXT)
 *   --verify-persist   : cold-boot verification of C:\M29\SENTINEL.TXT & absent temps
 *
 * Built with upstream MinGW-w64 (-nostdlib -fno-builtin). Zero new DLL exports.
 */
#include <stddef.h>
#include <stdint.h>

#define STD_OUTPUT_HANDLE         0xFFFFFFF5U
#define INVALID_HANDLE_VALUE      ((void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL)
#define INVALID_FILE_ATTRIBUTES   0xFFFFFFFFU
#define WAIT_OBJECT_0             0x00000000U
#define WAIT_FAILED               0xFFFFFFFFU
#define STARTF_USESTDHANDLES      0x00000100U
#define HANDLE_FLAG_INHERIT       0x00000001U

#define GENERIC_READ              0x80000000U
#define GENERIC_WRITE             0x40000000U
#define FILE_SHARE_READ           0x00000001U
#define CREATE_ALWAYS             2U
#define OPEN_EXISTING             3U
#define FILE_ATTRIBUTE_NORMAL     0x00000080U

#define MEM_COMMIT                0x00001000U
#define MEM_RESERVE               0x00002000U
#define MEM_RELEASE               0x00008000U
#define PAGE_READWRITE            0x04U
#define PAGE_EXECUTE_READWRITE    0x40U

#define ERROR_FILE_NOT_FOUND      2U
#define ERROR_PATH_NOT_FOUND      3U
#define ERROR_INVALID_HANDLE      6U
#define ERROR_NOT_SUPPORTED       50U
#define ERROR_INVALID_PARAMETER   87U
#define ERROR_BROKEN_PIPE         109U
#define ERROR_ALREADY_EXISTS      183U
#define ERROR_NOACCESS            998U
#define ERROR_INVALID_WND_HANDLE  1400U

#define STATUS_ACCESS_VIOLATION_U32 0xC0000005U

#define BI_RGB                    0U
#define DIB_RGB_COLORS            0U

/* Raw read-only diagnostic/boundary syscall ordinals (matching apex_arch64.h) */
#define SYSCALL64_OPEN_FILE        0x0011ULL
#define SYSCALL64_QUERY_PROC_INFO  0x001DULL
#define SYSCALL64_GDI_QUERY_STATS  0x1015ULL

#define PROC_INFO_ACTIVE_PFN       0ULL
#define PROC_INFO_OPEN_FILES       6ULL
#define PROC_INFO_ACTIVE_PIPES     7ULL
#define PROC_INFO_ACTIVE_PROCS     8ULL
#define PROC_INFO_ACTIVE_SYNC      9ULL
#define PROC_INFO_ACTIVE_FINDS     13ULL

#define BAD_KVA_TEXT  0xFFFFFFFF80100000ULL
#define BAD_KVA_DMAP  0xFFFF800000001000ULL
#define BAD_UVA_UNMAP 0x0000000000001000ULL

#define EXPECTED_MD_LEN  4915U
#define EXPECTED_MD_CRC  0x62410B5EU
#define EXPECTED_XXD_LEN 204U

static const char SENTINEL_DATA[65] =
    "APEX-OS-V0.4.0-M29-SENTINEL-0123456789ABCDEF-DO-NOT-CORRUPT-END\n";
#define SENTINEL_LEN 64U

typedef struct _M29_SA {
    uint32_t nLength;
    uint32_t pad0;
    void    *lpSecurityDescriptor;
    int32_t  bInheritHandle;
    uint32_t pad1;
} M29_SA;

typedef struct _M29_SI {
    uint32_t cb;
    uint32_t pad0;
    char    *lpReserved;
    char    *lpDesktop;
    char    *lpTitle;
    uint32_t dwX, dwY, dwXSize, dwYSize;
    uint32_t dwXCountChars, dwYCountChars;
    uint32_t dwFillAttribute;
    uint32_t dwFlags;
    uint16_t wShowWindow;
    uint16_t cbReserved2;
    uint32_t pad1;
    uint8_t *lpReserved2;
    void    *hStdInput;
    void    *hStdOutput;
    void    *hStdError;
} M29_SI;

typedef struct _M29_PI {
    void    *hProcess;
    void    *hThread;
    uint32_t dwProcessId;
    uint32_t dwThreadId;
} M29_PI;

typedef struct _M29_FIND_DATAA {
    uint32_t dwFileAttributes;
    uint32_t ftCreationTime[2];
    uint32_t ftLastAccessTime[2];
    uint32_t ftLastWriteTime[2];
    uint32_t nFileSizeHigh;
    uint32_t nFileSizeLow;
    uint32_t dwReserved0;
    uint32_t dwReserved1;
    char     cFileName[260];
    char     cAlternateFileName[14];
    uint8_t  pad[2];
} M29_FIND_DATAA;

typedef struct _M29_RECT {
    int32_t left, top, right, bottom;
} M29_RECT;

typedef struct _M29_WNDCLASSW {
    uint32_t        style;
    uint32_t        pad0;
    void           *lpfnWndProc;
    int32_t         cbClsExtra;
    int32_t         cbWndExtra;
    void           *hInstance;
    void           *hIcon;
    void           *hCursor;
    void           *hbrBackground;
    const uint16_t *lpszMenuName;
    const uint16_t *lpszClassName;
} M29_WNDCLASSW;

typedef struct _M29_BMIH {
    uint32_t biSize;
    int32_t  biWidth;
    int32_t  biHeight;
    uint16_t biPlanes;
    uint16_t biBitCount;
    uint32_t biCompression;
    uint32_t biSizeImage;
    int32_t  biXPelsPerMeter;
    int32_t  biYPelsPerMeter;
    uint32_t biClrUsed;
    uint32_t biClrImportant;
} M29_BMIH;

typedef struct _M29_BMI {
    M29_BMIH bmiHeader;
    uint32_t bmiColors[1];
} M29_BMI;

typedef struct _M29_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} M29_GUI_STATS;

typedef struct _M29_SNAP {
    uint64_t pfn;
    uint64_t files;
    uint64_t finds;
    uint64_t pipes;
    uint64_t procs;
    uint64_t sync;
    uint32_t wins;
    uint32_t brushes;
    uint32_t dcs;
    uint32_t bmps;
    uint32_t rgns;
} M29_SNAP;

typedef struct _M29_RUN_RES {
    uint32_t exit_code;
    uint32_t out_len;
    uint32_t err_len;
    int      ok;
} M29_RUN_RES;

_Static_assert(sizeof(M29_SI) == 104, "STARTUPINFOA must be 104 bytes");
_Static_assert(sizeof(M29_PI) == 24,  "PROCESS_INFORMATION must be 24 bytes");
_Static_assert(sizeof(M29_SA) == 24,  "SECURITY_ATTRIBUTES must be 24 bytes");

__attribute__((dllimport, ms_abi)) void    *GetStdHandle(uint32_t nStdHandle);
__attribute__((dllimport, ms_abi)) uint32_t GetLastError(void);
__attribute__((dllimport, ms_abi)) int32_t  WriteConsoleA(void *h, const char *buf, uint32_t n, uint32_t *wr, void *res);
__attribute__((dllimport, ms_abi)) char    *GetCommandLineA(void);
__attribute__((dllimport, ms_abi)) void    *CreateFileA(const char *path, uint32_t access, uint32_t share, void *sa, uint32_t disp, uint32_t flags, void *tmpl);
__attribute__((dllimport, ms_abi)) int32_t  ReadFile(void *h, void *buf, uint32_t n, uint32_t *rd, void *ov);
__attribute__((dllimport, ms_abi)) int32_t  WriteFile(void *h, const void *buf, uint32_t n, uint32_t *wr, void *ov);
__attribute__((dllimport, ms_abi)) int32_t  CloseHandle(void *h);
__attribute__((dllimport, ms_abi)) int32_t  CreatePipe(void **hr, void **hw, M29_SA *sa, uint32_t sz);
__attribute__((dllimport, ms_abi)) int32_t  SetHandleInformation(void *h, uint32_t mask, uint32_t flags);
__attribute__((dllimport, ms_abi)) int32_t  CreateProcessA(const char *app, char *cmd, void *pa, void *ta, int32_t inh, uint32_t flags, void *env, const char *cwd, M29_SI *si, M29_PI *pi);
__attribute__((dllimport, ms_abi)) uint32_t WaitForSingleObject(void *h, uint32_t ms);
__attribute__((dllimport, ms_abi)) uint32_t WaitForMultipleObjects(uint32_t cnt, void *const *hs, int32_t all, uint32_t ms);
__attribute__((dllimport, ms_abi)) int32_t  GetExitCodeProcess(void *h, uint32_t *code);
__attribute__((dllimport, ms_abi)) void    *CreateEventA(void *sa, int32_t manual, int32_t init, const char *name);
__attribute__((dllimport, ms_abi)) int32_t  SetEvent(void *h);
__attribute__((dllimport, ms_abi)) int32_t  ResetEvent(void *h);
__attribute__((dllimport, ms_abi)) int32_t  ReleaseMutex(void *h);
__attribute__((dllimport, ms_abi)) int32_t  ReleaseSemaphore(void *h, int32_t cnt, int32_t *prev);
__attribute__((dllimport, ms_abi)) void    *GetProcessHeap(void);
__attribute__((dllimport, ms_abi)) void    *VirtualAlloc(void *addr, size_t sz, uint32_t type, uint32_t prot);
__attribute__((dllimport, ms_abi)) int32_t  VirtualFree(void *addr, size_t sz, uint32_t type);
__attribute__((dllimport, ms_abi)) int32_t  VirtualProtect(void *addr, size_t sz, uint32_t prot, uint32_t *oldp);
__attribute__((dllimport, ms_abi)) uint32_t GetFileAttributesA(const char *path);
__attribute__((dllimport, ms_abi)) int32_t  CreateDirectoryA(const char *path, void *sa);
__attribute__((dllimport, ms_abi)) int32_t  DeleteFileA(const char *path);
__attribute__((dllimport, ms_abi)) void    *FindFirstFileA(const char *pat, M29_FIND_DATAA *fd);
__attribute__((dllimport, ms_abi)) int32_t  FindNextFileA(void *h, M29_FIND_DATAA *fd);
__attribute__((dllimport, ms_abi)) int32_t  FindClose(void *h);
__attribute__((dllimport, ms_abi)) void    *GetModuleHandleW(const uint16_t *name);
__attribute__((dllimport, ms_abi)) void    *CreateThread(void *sa, size_t stack, void *fn, void *arg, uint32_t flags, uint32_t *tid);
__attribute__((dllimport, ms_abi, noreturn)) void ExitProcess(uint32_t code);

__attribute__((dllimport, ms_abi)) uint16_t RegisterClassW(const M29_WNDCLASSW *wc);
__attribute__((dllimport, ms_abi)) void    *CreateWindowExW(uint32_t ex, const uint16_t *cls, const uint16_t *title, uint32_t style, int32_t x, int32_t y, int32_t w, int32_t h, void *parent, void *menu, void *inst, void *param);
__attribute__((dllimport, ms_abi)) int32_t  DestroyWindow(void *hwnd);
__attribute__((dllimport, ms_abi)) int32_t  GetClientRect(void *hwnd, M29_RECT *rc);
__attribute__((dllimport, ms_abi)) int64_t  DefWindowProcW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);

__attribute__((dllimport, ms_abi)) void    *CreateSolidBrush(uint32_t color);
__attribute__((dllimport, ms_abi)) int32_t  DeleteObject(void *obj);
__attribute__((dllimport, ms_abi)) void    *CreateCompatibleDC(void *hdc);
__attribute__((dllimport, ms_abi)) int32_t  DeleteDC(void *hdc);
__attribute__((dllimport, ms_abi)) void    *CreateDIBSection(void *hdc, const M29_BMI *bmi, uint32_t usage, void **bits, void *sec, uint32_t off);
__attribute__((dllimport, ms_abi)) void    *SelectObject(void *hdc, void *obj);
__attribute__((dllimport, ms_abi)) void    *CreateRectRgn(int32_t l, int32_t t, int32_t r, int32_t b);

/* Static buffers to keep stack usage tiny (-Wstack-usage=3500 clean) */
static void          *g_StdOut = NULL;
static uint8_t        g_OutBuf[8192];
static uint8_t        g_ErrBuf[4096];
static uint8_t        g_CycBuf[4096];
static uint8_t        g_ReadTmp[4096];
static char           g_CmdBuf[256];
static M29_FIND_DATAA g_FindData;
static uint32_t       g_SentinelCrc = 0U;
static int            g_WndClsReg   = 0;

static void zero_mem(void *p, size_t n) {
    volatile uint8_t *b = (volatile uint8_t *)p;
    for (size_t i = 0; i < n; ++i) b[i] = 0U;
}

static size_t str_len(const char *s) {
    size_t n = 0;
    while (s[n] != '\0') n++;
    return n;
}

static void str_copy(char *dst, size_t cap, const char *src) {
    size_t i = 0;
    while (src[i] != '\0' && i + 1U < cap) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

static int has_substr(const char *hay, const char *ndl) {
    if (!hay || !ndl) return 0;
    for (size_t i = 0; hay[i] != '\0'; ++i) {
        size_t j = 0;
        while (ndl[j] != '\0' && hay[i + j] == ndl[j]) j++;
        if (ndl[j] == '\0') return 1;
    }
    return 0;
}

static int mem_eq(const void *a, const void *b, size_t n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) return 0;
    }
    return 1;
}

static void put_str(const char *s) {
    uint32_t wr = 0U;
    (void)WriteConsoleA(g_StdOut, s, (uint32_t)str_len(s), &wr, NULL);
}

static void put_u64(uint64_t v) {
    char buf[24];
    int i = 0;
    if (v == 0ULL) { put_str("0"); return; }
    while (v > 0ULL) { buf[i++] = (char)('0' + (v % 10ULL)); v /= 10ULL; }
    char rev[24];
    for (int k = 0; k < i; ++k) rev[k] = buf[i - 1 - k];
    rev[i] = '\0';
    put_str(rev);
}

static void put_hex32(uint32_t v) {
    static const char hd[16] = "0123456789ABCDEF";
    char buf[9];
    for (int i = 7; i >= 0; --i) { buf[i] = hd[v & 0xFU]; v >>= 4; }
    buf[8] = '\0';
    put_str(buf);
}

static uint32_t crc32_ieee(const uint8_t *buf, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)buf[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1U));
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

static inline int64_t raw_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    uint64_t ret;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret), "+r"(r10), "+r"(rdx), "+r"(r8), "+r"(r9)
        : "a"(ord)
        : "rcx", "r11", "memory"
    );
    return (int64_t)ret;
}

static uint64_t query_proc_info(uint64_t kind) {
    uint64_t v = 0ULL;
    (void)raw_syscall4(SYSCALL64_QUERY_PROC_INFO, kind, 0ULL, (uint64_t)(uintptr_t)&v, 0ULL);
    return v;
}

static void take_snap(M29_SNAP *s) {
    s->pfn   = query_proc_info(PROC_INFO_ACTIVE_PFN);
    s->files = query_proc_info(PROC_INFO_OPEN_FILES);
    s->finds = query_proc_info(PROC_INFO_ACTIVE_FINDS);
    s->pipes = query_proc_info(PROC_INFO_ACTIVE_PIPES);
    s->procs = query_proc_info(PROC_INFO_ACTIVE_PROCS);
    s->sync  = query_proc_info(PROC_INFO_ACTIVE_SYNC);
    M29_GUI_STATS gs;
    zero_mem(&gs, sizeof(gs));
    (void)raw_syscall4(SYSCALL64_GDI_QUERY_STATS, (uint64_t)(uintptr_t)&gs, 0ULL, 0ULL, 0ULL);
    s->wins    = gs.ActiveWindows;
    s->brushes = gs.ActiveBrushes;
    s->dcs     = gs.ActiveDcs;
    s->bmps    = gs.Reserved & 0xFFFFU;
    s->rgns    = (gs.Reserved >> 16) & 0xFFFFU;
}

static __attribute__((noreturn)) void fail_at(const char *where, uint64_t detail, uint32_t gle) {
    put_str("[M29_FAIL] where="); put_str(where);
    put_str(" detail="); put_u64(detail);
    put_str(" gle="); put_u64(gle);
    put_str("\n");
    ExitProcess(1U);
}

static void check_snap(const char *where, const M29_SNAP *base) {
    M29_SNAP cur;
    take_snap(&cur);
    if (cur.pfn != base->pfn || cur.files != base->files || cur.finds != base->finds ||
        cur.pipes != base->pipes || cur.procs != base->procs || cur.sync != base->sync ||
        cur.wins != base->wins || cur.brushes != base->brushes || cur.dcs != base->dcs ||
        cur.bmps != base->bmps || cur.rgns != base->rgns) {
        put_str("[M29_FAIL] where="); put_str(where);
        put_str(" leak pfn="); put_u64(base->pfn); put_str("->"); put_u64(cur.pfn);
        put_str(" f="); put_u64(cur.files);
        put_str(" fn="); put_u64(cur.finds);
        put_str(" p="); put_u64(cur.pipes);
        put_str(" pr="); put_u64(cur.procs);
        put_str(" s="); put_u64(cur.sync);
        put_str(" w="); put_u64(cur.wins);
        put_str(" br="); put_u64(cur.brushes);
        put_str(" dc="); put_u64(cur.dcs);
        put_str(" bm="); put_u64(cur.bmps);
        put_str(" rg="); put_u64(cur.rgns);
        put_str("\n");
        ExitProcess(2U);
    }
}

static void verify_sentinel(const char *where) {
    void *hf = CreateFileA("\\M29\\SENTINEL.TXT", GENERIC_READ, FILE_SHARE_READ,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) fail_at(where, 1ULL, GetLastError());
    uint8_t buf[80];
    uint32_t rd = 0U;
    int32_t ok = ReadFile(hf, buf, sizeof(buf), &rd, NULL);
    (void)CloseHandle(hf);
    if (!ok || rd != SENTINEL_LEN) fail_at(where, rd, GetLastError());
    if (!mem_eq(buf, SENTINEL_DATA, SENTINEL_LEN)) fail_at(where, 2ULL, 0U);
    uint32_t crc = crc32_ieee(buf, rd);
    if (crc != g_SentinelCrc) fail_at(where, crc, 0U);
}

static void drain_pipe(void *h_rd, uint8_t *buf, uint32_t cap, uint32_t *out_len) {
    uint32_t total = 0U;
    uint8_t scratch[256];
    for (;;) {
        uint32_t got = 0U;
        uint32_t want = (total < cap) ? (cap - total) : (uint32_t)sizeof(scratch);
        if (want > 1024U) want = 1024U;
        void *dst = (total < cap) ? (void *)(buf + total) : (void *)scratch;
        if (!ReadFile(h_rd, dst, want, &got, NULL) || got == 0U) break;
        if (total < cap) total += got;
    }
    *out_len = total;
}

typedef struct _DRAIN_ARG {
    void    *h_rd;
    uint8_t *buf;
    uint32_t cap;
    uint32_t len;
} DRAIN_ARG;

static DRAIN_ARG g_ErrDrainArg;

static __attribute__((ms_abi)) uint32_t err_drain_thread(void *p) {
    DRAIN_ARG *a = (DRAIN_ARG *)p;
    drain_pipe(a->h_rd, a->buf, a->cap, &a->len);
    return 0U;
}

static M29_RUN_RES run_child_capture(const char *exe, const char *cmdline,
                                     const uint8_t *stdin_data, uint32_t stdin_len) {
    M29_RUN_RES res;
    res.exit_code = 0xFFFFFFFFU;
    res.out_len   = 0U;
    res.err_len   = 0U;
    res.ok        = 0;

    M29_SA sa;
    sa.nLength              = (uint32_t)sizeof(M29_SA);
    sa.pad0                 = 0U;
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle       = 1;
    sa.pad1                 = 0U;

    void *in_r = NULL, *in_w = NULL;
    void *out_r = NULL, *out_w = NULL;
    void *err_r = NULL, *err_w = NULL;

    if (!CreatePipe(&out_r, &out_w, &sa, 0U)) return res;
    if (!CreatePipe(&err_r, &err_w, &sa, 0U)) {
        CloseHandle(out_r); CloseHandle(out_w);
        return res;
    }
    (void)SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0U);
    (void)SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0U);

    if (stdin_data != NULL) {
        if (!CreatePipe(&in_r, &in_w, &sa, 0U)) {
            CloseHandle(out_r); CloseHandle(out_w);
            CloseHandle(err_r); CloseHandle(err_w);
            return res;
        }
        (void)SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0U);
        if (stdin_len > 0U && stdin_len <= 1024U) {
            uint32_t wr = 0U;
            (void)WriteFile(in_w, stdin_data, stdin_len, &wr, NULL);
        }
        CloseHandle(in_w);
        in_w = NULL;
    }

    M29_SI si;
    zero_mem(&si, sizeof(si));
    si.cb         = (uint32_t)sizeof(M29_SI);
    si.dwFlags    = STARTF_USESTDHANDLES;
    si.hStdInput  = in_r;
    si.hStdOutput = out_w;
    si.hStdError  = err_w;

    M29_PI pi;
    zero_mem(&pi, sizeof(pi));
    str_copy(g_CmdBuf, sizeof(g_CmdBuf), cmdline);

    int32_t ok = CreateProcessA(exe, g_CmdBuf, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi);
    CloseHandle(out_w);
    CloseHandle(err_w);
    if (in_r) CloseHandle(in_r);

    if (!ok) {
        CloseHandle(out_r);
        CloseHandle(err_r);
        return res;
    }

    g_ErrDrainArg.h_rd = err_r;
    g_ErrDrainArg.buf  = g_ErrBuf;
    g_ErrDrainArg.cap  = (uint32_t)sizeof(g_ErrBuf);
    g_ErrDrainArg.len  = 0U;
    uint32_t tid = 0U;
    void *ht = CreateThread(NULL, 0U, (void *)err_drain_thread, &g_ErrDrainArg, 0U, &tid);
    if (ht) {
        drain_pipe(out_r, g_OutBuf, (uint32_t)sizeof(g_OutBuf), &res.out_len);
        (void)WaitForSingleObject(ht, 10000U);
        CloseHandle(ht);
        res.err_len = g_ErrDrainArg.len;
    } else {
        drain_pipe(out_r, g_OutBuf, (uint32_t)sizeof(g_OutBuf), &res.out_len);
        drain_pipe(err_r, g_ErrBuf, (uint32_t)sizeof(g_ErrBuf), &res.err_len);
    }

    (void)WaitForSingleObject(pi.hProcess, 10000U);
    (void)GetExitCodeProcess(pi.hProcess, &res.exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(out_r);
    CloseHandle(err_r);
    res.ok = 1;
    return res;
}

static __attribute__((ms_abi)) int64_t m29_wnd_proc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void ensure_wnd_class(void) {
    if (g_WndClsReg) return;
    M29_WNDCLASSW wc;
    zero_mem(&wc, sizeof(wc));
    wc.lpfnWndProc   = (void *)m29_wnd_proc;
    wc.hInstance     = GetModuleHandleW(NULL);
    wc.lpszClassName = u"M29HardWnd";
    if (!RegisterClassW(&wc)) fail_at("reg_class", 0ULL, GetLastError());
    g_WndClsReg = 1;
}

static void run_verify_persist(void) {
    M29_SNAP base;
    take_snap(&base);
    verify_sentinel("persist_sentinel");
    static const char *const absent_paths[7] = {
        "\\M29\\LEAKTMP.TXT",
        "\\M29\\PTRTMP.TXT",
        "\\M29\\CYC0.TMP",
        "\\M29\\CYC1.TMP",
        "\\M29\\CYC2.TMP",
        "\\M29\\CYC3.TMP",
        "\\M29\\CYC4.TMP"
    };
    for (int i = 0; i < 7; ++i) {
        if (GetFileAttributesA(absent_paths[i]) != INVALID_FILE_ATTRIBUTES) {
            fail_at("persist_temp_present", (uint64_t)i, 0U);
        }
    }
    check_snap("persist_leaks", &base);
    put_str("[M29_PERSIST] PASS sentinel=64:");
    put_hex32(g_SentinelCrc);
    put_str(" temps_absent=7/7 leaks=0\n");
    ExitProcess(0U);
}

__attribute__((ms_abi, noreturn))
void mainCRTStartup(void) {
    g_StdOut = GetStdHandle(STD_OUTPUT_HANDLE);
    g_SentinelCrc = crc32_ieee((const uint8_t *)SENTINEL_DATA, SENTINEL_LEN);

    const char *cmd = GetCommandLineA();
    if (has_substr(cmd, "--verify-persist")) {
        run_verify_persist();
    }

    /* Pre-warm one-time 256 KiB default process heap (64 leaf + 1 PD + 1 PT = 66 PFN frames)
     * lazily allocated at 0x120000000 on first CreateThread() so steady-state per-group checks
     * enforce exact pfn == base.pfn (matching ext_m21.c). */
    if (!GetProcessHeap()) fail_at("init_heap", 0ULL, GetLastError());

    M29_SNAP base;
    take_snap(&base);

    /* Ensure C:\M29 exists and write deterministic 64-byte sentinel */
    if (!CreateDirectoryA("\\M29", NULL)) {
        uint32_t e = GetLastError();
        if (e != ERROR_ALREADY_EXISTS) fail_at("mkdir_m29", 0ULL, e);
    }
    {
        void *hs = CreateFileA("\\M29\\SENTINEL.TXT", GENERIC_WRITE, 0U,
                               NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hs == INVALID_HANDLE_VALUE) fail_at("create_sentinel", 0ULL, GetLastError());
        uint32_t wr = 0U;
        if (!WriteFile(hs, SENTINEL_DATA, SENTINEL_LEN, &wr, NULL) || wr != SENTINEL_LEN) {
            CloseHandle(hs);
            fail_at("write_sentinel", wr, GetLastError());
        }
        CloseHandle(hs);
    }
    verify_sentinel("init_sentinel");
    check_snap("init_snap", &base);

    /* =====================================================================
     * Group 1: Missing input files and unavailable child executables (6)
     * ===================================================================== */
    {
        void *h = CreateFileA("\\M29\\NOFILE.TXT", GENERIC_READ, FILE_SHARE_READ,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_NOT_FOUND)
            fail_at("g1_open_missing", (uint64_t)(uintptr_t)h, GetLastError());

        h = CreateFileA("\\NODIR\\NOFILE.TXT", GENERIC_READ, FILE_SHARE_READ,
                        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PATH_NOT_FOUND)
            fail_at("g1_open_nodir", (uint64_t)(uintptr_t)h, GetLastError());

        if (GetFileAttributesA("\\M29\\NOFILE.TXT") != INVALID_FILE_ATTRIBUTES ||
            GetLastError() != ERROR_FILE_NOT_FOUND)
            fail_at("g1_attr_missing", 0ULL, GetLastError());

        if (DeleteFileA("\\M29\\NOFILE.TXT") != 0 || GetLastError() != ERROR_FILE_NOT_FOUND)
            fail_at("g1_del_missing", 0ULL, GetLastError());

        M29_SI si; M29_PI pi;
        zero_mem(&si, sizeof(si)); si.cb = (uint32_t)sizeof(si);
        zero_mem(&pi, sizeof(pi));
        str_copy(g_CmdBuf, sizeof(g_CmdBuf), "NOEXIST.EXE");
        if (CreateProcessA("\\APEX\\NOEXIST.EXE", g_CmdBuf, NULL, NULL, 0, 0U, NULL, NULL, &si, &pi) != 0 ||
            GetLastError() != ERROR_FILE_NOT_FOUND)
            fail_at("g1_proc_apex_missing", 0ULL, GetLastError());

        if (CreateProcessA("\\M29\\NOEXIST.EXE", g_CmdBuf, NULL, NULL, 0, 0U, NULL, NULL, &si, &pi) != 0 ||
            GetLastError() != ERROR_FILE_NOT_FOUND)
            fail_at("g1_proc_m29_missing", 0ULL, GetLastError());
    }
    check_snap("g1_leaks", &base);
    verify_sentinel("g1_sentinel");
    put_str("[M29_MISSING] cases=6/6 leaks=0\n");

    /* =====================================================================
     * Group 2: Invalid arguments & malformed inputs to upstream utils (6)
     * ===================================================================== */
    {
        M29_RUN_RES u1 = run_child_capture("\\APEX\\MD2HTML.EXE", "MD2HTML.EXE --no-such-flag", NULL, 0U);
        if (!u1.ok || u1.exit_code == 0U || u1.err_len == 0U)
            fail_at("g2_md_flag", u1.exit_code, u1.err_len);

        M29_RUN_RES u2 = run_child_capture("\\APEX\\MD2HTML.EXE", "MD2HTML.EXE \\M29\\NOINPUT.MD", NULL, 0U);
        if (!u2.ok || u2.exit_code == 0U || u2.err_len == 0U)
            fail_at("g2_md_miss", u2.exit_code, u2.err_len);

        M29_RUN_RES u3 = run_child_capture("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE -d -c \\APEX\\M27BAD.GZ", NULL, 0U);
        if (!u3.ok || u3.exit_code == 0U || u3.err_len == 0U)
            fail_at("g2_gz_corrupt", u3.exit_code, u3.err_len);

        M29_RUN_RES u4 = run_child_capture("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE \\M29\\NOFILE.GZ", NULL, 0U);
        if (!u4.ok || u4.exit_code == 0U || u4.err_len == 0U)
            fail_at("g2_gz_miss", u4.exit_code, u4.err_len);

        M29_RUN_RES u5 = run_child_capture("\\APEX\\XXD.EXE", "XXD.EXE \\M29\\NOFILE.BIN", NULL, 0U);
        if (!u5.ok || u5.exit_code == 0U || u5.err_len == 0U)
            fail_at("g2_xxd_miss", u5.exit_code, u5.err_len);

        M29_RUN_RES u6 = run_child_capture("\\APEX\\XXD.EXE", "XXD.EXE -Z", NULL, 0U);
        if (!u6.ok || u6.exit_code == 0U || u6.err_len == 0U)
            fail_at("g2_xxd_flag", u6.exit_code, u6.err_len);

        put_str("[M29_UTILS] cases=6/6 md=");
        put_u64(u1.exit_code); put_str("/"); put_u64(u2.exit_code);
        put_str(" gz="); put_u64(u3.exit_code); put_str("/"); put_u64(u4.exit_code);
        put_str(" xxd="); put_u64(u5.exit_code); put_str("/"); put_u64(u6.exit_code);
        put_str(" leaks=0\n");
    }
    check_snap("g2_leaks", &base);
    verify_sentinel("g2_sentinel");

    /* =====================================================================
     * Group 3: Pipe closure, EOF, zero-byte I/O, closed-handle errors (4)
     * ===================================================================== */
    {
        void *pr = NULL, *pw = NULL;
        if (!CreatePipe(&pr, &pw, NULL, 0U)) fail_at("g3_mkpipe1", 0ULL, GetLastError());
        uint32_t wr = 0U, rd = 0U;
        if (!WriteFile(pw, "M29PIPE", 7U, &wr, NULL) || wr != 7U)
            fail_at("g3_wr", wr, GetLastError());
        CloseHandle(pw);
        char rb[16];
        if (!ReadFile(pr, rb, sizeof(rb), &rd, NULL) || rd != 7U || !mem_eq(rb, "M29PIPE", 7U))
            fail_at("g3_rd_data", rd, GetLastError());
        /* Win32 anonymous-pipe EOF after write end closes: FALSE, rd=0, ERROR_BROKEN_PIPE (109) */
        rd = 99U;
        if (ReadFile(pr, rb, sizeof(rb), &rd, NULL) != 0 || rd != 0U ||
            GetLastError() != ERROR_BROKEN_PIPE)
            fail_at("g3_rd_eof", rd, GetLastError());
        /* Closed write handle rejected */
        if (WriteFile(pw, "X", 1U, &wr, NULL) != 0 || GetLastError() != ERROR_INVALID_HANDLE)
            fail_at("g3_wr_closed", 0ULL, GetLastError());
        CloseHandle(pr);
        /* Closed read handle rejected */
        if (ReadFile(pr, rb, 4U, &rd, NULL) != 0 || GetLastError() != ERROR_INVALID_HANDLE)
            fail_at("g3_rd_closed", 0ULL, GetLastError());

        /* Close read end -> write gets ERROR_BROKEN_PIPE */
        if (!CreatePipe(&pr, &pw, NULL, 0U)) fail_at("g3_mkpipe2", 0ULL, GetLastError());
        CloseHandle(pr);
        if (WriteFile(pw, "FAIL", 4U, &wr, NULL) != 0 || GetLastError() != ERROR_BROKEN_PIPE)
            fail_at("g3_broken_pipe", 0ULL, GetLastError());
        CloseHandle(pw);

        /* Zero-byte pipe read & write succeed cleanly */
        if (!CreatePipe(&pr, &pw, NULL, 0U)) fail_at("g3_mkpipe3", 0ULL, GetLastError());
        wr = 99U; rd = 99U;
        if (!WriteFile(pw, rb, 0U, &wr, NULL) || wr != 0U)
            fail_at("g3_wr_zero", wr, GetLastError());
        if (!ReadFile(pr, rb, 0U, &rd, NULL) || rd != 0U)
            fail_at("g3_rd_zero", rd, GetLastError());
        CloseHandle(pr);
        CloseHandle(pw);
    }
    check_snap("g3_leaks", &base);
    verify_sentinel("g3_sentinel");
    put_str("[M29_PIPES] cases=4/4 eof=OK broken=109 leaks=0\n");

    /* =====================================================================
     * Group 4: Invalid handles, invalid user pointers, W^X & unsupported (24)
     * ===================================================================== */
    uint32_t bchecks = 0U;
    {
        void *bogus = (void *)(uintptr_t)0xDEAD1234ULL;
        uint32_t io = 0U;
        char ch[8];

        /* 4a: Invalid handles */
        if (CloseHandle(NULL) != 0 || GetLastError() != ERROR_INVALID_HANDLE) fail_at("g4_ch_null", 0ULL, GetLastError());
        bchecks++;
        if (CloseHandle(INVALID_HANDLE_VALUE) != 0 || GetLastError() != ERROR_INVALID_HANDLE) fail_at("g4_ch_inv", 0ULL, GetLastError());
        bchecks++;
        if (CloseHandle(bogus) != 0 || GetLastError() != ERROR_INVALID_HANDLE) fail_at("g4_ch_bogus", 0ULL, GetLastError());
        bchecks++;
        if (ReadFile(bogus, ch, 4U, &io, NULL) != 0 || GetLastError() != ERROR_INVALID_HANDLE) fail_at("g4_rf_bogus", 0ULL, GetLastError());
        bchecks++;
        if (WriteFile(bogus, "AB", 2U, &io, NULL) != 0 || GetLastError() != ERROR_INVALID_HANDLE) fail_at("g4_wf_bogus", 0ULL, GetLastError());
        bchecks++;
        if (SetEvent(bogus) != 0 || ResetEvent(bogus) != 0 || ReleaseMutex(bogus) != 0 || ReleaseSemaphore(bogus, 1, NULL) != 0)
            fail_at("g4_sync_bogus", 0ULL, GetLastError());
        bchecks++;
        if (WaitForSingleObject(bogus, 0U) != WAIT_FAILED || GetLastError() != ERROR_INVALID_HANDLE)
            fail_at("g4_wait_bogus", 0ULL, GetLastError());
        bchecks++;
        if (GetExitCodeProcess(bogus, &io) != 0 || GetLastError() != ERROR_INVALID_HANDLE)
            fail_at("g4_gecp_bogus", 0ULL, GetLastError());
        bchecks++;
        if (FindNextFileA(bogus, &g_FindData) != 0 || FindClose(bogus) != 0)
            fail_at("g4_find_bogus", 0ULL, GetLastError());
        bchecks++;
        if (DestroyWindow(bogus) != 0 || GetLastError() != ERROR_INVALID_WND_HANDLE)
            fail_at("g4_dw_bogus", 0ULL, GetLastError());
        bchecks++;
        if (DeleteObject(bogus) != 0 || DeleteDC(bogus) != 0)
            fail_at("g4_gdi_bogus", 0ULL, GetLastError());
        bchecks++;

        /* Double-close event & file handles */
        void *hev = CreateEventA(NULL, 0, 0, NULL);
        if (!hev || !CloseHandle(hev)) fail_at("g4_ev_mk", 0ULL, GetLastError());
        if (CloseHandle(hev) != 0 || GetLastError() != ERROR_INVALID_HANDLE) fail_at("g4_ev_dbl", 0ULL, GetLastError());
        bchecks++;

        /* 4b: Invalid user pointers (NULL, empty, kernel VA, direct-map VA, unmapped VA) */
        const char *bad_ktext = (const char *)(uintptr_t)BAD_KVA_TEXT;
        const char *bad_kdmap = (const char *)(uintptr_t)BAD_KVA_DMAP;
        const char *bad_unmap = (const char *)(uintptr_t)BAD_UVA_UNMAP;

        if (CreateFileA(NULL, GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL) != INVALID_HANDLE_VALUE ||
            GetLastError() != ERROR_INVALID_PARAMETER)
            fail_at("g4_cf_null", 0ULL, GetLastError());
        bchecks++;
        if (CreateFileA("", GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL) != INVALID_HANDLE_VALUE ||
            GetLastError() != ERROR_INVALID_PARAMETER)
            fail_at("g4_cf_empty", 0ULL, GetLastError());
        bchecks++;
        if (CreateFileA(bad_ktext, GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL) != INVALID_HANDLE_VALUE ||
            GetLastError() != ERROR_NOACCESS)
            fail_at("g4_cf_ktext", 0ULL, GetLastError());
        bchecks++;
        if (CreateFileA(bad_kdmap, GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL) != INVALID_HANDLE_VALUE ||
            GetLastError() != ERROR_NOACCESS)
            fail_at("g4_cf_kdmap", 0ULL, GetLastError());
        bchecks++;
        if (CreateFileA(bad_unmap, GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL) != INVALID_HANDLE_VALUE ||
            GetLastError() != ERROR_NOACCESS)
            fail_at("g4_cf_unmap", 0ULL, GetLastError());
        bchecks++;

        if (GetFileAttributesA(NULL) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_INVALID_PARAMETER ||
            GetFileAttributesA(bad_ktext) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_NOACCESS ||
            GetFileAttributesA(bad_unmap) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_NOACCESS)
            fail_at("g4_attr_ptrs", 0ULL, GetLastError());
        bchecks++;

        /* ReadFile with bad destination pointers must leave file offset untouched */
        void *hs = CreateFileA("\\M29\\SENTINEL.TXT", GENERIC_READ, FILE_SHARE_READ,
                               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hs == INVALID_HANDLE_VALUE) fail_at("g4_rf_open", 0ULL, GetLastError());
        if (ReadFile(hs, NULL, 16U, &io, NULL) != 0 || GetLastError() != ERROR_INVALID_PARAMETER)
            fail_at("g4_rf_null", 0ULL, GetLastError());
        if (ReadFile(hs, (void *)(uintptr_t)BAD_KVA_TEXT, 16U, &io, NULL) != 0 || GetLastError() != ERROR_NOACCESS)
            fail_at("g4_rf_ktext", 0ULL, GetLastError());
        if (ReadFile(hs, (void *)(uintptr_t)BAD_UVA_UNMAP, 16U, &io, NULL) != 0 || GetLastError() != ERROR_NOACCESS)
            fail_at("g4_rf_unmap", 0ULL, GetLastError());
        if (!ReadFile(hs, ch, 4U, &io, NULL) || io != 4U || !mem_eq(ch, "APEX", 4U))
            fail_at("g4_rf_after", io, GetLastError());
        CloseHandle(hs);
        bchecks++;

        /* WriteFile with bad source pointers on file & pipe */
        void *hw = CreateFileA("\\M29\\PTRTMP.TXT", GENERIC_WRITE, 0U,
                               NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hw == INVALID_HANDLE_VALUE) fail_at("g4_wf_open", 0ULL, GetLastError());
        if (WriteFile(hw, NULL, 8U, &io, NULL) != 0 || GetLastError() != ERROR_INVALID_PARAMETER)
            fail_at("g4_wf_null", 0ULL, GetLastError());
        if (WriteFile(hw, bad_ktext, 8U, &io, NULL) != 0 || GetLastError() != ERROR_NOACCESS)
            fail_at("g4_wf_ktext", 0ULL, GetLastError());
        if (WriteFile(hw, bad_unmap, 8U, &io, NULL) != 0 || GetLastError() != ERROR_NOACCESS)
            fail_at("g4_wf_unmap", 0ULL, GetLastError());
        CloseHandle(hw);
        if (!DeleteFileA("\\M29\\PTRTMP.TXT")) fail_at("g4_wf_del", 0ULL, GetLastError());
        {
            void *pr = NULL, *pw = NULL;
            if (!CreatePipe(&pr, &pw, NULL, 0U)) fail_at("g4_pw_mk", 0ULL, GetLastError());
            if (WriteFile(pw, bad_ktext, 8U, &io, NULL) != 0 || GetLastError() != ERROR_NOACCESS)
                fail_at("g4_pw_ktext", 0ULL, GetLastError());
            if (WriteFile(pw, bad_unmap, 8U, &io, NULL) != 0 || GetLastError() != ERROR_NOACCESS)
                fail_at("g4_pw_unmap", 0ULL, GetLastError());
            CloseHandle(pr);
            CloseHandle(pw);
        }
        bchecks++;

        /* CreateProcessA & CreatePipe & WaitForMultipleObjects invalid args/ptrs */
        {
            M29_SI si; M29_PI pi;
            zero_mem(&si, sizeof(si)); si.cb = (uint32_t)sizeof(si);
            zero_mem(&pi, sizeof(pi));
            if (CreateProcessA("\\APEX\\XXD.EXE", NULL, NULL, NULL, 0, 0U, NULL, NULL, NULL, &pi) != 0 ||
                GetLastError() != ERROR_INVALID_PARAMETER)
                fail_at("g4_cp_nullsi", 0ULL, GetLastError());
            if (CreateProcessA(bad_ktext, NULL, NULL, NULL, 0, 0U, NULL, NULL, &si, &pi) != 0 ||
                GetLastError() != ERROR_NOACCESS)
                fail_at("g4_cp_ktext", 0ULL, GetLastError());
            if (CreateProcessA(NULL, (char *)(uintptr_t)BAD_UVA_UNMAP, NULL, NULL, 0, 0U, NULL, NULL, &si, &pi) != 0 ||
                GetLastError() != ERROR_NOACCESS)
                fail_at("g4_cp_unmap", 0ULL, GetLastError());
            void *tmp_h = NULL;
            if (CreatePipe(NULL, &tmp_h, NULL, 0U) != 0 || GetLastError() != ERROR_INVALID_PARAMETER)
                fail_at("g4_pipe_null", 0ULL, GetLastError());
            if (WaitForMultipleObjects(0U, &tmp_h, 0, 0U) != WAIT_FAILED || GetLastError() != ERROR_INVALID_PARAMETER ||
                WaitForMultipleObjects(9U, &tmp_h, 0, 0U) != WAIT_FAILED || GetLastError() != ERROR_INVALID_PARAMETER ||
                WaitForMultipleObjects(1U, NULL, 0, 0U) != WAIT_FAILED || GetLastError() != ERROR_INVALID_PARAMETER)
                fail_at("g4_wfmo_bad", 0ULL, GetLastError());
        }
        bchecks++;

        /* Strict W^X enforcement + unsupported named sync object */
        if (VirtualAlloc(NULL, 4096U, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE) != NULL)
            fail_at("g4_va_rwx", 0ULL, GetLastError());
        void *rwpg = VirtualAlloc(NULL, 4096U, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!rwpg) fail_at("g4_va_rw", 0ULL, GetLastError());
        uint32_t oldp = 0U;
        if (VirtualProtect(rwpg, 4096U, PAGE_EXECUTE_READWRITE, &oldp) != 0)
            fail_at("g4_vp_rwx", 0ULL, GetLastError());
        if (!VirtualFree(rwpg, 0U, MEM_RELEASE)) fail_at("g4_vf_rw", 0ULL, GetLastError());
        if (CreateEventA(NULL, 0, 0, "Global\\M29UNSUP") != NULL || GetLastError() != ERROR_NOT_SUPPORTED)
            fail_at("g4_named_ev", 0ULL, GetLastError());
        bchecks++;

        /* USER32 GetClientRect pointer validation on valid hidden window */
        ensure_wnd_class();
        void *tw = CreateWindowExW(0U, u"M29HardWnd", u"M29Ptr", 0U,
                                   8, 8, 100, 60, NULL, NULL, GetModuleHandleW(NULL), NULL);
        if (!tw) fail_at("g4_tw_mk", 0ULL, GetLastError());
        if (GetClientRect(tw, NULL) != 0) fail_at("g4_gcr_null", 0ULL, 0U);
        if (GetClientRect(tw, (M29_RECT *)(uintptr_t)BAD_KVA_TEXT) != 0) fail_at("g4_gcr_ktext", 0ULL, 0U);
        if (GetClientRect(tw, (M29_RECT *)(uintptr_t)BAD_UVA_UNMAP) != 0) fail_at("g4_gcr_unmap", 0ULL, 0U);
        if (!DestroyWindow(tw)) fail_at("g4_tw_del", 0ULL, GetLastError());
        bchecks++;

        /* Direct raw syscall output-pointer boundary checks */
        if (raw_syscall4(SYSCALL64_OPEN_FILE, (uint64_t)(uintptr_t)"\\APEX\\M13FIX.TXT",
                         GENERIC_READ, OPEN_EXISTING, BAD_KVA_TEXT) >= 0)
            fail_at("g4_sc_open_kva", 0ULL, 0U);
        if (raw_syscall4(SYSCALL64_QUERY_PROC_INFO, PROC_INFO_ACTIVE_PFN, 0ULL, BAD_KVA_TEXT, 0ULL) >= 0)
            fail_at("g4_sc_qpi_kva", 0ULL, 0U);
        if (raw_syscall4(SYSCALL64_GDI_QUERY_STATS, BAD_UVA_UNMAP, 0ULL, 0ULL, 0ULL) >= 0)
            fail_at("g4_sc_gdi_uva", 0ULL, 0U);
        bchecks++;
    }
    check_snap("g4_leaks", &base);
    verify_sentinel("g4_sentinel");
    put_str("[M29_BOUNDS] checks="); put_u64(bchecks);
    put_str(" wx=OK unsup=50 leaks=0\n");

    /* =====================================================================
     * Group 5: Child exit with open resources + faulting child isolation
     * ===================================================================== */
    {
        M29_RUN_RES lr = run_child_capture("\\APEX\\EXTM29L.EXE", "EXTM29L.EXE --leak", NULL, 0U);
        if (!lr.ok || lr.exit_code != 7U || lr.out_len != 11U || !mem_eq(g_OutBuf, "LEAK_ARMED\n", 11U))
            fail_at("g5_leak_child", lr.exit_code, lr.out_len);
        check_snap("g5_leak_reclaim", &base);

        /* Verify child's flushed file exists and handle was released so delete succeeds */
        if (GetFileAttributesA("\\M29\\LEAKTMP.TXT") == INVALID_FILE_ATTRIBUTES)
            fail_at("g5_leak_file_miss", 0ULL, GetLastError());
        if (!DeleteFileA("\\M29\\LEAKTMP.TXT"))
            fail_at("g5_leak_file_del", 0ULL, GetLastError());

        /* Faulting child: must be contained with STATUS_ACCESS_VIOLATION (0xC0000005), 0 leaks */
        M29_RUN_RES fr = run_child_capture("\\APEX\\EXTM29L.EXE", "EXTM29L.EXE --fault", NULL, 0U);
        if (!fr.ok || fr.exit_code != STATUS_ACCESS_VIOLATION_U32 ||
            fr.out_len != 12U || !mem_eq(g_OutBuf, "FAULT_ARMED\n", 12U))
            fail_at("g5_fault_child", fr.exit_code, fr.out_len);
        check_snap("g5_fault_reclaim", &base);
    }
    verify_sentinel("g5_sentinel");
    put_str("[M29_RECLAIM] leak_rc=7 fault_rc=C0000005 leaks=0\n");

    /* =====================================================================
     * Group 6: Repeated launch, operation, and teardown cycles (5x)
     * ===================================================================== */
    ensure_wnd_class();
    for (uint32_t c = 0U; c < 5U; ++c) {
        /* 6a: Unmodified MD2HTML.EXE */
        M29_RUN_RES mr = run_child_capture("\\APEX\\MD2HTML.EXE",
                                           "MD2HTML.EXE --github \\APEX\\M27DOC.MD", NULL, 0U);
        if (!mr.ok || mr.exit_code != 0U || mr.out_len != EXPECTED_MD_LEN ||
            crc32_ieee(g_OutBuf, mr.out_len) != EXPECTED_MD_CRC)
            fail_at("g6_md2html", c, mr.exit_code);

        /* 6b: Unmodified MINIGZIP.EXE over stdin pipe */
        static const uint8_t gz_in[32] = "APEX-M29-CYCLE-GZIP-PAYLOAD-0123";
        M29_RUN_RES gr = run_child_capture("\\APEX\\MINIGZIP.EXE",
                                           "MINIGZIP.EXE -c -6", gz_in, 32U);
        if (!gr.ok || gr.exit_code != 0U || gr.out_len < 20U ||
            g_OutBuf[0] != 0x1FU || g_OutBuf[1] != 0x8BU)
            fail_at("g6_minigzip", c, gr.exit_code);

        /* 6c: Unmodified XXD.EXE */
        M29_RUN_RES xr = run_child_capture("\\APEX\\XXD.EXE",
                                           "XXD.EXE \\APEX\\M16FIX.TXT", NULL, 0U);
        if (!xr.ok || xr.exit_code != 0U || xr.out_len != EXPECTED_XXD_LEN)
            fail_at("g6_xxd", c, xr.exit_code);

        /* 6d: Repeat leak-on-exit child reclamation */
        M29_RUN_RES lr = run_child_capture("\\APEX\\EXTM29L.EXE",
                                           "EXTM29L.EXE --leak", NULL, 0U);
        if (!lr.ok || lr.exit_code != 7U)
            fail_at("g6_leak", c, lr.exit_code);
        if (!DeleteFileA("\\M29\\LEAKTMP.TXT"))
            fail_at("g6_leak_del", c, GetLastError());

        /* 6e: FAT32 4 KiB write/readback/CRC/delete */
        char tpath[32];
        str_copy(tpath, sizeof(tpath), "\\M29\\CYC0.TMP");
        tpath[8] = (char)('0' + c);
        for (uint32_t k = 0U; k < 4096U; ++k) {
            g_CycBuf[k] = (uint8_t)((k * 17U + c * 53U) & 0xFFU);
        }
        uint32_t want_crc = crc32_ieee(g_CycBuf, 4096U);
        void *hf = CreateFileA(tpath, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf == INVALID_HANDLE_VALUE) fail_at("g6_fcreate", c, GetLastError());
        uint32_t wr = 0U, rd = 0U;
        if (!WriteFile(hf, g_CycBuf, 4096U, &wr, NULL) || wr != 4096U) {
            CloseHandle(hf); fail_at("g6_fwrite", c, GetLastError());
        }
        CloseHandle(hf);
        hf = CreateFileA(tpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf == INVALID_HANDLE_VALUE) fail_at("g6_fopen", c, GetLastError());
        if (!ReadFile(hf, g_ReadTmp, 4096U, &rd, NULL) || rd != 4096U ||
            crc32_ieee(g_ReadTmp, 4096U) != want_crc) {
            CloseHandle(hf); fail_at("g6_fread", c, GetLastError());
        }
        CloseHandle(hf);
        if (!DeleteFileA(tpath)) fail_at("g6_fdel", c, GetLastError());

        /* 6f: GUI window + GDI bitmap/DC/brush/region create & teardown */
        void *hw = CreateWindowExW(0U, u"M29HardWnd", u"M29Cyc", 0U,
                                   20 + (int32_t)c * 4, 20, 80, 60, NULL, NULL,
                                   GetModuleHandleW(NULL), NULL);
        void *hbr  = CreateSolidBrush(0x00224466U + c);
        void *hdc  = CreateCompatibleDC(NULL);
        M29_BMI bmi;
        zero_mem(&bmi, sizeof(bmi));
        bmi.bmiHeader.biSize        = (uint32_t)sizeof(M29_BMIH);
        bmi.bmiHeader.biWidth       = 16;
        bmi.bmiHeader.biHeight      = -16;
        bmi.bmiHeader.biPlanes      = 1U;
        bmi.bmiHeader.biBitCount    = 32U;
        bmi.bmiHeader.biCompression = BI_RGB;
        void *bits = NULL;
        void *hbm  = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0U);
        void *hrgn = CreateRectRgn(0, 0, 16, 16);
        if (!hw || !hbr || !hdc || !hbm || !bits || !hrgn) fail_at("g6_gui_mk", c, GetLastError());
        void *old = SelectObject(hdc, hbm);
        ((uint32_t *)bits)[0] = 0xFF000000U | c;
        (void)SelectObject(hdc, old);
        if (!DeleteObject(hrgn) || !DeleteObject(hbm) || !DeleteDC(hdc) ||
            !DeleteObject(hbr) || !DestroyWindow(hw))
            fail_at("g6_gui_del", c, GetLastError());

        check_snap("g6_cycle_leaks", &base);
        verify_sentinel("g6_cycle_sentinel");
    }
    put_str("[M29_CYCLES] completed=5/5 leaks=0\n");

    put_str("[M29_PASS] sentinel=64:");
    put_hex32(g_SentinelCrc);
    put_str(" missing=6 utils=6 pipes=4 bounds=");
    put_u64(bchecks);
    put_str(" leak_rc=7 fault_rc=C0000005 cycles=5/5 leaks=0\n");
    ExitProcess(0U);
}
