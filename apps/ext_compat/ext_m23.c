/*
 * Apex OS — Milestone 23 External Ring 3 Multi-Window Input & Routing App (EXTM23.EXE)
 *
 * Compiled externally by x86_64-w64-mingw32-gcc with -Wl,--subsystem,windows
 * and real PE32+ imports from KERNEL32.DLL, USER32.DLL, and GDI32.DLL.
 * Zero KeUserModeCallback — pure Ring 3 GetMessageW/TranslateMessage/DispatchMessageW.
 *
 * Deterministic serial-synced test matrix (two overlapping windows WndA & WndB):
 *   1. Initial state: WndB created atop WndA -> focus=B, WindowFromPoint checks, [M23_READY]
 *   2. Key 'b' -> reaches ONLY WndB (WM_KEYDOWN + WM_CHAR), orange swatch, [M23_KEY_B]
 *   3. Left-click overlap (395,315) -> hits ONLY WndB (cx=129,cy=118), WndA obscured=0, [M23_CLICK_OV_B]
 *   4. Left-click exposed WndA (150,108) -> raises WndA, WM_KILLFOCUS(B), WM_SETFOCUS(A),
 *      WM_LBUTTONDOWN/UP(A, cx=64,cy=11), repaints both windows, [M23_FOCUS_A]
 *   5. Key 'a' -> reaches ONLY WndA, gold swatch, [M23_KEY_A]
 *   6. Left-click overlap (395,315) -> hits ONLY WndA (cx=309,cy=218), WndB obscured=0, [M23_CLICK_OV_A]
 *   7. Right-click WndA (215,108) -> WM_RBUTTONDOWN/UP(A, cx=129,cy=11), magenta swatch, [M23_RCLICK_A]
 *   8. Left-click desktop (720,300) (ignored) + left-click WndA [X] (427,82) -> WM_CLOSE ->
 *      queues canary msg to WndA before DestroyWindow(WndA) to prove stale-message purge,
 *      verifies stale PostMessageW/DestroyWindow/SetFocus fail, focus transfers to WndB, [M23_CLOSED_A]
 *   9. Key 'c' + left-click WndB (460,220) -> cyan swatch + b_lbtn=2, [M23_AFTER_CLOSE_B]
 *  10. Key ESC -> destroys WndB, PostQuitMessage(0), UnregisterClassW, 0 leaked handles -> [EXTM23] PASS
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
#define WM_SETFOCUS       0x0007U
#define WM_KILLFOCUS      0x0008U
#define WM_PAINT          0x000FU
#define WM_CLOSE          0x0010U
#define WM_QUIT           0x0012U
#define WM_KEYDOWN        0x0100U
#define WM_CHAR           0x0102U
#define WM_MOUSEMOVE      0x0200U
#define WM_LBUTTONDOWN    0x0201U
#define WM_LBUTTONUP      0x0202U
#define WM_RBUTTONDOWN    0x0204U
#define WM_RBUTTONUP      0x0205U
#define WM_USER_STALE_A   0x0401U
#define WM_USER_PURGE_A   0x0402U

#define MK_LBUTTON        0x0001ULL
#define MK_RBUTTON        0x0002ULL

#define VK_ESCAPE         0x1BULL
#define TRANSPARENT       1

#define ERROR_INVALID_WINDOW_HANDLE 1400U

#define RGB_CR(r, g, b)   ((uint32_t)(((uint32_t)(r) & 0xFFU) | \
                           (((uint32_t)(g) & 0xFFU) << 8) | \
                           (((uint32_t)(b) & 0xFFU) << 16)))

typedef int64_t (__attribute__((ms_abi)) *WNDPROC64)(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);

typedef struct _POINT64 {
    int32_t x;
    int32_t y;
} POINT64;

_Static_assert(sizeof(POINT64) == 8, "POINT64 must be 8 bytes");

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

typedef struct _M23_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} M23_GUI_STATS;

/* KERNEL32.DLL imports */
__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const void *buf, uint32_t n, uint32_t *w, void *res);
__declspec(dllimport) void *   __attribute__((ms_abi)) GetModuleHandleW(const uint16_t *lpModuleName);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetLastError(void);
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
__declspec(dllimport) int32_t  __attribute__((ms_abi)) PostMessageW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);
__declspec(dllimport) void     __attribute__((ms_abi)) PostQuitMessage(int32_t code);
__declspec(dllimport) void *   __attribute__((ms_abi)) BeginPaint(void *hwnd, PAINTSTRUCT64 *ps);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) EndPaint(void *hwnd, const PAINTSTRUCT64 *ps);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) InvalidateRect(void *hwnd, const RECT64 *rc, int32_t erase);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) FillRect(void *hdc, const RECT64 *rc, void *hbr);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) GetClientRect(void *hwnd, RECT64 *rc);
__declspec(dllimport) void *   __attribute__((ms_abi)) LoadCursorW(void *hinst, const uint16_t *name);
__declspec(dllimport) void *   __attribute__((ms_abi)) GetFocus(void);
__declspec(dllimport) void *   __attribute__((ms_abi)) SetFocus(void *hwnd);
__declspec(dllimport) void *   __attribute__((ms_abi)) GetActiveWindow(void);
__declspec(dllimport) void *   __attribute__((ms_abi)) WindowFromPoint(POINT64 pt);

