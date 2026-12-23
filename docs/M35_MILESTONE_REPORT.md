# Paragon OS Milestone 35 Report (`0.4.6` Target — Runtime, Loader & Configuration Contracts)

## 1. Summary
Milestone 35 implements and verifies the clean-room MIT runtime, loader, and configuration contracts (`public/include/apex_rt_cfg.h`, `lib/apex_rt/rt_cfg.c`), kernel-mode self-test (`lib/apex_rt/m35_selftest.c`), native ASan+UBSan host test suite (`tools/host_m35test.c`), and QEMU serial log verifier (`tools/verify_qemu_log.sh --m35` & `--m35-self-test`). `VERSION` remains held at `0.4.1` so M30.1 release-bundle checks stay green.

## 2. Verification Matrix (`M35-T01`–`T10`)

| Test ID | Scope | Offline Verification Result |
| :--- | :--- | :--- |
| **M35-T01** | Process Environment Block (`Set`/`Get`/`Delete`/`%VAR%` expand/`Clone`) | **PASS** (`host_m35test` ASan+UBSan + kernel self-test `env=OK`) |
| **M35-T02** | 64-slot Per-Thread TLS (multi-thread isolation, reuse, exhaustion) | **PASS** (`host_m35test` ASan+UBSan + kernel self-test `tls=OK`) |
| **M35-T03** | Win32 Command-Line Parser & Canonical Path Normalization | **PASS** (`host_m35test` ASan+UBSan + kernel self-test `path=OK`) |
| **M35-T04** | Deterministic DLL Search Order + KnownDLLs + API-Set Redirection | **PASS** (`host_m35test` ASan+UBSan + kernel self-test `search=OK`) |
| **M35-T05** | Dependency DAG Attach/Detach Ordering & Cycle Rejection | **PASS** (`host_m35test` ASan+UBSan + kernel self-test `dag=OK`) |
| **M35-T06** | Side-by-Side (SxS) Assembly Version & Architecture Matching | **PASS** (`host_m35test` ASan+UBSan + kernel self-test `sxs=OK`) |
| **M35-T07** | Writable Hierarchical Registry CRUD, Auto-Parents & Enumeration | **PASS** (`host_m35test` ASan+UBSan + kernel self-test `reg=OK`) |
| **M35-T08** | Registry Transactions (`BeginTx` / `RollbackTx` / `CommitTx`) | **PASS** (`host_m35test` ASan+UBSan + kernel self-test `tx=OK`) |
| **M35-T09** | `APX2` Binary Hive Save/Load & CRC32 Corruption Detection | **PASS** (`host_m35test` ASan+UBSan + kernel self-test `hive=OK`) |
| **M35-T10** | Zero Pool/Page Leaks & Negative Log Mutation Verifier (`6/6`) | **PASS** (`80/80` host checks, `0` leaked bytes; `6/6` negative mutations -> `214/214` total / `205/205` auto) |

## 3. Offline Build & Gate Evidence
- `host_m35test_asan` (`-Wall -Wextra -Werror -fsanitize=address,undefined`): **`80/80` PASS, `0` leaked bytes**.
- `make host-check`: **PASS** (all 13 host test suites including `host_m35test`).
- `make ARCH=amd64 build/amd64/apex_krnl64.elf` (normal + `RELAY=1`) & `make ARCH=i386 build/apex_krnl.elf`: **PASS** (`0` warnings).
- `tools/verify_m31_reuse_controls.py` (`--self-test` + `--repo-root .`): **PASS** (`8/8` negative mutations rejected).
- `tools/verify_qemu_log.sh --m35-self-test`: **PASS** (`6/6` negative mutations rejected -> **`214/214`** total / **`205/205`** automatic on `main`).
- Live GitHub Actions CI run: pending push of M35 commit.
