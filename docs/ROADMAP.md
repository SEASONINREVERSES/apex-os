# Apex OS / Ape X Roadmap (`v0.5.0` – `v0.5.2`)

This roadmap tracks the active **`v0.5.1` (`M51`–`M57`)** development cycle and **`v0.5.2` (Dual Legacy BIOS + UEFI Boot)** goals following the publication of **[Apex OS `v0.5.0`](https://github.com/SEASONINREVERSES/apex-os/releases/tag/v0.5.0)** (`2026-12-19`, annotated tag `v0.5.0` `d01d872c` → `main` `40dd44ea8f2e604d154f05cd6964d067e45f5cee`, immutable RC bundle [Run `50567406560`](https://github.com/SEASONINREVERSES/apex-os/actions/runs/50567406560)). Complete historical milestone records (`M1`–`M50`) and earlier published baselines (`v0.4.0`–`v0.4.5`, frozen `i386-freeze-v0.2.38c`) are preserved in [`docs/HISTORY.md`](HISTORY.md).

## Binding Engineering & Distribution Rules

- **AMD64 Sole Active Kernel:** All active kernel work targets **AMD64 (`x86_64`)** (`ARCH ?= amd64`, GNU Make `4.3+`). Standalone i386 remains frozen at `i386-freeze-v0.2.38c` (`42b154e`, mirrored in [`SEASONINREVERSES/apex-os-i386`](https://github.com/SEASONINREVERSES/apex-os-i386)) with build-only smoke in CI.
- **Out-of-the-Box Upstream Bundling (`v0.5.1+`):** Ship all qualified upstream runtime components (Qt `5.15.2`, Wine `10.0` PE64 DLLs, MIT Tier 2 DLLs, MinGW runtime, and future upstream browsers/libraries) directly in the default release disk image with full `GPL-3.0` / `LGPL-3.0` / `LGPL-2.1` / `MPL-2.0` corresponding-source and license compliance. Disk image and ISO size are not artificially capped.
- **Source-Informed Honesty & Provenance:** Source-informed implementations are never labeled clean-room. Every upstream component is tracked in `third_party/UPSTREAM_MANIFEST.json`, `THIRD_PARTY_LICENSES.md`, and `tools/verify_m31_reuse_controls.py`.
- **ABI & Security Invariants:** Preserve all `331` locked `v0.4.5` core DLL ordinals (WO 5 append-only contract), strict kernel W^X and `EFER.NXE`, zero `KeUserModeCallback()`, and zero-leak Ring 3 teardown (WO 6).
- **Rigorous CI Qualification:** Every new milestone adds dedicated host and/or live QEMU CI verification gates; skipped, blocked, or unverified mandatory checks never count as passed.
- **Release Gate Authority:** Merging, `VERSION` bumps, Git tagging, and GitHub Release publication require green single-SHA CI/RC verification and explicit maintainer authorization.

## Active Development Cycle: `v0.5.1` (`M51` – `M57`)

| Milestone | Scope | Key Deliverables & CI Qualification | Status |
| :--- | :--- | :--- | :--- |
| **M51** | **Out-of-the-Box Integrated Runtime & `512 MiB` Disk** | Expand the release FAT32 disk template (`16 MiB` → `512 MiB`) to make room for upstream runtimes, desktop apps, and browser code/binaries. Bundle upstream ICU-free Qt `5.15.2` (`Qt5Core`/`Gui`/`Widgets`/`Network`, `platforms\qwindows.dll`), Wine `10.0` `SHLWAPI.DLL`/`VERSION.DLL`, `15` MIT Tier 2 DLLs, MinGW runtime DLLs, and launchable Qt app directly in `\APEX\QT5\`. Add `COPYING.LGPL-3.0` and full corresponding-source compliance ([`docs/M51_INTEGRATED_RUNTIME_DESIGN.md`](M51_INTEGRATED_RUNTIME_DESIGN.md)). | **Complete** (PR #9 merged at `b607792`) |
| **M52** | **Win NT Debugging Suite & Writable VFAT LFN** | Pre-flight PE64 import/missing-ordinal auditor (`apex-deps`), in-guest `OutputDebugString` + loader/stub-hit tracer (`[STUB_HIT] DLL!Func`), `.pdata`-based crash stack-trace dumper, and host `gdb` module-base telemetry (`[DBG_LOAD]`). Upgrade VFAT LFN from read-only to **full read/write** with `fsck.fat -n` verification ([`docs/M52_DEBUG_LFN_DESIGN.md`](M52_DEBUG_LFN_DESIGN.md)). | **In Progress** (`m52-debug-lfn`) |
| **M53** | **Live Internet Connectivity (TCP/DHCP/DNS + Winsock 2 + TLS)** | Kernel RFC 793 TCP, DHCPv4 client, and UDP DNS over RTL8139 (and optional `virtio-net` PCI) for QEMU `-netdev user` (SLIRP). Ring 3 `WS2_32.DLL`, `IPHLPAPI.DLL`, and TLS bridge so `Qt5Network.dll`, browsers, and Win NT binaries reach live HTTPS endpoints, backed by deterministic offline peer CI gates + live SLIRP checks. | **Planned** |
| **M54** | **USB `xHCI` Input/Storage + High-Res Display Modes & Clipboard** | Modern PCI `xHCI` (`qemu-xhci`, class `0x0C:0x03:0x30`) host controller, USB HID boot keyboard/mouse (`usb-kbd`, `usb-mouse`) wired into `win32k.sys`, and USB Mass Storage (`BOT`/SCSI) over `APEX_BLOCK_DEV` for removable FAT32 (with LFN) and `ext2` drives (`D:\`, `E:\`) with safe unmount/flush. Also add **`1024x768` / `1280x720` display modes** (BGA + `virtio-gpu` 2D) and **Win32 Clipboard** ahead of M55 apps, all CI-gated in QEMU. | **Planned** |
| **M55** | **Apex File Explorer, Task Manager & Shell Launch** | Build source-informed **Apex Explorer (`APEXEXP.EXE`, informed by Wine `winefile`, ReactOS `explorer`, Explorer++)** supporting internal + removable USB FAT32/`ext2` drives, and **Apex Task Manager (`APEXTMGR.EXE`, informed by ReactOS/Wine `taskmgr`)** backed by kernel PID/module/pool/PFN telemetry, plus `ShellExecuteExW`, QMP-verified at `1024x768`/`1280x720` in CI. | **Planned** |
| **M56** | **Win NT Binary Compatibility Wave** | Expand `NTDLL.DLL`, Wine `10.0` (`ADVAPI32`, `COMCTL32`, `COMDLG32`, `OLE32`, `SHELL32`, `SHCORE`), and `WINMM`/`CRYPT32`/`BCRYPT` CSPRNG to support broader third-party Windows NT PE64 binaries and browser TLS/UI needs, verified by an automated compatibility smoke matrix + WO 6 zero-leak teardown. | **Planned** |
| **M57** | **Browser Bring-Up (Stepping Stone + Firefox-Lineage UXP)** | Reserve `apps/browser/` and ship a live HTTPS stepping-stone browser (NetSurf `GPL-2.0` or Qt `5.15.2` browser) while driving unbranded **UXP (Pale Moon / Firefox-lineage, `MPL-2.0`)** ABI closure against M52's import/stub tracer and M53's Winsock 2/TLS stack, with live QEMU HTTPS rendering CI verification and full `MPL-2.0`/`GPL` corresponding-source packaging. | **Planned** |

## Planned `v0.5.2` Release Goals

- **Dual Legacy BIOS + UEFI Boot:**
  - **Phase 1 (Hybrid ISO + OVMF CI Gate):** Add a Multiboot2 (`0xE85250D6`) header alongside Multiboot v1 (`0x1BADB002`) in `base/boot/amd64/boot64.S` & `main64.c`, expand early direct mapping to `4 GiB`, add `drivers/video/gop_fb.c` (`uefi-gop` linear framebuffer backend), pass Multiboot2 ACPI RSDP to `drivers/acpi/acpi_pm.c`, and build a hybrid BIOS + UEFI ISO using unmodified GNU GRUB `2.14` (`i386-pc` + `x86_64-efi` `\EFI\BOOT\BOOTX64.EFI`) verified under both QEMU BIOS and QEMU `OVMF` in CI.
  - **Phase 2 (Installer GPT + ESP UEFI Disk Boot):** Add GPT + FAT32 EFI System Partition (`\EFI\BOOT\BOOTX64.EFI` + `grub.cfg`) + `ext2` root (plus optional `EF02` BIOS Boot Partition) to `base/setup/install_engine.c` alongside the existing Legacy MBR target, verified by ISO-detached OVMF E2E CI boot tests.

## Future / Post-`v0.5.2` Tracks

- Broader removable/local filesystem compatibility (`ext3`/`ext4` journaling, NTFS, ISO9660) over `APEX_BLOCK_DEV`.
- Native `libqapex` QPA plugin, full-duplex audio capture, and PE32-on-AMD64 (`W1`–`W4`) 32-bit compatibility (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`).
- Termux GNU Make `4.3+` on-device build qualification (currently `unqualified`).
- **Out of Scope:** exFAT (shelved/removed at `d17fef7`), 32-bit `.sys` drivers, Linux driver shims, and unverified bare-metal hardware guarantees.
