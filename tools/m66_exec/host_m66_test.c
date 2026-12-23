/* ============================================================================
 * Paragon OS Milestone 66 — Host ASan + UBSan Verification Suite
 * Exercises IOCP (FIFO/LIFO + hEvent&1 bypass), CancelSynchronousIo, RDTSC
 * priority boost/decay, 1s I/O timers, removable-media write-through/verify,
 * WDM PDO->FDO zero-leak lifecycle, ERESOURCE lock hierarchy & deadlock
 * telemetry, IoGetTopLevelIrp, STATUS_PENDING parity, self-relative IOCTL
 * validation, KeSynchronizeExecution, opt-in Kernel Verifier, and PE64 Loader
 * Export Hint-Index O(1) fast path + App-Local (.local) DLL probing.
 * ============================================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <assert.h>

#include "apex_m66.h"
#include "apex_ldr.h"

static uint32_t g_timer_hits = 0U;
static void test_io_timer_cb(void *dev, void *ctx) {
    (void)dev;
    uint32_t *p = (uint32_t *)ctx;
    if (p) (*p)++;
    g_timer_hits++;
}

static uint32_t g_wdm_events = 0U;
static NTSTATUS test_wdm_add(M66_WDM_DEVICE *dev)   { (void)dev; g_wdm_events |= 1U; return STATUS_SUCCESS; }
static NTSTATUS test_wdm_start(M66_WDM_DEVICE *dev) { (void)dev; g_wdm_events |= 2U; return STATUS_SUCCESS; }
static NTSTATUS test_wdm_stop(M66_WDM_DEVICE *dev)  { (void)dev; g_wdm_events |= 4U; return STATUS_SUCCESS; }

static BOOLEAN test_sync_exec_cb(void *ctx) {
    uint32_t *v = (uint32_t *)ctx;
    *v = 0xCAFEBABEU;
    return TRUE;
}

static void test_iocp_and_cancel(void) {
    M66_IOCP_CREATE_REQ creq;
    memset(&creq, 0, sizeof(creq));
    creq.MaxConcurrent = 2U;
    assert(M66CreateOrAssociateIocp(&creq) == STATUS_SUCCESS);
    uint64_t port = creq.OutPortHandle;
    assert(port >= M66_IOCP_HANDLE_BASE);

    /* Associate file handle 0x101 with completion key 0xABCD */
    M66_IOCP_CREATE_REQ areq;
    memset(&areq, 0, sizeof(areq));
    areq.FileHandle = 0x101ULL;
    areq.ExistingPort = port;
    areq.CompletionKey = 0xABCDULL;
    assert(M66CreateOrAssociateIocp(&areq) == STATUS_SUCCESS);
    assert(areq.OutPortHandle == port);

    /* Register two waiting workers (TID 10, then TID 20) -> LIFO pop must return 20 first */
    M66_IOCP_PACKET pkts[4];
    uint32_t got = 0U;
    assert(M66DequeueIocpPackets(port, 10U, pkts, 1U, &got) == STATUS_TIMEOUT);
    assert(got == 0U);
    assert(M66DequeueIocpPackets(port, 20U, pkts, 1U, &got) == STATUS_TIMEOUT);
    assert(got == 0U);

    /* Post 3 packets -> FIFO dequeue order */
    assert(M66PostIocpPacket(port, 0x11ULL, 0x1000ULL, 100U, 0ULL) == STATUS_SUCCESS);
    assert(M66GetLastPoppedWorkerTid(port) == 20U); /* LIFO hot worker popped first */
    assert(M66PostIocpPacket(port, 0x22ULL, 0x2000ULL, 200U, 0ULL) == STATUS_SUCCESS);
    assert(M66GetLastPoppedWorkerTid(port) == 10U);
    assert(M66PostIocpPacket(port, 0x33ULL, 0x3000ULL, 300U, 0ULL) == STATUS_SUCCESS);

    /* OVERLAPPED.hEvent bit 0 bypass: must NOT queue packet */
    assert(M66PostForFileHandle(0x101ULL, 0x4000ULL, 400U, 0x1ULL) == STATUS_SUCCESS);
    /* Normal file post: MUST queue packet with key 0xABCD */
    assert(M66PostForFileHandle(0x101ULL, 0x5000ULL, 500U, 0x0ULL) == STATUS_SUCCESS);

    /* Batch dequeue up to 4 */
    got = 0U;
    assert(M66DequeueIocpPackets(port, 30U, pkts, 4U, &got) == STATUS_SUCCESS);
    assert(got == 4U);
    assert(pkts[0].CompletionKey == 0x11ULL && pkts[0].BytesTransferred == 100U);
    assert(pkts[1].CompletionKey == 0x22ULL && pkts[1].BytesTransferred == 200U);
    assert(pkts[2].CompletionKey == 0x33ULL && pkts[2].BytesTransferred == 300U);
    assert(pkts[3].CompletionKey == 0xABCDULL && pkts[3].BytesTransferred == 500U);

    M66_EXEC_STATS st;
    M66GetExecStats(&st);
    assert(st.IocpBypassedByEventBit >= 1ULL);

    assert(M66CloseIocp(port) == STATUS_SUCCESS);

    /* CancelSynchronousIo */
    assert(M66CancelSynchronousIo(42U) == STATUS_SUCCESS);
    assert(M66ConsumeCancelFlag(42U) == TRUE);
    assert(M66ConsumeCancelFlag(42U) == FALSE);
}

