#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>

#include "apex_types.h"
#include "apex_pe.h"
#include "apex_ldr.h"

static void wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}
static void wr64(uint8_t *p, uint64_t v) {
    wr32(p, (uint32_t)(v & 0xFFFFFFFFULL));
    wr32(p + 4, (uint32_t)((v >> 32) & 0xFFFFFFFFULL));
}
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p) {
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

/* =========================================================================
 * Test 1: Topological DllMain attach order & reverse detach order
 * ========================================================================= */
static void test_topological_dllmain_order(void) {
    LdrInitialize();

    /* Simulate recursive dependency resolution: MOD_A imports MOD_B imports MOD_C.
     * LdrBeginModuleLoad happens pre-order (A, B, C), while LdrCommitModuleLoad
     * happens post-order (C, B, A). */
    PAPEX_LDR_MODULE slot_a = NULL, slot_b = NULL, slot_c = NULL;
    assert(NT_SUCCESS(LdrBeginModuleLoad("mod_a.dll", &slot_a)));
    assert(NT_SUCCESS(LdrBeginModuleLoad("mod_b.dll", &slot_b)));
    assert(NT_SUCCESS(LdrBeginModuleLoad("mod_c.dll", &slot_c)));

    assert(NT_SUCCESS(LdrCommitModuleLoad(slot_c, 0x180000000ULL, 0x180001000ULL, 0x4000U, TRUE)));
    assert(NT_SUCCESS(LdrCommitModuleLoad(slot_b, 0x180010000ULL, 0x180011000ULL, 0x4000U, TRUE)));
    assert(NT_SUCCESS(LdrCommitModuleLoad(slot_a, 0x180020000ULL, 0x180021000ULL, 0x4000U, TRUE)));

    PAPEX_LDR_MODULE order[8];
    ULONG n = LdrGetPendingInitOrder(order, 8U);
    assert(n == 3U);
    assert(strcmp(order[0]->Name, "mod_c.dll") == 0);
    assert(strcmp(order[1]->Name, "mod_b.dll") == 0);
    assert(strcmp(order[2]->Name, "mod_a.dll") == 0);

    /* Mark DllMainCalled in topological order */
    for (ULONG i = 0U; i < n; ++i) order[i]->DllMainCalled = TRUE;
    assert(LdrGetPendingInitOrder(order, 8U) == 0U);

    /* Verify exact reverse topological detach order (A -> B -> C) */
    ULONG dn = LdrGetDetachOrder(order, 8U);
    assert(dn == 3U);
    assert(strcmp(order[0]->Name, "mod_a.dll") == 0);
    assert(strcmp(order[1]->Name, "mod_b.dll") == 0);
    assert(strcmp(order[2]->Name, "mod_c.dll") == 0);
}

/* =========================================================================
 * Test 2: Relocated PE32+ TLS Directory (dir 9) + .pdata (dir 3) lookup
 * ========================================================================= */
static void test_tls_and_pdata(void) {
    const uint32_t img_sz    = 0x6000U;
    const uint64_t pref_base = 0x0000000180000000ULL;
    uint8_t *img = (uint8_t *)calloc(1, img_sz);
    assert(img != NULL);

    /* DOS + NT64 headers */
    wr16(img + 0, IMAGE_DOS_SIGNATURE);
    wr32(img + 0x3C, 0x80U);
    uint8_t *nt = img + 0x80U;
    wr32(nt + 0, IMAGE_NT_SIGNATURE);
    wr16(nt + 4, 0x8664U);
    wr16(nt + 6, 4U);
    wr16(nt + 20, 240U);
    wr16(nt + 22, 0x2022U); /* relocatable DLL */

    uint8_t *opt = nt + 24U;
    wr16(opt + 0, 0x020BU);
    wr32(opt + 16, 0x1000U);
    wr64(opt + 24, pref_base);
    wr32(opt + 32, 0x1000U);
    wr32(opt + 36, 0x1000U);
    wr32(opt + 56, img_sz);
    wr32(opt + 60, 0x1000U);
    wr32(opt + 108, 16U);

    /* DataDirectory[3] = .pdata (3 entries = 36 bytes at RVA 0x4000) */
    wr32(opt + 112 + 3 * 8, 0x4000U);
    wr32(opt + 112 + 3 * 8 + 4, 36U);
    /* DataDirectory[5] = .reloc (at RVA 0x5000) */
    wr32(opt + 112 + 5 * 8, 0x5000U);
    wr32(opt + 112 + 5 * 8 + 4, 20U); /* 8 + 6*2 = 20 */
    /* DataDirectory[9] = TLS (40 bytes at RVA 0x2000) */
    wr32(opt + 112 + 9 * 8, 0x2000U);
    wr32(opt + 112 + 9 * 8 + 4, sizeof(IMAGE_TLS_DIRECTORY64));

    /* TLS template at RVA 0x3000 (16 bytes raw + 16 bytes zero-fill),
     * TLS index slot at RVA 0x3040, callbacks array at RVA 0x3080 (2 callbacks + NULL) */
    const uint8_t tls_tmpl[16] = {
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
        0xAA, 0xBB, 0xCC, 0xDD, 0xDE, 0xAD, 0xBE, 0xEF
    };
    memcpy(img + 0x3000U, tls_tmpl, sizeof(tls_tmpl));
    wr32(img + 0x3040U, 0xFFFFFFFFU);
    wr64(img + 0x3080U, pref_base + 0x1100U); /* callback 0 */
    wr64(img + 0x3088U, pref_base + 0x1200U); /* callback 1 */
    wr64(img + 0x3090U, 0ULL);                /* terminator */

    /* IMAGE_TLS_DIRECTORY64 at RVA 0x2000 */
    wr64(img + 0x2000U + 0,  pref_base + 0x3000U); /* StartAddressOfRawData */
    wr64(img + 0x2000U + 8,  pref_base + 0x3010U); /* EndAddressOfRawData */
    wr64(img + 0x2000U + 16, pref_base + 0x3040U); /* AddressOfIndex */
    wr64(img + 0x2000U + 24, pref_base + 0x3080U); /* AddressOfCallBacks */
    wr32(img + 0x2000U + 32, 16U);                 /* SizeOfZeroFill */
    wr32(img + 0x2000U + 36, 0U);

    /* Relocations for TLS directory (4 DIR64 entries at 0x2000..0x2018) and 2 callbacks at 0x3080..0x3088 */
    wr32(img + 0x5000U + 0, 0x2000U);
    wr32(img + 0x5000U + 4, 20U);
    wr16(img + 0x5000U + 8,  (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x000U));
    wr16(img + 0x5000U + 10, (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x008U));
    wr16(img + 0x5000U + 12, (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x010U));
    wr16(img + 0x5000U + 14, (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x018U));
    wr16(img + 0x5000U + 16, 0U);
    wr16(img + 0x5000U + 18, 0U);
    /* Second reloc block for callbacks at 0x3080, 0x3088 */
    wr32(opt + 112 + 5 * 8 + 4, 32U);
    wr32(img + 0x5014U + 0, 0x3000U);
    wr32(img + 0x5014U + 4, 12U);
    wr16(img + 0x5014U + 8,  (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x080U));
    wr16(img + 0x5014U + 10, (uint16_t)((IMAGE_REL_BASED_DIR64 << 12) | 0x088U));

    /* .pdata entries at RVA 0x4000 (sorted by BeginAddress) */
    wr32(img + 0x4000U + 0,  0x1000U); wr32(img + 0x4000U + 4,  0x1080U); wr32(img + 0x4000U + 8,  0x4100U);
    wr32(img + 0x4000U + 12, 0x1100U); wr32(img + 0x4000U + 16, 0x11C0U); wr32(img + 0x4000U + 20, 0x4120U);
    wr32(img + 0x4000U + 24, 0x1200U); wr32(img + 0x4000U + 28, 0x1300U); wr32(img + 0x4000U + 32, 0x4140U);

    /* Apply relocations to host buffer address */
    assert(NT_SUCCESS(LdrApplyRelocationsEx((uintptr_t)img, img_sz, (uintptr_t)pref_base)));

    /* Parse relocated TLS directory */
    APEX_TLS_DIR_INFO tls;
    assert(NT_SUCCESS(LdrParseTlsDirectory64((uintptr_t)img, img_sz, &tls)));
    assert(tls.HasTls);
    assert(tls.RawDataSize == 16U);
    assert(tls.ZeroFillSize == 16U);
    assert(tls.CallbackCount == 2U);
    assert(rd64((const uint8_t *)(uintptr_t)tls.CallbacksVa) == (uint64_t)(uintptr_t)img + 0x1100U);
    assert(rd64((const uint8_t *)(uintptr_t)(tls.CallbacksVa + 8ULL)) == (uint64_t)(uintptr_t)img + 0x1200U);

    /* Initialize independent per-thread TLS blocks for Thread 0 and Thread 1 */
    uint8_t t0_tls[32], t1_tls[32];
    memset(t0_tls, 0xCC, sizeof(t0_tls));
    memset(t1_tls, 0xDD, sizeof(t1_tls));
    assert(NT_SUCCESS(LdrInitThreadTlsBlock64(&tls, 7U, t0_tls, sizeof(t0_tls))));
    assert(NT_SUCCESS(LdrInitThreadTlsBlock64(&tls, 7U, t1_tls, sizeof(t1_tls))));
    assert(rd32(img + 0x3040U) == 7U);
    assert(memcmp(t0_tls, tls_tmpl, 16) == 0);
    assert(memcmp(t1_tls, tls_tmpl, 16) == 0);
    for (int i = 16; i < 32; ++i) {
        assert(t0_tls[i] == 0U && t1_tls[i] == 0U);
    }
    /* Mutating thread 0 TLS must not affect thread 1 TLS */
    t0_tls[0] = 0x99U;
    assert(t1_tls[0] == 0x11U);

    /* Buffer-too-small check */
    assert(!NT_SUCCESS(LdrInitThreadTlsBlock64(&tls, 7U, t0_tls, 16U)));

    /* Parse & binary-search .pdata */
    uintptr_t pdata_va = 0;
    ULONG pdata_cnt = 0;
    assert(NT_SUCCESS(LdrParseExceptionDirectory64((uintptr_t)img, img_sz, &pdata_va, &pdata_cnt)));
    assert(pdata_cnt == 3U);

    const IMAGE_RUNTIME_FUNCTION_ENTRY *rf = NULL;
    rf = LdrLookupRuntimeFunction64((uintptr_t)img, img_sz, (uint64_t)(uintptr_t)img + 0x1000U);
    assert(rf && rf->BeginAddress == 0x1000U && rf->UnwindData == 0x4100U);
    rf = LdrLookupRuntimeFunction64((uintptr_t)img, img_sz, (uint64_t)(uintptr_t)img + 0x11BFU);
    assert(rf && rf->BeginAddress == 0x1100U && rf->UnwindData == 0x4120U);
    rf = LdrLookupRuntimeFunction64((uintptr_t)img, img_sz, (uint64_t)(uintptr_t)img + 0x1250U);
    assert(rf && rf->BeginAddress == 0x1200U && rf->UnwindData == 0x4140U);
    /* Boundary misses */
    assert(LdrLookupRuntimeFunction64((uintptr_t)img, img_sz, (uint64_t)(uintptr_t)img + 0x1080U) == NULL);
    assert(LdrLookupRuntimeFunction64((uintptr_t)img, img_sz, (uint64_t)(uintptr_t)img + 0x1300U) == NULL);
    assert(LdrLookupRuntimeFunction64((uintptr_t)img, img_sz, (uint64_t)(uintptr_t)img + 0x0500U) == NULL);

    /* Negative check: corrupted out-of-bounds TLS StartAddressOfRawData rejected */
    wr64(img + 0x2000U + 0, (uint64_t)(uintptr_t)img + img_sz + 0x1000ULL);
    assert(!NT_SUCCESS(LdrParseTlsDirectory64((uintptr_t)img, img_sz, &tls)));

    free(img);
}

int main(void) {
    test_topological_dllmain_order();
    test_tls_and_pdata();
    printf("[HOST M47 LDR TEST] PASS (topological DllMain attach/reverse detach, relocated TLS dir 9 + per-thread init, .pdata dir 3 lookup)\n");
    return 0;
}
