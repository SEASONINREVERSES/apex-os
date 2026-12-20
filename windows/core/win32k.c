#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_io.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_font.h"
#include "apex_icon.h"
#include "apex_wallpaper.h"
#include "apex_apps.h"

#define MAX_WINDOWS        16U
#define MSG_QUEUE_CAPACITY 32U

typedef struct _WND_OBJECT {
    HWND    Handle;
    BOOLEAN InUse;
    ULONG   Style;
    ULONG   ZOrder;
    LONG    X, Y, W, H;
    char    Title[48];
    char    BodyLine1[64];
    char    BodyLine2[64];
    char    BodyLine3[64];
} WND_OBJECT;

static WND_OBJECT g_Windows[MAX_WINDOWS];
static HWND       g_ActiveHwnd     = 0;
static ULONG      g_NextZOrder     = 1;
#define CTX_MENU_W         176
#define CTX_MENU_H         164
static BOOLEAN    g_StartMenuOpen  = FALSE;
static BOOLEAN    g_CtxMenuOpen    = FALSE;
static LONG       g_CtxMenuX       = 0;
static LONG       g_CtxMenuY       = 0;
static MSG        g_PostedQueue[MSG_QUEUE_CAPACITY];
static ULONG      g_MsgHead = 0, g_MsgTail = 0, g_MsgCount = 0;
static ULONG      g_GdiDrawOps = 0;
#define WIN32K_MAX_BACKBUF_PIXELS (1280U * 768U)
static uint32_t   g_Backbuffer[WIN32K_MAX_BACKBUF_PIXELS];
static BOOLEAN    g_BackbufferValid = FALSE;
static LONG       g_LastCursorX     = -1;
static LONG       g_LastCursorY     = -1;

