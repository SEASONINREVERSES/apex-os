#ifndef APEX_TJFLIB_H
#define APEX_TJFLIB_H

#include "apex_types.h"
#include "apex_tjf.h"

#define TJFLIB_VOLUME_SIGNATURE  0x20464A54U /* "TJF " */
#define TJFLIB_VOLUME_VERSION    1U
#define TJFLIB_MFT_TABLE_SLOTS   16U
#define TJFLIB_MAX_TX_SLOTS      16U

typedef struct __attribute__((packed)) _TJF_VOLUME_HEADER {
    uint32_t Signature;       /* "TJF " */
    uint32_t Version;
    uint32_t BytesPerSector;  /* 512 */
    uint32_t MftRecordSize;   /* 1024 */
    uint32_t MftRecordCount;  /* Number of MFT records in offline image */
    uint32_t CheckSum;        /* FNV/DJB checksum of MFT payload */
} TJF_VOLUME_HEADER;

/* Canonical freestanding TJF on-disk & WAL routines (Host + Kernel) */
void     TjflibInitMftRecord(uint8_t record[TJF_MFT_RECORD_SIZE],
                             uint16_t flags,
                             uint16_t seq_num,
                             uint64_t lsn);
BOOLEAN  TjflibAppendResidentAttr(uint8_t record[TJF_MFT_RECORD_SIZE],
                                  uint32_t attr_type,
                                  const void *payload,
                                  uint32_t payload_len);
BOOLEAN  TjflibApplyUsaFixup(uint8_t record[TJF_MFT_RECORD_SIZE], uint16_t usn);
BOOLEAN  TjflibVerifyAndRestoreUsa(uint8_t record[TJF_MFT_RECORD_SIZE]);
void     TjflibAriesRecover(const TJF_LOG_RECORD *log_records,
                            ULONG log_count,
                            uint32_t mft_state[TJFLIB_MFT_TABLE_SLOTS]);
uint32_t TjflibComputeVolumeChecksum(const uint8_t *payload, SIZE_T payload_len);

#endif /* APEX_TJFLIB_H */
