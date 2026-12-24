/* ============================================================================
 * Paragon OS Milestone 68 — WINLOGON.EXE (Ring 3 Session Supervisor)
 *
 * Manages the Ring 3 desktop shell lifecycle via M68 kernel contracts:
 *   - Reads HKLM\...\Winlogon\Shell (default: \APEX\PRGNDESK.EXE)
 *   - Enforces crash-only respawn (clean exit 0 / STATUS_CONTROL_C_EXIT -> STOP;
 *     abnormal exit 0xC0000005 -> RESPAWN_SHELL up to 2x; >=3x -> FALLBACK_CMD)
 *   - Supports swappable Shell= values with LastKnownGood (LKG) rollback
 * ============================================================================ */
#include <stdint.h>

#define STD_OUTPUT_HANDLE               ((uint32_t)-11)
#define STATUS_SUCCESS                  0x00000000U
#define STATUS_CONTROL_C_EXIT           0xC000013AU
#define STATUS_ACCESS_VIOLATION         0xC0000005U

#define SYSCALL64_M68_GET_SHELL_PATH    0x2070U
#define SYSCALL64_M68_SET_SHELL_PATH    0x2071U
#define SYSCALL64_M68_REPORT_SHELL_EXIT 0x2072U
#define SYSCALL64_M68_MARK_BOOT_OK      0x2073U
#define SYSCALL64_M68_TRIGGER_ROLLBACK  0x2077U

#define M68_ACTION_STOP                 0U
#define M68_ACTION_RESPAWN_SHELL        1U
#define M68_ACTION_FALLBACK_CMD         2U
#define M68_MAX_SHELL_PATH              128U

typedef void    *HANDLE;
typedef uint32_t DWORD;
typedef int      BOOL;

typedef struct _M68_SHELL_EXIT_REQ {
    uint32_t ShellPid;
    uint32_t ExitStatus;
    uint32_t OutAction;
    uint32_t Pad;
    char     OutNextPath[M68_MAX_SHELL_PATH];
} M68_SHELL_EXIT_REQ;

__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL   __stdcall WriteFile(HANDLE hFile, const void *lpBuffer,
                                                 DWORD nNumberOfBytesToWrite,
                                                 DWORD *lpNumberOfBytesWritten,
                                                 void *lpOverlapped);
__declspec(dllimport) void   __stdcall ExitProcess(DWORD uExitCode);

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

static void wlog_puts(HANDLE hOut, const char *s) {
    DWORD len = 0, written = 0;
    while (s[len]) len++;
    if (len > 0) (void)WriteFile(hOut, s, len, &written, (void *)0);
}

static int wlog_streq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void wlog_zero(void *p, uint32_t n) {
    uint8_t *b = (uint8_t *)p;
    for (uint32_t i = 0; i < n; ++i) b[i] = 0U;
}

