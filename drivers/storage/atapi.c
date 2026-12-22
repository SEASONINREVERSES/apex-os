#include "apex_types.h"
#include "apex_hal.h"
#include "apex_atapi.h"
#ifdef __x86_64__
#include "apex_blk.h"
#endif

#ifndef STATUS_NO_SUCH_DEVICE
#define STATUS_NO_SUCH_DEVICE  ((NTSTATUS)0xC000000EL)
#endif
#ifndef STATUS_IO_DEVICE_ERROR
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185L)
#endif

#define ATA_REG_DATA        0U
#define ATA_REG_FEATURES    1U
#define ATA_REG_SECCOUNT    2U
#define ATA_REG_LBA0        3U
#define ATA_REG_LBA1        4U
#define ATA_REG_LBA2        5U
#define ATA_REG_HDDEVSEL    6U
#define ATA_REG_COMMAND     7U
#define ATA_REG_STATUS      7U

#define ATA_CMD_IDENTIFY        0xECU
#define ATA_CMD_IDENTIFY_PACKET 0xA1U
#define ATA_CMD_PACKET          0xA0U

#define ATA_SR_BSY          0x80U
#define ATA_SR_DRDY         0x40U
#define ATA_SR_DF           0x20U
#define ATA_SR_DRQ          0x08U
#define ATA_SR_ERR          0x01U

static APEX_ATAPI_INFO g_AtapiInfo;

