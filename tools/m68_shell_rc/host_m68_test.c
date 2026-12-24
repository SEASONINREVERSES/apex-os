/* ============================================================================
 * Paragon OS Milestone 68 — Host ASan/UBSan + WinSE 500-Cycle Stress/Soak Suite
 *
 * Verifies:
 *   1. Winlogon crash-only respawn (0 / 0xC000013A -> STOP; 1x/2x crash ->
 *      RESPAWN_SHELL; 3x crash -> FALLBACK_CMD \APEX\CMD.EXE) + teardown
 *   2. Swappable Shell= (\APEX\WO8QT.EXE) + LastKnownGood (LKG) rollback
 *   3. Lucovsky SEH dispatcher: CONTINUE_EXECUTION, CONTINUE_SEARCH,
 *      EXECUTE_HANDLER (filter before unwind), nested try/finally
 *      AbnormalTermination(), 1st-chance & 2nd-chance debugger notifications
 *   4. Out-of-process crash capture with trashed RSP, 128 KiB 'MDMP' header
 *      with watchdog disabled, and NMI all-CPU dump trigger
 *   5. WinSE deterministic seeded 500-cycle concurrent stress/soak verifying
 *      zero GDI handle / DIB / window leaks across shell crash & respawn cycles
 * ============================================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "apex_m67.h"
#include "apex_m68.h"

/* --- SEH test state --- */
static int g_dbg_first_chance = 0;
static int g_dbg_second_chance = 0;
static int g_finally_calls = 0;
static int g_finally_abnormal_true = 0;
static int g_filter_saw_before_unwind = 0;

static BOOLEAN test_debugger(const M68_EXCEPTION_RECORD *rec, M68_CONTEXT *ctx, BOOLEAN second_chance) {
    (void)rec; (void)ctx;
    if (second_chance) g_dbg_second_chance++;
    else g_dbg_first_chance++;
    return FALSE;
}

static int32_t filter_continue_exec(const M68_EXCEPTION_RECORD *rec, M68_CONTEXT *ctx, void *user_ctx) {
    (void)rec;
    int *fixed = (int *)user_ctx;
    *fixed = 1;
    ctx->Rax = 0x12345678ULL;
    return M68_EXCEPTION_CONTINUE_EXECUTION;
}

static int32_t filter_continue_search(const M68_EXCEPTION_RECORD *rec, M68_CONTEXT *ctx, void *user_ctx) {
    (void)rec; (void)ctx; (void)user_ctx;
    /* Must run BEFORE any finally block unwinds! */
    if (g_finally_calls == 0) g_filter_saw_before_unwind = 1;
    return M68_EXCEPTION_CONTINUE_SEARCH;
}

static int32_t filter_execute_handler(const M68_EXCEPTION_RECORD *rec, M68_CONTEXT *ctx, void *user_ctx) {
    (void)rec; (void)ctx; (void)user_ctx;
    if (g_finally_calls == 0) g_filter_saw_before_unwind++;
    return M68_EXCEPTION_EXECUTE_HANDLER;
}

static void test_finally(BOOLEAN abnormal, void *user_ctx) {
    (void)user_ctx;
    g_finally_calls++;
    if (abnormal) g_finally_abnormal_true++;
}

