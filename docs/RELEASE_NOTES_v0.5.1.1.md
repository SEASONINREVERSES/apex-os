# Paragon OS v0.5.1.1 — Unified Release Bundle, 11-DLL WO 5 ABI, SPDX Licenses & Dual BIOS/UEFI Boot

**Release Tag:** `v0.5.1.1`  
**Target Architecture:** AMD64 (`x86_64`)  
**License:** MIT (with verbatim third-party `COPYING.GPL-3.0`, `COPYING.GPL-2.0`, `COPYING.LGPL-3.0`, `COPYING.LGPL-2.1`, and `COPYING.MPL-2.0` included)

## Highlights

`v0.5.1.1` is a patch release on the `v0.5.1` line that closes all packaging, ABI-contract, and license-hygiene gaps identified in the post-`v0.5.1` technical audit while incorporating **M60 (Dual Legacy BIOS + 64-bit UEFI Boot)**:

1. **Unified 512 MiB Release Bundle (`M60.5`):**
   - `Makefile`, `tools/release_payload_manifest.json`, and `tools/build_release_bundle.py` now share a single declarative staging manifest so all **11 PE64 DLLs** (`KERNEL32`, `MSVCRT`, `USER32`, `GDI32`, `WS2_32`, `IPHLPAPI`, `SHELL32`, `BCRYPT`, `CRYPT32`, `NTDLL`, `ADVAPI32`) and all Ring 3 apps (`CMD.EXE`, `APEXEXP.EXE`, `APEXTMGR.EXE`, `APEXWEB.EXE`, `EXTM28.EXE`, `WO8QT.EXE`, `XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`) ship directly in the default VM disk image.
2. **WO 5 ABI Enforcement Across All 11 PE64 DLLs:**
   - Added 7 new append-only `base/subsys/contracts/*.exports.json` contracts (`82` exports across `WS2_32`, `IPHLPAPI`, `SHELL32`, `BCRYPT`, `CRYPT32`, `NTDLL`, `ADVAPI32` at non-overlapping image bases `0x1A4000000`–`0x1AA000000`) alongside the `331` locked `v0.4.5` core DLL ordinals.
3. **Verbatim SPDX Root License Compliance:**
   - Replaced the 17-line `COPYING.MPL-2.0` summary notice with the verbatim 373-line SPDX MPL-2.0 license text, added verbatim 339-line root `COPYING.GPL-2.0`, and packaged both in the VM release bundle.
4. **Integrated M52–M60 Single-Session Boot Gate (`.github/workflows/m60-5-unified-bundle.yml`):**
   - Verifies WO 5 ABI across all 11 DLLs (both directory and FAT32 disk) and runs `boot-info`, `cd-info` (ATAPI `D:\` ISO9660), `usb-info` (`xHCI`), `net-dhcp` (SLIRP), `CMD.EXE`, `APEXEXP.EXE`, `APEXTMGR.EXE`, and `APEXWEB.EXE` (live HTTP/1.1 fetch + SHA-256 + LFN cache + Clipboard) with zero pool/PFN leaks in one boot session.
5. **Dual Legacy BIOS + 64-bit UEFI Boot (`M60`):**
   - Added Multiboot2 (`0xE85250D6`) alongside Multiboot v1, `4 GiB` early direct physical mapping, UEFI GOP linear framebuffer backend (`drivers/video/gop_fb.c`), ACPI RSDP handoff (`drivers/acpi/acpi_pm.c`), `boot-info`, and live Dual BIOS + 64-bit UEFI OVMF CI verification.

## What's Next (`v0.5.2`)
`v0.5.2` adopts the **Storage, Volume Management & UEFI Overhaul** (`M61`–`M65`): unified `apex_blk`/`apex_vol` block/volume layer + MBR/GPT partitioning (`DISKPART.EXE` + GUI installer), SATA/AHCI (`q35`), NVMe + PCIe ECAM/MSI-X, unified `scsi_core` + `virtio-scsi`, and UEFI GPT/ESP installed-disk boot under OVMF.
