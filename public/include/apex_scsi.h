#ifndef APEX_SCSI_H
#define APEX_SCSI_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 64: Unified SCSI Command Layer
 * Shared CDB builders, response parsers, and sense decoder used by ATAPI,
 * USB Mass Storage (BOT), and VirtIO-SCSI.
 * ============================================================================ */

#define SCSI_OP_TEST_UNIT_READY   0x00U
#define SCSI_OP_REQUEST_SENSE     0x03U
#define SCSI_OP_INQUIRY           0x12U
#define SCSI_OP_READ_CAPACITY_10  0x25U
#define SCSI_OP_READ_10           0x28U
#define SCSI_OP_WRITE_10          0x2AU
#define SCSI_OP_SYNCHRONIZE_CACHE 0x35U
#define SCSI_OP_READ_16           0x88U
#define SCSI_OP_WRITE_16          0x8AU
#define SCSI_OP_SERVICE_ACTION_IN 0x9EU
#define SCSI_SA_READ_CAPACITY_16  0x10U
#define SCSI_OP_READ_12           0xA8U

/* SCSI Status bytes (SAM-5) */
#define SCSI_STATUS_GOOD                 0x00U
#define SCSI_STATUS_CHECK_CONDITION      0x02U
#define SCSI_STATUS_BUSY                 0x08U
#define SCSI_STATUS_TASK_SET_FULL        0x28U

/* SCSI Sense Keys (SPC-4) */
#define SCSI_SK_NO_SENSE        0x00U
#define SCSI_SK_RECOVERED_ERROR 0x01U
#define SCSI_SK_NOT_READY       0x02U
#define SCSI_SK_MEDIUM_ERROR    0x03U
#define SCSI_SK_HARDWARE_ERROR  0x04U
#define SCSI_SK_ILLEGAL_REQUEST 0x05U
#define SCSI_SK_UNIT_ATTENTION  0x06U
#define SCSI_SK_DATA_PROTECT    0x07U
#define SCSI_SK_ABORTED_COMMAND 0x0BU

typedef struct _APEX_SCSI_SENSE {
    uint8_t ResponseCode;
    uint8_t SenseKey;
    uint8_t Asc;
    uint8_t Ascq;
    BOOLEAN Valid;
} APEX_SCSI_SENSE;

typedef struct _APEX_SCSI_INQUIRY {
    uint8_t PeripheralType;
    BOOLEAN Removable;
    char    Vendor[9];
    char    Product[17];
    char    Revision[5];
} APEX_SCSI_INQUIRY;

/* CDB builders */
void ScsiBuildTestUnitReady(uint8_t cdb[6]);
void ScsiBuildRequestSense(uint8_t cdb[6], uint8_t alloc_len);
void ScsiBuildInquiry(uint8_t cdb[6], uint8_t alloc_len);
void ScsiBuildReadCapacity10(uint8_t cdb[10]);
void ScsiBuildReadCapacity16(uint8_t cdb[16], uint32_t alloc_len);
void ScsiBuildRead10(uint8_t cdb[10], uint32_t lba, uint16_t count);
void ScsiBuildRead12(uint8_t cdb[12], uint32_t lba, uint32_t count);
void ScsiBuildRead16(uint8_t cdb[16], uint64_t lba, uint32_t count);
void ScsiBuildWrite10(uint8_t cdb[10], uint32_t lba, uint16_t count);
void ScsiBuildWrite16(uint8_t cdb[16], uint64_t lba, uint32_t count);
void ScsiBuildSyncCache10(uint8_t cdb[10]);

/* Response & sense parsers */
void        ScsiParseSense(const uint8_t *buf, uint32_t len, APEX_SCSI_SENSE *out);
const char *ScsiSenseKeyName(uint8_t sense_key);
BOOLEAN     ScsiParseInquiry(const uint8_t *buf, uint32_t len, APEX_SCSI_INQUIRY *out);
BOOLEAN     ScsiParseReadCapacity10(const uint8_t buf[8], uint64_t *out_sectors, uint32_t *out_sector_size, BOOLEAN *out_overflow);
BOOLEAN     ScsiParseReadCapacity16(const uint8_t buf[32], uint64_t *out_sectors, uint32_t *out_sector_size);

#endif /* APEX_SCSI_H */