static const uint8_t *get_glyph(char c) {
    static const uint8_t blank[7] = {0,0,0,0,0,0,0};
    static const uint8_t box[7]   = {0x1F,0x11,0x11,0x11,0x11,0x11,0x1F};
    static const uint8_t digits[10][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},
        {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
        {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F},
        {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E},
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},
        {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
        {0x0E,0x10,0x1E,0x11,0x11,0x11,0x0E},
        {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
        {0x0E,0x11,0x11,0x0F,0x01,0x02,0x1C}
    };
    static const uint8_t alpha[26][7] = {
        {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},
        {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
        {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
        {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C},
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
        {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
        {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
        {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
        {0x07,0x02,0x02,0x02,0x12,0x12,0x0C},
        {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
        {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
        {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
        {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
        {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
        {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
        {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
        {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
        {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
        {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
        {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
        {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
        {0x11,0x11,0x11,0x15,0x15,0x1B,0x11},
        {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
        {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
        {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}
    };
    static const uint8_t colon[7]  = {0,0x04,0x04,0,0x04,0x04,0};
    static const uint8_t dash[7]   = {0,0,0,0x1F,0,0,0};
    static const uint8_t dot[7]    = {0,0,0,0,0,0x06,0x06};
    static const uint8_t slash[7]  = {0x01,0x02,0x02,0x04,0x08,0x08,0x10};
    static const uint8_t bslash[7] = {0x10,0x08,0x08,0x04,0x02,0x02,0x01};
    static const uint8_t star[7]   = {0,0x15,0x0E,0x1F,0x0E,0x15,0};
    static const uint8_t lbr[7]    = {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E};
    static const uint8_t rbr[7]    = {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E};
    static const uint8_t under[7]  = {0,0,0,0,0,0,0x1F};

    if (c == ' ') return blank;
    if (c >= '0' && c <= '9') return digits[c - '0'];
    if (c >= 'A' && c <= 'Z') return alpha[c - 'A'];
    if (c >= 'a' && c <= 'z') return alpha[c - 'a'];
    if (c == ':') return colon;
    if (c == '-') return dash;
    if (c == '.') return dot;
    if (c == '/') return slash;
    if (c == '\\') return bslash;
    if (c == '*') return star;
    if (c == '[') return lbr;
    if (c == ']') return rbr;
    if (c == '_') return under;
    return box;
}

void EngFillRect(LONG x, LONG y, LONG w, LONG h, uint32_t argb) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->Framebuffer || w <= 0 || h <= 0) return;

    LONG x0 = (x < 0) ? 0 : x;
    LONG y0 = (y < 0) ? 0 : y;
    LONG x1 = (x + w > (LONG)vm->Width)  ? (LONG)vm->Width  : (x + w);
    LONG y1 = (y + h > (LONG)vm->Height) ? (LONG)vm->Height : (y + h);

    for (LONG py = y0; py < y1; ++py) {
        uint32_t *row = vm->Framebuffer + (py * (LONG)vm->Width);
        for (LONG px = x0; px < x1; ++px) row[px] = argb;
    }
    g_GdiDrawOps++;
}

void EngDrawRect(LONG x, LONG y, LONG w, LONG h, uint32_t argb) {
    EngFillRect(x, y, w, 1, argb);
    EngFillRect(x, y + h - 1, w, 1, argb);
    EngFillRect(x, y, 1, h, argb);
    EngFillRect(x + w - 1, y, 1, h, argb);
}

void EngDrawText(LONG x, LONG y, PCSTR text, uint32_t fg_argb, uint32_t bg_argb) {
    (void)get_glyph;
    EngDrawTextFontBg(x, y, text, ApexFontUiRegular, fg_argb, bg_argb);
    g_GdiDrawOps++;
}

static void str_copy(char *dst, PCSTR src, size_t max_len) {
    size_t i = 0;
    if (src) {
        while (src[i] && i + 1 < max_len) { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

#ifndef __x86_64__
static NTSTATUS NtUserCreateWindowEx(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    return (NTSTATUS)Win32kCreateWindow((PCSTR)(uintptr_t)a0,
                                        (LONG)(a1 & 0xFFFFU), (LONG)(a1 >> 16),
                                        (LONG)(a2 & 0xFFFFU), (LONG)(a2 >> 16), a3);
}
static NTSTATUS NtUserDestroyWindow(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a1); UNUSED(a2); UNUSED(a3);
    Win32kDestroyWindow((HWND)a0);
    return STATUS_SUCCESS;
}
static NTSTATUS NtUserPostMessage(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    Win32kPostMessage((HWND)a0, a1, a2, a3);
    return STATUS_SUCCESS;
}
static NTSTATUS NtUserGetMessage(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a1); UNUSED(a2); UNUSED(a3);
    PMSG out = (PMSG)(uintptr_t)a0;
    if (!out) return STATUS_INVALID_PARAMETER;
    return Win32kPeekMessage(out) ? STATUS_SUCCESS : STATUS_PENDING;
}
static NTSTATUS NtGdiPatBlt(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a3);
    EngFillRect((LONG)(a0 & 0xFFFFU), (LONG)(a0 >> 16), (LONG)(a1 & 0xFFFFU), (LONG)(a1 >> 16), a2);
    return STATUS_SUCCESS;
}
static NTSTATUS NtGdiTextOut(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    EngDrawText((LONG)(a0 & 0xFFFFU), (LONG)(a0 >> 16), (PCSTR)(uintptr_t)a1, a2, a3);
    return STATUS_SUCCESS;
}
static KSERVICE_ROUTINE g_ShadowServiceTable[] = {
    NtUserCreateWindowEx, NtUserDestroyWindow, NtUserPostMessage,
    NtUserGetMessage, NtGdiPatBlt, NtGdiTextOut
};
static const UCHAR g_ShadowParamTable[] = { 16, 4, 16, 4, 16, 16 };
static ULONG g_ShadowCounters[6];
#endif

NTSTATUS Win32kInitialize(void) {
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) g_Windows[i].InUse = FALSE;
    g_StartMenuOpen = FALSE;

#ifndef __x86_64__
    KeAddSystemServiceTable(g_ShadowServiceTable, g_ShadowCounters, 6U, g_ShadowParamTable, SSDT_TABLE_SHADOW);
#endif

    PDRIVER_OBJECT drv = IoCreateDriver("win32k.sys");
    if (drv) {
        PDEVICE_OBJECT dev = NULL;
        IoCreateDevice(drv, 0, "\\Device\\Win32k", DO_BUFFERED_IO, &dev);
    }
    return STATUS_SUCCESS;
}

HWND Win32kCreateWindow(PCSTR title, LONG x, LONG y, LONG w, LONG h, ULONG style) {
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (!g_Windows[i].InUse) {
            g_Windows[i].InUse  = TRUE;
            g_Windows[i].Handle = (HWND)(0x00010000U + i);
            g_Windows[i].Style  = style;
            g_Windows[i].ZOrder = g_NextZOrder++;
            g_Windows[i].X = x; g_Windows[i].Y = y; g_Windows[i].W = w; g_Windows[i].H = h;
            str_copy(g_Windows[i].Title, title ? title : "Window", sizeof(g_Windows[i].Title));
            g_Windows[i].BodyLine1[0] = '\0';
            g_Windows[i].BodyLine2[0] = '\0';
            g_Windows[i].BodyLine3[0] = '\0';
            g_ActiveHwnd = g_Windows[i].Handle;
            Win32kPostMessage(g_Windows[i].Handle, WM_CREATE, 0, 0);
            return g_Windows[i].Handle;
        }
    }
    return 0;
}

void Win32kSetWindowTextLines(HWND hwnd, PCSTR l1, PCSTR l2, PCSTR l3) {
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle == hwnd) {
            str_copy(g_Windows[i].BodyLine1, l1 ? l1 : "", sizeof(g_Windows[i].BodyLine1));
            str_copy(g_Windows[i].BodyLine2, l2 ? l2 : "", sizeof(g_Windows[i].BodyLine2));
            str_copy(g_Windows[i].BodyLine3, l3 ? l3 : "", sizeof(g_Windows[i].BodyLine3));
            return;
        }
    }
}

void Win32kMoveWindow(HWND hwnd, LONG new_x, LONG new_y) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle == hwnd) {
            if (new_x < 0) new_x = 0;
            if (new_y < 0) new_y = 0;
            if (new_x > (LONG)vm->Width - 60) new_x = (LONG)vm->Width - 60;
            if (new_y > (LONG)vm->Height - 56) new_y = (LONG)vm->Height - 56;
            g_Windows[i].X = new_x;
            g_Windows[i].Y = new_y;
            return;
        }
    }
}

void Win32kBringToFront(HWND hwnd) {
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle == hwnd) {
            g_Windows[i].ZOrder = g_NextZOrder++;
            g_ActiveHwnd        = hwnd;
            return;
        }
    }
}

HWND Win32kHitTest(LONG mx, LONG my, int *out_region, LONG *out_rel_x, LONG *out_rel_y) {
    HWND best_hwnd = 0;
    ULONG best_z   = 0;
    int best_reg   = HIT_NONE;
    LONG rx = 0, ry = 0;

    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (!g_Windows[i].InUse) continue;
        WND_OBJECT *w = &g_Windows[i];
        if (mx >= w->X && mx < w->X + w->W && my >= w->Y && my < w->Y + w->H) {
            if (w->ZOrder >= best_z) {
                best_z    = w->ZOrder;
                best_hwnd = w->Handle;
                rx        = mx - w->X;
                ry        = my - w->Y;
                if (mx >= w->X + w->W - 22 && mx <= w->X + w->W - 4 &&
                    my >= w->Y + 4 && my <= w->Y + 22) {
                    best_reg = HIT_CLOSE_BTN;
                } else if (my <= w->Y + 24) {
                    best_reg = HIT_TITLEBAR;
                } else {
                    best_reg = HIT_CLIENT;
                }
            }
        }
    }
    if (out_region) *out_region = best_reg;
    if (out_rel_x)  *out_rel_x  = rx;
    if (out_rel_y)  *out_rel_y  = ry;
    return best_hwnd;
}

void Win32kDestroyWindow(HWND hwnd) {
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle == hwnd) {
            g_Windows[i].InUse = FALSE;
            if (g_ActiveHwnd == hwnd) {
                HWND next_top = 0;
                ULONG best_z = 0;
                for (ULONG j = 0; j < MAX_WINDOWS; ++j) {
                    if (g_Windows[j].InUse && g_Windows[j].ZOrder >= best_z) {
                        best_z = g_Windows[j].ZOrder;
                        next_top = g_Windows[j].Handle;
                    }
                }
                g_ActiveHwnd = next_top;
            }
            return;
        }
    }
}

HWND Win32kCycleActiveWindow(void) {
    ULONG best_idx = MAX_WINDOWS;
    ULONG min_z = 0xFFFFFFFFU;
    ULONG count = 0;
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (!g_Windows[i].InUse) continue;
        count++;
        if (g_Windows[i].ZOrder < min_z) {
            min_z = g_Windows[i].ZOrder;
            best_idx = i;
        }
    }
    if (count == 0U || best_idx >= MAX_WINDOWS) {
        return 0;
    }
    HWND target = g_Windows[best_idx].Handle;
    Win32kBringToFront(target);
    return target;
}

void Win32kSetStartMenuOpen(BOOLEAN open) { g_StartMenuOpen = open; }
BOOLEAN Win32kIsStartMenuOpen(void)       { return g_StartMenuOpen; }

void Win32kSetContextMenu(BOOLEAN open, LONG x, LONG y) {
    if (!open) {
        g_CtxMenuOpen = FALSE;
        return;
    }
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    LONG sw = (vm && vm->Width > 0U) ? (LONG)vm->Width : 800;
    LONG sh = (vm && vm->Height > 30U) ? (LONG)vm->Height : 600;
    LONG ty = sh - 30;
    if (x + CTX_MENU_W > sw - 2) x = sw - CTX_MENU_W - 2;
    if (y + CTX_MENU_H > ty - 2) y = ty - CTX_MENU_H - 2;
    if (x < 2) x = 2;
    if (y < 2) y = 2;
    g_CtxMenuX = x;
    g_CtxMenuY = y;
    g_CtxMenuOpen = TRUE;
}

BOOLEAN Win32kIsContextMenuOpen(void) {
    return g_CtxMenuOpen;
}

BOOLEAN Win32kGetContextMenuRect(LONG *out_x, LONG *out_y, LONG *out_w, LONG *out_h) {
    if (!g_CtxMenuOpen) return FALSE;
    if (out_x) *out_x = g_CtxMenuX;
    if (out_y) *out_y = g_CtxMenuY;
    if (out_w) *out_w = CTX_MENU_W;
    if (out_h) *out_h = CTX_MENU_H;
    return TRUE;
}

void Win32kPostMessage(HWND hwnd, ULONG msg, ULONG wparam, ULONG lparam) {
    if (g_MsgCount >= MSG_QUEUE_CAPACITY) return;
    g_PostedQueue[g_MsgTail].Hwnd    = hwnd;
    g_PostedQueue[g_MsgTail].Message = msg;
    g_PostedQueue[g_MsgTail].WParam  = wparam;
    g_PostedQueue[g_MsgTail].LParam  = lparam;
    g_PostedQueue[g_MsgTail].Time    = (ULONG)KeQuerySystemTicks();
    g_MsgTail = (g_MsgTail + 1U) % MSG_QUEUE_CAPACITY;
    g_MsgCount++;
}

BOOLEAN Win32kPeekMessage(PMSG out_msg) {
    if (!out_msg || g_MsgCount == 0) return FALSE;
    *out_msg = g_PostedQueue[g_MsgHead];
    g_MsgHead = (g_MsgHead + 1U) % MSG_QUEUE_CAPACITY;
    g_MsgCount--;
    return TRUE;
}

static void draw_cursor(LONG mx, LONG my, uint32_t accent) {
    static const uint8_t cursor[10] = { 0x80,0xC0,0xE0,0xF0,0xF8,0xFC,0xF0,0xD8,0x8C,0x0C };
    for (LONG r = 0; r < 10; ++r) {
        for (LONG c = 0; c < 8; ++c) {
            if (cursor[r] & (0x80U >> c)) {
                EngFillRect(mx + c + 1, my + r + 1, 1, 1, 0xFF000000U);
                EngFillRect(mx + c, my + r, 1, 1, (c == 0) ? accent : 0xFFFFFFFFU);
            }
        }
    }
}

static void draw_start_menu(LONG ty, const APEX_THEME *th) {
    LONG mx = 4, mw = 210, mh = 234, my = ty - mh;
    EngFillRect(mx + 4, my + 4, mw, mh, th->WindowShadow);
    EngFillRect(mx, my, mw, mh, th->WindowFrameBg);
    EngDrawRect(mx, my, mw, mh, th->WindowBorderDark);
    EngFillGradientV(mx + 2, my + 2, 24, mh - 4, th->TitleActiveLeft, th->TitleActiveRight);

    static const char *reg_items[8] = {
        "File Explorer",
        "Control Panel",
        "Notepad",
        "Calculator",
        "Regedit",
        "Doc Studio (PE64)",
        "Probe Missing App",
        "Exit to Serial"
    };
    static const char *rel_items[8] = {
        "Explorer (Demo)",
        "Control Panel",
        "Notepad (Demo)",
        "Calc (Demo)",
        "Regedit (Demo)",
        "Doc Studio (PE64)",
        "About v" APEX_VERSION_STRING,
        "Exit to Serial"
    };
    const char *const *items = ShellIsReleaseMode() ? rel_items : reg_items;
    static const APEX_ICON_ID item_icons[8] = {
        ApexIconFolder,
        ApexIconSystem,
        ApexIconRegedit,
        ApexIconPaint,
        ApexIconComputer,
        ApexIconEditor,
        ApexIconInfo,
        ApexIconPower
    };
    for (int i = 0; i < 8; ++i) {
        LONG iy = my + 8 + i * 28;
        EngFillRect(mx + 30, iy, mw - 36, 22, th->ButtonBg);
        EngDrawRect(mx + 30, iy, mw - 36, 22, th->WindowBorderLight);
        EngDrawIcon16(mx + 34, iy + 3, item_icons[i]);
        EngDrawTextFont(mx + 54, iy + 5, items[i], ApexFontUiRegular, th->ButtonText);
    }
}

static void draw_context_menu(const APEX_THEME *th) {
    LONG mx = g_CtxMenuX;
    LONG my = g_CtxMenuY;
    LONG mw = CTX_MENU_W;
    LONG mh = CTX_MENU_H;
    EngFillRect(mx + 4, my + 4, mw, mh, th->WindowShadow);
    EngFillRect(mx, my, mw, mh, th->WindowFrameBg);
    EngDrawRect(mx, my, mw, mh, th->WindowBorderDark);
    EngFillRect(mx + 1, my + 1, mw - 2, 1, th->WindowBorderLight);
    EngFillRect(mx + 1, my + 1, 1, mh - 2, th->WindowBorderLight);

    static const char *ctx_items[6] = {
        "Doc Studio (PE64)",
        "Clock & Date",
        "Control Panel",
        "Next Wallpaper",
        "Toggle Grid",
        "Refresh Desktop"
    };
    static const APEX_ICON_ID ctx_icons[6] = {
        ApexIconEditor,
        ApexIconSystem,
        ApexIconComputer,
        ApexIconPaint,
        ApexIconFolder,
        ApexIconInfo
    };
    for (int i = 0; i < 6; ++i) {
        LONG iy = my + 6 + i * 25;
        EngFillRect(mx + 6, iy, mw - 12, 21, th->ButtonBg);
        EngDrawRect(mx + 6, iy, mw - 12, 21, th->WindowBorderLight);
        EngDrawIcon16(mx + 10, iy + 2, ctx_icons[i]);
        EngDrawTextFont(mx + 30, iy + 4, ctx_items[i], ApexFontUiRegular, th->ButtonText);
    }
}

uint32_t *EngBeginFrame(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm || !vm->Framebuffer) return NULL;
    if (vm->Width > 0U && vm->Height > 0U && (vm->Width * vm->Height) <= WIN32K_MAX_BACKBUF_PIXELS && vm->Framebuffer != g_Backbuffer) {
        uint32_t *hw_fb = vm->Framebuffer;
        vm->Framebuffer = g_Backbuffer;
        g_BackbufferValid = FALSE;
        g_LastCursorX = -1;
        g_LastCursorY = -1;
        return hw_fb;
    }
    return NULL;
}

void EngPresentFrame(uint32_t *saved_hw_fb) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!saved_hw_fb || !vm || vm->Framebuffer != g_Backbuffer) return;
    vm->Framebuffer = saved_hw_fb;
    ULONG total_px = vm->Width * vm->Height;
    if (total_px > WIN32K_MAX_BACKBUF_PIXELS) total_px = WIN32K_MAX_BACKBUF_PIXELS;
    for (ULONG i = 0; i < total_px; ++i) {
        saved_hw_fb[i] = g_Backbuffer[i];
    }
    g_BackbufferValid = TRUE;
    g_LastCursorX = -1;
    g_LastCursorY = -1;
    VideoPresentFull();
}

BOOLEAN EngUpdateCursorOverlay(LONG prev_mx, LONG prev_my, LONG mx, LONG my, uint32_t accent) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm || !vm->Framebuffer || vm->Framebuffer == g_Backbuffer) return FALSE;
    if (vm->Width == 0U || vm->Height == 0U || (vm->Width * vm->Height) > WIN32K_MAX_BACKBUF_PIXELS || !g_BackbufferValid) {
        if (prev_mx < 0 && prev_my < 0) {
            draw_cursor(mx, my, accent);
            g_LastCursorX = mx;
            g_LastCursorY = my;
            return TRUE;
        }
        return FALSE;
    }
    LONG rx = (g_LastCursorX >= 0) ? g_LastCursorX : prev_mx;
    LONG ry = (g_LastCursorY >= 0) ? g_LastCursorY : prev_my;
    if (rx >= 0 && ry >= 0) {
        LONG x0 = (rx < 0) ? 0 : rx;
        LONG y0 = (ry < 0) ? 0 : ry;
        LONG x1 = (rx + 10 > (LONG)vm->Width) ? (LONG)vm->Width : (rx + 10);
        LONG y1 = (ry + 12 > (LONG)vm->Height) ? (LONG)vm->Height : (ry + 12);
        uint32_t *hw_fb = vm->Framebuffer;
        for (LONG py = y0; py < y1; ++py) {
            LONG off = py * 800;
            for (LONG px = x0; px < x1; ++px) {
                hw_fb[off + px] = g_Backbuffer[off + px];
            }
        }
    }
    draw_cursor(mx, my, accent);
    g_LastCursorX = mx;
    g_LastCursorY = my;
    if (rx >= 0 && ry >= 0) {
        VideoPresentRect(rx, ry, 10, 12);
    }
    VideoPresentRect(mx, my, 10, 12);
    return TRUE;
}

