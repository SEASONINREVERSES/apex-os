/* ============================================================================
 * Paragon OS Milestone 68 — M68TEST.EXE (Ring 3 SEH & Out-of-Process Crash Qual)
 *
 * Runs after PARAGONDESK.EXE, WINLOGON.EXE, and M68CRASH.EXE inside live QEMU:
 *   1. Reads back the live Ring 0 out-of-process crash record captured from
 *      M68CRASH.EXE via SYSCALL64_M68_QUERY_CRASH_LOG (verifies 0xC0000005,
 *      CR2=0x42, MinidumpReady=1).
 *   2. Verifies Ring 0 rejects invalid pointer 0xDEADBEEF0000ULL on
 *      SYSCALL64_M68_QUERY_STATS with STATUS_ACCESS_VIOLATION (no panic).
 *   3. Verifies M68_SUPERVISOR_STATS counters reflect live PARAGONDESK +
 *      WINLOGON + M68CRASH execution.
 * ============================================================================ */
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define STATUS_SUCCESS_U                0x00000000U
#define STATUS_ACCESS_VIOLATION_U       0xC0000005U
#define SYSCALL64_M68_QUERY_CRASH_LOG   0x2074U
#define SYSCALL64_M68_QUERY_STATS       0x2076U
#define M68_RAW_STACK_WORDS             8U
#define M68_SHELL_PATH_MAX              128U

typedef struct _M68_EXCEPTION_RECORD {
    uint32_t ExceptionCode;
    uint32_t ExceptionFlags;
    uint64_t ExceptionAddress;
    uint32_t NumberParameters;
    uint32_t Pad;
    uint64_t ExceptionInformation[4];
} M68_EXCEPTION_RECORD;

typedef struct _M68_CONTEXT {
    uint64_t Rip, Rsp, Rbp, Rax, Rbx, Rcx, Rdx, Rsi, Rdi, R8, R9, R10, R11, Rflags, Cr2;
    uint32_t Vector, ErrorCode;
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

static inline uint32_t sys64_call(uint64_t ord, uint64_t a0, uint64_t a1,
                                  uint64_t a2, uint64_t a3) {
    uint64_t ret = 0;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(ord), "r"(r10), "r"(rdx), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    return (uint32_t)ret;
}

int main(void) {
    printf("[M68TEST] Starting Ring 3 M68 crash-capture & supervisor qualification...\n");

    /* 1. Verify live out-of-process crash record captured from M68CRASH.EXE */
    M68_CRASH_RECORD cr;
    memset(&cr, 0, sizeof(cr));
    uint32_t st = sys64_call(SYSCALL64_M68_QUERY_CRASH_LOG, (uint64_t)(uintptr_t)&cr, 0, 0, 0);
    if (st != STATUS_SUCCESS_U ||
        cr.Record.ExceptionCode != STATUS_ACCESS_VIOLATION_U ||
        cr.Context.Cr2 != 0x42ULL || cr.MinidumpReady != 1U) {
        printf("[M68TEST] FAIL: crash log mismatch (st=0x%08X code=0x%08X cr2=0x%llX mdmp=%u)\n",
               st, cr.Record.ExceptionCode, (unsigned long long)cr.Context.Cr2, cr.MinidumpReady);
        return 1;
    }
    printf("[M68TEST] OOP_CRASH_CAPTURE: PASS (code=0x%08X cr2=0x%llX mdmp=%u)\n",
           cr.Record.ExceptionCode, (unsigned long long)cr.Context.Cr2, cr.MinidumpReady);

    /* 2. Verify Ring 0 invalid pointer rejection without kernel panic */
    uint32_t bad_st = sys64_call(SYSCALL64_M68_QUERY_STATS, 0xDEADBEEF0000ULL, 0, 0, 0);
    if (bad_st != STATUS_ACCESS_VIOLATION_U) {
        printf("[M68TEST] FAIL: invalid ptr returned 0x%08X\n", bad_st);
        return 2;
    }
    printf("[M68TEST] INVALID_PTR: PASS\n");

    /* 3. Verify live M68_SUPERVISOR_STATS reflect PARAGONDESK + WINLOGON + M68CRASH */
    M68_SUPERVISOR_STATS stats;
    memset(&stats, 0, sizeof(stats));
    st = sys64_call(SYSCALL64_M68_QUERY_STATS, (uint64_t)(uintptr_t)&stats, 0, 0, 0);
    if (st != STATUS_SUCCESS_U || stats.BootOk != 1U ||
        stats.RespawnTotal < 2U || stats.FallbackTotal < 1U ||
        stats.LkgRollbacks < 1U || stats.OutOfProcCrashes < 1U) {
        printf("[M68TEST] FAIL: stats mismatch (boot_ok=%u respawns=%u cmd_fb=%u lkg=%u crashes=%u)\n",
               stats.BootOk, stats.RespawnTotal, stats.FallbackTotal,
               stats.LkgRollbacks, stats.OutOfProcCrashes);
        return 3;
    }
    printf("[M68TEST] SUPERVISOR_STATS: PASS (boot_ok=%u respawns=%u cmd_fb=%u lkg=%u crashes=%u)\n",
           stats.BootOk, stats.RespawnTotal, stats.FallbackTotal,
           stats.LkgRollbacks, stats.OutOfProcCrashes);

    printf("[M68TEST] ALL_PASS\n");
    return 0;
}
