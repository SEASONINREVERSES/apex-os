/* ============================================================================
 * Apex OS Milestone 56 — Kernel ChaCha20 CSPRNG (RFC 8439)
 *
 * Seeded from hardware RDRAND (when CPUID leaf 1 ECX[30] is set) mixed with
 * RDTSC jitter, kernel tick counter, and pool allocation telemetry.
 * ============================================================================ */
#include "apex_csprng.h"

#ifndef APEX_HOST_BUILD
#include "apex_ke.h"
#include "apex_drv.h"
#include "arch/amd64/apex_arch64.h"
#endif

static uint32_t g_Key[8];
static uint32_t g_Nonce[3];
static uint32_t g_Counter = 1U;
static uint32_t g_Initialized = 0U;
static uint32_t g_RdrandAvail = 0U;
static uint64_t g_ReseedCount = 0ULL;
static uint64_t g_BytesGenerated = 0ULL;

static inline uint32_t rotl32(uint32_t v, uint32_t n) {
    return (v << n) | (v >> (32U - n));
}

static inline void qr(uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    *a += *b; *d ^= *a; *d = rotl32(*d, 16U);
    *c += *d; *b ^= *c; *b = rotl32(*b, 12U);
    *a += *b; *d ^= *a; *d = rotl32(*d, 8U);
    *c += *d; *b ^= *c; *b = rotl32(*b, 7U);
}

void CsprngChaCha20Block(const uint32_t key[8], uint32_t counter,
                         const uint32_t nonce[3], uint8_t out[64]) {
    uint32_t st[16];
    uint32_t w[16];

    st[0]  = 0x61707865U; /* "expa" */
    st[1]  = 0x3320646EU; /* "nd 3" */
    st[2]  = 0x79622D32U; /* "2-by" */
    st[3]  = 0x6B206574U; /* "te k" */
    for (int i = 0; i < 8; ++i) st[4 + i] = key[i];
    st[12] = counter;
    st[13] = nonce[0];
    st[14] = nonce[1];
    st[15] = nonce[2];

    for (int i = 0; i < 16; ++i) w[i] = st[i];

    for (int r = 0; r < 10; ++r) {
        /* Column rounds */
        qr(&w[0], &w[4], &w[8],  &w[12]);
        qr(&w[1], &w[5], &w[9],  &w[13]);
        qr(&w[2], &w[6], &w[10], &w[14]);
        qr(&w[3], &w[7], &w[11], &w[15]);
        /* Diagonal rounds */
        qr(&w[0], &w[5], &w[10], &w[15]);
        qr(&w[1], &w[6], &w[11], &w[12]);
        qr(&w[2], &w[7], &w[8],  &w[13]);
        qr(&w[3], &w[4], &w[9],  &w[14]);
    }

    for (int i = 0; i < 16; ++i) {
        uint32_t v = w[i] + st[i];
        out[i * 4 + 0] = (uint8_t)(v & 0xFFU);
        out[i * 4 + 1] = (uint8_t)((v >> 8) & 0xFFU);
        out[i * 4 + 2] = (uint8_t)((v >> 16) & 0xFFU);
        out[i * 4 + 3] = (uint8_t)((v >> 24) & 0xFFU);
    }
}

static uint64_t read_tsc64(void) {
#if defined(__x86_64__)
    uint32_t lo = 0U, hi = 0U;
    __asm__ __volatile__ ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | (uint64_t)lo;
#else
    return 0x5A5A12349ABCDEF0ULL ^ (g_BytesGenerated + g_ReseedCount * 1315423911ULL);
#endif
}

