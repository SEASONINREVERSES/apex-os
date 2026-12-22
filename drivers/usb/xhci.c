/* ============================================================================
 * Apex OS Milestone 54 — USB xHCI 1.1 Host Controller + HID + Mass Storage BOT
 * ============================================================================ */

#include "apex_types.h"
#include "apex_usb.h"
#ifdef __x86_64__
#include "apex_blk.h"
#endif
#ifndef STATUS_INSUFFICIENT_RESOURCES
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#endif
#ifndef STATUS_DEVICE_NOT_READY
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3L)
#endif
#ifndef STATUS_IO_DEVICE_ERROR
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185L)
#endif

#ifndef APEX_HOST_BUILD
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_drv.h"
#include "apex_win32k.h"
#include "arch/amd64/apex_arch64.h"
#endif

/* ============================================================================
 * 1. Host-Testable USB HID Boot Protocol & BOT/SCSI Helpers
 * ============================================================================ */
static void usb_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0U; i < n; ++i) p[i] = 0U;
}

static void usb_copy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0U; i < n; ++i) d[i] = s[i];
}

static void usb_wr_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint32_t usb_rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void usb_wr_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFU);
    p[1] = (uint8_t)((v >> 16) & 0xFFU);
    p[2] = (uint8_t)((v >> 8) & 0xFFU);
    p[3] = (uint8_t)(v & 0xFFU);
}

void UsbHidDecodeKbdReport(const uint8_t report[8], uint8_t *out_mods, uint8_t *out_vk, char *out_ascii) {
    if (out_mods)  *out_mods  = 0U;
    if (out_vk)    *out_vk    = 0U;
    if (out_ascii) *out_ascii = 0;
    if (!report) return;

    uint8_t raw_m = report[0];
    uint8_t mods = 0U;
    BOOLEAN shift = ((raw_m & 0x22U) != 0U);
    if (shift) mods |= 0x01U;
    if ((raw_m & 0x11U) != 0U) mods |= 0x02U;
    if ((raw_m & 0x44U) != 0U) mods |= 0x04U;
    if ((raw_m & 0x88U) != 0U) mods |= 0x08U;
    if (out_mods) *out_mods = mods;

    uint8_t usage = report[2];
    if (usage == 0U) return;

    uint8_t vk = 0U;
    char ch = 0;
    if (usage >= 0x04U && usage <= 0x1DU) { /* A-Z */
        uint8_t idx = (uint8_t)(usage - 0x04U);
        vk = (uint8_t)('A' + idx);
        ch = (char)((shift ? 'A' : 'a') + idx);
    } else if (usage >= 0x1EU && usage <= 0x27U) { /* 1-9, 0 */
        static const char k_num[10]   = { '1','2','3','4','5','6','7','8','9','0' };
        static const char k_snum[10]  = { '!','@','#','$','%','^','&','*','(',')' };
        uint8_t idx = (uint8_t)(usage - 0x1EU);
        vk = (uint8_t)k_num[idx];
        ch = shift ? k_snum[idx] : k_num[idx];
    } else if (usage == 0x28U) { vk = 0x0DU; ch = '\n'; }
    else if (usage == 0x29U)   { vk = 0x1BU; ch = 27; }
    else if (usage == 0x2AU)   { vk = 0x08U; ch = '\b'; }
    else if (usage == 0x2BU)   { vk = 0x09U; ch = '\t'; }
    else if (usage == 0x2CU)   { vk = 0x20U; ch = ' '; }
    else if (usage == 0x2DU)   { vk = 0xBDU; ch = shift ? '_' : '-'; }
    else if (usage == 0x2EU)   { vk = 0xBBU; ch = shift ? '+' : '='; }
    else if (usage == 0x37U)   { vk = 0xBEU; ch = shift ? '>' : '.'; }
    else if (usage == 0x38U)   { vk = 0xBFU; ch = shift ? '?' : '/'; }

    if (out_vk)    *out_vk    = vk;
    if (out_ascii) *out_ascii = ch;
}

void UsbHidDecodeMouseReport(const uint8_t report[4], int8_t *out_dx, int8_t *out_dy, uint8_t *out_buttons) {
    if (out_dx)      *out_dx      = 0;
    if (out_dy)      *out_dy      = 0;
    if (out_buttons) *out_buttons = 0U;
    if (!report) return;
    if (out_buttons) *out_buttons = (uint8_t)(report[0] & 0x07U);
    if (out_dx)      *out_dx      = (int8_t)report[1];
    if (out_dy)      *out_dy      = (int8_t)report[2];
}

void UsbBotBuildCbw(uint8_t cbw[31], uint32_t tag, uint32_t xfer_len, BOOLEAN dir_in,
                    const uint8_t *cdb, uint8_t cdb_len) {
    if (!cbw) return;
    usb_zero(cbw, 31U);
    usb_wr_le32(cbw + 0, 0x43425355U); /* 'USBC' */
    usb_wr_le32(cbw + 4, tag);
    usb_wr_le32(cbw + 8, xfer_len);
    cbw[12] = dir_in ? 0x80U : 0x00U;
    cbw[13] = 0U; /* LUN 0 */
    if (cdb_len > 16U) cdb_len = 16U;
    cbw[14] = cdb_len;
    if (cdb && cdb_len > 0U) usb_copy(cbw + 15, cdb, cdb_len);
}

BOOLEAN UsbBotValidateCsw(const uint8_t csw[13], uint32_t expected_tag, uint32_t *out_residue) {
    if (!csw) return FALSE;
    if (usb_rd_le32(csw + 0) != 0x53425355U) return FALSE; /* 'USBS' */
    if (usb_rd_le32(csw + 4) != expected_tag) return FALSE;
    if (out_residue) *out_residue = usb_rd_le32(csw + 8);
    return (csw[12] == 0U);
}

void UsbScsiBuildRead10(uint8_t cdb[10], uint32_t lba, uint16_t count) {
    if (!cdb) return;
    usb_zero(cdb, 10U);
    cdb[0] = 0x28U; /* READ(10) */
    usb_wr_be32(cdb + 2, lba);
    cdb[7] = (uint8_t)((count >> 8) & 0xFFU);
    cdb[8] = (uint8_t)(count & 0xFFU);
}

void UsbScsiBuildWrite10(uint8_t cdb[10], uint32_t lba, uint16_t count) {
    if (!cdb) return;
    usb_zero(cdb, 10U);
    cdb[0] = 0x2AU; /* WRITE(10) */
    usb_wr_be32(cdb + 2, lba);
    cdb[7] = (uint8_t)((count >> 8) & 0xFFU);
    cdb[8] = (uint8_t)(count & 0xFFU);
}

