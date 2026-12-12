/* ============================================================================
 * Apex OS Milestone 41/44 - Host Installation Engine Verification Suite
 * Exercises M41-T01..T10 + M44-03/M44-05 payload & safety negative tests:
 *   - Explicit real-size (512 KiB) ELF payload chunked verification (no 4 KiB cap)
 *   - Missing / zero-len / non-ELF / hash-mismatch payload refused with 0 writes
 *   - Corrupt on-disk kernel detected by InstallVerifyBootTarget
 *   - Flush failure propagation & MBR 32-bit LBA ceiling validation
 *   - Monotonic real stage progress callbacks
 *   - Byte-exact pool leak tracking + e2fsck / fsck.exfat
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
 * In-Memory Disk Backing Store (with write + flush fault injection)
 * ============================================================================ */
typedef struct _MEM_DISK {
    uint8_t *Data;
    uint64_t SectorCount;
    BOOLEAN  FailFlush;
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
    MEM_DISK *m = (MEM_DISK *)dev->Context;
    dev->FlushOps++;
    if (m && m->FailFlush) return STATUS_DATA_ERROR;
    return STATUS_SUCCESS;
}

static void init_mem_bdev(APEX_BLOCK_DEV *bdev, MEM_DISK *md, uint8_t *buf, uint64_t sectors) {
    memset(bdev, 0, sizeof(*bdev));
    md->Data        = buf;
    md->SectorCount = sectors;
    md->FailFlush   = FALSE;
    bdev->SectorCount  = sectors;
    bdev->SectorSize   = 512U;
    bdev->Context      = md;
    bdev->ReadSectors  = mem_read;
    bdev->WriteSectors = mem_write;
    bdev->Flush        = mem_flush;
}

/* ============================================================================
 * Progress Callback Tracker
 * ============================================================================ */
typedef struct _PROG_TRACK {
    uint32_t Calls;
    uint32_t LastPct;
    BOOLEAN  Monotonic;
} PROG_TRACK;

