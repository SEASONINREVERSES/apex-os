#include "apex_ldr.h"

static APEX_LDR_MODULE g_LdrModules[APEX_LDR_MAX_MODULES];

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
        "ws2_32.dll", "winmm.dll", "imm32.dll", "dwmapi.dll",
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
void LdrInitialize(void) {
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        g_LdrModules[i].InUse         = FALSE;
        g_LdrModules[i].Is64Bit       = FALSE;
        g_LdrModules[i].DllMainCalled = FALSE;
        g_LdrModules[i].ImageBase     = 0;
        g_LdrModules[i].EntryPoint    = 0;
        g_LdrModules[i].SizeOfImage   = 0;
        g_LdrModules[i].RefCount      = 0;
        g_LdrModules[i].Name[0]       = '\0';
    }
}

PAPEX_LDR_MODULE LdrFindModuleByName(PCSTR name) {
    if (!name) return NULL;
    PCSTR resolved = LdrResolveApiSet(name);
    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (g_LdrModules[i].InUse && str_ieq(g_LdrModules[i].Name, resolved)) {
            return &g_LdrModules[i];
        }
    }
    return NULL;
}

NTSTATUS LdrRegisterModule(PCSTR name,
                           uintptr_t image_base,
                           uintptr_t entry_point,
                           ULONG size_of_image,
                           BOOLEAN is_64bit,
                           PAPEX_LDR_MODULE *out_mod) {
    if (!name || image_base == 0) return STATUS_INVALID_PARAMETER;

    PAPEX_LDR_MODULE existing = LdrFindModuleByName(name);
    if (existing) {
        existing->RefCount++;
        if (out_mod) *out_mod = existing;
        return STATUS_SUCCESS;
    }

    for (ULONG i = 0; i < APEX_LDR_MAX_MODULES; ++i) {
        if (!g_LdrModules[i].InUse) {
            g_LdrModules[i].InUse         = TRUE;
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
        if (g_LdrModules[i].InUse) n++;
    }
    return n;
}

/* =========================================================================
 * PE32 / PE32+ Data Directory Helper
 * ========================================================================= */
static BOOLEAN pe_get_data_dir(uintptr_t image_base,
                               ULONG dir_index,
                               BOOLEAN *out_is64,
                               uint32_t *out_rva,
                               uint32_t *out_size) {
    if (image_base == 0 || dir_index >= IMAGE_NUMBEROF_DIRECTORY_ENTRIES) return FALSE;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)image_base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return FALSE;

    const uint8_t *nt = (const uint8_t *)(image_base + (uintptr_t)dos->e_lfanew);
    uint32_t sig = *(const uint32_t *)nt;
    if (sig != IMAGE_NT_SIGNATURE) return FALSE;

    const uint8_t *opt = nt + 4U + sizeof(IMAGE_FILE_HEADER);
    uint16_t magic = *(const uint16_t *)opt;

    const IMAGE_DATA_DIRECTORY *dirs = NULL;
    if (magic == 0x010BU) {
        if (out_is64) *out_is64 = FALSE;
        /* DataDirectory starts at offset 96 in PE32 OptionalHeader */
        dirs = (const IMAGE_DATA_DIRECTORY *)(opt + 96U);
    } else if (magic == 0x020BU) {
        if (out_is64) *out_is64 = TRUE;
        /* DataDirectory starts at offset 112 in PE32+ OptionalHeader */
        dirs = (const IMAGE_DATA_DIRECTORY *)(opt + 112U);
    } else {
        return FALSE;
    }

    if (out_rva)  *out_rva  = dirs[dir_index].VirtualAddress;
    if (out_size) *out_size = dirs[dir_index].Size;
    return TRUE;
}

/* =========================================================================
 * Dual-Arch Base Relocations (HIGHLOW for i386, DIR64 for amd64)
 * ========================================================================= */
