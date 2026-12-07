/*
 * Apex OS — Clean-Room Ring 3 PE32+ GDI32.DLL (Milestones 20/26)
 *
 * Strictly stateless Win64 GDI client (2 PE sections: .text + .edata)
 * backed by Shadow SSDT64 tracked brush, DC, bitmap/DIB, and region
 * handles (0x100E..0x101B). Converts Win32 COLORREF (0x00BBGGRR) to
 * framebuffer XRGB8888 (0xFFRRGGBB).
 */
#include <stdint.h>
#include <stddef.h>

#define G32_SYSCALL_END_PAINT          0x100EULL
#define G32_SYSCALL_CREATE_SOLID_BRUSH 0x100FULL
#define G32_SYSCALL_DELETE_OBJECT      0x1010ULL
#define G32_SYSCALL_FILL_RECT          0x1011ULL
#define G32_SYSCALL_TEXT_OUT           0x1012ULL
#define G32_SYSCALL_SET_DC_STATE       0x1013ULL
#define G32_SYSCALL_QUERY_STATS        0x1015ULL
#define G32_SYSCALL_CREATE_MEM_DC      0x1017ULL
#define G32_SYSCALL_CREATE_BITMAP      0x1018ULL
#define G32_SYSCALL_BITBLT             0x1019ULL
#define G32_SYSCALL_CLIP_OP            0x101AULL
#define G32_SYSCALL_TEXT_EXTENT        0x101BULL

#define G32_STOCK_BASE                 0x6F00ULL
#define G32_PROP_TEXT_COLOR            0ULL
#define G32_PROP_BK_COLOR              1ULL
#define G32_PROP_BK_MODE               2ULL
#define G32_PROP_SELECT_OBJ            3ULL

#define G32_BMP_FLAG_DIB               0x00000001U
#define G32_CLIP_OP_CREATE_RECT_RGN    0ULL
#define G32_CLIP_OP_SELECT_RGN         1ULL
#define G32_CLIP_OP_INTERSECT_RECT     2ULL
#define G32_CLIP_OP_GET_CLIP_BOX       3ULL

#define G32_PATCOPY                    0x00F00021U
#define G32_BLACKNESS                  0x00000042U
#define G32_WHITENESS                  0x00FF0062U

#define G32_BI_RGB                     0U
#define G32_DIB_RGB_COLORS             0U

typedef struct _G32_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} G32_GUI_STATS;

typedef struct _G32_RECT {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} G32_RECT;

typedef struct _G32_SIZE {
    int32_t cx;
    int32_t cy;
} G32_SIZE;

typedef struct _G32_BITMAPINFOHEADER {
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
} G32_BITMAPINFOHEADER;

typedef struct _G32_CREATE_BMP_REQ {
    int32_t  Width;
    int32_t  Height;
    uint32_t Bpp;
    uint32_t Flags;
} G32_CREATE_BMP_REQ;

typedef struct _G32_BITBLT_REQ {
    uint64_t DstDc;
    int32_t  DstX;
    int32_t  DstY;
    int32_t  W;
    int32_t  H;
    uint64_t SrcDc;
    int32_t  SrcX;
    int32_t  SrcY;
    uint32_t Rop;
    uint32_t Pad;
} G32_BITBLT_REQ;

_Static_assert(sizeof(G32_BITMAPINFOHEADER) == 40U, "BITMAPINFOHEADER size");
_Static_assert(sizeof(G32_RECT) == 16U, "G32_RECT size");
_Static_assert(sizeof(G32_SIZE) == 8U, "G32_SIZE size");
_Static_assert(sizeof(G32_CREATE_BMP_REQ) == 16U, "G32_CREATE_BMP_REQ size");
_Static_assert(sizeof(G32_BITBLT_REQ) == 48U, "G32_BITBLT_REQ size");

static inline int32_t g32_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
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

static inline uint32_t colorref_to_argb(uint32_t cr) {
    uint32_t r =  cr        & 0xFFU;
    uint32_t g = (cr >> 8)  & 0xFFU;
    uint32_t b = (cr >> 16) & 0xFFU;
    return 0xFF000000U | (r << 16) | (g << 8) | b;
}

