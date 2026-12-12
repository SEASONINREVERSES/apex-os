#ifndef APEX_GDI_USER_H
#define APEX_GDI_USER_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 33 — Shared GDI/USER & Software Display Foundation ABI
 *
 * Clean-room MIT implementation modeled on NT/ReactOS win32ss semantics:
 *   - 32-bit BGRA8888/XRGB8888 software surfaces (APEX_SURFACE)
 *   - Multi-rectangle clipping regions (APEX_REGION) with occlusion subtract
 *   - Overlapping-safe ROP3 BitBlt, StretchBlt, AlphaBlend, Bresenham line
 *   - Dirty-rectangle accumulator & partial framebuffer presentation
 *   - Hierarchical USER window manager (Z-order, visibility clipping, hit-test,
 *     keyboard focus, mouse capture, InvalidateRect/BeginPaint/EndPaint, FIFO
 *     message queue)
 * ============================================================================ */

#define APEX_MAX_CLIP_RECTS       16U
#define APEX_MAX_DIRTY_RECTS      16U
#define APEX_USER_MAX_WINDOWS     32U
#define APEX_USER_MSG_QUEUE_CAP   64U

/* Standard NT GDI ROP3 codes */
#define APEX_ROP_SRCCOPY          0x00CC0020U
#define APEX_ROP_SRCPAINT         0x00EE0086U
#define APEX_ROP_SRCAND           0x008800C6U
#define APEX_ROP_SRCINVERT        0x00660046U
#define APEX_ROP_NOTSRCCOPY       0x00330008U
#define APEX_ROP_DSTINVERT        0x00550009U
#define APEX_ROP_PATCOPY          0x00F00021U
#define APEX_ROP_BLACKNESS        0x00000042U
#define APEX_ROP_WHITENESS        0x00FF0062U

/* USER window style & message constants (non-conflicting with apex_win32k.h) */
#define APEX_WS_VISIBLE           0x10000000U
#define APEX_WS_CHILD             0x40000000U
#define APEX_WS_DISABLED          0x08000000U
#define APEX_WS_CLIPCHILDREN      0x02000000U
#define APEX_WS_CLIPSIBLINGS      0x04000000U

#define APEX_WM_NULL              0x0000U
#define APEX_WM_CREATE            0x0001U
#define APEX_WM_DESTROY           0x0002U
#define APEX_WM_MOVE              0x0003U
#define APEX_WM_SIZE              0x0005U
#define APEX_WM_SETFOCUS          0x0007U
#define APEX_WM_KILLFOCUS         0x0008U
#define APEX_WM_PAINT             0x000FU
#define APEX_WM_QUIT              0x0012U
#define APEX_WM_KEYDOWN           0x0100U
#define APEX_WM_TIMER             0x0113U
#define APEX_WM_MOUSEMOVE         0x0200U
#define APEX_WM_LBUTTONDOWN       0x0201U
#define APEX_WM_LBUTTONUP         0x0202U

typedef struct _GDI_RECT {
    LONG Left;
    LONG Top;
    LONG Right;
    LONG Bottom;
} GDI_RECT;

typedef struct _APEX_REGION {
    ULONG     Count;
    GDI_RECT Rects[APEX_MAX_CLIP_RECTS];
    GDI_RECT Bounds;
} APEX_REGION;

typedef struct _APEX_SURFACE {
    ULONG     Width;
    ULONG     Height;
    ULONG     StridePixels;
    ULONG     Bpp;
    uint32_t *Pixels;
    BOOLEAN   OwnsBuffer;
    LONG      RefCount;
} APEX_SURFACE;

typedef struct _APEX_DIRTY_TRACKER {
    ULONG     Count;
    GDI_RECT Rects[APEX_MAX_DIRTY_RECTS];
    ULONG     TotalPixelsPresented;
    ULONG     PresentCalls;
} APEX_DIRTY_TRACKER;

typedef struct _APEX_DISPLAY_MODE_DESC {
    ULONG Width;
    ULONG Height;
    ULONG Bpp;
    ULONG StrideBytes;
    ULONG RefreshHz;
} APEX_DISPLAY_MODE_DESC;

typedef struct _APEX_USER_MSG {
    ULONG    Hwnd;
    ULONG    Message;
    uint64_t WParam;
    int64_t  LParam;
    ULONG    Time;
} APEX_USER_MSG;

typedef struct _USER_PAINTSTRUCT {
    ULONG     Hwnd;
    GDI_RECT RcPaint;
    BOOLEAN   Erase;
} USER_PAINTSTRUCT;

typedef struct _APEX_USER_WND {
    ULONG       Hwnd;
    BOOLEAN     InUse;
    ULONG       ParentHwnd;
    ULONG       Style;
    ULONG       ZOrder;
    GDI_RECT   Rect;         /* Screen coordinates */
    GDI_RECT   DirtyRect;
    BOOLEAN     HasDirty;
    BOOLEAN     InPaint;
    uint32_t    BgColor;
    char        Title[48];
} APEX_USER_WND;

