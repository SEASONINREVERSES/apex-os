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

static int assert_export_in_bounds(uintptr_t base, SIZE_T sz, NTSTATUS st, uintptr_t va, const char *ctx) {
    if (NT_SUCCESS(st)) {
        if (va <= base || va >= base + sz) {
            fprintf(stderr, "[HOST_LDRFUZZ] FAIL (%s): export VA 0x%llx out of [0x%llx, 0x%llx)\n",
                    ctx, (unsigned long long)va, (unsigned long long)base, (unsigned long long)(base + sz));
            return 0;
        }
    }
    return 1;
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

    /* 2. Targeted structural boundary invariants with exact expected outcomes */
    for (SIZE_T tsz = 0; tsz < sizeof(IMAGE_DOS_HEADER); ++tsz) {
        uintptr_t va = 0;
        ULONG cnt = 0;
        memcpy(work, g_seed_pe64, sizeof(work));
        if (NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)work, tsz, (uintptr_t)0x10000000U)) ||
            NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)work, tsz, "FuzzTargetFn", &va)) ||
            NT_SUCCESS(LdrGetExportByOrdinalEx((uintptr_t)work, tsz, 1U, &va)) ||
            NT_SUCCESS(LdrResolveImportsEx((uintptr_t)work, tsz, NULL, &cnt))) {
            fprintf(stderr, "[HOST_LDRFUZZ] FAIL: truncated size %u was accepted\n", (unsigned)tsz);
            return 1;
        }
    }

    /* Bad reloc SizeOfBlock (0, odd, oversized) must always return STATUS_INVALID_PARAMETER */
    static const uint32_t bad_rel_sizes[] = { 0U, 9U, 64U };
    for (size_t b = 0; b < sizeof(bad_rel_sizes) / sizeof(bad_rel_sizes[0]); ++b) {
        memcpy(work, g_seed_pe64, sizeof(work));
        ((IMAGE_BASE_RELOCATION *)(work + 0x400))->SizeOfBlock = bad_rel_sizes[b];
        if (LdrApplyRelocationsEx((uintptr_t)work, sizeof(work), (uintptr_t)0x10000000U) != STATUS_INVALID_PARAMETER) {
            fprintf(stderr, "[HOST_LDRFUZZ] FAIL: bad reloc SizeOfBlock=%u not rejected\n",
                    (unsigned)bad_rel_sizes[b]);
            return 1;
        }
    }

    /* Zero-RVA export slot must return STATUS_UNSUCCESSFUL in both name & ordinal lookup */
    memcpy(work, g_seed_dll, sizeof(work));
    *(uint32_t *)(work + 0x240) = 0U;
    uintptr_t zva = 0;
    if (LdrGetExportByNameEx((uintptr_t)work, sizeof(work), "FuzzTargetFn", &zva) != STATUS_UNSUCCESSFUL ||
        LdrGetExportByOrdinalEx((uintptr_t)work, sizeof(work), 1U, &zva) != STATUS_UNSUCCESSFUL) {
        fprintf(stderr, "[HOST_LDRFUZZ] FAIL: zero-RVA export slot not rejected\n");
        return 1;
    }

    /* 3. Deterministic reproducible malformed-PE corpus fuzzer (5,000 iterations) with per-op invariants */
    const uint32_t N = 5000U;
    uint32_t checked_ops = 0U;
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

        int valid_dos_pre = (sz >= sizeof(IMAGE_DOS_HEADER) && *(const uint16_t *)work == IMAGE_DOS_SIGNATURE);
        uintptr_t va_name = 0, va_ord = 0;
        ULONG cnt = 0;
        NTSTATUS s1 = LdrApplyRelocationsEx((uintptr_t)work, sz, (uintptr_t)0x10000000U);
        NTSTATUS s2 = LdrGetExportByNameEx((uintptr_t)work, sz, "FuzzTargetFn", &va_name);
        NTSTATUS s3 = LdrGetExportByOrdinalEx((uintptr_t)work, sz, (uint16_t)(rng_next() & 0xFFFFU), &va_ord);
        NTSTATUS s4 = LdrResolveImportsEx((uintptr_t)work, sz, NULL, &cnt);

        if (!valid_dos_pre) {
            if (NT_SUCCESS(s1) || NT_SUCCESS(s2) || NT_SUCCESS(s3) || NT_SUCCESS(s4)) {
                fprintf(stderr, "[HOST_LDRFUZZ] FAIL: invalid DOS header/size accepted (sz=%u)\n", (unsigned)sz);
                return 1;
            }
        }
        if (!assert_export_in_bounds((uintptr_t)work, sz, s2, va_name, "export_name") ||
            !assert_export_in_bounds((uintptr_t)work, sz, s3, va_ord, "export_ord")) {
            return 1;
        }
        if (NT_SUCCESS(s4) && cnt > 0U) {
            /* Bound IAT slot must match a registered DLL export (seed.dll or ondemand.dll) */
            uintptr_t exp_seed = (uintptr_t)g_seed_dll + 0x500U;
            uintptr_t exp_ond  = (uintptr_t)g_ondemand_dll + 0x500U;
            int found_match = 0;
            if (sz >= 0x368U) {
                uint64_t v64 = 0; uint32_t v32 = 0;
                memcpy(&v64, work + 0x360, sizeof(v64));
                memcpy(&v32, work + 0x360, sizeof(v32));
                if (v64 == (uint64_t)exp_seed || v64 == (uint64_t)exp_ond ||
                    v32 == (uint32_t)exp_seed || v32 == (uint32_t)exp_ond) {
                    found_match = 1;
                }
            }
            if (!found_match && sz >= 0x300U + sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
                const IMAGE_IMPORT_DESCRIPTOR *d = (const IMAGE_IMPORT_DESCRIPTOR *)(work + 0x300U);
                if (d->FirstThunk <= sz - 4U) {
                    uint32_t ft32 = 0; memcpy(&ft32, work + d->FirstThunk, sizeof(ft32));
                    if (ft32 == (uint32_t)exp_seed || ft32 == (uint32_t)exp_ond) found_match = 1;
                }
                if (d->FirstThunk <= sz - 8U) {
                    uint64_t ft64 = 0; memcpy(&ft64, work + d->FirstThunk, sizeof(ft64));
                    if (ft64 == (uint64_t)exp_seed || ft64 == (uint64_t)exp_ond) found_match = 1;
                }
            }
            if (!found_match) {
                fprintf(stderr, "[HOST_LDRFUZZ] FAIL: import resolution reported cnt=%u without valid target\n",
                        (unsigned)cnt);
                return 1;
            }
        }
        checked_ops += 4U;
    }

    printf("[HOST_LDRFUZZ] PASS (%u-bit, per-op invariants & boundary assertions verified across %u ops)\n",
           (unsigned)(sizeof(uintptr_t) * 8U), (unsigned)checked_ops);
    return 0;
}
