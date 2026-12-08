#include "apex_types.h"
#include "apex_hal.h"
#include "apex_drv.h"

#define PCI_CONFIG_ADDRESS 0x0CF8U
#define PCI_CONFIG_DATA    0x0CFCU

static PCI_DEVICE_INFO   g_PciDevices[PCI_MAX_DEVICES];
static ULONG             g_PciDeviceCount = 0;
static PCI_CFG_READ32_FN  g_CfgRead32     = NULL;
static PCI_CFG_WRITE32_FN g_CfgWrite32    = NULL;

#if !defined(APEX_HOST_BUILD)
static inline void pci_outl(uint16_t port, uint32_t val) {
    __asm__ __volatile__ ("outl %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint32_t pci_inl(uint16_t port) {
    uint32_t val;
    __asm__ __volatile__ ("inl %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static uint32_t hw_pci_read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off) {
    uint32_t addr = 0x80000000U |
                    ((uint32_t)bus << 16) |
                    ((uint32_t)dev << 11) |
                    ((uint32_t)func << 8) |
                    (uint32_t)(off & 0xFCU);
    pci_outl(PCI_CONFIG_ADDRESS, addr);
    return pci_inl(PCI_CONFIG_DATA);
}

static void hw_pci_write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off, uint32_t val) {
    uint32_t addr = 0x80000000U |
                    ((uint32_t)bus << 16) |
                    ((uint32_t)dev << 11) |
                    ((uint32_t)func << 8) |
                    (uint32_t)(off & 0xFCU);
    pci_outl(PCI_CONFIG_ADDRESS, addr);
    pci_outl(PCI_CONFIG_DATA, val);
}
#else
static uint32_t hw_pci_read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off) {
    UNUSED(bus); UNUSED(dev); UNUSED(func); UNUSED(off);
    return 0xFFFFFFFFU;
}
static void hw_pci_write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off, uint32_t val) {
    UNUSED(bus); UNUSED(dev); UNUSED(func); UNUSED(off); UNUSED(val);
}
#endif

void PciSetConfigOps(PCI_CFG_READ32_FN rd, PCI_CFG_WRITE32_FN wr) {
    g_CfgRead32  = rd;
    g_CfgWrite32 = wr;
}

uint32_t PciReadConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off) {
    return g_CfgRead32 ? g_CfgRead32(bus, dev, func, off) : hw_pci_read32(bus, dev, func, off);
}

void PciWriteConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off, uint32_t val) {
    if (g_CfgWrite32) g_CfgWrite32(bus, dev, func, off, val);
    else              hw_pci_write32(bus, dev, func, off, val);
}

static void add_cm_resource(CM_RESOURCE_LIST *list, UCHAR type, uint64_t start, uint64_t len, USHORT flags) {
    if (!list || list->Count >= CM_MAX_RESOURCES) return;
    CM_PARTIAL_RESOURCE_DESCRIPTOR *d = &list->Descriptors[list->Count++];
    d->Type             = type;
    d->ShareDisposition = 1;
    d->Flags            = flags;
    d->Start            = start;
    d->Length           = len;
}

