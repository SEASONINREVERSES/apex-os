/* ============================================================================
 * Paragon OS Milestone 68 — M68CRASH.EXE (Ring 3 Controlled Crash Containment)
 *
 * Intentionally triggers a Ring 3 0xC0000005 access violation (CR2=0x42)
 * to prove live Ring 0 containment + M68CrashCollectOutOfProcess capture
 * without panicking the kernel or leaking kernel pool/PFN resources.
 * ============================================================================ */
#include <windows.h>
#include <stdio.h>
#include <stdint.h>

int main(void) {
    printf("[M68CRASH] Triggering deliberate Ring 3 0xC0000005 fault at 0x42...\n");
    fflush(stdout);
    volatile uint64_t *bad = (volatile uint64_t *)(uintptr_t)0x0000000000000042ULL;
    *bad = 0xDEADBEEFCAFEBABEULL;
    printf("[M68CRASH] FAIL: fault did not trap!\n");
    return 1;
}
