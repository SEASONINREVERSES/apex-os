#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_drv.h"
#include "apex_win32k.h"

#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
#include "arch/amd64/apex_arch64.h"
#define VIDEO_FB_VA_BASE 0xFFFF900000000000ULL
#endif

/* Virtio 1.0 PCI constants (OASIS Virtio 1.1/1.2 spec) */
#define VIRTIO_PCI_VENDOR_ID         0x1AF4U
#define VIRTIO_GPU_PCI_DEVICE_ID     0x1050U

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

#define VIRTIO_F_VERSION_1_HI_BIT    (1U << 0) /* Feature bit 32 */

#define VIRTQ_DESC_F_NEXT            1U
#define VIRTQ_DESC_F_WRITE           2U
#define VIRTIO_GPU_MAX_QUEUE_SIZE    64U
#define VIRTIO_GPU_POLL_TIMEOUT      5000000U

/* Virtio GPU 2D command & response types */
#define VIRTIO_GPU_CMD_GET_DISPLAY_INFO        0x0100U
#define VIRTIO_GPU_CMD_RESOURCE_CREATE_2D      0x0101U
#define VIRTIO_GPU_CMD_RESOURCE_UNREF          0x0102U
#define VIRTIO_GPU_CMD_SET_SCANOUT             0x0103U
#define VIRTIO_GPU_CMD_RESOURCE_FLUSH          0x0104U
#define VIRTIO_GPU_CMD_TRANSFER_TO_HOST_2D     0x0105U
#define VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING 0x0106U

#define VIRTIO_GPU_RESP_OK_NODATA              0x1100U
#define VIRTIO_GPU_RESP_OK_DISPLAY_INFO        0x1101U

#define VIRTIO_GPU_FORMAT_B8G8R8X8_UNORM       2U
#define VIRTIO_GPU_MAX_SCANOUTS                16U
#define VIRTIO_GPU_RESOURCE_ID_PRIMARY         1U

typedef struct __attribute__((packed)) _VIRTIO_PCI_COMMON_CFG {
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
} VIRTIO_PCI_COMMON_CFG;

typedef struct __attribute__((packed)) _VIRTQ_DESC {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} VIRTQ_DESC;

typedef struct __attribute__((packed)) _VIRTQ_AVAIL {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[VIRTIO_GPU_MAX_QUEUE_SIZE];
} VIRTQ_AVAIL;

typedef struct __attribute__((packed)) _VIRTQ_USED_ELEM {
    uint32_t id;
    uint32_t len;
} VIRTQ_USED_ELEM;

typedef struct __attribute__((packed)) _VIRTQ_USED {
    uint16_t        flags;
    uint16_t        idx;
    VIRTQ_USED_ELEM ring[VIRTIO_GPU_MAX_QUEUE_SIZE];
} VIRTQ_USED;

typedef struct __attribute__((packed)) _VIRTIO_GPU_CTRL_HDR {
    uint32_t type;
    uint32_t flags;
    uint64_t fence_id;
    uint32_t ctx_id;
    uint32_t padding;
} VIRTIO_GPU_CTRL_HDR;

typedef struct __attribute__((packed)) _VIRTIO_GPU_RECT {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
} VIRTIO_GPU_RECT;

typedef struct __attribute__((packed)) _VIRTIO_GPU_DISPLAY_ONE {
    VIRTIO_GPU_RECT r;
    uint32_t        enabled;
    uint32_t        flags;
} VIRTIO_GPU_DISPLAY_ONE;

typedef struct __attribute__((packed)) _VIRTIO_GPU_RESP_DISPLAY_INFO {
    VIRTIO_GPU_CTRL_HDR    hdr;
    VIRTIO_GPU_DISPLAY_ONE pmodes[VIRTIO_GPU_MAX_SCANOUTS];
} VIRTIO_GPU_RESP_DISPLAY_INFO;

typedef struct __attribute__((packed)) _VIRTIO_GPU_RESOURCE_CREATE_2D {
    VIRTIO_GPU_CTRL_HDR hdr;
    uint32_t            resource_id;
    uint32_t            format;
    uint32_t            width;
    uint32_t            height;
} VIRTIO_GPU_RESOURCE_CREATE_2D;

typedef struct __attribute__((packed)) _VIRTIO_GPU_MEM_ENTRY {
    uint64_t addr;
    uint32_t length;
    uint32_t padding;
} VIRTIO_GPU_MEM_ENTRY;

#define VIRTIO_GPU_MAX_FB_CHUNKS 8U
typedef struct __attribute__((packed)) _VIRTIO_GPU_ATTACH_BACKING_N {
    VIRTIO_GPU_CTRL_HDR  hdr;
    uint32_t             resource_id;
    uint32_t             nr_entries;
    VIRTIO_GPU_MEM_ENTRY entries[VIRTIO_GPU_MAX_FB_CHUNKS];
} VIRTIO_GPU_ATTACH_BACKING_N;

typedef struct __attribute__((packed)) _VIRTIO_GPU_SET_SCANOUT {
    VIRTIO_GPU_CTRL_HDR hdr;
    VIRTIO_GPU_RECT     r;
    uint32_t            scanout_id;
    uint32_t            resource_id;
} VIRTIO_GPU_SET_SCANOUT;

