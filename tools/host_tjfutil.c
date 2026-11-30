#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apex_tjflib.h"

static int run_self_test(void) {
    uint8_t rec[TJF_MFT_RECORD_SIZE];
    TjflibInitMftRecord(rec, 1U, 1U, 10ULL);

    const char *label = "APEX_TJF_ROOT";
    if (!TjflibAppendResidentAttr(rec, TJF_ATTR_FILE_NAME, label, (uint32_t)strlen(label))) {
        fprintf(stderr, "[HOST_TJFUTIL] FAIL: AppendResidentAttr\n");
        return 1;
    }

    rec[510]  = 0xAA; rec[511]  = 0xBB;
    rec[1022] = 0xCC; rec[1023] = 0xDD;

    if (!TjflibApplyUsaFixup(rec, 0x1234U) ||
        !TjflibVerifyAndRestoreUsa(rec) ||
        rec[510] != 0xAA || rec[1023] != 0xDD) {
        fprintf(stderr, "[HOST_TJFUTIL] FAIL: USA fixup/restore\n");
        return 1;
    }

    TjflibApplyUsaFixup(rec, 0x1235U);
    rec[1022] = 0x00;
    if (TjflibVerifyAndRestoreUsa(rec)) {
        fprintf(stderr, "[HOST_TJFUTIL] FAIL: torn write not detected\n");
        return 1;
    }

    TJF_LOG_RECORD logs[5] = {
        { 1ULL, 1U, TjfLogBegin,  5U, 0U,   0U   },
        { 2ULL, 1U, TjfLogUpdate, 5U, 100U, 555U },
        { 3ULL, 1U, TjfLogCommit, 5U, 0U,   0U   },
        { 4ULL, 2U, TjfLogBegin,  6U, 0U,   0U   },
        { 5ULL, 2U, TjfLogUpdate, 6U, 200U, 999U }
    };
    uint32_t mft_state[TJFLIB_MFT_TABLE_SLOTS];
    memset(mft_state, 0, sizeof(mft_state));
    mft_state[5] = 100U;
    mft_state[6] = 999U;
    TjflibAriesRecover(logs, 5U, mft_state);

    if (mft_state[5] != 555U || mft_state[6] != 200U) {
        fprintf(stderr, "[HOST_TJFUTIL] FAIL: ARIES WAL recovery\n");
        return 1;
    }

    printf("[HOST_TJFUTIL] Self-test PASS (USA fixup, torn-write detect, ARIES WAL)\n");
    return 0;
}

static int format_volume(const char *out_path) {
    const uint32_t mft_count = 10U;
    size_t payload_len = (size_t)mft_count * TJF_MFT_RECORD_SIZE;
    uint8_t *payload = (uint8_t *)calloc(1, payload_len);
    if (!payload) return 1;

    static const char *const kMetaNames[10] = {
        "$MFT", "$MFTMirr", "$LogFile", "$Volume", "$AttrDef",
        ".", "$Bitmap", "$Boot", "$BadClus", "$Secure"
    };

    for (uint32_t i = 0; i < mft_count; ++i) {
        uint8_t *rec = payload + ((size_t)i * TJF_MFT_RECORD_SIZE);
        uint16_t flags = (i == TJF_MFT_INDEX_ROOT) ? 3U : 1U;
        TjflibInitMftRecord(rec, flags, 1U, (uint64_t)(i + 1U));
        TjflibAppendResidentAttr(rec, TJF_ATTR_FILE_NAME, kMetaNames[i], (uint32_t)strlen(kMetaNames[i]));
        if (!TjflibApplyUsaFixup(rec, (uint16_t)(0x1000U + i))) {
            free(payload);
            return 1;
        }
    }

    TJF_VOLUME_HEADER hdr;
    hdr.Signature      = TJFLIB_VOLUME_SIGNATURE;
    hdr.Version        = TJFLIB_VOLUME_VERSION;
    hdr.BytesPerSector = TJF_SECTOR_SIZE;
    hdr.MftRecordSize  = TJF_MFT_RECORD_SIZE;
    hdr.MftRecordCount = mft_count;
    hdr.CheckSum       = TjflibComputeVolumeChecksum(payload, payload_len);

    FILE *fout = fopen(out_path, "wb");
    if (!fout) {
        fprintf(stderr, "[HOST_TJFUTIL] Failed to open '%s'\n", out_path);
        free(payload);
        return 1;
    }
    fwrite(&hdr, 1, sizeof(hdr), fout);
    fwrite(payload, 1, payload_len, fout);
    fclose(fout);

    printf("[HOST_TJFUTIL] Formatted TJF metadata volume '%s' (%u MFT records, checksum=0x%08X)\n",
           out_path, mft_count, hdr.CheckSum);
    free(payload);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--self-test") == 0) {
        return run_self_test();
    }
    if (argc == 3 && strcmp(argv[1], "--format") == 0) {
        return format_volume(argv[2]);
    }
    fprintf(stderr, "Usage:\n  %s --self-test\n  %s --format <output.tjf>\n", argv[0], argv[0]);
    return 1;
}
