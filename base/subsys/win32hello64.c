#include <stdint.h>

typedef void     (__attribute__((ms_abi)) *PFN_SetLastError)(uint32_t);
typedef uint32_t (__attribute__((ms_abi)) *PFN_GetLastError)(void);
typedef int32_t  (__attribute__((ms_abi)) *PFN_WriteConsoleA)(uint64_t, const char *, uint32_t, uint32_t *, void *);
typedef void     (__attribute__((ms_abi)) *PFN_ExitProcess)(uint32_t);

#define IAT_BASE ((volatile uint64_t *)0x0000000140002000ULL)

__attribute__((section(".text.entry")))
void NtProcessStartup64(void) {
    PFN_SetLastError  pSetLastError  = (PFN_SetLastError)(uintptr_t)IAT_BASE[0];
    PFN_GetLastError  pGetLastError  = (PFN_GetLastError)(uintptr_t)IAT_BASE[1];
    PFN_WriteConsoleA pWriteConsoleA = (PFN_WriteConsoleA)(uintptr_t)IAT_BASE[2];
    PFN_ExitProcess   pExitProcess   = (PFN_ExitProcess)(uintptr_t)IAT_BASE[3];

    pSetLastError(0x1337U);
    uint32_t err = pGetLastError();

    uint32_t written = 0;
    if (err == 0x1337U) {
        static const char ok_msg[] =
            "[WIN32HELLO] Dynamic IAT -> KERNEL32.DLL!WriteConsoleA OK (TEB LastError=0x1337 PASS)\n";
        pWriteConsoleA(0xFFFFFFF5ULL, ok_msg, (uint32_t)(sizeof(ok_msg) - 1U), &written, (void *)0);
        pExitProcess(0U);
    } else {
        static const char fail_msg[] = "[WIN32HELLO] FAIL: TEB LastError mismatch\n";
        pWriteConsoleA(0xFFFFFFF5ULL, fail_msg, (uint32_t)(sizeof(fail_msg) - 1U), &written, (void *)0);
        pExitProcess(1U);
    }
}
