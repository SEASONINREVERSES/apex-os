#include <stdint.h>

#define M17_RV_VA 0x0000000068000000ULL

typedef struct _M17_RENDEZVOUS {
    volatile uint32_t arm_attach_barrier;
    volatile uint32_t a_in_attach;
    volatile uint32_t b_entering_load;
    volatile uint32_t a_attach_count;
    volatile uint32_t arm_detach_barrier;
    volatile uint32_t a_in_detach;
    volatile uint32_t b_probed_unloading;
    volatile uint32_t a_detach_count;
    volatile uint32_t fail_in_attach;
    volatile uint32_t mod_loaded;
    volatile uint32_t fail_returned;
    volatile uint32_t pad;
    volatile uint64_t unload_hmod;
} M17_RENDEZVOUS;

int32_t __attribute__((ms_abi)) DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst;
    (void)reserved;
    volatile M17_RENDEZVOUS *rv = (volatile M17_RENDEZVOUS *)(uintptr_t)M17_RV_VA;
    if (reason == 1U) {
        rv->fail_in_attach = 1U;
        while (rv->mod_loaded == 0U) {
            __asm__ __volatile__ ("pause" ::: "memory");
        }
        return 0; /* Deliberate DLL_PROCESS_ATTACH failure for rollback test */
    }
    return 1;
}
