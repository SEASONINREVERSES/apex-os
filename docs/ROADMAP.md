# Apex OS Roadmap (`v0.3.0` – `v0.4.0` & Post-`v0.4.0` Outlook)

This roadmap records verified milestones through **Milestone 29 (`v0.4.0-rc1`, commit `1a9725d`, [CI Run #91](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610))**, tracks active **Milestone 30 (`v0.4.0` Release Polish, Presentation, Packaging & Closeout)**, and defines planned post-`v0.4.0` work starting with **Milestone 31 (CI Tier Restructuring)** and optional 32-bit PE32 compatibility on AMD64.

> **Phase Goal (`v0.3.0` – `v0.4.0`):** Boot AMD64, launch an external Ring 3 application from the desktop, interact with multiple windows, process data through child utilities, save the result, reopen it after reboot, harden negative paths & lifecycle cleanup, formally deprecate & separately archive the standalone i386 kernel, and preserve PE32 infrastructure for future work.

## Architecture Strategy (`v0.4.0`)

- **Sole actively developed kernel:** **AMD64 (`x86_64`)** (`ARCH ?= amd64`).
- **Deprecated standalone i386 kernel:** Officially **deprecated** in `v0.4.0`. Preserved immutably at tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) and exported as a separate **archival** repository via `tools/export_i386_preservation_repo.sh`. Later i386-related commits on `main` are **not** included in the frozen baseline. Zero i386 source files deleted in `v0.4.0-rc1`.
- **CI transition:** Option 2 (build-only `make ARCH=i386` smoke on push/PR + independent `-m32` host/PE32 tests; automatic `qemu-system-i386` boots retired to manual `workflow_dispatch`) stays active through `v0.4.0` (`docs/CI_POLICY.md`).
- **Planned future 32-bit compatibility (post-`v0.4.0`):** Executing 32-bit x86 PE32 user-mode apps on the AMD64 kernel is scoped in `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md` (**not** a `v0.4.0` release requirement).

## Completed & Verified Milestones (`M1–M28`)

| Milestone | Scope | Verification |
| :--- | :--- | :--- |
| **M1–M11** (`v0.2.0`–`v0.2.26`) | Dual-arch bootstrap, PE/DLL loader (`lib/apex_ldr/ldr.c`), strict W^X & `EFER.NXE`, rollback & PT reclamation, dependency cycles, adversarial sweeps, ASan+UBSan + `-m32` fuzzers, `isa-debug-exit` CI harness, first external MinGW-w64 `EXTHELLO.EXE` | Verified green in CI |
| **M12** (`v0.2.27`) | Dynamic `VirtualAlloc`/`VirtualFree`/`VirtualProtect`, Process Heap, runtime `LoadLibraryA`/`GetProcAddress`/`FreeLibrary` (`EXTM12.EXE`) | Verified green in CI |
| **M13** (`v0.2.28`) | Read-only FAT32 file input & `MSVCRT.DLL` CRT-linked target (`EXTCKSUM.EXE`, `CRC32=0xF1DB3B08`) | Verified green in CI |
| **M14** (`v0.2.29`, flake fix `v0.2.38b`) | Uniprocessor `200 Hz` PIT Ring 3 preemption (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `GS_BASE`), IRQL spinlocks (`PREEMPT64`) | Verified green in CI ([Run #68](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47524857618/job/145689021432), [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M15** (`v0.2.30`, fallbacks `v0.2.32`) | i386 3-level PAE paging & hardware NX enforcement (`pentium3,+nx`, `pentium3` fallback, `pentium` no-PAE halt) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M16** (`v0.2.31`–`v0.2.32`) | Unmodified third-party `vim/src/xxd/xxd.c` (`v9.1.1616`, `XXD.EXE`) with strict byte-for-byte output oracle | Verified green in CI (Runs #69–#87) |
| **M17** (`v0.2.33`–`v0.2.34`) | Preemptive heap & coordinated dynamic-loader concurrency (`EXTM17.EXE`, `LOADING`/`UNLOADING` rules) | Verified green in CI (Runs #69–#87) |
| **M18** (`v0.2.35`–`v0.2.35h`) | Writable FAT32 `\APEX\<8.3>` files, FSInfo sync, injected write fault rollback, rootless `fsck.fat`/`mcopy`, fresh-boot persistence (`EXTM18.EXE`) | Verified green in CI (Runs #65–#87) |
| **M19** (`v0.2.36`) | Isolated dual-CR3 child processes & `2,048 B` kernel anonymous stdout pipes (`EXTM19.EXE` + `EXTM19C.EXE`) | Verified green in CI (Runs #65–#87) |
| **M20** (`v0.2.37`) | Pure Ring 3 `USER32.DLL` + `GDI32.DLL` external GUI (`EXTM20.EXE`) + headless QMP PPM P6 verification | Verified green in CI (Runs #66–#87) |
| **M21** (`v0.2.38`–`v0.2.38c`) | Integrated end-to-end `XXD.EXE` -> pipe -> writable FAT32 -> concurrent thread -> injected faults -> Ring 3 GUI summary -> fresh-boot persistence (`EXTM21.EXE`) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17`, `2m 57s`) |
| **M22** (`v0.2.39-m22`) | Freeze i386 at `i386-freeze-v0.2.38c` (`42b154e`), AMD64-first default & policies, reconcile doc/CI drift, harden M21 overlap/backpressure (`3x` CI runs), shared-code audit (zero deletions) | Verified green in CI ([Run #70](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47535333407), `f1b8414`) |
| **M23** (`v0.3.0-m23`) | Interactive external GUI input & window routing (`EXTM23.EXE`, PS/2 mouse ring buffer, click-to-focus/raise, occlusion clipping, stale-HWND purge, `7` QMP PPMs, rename back to Apex OS) | Verified green in CI ([Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798), `f64f32d`, `19/1/0`, `3m 13s`) |
| **M24** (`v0.3.1-m24`) | Kernel blocking scheduler (`sti; hlt; cli`, FIFO wakeups, `Rip -= 2` restart, deadlock detection), `32`-slot sync objects, full `stdin`/`stdout`/`stderr` redirection (`EXTM24.EXE`, `EXTM24C.EXE`, `XXD.EXE` stdin) | Verified green in CI ([Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359), `dd49763`, `20/1/0`, `3m 15s`) |
| **M25** (`v0.3.2-m25`) | Full-volume strict-8.3 FAT32 namespace (subdirs depth `<= 8`, dual `FAT1`/`FAT2` rollback, FSInfo, rename/move, seek/append/truncate, CWD, wildcard enum, buffered `MSVCRT` I/O, `EXTM25`) | Verified green in CI ([Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1), `2c5e846`, `21/1/0`, `2m 58s`) |
| **M26** (`v0.3.3-m26`) | Offscreen memory DCs, 32-bpp `BI_RGB` DIBs & compatible bitmaps, `BitBlt`, `HRGN` clipping, `0xE0` PS/2 nav scancodes, pure Ring 3 `BUTTON`/`EDIT`/`LISTBOX`/`STATIC` controls (`EXTM26.EXE`, `7` PPMs) | Verified green in CI ([Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553), `37fbf62`, `23/1/0`, `3m 50s` wf) |
| **M27** (`v0.3.4-m27`) | Unmodified upstream `MINIGZIP.EXE` (`zlib v1.3.2`) + `MD2HTML.EXE` (`md4c v0.6.0`) alongside `XXD.EXE`, `331` unique DLL exports, `11/11` native host `gcc` oracle parity, Boot 2 persistence (`EXTM27.EXE`) | Verified green in CI ([Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005), `eaffab9`, `25/1/0`, `3m 53s` wf) |
| **M28** (`v0.3.5-m28`) | Desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE` from Start menu), chaining `MD2HTML`/`MINIGZIP`/`XXD`, persisting `C:\M28\*` (`5/5` host `gcc` oracle parity), in-app & shell negative recovery, cold-boot reopen, `12` PPMs, `0` leaks + Option 2 i386 CI reassessment | **Verified green in CI ([Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684), `4421aa4`, `26/2/0`, `3m 5s` job / `3m 8s` wf, `fsck.fat` `77 files, 450/3828 clusters`)** |

## Active Phase Completion (`M23–M29`, `v0.3.0` – `v0.4.0`)

| Milestone | Target | Main Outcome | Status |
| :--- | :--- | :--- | :--- |
| **M23** | `v0.3.0` | Interactive external GUI input & window routing | **Verified ([Run #71](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47539760515/job/145735136798))** |
| **M24** | `v0.3.1` | Blocking synchronization & complete stdio redirection | **Verified ([Run #72](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47546778262/job/145757052359))** |
| **M25** | `v0.3.2` | Practical strict-8.3 FAT32 namespace & file operations | **Verified ([Run #75](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47555551138/job/145784847620#step:41:1))** |
| **M26** | `v0.3.3` | Bitmap-backed GUI rendering & pure Ring 3 controls | **Verified ([Run #79](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47577476149/job/145853999553))** |
| **M27** | `v0.3.4` | Third-party utility compatibility (`md4c`, `zlib`, `xxd`) | **Verified ([Run #84](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47594243951/job/145907414005))** |
| **M28** | `v0.3.5` | Desktop-launched external app workflow + Option 2 CI transition | **Verified ([Run #87](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47623642065/job/146000082684))** |
| **M29** | `v0.4.0-rc1` | AMD64 release hardening (`EXTM29`+`EXTM29L`), formal i386 deprecation & archival preservation fork export, refreshed 4-bucket shared-code audit, finalized CI transition policy, PE32-on-AMD64 compatibility plan | **Verified ([Run #91](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47635646610), `1a9725d`, `28/2/0`)** |
| **M30** | **`v0.4.0`** | Release polish, honest branding & zero-delay splash, non-destructive interactive release boot (`apex_mode=release`/`diag`), OOBE/logon bypass, downloadable VM bundle & safe launchers, 4-boot exact-media qualification, docs suite, and guarded prerelease publish | **Candidate implemented (`0.4.0`, untagged); awaits CI Run #92 + `M30-T03` + `M30-T12` + `M30-T14`** |

### Milestone 29 (`v0.4.0`) Deliverables

1. **Integrated AMD64 release validation:** Retain complete M28 desktop workflow (`EXTM28.EXE` **APEX DOC STUDIO**, verified in Run #87) + M1–M27 regression & host oracle gates.
2. **Negative-path & lifecycle hardening (`EXTM29.EXE`, `EXTM29L.EXE`, `tools/run_m29_hardening.py`, `docs/RELEASE_HARDENING_M29_POLICY.md`):** Repeatable dual-boot suite covering missing files/executables (`6/6`), malformed/invalid upstream utility inputs (`6/6`), pipe EOF/broken (`109`)/closed/0B (`4/4`), invalid handles/user pointers/W^X/unsupported (`24` checks, standardized `87` vs `998`), leak-on-exit (`rc=7`) & faulting child (`0xC0000005`) isolation, `5x` full repeated launch/operation/teardown cycles, Boot 2 persistence, `fsck.fat -n`, and host sentinel oracle (`155/155` total negative mutations). Zero new DLL exports (`331` unchanged).
3. **Formal i386 deprecation & archival preservation fork (`tools/export_i386_preservation_repo.sh`, `docs/I386_FREEZE_BASELINE.md`):** Strict ancestry `git bundle` export rooted at `i386-freeze-v0.2.38c` (`42b154e`), archival maintenance status, explicit statement separating frozen baseline from later `main` commits.
4. **Refreshed shared-code audit (`docs/I386_SHARED_CODE_AUDIT.md`):** 4-bucket classification (**B1** i386-kernel-only, **B2** shared with AMD64, **B3** useful to future PE32 compatibility, **B4** host validation), retaining `apex_pe.h`, `base/ntos/mm/pe.c`, `tools/host_pe32test.c`, `tools/mkpe32.py`, and `-m32` host tests. Zero deletions in M29.
5. **Finalized CI transition (`docs/CI_POLICY.md`):** Option 2 retained through `v0.4.0`; explicit 5-point post-`v0.4.0` criteria for dropping `make ARCH=i386` without silently removing PE32 / `-m32` host checks.
6. **Future 32-bit compatibility subsystem plan (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`):** Design & feasibility assessment for running 32-bit PE32 user-mode binaries on AMD64 (**working PE32 execution is not required for `v0.4.0`**).
7. **Release documentation & honest sign-off (`docs/RELEASE_NOTES_v0.4.0.md`):** 4-tier support matrix; `v0.4.0` tagged only after RC1 CI passes and archival repo URL is recorded.

## Post-`v0.4.0` Candidate Tracks (Deferred / Not in `v0.4.0`)

- **Milestone 31 — CI Tier Restructuring *(planned, NOT started in `v0.4.0`)*:** Separate fast per-PR build/unit/smoke checks from full multi-boot QMP/oracle release qualification jobs, parallelize independent QEMU suites, and evaluate post-`v0.4.0` Option 3 `make ARCH=i386` retirement criteria (`docs/CI_POLICY.md` §5) while keeping PE32 and `-m32` host validation mandatory.
- **PE32-on-AMD64 Compatibility Stages W1–W4** (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`): Stage W1 minimal external `EXTHELLO32.EXE` via `KGDT64_R3_CMCODE` + `int 0x2E` + `MM_USER_PROBE_ADDRESS32` + adapted `base/ntos/mm/pe.c`.
- **Optional Bucket B1 Standalone i386 Cleanup PR:** Only after `v0.4.0` criteria in `docs/CI_POLICY.md` §5 are met, keeping PE32 and `-m32` host validation mandatory.
- **Platform Growth:** SMP/APIC & TLB shootdown, AHCI/NVMe DMA storage, FAT32 long filenames (LFN), multiple drive letters, live TCP/IP workloads, named sync/pipes, overlapped I/O, and Ring 3 `.pdata`/`.xdata` SEH unwinding.
- **Out of Scope:** 32-bit kernel-mode drivers (`.sys`) and broad arbitrary Windows/Wine/Qt binary compatibility.
