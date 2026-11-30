#include "apex_test.h"
#include "apex_cmlib.h"
#include "apex_tjflib.h"

#ifdef APEX_HOST_BUILD
#include <stdio.h>
static void test_puts(PCSTR s) { fputs(s ? s : "", stdout); }
static void test_print_dec(ULONG v) { printf("%u", (unsigned)v); }
static void test_print_hex(ULONG v) { printf("0x%08X", (unsigned)v); }
#else
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
static void test_puts(PCSTR s) { HalDisplayString(s); }
static void test_print_dec(ULONG v) { HalPrintDec(v); }
static void test_print_hex(ULONG v) { HalPrintHex(v); }
#endif

void ApexTestBegin(APEX_TEST_CONTEXT *ctx, PCSTR suite_name) {
    if (!ctx) return;
    ctx->SuiteName = suite_name ? suite_name : "default";
    ctx->Passed    = 0;
    ctx->Failed    = 0;
    ctx->Skipped   = 0;
}

void ApexTestRecord(APEX_TEST_CONTEXT *ctx, BOOLEAN cond, PCSTR file, ULONG line, PCSTR msg) {
    if (!ctx) return;
    if (cond) {
        ctx->Passed++;
    } else {
        ctx->Failed++;
        test_puts("  [FAIL] ");
        test_puts(file);
        test_puts(":");
        test_print_dec(line);
        test_puts(" - ");
        test_puts(msg ? msg : "assertion failed");
        test_puts("\n");
    }
}

void ApexTestRecordHex(APEX_TEST_CONTEXT *ctx, ULONG actual, ULONG expected,
                       PCSTR file, ULONG line, PCSTR msg) {
    if (!ctx) return;
    if (actual == expected) {
        ctx->Passed++;
    } else {
        ctx->Failed++;
        test_puts("  [FAIL] ");
        test_puts(file);
        test_puts(":");
        test_print_dec(line);
        test_puts(" - ");
        test_puts(msg ? msg : "hex mismatch");
        test_puts(" (got=");
        test_print_hex(actual);
        test_puts(", expected=");
        test_print_hex(expected);
        test_puts(")\n");
    }
}

BOOLEAN ApexTestSkipCheck(APEX_TEST_CONTEXT *ctx, BOOLEAN cond, PCSTR msg) {
    if (cond) return FALSE;
    if (ctx) ctx->Skipped++;
    test_puts("  [SKIP] ");
    test_puts(msg ? msg : "precondition unmet");
    test_puts("\n");
    return TRUE;
}

ULONG ApexTestEnd(const APEX_TEST_CONTEXT *ctx) {
    if (!ctx) return 1U;
    test_puts("[APEX_TEST] ");
    test_puts(ctx->SuiteName);
    test_puts(": ");
    test_print_dec(ctx->Passed);
    test_puts(" passed, ");
    test_print_dec(ctx->Failed);
    test_puts(" failed, ");
    test_print_dec(ctx->Skipped);
    test_puts(" skipped\n");
    return ctx->Failed;
}

