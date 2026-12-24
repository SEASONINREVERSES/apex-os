/*
 * Apex OS — Clean-Room Ring 3 PE32+ USER32.DLL (Milestones 20/23/26)
 *
 * Strictly Ring 3 Win64 message pump, WndProc dispatch, and pure Ring 3
 * child control classes (BUTTON, EDIT, LISTBOX, STATIC) with zero
 * KeUserModeCallback kernel-to-user upcalls and no cross-import on GDI32.DLL.
 */
#include <stdint.h>
#include <stddef.h>

/* Shadow SSDT64 ordinals */
#define U32_M67_SYSCALL_WORKAREA     0x2064ULL
#define U32_M67_SYSCALL_CREATE_WND   0x2065ULL
#define U32_M67_SYSCALL_DESTROY_WND  0x2066ULL
#define U32_M67_SYSCALL_LAYERED      0x2067ULL
#define U32_M67_SYSCALL_SHELL_HOOK   0x2068ULL
#define U32_M67_SYSCALL_ANCESTOR     0x2069ULL
#define U32_M67_SYSCALL_THREAD_INPUT 0x206AULL
#define U32_M67_SYSCALL_SEND_TIMEOUT 0x206BULL
#define U32_M67_SYSCALL_THREAD_MSG   0x206CULL
#define U32_M67_SYSCALL_MAX_RECT     0x206DULL
#define U32_SYSCALL_CREATE_WND_EX      0x1006ULL
#define U32_SYSCALL_DESTROY_WND        0x1007ULL
#define U32_SYSCALL_GET_CLIENT_RECT    0x1008ULL
#define U32_SYSCALL_POST_MSG           0x1009ULL
#define U32_SYSCALL_PEEK_MSG           0x100AULL
#define U32_SYSCALL_INVALIDATE_RECT    0x100BULL
#define U32_SYSCALL_SHOW_WND           0x100CULL
#define U32_SYSCALL_BEGIN_PAINT        0x100DULL
#define U32_SYSCALL_END_PAINT          0x100EULL
#define U32_SYSCALL_GDI_CREATE_BRUSH   0x100FULL
#define U32_SYSCALL_GDI_DELETE_OBJECT  0x1010ULL
#define U32_SYSCALL_GDI_FILL_RECT      0x1011ULL
#define U32_SYSCALL_GDI_TEXT_OUT       0x1012ULL
#define U32_SYSCALL_GDI_SET_DC_STATE   0x1013ULL
#define U32_SYSCALL_WAIT_EVENT         0x1014ULL
#define U32_SYSCALL_QUERY_STATS        0x1015ULL
#define U32_SYSCALL_FOCUS_OP           0x1016ULL
#define U32_SYSCALL_GDI_CLIP_OP        0x101AULL
#define U32_SYSCALL_GDI_TEXT_EXTENT    0x101BULL

#define U32_FOCUS_OP_GET_FOCUS         0ULL
#define U32_FOCUS_OP_SET_FOCUS         1ULL
#define U32_FOCUS_OP_WND_FROM_POINT    2ULL

#define U32_STOCK_BASE                 0x6F00ULL
#define U32_PROP_TEXT_COLOR            0ULL
#define U32_PROP_BK_COLOR              1ULL
#define U32_PROP_BK_MODE               2ULL

#define U32_CLIP_OP_SELECT_RGN         1ULL
#define U32_CLIP_OP_INTERSECT_RECT     2ULL
#define U32_RGN_NULLREGION             1U

#define U32_STATUS_PENDING             ((int32_t)0x00000103L)

/* Win32 error codes */
#define U32_ERR_NOT_ENOUGH_MEMORY      8U
#define U32_ERR_INVALID_PARAMETER      87U
#define U32_ERR_INVALID_WINDOW_HANDLE  1400U
#define U32_ERR_CANNOT_FIND_WND_CLASS  1407U
#define U32_ERR_CLASS_ALREADY_EXISTS   1410U
#define U32_ERR_CLASS_DOES_NOT_EXIST   1411U

/* Window styles */
#define U32_WS_CHILD                   0x40000000U
#define U32_WS_VISIBLE                 0x10000000U
#define U32_WS_DISABLED                0x08000000U
#define U32_WS_VSCROLL                 0x00200000U
#define U32_WS_BORDER                  0x00800000U
#define U32_WS_TABSTOP                 0x00010000U
#define U32_ES_READONLY                0x00000800U
#define U32_LBS_NOTIFY                 0x00000001U

/* Messages */
#define U32_WM_CREATE                  0x0001U
#define U32_WM_DESTROY                 0x0002U
#define U32_WM_SETFOCUS                0x0007U
#define U32_WM_KILLFOCUS               0x0008U
#define U32_WM_ENABLE                  0x000AU
#define U32_WM_SETTEXT                 0x000CU
#define U32_WM_GETTEXT                 0x000DU
#define U32_WM_GETTEXTLENGTH           0x000EU
#define U32_WM_PAINT                   0x000FU
#define U32_WM_CLOSE                   0x0010U
#define U32_WM_QUIT                    0x0012U
#define U32_WM_KEYDOWN                 0x0100U
#define U32_WM_CHAR                    0x0102U
#define U32_WM_COMMAND                 0x0111U
#define U32_WM_MOUSEMOVE               0x0200U
#define U32_WM_LBUTTONDOWN             0x0201U
#define U32_WM_LBUTTONUP               0x0202U
#define U32_WM_RBUTTONDOWN             0x0204U
#define U32_WM_RBUTTONUP               0x0205U

/* Control messages & notifications */
#define U32_BM_CLICK                   0x00F5U
#define U32_BN_CLICKED                 0U

#define U32_EM_GETSEL                  0x00B0U
#define U32_EM_LIMITTEXT               0x00C5U
#define U32_EM_SETREADONLY             0x00CFU
#define U32_EN_CHANGE                  0x0300U

#define U32_LB_ADDSTRING               0x0180U
#define U32_LB_DELETESTRING            0x0182U
#define U32_LB_RESETCONTENT            0x0184U
#define U32_LB_SETCURSEL               0x0186U
#define U32_LB_GETCURSEL               0x0188U
#define U32_LB_GETTEXT                 0x0189U
#define U32_LB_GETTEXTLEN              0x018AU
#define U32_LB_GETCOUNT                0x018BU
#define U32_LB_GETTOPINDEX             0x018EU
#define U32_LB_SETTOPINDEX             0x0197U
#define U32_LB_ERR                     (-1)
#define U32_LB_ERRSPACE                (-2)
#define U32_LBN_SELCHANGE              1U

/* Virtual keys */
#define U32_VK_BACK                    0x08ULL
#define U32_VK_TAB                     0x09ULL
#define U32_VK_RETURN                  0x0DULL
#define U32_VK_ESCAPE                  0x1BULL
#define U32_VK_SPACE                   0x20ULL
#define U32_VK_PRIOR                   0x21ULL
#define U32_VK_NEXT                    0x22ULL
#define U32_VK_END                     0x23ULL
#define U32_VK_HOME                    0x24ULL
#define U32_VK_LEFT                    0x25ULL
#define U32_VK_UP                      0x26ULL
#define U32_VK_RIGHT                   0x27ULL
#define U32_VK_DOWN                    0x28ULL
#define U32_VK_DELETE                  0x2EULL

#define U32_PM_REMOVE                  0x0001U
#define U32_CW_USEDEFAULT              ((int32_t)0x80000000U)
#define U32_GWLP_USERDATA              (-21)
#define U32_GWL_STYLE                  (-16)
#define U32_GWLP_ID                    (-12)

/* Bounded capacities (matches docs/GUI_BITMAP_CONTROLS_POLICY.md) */
#define U32_MAX_CLASSES                16U
#define U32_MAX_TOP_WNDS               16U
#define U32_MAX_CHILD_WNDS             32U
#define U32_MAX_WNDS                   (U32_MAX_TOP_WNDS + U32_MAX_CHILD_WNDS)
#define U32_MAX_CLASS_NAME             64U
#define U32_WND_TEXT_CAP               64U
#define U32_MAX_EDITS                  8U
#define U32_EDIT_TEXT_CAP              256U
#define U32_MAX_LISTBOXES              4U
#define U32_LB_MAX_ITEMS               32U
#define U32_LB_ITEM_CAP                64U
#define U32_LB_ROW_H                   18
#define U32_LB_SB_W                    16
#define U32_CHILD_HWND_BASE            0x00020001ULL

#define U32_CTRL_USER                  0U
#define U32_CTRL_BUTTON                1U
#define U32_CTRL_EDIT                  2U
#define U32_CTRL_LISTBOX               3U
#define U32_CTRL_STATIC                4U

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
    uint32_t       style;
    uint32_t       _pad0;
    WNDPROC64      lpfnWndProc;
    int32_t        cbClsExtra;
    int32_t        cbWndExtra;
    void          *hInstance;
    void          *hIcon;
    void          *hCursor;
    void          *hbrBackground;
    const uint16_t *lpszMenuName;
    const uint16_t *lpszClassName;
} WNDCLASSW64;

typedef struct _WNDCLASSEXW64 {
    uint32_t        cbSize;
    uint32_t        style;
    WNDPROC64       lpfnWndProc;
    int32_t         cbClsExtra;
    int32_t         cbWndExtra;
    void           *hInstance;
    void           *hIcon;
    void           *hCursor;
    void           *hbrBackground;
    const uint16_t *lpszMenuName;
    const uint16_t *lpszClassName;
    void           *hIconSm;
} WNDCLASSEXW64;

typedef struct _PAINTSTRUCT64 {
    void    *hdc;
    int32_t  fErase;
    RECT64   rcPaint;
    int32_t  fRestore;
    int32_t  fIncUpdate;
    uint8_t  rgbReserved[32];
    uint32_t _pad0;
} PAINTSTRUCT64;

typedef struct _CREATESTRUCTW64 {
    void           *lpCreateParams;
    void           *hInstance;
    void           *hMenu;
    void           *hwndParent;
    int32_t         cy;
    int32_t         cx;
    int32_t         y;
    int32_t         x;
    int32_t         style;
    uint32_t        _pad0;
    const uint16_t *lpszName;
    const uint16_t *lpszClass;
    uint32_t        dwExStyle;
    uint32_t        _pad1;
} CREATESTRUCTW64;

typedef struct _U32_CREATE_WND_REQ {
    uint64_t TitleAsciiPtr;
    int32_t  X;
    int32_t  Y;
    int32_t  W;
    int32_t  H;
    uint32_t Style;
    uint32_t ExStyle;
} U32_CREATE_WND_REQ;

typedef struct _U32_KERN_MSG {
    uint64_t Hwnd;
    uint32_t Message;
    uint32_t Time;
    uint64_t WParam;
    uint64_t LParam;
    int32_t  PtX;
    int32_t  PtY;
} U32_KERN_MSG;

typedef struct _U32_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} U32_GUI_STATS;

/* Win64 LLP64 ABI layout assertions */
_Static_assert(sizeof(POINT64) == 8U, "POINT64 size");
_Static_assert(sizeof(RECT64) == 16U, "RECT64 size");
_Static_assert(sizeof(MSG64) == 48U, "MSG64 size");
_Static_assert(offsetof(MSG64, message) == 8U, "MSG64.message");
_Static_assert(offsetof(MSG64, wParam) == 16U, "MSG64.wParam");
_Static_assert(offsetof(MSG64, lParam) == 24U, "MSG64.lParam");
_Static_assert(offsetof(MSG64, time) == 32U, "MSG64.time");
_Static_assert(offsetof(MSG64, pt) == 36U, "MSG64.pt");
_Static_assert(sizeof(WNDCLASSW64) == 72U, "WNDCLASSW64 size");
_Static_assert(offsetof(WNDCLASSW64, lpfnWndProc) == 8U, "WNDCLASSW64.lpfnWndProc");
_Static_assert(offsetof(WNDCLASSW64, hbrBackground) == 48U, "WNDCLASSW64.hbrBackground");
_Static_assert(offsetof(WNDCLASSW64, lpszClassName) == 64U, "WNDCLASSW64.lpszClassName");
_Static_assert(sizeof(WNDCLASSEXW64) == 80U, "WNDCLASSEXW64 size");
_Static_assert(offsetof(WNDCLASSEXW64, lpszClassName) == 64U, "WNDCLASSEXW64.lpszClassName");
_Static_assert(offsetof(WNDCLASSEXW64, hIconSm) == 72U, "WNDCLASSEXW64.hIconSm");
_Static_assert(sizeof(PAINTSTRUCT64) == 72U, "PAINTSTRUCT64 size");
_Static_assert(offsetof(PAINTSTRUCT64, rcPaint) == 12U, "PAINTSTRUCT64.rcPaint");
_Static_assert(sizeof(CREATESTRUCTW64) == 80U, "CREATESTRUCTW64 size");

typedef struct _U32_CLASS_SLOT {
    uint8_t   InUse;
    uint8_t   BuiltInKind;
    uint16_t  Atom;
    uint32_t  Style;
    WNDPROC64 WndProc;
    void     *Instance;
    void     *BgBrush;
    uint16_t  Name[U32_MAX_CLASS_NAME];
} U32_CLASS_SLOT;

typedef struct _U32_WND_SLOT {
    uint8_t   InUse;
    uint8_t   IsChild;
    uint8_t   CtrlKind;
    uint8_t   BtnPressed;
    uint8_t   BtnHover;
    uint8_t   NeedsPaint;
    int8_t    CtrlSlot;
    uint64_t  Hwnd;
    uint64_t  ParentHwnd;
    uint64_t  FocusedChild; /* For top-level windows */
    uint32_t  CtrlId;
    uint32_t  Style;
    uint32_t  ExStyle;
    int32_t   X;
    int32_t   Y;
    int32_t   W;
    int32_t   H;
    WNDPROC64 WndProc;
    void     *Instance;
    void     *BgBrush;
    int64_t   UserData;
    uint16_t  Text[U32_WND_TEXT_CAP];
} U32_WND_SLOT;

typedef struct _U32_EDIT_STATE {
    uint8_t  InUse;
    uint8_t  ReadOnly;
    int32_t  Len;
    int32_t  Caret;
    int32_t  Limit;
    int32_t  ScrollX;
    uint16_t Text[U32_EDIT_TEXT_CAP];
} U32_EDIT_STATE;

typedef struct _U32_LB_STATE {
    uint8_t  InUse;
    int32_t  Count;
    int32_t  CurSel;
    int32_t  TopIndex;
    uint16_t Items[U32_LB_MAX_ITEMS][U32_LB_ITEM_CAP];
} U32_LB_STATE;

static U32_CLASS_SLOT g_Classes[U32_MAX_CLASSES];
static U32_WND_SLOT   g_LocalWnds[U32_MAX_WNDS];
static U32_EDIT_STATE g_Edits[U32_MAX_EDITS];
static U32_LB_STATE   g_ListBoxes[U32_MAX_LISTBOXES];
static int32_t        g_QuitPosted;
static int32_t        g_QuitCode;
static uint16_t       g_NextAtom;
static uint64_t       g_NextChildHwnd;
static uint64_t       g_CaptureHwnd;
static uint8_t        g_BuiltinsReady;
#define U32_CHAR_Q_CAP 8U
static MSG64          g_CharQueue[U32_CHAR_Q_CAP];
static uint32_t       g_CharHead;
static uint32_t       g_CharCount;

/* Forward declarations */
__attribute__((ms_abi)) int64_t DefWindowProcW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);
__attribute__((ms_abi)) int64_t SendMessageW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);
__attribute__((ms_abi)) int32_t InvalidateRect(void *hwnd, const RECT64 *lpRect, int32_t bErase);
__attribute__((ms_abi)) void   *SetFocus(void *hwnd);
__attribute__((ms_abi)) void   *GetFocus(void);
__attribute__((ms_abi)) int32_t DestroyWindow(void *hwnd);
__attribute__((ms_abi)) int32_t GetClientRect(void *hwnd, RECT64 *lpRect);
__attribute__((ms_abi)) void   *BeginPaint(void *hwnd, PAINTSTRUCT64 *lpPaint);
__attribute__((ms_abi)) int32_t EndPaint(void *hwnd, const PAINTSTRUCT64 *lpPaint);

static inline int32_t u32_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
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
    return (int32_t)ret;
}

#define U32_WM_TIMER 0x0113U
#define U32_MAX_TIMERS 16U
typedef struct _U32_TIMER_SLOT {
    uint32_t InUse;
    uint32_t IntervalMs;
    void    *Hwnd;
    uint64_t Id;
    uint64_t NextDueMs;
    void    *TimerProc;
} U32_TIMER_SLOT;
static U32_TIMER_SLOT g_Timers[U32_MAX_TIMERS];
static uint64_t u32_now_ms(void) {
    uint64_t ticks = 0ULL;
    (void)u32_syscall4(0x0001ULL /* QUERY_SYSTEM_TIME */, (uint64_t)(uintptr_t)&ticks, 0ULL, 0ULL, 0ULL);
    return ticks * 10ULL;
}

static int u32_poll_timer(MSG64 *lpMsg, void *hWnd, uint32_t fmin, uint32_t fmax, uint32_t wRemoveMsg) {
    int in_range = ((fmin == 0U && fmax == 0U) || (U32_WM_TIMER >= fmin && U32_WM_TIMER <= fmax)) ? 1 : 0;
    if (!in_range) return 0;
    uint64_t now = u32_now_ms();
    for (uint32_t i = 0U; i < U32_MAX_TIMERS; ++i) {
        if (!g_Timers[i].InUse) continue;
        if (hWnd != NULL && g_Timers[i].Hwnd != hWnd) continue;
        if (now >= g_Timers[i].NextDueMs) {
            lpMsg->hwnd    = g_Timers[i].Hwnd;
            lpMsg->message = U32_WM_TIMER;
            lpMsg->_pad0   = 0U;
            lpMsg->wParam  = g_Timers[i].Id;
            lpMsg->lParam  = (int64_t)(uintptr_t)g_Timers[i].TimerProc;
            lpMsg->time    = (uint32_t)now;
            lpMsg->pt.x    = 0;
            lpMsg->pt.y    = 0;
            lpMsg->_pad1   = 0U;
            if ((wRemoveMsg & U32_PM_REMOVE) != 0U) {
                uint32_t iv = g_Timers[i].IntervalMs;
                g_Timers[i].NextDueMs = now + (uint64_t)(iv > 0U ? iv : 10U);
            }
            return 1;
        }
    }
    return 0;
}

static int u32_has_due_timer(void) {
    uint64_t now = u32_now_ms();
    for (uint32_t i = 0U; i < U32_MAX_TIMERS; ++i) {
        if (g_Timers[i].InUse && now >= g_Timers[i].NextDueMs) return 1;
    }
    return 0;
}

static inline void u32_set_last_error(uint32_t err) {
    __asm__ __volatile__ ("movl %0, %%gs:0x68" : : "r"(err) : "memory");
}

static uint16_t u32_wtolower(uint16_t c) {
    if (c >= (uint16_t)'A' && c <= (uint16_t)'Z') return (uint16_t)(c + ('a' - 'A'));
    return c;
}

static int u32_wieq(const uint16_t *a, const uint16_t *b) {
    if (!a || !b) return 0;
    size_t i = 0;
    while (a[i] && b[i]) {
        if (u32_wtolower(a[i]) != u32_wtolower(b[i])) return 0;
        i++;
    }
    return (a[i] == 0 && b[i] == 0) ? 1 : 0;
}