static void test_priority_and_rdtsc(void) {
    Ke66AccountInterruptCycles(1000ULL);
    Ke66AccountDpcCycles(2000ULL);
    Ke66AccountThreadCycles(5000ULL);
    Ke66RecordContextSwitch();

    /* Variable priority (0..15) boosts and decays back to base */
    uint32_t boosted = Ke66ComputeBoostedPriority(8U, 8U, M66_BOOST_IO_COMPLETE);
    assert(boosted == 10U);
    uint32_t decayed1 = Ke66DecayPriorityQuantum(8U, boosted);
    assert(decayed1 == 9U);
    uint32_t decayed2 = Ke66DecayPriorityQuantum(8U, decayed1);
    assert(decayed2 == 8U);
    uint32_t decayed3 = Ke66DecayPriorityQuantum(8U, decayed2);
    assert(decayed3 == 8U);

    /* Real-time priority (16..31) is never boosted or decayed */
    assert(Ke66ComputeBoostedPriority(20U, 20U, 4U) == 20U);
    assert(Ke66DecayPriorityQuantum(20U, 20U) == 20U);
}

static void test_wdm_timers_and_removable(void) {
    M66_WDM_DEVICE *dev = Wdm66EnumeratePdo(2U, 0x8086U, 0x1234U, "usb_mass_0");
    assert(dev != NULL);
    assert(Wdm66AttachFdo(dev, test_wdm_add) == STATUS_SUCCESS);
    assert(Wdm66StartDevice(dev, test_wdm_start) == STATUS_SUCCESS);
    assert(g_wdm_events == 3U);

    /* 1-second I/O timer */
    uint32_t local_hits = 0U;
    assert(Io66InitializeTimer(dev, test_io_timer_cb, &local_hits) == STATUS_SUCCESS);
    Io66StartTimer(dev, 3);
    assert(Io66TickAllTimers1Sec() == 0U);
    assert(Io66TickAllTimers1Sec() == 0U);
    assert(Io66TickAllTimers1Sec() == 1U);
    assert(local_hits == 1U && g_timer_hits == 1U);
    Io66StopTimer(dev);

    /* Removable-media write-through & STATUS_VERIFY_REQUIRED */
    Io66ConfigureRemovable(dev, TRUE);
    assert(dev->WriteThrough == TRUE);
    uint32_t gen0 = dev->MountedMediaGen;
    assert(Io66VerifyMediaHandle(dev, gen0) == STATUS_SUCCESS);
    Io66SignalMediaChange(dev);
    assert(Io66VerifyMediaHandle(dev, gen0) == STATUS_VERIFY_REQUIRED);

    /* Stop & Remove -> zero leaked devices */
    assert(Wdm66StopDevice(dev, test_wdm_stop) == STATUS_SUCCESS);
    assert(Wdm66RemoveDevice(dev) == STATUS_SUCCESS);
    assert(g_wdm_events == 7U);
    assert(Wdm66GetActiveDeviceCount() == 0U);
}

