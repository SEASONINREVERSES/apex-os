/*
 * Apex OS M49 — MPR.DLL (1 Qt 5.15 export)
 * Honest network-drive-unavailable return (ERROR_NOT_CONNECTED).
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT DWORD APEX_WINAPI WNetGetUniversalNameW(
    LPCWSTR lpLocalPath, DWORD dwInfoLevel, LPVOID lpBuffer, LPDWORD lpBufferSize) {
    (void)lpLocalPath; (void)dwInfoLevel; (void)lpBuffer; (void)lpBufferSize;
    return ERROR_NOT_CONNECTED;
}