static size_t u32_wlen(const uint16_t *s) {
    size_t n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

static void u32_wcopy(uint16_t *dst, size_t cap, const uint16_t *src) {
    if (!dst || cap == 0) return;
    size_t i = 0;
    if (src) {
        while (src[i] && i + 1U < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = 0;
}

static void u32_wstr_to_ascii(const uint16_t *src, char *dst, size_t cap) {
    size_t i = 0;
    if (src && cap > 0) {
        while (src[i] && i + 1U < cap) {
            uint16_t wc = src[i];
            dst[i] = (wc >= 0x20U && wc <= 0x7EU) ? (char)wc : '?';
            i++;
        }
    }
    if (cap > 0) dst[i] = '\0';
}

static int32_t u32_wstr_n_to_ascii(const uint16_t *src, int32_t len, char *dst, int32_t cap) {
    if (!dst || cap <= 0) return 0;
    int32_t n = 0;
    if (src && len > 0) {
        int32_t lim = (len < cap - 1) ? len : (cap - 1);
        for (; n < lim; ++n) {
            uint16_t wc = src[n];
            if (wc == 0) break;
            dst[n] = (wc >= 0x20U && wc <= 0x7EU) ? (char)wc : '?';
        }
    }
    dst[n] = '\0';
    return n;
}

static U32_CLASS_SLOT *u32_find_class(const uint16_t *name_or_atom) {
    if (!name_or_atom) return NULL;
    uintptr_t v = (uintptr_t)name_or_atom;
    if (v <= 0xFFFFU) {
        uint16_t atom = (uint16_t)v;
        for (uint32_t i = 0; i < U32_MAX_CLASSES; ++i) {
            if (g_Classes[i].InUse && g_Classes[i].Atom == atom) return &g_Classes[i];
        }
        return NULL;
    }
    for (uint32_t i = 0; i < U32_MAX_CLASSES; ++i) {
        if (g_Classes[i].InUse && u32_wieq(g_Classes[i].Name, name_or_atom)) return &g_Classes[i];
    }
    return NULL;
}

static U32_WND_SLOT *u32_find_wnd_u64(uint64_t h) {
    if (h == 0ULL) return NULL;
    for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
        if (g_LocalWnds[i].InUse && g_LocalWnds[i].Hwnd == h) return &g_LocalWnds[i];
    }
    return NULL;
}

static U32_WND_SLOT *u32_find_wnd(void *hwnd) {
    return u32_find_wnd_u64((uint64_t)(uintptr_t)hwnd);
}

static int u32_is_enabled(const U32_WND_SLOT *ws) {
    return (ws && (ws->Style & U32_WS_DISABLED) == 0U) ? 1 : 0;
}

static int u32_is_visible(const U32_WND_SLOT *ws) {
    return (ws && (ws->Style & U32_WS_VISIBLE) != 0U) ? 1 : 0;
}

static void u32_invalidate_host(const U32_WND_SLOT *ws) {
    if (!ws) return;
    uint64_t target = ws->IsChild ? ws->ParentHwnd : ws->Hwnd;
    if (target != 0ULL) {
        (void)u32_syscall4(U32_SYSCALL_INVALIDATE_RECT, target, 1ULL, 0ULL, 0ULL);
    }
}

static void u32_notify_parent(const U32_WND_SLOT *child, uint32_t code) {
    if (!child || !child->IsChild || child->ParentHwnd == 0ULL) return;
    U32_WND_SLOT *ps = u32_find_wnd_u64(child->ParentHwnd);
    if (!ps || !ps->WndProc) return;
    uint64_t wp = ((uint64_t)(code & 0xFFFFU) << 16) | (uint64_t)(child->CtrlId & 0xFFFFU);
    (void)ps->WndProc((void *)(uintptr_t)ps->Hwnd, U32_WM_COMMAND, wp, (int64_t)(uintptr_t)child->Hwnd);
}

/* Ephemeral GDI drawing helpers (zero leaked brushes, direct Shadow SSDT64) */
static void u32_fill_argb(uint64_t hdc, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t argb) {
    if (x1 <= x0 || y1 <= y0) return;
    int32_t rc[4];
    rc[0] = x0; rc[1] = y0; rc[2] = x1; rc[3] = y1;
    uint64_t hb = 0ULL;
    int own = 0;
    if (argb == 0xFFFFFFFFU)      hb = U32_STOCK_BASE + 0ULL;
    else if (argb == 0xFFC0C0C0U) hb = U32_STOCK_BASE + 1ULL;
    else if (argb == 0xFF808080U) hb = U32_STOCK_BASE + 2ULL;
    else if (argb == 0xFF404040U) hb = U32_STOCK_BASE + 3ULL;
    else if (argb == 0xFF000000U) hb = U32_STOCK_BASE + 4ULL;
    else {
        if (u32_syscall4(U32_SYSCALL_GDI_CREATE_BRUSH, (uint64_t)argb,
                         (uint64_t)(uintptr_t)&hb, 0ULL, 0ULL) < 0 || hb == 0ULL) {
            return;
        }
        own = 1;
    }
    (void)u32_syscall4(U32_SYSCALL_GDI_FILL_RECT, hdc, (uint64_t)(uintptr_t)rc, hb, 0ULL);
    if (own) {
        (void)u32_syscall4(U32_SYSCALL_GDI_DELETE_OBJECT, hb, 0ULL, 0ULL, 0ULL);
    }
}

static void u32_draw_rect_border(uint64_t hdc, int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                                 uint32_t argb, int32_t t) {
    if (t <= 0 || x1 <= x0 || y1 <= y0) return;
    u32_fill_argb(hdc, x0, y0, x1, y0 + t, argb);
    u32_fill_argb(hdc, x0, y1 - t, x1, y1, argb);
    u32_fill_argb(hdc, x0, y0, x0 + t, y1, argb);
    u32_fill_argb(hdc, x1 - t, y0, x1, y1, argb);
}

static void u32_text_out_w(uint64_t hdc, int32_t x, int32_t y, const uint16_t *wstr, int32_t len, uint32_t fg_argb) {
    if (!wstr || len <= 0) return;
    char buf[128];
    int32_t n = u32_wstr_n_to_ascii(wstr, len, buf, (int32_t)sizeof(buf));
    if (n <= 0) return;
    (void)u32_syscall4(U32_SYSCALL_GDI_SET_DC_STATE, hdc, U32_PROP_BK_MODE, 1ULL, 0ULL);
    (void)u32_syscall4(U32_SYSCALL_GDI_SET_DC_STATE, hdc, U32_PROP_TEXT_COLOR, (uint64_t)fg_argb, 0ULL);
    uint64_t packed = ((uint64_t)(uint32_t)y << 32) | (uint64_t)(uint32_t)x;
    (void)u32_syscall4(U32_SYSCALL_GDI_TEXT_OUT, hdc, packed, (uint64_t)(uintptr_t)buf, (uint64_t)(uint32_t)n);
}

static void u32_measure_w(uint64_t hdc, const uint16_t *wstr, int32_t len, int32_t *out_cx, int32_t *out_cy) {
    char buf[128];
    int32_t n = (wstr && len > 0) ? u32_wstr_n_to_ascii(wstr, len, buf, (int32_t)sizeof(buf)) : 0;
    int32_t sz[2];
    sz[0] = n * 8;
    sz[1] = 14;
    (void)u32_syscall4(U32_SYSCALL_GDI_TEXT_EXTENT, hdc, (uint64_t)(uintptr_t)buf,
                       (uint64_t)(uint32_t)n, (uint64_t)(uintptr_t)sz);
    if (out_cx) *out_cx = sz[0];
    if (out_cy) *out_cy = sz[1];
}

static uint32_t u32_clip_reset(uint64_t hdc) {
    uint32_t rt = 0U;
    (void)u32_syscall4(U32_SYSCALL_GDI_CLIP_OP, U32_CLIP_OP_SELECT_RGN, hdc, 0ULL, (uint64_t)(uintptr_t)&rt);
    return rt;
}

static uint32_t u32_clip_intersect(uint64_t hdc, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    int32_t rc[4];
    rc[0] = x0; rc[1] = y0; rc[2] = x1; rc[3] = y1;
    uint32_t rt = 0U;
    (void)u32_syscall4(U32_SYSCALL_GDI_CLIP_OP, U32_CLIP_OP_INTERSECT_RECT,
                       hdc, (uint64_t)(uintptr_t)rc, (uint64_t)(uintptr_t)&rt);
    return rt;
}

/* =========================================================================
 * Built-In Pure Ring 3 Child Control Helpers & Window Procedures
 * ========================================================================= */

static int32_t u32_lb_vis_rows(const U32_WND_SLOT *ws) {
    int32_t ih = ws->H - 4;
    return (ih >= U32_LB_ROW_H) ? (ih / U32_LB_ROW_H) : 1;
}

static void u32_lb_clamp_top(U32_LB_STATE *lb, int32_t vis_rows) {
    int32_t max_top = (lb->Count > vis_rows) ? (lb->Count - vis_rows) : 0;
    if (lb->TopIndex > max_top) lb->TopIndex = max_top;
    if (lb->TopIndex < 0) lb->TopIndex = 0;
}

static void u32_lb_ensure_visible(U32_LB_STATE *lb, int32_t vis_rows) {
    if (lb->CurSel < 0 || lb->CurSel >= lb->Count) {
        u32_lb_clamp_top(lb, vis_rows);
        return;
    }
    if (lb->CurSel < lb->TopIndex) {
        lb->TopIndex = lb->CurSel;
    } else if (lb->CurSel >= lb->TopIndex + vis_rows) {
        lb->TopIndex = lb->CurSel - vis_rows + 1;
    }
    u32_lb_clamp_top(lb, vis_rows);
}

static void u32_lb_thumb_geom(const U32_WND_SLOT *ws, const U32_LB_STATE *lb,
                              int32_t *out_track_y0, int32_t *out_track_y1,
                              int32_t *out_ty0, int32_t *out_ty1) {
    int32_t track_y0 = 2 + U32_LB_SB_W;
    int32_t track_y1 = ws->H - 2 - U32_LB_SB_W;
    if (track_y1 < track_y0) track_y1 = track_y0;
    int32_t track_h = track_y1 - track_y0;
    int32_t vis_rows = u32_lb_vis_rows(ws);
    int32_t ty0 = track_y0;
    int32_t ty1 = track_y1;
    if (track_h > 0 && lb->Count > vis_rows) {
        int32_t th = (track_h * vis_rows) / lb->Count;
        if (th < 12) th = 12;
        if (th > track_h) th = track_h;
        int32_t max_top = lb->Count - vis_rows;
        int32_t travel = track_h - th;
        ty0 = track_y0 + (travel * lb->TopIndex) / max_top;
        ty1 = ty0 + th;
    }
    if (out_track_y0) *out_track_y0 = track_y0;
    if (out_track_y1) *out_track_y1 = track_y1;
    if (out_ty0) *out_ty0 = ty0;
    if (out_ty1) *out_ty1 = ty1;
}

static int64_t __attribute__((ms_abi))
u32_btn_proc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return 0;
    switch (msg) {
        case U32_WM_LBUTTONDOWN: {
            if (!u32_is_enabled(ws)) return 0;
            (void)SetFocus(hwnd);
            g_CaptureHwnd = ws->Hwnd;
            ws->BtnPressed = 1;
            ws->BtnHover   = 1;
            u32_invalidate_host(ws);
            return 0;
        }
        case U32_WM_MOUSEMOVE: {
            if (ws->BtnPressed) {
                int32_t mx = (int16_t)(uint16_t)(lp & 0xFFFF);
                int32_t my = (int16_t)(uint16_t)((lp >> 16) & 0xFFFF);
                uint8_t inside = (mx >= 0 && my >= 0 && mx < ws->W && my < ws->H) ? 1U : 0U;
                if (inside != ws->BtnHover) {
                    ws->BtnHover = inside;
                    u32_invalidate_host(ws);
                }
            }
            return 0;
        }
        case U32_WM_LBUTTONUP: {
            if (ws->BtnPressed) {
                if (g_CaptureHwnd == ws->Hwnd) g_CaptureHwnd = 0ULL;
                int32_t mx = (int16_t)(uint16_t)(lp & 0xFFFF);
                int32_t my = (int16_t)(uint16_t)((lp >> 16) & 0xFFFF);
                int inside = (mx >= 0 && my >= 0 && mx < ws->W && my < ws->H) ? 1 : 0;
                ws->BtnPressed = 0;
                ws->BtnHover   = 0;
                u32_invalidate_host(ws);
                if (inside && u32_is_enabled(ws)) {
                    u32_notify_parent(ws, U32_BN_CLICKED);
                }
            }
            return 0;
        }
        case U32_WM_KEYDOWN: {
            if (u32_is_enabled(ws) && (wp == U32_VK_SPACE || wp == U32_VK_RETURN)) {
                u32_notify_parent(ws, U32_BN_CLICKED);
                return 0;
            }
            return 0;
        }
        case U32_BM_CLICK: {
            if (u32_is_enabled(ws)) {
                u32_notify_parent(ws, U32_BN_CLICKED);
            }
            return 0;
        }
        case U32_WM_KILLFOCUS: {
            if (ws->BtnPressed) {
                ws->BtnPressed = 0;
                ws->BtnHover   = 0;
                if (g_CaptureHwnd == ws->Hwnd) g_CaptureHwnd = 0ULL;
            }
            u32_invalidate_host(ws);
            return 0;
        }
        case U32_WM_SETFOCUS:
            u32_invalidate_host(ws);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static int64_t __attribute__((ms_abi))
u32_edit_proc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return 0;
    if (msg == U32_WM_CREATE) {
        int8_t slot = -1;
        for (int8_t i = 0; i < (int8_t)U32_MAX_EDITS; ++i) {
            if (!g_Edits[i].InUse) { slot = i; break; }
        }
        if (slot < 0) return -1;
        U32_EDIT_STATE *es = &g_Edits[slot];
        es->InUse    = 1;
        es->ReadOnly = ((ws->Style & U32_ES_READONLY) != 0U) ? 1U : 0U;
        es->Limit    = (int32_t)(U32_EDIT_TEXT_CAP - 1U);
        es->ScrollX  = 0;
        const CREATESTRUCTW64 *cs = (const CREATESTRUCTW64 *)(uintptr_t)lp;
        u32_wcopy(es->Text, U32_EDIT_TEXT_CAP, cs ? cs->lpszName : NULL);
        es->Len   = (int32_t)u32_wlen(es->Text);
        es->Caret = es->Len;
        ws->CtrlSlot = slot;
        return 0;
    }
    if (ws->CtrlSlot < 0 || ws->CtrlSlot >= (int8_t)U32_MAX_EDITS) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    U32_EDIT_STATE *es = &g_Edits[ws->CtrlSlot];
    if (!es->InUse) return 0;

    switch (msg) {
        case U32_WM_DESTROY:
            es->InUse = 0;
            ws->CtrlSlot = -1;
            return 0;
        case U32_WM_SETTEXT: {
            const uint16_t *s = (const uint16_t *)(uintptr_t)lp;
            int32_t lim = es->Limit;
            if (lim > (int32_t)(U32_EDIT_TEXT_CAP - 1U)) lim = (int32_t)(U32_EDIT_TEXT_CAP - 1U);
            int32_t i = 0;
            if (s) {
                while (s[i] && i < lim) {
                    es->Text[i] = s[i];
                    i++;
                }
            }
            es->Text[i] = 0;
            es->Len     = i;
            es->Caret   = i;
            es->ScrollX = 0;
            u32_invalidate_host(ws);
            return 1;
        }
        case U32_WM_GETTEXT: {
            int32_t cap = (int32_t)wp;
            uint16_t *dst = (uint16_t *)(uintptr_t)lp;
            if (!dst || cap <= 0) return 0;
            int32_t n = (es->Len < cap - 1) ? es->Len : (cap - 1);
            for (int32_t i = 0; i < n; ++i) dst[i] = es->Text[i];
            dst[n] = 0;
            return (int64_t)n;
        }
        case U32_WM_GETTEXTLENGTH:
            return (int64_t)es->Len;
        case U32_EM_LIMITTEXT: {
            int32_t lim = (int32_t)wp;
            if (lim <= 0 || lim > (int32_t)(U32_EDIT_TEXT_CAP - 1U)) {
                lim = (int32_t)(U32_EDIT_TEXT_CAP - 1U);
            }
            es->Limit = lim;
            return 0;
        }
        case U32_EM_GETSEL: {
            uint32_t c = (uint32_t)es->Caret;
            if (wp != 0ULL) *(uint32_t *)(uintptr_t)wp = c;
            if (lp != 0)    *(uint32_t *)(uintptr_t)lp = c;
            return (int64_t)(((c & 0xFFFFU) << 16) | (c & 0xFFFFU));
        }
        case U32_EM_SETREADONLY:
            es->ReadOnly = (wp != 0ULL) ? 1U : 0U;
            if (es->ReadOnly) ws->Style |= U32_ES_READONLY;
            else              ws->Style &= ~U32_ES_READONLY;
            u32_invalidate_host(ws);
            return 1;
        case U32_WM_LBUTTONDOWN: {
            if (!u32_is_enabled(ws)) return 0;
            (void)SetFocus(hwnd);
            int32_t mx = (int16_t)(uint16_t)(lp & 0xFFFF);
            int32_t rel = mx - 4 + es->ScrollX;
            if (rel <= 0) {
                es->Caret = 0;
            } else {
                es->Caret = es->Len;
            }
            u32_invalidate_host(ws);
            return 0;
        }
        case U32_WM_KEYDOWN: {
            if (!u32_is_enabled(ws)) return 0;
            if (wp == U32_VK_LEFT) {
                if (es->Caret > 0) es->Caret--;
                u32_invalidate_host(ws);
            } else if (wp == U32_VK_RIGHT) {
                if (es->Caret < es->Len) es->Caret++;
                u32_invalidate_host(ws);
            } else if (wp == U32_VK_HOME) {
                es->Caret = 0;
                u32_invalidate_host(ws);
            } else if (wp == U32_VK_END) {
                es->Caret = es->Len;
                u32_invalidate_host(ws);
            } else if (wp == U32_VK_BACK) {
                if (!es->ReadOnly && es->Caret > 0) {
                    for (int32_t i = es->Caret - 1; i < es->Len; ++i) {
                        es->Text[i] = es->Text[i + 1];
                    }
                    es->Len--;
                    es->Caret--;
                    u32_invalidate_host(ws);
                    u32_notify_parent(ws, U32_EN_CHANGE);
                }
            } else if (wp == U32_VK_DELETE) {
                if (!es->ReadOnly && es->Caret < es->Len) {
                    for (int32_t i = es->Caret; i < es->Len; ++i) {
                        es->Text[i] = es->Text[i + 1];
                    }
                    es->Len--;
                    u32_invalidate_host(ws);
                    u32_notify_parent(ws, U32_EN_CHANGE);
                }
            }
            return 0;
        }
        case U32_WM_CHAR: {
            if (!u32_is_enabled(ws) || es->ReadOnly) return 0;
            uint32_t ch = (uint32_t)wp;
            if (ch >= 0x20U && ch <= 0x7EU) {
                int32_t lim = es->Limit;
                if (lim > (int32_t)(U32_EDIT_TEXT_CAP - 1U)) lim = (int32_t)(U32_EDIT_TEXT_CAP - 1U);
                if (es->Len < lim) {
                    for (int32_t i = es->Len; i >= es->Caret; --i) {
                        es->Text[i + 1] = es->Text[i];
                    }
                    es->Text[es->Caret] = (uint16_t)ch;
                    es->Len++;
                    es->Caret++;
                    u32_invalidate_host(ws);
                    u32_notify_parent(ws, U32_EN_CHANGE);
                }
            }
            return 0;
        }
        case U32_WM_SETFOCUS:
        case U32_WM_KILLFOCUS:
            u32_invalidate_host(ws);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static int64_t __attribute__((ms_abi))
u32_lb_proc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return U32_LB_ERR;
    if (msg == U32_WM_CREATE) {
        int8_t slot = -1;
        for (int8_t i = 0; i < (int8_t)U32_MAX_LISTBOXES; ++i) {
            if (!g_ListBoxes[i].InUse) { slot = i; break; }
        }
        if (slot < 0) return -1;
        U32_LB_STATE *lb = &g_ListBoxes[slot];
        lb->InUse    = 1;
        lb->Count    = 0;
        lb->CurSel   = -1;
        lb->TopIndex = 0;
        ws->CtrlSlot = slot;
        return 0;
    }
    if (ws->CtrlSlot < 0 || ws->CtrlSlot >= (int8_t)U32_MAX_LISTBOXES) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    U32_LB_STATE *lb = &g_ListBoxes[ws->CtrlSlot];
    if (!lb->InUse) return U32_LB_ERR;
    int32_t vis_rows = u32_lb_vis_rows(ws);

    switch (msg) {
        case U32_WM_DESTROY:
            lb->InUse = 0;
            ws->CtrlSlot = -1;
            return 0;
        case U32_LB_ADDSTRING: {
            const uint16_t *s = (const uint16_t *)(uintptr_t)lp;
            if (!s) return U32_LB_ERR;
            if (lb->Count >= (int32_t)U32_LB_MAX_ITEMS) return U32_LB_ERRSPACE;
            int32_t idx = lb->Count++;
            u32_wcopy(lb->Items[idx], U32_LB_ITEM_CAP, s);
            u32_invalidate_host(ws);
            return (int64_t)idx;
        }
        case U32_LB_DELETESTRING: {
            int32_t idx = (int32_t)wp;
            if (idx < 0 || idx >= lb->Count) return U32_LB_ERR;
            for (int32_t i = idx; i + 1 < lb->Count; ++i) {
                u32_wcopy(lb->Items[i], U32_LB_ITEM_CAP, lb->Items[i + 1]);
            }
            lb->Count--;
            if (lb->CurSel == idx) lb->CurSel = -1;
            else if (lb->CurSel > idx) lb->CurSel--;
            u32_lb_clamp_top(lb, vis_rows);
            u32_invalidate_host(ws);
            return (int64_t)lb->Count;
        }
        case U32_LB_RESETCONTENT:
            lb->Count    = 0;
            lb->CurSel   = -1;
            lb->TopIndex = 0;
            u32_invalidate_host(ws);
            return 0;
        case U32_LB_SETCURSEL: {
            int32_t idx = (int32_t)wp;
            if (idx == -1) {
                lb->CurSel = -1;
                u32_invalidate_host(ws);
                return U32_LB_ERR;
            }
            if (idx < 0 || idx >= lb->Count) return U32_LB_ERR;
            lb->CurSel = idx;
            u32_lb_ensure_visible(lb, vis_rows);
            u32_invalidate_host(ws);
            return (int64_t)idx;
        }
        case U32_LB_GETCURSEL:
            return (int64_t)lb->CurSel;
        case U32_LB_GETTEXT: {
            int32_t idx = (int32_t)wp;
            uint16_t *dst = (uint16_t *)(uintptr_t)lp;
            if (idx < 0 || idx >= lb->Count || !dst) return U32_LB_ERR;
            size_t len = u32_wlen(lb->Items[idx]);
            for (size_t i = 0; i <= len; ++i) dst[i] = lb->Items[idx][i];
            return (int64_t)len;
        }
        case U32_LB_GETTEXTLEN: {
            int32_t idx = (int32_t)wp;
            if (idx < 0 || idx >= lb->Count) return U32_LB_ERR;
            return (int64_t)u32_wlen(lb->Items[idx]);
        }
        case U32_LB_GETCOUNT:
            return (int64_t)lb->Count;
        case U32_LB_GETTOPINDEX:
            return (int64_t)lb->TopIndex;
        case U32_LB_SETTOPINDEX: {
            int32_t top = (int32_t)wp;
            if (top < 0 || (lb->Count > 0 && top >= lb->Count)) return U32_LB_ERR;
            lb->TopIndex = top;
            u32_lb_clamp_top(lb, vis_rows);
            u32_invalidate_host(ws);
            return 0;
        }
        case U32_WM_LBUTTONDOWN: {
            if (!u32_is_enabled(ws)) return 0;
            (void)SetFocus(hwnd);
            int32_t mx = (int16_t)(uint16_t)(lp & 0xFFFF);
            int32_t my = (int16_t)(uint16_t)((lp >> 16) & 0xFFFF);
            int has_sb = ((ws->Style & U32_WS_VSCROLL) != 0U && ws->W > U32_LB_SB_W + 8) ? 1 : 0;
            int32_t sb_x0 = ws->W - 2 - U32_LB_SB_W;
            if (has_sb && mx >= sb_x0 && mx < ws->W - 2 && my >= 2 && my < ws->H - 2) {
                int32_t track_y0 = 0, track_y1 = 0, ty0 = 0, ty1 = 0;
                u32_lb_thumb_geom(ws, lb, &track_y0, &track_y1, &ty0, &ty1);
                if (my < track_y0) {
                    lb->TopIndex--;
                } else if (my >= track_y1) {
                    lb->TopIndex++;
                } else if (my < ty0) {
                    lb->TopIndex -= vis_rows;
                } else if (my >= ty1) {
                    lb->TopIndex += vis_rows;
                }
                u32_lb_clamp_top(lb, vis_rows);
                u32_invalidate_host(ws);
                return 0;
            }
            int32_t content_x1 = has_sb ? sb_x0 : (ws->W - 2);
            if (mx >= 2 && mx < content_x1 && my >= 2 && my < 2 + vis_rows * U32_LB_ROW_H) {
                int32_t row = (my - 2) / U32_LB_ROW_H;
                int32_t idx = lb->TopIndex + row;
                if (idx >= 0 && idx < lb->Count && idx != lb->CurSel) {
                    lb->CurSel = idx;
                    u32_invalidate_host(ws);
                    if ((ws->Style & U32_LBS_NOTIFY) != 0U) {
                        u32_notify_parent(ws, U32_LBN_SELCHANGE);
                    }
                } else {
                    u32_invalidate_host(ws);
                }
            }
            return 0;
        }
        case U32_WM_KEYDOWN: {
            if (!u32_is_enabled(ws) || lb->Count <= 0) return 0;
            int32_t old_sel = lb->CurSel;
            int32_t new_sel = old_sel;
            if (wp == U32_VK_UP) {
                new_sel = (old_sel <= 0) ? 0 : (old_sel - 1);
            } else if (wp == U32_VK_DOWN) {
                new_sel = (old_sel < 0) ? 0 : ((old_sel + 1 < lb->Count) ? (old_sel + 1) : (lb->Count - 1));
            } else if (wp == U32_VK_HOME) {
                new_sel = 0;
            } else if (wp == U32_VK_END) {
                new_sel = lb->Count - 1;
            } else if (wp == U32_VK_PRIOR) {
                new_sel = (old_sel < 0) ? 0 : ((old_sel > vis_rows) ? (old_sel - vis_rows) : 0);
            } else if (wp == U32_VK_NEXT) {
                new_sel = (old_sel < 0) ? 0 : ((old_sel + vis_rows < lb->Count) ? (old_sel + vis_rows) : (lb->Count - 1));
            } else {
                return 0;
            }
            lb->CurSel = new_sel;
            u32_lb_ensure_visible(lb, vis_rows);
            u32_invalidate_host(ws);
            if (new_sel != old_sel && (ws->Style & U32_LBS_NOTIFY) != 0U) {
                u32_notify_parent(ws, U32_LBN_SELCHANGE);
            }
            return 0;
        }
        case U32_WM_SETFOCUS:
        case U32_WM_KILLFOCUS:
            u32_invalidate_host(ws);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static int64_t __attribute__((ms_abi))
u32_static_proc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int u32_child_consumes_keydown(const U32_WND_SLOT *ws, uint64_t vk) {
    if (!ws || !u32_is_enabled(ws)) return 0;
    if (ws->CtrlKind == U32_CTRL_BUTTON) {
        return (vk == U32_VK_SPACE || vk == U32_VK_RETURN) ? 1 : 0;
    }
    if (ws->CtrlKind == U32_CTRL_EDIT) {
        if (vk == U32_VK_LEFT || vk == U32_VK_RIGHT || vk == U32_VK_HOME ||
            vk == U32_VK_END || vk == U32_VK_BACK || vk == U32_VK_DELETE) {
            return 1;
        }
        if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') || vk == U32_VK_SPACE) {
            return 1;
        }
        return 0;
    }
    if (ws->CtrlKind == U32_CTRL_LISTBOX) {
        if (vk == U32_VK_UP || vk == U32_VK_DOWN || vk == U32_VK_HOME ||
            vk == U32_VK_END || vk == U32_VK_PRIOR || vk == U32_VK_NEXT) {
            return 1;
        }
        return 0;
    }
    return 0;
}

/* =========================================================================
 * Built-In Child Painting (invoked inside parent's EndPaint)
 * ========================================================================= */

static void u32_paint_child(uint64_t hdc, const U32_WND_SLOT *parent, U32_WND_SLOT *ws) {
    int32_t x0 = ws->X;
    int32_t y0 = ws->Y;
    int32_t x1 = ws->X + ws->W;
    int32_t y1 = ws->Y + ws->H;
    if (ws->W <= 0 || ws->H <= 0) return;

    (void)u32_clip_reset(hdc);
    if (u32_clip_intersect(hdc, x0, y0, x1, y1) == U32_RGN_NULLREGION) return;

    int focused = (parent->FocusedChild == ws->Hwnd) ? 1 : 0;
    int enabled = u32_is_enabled(ws);

    if (ws->CtrlKind == U32_CTRL_BUTTON) {
        int pressed = (enabled && ws->BtnPressed && ws->BtnHover) ? 1 : 0;
        uint32_t bg = !enabled ? 0xFFC8CCD2U : (pressed ? 0xFFB0C4DCU : 0xFFDCE2EAU);
        uint32_t fg = !enabled ? 0xFF787E88U : 0xFF182028U;
        u32_fill_argb(hdc, x0, y0, x1, y1, bg);
        if (!enabled) {
            u32_draw_rect_border(hdc, x0, y0, x1, y1, 0xFF9096A0U, 1);
        } else {
            uint32_t tl = pressed ? 0xFF404854U : 0xFFFFFFFFU;
            uint32_t br = pressed ? 0xFFFFFFFFU : 0xFF606874U;
            u32_fill_argb(hdc, x0, y0, x1, y0 + 2, tl);
            u32_fill_argb(hdc, x0, y0, x0 + 2, y1, tl);
            u32_fill_argb(hdc, x0, y1 - 2, x1, y1, br);
            u32_fill_argb(hdc, x1 - 2, y0, x1, y1, br);
            if (focused) {
                u32_draw_rect_border(hdc, x0 + 2, y0 + 2, x1 - 2, y1 - 2, 0xFF1C64D0U, 2);
            }
        }
        int32_t tlen = (int32_t)u32_wlen(ws->Text);
        if (tlen > 0) {
            int32_t tw = 0, th = 0;
            u32_measure_w(hdc, ws->Text, tlen, &tw, &th);
            int32_t tx = x0 + (ws->W - tw) / 2 + (pressed ? 1 : 0);
            int32_t ty = y0 + (ws->H - th) / 2 + (pressed ? 1 : 0);
            if (tx < x0 + 4) tx = x0 + 4;
            if (ty < y0 + 2) ty = y0 + 2;
            (void)u32_clip_intersect(hdc, x0 + 3, y0 + 2, x1 - 3, y1 - 2);
            u32_text_out_w(hdc, tx, ty, ws->Text, tlen, fg);
        }
    } else if (ws->CtrlKind == U32_CTRL_EDIT) {
        if (ws->CtrlSlot < 0 || ws->CtrlSlot >= (int8_t)U32_MAX_EDITS) return;
        U32_EDIT_STATE *es = &g_Edits[ws->CtrlSlot];
        if (!es->InUse) return;
        uint32_t bg = !enabled ? 0xFFD4D8DEU : (es->ReadOnly ? 0xFFECEFF4U : 0xFFFFFFFFU);
        uint32_t fg = !enabled ? 0xFF707880U : 0xFF141820U;
        u32_fill_argb(hdc, x0, y0, x1, y1, bg);
        u32_draw_rect_border(hdc, x0, y0, x1, y1, focused ? 0xFF1C64D0U : 0xFF707884U, focused ? 2 : 1);

        int32_t ix0 = x0 + 4;
        int32_t iy0 = y0 + 2;
        int32_t ix1 = x1 - 4;
        int32_t iy1 = y1 - 2;
        int32_t iw = ix1 - ix0;
        if (iw <= 2 || iy1 <= iy0) return;

        int32_t caret_x = 0, line_h = 14;
        u32_measure_w(hdc, es->Text, es->Caret, &caret_x, &line_h);
        if (caret_x - es->ScrollX > iw - 3) {
            es->ScrollX = caret_x - (iw - 3);
        }
        if (caret_x - es->ScrollX < 0) {
            es->ScrollX = caret_x;
        }
        if (es->ScrollX < 0) es->ScrollX = 0;

        if (u32_clip_intersect(hdc, ix0, iy0, ix1, iy1) != U32_RGN_NULLREGION) {
            int32_t ty = y0 + (ws->H - line_h) / 2;
            if (ty < iy0) ty = iy0;
            if (es->Len > 0) {
                u32_text_out_w(hdc, ix0 - es->ScrollX, ty, es->Text, es->Len, fg);
            }
            if (focused && enabled) {
                int32_t cx = ix0 + caret_x - es->ScrollX;
                u32_fill_argb(hdc, cx, iy0 + 2, cx + 2, iy1 - 2, 0xFF102030U);
            }
        }
    } else if (ws->CtrlKind == U32_CTRL_LISTBOX) {
        if (ws->CtrlSlot < 0 || ws->CtrlSlot >= (int8_t)U32_MAX_LISTBOXES) return;
        U32_LB_STATE *lb = &g_ListBoxes[ws->CtrlSlot];
        if (!lb->InUse) return;
        u32_fill_argb(hdc, x0, y0, x1, y1, 0xFFFFFFFFU);
        u32_draw_rect_border(hdc, x0, y0, x1, y1, focused ? 0xFF1C64D0U : 0xFF707884U, focused ? 2 : 1);

        int has_sb = ((ws->Style & U32_WS_VSCROLL) != 0U && ws->W > U32_LB_SB_W + 8) ? 1 : 0;
        int32_t content_x1 = has_sb ? (x1 - 2 - U32_LB_SB_W) : (x1 - 2);
        int32_t vis_rows = u32_lb_vis_rows(ws);
        u32_lb_clamp_top(lb, vis_rows);

        for (int32_t r = 0; r < vis_rows; ++r) {
            int32_t idx = lb->TopIndex + r;
            if (idx >= lb->Count) break;
            int32_t ry0 = y0 + 2 + r * U32_LB_ROW_H;
            int32_t ry1 = ry0 + U32_LB_ROW_H;
            int sel = (idx == lb->CurSel) ? 1 : 0;
            (void)u32_clip_reset(hdc);
            if (u32_clip_intersect(hdc, x0 + 2, ry0, content_x1, ry1) == U32_RGN_NULLREGION) continue;
            if (sel) {
                u32_fill_argb(hdc, x0 + 2, ry0, content_x1, ry1, 0xFF1C64D0U); /* Royal Blue */
            }
            int32_t tlen = (int32_t)u32_wlen(lb->Items[idx]);
            if (tlen > 0) {
                u32_text_out_w(hdc, x0 + 6, ry0 + 2, lb->Items[idx], tlen,
                               sel ? 0xFFFFFFFFU : 0xFF182028U);
            }
        }

        if (has_sb) {
            int32_t sbx0 = x1 - 2 - U32_LB_SB_W;
            int32_t sbx1 = x1 - 2;
            (void)u32_clip_reset(hdc);
            if (u32_clip_intersect(hdc, sbx0, y0 + 2, sbx1, y1 - 2) != U32_RGN_NULLREGION) {
                int32_t tr0 = 0, tr1 = 0, ty0 = 0, ty1 = 0;
                u32_lb_thumb_geom(ws, lb, &tr0, &tr1, &ty0, &ty1);
                /* Track */
                u32_fill_argb(hdc, sbx0, y0 + 2, sbx1, y1 - 2, 0xFFE4E8EEU);
                /* Up button */
                u32_fill_argb(hdc, sbx0, y0 + 2, sbx1, y0 + tr0, 0xFFC0C8D4U);
                u32_draw_rect_border(hdc, sbx0, y0 + 2, sbx1, y0 + tr0, 0xFF808A98U, 1);
                u32_fill_argb(hdc, sbx0 + 6, y0 + 7, sbx0 + 10, y0 + 11, 0xFF283444U);
                /* Down button */
                u32_fill_argb(hdc, sbx0, y0 + tr1, sbx1, y1 - 2, 0xFFC0C8D4U);
                u32_draw_rect_border(hdc, sbx0, y0 + tr1, sbx1, y1 - 2, 0xFF808A98U, 1);
                u32_fill_argb(hdc, sbx0 + 6, y0 + tr1 + 6, sbx0 + 10, y0 + tr1 + 10, 0xFF283444U);
                /* Thumb */
                if (ty1 > ty0) {
                    uint32_t tc = (lb->Count > vis_rows) ? 0xFF6C7A8EU : 0xFFB0B8C4U;
                    u32_fill_argb(hdc, sbx0 + 1, y0 + ty0, sbx1 - 1, y0 + ty1, tc);
                }
            }
        }
    } else if (ws->CtrlKind == U32_CTRL_STATIC) {
        u32_fill_argb(hdc, x0, y0, x1, y1, 0xFFF0F4F8U);
        int32_t tlen = (int32_t)u32_wlen(ws->Text);
        if (tlen > 0) {
            u32_text_out_w(hdc, x0 + 2, y0 + 3, ws->Text, tlen,
                           enabled ? 0xFF182230U : 0xFF808892U);
        }
    }
}

static uint16_t u32_register_common(uint32_t style, WNDPROC64 wp, void *hinst, void *hbr,
                                    const uint16_t *name, uint8_t built_in_kind) {
    if (!wp || !name || (uintptr_t)name <= 0xFFFFU || name[0] == 0) {
        u32_set_last_error(U32_ERR_INVALID_PARAMETER);
        return 0U;
    }
    if (u32_find_class(name) != NULL) {
        u32_set_last_error(U32_ERR_CLASS_ALREADY_EXISTS);
        return 0U;
    }
    uint32_t slot = U32_MAX_CLASSES;
    for (uint32_t i = 0; i < U32_MAX_CLASSES; ++i) {
        if (!g_Classes[i].InUse) { slot = i; break; }
    }
    if (slot == U32_MAX_CLASSES) {
        u32_set_last_error(U32_ERR_NOT_ENOUGH_MEMORY);
        return 0U;
    }
    if (g_NextAtom < 0xC001U) g_NextAtom = 0xC001U;
    uint16_t atom = g_NextAtom++;
    g_Classes[slot].InUse       = 1;
    g_Classes[slot].BuiltInKind = built_in_kind;
    g_Classes[slot].Atom        = atom;
    g_Classes[slot].Style       = style;
    g_Classes[slot].WndProc     = wp;
    g_Classes[slot].Instance    = hinst;
    g_Classes[slot].BgBrush     = hbr;
    u32_wcopy(g_Classes[slot].Name, U32_MAX_CLASS_NAME, name);
    u32_set_last_error(0U);
    return atom;
}

static void u32_ensure_init(void *hinst) {
    if (g_BuiltinsReady) return;
    g_BuiltinsReady = 1U;
    if (g_NextAtom < 0xC001U) g_NextAtom = 0xC001U;
    if (g_NextChildHwnd < U32_CHILD_HWND_BASE) g_NextChildHwnd = U32_CHILD_HWND_BASE;

    /* Lazy-init built-in pure Ring 3 control classes (stack strings = zero PIE relocs;
     * required because static IAT-loaded DLLs do not execute DllMain before exe entry). */
    uint16_t n_btn[7] = { 'B','U','T','T','O','N', 0 };
    uint16_t n_edt[5] = { 'E','D','I','T', 0 };
    uint16_t n_lb[8]  = { 'L','I','S','T','B','O','X', 0 };
    uint16_t n_st[7]  = { 'S','T','A','T','I','C', 0 };
    if (!u32_find_class(n_btn)) (void)u32_register_common(0U, u32_btn_proc, hinst, NULL, n_btn, U32_CTRL_BUTTON);
    if (!u32_find_class(n_edt)) (void)u32_register_common(0U, u32_edit_proc, hinst, NULL, n_edt, U32_CTRL_EDIT);
    if (!u32_find_class(n_lb))  (void)u32_register_common(0U, u32_lb_proc, hinst, NULL, n_lb, U32_CTRL_LISTBOX);
    if (!u32_find_class(n_st))  (void)u32_register_common(0U, u32_static_proc, hinst, NULL, n_st, U32_CTRL_STATIC);
}

__attribute__((section(".text.entry"), ms_abi))
int32_t DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)reserved;
    if (reason == 1U) { /* DLL_PROCESS_ATTACH */
        for (uint32_t i = 0; i < U32_MAX_CLASSES; ++i) g_Classes[i].InUse = 0;
        for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) g_LocalWnds[i].InUse = 0;
        for (uint32_t i = 0; i < U32_MAX_EDITS; ++i) g_Edits[i].InUse = 0;
        for (uint32_t i = 0; i < U32_MAX_LISTBOXES; ++i) g_ListBoxes[i].InUse = 0;
        g_QuitPosted    = 0;
        g_QuitCode      = 0;
        g_NextAtom      = 0xC001U;
        g_NextChildHwnd = U32_CHILD_HWND_BASE;
        g_CaptureHwnd   = 0ULL;
        g_BuiltinsReady = 0U;
        g_CharHead      = 0U;
        g_CharCount     = 0U;
        u32_ensure_init(hinst);
    }
    return 1;
}

/* =========================================================================
 * Exported Win64 USER32 API (42 exports)
 * ========================================================================= */

__attribute__((ms_abi))
uint16_t RegisterClassW(const WNDCLASSW64 *wc) {
    u32_ensure_init(NULL);
    if (!wc) { u32_set_last_error(U32_ERR_INVALID_PARAMETER); return 0U; }
    return u32_register_common(wc->style, wc->lpfnWndProc, wc->hInstance,
                               wc->hbrBackground, wc->lpszClassName, U32_CTRL_USER);
}

__attribute__((ms_abi))
uint16_t RegisterClassExW(const WNDCLASSEXW64 *wcx) {
    u32_ensure_init(NULL);
    if (!wcx || wcx->cbSize != sizeof(WNDCLASSEXW64)) {
        u32_set_last_error(U32_ERR_INVALID_PARAMETER);
        return 0U;
    }
    return u32_register_common(wcx->style, wcx->lpfnWndProc, wcx->hInstance,
                               wcx->hbrBackground, wcx->lpszClassName, U32_CTRL_USER);
}

__attribute__((ms_abi))
int32_t UnregisterClassW(const uint16_t *lpClassName, void *hInstance) {
    (void)hInstance;
    u32_ensure_init(NULL);
    U32_CLASS_SLOT *cs = u32_find_class(lpClassName);
    if (!cs) {
        u32_set_last_error(U32_ERR_CLASS_DOES_NOT_EXIST);
        return 0;
    }
    cs->InUse = 0;
    u32_set_last_error(0U);
    return 1;
}

__attribute__((ms_abi))
void *CreateWindowExW(uint32_t dwExStyle, const uint16_t *lpClassName, const uint16_t *lpWindowName,
                      uint32_t dwStyle, int32_t x, int32_t y, int32_t nWidth, int32_t nHeight,
                      void *hWndParent, void *hMenu, void *hInstance, void *lpParam) {
    u32_ensure_init(NULL);
    U32_CLASS_SLOT *cls = u32_find_class(lpClassName);
    if (!cls) {
        u32_set_last_error(U32_ERR_CANNOT_FIND_WND_CLASS);
        return NULL;
    }
    int is_child = ((dwStyle & U32_WS_CHILD) != 0U) ? 1 : 0;
    uint32_t top_cnt = 0U, ch_cnt = 0U, wslot = U32_MAX_WNDS;
    for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
        if (g_LocalWnds[i].InUse) {
            if (g_LocalWnds[i].IsChild) ch_cnt++;
            else top_cnt++;
        } else if (wslot == U32_MAX_WNDS) {
            wslot = i;
        }
    }
    if (wslot == U32_MAX_WNDS ||
        (is_child && ch_cnt >= U32_MAX_CHILD_WNDS) ||
        (!is_child && top_cnt >= U32_MAX_TOP_WNDS)) {
        u32_set_last_error(U32_ERR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    if (is_child) {
        U32_WND_SLOT *ps = u32_find_wnd(hWndParent);
        if (!ps || ps->IsChild) {
            u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
            return NULL;
        }
        int32_t rx = (x == U32_CW_USEDEFAULT) ? 0 : x;
        int32_t ry = (y == U32_CW_USEDEFAULT) ? 0 : y;
        int32_t rw = (nWidth == U32_CW_USEDEFAULT) ? 100 : nWidth;
        int32_t rh = (nHeight == U32_CW_USEDEFAULT) ? 24 : nHeight;
        if (rw < 0 || rh < 0) {
            u32_set_last_error(U32_ERR_INVALID_PARAMETER);
            return NULL;
        }
        if (g_NextChildHwnd < U32_CHILD_HWND_BASE) g_NextChildHwnd = U32_CHILD_HWND_BASE;
        uint64_t hw64 = g_NextChildHwnd++;
        U32_WND_SLOT *ws = &g_LocalWnds[wslot];
        ws->InUse        = 1;
        ws->IsChild      = 1;
        ws->CtrlKind     = cls->BuiltInKind;
        ws->BtnPressed   = 0;
        ws->BtnHover     = 0;
        ws->NeedsPaint   = 0;
        ws->CtrlSlot     = -1;
        ws->Hwnd         = hw64;
        ws->ParentHwnd   = ps->Hwnd;
        ws->FocusedChild = 0ULL;
        ws->CtrlId       = (uint32_t)(uintptr_t)hMenu;
        ws->Style        = dwStyle;
        ws->ExStyle      = dwExStyle;
        ws->X            = rx;
        ws->Y            = ry;
        ws->W            = rw;
        ws->H            = rh;
        ws->WndProc      = cls->WndProc;
        ws->Instance     = hInstance ? hInstance : cls->Instance;
        ws->BgBrush      = cls->BgBrush;
        ws->UserData     = 0;
        u32_wcopy(ws->Text, U32_WND_TEXT_CAP, lpWindowName);

        void *hwnd = (void *)(uintptr_t)hw64;
        CREATESTRUCTW64 cs;
        cs.lpCreateParams = lpParam;
        cs.hInstance      = hInstance ? hInstance : cls->Instance;
        cs.hMenu          = hMenu;
        cs.hwndParent     = hWndParent;
        cs.cy             = rh;
        cs.cx             = rw;
        cs.y              = ry;
        cs.x              = rx;
        cs.style          = (int32_t)dwStyle;
        cs._pad0          = 0U;
        cs.lpszName       = lpWindowName;
        cs.lpszClass      = lpClassName;
        cs.dwExStyle      = dwExStyle;
        cs._pad1          = 0U;

        if (cls->WndProc(hwnd, U32_WM_CREATE, 0ULL, (int64_t)(uintptr_t)&cs) == -1) {
            ws->InUse = 0;
            u32_set_last_error(U32_ERR_NOT_ENOUGH_MEMORY);
            return NULL;
        }
        if ((dwStyle & U32_WS_VISIBLE) != 0U) {
            u32_invalidate_host(ws);
        }
        u32_set_last_error(0U);
        return hwnd;
    }

    int32_t rx = (x == U32_CW_USEDEFAULT) ? 100 : x;
    int32_t ry = (y == U32_CW_USEDEFAULT) ? 80  : y;
    int32_t rw = (nWidth  == U32_CW_USEDEFAULT) ? 520 : nWidth;
    int32_t rh = (nHeight == U32_CW_USEDEFAULT) ? 340 : nHeight;

    char title_ascii[48];
    u32_wstr_to_ascii(lpWindowName, title_ascii, sizeof(title_ascii));

    int is_msg_only = (hWndParent == (void *)(intptr_t)-3) ? 1 : 0; /* HWND_MESSAGE */
    int32_t kw = rw;
    int32_t kh = rh;
    uint32_t kstyle = is_msg_only ? (dwStyle & ~U32_WS_VISIBLE) : dwStyle;
    if (is_msg_only || (kstyle & U32_WS_VISIBLE) == 0U) {
        if (kw <= 0) kw = 1;
        if (kh <= 0) kh = 1;
    }
    U32_CREATE_WND_REQ req;
    req.TitleAsciiPtr = (uint64_t)(uintptr_t)title_ascii;
    req.X       = rx;
    req.Y       = ry;
    req.W       = kw;
    req.H       = kh;
    req.Style   = kstyle;
    req.ExStyle = dwExStyle;

    uint64_t hw64 = 0ULL;
    int32_t st = u32_syscall4(U32_SYSCALL_CREATE_WND_EX,
                              (uint64_t)(uintptr_t)&req,
                              (uint64_t)(uintptr_t)&hw64, 0ULL, 0ULL);
    if (st < 0 || hw64 == 0ULL) {
        u32_set_last_error(U32_ERR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    U32_WND_SLOT *ws = &g_LocalWnds[wslot];
    ws->InUse        = 1;
    ws->IsChild      = 0;
    ws->CtrlKind     = cls->BuiltInKind;
    ws->BtnPressed   = 0;
    ws->BtnHover     = 0;
    ws->NeedsPaint   = ((kstyle & U32_WS_VISIBLE) != 0U) ? 1U : 0U;
    ws->CtrlSlot     = -1;
    ws->Hwnd         = hw64;
    ws->ParentHwnd   = (uint64_t)(uintptr_t)hWndParent;
    ws->FocusedChild = 0ULL;
    ws->CtrlId       = 0U;
    ws->Style        = dwStyle;
    ws->ExStyle      = dwExStyle;
    ws->X            = rx;
    ws->Y            = ry;
    ws->W            = rw;
    ws->H            = rh;
    ws->WndProc      = cls->WndProc;
    ws->Instance     = hInstance ? hInstance : cls->Instance;
    ws->BgBrush      = cls->BgBrush;
    ws->UserData     = 0;
    u32_wcopy(ws->Text, U32_WND_TEXT_CAP, lpWindowName);

    void *hwnd = (void *)(uintptr_t)hw64;

    CREATESTRUCTW64 cs;
    cs.lpCreateParams = lpParam;
    cs.hInstance      = hInstance ? hInstance : cls->Instance;
    cs.hMenu          = hMenu;
    cs.hwndParent     = hWndParent;
    cs.cy             = rh;
    cs.cx             = rw;
    cs.y              = ry;
    cs.x              = rx;
    cs.style          = (int32_t)dwStyle;
    cs._pad0          = 0U;
    cs.lpszName       = lpWindowName;
    cs.lpszClass      = lpClassName;
    cs.dwExStyle      = dwExStyle;
    cs._pad1          = 0U;

    int64_t ncr = cls->WndProc(hwnd, 0x0081U /* WM_NCCREATE */, 0ULL, (int64_t)(uintptr_t)&cs);
    int64_t cr = (ncr == 0) ? -1 : cls->WndProc(hwnd, U32_WM_CREATE, 0ULL, (int64_t)(uintptr_t)&cs);
    if (cr == -1) {
        /* Destroy any children created during WM_CREATE before tearing down */
        for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
            if (g_LocalWnds[i].InUse && g_LocalWnds[i].IsChild && g_LocalWnds[i].ParentHwnd == hw64) {
                (void)DestroyWindow((void *)(uintptr_t)g_LocalWnds[i].Hwnd);
            }
        }
        ws->InUse = 0;
        (void)u32_syscall4(U32_SYSCALL_DESTROY_WND, hw64, 0ULL, 0ULL, 0ULL);
        u32_set_last_error(0U);
        return NULL;
    }
    u32_set_last_error(0U);
    return hwnd;
}

static void u32_destroy_child_slot(U32_WND_SLOT *cs) {
    if (!cs || !cs->InUse || !cs->IsChild) return;
    uint64_t ch_hw = cs->Hwnd;
    uint64_t p_hw  = cs->ParentHwnd;
    WNDPROC64 wp   = cs->WndProc;
    if (g_CaptureHwnd == ch_hw) g_CaptureHwnd = 0ULL;
    U32_WND_SLOT *ps = u32_find_wnd_u64(p_hw);
    if (ps && ps->FocusedChild == ch_hw) ps->FocusedChild = 0ULL;
    if (wp) {
        (void)wp((void *)(uintptr_t)ch_hw, U32_WM_DESTROY, 0ULL, 0);
    }
    if (cs->CtrlKind == U32_CTRL_EDIT && cs->CtrlSlot >= 0 && cs->CtrlSlot < (int8_t)U32_MAX_EDITS) {
        g_Edits[cs->CtrlSlot].InUse = 0;
    } else if (cs->CtrlKind == U32_CTRL_LISTBOX && cs->CtrlSlot >= 0 && cs->CtrlSlot < (int8_t)U32_MAX_LISTBOXES) {
        g_ListBoxes[cs->CtrlSlot].InUse = 0;
    }
    cs->CtrlSlot = -1;
    cs->InUse    = 0;
}

__attribute__((ms_abi))
int32_t DestroyWindow(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) {
        u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (ws->IsChild) {
        uint64_t p_hw = ws->ParentHwnd;
        u32_destroy_child_slot(ws);
        U32_WND_SLOT *ps = u32_find_wnd_u64(p_hw);
        if (ps) u32_invalidate_host(ps);
        u32_set_last_error(0U);
        return 1;
    }
    uint64_t h64 = ws->Hwnd;
    if (g_CaptureHwnd == h64) g_CaptureHwnd = 0ULL;
    /* Cascade destruction to all Ring 3 child controls first */
    for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
        if (g_LocalWnds[i].InUse && g_LocalWnds[i].IsChild && g_LocalWnds[i].ParentHwnd == h64) {
            u32_destroy_child_slot(&g_LocalWnds[i]);
        }
    }
    ws->FocusedChild = 0ULL;
    WNDPROC64 wp = ws->WndProc;
    if (wp) {
        (void)wp(hwnd, U32_WM_DESTROY, 0ULL, 0);
    }
    ws->InUse = 0;
    int32_t st = u32_syscall4(U32_SYSCALL_DESTROY_WND, h64, 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    u32_set_last_error(0U);
    return 1;
}

__attribute__((ms_abi))
int32_t ShowWindow(void *hwnd, int32_t nCmdShow) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    int prev = u32_is_visible(ws);
    if (nCmdShow == 0) ws->Style &= ~U32_WS_VISIBLE;
    else               ws->Style |=  U32_WS_VISIBLE;
    if (ws->IsChild) {
        if (nCmdShow == 0) {
            U32_WND_SLOT *ps = u32_find_wnd_u64(ws->ParentHwnd);
            if (ps && ps->FocusedChild == ws->Hwnd) ps->FocusedChild = 0ULL;
            if (g_CaptureHwnd == ws->Hwnd) g_CaptureHwnd = 0ULL;
        }
        u32_invalidate_host(ws);
        return prev;
    }
    uint64_t vis = (nCmdShow == 0) ? 0ULL : 1ULL;
    if (vis) ws->NeedsPaint = 1U;
    (void)u32_syscall4(U32_SYSCALL_SHOW_WND, (uint64_t)(uintptr_t)hwnd, vis, 0ULL, 0ULL);
    if (ws->WndProc) {
        (void)ws->WndProc(hwnd, 0x0018U /* WM_SHOWWINDOW */, vis, 0);
        if (vis) {
            RECT64 crc;
            crc.left = 0; crc.top = 0; crc.right = ws->W; crc.bottom = ws->H;
            (void)GetClientRect(hwnd, &crc);
            int32_t cw = crc.right - crc.left;
            int32_t ch = crc.bottom - crc.top;
            if (cw < 0) cw = 0;
            if (ch < 0) ch = 0;
            int64_t size_lp = (int64_t)(((uint64_t)(uint16_t)(int16_t)ch << 16) | (uint64_t)(uint16_t)(int16_t)cw);
            (void)ws->WndProc(hwnd, 0x0005U /* WM_SIZE */, 0ULL, size_lp);
            if (nCmdShow != 4 && nCmdShow != 8) { /* !SW_SHOWNOACTIVATE && !SW_SHOWNA */
                (void)ws->WndProc(hwnd, 0x0086U /* WM_NCACTIVATE */, 1ULL, 0);
                (void)ws->WndProc(hwnd, 0x0006U /* WM_ACTIVATE */, 1ULL /* WA_ACTIVE */, 0);
            }
        }
    }
    return prev;
}

__attribute__((ms_abi))
int32_t UpdateWindow(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    if (ws->IsChild) {
        ws = u32_find_wnd_u64(ws->ParentHwnd);
        if (!ws) return 0;
        hwnd = (void *)(uintptr_t)ws->Hwnd;
    }
    U32_KERN_MSG km;
    int32_t st = u32_syscall4(U32_SYSCALL_PEEK_MSG, (uint64_t)(uintptr_t)&km,
                              (uint64_t)(uintptr_t)hwnd, 0ULL, 0ULL);
    if (st == 0 && km.Message == U32_WM_PAINT && ws->WndProc) {
        (void)ws->WndProc(hwnd, U32_WM_PAINT, 0ULL, 0);
    }
    return 1;
}

static void u32_copy_msg(MSG64 *dst, const MSG64 *src) {
    dst->hwnd    = src->hwnd;
    dst->message = src->message;
    dst->_pad0   = 0U;
    dst->wParam  = src->wParam;
    dst->lParam  = src->lParam;
    dst->time    = src->time;
    dst->pt.x    = src->pt.x;
    dst->pt.y    = src->pt.y;
    dst->_pad1   = 0U;
}

static void u32_charq_remove_at(uint32_t k) {
    for (uint32_t s = k; s + 1U < g_CharCount; ++s) {
        uint32_t dst_i = (g_CharHead + s) % U32_CHAR_Q_CAP;
        uint32_t src_i = (g_CharHead + s + 1U) % U32_CHAR_Q_CAP;
        u32_copy_msg(&g_CharQueue[dst_i], &g_CharQueue[src_i]);
    }
    g_CharCount--;
    if (g_CharCount == 0U) g_CharHead = 0U;
}

static void u32_dispatch_getmsg_hooks(uint64_t remove_flag, MSG64 *lpMsg);

__attribute__((ms_abi))
int32_t PeekMessageW(MSG64 *lpMsg, void *hWnd, uint32_t wMsgFilterMin, uint32_t wMsgFilterMax, uint32_t wRemoveMsg) {
    if (!lpMsg) { u32_set_last_error(U32_ERR_INVALID_PARAMETER); return 0; }
    if (g_QuitPosted) {
        lpMsg->hwnd    = NULL;
        lpMsg->message = U32_WM_QUIT;
        lpMsg->_pad0   = 0U;
        lpMsg->wParam  = (uint64_t)(int64_t)g_QuitCode;
        lpMsg->lParam  = 0;
        lpMsg->time    = 0U;
        lpMsg->pt.x    = 0;
        lpMsg->pt.y    = 0;
        lpMsg->_pad1   = 0U;
        if ((wRemoveMsg & U32_PM_REMOVE) != 0U) g_QuitPosted = 0;
        return 1;
    }
    /* Deliver TranslateMessage()-synthesized WM_CHAR immediately ahead of subsequent
     * queued mouse/key messages (matches Win32 queue ordering). */
    int char_in_range = ((wMsgFilterMin == 0U && wMsgFilterMax == 0U) ||
                         (U32_WM_CHAR >= wMsgFilterMin && U32_WM_CHAR <= wMsgFilterMax)) ? 1 : 0;
    uint32_t ck = 0U;
    while (ck < g_CharCount) {
        uint32_t idx = (g_CharHead + ck) % U32_CHAR_Q_CAP;
        MSG64 *cm = &g_CharQueue[idx];
        if (cm->hwnd != NULL && !u32_find_wnd(cm->hwnd)) {
            u32_charq_remove_at(ck);
            continue;
        }
        if (char_in_range && (hWnd == NULL || cm->hwnd == hWnd)) {
            u32_copy_msg(lpMsg, cm);
            if ((wRemoveMsg & U32_PM_REMOVE) != 0U) {
                u32_charq_remove_at(ck);
            }
            return 1;
        }
        ck++;
    }
    uint64_t range_arg = ((uint64_t)wMsgFilterMax << 32) | (uint64_t)wMsgFilterMin;
    U32_KERN_MSG km;
    int32_t st = u32_syscall4(U32_SYSCALL_PEEK_MSG, (uint64_t)(uintptr_t)&km,
                              (uint64_t)(uintptr_t)hWnd,
                              (uint64_t)(wRemoveMsg & U32_PM_REMOVE), range_arg);
    if (st != 0) {
        if (u32_poll_timer(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg)) {
            u32_dispatch_getmsg_hooks((wRemoveMsg & U32_PM_REMOVE) ? 1ULL : 0ULL, lpMsg);
            return 1;
        }
        return 0;
    }
    lpMsg->hwnd    = (void *)(uintptr_t)km.Hwnd;
    lpMsg->message = km.Message;
    lpMsg->_pad0   = 0U;
    lpMsg->wParam  = km.WParam;
    lpMsg->lParam  = (int64_t)km.LParam;
    lpMsg->time    = km.Time;
    lpMsg->pt.x    = km.PtX;
    lpMsg->pt.y    = km.PtY;
    lpMsg->_pad1   = 0U;
    if (km.Message == U32_WM_PAINT && km.Hwnd != 0ULL) {
        U32_WND_SLOT *pws = u32_find_wnd_u64(km.Hwnd);
        if (pws) pws->NeedsPaint = 1U;
    }
    u32_dispatch_getmsg_hooks((wRemoveMsg & U32_PM_REMOVE) ? 1ULL : 0ULL, lpMsg);
    return 1;
}

__attribute__((ms_abi))
int32_t GetMessageW(MSG64 *lpMsg, void *hWnd, uint32_t wMsgFilterMin, uint32_t wMsgFilterMax) {
    if (!lpMsg) { u32_set_last_error(U32_ERR_INVALID_PARAMETER); return -1; }
    for (;;) {
        if (g_QuitPosted) {
            lpMsg->hwnd    = NULL;
            lpMsg->message = U32_WM_QUIT;
            lpMsg->_pad0   = 0U;
            lpMsg->wParam  = (uint64_t)(int64_t)g_QuitCode;
            lpMsg->lParam  = 0;
            lpMsg->time    = 0U;
            lpMsg->pt.x    = 0;
            lpMsg->pt.y    = 0;
            lpMsg->_pad1   = 0U;
            g_QuitPosted   = 0;
            return 0;
        }
        if (PeekMessageW(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, U32_PM_REMOVE)) {
            return (lpMsg->message == U32_WM_QUIT) ? 0 : 1;
        }
        (void)u32_syscall4(U32_SYSCALL_WAIT_EVENT, 0ULL, 0ULL, 0ULL, 0ULL);
    }
}

__attribute__((ms_abi))
int32_t TranslateMessage(const MSG64 *lpMsg) {
    if (!lpMsg || lpMsg->message != U32_WM_KEYDOWN) return 0;
    uint64_t vk = lpMsg->wParam;
    uint64_t ch = 0ULL;
    if (vk == 0x0DULL || vk == 0x1BULL || vk == 0x08ULL || vk == 0x09ULL || vk == 0x20ULL) {
        ch = vk;
    } else if (vk >= '0' && vk <= '9') {
        ch = vk;
    } else if (vk >= 'A' && vk <= 'Z') {
        ch = vk + ('a' - 'A');
    } else if (vk == 0xBDULL) {
        ch = (uint64_t)'-';
    } else if (vk == 0xBEULL) {
        ch = (uint64_t)'.';
    }
    if (ch != 0ULL) {
        if (g_CharCount < U32_CHAR_Q_CAP) {
            uint32_t slot = (g_CharHead + g_CharCount) % U32_CHAR_Q_CAP;
            g_CharQueue[slot].hwnd    = lpMsg->hwnd;
            g_CharQueue[slot].message = U32_WM_CHAR;
            g_CharQueue[slot]._pad0   = 0U;
            g_CharQueue[slot].wParam  = ch;
            g_CharQueue[slot].lParam  = lpMsg->lParam;
            g_CharQueue[slot].time    = lpMsg->time;
            g_CharQueue[slot].pt.x    = lpMsg->pt.x;
            g_CharQueue[slot].pt.y    = lpMsg->pt.y;
            g_CharQueue[slot]._pad1   = 0U;
            g_CharCount++;
        } else {
            (void)u32_syscall4(U32_SYSCALL_POST_MSG,
                               (uint64_t)(uintptr_t)lpMsg->hwnd,
                               (uint64_t)U32_WM_CHAR, ch, (uint64_t)lpMsg->lParam);
        }
        return 1;
    }
    return 0;
}

static U32_WND_SLOT *u32_hit_test_child(uint64_t parent_hw, int32_t mx, int32_t my) {
    /* Reverse creation order = highest monotonic child HWND first */
    U32_WND_SLOT *best = NULL;
    for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
        U32_WND_SLOT *cs = &g_LocalWnds[i];
        if (!cs->InUse || !cs->IsChild || cs->ParentHwnd != parent_hw) continue;
        if (!u32_is_visible(cs)) continue;
        if (mx >= cs->X && mx < cs->X + cs->W && my >= cs->Y && my < cs->Y + cs->H) {
            if (!best || cs->Hwnd > best->Hwnd) best = cs;
        }
    }
    return best;
}

static int u32_cycle_tabstop(U32_WND_SLOT *parent) {
    uint64_t list[U32_MAX_CHILD_WNDS];
    uint32_t cnt = 0U;
    for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
        U32_WND_SLOT *cs = &g_LocalWnds[i];
        if (cs->InUse && cs->IsChild && cs->ParentHwnd == parent->Hwnd &&
            u32_is_visible(cs) && u32_is_enabled(cs) && (cs->Style & U32_WS_TABSTOP) != 0U) {
            list[cnt++] = cs->Hwnd;
        }
    }
    if (cnt == 0U) return 0;
    /* Sort ascending by monotonic HWND (creation order) */
    for (uint32_t i = 1U; i < cnt; ++i) {
        uint64_t key = list[i];
        uint32_t j = i;
        while (j > 0U && list[j - 1U] > key) {
            list[j] = list[j - 1U];
            j--;
        }
        list[j] = key;
    }
    uint32_t next_i = 0U;
    for (uint32_t i = 0; i < cnt; ++i) {
        if (list[i] == parent->FocusedChild) {
            next_i = (i + 1U) % cnt;
            break;
        }
    }
    (void)SetFocus((void *)(uintptr_t)list[next_i]);
    return 1;
}