static inline uint32_t argb_to_colorref(uint32_t argb) {
    uint32_t r = (argb >> 16) & 0xFFU;
    uint32_t g = (argb >> 8)  & 0xFFU;
    uint32_t b =  argb        & 0xFFU;
    return (b << 16) | (g << 8) | r;
}

__attribute__((section(".text.entry"), ms_abi))
int32_t DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}

__attribute__((ms_abi))
void *CreateSolidBrush(uint32_t crColor) {
    uint64_t h = 0ULL;
    uint32_t argb = colorref_to_argb(crColor);
    int32_t st = g32_syscall4(G32_SYSCALL_CREATE_SOLID_BRUSH,
                              (uint64_t)argb, (uint64_t)(uintptr_t)&h, 0ULL, 0ULL);
    if (st < 0 || h == 0ULL) return NULL;
    return (void *)(uintptr_t)h;
}

__attribute__((ms_abi))
int32_t DeleteObject(void *hObject) {
    if (!hObject) return 0;
    int32_t st = g32_syscall4(G32_SYSCALL_DELETE_OBJECT, (uint64_t)(uintptr_t)hObject, 0ULL, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
void *GetStockObject(int32_t i) {
    if (i >= 0 && i <= 5) {
        return (void *)(uintptr_t)(G32_STOCK_BASE + (uint64_t)i);
    }
    return NULL;
}

__attribute__((ms_abi))
void *SelectObject(void *hdc, void *hObj) {
    if (!hdc || !hObj) return NULL;
    uint64_t prev = 0ULL;
    int32_t st = g32_syscall4(G32_SYSCALL_SET_DC_STATE,
                              (uint64_t)(uintptr_t)hdc,
                              G32_PROP_SELECT_OBJ,
                              (uint64_t)(uintptr_t)hObj,
                              (uint64_t)(uintptr_t)&prev);
    if (st < 0) return NULL;
    return (void *)(uintptr_t)prev;
}

__attribute__((ms_abi))
uint32_t SetTextColor(void *hdc, uint32_t crColor) {
    if (!hdc) return 0xFFFFFFFFU;
    uint64_t prev = 0ULL;
    int32_t st = g32_syscall4(G32_SYSCALL_SET_DC_STATE,
                              (uint64_t)(uintptr_t)hdc,
                              G32_PROP_TEXT_COLOR,
                              (uint64_t)colorref_to_argb(crColor),
                              (uint64_t)(uintptr_t)&prev);
    if (st < 0) return 0xFFFFFFFFU;
    return argb_to_colorref((uint32_t)prev);
}

__attribute__((ms_abi))
uint32_t SetBkColor(void *hdc, uint32_t crColor) {
    if (!hdc) return 0xFFFFFFFFU;
    uint64_t prev = 0ULL;
    int32_t st = g32_syscall4(G32_SYSCALL_SET_DC_STATE,
                              (uint64_t)(uintptr_t)hdc,
                              G32_PROP_BK_COLOR,
                              (uint64_t)colorref_to_argb(crColor),
                              (uint64_t)(uintptr_t)&prev);
    if (st < 0) return 0xFFFFFFFFU;
    return argb_to_colorref((uint32_t)prev);
}

__attribute__((ms_abi))
int32_t SetBkMode(void *hdc, int32_t mode) {
    if (!hdc || (mode != 1 && mode != 2)) return 0;
    uint64_t prev = 0ULL;
    int32_t st = g32_syscall4(G32_SYSCALL_SET_DC_STATE,
                              (uint64_t)(uintptr_t)hdc,
                              G32_PROP_BK_MODE,
                              (uint64_t)(uint32_t)mode,
                              (uint64_t)(uintptr_t)&prev);
    if (st < 0) return 0;
    return (int32_t)prev;
}

__attribute__((ms_abi))
int32_t TextOutW(void *hdc, int32_t x, int32_t y, const uint16_t *lpString, int32_t c) {
    if (!hdc || !lpString || c <= 0) return 0;
    char buf[128];
    int32_t n = (c > 127) ? 127 : c;
    for (int32_t i = 0; i < n; ++i) {
        uint16_t wc = lpString[i];
        buf[i] = (wc >= 0x20U && wc <= 0x7EU) ? (char)wc : '?';
    }
    buf[n] = '\0';
    uint64_t packed = ((uint64_t)(uint32_t)y << 32) | (uint64_t)(uint32_t)x;
    int32_t st = g32_syscall4(G32_SYSCALL_TEXT_OUT,
                              (uint64_t)(uintptr_t)hdc,
                              packed,
                              (uint64_t)(uintptr_t)buf,
                              (uint64_t)(uint32_t)n);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t TextOutA(void *hdc, int32_t x, int32_t y, const char *lpString, int32_t c) {
    if (!hdc || !lpString || c <= 0) return 0;
    int32_t n = (c > 127) ? 127 : c;
    uint64_t packed = ((uint64_t)(uint32_t)y << 32) | (uint64_t)(uint32_t)x;
    int32_t st = g32_syscall4(G32_SYSCALL_TEXT_OUT,
                              (uint64_t)(uintptr_t)hdc,
                              packed,
                              (uint64_t)(uintptr_t)lpString,
                              (uint64_t)(uint32_t)n);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t PatBlt(void *hdc, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rop) {
    if (!hdc || w <= 0 || h <= 0) return 0;
    int32_t rc[4];
    rc[0] = x;
    rc[1] = y;
    rc[2] = x + w;
    rc[3] = y + h;
    uint64_t hb = 0ULL; /* use selected DC brush */
    if (rop == G32_BLACKNESS) hb = G32_STOCK_BASE + 4ULL;
    else if (rop == G32_WHITENESS) hb = G32_STOCK_BASE + 0ULL;
    else if (rop != G32_PATCOPY) return 0;
    int32_t st = g32_syscall4(G32_SYSCALL_FILL_RECT,
                              (uint64_t)(uintptr_t)hdc,
                              (uint64_t)(uintptr_t)rc,
                              hb, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t Rectangle(void *hdc, int32_t left, int32_t top, int32_t right, int32_t bottom) {
    if (!hdc || right <= left || bottom <= top) return 0;
    int32_t rc[4];
    rc[0] = left; rc[1] = top; rc[2] = right; rc[3] = bottom;
    if (g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc,
                     (uint64_t)(uintptr_t)rc, 0ULL, 0ULL) < 0) return 0;
    uint64_t blk = G32_STOCK_BASE + 4ULL;
    rc[0] = left; rc[1] = top; rc[2] = right; rc[3] = top + 1;
    (void)g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc, (uint64_t)(uintptr_t)rc, blk, 0ULL);
    rc[0] = left; rc[1] = bottom - 1; rc[2] = right; rc[3] = bottom;
    (void)g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc, (uint64_t)(uintptr_t)rc, blk, 0ULL);
    rc[0] = left; rc[1] = top; rc[2] = left + 1; rc[3] = bottom;
    (void)g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc, (uint64_t)(uintptr_t)rc, blk, 0ULL);
    rc[0] = right - 1; rc[1] = top; rc[2] = right; rc[3] = bottom;
    (void)g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc, (uint64_t)(uintptr_t)rc, blk, 0ULL);
    return 1;
}

__attribute__((ms_abi))
int32_t GetDeviceCaps(void *hdc, int32_t index) {
    (void)hdc;
    G32_GUI_STATS s;
    s.ScreenWidth = 800U;
    s.ScreenHeight = 600U;
    (void)g32_syscall4(G32_SYSCALL_QUERY_STATS, (uint64_t)(uintptr_t)&s, 0ULL, 0ULL, 0ULL);
    if (index == 8)  return (int32_t)s.ScreenWidth;  /* HORZRES */
    if (index == 10) return (int32_t)s.ScreenHeight; /* VERTRES */
    if (index == 12) return 32;                      /* BITSPIXEL */
    if (index == 88) return 96;                      /* LOGPIXELSX */
    if (index == 90) return 96;                      /* LOGPIXELSY */
    return 0;
}

/* Milestone 26: Offscreen Memory DCs, Bitmaps/DIBs, BitBlt, Clipping & Text Extent */

__attribute__((ms_abi))
void *CreateCompatibleDC(void *hdc) {
    uint64_t out_hdc = 0ULL;
    int32_t st = g32_syscall4(G32_SYSCALL_CREATE_MEM_DC,
                              (uint64_t)(uintptr_t)hdc,
                              (uint64_t)(uintptr_t)&out_hdc, 0ULL, 0ULL);
    if (st < 0 || out_hdc == 0ULL) return NULL;
    return (void *)(uintptr_t)out_hdc;
}

__attribute__((ms_abi))
int32_t DeleteDC(void *hdc) {
    if (!hdc) return 0;
    /* a1 = 1ULL requires a memory DC; window DCs must use EndPaint/ReleaseDC */
    int32_t st = g32_syscall4(G32_SYSCALL_END_PAINT,
                              (uint64_t)(uintptr_t)hdc, 1ULL, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
void *CreateCompatibleBitmap(void *hdc, int32_t cx, int32_t cy) {
    if (!hdc || cx <= 0 || cy <= 0 || cx > 1024 || cy > 1024) return NULL;
    G32_CREATE_BMP_REQ req;
    req.Width  = cx;
    req.Height = cy;
    req.Bpp    = 32U;
    req.Flags  = 0U; /* top-down 32-bpp compatible bitmap */
    uint64_t hbm = 0ULL;
    int32_t st = g32_syscall4(G32_SYSCALL_CREATE_BITMAP,
                              (uint64_t)(uintptr_t)&req,
                              (uint64_t)(uintptr_t)&hbm,
                              0ULL,
                              (uint64_t)(uintptr_t)hdc);
    if (st < 0 || hbm == 0ULL) return NULL;
    return (void *)(uintptr_t)hbm;
}

__attribute__((ms_abi))
void *CreateDIBSection(void *hdc, const void *pbmi, uint32_t usage,
                       void **ppvBits, void *hSection, uint32_t offset) {
    if (ppvBits) *ppvBits = NULL;
    if (!pbmi || usage != G32_DIB_RGB_COLORS || hSection != NULL || offset != 0U) {
        return NULL;
    }
    const G32_BITMAPINFOHEADER *hdr = (const G32_BITMAPINFOHEADER *)pbmi;
    if (hdr->biSize < 40U || hdr->biPlanes != 1U || hdr->biBitCount != 32U ||
        hdr->biCompression != G32_BI_RGB) {
        return NULL;
    }
    if (hdr->biWidth < 1 || hdr->biWidth > 1024 ||
        hdr->biHeight == 0 || hdr->biHeight == (int32_t)0x80000000U) {
        return NULL;
    }
    int64_t ah = (hdr->biHeight < 0) ? -(int64_t)hdr->biHeight : (int64_t)hdr->biHeight;
    if (ah < 1 || ah > 1024) return NULL;

    G32_CREATE_BMP_REQ req;
    req.Width  = hdr->biWidth;
    req.Height = hdr->biHeight;
    req.Bpp    = 32U;
    req.Flags  = G32_BMP_FLAG_DIB;
    uint64_t hbm = 0ULL;
    uint64_t bits_va = 0ULL;
    int32_t st = g32_syscall4(G32_SYSCALL_CREATE_BITMAP,
                              (uint64_t)(uintptr_t)&req,
                              (uint64_t)(uintptr_t)&hbm,
                              (uint64_t)(uintptr_t)&bits_va,
                              (uint64_t)(uintptr_t)hdc);
    if (st < 0 || hbm == 0ULL || bits_va == 0ULL) return NULL;
    if (ppvBits) *ppvBits = (void *)(uintptr_t)bits_va;
    return (void *)(uintptr_t)hbm;
}

__attribute__((ms_abi))
int32_t BitBlt(void *hdcDest, int32_t x, int32_t y, int32_t cx, int32_t cy,
               void *hdcSrc, int32_t x1, int32_t y1, uint32_t rop) {
    if (!hdcDest || cx <= 0 || cy <= 0) return 0;
    G32_BITBLT_REQ req;
    req.DstDc = (uint64_t)(uintptr_t)hdcDest;
    req.DstX  = x;
    req.DstY  = y;
    req.W     = cx;
    req.H     = cy;
    req.SrcDc = (uint64_t)(uintptr_t)hdcSrc;
    req.SrcX  = x1;
    req.SrcY  = y1;
    req.Rop   = rop;
    req.Pad   = 0U;
    int32_t st = g32_syscall4(G32_SYSCALL_BITBLT,
                              (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
void *CreateRectRgn(int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    int32_t rc[4];
    rc[0] = x1; rc[1] = y1; rc[2] = x2; rc[3] = y2;
    uint64_t hrgn = 0ULL;
    int32_t st = g32_syscall4(G32_SYSCALL_CLIP_OP,
                              G32_CLIP_OP_CREATE_RECT_RGN,
                              (uint64_t)(uintptr_t)rc,
                              (uint64_t)(uintptr_t)&hrgn,
                              0ULL);
    if (st < 0 || hrgn == 0ULL) return NULL;
    return (void *)(uintptr_t)hrgn;
}

__attribute__((ms_abi))
int32_t SelectClipRgn(void *hdc, void *hrgn) {
    if (!hdc) return 0;
    uint32_t rtype = 0U;
    int32_t st = g32_syscall4(G32_SYSCALL_CLIP_OP,
                              G32_CLIP_OP_SELECT_RGN,
                              (uint64_t)(uintptr_t)hdc,
                              (uint64_t)(uintptr_t)hrgn,
                              (uint64_t)(uintptr_t)&rtype);
    return (st == 0) ? (int32_t)rtype : 0;
}

__attribute__((ms_abi))
int32_t IntersectClipRect(void *hdc, int32_t left, int32_t top, int32_t right, int32_t bottom) {
    if (!hdc) return 0;
    int32_t rc[4];
    rc[0] = left; rc[1] = top; rc[2] = right; rc[3] = bottom;
    uint32_t rtype = 0U;
    int32_t st = g32_syscall4(G32_SYSCALL_CLIP_OP,
                              G32_CLIP_OP_INTERSECT_RECT,
                              (uint64_t)(uintptr_t)hdc,
                              (uint64_t)(uintptr_t)rc,
                              (uint64_t)(uintptr_t)&rtype);
    return (st == 0) ? (int32_t)rtype : 0;
}

__attribute__((ms_abi))
int32_t GetClipBox(void *hdc, G32_RECT *lprect) {
    if (!hdc || !lprect) return 0;
    uint32_t rtype = 0U;
    int32_t st = g32_syscall4(G32_SYSCALL_CLIP_OP,
                              G32_CLIP_OP_GET_CLIP_BOX,
                              (uint64_t)(uintptr_t)hdc,
                              (uint64_t)(uintptr_t)lprect,
                              (uint64_t)(uintptr_t)&rtype);
    return (st == 0) ? (int32_t)rtype : 0;
}

__attribute__((ms_abi))
int32_t GetTextExtentPoint32W(void *hdc, const uint16_t *lpString, int32_t c, G32_SIZE *psizl) {
    if (!hdc || !psizl || c < 0 || (c > 0 && !lpString)) return 0;
    char buf[128];
    int32_t n = (c > 127) ? 127 : c;
    for (int32_t i = 0; i < n; ++i) {
        uint16_t wc = lpString[i];
        buf[i] = (wc >= 0x20U && wc <= 0x7EU) ? (char)wc : '?';
    }
    buf[n] = '\0';
    int32_t sz[2];
    sz[0] = 0; sz[1] = 0;
    int32_t st = g32_syscall4(G32_SYSCALL_TEXT_EXTENT,
                              (uint64_t)(uintptr_t)hdc,
                              (uint64_t)(uintptr_t)buf,
                              (uint64_t)(uint32_t)n,
                              (uint64_t)(uintptr_t)sz);
    if (st < 0) return 0;
    psizl->cx = sz[0];
    psizl->cy = sz[1];
    return 1;
}
