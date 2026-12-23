/* ============================================================================
 * Apex OS Milestone 65 Live Win64 Qualification Binary (M65TEST.EXE)
 * Real MinGW-w64 PE32+ executable linking KERNEL32.DLL + MSVCRT.DLL.
 * Verifies:
 *   1. 64 KiB null-guard rejection on VirtualAlloc(0x1000).
 *   2. 32 MiB MEM_RESERVE + VirtualQuery (MEM_RESERVE) + 4 MiB demand-zero
 *      MEM_COMMIT + read-zero/write/readback + MEM_DECOMMIT + MEM_RELEASE.
 *   3. Dynamic MSVCRT malloc/realloc/free beyond the old 2 MiB ceiling
 *      (3 MiB -> realloc 4 MiB large VAD block + 20 x 140 KiB multi-segment).
 *   4. Dynamic growable Win32 HeapCreate(0, 65536, 0) + HeapAlloc (multi-segment
 *      & 512 KiB large block) + HeapSize + HeapReAlloc + HeapFree + HeapDestroy.
 *   5. Named Kernel Section Object (CreateFileMappingA / OpenFileMappingA /
 *      MapViewOfFile shared RW views + FILE_MAP_COPY COW isolation / Unmap / Close).
 *   6. Worker-thread guard-page stack auto-growth (96 KiB stack probe beyond
 *      initial 16 KiB commit).
 * ============================================================================ */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

static int fail_step(const char *name, DWORD err) {
    printf("[M65_WIN32_TEST] FAIL %s (err=%lu)\n", name, (unsigned long)err);
    fflush(stdout);
    return 1;
}

static DWORD WINAPI guard_stack_worker(LPVOID param) {
    volatile uint32_t *out_res = (volatile uint32_t *)param;
    /* Allocate 96 KiB on stack (well beyond initial 16 KiB commit), touching
     * downward page-by-page so each guard-page #PF commits the next page. */
    volatile uint8_t buf[96 * 1024];
    uint32_t sum = 0;
    for (int i = (int)sizeof(buf) - 1; i >= 0; i -= 4096) {
        buf[i] = (uint8_t)((i >> 12) ^ 0x5AU);
    }
    for (int i = (int)sizeof(buf) - 1; i >= 0; i -= 4096) {
        sum += buf[i];
    }
    if (out_res) *out_res = (sum > 0) ? 0x65001U : 0U;
    return 0;
}

