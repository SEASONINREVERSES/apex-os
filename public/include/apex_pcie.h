#ifndef APEX_PCIE_H
#define APEX_PCIE_H

#include "apex_types.h"
#include "apex_drv.h"

/* ============================================================================
 * Apex OS Milestone 63: ACPI MCFG / PCIe ECAM & MSI-X Affinity Support
 * ============================================================================ */

#define APEX_PCIE_MAX_SEGMENTS 4U

typedef struct _APEX_PCIE_ECAM_SEGMENT {
    uint64_t BaseAddress;
    uint16_t SegmentGroup;
    uint8_t  StartBus;
    uint8_t  EndBus;
    uint8_t  Valid;
} APEX_PCIE_ECAM_SEGMENT;

void     PcieEcamSetAcpiRoot(uint64_t rsdt_or_xsdt_phys, uint8_t acpi_rev);
NTSTATUS PcieEcamInitialize(void);
BOOLEAN  PcieEcamIsPresent(void);
uint32_t PcieEcamGetSegmentCount(void);
NTSTATUS PcieEcamGetSegment(uint32_t index, APEX_PCIE_ECAM_SEGMENT *out_seg);

uint32_t PcieReadConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset);
void     PcieWriteConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t offset, uint32_t val);

uint16_t PcieFindCapability(const PCI_DEVICE_INFO *dev, uint8_t cap_id);
uint32_t PcieGetCurrentApicId(void);

/* Configure MSI-X capability vector entry routed to target_apic_id for
 * initiating-CPU-core cache locality (masked if enable==FALSE). */
NTSTATUS PcieConfigureMsixAffinity(const PCI_DEVICE_INFO *dev,
                                   uint16_t entry_index,
                                   uint8_t vector,
                                   uint32_t target_apic_id,
                                   BOOLEAN enable,
                                   uint16_t *out_table_size);

void PcieDumpMcfgInfo(void);

#endif /* APEX_PCIE_H */
