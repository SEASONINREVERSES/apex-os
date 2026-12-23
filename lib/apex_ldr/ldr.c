#include "apex_ldr.h"

#define APEX_LDR_MAX_FWD_DEPTH  8U
#define APEX_LDR_MAX_IMAGE_SIZE (64U * 1024U * 1024U)
#define APEX_LDR_MAX_STR_LEN    256U

static APEX_LDR_MODULE g_LdrModules[APEX_LDR_MAX_MODULES];

typedef struct _PE_IMAGE_VIEW {
    uintptr_t Base;
    SIZE_T    Size;
} PE_IMAGE_VIEW;

static inline uint16_t rd_u16(const void *ptr) {
    uint16_t v;
    __builtin_memcpy(&v, ptr, sizeof(v));
    return v;
}
static inline uint32_t rd_u32(const void *ptr) {
    uint32_t v;
    __builtin_memcpy(&v, ptr, sizeof(v));
    return v;
}
static inline uint64_t rd_u64(const void *ptr) {
    uint64_t v;
    __builtin_memcpy(&v, ptr, sizeof(v));
    return v;
}
static inline void wr_u32(void *ptr, uint32_t v) {
    __builtin_memcpy(ptr, &v, sizeof(v));
}
static inline void wr_u64(void *ptr, uint64_t v) {
    __builtin_memcpy(ptr, &v, sizeof(v));
}

static char to_lower_ascii(char c) {
    if (c >= 'A' && c <= 'Z') return (char)(c + ('a' - 'A'));
    return c;
}

static int str_ieq(PCSTR a, PCSTR b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (to_lower_ascii(*a) != to_lower_ascii(*b)) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static int str_eq(PCSTR a, PCSTR b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static int str_istarts_with(PCSTR s, PCSTR prefix) {
    if (!s || !prefix) return 0;
    while (*prefix) {
        if (to_lower_ascii(*s) != to_lower_ascii(*prefix)) return 0;
        s++; prefix++;
    }
    return 1;
}

static void str_copy_safe(char *dst, PCSTR src, SIZE_T max_len) {
    SIZE_T i = 0;
    if (src) {
        while (src[i] && i + 1U < max_len) { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

/* Checked RVA-to-range validation against trusted image view */
static BOOLEAN pe_view_range_ok(const PE_IMAGE_VIEW *v, uint64_t rva, SIZE_T len) {
    if (!v || v->Base == 0 || v->Size == 0) return FALSE;
    if (rva > (uint64_t)v->Size) return FALSE;
    if ((uint64_t)len > (uint64_t)v->Size - rva) return FALSE;
    return TRUE;
}

/* Overflow-safe table validation (count * elem_size never wraps on 32-bit i386) */
static BOOLEAN pe_view_table_ok(const PE_IMAGE_VIEW *v, uint64_t rva, uint64_t count, SIZE_T elem_size) {
    if (!v || v->Base == 0 || v->Size == 0 || elem_size == 0) return FALSE;
    if (rva > (uint64_t)v->Size) return FALSE;
    uint64_t avail = (uint64_t)v->Size - rva;
    if (count > avail / (uint64_t)elem_size) return FALSE;
    return TRUE;
}

static BOOLEAN pe_view_cstr_ok(const PE_IMAGE_VIEW *v, uint64_t rva, SIZE_T max_len, PCSTR *out_str) {
    if (!v || v->Base == 0 || rva >= (uint64_t)v->Size || max_len == 0) return FALSE;
    SIZE_T avail = (SIZE_T)((uint64_t)v->Size - rva);
    SIZE_T limit = (avail < max_len) ? avail : max_len;
    const char *s = (const char *)(v->Base + (uintptr_t)rva);
    for (SIZE_T i = 0; i < limit; ++i) {
        if (s[i] == '\0') {
            if (out_str) *out_str = s;
            return TRUE;
        }
    }
    return FALSE;
}

static PAPEX_LDR_MODULE find_module_by_base(uintptr_t image_base) {
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse && g_LdrModules[i].State == APEX_LDR_STATE_LOADED && g_LdrModules[i].ImageBase == image_base) {
            return &g_LdrModules[i];
        }
    }
    return NULL;
}

static SIZE_T infer_image_size(uintptr_t image_base) {
    /* Only trust registered module sizes; never infer buffer size from untrusted PE headers. */
    PAPEX_LDR_MODULE mod = find_module_by_base(image_base);
    if (mod && mod->SizeOfImage > 0) return (SIZE_T)mod->SizeOfImage;
    return 0;
}

/* =========================================================================
 * Windows 10/11 API-Set Schema Resolver (api-ms-win-* / ext-ms-win-*)
 * ========================================================================= */
PCSTR LdrResolveApiSet(PCSTR dll_name) {
    if (!dll_name) return NULL;
    if (str_istarts_with(dll_name, "api-ms-win-crt-"))      return "ucrtbase.dll";
    if (str_istarts_with(dll_name, "api-ms-win-core-"))     return "kernel32.dll";
    if (str_istarts_with(dll_name, "api-ms-win-security-")) return "advapi32.dll";
    if (str_istarts_with(dll_name, "api-ms-win-ntuser-"))   return "user32.dll";
    if (str_istarts_with(dll_name, "ext-ms-win-gdi-"))      return "gdi32.dll";
    if (str_istarts_with(dll_name, "api-ms-win-shcore-"))   return "shlwapi.dll";
    return dll_name;
}

APEX_DLL_POLICY LdrGetDllLoadPolicy(PCSTR dll_name) {
    if (!dll_name) return APEX_DLL_UNKNOWN;
    PCSTR resolved = LdrResolveApiSet(dll_name);

    static const PCSTR native_dlls[] = {
        "ntdll.dll", "kernelbase.dll", "kernel32.dll",
        "user32.dll", "gdi32.dll", "advapi32.dll", "ws2_32.dll"
    };
    for (ULONG i = 0; i < (ULONG)(sizeof(native_dlls) / sizeof(native_dlls[0])); ++i) {
        if (str_ieq(resolved, native_dlls[i])) return APEX_DLL_NATIVE;
    }

    static const PCSTR wine_dlls[] = {
        "msvcrt.dll", "ucrtbase.dll", "comctl32.dll", "comdlg32.dll",
        "shell32.dll", "shlwapi.dll", "ole32.dll", "oleaut32.dll",
        "winmm.dll", "imm32.dll", "dwmapi.dll",
        "uxtheme.dll", "version.dll", "crypt32.dll", "bcrypt.dll"
    };
    for (ULONG i = 0; i < (ULONG)(sizeof(wine_dlls) / sizeof(wine_dlls[0])); ++i) {
        if (str_ieq(resolved, wine_dlls[i])) return APEX_DLL_WINE_LGPL;
    }

    if (str_istarts_with(resolved, "qt5") || str_ieq(resolved, "qwindows.dll")) {
        return APEX_DLL_QT5_RUNTIME;
    }
    return APEX_DLL_UNKNOWN;
}

/* =========================================================================
 * Loaded Module Registry (PEB->Ldr Backing Store)
 * ========================================================================= */
static uint32_t g_LdrNextInitOrder = 1U;

void LdrInitialize(void) {
    g_LdrNextInitOrder = 1U;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        g_LdrModules[i].InUse         = FALSE;
        g_LdrModules[i].State         = APEX_LDR_STATE_FREE;
        g_LdrModules[i].Is64Bit       = FALSE;
        g_LdrModules[i].DllMainCalled = FALSE;
        g_LdrModules[i].ImageBase     = 0;
        g_LdrModules[i].EntryPoint    = 0;
        g_LdrModules[i].SizeOfImage   = 0;
        g_LdrModules[i].RefCount      = 0;
        g_LdrModules[i].OwnerTid      = 0ULL;
        g_LdrModules[i].TxId          = 0U;
        g_LdrModules[i].InitOrder     = 0U;
        g_LdrModules[i].TlsIndex      = 0xFFFFFFFFU;
        g_LdrModules[i].Name[0]       = '\0';
    }
}

void LdrSaveModuleTable(APEX_LDR_MODULE out_tbl[APEX_LDR_MAX_MODULES]) {
    if (!out_tbl) return;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        out_tbl[i] = g_LdrModules[i];
    }
}

void LdrRestoreModuleTable(const APEX_LDR_MODULE in_tbl[APEX_LDR_MAX_MODULES]) {
    if (!in_tbl) return;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        g_LdrModules[i] = in_tbl[i];
    }
}

