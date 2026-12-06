# Apex OS `v0.4.0` Release Notes *(RC1 Draft — `v0.4.0-rc1`)*

> **Release Candidate Status:** This working tree is **`v0.4.0-rc1`**. In accordance with Milestone 29 sign-off rules, the final **`v0.4.0`** annotated Git tag will **not** be created until:
> 1. The `v0.4.0-rc1` GitHub Actions CI run passes all required checks (AMD64 M1–M29, host 64-bit ASan+UBSan, `-m32` shared/PE32 tests, and `make ARCH=i386` build-only smoke), and
> 2. The standalone archival i386 preservation repository (`SEASONINREVERSES/apex-os-i386`, rooted at `i386-freeze-v0.2.38c` / `42b154e`) is published and verified, and both the RC1 CI evidence and live preservation URL are recorded below.

## Release Record

| Field | Value |
| :--- | :--- |
| Target release | `v0.4.0` (current working tree: `0.4.0-rc1`) |
| Development phase completed | Milestones **M23–M29** (`v0.3.0`–`v0.4.0`) |
| Sole actively developed kernel | **AMD64 (`x86_64`)** (`ARCH ?= amd64`) |
| Latest verified pre-RC CI baseline (M28) | Commit `4421aa4` — [CI Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684) (`26` passed, `2` skipped, `0` failed; `3m 5s` job / `3m 8s` workflow) |
| RC1 CI acceptance run (`v0.4.0-rc1`) | *Pending push — to be recorded before tagging `v0.4.0`* |
| RC1 commit SHA | *Pending push — to be recorded before tagging `v0.4.0`* |
| Deprecated i386 frozen baseline | Tag `i386-freeze-v0.2.38c`, commit `42b154ea93884e05ad7ede6e60aeb91dc2568467` ([CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17`, `2m 57s`) |
| Standalone i386 preservation repository | Target `SEASONINREVERSES/apex-os-i386` *(archival; export via `tools/export_i386_preservation_repo.sh --push`; live URL to be recorded before tagging `v0.4.0`)* |

## Highlights of `v0.3.0` – `v0.4.0` (M23–M29)

- **Integrated AMD64 Desktop Application Workflow (M28, verified Run #87):** Boot AMD64, log on through OOBE/Winlogon, launch **APEX DOC STUDIO** (`\APEX\EXTM28.EXE`) from the `Start` menu via PS/2 clicks, interact with pure Ring 3 controls (`STATIC`/`LISTBOX`/`EDIT`/`BUTTON`) and top-down 32-bpp DIB previews, chain three unmodified pinned upstream C utilities (`MD2HTML.EXE` `md4c v0.6.0`, `MINIGZIP.EXE` `zlib v1.3.2`, `XXD.EXE` `vim v9.1.1616`) over blocking `stdin`/`stdout`/`stderr` pipes `> 2,048 B`, save `5` strict-8.3 files under `C:\M28\*` (`DOC.HTM`, `DOC.GZ`, `HDR.HEX`, `NOTE.TXT`, `STATE.TXT`), recover cleanly from missing files/apps, reopen and verify CRC-32 parity after cold reboot, and restore the `800x600` desktop bit-exact with `0` leaked resources (`12` QMP PPMs, `fsck.fat -n` `77 files, 450/3828 clusters`, `5/5` host `gcc` oracle parity).
- **Negative-Path & Lifecycle Hardening (M29, `v0.4.0-rc1`):**
  - Standardized user-pointer validation across `9` `KERNEL32.DLL` path wrappers (`base/subsys/kernel32_pe64.c`) and kernel syscalls (`base/ntos/ke/amd64/arch64.c`): `NULL` / `""` -> `ERROR_INVALID_PARAMETER (87)`; non-NULL unmapped / kernel-text / direct-map VAs -> `ERROR_NOACCESS (998)` via `APEX_TRY` + `ProbeForRead`/`ProbeForWrite`.
  - Added dual-boot hardening suite `\APEX\EXTM29.EXE` + `\APEX\EXTM29L.EXE` driven by `tools/run_m29_hardening.py` covering missing files/executables (`6/6`), malformed/invalid inputs across all `3` upstream utilities (`6/6`), pipe EOF / `ERROR_BROKEN_PIPE (109)` / closed-handle / zero-byte I/O (`4/4`), `24` invalid handle / pointer / W^X / unsupported (`50`) boundary checks, child exit with open resources (`exit=7`, `0` leaks), faulting child containment (`0xC0000005`, parent & sentinel intact, `0` leaks), `5x` full launch/operation/teardown cycles, cold-boot persistence, `fsck.fat -n`, and host sentinel oracle (`64 B`, CRC-32 `0x978576E4`, `7/7` temp files absent).
  - Expanded negative mutation self-tests to **`155/155`** (`146/146` automatic on every `main` push/PR + `9/9` i386 manual dispatch).
  - **Zero new DLL exports** (`331` unique unchanged across `KERNEL32` `108`, `MSVCRT` `159`, `USER32` `42`, `GDI32` `22` stateless 2-section PE). **Zero source patches** to pinned upstream utilities.
- **Formal i386 Kernel Deprecation & Archival Preservation (M29):**
  - Designated the standalone i386 kernel as **deprecated** in `SEASONINREVERSES/apex-os`; AMD64 is the sole actively developed kernel target.
  - Added `tools/export_i386_preservation_repo.sh` using `git bundle` strict ancestry export rooted at `i386-freeze-v0.2.38c` (`42b154e`), ensuring zero post-freeze commits from `main` leak into the **archival** preservation repository while keeping `i386-freeze-v0.2.38c` and `i386-frozen` intact in the main repository.
  - Clearly documented that later i386-related commits on `main` (M22–M29) are **not** included in the frozen `42b154e` baseline.
- **Refreshed 4-Bucket Shared-Code Audit (`docs/I386_SHARED_CODE_AUDIT.md`):**
  - Classified all kernel sources, headers, guards (`oobe_gui.c:129`), `29` `apps/ext_compat/` files, and `49` `tools/` entries with **zero i386 source deletions** in `v0.4.0`.
  - Explicitly retained `public/include/apex_pe.h`, `base/ntos/mm/pe.c`, `tools/host_pe32test.c`, `tools/mkpe32.py`, and `-m32` `host_ldrtest`/`host_ldrfuzz`.
- **Finalized CI Transition (`docs/CI_POLICY.md`):**
  - Retained Option 2 build-only `make ARCH=i386` through `v0.4.0`, kept PE32 & `-m32` host tests required independently of the i386 kernel, kept automatic `qemu-system-i386` retired to manual `workflow_dispatch`, and published 5 explicit post-`v0.4.0` criteria for dropping `make ARCH=i386`.
- **Future 32-Bit Compatibility Subsystem Plan (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`):**
  - Published design & feasibility assessment for running 32-bit x86 PE32 user-mode binaries on the AMD64 kernel (including the `g_Gdt64[7]` / `IA32_STAR` `sysretl` conflict, `int 0x2E` trap gate, `MM_USER_PROBE_ADDRESS32 = 0x7FFF0000`, `base/ntos/mm/pe.c` reuse adapter, security boundaries, and staged acceptance gates). **Working PE32 execution is not included in `v0.4.0`.**

## Four-Tier Support Matrix (`v0.4.0`)

1. **Supported and tested:** AMD64 Long Mode kernel (`48` sources), `331`-export PE32+ DLL subset (`KERNEL32`/`MSVCRT`/`USER32`/`GDI32`), desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), unmodified upstream `XXD.EXE` / `MINIGZIP.EXE` / `MD2HTML.EXE`, M1–M29 regression & hardening suites (`15` audited MinGW-w64 images), `fsck.fat -n` / `mcopy` / host `gcc` oracles, QMP PPM P6 checks, and host 64-bit ASan+UBSan + `-m32` shared/PE32 tests.
2. **Deprecated and preserved separately:** Standalone i386 (`x86-32`) kernel — preserved at tag `i386-freeze-v0.2.38c` (`42b154e`, Run #69) and exported to the separate **archival** repository (`SEASONINREVERSES/apex-os-i386`). No new features or parity; `make ARCH=i386` retained only as build-only smoke through `v0.4.0`.
3. **Planned, not currently supported:** 32-bit x86 PE32 user-mode applications executing on the AMD64 kernel (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`).
4. **Outside this milestone:** 32-bit kernel-mode drivers (`.sys`), broad arbitrary Windows binary compatibility, `ucrtbase.dll`, Wine/Qt runtimes, SMP/APIC, AHCI/NVMe DMA, live TCP/IP workloads, FAT32 LFN, drive letters beyond `C:`, named sync objects/pipes, overlapped I/O, TLS callbacks, and Ring 3 `.pdata`/`.xdata` SEH unwinding.

## Known Limitations & Reconciled Notes

- Immutable tag `i386-freeze-v0.2.38c` (`42b154e`) preserves its historical `Auberon-OS v0.2.33` boot banner verbatim.
- Uniprocessor scheduling only; ATA PIO storage with strict 8.3 filenames (`<= 8` subdir depth, `256 KiB` single-file write cap).
- Historical M11 limitations in `docs/EXTERNAL_COMPATIBILITY_TARGET.md` have been reconciled against `v0.4.0-rc1`.

## Final `v0.4.0` Tagging Checklist

- [ ] Push `v0.4.0-rc1` commit to `main` and confirm green GitHub Actions CI across all required checks (including new M29 dual-boot hardening step).
- [ ] Run `bash tools/export_i386_preservation_repo.sh --push --target SEASONINREVERSES/apex-os-i386`, verify tag `i386-freeze-v0.2.38c` points to `42b154e` with zero post-freeze commits, and mark the repo archived (read-only) on GitHub.
- [ ] Update `VERSION` to `0.4.0`, record exact RC1 CI SHA/URL and live preservation repo URL in `docs/RELEASE_NOTES_v0.4.0.md`, `docs/I386_FREEZE_BASELINE.md`, `docs/STATUS.md`, `docs/CI_POLICY.md`, and `README.md`.
- [ ] Create and push annotated Git tag `v0.4.0` only after the above checks pass.
