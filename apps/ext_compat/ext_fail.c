/*
 * Auberon-OS Milestone 12 — External MinGW-w64 PE32+ Failing-Init DLL (EXTFAIL.DLL)
 * Returns FALSE from DllMain(DLL_PROCESS_ATTACH) to verify atomic loader rollback
 * leaves 0 stale modules and 0 leaked physical pages.
 */
#include <stdint.h>

int32_t __stdcall DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst;
    (void)reserved;
    if (reason == 1U) {
        return 0;
    }
    return 1;
}

__declspec(dllexport) uint32_t __stdcall ExtFailDummy(void) {
    return 0xDEADU;
}