#ifndef APEX_HOST_BUILD

/* ============================================================================
 * 2. xHCI 1.1 Hardware Structures & Ring State
 * ============================================================================ */
typedef struct __attribute__((packed)) _XHCI_TRB {
    uint64_t Param;
    uint32_t Status;
    uint32_t Control;
} XHCI_TRB;

typedef struct __attribute__((packed)) _XHCI_ERST_ENTRY {
    uint64_t RingBase;
    uint32_t RingSize;
    uint32_t Reserved;
} XHCI_ERST_ENTRY;

#define XHCI_RING_TRBS          256U
#define XHCI_TRB_CYCLE          (1U << 0)
#define XHCI_TRB_TC             (1U << 1)
#define XHCI_TRB_ISP            (1U << 2)
#define XHCI_TRB_IOC            (1U << 5)
#define XHCI_TRB_IDT            (1U << 6)
#define XHCI_TRB_DIR_IN         (1U << 16)
#define XHCI_TRB_TYPE(t)        (((uint32_t)(t) & 0x3FU) << 10)
#define XHCI_TRB_GET_TYPE(c)    (((c) >> 10) & 0x3FU)

#define XHCI_TRB_NORMAL         1U
#define XHCI_TRB_SETUP_STAGE    2U
#define XHCI_TRB_DATA_STAGE     3U
#define XHCI_TRB_STATUS_STAGE   4U
#define XHCI_TRB_LINK           6U
#define XHCI_TRB_ENABLE_SLOT    9U
#define XHCI_TRB_ADDR_DEV       11U
#define XHCI_TRB_CFG_EP         12U
#define XHCI_TRB_EVAL_CTX       13U
#define XHCI_TRB_EVT_TRANSFER   32U
#define XHCI_TRB_EVT_CMD_COMP   33U

typedef struct _XHCI_RING {
    XHCI_TRB *Va;
    uint64_t  Phys;
    uint32_t  EnqIdx;
    uint8_t   Cycle;
} XHCI_RING;

typedef struct _XHCI_DEV_STATE {
    BOOLEAN    Active;
    uint8_t    SlotId;
    uint8_t    PortId;
    uint8_t    Speed;
    uint8_t    EpInDci;
    uint8_t    EpOutDci;
    uint8_t    PrevKbdKey;
    void      *DevCtxVa;
    uint64_t   DevCtxPhys;
    void      *InCtxVa;
    uint64_t   InCtxPhys;
    XHCI_RING  Ep0Ring;
    XHCI_RING  EpInRing;
    XHCI_RING  EpOutRing;
    uint8_t   *HidBufVa;
    uint64_t   HidBufPhys;
    BOOLEAN    HidArmed;
} XHCI_DEV_STATE;

static APEX_USB_INFO  g_UsbInfo;
static XHCI_DEV_STATE g_UsbDevs[APEX_USB_MAX_DEVICES];
static APEX_BLOCK_DEV g_UsbBlockDevs[APEX_USB_MAX_DRIVES];
static uint32_t       g_UsbDriveToDevIdx[APEX_USB_MAX_DRIVES];
static uint64_t       g_UsbDrivePartLba[APEX_USB_MAX_DRIVES];

static PDMA_ADAPTER       g_XhciDma = NULL;
static volatile uint8_t  *g_XhciCap = NULL;
static volatile uint8_t  *g_XhciOp  = NULL;
static volatile uint8_t  *g_XhciRt  = NULL;
static volatile uint32_t *g_XhciDb  = NULL;
static uint32_t           g_XhciCtxSize = 32U;

static uint64_t  *g_DcbaaVa   = NULL;
static uint64_t   g_DcbaaPhys = 0ULL;
static XHCI_RING  g_CmdRing;
static XHCI_TRB  *g_EvtRingVa   = NULL;
static uint64_t   g_EvtRingPhys = 0ULL;
static uint32_t   g_EvtDeqIdx   = 0U;
static uint8_t    g_EvtCycle    = 1U;
static uint8_t   *g_ScratchBufVa   = NULL;
static uint64_t   g_ScratchBufPhys = 0ULL;
static uint32_t   g_BotTag         = 1U;

static inline uint32_t xhci_rd32(volatile uint8_t *base, uint32_t off) {
    return *(volatile uint32_t *)(base + off);
}
static inline void xhci_wr32(volatile uint8_t *base, uint32_t off, uint32_t v) {
    *(volatile uint32_t *)(base + off) = v;
}
static inline void xhci_wr64(volatile uint8_t *base, uint32_t off, uint64_t v) {
    *(volatile uint32_t *)(base + off)     = (uint32_t)(v & 0xFFFFFFFFULL);
    *(volatile uint32_t *)(base + off + 4) = (uint32_t)(v >> 32);
}

static void xhci_delay_ms(uint32_t ms) {
    uint64_t t0 = KeGetPcr64()->TickCount;
    uint64_t ticks = ((uint64_t)ms + 4ULL) / 5ULL;
    if (ticks == 0ULL) ticks = 1ULL;
    while (KeGetPcr64()->TickCount < t0 + ticks) {
        __asm__ __volatile__ ("pause");
    }
}

static void *xhci_alloc_dma(SIZE_T len, uint64_t *out_phys) {
    void *va = HalAllocateCommonBuffer(g_XhciDma, len, out_phys);
    if (va) usb_zero(va, len);
    return va;
}

static BOOLEAN xhci_ring_init(XHCI_RING *r) {
    r->Va = (XHCI_TRB *)xhci_alloc_dma(PAGE_SIZE, &r->Phys);
    if (!r->Va) return FALSE;
    r->EnqIdx = 0U;
    r->Cycle  = 1U;
    return TRUE;
}

static void xhci_ring_enq(XHCI_RING *r, uint64_t param, uint32_t status, uint32_t ctrl) {
    if (r->EnqIdx >= XHCI_RING_TRBS - 1U) {
        XHCI_TRB *link = &r->Va[XHCI_RING_TRBS - 1U];
        link->Param   = r->Phys;
        link->Status  = 0U;
        link->Control = XHCI_TRB_TYPE(XHCI_TRB_LINK) | XHCI_TRB_TC | r->Cycle;
        __asm__ __volatile__ ("" ::: "memory");
        r->EnqIdx = 0U;
        r->Cycle ^= 1U;
    }
    XHCI_TRB *t = &r->Va[r->EnqIdx++];
    t->Param   = param;
    t->Status  = status;
    __asm__ __volatile__ ("" ::: "memory");
    t->Control = (ctrl & ~1U) | r->Cycle;
    __asm__ __volatile__ ("" ::: "memory");
}

