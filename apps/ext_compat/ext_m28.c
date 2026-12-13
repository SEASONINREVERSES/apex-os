/*
 * Apex OS — Milestone 28 Desktop-Launched External Ring 3 App (EXTM28.EXE)
 *
 * "APEX DOC STUDIO" — launched directly from the interactive desktop shell
 * (shell/desktop.c) Start menu via real PS/2 mouse clicks.
 *
 * Built externally with x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib
 * -fno-builtin -Wl,--subsystem,windows using ONLY existing PE32+ exports
 * from KERNEL32.DLL, USER32.DLL, and GDI32.DLL (zero new DLL exports,
 * zero KeUserModeCallback).
 *
 * Orchestrates 3 pinned, unmodified upstream C utilities over blocking
 * stdin/stdout/stderr pipes with concurrent worker threads:
 *   - \APEX\MD2HTML.EXE  (mity/md4c v0.6.0, MIT License)
 *   - \APEX\MINIGZIP.EXE (madler/zlib v1.3.2, Zlib License)
 *   - \APEX\XXD.EXE      (vim/vim v9.1.1616, Vim License)
 *
 * Interactive actions:
 *   - LISTBOX preset selector (0=MD2HTML ONLY, 1=GFM+ZLIB+XXD, 2=ZLIB ROUNDTRIP)
 *   - EDIT note/tag box persisted into C:\M28\NOTE.TXT
 *   - Run Pipeline  : M27DOC.MD -> MD2HTML --github -> MINIGZIP -c -6
 *                     -> MINIGZIP -d -c (exact RT) -> XXD -l 48 (Teal swatch)
 *   - Save C:\M28   : writes DOC.HTM, DOC.GZ, HDR.HEX, NOTE.TXT, STATE.TXT (Emerald)
 *   - Reopen Saved  : reloads C:\M28\*, verifies sizes & IEEE CRC-32s vs STATE.TXT,
 *                     restores preset + EDIT tag (Gold swatch)
 *   - Bad Input     : runs MD2HTML \M28\MISSING.MD, verifies rc!=0 + stderr without
 *                     crashing desktop or leaking handles (Crimson swatch)
 *   - Close / [X]   : destroys all GDI/USER objects cleanly and returns to desktop
 */
#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE         0xFFFFFFF5U
#define INVALID_HANDLE_VALUE      ((void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL)

#define GENERIC_READ              0x80000000U
#define GENERIC_WRITE             0x40000000U
#define CREATE_ALWAYS             2U
#define OPEN_EXISTING             3U
#define FILE_ATTRIBUTE_NORMAL     0x00000080U
#define HANDLE_FLAG_INHERIT       0x00000001U
#define STARTF_USESTDHANDLES      0x00000100U
#define INFINITE                  0xFFFFFFFFU
#define ERROR_ALREADY_EXISTS      183U

/* Read-only kernel resource counter query (same ordinal as ext_m27.c) */
#define SYSCALL64_QUERY_PROC_INFO     0x001DULL
#define APEX64_PROC_INFO_OPEN_FILES   6ULL
#define APEX64_PROC_INFO_ACTIVE_PIPES 7ULL
#define APEX64_PROC_INFO_ACTIVE_PROCS 8ULL
#define APEX64_PROC_INFO_ACTIVE_SYNC  9ULL
#define APEX64_PROC_INFO_ACTIVE_FINDS 13ULL

/* Known deterministic fixture metadata (apps/ext_compat/m27_doc.md) */
#define M27_DOC_EXP_LEN           3225U
#define M27_DOC_EXP_CRC           0xA62DEF9DU

/* Window & control styles */
#define WS_OVERLAPPED             0x00000000U
#define WS_CHILD                  0x40000000U
#define WS_VISIBLE                0x10000000U
#define WS_CAPTION                0x00C00000U
#define WS_BORDER                 0x00800000U
#define WS_SYSMENU                0x00080000U
#define WS_TABSTOP                0x00010000U
#define LBS_NOTIFY                0x00000001U
#define SW_SHOW                   5

/* Window messages */
#define WM_CREATE                 0x0001U
#define WM_DESTROY                0x0002U
#define WM_PAINT                  0x000FU
#define WM_CLOSE                  0x0010U
#define WM_COMMAND                0x0111U
#define BN_CLICKED                0U
#define EN_CHANGE                 0x0300U
#define EM_LIMITTEXT              0x00C5U
#define LB_ADDSTRING              0x0180U
#define LB_SETCURSEL              0x0186U
#define LB_GETCURSEL              0x0188U
#define LBN_SELCHANGE             1U

/* GDI constants */
#define SRCCOPY                   0x00CC0020U
#define BI_RGB                    0U
#define DIB_RGB_COLORS            0U
#define TRANSPARENT               1

/* Control IDs */
#define ID_STATIC_TITLE           200
#define ID_STATIC_STATUS          201
#define ID_LIST_PRESET            202
#define ID_EDIT_TAG               203
#define ID_BTN_RUN                204
#define ID_BTN_SAVE               205
#define ID_BTN_REOPEN             206
#define ID_BTN_BAD                207
#define ID_BTN_CLOSE              208

/* Exact top-down 32-bpp BI_RGB colors (0xFFRRGGBB) */
#define XRGB(r, g, b) ((uint32_t)(0xFF000000U | (((uint32_t)(r) & 0xFFU) << 16) | \
                       (((uint32_t)(g) & 0xFFU) << 8) | ((uint32_t)(b) & 0xFFU)))
#define RGB_CR(r, g, b) ((uint32_t)(((uint32_t)(r) & 0xFFU) | \
                         (((uint32_t)(g) & 0xFFU) << 8) | (((uint32_t)(b) & 0xFFU) << 16)))

#define COL_SW_IDLE               XRGB(0x28, 0x58, 0x98) /* Steel blue */
#define COL_SW_PROCESSED          XRGB(0x10, 0xB8, 0x90) /* Teal */
#define COL_SW_SAVED              XRGB(0x20, 0xC8, 0x58) /* Emerald */
#define COL_SW_ERROR              XRGB(0xDC, 0x28, 0x38) /* Crimson */
#define COL_SW_REOPENED           XRGB(0xF0, 0xB8, 0x18) /* Gold */
#define COL_STAGE_IDLE            XRGB(0x24, 0x30, 0x44) /* Dark slate */
#define COL_STAGE_OK              XRGB(0x20, 0xC8, 0x58) /* Emerald */
#define COL_STAGE_ERR             XRGB(0xDC, 0x28, 0x38) /* Crimson */
#define COL_STAGE_SEP             XRGB(0x14, 0x1B, 0x28) /* Separator */
#define COL_SW_BORDER             XRGB(0xE8, 0xEE, 0xF5)

/* DIB sizes */
#define SWATCH_W                  180
#define SWATCH_H                  84
#define STAGES_W                  180
#define STAGES_H                  28

/* Static buffer limits */
#define MAX_DOC_BUF               4096U
#define MAX_PIPE_BUF              20480U
#define MAX_HEX_BUF               4096U
#define MAX_ERR_BUF               4096U
#define MAX_NOTE_BUF              256U
#define MAX_STATE_BUF             1024U
#define MAX_TAG_LEN               32U

typedef int64_t  (__attribute__((ms_abi)) *WNDPROC64)(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);
typedef uint32_t (__attribute__((ms_abi)) *THREAD_START_FN)(void *);

typedef struct _POINT64 { int32_t x; int32_t y; } POINT64;
typedef struct _RECT64  { int32_t left; int32_t top; int32_t right; int32_t bottom; } RECT64;

typedef struct _MSG64 {
    void    *hwnd;
    uint32_t message;
    uint32_t _pad0;
    uint64_t wParam;
    int64_t  lParam;
    uint32_t time;
    POINT64  pt;
    uint32_t _pad1;
} MSG64;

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
    void    *hdc;
    int32_t  fErase;
    RECT64   rcPaint;
    int32_t  fRestore;
    int32_t  fIncUpdate;
    uint8_t  rgbReserved[32];
    uint32_t _pad0;
} PAINTSTRUCT64;

typedef struct _BITMAPINFOHEADER64 {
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
} BITMAPINFOHEADER64;

typedef struct _SEC_ATTR64 {
    uint32_t nLength;
    uint32_t Pad0;
    void    *lpSecurityDescriptor;
    int32_t  bInheritHandle;
    uint32_t Pad1;
} SEC_ATTR64;

