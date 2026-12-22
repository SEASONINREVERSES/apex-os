/* ============================================================================
 * Apex OS Milestone 63 — NVM Express (NVMe 1.4) Polling Storage Driver
 * Original MIT C11 implementation for QEMU -machine q35 -device nvme & real HW.
 * ============================================================================ */

#include "apex_types.h"
#include "apex_nvme.h"
#include "apex_blk.h"
#include "apex_pcie.h"

#ifndef APEX_HOST_BUILD
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_io.h"
#include "apex_drv.h"
#include "arch/amd64/apex_arch64.h"

/* NVMe Controller Register offsets (BAR0) */
#define NVME_REG_CAP       0x0000U
#define NVME_REG_VS        0x0008U
#define NVME_REG_INTMS     0x000CU
#define NVME_REG_CC        0x0014U
#define NVME_REG_CSTS      0x001CU
#define NVME_REG_AQA       0x0024U
#define NVME_REG_ASQ       0x0028U
#define NVME_REG_ACQ       0x0030U
#define NVME_REG_SQ0TDBL   0x1000U

#define NVME_CC_EN         (1U << 0)
#define NVME_CSTS_RDY      (1U << 0)
#define NVME_CSTS_CFS      (1U << 1)

/* Admin opcodes */
#define NVME_ADM_CREATE_IOSQ 0x01U
#define NVME_ADM_CREATE_IOCQ 0x05U
#define NVME_ADM_IDENTIFY    0x06U

/* I/O opcodes */
#define NVME_IO_FLUSH      0x00U
#define NVME_IO_WRITE      0x01U
#define NVME_IO_READ       0x02U

#define NVME_Q_DEPTH       64U
#define NVME_BOUNCE_BYTES  16384U /* 32 x 512B sectors */

typedef struct __attribute__((packed)) _NVME_SQE {
    uint8_t  Opcode;
    uint8_t  Flags;
    uint16_t Cid;
    uint32_t Nsid;
    uint64_t Reserved;
    uint64_t Mptr;
    uint64_t Prp1;
    uint64_t Prp2;
    uint32_t Cdw10;
    uint32_t Cdw11;
    uint32_t Cdw12;
    uint32_t Cdw13;
    uint32_t Cdw14;
    uint32_t Cdw15;
} NVME_SQE;

typedef struct __attribute__((packed)) _NVME_CQE {
    uint32_t Dw0;
    uint32_t Reserved;
    uint16_t SqHead;
    uint16_t SqId;
    uint16_t Cid;
    uint16_t Status; /* bit 0 = Phase Tag, bits 15:1 = Status Code */
} NVME_CQE;

typedef struct _NVME_QUEUE {
    NVME_SQE *SqVa;
    uint64_t  SqPhys;
    NVME_CQE *CqVa;
    uint64_t  CqPhys;
    uint16_t  Depth;
    uint16_t  SqTail;
    uint16_t  CqHead;
    uint8_t   CqPhase;
    uint16_t  NextCid;
    uint16_t  Qid;
} NVME_QUEUE;

typedef struct _NVME_CTRL_STATE {
    BOOLEAN           Present;
    uint8_t           Bus;
    uint8_t           Dev;
    uint8_t           Func;
    uint32_t          Version;
    uint32_t          DblStride;
    uint16_t          MsixVectors;
    uint32_t          AffinityApicId;
    volatile uint8_t *Regs;
    PDMA_ADAPTER      Dma;
    NVME_QUEUE        AdminQ;
    NVME_QUEUE        IoQ;
    uint8_t          *BounceVa;
    uint64_t          BouncePhys;
    uint64_t         *PrpListVa;
    uint64_t          PrpListPhys;
} NVME_CTRL_STATE;

typedef struct _NVME_DISK_STATE {
    BOOLEAN          Present;
    NVME_CTRL_STATE *Ctrl;
    uint32_t         Nsid;
    uint32_t         SectorSize;
    uint64_t         SectorCount;
    char             Name[16];
    char             Model[41];
    APEX_BLOCK_DEV   BlkDev;
} NVME_DISK_STATE;

static NVME_CTRL_STATE g_NvmeCtrl;
static NVME_DISK_STATE g_NvmeDisks[APEX_NVME_MAX_DISKS];
static uint32_t        g_NvmeDiskCount = 0U;

