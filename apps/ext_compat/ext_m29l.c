/*
 * apps/ext_compat/ext_m29l.c — Milestone 29 (v0.4.0) leak-on-exit & fault child helper
 *
 * Modes (parsed from GetCommandLineA()):
 *   --leak  (default): acquires open FAT32 read & write file handles, a directory
 *                      enumeration handle, an anonymous pipe (both ends), an Event,
 *                      an owned Mutex, a Semaphore, VirtualAlloc (64 KiB), HeapAlloc
 *                      (4 KiB), a top-level window, solid brush, memory DC, 16x16
 *                      32-bpp DIB section, and rectangular HRGN; writes "LEAK_ARMED\n"
 *                      to stdout; exits via ExitProcess(7) WITHOUT closing anything.
 *   --fault          : acquires open file, pipe, Event, and VirtualAlloc (64 KiB);
 *                      writes "FAULT_ARMED\n" to stdout; intentionally faults on
 *                      unmapped user VA 0x0000000000001000 so the kernel terminates
 *                      only this child with STATUS_ACCESS_VIOLATION (0xC0000005)
 *                      and reclaims 100% of its resources.
 *
 * Built with upstream MinGW-w64 (-nostdlib -fno-builtin). Zero new DLL exports.
 */
#include <stddef.h>
#include <stdint.h>

#define STD_OUTPUT_HANDLE       0xFFFFFFF5U
#define INVALID_HANDLE_VALUE    ((void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL)
#define GENERIC_READ            0x80000000U
#define GENERIC_WRITE           0x40000000U
#define FILE_SHARE_READ         0x00000001U
#define CREATE_ALWAYS           2U
#define OPEN_EXISTING           3U
#define FILE_ATTRIBUTE_NORMAL   0x00000080U
#define MEM_COMMIT              0x00001000U
#define MEM_RESERVE             0x00002000U
#define PAGE_READWRITE          0x04U
#define BI_RGB                  0U
#define DIB_RGB_COLORS          0U

typedef struct _M29L_FIND_DATAA {
    uint32_t dwFileAttributes;
    uint32_t ftCreationTime[2];
    uint32_t ftLastAccessTime[2];
    uint32_t ftLastWriteTime[2];
    uint32_t nFileSizeHigh;
    uint32_t nFileSizeLow;
    uint32_t dwReserved0;
    uint32_t dwReserved1;
    char     cFileName[260];
    char     cAlternateFileName[14];
    uint8_t  pad[2];
} M29L_FIND_DATAA;

typedef struct _M29L_WNDCLASSW {
    uint32_t        style;
    uint32_t        pad0;
    void           *lpfnWndProc;
    int32_t         cbClsExtra;
    int32_t         cbWndExtra;
    void           *hInstance;
    void           *hIcon;
    void           *hCursor;
    void           *hbrBackground;
    const uint16_t *lpszMenuName;
    const uint16_t *lpszClassName;
} M29L_WNDCLASSW;

typedef struct _M29L_BMIH {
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
} M29L_BMIH;

typedef struct _M29L_BMI {
    M29L_BMIH bmiHeader;
    uint32_t  bmiColors[1];
} M29L_BMI;