void mainCRTStartup(void) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    char shell_path[M68_MAX_SHELL_PATH];
    M68_SHELL_EXIT_REQ req;
    int fails = 0;

    wlog_puts(hOut, "[WINLOGON] Starting Ring 3 session supervisor...\r\n");

    /* 1. Verify default Shell= path is \APEX\PRGNDESK.EXE */
    wlog_zero(shell_path, sizeof(shell_path));
    if (sys64_call(SYSCALL64_M68_GET_SHELL_PATH, (uint64_t)(uintptr_t)shell_path,
                   sizeof(shell_path), 0, 0) != STATUS_SUCCESS ||
        !wlog_streq(shell_path, "\\APEX\\PRGNDESK.EXE")) {
        wlog_puts(hOut, "[WINLOGON] FAIL: default Shell= mismatch\r\n");
        fails++;
    }

    /* 2. Clean exit (0) -> STOP (no auto-respawn) */
    wlog_zero(&req, sizeof(req));
    req.ShellPid = 4100U;
    req.ExitStatus = 0U;
    if (sys64_call(SYSCALL64_M68_REPORT_SHELL_EXIT, (uint64_t)(uintptr_t)&req,
                   0, 0, 0) != STATUS_SUCCESS ||
        req.OutAction != M68_ACTION_STOP) {
        wlog_puts(hOut, "[WINLOGON] FAIL: clean exit 0 should STOP\r\n");
        fails++;
    }

    /* 3. STATUS_CONTROL_C_EXIT (0xC000013A) -> STOP (no auto-respawn) */
    wlog_zero(&req, sizeof(req));
    req.ShellPid = 4101U;
    req.ExitStatus = STATUS_CONTROL_C_EXIT;
    if (sys64_call(SYSCALL64_M68_REPORT_SHELL_EXIT, (uint64_t)(uintptr_t)&req,
                   0, 0, 0) != STATUS_SUCCESS ||
        req.OutAction != M68_ACTION_STOP) {
        wlog_puts(hOut, "[WINLOGON] FAIL: Ctrl-C exit should STOP\r\n");
        fails++;
    }

    /* 4. Crash-only respawn: crashes 1 & 2 -> RESPAWN_SHELL; crash 3 -> FALLBACK_CMD */
    for (uint32_t c = 1U; c <= 3U; ++c) {
        wlog_zero(&req, sizeof(req));
        req.ShellPid = 4200U + c;
        req.ExitStatus = STATUS_ACCESS_VIOLATION;
        uint32_t st = sys64_call(SYSCALL64_M68_REPORT_SHELL_EXIT,
                                 (uint64_t)(uintptr_t)&req, 0, 0, 0);
        uint32_t want = (c < 3U) ? M68_ACTION_RESPAWN_SHELL : M68_ACTION_FALLBACK_CMD;
        if (st != STATUS_SUCCESS || req.OutAction != want) {
            wlog_puts(hOut, "[WINLOGON] FAIL: crash respawn policy mismatch\r\n");
            fails++;
        }
        if (c == 3U && !wlog_streq(req.OutNextPath, "\\APEX\\CMD.EXE")) {
            wlog_puts(hOut, "[WINLOGON] FAIL: 3x crash did not fallback to CMD.EXE\r\n");
            fails++;
        }
    }

    /* 5. Swappable Shell= (\APEX\WO8QT.EXE) + LKG rollback -> \APEX\PRGNDESK.EXE */
    const char *alt_shell = "\\APEX\\WO8QT.EXE";
    if (sys64_call(SYSCALL64_M68_SET_SHELL_PATH, (uint64_t)(uintptr_t)alt_shell,
                   0ULL, 0, 0) != STATUS_SUCCESS) {
        wlog_puts(hOut, "[WINLOGON] FAIL: SetShellPath(WO8QT) failed\r\n");
        fails++;
    }
    wlog_zero(shell_path, sizeof(shell_path));
    if (sys64_call(SYSCALL64_M68_GET_SHELL_PATH, (uint64_t)(uintptr_t)shell_path,
                   sizeof(shell_path), 0, 0) != STATUS_SUCCESS ||
        !wlog_streq(shell_path, alt_shell)) {
        wlog_puts(hOut, "[WINLOGON] FAIL: swapped Shell= readback mismatch\r\n");
        fails++;
    }
    if (sys64_call(SYSCALL64_M68_TRIGGER_ROLLBACK, 0, 0, 0, 0) != STATUS_SUCCESS) {
        wlog_puts(hOut, "[WINLOGON] FAIL: LKG rollback failed\r\n");
        fails++;
    }
    wlog_zero(shell_path, sizeof(shell_path));
    if (sys64_call(SYSCALL64_M68_GET_SHELL_PATH, (uint64_t)(uintptr_t)shell_path,
                   sizeof(shell_path), 0, 0) != STATUS_SUCCESS ||
        !wlog_streq(shell_path, "\\APEX\\PRGNDESK.EXE")) {
        wlog_puts(hOut, "[WINLOGON] FAIL: LKG rollback did not restore PRGNDESK.EXE\r\n");
        fails++;
    }

    /* Restore boot_ok=1 after LKG rollback verification */
    (void)sys64_call(SYSCALL64_M68_MARK_BOOT_OK, 0, 0, 0, 0);

    if (fails == 0) {
        wlog_puts(hOut, "[WINLOGON] SUPERVISION_PASS\r\n");
        ExitProcess(0);
    } else {
        wlog_puts(hOut, "[WINLOGON] SUPERVISION_FAIL\r\n");
        ExitProcess(1);
    }
}
