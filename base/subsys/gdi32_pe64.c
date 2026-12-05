/*
 * Auberon-OS — Clean-Room Ring 3 PE32+ GDI32.DLL (Milestone 20)
 *
 * Stateless Win64 GDI client backed by Shadow SSDT64 tracked brush & DC
 * handles (0x100F..0x1013). Converts Win32 COLORREF (0x00BBGGRR) to
 * framebuffer XRGB8888 (0xFFRRGGBB).
 */
#include <stdint.h>
#include <stddef.h>

#define G32_SYSCALL_CREATE_SOLID_BRUSH 0x100FULL
#define G32_SYSCALL_DELETE_OBJECT      0x1010ULL
#define G32_SYSCALL_FILL_RECT          0x1011ULL
#define G32_SYSCALL_TEXT_OUT           0x1012ULL
#define G32_SYSCALL_SET_DC_STATE       0x1013ULL
#define G32_SYSCALL_QUERY_STATS        0x1015ULL

#define G32_STOCK_BASE                 0x6F00ULL
#define G32_PROP_TEXT_COLOR            0ULL
#define G32_PROP_BK_COLOR              1ULL
#define G32_PROP_BK_MODE               2ULL
#define G32_PROP_SELECT_BRUSH          3ULL

#define G32_PATCOPY                    0x00F00021U
#define G32_BLACKNESS                  0x00000042U
#define G32_WHITENESS                  0x00FF0062U

typedef struct _G32_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} G32_GUI_STATS;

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
                              G32_PROP_SELECT_BRUSH,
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
    int32_t rc[4] = { left, top, right, bottom };
    if (g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc,
                     (uint64_t)(uintptr_t)rc, 0ULL, 0ULL) < 0) return 0;
    int32_t e_top[4]   = { left, top, right, top + 1 };
    int32_t e_bot[4]   = { left, bottom - 1, right, bottom };
    int32_t e_left[4]  = { left, top, left + 1, bottom };
    int32_t e_right[4] = { right - 1, top, right, bottom };
    uint64_t blk = G32_STOCK_BASE + 4ULL;
    (void)g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc, (uint64_t)(uintptr_t)e_top, blk, 0ULL);
    (void)g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc, (uint64_t)(uintptr_t)e_bot, blk, 0ULL);
    (void)g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc, (uint64_t)(uintptr_t)e_left, blk, 0ULL);
    (void)g32_syscall4(G32_SYSCALL_FILL_RECT, (uint64_t)(uintptr_t)hdc, (uint64_t)(uintptr_t)e_right, blk, 0ULL);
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