PAPEX_LDR_MODULE LdrFindModuleByName(PCSTR name) {
    if (!name) return NULL;
    PCSTR resolved = LdrResolveApiSet(name);
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse &&
            g_LdrModules[i].State == APEX_LDR_STATE_LOADED &&
            str_ieq(g_LdrModules[i].Name, resolved)) {
            return &g_LdrModules[i];
        }
    }
    return NULL;
}

BOOLEAN LdrIsModuleLoading(PCSTR name) {
    if (!name) return FALSE;
    PCSTR resolved = LdrResolveApiSet(name);
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse &&
            g_LdrModules[i].State == APEX_LDR_STATE_LOADING &&
            str_ieq(g_LdrModules[i].Name, resolved)) {
            return TRUE;
        }
    }
    return FALSE;
}

ULONG LdrGetLoadingModuleCount(void) {
    ULONG n = 0;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse && g_LdrModules[i].State == APEX_LDR_STATE_LOADING) n++;
    }
    return n;
}

NTSTATUS LdrBeginModuleLoad(PCSTR name, PAPEX_LDR_MODULE *out_slot) {
    if (!name || name[0] == '\0' || !out_slot) return STATUS_INVALID_PARAMETER;
    PCSTR resolved = LdrResolveApiSet(name);
    if (LdrIsModuleLoading(resolved)) {
        return STATUS_DLL_INIT_FAILED;
    }
    if (LdrFindModuleByName(resolved) != NULL) {
        return STATUS_CONFLICTING_ADDRESSES;
    }
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (!g_LdrModules[i].InUse) {
            g_LdrModules[i].InUse         = TRUE;
            g_LdrModules[i].State         = APEX_LDR_STATE_LOADING;
            g_LdrModules[i].Is64Bit       = FALSE;
            g_LdrModules[i].DllMainCalled = FALSE;
            g_LdrModules[i].ImageBase     = 0;
            g_LdrModules[i].EntryPoint    = 0;
            g_LdrModules[i].SizeOfImage   = 0;
            g_LdrModules[i].RefCount      = 0U;
            g_LdrModules[i].OwnerTid      = 0ULL;
            g_LdrModules[i].TxId          = 0U;
            g_LdrModules[i].InitOrder     = 0U;
            g_LdrModules[i].TlsIndex      = 0xFFFFFFFFU;
            str_copy_safe(g_LdrModules[i].Name, resolved, APEX_LDR_MAX_NAME_LEN);
            *out_slot = &g_LdrModules[i];
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

NTSTATUS LdrCommitModuleLoad(PAPEX_LDR_MODULE slot,
                             uintptr_t image_base,
                             uintptr_t entry_point,
                             ULONG size_of_image,
                             BOOLEAN is_64bit) {
    if (!slot || slot < &g_LdrModules[0] || slot >= &g_LdrModules[APEX_LDR_MAX_MODULES]) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!slot->InUse || slot->State != APEX_LDR_STATE_LOADING || image_base == 0 || size_of_image == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    slot->Is64Bit       = is_64bit;
    slot->DllMainCalled = FALSE;
    slot->ImageBase     = image_base;
    slot->EntryPoint    = entry_point;
    slot->SizeOfImage   = size_of_image;
    slot->RefCount      = 1U;
    slot->InitOrder     = g_LdrNextInitOrder++;
    slot->State         = APEX_LDR_STATE_LOADED;
    return STATUS_SUCCESS;
}

void LdrAbortModuleLoad(PAPEX_LDR_MODULE slot, APEX_LDR_EVICT_CB on_evict) {
    if (!slot || slot < &g_LdrModules[0] || slot >= &g_LdrModules[APEX_LDR_MAX_MODULES]) {
        return;
    }
    if (!slot->InUse || slot->State != APEX_LDR_STATE_LOADING) {
        return;
    }
    uintptr_t base = slot->ImageBase;
    ULONG     sz   = slot->SizeOfImage;
    slot->InUse         = FALSE;
    slot->State         = APEX_LDR_STATE_FREE;
    slot->Is64Bit       = FALSE;
    slot->DllMainCalled = FALSE;
    slot->ImageBase     = 0;
    slot->EntryPoint    = 0;
    slot->SizeOfImage   = 0;
    slot->RefCount      = 0;
    slot->Name[0]       = '\0';
    if (on_evict && base != 0 && sz > 0) {
        on_evict(base, sz);
    }
}

PAPEX_LDR_MODULE LdrFindModuleByBase(uintptr_t image_base) {
    if (image_base == 0) return NULL;
    return find_module_by_base(image_base);
}

PAPEX_LDR_MODULE LdrFindLoadingModuleByBase(uintptr_t image_base) {
    if (image_base == 0) return NULL;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse &&
            g_LdrModules[i].State == APEX_LDR_STATE_LOADING &&
            g_LdrModules[i].ImageBase == image_base) {
            return &g_LdrModules[i];
        }
    }
    return NULL;
}

NTSTATUS LdrStageLoadingModule(PAPEX_LDR_MODULE slot,
                               uintptr_t image_base,
                               uintptr_t entry_point,
                               ULONG size_of_image,
                               BOOLEAN is_64bit) {
    if (!slot || slot < &g_LdrModules[0] || slot >= &g_LdrModules[APEX_LDR_MAX_MODULES]) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!slot->InUse || slot->State != APEX_LDR_STATE_LOADING || image_base == 0 || size_of_image == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    slot->Is64Bit       = is_64bit;
    slot->DllMainCalled = FALSE;
    slot->ImageBase     = image_base;
    slot->EntryPoint    = entry_point;
    slot->SizeOfImage   = size_of_image;
    slot->InitOrder     = g_LdrNextInitOrder++;
    slot->RefCount      = 0U;
    return STATUS_SUCCESS;
}

NTSTATUS LdrFinalizeModuleLoad(PAPEX_LDR_MODULE slot,
                               BOOLEAN init_ok,
                               APEX_LDR_EVICT_CB on_evict) {
    if (!slot || slot < &g_LdrModules[0] || slot >= &g_LdrModules[APEX_LDR_MAX_MODULES]) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!slot->InUse || slot->State != APEX_LDR_STATE_LOADING) {
        return STATUS_INVALID_PARAMETER;
    }
    if (init_ok) {
        slot->DllMainCalled = TRUE;
        slot->RefCount      = 1U;
        slot->State         = APEX_LDR_STATE_LOADED;
        return STATUS_SUCCESS;
    }
    LdrAbortModuleLoad(slot, on_evict);
    return STATUS_DLL_INIT_FAILED;
}

NTSTATUS LdrUnloadModule(PAPEX_LDR_MODULE mod,
                         APEX_LDR_EVICT_CB on_evict,
                         BOOLEAN *out_unloaded) {
    if (out_unloaded) *out_unloaded = FALSE;
    if (!mod || mod < &g_LdrModules[0] || mod >= &g_LdrModules[APEX_LDR_MAX_MODULES]) {
        return STATUS_INVALID_HANDLE;
    }
    if (!mod->InUse || mod->State != APEX_LDR_STATE_LOADED) {
        return STATUS_INVALID_HANDLE;
    }
    if (mod->RefCount > 1U) {
        mod->RefCount--;
        return STATUS_SUCCESS;
    }
    uintptr_t base = mod->ImageBase;
    ULONG     sz   = mod->SizeOfImage;
    mod->InUse         = FALSE;
    mod->State         = APEX_LDR_STATE_FREE;
    mod->Is64Bit       = FALSE;
    mod->DllMainCalled = FALSE;
    mod->ImageBase     = 0;
    mod->EntryPoint    = 0;
    mod->SizeOfImage   = 0;
    mod->RefCount      = 0;
    mod->Name[0]       = '\0';
    if (on_evict && base != 0 && sz > 0) {
        on_evict(base, sz);
    }
    if (out_unloaded) *out_unloaded = TRUE;
    return STATUS_SUCCESS;
}

