#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_io.h"
#ifdef __x86_64__
#include "apex_blk.h"
#endif

/* Primary IDE/ATA I/O Ports */
#define ATA_PRIMARY_IO      0x1F0U
#define ATA_PRIMARY_CTRL    0x3F6U

#define ATA_REG_DATA        (ATA_PRIMARY_IO + 0U)
#define ATA_REG_ERROR       (ATA_PRIMARY_IO + 1U)
#define ATA_REG_SECCOUNT    (ATA_PRIMARY_IO + 2U)
#define ATA_REG_LBA0        (ATA_PRIMARY_IO + 3U)
#define ATA_REG_LBA1        (ATA_PRIMARY_IO + 4U)
#define ATA_REG_LBA2        (ATA_PRIMARY_IO + 5U)
#define ATA_REG_HDDEVSEL    (ATA_PRIMARY_IO + 6U)
#define ATA_REG_COMMAND     (ATA_PRIMARY_IO + 7U)
#define ATA_REG_STATUS      (ATA_PRIMARY_IO + 7U)

#define ATA_CMD_READ_PIO    0x20U
#define ATA_CMD_WRITE_PIO   0x30U
#define ATA_CMD_IDENTIFY    0xECU

#define ATA_SR_BSY          0x80U
#define ATA_SR_DRDY         0x40U
#define ATA_SR_DF           0x20U
#define ATA_SR_ERR          0x01U
#define ATA_SR_DRQ          0x08U
#define ATA_LBA28_MAX       0x0FFFFFFFUL

typedef struct _ATA_DEVICE_EXT {
    ULONG StartLba;
    ULONG SectorCount;
    BOOLEAN IsPartition;
} ATA_DEVICE_EXT, *PATA_DEVICE_EXT;

typedef struct __attribute__((packed)) _MBR_PARTITION_ENTRY {
    uint8_t  Status;
    uint8_t  FirstChs[3];
    uint8_t  Type;
    uint8_t  LastChs[3];
    uint32_t StartLba;
    uint32_t SectorCount;
} MBR_PARTITION_ENTRY;

static DISK_GEOMETRY g_Disk0Geom;
static BOOLEAN       g_Disk0Present = FALSE;