NTSTATUS LdrApplyRelocations(uintptr_t image_base, uintptr_t preferred_base) {
    if (image_base == preferred_base) return STATUS_SUCCESS;

    uint32_t reloc_rva = 0, reloc_size = 0;
    if (!pe_get_data_dir(image_base, IMAGE_DIRECTORY_ENTRY_BASERELOC, NULL, &reloc_rva, &reloc_size)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (reloc_rva == 0 || reloc_size == 0) return STATUS_SUCCESS;

    intptr_t delta = (intptr_t)(image_base - preferred_base);
    uint32_t offset = 0;

    while (offset + sizeof(IMAGE_BASE_RELOCATION) <= reloc_size) {
        const IMAGE_BASE_RELOCATION *blk =
            (const IMAGE_BASE_RELOCATION *)(image_base + reloc_rva + offset);
        if (blk->SizeOfBlock < sizeof(IMAGE_BASE_RELOCATION)) break;

        uint32_t count = (blk->SizeOfBlock - (uint32_t)sizeof(IMAGE_BASE_RELOCATION)) / 2U;
        const uint16_t *entries = (const uint16_t *)(blk + 1);

        for (uint32_t i = 0; i < count; ++i) {
            uint16_t type = (uint16_t)(entries[i] >> 12);
            uint16_t off  = (uint16_t)(entries[i] & 0x0FFFU);
            uintptr_t target = image_base + blk->VirtualAddress + off;

            if (type == IMAGE_REL_BASED_HIGHLOW) {
                uint32_t *patch32 = (uint32_t *)target;
                *patch32 = (uint32_t)((intptr_t)(*patch32) + delta);
            } else if (type == IMAGE_REL_BASED_DIR64) {
                uint64_t *patch64 = (uint64_t *)target;
                *patch64 = (uint64_t)((int64_t)(*patch64) + (int64_t)delta);
            }
        }
        offset += blk->SizeOfBlock;
    }
    return STATUS_SUCCESS;
}

/* =========================================================================
 * Export Lookup (By Name, By Ordinal, and Forwarded Exports "DLL.Func")
 * ========================================================================= */
static NTSTATUS resolve_forwarder_string(PCSTR fwd, uintptr_t *out_va) {
    if (!fwd || !out_va) return STATUS_INVALID_PARAMETER;
    char dll_buf[APEX_LDR_MAX_NAME_LEN];
    SIZE_T i = 0;
    while (fwd[i] && fwd[i] != '.' && i + 5U < APEX_LDR_MAX_NAME_LEN) {
        dll_buf[i] = fwd[i];
        i++;
    }
    if (fwd[i] != '.') return STATUS_UNSUCCESSFUL;
    dll_buf[i++] = '.';
    dll_buf[i++] = 'd';
    dll_buf[i++] = 'l';
    dll_buf[i++] = 'l';
    dll_buf[i]   = '\0';

    PCSTR target_func = fwd + (i - 3U); /* points right after '.' */
    PAPEX_LDR_MODULE mod = LdrFindModuleByName(dll_buf);
    if (!mod) return STATUS_UNSUCCESSFUL;
    return LdrGetExportByName(mod->ImageBase, target_func, out_va);
}

NTSTATUS LdrGetExportByName(uintptr_t image_base, PCSTR func_name, uintptr_t *out_va) {
    if (!func_name || !out_va) return STATUS_INVALID_PARAMETER;
    uint32_t exp_rva = 0, exp_size = 0;
    if (!pe_get_data_dir(image_base, IMAGE_DIRECTORY_ENTRY_EXPORT, NULL, &exp_rva, &exp_size) ||
        exp_rva == 0) {
        return STATUS_UNSUCCESSFUL;
    }

    const IMAGE_EXPORT_DIRECTORY *exp = (const IMAGE_EXPORT_DIRECTORY *)(image_base + exp_rva);
    const uint32_t *names = (const uint32_t *)(image_base + exp->AddressOfNames);
    const uint16_t *ords  = (const uint16_t *)(image_base + exp->AddressOfNameOrdinals);
    const uint32_t *funcs = (const uint32_t *)(image_base + exp->AddressOfFunctions);

    for (uint32_t i = 0; i < exp->NumberOfNames; ++i) {
        PCSTR ename = (PCSTR)(image_base + names[i]);
        if (str_eq(ename, func_name)) {
            uint16_t ord_idx = ords[i];
            if (ord_idx >= exp->NumberOfFunctions) return STATUS_UNSUCCESSFUL;
            uint32_t fn_rva = funcs[ord_idx];
            if (fn_rva >= exp_rva && fn_rva < exp_rva + exp_size) {
                return resolve_forwarder_string((PCSTR)(image_base + fn_rva), out_va);
            }
            *out_va = image_base + fn_rva;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS LdrGetExportByOrdinal(uintptr_t image_base, uint16_t ordinal, uintptr_t *out_va) {
    if (!out_va) return STATUS_INVALID_PARAMETER;
    uint32_t exp_rva = 0, exp_size = 0;
    if (!pe_get_data_dir(image_base, IMAGE_DIRECTORY_ENTRY_EXPORT, NULL, &exp_rva, &exp_size) ||
        exp_rva == 0) {
        return STATUS_UNSUCCESSFUL;
    }

    const IMAGE_EXPORT_DIRECTORY *exp = (const IMAGE_EXPORT_DIRECTORY *)(image_base + exp_rva);
    if ((uint32_t)ordinal < exp->Base) return STATUS_UNSUCCESSFUL;
    uint32_t idx = (uint32_t)ordinal - exp->Base;
    if (idx >= exp->NumberOfFunctions) return STATUS_UNSUCCESSFUL;

    const uint32_t *funcs = (const uint32_t *)(image_base + exp->AddressOfFunctions);
    uint32_t fn_rva = funcs[idx];
    if (fn_rva >= exp_rva && fn_rva < exp_rva + exp_size) {
        return resolve_forwarder_string((PCSTR)(image_base + fn_rva), out_va);
    }
    *out_va = image_base + fn_rva;
    return STATUS_SUCCESS;
}

/* =========================================================================
 * Dual-Arch Import Directory (IAT) Binder
 * ========================================================================= */
NTSTATUS LdrResolveImports(uintptr_t image_base,
                           APEX_LDR_RESOLVE_CB on_demand_loader,
                           ULONG *out_resolved_count) {
    BOOLEAN is64 = FALSE;
    uint32_t imp_rva = 0, imp_size = 0;
    if (!pe_get_data_dir(image_base, IMAGE_DIRECTORY_ENTRY_IMPORT, &is64, &imp_rva, &imp_size)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (imp_rva == 0 || imp_size == 0) {
        if (out_resolved_count) *out_resolved_count = 0;
        return STATUS_SUCCESS;
    }

    ULONG resolved_total = 0;
    const IMAGE_IMPORT_DESCRIPTOR *desc = (const IMAGE_IMPORT_DESCRIPTOR *)(image_base + imp_rva);

    while (desc->Name != 0U) {
        PCSTR raw_dll = (PCSTR)(image_base + desc->Name);
        PCSTR dll_name = LdrResolveApiSet(raw_dll);

        PAPEX_LDR_MODULE mod = LdrFindModuleByName(dll_name);
        if (!mod && on_demand_loader) {
            NTSTATUS lst = on_demand_loader(dll_name, &mod);
            if (!NT_SUCCESS(lst)) return lst;
        }
        if (!mod) return STATUS_UNSUCCESSFUL;

        uint32_t int_rva = desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk;
        uint32_t iat_rva = desc->FirstThunk;

        if (is64) {
            const uint64_t *thunk_in = (const uint64_t *)(image_base + int_rva);
            uint64_t       *iat_out  = (uint64_t *)(image_base + iat_rva);
            for (ULONG i = 0; thunk_in[i] != 0ULL; ++i) {
                uintptr_t fn_va = 0;
                NTSTATUS st;
                if (thunk_in[i] & 0x8000000000000000ULL) {
                    st = LdrGetExportByOrdinal(mod->ImageBase, (uint16_t)(thunk_in[i] & 0xFFFFULL), &fn_va);
                } else {
                    const IMAGE_IMPORT_BY_NAME *ibn =
                        (const IMAGE_IMPORT_BY_NAME *)(image_base + (uintptr_t)thunk_in[i]);
                    st = LdrGetExportByName(mod->ImageBase, ibn->Name, &fn_va);
                }
                if (!NT_SUCCESS(st)) return st;
                iat_out[i] = (uint64_t)fn_va;
                resolved_total++;
            }
        } else {
            const uint32_t *thunk_in = (const uint32_t *)(image_base + int_rva);
            uint32_t       *iat_out  = (uint32_t *)(image_base + iat_rva);
            for (ULONG i = 0; thunk_in[i] != 0U; ++i) {
                uintptr_t fn_va = 0;
                NTSTATUS st;
                if (thunk_in[i] & 0x80000000U) {
                    st = LdrGetExportByOrdinal(mod->ImageBase, (uint16_t)(thunk_in[i] & 0xFFFFU), &fn_va);
                } else {
                    const IMAGE_IMPORT_BY_NAME *ibn =
                        (const IMAGE_IMPORT_BY_NAME *)(image_base + (uintptr_t)thunk_in[i]);
                    st = LdrGetExportByName(mod->ImageBase, ibn->Name, &fn_va);
                }
                if (!NT_SUCCESS(st)) return st;
                iat_out[i] = (uint32_t)fn_va;
                resolved_total++;
            }
        }
        desc++;
    }

    if (out_resolved_count) *out_resolved_count = resolved_total;
    return STATUS_SUCCESS;
}
