/* ============================================================================
 * Apex OS Milestone 56 — CRYPT32.DLL (Ring 3 Certificate Store, Base64 & DPAPI)
 *
 * Exports:
 *   CertOpenSystemStoreA / CertOpenSystemStoreW / CertOpenStore / CertCloseStore
 *   CertCreateCertificateContext / CertAddEncodedCertificateToStore
 *   CertEnumCertificatesInStore / CertDuplicateCertificateContext
 *   CertFreeCertificateContext
 *   CryptBinaryToStringA / CryptStringToBinaryA (RFC 4648 Base64)
 *   CryptProtectData / CryptUnprotectData (session-keyed CSPRNG envelope)
 * ============================================================================ */
#include <stdint.h>

#define SYSCALL64_CSPRNG_GEN    0x2024ULL
#define LMEM_ZEROINIT           0x0040U
#define MAX_STORE_CERTS         32U
#define CERT_STORE_MAGIC        0x43535452U

typedef uint32_t  DWORD;
typedef int       BOOL;
typedef uint16_t  WCHAR;
typedef const char  *LPCSTR;
typedef const WCHAR *LPCWSTR;
typedef void     *HCERTSTORE;
typedef void     *HINSTANCE;

typedef struct _CRYPT_INTEGER_BLOB {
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

typedef struct _APEX_CERT_SLOT {
    CERT_CONTEXT Ctx;
    uint32_t     RefCount;
} APEX_CERT_SLOT;

typedef struct _APEX_CERT_STORE {
    uint32_t        Magic;
    uint32_t        Count;
    APEX_CERT_SLOT *Slots[MAX_STORE_CERTS];
} APEX_CERT_STORE;

__declspec(dllimport) void *__stdcall LocalAlloc(DWORD uFlags, uint64_t uBytes);
__declspec(dllimport) void *__stdcall LocalFree(void *hMem);

static inline uint64_t apex_syscall2(uint64_t num, uint64_t a0, uint64_t a1) {
    uint64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(num), "r"(r10), "r"(rdx)
        : "rcx", "r11", "memory"
    );
    return ret;
}

static uint8_t g_DpapiKey[32];
static int     g_DpapiInit = 0;

static void ensure_dpapi_key(void) {
    if (!g_DpapiInit) {
        (void)apex_syscall2(SYSCALL64_CSPRNG_GEN, (uint64_t)(uintptr_t)g_DpapiKey, 32ULL);
        g_DpapiInit = 1;
    }
}

__declspec(dllexport) HCERTSTORE __stdcall CertOpenSystemStoreA(uint64_t hProv, LPCSTR szSubsystemProtocol) {
    (void)hProv; (void)szSubsystemProtocol;
    APEX_CERT_STORE *st = (APEX_CERT_STORE *)LocalAlloc(LMEM_ZEROINIT, sizeof(APEX_CERT_STORE));
    if (!st) return (HCERTSTORE)0;
    st->Magic = CERT_STORE_MAGIC;
    st->Count = 0U;
    return (HCERTSTORE)st;
}

__declspec(dllexport) HCERTSTORE __stdcall CertOpenSystemStoreW(uint64_t hProv, LPCWSTR szSubsystemProtocol) {
    (void)hProv; (void)szSubsystemProtocol;
    return CertOpenSystemStoreA(0ULL, "ROOT");
}

__declspec(dllexport) HCERTSTORE __stdcall CertOpenStore(
    LPCSTR lpszStoreProvider, DWORD dwEncodingType, uint64_t hCryptProv, DWORD dwFlags, const void *pvPara) {
    (void)lpszStoreProvider; (void)dwEncodingType; (void)hCryptProv; (void)dwFlags; (void)pvPara;
    return CertOpenSystemStoreA(0ULL, "MEM");
}

__declspec(dllexport) const CERT_CONTEXT *__stdcall CertCreateCertificateContext(
    DWORD dwCertEncodingType, const uint8_t *pbCertEncoded, DWORD cbCertEncoded) {
    if (!pbCertEncoded || cbCertEncoded == 0U) return (const CERT_CONTEXT *)0;
    APEX_CERT_SLOT *slot = (APEX_CERT_SLOT *)LocalAlloc(LMEM_ZEROINIT, sizeof(APEX_CERT_SLOT));
    if (!slot) return (const CERT_CONTEXT *)0;
    uint8_t *copy = (uint8_t *)LocalAlloc(LMEM_ZEROINIT, (uint64_t)cbCertEncoded);
    if (!copy) {
        LocalFree(slot);
        return (const CERT_CONTEXT *)0;
    }
    for (DWORD i = 0U; i < cbCertEncoded; ++i) copy[i] = pbCertEncoded[i];
    slot->Ctx.dwCertEncodingType = dwCertEncodingType;
    slot->Ctx.pbCertEncoded = copy;
    slot->Ctx.cbCertEncoded = cbCertEncoded;
    slot->Ctx.pCertInfo = (void *)0;
    slot->Ctx.hCertStore = (HCERTSTORE)0;
    slot->RefCount = 1U;
    return &slot->Ctx;
}

