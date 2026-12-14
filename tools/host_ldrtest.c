#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#include "apex_ldr.h"

/* Synthesize minimal valid in-memory PE32+ headers for host verification */
static void init_pe64_skeleton(uint8_t *buf, uint32_t exp_rva, uint32_t exp_sz,
                               uint32_t imp_rva, uint32_t imp_sz,
                               uint32_t rel_rva, uint32_t rel_sz) {
    memset(buf, 0, 4096);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)buf;
    dos->e_magic  = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x40;

    uint8_t *nt = buf + 0x40;
    *(uint32_t *)nt = IMAGE_NT_SIGNATURE;
    IMAGE_FILE_HEADER *fh = (IMAGE_FILE_HEADER *)(nt + 4);
    fh->SizeOfOptionalHeader = 0xF0;

    uint8_t *opt = nt + 4 + sizeof(IMAGE_FILE_HEADER);
    *(uint16_t *)opt = 0x020B; /* PE32+ */
    *(uint32_t *)(opt + 56)  = 4096; /* SizeOfImage */
    *(uint32_t *)(opt + 108) = 16;   /* NumberOfRvaAndSizes */

    IMAGE_DATA_DIRECTORY *dirs = (IMAGE_DATA_DIRECTORY *)(opt + 112);
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress    = exp_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].Size              = exp_sz;
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress    = imp_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].Size              = imp_sz;
    dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = rel_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size           = rel_sz;
}

/* Synthesize minimal valid in-memory PE32 (i386) headers */
static void init_pe32_skeleton(uint8_t *buf, uint32_t exp_rva, uint32_t exp_sz,
                               uint32_t imp_rva, uint32_t imp_sz,
                               uint32_t rel_rva, uint32_t rel_sz) {
    memset(buf, 0, 4096);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)buf;
    dos->e_magic  = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x40;

    uint8_t *nt = buf + 0x40;
    *(uint32_t *)nt = IMAGE_NT_SIGNATURE;
    IMAGE_FILE_HEADER *fh = (IMAGE_FILE_HEADER *)(nt + 4);
    fh->SizeOfOptionalHeader = 0xE0;

    uint8_t *opt = nt + 4 + sizeof(IMAGE_FILE_HEADER);
    *(uint16_t *)opt = 0x010B; /* PE32 */
    *(uint32_t *)(opt + 56) = 4096; /* SizeOfImage */
    *(uint32_t *)(opt + 92) = 16;   /* NumberOfRvaAndSizes */

    IMAGE_DATA_DIRECTORY *dirs = (IMAGE_DATA_DIRECTORY *)(opt + 96);
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress    = exp_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].Size              = exp_sz;
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress    = imp_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].Size              = imp_sz;
    dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = rel_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size           = rel_sz;
}


/* =========================================================================
 * Milestone 9: Simulated Dynamic Host Loader for Dependency Edge-Case Tests
 * ========================================================================= */
typedef struct _SIM_DLL_SPEC {
    const char *Name;
    const char *ExportName;
    uint32_t    ExportRva;
    const char *ImpDll0;
    const char *ImpFn0;
    const char *ImpDll1;
    const char *ImpFn1;
    const char *ImpDll2;
    const char *ImpFn2;
} SIM_DLL_SPEC;

static const SIM_DLL_SPEC g_SimCatalog[] = {
    /* Self-importing DLL */
    { "self.dll",   "SelfFn",   0x0500U, "self.dll",     "SelfFn",      NULL,         NULL,       NULL,       NULL },
    /* Two-DLL cycle: cyca -> (kernel32, helper, cycb) -> cyca */
    { "helper.dll", "HelperFn", 0x0510U, NULL,           NULL,          NULL,         NULL,       NULL,       NULL },
    { "cyca.dll",   "CycAFn",   0x0520U, "kernel32.dll", "ExitProcess", "helper.dll", "HelperFn", "cycb.dll", "CycBFn" },
    { "cycb.dll",   "CycBFn",   0x0530U, "cyca.dll",     "CycAFn",      NULL,         NULL,       NULL,       NULL },
    /* Normal 3-level chain: top -> mid -> leaf -> kernel32 */
    { "leaf.dll",   "LeafFn",   0x0540U, "kernel32.dll", "ExitProcess", NULL,         NULL,       NULL,       NULL },
    { "mid.dll",    "MidFn",    0x0550U, "leaf.dll",     "LeafFn",      NULL,         NULL,       NULL,       NULL },
    { "top.dll",    "TopFn",    0x0560U, "mid.dll",      "MidFn",       NULL,         NULL,       NULL,       NULL },
    /* Clean standalone valid DLL for post-failure recovery check */
    { "good.dll",   "GoodFn",   0x0570U, "kernel32.dll", "ExitProcess", NULL,         NULL,       NULL,       NULL }
};

static int g_SimActiveMaps = 0;
static int g_SimCurDepth   = 0;
static int g_SimMaxDepth   = 0;

static void sim_evict_cb(uintptr_t image_base, ULONG size_of_image) {
    (void)size_of_image;
    if (image_base != 0) {
        free((void *)image_base);
        g_SimActiveMaps--;
    }
}

