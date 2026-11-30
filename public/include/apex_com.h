#ifndef APEX_COM_H
#define APEX_COM_H

#include "apex_types.h"

typedef int32_t HRESULT;

#define S_OK            ((HRESULT)0x00000000L)
#define E_NOINTERFACE   ((HRESULT)0x80004002L)
#define E_POINTER       ((HRESULT)0x80004003L)
#define E_OUTOFMEMORY   ((HRESULT)0x8007000EL)
#define CLASS_E_CLASSNOTAVAILABLE ((HRESULT)0x80040111L)

typedef struct __attribute__((packed)) _GUID {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
} GUID;

typedef const GUID *REFIID;
typedef const GUID *REFCLSID;

/* Strict binary vtable ABI: Slot 0=QueryInterface, Slot 1=AddRef, Slot 2=Release (Section 19.2) */
struct IUnknown;

typedef struct IUnknownVtbl {
    HRESULT (__attribute__((stdcall)) *QueryInterface)(struct IUnknown *This, REFIID riid, PVOID *ppvObject);
    ULONG   (__attribute__((stdcall)) *AddRef)(struct IUnknown *This);
    ULONG   (__attribute__((stdcall)) *Release)(struct IUnknown *This);
} IUnknownVtbl;

typedef struct IUnknown {
    const IUnknownVtbl *lpVtbl;
} IUnknown;

/* Compile-time ABI verification of IUnknown vtable slot offsets */
_Static_assert(offsetof(IUnknownVtbl, QueryInterface) == 0, "IUnknown::QueryInterface must be slot 0");
_Static_assert(offsetof(IUnknownVtbl, AddRef)         == 4, "IUnknown::AddRef must be slot 1");
_Static_assert(offsetof(IUnknownVtbl, Release)        == 8, "IUnknown::Release must be slot 2");

extern const GUID IID_IUnknown;
extern const GUID IID_IApexSysInfo;
extern const GUID CLSID_ApexSysInfo;

void    ComInitialize(void);
BOOLEAN ComIsEqualGuid(REFIID a, REFIID b);
HRESULT CoCreateInstance(REFCLSID rclsid, REFIID riid, PVOID *ppv);
void    ComRunAbiSelfTest(void);

#endif /* APEX_COM_H */