/* GDI32.DLL imports */
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateSolidBrush(uint32_t cr);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) DeleteObject(void *obj);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) SetTextColor(void *hdc, uint32_t cr);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetBkMode(void *hdc, int32_t mode);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) TextOutW(void *hdc, int32_t x, int32_t y, const uint16_t *s, int32_t c);

static const uint16_t kClassName[] = u"ApexM23RoutingClass";
static const uint16_t kTitleA[]    = u"APEX M23 WINDOW A";
static const uint16_t kTitleB[]    = u"APEX M23 WINDOW B";
static const uint16_t kLabelA[]    = u"WND A";
static const uint16_t kLabelB[]    = u"WND B";

static void    *g_Stdout;
static void    *g_HwndA;
static void    *g_HwndB;
static void    *g_SavedHwndA;
static int32_t  g_ClosedA;
static int32_t  g_ClosedB;

static int32_t  g_FocusedIsA;
static int32_t  g_FocusedIsB;
static int32_t  g_SetFocusA;
static int32_t  g_KillFocusA;
static int32_t  g_SetFocusB;
static int32_t  g_KillFocusB;

static int32_t  g_PaintA;
static int32_t  g_PaintB;
static int32_t  g_NeedPaintA;
static int32_t  g_NeedPaintB;

static int32_t  g_KeyA;
static int32_t  g_CharA;
static int32_t  g_KeyB;
static int32_t  g_CharB;
static int32_t  g_GotKeyA;
static int32_t  g_GotKeyB;
static int32_t  g_GotKeyC;

static int32_t  g_ALBtnDown;
static int32_t  g_ALBtnUp;
static int32_t  g_ARBtnDown;
static int32_t  g_ARBtnUp;
static int32_t  g_BLBtnDown;
static int32_t  g_BLBtnUp;
static int32_t  g_BRBtnDown;
static int32_t  g_MouseMoves;

static int32_t  g_LastACx, g_LastACy;
static int32_t  g_LastARCx, g_LastARCy;
static int32_t  g_LastBCx, g_LastBCy;
static int32_t  g_CurMsgPtX, g_CurMsgPtY;
static int32_t  g_LastASx, g_LastASy;
static int32_t  g_LastBSx, g_LastBSy;

static int32_t  g_StalePostRet   = -1;
static int32_t  g_StaleDestRet   = -1;
static int32_t  g_StaleFocusNull = 0;
static uint32_t g_StalePostErr   = 0;
static int32_t  g_StaleMsgSeen   = 0;
static int32_t  g_GdiErr         = 0;

/* Step milestone emission flags (0..8) */
static int32_t  g_Step = 0;
static int32_t  g_GotFocusBAfterClose = 0;

static void write_str(const char *s) {
    uint32_t len = 0;
    while (s[len]) len++;
    uint32_t written = 0;
    (void)WriteConsoleA(g_Stdout, s, len, &written, NULL);
}

