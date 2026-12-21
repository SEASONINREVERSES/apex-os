/* ============================================================================
 * Apex OS Milestone 56 — BCRYPT.DLL (Ring 3 Win32 CNG Crypto Provider)
 *
 * Exports:
 *   BCryptGenRandom              (backed by kernel ChaCha20 CSPRNG 0x2024)
 *   BCryptOpenAlgorithmProvider  (SHA256, RNG)
 *   BCryptCloseAlgorithmProvider
 *   BCryptGetProperty            (HashDigestLength, ObjectLength, BlockLength)
 *   BCryptCreateHash
 *   BCryptHashData
 *   BCryptFinishHash             (FIPS 180-4 SHA-256)
 *   BCryptDestroyHash
 * ============================================================================ */
#include <stdint.h>

#define SYSCALL64_CSPRNG_GEN        0x2024ULL
#define APEX_CSPRNG_MAX_REQUEST     4096U

#define STATUS_SUCCESS              ((int32_t)0x00000000)
#define STATUS_INVALID_PARAMETER    ((int32_t)0xC000000D)
#define STATUS_NO_MEMORY            ((int32_t)0xC0000017)
#define STATUS_NOT_SUPPORTED        ((int32_t)0xC00000BB)
#define STATUS_BUFFER_TOO_SMALL     ((int32_t)0xC0000023)

#define LMEM_ZEROINIT               0x0040U
#define ALG_MAGIC_SHA256            0x53484132U
#define ALG_MAGIC_RNG               0x524E4730U
#define HASH_MAGIC_SHA256           0x48534832U

typedef int32_t   NTSTATUS;
typedef uint32_t  ULONG;
typedef uint32_t  DWORD;
typedef int       BOOL;
typedef uint16_t  WCHAR;
typedef const WCHAR *LPCWSTR;
typedef void     *BCRYPT_ALG_HANDLE;
typedef void     *BCRYPT_HASH_HANDLE;
typedef void     *BCRYPT_HANDLE;
typedef void     *HINSTANCE;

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

typedef struct _APEX_BCRYPT_ALG {
    uint32_t Magic;
} APEX_BCRYPT_ALG;

typedef struct _APEX_SHA256_CTX {
    uint32_t Magic;
    uint32_t State[8];
    uint64_t BitLen;
    uint8_t  Buf[64];
    uint32_t BufLen;
} APEX_SHA256_CTX;

static const uint32_t g_Sha256K[64] = {
    0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
    0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
    0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
    0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
    0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
    0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
    0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
    0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U
};

static inline uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32U - n));
}