PAPEX_LDR_MODULE LdrFindLoadingModuleByName(PCSTR name) {
    if (!name || name[0] == '\0') return NULL;
    PCSTR resolved = LdrResolveApiSet(name);
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse &&
            g_LdrModules[i].State == APEX_LDR_STATE_LOADING &&
            str_ieq(g_LdrModules[i].Name, resolved)) {
            return &g_LdrModules[i];
        }
    }
    return NULL;
}

PAPEX_LDR_MODULE LdrFindUnloadingModuleByName(PCSTR name) {
    if (!name || name[0] == '\0') return NULL;
    PCSTR resolved = LdrResolveApiSet(name);
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse &&
            g_LdrModules[i].State == APEX_LDR_STATE_UNLOADING &&
            str_ieq(g_LdrModules[i].Name, resolved)) {
            return &g_LdrModules[i];
        }
    }
    return NULL;
}

BOOLEAN LdrIsModuleUnloading(PCSTR name) {
    if (!name || name[0] == '\0') return FALSE;
    PCSTR resolved = LdrResolveApiSet(name);
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse &&
            g_LdrModules[i].State == APEX_LDR_STATE_UNLOADING &&
            str_ieq(g_LdrModules[i].Name, resolved)) {
            return TRUE;
        }
    }
    return FALSE;
}

PAPEX_LDR_MODULE LdrFindUnloadingModuleByBase(uintptr_t image_base) {
    if (image_base == 0) return NULL;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse &&
            g_LdrModules[i].State == APEX_LDR_STATE_UNLOADING &&
            g_LdrModules[i].ImageBase == image_base) {
            return &g_LdrModules[i];
        }
    }
    return NULL;
}

NTSTATUS LdrBeginModuleUnload(PAPEX_LDR_MODULE mod) {
    if (!mod || mod < &g_LdrModules[0] || mod >= &g_LdrModules[APEX_LDR_MAX_MODULES]) {
        return STATUS_INVALID_HANDLE;
    }
    if (!mod->InUse || mod->State != APEX_LDR_STATE_LOADED || mod->RefCount != 1U) {
        return STATUS_INVALID_HANDLE;
    }
    mod->RefCount = 0U;
    mod->State    = APEX_LDR_STATE_UNLOADING;
    return STATUS_SUCCESS;
}

NTSTATUS LdrFinalizeModuleUnload(PAPEX_LDR_MODULE mod, APEX_LDR_EVICT_CB on_evict) {
    if (!mod || mod < &g_LdrModules[0] || mod >= &g_LdrModules[APEX_LDR_MAX_MODULES]) {
        return STATUS_INVALID_HANDLE;
    }
    if (!mod->InUse || mod->State != APEX_LDR_STATE_UNLOADING) {
        return STATUS_INVALID_HANDLE;
    }
    uintptr_t base = mod->ImageBase;
    ULONG     sz   = mod->SizeOfImage;
    mod->InUse         = FALSE;
    mod->State         = APEX_LDR_STATE_FREE;
    mod->Is64Bit       = FALSE;
    mod->DllMainCalled = FALSE;
    mod->ImageBase     = 0;
    mod->EntryPoint    = 0;
    mod->SizeOfImage   = 0;
    mod->RefCount      = 0U;
    mod->OwnerTid      = 0ULL;
    mod->TxId          = 0U;
    mod->Name[0]       = '\0';
    if (on_evict && base != 0 && sz > 0) {
        on_evict(base, sz);
    }
    return STATUS_SUCCESS;
}

void LdrRollbackTransaction(uint32_t tx_id, APEX_LDR_EVICT_CB on_evict) {
    if (tx_id == 0U) return;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse && g_LdrModules[i].TxId == tx_id) {
            uintptr_t base = g_LdrModules[i].ImageBase;
            ULONG     sz   = g_LdrModules[i].SizeOfImage;
            g_LdrModules[i].InUse         = FALSE;
            g_LdrModules[i].State         = APEX_LDR_STATE_FREE;
            g_LdrModules[i].Is64Bit       = FALSE;
            g_LdrModules[i].DllMainCalled = FALSE;
            g_LdrModules[i].ImageBase     = 0;
            g_LdrModules[i].EntryPoint    = 0;
            g_LdrModules[i].SizeOfImage   = 0;
            g_LdrModules[i].RefCount      = 0U;
            g_LdrModules[i].OwnerTid      = 0ULL;
            g_LdrModules[i].TxId          = 0U;
            g_LdrModules[i].Name[0]       = '\0';
            if (on_evict && base != 0 && sz > 0) {
                on_evict(base, sz);
            }
        }
    }
}

NTSTATUS LdrRegisterModule(PCSTR name,
                           uintptr_t image_base,
                           uintptr_t entry_point,
                           ULONG size_of_image,
                           BOOLEAN is_64bit,
                           PAPEX_LDR_MODULE *out_mod) {
    if (!name || image_base == 0 || size_of_image == 0) return STATUS_INVALID_PARAMETER;
    if (LdrIsModuleLoading(name)) return STATUS_DLL_INIT_FAILED;

    PAPEX_LDR_MODULE existing = LdrFindModuleByName(name);
    if (existing) {
        existing->RefCount++;
        if (out_mod) *out_mod = existing;
        return STATUS_SUCCESS;
    }

    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (!g_LdrModules[i].InUse) {
            g_LdrModules[i].InUse         = TRUE;
            g_LdrModules[i].State         = APEX_LDR_STATE_LOADED;
            g_LdrModules[i].Is64Bit       = is_64bit;
            g_LdrModules[i].DllMainCalled = FALSE;
            g_LdrModules[i].ImageBase     = image_base;
            g_LdrModules[i].EntryPoint    = entry_point;
            g_LdrModules[i].SizeOfImage   = size_of_image;
            g_LdrModules[i].RefCount      = 1U;
            str_copy_safe(g_LdrModules[i].Name, name, APEX_LDR_MAX_NAME_LEN);
            if (out_mod) *out_mod = &g_LdrModules[i];
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

ULONG LdrGetLoadedModuleCount(void) {
    ULONG n = 0;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse && g_LdrModules[i].State == APEX_LDR_STATE_LOADED) n++;
    }
    return n;
}

uint64_t LdrSnapshotModuleMask(void) {
    uint64_t mask = 0ULL;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES && i < 64U; ++i) {
        if (g_LdrModules[i].InUse) mask |= (1ULL << i);
    }
    return mask;
}

void LdrRollbackModules(uint64_t pre_mask, APEX_LDR_EVICT_CB on_evict) {
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES && i < 64U; ++i) {
        if (g_LdrModules[i].InUse && ((pre_mask & (1ULL << i)) == 0ULL)) {
            uintptr_t base = g_LdrModules[i].ImageBase;
            ULONG     sz   = g_LdrModules[i].SizeOfImage;
            g_LdrModules[i].InUse         = FALSE;
            g_LdrModules[i].State         = APEX_LDR_STATE_FREE;
            g_LdrModules[i].Is64Bit       = FALSE;
            g_LdrModules[i].DllMainCalled = FALSE;
            g_LdrModules[i].ImageBase     = 0;
            g_LdrModules[i].EntryPoint    = 0;
            g_LdrModules[i].SizeOfImage   = 0;
            g_LdrModules[i].RefCount      = 0;
            g_LdrModules[i].Name[0]       = '\0';
            if (on_evict && base != 0 && sz > 0) {
                on_evict(base, sz);
            }
        }
    }
}

void LdrSnapshotState(APEX_LDR_SNAPSHOT *out_snap) {
    if (!out_snap) return;
    out_snap->InUseMask = 0ULL;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES && i < 64U; ++i) {
        if (g_LdrModules[i].InUse) {
            out_snap->InUseMask |= (1ULL << i);
            out_snap->RefCounts[i] = g_LdrModules[i].RefCount;
        } else {
            out_snap->RefCounts[i] = 0U;
        }
    }
}

