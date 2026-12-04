/*
 * Auberon-OS Milestone 12 — External MinGW-w64 PE32+ Test DLL (EXTMOD.DLL)
 * Verifies DllMain(DLL_PROCESS_ATTACH / DLL_PROCESS_DETACH) execution outside
 * kernel locks, transitive KERNEL32.DLL import binding, and GetProcAddress exports.
 */
#include <stdint.h>

__declspec(dllimport) uint64_t __stdcall GetTickCount64(void);

static volatile uint32_t g_attach_count = 0U;
static volatile uint32_t g_detach_count = 0U;
static volatile uint64_t g_attach_tick  = 1ULL;

int32_t __stdcall DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst;
    (void)reserved;
    if (reason == 1U) {
        g_attach_count += 1U;
        g_attach_tick = GetTickCount64();
    } else if (reason == 0U) {
        g_detach_count += 1U;
    }
    return 1;
}

__declspec(dllexport) uint32_t __stdcall ExtModGetAttachCount(void) {
    return g_attach_count;
}

__declspec(dllexport) uint32_t __stdcall ExtModCompute(uint32_t a, uint32_t b) {
    return (a * 31U) ^ (b + 0x1337U);
}
