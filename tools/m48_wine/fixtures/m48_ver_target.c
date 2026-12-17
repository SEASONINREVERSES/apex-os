#include <windows.h>

__declspec(dllexport) int __stdcall m48_ver_target_ping(int x)
{
    return x + 48;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    (void)hinst;
    (void)reason;
    (void)reserved;
    return TRUE;
}
