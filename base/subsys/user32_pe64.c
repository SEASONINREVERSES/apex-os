/*
 * Apex OS — Clean-Room Ring 3 PE32+ USER32.DLL (Milestones 20/23)
 *
 * Implements a strictly Ring 3 Win64 message pump and WndProc dispatch
 * (RegisterClassW/ExW, CreateWindowExW, GetMessageW, PeekMessageW,
 * TranslateMessage, DispatchMessageW, DefWindowProcW, BeginPaint/EndPaint,
 * FillRect, InvalidateRect, DestroyWindow, PostQuitMessage) without
 * KeUserModeCallback kernel-to-user re-entrancy.
 */
#include <stdint.h>
#include <stddef.h>

#define U32_SYSCALL_CREATE_WND_EX     0x1006ULL
#define U32_SYSCALL_DESTROY_WND       0x1007ULL
#define U32_SYSCALL_GET_CLIENT_RECT   0x1008ULL
#define U32_SYSCALL_POST_MSG          0x1009ULL
#define U32_SYSCALL_PEEK_MSG          0x100AULL
#define U32_SYSCALL_INVALIDATE_RECT   0x100BULL
#define U32_SYSCALL_SHOW_WND          0x100CULL
#define U32_SYSCALL_BEGIN_PAINT       0x100DULL
#define U32_SYSCALL_END_PAINT         0x100EULL
#define U32_SYSCALL_GDI_FILL_RECT     0x1011ULL
#define U32_SYSCALL_WAIT_EVENT        0x1014ULL
#define U32_SYSCALL_QUERY_STATS       0x1015ULL
#define U32_SYSCALL_FOCUS_OP          0x1016ULL

#define U32_FOCUS_OP_GET_FOCUS        0ULL
#define U32_FOCUS_OP_SET_FOCUS        1ULL
#define U32_FOCUS_OP_WND_FROM_POINT   2ULL

#define U32_STATUS_PENDING            ((int32_t)0x00000103L)

#define U32_WM_CREATE                 0x0001U
#define U32_WM_DESTROY                0x0002U
#define U32_WM_PAINT                  0x000FU
#define U32_WM_CLOSE                  0x0010U
#define U32_WM_QUIT                   0x0012U
#define U32_WM_KEYDOWN                0x0100U
#define U32_WM_CHAR                   0x0102U

#define U32_PM_REMOVE                 0x0001U
#define U32_CW_USEDEFAULT             ((int32_t)0x80000000U)
#define U32_GWLP_USERDATA             (-21)

#define U32_MAX_CLASSES               16U
#define U32_MAX_WNDS                  16U
#define U32_MAX_CLASS_NAME            64U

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
    uint16_t  Atom;
    uint32_t  Style;
    WNDPROC64 WndProc;
    void     *Instance;
    void     *BgBrush;
    uint16_t  Name[U32_MAX_CLASS_NAME];
} U32_CLASS_SLOT;

typedef struct _U32_WND_SLOT {
    uint8_t   InUse;
    uint64_t  Hwnd;
    WNDPROC64 WndProc;
    void     *BgBrush;
    int64_t   UserData;
} U32_WND_SLOT;

static U32_CLASS_SLOT g_Classes[U32_MAX_CLASSES];
static U32_WND_SLOT   g_LocalWnds[U32_MAX_WNDS];
static int32_t        g_QuitPosted;
static int32_t        g_QuitCode;
static uint16_t       g_NextAtom;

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

static U32_WND_SLOT *u32_find_wnd(void *hwnd) {
    uint64_t h = (uint64_t)(uintptr_t)hwnd;
    if (h == 0ULL) return NULL;
    for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
        if (g_LocalWnds[i].InUse && g_LocalWnds[i].Hwnd == h) return &g_LocalWnds[i];
    }
    return NULL;
}

__attribute__((section(".text.entry"), ms_abi))
int32_t DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst; (void)reserved;
    if (reason == 1U) { /* DLL_PROCESS_ATTACH */
        for (uint32_t i = 0; i < U32_MAX_CLASSES; ++i) g_Classes[i].InUse = 0;
        for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) g_LocalWnds[i].InUse = 0;
        g_QuitPosted = 0;
        g_QuitCode   = 0;
        g_NextAtom   = 0xC001U;
    }
    return 1;
}

