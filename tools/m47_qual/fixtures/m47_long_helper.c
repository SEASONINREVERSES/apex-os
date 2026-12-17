#include <windows.h>
#include <stdint.h>

static volatile uint32_t g_attach_count = 0U;

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_attach_count++;
    }
    return TRUE;
}

__declspec(dllexport) uint32_t m47_lfn_add(uint32_t a, uint32_t b) {
    return a + b + 0x47U + (g_attach_count ? 1U : 0U);
}
