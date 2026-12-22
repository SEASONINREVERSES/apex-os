/* ============================================================================
 * Apex OS Milestone 62 — SATA / AHCI 1.3.1 Host Bus Adapter Driver
 * Original MIT C11 implementation for QEMU -machine q35 (ich9-ahci) & real HW.
 * ============================================================================ */

#include "apex_types.h"
#include "apex_ahci.h"
#include "apex_blk.h"

#ifndef APEX_HOST_BUILD
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_io.h"
#include "apex_drv.h"
#include "arch/amd64/apex_arch64.h"

/* AHCI Generic Host Control (GHC) register offsets */
#define AHCI_REG_CAP       0x00U
#define AHCI_REG_GHC       0x04U
#define AHCI_REG_IS        0x08U
#define AHCI_REG_PI        0x0CU
#define AHCI_REG_VS        0x10U
#define AHCI_REG_CAP2      0x24U
#define AHCI_REG_BOHC      0x28U

#define AHCI_GHC_HR        (1U << 0)
#define AHCI_GHC_IE        (1U << 1)
#define AHCI_GHC_AE        (1U << 31)

#define AHCI_CAP2_BOH      (1U << 0)
#define AHCI_BOHC_BOS      (1U << 0)
#define AHCI_BOHC_OOS      (1U << 1)

/* AHCI Port register offsets (base = 0x100 + port * 0x80) */
#define AHCI_PORT_BASE     0x100U
#define AHCI_PORT_STRIDE   0x80U

#define AHCI_PX_CLB        0x00U
#define AHCI_PX_CLBU       0x04U
#define AHCI_PX_FB         0x08U
#define AHCI_PX_FBU        0x0CU
#define AHCI_PX_IS         0x10U
#define AHCI_PX_IE         0x14U
#define AHCI_PX_CMD        0x18U
#define AHCI_PX_TFD        0x20U
#define AHCI_PX_SIG        0x24U
#define AHCI_PX_SSTS       0x28U
#define AHCI_PX_SCTL       0x2CU
#define AHCI_PX_SERR       0x30U
#define AHCI_PX_SACT       0x34U
#define AHCI_PX_CI         0x38U

#define AHCI_PXCMD_ST      (1U << 0)
#define AHCI_PXCMD_FRE     (1U << 4)
#define AHCI_PXCMD_FR      (1U << 14)
#define AHCI_PXCMD_CR      (1U << 15)

#define AHCI_PXIS_TFES     (1U << 30)

#define AHCI_PXTFD_ERR     (1U << 0)
#define AHCI_PXTFD_DRQ     (1U << 3)
#define AHCI_PXTFD_BSY     (1U << 7)

#define AHCI_SIG_ATA       0x00000101U
#define AHCI_SIG_ATAPI     0xEB140101U

/* ATA Commands (48-bit DMA EXT + IDENTIFY + FLUSH EXT) */
#define ATA_CMD_IDENTIFY       0xECU
#define ATA_CMD_READ_DMA_EXT   0x25U
#define ATA_CMD_WRITE_DMA_EXT  0x35U
#define ATA_CMD_FLUSH_EXT      0xEAU

/* FIS Types */
#define FIS_TYPE_REG_H2D   0x27U

/* Per-port DMA bounce buffer size: 16 KiB (32 sectors per DMA command) */
#define AHCI_BOUNCE_BYTES   16384U
#define AHCI_BOUNCE_SECTORS (AHCI_BOUNCE_BYTES / 512U)

typedef struct __attribute__((packed)) _AHCI_FIS_REG_H2D {
    uint8_t  FisType;
    uint8_t  PmPortC;     /* bit 7 = Command (1) vs Control (0) */
    uint8_t  Command;
    uint8_t  FeatureLo;
    uint8_t  Lba0;
    uint8_t  Lba1;
    uint8_t  Lba2;
    uint8_t  Device;
    uint8_t  Lba3;
    uint8_t  Lba4;
    uint8_t  Lba5;
    uint8_t  FeatureHi;
    uint8_t  CountLo;
    uint8_t  CountHi;
    uint8_t  Icc;
    uint8_t  Control;
    uint8_t  Reserved[4];
} AHCI_FIS_REG_H2D;

typedef struct __attribute__((packed)) _AHCI_CMD_HEADER {
    uint16_t Flags;       /* bits[4:0]=CFL (in DWORDs), bit 6=Write */
    uint16_t Prdtl;       /* PRDT entry count */
    uint32_t Prdbc;       /* PRD byte count transferred */
    uint32_t Ctba;        /* Command Table base addr low (128B aligned) */
    uint32_t Ctbau;       /* Command Table base addr high */
    uint32_t Reserved[4];
} AHCI_CMD_HEADER;

