#ifndef APEX_LDR_H
#define APEX_LDR_H

#include "apex_types.h"
#include "apex_pe.h"

#define APEX_LDR_MAX_MODULES    64U
#define APEX_LDR_MAX_NAME_LEN   64U

#define IMAGE_REL_BASED_ABSOLUTE 0U
#define IMAGE_REL_BASED_HIGHLOW  3U
#define IMAGE_REL_BASED_DIR64    10U

typedef struct __attribute__((packed)) _IMAGE_IMPORT_DESCRIPTOR {
    uint32_t OriginalFirstThunk;
    uint32_t TimeDateStamp;
    uint32_t ForwarderChain;
    uint32_t Name;
    uint32_t FirstThunk;
} IMAGE_IMPORT_DESCRIPTOR, *PIMAGE_IMPORT_DESCRIPTOR;

typedef struct __attribute__((packed)) _IMAGE_IMPORT_BY_NAME {
    uint16_t Hint;
    char     Name[1];
} IMAGE_IMPORT_BY_NAME;

typedef enum _APEX_LDR_MOD_STATE {
    APEX_LDR_STATE_FREE      = 0,
    APEX_LDR_STATE_LOADING   = 1,
    APEX_LDR_STATE_LOADED    = 2,
    APEX_LDR_STATE_UNLOADING = 3
} APEX_LDR_MOD_STATE;

typedef struct _APEX_LDR_MODULE {
    BOOLEAN            InUse;
    APEX_LDR_MOD_STATE State;
    BOOLEAN            Is64Bit;
    BOOLEAN            DllMainCalled;
    uintptr_t          ImageBase;
    uintptr_t          EntryPoint;
    ULONG              SizeOfImage;
    ULONG              RefCount;
    uint64_t           OwnerTid;
    uint32_t           TxId;
    uint32_t           InitOrder;
    uint32_t           TlsIndex;
    char               Name[APEX_LDR_MAX_NAME_LEN];
} APEX_LDR_MODULE, *PAPEX_LDR_MODULE;

typedef struct _APEX_LDR_SNAPSHOT {
    uint64_t InUseMask;
    ULONG    RefCounts[APEX_LDR_MAX_MODULES];
} APEX_LDR_SNAPSHOT;

typedef NTSTATUS (*APEX_LDR_RESOLVE_CB)(PCSTR dll_name, PAPEX_LDR_MODULE *out_mod);

/* Module registry (PEB->Ldr kernel/host backing store) */
void             LdrInitialize(void);
NTSTATUS         LdrRegisterModule(PCSTR name,
                                   uintptr_t image_base,
                                   uintptr_t entry_point,
                                   ULONG size_of_image,
                                   BOOLEAN is_64bit,
                                   PAPEX_LDR_MODULE *out_mod);
PAPEX_LDR_MODULE LdrFindModuleByName(PCSTR name);
ULONG            LdrGetLoadedModuleCount(void);
typedef void (*APEX_LDR_EVICT_CB)(uintptr_t image_base, ULONG size_of_image);
uint64_t         LdrSnapshotModuleMask(void);
void             LdrRollbackModules(uint64_t pre_mask, APEX_LDR_EVICT_CB on_evict);
BOOLEAN          LdrIsModuleLoading(PCSTR name);
ULONG            LdrGetLoadingModuleCount(void);
NTSTATUS         LdrBeginModuleLoad(PCSTR name, PAPEX_LDR_MODULE *out_slot);
NTSTATUS         LdrCommitModuleLoad(PAPEX_LDR_MODULE slot,
                                     uintptr_t image_base,
                                     uintptr_t entry_point,
                                     ULONG size_of_image,
                                     BOOLEAN is_64bit);
void             LdrAbortModuleLoad(PAPEX_LDR_MODULE slot, APEX_LDR_EVICT_CB on_evict);
void             LdrSnapshotState(APEX_LDR_SNAPSHOT *out_snap);
void             LdrRollbackState(const APEX_LDR_SNAPSHOT *snap, APEX_LDR_EVICT_CB on_evict);
PAPEX_LDR_MODULE LdrFindModuleByBase(uintptr_t image_base);
PAPEX_LDR_MODULE LdrFindLoadingModuleByBase(uintptr_t image_base);
NTSTATUS         LdrStageLoadingModule(PAPEX_LDR_MODULE slot,
                                       uintptr_t image_base,
                                       uintptr_t entry_point,
                                       ULONG size_of_image,
                                       BOOLEAN is_64bit);
NTSTATUS         LdrFinalizeModuleLoad(PAPEX_LDR_MODULE slot,
                                       BOOLEAN init_ok,
                                       APEX_LDR_EVICT_CB on_evict);
NTSTATUS         LdrUnloadModule(PAPEX_LDR_MODULE mod,
                                 APEX_LDR_EVICT_CB on_evict,
                                 BOOLEAN *out_unloaded);
