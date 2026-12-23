> *Historical archive note (2026-12-13 UTC): exFAT integration was subsequently shelved indefinitely and removed from the active tree in favor of future ext3 per owner decision. This historical milestone record is preserved verbatim.*

# Paragon OS Milestone 41 (`0.4.12`) Report — Installation Engine & Independent Boot

## 1. Summary

Milestone 41 (`0.4.12` target; `VERSION` held at `0.4.1`) delivers the original MIT C11 **installation engine and independent installed boot verifier** (`public/include/apex_install.h`, `base/setup/install_engine.c`, `base/setup/m41_selftest.c`, `tools/host_m41test.c`) along with the embedded official **`Paragon` installer logo** (`public/include/apex_installer_logo.h`, `base/setup/installer_logo.c`, `128x128` 4-color RLE from `1000427698.jpg`, `1,717` B, `FNV1a = 0x9C3D7EE6`, wired into `base/setup/oobe_gui.c` and deployed to `/apex/brand/apex_logo.rle`).

## 2. Verification Matrix (`M41-T01`–`T10`)

| Test ID | Description | Offline Sandbox | CI Target (`Verify M41`) |
|---|---|---|---|
| `M41-T01` | Target disk probe, minimum capacity (`>= 4 MiB`), read-only rejection | PASS (`host_m41test`, `m41_selftest`) | Fast Gate + Nightly |
| `M41-T02` | MBR partition table creation & parsing (`0x0C` FAT32 active + `0x83` ext2 / `0x07` exFAT) | PASS (`host_m41test`, `m41_selftest`) | Fast Gate + Nightly |
| `M41-T03` | Partition 1 FAT32 boot BPB + signed `APEX_BOOT_CONFIG` checksum | PASS (`host_m41test`, `m41_selftest`) | Fast Gate + Nightly |
| `M41-T04` | Partition 2 `ext2` format (`e2fsck -fn` PASS) + optional `exFAT` (M40 gate honored) | PASS (`e2fsck=YES`, `fsck_exfat=SKIP_OFFLINE`) | PASS (`e2fsck` + `fsck.exfat`) |
| `M41-T05` | Full payload deployment + byte-exact readback + official `Paragon` logo (`16,384` px) | PASS (`host_m41test`, `m41_selftest`) | Fast Gate + Nightly |
| `M41-T06` | Independent detached installed boot verification (zero install media context) | PASS (`host_m41test`, `m41_selftest`) | Fast Gate + Nightly |
| `M41-T07` | Post-install user data persistence across simulated reboot | PASS (`host_m41test`) | Fast Gate + Nightly |
| `M41-T08` | Unconfirmed wipe refused (`STATUS_ACCESS_DENIED`, `0` writes) | PASS (`host_m41test`, `m41_selftest`) | Fast Gate + Nightly |
| `M41-T09` | Mid-install I/O fault leaves Partition 1 inactive (`0x00`), non-bootable, `0` leaks | PASS (`host_m41test`, `m41_selftest`) | Fast Gate + Nightly |
| `M41-T10` | Clean reinstall increments `Generation` (`1 -> 2`), zero regression on M31–M40 | PASS (`make host-check` 18/18 suites) | Fast Gate + Nightly |

## 3. Provenance & Reuse Decisions

- `public/include/apex_install.h`, `base/setup/install_engine.c`, `base/setup/m41_selftest.c`, `tools/host_m41test.c`: **Original** (Paragon OS MIT license), reusing M34 `ext2.c` and M40 `exfat.c` via `APEX_PART_SLICE`.
- `public/include/apex_installer_logo.h`, `base/setup/installer_logo.c`: **Original** user-supplied **Paragon** brand artwork (`1000427698.jpg`) quantized & RLE-encoded for kernel/installer rendering.

## 4. Known Limitations & Open Items

- **Graphical Installer Wizard (`M42`):** The interactive GUI installer screens (disk picker, partition confirmation, progress bar, and reboot screen displaying the embedded `Paragon` logo) are scheduled for **Milestone 42 (`0.5.0-rc1`)**.
- **Optional exFAT Data Partition:** Remains gated behind M40's `EXFAT_LICENSE_GATE_RESOLVED = 0U` until maintainer confirmation.