static int64_t u32_pack_xy(int32_t x, int32_t y) {
    return (int64_t)(((uint64_t)(uint16_t)(int16_t)y << 16) | (uint64_t)(uint16_t)(int16_t)x);
}

__attribute__((ms_abi))
int64_t DispatchMessageW(const MSG64 *lpMsg) {
    if (!lpMsg || !lpMsg->hwnd) return 0;
    U32_WND_SLOT *ws = u32_find_wnd(lpMsg->hwnd);
    if (!ws || !ws->WndProc) return 0;

    if (!ws->IsChild) {
        uint32_t m = lpMsg->message;
        /* Mouse routing to captured or hit-tested Ring 3 child controls */
        if (m == U32_WM_MOUSEMOVE || m == U32_WM_LBUTTONDOWN || m == U32_WM_LBUTTONUP ||
            m == U32_WM_RBUTTONDOWN || m == U32_WM_RBUTTONUP) {
            int32_t mx = (int16_t)(uint16_t)(lpMsg->lParam & 0xFFFF);
            int32_t my = (int16_t)(uint16_t)((lpMsg->lParam >> 16) & 0xFFFF);
            if (g_CaptureHwnd != 0ULL) {
                U32_WND_SLOT *cap = u32_find_wnd_u64(g_CaptureHwnd);
                if (!cap) {
                    g_CaptureHwnd = 0ULL;
                } else if (cap->IsChild && cap->ParentHwnd == ws->Hwnd && cap->WndProc) {
                    return cap->WndProc((void *)(uintptr_t)cap->Hwnd, m, lpMsg->wParam,
                                        u32_pack_xy(mx - cap->X, my - cap->Y));
                }
            }
            U32_WND_SLOT *hit = u32_hit_test_child(ws->Hwnd, mx, my);
            if (hit) {
                if (!u32_is_enabled(hit)) {
                    /* Disabled children swallow clicks without focus/notification */
                    return 0;
                }
                if (hit->WndProc) {
                    return hit->WndProc((void *)(uintptr_t)hit->Hwnd, m, lpMsg->wParam,
                                        u32_pack_xy(mx - hit->X, my - hit->Y));
                }
                return 0;
            }
            if (m == U32_WM_LBUTTONDOWN && ws->FocusedChild != 0ULL) {
                U32_WND_SLOT *old_fc = u32_find_wnd_u64(ws->FocusedChild);
                ws->FocusedChild = 0ULL;
                if (old_fc && old_fc->WndProc) {
                    (void)old_fc->WndProc((void *)(uintptr_t)old_fc->Hwnd, U32_WM_KILLFOCUS, ws->Hwnd, 0);
                }
                u32_invalidate_host(ws);
            }
        } else if (m == U32_WM_KEYDOWN) {
            if (lpMsg->wParam == U32_VK_TAB && u32_cycle_tabstop(ws)) {
                return 0;
            }
            if (ws->FocusedChild != 0ULL) {
                U32_WND_SLOT *fc = u32_find_wnd_u64(ws->FocusedChild);
                if (fc && u32_is_visible(fc) && u32_is_enabled(fc) && fc->WndProc) {
                    if (u32_child_consumes_keydown(fc, lpMsg->wParam)) {
                        return fc->WndProc((void *)(uintptr_t)fc->Hwnd, m, lpMsg->wParam, lpMsg->lParam);
                    }
                }
            }
        } else if (m == U32_WM_CHAR) {
            if (ws->FocusedChild != 0ULL) {
                U32_WND_SLOT *fc = u32_find_wnd_u64(ws->FocusedChild);
                if (fc && u32_is_visible(fc) && u32_is_enabled(fc) && fc->WndProc) {
                    if (fc->CtrlKind == U32_CTRL_EDIT && lpMsg->wParam >= 0x20ULL && lpMsg->wParam <= 0x7EULL) {
                        return fc->WndProc((void *)(uintptr_t)fc->Hwnd, m, lpMsg->wParam, lpMsg->lParam);
                    }
                    if (fc->CtrlKind == U32_CTRL_BUTTON &&
                        (lpMsg->wParam == U32_VK_SPACE || lpMsg->wParam == U32_VK_RETURN)) {
                        return 0;
                    }
                }
            }
        } else if (m == U32_WM_KILLFOCUS) {
            if (ws->FocusedChild != 0ULL) {
                U32_WND_SLOT *fc = u32_find_wnd_u64(ws->FocusedChild);
                if (fc && fc->BtnPressed) {
                    fc->BtnPressed = 0;
                    fc->BtnHover   = 0;
                    if (g_CaptureHwnd == fc->Hwnd) g_CaptureHwnd = 0ULL;
                }
            }
        }
    }

    /* Pure Ring 3 dispatch — no KeUserModeCallback */
    return ws->WndProc(lpMsg->hwnd, lpMsg->message, lpMsg->wParam, lpMsg->lParam);
}

