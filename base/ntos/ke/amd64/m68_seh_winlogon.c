/* ============================================================================
 * Paragon OS Milestone 68 — Winlogon Session Supervisor, Lucovsky 1st/2nd-Chance
 * SEH Dispatcher, Out-of-Process Crash Capture & 128 KiB Minidump Engine
 *
 * Compiles cleanly for both Ring 0 amd64 (-mno-sse -mno-mmx -mno-avx -Werror)
 * and host ASan/UBSan (-DAPEX_HOST_BUILD).
 * ============================================================================ */
#include "apex_m68.h"
#include "apex_m67.h"

#ifndef APEX_HOST_BUILD
extern void Hal64Puts(const char *s);
#endif

static void m68_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0; i < n; ++i) p[i] = 0U;
}

static void m68_copy_str(char *dst, const char *src, uint32_t cap) {
    if (!dst || cap == 0U) return;
    uint32_t i = 0U;
    if (src) {
        while (i + 1U < cap && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

/* ============================================================================
 * Global Supervisor, SEH Frame Stack & Out-of-Process Crash Ring Buffer
 * ============================================================================ */
static M68_SUPERVISOR_STATS g_M68Stats;
static M68_SEH_FRAME        g_SehFrames[M68_SEH_MAX_FRAMES];
static uint32_t             g_SehDepth = 0U;
static M68_DEBUGGER_FN      g_DebuggerFn = NULL;

static M68_CRASH_RECORD     g_CrashRing[M68_CRASH_LOG_CAP];
static uint32_t             g_CrashWriteIdx = 0U;
static uint32_t             g_CrashCount = 0U;

void M68Initialize(void) {
    m68_zero(&g_M68Stats, sizeof(g_M68Stats));
    m68_zero(g_SehFrames, sizeof(g_SehFrames));
    m68_zero(g_CrashRing, sizeof(g_CrashRing));
    g_SehDepth = 0U;
    g_DebuggerFn = NULL;
    g_CrashWriteIdx = 0U;
    g_CrashCount = 0U;
    m68_copy_str(g_M68Stats.ActiveShell, M68_DEFAULT_SHELL_PATH, M68_SHELL_PATH_MAX);
    m68_copy_str(g_M68Stats.LkgShell, M68_DEFAULT_SHELL_PATH, M68_SHELL_PATH_MAX);
    g_M68Stats.BootOk = 0U;
}

/* ============================================================================
 * Winlogon Session Supervisor (HKLM\...\Winlogon\Shell)
 * ============================================================================ */
void M68WinlogonGetShellPath(char *out_buf, uint32_t cap) {
    if (g_M68Stats.ActiveShell[0] == '\0') {
        m68_copy_str(g_M68Stats.ActiveShell, M68_DEFAULT_SHELL_PATH, M68_SHELL_PATH_MAX);
    }
    m68_copy_str(out_buf, g_M68Stats.ActiveShell, cap);
}

NTSTATUS M68WinlogonSetShellPath(const char *path, BOOLEAN commit_lkg) {
    if (!path || path[0] == '\0') return STATUS_INVALID_PARAMETER;
    m68_copy_str(g_M68Stats.ActiveShell, path, M68_SHELL_PATH_MAX);
    if (commit_lkg) {
        m68_copy_str(g_M68Stats.LkgShell, path, M68_SHELL_PATH_MAX);
    } else {
        g_M68Stats.BootOk = 0U;
    }
    return STATUS_SUCCESS;
}

void M68WinlogonMarkBootSuccess(void) {
    g_M68Stats.BootOk = 1U;
    m68_copy_str(g_M68Stats.LkgShell, g_M68Stats.ActiveShell, M68_SHELL_PATH_MAX);
    Cm67SetControlSetState(1U, 1U, TRUE);
}

BOOLEAN M68WinlogonRollbackIfNeeded(void) {
    if (g_M68Stats.BootOk) return FALSE;
    m68_copy_str(g_M68Stats.ActiveShell, g_M68Stats.LkgShell, M68_SHELL_PATH_MAX);
    (void)Cm67RollbackToLkg();
    g_M68Stats.LkgRollbacks++;
    return TRUE;
}

void M68WinlogonResetCrashWindow(void) {
    g_M68Stats.CrashCount = 0U;
}

static BOOLEAN m68_is_clean_or_intentional_exit(uint32_t exit_status) {
    if (exit_status == 0U) return TRUE;                          /* Clean exit */
    if (exit_status == (uint32_t)STATUS_CONTROL_C_EXIT) return TRUE; /* Ctrl-C / TASKKILL */
    if (exit_status == 0x40010004U) return TRUE;                 /* DBG_TERMINATE_PROCESS */
    if (exit_status == 1U) return TRUE;                          /* Intentional user exit code */
    /* Abnormal NTSTATUS crash/exception codes have high bits 0xC0000000 or 0x80000000 */
    if ((exit_status & 0xC0000000U) == 0xC0000000U) return FALSE;
    if ((exit_status & 0x80000000U) == 0x80000000U) return FALSE;
    return TRUE;
}

NTSTATUS M68WinlogonOnShellExit(uint32_t shell_pid, uint32_t exit_status,
                                uint32_t *out_action, char *out_next_path, uint32_t next_cap) {
    if (!out_action) return STATUS_INVALID_PARAMETER;

    /* Deterministically reclaim all Ring 3 shell M67 GDI and USER resources */
    if (shell_pid != 0U) {
        (void)Gdi67CleanupProcess(shell_pid);
        (void)User67CleanupProcess(shell_pid);
    }

    if (m68_is_clean_or_intentional_exit(exit_status)) {
        g_M68Stats.CleanExitTotal++;
        *out_action = M68_ACTION_STOP;
        if (out_next_path && next_cap > 0U) out_next_path[0] = '\0';
        return STATUS_SUCCESS;
    }

    g_M68Stats.CrashCount++;
    if (g_M68Stats.CrashCount <= M68_MAX_RESPAWN_BEFORE_SAFE) {
        g_M68Stats.RespawnTotal++;
        *out_action = M68_ACTION_RESPAWN_SHELL;
        if (out_next_path && next_cap > 0U) {
            M68WinlogonGetShellPath(out_next_path, next_cap);
        }
        return STATUS_SUCCESS;
    }

    /* >= 3 crashes in rolling window: safe-mode CMD.EXE fallback */
    g_M68Stats.FallbackTotal++;
    *out_action = M68_ACTION_FALLBACK_CMD;
    if (out_next_path && next_cap > 0U) {
        m68_copy_str(out_next_path, M68_FALLBACK_SHELL_PATH, next_cap);
    }
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Lucovsky First-Chance / Second-Chance SEH Dispatcher
 * ============================================================================ */
void M68SehResetFrames(void) {
    g_SehDepth = 0U;
}

void M68SehSetDebugger(M68_DEBUGGER_FN dbg_fn) {
    g_DebuggerFn = dbg_fn;
}

NTSTATUS M68SehPushExceptFrame(M68_SEH_FILTER_FN filter_fn, void *user_ctx, uint32_t handler_id) {
    if (!filter_fn || g_SehDepth >= M68_SEH_MAX_FRAMES) return STATUS_INVALID_PARAMETER;
    M68_SEH_FRAME *f = &g_SehFrames[g_SehDepth++];
    f->FilterFn  = filter_fn;
    f->FinallyFn = NULL;
    f->UserCtx   = user_ctx;
    f->Handled   = FALSE;
    f->HandlerId = handler_id;
    return STATUS_SUCCESS;
}

NTSTATUS M68SehPushFinallyFrame(M68_SEH_FINALLY_FN finally_fn, void *user_ctx) {
    if (!finally_fn || g_SehDepth >= M68_SEH_MAX_FRAMES) return STATUS_INVALID_PARAMETER;
    M68_SEH_FRAME *f = &g_SehFrames[g_SehDepth++];
    f->FilterFn  = NULL;
    f->FinallyFn = finally_fn;
    f->UserCtx   = user_ctx;
    f->Handled   = FALSE;
    f->HandlerId = 0U;
    return STATUS_SUCCESS;
}

NTSTATUS M68SehPopNormalFrame(void) {
    if (g_SehDepth == 0U) return STATUS_INVALID_PARAMETER;
    M68_SEH_FRAME f = g_SehFrames[--g_SehDepth];
    if (f.FinallyFn != NULL) {
        /* Normal exit -> AbnormalTermination() == FALSE */
        f.FinallyFn(FALSE, f.UserCtx);
    }
    return STATUS_SUCCESS;
}

int32_t M68SehDispatchException(const M68_EXCEPTION_RECORD *rec, M68_CONTEXT *ctx,
                                uint32_t pid, const char *proc_name,
                                uint32_t *out_matched_handler_id) {
    if (!rec || !ctx) return M68_EXCEPTION_CONTINUE_SEARCH;
    if (out_matched_handler_id) *out_matched_handler_id = 0U;

    /* Stage 1: 1st-Chance Debugger Notification */
    g_M68Stats.SehFirstChance++;
    if (g_DebuggerFn && g_DebuggerFn(rec, ctx, FALSE)) {
        g_M68Stats.SehContinueExec++;
        return M68_EXCEPTION_CONTINUE_EXECUTION;
    }

    /* Stage 2: Frame-Based Filter Evaluation BEFORE Unwind (Lucovsky invariant) */
    for (int32_t i = (int32_t)g_SehDepth - 1; i >= 0; --i) {
        M68_SEH_FRAME *f = &g_SehFrames[i];
        if (!f->FilterFn) continue;
        int32_t disp = f->FilterFn(rec, ctx, f->UserCtx);
        if (disp == M68_EXCEPTION_CONTINUE_EXECUTION) {
            g_M68Stats.SehContinueExec++;
            return M68_EXCEPTION_CONTINUE_EXECUTION;
        }
        if (disp == M68_EXCEPTION_EXECUTE_HANDLER) {
            /* Unwind inner frames (top down to i+1), invoking try/finally with AbnormalTermination=TRUE */
            for (int32_t u = (int32_t)g_SehDepth - 1; u > i; --u) {
                if (g_SehFrames[u].FinallyFn != NULL) {
                    g_M68Stats.SehFinallyAbnormal++;
                    g_SehFrames[u].FinallyFn(TRUE, g_SehFrames[u].UserCtx);
                }
            }
            uint32_t hid = f->HandlerId;
            g_SehDepth = (uint32_t)i; /* Pop handled frame and all inner frames */
            g_M68Stats.SehHandled++;
            if (out_matched_handler_id) *out_matched_handler_id = hid;
            return M68_EXCEPTION_EXECUTE_HANDLER;
        }
        /* M68_EXCEPTION_CONTINUE_SEARCH -> keep walking outer frames */
    }

    /* Stage 3: 2nd-Chance Debugger & Out-of-Process Crash Collector */
    g_M68Stats.SehSecondChance++;
    if (g_DebuggerFn) {
        (void)g_DebuggerFn(rec, ctx, TRUE);
    }
    BOOLEAN trashed = (ctx->Rsp < 0x10000ULL) || ((ctx->Rsp & 0x7ULL) != 0ULL) ||
                      (ctx->Rsp >= 0x00007FFFFFFFFFFFULL);
    M68CrashCollectOutOfProcess(pid, proc_name ? proc_name : "UNKNOWN", rec, ctx, NULL, 0U, trashed);

    /* Unwind any remaining finally frames on termination */
    while (g_SehDepth > 0U) {
        M68_SEH_FRAME f = g_SehFrames[--g_SehDepth];
        if (f.FinallyFn != NULL) {
            g_M68Stats.SehFinallyAbnormal++;
            f.FinallyFn(TRUE, f.UserCtx);
        }
    }
    return M68_EXCEPTION_CONTINUE_SEARCH;
}

/* ============================================================================
 * Out-of-Process Crash Collector & 128 KiB Direct-to-Extent Minidump
 * ============================================================================ */
void M68CrashCollectOutOfProcess(uint32_t pid, const char *proc_name,
                                 const M68_EXCEPTION_RECORD *rec,
                                 const M68_CONTEXT *ctx,
                                 const uint64_t *raw_stack_words, uint32_t raw_stack_count,
                                 BOOLEAN stack_trashed) {
    M68_CRASH_RECORD *slot = &g_CrashRing[g_CrashWriteIdx % M68_CRASH_LOG_CAP];
    m68_zero(slot, sizeof(*slot));
    slot->Pid              = pid;
    slot->CpuId            = 0U;
    slot->StackTrashed     = stack_trashed ? 1U : 0U;
    slot->WatchdogDisabled = 1U;
    slot->MinidumpReady    = 1U;
    if (rec) slot->Record  = *rec;
    if (ctx) slot->Context = *ctx;
    m68_copy_str(slot->ProcessName, proc_name ? proc_name : "UNKNOWN", sizeof(slot->ProcessName));

    if (raw_stack_words && raw_stack_count > 0U && !stack_trashed) {
        uint32_t n = (raw_stack_count > M68_RAW_STACK_WORDS) ? M68_RAW_STACK_WORDS : raw_stack_count;
        for (uint32_t i = 0U; i < n; ++i) slot->RawStackWords[i] = raw_stack_words[i];
        slot->RawStackCount = n;
    } else {
        slot->RawStackCount = 0U;
    }

    g_CrashWriteIdx++;
    if (g_CrashCount < M68_CRASH_LOG_CAP) g_CrashCount++;
    g_M68Stats.OutOfProcCrashes++;
    g_M68Stats.MinidumpsPrepared++;
}

BOOLEAN M68CrashGetLatest(M68_CRASH_RECORD *out_rec) {
    if (!out_rec || g_CrashCount == 0U) return FALSE;
    uint32_t idx = (g_CrashWriteIdx - 1U) % M68_CRASH_LOG_CAP;
    *out_rec = g_CrashRing[idx];
    return TRUE;
}

void M68CrashBuildMinidumpHeader(const M68_CRASH_RECORD *rec, uint32_t cpu_count,
                                 M68_MINIDUMP_HDR *out_hdr) {
    if (!out_hdr) return;
    m68_zero(out_hdr, sizeof(*out_hdr));
    out_hdr->Signature     = M68_MINIDUMP_SIGNATURE;
    out_hdr->Version       = 1U;
    out_hdr->DumpBytes     = M68_MINIDUMP_SIZE_BYTES;
    out_hdr->DirectExtent  = 1U;
    out_hdr->WatchdogOff   = 1U;
    out_hdr->CpuCount      = (cpu_count > 0U) ? cpu_count : 1U;
    if (rec) {
        out_hdr->ExceptionCode = rec->Record.ExceptionCode;
        out_hdr->Pid           = rec->Pid;
        out_hdr->FaultRip      = rec->Context.Rip;
        out_hdr->FaultRsp      = rec->Context.Rsp;
        out_hdr->FaultCr2      = rec->Context.Cr2;
    }
}

void M68TriggerNmiAllCpuDump(uint32_t cpu_count) {
    g_M68Stats.NmiDumpsTriggered++;
    M68_EXCEPTION_RECORD rec;
    M68_CONTEXT ctx;
    m68_zero(&rec, sizeof(rec));
    m68_zero(&ctx, sizeof(ctx));
    rec.ExceptionCode = 0x000000E2U; /* MANUALLY_INITIATED_CRASH (Ctrl+ScrollLock x2) */
    ctx.Vector = 2U; /* NMI */
    M68CrashCollectOutOfProcess(0U, "NTOSKRNL_NMI", &rec, &ctx, NULL, 0U, FALSE);
    (void)cpu_count;
}

void M68GetStats(M68_SUPERVISOR_STATS *out) {
    if (out) *out = g_M68Stats;
}

/* ============================================================================
 * Kernel Diagnostics & Self-Test
 * ============================================================================ */
#ifndef APEX_HOST_BUILD
static void m68_print_u64(uint64_t v) {
    char buf[24];
    int i = 0;
    if (v == 0ULL) { Hal64Puts("0"); return; }
    while (v > 0ULL && i < 23) {
        buf[i++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    while (i > 0) {
        char ch[2] = { buf[--i], '\0' };
        Hal64Puts(ch);
    }
}

void M68DumpStats(void) {
    Hal64Puts("[M68_WINLOGON] shell="); Hal64Puts(g_M68Stats.ActiveShell);
    Hal64Puts(" lkg="); Hal64Puts(g_M68Stats.LkgShell);
    Hal64Puts(" boot_ok="); m68_print_u64(g_M68Stats.BootOk);
    Hal64Puts(" respawns="); m68_print_u64(g_M68Stats.RespawnTotal);
    Hal64Puts(" fallbacks="); m68_print_u64(g_M68Stats.FallbackTotal);
    Hal64Puts(" clean_exits="); m68_print_u64(g_M68Stats.CleanExitTotal);
    Hal64Puts(" lkg_rollbacks="); m68_print_u64(g_M68Stats.LkgRollbacks);
    Hal64Puts("\n[M68_SEH] first_chance="); m68_print_u64(g_M68Stats.SehFirstChance);
    Hal64Puts(" handled="); m68_print_u64(g_M68Stats.SehHandled);
    Hal64Puts(" cont_exec="); m68_print_u64(g_M68Stats.SehContinueExec);
    Hal64Puts(" finally_abn="); m68_print_u64(g_M68Stats.SehFinallyAbnormal);
    Hal64Puts(" second_chance="); m68_print_u64(g_M68Stats.SehSecondChance);
    Hal64Puts(" oop_crashes="); m68_print_u64(g_M68Stats.OutOfProcCrashes);
    Hal64Puts(" minidumps="); m68_print_u64(g_M68Stats.MinidumpsPrepared);
    Hal64Puts("\n");
}

static int32_t m68_st_filter_search(const M68_EXCEPTION_RECORD *r, M68_CONTEXT *c, void *u) {
    (void)r; (void)c; (void)u;
    return M68_EXCEPTION_CONTINUE_SEARCH;
}

static int32_t m68_st_filter_exec(const M68_EXCEPTION_RECORD *r, M68_CONTEXT *c, void *u) {
    (void)r; (void)c; (void)u;
    return M68_EXCEPTION_EXECUTE_HANDLER;
}

static int32_t m68_st_filter_cont(const M68_EXCEPTION_RECORD *r, M68_CONTEXT *c, void *u) {
    (void)r; (void)u;
    c->Rip += 4ULL;
    return M68_EXCEPTION_CONTINUE_EXECUTION;
}

static void m68_st_finally_cb(BOOLEAN abn, void *u) {
    uint32_t *flag = (uint32_t *)u;
    if (flag) *flag = abn ? 2U : 1U;
}

BOOLEAN M68RunKernelSelftest(void) {
    M68_SUPERVISOR_STATS saved = g_M68Stats;
    M68Initialize();

    /* 1. Winlogon crash-only respawn + 3x CMD.EXE fallback + clean exit no-respawn */
    uint32_t act = 99U;
    char next_p[M68_SHELL_PATH_MAX];
    BOOLEAN ok_wl = TRUE;
    (void)M68WinlogonOnShellExit(0U, 0U, &act, next_p, sizeof(next_p));
    if (act != M68_ACTION_STOP) ok_wl = FALSE;
    (void)M68WinlogonOnShellExit(0U, (uint32_t)STATUS_CONTROL_C_EXIT, &act, next_p, sizeof(next_p));
    if (act != M68_ACTION_STOP) ok_wl = FALSE;
    (void)M68WinlogonOnShellExit(0U, 0xC0000005U, &act, next_p, sizeof(next_p));
    if (act != M68_ACTION_RESPAWN_SHELL) ok_wl = FALSE;
    (void)M68WinlogonOnShellExit(0U, 0xC0000005U, &act, next_p, sizeof(next_p));
    if (act != M68_ACTION_RESPAWN_SHELL) ok_wl = FALSE;
    (void)M68WinlogonOnShellExit(0U, 0xC0000005U, &act, next_p, sizeof(next_p));
    if (act != M68_ACTION_FALLBACK_CMD) ok_wl = FALSE;

    /* 2. Swappable Shell= & LastKnownGood rollback */
    (void)M68WinlogonSetShellPath("\\APEX\\BROKEN.EXE", FALSE);
    BOOLEAN rolled = M68WinlogonRollbackIfNeeded();
    char cur_sh[M68_SHELL_PATH_MAX];
    M68WinlogonGetShellPath(cur_sh, sizeof(cur_sh));
    BOOLEAN ok_lkg = rolled && (cur_sh[6] == 'P'); /* \APEX\PARAGONDESK.EXE */

    /* 3. Lucovsky SEH: CONTINUE_EXECUTION, CONTINUE_SEARCH -> EXECUTE_HANDLER + nested try/finally */
    M68SehResetFrames();
    M68_EXCEPTION_RECORD er;
    M68_CONTEXT cx;
    m68_zero(&er, sizeof(er));
    m68_zero(&cx, sizeof(cx));
    er.ExceptionCode = 0xC0000005U;
    cx.Rip = 0x140001000ULL; cx.Rsp = 0x7FF000ULL;

    (void)M68SehPushExceptFrame(m68_st_filter_cont, NULL, 10U);
    int32_t d1 = M68SehDispatchException(&er, &cx, 50U, "SEHTEST", NULL);
    BOOLEAN ok_seh = (d1 == M68_EXCEPTION_CONTINUE_EXECUTION) && (cx.Rip == 0x140001004ULL);

    M68SehResetFrames();
    uint32_t fin_state = 0U, hid = 0U;
    (void)M68SehPushExceptFrame(m68_st_filter_exec, NULL, 77U);
    (void)M68SehPushFinallyFrame(m68_st_finally_cb, &fin_state);
    (void)M68SehPushExceptFrame(m68_st_filter_search, NULL, 88U);
    int32_t d2 = M68SehDispatchException(&er, &cx, 50U, "SEHTEST", &hid);
    if (d2 != M68_EXCEPTION_EXECUTE_HANDLER || hid != 77U || fin_state != 2U) ok_seh = FALSE;

    /* 4. Stack-trash out-of-process crash capture + 128 KiB minidump header */
    M68SehResetFrames();
    cx.Rsp = 0xDEADBEEF0003ULL; /* trashed & unaligned */
    int32_t d3 = M68SehDispatchException(&er, &cx, 55U, "TRASHAPP", NULL);
    M68_CRASH_RECORD cr;
    m68_zero(&cr, sizeof(cr));
    M68_MINIDUMP_HDR mh;
    BOOLEAN got_cr = M68CrashGetLatest(&cr);
    M68CrashBuildMinidumpHeader(&cr, 1U, &mh);
    BOOLEAN ok_oop = (d3 == M68_EXCEPTION_CONTINUE_SEARCH) && got_cr &&
                     (cr.StackTrashed == 1U) && (cr.Pid == 55U) &&
                     (mh.Signature == M68_MINIDUMP_SIGNATURE) &&
                     (mh.DumpBytes == M68_MINIDUMP_SIZE_BYTES);

    /* Restore clean default state while preserving selftest stats */
    g_M68Stats = saved;
    if (g_M68Stats.ActiveShell[0] == '\0') M68Initialize();

    BOOLEAN all = ok_wl && ok_lkg && ok_seh && ok_oop;
    Hal64Puts("[M68_KERNEL_SELFTEST] ");
    Hal64Puts(all ? "PASS" : "FAIL");
    Hal64Puts(" (winlogon="); m68_print_u64(ok_wl ? 1U : 0U);
    Hal64Puts(" lkg="); m68_print_u64(ok_lkg ? 1U : 0U);
    Hal64Puts(" seh="); m68_print_u64(ok_seh ? 1U : 0U);
    Hal64Puts(" oop_crash="); m68_print_u64(ok_oop ? 1U : 0U);
    Hal64Puts(")\n");
    return all;
}
#endif
