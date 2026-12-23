# Paragon OS Architecture (`v0.4.5` Published & Post-Release M45 `main` — AMD64 Developer Preview)

Paragon OS is an MIT-licensed (for original Paragon OS code; source-informed components follow repository provenance tracking and are not labeled clean-room), Windows NT-oriented 64-bit (`amd64` / `x86-64`) operating system designed and qualified for QEMU. **AMD64 is the sole actively developed kernel target** (`Makefile`: `ARCH ?= amd64`, requiring **GNU Make `4.3+`** post-M45); the standalone i386 (`x86-32`) kernel is formally deprecated and frozen at tag `i386-freeze-v0.2.38c` (commit `42b154ea93884e05ad7ede6e60aeb91dc2568467`).

## 1. Boot & Multiboot v1 Modes

- **Bootstrap (`base/boot/amd64/boot64.S`):** Loaded by GRUB2 via Multiboot v1 (`0x2BADB002`). Initializes 4-level paging (`PML4`) with a 1 GiB identity mapping (`PML4[0]`), a 1 GiB direct physical map at `0xFFFF800000000000` (`PML4[256]`), and the higher-half kernel image at `0xFFFFFFFF80000000` (`PML4[511]`). Enables `PAE`, `LME`, `NXE`, `SCE`, `WP`, and transitions to 64-bit long mode before calling `KiSystemStartup64(magic, mbi_phys, stack_top)`.
- **Independent ISO-Detached Installed Boot:** In addition to ISO preview boot, `v0.4.5` supports independent `i386-pc` installed boot via unmodified GNU GRUB `2.14` (`GPL-3.0-or-later`, SHA-256 + OpenPGP primary-key verified) onto a disposable VM disk containing Partition 1 (FAT32 boot/GRUB) and Partition 2 (**`ext2`**, sole supported bootable root filesystem).
- **Kernel Command-Line Modes (`base/ntos/init/main64.c`):** Parses the Multiboot v1 command line via the direct physical map before mounting storage:
  - `apex_mode=release` *(default GRUB entry `0`, hotkey `r`)*: Non-destructive boot. Mounts ATA PIO + FAT32 + `\APEX\SYSTEM.HIV`, performs a read-only check of 10 required runtime files under `\APEX\`, renders a zero-delay static splash card when a graphical framebuffer is present, and enters the interactive desktop directly (**skipping prototype OOBE and Winlogon**). Falls back to the serial console (`apex64-krnl>`) if booted headless or when the user exits the desktop.
  - `apex_mode=diag` *(GRUB entry `1`, hotkey `d`)*: Non-destructive boot. Runs the same read-only hive mount and 10-file runtime check, then drops directly to the `apex64-krnl>` diagnostic serial shell (`version`, `release-check`, `clock`, `ls`, `mem`, `disk`, `gui-release`, `shutdown`). Zero FAT32 writes occur unless explicit qualification commands are run.
  - `apex_mode=test` *(GRUB entry `2`, hotkey `t`, or empty command line)*: Internal regression boot path used by the CI test suite against the separate regression disk image (`apex_disk64.img`).

## 2. Executive, Memory Protection & Lifecycle

- **Virtual Memory & Kernel Pool (`base/ntos/mm/amd64/vmm64.c`, `base/ntos/ke/amd64/hal64_bridge.c`):** Strict **W^X** and hardware **NX** enforcement on user mappings (`Mm64AllocUserRegion` rejects RWX requests). Per-process 4-level CR3 address spaces are created, executed, and reclaimed with exact active-page accounting (`Mm64GetActivePages()`). The coalescing tagged kernel pool (`g_Pool64`, `POOL64_SIZE`) is **`2 MiB` (`2,097,152` B)**, with post-teardown live-byte vs. in-cycle peak accounting (`[QUAL64_STATS]`).
- **Fault Containment & Syscalls (`base/ntos/ke/amd64/arch64.c`, `arch64_asm.S`):** Fast `SYSCALL`/`SYSRET` ABI, Ring 3 hardware exception containment (NULL/RO/NX `#PF` cleanly terminates only the faulting process with `STATUS_ACCESS_VIOLATION` / `0xC0000005` instead of crashing the kernel), explicit `STATUS_ACCESS_VIOLATION` (`998`) vs `STATUS_INVALID_PARAMETER` (`87`) pointer validation at syscall boundaries, IRQ restoration on Ring 3 session unwind (M45 WO 6), and **zero `KeUserModeCallback` upcalls**.
- **Preemptive Scheduler (`base/ntos/ke/amd64/sched64.c`, `ctx64.S`):** Round-robin preemptive multitasking driven by PIT IRQ0 (`200 Hz` in desktop/interactive operation) with SSE/FXSAVE state tracking.
- **Resource Lifecycle Reclamation (`docs/WO6_LIFECYCLE_CONTRACT.md`):** Closing or faulting processes deterministically reclaim windows, GDI brushes, DCs, bitmaps, regions, open file handles, find handles, anonymous pipe ends, child process records, synchronization objects, pool allocations, and page frames — verified with zero leaks across steady-state cycles and same-boot post-fault BGA desktop recovery in M45 WO 6.

## 3. User-Mode PE32+ Subsystem (`331` Unique Exports)

User-mode applications are standard 64-bit Windows PE32+ images compiled with `x86_64-w64-mingw32-gcc` and dynamically linked against four Paragon OS core DLLs (checked statically by `tools/check_pe64_imports.py` and enforced at the ABI contract level separately by M45 WO 5, including `IMAGE_FILE_RELOCS_STRIPPED` fixed-base refusal):