void Win32kCompositeDesktop(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->Framebuffer) return;

    const APEX_THEME *th = ThemeGetActive();
    LONG sw = (LONG)vm->Width;
    LONG sh = (LONG)vm->Height;
    uint32_t *hw_fb = EngBeginFrame();

    /* 1. Free-to-Use Wallpaper Engine + Optional Architectural Grid */
    WallpaperRenderBackground(sw, sh);
    EngDrawApexLogo(sw - 64, 52, 1, th->WindowFrameBg, th->AccentColor);

    /* Phase 14B: Desktop Shortcut Icons (FOSS Adwaita 24x24 ARGB + DejaVu Sans) */
    static const struct { PCSTR label; APEX_ICON_ID icon; } kShortcutsReg[8] = {
        { "My Computer",  ApexIconComputer   },
        { "Explorer",     ApexIconFolder     },
        { "Web Browser",  ApexIconBrowser    },
        { "Media Player", ApexIconMedia      },
        { "Notepad",      ApexIconEditor     },
        { "Calculator",   ApexIconCalculator },
        { "Paint",        ApexIconPaint      },
        { "Games",        ApexIconGames      }
    };
    static const struct { PCSTR label; APEX_ICON_ID icon; } kShortcutsRel[8] = {
        { "Settings",     ApexIconComputer   },
        { "Explorer*",    ApexIconFolder     },
        { "Viewer*",      ApexIconBrowser    },
        { "Audio*",       ApexIconMedia      },
        { "Notepad*",     ApexIconEditor     },
        { "Calc*",        ApexIconCalculator },
        { "Paint*",       ApexIconPaint      },
        { "Games*",       ApexIconGames      }
    };
    BOOLEAN is_rel = ShellIsReleaseMode();
    for (int i = 0; i < 8; ++i) {
        LONG col = i / 4;
        LONG row = i % 4;
        LONG ix  = 22 + col * 92;
        LONG iy  = 20 + row * 72;
        EngDrawIcon24(ix + 18, iy, is_rel ? kShortcutsRel[i].icon : kShortcutsReg[i].icon);
        EngDrawTextFont(ix, iy + 28, is_rel ? kShortcutsRel[i].label : kShortcutsReg[i].label, ApexFontUiRegular, th->TitleText);
    }

    /* 2. Sort & Render Windows with Drop Shadows and Gradient Title Bars */
    ULONG order[MAX_WINDOWS];
    ULONG count = 0;
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse) order[count++] = i;
    }
    for (ULONG a = 0; a < count; ++a) {
        for (ULONG b = a + 1; b < count; ++b) {
            if (g_Windows[order[b]].ZOrder < g_Windows[order[a]].ZOrder) {
                ULONG tmp = order[a]; order[a] = order[b]; order[b] = tmp;
            }
        }
    }

    for (ULONG k = 0; k < count; ++k) {
        WND_OBJECT *w  = &g_Windows[order[k]];
        BOOLEAN active = (w->Handle == g_ActiveHwnd);

        /* Soft drop shadow */
        EngFillRect(w->X + 5, w->Y + 5, w->W, w->H, th->WindowShadow);

        /* Window chrome & beveled highlight */
        EngFillRect(w->X, w->Y, w->W, w->H, th->WindowFrameBg);
        EngDrawRect(w->X, w->Y, w->W, w->H, th->WindowBorderDark);
        EngFillRect(w->X + 1, w->Y + 1, w->W - 2, 1, th->WindowBorderLight);
        EngFillRect(w->X + 1, w->Y + 1, 1, w->H - 2, th->WindowBorderLight);

        /* Horizontal Gradient Title Bar */
        EngFillGradientH(w->X + 3, w->Y + 3, w->W - 6, 20,
                         active ? th->TitleActiveLeft : th->TitleInactiveLeft,
                         active ? th->TitleActiveRight : th->TitleInactiveRight);
        EngDrawIcon16(w->X + 6, w->Y + 5, ApexIconComputer);
        EngDrawTextFont(w->X + 26, w->Y + 6, w->Title, ApexFontUiBold, th->TitleText);

        /* Close [X] button */
        EngFillRect(w->X + w->W - 20, w->Y + 5, 15, 15, th->ButtonBg);
        EngDrawRect(w->X + w->W - 20, w->Y + 5, 15, 15, th->WindowBorderDark);
        EngDrawText(w->X + w->W - 15, w->Y + 9, "X", th->ButtonText, 0);

        /* Client area */
        EngFillRect(w->X + 5, w->Y + 26, w->W - 10, w->H - 31, th->ClientBg);
        EngDrawRect(w->X + 5, w->Y + 26, w->W - 10, w->H - 31, th->WindowBorderDark);
        EngDrawText(w->X + 12, w->Y + 36, w->BodyLine1, th->ClientText, 0);
        EngDrawText(w->X + 12, w->Y + 52, w->BodyLine2, th->ClientText, 0);
        EngDrawText(w->X + 12, w->Y + 68, w->BodyLine3, th->ClientText, 0);
    }

    /* 3. Branded Taskbar with Accent Top Line, Start Button & Active Theme Badge */
    LONG ty = sh - 30;
    EngFillRect(0, ty, sw, 30, th->TaskbarBg);
    EngFillGradientH(0, ty, sw, 2, th->TitleActiveLeft, th->AccentColor);

    EngFillGradientH(4, ty + 5, 76, 20, th->TitleActiveLeft, th->TitleActiveRight);
    EngDrawRect(4, ty + 5, 76, 20, th->AccentColor);
    EngDrawIcon16(8, ty + 7, ApexIconComputer);
    EngDrawTextFont(28, ty + 8, "APEX", ApexFontUiBold, th->TitleText);

    LONG tab_limit = is_rel ? (sw - 174) : (sw - 160);
    LONG tab_x = 88;
    for (ULONG i = 0; i < MAX_WINDOWS && tab_x + 120 < tab_limit; ++i) {
        if (!g_Windows[i].InUse) continue;
        BOOLEAN act = (g_Windows[i].Handle == g_ActiveHwnd);
        EngFillRect(tab_x, ty + 5, 120, 20, act ? th->ClientBg : th->ButtonBg);
        EngDrawRect(tab_x, ty + 5, 120, 20, act ? th->AccentColor : th->WindowBorderDark);
        char short_t[15];
        str_copy(short_t, g_Windows[i].Title, sizeof(short_t));
        EngDrawText(tab_x + 6, ty + 11, short_t, act ? th->ClientText : th->ButtonText, 0);
        tab_x += 126;
    }

    if (is_rel) {
        /* Release mode taskbar: compact version badge + clickable HH:MM UTC clock chip */
        EngDrawRect(sw - 170, ty + 5, 104, 20, th->WindowBorderLight);
        EngDrawText(sw - 162, ty + 11, "APEX v" APEX_VERSION_STRING, th->TaskbarText, 0);

        APEX_RTC_TIME rtc;
        HalReadRtcTime(&rtc);
        char clk[6];
        if (rtc.Valid) {
            clk[0] = (char)('0' + (rtc.Hour / 10U));
            clk[1] = (char)('0' + (rtc.Hour % 10U));
            clk[2] = ':';
            clk[3] = (char)('0' + (rtc.Minute / 10U));
            clk[4] = (char)('0' + (rtc.Minute % 10U));
        } else {
            clk[0] = '-'; clk[1] = '-'; clk[2] = ':'; clk[3] = '-'; clk[4] = '-';
        }
        clk[5] = '\0';
        EngFillRect(sw - 62, ty + 5, 56, 20, th->ButtonBg);
        EngDrawRect(sw - 62, ty + 5, 56, 20, th->AccentColor);
        EngDrawText(sw - 50, ty + 11, clk, th->ButtonText, 0);
    } else {
        /* Regression mode taskbar kept pixel-identical for M20-M28 screenshot baselines */
        EngDrawRect(sw - 150, ty + 5, 144, 20, th->WindowBorderLight);
        EngDrawText(sw - 142, ty + 11, th->Name, th->TaskbarText, 0);
    }

    if (g_StartMenuOpen) {
        draw_start_menu(ty, th);
    }
    if (g_CtxMenuOpen) {
        draw_context_menu(th);
    }

    PINPUT_STATE in = Ps2GetInputState();
    LONG cur_mx = in->MouseX;
    LONG cur_my = in->MouseY;

    if (hw_fb) {
        EngPresentFrame(hw_fb);
    }
    draw_cursor(cur_mx, cur_my, th->AccentColor);
    g_LastCursorX = cur_mx;
    g_LastCursorY = cur_my;
}