static void test_winlogon_policy_and_lkg(void) {
    M67Initialize(1024, 768);
    M68Initialize();

    char path[M68_SHELL_PATH_MAX];
    M68WinlogonGetShellPath(path, sizeof(path));
    assert(strcmp(path, "\\APEX\\PARAGONDESK.EXE") == 0);

    /* Clean exit 0 -> STOP */
    uint32_t act = 99U;
    char next[M68_SHELL_PATH_MAX];
    assert(M68WinlogonOnShellExit(100U, 0U, &act, next, sizeof(next)) == STATUS_SUCCESS);
    assert(act == M68_ACTION_STOP);

    /* Ctrl-C exit 0xC000013A -> STOP */
    assert(M68WinlogonOnShellExit(101U, (uint32_t)STATUS_CONTROL_C_EXIT, &act, next, sizeof(next)) == STATUS_SUCCESS);
    assert(act == M68_ACTION_STOP);

    /* Allocate GDI + Window resources for shell PID 200 and crash it -> must cleanup + respawn */
    uint64_t hobj = 0, hwnd = 0;
    assert(Gdi67CreateObject(200U, M67_GDI_OBJ_DC, &hobj) == STATUS_SUCCESS);
    M67_WND_CREATE_REQ wreq;
    memset(&wreq, 0, sizeof(wreq));
    wreq.Width = 1024; wreq.Height = 40;
    assert(User67CreateWindow(200U, 1U, &wreq, &hwnd) == STATUS_SUCCESS);

    assert(M68WinlogonOnShellExit(200U, (uint32_t)STATUS_ACCESS_VIOLATION, &act, next, sizeof(next)) == STATUS_SUCCESS);
    assert(act == M68_ACTION_RESPAWN_SHELL);
    assert(strcmp(next, "\\APEX\\PARAGONDESK.EXE") == 0);

    M67_WIN32K_STATS m67st;
    M67GetStats(&m67st);
    assert(m67st.ActiveGdiHandles == 0U && m67st.ActiveWindows == 0U);

    /* Crash 2 -> RESPAWN_SHELL; Crash 3 -> FALLBACK_CMD */
    assert(M68WinlogonOnShellExit(201U, (uint32_t)STATUS_ACCESS_VIOLATION, &act, next, sizeof(next)) == STATUS_SUCCESS);
    assert(act == M68_ACTION_RESPAWN_SHELL);
    assert(M68WinlogonOnShellExit(202U, (uint32_t)STATUS_ACCESS_VIOLATION, &act, next, sizeof(next)) == STATUS_SUCCESS);
    assert(act == M68_ACTION_FALLBACK_CMD);
    assert(strcmp(next, "\\APEX\\CMD.EXE") == 0);

    /* Swappable Shell= (\APEX\WO8QT.EXE) uncommitted + LKG rollback -> \APEX\PARAGONDESK.EXE */
    assert(M68WinlogonSetShellPath("\\APEX\\WO8QT.EXE", FALSE) == STATUS_SUCCESS);
    M68WinlogonGetShellPath(path, sizeof(path));
    assert(strcmp(path, "\\APEX\\WO8QT.EXE") == 0);
    assert(M68WinlogonRollbackIfNeeded() == TRUE);
    M68WinlogonGetShellPath(path, sizeof(path));
    assert(strcmp(path, "\\APEX\\PARAGONDESK.EXE") == 0);

    /* Mark boot good */
    M68WinlogonMarkBootSuccess();
    M68_SUPERVISOR_STATS st;
    M68GetStats(&st);
    assert(st.BootOk == 1U);
    assert(st.LkgRollbacks >= 1U);
    assert(st.RespawnTotal == 2U);
    assert(st.FallbackTotal == 1U);
    assert(st.CleanExitTotal == 2U);
    printf("[HOST_M68] Winlogon policy & LKG rollback: PASS\n");
}