| DLL | Unique Exports | Key Scope | Structural Invariant |
|---|---|---|---|
| `KERNEL32.DLL` | `108` | Files, directories, FindFirst/Next, anonymous pipes, `CreateProcessA`, wait/sync, heap/VM, console I/O | Locked WO 5 ABI contract |
| `MSVCRT.DLL` | `159` | Buffered `stdio`, memory, strings, `qsort`/`bsearch`, error/exit/process helpers | Supports unmodified upstream C apps (`2 MiB` heap arena) |
| `USER32.DLL` | `42` | Window classes, message loop, hit-testing, controls, keyboard/mouse input | Zero cross-import on `GDI32.DLL` |
| `GDI32.DLL` | `22` | Device contexts, brushes, text, clipping regions, DIB/bitmap blits | Strictly **2 PE sections** (`.text` + `.edata`) |

- **Featured Application (`\APEX\EXTM28.EXE` — APEX DOC STUDIO):** Desktop-launched PE32+ GUI app with reusable controls, bitmap swatches, and blocking anonymous stdin/stdout/stderr pipe orchestration over three unmodified pinned upstream C utilities:
  - `MD2HTML.EXE` (`mity/md4c` `v0.6.0`, MIT)
  - `MINIGZIP.EXE` (`madler/zlib` `v1.3.2`, zlib)
  - `XXD.EXE` (`vim/vim` `v9.1.1616`, Vim)
- **Internal Prototypes (Not Upstream Libraries):** `lib/apex_compat/wine_dll_m38.c` and frozen `lib/apex_compat/qt_widgets_m39.c` are internal Paragon-native C11 prototypes; genuine upstream Wine PE64 DLLs and upstream Qt are deferred to `v0.5.0` (M48–M49).

## 4. Storage, Networking, Audio, Registry & Display

- **Storage (`drivers/storage/ata_pio.c`, `drivers/fs/fat32.c`, `drivers/fs/ext2.c`):**
  - **FAT32 runtime/user volume:** IDE ATA PIO driver backed by a `16 MiB` MBR-partitioned FAT32 image (`partition 1` at LBA `2048`, 1 MiB offset, 4 KiB clusters, **strict 8.3 filenames**; depth `<= 8`, dual `FAT1`/`FAT2` + rollback, FSInfo sync). Verified against rootless `fsck.fat -n` and `mtools`.
  - **`ext2` installed root volume:** Writable `ext2` revision 1 driver (`drivers/fs/ext2.c`) serving as the **sole supported bootable root filesystem** for the M41/M42 `ext2`-only installation engine & graphical installer wizard, verified with `e2fsck -fn`. **exFAT (M40) is shelved indefinitely and removed (`exfat=SHELVED_REMOVED`).**
- **Networking & Audio (`net/ndis/ndis.c`, `net/tcpip/net_stack_m36.c`, `drivers/audio/ac97_audio.c`, `drivers/audio/ac97_hw_m44.c`):**
  - **Networking:** QEMU RTL8139 (`0x10EC:0x8139`, `RCR=0x0000000F` `WRAP=0` modulo-8192 RX ring) qualified in CI for **isolated-peer UDP only** (no Ring 3 Winsock TCP/DNS/DHCP, hardware `e1000`, on-wire DHCPv4/DNS, or live Internet qualification).
  - **Audio:** QEMU Intel ICH AC'97 (`0x8086:0x2415`) qualified for **playback-only** 48 kHz stereo `S16_LE` PCM output; capture / full-duplex audio is deferred.
- **Registry (`base/ntos/cm/cm.c`, `lib/apex_cmlib/cmlib.c`):** Read-only mount of binary `APXH v1` hive `\APEX\SYSTEM.HIV` on release boot (with transactional registry primitives tested in M35).
- **Graphics & Input (`drivers/video/bga_fb.c`, `drivers/input/ps2_input.c`, `windows/core/win32k.c`, `shell/desktop.c`, `apps/clock_app.c`):**
  - **Published `v0.4.5` & M45 `main` display:** Bochs/QEMU BGA `800x600x32` double-buffered linear framebuffer mapped at `0xFFFF900000000000`, PS/2 keyboard (IRQ1, modifiers/chords/`F1`–`F12`) and relative PS/2 mouse (IRQ12) with IRQ locking, CMOS RTC Clock (`apps/clock_app.c`), compiled DejaVu glyph pack (`font.c`), and GNOME Adwaita ARGB icon pack (`icon.c`).
  - **Unreleased M46 display modes (open PR #2 / `m46-virtio-gpu-2d` only):** Adds PCI `virtio-gpu-pci` 2D (`800x600x32`, `B8G8R8X8_UNORM`, 2D-only) scanout (`drivers/video/virtio_gpu.c`) with automatic fallback to BGA on missing device (`no_device`) or forced init failure (`apex_virtio_gpu=fail`, or `apex_virtio_gpu=off`). No 3D acceleration, dynamic mode resize, or physical-GPU display support is qualified.
- **Driver Foundation (`base/ntos/io/`, `third_party/imported/ros-null-drv/null.c`):** M32 NT-oriented driver primitives plus unmodified ReactOS `null.c` (`GPL-2.0-or-later`) proof port.

## 5. Retained Shared & PE32 Compatibility Infrastructure

Although the standalone i386 kernel is deprecated, zero i386 source files have been deleted. Shared definitions (`public/include/apex_pe.h`), the PE32 loader (`base/ntos/mm/pe.c`), and 32-bit host tests/fuzzers (`tools/host_pe32test.c`, `tools/host_ldrtest.c`, `tools/host_ldrfuzz.c`) remain actively maintained and required in CI to support future PE32-on-AMD64 (`WoW64`-style) work. See `docs/I386_SHARED_CODE_AUDIT.md` and `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`.
