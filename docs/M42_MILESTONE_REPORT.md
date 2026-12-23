> *Historical archive note (2026-12-13 UTC): exFAT integration was subsequently shelved indefinitely and removed from the active tree in favor of future ext3 per owner decision. This historical milestone record is preserved verbatim.*

# Milestone 42 (`0.5.0-rc1`) Report: Graphical Installer & Integrated Acceptance

**Status:** Implemented and locally verified (pending live GitHub Actions CI run on `main`).
**Version Policy:** `VERSION` remains at `0.4.1` until `0.5.0` release qualification completes in M43.

## 1. Deliverables

- `public/include/apex_gui_installer.h` — Original MIT C11 6-page graphical installer wizard API and hit-test geometry.
- `base/setup/gui_installer.c` — Original MIT C11 GUI installer implementation over M33 `GdiSurf` + `UserWm`, M41 `InstallRun` / `InstallVerifyBootTarget`, and the official `Paragon` logo (`1000427698.jpg` -> `128x128` 2-bit RLE, `FNV1a=0x9C3D7EE6`).
- `base/setup/m42_selftest.c` — Kernel-mode AMD64 self-test using a 1 MiB static `.bss` RAM disk, wired into `base/ntos/init/main64.c` (`m42-test` and `APEX_BOOT_TEST` regression boot).
- `tools/host_m42test.c` — Host acceptance suite covering `M42-T01`..`M42-T08`, ASan/UBSan clean, external `e2fsck`/`fsck.exfat`, and integrated M38 Wine + M39 Qt + native GUI execution on the installed ext2 volume.
- `tools/verify_qemu_log.sh` — Added `--m42` and `--m42-self-test` (`6/6`), advancing automated QEMU verification from `250/250` (`241/241` auto) to **`256/256` (`247/247` auto)**.

## 2. Offline Verification Evidence

| Check | Result |
|---|---|
| `make host-check` (19 suites incl. `host_m42test`) | PASS (`52/52` M42-T01..T08, `e2fsck=YES`, `fsck_exfat=SKIP` offline, `logo=0x9C3D7EE6`, `leaks=0`) |
| `host_m42test` under ASan + UBSan | PASS (`52/52`, `0` sanitizer findings, `leaks=0`) |
| `make ARCH=amd64`, `make ARCH=amd64 RELAY=1`, `make ARCH=i386` | PASS (clean link, `-Wall -Wextra -Werror`) |
| `-Wstack-usage=4096 -Werror` on `gui_installer.c` & `m42_selftest.c` | PASS |
| `verify_m31_reuse_controls.py` (`--repo-root .` + `--self-test`) | PASS (`8/8` negative mutations rejected) |
| `verify_qemu_log.sh --m42-self-test` | PASS (`6/6`) |

## 3. Reuse & Provenance Decisions

- **All M42 code (`apex_gui_installer.h`, `gui_installer.c`, `m42_selftest.c`, `host_m42test.c`):** **Original** (MIT, zero upstream code imported).
- **Branding asset (`apex_installer_logo.h`, `installer_logo.c`):** User-supplied official `Paragon` artwork (`1000427698.jpg`), quantized in M41 (`FNV1a=0x9C3D7EE6`).

## 4. Known Limitations & Open Items

- `exfatprogs` (`fsck.exfat`) is skipped in the offline sandbox and verified in live Ubuntu CI (`Verify M42`).
- `EXFAT_LICENSE_GATE_RESOLVED` remains `0U` (read-only default outside explicit qualification flag `APEX_INSTALL_FLAG_EXFAT_QUAL`) pending user patent/licensing sign-off.
- Final clean-rebuild provenance audit and exact-media qualification for `0.5.0` are scheduled in **M43**.