static void sha256_transform(APEX_SHA256_CTX *ctx, const uint8_t blk[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = ((uint32_t)blk[i * 4 + 0] << 24) |
               ((uint32_t)blk[i * 4 + 1] << 16) |
               ((uint32_t)blk[i * 4 + 2] << 8)  |
               ((uint32_t)blk[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(w[i - 15], 7U) ^ rotr32(w[i - 15], 18U) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17U) ^ rotr32(w[i - 2], 19U) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = ctx->State[0], b = ctx->State[1], c = ctx->State[2], d = ctx->State[3];
    uint32_t e = ctx->State[4], f = ctx->State[5], g = ctx->State[6], h = ctx->State[7];

    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = rotr32(e, 6U) ^ rotr32(e, 11U) ^ rotr32(e, 25U);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + g_Sha256K[i] + w[i];
        uint32_t S0 = rotr32(a, 2U) ^ rotr32(a, 13U) ^ rotr32(a, 22U);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;

        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }

    ctx->State[0] += a; ctx->State[1] += b; ctx->State[2] += c; ctx->State[3] += d;
    ctx->State[4] += e; ctx->State[5] += f; ctx->State[6] += g; ctx->State[7] += h;
}

static void sha256_init(APEX_SHA256_CTX *ctx) {
    ctx->Magic = HASH_MAGIC_SHA256;
    ctx->State[0] = 0x6a09e667U; ctx->State[1] = 0xbb67ae85U;
    ctx->State[2] = 0x3c6ef372U; ctx->State[3] = 0xa54ff53aU;
    ctx->State[4] = 0x510e527fU; ctx->State[5] = 0x9b05688cU;
    ctx->State[6] = 0x1f83d9abU; ctx->State[7] = 0x5be0cd19U;
    ctx->BitLen = 0ULL;
    ctx->BufLen = 0U;
}

static int wstr_ieq_ascii(LPCWSTR ws, const char *asc) {
    if (!ws || !asc) return 0;
    while (*ws && *asc) {
        uint16_t wc = *ws++;
        uint8_t ac = (uint8_t)*asc++;
        if (wc >= 'a' && wc <= 'z') wc = (uint16_t)(wc - 'a' + 'A');
        if (ac >= 'a' && ac <= 'z') ac = (uint8_t)(ac - 'a' + 'A');
        if (wc != (uint16_t)ac) return 0;
    }
    return (*ws == 0U && *asc == '\0');
}

__declspec(dllexport) NTSTATUS __stdcall BCryptGenRandom(
    BCRYPT_ALG_HANDLE hAlgorithm, uint8_t *pbBuffer, ULONG cbBuffer, ULONG dwFlags) {
    (void)hAlgorithm; (void)dwFlags;
    if (!pbBuffer || cbBuffer == 0U) return STATUS_INVALID_PARAMETER;

    ULONG off = 0U;
    while (off < cbBuffer) {
        ULONG chunk = cbBuffer - off;
        if (chunk > APEX_CSPRNG_MAX_REQUEST) chunk = APEX_CSPRNG_MAX_REQUEST;
        NTSTATUS st = (NTSTATUS)apex_syscall2(
            SYSCALL64_CSPRNG_GEN,
            (uint64_t)(uintptr_t)(pbBuffer + off),
            (uint64_t)chunk);
        if (st != STATUS_SUCCESS) return st;
        off += chunk;
    }
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS __stdcall BCryptOpenAlgorithmProvider(
    BCRYPT_ALG_HANDLE *phAlgorithm, LPCWSTR pszAlgId, LPCWSTR pszImplementation, ULONG dwFlags) {
    (void)pszImplementation; (void)dwFlags;
    if (!phAlgorithm || !pszAlgId) return STATUS_INVALID_PARAMETER;

    uint32_t magic = 0U;
    if (wstr_ieq_ascii(pszAlgId, "SHA256")) {
        magic = ALG_MAGIC_SHA256;
    } else if (wstr_ieq_ascii(pszAlgId, "RNG")) {
        magic = ALG_MAGIC_RNG;
    } else {
        return STATUS_NOT_SUPPORTED;
    }

    APEX_BCRYPT_ALG *alg = (APEX_BCRYPT_ALG *)LocalAlloc(LMEM_ZEROINIT, sizeof(APEX_BCRYPT_ALG));
    if (!alg) return STATUS_NO_MEMORY;
    alg->Magic = magic;
    *phAlgorithm = (BCRYPT_ALG_HANDLE)alg;
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS __stdcall BCryptCloseAlgorithmProvider(
    BCRYPT_ALG_HANDLE hAlgorithm, ULONG dwFlags) {
    (void)dwFlags;
    if (!hAlgorithm) return STATUS_INVALID_PARAMETER;
    LocalFree(hAlgorithm);
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS __stdcall BCryptGetProperty(
    BCRYPT_HANDLE hObject, LPCWSTR pszProperty, uint8_t *pbOutput,
    ULONG cbOutput, ULONG *pcbResult, ULONG dwFlags) {
    (void)dwFlags;
    if (!hObject || !pszProperty || !pcbResult) return STATUS_INVALID_PARAMETER;

    uint32_t val = 0U;
    if (wstr_ieq_ascii(pszProperty, "HashDigestLength")) {
        val = 32U;
    } else if (wstr_ieq_ascii(pszProperty, "ObjectLength")) {
        val = (uint32_t)sizeof(APEX_SHA256_CTX);
    } else if (wstr_ieq_ascii(pszProperty, "BlockLength")) {
        val = 64U;
    } else {
        return STATUS_NOT_SUPPORTED;
    }

    *pcbResult = 4U;
    if (!pbOutput) return STATUS_SUCCESS;
    if (cbOutput < 4U) return STATUS_BUFFER_TOO_SMALL;
    pbOutput[0] = (uint8_t)(val & 0xFFU);
    pbOutput[1] = (uint8_t)((val >> 8) & 0xFFU);
    pbOutput[2] = (uint8_t)((val >> 16) & 0xFFU);
    pbOutput[3] = (uint8_t)((val >> 24) & 0xFFU);
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS __stdcall BCryptCreateHash(
    BCRYPT_ALG_HANDLE hAlgorithm, BCRYPT_HASH_HANDLE *phHash,
    uint8_t *pbHashObject, ULONG cbHashObject,
    uint8_t *pbSecret, ULONG cbSecret, ULONG dwFlags) {
    (void)pbHashObject; (void)cbHashObject; (void)pbSecret; (void)cbSecret; (void)dwFlags;
    APEX_BCRYPT_ALG *alg = (APEX_BCRYPT_ALG *)hAlgorithm;
    if (!alg || alg->Magic != ALG_MAGIC_SHA256 || !phHash) return STATUS_INVALID_PARAMETER;

    APEX_SHA256_CTX *ctx = (APEX_SHA256_CTX *)LocalAlloc(LMEM_ZEROINIT, sizeof(APEX_SHA256_CTX));
    if (!ctx) return STATUS_NO_MEMORY;
    sha256_init(ctx);
    *phHash = (BCRYPT_HASH_HANDLE)ctx;
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS __stdcall BCryptHashData(
    BCRYPT_HASH_HANDLE hHash, uint8_t *pbInput, ULONG cbInput, ULONG dwFlags) {
    (void)dwFlags;
    APEX_SHA256_CTX *ctx = (APEX_SHA256_CTX *)hHash;
    if (!ctx || ctx->Magic != HASH_MAGIC_SHA256) return STATUS_INVALID_PARAMETER;
    if (!pbInput && cbInput > 0U) return STATUS_INVALID_PARAMETER;

    for (ULONG i = 0U; i < cbInput; ++i) {
        ctx->Buf[ctx->BufLen++] = pbInput[i];
        if (ctx->BufLen == 64U) {
            sha256_transform(ctx, ctx->Buf);
            ctx->BitLen += 512ULL;
            ctx->BufLen = 0U;
        }
    }
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS __stdcall BCryptFinishHash(
    BCRYPT_HASH_HANDLE hHash, uint8_t *pbOutput, ULONG cbOutput, ULONG dwFlags) {
    (void)dwFlags;
    APEX_SHA256_CTX *ctx = (APEX_SHA256_CTX *)hHash;
    if (!ctx || ctx->Magic != HASH_MAGIC_SHA256 || !pbOutput || cbOutput < 32U) {
        return STATUS_INVALID_PARAMETER;
    }

    uint64_t total_bits = ctx->BitLen + (uint64_t)ctx->BufLen * 8ULL;
    ctx->Buf[ctx->BufLen++] = 0x80U;
    if (ctx->BufLen > 56U) {
        while (ctx->BufLen < 64U) ctx->Buf[ctx->BufLen++] = 0U;
        sha256_transform(ctx, ctx->Buf);
        ctx->BufLen = 0U;
    }
    while (ctx->BufLen < 56U) ctx->Buf[ctx->BufLen++] = 0U;
    for (int i = 7; i >= 0; --i) {
        ctx->Buf[56 + (7 - i)] = (uint8_t)((total_bits >> (i * 8)) & 0xFFULL);
    }
    sha256_transform(ctx, ctx->Buf);

    for (int i = 0; i < 8; ++i) {
        pbOutput[i * 4 + 0] = (uint8_t)((ctx->State[i] >> 24) & 0xFFU);
        pbOutput[i * 4 + 1] = (uint8_t)((ctx->State[i] >> 16) & 0xFFU);
        pbOutput[i * 4 + 2] = (uint8_t)((ctx->State[i] >> 8) & 0xFFU);
        pbOutput[i * 4 + 3] = (uint8_t)(ctx->State[i] & 0xFFU);
    }
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS __stdcall BCryptDestroyHash(BCRYPT_HASH_HANDLE hHash) {
    if (!hHash) return STATUS_INVALID_PARAMETER;
    LocalFree(hHash);
    return STATUS_SUCCESS;
}

BOOL __stdcall DllMain(HINSTANCE hinst, DWORD reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}