__attribute__((ms_abi))
int64_t DefWindowProcW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (msg == 0x0081U /* WM_NCCREATE */ || msg == 0x0086U /* WM_NCACTIVATE */) {
        return 1;
    }
    if (msg == U32_WM_PAINT) {
        if (ws && !ws->IsChild) {
            PAINTSTRUCT64 ps;
            if (BeginPaint(hwnd, &ps)) (void)EndPaint(hwnd, &ps);
        }
        return 0;
    }
    if (msg == U32_WM_CLOSE) {
        if (ws && !ws->IsChild) (void)DestroyWindow(hwnd);
        return 0;
    }
    if (msg == U32_WM_SETTEXT) {
        if (!ws) return 0;
        u32_wcopy(ws->Text, U32_WND_TEXT_CAP, (const uint16_t *)(uintptr_t)lp);
        u32_invalidate_host(ws);
        return 1;
    }
    if (msg == U32_WM_GETTEXT) {
        if (!ws) return 0;
        int32_t cap = (int32_t)wp;
        uint16_t *dst = (uint16_t *)(uintptr_t)lp;
        if (!dst || cap <= 0) return 0;
        size_t len = u32_wlen(ws->Text);
        int32_t n = ((int32_t)len < cap - 1) ? (int32_t)len : (cap - 1);
        for (int32_t i = 0; i < n; ++i) dst[i] = ws->Text[i];
        dst[n] = 0;
        return (int64_t)n;
    }
    if (msg == U32_WM_GETTEXTLENGTH) {
        return ws ? (int64_t)u32_wlen(ws->Text) : 0;
    }
    return 0;
}

