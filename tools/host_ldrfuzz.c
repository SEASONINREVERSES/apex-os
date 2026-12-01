#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "apex_ldr.h"

static uint64_t g_rng = 0xA9E505F00218ULL;

static uint64_t rng_next(void) {
    uint64_t x = g_rng;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    g_rng = x;
    return x * 2685821657736338717ULL;
}

static uint8_t g_seed_dll[4096];
static uint8_t g_seed_pe64[4096];
static uint8_t g_seed_pe32[4096];
static uint8_t g_ondemand_dll[4096];
static ULONG   g_ondemand_calls = 0;

static void build_seed_dll(uint8_t *buf) {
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
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress = 0x200;
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].Size           = 0x100;
    IMAGE_EXPORT_DIRECTORY *exp = (IMAGE_EXPORT_DIRECTORY *)(buf + 0x200);
    exp->Base = 1; exp->NumberOfFunctions = 1; exp->NumberOfNames = 1;
    exp->AddressOfFunctions = 0x240; exp->AddressOfNames = 0x250; exp->AddressOfNameOrdinals = 0x260;
    *(uint32_t *)(buf + 0x240) = 0x0500U;
    *(uint32_t *)(buf + 0x250) = 0x270U;
    *(uint16_t *)(buf + 0x260) = 0U;
    strcpy((char *)(buf + 0x270), "FuzzTargetFn");
}

static void build_seed_app(uint8_t *buf, int is64) {
    memset(buf, 0, 4096);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)buf;
    dos->e_magic  = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x40;
    uint8_t *nt = buf + 0x40;
    *(uint32_t *)nt = IMAGE_NT_SIGNATURE;
    IMAGE_FILE_HEADER *fh = (IMAGE_FILE_HEADER *)(nt + 4);
    fh->SizeOfOptionalHeader = is64 ? 0xF0 : 0xE0;
    uint8_t *opt = nt + 4 + sizeof(IMAGE_FILE_HEADER);
    *(uint16_t *)opt = is64 ? 0x020B : 0x010B;
    *(uint32_t *)(opt + 56) = 4096;
    *(uint32_t *)(opt + (is64 ? 108 : 92)) = 16;
    IMAGE_DATA_DIRECTORY *dirs = (IMAGE_DATA_DIRECTORY *)(opt + (is64 ? 112 : 96));
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress    = 0x300;
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].Size              = 40;
    dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = 0x400;
    dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size           = 12;

    IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR *)(buf + 0x300);
    imp[0].OriginalFirstThunk = 0x340;
    imp[0].Name               = 0x380;
    imp[0].FirstThunk         = 0x360;
    strcpy((char *)(buf + 0x380), "ondemand.dll");
    if (is64) {
        *(uint64_t *)(buf + 0x340) = 0x3C0ULL;
        *(uint64_t *)(buf + 0x348) = 0ULL;
    } else {
        *(uint32_t *)(buf + 0x340) = 0x3C0U;
        *(uint32_t *)(buf + 0x344) = 0U;
    }
    strcpy((char *)(buf + 0x3C2), "FuzzTargetFn");

    IMAGE_BASE_RELOCATION *rel = (IMAGE_BASE_RELOCATION *)(buf + 0x400);
    rel->VirtualAddress = 0x500;
    rel->SizeOfBlock    = 12;
    *(uint16_t *)(buf + 0x408) = (uint16_t)(((is64 ? IMAGE_REL_BASED_DIR64 : IMAGE_REL_BASED_HIGHLOW) << 12) | 0x000);
    if (is64) *(uint64_t *)(buf + 0x500) = 0x10000123ULL;
    else      *(uint32_t *)(buf + 0x500) = 0x00400123U;
}

static NTSTATUS on_demand_cb(PCSTR dll_name, PAPEX_LDR_MODULE *out_mod) {
    if (!dll_name || !out_mod) return STATUS_INVALID_PARAMETER;
    if (strcmp(dll_name, "ondemand.dll") == 0) {
        g_ondemand_calls++;
        return LdrRegisterModule("ondemand.dll", (uintptr_t)g_ondemand_dll, 0, sizeof(g_ondemand_dll), TRUE, out_mod);
    }
    return STATUS_UNSUCCESSFUL;
}

