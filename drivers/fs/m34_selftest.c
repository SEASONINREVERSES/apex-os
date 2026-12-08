/* ============================================================================
 * Apex OS Milestone 34 - Kernel-Mode Storage & Writable ext2 Self-Test
 * Runs during APEX_BOOT_TEST regression boot and via 'm34-test' serial command.
 * Emits: [M34_EXT2_PASS] fmt=OK mount=OK dir=OK rw=OK large4g=OK trunc=OK persist=OK fault=OK leaks=0
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_drv.h"
#include "apex_ext2.h"

#define M34_RAM_TAG    0x5234334DU /* 'M34R' */
#define M34_RAM_BYTES  (512U * 1024U)
#define M34_SECTOR_SZ  512U

static NTSTATUS ram_bdev_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    const uint8_t *src = base + (SIZE_T)(lba * M34_SECTOR_SZ);
    uint8_t *dst = (uint8_t *)buf;
    SIZE_T n = (SIZE_T)count * M34_SECTOR_SZ;
    for (SIZE_T i = 0; i < n; ++i) dst[i] = src[i];
    return STATUS_SUCCESS;
}

static NTSTATUS ram_bdev_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    uint8_t *dst = base + (SIZE_T)(lba * M34_SECTOR_SZ);
    const uint8_t *src = (const uint8_t *)buf;
    SIZE_T n = (SIZE_T)count * M34_SECTOR_SZ;
    for (SIZE_T i = 0; i < n; ++i) dst[i] = src[i];
    return STATUS_SUCCESS;
}

static NTSTATUS ram_bdev_flush(APEX_BLOCK_DEV *dev) {
    UNUSED(dev);
    return STATUS_SUCCESS;
}

