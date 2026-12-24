# Paragon OS Component Maturity Matrix (`v0.5.3`)

This document summarizes the **published (`v0.5.3`)**, **qualified on `main`**, **planned (`v0.5.4+` / `v0.6.x`)**, and **deferred/out-of-scope** status of **Paragon OS** (AMD64). For operating instructions and system requirements, see [`docs/PARAGON_OS_MANUAL.md`](PARAGON_OS_MANUAL.md).

## Status Boundary (`v0.5.3` Published on `main`)

| Stage | Current State |
| :--- | :--- |
| **Current Release (`v0.5.3`)** | **`M51`–`M68` complete (`28/28` CI gates green, `832d217` / PR #33, [Release `v0.5.3`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.3)):** `512 MiB` integrated Qt `5.15.2` + Wine `10.0` + Tier 2 runtime, Win NT PE64 Debugging Suite + writable VFAT LFN, live SLIRP RTL8139 TCP/DHCP/DNS + `WS2_32.DLL`/`IPHLPAPI.DLL`, USB xHCI 1.1 HID & Mass Storage, `800x600`/`1024x768`/`1280x720` display modes (`virtio-gpu` 2D / UEFI GOP / BGA), Win32 Clipboard, `APEXEXP.EXE`, `APEXTMGR.EXE`, `SHELL32.DLL`, ChaCha20 CSPRNG + `BCRYPT`/`CRYPT32`/`NTDLL`/`ADVAPI32`, `APEXWEB.EXE` + UXP staging, Ring 3 `CMD.EXE`, ATAPI ISO9660 (`D:\`), Dual Legacy BIOS + 64-bit UEFI OVMF GPT/ESP boot, unified `apex_blk`/`apex_vol` (SATA/AHCI, NVMe 1.4, VirtIO-SCSI, MBR/GPT, `DISKPART.EXE`), M65 Memory Manager (VAD, 4-state PFN, Slab Heap, Sections, Pool Tags), M66 Executive Concurrency (IOCP, `ERESOURCE`, WDM PDO→FDO, Kernel Verifier, PE64 Export Hints), M67 `win32k` Scaling (1,024-slot Shadow GDI, zero-copy DIBs, ARGB compositing, per-thread input queues, shell contracts), and M68 Ring 3 Shell Decoupling (`WINLOGON.EXE` + `PRGNDESK.EXE`, Lucovsky SEH, Out-of-Process `'MDMP'` Crash Capture). |
| **Earlier Published Releases** | **`v0.5.2`** (`2026-12-23`, `01343cc`, [Release `v0.5.2`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.2)), **`v0.5.1.1`** (`2026-12-22`, `769126c`), **`v0.5.1`** (`2026-12-21`, `c448910`), **`v0.5.0`** (`2026-12-19`, [Release `v0.5.0`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.5.0)), **`v0.4.5`** (`2026-12-14`, [Release `v0.4.5`](https://github.com/SEASONINREVERSES/paragon-os/releases/tag/v0.4.5)), **`v0.4.1`**, **`v0.4.0`**, and frozen **`i386-freeze-v0.2.38c`** (`42b154e`, mirrored in `SEASONINREVERSES/paragon-os-i386`). |
| **Planned (`v0.5.4+` / `v0.6.x`)** | Modular Qt `5.15.2` + Breeze `QStyle` desktop shell (`PARAGONSHELL.EXE`) over native `win32k.sys`, **Paragon Browser** (UXP/Goanna Win64 integration), software OpenGL fallback (`v0.5.6+`: Mesa Gallium `softpipe` PoC -> `llvmpipe`), hardware-accelerated 3D (`v0.6.x+`: strictly **x86_64 Linux + KVM** hosts via `virtio-gpu-gl` Venus+Zink / VirGL), `virtio-net`, `ext3` journaling, native `libqapex` QPA, full-duplex audio, and PE32-on-AMD64 apps. |
| **Shelved / Out of Scope** | **exFAT** (shelved/removed at `d17fef7`), Android / Termux / mobile container host support or 3D acceleration, 32-bit `.sys` drivers, Linux driver shims, legacy parallel SCSI HBAs, unverified bare-metal hardware guarantees. |

## 1. Architecture & Build Coverage

| Component | amd64 (Active Sole Target) | i386 (Deprecated / Frozen at `v0.2.38c`) | Verification |
| :--- | :--- | :--- | :--- |
| Dual Legacy BIOS (Multiboot v1) + 64-bit UEFI (Multiboot2 + GOP + ACPI RSDP) | Verified (`M60`–`M64`) | Verified on frozen tag (`PAE+NX`, `PAE-no-NX`, `no-PAE` halt); manual dispatch | `qemu-system-x86_64` (`-machine pc` & `-machine q35` OVMF) on every push/PR |
| Independent installed ISO-detached boot (GNU GRUB `2.14` `i386-pc` & `x86_64-efi`) | Verified (`M44` Legacy MBR + `M64` UEFI GPT/ESP on AHCI & NVMe) | N/A | `run_m44_boot_e2e.py` + `run_m64_uefi_gpt_qual.py` (`sgdisk`, `fsck.fat`, `e2fsck`) |
| Freestanding GCC + MinGW-w64 kernel & PE builds (GNU Make `4.3+`) | Verified (`RELEASE` + `RELAY=1`; ELF `756 KiB`, `elf_phys_end=0x00997544 < 8 MiB`) | Build-only smoke (`make ARCH=i386` Option 2) | Fast Gate, Nightly, RC WO 7 offline double-build |
| `512 MiB` FAT32 disk image (writable VFAT LFN) & Registry Hive (`SYSTEM.HIV`) | Verified | Verified (`7` keys, `20` values, `1,452 B`) | `tools/mkdisk.py`, `host_mkhive --verify`, `fsck.fat -n -v`, guest mount |
| TJF journaled FS (USA fixup, torn-write, ARIES WAL) | Verified (`3/3`) | Verified on frozen tag (`3/3`) | `host_tjfutil` + guest `[TJF]` PASS |
| Security Reference Monitor (DACL/SACL/Deny precedence) | Verified (`4/4`) | Verified on frozen tag (`4/4`) | Guest `[SE]` PASS |
| COM `IUnknown` vtable ABI self-test | N/A | Verified on frozen tag (`3/3`) | Guest `[COM]` PASS on `i386` |

## 2. Memory Management, Executive & Protection (`M65`–`M68`)

| Capability | amd64 (Active Sole Target) | i386 (Deprecated / Frozen) | Notes |
| :--- | :--- | :--- | :--- |
| Strict W^X image loading & hardware NX (`EFER.NXE`) | Verified | Verified on frozen tag | Zero `RWE` `LOAD` segments; zero Ring 0 FP/SSE instructions; `ke_cb=0` |
| Per-process VAD tree, 4-state PFN & Commit Charge (`M65`) | Verified (`m65-mm-vad-heap-sections.yml`) | Deprecated | 64 KiB null-guard, demand-zero commit, `Free`/`Zeroed`/`Active`/`Standby` PFN, `mm-stats` |
| Guard-page stacks, slab Process Heap, Sections & Pool Tags (`M65`) | Verified | Deprecated | `STATUS_STACK_OVERFLOW` guard pages, multi-segment `Heap*`/`MSVCRT`, `CreateFileMapping`/`MapViewOfFile` (shared + COW), 4-byte ASCII `pool-tags` |
| Executive concurrency, IOCP, WDM & Verifier (`M66`) | Verified (`m66-exec-sync-hygiene.yml`) | Deprecated | Ring 3 spin `CRITICAL_SECTION`, `ERESOURCE` lock hierarchy, IOCP (`OVERLAPPED` bit-0 bypass), WDM PDO→FDO, RDTSC cycle accounting, opt-in Kernel Verifier, `exec-stats`/`locks`/`m66-selftest` |
| User-pointer `APEX_TRY` + `ProbeForRead`/`Write` & Lucovsky SEH (`M68`) | Verified (`m68-shell-decouple-rc.yml`) | Frozen | Standardized `ERROR_INVALID_PARAMETER (87)` vs `ERROR_NOACCESS (998)`; 1st/2nd-chance SEH filter-before-unwind + `AbnormalTermination()` |
| Ring 3 fault isolation (`0xC0000005`), OOP Crash Capture & WO 6 recovery | Verified (BGA + `virtio-gpu` 2D + `M68`) | Frozen | Out-of-process `'MDMP'` 128 KiB crash capture, `0` leaked pool/PFN/handles, same-boot desktop recovery |

## 3. Core PE Loader, CRT, Storage, Networking & Desktop (`M1`–`M68`)

| Area / Milestone | Primary Files | Status & Verification |
| :--- | :--- | :--- |
| Upstream Reuse Controls & Multi-Tier CI (`M31`, `M45`, `M60.5`) | `third_party/UPSTREAM_MANIFEST.json`, `tools/verify_m31_reuse_controls.py`, `tools/release_payload_manifest.json`, `.github/workflows/*.yml` | **Verified** (`28` CI qualification gates + Nightly + RC; WO 5 11-DLL ABI contracts; WO 7 digest-pinned offline double-build). |
| Shared `lib/apex_ldr/ldr.c` & PE32 (`base/ntos/mm/pe.c`) | `lib/apex_ldr/ldr.c`, `base/ntos/mm/pe.c`, `tools/host_{ldrtest,ldrfuzz,pe32test}.c` | **Verified** (64-bit ASan+UBSan + `-m32` host fuzzers `20,000` ops; `O(1)` export hint-index + `.local` probing; fixed-base refusal). |
| Display: `virtio-gpu` 2D, UEFI GOP & BGA (`M46`, `M54`, `M60`) | `drivers/video/{virtio_gpu,gop_fb,bga_fb}.c` | **Verified** (`800x600`, `1024x768`, `1280x720` 32-bpp; automatic `virtio-gpu` -> GOP -> BGA fallback; 2D-only). |
| Integrated Runtime: Qt `5.15.2`, Wine `10.0` & Tier 2 (`M47`–`M51`) | `\APEX\QT5\`, `tools/m48_wine_pe64/`, `tools/m49_pe_qt/`, `tools/m51_integrated_runtime/` | **Verified** (`512 MiB` default FAT32 image; ICU-free Qt `5.15.2` `WO8QT.EXE`, Wine `10.0` `SHLWAPI`/`VERSION`, `15` MIT Tier 2 DLLs on BGA & `virtio-gpu` 2D). |
| Win NT PE64 Debugging & Writable VFAT LFN (`M52`) | `tools/apex_deps.py`, `drivers/fs/fat32.c`, `base/ntos/ke/amd64/arch64.c` | **Verified** (`[DBG_LOAD]`, `[ODS]`, `[STUB_HIT]`, `.pdata` `[DBG_CRASH]`/`[DBG_FRAME]`, orphan-free read/write VFAT LFN `fsck.fat -n` clean). |
| Live SLIRP Internet Networking (`M53`, `M66`) | `net/tcpip/`, `subsystems/win32/ws2_32/`, `subsystems/win32/iphlpapi/` | **Verified** (RTL8139 `0x10EC:0x8139`, DHCPv4, ARP, RFC 1035 DNS, TCP/UDP over SLIRP, `WS2_32.DLL`/`IPHLPAPI.DLL`, socket `ReadFile`/`WriteFile` + timeouts). |
| USB xHCI 1.1 HID/MSC & Win32 Clipboard (`M54`) | `drivers/usb/xhci.c`, `windows/core/win32k.c` | **Verified** (PCI `qemu-xhci`, USB keyboard/mouse, USB BOT/SCSI FAT32 LFN & `ext2`, kernel-backed `CF_TEXT`/`CF_UNICODETEXT` clipboard). |
| Native Apps, Crypto & CLI (`M55`–`M58`) | `apps/{explorer,taskmgr,browser,cmd}/`, `subsystems/win32/{shell32,bcrypt,crypt32,ntdll,advapi32}/` | **Verified** (`APEXEXP.EXE`, `APEXTMGR.EXE`, `APEXWEB.EXE` + UXP staging, Ring 3 `CMD.EXE`, ChaCha20 CSPRNG + FIPS 180-4 SHA-256). |
| Unified Storage: `apex_blk`, AHCI, NVMe, VirtIO-SCSI, ATAPI, `DISKPART.EXE` (`M59`, `M61`–`M64`) | `drivers/storage/{apex_blk,ahci,nvme,scsi_core,virtio_scsi,ata_pio,atapi}.c`, `apps/diskpart/diskpart.c` | **Verified** (SATA/AHCI 1.3.1, NVMe 1.4 + ACPI `MCFG`/PCIe ECAM/MSI-X, VirtIO-SCSI 1.0+, ATAPI ISO9660 `D:\`, MBR/GPT + `DISKPART.EXE`, ISO-detached UEFI OVMF GPT/ESP boot on AHCI & NVMe). |
| `win32k` Scaling & Shell Contracts (`M67`) | `windows/core/win32k.c`, `subsystems/win32/{user32,gdi32}/` | **Verified** (`1,024`-slot per-process Shadow GDI table, zero-copy DIBs, GDI batching, GIQ rasterizer, fixed-point ARGB compositing, per-thread input queues with key-up headroom, frosted hung windows, `SPI_SETWORKAREA`/`SHAppBarMessage`/Z-order bands/`RegisterShellHookWindow`, `LastKnownGood` registry rollback). |
| Ring 3 Shell Decoupling & SEH (`M68`) | `apps/winlogon/winlogon.c`, `apps/desktop/paragondesk.c`, `base/ntos/ke/amd64/{m68_seh_winlogon,sys_m68}.c` | **Verified** (`WINLOGON.EXE` crash-only supervisor + 3x `CMD.EXE` fallback, decoupled `PRGNDESK.EXE` shell, 500-cycle WinSE soak, Lucovsky SEH, OOP `'MDMP'` crash capture). |
| Audio (`M37` / `M44-09`) | `drivers/audio/ac97_audio.c`, `drivers/audio/ac97_hw_m44.c` | **Playback-only** — Qualified for QEMU Intel ICH AC'97 (`0x8086:0x2415`) 48 kHz stereo `S16_LE` playback. Capture / full-duplex audio is **deferred**. |
| exFAT Volume Support (`M40`) — **Shelved / Removed** | *(removed from active tree `2026-12-13` UTC, `d17fef7`)* | **Shelved indefinitely and removed** (`exfat=SHELVED_REMOVED`). Archive in `docs/M40_*`. |

## 4. Locked PE32+ DLL Export Contracts (`v0.5.3`)

Enforced append-only by **WO 5** (`m45-chunk2.yml` + `m60-5-unified-bundle.yml`; `0` retired ordinals, preserving all `331` `v0.4.5` core ordinals):

- **`KERNEL32.DLL`:** `234` exports
- **`MSVCRT.DLL`:** `238` exports
- **`USER32.DLL`:** `172` exports (zero cross-import on `GDI32.DLL`)
- **`GDI32.DLL`:** `53` exports (strictly `2` PE sections: `.text` + `.edata`)
- **`WS2_32.DLL`:** `27` exports
- **`ADVAPI32.DLL`:** `13` exports
- **`CRYPT32.DLL`:** `13` exports
- **`NTDLL.DLL`:** `11` exports
- **`SHELL32.DLL`:** `10` exports
- **`BCRYPT.DLL`:** `8` exports
- **`IPHLPAPI.DLL`:** `3` exports
- **Total:** **`782` locked exports across 11 DLLs** (plus upstream Wine `10.0` `SHLWAPI.DLL` & `VERSION.DLL`, `15` MIT Tier 2 DLLs, and ICU-free Qt `5.15.2` in `\APEX\QT5\`).
