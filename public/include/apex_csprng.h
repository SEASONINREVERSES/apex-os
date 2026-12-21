/* ============================================================================
 * Apex OS Milestone 56 — Kernel ChaCha20 CSPRNG Entropy Service
 * Provides cryptographically strong random bytes for BCRYPT/CRYPT32/NTDLL.
 * ============================================================================ */
#ifndef APEX_CSPRNG_H
#define APEX_CSPRNG_H

#include "apex_types.h"

#define APEX_CSPRNG_MAX_REQUEST 4096U

typedef struct _APEX_CSPRNG_INFO {
    uint32_t Initialized;
    uint32_t RdrandAvailable;
    uint64_t ReseedCount;
    uint64_t BytesGenerated;
} APEX_CSPRNG_INFO;

void     CsprngChaCha20Block(const uint32_t key[8], uint32_t counter,
                             const uint32_t nonce[3], uint8_t out[64]);
void     CsprngInitialize(void);
NTSTATUS CsprngReseed(const uint8_t *entropy, size_t len);
NTSTATUS CsprngGenerateBytes(uint8_t *out, size_t len);
NTSTATUS CsprngGetInfo(APEX_CSPRNG_INFO *out_info);

#endif /* APEX_CSPRNG_H */
