# Auberon-OS

Clean-room, MIT-licensed NT-inspired operating system written in freestanding C and assembly (`https://github.com/SEASONINREVERSES/apex-os`).

## Architecture & Support Policy (`v0.2.39-m22`)

- **AMD64 (`x86_64`) is the primary target** and default build configuration (`ARCH ?= amd64`) for all new features, external Win32/CRT/GUI compatibility work, and release acceptance.
- **i386 (`x86-32`) is frozen** at annotated tag **`i386-freeze-v0.2.38c`** (branch `i386-frozen`, commit `42b154e`, verified green in [CI Run #69](https://github.com/SEASONINREVERSES/apex-os/actions/runs/47526285424/job/145693444952)). New features and AMD64 parity are **not** promised on i386, and current `main` may diverge from the frozen snapshot.
- **32-bit application support on AMD64 (WOW64)** is a separate decision and remains **deferred / undecided**.
- **i386 fix policy:** On `i386-frozen`, only verified security fixes, upstream toolchain reproduction fixes, and baseline documentation corrections are accepted. Zero i386 source files were removed in Milestone 22; temporary i386 build/boot smoke checks remain active on `main` pending reassessment after `3–5` AMD64 milestones.

See `docs/I386_FREEZE_BASELINE.md`, `docs/CI_POLICY.md`, and `docs/I386_SHARED_CODE_AUDIT.md` for full details.

## Verified Capabilities (`v0.2.38c` Baseline / `v0.2.39-m22`)

- **AMD64 Long Mode kernel (`4` ASM + `44` C = `48` sources):** 4-level PML4 paging, strict W^X, `EFER.NXE` enforcement, atomic `Mm64ProtectUserRegion`, rollback/page-table reclamation, `200 Hz` PIT Ring 3 preemption (`FXSAVE`/`FXRSTOR`, per-thread `TEB64` `IA32_GS_BASE`), IRQL spinlocks, isolated dual-CR3 child processes, `2,048 B` kernel anonymous pipes, and bounded writable FAT32 (`\APEX\<8.3>`).
- **PE32+ compatibility DLLs (`263` unique exports):** `KERNEL32.DLL` (`86`), `MSVCRT.DLL` (`138`), `USER32.DLL` (`27`, pure Ring 3 message pump, zero `KeUserModeCallback`), `GDI32.DLL` (`12`).
- **Verified external MinGW-w64 PE32+ executables:** `EXTHELLO.EXE`, `EXTM12.EXE`, `EXTCKSUM.EXE`, unmodified third-party `XXD.EXE` (`vim/src/xxd/xxd.c` `v9.1.1616`, exact byte-for-byte oracle), `EXTM17.EXE`, `EXTM18.EXE`, `EXTM19.EXE` + `EXTM19C.EXE`, `EXTM20.EXE` (GUI), and `EXTM21.EXE` (integrated `XXD.EXE` + pipe + writable FAT32 + concurrent thread + injected faults + Ring 3 GUI + fresh-boot persistence).
- **Shared executive & kernel subsystems (`39` C sources):** FAT32, TJF journaled FS (`USA` fixup, torn-write detection, ARIES WAL), Security Reference Monitor (DACL/SACL), registry hive (`SYSTEM.HIV`), LPC/OB/IO, BGA `800x600x32` linear framebuffer + `win32k` compositor, `13` built-in kernel-linked app entrypoints.
- **Automated CI verification:** Host tests (64-bit ASan+UBSan + `-m32` `lib/apex_ldr/ldr.c` 20,000-op fuzzer), `isa-debug-exit` QEMU boots, rootless `fsck.fat`/`mcopy` SHA-256 disk checks, serial-synced headless QMP `screendump` PPM P6 pixel verification (`frame0` bit-exact `480,000 px` teardown), and `54/54` negative log/PPM mutation self-tests.

## Quick Start (Ubuntu x86_64)

Install build and runtime dependencies:

    sudo apt-get install -y gcc-multilib gcc-mingw-w64-x86-64 nasm mtools \
      grub-pc-bin xorriso qemu-system-x86 python3 python3-pil \
      fonts-dejavu-core dosfstools

Build AMD64 (default) and run native Stage-1 host checks:

    make host-check
    make all

Fetch pinned upstream `xxd.c` (for `XXD.EXE`) or optional manifest references:

    bash tools/fetch_m16_xxd.sh
    bash tools/fetch_upstream_qt5_wine.sh

Boot AMD64 in QEMU (headless or graphical):

    bash tools/build_and_boot_amd64.sh
    bash tools/build_and_boot_amd64_gui.sh

Reproduce the frozen i386 baseline from a clean detached git worktree:

    bash tools/verify_i386_freeze.sh i386-freeze-v0.2.38c

## Key Documentation

- `docs/STATUS.md` — Component maturity matrix and export/test counts
- `docs/ROADMAP.md` — Reconciled milestone history and AMD64-first direction
- `docs/I386_FREEZE_BASELINE.md` — Frozen i386 baseline record (`i386-freeze-v0.2.38c`, `42b154e`, Run #69)
- `docs/CI_POLICY.md` — Required vs. temporary CI checks and retirement triggers
- `docs/I386_SHARED_CODE_AUDIT.md` — Full file-by-file shared vs. architecture-specific dependency audit
- `docs/INTEGRATED_WORKFLOW_POLICY.md` — Hardened M21/M22 integrated `XXD.EXE` + pipe + FAT32 + GUI workflow policy

## License

Clean-room code is licensed under the MIT License. See `THIRD_PARTY_LICENSES.md` for third-party font, icon, and utility attribution.
