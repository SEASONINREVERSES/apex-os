#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#include "apex_types.h"
#include "apex_ext2.h"

/* Host pool allocator with leak & tag accounting */
typedef struct _HOST_POOL_HDR {
    uint32_t Magic;
    ULONG    Tag;
    SIZE_T   Size;
} HOST_POOL_HDR;

#define HOST_POOL_MAGIC 0x4D333450U
static SIZE_T g_HostAllocBytes  = 0U;
static ULONG  g_HostAllocCount  = 0U;
static ULONG  g_HostTagMismatch = 0U;

PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    if (size == 0U) return NULL;
    HOST_POOL_HDR *h = (HOST_POOL_HDR *)calloc(1U, sizeof(HOST_POOL_HDR) + size);
    if (!h) return NULL;
    h->Magic = HOST_POOL_MAGIC;
    h->Tag   = tag;
    h->Size  = size;
    g_HostAllocBytes += size;
    g_HostAllocCount++;
    return (PVOID)(h + 1);
}

void ExFreePoolWithTag(PVOID ptr, ULONG tag) {
    if (!ptr) return;
    HOST_POOL_HDR *h = ((HOST_POOL_HDR *)ptr) - 1;
    if (h->Magic != HOST_POOL_MAGIC) {
        fprintf(stderr, "[HOST_M34TEST] FATAL: corrupt pool header\n");
        exit(1);
    }
    if (tag != 0U && h->Tag != tag) g_HostTagMismatch++;
    g_HostAllocBytes -= h->Size;
    g_HostAllocCount--;
    h->Magic = 0U;
    free(h);
}

static int g_Pass = 0;
static int g_Fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_Pass++; } \
    else { g_Fail++; fprintf(stderr, "[HOST_M34TEST] FAIL: %s (line %d)\n", (msg), __LINE__); } \
} while (0)

/* File-backed 64-bit host block device (supports real mke2fs + e2fsck images) */
typedef struct _FILE_BDEV_CTX {
    int fd;
} FILE_BDEV_CTX;

static NTSTATUS file_bdev_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t cnt, void *buf) {
    FILE_BDEV_CTX *ctx = (FILE_BDEV_CTX *)dev->Context;
    size_t n = (size_t)cnt * (size_t)dev->SectorSize;
    ssize_t r = pread(ctx->fd, buf, n, (off_t)(lba * (uint64_t)dev->SectorSize));
    return (r == (ssize_t)n) ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR;
}

static NTSTATUS file_bdev_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t cnt, const void *buf) {
    FILE_BDEV_CTX *ctx = (FILE_BDEV_CTX *)dev->Context;
    size_t n = (size_t)cnt * (size_t)dev->SectorSize;
    ssize_t w = pwrite(ctx->fd, buf, n, (off_t)(lba * (uint64_t)dev->SectorSize));
    return (w == (ssize_t)n) ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR;
}

static NTSTATUS file_bdev_flush(APEX_BLOCK_DEV *dev) {
    FILE_BDEV_CTX *ctx = (FILE_BDEV_CTX *)dev->Context;
    return (fsync(ctx->fd) == 0) ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR;
}

/* RAM-backed block device for fast standalone format/fault tests */
static NTSTATUS ram_bdev_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t cnt, void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    memcpy(buf, base + (size_t)(lba * 512ULL), (size_t)cnt * 512U);
    return STATUS_SUCCESS;
}

static NTSTATUS ram_bdev_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t cnt, const void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    memcpy(base + (size_t)(lba * 512ULL), buf, (size_t)cnt * 512U);
    return STATUS_SUCCESS;
}

static NTSTATUS ram_bdev_flush(APEX_BLOCK_DEV *dev) {
    (void)dev;
    return STATUS_SUCCESS;
}

