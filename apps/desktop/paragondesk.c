/* ============================================================================
 * Paragon OS Milestone 68 — PARAGONDESK.EXE (Decoupled Ring 3 Desktop Shell)
 *
 * Consumes M67 Win32k/Shell32 contracts strictly from Ring 3:
 *   - Creates a topmost taskbar window via SYSCALL64_M67_USER_CREATE_WND
 *   - Reserves bottom 40px taskbar via SystemParametersInfoA(SPI_SETWORKAREA)
 *   - Registers taskbar via SHAppBarMessage(ABM_NEW / ABM_SETPOS)
 *   - Registers shell hook via RegisterShellHookWindow
 *   - Configures layered alpha taskbar via SetLayeredWindowAttributes
 *   - Signals SYSCALL64_M68_MARK_BOOT_OK to Winlogon upon healthy init
 * ============================================================================ */
#include <stdint.h>

#define STD_OUTPUT_HANDLE               ((uint32_t)-11)
#define STATUS_SUCCESS                  0x00000000U
#define SYSCALL64_M67_USER_CREATE_WND   0x2065U
#define SYSCALL64_M68_MARK_BOOT_OK      0x2073U

#define SPI_SETWORKAREA                 0x002FU
#define SPI_GETWORKAREA                 0x0030U
#define LWA_ALPHA                       0x00000002U

#define ABM_NEW                         0x00000000U
#define ABM_SETPOS                      0x00000003U
#define ABE_BOTTOM                      3U

#define M67_WS_VISIBLE                  0x10000000U
#define M67_WS_EX_TOPMOST               0x00000008U
#define M67_WS_EX_TOOLWINDOW            0x00000080U
#define M67_WS_EX_LAYERED               0x00080000U

typedef void     *HANDLE;
typedef void     *HMODULE;
typedef void     *HWND;
typedef uint32_t  DWORD;
typedef uint32_t  UINT;
typedef int       BOOL;
typedef int32_t   LONG;
typedef uint8_t   BYTE;
typedef uintptr_t UINT_PTR;

typedef struct _RECT {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
} RECT;

typedef struct _APPBARDATA {
    DWORD    cbSize;
    HWND     hWnd;
    UINT     uCallbackMessage;
    UINT     uEdge;
    RECT     rc;
    intptr_t lParam;
} APPBARDATA;

typedef struct _M67_WND_CREATE_REQ {
    uint64_t ParentHwnd;
    uint64_t OwnerHwnd;
    uint32_t Style;
    uint32_t ExStyle;
    int32_t  X;
    int32_t  Y;
    int32_t  Width;
    int32_t  Height;
    uint32_t OwnerTid;
    uint32_t Pad;
    char     Title[64];
    uint64_t OutHwnd;
} M67_WND_CREATE_REQ;

typedef BOOL     (__stdcall *PFN_SPIA)(UINT, UINT, void *, UINT);
typedef BOOL     (__stdcall *PFN_RegShellHook)(HWND);
typedef BOOL     (__stdcall *PFN_SetLayered)(HWND, DWORD, BYTE, DWORD);
typedef UINT_PTR (__stdcall *PFN_SHAppBar)(DWORD, APPBARDATA *);

__declspec(dllimport) HANDLE  __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL    __stdcall WriteFile(HANDLE hFile, const void *lpBuffer,
                                                  DWORD nNumberOfBytesToWrite,
                                                  DWORD *lpNumberOfBytesWritten,
                                                  void *lpOverlapped);
__declspec(dllimport) HMODULE __stdcall LoadLibraryA(const char *lpLibFileName);
__declspec(dllimport) void   *__stdcall GetProcAddress(HMODULE hModule, const char *lpProcName);
__declspec(dllimport) void    __stdcall ExitProcess(DWORD uExitCode);

static inline uint32_t sys64_call(uint64_t ord, uint64_t a0, uint64_t a1,
                                  uint64_t a2, uint64_t a3) {
    uint64_t ret = 0;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(ord), "r"(r10), "r"(rdx), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    return (uint32_t)ret;
}

static void desk_puts(HANDLE hOut, const char *s) {
    DWORD len = 0, written = 0;
    while (s[len]) len++;
    if (len > 0) (void)WriteFile(hOut, s, len, &written, (void *)0);
}

static void desk_zero(void *p, uint32_t n) {
    uint8_t *b = (uint8_t *)p;
    for (uint32_t i = 0; i < n; ++i) b[i] = 0U;
}