typedef struct __attribute__((packed)) _VIRTIO_GPU_TRANSFER_TO_HOST_2D {
    VIRTIO_GPU_CTRL_HDR hdr;
    VIRTIO_GPU_RECT     r;
    uint64_t            offset;
    uint32_t            resource_id;
    uint32_t            padding;
} VIRTIO_GPU_TRANSFER_TO_HOST_2D;

typedef struct __attribute__((packed)) _VIRTIO_GPU_RESOURCE_FLUSH {
    VIRTIO_GPU_CTRL_HDR hdr;
    VIRTIO_GPU_RECT     r;
    uint32_t            resource_id;
    uint32_t            padding;
} VIRTIO_GPU_RESOURCE_FLUSH;

typedef struct _VIRTIO_GPU_CAP_LOC {
    BOOLEAN  Found;
    uint8_t  Bar;
    uint32_t Offset;
    uint32_t Length;
} VIRTIO_GPU_CAP_LOC;

typedef struct _VIRTIO_GPU_CAPS {
    VIRTIO_GPU_CAP_LOC Common;
    VIRTIO_GPU_CAP_LOC Notify;
    VIRTIO_GPU_CAP_LOC Isr;
    VIRTIO_GPU_CAP_LOC Device;
    uint32_t           NotifyOffMultiplier;
} VIRTIO_GPU_CAPS;

typedef struct _VIRTIO_GPU_STATE {
    BOOLEAN                       Active;
    BOOLEAN                       Faulted;
    uint8_t                       PciBus;
    uint8_t                       PciDev;
    uint8_t                       PciFunc;
    ULONG                         Width;
    ULONG                         Height;
    ULONG                         FbPages;
    ULONG                         FbChunkCount;
    uint64_t                      FbChunkPhys[VIRTIO_GPU_MAX_FB_CHUNKS];
    ULONG                         FbChunkPages[VIRTIO_GPU_MAX_FB_CHUNKS];
    uint32_t                     *FbVa;
    volatile VIRTIO_PCI_COMMON_CFG *CommonCfg;
    SIZE_T                        CommonLen;
    volatile uint8_t             *NotifyBase;
    SIZE_T                        NotifyLen;
    uint32_t                      NotifyOffMultiplier;
    uint16_t                      QueueSize;
    uint16_t                      QueueNotifyOff;
    uint16_t                      LastUsedIdx;
    uint16_t                      AvailIdx;
    uint64_t                      DescPhys;
    uint64_t                      AvailPhys;
    uint64_t                      UsedPhys;
    uint64_t                      CmdPhys;
    uint64_t                      RespPhys;
    volatile VIRTQ_DESC          *Desc;
    volatile VIRTQ_AVAIL         *Avail;
    volatile VIRTQ_USED          *Used;
    uint8_t                      *CmdBuf;
    uint8_t                      *RespBuf;
    ULONG                         FlushCount;
    ULONG                         TransferCount;
} VIRTIO_GPU_STATE;

static VIRTIO_GPU_STATE  g_VirtioGpu;
static ULONG             g_VirtioGpuMode = VIDEO_VIRTIO_AUTO;

static inline void vgpu_mb(void) {
#if defined(__x86_64__)
    __asm__ __volatile__ ("mfence" ::: "memory");
#else
    __sync_synchronize();
#endif
}

static void vgpu_zero(void *ptr, SIZE_T len) {
    uint8_t *p = (uint8_t *)ptr;
    for (SIZE_T i = 0; i < len; ++i) p[i] = 0;
}

#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
static void vgpu_copy(void *dst, const void *src, SIZE_T len) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0; i < len; ++i) d[i] = s[i];
}
#endif

void VideoSetVirtioGpuMode(ULONG mode) {
    g_VirtioGpuMode = mode;
}

ULONG VideoGetVirtioGpuMode(void) {
    return g_VirtioGpuMode;
}

BOOLEAN VirtioGpuIsActive(void) {
    return (BOOLEAN)(g_VirtioGpu.Active && !g_VirtioGpu.Faulted);
}

ULONG VirtioGpuGetFlushCount(void) {
    return g_VirtioGpu.FlushCount;
}

static uint8_t pci_read8(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off) {
    uint32_t v = PciReadConfig32(bus, dev, func, (uint8_t)(off & 0xFCU));
    return (uint8_t)((v >> ((off & 3U) * 8U)) & 0xFFU);
}

