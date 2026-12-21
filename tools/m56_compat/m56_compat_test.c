/* ============================================================================
 * Apex OS Milestone 56 — M56TEST.EXE (Ring 3 Win NT Compatibility Wave Test)
 *
 * Exercises BCRYPT.DLL, CRYPT32.DLL, NTDLL.DLL, and ADVAPI32.DLL in Ring 3
 * against the live kernel ChaCha20 CSPRNG (0x2024) and sysmon telemetry.
 * ============================================================================ */
#include <stdint.h>

#define STD_OUTPUT_HANDLE ((uint32_t)-11)
#define X509_ASN_ENCODING 0x00000001U

typedef int32_t   NTSTATUS;
typedef uint32_t  ULONG;
typedef uint32_t  DWORD;
typedef int       BOOL;
typedef uint16_t  WCHAR;
typedef const char  *LPCSTR;
typedef const WCHAR *LPCWSTR;
typedef void     *HANDLE;
typedef void     *HCERTSTORE;
typedef void     *BCRYPT_ALG_HANDLE;
typedef void     *BCRYPT_HASH_HANDLE;
typedef void     *BCRYPT_HANDLE;

typedef struct _DATA_BLOB {
    DWORD    cbData;
    uint8_t *pbData;
} DATA_BLOB;

typedef struct _CERT_CONTEXT {
    DWORD       dwCertEncodingType;
    uint8_t    *pbCertEncoded;
    DWORD       cbCertEncoded;
    void       *pCertInfo;
    HCERTSTORE  hCertStore;
} CERT_CONTEXT;

typedef struct _RTL_OSVERSIONINFOW {
    ULONG dwOSVersionInfoSize;
    ULONG dwMajorVersion;
    ULONG dwMinorVersion;
    ULONG dwBuildNumber;
    ULONG dwPlatformId;
    WCHAR szCSDVersion[128];
} RTL_OSVERSIONINFOW;

typedef struct _SYSTEM_BASIC_INFORMATION {
    ULONG    Reserved;
    ULONG    TimerResolution;
    ULONG    PageSize;
    ULONG    NumberOfPhysicalPages;
    ULONG    LowestPhysicalPageNumber;
    ULONG    HighestPhysicalPageNumber;
    ULONG    AllocationGranularity;
    uint64_t MinimumUserModeAddress;
    uint64_t MaximumUserModeAddress;
    uint64_t ActiveProcessorsAffinityMask;
    uint8_t  NumberOfProcessors;
} SYSTEM_BASIC_INFORMATION;

/* KERNEL32.DLL */
__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL   __stdcall WriteFile(HANDLE hFile, const void *lpBuffer, DWORD nBytes, DWORD *lpWritten, void *lpOverlapped);
__declspec(dllimport) void  *__stdcall LocalFree(void *hMem);
__declspec(dllimport) void   __stdcall ExitProcess(DWORD uExitCode);

