#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define APEX_HOST_BUILD 1
#include "apex_wine_m38.h"

static uint32_t g_Checks = 0U;
static uint32_t g_Fails  = 0U;

static void check(int cond, const char *id, const char *desc) {
    g_Checks++;
    if (!cond) {
        g_Fails++;
        fprintf(stderr, "[HOST_M38TEST] FAIL %s: %s\n", id, desc);
    }
}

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

/* Build a minimal valid PE32+ image in memory with 2 exports and 1 import DLL */
static uint32_t build_synthetic_pe(uint8_t *buf, uint32_t cap, const char *import_dll) {
    memset(buf, 0, cap);
    buf[0] = 'M';
    buf[1] = 'Z';
    wr32(&buf[0x3C], 0x80U);

    /* PE header at 0x80 */
    buf[0x80] = 'P';
    buf[0x81] = 'E';
    wr16(&buf[0x84], 0x8664U); /* AMD64 */
    wr16(&buf[0x86], 1U);      /* 1 section */
    wr16(&buf[0x94], 0xF0U);   /* OptionalHeader size = 240 */

    /* Optional header at 0x98 */
    wr16(&buf[0x98], 0x020BU); /* PE32+ */
    wr32(&buf[0x98 + 108U], 16U); /* NumberOfRvaAndSizes */
    wr32(&buf[0x98 + 112U], 0x1000U); /* Export table RVA */
    wr32(&buf[0x98 + 116U], 0x80U);
    wr32(&buf[0x98 + 120U], 0x1100U); /* Import table RVA */
    wr32(&buf[0x98 + 124U], 0x40U);

    /* Section header at 0x98 + 0xF0 = 0x188 */
    memcpy(&buf[0x188], ".rdata", 6);
    wr32(&buf[0x188 + 8U], 0x400U);  /* VirtualSize */
    wr32(&buf[0x188 + 12U], 0x1000U);/* VirtualAddress */
    wr32(&buf[0x188 + 16U], 0x400U); /* SizeOfRawData */
    wr32(&buf[0x188 + 20U], 0x200U); /* PointerToRawData */

    /* Export directory at file offset 0x200 (RVA 0x1000) */
    wr32(&buf[0x200 + 24U], 2U);      /* NumberOfNames */
    wr32(&buf[0x200 + 32U], 0x1040U); /* AddressOfNames RVA */
    wr32(&buf[0x240], 0x1060U);
    wr32(&buf[0x244], 0x1080U);
    strcpy((char *)&buf[0x260], "PathFindFileNameA");
    strcpy((char *)&buf[0x280], "PathCombineA");

    /* Import directory at file offset 0x300 (RVA 0x1100) */
    wr32(&buf[0x300 + 12U], 0x1140U); /* Name RVA */
    strcpy((char *)&buf[0x340], import_dll);
    return 0x600U;
}

