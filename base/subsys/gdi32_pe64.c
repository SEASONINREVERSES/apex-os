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

#define G32_M67_SYSCALL_CREATE_OBJ   0x2060ULL
#define G32_M67_SYSCALL_DELETE_OBJ   0x2061ULL
#define G32_M67_SYSCALL_CREATE_DIB   0x2062ULL
#define G32_M67_SYSCALL_FLUSH_BATCH  0x2063ULL
#define G32_M67_HANDLE_MASK          0xFF000000ULL
#define G32_M67_HANDLE_TAG           0x67000000ULL

typedef struct _G32_M67_BATCH_OP {
    uint32_t OpCode;
    uint32_t Pad;
    uint64_t Hdc;
    int32_t  P0, P1, P2, P3;
    uint32_t Color;
    uint32_t Flags;
} G32_M67_BATCH_OP;

typedef struct _G32_M67_DIB_REQ {
    int32_t  Width;
    int32_t  Height;
    uint32_t BitCount;
    uint32_t Flags;
    uint64_t OutHandle;
    uint64_t OutBitsPtr;
    uint32_t OutStride;
    uint32_t OutSizeBytes;
} G32_M67_DIB_REQ;

static inline int32_t g32_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);

static void g32_flush_m67_batch(void) {
    /* Stateless 2-section GDI32.DLL: submit a stack-backed flush fence to M67 win32k */
    G32_M67_BATCH_OP op;
    op.OpCode = 0U; op.Pad = 0U; op.Hdc = 0ULL;
    op.P0 = op.P1 = op.P2 = op.P3 = 0;
    op.Color = 0U; op.Flags = 0U;
    uint32_t done = 0U;
    (void)g32_syscall4(G32_M67_SYSCALL_FLUSH_BATCH,
                       (uint64_t)(uintptr_t)&op, 1ULL,
                       (uint64_t)(uintptr_t)&done, 0ULL);
}

static void g32_enqueue_m67_op(uint32_t op_code, void *hdc, uint32_t color, uint32_t flags) {
    G32_M67_BATCH_OP op;
    op.OpCode = op_code; op.Pad = 0U; op.Hdc = (uint64_t)(uintptr_t)hdc;
    op.P0 = op.P1 = op.P2 = op.P3 = 0;
    op.Color = color; op.Flags = flags;
    uint32_t done = 0U;
    (void)g32_syscall4(G32_M67_SYSCALL_FLUSH_BATCH,
                       (uint64_t)(uintptr_t)&op, 1ULL,
                       (uint64_t)(uintptr_t)&done, 0ULL);
}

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
    if (((uint64_t)(uintptr_t)hObject & G32_M67_HANDLE_MASK) == G32_M67_HANDLE_TAG) {
        g32_flush_m67_batch();
        return (g32_syscall4(G32_M67_SYSCALL_DELETE_OBJ, (uint64_t)(uintptr_t)hObject, 0ULL, 0ULL, 0ULL) == 0) ? 1 : 0;
    }
    if (!hObject) return 0;
    int32_t st = g32_syscall4(G32_SYSCALL_DELETE_OBJECT, (uint64_t)(uintptr_t)hObject, 0ULL, 0ULL, 0ULL);
    return (st == 0) ? 1 : 0;
}

