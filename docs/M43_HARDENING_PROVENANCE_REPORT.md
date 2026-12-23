> *Historical archive note (2026-12-13 UTC): exFAT integration was subsequently shelved indefinitely and removed from the active tree in favor of future ext3 per owner decision. This historical milestone record is preserved verbatim.*

# Milestone 43 (`0.5.0`): Hardening, Provenance & Exact-Media Qualification Report

**Status:** Implemented and locally verified (pending live GitHub Actions Fast Gate + Release Candidate CI runs on `main`).
**Version Policy:** `VERSION` remains held at `0.4.1` (zero auto-tags) so M30.1 exact-media qualification stays green until manual `v0.5.0` release cut.

## 1. Hardening & Provenance Deliverables

- `tools/verify_m43_release_audit.py` — Automated release hardening and provenance gate (`--repo-root`, `--elf`, `--self-test`):
  - **M43-T01 (Kernel Physical Memory & Zero-Upcall Gate):** Verifies via `readelf -l` that `build/amd64/apex_krnl64.elf` physical end (`0x0072A1E4`, `7.16 MiB`) stays strictly below `g_NextFreePhys = 0x00800000` (`8.00 MiB`), scans all `81` kernel/subsystem/driver `.c` files for `0` `KeUserModeCallback()` calls, and verifies the official `Paragon` installer logo checksum (`0x9C3D7EE6U`).
  - **M43-T02 (Third-Party & exFAT Provenance Gate):** Verifies ReactOS upstream pin (`9425bc517909906e8299c99653e2558c618a48bd`), `THIRD_PARTY_LICENSES.md` coverage (ReactOS, Wine, Qt, exFAT), and cross-checks `third_party/UPSTREAM_MANIFEST.json` (`exfat-spec-reference`, `imported: false`, `UNRESOLVED`) against `EXFAT_LICENSE_GATE_RESOLVED == 0U` in `public/include/apex_exfat.h`.
  - **M43-T03 (Deterministic Clean Double-Build Fix):** Fixes `.github/workflows/release-candidate.yml` (caught in RC Run `#1` job `148069113842`, where `rm -rf build` removed `build/rc/` before writing `build/rc/double_build_sha256.txt` — deterministic SHA-256 `1fb569a92e43f3ab98a3ebd3b9f4e3fcc3c307e7c37bb672bf488e338b9f7225`) by ensuring `mkdir -p build/rc` before writing the checksum file and adding `verify_m43_release_audit.py` to both `ci.yml` and `release-candidate.yml`.
  - **M43-T04 (Negative Self-Test Suite):** `6/6` negative hardening/provenance mutations rejected (`verify_m43_release_audit.py --self-test`), advancing repository negative self-tests from `256/256` (`247/247` auto) to **`262/262` (`253/253` auto)**.

## 2. Complete `0.5.0` Work-Order Provenance Summary (`M31`–`M43`)

| Component | Milestones | Provenance | License / Gate Status |
|---|---|---|---|
| ReactOS `null.c` proof-of-concept driver | M32 | **Imported** (pinned `9425bc517909...`) | GPL/LGPL-tracked in `UPSTREAM_MANIFEST.json` & `THIRD_PARTY_LICENSES.md` |
| Shared NT driver foundation, GDI/USER, `ext2`, runtime/loader, TCP/IP, AC'97 audio, installer engine, GUI installer | M32–M37, M41–M42 | **Original** | MIT |
| Exercised Wine DLL integration (`shlwapi`, `version` functional contracts) | M38 | **Original / Wine-contract aligned** | Documented in `THIRD_PARTY_LICENSES.md` & `mergedcomponents/wine_tier_manifest.inf` (`qualified=2`) |
| Qualified Windows-targeted Qt Widgets runtime/app contract | M39 | **Original / Qt-contract aligned** | Documented in `THIRD_PARTY_LICENSES.md` |
| `exFAT` volume support (`drivers/fs/exfat.c`) | M40 | **Original** (spec-based; `exfat-spec-reference` `imported: false`) | **UNRESOLVED** patent/licensing gate -> **ships read-only by default** (`EXFAT_LICENSE_GATE_RESOLVED = 0U`) |
| Official `Paragon` mascot logo (`1000427698.jpg` -> `128x128` 2-bit RLE) | M41–M42 | **User-supplied official artwork** | `FNV1a=0x9C3D7EE6`, rendered in GUI installer & OOBE |

## 3. Known Limitations & Release Sign-Off Items

- **exFAT Licensing Gate:** `EXFAT_LICENSE_GATE_RESOLVED` remains `0U` (read-only default) until explicit owner confirmation of Microsoft exFAT patent/licensing terms.
- **Version Bump & Tagging:** `VERSION` stays at `0.4.1` with zero auto-tags; once `ci.yml` and `release-candidate.yml` both pass green on `main`, the owner can bump `VERSION` and cut the `v0.5.0` tag manually.
- **Deferred Post-`0.5.0`:** LiberNT evaluation remains strictly deferred until after `0.5.0` per Binding Rule 5.