static void test_lucovsky_seh_and_crash_capture(void) {
    M68Initialize();
    M68SehSetDebugger(test_debugger);

    /* 1. CONTINUE_EXECUTION (-1): does NOT unwind finally */
    g_dbg_first_chance = g_dbg_second_chance = 0;
    g_finally_calls = g_finally_abnormal_true = 0;
    int fixed = 0;
    M68SehResetFrames();
    assert(M68SehPushFinallyFrame(test_finally, NULL) == STATUS_SUCCESS);
    assert(M68SehPushExceptFrame(filter_continue_exec, &fixed, 10U) == STATUS_SUCCESS);

    M68_EXCEPTION_RECORD rec;
    M68_CONTEXT ctx;
    memset(&rec, 0, sizeof(rec));
    memset(&ctx, 0, sizeof(ctx));
    rec.ExceptionCode = (uint32_t)STATUS_ACCESS_VIOLATION;
    ctx.Rip = 0x140001000ULL;
    ctx.Rsp = 0x00007FF00000ULL;
    uint32_t hid = 0U;
    int32_t disp = M68SehDispatchException(&rec, &ctx, 300U, "SEH_CONT", &hid);
    assert(disp == M68_EXCEPTION_CONTINUE_EXECUTION);
    assert(fixed == 1 && ctx.Rax == 0x12345678ULL);
    assert(g_dbg_first_chance == 1 && g_dbg_second_chance == 0);
    assert(g_finally_calls == 0);

    /* 2. Nested CONTINUE_SEARCH (0) -> outer EXECUTE_HANDLER (1):
     *    Filters run BEFORE unwind; nested try/finally runs with AbnormalTermination=TRUE */
    g_dbg_first_chance = g_dbg_second_chance = 0;
    g_finally_calls = g_finally_abnormal_true = 0;
    g_filter_saw_before_unwind = 0;
    M68SehResetFrames();
    assert(M68SehPushExceptFrame(filter_execute_handler, NULL, 42U) == STATUS_SUCCESS);
    assert(M68SehPushFinallyFrame(test_finally, NULL) == STATUS_SUCCESS);
    assert(M68SehPushExceptFrame(filter_continue_search, NULL, 99U) == STATUS_SUCCESS);
    assert(M68SehPushFinallyFrame(test_finally, NULL) == STATUS_SUCCESS);

    hid = 0U;
    disp = M68SehDispatchException(&rec, &ctx, 301U, "SEH_UNWIND", &hid);
    assert(disp == M68_EXCEPTION_EXECUTE_HANDLER);
    assert(hid == 42U);
    assert(g_filter_saw_before_unwind == 2); /* Both filters ran BEFORE finally unwind! */
    assert(g_finally_calls == 2 && g_finally_abnormal_true == 2);
    assert(g_dbg_first_chance == 1 && g_dbg_second_chance == 0);

    /* 3. Unhandled exception -> 2nd-chance debugger + out-of-process crash capture */
    g_dbg_first_chance = g_dbg_second_chance = 0;
    M68SehResetFrames();
    rec.ExceptionCode = (uint32_t)STATUS_STACK_OVERFLOW;
    ctx.Rsp = 0x0000000000000007ULL; /* Trashed RSP */
    ctx.Cr2 = 0x0000000000000042ULL;
    disp = M68SehDispatchException(&rec, &ctx, 302U, "STACK_TRASH.EXE", &hid);
    assert(disp == M68_EXCEPTION_CONTINUE_SEARCH);
    assert(g_dbg_first_chance == 1 && g_dbg_second_chance == 1);

    /* 4. Direct out-of-process crash capture with trashed stack + 128 KiB 'MDMP' header + NMI */
    M68CrashCollectOutOfProcess(303U, "TRASHED_APP.EXE", &rec, &ctx, NULL, 0U, TRUE);
    M68_CRASH_RECORD cr;
    memset(&cr, 0, sizeof(cr));
    assert(M68CrashGetLatest(&cr) == TRUE);
    assert(cr.Pid == 303U && cr.StackTrashed == 1U && cr.MinidumpReady == 1U);
    assert(cr.Record.ExceptionCode == (uint32_t)STATUS_STACK_OVERFLOW);

    M68_MINIDUMP_HDR mdmp;
    M68CrashBuildMinidumpHeader(&cr, 4U, &mdmp);
    assert(mdmp.Signature == M68_MINIDUMP_SIGNATURE);
    assert(mdmp.DumpBytes == M68_MINIDUMP_SIZE_BYTES);
    assert(mdmp.DirectExtent == 1U);
    assert(mdmp.WatchdogOff == 1U);
    assert(mdmp.CpuCount == 4U);
    assert(mdmp.Pid == 303U);
    assert(mdmp.FaultCr2 == 0x42ULL);

    M68TriggerNmiAllCpuDump(4U);
    M68_SUPERVISOR_STATS st;
    M68GetStats(&st);
    assert(st.NmiDumpsTriggered == 1U && st.OutOfProcCrashes >= 2U);
    printf("[HOST_M68] Lucovsky SEH, stack-trash capture, 128 KiB MDMP & NMI: PASS\n");
}

