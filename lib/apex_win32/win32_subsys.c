#include "apex_win32_subsys.h"

#ifdef APEX_HOST_BUILD
#include <stdlib.h>
static void *subsys_alloc(SIZE_T sz) { return calloc(1, sz); }
static void  subsys_free(void *p)    { free(p); }
#else
#include "apex_ke.h"
#include "apex_win32k.h"
#define W32_POOL_TAG 0x32335741U /* 'AW32' */
static void *subsys_alloc(SIZE_T sz) {
    void *p = ExAllocatePoolWithTag(sz, W32_POOL_TAG);
    if (p) {
        uint8_t *b = (uint8_t *)p;
        for (SIZE_T i = 0; i < sz; ++i) b[i] = 0;
    }
    return p;
}
static void subsys_free(void *p) {
    if (p) ExFreePoolWithTag(p, W32_POOL_TAG);
}
#endif

typedef struct _U32_CLASS {
    BOOLEAN      InUse;
    APEX_ATOM    Atom;
    APEX_WNDPROC WndProc;
    ULONG        Style;
    uint16_t     Name[64];
} U32_CLASS;

typedef struct _U32_WINDOW {
    BOOLEAN      InUse;
    APEX_HWND    Hwnd;
    APEX_HWND    KernelHwnd;
    APEX_WNDPROC WndProc;
    LONG         X, Y, W, H;
    ULONG        Style;
    APEX_HDC     WindowDc;
    uint16_t     Title[64];
} U32_WINDOW;

typedef struct _GDI_DIB {
    BOOLEAN      InUse;
    APEX_HGDIOBJ Handle;
    LONG         Width;
    LONG         Height;     /* Always positive stored height */
    BOOLEAN      TopDown;
    uint32_t    *Pixels;
} GDI_DIB;

typedef struct _GDI_DC {
    BOOLEAN      InUse;
    APEX_HDC     Handle;
    APEX_HWND    BoundHwnd;
    APEX_HGDIOBJ SelectedDib;
    APEX_HGDIOBJ SelectedBrush;
    APEX_HGDIOBJ SelectedFont;
    ULONG        BkMode;
    uint32_t     TextColor;
} GDI_DC;

static U32_CLASS  g_Classes[APEX_U32_MAX_CLASSES];
static U32_WINDOW g_Windows[APEX_U32_MAX_WINDOWS];
static APEX_MSGW  g_MsgQueue[APEX_U32_MSG_QUEUE_CAP];
static ULONG      g_MsgHead = 0;
static ULONG      g_MsgTail = 0;
static ULONG      g_MsgCount = 0;
static APEX_ATOM  g_NextAtom = 0xC001U;
static APEX_HWND  g_NextHwnd = 0x00010001U;

#define APEX_GDI_MAX_BRUSHES 32U
#define APEX_GDI_MAX_FONTS   32U

typedef struct _GDI_BRUSH {
    BOOLEAN      InUse;
    APEX_HGDIOBJ Handle;
    uint32_t     ColorRef;
} GDI_BRUSH;

typedef struct _GDI_FONT {
    BOOLEAN      InUse;
    APEX_HGDIOBJ Handle;
    LONG         Height;
    LONG         Weight;
} GDI_FONT;

static GDI_DC       g_Dcs[APEX_GDI_MAX_DCS];
static GDI_DIB      g_Dibs[APEX_GDI_MAX_DIBS];
static GDI_BRUSH    g_Brushes[APEX_GDI_MAX_BRUSHES];
static GDI_FONT     g_Fonts[APEX_GDI_MAX_FONTS];
static APEX_HDC     g_NextDc    = 0x00020001U;
static APEX_HGDIOBJ g_NextDib   = 0x00030001U;
static APEX_HGDIOBJ g_NextBrush = 0x00060001U;
static APEX_HGDIOBJ g_NextFont  = 0x00070001U;

