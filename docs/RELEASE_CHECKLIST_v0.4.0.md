# Paragon OS `v0.4.0` Release Qualification Checklist (Milestone 30)

- **Target Release:** `v0.4.0` (AMD64 Developer Preview, GitHub **prerelease**)
- **Starting Baseline (M29):** Tag `v0.4.0-rc1`, commit `1a9725d`, CI Run #91 **PASSED** (`28` passed, `2` skipped, `0` failed; `3m 35s` job / `3m 40s` workflow — [Run #91](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47635646610))
- **Final Candidate Commit:** `PENDING` *(populated after candidate push and CI qualification run)*
- **CI Qualification Run:** `PENDING` *(Run #92 expected)*
- **Current Stage Separation:**
  - **Implemented:** M30 code, packaging (`build_release_bundle.py`), launchers, 4-boot qualification harness (`run_m30_qualification.py`), log verifier (`verify_qemu_log.sh --m30`), guarded publisher (`publish_v040_release.sh`), and documentation suite.
  - **Verified (local offline):** `ARCH=amd64` kernel link (`RELEASE` + `RELAY=1`), `i386` `-m32` shared file compile checks (`10/10`), `GDI32.DLL` strictly `2` PE sections, `build_release_bundle.py --self-test` (`9/9`), `run_m30_qualification.py --self-test` (`6/6`), `verify_qemu_log.sh --m30-self-test` (`10/10`), `verify_qemu_log.sh --m29-self-test` (`10/10`).
  - **Verified (full CI exact-media):** `PENDING` (awaiting GitHub Actions run).
  - **Published:** `NO` — tag `v0.4.0` has **not** been created and no GitHub prerelease has been published.

## Allowed Status Values
`pass` | `fail` | `pending` | `not applicable`

## Verification Matrix (`M30-T01` – `M30-T14`)

| Test ID | Deliverable | Requirement | Status | Evidence / Notes |
|---|---|---|---|---|
| **M30-T01** | M30-D01 | M29 starting baseline (`v0.4.0-rc1`, `1a9725d`) and CI Run #91 evidence recorded; VM config and blockers explicitly documented; implemented/verified/published separated. | **pass** | Recorded in `docs/STATUS.md`, `docs/RELEASE_NOTES_v0.4.0.md`, `MANIFEST.json`, and this checklist. [Run #91](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47635646610). |
| **M30-T02** | M30-D01, D09 | Full regression suite (AMD64 M1–M29, `make ARCH=i386` build-only, PE32/`-m32` host tests) passes on the final M30 candidate commit with zero `continue-on-error` on required gates. | **pending** | Awaiting GitHub Actions run on the M30 candidate commit. |
| **M30-T03** | M30-D02 *(Release Gate)* | Separate archival i386 preservation repo (`SEASONINREVERSES/paragon-os-i386`) is accessible and tag `i386-freeze-v0.2.38c` independently resolves to `42b154ea93884e05ad7ede6e60aeb91dc2568467`. | **pending** | **Release blocker.** Run `tools/export_i386_preservation_repo.sh`, publish repo, then verify via `bash tools/publish_v040_release.sh --verify-archive-only`. |
| **M30-T04** | M30-D03, D09 | Default user-facing GRUB boot (`apex_mode=release`) reaches desktop without QMP boot intervention and runs zero destructive regression workloads. | **pending** | Implemented in `main64.c` + `desktop.c` + `grub.cfg`; automated via `run_m30_qualification.py` Boot 1 & Boot 2. Awaiting CI run. |
| **M30-T05** | M30-D03, D09 | Missing required runtime file or headless video is cleanly diagnosable (`[RELEASE64] MISSING path=...`, `[RELEASE64] VIDEO_FALLBACK=headless`) without kernel crash. | **pending** | Implemented in `main64.c`; automated via `run_m30_qualification.py` Boot 3 (deletes `\APEX\EXTM28.EXE` on scratch disk). Awaiting CI run. |
| **M30-T06** | M30-D03, D09 | Documented diagnostic path (`apex_mode=diag`, GRUB hotkey `d`) reaches `apex64-krnl>` non-destructively (zero disk writes verified by SHA-256). | **pending** | Implemented in `main64.c` + `grub.cfg`; automated via `run_m30_qualification.py` Boot 4. Awaiting CI run. |
| **M30-T07** | M30-D04, D09 | Prototype setup wizard (OOBE) and prototype Winlogon do not run on default release boot; no password prompt (`"APEX2003"` cleared); OOBE re-run button disabled in Control Panel release mode; retained code documented as prototype. | **pending** | Code verified locally (`oobe_gui.c`, `desktop.c`, `settings_app.c`); forbidden markers `[OOBE] WELCOME_READY` / `[SHELL] LOGON_READY` enforced by `verify_qemu_log.sh --m30`. Awaiting CI run. |
| **M30-T08** | M30-D05, D09 | Consistent **Paragon OS**, `v0.4.0`, and **AMD64 Developer Preview** identity; obsolete `MONOLITH`/`Dual-Arch`/`Qt5`/`Wine`/`RTL8139` claims removed from release surfaces; splash is zero-delay, static, no simulated progress, headless fallback safe. | **pending** | Implemented in `splash.c`, `win32k.c`, `desktop.c`, `settings_app.c`, `foss_suite_app.c`, `explorer_app.c`, `browser_app.c`, `media_player_app.c`. Visual PPM capture (`m30_b1_desktop.ppm`, `m30_b1_about.ppm`) awaiting CI run. |
| **M30-T09** | M30-D06, D09 | Bundled Linux launcher (`launch-apex-os.sh`) works from paths containing spaces, creates/reuses a separate writable working disk, prints its location, refuses template overwrite, never silently overwrites working disk, and requires `--reset-disk --force`. | **pending** | Local offline self-test **passed** (`9/9`); full CI live-bundle launcher check (`7/7`) awaiting CI run. (`launch-apex-os.bat` labeled untested on Windows host.) |
| **M30-T10** | M30-D06, D09 | Complete VM bundle (`.tar.gz` + `.zip` parity, `SHA256SUMS`, `MANIFEST.json`, `LICENSE`, `THIRD_PARTY_LICENSES.md`, `NOTICES.txt`, `QUICKSTART.md`) passes checksum verification; pristine disk template SHA-256 is unchanged before and after all VM tests. | **pending** | Offline self-test **passed**; exact CI-built ISO + FAT32 template + `fsck.fat -n` check awaiting CI run. |
| **M30-T11** | M30-D07, D09 | Featured app **APEX DOC STUDIO** (`EXTM28.EXE`) runs full `MD2HTML`+`MINIGZIP`+`XXD` pipeline on bundled `M27DOC.MD`, saves `C:\M28\*`, cold-reboots, reopens saved files matching host `mcopy`/CRC-32/gunzip oracles (`DOC.HTM=4915B:62410B5E`, `DOC.GZ=2086B:8964B03E`, `HDR.HEX=204B:E08EA347`) + `fsck.fat -n` clean; `About v0.4.0` visible. | **pending** | Automated via `run_m30_qualification.py` Boot 1 + Boot 2. Awaiting CI run. |
| **M30-T12** | M30-D07, D08, D09 | Manual new-user walkthrough following `QUICKSTART.md` verbatim on the extracted CI release artifact confirms clear instructions, desktop usability, and accurate labels. | **pending** | Requires human walkthrough after downloading `m30-release-bundle` from passing CI run. |
| **M30-T13** | M30-D08, D09 | Required documentation updated (`VERSION`, `README.md`, `ROADMAP.md`, `STATUS.md`, `RELEASE_NOTES_v0.4.0.md`, `CI_POLICY.md`, `CHANGELOG.md`, `I386_FREEZE_BASELINE.md`, `RELEASE_HARDENING_M29_POLICY.md`) and added (`ARCHITECTURE.md`, `QUICKSTART.md`, `RELEASE_PROCESS.md`, `RELEASE_CHECKLIST_v0.4.0.md`, `TROUBLESHOOTING.md`, `DOCS_INDEX.md`) with zero overstated claims. | **pass** | Complete on candidate commit; final commit SHA, CI run URL, and asset hashes explicitly marked `PENDING` until CI & publish complete. |
| **M30-T14** | M30-D10 | Exact qualified commit tagged `v0.4.0`, exact qualified bundle assets + `SHA256SUMS` published as a GitHub **prerelease**, and re-downloaded assets pass byte-for-byte SHA-256 parity check. | **pending** | Blocked on `M30-T02`, `M30-T03`, `M30-T04–T12`. Execute via `tools/publish_v040_release.sh`. |

## Hard Engineering Invariants

| Invariant | Target | Status |
|---|---|---|
| `KeUserModeCallback` upcalls | `0` | Maintained |
| Standalone i386 source deletions | `0` | Maintained |
| `continue-on-error` on required CI gates | `0` | Maintained |
| `GDI32.DLL` PE section count | Strictly `2` (`.text` + `.edata`) | Verified locally (`2`) |
| `USER32.DLL` cross-import on `GDI32.DLL` | `0` | Maintained |
| Unique PE32+ DLL exports | `331` unchanged (`K32=108`, `CRT=159`, `U32=42`, `GDI=22`) | Maintained |
| Source patches to upstream `xxd` / `zlib` / `md4c` | `0` | Maintained |
| Premature `v0.4.0` Git tag | Absent | Maintained |

## Release-Blocking Items Before `v0.4.0` Prerelease Publish

1. **Passing CI qualification run** on the final M30 candidate commit (`M30-T02`, `M30-T04–T11`).
2. **External archival i386 repo published & independently verified** (`SEASONINREVERSES/paragon-os-i386`, tag `i386-freeze-v0.2.38c` → `42b154ea93884e05ad7ede6e60aeb91dc2568467`) (`M30-T03`).
3. **Human new-user walkthrough** of the downloaded CI bundle following `QUICKSTART.md` (`M30-T12`).
4. **Tag `v0.4.0` + GitHub prerelease upload + re-download SHA-256 parity** via `tools/publish_v040_release.sh` (`M30-T14`).
