/*
 * Apex OS M49 — UXTHEME.DLL (7 Qt 5.15 exports)
 * Honest Classic-theme semantics (IsThemeActive() == FALSE, OpenThemeData() == NULL),
 * causing Qt QWindowsVistaStyle to cleanly use classic QWindowsStyle GDI rendering.
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT BOOL APEX_WINAPI IsThemeActive(void) {
    return FALSE;
}

APEX_DLLEXPORT HTHEME APEX_WINAPI OpenThemeData(HWND hwnd, LPCWSTR pszClassList) {
    (void)hwnd; (void)pszClassList;
    return NULL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI DrawThemeBackground(
    HTHEME hTheme, HDC hdc, INT iPartId, INT iStateId, LPCVOID pRect, LPCVOID pClipRect) {
    (void)hTheme; (void)hdc; (void)iPartId; (void)iStateId; (void)pRect; (void)pClipRect;
    return E_HANDLE;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI DrawThemeTextEx(
    HTHEME hTheme, HDC hdc, INT iPartId, INT iStateId, LPCWSTR pszText,
    INT cchText, DWORD dwTextFlags, LPVOID pRect, LPCVOID pOptions) {
    (void)hTheme; (void)hdc; (void)iPartId; (void)iStateId; (void)pszText;
    (void)cchText; (void)dwTextFlags; (void)pRect; (void)pOptions;
    return E_HANDLE;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI GetThemeColor(
    HTHEME hTheme, INT iPartId, INT iStateId, INT iPropId, DWORD *pColor) {
    (void)hTheme; (void)iPartId; (void)iStateId; (void)iPropId;
    if (pColor) *pColor = 0;
    return E_HANDLE;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI GetThemeSysFont(HTHEME hTheme, INT iFontId, LPVOID plf) {
    (void)hTheme; (void)iFontId; (void)plf;
    return E_HANDLE;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI SetWindowThemeAttribute(
    HWND hwnd, DWORD eAttribute, LPCVOID pvAttribute, DWORD cbAttribute) {
    (void)hwnd; (void)eAttribute; (void)pvAttribute; (void)cbAttribute;
    return E_NOTIMPL;
}
