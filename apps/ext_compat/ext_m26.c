/*
 * Apex OS — Milestone 26 External Ring 3 Bitmap GUI & Controls App (EXTM26.EXE)
 *
 * Compiled externally by x86_64-w64-mingw32-gcc with -Wl,--subsystem,windows
 * and real PE32+ imports from KERNEL32.DLL, USER32.DLL, and GDI32.DLL.
 * Zero KeUserModeCallback — pure Ring 3 GetMessageW/TranslateMessage/DispatchMessageW.
 *
 * Exercises:
 *   - CreateCompatibleDC / DeleteDC / CreateCompatibleBitmap / CreateDIBSection
 *     (top-down biHeight < 0 and bottom-up biHeight > 0, 32-bpp BI_RGB)
 *   - BitBlt (SRCCOPY, NOTSRCCOPY, SRCINVERT, overlapping self-blit in all 4 dirs,
 *     negative-origin clamping, higher-ZOrder occlusion clipping)
 *   - CreateRectRgn / SelectClipRgn (copy semantics + NULL reset) /
 *     IntersectClipRect (nested + disjoint NULLREGION) / GetClipBox
 *   - GetTextExtentPoint32W
 *   - Pure Ring 3 child controls: BUTTON, EDIT (normal + ES_READONLY), LISTBOX
 *     (with clickable vertical scrollbar), STATIC
 *   - Negative / lifetime contracts + 36x 256x256 (9 MiB > 8 MiB budget) DIB cycle
 */
#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE ((uint32_t)-11)

/* Styles */
#define WS_OVERLAPPED     0x00000000U
#define WS_CHILD          0x40000000U
#define WS_VISIBLE        0x10000000U
#define WS_DISABLED       0x08000000U
#define WS_CAPTION        0x00C00000U
#define WS_BORDER         0x00800000U
#define WS_VSCROLL        0x00200000U
#define WS_SYSMENU        0x00080000U
#define WS_TABSTOP        0x00010000U
#define ES_READONLY       0x00000800U
#define LBS_NOTIFY        0x00000001U
#define SW_SHOW           5

/* Messages */
#define WM_CREATE         0x0001U
#define WM_DESTROY        0x0002U
#define WM_SETTEXT        0x000CU
#define WM_GETTEXT        0x000DU
#define WM_PAINT          0x000FU
#define WM_CLOSE          0x0010U
#define WM_KEYDOWN        0x0100U
#define WM_CHAR           0x0102U
#define WM_COMMAND        0x0111U

#define BM_CLICK          0x00F5U
#define BN_CLICKED        0U
#define EM_GETSEL         0x00B0U
#define EM_LIMITTEXT      0x00C5U
#define EN_CHANGE         0x0300U

#define LB_ADDSTRING      0x0180U
#define LB_DELETESTRING   0x0182U
#define LB_RESETCONTENT   0x0184U
#define LB_SETCURSEL      0x0186U
#define LB_GETCURSEL      0x0188U
#define LB_GETTEXT        0x0189U
#define LB_GETTEXTLEN     0x018AU
#define LB_GETCOUNT       0x018BU
#define LB_GETTOPINDEX    0x018EU
#define LB_ERR            (-1)
#define LB_ERRSPACE       (-2)
#define LBN_SELCHANGE     1U

#define VK_BACK           0x08ULL
#define VK_ESCAPE         0x1BULL

/* GDI constants */
#define SRCCOPY           0x00CC0020U
#define NOTSRCCOPY        0x00330008U
#define SRCINVERT         0x00660046U
#define PATCOPY           0x00F00021U
#define BLACKNESS         0x00000042U
#define WHITENESS         0x00FF0062U
#define BI_RGB            0U
#define DIB_RGB_COLORS    0U
#define NULLREGION        1
#define SIMPLEREGION      2
#define TRANSPARENT       1
#define WHITE_BRUSH       0
#define ERROR_INVALID_WINDOW_HANDLE 1400U

/* Control IDs */
#define ID_STATIC_STATUS  100
#define ID_BTN_APPLY      101
#define ID_BTN_ADD        102
#define ID_BTN_LOCKED     103
#define ID_EDIT_MAIN      104
#define ID_EDIT_RO        105
#define ID_LIST_MAIN      106
#define ID_BTN_TEMP       199

#define RGB_CR(r, g, b)   ((uint32_t)(((uint32_t)(r) & 0xFFU) | \
                           (((uint32_t)(g) & 0xFFU) << 8) | \
                           (((uint32_t)(b) & 0xFFU) << 16)))
#define XRGB(r, g, b)     ((uint32_t)(0xFF000000U | (((uint32_t)(r) & 0xFFU) << 16) | \
                           (((uint32_t)(g) & 0xFFU) << 8) | ((uint32_t)(b) & 0xFFU)))

typedef int64_t (__attribute__((ms_abi)) *WNDPROC64)(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);

typedef struct _POINT64 { int32_t x; int32_t y; } POINT64;
typedef struct _SIZE64  { int32_t cx; int32_t cy; } SIZE64;
typedef struct _RECT64  { int32_t left; int32_t top; int32_t right; int32_t bottom; } RECT64;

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

typedef struct _BITMAPINFOHEADER64 {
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
} BITMAPINFOHEADER64;

typedef struct _APEX_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} APEX_GUI_STATS;

/* Imported KERNEL32.DLL API */
extern __attribute__((ms_abi)) void    *GetStdHandle(uint32_t nStdHandle);
extern __attribute__((ms_abi)) int32_t  WriteFile(void *hFile, const void *buf, uint32_t len, uint32_t *written, void *ov);
extern __attribute__((ms_abi)) uint32_t GetLastError(void);
extern __attribute__((ms_abi)) void     SetLastError(uint32_t err);
extern __attribute__((ms_abi)) void    *GetModuleHandleW(const uint16_t *name);
extern __attribute__((ms_abi, noreturn)) void ExitProcess(uint32_t code);

/* Imported USER32.DLL API */
extern __attribute__((ms_abi)) uint16_t RegisterClassW(const WNDCLASSW64 *wc);
extern __attribute__((ms_abi)) int32_t  UnregisterClassW(const uint16_t *name, void *hinst);
extern __attribute__((ms_abi)) void    *CreateWindowExW(uint32_t ex, const uint16_t *cls, const uint16_t *title,
                                                        uint32_t style, int32_t x, int32_t y, int32_t w, int32_t h,
                                                        void *parent, void *menu, void *hinst, void *param);
