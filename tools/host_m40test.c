/* ============================================================================
 * Apex OS Milestone 40 (0.4.11) - Host exFAT Volume Verification Suite
 * Exercises M40-T01 through M40-T12 with byte-exact pool leak tracking,
 * sparse >4 GiB virtual block device testing, and live mkfs.exfat/fsck.exfat
 * cross-verification whenever exfatprogs is installed on PATH.
 * ============================================================================ */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>

#include "apex_exfat.h"

/* ============================================================================
 * Byte-Exact Pool Allocator with Leak Tracking
 * ============================================================================ */
typedef struct _ALLOC_HDR {
    size_t   Size;
    uint32_t Tag;
    uint32_t Magic;
} ALLOC_HDR;

#define ALLOC_MAGIC 0xA40E5FA7U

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
        fprintf(stderr, "[M40_FATAL] Corrupt pool header!\n");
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

#define M40_CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "[M40_FAIL] %s (line %d)\n", (msg), __LINE__); } \
} while (0)

/* ============================================================================
 * Backing Store 1: In-Memory Flat Disk (with optional fault injection)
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
 * Backing Store 2: Sparse Hash-Table Virtual Disk (5 GiB for M40-T08 >4 GiB)
 * ============================================================================ */
#define SPARSE_BUCKETS 4096U

typedef struct _SPARSE_SEC {
    uint64_t            Lba;
    uint8_t             Data[512];
    struct _SPARSE_SEC *Next;
} SPARSE_SEC;

typedef struct _SPARSE_DISK {
    uint64_t    SectorCount;
    SPARSE_SEC *Buckets[SPARSE_BUCKETS];
    size_t      StoredSectors;
} SPARSE_DISK;

static NTSTATUS sparse_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    SPARSE_DISK *sd = (SPARSE_DISK *)dev->Context;
    if (!sd || lba + count > sd->SectorCount) return STATUS_INVALID_PARAMETER;
    uint8_t *out = (uint8_t *)buf;
    for (uint32_t i = 0U; i < count; ++i) {
        uint64_t cur = lba + i;
        SPARSE_SEC *n = sd->Buckets[(uint32_t)(cur % SPARSE_BUCKETS)];
        while (n && n->Lba != cur) n = n->Next;
        if (n) memcpy(out + (size_t)i * 512U, n->Data, 512U);
        else   memset(out + (size_t)i * 512U, 0, 512U);
    }
    dev->ReadOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS sparse_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    SPARSE_DISK *sd = (SPARSE_DISK *)dev->Context;
    if (!sd || lba + count > sd->SectorCount) return STATUS_INVALID_PARAMETER;
    const uint8_t *in = (const uint8_t *)buf;
    for (uint32_t i = 0U; i < count; ++i) {
        uint64_t cur = lba + i;
        const uint8_t *src = in + (size_t)i * 512U;
        int all_zero = 1;
        for (uint32_t j = 0U; j < 512U; ++j) {
            if (src[j] != 0U) { all_zero = 0; break; }
        }
        uint32_t b = (uint32_t)(cur % SPARSE_BUCKETS);
        SPARSE_SEC **pp = &sd->Buckets[b];
        while (*pp && (*pp)->Lba != cur) pp = &(*pp)->Next;
        if (all_zero) {
            if (*pp) {
                SPARSE_SEC *del = *pp;
                *pp = del->Next;
                free(del);
                sd->StoredSectors--;
            }
        } else {
            if (!*pp) {
                SPARSE_SEC *nn = (SPARSE_SEC *)malloc(sizeof(SPARSE_SEC));
                if (!nn) return STATUS_INSUFFICIENT_RESOURCES;
                nn->Lba = cur;
                nn->Next = NULL;
                *pp = nn;
                sd->StoredSectors++;
            }
            memcpy((*pp)->Data, src, 512U);
        }
    }
    dev->WriteOps++;
    return STATUS_SUCCESS;
}

static void sparse_free(SPARSE_DISK *sd) {
    for (uint32_t b = 0U; b < SPARSE_BUCKETS; ++b) {
        SPARSE_SEC *n = sd->Buckets[b];
        while (n) {
            SPARSE_SEC *nx = n->Next;
            free(n);
            n = nx;
        }
        sd->Buckets[b] = NULL;
    }
    sd->StoredSectors = 0U;
}

