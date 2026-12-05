# Auberon-OS Roadmap (`v0.2.39-m22`)

This roadmap supersedes the legacy pre-CI Phase 1–16 plan and reconciles verified milestone status through **Milestone 22**.

## Architecture Strategy

- **Primary target:** **AMD64 (`x86_64`)** is the default build architecture (`ARCH ?= amd64`) and the primary target for all new features, external Win32/CRT/GUI compatibility work, and release acceptance.
- **Frozen i386 baseline:** **i386 (`x86-32`)** is frozen at tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`, [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)). No new features or AMD64 parity are promised; `main` may diverge. See `docs/I386_FREEZE_BASELINE.md` and `docs/CI_POLICY.md`.
- **32-bit apps on AMD64 (WOW64):** Separate decision; remains **deferred / undecided**.
- **i386 fix policy:** Only verified security fixes, upstream toolchain reproduction fixes, and baseline documentation corrections are accepted on `i386-frozen`.

## Completed & Verified Milestones

| Milestone | Scope | Verification |
| :--- | :--- | :--- |
| **M1–M11** (`v0.2.0`–`v0.2.26`) | Dual-arch bootstrap, PE/DLL loader (`lib/apex_ldr/ldr.c`), strict W^X & `EFER.NXE`, rollback & PT reclamation, dependency cycles, adversarial sweeps, ASan+UBSan + `-m32` fuzzers, `isa-debug-exit` CI harness, first external MinGW-w64 `EXTHELLO.EXE` | Verified green in CI |
| **M12** (`v0.2.27`) | Dynamic `VirtualAlloc`/`VirtualFree`/`VirtualProtect`, Process Heap, runtime `LoadLibraryA`/`GetProcAddress`/`FreeLibrary` (`EXTM12.EXE`) | Verified green in CI |
| **M13** (`v0.2.28`) | Read-only FAT32 file input & `MSVCRT.DLL` CRT-linked target (`EXTCKSUM.EXE`, `CRC32=0x6F794936`) | Verified green in CI |
| **M14** (`v0.2.29`, flake fix `v0.2.38b`) | Uniprocessor `200 Hz` PIT Ring 3 preemption (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `GS_BASE`), IRQL spinlocks (`PREEMPT64`) | Verified green in CI ([Run #68](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47524857618/job/145689021432), [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M15** (`v0.2.30`, fallbacks `v0.2.32`) | i386 3-level PAE paging & hardware NX enforcement (`pentium3,+nx`, `pentium3` fallback, `pentium` no-PAE halt) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M16** (`v0.2.31`–`v0.2.32`) | Unmodified third-party `vim/src/xxd/xxd.c` (`v9.1.1616`, `XXD.EXE`) with strict byte-for-byte output oracle | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M17** (`v0.2.33`–`v0.2.34`) | Preemptive heap & coordinated dynamic-loader concurrency (`EXTM17.EXE`, `LOADING`/`UNLOADING` rules) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M18** (`v0.2.35`–`v0.2.35h`) | Writable FAT32 `\APEX\<8.3>` files, FSInfo sync, injected write fault rollback, rootless `fsck.fat`/`mcopy`, fresh-boot persistence (`EXTM18.EXE`) | Verified green in CI ([Run #65](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47500966843/job/145614665691), [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M19** (`v0.2.36`) | Isolated dual-CR3 child processes & `2,048 B` kernel anonymous stdout pipes (`EXTM19.EXE` + `EXTM19C.EXE`) | Verified green in CI ([Run #65](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47500966843/job/145614665691), [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M20** (`v0.2.37`) | Pure Ring 3 `USER32.DLL` (`27` exports) + `GDI32.DLL` (`12` exports) external GUI (`EXTM20.EXE`) + headless QMP PPM P6 verification | Verified green in CI ([Run #66](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47520193394/job/145674612021), [Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)) |
| **M21** (`v0.2.38`–`v0.2.38c`) | Integrated end-to-end `XXD.EXE` -> pipe -> writable FAT32 -> concurrent thread -> injected faults -> Ring 3 GUI summary -> fresh-boot persistence (`EXTM21.EXE`) | Verified green in CI ([Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952), `17/17` steps, `2m 57s`) |
| **M22** (`v0.2.39-m22`) | Freeze i386 at `i386-freeze-v0.2.38c` (`42b154e`), establish AMD64-first default & policies, reconcile doc/CI drift, harden M21 overlap/backpressure/full-frame teardown (`3x` CI runs), complete shared-code audit (zero i386 code deleted) | Pending M22 CI run |

## Upcoming Candidate AMD64 Milestones (Post-M22)

1. **Interactive GUI input & multi-window routing:** PS/2 mouse hit-testing/click messages, window focus/z-order, child controls, and DIB/bitmap blitting for external Ring 3 PE32+ apps.
2. **Storage & filesystem expansion:** FAT32 delete/rename/subdirectories (and/or LFN) plus DMA/AHCI block driver beyond ATA PIO.
3. **Process & IPC depth:** Stdin/stderr pipe redirection, environment blocks, multi-process wait (`WaitForMultipleObjects`), and synchronization primitives (`Event`, `Mutex`, `Semaphore`).
4. **Expanded third-party utilities:** Additional unmodified C console utilities verifying broader `MSVCRT.DLL` / `KERNEL32.DLL` fidelity.
5. **Reassess temporary i386 CI smoke checks** after `3–5` AMD64 milestones (`docs/CI_POLICY.md`, `docs/I386_SHARED_CODE_AUDIT.md`).
6. **Deferred longer-term topics:** SMP / APIC / TLB shootdown, live TCP/IP socket workloads, Wine/Qt user-space staging, and WOW64 (32-bit apps on AMD64).