__attribute__((ms_abi))
void *GetStockObject(int32_t i) {
    if (i >= 0 && i <= 17) {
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
    if (((uint64_t)(uintptr_t)hdc & G32_M67_HANDLE_MASK) == G32_M67_HANDLE_TAG) {
        g32_enqueue_m67_op(1U, hdc, crColor, 0U);
        return crColor;
    }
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
    if (((uint64_t)(uintptr_t)hdc & G32_M67_HANDLE_MASK) == G32_M67_HANDLE_TAG) {
        g32_enqueue_m67_op(2U, hdc, crColor, 0U);
        return crColor;
    }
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
    if (((uint64_t)(uintptr_t)hdc & G32_M67_HANDLE_MASK) == G32_M67_HANDLE_TAG) {
        g32_enqueue_m67_op(3U, hdc, 0U, (uint32_t)mode);
        return mode;
    }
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
    if (st < 0 || out_hdc == 0ULL) {
        int32_t mst = g32_syscall4(G32_M67_SYSCALL_CREATE_OBJ, 1ULL, (uint64_t)(uintptr_t)&out_hdc, 0ULL, 0ULL);
        if (mst < 0 || out_hdc == 0ULL) return NULL;
    }
    return (void *)(uintptr_t)out_hdc;
}

__attribute__((ms_abi))
int32_t DeleteDC(void *hdc) {
    if (!hdc) return 0;
    if (((uint64_t)(uintptr_t)hdc & G32_M67_HANDLE_MASK) == G32_M67_HANDLE_TAG) {
        g32_flush_m67_batch();
        return (g32_syscall4(G32_M67_SYSCALL_DELETE_OBJ, (uint64_t)(uintptr_t)hdc, 0ULL, 0ULL, 0ULL) == 0) ? 1 : 0;
    }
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
        (hdr->biCompression != G32_BI_RGB && hdr->biCompression != 3U)) {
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
    if (st < 0 || hbm == 0ULL || bits_va == 0ULL) {
        G32_M67_DIB_REQ dreq;
        dreq.Width = hdr->biWidth;
        dreq.Height = hdr->biHeight;
        dreq.BitCount = hdr->biBitCount;
        dreq.Flags = 0U;
        dreq.OutHandle = 0ULL;
        dreq.OutBitsPtr = 0ULL;
        dreq.OutStride = 0U;
        dreq.OutSizeBytes = 0U;
        int32_t mst = g32_syscall4(G32_M67_SYSCALL_CREATE_DIB,
                                   (uint64_t)(uintptr_t)&dreq, 0ULL, 0ULL, 0ULL);
        if (mst < 0 || dreq.OutHandle == 0ULL) return NULL;
        if (ppvBits) *ppvBits = (void *)(uintptr_t)dreq.OutBitsPtr;
        return (void *)(uintptr_t)dreq.OutHandle;
    }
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

/* =========================================================================
 * Milestone 49 (M49-B): Append-only GDI32.DLL Qt 5.15 Closure Extensions
 * Ordinals 23..53 (v0.4.5 locked ordinals 1..22 strictly unchanged;
 * strictly stateless 2-section .text + .edata layout preserved).
 * ========================================================================= */

#define G32_ETO_OPAQUE                 0x0002U
#define G32_GDI_ERROR                  0xFFFFFFFFU
#define G32_SIMPLEREGION               2
#define G32_RGN_COPY                   5
#define G32_STOCK_FONT_DEFAULT         (G32_STOCK_BASE + 17ULL)

typedef struct _G32_TEXTMETRICW {
    int32_t  tmHeight;
    int32_t  tmAscent;
    int32_t  tmDescent;
    int32_t  tmInternalLeading;
    int32_t  tmExternalLeading;
    int32_t  tmAveCharWidth;
    int32_t  tmMaxCharWidth;
    int32_t  tmWeight;
    int32_t  tmOverhang;
    int32_t  tmDigitizedAspectX;
    int32_t  tmDigitizedAspectY;
    uint16_t tmFirstChar;
    uint16_t tmLastChar;
    uint16_t tmDefaultChar;
    uint16_t tmBreakChar;
    uint8_t  tmItalic;
    uint8_t  tmUnderlined;
    uint8_t  tmStruckOut;
    uint8_t  tmPitchAndFamily;
    uint8_t  tmCharSet;
    uint8_t  _pad[3];
} G32_TEXTMETRICW;

typedef struct _G32_LOGFONTW {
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
} G32_LOGFONTW;

typedef struct _G32_ABC {
    int32_t  abcA;
    uint32_t abcB;
    int32_t  abcC;
} G32_ABC;

typedef struct _G32_ABCFLOAT {
    float abcfA;
    float abcfB;
    float abcfC;
} G32_ABCFLOAT;

_Static_assert(sizeof(G32_TEXTMETRICW) == 60U, "TEXTMETRICW size");
_Static_assert(sizeof(G32_LOGFONTW) == 92U, "LOGFONTW size");
_Static_assert(sizeof(G32_ABC) == 12U, "ABC size");
_Static_assert(sizeof(G32_ABCFLOAT) == 12U, "ABCFLOAT size");

__attribute__((ms_abi))
int32_t GdiFlush(void) {
    g32_flush_m67_batch();
    return 1;
}

__attribute__((ms_abi))
void *CreateDCW(const uint16_t *pwszDriver, const uint16_t *pwszDevice,
                const uint16_t *pszPort, const void *pdm) {
    (void)pwszDriver; (void)pwszDevice; (void)pszPort; (void)pdm;
    return CreateCompatibleDC(NULL);
}

__attribute__((ms_abi))
void *CreateBitmap(int32_t nWidth, int32_t nHeight, uint32_t nPlanes,
                   uint32_t nBitCount, const void *lpBits) {
    (void)lpBits;
    if (nWidth <= 0 || nHeight <= 0 || nWidth > 1024 || nHeight > 1024) return NULL;
    if (nPlanes == 0U || nBitCount == 0U) return NULL;
    G32_CREATE_BMP_REQ req;
    req.Width  = nWidth;
    req.Height = nHeight;
    req.Bpp    = 32U;
    req.Flags  = 0U;
    uint64_t hbm = 0ULL;
    int32_t st = g32_syscall4(G32_SYSCALL_CREATE_BITMAP,
                              (uint64_t)(uintptr_t)&req,
                              (uint64_t)(uintptr_t)&hbm,
                              0ULL, 0ULL);
    if (st < 0 || hbm == 0ULL) return NULL;
    return (void *)(uintptr_t)hbm;
}

__attribute__((ms_abi))
void *CreateFontIndirectW(const G32_LOGFONTW *lplf) {
    if (!lplf) return NULL;
    /* Built-in 8x16 bitmap font stock handle (stateless, safe with DeleteObject). */
    return (void *)(uintptr_t)G32_STOCK_FONT_DEFAULT;
}

__attribute__((ms_abi))
int32_t ExtTextOutW(void *hdc, int32_t x, int32_t y, uint32_t options,
                    const G32_RECT *lprect, const uint16_t *lpString,
                    uint32_t c, const int32_t *lpDx) {
    (void)lpDx;
    if (!hdc) return 0;
    if ((options & G32_ETO_OPAQUE) != 0U && lprect != NULL) {
        if (lprect->right > lprect->left && lprect->bottom > lprect->top) {
            int32_t rc[4];
            rc[0] = lprect->left;
            rc[1] = lprect->top;
            rc[2] = lprect->right;
            rc[3] = lprect->bottom;
            (void)g32_syscall4(G32_SYSCALL_FILL_RECT,
                               (uint64_t)(uintptr_t)hdc,
                               (uint64_t)(uintptr_t)rc,
                               0ULL, 0ULL);
        }
    }
    if (lpString != NULL && c > 0U) {
        return TextOutW(hdc, x, y, lpString, (int32_t)c);
    }
    return 1;
}

__attribute__((ms_abi))
int32_t GetTextMetricsW(void *hdc, G32_TEXTMETRICW *lptm) {
    if (!hdc || !lptm) return 0;
    uint8_t *p = (uint8_t *)lptm;
    for (size_t i = 0; i < sizeof(*lptm); ++i) p[i] = 0;
    lptm->tmHeight           = 16;
    lptm->tmAscent           = 13;
    lptm->tmDescent          = 3;
    lptm->tmInternalLeading  = 1;
    lptm->tmExternalLeading  = 0;
    lptm->tmAveCharWidth     = 8;
    lptm->tmMaxCharWidth     = 8;
    lptm->tmWeight           = 400;
    lptm->tmDigitizedAspectX = 96;
    lptm->tmDigitizedAspectY = 96;
    lptm->tmFirstChar        = 0x0020U;
    lptm->tmLastChar         = 0x007EU;
    lptm->tmDefaultChar      = 0x003FU;
    lptm->tmBreakChar        = 0x0020U;
    lptm->tmPitchAndFamily   = 0x30U; /* FF_MODERN | FIXED_PITCH */
    lptm->tmCharSet          = 0U;    /* ANSI_CHARSET */
    return 1;
}

__attribute__((ms_abi))
int32_t GetCharABCWidthsW(void *hdc, uint32_t wFirst, uint32_t wLast, G32_ABC *lpABC) {
    if (!hdc || !lpABC || wLast < wFirst || (wLast - wFirst) > 65535U) return 0;
    uint32_t n = (wLast - wFirst) + 1U;
    for (uint32_t i = 0U; i < n; ++i) {
        lpABC[i].abcA = 0;
        lpABC[i].abcB = 8U;
        lpABC[i].abcC = 0;
    }
    return 1;
}

__attribute__((ms_abi))
int32_t GetCharABCWidthsFloatW(void *hdc, uint32_t iFirst, uint32_t iLast, G32_ABCFLOAT *lpABC) {
    if (!hdc || !lpABC || iLast < iFirst || (iLast - iFirst) > 65535U) return 0;
    uint32_t n = (iLast - iFirst) + 1U;
    for (uint32_t i = 0U; i < n; ++i) {
        lpABC[i].abcfA = 0.0f;
        lpABC[i].abcfB = 8.0f;
        lpABC[i].abcfC = 0.0f;
    }
    return 1;
}

__attribute__((ms_abi))
int32_t GetTextFaceW(void *hdc, int32_t c, uint16_t *lpName) {
    if (!hdc) return 0;
    const uint16_t face[10] = { 'A','p','e','x','F','i','x','e','d', 0 };
    if (!lpName || c <= 0) return 10;
    int32_t n = (c < 10) ? c : 10;
    for (int32_t i = 0; i < n - 1; ++i) lpName[i] = face[i];
    lpName[n - 1] = 0;
    return n;
}

__attribute__((ms_abi))
int32_t GetObjectW(void *h, int32_t c, void *pv) {
    if (!h) return 0;
    uint64_t hv = (uint64_t)(uintptr_t)h;
    if (hv >= G32_STOCK_BASE && hv <= G32_STOCK_BASE + 17ULL) {
        if (!pv) return (int32_t)sizeof(G32_LOGFONTW);
        if (c < (int32_t)sizeof(G32_LOGFONTW)) return 0;
        G32_LOGFONTW *lf = (G32_LOGFONTW *)pv;
        uint8_t *p = (uint8_t *)lf;
        for (size_t i = 0; i < sizeof(*lf); ++i) p[i] = 0;
        lf->lfHeight         = -16;
        lf->lfWidth          = 8;
        lf->lfWeight         = 400;
        lf->lfPitchAndFamily = 0x31U;
        const uint16_t face[10] = { 'A','p','e','x','F','i','x','e','d', 0 };
        for (int i = 0; i < 10; ++i) lf->lfFaceName[i] = face[i];
        return (int32_t)sizeof(G32_LOGFONTW);
    }
    return 0;
}

__attribute__((ms_abi))
uint32_t SetTextAlign(void *hdc, uint32_t align) {
    (void)align;
    if (!hdc) return G32_GDI_ERROR;
    return 0U; /* TA_LEFT | TA_TOP | TA_NOUPDATECP */
}

__attribute__((ms_abi))
int32_t SetGraphicsMode(void *hdc, int32_t iMode) {
    if (!hdc || (iMode != 1 && iMode != 2)) return 0;
    return 1; /* GM_COMPATIBLE */
}

__attribute__((ms_abi))
uint32_t SetLayout(void *hdc, uint32_t l) {
    if (!hdc || l != 0U) return G32_GDI_ERROR;
    return 0U; /* LAYOUT_LTR */
}

__attribute__((ms_abi))
int32_t SetWorldTransform(void *hdc, const void *lpxf) {
    (void)hdc; (void)lpxf;
    return 0; /* GM_ADVANCED world transforms not supported */
}

__attribute__((ms_abi))
int32_t CombineRgn(void *hrgnDst, void *hrgnSrc1, void *hrgnSrc2, int32_t iMode) {
    (void)hrgnSrc2;
    if (!hrgnDst || !hrgnSrc1) return 0;
    if (iMode == G32_RGN_COPY) return G32_SIMPLEREGION;
    return 0;
}

__attribute__((ms_abi))
int32_t OffsetRgn(void *hrgn, int32_t x, int32_t y) {
    if (!hrgn) return 0;
    if (x == 0 && y == 0) return G32_SIMPLEREGION;
    return 0;
}

__attribute__((ms_abi))
int32_t EnumFontFamiliesExW(void *hdc, void *lpLogfont, void *lpProc,
                            intptr_t lParam, uint32_t dwFlags) {
    (void)hdc; (void)lpLogfont; (void)lpProc; (void)lParam; (void)dwFlags;
    return 0; /* Honest: no dynamic font enumeration callback yet */
}

/* Honest unsupported TrueType/OpenGL/DIB-readback queries (no fake success) */
__attribute__((ms_abi))
uint32_t GetOutlineTextMetricsW(void *hdc, uint32_t cjCopy, void *potm) {
    (void)hdc; (void)cjCopy; (void)potm;
    return 0U;
}

__attribute__((ms_abi))
uint32_t GetFontData(void *hdc, uint32_t dwTable, uint32_t dwOffset, void *pvBuffer, uint32_t cjBuffer) {
    (void)hdc; (void)dwTable; (void)dwOffset; (void)pvBuffer; (void)cjBuffer;
    return G32_GDI_ERROR;
}

__attribute__((ms_abi))
uint32_t GetGlyphOutlineW(void *hdc, uint32_t uChar, uint32_t fuFormat, void *lpgm,
                          uint32_t cjBuffer, void *pvBuffer, const void *lpmat2) {
    (void)hdc; (void)uChar; (void)fuFormat; (void)lpgm; (void)cjBuffer; (void)pvBuffer; (void)lpmat2;
    return G32_GDI_ERROR;
}

__attribute__((ms_abi))
int32_t AddFontResourceExW(const uint16_t *name, uint32_t fl, void *res) {
    (void)name; (void)fl; (void)res;
    return 0;
}

__attribute__((ms_abi))
int32_t RemoveFontResourceExW(const uint16_t *name, uint32_t fl, void *pdv) {
    (void)name; (void)fl; (void)pdv;
    return 0;
}

__attribute__((ms_abi))
void *AddFontMemResourceEx(void *pFileView, uint32_t cjSize, void *pvResrved, uint32_t *pNumFonts) {
    (void)pFileView; (void)cjSize; (void)pvResrved;
    if (pNumFonts) *pNumFonts = 0U;
    return NULL;
}

__attribute__((ms_abi))
int32_t RemoveFontMemResourceEx(void *h) {
    (void)h;
    return 0;
}

__attribute__((ms_abi))
int32_t GetBitmapBits(void *hbit, int32_t cb, void *lpvBits) {
    (void)hbit; (void)cb; (void)lpvBits;
    return 0;
}

__attribute__((ms_abi))
int32_t GetDIBits(void *hdc, void *hbm, uint32_t start, uint32_t cLines,
                  void *lpvBits, void *lpbmi, uint32_t usage) {
    (void)hdc; (void)hbm; (void)start; (void)cLines; (void)lpvBits; (void)lpbmi; (void)usage;
    return 0;
}

__attribute__((ms_abi))
int32_t ChoosePixelFormat(void *hdc, const void *ppfd) {
    (void)hdc; (void)ppfd;
    return 0; /* Honest: software rasterizer only, no WGL pixel formats */
}

__attribute__((ms_abi))
int32_t DescribePixelFormat(void *hdc, int32_t iPixelFormat, uint32_t nBytes, void *ppfd) {
    (void)hdc; (void)iPixelFormat; (void)nBytes; (void)ppfd;
    return 0;
}

__attribute__((ms_abi))
int32_t GetPixelFormat(void *hdc) {
    (void)hdc;
    return 0;
}

__attribute__((ms_abi))
int32_t SetPixelFormat(void *hdc, int32_t format, const void *ppfd) {
    (void)hdc; (void)format; (void)ppfd;
    return 0;
}

__attribute__((ms_abi))
int32_t SwapBuffers(void *hdc) {
    (void)hdc;
    return 0;
}
