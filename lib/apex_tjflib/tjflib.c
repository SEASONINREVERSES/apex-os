#include "apex_tjflib.h"

void TjflibInitMftRecord(uint8_t record[TJF_MFT_RECORD_SIZE],
                         uint16_t flags,
                         uint16_t seq_num,
                         uint64_t lsn) {
    for (ULONG i = 0; i < TJF_MFT_RECORD_SIZE; ++i) {
        record[i] = 0;
    }
    TJF_MFT_RECORD_HEADER *hdr = (TJF_MFT_RECORD_HEADER *)record;
    hdr->Signature       = TJF_FILE_SIGNATURE;
    hdr->UsaOffset       = 48U;
    hdr->UsaCount        = 3U;
    hdr->LogSeqNumber    = lsn;
    hdr->SequenceNumber  = seq_num;
    hdr->HardLinkCount   = 1U;
    hdr->FirstAttrOffset = 64U;
    hdr->Flags           = flags;
    hdr->UsedSize        = 64U + 4U; /* Header + end marker */
    hdr->AllocatedSize   = TJF_MFT_RECORD_SIZE;
    hdr->BaseRecordRef   = 0;
    hdr->NextAttrId      = 1U;

    uint32_t *end_marker = (uint32_t *)(record + hdr->FirstAttrOffset);
    *end_marker = TJF_ATTR_END;
}

BOOLEAN TjflibAppendResidentAttr(uint8_t record[TJF_MFT_RECORD_SIZE],
                                 uint32_t attr_type,
                                 const void *payload,
                                 uint32_t payload_len) {
    TJF_MFT_RECORD_HEADER *hdr = (TJF_MFT_RECORD_HEADER *)record;
    if (hdr->Signature != TJF_FILE_SIGNATURE) return FALSE;

    uint32_t attr_hdr_len = (uint32_t)sizeof(TJF_ATTR_HEADER);
    uint32_t rec_len = (attr_hdr_len + payload_len + 7U) & ~7U;

    /* Locate end marker starting from FirstAttrOffset */
    uint32_t off = hdr->FirstAttrOffset;
    while (off + 4U <= TJF_MFT_RECORD_SIZE - 4U) {
        uint32_t cur_type = *(const uint32_t *)(record + off);
        if (cur_type == TJF_ATTR_END) break;
        const TJF_ATTR_HEADER *cur = (const TJF_ATTR_HEADER *)(record + off);
        if (cur->RecordLength < attr_hdr_len || off + cur->RecordLength > TJF_MFT_RECORD_SIZE - 4U) {
            return FALSE;
        }
        off += cur->RecordLength;
    }

    /* Reserve final 2 bytes of sector 1 for USA tail plus 4-byte end marker */
    if (off + rec_len + 4U > TJF_MFT_RECORD_SIZE - 2U) {
        return FALSE;
    }

    TJF_ATTR_HEADER *attr = (TJF_ATTR_HEADER *)(record + off);
    attr->Type         = attr_type;
    attr->RecordLength = rec_len;
    attr->NonResident  = 0;
    attr->NameLength   = 0;
    attr->NameOffset   = 0;
    attr->Flags        = 0;
    attr->AttrId       = hdr->NextAttrId++;
    attr->ValueLength  = payload_len;
    attr->ValueOffset  = (uint16_t)attr_hdr_len;
    attr->IndexedFlag  = 0;

    if (payload && payload_len > 0) {
        const uint8_t *src = (const uint8_t *)payload;
        uint8_t *dst = record + off + attr_hdr_len;
        for (uint32_t i = 0; i < payload_len; ++i) dst[i] = src[i];
    }

    uint32_t *next_end = (uint32_t *)(record + off + rec_len);
    *next_end = TJF_ATTR_END;
    hdr->UsedSize = off + rec_len + 4U;
    return TRUE;
}

