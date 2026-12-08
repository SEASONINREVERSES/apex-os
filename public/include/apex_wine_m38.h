#ifndef APEX_WINE_M38_H
#define APEX_WINE_M38_H

#include <stdint.h>
#include <stddef.h>

#ifndef APEX_HOST_BUILD
#include "apex_types.h"
#else
#ifndef BOOLEAN
typedef uint8_t BOOLEAN;
#endif
#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#endif

/* ============================================================================
 * Milestone 38 (0.4.9): Exercised Wine-Interface DLL Integration
 * Selected DLLs: shlwapi.dll (path/string utilities) and version.dll
 * (VS_VERSIONINFO resource parser), implemented as original MIT C11 modules
 * and reproducible MinGW-w64 PE32+ DLLs with zero Linux runtime dependencies.
 * ============================================================================ */

#define APEX_M38_MAX_PATH              260U
#define APEX_STIF_DEFAULT              0x00000000U
#define APEX_STIF_SUPPORT_HEX          0x00000001U

#define APEX_VS_FFI_SIGNATURE          0xFEEF04BDU
#define APEX_VS_FFI_STRUCVERSION       0x00010000U
#define APEX_VOS_NT_WINDOWS32          0x00040004U
#define APEX_VFT_DLL                   0x00000002U
#define APEX_VFT_APP                   0x00000001U

#define APEX_WINE_MAX_IMPORTS          16U

typedef enum _APEX_WINE_DLL_STATUS {
    APEX_WINE_STATUS_PROPOSED          = 0,
    APEX_WINE_STATUS_BUILT             = 1,
    APEX_WINE_STATUS_STAGED            = 2,
    APEX_WINE_STATUS_RUNTIME_QUALIFIED = 3
} APEX_WINE_DLL_STATUS;

typedef enum _APEX_WINE_PROVENANCE {
    APEX_WINE_PROV_ORIGINAL            = 0,
    APEX_WINE_PROV_ADAPTED             = 1,
    APEX_WINE_PROV_IMPORTED            = 2,
    APEX_WINE_PROV_PROPOSED_UPSTREAM   = 3
} APEX_WINE_PROVENANCE;

typedef struct _APEX_VS_FIXEDFILEINFO {
    uint32_t dwSignature;
    uint32_t dwStrucVersion;
    uint32_t dwFileVersionMS;
    uint32_t dwFileVersionLS;
    uint32_t dwProductVersionMS;
    uint32_t dwProductVersionLS;
    uint32_t dwFileFlagsMask;
    uint32_t dwFileFlags;
    uint32_t dwFileOS;
    uint32_t dwFileType;
    uint32_t dwFileSubtype;
    uint32_t dwFileDateMS;
    uint32_t dwFileDateLS;
} APEX_VS_FIXEDFILEINFO;

typedef struct _APEX_LANGANDCODEPAGE {
    uint16_t wLanguage;
    uint16_t wCodePage;
} APEX_LANGANDCODEPAGE;

typedef struct _APEX_WINE_DLL_DESCRIPTOR {
    const char          *Name;
    APEX_WINE_DLL_STATUS Status;
    APEX_WINE_PROVENANCE Provenance;
    uint32_t             ImportCount;
    const char          *Imports[APEX_WINE_MAX_IMPORTS];
    uint32_t             ExportCount;
    BOOLEAN              OverridesNativeCore;
} APEX_WINE_DLL_DESCRIPTOR;

typedef struct _APEX_M38_PE_AUDIT {
    BOOLEAN  ValidPe32Plus;
    uint32_t ExportCount;
    uint32_t MatchedExports;
    uint32_t ImportDllCount;
    BOOLEAN  HasForbiddenLinuxImport;
} APEX_M38_PE_AUDIT;

typedef struct _APEX_M38_STATS {
    uint32_t ShlwapiCalls;
    uint32_t VersionCalls;
    uint32_t PeAudits;
    uint32_t ActiveAllocs;
    uint32_t LeakedBytes;
} APEX_M38_STATS;

/* --- shlwapi.dll ABI contract --- */
const char *ApexShlwapiPathFindFileNameA(const char *path);
const char *ApexShlwapiPathFindExtensionA(const char *path);
BOOLEAN     ApexShlwapiPathRemoveFileSpecA(char *path);
char       *ApexShlwapiPathCombineA(char *dst, const char *dir, const char *file);
BOOLEAN     ApexShlwapiPathCanonicalizeA(char *dst, const char *src);
BOOLEAN     ApexShlwapiPathIsRelativeA(const char *path);
BOOLEAN     ApexShlwapiPathMatchSpecA(const char *file, const char *spec);
const char *ApexShlwapiStrStrIA(const char *haystack, const char *needle);
const char *ApexShlwapiStrChrIA(const char *str, char ch);
BOOLEAN     ApexShlwapiStrToIntExA(const char *str, uint32_t flags, int32_t *out_val);

/* --- version.dll ABI contract --- */
uint32_t    ApexVersionBuildResourceBlob(
    uint8_t       *out_buf,
    uint32_t       out_cap,
    uint32_t       file_ver_ms,
    uint32_t       file_ver_ls,
    uint32_t       prod_ver_ms,
    uint32_t       prod_ver_ls,
    uint16_t       lang_id,
    uint16_t       codepage,
    const char    *company_name,
    const char    *file_desc,
    const char    *file_ver_str,
    const char    *product_name
);
uint32_t    ApexVersionGetInfoSizeFromBuffer(const uint8_t *blob, uint32_t blob_len, uint32_t *out_handle);
BOOLEAN     ApexVersionGetInfoFromBuffer(const uint8_t *blob, uint32_t blob_len, uint32_t dst_len, void *dst);
BOOLEAN     ApexVersionQueryValueA(const void *block, uint32_t block_len, const char *sub_block,
                                   const void **out_buf, uint32_t *out_len);
BOOLEAN     ApexVersionQueryStringA(const void *block, uint32_t block_len, const char *sub_block,
                                    char *out_ascii, uint32_t out_cap);
uint32_t    ApexVersionVerLanguageNameA(uint32_t lang_id, char *out_buf, uint32_t buf_cch);

/* --- Dependency closure, PE32+ verification, and manifest status audit --- */
BOOLEAN     ApexWineIsForbiddenLinuxDep(const char *dll_name);
BOOLEAN     ApexWineIsNativeCoreDll(const char *dll_name);
BOOLEAN     ApexWineAuditDependencies(const APEX_WINE_DLL_DESCRIPTOR *desc,
                                      char *err_buf, uint32_t err_cap);
BOOLEAN     ApexWineVerifyPeImage(const uint8_t *pe_img, uint32_t pe_len,
                                  const char *const *expected_exports, uint32_t expected_count,
                                  APEX_M38_PE_AUDIT *out_audit);
void        ApexM38ResetStats(void);
void        ApexM38GetStats(APEX_M38_STATS *out_stats);

#ifndef APEX_HOST_BUILD
BOOLEAN     M38RunKernelSelfTest(void);
#endif

#endif /* APEX_WINE_M38_H */