__declspec(dllexport) const CERT_CONTEXT *__stdcall CertDuplicateCertificateContext(const CERT_CONTEXT *pCertContext) {
    if (!pCertContext) return (const CERT_CONTEXT *)0;
    APEX_CERT_SLOT *slot = (APEX_CERT_SLOT *)pCertContext;
    slot->RefCount++;
    return pCertContext;
}

__declspec(dllexport) BOOL __stdcall CertFreeCertificateContext(const CERT_CONTEXT *pCertContext) {
    if (!pCertContext) return 1;
    APEX_CERT_SLOT *slot = (APEX_CERT_SLOT *)pCertContext;
    if (slot->RefCount > 0U) slot->RefCount--;
    if (slot->RefCount == 0U) {
        if (slot->Ctx.pbCertEncoded) LocalFree(slot->Ctx.pbCertEncoded);
        LocalFree(slot);
    }
    return 1;
}

__declspec(dllexport) BOOL __stdcall CertAddEncodedCertificateToStore(
    HCERTSTORE hCertStore, DWORD dwCertEncodingType, const uint8_t *pbCertEncoded,
    DWORD cbCertEncoded, DWORD dwAddDisposition, const CERT_CONTEXT **ppCertContext) {
    (void)dwAddDisposition;
    APEX_CERT_STORE *st = (APEX_CERT_STORE *)hCertStore;
    if (!st || st->Magic != CERT_STORE_MAGIC || st->Count >= MAX_STORE_CERTS) return 0;

    const CERT_CONTEXT *ctx = CertCreateCertificateContext(dwCertEncodingType, pbCertEncoded, cbCertEncoded);
    if (!ctx) return 0;
    APEX_CERT_SLOT *slot = (APEX_CERT_SLOT *)ctx;
    slot->Ctx.hCertStore = hCertStore;
    st->Slots[st->Count++] = slot;
    if (ppCertContext) {
        *ppCertContext = CertDuplicateCertificateContext(ctx);
    }
    return 1;
}

__declspec(dllexport) const CERT_CONTEXT *__stdcall CertEnumCertificatesInStore(
    HCERTSTORE hCertStore, const CERT_CONTEXT *pPrevCertContext) {
    APEX_CERT_STORE *st = (APEX_CERT_STORE *)hCertStore;
    if (!st || st->Magic != CERT_STORE_MAGIC) return (const CERT_CONTEXT *)0;

    uint32_t next_idx = 0U;
    if (pPrevCertContext) {
        for (uint32_t i = 0U; i < st->Count; ++i) {
            if (&st->Slots[i]->Ctx == pPrevCertContext) {
                next_idx = i + 1U;
                break;
            }
        }
        CertFreeCertificateContext(pPrevCertContext);
    }
    if (next_idx >= st->Count) return (const CERT_CONTEXT *)0;
    return CertDuplicateCertificateContext(&st->Slots[next_idx]->Ctx);
}

__declspec(dllexport) BOOL __stdcall CertCloseStore(HCERTSTORE hCertStore, DWORD dwFlags) {
    (void)dwFlags;
    APEX_CERT_STORE *st = (APEX_CERT_STORE *)hCertStore;
    if (!st || st->Magic != CERT_STORE_MAGIC) return 0;
    for (uint32_t i = 0U; i < st->Count; ++i) {
        if (st->Slots[i]) CertFreeCertificateContext(&st->Slots[i]->Ctx);
    }
    st->Magic = 0U;
    LocalFree(st);
    return 1;
}

/* RFC 4648 Base64 encoding/decoding */
static const char g_B64Tab[65] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64_val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return 26 + (c - 'a');
    if (c >= '0' && c <= '9') return 52 + (c - '0');
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

