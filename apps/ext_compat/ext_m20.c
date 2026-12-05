/*
 * Auberon-OS — Milestone 20 External Ring 3 Win64 GUI Application (EXTM20.EXE)
 *
 * Compiled externally by x86_64-w64-mingw32-gcc with -Wl,--subsystem,windows
 * and real PE32+ imports from KERNEL32.DLL, USER32.DLL, and GDI32.DLL.
 *
 * Exercises:
 *   RegisterClassW -> CreateWindowExW (WM_CREATE in Ring 3) -> ShowWindow ->
 *   GetMessageW / TranslateMessage / DispatchMessageW (zero KeUserModeCallback) ->
 *   WM_PAINT (BeginPaint, CreateSolidBrush, FillRect, SelectObject, PatBlt,
 *   SetBkMode, SetTextColor, TextOutW, DeleteObject, EndPaint) ->
 *   [M20_PAINTED] serial sync -> QMP send-key ret -> WM_KEYDOWN(VK_RETURN) +
 *   WM_CHAR('\r') -> InvalidateRect -> repaint state 1 -> [M20_INPUT_ACK] ->
 *   QMP send-key esc -> DestroyWindow (WM_DESTROY) -> PostQuitMessage(0) ->
 *   UnregisterClassW -> double-delete negative check -> 0 leaked GUI resources.
 */
#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE ((uint32_t)-11)

#define WS_OVERLAPPED     0x00000000U
#define WS_CAPTION        0x00C00000U
#define WS_SYSMENU        0x00080000U
#define WS_VISIBLE        0x10000000U
#define SW_SHOW           5

#define WM_CREATE         0x0001U
#define WM_DESTROY        0x0002U
#define WM_PAINT          0x000FU
#define WM_CLOSE          0x0010U
#define WM_QUIT           0x0012U
#define WM_KEYDOWN        0x0100U
#define WM_CHAR           0x0102U

#define VK_RETURN         0x0DULL
#define VK_ESCAPE         0x1BULL

#define TRANSPARENT       1
#define PATCOPY           0x00F00021U

#define RGB_CR(r, g, b)   ((uint32_t)(((uint32_t)(r) & 0xFFU) | \
                           (((uint32_t)(g) & 0xFFU) << 8) | \
                           (((uint32_t)(b) & 0xFFU) << 16)))

typedef int64_t (__attribute__((ms_abi)) *WNDPROC64)(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);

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

typedef struct _M20_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} M20_GUI_STATS;

/* KERNEL32.DLL imports */
__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const void *buf, uint32_t n, uint32_t *w, void *res);
__declspec(dllimport) void *   __attribute__((ms_abi)) GetModuleHandleW(const uint16_t *lpModuleName);
__declspec(dllimport) void     __attribute__((ms_abi)) ExitProcess(uint32_t code);

/* USER32.DLL imports */
__declspec(dllimport) uint16_t __attribute__((ms_abi)) RegisterClassW(const WNDCLASSW64 *wc);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) UnregisterClassW(const uint16_t *name, void *hinst);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateWindowExW(uint32_t ex, const uint16_t *cls, const uint16_t *title, uint32_t style, int32_t x, int32_t y, int32_t w, int32_t h, void *parent, void *menu, void *hinst, void *param);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) DestroyWindow(void *hwnd);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ShowWindow(void *hwnd, int32_t cmd);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) GetMessageW(MSG64 *msg, void *hwnd, uint32_t fmin, uint32_t fmax);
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
__declspec(dllimport) void *   __attribute__((ms_abi)) SelectObject(void *hdc, void *obj);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) SetTextColor(void *hdc, uint32_t cr);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetBkMode(void *hdc, int32_t mode);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) TextOutW(void *hdc, int32_t x, int32_t y, const uint16_t *s, int32_t c);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) PatBlt(void *hdc, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rop);

static const uint16_t kClassName[] = u"ApexM20GuiClass";
static const uint16_t kWndTitle[]  = u"AUBERON M20 RING 3 GUI";
static const uint16_t kText0[]     = u"M20 STATE 0: PRESS ENTER";
static const uint16_t kText1[]     = u"M20 STATE 1: ENTER ACK - ESC TO CLOSE";

static void    *g_Stdout;
static int32_t  g_State;
static int32_t  g_CreateSeen;
static int32_t  g_PaintCount;
static int32_t  g_ReportedPaint;
static int32_t  g_GotReturn;
static int32_t  g_GotCharReturn;
static int32_t  g_ReportedAck;
static int32_t  g_DestroySeen;
static int32_t  g_GdiError;
static void    *g_LastDeletedBrush;