__attribute__((ms_abi))
int32_t PostMessageW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    if (hwnd != NULL) {
        U32_WND_SLOT *ws = u32_find_wnd(hwnd);
        if (!ws) {
            u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
            return 0;
        }
        if (ws->IsChild) {
            /* Kernel queue accepts top-level HWNDs only */
            u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
            return 0;
        }
    }
    int32_t st = u32_syscall4(U32_SYSCALL_POST_MSG, (uint64_t)(uintptr_t)hwnd,
                              (uint64_t)msg, wp, (uint64_t)lp);
    if (st != 0) {
        u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    return 1;
}

__attribute__((ms_abi))
int64_t SendMessageW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || !ws->WndProc) {
        u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    u32_set_last_error(0U);
    return ws->WndProc(hwnd, msg, wp, lp);
}

__attribute__((ms_abi))
void PostQuitMessage(int32_t nExitCode) {
    g_QuitPosted = 1;
    g_QuitCode   = nExitCode;
}

__attribute__((ms_abi))
void *BeginPaint(void *hwnd, PAINTSTRUCT64 *lpPaint) {
    if (!lpPaint) { u32_set_last_error(U32_ERR_INVALID_PARAMETER); return NULL; }
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || ws->IsChild) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return NULL; }
    uint8_t *raw = (uint8_t *)lpPaint;
    for (size_t i = 0; i < sizeof(*lpPaint); ++i) raw[i] = 0;
    uint64_t flags = 1ULL; /* is_paint_dc */
    uint64_t bg = (uint64_t)(uintptr_t)ws->BgBrush;
    if (bg >= 0x6000ULL) flags |= 2ULL; /* erase with valid brush handle */
    uint64_t out_pkg[3] = { 0ULL, 0ULL, 0ULL };
    int32_t st = u32_syscall4(U32_SYSCALL_BEGIN_PAINT, (uint64_t)(uintptr_t)hwnd,
                              flags, bg, (uint64_t)(uintptr_t)out_pkg);
    if (st < 0 || out_pkg[0] == 0ULL) return NULL;
    ws->NeedsPaint = 0U;
    lpPaint->hdc            = (void *)(uintptr_t)out_pkg[0];
    lpPaint->fErase         = ((flags & 2ULL) != 0ULL) ? 1 : 0;
    lpPaint->rcPaint.left   = 0;
    lpPaint->rcPaint.top    = 0;
    lpPaint->rcPaint.right  = (int32_t)(uint32_t)(out_pkg[2] & 0xFFFFFFFFULL);
    lpPaint->rcPaint.bottom = (int32_t)(uint32_t)((out_pkg[2] >> 32) & 0xFFFFFFFFULL);
    return lpPaint->hdc;
}

