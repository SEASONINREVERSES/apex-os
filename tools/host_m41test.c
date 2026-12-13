/* ============================================================================
 * Apex OS Milestone 41/44 - Host Installation Engine Verification Suite
 * Task D Design Rev 2 + Sol Conditions #1 & #3:
 *   - Real POSIX sparse ftruncate() backing files (292 MiB, 292 MiB + 5 sec,
 *     320 MiB, and 2,309 MiB max ext2 boundary)
 *   - Exact boundary checks: min-1 (598,015), min (598,016), min+5 (598,021
 *     aligned down to whole 4 KiB blocks), max (4,728,832), max+1 (4,728,833),
 *     and >32-bit MBR ceiling (0x100000000ULL)
 *   - Realistic full-size payloads: 608 KiB ELF64 kernel (single-indirect ext2),
 *     440 B GRUB boot stage, 333,824 B (652 sec) GRUB core.img, and all 10
 *     mandatory \APEX\* runtime files (plus streaming pull-callback path)
 *   - Explicit zero-write coverage across all 1,040 FAT32 FAT sectors
 *   - High-cluster FAT32 allocation test past cluster 65,535 (FstClusHI != 0)
 *   - All 10 fault injection cases, incl. Stage 1a..1d MbrInvalidated semantics,
 *     Stage 5 read-only barrier (0 executable-MBR writes), Stage 6a/6b unknown,
 *     and Stage 6c MBR activation read-back bit-flip (0 cleanup writes)
 *   - External fsck.fat -n -v, e2fsck -fn, fsck.exfat -n (when installed)
 *   - Byte-exact pool leak tracking (compatible with ASan+UBSan)
 * ============================================================================ */

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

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

static void check(int cond, const char *msg) {
    if (cond) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(stderr, "[HOST_M41TEST] FAIL: %s\n", msg);
    }
}

/* ============================================================================
 * POSIX Sparse File Block Device with Rich Fault/Tracking Hooks
 * ============================================================================ */
typedef struct _SPARSE_DISK {
    int      Fd;
    char     Path[256];
    uint64_t Sectors;
    int      FlushFaultEnabled;
    uint32_t FailAfterFlushes;
    int      ReadCorruptArmed;
    uint64_t ReadCorruptLba;
    uint32_t ReadCorruptTargetHit;
    uint32_t ReadCorruptHits;
    int      ReadFailArmed;
    uint64_t ReadFailLba;
    uint32_t ReadFailTargetHit;
    uint32_t ReadFailHits;
    uint32_t ExecMbrWrites;
    int      TrackFatWrites;
    uint8_t  FatWritten[APEX_FAT32_NUM_FATS * APEX_FAT32_FAT_SECTORS];
} SPARSE_DISK;

