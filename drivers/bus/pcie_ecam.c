/* ============================================================================
 * Apex OS Milestone 63 — ACPI MCFG / PCIe ECAM & MSI-X Core Affinity
 * Original MIT C11 implementation.
 * ============================================================================ */

#include "apex_types.h"
#include "apex_pcie.h"

#ifndef APEX_HOST_BUILD
#include "apex_hal.h"
#include "apex_mm.h"
#include "apex_tjf.h"
#include "arch/amd64/apex_arch64.h"

typedef struct __attribute__((packed)) _ACPI_RSDP_V1 {
    char     Signature[8];
    uint8_t  Checksum;
    char     OemId[6];
    uint8_t  Revision;
    uint32_t RsdtAddress;
} ACPI_RSDP_V1;

typedef struct __attribute__((packed)) _ACPI_RSDP_V2 {
    ACPI_RSDP_V1 V1;
    uint32_t     Length;
    uint64_t     XsdtAddress;
    uint8_t      ExtendedChecksum;
    uint8_t      Reserved[3];
} ACPI_RSDP_V2;

typedef struct __attribute__((packed)) _ACPI_SDT_HEADER {
    char     Signature[4];
    uint32_t Length;
    uint8_t  Revision;
    uint8_t  Checksum;
    char     OemId[6];
    char     OemTableId[8];
    uint32_t OemRevision;
    uint32_t CreatorId;
    uint32_t CreatorRevision;
} ACPI_SDT_HEADER;

typedef struct __attribute__((packed)) _ACPI_MCFG_ALLOC {
    uint64_t BaseAddress;
    uint16_t SegmentGroup;
    uint8_t  StartBus;
    uint8_t  EndBus;
    uint32_t Reserved;
} ACPI_MCFG_ALLOC;

#define ECAM_CACHE_SLOTS 16U

typedef struct _ECAM_PAGE_CACHE {
    BOOLEAN           Valid;
    uint64_t          PhysPage;
    volatile uint8_t *VaPage;
} ECAM_PAGE_CACHE;

static APEX_PCIE_ECAM_SEGMENT g_EcamSegs[APEX_PCIE_MAX_SEGMENTS];
static uint32_t               g_EcamSegCount = 0U;
static BOOLEAN                g_EcamPresent  = FALSE;
static ECAM_PAGE_CACHE        g_EcamCache[ECAM_CACHE_SLOTS];
static uint32_t               g_EcamNextSlot = 0U;

static inline uint8_t *phys_to_va(uint64_t phys) {
    return (uint8_t *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + phys);
}

static BOOLEAN sig_match(const char *a, const char *b, SIZE_T n) {
    for (SIZE_T i = 0U; i < n; ++i) {
        if (a[i] != b[i]) return FALSE;
    }
    return TRUE;
}

static uint8_t acpi_sum(const uint8_t *p, SIZE_T n) {
    uint8_t s = 0U;
    for (SIZE_T i = 0U; i < n; ++i) s = (uint8_t)(s + p[i]);
    return s;
}

static uint64_t find_rsdp_phys(void) {
    uint64_t known = AcpiGetRsdpAddr();
    if (known != 0ULL) return known;

    /* Scan EBDA first 1 KiB */
    uint16_t ebda_seg = *(volatile uint16_t *)phys_to_va(0x40EULL);
    uint64_t ebda_phys = ((uint64_t)ebda_seg) << 4;
    if (ebda_phys >= 0x80000ULL && ebda_phys < 0xA0000ULL) {
        for (uint64_t off = 0ULL; off < 1024ULL; off += 16ULL) {
            const uint8_t *p = phys_to_va(ebda_phys + off);
            if (sig_match((const char *)p, "RSD PTR ", 8U) && acpi_sum(p, 20U) == 0U) {
                return ebda_phys + off;
            }
        }
    }

    /* Scan BIOS ROM area 0xE0000..0xFFFFF */
    for (uint64_t phys = 0xE0000ULL; phys < 0x100000ULL; phys += 16ULL) {
        const uint8_t *p = phys_to_va(phys);
        if (sig_match((const char *)p, "RSD PTR ", 8U) && acpi_sum(p, 20U) == 0U) {
            return phys;
        }
    }
    return 0ULL;
}

