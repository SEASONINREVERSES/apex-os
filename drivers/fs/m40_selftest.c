/* ============================================================================
 * Apex OS Milestone 40 (0.4.11) - Kernel-Mode exFAT Volume & Safety Gate Self-Test
 * Runs during APEX_BOOT_TEST regression boot and via 'm40-test' serial command.
 * Emits: [M40_EXFAT_PASS] mount=OK upcase=OK rw=OK nofatchain=OK dirty=OK neg=OK gate=RESOLVED_EXP leaks=0
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_drv.h"
#include "apex_exfat.h"

#define M40_RAM_TAG    0x5230344DU /* 'M40R' */
#define M40_RAM_BYTES  (256U * 1024U)
#define M40_SECTOR_SZ  512U

static NTSTATUS m40_ram_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    const uint8_t *src = base + (SIZE_T)(lba * M40_SECTOR_SZ);
    uint8_t *dst = (uint8_t *)buf;
    SIZE_T n = (SIZE_T)count * M40_SECTOR_SZ;
    for (SIZE_T i = 0; i < n; ++i) dst[i] = src[i];
    dev->ReadOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS m40_ram_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    if (dev->FaultEnabled) {
        if (dev->FailAfterWrites == 0U) return STATUS_DATA_ERROR;
        dev->FailAfterWrites--;
    }
    uint8_t *dst = base + (SIZE_T)(lba * M40_SECTOR_SZ);
    const uint8_t *src = (const uint8_t *)buf;
    SIZE_T n = (SIZE_T)count * M40_SECTOR_SZ;
    for (SIZE_T i = 0; i < n; ++i) dst[i] = src[i];
    dev->WriteOps++;
    return STATUS_SUCCESS;
}

static NTSTATUS m40_ram_flush(APEX_BLOCK_DEV *dev) {
    dev->FlushOps++;
    return STATUS_SUCCESS;
}

