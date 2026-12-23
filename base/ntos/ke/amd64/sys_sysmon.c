/* ============================================================================
 * Paragon OS Milestone 66 — Modular Sysmon & Crypto Syscall Dispatchers
 * Extracted from base/ntos/ke/amd64/arch64.c.
 * ============================================================================ */
#include "arch/amd64/apex_arch64.h"
#include "apex_sysmon.h"
#include "apex_csprng.h"
#include "apex_io.h"

NTSTATUS Sys64DispatchSysmon(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)a3;
    switch (ordinal) {
        case SYSCALL64_SYSMON_SNAPSHOT: {
            APEX_SYSMON_SNAPSHOT snap;
            if (a0 == 0ULL) return STATUS_INVALID_PARAMETER;
            NTSTATUS st = SysmonGetSnapshot(&snap);
            if (!NT_SUCCESS(st)) return st;
            return Arch64CopyToUser(a0, &snap, sizeof(snap)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_SYSMON_ENUM_PROCS: {
            APEX_PROC_ENTRY ents[APEX_SYSMON_MAX_PROCS];
            uint32_t max_e = (uint32_t)a1;
            if (max_e > APEX_SYSMON_MAX_PROCS) max_e = APEX_SYSMON_MAX_PROCS;
            uint32_t cnt = 0U;
            NTSTATUS st = SysmonEnumProcesses(ents, max_e, &cnt);
            if (!NT_SUCCESS(st)) return st;
            if (a0 != 0ULL && cnt > 0U) {
                if (!Arch64CopyToUser(a0, ents, (SIZE_T)cnt * sizeof(APEX_PROC_ENTRY))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            if (a2 != 0ULL) {
                if (!Arch64CopyToUser(a2, &cnt, sizeof(cnt))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            return STATUS_SUCCESS;
        }
        case SYSCALL64_SYSMON_TERMINATE:
            return SysmonTerminateProcess((uint32_t)a0);
        case SYSCALL64_SHELL_EXEC: {
            char kpath[128];
            ULONG attr = 0U;
            (void)a1;
            if (!Arch64CopyUserCstr(a0, kpath, sizeof(kpath))) return STATUS_ACCESS_VIOLATION;
            if (kpath[0] == '\0') return STATUS_INVALID_PARAMETER;
            if (!NT_SUCCESS(Fat32GetAttributes(kpath, &attr, NULL))) {
                return STATUS_OBJECT_NAME_NOT_FOUND;
            }
            return SysmonRecordShellExec(kpath);
        }
        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}

NTSTATUS Sys64DispatchCrypto(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)a2;
    (void)a3;
    switch (ordinal) {
        case SYSCALL64_CSPRNG_GEN: {
            uint8_t kbuf[256];
            SIZE_T req = (SIZE_T)a1;
            if (a0 == 0ULL || req == 0U || req > APEX_CSPRNG_MAX_REQUEST) {
                return STATUS_INVALID_PARAMETER;
            }
            SIZE_T off = 0U;
            while (off < req) {
                SIZE_T chunk = req - off;
                if (chunk > sizeof(kbuf)) chunk = sizeof(kbuf);
                NTSTATUS st = CsprngGenerateBytes(kbuf, chunk);
                if (!NT_SUCCESS(st)) return st;
                if (!Arch64CopyToUser(a0 + (uint64_t)off, kbuf, chunk)) {
                    return STATUS_ACCESS_VIOLATION;
                }
                off += chunk;
            }
            return STATUS_SUCCESS;
        }
        case SYSCALL64_CSPRNG_INFO: {
            APEX_CSPRNG_INFO info;
            if (a0 == 0ULL) return STATUS_INVALID_PARAMETER;
            NTSTATUS st = CsprngGetInfo(&info);
            if (!NT_SUCCESS(st)) return st;
            return Arch64CopyToUser(a0, &info, sizeof(info)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}