static inline uint16_t atapi_inw(uint16_t port) {
    uint16_t val;
    __asm__ __volatile__ ("inw %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void atapi_outw(uint16_t port, uint16_t val) {
    __asm__ __volatile__ ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static void atapi_delay400ns(uint16_t ctrl) {
    (void)HalInByte(ctrl);
    (void)HalInByte(ctrl);
    (void)HalInByte(ctrl);
    (void)HalInByte(ctrl);
}

static BOOLEAN atapi_wait_not_busy(uint16_t io) {
    for (ULONG i = 0; i < 1000000U; ++i) {
        uint8_t st = HalInByte((uint16_t)(io + ATA_REG_STATUS));
        if ((st & ATA_SR_BSY) == 0U) return TRUE;
    }
    return FALSE;
}

static BOOLEAN atapi_wait_drq(uint16_t io) {
    for (ULONG i = 0; i < 1000000U; ++i) {
        uint8_t st = HalInByte((uint16_t)(io + ATA_REG_STATUS));
        if (st & (ATA_SR_ERR | ATA_SR_DF)) return FALSE;
        if ((st & ATA_SR_BSY) == 0U && (st & ATA_SR_DRQ) != 0U) return TRUE;
    }
    return FALSE;
}

static BOOLEAN atapi_probe_device(uint16_t io, uint16_t ctrl, uint8_t drive_sel) {
    /* Disable IDE IRQ on this channel while using PIO polling */
    HalOutByte(ctrl, 0x02U);
    HalOutByte((uint16_t)(io + ATA_REG_HDDEVSEL), drive_sel);
    atapi_delay400ns(ctrl);

    uint8_t st0 = HalInByte((uint16_t)(io + ATA_REG_STATUS));
    if (st0 == 0xFFU) return FALSE; /* Floating bus */

    /* Clear LBA/SecCount and issue IDENTIFY (0xEC) to trigger ATAPI signature */
    HalOutByte((uint16_t)(io + ATA_REG_SECCOUNT), 0U);
    HalOutByte((uint16_t)(io + ATA_REG_LBA0), 0U);
    HalOutByte((uint16_t)(io + ATA_REG_LBA1), 0U);
    HalOutByte((uint16_t)(io + ATA_REG_LBA2), 0U);
    HalOutByte((uint16_t)(io + ATA_REG_COMMAND), ATA_CMD_IDENTIFY);
    atapi_delay400ns(ctrl);

    uint8_t st = HalInByte((uint16_t)(io + ATA_REG_STATUS));
    if (st == 0U || st == 0xFFU) return FALSE;
    if (!atapi_wait_not_busy(io)) return FALSE;

    uint8_t cl = HalInByte((uint16_t)(io + ATA_REG_LBA1));
    uint8_t ch = HalInByte((uint16_t)(io + ATA_REG_LBA2));
    BOOLEAN is_atapi = ((cl == 0x14U && ch == 0xEBU) || (cl == 0x69U && ch == 0x96U));
    if (!is_atapi) return FALSE;

    /* Issue IDENTIFY PACKET DEVICE (0xA1) */
    HalOutByte((uint16_t)(io + ATA_REG_HDDEVSEL), drive_sel);
    atapi_delay400ns(ctrl);
    HalOutByte((uint16_t)(io + ATA_REG_COMMAND), ATA_CMD_IDENTIFY_PACKET);
    atapi_delay400ns(ctrl);
    if (!atapi_wait_drq(io)) return FALSE;

    uint16_t ident[256];
    for (ULONG i = 0; i < 256U; ++i) {
        ident[i] = atapi_inw((uint16_t)(io + ATA_REG_DATA));
    }

    g_AtapiInfo.Present  = TRUE;
    g_AtapiInfo.IoBase   = io;
    g_AtapiInfo.CtrlBase = ctrl;
    g_AtapiInfo.DriveSel = drive_sel;
    for (ULONG i = 0; i < 20U; ++i) {
        uint16_t w = ident[27U + i];
        g_AtapiInfo.Model[i * 2U]     = (char)((w >> 8) & 0xFFU);
        g_AtapiInfo.Model[i * 2U + 1U] = (char)(w & 0xFFU);
    }
    g_AtapiInfo.Model[40] = '\0';
    int end = 39;
    while (end >= 0 && (g_AtapiInfo.Model[end] == ' ' || g_AtapiInfo.Model[end] == '\0')) {
        g_AtapiInfo.Model[end] = '\0';
        end--;
    }
    return TRUE;
}

#ifdef __x86_64__
static void atapi_register_blk(void);
#endif

NTSTATUS AtapiDriverEntry(void) {
    g_AtapiInfo.Present = FALSE;
    g_AtapiInfo.IoBase = 0U;
    g_AtapiInfo.CtrlBase = 0U;
    g_AtapiInfo.DriveSel = 0U;
    g_AtapiInfo.Model[0] = '\0';

    /* Probe Secondary Master (QEMU -cdrom default), Secondary Slave, Primary Slave */
    static const struct { uint16_t io; uint16_t ctrl; uint8_t sel; } candidates[3] = {
        { 0x170U, 0x376U, 0xA0U },
        { 0x170U, 0x376U, 0xB0U },
        { 0x1F0U, 0x3F6U, 0xB0U }
    };

    for (ULONG i = 0; i < 3U; ++i) {
        if (atapi_probe_device(candidates[i].io, candidates[i].ctrl, candidates[i].sel)) {
            HalDisplayString("[ATAPI] CD-ROM detected: ");
            HalDisplayString(g_AtapiInfo.Model[0] ? g_AtapiInfo.Model : "ATAPI CD-ROM");
            HalDisplayString("\n");
#ifdef __x86_64__
            atapi_register_blk();
#endif
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_SUCH_DEVICE;
}

BOOLEAN AtapiIsPresent(void) {
    return g_AtapiInfo.Present;
}

const APEX_ATAPI_INFO *AtapiGetInfo(void) {
    return &g_AtapiInfo;
}

static NTSTATUS atapi_read_sector_once(uint32_t lba, void *buf2048) {
    uint16_t io   = g_AtapiInfo.IoBase;
    uint16_t ctrl = g_AtapiInfo.CtrlBase;

    HalOutByte(ctrl, 0x02U);
    HalOutByte((uint16_t)(io + ATA_REG_HDDEVSEL), g_AtapiInfo.DriveSel);
    atapi_delay400ns(ctrl);
    if (!atapi_wait_not_busy(io)) return STATUS_IO_DEVICE_ERROR;

    HalOutByte((uint16_t)(io + ATA_REG_FEATURES), 0U);
    HalOutByte((uint16_t)(io + ATA_REG_LBA1), (uint8_t)(ATAPI_SECTOR_SIZE & 0xFFU));
    HalOutByte((uint16_t)(io + ATA_REG_LBA2), (uint8_t)((ATAPI_SECTOR_SIZE >> 8) & 0xFFU));
    HalOutByte((uint16_t)(io + ATA_REG_COMMAND), ATA_CMD_PACKET);
    atapi_delay400ns(ctrl);

    if (!atapi_wait_drq(io)) return STATUS_IO_DEVICE_ERROR;

    /* SCSI READ(12) command (0xA8), 1 sector */
    uint8_t cdb[12];
    for (ULONG i = 0; i < 12U; ++i) cdb[i] = 0U;
    cdb[0] = 0xA8U;
    cdb[2] = (uint8_t)((lba >> 24) & 0xFFU);
    cdb[3] = (uint8_t)((lba >> 16) & 0xFFU);
    cdb[4] = (uint8_t)((lba >> 8) & 0xFFU);
    cdb[5] = (uint8_t)(lba & 0xFFU);
    cdb[9] = 1U;

    const uint16_t *cdb_w = (const uint16_t *)(const void *)cdb;
    for (ULONG i = 0; i < 6U; ++i) {
        atapi_outw((uint16_t)(io + ATA_REG_DATA), cdb_w[i]);
    }

    atapi_delay400ns(ctrl);
    if (!atapi_wait_drq(io)) return STATUS_IO_DEVICE_ERROR;

    uint16_t bc = (uint16_t)HalInByte((uint16_t)(io + ATA_REG_LBA1)) |
                  ((uint16_t)HalInByte((uint16_t)(io + ATA_REG_LBA2)) << 8);
    if (bc == 0U || bc > ATAPI_SECTOR_SIZE) bc = ATAPI_SECTOR_SIZE;

    uint16_t *dst = (uint16_t *)buf2048;
    ULONG words = (ULONG)(bc / 2U);
    for (ULONG i = 0; i < words; ++i) {
        dst[i] = atapi_inw((uint16_t)(io + ATA_REG_DATA));
    }
    for (ULONG i = words; i < (ATAPI_SECTOR_SIZE / 2U); ++i) {
        dst[i] = 0U;
    }

    (void)atapi_wait_not_busy(io);
    return STATUS_SUCCESS;
}

NTSTATUS AtapiReadSector2048(uint32_t lba, void *buf2048) {
    if (!g_AtapiInfo.Present || !buf2048) return STATUS_INVALID_PARAMETER;
    /* Retry up to 3 times to clear initial ATAPI UNIT ATTENTION / media-change */
    for (ULONG attempt = 0; attempt < 3U; ++attempt) {
        NTSTATUS st = atapi_read_sector_once(lba, buf2048);
        if (NT_SUCCESS(st)) return STATUS_SUCCESS;
    }
    return STATUS_IO_DEVICE_ERROR;
}

#ifdef __x86_64__
static APEX_BLOCK_DEV g_AtapiBlkDev;

static NTSTATUS atapi_blk_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    if (!dev || !buf || !g_AtapiInfo.Present) return STATUS_INVALID_PARAMETER;
    uint8_t *dst = (uint8_t *)buf;
    for (uint32_t i = 0U; i < count; ++i) {
        NTSTATUS st = AtapiReadSector2048((uint32_t)(lba + i), dst + (size_t)i * ATAPI_SECTOR_SIZE);
        if (!NT_SUCCESS(st)) return st;
    }
    dev->ReadOps += count;
    return STATUS_SUCCESS;
}

static void atapi_register_blk(void) {
    if (!g_AtapiInfo.Present) return;
    g_AtapiBlkDev.SectorCount     = 327680ULL; /* standard 640 MiB optical ceiling; ISO9660 bounds actual reads */
    g_AtapiBlkDev.SectorSize      = ATAPI_SECTOR_SIZE;
    g_AtapiBlkDev.ReadOnly        = TRUE;
    g_AtapiBlkDev.Context         = NULL;
    g_AtapiBlkDev.ReadSectors     = atapi_blk_read;
    g_AtapiBlkDev.WriteSectors    = NULL;
    g_AtapiBlkDev.Flush           = NULL;
    g_AtapiBlkDev.ReadOps         = 0ULL;
    g_AtapiBlkDev.WriteOps        = 0ULL;
    g_AtapiBlkDev.FlushOps        = 0ULL;
    g_AtapiBlkDev.FaultEnabled    = FALSE;
    g_AtapiBlkDev.FailAfterWrites = 0U;
    (void)ApexBlkRegisterDisk("atapi0", g_AtapiInfo.Model[0] ? g_AtapiInfo.Model : "ATAPI CD-ROM",
                              APEX_BLK_BUS_ATAPI, TRUE, &g_AtapiBlkDev, NULL);
}
#endif
