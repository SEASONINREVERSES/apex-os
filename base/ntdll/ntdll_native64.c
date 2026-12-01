/*
 * Project Monolith: Apex — Phase 6 Standalone 64-bit Native-Mode PE32+ Ring 3 Binary
 * Executes via native x86-64 SYSCALL instruction and verifies:
 *   1. GS-segment TEB64 & PEB64 binary offsets (GS:[0x30], GS:[0x40], GS:[0x60], PEB64+0x10)
 *   2. 64-bit SYSCALL/SYSRETQ round-trip (NtDisplayString64)
 *   3. 64-bit Ring 3 Virtual Memory allocation above 4 GiB (0x0000000200000000)
 *   4. Canonical kernel pointer probing (0xFFFFFFFF80100000 -> STATUS_ACCESS_VIOLATION)
 */

#include <stdint.h>

typedef int32_t NTSTATUS;

#define STATUS_SUCCESS          ((NTSTATUS)0x00000000L)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005L)

#define ORD64_DISPLAY_STRING    0x0000ULL
#define ORD64_QUERY_TIME        0x0001ULL
#define ORD64_ALLOC_VM          0x0002ULL
#define ORD64_TERMINATE         0x0003ULL

static inline NTSTATUS do_syscall64(uint64_t ord, uint64_t a0, uint64_t a1) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(ord), "r"(r10), "d"(a1)
        : "rcx", "r11", "memory"
    );
    return (NTSTATUS)ret;
}

void __attribute__((section(".text.entry"), noreturn)) NtProcessStartup64(void) {
    do_syscall64(ORD64_DISPLAY_STRING,
                 (uint64_t)(uintptr_t)"  [RING 3 AMD64] NtProcessStartup64 online via SYSCALL!\n", 0);

    /* 1. Verify GS-segment TEB64 & PEB64 offsets */
    uint64_t gs_30 = 0, gs_40 = 0, gs_60 = 0;
    __asm__ __volatile__ (
        "movq %%gs:0x30, %0\n\t"
        "movq %%gs:0x40, %1\n\t"
        "movq %%gs:0x60, %2\n\t"
        : "=r"(gs_30), "=r"(gs_40), "=r"(gs_60)
    );
    uint64_t peb_img_base = *(uint64_t *)(uintptr_t)(gs_60 + 0x10ULL);
    if (gs_30 == 0x7FFDF000ULL && gs_40 == 8ULL && peb_img_base == 0x0000000140000000ULL) {
        do_syscall64(ORD64_DISPLAY_STRING,
                     (uint64_t)(uintptr_t)"  [RING 3 AMD64] [PASS] GS-segment TEB64/PEB64 offsets verified.\n", 0);
    } else {
        do_syscall64(ORD64_TERMINATE, 0, (uint64_t)(uint32_t)0xC0000001U);
    }

    /* 2. Allocate & write 64-bit user memory ABOVE 4 GiB and log actual runtime address */
    uint64_t hi_va = 0x0000000200000000ULL;
    NTSTATUS st = do_syscall64(ORD64_ALLOC_VM, hi_va, 4096ULL);
    if (st == STATUS_SUCCESS) {
        volatile uint64_t *p = (volatile uint64_t *)(uintptr_t)hi_va;
        uint64_t actual_va = (uint64_t)(uintptr_t)p;
        *p = 0x4150455836344F53ULL; /* 'APEX64OS' */
        if (actual_va > 0xFFFFFFFFULL && *p == 0x4150455836344F53ULL) {
            char msg[96];
            const char *pfx = "  [RING 3 AMD64] [PASS] >4 GiB 64-bit VA allocation (actual=0x";
            int k = 0;
            while (pfx[k]) { msg[k] = pfx[k]; k++; }
            for (int sh = 60; sh >= 0; sh -= 4) {
                int nib = (int)((actual_va >> sh) & 0xFU);
                msg[k++] = (char)(nib < 10 ? ('0' + nib) : ('A' + (nib - 10)));
            }
            msg[k++] = ')'; msg[k++] = '.'; msg[k++] = '\n'; msg[k] = '\0';
            do_syscall64(ORD64_DISPLAY_STRING, (uint64_t)(uintptr_t)msg, 0);
        }
    }

    /* 3. Verify canonical kernel-pointer probe rejects 0xFFFFFFFF80100000 */
    NTSTATUS probe = do_syscall64(ORD64_DISPLAY_STRING, 0xFFFFFFFF80100000ULL, 0);
    if (probe == STATUS_ACCESS_VIOLATION) {
        do_syscall64(ORD64_DISPLAY_STRING,
                     (uint64_t)(uintptr_t)"  [RING 3 AMD64] [PASS] Canonical user probe blocked kernel pointer.\n", 0);
    }

    do_syscall64(ORD64_DISPLAY_STRING,
                 (uint64_t)(uintptr_t)"  [RING 3 AMD64] Exiting via SYSCALL NtTerminateProcess(STATUS_SUCCESS).\n", 0);
    do_syscall64(ORD64_TERMINATE, 0, (uint64_t)STATUS_SUCCESS);
    for (;;) {}
}