__attribute__((ms_abi))
int32_t EndPaint(void *hwnd, const PAINTSTRUCT64 *lpPaint) {
    if (!lpPaint || !lpPaint->hdc) return 0;
    uint64_t hdc = (uint64_t)(uintptr_t)lpPaint->hdc;
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (ws && !ws->IsChild) {
        /* Paint visible Ring 3 children in creation order (ascending HWND) */
        U32_WND_SLOT *kids[U32_MAX_CHILD_WNDS];
        uint32_t kcnt = 0U;
        for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
            U32_WND_SLOT *cs = &g_LocalWnds[i];
            if (cs->InUse && cs->IsChild && cs->ParentHwnd == ws->Hwnd && u32_is_visible(cs)) {
                kids[kcnt++] = cs;
            }
        }
        if (kcnt > 0U) {
            for (uint32_t i = 1U; i < kcnt; ++i) {
                U32_WND_SLOT *key = kids[i];
                uint32_t j = i;
                while (j > 0U && kids[j - 1U]->Hwnd > key->Hwnd) {
                    kids[j] = kids[j - 1U];
                    j--;
                }
                kids[j] = key;
            }
            for (uint32_t i = 0; i < kcnt; ++i) {
                u32_paint_child(hdc, ws, kids[i]);
            }
            (void)u32_clip_reset(hdc);
        }
    }
    int32_t st = u32_syscall4(U32_SYSCALL_END_PAINT, hdc, 0ULL, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t InvalidateRect(void *hwnd, const RECT64 *lpRect, int32_t bErase) {
    (void)lpRect;
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    uint64_t target = ws->IsChild ? ws->ParentHwnd : ws->Hwnd;
    U32_WND_SLOT *tw = u32_find_wnd_u64(target);
    if (tw) tw->NeedsPaint = 1U;
    int32_t st = u32_syscall4(U32_SYSCALL_INVALIDATE_RECT, target,
                              bErase ? 1ULL : 0ULL, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t FillRect(void *hdc, const RECT64 *lprc, void *hbr) {
    if (!hdc || !lprc) return 0;
    int32_t st = u32_syscall4(U32_SYSCALL_GDI_FILL_RECT,
                              (uint64_t)(uintptr_t)hdc,
                              (uint64_t)(uintptr_t)lprc,
                              (uint64_t)(uintptr_t)hbr, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t GetClientRect(void *hwnd, RECT64 *lpRect) {
    if (!lpRect) return 0;
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    if (ws->IsChild) {
        lpRect->left   = 0;
        lpRect->top    = 0;
        lpRect->right  = ws->W;
        lpRect->bottom = ws->H;
        return 1;
    }
    int32_t st = u32_syscall4(U32_SYSCALL_GET_CLIENT_RECT,
                              (uint64_t)(uintptr_t)hwnd,
                              (uint64_t)(uintptr_t)lpRect, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
void *GetDC(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || ws->IsChild) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return NULL; }
    uint64_t out_pkg[3] = { 0ULL, 0ULL, 0ULL };
    int32_t st = u32_syscall4(U32_SYSCALL_BEGIN_PAINT, (uint64_t)(uintptr_t)hwnd,
                              0ULL, 0ULL, (uint64_t)(uintptr_t)out_pkg);
    if (st < 0 || out_pkg[0] == 0ULL) return NULL;
    return (void *)(uintptr_t)out_pkg[0];
}

__attribute__((ms_abi))
int32_t ReleaseDC(void *hwnd, void *hdc) {
    (void)hwnd;
    if (!hdc) return 0;
    /* a1 = 0ULL requires a window DC; memory DCs must use DeleteDC */
    int32_t st = u32_syscall4(U32_SYSCALL_END_PAINT, (uint64_t)(uintptr_t)hdc, 0ULL, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t GetSystemMetrics(int32_t nIndex) {
    U32_GUI_STATS s;
    s.ScreenWidth = 800U;
    s.ScreenHeight = 600U;
    (void)u32_syscall4(U32_SYSCALL_QUERY_STATS, (uint64_t)(uintptr_t)&s, 0ULL, 0ULL, 0ULL);
    if (nIndex == 0) return (int32_t)s.ScreenWidth;  /* SM_CXSCREEN */
    if (nIndex == 1) return (int32_t)s.ScreenHeight; /* SM_CYSCREEN */
    return 0;
}

__attribute__((ms_abi))
int64_t GetWindowLongPtrW(void *hwnd, int32_t nIndex) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    if (nIndex == U32_GWLP_USERDATA) return ws->UserData;
    if (nIndex == U32_GWL_STYLE)     return (int64_t)(uint64_t)ws->Style;
    if (nIndex == -20)               return (int64_t)(uint64_t)ws->ExStyle;
    if (nIndex == U32_GWLP_ID)       return (int64_t)(uint64_t)ws->CtrlId;
    if (nIndex == -4)                return (int64_t)(uintptr_t)ws->WndProc;
    if (nIndex == -6)                return (int64_t)(uintptr_t)ws->Instance;
    return 0;
}

__attribute__((ms_abi))
int64_t SetWindowLongPtrW(void *hwnd, int32_t nIndex, int64_t dwNewLong) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    if (nIndex == U32_GWLP_USERDATA) {
        int64_t prev = ws->UserData;
        ws->UserData = dwNewLong;
        return prev;
    }
    if (nIndex == U32_GWL_STYLE) {
        int64_t prev = (int64_t)(uint64_t)ws->Style;
        ws->Style = (uint32_t)(uint64_t)dwNewLong;
        return prev;
    }
    if (nIndex == -20) {
        int64_t prev = (int64_t)(uint64_t)ws->ExStyle;
        ws->ExStyle = (uint32_t)(uint64_t)dwNewLong;
        return prev;
    }
    if (nIndex == U32_GWLP_ID) {
        int64_t prev = (int64_t)(uint64_t)ws->CtrlId;
        ws->CtrlId = (uint32_t)(uint64_t)dwNewLong;
        return prev;
    }
    if (nIndex == -4) {
        int64_t prev = (int64_t)(uintptr_t)ws->WndProc;
        ws->WndProc = (WNDPROC64)(uintptr_t)dwNewLong;
        return prev;
    }
    if (nIndex == -6) {
        int64_t prev = (int64_t)(uintptr_t)ws->Instance;
        ws->Instance = (void *)(uintptr_t)dwNewLong;
        return prev;
    }
    return 0;
}

__attribute__((ms_abi))
void *LoadCursorW(void *hInstance, const uint16_t *lpCursorName) {
    (void)hInstance; (void)lpCursorName;
    return (void *)(uintptr_t)0x7001ULL;
}

__attribute__((ms_abi))
void *LoadIconW(void *hInstance, const uint16_t *lpIconName) {
    (void)hInstance; (void)lpIconName;
    return (void *)(uintptr_t)0x7002ULL;
}

__attribute__((ms_abi))
void *GetFocus(void) {
    uint64_t out_hw = 0ULL;
    int32_t st = u32_syscall4(U32_SYSCALL_FOCUS_OP, U32_FOCUS_OP_GET_FOCUS, 0ULL,
                              (uint64_t)(uintptr_t)&out_hw, 0ULL);
    if (st != 0 || out_hw == 0ULL) return NULL;
    U32_WND_SLOT *top = u32_find_wnd_u64(out_hw);
    if (top && top->FocusedChild != 0ULL) {
        U32_WND_SLOT *fc = u32_find_wnd_u64(top->FocusedChild);
        if (fc && u32_is_visible(fc) && u32_is_enabled(fc)) {
            return (void *)(uintptr_t)fc->Hwnd;
        }
        top->FocusedChild = 0ULL;
    }
    return (void *)(uintptr_t)out_hw;
}

__attribute__((ms_abi))
void *GetActiveWindow(void) {
    uint64_t out_hw = 0ULL;
    int32_t st = u32_syscall4(U32_SYSCALL_FOCUS_OP, U32_FOCUS_OP_GET_FOCUS, 0ULL,
                              (uint64_t)(uintptr_t)&out_hw, 0ULL);
    if (st != 0) return NULL;
    return (void *)(uintptr_t)out_hw;
}

__attribute__((ms_abi))
void *SetFocus(void *hwnd) {
    void *prev_focus = GetFocus();
    if (hwnd == NULL) {
        uint64_t cur_top = (uint64_t)(uintptr_t)GetActiveWindow();
        U32_WND_SLOT *ts = u32_find_wnd_u64(cur_top);
        if (ts && ts->FocusedChild != 0ULL) {
            U32_WND_SLOT *old_fc = u32_find_wnd_u64(ts->FocusedChild);
            ts->FocusedChild = 0ULL;
            if (old_fc && old_fc->WndProc) {
                (void)old_fc->WndProc((void *)(uintptr_t)old_fc->Hwnd, U32_WM_KILLFOCUS, 0ULL, 0);
            }
            u32_invalidate_host(ts);
        }
        uint64_t dummy = 0ULL;
        (void)u32_syscall4(U32_SYSCALL_FOCUS_OP, U32_FOCUS_OP_SET_FOCUS, 0ULL,
                           (uint64_t)(uintptr_t)&dummy, 0ULL);
        return prev_focus;
    }
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || !u32_is_visible(ws) || !u32_is_enabled(ws)) {
        u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (ws->IsChild) {
        U32_WND_SLOT *ps = u32_find_wnd_u64(ws->ParentHwnd);
        if (!ps || !u32_is_visible(ps)) {
            u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
            return NULL;
        }
        uint64_t prev_top = 0ULL;
        int32_t st = u32_syscall4(U32_SYSCALL_FOCUS_OP, U32_FOCUS_OP_SET_FOCUS,
                                  ps->Hwnd, (uint64_t)(uintptr_t)&prev_top, 0ULL);
        if (st != 0) {
            u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
            return NULL;
        }
        uint64_t old_ch = ps->FocusedChild;
        if (old_ch != ws->Hwnd) {
            ps->FocusedChild = ws->Hwnd;
            if (old_ch != 0ULL) {
                U32_WND_SLOT *old_fc = u32_find_wnd_u64(old_ch);
                if (old_fc && old_fc->WndProc) {
                    (void)old_fc->WndProc((void *)(uintptr_t)old_ch, U32_WM_KILLFOCUS, ws->Hwnd, 0);
                }
            }
            if (ws->WndProc) {
                (void)ws->WndProc(hwnd, U32_WM_SETFOCUS, old_ch, 0);
            }
            u32_invalidate_host(ps);
        }
        u32_set_last_error(0U);
        return prev_focus;
    }
    uint64_t prev_hw = 0ULL;
    int32_t st = u32_syscall4(U32_SYSCALL_FOCUS_OP, U32_FOCUS_OP_SET_FOCUS,
                              ws->Hwnd, (uint64_t)(uintptr_t)&prev_hw, 0ULL);
    if (st != 0) {
        u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (ws->FocusedChild != 0ULL) {
        U32_WND_SLOT *old_fc = u32_find_wnd_u64(ws->FocusedChild);
        ws->FocusedChild = 0ULL;
        if (old_fc && old_fc->WndProc) {
            (void)old_fc->WndProc((void *)(uintptr_t)old_fc->Hwnd, U32_WM_KILLFOCUS, ws->Hwnd, 0);
        }
        u32_invalidate_host(ws);
    }
    u32_set_last_error(0U);
    return prev_focus;
}

__attribute__((ms_abi))
void *WindowFromPoint(POINT64 pt) {
    uint64_t packed = ((uint64_t)(uint32_t)pt.y << 32) | (uint64_t)(uint32_t)pt.x;
    uint64_t out_hw = 0ULL;
    int32_t st = u32_syscall4(U32_SYSCALL_FOCUS_OP, U32_FOCUS_OP_WND_FROM_POINT,
                              packed, (uint64_t)(uintptr_t)&out_hw, 0ULL);
    if (st != 0) return NULL;
    return (void *)(uintptr_t)out_hw;
}

/* Milestone 26: +11 Window Text, Enable, Hierarchy, Validity & Capture Exports */

__attribute__((ms_abi))
int32_t SetWindowTextW(void *hwnd, const uint16_t *lpString) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    u32_set_last_error(0U);
    return (SendMessageW(hwnd, U32_WM_SETTEXT, 0ULL, (int64_t)(uintptr_t)lpString) != 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t GetWindowTextW(void *hwnd, uint16_t *lpString, int32_t nMaxCount) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    if (!lpString || nMaxCount <= 0) { u32_set_last_error(U32_ERR_INVALID_PARAMETER); return 0; }
    u32_set_last_error(0U);
    return (int32_t)SendMessageW(hwnd, U32_WM_GETTEXT, (uint64_t)(uint32_t)nMaxCount,
                                 (int64_t)(uintptr_t)lpString);
}

__attribute__((ms_abi))
int32_t GetWindowTextLengthW(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    u32_set_last_error(0U);
    return (int32_t)SendMessageW(hwnd, U32_WM_GETTEXTLENGTH, 0ULL, 0);
}

__attribute__((ms_abi))
int32_t EnableWindow(void *hwnd, int32_t bEnable) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    int32_t was_disabled = ((ws->Style & U32_WS_DISABLED) != 0U) ? 1 : 0;
    if (bEnable) {
        ws->Style &= ~U32_WS_DISABLED;
    } else {
        ws->Style |= U32_WS_DISABLED;
        ws->BtnPressed = 0;
        ws->BtnHover   = 0;
        if (g_CaptureHwnd == ws->Hwnd) g_CaptureHwnd = 0ULL;
        if (ws->IsChild) {
            U32_WND_SLOT *ps = u32_find_wnd_u64(ws->ParentHwnd);
            if (ps && ps->FocusedChild == ws->Hwnd) ps->FocusedChild = 0ULL;
        }
    }
    if (ws->WndProc) {
        (void)ws->WndProc(hwnd, U32_WM_ENABLE, bEnable ? 1ULL : 0ULL, 0);
    }
    u32_invalidate_host(ws);
    u32_set_last_error(0U);
    return was_disabled;
}

__attribute__((ms_abi))
int32_t IsWindowEnabled(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    return u32_is_enabled(ws);
}

__attribute__((ms_abi))
void *GetDlgItem(void *hDlg, int32_t nIDDlgItem) {
    U32_WND_SLOT *ps = u32_find_wnd(hDlg);
    if (!ps) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return NULL; }
    uint32_t id = (uint32_t)nIDDlgItem;
    for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
        U32_WND_SLOT *cs = &g_LocalWnds[i];
        if (cs->InUse && cs->IsChild && cs->ParentHwnd == ps->Hwnd && cs->CtrlId == id) {
            u32_set_last_error(0U);
            return (void *)(uintptr_t)cs->Hwnd;
        }
    }
    u32_set_last_error(1421U); /* ERROR_CONTROL_ID_NOT_FOUND */
    return NULL;
}

__attribute__((ms_abi))
int32_t GetDlgCtrlID(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || !ws->IsChild) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    return (int32_t)ws->CtrlId;
}

__attribute__((ms_abi))
void *GetParent(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return NULL; }
    return (void *)(uintptr_t)ws->ParentHwnd;
}

__attribute__((ms_abi))
int32_t IsWindow(void *hwnd) {
    return (u32_find_wnd(hwnd) != NULL) ? 1 : 0;
}

__attribute__((ms_abi))
void *SetCapture(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return NULL; }
    void *prev = (void *)(uintptr_t)g_CaptureHwnd;
    g_CaptureHwnd = ws->Hwnd;
    u32_set_last_error(0U);
    return prev;
}

__attribute__((ms_abi))
int32_t ReleaseCapture(void) {
    g_CaptureHwnd = 0ULL;
    u32_set_last_error(0U);
    return 1;
}

/* =========================================================================
 * Milestone 49 (M49-B): Append-only USER32.DLL Qt 5.15 Closure Extensions
 * Ordinals 43..152 (v0.4.5 locked ordinals 1..42 strictly unchanged;
 * zero GDI32.DLL imports strictly preserved).
 * ========================================================================= */

typedef struct _U32_POINT {
    int32_t x;
    int32_t y;
} U32_POINT;

typedef struct _U32_MONITORINFOEXW {
    uint32_t cbSize;
    RECT64   rcMonitor;
    RECT64   rcWork;
    uint32_t dwFlags;
    uint16_t szDevice[32];
} U32_MONITORINFOEXW;

typedef struct _U32_WINDOWPLACEMENT {
    uint32_t  length;
    uint32_t  flags;
    uint32_t  showCmd;
    U32_POINT ptMinPosition;
    U32_POINT ptMaxPosition;
    RECT64    rcNormalPosition;
} U32_WINDOWPLACEMENT;

typedef struct _U32_CURSORINFO {
    uint32_t  cbSize;
    uint32_t  flags;
    void     *hCursor;
    U32_POINT ptScreenPos;
} U32_CURSORINFO;

typedef struct _U32_DISPLAY_DEVICEW {
    uint32_t cb;
    uint16_t DeviceName[32];
    uint16_t DeviceString[128];
    uint32_t StateFlags;
    uint16_t DeviceID[128];
    uint16_t DeviceKey[128];
} U32_DISPLAY_DEVICEW;

typedef struct _U32_WNDCLASSW_OUT {
    uint32_t  style;
    WNDPROC64 lpfnWndProc;
    int32_t   cbClsExtra;
    int32_t   cbWndExtra;
    void     *hInstance;
    void     *hIcon;
    void     *hCursor;
    void     *hbrBackground;
    const uint16_t *lpszMenuName;
    const uint16_t *lpszClassName;
} U32_WNDCLASSW_OUT;

#define U32_PRIMARY_MONITOR   ((void *)(uintptr_t)0x554D4F4EULL)
#define U32_DESKTOP_HWND      ((void *)(uintptr_t)0x5544534BULL)
#define U32_DEFAULT_CURSOR    ((void *)(uintptr_t)0x55435552ULL)
#define U32_REG_MSG_BASE      0xC000U

static void    *g_CurCursor = U32_DEFAULT_CURSOR;
static int32_t  g_CursorX = 400;
static int32_t  g_CursorY = 300;
static uint32_t g_NextRegMsg = U32_REG_MSG_BASE;
static uint32_t g_NextClipFmt = 0xC100U;
static uint64_t g_NextTimerId = 1ULL;

static void u32_zero_mem(void *p, size_t n) {
    uint8_t *b = (uint8_t *)p;
    for (size_t i = 0U; i < n; ++i) b[i] = 0U;
}

static void u32_copy_ascii_w(const char *a, uint16_t *w, uint32_t cap) {
    uint32_t i = 0U;
    while (a[i] && i + 1U < cap) { w[i] = (uint8_t)a[i]; i++; }
    if (cap > 0U) w[i] = 0U;
}

static void u32_get_screen_wh(int32_t *out_w, int32_t *out_h) {
    U32_GUI_STATS s;
    s.ScreenWidth  = 800U;
    s.ScreenHeight = 600U;
    (void)u32_syscall4(U32_SYSCALL_QUERY_STATS, (uint64_t)(uintptr_t)&s, 0ULL, 0ULL, 0ULL);
    if (out_w) *out_w = (int32_t)s.ScreenWidth;
    if (out_h) *out_h = (int32_t)s.ScreenHeight;
}

/* --- Window geometry, coordinates, state, hierarchy --- */
__attribute__((ms_abi))
int32_t AdjustWindowRectEx(RECT64 *lpRect, uint32_t dwStyle, int32_t bMenu, uint32_t dwExStyle) {
    (void)bMenu; (void)dwExStyle;
    if (!lpRect) return 0;
    if ((dwStyle & 0x00C00000U) != 0U) { /* WS_CAPTION */
        lpRect->top -= 24;
    }
    if ((dwStyle & 0x00800000U) != 0U || (dwStyle & 0x00040000U) != 0U) { /* WS_BORDER / WS_THICKFRAME */
        lpRect->left   -= 2;
        lpRect->right  += 2;
        lpRect->bottom += 2;
    }
    return 1;
}

__attribute__((ms_abi))
int32_t GetWindowRect(void *hwnd, RECT64 *lpRect) {
    if (!lpRect) return 0;
    if (hwnd == U32_DESKTOP_HWND) {
        int32_t sw = 800, sh = 600;
        u32_get_screen_wh(&sw, &sh);
        lpRect->left = 0; lpRect->top = 0; lpRect->right = sw; lpRect->bottom = sh;
        return 1;
    }
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(U32_ERR_INVALID_WINDOW_HANDLE); return 0; }
    lpRect->left   = ws->X;
    lpRect->top    = ws->Y;
    lpRect->right  = ws->X + ws->W;
    lpRect->bottom = ws->Y + ws->H;
    return 1;
}

__attribute__((ms_abi))
int32_t ClientToScreen(void *hwnd, U32_POINT *lpPoint) {
    if (!lpPoint) return 0;
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return 0;
    lpPoint->x += ws->X;
    lpPoint->y += ws->Y;
    return 1;
}

__attribute__((ms_abi))
int32_t ScreenToClient(void *hwnd, U32_POINT *lpPoint) {
    if (!lpPoint) return 0;
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return 0;
    lpPoint->x -= ws->X;
    lpPoint->y -= ws->Y;
    return 1;
}

__attribute__((ms_abi))
int32_t MoveWindow(void *hwnd, int32_t X, int32_t Y, int32_t nWidth, int32_t nHeight, int32_t bRepaint) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return 0;
    ws->X = X; ws->Y = Y; ws->W = nWidth; ws->H = nHeight;
    if (bRepaint) InvalidateRect(hwnd, NULL, 1);
    return 1;
}

__attribute__((ms_abi))
int32_t SetWindowPos(void *hwnd, void *hInsertAfter, int32_t X, int32_t Y, int32_t cx, int32_t cy, uint32_t uFlags) {
    (void)hInsertAfter;
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return 0;
    if ((uFlags & 0x0002U) == 0U) { ws->X = X; ws->Y = Y; }   /* !SWP_NOMOVE */
    if ((uFlags & 0x0001U) == 0U) { ws->W = cx; ws->H = cy; } /* !SWP_NOSIZE */
    if ((uFlags & 0x0040U) != 0U) ShowWindow(hwnd, 5);        /* SWP_SHOWWINDOW */
    if ((uFlags & 0x0080U) != 0U) ShowWindow(hwnd, 0);        /* SWP_HIDEWINDOW */
    return 1;
}

__attribute__((ms_abi))
int32_t GetWindowPlacement(void *hwnd, U32_WINDOWPLACEMENT *lpwndpl) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || !lpwndpl) return 0;
    lpwndpl->length  = (uint32_t)sizeof(*lpwndpl);
    lpwndpl->flags   = 0U;
    lpwndpl->showCmd = ((ws->Style & 0x10000000U) != 0U) ? 1U : 0U;
    lpwndpl->ptMinPosition.x = -1; lpwndpl->ptMinPosition.y = -1;
    lpwndpl->ptMaxPosition.x = -1; lpwndpl->ptMaxPosition.y = -1;
    lpwndpl->rcNormalPosition.left   = ws->X;
    lpwndpl->rcNormalPosition.top    = ws->Y;
    lpwndpl->rcNormalPosition.right  = ws->X + ws->W;
    lpwndpl->rcNormalPosition.bottom = ws->Y + ws->H;
    return 1;
}

__attribute__((ms_abi))
int32_t SetWindowPlacement(void *hwnd, const U32_WINDOWPLACEMENT *lpwndpl) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || !lpwndpl) return 0;
    ws->X = lpwndpl->rcNormalPosition.left;
    ws->Y = lpwndpl->rcNormalPosition.top;
    ws->W = lpwndpl->rcNormalPosition.right - lpwndpl->rcNormalPosition.left;
    ws->H = lpwndpl->rcNormalPosition.bottom - lpwndpl->rcNormalPosition.top;
    return 1;
}

__attribute__((ms_abi))
int32_t IsWindowVisible(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return 0;
    return ((ws->Style & 0x10000000U) != 0U) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t IsIconic(void *hwnd) { (void)hwnd; return 0; }

__attribute__((ms_abi))
int32_t IsZoomed(void *hwnd) { (void)hwnd; return 0; }

__attribute__((ms_abi))
int32_t IsHungAppWindow(void *hwnd) { (void)hwnd; return 0; }

__attribute__((ms_abi))
int32_t IsChild(void *hParent, void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || !hParent) return 0;
    return (ws->ParentHwnd == (uint64_t)(uintptr_t)hParent) ? 1 : 0;
}

__attribute__((ms_abi))
void *GetAncestor(void *hwnd, uint32_t gaFlags) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return NULL;
    if (gaFlags == 1U) return (void *)(uintptr_t)ws->ParentHwnd; /* GA_PARENT */
    return (ws->ParentHwnd != 0ULL) ? (void *)(uintptr_t)ws->ParentHwnd : hwnd;
}

__attribute__((ms_abi))
void *GetWindow(void *hwnd, uint32_t uCmd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return NULL;
    if (uCmd == 4U) return (void *)(uintptr_t)ws->ParentHwnd; /* GW_OWNER */
    return NULL;
}

__attribute__((ms_abi))
void *SetParent(void *hWndChild, void *hWndNewParent) {
    U32_WND_SLOT *ws = u32_find_wnd(hWndChild);
    if (!ws) return NULL;
    void *prev = (void *)(uintptr_t)ws->ParentHwnd;
    ws->ParentHwnd = (uint64_t)(uintptr_t)hWndNewParent;
    ws->IsChild    = (hWndNewParent != NULL) ? 1U : 0U;
    return prev;
}

__attribute__((ms_abi))
void *GetDesktopWindow(void) { return U32_DESKTOP_HWND; }

__attribute__((ms_abi))
void *GetForegroundWindow(void) { return GetActiveWindow(); }

__attribute__((ms_abi))
int32_t SetForegroundWindow(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return 0;
    SetFocus(hwnd);
    if (ws->WndProc && !ws->IsChild) {
        (void)ws->WndProc(hwnd, 0x0006U /* WM_ACTIVATE */, 1ULL /* WA_ACTIVE */, 0);
    }
    return 1;
}

__attribute__((ms_abi))
void *GetCapture(void) { return (void *)(uintptr_t)g_CaptureHwnd; }

__attribute__((ms_abi))
int32_t GetWindowLongW(void *hwnd, int32_t nIndex) {
    return (int32_t)GetWindowLongPtrW(hwnd, nIndex);
}

__attribute__((ms_abi))
int32_t SetWindowLongW(void *hwnd, int32_t nIndex, int32_t dwNewLong) {
    return (int32_t)SetWindowLongPtrW(hwnd, nIndex, (int64_t)dwNewLong);
}

__attribute__((ms_abi))
uint32_t GetWindowThreadProcessId(void *hwnd, uint32_t *lpdwProcessId) {
    (void)hwnd;
    uint64_t pid = 0ULL, tid = 0ULL;
    __asm__ __volatile__ ("movq %%gs:0x40, %0" : "=r"(pid));
    __asm__ __volatile__ ("movq %%gs:0x48, %0" : "=r"(tid));
    if (lpdwProcessId) *lpdwProcessId = (pid != 0ULL) ? (uint32_t)pid : 1U;
    return (tid != 0ULL) ? (uint32_t)tid : 1U;
}

__attribute__((ms_abi))
int32_t EnumWindows(int32_t (__attribute__((ms_abi)) *lpEnumFunc)(void *, intptr_t), intptr_t lParam) {
    if (!lpEnumFunc) return 0;
    for (uint32_t i = 0U; i < U32_MAX_WNDS; ++i) {
        if (g_LocalWnds[i].InUse && !g_LocalWnds[i].IsChild) {
            if (!lpEnumFunc((void *)(uintptr_t)g_LocalWnds[i].Hwnd, lParam)) break;
        }
    }
    return 1;
}

__attribute__((ms_abi))
void *FindWindowA(const char *lpClassName, const char *lpWindowName) {
    (void)lpClassName; (void)lpWindowName;
    return NULL;
}