typedef struct __attribute__((packed)) _AHCI_PRDT_ENTRY {
    uint32_t Dba;         /* Data base address low */
    uint32_t Dbau;        /* Data base address high */
    uint32_t Reserved;
    uint32_t Dbc;         /* bits[21:0] = byte count - 1 (even byte count) */
} AHCI_PRDT_ENTRY;

typedef struct __attribute__((packed)) _AHCI_CMD_TABLE {
    uint8_t         Cfis[64];
    uint8_t         Acmd[16];
    uint8_t         Reserved[48];
    AHCI_PRDT_ENTRY Prdt[8];
} AHCI_CMD_TABLE;

typedef struct _AHCI_DISK_STATE {
    BOOLEAN          Present;
    uint32_t         PortIndex;
    uint32_t         DiskIndex;
    uint64_t         SectorCount;
    uint32_t         SectorSize;
    char             Name[16];
    char             Model[41];
    volatile uint8_t *PortRegs;
    uint8_t          *MetaVa;       /* 4 KiB page: CLB@0x000, FB@0x400, CTBL@0x800 */
    uint64_t          MetaPhys;
    uint8_t          *BounceVa;     /* 16 KiB physically contiguous DMA buffer */
    uint64_t          BouncePhys;
    APEX_BLOCK_DEV    BlkDev;
} AHCI_DISK_STATE;

typedef struct _AHCI_IO_DEV_EXT {
    AHCI_DISK_STATE *Disk;
    uint64_t         StartLba;
    uint64_t         SectorCount;
    BOOLEAN          IsPartition;
} AHCI_IO_DEV_EXT;

static volatile uint8_t *g_AhciAbar      = NULL;
static PDMA_ADAPTER      g_AhciDma       = NULL;
static BOOLEAN           g_AhciPresent   = FALSE;
static uint8_t           g_AhciPciBus    = 0U;
static uint8_t           g_AhciPciDev    = 0U;
static uint8_t           g_AhciPciFunc   = 0U;
static uint32_t          g_AhciVersion   = 0U;
static uint32_t          g_AhciDiskCount = 0U;
static AHCI_DISK_STATE   g_AhciDisks[APEX_AHCI_MAX_DISKS];

static void ahci_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0U; i < n; ++i) p[i] = 0U;
}

static void ahci_copy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0U; i < n; ++i) d[i] = s[i];
}

static inline uint32_t ahci_rd32(volatile uint8_t *base, uint32_t off) {
    return *(volatile uint32_t *)(base + off);
}

static inline void ahci_wr32(volatile uint8_t *base, uint32_t off, uint32_t val) {
    *(volatile uint32_t *)(base + off) = val;
}

static void ahci_delay_brief(void) {
    for (volatile uint32_t i = 0U; i < 2000U; ++i) {
        __asm__ __volatile__("pause");
    }
}

static BOOLEAN ahci_stop_port(volatile uint8_t *port) {
    uint32_t cmd = ahci_rd32(port, AHCI_PX_CMD);
    cmd &= ~AHCI_PXCMD_ST;
    ahci_wr32(port, AHCI_PX_CMD, cmd);
    for (uint32_t i = 0U; i < 50000U; ++i) {
        if ((ahci_rd32(port, AHCI_PX_CMD) & AHCI_PXCMD_CR) == 0U) break;
        ahci_delay_brief();
    }
    if ((ahci_rd32(port, AHCI_PX_CMD) & AHCI_PXCMD_CR) != 0U) return FALSE;

    cmd = ahci_rd32(port, AHCI_PX_CMD);
    cmd &= ~AHCI_PXCMD_FRE;
    ahci_wr32(port, AHCI_PX_CMD, cmd);
    for (uint32_t i = 0U; i < 50000U; ++i) {
        if ((ahci_rd32(port, AHCI_PX_CMD) & AHCI_PXCMD_FR) == 0U) break;
        ahci_delay_brief();
    }
    return ((ahci_rd32(port, AHCI_PX_CMD) & AHCI_PXCMD_FR) == 0U);
}

static void ahci_start_port(volatile uint8_t *port) {
    for (uint32_t i = 0U; i < 50000U; ++i) {
        if ((ahci_rd32(port, AHCI_PX_CMD) & AHCI_PXCMD_CR) == 0U) break;
        ahci_delay_brief();
    }
    uint32_t cmd = ahci_rd32(port, AHCI_PX_CMD);
    cmd |= AHCI_PXCMD_FRE;
    ahci_wr32(port, AHCI_PX_CMD, cmd);
    ahci_delay_brief();
    cmd |= AHCI_PXCMD_ST;
    ahci_wr32(port, AHCI_PX_CMD, cmd);
}