static BOOLEAN xhci_poll_event(XHCI_TRB *out_evt) {
    XHCI_TRB *e = &g_EvtRingVa[g_EvtDeqIdx];
    __asm__ __volatile__ ("" ::: "memory");
    if ((e->Control & 1U) != g_EvtCycle) return FALSE;
    *out_evt = *e;
    g_EvtDeqIdx++;
    if (g_EvtDeqIdx >= XHCI_RING_TRBS) {
        g_EvtDeqIdx = 0U;
        g_EvtCycle ^= 1U;
    }
    uint64_t erdp = g_EvtRingPhys + (uint64_t)g_EvtDeqIdx * sizeof(XHCI_TRB);
    xhci_wr64(g_XhciRt, 0x20U + 0x18U, erdp | (1ULL << 3)); /* Clear EHB */
    return TRUE;
}

static BOOLEAN xhci_wait_event(uint32_t want_type, uint8_t want_slot, XHCI_TRB *out_evt, uint32_t timeout_ms) {
    uint64_t t0 = KeGetPcr64()->TickCount;
    uint64_t deadline = t0 + (((uint64_t)timeout_ms + 4ULL) / 5ULL) + 2ULL;
    while (KeGetPcr64()->TickCount < deadline) {
        XHCI_TRB evt;
        while (xhci_poll_event(&evt)) {
            uint32_t et = XHCI_TRB_GET_TYPE(evt.Control);
            uint8_t  sl = (uint8_t)((evt.Control >> 24) & 0xFFU);
            if (et == want_type && (want_slot == 0U || sl == want_slot)) {
                *out_evt = evt;
                return TRUE;
            }
        }
        __asm__ __volatile__ ("pause");
    }
    return FALSE;
}

static BOOLEAN xhci_submit_cmd(uint64_t param, uint32_t status, uint32_t ctrl, XHCI_TRB *out_evt) {
    xhci_ring_enq(&g_CmdRing, param, status, ctrl);
    g_XhciDb[0] = 0U;
    if (!xhci_wait_event(XHCI_TRB_EVT_CMD_COMP, 0U, out_evt, 1000U)) return FALSE;
    uint8_t cc = (uint8_t)((out_evt->Status >> 24) & 0xFFU);
    return (cc == 1U); /* Success */
}

static BOOLEAN xhci_control_xfer(XHCI_DEV_STATE *d, uint8_t bmReq, uint8_t bReq,
                                 uint16_t wVal, uint16_t wIdx, uint16_t wLen,
                                 void *data_buf, BOOLEAN dir_in) {
    uint64_t setup = (uint64_t)bmReq | ((uint64_t)bReq << 8) |
                     ((uint64_t)wVal << 16) | ((uint64_t)wIdx << 32) | ((uint64_t)wLen << 48);
    uint32_t trt = (wLen == 0U) ? 0U : (dir_in ? 3U : 2U);
    xhci_ring_enq(&d->Ep0Ring, setup, 8U,
                  XHCI_TRB_TYPE(XHCI_TRB_SETUP_STAGE) | XHCI_TRB_IDT | (trt << 16));

    if (wLen > 0U && data_buf) {
        if (!dir_in) usb_copy(g_ScratchBufVa, data_buf, wLen);
        xhci_ring_enq(&d->Ep0Ring, g_ScratchBufPhys, (uint32_t)wLen,
                      XHCI_TRB_TYPE(XHCI_TRB_DATA_STAGE) | (dir_in ? XHCI_TRB_DIR_IN : 0U));
    }

    uint32_t status_dir = (wLen > 0U && dir_in) ? 0U : XHCI_TRB_DIR_IN;
    xhci_ring_enq(&d->Ep0Ring, 0ULL, 0U,
                  XHCI_TRB_TYPE(XHCI_TRB_STATUS_STAGE) | status_dir | XHCI_TRB_IOC);

    g_XhciDb[d->SlotId] = 1U; /* EP0 DCI = 1 */
    XHCI_TRB evt;
    if (!xhci_wait_event(XHCI_TRB_EVT_TRANSFER, d->SlotId, &evt, 1000U)) return FALSE;
    uint8_t cc = (uint8_t)((evt.Status >> 24) & 0xFFU);
    if (cc != 1U && cc != 13U) return FALSE; /* 1=Success, 13=Short Packet */
    if (wLen > 0U && dir_in && data_buf) {
        usb_copy(data_buf, g_ScratchBufVa, wLen);
    }
    return TRUE;
}

static BOOLEAN xhci_bulk_xfer(XHCI_DEV_STATE *d, BOOLEAN is_in, void *buf, uint32_t len, uint32_t timeout_ms) {
    if (len > PAGE_SIZE) return FALSE;
    XHCI_RING *ring = is_in ? &d->EpInRing : &d->EpOutRing;
    uint8_t    dci  = is_in ? d->EpInDci   : d->EpOutDci;
    if (!is_in && len > 0U) usb_copy(g_ScratchBufVa, buf, len);

    xhci_ring_enq(ring, g_ScratchBufPhys, len,
                  XHCI_TRB_TYPE(XHCI_TRB_NORMAL) | XHCI_TRB_IOC | (is_in ? XHCI_TRB_ISP : 0U));
    g_XhciDb[d->SlotId] = (uint32_t)dci;

    XHCI_TRB evt;
    if (!xhci_wait_event(XHCI_TRB_EVT_TRANSFER, d->SlotId, &evt, timeout_ms)) return FALSE;
    uint8_t cc = (uint8_t)((evt.Status >> 24) & 0xFFU);
    if (cc != 1U && cc != 13U) return FALSE;
    if (is_in && len > 0U) usb_copy(buf, g_ScratchBufVa, len);
    return TRUE;
}