static BOOLEAN virtio_gpu_parse_caps(const PCI_DEVICE_INFO *dev, VIRTIO_GPU_CAPS *out) {
    if (!dev || !out) return FALSE;
    vgpu_zero(out, sizeof(*out));

    uint32_t cmd_sts = PciReadConfig32(dev->Bus, dev->Device, dev->Function, 0x04U);
    uint16_t status  = (uint16_t)((cmd_sts >> 16) & 0xFFFFU);
    if ((status & 0x0010U) == 0U) {
        return FALSE; /* Capabilities List bit not set */
    }

    uint8_t ptr = (uint8_t)(pci_read8(dev->Bus, dev->Device, dev->Function, 0x34U) & 0xFCU);
    ULONG guard = 0;
    while (ptr != 0U && guard < 48U) {
        guard++;
        uint8_t cap_id  = pci_read8(dev->Bus, dev->Device, dev->Function, ptr);
        uint8_t next    = (uint8_t)(pci_read8(dev->Bus, dev->Device, dev->Function, (uint8_t)(ptr + 1U)) & 0xFCU);
        uint8_t cap_len = pci_read8(dev->Bus, dev->Device, dev->Function, (uint8_t)(ptr + 2U));

        if (cap_id == PCI_CAP_ID_VNDR && cap_len >= 16U) {
            uint8_t  cfg_type = pci_read8(dev->Bus, dev->Device, dev->Function, (uint8_t)(ptr + 3U));
            uint8_t  bar      = pci_read8(dev->Bus, dev->Device, dev->Function, (uint8_t)(ptr + 4U));
            uint32_t offset   = PciReadConfig32(dev->Bus, dev->Device, dev->Function, (uint8_t)(ptr + 8U));
            uint32_t length   = PciReadConfig32(dev->Bus, dev->Device, dev->Function, (uint8_t)(ptr + 12U));

            if (bar < 6U && dev->Bars[bar].Present && !dev->Bars[bar].IsIo &&
                length > 0U && ((uint64_t)offset + (uint64_t)length) <= dev->Bars[bar].Size) {
                VIRTIO_GPU_CAP_LOC *slot = NULL;
                if (cfg_type == VIRTIO_PCI_CAP_COMMON_CFG && !out->Common.Found) {
                    slot = &out->Common;
                } else if (cfg_type == VIRTIO_PCI_CAP_NOTIFY_CFG && !out->Notify.Found) {
                    slot = &out->Notify;
                    if (cap_len >= 20U) {
                        out->NotifyOffMultiplier = PciReadConfig32(dev->Bus, dev->Device, dev->Function, (uint8_t)(ptr + 16U));
                    }
                } else if (cfg_type == VIRTIO_PCI_CAP_ISR_CFG && !out->Isr.Found) {
                    slot = &out->Isr;
                } else if (cfg_type == VIRTIO_PCI_CAP_DEVICE_CFG && !out->Device.Found) {
                    slot = &out->Device;
                }
                if (slot) {
                    slot->Found  = TRUE;
                    slot->Bar    = bar;
                    slot->Offset = offset;
                    slot->Length = length;
                }
            }
        }
        if (next == ptr) break;
        ptr = next;
    }

    return (BOOLEAN)(out->Common.Found && out->Notify.Found &&
                     out->Common.Length >= sizeof(VIRTIO_PCI_COMMON_CFG));
}

#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
static void *vgpu_phys_to_va(uint64_t phys) {
    return (void *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + phys);
}

static void virtio_gpu_cleanup(void) {
    if (g_VirtioGpu.CommonCfg) {
        g_VirtioGpu.CommonCfg->device_status = 0U;
        vgpu_mb();
        MmUnmapIoSpace((PVOID)(uintptr_t)g_VirtioGpu.CommonCfg, g_VirtioGpu.CommonLen);
        g_VirtioGpu.CommonCfg = NULL;
    }
    if (g_VirtioGpu.NotifyBase) {
        MmUnmapIoSpace((PVOID)(uintptr_t)g_VirtioGpu.NotifyBase, g_VirtioGpu.NotifyLen);
        g_VirtioGpu.NotifyBase = NULL;
    }
    if (g_VirtioGpu.FbVa && g_VirtioGpu.FbPages > 0U) {
        for (ULONG i = 0; i < g_VirtioGpu.FbPages; ++i) {
            Mm64UnmapPage(VIDEO_FB_VA_BASE + ((uint64_t)i << PAGE_SHIFT));
        }
        g_VirtioGpu.FbVa = NULL;
    }
    for (ULONG c = 0; c < g_VirtioGpu.FbChunkCount && c < VIRTIO_GPU_MAX_FB_CHUNKS; ++c) {
        if (g_VirtioGpu.FbChunkPhys[c] != 0ULL && g_VirtioGpu.FbChunkPages[c] > 0U) {
            Mm64FreeContiguousPhys(g_VirtioGpu.FbChunkPhys[c], g_VirtioGpu.FbChunkPages[c]);
            g_VirtioGpu.FbChunkPhys[c]  = 0ULL;
            g_VirtioGpu.FbChunkPages[c] = 0U;
        }
    }
    g_VirtioGpu.FbChunkCount = 0U;
    g_VirtioGpu.FbPages      = 0U;
    if (g_VirtioGpu.DescPhys != 0ULL)  { Mm64FreeContiguousPhys(g_VirtioGpu.DescPhys, 1U);  g_VirtioGpu.DescPhys  = 0ULL; }
    if (g_VirtioGpu.AvailPhys != 0ULL) { Mm64FreeContiguousPhys(g_VirtioGpu.AvailPhys, 1U); g_VirtioGpu.AvailPhys = 0ULL; }
    if (g_VirtioGpu.UsedPhys != 0ULL)  { Mm64FreeContiguousPhys(g_VirtioGpu.UsedPhys, 1U);  g_VirtioGpu.UsedPhys  = 0ULL; }
    if (g_VirtioGpu.CmdPhys != 0ULL)   { Mm64FreeContiguousPhys(g_VirtioGpu.CmdPhys, 1U);   g_VirtioGpu.CmdPhys   = 0ULL; }
    if (g_VirtioGpu.RespPhys != 0ULL)  { Mm64FreeContiguousPhys(g_VirtioGpu.RespPhys, 1U);  g_VirtioGpu.RespPhys  = 0ULL; }

    g_VirtioGpu.Active  = FALSE;
    g_VirtioGpu.Faulted = FALSE;
}