static void nvme_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0U; i < n; ++i) p[i] = 0U;
}

static void nvme_copy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0U; i < n; ++i) d[i] = s[i];
}

static inline uint32_t nvme_rd32(volatile uint8_t *base, uint32_t off) {
    return *(volatile uint32_t *)(base + off);
}

static inline uint64_t nvme_rd64(volatile uint8_t *base, uint32_t off) {
    uint64_t lo = (uint64_t)nvme_rd32(base, off);
    uint64_t hi = (uint64_t)nvme_rd32(base, off + 4U);
    return lo | (hi << 32);
}

static inline void nvme_wr32(volatile uint8_t *base, uint32_t off, uint32_t val) {
    *(volatile uint32_t *)(base + off) = val;
}

static inline void nvme_wr64(volatile uint8_t *base, uint32_t off, uint64_t val) {
    nvme_wr32(base, off, (uint32_t)(val & 0xFFFFFFFFULL));
    nvme_wr32(base, off + 4U, (uint32_t)(val >> 32));
}

static void nvme_ring_sq(NVME_CTRL_STATE *c, NVME_QUEUE *q) {
    uint32_t off = NVME_REG_SQ0TDBL + (uint32_t)(2U * q->Qid) * c->DblStride;
    nvme_wr32(c->Regs, off, (uint32_t)q->SqTail);
}

static void nvme_ring_cq(NVME_CTRL_STATE *c, NVME_QUEUE *q) {
    uint32_t off = NVME_REG_SQ0TDBL + (uint32_t)(2U * q->Qid + 1U) * c->DblStride;
    nvme_wr32(c->Regs, off, (uint32_t)q->CqHead);
}

static NTSTATUS nvme_submit_and_poll(NVME_CTRL_STATE *c, NVME_QUEUE *q, const NVME_SQE *cmd) {
    if (!c || !q || !cmd) return STATUS_INVALID_PARAMETER;

    uint16_t idx = q->SqTail;
    NVME_SQE sqe = *cmd;
    uint16_t cid = ++q->NextCid;
    sqe.Cid = cid;
    q->SqVa[idx] = sqe;

    q->SqTail = (uint16_t)((idx + 1U) % q->Depth);
    __asm__ __volatile__("mfence" ::: "memory");
    nvme_ring_sq(c, q);

    for (uint32_t spin = 0U; spin < 2000000U; ++spin) {
        volatile NVME_CQE *cqe = &q->CqVa[q->CqHead];
        uint16_t status = cqe->Status;
        uint8_t phase = (uint8_t)(status & 1U);
        if (phase == q->CqPhase) {
            uint16_t sc = (uint16_t)(status >> 1);
            uint16_t got_cid = cqe->Cid;
            q->CqHead = (uint16_t)((q->CqHead + 1U) % q->Depth);
            if (q->CqHead == 0U) q->CqPhase ^= 1U;
            nvme_ring_cq(c, q);
            if (got_cid != cid || sc != 0U) {
                return STATUS_UNSUCCESSFUL;
            }
            return STATUS_SUCCESS;
        }
        __asm__ __volatile__("pause");
    }
    return STATUS_UNSUCCESSFUL;
}

static void nvme_set_prp(NVME_CTRL_STATE *c, NVME_SQE *cmd, uint32_t bytes) {
    cmd->Prp1 = c->BouncePhys;
    if (bytes <= PAGE_SIZE) {
        cmd->Prp2 = 0ULL;
    } else if (bytes <= 2U * PAGE_SIZE) {
        cmd->Prp2 = c->BouncePhys + PAGE_SIZE;
    } else {
        uint32_t pages = (bytes + PAGE_SIZE - 1U) / PAGE_SIZE;
        for (uint32_t i = 1U; i < pages; ++i) {
            c->PrpListVa[i - 1U] = c->BouncePhys + (uint64_t)i * PAGE_SIZE;
        }
        cmd->Prp2 = c->PrpListPhys;
    }
}

