/* ============================================================================
 * Paragon OS Milestone 68 — Modular M68 Winlogon & Out-of-Process Crash Syscalls
 * Dispatches SYSCALL64_M68_* (0x2070..0x2077) with strict Arch64CopyFromUser /
 * Arch64CopyToUser validation and zero Ring 0 FP/SSE.
 * ============================================================================ */
#include "arch/amd64/apex_arch64.h"
#include "apex_m68.h"

NTSTATUS Sys64DispatchM68(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)a2; (void)a3;
    switch (ordinal) {
        case SYSCALL64_M68_GET_SHELL_PATH: {
            uint32_t cap = (uint32_t)a1;
            if (a0 == 0ULL || cap == 0U) return STATUS_INVALID_PARAMETER;
            if (cap > M68_SHELL_PATH_MAX) cap = M68_SHELL_PATH_MAX;
            char buf[M68_SHELL_PATH_MAX];
            M68WinlogonGetShellPath(buf, sizeof(buf));
            return Arch64CopyToUser(a0, buf, cap) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M68_SET_SHELL_PATH: {
            if (a0 == 0ULL) return STATUS_ACCESS_VIOLATION;
            char buf[M68_SHELL_PATH_MAX];
            for (uint32_t i = 0U; i < M68_SHELL_PATH_MAX; ++i) buf[i] = '\0';
            if (!Arch64CopyFromUser(a0, buf, M68_SHELL_PATH_MAX - 1U)) {
                return STATUS_ACCESS_VIOLATION;
            }
            buf[M68_SHELL_PATH_MAX - 1U] = '\0';
            return M68WinlogonSetShellPath(buf, (a1 != 0ULL) ? TRUE : FALSE);
        }
        case SYSCALL64_M68_REPORT_SHELL_EXIT: {
            M68_SHELL_EXIT_REQ req;
            if (a0 == 0ULL || !Arch64CopyFromUser(a0, &req, sizeof(req))) {
                return STATUS_ACCESS_VIOLATION;
            }
            if (a1 != 0ULL) M68WinlogonResetCrashWindow();
            uint32_t act = M68_ACTION_STOP;
            NTSTATUS st = M68WinlogonOnShellExit(req.ShellPid, req.ExitStatus,
                                                 &act, req.OutNextPath, sizeof(req.OutNextPath));
            if (!NT_SUCCESS(st)) return st;
            M68_SUPERVISOR_STATS mst;
            M68GetStats(&mst);
            req.OutAction = act;
            req.OutCrashCount = mst.CrashCount;
            return Arch64CopyToUser(a0, &req, sizeof(req)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M68_MARK_BOOT_OK:
            M68WinlogonMarkBootSuccess();
            return STATUS_SUCCESS;
        case SYSCALL64_M68_QUERY_CRASH_LOG: {
            if (a0 == 0ULL) return STATUS_ACCESS_VIOLATION;
            M68_CRASH_RECORD rec;
            if (!M68CrashGetLatest(&rec)) return STATUS_OBJECT_NAME_NOT_FOUND;
            return Arch64CopyToUser(a0, &rec, sizeof(rec)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M68_REPORT_CRASH: {
            M68_CRASH_RECORD rec;
            if (a0 == 0ULL || !Arch64CopyFromUser(a0, &rec, sizeof(rec))) {
                return STATUS_ACCESS_VIOLATION;
            }
            rec.ProcessName[63] = '\0';
            M68CrashCollectOutOfProcess(rec.Pid, rec.ProcessName, &rec.Record, &rec.Context,
                                        rec.RawStackWords, rec.RawStackCount,
                                        rec.StackTrashed ? TRUE : FALSE);
            return STATUS_SUCCESS;
        }
        case SYSCALL64_M68_QUERY_STATS: {
            if (a0 == 0ULL) return STATUS_ACCESS_VIOLATION;
            M68_SUPERVISOR_STATS mst;
            M68GetStats(&mst);
            return Arch64CopyToUser(a0, &mst, sizeof(mst)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M68_TRIGGER_ROLLBACK: {
            BOOLEAN rolled = M68WinlogonRollbackIfNeeded();
            if (a0 != 0ULL) {
                uint32_t v = rolled ? 1U : 0U;
                if (!Arch64CopyToUser(a0, &v, sizeof(v))) return STATUS_ACCESS_VIOLATION;
            }
            return STATUS_SUCCESS;
        }
        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}
