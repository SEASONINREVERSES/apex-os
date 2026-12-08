/* ============================================================================
 * Apex OS Milestone 41 (0.4.12) - Host Installation Engine Verification Suite
 * Exercises M41-T01 through M41-T10 with byte-exact pool leak tracking,
 * official Ape X logo verification (1000427698.jpg), independent detached
 * boot verification, and live e2fsck/fsck.exfat checks on installed partitions.
 * ============================================================================ */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "apex_install.h"

/* ============================================================================
 * Byte-Exact Pool Allocator with Leak Tracking
 * ============================================================================ */
typedef struct _ALLOC_HDR {
    size_t   Size;
    uint32_t Tag;
    uint32_t Magic;
} ALLOC_HDR;

#define ALLOC_MAGIC 0xA41157A1U

static size_t g_active_bytes  = 0;
static size_t g_active_allocs = 0;

void *ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    ALLOC_HDR *h = (ALLOC_HDR *)calloc(1, sizeof(ALLOC_HDR) + (size_t)size);
    if (!h) return NULL;
    h->Size  = (size_t)size;
    h->Tag   = (uint32_t)tag;
    h->Magic = ALLOC_MAGIC;
    g_active_bytes += (size_t)size;
    g_active_allocs++;
    return (void *)(h + 1);
}

void ExFreePoolWithTag(void *ptr, ULONG tag) {
    (void)tag;
    if (!ptr) return;
    ALLOC_HDR *h = ((ALLOC_HDR *)ptr) - 1;
    if (h->Magic != ALLOC_MAGIC) {
        fprintf(stderr, "[M41_FATAL] Corrupt pool header!\n");
        abort();
    }
    h->Magic = 0U;
    g_active_bytes -= h->Size;
    g_active_allocs--;
    free(h);
}

/* ============================================================================
 * Test Accounting
 * ============================================================================ */
static int g_pass = 0;
static int g_fail = 0;

#define M41_CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "[M41_FAIL] %s (line %d)\n", (msg), __LINE__); } \
} while (0)

/* ============================================================================
 * In-Memory Disk Backing Store
 * ============================================================================ */
typedef struct _MEM_DISK {
    uint8_t *Data;
    uint64_t SectorCount;
} MEM_DISK;

static NTSTATUS mem_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    MEM_DISK *m = (MEM_DISK *)dev->Context;
    if (!m || lba + count > m->SectorCount) return STATUS_INVALID_PARAMETER;
    memcpy(buf, m->Data + (size_t)(lba * dev->SectorSize), (size_t)count * dev->SectorSize);
    dev->ReadOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS mem_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    MEM_DISK *m = (MEM_DISK *)dev->Context;
    if (!m || lba + count > m->SectorCount) return STATUS_INVALID_PARAMETER;
    if (dev->FaultEnabled) {
        if (dev->FailAfterWrites == 0U) return STATUS_DATA_ERROR;
        dev->FailAfterWrites--;
    }
    memcpy(m->Data + (size_t)(lba * dev->SectorSize), buf, (size_t)count * dev->SectorSize);
    dev->WriteOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS mem_flush(APEX_BLOCK_DEV *dev) {
    dev->FlushOps++;
    return STATUS_SUCCESS;
}

static void init_mem_bdev(APEX_BLOCK_DEV *bdev, MEM_DISK *md, uint8_t *buf, uint64_t sectors) {
    memset(bdev, 0, sizeof(*bdev));
    md->Data = buf;
    md->SectorCount = sectors;
    bdev->SectorCount  = sectors;
    bdev->SectorSize   = 512U;
    bdev->Context      = md;
    bdev->ReadSectors  = mem_read;
    bdev->WriteSectors = mem_write;
    bdev->Flush        = mem_flush;
}

/* ============================================================================
 * Logo Pixel Audit Helper
 * ============================================================================ */
typedef struct _LOGO_AUDIT {
    uint32_t Pixels;
    uint32_t Green;
    uint32_t Black;
    uint32_t White;
    uint32_t Blend;
} LOGO_AUDIT;

static void audit_logo_plot(void *ctx, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t rgb) {
    (void)x; (void)y;
    LOGO_AUDIT *a = (LOGO_AUDIT *)ctx;
    uint32_t n = w * h;
    a->Pixels += n;
    if (rgb == 0x0010713BU) a->Green += n;
    else if (rgb == 0x00000000U) a->Black += n;
    else if (rgb == 0x00FFFFFFU) a->White += n;
    else if (rgb == 0x0088B89DU) a->Blend += n;
}