static inline uint16_t inw(uint16_t port) {
    uint16_t val;
    __asm__ __volatile__ ("inw %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void outw(uint16_t port, uint16_t val) {
    __asm__ __volatile__ ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static BOOLEAN ata_wait_not_busy(void) {
    for (ULONG i = 0; i < 1000000U; ++i) {
        uint8_t st = HalInByte(ATA_REG_STATUS);
        if ((st & ATA_SR_BSY) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

static NTSTATUS ata_wait_flush_complete(void) {
    for (int d = 0; d < 4; ++d) {
        (void)HalInByte(ATA_PRIMARY_CTRL);
    }
    for (ULONG i = 0; i < 16000000U; ++i) {
        uint8_t st = HalInByte(ATA_REG_STATUS);
        if ((st & ATA_SR_BSY) == 0U) {
            if ((st & (ATA_SR_ERR | ATA_SR_DF)) != 0U) {
                HalDisplayString("[ATA] flush error status=");
                HalPrintHex((ULONG)st);
                HalDisplayString("\n");
                return STATUS_UNSUCCESSFUL;
            }
            return STATUS_SUCCESS;
        }
        __asm__ __volatile__ ("pause");
    }
    HalDisplayString("[ATA] flush timeout (BSY stuck)\n");
    return STATUS_UNSUCCESSFUL;
}

static BOOLEAN ata_wait_drq(void) {
    for (ULONG i = 0; i < 1000000U; ++i) {
        uint8_t st = HalInByte(ATA_REG_STATUS);
        if (st & ATA_SR_ERR) return FALSE;
        if ((st & ATA_SR_BSY) == 0 && (st & ATA_SR_DRQ)) {
            return TRUE;
        }
    }
    return FALSE;
}

static NTSTATUS ata_read_sector_lba28(ULONG lba, uint16_t *out_words) {
    if (!ata_wait_not_busy()) return STATUS_UNSUCCESSFUL;

    HalOutByte(ATA_REG_HDDEVSEL, (uint8_t)(0xE0U | ((lba >> 24) & 0x0FU)));
    HalOutByte(ATA_REG_SECCOUNT, 1);
    HalOutByte(ATA_REG_LBA0, (uint8_t)(lba & 0xFFU));
    HalOutByte(ATA_REG_LBA1, (uint8_t)((lba >> 8) & 0xFFU));
    HalOutByte(ATA_REG_LBA2, (uint8_t)((lba >> 16) & 0xFFU));
    HalOutByte(ATA_REG_COMMAND, ATA_CMD_READ_PIO);

    if (!ata_wait_drq()) return STATUS_UNSUCCESSFUL;

    for (int i = 0; i < 256; ++i) {
        out_words[i] = inw(ATA_REG_DATA);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS ata_write_sector_lba28(ULONG lba, const uint16_t *in_words) {
    if (!ata_wait_not_busy()) return STATUS_UNSUCCESSFUL;

    HalOutByte(ATA_REG_HDDEVSEL, (uint8_t)(0xE0U | ((lba >> 24) & 0x0FU)));
    HalOutByte(ATA_REG_SECCOUNT, 1);
    HalOutByte(ATA_REG_LBA0, (uint8_t)(lba & 0xFFU));
    HalOutByte(ATA_REG_LBA1, (uint8_t)((lba >> 8) & 0xFFU));
    HalOutByte(ATA_REG_LBA2, (uint8_t)((lba >> 16) & 0xFFU));
    HalOutByte(ATA_REG_COMMAND, ATA_CMD_WRITE_PIO);

    if (!ata_wait_drq()) return STATUS_UNSUCCESSFUL;

    for (int i = 0; i < 256; ++i) {
        outw(ATA_REG_DATA, in_words[i]);
    }
    HalOutByte(ATA_REG_COMMAND, 0xE7U); /* CACHE FLUSH */
    return ata_wait_flush_complete();
}

static NTSTATUS ata_dispatch_create_close(PDEVICE_OBJECT dev, PIRP irp) {
    UNUSED(dev);
    irp->IoStatus.Status      = STATUS_SUCCESS;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp);
    return STATUS_SUCCESS;
}

static NTSTATUS ata_dispatch_read(PDEVICE_OBJECT dev, PIRP irp) {
    PATA_DEVICE_EXT ext    = (PATA_DEVICE_EXT)dev->DeviceExtension;
    PIO_STACK_LOCATION loc = IoGetCurrentIrpStackLocation(irp);

    ULONG byte_len = loc->Parameters.Read.Length;
    ULONG rel_lba  = (ULONG)(loc->Parameters.Read.ByteOffset >> 9);
    ULONG sectors  = (byte_len + 511U) >> 9;

    if (!irp->SystemBuffer || rel_lba + sectors > ext->SectorCount) {
        irp->IoStatus.Status      = STATUS_INVALID_PARAMETER;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp);
        return STATUS_INVALID_PARAMETER;
    }

    uint8_t *dst = (uint8_t *)irp->SystemBuffer;
    uint16_t sec_buf[256];
    ULONG copied = 0;

    for (ULONG s = 0; s < sectors; ++s) {
        NTSTATUS st = ata_read_sector_lba28(ext->StartLba + rel_lba + s, sec_buf);
        if (!NT_SUCCESS(st)) {
            irp->IoStatus.Status      = st;
            irp->IoStatus.Information = copied;
            IoCompleteRequest(irp);
            return st;
        }
        ULONG chunk = (byte_len - copied >= 512U) ? 512U : (byte_len - copied);
        const uint8_t *src = (const uint8_t *)sec_buf;
        for (ULONG b = 0; b < chunk; ++b) {
            dst[copied + b] = src[b];
        }
        copied += chunk;
    }

    irp->IoStatus.Status      = STATUS_SUCCESS;
    irp->IoStatus.Information = copied;
    IoCompleteRequest(irp);
    return STATUS_SUCCESS;
}

static NTSTATUS ata_dispatch_write(PDEVICE_OBJECT dev, PIRP irp) {
    PATA_DEVICE_EXT ext    = (PATA_DEVICE_EXT)dev->DeviceExtension;
    PIO_STACK_LOCATION loc = IoGetCurrentIrpStackLocation(irp);

    ULONG byte_len = loc->Parameters.Write.Length;
    ULONG rel_lba  = (ULONG)(loc->Parameters.Write.ByteOffset >> 9);
    ULONG sectors  = byte_len >> 9;

    if (!irp->SystemBuffer || (byte_len & 511U) != 0 || rel_lba + sectors > ext->SectorCount) {
        irp->IoStatus.Status      = STATUS_INVALID_PARAMETER;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp);
        return STATUS_INVALID_PARAMETER;
    }

    const uint16_t *src = (const uint16_t *)irp->SystemBuffer;
    for (ULONG s = 0; s < sectors; ++s) {
        NTSTATUS st = ata_write_sector_lba28(ext->StartLba + rel_lba + s, src + (s * 256U));
        if (!NT_SUCCESS(st)) {
            irp->IoStatus.Status      = st;
            irp->IoStatus.Information = s * 512U;
            IoCompleteRequest(irp);
            return st;
        }
    }

    irp->IoStatus.Status      = STATUS_SUCCESS;
    irp->IoStatus.Information = byte_len;
    IoCompleteRequest(irp);
    return STATUS_SUCCESS;
}

static NTSTATUS ata_dispatch_ioctl(PDEVICE_OBJECT dev, PIRP irp) {
    UNUSED(dev);
    PIO_STACK_LOCATION loc = IoGetCurrentIrpStackLocation(irp);
    if (loc->Parameters.DeviceIoControl.IoControlCode == IOCTL_DISK_GET_GEOMETRY &&
        irp->SystemBuffer &&
        loc->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(DISK_GEOMETRY)) {
        *(PDISK_GEOMETRY)irp->SystemBuffer = g_Disk0Geom;
        irp->IoStatus.Status      = STATUS_SUCCESS;
        irp->IoStatus.Information = sizeof(DISK_GEOMETRY);
        IoCompleteRequest(irp);
        return STATUS_SUCCESS;
    }
    irp->IoStatus.Status      = STATUS_NOT_IMPLEMENTED;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp);
    return STATUS_NOT_IMPLEMENTED;
}


#ifdef __x86_64__
static void ata_register_blk0(void);
static void ata_register_blk1(void);
#endif

NTSTATUS AtaDriverEntry(void) {
    /* Select Primary Master and issue IDENTIFY DEVICE */
    HalOutByte(ATA_PRIMARY_CTRL, 0x02); /* Disable ATA IRQ (use PIO polling) */
    HalOutByte(ATA_REG_HDDEVSEL, 0xA0);
    HalIoWait();
    HalOutByte(ATA_REG_SECCOUNT, 0);
    HalOutByte(ATA_REG_LBA0, 0);
    HalOutByte(ATA_REG_LBA1, 0);
    HalOutByte(ATA_REG_LBA2, 0);
    HalOutByte(ATA_REG_COMMAND, ATA_CMD_IDENTIFY);

    uint8_t status = HalInByte(ATA_REG_STATUS);
    if (status == 0 || status == 0xFFU) {
        HalDisplayString("[ATA] No Primary Master IDE disk detected.\n");
        return STATUS_UNSUCCESSFUL;
    }
    if (!ata_wait_drq()) {
        HalDisplayString("[ATA] Primary Master IDENTIFY failed (ATAPI or busy).\n");
        return STATUS_UNSUCCESSFUL;
    }

    uint16_t id_data[256];
    for (int i = 0; i < 256; ++i) {
        id_data[i] = inw(ATA_REG_DATA);
    }

    g_Disk0Geom.BytesPerSector = 512U;
    g_Disk0Geom.TotalSectors   = ((ULONG)id_data[61] << 16) | (ULONG)id_data[60];
    for (int i = 0; i < 20; ++i) {
        g_Disk0Geom.Model[i * 2]     = (char)(id_data[27 + i] >> 8);
        g_Disk0Geom.Model[i * 2 + 1] = (char)(id_data[27 + i] & 0xFFU);
    }
    g_Disk0Geom.Model[40] = '\0';
    g_Disk0Present = TRUE;

    PDRIVER_OBJECT drv = IoCreateDriver("atapi.sys");
    if (!drv) return STATUS_NO_MEMORY;
    drv->MajorFunction[IRP_MJ_CREATE]         = ata_dispatch_create_close;
    drv->MajorFunction[IRP_MJ_CLOSE]          = ata_dispatch_create_close;
    drv->MajorFunction[IRP_MJ_READ]           = ata_dispatch_read;
    drv->MajorFunction[IRP_MJ_WRITE]          = ata_dispatch_write;
    drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = ata_dispatch_ioctl;

    PDEVICE_OBJECT raw_dev = NULL;
    NTSTATUS st = IoCreateDevice(drv, sizeof(ATA_DEVICE_EXT),
                                 "\\Device\\Harddisk0\\Partition0",
                                 DO_BUFFERED_IO, &raw_dev);
    if (!NT_SUCCESS(st)) return st;

    PATA_DEVICE_EXT raw_ext = (PATA_DEVICE_EXT)raw_dev->DeviceExtension;
    raw_ext->StartLba    = 0;
    raw_ext->SectorCount = g_Disk0Geom.TotalSectors;
    raw_ext->IsPartition = FALSE;

    /* Read MBR (LBA 0) via standard IRP pipeline to discover Partition 1 */
    uint8_t mbr[512];
    ULONG bytes_read = 0;
    st = IoSynchronousRead(raw_dev, 0, mbr, 512, &bytes_read);
    if (NT_SUCCESS(st) && mbr[510] == 0x55U && mbr[511] == 0xAAU) {
        const MBR_PARTITION_ENTRY *part1 = (const MBR_PARTITION_ENTRY *)(mbr + 446);
        if (part1->Type != 0 && part1->SectorCount > 0) {
            PDEVICE_OBJECT part_dev = NULL;
            if (NT_SUCCESS(IoCreateDevice(drv, sizeof(ATA_DEVICE_EXT),
                                          "\\Device\\Harddisk0\\Partition1",
                                          DO_BUFFERED_IO, &part_dev))) {
                PATA_DEVICE_EXT pext = (PATA_DEVICE_EXT)part_dev->DeviceExtension;
                pext->StartLba    = part1->StartLba;
                pext->SectorCount = part1->SectorCount;
                pext->IsPartition = TRUE;
                g_Disk0Geom.PartitionStartLba    = part1->StartLba;
                g_Disk0Geom.PartitionSectorCount = part1->SectorCount;
            }
        }
    }

#ifdef __x86_64__
    ata_register_blk0();
    (void)AtaSlaveProbe(NULL);
#endif
    return STATUS_SUCCESS;
}

void AtaDumpDiskInfo(void) {
    if (!g_Disk0Present) {
        HalDisplayString("  No ATA disk attached.\n");
        return;
    }
    HalDisplayString("ATA Primary Master (\\Device\\Harddisk0\\Partition0):\n");
    HalDisplayString("  Model            : "); HalDisplayString(g_Disk0Geom.Model); HalDisplayString("\n");
    HalDisplayString("  Total Sectors    : "); HalPrintDec(g_Disk0Geom.TotalSectors);
    HalDisplayString(" ("); HalPrintDec(g_Disk0Geom.TotalSectors / 2048U); HalDisplayString(" MiB)\n");
    HalDisplayString("  Partition 1 LBA  : "); HalPrintDec(g_Disk0Geom.PartitionStartLba);
    HalDisplayString(" ("); HalPrintDec(g_Disk0Geom.PartitionSectorCount); HalDisplayString(" sectors)\n");
}

static DISK_GEOMETRY g_Disk1Geom;
static BOOLEAN       g_Disk1Present = FALSE;

static void ata_400ns_delay(void) {
    for (int i = 0; i < 4; ++i) {
        (void)HalInByte(ATA_PRIMARY_CTRL);
    }
}

BOOLEAN AtaSlaveProbe(PDISK_GEOMETRY out_geom) {
    g_Disk1Present = FALSE;
    HalOutByte(ATA_PRIMARY_CTRL, 0x02);
    HalOutByte(ATA_REG_HDDEVSEL, 0xB0);
    ata_400ns_delay();
    HalOutByte(ATA_REG_SECCOUNT, 0);
    HalOutByte(ATA_REG_LBA0, 0);
    HalOutByte(ATA_REG_LBA1, 0);
    HalOutByte(ATA_REG_LBA2, 0);
    HalOutByte(ATA_REG_COMMAND, ATA_CMD_IDENTIFY);
    ata_400ns_delay();

    uint8_t status = HalInByte(ATA_REG_STATUS);
    if (status == 0U || status == 0xFFU) {
        return FALSE;
    }
    if (!ata_wait_not_busy()) {
        return FALSE;
    }
    /* Reject ATAPI / SATA signature drives on Primary Slave */
    if (HalInByte(ATA_REG_LBA1) != 0U || HalInByte(ATA_REG_LBA2) != 0U) {
        return FALSE;
    }
    if (!ata_wait_drq()) {
        return FALSE;
    }

    uint16_t id_data[256];
    for (int i = 0; i < 256; ++i) {
        id_data[i] = inw(ATA_REG_DATA);
    }

    ULONG total = ((ULONG)id_data[61] << 16) | (ULONG)id_data[60];
    if (total == 0U) {
        return FALSE;
    }
    g_Disk1Geom.BytesPerSector       = 512U;
    g_Disk1Geom.TotalSectors         = total;
    g_Disk1Geom.PartitionStartLba    = 0U;
    g_Disk1Geom.PartitionSectorCount = 0U;
    for (int i = 0; i < 20; ++i) {
        g_Disk1Geom.Model[i * 2]     = (char)(id_data[27 + i] >> 8);
        g_Disk1Geom.Model[i * 2 + 1] = (char)(id_data[27 + i] & 0xFFU);
    }
    int end = 40;
    while (end > 0 && (g_Disk1Geom.Model[end - 1] == ' ' || g_Disk1Geom.Model[end - 1] == '\0')) {
        end--;
    }
    g_Disk1Geom.Model[end] = '\0';
    g_Disk1Present = TRUE;
#ifdef __x86_64__
    ata_register_blk1();
#endif
    if (out_geom) {
        *out_geom = g_Disk1Geom;
    }
    return TRUE;
}

NTSTATUS AtaSlaveReadSectors(ULONG lba, ULONG count, void *buf) {
    if (!g_Disk1Present || !buf) return STATUS_INVALID_PARAMETER;
    if (count == 0U) return STATUS_SUCCESS;
    if (count > g_Disk1Geom.TotalSectors || lba > g_Disk1Geom.TotalSectors - count) {
        return STATUS_INVALID_PARAMETER;
    }
    if (lba > ATA_LBA28_MAX || count > ATA_LBA28_MAX - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t *dst = (uint8_t *)buf;
    uint16_t sec[256];
    for (ULONG s = 0U; s < count; ++s) {
        ULONG cur = lba + s;
        if (!ata_wait_not_busy()) return STATUS_UNSUCCESSFUL;
        HalOutByte(ATA_REG_HDDEVSEL, (uint8_t)(0xF0U | ((cur >> 24) & 0x0FU)));
        ata_400ns_delay();
        HalOutByte(ATA_REG_SECCOUNT, 1U);
        HalOutByte(ATA_REG_LBA0, (uint8_t)(cur & 0xFFU));
        HalOutByte(ATA_REG_LBA1, (uint8_t)((cur >> 8) & 0xFFU));
        HalOutByte(ATA_REG_LBA2, (uint8_t)((cur >> 16) & 0xFFU));
        HalOutByte(ATA_REG_COMMAND, ATA_CMD_READ_PIO);
        if (!ata_wait_drq()) return STATUS_UNSUCCESSFUL;
        if ((HalInByte(ATA_REG_STATUS) & (ATA_SR_ERR | ATA_SR_DF)) != 0U) {
            return STATUS_UNSUCCESSFUL;
        }
        for (int i = 0; i < 256; ++i) {
            sec[i] = inw(ATA_REG_DATA);
        }
        const uint8_t *sb = (const uint8_t *)sec;
        for (int b = 0; b < 512; ++b) {
            dst[s * 512U + (ULONG)b] = sb[b];
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS AtaSlaveWriteSectors(ULONG lba, ULONG count, const void *buf) {
    if (!g_Disk1Present || !buf) return STATUS_INVALID_PARAMETER;
    if (count == 0U) return STATUS_SUCCESS;
    if (count > g_Disk1Geom.TotalSectors || lba > g_Disk1Geom.TotalSectors - count) {
        return STATUS_INVALID_PARAMETER;
    }
    if (lba > ATA_LBA28_MAX || count > ATA_LBA28_MAX - lba) {
        return STATUS_INVALID_PARAMETER;
    }
    const uint8_t *src = (const uint8_t *)buf;
    uint16_t sec[256];
    for (ULONG s = 0U; s < count; ++s) {
        ULONG cur = lba + s;
        uint8_t *sb = (uint8_t *)sec;
        for (int b = 0; b < 512; ++b) {
            sb[b] = src[s * 512U + (ULONG)b];
        }
        if (!ata_wait_not_busy()) return STATUS_UNSUCCESSFUL;
        HalOutByte(ATA_REG_HDDEVSEL, (uint8_t)(0xF0U | ((cur >> 24) & 0x0FU)));
        ata_400ns_delay();
        HalOutByte(ATA_REG_SECCOUNT, 1U);
        HalOutByte(ATA_REG_LBA0, (uint8_t)(cur & 0xFFU));
        HalOutByte(ATA_REG_LBA1, (uint8_t)((cur >> 8) & 0xFFU));
        HalOutByte(ATA_REG_LBA2, (uint8_t)((cur >> 16) & 0xFFU));
        HalOutByte(ATA_REG_COMMAND, ATA_CMD_WRITE_PIO);
        if (!ata_wait_drq()) return STATUS_UNSUCCESSFUL;
        for (int i = 0; i < 256; ++i) {
            outw(ATA_REG_DATA, sec[i]);
        }
        if (!ata_wait_not_busy()) return STATUS_UNSUCCESSFUL;
        if ((HalInByte(ATA_REG_STATUS) & (ATA_SR_ERR | ATA_SR_DF)) != 0U) {
            return STATUS_UNSUCCESSFUL;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS AtaMasterFlush(void) {
    if (!ata_wait_not_busy()) return STATUS_UNSUCCESSFUL;
    HalOutByte(ATA_REG_HDDEVSEL, 0xE0U);
    ata_400ns_delay();
    HalOutByte(ATA_REG_COMMAND, 0xE7U); /* CACHE FLUSH */
    return ata_wait_flush_complete();
}

NTSTATUS AtaSlaveFlush(void) {
    if (!g_Disk1Present) return STATUS_INVALID_PARAMETER;
    if (!ata_wait_not_busy()) return STATUS_UNSUCCESSFUL;
    HalOutByte(ATA_REG_HDDEVSEL, 0xF0U);
    ata_400ns_delay();
    HalOutByte(ATA_REG_COMMAND, 0xE7U);
    return ata_wait_flush_complete();
}

#ifdef __x86_64__
static APEX_BLOCK_DEV g_Ata0BlkDev;
static APEX_BLOCK_DEV g_Ata1BlkDev;

static NTSTATUS ata0_blk_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    if (!dev || !buf || !g_Disk0Present) return STATUS_INVALID_PARAMETER;
    if (lba > ATA_LBA28_MAX || count > g_Disk0Geom.TotalSectors || lba > g_Disk0Geom.TotalSectors - count) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t *dst = (uint8_t *)buf;
    uint16_t sec[256];
    for (uint32_t s = 0U; s < count; ++s) {
        NTSTATUS st = ata_read_sector_lba28((ULONG)(lba + s), sec);
        if (!NT_SUCCESS(st)) return st;
        const uint8_t *sb = (const uint8_t *)sec;
        for (int b = 0; b < 512; ++b) dst[s * 512U + (uint32_t)b] = sb[b];
    }
    dev->ReadOps += count;
    return STATUS_SUCCESS;
}

static NTSTATUS ata0_blk_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    if (!dev || !buf || !g_Disk0Present) return STATUS_INVALID_PARAMETER;
    if (lba > ATA_LBA28_MAX || count > g_Disk0Geom.TotalSectors || lba > g_Disk0Geom.TotalSectors - count) {
        return STATUS_INVALID_PARAMETER;
    }
    const uint8_t *src = (const uint8_t *)buf;
    uint16_t sec[256];
    for (uint32_t s = 0U; s < count; ++s) {
        uint8_t *sb = (uint8_t *)sec;
        for (int b = 0; b < 512; ++b) sb[b] = src[s * 512U + (uint32_t)b];
        NTSTATUS st = ata_write_sector_lba28((ULONG)(lba + s), sec);
        if (!NT_SUCCESS(st)) return st;
    }
    dev->WriteOps += count;
    return STATUS_SUCCESS;
}

static NTSTATUS ata0_blk_flush(APEX_BLOCK_DEV *dev) {
    if (dev) dev->FlushOps++;
    return AtaMasterFlush();
}

static NTSTATUS ata1_blk_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    if (!dev || !buf || !g_Disk1Present) return STATUS_INVALID_PARAMETER;
    dev->ReadOps += count;
    return AtaSlaveReadSectors((ULONG)lba, (ULONG)count, buf);
}

static NTSTATUS ata1_blk_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    if (!dev || !buf || !g_Disk1Present) return STATUS_INVALID_PARAMETER;
    dev->WriteOps += count;
    return AtaSlaveWriteSectors((ULONG)lba, (ULONG)count, buf);
}

static NTSTATUS ata1_blk_flush(APEX_BLOCK_DEV *dev) {
    if (dev) dev->FlushOps++;
    return AtaSlaveFlush();
}

static void ata_register_blk0(void) {
    if (!g_Disk0Present) return;
    g_Ata0BlkDev.SectorCount     = (uint64_t)g_Disk0Geom.TotalSectors;
    g_Ata0BlkDev.SectorSize      = 512U;
    g_Ata0BlkDev.ReadOnly        = FALSE;
    g_Ata0BlkDev.Context         = NULL;
    g_Ata0BlkDev.ReadSectors     = ata0_blk_read;
    g_Ata0BlkDev.WriteSectors    = ata0_blk_write;
    g_Ata0BlkDev.Flush           = ata0_blk_flush;
    g_Ata0BlkDev.ReadOps         = 0ULL;
    g_Ata0BlkDev.WriteOps        = 0ULL;
    g_Ata0BlkDev.FlushOps        = 0ULL;
    g_Ata0BlkDev.FaultEnabled    = FALSE;
    g_Ata0BlkDev.FailAfterWrites = 0U;
    (void)ApexBlkRegisterDisk("ata0", g_Disk0Geom.Model, APEX_BLK_BUS_ATA_PIO, FALSE, &g_Ata0BlkDev, NULL);
}

static void ata_register_blk1(void) {
    if (!g_Disk1Present) return;
    g_Ata1BlkDev.SectorCount     = (uint64_t)g_Disk1Geom.TotalSectors;
    g_Ata1BlkDev.SectorSize      = 512U;
    g_Ata1BlkDev.ReadOnly        = FALSE;
    g_Ata1BlkDev.Context         = NULL;
    g_Ata1BlkDev.ReadSectors     = ata1_blk_read;
    g_Ata1BlkDev.WriteSectors    = ata1_blk_write;
    g_Ata1BlkDev.Flush           = ata1_blk_flush;
    g_Ata1BlkDev.ReadOps         = 0ULL;
    g_Ata1BlkDev.WriteOps        = 0ULL;
    g_Ata1BlkDev.FlushOps        = 0ULL;
    g_Ata1BlkDev.FaultEnabled    = FALSE;
    g_Ata1BlkDev.FailAfterWrites = 0U;
    (void)ApexBlkRegisterDisk("ata1", g_Disk1Geom.Model, APEX_BLK_BUS_ATA_PIO, FALSE, &g_Ata1BlkDev, NULL);
}
#endif