static void parse_mcfg(uint64_t mcfg_phys) {
    const ACPI_SDT_HEADER *hdr = (const ACPI_SDT_HEADER *)phys_to_va(mcfg_phys);
    if (hdr->Length < sizeof(ACPI_SDT_HEADER) + 8U) return;
    if (!sig_match(hdr->Signature, "MCFG", 4U)) return;

    uint32_t body_len = hdr->Length - (uint32_t)sizeof(ACPI_SDT_HEADER) - 8U;
    uint32_t entries  = body_len / (uint32_t)sizeof(ACPI_MCFG_ALLOC);
    const ACPI_MCFG_ALLOC *allocs = (const ACPI_MCFG_ALLOC *)(
        phys_to_va(mcfg_phys) + sizeof(ACPI_SDT_HEADER) + 8U);

    for (uint32_t i = 0U; i < entries && g_EcamSegCount < APEX_PCIE_MAX_SEGMENTS; ++i) {
        if (allocs[i].BaseAddress == 0ULL) continue;
        APEX_PCIE_ECAM_SEGMENT *dst = &g_EcamSegs[g_EcamSegCount++];
        dst->BaseAddress  = allocs[i].BaseAddress;
        dst->SegmentGroup = allocs[i].SegmentGroup;
        dst->StartBus     = allocs[i].StartBus;
        dst->EndBus       = allocs[i].EndBus;
        dst->Valid        = 1U;
    }
}

static uint64_t g_Mb2AcpiRootPhys = 0ULL;
static uint8_t  g_Mb2AcpiRev      = 0U;

void PcieEcamSetAcpiRoot(uint64_t rsdt_or_xsdt_phys, uint8_t acpi_rev) {
    g_Mb2AcpiRootPhys = rsdt_or_xsdt_phys;
    g_Mb2AcpiRev      = acpi_rev;
}

static void scan_xsdt(uint64_t xsdt_phys) {
    if (xsdt_phys == 0ULL || xsdt_phys >= 0x100000000ULL) return;
    const ACPI_SDT_HEADER *xsdt = (const ACPI_SDT_HEADER *)phys_to_va(xsdt_phys);
    if (!sig_match(xsdt->Signature, "XSDT", 4U) || xsdt->Length < sizeof(ACPI_SDT_HEADER)) return;
    uint32_t cnt = (xsdt->Length - (uint32_t)sizeof(ACPI_SDT_HEADER)) / 8U;
    const uint64_t *ptrs = (const uint64_t *)(phys_to_va(xsdt_phys) + sizeof(ACPI_SDT_HEADER));
    for (uint32_t i = 0U; i < cnt; ++i) {
        if (ptrs[i] != 0ULL && ptrs[i] < 0x100000000ULL) {
            const ACPI_SDT_HEADER *t = (const ACPI_SDT_HEADER *)phys_to_va(ptrs[i]);
            if (sig_match(t->Signature, "MCFG", 4U)) {
                parse_mcfg(ptrs[i]);
            }
        }
    }
}

static void scan_rsdt(uint64_t rsdt_phys) {
    if (rsdt_phys == 0ULL || rsdt_phys >= 0x100000000ULL) return;
    const ACPI_SDT_HEADER *rsdt = (const ACPI_SDT_HEADER *)phys_to_va(rsdt_phys);
    if (!sig_match(rsdt->Signature, "RSDT", 4U) || rsdt->Length < sizeof(ACPI_SDT_HEADER)) return;
    uint32_t cnt = (rsdt->Length - (uint32_t)sizeof(ACPI_SDT_HEADER)) / 4U;
    const uint32_t *ptrs = (const uint32_t *)(phys_to_va(rsdt_phys) + sizeof(ACPI_SDT_HEADER));
    for (uint32_t i = 0U; i < cnt; ++i) {
        if (ptrs[i] != 0U) {
            const ACPI_SDT_HEADER *t = (const ACPI_SDT_HEADER *)phys_to_va((uint64_t)ptrs[i]);
            if (sig_match(t->Signature, "MCFG", 4U)) {
                parse_mcfg((uint64_t)ptrs[i]);
            }
        }
    }
}

