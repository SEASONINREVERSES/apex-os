/*
 * Apex OS M49 — DWMAPI.DLL (6 Qt 5.15 exports)
 * Honest DWM-disabled semantics (DwmIsCompositionEnabled -> FALSE, S_OK;
 * composition calls -> DWM_E_COMPOSITIONDISABLED).
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT HRESULT APEX_WINAPI DwmIsCompositionEnabled(BOOL *pfEnabled) {
    if (!pfEnabled) return E_INVALIDARG;
    *pfEnabled = FALSE;
    return S_OK;
}

APEX_DLLEXPORT BOOL APEX_WINAPI DwmDefWindowProc(
    HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT *plResult) {
    (void)hWnd; (void)msg; (void)wParam; (void)lParam;
    if (plResult) *plResult = 0;
    return FALSE;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI DwmEnableBlurBehindWindow(HWND hWnd, LPCVOID pBlurBehind) {
    (void)hWnd; (void)pBlurBehind;
    return DWM_E_COMPOSITIONDISABLED;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI DwmExtendFrameIntoClientArea(HWND hWnd, LPCVOID pMarInset) {
    (void)hWnd; (void)pMarInset;
    return DWM_E_COMPOSITIONDISABLED;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI DwmGetWindowAttribute(
    HWND hwnd, DWORD dwAttribute, LPVOID pvAttribute, DWORD cbAttribute) {
    (void)hwnd; (void)dwAttribute; (void)pvAttribute; (void)cbAttribute;
    return DWM_E_COMPOSITIONDISABLED;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI DwmSetWindowAttribute(
    HWND hwnd, DWORD dwAttribute, LPCVOID pvAttribute, DWORD cbAttribute) {
    (void)hwnd; (void)dwAttribute; (void)pvAttribute; (void)cbAttribute;
    return DWM_E_COMPOSITIONDISABLED;
}