static void probe_function(uint8_t bus, uint8_t dev, uint8_t func) {
    if (g_PciDeviceCount >= PCI_MAX_DEVICES) return;
    uint32_t id = PciReadConfig32(bus, dev, func, 0x00);
    if (id == 0xFFFFFFFFU || (id & 0xFFFFU) == 0xFFFFU || (id & 0xFFFFU) == 0x0000U) {
        return;
    }

    PCI_DEVICE_INFO *info = &g_PciDevices[g_PciDeviceCount++];
    uint8_t *raw = (uint8_t *)info;
    for (SIZE_T i = 0; i < sizeof(*info); ++i) raw[i] = 0;

    uint32_t cls = PciReadConfig32(bus, dev, func, 0x08);
    uint32_t hdr = PciReadConfig32(bus, dev, func, 0x0C);
    uint32_t irq = PciReadConfig32(bus, dev, func, 0x3C);

    info->Bus        = bus;
    info->Device     = dev;
    info->Function   = func;
    info->VendorId   = (uint16_t)(id & 0xFFFFU);
    info->DeviceId   = (uint16_t)((id >> 16) & 0xFFFFU);
    info->RevisionId = (uint8_t)(cls & 0xFFU);
    info->ProgIf     = (uint8_t)((cls >> 8) & 0xFFU);
    info->Subclass   = (uint8_t)((cls >> 16) & 0xFFU);
    info->ClassCode  = (uint8_t)((cls >> 24) & 0xFFU);
    info->HeaderType = (uint8_t)((hdr >> 16) & 0x7FU);
    info->IrqLine    = (uint8_t)(irq & 0xFFU);
    info->IrqPin     = (uint8_t)((irq >> 8) & 0xFFU);

    ULONG num_bars = (info->HeaderType == 0x00U) ? 6U : ((info->HeaderType == 0x01U) ? 2U : 0U);
    /* Temporarily disable I/O & Memory decode while probing BAR sizes on non-VGA/non-host devices?
     * Keep command register intact for QEMU host/VGA safety and restore original BAR value immediately. */
    for (ULONG b = 0; b < num_bars; ++b) {
        uint8_t off = (uint8_t)(0x10U + b * 4U);
        uint32_t orig_lo = PciReadConfig32(bus, dev, func, off);
        if (orig_lo == 0U || orig_lo == 0xFFFFFFFFU) {
            continue;
        }

        if (orig_lo & 0x01U) {
            /* I/O Space BAR */
            PciWriteConfig32(bus, dev, func, off, 0xFFFFFFFFU);
            uint32_t mask_lo = PciReadConfig32(bus, dev, func, off);
            PciWriteConfig32(bus, dev, func, off, orig_lo);
            uint32_t masked = mask_lo & ~0x03U;
            uint64_t size = (masked != 0U) ? (uint64_t)((~masked) + 1U) : 0ULL;
            if (size == 0ULL) continue;

            info->Bars[b].Present     = TRUE;
            info->Bars[b].IsIo        = TRUE;
            info->Bars[b].Is64Bit     = FALSE;
            info->Bars[b].BaseAddress = (uint64_t)(orig_lo & ~0x03U);
            info->Bars[b].Size        = size;
            add_cm_resource(&info->Resources, CmResourceTypePort,
                            info->Bars[b].BaseAddress, size, 0);
        } else {
            /* Memory Space BAR (32-bit or 64-bit) */
            uint8_t mem_type = (uint8_t)((orig_lo >> 1) & 0x03U);
            BOOLEAN is64 = (BOOLEAN)(mem_type == 0x02U && (b + 1U) < num_bars);
            uint32_t orig_hi = is64 ? PciReadConfig32(bus, dev, func, (uint8_t)(off + 4U)) : 0U;

            PciWriteConfig32(bus, dev, func, off, 0xFFFFFFFFU);
            uint32_t mask_lo = PciReadConfig32(bus, dev, func, off);
            PciWriteConfig32(bus, dev, func, off, orig_lo);

            uint64_t size = 0;
            if (is64) {
                PciWriteConfig32(bus, dev, func, (uint8_t)(off + 4U), 0xFFFFFFFFU);
                uint32_t mask_hi = PciReadConfig32(bus, dev, func, (uint8_t)(off + 4U));
                PciWriteConfig32(bus, dev, func, (uint8_t)(off + 4U), orig_hi);
                uint64_t full_mask = ((uint64_t)mask_hi << 32) | (uint64_t)(mask_lo & ~0x0FU);
                if (full_mask != 0ULL) {
                    size = (~full_mask) + 1ULL;
                }
            } else {
                uint32_t masked = mask_lo & ~0x0FU;
                if (masked != 0U) {
                    size = (uint64_t)((~masked) + 1U);
                }
            }
            if (size == 0ULL) {
                if (is64) b++;
                continue;
            }

            uint64_t base = ((uint64_t)orig_hi << 32) | (uint64_t)(orig_lo & ~0x0FU);
            info->Bars[b].Present      = TRUE;
            info->Bars[b].IsIo         = FALSE;
            info->Bars[b].Is64Bit      = is64;
            info->Bars[b].Prefetchable = (BOOLEAN)((orig_lo & 0x08U) != 0U);
            info->Bars[b].BaseAddress  = base;
            info->Bars[b].Size         = size;
            add_cm_resource(&info->Resources, CmResourceTypeMemory, base, size,
                            info->Bars[b].Prefetchable ? 1U : 0U);
            if (is64) {
                b++; /* Skip upper 32-bit BAR slot */
            }
        }
    }

    if (info->IrqPin != 0U && info->IrqLine < 16U) {
        add_cm_resource(&info->Resources, CmResourceTypeInterrupt,
                        (uint64_t)info->IrqLine, 1ULL, (USHORT)info->IrqPin);
    }
}

