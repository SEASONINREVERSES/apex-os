/* ============================================================================
 * Apex OS Milestone 55 — Host Unit Tests for Kernel Sysmon Telemetry Service
 * Build: gcc -O2 -Wall -Wextra -Werror -Ipublic/include -DAPEX_HOST_BUILD \
 *        tools/m55_apps/host_m55_test.c base/ntos/ke/amd64/sysmon64.c \
 *        -o build/host/host_m55_test
 * ============================================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apex_sysmon.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "[FAIL] %s (line %d)\n", msg, __LINE__); g_fail++; } \
} while (0)

int main(void) {
    SysmonInitialize();

    /* 1. Baseline snapshot & protected system processes */
    APEX_SYSMON_SNAPSHOT snap;
    memset(&snap, 0, sizeof(snap));
    CHECK(SysmonGetSnapshot(&snap) == STATUS_SUCCESS, "SysmonGetSnapshot succeeds");
    CHECK(snap.ProcessCount >= 5U, "Baseline system process count >= 5");
    CHECK(snap.ThreadCount >= 5U, "Baseline thread count >= 5");
    CHECK(snap.TotalRamBytes > 0ULL, "TotalRamBytes > 0");
    CHECK(snap.PoolTotalBytes > 0ULL, "PoolTotalBytes > 0");
    CHECK(snap.ShellExecCount == 0U, "Initial ShellExecCount == 0");

    /* 2. Enumerate baseline processes and verify PID 0 & PID 4 */
    APEX_PROC_ENTRY ents[APEX_SYSMON_MAX_PROCS];
    uint32_t cnt = 0U;
    CHECK(SysmonEnumProcesses(ents, APEX_SYSMON_MAX_PROCS, &cnt) == STATUS_SUCCESS, "SysmonEnumProcesses succeeds");
    CHECK(cnt == snap.ProcessCount, "Enum count matches snapshot ProcessCount");

    int found_idle = 0, found_sys = 0;
    for (uint32_t i = 0U; i < cnt; ++i) {
        if (ents[i].Pid == 0U && ents[i].Protected) found_idle = 1;
        if (ents[i].Pid == 4U && ents[i].Protected) found_sys = 1;
    }
    CHECK(found_idle, "PID 0 System Idle Process present & protected");
    CHECK(found_sys, "PID 4 System present & protected");

    /* 3. Protected-PID termination guard */
    CHECK(SysmonTerminateProcess(0U) == STATUS_ACCESS_DENIED, "Kill PID 0 denied");
    CHECK(SysmonTerminateProcess(4U) == STATUS_ACCESS_DENIED, "Kill PID 4 denied");
    CHECK(SysmonTerminateProcess(9999U) == STATUS_OBJECT_NAME_NOT_FOUND, "Kill unknown PID returns NOT_FOUND");

    /* 4. Register user process, enumerate, and terminate */
    uint32_t base_cnt = snap.ProcessCount;
    CHECK(SysmonRegisterProcess(1000U, 240U, "\\QUAL\\APEXEXP.EXE", 512U, FALSE) == STATUS_SUCCESS,
          "Register user PID 1000");
    CHECK(SysmonGetSnapshot(&snap) == STATUS_SUCCESS, "Snapshot after register");
    CHECK(snap.ProcessCount == base_cnt + 1U, "ProcessCount incremented by 1");

    CHECK(SysmonTerminateProcess(1000U) == STATUS_SUCCESS, "Terminate unprotected user PID 1000");
    CHECK(SysmonGetSnapshot(&snap) == STATUS_SUCCESS, "Snapshot after terminate");
    CHECK(snap.ProcessCount == base_cnt, "ProcessCount restored after terminate");

    /* 5. Register & unregister user process */
    CHECK(SysmonRegisterProcess(1001U, 240U, "\\QUAL\\APEXTMGR.EXE", 256U, FALSE) == STATUS_SUCCESS,
          "Register user PID 1001");
    SysmonUnregisterProcess(1001U);
    CHECK(SysmonGetSnapshot(&snap) == STATUS_SUCCESS, "Snapshot after unregister");
    CHECK(snap.ProcessCount == base_cnt, "ProcessCount restored after unregister");

    /* 6. Record ShellExecute launches */
    CHECK(SysmonRecordShellExec("\\APEX\\APEXTMGR.EXE") == STATUS_SUCCESS, "SysmonRecordShellExec succeeds");
    CHECK(SysmonRecordShellExec("") == STATUS_INVALID_PARAMETER, "Empty ShellExec path rejected");
    CHECK(SysmonGetSnapshot(&snap) == STATUS_SUCCESS, "Snapshot after ShellExec");
    CHECK(snap.ShellExecCount == 1U, "ShellExecCount incremented to 1");

    printf("[HOST M55 SYSMON] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
