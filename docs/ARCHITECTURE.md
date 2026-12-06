# Apex OS Architecture (`v0.4.0` — AMD64 Developer Preview)

Apex OS is a clean-room, MIT-licensed, Windows NT-inspired 64-bit (`amd64` / `x86-64`) operating system designed and qualified for QEMU. As of Milestone 29 / `v0.4.0`, **AMD64 is the sole actively developed kernel target**; the standalone i386 (`x86-32`) kernel is formally deprecated and frozen at tag `i386-freeze-v0.2.38c` (commit `42b154ea93884e05ad7ede6e60aeb91dc2568467`).

## 1. Boot & Multiboot v1 Modes

- **Bootstrap (`base/boot/amd64/boot64.S`):** Loaded by GRUB2 via Multiboot v1 (`0x2BADB002`). Initializes 4-level paging (`PML4`) with a 1 GiB identity mapping (`PML4[0]`), a 1 GiB direct physical map at `0xFFFF800000000000` (`PML4[256]`), and the higher-half kernel image at `0xFFFFFFFF80000000` (`PML4[511]`). Enables `PAE`, `LME`, `NXE`, `SCE`, `WP`, and transitions to 64-bit long mode before calling `KiSystemStartup64(magic, mbi_phys, stack_top)`.
- **Kernel Command-Line Modes (`base/ntos/init/main64.c`):** Parses the Multiboot v1 command line via the direct physical map before mounting storage:
  - `apex_mode=release` *(default GRUB entry `0`, hotkey `r`)*: Non-destructive boot. Mounts ATA PIO + FAT32 + `\APEX\SYSTEM.HIV`, performs a read-only check of 10 required runtime files under `\APEX\`, renders a zero-delay static splash card when a BGA framebuffer is present, and enters the interactive desktop directly (**skipping prototype OOBE and Winlogon**). Falls back to the serial console (`apex64-krnl>`) if booted headless or when the user exits the desktop.
  - `apex_mode=diag` *(GRUB entry `1`, hotkey `d`)*: Non-destructive boot. Runs the same read-only hive mount and 10-file runtime check, then drops directly to the `apex64-krnl>` diagnostic serial shell (`version`, `release-check`, `ls`, `mem`, `disk`, `gui-release`, `shutdown`). Zero FAT32 writes occur.
  - `apex_mode=test` *(GRUB entry `2`, hotkey `t`, or empty command line)*: Internal regression boot path used by the M1–M29 CI test suite against the separate regression disk image (`apex_disk64.img`).

## 2. Executive & Memory Protection

- **Virtual Memory (`base/ntos/mm/amd64/vmm64.c`):** Strict **W^X** and hardware **NX** enforcement on user mappings (`Mm64AllocUserRegion` rejects RWX requests). Per-process 4-level CR3 address spaces created, executed, and reclaimed with exact active-page accounting (`Mm64GetActivePages()`).
- **Fault Containment & Syscalls (`base/ntos/ke/amd64/arch64.c`, `arch64_asm.S`):** Fast `SYSCALL`/`SYSRET` ABI, Ring 3 hardware exception containment (NULL/RO/NX `#PF` cleanly terminates only the faulting process with `STATUS_ACCESS_VIOLATION` / `0xC0000005` instead of crashing the kernel), explicit `STATUS_ACCESS_VIOLATION` (`998`) vs `STATUS_INVALID_PARAMETER` (`87`) pointer validation at syscall boundaries, and **zero `KeUserModeCallback` upcalls**.
- **Preemptive Scheduler (`base/ntos/ke/amd64/sched64.c`, `ctx64.S`):** Round-robin preemptive multitasking driven by PIT IRQ0 (`200 Hz` in desktop/interactive operation) with SSE/FXSAVE state tracking.
- **Resource Lifecycle Reclamation:** Closing or faulting processes automatically reclaim windows, GDI brushes, DCs, bitmaps, regions, open file handles, find handles, anonymous pipe ends, child process records, synchronization objects, and page frames.

