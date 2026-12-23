# M60 Design: Dual Legacy BIOS + UEFI Boot (Multiboot2, 4 GiB Early Map, UEFI GOP & OVMF CI)

**Target Release:** `v0.5.2`  
**Branch:** `m60-uefi-multiboot2-gop` (`VERSION=0.5.1` held until `v0.5.2` release authorization)

## 1. Objective

Enable Paragon OS (`AMD64`) to boot cleanly from a **single hybrid ISO** under both **Legacy BIOS** (Multiboot v1 / GRUB `i386-pc`) and **64-bit UEFI** (Multiboot2 / GRUB `x86_64-efi` / QEMU `OVMF`), without breaking any existing BIOS, BGA, `virtio-gpu` 2D, or `v0.5.1` qualification gates.

## 2. Architecture

1. **Dual Multiboot v1 + Multiboot2 Header (`base/boot/amd64/boot64.S`):**
   - Preserves the existing Multiboot v1 header (`0x1BADB002`) verbatim at the start of `.section .multiboot, "a"`.
   - Appends an 8-byte-aligned Multiboot2 header (`0xE85250D6`, architecture `0`, optional framebuffer request tag `800x600x32`, and end tag) within the first 32 KiB of `apex_krnl64.elf`.
2. **4 GiB Early Direct Physical Map (`base/boot/amd64/boot64.S`):**
   - Expands `.boot.bss` low page directories from `1 GiB` (`1` PD, `512` x `2 MiB` pages) to **`4 GiB`** (`4` PDs, `2048` x `2 MiB` pages covering `0x00000000`–`0xFFFFFFFF`), linked into `boot64_pdpt_low[0..3]` for both identity (`0x0..+4 GiB`) and direct physical (`0xFFFF8000'00000000..+4 GiB`) mappings.
   - Ensures OVMF UEFI GOP linear framebuffers (commonly placed above `2 GiB`, e.g., `0x80000000`–`0xFC000000`), Multiboot2 tag structures, and UEFI ACPI tables are immediately addressable at boot while staying well below the `< 8 MiB` kernel ELF physical end bound.
3. **Host-Testable Multiboot2 Tag Parser (`public/include/apex_multiboot2.h`, `base/boot/multiboot2.c`):**
   - Parses Multiboot2 boot info (`magic == 0x36D76289`):
     - Tag `1` (`CMDLINE`) → populates `g_BootCmdline64` (`apex_mode=`, `apex_res=`, `apex_virtio_gpu=`).
     - Tag `8` (`FRAMEBUFFER`) → extracts linear RGB 32-bpp framebuffer address, pitch, width, and height.
     - Tag `12` (`EFI64`) → marks UEFI 64-bit firmware boot (`firmware=uefi`).
     - Tags `14` / `15` (`ACPI_OLD` / `ACPI_NEW`) → extracts RSDP revision (`1` or `2`), OEM ID, and RSDT/XSDT physical address.
4. **UEFI GOP Linear Framebuffer Backend (`public/include/apex_gop_fb.h`, `drivers/video/gop_fb.c`):**
   - Adds `VideoBackendUefiGop = 3` to `VIDEO_BACKEND_TYPE` and widens `VIDEO_MODE_INFO.PhysBase` to `uint64_t`.
   - Maps the UEFI GOP linear framebuffer into `VIDEO_FB_VA_BASE` (`0xFFFF900000000000ULL`) via `Mm64MapPage`.
   - Keeps Legacy BIOS video selection (`virtio-gpu` 2D → BGA fallback) 100% unchanged when booted via Multiboot v1; on UEFI boots without `virtio-gpu`, initializes `VideoBackendUefiGop` cleanly.
5. **ACPI RSDP Handoff & Boot Diagnostics (`drivers/acpi/acpi_pm.c`, `base/ntos/init/main64.c`):**
   - Registers Multiboot2 ACPI RSDP metadata in `drivers/acpi/acpi_pm.c`.
   - Exposes `boot-info` in `apex64-krnl>` emitting:
     ```text
     [BOOT_INFO] protocol=<multiboot1|multiboot2> firmware=<bios|uefi> fb=<gop|bga|virtio|none> res=<W>x<H> acpi_rev=<0|1|2>
     ```

## 3. Qualification & CI Gate (`.github/workflows/m60-uefi-ovmf-boot.yml`)

- **Host Unit Tests (`tools/m60_uefi/host_m60_test.c`):** Verifies Multiboot2 tag parsing (cmdline, GOP framebuffer, EFI64, ACPI v1/v2 RSDP, padding, malformed/truncated bounds) under `-Wall -Wextra -Werror`.
- **Live Dual BIOS + UEFI OVMF QEMU Qualification (`tools/m60_uefi/run_m60_qual.py`):**
  - Builds a single hybrid ISO with `grub-mkrescue` (`i386-pc` + `x86_64-efi` `\EFI\BOOT\BOOTX64.EFI`).
  - Boots the hybrid ISO under **Legacy BIOS** and verifies `protocol=multiboot1 firmware=bios`.
  - Boots the exact same hybrid ISO under **64-bit UEFI OVMF** and verifies `protocol=multiboot2 firmware=uefi`, GOP framebuffer initialization, ACPI RSDP detection, and clean `apex64-krnl>` prompt with zero panics.