void Win32kDumpState(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    const APEX_THEME *th = ThemeGetActive();
    HalDisplayString("Kernel Graphics Engine (win32k.sys):\n");
    HalDisplayString("  Active Theme          : "); HalDisplayString(th->Name); HalDisplayString("\n");
    HalDisplayString("  Display Mode          : "); HalPrintDec(vm->Width); HalDisplayString("x");
    HalPrintDec(vm->Height); HalDisplayString("x"); HalPrintDec(vm->Bpp);
    HalDisplayString(vm->Backend == VideoBackendVirtioGpu2d ? " (Virtio-GPU 2D)\n" : (vm->HardwareBacked ? " (BGA Linear FB)\n" : " (Headless)\n"));
    HalDisplayString("  GDI Raster Ops        : "); HalPrintDec(g_GdiDrawOps); HalDisplayString("\n");
}

ULONG Win32kGetActiveWindowCount(void) {
    ULONG n = 0;
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse) n++;
    }
    return n;
}

BOOLEAN Win32kGetWindowClientRect(HWND hwnd, LONG *out_x, LONG *out_y, LONG *out_w, LONG *out_h) {
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle == hwnd) {
            LONG cx = g_Windows[i].X + 6;
            LONG cy = g_Windows[i].Y + 27;
            LONG cw = g_Windows[i].W - 12;
            LONG ch = g_Windows[i].H - 33;
            if (cw < 0) cw = 0;
            if (ch < 0) ch = 0;
            if (out_x) *out_x = cx;
            if (out_y) *out_y = cy;
            if (out_w) *out_w = cw;
            if (out_h) *out_h = ch;
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN Win32kGetWindowOuterRect(HWND hwnd, LONG *out_x, LONG *out_y, LONG *out_w, LONG *out_h) {
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle == hwnd) {
            if (out_x) *out_x = g_Windows[i].X;
            if (out_y) *out_y = g_Windows[i].Y;
            if (out_w) *out_w = g_Windows[i].W;
            if (out_h) *out_h = g_Windows[i].H;
            return TRUE;
        }
    }
    return FALSE;
}