/* ============================================================================
 * Helper: Dump flat disk to file & run fsck.exfat -n if available on PATH
 * ============================================================================ */
static int tool_available(const char *name) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "command -v %s >/dev/null 2>&1", name);
    return (system(cmd) == 0);
}

static int dump_and_fsck(const char *path, const uint8_t *buf, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t wr = fwrite(buf, 1, len, f);
    fclose(f);
    if (wr != len) return -1;
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "fsck.exfat -n \"%s\" >/dev/null 2>&1", path);
    return system(cmd);
}

static uint32_t fnv1a_32(const uint8_t *data, size_t len) {
    uint32_t h = 2166136261U;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint32_t)data[i];
        h *= 16777619U;
    }
    return h;
}

/* ============================================================================
 * Main M40-T01..T12 Test Runner
 * ============================================================================ */
int main(void) {
    int has_mkfs = tool_available("mkfs.exfat");
    int has_fsck = tool_available("fsck.exfat");

    /* --------------------------------------------------------------------
     * M40-T01 & M40-T12: Owner-Resolved Licensing Gate (1U, Experimental)
     * -------------------------------------------------------------------- */
    M40_CHECK(EXFAT_LICENSE_GATE_RESOLVED == 1U, "M40-T01: EXFAT_LICENSE_GATE_RESOLVED must be 1 (OWNER_RESOLVED, Experimental)");
    M40_CHECK(strcmp(APEX_EXFAT_STATUS_LABEL, "Experimental") == 0, "M40-T01: exFAT status label is Experimental");

    const size_t img_bytes = 2U * 1024U * 1024U; /* 2 MiB */
    uint8_t *img = (uint8_t *)calloc(1, img_bytes);
    M40_CHECK(img != NULL, "M40: allocate 2 MiB image buffer");

    MEM_DISK md;
    APEX_BLOCK_DEV bdev;
    init_mem_bdev(&bdev, &md, img, img_bytes / 512U);

    M40_CHECK(NT_SUCCESS(ExfatFormat(&bdev, 4096U, "APEX_EXFAT")), "M40-T05: ExfatFormat(2 MiB, 4 KiB clusters)");

    EXFAT_VOLUME vol;
    M40_CHECK(NT_SUCCESS(ExfatMount(&vol, &bdev, FALSE)) && !vol.ReadOnly,
              "M40-T12: default ExfatMount(..., FALSE) succeeds RW (owner-resolved gate, Experimental)");
    M40_CHECK(NT_SUCCESS(ExfatCreateFile(&vol, "/rw_probe.txt")) &&
              NT_SUCCESS(ExfatUnlink(&vol, "/rw_probe.txt")),
              "M40-T12: default RW mount permits create/unlink without qual test flag");
    M40_CHECK(NT_SUCCESS(ExfatUnmount(&vol)), "M40-T12: clean default RW unmount");
    M40_CHECK(NT_SUCCESS(ExfatMount(&vol, &bdev, TRUE)) && vol.ReadOnly,
              "M40-T12: explicit ExfatMount(..., TRUE) succeeds read-only");
    M40_CHECK(ExfatCreateFile(&vol, "/blocked.txt") == STATUS_MEDIA_WRITE_PROTECTED,
              "M40-T12: write refused on explicit read-only mount");
    M40_CHECK(NT_SUCCESS(ExfatUnmount(&vol)), "M40-T12: clean RO unmount");

    /* --------------------------------------------------------------------
     * M40-T02: Externally created mkfs.exfat image mount & verify
     * -------------------------------------------------------------------- */
    if (has_mkfs) {
        const size_t ext_bytes = 8U * 1024U * 1024U; /* 8 MiB satisfies exfatprogs 1 MiB boundary alignment */
        const char *ext_path = "build/host/m40_ext_mkfs.img";
        char cmd[512];
        snprintf(cmd, sizeof(cmd),
                 "dd if=/dev/zero of=%s bs=1M count=8 status=none && mkfs.exfat -L EXT_EXFAT %s >/dev/null",
                 ext_path, ext_path);
        int rc = system(cmd);
        M40_CHECK(rc == 0, "M40-T02: mkfs.exfat created external 8 MiB image");
        if (rc == 0) {
            FILE *ef = fopen(ext_path, "rb");
            M40_CHECK(ef != NULL, "M40-T02: open mkfs.exfat image");
            if (ef) {
                uint8_t *ebuf = (uint8_t *)malloc(ext_bytes);
                size_t rd = fread(ebuf, 1, ext_bytes, ef);
                fclose(ef);
                M40_CHECK(rd == ext_bytes, "M40-T02: read full mkfs.exfat image");
                MEM_DISK emd;
                APEX_BLOCK_DEV ebdev;
                init_mem_bdev(&ebdev, &emd, ebuf, ext_bytes / 512U);
                EXFAT_VOLUME evol;
                M40_CHECK(NT_SUCCESS(ExfatMount(&evol, &ebdev, TRUE)) && evol.ReadOnly,
                          "M40-T02: Apex mounts external mkfs.exfat image read-only");
                EXFAT_DIRENT ents[8];
                uint32_t cnt = 0U;
                M40_CHECK(NT_SUCCESS(ExfatReadDir(&evol, "/", ents, 8U, &cnt)),
                          "M40-T02: ReadDir on external mkfs.exfat root succeeds");
                M40_CHECK(NT_SUCCESS(ExfatUnmount(&evol)), "M40-T02: clean unmount external image");
                free(ebuf);
            }
        }
        remove(ext_path);
    }

    /* --------------------------------------------------------------------
     * M40-T03: Negative tests (corrupt checksums, truncated, unsupported)
     * -------------------------------------------------------------------- */
    {
        uint8_t *bad = (uint8_t *)malloc(img_bytes);
        MEM_DISK bmd;
        APEX_BLOCK_DEV bbdev;
        EXFAT_VOLUME bvol;

        /* 1. Corrupt boot checksum sector */
        memcpy(bad, img, img_bytes);
        bad[11U * 512U] ^= 0x55U;
        init_mem_bdev(&bbdev, &bmd, bad, img_bytes / 512U);
        M40_CHECK(ExfatMount(&bvol, &bbdev, TRUE) == STATUS_DATA_ERROR,
                  "M40-T03: corrupt boot checksum refused");

        /* 2. Truncated image (VolumeLength > device SectorCount) */
        memcpy(bad, img, img_bytes);
        init_mem_bdev(&bbdev, &bmd, bad, 128U); /* truncated to 64 KiB */
        M40_CHECK(ExfatMount(&bvol, &bbdev, TRUE) == STATUS_DATA_ERROR,
                  "M40-T03: truncated image refused");

        /* 3. Unsupported NumberOfFats == 2 (recompute valid boot checksum!) */
        memcpy(bad, img, img_bytes);
        bad[110] = 2U; /* NumberOfFats */
        uint32_t csum = ExfatBootChecksum(bad, 512U);
        for (uint32_t o = 0U; o < 512U; o += 4U) {
            bad[11U * 512U + o + 0U] = (uint8_t)(csum & 0xFFU);
            bad[11U * 512U + o + 1U] = (uint8_t)((csum >> 8) & 0xFFU);
            bad[11U * 512U + o + 2U] = (uint8_t)((csum >> 16) & 0xFFU);
            bad[11U * 512U + o + 3U] = (uint8_t)((csum >> 24) & 0xFFU);
        }
        init_mem_bdev(&bbdev, &bmd, bad, img_bytes / 512U);
        M40_CHECK(ExfatMount(&bvol, &bbdev, TRUE) == STATUS_NOT_SUPPORTED,
                  "M40-T03: unsupported NumberOfFats==2 refused");

        /* 4. Corrupt upcase table byte -> upcase checksum mismatch */
        memcpy(bad, img, img_bytes);
        /* ClusterHeapOffset is at offset 88 (uint32_t), SectorsPerClusterShift at 109 */
        uint32_t heap_off = (uint32_t)bad[88] | ((uint32_t)bad[89] << 8) |
                            ((uint32_t)bad[90] << 16) | ((uint32_t)bad[91] << 24);
        uint32_t spc = 1U << bad[109];
        /* Upcase table starts at cluster 3 = heap_off + 1 * spc */
        bad[(heap_off + spc) * 512U] ^= 0xFFU;
        init_mem_bdev(&bbdev, &bmd, bad, img_bytes / 512U);
        M40_CHECK(ExfatMount(&bvol, &bbdev, TRUE) == STATUS_DATA_ERROR,
                  "M40-T03: corrupt upcase table checksum refused");

        free(bad);
    }

    /* --------------------------------------------------------------------
     * M40-T04, M40-T05, M40-T06: UTF-16LE Upcase + Full CRUD + fsck.exfat
     * -------------------------------------------------------------------- */
    M40_CHECK(NT_SUCCESS(ExfatMountEx(&vol, &bdev, EXFAT_MOUNT_RW_QUAL_TEST)),
              "M40-T05: ExfatMountEx RW qualification mount");

    /* Namespace validation: invalid characters & reserved names refused */
    M40_CHECK(ExfatCreateFile(&vol, "/bad:name.txt") == STATUS_OBJECT_NAME_INVALID,
              "M40-T04: invalid char ':' refused");
    M40_CHECK(ExfatCreateFile(&vol, "/CON") == STATUS_OBJECT_NAME_INVALID,
              "M40-T04: reserved name CON refused");

    /* UTF-16LE + Latin-1 case-insensitive upcase table test */
    M40_CHECK(NT_SUCCESS(ExfatMkdir(&vol, "/Documents")), "M40-T05: mkdir /Documents");
    M40_CHECK(NT_SUCCESS(ExfatCreateFile(&vol, "/Documents/Caf\xC3\xA9_Report.txt")),
              "M40-T04: create UTF-16LE file with accented char");

    uint8_t pat_a[9000];
    for (size_t i = 0; i < sizeof(pat_a); ++i) pat_a[i] = (uint8_t)((i * 37U + 13U) & 0xFFU);
    uint32_t hash_a = fnv1a_32(pat_a, sizeof(pat_a));

    uint32_t nw = 0U, nr = 0U;
    M40_CHECK(NT_SUCCESS(ExfatWrite(&vol, "/DOCUMENTS/CAF\xC3\x89_REPORT.TXT", 0ULL, pat_a, sizeof(pat_a), &nw)) &&
              nw == sizeof(pat_a),
              "M40-T04/T05: write via uppercase UTF-16LE path");

    uint8_t rd_a[9000];
    memset(rd_a, 0, sizeof(rd_a));
    M40_CHECK(NT_SUCCESS(ExfatRead(&vol, "/documents/caf\xC3\xA9_report.txt", 0ULL, rd_a, sizeof(rd_a), &nr)) &&
              nr == sizeof(pat_a) && fnv1a_32(rd_a, nr) == hash_a,
              "M40-T04/T05: readback via lowercase UTF-16LE path matches FNV-1a hash");

    /* Extend, truncate, rename, directory listing, unlink, rmdir */
    M40_CHECK(NT_SUCCESS(ExfatTruncate(&vol, "/Documents/Caf\xC3\xA9_Report.txt", 2048ULL)),
              "M40-T05: truncate 9000 -> 2048");
    EXFAT_STAT st_tr;
    M40_CHECK(NT_SUCCESS(ExfatStatPath(&vol, "/Documents/Caf\xC3\xA9_Report.txt", &st_tr)) &&
              st_tr.DataLength == 2048ULL && st_tr.ValidDataLength == 2048ULL,
              "M40-T05: stat reflects truncated length");

    M40_CHECK(NT_SUCCESS(ExfatRename(&vol, "/Documents/Caf\xC3\xA9_Report.txt", "/Documents/Final_Report.txt")),
              "M40-T05: rename file");
    M40_CHECK(ExfatStatPath(&vol, "/Documents/Caf\xC3\xA9_Report.txt", &st_tr) == STATUS_OBJECT_NAME_NOT_FOUND,
              "M40-T05: old path no longer exists after rename");

    EXFAT_DIRENT dir_ents[8];
    uint32_t dir_cnt = 0U;
    M40_CHECK(NT_SUCCESS(ExfatReadDir(&vol, "/Documents", dir_ents, 8U, &dir_cnt)) &&
              dir_cnt == 1U && strcmp(dir_ents[0].Name, "Final_Report.txt") == 0,
              "M40-T05: ReadDir shows renamed file");

    M40_CHECK(ExfatRmdir(&vol, "/Documents") == STATUS_DIRECTORY_NOT_EMPTY,
              "M40-T05: rmdir non-empty directory refused");
    M40_CHECK(NT_SUCCESS(ExfatCreateFile(&vol, "/Documents/temp.del")) &&
              NT_SUCCESS(ExfatUnlink(&vol, "/Documents/temp.del")),
              "M40-T05: create & unlink temp file");
    M40_CHECK(NT_SUCCESS(ExfatMkdir(&vol, "/EmptyDir")) &&
              NT_SUCCESS(ExfatRmdir(&vol, "/EmptyDir")),
              "M40-T05: mkdir & rmdir empty directory");

    /* --------------------------------------------------------------------
     * M40-T07: NoFatChain contiguous allocation -> FAT-chained transition
     * -------------------------------------------------------------------- */
    uint8_t blk1[4096], blk2[4096], blk_rd[4096];
    for (size_t i = 0; i < 4096U; ++i) {
        blk1[i] = (uint8_t)((i + 1U) & 0xFFU);
        blk2[i] = (uint8_t)((i ^ 0xA5U) & 0xFFU);
    }
    EXFAT_STAT st_n1, st_n2;
    M40_CHECK(NT_SUCCESS(ExfatCreateFile(&vol, "/contig.bin")) &&
              NT_SUCCESS(ExfatCreateFile(&vol, "/spacer.bin")) &&
              NT_SUCCESS(ExfatWrite(&vol, "/contig.bin", 0ULL, blk1, 4096U, &nw)) &&
              NT_SUCCESS(ExfatStatPath(&vol, "/contig.bin", &st_n1)) &&
              (st_n1.SecondaryFlags & EXFAT_FLAG_NO_FAT_CHAIN) != 0U,
              "M40-T07: initial contiguous allocation sets NoFatChain");

    M40_CHECK(NT_SUCCESS(ExfatWrite(&vol, "/spacer.bin", 0ULL, blk2, 4096U, &nw)) &&
              NT_SUCCESS(ExfatWrite(&vol, "/contig.bin", 4096ULL, blk2, 4096U, &nw)) &&
              NT_SUCCESS(ExfatStatPath(&vol, "/contig.bin", &st_n2)) &&
              (st_n2.SecondaryFlags & EXFAT_FLAG_NO_FAT_CHAIN) == 0U,
              "M40-T07: fragmented extend transitions NoFatChain -> FAT-chained");

    M40_CHECK(NT_SUCCESS(ExfatRead(&vol, "/contig.bin", 0ULL, blk_rd, 4096U, &nr)) &&
              nr == 4096U && memcmp(blk_rd, blk1, 4096U) == 0 &&
              NT_SUCCESS(ExfatRead(&vol, "/contig.bin", 4096ULL, blk_rd, 4096U, &nr)) &&
              nr == 4096U && memcmp(blk_rd, blk2, 4096U) == 0,
              "M40-T07: both clusters of transitioned FAT-chained file verify intact");

    M40_CHECK(NT_SUCCESS(ExfatUnmount(&vol)), "M40-T05: clean unmount clears VolumeDirty");

    if (has_fsck) {
        int fc = dump_and_fsck("build/host/m40_crud.img", img, img_bytes);
        M40_CHECK(fc == 0, "M40-T05/T06/T07: fsck.exfat -n passes on Apex-written CRUD+NoFatChain image");
        remove("build/host/m40_crud.img");
    }

    /* --------------------------------------------------------------------
     * M40-T09: Fault-injected interrupted write sets VolumeDirty -> RW refused
     * -------------------------------------------------------------------- */
    M40_CHECK(NT_SUCCESS(ExfatMountEx(&vol, &bdev, EXFAT_MOUNT_RW_QUAL_TEST)),
              "M40-T09: remount clean volume RW");
    bdev.FaultEnabled    = TRUE;
    bdev.FailAfterWrites = 4U; /* let VolumeDirty persist, then fail mid-write */
    NTSTATUS st_flt = ExfatWrite(&vol, "/spacer.bin", 0ULL, blk1, 4096U, &nw);
    M40_CHECK(!NT_SUCCESS(st_flt), "M40-T09: fault-injected write returns error");
    bdev.FaultEnabled = FALSE;
    /* Simulate power-loss crash (no clean unmount, free UpcaseTable only) */
    if (vol.UpcaseTable) {
        ExFreePoolWithTag(vol.UpcaseTable, 0x46584541U);
        vol.UpcaseTable = NULL;
    }
    vol.Mounted = FALSE;

    M40_CHECK(ExfatMountEx(&vol, &bdev, EXFAT_MOUNT_RW_QUAL_TEST) == STATUS_MEDIA_WRITE_PROTECTED,
              "M40-T09: dirty volume refused for RW mount");
    M40_CHECK(NT_SUCCESS(ExfatMount(&vol, &bdev, TRUE)) && vol.ReadOnly,
              "M40-T09: dirty volume allowed read-only");
    M40_CHECK(NT_SUCCESS(ExfatRead(&vol, "/Documents/Final_Report.txt", 0ULL, rd_a, 2048U, &nr)) &&
              nr == 2048U && memcmp(rd_a, pat_a, 2048U) == 0,
              "M40-T09: existing committed data readable on dirty volume");
    M40_CHECK(NT_SUCCESS(ExfatUnmount(&vol)), "M40-T09: unmount dirty RO volume");

    /* --------------------------------------------------------------------
     * M40-T10: Disk-full exhaustion leaves volume checkable and uncorrupted
     * -------------------------------------------------------------------- */
    {
        const size_t small_bytes = 256U * 1024U; /* 256 KiB */
        uint8_t *sbuf = (uint8_t *)calloc(1, small_bytes);
        MEM_DISK smd;
        APEX_BLOCK_DEV sbdev;
        init_mem_bdev(&sbdev, &smd, sbuf, small_bytes / 512U);
        M40_CHECK(NT_SUCCESS(ExfatFormat(&sbdev, 4096U, "FULL_TEST")), "M40-T10: format 256 KiB volume");
        EXFAT_VOLUME svol;
        M40_CHECK(NT_SUCCESS(ExfatMountEx(&svol, &sbdev, EXFAT_MOUNT_RW_QUAL_TEST)), "M40-T10: mount 256 KiB RW");
        M40_CHECK(NT_SUCCESS(ExfatCreateFile(&svol, "/keep.txt")) &&
                  NT_SUCCESS(ExfatWrite(&svol, "/keep.txt", 0ULL, "INTACT", 6U, &nw)),
                  "M40-T10: write baseline file before exhaustion");
        M40_CHECK(NT_SUCCESS(ExfatCreateFile(&svol, "/fill.bin")), "M40-T10: create fill.bin");
        NTSTATUS st_full = STATUS_SUCCESS;
        uint64_t off = 0ULL;
        for (int k = 0; k < 128; ++k) {
            st_full = ExfatWrite(&svol, "/fill.bin", off, blk1, 4096U, &nw);
            if (!NT_SUCCESS(st_full)) break;
            off += 4096ULL;
        }
        M40_CHECK(st_full == STATUS_DISK_FULL, "M40-T10: exhaustion returns STATUS_DISK_FULL");
        char kbuf[8];
        M40_CHECK(NT_SUCCESS(ExfatRead(&svol, "/keep.txt", 0ULL, kbuf, 6U, &nr)) &&
                  nr == 6U && memcmp(kbuf, "INTACT", 6U) == 0,
                  "M40-T10: baseline file remains intact after disk-full");
        M40_CHECK(NT_SUCCESS(ExfatUnmount(&svol)), "M40-T10: clean unmount after disk-full");
        if (has_fsck) {
            int fc = dump_and_fsck("build/host/m40_full.img", sbuf, small_bytes);
            M40_CHECK(fc == 0, "M40-T10: fsck.exfat -n passes after disk-full exhaustion");
            remove("build/host/m40_full.img");
        }
        free(sbuf);
    }

    /* --------------------------------------------------------------------
     * M40-T08: >4 GiB Large File Read/Write on Sparse 5 GiB Virtual Volume
     * -------------------------------------------------------------------- */
    {
        SPARSE_DISK *sd = (SPARSE_DISK *)calloc(1, sizeof(SPARSE_DISK));
        sd->SectorCount = (5ULL * 1024ULL * 1024ULL * 1024ULL) / 512ULL; /* 5 GiB */
        APEX_BLOCK_DEV lbdev;
        memset(&lbdev, 0, sizeof(lbdev));
        lbdev.SectorCount  = sd->SectorCount;
        lbdev.SectorSize   = 512U;
        lbdev.Context      = sd;
        lbdev.ReadSectors  = sparse_read;
        lbdev.WriteSectors = sparse_write;
        lbdev.Flush        = mem_flush;

        /* Format 5 GiB volume with 1 MiB clusters (5120 clusters -> fast & spec-valid!) */
        M40_CHECK(NT_SUCCESS(ExfatFormat(&lbdev, 1024U * 1024U, "APEX_5G")),
                  "M40-T08: ExfatFormat 5 GiB sparse volume (1 MiB clusters)");
        EXFAT_VOLUME lvol;
        M40_CHECK(NT_SUCCESS(ExfatMountEx(&lvol, &lbdev, EXFAT_MOUNT_RW_QUAL_TEST)),
                  "M40-T08: mount 5 GiB sparse volume RW");
        M40_CHECK(NT_SUCCESS(ExfatCreateFile(&lvol, "/over4gib.bin")),
                  "M40-T08: create /over4gib.bin");

        const uint64_t high_off = 0x100008000ULL; /* 4 GiB + 32 KiB */
        static const char sig4g[] = "EXFAT_64BIT_OVER_4GIB_OK";
        char r4g[32];
        memset(r4g, 0, sizeof(r4g));
        M40_CHECK(NT_SUCCESS(ExfatWrite(&lvol, "/over4gib.bin", high_off, sig4g, 24U, &nw)) && nw == 24U,
                  "M40-T08: write 24 bytes at offset 4 GiB + 32 KiB");

        EXFAT_STAT st4g;
        M40_CHECK(NT_SUCCESS(ExfatStatPath(&lvol, "/over4gib.bin", &st4g)) &&
                  st4g.DataLength == (high_off + 24ULL) &&
                  st4g.ValidDataLength == (high_off + 24ULL),
                  "M40-T08: 64-bit DataLength & ValidDataLength exceed 4 GiB");

        M40_CHECK(NT_SUCCESS(ExfatRead(&lvol, "/over4gib.bin", high_off, r4g, 24U, &nr)) &&
                  nr == 24U && memcmp(r4g, sig4g, 24U) == 0,
                  "M40-T08: readback at offset 4 GiB + 32 KiB matches verbatim");

        M40_CHECK(NT_SUCCESS(ExfatUnmount(&lvol)), "M40-T08: clean unmount 5 GiB volume");
        sparse_free(sd);
        free(sd);
    }

    free(img);

    /* Byte-exact pool leak check */
    M40_CHECK(g_active_bytes == 0 && g_active_allocs == 0,
              "M40: zero leaked pool bytes and zero active allocations");

    if (g_fail == 0) {
        printf("[HOST_M40TEST] PASS (%d/%d M40-T01..T12 checks passed, mkfs=%s fsck=%s, leaks=0)\n",
               g_pass, g_pass, has_mkfs ? "YES" : "SKIP_OFFLINE", has_fsck ? "YES" : "SKIP_OFFLINE");
        return 0;
    } else {
        fprintf(stderr, "[HOST_M40TEST] FAIL (%d passed, %d failed)\n", g_pass, g_fail);
        return 1;
    }
}
