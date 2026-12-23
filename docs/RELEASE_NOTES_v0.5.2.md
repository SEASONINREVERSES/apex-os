# Paragon OS v0.5.2 — Storage, Volume Management & UEFI GPT Overhaul

**Release Tag:** `v0.5.2`  
**Target Architecture:** AMD64 (`x86_64`)  
**License:** MIT (with verbatim third-party `COPYING.GPL-3.0`, `COPYING.GPL-2.0`, `COPYING.LGPL-3.0`, `COPYING.LGPL-2.1`, and `COPYING.MPL-2.0` included)

## Highlights

`v0.5.2` delivers the complete **Storage, Volume Management & UEFI GPT Overhaul (`M61`–`M64`)**, unifying all block storage backends under a single kernel block/volume layer and qualifying ISO-detached UEFI OVMF boot onto GPT AHCI and NVMe disks:

1. **Unified Block & Volume Layer + Ring 3 `DISKPART.EXE` (`M61`):**
   - Introduced `apex_blk` / `apex_vol` (`drivers/storage/blk_core.c`, `drivers/storage/part_mgr.c`) with full MBR and UEFI GPT (CRC32-verified) partitioning, FAT32 and multi-group `ext2` formatting, SSDT Table 2 storage syscalls (`0x2030`–`0x2039`), and Ring 3 `DISKPART.EXE` (`\APEX\DISKPART.EXE`).
   - Migrated ATA PIO, ATAPI CD-ROM, and USB xHCI Mass Storage into `apex_blk`, verified live in QEMU via host `sgdisk --verify`, `fsck.fat -n -v`, and `e2fsck -fn`.
2. **SATA / AHCI 1.3.1 Driver (`M62`):**
   - Added `drivers/storage/ahci.c` (`ahci0..N`, `ahci-info`) supporting 64-bit ABAR MMIO, Command List/FIS/PRDT DMA, `IDENTIFY DEVICE`, `READ/WRITE DMA EXT`, and `FLUSH CACHE EXT`, qualified on QEMU `-machine q35` (`ich9-ahci`).
3. **NVMe 1.4 Driver + ACPI `MCFG` / PCIe ECAM & MSI-X Core Affinity (`M63`):**
   - Added `drivers/bus/pcie_ecam.c` (ACPI RSDP/RSDT/XSDT `MCFG` parser, 16-slot cached 4 KiB ECAM MMIO config access, PCI capability walker, and `PcieConfigureMsixAffinity()` routing MSI-X to the initiating CPU core's Local APIC ID) and `drivers/storage/nvme.c` (`nvme0..N`, `nvme-info`, `mcfg-info`) over 64-bit BAR0 with Admin + I/O SQ/CQ pairs and PRP1/PRP2/PRP-list DMA, qualified on QEMU `-machine q35 -device nvme`.
4. **Unified SCSI Core, VirtIO-SCSI PCI Driver & ISO-Detached UEFI OVMF GPT/ESP Boot (`M64`):**
   - Added `drivers/storage/scsi_core.c` (shared CDB builders and sense/inquiry/capacity parsers), refactored `atapi.c` and USB MSC (`xhci.c`) to share it, and implemented `drivers/storage/virtio_scsi.c` (`vscsi0..N`, `vscsi-info`) qualified on QEMU `-machine q35 -device virtio-scsi-pci`.
   - Fixed UEFI Multiboot2 ACPI XSDT/RSDT handoff into `PcieEcamInitialize()` (`PcieEcamSetAcpiRoot()`) and guarded `Hal64InitPicAndPit()` with `cli`/RFLAGS restore.
   - Added live CI qualification (`m64-uefi-gpt-install`) proving ISO-detached 64-bit UEFI OVMF cold boot on `-machine q35` from Paragon-partitioned/formatted GPT/ESP disks on **both** SATA/AHCI and NVMe.
   - Refreshed `docs/PARAGON_OS_MANUAL.md` with the complete `v0.5.2` storage stack and UEFI/GPT workflow.

## What's Next (`v0.5.3`)
`v0.5.3` focuses on **NT Fundamentals (`M65`–`M68`)**: demand-zero `VirtualAlloc`/VAD, guard-page stacks, dynamic `MSVCRT.DLL` heap, Section objects, 4-state PFN lists, Ring 3 `CRITICAL_SECTION`, Overlapped I/O/IOCP, scalable Shadow SSDT64 GDI tables + 32-bpp DIB Engine, and decoupling the desktop into supervised Ring 3 `PARAGONDESK.EXE`.