static NTSTATUS ahci_issue_cmd(AHCI_DISK_STATE *d,
                               uint8_t ata_cmd,
                               uint64_t lba,
                               uint16_t sector_count,
                               uint32_t byte_len,
                               BOOLEAN is_write) {
    if (!d || !d->PortRegs || !d->MetaVa) return STATUS_INVALID_PARAMETER;
    volatile uint8_t *port = d->PortRegs;

    /* Wait until port is not busy (BSY | DRQ) and slot 0 is free */
    for (uint32_t spin = 0U; spin < 200000U; ++spin) {
        uint32_t tfd = ahci_rd32(port, AHCI_PX_TFD);
        uint32_t ci  = ahci_rd32(port, AHCI_PX_CI);
        if ((tfd & (AHCI_PXTFD_BSY | AHCI_PXTFD_DRQ)) == 0U && (ci & 1U) == 0U) {
            break;
        }
        if (spin == 199999U) return STATUS_UNSUCCESSFUL;
        __asm__ __volatile__("pause");
    }

    /* Clear pending interrupt status bits */
    ahci_wr32(port, AHCI_PX_IS, 0xFFFFFFFFU);

    AHCI_CMD_HEADER *hdr = (AHCI_CMD_HEADER *)(d->MetaVa + 0x000U);
    AHCI_CMD_TABLE  *tbl = (AHCI_CMD_TABLE  *)(d->MetaVa + 0x800U);
    uint64_t tbl_phys    = d->MetaPhys + 0x800ULL;

    ahci_zero(hdr, sizeof(*hdr));
    ahci_zero(tbl, sizeof(*tbl));

    uint16_t flags = (uint16_t)(sizeof(AHCI_FIS_REG_H2D) / 4U); /* CFL = 5 */
    if (is_write) flags |= (1U << 6); /* W bit */
    hdr->Flags = flags;
    hdr->Prdtl = (byte_len > 0U) ? 1U : 0U;
    hdr->Prdbc = 0U;
    hdr->Ctba  = (uint32_t)(tbl_phys & 0xFFFFFFFFULL);
    hdr->Ctbau = (uint32_t)(tbl_phys >> 32);

    AHCI_FIS_REG_H2D *fis = (AHCI_FIS_REG_H2D *)tbl->Cfis;
    fis->FisType   = FIS_TYPE_REG_H2D;
    fis->PmPortC   = 0x80U; /* Command FIS */
    fis->Command   = ata_cmd;
    fis->Lba0      = (uint8_t)(lba & 0xFFULL);
    fis->Lba1      = (uint8_t)((lba >> 8) & 0xFFULL);
    fis->Lba2      = (uint8_t)((lba >> 16) & 0xFFULL);
    fis->Device    = (ata_cmd == ATA_CMD_READ_DMA_EXT || ata_cmd == ATA_CMD_WRITE_DMA_EXT) ? 0x40U : 0x00U;
    fis->Lba3      = (uint8_t)((lba >> 24) & 0xFFULL);
    fis->Lba4      = (uint8_t)((lba >> 32) & 0xFFULL);
    fis->Lba5      = (uint8_t)((lba >> 40) & 0xFFULL);
    fis->CountLo   = (uint8_t)(sector_count & 0xFFU);
    fis->CountHi   = (uint8_t)((sector_count >> 8) & 0xFFU);

    if (byte_len > 0U) {
        tbl->Prdt[0].Dba      = (uint32_t)(d->BouncePhys & 0xFFFFFFFFULL);
        tbl->Prdt[0].Dbau     = (uint32_t)(d->BouncePhys >> 32);
        tbl->Prdt[0].Reserved = 0U;
        tbl->Prdt[0].Dbc      = (byte_len - 1U);
    }

    __asm__ __volatile__("mfence" ::: "memory");
    ahci_wr32(port, AHCI_PX_CI, 1U);

    /* Poll for slot 0 completion */
    for (uint32_t spin = 0U; spin < 2000000U; ++spin) {
        uint32_t ci = ahci_rd32(port, AHCI_PX_CI);
        uint32_t is = ahci_rd32(port, AHCI_PX_IS);
        if ((is & AHCI_PXIS_TFES) != 0U) {
            ahci_wr32(port, AHCI_PX_IS, is);
            return STATUS_UNSUCCESSFUL;
        }
        if ((ci & 1U) == 0U) {
            uint32_t tfd = ahci_rd32(port, AHCI_PX_TFD);
            ahci_wr32(port, AHCI_PX_IS, is);
            if ((tfd & AHCI_PXTFD_ERR) != 0U) {
                return STATUS_UNSUCCESSFUL;
            }
            return STATUS_SUCCESS;
        }
        __asm__ __volatile__("pause");
    }

    return STATUS_UNSUCCESSFUL;
}

