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

static volatile uint32_t g_AttachCount = 0U;

__declspec(dllexport)
uint32_t __attribute__((ms_abi)) ExtM17GetAttachCount(void) {
    return g_AttachCount;
}

int32_t __attribute__((ms_abi)) DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst;
    (void)reserved;
    volatile M17_RENDEZVOUS *rv = (volatile M17_RENDEZVOUS *)(uintptr_t)M17_RV_VA;
    if (reason == 1U) {
        g_AttachCount++;
        rv->a_attach_count++;
        if (rv->arm_attach_barrier) {
            rv->a_in_attach = 1U;
            while (rv->b_entering_load == 0U) {
                __asm__ __volatile__ ("pause" ::: "memory");
            }
            /* Hold LOADING state briefly so Thread B deterministically hits STATUS_PENDING */
            for (volatile uint32_t spin = 0; spin < 250000U; ++spin) {
                __asm__ __volatile__ ("pause" ::: "memory");
            }
        }
        return 1;
    }
    if (reason == 0U) {
        rv->a_detach_count++;
        if (rv->arm_detach_barrier) {
            rv->a_in_detach = 1U;
            while (rv->b_probed_unloading == 0U) {
                __asm__ __volatile__ ("pause" ::: "memory");
            }
        }
        return 1;
    }
    return 1;
}
