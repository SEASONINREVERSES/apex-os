/*
 * Apex OS M49 — OLEAUT32.DLL (5 Qt 5.15 exports)
 * Real BSTR allocation/free (SysAllocString / SysFreeString) and VariantClear;
 * honest failure codes for SafeArray operations.
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT WCHAR *APEX_WINAPI SysAllocString(LPCWSTR psz) {
    if (!psz) return NULL;
    size_t len = 0;
    while (psz[len] != 0) len++;
    DWORD byte_len = (DWORD)(len * sizeof(WCHAR));
    BYTE *raw = (BYTE *)HeapAlloc(GetProcessHeap(), 0, sizeof(DWORD) + (size_t)byte_len + sizeof(WCHAR));
    if (!raw) return NULL;
    *(DWORD *)raw = byte_len;
    WCHAR *bstr = (WCHAR *)(raw + sizeof(DWORD));
    for (size_t i = 0; i <= len; ++i) bstr[i] = psz[i];
    return bstr;
}

APEX_DLLEXPORT void APEX_WINAPI SysFreeString(WCHAR *bstrString) {
    if (!bstrString) return;
    BYTE *raw = ((BYTE *)bstrString) - sizeof(DWORD);
    HeapFree(GetProcessHeap(), 0, raw);
}

typedef struct {
    WORD vt;
    WORD wReserved1;
    WORD wReserved2;
    WORD wReserved3;
    uint64_t data[2];
} APEX_VARIANT;

APEX_DLLEXPORT HRESULT APEX_WINAPI VariantClear(APEX_VARIANT *pvarg) {
    if (!pvarg) return E_INVALIDARG;
    if (pvarg->vt == 8 /* VT_BSTR */ && pvarg->data[0] != 0) {
        SysFreeString((WCHAR *)(uintptr_t)pvarg->data[0]);
    }
    pvarg->vt = 0; /* VT_EMPTY */
    pvarg->data[0] = 0;
    pvarg->data[1] = 0;
    return S_OK;
}

APEX_DLLEXPORT LPVOID APEX_WINAPI SafeArrayCreateVector(WORD vt, LONG lLbound, ULONG cElements) {
    (void)vt; (void)lLbound; (void)cElements;
    return NULL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI SafeArrayPutElement(LPVOID psa, LONG *rgIndices, LPVOID pv) {
    (void)psa; (void)rgIndices; (void)pv;
    return E_INVALIDARG;
}