static NTSTATUS ahci_read_sectors_internal(AHCI_DISK_STATE *d, uint64_t lba, uint32_t count, void *buf) {
    if (!d || !d->Present || !buf) return STATUS_INVALID_PARAMETER;
    if (count == 0U) return STATUS_SUCCESS;
    if (count > d->SectorCount || lba > d->SectorCount - count) return STATUS_INVALID_PARAMETER;

    uint8_t *dst = (uint8_t *)buf;
    uint32_t done = 0U;
    while (done < count) {
        uint32_t chunk = count - done;
        if (chunk > AHCI_BOUNCE_SECTORS) chunk = AHCI_BOUNCE_SECTORS;
        uint32_t bytes = chunk * 512U;
        NTSTATUS st = ahci_issue_cmd(d, ATA_CMD_READ_DMA_EXT, lba + done, (uint16_t)chunk, bytes, FALSE);
        if (!NT_SUCCESS(st)) return st;
        ahci_copy(dst + (SIZE_T)done * 512U, d->BounceVa, bytes);
        done += chunk;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS ahci_write_sectors_internal(AHCI_DISK_STATE *d, uint64_t lba, uint32_t count, const void *buf) {
    if (!d || !d->Present || !buf) return STATUS_INVALID_PARAMETER;
    if (count == 0U) return STATUS_SUCCESS;
    if (count > d->SectorCount || lba > d->SectorCount - count) return STATUS_INVALID_PARAMETER;

    const uint8_t *src = (const uint8_t *)buf;
    uint32_t done = 0U;
    while (done < count) {
        uint32_t chunk = count - done;
        if (chunk > AHCI_BOUNCE_SECTORS) chunk = AHCI_BOUNCE_SECTORS;
        uint32_t bytes = chunk * 512U;
        ahci_copy(d->BounceVa, src + (SIZE_T)done * 512U, bytes);
        NTSTATUS st = ahci_issue_cmd(d, ATA_CMD_WRITE_DMA_EXT, lba + done, (uint16_t)chunk, bytes, TRUE);
        if (!NT_SUCCESS(st)) return st;
        done += chunk;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS ahci_flush_internal(AHCI_DISK_STATE *d) {
    if (!d || !d->Present) return STATUS_INVALID_PARAMETER;
    return ahci_issue_cmd(d, ATA_CMD_FLUSH_EXT, 0ULL, 0U, 0U, FALSE);
}

static NTSTATUS ahci_blk_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    if (!dev || !dev->Context) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = ahci_read_sectors_internal((AHCI_DISK_STATE *)dev->Context, lba, count, buf);
    if (NT_SUCCESS(st)) dev->ReadOps += count;
    return st;
}

static NTSTATUS ahci_blk_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    if (!dev || !dev->Context) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = ahci_write_sectors_internal((AHCI_DISK_STATE *)dev->Context, lba, count, buf);
    if (NT_SUCCESS(st)) dev->WriteOps += count;
    return st;
}

static NTSTATUS ahci_blk_flush(APEX_BLOCK_DEV *dev) {
    if (!dev || !dev->Context) return STATUS_INVALID_PARAMETER;
    dev->FlushOps++;
    return ahci_flush_internal((AHCI_DISK_STATE *)dev->Context);
}

/* Legacy NT IRP dispatch for \Device\Harddisk0\Partition0|1 fallback on Q35/AHCI */
static NTSTATUS ahci_irp_create_close(PDEVICE_OBJECT dev, PIRP irp) {
    UNUSED(dev);
    irp->IoStatus.Status = STATUS_SUCCESS;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp);
    return STATUS_SUCCESS;
}

static NTSTATUS ahci_irp_read(PDEVICE_OBJECT dev, PIRP irp) {
    AHCI_IO_DEV_EXT *ext = (AHCI_IO_DEV_EXT *)dev->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    if (!ext || !ext->Disk || !irp->SystemBuffer) {
        irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp);
        return STATUS_INVALID_PARAMETER;
    }
    ULONG len = sp->Parameters.Read.Length;
    uint64_t rel_lba = sp->Parameters.Read.ByteOffset >> 9;
    uint32_t cnt = (len + 511U) >> 9;
    if (rel_lba + cnt > ext->SectorCount) {
        irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp);
        return STATUS_INVALID_PARAMETER;
    }
    NTSTATUS st = ahci_read_sectors_internal(ext->Disk, ext->StartLba + rel_lba, cnt, irp->SystemBuffer);
    irp->IoStatus.Status = st;
    irp->IoStatus.Information = NT_SUCCESS(st) ? len : 0U;
    IoCompleteRequest(irp);
    return st;
}