static uint64_t xorshift64(uint64_t *state) {
    uint64_t x = *state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *state = x;
    return x;
}

static void test_winse_500_cycle_soak(void) {
    M67Initialize(1280, 720);
    M68Initialize();

    uint64_t rng = 0x50415241474F4E68ULL; /* Deterministic seed */
    for (uint32_t cycle = 0U; cycle < 500U; ++cycle) {
        uint32_t pid = 1000U + (cycle % 32U);
        uint32_t n_gdi = (uint32_t)(xorshift64(&rng) % 6U) + 1U;
        uint32_t n_wnd = (uint32_t)(xorshift64(&rng) % 3U) + 1U;

        for (uint32_t i = 0U; i < n_gdi; ++i) {
            uint64_t h = 0ULL;
            assert(Gdi67CreateObject(pid, M67_GDI_OBJ_BRUSH, &h) == STATUS_SUCCESS);
        }
        uint64_t dib_h = 0ULL;
        void *bits = NULL;
        uint32_t stride = 0U;
        uint32_t out_bytes = 0U;
        assert(Gdi67CreateDibSection(pid, 16, 16, 32U, &dib_h, &bits, &stride, &out_bytes) == STATUS_SUCCESS);
        assert(bits != NULL && stride == 64U);
        ((uint32_t *)bits)[0] = 0xFF112233U;

        for (uint32_t i = 0U; i < n_wnd; ++i) {
            M67_WND_CREATE_REQ wreq;
            memset(&wreq, 0, sizeof(wreq));
            wreq.Style = M67_WS_VISIBLE;
            wreq.ExStyle = (i == 0U) ? M67_WS_EX_LAYERED : 0U;
            wreq.Width = 200; wreq.Height = 120;
            uint64_t hw = 0ULL;
            assert(User67CreateWindow(pid, 1U, &wreq, &hw) == STATUS_SUCCESS);
            if (i == 0U) {
                assert(User67SetLayeredAttributes(pid, hw, 0U, (uint8_t)(128U + (cycle & 0x7FU)), M67_LWA_ALPHA) == STATUS_SUCCESS);
            }
        }

        /* Simulate shell exit / crash teardown */
        uint32_t exit_code = ((cycle % 5U) == 0U) ? (uint32_t)STATUS_ACCESS_VIOLATION : 0U;
        uint32_t act = 0U;
        char next[M68_SHELL_PATH_MAX];
        assert(M68WinlogonOnShellExit(pid, exit_code, &act, next, sizeof(next)) == STATUS_SUCCESS);
        if ((cycle % 15U) == 14U) {
            M68WinlogonResetCrashWindow();
        }
    }

    M67_WIN32K_STATS m67st;
    M67GetStats(&m67st);
    assert(m67st.ActiveGdiHandles == 0U);
    assert(m67st.ActiveDibs == 0U);
    assert(m67st.ActiveWindows == 0U);
    printf("[HOST_M68] WinSE deterministic 500-cycle soak (zero GDI/DIB/Window leaks): PASS\n");
}

int main(void) {
    test_winlogon_policy_and_lkg();
    test_lucovsky_seh_and_crash_capture();
    test_winse_500_cycle_soak();
    printf("[HOST_M68_ALL_PASS]\n");
    return 0;
}