static void build_sim_pe64(uint8_t *buf, const SIM_DLL_SPEC *spec) {
    uint32_t exp_rva = spec->ExportName ? 0x200U : 0U;
    uint32_t exp_sz  = spec->ExportName ? 0x100U : 0U;
    uint32_t imp_cnt = 0U;
    if (spec->ImpDll0) imp_cnt++;
    if (spec->ImpDll1) imp_cnt++;
    if (spec->ImpDll2) imp_cnt++;
    uint32_t imp_rva = imp_cnt ? 0x300U : 0U;
    uint32_t imp_sz  = imp_cnt ? (imp_cnt + 1U) * (uint32_t)sizeof(IMAGE_IMPORT_DESCRIPTOR) : 0U;

    init_pe64_skeleton(buf, exp_rva, exp_sz, imp_rva, imp_sz, 0, 0);

    if (spec->ExportName) {
        IMAGE_EXPORT_DIRECTORY *ed = (IMAGE_EXPORT_DIRECTORY *)(buf + 0x200);
        ed->Base                  = 1;
        ed->NumberOfFunctions     = 1;
        ed->NumberOfNames         = 1;
        ed->AddressOfFunctions    = 0x240;
        ed->AddressOfNames        = 0x250;
        ed->AddressOfNameOrdinals = 0x260;
        *(uint32_t *)(buf + 0x240) = spec->ExportRva;
        *(uint32_t *)(buf + 0x250) = 0x270U;
        *(uint16_t *)(buf + 0x260) = 0U;
        strcpy((char *)(buf + 0x270), spec->ExportName);
    }

    const char *dlls[3] = { spec->ImpDll0, spec->ImpDll1, spec->ImpDll2 };
    const char *fns[3]  = { spec->ImpFn0,  spec->ImpFn1,  spec->ImpFn2  };
    IMAGE_IMPORT_DESCRIPTOR *desc = (IMAGE_IMPORT_DESCRIPTOR *)(buf + 0x300);
    for (uint32_t i = 0; i < imp_cnt; ++i) {
        uint32_t int_rva  = 0x380U + i * 0x20U;
        uint32_t iat_rva  = 0x400U + i * 0x20U;
        uint32_t name_rva = 0x480U + i * 0x40U;
        uint32_t ibn_rva  = 0x580U + i * 0x40U;
        desc[i].OriginalFirstThunk = int_rva;
        desc[i].Name               = name_rva;
        desc[i].FirstThunk         = iat_rva;
        strcpy((char *)(buf + name_rva), dlls[i]);
        *(uint64_t *)(buf + int_rva) = (uint64_t)ibn_rva;
        *(uint64_t *)(buf + int_rva + 8U) = 0ULL;
        strcpy((char *)(buf + ibn_rva + 2U), fns[i]);
    }
}

static const SIM_DLL_SPEC *find_sim_spec(PCSTR name) {
    for (size_t i = 0; i < sizeof(g_SimCatalog) / sizeof(g_SimCatalog[0]); ++i) {
        if (strcmp(g_SimCatalog[i].Name, name) == 0) return &g_SimCatalog[i];
    }
    return NULL;
}

static NTSTATUS sim_on_demand_load(PCSTR dll_name, PAPEX_LDR_MODULE *out_mod) {
    if (!dll_name || !out_mod) return STATUS_INVALID_PARAMETER;
    if (LdrIsModuleLoading(dll_name)) return STATUS_DLL_INIT_FAILED;
    PAPEX_LDR_MODULE existing = LdrFindModuleByName(dll_name);
    if (existing) {
        *out_mod = existing;
        return STATUS_SUCCESS;
    }

    const SIM_DLL_SPEC *spec = find_sim_spec(dll_name);
    if (!spec) return STATUS_UNSUCCESSFUL;

    PAPEX_LDR_MODULE slot = NULL;
    NTSTATUS st = LdrBeginModuleLoad(dll_name, &slot);
    if (!NT_SUCCESS(st)) return st;

    /* Verify LOADING module is never exposed as LOADED */
    if (LdrFindModuleByName(dll_name) != NULL || !LdrIsModuleLoading(dll_name)) {
        LdrAbortModuleLoad(slot, NULL);
        return STATUS_UNSUCCESSFUL;
    }

    g_SimCurDepth++;
    if (g_SimCurDepth > g_SimMaxDepth) g_SimMaxDepth = g_SimCurDepth;

    uint8_t *img = (uint8_t *)malloc(4096U);
    if (!img) {
        g_SimCurDepth--;
        LdrAbortModuleLoad(slot, NULL);
        return STATUS_NO_MEMORY;
    }
    g_SimActiveMaps++;
    build_sim_pe64(img, spec);

    APEX_LDR_SNAPSHOT snap;
    LdrSnapshotState(&snap);

    ULONG resolved = 0;
    st = LdrResolveImportsEx((uintptr_t)img, 4096U, sim_on_demand_load, &resolved);
    if (!NT_SUCCESS(st)) {
        LdrRollbackState(&snap, sim_evict_cb);
        LdrAbortModuleLoad(slot, NULL);
        free(img);
        g_SimActiveMaps--;
        g_SimCurDepth--;
        return st;
    }

    st = LdrCommitModuleLoad(slot, (uintptr_t)img, 0, 4096U, TRUE);
    if (!NT_SUCCESS(st)) {
        LdrRollbackState(&snap, sim_evict_cb);
        LdrAbortModuleLoad(slot, NULL);
        free(img);
        g_SimActiveMaps--;
        g_SimCurDepth--;
        return st;
    }

    g_SimCurDepth--;
    *out_mod = slot;
    return STATUS_SUCCESS;
}