PAPEX_LDR_MODULE LdrFindLoadingModuleByName(PCSTR name);
BOOLEAN          LdrIsModuleUnloading(PCSTR name);
PAPEX_LDR_MODULE LdrFindUnloadingModuleByName(PCSTR name);
PAPEX_LDR_MODULE LdrFindUnloadingModuleByBase(uintptr_t image_base);
NTSTATUS         LdrBeginModuleUnload(PAPEX_LDR_MODULE mod);
NTSTATUS         LdrFinalizeModuleUnload(PAPEX_LDR_MODULE mod, APEX_LDR_EVICT_CB on_evict);
void             LdrRollbackTransaction(uint32_t tx_id, APEX_LDR_EVICT_CB on_evict);
void             LdrSaveModuleTable(APEX_LDR_MODULE out_tbl[APEX_LDR_MAX_MODULES]);
void             LdrRestoreModuleTable(const APEX_LDR_MODULE in_tbl[APEX_LDR_MAX_MODULES]);

/* Phase 15C DLL Provenance & Selective Wine LGPL-2.1 Load Policy */
typedef enum _APEX_DLL_POLICY {
    APEX_DLL_UNKNOWN     = 0,
    APEX_DLL_NATIVE      = 1, /* Apex clean-room core (ntdll/kernel32/user32/gdi32/advapi32) */
    APEX_DLL_WINE_LGPL   = 2, /* Selective LGPL-2.1 Wine upper-layer DLL */
    APEX_DLL_QT5_RUNTIME = 3  /* Locked-in Qt 5.15 LTS software-raster GUI runtime */
} APEX_DLL_POLICY;

/* Windows 10/11 API-Set virtual contract redirection (api-ms-win-* / ext-ms-win-*) */
PCSTR            LdrResolveApiSet(PCSTR dll_name);
APEX_DLL_POLICY  LdrGetDllLoadPolicy(PCSTR dll_name);

/* Dual-arch (PE32 + PE32+) Base Relocations, Exports (incl. forwarders), and IAT Binding */
NTSTATUS         LdrApplyRelocations(uintptr_t image_base, uintptr_t preferred_base);
NTSTATUS         LdrGetExportByName(uintptr_t image_base, PCSTR func_name, uintptr_t *out_va);
NTSTATUS         LdrGetExportByOrdinal(uintptr_t image_base, uint16_t ordinal, uintptr_t *out_va);
NTSTATUS         LdrResolveImports(uintptr_t image_base,
                                   APEX_LDR_RESOLVE_CB on_demand_loader,
                                   ULONG *out_resolved_count);
NTSTATUS         LdrApplyRelocationsEx(uintptr_t image_base, SIZE_T image_size, uintptr_t preferred_base);
NTSTATUS         LdrGetExportByNameEx(uintptr_t image_base, SIZE_T image_size, PCSTR func_name, uintptr_t *out_va);
NTSTATUS         LdrGetExportByOrdinalEx(uintptr_t image_base, SIZE_T image_size, uint16_t ordinal, uintptr_t *out_va);
NTSTATUS         LdrResolveImportsEx(uintptr_t image_base, SIZE_T image_size,
                                     APEX_LDR_RESOLVE_CB on_demand_loader,
                                     ULONG *out_resolved_count);

void             LdrGetLastMissingImport(PCSTR *out_dll, PCSTR *out_sym);

/* Milestone 47: Topological DllMain ordering, PE32+ TLS (dir 9), and .pdata (dir 3) */
#define APEX_LDR_MAX_TLS_CALLBACKS 64U

typedef struct _APEX_TLS_DIR_INFO {
    BOOLEAN  HasTls;
    uint64_t RawDataStart;
    SIZE_T   RawDataSize;
    SIZE_T   ZeroFillSize;
    uint64_t AddressOfIndex;
    uint64_t CallbacksVa;
    ULONG    CallbackCount;
} APEX_TLS_DIR_INFO;

ULONG            LdrGetPendingInitOrder(PAPEX_LDR_MODULE *out_mods, ULONG max_mods);
ULONG            LdrGetDetachOrder(PAPEX_LDR_MODULE *out_mods, ULONG max_mods);
NTSTATUS         LdrParseTlsDirectory64(uintptr_t image_base, SIZE_T image_size,
                                        APEX_TLS_DIR_INFO *out_info);
NTSTATUS         LdrInitThreadTlsBlock64(const APEX_TLS_DIR_INFO *tls_info,
                                         uint32_t tls_index,
                                         void *tls_block, SIZE_T tls_block_cap);
NTSTATUS         LdrParseExceptionDirectory64(uintptr_t image_base, SIZE_T image_size,
                                              uintptr_t *out_pdata_va, ULONG *out_entry_count);
const IMAGE_RUNTIME_FUNCTION_ENTRY *LdrLookupRuntimeFunction64(
                                              uintptr_t image_base, SIZE_T image_size,
                                              uint64_t control_pc);


/* Milestone 66: PE64 Export Hint-Index Fast Path & App-Local (.local) DLL Probing */
NTSTATUS         LdrGetExportByNameHintEx(uintptr_t image_base, SIZE_T image_size,
                                          uint16_t hint, PCSTR func_name,
                                          uintptr_t *out_va, BOOLEAN *out_hint_hit);
void             LdrGetHintStats(uint64_t *out_hits, uint64_t *out_misses);
void             LdrResetHintStats(void);
ULONG            LdrBuildAppLocalDllPaths(PCSTR app_exe_path, PCSTR dll_name,
                                          char out_paths[3][160]);

#endif /* APEX_LDR_H */
