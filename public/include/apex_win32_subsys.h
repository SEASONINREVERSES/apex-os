#ifndef APEX_WIN32_SUBSYS_H
#define APEX_WIN32_SUBSYS_H

#include "apex_types.h"
#include "apex_k32.h"

/* Win32 USER / GDI Handle Types */
typedef ULONG   APEX_ATOM;
typedef ULONG   APEX_HWND;
typedef ULONG   APEX_HDC;
typedef ULONG   APEX_HGDIOBJ;
typedef intptr_t APEX_LRESULT;

/* Standard Win32 Messages (extends apex_win32k.h) */
#define APEX_WM_NULL            0x0000U
#define APEX_WM_CREATE          0x0001U
#define APEX_WM_DESTROY         0x0002U
#define APEX_WM_PAINT           0x000FU
#define APEX_WM_CLOSE           0x0010U
#define APEX_WM_QUIT            0x0012U
#define APEX_WM_KEYDOWN         0x0100U
#define APEX_WM_CHAR            0x0102U
#define APEX_WM_MOUSEMOVE       0x0200U
#define APEX_WM_LBUTTONDOWN     0x0201U
#define APEX_WM_LBUTTONUP       0x0202U

/* PeekMessage Flags */
#define APEX_PM_NOREMOVE        0x0000U
#define APEX_PM_REMOVE          0x0001U

/* GDI Raster Operations & Device Caps (required by Qt 5.15 qwindows.dll) */
#define APEX_SRCCOPY            0x00CC0020U
#define APEX_LOGPIXELSX         88U
#define APEX_LOGPIXELSY         90U
#define APEX_BITSPIXEL          12U
#define APEX_HORZRES            8U
#define APEX_VERTRES            10U
#define APEX_PLANES             14U

/* Limits */
#define APEX_U32_MAX_CLASSES    32U
#define APEX_U32_MAX_WINDOWS    32U
#define APEX_U32_MSG_QUEUE_CAP  64U
#define APEX_GDI_MAX_DCS        32U
#define APEX_GDI_MAX_DIBS       32U

typedef APEX_LRESULT (*APEX_WNDPROC)(APEX_HWND hwnd, ULONG msg, uintptr_t wparam, intptr_t lparam);

typedef struct _APEX_WNDCLASSEXW {
    ULONG          CbSize;
    ULONG          Style;
    APEX_WNDPROC   LpfnWndProc;
    uintptr_t      HInstance;
    APEX_HGDIOBJ   HbrBackground;
    const uint16_t *LpszClassName;
} APEX_WNDCLASSEXW;

typedef struct _APEX_MSGW {
    APEX_HWND hwnd;
    ULONG     message;
    uintptr_t wParam;
    intptr_t  lParam;
    ULONG     time;
    LONG      ptX;
    LONG      ptY;
} APEX_MSGW;

typedef struct _APEX_RECT {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
} APEX_RECT;

typedef struct _APEX_BITMAPINFOHEADER {
    ULONG    biSize;
    LONG     biWidth;
    LONG     biHeight;     /* Negative = top-down 32-bpp DIB (Qt5 default) */
    uint16_t biPlanes;
    uint16_t biBitCount;
    ULONG    biCompression;
    ULONG    biSizeImage;
} APEX_BITMAPINFOHEADER;

/* Initialization */
void         Win32SubsysInitialize(void);

/* USER32 Window Class, Window Lifecycle & Message Loop */
APEX_ATOM    U32RegisterClassExW(const APEX_WNDCLASSEXW *wc);
APEX_HWND    U32CreateWindowExW(ULONG ex_style,
                                const uint16_t *class_name,
                                const uint16_t *window_title,
                                ULONG style,
                                LONG x, LONG y, LONG w, LONG h,
                                APEX_HWND parent,
                                uintptr_t instance,
                                void *create_param);
BOOLEAN      U32DestroyWindow(APEX_HWND hwnd);
BOOLEAN      U32GetClientRect(APEX_HWND hwnd, APEX_RECT *out_rect);
BOOLEAN      U32PostMessageW(APEX_HWND hwnd, ULONG msg, uintptr_t wparam, intptr_t lparam);
APEX_LRESULT U32SendMessageW(APEX_HWND hwnd, ULONG msg, uintptr_t wparam, intptr_t lparam);
BOOLEAN      U32PeekMessageW(APEX_MSGW *out_msg, APEX_HWND filter_hwnd, ULONG flags);
APEX_LRESULT U32DispatchMessageW(const APEX_MSGW *msg);
APEX_LRESULT U32DefWindowProcW(APEX_HWND hwnd, ULONG msg, uintptr_t wparam, intptr_t lparam);
void         U32PostQuitMessage(int32_t exit_code);
APEX_HDC     U32GetDC(APEX_HWND hwnd);
BOOLEAN      U32ReleaseDC(APEX_HWND hwnd, APEX_HDC hdc);

/* GDI32 Software Rasterizer & DIB Backing Store (Qt 5.15 qwindows.dll surface) */
APEX_HDC     GdiCreateCompatibleDC(APEX_HDC hdc);
BOOLEAN      GdiDeleteDC(APEX_HDC hdc);
APEX_HGDIOBJ GdiCreateDIBSection(APEX_HDC hdc,
                                 const APEX_BITMAPINFOHEADER *bmi,
                                 void **out_bits);
APEX_HGDIOBJ GdiSelectObject(APEX_HDC hdc, APEX_HGDIOBJ obj);
BOOLEAN      GdiDeleteObject(APEX_HGDIOBJ obj);
BOOLEAN      GdiBitBlt(APEX_HDC dst_dc, LONG dx, LONG dy, LONG w, LONG h,
                       APEX_HDC src_dc, LONG sx, LONG sy, ULONG rop);
int32_t      GdiGetDeviceCaps(APEX_HDC hdc, ULONG index);

#endif /* APEX_WIN32_SUBSYS_H */