static void write_i32(int32_t v) {
    char buf[16];
    int pos = 0;
    uint32_t uv;
    if (v < 0) {
        buf[pos++] = '-';
        uv = (uint32_t)(-(v + 1)) + 1U;
    } else {
        uv = (uint32_t)v;
    }
    char rev[12];
    int rlen = 0;
    if (uv == 0U) {
        rev[rlen++] = '0';
    } else {
        while (uv > 0U) {
            rev[rlen++] = (char)('0' + (uv % 10U));
            uv /= 10U;
        }
    }
    while (rlen > 0) buf[pos++] = rev[--rlen];
    buf[pos] = '\0';
    write_str(buf);
}

static int32_t query_gui_stats(M23_GUI_STATS *out) {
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
    write_str("[EXTM23] FAIL: ");
    write_str(msg);
    write_str("\n");
    ExitProcess(code);
}

static int32_t lp_get_x(int64_t lp) {
    return (int32_t)(int16_t)(uint16_t)((uint64_t)lp & 0xFFFFULL);
}

static int32_t lp_get_y(int64_t lp) {
    return (int32_t)(int16_t)(uint16_t)(((uint64_t)lp >> 16) & 0xFFFFULL);
}

static void paint_solid(void *hdc, int32_t l, int32_t t, int32_t r, int32_t b, uint32_t cr) {
    void *hbr = CreateSolidBrush(cr);
    if (!hbr) { g_GdiErr = 10; return; }
    RECT64 rc;
    rc.left = l; rc.top = t; rc.right = r; rc.bottom = b;
    if (!FillRect(hdc, &rc, hbr)) g_GdiErr = 11;
    if (!DeleteObject(hbr)) g_GdiErr = 12;
}

