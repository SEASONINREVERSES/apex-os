/*
 * Apex OS M49 — USERENV.DLL (1 Qt 5.15 export)
 * Honest user-profile-directory-unavailable return (ERROR_NOT_SUPPORTED).
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT BOOL APEX_WINAPI GetUserProfileDirectoryW(HANDLE hToken, LPWSTR lpProfileDir, LPDWORD lpcchSize) {
    (void)hToken; (void)lpProfileDir; (void)lpcchSize;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}
