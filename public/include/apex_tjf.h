#ifndef APEX_TJF_H
#define APEX_TJF_H

#include "apex_types.h"

#define TJF_FILE_SIGNATURE      0x454C4946U /* "FILE" */
#define TJF_MFT_RECORD_SIZE     1024U
#define TJF_SECTOR_SIZE         512U

/* Reserved MFT Metadata Indices (Contract Section 18.1) */
#define TJF_MFT_INDEX_MFT       0U
#define TJF_MFT_INDEX_MFTMIRR   1U
#define TJF_MFT_INDEX_LOGFILE   2U
#define TJF_MFT_INDEX_VOLUME    3U
#define TJF_MFT_INDEX_ROOT      5U
#define TJF_MFT_INDEX_BITMAP    6U
#define TJF_MFT_INDEX_SECURE    9U

/* Attribute Type Codes (Contract Section 18.2) */
#define TJF_ATTR_STD_INFO       0x10U
#define TJF_ATTR_FILE_NAME      0x30U
#define TJF_ATTR_DATA           0x80U
#define TJF_ATTR_END            0xFFFFFFFFU

typedef struct __attribute__((packed)) _TJF_MFT_RECORD_HEADER {
    uint32_t Signature;       /* "FILE" */
    uint16_t UsaOffset;       /* Offset to Update Sequence Array */
    uint16_t UsaCount;        /* 1 (USN) + number of 512-byte sectors (2) = 3 */
    uint64_t LogSeqNumber;    /* LSN of last $LogFile record modifying this MFT record */
    uint16_t SequenceNumber;
    uint16_t HardLinkCount;
    uint16_t FirstAttrOffset;
    uint16_t Flags;           /* 0x01 = InUse, 0x02 = Directory */
    uint32_t UsedSize;
    uint32_t AllocatedSize;
    uint64_t BaseRecordRef;
    uint16_t NextAttrId;
} TJF_MFT_RECORD_HEADER;

typedef struct __attribute__((packed)) _TJF_ATTR_HEADER {
    uint32_t Type;
    uint32_t RecordLength;
    uint8_t  NonResident;
    uint8_t  NameLength;
    uint16_t NameOffset;
    uint16_t Flags;
    uint16_t AttrId;
    uint32_t ValueLength;
    uint16_t ValueOffset;
    uint16_t IndexedFlag;
} TJF_ATTR_HEADER;

/* Write-Ahead Log ($LogFile) Record (Contract Section 18.3) */
typedef enum _TJF_LOG_OP {
    TjfLogBegin  = 1,
    TjfLogUpdate = 2,
    TjfLogCommit = 3
} TJF_LOG_OP;

typedef struct _TJF_LOG_RECORD {
    uint64_t   Lsn;
    ULONG      TxId;
    TJF_LOG_OP Op;
    ULONG      MftIndex;
    uint32_t   UndoVal;
    uint32_t   RedoVal;
} TJF_LOG_RECORD;

NTSTATUS TjfDriverEntry(void);
BOOLEAN  TjfApplyUsaFixup(uint8_t record[TJF_MFT_RECORD_SIZE], uint16_t usn);
BOOLEAN  TjfVerifyAndRestoreUsa(uint8_t record[TJF_MFT_RECORD_SIZE]);
void     TjfRunSelfTest(void);

/* Two-Stage Setup & ACPI Power */
void     SetupRunStage1DryRun(void);
void __attribute__((noreturn)) AcpiShutdownSystem(void);
void AcpiRegisterRsdp(uint64_t rsdp_addr, uint8_t revision, PCSTR oem_id);
uint8_t AcpiGetRsdpRevision(void);
uint64_t AcpiGetRsdpAddr(void);
PCSTR AcpiGetRsdpOemId(void);
void __attribute__((noreturn)) AcpiRebootSystem(void);

#endif /* APEX_TJF_H */
