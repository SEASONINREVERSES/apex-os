/*
 * Apex OS M49 — DXGI.DLL (1 Qt 5.15 export)
 * Honest hardware-acceleration-absent return (DXGI_ERROR_UNSUPPORTED).
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT HRESULT APEX_WINAPI CreateDXGIFactory1(const APEX_GUID *riid, LPVOID *ppFactory) {
    (void)riid;
    if (ppFactory) *ppFactory = NULL;
    return DXGI_ERROR_UNSUPPORTED;
}