static void maybe_emit_step_markers(void) {
    if (g_Step == 0 && g_PaintA >= 1 && g_PaintB >= 1 &&
        g_SetFocusA >= 1 && g_KillFocusA >= 1 && g_SetFocusB >= 1 &&
        !g_NeedPaintA && !g_NeedPaintB) {
        g_Step = 1;
        write_str("[M23_READY] focus=B a_paint="); write_i32(g_PaintA);
        write_str(" b_paint="); write_i32(g_PaintB);
        write_str(" kill_a="); write_i32(g_KillFocusA);
        write_str(" set_b="); write_i32(g_SetFocusB);
        write_str("\n");
    } else if (g_Step == 1 && g_GotKeyB && g_CharB == 1 && !g_NeedPaintB) {
        if (g_KeyA != 0 || g_CharA != 0) fail_exit("key 'b' leaked to unfocused WndA", 20U);
        g_Step = 2;
        write_str("[M23_KEY_B] target=B a_keys="); write_i32(g_KeyA);
        write_str(" b_keys="); write_i32(g_KeyB);
        write_str(" b_chars="); write_i32(g_CharB);
        write_str("\n");
    } else if (g_Step == 2 && g_BLBtnDown == 1 && g_BLBtnUp == 1) {
        if (g_ALBtnDown != 0 || g_ALBtnUp != 0) fail_exit("overlap click leaked to obscured WndA", 21U);
        if (g_LastBCx != 129 || g_LastBCy != 118 || g_LastBSx != 395 || g_LastBSy != 315) {
            fail_exit("overlap WndB click coordinates mismatch", 22U);
        }
        g_Step = 3;
        write_str("[M23_CLICK_OV_B] target=B cx="); write_i32(g_LastBCx);
        write_str(" cy="); write_i32(g_LastBCy);
        write_str(" sx="); write_i32(g_LastBSx);
        write_str(" sy="); write_i32(g_LastBSy);
        write_str(" a_lbtn="); write_i32(g_ALBtnDown);
        write_str(" b_lbtn="); write_i32(g_BLBtnDown);
        write_str("\n");
    } else if (g_Step == 3 && g_ALBtnDown == 1 && g_ALBtnUp == 1 &&
               g_KillFocusB >= 1 && g_SetFocusA >= 2 &&
               !g_NeedPaintA && !g_NeedPaintB) {
        if (GetFocus() != g_HwndA || GetActiveWindow() != g_HwndA) {
            fail_exit("GetFocus/GetActiveWindow did not switch to WndA", 23U);
        }
        POINT64 pov; pov.x = 340; pov.y = 260;
        if (WindowFromPoint(pov) != g_HwndA) {
            fail_exit("WindowFromPoint in overlap did not update to raised WndA", 24U);
        }
        if (g_LastACx != 64 || g_LastACy != 11 || g_LastASx != 150 || g_LastASy != 108) {
            fail_exit("exposed WndA click coordinates mismatch", 25U);
        }
        g_Step = 4;
        write_str("[M23_FOCUS_A] target=A cx="); write_i32(g_LastACx);
        write_str(" cy="); write_i32(g_LastACy);
        write_str(" sx="); write_i32(g_LastASx);
        write_str(" sy="); write_i32(g_LastASy);
        write_str(" focus_a="); write_i32(g_SetFocusA);
        write_str(" kill_b="); write_i32(g_KillFocusB);
        write_str(" a_lbtn="); write_i32(g_ALBtnDown);
        write_str(" b_lbtn="); write_i32(g_BLBtnDown);
        write_str("\n");
    } else if (g_Step == 4 && g_GotKeyA && g_CharA == 1 && !g_NeedPaintA) {
        if (g_KeyB != 1 || g_CharB != 1) fail_exit("key 'a' leaked to unfocused WndB", 26U);
        g_Step = 5;
        write_str("[M23_KEY_A] target=A a_keys="); write_i32(g_KeyA);
        write_str(" a_chars="); write_i32(g_CharA);
        write_str(" b_keys="); write_i32(g_KeyB);
        write_str("\n");
    } else if (g_Step == 5 && g_ALBtnDown == 2 && g_ALBtnUp == 2) {
        if (g_BLBtnDown != 1 || g_BLBtnUp != 1) fail_exit("overlap click leaked to obscured WndB", 27U);
        if (g_LastACx != 309 || g_LastACy != 218 || g_LastASx != 395 || g_LastASy != 315) {
            fail_exit("overlap WndA click coordinates mismatch", 28U);
        }
        g_Step = 6;
        write_str("[M23_CLICK_OV_A] target=A cx="); write_i32(g_LastACx);
        write_str(" cy="); write_i32(g_LastACy);
        write_str(" sx="); write_i32(g_LastASx);
        write_str(" sy="); write_i32(g_LastASy);
        write_str(" a_lbtn="); write_i32(g_ALBtnDown);
        write_str(" b_lbtn="); write_i32(g_BLBtnDown);
        write_str("\n");
    } else if (g_Step == 6 && g_ARBtnDown == 1 && g_ARBtnUp == 1 && !g_NeedPaintA) {
        if (g_BRBtnDown != 0) fail_exit("right-click leaked to WndB", 29U);
        if (g_LastARCx != 129 || g_LastARCy != 11) fail_exit("right-click WndA coords mismatch", 30U);
        g_Step = 7;
        write_str("[M23_RCLICK_A] target=A cx="); write_i32(g_LastARCx);
        write_str(" cy="); write_i32(g_LastARCy);
        write_str(" a_rbtn="); write_i32(g_ARBtnDown);
        write_str(" b_rbtn="); write_i32(g_BRBtnDown);
        write_str("\n");
    } else if (g_Step == 7 && g_ClosedA && g_GotFocusBAfterClose && !g_NeedPaintB) {
        if (g_ALBtnDown != 2 || g_BLBtnDown != 1) {
            fail_exit("desktop click or close button misrouted as client click", 31U);
        }
        if (g_StalePostRet != 0 || g_StalePostErr != ERROR_INVALID_WINDOW_HANDLE ||
            g_StaleDestRet != 0 || !g_StaleFocusNull) {
            fail_exit("stale-HWND rejection check failed", 32U);
        }
        g_Step = 8;
        write_str("[M23_CLOSED_A] focus=B a_lbtn="); write_i32(g_ALBtnDown);
        write_str(" b_lbtn="); write_i32(g_BLBtnDown);
        write_str(" stale_post="); write_i32(g_StalePostRet);
        write_str(" stale_destroy="); write_i32(g_StaleDestRet);
        write_str(" stale_err="); write_i32((int32_t)g_StalePostErr);
        write_str("\n");
    } else if (g_Step == 8 && g_GotKeyC && g_CharB == 2 &&
               g_BLBtnDown == 2 && g_BLBtnUp == 2 && !g_NeedPaintB) {
        if (g_LastBCx != 194 || g_LastBCy != 23 || g_LastBSx != 460 || g_LastBSy != 220) {
            fail_exit("post-close WndB click coordinates mismatch", 33U);
        }
        g_Step = 9;
        write_str("[M23_AFTER_CLOSE_B] target=B b_keys="); write_i32(g_KeyB);
        write_str(" b_chars="); write_i32(g_CharB);
        write_str(" b_lbtn="); write_i32(g_BLBtnDown);
        write_str(" cx="); write_i32(g_LastBCx);
        write_str(" cy="); write_i32(g_LastBCy);
        write_str("\n");
    }
}