typedef struct _STARTUPINFOA {
    uint32_t cb;
    uint32_t Pad0;
    char    *lpReserved;
    char    *lpDesktop;
    char    *lpTitle;
    uint32_t dwX, dwY, dwXSize, dwYSize;
    uint32_t dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
    uint16_t wShowWindow, cbReserved2;
    uint32_t Pad1;
    uint8_t *lpReserved2;
    void    *hStdInput;
    void    *hStdOutput;
    void    *hStdError;
} STARTUPINFOA;

typedef struct _PROCESS_INFORMATION {
    void    *hProcess;
    void    *hThread;
    uint32_t dwProcessId;
    uint32_t dwThreadId;
} PROCESS_INFORMATION;

typedef struct _APEX_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} APEX_GUI_STATS;

/* Existing KERNEL32.DLL imports */
extern __attribute__((ms_abi)) void    *GetStdHandle(uint32_t nStdHandle);
extern __attribute__((ms_abi)) uint32_t GetLastError(void);
extern __attribute__((ms_abi)) void    *GetModuleHandleW(const uint16_t *name);
extern __attribute__((ms_abi, noreturn)) void ExitProcess(uint32_t code);
extern __attribute__((ms_abi)) void    *CreateFileA(const char *path, uint32_t acc, uint32_t share, void *sa, uint32_t disp, uint32_t flags, void *tmpl);
extern __attribute__((ms_abi)) int32_t  ReadFile(void *h, void *buf, uint32_t n, uint32_t *got, void *ov);
extern __attribute__((ms_abi)) int32_t  WriteFile(void *h, const void *buf, uint32_t n, uint32_t *put, void *ov);
extern __attribute__((ms_abi)) int32_t  FlushFileBuffers(void *h);
extern __attribute__((ms_abi)) int32_t  CloseHandle(void *h);
extern __attribute__((ms_abi)) int32_t  CreateDirectoryA(const char *path, void *sa);
extern __attribute__((ms_abi)) int32_t  CreatePipe(void **hRd, void **hWr, SEC_ATTR64 *sa, uint32_t sz);
extern __attribute__((ms_abi)) int32_t  SetHandleInformation(void *h, uint32_t mask, uint32_t flags);
extern __attribute__((ms_abi)) int32_t  CreateProcessA(const char *app, char *cmd, void *pa, void *ta, int32_t inh, uint32_t fl, void *env, const char *cwd, STARTUPINFOA *si, PROCESS_INFORMATION *pi);
extern __attribute__((ms_abi)) void    *CreateThread(void *sa, size_t stack, THREAD_START_FN fn, void *arg, uint32_t fl, uint32_t *tid);
extern __attribute__((ms_abi)) uint32_t WaitForSingleObject(void *h, uint32_t ms);
extern __attribute__((ms_abi)) int32_t  GetExitCodeProcess(void *h, uint32_t *code);

/* Existing USER32.DLL imports */
extern __attribute__((ms_abi)) uint16_t RegisterClassW(const WNDCLASSW64 *wc);
extern __attribute__((ms_abi)) int32_t  UnregisterClassW(const uint16_t *name, void *hinst);
extern __attribute__((ms_abi)) void    *CreateWindowExW(uint32_t ex, const uint16_t *cls, const uint16_t *title,
                                                        uint32_t style, int32_t x, int32_t y, int32_t w, int32_t h,
                                                        void *parent, void *menu, void *hinst, void *param);
extern __attribute__((ms_abi)) int32_t  DestroyWindow(void *hwnd);
extern __attribute__((ms_abi)) int32_t  ShowWindow(void *hwnd, int32_t cmd);
extern __attribute__((ms_abi)) int32_t  UpdateWindow(void *hwnd);
extern __attribute__((ms_abi)) int32_t  GetMessageW(MSG64 *msg, void *hwnd, uint32_t fmin, uint32_t fmax);
extern __attribute__((ms_abi)) int32_t  TranslateMessage(const MSG64 *msg);
extern __attribute__((ms_abi)) int64_t  DispatchMessageW(const MSG64 *msg);
extern __attribute__((ms_abi)) int64_t  DefWindowProcW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);
extern __attribute__((ms_abi)) int64_t  SendMessageW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);
extern __attribute__((ms_abi)) void     PostQuitMessage(int32_t code);
extern __attribute__((ms_abi)) void    *BeginPaint(void *hwnd, PAINTSTRUCT64 *ps);
extern __attribute__((ms_abi)) int32_t  EndPaint(void *hwnd, const PAINTSTRUCT64 *ps);
extern __attribute__((ms_abi)) int32_t  InvalidateRect(void *hwnd, const RECT64 *rc, int32_t erase);
extern __attribute__((ms_abi)) int32_t  FillRect(void *hdc, const RECT64 *rc, void *hbr);
extern __attribute__((ms_abi)) int32_t  SetWindowTextW(void *hwnd, const uint16_t *s);
extern __attribute__((ms_abi)) int32_t  GetWindowTextW(void *hwnd, uint16_t *s, int32_t maxc);

/* Existing GDI32.DLL imports */
extern __attribute__((ms_abi)) void    *CreateSolidBrush(uint32_t cr);
extern __attribute__((ms_abi)) int32_t  DeleteObject(void *hobj);
extern __attribute__((ms_abi)) void    *SelectObject(void *hdc, void *hobj);
extern __attribute__((ms_abi)) uint32_t SetTextColor(void *hdc, uint32_t cr);
extern __attribute__((ms_abi)) int32_t  SetBkMode(void *hdc, int32_t mode);
extern __attribute__((ms_abi)) int32_t  TextOutA(void *hdc, int32_t x, int32_t y, const char *s, int32_t c);
extern __attribute__((ms_abi)) void    *CreateCompatibleDC(void *hdc);
extern __attribute__((ms_abi)) int32_t  DeleteDC(void *hdc);
extern __attribute__((ms_abi)) void    *CreateDIBSection(void *hdc, const void *pbmi, uint32_t usage,
                                                         void **ppvBits, void *hSection, uint32_t offset);
extern __attribute__((ms_abi)) int32_t  BitBlt(void *hdst, int32_t x, int32_t y, int32_t cx, int32_t cy,
                                               void *hsrc, int32_t x1, int32_t y1, uint32_t rop);

static inline int64_t raw_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    __asm__ __volatile__ ("syscall"
        : "=a"(ret), "+r"(r10), "+r"(rdx), "+r"(r8), "+r"(r9)
        : "a"(ord) : "rcx", "r11", "memory");
    return ret;
}

static uint64_t query_proc_info(uint64_t kind) {
    uint64_t v = 0ULL;
    (void)raw_syscall4(SYSCALL64_QUERY_PROC_INFO, kind, 0ULL, (uint64_t)(uintptr_t)&v, 0ULL);
    return v;
}

static int32_t query_gui_stats(APEX_GUI_STATS *out) {
    return (int32_t)raw_syscall4(0x1015ULL, (uint64_t)(uintptr_t)out, 0ULL, 0ULL, 0ULL);
}

/* Volatile loops prevent GCC -O2 from synthesizing memset/memcpy libcalls under -nostdlib */
static void zero_mem(void *p, size_t n) {
    volatile uint8_t *b = (volatile uint8_t *)p;
    for (size_t i = 0; i < n; ++i) b[i] = 0U;
}

static uint32_t str_len_a(const char *s) {
    uint32_t n = 0U;
    while (s && s[n]) n++;
    return n;
}

static int str_contains(const uint8_t *hay, uint32_t hlen, const char *needle) {
    uint32_t nlen = str_len_a(needle);
    if (nlen == 0U || nlen > hlen) return 0;
    for (uint32_t i = 0U; i + nlen <= hlen; ++i) {
        uint32_t j = 0U;
        while (j < nlen && hay[i + j] == (uint8_t)needle[j]) j++;
        if (j == nlen) return 1;
    }
    return 0;
}

