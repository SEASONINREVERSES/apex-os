#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_drv.h"
#include "apex_blk.h"
#include "apex_scsi.h"
#include "apex_virtio_scsi.h"

/* ============================================================================
 * Apex OS Milestone 64: VirtIO-SCSI 1.0+ PCI Polling Driver
 * Original MIT C11 implementation reusing shared SCSI CDB builders/sense parser
 * from drivers/storage/scsi_core.c and registering targets as vscsi0..N.
 * ============================================================================ */

#ifndef STATUS_NO_SUCH_DEVICE
#define STATUS_NO_SUCH_DEVICE  ((NTSTATUS)0xC000000EL)
#endif
#ifndef STATUS_IO_DEVICE_ERROR
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185L)
#endif
#ifndef STATUS_DEVICE_BUSY
#define STATUS_DEVICE_BUSY     ((NTSTATUS)0x80000011L)
#endif

#define VIRTIO_PCI_VENDOR_ID         0x1AF4U
#define VIRTIO_SCSI_DEV_MODERN       0x1048U
#define VIRTIO_SCSI_DEV_TRANSITIONAL 0x1004U

#define PCI_CAP_ID_VNDR              0x09U
#define VIRTIO_PCI_CAP_COMMON_CFG    1U
#define VIRTIO_PCI_CAP_NOTIFY_CFG    2U
#define VIRTIO_PCI_CAP_ISR_CFG       3U
#define VIRTIO_PCI_CAP_DEVICE_CFG    4U

#define VIRTIO_STATUS_ACKNOWLEDGE    0x01U
#define VIRTIO_STATUS_DRIVER         0x02U
#define VIRTIO_STATUS_DRIVER_OK      0x04U
#define VIRTIO_STATUS_FEATURES_OK    0x08U
#define VIRTIO_STATUS_FAILED         0x80U
#define VIRTIO_F_VERSION_1_HI_BIT    (1U << 0) /* bit 32 */

#define VIRTQ_DESC_F_NEXT            1U
#define VIRTQ_DESC_F_WRITE           2U
#define VSCSI_MAX_QSIZE              32U
#define VSCSI_POLL_TIMEOUT           10000000U
#define VSCSI_MAX_TARGETS            8U
#define VSCSI_MAX_DISKS              4U
#define VSCSI_QUEUE_REQUEST          2U
#define VSCSI_SENSE_SIZE             96U
#define VSCSI_CDB_SIZE               32U
#define VSCSI_DMA_BUF_BYTES          65536U

typedef struct __attribute__((packed)) _VSCSI_PCI_COMMON_CFG {
    uint32_t device_feature_select;
    uint32_t device_feature;
    uint32_t driver_feature_select;
    uint32_t driver_feature;
    uint16_t msix_config;
    uint16_t num_queues;
    uint8_t  device_status;
    uint8_t  config_generation;
    uint16_t queue_select;
    uint16_t queue_size;
    uint16_t queue_msix_vector;
    uint16_t queue_enable;
    uint16_t queue_notify_off;
    uint64_t queue_desc;
    uint64_t queue_driver;
    uint64_t queue_device;
} VSCSI_PCI_COMMON_CFG;

typedef struct __attribute__((packed)) _VSCSI_DESC {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} VSCSI_DESC;

typedef struct __attribute__((packed)) _VSCSI_AVAIL {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[VSCSI_MAX_QSIZE];
} VSCSI_AVAIL;

typedef struct __attribute__((packed)) _VSCSI_USED_ELEM {
    uint32_t id;
    uint32_t len;
} VSCSI_USED_ELEM;

typedef struct __attribute__((packed)) _VSCSI_USED {
    uint16_t        flags;
    uint16_t        idx;
    VSCSI_USED_ELEM ring[VSCSI_MAX_QSIZE];
} VSCSI_USED;

typedef struct __attribute__((packed)) _VSCSI_CMD_REQ {
    uint8_t  lun[8];
    uint64_t tag;
    uint8_t  task_attr;
    uint8_t  prio;
    uint8_t  crn;
    uint8_t  cdb[VSCSI_CDB_SIZE];
} VSCSI_CMD_REQ;