__attribute__((dllimport, ms_abi)) void    *GetStdHandle(uint32_t nStdHandle);
__attribute__((dllimport, ms_abi)) int32_t  WriteFile(void *hFile, const void *buf, uint32_t n, uint32_t *wr, void *ov);
__attribute__((dllimport, ms_abi)) char    *GetCommandLineA(void);
__attribute__((dllimport, ms_abi)) void    *CreateFileA(const char *path, uint32_t access, uint32_t share, void *sa, uint32_t disp, uint32_t flags, void *tmpl);
__attribute__((dllimport, ms_abi)) void    *FindFirstFileA(const char *pat, M29L_FIND_DATAA *fd);
__attribute__((dllimport, ms_abi)) int32_t  CreatePipe(void **hr, void **hw, void *sa, uint32_t sz);
__attribute__((dllimport, ms_abi)) void    *CreateEventA(void *sa, int32_t manual, int32_t init, const char *name);
__attribute__((dllimport, ms_abi)) void    *CreateMutexA(void *sa, int32_t init_owner, const char *name);
__attribute__((dllimport, ms_abi)) void    *CreateSemaphoreA(void *sa, int32_t init_cnt, int32_t max_cnt, const char *name);
__attribute__((dllimport, ms_abi)) void    *VirtualAlloc(void *addr, size_t sz, uint32_t type, uint32_t prot);
__attribute__((dllimport, ms_abi)) void    *GetProcessHeap(void);
__attribute__((dllimport, ms_abi)) void    *HeapAlloc(void *heap, uint32_t flags, size_t bytes);
__attribute__((dllimport, ms_abi)) void    *GetModuleHandleW(const uint16_t *name);
__attribute__((dllimport, ms_abi, noreturn)) void ExitProcess(uint32_t code);

__attribute__((dllimport, ms_abi)) uint16_t RegisterClassW(const M29L_WNDCLASSW *wc);
__attribute__((dllimport, ms_abi)) void    *CreateWindowExW(uint32_t ex, const uint16_t *cls, const uint16_t *title, uint32_t style, int32_t x, int32_t y, int32_t w, int32_t h, void *parent, void *menu, void *inst, void *param);
__attribute__((dllimport, ms_abi)) int64_t  DefWindowProcW(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp);

__attribute__((dllimport, ms_abi)) void    *CreateSolidBrush(uint32_t color);
__attribute__((dllimport, ms_abi)) void    *CreateCompatibleDC(void *hdc);
__attribute__((dllimport, ms_abi)) void    *CreateDIBSection(void *hdc, const M29L_BMI *bmi, uint32_t usage, void **bits, void *sec, uint32_t off);
__attribute__((dllimport, ms_abi)) void    *SelectObject(void *hdc, void *obj);
__attribute__((dllimport, ms_abi)) void    *CreateRectRgn(int32_t l, int32_t t, int32_t r, int32_t b);

static M29L_FIND_DATAA g_FindData;

static void zero_bytes(void *p, size_t n) {
    volatile uint8_t *b = (volatile uint8_t *)p;
    for (size_t i = 0; i < n; ++i) b[i] = 0U;
}

static int has_substr(const char *hay, const char *ndl) {
    if (!hay || !ndl) return 0;
    for (size_t i = 0; hay[i] != '\0'; ++i) {
        size_t j = 0;
        while (ndl[j] != '\0' && hay[i + j] == ndl[j]) j++;
        if (ndl[j] == '\0') return 1;
    }
    return 0;
}

static void write_stdout(const char *s, uint32_t len) {
    void *ho = GetStdHandle(STD_OUTPUT_HANDLE);
    uint32_t wr = 0U;
    (void)WriteFile(ho, s, len, &wr, NULL);
}

static __attribute__((ms_abi)) int64_t leak_wnd_proc(void *hwnd, uint32_t msg, uint64_t wp, int64_t lp) {
    return DefWindowProcW(hwnd, msg, wp, lp);
}

