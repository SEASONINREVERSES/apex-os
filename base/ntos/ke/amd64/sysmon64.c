/* ============================================================================
 * Apex OS Milestone 55 — Kernel Process, CPU & Memory Telemetry Service
 * Source-informed snapshot architecture (ReactOS taskmgr / System Informer).
 * Compiles both in-kernel (amd64) and on host (-DAPEX_HOST_BUILD).
 * ============================================================================ */
#include "apex_sysmon.h"

#ifndef APEX_HOST_BUILD
#include "apex_drv.h"
#include "arch/amd64/apex_arch64.h"
#endif

static APEX_PROC_ENTRY g_Procs[APEX_SYSMON_MAX_PROCS];
static uint32_t        g_ShellExecCount = 0U;
static BOOLEAN         g_SysmonInit     = FALSE;

static void sm_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0U; i < n; ++i) p[i] = 0U;
}

static void sm_copy_name(char dst[APEX_SYSMON_NAME_LEN], const char *src) {
    SIZE_T i = 0U;
    if (src) {
        while (src[i] && i + 1U < APEX_SYSMON_NAME_LEN) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

void SysmonInitialize(void) {
    sm_zero(g_Procs, sizeof(g_Procs));
    g_ShellExecCount = 0U;
    g_SysmonInit     = TRUE;

    /* Canonical NT baseline protected system processes */
    (void)SysmonRegisterProcess(0U, 0U, "System Idle Process", 8U, TRUE);
    (void)SysmonRegisterProcess(4U, 0U, "System", 512U, TRUE);
    (void)SysmonRegisterProcess(120U, 4U, "smss.exe", 256U, TRUE);
    (void)SysmonRegisterProcess(240U, 120U, "csrss.exe", 640U, TRUE);
    (void)SysmonRegisterProcess(320U, 120U, "win32k.sys", 1024U, TRUE);
}

NTSTATUS SysmonRegisterProcess(uint32_t pid, uint32_t ppid, const char *name,
                               uint32_t working_set_kb, BOOLEAN is_protected) {
    if (!g_SysmonInit) SysmonInitialize();

    /* Update existing slot if PID already registered */
    for (uint32_t i = 0U; i < APEX_SYSMON_MAX_PROCS; ++i) {
        if (g_Procs[i].State != APEX_PROC_STATE_FREE && g_Procs[i].Pid == pid) {
            g_Procs[i].ParentPid    = ppid;
            g_Procs[i].State        = APEX_PROC_STATE_RUNNING;
            g_Procs[i].ThreadCount  = 1U;
            g_Procs[i].WorkingSetKb = working_set_kb;
            g_Procs[i].Protected    = is_protected ? 1U : 0U;
            sm_copy_name(g_Procs[i].Name, name);
            return STATUS_SUCCESS;
        }
    }

    for (uint32_t i = 0U; i < APEX_SYSMON_MAX_PROCS; ++i) {
        if (g_Procs[i].State == APEX_PROC_STATE_FREE ||
            g_Procs[i].State == APEX_PROC_STATE_TERMINATED) {
            sm_zero(&g_Procs[i], sizeof(g_Procs[i]));
            g_Procs[i].Pid          = pid;
            g_Procs[i].ParentPid    = ppid;
            g_Procs[i].State        = APEX_PROC_STATE_RUNNING;
            g_Procs[i].ThreadCount  = 1U;
            g_Procs[i].WorkingSetKb = working_set_kb;
            g_Procs[i].Protected    = is_protected ? 1U : 0U;
            sm_copy_name(g_Procs[i].Name, name);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

void SysmonUnregisterProcess(uint32_t pid) {
    if (!g_SysmonInit) return;
    for (uint32_t i = 0U; i < APEX_SYSMON_MAX_PROCS; ++i) {
        if (g_Procs[i].State != APEX_PROC_STATE_FREE && g_Procs[i].Pid == pid) {
            if (g_Procs[i].Protected) return;
            g_Procs[i].State = APEX_PROC_STATE_FREE;
            return;
        }
    }
}

NTSTATUS SysmonGetSnapshot(APEX_SYSMON_SNAPSHOT *out_snap) {
    if (!out_snap) return STATUS_INVALID_PARAMETER;
    if (!g_SysmonInit) SysmonInitialize();

    sm_zero(out_snap, sizeof(*out_snap));
    uint32_t pcnt = 0U, tcnt = 0U;
    for (uint32_t i = 0U; i < APEX_SYSMON_MAX_PROCS; ++i) {
        if (g_Procs[i].State == APEX_PROC_STATE_RUNNING ||
            g_Procs[i].State == APEX_PROC_STATE_READY) {
            pcnt++;
            tcnt += g_Procs[i].ThreadCount ? g_Procs[i].ThreadCount : 1U;
        }
    }
    out_snap->ProcessCount   = pcnt;
    out_snap->ThreadCount    = tcnt;
    out_snap->ShellExecCount = g_ShellExecCount;

#ifdef APEX_HOST_BUILD
    out_snap->UptimeTicks      = 12345ULL;
    out_snap->TotalRamBytes    = 512ULL * 1024ULL * 1024ULL;
    out_snap->ActivePfnPages   = 64ULL;
    out_snap->PoolTotalBytes   = 2ULL * 1024ULL * 1024ULL;
    out_snap->PoolUsedBytes    = 32768ULL;
    out_snap->PoolFreeBytes    = out_snap->PoolTotalBytes - out_snap->PoolUsedBytes;
    out_snap->ActivePoolAllocs = 24U;
#else
    PKPCR64 pcr = KeGetPcr64();
    uint64_t ticks = pcr ? pcr->TickCount : 0ULL;
    out_snap->UptimeTicks    = ticks;
    out_snap->TotalRamBytes  = 512ULL * 1024ULL * 1024ULL;
    out_snap->ActivePfnPages = Mm64GetActivePages();

    APEX_POOL_STATS pstats;
    ExQueryPoolStats(&pstats);
    out_snap->PoolTotalBytes   = (uint64_t)pstats.TotalBytes;
    out_snap->PoolUsedBytes    = (uint64_t)pstats.AllocatedBytes;
    out_snap->PoolFreeBytes    = (uint64_t)pstats.FreeBytes;
    out_snap->ActivePoolAllocs = (uint32_t)pstats.ActiveAllocs;

    /* Refresh System/Idle ticks from live PCR */
    for (uint32_t i = 0U; i < APEX_SYSMON_MAX_PROCS; ++i) {
        if (g_Procs[i].State == APEX_PROC_STATE_RUNNING) {
            if (g_Procs[i].Pid == 0U) g_Procs[i].CpuTicks = ticks;
            else if (g_Procs[i].Pid == 4U) g_Procs[i].CpuTicks = (ticks / 4ULL) + 1ULL;
        }
    }
#endif
    return STATUS_SUCCESS;
}

NTSTATUS SysmonEnumProcesses(APEX_PROC_ENTRY *out_entries, uint32_t max_entries, uint32_t *out_count) {
    if (!out_count) return STATUS_INVALID_PARAMETER;
    if (!g_SysmonInit) SysmonInitialize();

    uint32_t n = 0U;
    for (uint32_t i = 0U; i < APEX_SYSMON_MAX_PROCS; ++i) {
        if (g_Procs[i].State == APEX_PROC_STATE_RUNNING ||
            g_Procs[i].State == APEX_PROC_STATE_READY) {
            if (out_entries && n < max_entries) {
                out_entries[n] = g_Procs[i];
            }
            n++;
        }
    }
    *out_count = (out_entries && n > max_entries) ? max_entries : n;
    return STATUS_SUCCESS;
}

NTSTATUS SysmonTerminateProcess(uint32_t pid) {
    if (!g_SysmonInit) SysmonInitialize();
    for (uint32_t i = 0U; i < APEX_SYSMON_MAX_PROCS; ++i) {
        if (g_Procs[i].State == APEX_PROC_STATE_RUNNING ||
            g_Procs[i].State == APEX_PROC_STATE_READY) {
            if (g_Procs[i].Pid == pid) {
                if (g_Procs[i].Protected != 0U || pid == 0U || pid == 4U) {
                    return STATUS_ACCESS_DENIED;
                }
                g_Procs[i].State = APEX_PROC_STATE_TERMINATED;
                return STATUS_SUCCESS;
            }
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS SysmonRecordShellExec(const char *path) {
    if (!path || !path[0]) return STATUS_INVALID_PARAMETER;
    if (!g_SysmonInit) SysmonInitialize();
    g_ShellExecCount++;
    return STATUS_SUCCESS;
}
