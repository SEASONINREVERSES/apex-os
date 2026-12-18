/*
 * Apex OS M49 — WTSAPI32.DLL (2 Qt 5.15 exports)
 * Honest Terminal Services / Remote Desktop session-unavailable semantics.
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT BOOL APEX_WINAPI WTSQuerySessionInformationW(
    HANDLE hServer, DWORD SessionId, DWORD WTSInfoClass,
    LPWSTR *ppBuffer, LPDWORD pBytesReturned) {
    (void)hServer; (void)SessionId; (void)WTSInfoClass;
    if (ppBuffer) *ppBuffer = NULL;
    if (pBytesReturned) *pBytesReturned = 0;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

APEX_DLLEXPORT void APEX_WINAPI WTSFreeMemory(LPVOID pMemory) {
    (void)pMemory;
}