int main(void) {
    LdrInitialize();

    /* 1. Verify API-Set redirection */
    if (strcmp(LdrResolveApiSet("api-ms-win-core-processthreads-l1-1-0.dll"), "kernel32.dll") != 0 ||
        strcmp(LdrResolveApiSet("api-ms-win-crt-runtime-l1-1-0.dll"), "ucrtbase.dll") != 0 ||
        strcmp(LdrResolveApiSet("user32.dll"), "user32.dll") != 0) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: API-Set resolution mismatch\n");
        return 1;
    }

    /* 2. Build synthetic ntdll.dll exporting RtlAllocateHeap at RVA 0x0500 */
    static uint8_t ntdll_img[4096];
    init_pe64_skeleton(ntdll_img, 0x200, 0x100, 0, 0, 0, 0);
    IMAGE_EXPORT_DIRECTORY *nt_exp = (IMAGE_EXPORT_DIRECTORY *)(ntdll_img + 0x200);
    nt_exp->Base                  = 1;
    nt_exp->NumberOfFunctions     = 1;
    nt_exp->NumberOfNames         = 1;
    nt_exp->AddressOfFunctions    = 0x240;
    nt_exp->AddressOfNames        = 0x250;
    nt_exp->AddressOfNameOrdinals = 0x260;
    *(uint32_t *)(ntdll_img + 0x240) = 0x0500U;
    *(uint32_t *)(ntdll_img + 0x250) = 0x270U;
    *(uint16_t *)(ntdll_img + 0x260) = 0U;
    strcpy((char *)(ntdll_img + 0x270), "RtlAllocateHeap");

    LdrRegisterModule("ntdll.dll", (uintptr_t)ntdll_img, 0, 4096, TRUE, NULL);

    /* 3. Build synthetic kernel32.dll exporting ExitProcess (0x0600) + Forwarded HeapAlloc -> NTDLL.RtlAllocateHeap */
    static uint8_t k32_img[4096];
    init_pe64_skeleton(k32_img, 0x200, 0x120, 0, 0, 0, 0);
    IMAGE_EXPORT_DIRECTORY *k_exp = (IMAGE_EXPORT_DIRECTORY *)(k32_img + 0x200);
    k_exp->Base                  = 1;
    k_exp->NumberOfFunctions     = 2;
    k_exp->NumberOfNames         = 2;
    k_exp->AddressOfFunctions    = 0x240;
    k_exp->AddressOfNames        = 0x250;
    k_exp->AddressOfNameOrdinals = 0x260;
    *(uint32_t *)(k32_img + 0x240) = 0x0600U; /* ExitProcess */
    *(uint32_t *)(k32_img + 0x244) = 0x02C0U; /* Forwarder inside [0x200, 0x320) */
    *(uint32_t *)(k32_img + 0x250) = 0x270U;
    *(uint32_t *)(k32_img + 0x254) = 0x288U;
    *(uint16_t *)(k32_img + 0x260) = 0U;
    *(uint16_t *)(k32_img + 0x262) = 1U;
    strcpy((char *)(k32_img + 0x270), "ExitProcess");
    strcpy((char *)(k32_img + 0x288), "HeapAlloc");
    strcpy((char *)(k32_img + 0x2C0), "NTDLL.RtlAllocateHeap");

    LdrRegisterModule("kernel32.dll", (uintptr_t)k32_img, 0, 4096, TRUE, NULL);

    /* 4. Build synthetic PE32+ app importing api-ms-win-core-processthreads-l1-1-0.dll!ExitProcess & HeapAlloc + DIR64 reloc */
    static uint8_t app_img[4096];
    init_pe64_skeleton(app_img, 0, 0, 0x300, 0x40, 0x400, 12);

    IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR *)(app_img + 0x300);
    imp[0].OriginalFirstThunk = 0x340;
    imp[0].Name               = 0x380;
    imp[0].FirstThunk         = 0x360;
    strcpy((char *)(app_img + 0x380), "api-ms-win-core-processthreads-l1-1-0.dll");

    /* INT entries (64-bit) */
    *(uint64_t *)(app_img + 0x340) = 0x3C0ULL;
    *(uint64_t *)(app_img + 0x348) = 0x3D8ULL;
    *(uint64_t *)(app_img + 0x350) = 0ULL;

    /* IMAGE_IMPORT_BY_NAME entries */
    strcpy((char *)(app_img + 0x3C2), "ExitProcess");
    strcpy((char *)(app_img + 0x3DA), "HeapAlloc");

    /* DIR64 relocation block at 0x400 patching 64-bit pointer at RVA 0x500 */
#if UINTPTR_MAX > 0xFFFFFFFFU
    const uintptr_t pref_base = (uintptr_t)0x140000000ULL;
#else
    const uintptr_t pref_base = (uintptr_t)0x10000000U;