int main(void) {
    LdrInitialize();
    build_seed_dll(g_seed_dll);
    build_seed_dll(g_ondemand_dll);
    build_seed_app(g_seed_pe64, 1);
    build_seed_app(g_seed_pe32, 0);
    LdrRegisterModule("seed.dll", (uintptr_t)g_seed_dll, 0, sizeof(g_seed_dll), TRUE, NULL);

    /* 1. Forced-rebase + on-demand DLL resolution check (PE32+ and PE32) */
    static uint8_t work[4096];
    memcpy(work, g_seed_pe64, sizeof(work));
    if (!NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)work, sizeof(work), (uintptr_t)0x10000000U)) ||
        *(uint64_t *)(work + 0x500) != (uint64_t)((uintptr_t)work + 0x123U)) {
        fprintf(stderr, "[HOST_LDRFUZZ] FAIL: PE32+ forced rebase failed\n");
        return 1;
    }
    ULONG resolved = 0;
    if (!NT_SUCCESS(LdrResolveImportsEx((uintptr_t)work, sizeof(work), on_demand_cb, &resolved)) ||
        resolved != 1U || g_ondemand_calls != 1U ||
        *(uint64_t *)(work + 0x360) != (uint64_t)((uintptr_t)g_ondemand_dll + 0x500U)) {
        fprintf(stderr, "[HOST_LDRFUZZ] FAIL: PE32+ on-demand import resolution failed\n");
        return 1;
    }

    memcpy(work, g_seed_pe32, sizeof(work));
    if (!NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)work, sizeof(work), (uintptr_t)0x00400000U)) ||
        *(uint32_t *)(work + 0x500) != (uint32_t)((uintptr_t)work + 0x123U)) {
        fprintf(stderr, "[HOST_LDRFUZZ] FAIL: PE32 forced rebase failed\n");
        return 1;
    }
    resolved = 0;
    if (!NT_SUCCESS(LdrResolveImportsEx((uintptr_t)work, sizeof(work), on_demand_cb, &resolved)) ||
        resolved != 1U ||
        *(uint32_t *)(work + 0x360) != (uint32_t)((uintptr_t)g_ondemand_dll + 0x500U)) {
        fprintf(stderr, "[HOST_LDRFUZZ] FAIL: PE32 on-demand import resolution failed\n");
        return 1;
    }

    /* 2. Deterministic reproducible malformed-PE corpus fuzzer (5,000 iterations) */
    const uint32_t N = 5000U;
    uint32_t rejected = 0U;
    for (uint32_t i = 0; i < N; ++i) {
        uint64_t mode = rng_next() % 4ULL;
        SIZE_T sz = (SIZE_T)(rng_next() % 4097ULL);
        if (mode == 0) {
            memcpy(work, g_seed_pe64, sizeof(work));
        } else if (mode == 1) {
            memcpy(work, g_seed_pe32, sizeof(work));
        } else if (mode == 2) {
            memcpy(work, g_seed_dll, sizeof(work));
        } else {
            for (SIZE_T k = 0; k < sz; ++k) work[k] = (uint8_t)(rng_next() & 0xFFU);
        }

        uint32_t flips = 1U + (uint32_t)(rng_next() % 16U);
        for (uint32_t f = 0; f < flips && sz > 0; ++f) {
            SIZE_T pos = (SIZE_T)(rng_next() % sz);
            if ((rng_next() & 3ULL) == 0 && pos + 4U <= sz) {
                static const uint32_t interesting[] = {
                    0U, 1U, 0xFFFFFFFFU, 0x80000001U, 0x40000001U, 0x7FFFFFFFU, 4095U, 4096U, 0x10000U
                };
                uint32_t val = interesting[rng_next() % (sizeof(interesting) / sizeof(interesting[0]))];
                memcpy(work + pos, &val, sizeof(val));
            } else {
                work[pos] ^= (uint8_t)(1U << (rng_next() & 7U));
            }
        }

        uintptr_t va = 0;
        ULONG cnt = 0;
        NTSTATUS s1 = LdrApplyRelocationsEx((uintptr_t)work, sz, (uintptr_t)0x10000000U);
        NTSTATUS s2 = LdrGetExportByNameEx((uintptr_t)work, sz, "FuzzTargetFn", &va);
        NTSTATUS s3 = LdrGetExportByOrdinalEx((uintptr_t)work, sz, (uint16_t)(rng_next() & 0xFFFFU), &va);
        NTSTATUS s4 = LdrResolveImportsEx((uintptr_t)work, sz, NULL, &cnt);
        if (!NT_SUCCESS(s1) || !NT_SUCCESS(s2) || !NT_SUCCESS(s3) || !NT_SUCCESS(s4)) {
            rejected++;
        }
    }

    if (rejected == 0U) {
        fprintf(stderr, "[HOST_LDRFUZZ] FAIL: fuzzer rejected 0 malformed images\n");
        return 1;
    }

    printf("[HOST_LDRFUZZ] PASS (%u-bit, forced-rebase/on-demand OK, %u/%u corpus mutations survived safely)\n",
           (unsigned)(sizeof(uintptr_t) * 8U), (unsigned)rejected, (unsigned)N);
    return 0;
}
