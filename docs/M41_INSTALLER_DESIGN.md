> *Historical archive note (2026-12-13 UTC): exFAT integration was subsequently shelved indefinitely and removed from the active tree in favor of future ext3 per owner decision. This historical milestone record is preserved verbatim.*

# Paragon OS Milestone 41 (`0.4.12`): Installation Engine & Independent Installed Boot Design

## 1. Evidence-Based Install Layout

- **MBR Partition 1 (`0x0C` FAT32 LBA, Active `0x80`, starting at LBA `64`, `2048` sectors = `1 MiB`):**
  - Keeps the boot path on **FAT32**, which the existing Paragon OS loader already reads natively.
  - Holds a valid FAT32 BPB header at partition sector `0` and a signed `APEX_BOOT_CONFIG` record (`Magic = 'BOT1'`, `Generation`, `BootPartLba`, `RootPartLba`, `RootFsType`, `KernelFnv1a`, `ConfigFnv1a`, `LogoFnv1a`, `Hostname`, `KernelPath`, `HeaderFnv1a`) at partition sector `8`.
- **MBR Partition 2 (starting at LBA `2112` to end of disk):**
  - **Default (`APEX_INSTALL_FS_EXT2`, MBR Type `0x83`):** Writable `ext2` system volume (M34 `Ext2Format`/`Ext2Mount`) containing `/apex/bin/apex64.elf`, `/apex/etc/install.cfg`, `/apex/var/install.log`, and `/apex/brand/apex_logo.rle`.
  - **Optional Data Volume (`APEX_INSTALL_FS_EXFAT`, MBR Type `0x07`):** Large-file `exFAT` volume (M40 `ExfatFormat`/`ExfatMountEx`), strictly honoring M40's `EXFAT_LICENSE_GATE_RESOLVED` safety gate (`STATUS_MEDIA_WRITE_PROTECTED` unless `APEX_INSTALL_FLAG_EXFAT_QUAL` is passed during CI qualification).
- **Zero Filesystem Forking:** `base/setup/install_engine.c` wraps M34's `APEX_BLOCK_DEV` with a lightweight `APEX_PART_SLICE` offset/bounds adapter so M34 `ext2.c` and M40 `exfat.c` operate directly on Partition 2 without duplicating or modifying either driver.

## 2. Atomic Boot-Activation & Safety Gates

- **Explicit Wipe Confirmation (`M41-T08`):** `InstallRun` refuses any disk write unless `APEX_INSTALL_FLAG_CONFIRM_WIPE` is set (`STATUS_ACCESS_DENIED`, `0` sectors written). Undersized (`< 4 MiB`) and read-only disks are rejected cleanly before any mutation.
- **Atomic Boot Activation (`M41-T09`):** `InstallRun` writes an **inactive** MBR (`BootIndicator = 0x00`) first, formats and populates Partition 2, reads back and verifies every deployed file's FNV-1a checksum, writes the signed `APEX_BOOT_CONFIG` to Partition 1, and **only after all checks succeed** commits the active MBR (`BootIndicator = 0x80`). Any mid-install I/O fault leaves the disk non-bootable with zero leaked pool bytes.
- **Independent Installed Boot (`M41-T06`, `M41-T07`):** `InstallVerifyBootTarget` inspects the target disk completely detached from install media, validates the MBR, active FAT32 boot partition, signed `APEX_BOOT_CONFIG`, mounts Partition 2, and verifies kernel, config, and logo checksums.

## 3. Official `Paragon` Installer Logo Asset (`1000427698.jpg`)

- Encoded directly from the official split green (`#10713B`) / black (`#000000`) white-silhouette chimp-with-glasses-and-cigarette **"Paragon"** artwork into a compact `128x128` 4-color RLE C asset (`public/include/apex_installer_logo.h`, `base/setup/installer_logo.c`, `1,717` bytes, `FNV1a = 0x9C3D7EE6`).
- Deployed onto every installed target at `/apex/brand/apex_logo.rle`, wired into `base/setup/oobe_gui.c`, and exposed via `ApexInstallerLogoRender()` for M42's graphical installer.
