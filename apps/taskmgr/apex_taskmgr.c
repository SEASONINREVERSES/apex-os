/* ============================================================================
 * Apex OS Milestone 55 — APEXTMGR.EXE (Source-Informed Win32 Task Manager)
 *
 * Exercises kernel SSDT Table 2 sysmon telemetry syscalls (0x2020..0x2022):
 * live CPU/RAM/PFN/pool snapshot, process table enumeration, self-PID
 * detection, and protected-PID termination guard (PID 4 -> ACCESS_DENIED).
 * ============================================================================ */
#include <stdint.h>

#define STD_OUTPUT_HANDLE               ((uint32_t)-11)
#define SYSCALL64_SYSMON_SNAPSHOT       0x2020ULL
#define SYSCALL64_SYSMON_ENUM_PROCS     0x2021ULL
#define SYSCALL64_SYSMON_TERMINATE      0x2022ULL
#define STATUS_ACCESS_DENIED            0xC0000022ULL
#define APEX_SYSMON_MAX_PROCS           32U
#define APEX_SYSMON_NAME_LEN            32U

typedef void     *HANDLE;
typedef int       BOOL;
typedef uint32_t  DWORD;

typedef struct _APEX_PROC_ENTRY {
    uint32_t Pid;
    uint32_t ParentPid;
    uint32_t State;
    uint32_t ThreadCount;
    uint32_t WorkingSetKb;
    uint32_t Protected;
    uint64_t CpuTicks;
    char     Name[APEX_SYSMON_NAME_LEN];
} APEX_PROC_ENTRY;

typedef struct _APEX_SYSMON_SNAPSHOT {
    uint64_t UptimeTicks;
    uint64_t TotalRamBytes;
    uint64_t ActivePfnPages;
    uint64_t PoolTotalBytes;
    uint64_t PoolUsedBytes;
    uint64_t PoolFreeBytes;
    uint32_t ActivePoolAllocs;
    uint32_t ProcessCount;
    uint32_t ThreadCount;
    uint32_t ShellExecCount;
} APEX_SYSMON_SNAPSHOT;

__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL   __stdcall WriteFile(HANDLE hFile, const void *lpBuffer, DWORD nBytes, DWORD *lpWritten, void *lpOverlapped);
__declspec(dllimport) void   __stdcall ExitProcess(DWORD uExitCode);
__declspec(dllimport) int    __stdcall GetSystemMetrics(int nIndex);

static HANDLE g_Out;

static inline uint64_t apex_syscall3(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2) {
    uint64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(num), "r"(r10), "r"(rdx), "r"(r8)
        : "rcx", "r11", "memory"
    );
    return ret;
}

static void puts_raw(const char *s) {
    DWORD len = 0U, wr = 0U;
    while (s[len]) len++;
    WriteFile(g_Out, s, len, &wr, (void *)0);
}

static void put_u64(uint64_t v) {
    char buf[24], rev[24];
    int i = 0;
    if (v == 0ULL) { puts_raw("0"); return; }
    while (v > 0ULL && i < 23) {
        buf[i++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    for (int j = 0; j < i; ++j) rev[j] = buf[i - 1 - j];
    rev[i] = '\0';
    puts_raw(rev);
}

void mainCRTStartup(void) {
    g_Out = GetStdHandle(STD_OUTPUT_HANDLE);

    APEX_SYSMON_SNAPSHOT snap;
    for (uint32_t i = 0U; i < sizeof(snap); ++i) ((uint8_t *)&snap)[i] = 0U;
    uint64_t st_snap = apex_syscall3(SYSCALL64_SYSMON_SNAPSHOT, (uint64_t)(uintptr_t)&snap, 0ULL, 0ULL);

    APEX_PROC_ENTRY ents[APEX_SYSMON_MAX_PROCS];
    uint32_t proc_cnt = 0U;
    uint64_t st_enum = apex_syscall3(SYSCALL64_SYSMON_ENUM_PROCS,
                                     (uint64_t)(uintptr_t)ents,
                                     (uint64_t)APEX_SYSMON_MAX_PROCS,
                                     (uint64_t)(uintptr_t)&proc_cnt);

    int found_idle = 0, found_sys = 0, found_self = 0;
    for (uint32_t i = 0U; i < proc_cnt && i < APEX_SYSMON_MAX_PROCS; ++i) {
        if (ents[i].Pid == 0U && ents[i].Protected) found_idle = 1;
        if (ents[i].Pid == 4U && ents[i].Protected) found_sys = 1;
        if (ents[i].Pid == 1000U) found_self = 1;
    }

    /* Protected-PID kill guard must reject terminating PID 4 (System) */
    uint64_t st_kill_sys = apex_syscall3(SYSCALL64_SYSMON_TERMINATE, 4ULL, 0ULL, 0ULL);
    int prot_deny = ((uint32_t)st_kill_sys == (uint32_t)STATUS_ACCESS_DENIED) ? 1 : 0;

    int disp_w = GetSystemMetrics(0);
    int disp_h = GetSystemMetrics(1);

    int all_ok = (st_snap == 0ULL &&
                  st_enum == 0ULL &&
                  snap.ProcessCount >= 5U &&
                  snap.ThreadCount >= 5U &&
                  snap.TotalRamBytes > 0ULL &&
                  snap.ActivePfnPages > 0ULL &&
                  snap.PoolTotalBytes > 0ULL &&
                  proc_cnt == snap.ProcessCount &&
                  found_idle && found_sys && found_self &&
                  prot_deny && disp_w > 0 && disp_h > 0);

    puts_raw(all_ok ? "[M55_TASKMGR] PASS " : "[M55_TASKMGR] FAIL ");
    puts_raw("procs="); put_u64(snap.ProcessCount);
    puts_raw(" threads="); put_u64(snap.ThreadCount);
    puts_raw(" pfn="); put_u64(snap.ActivePfnPages);
    puts_raw(" pool_used="); put_u64(snap.PoolUsedBytes);
    puts_raw(" shellexec="); put_u64(snap.ShellExecCount);
    puts_raw(" prot_deny="); put_u64((uint64_t)prot_deny);
    puts_raw(" self_pid="); put_u64(found_self ? 1000ULL : 0ULL);
    puts_raw("\r\n");

    ExitProcess(all_ok ? 0U : 1U);
}