NTSTATUS PcieEcamInitialize(void) {
    g_EcamSegCount = 0U;
    g_EcamPresent  = FALSE;
    for (uint32_t i = 0U; i < ECAM_CACHE_SLOTS; ++i) {
        g_EcamCache[i].Valid    = FALSE;
        g_EcamCache[i].PhysPage = 0ULL;
        g_EcamCache[i].VaPage   = NULL;
    }

    /* 1. Prefer UEFI / Multiboot2 ACPI root (XSDT/RSDT) when provided */
    if (g_Mb2AcpiRootPhys != 0ULL) {
        if (g_Mb2AcpiRev >= 2U) {
            scan_xsdt(g_Mb2AcpiRootPhys);
        }
        if (g_EcamSegCount == 0U) {
            scan_rsdt(g_Mb2AcpiRootPhys);
        }
    }

    /* 2. Fallback to Legacy BIOS EBDA / 0xE0000-0xFFFFF RSDP scan */
    if (g_EcamSegCount == 0U) {
        uint64_t rsdp_phys = find_rsdp_phys();
        if (rsdp_phys != 0ULL) {
            const ACPI_RSDP_V1 *rsdp1 = (const ACPI_RSDP_V1 *)phys_to_va(rsdp_phys);
            if (rsdp1->Revision >= 2U) {
                const ACPI_RSDP_V2 *rsdp2 = (const ACPI_RSDP_V2 *)rsdp1;
                scan_xsdt(rsdp2->XsdtAddress);
            }
            if (g_EcamSegCount == 0U && rsdp1->RsdtAddress != 0U) {
                scan_rsdt((uint64_t)rsdp1->RsdtAddress);
            }
        }
    }

    if (g_EcamSegCount == 0U) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    g_EcamPresent = TRUE;
    HalDisplayString("[PCIE] MCFG segments=");
    HalPrintDec(g_EcamSegCount);
    HalDisplayString(" seg0_base=");
    HalPrintHex((ULONG)g_EcamSegs[0].BaseAddress);
    HalDisplayString(" buses=");
    HalPrintDec(g_EcamSegs[0].StartBus);
    HalDisplayString("-");
    HalPrintDec(g_EcamSegs[0].EndBus);
    HalDisplayString("\n");
    return STATUS_SUCCESS;
}

static volatile uint8_t *ecam_map_func_page(uint8_t bus, uint8_t dev, uint8_t func) {
    if (!g_EcamPresent) return NULL;
    uint64_t seg_base = 0ULL;
    for (uint32_t i = 0U; i < g_EcamSegCount; ++i) {
        if (bus >= g_EcamSegs[i].StartBus && bus <= g_EcamSegs[i].EndBus) {
            seg_base = g_EcamSegs[i].BaseAddress;
            break;
        }
    }
    if (seg_base == 0ULL) return NULL;

    uint64_t phys_page = seg_base
                       + ((uint64_t)bus << 20)
                       + ((uint64_t)dev << 15)
                       + ((uint64_t)func << 12);

    for (uint32_t i = 0U; i < ECAM_CACHE_SLOTS; ++i) {
        if (g_EcamCache[i].Valid && g_EcamCache[i].PhysPage == phys_page) {
            return g_EcamCache[i].VaPage;
        }
    }

    volatile uint8_t *va = (volatile uint8_t *)MmMapIoSpace(phys_page, PAGE_SIZE, MmNonCached);
    if (!va) return NULL;

    uint32_t slot = g_EcamNextSlot % ECAM_CACHE_SLOTS;
    g_EcamNextSlot++;
    if (g_EcamCache[slot].Valid && g_EcamCache[slot].VaPage) {
        MmUnmapIoSpace((PVOID)g_EcamCache[slot].VaPage, PAGE_SIZE);
    }
    g_EcamCache[slot].Valid    = TRUE;
    g_EcamCache[slot].PhysPage = phys_page;
    g_EcamCache[slot].VaPage   = va;
    return va;
}