void mainCRTStartup(void) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    int fails = 0;

    HMODULE hUser32  = LoadLibraryA("USER32.DLL");
    HMODULE hShell32 = LoadLibraryA("SHELL32.DLL");
    if (!hUser32 || !hShell32) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: missing USER32/SHELL32\r\n");
        ExitProcess(1);
    }

    PFN_SPIA pSPI = (PFN_SPIA)(void *)GetProcAddress(hUser32, "SystemParametersInfoA");
    PFN_RegShellHook pRegHook = (PFN_RegShellHook)(void *)GetProcAddress(hUser32, "RegisterShellHookWindow");
    PFN_SetLayered pSetLayered = (PFN_SetLayered)(void *)GetProcAddress(hUser32, "SetLayeredWindowAttributes");
    PFN_SHAppBar pAppBar = (PFN_SHAppBar)(void *)GetProcAddress(hShell32, "SHAppBarMessage");
    if (!pSPI || !pRegHook || !pSetLayered || !pAppBar) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: missing M67 shell exports\r\n");
        ExitProcess(2);
    }

    /* 1. Create a real M67 topmost layered taskbar window */
    M67_WND_CREATE_REQ wreq;
    desk_zero(&wreq, sizeof(wreq));
    wreq.Style   = M67_WS_VISIBLE;
    wreq.ExStyle = M67_WS_EX_TOPMOST | M67_WS_EX_TOOLWINDOW | M67_WS_EX_LAYERED;
    wreq.X = 0; wreq.Y = 728; wreq.Width = 1024; wreq.Height = 40;
    if (sys64_call(SYSCALL64_M67_USER_CREATE_WND, (uint64_t)(uintptr_t)&wreq, 0, 0, 0) != STATUS_SUCCESS ||
        wreq.OutHwnd == 0ULL) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: taskbar window creation\r\n");
        fails++;
    }
    HWND taskbar_hwnd = (HWND)(uintptr_t)wreq.OutHwnd;

    /* 2. Reserve 40px taskbar via SPI_SETWORKAREA (1024x768 -> 1024x728) */
    RECT wa = { 0, 0, 1024, 728 };
    RECT rd = { 0, 0, 0, 0 };
    if (!pSPI(SPI_SETWORKAREA, 0, &wa, 1)) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: SPI_SETWORKAREA\r\n");
        fails++;
    }
    if (!pSPI(SPI_GETWORKAREA, 0, &rd, 0) ||
        rd.right != 1024 || rd.bottom != 728) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: SPI_GETWORKAREA mismatch\r\n");
        fails++;
    }

    /* 3. Register taskbar AppBar via SHELL32.DLL */
    APPBARDATA abd;
    desk_zero(&abd, sizeof(abd));
    abd.cbSize = (DWORD)sizeof(abd);
    abd.hWnd   = taskbar_hwnd;
    abd.uEdge  = ABE_BOTTOM;
    abd.rc.left = 0; abd.rc.top = 728; abd.rc.right = 1024; abd.rc.bottom = 768;
    if (!pAppBar(ABM_NEW, &abd)) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: SHAppBarMessage(ABM_NEW)\r\n");
        fails++;
    }
    if (!pAppBar(ABM_SETPOS, &abd)) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: SHAppBarMessage(ABM_SETPOS)\r\n");
        fails++;
    }

    /* 4. Register shell hook & layered taskbar alpha */
    if (!pRegHook(taskbar_hwnd)) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: RegisterShellHookWindow\r\n");
        fails++;
    }
    if (!pSetLayered(taskbar_hwnd, 0U, 230U, LWA_ALPHA)) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: SetLayeredWindowAttributes\r\n");
        fails++;
    }

    /* 5. Signal healthy boot to Winlogon supervisor (commits LKG) */
    if (sys64_call(SYSCALL64_M68_MARK_BOOT_OK, 0, 0, 0, 0) != STATUS_SUCCESS) {
        desk_puts(hOut, "[PARAGONDESK] FAIL: SYSCALL64_M68_MARK_BOOT_OK\r\n");
        fails++;
    }

    if (fails == 0) {
        desk_puts(hOut, "[PARAGONDESK] READY workarea=1024x728 boot_ok=1\r\n");
        ExitProcess(0);
    } else {
        desk_puts(hOut, "[PARAGONDESK] INIT_FAIL\r\n");
        ExitProcess(1);
    }
}