static uint16_t u32_register_common(uint32_t style, WNDPROC64 wp, void *hinst, void *hbr, const uint16_t *name) {
    if (!wp || !name || (uintptr_t)name <= 0xFFFFU || name[0] == 0) {
        u32_set_last_error(87U); /* ERROR_INVALID_PARAMETER */
        return 0U;
    }
    if (u32_find_class(name) != NULL) {
        u32_set_last_error(1410U); /* ERROR_CLASS_ALREADY_EXISTS */
        return 0U;
    }
    uint32_t slot = U32_MAX_CLASSES;
    for (uint32_t i = 0; i < U32_MAX_CLASSES; ++i) {
        if (!g_Classes[i].InUse) { slot = i; break; }
    }
    if (slot == U32_MAX_CLASSES) {
        u32_set_last_error(8U); /* ERROR_NOT_ENOUGH_MEMORY */
        return 0U;
    }
    if (g_NextAtom < 0xC001U) g_NextAtom = 0xC001U;
    uint16_t atom = g_NextAtom++;
    g_Classes[slot].InUse    = 1;
    g_Classes[slot].Atom     = atom;
    g_Classes[slot].Style    = style;
    g_Classes[slot].WndProc  = wp;
    g_Classes[slot].Instance = hinst;
    g_Classes[slot].BgBrush  = hbr;
    size_t i = 0;
    while (name[i] && i + 1U < U32_MAX_CLASS_NAME) {
        g_Classes[slot].Name[i] = name[i];
        i++;
    }
    g_Classes[slot].Name[i] = 0;
    u32_set_last_error(0U);
    return atom;
}

__attribute__((ms_abi))
uint16_t RegisterClassW(const WNDCLASSW64 *wc) {
    if (!wc) { u32_set_last_error(87U); return 0U; }
    return u32_register_common(wc->style, wc->lpfnWndProc, wc->hInstance, wc->hbrBackground, wc->lpszClassName);
}

__attribute__((ms_abi))
uint16_t RegisterClassExW(const WNDCLASSEXW64 *wcx) {
    if (!wcx || wcx->cbSize != sizeof(WNDCLASSEXW64)) {
        u32_set_last_error(87U);
        return 0U;
    }
    return u32_register_common(wcx->style, wcx->lpfnWndProc, wcx->hInstance, wcx->hbrBackground, wcx->lpszClassName);
}

__attribute__((ms_abi))
int32_t UnregisterClassW(const uint16_t *lpClassName, void *hInstance) {
    (void)hInstance;
    U32_CLASS_SLOT *cs = u32_find_class(lpClassName);
    if (!cs) {
        u32_set_last_error(1411U); /* ERROR_CLASS_DOES_NOT_EXIST */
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
    U32_CLASS_SLOT *cls = u32_find_class(lpClassName);
    if (!cls) {
        u32_set_last_error(1407U); /* ERROR_CANNOT_FIND_WND_CLASS */
        return NULL;
    }
    uint32_t wslot = U32_MAX_WNDS;
    for (uint32_t i = 0; i < U32_MAX_WNDS; ++i) {
        if (!g_LocalWnds[i].InUse) { wslot = i; break; }
    }
    if (wslot == U32_MAX_WNDS) {
        u32_set_last_error(8U);
        return NULL;
    }

    int32_t rx = (x == U32_CW_USEDEFAULT) ? 100 : x;
    int32_t ry = (y == U32_CW_USEDEFAULT) ? 80  : y;
    int32_t rw = (nWidth  == U32_CW_USEDEFAULT) ? 520 : nWidth;
    int32_t rh = (nHeight == U32_CW_USEDEFAULT) ? 340 : nHeight;

    char title_ascii[48];
    u32_wstr_to_ascii(lpWindowName, title_ascii, sizeof(title_ascii));

    U32_CREATE_WND_REQ req;
    req.TitleAsciiPtr = (uint64_t)(uintptr_t)title_ascii;
    req.X       = rx;
    req.Y       = ry;
    req.W       = rw;
    req.H       = rh;
    req.Style   = dwStyle;
    req.ExStyle = dwExStyle;

    uint64_t hw64 = 0ULL;
    int32_t st = u32_syscall4(U32_SYSCALL_CREATE_WND_EX,
                              (uint64_t)(uintptr_t)&req,
                              (uint64_t)(uintptr_t)&hw64, 0ULL, 0ULL);
    if (st < 0 || hw64 == 0ULL) {
        u32_set_last_error(8U);
        return NULL;
    }

    g_LocalWnds[wslot].InUse    = 1;
    g_LocalWnds[wslot].Hwnd     = hw64;
    g_LocalWnds[wslot].WndProc  = cls->WndProc;
    g_LocalWnds[wslot].BgBrush  = cls->BgBrush;
    g_LocalWnds[wslot].UserData = 0;

    void *hwnd = (void *)(uintptr_t)hw64;

    /* Synchronous Ring 3 WM_CREATE dispatch (no KeUserModeCallback) */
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

    int64_t cr = cls->WndProc(hwnd, U32_WM_CREATE, 0ULL, (int64_t)(uintptr_t)&cs);
    if (cr == -1) {
        g_LocalWnds[wslot].InUse = 0;
        (void)u32_syscall4(U32_SYSCALL_DESTROY_WND, hw64, 0ULL, 0ULL, 0ULL);
        u32_set_last_error(0U);
        return NULL;
    }
    u32_set_last_error(0U);
    return hwnd;
}

__attribute__((ms_abi))
int32_t DestroyWindow(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) {
        u32_set_last_error(1400U); /* ERROR_INVALID_WINDOW_HANDLE */
        return 0;
    }
    WNDPROC64 wp = ws->WndProc;
    uint64_t h64 = ws->Hwnd;
    /* Invoke WM_DESTROY directly in Ring 3 before freeing slot */
    if (wp) {
        (void)wp(hwnd, U32_WM_DESTROY, 0ULL, 0);
    }
    ws->InUse = 0;
    int32_t st = u32_syscall4(U32_SYSCALL_DESTROY_WND, h64, 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        u32_set_last_error(1400U);
        return 0;
    }
    u32_set_last_error(0U);
    return 1;
}