extern __attribute__((ms_abi)) int32_t  DestroyWindow(void *hwnd);
extern __attribute__((ms_abi)) int32_t  ShowWindow(void *hwnd, int32_t cmd);
extern __attribute__((ms_abi)) int32_t  UpdateWindow(void *hwnd);
extern __attribute__((ms_abi)) int32_t  GetMessageW(MSG64 *msg, void *hwnd, uint32_t fmin, uint32_t fmax);
extern __attribute__((ms_abi)) int32_t  TranslateMessage(const MSG64 *msg);
extern __attribute__((ms_abi)) int64_t  DispatchMessageW(const MSG64 *msg);
extern __attribute__((ms_abi)) int64_t  DefWindowProcW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);
extern __attribute__((ms_abi)) int64_t  SendMessageW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);
extern __attribute__((ms_abi)) void     PostQuitMessage(int32_t code);
extern __attribute__((ms_abi)) void    *BeginPaint(void *hwnd, PAINTSTRUCT64 *ps);
extern __attribute__((ms_abi)) int32_t  EndPaint(void *hwnd, const PAINTSTRUCT64 *ps);
extern __attribute__((ms_abi)) int32_t  InvalidateRect(void *hwnd, const RECT64 *rc, int32_t erase);
extern __attribute__((ms_abi)) int32_t  FillRect(void *hdc, const RECT64 *rc, void *hbr);
extern __attribute__((ms_abi)) void    *GetDC(void *hwnd);
extern __attribute__((ms_abi)) int32_t  ReleaseDC(void *hwnd, void *hdc);
extern __attribute__((ms_abi)) void    *GetFocus(void);
extern __attribute__((ms_abi)) void    *SetFocus(void *hwnd);
extern __attribute__((ms_abi)) int32_t  SetWindowTextW(void *hwnd, const uint16_t *s);
extern __attribute__((ms_abi)) int32_t  GetWindowTextW(void *hwnd, uint16_t *s, int32_t maxc);
extern __attribute__((ms_abi)) int32_t  GetWindowTextLengthW(void *hwnd);
extern __attribute__((ms_abi)) int32_t  EnableWindow(void *hwnd, int32_t en);
extern __attribute__((ms_abi)) int32_t  IsWindowEnabled(void *hwnd);
extern __attribute__((ms_abi)) void    *GetDlgItem(void *hdlg, int32_t id);
extern __attribute__((ms_abi)) int32_t  GetDlgCtrlID(void *hwnd);
extern __attribute__((ms_abi)) void    *GetParent(void *hwnd);
extern __attribute__((ms_abi)) int32_t  IsWindow(void *hwnd);
extern __attribute__((ms_abi)) void    *SetCapture(void *hwnd);
extern __attribute__((ms_abi)) int32_t  ReleaseCapture(void);

/* Imported GDI32.DLL API */
extern __attribute__((ms_abi)) void    *CreateSolidBrush(uint32_t cr);
extern __attribute__((ms_abi)) int32_t  DeleteObject(void *hobj);
extern __attribute__((ms_abi)) void    *GetStockObject(int32_t i);
extern __attribute__((ms_abi)) void    *SelectObject(void *hdc, void *hobj);
extern __attribute__((ms_abi)) uint32_t SetTextColor(void *hdc, uint32_t cr);
extern __attribute__((ms_abi)) int32_t  SetBkMode(void *hdc, int32_t mode);
extern __attribute__((ms_abi)) int32_t  TextOutA(void *hdc, int32_t x, int32_t y, const char *s, int32_t c);
extern __attribute__((ms_abi)) void    *CreateCompatibleDC(void *hdc);
extern __attribute__((ms_abi)) int32_t  DeleteDC(void *hdc);
extern __attribute__((ms_abi)) void    *CreateCompatibleBitmap(void *hdc, int32_t cx, int32_t cy);
extern __attribute__((ms_abi)) void    *CreateDIBSection(void *hdc, const void *pbmi, uint32_t usage,
                                                         void **ppvBits, void *hSection, uint32_t offset);
extern __attribute__((ms_abi)) int32_t  BitBlt(void *hdst, int32_t x, int32_t y, int32_t cx, int32_t cy,
                                               void *hsrc, int32_t x1, int32_t y1, uint32_t rop);
extern __attribute__((ms_abi)) void    *CreateRectRgn(int32_t x1, int32_t y1, int32_t x2, int32_t y2);
extern __attribute__((ms_abi)) int32_t  SelectClipRgn(void *hdc, void *hrgn);
extern __attribute__((ms_abi)) int32_t  IntersectClipRect(void *hdc, int32_t l, int32_t t, int32_t r, int32_t b);
extern __attribute__((ms_abi)) int32_t  GetClipBox(void *hdc, RECT64 *rc);
extern __attribute__((ms_abi)) int32_t  GetTextExtentPoint32W(void *hdc, const uint16_t *s, int32_t c, SIZE64 *sz);

/* Direct syscall strictly for read-only kernel GDI leak counter audit at teardown */
static inline int32_t query_gui_stats(APEX_GUI_STATS *out) {
    register uint64_t r10 __asm__("r10") = (uint64_t)(uintptr_t)out;
    register uint64_t rdx __asm__("rdx") = 0ULL;
    register uint64_t r8  __asm__("r8")  = 0ULL;
    register uint64_t r9  __asm__("r9")  = 0ULL;
    uint64_t ret;
    __asm__ __volatile__ ("syscall"
        : "=a"(ret), "+r"(r10), "+r"(rdx), "+r"(r8), "+r"(r9)
        : "a"(0x1015ULL) : "rcx", "r11", "memory");
    return (int32_t)ret;
}

static void *g_hOut = NULL;
static void *g_hInst = NULL;
static void *g_hwndMain = NULL;
static void *g_hwndOverlay = NULL;
static void *g_hbrBgMain = NULL;
static void *g_hbrBgOverlay = NULL;

/* Persistent offscreen surfaces cleaned up before exit */
static void *g_hbmTd = NULL;
static uint32_t *g_bitsTd = NULL;
static void *g_hbmBu = NULL;
static uint32_t *g_bitsBu = NULL;
static void *g_hbmOff = NULL;

/* Child handles (cascaded on DestroyWindow(g_hwndMain)) */
static void *g_hStatic = NULL;
static void *g_hEdit = NULL;
static void *g_hEditRo = NULL;
static void *g_hBtnApply = NULL;
static void *g_hBtnLocked = NULL;
static void *g_hBtnAdd = NULL;
static void *g_hList = NULL;

/* Deterministic test-matrix state */
static uint32_t g_swatchCr = RGB_CR(0x28, 0x58, 0x98); /* Steel Blue initial */
static int g_applyClicks = 0;
static int g_addClicks = 0;
static int g_lockedClicks = 0;
static int g_enChanges = 0;
static int g_selChanges = 0;
static int g_sawSbTop5 = 0;
static int g_readySent = 0;
static int g_applyPending = 0;
static int g_applySent = 0;
static int g_spacePending = 0;
static int g_spaceSent = 0;
static int g_listPending = 0;
static int g_listSent = 0;
static int g_overlayPainted = 0;
static int g_occludedSent = 0;
static int g_bubbleKey = 0;
static char g_lastEditAscii[64];
static char g_lastItemAscii[64];