/* ---- Region API ---- */
void    GdiRgnSetEmpty(APEX_REGION *rgn);
void    GdiRgnSetRect(APEX_REGION *rgn, LONG l, LONG t, LONG r, LONG b);
BOOLEAN GdiRgnIsEmpty(const APEX_REGION *rgn);
BOOLEAN GdiRgnPtInRegion(const APEX_REGION *rgn, LONG x, LONG y);
BOOLEAN GdiRgnIntersectRect(APEX_REGION *rgn, const GDI_RECT *clip);
BOOLEAN GdiRgnSubtractRect(APEX_REGION *rgn, const GDI_RECT *occluder);
BOOLEAN GdiRgnUnionRect(APEX_REGION *rgn, const GDI_RECT *add);
ULONG   GdiRgnAreaPixels(const APEX_REGION *rgn);

/* ---- Software Surface & Rasterizer API ---- */
APEX_SURFACE *GdiSurfCreate(ULONG width, ULONG height);
NTSTATUS      GdiSurfWrap(APEX_SURFACE *surf, uint32_t *pixels, ULONG width, ULONG height, ULONG stride_px);
void          GdiSurfAddRef(APEX_SURFACE *surf);
void          GdiSurfRelease(APEX_SURFACE *surf);

NTSTATUS GdiSurfFillRect(APEX_SURFACE *dst, const GDI_RECT *rc, uint32_t color, const APEX_REGION *clip);
NTSTATUS GdiSurfBitBlt(APEX_SURFACE *dst, LONG dx, LONG dy, LONG w, LONG h,
                       const APEX_SURFACE *src, LONG sx, LONG sy,
                       ULONG rop3, uint32_t pat_color, const APEX_REGION *clip);
NTSTATUS GdiSurfStretchBlt(APEX_SURFACE *dst, LONG dx, LONG dy, LONG dw, LONG dh,
                           const APEX_SURFACE *src, LONG sx, LONG sy, LONG sw, LONG sh,
                           const APEX_REGION *clip);
NTSTATUS GdiSurfAlphaBlend(APEX_SURFACE *dst, LONG dx, LONG dy, LONG w, LONG h,
                           const APEX_SURFACE *src, LONG sx, LONG sy,
                           uint8_t const_alpha, const APEX_REGION *clip);
NTSTATUS GdiSurfDrawLine(APEX_SURFACE *dst, LONG x0, LONG y0, LONG x1, LONG y1,
                         uint32_t color, const APEX_REGION *clip);
uint32_t GdiSurfCrc32(const APEX_SURFACE *surf);

/* ---- Dirty-Rect Tracker & Presentation ---- */
void     GdiDirtyReset(APEX_DIRTY_TRACKER *dt);
void     GdiDirtyAddRect(APEX_DIRTY_TRACKER *dt, const GDI_RECT *rc, ULONG max_w, ULONG max_h);
ULONG    GdiDirtyPresent(APEX_DIRTY_TRACKER *dt, APEX_SURFACE *fb_dst, const APEX_SURFACE *back_src);

/* ---- Display Mode Validation ---- */
ULONG    VideoEnumerateModes(APEX_DISPLAY_MODE_DESC *out_modes, ULONG max_modes);
NTSTATUS VideoValidateMode(ULONG width, ULONG height, ULONG bpp, SIZE_T vram_bytes);

/* ---- USER Window Manager & Message Queue API ---- */
void     UserWmInit(ULONG screen_w, ULONG screen_h);
ULONG    UserWmCreateWindow(ULONG parent_hwnd, const char *title, ULONG style,
                            LONG x, LONG y, LONG w, LONG h, uint32_t bg_color);
BOOLEAN  UserWmDestroyWindow(ULONG hwnd);
BOOLEAN  UserWmShowWindow(ULONG hwnd, BOOLEAN visible);
BOOLEAN  UserWmMoveWindow(ULONG hwnd, LONG x, LONG y, LONG w, LONG h);
BOOLEAN  UserWmBringToTop(ULONG hwnd);
const APEX_USER_WND *UserWmGetWindow(ULONG hwnd);
ULONG    UserWmGetWindowCount(void);

BOOLEAN  UserWmComputeVisibleRegion(ULONG hwnd, APEX_REGION *out_rgn);
ULONG    UserWmHitTest(LONG x, LONG y);
ULONG    UserWmSetFocus(ULONG hwnd);
ULONG    UserWmGetFocus(void);
ULONG    UserWmSetCapture(ULONG hwnd);
BOOLEAN  UserWmReleaseCapture(void);
ULONG    UserWmGetCapture(void);

BOOLEAN  UserWmInvalidateRect(ULONG hwnd, const GDI_RECT *opt_rect);
BOOLEAN  UserWmBeginPaint(ULONG hwnd, USER_PAINTSTRUCT *out_ps);
BOOLEAN  UserWmEndPaint(ULONG hwnd);

BOOLEAN  UserWmPostMessage(ULONG hwnd, ULONG msg, uint64_t wparam, int64_t lparam);
BOOLEAN  UserWmPeekMessage(APEX_USER_MSG *out_msg, BOOLEAN remove_msg);
BOOLEAN  UserWmPeekMessageForHwnd(ULONG hwnd_filter, APEX_USER_MSG *out_msg, BOOLEAN remove_msg);
ULONG    UserWmGetQueueCount(void);
ULONG    UserWmDispatchMouse(ULONG msg, LONG x, LONG y);
ULONG    UserWmCompositeToSurface(APEX_SURFACE *target, APEX_DIRTY_TRACKER *dirty);

/* ---- M33 Live Kernel Self-Test ---- */
NTSTATUS M33RunKernelSelfTest(void);

#endif /* APEX_GDI_USER_H */