void Win32SubsysInitialize(void) {
    for (ULONG i = 0; i < APEX_U32_MAX_CLASSES; ++i) g_Classes[i].InUse = FALSE;
    for (ULONG i = 0; i < APEX_U32_MAX_WINDOWS; ++i) g_Windows[i].InUse = FALSE;
    for (ULONG i = 0; i < APEX_GDI_MAX_DCS; ++i)     g_Dcs[i].InUse     = FALSE;
    for (ULONG i = 0; i < APEX_GDI_MAX_DIBS; ++i) {
        g_Dibs[i].InUse  = FALSE;
        g_Dibs[i].Pixels = NULL;
    }
    for (ULONG i = 0; i < APEX_GDI_MAX_BRUSHES; ++i) g_Brushes[i].InUse = FALSE;
    for (ULONG i = 0; i < APEX_GDI_MAX_FONTS; ++i)   g_Fonts[i].InUse   = FALSE;
    g_MsgHead   = 0;
    g_MsgTail   = 0;
    g_MsgCount  = 0;
    g_NextAtom  = 0xC001U;
    g_NextHwnd  = 0x00010001U;
    g_NextDc    = 0x00020001U;
    g_NextDib   = 0x00030001U;
    g_NextBrush = 0x00060001U;
    g_NextFont  = 0x00070001U;
}

static U32_CLASS *find_class_w(const uint16_t *name) {
    if (!name) return NULL;
    for (ULONG i = 0; i < APEX_U32_MAX_CLASSES; ++i) {
        if (g_Classes[i].InUse && K32CompareStringOrdinalW(g_Classes[i].Name, name, TRUE) == 0) {
            return &g_Classes[i];
        }
    }
    return NULL;
}

static U32_WINDOW *find_window(APEX_HWND hwnd) {
    if (!hwnd) return NULL;
    for (ULONG i = 0; i < APEX_U32_MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Hwnd == hwnd) {
            return &g_Windows[i];
        }
    }
    return NULL;
}

static GDI_DC *find_dc(APEX_HDC hdc) {
    if (!hdc) return NULL;
    for (ULONG i = 0; i < APEX_GDI_MAX_DCS; ++i) {
        if (g_Dcs[i].InUse && g_Dcs[i].Handle == hdc) {
            return &g_Dcs[i];
        }
    }
    return NULL;
}

static GDI_DIB *find_dib(APEX_HGDIOBJ h) {
    if (!h) return NULL;
    for (ULONG i = 0; i < APEX_GDI_MAX_DIBS; ++i) {
        if (g_Dibs[i].InUse && g_Dibs[i].Handle == h) {
            return &g_Dibs[i];
        }
    }
    return NULL;
}

static GDI_BRUSH *find_brush(APEX_HGDIOBJ h) {
    if (!h) return NULL;
    for (ULONG i = 0; i < APEX_GDI_MAX_BRUSHES; ++i) {
        if (g_Brushes[i].InUse && g_Brushes[i].Handle == h) {
            return &g_Brushes[i];
        }
    }
    return NULL;
}

static GDI_FONT *find_font(APEX_HGDIOBJ h) {
    if (!h) return NULL;
    for (ULONG i = 0; i < APEX_GDI_MAX_FONTS; ++i) {
        if (g_Fonts[i].InUse && g_Fonts[i].Handle == h) {
            return &g_Fonts[i];
        }
    }
    return NULL;
}

/* =========================================================================
 * USER32 Window Class & Window Management
 * ========================================================================= */
