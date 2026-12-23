/* ============================================================================
 * Apex OS Milestone 65 — Host ASan+UBSan Unit Test for mm_vad64.c
 * Verifies:
 *   1. 64 KiB null-guard enforcement & W^X rejection
 *   2. MEM_RESERVE (0 commit, 0 PFN) + sub-range MEM_COMMIT (commit charge, 0 PFN)
 *   3. Demand-zero #PF fault-in (allocates PFN & increments Working Set)
 *   4. MEM_DECOMMIT & MEM_RELEASE (reclaims commit charge & PFN -> Standby)
 *   5. Guard-page thread stack auto-growth & hard STATUS_STACK_OVERFLOW
 *   6. One-shot PAGE_GUARD -> STATUS_GUARD_PAGE_VIOLATION then clean access
 *   7. Kernel Section shared views + FILE_MAP_COPY Copy-on-Write
 *   8. MmFlushImageSection & MmCanFileBeTruncated coherence
 *   9. Commit-limit OOM rejection (STATUS_COMMITMENT_LIMIT)
 *  10. Mm65DestroyAddressSpace full teardown (0 commit/VAD/section leaks)
 * ============================================================================ */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include "apex_mm65.h"

int main(void) {
    const uint64_t cr3_a = 0x00100000ULL;
    const uint64_t cr3_b = 0x00200000ULL;

    /* Initialize with 8192 pages (32 MiB) commit limit */
    Mm65Initialize(8192ULL);

    /* 1. 64 KiB Null-Guard & W^X rejection */
    {
        APEX_MM_VAD_ALLOC_REQ r = { 0x1000ULL, 4096ULL, MM65_MEM_RESERVE | MM65_MEM_COMMIT, MM65_PAGE_READWRITE };
        assert(Mm65AllocVad(cr3_a, &r) == STATUS_INVALID_PARAMETER);

        APEX_MM_VAD_ALLOC_REQ wx = { 0ULL, 4096ULL, MM65_MEM_RESERVE | MM65_MEM_COMMIT, MM65_PAGE_EXECUTE_READWRITE };
        assert(Mm65AllocVad(cr3_a, &wx) == STATUS_INVALID_PARAMETER);
    }

    /* 2. MEM_RESERVE (0 commit, 0 PFN) + sub-range MEM_COMMIT (demand-zero) */
    uint64_t rbase = 0ULL;
    {
        APEX_MM_VAD_ALLOC_REQ r = { 0ULL, 4ULL * 1024ULL * 1024ULL, MM65_MEM_RESERVE, MM65_PAGE_READWRITE };
        assert(Mm65AllocVad(cr3_a, &r) == STATUS_SUCCESS);
        rbase = r.BaseAddress;
        assert(rbase >= MM65_AUTO_VA_MIN);

        APEX_MM_PFN_STATS st;
        Mm65GetStats(cr3_a, &st);
        assert(st.CommitChargePages == 0ULL);
        assert(st.ProcessWorkingSetPages == 0ULL);
        assert(st.ActivePages == 0ULL);

        APEX_MM_VAD_QUERY_OUT mbi;
        assert(Mm65QueryVad(cr3_a, rbase + 0x10000ULL, &mbi) == STATUS_SUCCESS);
        assert(mbi.State == MM65_MEM_RESERVE);
        assert(mbi.AllocationBase == rbase);

        /* Sub-range commit 64 KiB (16 pages) at rbase + 64 KiB */
        APEX_MM_VAD_ALLOC_REQ c = { rbase + 0x10000ULL, 65536ULL, MM65_MEM_COMMIT, MM65_PAGE_READWRITE };
        assert(Mm65AllocVad(cr3_a, &c) == STATUS_SUCCESS);
        Mm65GetStats(cr3_a, &st);
        assert(st.CommitChargePages == 16ULL);
        assert(st.ProcessPrivatePages == 16ULL);
        assert(st.ProcessWorkingSetPages == 0ULL); /* Demand-zero: 0 resident yet! */
        assert(st.ActivePages == 0ULL);

        /* Touch 3 pages via demand-zero #PF */
        for (uint64_t i = 0; i < 3; ++i) {
            assert(Mm65HandlePageFault(cr3_a, rbase + 0x10000ULL + i * 4096ULL, 0x6ULL, NULL, NULL) == STATUS_SUCCESS);
        }
        Mm65GetStats(cr3_a, &st);
        assert(st.ProcessWorkingSetPages == 3ULL);
        assert(st.ActivePages == 3ULL);
        assert(st.DemandZeroFaults == 3ULL);

        /* Touching reserved (uncommitted) part must fail with ACCESS_VIOLATION */
        assert(Mm65HandlePageFault(cr3_a, rbase, 0x6ULL, NULL, NULL) == STATUS_ACCESS_VIOLATION);

        /* Decommit the 64 KiB sub-range */
        assert(Mm65FreeVad(cr3_a, rbase + 0x10000ULL, 65536ULL, MM65_MEM_DECOMMIT) == STATUS_SUCCESS);
        Mm65GetStats(cr3_a, &st);
        assert(st.CommitChargePages == 0ULL);
        assert(st.ProcessWorkingSetPages == 0ULL);
        assert(st.ActivePages == 0ULL);
        assert(st.StandbyPages == 3ULL);

        /* Release entire 4 MiB reservation */
        assert(Mm65FreeVad(cr3_a, rbase, 0ULL, MM65_MEM_RELEASE) == STATUS_SUCCESS);
        assert(Mm65QueryVad(cr3_a, rbase, &mbi) != STATUS_SUCCESS);
    }

    /* 3. Guard-Page Thread Stack Auto-Growth & STATUS_STACK_OVERFLOW */
    {
        const uint64_t slo = 0x0000000000900000ULL;
        const uint64_t ssz = 65536ULL; /* 16 pages */
        const uint64_t teb = 0x000000007FFDD000ULL;
        assert(Mm65RegisterGuardStack(cr3_a, slo, ssz, 16384ULL, teb) == STATUS_SUCCESS);

        uint64_t new_lim = 0ULL, out_teb = 0ULL;
        /* Touch guard page immediately below initial 16 KiB committed top */
        uint64_t guard1 = slo + ssz - 16384ULL - 4096ULL;
        assert(Mm65HandlePageFault(cr3_a, guard1 + 64ULL, 0x6ULL, &new_lim, &out_teb) == STATUS_SUCCESS);
        assert(new_lim == guard1);
        assert(out_teb == teb);

        /* Touch bottommost sentinel page -> STATUS_STACK_OVERFLOW */
        assert(Mm65HandlePageFault(cr3_a, slo + 16ULL, 0x6ULL, &new_lim, &out_teb) == STATUS_STACK_OVERFLOW);

        assert(Mm65UnregisterGuardStack(cr3_a, slo) == STATUS_SUCCESS);
    }

    /* 4. One-shot PAGE_GUARD */
    {
        APEX_MM_VAD_ALLOC_REQ g = { 0ULL, 4096ULL, MM65_MEM_RESERVE | MM65_MEM_COMMIT, MM65_PAGE_READWRITE | MM65_PAGE_GUARD };
        assert(Mm65AllocVad(cr3_a, &g) == STATUS_SUCCESS);
        assert(Mm65HandlePageFault(cr3_a, g.BaseAddress, 0x6ULL, NULL, NULL) == STATUS_GUARD_PAGE_VIOLATION);
        /* Guard bit cleared now */
        APEX_MM_VAD_QUERY_OUT mbi;
        assert(Mm65QueryVad(cr3_a, g.BaseAddress, &mbi) == STATUS_SUCCESS);
        assert((mbi.Protect & MM65_PAGE_GUARD) == 0U);
        assert(Mm65FreeVad(cr3_a, g.BaseAddress, 0ULL, MM65_MEM_RELEASE) == STATUS_SUCCESS);
    }

    /* 5. Kernel Section Objects (Shared + COW + Coherence) */
    {
        uint8_t file_img[8192];
        memset(file_img, 0x5A, sizeof(file_img));
        APEX_MM_SECTION_CREATE_REQ sreq;
        memset(&sreq, 0, sizeof(sreq));
        sreq.MaxSize = 8192ULL;
        sreq.Protect = MM65_PAGE_READWRITE;
        sreq.Flags   = MM65_SEC_COMMIT;
        strcpy(sreq.Name, "ApexSharedTest");
        strcpy(sreq.FilePath, "\\APEX\\TESTDATA.BIN");
        assert(Mm65CreateSection(cr3_a, &sreq, file_img, sizeof(file_img)) == STATUS_SUCCESS);

        uint64_t h2 = 0ULL;
        assert(Mm65OpenSection("APEXSHAREDTEST", &h2) == STATUS_SUCCESS);
        assert(h2 == sreq.OutHandle);

        /* Map shared RW view in cr3_a and COW view in cr3_b */
        APEX_MM_SECTION_MAP_REQ m1 = { sreq.OutHandle, 0ULL, 8192ULL, 0ULL, MM65_FILE_MAP_WRITE, 0U };
        APEX_MM_SECTION_MAP_REQ m2 = { h2,             0ULL, 8192ULL, 0ULL, MM65_FILE_MAP_COPY,  0U };
        assert(Mm65MapViewOfSection(cr3_a, &m1) == STATUS_SUCCESS);
        assert(Mm65MapViewOfSection(cr3_b, &m2) == STATUS_SUCCESS);

        /* Truncation below 8192 must be blocked while DataSectionObject view is active */
        assert(MmCanFileBeTruncated("\\APEX\\TESTDATA.BIN", 4096ULL) == FALSE);
        assert(MmCanFileBeTruncated("\\APEX\\TESTDATA.BIN", 8192ULL) == TRUE);

        /* Fault in shared view (read/write) and COW view (read then write -> COW!) */
        assert(Mm65HandlePageFault(cr3_a, m1.BaseAddress, 0x6ULL, NULL, NULL) == STATUS_SUCCESS);
        assert(Mm65HandlePageFault(cr3_b, m2.BaseAddress, 0x4ULL, NULL, NULL) == STATUS_SUCCESS);
        assert(Mm65HandlePageFault(cr3_b, m2.BaseAddress, 0x7ULL, NULL, NULL) == STATUS_SUCCESS); /* present write -> COW */

        APEX_MM_PFN_STATS st;
        Mm65GetStats(cr3_b, &st);
        assert(st.CowFaults == 1ULL);

        assert(Mm65UnmapViewOfSection(cr3_a, m1.BaseAddress) == STATUS_SUCCESS);
        assert(Mm65UnmapViewOfSection(cr3_b, m2.BaseAddress) == STATUS_SUCCESS);
        /* Now truncation is allowed */
        assert(MmCanFileBeTruncated("\\APEX\\TESTDATA.BIN", 0ULL) == TRUE);

        assert(Mm65CloseSection(sreq.OutHandle) == STATUS_SUCCESS);
        assert(Mm65CloseSection(h2) == STATUS_SUCCESS);

        /* ImageSectionObject + MmFlushImageSection check */
        APEX_MM_SECTION_CREATE_REQ ireq;
        memset(&ireq, 0, sizeof(ireq));
        ireq.MaxSize = 4096ULL;
        ireq.Protect = MM65_PAGE_EXECUTE_READ;
        ireq.Flags   = MM65_SEC_IMAGE;
        strcpy(ireq.FilePath, "\\APEX\\APP.EXE");
        assert(Mm65CreateSection(cr3_a, &ireq, file_img, 4096U) == STATUS_SUCCESS);
        APEX_MM_SECTION_MAP_REQ im = { ireq.OutHandle, 0ULL, 4096ULL, 0ULL, MM65_FILE_MAP_READ, 0U };
        assert(Mm65MapViewOfSection(cr3_a, &im) == STATUS_SUCCESS);
        assert(MmFlushImageSection("\\APEX\\APP.EXE", MM65_FLUSH_FOR_DELETE) == FALSE);
        assert(Mm65UnmapViewOfSection(cr3_a, im.BaseAddress) == STATUS_SUCCESS);
        assert(MmFlushImageSection("\\APEX\\APP.EXE", MM65_FLUSH_FOR_DELETE) == TRUE);
        assert(Mm65CloseSection(ireq.OutHandle) == STATUS_SUCCESS);
    }

    /* 6. Commit-Limit Enforcement (8192 pages = 32 MiB limit) */
    {
        APEX_MM_VAD_ALLOC_REQ big = { 0ULL, 64ULL * 1024ULL * 1024ULL, MM65_MEM_RESERVE | MM65_MEM_COMMIT, MM65_PAGE_READWRITE };
        assert(Mm65AllocVad(cr3_a, &big) == STATUS_COMMITMENT_LIMIT);
    }

    /* 7. Full Address Space Teardown */
    Mm65DestroyAddressSpace(cr3_a);
    Mm65DestroyAddressSpace(cr3_b);
    {
        APEX_MM_PFN_STATS st;
        Mm65GetStats(cr3_a, &st);
        assert(st.CommitChargePages == 0ULL);
        assert(st.ActiveVads == 0ULL);
        assert(st.ActiveSections == 0ULL);
        assert(st.ActivePages == 0ULL);
    }

    printf("[HOST_M65_TEST] PASS (null_guard=1 wx=1 demand_zero=1 guard_stack=1 page_guard=1 cow_section=1 coherence=1 commit_limit=1 zero_leaks=1)\n");
    return 0;
}