static uint32_t detect_rdrand(void) {
#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
    uint32_t eax = 1U, ebx = 0U, ecx = 0U, edx = 0U;
    __asm__ __volatile__ ("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    return ((ecx >> 30) & 1U);
#else
    return 0U;
#endif
}

static int try_rdrand64(uint64_t *out) {
#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
    if (!g_RdrandAvail) return 0;
    for (int attempt = 0; attempt < 8; ++attempt) {
        uint64_t val = 0ULL;
        unsigned char ok = 0;
        __asm__ __volatile__ (".byte 0x48, 0x0f, 0xc7, 0xf0; setc %1"
                              : "=a"(val), "=qm"(ok));
        if (ok) {
            *out = val;
            return 1;
        }
    }
#else
    (void)out;
#endif
    return 0;
}

static void mix_word(uint32_t idx, uint32_t val) {
    g_Key[idx & 7U] ^= val;
    g_Key[(idx + 3U) & 7U] = rotl32(g_Key[(idx + 3U) & 7U] + val, 11U);
    g_Nonce[idx % 3U] ^= rotl32(val, 7U);
}

static void rekey_forward_secrecy(void) {
    uint8_t blk[64];
    CsprngChaCha20Block(g_Key, g_Counter++, g_Nonce, blk);
    for (int i = 0; i < 8; ++i) {
        g_Key[i] = ((uint32_t)blk[i * 4 + 0]) |
                   ((uint32_t)blk[i * 4 + 1] << 8) |
                   ((uint32_t)blk[i * 4 + 2] << 16) |
                   ((uint32_t)blk[i * 4 + 3] << 24);
    }
    for (int i = 0; i < 3; ++i) {
        int off = 32 + i * 4;
        g_Nonce[i] = ((uint32_t)blk[off + 0]) |
                     ((uint32_t)blk[off + 1] << 8) |
                     ((uint32_t)blk[off + 2] << 16) |
                     ((uint32_t)blk[off + 3] << 24);
    }
}

void CsprngInitialize(void) {
    g_RdrandAvail = detect_rdrand();
    g_Counter = 1U;
    g_ReseedCount = 0ULL;
    g_BytesGenerated = 0ULL;

    /* Non-zero domain separation constants */
    static const uint32_t init_k[8] = {
        0x243F6A88U, 0x85A308D3U, 0x13198A2EU, 0x03707344U,
        0xA4093822U, 0x299F31D0U, 0x082EFA98U, 0xEC4E6C89U
    };
    for (int i = 0; i < 8; ++i) g_Key[i] = init_k[i];
    g_Nonce[0] = 0x452821E6U;
    g_Nonce[1] = 0x38D01377U;
    g_Nonce[2] = 0xBE5466CFU;

    for (uint32_t i = 0U; i < 8U; ++i) {
        uint64_t r = 0ULL;
        if (try_rdrand64(&r)) {
            mix_word(i * 2U, (uint32_t)(r & 0xFFFFFFFFULL));
            mix_word(i * 2U + 1U, (uint32_t)(r >> 32));
        }
        uint64_t tsc = read_tsc64();
        mix_word(i, (uint32_t)(tsc & 0xFFFFFFFFULL));
        mix_word(i + 1U, (uint32_t)(tsc >> 32));
    }

#ifndef APEX_HOST_BUILD
    APEX_POOL_STATS ps;
    ExQueryPoolStats(&ps);
    mix_word(0U, (uint32_t)ps.AllocatedBytes);
    mix_word(1U, (uint32_t)ps.ActiveAllocs);
    mix_word(2U, (uint32_t)KeGetPcr64()->TickCount);
#endif

    rekey_forward_secrecy();
    g_ReseedCount = 1ULL;
    g_Initialized = 1U;
}

NTSTATUS CsprngReseed(const uint8_t *entropy, size_t len) {
    if (!entropy || len == 0U) return STATUS_INVALID_PARAMETER;
    if (!g_Initialized) CsprngInitialize();

    for (size_t i = 0U; i < len; ++i) {
        uint32_t v = ((uint32_t)entropy[i]) << ((i & 3U) * 8U);
        mix_word((uint32_t)i, v);
    }
    uint64_t tsc = read_tsc64();
    mix_word(5U, (uint32_t)tsc);
    mix_word(6U, (uint32_t)(tsc >> 32));

    rekey_forward_secrecy();
    g_ReseedCount++;
    return STATUS_SUCCESS;
}

NTSTATUS CsprngGenerateBytes(uint8_t *out, size_t len) {
    if (!out || len == 0U || len > APEX_CSPRNG_MAX_REQUEST) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!g_Initialized) CsprngInitialize();

    size_t off = 0U;
    uint8_t blk[64];
    while (off < len) {
        CsprngChaCha20Block(g_Key, g_Counter++, g_Nonce, blk);
        size_t chunk = len - off;
        if (chunk > 64U) chunk = 64U;
        for (size_t i = 0U; i < chunk; ++i) {
            out[off + i] = blk[i];
        }
        off += chunk;
    }

    rekey_forward_secrecy();
    g_BytesGenerated += (uint64_t)len;
    return STATUS_SUCCESS;
}

NTSTATUS CsprngGetInfo(APEX_CSPRNG_INFO *out_info) {
    if (!out_info) return STATUS_INVALID_PARAMETER;
    if (!g_Initialized) CsprngInitialize();
    out_info->Initialized = g_Initialized;
    out_info->RdrandAvailable = g_RdrandAvail;
    out_info->ReseedCount = g_ReseedCount;
    out_info->BytesGenerated = g_BytesGenerated;
    return STATUS_SUCCESS;
}