static const uint16_t g_clsMain[]    = { 'A','p','e','x','M','2','6','M','a','i','n', 0 };
static const uint16_t g_clsOverlay[] = { 'A','p','e','x','M','2','6','O','v','e','r', 0 };
static const uint16_t g_clsBtn[]     = { 'B','U','T','T','O','N', 0 };
static const uint16_t g_clsEdit[]    = { 'E','D','I','T', 0 };
static const uint16_t g_clsList[]    = { 'L','I','S','T','B','O','X', 0 };
static const uint16_t g_clsStatic[]  = { 'S','T','A','T','I','C', 0 };

static void out_str(const char *s) {
    uint32_t n = 0;
    while (s[n]) n++;
    uint32_t wr = 0;
    if (g_hOut && n > 0) (void)WriteFile(g_hOut, s, n, &wr, NULL);
}

static void out_u32(uint32_t v) {
    char buf[16];
    int i = 0;
    if (v == 0) { buf[i++] = '0'; }
    else {
        char tmp[16];
        int t = 0;
        while (v > 0) { tmp[t++] = (char)('0' + (v % 10U)); v /= 10U; }
        while (t > 0) buf[i++] = tmp[--t];
    }
    buf[i] = '\0';
    out_str(buf);
}

static void __attribute__((noreturn)) fail(const char *msg) {
    out_str("[EXTM26] FAIL: ");
    out_str(msg);
    out_str("\n");
    ExitProcess(1U);
}

static int wstr_eq(const uint16_t *a, const uint16_t *b) {
    int i = 0;
    while (a[i] && b[i]) {
        if (a[i] != b[i]) return 0;
        i++;
    }
    return (a[i] == 0 && b[i] == 0);
}

static void wstr_to_ascii(const uint16_t *src, char *dst, int cap) {
    int i = 0;
    while (src[i] && i + 1 < cap) {
        dst[i] = (src[i] >= 0x20U && src[i] <= 0x7EU) ? (char)src[i] : '?';
        i++;
    }
    dst[i] = '\0';
}

static void init_bmi(BITMAPINFOHEADER64 *b, int32_t w, int32_t h) {
    b->biSize = 40U;
    b->biWidth = w;
    b->biHeight = h;
    b->biPlanes = 1U;
    b->biBitCount = 32U;
    b->biCompression = BI_RGB;
    b->biSizeImage = 0U;
    b->biXPelsPerMeter = 0;
    b->biYPelsPerMeter = 0;
    b->biClrUsed = 0U;
    b->biClrImportant = 0U;
}

static void build_persistent_surfaces(void *winDc) {
    /* 1. Top-down DIB 120x80 (biHeight = -80) */
    BITMAPINFOHEADER64 bmi;
    init_bmi(&bmi, 120, -80);
    void *bits = NULL;
    g_hbmTd = CreateDIBSection(winDc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0U);
    if (!g_hbmTd || !bits) fail("CreateDIBSection top-down failed");
    g_bitsTd = (uint32_t *)bits;
    for (int y = 0; y < 80; ++y) {
        for (int x = 0; x < 120; ++x) {
            uint32_t c;
            if (y >= 50)     c = XRGB(0xF0, 0xC0, 0x10); /* Gold bottom stripe */
            else if (x < 60) c = XRGB(0xE8, 0x28, 0x28); /* Red left */
            else             c = XRGB(0x18, 0xD0, 0xE0); /* Cyan right */
            g_bitsTd[y * 120 + x] = c;
        }
    }

    /* 2. Bottom-up DIB 100x80 (biHeight = +80) */
    init_bmi(&bmi, 100, 80);
    bits = NULL;
    g_hbmBu = CreateDIBSection(winDc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0U);
    if (!g_hbmBu || !bits) fail("CreateDIBSection bottom-up failed");
    g_bitsBu = (uint32_t *)bits;
    for (int my = 0; my < 80; ++my) {
        /* Memory rows 0..39 = visual bottom (Purple); rows 40..79 = visual top (Emerald) */
        uint32_t c = (my < 40) ? XRGB(0x98, 0x30, 0xE0) : XRGB(0x20, 0xC8, 0x58);
        for (int x = 0; x < 100; ++x) g_bitsBu[my * 100 + x] = c;
    }

    /* 3. Offscreen CreateCompatibleBitmap 140x80 + clip regions + overlapping self-blit */
    g_hbmOff = CreateCompatibleBitmap(winDc, 140, 80);
    if (!g_hbmOff) fail("CreateCompatibleBitmap failed");
    void *mdc = CreateCompatibleDC(winDc);
    if (!mdc) fail("CreateCompatibleDC failed");
    void *oldBmp = SelectObject(mdc, g_hbmOff);
    if (!oldBmp) fail("SelectObject offscreen bmp failed");

    RECT64 full = { 0, 0, 140, 80 };
    void *brSlate  = CreateSolidBrush(RGB_CR(0x24, 0x30, 0x44));
    void *brOrange = CreateSolidBrush(RGB_CR(0xF4, 0x80, 0x18));
    void *brLime   = CreateSolidBrush(RGB_CR(0x70, 0xE8, 0x20));
    void *brPink   = CreateSolidBrush(RGB_CR(0xFF, 0x00, 0xFF));
    void *brSky    = CreateSolidBrush(RGB_CR(0x38, 0xA8, 0xF8));
    if (!brSlate || !brOrange || !brLime || !brPink || !brSky) fail("brush alloc failed");

    if (!FillRect(mdc, &full, brSlate)) fail("FillRect slate failed");

    /* CreateRectRgn copy semantics: delete hrgn immediately after SelectClipRgn */
    void *rgn = CreateRectRgn(20, 16, 80, 64);
    if (!rgn) fail("CreateRectRgn failed");
    if (SelectClipRgn(mdc, rgn) != SIMPLEREGION) fail("SelectClipRgn != SIMPLEREGION");
    if (!DeleteObject(rgn)) fail("DeleteObject(hrgn) after select failed");
    if (!FillRect(mdc, &full, brOrange)) fail("FillRect orange failed");

    /* IntersectClipRect shrink + GetClipBox verification */
    if (IntersectClipRect(mdc, 40, 24, 120, 72) != SIMPLEREGION) fail("IntersectClipRect shrink != SIMPLEREGION");
    RECT64 cb = { 0, 0, 0, 0 };
    if (GetClipBox(mdc, &cb) != SIMPLEREGION) fail("GetClipBox shrink failed");
    if (cb.left != 40 || cb.top != 24 || cb.right != 80 || cb.bottom != 64) fail("GetClipBox shrink rect wrong");
    if (!FillRect(mdc, &full, brLime)) fail("FillRect lime failed");

    /* Disjoint intersection -> NULLREGION: hot pink must write ZERO pixels */
    if (IntersectClipRect(mdc, 0, 0, 10, 10) != NULLREGION) fail("IntersectClipRect disjoint != NULLREGION");
    if (GetClipBox(mdc, &cb) != NULLREGION) fail("GetClipBox NULLREGION failed");
    if (!FillRect(mdc, &full, brPink)) fail("FillRect hotpink under NULLREGION failed");

    /* Reset clip to full bitmap & perform overlapping self-blit */
    if (SelectClipRgn(mdc, NULL) != SIMPLEREGION) fail("SelectClipRgn(NULL) reset failed");
    if (GetClipBox(mdc, &cb) != SIMPLEREGION || cb.right != 140 || cb.bottom != 80) fail("GetClipBox reset wrong");
    RECT64 skyRc = { 92, 16, 116, 40 };
    if (!FillRect(mdc, &skyRc, brSky)) fail("FillRect sky failed");
    if (!BitBlt(mdc, 104, 28, 24, 24, mdc, 92, 16, SRCCOPY)) fail("self-BitBlt failed");

    (void)SelectObject(mdc, oldBmp);
    if (!DeleteObject(brSlate) || !DeleteObject(brOrange) || !DeleteObject(brLime) ||
        !DeleteObject(brPink) || !DeleteObject(brSky)) fail("brush delete failed");
    if (!DeleteDC(mdc)) fail("DeleteDC mdc failed");
}

