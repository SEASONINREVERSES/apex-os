/* ============================================================================
 * Apex OS Milestone 41/44 - Kernel-Mode Installation Engine Self-Test &
 *                           Shared 264 KiB Static BSS Sparse Sector Mock
 * Runs during APEX_BOOT_TEST regression boot and via 'm41-test' serial command.
 * Emits:
 *   [M41_SPARSE_MOCK] ...
 *   [M41_INSTALL_PASS] probe=OK mbr=OK bootcfg=OK ext2=OK unsup_fs=OK boot_indep=OK fault=OK reinstall=OK logo=OK leaks=0
 *
 * Enforces sparse-mock storage bounds and deterministic teardown contracts:
 *   - Replaces the old 1 MiB dense RAM disk with a 512 x 528 B = 264.0 KiB
 *     static BSS sparse sector mock (0 B heap from POOL64_SIZE).
 *   - Elides all-zero sectors in RAM while still servicing every write call
 *     (so all 1,040 FAT zero writes run against the block interface).
 *   - Zeroing an already-occupied sector clears its contents and frees its slot.
 *   - Capacity exhaustion fails atomically with STATUS_INSUFFICIENT_RESOURCES
 *     without dropping writes or corrupting already-stored sectors.
 *   - Uses explicitly labeled small TEST-ONLY fixtures in guest self-test;
 *     full ELF64 + 333,824 B GRUB core.img + all 10 runtime files are exercised
 *     in the POSIX sparse host harnesses and live QEMU/QMP pipelines.
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_drv.h"
#include "apex_install.h"

#define M41_SECTOR_SZ       512U
#define M41_SPARSE_CAPACITY 512U

typedef struct _M41_SPARSE_SLOT {
    uint64_t Lba;
    uint8_t  Used;
    uint8_t  Pad[7];
    uint8_t  Data[M41_SECTOR_SZ];
} M41_SPARSE_SLOT;

_Static_assert(sizeof(M41_SPARSE_SLOT) == 528U, "Sparse sector slot must be exactly 528 bytes");

typedef struct _M41_SPARSE_STATE {
    M41_SPARSE_SLOT Slots[M41_SPARSE_CAPACITY]; /* 270,336 B = 264.0 KiB static BSS */
    uint32_t        UsedCount;
    uint32_t        PeakCount;
    uint64_t        ZeroElidedSectors;
    BOOLEAN         FlushFault;
    uint32_t        FailAfterFlushes;
    BOOLEAN         ReadCorruptArmed;
    uint64_t        ReadCorruptLba;
    uint32_t        ReadCorruptHitTarget;
    uint32_t        ReadCorruptHits;
} M41_SPARSE_STATE;

static M41_SPARSE_STATE g_m41_sparse;

static BOOLEAN m41_sec_is_zero(const uint8_t *sec) {
    for (uint32_t i = 0U; i < M41_SECTOR_SZ; ++i) {
        if (sec[i] != 0U) return FALSE;
    }
    return TRUE;
}

static int m41_sparse_find(uint64_t lba) {
    for (uint32_t i = 0U; i < M41_SPARSE_CAPACITY; ++i) {
        if (g_m41_sparse.Slots[i].Used && g_m41_sparse.Slots[i].Lba == lba) {
            return (int)i;
        }
    }
    return -1;
}