int main(void) {
    /* 1. 64 KiB Null-Guard Enforcement */
    void *null_try = VirtualAlloc((LPVOID)(uintptr_t)0x1000ULL, 4096,
                                  MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (null_try != NULL) {
        return fail_step("null_guard_accepted", 0);
    }

    /* 2. 32 MiB MEM_RESERVE + 4 MiB Demand-Zero MEM_COMMIT + VirtualQuery + Decommit + Release */
    const SIZE_T res_sz = 32U * 1024U * 1024U;
    uint8_t *base = (uint8_t *)VirtualAlloc(NULL, res_sz, MEM_RESERVE, PAGE_NOACCESS);
    if (!base) return fail_step("virtual_reserve_32m", GetLastError());

    MEMORY_BASIC_INFORMATION mbi;
    memset(&mbi, 0, sizeof(mbi));
    if (VirtualQuery(base, &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_RESERVE) {
        return fail_step("virtual_query_reserve", GetLastError());
    }

    const SIZE_T com_sz = 4U * 1024U * 1024U;
    uint8_t *com = (uint8_t *)VirtualAlloc(base + (4U * 1024U * 1024U), com_sz,
                                           MEM_COMMIT, PAGE_READWRITE);
    if (!com) return fail_step("virtual_commit_4m", GetLastError());

    /* Demand-zero check across multiple pages */
    for (SIZE_T off = 0; off < com_sz; off += 64U * 1024U) {
        if (com[off] != 0) return fail_step("demand_zero_nonzero", (DWORD)off);
        com[off] = (uint8_t)((off >> 16) + 1U);
    }
    for (SIZE_T off = 0; off < com_sz; off += 64U * 1024U) {
        if (com[off] != (uint8_t)((off >> 16) + 1U)) {
            return fail_step("demand_zero_verify", (DWORD)off);
        }
    }

    if (!VirtualFree(com, com_sz, MEM_DECOMMIT)) {
        return fail_step("virtual_decommit", GetLastError());
    }
    if (!VirtualFree(base, 0, MEM_RELEASE)) {
        return fail_step("virtual_release", GetLastError());
    }

    /* 3. Dynamic MSVCRT Heap (> 2 MiB large block + multi-segment small blocks) */
    uint8_t *big = (uint8_t *)malloc(3U * 1024U * 1024U);
    if (!big) return fail_step("crt_malloc_3m", 0);
    big[0] = 0xAA;
    big[1500000] = 0xBB;
    big[3U * 1024U * 1024U - 1U] = 0xCC;

    uint8_t *big2 = (uint8_t *)realloc(big, 4U * 1024U * 1024U);
    if (!big2) return fail_step("crt_realloc_4m", 0);
    if (big2[0] != 0xAA || big2[1500000] != 0xBB || big2[3U * 1024U * 1024U - 1U] != 0xCC) {
        return fail_step("crt_realloc_preserve", 0);
    }
    big2[4U * 1024U * 1024U - 1U] = 0xDD;
    free(big2);

    void *segs[20];
    for (int i = 0; i < 20; ++i) {
        segs[i] = malloc(140U * 1024U); /* 20 * 140 KiB = 2.8 MiB > old 2 MiB cap */
        if (!segs[i]) return fail_step("crt_multiseg_malloc", (DWORD)i);
        ((uint8_t *)segs[i])[0] = (uint8_t)(i + 1);
        ((uint8_t *)segs[i])[140U * 1024U - 1U] = (uint8_t)(0xF0 - i);
    }
    for (int i = 0; i < 20; ++i) {
        if (((uint8_t *)segs[i])[0] != (uint8_t)(i + 1)) {
            return fail_step("crt_multiseg_verify", (DWORD)i);
        }
        free(segs[i]);
    }

    /* 4. Dynamic Growable Win32 HeapCreate / HeapAlloc / HeapSize / HeapReAlloc / HeapFree / HeapDestroy */
    HANDLE hHeap = HeapCreate(0, 65536, 0);
    if (!hHeap) return fail_step("heap_create", GetLastError());
    void *hptrs[12];
    for (int i = 0; i < 12; ++i) {
        hptrs[i] = HeapAlloc(hHeap, HEAP_ZERO_MEMORY, 64U * 1024U);
        if (!hptrs[i]) return fail_step("heap_alloc_grow", (DWORD)i);
        if (HeapSize(hHeap, 0, hptrs[i]) < 64U * 1024U) {
            return fail_step("heap_size_small", (DWORD)i);
        }
        ((uint8_t *)hptrs[i])[0] = (uint8_t)(0x40 + i);
    }
    void *hlarge = HeapAlloc(hHeap, HEAP_ZERO_MEMORY, 512U * 1024U);
    if (!hlarge) return fail_step("heap_alloc_large", GetLastError());
    if (HeapSize(hHeap, 0, hlarge) < 512U * 1024U) {
        return fail_step("heap_size_large", GetLastError());
    }
    ((uint8_t *)hlarge)[0] = 0x77;
    hlarge = HeapReAlloc(hHeap, 0, hlarge, 600U * 1024U);
    if (!hlarge || ((uint8_t *)hlarge)[0] != 0x77) {
        return fail_step("heap_realloc_large", GetLastError());
    }
    if (!HeapFree(hHeap, 0, hlarge)) return fail_step("heap_free_large", GetLastError());
    for (int i = 0; i < 12; ++i) {
        if (!HeapFree(hHeap, 0, hptrs[i])) return fail_step("heap_free_small", (DWORD)i);
    }
    if (!HeapDestroy(hHeap)) return fail_step("heap_destroy", GetLastError());

    /* 5. Named Kernel Section Object (Shared RW + FILE_MAP_COPY COW) */
    HANDLE hSec1 = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                                      0, 16384, "ApexM65SharedSec");
    if (!hSec1) return fail_step("section_create", GetLastError());

    HANDLE hSec2 = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, "ApexM65SharedSec");
    if (!hSec2) return fail_step("section_open", GetLastError());

    uint8_t *v1 = (uint8_t *)MapViewOfFile(hSec1, FILE_MAP_WRITE | FILE_MAP_READ, 0, 0, 16384);
    uint8_t *v2 = (uint8_t *)MapViewOfFile(hSec2, FILE_MAP_WRITE | FILE_MAP_READ, 0, 0, 16384);
    uint8_t *v3 = (uint8_t *)MapViewOfFile(hSec2, FILE_MAP_COPY, 0, 0, 16384);
    if (!v1 || !v2 || !v3) return fail_step("section_map", GetLastError());

    v1[0] = 0x42;
    v1[4096] = 0x99;
    if (v2[0] != 0x42 || v2[4096] != 0x99 || v3[0] != 0x42) {
        return fail_step("section_shared_coherence", 0);
    }
    /* Write to COW view v3 -> must split privately without modifying v1/v2 */
    v3[0] = 0xEE;
    if (v3[0] != 0xEE || v1[0] != 0x42 || v2[0] != 0x42) {
        return fail_step("section_cow_isolation", 0);
    }

    if (!UnmapViewOfFile(v3) || !UnmapViewOfFile(v2) || !UnmapViewOfFile(v1)) {
        return fail_step("section_unmap", GetLastError());
    }
    if (!CloseHandle(hSec2) || !CloseHandle(hSec1)) {
        return fail_step("section_close", GetLastError());
    }

    /* 6. Guard-Page Worker Thread Stack Auto-Growth (96 KiB > 16 KiB initial commit) */
    DWORD tid = 0;
    volatile uint32_t worker_res = 0U;
    HANDLE hTh = CreateThread(NULL, 256U * 1024U, guard_stack_worker, (LPVOID)&worker_res, 0, &tid);
    if (!hTh) return fail_step("guard_stack_create_thread", GetLastError());
    if (WaitForSingleObject(hTh, 5000) != WAIT_OBJECT_0) {
        return fail_step("guard_stack_wait", GetLastError());
    }
    if (worker_res != 0x65001U) {
        return fail_step("guard_stack_exit_code", (DWORD)worker_res);
    }
    CloseHandle(hTh);

    printf("[M65_WIN32_TEST] PASS (null_guard=1 vad_32m=1 crt_4m=1 heap_grow=1 section_cow=1 guard_stack=1)\n");
    fflush(stdout);
    return 0;
}