static void write_str(const char *s) {
    uint32_t len = 0;
    while (s[len]) len++;
    uint32_t written = 0;
    (void)WriteConsoleA(g_Stdout, s, len, &written, NULL);
}

static int32_t query_gui_stats(M20_GUI_STATS *out) {
    register uint64_t r10 __asm__("r10") = (uint64_t)(uintptr_t)out;
    register uint64_t rdx __asm__("rdx") = 0ULL;
    register uint64_t r8  __asm__("r8")  = 0ULL;
    register uint64_t r9  __asm__("r9")  = 0ULL;
    uint64_t ret;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret), "+r"(r10), "+r"(rdx), "+r"(r8), "+r"(r9)
        : "a"(0x1015ULL)
        : "rcx", "r11", "memory"
    );
    return (int32_t)ret;
}

static void fail_exit(const char *msg, uint32_t code) {
    write_str("[EXTM20] FAIL: ");
    write_str(msg);
    write_str("\n");
    ExitProcess(code);
}

static int64_t __attribute__((ms_abi)) M20WndProc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    if (msg == WM_CREATE) {
        g_CreateSeen++;
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT64 ps;
        uint8_t *raw = (uint8_t *)&ps;
        for (size_t i = 0; i < sizeof(ps); ++i) raw[i] = 0;

        void *hdc = BeginPaint(hwnd, &ps);
        if (!hdc) {
            g_GdiError = 1;
            return 0;
        }

        RECT64 cr;
        cr.left = 0; cr.top = 0; cr.right = 0; cr.bottom = 0;
        if (!GetClientRect(hwnd, &cr) || cr.right != 548 || cr.bottom != 347) {
            g_GdiError = 2;
        }

        uint32_t c_bg, c_banner, c_a, c_b;
        if (g_State == 0) {
            c_bg     = RGB_CR(0x18, 0x24, 0x3C);
            c_banner = RGB_CR(0x20, 0x60, 0xE0);
            c_a      = RGB_CR(0xE0, 0x30, 0x30);
            c_b      = RGB_CR(0xF0, 0xB0, 0x10);
        } else {
            c_bg     = RGB_CR(0x14, 0x2E, 0x20);
            c_banner = RGB_CR(0x18, 0xB8, 0x58);
            c_a      = RGB_CR(0x20, 0xD0, 0xD0);
            c_b      = RGB_CR(0xA8, 0x38, 0xE8);
        }

        void *hbr_bg  = CreateSolidBrush(c_bg);
        void *hbr_ban = CreateSolidBrush(c_banner);
        void *hbr_a   = CreateSolidBrush(c_a);
        void *hbr_b   = CreateSolidBrush(c_b);
        if (!hbr_bg || !hbr_ban || !hbr_a || !hbr_b) {
            g_GdiError = 3;
        } else {
            RECT64 r_full;
            r_full.left = 0; r_full.top = 0; r_full.right = cr.right; r_full.bottom = cr.bottom;
            if (!FillRect(hdc, &r_full, hbr_bg)) g_GdiError = 4;

            RECT64 r_ban;
            r_ban.left = 24; r_ban.top = 24; r_ban.right = 524; r_ban.bottom = 124;
            if (!FillRect(hdc, &r_ban, hbr_ban)) g_GdiError = 5;

            RECT64 r_a;
            r_a.left = 24; r_a.top = 148; r_a.right = 224; r_a.bottom = 248;
            if (!FillRect(hdc, &r_a, hbr_a)) g_GdiError = 6;

            void *old_br = SelectObject(hdc, hbr_b);
            if (!old_br) g_GdiError = 7;
            if (!PatBlt(hdc, 248, 148, 200, 100, PATCOPY)) g_GdiError = 8;
            if (old_br) (void)SelectObject(hdc, old_br);

            (void)SetBkMode(hdc, TRANSPARENT);
            (void)SetTextColor(hdc, RGB_CR(0xFF, 0xFF, 0xFF));
            if (g_State == 0) {
                if (!TextOutW(hdc, 40, 272, kText0, 24)) g_GdiError = 9;
            } else {
                if (!TextOutW(hdc, 40, 272, kText1, 37)) g_GdiError = 10;
            }
        }

        if (hbr_bg  && !DeleteObject(hbr_bg))  g_GdiError = 11;
        if (hbr_ban && !DeleteObject(hbr_ban)) g_GdiError = 12;
        if (hbr_a   && !DeleteObject(hbr_a))   g_GdiError = 13;
        if (hbr_b) {
            if (!DeleteObject(hbr_b)) g_GdiError = 14;
            g_LastDeletedBrush = hbr_b;
        }

        if (!EndPaint(hwnd, &ps)) g_GdiError = 15;
        g_PaintCount++;

        if (g_State == 0 && !g_ReportedPaint) {
            g_ReportedPaint = 1;
            write_str("[M20_PAINTED] frame=1 state=0 client=548x347\n");
        } else if (g_State == 1 && !g_ReportedAck) {
            g_ReportedAck = 1;
            write_str("[M20_INPUT_ACK] frame=2 state=1 vk=0x0D\n");
        }
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        if (wp == VK_RETURN && g_State == 0) {
            g_GotReturn = 1;
            g_State = 1;
            (void)InvalidateRect(hwnd, NULL, 1);
            return 0;
        }
        if (wp == VK_ESCAPE && g_State == 1) {
            (void)DestroyWindow(hwnd);
            return 0;
        }
        return 0;
    }
    if (msg == WM_CHAR) {
        if (wp == 0x0DULL) g_GotCharReturn = 1;
        return 0;
    }
    if (msg == WM_DESTROY) {
        g_DestroySeen++;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void __attribute__((ms_abi, noreturn)) WinMainCRTStartup(void) {
    g_Stdout = GetStdHandle(STD_OUTPUT_HANDLE);
    void *hinst = GetModuleHandleW(NULL);

    WNDCLASSW64 wc;
    wc.style         = 0U;
    wc._pad0         = 0U;
    wc.lpfnWndProc   = M20WndProc;
    wc.cbClsExtra    = 0;
    wc.cbWndExtra    = 0;
    wc.hInstance     = hinst;
    wc.hIcon         = NULL;
    wc.hCursor       = LoadCursorW(NULL, (const uint16_t *)(uintptr_t)32512U);
    wc.hbrBackground = NULL;
    wc.lpszMenuName  = NULL;
    wc.lpszClassName = kClassName;

    uint16_t atom = RegisterClassW(&wc);
    if (atom == 0U) fail_exit("RegisterClassW failed", 1U);

    /* Duplicate class registration must fail cleanly */
    if (RegisterClassW(&wc) != 0U) fail_exit("duplicate RegisterClassW succeeded", 2U);

    void *hwnd = CreateWindowExW(
        0U, kClassName, kWndTitle,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        120, 90, 560, 380,
        NULL, NULL, hinst, NULL
    );
    if (!hwnd) fail_exit("CreateWindowExW failed", 3U);
    if (g_CreateSeen != 1) fail_exit("WM_CREATE not delivered in Ring 3", 4U);

    (void)ShowWindow(hwnd, SW_SHOW);

    MSG64 msg;
    int32_t gm;
    while ((gm = GetMessageW(&msg, NULL, 0U, 0U)) > 0) {
        (void)TranslateMessage(&msg);
        (void)DispatchMessageW(&msg);
    }
    if (gm < 0) fail_exit("GetMessageW returned -1", 5U);
    if (msg.message != WM_QUIT || msg.wParam != 0ULL) fail_exit("unexpected WM_QUIT payload", 6U);

    if (!UnregisterClassW(kClassName, hinst)) fail_exit("UnregisterClassW failed", 7U);

    /* Double-delete of a GDI brush must fail cleanly */
    if (g_LastDeletedBrush && DeleteObject(g_LastDeletedBrush) != 0) {
        fail_exit("double DeleteObject succeeded", 8U);
    }

    if (g_GdiError != 0) fail_exit("GDI render error inside WM_PAINT", 9U);
    if (g_PaintCount < 2 || !g_GotReturn || !g_GotCharReturn || g_DestroySeen != 1) {
        fail_exit("incomplete GUI lifecycle state", 10U);
    }

    M20_GUI_STATS st;
    st.ActiveWindows = 99U;
    st.ActiveBrushes = 99U;
    st.ActiveDcs     = 99U;
    if (query_gui_stats(&st) < 0 || st.ActiveWindows != 0U || st.ActiveBrushes != 0U || st.ActiveDcs != 0U) {
        fail_exit("leaked GUI/GDI handles after DestroyWindow", 11U);
    }

    write_str("[EXTM20] External Ring 3 GUI lifecycle PASS (create=1, paint=2, vk_ret=1, wm_char=1, destroy=1, quit=0, win=0, gdi=0, dc=0)\n");
    ExitProcess(0U);
    for (;;) {}
}