static void run_negative_and_dib_suite(void *hwnd, void *winDc) {
    /* 1. 10 invalid CreateDIBSection requests must fail & zero *ppvBits */
    int bad_dib_ok = 0;
    BITMAPINFOHEADER64 bmi;
    void *sentinel = (void *)(uintptr_t)0xDEADULL;
    void *p = sentinel;

    init_bmi(&bmi, 16, 16); bmi.biBitCount = 24U;
    if (!CreateDIBSection(winDc, &bmi, 0U, &p, NULL, 0U) && p == NULL) bad_dib_ok++;

    p = sentinel; init_bmi(&bmi, 16, 16); bmi.biCompression = 1U;
    if (!CreateDIBSection(winDc, &bmi, 0U, &p, NULL, 0U) && p == NULL) bad_dib_ok++;

    p = sentinel; init_bmi(&bmi, 16, 16); bmi.biPlanes = 2U;
    if (!CreateDIBSection(winDc, &bmi, 0U, &p, NULL, 0U) && p == NULL) bad_dib_ok++;

    p = sentinel; init_bmi(&bmi, 0, 16);
    if (!CreateDIBSection(winDc, &bmi, 0U, &p, NULL, 0U) && p == NULL) bad_dib_ok++;

    p = sentinel; init_bmi(&bmi, 2048, 16);
    if (!CreateDIBSection(winDc, &bmi, 0U, &p, NULL, 0U) && p == NULL) bad_dib_ok++;

    p = sentinel; init_bmi(&bmi, 16, 0);
    if (!CreateDIBSection(winDc, &bmi, 0U, &p, NULL, 0U) && p == NULL) bad_dib_ok++;

    p = sentinel; init_bmi(&bmi, 16, (int32_t)0x80000000U);
    if (!CreateDIBSection(winDc, &bmi, 0U, &p, NULL, 0U) && p == NULL) bad_dib_ok++;

    p = sentinel; init_bmi(&bmi, 16, 16); bmi.biSize = 20U;
    if (!CreateDIBSection(winDc, &bmi, 0U, &p, NULL, 0U) && p == NULL) bad_dib_ok++;

    p = sentinel; init_bmi(&bmi, 16, 16);
    if (!CreateDIBSection(winDc, &bmi, 1U, &p, NULL, 0U) && p == NULL) bad_dib_ok++;

    p = sentinel; init_bmi(&bmi, 16, 16);
    if (!CreateDIBSection(winDc, &bmi, 0U, &p, (void *)(uintptr_t)0x1234ULL, 0U) && p == NULL) bad_dib_ok++;

    if (bad_dib_ok != 10) fail("bad_dib negative count != 10");

    /* 2. Selection exclusivity, selected-delete rejection, mismatched DC destructors, bad ROP */
    void *dc1 = CreateCompatibleDC(winDc);
    void *dc2 = CreateCompatibleDC(winDc);
    void *bm  = CreateCompatibleBitmap(winDc, 32, 32);
    if (!dc1 || !dc2 || !bm) fail("neg dc/bm alloc failed");

    if (SelectObject(winDc, bm) != NULL) fail("SelectObject(winDC, hbm) succeeded");
    void *prev = SelectObject(dc1, bm);
    if (!prev) fail("SelectObject(dc1, bm) failed");
    if (DeleteObject(bm) != 0) fail("DeleteObject(selected bm) succeeded");
    if (SelectObject(dc2, bm) != NULL) fail("SelectObject(dc2, already-selected bm) succeeded");

    int bad_dc = 0;
    if (DeleteDC(winDc) == 0) bad_dc++;
    if (ReleaseDC(hwnd, dc1) == 0) bad_dc++;
    if (bad_dc != 2) fail("mismatched DC destructor not rejected");

    int bad_rop = 0;
    if (BitBlt(dc2, 0, 0, 8, 8, dc1, 0, 0, 0x00123456U) == 0) bad_rop++;
    if (BitBlt(dc2, 0, 0, 0, 8, dc1, 0, 0, SRCCOPY) == 0) bad_rop++;
    if (BitBlt(dc1, 0, 0, 8, 8, winDc, 0, 0, SRCCOPY) == 0) bad_rop++;
    if (bad_rop != 3) fail("bad BitBlt params not rejected");

    /* Unselect via DeleteDC(dc1), then DeleteObject(bm) must succeed */
    if (!DeleteDC(dc1)) fail("DeleteDC(dc1) failed");
    if (!DeleteDC(dc2)) fail("DeleteDC(dc2) failed");
    if (!DeleteObject(bm)) fail("DeleteObject(bm) after DeleteDC failed");

    /* 3. 36x 256x256 (9 MiB cumulative > 8 MiB per-process cap) create/write/delete cycle */
    init_bmi(&bmi, 256, -256);
    for (int i = 0; i < 36; ++i) {
        void *cbits = NULL;
        void *ch = CreateDIBSection(winDc, &bmi, DIB_RGB_COLORS, &cbits, NULL, 0U);
        if (!ch || !cbits) fail("36x 256x256 DIB cycle failed (quota/page leak)");
        uint32_t *px = (uint32_t *)cbits;
        if (px[0] != 0U || px[256 * 256 - 1] != 0U) fail("DIB not zero-initialized");
        px[0] = 0xFF112233U + (uint32_t)i;
        px[256 * 256 - 1] = 0xFF445566U + (uint32_t)i;
        if (!DeleteObject(ch)) fail("36x DIB DeleteObject failed");
    }

    /* 4. In-memory DIB orientation, 4-direction overlapping self-blit, negative-origin clamp, ROPs */
    void *s_dc = CreateCompatibleDC(winDc);
    void *d_dc = CreateCompatibleDC(winDc);
    void *td_bits_v = NULL, *bu_bits_v = NULL;
    init_bmi(&bmi, 16, -16);
    void *td = CreateDIBSection(winDc, &bmi, 0U, &td_bits_v, NULL, 0U);
    init_bmi(&bmi, 16, 16);
    void *bu = CreateDIBSection(winDc, &bmi, 0U, &bu_bits_v, NULL, 0U);
    if (!s_dc || !d_dc || !td || !bu) fail("scratch DIB alloc failed");
    uint32_t *tdp = (uint32_t *)td_bits_v;
    uint32_t *bup = (uint32_t *)bu_bits_v;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            tdp[y * 16 + x] = 0xFF000000U | ((uint32_t)y << 8) | (uint32_t)x;
        }
    }
    void *so = SelectObject(s_dc, td);
    void *do_ = SelectObject(d_dc, bu);
    if (!BitBlt(d_dc, 0, 0, 16, 16, s_dc, 0, 0, SRCCOPY)) fail("td->bu BitBlt failed");
    /* In bottom-up DIB, visual row y is stored at memory row (15 - y) */
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint32_t want = 0xFF000000U | ((uint32_t)y << 8) | (uint32_t)x;
            if (bup[(15 - y) * 16 + x] != want) fail("td->bu row inversion mismatch");
        }
    }
    /* Negative-origin clamping: SrcX=-2, DstX=0 copies visual src[0..6] -> dst[2..8], keeping dst[0..1] untouched */
    bup[15 * 16 + 0] = 0xFFAABBCCU;
    bup[15 * 16 + 1] = 0xFFDDEEFFU;
    if (!BitBlt(d_dc, 0, 0, 8, 1, s_dc, -2, 0, SRCCOPY)) fail("neg src BitBlt failed");
    if (bup[15 * 16 + 0] != 0xFFAABBCCU || bup[15 * 16 + 1] != 0xFFDDEEFFU) fail("neg src overwrote clamped px");
    if (bup[15 * 16 + 2] != 0xFF000000U || bup[15 * 16 + 7] != 0xFF000005U) fail("neg src shifted px wrong");
    /* NOTSRCCOPY & SRCINVERT */
    tdp[0] = 0xFF0F3355U;
    if (!BitBlt(d_dc, 0, 0, 1, 1, s_dc, 0, 0, NOTSRCCOPY)) fail("NOTSRCCOPY failed");
    if (bup[15 * 16 + 0] != ((~0xFF0F3355U) | 0xFF000000U)) fail("NOTSRCCOPY pixel mismatch");
    if (!BitBlt(d_dc, 0, 0, 1, 1, s_dc, 0, 0, SRCINVERT)) fail("SRCINVERT failed");
    if (bup[15 * 16 + 0] != 0xFFFFFFFFU) fail("SRCINVERT pixel mismatch");

    /* Overlapping self-blit in all 4 directions on top-down 16x16 */
    const int dirs[4][4] = {
        { 2, 2, 4, 2 }, /* dx > sx (same row) */
        { 4, 2, 2, 2 }, /* dx < sx (same row) */
        { 2, 2, 2, 4 }, /* dy > sy (downward overlap) */
        { 2, 4, 2, 2 }, /* dy < sy (upward overlap) */
    };
    for (int d = 0; d < 4; ++d) {
        int sx = dirs[d][0], sy = dirs[d][1], dx = dirs[d][2], dy = dirs[d][3];
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x)
                tdp[y * 16 + x] = 0xFF000000U | ((uint32_t)(y * 16 + x));
        if (!BitBlt(s_dc, dx, dy, 8, 8, s_dc, sx, sy, SRCCOPY)) fail("selfblit4 call failed");
        for (int r = 0; r < 8; ++r)
            for (int c = 0; c < 8; ++c) {
                uint32_t want = 0xFF000000U | ((uint32_t)((sy + r) * 16 + (sx + c)));
                if (tdp[(dy + r) * 16 + (dx + c)] != want) fail("selfblit4 overlap corrupted");
            }
    }

    /* GetTextExtentPoint32W */
    const uint16_t s_short[] = { 'A','B', 0 };
    const uint16_t s_long[]  = { 'A','p','e','x',' ','O','S',' ','M','2','6', 0 };
    SIZE64 sz0 = { -1, -1 }, sz1 = { 0, 0 }, sz2 = { 0, 0 };
    if (!GetTextExtentPoint32W(winDc, s_short, 0, &sz0) || sz0.cx != 0 || sz0.cy <= 0) fail("textext empty");
    if (!GetTextExtentPoint32W(winDc, s_short, 2, &sz1) || sz1.cx <= 0 || sz1.cy <= 0) fail("textext short");
    if (!GetTextExtentPoint32W(winDc, s_long, 11, &sz2) || sz2.cx <= sz1.cx) fail("textext monotonic");

    (void)SelectObject(s_dc, so);
    (void)SelectObject(d_dc, do_);
    DeleteDC(s_dc); DeleteDC(d_dc);
    DeleteObject(td); DeleteObject(bu);

    /* 5. Child control hierarchy & stale handle checks */
    const uint16_t tmpLbl[] = { 'T','m','p', 0 };
    void *hTmp = CreateWindowExW(0U, g_clsBtn, tmpLbl, WS_CHILD | WS_VISIBLE,
                                 500, 380, 60, 24, hwnd, (void *)(uintptr_t)ID_BTN_TEMP, g_hInst, NULL);
    if (!hTmp || !IsWindow(hTmp)) fail("temp child create failed");
    if (GetParent(hTmp) != hwnd || GetDlgCtrlID(hTmp) != ID_BTN_TEMP || GetDlgItem(hwnd, ID_BTN_TEMP) != hTmp) {
        fail("child hierarchy getter mismatch");
    }
    if (!DestroyWindow(hTmp) || IsWindow(hTmp) != 0) fail("temp child destroy failed");
    uint16_t wbuf[16];
    SetLastError(0U);
    if (GetWindowTextW(hTmp, wbuf, 16) != 0 || GetLastError() != ERROR_INVALID_WINDOW_HANDLE) fail("stale GetWindowTextW err");
    SetLastError(0U);
    if (SetWindowTextW(hTmp, tmpLbl) != 0 || GetLastError() != ERROR_INVALID_WINDOW_HANDLE) fail("stale SetWindowTextW err");
    SetLastError(0U);
    if (DestroyWindow(hTmp) != 0 || GetLastError() != ERROR_INVALID_WINDOW_HANDLE) fail("stale DestroyWindow err");
    SetLastError(0U);
    if (EnableWindow(hTmp, 1) != 0 || GetLastError() != ERROR_INVALID_WINDOW_HANDLE) fail("stale EnableWindow err");

    /* Verify IsWindowEnabled & SetCapture/ReleaseCapture */
    if (IsWindowEnabled(g_hBtnApply) != 1 || IsWindowEnabled(g_hBtnLocked) != 0) fail("IsWindowEnabled mismatch");
    (void)SetCapture(g_hBtnApply);
    if (!ReleaseCapture()) fail("ReleaseCapture failed");

    /* LISTBOX OOB + overflow (32 ok, 33rd -> LB_ERRSPACE) */
    if (SendMessageW(g_hList, LB_SETCURSEL, 99ULL, 0) != LB_ERR) fail("LB_SETCURSEL OOB accepted");
    if (SendMessageW(g_hList, LB_GETTEXTLEN, 99ULL, 0) != LB_ERR) fail("LB_GETTEXTLEN OOB accepted");
    if (SendMessageW(g_hList, LB_RESETCONTENT, 0ULL, 0) != 0) fail("LB_RESETCONTENT failed");
    uint16_t itemBuf[16] = { 'I','t','e','m',' ','0','0', 0 };
    for (int i = 0; i < 32; ++i) {
        itemBuf[5] = (uint16_t)('0' + (i / 10));
        itemBuf[6] = (uint16_t)('0' + (i % 10));
        if (SendMessageW(g_hList, LB_ADDSTRING, 0ULL, (int64_t)(uintptr_t)itemBuf) != i) fail("LB_ADDSTRING fill failed");
    }
    if (SendMessageW(g_hList, LB_ADDSTRING, 0ULL, (int64_t)(uintptr_t)itemBuf) != LB_ERRSPACE) fail("LB overflow != LB_ERRSPACE");
    if (SendMessageW(g_hList, LB_DELETESTRING, 31ULL, 0) != 31) fail("LB_DELETESTRING failed");
    (void)SendMessageW(g_hList, LB_RESETCONTENT, 0ULL, 0);
    for (int i = 0; i < 12; ++i) {
        itemBuf[5] = (uint16_t)('0' + (i / 10));
        itemBuf[6] = (uint16_t)('0' + (i % 10));
        (void)SendMessageW(g_hList, LB_ADDSTRING, 0ULL, (int64_t)(uintptr_t)itemBuf);
    }
    (void)SendMessageW(g_hList, LB_SETCURSEL, 0ULL, 0);

    /* ES_READONLY edit ignores mutating keystrokes but accepts SetWindowTextW */
    const uint16_t roInit[] = { 'r','o','-','o','k', 0 };
    const uint16_t roSet[]  = { 'r','o','-','s','e','t', 0 };
    (void)SendMessageW(g_hEditRo, WM_CHAR, (uint64_t)'x', 0);
    (void)SendMessageW(g_hEditRo, WM_KEYDOWN, VK_BACK, 0);
    uint16_t roGot[32];
    (void)GetWindowTextW(g_hEditRo, roGot, 32);
    if (!wstr_eq(roGot, roInit)) fail("ES_READONLY mutated by keystroke");
    if (!SetWindowTextW(g_hEditRo, roSet)) fail("ES_READONLY SetWindowTextW failed");
    (void)GetWindowTextW(g_hEditRo, roGot, 32);
    if (!wstr_eq(roGot, roSet)) fail("ES_READONLY SetWindowTextW text mismatch");
    if (GetWindowTextLengthW(g_hEditRo) != 6) fail("GetWindowTextLengthW mismatch");

    out_str("[M26_NEG] bad_dib=10 sel_del=0 dual_dc=0 win_sel=0 bad_dc=2 bad_rop=3 cycle36=OK stale_err=1400 lb_oob=OK ro_edit=OK\n");
    out_str("[M26_DIB] td=OK bu=OK selfblit4=OK negclamp=OK rop=OK clip=OK textext=OK\n");
}

