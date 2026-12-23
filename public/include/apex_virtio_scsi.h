#ifndef APEX_VIRTIO_SCSI_H
#define APEX_VIRTIO_SCSI_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 64: VirtIO-SCSI 1.0+ PCI Driver
 * Registers attached SCSI targets (vscsi0..N) into the unified apex_blk layer
 * using shared SCSI CDB builders & sense parsing from scsi_core.c.
 * ============================================================================ */

NTSTATUS VirtioScsiDriverEntry(void);
uint32_t VirtioScsiGetDiskCount(void);
void     VirtioScsiPrintInfo(void);

#endif /* APEX_VIRTIO_SCSI_H */