static BOOLEAN virtio_gpu_submit_cmd(const void *cmd, uint32_t cmd_len, void *resp, uint32_t resp_len) {
    if (!g_VirtioGpu.CommonCfg || !g_VirtioGpu.NotifyBase || !g_VirtioGpu.Desc ||
        !g_VirtioGpu.Avail || !g_VirtioGpu.Used || cmd_len == 0U || cmd_len > PAGE_SIZE ||
        resp_len == 0U || resp_len > PAGE_SIZE) {
        return FALSE;
    }

    vgpu_copy(g_VirtioGpu.CmdBuf, cmd, cmd_len);
    vgpu_zero(g_VirtioGpu.RespBuf, resp_len);

    g_VirtioGpu.Desc[0].addr  = g_VirtioGpu.CmdPhys;
    g_VirtioGpu.Desc[0].len   = cmd_len;
    g_VirtioGpu.Desc[0].flags = VIRTQ_DESC_F_NEXT;
    g_VirtioGpu.Desc[0].next  = 1U;

    g_VirtioGpu.Desc[1].addr  = g_VirtioGpu.RespPhys;
    g_VirtioGpu.Desc[1].len   = resp_len;
    g_VirtioGpu.Desc[1].flags = VIRTQ_DESC_F_WRITE;
    g_VirtioGpu.Desc[1].next  = 0U;

    uint16_t slot = (uint16_t)(g_VirtioGpu.AvailIdx % g_VirtioGpu.QueueSize);
    g_VirtioGpu.Avail->ring[slot] = 0U;
    vgpu_mb();
    g_VirtioGpu.AvailIdx++;
    g_VirtioGpu.Avail->idx = g_VirtioGpu.AvailIdx;
    vgpu_mb();

    uint64_t notify_off = (uint64_t)g_VirtioGpu.QueueNotifyOff * (uint64_t)g_VirtioGpu.NotifyOffMultiplier;
    if (notify_off + 2ULL > g_VirtioGpu.NotifyLen) {
        return FALSE;
    }
    volatile uint16_t *doorbell = (volatile uint16_t *)(uintptr_t)(g_VirtioGpu.NotifyBase + notify_off);
    *doorbell = 0U;
    vgpu_mb();

    ULONG spins = 0;
    while (g_VirtioGpu.Used->idx == g_VirtioGpu.LastUsedIdx) {
        if (++spins >= VIRTIO_GPU_POLL_TIMEOUT) {
            g_VirtioGpu.Faulted = TRUE;
            return FALSE;
        }
        __asm__ __volatile__ ("pause" ::: "memory");
    }
    vgpu_mb();
    g_VirtioGpu.LastUsedIdx = g_VirtioGpu.Used->idx;

    vgpu_copy(resp, g_VirtioGpu.RespBuf, resp_len);
    return TRUE;
}