BOOLEAN TjflibApplyUsaFixup(uint8_t record[TJF_MFT_RECORD_SIZE], uint16_t usn) {
    TJF_MFT_RECORD_HEADER *hdr = (TJF_MFT_RECORD_HEADER *)record;
    if (hdr->Signature != TJF_FILE_SIGNATURE || hdr->UsaCount != 3U) {
        return FALSE;
    }
    if ((ULONG)hdr->UsaOffset + (ULONG)hdr->UsaCount * 2U > TJF_SECTOR_SIZE - 2U) {
        return FALSE;
    }

    uint16_t *usa = (uint16_t *)(record + hdr->UsaOffset);
    usa[0] = usn;

    for (ULONG sec = 0; sec < 2U; ++sec) {
        uint16_t *tail = (uint16_t *)(record + ((sec + 1U) * TJF_SECTOR_SIZE) - 2U);
        usa[1U + sec] = *tail;
        *tail         = usn;
    }
    return TRUE;
}

BOOLEAN TjflibVerifyAndRestoreUsa(uint8_t record[TJF_MFT_RECORD_SIZE]) {
    TJF_MFT_RECORD_HEADER *hdr = (TJF_MFT_RECORD_HEADER *)record;
    if (hdr->Signature != TJF_FILE_SIGNATURE || hdr->UsaCount != 3U) {
        return FALSE;
    }
    if ((ULONG)hdr->UsaOffset + (ULONG)hdr->UsaCount * 2U > TJF_SECTOR_SIZE - 2U) {
        return FALSE;
    }

    uint16_t *usa = (uint16_t *)(record + hdr->UsaOffset);
    uint16_t expected_usn = usa[0];

    for (ULONG sec = 0; sec < 2U; ++sec) {
        uint16_t *tail = (uint16_t *)(record + ((sec + 1U) * TJF_SECTOR_SIZE) - 2U);
        if (*tail != expected_usn) {
            return FALSE;
        }
        *tail = usa[1U + sec];
    }
    return TRUE;
}

void TjflibAriesRecover(const TJF_LOG_RECORD *log_records,
                        ULONG log_count,
                        uint32_t mft_state[TJFLIB_MFT_TABLE_SLOTS]) {
    BOOLEAN committed[TJFLIB_MAX_TX_SLOTS];
    for (ULONG i = 0; i < TJFLIB_MAX_TX_SLOTS; ++i) {
        committed[i] = FALSE;
    }

    /* Phase 1 (Analysis): identify committed transactions */
    for (ULONG i = 0; i < log_count; ++i) {
        if (log_records[i].Op == TjfLogCommit && log_records[i].TxId < TJFLIB_MAX_TX_SLOTS) {
            committed[log_records[i].TxId] = TRUE;
        }
    }

    /* Phase 2 (Redo): replay all logged updates forward */
    for (ULONG i = 0; i < log_count; ++i) {
        if (log_records[i].Op == TjfLogUpdate && log_records[i].MftIndex < TJFLIB_MFT_TABLE_SLOTS) {
            mft_state[log_records[i].MftIndex] = log_records[i].RedoVal;
        }
    }

    /* Phase 3 (Undo): roll back uncommitted transactions backward */
    for (LONG i = (LONG)log_count - 1; i >= 0; --i) {
        if (log_records[i].Op == TjfLogUpdate &&
            log_records[i].TxId < TJFLIB_MAX_TX_SLOTS &&
            !committed[log_records[i].TxId] &&
            log_records[i].MftIndex < TJFLIB_MFT_TABLE_SLOTS) {
            mft_state[log_records[i].MftIndex] = log_records[i].UndoVal;
        }
    }
}

uint32_t TjflibComputeVolumeChecksum(const uint8_t *payload, SIZE_T payload_len) {
    uint32_t sum = 0;
    for (SIZE_T i = 0; i < payload_len; ++i) {
        sum = (sum * 33U) ^ (uint32_t)payload[i];
    }
    return sum;
}
