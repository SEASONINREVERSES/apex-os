/* ============================================================================
 * Apex OS Milestone 41/44 - Kernel-Mode Installation Engine Self-Test
 * Runs during APEX_BOOT_TEST regression boot and via 'm41-test' serial command.
 * Emits: [M41_INSTALL_PASS] probe=OK mbr=OK bootcfg=OK ext2=OK exfat_opt=OK boot_indep=OK fault=OK reinstall=OK logo=OK leaks=0
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_drv.h"
#include "apex_install.h"

#define M41_RAM_TAG    0x5231344DU /* 'M41R' */
#define M41_RAM_BYTES  (1024U * 1024U)      /* 1 MiB static BSS target disk */

uint8_t g_m41_ram_disk[M41_RAM_BYTES];
#define M41_SECTOR_SZ  512U

/* Clearly labeled TEST-ONLY synthetic ELF fixture (production has no stub fallback) */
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
    'E', '_', 'M', '4', '4', '_', '0', '3'
};

static NTSTATUS m41_ram_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    const uint8_t *src = base + (SIZE_T)(lba * M41_SECTOR_SZ);
    uint8_t *dst = (uint8_t *)buf;
    SIZE_T n = (SIZE_T)count * M41_SECTOR_SZ;
    for (SIZE_T i = 0; i < n; ++i) dst[i] = src[i];
    dev->ReadOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS m41_ram_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    if (dev->FaultEnabled) {
        if (dev->FailAfterWrites == 0U) return STATUS_DATA_ERROR;
        dev->FailAfterWrites--;
    }
    uint8_t *dst = base + (SIZE_T)(lba * M41_SECTOR_SZ);
    const uint8_t *src = (const uint8_t *)buf;
    SIZE_T n = (SIZE_T)count * M41_SECTOR_SZ;
    for (SIZE_T i = 0; i < n; ++i) dst[i] = src[i];
    dev->WriteOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS m41_ram_flush(APEX_BLOCK_DEV *dev) {
    dev->FlushOps++;
    return STATUS_SUCCESS;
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

BOOLEAN M41RunKernelSelfTest(void) {
    HalDisplayString("[M41] Running installation engine & target verification self-test...\n");
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    BOOLEAN ok_probe = FALSE, ok_mbr = FALSE, ok_bootcfg = FALSE, ok_ext2 = FALSE;
    BOOLEAN ok_exfat_opt = FALSE, ok_indep = FALSE, ok_fault = FALSE, ok_reinstall = FALSE;
    BOOLEAN ok_logo = FALSE;

    /* Verify embedded Ape X installer logo (1000427698.jpg) */
    M41_LOGO_CNT lc = {0U, 0U, 0U, 0U};
    uint32_t rendered = ApexInstallerLogoRender(0, 0, 1U, m41_logo_plot, &lc);
    if (rendered == 128U * 128U && lc.Pixels == 128U * 128U &&
        lc.Green > 5000U && lc.Black > 4000U && lc.White > 2000U &&
        ApexInstallerLogoChecksum() == APEX_INSTALLER_LOGO_FNV1A) {
        ok_logo = TRUE;
    }

    uint8_t *ram = g_m41_ram_disk;
    for (SIZE_T i = 0; i < M41_RAM_BYTES; ++i) ram[i] = 0U;

    APEX_BLOCK_DEV bdev;
    bdev.SectorCount     = M41_RAM_BYTES / M41_SECTOR_SZ;
    bdev.SectorSize      = M41_SECTOR_SZ;
    bdev.ReadOnly        = FALSE;
    bdev.Context         = ram;
    bdev.ReadSectors     = m41_ram_read;
    bdev.WriteSectors    = m41_ram_write;
    bdev.Flush           = m41_ram_flush;
    bdev.ReadOps         = 0ULL;
    bdev.WriteOps        = 0ULL;
    bdev.FlushOps        = 0ULL;
    bdev.FaultEnabled    = FALSE;
    bdev.FailAfterWrites = 0U;

    /* 1. Probe blank disk, confirm unconfirmed wipe AND NULL kernel are refused with 0 writes */
    APEX_INSTALL_DISK_INFO dinfo;
    APEX_INSTALL_SPEC spec;
    spec.RootFsType          = APEX_INSTALL_FS_EXT2;
    spec.Flags               = 0U; /* missing CONFIRM_WIPE */
    spec.Hostname            = "APEX-M41";
    spec.KernelImage         = NULL;
    spec.KernelSize          = 0U;
    spec.ExpectedKernelFnv1a = 0U;
    spec.ProgressCb          = NULL;
    spec.ProgressCtx         = NULL;

    APEX_INSTALL_RESULT res;
    NTSTATUS st_unconf = InstallRun(&bdev, &spec, &res);
    spec.Flags = APEX_INSTALL_FLAG_CONFIRM_WIPE;
    NTSTATUS st_nokern = InstallRun(&bdev, &spec, &res);
    if (NT_SUCCESS(InstallProbeDisk(&bdev, &dinfo)) &&
        dinfo.SectorCount == bdev.SectorCount && !dinfo.HasExistingMbr &&
        st_unconf == STATUS_ACCESS_DENIED &&
        st_nokern == STATUS_INVALID_PARAMETER &&
        res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES &&
        bdev.WriteOps == 0ULL) {
        ok_probe = TRUE;
    }

    /* 2. Zero-hash refusal check + full ext2 installation with explicit test ELF payload */
    spec.KernelImage         = k_M41TestElfFixture;
    spec.KernelSize          = (uint32_t)sizeof(k_M41TestElfFixture);
    spec.ExpectedKernelFnv1a = 0U;
    NTSTATUS st_nohash = InstallRun(&bdev, &spec, &res);
    if (st_nohash != STATUS_INVALID_PARAMETER || bdev.WriteOps != 0ULL) {
        ok_probe = FALSE;
    }
    spec.ExpectedKernelFnv1a = InstallFnv1a32(k_M41TestElfFixture, (uint32_t)sizeof(k_M41TestElfFixture));
    if (ok_probe && NT_SUCCESS(InstallRun(&bdev, &spec, &res)) &&
        res.State == APEX_INSTALL_STATE_COMPLETE && res.Generation == 1U &&
        res.FilesDeployed == 4U && res.FailureKind == APEX_INSTALL_FAIL_NONE) {
        ok_ext2 = TRUE;
        APEX_MBR_LAYOUT mbr;
        if (NT_SUCCESS(InstallParseMbr(&bdev, &mbr)) && mbr.ValidSignature &&
            mbr.Part[0].BootIndicator == 0x80U &&
            mbr.Part[0].PartitionType == APEX_MBR_PART_TYPE_FAT32_LBA &&
            mbr.Part[1].PartitionType == APEX_MBR_PART_TYPE_EXT2) {
            ok_mbr = TRUE;
        }
        APEX_INSTALL_BOOT_CHECK chk;
        if (NT_SUCCESS(InstallVerifyBootTarget(&bdev, &chk)) &&
            chk.MbrValid && chk.BootPartActive && chk.BootConfigValid &&
            chk.RootMounted && chk.KernelVerified && chk.ConfigVerified &&
            chk.LogoVerified && chk.Generation == 1U) {
            ok_bootcfg = TRUE;
            ok_indep   = TRUE;
        }
    }

    /* 3. Reinstall idempotency (Generation 1 -> 2) */
    if (ok_indep && NT_SUCCESS(InstallRun(&bdev, &spec, &res)) && res.Generation == 2U) {
        APEX_INSTALL_BOOT_CHECK chk2;
        if (NT_SUCCESS(InstallVerifyBootTarget(&bdev, &chk2)) && chk2.Generation == 2U) {
            ok_reinstall = TRUE;
        }
    }

    /* 4. Optional exFAT (Experimental) data volume install (gate resolved = 1U) */
    if (ok_reinstall) {
        APEX_INSTALL_SPEC ex_spec;
        ex_spec.RootFsType          = APEX_INSTALL_FS_EXFAT;
        ex_spec.Flags               = 0U;
        ex_spec.Hostname            = "APEX-EXFAT";
        ex_spec.KernelImage         = k_M41TestElfFixture;
        ex_spec.KernelSize          = (uint32_t)sizeof(k_M41TestElfFixture);
        ex_spec.ExpectedKernelFnv1a = InstallFnv1a32(k_M41TestElfFixture, (uint32_t)sizeof(k_M41TestElfFixture));
        ex_spec.ProgressCb          = NULL;
        ex_spec.ProgressCtx         = NULL;
        NTSTATUS st_unconf = InstallRun(&bdev, &ex_spec, &res);

        ex_spec.Flags = APEX_INSTALL_FLAG_CONFIRM_WIPE;
        APEX_INSTALL_BOOT_CHECK ex_chk;
        if (EXFAT_LICENSE_GATE_RESOLVED == 1U &&
            st_unconf == STATUS_ACCESS_DENIED &&
            res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES &&
            NT_SUCCESS(InstallRun(&bdev, &ex_spec, &res)) &&
            NT_SUCCESS(InstallVerifyBootTarget(&bdev, &ex_chk)) &&
            ex_chk.RootFsType == APEX_INSTALL_FS_EXFAT && ex_chk.LogoVerified) {
            ok_exfat_opt = TRUE;
        }
    }

    /* 5. Fault-injection mid-install leaves disk NON-bootable with truthful FailureKind */
    if (ok_exfat_opt) {
        bdev.FaultEnabled    = TRUE;
        bdev.FailAfterWrites = 6U;
        NTSTATUS st_flt = InstallRun(&bdev, &spec, &res);
        bdev.FaultEnabled = FALSE;
        APEX_MBR_LAYOUT mbr_f;
        APEX_INSTALL_BOOT_CHECK chk_f;
        if (!NT_SUCCESS(st_flt) && res.State == APEX_INSTALL_STATE_FAILED &&
            res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES && res.TargetModified &&
            NT_SUCCESS(InstallParseMbr(&bdev, &mbr_f)) &&
            mbr_f.Part[0].BootIndicator == 0x00U &&
            !NT_SUCCESS(InstallVerifyBootTarget(&bdev, &chk_f))) {
            ok_fault = TRUE;
        }
    }

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN no_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                       (pages_after == pages_before);

    BOOLEAN all_ok = (ok_probe && ok_mbr && ok_bootcfg && ok_ext2 &&
                      ok_exfat_opt && ok_indep && ok_fault &&
                      ok_reinstall && ok_logo && no_leaks);
    if (all_ok) {
        HalDisplayString("[M41_INSTALL_PASS] probe=OK mbr=OK bootcfg=OK ext2=OK exfat_opt=OK boot_indep=OK fault=OK reinstall=OK logo=OK leaks=0\n");
    } else {
        HalDisplayString("[M41_INSTALL_FAIL] self-test failed\n");
    }
    return all_ok;
}