__attribute__((ms_abi))
int32_t ShowWindow(void *hwnd, int32_t nCmdShow) {
    if (!u32_find_wnd(hwnd)) { u32_set_last_error(1400U); return 0; }
    uint64_t vis = (nCmdShow == 0) ? 0ULL : 1ULL;
    (void)u32_syscall4(U32_SYSCALL_SHOW_WND, (uint64_t)(uintptr_t)hwnd, vis, 0ULL, 0ULL);
    return 1;
}

__attribute__((ms_abi))
int32_t UpdateWindow(void *hwnd) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(1400U); return 0; }
    U32_KERN_MSG km;
    int32_t st = u32_syscall4(U32_SYSCALL_PEEK_MSG, (uint64_t)(uintptr_t)&km,
                              (uint64_t)(uintptr_t)hwnd, 0ULL, 0ULL);
    if (st == 0 && km.Message == U32_WM_PAINT && ws->WndProc) {
        (void)ws->WndProc(hwnd, U32_WM_PAINT, 0ULL, 0);
    }
    return 1;
}

__attribute__((ms_abi))
int32_t PeekMessageW(MSG64 *lpMsg, void *hWnd, uint32_t wMsgFilterMin, uint32_t wMsgFilterMax, uint32_t wRemoveMsg) {
    (void)wMsgFilterMin; (void)wMsgFilterMax;
    if (!lpMsg) { u32_set_last_error(87U); return 0; }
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
    U32_KERN_MSG km;
    int32_t st = u32_syscall4(U32_SYSCALL_PEEK_MSG, (uint64_t)(uintptr_t)&km,
                              (uint64_t)(uintptr_t)hWnd,
                              (uint64_t)(wRemoveMsg & U32_PM_REMOVE), 0ULL);
    if (st != 0) return 0;
    lpMsg->hwnd    = (void *)(uintptr_t)km.Hwnd;
    lpMsg->message = km.Message;
    lpMsg->_pad0   = 0U;
    lpMsg->wParam  = km.WParam;
    lpMsg->lParam  = (int64_t)km.LParam;
    lpMsg->time    = km.Time;
    lpMsg->pt.x    = km.PtX;
    lpMsg->pt.y    = km.PtY;
    lpMsg->_pad1   = 0U;
    return 1;
}

__attribute__((ms_abi))
int32_t GetMessageW(MSG64 *lpMsg, void *hWnd, uint32_t wMsgFilterMin, uint32_t wMsgFilterMax) {
    if (!lpMsg) { u32_set_last_error(87U); return -1; }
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
    }
    if (ch != 0ULL) {
        (void)u32_syscall4(U32_SYSCALL_POST_MSG,
                           (uint64_t)(uintptr_t)lpMsg->hwnd,
                           (uint64_t)U32_WM_CHAR, ch, (uint64_t)lpMsg->lParam);
        return 1;
    }
    return 0;
}

__attribute__((ms_abi))
int64_t DispatchMessageW(const MSG64 *lpMsg) {
    if (!lpMsg || !lpMsg->hwnd) return 0;
    U32_WND_SLOT *ws = u32_find_wnd(lpMsg->hwnd);
    if (!ws || !ws->WndProc) return 0;
    /* Pure Ring 3 dispatch — no KeUserModeCallback */
    return ws->WndProc(lpMsg->hwnd, lpMsg->message, lpMsg->wParam, lpMsg->lParam);
}