/* Shared RTL/Library tests compiled identically in Host and Kernel modes */
ULONG ApexRunSharedUnitTests(void) {
    APEX_TEST_CONTEXT ctx;
    ApexTestBegin(&ctx, "shared_rtl_cmlib_tjflib_seh");

    APEX_OK_IRQL(&ctx, PASSIVE_LEVEL);

    /* 1. SEH ProbeForRead / ProbeForWrite assertions */
    APEX_TEST_SEH_START()
        ProbeForRead((const void *)(uintptr_t)KERNEL_VA_BASE, 16U, 1U);
    APEX_TEST_SEH_END(&ctx, STATUS_ACCESS_VIOLATION, "ProbeForRead rejects kernel VA");

    APEX_TEST_SEH_START()
        ProbeForRead((const void *)(uintptr_t)0x00400001U, 4U, 4U);
    APEX_TEST_SEH_END(&ctx, STATUS_DATATYPE_MISALIGNMENT, "ProbeForRead rejects unaligned VA");

    APEX_TEST_SEH_START()
        ExRaiseStatus(STATUS_PRIVILEGE_NOT_HELD);
    APEX_TEST_SEH_END(&ctx, STATUS_PRIVILEGE_NOT_HELD, "ExRaiseStatus dispatches exact status");

    /* 2. Shared apex_cmlib roundtrip & corruption detection */
    static CMLIB_BUILDER b;
    static uint8_t hive_buf[4096];
    static const char kMiniInf[] =
        "[\\Registry\\Machine\\System\\Test]\n"
        "Version = DWORD:42\n"
        "Label = SZ:\"Apex13D\"\n";
    SIZE_T inf_len = sizeof(kMiniInf) - 1U;
    NTSTATUS st = CmlibParseInfManifest(&b, kMiniInf, inf_len);
    APEX_OK_EQ_HEX(&ctx, (ULONG)st, (ULONG)STATUS_SUCCESS, "CmlibParseInfManifest succeeds");

    SIZE_T hive_sz = 0;
    st = CmlibBuilderFinalize(&b, hive_buf, sizeof(hive_buf), &hive_sz);
    APEX_OK_EQ_HEX(&ctx, (ULONG)st, (ULONG)STATUS_SUCCESS, "CmlibBuilderFinalize succeeds");
    APEX_OK_EQ_HEX(&ctx, (ULONG)CmlibValidateHive(hive_buf, hive_sz), (ULONG)STATUS_SUCCESS,
                   "CmlibValidateHive accepts fresh hive");

    ULONG out_type = 0, out_len = 4U;
    uint32_t out_dw = 0;
    st = CmlibQueryValue(hive_buf, hive_sz, "\\Registry\\Machine\\System\\Test", "Version",
                         &out_type, &out_dw, &out_len);
    APEX_OK_EQ_HEX(&ctx, (ULONG)st, (ULONG)STATUS_SUCCESS, "CmlibQueryValue finds DWORD");
    APEX_OK_EQ_HEX(&ctx, out_dw, 42U, "CmlibQueryValue returns 42");

    /* Flip one payload byte and verify checksum rejection */
    hive_buf[hive_sz - 1U] ^= 0xFFU;
    APEX_OK_EQ_HEX(&ctx, (ULONG)CmlibValidateHive(hive_buf, hive_sz),
                   (ULONG)STATUS_IMAGE_CHECKSUM_MISMATCH, "CmlibValidateHive rejects corrupted hive");

    /* 3. Shared apex_tjflib USA & ARIES WAL assertions */
    static uint8_t mft_rec[TJF_MFT_RECORD_SIZE];
    TjflibInitMftRecord(mft_rec, 1U, 1U, 7ULL);
    mft_rec[510] = 0x11; mft_rec[511] = 0x22;
    mft_rec[1022] = 0x33; mft_rec[1023] = 0x44;
    APEX_OK(&ctx, TjflibApplyUsaFixup(mft_rec, 0x55AAU), "TjflibApplyUsaFixup succeeds");
    APEX_OK(&ctx, TjflibVerifyAndRestoreUsa(mft_rec), "TjflibVerifyAndRestoreUsa succeeds");
    APEX_OK_EQ_HEX(&ctx, mft_rec[1023], 0x44U, "Tjflib restored sector 1 tail byte");

    return ApexTestEnd(&ctx);
}

#ifndef APEX_HOST_BUILD
void ApexRunKernelTestSuite(void) {
    (void)ApexRunSharedUnitTests();

    APEX_TEST_CONTEXT ctx;
    ApexTestBegin(&ctx, "kernel_guarded_pool");

    uint8_t *guarded = (uint8_t *)MmAllocateGuarded(64U);
    if (!APEX_SKIP(&ctx, guarded != NULL, "MmAllocateGuarded unavailable")) {
        for (ULONG i = 0; i < 64U; ++i) guarded[i] = (uint8_t)(i ^ 0xA5U);
        APEX_OK_EQ_HEX(&ctx, guarded[0], 0xA5U, "Guarded buffer write/read start");
        APEX_OK_EQ_HEX(&ctx, guarded[63], (ULONG)(63U ^ 0xA5U), "Guarded buffer write/read end");
        /* Verify right-alignment directly against page boundary */
        uintptr_t end_addr = (uintptr_t)guarded + 64U;
        APEX_OK_EQ_HEX(&ctx, (ULONG)(end_addr & (PAGE_SIZE - 1U)), 0U,
                       "Guarded buffer right-aligned to trailing guard page");
        MmFreeGuarded(guarded);
    }

    (void)ApexTestEnd(&ctx);
}
#endif