ULONG Win32kGetWindowZOrder(HWND hwnd) {
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle == hwnd) {
            return g_Windows[i].ZOrder;
        }
    }
    return 0U;
}

HWND Win32kGetActiveWindow(void) {
    return g_ActiveHwnd;
}

void Win32kSetActiveWindow(HWND hwnd) {
    if (hwnd == 0) {
        g_ActiveHwnd = 0;
        return;
    }
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle == hwnd) {
            g_ActiveHwnd = hwnd;
            return;
        }
    }
}

HWND Win32kGetTopmostWindow(void) {
    HWND  best_hw = 0;
    ULONG best_z  = 0;
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].ZOrder >= best_z) {
            best_z  = g_Windows[i].ZOrder;
            best_hw = g_Windows[i].Handle;
        }
    }
    return best_hw;
}

static BOOLEAN win32k_collect_occluders(HWND hwnd, ULONG *out_idx, ULONG *out_cnt) {
    ULONG my_z = 0;
    BOOLEAN found = FALSE;
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle == hwnd) {
            my_z  = g_Windows[i].ZOrder;
            found = TRUE;
            break;
        }
    }
    if (!found) {
        *out_cnt = 0;
        return FALSE;
    }
    ULONG cnt = 0;
    for (ULONG i = 0; i < MAX_WINDOWS; ++i) {
        if (g_Windows[i].InUse && g_Windows[i].Handle != hwnd && g_Windows[i].ZOrder > my_z) {
            out_idx[cnt++] = i;
        }
    }
    *out_cnt = cnt;
    return TRUE;
}

