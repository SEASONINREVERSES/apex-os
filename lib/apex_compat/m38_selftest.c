#include "apex_wine_m38.h"
#include "apex_hal.h"

/* Keep large test buffers static so kernel stack frame stays well under 4 KiB */
static uint8_t g_M38VerBlob[1024];
static uint8_t g_M38VerCopy[1024];

static BOOLEAN m38_eq(const char *a, const char *b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        if (*a != *b) return FALSE;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

BOOLEAN M38RunKernelSelfTest(void) {
    BOOLEAN shlwapi_ok  = TRUE;
    BOOLEAN version_ok  = TRUE;
    BOOLEAN pe_abi_ok   = TRUE;
    BOOLEAN deps_ok     = TRUE;
    BOOLEAN manifest_ok = TRUE;
    BOOLEAN native_ok   = TRUE;
    char path_buf[APEX_M38_MAX_PATH];
    char str_buf[96];
    int32_t parsed = 0;

    HalDisplayString("[M38] Running Wine DLL integration & qualification self-test...\n");
    ApexM38ResetStats();

    /* 1. shlwapi.dll functional assertions */
    if (!m38_eq(ApexShlwapiPathFindFileNameA("C:\\APEX\\SYSTEM32\\shlwapi.dll"), "shlwapi.dll")) {
        shlwapi_ok = FALSE;
    }
    if (!m38_eq(ApexShlwapiPathFindExtensionA("C:\\dir.v1\\version.dll"), ".dll")) {
        shlwapi_ok = FALSE;
    }
    if (!m38_eq(ApexShlwapiPathFindExtensionA("C:\\dir.v1\\noext"), "")) {
        shlwapi_ok = FALSE;
    }
    if (!ApexShlwapiPathCombineA(path_buf, "C:\\APEX\\SYSTEM32\\", "..\\QT5\\qwindows.dll") ||
        !m38_eq(path_buf, "C:\\APEX\\QT5\\qwindows.dll")) {
        shlwapi_ok = FALSE;
    }
    if (!ApexShlwapiPathRemoveFileSpecA(path_buf) || !m38_eq(path_buf, "C:\\APEX\\QT5")) {
        shlwapi_ok = FALSE;
    }
    if (!ApexShlwapiPathMatchSpecA("VERSION.DLL", "*.exe;*.dll") ||
        ApexShlwapiPathMatchSpecA("README.TXT", "*.exe;*.dll")) {
        shlwapi_ok = FALSE;
    }
    if (!ApexShlwapiStrStrIA("ApexOS Wine-Interface Layer", "wine-interface")) {
        shlwapi_ok = FALSE;
    }
    if (!ApexShlwapiStrToIntExA("0x0409", APEX_STIF_SUPPORT_HEX, &parsed) || parsed != 0x0409) {
        shlwapi_ok = FALSE;
    }

    /* 2. version.dll functional assertions */
    uint32_t blob_len = ApexVersionBuildResourceBlob(
        g_M38VerBlob, (uint32_t)sizeof(g_M38VerBlob),
        0x00000004U, 0x00090000U,
        0x00000004U, 0x00090000U,
        0x0409U, 0x04B0U,
        "Apex OS", "Wine-Compatible Version DLL", "0.4.9.0", "Apex OS"
    );
    uint32_t ver_handle = 0xDEADU;
    uint32_t ver_sz = ApexVersionGetInfoSizeFromBuffer(g_M38VerBlob, blob_len, &ver_handle);
    if (blob_len == 0U || ver_sz == 0U || ver_handle != 0U) {
        version_ok = FALSE;
    }
    if (version_ok && !ApexVersionGetInfoFromBuffer(g_M38VerBlob, blob_len,
                                                    (uint32_t)sizeof(g_M38VerCopy), g_M38VerCopy)) {
        version_ok = FALSE;
    }
    if (version_ok) {
        const void *p = NULL;
        uint32_t plen = 0U;
        if (!ApexVersionQueryValueA(g_M38VerCopy, ver_sz, "\\", &p, &plen) ||
            plen != (uint32_t)sizeof(APEX_VS_FIXEDFILEINFO) ||
            ((const APEX_VS_FIXEDFILEINFO *)p)->dwSignature != APEX_VS_FFI_SIGNATURE ||
            ((const APEX_VS_FIXEDFILEINFO *)p)->dwFileVersionLS != 0x00090000U) {
            version_ok = FALSE;
        }
        if (!ApexVersionQueryValueA(g_M38VerCopy, ver_sz, "\\VarFileInfo\\Translation", &p, &plen) ||
            plen != 4U ||
            ((const APEX_LANGANDCODEPAGE *)p)->wLanguage != 0x0409U ||
            ((const APEX_LANGANDCODEPAGE *)p)->wCodePage != 0x04B0U) {
            version_ok = FALSE;
        }
        if (!ApexVersionQueryStringA(g_M38VerCopy, ver_sz,
                                     "\\StringFileInfo\\040904B0\\ProductName",
                                     str_buf, (uint32_t)sizeof(str_buf)) ||
            !m38_eq(str_buf, "Apex OS")) {
            version_ok = FALSE;
        }
        if (ApexVersionVerLanguageNameA(0x0409U, str_buf, (uint32_t)sizeof(str_buf)) == 0U ||
            !m38_eq(str_buf, "English (United States)")) {
            version_ok = FALSE;
        }
    }

    /* 3. Dependency closure & zero Linux runtime deps */
    APEX_WINE_DLL_DESCRIPTOR d_shlwapi = {
        "shlwapi.dll", APEX_WINE_STATUS_RUNTIME_QUALIFIED, APEX_WINE_PROV_ORIGINAL,
        1U, { "kernel32.dll" }, 10U, FALSE
    };
    APEX_WINE_DLL_DESCRIPTOR d_version = {
        "version.dll", APEX_WINE_STATUS_RUNTIME_QUALIFIED, APEX_WINE_PROV_ORIGINAL,
        1U, { "kernel32.dll" }, 4U, FALSE
    };
    APEX_WINE_DLL_DESCRIPTOR d_bad_linux = {
        "badwine.dll", APEX_WINE_STATUS_PROPOSED, APEX_WINE_PROV_PROPOSED_UPSTREAM,
        1U, { "libc.so.6" }, 1U, FALSE
    };
    if (!ApexWineAuditDependencies(&d_shlwapi, str_buf, (uint32_t)sizeof(str_buf)) ||
        !ApexWineAuditDependencies(&d_version, str_buf, (uint32_t)sizeof(str_buf)) ||
        ApexWineAuditDependencies(&d_bad_linux, str_buf, (uint32_t)sizeof(str_buf))) {
        deps_ok = FALSE;
    }

    /* 4. Native core non-override & manifest qualification enforcement */
    APEX_WINE_DLL_DESCRIPTOR d_override = {
        "kernel32.dll", APEX_WINE_STATUS_BUILT, APEX_WINE_PROV_ORIGINAL,
        0U, { NULL }, 1U, TRUE
    };
    APEX_WINE_DLL_DESCRIPTOR d_empty_qual = {
        "empty.dll", APEX_WINE_STATUS_RUNTIME_QUALIFIED, APEX_WINE_PROV_ORIGINAL,
        0U, { NULL }, 0U, FALSE
    };
    if (ApexWineAuditDependencies(&d_override, str_buf, (uint32_t)sizeof(str_buf))) {
        native_ok = FALSE;
    }
    if (ApexWineAuditDependencies(&d_empty_qual, str_buf, (uint32_t)sizeof(str_buf))) {
        manifest_ok = FALSE;
    }

    /* 5. PE32+ negative check (reject non-PE buffer cleanly) */
    {
        uint8_t bad_pe[256];
        APEX_M38_PE_AUDIT audit;
        for (uint32_t i = 0U; i < 256U; ++i) bad_pe[i] = 0U;
        if (ApexWineVerifyPeImage(bad_pe, 256U, NULL, 0U, &audit)) {
            pe_abi_ok = FALSE;
        }
    }

    APEX_M38_STATS st;
    ApexM38GetStats(&st);
    BOOLEAN all_ok = (shlwapi_ok && version_ok && pe_abi_ok && deps_ok &&
                      manifest_ok && native_ok && st.LeakedBytes == 0U);

    if (all_ok) {
        HalDisplayString("[M38_WINE_PASS] shlwapi=OK version=OK pe_abi=OK deps=OK manifest=OK native=OK leaks=0\n");
    } else {
        HalDisplayString("[M38_WINE_FAIL] M38 Wine DLL qualification self-test failed\n");
    }
    return all_ok;
}
