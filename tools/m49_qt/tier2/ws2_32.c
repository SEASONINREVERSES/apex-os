/*
 * Apex OS M49 — WS2_32.DLL (4 Qt 5.15 exports)
 * Honest WinSock-unavailable semantics (WSASYSNOTREADY / WSANOTINITIALISED / SOCKET_ERROR).
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT INT APEX_WINAPI WSAStartup(WORD wVersionRequested, LPVOID lpWSAData) {
    (void)wVersionRequested; (void)lpWSAData;
    return 10091; /* WSASYSNOTREADY */
}

APEX_DLLEXPORT INT APEX_WINAPI WSACleanup(void) {
    return 10093; /* WSANOTINITIALISED */
}

APEX_DLLEXPORT INT APEX_WINAPI WSAAsyncSelect(uintptr_t s, HWND hWnd, UINT wMsg, LONG lEvent) {
    (void)s; (void)hWnd; (void)wMsg; (void)lEvent;
    return -1; /* SOCKET_ERROR */
}

APEX_DLLEXPORT INT APEX_WINAPI gethostname(LPSTR name, INT namelen) {
    (void)name; (void)namelen;
    return -1; /* SOCKET_ERROR */
}
