#include <windows.h>
#include <stdint.h>

static volatile uint32_t g_touched = 0U;

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_touched = 0xFA114700U;
        return FALSE;
    }
    return TRUE;
}

__declspec(dllexport) uint32_t m47_fail_never_called(void) {
    return g_touched;
}