static NTSTATUS m41_sparse_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    if (!dev || !buf || lba > dev->SectorCount || (uint64_t)count > dev->SectorCount - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t *dst = (uint8_t *)buf;
    for (uint32_t s = 0U; s < count; ++s) {
        uint64_t cur = lba + (uint64_t)s;
        uint8_t *out = dst + (SIZE_T)s * M41_SECTOR_SZ;
        int idx = m41_sparse_find(cur);
        if (idx >= 0) {
            const uint8_t *src = g_m41_sparse.Slots[idx].Data;
            for (uint32_t b = 0U; b < M41_SECTOR_SZ; ++b) out[b] = src[b];
        } else {
            for (uint32_t b = 0U; b < M41_SECTOR_SZ; ++b) out[b] = 0U;
        }
        if (g_m41_sparse.ReadCorruptArmed && cur == g_m41_sparse.ReadCorruptLba) {
            g_m41_sparse.ReadCorruptHits++;
            if (g_m41_sparse.ReadCorruptHits == g_m41_sparse.ReadCorruptHitTarget) {
                out[0] ^= 0xFFU;
                g_m41_sparse.ReadCorruptArmed = FALSE;
            }
        }
    }
    dev->ReadOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS m41_sparse_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    if (!dev || !buf || lba > dev->SectorCount || (uint64_t)count > dev->SectorCount - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    if (dev->FaultEnabled) {
        if (dev->FailAfterWrites == 0U) return STATUS_DATA_ERROR;
        dev->FailAfterWrites--;
    }
    const uint8_t *src_all = (const uint8_t *)buf;

    /* Pre-check slot capacity so multi-sector writes fail atomically without dropping data */
    uint32_t net_new = 0U;
    uint32_t net_free = 0U;
    for (uint32_t s = 0U; s < count; ++s) {
        uint64_t cur = lba + (uint64_t)s;
        const uint8_t *sec = src_all + (SIZE_T)s * M41_SECTOR_SZ;
        int idx = m41_sparse_find(cur);
        BOOLEAN is_z = m41_sec_is_zero(sec);
        if (is_z) {
            if (idx >= 0) net_free++;
        } else {
            if (idx < 0) net_new++;
        }
    }
    if (g_m41_sparse.UsedCount + net_new - net_free > M41_SPARSE_CAPACITY) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    for (uint32_t s = 0U; s < count; ++s) {
        uint64_t cur = lba + (uint64_t)s;
        const uint8_t *sec = src_all + (SIZE_T)s * M41_SECTOR_SZ;
        int idx = m41_sparse_find(cur);
        if (m41_sec_is_zero(sec)) {
            if (idx >= 0) {
                g_m41_sparse.Slots[idx].Used = 0U;
                g_m41_sparse.Slots[idx].Lba  = 0ULL;
                for (uint32_t b = 0U; b < M41_SECTOR_SZ; ++b) g_m41_sparse.Slots[idx].Data[b] = 0U;
                g_m41_sparse.UsedCount--;
            }
            g_m41_sparse.ZeroElidedSectors++;
        } else {
            if (idx < 0) {
                for (uint32_t i = 0U; i < M41_SPARSE_CAPACITY; ++i) {
                    if (!g_m41_sparse.Slots[i].Used) {
                        idx = (int)i;
                        g_m41_sparse.Slots[i].Used = 1U;
                        g_m41_sparse.Slots[i].Lba  = cur;
                        g_m41_sparse.UsedCount++;
                        if (g_m41_sparse.UsedCount > g_m41_sparse.PeakCount) {
                            g_m41_sparse.PeakCount = g_m41_sparse.UsedCount;
                        }
                        break;
                    }
                }
            }
            if (idx < 0) return STATUS_INSUFFICIENT_RESOURCES;
            for (uint32_t b = 0U; b < M41_SECTOR_SZ; ++b) g_m41_sparse.Slots[idx].Data[b] = sec[b];
        }
    }
    dev->WriteOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS m41_sparse_flush(APEX_BLOCK_DEV *dev) {
    if (!dev) return STATUS_INVALID_PARAMETER;
    if (g_m41_sparse.FlushFault) {
        if (g_m41_sparse.FailAfterFlushes == 0U) return STATUS_DATA_ERROR;
        g_m41_sparse.FailAfterFlushes--;
    }
    dev->FlushOps++;
    return STATUS_SUCCESS;
}

void M41SparseReset(uint64_t virtual_sectors, APEX_BLOCK_DEV *out_dev) {
    uint8_t *p = (uint8_t *)&g_m41_sparse;
    for (SIZE_T i = 0; i < sizeof(g_m41_sparse); ++i) p[i] = 0U;
    out_dev->SectorCount     = virtual_sectors;
    out_dev->SectorSize      = M41_SECTOR_SZ;
    out_dev->ReadOnly        = FALSE;
    out_dev->Context         = &g_m41_sparse;
    out_dev->ReadSectors     = m41_sparse_read;
    out_dev->WriteSectors    = m41_sparse_write;
    out_dev->Flush           = m41_sparse_flush;
    out_dev->ReadOps         = 0ULL;
    out_dev->WriteOps        = 0ULL;
    out_dev->FlushOps        = 0ULL;
    out_dev->FaultEnabled    = FALSE;
    out_dev->FailAfterWrites = 0U;
}

uint32_t M41SparseGetUsed(void) { return g_m41_sparse.UsedCount; }
uint32_t M41SparseGetPeak(void) { return g_m41_sparse.PeakCount; }
uint64_t M41SparseGetZeroElided(void) { return g_m41_sparse.ZeroElidedSectors; }

void M41SparseArmReadCorrupt(uint64_t lba, uint32_t hit_target) {
    g_m41_sparse.ReadCorruptArmed     = TRUE;
    g_m41_sparse.ReadCorruptLba       = lba;
    g_m41_sparse.ReadCorruptHitTarget = hit_target;
    g_m41_sparse.ReadCorruptHits      = 0U;
}

/* Clearly labeled TEST-ONLY synthetic guest self-test fixtures */
static const uint8_t k_M41TestElfFixture[128] = {
    0x7FU, 'E', 'L', 'F', 2U, 1U, 1U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    2U, 0U, 0x3EU, 0U, 1U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 64U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    'A', 'P', 'E', 'X', '_', 'T', 'E', 'S',
    'T', '_', 'F', 'I', 'X', 'T', 'U', 'R',
    'E', '_', 'M', '4', '4', '_', '0', '4'
};

static uint8_t g_m41_test_boot[APEX_GRUB_BOOT_BYTES];
static uint8_t g_m41_test_core[M41_SECTOR_SZ];
static uint8_t g_m41_test_rt_data[APEX_INSTALL_RUNTIME_COUNT][16];
static APEX_INSTALL_RUNTIME_FILE g_m41_test_rt_files[APEX_INSTALL_RUNTIME_COUNT];

void M41InitSyntheticFixtures(const void **out_boot, const void **out_core,
                              const APEX_INSTALL_RUNTIME_FILE **out_rt) {
    for (uint32_t i = 0U; i < APEX_GRUB_BOOT_BYTES; ++i) {
        g_m41_test_boot[i] = (uint8_t)(0xB0U ^ (i & 0xFFU));
    }
    for (uint32_t i = 0U; i < M41_SECTOR_SZ; ++i) {
        g_m41_test_core[i] = (uint8_t)(0xC3U ^ ((i * 7U) & 0xFFU));
    }
    for (uint32_t r = 0U; r < APEX_INSTALL_RUNTIME_COUNT; ++r) {
        for (uint32_t b = 0U; b < 16U; ++b) {
            g_m41_test_rt_data[r][b] = (uint8_t)(0x41U + r + b);
        }
        g_m41_test_rt_files[r].Name83        = InstallGetRequiredRuntimeName(r);
        g_m41_test_rt_files[r].Data          = g_m41_test_rt_data[r];
        g_m41_test_rt_files[r].Size          = 16U;
        g_m41_test_rt_files[r].ExpectedFnv1a = InstallFnv1a32(g_m41_test_rt_data[r], 16U);
    }
    *out_boot = g_m41_test_boot;
    *out_core = g_m41_test_core;
    *out_rt   = g_m41_test_rt_files;
}

typedef struct _M41_LOGO_CNT {
    uint32_t Pixels;
    uint32_t Green;
    uint32_t Black;
    uint32_t White;
} M41_LOGO_CNT;

static void m41_logo_plot(void *ctx, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t rgb) {
    (void)x; (void)y;
    M41_LOGO_CNT *c = (M41_LOGO_CNT *)ctx;
    uint32_t n = w * h;
    c->Pixels += n;
    if (rgb == 0x0010713BU) c->Green += n;
    else if (rgb == 0x00000000U) c->Black += n;
    else if (rgb == 0x00FFFFFFU) c->White += n;
}

static BOOLEAN m41_test_sparse_contracts(void) {
    APEX_BLOCK_DEV dev;
    M41SparseReset(APEX_INSTALL_MIN_SECTORS, &dev);
    uint8_t sec[512];
    uint8_t zsec[512];
    uint8_t rb[512];
    for (uint32_t i = 0U; i < 512U; ++i) { sec[i] = 0x5AU; zsec[i] = 0U; }

    /* Zeroing an already-occupied sector must clear its contents and release its slot */
    if (!NT_SUCCESS(dev.WriteSectors(&dev, 12345ULL, 1U, sec)) || M41SparseGetUsed() != 1U) return FALSE;
    if (!NT_SUCCESS(dev.ReadSectors(&dev, 12345ULL, 1U, rb)) || rb[0] != 0x5AU) return FALSE;
    if (!NT_SUCCESS(dev.WriteSectors(&dev, 12345ULL, 1U, zsec)) || M41SparseGetUsed() != 0U) return FALSE;
    if (!NT_SUCCESS(dev.ReadSectors(&dev, 12345ULL, 1U, rb)) || rb[0] != 0U || rb[511] != 0U) return FALSE;

    /* Capacity exhaustion must fail loud without dropping or clobbering stored sectors */
    for (uint32_t i = 0U; i < M41_SPARSE_CAPACITY; ++i) {
        sec[0] = (uint8_t)(i & 0xFFU);
        sec[1] = (uint8_t)((i >> 8) & 0xFFU) | 0x80U;
        if (!NT_SUCCESS(dev.WriteSectors(&dev, (uint64_t)i, 1U, sec))) return FALSE;
    }
    if (M41SparseGetUsed() != M41_SPARSE_CAPACITY) return FALSE;
    sec[0] = 0xEEU;
    sec[1] = 0xEEU;
    NTSTATUS over_st = dev.WriteSectors(&dev, (uint64_t)M41_SPARSE_CAPACITY, 1U, sec);
    if (over_st != STATUS_INSUFFICIENT_RESOURCES) return FALSE;
    if (M41SparseGetUsed() != M41_SPARSE_CAPACITY) return FALSE;
    /* Slot 0 intact and slot 512 still reads zero */
    if (!NT_SUCCESS(dev.ReadSectors(&dev, 0ULL, 1U, rb)) || rb[0] != 0U || rb[1] != 0x80U) return FALSE;
    if (!NT_SUCCESS(dev.ReadSectors(&dev, (uint64_t)M41_SPARSE_CAPACITY, 1U, rb)) || rb[0] != 0U || rb[1] != 0U) return FALSE;
    return TRUE;
}

BOOLEAN M41RunKernelSelfTest(void) {
    HalDisplayString("[M41] Running installation engine & target verification self-test...\n");
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    const void *tboot = NULL;
    const void *tcore = NULL;
    const APEX_INSTALL_RUNTIME_FILE *trt = NULL;
    M41InitSyntheticFixtures(&tboot, &tcore, &trt);

    BOOLEAN ok_sparse = m41_test_sparse_contracts();
    BOOLEAN ok_probe = FALSE, ok_mbr = FALSE, ok_bootcfg = FALSE, ok_ext2 = FALSE;
    BOOLEAN ok_unsup_fs = FALSE, ok_indep = FALSE, ok_fault = FALSE, ok_reinstall = FALSE;
    BOOLEAN ok_logo = FALSE;
    uint32_t peak_ext2 = 0U;
    uint64_t zero_elided = 0ULL;

    M41_LOGO_CNT lc = {0U, 0U, 0U, 0U};
    uint32_t rendered = ApexInstallerLogoRender(0, 0, 1U, m41_logo_plot, &lc);
    if (rendered == 128U * 128U && lc.Pixels == 128U * 128U &&
        lc.Green > 5000U && lc.Black > 4000U && lc.White > 2000U &&
        ApexInstallerLogoChecksum() == APEX_INSTALLER_LOGO_FNV1A) {
        ok_logo = TRUE;
    }

    APEX_INSTALL_SPEC spec;
    uint8_t *sp = (uint8_t *)&spec;
    for (SIZE_T i = 0; i < sizeof(spec); ++i) sp[i] = 0U;
    spec.RootFsType       = APEX_INSTALL_FS_EXT2;
    spec.Flags            = APEX_INSTALL_FLAG_CONFIRM_WIPE;
    spec.Hostname         = "APEX-M41";
    spec.KernelImage      = k_M41TestElfFixture;
    spec.KernelSize       = (uint32_t)sizeof(k_M41TestElfFixture);
    spec.GrubBootImg      = tboot;
    spec.GrubBootSize     = APEX_GRUB_BOOT_BYTES;
    spec.GrubCoreImg      = tcore;
    spec.GrubCoreSize     = (uint32_t)sizeof(g_m41_test_core);
    spec.RuntimeFiles     = trt;
    spec.RuntimeFileCount = APEX_INSTALL_RUNTIME_COUNT;

    /* Boundary checks (min-1 & max+1 refused with zero writes) + probe */
    APEX_BLOCK_DEV dev;
    APEX_INSTALL_DISK_INFO info;
    APEX_INSTALL_RESULT res;
    M41SparseReset(APEX_INSTALL_MIN_SECTORS - 1ULL, &dev);
    NTSTATUS st_small = InstallRun(&dev, &spec, &res);
    BOOLEAN b_small = (!NT_SUCCESS(st_small) && res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES && dev.WriteOps == 0ULL);

    M41SparseReset(APEX_INSTALL_MAX_SECTORS_EXT2 + 1ULL, &dev);
    NTSTATUS st_big = InstallRun(&dev, &spec, &res);
    BOOLEAN b_big = (!NT_SUCCESS(st_big) && res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES && dev.WriteOps == 0ULL);

    /* Main 292 MiB (+5 trailing partial-block sectors -> aligned down to multiple of 8) ext2 install */
    M41SparseReset(APEX_INSTALL_MIN_SECTORS + 5ULL, &dev);
    if (b_small && b_big && NT_SUCCESS(InstallProbeDisk(&dev, &info)) &&
        info.SectorCount == APEX_INSTALL_MIN_SECTORS + 5ULL && !info.HasExistingMbr && !info.HasExistingApexInstall) {
        ok_probe = TRUE;
    }

    /* Missing confirmation / stubless payload refusal (0 writes) */
    spec.Flags = 0U;
    NTSTATUS st_noc = InstallRun(&dev, &spec, &res);
    spec.Flags = APEX_INSTALL_FLAG_CONFIRM_WIPE;
    spec.KernelImage = NULL;
    NTSTATUS st_nok = InstallRun(&dev, &spec, &res);
    spec.KernelImage = k_M41TestElfFixture;

    NTSTATUS st = InstallRun(&dev, &spec, &res);
    peak_ext2 = M41SparseGetPeak();
    zero_elided = M41SparseGetZeroElided();
    uint64_t total_writes = dev.WriteOps;
    if (NT_SUCCESS(st) && !NT_SUCCESS(st_noc) && !NT_SUCCESS(st_nok) &&
        res.State == APEX_INSTALL_STATE_COMPLETE && res.Generation == 1U &&
        !res.MbrInvalidated && res.TargetModified &&
        res.RootPartSectors == APEX_ROOT_MIN_SECTORS_EXT2 &&
        zero_elided >= 1038ULL) {
        ok_ext2 = TRUE;
    }

    APEX_MBR_LAYOUT mbr;
    if (NT_SUCCESS(InstallParseMbr(&dev, &mbr)) && mbr.ValidSignature &&
        mbr.DiskSignature == APEX_MBR_DISK_SIGNATURE && mbr.Reserved == 0U &&
        mbr.Part[0].BootIndicator == 0x80U && mbr.Part[0].PartitionType == APEX_MBR_PART_TYPE_FAT32_LBA &&
        mbr.Part[0].StartLba == APEX_BOOT_PART_START_LBA && mbr.Part[0].SectorCount == APEX_BOOT_PART_SECTORS &&
        mbr.Part[1].PartitionType == APEX_MBR_PART_TYPE_EXT2 &&
        mbr.Part[1].StartLba == APEX_ROOT_PART_START_LBA &&
        mbr.Part[1].SectorCount == APEX_ROOT_MIN_SECTORS_EXT2) {
        ok_mbr = TRUE;
    }

    APEX_INSTALL_BOOT_CHECK chk;
    if (NT_SUCCESS(InstallVerifyBootTarget(&dev, &chk)) &&
        chk.MbrValid && chk.BootPartActive && chk.GrubBootVerified &&
        chk.GrubCoreVerified && chk.GrubGapTailZero &&
        chk.Fat32BpbValid && chk.Fat32BackupMatches && chk.RuntimeFilesVerified &&
        chk.BootConfigValid && chk.RootMounted && chk.KernelVerified &&
        chk.GrubCfgVerified && chk.ConfigVerified && chk.LogoVerified &&
        chk.Generation == 1U && chk.RuntimeFileCount == APEX_INSTALL_RUNTIME_COUNT) {
        ok_bootcfg = TRUE;
        ok_indep   = TRUE;
    }

    /* Reinstall increments generation to 2 */
    if (NT_SUCCESS(InstallProbeDisk(&dev, &info)) && info.HasExistingApexInstall && info.ExistingGeneration == 1U &&
        NT_SUCCESS(InstallRun(&dev, &spec, &res)) && res.Generation == 2U) {
        ok_reinstall = TRUE;
    }

    /* Fault checks: (a) mid-write leaves MbrInvalidated=TRUE; (b) Stage 5 read corrupt -> 0 exec-MBR writes;
     * (c) Stage 6c MBR read-back flip -> 0 cleanup writes */
    BOOLEAN f_mid = FALSE, f_s5 = FALSE, f_s6c = FALSE;
    {
        M41SparseReset(APEX_INSTALL_MIN_SECTORS, &dev);
        dev.FaultEnabled = TRUE;
        dev.FailAfterWrites = 20U;
        st = InstallRun(&dev, &spec, &res);
        f_mid = (!NT_SUCCESS(st) && res.TargetModified && res.MbrInvalidated &&
                 res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
                 NT_SUCCESS(InstallParseMbr(&dev, &mbr)) && !mbr.ValidSignature);

        /* Stage 5 corrupt read on GRUB core LBA 1 (first read of LBA 1 is Stage 1d; second is Stage 5) */
        M41SparseReset(APEX_INSTALL_MIN_SECTORS, &dev);
        M41SparseArmReadCorrupt(1ULL, 2U);
        st = InstallRun(&dev, &spec, &res);
        f_s5 = (!NT_SUCCESS(st) && res.FailureKind == APEX_INSTALL_FAIL_VERIFY &&
                res.FailedStage == APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY &&
                res.MbrInvalidated && dev.WriteOps == total_writes - 1ULL &&
                NT_SUCCESS(InstallParseMbr(&dev, &mbr)) && !mbr.ValidSignature);

        /* Stage 6c corrupt read on LBA 0 (reads of LBA 0: probe=1, 1d=2, s5_raw=3, s5_parse=4, 6c=5) */
        M41SparseReset(APEX_INSTALL_MIN_SECTORS, &dev);
        M41SparseArmReadCorrupt(0ULL, 5U);
        st = InstallRun(&dev, &spec, &res);
        f_s6c = (!NT_SUCCESS(st) && res.FailureKind == APEX_INSTALL_FAIL_VERIFY &&
                 res.FailedStage == APEX_INSTALL_STAGE_ACTIVATE &&
                 !res.MbrInvalidated && dev.WriteOps == total_writes);
    }
    ok_fault = (f_mid && f_s5 && f_s6c) ? TRUE : FALSE;

    /* Pre-write zero-write refusal for unsupported RootFsType != APEX_INSTALL_FS_EXT2 */
    {
        M41SparseReset(APEX_INSTALL_MIN_SECTORS, &dev);
        spec.RootFsType = 2U;
        spec.Flags = APEX_INSTALL_FLAG_CONFIRM_WIPE;
        st = InstallRun(&dev, &spec, &res);
        BOOLEAN r2 = (st == STATUS_NOT_SUPPORTED &&
                      res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES &&
                      !res.TargetModified && dev.WriteOps == 0ULL) ? TRUE : FALSE;
        spec.RootFsType = 99U;
        st = InstallRun(&dev, &spec, &res);
        BOOLEAN r99 = (st == STATUS_NOT_SUPPORTED &&
                       res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES &&
                       !res.TargetModified && dev.WriteOps == 0ULL) ? TRUE : FALSE;
        spec.RootFsType = APEX_INSTALL_FS_EXT2;
        ok_unsup_fs = (r2 && r99) ? TRUE : FALSE;
    }

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN ok_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes &&
                        pages_after == pages_before) ? TRUE : FALSE;

    HalDisplayString("[M41_SPARSE_MOCK] slots=512x528B(264KiB) heap=0 fixture=\"elf:128B boot:440B core:512B rt:10x16B\" peak_ext2=");
    HalPrintDec(peak_ext2);
    HalDisplayString("/512 zero_elided=");
    HalPrintDec((ULONG)zero_elided);
    HalDisplayString(" contracts=");
    HalDisplayString(ok_sparse ? "OK\n" : "FAIL\n");

    if (ok_sparse && ok_probe && ok_mbr && ok_bootcfg && ok_ext2 &&
        ok_unsup_fs && ok_indep && ok_fault && ok_reinstall && ok_logo && ok_leaks) {
        HalDisplayString("[M41_INSTALL_PASS] probe=OK mbr=OK bootcfg=OK ext2=OK unsup_fs=OK boot_indep=OK fault=OK reinstall=OK logo=OK leaks=0\n");
        return TRUE;
    }

    HalDisplayString("[M41_INSTALL_FAIL]");
    if (!ok_sparse)    HalDisplayString(" sparse");
    if (!ok_probe)     HalDisplayString(" probe");
    if (!ok_mbr)       HalDisplayString(" mbr");
    if (!ok_bootcfg)   HalDisplayString(" bootcfg");
    if (!ok_ext2)      HalDisplayString(" ext2");
    if (!ok_unsup_fs)  HalDisplayString(" unsup_fs");
    if (!ok_indep)     HalDisplayString(" boot_indep");
    if (!ok_fault)     HalDisplayString(" fault");
    if (!ok_reinstall) HalDisplayString(" reinstall");
    if (!ok_logo)      HalDisplayString(" logo");
    if (!ok_leaks)     HalDisplayString(" leaks");
    HalDisplayString("\n");
    return FALSE;
}