static void test_locks_ioctl_and_sync_exec(void) {
    int r_vcb = 0, r_fcb = 0, r_fs = 0;
    /* Ascending lock order: VCB (2) -> FCB (3) succeeds */
    assert(Ke66LockAcquireCheck(&r_vcb, "VCB", 7U, M66_LOCK_LEVEL_VCB, TRUE) == STATUS_SUCCESS);
    assert(Ke66LockAcquireCheck(&r_fcb, "FCB", 7U, M66_LOCK_LEVEL_FCB, TRUE) == STATUS_SUCCESS);
    /* Out-of-order: FS (1) while holding FCB (3) fails with STATUS_POSSIBLE_DEADLOCK */
    assert(Ke66LockAcquireCheck(&r_fs, "FS", 7U, M66_LOCK_LEVEL_FS, TRUE) == STATUS_POSSIBLE_DEADLOCK);
    Ke66LockRelease(&r_fcb, 7U);
    Ke66LockRelease(&r_vcb, 7U);

    /* IoGetTopLevelIrp / IoSetTopLevelIrp */
    int fake_irp = 0;
    Io66SetTopLevelIrp(7U, &fake_irp);
    assert(Io66GetTopLevelIrp(7U) == &fake_irp);
    Io66SetTopLevelIrp(7U, NULL);
    assert(Io66GetTopLevelIrp(7U) == NULL);

    /* STATUS_PENDING parity */
    assert(Io66CheckPendingParity(TRUE, STATUS_PENDING) == STATUS_SUCCESS);
    assert(Io66CheckPendingParity(FALSE, STATUS_SUCCESS) == STATUS_SUCCESS);
    assert(Io66CheckPendingParity(TRUE, STATUS_SUCCESS) == STATUS_INVALID_PARAMETER);
    assert(Io66CheckPendingParity(FALSE, STATUS_PENDING) == STATUS_INVALID_PARAMETER);

    /* Self-relative IOCTL validation (STATUS_BUFFER_TOO_SMALL vs STATUS_BUFFER_OVERFLOW) */
    M66_SELF_REL_IOCTL hdr;
    hdr.StructSize = sizeof(hdr);
    hdr.PayloadOffset = sizeof(hdr);
    hdr.PayloadLength = 32U;
    hdr.Reserved = 0U;
    uint32_t req_sz = 0U;
    assert(Io66ValidateSelfRelIoctl(&hdr, 4U, sizeof(hdr), &req_sz) == STATUS_BUFFER_TOO_SMALL);
    assert(Io66ValidateSelfRelIoctl(&hdr, sizeof(hdr), sizeof(hdr), &req_sz) == STATUS_BUFFER_OVERFLOW);
    assert(req_sz == sizeof(hdr) + 32U);
    uint8_t full_buf[64];
    memcpy(full_buf, &hdr, sizeof(hdr));
    assert(Io66ValidateSelfRelIoctl(full_buf, sizeof(hdr) + 32U, sizeof(hdr), &req_sz) == STATUS_SUCCESS);

    /* KeSynchronizeExecution */
    uint32_t synced = 0U;
    assert(Ke66SynchronizeExecution((void *)0x1, test_sync_exec_cb, &synced) == TRUE);
    assert(synced == 0xCAFEBABEU);
}

static void test_kernel_verifier(void) {
    Verifier66SetFlags(M66_VERIFIER_SPECIAL_POOL | M66_VERIFIER_FORCE_IRQL |
                       M66_VERIFIER_LOW_RESOURCE | M66_VERIFIER_DISK_INTEGRITY, 3U);

    /* Special Pool clean alloc + free */
    uint8_t *p1 = (uint8_t *)Verifier66SpecialPoolAlloc(24U, 0x36364D50U);
    assert(p1 != NULL);
    memset(p1, 0x5A, 24U);
    assert(Verifier66SpecialPoolFree(p1, 0x36364D50U) == TRUE);

    /* Special Pool overrun detection */
    uint8_t *p2 = (uint8_t *)Verifier66SpecialPoolAlloc(16U, 0x36364D50U);
    assert(p2 != NULL);
    p2[16] = 0xFFU; /* Corrupt trailing guard canary */
    assert(Verifier66SpecialPoolFree(p2, 0x36364D50U) == FALSE);

    /* Force IRQL check */
    assert(Verifier66CheckIrqlPageableAccess(0U) == TRUE);
    assert(Verifier66CheckIrqlPageableAccess(2U) == FALSE); /* DISPATCH_LEVEL */

    /* Low Resource OOM periodic injection (period=3; p1 & p2 were calls 1 & 2) */
    assert(Verifier66ShouldInjectLowResNull() == TRUE);
    assert(Verifier66ShouldInjectLowResNull() == FALSE);
    assert(Verifier66ShouldInjectLowResNull() == FALSE);

    /* Disk Integrity CRC */
    uint8_t secA[64], secB[64];
    memset(secA, 0xA5, sizeof(secA));
    memcpy(secB, secA, sizeof(secB));
    assert(Verifier66VerifyDiskSector(secA, secB, sizeof(secA)) == TRUE);
    secB[31] ^= 0x01U;
    assert(Verifier66VerifyDiskSector(secA, secB, sizeof(secA)) == FALSE);

    M66_VERIFIER_STATS vs;
    Verifier66GetStats(&vs);
    assert(vs.SpecialPoolOverruns == 1U);
    assert(vs.ForceIrqlViolations == 1U);
    assert(vs.LowResInjectedNulls == 1U);
    assert(vs.DiskCrcMismatches == 1U);
    Verifier66SetFlags(0U, 0U);
}