__declspec(dllexport) BOOL __stdcall CryptBinaryToStringA(
    const uint8_t *pbBinary, DWORD cbBinary, DWORD dwFlags, char *pszString, DWORD *pcchString) {
    (void)dwFlags;
    if (!pbBinary || !pcchString) return 0;
    DWORD needed = ((cbBinary + 2U) / 3U) * 4U + 1U;
    if (!pszString) {
        *pcchString = needed;
        return 1;
    }
    if (*pcchString < needed) {
        *pcchString = needed;
        return 0;
    }
    DWORD o = 0U;
    for (DWORD i = 0U; i < cbBinary; i += 3U) {
        uint32_t v = ((uint32_t)pbBinary[i]) << 16;
        if (i + 1U < cbBinary) v |= ((uint32_t)pbBinary[i + 1U]) << 8;
        if (i + 2U < cbBinary) v |= ((uint32_t)pbBinary[i + 2U]);
        pszString[o++] = g_B64Tab[(v >> 18) & 0x3FU];
        pszString[o++] = g_B64Tab[(v >> 12) & 0x3FU];
        pszString[o++] = (i + 1U < cbBinary) ? g_B64Tab[(v >> 6) & 0x3FU] : '=';
        pszString[o++] = (i + 2U < cbBinary) ? g_B64Tab[v & 0x3FU] : '=';
    }
    pszString[o] = '\0';
    *pcchString = o;
    return 1;
}

__declspec(dllexport) BOOL __stdcall CryptStringToBinaryA(
    LPCSTR pszString, DWORD cchString, DWORD dwFlags, uint8_t *pbBinary,
    DWORD *pcbBinary, DWORD *pdwSkip, DWORD *pdwFlags) {
    (void)dwFlags;
    if (!pszString || !pcbBinary) return 0;
    if (cchString == 0U) {
        while (pszString[cchString]) cchString++;
    }
    DWORD out_len = 0U;
    uint32_t acc = 0U;
    int bits = 0;
    for (DWORD i = 0U; i < cchString; ++i) {
        char c = pszString[i];
        if (c == ' ' || c == '\r' || c == '\n' || c == '\t') continue;
        if (c == '=') break;
        int v = b64_val(c);
        if (v < 0) return 0;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (pbBinary && out_len < *pcbBinary) {
                pbBinary[out_len] = (uint8_t)((acc >> bits) & 0xFFU);
            }
            out_len++;
        }
    }
    if (pdwSkip) *pdwSkip = 0U;
    if (pdwFlags) *pdwFlags = 1U;
    if (!pbBinary) {
        *pcbBinary = out_len;
        return 1;
    }
    if (*pcbBinary < out_len) {
        *pcbBinary = out_len;
        return 0;
    }
    *pcbBinary = out_len;
    return 1;
}

__declspec(dllexport) BOOL __stdcall CryptProtectData(
    DATA_BLOB *pDataIn, LPCWSTR szDataDescr, DATA_BLOB *pOptionalEntropy,
    void *pvReserved, void *pPromptStruct, DWORD dwFlags, DATA_BLOB *pDataOut) {
    (void)szDataDescr; (void)pOptionalEntropy; (void)pvReserved; (void)pPromptStruct; (void)dwFlags;
    if (!pDataIn || !pDataIn->pbData || !pDataOut) return 0;
    ensure_dpapi_key();

    DWORD total = 16U + pDataIn->cbData;
    uint8_t *out = (uint8_t *)LocalAlloc(LMEM_ZEROINIT, (uint64_t)total);
    if (!out) return 0;
    (void)apex_syscall2(SYSCALL64_CSPRNG_GEN, (uint64_t)(uintptr_t)out, 16ULL);
    for (DWORD i = 0U; i < pDataIn->cbData; ++i) {
        uint8_t mask = (uint8_t)(g_DpapiKey[i & 31U] ^ out[i & 15U] ^ (uint8_t)(i * 31U));
        out[16U + i] = pDataIn->pbData[i] ^ mask;
    }
    pDataOut->cbData = total;
    pDataOut->pbData = out;
    return 1;
}

__declspec(dllexport) BOOL __stdcall CryptUnprotectData(
    DATA_BLOB *pDataIn, WCHAR **ppszDataDescr, DATA_BLOB *pOptionalEntropy,
    void *pvReserved, void *pPromptStruct, DWORD dwFlags, DATA_BLOB *pDataOut) {
    (void)ppszDataDescr; (void)pOptionalEntropy; (void)pvReserved; (void)pPromptStruct; (void)dwFlags;
    if (!pDataIn || !pDataIn->pbData || pDataIn->cbData < 16U || !pDataOut) return 0;
    ensure_dpapi_key();

    DWORD plain_len = pDataIn->cbData - 16U;
    uint8_t *out = (uint8_t *)LocalAlloc(LMEM_ZEROINIT, (uint64_t)(plain_len ? plain_len : 1U));
    if (!out) return 0;
    for (DWORD i = 0U; i < plain_len; ++i) {
        uint8_t mask = (uint8_t)(g_DpapiKey[i & 31U] ^ pDataIn->pbData[i & 15U] ^ (uint8_t)(i * 31U));
        out[i] = pDataIn->pbData[16U + i] ^ mask;
    }
    pDataOut->cbData = plain_len;
    pDataOut->pbData = out;
    return 1;
}

BOOL __stdcall DllMain(HINSTANCE hinst, DWORD reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}