static void verify_pe_file(const char *path, const char *const *exports, uint32_t nexp, const char *id) {
    FILE *f = fopen(path, "rb");
    check(f != NULL, id, "open built PE32+ DLL file");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    check(sz > 256 && sz < 16 * 1024 * 1024, id, "PE32+ DLL file size in valid bounds");
    if (sz <= 256 || sz >= 16 * 1024 * 1024) {
        fclose(f);
        return;
    }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    check(buf != NULL, id, "allocate PE32+ read buffer");
    if (!buf) {
        fclose(f);
        return;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    check(rd == (size_t)sz, id, "read full PE32+ DLL file");

    APEX_M38_PE_AUDIT audit;
    BOOLEAN ok = ApexWineVerifyPeImage(buf, (uint32_t)sz, exports, nexp, &audit);
    check(ok && audit.ValidPe32Plus && !audit.HasForbiddenLinuxImport &&
          audit.MatchedExports == nexp, id, "PE32+ exports verified and zero Linux imports");
    free(buf);
}

int main(int argc, char **argv) {
    char buf[APEX_M38_MAX_PATH];
    char out[128];
    int32_t val = 0;

    ApexM38ResetStats();

    /* M38-T01: shlwapi.dll path manipulation */
    check(strcmp(ApexShlwapiPathFindFileNameA("C:\\APEX\\SYSTEM32\\shlwapi.dll"), "shlwapi.dll") == 0,
          "M38-T01", "PathFindFileNameA backslash path");
    check(strcmp(ApexShlwapiPathFindFileNameA("/apex/system32/version.dll"), "version.dll") == 0,
          "M38-T01", "PathFindFileNameA forward-slash path");
    check(strcmp(ApexShlwapiPathFindFileNameA("bare.dll"), "bare.dll") == 0,
          "M38-T01", "PathFindFileNameA bare filename");
    check(strcmp(ApexShlwapiPathFindExtensionA("C:\\dir.v1\\file.tar.gz"), ".gz") == 0,
          "M38-T01", "PathFindExtensionA nested dots");
    check(strcmp(ApexShlwapiPathFindExtensionA("C:\\dir.v1\\noext"), "") == 0,
          "M38-T01", "PathFindExtensionA ignores parent dir dot");

    strcpy(buf, "C:\\APEX\\SYSTEM32\\shlwapi.dll");
    check(ApexShlwapiPathRemoveFileSpecA(buf) && strcmp(buf, "C:\\APEX\\SYSTEM32") == 0,
          "M38-T01", "PathRemoveFileSpecA nested");
    strcpy(buf, "C:\\boot.ini");
    check(ApexShlwapiPathRemoveFileSpecA(buf) && strcmp(buf, "C:\\") == 0,
          "M38-T01", "PathRemoveFileSpecA preserves drive root");
    check(!ApexShlwapiPathRemoveFileSpecA(buf), "M38-T01", "PathRemoveFileSpecA root returns FALSE");

    check(ApexShlwapiPathCombineA(buf, "C:\\APEX\\SYSTEM32", "..\\QT5\\qwindows.dll") != NULL &&
          strcmp(buf, "C:\\APEX\\QT5\\qwindows.dll") == 0,
          "M38-T01", "PathCombineA canonicalizes parent traversal");
    check(ApexShlwapiPathCombineA(buf, "C:\\APEX", "D:\\DATA\\test.txt") != NULL &&
          strcmp(buf, "D:\\DATA\\test.txt") == 0,
          "M38-T01", "PathCombineA absolute file overrides dir");
    check(ApexShlwapiPathCanonicalizeA(buf, "C:\\a\\b\\..\\c\\.\\d\\..\\e.txt") &&
          strcmp(buf, "C:\\a\\c\\e.txt") == 0,
          "M38-T01", "PathCanonicalizeA collapses dot and dotdot");
    check(ApexShlwapiPathIsRelativeA("sub\\file.dll") == TRUE, "M38-T01", "PathIsRelativeA relative");
    check(ApexShlwapiPathIsRelativeA("C:\\file.dll") == FALSE, "M38-T01", "PathIsRelativeA drive abs");
    check(ApexShlwapiPathIsRelativeA("\\APEX\\file.dll") == FALSE, "M38-T01", "PathIsRelativeA root abs");

    /* M38-T02: shlwapi.dll wildcards and string helpers */
    check(ApexShlwapiPathMatchSpecA("SHLWAPI.DLL", "*.exe;*.dll") == TRUE,
          "M38-T02", "PathMatchSpecA case-insensitive multi-spec match");
    check(ApexShlwapiPathMatchSpecA("test1.txt", "test?.txt") == TRUE,
          "M38-T02", "PathMatchSpecA single-char wildcard");
    check(ApexShlwapiPathMatchSpecA("readme.md", "*.exe;*.dll") == FALSE,
          "M38-T02", "PathMatchSpecA mismatch");
    check(ApexShlwapiStrStrIA("Apex OS Wine-Interface", "wine-interface") != NULL,
          "M38-T02", "StrStrIA case-insensitive match");
    check(ApexShlwapiStrStrIA("Apex OS", "linux") == NULL, "M38-T02", "StrStrIA non-match");
    check(ApexShlwapiStrChrIA("ShLwApi", 'w') != NULL, "M38-T02", "StrChrIA case-insensitive");
    check(ApexShlwapiStrToIntExA("  -42", APEX_STIF_DEFAULT, &val) && val == -42,
          "M38-T02", "StrToIntExA negative decimal");
    check(ApexShlwapiStrToIntExA("0x1A2B", APEX_STIF_SUPPORT_HEX, &val) && val == 0x1A2B,
          "M38-T02", "StrToIntExA hex parsing");
    check(!ApexShlwapiStrToIntExA("notanumber", APEX_STIF_SUPPORT_HEX, &val),
          "M38-T02", "StrToIntExA rejects invalid text");

    /* M38-T03 & M38-T04: version.dll VS_VERSIONINFO parsing */
    uint8_t blob[1024];
    uint8_t copy[1024];
    uint32_t blen = ApexVersionBuildResourceBlob(
        blob, (uint32_t)sizeof(blob),
        0x00000004U, 0x00090000U,
        0x00000004U, 0x00090000U,
        0x0409U, 0x04B0U,
        "Apex OS Project", "M38 Version Info DLL", "0.4.9.0", "Apex OS"
    );
    check(blen > 100U && blen <= sizeof(blob), "M38-T03", "Build VS_VERSIONINFO blob");

    uint32_t handle = 0x1234U;
    uint32_t vsz = ApexVersionGetInfoSizeFromBuffer(blob, blen, &handle);
    check(vsz == blen && handle == 0U, "M38-T03", "GetFileVersionInfoSize resets handle and returns size");
    check(ApexVersionGetInfoFromBuffer(blob, blen, (uint32_t)sizeof(copy), copy),
          "M38-T03", "GetFileVersionInfo copies validated resource");

    const void *qptr = NULL;
    uint32_t qlen = 0U;
    check(ApexVersionQueryValueA(copy, vsz, "\\", &qptr, &qlen) &&
          qlen == sizeof(APEX_VS_FIXEDFILEINFO),
          "M38-T03", "VerQueryValueA root returns VS_FIXEDFILEINFO");
    if (qptr) {
        const APEX_VS_FIXEDFILEINFO *ffi = (const APEX_VS_FIXEDFILEINFO *)qptr;
        check(ffi->dwSignature == APEX_VS_FFI_SIGNATURE &&
              ffi->dwFileVersionMS == 0x00000004U &&
              ffi->dwFileVersionLS == 0x00090000U &&
              ffi->dwFileType == APEX_VFT_DLL,
              "M38-T03", "VS_FIXEDFILEINFO signature and version fields match");
    }

    check(ApexVersionQueryValueA(copy, vsz, "\\VarFileInfo\\Translation", &qptr, &qlen) &&
          qlen == 4U,
          "M38-T04", "VerQueryValueA Translation lookup");
    if (qptr) {
        const APEX_LANGANDCODEPAGE *lcp = (const APEX_LANGANDCODEPAGE *)qptr;
        check(lcp->wLanguage == 0x0409U && lcp->wCodePage == 0x04B0U,
              "M38-T04", "Translation LANGID=0x0409 CP=0x04B0");
    }
    check(ApexVersionQueryStringA(copy, vsz, "\\StringFileInfo\\040904B0\\CompanyName", out, sizeof(out)) &&
          strcmp(out, "Apex OS Project") == 0,
          "M38-T04", "StringFileInfo CompanyName");
    check(ApexVersionQueryStringA(copy, vsz, "\\StringFileInfo\\040904B0\\FileVersion", out, sizeof(out)) &&
          strcmp(out, "0.4.9.0") == 0,
          "M38-T04", "StringFileInfo FileVersion");
    check(ApexVersionQueryStringA(copy, vsz, "\\StringFileInfo\\040904B0\\ProductName", out, sizeof(out)) &&
          strcmp(out, "Apex OS") == 0,
          "M38-T04", "StringFileInfo ProductName");
    check(ApexVersionVerLanguageNameA(0x0409U, out, sizeof(out)) > 0U &&
          strcmp(out, "English (United States)") == 0,
          "M38-T04", "VerLanguageNameA 0x0409");
    check(ApexVersionVerLanguageNameA(0x0407U, out, sizeof(out)) > 0U &&
          strcmp(out, "German (Germany)") == 0,
          "M38-T04", "VerLanguageNameA 0x0407");

    /* M38-T05: Corrupt / truncated version block negative checks */
    check(ApexVersionGetInfoSizeFromBuffer(blob, 32U, NULL) == 0U,
          "M38-T05", "Reject truncated version blob");
    copy[40] ^= 0xFFU; /* corrupt VS_FIXEDFILEINFO signature */
    check(ApexVersionGetInfoSizeFromBuffer(copy, blen, NULL) == 0U,
          "M38-T05", "Reject bad VS_FIXEDFILEINFO signature");
    check(!ApexVersionQueryValueA(blob, blen, "\\StringFileInfo\\040904B0\\NonExistent", &qptr, &qlen),
          "M38-T05", "Reject missing StringFileInfo key");

    /* M38-T06: Dependency closure & zero Linux runtime deps */
    APEX_WINE_DLL_DESCRIPTOR d_shlwapi = {
        "shlwapi.dll", APEX_WINE_STATUS_RUNTIME_QUALIFIED, APEX_WINE_PROV_ORIGINAL,
        1U, { "kernel32.dll" }, 10U, FALSE
    };
    APEX_WINE_DLL_DESCRIPTOR d_version = {
        "version.dll", APEX_WINE_STATUS_RUNTIME_QUALIFIED, APEX_WINE_PROV_ORIGINAL,
        1U, { "kernel32.dll" }, 4U, FALSE
    };
    APEX_WINE_DLL_DESCRIPTOR d_linux = {
        "bad.dll", APEX_WINE_STATUS_BUILT, APEX_WINE_PROV_PROPOSED_UPSTREAM,
        2U, { "kernel32.dll", "libwine.so.1" }, 2U, FALSE
    };
    APEX_WINE_DLL_DESCRIPTOR d_wineserver = {
        "bad2.dll", APEX_WINE_STATUS_BUILT, APEX_WINE_PROV_PROPOSED_UPSTREAM,
        1U, { "wineserver" }, 1U, FALSE
    };
    check(ApexWineAuditDependencies(&d_shlwapi, out, sizeof(out)), "M38-T06", "shlwapi.dll clean deps");
    check(ApexWineAuditDependencies(&d_version, out, sizeof(out)), "M38-T06", "version.dll clean deps");
    check(!ApexWineAuditDependencies(&d_linux, out, sizeof(out)), "M38-T06", "reject libwine.so.1 dep");
    check(!ApexWineAuditDependencies(&d_wineserver, out, sizeof(out)), "M38-T06", "reject wineserver dep");

    /* M38-T07: PE32+ export/import table audit (synthetic + optional live DLLs) */
    uint8_t pe_good[0x600];
    uint8_t pe_bad[0x600];
    uint32_t pe_len = build_synthetic_pe(pe_good, sizeof(pe_good), "KERNEL32.dll");
    build_synthetic_pe(pe_bad, sizeof(pe_bad), "libc.so.6");
    static const char *const kSynthExp[] = { "PathFindFileNameA", "PathCombineA" };
    APEX_M38_PE_AUDIT audit;
    check(ApexWineVerifyPeImage(pe_good, pe_len, kSynthExp, 2U, &audit) &&
          audit.ValidPe32Plus && audit.MatchedExports == 2U && !audit.HasForbiddenLinuxImport,
          "M38-T07", "synthetic PE32+ exports & clean imports");
    check(!ApexWineVerifyPeImage(pe_bad, pe_len, kSynthExp, 2U, &audit) &&
          audit.HasForbiddenLinuxImport,
          "M38-T07", "synthetic PE32+ rejects libc.so.6 import");

    if (argc >= 4 && strcmp(argv[1], "--check-pe") == 0) {
        static const char *const kShlwapiExp[] = {
            "PathFindFileNameA", "PathFindExtensionA", "PathCombineA",
            "PathCanonicalizeA", "PathMatchSpecA", "StrStrIA", "StrToIntExA"
        };
        static const char *const kVersionExp[] = {
            "GetFileVersionInfoSizeA", "GetFileVersionInfoA",
            "VerQueryValueA", "VerLanguageNameA"
        };
        verify_pe_file(argv[2], kShlwapiExp, 7U, "M38-T07-PE-SHLWAPI");
        verify_pe_file(argv[3], kVersionExp, 4U, "M38-T07-PE-VERSION");
    }

    /* M38-T08: Manifest qualification state enforcement */
    APEX_WINE_DLL_DESCRIPTOR d_empty_qual = {
        "empty.dll", APEX_WINE_STATUS_RUNTIME_QUALIFIED, APEX_WINE_PROV_ORIGINAL,
        0U, { NULL }, 0U, FALSE
    };
    check(!ApexWineAuditDependencies(&d_empty_qual, out, sizeof(out)),
          "M38-T08", "reject runtime-qualified DLL with zero exports");

    /* M38-T09: Native Apex core coexistence check */
    APEX_WINE_DLL_DESCRIPTOR d_core_shadow = {
        "user32.dll", APEX_WINE_STATUS_RUNTIME_QUALIFIED, APEX_WINE_PROV_ORIGINAL,
        0U, { NULL }, 5U, FALSE
    };
    check(!ApexWineAuditDependencies(&d_core_shadow, out, sizeof(out)),
          "M38-T09", "Wine layer cannot shadow ApexNativeCore user32.dll");

    /* M38-T10: Repeated stress & zero leak accounting */
    for (uint32_t iter = 0U; iter < 256U; ++iter) {
        ApexShlwapiPathCombineA(buf, "C:\\APEX\\SYSTEM32", "shlwapi.dll");
        ApexVersionQueryStringA(blob, blen, "\\StringFileInfo\\040904B0\\ProductName", out, sizeof(out));
    }
    APEX_M38_STATS st;
    ApexM38GetStats(&st);
    check(st.ShlwapiCalls > 256U && st.VersionCalls > 256U && st.LeakedBytes == 0U,
          "M38-T10", "256-iteration stress with 0 leaked bytes");

    if (g_Fails != 0U) {
        fprintf(stderr, "[HOST_M38TEST] FAILED (%u/%u checks failed)\n", g_Fails, g_Checks);
        return 1;
    }
    printf("[HOST_M38TEST] PASS (%u/%u M38-T01..T10 checks passed, 0 leaked bytes)\n",
           g_Checks, g_Checks);
    return 0;
}