APEX_ATOM U32RegisterClassExW(const APEX_WNDCLASSEXW *wc) {
    if (!wc || !wc->LpszClassName || !wc->LpfnWndProc) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }
    U32_CLASS *existing = find_class_w(wc->LpszClassName);
    if (existing) {
        existing->WndProc = wc->LpfnWndProc;
        existing->Style   = wc->Style;
        K32SetLastError(APEX_ERROR_SUCCESS);
        return existing->Atom;
    }
    for (ULONG i = 0; i < APEX_U32_MAX_CLASSES; ++i) {
        if (!g_Classes[i].InUse) {
            g_Classes[i].InUse   = TRUE;
            g_Classes[i].Atom    = g_NextAtom++;
            g_Classes[i].WndProc = wc->LpfnWndProc;
            g_Classes[i].Style   = wc->Style;
            K32lstrcpynW(g_Classes[i].Name, wc->LpszClassName, 64U);
            K32SetLastError(APEX_ERROR_SUCCESS);
            return g_Classes[i].Atom;
        }
    }
    K32SetLastError(APEX_ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

APEX_HWND U32CreateWindowExW(ULONG ex_style,
                             const uint16_t *class_name,
                             const uint16_t *window_title,
                             ULONG style,
                             LONG x, LONG y, LONG w, LONG h,
                             APEX_HWND parent,
                             uintptr_t instance,
                             void *create_param) {
    UNUSED(ex_style);
    UNUSED(parent);
    UNUSED(instance);

    U32_CLASS *cls = find_class_w(class_name);
    if (!cls) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }

    for (ULONG i = 0; i < APEX_U32_MAX_WINDOWS; ++i) {
        if (!g_Windows[i].InUse) {
            U32_WINDOW *win = &g_Windows[i];
            win->InUse      = TRUE;
            win->Hwnd       = g_NextHwnd++;
            win->KernelHwnd = 0;
            win->WndProc    = cls->WndProc;
            win->X          = x;
            win->Y          = y;
            win->W          = (w > 0) ? w : 320;
            win->H          = (h > 0) ? h : 240;
            win->Style      = style;
            win->WindowDc   = 0;
            K32lstrcpynW(win->Title, window_title, 64U);

#ifndef APEX_HOST_BUILD
            char title_utf8[96];
            if (window_title && window_title[0]) {
                K32WideCharToMultiByte(APEX_CP_UTF8, 0, window_title, -1,
                                       title_utf8, (int32_t)sizeof(title_utf8), NULL, NULL);
            } else {
                title_utf8[0] = '\0';
            }
            win->KernelHwnd = Win32kCreateWindow(title_utf8, win->X, win->Y, win->W, win->H, style);
#endif
            /* Synchronous WM_CREATE per Win32 contract */
            win->WndProc(win->Hwnd, APEX_WM_CREATE, 0, (intptr_t)create_param);
            K32SetLastError(APEX_ERROR_SUCCESS);
            return win->Hwnd;
        }
    }

    K32SetLastError(APEX_ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

BOOLEAN U32DestroyWindow(APEX_HWND hwnd) {
    U32_WINDOW *win = find_window(hwnd);
    if (!win) {
        K32SetLastError(APEX_ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (win->WndProc) {
        win->WndProc(win->Hwnd, APEX_WM_DESTROY, 0, 0);
    }
#ifndef APEX_HOST_BUILD
    if (win->KernelHwnd) {
        Win32kDestroyWindow(win->KernelHwnd);
    }
#endif
    if (win->WindowDc) {
        GdiDeleteDC(win->WindowDc);
    }
    win->InUse = FALSE;
    K32SetLastError(APEX_ERROR_SUCCESS);
    return TRUE;
}

BOOLEAN U32GetClientRect(APEX_HWND hwnd, APEX_RECT *out_rect) {
    U32_WINDOW *win = find_window(hwnd);
    if (!win || !out_rect) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    out_rect->left   = 0;
    out_rect->top    = 0;
    out_rect->right  = win->W;
    out_rect->bottom = win->H;
    return TRUE;
}

BOOLEAN U32PostMessageW(APEX_HWND hwnd, ULONG msg, uintptr_t wparam, intptr_t lparam) {
    if (g_MsgCount >= APEX_U32_MSG_QUEUE_CAP) {
        K32SetLastError(APEX_ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    APEX_MSGW *slot = &g_MsgQueue[g_MsgTail];
    slot->hwnd    = hwnd;
    slot->message = msg;
    slot->wParam  = wparam;
    slot->lParam  = lparam;
    slot->time    = 0;
    slot->ptX     = 0;
    slot->ptY     = 0;
    g_MsgTail = (g_MsgTail + 1U) % APEX_U32_MSG_QUEUE_CAP;
    g_MsgCount++;
    return TRUE;
}

APEX_LRESULT U32SendMessageW(APEX_HWND hwnd, ULONG msg, uintptr_t wparam, intptr_t lparam) {
    U32_WINDOW *win = find_window(hwnd);
    if (!win || !win->WndProc) {
        K32SetLastError(APEX_ERROR_INVALID_HANDLE);
        return 0;
    }
    return win->WndProc(hwnd, msg, wparam, lparam);
}

BOOLEAN U32PeekMessageW(APEX_MSGW *out_msg, APEX_HWND filter_hwnd, ULONG flags) {
    if (!out_msg || g_MsgCount == 0) return FALSE;

    /* Find first matching entry (FIFO) */
    for (ULONG offset = 0; offset < g_MsgCount; ++offset) {
        ULONG idx = (g_MsgHead + offset) % APEX_U32_MSG_QUEUE_CAP;
        if (filter_hwnd == 0 || g_MsgQueue[idx].hwnd == filter_hwnd) {
            *out_msg = g_MsgQueue[idx];
            if ((flags & APEX_PM_REMOVE) != 0U) {
                /* Shift preceding items forward by 1 if offset > 0 */
                for (ULONG k = offset; k > 0; --k) {
                    ULONG dst = (g_MsgHead + k) % APEX_U32_MSG_QUEUE_CAP;
                    ULONG src = (g_MsgHead + k - 1U) % APEX_U32_MSG_QUEUE_CAP;
                    g_MsgQueue[dst] = g_MsgQueue[src];
                }
                g_MsgHead = (g_MsgHead + 1U) % APEX_U32_MSG_QUEUE_CAP;
                g_MsgCount--;
            }
            return TRUE;
        }
    }
    return FALSE;
}

APEX_LRESULT U32DispatchMessageW(const APEX_MSGW *msg) {
    if (!msg) return 0;
    U32_WINDOW *win = find_window(msg->hwnd);
    if (!win || !win->WndProc) return 0;
    return win->WndProc(msg->hwnd, msg->message, msg->wParam, msg->lParam);
}

APEX_LRESULT U32DefWindowProcW(APEX_HWND hwnd, ULONG msg, uintptr_t wparam, intptr_t lparam) {
    UNUSED(wparam);
    UNUSED(lparam);
    if (msg == APEX_WM_CLOSE) {
        U32DestroyWindow(hwnd);
        return 0;
    }
    return 0;
}

void U32PostQuitMessage(int32_t exit_code) {
    U32PostMessageW(0, APEX_WM_QUIT, (uintptr_t)(intptr_t)exit_code, 0);
}

APEX_HDC U32GetDC(APEX_HWND hwnd) {
    U32_WINDOW *win = find_window(hwnd);
    if (!win) {
        K32SetLastError(APEX_ERROR_INVALID_HANDLE);
        return 0;
    }
    if (win->WindowDc) return win->WindowDc;
    APEX_HDC dc = GdiCreateCompatibleDC(0);
    GDI_DC *d = find_dc(dc);
    if (d) {
        d->BoundHwnd = hwnd;
        win->WindowDc = dc;
    }
    return dc;
}

BOOLEAN U32ReleaseDC(APEX_HWND hwnd, APEX_HDC hdc) {
    UNUSED(hwnd);
    UNUSED(hdc);
    return TRUE;
}

/* =========================================================================
 * GDI32 Software Rasterizer & DIB Backing Store (Qt 5.15 qwindows.dll)
 * ========================================================================= */
APEX_HDC GdiCreateCompatibleDC(APEX_HDC hdc) {
    UNUSED(hdc);
    for (ULONG i = 0; i < APEX_GDI_MAX_DCS; ++i) {
        if (!g_Dcs[i].InUse) {
            g_Dcs[i].InUse         = TRUE;
            g_Dcs[i].Handle        = g_NextDc++;
            g_Dcs[i].BoundHwnd     = 0;
            g_Dcs[i].SelectedDib   = 0;
            g_Dcs[i].SelectedBrush = 0;
            g_Dcs[i].SelectedFont  = 0;
            g_Dcs[i].BkMode        = APEX_OPAQUE;
            g_Dcs[i].TextColor     = 0;
            return g_Dcs[i].Handle;
        }
    }
    K32SetLastError(APEX_ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

BOOLEAN GdiDeleteDC(APEX_HDC hdc) {
    GDI_DC *dc = find_dc(hdc);
    if (!dc) return FALSE;
    dc->InUse = FALSE;
    return TRUE;
}

APEX_HGDIOBJ GdiCreateDIBSection(APEX_HDC hdc,
                                 const APEX_BITMAPINFOHEADER *bmi,
                                 void **out_bits) {
    UNUSED(hdc);
    if (!bmi || bmi->biWidth <= 0 || bmi->biHeight == 0 || bmi->biBitCount != 32U) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }
    LONG w = bmi->biWidth;
    LONG h = (bmi->biHeight < 0) ? -bmi->biHeight : bmi->biHeight;
    if (w > 2048 || h > 2048) {
        K32SetLastError(APEX_ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }

    for (ULONG i = 0; i < APEX_GDI_MAX_DIBS; ++i) {
        if (!g_Dibs[i].InUse) {
            SIZE_T bytes = (SIZE_T)w * (SIZE_T)h * sizeof(uint32_t);
            uint32_t *pix = (uint32_t *)subsys_alloc(bytes);
            if (!pix) {
                K32SetLastError(APEX_ERROR_NOT_ENOUGH_MEMORY);
                return 0;
            }
            g_Dibs[i].InUse   = TRUE;
            g_Dibs[i].Handle  = g_NextDib++;
            g_Dibs[i].Width   = w;
            g_Dibs[i].Height  = h;
            g_Dibs[i].TopDown = (bmi->biHeight < 0) ? TRUE : FALSE;
            g_Dibs[i].Pixels  = pix;
            if (out_bits) *out_bits = (void *)pix;
            K32SetLastError(APEX_ERROR_SUCCESS);
            return g_Dibs[i].Handle;
        }
    }
    K32SetLastError(APEX_ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

APEX_HGDIOBJ GdiSelectObject(APEX_HDC hdc, APEX_HGDIOBJ obj) {
    GDI_DC *dc = find_dc(hdc);
    if (!dc || !obj) {
        K32SetLastError(APEX_ERROR_INVALID_HANDLE);
        return 0;
    }
    if (find_dib(obj)) {
        APEX_HGDIOBJ prev = dc->SelectedDib;
        dc->SelectedDib   = obj;
        return prev;
    }
    if (find_brush(obj) || ((obj & 0x80000000U) && (obj & 0xFFU) <= 5U)) {
        APEX_HGDIOBJ prev = dc->SelectedBrush;
        dc->SelectedBrush = obj;
        return prev;
    }
    if (find_font(obj) || ((obj & 0x80000000U) && (obj & 0xFFU) >= 10U)) {
        APEX_HGDIOBJ prev = dc->SelectedFont;
        dc->SelectedFont  = obj;
        return prev;
    }
    K32SetLastError(APEX_ERROR_INVALID_HANDLE);
    return 0;
}

BOOLEAN GdiDeleteObject(APEX_HGDIOBJ obj) {
    if (!obj || (obj & 0x80000000U)) {
        return FALSE;
    }
    GDI_DIB *dib = find_dib(obj);
    if (dib) {
        if (dib->Pixels) {
            subsys_free(dib->Pixels);
            dib->Pixels = NULL;
        }
        dib->InUse = FALSE;
        return TRUE;
    }
    GDI_BRUSH *brush = find_brush(obj);
    if (brush) {
        brush->InUse = FALSE;
        return TRUE;
    }
    GDI_FONT *font = find_font(obj);
    if (font) {
        font->InUse = FALSE;
        return TRUE;
    }
    return FALSE;
}

BOOLEAN GdiBitBlt(APEX_HDC dst_dc, LONG dx, LONG dy, LONG w, LONG h,
                  APEX_HDC src_dc, LONG sx, LONG sy, ULONG rop) {
    if (rop != APEX_SRCCOPY || w <= 0 || h <= 0) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    GDI_DC *ddc = find_dc(dst_dc);
    GDI_DC *sdc = find_dc(src_dc);
    if (!ddc || !sdc) {
        K32SetLastError(APEX_ERROR_INVALID_HANDLE);
        return FALSE;
    }
    GDI_DIB *sdib = find_dib(sdc->SelectedDib);
    if (!sdib || !sdib->Pixels) {
        K32SetLastError(APEX_ERROR_INVALID_HANDLE);
        return FALSE;
    }

    /* Case 1: DIB -> DIB blit */
    GDI_DIB *ddib = find_dib(ddc->SelectedDib);
    if (ddib && ddib->Pixels) {
        for (LONG row = 0; row < h; ++row) {
            LONG sy_row = sy + row;
            LONG dy_row = dy + row;
            if (sy_row < 0 || sy_row >= sdib->Height || dy_row < 0 || dy_row >= ddib->Height) continue;
            LONG s_off = (sdib->TopDown ? sy_row : (sdib->Height - 1 - sy_row)) * sdib->Width;
            LONG d_off = (ddib->TopDown ? dy_row : (ddib->Height - 1 - dy_row)) * ddib->Width;
            for (LONG col = 0; col < w; ++col) {
                LONG sx_col = sx + col;
                LONG dx_col = dx + col;
                if (sx_col < 0 || sx_col >= sdib->Width || dx_col < 0 || dx_col >= ddib->Width) continue;
                ddib->Pixels[d_off + dx_col] = sdib->Pixels[s_off + sx_col];
            }
        }
        return TRUE;
    }

#ifndef APEX_HOST_BUILD
    /* Case 2: DIB -> Window DC (blits directly to BGA framebuffer via win32k) */
    U32_WINDOW *win = find_window(ddc->BoundHwnd);
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (win && vm && vm->Framebuffer) {
        LONG base_x = win->X + dx;
        LONG base_y = win->Y + 24 + dy; /* Below 24px titlebar */
        for (LONG row = 0; row < h; ++row) {
            LONG sy_row = sy + row;
            LONG fb_y   = base_y + row;
            if (sy_row < 0 || sy_row >= sdib->Height || fb_y < 0 || fb_y >= (LONG)vm->Height) continue;
            LONG s_off = (sdib->TopDown ? sy_row : (sdib->Height - 1 - sy_row)) * sdib->Width;
            for (LONG col = 0; col < w; ++col) {
                LONG sx_col = sx + col;
                LONG fb_x   = base_x + col;
                if (sx_col < 0 || sx_col >= sdib->Width || fb_x < 0 || fb_x >= (LONG)vm->Width) continue;
                vm->Framebuffer[(ULONG)fb_y * vm->Width + (ULONG)fb_x] = sdib->Pixels[s_off + sx_col];
            }
        }
        return TRUE;
    }
#endif

    K32SetLastError(APEX_ERROR_INVALID_HANDLE);
    return FALSE;
}

int32_t GdiGetDeviceCaps(APEX_HDC hdc, ULONG index) {
    UNUSED(hdc);
    switch (index) {
        case APEX_LOGPIXELSX: return 96;
        case APEX_LOGPIXELSY: return 96;
        case APEX_BITSPIXEL:  return 32;
        case APEX_PLANES:     return 1;
        case APEX_HORZRES:    return 800;
        case APEX_VERTRES:    return 600;
        default:              return 0;
    }
}

BOOLEAN U32ShowWindow(APEX_HWND hwnd, int32_t cmd_show) {
    U32_WINDOW *win = find_window(hwnd);
    if (!win) { K32SetLastError(APEX_ERROR_INVALID_HANDLE); return FALSE; }
    BOOLEAN was_visible = ((win->Style & 0x10000000U) != 0) ? TRUE : FALSE;
    if (cmd_show == 0) {
        win->Style &= ~0x10000000U;
    } else {
        win->Style |= 0x10000000U;
        if (cmd_show == 2 || cmd_show == 6) {
            win->Style |= 0x20000000U;
            win->Style &= ~0x01000000U;
        } else if (cmd_show == 3) {
            win->Style |= 0x01000000U;
            win->Style &= ~0x20000000U;
        } else {
            win->Style &= ~(0x20000000U | 0x01000000U);
        }
    }
    return was_visible;
}

BOOLEAN U32UpdateWindow(APEX_HWND hwnd) {
    U32_WINDOW *win = find_window(hwnd);
    if (!win) { K32SetLastError(APEX_ERROR_INVALID_HANDLE); return FALSE; }
    if (win->WndProc) win->WndProc(hwnd, APEX_WM_PAINT, 0, 0);
    return TRUE;
}

BOOLEAN U32TranslateMessage(const APEX_MSGW *msg) {
    if (!msg) return FALSE;
    if (msg->message == APEX_WM_KEYDOWN && msg->wParam >= 0x20U && msg->wParam < 0x7FU) {
        U32PostMessageW(msg->hwnd, APEX_WM_CHAR, msg->wParam, msg->lParam);
        return TRUE;
    }
    return FALSE;
}

APEX_HDC U32BeginPaint(APEX_HWND hwnd, APEX_PAINTSTRUCT *ps) {
    U32_WINDOW *win = find_window(hwnd);
    if (!win || !ps) { K32SetLastError(APEX_ERROR_INVALID_PARAMETER); return 0; }
    ps->hdc           = U32GetDC(hwnd);
    ps->fErase        = TRUE;
    ps->rcPaint.left  = 0;
    ps->rcPaint.top   = 0;
    ps->rcPaint.right = win->W;
    ps->rcPaint.bottom = win->H;
    return ps->hdc;
}

BOOLEAN U32EndPaint(APEX_HWND hwnd, const APEX_PAINTSTRUCT *ps) {
    if (!ps) return FALSE;
    return U32ReleaseDC(hwnd, ps->hdc);
}

int32_t U32GetSystemMetrics(int32_t index) {
    switch (index) {
        case APEX_SM_CXSCREEN:  return 800;
        case APEX_SM_CYSCREEN:  return 600;
        case APEX_SM_CYCAPTION: return 24;
        case APEX_SM_CXICON:    return 24;
        case APEX_SM_CYICON:    return 24;
        case APEX_SM_CXFRAME:   return 4;
        case APEX_SM_CYFRAME:   return 4;
        default:                return 0;
    }
}

int32_t GdiStretchDIBits(APEX_HDC dst_dc,
                         LONG dx, LONG dy, LONG dw, LONG dh,
                         LONG sx, LONG sy, LONG sw, LONG sh,
                         const void *bits,
                         const APEX_BITMAPINFOHEADER *bmi,
                         ULONG usage,
                         ULONG rop) {
    UNUSED(usage);
    if (rop != APEX_SRCCOPY || !bits || !bmi || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0 ||
        bmi->biWidth <= 0 || bmi->biHeight == 0 || bmi->biBitCount != 32U) {
        K32SetLastError(APEX_ERROR_INVALID_PARAMETER);
        return 0;
    }
    GDI_DC *ddc = find_dc(dst_dc);
    if (!ddc) { K32SetLastError(APEX_ERROR_INVALID_HANDLE); return 0; }

    LONG src_w = bmi->biWidth;
    LONG src_h = (bmi->biHeight < 0) ? -bmi->biHeight : bmi->biHeight;
    BOOLEAN top_down = (bmi->biHeight < 0) ? TRUE : FALSE;
    const uint32_t *src_pix = (const uint32_t *)bits;

    GDI_DIB *ddib = find_dib(ddc->SelectedDib);
    if (ddib && ddib->Pixels) {
        for (LONG row = 0; row < dh; ++row) {
            LONG dy_row = dy + row;
            if (dy_row < 0 || dy_row >= ddib->Height) continue;
            LONG sy_row = sy + (row * sh) / dh;
            if (sy_row < 0 || sy_row >= src_h) continue;
            LONG s_off = (top_down ? sy_row : (src_h - 1 - sy_row)) * src_w;
            LONG d_off = (ddib->TopDown ? dy_row : (ddib->Height - 1 - dy_row)) * ddib->Width;
            for (LONG col = 0; col < dw; ++col) {
                LONG dx_col = dx + col;
                if (dx_col < 0 || dx_col >= ddib->Width) continue;
                LONG sx_col = sx + (col * sw) / dw;
                if (sx_col < 0 || sx_col >= src_w) continue;
                ddib->Pixels[d_off + dx_col] = src_pix[s_off + sx_col];
            }
        }
        return dh;
    }

#ifndef APEX_HOST_BUILD
    U32_WINDOW *win = find_window(ddc->BoundHwnd);
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (win && vm && vm->Framebuffer) {
        LONG base_x = win->X + dx;
        LONG base_y = win->Y + 24 + dy;
        for (LONG row = 0; row < dh; ++row) {
            LONG fb_y = base_y + row;
            if (fb_y < 0 || fb_y >= (LONG)vm->Height) continue;
            LONG sy_row = sy + (row * sh) / dh;
            if (sy_row < 0 || sy_row >= src_h) continue;
            LONG s_off = (top_down ? sy_row : (src_h - 1 - sy_row)) * src_w;
            for (LONG col = 0; col < dw; ++col) {
                LONG fb_x = base_x + col;
                if (fb_x < 0 || fb_x >= (LONG)vm->Width) continue;
                LONG sx_col = sx + (col * sw) / dw;
                if (sx_col < 0 || sx_col >= src_w) continue;
                vm->Framebuffer[(ULONG)fb_y * vm->Width + (ULONG)fb_x] = src_pix[s_off + sx_col];
            }
        }
        return dh;
    }
#endif
    K32SetLastError(APEX_ERROR_INVALID_HANDLE);
    return 0;
}

APEX_HGDIOBJ GdiCreateSolidBrush(uint32_t colorref) {
    for (ULONG i = 0; i < APEX_GDI_MAX_BRUSHES; ++i) {
        if (!g_Brushes[i].InUse) {
            g_Brushes[i].InUse    = TRUE;
            g_Brushes[i].Handle   = g_NextBrush++;
            g_Brushes[i].ColorRef = colorref;
            return g_Brushes[i].Handle;
        }
    }
    K32SetLastError(APEX_ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

APEX_HGDIOBJ GdiGetStockObject(ULONG index) {
    return 0x80000000U | (index & 0xFFU);
}

ULONG GdiSetBkMode(APEX_HDC hdc, ULONG mode) {
    GDI_DC *dc = find_dc(hdc);
    if (!dc) return 0;
    ULONG prev = dc->BkMode ? dc->BkMode : APEX_OPAQUE;
    dc->BkMode = mode;
    return prev;
}

uint32_t GdiSetTextColor(APEX_HDC hdc, uint32_t colorref) {
    GDI_DC *dc = find_dc(hdc);
    if (!dc) return 0xFFFFFFFFU;
    uint32_t prev = dc->TextColor;
    dc->TextColor = colorref;
    return prev;
}

APEX_HGDIOBJ GdiCreateFontIndirectW(const APEX_LOGFONTW *lf) {
    if (!lf) { K32SetLastError(APEX_ERROR_INVALID_PARAMETER); return 0; }
    for (ULONG i = 0; i < APEX_GDI_MAX_FONTS; ++i) {
        if (!g_Fonts[i].InUse) {
            g_Fonts[i].InUse  = TRUE;
            g_Fonts[i].Handle = g_NextFont++;
            g_Fonts[i].Height = (lf->lfHeight < 0) ? -lf->lfHeight : (lf->lfHeight ? lf->lfHeight : 13);
            g_Fonts[i].Weight = lf->lfWeight ? lf->lfWeight : 400;
            return g_Fonts[i].Handle;
        }
    }
    K32SetLastError(APEX_ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}

BOOLEAN GdiGetTextMetricsW(APEX_HDC hdc, APEX_TEXTMETRICW *out_tm) {
    if (!out_tm) { K32SetLastError(APEX_ERROR_INVALID_PARAMETER); return FALSE; }
    GDI_DC *dc = find_dc(hdc);
    if (hdc != 0 && !dc) { K32SetLastError(APEX_ERROR_INVALID_HANDLE); return FALSE; }
    GDI_FONT *f = dc ? find_font(dc->SelectedFont) : NULL;
    if (f) {
        LONG h = (f->Height > 0) ? f->Height : 16;
        LONG ascent = (h * 4) / 5;
        if (ascent < 1) ascent = 1;
        out_tm->tmHeight          = h;
        out_tm->tmAscent          = ascent;
        out_tm->tmDescent         = h - ascent;
        out_tm->tmInternalLeading = (h >= 8) ? 2 : 0;
        out_tm->tmExternalLeading = 0;
        out_tm->tmAveCharWidth    = (h / 2 > 0) ? (h / 2) : 1;
        out_tm->tmMaxCharWidth    = h;
        out_tm->tmWeight          = f->Weight;
        return TRUE;
    }
    out_tm->tmHeight          = 16;
    out_tm->tmAscent          = 13;
    out_tm->tmDescent         = 3;
    out_tm->tmInternalLeading = 2;
    out_tm->tmExternalLeading = 0;
    out_tm->tmAveCharWidth    = 7;
    out_tm->tmMaxCharWidth    = 14;
    out_tm->tmWeight          = 400;
    return TRUE;
}
