#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_eventlog.h"
#include "apex_tjf.h"
#include "apex_tjflib.h"

#define TJF_MAX_LOG_RECORDS 32U

static TJF_LOG_RECORD g_LogFile[TJF_MAX_LOG_RECORDS];
static ULONG          g_LogCount = 0;
static uint64_t       g_NextLsn  = 1;
static uint32_t       g_MftSimState[TJFLIB_MFT_TABLE_SLOTS];

/* Stamp Update Sequence Array (USA) for torn-write detection (Contract Section 18.1) */
BOOLEAN TjfApplyUsaFixup(uint8_t record[TJF_MFT_RECORD_SIZE], uint16_t usn) {
    return TjflibApplyUsaFixup(record, usn);
}

/* Verify sector tails match header USN and restore original bytes (Contract Section 18.1) */
BOOLEAN TjfVerifyAndRestoreUsa(uint8_t record[TJF_MFT_RECORD_SIZE]) {
    return TjflibVerifyAndRestoreUsa(record);
}

static void log_append(ULONG tx_id, TJF_LOG_OP op, ULONG mft_idx, uint32_t undo_v, uint32_t redo_v) {
    if (g_LogCount >= TJF_MAX_LOG_RECORDS) return;
    g_LogFile[g_LogCount].Lsn      = g_NextLsn++;
    g_LogFile[g_LogCount].TxId     = tx_id;
    g_LogFile[g_LogCount].Op       = op;
    g_LogFile[g_LogCount].MftIndex = mft_idx;
    g_LogFile[g_LogCount].UndoVal  = undo_v;
    g_LogFile[g_LogCount].RedoVal  = redo_v;
    g_LogCount++;
}

NTSTATUS TjfDriverEntry(void) {
    g_LogCount = 0;
    g_NextLsn  = 1;
    for (ULONG i = 0; i < TJFLIB_MFT_TABLE_SLOTS; ++i) g_MftSimState[i] = 0;

    PDRIVER_OBJECT drv = IoCreateDriver("tjf.sys");
    if (drv) {
        PDEVICE_OBJECT dev = NULL;
        IoCreateDevice(drv, 0, "\\Device\\TjfVolume0", DO_BUFFERED_IO, &dev);
    }
    EventLogWrite(7036U, EventInfo, "tjf", "Transactional Journaling Filesystem driver initialized.");
    return STATUS_SUCCESS;
}

void TjfRunSelfTest(void) {
    HalDisplayString("[TJF] Running Section 18 MFT USA Torn-Write & ARIES WAL Self-Test...\n");

    /* 1. Build a 1024-byte MFT record via shared apex_tjflib */
    uint8_t mft_rec[TJF_MFT_RECORD_SIZE];
    TjflibInitMftRecord(mft_rec, 1U, 1U, 1ULL);

    /* Place sentinel bytes at sector 0 and sector 1 tails */
    mft_rec[510]  = 0xAA; mft_rec[511]  = 0xBB;
    mft_rec[1022] = 0xCC; mft_rec[1023] = 0xDD;

    TjfApplyUsaFixup(mft_rec, 0x1234U);
    BOOLEAN valid_ok = TjfVerifyAndRestoreUsa(mft_rec) &&
                       mft_rec[510] == 0xAA && mft_rec[1023] == 0xDD;

    /* Simulate power-loss torn write on sector 1 tail */
    TjfApplyUsaFixup(mft_rec, 0x1235U);
    mft_rec[1022] = 0x00;
    BOOLEAN torn_caught = !TjfVerifyAndRestoreUsa(mft_rec);

    /* 2. Test ARIES 3-phase Redo/Undo recovery via shared apex_tjflib */
    g_LogCount = 0;
    g_MftSimState[5] = 100;
    g_MftSimState[6] = 200;

    /* Tx 1: Committed update to MFT[5] (100 -> 555) */
    log_append(1, TjfLogBegin,  5, 0,   0);
    log_append(1, TjfLogUpdate, 5, 100, 555);
    log_append(1, TjfLogCommit, 5, 0,   0);

    /* Tx 2: Uncommitted (crashed!) update to MFT[6] (200 -> 999) */
    log_append(2, TjfLogBegin,  6, 0,   0);
    log_append(2, TjfLogUpdate, 6, 200, 999);

    /* Simulate crash & run 3-phase recovery */
    g_MftSimState[5] = 100;
    g_MftSimState[6] = 999;
    TjflibAriesRecover(g_LogFile, g_LogCount, g_MftSimState);
    BOOLEAN wal_ok = (g_MftSimState[5] == 555U && g_MftSimState[6] == 200U);

    HalDisplayString("  [TJF] MFT USA fixup & restore       : ");
    HalDisplayString(valid_ok ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [TJF] Torn-write corruption detect  : ");
    HalDisplayString(torn_caught ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [TJF] ARIES Redo/Undo WAL recovery  : ");
    HalDisplayString(wal_ok ? "PASS\n" : "FAIL\n");
}