static NTSTATUS ahci_irp_write(PDEVICE_OBJECT dev, PIRP irp) {
    AHCI_IO_DEV_EXT *ext = (AHCI_IO_DEV_EXT *)dev->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    if (!ext || !ext->Disk || !irp->SystemBuffer) {
        irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp);
        return STATUS_INVALID_PARAMETER;
    }
    ULONG len = sp->Parameters.Write.Length;
    uint64_t rel_lba = sp->Parameters.Write.ByteOffset >> 9;
    uint32_t cnt = (len + 511U) >> 9;
    if (rel_lba + cnt > ext->SectorCount) {
        irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp);
        return STATUS_INVALID_PARAMETER;
    }
    NTSTATUS st = ahci_write_sectors_internal(ext->Disk, ext->StartLba + rel_lba, cnt, irp->SystemBuffer);
    irp->IoStatus.Status = st;
    irp->IoStatus.Information = NT_SUCCESS(st) ? len : 0U;
    IoCompleteRequest(irp);
    return st;
}

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd_le64(const uint8_t *p) {
    return (uint64_t)rd_le32(p) | ((uint64_t)rd_le32(p + 4) << 32);
}

static void ahci_maybe_expose_harddisk0(AHCI_DISK_STATE *d) {
    if (!d || !d->Present) return;
    if (IoGetDeviceByName("\\Device\\Harddisk0\\Partition1") != NULL) {
        return; /* Already exposed by ATA PIO */
    }

    PDRIVER_OBJECT drv = IoCreateDriver("storahci.sys");
    if (!drv) return;
    drv->MajorFunction[IRP_MJ_CREATE] = ahci_irp_create_close;
    drv->MajorFunction[IRP_MJ_CLOSE]  = ahci_irp_create_close;
    drv->MajorFunction[IRP_MJ_READ]   = ahci_irp_read;
    drv->MajorFunction[IRP_MJ_WRITE]  = ahci_irp_write;

    if (IoGetDeviceByName("\\Device\\Harddisk0\\Partition0") == NULL) {
        PDEVICE_OBJECT raw_dev = NULL;
        if (NT_SUCCESS(IoCreateDevice(drv, sizeof(AHCI_IO_DEV_EXT),
                                      "\\Device\\Harddisk0\\Partition0",
                                      DO_BUFFERED_IO, &raw_dev))) {
            AHCI_IO_DEV_EXT *rext = (AHCI_IO_DEV_EXT *)raw_dev->DeviceExtension;
            rext->Disk        = d;
            rext->StartLba    = 0ULL;
            rext->SectorCount = d->SectorCount;
            rext->IsPartition = FALSE;
        }
    }

    uint8_t sec0[512];
    if (!NT_SUCCESS(ahci_read_sectors_internal(d, 0ULL, 1U, sec0))) return;
    if (sec0[510] != 0x55U || sec0[511] != 0xAAU) return;

    uint64_t part_start = 0ULL;
    uint64_t part_cnt   = 0ULL;
    uint8_t  mbr_type   = sec0[446 + 4];
    if (mbr_type == 0xEEU) {
        /* Protective MBR -> inspect GPT header at LBA 1 and partition entries */
        uint8_t hdr[512];
        if (NT_SUCCESS(ahci_read_sectors_internal(d, 1ULL, 1U, hdr)) &&
            hdr[0] == 'E' && hdr[1] == 'F' && hdr[2] == 'I' && hdr[3] == ' ' &&
            hdr[4] == 'P' && hdr[5] == 'A' && hdr[6] == 'R' && hdr[7] == 'T') {
            uint64_t ent_lba  = rd_le64(hdr + 72);
            uint32_t ent_cnt  = rd_le32(hdr + 80);
            uint32_t ent_size = rd_le32(hdr + 84);
            if (ent_size == 128U && ent_cnt > 0U) {
                uint8_t ent_sec[512];
                if (NT_SUCCESS(ahci_read_sectors_internal(d, ent_lba, 1U, ent_sec))) {
                    for (uint32_t e = 0U; e < 4U && e < ent_cnt; ++e) {
                        const uint8_t *ep = ent_sec + e * 128U;
                        BOOLEAN nonzero = FALSE;
                        for (uint32_t k = 0U; k < 16U; ++k) {
                            if (ep[k] != 0U) { nonzero = TRUE; break; }
                        }
                        if (!nonzero) continue;
                        uint64_t flba = rd_le64(ep + 32);
                        uint64_t llba = rd_le64(ep + 40);
                        if (flba > 0ULL && llba >= flba) {
                            part_start = flba;
                            part_cnt   = (llba - flba) + 1ULL;
                            break;
                        }
                    }
                }
            }
        }
    } else if (mbr_type != 0U) {
        part_start = (uint64_t)rd_le32(sec0 + 446 + 8);
        part_cnt   = (uint64_t)rd_le32(sec0 + 446 + 12);
    }

    if (part_start > 0ULL && part_cnt > 0ULL) {
        PDEVICE_OBJECT part_dev = NULL;
        if (NT_SUCCESS(IoCreateDevice(drv, sizeof(AHCI_IO_DEV_EXT),
                                      "\\Device\\Harddisk0\\Partition1",
                                      DO_BUFFERED_IO, &part_dev))) {
            AHCI_IO_DEV_EXT *pext = (AHCI_IO_DEV_EXT *)part_dev->DeviceExtension;
            pext->Disk        = d;
            pext->StartLba    = part_start;
            pext->SectorCount = part_cnt;
            pext->IsPartition = TRUE;
        }
    }
}