__attribute__((ms_abi))
void *ChildWindowFromPointEx(void *hwndParent, U32_POINT pt, uint32_t uFlags) {
    (void)uFlags;
    if (!u32_find_wnd(hwndParent)) return NULL;
    for (uint32_t i = 0U; i < U32_MAX_WNDS; ++i) {
        U32_WND_SLOT *c = &g_LocalWnds[i];
        if (c->InUse && c->ParentHwnd == (uint64_t)(uintptr_t)hwndParent) {
            if (pt.x >= c->X && pt.x < c->X + c->W && pt.y >= c->Y && pt.y < c->Y + c->H) {
                return (void *)(uintptr_t)c->Hwnd;
            }
        }
    }
    return hwndParent;
}

__attribute__((ms_abi))
int32_t GetUpdateRect(void *hwnd, RECT64 *lpRect, int32_t bErase) {
    (void)bErase;
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || !ws->NeedsPaint) return 0;
    if (lpRect) GetClientRect(hwnd, lpRect);
    return 1;
}

__attribute__((ms_abi))
int32_t GetClassInfoW(void *hInstance, const uint16_t *lpClassName, U32_WNDCLASSW_OUT *lpWndClass) {
    (void)hInstance;
    U32_CLASS_SLOT *cs = u32_find_class(lpClassName);
    if (!cs || !lpWndClass) return 0;
    u32_zero_mem(lpWndClass, sizeof(*lpWndClass));
    lpWndClass->style         = cs->Style;
    lpWndClass->lpfnWndProc   = cs->WndProc;
    lpWndClass->hInstance     = cs->Instance;
    lpWndClass->hbrBackground = cs->BgBrush;
    lpWndClass->lpszClassName = cs->Name;
    return 1;
}

__attribute__((ms_abi))
uint32_t RealGetWindowClassW(void *hwnd, uint16_t *ptszClassName, uint32_t cchClassNameMax) {
    if (!u32_find_wnd(hwnd) || !ptszClassName || cchClassNameMax == 0U) return 0U;
    u32_copy_ascii_w("ApexWnd", ptszClassName, cchClassNameMax);
    return 7U;
}

/* --- Monitors & Display --- */
__attribute__((ms_abi))
void *MonitorFromWindow(void *hwnd, uint32_t dwFlags) {
    (void)hwnd; (void)dwFlags;
    return U32_PRIMARY_MONITOR;
}

__attribute__((ms_abi))
void *MonitorFromPoint(U32_POINT pt, uint32_t dwFlags) {
    (void)pt; (void)dwFlags;
    return U32_PRIMARY_MONITOR;
}

__attribute__((ms_abi))
int32_t GetMonitorInfoW(void *hMonitor, U32_MONITORINFOEXW *lpmi) {
    if (!hMonitor || !lpmi || lpmi->cbSize < 40U) return 0;
    int32_t sw = 800, sh = 600;
    u32_get_screen_wh(&sw, &sh);
    lpmi->rcMonitor.left = 0; lpmi->rcMonitor.top = 0; lpmi->rcMonitor.right = sw; lpmi->rcMonitor.bottom = sh;
    lpmi->rcWork.left    = 0; lpmi->rcWork.top    = 0; lpmi->rcWork.right    = sw; lpmi->rcWork.bottom    = sh - 32;
    lpmi->dwFlags        = 1U; /* MONITORINFOF_PRIMARY */
    if (lpmi->cbSize >= (uint32_t)sizeof(U32_MONITORINFOEXW)) {
        u32_copy_ascii_w("\\\\.\\DISPLAY1", lpmi->szDevice, 32U);
    }
    return 1;
}

__attribute__((ms_abi))
int32_t EnumDisplayMonitors(void *hdc, const RECT64 *lprcClip,
                            int32_t (__attribute__((ms_abi)) *lpfnEnum)(void *, void *, RECT64 *, intptr_t),
                            intptr_t dwData) {
    (void)lprcClip;
    if (!lpfnEnum) return 0;
    int32_t sw = 800, sh = 600;
    u32_get_screen_wh(&sw, &sh);
    RECT64 rc;
    rc.left = 0; rc.top = 0; rc.right = sw; rc.bottom = sh;
    (void)lpfnEnum(U32_PRIMARY_MONITOR, hdc, &rc, dwData);
    return 1;
}

__attribute__((ms_abi))
int32_t EnumDisplayDevicesW(const uint16_t *lpDevice, uint32_t iDevNum, U32_DISPLAY_DEVICEW *lpDisp, uint32_t dwFlags) {
    (void)dwFlags;
    if (!lpDisp || iDevNum != 0U) return 0;
    if (lpDevice != NULL) return 0;
    u32_copy_ascii_w("\\\\.\\DISPLAY1", lpDisp->DeviceName, 32U);
    u32_copy_ascii_w("Apex OS Display", lpDisp->DeviceString, 128U);
    lpDisp->StateFlags = 0x00000005U; /* ATTACHED_TO_DESKTOP | PRIMARY_DEVICE */
    return 1;
}

/* --- System Colors, Parameters, Keyboard, Cursor, Timers, Messages --- */
__attribute__((ms_abi))
uint32_t GetSysColor(int32_t nIndex) {
    switch (nIndex) {
        case 5:  return 0x00FFFFFFU; /* COLOR_WINDOW */
        case 8:  return 0x00000000U; /* COLOR_WINDOWTEXT */
        case 15: return 0x00F0F0F0U; /* COLOR_BTNFACE */
        case 18: return 0x00000000U; /* COLOR_BTNTEXT */
        case 13: return 0x00D77800U; /* COLOR_HIGHLIGHT */
        case 14: return 0x00FFFFFFU; /* COLOR_HIGHLIGHTTEXT */
        default: return 0x00C0C0C0U;
    }
}

__attribute__((ms_abi))
void *GetSysColorBrush(int32_t nIndex) {
    uint32_t cr = GetSysColor(nIndex);
    uint32_t argb = 0xFF000000U | ((cr & 0xFFU) << 16) | (cr & 0xFF00U) | ((cr >> 16) & 0xFFU);
    uint64_t h = 0ULL;
    if (u32_syscall4(U32_SYSCALL_GDI_CREATE_BRUSH, (uint64_t)argb, (uint64_t)(uintptr_t)&h, 0ULL, 0ULL) < 0) {
        return NULL;
    }
    return (void *)(uintptr_t)h;
}

__attribute__((ms_abi))
int32_t SystemParametersInfoW(uint32_t uiAction, uint32_t uiParam, void *pvParam, uint32_t fWinIni) {
    (void)uiParam; (void)fWinIni;
    if (uiAction == 0x002FU && pvParam) { /* SPI_SETWORKAREA */
        int32_t st = u32_syscall4(U32_M67_SYSCALL_WORKAREA, 1ULL,
                                  (uint64_t)(uintptr_t)pvParam,
                                  (fWinIni & 2U) ? 1ULL : 0ULL, 0ULL);
        return (st >= 0) ? 1 : 0;
    }
    if (uiAction == 0x0030U && pvParam) { /* SPI_GETWORKAREA */
        int32_t st = u32_syscall4(U32_M67_SYSCALL_WORKAREA, 0ULL,
                                  (uint64_t)(uintptr_t)pvParam, 0ULL, 0ULL);
        if (st >= 0) return 1;
        if ((uint32_t)st == 0xC0000005U) return 0;
        int32_t sw = 800, sh = 600;
        u32_get_screen_wh(&sw, &sh);
        RECT64 *rc = (RECT64 *)pvParam;
        rc->left = 0; rc->top = 0; rc->right = sw; rc->bottom = sh - 32;
        return 1;
    }
    if (uiAction == 0x0068U && pvParam) { /* SPI_GETWHEELSCROLLLINES */
        *(uint32_t *)pvParam = 3U;
        return 1;
    }
    if (uiAction == 0x004AU && pvParam) { /* SPI_GETFONTSMOOTHING */
        *(int32_t *)pvParam = 0;
        return 1;
    }
    if (uiAction == 0x0029U && pvParam && uiParam >= 500U) { /* SPI_GETNONCLIENTMETRICS */
        typedef struct _U32_LOGFONTW {
            int32_t  lfHeight;
            int32_t  lfWidth;
            int32_t  lfEscapement;
            int32_t  lfOrientation;
            int32_t  lfWeight;
            uint8_t  lfItalic;
            uint8_t  lfUnderline;
            uint8_t  lfStrikeOut;
            uint8_t  lfCharSet;
            uint8_t  lfOutPrecision;
            uint8_t  lfClipPrecision;
            uint8_t  lfQuality;
            uint8_t  lfPitchAndFamily;
            uint16_t lfFaceName[32];
        } U32_LOGFONTW;
        typedef struct _U32_NONCLIENTMETRICSW {
            uint32_t     cbSize;
            int32_t      iBorderWidth;
            int32_t      iScrollWidth;
            int32_t      iScrollHeight;
            int32_t      iCaptionWidth;
            int32_t      iCaptionHeight;
            U32_LOGFONTW lfCaptionFont;
            int32_t      iSmCaptionWidth;
            int32_t      iSmCaptionHeight;
            U32_LOGFONTW lfSmCaptionFont;
            int32_t      iMenuWidth;
            int32_t      iMenuHeight;
            U32_LOGFONTW lfMenuFont;
            U32_LOGFONTW lfStatusFont;
            U32_LOGFONTW lfMessageFont;
        } U32_NONCLIENTMETRICSW;
        U32_NONCLIENTMETRICSW *ncm = (U32_NONCLIENTMETRICSW *)pvParam;
        uint32_t orig_cb = ncm->cbSize;
        u32_zero_mem(ncm, sizeof(*ncm));
        ncm->cbSize           = orig_cb ? orig_cb : (uint32_t)sizeof(*ncm);
        ncm->iBorderWidth     = 1;
        ncm->iScrollWidth     = 16;
        ncm->iScrollHeight    = 16;
        ncm->iCaptionWidth    = 22;
        ncm->iCaptionHeight   = 22;
        ncm->iSmCaptionWidth  = 18;
        ncm->iSmCaptionHeight = 18;
        ncm->iMenuWidth       = 19;
        ncm->iMenuHeight      = 19;
        U32_LOGFONTW *fonts[5] = {
            &ncm->lfCaptionFont, &ncm->lfSmCaptionFont, &ncm->lfMenuFont,
            &ncm->lfStatusFont, &ncm->lfMessageFont
        };
        static const uint16_t k_face[] = { 'S','e','g','o','e',' ','U','I',0 };
        for (int fi = 0; fi < 5; ++fi) {
            fonts[fi]->lfHeight = -12;
            fonts[fi]->lfWeight = 400;
            for (int ci = 0; k_face[ci]; ++ci) fonts[fi]->lfFaceName[ci] = k_face[ci];
        }
        return 1;
    }
    return 0;
}

__attribute__((ms_abi))
uint32_t GetDoubleClickTime(void) { return 500U; }

__attribute__((ms_abi))
uint32_t GetCaretBlinkTime(void) { return 530U; }

__attribute__((ms_abi))
int16_t GetKeyState(int32_t nVirtKey) { (void)nVirtKey; return 0; }

__attribute__((ms_abi))
int16_t GetAsyncKeyState(int32_t vKey) { (void)vKey; return 0; }

__attribute__((ms_abi))
int32_t GetKeyboardState(uint8_t *lpKeyState) {
    if (!lpKeyState) return 0;
    u32_zero_mem(lpKeyState, 256U);
    return 1;
}

__attribute__((ms_abi))
void *GetKeyboardLayout(uint32_t idThread) { (void)idThread; return (void *)(uintptr_t)0x04090409ULL; }

__attribute__((ms_abi))
int32_t GetKeyboardLayoutList(int32_t nBuff, void **lpList) {
    if (nBuff > 0 && lpList) lpList[0] = (void *)(uintptr_t)0x04090409ULL;
    return 1;
}

__attribute__((ms_abi))
uint32_t MapVirtualKeyW(uint32_t uCode, uint32_t uMapType) {
    if (uMapType == 2U) { /* MAPVK_VK_TO_CHAR */
        if (uCode >= 0x20U && uCode <= 0x7EU) return uCode;
        return 0U;
    }
    return uCode;
}

__attribute__((ms_abi))
int32_t ToUnicode(uint32_t wVirtKey, uint32_t wScanCode, const uint8_t *lpKeyState,
                  uint16_t *pwszBuff, int32_t cchBuff, uint32_t wFlags) {
    (void)wScanCode; (void)lpKeyState; (void)wFlags;
    if (!pwszBuff || cchBuff <= 0) return 0;
    if (wVirtKey >= 0x20U && wVirtKey <= 0x7EU) {
        pwszBuff[0] = (uint16_t)wVirtKey;
        return 1;
    }
    if (wVirtKey == 0x0DU || wVirtKey == 0x08U || wVirtKey == 0x09U || wVirtKey == 0x1BU) {
        pwszBuff[0] = (uint16_t)wVirtKey;
        return 1;
    }
    return 0;
}

__attribute__((ms_abi))
int32_t ToAscii(uint32_t uVirtKey, uint32_t uScanCode, const uint8_t *lpKeyState, uint16_t *lpChar, uint32_t uFlags) {
    uint16_t wc = 0U;
    int32_t n = ToUnicode(uVirtKey, uScanCode, lpKeyState, &wc, 1, uFlags);
    if (n > 0 && lpChar) *lpChar = (uint16_t)(wc & 0xFFU);
    return n;
}

__attribute__((ms_abi))
void *GetCursor(void) { return g_CurCursor; }

__attribute__((ms_abi))
void *SetCursor(void *hCursor) {
    void *prev = g_CurCursor;
    g_CurCursor = hCursor;
    return prev;
}

__attribute__((ms_abi))
int32_t GetCursorPos(U32_POINT *lpPoint) {
    if (!lpPoint) return 0;
    lpPoint->x = g_CursorX;
    lpPoint->y = g_CursorY;
    return 1;
}

__attribute__((ms_abi))
int32_t SetCursorPos(int32_t X, int32_t Y) {
    g_CursorX = X;
    g_CursorY = Y;
    return 1;
}

__attribute__((ms_abi))
int32_t GetCursorInfo(U32_CURSORINFO *pci) {
    if (!pci || pci->cbSize < (uint32_t)sizeof(*pci)) return 0;
    pci->flags         = 1U; /* CURSOR_SHOWING */
    pci->hCursor       = g_CurCursor;
    pci->ptScreenPos.x = g_CursorX;
    pci->ptScreenPos.y = g_CursorY;
    return 1;
}

__attribute__((ms_abi))
uint64_t SetTimer(void *hwnd, uint64_t nIDEvent, uint32_t uElapse, void *lpTimerFunc) {
    uint64_t id = (nIDEvent != 0ULL) ? nIDEvent : (g_NextTimerId++);
    uint64_t now = u32_now_ms();
    int free_idx = -1;
    for (uint32_t i = 0U; i < U32_MAX_TIMERS; ++i) {
        if (g_Timers[i].InUse && g_Timers[i].Hwnd == hwnd && g_Timers[i].Id == id) {
            g_Timers[i].IntervalMs = uElapse;
            g_Timers[i].NextDueMs  = now + (uint64_t)uElapse;
            g_Timers[i].TimerProc  = lpTimerFunc;
            return id;
        }
        if (!g_Timers[i].InUse && free_idx < 0) free_idx = (int)i;
    }
    if (free_idx >= 0) {
        g_Timers[free_idx].InUse      = 1U;
        g_Timers[free_idx].Hwnd       = hwnd;
        g_Timers[free_idx].Id         = id;
        g_Timers[free_idx].IntervalMs = uElapse;
        g_Timers[free_idx].NextDueMs  = now + (uint64_t)uElapse;
        g_Timers[free_idx].TimerProc  = lpTimerFunc;
    }
    return id;
}

__attribute__((ms_abi))
int32_t KillTimer(void *hwnd, uint64_t uIDEvent) {
    for (uint32_t i = 0U; i < U32_MAX_TIMERS; ++i) {
        if (g_Timers[i].InUse && g_Timers[i].Hwnd == hwnd && g_Timers[i].Id == uIDEvent) {
            g_Timers[i].InUse = 0U;
            return 1;
        }
    }
    return 1;
}

__attribute__((ms_abi))
uint32_t GetQueueStatus(uint32_t flags) {
    if (g_QuitPosted || g_CharCount > 0U || u32_has_due_timer()) {
        return (flags & 0x00FFU) | ((flags & 0x00FFU) << 16);
    }
    U32_KERN_MSG km;
    int32_t st = u32_syscall4(U32_SYSCALL_PEEK_MSG, (uint64_t)(uintptr_t)&km, 0ULL, 0ULL, 0ULL);
    if (st == 0) {
        return (flags & 0x00FFU) | ((flags & 0x00FFU) << 16);
    }
    return 0U;
}

__attribute__((ms_abi))
uint32_t MsgWaitForMultipleObjectsEx(uint32_t nCount, void *const *pHandles,
                                     uint32_t dwMilliseconds, uint32_t dwWakeMask, uint32_t dwFlags) {
    (void)pHandles; (void)dwFlags;
    if (GetQueueStatus(dwWakeMask) != 0U) {
        return nCount; /* WAIT_OBJECT_0 + nCount: message queue ready */
    }
    if (dwMilliseconds == 0U) {
        return 0x00000102U; /* WAIT_TIMEOUT */
    }
    uint32_t wait_ms = (dwMilliseconds == 0xFFFFFFFFU) ? 20U : (dwMilliseconds > 20U ? 20U : dwMilliseconds);
    (void)u32_syscall4(U32_SYSCALL_WAIT_EVENT, (uint64_t)wait_ms, 0ULL, 0ULL, 0ULL);
    if (GetQueueStatus(dwWakeMask) != 0U) {
        return nCount; /* WAIT_OBJECT_0 + nCount: message queue ready */
    }
    return 0x00000102U; /* WAIT_TIMEOUT */
}

__attribute__((ms_abi))
intptr_t GetMessageExtraInfo(void) { return 0; }

__attribute__((ms_abi))
int32_t PostThreadMessageW(uint32_t idThread, uint32_t Msg, uint64_t wParam, int64_t lParam) {
    (void)idThread;
    return PostMessageW(NULL, Msg, wParam, lParam);
}

__attribute__((ms_abi))
uint32_t RegisterWindowMessageW(const uint16_t *lpString) {
    if (!lpString) return 0U;
    return g_NextRegMsg++;
}

__attribute__((ms_abi))
uint32_t RegisterClipboardFormatW(const uint16_t *lpszFormat) {
    if (!lpszFormat) return 0U;
    return g_NextClipFmt++;
}

__attribute__((ms_abi))
int32_t GetClipboardFormatNameW(uint32_t fmt, uint16_t *lpszFormatName, int32_t cchMaxCount) {
    (void)fmt; (void)lpszFormatName; (void)cchMaxCount;
    return 0;
}

__attribute__((ms_abi))
void *LoadImageW(void *hInst, const uint16_t *name, uint32_t type, int32_t cx, int32_t cy, uint32_t fuLoad) {
    (void)cx; (void)cy; (void)fuLoad;
    if (type == 2U) return LoadCursorW(hInst, name);
    if (type == 1U) return LoadIconW(hInst, name);
    return NULL;
}