static BOOLEAN xhci_bot_cmd(XHCI_DEV_STATE *d, const uint8_t *cdb, uint8_t cdb_len,
                            void *data_buf, uint32_t data_len, BOOLEAN dir_in) {
    uint8_t cbw[31];
    uint8_t csw[13];
    uint32_t tag = g_BotTag++;
    UsbBotBuildCbw(cbw, tag, data_len, dir_in, cdb, cdb_len);

    if (!xhci_bulk_xfer(d, FALSE, cbw, 31U, 1500U)) return FALSE;
    if (data_len > 0U && data_buf) {
        uint8_t *p = (uint8_t *)data_buf;
        uint32_t off = 0U;
        while (off < data_len) {
            uint32_t chunk = (data_len - off > PAGE_SIZE) ? PAGE_SIZE : (data_len - off);
            if (!xhci_bulk_xfer(d, dir_in, p + off, chunk, 2000U)) return FALSE;
            off += chunk;
        }
    }
    usb_zero(csw, sizeof(csw));
    if (!xhci_bulk_xfer(d, TRUE, csw, 13U, 1500U)) return FALSE;
    uint32_t residue = 0U;
    return UsbBotValidateCsw(csw, tag, &residue);
}

static uint32_t *xhci_in_ctx_ptr(XHCI_DEV_STATE *d, uint32_t ctx_index) {
    /* Input Context has Input Control Context at 0, Slot at 1, EP0 at 2, EP1 OUT at 3, EP1 IN at 4... */
    return (uint32_t *)((uint8_t *)d->InCtxVa + (SIZE_T)ctx_index * g_XhciCtxSize);
}

static BOOLEAN xhci_configure_ep(XHCI_DEV_STATE *d, uint8_t ep_addr, uint8_t ep_type,
                                 uint16_t mps, uint8_t interval, XHCI_RING *ring, uint8_t *out_dci) {
    uint8_t ep_num = (uint8_t)(ep_addr & 0x0FU);
    BOOLEAN is_in  = ((ep_addr & 0x80U) != 0U);
    uint8_t dci    = (uint8_t)(ep_num * 2U + (is_in ? 1U : 0U));
    if (dci < 2U || dci > 31U) return FALSE;
    if (!xhci_ring_init(ring)) return FALSE;

    usb_zero(d->InCtxVa, PAGE_SIZE);
    uint32_t *icc  = xhci_in_ctx_ptr(d, 0U);
    uint32_t *slot = xhci_in_ctx_ptr(d, 1U);
    uint32_t *ep   = xhci_in_ctx_ptr(d, (uint32_t)dci + 1U);

    icc[1] = (1U << 0) | (1U << dci); /* Add Slot + EP */
    /* Copy existing Slot Context from DevCtx and bump Context Entries */
    usb_copy(slot, d->DevCtxVa, 32U);
    uint32_t cur_entries = (slot[0] >> 27) & 0x1FU;
    if (dci > cur_entries) {
        slot[0] = (slot[0] & ~(0x1FU << 27)) | ((uint32_t)dci << 27);
    }

    uint32_t xhci_ep_type = (ep_type == 3U) ? (is_in ? 7U : 3U) : (is_in ? 6U : 2U); /* 7=IntIN, 6=BulkIN, 2=BulkOUT */
    uint32_t ival = (ep_type == 3U) ? (interval ? (uint32_t)interval : 6U) : 0U;
    if (ival > 10U) ival = 10U;
    ep[0] = (ival << 16);
    ep[1] = (3U << 1) | (xhci_ep_type << 3) | ((uint32_t)mps << 16);
    ep[2] = (uint32_t)((ring->Phys & 0xFFFFFFFFULL) | 1ULL);
    ep[3] = (uint32_t)(ring->Phys >> 32);
    ep[4] = (ep_type == 3U) ? 8U : 512U;

    XHCI_TRB evt;
    if (!xhci_submit_cmd(d->InCtxPhys, 0U,
                         XHCI_TRB_TYPE(XHCI_TRB_CFG_EP) | ((uint32_t)d->SlotId << 24), &evt)) {
        return FALSE;
    }
    *out_dci = dci;
    return TRUE;
}

static NTSTATUS usb_bdev_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    if (!dev || !buf) return STATUS_INVALID_PARAMETER;
    uint32_t drive_idx = (uint32_t)(uintptr_t)dev->Context;
    NTSTATUS st = UsbMscReadSectors(drive_idx, lba + g_UsbDrivePartLba[drive_idx], count, buf);
    if (NT_SUCCESS(st)) dev->ReadOps++;
    return st;
}

static NTSTATUS usb_bdev_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    if (!dev || !buf) return STATUS_INVALID_PARAMETER;
    uint32_t drive_idx = (uint32_t)(uintptr_t)dev->Context;
    NTSTATUS st = UsbMscWriteSectors(drive_idx, lba + g_UsbDrivePartLba[drive_idx], count, buf);
    if (NT_SUCCESS(st)) dev->WriteOps++;
    return st;
}

static NTSTATUS usb_bdev_flush(APEX_BLOCK_DEV *dev) {
    if (dev) dev->FlushOps++;
    return STATUS_SUCCESS;
}