int main(void) {
    /* M34-T01: Format + Mount/Unmount on 2 MiB RAM block device */
    size_t ram_sz = 2U * 1024U * 1024U;
    uint8_t *ram = (uint8_t *)calloc(1U, ram_sz);
    CHECK(ram != NULL, "M34-T01: alloc 2 MiB RAM disk");

    APEX_BLOCK_DEV bdev = {0};
    bdev.SectorCount  = ram_sz / 512U;
    bdev.SectorSize   = 512U;
    bdev.Context      = ram;
    bdev.ReadSectors  = ram_bdev_read;
    bdev.WriteSectors = ram_bdev_write;
    bdev.Flush        = ram_bdev_flush;

    CHECK(NT_SUCCESS(Ext2Format(&bdev, 4096U, "APEX_RAM")), "M34-T01: Ext2Format 4K");
    EXT2_VOLUME vol = {0};
    CHECK(NT_SUCCESS(Ext2Mount(&vol, &bdev, FALSE)), "M34-T01: Ext2Mount RW");
    CHECK(vol.BlockSize == 4096U && vol.Super.s_magic == EXT2_SUPER_MAGIC, "M34-T01: valid superblock");
    CHECK((vol.Super.s_state & EXT2_VALID_FS) == 0U, "M34-T01: dirty flag set while mounted");

    /* M34-T02: Negative superblock & feature flag validation */
    EXT2_SUPER_BLOCK saved_sb;
    memcpy(&saved_sb, ram + EXT2_SUPER_OFFSET, sizeof(saved_sb));
    uint8_t bad_ram[65536];
    memset(bad_ram, 0, sizeof(bad_ram));
    APEX_BLOCK_DEV bad_bdev = bdev;
    bad_bdev.SectorCount = sizeof(bad_ram) / 512U;
    bad_bdev.Context = bad_ram;
    EXT2_VOLUME bad_vol = {0};
    CHECK(!NT_SUCCESS(Ext2Mount(&bad_vol, &bad_bdev, FALSE)), "M34-T02: reject zeroed bad magic");

    EXT2_SUPER_BLOCK incompat_sb = saved_sb;
    incompat_sb.s_feature_incompat |= 0x0040U; /* EXT4 extents unsupported */
    memcpy(bad_ram + EXT2_SUPER_OFFSET, &incompat_sb, sizeof(incompat_sb));
    CHECK(Ext2Mount(&bad_vol, &bad_bdev, FALSE) == STATUS_NOT_SUPPORTED, "M34-T02: reject unsupported INCOMPAT");

    /* M34-T03: Directory hierarchy, Lookup, ReadDir */
    uint32_t d1 = 0U, d2 = 0U, lk = 0U;
    CHECK(NT_SUCCESS(Ext2Mkdir(&vol, "/work", 0755U, &d1)), "M34-T03: mkdir /work");
    CHECK(NT_SUCCESS(Ext2Mkdir(&vol, "/work/sub", 0755U, &d2)), "M34-T03: mkdir /work/sub");
    CHECK(Ext2Mkdir(&vol, "/work/sub", 0755U, &lk) == STATUS_OBJECT_NAME_COLLISION, "M34-T03: reject dup mkdir");
    CHECK(NT_SUCCESS(Ext2Lookup(&vol, "/work/sub", &lk)) && lk == d2, "M34-T03: lookup /work/sub");
    EXT2_DIRENT ents[8];
    uint32_t ecnt = 0U;
    CHECK(NT_SUCCESS(Ext2ReadDir(&vol, d1, ents, 8U, &ecnt)) && ecnt == 3U, "M34-T03: /work has ., .., sub");

    /* M34-T04: File create, direct-block unaligned RW & Stat */
    uint32_t f1 = 0U;
    CHECK(NT_SUCCESS(Ext2CreateFile(&vol, "/work/sub/hello.txt", 0644U, &f1)), "M34-T04: create hello.txt");
    uint8_t wbuf[12000], rbuf[12000];
    for (size_t i = 0; i < sizeof(wbuf); ++i) wbuf[i] = (uint8_t)((i * 37U + 11U) & 0xFFU);
    uint32_t nw = 0U, nr = 0U;
    CHECK(NT_SUCCESS(Ext2Write(&vol, f1, 137ULL, wbuf, sizeof(wbuf), &nw)) && nw == sizeof(wbuf), "M34-T04: unaligned write");
    CHECK(NT_SUCCESS(Ext2Read(&vol, f1, 137ULL, rbuf, sizeof(rbuf), &nr)) && nr == sizeof(rbuf), "M34-T04: unaligned read");
    CHECK(memcmp(wbuf, rbuf, sizeof(wbuf)) == 0, "M34-T04: direct data exact match");
    EXT2_STAT st1 = {0};
    CHECK(NT_SUCCESS(Ext2Stat(&vol, f1, &st1)) && st1.Size == (137ULL + sizeof(wbuf)), "M34-T04: stat size exact");

    /* M34-T05: Single-indirect (i_block[12]) & double-indirect (i_block[13]) RW */
    uint32_t f_ind = 0U;
    CHECK(NT_SUCCESS(Ext2CreateFile(&vol, "/work/indirect.bin", 0644U, &f_ind)), "M34-T05: create indirect.bin");
    uint8_t p1[512], p2[512], out1[512], out2[512];
    memset(p1, 0x5AU, sizeof(p1));
    memset(p2, 0xA5U, sizeof(p2));
    uint64_t off_sind = 15ULL * 4096ULL;                /* single indirect */
    uint64_t off_dind = (12ULL + 1024ULL + 5ULL) * 4096ULL; /* double indirect */
    CHECK(NT_SUCCESS(Ext2Write(&vol, f_ind, off_sind, p1, sizeof(p1), &nw)) && nw == sizeof(p1), "M34-T05: write single-ind");
    CHECK(NT_SUCCESS(Ext2Write(&vol, f_ind, off_dind, p2, sizeof(p2), &nw)) && nw == sizeof(p2), "M34-T05: write double-ind");
    CHECK(NT_SUCCESS(Ext2Read(&vol, f_ind, off_sind, out1, sizeof(out1), &nr)) && memcmp(p1, out1, sizeof(p1)) == 0, "M34-T05: read single-ind");
    CHECK(NT_SUCCESS(Ext2Read(&vol, f_ind, off_dind, out2, sizeof(out2), &nr)) && memcmp(p2, out2, sizeof(p2)) == 0, "M34-T05: read double-ind");

    /* M34-T06: > 4 GiB large file (triple-indirect i_block[14] + LARGE_FILE flag + sparse holes) */
    uint32_t f_big = 0U;
    CHECK(NT_SUCCESS(Ext2CreateFile(&vol, "/work/large4g.bin", 0644U, &f_big)), "M34-T06: create large4g.bin");
    const uint64_t off_4g = 0x100800000ULL; /* 4 GiB + 8 MiB */
    const char *tag4g = "APEX_OS_EXT2_OVER_4GIB_VERIFIED!";
    CHECK(NT_SUCCESS(Ext2Write(&vol, f_big, off_4g, tag4g, 32U, &nw)) && nw == 32U, "M34-T06: write at >4GiB");
    EXT2_STAT st_big = {0};
    CHECK(NT_SUCCESS(Ext2Stat(&vol, f_big, &st_big)) && st_big.Size == (off_4g + 32ULL), "M34-T06: 64-bit size >4GiB");
    CHECK((vol.Super.s_feature_ro_compat & EXT2_FEATURE_RO_COMPAT_LARGE_FILE) != 0U, "M34-T06: LARGE_FILE flag set");
    uint8_t hole_buf[64], big_rb[32];
    memset(hole_buf, 0xFF, sizeof(hole_buf));
    CHECK(NT_SUCCESS(Ext2Read(&vol, f_big, 1024ULL * 1024ULL, hole_buf, 64U, &nr)) && nr == 64U, "M34-T06: read sparse hole");
    uint8_t zero64[64] = {0};
    CHECK(memcmp(hole_buf, zero64, 64U) == 0, "M34-T06: sparse hole is all zeros");
    CHECK(NT_SUCCESS(Ext2Read(&vol, f_big, off_4g, big_rb, 32U, &nr)) && nr == 32U &&
          memcmp(big_rb, tag4g, 32U) == 0, "M34-T06: readback >4GiB exact");

    /* M34-T07: Truncate >4GiB file & reclaim blocks */
    uint32_t fb_before = vol.Super.s_free_blocks_count;
    CHECK(NT_SUCCESS(Ext2Truncate(&vol, f_big, 0ULL)), "M34-T07: truncate large4g to 0");
    CHECK(vol.Super.s_free_blocks_count > fb_before, "M34-T07: indirect & data blocks reclaimed");
    CHECK(NT_SUCCESS(Ext2Stat(&vol, f_big, &st_big)) && st_big.Size == 0ULL && st_big.Blocks512 == 0U, "M34-T07: size & blocks 0");

    /* M34-T08: Unlink & Rmdir (reject non-empty dir) */
    CHECK(Ext2Rmdir(&vol, "/work/sub") == STATUS_DIRECTORY_NOT_EMPTY, "M34-T08: reject non-empty rmdir");
    CHECK(NT_SUCCESS(Ext2Unlink(&vol, "/work/sub/hello.txt")), "M34-T08: unlink hello.txt");
    CHECK(NT_SUCCESS(Ext2Rmdir(&vol, "/work/sub")), "M34-T08: rmdir empty /work/sub");
    CHECK(Ext2Lookup(&vol, "/work/sub", &lk) == STATUS_OBJECT_NAME_NOT_FOUND, "M34-T08: /work/sub gone");

    /* M34-T09: Persistence across Sync + Unmount + fresh Mount */
    CHECK(NT_SUCCESS(Ext2Write(&vol, f_big, off_4g, tag4g, 32U, &nw)) && nw == 32U, "M34-T09: rewrite >4GiB");
    CHECK(NT_SUCCESS(Ext2Unmount(&vol)), "M34-T09: unmount cleanly");
    CHECK(NT_SUCCESS(Ext2Mount(&vol, &bdev, FALSE)), "M34-T09: remount cleanly");
    CHECK(NT_SUCCESS(Ext2Lookup(&vol, "/work/large4g.bin", &lk)), "M34-T09: lookup after remount");
    memset(big_rb, 0, sizeof(big_rb));
    CHECK(NT_SUCCESS(Ext2Read(&vol, lk, off_4g, big_rb, 32U, &nr)) && memcmp(big_rb, tag4g, 32U) == 0, "M34-T09: >4GiB persisted");

    /* M34-T10: Write-fault injection & clean error propagation */
    bdev.FaultEnabled    = TRUE;
    bdev.FailAfterWrites = 0U;
    uint32_t f_fail = 0U;
    CHECK(Ext2CreateFile(&vol, "/work/fail.txt", 0644U, &f_fail) == STATUS_IO_DEVICE_ERROR, "M34-T10: write fault returns IO_DEVICE_ERROR");
    bdev.FaultEnabled = FALSE;
    CHECK(NT_SUCCESS(Ext2Unmount(&vol)), "M34-T10: unmount after fault");
    free(ram);

    /* M34-T11: Real mke2fs -t ext2 -b 4096 + >4GiB file + e2fsck -fn oracle! */
    const char *img_path = "/tmp/apex_m34_oracle.ext2";
    unlink(img_path);
    int fd = open(img_path, O_CREAT | O_RDWR | O_TRUNC, 0600);
    CHECK(fd >= 0, "M34-T11: create 16 MiB oracle image");
    if (fd >= 0) {
        uint64_t img_sz = 16ULL * 1024ULL * 1024ULL;
        CHECK(ftruncate(fd, (off_t)img_sz) == 0, "M34-T11: ftruncate 16 MiB");
        close(fd);
        int rc_mk = system("mke2fs -q -F -t ext2 -b 4096 /tmp/apex_m34_oracle.ext2");
        CHECK(rc_mk == 0, "M34-T11: mke2fs -t ext2 -b 4096 succeeded");

        fd = open(img_path, O_RDWR);
        CHECK(fd >= 0, "M34-T11: reopen oracle image");
        FILE_BDEV_CTX fctx = { .fd = fd };
        APEX_BLOCK_DEV fbdev = {0};
        fbdev.SectorCount  = img_sz / 512ULL;
        fbdev.SectorSize   = 512U;
        fbdev.Context      = &fctx;
        fbdev.ReadSectors  = file_bdev_read;
        fbdev.WriteSectors = file_bdev_write;
        fbdev.Flush        = file_bdev_flush;

        EXT2_VOLUME fvol = {0};
        CHECK(NT_SUCCESS(Ext2Mount(&fvol, &fbdev, FALSE)), "M34-T11: mount real mke2fs ext2 image");
        uint32_t od = 0U, of1 = 0U, of4g = 0U;
        CHECK(NT_SUCCESS(Ext2Mkdir(&fvol, "/apex_m34", 0755U, &od)), "M34-T11: mkdir on mke2fs image");
        CHECK(NT_SUCCESS(Ext2CreateFile(&fvol, "/apex_m34/note.txt", 0644U, &of1)), "M34-T11: create note.txt");
        CHECK(NT_SUCCESS(Ext2Write(&fvol, of1, 0ULL, "hello-ext2\n", 11U, &nw)) && nw == 11U, "M34-T11: write note.txt");
        CHECK(NT_SUCCESS(Ext2CreateFile(&fvol, "/apex_m34/over4g.dat", 0644U, &of4g)), "M34-T11: create over4g.dat");
        CHECK(NT_SUCCESS(Ext2Write(&fvol, of4g, off_4g, tag4g, 32U, &nw)) && nw == 32U, "M34-T11: write >4GiB on mke2fs image");
        CHECK(NT_SUCCESS(Ext2Unmount(&fvol)), "M34-T11: unmount mke2fs image");
        close(fd);

        int rc_fsck = system("e2fsck -f -n /tmp/apex_m34_oracle.ext2 >/dev/null 2>&1");
        CHECK(rc_fsck == 0, "M34-T11: e2fsck -fn PASSED with 0 errors on >4GiB ext2 image");
        unlink(img_path);
    }

    CHECK(g_HostAllocBytes == 0U && g_HostAllocCount == 0U && g_HostTagMismatch == 0U,
          "M34-T11: zero leaked pool bytes and zero tag mismatches");

    if (g_Fail == 0) {
        printf("[HOST_M34TEST] PASS (%d/%d M34-T01..T11 checks passed, e2fsck=OK, 0 leaked bytes)\n",
               g_Pass, g_Pass);
        return 0;
    }
    fprintf(stderr, "[HOST_M34TEST] FAIL (%d passed, %d failed)\n", g_Pass, g_Fail);
    return 1;
}