__attribute__((ms_abi))
int64_t DefWindowProcW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    (void)wp; (void)lp;
    if (msg == U32_WM_CLOSE) {
        (void)DestroyWindow(hwnd);
        return 0;
    }
    return 0;
}

__attribute__((ms_abi))
int32_t PostMessageW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    int32_t st = u32_syscall4(U32_SYSCALL_POST_MSG, (uint64_t)(uintptr_t)hwnd,
                              (uint64_t)msg, wp, (uint64_t)lp);
    if (st != 0) {
        u32_set_last_error(1400U);
        return 0;
    }
    return 1;
}

__attribute__((ms_abi))
int64_t SendMessageW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws || !ws->WndProc) return 0;
    return ws->WndProc(hwnd, msg, wp, lp);
}

__attribute__((ms_abi))
void PostQuitMessage(int32_t nExitCode) {
    g_QuitPosted = 1;
    g_QuitCode   = nExitCode;
}

__attribute__((ms_abi))
void *BeginPaint(void *hwnd, PAINTSTRUCT64 *lpPaint) {
    if (!lpPaint) { u32_set_last_error(87U); return NULL; }
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) { u32_set_last_error(1400U); return NULL; }
    uint8_t *raw = (uint8_t *)lpPaint;
    for (size_t i = 0; i < sizeof(*lpPaint); ++i) raw[i] = 0;
    uint64_t flags = 1ULL; /* is_paint_dc */
    uint64_t bg = (uint64_t)(uintptr_t)ws->BgBrush;
    if (bg >= 0x6000ULL) flags |= 2ULL; /* erase with valid brush handle */
    uint64_t out_pkg[3] = { 0ULL, 0ULL, 0ULL };
    int32_t st = u32_syscall4(U32_SYSCALL_BEGIN_PAINT, (uint64_t)(uintptr_t)hwnd,
                              flags, bg, (uint64_t)(uintptr_t)out_pkg);
    if (st < 0 || out_pkg[0] == 0ULL) return NULL;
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
    (void)hwnd;
    if (!lpPaint || !lpPaint->hdc) return 0;
    int32_t st = u32_syscall4(U32_SYSCALL_END_PAINT, (uint64_t)(uintptr_t)lpPaint->hdc, 0ULL, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t InvalidateRect(void *hwnd, const RECT64 *lpRect, int32_t bErase) {
    (void)lpRect;
    if (!u32_find_wnd(hwnd)) { u32_set_last_error(1400U); return 0; }
    int32_t st = u32_syscall4(U32_SYSCALL_INVALIDATE_RECT, (uint64_t)(uintptr_t)hwnd,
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
    int32_t st = u32_syscall4(U32_SYSCALL_GET_CLIENT_RECT,
                              (uint64_t)(uintptr_t)hwnd,
                              (uint64_t)(uintptr_t)lpRect, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
void *GetDC(void *hwnd) {
    if (!u32_find_wnd(hwnd)) return NULL;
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
    if (!ws) return 0;
    if (nIndex == U32_GWLP_USERDATA) return ws->UserData;
    return 0;
}

__attribute__((ms_abi))
int64_t SetWindowLongPtrW(void *hwnd, int32_t nIndex, int64_t dwNewLong) {
    U32_WND_SLOT *ws = u32_find_wnd(hwnd);
    if (!ws) return 0;
    if (nIndex == U32_GWLP_USERDATA) {
        int64_t prev = ws->UserData;
        ws->UserData = dwNewLong;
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
    if (st != 0) return NULL;
    return (void *)(uintptr_t)out_hw;
}

__attribute__((ms_abi))
void *GetActiveWindow(void) {
    return GetFocus();
}

__attribute__((ms_abi))
void *SetFocus(void *hwnd) {
    if (hwnd != NULL && !u32_find_wnd(hwnd)) {
        u32_set_last_error(1400U);
        return NULL;
    }
    uint64_t prev_hw = 0ULL;
    int32_t st = u32_syscall4(U32_SYSCALL_FOCUS_OP, U32_FOCUS_OP_SET_FOCUS,
                              (uint64_t)(uintptr_t)hwnd,
                              (uint64_t)(uintptr_t)&prev_hw, 0ULL);
    if (st != 0) {
        u32_set_last_error(1400U);
        return NULL;
    }
    return (void *)(uintptr_t)prev_hw;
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