BOOLEAN M40RunKernelSelfTest(void) {
    HalDisplayString("[M40] Running exFAT volume & safety gate self-test...\n");
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    BOOLEAN ok_mount = FALSE, ok_upcase = FALSE, ok_rw = FALSE;
    BOOLEAN ok_nfc = FALSE, ok_dirty = FALSE, ok_neg = FALSE, ok_gate = FALSE;

    uint8_t *ram = (uint8_t *)ExAllocatePoolWithTag(M40_RAM_BYTES, M40_RAM_TAG);
    if (!ram) {
        HalDisplayString("[M40_EXFAT_FAIL] ram_alloc\n");
        return FALSE;
    }
    for (SIZE_T i = 0; i < M40_RAM_BYTES; ++i) ram[i] = 0U;

    APEX_BLOCK_DEV bdev;
    bdev.SectorCount     = M40_RAM_BYTES / M40_SECTOR_SZ;
    bdev.SectorSize      = M40_SECTOR_SZ;
    bdev.ReadOnly        = FALSE;
    bdev.Context         = ram;
    bdev.ReadSectors     = m40_ram_read;
    bdev.WriteSectors    = m40_ram_write;
    bdev.Flush           = m40_ram_flush;
    bdev.ReadOps         = 0ULL;
    bdev.WriteOps        = 0ULL;
    bdev.FlushOps        = 0ULL;
    bdev.FaultEnabled    = FALSE;
    bdev.FailAfterWrites = 0U;

    EXFAT_VOLUME vol;
    if (NT_SUCCESS(ExfatFormat(&bdev, 4096U, "APEX_EXFAT"))) {
        /* M40-T12: Owner-resolved gate (1U, Experimental): default RW allowed; explicit RO enforced */
        NTSTATUS st_gate_rw = ExfatMount(&vol, &bdev, FALSE);
        BOOLEAN rw_ok = (NT_SUCCESS(st_gate_rw) && !vol.ReadOnly);
        if (NT_SUCCESS(st_gate_rw)) {
            ExfatUnmount(&vol);
        }
        NTSTATUS st_gate_ro = ExfatMount(&vol, &bdev, TRUE);
        if (EXFAT_LICENSE_GATE_RESOLVED == 1U && rw_ok &&
            NT_SUCCESS(st_gate_ro) && vol.ReadOnly &&
            ExfatCreateFile(&vol, "/ro_block.txt") == STATUS_MEDIA_WRITE_PROTECTED) {
            ok_gate = TRUE;
        }
        if (NT_SUCCESS(st_gate_ro)) {
            ExfatUnmount(&vol);
        }

        /* Mount under explicit qualification flag for RW tests */
        if (NT_SUCCESS(ExfatMountEx(&vol, &bdev, EXFAT_MOUNT_RW_QUAL_TEST))) {
            ok_mount = (!vol.ReadOnly && vol.BytesPerCluster == 4096U);
        }
    }

    /* M40-T04 & M40-T05: Upcase lookup + CRUD */
    if (ok_mount) {
        static const char payload[] = "APEX_M40_EXFAT_OK";
        char rbuf[32];
        uint32_t nw = 0U, nr = 0U;
        EXFAT_STAT st_file;
        if (NT_SUCCESS(ExfatMkdir(&vol, "/Docs")) &&
            NT_SUCCESS(ExfatCreateFile(&vol, "/Docs/Caf\xC3\xA9.txt")) &&
            NT_SUCCESS(ExfatWrite(&vol, "/DOCS/CAF\xC3\x89.TXT", 0ULL, payload, 17U, &nw)) &&
            nw == 17U &&
            NT_SUCCESS(ExfatRead(&vol, "/docs/caf\xC3\xA9.txt", 0ULL, rbuf, 17U, &nr)) &&
            nr == 17U) {
            BOOLEAN eq = TRUE;
            for (uint32_t i = 0U; i < 17U; ++i) {
                if (rbuf[i] != payload[i]) eq = FALSE;
            }
            if (eq) ok_upcase = TRUE;
        }

        if (ok_upcase &&
            NT_SUCCESS(ExfatTruncate(&vol, "/Docs/Caf\xC3\xA9.txt", 8U)) &&
            NT_SUCCESS(ExfatStatPath(&vol, "/Docs/Caf\xC3\xA9.txt", &st_file)) &&
            st_file.DataLength == 8ULL &&
            NT_SUCCESS(ExfatRename(&vol, "/Docs/Caf\xC3\xA9.txt", "/Docs/Renamed.txt")) &&
            NT_SUCCESS(ExfatUnlink(&vol, "/Docs/Renamed.txt")) &&
            NT_SUCCESS(ExfatRmdir(&vol, "/Docs"))) {
            ok_rw = TRUE;
        }
    }

    /* M40-T07: NoFatChain -> FAT-chained transition under fragmentation */
    if (ok_rw) {
        uint8_t blk_a[512], blk_b[512], rd[512];
        for (uint32_t i = 0U; i < 512U; ++i) {
            blk_a[i] = (uint8_t)(i & 0xFFU);
            blk_b[i] = (uint8_t)((i ^ 0x5AU) & 0xFFU);
        }
        uint32_t nw = 0U, nr = 0U;
        EXFAT_STAT st_a1, st_a2;
        if (NT_SUCCESS(ExfatCreateFile(&vol, "/fragA.bin")) &&
            NT_SUCCESS(ExfatCreateFile(&vol, "/blocker.bin")) &&
            NT_SUCCESS(ExfatWrite(&vol, "/fragA.bin", 0ULL, blk_a, 512U, &nw)) &&
            NT_SUCCESS(ExfatStatPath(&vol, "/fragA.bin", &st_a1)) &&
            (st_a1.SecondaryFlags & EXFAT_FLAG_NO_FAT_CHAIN) != 0U &&
            NT_SUCCESS(ExfatWrite(&vol, "/blocker.bin", 0ULL, blk_b, 512U, &nw)) &&
            NT_SUCCESS(ExfatWrite(&vol, "/fragA.bin", 4096ULL, blk_b, 512U, &nw)) &&
            NT_SUCCESS(ExfatStatPath(&vol, "/fragA.bin", &st_a2)) &&
            (st_a2.SecondaryFlags & EXFAT_FLAG_NO_FAT_CHAIN) == 0U &&
            NT_SUCCESS(ExfatRead(&vol, "/fragA.bin", 4096ULL, rd, 512U, &nr)) &&
            nr == 512U) {
            BOOLEAN eq = TRUE;
            for (uint32_t i = 0U; i < 512U; ++i) {
                if (rd[i] != blk_b[i]) eq = FALSE;
            }
            ok_nfc = eq;
        }
        ExfatUnmount(&vol);
    }

    /* M40-T09: Fault-injected dirty flag refuses RW mount, allows RO mount */
    if (ok_nfc && NT_SUCCESS(ExfatMountEx(&vol, &bdev, EXFAT_MOUNT_RW_QUAL_TEST))) {
        uint32_t nw = 0U;
        static const char tag[] = "DIRTY";
        bdev.FaultEnabled    = TRUE;
        bdev.FailAfterWrites = 4U; /* allow dirty-bit write, then fail mid-operation */
        (void)ExfatWrite(&vol, "/fragA.bin", 0ULL, tag, 5U, &nw);
        bdev.FaultEnabled = FALSE;
        /* Simulate crash without clean unmount: free only UpcaseTable */
        if (vol.UpcaseTable) {
            ExFreePoolWithTag(vol.UpcaseTable, 0x46584541U);
            vol.UpcaseTable = NULL;
        }
        vol.Mounted = FALSE;

        EXFAT_VOLUME v2;
        NTSTATUS st_rw = ExfatMountEx(&v2, &bdev, EXFAT_MOUNT_RW_QUAL_TEST);
        NTSTATUS st_ro = ExfatMount(&v2, &bdev, TRUE);
        if (st_rw == STATUS_MEDIA_WRITE_PROTECTED && NT_SUCCESS(st_ro) && v2.ReadOnly) {
            ok_dirty = TRUE;
            ExfatUnmount(&v2);
        }
    }

    /* M40-T03: Negative boot checksum rejection */
    if (ok_dirty) {
        ram[11U * M40_SECTOR_SZ] ^= 0xFFU; /* corrupt boot checksum sector */
        EXFAT_VOLUME vbad;
        if (ExfatMount(&vbad, &bdev, TRUE) == STATUS_DATA_ERROR) {
            ok_neg = TRUE;
        }
    }

    ExFreePoolWithTag(ram, M40_RAM_TAG);

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN no_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                       (pages_after == pages_before);

    BOOLEAN all_ok = (ok_mount && ok_upcase && ok_rw && ok_nfc &&
                      ok_dirty && ok_neg && ok_gate && no_leaks);
    if (all_ok) {
        HalDisplayString("[M40_EXFAT_PASS] mount=OK upcase=OK rw=OK nofatchain=OK dirty=OK neg=OK gate=RESOLVED_EXP leaks=0\n");
    } else {
        HalDisplayString("[M40_EXFAT_FAIL] self-test failed\n");
    }
    return all_ok;
}
