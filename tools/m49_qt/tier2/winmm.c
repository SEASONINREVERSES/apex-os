/*
 * Apex OS M49 — WINMM.DLL (3 Qt 5.15 exports)
 * Honest multimedia timer / audio-absent semantics so QEventDispatcherWin32
 * falls back cleanly to standard USER32 SetTimer / WM_TIMER.
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT BOOL APEX_WINAPI PlaySoundW(LPCWSTR pszSound, HMODULE hmod, DWORD fdwSound) {
    (void)pszSound; (void)hmod; (void)fdwSound;
    return FALSE;
}

APEX_DLLEXPORT UINT APEX_WINAPI timeSetEvent(
    UINT uDelay, UINT uResolution, LPVOID lpTimeProc, uintptr_t dwUser, UINT fuEvent) {
    (void)uDelay; (void)uResolution; (void)lpTimeProc; (void)dwUser; (void)fuEvent;
    return 0; /* timer creation unavailable */
}

APEX_DLLEXPORT UINT APEX_WINAPI timeKillEvent(UINT uTimerID) {
    (void)uTimerID;
    return 97U; /* TIMERR_NOCANDO */
}