BOOLEAN Win32kIsPointOccluded(HWND hwnd, LONG sx, LONG sy) {
    ULONG occ[MAX_WINDOWS];
    ULONG cnt = 0;
    if (!win32k_collect_occluders(hwnd, occ, &cnt) || cnt == 0) return FALSE;
    for (ULONG k = 0; k < cnt; ++k) {
        WND_OBJECT *w = &g_Windows[occ[k]];
        if (sx >= w->X && sx < w->X + w->W && sy >= w->Y && sy < w->Y + w->H) {
            return TRUE;
        }
    }
    return FALSE;
}

void Win32kFillRectClipped(HWND hwnd, LONG sx, LONG sy, LONG sw, LONG sh, uint32_t argb) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm || !vm->Framebuffer || sw <= 0 || sh <= 0) return;

    ULONG occ[MAX_WINDOWS];
    ULONG cnt = 0;
    if (!win32k_collect_occluders(hwnd, occ, &cnt)) return;
    if (cnt == 0) {
        EngFillRect(sx, sy, sw, sh, argb);
        return;
    }

    LONG x0 = (sx < 0) ? 0 : sx;
    LONG y0 = (sy < 0) ? 0 : sy;
    LONG x1 = (sx + sw > (LONG)vm->Width)  ? (LONG)vm->Width  : (sx + sw);
    LONG y1 = (sy + sh > (LONG)vm->Height) ? (LONG)vm->Height : (sy + sh);

    for (LONG py = y0; py < y1; ++py) {
        uint32_t *row = vm->Framebuffer + (py * (LONG)vm->Width);
        for (LONG px = x0; px < x1; ++px) {
            BOOLEAN blocked = FALSE;
            for (ULONG k = 0; k < cnt; ++k) {
                WND_OBJECT *w = &g_Windows[occ[k]];
                if (px >= w->X && px < w->X + w->W && py >= w->Y && py < w->Y + w->H) {
                    blocked = TRUE;
                    break;
                }
            }
            if (!blocked) row[px] = argb;
        }
    }
    g_GdiDrawOps++;
}