static NTSTATUS nvme_read_sectors_internal(NVME_DISK_STATE *d, uint64_t lba, uint32_t count, void *buf) {
    if (!d || !d->Present || !d->Ctrl || !buf) return STATUS_INVALID_PARAMETER;
    if (count == 0U) return STATUS_SUCCESS;
    if (count > d->SectorCount || lba > d->SectorCount - count) return STATUS_INVALID_PARAMETER;

    uint32_t sec_sz = d->SectorSize;
    uint32_t max_secs = NVME_BOUNCE_BYTES / sec_sz;
    uint8_t *dst = (uint8_t *)buf;
    uint32_t done = 0U;

    while (done < count) {
        uint32_t chunk = count - done;
        if (chunk > max_secs) chunk = max_secs;
        uint32_t bytes = chunk * sec_sz;
        uint64_t cur_lba = lba + done;

        NVME_SQE cmd;
        nvme_zero(&cmd, sizeof(cmd));
        cmd.Opcode = NVME_IO_READ;
        cmd.Nsid   = d->Nsid;
        nvme_set_prp(d->Ctrl, &cmd, bytes);
        cmd.Cdw10  = (uint32_t)(cur_lba & 0xFFFFFFFFULL);
        cmd.Cdw11  = (uint32_t)(cur_lba >> 32);
        cmd.Cdw12  = (chunk - 1U);

        NTSTATUS st = nvme_submit_and_poll(d->Ctrl, &d->Ctrl->IoQ, &cmd);
        if (!NT_SUCCESS(st)) return st;
        nvme_copy(dst + (SIZE_T)done * sec_sz, d->Ctrl->BounceVa, bytes);
        done += chunk;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS nvme_write_sectors_internal(NVME_DISK_STATE *d, uint64_t lba, uint32_t count, const void *buf) {
    if (!d || !d->Present || !d->Ctrl || !buf) return STATUS_INVALID_PARAMETER;
    if (count == 0U) return STATUS_SUCCESS;
    if (count > d->SectorCount || lba > d->SectorCount - count) return STATUS_INVALID_PARAMETER;

    uint32_t sec_sz = d->SectorSize;
    uint32_t max_secs = NVME_BOUNCE_BYTES / sec_sz;
    const uint8_t *src = (const uint8_t *)buf;
    uint32_t done = 0U;

    while (done < count) {
        uint32_t chunk = count - done;
        if (chunk > max_secs) chunk = max_secs;
        uint32_t bytes = chunk * sec_sz;
        uint64_t cur_lba = lba + done;

        nvme_copy(d->Ctrl->BounceVa, src + (SIZE_T)done * sec_sz, bytes);

        NVME_SQE cmd;
        nvme_zero(&cmd, sizeof(cmd));
        cmd.Opcode = NVME_IO_WRITE;
        cmd.Nsid   = d->Nsid;
        nvme_set_prp(d->Ctrl, &cmd, bytes);
        cmd.Cdw10  = (uint32_t)(cur_lba & 0xFFFFFFFFULL);
        cmd.Cdw11  = (uint32_t)(cur_lba >> 32);
        cmd.Cdw12  = (chunk - 1U);

        NTSTATUS st = nvme_submit_and_poll(d->Ctrl, &d->Ctrl->IoQ, &cmd);
        if (!NT_SUCCESS(st)) return st;
        done += chunk;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS nvme_flush_internal(NVME_DISK_STATE *d) {
    if (!d || !d->Present || !d->Ctrl) return STATUS_INVALID_PARAMETER;
    NVME_SQE cmd;
    nvme_zero(&cmd, sizeof(cmd));
    cmd.Opcode = NVME_IO_FLUSH;
    cmd.Nsid   = d->Nsid;
    return nvme_submit_and_poll(d->Ctrl, &d->Ctrl->IoQ, &cmd);
}

static NTSTATUS nvme_blk_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    if (!dev || !dev->Context) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = nvme_read_sectors_internal((NVME_DISK_STATE *)dev->Context, lba, count, buf);
    if (NT_SUCCESS(st)) dev->ReadOps += count;
    return st;
}

static NTSTATUS nvme_blk_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    if (!dev || !dev->Context) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = nvme_write_sectors_internal((NVME_DISK_STATE *)dev->Context, lba, count, buf);
    if (NT_SUCCESS(st)) dev->WriteOps += count;
    return st;
}

static NTSTATUS nvme_blk_flush(APEX_BLOCK_DEV *dev) {
    if (!dev || !dev->Context) return STATUS_INVALID_PARAMETER;
    dev->FlushOps++;
    return nvme_flush_internal((NVME_DISK_STATE *)dev->Context);
}

static uint64_t rd_le64(const uint8_t *p) {
    return (uint64_t)p[0]
         | ((uint64_t)p[1] << 8)
         | ((uint64_t)p[2] << 16)
         | ((uint64_t)p[3] << 24)
         | ((uint64_t)p[4] << 32)
         | ((uint64_t)p[5] << 40)
         | ((uint64_t)p[6] << 48)
         | ((uint64_t)p[7] << 56);
}

NTSTATUS NvmeDriverEntry(void) {
    nvme_zero(&g_NvmeCtrl, sizeof(g_NvmeCtrl));
    nvme_zero(g_NvmeDisks, sizeof(g_NvmeDisks));
    g_NvmeDiskCount = 0U;

    if (PciGetDeviceCount() == 0U) {
        (void)PciEnumerateBus();
    }

    const PCI_DEVICE_INFO *nvme = NULL;
    ULONG cnt = PciGetDeviceCount();
    for (ULONG i = 0U; i < cnt; ++i) {
        const PCI_DEVICE_INFO *p = PciGetDevice(i);
        if (p && p->ClassCode == 0x01U && p->Subclass == 0x08U && p->ProgIf == 0x02U) {
            nvme = p;
            break;
        }
    }
    if (!nvme) return STATUS_OBJECT_NAME_NOT_FOUND;

    uint32_t bar0_lo = PcieReadConfig32(nvme->Bus, nvme->Device, nvme->Function, 0x10U);
    if ((bar0_lo & 0x01U) != 0U) return STATUS_DEVICE_BUSY;
    uint64_t bar0_phys = (uint64_t)(bar0_lo & ~0x0FU);
    if ((bar0_lo & 0x06U) == 0x04U) {
        uint32_t bar0_hi = PcieReadConfig32(nvme->Bus, nvme->Device, nvme->Function, 0x14U);
        bar0_phys |= ((uint64_t)bar0_hi << 32);
    }
    if (bar0_phys == 0ULL) return STATUS_DEVICE_BUSY;

    PciEnableBusMaster(nvme);

    DMA_DESCRIPTION ddesc;
    nvme_zero(&ddesc, sizeof(ddesc));
    ddesc.Master             = TRUE;
    ddesc.Dma64BitAddresses  = TRUE;
    ddesc.MaxPhysicalAddress = 0xFFFFFFFFULL;
    ddesc.MaxMapRegisters    = 16U;
    g_NvmeCtrl.Dma = IoGetDmaAdapter(&ddesc);
    if (!g_NvmeCtrl.Dma) return STATUS_INSUFFICIENT_RESOURCES;

    g_NvmeCtrl.Regs = (volatile uint8_t *)MmMapIoSpace(bar0_phys, 0x4000U, MmNonCached);
    if (!g_NvmeCtrl.Regs) return STATUS_INSUFFICIENT_RESOURCES;

    g_NvmeCtrl.Bus     = nvme->Bus;
    g_NvmeCtrl.Dev     = nvme->Device;
    g_NvmeCtrl.Func    = nvme->Function;
    g_NvmeCtrl.Version = nvme_rd32(g_NvmeCtrl.Regs, NVME_REG_VS);

    uint64_t cap = nvme_rd64(g_NvmeCtrl.Regs, NVME_REG_CAP);
    uint32_t dstrd = (uint32_t)((cap >> 32) & 0x0FU);
    g_NvmeCtrl.DblStride = 4U << dstrd;

    /* Mask all legacy/INTx interrupts (polling mode) */
    nvme_wr32(g_NvmeCtrl.Regs, NVME_REG_INTMS, 0xFFFFFFFFU);

    /* Configure MSI-X vector 0 affinity to initiating CPU core (kept masked while polling) */
    g_NvmeCtrl.AffinityApicId = PcieGetCurrentApicId();
    (void)PcieConfigureMsixAffinity(nvme, 0U, 0x50U, g_NvmeCtrl.AffinityApicId,
                                    FALSE, &g_NvmeCtrl.MsixVectors);

    /* Disable controller and wait for RDY=0 */
    uint32_t cc = nvme_rd32(g_NvmeCtrl.Regs, NVME_REG_CC);
    if ((cc & NVME_CC_EN) != 0U) {
        nvme_wr32(g_NvmeCtrl.Regs, NVME_REG_CC, cc & ~NVME_CC_EN);
        for (uint32_t i = 0U; i < 1000000U; ++i) {
            if ((nvme_rd32(g_NvmeCtrl.Regs, NVME_REG_CSTS) & NVME_CSTS_RDY) == 0U) break;
            __asm__ __volatile__("pause");
        }
    }

    /* Allocate Admin & I/O Queues + Bounce Buffer + PRP List */
    NVME_QUEUE *aq = &g_NvmeCtrl.AdminQ;
    NVME_QUEUE *iq = &g_NvmeCtrl.IoQ;
    aq->Depth = NVME_Q_DEPTH; aq->CqPhase = 1U; aq->Qid = 0U;
    iq->Depth = NVME_Q_DEPTH; iq->CqPhase = 1U; iq->Qid = 1U;

    aq->SqVa = (NVME_SQE *)HalAllocateCommonBuffer(g_NvmeCtrl.Dma, PAGE_SIZE, &aq->SqPhys);
    aq->CqVa = (NVME_CQE *)HalAllocateCommonBuffer(g_NvmeCtrl.Dma, PAGE_SIZE, &aq->CqPhys);
    iq->SqVa = (NVME_SQE *)HalAllocateCommonBuffer(g_NvmeCtrl.Dma, PAGE_SIZE, &iq->SqPhys);
    iq->CqVa = (NVME_CQE *)HalAllocateCommonBuffer(g_NvmeCtrl.Dma, PAGE_SIZE, &iq->CqPhys);
    g_NvmeCtrl.BounceVa  = (uint8_t *)HalAllocateCommonBuffer(g_NvmeCtrl.Dma, NVME_BOUNCE_BYTES, &g_NvmeCtrl.BouncePhys);
    g_NvmeCtrl.PrpListVa = (uint64_t *)HalAllocateCommonBuffer(g_NvmeCtrl.Dma, PAGE_SIZE, &g_NvmeCtrl.PrpListPhys);
    if (!aq->SqVa || !aq->CqVa || !iq->SqVa || !iq->CqVa ||
        !g_NvmeCtrl.BounceVa || !g_NvmeCtrl.PrpListVa) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    nvme_zero(aq->SqVa, PAGE_SIZE);
    nvme_zero(aq->CqVa, PAGE_SIZE);
    nvme_zero(iq->SqVa, PAGE_SIZE);
    nvme_zero(iq->CqVa, PAGE_SIZE);
    nvme_zero(g_NvmeCtrl.BounceVa, NVME_BOUNCE_BYTES);
    nvme_zero(g_NvmeCtrl.PrpListVa, PAGE_SIZE);

    uint32_t aqa = ((uint32_t)(aq->Depth - 1U) << 16) | (uint32_t)(aq->Depth - 1U);
    nvme_wr32(g_NvmeCtrl.Regs, NVME_REG_AQA, aqa);
    nvme_wr64(g_NvmeCtrl.Regs, NVME_REG_ASQ, aq->SqPhys);
    nvme_wr64(g_NvmeCtrl.Regs, NVME_REG_ACQ, aq->CqPhys);

    /* Enable controller: IOCQES=4 (16B), IOSQES=6 (64B), MPS=0 (4KiB), EN=1 */
    nvme_wr32(g_NvmeCtrl.Regs, NVME_REG_CC, (4U << 20) | (6U << 16) | NVME_CC_EN);
    BOOLEAN ready = FALSE;
    for (uint32_t i = 0U; i < 2000000U; ++i) {
        uint32_t csts = nvme_rd32(g_NvmeCtrl.Regs, NVME_REG_CSTS);
        if ((csts & NVME_CSTS_CFS) != 0U) return STATUS_UNSUCCESSFUL;
        if ((csts & NVME_CSTS_RDY) != 0U) { ready = TRUE; break; }
        __asm__ __volatile__("pause");
    }
    if (!ready) return STATUS_UNSUCCESSFUL;

    g_NvmeCtrl.Present = TRUE;

    HalDisplayString("[NVME] Controller pci=");
    HalPrintDec(nvme->Bus); HalPutChar(':');
    HalPrintDec(nvme->Device); HalPutChar('.');
    HalPrintDec(nvme->Function);
    HalDisplayString(" BAR0=");
    HalPrintHex((ULONG)bar0_phys);
    HalDisplayString(" VS=");
    HalPrintHex(g_NvmeCtrl.Version);
    HalDisplayString(" msix=");
    HalPrintDec(g_NvmeCtrl.MsixVectors);
    HalDisplayString(" apic=");
    HalPrintDec(g_NvmeCtrl.AffinityApicId);
    HalDisplayString("\n");

    /* IDENTIFY Controller (CNS=1) */
    char model[41];
    nvme_zero(model, sizeof(model));
    {
        NVME_SQE idc;
        nvme_zero(&idc, sizeof(idc));
        idc.Opcode = NVME_ADM_IDENTIFY;
        idc.Prp1   = g_NvmeCtrl.BouncePhys;
        idc.Cdw10  = 1U;
        if (NT_SUCCESS(nvme_submit_and_poll(&g_NvmeCtrl, aq, &idc))) {
            nvme_copy(model, g_NvmeCtrl.BounceVa + 24U, 40U);
            model[40] = '\0';
            for (int i = 39; i >= 0; --i) {
                if (model[i] == ' ' || model[i] == '\0') model[i] = '\0';
                else break;
            }
        }
    }
    if (model[0] == '\0') {
        const char *fb = "NVMe Namespace";
        for (uint32_t i = 0U; fb[i]; ++i) model[i] = fb[i];
    }

    /* Create I/O Completion Queue QID=1 (polling, PC=1, IEN=0) */
    {
        NVME_SQE cmd;
        nvme_zero(&cmd, sizeof(cmd));
        cmd.Opcode = NVME_ADM_CREATE_IOCQ;
        cmd.Prp1   = iq->CqPhys;
        cmd.Cdw10  = ((uint32_t)(iq->Depth - 1U) << 16) | iq->Qid;
        cmd.Cdw11  = 0x01U; /* PC=1 */
        if (!NT_SUCCESS(nvme_submit_and_poll(&g_NvmeCtrl, aq, &cmd))) {
            return STATUS_UNSUCCESSFUL;
        }
    }

    /* Create I/O Submission Queue QID=1 (PC=1, CQID=1) */
    {
        NVME_SQE cmd;
        nvme_zero(&cmd, sizeof(cmd));
        cmd.Opcode = NVME_ADM_CREATE_IOSQ;
        cmd.Prp1   = iq->SqPhys;
        cmd.Cdw10  = ((uint32_t)(iq->Depth - 1U) << 16) | iq->Qid;
        cmd.Cdw11  = ((uint32_t)iq->Qid << 16) | 0x01U; /* CQID=1, PC=1 */
        if (!NT_SUCCESS(nvme_submit_and_poll(&g_NvmeCtrl, aq, &cmd))) {
            return STATUS_UNSUCCESSFUL;
        }
    }

    /* IDENTIFY Namespace 1 (CNS=0) */
    {
        NVME_SQE idn;
        nvme_zero(&idn, sizeof(idn));
        idn.Opcode = NVME_ADM_IDENTIFY;
        idn.Nsid   = 1U;
        idn.Prp1   = g_NvmeCtrl.BouncePhys;
        idn.Cdw10  = 0U;
        if (!NT_SUCCESS(nvme_submit_and_poll(&g_NvmeCtrl, aq, &idn))) {
            return STATUS_UNSUCCESSFUL;
        }
        uint64_t nsze = rd_le64(g_NvmeCtrl.BounceVa + 0U);
        uint8_t flbas = g_NvmeCtrl.BounceVa[26] & 0x0FU;
        uint8_t lbads = g_NvmeCtrl.BounceVa[128U + flbas * 4U + 2U];
        uint32_t sec_sz = (lbads >= 9U && lbads <= 12U) ? (1U << lbads) : 512U;
        if (nsze == 0ULL) return STATUS_OBJECT_NAME_NOT_FOUND;

        NVME_DISK_STATE *d = &g_NvmeDisks[0];
        nvme_zero(d, sizeof(*d));
        d->Present     = TRUE;
        d->Ctrl        = &g_NvmeCtrl;
        d->Nsid        = 1U;
        d->SectorSize  = sec_sz;
        d->SectorCount = nsze;
        d->Name[0] = 'n'; d->Name[1] = 'v'; d->Name[2] = 'm'; d->Name[3] = 'e';
        d->Name[4] = '0'; d->Name[5] = '\0';
        nvme_copy(d->Model, model, sizeof(d->Model));

        d->BlkDev.SectorCount     = nsze;
        d->BlkDev.SectorSize      = sec_sz;
        d->BlkDev.ReadOnly        = FALSE;
        d->BlkDev.Context         = d;
        d->BlkDev.ReadSectors     = nvme_blk_read;
        d->BlkDev.WriteSectors    = nvme_blk_write;
        d->BlkDev.Flush           = nvme_blk_flush;

        (void)ApexBlkRegisterDisk(d->Name, d->Model, APEX_BLK_BUS_NVME, FALSE, &d->BlkDev, NULL);
        g_NvmeDiskCount = 1U;

        HalDisplayString("[NVME] dev=nvme0 nsid=1 sec_sz=");
        HalPrintDec(sec_sz);
        HalDisplayString(" sectors=");
        HalPrintDec((ULONG)nsze);
        HalDisplayString(" (");
        HalPrintDec((ULONG)((nsze * sec_sz) / (1024ULL * 1024ULL)));
        HalDisplayString(" MiB) model=");
        HalDisplayString(d->Model);
        HalDisplayString("\n");
    }

    return STATUS_SUCCESS;
}

BOOLEAN NvmeIsControllerPresent(void) { return g_NvmeCtrl.Present; }
uint32_t NvmeGetDiskCount(void) { return g_NvmeDiskCount; }

NTSTATUS NvmeGetDiskSummary(uint32_t index, APEX_NVME_DISK_SUMMARY *out_sum) {
    if (!out_sum || index >= g_NvmeDiskCount) return STATUS_INVALID_PARAMETER;
    const NVME_DISK_STATE *d = &g_NvmeDisks[index];
    nvme_zero(out_sum, sizeof(*out_sum));
    out_sum->Nsid        = d->Nsid;
    out_sum->SectorSize  = d->SectorSize;
    out_sum->SectorCount = d->SectorCount;
    nvme_copy(out_sum->Name, d->Name, sizeof(out_sum->Name));
    nvme_copy(out_sum->Model, d->Model, sizeof(out_sum->Model));
    return STATUS_SUCCESS;
}

void NvmeDumpInfo(void) {
    if (!g_NvmeCtrl.Present) {
        HalDisplayString("NVME: no controller detected.\n");
        return;
    }
    HalDisplayString("NVME Controller pci=");
    HalPrintDec(g_NvmeCtrl.Bus); HalPutChar(':');
    HalPrintDec(g_NvmeCtrl.Dev); HalPutChar('.');
    HalPrintDec(g_NvmeCtrl.Func);
    HalDisplayString(" msix=");
    HalPrintDec(g_NvmeCtrl.MsixVectors);
    HalDisplayString(" apic=");
    HalPrintDec(g_NvmeCtrl.AffinityApicId);
    HalDisplayString(" disks=");
    HalPrintDec(g_NvmeDiskCount);
    HalDisplayString("\n");
    for (uint32_t i = 0U; i < g_NvmeDiskCount; ++i) {
        const NVME_DISK_STATE *d = &g_NvmeDisks[i];
        HalDisplayString("  ");
        HalDisplayString(d->Name);
        HalDisplayString(" nsid=");
        HalPrintDec(d->Nsid);
        HalDisplayString(" sectors=");
        HalPrintDec((ULONG)d->SectorCount);
        HalDisplayString(" model=");
        HalDisplayString(d->Model);
        HalDisplayString("\n");
    }
}

#else /* APEX_HOST_BUILD */
NTSTATUS NvmeDriverEntry(void) { return STATUS_OBJECT_NAME_NOT_FOUND; }
BOOLEAN  NvmeIsControllerPresent(void) { return FALSE; }
uint32_t NvmeGetDiskCount(void) { return 0U; }
NTSTATUS NvmeGetDiskSummary(uint32_t index, APEX_NVME_DISK_SUMMARY *out_sum) {
    UNUSED(index); UNUSED(out_sum);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
void NvmeDumpInfo(void) {}
#endif
