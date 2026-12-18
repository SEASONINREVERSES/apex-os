/*
 * Apex OS M49 — IMM32.DLL (11 Qt 5.15 exports)
 * Honest IME-absent semantics (matches standard Windows without active IME).
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT HIMC APEX_WINAPI ImmGetContext(HWND hWnd) {
    (void)hWnd;
    return NULL;
}

APEX_DLLEXPORT HIMC APEX_WINAPI ImmAssociateContext(HWND hWnd, HIMC hIMC) {
    (void)hWnd; (void)hIMC;
    return NULL;
}

APEX_DLLEXPORT BOOL APEX_WINAPI ImmAssociateContextEx(HWND hWnd, HIMC hIMC, DWORD dwFlags) {
    (void)hWnd; (void)hIMC; (void)dwFlags;
    return FALSE;
}

APEX_DLLEXPORT BOOL APEX_WINAPI ImmReleaseContext(HWND hWnd, HIMC hIMC) {
    (void)hWnd; (void)hIMC;
    return FALSE;
}

APEX_DLLEXPORT HWND APEX_WINAPI ImmGetDefaultIMEWnd(HWND hWnd) {
    (void)hWnd;
    return NULL;
}

APEX_DLLEXPORT LONG APEX_WINAPI ImmGetCompositionStringW(HIMC hIMC, DWORD dwIndex, LPVOID lpBuf, DWORD dwBufLen) {
    (void)hIMC; (void)dwIndex; (void)lpBuf; (void)dwBufLen;
    return -2; /* IMM_ERROR_GENERAL */
}

APEX_DLLEXPORT BOOL APEX_WINAPI ImmGetOpenStatus(HIMC hIMC) {
    (void)hIMC;
    return FALSE;
}

APEX_DLLEXPORT UINT APEX_WINAPI ImmGetVirtualKey(HWND hWnd) {
    (void)hWnd;
    return 0xE5U; /* VK_PROCESSKEY */
}

APEX_DLLEXPORT BOOL APEX_WINAPI ImmNotifyIME(HIMC hIMC, DWORD dwAction, DWORD dwIndex, DWORD dwValue) {
    (void)hIMC; (void)dwAction; (void)dwIndex; (void)dwValue;
    return FALSE;
}

APEX_DLLEXPORT BOOL APEX_WINAPI ImmSetCandidateWindow(HIMC hIMC, LPVOID lpCandidate) {
    (void)hIMC; (void)lpCandidate;
    return FALSE;
}

APEX_DLLEXPORT BOOL APEX_WINAPI ImmSetCompositionWindow(HIMC hIMC, LPVOID lpCompForm) {
    (void)hIMC; (void)lpCompForm;
    return FALSE;
}