## 3. User-Mode PE32+ Subsystem (`331` Unique Exports)

User-mode applications are standard 64-bit Windows PE32+ images compiled with `x86_64-w64-mingw32-gcc` and dynamically linked against four clean-room DLLs (verified on every push by `tools/check_pe64_imports.py`):

| DLL | Unique Exports | Key Scope | Structural Invariant |
|---|---|---|---|
| `KERNEL32.DLL` | `108` | Files, directories, FindFirst/Next, anonymous pipes, `CreateProcessA`, wait/sync, heap/VM, console I/O | Clean-room IAT forwarding |
| `MSVCRT.DLL` | `159` | Buffered `stdio`, memory, strings, `qsort`/`bsearch`, error/exit/process helpers | Supports unmodified upstream C apps |
| `USER32.DLL` | `42` | Window classes, message loop, hit-testing, controls, keyboard/mouse input | Zero cross-import on `GDI32.DLL` |
| `GDI32.DLL` | `22` | Device contexts, brushes, text, clipping regions, DIB/bitmap blits | Strictly **2 PE sections** (`.text` + `.edata`) |

- **Featured Application (`\APEX\EXTM28.EXE` — APEX DOC STUDIO):** Desktop-launched PE32+ GUI app with reusable controls, bitmap swatches, and blocking anonymous stdin/stdout/stderr pipe orchestration over three unmodified pinned upstream C utilities:
  - `MD2HTML.EXE` (`mity/md4c` `v0.6.0`, MIT)
  - `MINIGZIP.EXE` (`madler/zlib` `v1.3.2`, zlib)
  - `XXD.EXE` (`vim/vim` `v9.1.1616`, Vim)

## 4. Storage, Registry & Graphics

- **Storage (`drivers/storage/ata_pio.c`, `drivers/fs/fat32.c`):** IDE ATA PIO driver backed by a 16 MiB MBR-partitioned FAT32 image (`partition 1` at LBA `2048`, 1 MiB offset, 4 KiB clusters, **8.3 filenames**). Tested against rootless `fsck.fat -n` and `mtools` host oracles.
- **Registry (`base/ntos/cm/cm.c`, `lib/apex_cmlib/cmlib.c`):** Read-only mount of binary `APXH v1` hive `\APEX\SYSTEM.HIV`.
- **Graphics & Input (`drivers/video/bga_fb.c`, `drivers/input/ps2_input.c`, `windows/core/win32k.c`, `shell/desktop.c`):** Bochs/QEMU BGA `800x600x32` double-buffered linear framebuffer mapped at `0xFFFF900000000000`, PS/2 keyboard (IRQ1) and mouse (IRQ12) queued event streams, compiled DejaVu glyph pack (`font.c`), and GNOME Adwaita ARGB icon pack (`icon.c`).
- **Prototype / Demo Subsystems:** Built-in desktop items labeled `(Demo)` / `*` (File Explorer, offline HTML viewer, PC speaker audio demo, Notepad, Calculator, Paint, Games), the software loopback NDIS stub, the retained OOBE wizard (`base/setup/oobe_gui.c`), and stage-1 setup dry-run (`base/setup/setup_sif.c`) are **not** production features and are documented transparently in `docs/STATUS.md`.

## 5. Retained Shared & PE32 Compatibility Infrastructure

Although the standalone i386 kernel is deprecated, zero i386 source files have been deleted in `v0.4.0`. Shared definitions (`public/include/apex_pe.h`), the PE32 loader (`base/ntos/mm/pe.c`), and 32-bit host tests/fuzzers (`tools/host_pe32test.c`, `tools/host_ldrtest.c`, `tools/host_ldrfuzz.c`) remain actively maintained and required in CI to support future PE32-on-AMD64 (`WoW64`-style) work. See `docs/I386_SHARED_CODE_AUDIT.md` and `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`.