static void xhci_probe_port(uint8_t port_idx) {
    if (g_UsbInfo.DeviceCount >= APEX_USB_MAX_DEVICES) return;
    uint32_t port_off = 0x400U + (uint32_t)port_idx * 0x10U;
    uint32_t portsc = xhci_rd32(g_XhciOp, port_off);
    if ((portsc & 1U) == 0U) return; /* CCS == 0 */

    /* Reset port (preserve PP, clear RW1C status change bits, set PR) */
    uint32_t reset_v = (portsc & 0x0E00C3E0U) | (1U << 4) | (1U << 9);
    xhci_wr32(g_XhciOp, port_off, reset_v);
    for (uint32_t i = 0U; i < 50U; ++i) {
        xhci_delay_ms(5U);
        portsc = xhci_rd32(g_XhciOp, port_off);
        if ((portsc & (1U << 4)) == 0U && (portsc & 2U) != 0U) break;
    }
    if ((portsc & 2U) == 0U) return; /* Not enabled */
    /* Clear PRC/CSC change bits */
    xhci_wr32(g_XhciOp, port_off, (portsc & 0x0E00C3E0U) | 0x00FE0000U);

    uint8_t speed = (uint8_t)((portsc >> 10) & 0x0FU);
    if (speed == 0U) return;

    XHCI_TRB evt;
    if (!xhci_submit_cmd(0ULL, 0U, XHCI_TRB_TYPE(XHCI_TRB_ENABLE_SLOT), &evt)) return;
    uint8_t slot_id = (uint8_t)((evt.Control >> 24) & 0xFFU);
    if (slot_id == 0U || slot_id > g_UsbInfo.MaxSlots) return;

    uint32_t didx = g_UsbInfo.DeviceCount;
    XHCI_DEV_STATE *d = &g_UsbDevs[didx];
    usb_zero(d, sizeof(*d));
    d->SlotId = slot_id;
    d->PortId = (uint8_t)(port_idx + 1U);
    d->Speed  = speed;
    d->DevCtxVa = xhci_alloc_dma(PAGE_SIZE, &d->DevCtxPhys);
    d->InCtxVa  = xhci_alloc_dma(PAGE_SIZE, &d->InCtxPhys);
    if (!d->DevCtxVa || !d->InCtxVa || !xhci_ring_init(&d->Ep0Ring)) return;

    g_DcbaaVa[slot_id] = d->DevCtxPhys;

    /* Address Device */
    uint32_t *icc  = xhci_in_ctx_ptr(d, 0U);
    uint32_t *slot = xhci_in_ctx_ptr(d, 1U);
    uint32_t *ep0  = xhci_in_ctx_ptr(d, 2U);
    icc[1]  = 0x03U; /* Slot + EP0 */
    slot[0] = ((uint32_t)speed << 20) | (1U << 27);
    slot[1] = ((uint32_t)(port_idx + 1U) << 16);
    uint16_t ep0_mps = (speed >= 4U) ? 512U : (speed == 3U) ? 64U : 8U;
    ep0[1]  = (3U << 1) | (4U << 3) | ((uint32_t)ep0_mps << 16);
    ep0[2]  = (uint32_t)((d->Ep0Ring.Phys & 0xFFFFFFFFULL) | 1ULL);
    ep0[3]  = (uint32_t)(d->Ep0Ring.Phys >> 32);
    ep0[4]  = 8U;

    if (!xhci_submit_cmd(d->InCtxPhys, 0U,
                         XHCI_TRB_TYPE(XHCI_TRB_ADDR_DEV) | ((uint32_t)slot_id << 24), &evt)) {
        return;
    }

    uint8_t dev_desc[18];
    usb_zero(dev_desc, sizeof(dev_desc));
    if (!xhci_control_xfer(d, 0x80U, 6U, 0x0100U, 0U, 8U, dev_desc, TRUE)) return;
    uint16_t real_mps = (dev_desc[7] != 0U) ? (uint16_t)dev_desc[7] : ep0_mps;
    if (speed < 4U && real_mps != ep0_mps) {
        usb_zero(d->InCtxVa, PAGE_SIZE);
        icc  = xhci_in_ctx_ptr(d, 0U);
        ep0  = xhci_in_ctx_ptr(d, 2U);
        icc[1] = (1U << 1); /* EP0 only */
        ep0[1] = (3U << 1) | (4U << 3) | ((uint32_t)real_mps << 16);
        (void)xhci_submit_cmd(d->InCtxPhys, 0U,
                              XHCI_TRB_TYPE(XHCI_TRB_EVAL_CTX) | ((uint32_t)slot_id << 24), &evt);
    }
    if (!xhci_control_xfer(d, 0x80U, 6U, 0x0100U, 0U, 18U, dev_desc, TRUE)) return;

    uint8_t cfg_hdr[9];
    if (!xhci_control_xfer(d, 0x80U, 6U, 0x0200U, 0U, 9U, cfg_hdr, TRUE)) return;
    uint16_t total_len = (uint16_t)cfg_hdr[2] | ((uint16_t)cfg_hdr[3] << 8);
    if (total_len > 512U) total_len = 512U;
    uint8_t cfg[512];
    usb_zero(cfg, sizeof(cfg));
    if (!xhci_control_xfer(d, 0x80U, 6U, 0x0200U, 0U, total_len, cfg, TRUE)) return;

    uint8_t cfg_val = cfg[5] ? cfg[5] : 1U;
    APEX_USB_DEV_SUMMARY *sum = &g_UsbInfo.Devices[didx];
    usb_zero(sum, sizeof(*sum));
    sum->Present   = TRUE;
    sum->SlotId    = slot_id;
    sum->PortId    = d->PortId;
    sum->Speed     = speed;
    sum->VendorId  = (uint16_t)dev_desc[8] | ((uint16_t)dev_desc[9] << 8);
    sum->ProductId = (uint16_t)dev_desc[10] | ((uint16_t)dev_desc[11] << 8);

    uint8_t cur_if_class = 0U, cur_if_sub = 0U, cur_if_proto = 0U, cur_if_num = 0U;
    uint8_t ep_in_type = 0U, ep_in_ival = 0U;
    uint16_t pos = 0U;
    while (pos + 2U <= total_len) {
        uint8_t dlen  = cfg[pos];
        uint8_t dtype = cfg[pos + 1U];
        if (dlen < 2U || pos + dlen > total_len) break;
        if (dtype == 4U && dlen >= 9U) { /* Interface */
            cur_if_num   = cfg[pos + 2U];
            cur_if_class = cfg[pos + 5U];
            cur_if_sub   = cfg[pos + 6U];
            cur_if_proto = cfg[pos + 7U];
            if (cur_if_class == 0x03U && cur_if_sub == 0x01U && cur_if_proto == 0x01U) {
                sum->Kind = UsbDevHidKeyboard;
            } else if (cur_if_class == 0x03U && cur_if_sub == 0x01U && cur_if_proto == 0x02U) {
                sum->Kind = UsbDevHidMouse;
            } else if (cur_if_class == 0x08U && cur_if_proto == 0x50U) {
                sum->Kind = UsbDevMassStorage;
            }
        } else if (dtype == 5U && dlen >= 7U && sum->Kind != UsbDevUnknown) { /* Endpoint */
            uint8_t ep_addr = cfg[pos + 2U];
            uint8_t ep_attr = (uint8_t)(cfg[pos + 3U] & 0x03U);
            uint16_t mps    = (uint16_t)cfg[pos + 4U] | ((uint16_t)cfg[pos + 5U] << 8);
            uint8_t ival    = cfg[pos + 6U];
            if ((ep_addr & 0x80U) != 0U && sum->EpIn == 0U) {
                sum->EpIn    = ep_addr;
                sum->EpInMps = mps;
                ep_in_type   = ep_attr;
                ep_in_ival   = ival;
            } else if ((ep_addr & 0x80U) == 0U && sum->EpOut == 0U) {
                sum->EpOut    = ep_addr;
                sum->EpOutMps = mps;
            }
        }
        pos = (uint16_t)(pos + dlen);
    }

    HalDisplayString("[USB64] port="); HalPrintDec(d->PortId);
    HalDisplayString(" spd="); HalPrintDec(speed);
    HalDisplayString(" cfg_len="); HalPrintDec(total_len);
    HalDisplayString(" cls="); HalPrintDec(cur_if_class);
    HalDisplayString(" sub="); HalPrintDec(cur_if_sub);
    HalDisplayString(" pro="); HalPrintDec(cur_if_proto);
    HalDisplayString(" kind="); HalPrintDec((ULONG)sum->Kind);
    HalDisplayString("\n");
    (void)xhci_control_xfer(d, 0x00U, 9U, cfg_val, 0U, 0U, NULL, FALSE); /* SET_CONFIGURATION */

    if (sum->Kind == UsbDevHidKeyboard || sum->Kind == UsbDevHidMouse) {
        (void)xhci_control_xfer(d, 0x21U, 0x0BU, 0U, cur_if_num, 0U, NULL, FALSE); /* SET_PROTOCOL(Boot) */
        (void)xhci_control_xfer(d, 0x21U, 0x0AU, 0U, cur_if_num, 0U, NULL, FALSE); /* SET_IDLE */
        if (sum->EpIn != 0U &&
            xhci_configure_ep(d, sum->EpIn, ep_in_type ? ep_in_type : 3U,
                              sum->EpInMps ? sum->EpInMps : 8U, ep_in_ival, &d->EpInRing, &d->EpInDci)) {
            d->HidBufVa = (uint8_t *)xhci_alloc_dma(64U, &d->HidBufPhys);
            d->Active = TRUE;
            if (sum->Kind == UsbDevHidKeyboard) g_UsbInfo.HidKbdCount++;
            else g_UsbInfo.HidMouseCount++;
        }
    } else if (sum->Kind == UsbDevMassStorage && sum->EpIn != 0U && sum->EpOut != 0U) {
        if (xhci_configure_ep(d, sum->EpIn, 2U, sum->EpInMps ? sum->EpInMps : 512U, 0U, &d->EpInRing, &d->EpInDci) &&
            xhci_configure_ep(d, sum->EpOut, 2U, sum->EpOutMps ? sum->EpOutMps : 512U, 0U, &d->EpOutRing, &d->EpOutDci)) {
            d->Active = TRUE;
            /* SCSI INQUIRY */
            uint8_t inq_cdb[6] = { 0x12U, 0U, 0U, 0U, 36U, 0U };
            uint8_t inq_buf[36];
            usb_zero(inq_buf, sizeof(inq_buf));
            if (xhci_bot_cmd(d, inq_cdb, 6U, inq_buf, 36U, TRUE)) {
                usb_copy(sum->VendorStr, inq_buf + 8, 8U);
                sum->VendorStr[8] = '\0';
                usb_copy(sum->ProductStr, inq_buf + 16, 16U);
                sum->ProductStr[16] = '\0';
            }
            /* SCSI TEST UNIT READY (retry for initial Unit Attention) */
            uint8_t tur_cdb[6] = { 0x00U, 0U, 0U, 0U, 0U, 0U };
            for (uint32_t r = 0U; r < 5U; ++r) {
                if (xhci_bot_cmd(d, tur_cdb, 6U, NULL, 0U, FALSE)) break;
                xhci_delay_ms(20U);
            }
            /* SCSI READ CAPACITY(10) */
            uint8_t cap_cdb[10];
            usb_zero(cap_cdb, sizeof(cap_cdb));
            cap_cdb[0] = 0x25U;
            uint8_t cap_buf[8];
            usb_zero(cap_buf, sizeof(cap_buf));
            if (xhci_bot_cmd(d, cap_cdb, 10U, cap_buf, 8U, TRUE)) {
                uint32_t last_lba = ((uint32_t)cap_buf[0] << 24) | ((uint32_t)cap_buf[1] << 16) |
                                    ((uint32_t)cap_buf[2] << 8)  | (uint32_t)cap_buf[3];
                uint32_t blk_sz   = ((uint32_t)cap_buf[4] << 24) | ((uint32_t)cap_buf[5] << 16) |
                                    ((uint32_t)cap_buf[6] << 8)  | (uint32_t)cap_buf[7];
                sum->BlockCount = (uint64_t)last_lba + 1ULL;
                sum->BlockSize  = blk_sz ? blk_sz : 512U;
            }
            if (g_UsbInfo.MassStorageCount < APEX_USB_MAX_DRIVES && sum->BlockCount > 0ULL) {
                uint32_t drv = g_UsbInfo.MassStorageCount++;
                g_UsbDriveToDevIdx[drv] = didx;
                g_UsbDrivePartLba[drv]  = 0ULL;

                /* Detect optional MBR partition 0 offset (supports both MBR and superfloppy USB sticks) */
                uint8_t sec0[512];
                if (NT_SUCCESS(UsbMscReadSectors(drv, 0ULL, 1U, sec0)) &&
                    sec0[510] == 0x55U && sec0[511] == 0xAAU) {
                    /* Check if sec0 is an MBR (not a FAT32 BPB) with a valid partition 0 */
                    BOOLEAN is_fat_bpb = (sec0[82] == 'F' && sec0[83] == 'A' && sec0[84] == 'T');
                    uint8_t ptype = sec0[446 + 4];
                    uint32_t plba = usb_rd_le32(sec0 + 446 + 8);
                    if (!is_fat_bpb && ptype != 0U && plba > 0U && (uint64_t)plba < sum->BlockCount) {
                        g_UsbDrivePartLba[drv] = (uint64_t)plba;
                    }
                }

                APEX_BLOCK_DEV *bd = &g_UsbBlockDevs[drv];
                usb_zero(bd, sizeof(*bd));
                bd->SectorCount  = sum->BlockCount - g_UsbDrivePartLba[drv];
                bd->SectorSize   = sum->BlockSize;
                bd->ReadOnly     = FALSE;
                bd->Context      = (void *)(uintptr_t)drv;
                bd->ReadSectors  = usb_bdev_read;
                bd->WriteSectors = usb_bdev_write;
                bd->Flush        = usb_bdev_flush;
#ifdef __x86_64__
                {
                    char uname[16];
                    uname[0] = 'u'; uname[1] = 's'; uname[2] = 'b';
                    uname[3] = (char)('0' + (drv % 10U));
                    uname[4] = '\0';
                    (void)ApexBlkRegisterDisk(uname, sum->VendorStr[0] ? sum->VendorStr : "USB Mass Storage",
                                              APEX_BLK_BUS_USB_MSC, TRUE, bd, NULL);
                }
#endif
            }
        }
    }

    g_UsbInfo.DeviceCount++;
}

