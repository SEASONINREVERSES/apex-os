# Milestone 58: Full Ring 3 CMD.EXE (CP/M-DOS Shell, Batch Engine & NT CLI Tools)

## Scope
Milestone 58 replaces the minimal 8-command Ring 3 shell prototype with a full Windows-familiar CP/M-DOS command processor (`CMD.EXE`) and batch interpreter (`.bat`/`.cmd`), plus Ring 3 access to core NT system utilities (`TASKLIST`, `TASKKILL`, `IPCONFIG`, `APEXCTL`).

## Architecture
1. **Shared Host-Testable Command & Batch Engine (`apps/cmd/cmd_engine.h`)**
   - Case-insensitive CP/M-DOS tokenizer with quoted arguments, `%VAR%` environment expansion, `>` / `>>` output redirection, and `C:\` / `..` path canonicalization.
   - Environment table (`SET`, `PATH`, `CD`, `ERRORLEVEL`).
   - `.bat` / `.cmd` script engine supporting `@ECHO OFF/ON`, `REM`, `::`, `:LABEL`, `GOTO`, `IF EXIST`, `IF ==`, `IF NOT`, `CALL`, and `%1..%9`.
2. **Ring 3 `CMD.EXE` (`apps/cmd/apex_cmd.c`)**
   - Built-in DOS/Windows commands: `DIR`, `CD`/`CHDIR`, `MD`/`MKDIR`, `RD`/`RMDIR`, `COPY`, `MOVE`, `REN`/`RENAME`, `DEL`/`ERASE`, `TYPE`, `ECHO`, `SET`, `PATH`, `CLS`, `VER`, `START`, `HELP`, `EXIT`.
   - Built-in NT admin commands: `TASKLIST` (SSDT `0x2021`), `TASKKILL /PID <n>` (SSDT `0x2022` with PID 0/4 protection), `IPCONFIG` (`IPHLPAPI.DLL`), and `APEXCTL <SYSMON|CSPRNG|DISPLAY w h>` (SSDT `0x2020`, `0x2025`, `0x2017`).

## Verification Gates
- Host unit tests (`tools/m58_cmd/host_m58_test.c`): tokenizer, `%VAR%` expansion, redirection parsing, path normalization, and batch control-flow (`IF`/`GOTO`).
- Live QEMU CI (`.github/workflows/m58-cmd-dos-shell.yml` + `tools/m58_cmd/run_m58_qual.py`): executes a real `.bat` script (`\APEX\M58TEST.BAT`) inside Ring 3 `CMD.EXE` over writable VFAT LFN, validates all DOS + NT commands, verifies 0 leaks, and runs host `fsck.fat -n`.
