#ifndef APEX_M68_H
#define APEX_M68_H

#include "apex_types.h"

/* ============================================================================
 * Paragon OS Milestone 68 (v0.5.3 NT Fundamentals — WO-M68)
 * Ring 3 Shell Decoupling (Winlogon Session Supervisor + PARAGONDESK.EXE),
 * Lucovsky First-Chance / Second-Chance SEH Dispatch Alignment, Out-of-Process
 * Crash Capture & 128 KiB Minidump Header, and WinSE Stress/Soak Telemetry.
 * ============================================================================ */

#define M68_SHELL_PATH_MAX            128U
#define M68_DEFAULT_SHELL_PATH        "\\APEX\\PARAGONDESK.EXE"
#define M68_FALLBACK_SHELL_PATH       "\\APEX\\CMD.EXE"
#define M68_MAX_RESPAWN_BEFORE_SAFE   2U
#define M68_CRASH_LOG_CAP             8U
#define M68_RAW_STACK_WORDS           8U
#define M68_SEH_MAX_FRAMES            32U
#define M68_MINIDUMP_SIZE_BYTES       (128U * 1024U)
#define M68_MINIDUMP_SIGNATURE        0x504D444DU /* 'MDMP' */

/* Winlogon Supervision Policy Actions */
#define M68_ACTION_STOP               0U  /* Clean exit or intentional TASKKILL: do NOT respawn */
#define M68_ACTION_RESPAWN_SHELL      1U  /* Abnormal crash (<= 2): reclaim & respawn Shell= */
#define M68_ACTION_FALLBACK_CMD       2U  /* Crash loop (>= 3): launch safe-mode CMD.EXE */

/* Lucovsky SEH Filter Return Codes */
#define M68_EXCEPTION_CONTINUE_EXECUTION  (-1)
#define M68_EXCEPTION_CONTINUE_SEARCH     (0)
#define M68_EXCEPTION_EXECUTE_HANDLER     (1)

/* NT Exception Codes */
#ifndef STATUS_CONTROL_C_EXIT
#define STATUS_CONTROL_C_EXIT         ((NTSTATUS)0xC000013AL)
#endif
#ifndef STATUS_STACK_OVERFLOW
#define STATUS_STACK_OVERFLOW         ((NTSTATUS)0xC00000FDL)
#endif
#ifndef STATUS_INTEGER_DIVIDE_BY_ZERO
#define STATUS_INTEGER_DIVIDE_BY_ZERO ((NTSTATUS)0xC0000094L)
#endif
#ifndef STATUS_ILLEGAL_INSTRUCTION
#define STATUS_ILLEGAL_INSTRUCTION    ((NTSTATUS)0xC000001DL)
#endif

typedef struct _M68_EXCEPTION_RECORD {
    uint32_t ExceptionCode;
    uint32_t ExceptionFlags;
    uint64_t ExceptionAddress;
    uint32_t NumberParameters;
    uint32_t Pad;
    uint64_t ExceptionInformation[4];
} M68_EXCEPTION_RECORD;

typedef struct _M68_CONTEXT {
    uint64_t Rip;
    uint64_t Rsp;
    uint64_t Rbp;
    uint64_t Rax;
    uint64_t Rbx;
    uint64_t Rcx;
    uint64_t Rdx;
    uint64_t Rsi;
    uint64_t Rdi;
    uint64_t R8;
    uint64_t R9;
    uint64_t R10;
    uint64_t R11;
    uint64_t Rflags;
    uint64_t Cr2;
    uint32_t Vector;
    uint32_t ErrorCode;
} M68_CONTEXT;

typedef struct _M68_CRASH_RECORD {
    uint32_t             Pid;
    uint32_t             CpuId;
    uint32_t             StackTrashed;
    uint32_t             WatchdogDisabled;
    M68_EXCEPTION_RECORD Record;
    M68_CONTEXT          Context;
    uint32_t             RawStackCount;
    uint32_t             MinidumpReady;
    uint64_t             RawStackWords[M68_RAW_STACK_WORDS];
    char                 ProcessName[64];
} M68_CRASH_RECORD;

typedef struct _M68_MINIDUMP_HDR {
    uint32_t Signature;       /* M68_MINIDUMP_SIGNATURE ('MDMP') */
    uint32_t Version;         /* 1 */
    uint32_t DumpBytes;       /* M68_MINIDUMP_SIZE_BYTES (128 KiB) */
    uint32_t DirectExtent;    /* 1 = bypasses filesystem */
    uint32_t WatchdogOff;     /* 1 = hardware watchdog disabled during dump */
    uint32_t CpuCount;        /* CPUs captured (NMI / Ctrl+ScrollLock x2) */
    uint32_t ExceptionCode;
    uint32_t Pid;
    uint64_t FaultRip;
    uint64_t FaultRsp;
    uint64_t FaultCr2;
} M68_MINIDUMP_HDR;