NTSTATUS UsbXhciInitialize(void) {
    usb_zero(&g_UsbInfo, sizeof(g_UsbInfo));
    usb_zero(g_UsbDevs, sizeof(g_UsbDevs));

    /* Find PCI USB xHCI controller (Class 0x0C, Subclass 0x03, ProgIf 0x30) */
    const PCI_DEVICE_INFO *xhci = NULL;
    if (PciGetDeviceCount() == 0U) {
        PciEnumerateBus();
    }
    ULONG cnt = PciGetDeviceCount();
    for (ULONG i = 0U; i < cnt; ++i) {
        const PCI_DEVICE_INFO *p = PciGetDevice(i);
        if (p && p->ClassCode == 0x0CU && p->Subclass == 0x03U && p->ProgIf == 0x30U) {
            xhci = p;
            break;
        }
    }
    if (!xhci) return STATUS_OBJECT_NAME_NOT_FOUND;

    uint32_t bar0_lo = PciReadConfig32(xhci->Bus, xhci->Device, xhci->Function, 0x10U);
    uint64_t mmio_phys = (uint64_t)(bar0_lo & ~0x0FU);
    if ((bar0_lo & 0x06U) == 0x04U) {
        uint32_t bar0_hi = PciReadConfig32(xhci->Bus, xhci->Device, xhci->Function, 0x14U);
        mmio_phys |= ((uint64_t)bar0_hi << 32);
    }
    if (mmio_phys == 0ULL) return STATUS_DEVICE_NOT_READY;

    PciEnableBusMaster(xhci);

    DMA_DESCRIPTION ddesc;
    usb_zero(&ddesc, sizeof(ddesc));
    ddesc.Master = TRUE;
    ddesc.Dma64BitAddresses = TRUE;
    ddesc.MaxPhysicalAddress = 0xFFFFFFFFULL;
    ddesc.MaxMapRegisters = 16U;
    g_XhciDma = IoGetDmaAdapter(&ddesc);
    if (!g_XhciDma) return STATUS_INSUFFICIENT_RESOURCES;

    g_XhciCap = (volatile uint8_t *)MmMapIoSpace(mmio_phys, 0x10000U, MmNonCached);
    if (!g_XhciCap) return STATUS_INSUFFICIENT_RESOURCES;

    uint8_t  caplen = g_XhciCap[0];
    uint16_t hciver = *(volatile uint16_t *)(g_XhciCap + 2U);
    uint32_t hcsparams1 = xhci_rd32(g_XhciCap, 0x04U);
    uint32_t hcsparams2 = xhci_rd32(g_XhciCap, 0x08U);
    uint32_t hccparams1 = xhci_rd32(g_XhciCap, 0x10U);
    uint32_t dboff  = xhci_rd32(g_XhciCap, 0x14U) & ~0x03U;
    uint32_t rtsoff = xhci_rd32(g_XhciCap, 0x18U) & ~0x1FU;

    g_XhciOp = g_XhciCap + caplen;
    g_XhciRt = g_XhciCap + rtsoff;
    g_XhciDb = (volatile uint32_t *)(g_XhciCap + dboff);
    g_XhciCtxSize = ((hccparams1 & (1U << 2)) != 0U) ? 64U : 32U;

    uint8_t max_slots = (uint8_t)(hcsparams1 & 0xFFU);
    if (max_slots > 32U) max_slots = 32U;
    uint8_t max_ports = (uint8_t)((hcsparams1 >> 24) & 0xFFU);
    uint32_t max_sp   = (((hcsparams2 >> 21) & 0x1FU) << 5) | ((hcsparams2 >> 27) & 0x1FU);

    /* Halt & Reset xHCI */
    xhci_wr32(g_XhciOp, 0x00U, xhci_rd32(g_XhciOp, 0x00U) & ~1U);
    for (uint32_t i = 0U; i < 50U; ++i) {
        if ((xhci_rd32(g_XhciOp, 0x04U) & 1U) != 0U) break;
        xhci_delay_ms(5U);
    }
    xhci_wr32(g_XhciOp, 0x00U, 2U); /* HCRST */
    for (uint32_t i = 0U; i < 100U; ++i) {
        if ((xhci_rd32(g_XhciOp, 0x00U) & 2U) == 0U &&
            (xhci_rd32(g_XhciOp, 0x04U) & (1U << 11)) == 0U) break;
        xhci_delay_ms(5U);
    }

    xhci_wr32(g_XhciOp, 0x38U, (uint32_t)max_slots); /* CONFIG */

    /* DCBAA + optional Scratchpad buffers */
    g_DcbaaVa = (uint64_t *)xhci_alloc_dma(PAGE_SIZE, &g_DcbaaPhys);
    if (!g_DcbaaVa) return STATUS_INSUFFICIENT_RESOURCES;
    if (max_sp > 0U && max_sp <= 32U) {
        uint64_t sp_arr_phys = 0ULL;
        uint64_t *sp_arr = (uint64_t *)xhci_alloc_dma(PAGE_SIZE, &sp_arr_phys);
        if (sp_arr) {
            for (uint32_t s = 0U; s < max_sp; ++s) {
                uint64_t sp_phys = 0ULL;
                (void)xhci_alloc_dma(PAGE_SIZE, &sp_phys);
                sp_arr[s] = sp_phys;
            }
            g_DcbaaVa[0] = sp_arr_phys;
        }
    }
    xhci_wr64(g_XhciOp, 0x30U, g_DcbaaPhys);

    /* Command Ring + Event Ring + Scratch transfer page */
    if (!xhci_ring_init(&g_CmdRing)) return STATUS_INSUFFICIENT_RESOURCES;
    xhci_wr64(g_XhciOp, 0x18U, g_CmdRing.Phys | 1ULL);

    g_EvtRingVa = (XHCI_TRB *)xhci_alloc_dma(PAGE_SIZE, &g_EvtRingPhys);
    uint64_t erst_phys = 0ULL;
    XHCI_ERST_ENTRY *erst = (XHCI_ERST_ENTRY *)xhci_alloc_dma(PAGE_SIZE, &erst_phys);
    g_ScratchBufVa = (uint8_t *)xhci_alloc_dma(PAGE_SIZE, &g_ScratchBufPhys);
    if (!g_EvtRingVa || !erst || !g_ScratchBufVa) return STATUS_INSUFFICIENT_RESOURCES;

    erst[0].RingBase = g_EvtRingPhys;
    erst[0].RingSize = XHCI_RING_TRBS;
    erst[0].Reserved = 0U;
    g_EvtDeqIdx = 0U;
    g_EvtCycle  = 1U;

    xhci_wr32(g_XhciRt, 0x20U + 0x08U, 1U);
    xhci_wr64(g_XhciRt, 0x20U + 0x18U, g_EvtRingPhys);
    xhci_wr64(g_XhciRt, 0x20U + 0x10U, erst_phys);

    /* Run controller */
    xhci_wr32(g_XhciOp, 0x00U, 1U);
    for (uint32_t i = 0U; i < 50U; ++i) {
        if ((xhci_rd32(g_XhciOp, 0x04U) & 1U) == 0U) break;
        xhci_delay_ms(5U);
    }

    g_UsbInfo.ControllerFound = TRUE;
    g_UsbInfo.PciBus          = xhci->Bus;
    g_UsbInfo.PciDev          = xhci->Device;
    g_UsbInfo.PciFunc         = xhci->Function;
    g_UsbInfo.HciVersion      = hciver;
    g_UsbInfo.MaxPorts        = max_ports;
    g_UsbInfo.MaxSlots        = max_slots;

    for (uint8_t p = 0U; p < max_ports; ++p) {
        xhci_probe_port(p);
    }
    return STATUS_SUCCESS;
}