#endif
    IMAGE_BASE_RELOCATION *rel = (IMAGE_BASE_RELOCATION *)(app_img + 0x400);
    rel->VirtualAddress = 0x500;
    rel->SizeOfBlock    = 12;
    *(uint16_t *)(app_img + 0x408) = (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x000);
    *(uint16_t *)(app_img + 0x40A) = 0; /* padding */
    *(uint64_t *)(app_img + 0x500) = (uint64_t)pref_base + 0x123ULL;

    /* Legacy API must reject unregistered untrusted buffer instead of inferring size from PE headers */
    ULONG resolved = 0;
    if (NT_SUCCESS(LdrResolveImports((uintptr_t)app_img, NULL, &resolved))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Legacy LdrResolveImports inferred size on unregistered buffer\n");
        return 1;
    }

    NTSTATUS st = LdrApplyRelocationsEx((uintptr_t)app_img, sizeof(app_img), pref_base);
    if (!NT_SUCCESS(st) || *(uint64_t *)(app_img + 0x500) != (uint64_t)((uintptr_t)app_img + 0x123U)) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: DIR64 relocation mismatch\n");
        return 1;
    }

    st = LdrResolveImportsEx((uintptr_t)app_img, sizeof(app_img), NULL, &resolved);
    if (!NT_SUCCESS(st) || resolved != 2U) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: LdrResolveImportsEx failed (st=0x%08X, resolved=%u)\n",
                (unsigned)st, (unsigned)resolved);
        return 1;
    }

    uint64_t iat0 = *(uint64_t *)(app_img + 0x360);
    uint64_t iat1 = *(uint64_t *)(app_img + 0x368);
    if (iat0 != (uint64_t)((uintptr_t)k32_img + 0x600U) ||
        iat1 != (uint64_t)((uintptr_t)ntdll_img + 0x500U)) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: IAT target VA mismatch\n");
        return 1;
    }

    /* 4B. Valid PE32 (i386) app with HIGHLOW relocation + exact-boundary import directory */
    static uint8_t app32_img[4096];
    const uint32_t exact_imp_rva = 4096U - 40U; /* 1 descriptor + 1 NULL terminator flush with end */
    init_pe32_skeleton(app32_img, 0, 0, exact_imp_rva, 40U, 0x400, 12);
    IMAGE_IMPORT_DESCRIPTOR *imp32 = (IMAGE_IMPORT_DESCRIPTOR *)(app32_img + exact_imp_rva);
    imp32[0].OriginalFirstThunk = 0x340;
    imp32[0].Name               = 0x380;
    imp32[0].FirstThunk         = 0x360;
    strcpy((char *)(app32_img + 0x380), "kernel32.dll");
    *(uint32_t *)(app32_img + 0x340) = 0x3C0U;
    *(uint32_t *)(app32_img + 0x344) = 0U;
    strcpy((char *)(app32_img + 0x3C2), "ExitProcess");

    IMAGE_BASE_RELOCATION *rel32 = (IMAGE_BASE_RELOCATION *)(app32_img + 0x400);
    rel32->VirtualAddress = 0x500;
    rel32->SizeOfBlock    = 12;
    *(uint16_t *)(app32_img + 0x408) = (uint16_t)((IMAGE_REL_BASED_HIGHLOW << 12) | 0x000);
    *(uint32_t *)(app32_img + 0x500) = 0x00400123U;
    st = LdrApplyRelocationsEx((uintptr_t)app32_img, sizeof(app32_img), (uintptr_t)0x00400000U);
    if (!NT_SUCCESS(st) || *(uint32_t *)(app32_img + 0x500) != (uint32_t)((uintptr_t)app32_img + 0x123U)) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: PE32 HIGHLOW relocation mismatch\n");
        return 1;
    }
    ULONG resolved32 = 0;
    st = LdrResolveImportsEx((uintptr_t)app32_img, sizeof(app32_img), NULL, &resolved32);
    if (!NT_SUCCESS(st) || resolved32 != 1U ||
        *(uint32_t *)(app32_img + 0x360) != (uint32_t)((uintptr_t)k32_img + 0x600U)) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: PE32 exact-boundary import resolution failed\n");
        return 1;
    }

    /* 5. Malformed nested-PE negative tests (OOB reloc, OOB IAT, forwarder cycle) */
    static uint8_t bad_rel[4096];
    init_pe64_skeleton(bad_rel, 0, 0, 0, 0, 0x400, 12);
    IMAGE_BASE_RELOCATION *brel = (IMAGE_BASE_RELOCATION *)(bad_rel + 0x400);
    brel->VirtualAddress = 0x2000; /* Outside 4096-byte image */
    brel->SizeOfBlock    = 12;
    *(uint16_t *)(bad_rel + 0x408) = (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x000);
    if (NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)bad_rel, sizeof(bad_rel), pref_base))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: OOB relocation target was not rejected\n");
        return 1;
    }

    /* 5B. Fixed-base images (RELOCS_STRIPPED or missing base relocation dir) */
    static uint8_t fixed_img64[4096];
    init_pe64_skeleton(fixed_img64, 0, 0, 0, 0, 0, 0);
    IMAGE_FILE_HEADER *ffh64 = (IMAGE_FILE_HEADER *)(fixed_img64 + 0x44);
    ffh64->Characteristics = IMAGE_FILE_RELOCS_STRIPPED;
    /* Preferred base match must succeed without relocations */
    if (!NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)fixed_img64, sizeof(fixed_img64), (uintptr_t)fixed_img64))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: fixed-base PE32+ rejected at preferred base\n");
        return 1;
    }
    /* Conflicting base with RELOCS_STRIPPED and no dir 5 must fail */
    if (NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)fixed_img64, sizeof(fixed_img64), pref_base))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: fixed-base PE32+ rebased without dir 5\n");
        return 1;
    }
    /* Conflicting base without RELOCS_STRIPPED and without dir 5 must also fail */
    ffh64->Characteristics = 0;
    if (NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)fixed_img64, sizeof(fixed_img64), pref_base))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: PE32+ without dir 5 rebased\n");
        return 1;
    }
    /* Conflicting base with RELOCS_STRIPPED must fail even if a valid dir 5 block is present */
    init_pe64_skeleton(fixed_img64, 0, 0, 0, 0, 0x400, 12);
    ffh64 = (IMAGE_FILE_HEADER *)(fixed_img64 + 0x44);
    ffh64->Characteristics = IMAGE_FILE_RELOCS_STRIPPED;
    IMAGE_BASE_RELOCATION *frel64 = (IMAGE_BASE_RELOCATION *)(fixed_img64 + 0x400);
    frel64->VirtualAddress = 0x500;
    frel64->SizeOfBlock    = 12;
    *(uint16_t *)(fixed_img64 + 0x408) = (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x000);
    *(uint64_t *)(fixed_img64 + 0x500) = 0x1122334455667788ULL;
    if (LdrApplyRelocationsEx((uintptr_t)fixed_img64, sizeof(fixed_img64), pref_base) != STATUS_INVALID_PARAMETER ||
        *(uint64_t *)(fixed_img64 + 0x500) != 0x1122334455667788ULL) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: RELOCS_STRIPPED PE32+ was rebased despite flag\n");
        return 1;
    }
    /* Same guarantee for PE32 (i386) */
    static uint8_t fixed_img32[4096];
    init_pe32_skeleton(fixed_img32, 0, 0, 0, 0, 0x400, 12);
    IMAGE_FILE_HEADER *ffh32 = (IMAGE_FILE_HEADER *)(fixed_img32 + 0x44);
    ffh32->Characteristics = IMAGE_FILE_RELOCS_STRIPPED;
    IMAGE_BASE_RELOCATION *frel32 = (IMAGE_BASE_RELOCATION *)(fixed_img32 + 0x400);
    frel32->VirtualAddress = 0x500;
    frel32->SizeOfBlock    = 12;
    *(uint16_t *)(fixed_img32 + 0x408) = (uint16_t)((IMAGE_REL_BASED_HIGHLOW << 12) | 0x000);
    *(uint32_t *)(fixed_img32 + 0x500) = 0xAABBCCDDU;
    if (LdrApplyRelocationsEx((uintptr_t)fixed_img32, sizeof(fixed_img32), (uintptr_t)0x00400000U) != STATUS_INVALID_PARAMETER ||
        *(uint32_t *)(fixed_img32 + 0x500) != 0xAABBCCDDU) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: RELOCS_STRIPPED PE32 was rebased despite flag\n");
        return 1;
    }

    static uint8_t bad_imp[4096];
    init_pe64_skeleton(bad_imp, 0, 0, 0x300, 0x40, 0, 0);
    IMAGE_IMPORT_DESCRIPTOR *bimp = (IMAGE_IMPORT_DESCRIPTOR *)(bad_imp + 0x300);
    bimp[0].OriginalFirstThunk = 0x340;
    bimp[0].Name               = 0x380;
    bimp[0].FirstThunk         = 0x2000; /* OOB IAT write target */
    strcpy((char *)(bad_imp + 0x380), "kernel32.dll");
    *(uint64_t *)(bad_imp + 0x340) = 0x3C0ULL;
    strcpy((char *)(bad_imp + 0x3C2), "ExitProcess");
    if (NT_SUCCESS(LdrResolveImportsEx((uintptr_t)bad_imp, sizeof(bad_imp), NULL, &resolved))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: OOB IAT write was not rejected\n");
        return 1;
    }

    /* Self-forwarding cycle must terminate cleanly via depth limit */
    static uint8_t cyc_img[4096];
    init_pe64_skeleton(cyc_img, 0x200, 0x100, 0, 0, 0, 0);
    IMAGE_EXPORT_DIRECTORY *cexp = (IMAGE_EXPORT_DIRECTORY *)(cyc_img + 0x200);
    cexp->Base = 1; cexp->NumberOfFunctions = 1; cexp->NumberOfNames = 1;
    cexp->AddressOfFunctions = 0x240; cexp->AddressOfNames = 0x250; cexp->AddressOfNameOrdinals = 0x260;
    *(uint32_t *)(cyc_img + 0x240) = 0x280U;
    *(uint32_t *)(cyc_img + 0x250) = 0x270U;
    *(uint16_t *)(cyc_img + 0x260) = 0U;
    strcpy((char *)(cyc_img + 0x270), "LoopFn");
    strcpy((char *)(cyc_img + 0x280), "CYCLIC.LoopFn");
    LdrRegisterModule("cyclic.dll", (uintptr_t)cyc_img, 0, 4096, TRUE, NULL);
    uintptr_t dummy_va = 0;
    if (NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)cyc_img, sizeof(cyc_img), "LoopFn", &dummy_va))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Forwarder cycle was not rejected\n");
        return 1;
    }

    /* 6. Overflowing export counts (critical on 32-bit i386 where count * 4 or count * 2 wraps uint32_t) */
    static uint8_t ovf_exp[4096];
    init_pe32_skeleton(ovf_exp, 0x200, 0x100, 0, 0, 0, 0);
    IMAGE_EXPORT_DIRECTORY *oexp = (IMAGE_EXPORT_DIRECTORY *)(ovf_exp + 0x200);
    oexp->Base                  = 1;
    oexp->NumberOfFunctions     = 0x40000001U; /* wraps to 4 bytes on 32-bit if multiplied unchecked */
    oexp->NumberOfNames         = 1;
    oexp->AddressOfFunctions    = 0x240;
    oexp->AddressOfNames        = 0x250;
    oexp->AddressOfNameOrdinals = 0x260;
    *(uint32_t *)(ovf_exp + 0x240) = 0x0500U;
    *(uint32_t *)(ovf_exp + 0x250) = 0x270U;
    *(uint16_t *)(ovf_exp + 0x260) = 0U;
    strcpy((char *)(ovf_exp + 0x270), "Boom");
    if (NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)ovf_exp, sizeof(ovf_exp), "Boom", &dummy_va)) ||
        NT_SUCCESS(LdrGetExportByOrdinalEx((uintptr_t)ovf_exp, sizeof(ovf_exp), 1, &dummy_va))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Overflowing NumberOfFunctions was not rejected\n");
        return 1;
    }
    /* Legacy unregistered wrapper must also reject */
    if (NT_SUCCESS(LdrGetExportByName((uintptr_t)ovf_exp, "Boom", &dummy_va))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Legacy LdrGetExportByName accepted unregistered buffer\n");
        return 1;
    }

    oexp->NumberOfFunctions = 1;
    oexp->NumberOfNames     = 0x40000001U; /* * sizeof(uint32_t) wraps to 4 on 32-bit */
    if (NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)ovf_exp, sizeof(ovf_exp), "Boom", &dummy_va))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Overflowing NumberOfNames (u32) was not rejected\n");
        return 1;
    }

    oexp->NumberOfNames = 0x80000001U; /* * sizeof(uint16_t) wraps to 2 on 32-bit */
    if (NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)ovf_exp, sizeof(ovf_exp), "Boom", &dummy_va))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Overflowing NumberOfNames (u16) was not rejected\n");
        return 1;
    }

    /* 7. Boundary-crossing export tables vs exact-boundary valid export table */
    oexp->NumberOfFunctions     = 2;
    oexp->NumberOfNames         = 1;
    oexp->AddressOfFunctions    = 4096U - 4U; /* 2 * 4 = 8 bytes crosses end by 4 */
    oexp->AddressOfNames        = 0x250;
    oexp->AddressOfNameOrdinals = 0x260;
    if (NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)ovf_exp, sizeof(ovf_exp), "Boom", &dummy_va)) ||
        NT_SUCCESS(LdrGetExportByOrdinalEx((uintptr_t)ovf_exp, sizeof(ovf_exp), 1, &dummy_va))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Boundary-crossing AddressOfFunctions was not rejected\n");
        return 1;
    }

    /* Valid exact-boundary export table flush with byte 4096 */
    oexp->NumberOfFunctions     = 1;
    oexp->NumberOfNames         = 1;
    oexp->AddressOfFunctions    = 4096U - 4U;
    oexp->AddressOfNames        = 4096U - 8U;
    oexp->AddressOfNameOrdinals = 4096U - 10U;
    *(uint32_t *)(ovf_exp + 4096U - 4U)  = 0x0500U;
    *(uint32_t *)(ovf_exp + 4096U - 8U)  = 0x270U;
    *(uint16_t *)(ovf_exp + 4096U - 10U) = 0U;
    if (!NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)ovf_exp, sizeof(ovf_exp), "Boom", &dummy_va)) ||
        dummy_va != (uintptr_t)ovf_exp + 0x0500U) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Valid exact-boundary export table was rejected\n");
        return 1;
    }

    /* 8. Truncated and unterminated import descriptor chains */
    static uint8_t bad_chain[4096];
    /* 8a: Truncated import directory (imp_size < sizeof(IMAGE_IMPORT_DESCRIPTOR)) */
    init_pe64_skeleton(bad_chain, 0, 0, 0x300, 10U, 0, 0);
    if (NT_SUCCESS(LdrResolveImportsEx((uintptr_t)bad_chain, sizeof(bad_chain), NULL, &resolved))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Truncated import directory (10B) was not rejected\n");
        return 1;
    }
    /* 8b: Nonzero imp_rva with imp_size == 0 */
    init_pe64_skeleton(bad_chain, 0, 0, 0x300, 0U, 0, 0);
    if (NT_SUCCESS(LdrResolveImportsEx((uintptr_t)bad_chain, sizeof(bad_chain), NULL, &resolved))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Zero-size nonzero-RVA import directory was not rejected\n");
        return 1;
    }
    /* 8c: 1 valid descriptor (20B) with no NULL terminator */
    init_pe64_skeleton(bad_chain, 0, 0, 0x300, 20U, 0, 0);
    IMAGE_IMPORT_DESCRIPTOR *uc = (IMAGE_IMPORT_DESCRIPTOR *)(bad_chain + 0x300);
    uc[0].OriginalFirstThunk = 0x340;
    uc[0].Name               = 0x380;
    uc[0].FirstThunk         = 0x360;
    strcpy((char *)(bad_chain + 0x380), "kernel32.dll");
    *(uint64_t *)(bad_chain + 0x340) = 0x3C0ULL;
    *(uint64_t *)(bad_chain + 0x348) = 0ULL;
    strcpy((char *)(bad_chain + 0x3C2), "ExitProcess");
    if (NT_SUCCESS(LdrResolveImportsEx((uintptr_t)bad_chain, sizeof(bad_chain), NULL, &resolved))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Unterminated 1-descriptor import chain (20B) was not rejected\n");
        return 1;
    }
    /* 8d: 1 valid descriptor + 10 trailing bytes (30B, partial terminator) */
    init_pe64_skeleton(bad_chain, 0, 0, 0x300, 30U, 0, 0);
    uc = (IMAGE_IMPORT_DESCRIPTOR *)(bad_chain + 0x300);
    uc[0].OriginalFirstThunk = 0x340;
    uc[0].Name               = 0x380;
    uc[0].FirstThunk         = 0x360;
    strcpy((char *)(bad_chain + 0x380), "kernel32.dll");
    *(uint64_t *)(bad_chain + 0x340) = 0x3C0ULL;
    *(uint64_t *)(bad_chain + 0x348) = 0ULL;
    strcpy((char *)(bad_chain + 0x3C2), "ExitProcess");
    if (NT_SUCCESS(LdrResolveImportsEx((uintptr_t)bad_chain, sizeof(bad_chain), NULL, &resolved))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Partial-terminator import chain (30B) was not rejected\n");
        return 1;
    }

    /* 9. Zero-RVA export slots must be rejected in both name and ordinal lookup */
    static uint8_t zexp_img[4096];
    init_pe64_skeleton(zexp_img, 0x200, 0x100, 0, 0, 0, 0);
    IMAGE_EXPORT_DIRECTORY *zexp = (IMAGE_EXPORT_DIRECTORY *)(zexp_img + 0x200);
    zexp->Base                  = 1;
    zexp->NumberOfFunctions     = 2;
    zexp->NumberOfNames         = 2;
    zexp->AddressOfFunctions    = 0x240;
    zexp->AddressOfNames        = 0x250;
    zexp->AddressOfNameOrdinals = 0x260;
    *(uint32_t *)(zexp_img + 0x240) = 0x0000U; /* Zero-RVA slot (unimplemented) */
    *(uint32_t *)(zexp_img + 0x244) = 0x0500U; /* Valid RVA slot */
    *(uint32_t *)(zexp_img + 0x250) = 0x270U;
    *(uint32_t *)(zexp_img + 0x254) = 0x280U;
    *(uint16_t *)(zexp_img + 0x260) = 0U;
    *(uint16_t *)(zexp_img + 0x262) = 1U;
    strcpy((char *)(zexp_img + 0x270), "ZeroSlot");
    strcpy((char *)(zexp_img + 0x280), "ValidSlot");
    if (NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)zexp_img, sizeof(zexp_img), "ZeroSlot", &dummy_va)) ||
        NT_SUCCESS(LdrGetExportByOrdinalEx((uintptr_t)zexp_img, sizeof(zexp_img), 1, &dummy_va))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Zero-RVA export slot was not rejected\n");
        return 1;
    }
    if (!NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)zexp_img, sizeof(zexp_img), "ValidSlot", &dummy_va)) ||
        dummy_va != (uintptr_t)zexp_img + 0x0500U ||
        !NT_SUCCESS(LdrGetExportByOrdinalEx((uintptr_t)zexp_img, sizeof(zexp_img), 2, &dummy_va)) ||
        dummy_va != (uintptr_t)zexp_img + 0x0500U) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Valid non-zero export alongside zero-RVA slot failed\n");
        return 1;
    }

    /* 10. Dependency edge cases: self-import, 2-DLL cycle, refcount/map unwind, normal chain */
    PAPEX_LDR_MODULE k32_mod = LdrFindModuleByName("kernel32.dll");
    if (!k32_mod) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: baseline kernel32.dll missing\n");
        return 1;
    }
    ULONG base_loaded  = LdrGetLoadedModuleCount();
    ULONG base_k32_ref = k32_mod->RefCount;
    PAPEX_LDR_MODULE dep_mod = NULL;

    /* 10a: Self-import must terminate at depth 1 with STATUS_DLL_INIT_FAILED and 0 leaks */
    g_SimMaxDepth = 0; g_SimCurDepth = 0;
    st = sim_on_demand_load("self.dll", &dep_mod);
    if (st != STATUS_DLL_INIT_FAILED || g_SimMaxDepth != 1 ||
        LdrFindModuleByName("self.dll") != NULL || LdrIsModuleLoading("self.dll") ||
        LdrGetLoadedModuleCount() != base_loaded || LdrGetLoadingModuleCount() != 0U ||
        g_SimActiveMaps != 0 || k32_mod->RefCount != base_k32_ref) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Self-import cycle handling failed (st=0x%08X depth=%d maps=%d)\n",
                (unsigned)st, g_SimMaxDepth, g_SimActiveMaps);
        return 1;
    }

    /* Subsequent valid load after self-import failure */
    APEX_LDR_SNAPSHOT post_self_snap;
    LdrSnapshotState(&post_self_snap);
    st = sim_on_demand_load("good.dll", &dep_mod);
    if (!NT_SUCCESS(st) || !dep_mod || LdrGetLoadedModuleCount() != base_loaded + 1U ||
        k32_mod->RefCount != base_k32_ref + 1U || g_SimActiveMaps != 1) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Post-self-import valid load failed\n");
        return 1;
    }
    LdrRollbackState(&post_self_snap, sim_evict_cb);
    if (LdrGetLoadedModuleCount() != base_loaded || k32_mod->RefCount != base_k32_ref || g_SimActiveMaps != 0) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Post-self-import cleanup failed\n");
        return 1;
    }

    /* 10b: Two-DLL cycle (cyca -> kernel32 + helper + cycb -> cyca) must unwind helper, cyca, cycb & k32 refcount */
    g_SimMaxDepth = 0; g_SimCurDepth = 0;
    st = sim_on_demand_load("cyca.dll", &dep_mod);
    if (st != STATUS_DLL_INIT_FAILED || g_SimMaxDepth != 2 ||
        LdrFindModuleByName("cyca.dll") != NULL || LdrFindModuleByName("cycb.dll") != NULL ||
        LdrFindModuleByName("helper.dll") != NULL || LdrGetLoadingModuleCount() != 0U ||
        LdrGetLoadedModuleCount() != base_loaded || g_SimActiveMaps != 0 ||
        k32_mod->RefCount != base_k32_ref) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: 2-DLL cycle unwind failed (st=0x%08X depth=%d maps=%d loaded=%u k32ref=%u)\n",
                (unsigned)st, g_SimMaxDepth, g_SimActiveMaps,
                (unsigned)LdrGetLoadedModuleCount(), (unsigned)k32_mod->RefCount);
        return 1;
    }

    /* 10c: Normal 3-level dependency chain (top -> mid -> leaf -> kernel32) after failed loads */
    APEX_LDR_SNAPSHOT chain_snap;
    LdrSnapshotState(&chain_snap);
    g_SimMaxDepth = 0; g_SimCurDepth = 0;
    st = sim_on_demand_load("top.dll", &dep_mod);
    PAPEX_LDR_MODULE mid_mod  = LdrFindModuleByName("mid.dll");
    PAPEX_LDR_MODULE leaf_mod = LdrFindModuleByName("leaf.dll");
    if (!NT_SUCCESS(st) || !dep_mod || !mid_mod || !leaf_mod || g_SimMaxDepth != 3 ||
        LdrGetLoadingModuleCount() != 0U || LdrGetLoadedModuleCount() != base_loaded + 3U ||
        k32_mod->RefCount != base_k32_ref + 1U || g_SimActiveMaps != 3) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Normal 3-level dependency chain failed\n");
        return 1;
    }
    /* Verify bound IAT targets across the chain */
    if (*(uint64_t *)(dep_mod->ImageBase + 0x400U)  != (uint64_t)(mid_mod->ImageBase + 0x0550U) ||
        *(uint64_t *)(mid_mod->ImageBase + 0x400U)  != (uint64_t)(leaf_mod->ImageBase + 0x0540U) ||
        *(uint64_t *)(leaf_mod->ImageBase + 0x400U) != (uint64_t)((uintptr_t)k32_img + 0x0600U)) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Dependency chain IAT target mismatch\n");
        return 1;
    }
    LdrRollbackState(&chain_snap, sim_evict_cb);
    if (LdrGetLoadedModuleCount() != base_loaded || k32_mod->RefCount != base_k32_ref || g_SimActiveMaps != 0) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: Chain teardown failed\n");
        return 1;
    }

    /* 11. Milestone 12: Staged LOADING -> Ring 3 DllMain -> LOADED / Rollback / Unload */
    {
        uint8_t *fake_fail = (uint8_t *)malloc(0x4000U);
        uint8_t *fake_ok   = (uint8_t *)malloc(0x4000U);
        if (!fake_fail || !fake_ok) return 1;
        uintptr_t base_fail = (uintptr_t)fake_fail;
        uintptr_t base_ok   = (uintptr_t)fake_ok;

        PAPEX_LDR_MODULE st_slot = NULL;
        NTSTATUS m12_st = LdrBeginModuleLoad("dynfail.dll", &st_slot);
        if (!NT_SUCCESS(m12_st) || !st_slot) {
            fprintf(stderr, "[HOST_LDRTEST] FAIL: M12 LdrBeginModuleLoad failed\n");
            return 1;
        }
        g_SimActiveMaps++;
        m12_st = LdrStageLoadingModule(st_slot, base_fail, base_fail + 0x1000U, 0x4000U, TRUE);
        if (!NT_SUCCESS(m12_st) || st_slot->State != APEX_LDR_STATE_LOADING ||
            LdrFindLoadingModuleByBase(base_fail) != st_slot ||
            LdrFindModuleByBase(base_fail) != NULL) {
            fprintf(stderr, "[HOST_LDRTEST] FAIL: M12 LdrStageLoadingModule state mismatch\n");
            return 1;
        }
        /* Re-entrant load while staged in LOADING must be rejected */
        PAPEX_LDR_MODULE reent_slot = NULL;
        if (LdrBeginModuleLoad("dynfail.dll", &reent_slot) != STATUS_DLL_INIT_FAILED) {
            fprintf(stderr, "[HOST_LDRTEST] FAIL: M12 re-entrant LOADING not rejected\n");
            return 1;
        }
        /* Simulated DllMain returning FALSE must abort & evict cleanly (sim_evict_cb frees fake_fail) */
        if (LdrFinalizeModuleLoad(st_slot, FALSE, sim_evict_cb) != STATUS_DLL_INIT_FAILED ||
            LdrFindLoadingModuleByBase(base_fail) != NULL ||
            LdrGetLoadingModuleCount() != 0U || g_SimActiveMaps != 0) {
            fprintf(stderr, "[HOST_LDRTEST] FAIL: M12 failed-DllMain rollback failed\n");
            return 1;
        }

        /* Successful commit: LOADING -> LOADED (RefCount=1, DllMainCalled=TRUE) + Unload 2->1->0 */
        PAPEX_LDR_MODULE ok_slot = NULL;
        if (!NT_SUCCESS(LdrBeginModuleLoad("dynok.dll", &ok_slot)) || !ok_slot) return 1;
        g_SimActiveMaps++;
        if (!NT_SUCCESS(LdrStageLoadingModule(ok_slot, base_ok, base_ok + 0x1000U, 0x4000U, TRUE))) return 1;
        if (!NT_SUCCESS(LdrFinalizeModuleLoad(ok_slot, TRUE, NULL)) ||
            ok_slot->State != APEX_LDR_STATE_LOADED || !ok_slot->DllMainCalled || ok_slot->RefCount != 1U ||
            LdrFindModuleByBase(base_ok) != ok_slot) {
            fprintf(stderr, "[HOST_LDRTEST] FAIL: M12 commit transition failed\n");
            return 1;
        }
        ok_slot->RefCount++;
        BOOLEAN unloaded = FALSE;
        if (!NT_SUCCESS(LdrUnloadModule(ok_slot, sim_evict_cb, &unloaded)) || unloaded || ok_slot->RefCount != 1U || g_SimActiveMaps != 1) {
            fprintf(stderr, "[HOST_LDRTEST] FAIL: M12 first unload refcount decrement failed\n");
            return 1;
        }
        if (!NT_SUCCESS(LdrUnloadModule(ok_slot, sim_evict_cb, &unloaded)) || !unloaded ||
            LdrFindModuleByBase(base_ok) != NULL || g_SimActiveMaps != 0) {
            fprintf(stderr, "[HOST_LDRTEST] FAIL: M12 final unload eviction failed\n");
            return 1;
        }
    }

    printf("[HOST_LDRTEST] PASS (%u-bit, API-Set, PE32/PE32+ reloc/IAT, overflow/boundary/unterminated/zero-RVA/cycles/chain verified)\n",
           (unsigned)(sizeof(uintptr_t) * 8U));
    return 0;
}
