/*
 * Project Monolith: Apex — Phase 17 Deployable Ring 3 PE32+ KERNEL32.DLL
 * Implements real Win32 x64 (MS ABI: RCX, RDX, R8, R9) exported functions
 * backed by TEB64 (GS:[0x68]) and Apex amd64 SYSCALLs.
 */
#include <stdint.h>

#define SYSCALL64_DISPLAY_STRING     0x0000ULL
#define SYSCALL64_QUERY_SYSTEM_TIME  0x0001ULL
#define SYSCALL64_TERMINATE_PROCESS  0x0003ULL
#define SYSCALL64_WRITE_CONSOLE      0x0008ULL

static inline int64_t apex_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    int64_t ret;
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
    return ret;
}

__attribute__((ms_abi, section(".text.entry")))
int32_t DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}

__attribute__((ms_abi))
uint32_t GetLastError(void) {
    uint32_t err;
    __asm__ __volatile__ ("movl %%gs:0x68, %0" : "=r"(err));
    return err;
}

__attribute__((ms_abi))
void SetLastError(uint32_t err) {
    __asm__ __volatile__ ("movl %0, %%gs:0x68" : : "r"(err) : "memory");
}

__attribute__((ms_abi))
uint64_t GetTickCount64(void) {
    uint64_t ticks = 0;
    apex_syscall4(SYSCALL64_QUERY_SYSTEM_TIME, (uint64_t)(uintptr_t)&ticks, 0, 0, 0);
    return ticks * 10ULL;
}

__attribute__((ms_abi))
uint64_t GetStdHandle(uint32_t std_handle) {
    if (std_handle == 0xFFFFFFF6U || std_handle == 0xFFFFFFF5U || std_handle == 0xFFFFFFF4U) {
        return (uint64_t)std_handle;
    }
    SetLastError(6U);
    return 0xFFFFFFFFFFFFFFFFULL;
}

__attribute__((ms_abi))
int32_t WriteConsoleA(uint64_t handle, const char *buf, uint32_t len, uint32_t *written, void *reserved) {
    (void)handle; (void)reserved;
    if (!buf && len > 0U) {
        if (written) *written = 0U;
        SetLastError(87U);
        return 0;
    }
    uint32_t total = 0U;
    while (total < len) {
        uint32_t chunk = len - total;
        if (chunk > 4096U) chunk = 4096U;
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_WRITE_CONSOLE,
                                   (uint64_t)(uintptr_t)(buf + total),
                                   (uint64_t)chunk, 0, 0);
        if (st < 0) {
            if (written) *written = total;
            SetLastError(998U);
            return 0;
        }
        total += chunk;
    }
    if (written) *written = total;
    SetLastError(0U);
    return 1;
}

__attribute__((ms_abi))
void ExitProcess(uint32_t exit_code) {
    apex_syscall4(SYSCALL64_TERMINATE_PROCESS, 0, (uint64_t)exit_code, 0, 0);
    for (;;) {}
}