typedef struct __attribute__((packed)) _VSCSI_CMD_RESP {
    uint32_t sense_len;
    uint32_t resid;
    uint16_t status_qualifier;
    uint8_t  status;
    uint8_t  response;
    uint8_t  sense[VSCSI_SENSE_SIZE];
} VSCSI_CMD_RESP;

typedef struct _VSCSI_DISK_CTX {
    BOOLEAN        Present;
    uint8_t        Target;
    uint8_t        Lun;
    uint32_t       SectorSize;
    uint64_t       SectorCount;
    BOOLEAN        ReadOnly;
    char           Name[16];
    char           Model[40];
    APEX_BLOCK_DEV BlkDev;
} VSCSI_DISK_CTX;

typedef struct _VSCSI_CTRL {
    BOOLEAN                        Initialized;
    uint8_t                        Bus;
    uint8_t                        Device;
    uint8_t                        Function;
    uint16_t                       DeviceId;
    uint32_t                       NotifyOffMult;
    volatile VSCSI_PCI_COMMON_CFG *Common;
    volatile uint8_t              *NotifyBase;
    uint32_t                       NotifyCapLen;
    uint16_t                       ReqNotifyOff;
    uint16_t                       ReqQSize;
    VSCSI_DESC                    *DescVa;
    uint64_t                       DescPhys;
    VSCSI_AVAIL                   *AvailVa;
    uint64_t                       AvailPhys;
    VSCSI_USED                    *UsedVa;
    uint64_t                       UsedPhys;
    uint16_t                       AvailIdx;
    uint16_t                       UsedIdx;
    PDMA_ADAPTER                   Dma;
    VSCSI_CMD_REQ                 *ReqVa;
    uint64_t                       ReqPhys;
    VSCSI_CMD_RESP                *RespVa;
    uint64_t                       RespPhys;
    uint8_t                       *DataVa;
    uint64_t                       DataPhys;
    uint64_t                       NextTag;
    uint32_t                       DiskCount;
    VSCSI_DISK_CTX                 Disks[VSCSI_MAX_DISKS];
} VSCSI_CTRL;

static VSCSI_CTRL g_Vscsi;

static void vscsi_zero(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0U; i < n; ++i) p[i] = 0U;
}

static void vscsi_copy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0U; i < n; ++i) d[i] = s[i];
}

