# Paragon OS Component Maturity Matrix (`v0.5.1`)

This document summarizes the **published**, **qualified on `main` (`v0.5.1`)**, **planned (`v0.5.2`)**, and **deferred/out-of-scope** status of **Paragon OS** (AMD64). For operating instructions and system requirements, see [`docs/PARAGON_OS_MANUAL.md`](PARAGON_OS_MANUAL.md).

## Status Boundary (`v0.5.1` Complete on `main`)

| Stage | Current State |
| :--- | :--- |
| **Current Release (`v0.5.1`)** | **`M51`–`M59` complete (`17/17` CI gates green):** `512 MiB` integrated Qt `5.15.2` + Wine `10.0` + Tier 2 runtime, Win NT PE64 Debugging Suite + writable VFAT LFN, live SLIRP RTL8139 TCP/DHCP/DNS + `WS2_32.DLL`/`IPHLPAPI.DLL`, USB xHCI 1.1 HID & Mass Storage (FAT32 LFN/`ext2`), `1024x768`/`1280x720` display modes, Win32 Clipboard, `APEXEXP.EXE`, `APEXTMGR.EXE`, `SHELL32.DLL`, ChaCha20 CSPRNG + `BCRYPT`/`CRYPT32`/`NTDLL`/`ADVAPI32`, `APEXWEB.EXE` + UXP staging, full Ring 3 CP/M–DOS `CMD.EXE`, ATAPI CD-ROM + read-only ISO9660 (`D:\`), and [`docs/PARAGON_OS_MANUAL.md`](PARAGON_OS_MANUAL.md). |
| **Earlier Published Releases** | **`v0.5.0`** (`2026-12-19`, [Release `v0.5.0`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.0)), **`v0.4.5`** (`2026-12-14`, [Release `v0.4.5`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.4.5)), **`v0.4.1`**, **`v0.4.0`**, and frozen **`i386-freeze-v0.2.38c`** (`42b154e`, mirrored in `SEASONINREVERSES/paragon-os-i386`). |
| **Planned (`v0.5.2`)** | Dual Legacy BIOS + UEFI boot (GRUB `2.14` Multiboot2 + GOP + 4 GiB early direct map + OVMF CI) and Interactive MBR/GPT Disk Partitioner & Formatter (`DISKPART.EXE` + GUI installer screen). |
| **Future / Post-`v0.5.2`** | KDE Plasma-inspired / ported modular desktop over Qt `5.15.2` + native `win32k.sys` (no X11/Wayland), AHCI/NVMe, `virtio-net`, `ext3`/`ext4`, native `libqapex` QPA, full-duplex audio, PE32-on-AMD64 apps, Termux GNU Make `4.3+` on-device build qualification. |
| **Shelved / Out of Scope** | **exFAT** (shelved/removed at `d17fef7`), 32-bit `.sys` drivers, Linux driver shims, unverified bare-metal hardware guarantees. |

## 1. Architecture & Build Coverage

| Component | amd64 (Active Sole Target) | i386 (Deprecated / Frozen at `v0.2.38c`) | Verification |
| :--- | :--- | :--- | :--- |
| Multiboot v1 -> Protected (PAE) / Long Mode bootstrap | Verified | Verified on frozen tag (`PAE+NX`, `PAE-no-NX`, `no-PAE` halt); manual dispatch on branch | `qemu-system-x86_64` on every push; `qemu-system-i386` on manual dispatch / frozen tag |
| Independent installed `i386-pc` boot (GNU GRUB `2.14`) | Verified (`v0.4.5`, M45, M46) | N/A | 3-VM ISO-detached `run_m44_boot_e2e.py` + `verify_m44_grub_transplant.py` |
| Freestanding GCC + MinGW-w64 kernel & PE builds (GNU Make `4.3+` post-M45) | Verified (`RELEASE` + `RELAY=1`) | Build-only smoke (`make ARCH=i386` Option 2) | Fast Gate, Nightly, RC WO 7 offline double-build; ELF end `< 0x00800000` |
| FAT32 disk image & Registry Hive (`SYSTEM.HIV`) | Verified | Verified (`7` keys, `20` values, `1,452 B`) | `tools/mkdisk.py`, `host_mkhive --verify`, guest mount |
| TJF journaled FS (USA fixup, torn-write, ARIES WAL) | Verified (`3/3`) | Verified on frozen tag (`3/3`) | `host_tjfutil` + guest `[TJF]` PASS |
| Security Reference Monitor (DACL/SACL/Deny precedence) | Verified (`4/4`) | Verified on frozen tag (`4/4`) | Guest `[SE]` PASS |
| COM `IUnknown` vtable ABI self-test | N/A | Verified on frozen tag (`3/3`) | Guest `[COM]` PASS on `i386` |

## 2. Memory Management & Protection

| Capability | amd64 (Active Sole Target) | i386 (Deprecated / Frozen) | Notes |
| :--- | :--- | :--- | :--- |
| Strict W^X image loading & allocation rejection | Verified | Verified on frozen tag | RWX sections, direct RWX `VirtualAlloc`/`VirtualProtect`, and pairwise page-rounded overlaps rejected |
| Hardware NX enforcement | Verified (`EFER.NXE`, bit 63) | Verified on frozen tag (PAE `CR4.PAE=1`, `EFER.NXE=1`) | `docs/I386_MEMORY_PROTECTION_POLICY.md` |
| Dynamic `VirtualAlloc`/`VirtualFree`/`VirtualProtect` & Process Heap | Verified (`[EXTM12_64]`) | Deprecated (not planned) | 64 KiB user VA allocation, atomic `Mm64ProtectUserRegion`, **`POOL64_SIZE` `2 MiB` (`2,097,152` B)** |
| Mid-process failure rollback & PT reclamation | Verified (`[ROLLBACK64]`, `[ADV64]`) | Partial (VAD/frame free) | Sweeps alloc (`0..15`), map (`0..5`), and protect (`0..2`) across 2 MiB PD boundary with `0` leaked frames |
| User-pointer `APEX_TRY` + `ProbeForRead`/`Write` boundary | Verified | Frozen | Standardized `ERROR_INVALID_PARAMETER (87)` vs `ERROR_NOACCESS (998)` across 9 `KERNEL32` path wrappers + kernel syscalls |
| Ring 3 fault isolation (`#PF` -> `0xC0000005`) & WO 6 post-fault recovery | Verified (M45 WO 6 & M46 RC `49858132059` on BGA) | Frozen | Faulting child terminated alone (`0xC0000005`) with `0` leaked pool/PFN/handles; same-boot BGA desktop + `EXTM28.EXE` clean exit verified (independent `EXTM28.EXE` launch/exit on `virtio-gpu` `unverified`) |

## 3. Core PE Loader, CRT, Preemption, Sync, FAT32 & Desktop Compatibility (`M1`–`M30.1`)

| Capability | amd64 (Active Sole Target) | i386 / PE32 Status | Notes |
| :--- | :--- | :--- | :--- |
| Shared `lib/apex_ldr/ldr.c` bounds & overflow safety | Verified (64-bit ASan+UBSan) | **Active (`-m32` host, independent of i386 kernel)** | `host_ldrtest` + `host_ldrfuzz` (`20,000` ops each); WO 5 enforces fixed-base (`IMAGE_FILE_RELOCS_STRIPPED`) refusal |
| Raw PE32 loader `base/ntos/mm/pe.c` (`apex_pe.h`) | N/A (future `PE32_ON_AMD64`) | **Active (`host_pe32test` 64-bit ASan + `-m32`)** | Retained in Bucket **B3/B4** for future PE32-on-AMD64 |
| Runtime DLL loading (`LoadLibraryA`/`GetProcAddress`/`FreeLibrary`) | Verified (`[EXTM12_64]`, `[DEPS64]`) | Deprecated on i386 | Ring 3 `DllMain` outside kernel locks, atomic `LOADING`->`LOADED` commit/rollback |
| Timer-driven preemption & IRQL locking | Verified (`[PREEMPT64]`, uniprocessor) | Cooperative (frozen) | PIT IRQ0 (`200 Hz`), `FXSAVE`/`FXRSTOR`, per-thread `TEB64` `IA32_GS_BASE` |
| Unmodified third-party CLI utilities (`XXD`, `MINIGZIP`, `MD2HTML`) | Verified | Deprecated on i386 | Zero source patches; `11/11` native host `gcc` byte-for-byte oracle parity |
| Preemptive heap & dynamic-loader concurrency (`EXTM17.EXE`) | Verified | Deprecated on i386 | `CRITICAL_SECTION` + Process Heap locks |
| Dual-CR3 child processes, blocking sync & stdio pipes (`EXTM19`, `EXTM24`) | Verified | Deprecated on i386 | `32`-slot Event/Mutex/Semaphore, `sti; hlt; cli` idle halt, deadlock detection, `2,048 B` `stdin`/`stdout`/`stderr` pipes |
| Full-volume strict-8.3 writable FAT32 (`EXTM18`, `EXTM25`) | Verified | Read-only (frozen) | Subdirs depth `<= 8`, dual `FAT1`/`FAT2` rollback, FSInfo sync, rename/move, CWD, `fsck.fat` clean |
| External Ring 3 bitmap GUI, input routing & controls (`EXTM20`, `EXTM21`, `EXTM23`, `EXTM26`) | Verified | Kernel shell only (frozen) | Shadow SSDT64 `32` DCs, `16` DIBs, `16` `HRGN`s, pure Ring 3 `BUTTON`/`EDIT`/`LISTBOX`/`STATIC`, zero `KeUserModeCallback` |
| Desktop-launched external app workflow (`EXTM28.EXE` — **APEX DOC STUDIO**) | Verified | Returns `STATUS_NOT_SUPPORTED` | Integrated desktop acceptance: `12` QMP PPMs, `5/5` host `gcc` oracle match, cold-boot reopen, `0` leaks |
| Negative-path & lifecycle hardening (`EXTM29.EXE` + `EXTM29L.EXE` + WO 6) | Verified | Deprecated on i386 | Negative path suite + WO 6 6-cycle steady-state + `W6FLT.EXE` `#PF` + same-boot BGA desktop + `EXTM28.EXE` |
| Interactive Desktop Polish (`v0.4.1` / `v0.4.5`) & 4-boot exact-media bundle | Published (`v0.4.5` Latest) & active in CI | Build-only smoke (`apps/clock_app.c`) | Double-buffered compositor, PS/2 modifiers/shortcuts, 6-item right-click desktop context menu, CMOS RTC Clock app + clickable UTC chip |

## 4. `M31`–`M46` Subsystem Status

For full M44 evidence links and claim boundaries, see `docs/M44_CAPABILITY_MATRIX.md`.

| Area / Milestone | Primary Files | Status & Provenance Note |
| :--- | :--- | :--- |
| Upstream Reuse Controls & Multi-Tier CI (`M31`) | `third_party/UPSTREAM_MANIFEST.json`, `tools/verify_m31_reuse_controls.py`, `.github/workflows/{ci,nightly,release-candidate}.yml` | **Verified** (`active=6, candidates=12, imported_candidates=1, sentinel=OK`, `8/8` self-test). |
| Shared NT-Oriented Driver Foundation (`M32`) | `base/ntos/io/io_irq_dpc.c`, `base/ntos/io/io_mdl.c`, `base/ntos/io/m32_selftest.c`, `third_party/imported/ros-null-drv/null.c` (unmodified ReactOS `GPL-2.0-or-later`), `tools/host_m32test.c` | **Verified** (host ASan+UBSan + live guest `[M32_DRV_PASS]`). Source-informed interfaces are not labeled clean-room. |
| Software GDI/USER Display Stack (`M33`) | `windows/core/gdi_surf.c`, `windows/core/user_wm.c`, `tools/host_m33test.c` (`M33-T01`–`T13`) | **Verified** (host ASan+UBSan + live guest `[M33_GDI_PASS]`). |
| Storage & Writable `ext2` (`M34`) | `drivers/fs/ext2.c`, `drivers/storage/ata_pio.c`, `tools/host_m34test.c` | **Verified** (sole supported bootable root filesystem; sparse `> 4 GiB` host fixture + `e2fsck` clean in M44-04). |
| Runtime, Loader & Transactional Config (`M35`) | `base/ntos/cm/cm.c`, `lib/apex_rt/m35_selftest.c`, `tools/host_m35test.c` | **Verified** (host ASan+UBSan + live guest `[M35_RT_PASS]`). |
| Networking & Sockets (`M36` / `M44-08`) | `net/ndis/ndis.c`, `net/tcpip/net_stack_m36.c`, `net/tcpip/m44_net_qual.c`, `tools/run_m44_net_audio_qual.py` | **Qualified for QEMU RTL8139 (`0x10EC:0x8139`) isolated-peer UDP only** (`RCR=0x0000000F` `WRAP=0` + `18 × 500 B` UDP RX ring-wrap). Ring 3 Winsock TCP/DNS/DHCP, e1000, on-wire DHCPv4/DNS, and Internet access are **not** qualified. |
| Audio (`M37` / `M44-09`) | `drivers/audio/ac97_audio.c`, `drivers/audio/ac97_hw_m44.c`, `tools/run_m44_net_audio_qual.py` | **Playback-only** — Qualified for QEMU Intel ICH AC'97 (`0x8086:0x2415`) 48 kHz stereo `S16_LE` tone DFT + combined-mute silence + missing-device negative. Capture / full-duplex audio is **deferred**. |
| Wine DLL Prototype (`M38` / `M44-10`) | `lib/apex_compat/wine_dll_m38.c`, `tools/host_m38test.c` | **Internal Paragon-native C11 prototype only** (historical archive banner on `docs/M38_*`). **Upstream Wine DLL binaries are absent and deferred to `v0.5.0` (M48).** |
| Qt Widgets Prototype (`M39` / `M44-10`) | `lib/apex_compat/qt_widgets_m39.c` (**frozen**), `tools/host_m39test.c` | **Frozen internal Paragon-native C11 prototype only** (historical archive banner on `docs/M39_*`). **Upstream Qt libraries are absent and deferred to `v0.5.0` (M49).** |
| exFAT Volume Support (`M40`) — **Shelved / Removed** | *(removed from active tree `2026-12-13` UTC, `d17fef7`)* | **Shelved indefinitely and removed** per owner decision in favor of future `ext3`. Guarded by `exfat=SHELVED_REMOVED`. Archive in `docs/M40_*`. |
| Installation Engine & Independent Boot (`M41` / `M44-04`) | `base/setup/install_engine.c`, `base/setup/installer_logo.c`, `tools/{fetch_m44_grub.sh,verify_m44_gpg.py,build_m44_grub_stages.sh,verify_m44_grub_transplant.py,run_m44_boot_e2e.py}` | **Qualified** (`FAT32` + `ext2` sole bootable root; non-`ext2` rejected pre-write with `STATUS_NOT_SUPPORTED`; unmodified GNU GRUB `2.14`; 3-VM ISO-detached boot E2E). |
| Graphical Installer (`M42` / `M44-06`) | `base/setup/gui_installer.c`, `base/setup/m42_selftest.c`, `tools/host_m42test.c`, `tools/run_m44_qmp.py` | **Qualified** (`ext2`-only Disk Select, Tab/arrow focus cycling, official `Paragon` logo `0x9C3D7EE6`, 5 interactive QMP PS/2 scenarios / 16 PNGs). |
| Audit Remediation (`M45` WO 1–WO 9) | `Makefile`, `tools/m45_*`, `.github/workflows/{m45-chunk2,m45-wo8-qt-qual,release-candidate}.yml`, `docs/WO6_LIFECYCLE_CONTRACT.md`, `docs/WO8_PE_QT_QUALIFICATION_CONTRACT.md` | **Completed & merged to `main` (`104667f`, PR #1, `2026-12-15`)** — GNU Make `4.3+` grouped targets (WO 3), Windows/Apex PE64 parity (WO 4), ABI contract enforcement (WO 5), zero-leak lifecycle & BGA post-fault desktop (WO 6), offline double-build media repeatability (WO 7), scoped WO 8 PE Qt closure gap analysis (`49541592242`). |
| Virtio-GPU 2D & BGA Fallback (`M46`, **Unreleased / Open PR #2**) | `drivers/video/virtio_gpu.c`, `drivers/video/bga_fb.c`, `tools/m46_virtio_gpu/run_m46_qual.py`, `.github/workflows/m46-virtio-gpu.yml` *(on branch `m46-virtio-gpu-2d`)* | **Implemented & CI-validated on open PR #2 (not merged/released)** — 2D-only `800x600x32` scanout, BGA fallback (`no_device` & `apex_virtio_gpu=fail`), deterministic offline `APEX_BUILD_ID`. Run `49866969791` (`f76d811`) PASS (`M46-T01`–`T07`); RC Run `49858132059` (`5ddd3d4`) PASS (offline WO 7 + M30 + BGA WO 6 + `M46-T08`). Independent post-fault `EXTM28.EXE` launch/exit on `virtio-gpu` is **`unverified`**. No 3D, dynamic-resize, or physical-GPU claims. |

## 5. Exported Compatibility Surface & Historical M44 Self-Test Totals

- **PE32+ DLL exports (`331` total unique exports):** `KERNEL32.DLL` (`108`), `MSVCRT.DLL` (`159`; `CRT_HEAP_ARENA_SZ` `2 MiB`), `USER32.DLL` (`42`; no cross-import on `GDI32.DLL`), `GDI32.DLL` (`22`; strictly `2` PE sections `.text` + `.edata`). **Note:** Printed ABI totals alone are not enforcement; live ABI & fixed-base refusal enforcement is verified separately by **M45 WO 5** (`m45-chunk2.yml`).
- **Declarative `.spec` stub exports (`host_specgen`):** `116` stubs (`ntdll.dll`: `18`, `user32.dll`: `26`, `kernel32.dll`: `28`, `gdi32.dll`: `16`, `advapi32.dll`: `11`, `ws2_32.dll`: `17`).
- **Static import audit (`tools/check_pe64_imports.py`):** **`15` PE32+ images** (`649` imports resolved cleanly).
- **Historical M44 negative mutation self-test ledger (`295/295` total; `286/286` automatic + `9/9` manual i386 dispatch):** Recorded at `v0.4.5` (`3f562b1` / Run #142); see `docs/CI_POLICY.md` §4 for the preserved M44 ledger and separate M45/M46 suites.
- **Boot-Banner & Build-ID Note:** Immutable frozen tag `i386-freeze-v0.2.38c` (`42b154e`) preserves historical `Auberon-OS v0.2.33` banner verbatim; `VERSION` and `public/include/apex_types.h` remain at `0.4.5` (`Paragon OS v0.4.5`) across published `v0.4.5`, merged M45 (`104667f`), and open PR #2 (`f76d811`, which adds `[BOOT64] build_id=git-<sha> version=0.4.5`).