/* Syscall Request/Response Structs */
typedef struct _M68_SHELL_EXIT_REQ {
    uint32_t ShellPid;
    uint32_t ExitStatus;
    uint32_t OutAction;       /* M68_ACTION_* */
    uint32_t OutCrashCount;
    char     OutNextPath[M68_SHELL_PATH_MAX];
} M68_SHELL_EXIT_REQ;

typedef struct _M68_SUPERVISOR_STATS {
    uint32_t BootOk;
    uint32_t CrashCount;
    uint32_t RespawnTotal;
    uint32_t FallbackTotal;
    uint32_t CleanExitTotal;
    uint32_t LkgRollbacks;
    uint32_t SehFirstChance;
    uint32_t SehHandled;
    uint32_t SehContinueExec;
    uint32_t SehFinallyAbnormal;
    uint32_t SehSecondChance;
    uint32_t OutOfProcCrashes;
    uint32_t MinidumpsPrepared;
    uint32_t NmiDumpsTriggered;
    char     ActiveShell[M68_SHELL_PATH_MAX];
    char     LkgShell[M68_SHELL_PATH_MAX];
} M68_SUPERVISOR_STATS;

/* Lucovsky Frame-Based SEH Callback Types (Host + Kernel) */
typedef int32_t (*M68_SEH_FILTER_FN)(const M68_EXCEPTION_RECORD *rec, M68_CONTEXT *ctx, void *user_ctx);
typedef void    (*M68_SEH_FINALLY_FN)(BOOLEAN abnormal_termination, void *user_ctx);
typedef BOOLEAN (*M68_DEBUGGER_FN)(const M68_EXCEPTION_RECORD *rec, M68_CONTEXT *ctx, BOOLEAN second_chance);

typedef struct _M68_SEH_FRAME {
    M68_SEH_FILTER_FN  FilterFn;   /* NULL for try/finally frame */
    M68_SEH_FINALLY_FN FinallyFn;  /* NULL for try/except frame */
    void              *UserCtx;
    BOOLEAN            Handled;
    uint32_t           HandlerId;
} M68_SEH_FRAME;

/* ============================================================================
 * Public M68 API (Kernel + Host ASan/UBSan)
 * ============================================================================ */
void     M68Initialize(void);

/* Winlogon Session Supervisor & LKG Shell= Rollback */
void     M68WinlogonGetShellPath(char *out_buf, uint32_t cap);
NTSTATUS M68WinlogonSetShellPath(const char *path, BOOLEAN commit_lkg);
void     M68WinlogonMarkBootSuccess(void);
BOOLEAN  M68WinlogonRollbackIfNeeded(void);
NTSTATUS M68WinlogonOnShellExit(uint32_t shell_pid, uint32_t exit_status,
                                uint32_t *out_action, char *out_next_path, uint32_t next_cap);
void     M68WinlogonResetCrashWindow(void);

/* Lucovsky 1st/2nd-Chance SEH Dispatcher */
void     M68SehResetFrames(void);
void     M68SehSetDebugger(M68_DEBUGGER_FN dbg_fn);
NTSTATUS M68SehPushExceptFrame(M68_SEH_FILTER_FN filter_fn, void *user_ctx, uint32_t handler_id);
NTSTATUS M68SehPushFinallyFrame(M68_SEH_FINALLY_FN finally_fn, void *user_ctx);
NTSTATUS M68SehPopNormalFrame(void);
int32_t  M68SehDispatchException(const M68_EXCEPTION_RECORD *rec, M68_CONTEXT *ctx,
                                 uint32_t pid, const char *proc_name,
                                 uint32_t *out_matched_handler_id);

/* Out-of-Process Crash Collector & 128 KiB Minidump */
void     M68CrashCollectOutOfProcess(uint32_t pid, const char *proc_name,
                                     const M68_EXCEPTION_RECORD *rec,
                                     const M68_CONTEXT *ctx,
                                     const uint64_t *raw_stack_words, uint32_t raw_stack_count,
                                     BOOLEAN stack_trashed);
BOOLEAN  M68CrashGetLatest(M68_CRASH_RECORD *out_rec);
void     M68CrashBuildMinidumpHeader(const M68_CRASH_RECORD *rec, uint32_t cpu_count,
                                     M68_MINIDUMP_HDR *out_hdr);
void     M68TriggerNmiAllCpuDump(uint32_t cpu_count);

/* Telemetry & Diagnostics */
void     M68GetStats(M68_SUPERVISOR_STATS *out);
#ifndef APEX_HOST_BUILD
void     M68DumpStats(void);
BOOLEAN  M68RunKernelSelftest(void);
#endif

#endif /* APEX_M68_H */