static void vscsi_str_copy(char *dst, const char *src, size_t cap) {
    if (!dst || cap == 0U) return;
    size_t i = 0U;
    if (src) {
        while (i + 1U < cap && src[i] != '\0') {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = '\0';
}

static inline void vscsi_mb(void) {
    __asm__ __volatile__ ("mfence" ::: "memory");
}

static uint64_t vscsi_read_bar_phys(uint8_t bus, uint8_t dev, uint8_t func, uint8_t bar_idx) {
    uint8_t off = (uint8_t)(0x10U + bar_idx * 4U);
    uint32_t lo = PciReadConfig32(bus, dev, func, off);
    if ((lo & 1U) != 0U) return 0ULL; /* Skip I/O BAR */
    uint64_t phys = (uint64_t)(lo & ~0x0FU);
    if ((lo & 0x06U) == 0x04U) {
        uint32_t hi = PciReadConfig32(bus, dev, func, (uint8_t)(off + 4U));
        phys |= ((uint64_t)hi << 32);
    }
    return phys;
}

static uint8_t vscsi_pci_rd8(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off) {
    uint32_t d = PciReadConfig32(bus, dev, func, (uint8_t)(off & ~3U));
    return (uint8_t)((d >> ((off & 3U) * 8U)) & 0xFFU);
}

static uint16_t vscsi_pci_rd16(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off) {
    uint32_t d = PciReadConfig32(bus, dev, func, (uint8_t)(off & ~3U));
    return (uint16_t)((d >> ((off & 2U) * 8U)) & 0xFFFFU);
}

static BOOLEAN vscsi_parse_pci_caps(const PCI_DEVICE_INFO *pci,
                                    uint64_t *out_common_phys, uint32_t *out_common_len,
                                    uint64_t *out_notify_phys, uint32_t *out_notify_len,
                                    uint32_t *out_notify_mult) {
    uint16_t status = vscsi_pci_rd16(pci->Bus, pci->Device, pci->Function, 0x06U);
    if ((status & (1U << 4)) == 0U) return FALSE;

    uint8_t cap = vscsi_pci_rd8(pci->Bus, pci->Device, pci->Function, 0x34U);
    BOOLEAN got_common = FALSE, got_notify = FALSE;
    for (uint32_t guard = 0U; guard < 48U && cap >= 0x40U; ++guard) {
        uint8_t cap_id = vscsi_pci_rd8(pci->Bus, pci->Device, pci->Function, cap);
        uint8_t next   = vscsi_pci_rd8(pci->Bus, pci->Device, pci->Function, (uint8_t)(cap + 1U));
        if (cap_id == PCI_CAP_ID_VNDR) {
            uint8_t cfg_type = vscsi_pci_rd8(pci->Bus, pci->Device, pci->Function, (uint8_t)(cap + 3U));
            uint8_t bar      = vscsi_pci_rd8(pci->Bus, pci->Device, pci->Function, (uint8_t)(cap + 4U));
            uint32_t offset  = PciReadConfig32(pci->Bus, pci->Device, pci->Function, (uint8_t)(cap + 8U));
            uint32_t length  = PciReadConfig32(pci->Bus, pci->Device, pci->Function, (uint8_t)(cap + 12U));
            uint64_t base    = vscsi_read_bar_phys(pci->Bus, pci->Device, pci->Function, bar);
            if (base != 0ULL) {
                if (cfg_type == VIRTIO_PCI_CAP_COMMON_CFG) {
                    *out_common_phys = base + offset;
                    *out_common_len  = length ? length : 64U;
                    got_common = TRUE;
                } else if (cfg_type == VIRTIO_PCI_CAP_NOTIFY_CFG) {
                    *out_notify_phys = base + offset;
                    *out_notify_len  = length ? length : 4096U;
                    *out_notify_mult = PciReadConfig32(pci->Bus, pci->Device, pci->Function, (uint8_t)(cap + 16U));
                    got_notify = TRUE;
                }
            }
        }
        cap = next;
    }
    return (got_common && got_notify) ? TRUE : FALSE;
}

static NTSTATUS vscsi_submit_cmd(uint8_t target, uint8_t lun,
                                 const uint8_t *cdb, uint8_t cdb_len,
                                 void *data_buf, uint32_t data_len,
                                 BOOLEAN dir_in,
                                 APEX_SCSI_SENSE *out_sense,
                                 uint8_t *out_scsi_status) {
    if (!g_Vscsi.Initialized || !cdb || cdb_len == 0U || cdb_len > VSCSI_CDB_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }
    if (data_len > VSCSI_DMA_BUF_BYTES) return STATUS_INVALID_PARAMETER;

    vscsi_zero(g_Vscsi.ReqVa, sizeof(*g_Vscsi.ReqVa));
    vscsi_zero(g_Vscsi.RespVa, sizeof(*g_Vscsi.RespVa));

    /* VirtIO-SCSI LUN addressing: [0]=1, [1]=target, [2..3]=lun (BE) */
    g_Vscsi.ReqVa->lun[0] = 1U;
    g_Vscsi.ReqVa->lun[1] = target;
    g_Vscsi.ReqVa->lun[2] = 0U;
    g_Vscsi.ReqVa->lun[3] = lun;
    g_Vscsi.ReqVa->tag    = ++g_Vscsi.NextTag;
    vscsi_copy(g_Vscsi.ReqVa->cdb, cdb, cdb_len);

    if (data_len > 0U && !dir_in && data_buf) {
        vscsi_copy(g_Vscsi.DataVa, data_buf, data_len);
    }

    uint16_t d = 0U;
    /* Desc 0: request header (device-readable) */
    g_Vscsi.DescVa[d].addr  = g_Vscsi.ReqPhys;
    g_Vscsi.DescVa[d].len   = (uint32_t)sizeof(VSCSI_CMD_REQ);
    g_Vscsi.DescVa[d].flags = VIRTQ_DESC_F_NEXT;
    g_Vscsi.DescVa[d].next  = (uint16_t)(d + 1U);
    d++;

    if (data_len > 0U && !dir_in) {
        /* Write data buffer BEFORE response header (device-readable) */
        g_Vscsi.DescVa[d].addr  = g_Vscsi.DataPhys;
        g_Vscsi.DescVa[d].len   = data_len;
        g_Vscsi.DescVa[d].flags = VIRTQ_DESC_F_NEXT;
        g_Vscsi.DescVa[d].next  = (uint16_t)(d + 1U);
        d++;
    }

    /* Response header (device-writable) */
    g_Vscsi.DescVa[d].addr  = g_Vscsi.RespPhys;
    g_Vscsi.DescVa[d].len   = (uint32_t)sizeof(VSCSI_CMD_RESP);
    g_Vscsi.DescVa[d].flags = VIRTQ_DESC_F_WRITE | ((data_len > 0U && dir_in) ? VIRTQ_DESC_F_NEXT : 0U);
    g_Vscsi.DescVa[d].next  = (data_len > 0U && dir_in) ? (uint16_t)(d + 1U) : 0U;
    d++;

    if (data_len > 0U && dir_in) {
        /* Read data buffer AFTER response header (device-writable) */
        g_Vscsi.DescVa[d].addr  = g_Vscsi.DataPhys;
        g_Vscsi.DescVa[d].len   = data_len;
        g_Vscsi.DescVa[d].flags = VIRTQ_DESC_F_WRITE;
        g_Vscsi.DescVa[d].next  = 0U;
    }

    uint16_t slot = (uint16_t)(g_Vscsi.AvailIdx % g_Vscsi.ReqQSize);
    g_Vscsi.AvailVa->ring[slot] = 0U;
    vscsi_mb();
    g_Vscsi.AvailIdx++;
    g_Vscsi.AvailVa->idx = g_Vscsi.AvailIdx;
    vscsi_mb();

    uint32_t notify_off = (uint32_t)g_Vscsi.ReqNotifyOff * g_Vscsi.NotifyOffMult;
    volatile uint16_t *notify = (volatile uint16_t *)(g_Vscsi.NotifyBase + notify_off);
    *notify = VSCSI_QUEUE_REQUEST;

    BOOLEAN done = FALSE;
    for (uint32_t i = 0U; i < VSCSI_POLL_TIMEOUT; ++i) {
        vscsi_mb();
        if (g_Vscsi.UsedVa->idx != g_Vscsi.UsedIdx) {
            g_Vscsi.UsedIdx = g_Vscsi.UsedVa->idx;
            done = TRUE;
            break;
        }
    }
    if (!done) return STATUS_DEVICE_BUSY;

    if (out_scsi_status) *out_scsi_status = g_Vscsi.RespVa->status;
    if (out_sense) {
        ScsiParseSense(g_Vscsi.RespVa->sense, g_Vscsi.RespVa->sense_len, out_sense);
    }

    if (g_Vscsi.RespVa->response != 0U) {
        return STATUS_NO_SUCH_DEVICE;
    }
    if (g_Vscsi.RespVa->status != SCSI_STATUS_GOOD) {
        return STATUS_IO_DEVICE_ERROR;
    }
    if (data_len > 0U && dir_in && data_buf) {
        vscsi_copy(data_buf, g_Vscsi.DataVa, data_len);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS vscsi_rw_sectors(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count,
                                 void *buf, BOOLEAN write) {
    if (!dev || !buf || !dev->Context) return STATUS_INVALID_PARAMETER;
    VSCSI_DISK_CTX *dc = (VSCSI_DISK_CTX *)dev->Context;
    if (!dc->Present || count == 0U) return STATUS_INVALID_PARAMETER;
    if (write && dc->ReadOnly) return STATUS_IO_DEVICE_ERROR;
    if (lba >= dc->SectorCount || (uint64_t)count > dc->SectorCount - lba) {
        return STATUS_INVALID_PARAMETER;
    }

    uint32_t max_chunk = VSCSI_DMA_BUF_BYTES / dc->SectorSize;
    if (max_chunk == 0U) return STATUS_INVALID_PARAMETER;

    uint8_t *ptr = (uint8_t *)buf;
    uint32_t rem = count;
    uint64_t cur = lba;
    while (rem > 0U) {
        uint32_t chunk = (rem > max_chunk) ? max_chunk : rem;
        uint32_t bytes = chunk * dc->SectorSize;
        NTSTATUS st;
        if (cur <= 0xFFFFFFFFULL && chunk <= 0xFFFFU) {
            uint8_t cdb[10];
            if (write) ScsiBuildWrite10(cdb, (uint32_t)cur, (uint16_t)chunk);
            else       ScsiBuildRead10(cdb, (uint32_t)cur, (uint16_t)chunk);
            st = vscsi_submit_cmd(dc->Target, dc->Lun, cdb, 10U, ptr, bytes,
                                  write ? FALSE : TRUE, NULL, NULL);
        } else {
            uint8_t cdb[16];
            if (write) ScsiBuildWrite16(cdb, cur, chunk);
            else       ScsiBuildRead16(cdb, cur, chunk);
            st = vscsi_submit_cmd(dc->Target, dc->Lun, cdb, 16U, ptr, bytes,
                                  write ? FALSE : TRUE, NULL, NULL);
        }
        if (!NT_SUCCESS(st)) return st;
        ptr += bytes;
        cur += chunk;
        rem -= chunk;
    }
    if (write) dev->WriteOps += count;
    else       dev->ReadOps += count;
    return STATUS_SUCCESS;
}

static NTSTATUS vscsi_blk_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    return vscsi_rw_sectors(dev, lba, count, buf, FALSE);
}

static NTSTATUS vscsi_blk_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    return vscsi_rw_sectors(dev, lba, count, (void *)buf, TRUE);
}

static NTSTATUS vscsi_blk_flush(APEX_BLOCK_DEV *dev) {
    if (!dev || !dev->Context) return STATUS_INVALID_PARAMETER;
    VSCSI_DISK_CTX *dc = (VSCSI_DISK_CTX *)dev->Context;
    if (!dc->Present) return STATUS_INVALID_PARAMETER;
    uint8_t cdb[10];
    ScsiBuildSyncCache10(cdb);
    NTSTATUS st = vscsi_submit_cmd(dc->Target, dc->Lun, cdb, 10U, NULL, 0U, FALSE, NULL, NULL);
    if (NT_SUCCESS(st)) dev->FlushOps++;
    return st;
}

static void vscsi_probe_targets(void) {
    for (uint8_t tgt = 0U; tgt < VSCSI_MAX_TARGETS && g_Vscsi.DiskCount < VSCSI_MAX_DISKS; ++tgt) {
        uint8_t inq_cdb[6];
        uint8_t inq_buf[36];
        ScsiBuildInquiry(inq_cdb, sizeof(inq_buf));
        vscsi_zero(inq_buf, sizeof(inq_buf));
        NTSTATUS st = vscsi_submit_cmd(tgt, 0U, inq_cdb, 6U, inq_buf, sizeof(inq_buf), TRUE, NULL, NULL);
        if (!NT_SUCCESS(st)) continue;

        APEX_SCSI_INQUIRY inq;
        if (!ScsiParseInquiry(inq_buf, sizeof(inq_buf), &inq)) continue;
        if (inq.PeripheralType != 0x00U && inq.PeripheralType != 0x05U) continue; /* SBC disk or MMC CD */

        /* Clear initial UNIT ATTENTION via TEST UNIT READY */
        uint8_t tur_cdb[6];
        ScsiBuildTestUnitReady(tur_cdb);
        for (uint32_t r = 0U; r < 3U; ++r) {
            if (NT_SUCCESS(vscsi_submit_cmd(tgt, 0U, tur_cdb, 6U, NULL, 0U, FALSE, NULL, NULL))) break;
        }

        uint64_t sectors = 0ULL;
        uint32_t sec_sz  = 512U;
        BOOLEAN overflow = FALSE;
        uint8_t cap10_cdb[10];
        uint8_t cap10_buf[8];
        ScsiBuildReadCapacity10(cap10_cdb);
        vscsi_zero(cap10_buf, sizeof(cap10_buf));
        st = vscsi_submit_cmd(tgt, 0U, cap10_cdb, 10U, cap10_buf, sizeof(cap10_buf), TRUE, NULL, NULL);
        if (!NT_SUCCESS(st) || !ScsiParseReadCapacity10(cap10_buf, &sectors, &sec_sz, &overflow)) {
            continue;
        }
        if (overflow) {
            uint8_t cap16_cdb[16];
            uint8_t cap16_buf[32];
            ScsiBuildReadCapacity16(cap16_cdb, sizeof(cap16_buf));
            vscsi_zero(cap16_buf, sizeof(cap16_buf));
            if (NT_SUCCESS(vscsi_submit_cmd(tgt, 0U, cap16_cdb, 16U, cap16_buf, sizeof(cap16_buf), TRUE, NULL, NULL))) {
                (void)ScsiParseReadCapacity16(cap16_buf, &sectors, &sec_sz);
            }
        }
        if (sectors == 0ULL || (sec_sz != 512U && sec_sz != 2048U && sec_sz != 4096U)) continue;

        uint32_t idx = g_Vscsi.DiskCount;
        VSCSI_DISK_CTX *dc = &g_Vscsi.Disks[idx];
        vscsi_zero(dc, sizeof(*dc));
        dc->Present     = TRUE;
        dc->Target      = tgt;
        dc->Lun         = 0U;
        dc->SectorSize  = sec_sz;
        dc->SectorCount = sectors;
        dc->ReadOnly    = (inq.PeripheralType == 0x05U) ? TRUE : FALSE;

        dc->Name[0] = 'v'; dc->Name[1] = 's'; dc->Name[2] = 'c';
        dc->Name[3] = 's'; dc->Name[4] = 'i';
        dc->Name[5] = (char)('0' + (idx % 10U));
        dc->Name[6] = '\0';

        if (inq.Product[0]) vscsi_str_copy(dc->Model, inq.Product, sizeof(dc->Model));
        else                vscsi_str_copy(dc->Model, "VirtIO-SCSI Disk", sizeof(dc->Model));

        dc->BlkDev.SectorCount     = sectors;
        dc->BlkDev.SectorSize      = sec_sz;
        dc->BlkDev.ReadOnly        = dc->ReadOnly;
        dc->BlkDev.Context         = dc;
        dc->BlkDev.ReadSectors     = vscsi_blk_read;
        dc->BlkDev.WriteSectors    = dc->ReadOnly ? NULL : vscsi_blk_write;
        dc->BlkDev.Flush           = dc->ReadOnly ? NULL : vscsi_blk_flush;
        dc->BlkDev.ReadOps         = 0ULL;
        dc->BlkDev.WriteOps        = 0ULL;
        dc->BlkDev.FlushOps        = 0ULL;
        dc->BlkDev.FaultEnabled    = FALSE;
        dc->BlkDev.FailAfterWrites = 0U;

        (void)ApexBlkRegisterDisk(dc->Name, dc->Model, APEX_BLK_BUS_VIRTIO_SCSI,
                                  inq.Removable, &dc->BlkDev, NULL);
        g_Vscsi.DiskCount++;

        HalDisplayString("[VSCSI] Disk ");
        HalDisplayString(dc->Name);
        HalDisplayString(" target="); HalPrintDec((ULONG)tgt);
        HalDisplayString(" sectors="); HalPrintDec((ULONG)(sectors & 0xFFFFFFFFULL));
        HalDisplayString(" secsz="); HalPrintDec(sec_sz);
        HalDisplayString(" model=\""); HalDisplayString(dc->Model);
        HalDisplayString("\"\n");
    }
}

NTSTATUS VirtioScsiDriverEntry(void) {
    vscsi_zero(&g_Vscsi, sizeof(g_Vscsi));

    if (PciGetDeviceCount() == 0U) {
        PciEnumerateBus();
    }
    const PCI_DEVICE_INFO *pci = NULL;
    ULONG cnt = PciGetDeviceCount();
    for (ULONG i = 0U; i < cnt; ++i) {
        const PCI_DEVICE_INFO *p = PciGetDevice(i);
        if (p && p->VendorId == VIRTIO_PCI_VENDOR_ID &&
            (p->DeviceId == VIRTIO_SCSI_DEV_MODERN || p->DeviceId == VIRTIO_SCSI_DEV_TRANSITIONAL)) {
            pci = p;
            break;
        }
    }
    if (!pci) return STATUS_NO_SUCH_DEVICE;

    uint64_t common_phys = 0ULL, notify_phys = 0ULL;
    uint32_t common_len = 0U, notify_len = 0U, notify_mult = 0U;
    if (!vscsi_parse_pci_caps(pci, &common_phys, &common_len, &notify_phys, &notify_len, &notify_mult)) {
        return STATUS_IO_DEVICE_ERROR;
    }

    PciEnableBusMaster(pci);
    /* Disable legacy PCI INTx while operating in polling mode */
    {
        uint32_t cmd_sts = PciReadConfig32(pci->Bus, pci->Device, pci->Function, 0x04U);
        PciWriteConfig32(pci->Bus, pci->Device, pci->Function, 0x04U, (cmd_sts & 0xFFFFU) | (1U << 10));
    }

    g_Vscsi.Common = (volatile VSCSI_PCI_COMMON_CFG *)MmMapIoSpace(common_phys, common_len, MmNonCached);
    g_Vscsi.NotifyBase = (volatile uint8_t *)MmMapIoSpace(notify_phys, notify_len, MmNonCached);
    if (!g_Vscsi.Common || !g_Vscsi.NotifyBase) return STATUS_INSUFFICIENT_RESOURCES;

    g_Vscsi.Bus           = pci->Bus;
    g_Vscsi.Device        = pci->Device;
    g_Vscsi.Function      = pci->Function;
    g_Vscsi.DeviceId      = pci->DeviceId;
    g_Vscsi.NotifyOffMult = notify_mult;
    g_Vscsi.NotifyCapLen  = notify_len;

    /* VirtIO 1.0+ initialization sequence */
    g_Vscsi.Common->device_status = 0U;
    vscsi_mb();
    g_Vscsi.Common->device_status = VIRTIO_STATUS_ACKNOWLEDGE;
    g_Vscsi.Common->device_status = VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER;
    vscsi_mb();

    g_Vscsi.Common->device_feature_select = 1U;
    vscsi_mb();
    uint32_t fhi = g_Vscsi.Common->device_feature;
    if ((fhi & VIRTIO_F_VERSION_1_HI_BIT) == 0U) {
        g_Vscsi.Common->device_status |= VIRTIO_STATUS_FAILED;
        return STATUS_IO_DEVICE_ERROR;
    }
    g_Vscsi.Common->driver_feature_select = 0U;
    g_Vscsi.Common->driver_feature = 0U;
    g_Vscsi.Common->driver_feature_select = 1U;
    g_Vscsi.Common->driver_feature = VIRTIO_F_VERSION_1_HI_BIT;
    g_Vscsi.Common->device_status |= VIRTIO_STATUS_FEATURES_OK;
    vscsi_mb();
    if ((g_Vscsi.Common->device_status & VIRTIO_STATUS_FEATURES_OK) == 0U) {
        g_Vscsi.Common->device_status |= VIRTIO_STATUS_FAILED;
        return STATUS_IO_DEVICE_ERROR;
    }

    DMA_DESCRIPTION ddesc;
    vscsi_zero(&ddesc, sizeof(ddesc));
    ddesc.Master               = TRUE;
    ddesc.Dma64BitAddresses    = TRUE;
    ddesc.MaxPhysicalAddress   = 0xFFFFFFFFULL;
    ddesc.MaxMapRegisters      = 16U;
    g_Vscsi.Dma = IoGetDmaAdapter(&ddesc);
    if (!g_Vscsi.Dma) return STATUS_INSUFFICIENT_RESOURCES;

    g_Vscsi.Common->queue_select = VSCSI_QUEUE_REQUEST;
    vscsi_mb();
    uint16_t max_q = g_Vscsi.Common->queue_size;
    if (max_q == 0U) return STATUS_IO_DEVICE_ERROR;
    if (max_q > VSCSI_MAX_QSIZE) max_q = VSCSI_MAX_QSIZE;
    g_Vscsi.ReqQSize = max_q;

    g_Vscsi.DescVa  = (VSCSI_DESC *)HalAllocateCommonBuffer(g_Vscsi.Dma, PAGE_SIZE, &g_Vscsi.DescPhys);
    g_Vscsi.AvailVa = (VSCSI_AVAIL *)HalAllocateCommonBuffer(g_Vscsi.Dma, PAGE_SIZE, &g_Vscsi.AvailPhys);
    g_Vscsi.UsedVa  = (VSCSI_USED *)HalAllocateCommonBuffer(g_Vscsi.Dma, PAGE_SIZE, &g_Vscsi.UsedPhys);
    g_Vscsi.ReqVa   = (VSCSI_CMD_REQ *)HalAllocateCommonBuffer(g_Vscsi.Dma, PAGE_SIZE, &g_Vscsi.ReqPhys);
    g_Vscsi.RespVa  = (VSCSI_CMD_RESP *)HalAllocateCommonBuffer(g_Vscsi.Dma, PAGE_SIZE, &g_Vscsi.RespPhys);
    g_Vscsi.DataVa  = (uint8_t *)HalAllocateCommonBuffer(g_Vscsi.Dma, VSCSI_DMA_BUF_BYTES, &g_Vscsi.DataPhys);
    if (!g_Vscsi.DescVa || !g_Vscsi.AvailVa || !g_Vscsi.UsedVa ||
        !g_Vscsi.ReqVa  || !g_Vscsi.RespVa  || !g_Vscsi.DataVa) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    vscsi_zero(g_Vscsi.DescVa, PAGE_SIZE);
    vscsi_zero(g_Vscsi.AvailVa, PAGE_SIZE);
    vscsi_zero(g_Vscsi.UsedVa, PAGE_SIZE);
    g_Vscsi.AvailVa->flags = 1U; /* VIRTQ_AVAIL_F_NO_INTERRUPT (polling mode) */

    g_Vscsi.Common->queue_size   = max_q;
    g_Vscsi.Common->queue_desc   = g_Vscsi.DescPhys;
    g_Vscsi.Common->queue_driver = g_Vscsi.AvailPhys;
    g_Vscsi.Common->queue_device = g_Vscsi.UsedPhys;
    g_Vscsi.Common->queue_enable = 1U;
    g_Vscsi.ReqNotifyOff         = g_Vscsi.Common->queue_notify_off;
    vscsi_mb();

    g_Vscsi.Common->device_status |= VIRTIO_STATUS_DRIVER_OK;
    vscsi_mb();
    g_Vscsi.Initialized = TRUE;

    HalDisplayString("[VSCSI] Controller pci=");
    HalPrintDec((ULONG)pci->Bus); HalDisplayString(":");
    HalPrintDec((ULONG)pci->Device); HalDisplayString(".");
    HalPrintDec((ULONG)pci->Function);
    HalDisplayString(" devid="); HalPrintHex((uint64_t)pci->DeviceId);
    HalDisplayString(" qsize="); HalPrintDec((ULONG)max_q);
    HalDisplayString("\n");

    vscsi_probe_targets();
    return (g_Vscsi.DiskCount > 0U) ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE;
}

uint32_t VirtioScsiGetDiskCount(void) {
    return g_Vscsi.DiskCount;
}

void VirtioScsiPrintInfo(void) {
    if (!g_Vscsi.Initialized) {
        HalDisplayString("VirtIO-SCSI: no controller initialized\n");
        return;
    }
    HalDisplayString("VirtIO-SCSI: pci=");
    HalPrintDec((ULONG)g_Vscsi.Bus); HalDisplayString(":");
    HalPrintDec((ULONG)g_Vscsi.Device); HalDisplayString(".");
    HalPrintDec((ULONG)g_Vscsi.Function);
    HalDisplayString(" devid="); HalPrintHex((uint64_t)g_Vscsi.DeviceId);
    HalDisplayString(" disks="); HalPrintDec(g_Vscsi.DiskCount);
    HalDisplayString("\n");
    for (uint32_t i = 0U; i < g_Vscsi.DiskCount; ++i) {
        const VSCSI_DISK_CTX *dc = &g_Vscsi.Disks[i];
        HalDisplayString("  "); HalDisplayString(dc->Name);
        HalDisplayString(" target="); HalPrintDec((ULONG)dc->Target);
        HalDisplayString(" sectors="); HalPrintDec((ULONG)(dc->SectorCount & 0xFFFFFFFFULL));
        HalDisplayString(" secsz="); HalPrintDec(dc->SectorSize);
        HalDisplayString(" model=\""); HalDisplayString(dc->Model);
        HalDisplayString("\"\n");
    }
}