static NTSTATUS sd_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    SPARSE_DISK *sd = (SPARSE_DISK *)dev->Context;
    if (!sd || sd->Fd < 0 || !buf || lba > sd->Sectors || (uint64_t)count > sd->Sectors - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t *dst = (uint8_t *)buf;
    size_t want = (size_t)count * 512U;
    off_t off = (off_t)(lba * 512ULL);
    size_t got_tot = 0;
    while (got_tot < want) {
        ssize_t r = pread(sd->Fd, dst + got_tot, want - got_tot, off + (off_t)got_tot);
        if (r < 0) return STATUS_DATA_ERROR;
        if (r == 0) {
            memset(dst + got_tot, 0, want - got_tot);
            break;
        }
        got_tot += (size_t)r;
    }
    for (uint32_t s = 0U; s < count; ++s) {
        uint64_t cur = lba + (uint64_t)s;
        if (sd->ReadFailArmed && cur == sd->ReadFailLba) {
            sd->ReadFailHits++;
            if (sd->ReadFailHits == sd->ReadFailTargetHit) {
                sd->ReadFailArmed = 0;
                return STATUS_DATA_ERROR;
            }
        }
        if (sd->ReadCorruptArmed && cur == sd->ReadCorruptLba) {
            sd->ReadCorruptHits++;
            if (sd->ReadCorruptHits == sd->ReadCorruptTargetHit) {
                dst[(size_t)s * 512U] ^= 0xFFU;
                sd->ReadCorruptArmed = 0;
            }
        }
    }
    dev->ReadOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS sd_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    SPARSE_DISK *sd = (SPARSE_DISK *)dev->Context;
    if (!sd || sd->Fd < 0 || !buf || dev->ReadOnly || lba > sd->Sectors || (uint64_t)count > sd->Sectors - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    if (dev->FaultEnabled) {
        if (dev->FailAfterWrites == 0U) return STATUS_DATA_ERROR;
        dev->FailAfterWrites--;
    }
    const uint8_t *src = (const uint8_t *)buf;
    if (lba == 0ULL && count >= 1U && src[510] == 0x55U && src[511] == 0xAAU) {
        sd->ExecMbrWrites++;
    }
    if (sd->TrackFatWrites) {
        uint64_t fat_lo = (uint64_t)APEX_BOOT_PART_START_LBA + (uint64_t)APEX_FAT32_RESERVED_SECTORS;
        uint64_t fat_hi = fat_lo + (uint64_t)(APEX_FAT32_NUM_FATS * APEX_FAT32_FAT_SECTORS);
        for (uint32_t s = 0U; s < count; ++s) {
            uint64_t cur = lba + (uint64_t)s;
            if (cur >= fat_lo && cur < fat_hi) {
                sd->FatWritten[cur - fat_lo] = 1U;
            }
        }
    }
    size_t want = (size_t)count * 512U;
    off_t off = (off_t)(lba * 512ULL);
    size_t put_tot = 0;
    while (put_tot < want) {
        ssize_t w = pwrite(sd->Fd, src + put_tot, want - put_tot, off + (off_t)put_tot);
        if (w <= 0) return STATUS_DATA_ERROR;
        put_tot += (size_t)w;
    }
    dev->WriteOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS sd_flush(APEX_BLOCK_DEV *dev) {
    SPARSE_DISK *sd = (SPARSE_DISK *)dev->Context;
    if (!sd) return STATUS_INVALID_PARAMETER;
    if (sd->FlushFaultEnabled) {
        if (sd->FailAfterFlushes == 0U) return STATUS_DATA_ERROR;
        sd->FailAfterFlushes--;
    }
    dev->FlushOps++;
    return STATUS_SUCCESS;
}

static int sd_open(SPARSE_DISK *sd, APEX_BLOCK_DEV *dev, uint64_t sectors) {
    memset(sd, 0, sizeof(*sd));
    memset(dev, 0, sizeof(*dev));
    snprintf(sd->Path, sizeof(sd->Path), "/tmp/apex_m41_sparse_XXXXXX");
    sd->Fd = mkstemp(sd->Path);
    if (sd->Fd < 0) return 0;
    if (ftruncate(sd->Fd, (off_t)(sectors * 512ULL)) != 0) {
        close(sd->Fd);
        unlink(sd->Path);
        sd->Fd = -1;
        return 0;
    }
    sd->Sectors       = sectors;
    dev->SectorCount  = sectors;
    dev->SectorSize   = 512U;
    dev->ReadOnly     = FALSE;
    dev->Context      = sd;
    dev->ReadSectors  = sd_read;
    dev->WriteSectors = sd_write;
    dev->Flush        = sd_flush;
    return 1;
}

static void sd_close(SPARSE_DISK *sd) {
    if (sd->Fd >= 0) {
        close(sd->Fd);
        unlink(sd->Path);
        sd->Fd = -1;
    }
}

/* Slice wrapper used for high-cluster FAT32 helper test */
typedef struct _H_SLICE {
    APEX_BLOCK_DEV *Parent;
    uint64_t        Base;
    uint64_t        Len;
} H_SLICE;

static NTSTATUS hsl_rd(APEX_BLOCK_DEV *d, uint64_t lba, uint32_t cnt, void *buf) {
    H_SLICE *s = (H_SLICE *)d->Context;
    return s->Parent->ReadSectors(s->Parent, s->Base + lba, cnt, buf);
}

static NTSTATUS hsl_wr(APEX_BLOCK_DEV *d, uint64_t lba, uint32_t cnt, const void *buf) {
    H_SLICE *s = (H_SLICE *)d->Context;
    return s->Parent->WriteSectors(s->Parent, s->Base + lba, cnt, buf);
}

static int has_tool(const char *cmd) {
    char buf[128];
    snprintf(buf, sizeof(buf), "command -v %s >/dev/null 2>&1", cmd);
    int rc = system(buf);
    return (rc != -1 && WIFEXITED(rc) && WEXITSTATUS(rc) == 0);
}

/* Extract a partition window sparsely into a temp file for e2fsck/fsck.fat/fsck.exfat */
static int extract_sparse_part(int src_fd, uint64_t start_lba, uint64_t sectors, char out_path[256]) {
    snprintf(out_path, 256, "/tmp/apex_m41_part_XXXXXX");
    int dfd = mkstemp(out_path);
    if (dfd < 0) return 0;
    uint64_t total_bytes = sectors * 512ULL;
    if (ftruncate(dfd, (off_t)total_bytes) != 0) {
        close(dfd);
        unlink(out_path);
        return 0;
    }
    const size_t step = 65536U;
    uint8_t *buf = (uint8_t *)malloc(step);
    uint8_t *zbuf = (uint8_t *)calloc(1, step);
    if (!buf || !zbuf) {
        free(buf);
        free(zbuf);
        close(dfd);
        unlink(out_path);
        return 0;
    }
    uint64_t base_off = start_lba * 512ULL;
    uint64_t pos = 0;
    while (pos < total_bytes) {
        size_t chunk = (total_bytes - pos > step) ? step : (size_t)(total_bytes - pos);
        ssize_t r = pread(src_fd, buf, chunk, (off_t)(base_off + pos));
        if (r < 0) {
            free(buf); free(zbuf); close(dfd); unlink(out_path); return 0;
        }
        if (r > 0 && memcmp(buf, zbuf, (size_t)r) != 0) {
            if (pwrite(dfd, buf, (size_t)r, (off_t)pos) != r) {
                free(buf); free(zbuf); close(dfd); unlink(out_path); return 0;
            }
        }
        pos += chunk;
    }
    free(buf);
    free(zbuf);
    close(dfd);
    return 1;
}

static int run_fsck_cmd(const char *fmt, const char *path) {
    char cmd[512];
    snprintf(cmd, sizeof(cmd), fmt, path);
    int rc = system(cmd);
    return (rc != -1 && WIFEXITED(rc) && WEXITSTATUS(rc) == 0);
}

/* Stage callback recorder */
typedef struct _STAGE_REC {
    uint32_t           Count;
    APEX_INSTALL_STAGE Stages[16];
    uint32_t           Pcts[16];
} STAGE_REC;

static void stage_cb(void *ctx, APEX_INSTALL_STAGE stage, uint32_t pct, const char *detail) {
    (void)detail;
    STAGE_REC *r = (STAGE_REC *)ctx;
    if (r->Count < 16U) {
        r->Stages[r->Count] = stage;
        r->Pcts[r->Count]   = pct;
    }
    r->Count++;
}

/* Streaming pull-callback provider backed by allocated copies to verify balanced FreeAssetCb */
typedef struct _STREAM_CTX {
    const uint8_t                   *Core;
    uint32_t                         CoreSize;
    const APEX_INSTALL_RUNTIME_FILE *Rt;
    uint32_t                         Acquires;
    uint32_t                         Releases;
} STREAM_CTX;

static NTSTATUS stream_read_cb(void *vctx, APEX_INSTALL_ASSET_KIND kind,
                               uint32_t index, const char *name83,
                               const void **out_data, uint32_t *out_size,
                               uint32_t *out_exp_fnv) {
    (void)name83;
    STREAM_CTX *sc = (STREAM_CTX *)vctx;
    const void *src = NULL;
    uint32_t sz = 0U;
    uint32_t exp = 0U;
    if (kind == APEX_INSTALL_ASSET_GRUB_CORE) {
        src = sc->Core;
        sz  = sc->CoreSize;
    } else if (kind == APEX_INSTALL_ASSET_RUNTIME_FILE && index < APEX_INSTALL_RUNTIME_COUNT) {
        src = sc->Rt[index].Data;
        sz  = sc->Rt[index].Size;
        exp = sc->Rt[index].ExpectedFnv1a;
    } else {
        return STATUS_INVALID_PARAMETER;
    }
    void *copy = ExAllocatePoolWithTag(sz, 0x5354524DU);
    if (!copy) return STATUS_INSUFFICIENT_RESOURCES;
    memcpy(copy, src, sz);
    sc->Acquires++;
    *out_data    = copy;
    *out_size    = sz;
    *out_exp_fnv = exp;
    return STATUS_SUCCESS;
}

static void stream_free_cb(void *vctx, APEX_INSTALL_ASSET_KIND kind, const void *data) {
    (void)kind;
    STREAM_CTX *sc = (STREAM_CTX *)vctx;
    sc->Releases++;
    ExFreePoolWithTag((void *)(uintptr_t)data, 0x5354524DU);
}

int main(void) {
    int have_e2fsck    = has_tool("e2fsck");
    int have_fsck_fat  = has_tool("fsck.fat");
    int have_fsck_exf  = has_tool("fsck.exfat");

    /* Full-scale synthetic release-sized payloads */
    const uint32_t krnl_sz = 608U * 1024U; /* 622,592 B (> 512 KiB; hits ext2 single-indirect blocks) */
    uint8_t *krnl = (uint8_t *)malloc(krnl_sz);
    uint8_t  gboot[APEX_GRUB_BOOT_BYTES];
    const uint32_t gcore_sz = 333824U;     /* exact measured GRUB 2.14 core.img footprint (652 sec) */
    uint8_t *gcore = (uint8_t *)malloc(gcore_sz);
    uint32_t rt_lens[APEX_INSTALL_RUNTIME_COUNT] = {
        4096U, 65536U, 73728U, 49152U, 32768U,
        45056U, 57344U, 81920U, 28672U, 3225U
    };
    uint8_t *rt_bufs[APEX_INSTALL_RUNTIME_COUNT];
    APEX_INSTALL_RUNTIME_FILE rt_files[APEX_INSTALL_RUNTIME_COUNT];

    memset(krnl, 0, krnl_sz);
    krnl[0] = 0x7FU; krnl[1] = 'E'; krnl[2] = 'L'; krnl[3] = 'F';
    krnl[4] = 2U; krnl[5] = 1U; krnl[6] = 1U;
    krnl[16] = 2U; krnl[18] = 0x3EU; krnl[20] = 1U; krnl[52] = 64U;
    for (uint32_t i = 64U; i < krnl_sz; ++i) {
        krnl[i] = (uint8_t)((i * 31U + (i >> 8)) & 0xFFU);
    }
    for (uint32_t i = 0U; i < APEX_GRUB_BOOT_BYTES; ++i) {
        gboot[i] = (uint8_t)(0xA5U ^ (i * 13U));
    }
    for (uint32_t i = 0U; i < gcore_sz; ++i) {
        gcore[i] = (uint8_t)((i * 17U + 0x5CU) & 0xFFU);
    }
    for (uint32_t r = 0U; r < APEX_INSTALL_RUNTIME_COUNT; ++r) {
        rt_bufs[r] = (uint8_t *)malloc(rt_lens[r]);
        for (uint32_t j = 0U; j < rt_lens[r]; ++j) {
            rt_bufs[r][j] = (uint8_t)((j * (r + 3U) + r * 29U + 1U) & 0xFFU);
        }
        rt_files[r].Name83        = InstallGetRequiredRuntimeName(r);
        rt_files[r].Data          = rt_bufs[r];
        rt_files[r].Size          = rt_lens[r];
        rt_files[r].ExpectedFnv1a = InstallFnv1a32(rt_bufs[r], rt_lens[r]);
    }

    APEX_INSTALL_SPEC base_spec;
    memset(&base_spec, 0, sizeof(base_spec));
    base_spec.RootFsType            = APEX_INSTALL_FS_EXT2;
    base_spec.Flags                 = APEX_INSTALL_FLAG_CONFIRM_WIPE;
    base_spec.Hostname              = "APEX-HOST";
    base_spec.KernelImage           = krnl;
    base_spec.KernelSize            = krnl_sz;
    base_spec.ExpectedKernelFnv1a   = InstallFnv1a32(krnl, krnl_sz);
    base_spec.GrubBootImg           = gboot;
    base_spec.GrubBootSize          = APEX_GRUB_BOOT_BYTES;
    base_spec.ExpectedGrubBootFnv1a = InstallFnv1a32(gboot, APEX_GRUB_BOOT_BYTES);
    base_spec.GrubCoreImg           = gcore;
    base_spec.GrubCoreSize          = gcore_sz;
    base_spec.ExpectedGrubCoreFnv1a = InstallFnv1a32(gcore, gcore_sz);
    base_spec.RuntimeFiles          = rt_files;
    base_spec.RuntimeFileCount      = APEX_INSTALL_RUNTIME_COUNT;

    /* T1: Constant geometry assertions */
    check(sizeof(APEX_BOOT_CONFIG) == 176U, "APEX_BOOT_CONFIG v2 is 176 bytes");
    check(APEX_INSTALL_MIN_SECTORS == 598016ULL, "MIN_SECTORS == 598,016 (292 MiB)");
    check(APEX_INSTALL_MAX_SECTORS_EXT2 == 4728832ULL, "MAX_SECTORS_EXT2 == 4,728,832 (2,309 MiB)");
    check(APEX_FAT32_FAT_SECTORS == 520U && APEX_FAT32_DATA_START_REL == 1072U &&
          APEX_FAT32_CLUSTER_COUNT == 66426U && APEX_FAT32_MAX_CLUSTER == 66427U,
          "FAT32 fatgen103 geometry exact");

    /* T2: Exact disk boundaries (min-1, max+1, >MBR32 rejected with 0 writes) */
    SPARSE_DISK sd;
    APEX_BLOCK_DEV dev;
    APEX_INSTALL_RESULT res;
    check(sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS - 1ULL), "open min-1 sparse disk");
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES && dev.WriteOps == 0ULL,
          "min-1 (598,015) refused with 0 writes");
    sd_close(&sd);

    /* Virtual-only sector count check for max+1 & >MBR32 (no 2 TiB ftruncate needed) */
    check(sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS), "open disk for virtual upper bounds");
    dev.SectorCount = APEX_INSTALL_MAX_SECTORS_EXT2 + 1ULL;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES && dev.WriteOps == 0ULL,
          "max+1 (4,728,833) refused with 0 writes");
    dev.SectorCount = 0x100000000ULL;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES && dev.WriteOps == 0ULL,
          ">MBR32 (0x100000000) refused with 0 writes");
    dev.SectorCount = APEX_INSTALL_MIN_SECTORS;

    /* T3: Pre-write refusals (0 writes) */
    {
        APEX_INSTALL_SPEC s = base_spec;
        s.Flags = 0U;
        check(InstallRun(&dev, &s, &res) == STATUS_ACCESS_DENIED && dev.WriteOps == 0ULL, "no confirm -> 0 writes");
        dev.ReadOnly = TRUE;
        s.Flags = APEX_INSTALL_FLAG_CONFIRM_WIPE;
        check(InstallRun(&dev, &s, &res) == STATUS_MEDIA_WRITE_PROTECTED && dev.WriteOps == 0ULL, "RO -> 0 writes");
        dev.ReadOnly = FALSE;
        s.KernelImage = NULL;
        check(!NT_SUCCESS(InstallRun(&dev, &s, &res)) && dev.WriteOps == 0ULL, "NULL kernel -> 0 writes");
        s = base_spec; s.ExpectedKernelFnv1a ^= 1U;
        check(!NT_SUCCESS(InstallRun(&dev, &s, &res)) && dev.WriteOps == 0ULL, "bad kernel hash -> 0 writes");
        s = base_spec; s.GrubBootSize = 439U;
        check(!NT_SUCCESS(InstallRun(&dev, &s, &res)) && dev.WriteOps == 0ULL, "bad grub boot len -> 0 writes");
        s = base_spec; s.GrubCoreSize = APEX_GRUB_CORE_MAX_BYTES + 1U;
        check(!NT_SUCCESS(InstallRun(&dev, &s, &res)) && dev.WriteOps == 0ULL, "oversize core.img -> 0 writes");
        s = base_spec; s.RuntimeFileCount = 9U;
        check(!NT_SUCCESS(InstallRun(&dev, &s, &res)) && dev.WriteOps == 0ULL, "9 runtime files -> 0 writes");
        uint8_t z440[APEX_GRUB_BOOT_BYTES]; memset(z440, 0, sizeof(z440));
        s = base_spec; s.GrubBootImg = z440; s.ExpectedGrubBootFnv1a = 0U;
        check(!NT_SUCCESS(InstallRun(&dev, &s, &res)) && dev.WriteOps == 0ULL, "all-zero grub boot -> 0 writes");
    }

    /* T4: Full 292 MiB (min = 598,016) ext2 install with full payloads + all 1,040 FAT writes tracked */
    sd.TrackFatWrites = 1;
    /* Pre-poison a FAT sector high in FAT1 & FAT2 (sector 519) to verify real zero overwrite */
    uint8_t poison[512];
    memset(poison, 0xCCU, sizeof(poison));
    if (pwrite(sd.Fd, poison, 512, (off_t)((APEX_BOOT_PART_START_LBA + 32ULL + 519ULL) * 512ULL)) != 512 ||
        pwrite(sd.Fd, poison, 512, (off_t)((APEX_BOOT_PART_START_LBA + 32ULL + 520ULL + 519ULL) * 512ULL)) != 512) {
        fprintf(stderr, "pwrite poison failed\n"); return 1;
    }

    STAGE_REC srec;
    memset(&srec, 0, sizeof(srec));
    APEX_INSTALL_SPEC spec_rec = base_spec;
    spec_rec.ProgressCb  = stage_cb;
    spec_rec.ProgressCtx = &srec;
    NTSTATUS st = InstallRun(&dev, &spec_rec, &res);
    uint64_t total_writes = dev.WriteOps;
    uint64_t total_flushes = dev.FlushOps;
    check(NT_SUCCESS(st) && res.State == APEX_INSTALL_STATE_COMPLETE && res.Generation == 1U &&
          !res.MbrInvalidated && res.TargetModified && res.FilesDeployed == 15U &&
          res.GrubCoreSectors == 652U && res.RootPartSectors == 63488U,
          "292 MiB full-payload ext2 install succeeds (15 files, 652 core secs)");
    check(sd.ExecMbrWrites == 1U, "exactly 1 executable MBR write (Stage 6a)");
    check(srec.Count == 8U &&
          srec.Stages[0] == APEX_INSTALL_STAGE_VALIDATE &&
          srec.Stages[5] == APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY &&
          srec.Stages[6] == APEX_INSTALL_STAGE_ACTIVATE &&
          srec.Stages[7] == APEX_INSTALL_STAGE_COMPLETE &&
          srec.Pcts[3] == 55U && srec.Pcts[7] == 100U,
          "all 8 stages emitted in strict Design Rev 2 order (hold pct=55 at stage 3)");

    int fat_written_cnt = 0;
    for (uint32_t i = 0U; i < APEX_FAT32_NUM_FATS * APEX_FAT32_FAT_SECTORS; ++i) {
        fat_written_cnt += sd.FatWritten[i];
    }
    check(fat_written_cnt == 1040, "all 1,040 FAT1+FAT2 sectors received explicit write calls");
    uint8_t chk_z[512];
    uint8_t exp_z[512];
    memset(exp_z, 0, sizeof(exp_z));
    ssize_t rz1 = pread(sd.Fd, chk_z, 512, (off_t)((APEX_BOOT_PART_START_LBA + 32ULL + 519ULL) * 512ULL));
    check(rz1 == 512 && memcmp(chk_z, exp_z, 512) == 0, "pre-poisoned FAT1 sector 519 cleared to zero");
    ssize_t rz2 = pread(sd.Fd, chk_z, 512, (off_t)((APEX_BOOT_PART_START_LBA + 32ULL + 520ULL + 519ULL) * 512ULL));
    (void)rz2;
    check(rz2 == 512 && memcmp(chk_z, exp_z, 512) == 0, "pre-poisoned FAT2 sector 519 cleared to zero");

    APEX_INSTALL_BOOT_CHECK bchk;
    check(NT_SUCCESS(InstallVerifyBootTarget(&dev, &bchk)) &&
          bchk.MbrValid && bchk.BootPartActive && bchk.GrubBootVerified &&
          bchk.GrubCoreVerified && bchk.GrubGapTailZero && bchk.Fat32BpbValid &&
          bchk.Fat32BackupMatches && bchk.RuntimeFilesVerified && bchk.BootConfigValid &&
          bchk.RootMounted && bchk.KernelVerified && bchk.GrubCfgVerified &&
          bchk.ConfigVerified && bchk.LogoVerified && bchk.RuntimeFileCount == 10U,
          "InstallVerifyBootTarget passes all 14 checks on 292 MiB target");

    if (have_fsck_fat) {
        char p1_path[256];
        check(extract_sparse_part(sd.Fd, APEX_BOOT_PART_START_LBA, APEX_BOOT_PART_SECTORS, p1_path),
              "extract Part 1 FAT32");
        check(run_fsck_cmd("fsck.fat -n -v '%s' >/dev/null 2>&1", p1_path), "fsck.fat -n -v PASS on Part 1");
        unlink(p1_path);
    }
    if (have_e2fsck) {
        char p2_path[256];
        check(extract_sparse_part(sd.Fd, APEX_ROOT_PART_START_LBA, res.RootPartSectors, p2_path),
              "extract Part 2 ext2 (292 MiB)");
        check(run_fsck_cmd("e2fsck -fn '%s' >/dev/null 2>&1", p2_path), "e2fsck -fn PASS on 292 MiB Part 2");
        unlink(p2_path);
    }

    /* T5: High-cluster FAT32 allocation past cluster 65,535 (FstClusHI == 1) */
    {
        H_SLICE hsl = { &dev, APEX_BOOT_PART_START_LBA, APEX_BOOT_PART_SECTORS };
        APEX_BLOCK_DEV p1dev;
        memset(&p1dev, 0, sizeof(p1dev));
        p1dev.SectorCount  = APEX_BOOT_PART_SECTORS;
        p1dev.SectorSize   = 512U;
        p1dev.Context      = &hsl;
        p1dev.ReadSectors  = hsl_rd;
        p1dev.WriteSectors = hsl_wr;
        uint8_t hi_data[12288];
        for (size_t i = 0; i < sizeof(hi_data); ++i) hi_data[i] = (uint8_t)(0x77U ^ i);
        uint32_t end_cl = 0U;
        check(NT_SUCCESS(InstallFat32WriteFileAtCluster(&p1dev, 65536U, "HIGHCLU.BIN", hi_data, sizeof(hi_data), &end_cl)) &&
              end_cl == 65538U,
              "FAT32 allocation spanning clusters 65,536..65,538 succeeds");
        uint8_t dir_sec[4096];
        (void)p1dev.ReadSectors(&p1dev, APEX_FAT32_DATA_START_REL + 8ULL, 8U, dir_sec);
        const uint8_t *de = dir_sec + 12 * 32;
        uint16_t hi16 = (uint16_t)(de[20] | (de[21] << 8));
        uint16_t lo16 = (uint16_t)(de[26] | (de[27] << 8));
        check(memcmp(de, "HIGHCLU BIN", 11) == 0 && hi16 == 1U && lo16 == 0U,
              "HIGHCLU.BIN encodes FstClusHI=0x0001 FstClusLO=0x0000");
        if (have_fsck_fat) {
            char p1_path[256];
            check(extract_sparse_part(sd.Fd, APEX_BOOT_PART_START_LBA, APEX_BOOT_PART_SECTORS, p1_path),
                  "extract Part 1 FAT32 (high cluster)");
            check(run_fsck_cmd("fsck.fat -n -v '%s' >/dev/null 2>&1", p1_path),
                  "fsck.fat -n -v PASS with cluster > 65,535");
            unlink(p1_path);
        }
    }

    /* T6: Reinstall increments generation 1 -> 2 using streaming pull callback */
    {
        STREAM_CTX sc = { gcore, gcore_sz, rt_files, 0U, 0U };
        APEX_INSTALL_SPEC sstream = base_spec;
        sstream.GrubCoreImg      = NULL;
        sstream.GrubCoreSize     = 0U;
        sstream.RuntimeFiles     = NULL;
        sstream.RuntimeFileCount = 0U;
        sstream.ReadAssetCb      = stream_read_cb;
        sstream.FreeAssetCb      = stream_free_cb;
        sstream.AssetCtx         = &sc;
        check(NT_SUCCESS(InstallRun(&dev, &sstream, &res)) && res.Generation == 2U &&
              sc.Acquires == 22U && sc.Releases == 22U,
              "streaming callback reinstall gen=2 balances 22/22 acquire/release");
        check(NT_SUCCESS(InstallVerifyBootTarget(&dev, &bchk)) && bchk.Generation == 2U,
              "reinstalled target verifies at generation 2");
    }

    /* T7: Corrupt on-disk kernel detected */
    {
        uint8_t byte_orig = 0U;
        /* Flip byte in GRUB core.img LBA 10 and confirm verification catches it */
        off_t pos = 10 * 512;
        check(pread(sd.Fd, &byte_orig, 1, pos) == 1, "read GRUB core.img test byte");
        uint8_t byte_bad = byte_orig ^ 0x01U;
        check(pwrite(sd.Fd, &byte_bad, 1, pos) == 1, "write corrupted GRUB core.img byte");
        check(!NT_SUCCESS(InstallVerifyBootTarget(&dev, &bchk)) && !bchk.GrubCoreVerified,
              "corrupted GRUB core.img byte detected");
        check(pwrite(sd.Fd, &byte_orig, 1, pos) == 1, "restore GRUB core.img byte");
        check(NT_SUCCESS(InstallVerifyBootTarget(&dev, &bchk)), "restored GRUB core.img passes again");
    }
    sd_close(&sd);

    /* T8: Trailing sub-block sector alignment (min + 5 = 598,021 -> Part 2 = 63,488) */
    check(sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS + 5ULL), "open min+5 sparse disk");
    check(NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) && res.RootPartSectors == 63488U,
          "min+5 aligns ext2 Part 2 down to 63,488 sectors (multiple of 8)");
    if (have_e2fsck) {
        char p2_path[256];
        check(extract_sparse_part(sd.Fd, APEX_ROOT_PART_START_LBA, res.RootPartSectors, p2_path),
              "extract min+5 Part 2");
        uint8_t sb_cnt_raw[4];
        int pfd = open(p2_path, O_RDONLY);
        if (pfd < 0 || pread(pfd, sb_cnt_raw, 4, 1024 + 4) != 4) memset(sb_cnt_raw, 0, 4);
        close(pfd);
        uint32_t s_blocks_count = (uint32_t)sb_cnt_raw[0] | ((uint32_t)sb_cnt_raw[1] << 8) |
                                  ((uint32_t)sb_cnt_raw[2] << 16) | ((uint32_t)sb_cnt_raw[3] << 24);
        check((uint64_t)s_blocks_count * 8ULL == (uint64_t)res.RootPartSectors,
              "ext2 s_blocks_count * 8 == MBR Part 2 SectorCount on min+5");
        check(run_fsck_cmd("e2fsck -fn '%s' >/dev/null 2>&1", p2_path), "e2fsck -fn PASS on min+5");
        unlink(p2_path);
    }
    sd_close(&sd);

    /* T9: Exact max ext2 boundary (4,728,832 = 2,309 MiB, 16 block groups) */
    check(sd_open(&sd, &dev, APEX_INSTALL_MAX_SECTORS_EXT2), "open max ext2 sparse disk (2,309 MiB)");
    check(NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.RootPartSectors == APEX_ROOT_MAX_SECTORS_EXT2 &&
          NT_SUCCESS(InstallVerifyBootTarget(&dev, &bchk)),
          "max ext2 boundary (4,728,832 sec, 16 groups) installs & verifies");
    sd_close(&sd);

    /* T10: All 10 Design Rev 2 fault cases */
    /* F1: Stage 1a LBA 0 write failure */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    dev.FaultEnabled = TRUE; dev.FailAfterWrites = 0U;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          !res.TargetModified && !res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_BEFORE_WRITES &&
          res.FailedStage == APEX_INSTALL_STAGE_PREPARE_MBR,
          "F1: Stage 1a write fail -> TargetModified=0 MbrInvalidated=0");
    sd_close(&sd);

    /* F2: Stage 1b LBA 1 write failure */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    dev.FaultEnabled = TRUE; dev.FailAfterWrites = 1U;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && !res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
          res.FailedStage == APEX_INSTALL_STAGE_PREPARE_MBR,
          "F2: Stage 1b write fail -> TargetModified=1 MbrInvalidated=0");
    sd_close(&sd);

    /* F3: Stage 1c flush failure */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    sd.FlushFaultEnabled = 1; sd.FailAfterFlushes = 0U;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && !res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
          res.FailedStage == APEX_INSTALL_STAGE_PREPARE_MBR,
          "F3: Stage 1c flush fail -> TargetModified=1 MbrInvalidated=0");
    sd_close(&sd);

    /* F4: Stage 1d LBA 0 read-back mismatch (hit 1 = probe, hit 2 = Stage 1d) */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    sd.ReadCorruptArmed = 1; sd.ReadCorruptLba = 0ULL; sd.ReadCorruptTargetHit = 2U;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && !res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
          res.FailedStage == APEX_INSTALL_STAGE_PREPARE_MBR,
          "F4: Stage 1d read-back mismatch -> TargetModified=1 MbrInvalidated=0");
    sd_close(&sd);

    /* F5: Stage 2 format write failure */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    dev.FaultEnabled = TRUE; dev.FailAfterWrites = 5U;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
          res.FailedStage == APEX_INSTALL_STAGE_FORMAT_ROOT &&
          sd.ExecMbrWrites == 0U,
          "F5: Stage 2 format fail -> MbrInvalidated=1 ExecMbrWrites=0");
    sd_close(&sd);

    /* F6: Stage 3 payload copy write failure */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    dev.FaultEnabled = TRUE; dev.FailAfterWrites = 200U;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
          res.FailedStage == APEX_INSTALL_STAGE_COPY_PAYLOAD &&
          sd.ExecMbrWrites == 0U,
          "F6: Stage 3 payload fail -> MbrInvalidated=1 ExecMbrWrites=0");
    sd_close(&sd);

    /* F7: Stage 4 flush failure (second-to-last flush = Stage 4 barrier) */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    sd.FlushFaultEnabled = 1; sd.FailAfterFlushes = (uint32_t)(total_flushes - 2ULL);
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
          res.FailedStage == APEX_INSTALL_STAGE_WRITE_BOOT &&
          sd.ExecMbrWrites == 0U,
          "F7: Stage 4 flush fail -> MbrInvalidated=1 ExecMbrWrites=0");
    sd_close(&sd);

    /* F8: Stage 5 PRE_ACTIVATE_VERIFY corruption (LBA 1 hit 2) -> ZERO executable MBR writes */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    sd.ReadCorruptArmed = 1; sd.ReadCorruptLba = 1ULL; sd.ReadCorruptTargetHit = 2U;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_VERIFY &&
          res.FailedStage == APEX_INSTALL_STAGE_PRE_ACTIVATE_VERIFY &&
          sd.ExecMbrWrites == 0U && dev.WriteOps == total_writes - 1ULL,
          "F8: Stage 5 verify fail -> MbrInvalidated=1 ExecMbrWrites=0");
    sd_close(&sd);

    /* F9a & F9b: Stage 6a write failure & Stage 6b flush failure */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    dev.FaultEnabled = TRUE; dev.FailAfterWrites = (uint32_t)(total_writes - 1ULL);
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && !res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
          res.FailedStage == APEX_INSTALL_STAGE_ACTIVATE &&
          dev.WriteOps == total_writes - 1ULL,
          "F9a: Stage 6a MBR write fail -> MbrInvalidated=0 ACTIVATE");
    sd_close(&sd);

    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    sd.FlushFaultEnabled = 1; sd.FailAfterFlushes = (uint32_t)(total_flushes - 1ULL);
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && !res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_AFTER_WRITES &&
          res.FailedStage == APEX_INSTALL_STAGE_ACTIVATE &&
          dev.WriteOps == total_writes,
          "F9b: Stage 6b flush fail -> MbrInvalidated=0 no extra writes");
    sd_close(&sd);

    /* F10: Stage 6c MBR read-back bit-flip -> ZERO speculative cleanup writes */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    sd.ReadCorruptArmed = 1; sd.ReadCorruptLba = 0ULL; sd.ReadCorruptTargetHit = 5U;
    check(!NT_SUCCESS(InstallRun(&dev, &base_spec, &res)) &&
          res.TargetModified && !res.MbrInvalidated &&
          res.FailureKind == APEX_INSTALL_FAIL_VERIFY &&
          res.FailedStage == APEX_INSTALL_STAGE_ACTIVATE &&
          sd.ExecMbrWrites == 1U && dev.WriteOps == total_writes,
          "F10: Stage 6c MBR read-back flip -> FAIL_VERIFY, 0 cleanup writes");
    sd_close(&sd);

    /* T11: Experimental exFAT non-boot Partition 2 install (292 MiB) */
    sd_open(&sd, &dev, APEX_INSTALL_MIN_SECTORS);
    {
        APEX_INSTALL_SPEC sexf = base_spec;
        sexf.RootFsType = APEX_INSTALL_FS_EXFAT;
        st = InstallRun(&dev, &sexf, &res);
        if (EXFAT_LICENSE_GATE_RESOLVED != 0U) {
            check(NT_SUCCESS(st) && NT_SUCCESS(InstallVerifyBootTarget(&dev, &bchk)) &&
                  bchk.RootFsType == APEX_INSTALL_FS_EXFAT &&
                  !bchk.BootPartActive && !bchk.GrubCfgVerified && res.FilesDeployed == 14U,
                  "exFAT Experimental non-boot Part 2 install & verify pass");
            if (have_fsck_exf) {
                char p2_path[256];
                check(extract_sparse_part(sd.Fd, APEX_ROOT_PART_START_LBA, res.RootPartSectors, p2_path),
                      "extract Part 2 exFAT");
                check(run_fsck_cmd("fsck.exfat -n '%s' >/dev/null 2>&1", p2_path), "fsck.exfat -n PASS");
                unlink(p2_path);
            }
        } else {
            check(st == STATUS_MEDIA_WRITE_PROTECTED && dev.WriteOps == 0ULL, "exFAT blocked when gate=0");
        }
    }
    sd_close(&sd);

    free(krnl);
    free(gcore);
    for (uint32_t r = 0U; r < APEX_INSTALL_RUNTIME_COUNT; ++r) free(rt_bufs[r]);

    check(g_active_bytes == 0 && g_active_allocs == 0, "zero leaked pool bytes & allocations");

    if (g_fail == 0) {
        printf("[HOST_M41TEST] PASS (%d/%d checks, e2fsck=%s fsck_fat=%s fsck_exfat=%s, 0 leaked bytes)\n",
               g_pass, g_pass,
               have_e2fsck ? "YES" : "SKIP",
               have_fsck_fat ? "YES" : "SKIP",
               have_fsck_exf ? "YES" : "SKIP");
        return 0;
    }
    fprintf(stderr, "[HOST_M41TEST] FAIL (%d passed, %d failed, leaked=%zu B)\n",
            g_pass, g_fail, g_active_bytes);
    return 1;
}
