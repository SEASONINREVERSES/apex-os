/*
 * Project Monolith: Apex — Phase 17 External-Style Win32 PE32+ Console Test
 * Contains ZERO hardcoded Apex syscall numbers. All OS interactions go through
 * the PE32+ Import Address Table (IAT) dynamically bound to KERNEL32.DLL by apex_ldr!
 */
#include <stdint.h>

typedef void     (__attribute__((ms_abi)) *PFN_SetLastError)(uint32_t);
typedef uint32_t (__attribute__((ms_abi)) *PFN_GetLastError)(void);
typedef int32_t  (__attribute__((ms_abi)) *PFN_WriteConsoleA)(uint64_t, const char *, uint32_t, uint32_t *, void *);
typedef void     (__attribute__((ms_abi)) *PFN_ExitProcess)(uint32_t);

#define IAT_BASE ((volatile uint64_t *)0x0000000140002000ULL)

__attribute__((section(".text.entry")))
void Win32HelloEntry(void) {
    PFN_SetLastError  pSetLastError  = (PFN_SetLastError)(uintptr_t)IAT_BASE[0];
    PFN_GetLastError  pGetLastError  = (PFN_GetLastError)(uintptr_t)IAT_BASE[1];
    PFN_WriteConsoleA pWriteConsoleA = (PFN_WriteConsoleA)(uintptr_t)IAT_BASE[2];
    PFN_ExitProcess   pExitProcess   = (PFN_ExitProcess)(uintptr_t)IAT_BASE[3];

    pSetLastError(0x1337U);
    uint32_t err = pGetLastError();

    uint32_t bad_written = 99U;
    int32_t bad_ok = pWriteConsoleA(0xFFFFFFF5ULL, (const char *)0xFFFF800000000000ULL, 8U, &bad_written, (void *)0);

    uint32_t written = 0;
    if (err == 0x1337U && bad_ok == 0 && bad_written == 0U) {
        static const char ok_msg[] =
            "[WIN32HELLO] Dynamic IAT -> KERNEL32.DLL!WriteConsoleA OK (TEB LastError=0x1337 PASS)\nTRAILING_IGNORED";
        pWriteConsoleA(0xFFFFFFF5ULL, ok_msg, 86U, &written, (void *)0);
        pExitProcess(0U);
    } else {
        static const char fail_msg[] =
            "[WIN32HELLO] FAIL: TEB LastError or WriteConsoleA bounds check failed\n";
        pWriteConsoleA(0xFFFFFFF5ULL, fail_msg, (uint32_t)(sizeof(fail_msg) - 1U), &written, (void *)0);
        pExitProcess(1U);
    }
}