BOOLEAN M34RunKernelSelfTest(void) {
    HalDisplayString("[M34] Running storage & writable ext2 (>4GiB) self-test...\n");
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    BOOLEAN ok_fmt = FALSE, ok_mount = FALSE, ok_dir = FALSE, ok_rw = FALSE;
    BOOLEAN ok_large4g = FALSE, ok_trunc = FALSE, ok_persist = FALSE, ok_fault = FALSE;

    uint8_t *ram = (uint8_t *)ExAllocatePoolWithTag(M34_RAM_BYTES, M34_RAM_TAG);
    if (!ram) {
        HalDisplayString("[M34_EXT2_FAIL] ram_alloc\n");
        return FALSE;
    }
    for (SIZE_T i = 0; i < M34_RAM_BYTES; ++i) ram[i] = 0U;

    APEX_BLOCK_DEV bdev;
    bdev.SectorCount     = M34_RAM_BYTES / M34_SECTOR_SZ;
    bdev.SectorSize      = M34_SECTOR_SZ;
    bdev.ReadOnly        = FALSE;
    bdev.Context         = ram;
    bdev.ReadSectors     = ram_bdev_read;
    bdev.WriteSectors    = ram_bdev_write;
    bdev.Flush           = ram_bdev_flush;
    bdev.ReadOps         = 0ULL;
    bdev.WriteOps        = 0ULL;
    bdev.FlushOps        = 0ULL;
    bdev.FaultEnabled    = FALSE;
    bdev.FailAfterWrites = 0U;

    if (NT_SUCCESS(Ext2Format(&bdev, 4096U, "APEX_EXT2"))) {
        ok_fmt = TRUE;
    }

    EXT2_VOLUME vol;
    if (ok_fmt && NT_SUCCESS(Ext2Mount(&vol, &bdev, FALSE))) {
        ok_mount = (vol.BlockSize == 4096U && vol.Super.s_magic == EXT2_SUPER_MAGIC);
    }

    if (ok_mount) {
        uint32_t d1 = 0U, d2 = 0U, lk = 0U;
        if (NT_SUCCESS(Ext2Mkdir(&vol, "/apex", 0755U, &d1)) &&
            NT_SUCCESS(Ext2Mkdir(&vol, "/apex/data", 0755U, &d2)) &&
            NT_SUCCESS(Ext2Lookup(&vol, "/apex/data", &lk)) && lk == d2) {
            ok_dir = TRUE;
        }
    }

    uint32_t f_ino = 0U;
    if (ok_dir && NT_SUCCESS(Ext2CreateFile(&vol, "/apex/data/test.bin", 0644U, &f_ino))) {
        static const char msg[] = "APEX_M34_EXT2_OK";
        char rbuf[32];
        uint32_t nw = 0U, nr = 0U;
        if (NT_SUCCESS(Ext2Write(&vol, f_ino, 0ULL, msg, 16U, &nw)) && nw == 16U &&
            NT_SUCCESS(Ext2Read(&vol, f_ino, 0ULL, rbuf, 16U, &nr)) && nr == 16U) {
            BOOLEAN eq = TRUE;
            for (uint32_t i = 0; i < 16U; ++i) {
                if (rbuf[i] != msg[i]) eq = FALSE;
            }
            ok_rw = eq;
        }
    }

    /* > 4 GiB sparse file test (4 GiB + 8 MiB = triple-indirect block!) */
    uint32_t big_ino = 0U;
    const uint64_t big_off = 0x100800000ULL; /* 4,303,355,904 bytes (> 4 GiB) */
    if (ok_rw && NT_SUCCESS(Ext2CreateFile(&vol, "/apex/big4g.bin", 0644U, &big_ino))) {
        static const char pat[16] = "BIG4G_TRIPLEIND";
        char rb[16], hole[16];
        uint32_t nw = 0U, nr = 0U, nh = 0U;
        EXT2_STAT st_big;
        if (NT_SUCCESS(Ext2Write(&vol, big_ino, big_off, pat, 16U, &nw)) && nw == 16U &&
            NT_SUCCESS(Ext2Stat(&vol, big_ino, &st_big)) &&
            st_big.Size == (big_off + 16ULL) &&
            (vol.Super.s_feature_ro_compat & EXT2_FEATURE_RO_COMPAT_LARGE_FILE) != 0U &&
            NT_SUCCESS(Ext2Read(&vol, big_ino, 4096ULL, hole, 16U, &nh)) && nh == 16U &&
            NT_SUCCESS(Ext2Read(&vol, big_ino, big_off, rb, 16U, &nr)) && nr == 16U) {
            BOOLEAN eq = TRUE;
            for (uint32_t i = 0; i < 16U; ++i) {
                if (hole[i] != 0 || rb[i] != pat[i]) eq = FALSE;
            }
            ok_large4g = eq;
        }
    }

    /* Persist across Unmount -> fresh Mount */
    if (ok_large4g && NT_SUCCESS(Ext2Unmount(&vol)) && NT_SUCCESS(Ext2Mount(&vol, &bdev, FALSE))) {
        uint32_t lk_big = 0U;
        EXT2_STAT st_big;
        char rb[16];
        uint32_t nr = 0U;
        if (NT_SUCCESS(Ext2Lookup(&vol, "/apex/big4g.bin", &lk_big)) &&
            NT_SUCCESS(Ext2Stat(&vol, lk_big, &st_big)) &&
            st_big.Size == (big_off + 16ULL) &&
            NT_SUCCESS(Ext2Read(&vol, lk_big, big_off, rb, 16U, &nr)) && nr == 16U &&
            rb[0] == 'B' && rb[14] == 'D') {
            ok_persist = TRUE;
        }
    }

    /* Truncate >4GiB file back to 0 and verify free blocks reclaimed */
    if (ok_persist) {
        uint32_t lk_big = 0U;
        uint32_t fb_before = vol.Super.s_free_blocks_count;
        if (NT_SUCCESS(Ext2Lookup(&vol, "/apex/big4g.bin", &lk_big)) &&
            NT_SUCCESS(Ext2Truncate(&vol, lk_big, 0ULL)) &&
            vol.Super.s_free_blocks_count > fb_before &&
            NT_SUCCESS(Ext2Unlink(&vol, "/apex/big4g.bin"))) {
            ok_trunc = TRUE;
        }
    }

    /* Injected write-fault propagation */
    if (ok_trunc) {
        bdev.FaultEnabled    = TRUE;
        bdev.FailAfterWrites = 0U;
        uint32_t dummy_ino = 0U;
        NTSTATUS fst = Ext2CreateFile(&vol, "/apex/fault.bin", 0644U, &dummy_ino);
        bdev.FaultEnabled = FALSE;
        ok_fault = (fst == STATUS_IO_DEVICE_ERROR);
    }

    if (vol.Mounted) (void)Ext2Unmount(&vol);
    ExFreePoolWithTag(ram, M34_RAM_TAG);

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN ok_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                       (pages_after == pages_before);

    if (ok_fmt && ok_mount && ok_dir && ok_rw && ok_large4g && ok_trunc && ok_persist && ok_fault && ok_leaks) {
        HalDisplayString("[M34_EXT2_PASS] fmt=OK mount=OK dir=OK rw=OK large4g=OK trunc=OK persist=OK fault=OK leaks=0\n");
        return TRUE;
    }

    HalDisplayString("[M34_EXT2_FAIL] ");
    if (!ok_fmt)     HalDisplayString("fmt ");
    if (!ok_mount)   HalDisplayString("mount ");
    if (!ok_dir)     HalDisplayString("dir ");
    if (!ok_rw)      HalDisplayString("rw ");
    if (!ok_large4g) HalDisplayString("large4g ");
    if (!ok_trunc)   HalDisplayString("trunc ");
    if (!ok_persist) HalDisplayString("persist ");
    if (!ok_fault)   HalDisplayString("fault ");
    if (!ok_leaks)   HalDisplayString("leaks ");
    HalDisplayString("\n");
    return FALSE;
}