const APEX_USB_INFO *UsbGetInfo(void) {
    return &g_UsbInfo;
}

void UsbPollHid(void) {
    if (!g_UsbInfo.ControllerFound) return;
    /* Arm any unarmed HID interrupt-IN endpoints */
    for (uint32_t i = 0U; i < g_UsbInfo.DeviceCount; ++i) {
        XHCI_DEV_STATE *d = &g_UsbDevs[i];
        APEX_USB_DEV_SUMMARY *s = &g_UsbInfo.Devices[i];
        if (!d->Active || !d->HidBufVa) continue;
        if ((s->Kind == UsbDevHidKeyboard || s->Kind == UsbDevHidMouse) && !d->HidArmed) {
            uint32_t rlen = (s->Kind == UsbDevHidKeyboard) ? 8U : 4U;
            xhci_ring_enq(&d->EpInRing, d->HidBufPhys, rlen,
                          XHCI_TRB_TYPE(XHCI_TRB_NORMAL) | XHCI_TRB_IOC | XHCI_TRB_ISP);
            g_XhciDb[d->SlotId] = (uint32_t)d->EpInDci;
            d->HidArmed = TRUE;
        }
    }

    XHCI_TRB evt;
    while (xhci_poll_event(&evt)) {
        if (XHCI_TRB_GET_TYPE(evt.Control) != XHCI_TRB_EVT_TRANSFER) continue;
        uint8_t sl = (uint8_t)((evt.Control >> 24) & 0xFFU);
        for (uint32_t i = 0U; i < g_UsbInfo.DeviceCount; ++i) {
            XHCI_DEV_STATE *d = &g_UsbDevs[i];
            APEX_USB_DEV_SUMMARY *s = &g_UsbInfo.Devices[i];
            if (!d->Active || d->SlotId != sl) continue;
            if (s->Kind == UsbDevHidKeyboard && d->HidBufVa) {
                d->HidArmed = FALSE;
                uint8_t mods = 0U, vk = 0U;
                char ch = 0;
                UsbHidDecodeKbdReport(d->HidBufVa, &mods, &vk, &ch);
                if (vk != 0U && vk != d->PrevKbdKey) {
                    Ps2InjectKeyEvent((ULONG)vk, 0U, ch, (UCHAR)mods);
                }
                d->PrevKbdKey = vk;
            } else if (s->Kind == UsbDevHidMouse && d->HidBufVa) {
                d->HidArmed = FALSE;
                int8_t dx = 0, dy = 0;
                uint8_t btn = 0U;
                UsbHidDecodeMouseReport(d->HidBufVa, &dx, &dy, &btn);
                if (dx != 0 || dy != 0 || btn != 0U) {
                    Ps2InjectMouseDelta((LONG)dx, (LONG)dy, (UCHAR)btn);
                }
            }
            break;
        }
    }
}