/* --- Caret, Menu, Icon/Cursor creation, Touch, Layered, Clipboard, Notifications (honest minimal/unsupported) --- */
__attribute__((ms_abi)) int32_t CreateCaret(void *a, void *b, int32_t c, int32_t d) { (void)a; (void)b; (void)c; (void)d; return 1; }
__attribute__((ms_abi)) int32_t DestroyCaret(void) { return 1; }
__attribute__((ms_abi)) int32_t ShowCaret(void *a) { (void)a; return 1; }
__attribute__((ms_abi)) int32_t HideCaret(void *a) { (void)a; return 1; }
__attribute__((ms_abi)) int32_t SetCaretPos(int32_t x, int32_t y) { (void)x; (void)y; return 1; }
__attribute__((ms_abi)) int32_t TrackMouseEvent(void *lpEventTrack) { return lpEventTrack ? 1 : 0; }
__attribute__((ms_abi)) int32_t AttachThreadInput(uint32_t idAttach, uint32_t idAttachTo, int32_t fAttach) {
    int32_t st = u32_syscall4(U32_M67_SYSCALL_THREAD_INPUT, (uint64_t)idAttach, (uint64_t)idAttachTo, fAttach ? 1ULL : 0ULL, 0ULL);
    return (st >= 0) ? 1 : 0;
}
__attribute__((ms_abi)) int32_t MessageBeep(uint32_t uType) { (void)uType; return 1; }
__attribute__((ms_abi)) int32_t FlashWindowEx(void *pfwi) { (void)pfwi; return 0; }
__attribute__((ms_abi)) int32_t ChangeWindowMessageFilterEx(void *a, uint32_t b, uint32_t c, void *d) { (void)a; (void)b; (void)c; (void)d; return 0; }
__attribute__((ms_abi)) void   *SetClipboardViewer(void *a) { (void)a; return NULL; }
__attribute__((ms_abi)) int32_t ChangeClipboardChain(void *a, void *b) { (void)a; (void)b; return 0; }
__attribute__((ms_abi)) void   *CreateCursor(void *a, int32_t b, int32_t c, int32_t d, int32_t e, const void *f, const void *g) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; return NULL; }
__attribute__((ms_abi)) int32_t DestroyCursor(void *a) { (void)a; return 1; }
__attribute__((ms_abi)) void   *CreateIconIndirect(void *a) { (void)a; return NULL; }
__attribute__((ms_abi)) int32_t DestroyIcon(void *a) { (void)a; return 1; }
__attribute__((ms_abi)) int32_t GetIconInfo(void *a, void *b) { (void)a; (void)b; return 0; }
__attribute__((ms_abi)) int32_t DrawIconEx(void *a, int32_t b, int32_t c, void *d, int32_t e, int32_t f, uint32_t g, void *h, uint32_t i) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; return 0; }
__attribute__((ms_abi)) void   *CreateMenu(void) { return NULL; }
__attribute__((ms_abi)) void   *CreatePopupMenu(void) { return NULL; }
__attribute__((ms_abi)) int32_t DestroyMenu(void *a) { (void)a; return 0; }
__attribute__((ms_abi)) void   *GetMenu(void *a) { (void)a; return NULL; }
__attribute__((ms_abi)) int32_t SetMenu(void *a, void *b) { (void)a; (void)b; return 0; }
__attribute__((ms_abi)) void   *GetSystemMenu(void *a, int32_t b) { (void)a; (void)b; return NULL; }
__attribute__((ms_abi)) int32_t AppendMenuW(void *a, uint32_t b, uint64_t c, const uint16_t *d) { (void)a; (void)b; (void)c; (void)d; return 0; }
__attribute__((ms_abi)) int32_t InsertMenuW(void *a, uint32_t b, uint32_t c, uint64_t d, const uint16_t *e) { (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
__attribute__((ms_abi)) int32_t ModifyMenuW(void *a, uint32_t b, uint32_t c, uint64_t d, const uint16_t *e) { (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
__attribute__((ms_abi)) int32_t RemoveMenu(void *a, uint32_t b, uint32_t c) { (void)a; (void)b; (void)c; return 0; }
__attribute__((ms_abi)) int32_t EnableMenuItem(void *a, uint32_t b, uint32_t c) { (void)a; (void)b; (void)c; return -1; }
__attribute__((ms_abi)) int32_t DrawMenuBar(void *a) { (void)a; return 0; }
__attribute__((ms_abi)) int32_t GetMenuItemInfoW(void *a, uint32_t b, int32_t c, void *d) { (void)a; (void)b; (void)c; (void)d; return 0; }
__attribute__((ms_abi)) int32_t SetMenuItemInfoW(void *a, uint32_t b, int32_t c, const void *d) { (void)a; (void)b; (void)c; (void)d; return 0; }
__attribute__((ms_abi)) int32_t TrackPopupMenu(void *a, uint32_t b, int32_t c, int32_t d, int32_t e, void *f, const void *g) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; return 0; }
__attribute__((ms_abi)) int32_t TrackPopupMenuEx(void *a, uint32_t b, int32_t c, int32_t d, void *e, void *f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return 0; }
__attribute__((ms_abi)) int32_t MessageBoxW(void *a, const uint16_t *b, const uint16_t *c, uint32_t d) { (void)a; (void)b; (void)c; (void)d; return 1; }
typedef struct _U32_M67_LAYERED_REQ {
    uint64_t Hwnd;
    uint32_t ColorKey;
    uint8_t  Alpha, BlendOp, AlphaFormat, Reserved;
    uint32_t Flags, SrcStride;
    uint64_t SrcArgbPtr;
    int32_t  Width, Height;
} U32_M67_LAYERED_REQ;

__attribute__((ms_abi)) int32_t SetLayeredWindowAttributes(void *hwnd, uint32_t crKey, uint8_t bAlpha, uint32_t dwFlags) {
    U32_M67_LAYERED_REQ req;
    req.Hwnd = (uint64_t)(uintptr_t)hwnd;
    req.ColorKey = crKey; req.Alpha = bAlpha; req.BlendOp = 0U; req.AlphaFormat = 0U; req.Reserved = 0U;
    req.Flags = dwFlags; req.SrcStride = 0U; req.SrcArgbPtr = 0ULL; req.Width = 0; req.Height = 0;
    int32_t st = u32_syscall4(U32_M67_SYSCALL_LAYERED, (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
    return (st >= 0) ? 1 : 0;
}
__attribute__((ms_abi)) int32_t UpdateLayeredWindow(void *hwnd, void *hdcDst, void *pptDst, void *psize,
                                                    void *hdcSrc, void *pptSrc, uint32_t crKey,
                                                    void *pblend, uint32_t dwFlags) {
    (void)hdcDst; (void)pptDst; (void)hdcSrc; (void)pptSrc;
    U32_M67_LAYERED_REQ req;
    req.Hwnd = (uint64_t)(uintptr_t)hwnd;
    req.ColorKey = crKey;
    req.Alpha = 255U; req.BlendOp = 0U; req.AlphaFormat = 0U; req.Reserved = 0U;
    if (pblend) {
        const uint8_t *bf = (const uint8_t *)pblend;
        req.BlendOp = bf[0]; req.Alpha = bf[2]; req.AlphaFormat = bf[3];
    }
    req.Flags = dwFlags; req.SrcStride = 0U; req.SrcArgbPtr = 0ULL;
    req.Width = psize ? ((const int32_t *)psize)[0] : 0;
    req.Height = psize ? ((const int32_t *)psize)[1] : 0;
    int32_t st = u32_syscall4(U32_M67_SYSCALL_LAYERED, (uint64_t)(uintptr_t)&req, 1ULL, 0ULL, 0ULL);
    return (st >= 0) ? 1 : 0;
}
__attribute__((ms_abi)) int32_t UpdateLayeredWindowIndirect(void *a, const void *b) { (void)a; (void)b; return 0; }
__attribute__((ms_abi)) int32_t SetWindowRgn(void *a, void *b, int32_t c) { (void)a; (void)b; (void)c; return 0; }
__attribute__((ms_abi)) int32_t RegisterTouchWindow(void *a, uint32_t b) { (void)a; (void)b; return 0; }
__attribute__((ms_abi)) int32_t UnregisterTouchWindow(void *a) { (void)a; return 0; }
__attribute__((ms_abi)) int32_t IsTouchWindow(void *a, uint32_t *b) { (void)a; if (b) *b = 0U; return 0; }
__attribute__((ms_abi)) int32_t GetTouchInputInfo(void *a, uint32_t b, void *c, int32_t d) { (void)a; (void)b; (void)c; (void)d; return 0; }
__attribute__((ms_abi)) int32_t CloseTouchInputHandle(void *a) { (void)a; return 0; }
__attribute__((ms_abi)) void   *RegisterDeviceNotificationW(void *a, void *b, uint32_t c) { (void)a; (void)b; (void)c; return NULL; }
__attribute__((ms_abi)) int32_t UnregisterDeviceNotification(void *a) { (void)a; return 0; }
__attribute__((ms_abi)) void   *RegisterPowerSettingNotification(void *a, const void *b, uint32_t c) { (void)a; (void)b; (void)c; return NULL; }
__attribute__((ms_abi)) int32_t UnregisterPowerSettingNotification(void *a) { (void)a; return 0; }

/* --- M49 Commit 9: Final 4 Qt 5.15.2 USER32.DLL append-only exports --- */
typedef struct _U32_HOOK_SLOT {
    int32_t  InUse;
    int32_t  IdHook;
    void    *Proc;
    uint32_t ThreadId;
} U32_HOOK_SLOT;

#define U32_MAX_HOOKS 8U
#define U32_HOOK_HANDLE_BASE 0x484F0001ULL
static U32_HOOK_SLOT g_Hooks[U32_MAX_HOOKS];
static int32_t g_InGetMsgHook = 0;

static void u32_dispatch_getmsg_hooks(uint64_t remove_flag, MSG64 *lpMsg) {
    if (g_InGetMsgHook || !lpMsg) return;
    g_InGetMsgHook = 1;
    typedef int64_t (__attribute__((ms_abi)) *HOOKPROC64)(int32_t, uint64_t, int64_t);
    for (uint32_t i = 0U; i < U32_MAX_HOOKS; ++i) {
        if (g_Hooks[i].InUse && g_Hooks[i].IdHook == 3 && g_Hooks[i].Proc) {
            HOOKPROC64 fn = (HOOKPROC64)g_Hooks[i].Proc;
            (void)fn(0, remove_flag, (int64_t)(uintptr_t)lpMsg);
        }
    }
    g_InGetMsgHook = 0;
}

__attribute__((ms_abi))
void *SetWindowsHookExW(int32_t idHook, void *lpfn, void *hmod, uint32_t dwThreadId) {
    (void)hmod;
    if (!lpfn) {
        u32_set_last_error(U32_ERR_INVALID_PARAMETER);
        return NULL;
    }
    for (uint32_t i = 0U; i < U32_MAX_HOOKS; ++i) {
        if (!g_Hooks[i].InUse) {
            g_Hooks[i].InUse    = 1;
            g_Hooks[i].IdHook   = idHook;
            g_Hooks[i].Proc     = lpfn;
            g_Hooks[i].ThreadId = dwThreadId;
            u32_set_last_error(0U);
            return (void *)(uintptr_t)(U32_HOOK_HANDLE_BASE + i);
        }
    }
    u32_set_last_error(U32_ERR_NOT_ENOUGH_MEMORY);
    return NULL;
}

__attribute__((ms_abi))
int32_t UnhookWindowsHookEx(void *hhk) {
    uint64_t hv = (uint64_t)(uintptr_t)hhk;
    if (hv < U32_HOOK_HANDLE_BASE || hv >= U32_HOOK_HANDLE_BASE + U32_MAX_HOOKS) {
        u32_set_last_error(U32_ERR_INVALID_PARAMETER);
        return 0;
    }
    uint32_t idx = (uint32_t)(hv - U32_HOOK_HANDLE_BASE);
    if (!g_Hooks[idx].InUse) {
        u32_set_last_error(U32_ERR_INVALID_PARAMETER);
        return 0;
    }
    g_Hooks[idx].InUse = 0;
    g_Hooks[idx].Proc  = NULL;
    u32_set_last_error(0U);
    return 1;
}

__attribute__((ms_abi))
int64_t CallNextHookEx(void *hhk, int32_t nCode, uint64_t wParam, int64_t lParam) {
    (void)hhk; (void)nCode; (void)wParam; (void)lParam;
    return 0;
}
__attribute__((ms_abi)) char   *CharNextExA(uint16_t cp, const char *s, uint32_t flags) {
    (void)cp; (void)flags;
    if (!s) return NULL;
    return (char *)(*s ? (s + 1) : s);
}

/* =========================================================================
 * Milestone 54: Win32 Clipboard APIs (backed by kernel SSDT Table 2)
 * ========================================================================= */
#define U32_SYSCALL_CLIP_OPEN     0x2010U
#define U32_SYSCALL_CLIP_CLOSE    0x2011U
#define U32_SYSCALL_CLIP_EMPTY    0x2012U
#define U32_SYSCALL_CLIP_SET_DATA 0x2013U
#define U32_SYSCALL_CLIP_GET_DATA 0x2014U
#define U32_SYSCALL_CLIP_HAS_FMT  0x2015U
#define U32_SYSCALL_CLIP_ENUM_FMT 0x2016U

static uint8_t g_U32ClipAnsiBuf[65536];
static uint8_t g_U32ClipWideBuf[65536];
static uint8_t g_U32ClipOtherBuf[65536];

__attribute__((ms_abi))
int32_t OpenClipboard(void *hWndNewOwner) {
    int64_t rc = u32_syscall4(U32_SYSCALL_CLIP_OPEN, (uint64_t)(uintptr_t)hWndNewOwner, 0, 0, 0);
    if (rc < 0) { u32_set_last_error(5U); return 0; }
    u32_set_last_error(0U);
    return 1;
}

__attribute__((ms_abi))
int32_t CloseClipboard(void) {
    int64_t rc = u32_syscall4(U32_SYSCALL_CLIP_CLOSE, 0, 0, 0, 0);
    if (rc < 0) { u32_set_last_error(5U); return 0; }
    u32_set_last_error(0U);
    return 1;
}

__attribute__((ms_abi))
int32_t EmptyClipboard(void) {
    int64_t rc = u32_syscall4(U32_SYSCALL_CLIP_EMPTY, 0, 0, 0, 0);
    if (rc < 0) { u32_set_last_error(5U); return 0; }
    u32_set_last_error(0U);
    return 1;
}

__attribute__((ms_abi))
void *SetClipboardData(uint32_t uFormat, void *hMem) {
    if (!hMem || uFormat == 0U) {
        u32_set_last_error(U32_ERR_INVALID_PARAMETER);
        return NULL;
    }
    uint32_t len = 0U;
    if (uFormat == 1U) {
        const char *s = (const char *)hMem;
        while (len < 65535U && s[len] != '\0') len++;
        len++;
    } else if (uFormat == 13U) {
        const uint16_t *w = (const uint16_t *)hMem;
        uint32_t chars = 0U;
        while (chars < 32767U && w[chars] != 0U) chars++;
        len = (chars + 1U) * 2U;
    } else {
        len = 256U;
    }
    int64_t rc = u32_syscall4(U32_SYSCALL_CLIP_SET_DATA, (uint64_t)uFormat,
                              (uint64_t)(uintptr_t)hMem, (uint64_t)len, 0);
    if (rc < 0) {
        u32_set_last_error(U32_ERR_INVALID_PARAMETER);
        return NULL;
    }
    u32_set_last_error(0U);
    return hMem;
}

__attribute__((ms_abi))
void *GetClipboardData(uint32_t uFormat) {
    uint8_t *dst = (uFormat == 1U) ? g_U32ClipAnsiBuf :
                   (uFormat == 13U) ? g_U32ClipWideBuf : g_U32ClipOtherBuf;
    uint32_t out_len = 0U;
    int64_t rc = u32_syscall4(U32_SYSCALL_CLIP_GET_DATA, (uint64_t)uFormat,
                              (uint64_t)(uintptr_t)dst, 65536ULL, (uint64_t)(uintptr_t)&out_len);
    if (rc < 0 || out_len == 0U) {
        u32_set_last_error(1168U);
        return NULL;
    }
    u32_set_last_error(0U);
    return (void *)dst;
}

__attribute__((ms_abi))
int32_t IsClipboardFormatAvailable(uint32_t uFormat) {
    int64_t rc = u32_syscall4(U32_SYSCALL_CLIP_HAS_FMT, (uint64_t)uFormat, 0, 0, 0);
    return (rc >= 0) ? 1 : 0;
}

__attribute__((ms_abi))
uint32_t EnumClipboardFormats(uint32_t format) {
    uint32_t next_fmt = 0U;
    int64_t rc = u32_syscall4(U32_SYSCALL_CLIP_ENUM_FMT, (uint64_t)format,
                              (uint64_t)(uintptr_t)&next_fmt, 0, 0);
    return (rc >= 0) ? next_fmt : 0U;
}

__attribute__((ms_abi))
int32_t CountClipboardFormats(void) {
    uint32_t cnt = 0U;
    int64_t rc = u32_syscall4(U32_SYSCALL_CLIP_ENUM_FMT, 0, 0, (uint64_t)(uintptr_t)&cnt, 0);
    return (rc >= 0) ? (int32_t)cnt : 0;
}


/* ============================================================================
 * Milestone 67 (v0.5.3): Shell Contracts & Per-Thread Input Queue Exports
 * ============================================================================ */

__attribute__((ms_abi))
int32_t SystemParametersInfoA(uint32_t uiAction, uint32_t uiParam, void *pvParam, uint32_t fWinIni) {
    return SystemParametersInfoW(uiAction, uiParam, pvParam, fWinIni);
}

__attribute__((ms_abi))
int32_t RegisterShellHookWindow(void *hwnd) {
    int32_t st = u32_syscall4(U32_M67_SYSCALL_SHELL_HOOK, (uint64_t)(uintptr_t)hwnd, 1ULL, 0ULL, 0ULL);
    return (st >= 0) ? 1 : 0;
}

__attribute__((ms_abi))
int64_t SendMessageTimeoutA(void *hwnd, uint32_t Msg, uint64_t wParam, int64_t lParam,
                            uint32_t fuFlags, uint32_t uTimeout, uint64_t *lpdwResult) {
    (void)fuFlags;
    typedef struct {
        uint64_t Hwnd; uint32_t Message; uint32_t TimeoutMs;
        uint64_t WParam; uint64_t LParam; uint64_t OutResult;
    } U32_M67_SMT;
    U32_M67_SMT req;
    req.Hwnd = (uint64_t)(uintptr_t)hwnd;
    req.Message = Msg; req.TimeoutMs = uTimeout;
    req.WParam = wParam; req.LParam = (uint64_t)lParam; req.OutResult = 0ULL;
    int32_t st = u32_syscall4(U32_M67_SYSCALL_SEND_TIMEOUT, (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
    if (lpdwResult) *lpdwResult = req.OutResult;
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
int64_t SendMessageTimeoutW(void *hwnd, uint32_t Msg, uint64_t wParam, int64_t lParam,
                            uint32_t fuFlags, uint32_t uTimeout, uint64_t *lpdwResult) {
    return SendMessageTimeoutA(hwnd, Msg, wParam, lParam, fuFlags, uTimeout, lpdwResult);
}

__attribute__((ms_abi))
uint32_t MsgWaitForMultipleObjects(uint32_t nCount, const void *const *pHandles,
                                   int32_t fWaitAll, uint32_t dwMilliseconds, uint32_t dwWakeMask) {
    (void)fWaitAll; (void)dwMilliseconds;
    if (dwWakeMask != 0U) {
        typedef struct { uint64_t Hwnd; uint32_t Message; uint32_t Pad; uint64_t WParam; uint64_t LParam; } U32_M67_MSG;
        U32_M67_MSG m;
        uint64_t tid = 0ULL;
        __asm__ __volatile__ ("movq %%gs:0x48, %0" : "=r"(tid));
        if (u32_syscall4(U32_M67_SYSCALL_THREAD_MSG, tid ? tid : 1ULL, (uint64_t)(uintptr_t)&m, 1ULL, 0ULL) == 0) {
            return nCount; /* WAIT_OBJECT_0 + nCount => message available! */
        }
    }
    if (nCount > 0U && pHandles && pHandles[0]) {
        return 0U; /* WAIT_OBJECT_0 */
    }
    return 0x00000102U; /* WAIT_TIMEOUT */
}

__attribute__((ms_abi))
int32_t GetWindowTextA(void *hwnd, char *lpString, int32_t nMaxCount) {
    if (!lpString || nMaxCount <= 0) return 0;
    uint16_t wbuf[128];
    int32_t cap = (nMaxCount < 128) ? nMaxCount : 128;
    int32_t n = GetWindowTextW(hwnd, wbuf, cap);
    for (int32_t i = 0; i < n; ++i) lpString[i] = (char)(wbuf[i] & 0x7FU);
    lpString[n] = '\0';
    return n;
}

__attribute__((ms_abi))
int32_t PostThreadMessageA(uint32_t idThread, uint32_t Msg, uint64_t wParam, int64_t lParam) {
    typedef struct { uint64_t Hwnd; uint32_t Message; uint32_t Pad; uint64_t WParam; uint64_t LParam; } U32_M67_MSG;
    U32_M67_MSG m = { 0ULL, Msg, 0U, wParam, (uint64_t)lParam };
    int32_t st = u32_syscall4(U32_M67_SYSCALL_THREAD_MSG, (uint64_t)idThread, (uint64_t)(uintptr_t)&m, 0ULL, 0ULL);
    return (st >= 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t BroadcastSystemMessageA(uint32_t flags, uint32_t *lpInfo, uint32_t Msg, uint64_t wParam, int64_t lParam) {
    (void)flags; (void)lpInfo; (void)Msg; (void)wParam; (void)lParam;
    return 1;
}
