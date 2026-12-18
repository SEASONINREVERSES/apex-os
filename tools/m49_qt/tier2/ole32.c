/*
 * Apex OS M49 — OLE32.DLL (19 Qt 5.15 exports)
 * Real COM/OLE init refcounting, CoTaskMemFree, CoCreateGuid, StringFromGUID2,
 * and ReleaseStgMedium; honest COM/OLE failure codes for unimplemented servers.
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

static LONG g_com_init_count = 0;
static LONG g_ole_init_count = 0;
static uint64_t g_ole_prng_state = 0;

APEX_DLLEXPORT HRESULT APEX_WINAPI CoInitializeEx(LPVOID pvReserved, DWORD dwCoInit) {
    (void)pvReserved; (void)dwCoInit;
    LONG prev = g_com_init_count++;
    return (prev == 0) ? S_OK : S_FALSE;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI CoInitialize(LPVOID pvReserved) {
    return CoInitializeEx(pvReserved, 2 /* COINIT_APARTMENTTHREADED */);
}

APEX_DLLEXPORT void APEX_WINAPI CoUninitialize(void) {
    if (g_com_init_count > 0) g_com_init_count--;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI OleInitialize(LPVOID pvReserved) {
    (void)pvReserved;
    LONG prev = g_ole_init_count++;
    g_com_init_count++;
    return (prev == 0) ? S_OK : S_FALSE;
}

APEX_DLLEXPORT void APEX_WINAPI OleUninitialize(void) {
    if (g_ole_init_count > 0) g_ole_init_count--;
    if (g_com_init_count > 0) g_com_init_count--;
}

APEX_DLLEXPORT void APEX_WINAPI CoTaskMemFree(LPVOID pv) {
    if (pv) HeapFree(GetProcessHeap(), 0, pv);
}

APEX_DLLEXPORT HRESULT APEX_WINAPI CoCreateGuid(APEX_GUID *pguid) {
    if (!pguid) return E_INVALIDARG;
    uint64_t a = apex_t2_prng_next(&g_ole_prng_state);
    uint64_t b = apex_t2_prng_next(&g_ole_prng_state);
    pguid->Data1 = (DWORD)(a & 0xFFFFFFFFULL);
    pguid->Data2 = (WORD)((a >> 32) & 0xFFFFULL);
    pguid->Data3 = (WORD)(((a >> 48) & 0x0FFFULL) | 0x4000ULL); /* UUID v4 */
    for (int i = 0; i < 8; ++i) pguid->Data4[i] = (BYTE)((b >> (i * 8)) & 0xFFULL);
    pguid->Data4[0] = (BYTE)((pguid->Data4[0] & 0x3FU) | 0x80U); /* RFC 4122 variant */
    return S_OK;
}

static void put_hex_byte(WCHAR *out, BYTE v) {
    static const WCHAR hex[16] = {
        '0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F'
    };
    out[0] = hex[(v >> 4) & 0x0FU];
    out[1] = hex[v & 0x0FU];
}

APEX_DLLEXPORT INT APEX_WINAPI StringFromGUID2(const APEX_GUID *rguid, LPWSTR lpsz, INT cchMax) {
    if (!rguid || !lpsz || cchMax < 39) return 0;
    WCHAR *p = lpsz;
    *p++ = '{';
    put_hex_byte(p, (BYTE)((rguid->Data1 >> 24) & 0xFF)); p += 2;
    put_hex_byte(p, (BYTE)((rguid->Data1 >> 16) & 0xFF)); p += 2;
    put_hex_byte(p, (BYTE)((rguid->Data1 >> 8)  & 0xFF)); p += 2;
    put_hex_byte(p, (BYTE)(rguid->Data1 & 0xFF));         p += 2;
    *p++ = '-';
    put_hex_byte(p, (BYTE)((rguid->Data2 >> 8) & 0xFF));  p += 2;
    put_hex_byte(p, (BYTE)(rguid->Data2 & 0xFF));         p += 2;
    *p++ = '-';
    put_hex_byte(p, (BYTE)((rguid->Data3 >> 8) & 0xFF));  p += 2;
    put_hex_byte(p, (BYTE)(rguid->Data3 & 0xFF));         p += 2;
    *p++ = '-';
    put_hex_byte(p, rguid->Data4[0]); p += 2;
    put_hex_byte(p, rguid->Data4[1]); p += 2;
    *p++ = '-';
    for (int i = 2; i < 8; ++i) {
        put_hex_byte(p, rguid->Data4[i]);
        p += 2;
    }
    *p++ = '}';
    *p++ = 0;
    return 39;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI CoCreateInstance(
    const APEX_GUID *rclsid, LPVOID pUnkOuter, DWORD dwClsContext,
    const APEX_GUID *riid, LPVOID *ppv) {
    (void)rclsid; (void)pUnkOuter; (void)dwClsContext; (void)riid;
    if (ppv) *ppv = NULL;
    return REGDB_E_CLASSNOTREG;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI CoGetMalloc(DWORD dwMemContext, LPVOID *ppMalloc) {
    (void)dwMemContext;
    if (ppMalloc) *ppMalloc = NULL;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI CoLockObjectExternal(LPVOID pUnk, BOOL fLock, BOOL fLastUnlockReleases) {
    (void)pUnk; (void)fLock; (void)fLastUnlockReleases;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI RegisterDragDrop(HWND hwnd, LPVOID pDropTarget) {
    (void)hwnd; (void)pDropTarget;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI RevokeDragDrop(HWND hwnd) {
    (void)hwnd;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI DoDragDrop(LPVOID pDataObj, LPVOID pDropSource, DWORD dwOKEffects, LPDWORD pdwEffect) {
    (void)pDataObj; (void)pDropSource; (void)dwOKEffects;
    if (pdwEffect) *pdwEffect = 0;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI OleGetClipboard(LPVOID *ppDataObj) {
    if (ppDataObj) *ppDataObj = NULL;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI OleSetClipboard(LPVOID pDataObj) {
    (void)pDataObj;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI OleFlushClipboard(void) {
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI OleIsCurrentClipboard(LPVOID pDataObj) {
    (void)pDataObj;
    return S_FALSE;
}

typedef struct {
    DWORD  tymed;
    LPVOID data;
    LPVOID pUnkForRelease;
} APEX_STGMEDIUM;

APEX_DLLEXPORT void APEX_WINAPI ReleaseStgMedium(APEX_STGMEDIUM *pmedium) {
    if (!pmedium) return;
    if (pmedium->tymed == 1 /* TYMED_HGLOBAL */ && pmedium->data && !pmedium->pUnkForRelease) {
        LocalFree(pmedium->data);
    }
    pmedium->tymed = 0;
    pmedium->data = NULL;
    pmedium->pUnkForRelease = NULL;
}