static BOOLEAN ahci_init_port(uint32_t port_idx) {
    if (g_AhciDiskCount >= APEX_AHCI_MAX_DISKS) return FALSE;
    volatile uint8_t *port = g_AhciAbar + AHCI_PORT_BASE + port_idx * AHCI_PORT_STRIDE;

    uint32_t ssts = ahci_rd32(port, AHCI_PX_SSTS);
    uint8_t det = (uint8_t)(ssts & 0x0FU);
    uint8_t ipm = (uint8_t)((ssts >> 8) & 0x0FU);
    if (det != 0x03U || ipm != 0x01U) {
        return FALSE;
    }

    uint32_t sig = ahci_rd32(port, AHCI_PX_SIG);
    if (sig != AHCI_SIG_ATA) {
        return FALSE;
    }

    if (!ahci_stop_port(port)) {
        HalDisplayString("[AHCI] WARN: failed to stop command engine on port ");
        HalPrintDec(port_idx);
        HalDisplayString("\n");
        return FALSE;
    }

    uint64_t meta_phys = 0ULL;
    uint8_t *meta_va = (uint8_t *)HalAllocateCommonBuffer(g_AhciDma, PAGE_SIZE, &meta_phys);
    if (!meta_va) return FALSE;
    ahci_zero(meta_va, PAGE_SIZE);

    uint64_t bounce_phys = 0ULL;
    uint8_t *bounce_va = (uint8_t *)HalAllocateCommonBuffer(g_AhciDma, AHCI_BOUNCE_BYTES, &bounce_phys);
    if (!bounce_va) {
        HalFreeCommonBuffer(g_AhciDma, PAGE_SIZE, meta_phys, meta_va);
        return FALSE;
    }
    ahci_zero(bounce_va, AHCI_BOUNCE_BYTES);

    uint64_t clb_phys = meta_phys + 0x000ULL;
    uint64_t fb_phys  = meta_phys + 0x400ULL;

    ahci_wr32(port, AHCI_PX_CLB,  (uint32_t)(clb_phys & 0xFFFFFFFFULL));
    ahci_wr32(port, AHCI_PX_CLBU, (uint32_t)(clb_phys >> 32));
    ahci_wr32(port, AHCI_PX_FB,   (uint32_t)(fb_phys & 0xFFFFFFFFULL));
    ahci_wr32(port, AHCI_PX_FBU,  (uint32_t)(fb_phys >> 32));
    ahci_wr32(port, AHCI_PX_SERR, 0xFFFFFFFFU);
    ahci_wr32(port, AHCI_PX_IS,   0xFFFFFFFFU);
    ahci_wr32(port, AHCI_PX_IE,   0U);

    ahci_start_port(port);

    AHCI_DISK_STATE *d = &g_AhciDisks[g_AhciDiskCount];
    ahci_zero(d, sizeof(*d));
    d->PortIndex  = port_idx;
    d->DiskIndex  = g_AhciDiskCount;
    d->SectorSize = 512U;
    d->PortRegs   = port;
    d->MetaVa     = meta_va;
    d->MetaPhys   = meta_phys;
    d->BounceVa   = bounce_va;
    d->BouncePhys = bounce_phys;

    /* Issue IDENTIFY DEVICE (0xEC) */
    NTSTATUS st = ahci_issue_cmd(d, ATA_CMD_IDENTIFY, 0ULL, 0U, 512U, FALSE);
    if (!NT_SUCCESS(st)) {
        HalDisplayString("[AHCI] WARN: IDENTIFY failed on port ");
        HalPrintDec(port_idx);
        HalDisplayString("\n");
        return FALSE;
    }

    const uint16_t *id = (const uint16_t *)bounce_va;
    uint64_t sectors = 0ULL;
    if ((id[83] & (1U << 10)) != 0U) {
        sectors = (uint64_t)id[100]
                | ((uint64_t)id[101] << 16)
                | ((uint64_t)id[102] << 32)
                | ((uint64_t)id[103] << 48);
    }
    if (sectors == 0ULL) {
        sectors = (uint64_t)id[60] | ((uint64_t)id[61] << 16);
    }
    if (sectors == 0ULL) return FALSE;

    for (uint32_t i = 0U; i < 20U; ++i) {
        d->Model[i * 2U]      = (char)(id[27U + i] >> 8);
        d->Model[i * 2U + 1U] = (char)(id[27U + i] & 0xFFU);
    }
    d->Model[40] = '\0';
    for (int i = 39; i >= 0; --i) {
        if (d->Model[i] == ' ' || d->Model[i] == '\0') d->Model[i] = '\0';
        else break;
    }
    if (d->Model[0] == '\0') {
        const char *fb = "AHCI SATA Disk";
        for (uint32_t i = 0U; fb[i]; ++i) d->Model[i] = fb[i];
    }

    d->Name[0] = 'a'; d->Name[1] = 'h'; d->Name[2] = 'c'; d->Name[3] = 'i';
    d->Name[4] = (char)('0' + (g_AhciDiskCount % 10U));
    d->Name[5] = '\0';

    d->SectorCount = sectors;
    d->Present     = TRUE;

    d->BlkDev.SectorCount     = sectors;
    d->BlkDev.SectorSize      = 512U;
    d->BlkDev.ReadOnly        = FALSE;
    d->BlkDev.Context         = d;
    d->BlkDev.ReadSectors     = ahci_blk_read;
    d->BlkDev.WriteSectors    = ahci_blk_write;
    d->BlkDev.Flush           = ahci_blk_flush;
    d->BlkDev.ReadOps         = 0ULL;
    d->BlkDev.WriteOps        = 0ULL;
    d->BlkDev.FlushOps        = 0ULL;
    d->BlkDev.FaultEnabled    = FALSE;
    d->BlkDev.FailAfterWrites = 0U;

    (void)ApexBlkRegisterDisk(d->Name, d->Model, APEX_BLK_BUS_AHCI, FALSE, &d->BlkDev, NULL);

    HalDisplayString("[AHCI] port=");
    HalPrintDec(port_idx);
    HalDisplayString(" dev=");
    HalDisplayString(d->Name);
    HalDisplayString(" sectors=");
    HalPrintDec((ULONG)sectors);
    HalDisplayString(" (");
    HalPrintDec((ULONG)(sectors / 2048ULL));
    HalDisplayString(" MiB) model=");
    HalDisplayString(d->Model);
    HalDisplayString("\n");

    g_AhciDiskCount++;
    return TRUE;
}