static uint32_t crc32_ieee(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0U; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (uint32_t b = 0U; b < 8U; ++b) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

/* Global state & static buffers (no large stack frames) */
static void     *g_hOut = NULL;
static void     *g_hInst = NULL;
static void     *g_hwndMain = NULL;
static void     *g_hbrBg = NULL;
static void     *g_hbrPanel = NULL;
static void     *g_hbmSwatch = NULL;
static uint32_t *g_bitsSwatch = NULL;
static void     *g_hbmStages = NULL;
static uint32_t *g_bitsStages = NULL;

static void     *g_hStaticTitle = NULL;
static void     *g_hStaticStatus = NULL;
static void     *g_hListPreset = NULL;
static void     *g_hEditTag = NULL;

static uint8_t   g_DocBuf[MAX_DOC_BUF];
static uint8_t   g_HtmBuf[MAX_PIPE_BUF];
static uint8_t   g_GzBuf[MAX_PIPE_BUF];
static uint8_t   g_RtBuf[MAX_PIPE_BUF];
static uint8_t   g_HexBuf[MAX_HEX_BUF];
static uint8_t   g_ErrBuf[MAX_ERR_BUF];
static uint8_t   g_NoteBuf[MAX_NOTE_BUF];
static uint8_t   g_StateBuf[MAX_STATE_BUF];
static char      g_CmdBuf[256];

static uint32_t  g_HtmLen = 0U, g_HtmCrc = 0U;
static uint32_t  g_GzLen  = 0U, g_GzCrc  = 0U;
static uint32_t  g_HexLen = 0U, g_HexCrc = 0U;
static uint32_t  g_NoteLen = 0U, g_NoteCrc = 0U;
static uint32_t  g_StateLen = 0U, g_StateCrc = 0U;
static int32_t   g_Preset = 0;
static int32_t   g_HasProcessed = 0;
static int32_t   g_HadFatal = 0;
static int32_t   g_ReadySent = 0;
static int32_t   g_RunPending = 0;
static int32_t   g_SavePending = 0;
static int32_t   g_NegPending = 0;
static int32_t   g_ReopenPending = 0;
static uint32_t  g_NegRc = 0U;
static uint32_t  g_NegErrLen = 0U;
static char      g_Tag[MAX_TAG_LEN + 1U];

static char      g_Line1[96];
static char      g_Line2[96];
static char      g_Line3[96];
static char      g_Line4[96];
static char      g_Line5[96];

/* Logging helpers */
static void log_str(const char *s) {
    uint32_t n = str_len_a(s);
    if (g_hOut && n > 0U) {
        uint32_t wr = 0U;
        WriteFile(g_hOut, s, n, &wr, NULL);
    }
}

static char *buf_puts(char *p, char *end, const char *s) {
    while (s && *s && p + 1 < end) *p++ = *s++;
    *p = '\0';
    return p;
}

static char *buf_put_u32(char *p, char *end, uint32_t v) {
    char tmp[16];
    int n = 0;
    if (v == 0U) {
        tmp[n++] = '0';
    } else {
        while (v > 0U && n < 15) {
            tmp[n++] = (char)('0' + (v % 10U));
            v /= 10U;
        }
    }
    while (n > 0 && p + 1 < end) *p++ = tmp[--n];
    *p = '\0';
    return p;
}

static char *buf_put_hex8(char *p, char *end, uint32_t v) {
    static const char hx[17] = "0123456789ABCDEF";
    for (int sh = 28; sh >= 0; sh -= 4) {
        if (p + 1 < end) *p++ = hx[(v >> sh) & 0xFU];
    }
    *p = '\0';
    return p;
}

static void log_u32(uint32_t v) {
    char tmp[16];
    buf_put_u32(tmp, tmp + sizeof(tmp), v);
    log_str(tmp);
}

static void log_hex8(uint32_t v) {
    char tmp[12];
    buf_put_hex8(tmp, tmp + sizeof(tmp), v);
    log_str(tmp);
}

static void set_line(char *dst, size_t cap, const char *s) {
    buf_puts(dst, dst + cap, s);
}

/* DIB painting helpers */
static void paint_swatch_dib(uint32_t color) {
    if (!g_bitsSwatch) return;
    volatile uint32_t *px = (volatile uint32_t *)g_bitsSwatch;
    for (int y = 0; y < SWATCH_H; ++y) {
        for (int x = 0; x < SWATCH_W; ++x) {
            int border = (x < 2 || x >= SWATCH_W - 2 || y < 2 || y >= SWATCH_H - 2);
            px[y * SWATCH_W + x] = border ? COL_SW_BORDER : color;
        }
    }
}

static void paint_stages_dib(uint32_t c0, uint32_t c1, uint32_t c2) {
    if (!g_bitsStages) return;
    volatile uint32_t *px = (volatile uint32_t *)g_bitsStages;
    for (int y = 0; y < STAGES_H; ++y) {
        for (int x = 0; x < STAGES_W; ++x) {
            uint32_t c = COL_STAGE_SEP;
            if (x >= 0 && x < 56)         c = c0;
            else if (x >= 62 && x < 118)  c = c1;
            else if (x >= 124 && x < 180) c = c2;
            px[y * STAGES_W + x] = c;
        }
    }
}

static void fail_state(const char *where, uint32_t detail) {
    g_HadFatal = 1;
    paint_swatch_dib(COL_SW_ERROR);
    paint_stages_dib(COL_STAGE_ERR, COL_STAGE_ERR, COL_STAGE_ERR);
    log_str("[EXTM28_FAIL] where=");
    log_str(where);
    log_str(" detail=");
    log_u32(detail);
    log_str(" gle=");
    log_u32(GetLastError());
    log_str("\n");
    if (g_hStaticStatus) {
        static const uint16_t kFailW[] = u"STATE: FATAL FAILURE";
        SetWindowTextW(g_hStaticStatus, kFailW);
    }
    if (g_hwndMain) {
        InvalidateRect(g_hwndMain, NULL, 1);
        UpdateWindow(g_hwndMain);
    }
}

static void read_tag_from_edit(void) {
    uint16_t wbuf[MAX_TAG_LEN + 2U];
    zero_mem(wbuf, sizeof(wbuf));
    int32_t got = 0;
    if (g_hEditTag) {
        got = GetWindowTextW(g_hEditTag, wbuf, (int32_t)(MAX_TAG_LEN + 1U));
    }
    if (got < 0) got = 0;
    if ((uint32_t)got > MAX_TAG_LEN) got = (int32_t)MAX_TAG_LEN;
    uint32_t out = 0U;
    for (int32_t i = 0; i < got; ++i) {
        uint16_t ch = wbuf[i];
        if (ch >= 0x20U && ch <= 0x7EU) {
            g_Tag[out++] = (char)ch;
        }
    }
    g_Tag[out] = '\0';
}

/* File I/O helpers */
static int read_whole_file(const char *path, uint8_t *dst, uint32_t cap, uint32_t *out_len) {
    void *h = CreateFileA(path, GENERIC_READ, 1U, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE || !h) return 0;
    uint32_t total = 0U;
    for (;;) {
        uint32_t chunk = (cap - total > 2048U) ? 2048U : (cap - total);
        if (chunk == 0U) {
            uint8_t extra = 0U;
            uint32_t got = 0U;
            if (ReadFile(h, &extra, 1U, &got, NULL) && got > 0U) {
                CloseHandle(h);
                return 0;
            }
            break;
        }
        uint32_t got = 0U;
        if (!ReadFile(h, dst + total, chunk, &got, NULL)) {
            CloseHandle(h);
            return 0;
        }
        if (got == 0U) break;
        total += got;
    }
    if (!CloseHandle(h)) return 0;
    *out_len = total;
    return 1;
}

static int write_whole_file(const char *path, const uint8_t *src, uint32_t len) {
    void *h = CreateFileA(path, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE || !h) return 0;
    uint32_t off = 0U;
    while (off < len) {
        uint32_t chunk = (len - off > 4096U) ? 4096U : (len - off);
        uint32_t put = 0U;
        if (!WriteFile(h, src + off, chunk, &put, NULL) || put == 0U) {
            CloseHandle(h);
            return 0;
        }
        off += put;
    }
    if (!FlushFileBuffers(h)) {
        CloseHandle(h);
        return 0;
    }
    return CloseHandle(h) ? 1 : 0;
}

/* Concurrent blocking-pipe worker threads (safe for payloads > 2,048 B) */
typedef struct _FEED_CTX {
    void          *hWr;
    const uint8_t *data;
    uint32_t       len;
    uint32_t       written;
    int32_t        err;
    uint32_t       gle;
} FEED_CTX;

typedef struct _DRAIN_CTX {
    void     *hRd;
    uint8_t  *buf;
    uint32_t  cap;
    uint32_t  len;
    uint32_t  truncated;
} DRAIN_CTX;

static uint32_t __attribute__((ms_abi)) stdin_feeder_thread(void *arg) {
    FEED_CTX *ctx = (FEED_CTX *)arg;
    uint32_t off = 0U;
    while (off < ctx->len) {
        uint32_t chunk = (ctx->len - off > 768U) ? 768U : (ctx->len - off);
        uint32_t put = 0U;
        if (!WriteFile(ctx->hWr, ctx->data + off, chunk, &put, NULL) || put == 0U) {
            ctx->err = 1;
            ctx->gle = GetLastError();
            break;
        }
        off += put;
    }
    ctx->written = off;
    CloseHandle(ctx->hWr);
    return 0U;
}

static uint32_t __attribute__((ms_abi)) pipe_drain_thread(void *arg) {
    DRAIN_CTX *ctx = (DRAIN_CTX *)arg;
    uint8_t scratch[256];
    for (;;) {
        uint32_t got = 0U;
        if (ctx->len < ctx->cap) {
            uint32_t want = (ctx->cap - ctx->len > 512U) ? 512U : (ctx->cap - ctx->len);
            if (!ReadFile(ctx->hRd, ctx->buf + ctx->len, want, &got, NULL) || got == 0U) break;
            ctx->len += got;
        } else {
            if (!ReadFile(ctx->hRd, scratch, sizeof(scratch), &got, NULL) || got == 0U) break;
            ctx->truncated = 1U;
        }
    }
    CloseHandle(ctx->hRd);
    return 0U;
}

static int make_pipe_pair(void **hRd, void **hWr, int keepRdInherit, int keepWrInherit) {
    SEC_ATTR64 sa;
    zero_mem(&sa, sizeof(sa));
    sa.nLength = (uint32_t)sizeof(sa);
    sa.bInheritHandle = 1;
    if (!CreatePipe(hRd, hWr, &sa, 0U)) return 0;
    if (!keepRdInherit && !SetHandleInformation(*hRd, HANDLE_FLAG_INHERIT, 0U)) {
        CloseHandle(*hRd); CloseHandle(*hWr); return 0;
    }
    if (!keepWrInherit && !SetHandleInformation(*hWr, HANDLE_FLAG_INHERIT, 0U)) {
        CloseHandle(*hRd); CloseHandle(*hWr); return 0;
    }
    return 1;
}

typedef struct _RUN_RES {
    int      ok;
    uint32_t exit_code;
    uint32_t out_len;
    uint32_t err_len;
    uint32_t out_trunc;
    int32_t  feed_err;
    uint32_t feed_written;
    uint32_t feed_gle;
} RUN_RES;

static RUN_RES run_child_piped(const char *app, const char *cmdline,
                               const uint8_t *in_data, uint32_t in_len,
                               int broken_stdin_ok,
                               uint8_t *out_buf, uint32_t out_cap,
                               uint8_t *err_buf, uint32_t err_cap) {
    RUN_RES res;
    zero_mem(&res, sizeof(res));

    void *in_rd = NULL, *in_wr = NULL;
    void *out_rd = NULL, *out_wr = NULL;
    void *err_rd = NULL, *err_wr = NULL;
    if (!make_pipe_pair(&in_rd, &in_wr, 1, 0)) return res;
    if (!make_pipe_pair(&out_rd, &out_wr, 0, 1)) {
        CloseHandle(in_rd); CloseHandle(in_wr); return res;
    }
    if (!make_pipe_pair(&err_rd, &err_wr, 0, 1)) {
        CloseHandle(in_rd); CloseHandle(in_wr);
        CloseHandle(out_rd); CloseHandle(out_wr);
        return res;
    }

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput  = in_rd;
    si.hStdOutput = out_wr;
    si.hStdError  = err_wr;

    buf_puts(g_CmdBuf, g_CmdBuf + sizeof(g_CmdBuf), cmdline);
    if (!CreateProcessA(app, g_CmdBuf, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi)) {
        CloseHandle(in_rd); CloseHandle(in_wr);
        CloseHandle(out_rd); CloseHandle(out_wr);
        CloseHandle(err_rd); CloseHandle(err_wr);
        return res;
    }

    CloseHandle(in_rd);
    CloseHandle(out_wr);
    CloseHandle(err_wr);

    static FEED_CTX  fctx;
    static DRAIN_CTX ectx;
    zero_mem(&fctx, sizeof(fctx));
    zero_mem(&ectx, sizeof(ectx));

    void *hFeed = NULL;
    if (in_data && in_len > 0U) {
        fctx.hWr  = in_wr;
        fctx.data = in_data;
        fctx.len  = in_len;
        hFeed = CreateThread(NULL, 0U, stdin_feeder_thread, &fctx, 0U, NULL);
        if (!hFeed) CloseHandle(in_wr);
    } else {
        CloseHandle(in_wr);
    }

    ectx.hRd = err_rd;
    ectx.buf = err_buf;
    ectx.cap = err_cap;
    void *hErr = CreateThread(NULL, 0U, pipe_drain_thread, &ectx, 0U, NULL);
    if (!hErr) CloseHandle(err_rd);

    uint8_t scratch[256];
    for (;;) {
        uint32_t got = 0U;
        if (res.out_len < out_cap) {
            uint32_t want = (out_cap - res.out_len > 512U) ? 512U : (out_cap - res.out_len);
            if (!ReadFile(out_rd, out_buf + res.out_len, want, &got, NULL) || got == 0U) break;
            res.out_len += got;
        } else {
            if (!ReadFile(out_rd, scratch, sizeof(scratch), &got, NULL) || got == 0U) break;
            res.out_trunc = 1U;
        }
    }
    CloseHandle(out_rd);

    if (hFeed) {
        WaitForSingleObject(hFeed, INFINITE);
        CloseHandle(hFeed);
    }
    if (hErr) {
        WaitForSingleObject(hErr, INFINITE);
        CloseHandle(hErr);
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    uint32_t code = 0xFFFFFFFFU;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    res.ok           = 1;
    res.exit_code    = code;
    res.err_len      = ectx.len;
    res.feed_written = fctx.written;
    res.feed_gle     = fctx.gle;
    res.feed_err     = (broken_stdin_ok && code == 0U) ? 0 : fctx.err;
    return res;
}

static uint32_t count_live_leaks(uint64_t f0, uint64_t p0, uint64_t pr0, uint64_t s0, uint64_t fn0) {
    uint64_t f1  = query_proc_info(APEX64_PROC_INFO_OPEN_FILES);
    uint64_t p1  = query_proc_info(APEX64_PROC_INFO_ACTIVE_PIPES);
    uint64_t pr1 = query_proc_info(APEX64_PROC_INFO_ACTIVE_PROCS);
    uint64_t s1  = query_proc_info(APEX64_PROC_INFO_ACTIVE_SYNC);
    uint64_t fn1 = query_proc_info(APEX64_PROC_INFO_ACTIVE_FINDS);
    return (f1 == f0 && p1 == p0 && pr1 == pr0 && s1 == s0 && fn1 == fn0) ? 0U : 1U;
}

static void update_summary_lines_from_results(const char *mode_label) {
    char *p;
    p = buf_puts(g_Line1, g_Line1 + sizeof(g_Line1), "MODE   : ");
    p = buf_puts(p, g_Line1 + sizeof(g_Line1), mode_label);
    p = buf_puts(p, g_Line1 + sizeof(g_Line1), "  PRESET=");
    p = buf_put_u32(p, g_Line1 + sizeof(g_Line1), (uint32_t)g_Preset);
    p = buf_puts(p, g_Line1 + sizeof(g_Line1), "  TAG=");
    buf_puts(p, g_Line1 + sizeof(g_Line1), g_Tag[0] ? g_Tag : "(empty)");

    p = buf_puts(g_Line2, g_Line2 + sizeof(g_Line2), "MD2HTML: ");
    p = buf_put_u32(p, g_Line2 + sizeof(g_Line2), g_HtmLen);
    p = buf_puts(p, g_Line2 + sizeof(g_Line2), " B  CRC32=0x");
    buf_put_hex8(p, g_Line2 + sizeof(g_Line2), g_HtmCrc);

    p = buf_puts(g_Line3, g_Line3 + sizeof(g_Line3), "MINIGZP: ");
    p = buf_put_u32(p, g_Line3 + sizeof(g_Line3), g_GzLen);
    p = buf_puts(p, g_Line3 + sizeof(g_Line3), " B  CRC32=0x");
    p = buf_put_hex8(p, g_Line3 + sizeof(g_Line3), g_GzCrc);
    buf_puts(p, g_Line3 + sizeof(g_Line3), "  OS=10 RT=OK");

    p = buf_puts(g_Line4, g_Line4 + sizeof(g_Line4), "XXD HDR: ");
    p = buf_put_u32(p, g_Line4 + sizeof(g_Line4), g_HexLen);
    p = buf_puts(p, g_Line4 + sizeof(g_Line4), " B  CRC32=0x");
    buf_put_hex8(p, g_Line4 + sizeof(g_Line4), g_HexCrc);
}

/* Action 1: Run 3-utility blocking-pipe pipeline */
static void do_run_pipeline(void) {
    uint64_t f0  = query_proc_info(APEX64_PROC_INFO_OPEN_FILES);
    uint64_t p0  = query_proc_info(APEX64_PROC_INFO_ACTIVE_PIPES);
    uint64_t pr0 = query_proc_info(APEX64_PROC_INFO_ACTIVE_PROCS);
    uint64_t s0  = query_proc_info(APEX64_PROC_INFO_ACTIVE_SYNC);
    uint64_t fn0 = query_proc_info(APEX64_PROC_INFO_ACTIVE_FINDS);

    read_tag_from_edit();
    int32_t sel = (int32_t)SendMessageW(g_hListPreset, LB_GETCURSEL, 0ULL, 0LL);
    if (sel >= 0 && sel <= 2) g_Preset = sel;

    uint32_t doc_len = 0U;
    if (!read_whole_file("\\APEX\\M27DOC.MD", g_DocBuf, MAX_DOC_BUF, &doc_len) ||
        doc_len != M27_DOC_EXP_LEN || crc32_ieee(g_DocBuf, doc_len) != M27_DOC_EXP_CRC) {
        fail_state("read_doc", doc_len);
        return;
    }

    RUN_RES r_md = run_child_piped("\\APEX\\MD2HTML.EXE", "\\APEX\\MD2HTML.EXE --github",
                                   g_DocBuf, doc_len, 0, g_HtmBuf, MAX_PIPE_BUF, g_ErrBuf, MAX_ERR_BUF);
    if (!r_md.ok || r_md.exit_code != 0U || r_md.out_trunc || r_md.feed_err || r_md.out_len == 0U) {
        fail_state("md2html", r_md.exit_code);
        return;
    }
    g_HtmLen = r_md.out_len;
    g_HtmCrc = crc32_ieee(g_HtmBuf, g_HtmLen);

    RUN_RES r_gz = run_child_piped("\\APEX\\MINIGZIP.EXE", "\\APEX\\MINIGZIP.EXE -c -6",
                                   g_HtmBuf, g_HtmLen, 0, g_GzBuf, MAX_PIPE_BUF, g_ErrBuf, MAX_ERR_BUF);
    if (!r_gz.ok || r_gz.exit_code != 0U || r_gz.out_trunc || r_gz.feed_err ||
        r_gz.out_len < 18U || g_GzBuf[0] != 0x1FU || g_GzBuf[1] != 0x8BU || g_GzBuf[9] != 0x0AU) {
        fail_state("minigzip_c", r_gz.exit_code);
        return;
    }
    g_GzLen = r_gz.out_len;
    g_GzCrc = crc32_ieee(g_GzBuf, g_GzLen);

    RUN_RES r_rt = run_child_piped("\\APEX\\MINIGZIP.EXE", "\\APEX\\MINIGZIP.EXE -d -c",
                                   g_GzBuf, g_GzLen, 0, g_RtBuf, MAX_PIPE_BUF, g_ErrBuf, MAX_ERR_BUF);
    if (!r_rt.ok || r_rt.exit_code != 0U || r_rt.out_trunc || r_rt.feed_err || r_rt.out_len != g_HtmLen) {
        fail_state("minigzip_d", r_rt.exit_code);
        return;
    }
    for (uint32_t i = 0U; i < g_HtmLen; ++i) {
        if (g_RtBuf[i] != g_HtmBuf[i]) {
            fail_state("minigzip_rt_cmp", i);
            return;
        }
    }

    /* XXD.EXE -l 48 reads only the first 48 B of 4,915 B HTML and exits early (broken_stdin_ok=1, matching ext_m27.c) */
    RUN_RES r_xx = run_child_piped("\\APEX\\XXD.EXE", "\\APEX\\XXD.EXE -l 48",
                                   g_RtBuf, g_HtmLen, 1, g_HexBuf, MAX_HEX_BUF, g_ErrBuf, MAX_ERR_BUF);
    if (!r_xx.ok || r_xx.exit_code != 0U || r_xx.out_trunc || r_xx.out_len != 204U || r_xx.feed_written < 48U) {
        fail_state("xxd", r_xx.out_len);
        return;
    }
    g_HexLen = r_xx.out_len;
    g_HexCrc = crc32_ieee(g_HexBuf, g_HexLen);

    uint32_t leaks = count_live_leaks(f0, p0, pr0, s0, fn0);
    if (leaks != 0U) {
        fail_state("run_leaks", leaks);
        return;
    }

    g_HasProcessed = 1;
    paint_swatch_dib(COL_SW_PROCESSED);
    paint_stages_dib(COL_STAGE_OK, COL_STAGE_OK, COL_STAGE_OK);
    update_summary_lines_from_results("PROCESSED");
    set_line(g_Line5, sizeof(g_Line5), "STATUS : READY TO SAVE TO C:\\M28");

    static const uint16_t kStW[] = u"STATE: PROCESSED (MD4C+ZLIB+XXD)";
    SetWindowTextW(g_hStaticStatus, kStW);
    g_RunPending = 1;
    InvalidateRect(g_hwndMain, NULL, 1);
}

/* Action 2: Persist outputs + NOTE.TXT + STATE.TXT to C:\M28 */
static void do_save_files(void) {
    if (!g_HasProcessed) {
        fail_state("save_before_run", 0U);
        return;
    }
    uint64_t f0  = query_proc_info(APEX64_PROC_INFO_OPEN_FILES);
    uint64_t p0  = query_proc_info(APEX64_PROC_INFO_ACTIVE_PIPES);
    uint64_t pr0 = query_proc_info(APEX64_PROC_INFO_ACTIVE_PROCS);
    uint64_t s0  = query_proc_info(APEX64_PROC_INFO_ACTIVE_SYNC);
    uint64_t fn0 = query_proc_info(APEX64_PROC_INFO_ACTIVE_FINDS);

    if (!CreateDirectoryA("\\M28", NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        fail_state("mkdir_m28", GetLastError());
        return;
    }

    read_tag_from_edit();
    char *np = (char *)g_NoteBuf;
    char *ne = np + MAX_NOTE_BUF;
    np = buf_puts(np, ne, "preset=");
    np = buf_put_u32(np, ne, (uint32_t)g_Preset);
    np = buf_puts(np, ne, " tag=");
    np = buf_puts(np, ne, g_Tag);
    np = buf_puts(np, ne, "\n");
    g_NoteLen = (uint32_t)(np - (char *)g_NoteBuf);
    g_NoteCrc = crc32_ieee(g_NoteBuf, g_NoteLen);

    if (!write_whole_file("\\M28\\DOC.HTM", g_HtmBuf, g_HtmLen))   { fail_state("wr_htm", g_HtmLen); return; }
    if (!write_whole_file("\\M28\\DOC.GZ",  g_GzBuf,  g_GzLen))    { fail_state("wr_gz",  g_GzLen);  return; }
    if (!write_whole_file("\\M28\\HDR.HEX", g_HexBuf, g_HexLen))   { fail_state("wr_hex", g_HexLen); return; }
    if (!write_whole_file("\\M28\\NOTE.TXT", g_NoteBuf, g_NoteLen)){ fail_state("wr_note", g_NoteLen); return; }

    char *sp = (char *)g_StateBuf;
    char *se = sp + MAX_STATE_BUF;
    sp = buf_puts(sp, se, "DOC.HTM ");  sp = buf_put_u32(sp, se, g_HtmLen);  sp = buf_puts(sp, se, " "); sp = buf_put_hex8(sp, se, g_HtmCrc);  sp = buf_puts(sp, se, "\n");
    sp = buf_puts(sp, se, "DOC.GZ ");   sp = buf_put_u32(sp, se, g_GzLen);   sp = buf_puts(sp, se, " "); sp = buf_put_hex8(sp, se, g_GzCrc);   sp = buf_puts(sp, se, "\n");
    sp = buf_puts(sp, se, "HDR.HEX ");  sp = buf_put_u32(sp, se, g_HexLen);  sp = buf_puts(sp, se, " "); sp = buf_put_hex8(sp, se, g_HexCrc);  sp = buf_puts(sp, se, "\n");
    sp = buf_puts(sp, se, "NOTE.TXT "); sp = buf_put_u32(sp, se, g_NoteLen); sp = buf_puts(sp, se, " "); sp = buf_put_hex8(sp, se, g_NoteCrc); sp = buf_puts(sp, se, "\n");
    g_StateLen = (uint32_t)(sp - (char *)g_StateBuf);
    g_StateCrc = crc32_ieee(g_StateBuf, g_StateLen);

    if (!write_whole_file("\\M28\\STATE.TXT", g_StateBuf, g_StateLen)) { fail_state("wr_state", g_StateLen); return; }

    uint32_t leaks = count_live_leaks(f0, p0, pr0, s0, fn0);
    if (leaks != 0U) { fail_state("save_leaks", leaks); return; }

    paint_swatch_dib(COL_SW_SAVED);
    paint_stages_dib(COL_STAGE_OK, COL_STAGE_OK, COL_STAGE_OK);
    update_summary_lines_from_results("SAVED");
    char *lp = buf_puts(g_Line5, g_Line5 + sizeof(g_Line5), "SAVED  : 5 FILES  STATE_CRC=0x");
    buf_put_hex8(lp, g_Line5 + sizeof(g_Line5), g_StateCrc);

    static const uint16_t kStW[] = u"STATE: SAVED TO C:\\M28 (5 FILES)";
    SetWindowTextW(g_hStaticStatus, kStW);
    g_SavePending = 1;
    InvalidateRect(g_hwndMain, NULL, 1);
}

/* Action 3: Negative child utility error path (missing input file) */
static void do_bad_input(void) {
    uint64_t f0  = query_proc_info(APEX64_PROC_INFO_OPEN_FILES);
    uint64_t p0  = query_proc_info(APEX64_PROC_INFO_ACTIVE_PIPES);
    uint64_t pr0 = query_proc_info(APEX64_PROC_INFO_ACTIVE_PROCS);
    uint64_t s0  = query_proc_info(APEX64_PROC_INFO_ACTIVE_SYNC);
    uint64_t fn0 = query_proc_info(APEX64_PROC_INFO_ACTIVE_FINDS);

    RUN_RES r = run_child_piped("\\APEX\\MD2HTML.EXE", "\\APEX\\MD2HTML.EXE \\M28\\MISSING.MD",
                                NULL, 0U, 0, g_RtBuf, MAX_PIPE_BUF, g_ErrBuf, MAX_ERR_BUF);
    uint32_t leaks = count_live_leaks(f0, p0, pr0, s0, fn0);
    if (!r.ok || r.exit_code == 0U || r.err_len == 0U ||
        !str_contains(g_ErrBuf, r.err_len, "Cannot open") || leaks != 0U) {
        fail_state("neg_bad_input", r.exit_code);
        return;
    }

    paint_swatch_dib(COL_SW_ERROR);
    paint_stages_dib(COL_STAGE_ERR, COL_STAGE_OK, COL_STAGE_OK);
    char *lp = buf_puts(g_Line5, g_Line5 + sizeof(g_Line5), "NEG OK : MD2HTML RC=");
    lp = buf_put_u32(lp, g_Line5 + sizeof(g_Line5), r.exit_code);
    lp = buf_puts(lp, g_Line5 + sizeof(g_Line5), " STDERR=");
    lp = buf_put_u32(lp, g_Line5 + sizeof(g_Line5), r.err_len);
    buf_puts(lp, g_Line5 + sizeof(g_Line5), " B");

    static const uint16_t kStW[] = u"STATE: ERROR RECOVERED (RC=1)";
    SetWindowTextW(g_hStaticStatus, kStW);
    g_NegRc = r.exit_code;
    g_NegErrLen = r.err_len;
    g_NegPending = 1;
    InvalidateRect(g_hwndMain, NULL, 1);
}

/* Parse a manifest line "<NAME> <dec_len> <HEX8>\n" */
static int parse_state_line(const char **pp, const char *end, const char *exp_name,
                            uint32_t *out_len, uint32_t *out_crc) {
    const char *p = *pp;
    uint32_t nlen = str_len_a(exp_name);
    if ((uint32_t)(end - p) < nlen + 11U) return 0;
    for (uint32_t i = 0U; i < nlen; ++i) {
        if (p[i] != exp_name[i]) return 0;
    }
    p += nlen;
    if (*p != ' ') return 0;
    p++;
    uint32_t val = 0U;
    int digs = 0;
    while (p < end && *p >= '0' && *p <= '9') {
        val = val * 10U + (uint32_t)(*p - '0');
        p++;
        digs++;
    }
    if (digs == 0 || p >= end || *p != ' ') return 0;
    p++;
    if ((end - p) < 8) return 0;
    uint32_t crc = 0U;
    for (int i = 0; i < 8; ++i) {
        char c = p[i];
        uint32_t d;
        if (c >= '0' && c <= '9')      d = (uint32_t)(c - '0');
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(10 + c - 'A');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(10 + c - 'a');
        else return 0;
        crc = (crc << 4) | d;
    }
    p += 8;
    if (p < end && *p == '\r') p++;
    if (p >= end || *p != '\n') return 0;
    p++;
    *pp = p;
    *out_len = val;
    *out_crc = crc;
    return 1;
}

/* Action 4: Reopen & verify saved C:\M28\* after cold reboot */
static void do_reopen_files(void) {
    uint64_t f0  = query_proc_info(APEX64_PROC_INFO_OPEN_FILES);
    uint64_t p0  = query_proc_info(APEX64_PROC_INFO_ACTIVE_PIPES);
    uint64_t pr0 = query_proc_info(APEX64_PROC_INFO_ACTIVE_PROCS);
    uint64_t s0  = query_proc_info(APEX64_PROC_INFO_ACTIVE_SYNC);
    uint64_t fn0 = query_proc_info(APEX64_PROC_INFO_ACTIVE_FINDS);

    if (!read_whole_file("\\M28\\STATE.TXT", g_StateBuf, MAX_STATE_BUF, &g_StateLen) || g_StateLen == 0U) {
        fail_state("rd_state", 0U); return;
    }
    g_StateCrc = crc32_ieee(g_StateBuf, g_StateLen);

    uint32_t eh_len = 0U, eh_crc = 0U;
    uint32_t eg_len = 0U, eg_crc = 0U;
    uint32_t ex_len = 0U, ex_crc = 0U;
    uint32_t en_len = 0U, en_crc = 0U;
    const char *sp = (const char *)g_StateBuf;
    const char *se = sp + g_StateLen;
    if (!parse_state_line(&sp, se, "DOC.HTM",  &eh_len, &eh_crc) ||
        !parse_state_line(&sp, se, "DOC.GZ",   &eg_len, &eg_crc) ||
        !parse_state_line(&sp, se, "HDR.HEX",  &ex_len, &ex_crc) ||
        !parse_state_line(&sp, se, "NOTE.TXT", &en_len, &en_crc) ||
        sp != se) {
        fail_state("parse_state", g_StateLen); return;
    }

    if (!read_whole_file("\\M28\\DOC.HTM", g_HtmBuf, MAX_PIPE_BUF, &g_HtmLen))   { fail_state("rd_htm", 0U); return; }
    if (!read_whole_file("\\M28\\DOC.GZ",  g_GzBuf,  MAX_PIPE_BUF, &g_GzLen))    { fail_state("rd_gz",  0U); return; }
    if (!read_whole_file("\\M28\\HDR.HEX", g_HexBuf, MAX_HEX_BUF,  &g_HexLen))   { fail_state("rd_hex", 0U); return; }
    if (!read_whole_file("\\M28\\NOTE.TXT", g_NoteBuf, MAX_NOTE_BUF, &g_NoteLen)){ fail_state("rd_note", 0U); return; }

    g_HtmCrc  = crc32_ieee(g_HtmBuf,  g_HtmLen);
    g_GzCrc   = crc32_ieee(g_GzBuf,   g_GzLen);
    g_HexCrc  = crc32_ieee(g_HexBuf,  g_HexLen);
    g_NoteCrc = crc32_ieee(g_NoteBuf, g_NoteLen);

    if (g_HtmLen != eh_len || g_HtmCrc != eh_crc)   { fail_state("chk_htm",  g_HtmCrc);  return; }
    if (g_GzLen  != eg_len || g_GzCrc  != eg_crc)   { fail_state("chk_gz",   g_GzCrc);   return; }
    if (g_HexLen != ex_len || g_HexCrc != ex_crc)   { fail_state("chk_hex",  g_HexCrc);  return; }
    if (g_NoteLen != en_len || g_NoteCrc != en_crc) { fail_state("chk_note", g_NoteCrc); return; }

    /* Parse "preset=<d> tag=<str>\n" */
    const char *np = (const char *)g_NoteBuf;
    const char *ne = np + g_NoteLen;
    static const char kPfx[] = "preset=";
    if ((uint32_t)(ne - np) < 13U) { fail_state("note_short", g_NoteLen); return; }
    for (int i = 0; i < 7; ++i) {
        if (np[i] != kPfx[i]) { fail_state("note_pfx", (uint32_t)i); return; }
    }
    np += 7;
    if (*np < '0' || *np > '2') { fail_state("note_preset", (uint32_t)(uint8_t)*np); return; }
    g_Preset = (int32_t)(*np - '0');
    np++;
    static const char kTagPfx[] = " tag=";
    for (int i = 0; i < 5; ++i) {
        if (np >= ne || np[i] != kTagPfx[i]) { fail_state("note_tagpfx", (uint32_t)i); return; }
    }
    np += 5;
    uint32_t ti = 0U;
    while (np < ne && *np != '\n' && *np != '\r' && ti < MAX_TAG_LEN) {
        g_Tag[ti++] = *np++;
    }
    g_Tag[ti] = '\0';

    /* Restore controls to reflect persisted state */
    SendMessageW(g_hListPreset, LB_SETCURSEL, (uint64_t)(uint32_t)g_Preset, 0LL);
    uint16_t wtag[MAX_TAG_LEN + 1U];
    for (uint32_t i = 0U; i < ti; ++i) wtag[i] = (uint16_t)(uint8_t)g_Tag[i];
    wtag[ti] = 0U;
    SetWindowTextW(g_hEditTag, wtag);

    uint32_t leaks = count_live_leaks(f0, p0, pr0, s0, fn0);
    if (leaks != 0U) { fail_state("reopen_leaks", leaks); return; }

    g_HasProcessed = 1;
    paint_swatch_dib(COL_SW_REOPENED);
    paint_stages_dib(COL_STAGE_OK, COL_STAGE_OK, COL_STAGE_OK);
    update_summary_lines_from_results("REOPENED");
    char *lp = buf_puts(g_Line5, g_Line5 + sizeof(g_Line5), "VERIFY : 5/5 CRC OK  STATE=0x");
    buf_put_hex8(lp, g_Line5 + sizeof(g_Line5), g_StateCrc);

    static const uint16_t kStW[] = u"STATE: REOPENED FROM C:\\M28";
    SetWindowTextW(g_hStaticStatus, kStW);
    g_ReopenPending = 1;
    InvalidateRect(g_hwndMain, NULL, 1);
}

static int64_t __attribute__((ms_abi)) main_wndproc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    switch (msg) {
        case WM_CREATE: {
            static const uint16_t kClsStatic[]  = u"STATIC";
            static const uint16_t kClsList[]    = u"LISTBOX";
            static const uint16_t kClsEdit[]    = u"EDIT";
            static const uint16_t kClsButton[]  = u"BUTTON";

            static const uint16_t kTitleW[]     = u"APEX DOC STUDIO - DESKTOP PE64";
            static const uint16_t kStatusW[]    = u"STATE: IDLE - READY";
            static const uint16_t kP0[]         = u"MD2HTML ONLY";
            static const uint16_t kP1[]         = u"GFM+ZLIB+XXD";
            static const uint16_t kP2[]         = u"ZLIB ROUNDTRIP";
            static const uint16_t kEmpty[]      = u"";
            static const uint16_t kBtnRun[]     = u"Run Pipeline";
            static const uint16_t kBtnSave[]    = u"Save C:\\M28";
            static const uint16_t kBtnReopen[]  = u"Reopen Saved";
            static const uint16_t kBtnBad[]     = u"Bad Input";
            static const uint16_t kBtnClose[]   = u"Close";

            g_hStaticTitle = CreateWindowExW(0U, kClsStatic, kTitleW, WS_CHILD | WS_VISIBLE,
                                             16, 12, 420, 22, hwnd, (void *)(uintptr_t)ID_STATIC_TITLE, g_hInst, NULL);
            g_hStaticStatus = CreateWindowExW(0U, kClsStatic, kStatusW, WS_CHILD | WS_VISIBLE,
                                              16, 40, 420, 22, hwnd, (void *)(uintptr_t)ID_STATIC_STATUS, g_hInst, NULL);

            g_hListPreset = CreateWindowExW(0U, kClsList, kEmpty,
                                            WS_CHILD | WS_VISIBLE | WS_BORDER | LBS_NOTIFY,
                                            16, 86, 260, 76, hwnd, (void *)(uintptr_t)ID_LIST_PRESET, g_hInst, NULL);
            SendMessageW(g_hListPreset, LB_ADDSTRING, 0ULL, (int64_t)(uintptr_t)kP0);
            SendMessageW(g_hListPreset, LB_ADDSTRING, 0ULL, (int64_t)(uintptr_t)kP1);
            SendMessageW(g_hListPreset, LB_ADDSTRING, 0ULL, (int64_t)(uintptr_t)kP2);
            SendMessageW(g_hListPreset, LB_SETCURSEL, 0ULL, 0LL);

            g_hEditTag = CreateWindowExW(0U, kClsEdit, kEmpty,
                                         WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP,
                                         16, 184, 380, 28, hwnd, (void *)(uintptr_t)ID_EDIT_TAG, g_hInst, NULL);
            SendMessageW(g_hEditTag, EM_LIMITTEXT, (uint64_t)MAX_TAG_LEN, 0LL);

            CreateWindowExW(0U, kClsButton, kBtnRun,    WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                            16,  236, 118, 34, hwnd, (void *)(uintptr_t)ID_BTN_RUN,    g_hInst, NULL);
            CreateWindowExW(0U, kClsButton, kBtnSave,   WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                            144, 236, 118, 34, hwnd, (void *)(uintptr_t)ID_BTN_SAVE,   g_hInst, NULL);
            CreateWindowExW(0U, kClsButton, kBtnReopen, WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                            272, 236, 118, 34, hwnd, (void *)(uintptr_t)ID_BTN_REOPEN, g_hInst, NULL);
            CreateWindowExW(0U, kClsButton, kBtnBad,    WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                            400, 236, 112, 34, hwnd, (void *)(uintptr_t)ID_BTN_BAD,    g_hInst, NULL);
            CreateWindowExW(0U, kClsButton, kBtnClose,  WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                            522, 236, 110, 34, hwnd, (void *)(uintptr_t)ID_BTN_CLOSE,  g_hInst, NULL);
            return 0LL;
        }
        case WM_COMMAND: {
            uint32_t cid  = (uint32_t)(wp & 0xFFFFULL);
            uint32_t code = (uint32_t)((wp >> 16) & 0xFFFFULL);
            if (cid == ID_LIST_PRESET && code == LBN_SELCHANGE) {
                int32_t sel = (int32_t)SendMessageW(g_hListPreset, LB_GETCURSEL, 0ULL, 0LL);
                if (sel >= 0 && sel <= 2) g_Preset = sel;
                log_str("[EXTM28_PRESET] sel="); log_u32((uint32_t)g_Preset); log_str("\n");
                return 0LL;
            }
            if (cid == ID_EDIT_TAG && code == EN_CHANGE) {
                read_tag_from_edit();
                log_str("[EXTM28_EDIT] len="); log_u32(str_len_a(g_Tag));
                log_str(" text="); log_str(g_Tag); log_str("\n");
                return 0LL;
            }
            if (code == BN_CLICKED) {
                if (cid == ID_BTN_RUN)         { do_run_pipeline(); return 0LL; }
                else if (cid == ID_BTN_SAVE)   { do_save_files();   return 0LL; }
                else if (cid == ID_BTN_REOPEN) { do_reopen_files(); return 0LL; }
                else if (cid == ID_BTN_BAD)    { do_bad_input();    return 0LL; }
                else if (cid == ID_BTN_CLOSE)  { DestroyWindow(hwnd); return 0LL; }
            }
            return 0LL;
        }
        case WM_PAINT: {
            PAINTSTRUCT64 ps;
            void *hdc = BeginPaint(hwnd, &ps);
            if (hdc) {
                RECT64 bg = { 0, 0, 648, 435 };
                FillRect(hdc, &bg, g_hbrBg);

                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, RGB_CR(0xD8, 0xE4, 0xF2));
                static const char kLblPreset[] = "PIPELINE PRESET:";
                static const char kLblTag[]    = "PERSISTED NOTE TAG:";
                static const char kLblStages[] = "MD4C     ZLIB     XXD";
                TextOutA(hdc, 16,  68,  kLblPreset, (int32_t)str_len_a(kLblPreset));
                TextOutA(hdc, 16,  167, kLblTag,    (int32_t)str_len_a(kLblTag));
                TextOutA(hdc, 460, 134, kLblStages, (int32_t)str_len_a(kLblStages));

                void *mdc = CreateCompatibleDC(hdc);
                if (mdc) {
                    if (g_hbmSwatch) {
                        void *old = SelectObject(mdc, g_hbmSwatch);
                        BitBlt(hdc, 452, 12, SWATCH_W, SWATCH_H, mdc, 0, 0, SRCCOPY);
                        SelectObject(mdc, old);
                    }
                    if (g_hbmStages) {
                        void *old = SelectObject(mdc, g_hbmStages);
                        BitBlt(hdc, 452, 102, STAGES_W, STAGES_H, mdc, 0, 0, SRCCOPY);
                        SelectObject(mdc, old);
                    }
                    DeleteDC(mdc);
                }

                RECT64 panel = { 16, 286, 632, 420 };
                FillRect(hdc, &panel, g_hbrPanel);
                SetTextColor(hdc, RGB_CR(0xE8, 0xF0, 0xF8));
                TextOutA(hdc, 28, 298, g_Line1, (int32_t)str_len_a(g_Line1));
                TextOutA(hdc, 28, 320, g_Line2, (int32_t)str_len_a(g_Line2));
                TextOutA(hdc, 28, 342, g_Line3, (int32_t)str_len_a(g_Line3));
                TextOutA(hdc, 28, 364, g_Line4, (int32_t)str_len_a(g_Line4));
                TextOutA(hdc, 28, 386, g_Line5, (int32_t)str_len_a(g_Line5));
            }
            EndPaint(hwnd, &ps);
            /* Emit serial sync markers strictly AFTER EndPaint commits DIBs + Ring 3 children */
            if (!g_ReadySent) {
                g_ReadySent = 1;
                log_str("[EXTM28_READY] hwnd=OK controls=9 dib=2\n");
            }
            if (g_RunPending) {
                g_RunPending = 0;
                log_str("[EXTM28_RUN] preset="); log_u32((uint32_t)g_Preset);
                log_str(" htm="); log_u32(g_HtmLen); log_str(":"); log_hex8(g_HtmCrc);
                log_str(" gz=");  log_u32(g_GzLen);  log_str(":"); log_hex8(g_GzCrc);
                log_str(" rt=OK xxd="); log_u32(g_HexLen); log_str(":"); log_hex8(g_HexCrc);
                log_str(" tag="); log_str(g_Tag);
                log_str(" leaks=0\n");
            }
            if (g_SavePending) {
                g_SavePending = 0;
                log_str("[EXTM28_SAVE] dir=C:\\M28 files=5 note_len="); log_u32(g_NoteLen);
                log_str(" state_crc="); log_hex8(g_StateCrc);
                log_str(" leaks=0\n");
                log_str("[EXTM28_FLUSH] dir=C:\\M28 files=5 flushed=5 status=OK\n");
            }
            if (g_NegPending) {
                g_NegPending = 0;
                log_str("[EXTM28_NEG] rc="); log_u32(g_NegRc);
                log_str(" stderr_len="); log_u32(g_NegErrLen);
                log_str(" leaks=0\n");
            }
            if (g_ReopenPending) {
                g_ReopenPending = 0;
                log_str("[EXTM28_REOPEN] files=5 preset="); log_u32((uint32_t)g_Preset);
                log_str(" tag="); log_str(g_Tag);
                log_str(" htm="); log_u32(g_HtmLen); log_str(":"); log_hex8(g_HtmCrc);
                log_str(" gz=");  log_u32(g_GzLen);  log_str(":"); log_hex8(g_GzCrc);
                log_str(" xxd="); log_u32(g_HexLen); log_str(":"); log_hex8(g_HexCrc);
                log_str(" state_crc="); log_hex8(g_StateCrc);
                log_str(" leaks=0\n");
            }
            return 0LL;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0LL;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0LL;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static void *create_topdown_dib(int32_t w, int32_t h, uint32_t **out_bits) {
    BITMAPINFOHEADER64 bmi;
    zero_mem(&bmi, sizeof(bmi));
    bmi.biSize        = (uint32_t)sizeof(bmi);
    bmi.biWidth       = w;
    bmi.biHeight      = -h; /* top-down */
    bmi.biPlanes      = 1U;
    bmi.biBitCount    = 32U;
    bmi.biCompression = BI_RGB;
    void *bits = NULL;
    void *hbm = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0U);
    if (out_bits) *out_bits = (uint32_t *)bits;
    return hbm;
}

void __attribute__((ms_abi, noreturn)) WinMainCRTStartup(void) {
    g_hOut  = GetStdHandle(STD_OUTPUT_HANDLE);
    g_hInst = GetModuleHandleW(NULL);

    g_Tag[0] = '\0';
    set_line(g_Line1, sizeof(g_Line1), "MODE   : IDLE  INPUT=\\APEX\\M27DOC.MD (3225 B)");
    set_line(g_Line2, sizeof(g_Line2), "MD2HTML: (not run)");
    set_line(g_Line3, sizeof(g_Line3), "MINIGZP: (not run)");
    set_line(g_Line4, sizeof(g_Line4), "XXD HDR: (not run)");
    set_line(g_Line5, sizeof(g_Line5), "STATUS : SELECT PRESET, TYPE TAG, CLICK RUN OR REOPEN");

    g_hbrBg    = CreateSolidBrush(RGB_CR(0x1E, 0x29, 0x3B));
    g_hbrPanel = CreateSolidBrush(RGB_CR(0x11, 0x18, 0x27));
    g_hbmSwatch = create_topdown_dib(SWATCH_W, SWATCH_H, &g_bitsSwatch);
    g_hbmStages = create_topdown_dib(STAGES_W, STAGES_H, &g_bitsStages);
    if (!g_hbrBg || !g_hbrPanel || !g_hbmSwatch || !g_bitsSwatch || !g_hbmStages || !g_bitsStages) {
        log_str("[EXTM28_FAIL] where=init_gdi\n");
        ExitProcess(1U);
    }
    paint_swatch_dib(COL_SW_IDLE);
    paint_stages_dib(COL_STAGE_IDLE, COL_STAGE_IDLE, COL_STAGE_IDLE);

    static const uint16_t kClassName[] = u"ApexM28DocStudio";
    static const uint16_t kWinTitle[]  = u"APEX DOC STUDIO";

    WNDCLASSW64 wc;
    zero_mem(&wc, sizeof(wc));
    wc.lpfnWndProc   = main_wndproc;
    wc.hInstance     = g_hInst;
    wc.hbrBackground = g_hbrBg;
    wc.lpszClassName = kClassName;
    if (!RegisterClassW(&wc)) {
        log_str("[EXTM28_FAIL] where=RegisterClassW\n");
        ExitProcess(2U);
    }

    g_hwndMain = CreateWindowExW(0U, kClassName, kWinTitle,
                                 WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                 60, 48, 660, 468, NULL, NULL, g_hInst, NULL);
    if (!g_hwndMain) {
        log_str("[EXTM28_FAIL] where=CreateWindowExW\n");
        ExitProcess(3U);
    }

    ShowWindow(g_hwndMain, SW_SHOW);
    InvalidateRect(g_hwndMain, NULL, 1);
    UpdateWindow(g_hwndMain);

    MSG64 msg;
    while (GetMessageW(&msg, NULL, 0U, 0U) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_hbmSwatch) { DeleteObject(g_hbmSwatch); g_hbmSwatch = NULL; g_bitsSwatch = NULL; }
    if (g_hbmStages) { DeleteObject(g_hbmStages); g_hbmStages = NULL; g_bitsStages = NULL; }
    if (g_hbrPanel)  { DeleteObject(g_hbrPanel);  g_hbrPanel  = NULL; }
    if (g_hbrBg)     { DeleteObject(g_hbrBg);     g_hbrBg     = NULL; }
    UnregisterClassW(kClassName, g_hInst);

    APEX_GUI_STATS st;
    zero_mem(&st, sizeof(st));
    (void)query_gui_stats(&st);

    uint32_t exit_code = g_HadFatal ? 10U : 0U;
    log_str("[EXTM28_EXIT] code="); log_u32(exit_code);
    log_str(" gdi_wins="); log_u32(st.ActiveWindows);
    log_str(" gdi_brushes="); log_u32(st.ActiveBrushes);
    log_str(" gdi_dcs="); log_u32(st.ActiveDcs);
    log_str("\n");
    ExitProcess(exit_code);
}
