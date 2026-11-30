#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_com.h"

#define COM_POOL_TAG 0x206D6F43U /* 'Com ' */

const GUID IID_IUnknown = {
    0x00000000U, 0x0000U, 0x0000U, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};

const GUID IID_IApexSysInfo = {
    0x41504558U, 0x0001U, 0x0001U, { 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }
};

const GUID CLSID_ApexSysInfo = {
    0x41504558U, 0x0001U, 0x0002U, { 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02 }
};

typedef struct _APEX_SYSINFO_OBJ {
    const IUnknownVtbl *lpVtbl;
    volatile LONG       RefCount;
    ULONG               OsMajor;
    ULONG               OsMinor;
} APEX_SYSINFO_OBJ;

BOOLEAN ComIsEqualGuid(REFIID a, REFIID b) {
    if (!a || !b) return FALSE;
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (SIZE_T i = 0; i < sizeof(GUID); ++i) {
        if (pa[i] != pb[i]) return FALSE;
    }
    return TRUE;
}

static HRESULT __attribute__((stdcall)) sysinfo_qi(IUnknown *This, REFIID riid, PVOID *ppvObject) {
    if (!ppvObject) return E_POINTER;
    *ppvObject = NULL;
    if (ComIsEqualGuid(riid, &IID_IUnknown) || ComIsEqualGuid(riid, &IID_IApexSysInfo)) {
        *ppvObject = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG __attribute__((stdcall)) sysinfo_addref(IUnknown *This) {
    APEX_SYSINFO_OBJ *obj = (APEX_SYSINFO_OBJ *)This;
    return (ULONG)__sync_add_and_fetch(&obj->RefCount, 1);
}

static ULONG __attribute__((stdcall)) sysinfo_release(IUnknown *This) {
    APEX_SYSINFO_OBJ *obj = (APEX_SYSINFO_OBJ *)This;
    LONG refs = __sync_sub_and_fetch(&obj->RefCount, 1);
    if (refs == 0) {
        ExFreePoolWithTag(obj, COM_POOL_TAG);
    }
    return (ULONG)refs;
}

static const IUnknownVtbl g_ApexSysInfoVtbl = {
    sysinfo_qi,
    sysinfo_addref,
    sysinfo_release
};

void ComInitialize(void) {
    /* COM runtime initialized; CLSID_ApexSysInfo registered in-process */
}

HRESULT CoCreateInstance(REFCLSID rclsid, REFIID riid, PVOID *ppv) {
    if (!rclsid || !riid || !ppv) return E_POINTER;
    *ppv = NULL;

    if (ComIsEqualGuid(rclsid, &CLSID_ApexSysInfo)) {
        APEX_SYSINFO_OBJ *obj = (APEX_SYSINFO_OBJ *)ExAllocatePoolWithTag(sizeof(APEX_SYSINFO_OBJ), COM_POOL_TAG);
        if (!obj) return E_OUTOFMEMORY;
        obj->lpVtbl   = &g_ApexSysInfoVtbl;
        obj->RefCount = 1;
        obj->OsMajor  = 5;
        obj->OsMinor  = 0;

        HRESULT hr = obj->lpVtbl->QueryInterface((IUnknown *)obj, riid, ppv);
        obj->lpVtbl->Release((IUnknown *)obj);
        return hr;
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}

void ComRunAbiSelfTest(void) {
    HalDisplayString("[COM] Running Section 19.2 IUnknown Vtable ABI Self-Test...\n");
    IUnknown *unk1 = NULL;
    IUnknown *unk2 = NULL;

    HRESULT hr1 = CoCreateInstance(&CLSID_ApexSysInfo, &IID_IApexSysInfo, (PVOID *)&unk1);
    HRESULT hr2 = (hr1 == S_OK) ? unk1->lpVtbl->QueryInterface(unk1, &IID_IUnknown, (PVOID *)&unk2) : E_NOINTERFACE;

    /* Identity guarantee: QI(IID_IUnknown) returns canonical pointer */
    BOOLEAN identity_ok = (hr1 == S_OK && hr2 == S_OK && unk1 == unk2);

    GUID bogus_iid = { 0xDEADBEEFU, 0, 0, { 0,0,0,0,0,0,0,0 } };
    PVOID bogus_out = NULL;
    HRESULT hr_bad = (unk1 != NULL) ? unk1->lpVtbl->QueryInterface(unk1, &bogus_iid, &bogus_out) : S_OK;

    ULONG r1 = (unk2 != NULL) ? unk2->lpVtbl->Release(unk2) : 99;
    ULONG r0 = (unk1 != NULL) ? unk1->lpVtbl->Release(unk1) : 99;

    HalDisplayString("  [COM] CoCreateInstance & QI Identity : ");
    HalDisplayString(identity_ok ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [COM] Unknown IID -> E_NOINTERFACE   : ");
    HalDisplayString(hr_bad == E_NOINTERFACE ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [COM] RefCount 2 -> 1 -> 0 destroy   : ");
    HalDisplayString((r1 == 1U && r0 == 0U) ? "PASS\n" : "FAIL\n");
}
