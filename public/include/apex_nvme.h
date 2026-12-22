#ifndef APEX_NVME_H
#define APEX_NVME_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 63: NVM Express (NVMe 1.4) Storage Driver
 * Registers detected NVMe namespaces (nvme0..N) into apex_blk
 * (APEX_BLK_BUS_NVME) using polling queues over 64-bit BAR0 MMIO.
 * ============================================================================ */

#define APEX_NVME_MAX_DISKS 4U

typedef struct _APEX_NVME_DISK_SUMMARY {
    uint32_t Nsid;
    uint32_t SectorSize;
    uint64_t SectorCount;
    char     Name[16];
    char     Model[41];
} APEX_NVME_DISK_SUMMARY;

NTSTATUS NvmeDriverEntry(void);
BOOLEAN  NvmeIsControllerPresent(void);
uint32_t NvmeGetDiskCount(void);
NTSTATUS NvmeGetDiskSummary(uint32_t index, APEX_NVME_DISK_SUMMARY *out_sum);
void     NvmeDumpInfo(void);

#endif /* APEX_NVME_H */
