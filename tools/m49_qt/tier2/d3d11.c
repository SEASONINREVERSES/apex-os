/*
 * Apex OS M49 — D3D11.DLL (1 Qt 5.15 export)
 * Honest hardware-acceleration-absent return (DXGI_ERROR_UNSUPPORTED)
 * so Qt takes its software rasterizer path cleanly.
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT HRESULT APEX_WINAPI D3D11CreateDevice(
    LPVOID pAdapter, DWORD DriverType, HMODULE Software, UINT Flags,
    LPCVOID pFeatureLevels, UINT FeatureLevels, UINT SDKVersion,
    LPVOID *ppDevice, LPDWORD pFeatureLevel, LPVOID *ppImmediateContext) {
    (void)pAdapter; (void)DriverType; (void)Software; (void)Flags;
    (void)pFeatureLevels; (void)FeatureLevels; (void)SDKVersion;
    if (ppDevice) *ppDevice = NULL;
    if (pFeatureLevel) *pFeatureLevel = 0;
    if (ppImmediateContext) *ppImmediateContext = NULL;
    return DXGI_ERROR_UNSUPPORTED;
}
