#include <stdint.h>

#define SYSCALL64_QUERY_SYSTEM_TIME 0x0001ULL
#define SYSCALL64_ALLOC_VM          0x0002ULL
#define SYSCALL64_PROTECT_VM        0x0009ULL
#define SYSCALL64_FREE_VM           0x000AULL
#define SYSCALL64_LDR_LOAD_DLL      0x000DULL
#define SYSCALL64_EXIT_THREAD       0x0015ULL

#define PAGE64_USER 0x0000000000000004ULL
#define PAGE64_RW   0x0000000000000002ULL
#define PAGE64_NX   0x8000000000000000ULL

typedef struct _M14_SHARED_STATE {
    volatile uint64_t a_iters;
    volatile uint64_t b_iters;
    volatile uint64_t a_syscalls;
    volatile uint64_t b_syscalls;
    volatile uint64_t a_failpaths;
    volatile uint64_t b_failpaths;
    volatile uint64_t a_simd_ok;
    volatile uint64_t b_simd_ok;
    volatile uint64_t a_teb_ok;
    volatile uint64_t b_teb_ok;
    volatile uint64_t a_done;
    volatile uint64_t b_done;
    volatile uint64_t last_tid;
    volatile uint64_t alternations;
} M14_SHARED_STATE;

static inline int32_t do_syscall4(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret), "+r"(r10), "+r"(rdx), "+r"(r8), "+r"(r9)
        : "a"(num)
        : "rcx", "r11", "memory"
    );
    return (int32_t)(uint32_t)ret;
}

static inline uint64_t read_teb_tid(void) {
    uint64_t tid = 0;
    __asm__ __volatile__ ("movq %%gs:0x48, %0" : "=r"(tid));
    return tid;
}

__attribute__((section(".text.entry")))
void Preempt64TestEntry(void) {
    volatile M14_SHARED_STATE *shm = (volatile M14_SHARED_STATE *)(uintptr_t)0x0000000060000000ULL;
    uint64_t tid = read_teb_tid(); /* 1 = Thread A, 2 = Thread B */

    uint64_t pat0[2] __attribute__((aligned(16)));
    uint64_t pat1[2] __attribute__((aligned(16)));
    uint64_t chk0[2] __attribute__((aligned(16)));
    uint64_t chk1[2] __attribute__((aligned(16)));

    if (tid == 1ULL) {
        pat0[0] = 0x1122334455667788ULL; pat0[1] = 0x99AABBCCDDEEFF00ULL;
        pat1[0] = 0x0123456789ABCDEFULL; pat1[1] = 0xFEDCBA9876543210ULL;
        shm->a_simd_ok = 1ULL;
        shm->a_teb_ok  = 1ULL;
    } else {
        pat0[0] = 0xCAFEBABE12345678ULL; pat0[1] = 0xDEADBEEF87654321ULL;
        pat1[0] = 0xA5A5A5A55A5A5A5AULL; pat1[1] = 0x3C3C3C3CC3C3C3C3ULL;
        shm->b_simd_ok = 1ULL;
        shm->b_teb_ok  = 1ULL;
    }

    __asm__ __volatile__ (
        "movdqu (%0), %%xmm0\n\t"
        "movdqu (%1), %%xmm1\n\t"
        :: "r"(pat0), "r"(pat1) : "memory"
    );

    uint64_t priv_va = (tid == 1ULL) ? 0x0000000061000000ULL : 0x0000000062000000ULL;
    static const char missing_dll[] = "NONEXISTENT_M14.DLL";
    uint64_t dummy_info[4];
    const uint64_t target = 64ULL;

    /*
     * Mutual-progress contention loop with ZERO voluntary yields or sleeps.
     * Under a cooperative scheduler this loop would spin forever; only hardware
     * PIT IRQ0 timer preemption allows both threads to reach `target`.
     */
    while (shm->a_iters < target || shm->b_iters < target || shm->alternations < 8ULL) {
        if (shm->last_tid != tid) {
            shm->last_tid = tid;
            shm->alternations++;
        }
        /* Pure Ring 3 compute burst so IRQ0 preempts inside user code */
        volatile uint64_t spin = 0;
        for (uint64_t k = 0; k < 100000ULL; ++k) {
            spin += k ^ tid;
        }
        (void)spin;

        /* Verify SSE2 XMM0 & XMM1 survived preemption intact */
        __asm__ __volatile__ (
            "movdqu %%xmm0, (%0)\n\t"
            "movdqu %%xmm1, (%1)\n\t"
            :: "r"(chk0), "r"(chk1) : "memory"
        );
        if (chk0[0] != pat0[0] || chk0[1] != pat0[1] ||
            chk1[0] != pat1[0] || chk1[1] != pat1[1]) {
            if (tid == 1ULL) shm->a_simd_ok = 0ULL;
            else             shm->b_simd_ok = 0ULL;
        }

        /* Verify per-thread TEB64 GS_BASE survived preemption intact */
        if (read_teb_tid() != tid) {
            if (tid == 1ULL) shm->a_teb_ok = 0ULL;
            else             shm->b_teb_ok = 0ULL;
        }

        /* Exercise user/kernel SYSCALL transitions + shared MM & Loader locks */
        uint64_t ts = 0;
        (void)do_syscall4(SYSCALL64_QUERY_SYSTEM_TIME, (uint64_t)(uintptr_t)&ts, 0, 0, 0);

        int32_t alloc_st = do_syscall4(SYSCALL64_ALLOC_VM, priv_va, 4096ULL, PAGE64_USER | PAGE64_RW | PAGE64_NX, 0);
        if (alloc_st == 0) {
            *(volatile uint64_t *)(uintptr_t)priv_va = tid;
            (void)do_syscall4(SYSCALL64_PROTECT_VM, priv_va, 4096ULL, PAGE64_USER | PAGE64_NX, 0);
            (void)do_syscall4(SYSCALL64_FREE_VM, priv_va, 4096ULL, 0, 0);
        }

        /* Exercise shared-state failure paths under preemption */
        int32_t fp1 = do_syscall4(SYSCALL64_ALLOC_VM, 0xFFFF800000000000ULL, 4096ULL, PAGE64_USER | PAGE64_RW | PAGE64_NX, 0);
        int32_t fp2 = do_syscall4(SYSCALL64_PROTECT_VM, 0x0000000063000000ULL, 4096ULL, PAGE64_USER | PAGE64_NX, 0);
        int32_t fp3 = do_syscall4(SYSCALL64_LDR_LOAD_DLL, (uint64_t)(uintptr_t)missing_dll, (uint64_t)(uintptr_t)dummy_info, 0, 0);

        if (tid == 1ULL) {
            shm->a_iters++;
            shm->a_syscalls++;
            if (fp1 < 0 && fp2 < 0 && fp3 < 0) shm->a_failpaths++;
        } else {
            shm->b_iters++;
            shm->b_syscalls++;
            if (fp1 < 0 && fp2 < 0 && fp3 < 0) shm->b_failpaths++;
        }
    }

    if (tid == 1ULL) shm->a_done = 1ULL;
    else             shm->b_done = 1ULL;

    (void)do_syscall4(SYSCALL64_EXIT_THREAD, 0ULL, 0ULL, 0ULL, 0ULL);
    for (;;) {}
}