static void test_loader_app_local_and_hints(void) {
    /* App-directory-first + <exe>.local probing */
    char out_paths[3][160];
    uint32_t cnt = LdrBuildAppLocalDllPaths("C:\\APPS\\DEMO.EXE", "FOO.DLL", out_paths);
    assert(cnt == 3U);
    assert(strcmp(out_paths[0], "C:\\APPS\\DEMO.EXE.local\\FOO.DLL") == 0);
    assert(strcmp(out_paths[1], "C:\\APPS\\FOO.DLL") == 0);
    assert(strcmp(out_paths[2], "\\APEX\\FOO.DLL") == 0);

    /* Synthesize a minimal in-memory PE64 image with 3 sorted exports: Alpha, Beta, Gamma */
    uint8_t img[0x1000];
    memset(img, 0, sizeof(img));
    /* DOS header */
    img[0] = 'M'; img[1] = 'Z';
    *(uint32_t *)(img + 0x3C) = 0x80U;
    /* NT signature */
    *(uint32_t *)(img + 0x80) = 0x00004550U;
    /* FileHeader */
    *(uint16_t *)(img + 0x84) = 0x8664U; /* AMD64 */
    *(uint16_t *)(img + 0x84 + 16) = 0xF0U; /* SizeOfOptionalHeader */
    /* OptionalHeader64 at 0x98 */
    *(uint16_t *)(img + 0x98) = 0x020BU; /* PE32+ */
    *(uint32_t *)(img + 0x98 + 56) = sizeof(img); /* SizeOfImage */
    *(uint32_t *)(img + 0x98 + 108) = 16U; /* NumberOfRvaAndSizes */
    /* DataDirectory[0] = Export Directory at RVA 0x400 */
    *(uint32_t *)(img + 0x98 + 112) = 0x400U;
    *(uint32_t *)(img + 0x98 + 116) = 0x100U;

    /* Export directory at 0x400 */
    uint8_t *ed = img + 0x400;
    *(uint32_t *)(ed + 16) = 1U;     /* Base */
    *(uint32_t *)(ed + 20) = 3U;     /* NumberOfFunctions */
    *(uint32_t *)(ed + 24) = 3U;     /* NumberOfNames */
    *(uint32_t *)(ed + 28) = 0x440U; /* AddressOfFunctions */
    *(uint32_t *)(ed + 32) = 0x460U; /* AddressOfNames */
    *(uint32_t *)(ed + 36) = 0x480U; /* AddressOfNameOrdinals */

    *(uint32_t *)(img + 0x440) = 0x500U;
    *(uint32_t *)(img + 0x444) = 0x510U;
    *(uint32_t *)(img + 0x448) = 0x520U;

    *(uint32_t *)(img + 0x460) = 0x4A0U;
    *(uint32_t *)(img + 0x464) = 0x4B0U;
    *(uint32_t *)(img + 0x468) = 0x4C0U;

    *(uint16_t *)(img + 0x480) = 0U;
    *(uint16_t *)(img + 0x482) = 1U;
    *(uint16_t *)(img + 0x484) = 2U;

    strcpy((char *)(img + 0x4A0), "Alpha");
    strcpy((char *)(img + 0x4B0), "Beta");
    strcpy((char *)(img + 0x4C0), "Gamma");

    uintptr_t addr = 0;
    BOOLEAN hit = FALSE;
    /* Correct hint=1 for "Beta" -> O(1) hint hit */
    assert(LdrGetExportByNameHintEx((uintptr_t)img, sizeof(img), 1U, "Beta", &addr, &hit) == STATUS_SUCCESS);
    assert(hit == TRUE);
    assert(addr == (uintptr_t)(img + 0x510U));

    /* Wrong hint=0 for "Gamma" -> binary-search fallback */
    assert(LdrGetExportByNameHintEx((uintptr_t)img, sizeof(img), 0U, "Gamma", &addr, &hit) == STATUS_SUCCESS);
    assert(hit == FALSE);
    assert(addr == (uintptr_t)(img + 0x520U));

    uint64_t hits = 0ULL, misses = 0ULL;
    LdrGetHintStats(&hits, &misses);
    assert(hits >= 1ULL && misses >= 1ULL);
}

int main(void) {
    M66Initialize();
    test_iocp_and_cancel();
    test_priority_and_rdtsc();
    test_wdm_timers_and_removable();
    test_locks_ioctl_and_sync_exec();
    test_kernel_verifier();
    test_loader_app_local_and_hints();
    printf("[HOST_M66_TEST] PASS (iocp=1 cancel=1 prio=1 wdm=1 locks=1 verifier=1 ldr_hint=1)\n");
    return 0;
}