uint32_t PcieReadConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset) {
    volatile uint8_t *page = ecam_map_func_page(bus, dev, func);
    if (page && offset <= 4092U) {
        return *(volatile uint32_t *)(page + (offset & 0xFFCU));
    }
    if (offset < 256U) {
        return PciReadConfig32(bus, dev, func, (uint8_t)offset);
    }
    return 0xFFFFFFFFU;
}

void PcieWriteConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset, uint32_t val) {
    volatile uint8_t *page = ecam_map_func_page(bus, dev, func);
    if (page && offset <= 4092U) {
        *(volatile uint32_t *)(page + (offset & 0xFFCU)) = val;
        return;
    }
    if (offset < 256U) {
        PciWriteConfig32(bus, dev, func, (uint8_t)offset, val);
    }
}

uint16_t PcieFindCapability(const PCI_DEVICE_INFO *dev, uint8_t cap_id) {
    if (!dev) return 0U;
    uint32_t status = PcieReadConfig32(dev->Bus, dev->Device, dev->Function, 0x04U) >> 16;
    if ((status & (1U << 4)) == 0U) return 0U;

    uint8_t ptr = (uint8_t)(PcieReadConfig32(dev->Bus, dev->Device, dev->Function, 0x34U) & 0xFCU);
    for (uint32_t guard = 0U; guard < 48U && ptr >= 0x40U; ++guard) {
        uint32_t val = PcieReadConfig32(dev->Bus, dev->Device, dev->Function, ptr);
        if ((val & 0xFFU) == cap_id) {
            return ptr;
        }
        ptr = (uint8_t)((val >> 8) & 0xFCU);
    }
    return 0U;
}