void Win32kDrawTextClipped(HWND hwnd, LONG sx, LONG sy, PCSTR text, uint32_t fg_argb, uint32_t bg_argb) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm || !vm->Framebuffer || !text) return;

    ULONG occ[MAX_WINDOWS];
    ULONG cnt = 0;
    if (!win32k_collect_occluders(hwnd, occ, &cnt)) return;
    if (cnt == 0 || vm->Width == 0U || vm->Height == 0U || (vm->Width * vm->Height) > WIN32K_MAX_BACKBUF_PIXELS) {
        EngDrawText(sx, sy, text, fg_argb, bg_argb);
        return;
    }

    LONG cx = 0, cy = 0, cw = 0, ch = 0;
    if (!Win32kGetWindowClientRect(hwnd, &cx, &cy, &cw, &ch)) return;
    LONG y0 = (sy < cy) ? cy : sy;
    LONG y1 = sy + 20;
    if (y1 > cy + ch) y1 = cy + ch;
    if (y0 < 0) y0 = 0;
    if (y1 > (LONG)vm->Height) y1 = (LONG)vm->Height;
    LONG x0 = (cx < 0) ? 0 : cx;
    LONG x1 = (cx + cw > (LONG)vm->Width) ? (LONG)vm->Width : (cx + cw);
    if (y1 <= y0 || x1 <= x0) return;

    g_BackbufferValid = FALSE;
    g_LastCursorX = -1;
    g_LastCursorY = -1;
    uint32_t *hw_fb = vm->Framebuffer;
    for (LONG py = y0; py < y1; ++py) {
        LONG off = py * 800;
        for (LONG px = x0; px < x1; ++px) {
            g_Backbuffer[off + px] = hw_fb[off + px];
        }
    }
    vm->Framebuffer = g_Backbuffer;
    EngDrawTextFontBg(sx, sy, text, ApexFontUiRegular, fg_argb, bg_argb);
    vm->Framebuffer = hw_fb;

    for (LONG py = y0; py < y1; ++py) {
        LONG off = py * 800;
        for (LONG px = x0; px < x1; ++px) {
            BOOLEAN blocked = FALSE;
            for (ULONG k = 0; k < cnt; ++k) {
                WND_OBJECT *w = &g_Windows[occ[k]];
                if (px >= w->X && px < w->X + w->W && py >= w->Y && py < w->Y + w->H) {
                    blocked = TRUE;
                    break;
                }
            }
            if (!blocked) hw_fb[off + px] = g_Backbuffer[off + px];
        }
    }
    g_GdiDrawOps++;
}

void Win32kResetMessageQueue(void) {
    g_MsgHead = 0;
    g_MsgTail = 0;
    g_MsgCount = 0;
}

