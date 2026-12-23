# Milestone 54 — USB (xHCI / HID / Mass Storage FAT32 & ext2), 1024x768 & 1280x720 Display Modes, and Win32 Clipboard

## 1. Objectives
1. **High-Resolution Display Modes (`1024x768` and `1280x720`)**:
   - Expand `win32k` backbuffer and BGA / `virtio-gpu` 2D scanout paths from fixed `800x600` to dynamic modes (`800x600`, `1024x768`, `1280x720` at 32-bpp).
   - Add `apex_res=800x600|1024x768|1280x720` Multiboot cmdline option, runtime `VideoSetMode(w, h)`, shell `display-mode <w> <h>`, and live `GetSystemMetrics(SM_CXSCREEN/SM_CYSCREEN)` + `GDI32` screen-info propagation.
2. **Kernel-Backed Win32 Clipboard**:
   - Add SSDT Table 2 clipboard syscalls (`0x2010..0x2016`: `SYSCALL64_CLIP_OPEN`, `CLOSE`, `EMPTY`, `SET`, `GET`, `HAS_FMT`, `ENUM_FMT`) preserving all 331 locked `v0.4.5` ordinals.
   - Support `CF_TEXT` (1), `CF_UNICODETEXT` (13), and custom registered formats up to 64 KiB per format slot, with automatic `CF_TEXT` <-> `CF_UNICODETEXT` synthesis.
   - Append `OpenClipboard`, `CloseClipboard`, `EmptyClipboard`, `SetClipboardData`, `GetClipboardData`, `IsClipboardFormatAvailable`, `EnumClipboardFormats`, and `CountClipboardFormats` to `base/subsys/user32_pe64.c` and `base/subsys/contracts/user32.exports.json` (ordinals 157–164, `locked_in: "m54"`).
3. **USB xHCI (`qemu-xhci`) + HID Input + Mass Storage (`BOT`/SCSI) for FAT32 LFN & `ext2`**:
   - Implement `drivers/usb/xhci.c` (`public/include/apex_usb.h`): PCI class `0x0C/0x03/0x30` discovery, MMIO init, DCBAA, Command/Event Rings, Port Reset, Enable Slot, Address Device, Descriptor Parsing, Configure Endpoint.
   - **USB HID**: Boot-protocol keyboard (`bInterfaceClass=0x03, SubClass=0x01, Protocol=0x01`) and mouse (`Protocol=0x02`) polling injecting directly into `Ps2InjectKeyEvent` and `Ps2InjectMouseDelta`.
   - **USB Mass Storage**: Bulk-Only Transport (`bInterfaceClass=0x08, SubClass=0x06, Protocol=0x50`) CBW/CSW with SCSI `INQUIRY`, `TEST UNIT READY`, `READ CAPACITY(10)`, `READ(10)`, and `WRITE(10)`, exposing an `APEX_BLOCK_DEV` compatible with both `drivers/fs/fat32.c` (with M52 writable LFN) and `drivers/fs/ext2.c`.
   - Shell commands: `usb-info`, `usb-read-test`, `usb-mount-ext2`, `usb-mount-fat32`, `display-mode <w> <h>`.

## 2. Verification & CI Gates
- **Host Unit Tests (`tools/m54_usb/host_m54_test.c`)**: xHCI TRB encoding, HID boot keyboard/mouse report decoding, BOT CBW/CSW & SCSI CDB formatting, Win32 clipboard kernel store (text/Unicode/multi-format), and display mode validation (`800x600`, `1024x768`, `1280x720`, invalid rejections).
- **Live QEMU CI Gate (`.github/workflows/m54-usb-display-clipboard.yml`, `tools/m54_usb/run_m54_qual.py`)**:
  - Boots Paragon OS with `-device qemu-xhci -device usb-kbd -device usb-mouse` + `usb-storage` disks formatted as FAT32 (LFN) and `ext2`, with `apex_res=1024x768` and runtime switch to `1280x720`.
  - Runs Ring 3 `M54TEST.EXE` verifying `GetSystemMetrics`, `OpenClipboard`/`EmptyClipboard`/`SetClipboardData`/`GetClipboardData`/`IsClipboardFormatAvailable` (`CF_TEXT` + `CF_UNICODETEXT`), and live USB xHCI enumeration + FAT32 LFN & `ext2` reads.
