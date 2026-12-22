#ifndef APEX_AHCI_H
#define APEX_AHCI_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 62: SATA / AHCI 1.3.1 Host Bus Adapter Driver
 * Registers detected SATA disks (ahci0..N) into apex_blk (APEX_BLK_BUS_AHCI)
 * and provides Harddisk0\Partition1 fallback when booting on Q35/AHCI-only
 * machines without legacy IDE controllers.
 * ============================================================================ */

#define APEX_AHCI_MAX_DISKS 8U

typedef struct _APEX_AHCI_DISK_SUMMARY {
    uint32_t PortIndex;
    uint64_t SectorCount;
    uint32_t SectorSize;
    char     Name[16];
    char     Model[41];
} APEX_AHCI_DISK_SUMMARY;

NTSTATUS AhciDriverEntry(void);
BOOLEAN  AhciIsControllerPresent(void);
uint32_t AhciGetDiskCount(void);
NTSTATUS AhciGetDiskSummary(uint32_t index, APEX_AHCI_DISK_SUMMARY *out_sum);
void     AhciDumpInfo(void);

#endif /* APEX_AHCI_H */
