#include "apex_scsi.h"

static void scsi_zero(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0U; i < n; ++i) p[i] = 0U;
}

static void scsi_wr_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFU);
    p[1] = (uint8_t)((v >> 16) & 0xFFU);
    p[2] = (uint8_t)((v >> 8) & 0xFFU);
    p[3] = (uint8_t)(v & 0xFFU);
}

static void scsi_wr_be64(uint8_t *p, uint64_t v) {
    scsi_wr_be32(p + 0, (uint32_t)(v >> 32));
    scsi_wr_be32(p + 4, (uint32_t)(v & 0xFFFFFFFFULL));
}

static uint32_t scsi_rd_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |
           (uint32_t)p[3];
}

static uint64_t scsi_rd_be64(const uint8_t *p) {
    return ((uint64_t)scsi_rd_be32(p + 0) << 32) | (uint64_t)scsi_rd_be32(p + 4);
}

static void scsi_copy_trim_ascii(char *dst, const uint8_t *src, size_t len) {
    size_t i = 0U;
    for (; i < len; ++i) {
        uint8_t ch = src[i];
        dst[i] = (ch >= 0x20U && ch <= 0x7EU) ? (char)ch : ' ';
    }
    while (i > 0U && dst[i - 1U] == ' ') --i;
    dst[i] = '\0';
}

void ScsiBuildTestUnitReady(uint8_t cdb[6]) {
    if (!cdb) return;
    scsi_zero(cdb, 6U);
    cdb[0] = SCSI_OP_TEST_UNIT_READY;
}

void ScsiBuildRequestSense(uint8_t cdb[6], uint8_t alloc_len) {
    if (!cdb) return;
    scsi_zero(cdb, 6U);
    cdb[0] = SCSI_OP_REQUEST_SENSE;
    cdb[4] = alloc_len ? alloc_len : 18U;
}

void ScsiBuildInquiry(uint8_t cdb[6], uint8_t alloc_len) {
    if (!cdb) return;
    scsi_zero(cdb, 6U);
    cdb[0] = SCSI_OP_INQUIRY;
    cdb[4] = alloc_len ? alloc_len : 36U;
}

void ScsiBuildReadCapacity10(uint8_t cdb[10]) {
    if (!cdb) return;
    scsi_zero(cdb, 10U);
    cdb[0] = SCSI_OP_READ_CAPACITY_10;
}

void ScsiBuildReadCapacity16(uint8_t cdb[16], uint32_t alloc_len) {
    if (!cdb) return;
    scsi_zero(cdb, 16U);
    cdb[0] = SCSI_OP_SERVICE_ACTION_IN;
    cdb[1] = SCSI_SA_READ_CAPACITY_16;
    scsi_wr_be32(cdb + 10, alloc_len ? alloc_len : 32U);
}

void ScsiBuildRead10(uint8_t cdb[10], uint32_t lba, uint16_t count) {
    if (!cdb) return;
    scsi_zero(cdb, 10U);
    cdb[0] = SCSI_OP_READ_10;
    scsi_wr_be32(cdb + 2, lba);
    cdb[7] = (uint8_t)((count >> 8) & 0xFFU);
    cdb[8] = (uint8_t)(count & 0xFFU);
}

void ScsiBuildRead12(uint8_t cdb[12], uint32_t lba, uint32_t count) {
    if (!cdb) return;
    scsi_zero(cdb, 12U);
    cdb[0] = SCSI_OP_READ_12;
    scsi_wr_be32(cdb + 2, lba);
    scsi_wr_be32(cdb + 6, count);
}

void ScsiBuildRead16(uint8_t cdb[16], uint64_t lba, uint32_t count) {
    if (!cdb) return;
    scsi_zero(cdb, 16U);
    cdb[0] = SCSI_OP_READ_16;
    scsi_wr_be64(cdb + 2, lba);
    scsi_wr_be32(cdb + 10, count);
}

void ScsiBuildWrite10(uint8_t cdb[10], uint32_t lba, uint16_t count) {
    if (!cdb) return;
    scsi_zero(cdb, 10U);
    cdb[0] = SCSI_OP_WRITE_10;
    scsi_wr_be32(cdb + 2, lba);
    cdb[7] = (uint8_t)((count >> 8) & 0xFFU);
    cdb[8] = (uint8_t)(count & 0xFFU);
}