NTSTATUS VirtioGpuInitialize(ULONG width, ULONG height, PVIDEO_MODE_INFO out_mode, BOOLEAN *out_init_failed) {
    if (out_init_failed) *out_init_failed = FALSE;
    vgpu_zero(&g_VirtioGpu, sizeof(g_VirtioGpu));

    if (g_VirtioGpuMode == VIDEO_VIRTIO_OFF) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    if (PciGetDeviceCount() == 0U) {
        PciEnumerateBus();
    }
    const PCI_DEVICE_INFO *dev = PciFindDeviceById(VIRTIO_PCI_VENDOR_ID, VIRTIO_GPU_PCI_DEVICE_ID);
    if (!dev) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    if (out_init_failed) *out_init_failed = TRUE;

    VIRTIO_GPU_CAPS caps;
    if (!virtio_gpu_parse_caps(dev, &caps)) {
        return STATUS_UNSUCCESSFUL;
    }

    PciEnableBusMaster(dev);

    uint64_t common_phys = dev->Bars[caps.Common.Bar].BaseAddress + caps.Common.Offset;
    uint64_t notify_phys = dev->Bars[caps.Notify.Bar].BaseAddress + caps.Notify.Offset;

    g_VirtioGpu.CommonCfg = (volatile VIRTIO_PCI_COMMON_CFG *)MmMapIoSpace(common_phys, caps.Common.Length, MmNonCached);
    g_VirtioGpu.CommonLen = caps.Common.Length;
    g_VirtioGpu.NotifyBase = (volatile uint8_t *)MmMapIoSpace(notify_phys, caps.Notify.Length, MmNonCached);
    g_VirtioGpu.NotifyLen = caps.Notify.Length;
    g_VirtioGpu.NotifyOffMultiplier = caps.NotifyOffMultiplier;
    if (!g_VirtioGpu.CommonCfg || !g_VirtioGpu.NotifyBase) {
        virtio_gpu_cleanup();
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /* Virtio 1.0 reset & feature negotiation (2D-only: VIRTIO_F_VERSION_1) */
    g_VirtioGpu.CommonCfg->device_status = 0U;
    vgpu_mb();
    for (ULONG i = 0; i < 100000U && g_VirtioGpu.CommonCfg->device_status != 0U; ++i) {
        __asm__ __volatile__ ("pause" ::: "memory");
    }

    g_VirtioGpu.CommonCfg->device_status = VIRTIO_STATUS_ACKNOWLEDGE;
    vgpu_mb();
    g_VirtioGpu.CommonCfg->device_status = VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER;
    vgpu_mb();

    g_VirtioGpu.CommonCfg->device_feature_select = 1U;
    vgpu_mb();
    uint32_t dev_feat_hi = g_VirtioGpu.CommonCfg->device_feature;
    if ((dev_feat_hi & VIRTIO_F_VERSION_1_HI_BIT) == 0U) {
        virtio_gpu_cleanup();
        return STATUS_NOT_IMPLEMENTED;
    }

    /* Explicitly negotiate 2D-only (0 low bits -> no VIRGL 3D, no EDID) + VERSION_1 */
    g_VirtioGpu.CommonCfg->driver_feature_select = 0U;
    g_VirtioGpu.CommonCfg->driver_feature        = 0U;
    g_VirtioGpu.CommonCfg->driver_feature_select = 1U;
    g_VirtioGpu.CommonCfg->driver_feature        = VIRTIO_F_VERSION_1_HI_BIT;
    vgpu_mb();

    g_VirtioGpu.CommonCfg->device_status = VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK;
    vgpu_mb();
    if ((g_VirtioGpu.CommonCfg->device_status & VIRTIO_STATUS_FEATURES_OK) == 0U) {
        virtio_gpu_cleanup();
        return STATUS_UNSUCCESSFUL;
    }

    /* Configure controlq (queue 0) */
    g_VirtioGpu.CommonCfg->queue_select = 0U;
    vgpu_mb();
    uint16_t qsz = g_VirtioGpu.CommonCfg->queue_size;
    if (qsz == 0U) {
        virtio_gpu_cleanup();
        return STATUS_UNSUCCESSFUL;
    }
    if (qsz > VIRTIO_GPU_MAX_QUEUE_SIZE) {
        qsz = VIRTIO_GPU_MAX_QUEUE_SIZE;
    }
    g_VirtioGpu.QueueSize = qsz;
    g_VirtioGpu.CommonCfg->queue_size = qsz;

    g_VirtioGpu.DescPhys  = Mm64AllocContiguousPhys(1U, 0xFFFFFFFFULL, 0ULL);
    g_VirtioGpu.AvailPhys = Mm64AllocContiguousPhys(1U, 0xFFFFFFFFULL, 0ULL);
    g_VirtioGpu.UsedPhys  = Mm64AllocContiguousPhys(1U, 0xFFFFFFFFULL, 0ULL);
    g_VirtioGpu.CmdPhys   = Mm64AllocContiguousPhys(1U, 0xFFFFFFFFULL, 0ULL);
    g_VirtioGpu.RespPhys  = Mm64AllocContiguousPhys(1U, 0xFFFFFFFFULL, 0ULL);
    if (!g_VirtioGpu.DescPhys || !g_VirtioGpu.AvailPhys || !g_VirtioGpu.UsedPhys ||
        !g_VirtioGpu.CmdPhys  || !g_VirtioGpu.RespPhys) {
        virtio_gpu_cleanup();
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    g_VirtioGpu.Desc    = (volatile VIRTQ_DESC *)vgpu_phys_to_va(g_VirtioGpu.DescPhys);
    g_VirtioGpu.Avail   = (volatile VIRTQ_AVAIL *)vgpu_phys_to_va(g_VirtioGpu.AvailPhys);
    g_VirtioGpu.Used    = (volatile VIRTQ_USED *)vgpu_phys_to_va(g_VirtioGpu.UsedPhys);
    g_VirtioGpu.CmdBuf  = (uint8_t *)vgpu_phys_to_va(g_VirtioGpu.CmdPhys);
    g_VirtioGpu.RespBuf = (uint8_t *)vgpu_phys_to_va(g_VirtioGpu.RespPhys);

    vgpu_zero((void *)(uintptr_t)g_VirtioGpu.Desc, PAGE_SIZE);
    vgpu_zero((void *)(uintptr_t)g_VirtioGpu.Avail, PAGE_SIZE);
    vgpu_zero((void *)(uintptr_t)g_VirtioGpu.Used, PAGE_SIZE);

    g_VirtioGpu.CommonCfg->queue_desc   = g_VirtioGpu.DescPhys;
    g_VirtioGpu.CommonCfg->queue_driver = g_VirtioGpu.AvailPhys;
    g_VirtioGpu.CommonCfg->queue_device = g_VirtioGpu.UsedPhys;
    g_VirtioGpu.QueueNotifyOff          = g_VirtioGpu.CommonCfg->queue_notify_off;
    g_VirtioGpu.CommonCfg->queue_enable = 1U;
    vgpu_mb();

    /* Controlled init-failure injection (M46-T07) to prove zero-leak BGA fallback */
    if (g_VirtioGpuMode == VIDEO_VIRTIO_FAIL) {
        virtio_gpu_cleanup();
        return STATUS_UNSUCCESSFUL;
    }

    g_VirtioGpu.CommonCfg->device_status =
        VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK | VIRTIO_STATUS_DRIVER_OK;
    vgpu_mb();

    /* 1. GET_DISPLAY_INFO */
    VIRTIO_GPU_CTRL_HDR get_disp;
    VIRTIO_GPU_RESP_DISPLAY_INFO disp_resp;
    vgpu_zero(&get_disp, sizeof(get_disp));
    get_disp.type = VIRTIO_GPU_CMD_GET_DISPLAY_INFO;
    if (!virtio_gpu_submit_cmd(&get_disp, sizeof(get_disp), &disp_resp, sizeof(disp_resp)) ||
        disp_resp.hdr.type != VIRTIO_GPU_RESP_OK_DISPLAY_INFO) {
        virtio_gpu_cleanup();
        return STATUS_UNSUCCESSFUL;
    }

    /* 2. RESOURCE_CREATE_2D */
    VIRTIO_GPU_RESOURCE_CREATE_2D create_cmd;
    VIRTIO_GPU_CTRL_HDR ok_resp;
    vgpu_zero(&create_cmd, sizeof(create_cmd));
    create_cmd.hdr.type    = VIRTIO_GPU_CMD_RESOURCE_CREATE_2D;
    create_cmd.resource_id = VIRTIO_GPU_RESOURCE_ID_PRIMARY;
    create_cmd.format      = VIRTIO_GPU_FORMAT_B8G8R8X8_UNORM;
    create_cmd.width       = (uint32_t)width;
    create_cmd.height      = (uint32_t)height;
    if (!virtio_gpu_submit_cmd(&create_cmd, sizeof(create_cmd), &ok_resp, sizeof(ok_resp)) ||
        ok_resp.type != VIRTIO_GPU_RESP_OK_NODATA) {
        virtio_gpu_cleanup();
        return STATUS_UNSUCCESSFUL;
    }

    /* 3. Allocate page-backed RAM framebuffer in <=256-page chunks and map at VIDEO_FB_VA_BASE */
    ULONG fb_bytes = width * height * 4U;
    ULONG fb_pages = (fb_bytes + PAGE_SIZE - 1U) >> PAGE_SHIFT;
    ULONG rem_pages = fb_pages;
    ULONG mapped_pages = 0U;
    while (rem_pages > 0U && g_VirtioGpu.FbChunkCount < VIRTIO_GPU_MAX_FB_CHUNKS) {
        ULONG chunk_pages = (rem_pages > 256U) ? 256U : rem_pages;
        uint64_t cphys = Mm64AllocContiguousPhys(chunk_pages, 0xFFFFFFFFULL, 0ULL);
        if (cphys == 0ULL) {
            Hal64Puts("[VIRTIO_GPU] fail=alloc_fb_chunk\n");
            for (ULONG q = 0; q < mapped_pages; ++q) {
                Mm64UnmapPage(VIDEO_FB_VA_BASE + ((uint64_t)q << PAGE_SHIFT));
            }
            virtio_gpu_cleanup();
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        ULONG ci = g_VirtioGpu.FbChunkCount++;
        g_VirtioGpu.FbChunkPhys[ci]  = cphys;
        g_VirtioGpu.FbChunkPages[ci] = chunk_pages;
        vgpu_zero(vgpu_phys_to_va(cphys), (SIZE_T)chunk_pages << PAGE_SHIFT);
        for (ULONG p = 0; p < chunk_pages; ++p) {
            NTSTATUS st = Mm64MapPage(VIDEO_FB_VA_BASE + ((uint64_t)(mapped_pages + p) << PAGE_SHIFT),
                                      cphys + ((uint64_t)p << PAGE_SHIFT),
                                      0x03ULL);
            if (!NT_SUCCESS(st)) {
                Hal64Puts("[VIRTIO_GPU] fail=map_fb_page\n");
                for (ULONG q = 0; q < mapped_pages + p; ++q) {
                    Mm64UnmapPage(VIDEO_FB_VA_BASE + ((uint64_t)q << PAGE_SHIFT));
                }
                virtio_gpu_cleanup();
                return st;
            }
        }
        mapped_pages += chunk_pages;
        rem_pages -= chunk_pages;
    }
    if (rem_pages != 0U) {
        Hal64Puts("[VIRTIO_GPU] fail=fb_too_many_chunks\n");
        for (ULONG q = 0; q < mapped_pages; ++q) {
            Mm64UnmapPage(VIDEO_FB_VA_BASE + ((uint64_t)q << PAGE_SHIFT));
        }
        virtio_gpu_cleanup();
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    g_VirtioGpu.FbPages = fb_pages;
    g_VirtioGpu.FbVa    = (uint32_t *)(uintptr_t)VIDEO_FB_VA_BASE;

    /* 4. RESOURCE_ATTACH_BACKING (scatter-gather chunks) */
    VIRTIO_GPU_ATTACH_BACKING_N attach_cmd;
    vgpu_zero(&attach_cmd, sizeof(attach_cmd));
    attach_cmd.hdr.type    = VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING;
    attach_cmd.resource_id = VIRTIO_GPU_RESOURCE_ID_PRIMARY;
    attach_cmd.nr_entries  = (uint32_t)g_VirtioGpu.FbChunkCount;
    ULONG rem_bytes = fb_bytes;
    for (ULONG c = 0; c < g_VirtioGpu.FbChunkCount; ++c) {
        ULONG cbytes = g_VirtioGpu.FbChunkPages[c] << PAGE_SHIFT;
        if (cbytes > rem_bytes) cbytes = rem_bytes;
        attach_cmd.entries[c].addr   = g_VirtioGpu.FbChunkPhys[c];
        attach_cmd.entries[c].length = (uint32_t)cbytes;
        rem_bytes -= cbytes;
    }
    uint32_t attach_len = (uint32_t)(sizeof(VIRTIO_GPU_CTRL_HDR) + 8U +
                                     g_VirtioGpu.FbChunkCount * sizeof(VIRTIO_GPU_MEM_ENTRY));
    if (!virtio_gpu_submit_cmd(&attach_cmd, attach_len, &ok_resp, sizeof(ok_resp)) ||
        ok_resp.type != VIRTIO_GPU_RESP_OK_NODATA) {
        Hal64Puts("[VIRTIO_GPU] fail=attach_backing\n");
        virtio_gpu_cleanup();
        return STATUS_UNSUCCESSFUL;
    }

    /* 5. SET_SCANOUT (scanout 0 -> resource 1) */
    VIRTIO_GPU_SET_SCANOUT scanout_cmd;
    vgpu_zero(&scanout_cmd, sizeof(scanout_cmd));
    scanout_cmd.hdr.type    = VIRTIO_GPU_CMD_SET_SCANOUT;
    scanout_cmd.r.x         = 0U;
    scanout_cmd.r.y         = 0U;
    scanout_cmd.r.width     = (uint32_t)width;
    scanout_cmd.r.height    = (uint32_t)height;
    scanout_cmd.scanout_id  = 0U;
    scanout_cmd.resource_id = VIRTIO_GPU_RESOURCE_ID_PRIMARY;
    if (!virtio_gpu_submit_cmd(&scanout_cmd, sizeof(scanout_cmd), &ok_resp, sizeof(ok_resp)) ||
        ok_resp.type != VIRTIO_GPU_RESP_OK_NODATA) {
        virtio_gpu_cleanup();
        return STATUS_UNSUCCESSFUL;
    }

    g_VirtioGpu.Active  = TRUE;
    g_VirtioGpu.Faulted = FALSE;
    g_VirtioGpu.PciBus  = dev->Bus;
    g_VirtioGpu.PciDev  = dev->Device;
    g_VirtioGpu.PciFunc = dev->Function;
    g_VirtioGpu.Width   = width;
    g_VirtioGpu.Height  = height;

    if (out_mode) {
        out_mode->Width          = width;
        out_mode->Height         = height;
        out_mode->Bpp            = 32U;
        out_mode->PitchBytes     = width * 4U;
        out_mode->PhysBase       = (ULONG)(g_VirtioGpu.FbChunkPhys[0] & 0xFFFFFFFFULL);
        out_mode->Framebuffer    = g_VirtioGpu.FbVa;
        out_mode->HardwareBacked = TRUE;
        out_mode->Backend        = VideoBackendVirtioGpu2d;
    }

    PDRIVER_OBJECT drv = IoCreateDriver("virtio_gpu.sys");
    if (drv) {
        PDEVICE_OBJECT d = NULL;
        IoCreateDevice(drv, 0, "\\Device\\Video0", DO_DIRECT_IO, &d);
    }

    /* Initial full-frame transfer + flush */
    VirtioGpuPresentRect(0, 0, (LONG)width, (LONG)height);
    if (out_init_failed) *out_init_failed = FALSE;
    return STATUS_SUCCESS;
}

void VirtioGpuPresentRect(LONG x, LONG y, LONG w, LONG h) {
    if (!g_VirtioGpu.Active || g_VirtioGpu.Faulted || w <= 0 || h <= 0) {
        return;
    }
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x >= (LONG)g_VirtioGpu.Width || y >= (LONG)g_VirtioGpu.Height) return;
    if (x + w > (LONG)g_VirtioGpu.Width)  w = (LONG)g_VirtioGpu.Width - x;
    if (y + h > (LONG)g_VirtioGpu.Height) h = (LONG)g_VirtioGpu.Height - y;
    if (w <= 0 || h <= 0) return;

    VIRTIO_GPU_TRANSFER_TO_HOST_2D xfer;
    VIRTIO_GPU_CTRL_HDR ok_resp;
    vgpu_zero(&xfer, sizeof(xfer));
    xfer.hdr.type    = VIRTIO_GPU_CMD_TRANSFER_TO_HOST_2D;
    xfer.r.x         = (uint32_t)x;
    xfer.r.y         = (uint32_t)y;
    xfer.r.width     = (uint32_t)w;
    xfer.r.height    = (uint32_t)h;
    xfer.offset      = ((uint64_t)(uint32_t)y * (uint64_t)g_VirtioGpu.Width + (uint64_t)(uint32_t)x) * 4ULL;
    xfer.resource_id = VIRTIO_GPU_RESOURCE_ID_PRIMARY;
    if (!virtio_gpu_submit_cmd(&xfer, sizeof(xfer), &ok_resp, sizeof(ok_resp)) ||
        ok_resp.type != VIRTIO_GPU_RESP_OK_NODATA) {
        g_VirtioGpu.Faulted = TRUE;
        return;
    }
    g_VirtioGpu.TransferCount++;

    VIRTIO_GPU_RESOURCE_FLUSH flush;
    vgpu_zero(&flush, sizeof(flush));
    flush.hdr.type    = VIRTIO_GPU_CMD_RESOURCE_FLUSH;
    flush.r.x         = (uint32_t)x;
    flush.r.y         = (uint32_t)y;
    flush.r.width     = (uint32_t)w;
    flush.r.height    = (uint32_t)h;
    flush.resource_id = VIRTIO_GPU_RESOURCE_ID_PRIMARY;
    if (!virtio_gpu_submit_cmd(&flush, sizeof(flush), &ok_resp, sizeof(ok_resp)) ||
        ok_resp.type != VIRTIO_GPU_RESP_OK_NODATA) {
        g_VirtioGpu.Faulted = TRUE;
        return;
    }
    g_VirtioGpu.FlushCount++;
}

void VirtioGpuGetPciLocation(uint8_t *out_bus, uint8_t *out_dev, uint8_t *out_func) {
    if (out_bus)  *out_bus  = g_VirtioGpu.PciBus;
    if (out_dev)  *out_dev  = g_VirtioGpu.PciDev;
    if (out_func) *out_func = g_VirtioGpu.PciFunc;
}
NTSTATUS VirtioGpuSetMode(ULONG width, ULONG height, PVIDEO_MODE_INFO out_mode) {
    if (!g_VirtioGpu.Active || !out_mode) return STATUS_UNSUCCESSFUL;
    for (ULONG q = 0; q < g_VirtioGpu.FbPages; ++q) {
        Mm64UnmapPage(VIDEO_FB_VA_BASE + ((uint64_t)q << PAGE_SHIFT));
    }
    virtio_gpu_cleanup();
    BOOLEAN failed = FALSE;
    return VirtioGpuInitialize(width, height, out_mode, &failed);
}

#else
/* Host unit-testable helper exports & i386 stub */
BOOLEAN VirtioGpuParseCapsForTest(const PCI_DEVICE_INFO *dev,
                                  uint8_t *out_common_bar, uint32_t *out_common_off,
                                  uint8_t *out_notify_bar, uint32_t *out_notify_off,
                                  uint32_t *out_notify_mult) {
    VIRTIO_GPU_CAPS caps;
    if (!virtio_gpu_parse_caps(dev, &caps)) return FALSE;
    if (out_common_bar)  *out_common_bar  = caps.Common.Bar;
    if (out_common_off)  *out_common_off  = caps.Common.Offset;
    if (out_notify_bar)  *out_notify_bar  = caps.Notify.Bar;
    if (out_notify_off)  *out_notify_off  = caps.Notify.Offset;
    if (out_notify_mult) *out_notify_mult = caps.NotifyOffMultiplier;
    return TRUE;
}

NTSTATUS VirtioGpuInitialize(ULONG width, ULONG height, PVIDEO_MODE_INFO out_mode, BOOLEAN *out_init_failed) {
    UNUSED(width); UNUSED(height); UNUSED(out_mode);
    if (out_init_failed) *out_init_failed = FALSE;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

void VirtioGpuPresentRect(LONG x, LONG y, LONG w, LONG h) {
    UNUSED(x); UNUSED(y); UNUSED(w); UNUSED(h);
}

void VirtioGpuGetPciLocation(uint8_t *out_bus, uint8_t *out_dev, uint8_t *out_func) {
    if (out_bus)  *out_bus  = 0;
    if (out_dev)  *out_dev  = 0;
    if (out_func) *out_func = 0;
}

NTSTATUS VirtioGpuSetMode(ULONG width, ULONG height, PVIDEO_MODE_INFO out_mode) {
    UNUSED(width); UNUSED(height); UNUSED(out_mode);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
#endif