NTSTATUS AhciDriverEntry(void) {
    g_AhciPresent   = FALSE;
    g_AhciDiskCount = 0U;
    ahci_zero(g_AhciDisks, sizeof(g_AhciDisks));

    if (PciGetDeviceCount() == 0U) {
        (void)PciEnumerateBus();
    }

    const PCI_DEVICE_INFO *ahci = NULL;
    ULONG cnt = PciGetDeviceCount();
    for (ULONG i = 0U; i < cnt; ++i) {
        const PCI_DEVICE_INFO *p = PciGetDevice(i);
        if (p && p->ClassCode == 0x01U && p->Subclass == 0x06U && p->ProgIf == 0x01U) {
            ahci = p;
            break;
        }
    }
    if (!ahci) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    uint32_t bar5_lo = PciReadConfig32(ahci->Bus, ahci->Device, ahci->Function, 0x24U);
    if ((bar5_lo & 0x01U) != 0U) {
        return STATUS_DEVICE_BUSY;
    }
    uint64_t abar_phys = (uint64_t)(bar5_lo & ~0x0FU);
    if (abar_phys == 0ULL) {
        return STATUS_DEVICE_BUSY;
    }

    PciEnableBusMaster(ahci);

    DMA_DESCRIPTION ddesc;
    ahci_zero(&ddesc, sizeof(ddesc));
    ddesc.Master             = TRUE;
    ddesc.Dma64BitAddresses  = TRUE;
    ddesc.MaxPhysicalAddress = 0xFFFFFFFFULL;
    ddesc.MaxMapRegisters    = 16U;
    g_AhciDma = IoGetDmaAdapter(&ddesc);
    if (!g_AhciDma) return STATUS_INSUFFICIENT_RESOURCES;

    g_AhciAbar = (volatile uint8_t *)MmMapIoSpace(abar_phys, 0x2000U, MmNonCached);
    if (!g_AhciAbar) return STATUS_INSUFFICIENT_RESOURCES;

    /* BIOS/OS handoff if supported */
    uint32_t cap2 = ahci_rd32(g_AhciAbar, AHCI_REG_CAP2);
    if ((cap2 & AHCI_CAP2_BOH) != 0U) {
        uint32_t bohc = ahci_rd32(g_AhciAbar, AHCI_REG_BOHC);
        if ((bohc & AHCI_BOHC_BOS) != 0U) {
            ahci_wr32(g_AhciAbar, AHCI_REG_BOHC, bohc | AHCI_BOHC_OOS);
            for (uint32_t i = 0U; i < 50000U; ++i) {
                if ((ahci_rd32(g_AhciAbar, AHCI_REG_BOHC) & AHCI_BOHC_BOS) == 0U) break;
                ahci_delay_brief();
            }
        }
    }

    /* Enable AHCI mode (GHC.AE), keep interrupts disabled (polling mode) */
    uint32_t ghc = ahci_rd32(g_AhciAbar, AHCI_REG_GHC);
    ghc |= AHCI_GHC_AE;
    ghc &= ~AHCI_GHC_IE;
    ahci_wr32(g_AhciAbar, AHCI_REG_GHC, ghc);

    uint32_t pi = ahci_rd32(g_AhciAbar, AHCI_REG_PI);
    g_AhciVersion = ahci_rd32(g_AhciAbar, AHCI_REG_VS);
    g_AhciPciBus  = ahci->Bus;
    g_AhciPciDev  = ahci->Device;
    g_AhciPciFunc = ahci->Function;
    g_AhciPresent = TRUE;

    HalDisplayString("[AHCI] Controller pci=");
    HalPrintDec(ahci->Bus); HalPutChar(':');
    HalPrintDec(ahci->Device); HalPutChar('.');
    HalPrintDec(ahci->Function);
    HalDisplayString(" ABAR=0x");
    HalPrintHex((ULONG)abar_phys);
    HalDisplayString(" VS=0x");
    HalPrintHex(g_AhciVersion);
    HalDisplayString(" PI=0x");
    HalPrintHex(pi);
    HalDisplayString("\n");

    for (uint32_t p = 0U; p < 32U; ++p) {
        if ((pi & (1U << p)) != 0U) {
            (void)ahci_init_port(p);
        }
    }

    if (g_AhciDiskCount > 0U) {
        ahci_maybe_expose_harddisk0(&g_AhciDisks[0]);
    }

    return (g_AhciDiskCount > 0U) ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

BOOLEAN AhciIsControllerPresent(void) {
    return g_AhciPresent;
}

uint32_t AhciGetDiskCount(void) {
    return g_AhciDiskCount;
}

NTSTATUS AhciGetDiskSummary(uint32_t index, APEX_AHCI_DISK_SUMMARY *out_sum) {
    if (!out_sum || index >= g_AhciDiskCount) return STATUS_INVALID_PARAMETER;
    const AHCI_DISK_STATE *d = &g_AhciDisks[index];
    ahci_zero(out_sum, sizeof(*out_sum));
    out_sum->PortIndex   = d->PortIndex;
    out_sum->SectorCount = d->SectorCount;
    out_sum->SectorSize  = d->SectorSize;
    ahci_copy(out_sum->Name, d->Name, sizeof(out_sum->Name));
    ahci_copy(out_sum->Model, d->Model, sizeof(out_sum->Model));
    return STATUS_SUCCESS;
}

void AhciDumpInfo(void) {
    if (!g_AhciPresent) {
        HalDisplayString("AHCI: no controller detected.\n");
        return;
    }
    HalDisplayString("AHCI Controller pci=");
    HalPrintDec(g_AhciPciBus); HalPutChar(':');
    HalPrintDec(g_AhciPciDev); HalPutChar('.');
    HalPrintDec(g_AhciPciFunc);
    HalDisplayString(" disks=");
    HalPrintDec(g_AhciDiskCount);
    HalDisplayString("\n");
    for (uint32_t i = 0U; i < g_AhciDiskCount; ++i) {
        const AHCI_DISK_STATE *d = &g_AhciDisks[i];
        HalDisplayString("  ");
        HalDisplayString(d->Name);
        HalDisplayString(" port=");
        HalPrintDec(d->PortIndex);
        HalDisplayString(" sectors=");
        HalPrintDec((ULONG)d->SectorCount);
        HalDisplayString(" model=");
        HalDisplayString(d->Model);
        HalDisplayString("\n");
    }
}

#else /* APEX_HOST_BUILD */
NTSTATUS AhciDriverEntry(void) { return STATUS_OBJECT_NAME_NOT_FOUND; }
BOOLEAN  AhciIsControllerPresent(void) { return FALSE; }
uint32_t AhciGetDiskCount(void) { return 0U; }
NTSTATUS AhciGetDiskSummary(uint32_t index, APEX_AHCI_DISK_SUMMARY *out_sum) {
    UNUSED(index); UNUSED(out_sum);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
void AhciDumpInfo(void) {}
#endif /* APEX_HOST_BUILD */