static void scan_bus(uint8_t bus) {
    for (uint8_t dev = 0; dev < 32U; ++dev) {
        uint32_t id = PciReadConfig32(bus, dev, 0, 0x00);
        if (id == 0xFFFFFFFFU || (id & 0xFFFFU) == 0xFFFFU) {
            continue;
        }
        probe_function(bus, dev, 0);
        uint32_t hdr = PciReadConfig32(bus, dev, 0, 0x0C);
        uint8_t htype = (uint8_t)((hdr >> 16) & 0xFFU);
        if (htype & 0x80U) {
            for (uint8_t func = 1; func < 8U; ++func) {
                probe_function(bus, dev, func);
            }
        }
        /* Recurse through PCI-to-PCI bridges (Class 0x06, Subclass 0x04) */
        uint32_t cls = PciReadConfig32(bus, dev, 0, 0x08);
        if (((cls >> 24) & 0xFFU) == 0x06U && ((cls >> 16) & 0xFFU) == 0x04U) {
            uint8_t sec_bus = (uint8_t)((PciReadConfig32(bus, dev, 0, 0x18) >> 8) & 0xFFU);
            if (sec_bus > bus) {
                scan_bus(sec_bus);
            }
        }
    }
}

ULONG PciEnumerateBus(void) {
    g_PciDeviceCount = 0;
    scan_bus(0);
    return g_PciDeviceCount;
}

ULONG PciGetDeviceCount(void) {
    return g_PciDeviceCount;
}

const PCI_DEVICE_INFO *PciGetDevice(ULONG index) {
    if (index >= g_PciDeviceCount) return NULL;
    return &g_PciDevices[index];
}

const PCI_DEVICE_INFO *PciFindDeviceById(uint16_t vendor_id, uint16_t device_id) {
    for (ULONG i = 0; i < g_PciDeviceCount; ++i) {
        if (g_PciDevices[i].VendorId == vendor_id &&
            g_PciDevices[i].DeviceId == device_id) {
            return &g_PciDevices[i];
        }
    }
    return NULL;
}

const PCI_DEVICE_INFO *PciFindDeviceByClass(uint8_t class_code, uint8_t subclass) {
    for (ULONG i = 0; i < g_PciDeviceCount; ++i) {
        if (g_PciDevices[i].ClassCode == class_code &&
            g_PciDevices[i].Subclass == subclass) {
            return &g_PciDevices[i];
        }
    }
    return NULL;
}

void PciEnableBusMaster(const PCI_DEVICE_INFO *dev) {
    if (!dev) return;
    uint32_t cmd = PciReadConfig32(dev->Bus, dev->Device, dev->Function, 0x04);
    /* Enable I/O space (bit 0), Memory space (bit 1), Bus Master (bit 2) */
    PciWriteConfig32(dev->Bus, dev->Device, dev->Function, 0x04, cmd | 0x07U);
}

void PciDumpDevices(void) {
    HalDisplayString("[PCI] Enumerated ");
    HalPrintDec(g_PciDeviceCount);
    HalDisplayString(" device(s):\n");
    for (ULONG i = 0; i < g_PciDeviceCount; ++i) {
        const PCI_DEVICE_INFO *d = &g_PciDevices[i];
        HalDisplayString("  [PCI] ");
        HalPrintDec(d->Bus); HalPutChar(':');
        HalPrintDec(d->Device); HalPutChar('.');
        HalPrintDec(d->Function);
        HalDisplayString(" VID="); HalPrintHex(d->VendorId);
        HalDisplayString(" DID="); HalPrintHex(d->DeviceId);
        HalDisplayString(" CLS="); HalPrintHex(((ULONG)d->ClassCode << 8) | d->Subclass);
        HalDisplayString(" IRQ="); HalPrintDec(d->IrqLine);
        HalDisplayString(" RES="); HalPrintDec(d->Resources.Count);
        HalDisplayString("\n");
    }
}