void ScsiBuildWrite16(uint8_t cdb[16], uint64_t lba, uint32_t count) {
    if (!cdb) return;
    scsi_zero(cdb, 16U);
    cdb[0] = SCSI_OP_WRITE_16;
    scsi_wr_be64(cdb + 2, lba);
    scsi_wr_be32(cdb + 10, count);
}

void ScsiBuildSyncCache10(uint8_t cdb[10]) {
    if (!cdb) return;
    scsi_zero(cdb, 10U);
    cdb[0] = SCSI_OP_SYNCHRONIZE_CACHE;
}

void ScsiParseSense(const uint8_t *buf, uint32_t len, APEX_SCSI_SENSE *out) {
    if (!out) return;
    scsi_zero(out, sizeof(*out));
    if (!buf || len < 4U) return;

    uint8_t rc = (uint8_t)(buf[0] & 0x7FU);
    out->ResponseCode = rc;

    if ((rc == 0x70U || rc == 0x71U) && len >= 14U) {
        /* Fixed format sense data */
        out->SenseKey = (uint8_t)(buf[2] & 0x0FU);
        out->Asc      = buf[12];
        out->Ascq     = buf[13];
        out->Valid    = TRUE;
    } else if (rc == 0x72U || rc == 0x73U) {
        /* Descriptor format sense data */
        out->SenseKey = (uint8_t)(buf[1] & 0x0FU);
        out->Asc      = buf[2];
        out->Ascq     = buf[3];
        out->Valid    = TRUE;
    }
}

const char *ScsiSenseKeyName(uint8_t sense_key) {
    switch (sense_key & 0x0FU) {
        case SCSI_SK_NO_SENSE:        return "NO_SENSE";
        case SCSI_SK_RECOVERED_ERROR: return "RECOVERED_ERROR";
        case SCSI_SK_NOT_READY:       return "NOT_READY";
        case SCSI_SK_MEDIUM_ERROR:    return "MEDIUM_ERROR";
        case SCSI_SK_HARDWARE_ERROR:  return "HARDWARE_ERROR";
        case SCSI_SK_ILLEGAL_REQUEST: return "ILLEGAL_REQUEST";
        case SCSI_SK_UNIT_ATTENTION:  return "UNIT_ATTENTION";
        case SCSI_SK_DATA_PROTECT:    return "DATA_PROTECT";
        case SCSI_SK_ABORTED_COMMAND: return "ABORTED_COMMAND";
        default:                      return "OTHER";
    }
}

BOOLEAN ScsiParseInquiry(const uint8_t *buf, uint32_t len, APEX_SCSI_INQUIRY *out) {
    if (!buf || !out || len < 36U) return FALSE;
    scsi_zero(out, sizeof(*out));
    out->PeripheralType = (uint8_t)(buf[0] & 0x1FU);
    out->Removable      = ((buf[1] & 0x80U) != 0U) ? TRUE : FALSE;
    scsi_copy_trim_ascii(out->Vendor,   buf + 8U,  8U);
    scsi_copy_trim_ascii(out->Product,  buf + 16U, 16U);
    scsi_copy_trim_ascii(out->Revision, buf + 32U, 4U);
    return TRUE;
}

BOOLEAN ScsiParseReadCapacity10(const uint8_t buf[8], uint64_t *out_sectors,
                                uint32_t *out_sector_size, BOOLEAN *out_overflow) {
    if (!buf || !out_sectors || !out_sector_size) return FALSE;
    uint32_t last_lba = scsi_rd_be32(buf + 0U);
    uint32_t blk_sz   = scsi_rd_be32(buf + 4U);
    if (out_overflow) *out_overflow = (last_lba == 0xFFFFFFFFU) ? TRUE : FALSE;
    if (blk_sz == 0U) return FALSE;
    *out_sectors     = (uint64_t)last_lba + 1ULL;
    *out_sector_size = blk_sz;
    return TRUE;
}

BOOLEAN ScsiParseReadCapacity16(const uint8_t buf[32], uint64_t *out_sectors,
                                uint32_t *out_sector_size) {
    if (!buf || !out_sectors || !out_sector_size) return FALSE;
    uint64_t last_lba = scsi_rd_be64(buf + 0U);
    uint32_t blk_sz   = scsi_rd_be32(buf + 8U);
    if (blk_sz == 0U) return FALSE;
    *out_sectors     = last_lba + 1ULL;
    *out_sector_size = blk_sz;
    return TRUE;
}