static int64_t __attribute__((ms_abi)) M23WndProc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    if (msg == WM_USER_STALE_A || msg == WM_USER_PURGE_A) {
        g_StaleMsgSeen++;
        return 0;
    }
    if (msg == WM_CREATE) {
        return 0;
    }
    if (msg == WM_SETFOCUS) {
        if (hwnd == g_HwndA) {
            g_FocusedIsA = 1;
            g_FocusedIsB = 0;
            g_SetFocusA++;
            if (g_SetFocusA >= 2) {
                g_NeedPaintA = 1;
                g_NeedPaintB = 1;
            }
        } else if (hwnd == g_HwndB) {
            g_FocusedIsB = 1;
            g_FocusedIsA = 0;
            g_SetFocusB++;
            if (g_ClosedA) {
                g_GotFocusBAfterClose = 1;
                g_NeedPaintB = 1;
            }
        }
        return 0;
    }
    if (msg == WM_KILLFOCUS) {
        if (hwnd == g_HwndA) {
            g_FocusedIsA = 0;
            g_KillFocusA++;
        } else if (hwnd == g_HwndB) {
            g_FocusedIsB = 0;
            g_KillFocusB++;
        }
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT64 ps;
        uint8_t *raw = (uint8_t *)&ps;
        for (size_t i = 0; i < sizeof(ps); ++i) raw[i] = 0;
        void *hdc = BeginPaint(hwnd, &ps);
        if (!hdc) { g_GdiErr = 1; return 0; }

        RECT64 cr;
        cr.left = 0; cr.top = 0; cr.right = 0; cr.bottom = 0;
        if (!GetClientRect(hwnd, &cr)) { g_GdiErr = 2; }

        if (hwnd == g_HwndA) {
            if (cr.right != 348 || cr.bottom != 267) g_GdiErr = 3;
            uint32_t bg = g_FocusedIsA ? RGB_CR(0x20, 0x80, 0xF0) : RGB_CR(0x1E, 0x3A, 0x8A);
            paint_solid(hdc, 0, 0, cr.right, cr.bottom, bg);
            if (g_GotKeyA) {
                paint_solid(hdc, 20, 20, 120, 80, RGB_CR(0xF0, 0xC0, 0x10));
            }
            if (g_ARBtnDown > 0) {
                paint_solid(hdc, 20, 100, 120, 160, RGB_CR(0xE0, 0x30, 0xD0));
            }
            (void)SetBkMode(hdc, TRANSPARENT);
            (void)SetTextColor(hdc, RGB_CR(0xFF, 0xFF, 0xFF));
            (void)TextOutW(hdc, 20, 248, kLabelA, 5);
            g_PaintA++;
            g_NeedPaintA = 0;
        } else if (hwnd == g_HwndB) {
            if (cr.right != 368 || cr.bottom != 267) g_GdiErr = 4;
            uint32_t bg = g_FocusedIsB ? RGB_CR(0x18, 0xC8, 0x60) : RGB_CR(0x14, 0x53, 0x2D);
            paint_solid(hdc, 0, 0, cr.right, cr.bottom, bg);
            if (g_GotKeyC) {
                paint_solid(hdc, 220, 60, 320, 120, RGB_CR(0x18, 0xD8, 0xE8));
            }
            if (g_GotKeyB) {
                paint_solid(hdc, 220, 140, 320, 200, RGB_CR(0xF0, 0x78, 0x18));
            }
            (void)SetBkMode(hdc, TRANSPARENT);
            (void)SetTextColor(hdc, RGB_CR(0xFF, 0xFF, 0xFF));
            (void)TextOutW(hdc, 20, 248, kLabelB, 5);
            g_PaintB++;
            g_NeedPaintB = 0;
        }
        if (!EndPaint(hwnd, &ps)) g_GdiErr = 5;
        return 0;
    }
    if (msg == WM_MOUSEMOVE) {
        g_MouseMoves++;
        return 0;
    }
    if (msg == WM_LBUTTONDOWN) {
        if ((wp & MK_LBUTTON) == 0ULL) fail_exit("WM_LBUTTONDOWN missing MK_LBUTTON", 40U);
        if (hwnd == g_HwndA) {
            g_ALBtnDown++;
            g_LastACx = lp_get_x(lp);
            g_LastACy = lp_get_y(lp);
            g_LastASx = g_CurMsgPtX;
            g_LastASy = g_CurMsgPtY;
        } else if (hwnd == g_HwndB) {
            g_BLBtnDown++;
            g_LastBCx = lp_get_x(lp);
            g_LastBCy = lp_get_y(lp);
            g_LastBSx = g_CurMsgPtX;
            g_LastBSy = g_CurMsgPtY;
        }
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        if (hwnd == g_HwndA) g_ALBtnUp++;
        else if (hwnd == g_HwndB) g_BLBtnUp++;
        return 0;
    }
    if (msg == WM_RBUTTONDOWN) {
        if ((wp & MK_RBUTTON) == 0ULL) fail_exit("WM_RBUTTONDOWN missing MK_RBUTTON", 41U);
        if (hwnd == g_HwndA) {
            g_ARBtnDown++;
            g_LastARCx = lp_get_x(lp);
            g_LastARCy = lp_get_y(lp);
            g_NeedPaintA = 1;
            (void)InvalidateRect(hwnd, NULL, 0);
        } else if (hwnd == g_HwndB) {
            g_BRBtnDown++;
        }
        return 0;
    }
    if (msg == WM_RBUTTONUP) {
        if (hwnd == g_HwndA) g_ARBtnUp++;
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        if (hwnd == g_HwndA) {
            g_KeyA++;
            if (wp == 'A') {
                g_GotKeyA = 1;
                g_NeedPaintA = 1;
                (void)InvalidateRect(hwnd, NULL, 0);
            }
        } else if (hwnd == g_HwndB) {
            if (wp == VK_ESCAPE && g_Step == 9) {
                (void)DestroyWindow(hwnd);
                return 0;
            }
            g_KeyB++;
            if (wp == 'B') {
                g_GotKeyB = 1;
                g_NeedPaintB = 1;
                (void)InvalidateRect(hwnd, NULL, 0);
            } else if (wp == 'C') {
                g_GotKeyC = 1;
                g_NeedPaintB = 1;
                (void)InvalidateRect(hwnd, NULL, 0);
            }
        }
        return 0;
    }
    if (msg == WM_CHAR) {
        if (hwnd == g_HwndA && wp == 'a') g_CharA++;
        else if (hwnd == g_HwndB && (wp == 'b' || wp == 'c')) g_CharB++;
        return 0;
    }
    if (msg == WM_CLOSE) {
        if (hwnd == g_HwndA && !g_ClosedA) {
            void *old_a = g_HwndA;
            g_SavedHwndA = old_a;
            /* Enqueue a canary message targeting WndA right before destroying it */
            if (!PostMessageW(old_a, WM_USER_PURGE_A, 0xDEADULL, 0)) {
                fail_exit("canary PostMessageW to live WndA failed", 42U);
            }
            if (!DestroyWindow(old_a)) {
                fail_exit("DestroyWindow(WndA) failed", 43U);
            }
            g_HwndA = NULL;
            g_ClosedA = 1;
            g_NeedPaintB = 1;

            /* Verify stale-HWND operations fail safely after destruction */
            g_StalePostRet = PostMessageW(old_a, WM_USER_STALE_A, 0x1234ULL, 0);
            g_StalePostErr = GetLastError();
            g_StaleDestRet = DestroyWindow(old_a);
            g_StaleFocusNull = (SetFocus(old_a) == NULL) ? 1 : 0;

            if (GetFocus() != g_HwndB) {
                fail_exit("focus did not deterministically transfer to WndB on WndA close", 44U);
            }
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (msg == WM_DESTROY) {
        if (hwnd == g_HwndB) {
            g_ClosedB = 1;
            g_HwndB = NULL;
            PostQuitMessage(0);
        }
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
    wc.lpfnWndProc   = M23WndProc;
    wc.cbClsExtra    = 0;
    wc.cbWndExtra    = 0;
    wc.hInstance     = hinst;
    wc.hIcon         = NULL;
    wc.hCursor       = LoadCursorW(NULL, (const uint16_t *)(uintptr_t)32512U);
    wc.hbrBackground = NULL;
    wc.lpszMenuName  = NULL;
    wc.lpszClassName = kClassName;

    if (RegisterClassW(&wc) == 0U) fail_exit("RegisterClassW failed", 1U);

    g_NeedPaintA = 1;
    g_HwndA = CreateWindowExW(
        0U, kClassName, kTitleA,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        80, 70, 360, 300,
        NULL, NULL, hinst, NULL
    );
    if (!g_HwndA) fail_exit("CreateWindowExW(WndA) failed", 2U);
    (void)ShowWindow(g_HwndA, SW_SHOW);

    g_NeedPaintB = 1;
    g_HwndB = CreateWindowExW(
        0U, kClassName, kTitleB,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        260, 170, 380, 300,
        NULL, NULL, hinst, NULL
    );
    if (!g_HwndB) fail_exit("CreateWindowExW(WndB) failed", 3U);
    (void)ShowWindow(g_HwndB, SW_SHOW);

    /* Initial focus & hit-test sanity checks */
    if (GetFocus() != g_HwndB || GetActiveWindow() != g_HwndB) {
        fail_exit("initial focus not on topmost WndB", 4U);
    }
    POINT64 pt_ov; pt_ov.x = 340; pt_ov.y = 260;
    POINT64 pt_a;  pt_a.x  = 150; pt_a.y  = 150;
    POINT64 pt_d;  pt_d.x  = 720; pt_d.y  = 300;
    if (WindowFromPoint(pt_ov) != g_HwndB) fail_exit("WindowFromPoint(overlap) != WndB", 5U);
    if (WindowFromPoint(pt_a)  != g_HwndA) fail_exit("WindowFromPoint(exposed A) != WndA", 6U);
    if (WindowFromPoint(pt_d)  != NULL)    fail_exit("WindowFromPoint(desktop) != NULL", 7U);

    MSG64 msg;
    int32_t gm;
    while ((gm = GetMessageW(&msg, NULL, 0U, 0U)) > 0) {
        g_CurMsgPtX = msg.pt.x;
        g_CurMsgPtY = msg.pt.y;
        (void)TranslateMessage(&msg);
        (void)DispatchMessageW(&msg);
        maybe_emit_step_markers();
    }
    if (gm < 0) fail_exit("GetMessageW returned -1", 8U);
    if (msg.message != WM_QUIT || msg.wParam != 0ULL) fail_exit("unexpected WM_QUIT", 9U);

    if (!UnregisterClassW(kClassName, hinst)) fail_exit("UnregisterClassW failed", 10U);
    if (g_GdiErr != 0) fail_exit("GDI error inside WM_PAINT", 11U);
    if (g_StaleMsgSeen != 0) fail_exit("destroyed window received purged/stale message", 12U);
    if (!g_ClosedA || !g_ClosedB || g_Step != 9) fail_exit("incomplete M23 step progression", 13U);
    if (g_MouseMoves < 1) fail_exit("no WM_MOUSEMOVE observed", 14U);
    if (GetFocus() != NULL) fail_exit("GetFocus() non-NULL after all windows destroyed", 15U);

    M23_GUI_STATS st;
    st.ActiveWindows = 99U; st.ActiveBrushes = 99U; st.ActiveDcs = 99U;
    if (query_gui_stats(&st) < 0 || st.ActiveWindows != 0U || st.ActiveBrushes != 0U || st.ActiveDcs != 0U) {
        fail_exit("leaked GUI/GDI handles after closing both windows", 16U);
    }

    write_str("[EXTM23] Multi-window input & routing PASS (focus_switches=3, keys=a:1/b:2, lbtn=a:2/b:2, rbtn=a:1/b:0, stale_purged=1, moves=");
    write_i32(g_MouseMoves);
    write_str(", win=0, gdi=0, dc=0)\n");
    ExitProcess(0U);
    for (;;) {}
}