void Win32kDrawTextRectClipped(HWND hwnd, LONG clip_x0, LONG clip_y0, LONG clip_x1, LONG clip_y1,
                               LONG sx, LONG sy, PCSTR text, uint32_t fg_argb, uint32_t bg_argb) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm || !vm->Framebuffer || !text) return;

    LONG sw = (LONG)vm->Width;
    LONG sh = (LONG)vm->Height;
    if (clip_x0 < 0) clip_x0 = 0;
    if (clip_y0 < 0) clip_y0 = 0;
    if (clip_x1 > sw) clip_x1 = sw;
    if (clip_y1 > sh) clip_y1 = sh;
    if (clip_x1 <= clip_x0 || clip_y1 <= clip_y0) return;

    ULONG occ[MAX_WINDOWS];
    ULONG cnt = 0;
    if (!win32k_collect_occluders(hwnd, occ, &cnt)) return;

    if (cnt == 0 || sw != 800 || sh != 600) {
        EngDrawTextToBufferClipped(vm->Framebuffer, sw, sh, FALSE,
                                   clip_x0, clip_y0, clip_x1, clip_y1,
                                   sx, sy, text, ApexFontUiRegular, fg_argb, bg_argb);
        g_GdiDrawOps++;
        return;
    }

    LONG y0 = (sy < clip_y0) ? clip_y0 : sy;
    LONG y1 = sy + EngGetFontLineHeight(ApexFontUiRegular) + 6;
    if (y1 > clip_y1) y1 = clip_y1;
    if (y1 <= y0) return;

    g_BackbufferValid = FALSE;
    g_LastCursorX = -1;
    g_LastCursorY = -1;
    uint32_t *hw_fb = vm->Framebuffer;
    for (LONG py = y0; py < y1; ++py) {
        LONG off = py * 800;
        for (LONG px = clip_x0; px < clip_x1; ++px) {
            g_Backbuffer[off + px] = hw_fb[off + px];
        }
    }
    EngDrawTextToBufferClipped(g_Backbuffer, 800, 600, FALSE,
                               clip_x0, y0, clip_x1, y1,
                               sx, sy, text, ApexFontUiRegular, fg_argb, bg_argb);
    for (LONG py = y0; py < y1; ++py) {
        LONG off = py * 800;
        for (LONG px = clip_x0; px < clip_x1; ++px) {
            BOOLEAN blocked = FALSE;
            for (ULONG k = 0; k < cnt; ++k) {
                WND_OBJECT *w = &g_Windows[occ[k]];
                if (px >= w->X && px < w->X + w->W && py >= w->Y && py < w->Y + w->H) {
                    blocked = TRUE;
                    break;
                }
            }
            if (!blocked) hw_fb[off + px] = g_Backbuffer[off + px];
        }
    }
    g_GdiDrawOps++;
}

void Win32kBlitBufferClipped(HWND hwnd, LONG dst_sx, LONG dst_sy, LONG w, LONG h,
                             const uint32_t *src_pixels, LONG src_w, LONG src_h,
                             BOOLEAN src_bottom_up, LONG src_x, LONG src_y, uint32_t rop) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm || !vm->Framebuffer || !src_pixels || w <= 0 || h <= 0 || src_w <= 0 || src_h <= 0) return;

    LONG fb_w = (LONG)vm->Width;
    LONG fb_h = (LONG)vm->Height;

    /* Clamp left/top against framebuffer and source bounds */
    if (dst_sx < 0) { LONG d = -dst_sx; dst_sx = 0; src_x += d; w -= d; }
    if (dst_sy < 0) { LONG d = -dst_sy; dst_sy = 0; src_y += d; h -= d; }
    if (src_x < 0)  { LONG d = -src_x;  src_x = 0;  dst_sx += d; w -= d; }
    if (src_y < 0)  { LONG d = -src_y;  src_y = 0;  dst_sy += d; h -= d; }
    if (w <= 0 || h <= 0) return;

    if (dst_sx + w > fb_w)  w = fb_w - dst_sx;
    if (dst_sy + h > fb_h)  h = fb_h - dst_sy;
    if (src_x + w > src_w)  w = src_w - src_x;
    if (src_y + h > src_h)  h = src_h - src_y;
    if (w <= 0 || h <= 0) return;

    ULONG occ[MAX_WINDOWS];
    ULONG cnt = 0;
    if (!win32k_collect_occluders(hwnd, occ, &cnt)) return;

    for (LONG dy = 0; dy < h; ++dy) {
        LONG py = dst_sy + dy;
        LONG sy = src_y + dy;
        LONG srow_i = src_bottom_up ? (src_h - 1 - sy) : sy;
        const uint32_t *srow = src_pixels + ((size_t)srow_i * (size_t)src_w) + src_x;
        uint32_t *drow = vm->Framebuffer + ((size_t)py * (size_t)fb_w);
        for (LONG dx = 0; dx < w; ++dx) {
            LONG px = dst_sx + dx;
            if (cnt > 0) {
                BOOLEAN blocked = FALSE;
                for (ULONG k = 0; k < cnt; ++k) {
                    WND_OBJECT *ow = &g_Windows[occ[k]];
                    if (px >= ow->X && px < ow->X + ow->W && py >= ow->Y && py < ow->Y + ow->H) {
                        blocked = TRUE;
                        break;
                    }
                }
                if (blocked) continue;
            }
            uint32_t sp = srow[dx] | 0xFF000000U;
            if (rop == 0x00CC0020U) { /* SRCCOPY */
                drow[px] = sp;
            } else if (rop == 0x00330008U) { /* NOTSRCCOPY */
                drow[px] = (~sp) | 0xFF000000U;
            } else if (rop == 0x00660046U) { /* SRCINVERT */
                drow[px] = (drow[px] ^ sp) | 0xFF000000U;
            }
        }
    }
    g_GdiDrawOps++;
}