uint32_t PcieGetCurrentApicId(void) {
    uint32_t eax = 1U, ebx = 0U, ecx = 0U, edx = 0U;
    __asm__ __volatile__("cpuid"
                         : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    return (ebx >> 24) & 0xFFU;
}

NTSTATUS PcieConfigureMsixAffinity(const PCI_DEVICE_INFO *dev,
                                   uint16_t entry_index,
                                   uint8_t vector,
                                   uint32_t target_apic_id,
                                   BOOLEAN enable,
                                   uint16_t *out_table_size) {
    if (out_table_size) *out_table_size = 0U;
    if (!dev) return STATUS_INVALID_PARAMETER;

    uint16_t cap_off = PcieFindCapability(dev, 0x11U); /* MSI-X capability ID */
    if (cap_off == 0U) return STATUS_OBJECT_NAME_NOT_FOUND;

    uint32_t cap_dw0 = PcieReadConfig32(dev->Bus, dev->Device, dev->Function, cap_off);
    uint16_t msg_ctrl = (uint16_t)(cap_dw0 >> 16);
    uint16_t table_size = (uint16_t)((msg_ctrl & 0x07FFU) + 1U);
    if (out_table_size) *out_table_size = table_size;
    if (entry_index >= table_size) return STATUS_INVALID_PARAMETER;

    uint32_t tbl_info = PcieReadConfig32(dev->Bus, dev->Device, dev->Function, (uint16_t)(cap_off + 4U));
    uint8_t  bir      = (uint8_t)(tbl_info & 0x07U);
    uint32_t tbl_off  = tbl_info & ~0x07U;

    if (bir >= 6U || !dev->Bars[bir].Present || dev->Bars[bir].IsIo) {
        return STATUS_DEVICE_BUSY;
    }

    uint64_t tbl_phys = dev->Bars[bir].BaseAddress + (uint64_t)tbl_off;
    SIZE_T   tbl_span = (SIZE_T)table_size * 16U;
    volatile uint32_t *tbl = (volatile uint32_t *)MmMapIoSpace(tbl_phys, tbl_span, MmNonCached);
    if (!tbl) return STATUS_INSUFFICIENT_RESOURCES;

    uint32_t base = (uint32_t)entry_index * 4U;
    /* Route MSI-X directly to the initiating CPU core's Local APIC ID */
    uint32_t msg_addr_lo = 0xFEE00000U | ((target_apic_id & 0xFFU) << 12);
    tbl[base + 0U] = msg_addr_lo;
    tbl[base + 1U] = 0U;
    tbl[base + 2U] = (uint32_t)vector;
    tbl[base + 3U] = enable ? 0U : 1U; /* bit 0 = Vector Mask */
    MmUnmapIoSpace((PVOID)tbl, tbl_span);

    /* Keep function-level mask when polling (enable==FALSE) */
    uint16_t new_ctrl = msg_ctrl;
    if (enable) {
        new_ctrl |= (uint16_t)(1U << 15);
        new_ctrl &= (uint16_t)~(1U << 14);
    } else {
        new_ctrl |= (uint16_t)(1U << 14);
    }
    PcieWriteConfig32(dev->Bus, dev->Device, dev->Function, cap_off,
                      (cap_dw0 & 0xFFFFU) | ((uint32_t)new_ctrl << 16));
    return STATUS_SUCCESS;
}

BOOLEAN PcieEcamIsPresent(void) { return g_EcamPresent; }
uint32_t PcieEcamGetSegmentCount(void) { return g_EcamSegCount; }

NTSTATUS PcieEcamGetSegment(uint32_t index, APEX_PCIE_ECAM_SEGMENT *out_seg) {
    if (!out_seg || index >= g_EcamSegCount) return STATUS_INVALID_PARAMETER;
    *out_seg = g_EcamSegs[index];
    return STATUS_SUCCESS;
}

void PcieDumpMcfgInfo(void) {
    if (!g_EcamPresent) {
        HalDisplayString("PCIE MCFG: not present (using legacy 0xCF8/0xCFC).\n");
        return;
    }
    HalDisplayString("PCIE MCFG segments=");
    HalPrintDec(g_EcamSegCount);
    HalDisplayString(" apic_id=");
    HalPrintDec(PcieGetCurrentApicId());
    HalDisplayString("\n");
    for (uint32_t i = 0U; i < g_EcamSegCount; ++i) {
        HalDisplayString("  seg=");
        HalPrintDec(g_EcamSegs[i].SegmentGroup);
        HalDisplayString(" base=");
        HalPrintHex((ULONG)g_EcamSegs[i].BaseAddress);
        HalDisplayString(" buses=");
        HalPrintDec(g_EcamSegs[i].StartBus);
        HalDisplayString("-");
        HalPrintDec(g_EcamSegs[i].EndBus);
        HalDisplayString("\n");
    }
}

#else /* APEX_HOST_BUILD */
NTSTATUS PcieEcamInitialize(void) { return STATUS_OBJECT_NAME_NOT_FOUND; }
BOOLEAN  PcieEcamIsPresent(void) { return FALSE; }
uint32_t PcieEcamGetSegmentCount(void) { return 0U; }
NTSTATUS PcieEcamGetSegment(uint32_t index, APEX_PCIE_ECAM_SEGMENT *out_seg) {
    UNUSED(index); UNUSED(out_seg);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
uint32_t PcieReadConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset) {
    UNUSED(bus); UNUSED(dev); UNUSED(func); UNUSED(offset);
    return 0xFFFFFFFFU;
}
void PcieWriteConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset, uint32_t val) {
    UNUSED(bus); UNUSED(dev); UNUSED(func); UNUSED(offset); UNUSED(val);
}
uint16_t PcieFindCapability(const PCI_DEVICE_INFO *dev, uint8_t cap_id) {
    UNUSED(dev); UNUSED(cap_id);
    return 0U;
}
uint32_t PcieGetCurrentApicId(void) { return 0U; }
NTSTATUS PcieConfigureMsixAffinity(const PCI_DEVICE_INFO *dev, uint16_t entry_index,
                                   uint8_t vector, uint32_t target_apic_id,
                                   BOOLEAN enable, uint16_t *out_table_size) {
    UNUSED(dev); UNUSED(entry_index); UNUSED(vector); UNUSED(target_apic_id);
    UNUSED(enable); UNUSED(out_table_size);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
void PcieDumpMcfgInfo(void) {}
#endif