void LdrRollbackState(const APEX_LDR_SNAPSHOT *snap, APEX_LDR_EVICT_CB on_evict) {
    if (!snap) return;
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES && i < 64U; ++i) {
        if (g_LdrModules[i].InUse) {
            if ((snap->InUseMask & (1ULL << i)) == 0ULL) {
                uintptr_t base = g_LdrModules[i].ImageBase;
                ULONG     sz   = g_LdrModules[i].SizeOfImage;
                g_LdrModules[i].InUse         = FALSE;
                g_LdrModules[i].State         = APEX_LDR_STATE_FREE;
                g_LdrModules[i].Is64Bit       = FALSE;
                g_LdrModules[i].DllMainCalled = FALSE;
                g_LdrModules[i].ImageBase     = 0;
                g_LdrModules[i].EntryPoint    = 0;
                g_LdrModules[i].SizeOfImage   = 0;
                g_LdrModules[i].RefCount      = 0;
                g_LdrModules[i].Name[0]       = '\0';
                if (on_evict && base != 0 && sz > 0) {
                    on_evict(base, sz);
                }
            } else {
                g_LdrModules[i].RefCount = snap->RefCounts[i];
            }
        }
    }
}

/* =========================================================================
 * Bounds-Checked PE32 / PE32+ Data Directory Helper
 * ========================================================================= */
static BOOLEAN pe_get_data_dir(const PE_IMAGE_VIEW *v,
                               ULONG dir_index,
                               BOOLEAN *out_is64,
                               uint32_t *out_rva,
                               uint32_t *out_size) {
    if (!v || v->Base == 0 || dir_index >= IMAGE_NUMBEROF_DIRECTORY_ENTRIES) return FALSE;
    if (!pe_view_range_ok(v, 0, sizeof(IMAGE_DOS_HEADER))) return FALSE;

    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)v->Base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < (int32_t)sizeof(IMAGE_DOS_HEADER)) {
        return FALSE;
    }
    uint64_t nt_off = (uint64_t)(uint32_t)dos->e_lfanew;
    if (!pe_view_range_ok(v, nt_off, 4U + sizeof(IMAGE_FILE_HEADER))) return FALSE;

    const uint8_t *nt = (const uint8_t *)(v->Base + (uintptr_t)nt_off);
    if (rd_u32(nt) != IMAGE_NT_SIGNATURE) return FALSE;

    const IMAGE_FILE_HEADER *fh = (const IMAGE_FILE_HEADER *)(nt + 4U);
    uint64_t opt_off = nt_off + 4U + sizeof(IMAGE_FILE_HEADER);
    if (!pe_view_range_ok(v, opt_off, fh->SizeOfOptionalHeader)) return FALSE;
    if (fh->SizeOfOptionalHeader < 2U) return FALSE;

    const uint8_t *opt = (const uint8_t *)(v->Base + (uintptr_t)opt_off);
    uint16_t magic = rd_u16(opt);

    uint32_t dd_off_in_opt = 0;
    uint32_t num_rva_off   = 0;
    if (magic == 0x010BU) {
        if (out_is64) *out_is64 = FALSE;
        num_rva_off   = 92U;
        dd_off_in_opt = 96U;
    } else if (magic == 0x020BU) {
        if (out_is64) *out_is64 = TRUE;
        num_rva_off   = 108U;
        dd_off_in_opt = 112U;
    } else {
        return FALSE;
    }

    if (fh->SizeOfOptionalHeader < dd_off_in_opt) return FALSE;
    uint32_t num_rva_and_sizes = rd_u32(opt + num_rva_off);
    if (num_rva_and_sizes > IMAGE_NUMBEROF_DIRECTORY_ENTRIES) {
        num_rva_and_sizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    }
    if (dir_index >= num_rva_and_sizes) {
        if (out_rva)  *out_rva  = 0;
        if (out_size) *out_size = 0;
        return TRUE;
    }

    uint64_t entry_end = (uint64_t)dd_off_in_opt + (uint64_t)(dir_index + 1U) * sizeof(IMAGE_DATA_DIRECTORY);
    if (entry_end > (uint64_t)fh->SizeOfOptionalHeader) return FALSE;

    const IMAGE_DATA_DIRECTORY *dirs = (const IMAGE_DATA_DIRECTORY *)(opt + dd_off_in_opt);
    uint32_t rva  = dirs[dir_index].VirtualAddress;
    uint32_t size = dirs[dir_index].Size;
    if (rva != 0 || size != 0) {
        if (rva == 0 || !pe_view_range_ok(v, rva, size)) return FALSE;
    }

    if (out_rva)  *out_rva  = rva;
    if (out_size) *out_size = size;
    return TRUE;
}

/* =========================================================================
 * Bounds-Checked Base Relocations (HIGHLOW for i386, DIR64 for amd64)
 * ========================================================================= */
NTSTATUS LdrApplyRelocationsEx(uintptr_t image_base, SIZE_T image_size, uintptr_t preferred_base) {
    if (image_base == 0 || image_size == 0) return STATUS_INVALID_PARAMETER;
    if (image_base == preferred_base) return STATUS_SUCCESS;

    PE_IMAGE_VIEW v = { image_base, image_size };
    if (!pe_view_range_ok(&v, 0, sizeof(IMAGE_DOS_HEADER))) {
        return STATUS_INVALID_PARAMETER;
    }
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)v.Base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < (int32_t)sizeof(IMAGE_DOS_HEADER)) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t nt_off = (uint64_t)(uint32_t)dos->e_lfanew;
    if (!pe_view_range_ok(&v, nt_off, 4U + sizeof(IMAGE_FILE_HEADER))) {
        return STATUS_INVALID_PARAMETER;
    }
    const uint8_t *nt = (const uint8_t *)(v.Base + (uintptr_t)nt_off);
    if (rd_u32(nt) != IMAGE_NT_SIGNATURE) {
        return STATUS_INVALID_PARAMETER;
    }
    const IMAGE_FILE_HEADER *fh = (const IMAGE_FILE_HEADER *)(nt + 4U);
    if ((rd_u16(&fh->Characteristics) & IMAGE_FILE_RELOCS_STRIPPED) != 0) {
        return STATUS_INVALID_PARAMETER; /* Fixed-base image cannot be relocated */
    }

    uint32_t reloc_rva = 0, reloc_size = 0;
    if (!pe_get_data_dir(&v, IMAGE_DIRECTORY_ENTRY_BASERELOC, NULL, &reloc_rva, &reloc_size)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (reloc_rva == 0 || reloc_size == 0) {
        return STATUS_INVALID_PARAMETER; /* Cannot rebase without relocation directory */
    }

    intptr_t delta = (intptr_t)(image_base - preferred_base);
    uint32_t offset = 0;

    while (offset < reloc_size) {
        if (reloc_size - offset < (uint32_t)sizeof(IMAGE_BASE_RELOCATION)) {
            return STATUS_INVALID_PARAMETER;
        }
        const IMAGE_BASE_RELOCATION *blk =
            (const IMAGE_BASE_RELOCATION *)(v.Base + reloc_rva + offset);
        if (blk->SizeOfBlock < (uint32_t)sizeof(IMAGE_BASE_RELOCATION) ||
            (blk->SizeOfBlock & 1U) != 0 ||
            blk->SizeOfBlock > reloc_size - offset) {
            return STATUS_INVALID_PARAMETER;
        }

        uint32_t count = (blk->SizeOfBlock - (uint32_t)sizeof(IMAGE_BASE_RELOCATION)) / 2U;
        const uint16_t *entries = (const uint16_t *)(blk + 1);

        for (uint32_t i = 0; i < count; ++i) {
            uint16_t ent  = rd_u16(&entries[i]);
            uint16_t type = (uint16_t)(ent >> 12);
            uint16_t off  = (uint16_t)(ent & 0x0FFFU);
            uint64_t target_rva = (uint64_t)blk->VirtualAddress + (uint64_t)off;

            if (type == IMAGE_REL_BASED_ABSOLUTE) {
                continue;
            } else if (type == IMAGE_REL_BASED_HIGHLOW) {
                if (!pe_view_range_ok(&v, target_rva, sizeof(uint32_t))) {
                    return STATUS_INVALID_PARAMETER;
                }
                void *patch32 = (void *)(v.Base + (uintptr_t)target_rva);
                wr_u32(patch32, (uint32_t)((intptr_t)rd_u32(patch32) + delta));
            } else if (type == IMAGE_REL_BASED_DIR64) {
                if (!pe_view_range_ok(&v, target_rva, sizeof(uint64_t))) {
                    return STATUS_INVALID_PARAMETER;
                }
                void *patch64 = (void *)(v.Base + (uintptr_t)target_rva);
                wr_u64(patch64, (uint64_t)((int64_t)rd_u64(patch64) + (int64_t)delta));
            } else {
                return STATUS_INVALID_PARAMETER;
            }
        }
        offset += blk->SizeOfBlock;
    }
    return STATUS_SUCCESS;
}