__attribute__((ms_abi, noreturn))
void mainCRTStartup(void) {
    const char *cmd = GetCommandLineA();
    int fault_mode = has_substr(cmd, "--fault");

    /* Acquire file, pipe, Event, and VirtualAlloc in both modes */
    void *h_rd = CreateFileA("\\APEX\\M13FIX.TXT", GENERIC_READ, FILE_SHARE_READ,
                             NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h_rd == INVALID_HANDLE_VALUE) ExitProcess(91U);

    void *p_rd = NULL, *p_wr = NULL;
    if (!CreatePipe(&p_rd, &p_wr, NULL, 0U)) ExitProcess(92U);
    {
        static const char pmsg[8] = "LEAKPIPE";
        uint32_t pwr = 0U;
        if (!WriteFile(p_wr, pmsg, 8U, &pwr, NULL) || pwr != 8U) ExitProcess(93U);
    }

    void *h_ev = CreateEventA(NULL, 1, 0, NULL);
    if (!h_ev) ExitProcess(94U);

    uint8_t *va = (uint8_t *)VirtualAlloc(NULL, 65536U, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!va) ExitProcess(95U);
    va[0] = 0x5AU;
    va[65535] = 0xA5U;

    if (fault_mode) {
        write_stdout("FAULT_ARMED\n", 12U);
        volatile uint32_t *bad = (volatile uint32_t *)(uintptr_t)0x0000000000001000ULL;
        *bad = 0xDEADBEEFU;
        /* Should never be reached */
        ExitProcess(99U);
    }

    /* Full --leak mode: also leak writable FAT32 handle, find, mutex, sem, heap, GUI/GDI */
    void *h_wr = CreateFileA("\\M29\\LEAKTMP.TXT", GENERIC_WRITE, 0U,
                             NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h_wr == INVALID_HANDLE_VALUE) ExitProcess(81U);
    {
        static const char fmsg[16] = "M29-LEAK-PAYLOAD";
        uint32_t fwr = 0U;
        if (!WriteFile(h_wr, fmsg, 16U, &fwr, NULL) || fwr != 16U) ExitProcess(82U);
    }

    zero_bytes(&g_FindData, sizeof(g_FindData));
    void *h_find = FindFirstFileA("\\APEX\\*", &g_FindData);
    if (h_find == INVALID_HANDLE_VALUE) ExitProcess(83U);

    void *h_mtx = CreateMutexA(NULL, 1, NULL);
    void *h_sem = CreateSemaphoreA(NULL, 1, 4, NULL);
    if (!h_mtx || !h_sem) ExitProcess(84U);

    void *hp = GetProcessHeap();
    uint8_t *hb = (uint8_t *)HeapAlloc(hp, 0U, 4096U);
    if (!hb) ExitProcess(85U);
    hb[0] = 0x11U;
    hb[4095] = 0x22U;

    /* Hidden top-level window + brush + memDC + 16x16 DIB + HRGN — left open deliberately */
    void *hinst = GetModuleHandleW(NULL);
    M29L_WNDCLASSW wc;
    zero_bytes(&wc, sizeof(wc));
    wc.lpfnWndProc   = (void *)leak_wnd_proc;
    wc.hInstance     = hinst;
    wc.lpszClassName = u"M29LeakWnd";
    if (!RegisterClassW(&wc)) ExitProcess(86U);

    void *hwnd = CreateWindowExW(0U, u"M29LeakWnd", u"M29Leak", 0U,
                                 16, 16, 120, 80, NULL, NULL, hinst, NULL);
    if (!hwnd) ExitProcess(87U);

    void *hbr = CreateSolidBrush(0x00336699U);
    void *hdc = CreateCompatibleDC(NULL);
    M29L_BMI bmi;
    zero_bytes(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize        = (uint32_t)sizeof(M29L_BMIH);
    bmi.bmiHeader.biWidth       = 16;
    bmi.bmiHeader.biHeight      = -16; /* top-down */
    bmi.bmiHeader.biPlanes      = 1U;
    bmi.bmiHeader.biBitCount    = 32U;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    void *hbm  = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0U);
    void *hrgn = CreateRectRgn(0, 0, 16, 16);
    if (!hbr || !hdc || !hbm || !bits || !hrgn) ExitProcess(88U);
    ((uint32_t *)bits)[0] = 0xFF112233U;
    (void)SelectObject(hdc, hbm);

    write_stdout("LEAK_ARMED\n", 11U);
    /* Deliberately exit with code 7 without closing or destroying any handle/object */
    ExitProcess(7U);
}