static int tool_available(const char *name) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "command -v %s >/dev/null 2>&1", name);
    return (system(cmd) == 0);
}

static int dump_slice_and_check(const char *path, const uint8_t *disk,
                                uint32_t start_lba, uint32_t sectors, const char *checker_fmt) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t len = (size_t)sectors * 512U;
    size_t wr = fwrite(disk + (size_t)start_lba * 512U, 1, len, f);
    fclose(f);
    if (wr != len) return -1;
    char cmd[256];
    snprintf(cmd, sizeof(cmd), checker_fmt, path);
    int rc = system(cmd);
    remove(path);
    return rc;
}

/* ============================================================================
 * Main M41-T01..T10 Test Runner
 * ============================================================================ */
int main(void) {
    int has_e2fsck = tool_available("e2fsck");
    int has_fsck_exfat = tool_available("fsck.exfat");

    /* --------------------------------------------------------------------
     * Official Ape X Installer Logo Verification (1000427698.jpg)
     * -------------------------------------------------------------------- */
    LOGO_AUDIT la = {0U, 0U, 0U, 0U, 0U};
    uint32_t px = ApexInstallerLogoRender(0, 0, 1U, audit_logo_plot, &la);
    M41_CHECK(px == 128U * 128U && la.Pixels == 128U * 128U,
              "M41-T05: official Ape X installer logo decodes 128x128 (16384 pixels)");
    M41_CHECK(la.Green > 5000U && la.Black > 4000U && la.White > 2000U,
              "M41-T05: official Ape X logo preserves #10713B green / #000000 black / #FFFFFF chimp+wordmark");
    M41_CHECK(ApexInstallerLogoChecksum() == APEX_INSTALLER_LOGO_FNV1A,
              "M41-T05: official Ape X logo FNV-1a checksum matches constant");

    /* --------------------------------------------------------------------
     * M41-T01 & M41-T08: Disk Probe, Capacity, Read-Only & Wipe Safety Gate
     * -------------------------------------------------------------------- */
    const size_t disk_bytes = 8U * 1024U * 1024U; /* 8 MiB target disk */
    uint8_t *disk = (uint8_t *)calloc(1, disk_bytes);
    M41_CHECK(disk != NULL, "M41: allocate 8 MiB target disk");

    MEM_DISK md;
    APEX_BLOCK_DEV bdev;
    init_mem_bdev(&bdev, &md, disk, disk_bytes / 512U);

    APEX_INSTALL_DISK_INFO dinfo;
    M41_CHECK(NT_SUCCESS(InstallProbeDisk(&bdev, &dinfo)) &&
              dinfo.SectorCount == disk_bytes / 512U &&
              dinfo.TotalBytes == disk_bytes &&
              !dinfo.HasExistingMbr && !dinfo.HasExistingApexInstall,
              "M41-T01: InstallProbeDisk reports clean 8 MiB blank disk");

    /* Too-small disk rejected */
    APEX_BLOCK_DEV tiny_bdev = bdev;
    tiny_bdev.SectorCount = 1024ULL; /* 512 KiB < 4 MiB minimum */
    APEX_INSTALL_SPEC spec;
    memset(&spec, 0, sizeof(spec));
    spec.RootFsType = APEX_INSTALL_FS_EXT2;
    spec.Flags      = APEX_INSTALL_FLAG_CONFIRM_WIPE;
    spec.Hostname   = "APEX-NODE01";
    APEX_INSTALL_RESULT res;
    M41_CHECK(InstallRun(&tiny_bdev, &spec, &res) == STATUS_DISK_FULL,
              "M41-T01: undersized target disk rejected with STATUS_DISK_FULL");

    /* Read-only disk rejected */
    APEX_BLOCK_DEV ro_bdev = bdev;
    ro_bdev.ReadOnly = TRUE;
    M41_CHECK(InstallRun(&ro_bdev, &spec, &res) == STATUS_MEDIA_WRITE_PROTECTED,
              "M41-T01: read-only target disk rejected");

    /* Unconfirmed destructive wipe rejected */
    spec.Flags = 0U;
    M41_CHECK(InstallRun(&bdev, &spec, &res) == STATUS_ACCESS_DENIED &&
              bdev.WriteOps == 0ULL,
              "M41-T08: unconfirmed overwrite refused with zero disk writes");

    /* --------------------------------------------------------------------
     * M41-T02, T03, T04, T05, T06: Full ext2 Install & Independent Boot
     * -------------------------------------------------------------------- */
    spec.Flags = APEX_INSTALL_FLAG_CONFIRM_WIPE;
    M41_CHECK(NT_SUCCESS(InstallRun(&bdev, &spec, &res)) &&
              res.State == APEX_INSTALL_STATE_COMPLETE &&
              res.Generation == 1U && res.FilesDeployed == 4U &&
              res.LogoFnv1a == APEX_INSTALLER_LOGO_FNV1A,
              "M41-T04/T05: full MBR + FAT32 boot + ext2 root installation succeeds");

    APEX_MBR_LAYOUT mbr;
    M41_CHECK(NT_SUCCESS(InstallParseMbr(&bdev, &mbr)) &&
              mbr.ValidSignature &&
              mbr.Part[0].BootIndicator == 0x80U &&
              mbr.Part[0].PartitionType == APEX_MBR_PART_TYPE_FAT32_LBA &&
              mbr.Part[0].StartLba == APEX_BOOT_PART_START_LBA &&
              mbr.Part[1].PartitionType == APEX_MBR_PART_TYPE_EXT2 &&
              mbr.Part[1].StartLba == APEX_ROOT_PART_START_LBA &&
              mbr.Part[0].StartLba + mbr.Part[0].SectorCount <= mbr.Part[1].StartLba,
              "M41-T02: MBR partition table valid, aligned, non-overlapping, bootable");

    /* Detached target disk boot verification (zero install media context) */
    MEM_DISK boot_md;
    APEX_BLOCK_DEV boot_bdev;
    init_mem_bdev(&boot_bdev, &boot_md, disk, disk_bytes / 512U);
    APEX_INSTALL_BOOT_CHECK chk;
    M41_CHECK(NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &chk)) &&
              chk.MbrValid && chk.BootPartActive && chk.BootConfigValid &&
              chk.RootMounted && chk.KernelVerified && chk.ConfigVerified &&
              chk.LogoVerified && chk.Generation == 1U &&
              strcmp(chk.Hostname, "APEX-NODE01") == 0,
              "M41-T03/T06: independent detached boot target verifies MBR, BootConfig, kernel, config & Ape X logo");

    if (has_e2fsck) {
        int rc = dump_slice_and_check("build/host/m41_part2_ext2.img", disk,
                                      mbr.Part[1].StartLba, mbr.Part[1].SectorCount,
                                      "e2fsck -fn \"%s\" >/dev/null 2>&1");
        M41_CHECK(rc == 0, "M41-T04: installed Partition 2 ext2 passes e2fsck -fn");
    }

    /* --------------------------------------------------------------------
     * M41-T07: Post-Install Persistence Across Simulated Reboot
     * -------------------------------------------------------------------- */
    {
        MEM_DISK pmd;
        APEX_BLOCK_DEV pbdev;
        init_mem_bdev(&pbdev, &pmd, disk + (size_t)mbr.Part[1].StartLba * 512U, mbr.Part[1].SectorCount);
        EXT2_VOLUME pvol;
        M41_CHECK(NT_SUCCESS(Ext2Mount(&pvol, &pbdev, FALSE)), "M41-T07: mount installed ext2 partition RW");
        uint32_t uino = 0U, nw = 0U, nr = 0U;
        static const char udata[] = "USER_PERSIST_OK_M41";
        M41_CHECK(NT_SUCCESS(Ext2CreateFile(&pvol, "/apex/etc/user.cfg", 0644U, &uino)) &&
                  NT_SUCCESS(Ext2Write(&pvol, uino, 0ULL, udata, 19U, &nw)) && nw == 19U &&
                  NT_SUCCESS(Ext2Unmount(&pvol)),
                  "M41-T07: write user persistence file and unmount cleanly");

        /* Fresh remount after simulated reboot */
        M41_CHECK(NT_SUCCESS(Ext2Mount(&pvol, &pbdev, TRUE)), "M41-T07: remount after reboot");
        char rbuf[32];
        memset(rbuf, 0, sizeof(rbuf));
        M41_CHECK(NT_SUCCESS(Ext2Lookup(&pvol, "/apex/etc/user.cfg", &uino)) &&
                  NT_SUCCESS(Ext2Read(&pvol, uino, 0ULL, rbuf, 19U, &nr)) &&
                  nr == 19U && memcmp(rbuf, udata, 19U) == 0 &&
                  NT_SUCCESS(Ext2Unmount(&pvol)),
                  "M41-T07: user file persists byte-for-byte after reboot");
        M41_CHECK(NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &chk)),
                  "M41-T07: boot target remains valid after post-install user writes");
    }

    /* --------------------------------------------------------------------
     * M41-T10: Clean Reinstall / Upgrade Idempotency (Generation 1 -> 2)
     * -------------------------------------------------------------------- */
    spec.Hostname = "APEX-NODE02";
    M41_CHECK(NT_SUCCESS(InstallProbeDisk(&bdev, &dinfo)) &&
              dinfo.HasExistingApexInstall && dinfo.ExistingGeneration == 1U,
              "M41-T10: probe detects existing Apex OS Generation 1");
    M41_CHECK(NT_SUCCESS(InstallRun(&bdev, &spec, &res)) && res.Generation == 2U,
              "M41-T10: clean reinstall increments Generation 1 -> 2");
    M41_CHECK(NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &chk)) &&
              chk.Generation == 2U && strcmp(chk.Hostname, "APEX-NODE02") == 0,
              "M41-T10: Generation 2 verifies independently with updated hostname");

    /* --------------------------------------------------------------------
     * Optional exFAT Data Partition Install (M40 Gate Respected + fsck.exfat)
     * -------------------------------------------------------------------- */
    {
        APEX_INSTALL_SPEC ex_spec;
        memset(&ex_spec, 0, sizeof(ex_spec));
        ex_spec.RootFsType = APEX_INSTALL_FS_EXFAT;
        ex_spec.Flags      = APEX_INSTALL_FLAG_CONFIRM_WIPE;
        ex_spec.Hostname   = "APEX-EXFAT";
        M41_CHECK(InstallRun(&bdev, &ex_spec, &res) == STATUS_MEDIA_WRITE_PROTECTED,
                  "M41-T04: optional exFAT install respects unresolved M40 license gate");

        ex_spec.Flags = APEX_INSTALL_FLAG_CONFIRM_WIPE | APEX_INSTALL_FLAG_EXFAT_QUAL;
        M41_CHECK(NT_SUCCESS(InstallRun(&bdev, &ex_spec, &res)) &&
                  res.RootFsType == APEX_INSTALL_FS_EXFAT && res.Generation == 3U,
                  "M41-T04: optional exFAT install succeeds under qualification flag");
        M41_CHECK(NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &chk)) &&
                  chk.RootFsType == APEX_INSTALL_FS_EXFAT && chk.LogoVerified,
                  "M41-T06: independent boot verification succeeds on FAT32+exFAT layout");
        if (has_fsck_exfat) {
            APEX_MBR_LAYOUT ex_mbr;
            M41_CHECK(NT_SUCCESS(InstallParseMbr(&bdev, &ex_mbr)), "M41-T04: parse exFAT MBR");
            int rc = dump_slice_and_check("build/host/m41_part2_exfat.img", disk,
                                          ex_mbr.Part[1].StartLba, ex_mbr.Part[1].SectorCount,
                                          "fsck.exfat -n \"%s\" >/dev/null 2>&1");
            M41_CHECK(rc == 0, "M41-T04: installed Partition 2 exFAT passes fsck.exfat -n");
        }
    }

    /* --------------------------------------------------------------------
     * M41-T09: Fault Injection Mid-Install -> Non-Bootable, Zero Leaks
     * -------------------------------------------------------------------- */
    bdev.FaultEnabled    = TRUE;
    bdev.FailAfterWrites = 6U;
    NTSTATUS st_flt = InstallRun(&bdev, &spec, &res);
    bdev.FaultEnabled = FALSE;
    M41_CHECK(!NT_SUCCESS(st_flt) && res.State == APEX_INSTALL_STATE_FAILED,
              "M41-T09: injected I/O fault fails install cleanly");
    M41_CHECK(NT_SUCCESS(InstallParseMbr(&bdev, &mbr)) && mbr.Part[0].BootIndicator == 0x00U,
              "M41-T09: failed install NEVER marks Partition 1 active/bootable");
    M41_CHECK(!NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &chk)),
              "M41-T09: interrupted install disk rejected by boot target verifier");

    free(disk);

    M41_CHECK(g_active_bytes == 0 && g_active_allocs == 0,
              "M41: zero leaked pool bytes and zero active allocations");

    if (g_fail == 0) {
        printf("[HOST_M41TEST] PASS (%d/%d M41-T01..T10 checks passed, e2fsck=%s fsck_exfat=%s, logo=0x%08X, leaks=0)\n",
               g_pass, g_pass,
               has_e2fsck ? "YES" : "SKIP_OFFLINE",
               has_fsck_exfat ? "YES" : "SKIP_OFFLINE",
               ApexInstallerLogoChecksum());
        return 0;
    } else {
        fprintf(stderr, "[HOST_M41TEST] FAIL (%d passed, %d failed)\n", g_pass, g_fail);
        return 1;
    }
}