APEX_BLOCK_DEV *UsbMscGetBlockDev(uint32_t drive_idx) {
    if (drive_idx >= g_UsbInfo.MassStorageCount) return NULL;
    return &g_UsbBlockDevs[drive_idx];
}

NTSTATUS UsbMscReadSectors(uint32_t drive_idx, uint64_t lba, uint32_t count, void *buf) {
    if (drive_idx >= g_UsbInfo.MassStorageCount || !buf || count == 0U) return STATUS_INVALID_PARAMETER;
    XHCI_DEV_STATE *d = &g_UsbDevs[g_UsbDriveToDevIdx[drive_idx]];
    uint8_t *dst = (uint8_t *)buf;
    uint32_t done = 0U;
    while (done < count) {
        uint32_t chunk = (count - done > 8U) ? 8U : (count - done); /* <= 4 KiB */
        uint8_t cdb[10];
        UsbScsiBuildRead10(cdb, (uint32_t)(lba + done), (uint16_t)chunk);
        if (!xhci_bot_cmd(d, cdb, 10U, dst + (SIZE_T)done * 512U, chunk * 512U, TRUE)) {
            return STATUS_IO_DEVICE_ERROR;
        }
        done += chunk;
    }
    return STATUS_SUCCESS;
}

NTSTATUS UsbMscWriteSectors(uint32_t drive_idx, uint64_t lba, uint32_t count, const void *buf) {
    if (drive_idx >= g_UsbInfo.MassStorageCount || !buf || count == 0U) return STATUS_INVALID_PARAMETER;
    XHCI_DEV_STATE *d = &g_UsbDevs[g_UsbDriveToDevIdx[drive_idx]];
    const uint8_t *src = (const uint8_t *)buf;
    uint32_t done = 0U;
    while (done < count) {
        uint32_t chunk = (count - done > 8U) ? 8U : (count - done); /* <= 4 KiB */
        uint8_t cdb[10];
        UsbScsiBuildWrite10(cdb, (uint32_t)(lba + done), (uint16_t)chunk);
        if (!xhci_bot_cmd(d, cdb, 10U, (void *)(src + (SIZE_T)done * 512U), chunk * 512U, FALSE)) {
            return STATUS_IO_DEVICE_ERROR;
        }
        done += chunk;
    }
    return STATUS_SUCCESS;
}

#endif /* !APEX_HOST_BUILD */
