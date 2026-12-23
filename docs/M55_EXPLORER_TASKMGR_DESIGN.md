# Milestone 55 — Source-Informed File Explorer (`APEXEXP.EXE`), Task Manager (`APEXTMGR.EXE`), & `SHELL32.DLL`

## 1. Open-Source Reference Analysis (Source-Informed Position)
Paragon OS M55 builds native MIT-licensed Win32 PE64 File Explorer and Task Manager applications from a source-informed study of established open-source Windows NT implementations:

1. **File Explorer References:**
   - **ReactOS `base/shell/explorer` & `dll/win32/shell32` (GPL-2.0 / LGPL-2.1):** Canonical NT shell layout (address bar, navigation/list panes, status bar, `ShellExecuteExW` verb dispatch, `SHGetFolderPathW` CSIDL mapping).
   - **Explorer++ (GPL-3.0):** Clean multi-pane Win32 file manager architecture separating directory enumeration, clipboard path/file operations, and file-system mutation commands (`mkdir`, `copy`, `rename`, `delete`) from the Win32 `WndProc` rendering layer.
   - **Wine `dlls/shell32` (LGPL-2.1):** Reference `SHELLEXECUTEINFOW` parameter validation, `CommandLineToArgvW` quoting rules, and `SHFileOperationW` semantics.
2. **Task Manager References:**
   - **ReactOS `base/applications/taskmgr` (LGPL-2.1):** Classic NT Task Manager structure (Processes table, Performance memory/CPU meters, protected-PID termination guard for System/Idle, periodic refresh timer).
   - **System Informer / Process Hacker (MIT / GPL-3.0):** Snapshot-based process/thread/memory telemetry separation so UI rendering reads an immutable kernel snapshot struct (`APEX_SYSMON_SNAPSHOT` + `APEX_PROC_ENTRY[]`) without holding scheduler locks.

## 2. Kernel Telemetry & Shell Execution Syscalls (SSDT Table 2 `0x2020..0x2023`)
| Syscall | Name | Purpose |
|---|---|---|
| `0x2020` | `SYSCALL64_SYSMON_SNAPSHOT` | Copy live `APEX_SYSMON_SNAPSHOT` (uptime ticks, CPU ticks, non-paged pool total/used/free, PFN active/total, process & thread counts) to Ring 3. |
| `0x2021` | `SYSCALL64_SYSMON_ENUM_PROCS` | Copy live `APEX_PROC_ENTRY[]` table (PID, PPID, name, state, thread count, working-set KiB, CPU ticks, protected flag) to Ring 3. |
| `0x2022` | `SYSCALL64_SYSMON_TERMINATE` | Safely terminate a non-protected user process by PID (`STATUS_ACCESS_DENIED` for PID 0 Idle / PID 4 System). |
| `0x2023` | `SYSCALL64_SHELL_EXEC` | Launch a PE64 executable path from Ring 3 (`ShellExecuteExW` / `ShellExecuteW` backend) and return child exit status. |

## 3. Deliverables & Qualification Gates
- `public/include/apex_sysmon.h` & `base/ntos/ke/amd64/sysmon64.c`: Kernel telemetry snapshot + protected-PID termination service (host-testable under `-DAPEX_HOST_BUILD`).
- `base/subsys/shell32_pe64.c` -> `\APEX\SHELL32.DLL`: Exports `ShellExecuteW`, `ShellExecuteA`, `ShellExecuteExW`, `ShellExecuteExA`, `SHGetFolderPathW`, `SHGetFolderPathA`, `CommandLineToArgvW`, `SHFileOperationW`.
- `apps/explorer/apex_explorer.c` -> `\APEX\APEXEXP.EXE`: Win32 GUI + deterministic self-test File Explorer (directory listing over VFAT LFN, create/copy/rename/delete, clipboard path copy, `ShellExecuteExW` launch).
- `apps/taskmgr/apex_taskmgr.c` -> `\APEX\APEXTMGR.EXE`: Win32 GUI + deterministic self-test Task Manager (live process enumeration, memory/pool/PFN telemetry, protected-PID kill guard).
- `tools/m55_apps/host_m55_test.c`, `tools/m55_apps/run_m55_qual.py`, and `.github/workflows/m55-explorer-taskmgr.yml`: Host unit tests + live QEMU qualification with `fsck.fat -n` verification and zero pool/PFN leaks.