NTSTATUS LdrApplyRelocations(uintptr_t image_base, uintptr_t preferred_base) {
    if (image_base == preferred_base) return STATUS_SUCCESS;
    SIZE_T sz = infer_image_size(image_base);
    if (sz == 0) return STATUS_INVALID_PARAMETER;
    return LdrApplyRelocationsEx(image_base, sz, preferred_base);
}

/* =========================================================================
 * Bounds-Checked Export Lookup (with Forwarder Depth & Cycle Limit)
 * ========================================================================= */
static NTSTATUS get_export_by_name_depth(const PE_IMAGE_VIEW *v, PCSTR func_name, uintptr_t *out_va, ULONG depth);

static NTSTATUS resolve_forwarder_string(const PE_IMAGE_VIEW *v, uint32_t fwd_rva, uintptr_t *out_va, ULONG depth) {
    if (depth >= APEX_LDR_MAX_FWD_DEPTH) return STATUS_UNSUCCESSFUL;
    PCSTR fwd = NULL;
    if (!pe_view_cstr_ok(v, fwd_rva, APEX_LDR_MAX_STR_LEN, &fwd) || !out_va) {
        return STATUS_INVALID_PARAMETER;
    }
    char dll_buf[APEX_LDR_MAX_NAME_LEN];
    SIZE_T i = 0;
    while (fwd[i] && fwd[i] != '.' && i + 5U < APEX_LDR_MAX_NAME_LEN) {
        dll_buf[i] = fwd[i];
        i++;
    }
    if (fwd[i] != '.' || i == 0 || fwd[i + 1U] == '\0') return STATUS_UNSUCCESSFUL;
    PCSTR target_func = fwd + i + 1U;
    dll_buf[i++] = '.';
    dll_buf[i++] = 'd';
    dll_buf[i++] = 'l';
    dll_buf[i++] = 'l';
    dll_buf[i]   = '\0';

    PAPEX_LDR_MODULE mod = LdrFindModuleByName(dll_buf);
    if (!mod || mod->SizeOfImage == 0) return STATUS_UNSUCCESSFUL;
    PE_IMAGE_VIEW target_v = { mod->ImageBase, (SIZE_T)mod->SizeOfImage };
    return get_export_by_name_depth(&target_v, target_func, out_va, depth + 1U);
}

