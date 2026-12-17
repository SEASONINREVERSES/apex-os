#include <windows.h>
#include <stdint.h>

/*
 * 34 MiB file-backed .rdata payload (simulating libicudt78.dll at 33.1+ MiB).
 * Placed in .rdata via inline assembly so stock MinGW-w64 compiles it in <0.5s
 * while producing a genuine >= 34 MiB PE32+ image on disk and in memory.
 */
__asm__(
    ".section .rdata,\"dr\"\n"
    ".balign 4096\n"
    ".globl m47_huge_payload\n"
    "m47_huge_payload:\n"
    ".long 0x47CAFE01\n"
    ".space (17 * 1024 * 1024 - 4), 0x5A\n"
    ".long 0x47BEEF02\n"
    ".space (17 * 1024 * 1024 - 8), 0xA5\n"
    ".long 0x47DEAD03\n"
    ".text\n"
);

extern const uint8_t m47_huge_payload[];

#define HUGE_TOTAL_BYTES (34U * 1024U * 1024U)
#define HUGE_MID_OFFSET  (17U * 1024U * 1024U)
#define HUGE_END_OFFSET  (HUGE_TOTAL_BYTES - 4U)

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst;
    (void)reason;
    (void)reserved;
    return TRUE;
}

__declspec(dllexport) uint32_t m47_huge_verify(uint32_t *out_bytes) {
    if (out_bytes) *out_bytes = HUGE_TOTAL_BYTES;
    uint32_t s0 = read_u32(m47_huge_payload + 0U);
    uint32_t s1 = read_u32(m47_huge_payload + HUGE_MID_OFFSET);
    uint32_t s2 = read_u32(m47_huge_payload + HUGE_END_OFFSET);
    if (s0 != 0x47CAFE01U) return 1U;
    if (s1 != 0x47BEEF02U) return 2U;
    if (s2 != 0x47DEAD03U) return 3U;
    if (m47_huge_payload[4096U] != 0x5AU) return 4U;
    if (m47_huge_payload[HUGE_MID_OFFSET - 1U] != 0x5AU) return 5U;
    if (m47_huge_payload[HUGE_MID_OFFSET + 4096U] != 0xA5U) return 6U;
    if (m47_huge_payload[HUGE_END_OFFSET - 1U] != 0xA5U) return 7U;
    return 0x47340000U;
}