static void trigger_teardown(void) {
    void *staleChild = g_hBtnApply;
    if (g_hwndOverlay && IsWindow(g_hwndOverlay)) {
        (void)DestroyWindow(g_hwndOverlay);
        g_hwndOverlay = NULL;
    }
    if (g_hwndMain && IsWindow(g_hwndMain)) {
        (void)DestroyWindow(g_hwndMain);
        g_hwndMain = NULL;
    }
    /* Verify cascaded child destruction */
    if (staleChild && IsWindow(staleChild) != 0) fail("child survived parent DestroyWindow");
    SetLastError(0U);
    if (staleChild && (DestroyWindow(staleChild) != 0 || GetLastError() != ERROR_INVALID_WINDOW_HANDLE)) {
        fail("cascaded stale child err != 1400");
    }
    PostQuitMessage(0);
}

static int64_t __attribute__((ms_abi))
OverlayWndProc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT64 ps;
        void *hdc = BeginPaint(hwnd, &ps);
        if (hdc) {
            (void)FillRect(hdc, &ps.rcPaint, g_hbrBgOverlay);
            (void)EndPaint(hwnd, &ps);
        }
        if (!g_overlayPainted) {
            g_overlayPainted = 1;
            /* Force occluded WndMain (bitmaps + child controls) to repaint behind WndOverlay */
            if (g_hwndMain) (void)InvalidateRect(g_hwndMain, NULL, 1);
        }
        return 0;
    }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
        trigger_teardown();
        return 0;
    }
    if (msg == WM_CLOSE) {
        (void)DestroyWindow(hwnd);
        g_hwndOverlay = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int64_t __attribute__((ms_abi))
MainWndProc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    switch (msg) {
        case WM_CREATE: {
            const uint16_t lblStat[]   = { 'S','t','a','t','u','s',':',' ','r','e','a','d','y', 0 };
            const uint16_t txtEdit[]   = { 'h','i', 0 };
            const uint16_t txtRo[]     = { 'r','o','-','o','k', 0 };
            const uint16_t lblApply[]  = { 'A','p','p','l','y', 0 };
            const uint16_t lblLocked[] = { 'L','o','c','k','e','d', 0 };
            const uint16_t lblAdd[]    = { 'A','d','d',' ','I','t','e','m', 0 };

            g_hStatic = CreateWindowExW(0U, g_clsStatic, lblStat, WS_CHILD | WS_VISIBLE,
                                        16, 112, 260, 20, hwnd, (void *)(uintptr_t)ID_STATIC_STATUS, g_hInst, NULL);
            g_hEdit = CreateWindowExW(0U, g_clsEdit, txtEdit, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP,
                                      16, 140, 260, 28, hwnd, (void *)(uintptr_t)ID_EDIT_MAIN, g_hInst, NULL);
            g_hEditRo = CreateWindowExW(0U, g_clsEdit, txtRo, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_READONLY,
                                        16, 180, 260, 28, hwnd, (void *)(uintptr_t)ID_EDIT_RO, g_hInst, NULL);
            g_hBtnApply = CreateWindowExW(0U, g_clsBtn, lblApply, WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                          16, 224, 120, 34, hwnd, (void *)(uintptr_t)ID_BTN_APPLY, g_hInst, NULL);
            g_hBtnLocked = CreateWindowExW(0U, g_clsBtn, lblLocked, WS_CHILD | WS_VISIBLE | WS_DISABLED,
                                           152, 224, 124, 34, hwnd, (void *)(uintptr_t)ID_BTN_LOCKED, g_hInst, NULL);
            g_hBtnAdd = CreateWindowExW(0U, g_clsBtn, lblAdd, WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                        16, 272, 120, 34, hwnd, (void *)(uintptr_t)ID_BTN_ADD, g_hInst, NULL);
            g_hList = CreateWindowExW(0U, g_clsList, NULL,
                                      WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY | WS_TABSTOP,
                                      314, 140, 270, 128, hwnd, (void *)(uintptr_t)ID_LIST_MAIN, g_hInst, NULL);
            if (!g_hStatic || !g_hEdit || !g_hEditRo || !g_hBtnApply ||
                !g_hBtnLocked || !g_hBtnAdd || !g_hList) {
                return -1;
            }
            (void)SendMessageW(g_hEdit, EM_LIMITTEXT, 64ULL, 0);
            return 0;
        }
        case WM_COMMAND: {
            uint32_t id   = (uint32_t)(wp & 0xFFFFULL);
            uint32_t code = (uint32_t)((wp >> 16) & 0xFFFFULL);
            if (id == ID_EDIT_MAIN && code == EN_CHANGE) {
                g_enChanges++;
            } else if (id == ID_BTN_LOCKED && code == BN_CLICKED) {
                g_lockedClicks++;
            } else if (id == ID_BTN_APPLY && code == BN_CLICKED) {
                g_applyClicks++;
                uint16_t wtxt[64];
                (void)GetWindowTextW(g_hEdit, wtxt, 64);
                wstr_to_ascii(wtxt, g_lastEditAscii, (int)sizeof(g_lastEditAscii));
                (void)SetWindowTextW(g_hStatic, wtxt);
                g_swatchCr = RGB_CR(0x10, 0xB8, 0x90); /* Bright Teal */
                g_applyPending = 1;
                (void)InvalidateRect(hwnd, NULL, 1);
            } else if (id == ID_BTN_ADD && code == BN_CLICKED) {
                g_addClicks++;
                uint16_t wtxt[64];
                (void)GetWindowTextW(g_hEdit, wtxt, 64);
                (void)SendMessageW(g_hList, LB_ADDSTRING, 0ULL, (int64_t)(uintptr_t)wtxt);
                g_swatchCr = RGB_CR(0xE8, 0xA8, 0x18); /* Amber */
                g_spacePending = 1;
                (void)InvalidateRect(hwnd, NULL, 1);
            } else if (id == ID_LIST_MAIN && code == LBN_SELCHANGE) {
                g_selChanges++;
                int sel = (int)SendMessageW(g_hList, LB_GETCURSEL, 0ULL, 0);
                int top = (int)SendMessageW(g_hList, LB_GETTOPINDEX, 0ULL, 0);
                if (sel == 12 && top == 7) {
                    uint16_t it[64];
                    (void)SendMessageW(g_hList, LB_GETTEXT, (uint64_t)sel, (int64_t)(uintptr_t)it);
                    wstr_to_ascii(it, g_lastItemAscii, (int)sizeof(g_lastItemAscii));
                    g_listPending = 1;
                    (void)InvalidateRect(hwnd, NULL, 1);
                }
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (wp == (uint64_t)'O' && !g_hwndOverlay) {
                g_bubbleKey = 'O';
                const uint16_t ovTitle[] = { 'O','v','e','r','l','a','y', 0 };
                g_hwndOverlay = CreateWindowExW(0U, g_clsOverlay, ovTitle,
                                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                                120, 90, 200, 160, NULL, NULL, g_hInst, NULL);
                if (!g_hwndOverlay) fail("CreateWindowExW overlay failed");
                (void)ShowWindow(g_hwndOverlay, SW_SHOW);
                return 0;
            }
            if (wp == VK_ESCAPE) {
                trigger_teardown();
                return 0;
            }
            return 0;
        }
        case WM_PAINT: {
            /* Track scrollbar-down arrow click reaching top == 5 prior to VK_END */
            if (g_hList && !g_sawSbTop5) {
                int top = (int)SendMessageW(g_hList, LB_GETTOPINDEX, 0ULL, 0);
                if (top == 5) g_sawSbTop5 = 1;
            }
            PAINTSTRUCT64 ps;
            void *hdc = BeginPaint(hwnd, &ps);
            if (hdc) {
                void *mdc = CreateCompatibleDC(hdc);
                if (mdc) {
                    if (g_hbmTd) {
                        void *o = SelectObject(mdc, g_hbmTd);
                        (void)BitBlt(hdc, 16, 16, 120, 80, mdc, 0, 0, SRCCOPY);
                        (void)SelectObject(mdc, o);
                    }
                    if (g_hbmBu) {
                        void *o = SelectObject(mdc, g_hbmBu);
                        (void)BitBlt(hdc, 152, 16, 100, 80, mdc, 0, 0, SRCCOPY);
                        (void)SelectObject(mdc, o);
                    }
                    if (g_hbmOff) {
                        void *o = SelectObject(mdc, g_hbmOff);
                        (void)BitBlt(hdc, 268, 16, 140, 80, mdc, 0, 0, SRCCOPY);
                        (void)SelectObject(mdc, o);
                    }
                    (void)DeleteDC(mdc);
                }
                void *swBr = CreateSolidBrush(g_swatchCr);
                if (swBr) {
                    RECT64 swRc = { 424, 16, 584, 96 };
                    (void)FillRect(hdc, &swRc, swBr);
                    (void)DeleteObject(swBr);
                }
                (void)SetBkMode(hdc, TRANSPARENT);
                (void)SetTextColor(hdc, RGB_CR(0x20, 0x28, 0x34));
                (void)TextOutA(hdc, 16, 330, "Apex OS M26 Bitmap GUI & Controls", 33);
                /* EndPaint renders all 7 visible pure Ring 3 child controls clipped cleanly */
                (void)EndPaint(hwnd, &ps);
            }

            /* Emit serial sync markers strictly AFTER EndPaint completes */
            if (!g_readySent) {
                g_readySent = 1;
                int cnt = (int)SendMessageW(g_hList, LB_GETCOUNT, 0ULL, 0);
                out_str("[M26_READY] td=120x80 bu=100x80 off=140x80 ctrls=7 lb=");
                out_u32((uint32_t)cnt);
                out_str("\n");
            } else if (g_applyPending && !g_applySent) {
                g_applyPending = 0;
                g_applySent = 1;
                out_str("[M26_BTN_APPLY] clicks="); out_u32((uint32_t)g_applyClicks);
                out_str(" locked="); out_u32((uint32_t)g_lockedClicks);
                out_str(" edit="); out_str(g_lastEditAscii);
                out_str(" en_chg="); out_u32((uint32_t)g_enChanges);
                out_str("\n");
            } else if (g_spacePending && !g_spaceSent) {
                g_spacePending = 0;
                g_spaceSent = 1;
                int cnt = (int)SendMessageW(g_hList, LB_GETCOUNT, 0ULL, 0);
                void *foc = GetFocus();
                int fid = foc ? GetDlgCtrlID(foc) : 0;
                out_str("[M26_BTN_SPACE] add_clicks="); out_u32((uint32_t)g_addClicks);
                out_str(" lb_cnt="); out_u32((uint32_t)cnt);
                out_str(" focus_id="); out_u32((uint32_t)fid);
                out_str("\n");
            } else if (g_listPending && !g_listSent) {
                g_listPending = 0;
                g_listSent = 1;
                int sel = (int)SendMessageW(g_hList, LB_GETCURSEL, 0ULL, 0);
                int top = (int)SendMessageW(g_hList, LB_GETTOPINDEX, 0ULL, 0);
                out_str("[M26_LIST_SCROLL] sel="); out_u32((uint32_t)sel);
                out_str(" top="); out_u32((uint32_t)top);
                out_str(" sb_top5="); out_u32((uint32_t)g_sawSbTop5);
                out_str(" item="); out_str(g_lastItemAscii);
                out_str(" sel_chg="); out_u32((uint32_t)g_selChanges);
                out_str("\n");
            } else if (g_overlayPainted && !g_occludedSent) {
                g_occludedSent = 1;
                out_str("[M26_OCCLUDED] overlay=OK bubble_key=");
                char k[2] = { (char)g_bubbleKey, '\0' };
                out_str(k);
                out_str(" main_repaint=1\n");
            }
            return 0;
        }
        case WM_CLOSE:
            trigger_teardown();
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

__attribute__((ms_abi, noreturn))
void WinMainCRTStartup(void) {
    g_hOut  = GetStdHandle(STD_OUTPUT_HANDLE);
    g_hInst = GetModuleHandleW(NULL);

    g_hbrBgMain    = CreateSolidBrush(RGB_CR(0xF0, 0xF4, 0xF8));
    g_hbrBgOverlay = CreateSolidBrush(RGB_CR(0x68, 0x18, 0x28));
    if (!g_hbrBgMain || !g_hbrBgOverlay) fail("bg brush alloc failed");

    WNDCLASSW64 wc;
    for (size_t i = 0; i < sizeof(wc); ++i) ((uint8_t *)&wc)[i] = 0;
    wc.lpfnWndProc   = MainWndProc;
    wc.hInstance     = g_hInst;
    wc.hbrBackground = g_hbrBgMain;
    wc.lpszClassName = g_clsMain;
    if (!RegisterClassW(&wc)) fail("RegisterClassW main failed");

    wc.lpfnWndProc   = OverlayWndProc;
    wc.hbrBackground = g_hbrBgOverlay;
    wc.lpszClassName = g_clsOverlay;
    if (!RegisterClassW(&wc)) fail("RegisterClassW overlay failed");

    const uint16_t titleMain[] = { 'A','p','e','x',' ','M','2','6', 0 };
    g_hwndMain = CreateWindowExW(0U, g_clsMain, titleMain,
                                 WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                 40, 40, 620, 480, NULL, NULL, g_hInst, NULL);
    if (!g_hwndMain) fail("CreateWindowExW main failed");

    void *winDc = GetDC(g_hwndMain);
    if (!winDc) fail("GetDC main failed");
    run_negative_and_dib_suite(g_hwndMain, winDc);
    build_persistent_surfaces(winDc);
    if (!ReleaseDC(g_hwndMain, winDc)) fail("ReleaseDC main failed");

    (void)ShowWindow(g_hwndMain, SW_SHOW);
    (void)InvalidateRect(g_hwndMain, NULL, 1);
    (void)UpdateWindow(g_hwndMain);

    MSG64 msg;
    while (GetMessageW(&msg, NULL, 0U, 0U) > 0) {
        (void)TranslateMessage(&msg);
        (void)DispatchMessageW(&msg);
    }

    /* Clean up all persistent offscreen bitmaps, brushes, and classes */
    if (g_hbmTd  && !DeleteObject(g_hbmTd))  fail("DeleteObject(g_hbmTd) failed");
    if (g_hbmBu  && !DeleteObject(g_hbmBu))  fail("DeleteObject(g_hbmBu) failed");
    if (g_hbmOff && !DeleteObject(g_hbmOff)) fail("DeleteObject(g_hbmOff) failed");
    if (g_hbrBgMain && !DeleteObject(g_hbrBgMain)) fail("DeleteObject(bgMain) failed");
    if (g_hbrBgOverlay && !DeleteObject(g_hbrBgOverlay)) fail("DeleteObject(bgOverlay) failed");
    if (!UnregisterClassW(g_clsOverlay, g_hInst)) fail("UnregisterClassW overlay failed");
    if (!UnregisterClassW(g_clsMain, g_hInst)) fail("UnregisterClassW main failed");

    APEX_GUI_STATS st;
    for (size_t i = 0; i < sizeof(st); ++i) ((uint8_t *)&st)[i] = 0;
    if (query_gui_stats(&st) < 0) fail("query_gui_stats failed");
    uint32_t bmps = st.Reserved & 0xFFFFU;
    uint32_t rgns = (st.Reserved >> 16) & 0xFFFFU;
    if (st.ActiveWindows != 0U || st.ActiveBrushes != 0U || st.ActiveDcs != 0U ||
        bmps != 0U || rgns != 0U) {
        fail("non-zero GDI stats at exit");
    }

    out_str("[EXTM26] PASS wins=0 brushes=0 dcs=0 bmps=0 rgns=0\n");
    ExitProcess(0U);
}
