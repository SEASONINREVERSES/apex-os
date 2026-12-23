# Paragon OS `v0.4.1` — Interactive Desktop Polish *(CI-Qualified — Untagged)*

> **Qualification Status:** **`v0.4.1` (Milestone 30.1 — planned roadmap deviation) passed full live CI qualification on commit `8853b08` ([CI Run #94](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47659446191), `31` passed, `2` skipped, `0` failed, `3m 59s` job / `4m 4s` workflow).** **The `v0.4.1` Git tag and GitHub prerelease have NOT been auto-created.** Publish when ready via `tools/publish_v041_release.sh`.

## Release Record

| Field | Value |
| :--- | :--- |
| Product & version | **Paragon OS `v0.4.1`** (Milestone 30.1 — Planned Roadmap Deviation) |
| Release type | **AMD64 Developer Preview** point release (GitHub **prerelease**) |
| License | MIT (see `LICENSE`, `THIRD_PARTY_LICENSES.md`, `NOTICES.txt`) |
| Sole actively developed kernel | **AMD64 (`x86_64`)** (`ARCH ?= amd64`) |
| Preceding qualified `v0.4.0` baseline | Commit `26a8cb7` — [CI Run #93](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47656629110) (`31` passed, `2` skipped, `0` failed; `3m 47s` job / `3m 51s` workflow) |
| Starting M29 hardening baseline | Tag `v0.4.0-rc1`, commit `1a9725d` — [CI Run #91](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47635646610) (`28` passed, `2` skipped, `0` failed) |
| Final qualified `v0.4.1` commit SHA | **`8853b08`** (`main`) |
| Final `v0.4.1` CI qualification run URL | [CI Run #94](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47659446191) ([job `146113366360`](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47659446191/job/146113366360) — **`31/2/0`**, `3m 59s` job / `4m 4s` wf, M30.1 step `23s`, `9` artifacts) |
| Deprecated i386 frozen baseline | Tag `i386-freeze-v0.2.38c`, commit `42b154ea93884e05ad7ede6e60aeb91dc2568467` ([CI Run #69](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47526285424/job/145693444952), `17/17`, `2m 57s`) |
| Archival i386 preservation repository | [`https://github.com/SEASONINREVERSES/paragon-os-i386`](https://github.com/SEASONINREVERSES/paragon-os-i386) (`M30-T03 PASS`, tag object `1f68fac86c64626eccdaf3713d798e5bfa44205f` → `42b154ea93884e05ad7ede6e60aeb91dc2568467`, `68` ancestry commits) |
| Qualified host environment | Linux `x86_64` with QEMU (`qemu-system-x86_64`, `-machine pc -cpu qemu64 -m 256M -vga std`) |
| Windows launcher (`launch-apex-os.bat`) | Included for convenience — **untested on a Windows host in automated CI** |

## Downloadable Assets & Verified SHA-256 Checksums (`8853b08`, Run #94 `m30-release-bundle`, `11.5 MB`)

| Asset | Role | SHA-256 |
| :--- | :--- | :--- |
| `apex-os-v0.4.1-amd64.tar.gz` | Primary Linux/POSIX VM bundle | `117cbd3f32d230d5ecda690fdfbe7913457bba7b09674e8a4dd806b4cbede17e` |
| `apex-os-v0.4.1-amd64.zip` | ZIP archive with identical bytes + `+x` launcher bit | `624fe87a63460eb2fe612906a78ca28480e4cdb25a71634687fb870c58c39bb3` |
| `apex-os-v0.4.1-amd64.iso` | Standalone GRUB2 boot ISO (`release`/`diag`/`test` entries) | `b838933fff3884bdfff44d1ec92751c66a7f8575c563fc93d2023b18caf20cd4` |
| `apex-os-v0.4.1-disk-template.img` | Pristine 16 MiB MBR+FAT32 runtime disk template | `cac4775f15a62f68f2fce8477a01d93c1222ac644c6775120364bc8c86e95b98` |
| `apex-os-v0.4.1-SHA256SUMS.txt` | Top-level `sha256sum -c` manifest | Included inside Run #94 `m30-release-bundle` artifact (`9` files, `zip_parity=True`) |

## Why `v0.4.1` Exists (Roadmap Deviation)

Following manual `M30-T12` interactive QEMU/VNC testing of the `v0.4.0` candidate on Android/AVNC (which also produced the double-buffered rendering & PS/2 IRQ locking fix verified in [CI Run #93](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47656629110)), **Milestone 30.1 (`v0.4.1`)** was inserted before **Milestone 31** to ship core desktop keyboard shortcuts, a right-click context menu, and a live CMOS RTC clock. See `docs/ROADMAP.md` for the full deviation record and the subsequent `0.5.0` work order (`M31`–`M42`).

## What Changed Since `v0.4.0` (`26a8cb7`)

### 1. PS/2 Modifier Tracking & System Key Combos
- Full left/right make & break tracking in `drivers/input/ps2_input.c` for `Shift`, `Ctrl`, `Alt`, `Super`/`Win` (`0xE0 0x5B`/`0x5C`), and `CapsLock` toggle (with autorepeat guard).
- US QWERTY shifted character table (`g_ScancodeShiftTable`) for uppercase letters and symbols across built-in apps.
- Virtual-key decoding for `F1`–`F12` (`0x70`–`0x7B`), `Menu`/`Apps` (`0xE0 0x5D`), and `Win` (`0x5B`).
- Added IRQ-safe `Ps2PopKeyEventEx`, `Ps2GetModifiers`, `Ps2HasSecureAttention`, `Ps2ConsumeSecureAttention`, and `Ps2PopLegacyAppKey` (existing `Ps2PopKeyEvent` preserved).
- Active system shortcuts:
  - **`Win` or `Ctrl+Esc`**: toggle Start menu.
  - **`Alt+Tab`**: cycle active desktop shell windows (`Win32kCycleActiveWindow()`).
  - **`Alt+F4`**: close active desktop shell window, exit any built-in modal app, or post `WM_CLOSE` to focused external PE32+ apps (`EXTM28.EXE`).
  - **`Ctrl+Alt+Del`**: open double-buffered Security dialog (`AppRunSecurityDialog()` — System Info, Clock, Exit to Serial, ACPI Reboot, ACPI Shutdown). Pressing it inside an external PE32+ app posts `WM_CLOSE` for a clean return to the desktop.
  - **`Shift+F10` or `Menu` key**: open desktop context menu at cursor.
  - **`Esc`**: dismiss open context menu or Start menu before exiting to the serial shell.

### 2. Desktop Right-Click Context Menu
- Double-buffered inside `Win32kCompositeDesktop()`, auto-clamped to `800×570` (`176×164`).
- Six items: **Doc Studio (PE64)**, **Clock & Date**, **Control Panel**, **Next Wallpaper**, **Toggle Grid**, and **Refresh Desktop**.

### 3. Live CMOS RTC Clock App & Clickable Taskbar Clock Chip
- New `apps/clock_app.c` (compiled on both AMD64 and deprecated i386 build-smoke targets; zero SSE/floating-point math):
  - `HalReadRtcTime()`: MC146818 CMOS RTC reader (`0x70`/`0x71`) with bounded UIP spin, double-read consistency, BCD/binary decoding, 12h→24h conversion, century byte `0x32`, and Sakamoto integer weekday calculation.
  - `AppRunClockApp()`: double-buffered analog clock face (60-entry fixed-point integer `sin`/`cos` LUT), digital `HH:MM:SS UTC` & `YYYY-MM-DD (Day)` readout, `12H/24H` toggle (`T`), PIT-based stopwatch (`Space` start/pause, `R` reset), and system uptime readout.
  - Release-mode taskbar splits the right badge into `APEX v0.4.1` plus a clickable `HH:MM` UTC clock chip refreshed automatically when the minute rolls over. **Regression-mode taskbar remains pixel-identical** for M20–M28 QMP baselines.
  - New `clock` serial shell command in `apex64-krnl>` printing `[CLOCK] YYYY-MM-DD HH:MM:SS UTC (Day)`.

### 4. Verified Qualification Evidence (Run #94, `8853b08`)
- `M30_BUNDLE_SELF_TEST` `9/9`, `fsck.fat` template `16 files, 190/3828 clusters`, `M30_QUAL_SELF_TEST` `6/6`, `M30_CHECKSUM` `9 files zip_parity=True space_path=OK`, `M30_LAUNCHER` `7/7`.
- `M30_BOOT1 PASS (sm_delta=48706 edit_delta=236)` — live QMP verification of right-click context menu → **Clock & Date** → `Alt+F4`, `Alt+Tab`, `Win`/`Ctrl+Esc`, and `Ctrl+Alt+Del` → `Esc`.
- `M30_BOOT2 PASS (22 files, 197/3828 clusters)` + `M30_ORACLE PASS` (`DOC.HTM=4915B:62410B5E`, `DOC.GZ=2086B:8964B03E`, `HDR.HEX=204B:E08EA347`, `NOTE.TXT=20B:0D0F3F7E`, `STATE.TXT=85B:A4545210`).
- `M30_BOOT3_MISSING rc=35`, `M30_BOOT4_DIAG rc=33` (`clock` serial command, zero disk writes), `VERIFY_QEMU_M30 PASS`, `HARNESS_SELF_TEST_M30 12/12`.
- Preserved all hard invariants: **`331` unique PE32+ DLL exports unchanged**, zero `KeUserModeCallback`, `GDI32.DLL` strictly `2` sections, zero source patches to `XXD.EXE`/`MINIGZIP.EXE`/`MD2HTML.EXE`, M29 sentinel (`ext_m29.c:75`, `978576E4`) untouched, zero i386 source deletions, and `tools/publish_v040_release.sh` retained intact alongside `tools/publish_v041_release.sh`.

## Known Limitations (`v0.4.1`)

- All `v0.4.0` limitations apply (VM-only developer preview, single-user live session without authentication, loopback networking stub, strict 8.3 FAT32 filenames, no Qt 5/Wine, no PE32-on-AMD64 execution yet).
- **Modal built-in & PE32+ apps:** `Alt+Tab` switches between desktop shell windows; modal in-kernel apps (`apps/*.c`) and external Ring 3 PE64 apps still own focus until closed.
- **Relative PS/2 mouse:** Touch/VNC clients (such as AVNC) should use relative/touchpad mouse mode to avoid host/guest cursor offset.
- **UTC only:** Clock reads CMOS RTC directly without timezone offset tables or NTP.