static NTSTATUS get_export_by_name_depth(const PE_IMAGE_VIEW *v, PCSTR func_name, uintptr_t *out_va, ULONG depth) {
    if (!v || !func_name || !out_va || depth > APEX_LDR_MAX_FWD_DEPTH) return STATUS_INVALID_PARAMETER;
    uint32_t exp_rva = 0, exp_size = 0;
    if (!pe_get_data_dir(v, IMAGE_DIRECTORY_ENTRY_EXPORT, NULL, &exp_rva, &exp_size) ||
        exp_rva == 0 || exp_size < sizeof(IMAGE_EXPORT_DIRECTORY)) {
        return STATUS_UNSUCCESSFUL;
    }

    const IMAGE_EXPORT_DIRECTORY *exp = (const IMAGE_EXPORT_DIRECTORY *)(v->Base + exp_rva);
    if (!pe_view_table_ok(v, exp->AddressOfFunctions, exp->NumberOfFunctions, sizeof(uint32_t)) ||
        !pe_view_table_ok(v, exp->AddressOfNames, exp->NumberOfNames, sizeof(uint32_t)) ||
        !pe_view_table_ok(v, exp->AddressOfNameOrdinals, exp->NumberOfNames, sizeof(uint16_t))) {
        return STATUS_INVALID_PARAMETER;
    }

    const uint32_t *names = (const uint32_t *)(v->Base + exp->AddressOfNames);
    const uint16_t *ords  = (const uint16_t *)(v->Base + exp->AddressOfNameOrdinals);
    const uint32_t *funcs = (const uint32_t *)(v->Base + exp->AddressOfFunctions);

    for (uint32_t i = 0; i < exp->NumberOfNames; ++i) {
        PCSTR ename = NULL;
        if (!pe_view_cstr_ok(v, rd_u32(&names[i]), APEX_LDR_MAX_STR_LEN, &ename)) {
            return STATUS_INVALID_PARAMETER;
        }
        if (str_eq(ename, func_name)) {
            uint16_t ord_idx = rd_u16(&ords[i]);
            if (ord_idx >= exp->NumberOfFunctions) return STATUS_INVALID_PARAMETER;
            uint32_t fn_rva = rd_u32(&funcs[ord_idx]);
            if (fn_rva == 0U) return STATUS_UNSUCCESSFUL;
            if ((uint64_t)fn_rva >= (uint64_t)exp_rva && (uint64_t)fn_rva < (uint64_t)exp_rva + (uint64_t)exp_size) {
                return resolve_forwarder_string(v, fn_rva, out_va, depth);
            }
            if (!pe_view_range_ok(v, fn_rva, 1U)) return STATUS_INVALID_PARAMETER;
            *out_va = v->Base + fn_rva;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_UNSUCCESSFUL;
}

static uint64_t g_LdrHintHits   = 0ULL;
static uint64_t g_LdrHintMisses = 0ULL;

void LdrGetHintStats(uint64_t *out_hits, uint64_t *out_misses) {
    if (out_hits)   *out_hits   = g_LdrHintHits;
    if (out_misses) *out_misses = g_LdrHintMisses;
}

void LdrResetHintStats(void) {
    g_LdrHintHits   = 0ULL;
    g_LdrHintMisses = 0ULL;
}

NTSTATUS LdrGetExportByNameHintEx(uintptr_t image_base, SIZE_T image_size,
                                  uint16_t hint, PCSTR func_name,
                                  uintptr_t *out_va, BOOLEAN *out_hint_hit) {
    if (out_hint_hit) *out_hint_hit = FALSE;
    if (!func_name || !out_va || image_base == 0 || image_size == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    PE_IMAGE_VIEW v = { image_base, image_size };
    uint32_t exp_rva = 0, exp_size = 0;
    if (pe_get_data_dir(&v, IMAGE_DIRECTORY_ENTRY_EXPORT, NULL, &exp_rva, &exp_size) &&
        exp_rva != 0 && exp_size >= sizeof(IMAGE_EXPORT_DIRECTORY)) {
        const IMAGE_EXPORT_DIRECTORY *exp = (const IMAGE_EXPORT_DIRECTORY *)(v.Base + exp_rva);
        if ((uint32_t)hint < exp->NumberOfNames &&
            pe_view_table_ok(&v, exp->AddressOfFunctions, exp->NumberOfFunctions, sizeof(uint32_t)) &&
            pe_view_table_ok(&v, exp->AddressOfNames, exp->NumberOfNames, sizeof(uint32_t)) &&
            pe_view_table_ok(&v, exp->AddressOfNameOrdinals, exp->NumberOfNames, sizeof(uint16_t))) {
            const uint32_t *names = (const uint32_t *)(v.Base + exp->AddressOfNames);
            const uint16_t *ords  = (const uint16_t *)(v.Base + exp->AddressOfNameOrdinals);
            const uint32_t *funcs = (const uint32_t *)(v.Base + exp->AddressOfFunctions);
            PCSTR ename = NULL;
            if (pe_view_cstr_ok(&v, rd_u32(&names[hint]), APEX_LDR_MAX_STR_LEN, &ename) &&
                str_eq(ename, func_name)) {
                uint16_t ord_idx = rd_u16(&ords[hint]);
                if (ord_idx < exp->NumberOfFunctions) {
                    uint32_t fn_rva = rd_u32(&funcs[ord_idx]);
                    if (fn_rva != 0U) {
                        if ((uint64_t)fn_rva >= (uint64_t)exp_rva &&
                            (uint64_t)fn_rva < (uint64_t)exp_rva + (uint64_t)exp_size) {
                            g_LdrHintHits++;
                            if (out_hint_hit) *out_hint_hit = TRUE;
                            return resolve_forwarder_string(&v, fn_rva, out_va, 0U);
                        }
                        if (pe_view_range_ok(&v, fn_rva, 1U)) {
                            *out_va = v.Base + fn_rva;
                            g_LdrHintHits++;
                            if (out_hint_hit) *out_hint_hit = TRUE;
                            return STATUS_SUCCESS;
                        }
                    }
                }
            }
        }
    }
    g_LdrHintMisses++;
    return get_export_by_name_depth(&v, func_name, out_va, 0U);
}

static void ldr_str_append(char *dst, SIZE_T cap, PCSTR src) {
    SIZE_T pos = 0U;
    while (pos < cap && dst[pos]) pos++;
    if (pos >= cap) return;
    SIZE_T i = 0U;
    while (src && src[i] && pos + 1U < cap) {
        dst[pos++] = src[i++];
    }
    dst[pos] = '\0';
}

/* M66: App-directory-first + <exe>.local private DLL probing order before \APEX\ */
ULONG LdrBuildAppLocalDllPaths(PCSTR app_exe_path, PCSTR dll_name, char out_paths[3][160]) {
    if (!dll_name || !dll_name[0] || !out_paths) return 0U;
    for (ULONG k = 0U; k < 3U; ++k) out_paths[k][0] = '\0';
    ULONG n = 0U;
    if (app_exe_path && app_exe_path[0]) {
        /* 1. <exe>.local\<dll> */
        ldr_str_append(out_paths[n], 160U, app_exe_path);
        ldr_str_append(out_paths[n], 160U, ".local\\");
        ldr_str_append(out_paths[n], 160U, dll_name);
        n++;
        /* 2. <app_dir>\<dll> */
        SIZE_T last_sep = 0U;
        BOOLEAN has_sep = FALSE;
        for (SIZE_T i = 0U; app_exe_path[i]; ++i) {
            if (app_exe_path[i] == '\\' || app_exe_path[i] == '/') {
                last_sep = i;
                has_sep = TRUE;
            }
        }
        if (has_sep && last_sep + 1U < 150U) {
            for (SIZE_T i = 0U; i <= last_sep; ++i) out_paths[n][i] = app_exe_path[i];
            out_paths[n][last_sep + 1U] = '\0';
            ldr_str_append(out_paths[n], 160U, dll_name);
            n++;
        }
    }
    /* 3. System directory fallback: \APEX\<dll> */
    ldr_str_append(out_paths[n], 160U, "\\APEX\\");
    ldr_str_append(out_paths[n], 160U, dll_name);
    n++;
    return n;
}

NTSTATUS LdrGetExportByNameEx(uintptr_t image_base, SIZE_T image_size, PCSTR func_name, uintptr_t *out_va) {
    PE_IMAGE_VIEW v = { image_base, image_size };
    return get_export_by_name_depth(&v, func_name, out_va, 0U);
}

NTSTATUS LdrGetExportByName(uintptr_t image_base, PCSTR func_name, uintptr_t *out_va) {
    SIZE_T sz = infer_image_size(image_base);
    if (sz == 0) return STATUS_INVALID_PARAMETER;
    return LdrGetExportByNameEx(image_base, sz, func_name, out_va);
}

NTSTATUS LdrGetExportByOrdinalEx(uintptr_t image_base, SIZE_T image_size, uint16_t ordinal, uintptr_t *out_va) {
    if (!out_va || image_base == 0 || image_size == 0) return STATUS_INVALID_PARAMETER;
    PE_IMAGE_VIEW v = { image_base, image_size };
    uint32_t exp_rva = 0, exp_size = 0;
    if (!pe_get_data_dir(&v, IMAGE_DIRECTORY_ENTRY_EXPORT, NULL, &exp_rva, &exp_size) ||
        exp_rva == 0 || exp_size < sizeof(IMAGE_EXPORT_DIRECTORY)) {
        return STATUS_UNSUCCESSFUL;
    }

    const IMAGE_EXPORT_DIRECTORY *exp = (const IMAGE_EXPORT_DIRECTORY *)(v.Base + exp_rva);
    if (!pe_view_table_ok(&v, exp->AddressOfFunctions, exp->NumberOfFunctions, sizeof(uint32_t))) {
        return STATUS_INVALID_PARAMETER;
    }
    if ((uint32_t)ordinal < exp->Base) return STATUS_UNSUCCESSFUL;
    uint32_t idx = (uint32_t)ordinal - exp->Base;
    if (idx >= exp->NumberOfFunctions) return STATUS_UNSUCCESSFUL;

    const uint32_t *funcs = (const uint32_t *)(v.Base + exp->AddressOfFunctions);
    uint32_t fn_rva = rd_u32(&funcs[idx]);
    if (fn_rva == 0U) return STATUS_UNSUCCESSFUL;
    if ((uint64_t)fn_rva >= (uint64_t)exp_rva && (uint64_t)fn_rva < (uint64_t)exp_rva + (uint64_t)exp_size) {
        return resolve_forwarder_string(&v, fn_rva, out_va, 0U);
    }
    if (!pe_view_range_ok(&v, fn_rva, 1U)) return STATUS_INVALID_PARAMETER;
    *out_va = v.Base + fn_rva;
    return STATUS_SUCCESS;
}

NTSTATUS LdrGetExportByOrdinal(uintptr_t image_base, uint16_t ordinal, uintptr_t *out_va) {
    SIZE_T sz = infer_image_size(image_base);
    if (sz == 0) return STATUS_INVALID_PARAMETER;
    return LdrGetExportByOrdinalEx(image_base, sz, ordinal, out_va);
}

/* =========================================================================
 * Bounds-Checked Dual-Arch Import Directory (IAT) Binder
 * ========================================================================= */
static char g_last_missing_dll[64];
static char g_last_missing_sym[128];

static void ldr_record_missing(PCSTR dll, PCSTR sym) {
    SIZE_T i = 0;
    if (dll) {
        while (dll[i] && i + 1 < sizeof(g_last_missing_dll)) { g_last_missing_dll[i] = dll[i]; i++; }
    }
    g_last_missing_dll[i] = '\0';
    i = 0;
    if (sym) {
        while (sym[i] && i + 1 < sizeof(g_last_missing_sym)) { g_last_missing_sym[i] = sym[i]; i++; }
    }
    g_last_missing_sym[i] = '\0';
}

void LdrGetLastMissingImport(PCSTR *out_dll, PCSTR *out_sym) {
    if (out_dll) *out_dll = g_last_missing_dll;
    if (out_sym) *out_sym = g_last_missing_sym;
}

NTSTATUS LdrResolveImportsEx(uintptr_t image_base,
                             SIZE_T image_size,
                             APEX_LDR_RESOLVE_CB on_demand_loader,
                             ULONG *out_resolved_count) {
    g_last_missing_dll[0] = '\0';
    g_last_missing_sym[0] = '\0';
    if (image_base == 0 || image_size == 0) return STATUS_INVALID_PARAMETER;
    PE_IMAGE_VIEW v = { image_base, image_size };

    BOOLEAN is64 = FALSE;
    uint32_t imp_rva = 0, imp_size = 0;
    if (!pe_get_data_dir(&v, IMAGE_DIRECTORY_ENTRY_IMPORT, &is64, &imp_rva, &imp_size)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (imp_rva == 0 && imp_size == 0) {
        if (out_resolved_count) *out_resolved_count = 0;
        return STATUS_SUCCESS;
    }
    if (imp_rva == 0 || imp_size < (uint32_t)sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        return STATUS_INVALID_PARAMETER;
    }

    ULONG resolved_total = 0;
    uint32_t desc_off = 0;
    BOOLEAN found_terminator = FALSE;

    while (imp_size - desc_off >= (uint32_t)sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        const IMAGE_IMPORT_DESCRIPTOR *desc =
            (const IMAGE_IMPORT_DESCRIPTOR *)(v.Base + imp_rva + desc_off);
        if (desc->OriginalFirstThunk == 0U && desc->TimeDateStamp == 0U &&
            desc->ForwarderChain == 0U && desc->Name == 0U && desc->FirstThunk == 0U) {
            found_terminator = TRUE;
            break;
        }
        if (desc->Name == 0U || desc->FirstThunk == 0U) {
            return STATUS_INVALID_PARAMETER;
        }

        PCSTR raw_dll = NULL;
        if (!pe_view_cstr_ok(&v, desc->Name, APEX_LDR_MAX_NAME_LEN, &raw_dll)) {
            return STATUS_INVALID_PARAMETER;
        }
        PCSTR dll_name = LdrResolveApiSet(raw_dll);

        if (LdrIsModuleLoading(dll_name)) {
            return STATUS_DLL_INIT_FAILED;
        }
        PAPEX_LDR_MODULE mod = LdrFindModuleByName(dll_name);
        BOOLEAN already_loaded = (mod != NULL) ? TRUE : FALSE;
        if (!mod && on_demand_loader) {
            NTSTATUS lst = on_demand_loader(dll_name, &mod);
            if (!NT_SUCCESS(lst)) { ldr_record_missing(dll_name, "<dll-load>"); return lst; }
        }
        if (!mod || mod->State != APEX_LDR_STATE_LOADED || mod->SizeOfImage == 0) {
            return STATUS_UNSUCCESSFUL;
        }
        if (already_loaded) {
            mod->RefCount++;
        }

        uint32_t int_rva = desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk;
        uint32_t iat_rva = desc->FirstThunk;

        if (is64) {
            for (ULONG i = 0; ; ++i) {
                uint64_t in_rva  = (uint64_t)int_rva + (uint64_t)i * sizeof(uint64_t);
                uint64_t out_rva = (uint64_t)iat_rva + (uint64_t)i * sizeof(uint64_t);
                if (!pe_view_range_ok(&v, in_rva, sizeof(uint64_t)) ||
                    !pe_view_range_ok(&v, out_rva, sizeof(uint64_t))) {
                    return STATUS_INVALID_PARAMETER;
                }
                uint64_t thunk = rd_u64((const void *)(v.Base + (uintptr_t)in_rva));
                if (thunk == 0ULL) break;

                uintptr_t fn_va = 0;
                NTSTATUS st;
                PCSTR sym_name = "#ord";
                if (thunk & 0x8000000000000000ULL) {
                    st = LdrGetExportByOrdinalEx(mod->ImageBase, mod->SizeOfImage, (uint16_t)(thunk & 0xFFFFULL), &fn_va);
                } else {
                    if (!pe_view_range_ok(&v, thunk, 2U) ||
                        !pe_view_cstr_ok(&v, thunk + 2ULL, APEX_LDR_MAX_STR_LEN, &sym_name)) {
                        return STATUS_INVALID_PARAMETER;
                    }
                    uint16_t imp_hint = rd_u16((const void *)(v.Base + (uintptr_t)thunk));
                    st = LdrGetExportByNameHintEx(mod->ImageBase, mod->SizeOfImage, imp_hint, sym_name, &fn_va, NULL);
                }
                if (!NT_SUCCESS(st)) { ldr_record_missing(dll_name, sym_name); return st; }
                wr_u64((void *)(v.Base + (uintptr_t)out_rva), (uint64_t)fn_va);
                resolved_total++;
            }
        } else {
            for (ULONG i = 0; ; ++i) {
                uint64_t in_rva  = (uint64_t)int_rva + (uint64_t)i * sizeof(uint32_t);
                uint64_t out_rva = (uint64_t)iat_rva + (uint64_t)i * sizeof(uint32_t);
                if (!pe_view_range_ok(&v, in_rva, sizeof(uint32_t)) ||
                    !pe_view_range_ok(&v, out_rva, sizeof(uint32_t))) {
                    return STATUS_INVALID_PARAMETER;
                }
                uint32_t thunk = rd_u32((const void *)(v.Base + (uintptr_t)in_rva));
                if (thunk == 0U) break;

                uintptr_t fn_va = 0;
                NTSTATUS st;
                if (thunk & 0x80000000U) {
                    st = LdrGetExportByOrdinalEx(mod->ImageBase, mod->SizeOfImage, (uint16_t)(thunk & 0xFFFFU), &fn_va);
                } else {
                    PCSTR sym_name = NULL;
                    if (!pe_view_range_ok(&v, thunk, 2U) ||
                        !pe_view_cstr_ok(&v, thunk + 2ULL, APEX_LDR_MAX_STR_LEN, &sym_name)) {
                        return STATUS_INVALID_PARAMETER;
                    }
                    uint16_t imp_hint = rd_u16((const void *)(v.Base + (uintptr_t)thunk));
                    st = LdrGetExportByNameHintEx(mod->ImageBase, mod->SizeOfImage, imp_hint, sym_name, &fn_va, NULL);
                }
                if (!NT_SUCCESS(st)) return st;
                wr_u32((void *)(v.Base + (uintptr_t)out_rva), (uint32_t)fn_va);
                resolved_total++;
            }
        }
        desc_off += (uint32_t)sizeof(IMAGE_IMPORT_DESCRIPTOR);
    }

    if (!found_terminator) {
        return STATUS_INVALID_PARAMETER;
    }

    if (out_resolved_count) *out_resolved_count = resolved_total;
    return STATUS_SUCCESS;
}

NTSTATUS LdrResolveImports(uintptr_t image_base,
                           APEX_LDR_RESOLVE_CB on_demand_loader,
                           ULONG *out_resolved_count) {
    SIZE_T sz = infer_image_size(image_base);
    if (sz == 0) return STATUS_INVALID_PARAMETER;
    return LdrResolveImportsEx(image_base, sz, on_demand_loader, out_resolved_count);
}

/* =========================================================================
 * Milestone 47: Topological DllMain Ordering, PE32+ TLS (dir 9), & .pdata (dir 3)
 * ========================================================================= */
ULONG LdrGetPendingInitOrder(PAPEX_LDR_MODULE *out_mods, ULONG max_mods) {
    if (!out_mods || max_mods == 0U) return 0U;
    ULONG cnt = 0U;
    for (ULONG i = 0U; i < APEX_LDR_MAX_MODULES && cnt < max_mods; ++i) {
        if (g_LdrModules[i].InUse &&
            g_LdrModules[i].State == APEX_LDR_STATE_LOADED &&
            !g_LdrModules[i].DllMainCalled) {
            out_mods[cnt++] = &g_LdrModules[i];
        }
    }
    /* Insertion sort ascending by InitOrder (dependencies before dependents) */
    for (ULONG i = 1U; i < cnt; ++i) {
        PAPEX_LDR_MODULE key = out_mods[i];
        ULONG j = i;
        while (j > 0U && out_mods[j - 1U]->InitOrder > key->InitOrder) {
            out_mods[j] = out_mods[j - 1U];
            j--;
        }
        out_mods[j] = key;
    }
    return cnt;
}

ULONG LdrGetDetachOrder(PAPEX_LDR_MODULE *out_mods, ULONG max_mods) {
    if (!out_mods || max_mods == 0U) return 0U;
    ULONG cnt = 0U;
    for (ULONG i = 0U; i < APEX_LDR_MAX_MODULES && cnt < max_mods; ++i) {
        if (g_LdrModules[i].InUse &&
            g_LdrModules[i].State == APEX_LDR_STATE_LOADED &&
            g_LdrModules[i].DllMainCalled) {
            out_mods[cnt++] = &g_LdrModules[i];
        }
    }
    /* Insertion sort descending by InitOrder (dependents before dependencies) */
    for (ULONG i = 1U; i < cnt; ++i) {
        PAPEX_LDR_MODULE key = out_mods[i];
        ULONG j = i;
        while (j > 0U && out_mods[j - 1U]->InitOrder < key->InitOrder) {
            out_mods[j] = out_mods[j - 1U];
            j--;
        }
        out_mods[j] = key;
    }
    return cnt;
}

static BOOLEAN pe_va_in_image(const PE_IMAGE_VIEW *v, uint64_t va, uint64_t len) {
    uint64_t base = (uint64_t)v->Base;
    if (va < base) return FALSE;
    uint64_t rva = va - base;
    return pe_view_range_ok(v, rva, len);
}

NTSTATUS LdrParseTlsDirectory64(uintptr_t image_base, SIZE_T image_size,
                                APEX_TLS_DIR_INFO *out_info) {
    if (!out_info || image_base == 0 || image_size == 0) return STATUS_INVALID_PARAMETER;
    out_info->HasTls         = FALSE;
    out_info->RawDataStart   = 0ULL;
    out_info->RawDataSize    = 0U;
    out_info->ZeroFillSize   = 0U;
    out_info->AddressOfIndex = 0ULL;
    out_info->CallbacksVa    = 0ULL;
    out_info->CallbackCount  = 0U;

    PE_IMAGE_VIEW v = { image_base, image_size };
    BOOLEAN is64 = FALSE;
    uint32_t tls_rva = 0U, tls_sz = 0U;
    if (!pe_get_data_dir(&v, IMAGE_DIRECTORY_ENTRY_TLS, &is64, &tls_rva, &tls_sz)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!is64) return STATUS_INVALID_PARAMETER;
    if (tls_rva == 0U || tls_sz == 0U) {
        return STATUS_SUCCESS; /* Module has no TLS directory */
    }
    if (tls_sz < sizeof(IMAGE_TLS_DIRECTORY64) ||
        !pe_view_range_ok(&v, tls_rva, sizeof(IMAGE_TLS_DIRECTORY64))) {
        return STATUS_INVALID_PARAMETER;
    }

    const IMAGE_TLS_DIRECTORY64 *td =
        (const IMAGE_TLS_DIRECTORY64 *)(v.Base + (uintptr_t)tls_rva);
    uint64_t raw_start = rd_u64(&td->StartAddressOfRawData);
    uint64_t raw_end   = rd_u64(&td->EndAddressOfRawData);
    uint64_t idx_va    = rd_u64(&td->AddressOfIndex);
    uint64_t cbs_va    = rd_u64(&td->AddressOfCallBacks);
    uint32_t zero_fill = rd_u32(&td->SizeOfZeroFill);

    if (raw_end < raw_start) return STATUS_INVALID_PARAMETER;
    uint64_t raw_sz = raw_end - raw_start;
    if (raw_sz > 0ULL && !pe_va_in_image(&v, raw_start, raw_sz)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (idx_va == 0ULL || !pe_va_in_image(&v, idx_va, sizeof(uint32_t))) {
        return STATUS_INVALID_PARAMETER;
    }

    ULONG cb_cnt = 0U;
    if (cbs_va != 0ULL) {
        for (;;) {
            if (!pe_va_in_image(&v, cbs_va + (uint64_t)cb_cnt * sizeof(uint64_t), sizeof(uint64_t))) {
                return STATUS_INVALID_PARAMETER;
            }
            uint64_t fn_va = rd_u64((const void *)(uintptr_t)(cbs_va + (uint64_t)cb_cnt * sizeof(uint64_t)));
            if (fn_va == 0ULL) break;
            if (!pe_va_in_image(&v, fn_va, 1ULL)) {
                return STATUS_INVALID_PARAMETER;
            }
            cb_cnt++;
            if (cb_cnt > APEX_LDR_MAX_TLS_CALLBACKS) {
                return STATUS_INVALID_PARAMETER;
            }
        }
    }

    out_info->HasTls         = TRUE;
    out_info->RawDataStart   = raw_start;
    out_info->RawDataSize    = (SIZE_T)raw_sz;
    out_info->ZeroFillSize   = (SIZE_T)zero_fill;
    out_info->AddressOfIndex = idx_va;
    out_info->CallbacksVa    = cbs_va;
    out_info->CallbackCount  = cb_cnt;
    return STATUS_SUCCESS;
}

NTSTATUS LdrInitThreadTlsBlock64(const APEX_TLS_DIR_INFO *tls_info,
                                 uint32_t tls_index,
                                 void *tls_block, SIZE_T tls_block_cap) {
    if (!tls_info || !tls_info->HasTls) return STATUS_INVALID_PARAMETER;
    SIZE_T total = tls_info->RawDataSize + tls_info->ZeroFillSize;
    if (total < tls_info->RawDataSize) return STATUS_INVALID_PARAMETER; /* overflow */
    if (total > 0U && (!tls_block || tls_block_cap < total)) {
        return (NTSTATUS)0xC0000023L; /* STATUS_BUFFER_TOO_SMALL */
    }

    uint8_t *dst = (uint8_t *)tls_block;
    const uint8_t *src = (const uint8_t *)(uintptr_t)tls_info->RawDataStart;
    for (SIZE_T i = 0U; i < tls_info->RawDataSize; ++i) {
        dst[i] = src[i];
    }
    for (SIZE_T i = 0U; i < tls_info->ZeroFillSize; ++i) {
        dst[tls_info->RawDataSize + i] = 0U;
    }
    if (tls_info->AddressOfIndex != 0ULL) {
        wr_u32((void *)(uintptr_t)tls_info->AddressOfIndex, tls_index);
    }
    return STATUS_SUCCESS;
}

NTSTATUS LdrParseExceptionDirectory64(uintptr_t image_base, SIZE_T image_size,
                                      uintptr_t *out_pdata_va, ULONG *out_entry_count) {
    if (!out_pdata_va || !out_entry_count || image_base == 0 || image_size == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    *out_pdata_va    = 0;
    *out_entry_count = 0U;

    PE_IMAGE_VIEW v = { image_base, image_size };
    BOOLEAN is64 = FALSE;
    uint32_t exc_rva = 0U, exc_sz = 0U;
    if (!pe_get_data_dir(&v, IMAGE_DIRECTORY_ENTRY_EXCEPTION, &is64, &exc_rva, &exc_sz)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!is64) return STATUS_INVALID_PARAMETER;
    if (exc_rva == 0U || exc_sz == 0U) {
        return STATUS_SUCCESS;
    }
    if ((exc_sz % (uint32_t)sizeof(IMAGE_RUNTIME_FUNCTION_ENTRY)) != 0U ||
        !pe_view_range_ok(&v, exc_rva, exc_sz)) {
        return STATUS_INVALID_PARAMETER;
    }
    *out_pdata_va    = v.Base + (uintptr_t)exc_rva;
    *out_entry_count = exc_sz / (uint32_t)sizeof(IMAGE_RUNTIME_FUNCTION_ENTRY);
    return STATUS_SUCCESS;
}

const IMAGE_RUNTIME_FUNCTION_ENTRY *LdrLookupRuntimeFunction64(
    uintptr_t image_base, SIZE_T image_size, uint64_t control_pc) {
    if (image_base == 0 || image_size == 0) return NULL;
    uint64_t base64 = (uint64_t)image_base;
    if (control_pc < base64 || control_pc - base64 >= (uint64_t)image_size) {
        return NULL;
    }
    uint32_t target_rva = (uint32_t)(control_pc - base64);

    uintptr_t pdata_va = 0;
    ULONG count = 0U;
    if (!NT_SUCCESS(LdrParseExceptionDirectory64(image_base, image_size, &pdata_va, &count)) ||
        pdata_va == 0 || count == 0U) {
        return NULL;
    }

    const IMAGE_RUNTIME_FUNCTION_ENTRY *tbl = (const IMAGE_RUNTIME_FUNCTION_ENTRY *)pdata_va;
    /* Binary search (standard PE32+ .pdata is sorted by BeginAddress) */
    ULONG lo = 0U, hi = count;
    while (lo < hi) {
        ULONG mid = lo + ((hi - lo) >> 1);
        uint32_t beg = rd_u32(&tbl[mid].BeginAddress);
        uint32_t end = rd_u32(&tbl[mid].EndAddress);
        if (target_rva < beg) {
            hi = mid;
        } else if (target_rva >= end) {
            lo = mid + 1U;
        } else {
            return &tbl[mid];
        }
    }
    return NULL;
}