/* BCRYPT.DLL */
__declspec(dllimport) NTSTATUS __stdcall BCryptGenRandom(BCRYPT_ALG_HANDLE hAlg, uint8_t *pbBuf, ULONG cbBuf, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE *phAlg, LPCWSTR pszAlgId, LPCWSTR pszImpl, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE hAlg, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptGetProperty(BCRYPT_HANDLE hObj, LPCWSTR pszProp, uint8_t *pbOut, ULONG cbOut, ULONG *pcbRes, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptCreateHash(BCRYPT_ALG_HANDLE hAlg, BCRYPT_HASH_HANDLE *phHash, uint8_t *pbObj, ULONG cbObj, uint8_t *pbSec, ULONG cbSec, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptHashData(BCRYPT_HASH_HANDLE hHash, uint8_t *pbIn, ULONG cbIn, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptFinishHash(BCRYPT_HASH_HANDLE hHash, uint8_t *pbOut, ULONG cbOut, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptDestroyHash(BCRYPT_HASH_HANDLE hHash);

/* CRYPT32.DLL */
__declspec(dllimport) HCERTSTORE          __stdcall CertOpenSystemStoreA(uint64_t hProv, LPCSTR szProto);
__declspec(dllimport) BOOL                __stdcall CertAddEncodedCertificateToStore(HCERTSTORE hStore, DWORD dwEnc, const uint8_t *pbCert, DWORD cbCert, DWORD dwDisp, const CERT_CONTEXT **ppCtx);
__declspec(dllimport) const CERT_CONTEXT *__stdcall CertEnumCertificatesInStore(HCERTSTORE hStore, const CERT_CONTEXT *pPrev);
__declspec(dllimport) BOOL                __stdcall CertCloseStore(HCERTSTORE hStore, DWORD dwFlags);
__declspec(dllimport) BOOL                __stdcall CryptBinaryToStringA(const uint8_t *pbBin, DWORD cbBin, DWORD dwFlags, char *pszStr, DWORD *pcchStr);
__declspec(dllimport) BOOL                __stdcall CryptStringToBinaryA(LPCSTR pszStr, DWORD cchStr, DWORD dwFlags, uint8_t *pbBin, DWORD *pcbBin, DWORD *pdwSkip, DWORD *pdwFlags);
__declspec(dllimport) BOOL                __stdcall CryptProtectData(DATA_BLOB *pIn, LPCWSTR szDesc, DATA_BLOB *pEnt, void *pRes, void *pPrompt, DWORD dwFlags, DATA_BLOB *pOut);
__declspec(dllimport) BOOL                __stdcall CryptUnprotectData(DATA_BLOB *pIn, WCHAR **ppszDesc, DATA_BLOB *pEnt, void *pRes, void *pPrompt, DWORD dwFlags, DATA_BLOB *pOut);

/* NTDLL.DLL */
__declspec(dllimport) NTSTATUS __stdcall RtlGetVersion(RTL_OSVERSIONINFOW *lpVer);
__declspec(dllimport) ULONG    __stdcall RtlNtStatusToDosError(NTSTATUS Status);
__declspec(dllimport) BOOL     __stdcall RtlGenRandom(void *Buf, ULONG Len);
__declspec(dllimport) NTSTATUS __stdcall NtQuerySystemInformation(ULONG cls, void *info, ULONG len, ULONG *retlen);

/* ADVAPI32.DLL */
__declspec(dllimport) BOOL __stdcall SystemFunction036(void *Buf, ULONG Len);
__declspec(dllimport) BOOL __stdcall CryptAcquireContextA(uint64_t *phProv, LPCSTR szC, LPCSTR szP, DWORD dwType, DWORD dwFlags);
__declspec(dllimport) BOOL __stdcall CryptGenRandom(uint64_t hProv, DWORD dwLen, uint8_t *pbBuf);
__declspec(dllimport) BOOL __stdcall CryptReleaseContext(uint64_t hProv, DWORD dwFlags);
__declspec(dllimport) BOOL __stdcall GetUserNameA(char *lpBuf, DWORD *pcbBuf);

static HANDLE g_Out;

static void puts_raw(const char *s) {
    DWORD len = 0U, wr = 0U;
    while (s[len]) len++;
    WriteFile(g_Out, s, len, &wr, (void *)0);
}

static int buf_eq(const uint8_t *a, const uint8_t *b, uint32_t n) {
    for (uint32_t i = 0U; i < n; ++i) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

static int buf_nonzero(const uint8_t *a, uint32_t n) {
    for (uint32_t i = 0U; i < n; ++i) {
        if (a[i] != 0U) return 1;
    }
    return 0;
}

void mainCRTStartup(void) {
    g_Out = GetStdHandle(STD_OUTPUT_HANDLE);

    int csprng_ok = 0, sha256_ok = 0, b64_ok = 0, certstore_ok = 0, dpapi_ok = 0, ntdll_ok = 0, advapi32_ok = 0;

    /* 1. BCRYPT BCryptGenRandom */
    uint8_t r1[32], r2[32];
    if (BCryptGenRandom((BCRYPT_ALG_HANDLE)0, r1, 32U, 2U) == 0 &&
        BCryptGenRandom((BCRYPT_ALG_HANDLE)0, r2, 32U, 2U) == 0 &&
        buf_nonzero(r1, 32U) && buf_nonzero(r2, 32U) && !buf_eq(r1, r2, 32U)) {
        csprng_ok = 1;
    }

    /* 2. BCRYPT FIPS 180-4 SHA-256("abc") */
    static const WCHAR w_sha256[] = {'S','H','A','2','5','6',0};
    static const WCHAR w_hlen[] = {'H','a','s','h','D','i','g','e','s','t','L','e','n','g','t','h',0};
    static const uint8_t expected_sha[32] = {
        0xba,0x78,0x16,0xbf, 0x8f,0x01,0xcf,0xea, 0x41,0x41,0x40,0xde, 0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3, 0x96,0x17,0x7a,0x9c, 0xb4,0x10,0xff,0x61, 0xf2,0x00,0x15,0xad
    };
    BCRYPT_ALG_HANDLE halg = (BCRYPT_ALG_HANDLE)0;
    if (BCryptOpenAlgorithmProvider(&halg, w_sha256, (LPCWSTR)0, 0U) == 0) {
        uint32_t dlen = 0U;
        ULONG res = 0U;
        BCryptGetProperty(halg, w_hlen, (uint8_t *)&dlen, 4U, &res, 0U);
        BCRYPT_HASH_HANDLE hhash = (BCRYPT_HASH_HANDLE)0;
        if (dlen == 32U && BCryptCreateHash(halg, &hhash, (uint8_t *)0, 0U, (uint8_t *)0, 0U, 0U) == 0) {
            uint8_t msg[3] = {'a','b','c'};
            uint8_t dig[32];
            if (BCryptHashData(hhash, msg, 3U, 0U) == 0 &&
                BCryptFinishHash(hhash, dig, 32U, 0U) == 0 &&
                buf_eq(dig, expected_sha, 32U)) {
                sha256_ok = 1;
            }
            BCryptDestroyHash(hhash);
        }
        BCryptCloseAlgorithmProvider(halg, 0U);
    }

    /* 3. CRYPT32 RFC 4648 Base64 round-trip */
    const uint8_t b64_in[11] = {'A','p','e','x','-','T','L','S','-','C','A'};
    char b64_str[32];
    DWORD b64_cch = sizeof(b64_str);
    uint8_t b64_dec[32];
    DWORD b64_dec_len = sizeof(b64_dec);
    if (CryptBinaryToStringA(b64_in, 11U, 1U, b64_str, &b64_cch) &&
        b64_cch == 16U &&
        CryptStringToBinaryA(b64_str, b64_cch, 1U, b64_dec, &b64_dec_len, (DWORD *)0, (DWORD *)0) &&
        b64_dec_len == 11U && buf_eq(b64_dec, b64_in, 11U)) {
        b64_ok = 1;
    }

    /* 4. CRYPT32 Certificate Store */
    HCERTSTORE hstore = CertOpenSystemStoreA(0ULL, "ROOT");
    if (hstore) {
        const uint8_t c1[4] = {0x30, 0x82, 0x01, 0x01};
        const uint8_t c2[4] = {0x30, 0x82, 0x02, 0x02};
        if (CertAddEncodedCertificateToStore(hstore, X509_ASN_ENCODING, c1, 4U, 0U, (const CERT_CONTEXT **)0) &&
            CertAddEncodedCertificateToStore(hstore, X509_ASN_ENCODING, c2, 4U, 0U, (const CERT_CONTEXT **)0)) {
            uint32_t cnt = 0U;
            const CERT_CONTEXT *p = (const CERT_CONTEXT *)0;
            while ((p = CertEnumCertificatesInStore(hstore, p)) != (const CERT_CONTEXT *)0) {
                cnt++;
            }
            if (cnt == 2U) certstore_ok = 1;
        }
        CertCloseStore(hstore, 0U);
    }

    /* 5. CRYPT32 DPAPI Protect/Unprotect round-trip */
    uint8_t secret[12] = {'T','L','S','S','e','s','s','i','o','n','K','1'};
    DATA_BLOB din = {12U, secret}, dout = {0U, (uint8_t *)0}, dplain = {0U, (uint8_t *)0};
    if (CryptProtectData(&din, (LPCWSTR)0, (DATA_BLOB *)0, (void *)0, (void *)0, 0U, &dout) &&
        dout.pbData && dout.cbData == 28U) {
        if (CryptUnprotectData(&dout, (WCHAR **)0, (DATA_BLOB *)0, (void *)0, (void *)0, 0U, &dplain) &&
            dplain.pbData && dplain.cbData == 12U && buf_eq(dplain.pbData, secret, 12U)) {
            dpapi_ok = 1;
        }
        if (dplain.pbData) LocalFree(dplain.pbData);
        LocalFree(dout.pbData);
    }

    /* 6. NTDLL RtlGetVersion + RtlNtStatusToDosError + RtlGenRandom + NtQuerySystemInformation */
    RTL_OSVERSIONINFOW ver;
    for (uint32_t i = 0U; i < sizeof(ver); ++i) ((uint8_t *)&ver)[i] = 0U;
    ver.dwOSVersionInfoSize = sizeof(ver);
    uint8_t nt_rnd[16];
    SYSTEM_BASIC_INFORMATION sbi;
    ULONG sbi_ret = 0U;
    if (RtlGetVersion(&ver) == 0 &&
        ver.dwMajorVersion == 10U && ver.dwBuildNumber >= 19045U &&
        RtlNtStatusToDosError((NTSTATUS)0xC0000022) == 5U &&
        RtlGenRandom(nt_rnd, 16U) && buf_nonzero(nt_rnd, 16U) &&
        NtQuerySystemInformation(0U, &sbi, sizeof(sbi), &sbi_ret) == 0 &&
        sbi.PageSize == 4096U) {
        ntdll_ok = 1;
    }

    /* 7. ADVAPI32 CryptoAPI + SystemFunction036 + GetUserNameA */
    uint64_t hprov = 0ULL;
    uint8_t adv_r1[16], adv_r2[16];
    char uname[32];
    DWORD ulen = sizeof(uname);
    if (CryptAcquireContextA(&hprov, (LPCSTR)0, (LPCSTR)0, 24U, 0xF0000000U) &&
        CryptGenRandom(hprov, 16U, adv_r1) &&
        SystemFunction036(adv_r2, 16U) &&
        buf_nonzero(adv_r1, 16U) && buf_nonzero(adv_r2, 16U) && !buf_eq(adv_r1, adv_r2, 16U) &&
        CryptReleaseContext(hprov, 0U) &&
        GetUserNameA(uname, &ulen) && uname[0] == 'A') {
        advapi32_ok = 1;
    }

    int all_ok = (csprng_ok && sha256_ok && b64_ok && certstore_ok && dpapi_ok && ntdll_ok && advapi32_ok);

    puts_raw(all_ok ? "[M56_COMPAT] PASS " : "[M56_COMPAT] FAIL ");
    puts_raw("csprng=");    puts_raw(csprng_ok    ? "1" : "0");
    puts_raw(" sha256=");   puts_raw(sha256_ok    ? "1" : "0");
    puts_raw(" b64=");      puts_raw(b64_ok       ? "1" : "0");
    puts_raw(" certstore=");puts_raw(certstore_ok ? "1" : "0");
    puts_raw(" dpapi=");    puts_raw(dpapi_ok     ? "1" : "0");
    puts_raw(" ntdll=");    puts_raw(ntdll_ok     ? "1" : "0");
    puts_raw(" advapi32="); puts_raw(advapi32_ok  ? "1\r\n" : "0\r\n");

    ExitProcess(all_ok ? 0U : 1U);
}