static void track_progress(void *vctx, APEX_INSTALL_STAGE stage, uint32_t pct, const char *detail) {
    (void)stage;
    (void)detail;
    PROG_TRACK *pt = (PROG_TRACK *)vctx;
    if (pt->Calls > 0U && pct < pt->LastPct) pt->Monotonic = FALSE;
    pt->LastPct = pct;
    pt->Calls++;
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
 * Main M41 + M44-03/05 Test Runner
 * ============================================================================ */
int main(void) {
    int has_e2fsck = tool_available("e2fsck");
    int has_fsck_exfat = tool_available("fsck.exfat");

    /* Build a clearly labeled 512 KiB synthetic ELF test payload (>480 KiB real kernel size) */
    const uint32_t big_krnl_sz = 512U * 1024U;
    uint8_t *big_krnl = (uint8_t *)malloc(big_krnl_sz);
    M41_CHECK(big_krnl != NULL, "M44-03: allocate 512 KiB test ELF payload");
    memset(big_krnl, 0, 64U);
    big_krnl[0] = 0x7FU; big_krnl[1] = 'E'; big_krnl[2] = 'L'; big_krnl[3] = 'F';
    big_krnl[4] = 2U;    big_krnl[5] = 1U;  big_krnl[6] = 1U;  big_krnl[7] = 0U;
    big_krnl[16] = 2U;   big_krnl[18] = 0x3EU; big_krnl[20] = 1U; big_krnl[52] = 64U;
    for (uint32_t i = 64U; i < big_krnl_sz; ++i) {
        big_krnl[i] = (uint8_t)((i * 37U + 13U) & 0xFFU);
    }
    uint32_t big_krnl_fnv = InstallFnv1a32(big_krnl, big_krnl_sz);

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
     * M41-T01, M41-T08, M44-03, M44-05: Pre-Write Validation & Safety Gates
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

    APEX_INSTALL_SPEC spec;
    memset(&spec, 0, sizeof(spec));
    spec.RootFsType          = APEX_INSTALL_FS_EXT2;
    spec.Flags               = APEX_INSTALL_FLAG_CONFIRM_WIPE;
    spec.Hostname            = "APEX-NODE01";
    spec.KernelImage         = big_krnl;
    spec.KernelSize          = big_krnl_sz;
    spec.ExpectedKernelFnv1a = big_krnl_fnv;
    APEX_INSTALL_RESULT res;

    /* Too-small disk rejected */
    APEX_BLOCK_DEV tiny_bdev = bdev;
    tiny_bdev.SectorCount = 1024ULL;
    M41_CHECK(InstallRun(&tiny_bdev, &spec, &res) == STATUS_DISK_FULL &&
              res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES && !res.TargetModified,
              "M41-T01: undersized target disk rejected before writes");

    /* Oversized >32-bit MBR LBA disk rejected */
    APEX_BLOCK_DEV huge_bdev = bdev;
    huge_bdev.SectorCount = APEX_INSTALL_MAX_SECTORS_MBR + 1ULL;
    M41_CHECK(InstallRun(&huge_bdev, &spec, &res) == STATUS_INVALID_PARAMETER &&
              res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES && !res.TargetModified,
              "M44-05: >32-bit MBR LBA disk rejected before writes");

    /* Read-only disk rejected */
    APEX_BLOCK_DEV ro_bdev = bdev;
    ro_bdev.ReadOnly = TRUE;
    M41_CHECK(InstallRun(&ro_bdev, &spec, &res) == STATUS_MEDIA_WRITE_PROTECTED &&
              res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES,
              "M41-T01: read-only target disk rejected before writes");

    /* Unconfirmed destructive wipe rejected with 0 writes */
    spec.Flags = 0U;
    M41_CHECK(InstallRun(&bdev, &spec, &res) == STATUS_ACCESS_DENIED &&
              bdev.WriteOps == 0ULL && res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES,
              "M41-T08: unconfirmed overwrite refused with zero disk writes");

    /* M44-03 Negative: NULL kernel refused with 0 writes (no stub fallback!) */
    spec.Flags = APEX_INSTALL_FLAG_CONFIRM_WIPE;
    spec.KernelImage = NULL;
    spec.KernelSize  = 0U;
    spec.ExpectedKernelFnv1a = 0U;
    M41_CHECK(InstallRun(&bdev, &spec, &res) == STATUS_INVALID_PARAMETER &&
              bdev.WriteOps == 0ULL && res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES,
              "M44-03: NULL kernel payload refused with zero writes (no stub fallback)");

    /* M44-03 Negative: Non-ELF / bad magic payload refused with 0 writes */
    uint8_t bad_magic[128];
    memset(bad_magic, 0x41, sizeof(bad_magic));
    spec.KernelImage = bad_magic;
    spec.KernelSize  = sizeof(bad_magic);
    M41_CHECK(InstallRun(&bdev, &spec, &res) == STATUS_INVALID_PARAMETER &&
              bdev.WriteOps == 0ULL && res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES,
              "M44-03: non-ELF payload refused with zero writes");

    /* M44-03b Negative: Wrong-arch ELF header (non-x86_64) refused with 0 writes */
    uint8_t bad_arch_elf[128];
    memcpy(bad_arch_elf, big_krnl, sizeof(bad_arch_elf));
    bad_arch_elf[18] = 0xB7U; /* EM_AARCH64 != EM_X86_64 */
    spec.KernelImage         = bad_arch_elf;
    spec.KernelSize          = sizeof(bad_arch_elf);
    spec.ExpectedKernelFnv1a = InstallFnv1a32(bad_arch_elf, sizeof(bad_arch_elf));
    M41_CHECK(InstallRun(&bdev, &spec, &res) == STATUS_INVALID_PARAMETER &&
              bdev.WriteOps == 0ULL && res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES,
              "M44-03b: non-x86_64 ELF64 payload refused with zero writes");

    /* M44-03b Negative: Zero ExpectedKernelFnv1a refused with 0 writes (no silent skip) */
    spec.KernelImage         = big_krnl;
    spec.KernelSize          = big_krnl_sz;
    spec.ExpectedKernelFnv1a = 0U;
    M41_CHECK(InstallRun(&bdev, &spec, &res) == STATUS_INVALID_PARAMETER &&
              bdev.WriteOps == 0ULL && res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES,
              "M44-03b: zero ExpectedKernelFnv1a refused before writes");

    /* M44-03 Negative: Corrupted payload (hash mismatch) refused with 0 writes */
    spec.ExpectedKernelFnv1a = big_krnl_fnv ^ 0x12345678U;
    M41_CHECK(InstallRun(&bdev, &spec, &res) == STATUS_DATA_ERROR &&
              bdev.WriteOps == 0ULL && res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES,
              "M44-03: corrupted payload hash mismatch refused before writes");

    /* --------------------------------------------------------------------
     * M41-T02..T06 + M44-03: Full 512 KiB Payload ext2 Install & Chunked Verify
     * -------------------------------------------------------------------- */
    PROG_TRACK pt = {0U, 0U, TRUE};
    spec.ExpectedKernelFnv1a = big_krnl_fnv;
    spec.ProgressCb          = track_progress;
    spec.ProgressCtx         = &pt;

    M41_CHECK(NT_SUCCESS(InstallRun(&bdev, &spec, &res)) &&
              res.State == APEX_INSTALL_STATE_COMPLETE &&
              res.FailureKind == APEX_INSTALL_FAIL_NONE &&
              res.Generation == 1U && res.FilesDeployed == 4U &&
              res.KernelFnv1a == big_krnl_fnv &&
              res.LogoFnv1a == APEX_INSTALLER_LOGO_FNV1A,
              "M44-03: full 512 KiB ELF payload MBR + FAT32 boot + ext2 install succeeds");
    M41_CHECK(pt.Calls >= 6U && pt.Monotonic && pt.LastPct == 92U,
              "M44-05: real monotonic stage progress callbacks fired across all install stages");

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

    /* Full chunked target content verification on 512 KiB kernel (>4096 B old cap) */
    MEM_DISK boot_md;
    APEX_BLOCK_DEV boot_bdev;
    init_mem_bdev(&boot_bdev, &boot_md, disk, disk_bytes / 512U);
    APEX_INSTALL_BOOT_CHECK chk;
    M41_CHECK(NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &chk)) &&
              chk.MbrValid && chk.BootPartActive && chk.BootConfigValid &&
              chk.RootMounted && chk.KernelVerified && chk.ConfigVerified &&
              chk.LogoVerified && chk.Generation == 1U &&
              strcmp(chk.Hostname, "APEX-NODE01") == 0,
              "M44-03: chunked InstallVerifyBootTarget verifies full 512 KiB kernel, config & logo");

    if (has_e2fsck) {
        int rc = dump_slice_and_check("build/host/m41_part2_ext2.img", disk,
                                      mbr.Part[1].StartLba, mbr.Part[1].SectorCount,
                                      "e2fsck -fn \"%s\" >/dev/null 2>&1");
        M41_CHECK(rc == 0, "M41-T04: installed Partition 2 ext2 passes e2fsck -fn");
    }

    /* M44-03 Negative: Flip 1 byte near the END of the 512 KiB installed kernel -> verify catches it */
    {
        MEM_DISK cmd;
        APEX_BLOCK_DEV cbdev;
        init_mem_bdev(&cbdev, &cmd, disk + (size_t)mbr.Part[1].StartLba * 512U, mbr.Part[1].SectorCount);
        EXT2_VOLUME cvol;
        uint32_t kino = 0U, nw = 0U;
        uint8_t flipped = (uint8_t)(big_krnl[big_krnl_sz - 17U] ^ 0xFFU);
        M41_CHECK(NT_SUCCESS(Ext2Mount(&cvol, &cbdev, FALSE)) &&
                  NT_SUCCESS(Ext2Lookup(&cvol, "/apex/bin/apex64.elf", &kino)) &&
                  NT_SUCCESS(Ext2Write(&cvol, kino, (uint64_t)(big_krnl_sz - 17U), &flipped, 1U, &nw)) &&
                  NT_SUCCESS(Ext2Unmount(&cvol)),
                  "M44-03: corrupt 1 byte at tail of 512 KiB installed kernel");
        APEX_INSTALL_BOOT_CHECK bad_chk;
        M41_CHECK(!NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &bad_chk)) &&
                  !bad_chk.KernelVerified,
                  "M44-03: chunked verifier detects 1-byte tail corruption past 4 KiB");
        /* Restore byte so subsequent tests remain clean */
        uint8_t orig = big_krnl[big_krnl_sz - 17U];
        (void)Ext2Mount(&cvol, &cbdev, FALSE);
        (void)Ext2Lookup(&cvol, "/apex/bin/apex64.elf", &kino);
        (void)Ext2Write(&cvol, kino, (uint64_t)(big_krnl_sz - 17U), &orig, 1U, &nw);
        (void)Ext2Unmount(&cvol);
    }

    /* --------------------------------------------------------------------
     * M41-T07: Post-Install Persistence Across Simulated Remount
     * -------------------------------------------------------------------- */
    {
        MEM_DISK pmd;
        APEX_BLOCK_DEV pbdev;
        init_mem_bdev(&pbdev, &pmd, disk + (size_t)mbr.Part[1].StartLba * 512U, mbr.Part[1].SectorCount);
        EXT2_VOLUME pvol;
        M41_CHECK(NT_SUCCESS(Ext2Mount(&pvol, &pbdev, FALSE)), "M41-T07: mount installed ext2 partition RW");
        uint32_t uino = 0U, nw = 0U, nr = 0U;
        static const char udata[] = "USER_PERSIST_OK_M44";
        M41_CHECK(NT_SUCCESS(Ext2CreateFile(&pvol, "/apex/etc/user.cfg", 0644U, &uino)) &&
                  NT_SUCCESS(Ext2Write(&pvol, uino, 0ULL, udata, 19U, &nw)) && nw == 19U &&
                  NT_SUCCESS(Ext2Unmount(&pvol)),
                  "M41-T07: write user persistence file and unmount cleanly");

        M41_CHECK(NT_SUCCESS(Ext2Mount(&pvol, &pbdev, TRUE)), "M41-T07: remount after simulated reboot");
        char rbuf[32];
        memset(rbuf, 0, sizeof(rbuf));
        M41_CHECK(NT_SUCCESS(Ext2Lookup(&pvol, "/apex/etc/user.cfg", &uino)) &&
                  NT_SUCCESS(Ext2Read(&pvol, uino, 0ULL, rbuf, 19U, &nr)) &&
                  nr == 19U && memcmp(rbuf, udata, 19U) == 0 &&
                  NT_SUCCESS(Ext2Unmount(&pvol)),
                  "M41-T07: user file persists byte-for-byte after remount");
        M41_CHECK(NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &chk)),
                  "M41-T07: target remains valid after post-install user writes");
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
              "M41-T10: Generation 2 verifies with updated hostname");

    /* --------------------------------------------------------------------
     * Optional exFAT Data Partition Install (M40 Gate Respected + fsck.exfat)
     * -------------------------------------------------------------------- */
    {
        APEX_INSTALL_SPEC ex_spec;
        memset(&ex_spec, 0, sizeof(ex_spec));
        ex_spec.RootFsType  = APEX_INSTALL_FS_EXFAT;
        ex_spec.Flags       = 0U;
        ex_spec.Hostname    = "APEX-EXFAT";
        ex_spec.KernelImage         = big_krnl;
        ex_spec.KernelSize          = big_krnl_sz;
        ex_spec.ExpectedKernelFnv1a = big_krnl_fnv;
        M41_CHECK(EXFAT_LICENSE_GATE_RESOLVED == 1U,
                  "M41-T04: EXFAT_LICENSE_GATE_RESOLVED is 1 (owner-resolved, Experimental)");
        M41_CHECK(InstallRun(&bdev, &ex_spec, &res) == STATUS_ACCESS_DENIED &&
                  res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES,
                  "M41-T04: optional exFAT (Experimental) install still requires wipe confirmation");

        ex_spec.Flags = APEX_INSTALL_FLAG_CONFIRM_WIPE;
        M41_CHECK(NT_SUCCESS(InstallRun(&bdev, &ex_spec, &res)) &&
                  res.RootFsType == APEX_INSTALL_FS_EXFAT && res.Generation == 3U,
                  "M41-T04: optional exFAT (Experimental) install succeeds without qual flag");
        M41_CHECK(NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &chk)) &&
                  chk.RootFsType == APEX_INSTALL_FS_EXFAT && chk.KernelVerified && chk.LogoVerified,
                  "M41-T06: chunked target verification succeeds on FAT32+exFAT 512 KiB layout");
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
     * M41-T09 + M44-05: Write Fault & Flush Fault -> Truthful Failure, Non-Bootable
     * -------------------------------------------------------------------- */
    bdev.FaultEnabled    = TRUE;
    bdev.FailAfterWrites = 6U;
    NTSTATUS st_flt = InstallRun(&bdev, &spec, &res);
    bdev.FaultEnabled = FALSE;
    M41_CHECK(!NT_SUCCESS(st_flt) && res.State == APEX_INSTALL_STATE_FAILED &&
              res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES && res.TargetModified,
              "M41-T09: injected write fault classifies as FAIL_AFTER_WRITES");
    M41_CHECK(NT_SUCCESS(InstallParseMbr(&bdev, &mbr)) && mbr.Part[0].BootIndicator == 0x00U,
              "M41-T09: failed install NEVER marks Partition 1 active/bootable");
    M41_CHECK(!NT_SUCCESS(InstallVerifyBootTarget(&boot_bdev, &chk)),
              "M41-T09: interrupted install disk rejected by target verifier");

    md.FailFlush = TRUE;
    NTSTATUS st_flsh = InstallRun(&bdev, &spec, &res);
    md.FailFlush = FALSE;
    M41_CHECK(!NT_SUCCESS(st_flsh) && res.State == APEX_INSTALL_STATE_FAILED,
              "M44-05: flush error propagates and fails installation cleanly");

    free(big_krnl);
    free(disk);

    M41_CHECK(g_active_bytes == 0 && g_active_allocs == 0,
              "M41: zero leaked pool bytes and zero active allocations");

    if (g_fail == 0) {
        printf("[HOST_M41TEST] PASS (%d/%d M41+M44 checks passed, e2fsck=%s fsck_exfat=%s, logo=0x%08X, leaks=0)\n",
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
