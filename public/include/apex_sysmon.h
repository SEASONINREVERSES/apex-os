/* ============================================================================
 * Apex OS Milestone 55 — Kernel Process, CPU & Memory Telemetry Service
 * Source-informed NT task manager / system monitor snapshot interface.
 * ============================================================================ */
#ifndef APEX_SYSMON_H
#define APEX_SYSMON_H

#include "apex_types.h"

#define APEX_SYSMON_MAX_PROCS     32U
#define APEX_SYSMON_NAME_LEN      32U

#define APEX_PROC_STATE_FREE       0U
#define APEX_PROC_STATE_RUNNING    1U
#define APEX_PROC_STATE_READY      2U
#define APEX_PROC_STATE_TERMINATED 3U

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

void     SysmonInitialize(void);
NTSTATUS SysmonRegisterProcess(uint32_t pid, uint32_t ppid, const char *name,
                               uint32_t working_set_kb, BOOLEAN is_protected);
void     SysmonUnregisterProcess(uint32_t pid);
NTSTATUS SysmonGetSnapshot(APEX_SYSMON_SNAPSHOT *out_snap);
NTSTATUS SysmonEnumProcesses(APEX_PROC_ENTRY *out_entries, uint32_t max_entries, uint32_t *out_count);
NTSTATUS SysmonTerminateProcess(uint32_t pid);
NTSTATUS SysmonRecordShellExec(const char *path);

#endif /* APEX_SYSMON_H */
