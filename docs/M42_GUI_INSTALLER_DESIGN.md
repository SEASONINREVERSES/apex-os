> *Historical archive note (2026-12-13 UTC): exFAT integration was subsequently shelved indefinitely and removed from the active tree in favor of future ext3 per owner decision. This historical milestone record is preserved verbatim.*

# Milestone 42 (`0.5.0-rc1`): Graphical Installer & Integrated Acceptance Design

**Provenance:** Original MIT C11 implementation (`public/include/apex_gui_installer.h`, `base/setup/gui_installer.c`, `base/setup/m42_selftest.c`, `tools/host_m42test.c`). No ReactOS or third-party GUI code was imported.

## 1. Architecture & Layering

The M42 graphical installer composes existing qualified Paragon OS subsystems with zero kernel-to-user upcalls (`KeUserModeCallback` count remains `0`):

1. **Display & Windowing (M33 `GdiSurf` + `UserWm`):** Renders a `400x240` 32-bit XRGB wizard surface (`APEX_SURFACE`) inside a managed `UserWm` window (`APEX_WS_VISIBLE`), processing keyboard (`APEX_WM_KEYDOWN`) and pointer (`APEX_WM_LBUTTONDOWN`) events plus `APEX_WM_PAINT` (`UserWmBeginPaint` / `UserWmEndPaint`).
2. **Official `Paragon` Branding (from `1000427698.jpg`):** Renders the `128x128` 4-color RLE logo (`public/include/apex_installer_logo.h`, `base/setup/installer_logo.c`, `FNV1a=0x9C3D7EE6`, split brand green `#10713B` / black `#000000` with white chimp silhouette and `"Paragon"` wordmark) directly into the left sidebar of the installer framebuffer at `(12, 16)` and verifies pixel presence via `GuiInstallerVerifyLogoPixels`.
3. **Installation Engine (M41 `InstallProbeDisk` / `InstallRun` / `InstallVerifyBootTarget`):** Delegates target disk probing, MBR partitioning (`0x0C` FAT32 active boot + `0x83` ext2 default or `0x07` exFAT optional), signed `APEX_BOOT_CONFIG` emission, and post-install independent boot verification directly to the qualified M41 engine.

## 2. Wizard State Machine & Safety Gates

| Page | Controls / Keys | Transition / Gate |
|---|---|---|
| `APEX_GUI_PAGE_WELCOME` | `Enter` / Next, `Esc` / Cancel | Advances to `DISK_SELECT` or sets `Cancelled=TRUE` |
| `APEX_GUI_PAGE_DISK_SELECT` | `Tab` or ext2/exFAT radio clicks, `Backspace` / Back, `Enter` / Next | Toggles `SelectedFs` (`ext2` default, `exFAT` optional) |
| `APEX_GUI_PAGE_CONFIRM_WIPE` | `Space` or Wipe Checkbox click, `Enter` / Install | **Hard Safety Gate:** refuses install (`STATUS_ACCESS_DENIED`, `0` disk writes) unless `ConfirmedWipe == TRUE` |
| `APEX_GUI_PAGE_INSTALLING` | Progress bar (`15% -> 55% -> 85% -> 100%`) | Runs `InstallRun` + `InstallVerifyBootTarget` |
| `APEX_GUI_PAGE_COMPLETE` | `Enter` / Finish | Sets `RebootRequested = TRUE`; boot & logo verified |
| `APEX_GUI_PAGE_ERROR` | `Enter` / Retry, `Backspace` / Back | Entered on fault injection / write failure; rolls back disk so it is non-bootable |

## 3. Integrated Acceptance Scope (`M42-T01`..`M42-T08`)

- **M42-T01:** GUI installer creation, disk probe, and direct framebuffer pixel verification of the official `Paragon` logo (`#10713B` green, `#000000` black, `#FFFFFF` white, `FNV1a=0x9C3D7EE6`).
- **M42-T02:** Keyboard (`Enter`, `Backspace`, `Tab`, `Space`, `Esc`) and mouse click navigation across all wizard pages and filesystem toggles.
- **M42-T03:** Unconfirmed wipe attempt rejected with `STATUS_ACCESS_DENIED` and `0` disk writes.
- **M42-T04:** End-to-end ext2 GUI install reaching `PAGE_COMPLETE` (`100%`), passing `InstallVerifyBootTarget` and external `e2fsck -fn`.
- **M42-T05:** Optional exFAT GUI install (with `APEX_INSTALL_FLAG_EXFAT_QUAL`) passing `InstallVerifyBootTarget` and external `fsck.exfat -n` (in CI where `exfatprogs` is installed).
- **M42-T06:** Integrated acceptance on the GUI-installed ext2 root volume exercising M38 Wine `shlwapi` (`ApexShlwapiPathCombineA`, `ApexShlwapiPathMatchSpecA`), M39 Qt Widgets (`ApexQtInitApp`, text input, ext2 save/re-open round-trip), and a concurrent native `UserWm` window with `0` leaked resources.
- **M42-T07:** Fault injection (`FailAfterWrites=8`) transitions cleanly to `PAGE_ERROR`, leaves the target disk non-bootable, and recovers cleanly on retry.
- **M42-T08:** Repeated lifecycle cycles (`5x`) and 1 MiB kernel parity disk check complete with `0` leaked heap bytes and `0` leaked USER windows.
