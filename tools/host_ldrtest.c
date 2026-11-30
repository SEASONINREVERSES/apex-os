#include <stdio.h>
#include <stdint.h>
#include <string.h>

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
    *(uint16_t *)opt = 0x020B;
    *(uint32_t *)(opt + 56)  = 4096;
    *(uint32_t *)(opt + 108) = 16;

    IMAGE_DATA_DIRECTORY *dirs = (IMAGE_DATA_DIRECTORY *)(opt + 112);
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress    = exp_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].Size              = exp_sz;
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress    = imp_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].Size              = imp_sz;
    dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = rel_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size           = rel_sz;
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
    IMAGE_BASE_RELOCATION *rel = (IMAGE_BASE_RELOCATION *)(app_img + 0x400);
    rel->VirtualAddress = 0x500;
    rel->SizeOfBlock    = 12;
    *(uint16_t *)(app_img + 0x408) = (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x000);
    *(uint16_t *)(app_img + 0x40A) = 0; /* padding */
    *(uint64_t *)(app_img + 0x500) = 0x140000123ULL;

    NTSTATUS st = LdrApplyRelocations((uintptr_t)app_img, (uintptr_t)0x140000000ULL);
    if (!NT_SUCCESS(st) || *(uint64_t *)(app_img + 0x500) != (uint64_t)((uintptr_t)app_img + 0x123U)) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: DIR64 relocation mismatch\n");
        return 1;
    }

    ULONG resolved = 0;
    st = LdrResolveImports((uintptr_t)app_img, NULL, &resolved);
    if (!NT_SUCCESS(st) || resolved != 2U) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: LdrResolveImports failed (st=0x%08X, resolved=%u)\n",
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

    /* 5. Malformed nested-PE negative tests (OOB reloc, OOB IAT, forwarder cycle) */
    static uint8_t bad_rel[4096];
    init_pe64_skeleton(bad_rel, 0, 0, 0, 0, 0x400, 12);
    IMAGE_BASE_RELOCATION *brel = (IMAGE_BASE_RELOCATION *)(bad_rel + 0x400);
    brel->VirtualAddress = 0x2000;
    brel->SizeOfBlock    = 12;
    *(uint16_t *)(bad_rel + 0x408) = (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x000);
    if (NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)bad_rel, sizeof(bad_rel), 0x140000000ULL))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: OOB relocation target was not rejected\n");
        return 1;
    }

    static uint8_t bad_imp[4096];
    init_pe64_skeleton(bad_imp, 0, 0, 0x300, 0x40, 0, 0);
    IMAGE_IMPORT_DESCRIPTOR *bimp = (IMAGE_IMPORT_DESCRIPTOR *)(bad_imp + 0x300);
    bimp[0].OriginalFirstThunk = 0x340;
    bimp[0].Name               = 0x380;
    bimp[0].FirstThunk         = 0x2000;
    strcpy((char *)(bad_imp + 0x380), "kernel32.dll");
    *(uint64_t *)(bad_imp + 0x340) = 0x3C0ULL;
    strcpy((char *)(bad_imp + 0x3C2), "ExitProcess");
    if (NT_SUCCESS(LdrResolveImportsEx((uintptr_t)bad_imp, sizeof(bad_imp), NULL, &resolved))) {
        fprintf(stderr, "[HOST_LDRTEST] FAIL: OOB IAT write was not rejected\n");
        return 1;
    }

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

    printf("[HOST_LDRTEST] PASS (API-Set, DIR64 reloc, Forwarder, IAT bind=%u, OOB/cycle nested-PE rejected)\n",
           (unsigned)resolved);
    return 0;
}
