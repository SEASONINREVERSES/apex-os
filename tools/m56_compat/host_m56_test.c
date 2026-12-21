/* ============================================================================
 * Apex OS Milestone 56 — Host Unit Tests for Kernel ChaCha20 CSPRNG
 * Includes RFC 8439 Section 2.3.2 test vector + entropy/reseed assertions.
 * ============================================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apex_csprng.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "[FAIL] %s (line %d)\n", msg, __LINE__); g_fail++; } \
} while (0)

int main(void) {
    /* 1. RFC 8439 Section 2.3.2 ChaCha20 block test vector */
    const uint32_t tv_key[8] = {
        0x03020100U, 0x07060504U, 0x0b0a0908U, 0x0f0e0d0cU,
        0x13121110U, 0x17161514U, 0x1b1a1918U, 0x1f1e1d1cU
    };
    const uint32_t tv_nonce[3] = {
        0x09000000U, 0x4a000000U, 0x00000000U
    };
    const uint8_t expected[64] = {
        0x10,0xf1,0xe7,0xe4, 0xd1,0x3b,0x59,0x15, 0x50,0x0f,0xdd,0x1f, 0xa3,0x20,0x71,0xc4,
        0xc7,0xd1,0xf4,0xc7, 0x33,0xc0,0x68,0x03, 0x04,0x22,0xaa,0x9a, 0xc3,0xd4,0x6c,0x4e,
        0xd2,0x82,0x64,0x46, 0x07,0x9f,0xaa,0x09, 0x14,0xc2,0xd7,0x05, 0xd9,0x8b,0x02,0xa2,
        0xb5,0x12,0x9c,0xd1, 0xde,0x16,0x4e,0xb9, 0xcb,0xd0,0x83,0xe8, 0xa2,0x50,0x3c,0x4e
    };
    uint8_t got[64];
    memset(got, 0, sizeof(got));
    CsprngChaCha20Block(tv_key, 1U, tv_nonce, got);
    CHECK(memcmp(got, expected, 64) == 0, "RFC 8439 Section 2.3.2 ChaCha20 block vector");

    /* 2. CSPRNG initialization and info */
    CsprngInitialize();
    APEX_CSPRNG_INFO info;
    memset(&info, 0, sizeof(info));
    CHECK(CsprngGetInfo(&info) == STATUS_SUCCESS, "CsprngGetInfo succeeds");
    CHECK(info.Initialized == 1U, "CSPRNG initialized");
    CHECK(info.ReseedCount == 1ULL, "Initial ReseedCount == 1");
    CHECK(info.BytesGenerated == 0ULL, "Initial BytesGenerated == 0");

    /* 3. Generate consecutive blocks and verify non-zero & uniqueness */
    uint8_t b1[32], b2[32], zero[32];
    memset(zero, 0, sizeof(zero));
    CHECK(CsprngGenerateBytes(b1, sizeof(b1)) == STATUS_SUCCESS, "Generate 32B #1");
    CHECK(CsprngGenerateBytes(b2, sizeof(b2)) == STATUS_SUCCESS, "Generate 32B #2");
    CHECK(memcmp(b1, zero, 32) != 0, "Block #1 is non-zero");
    CHECK(memcmp(b2, zero, 32) != 0, "Block #2 is non-zero");
    CHECK(memcmp(b1, b2, 32) != 0, "Consecutive 32B blocks are distinct");

    /* 4. Reseed & byte accounting */
    const uint8_t extra[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
    CHECK(CsprngReseed(extra, sizeof(extra)) == STATUS_SUCCESS, "CsprngReseed succeeds");
    CHECK(CsprngGetInfo(&info) == STATUS_SUCCESS, "CsprngGetInfo after reseed");
    CHECK(info.ReseedCount == 2ULL, "ReseedCount incremented to 2");
    CHECK(info.BytesGenerated == 64ULL, "BytesGenerated == 64");

    /* 5. Boundary validation */
    CHECK(CsprngGenerateBytes(NULL, 16) == STATUS_INVALID_PARAMETER, "NULL buffer rejected");
    CHECK(CsprngGenerateBytes(b1, 0) == STATUS_INVALID_PARAMETER, "Zero length rejected");
    CHECK(CsprngGenerateBytes(b1, APEX_CSPRNG_MAX_REQUEST + 1U) == STATUS_INVALID_PARAMETER, "Oversized request rejected");

    printf("[HOST M56 CSPRNG] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
