# Apex OS Release Process (`v0.4.0` Policy)

This document defines how an Apex OS AMD64 release candidate is built, qualified, tagged, and published as a GitHub prerelease.

## 1. Core Principles

1. **Qualify what ships:** Test the exact packaged VM bundle (`.tar.gz` / `.zip`, ISO, and pristine FAT32 disk template) extracted as a user would — never test one binary layout and publish a different rebuild.
2. **Separate evidence stages:** Explicitly track what is **implemented** (in source), **verified** (CI + local walkthrough on the exact candidate commit), and **published** (tagged in Git and uploaded to GitHub Releases with re-download SHA-256 parity).
3. **Never tag prematurely:** Bump `VERSION` to the target release string (`0.4.0`) on the final candidate commit *before* creating the Git tag `v0.4.0`, so the qualified bundle embeds final version strings and hashes. Create and push the annotated tag only after every required gate passes.
4. **Never silently replace published assets:** Once a release tag and assets are published, do not overwrite them in place. Any post-release fix requires a new version/tag (e.g., `v0.4.1`).

## 2. Release Assets

`tools/build_release_bundle.py` builds the following files under `build/amd64/release-v0.4.0/`:

| Asset | Role |
|---|---|
| `apex-os-v0.4.0-amd64.tar.gz` | Primary Linux/POSIX downloadable VM bundle |
| `apex-os-v0.4.0-amd64.zip` | ZIP archive with identical bytes and Unix `0755` bit on `launch-apex-os.sh` |
| `apex-os-v0.4.0-amd64.iso` | Standalone boot ISO (identical SHA-256 to the ISO inside both archives) |
| `apex-os-v0.4.0-disk-template.img` | Standalone pristine 16 MiB MBR+FAT32 runtime disk template |
| `apex-os-v0.4.0-SHA256SUMS.txt` | Top-level `sha256sum -c` checksum manifest for all four assets above |

Inside `apex-os-v0.4.0-amd64/`:
- `apex-os-v0.4.0-amd64.iso`
- `apex-os-v0.4.0-disk-template.img`
- `launch-apex-os.sh` (Linux/POSIX tested launcher)
- `launch-apex-os.bat` (Windows convenience launcher; explicitly noted untested on Windows host in CI)
- `QUICKSTART.md`
- `LICENSE`, `THIRD_PARTY_LICENSES.md`, `NOTICES.txt`
- `MANIFEST.json` (provenance, commit SHA, tool versions, VM config, release-vs-regression disk diff)
- `SHA256SUMS`

## 3. Required Qualification Gates Before Tagging (`v0.4.0`)

1. **Automated CI regression + exact-media qualification (`M30-T02`, `T04–T11`, `T13`):**
   - Full M1–M29 AMD64 suite green (`RELEASE` + `RELAY=1` kernels, `331` DLL exports, `GDI32.DLL` strictly `2` PE sections, zero `KeUserModeCallback`, zero upstream utility patches).
   - `make ARCH=i386` build-only smoke + `-m32` host/PE32 tests (`host_pe32test`, `host_ldrtest`, `host_ldrfuzz`) green (retained under Option 2 policy through `v0.4.0`).
   - `tools/build_release_bundle.py --self-test` (`9/9`) and bundle build with rootless `fsck.fat -n` on the pristine template.
   - `tools/run_m30_qualification.py --self-test` (`6/6`) and live 4-boot qualification against the extracted `.tar.gz` inside a **path containing spaces** (plus `.zip` parity).
   - `tools/verify_qemu_log.sh --m30` and `--m30-self-test` (`10/10`).
2. **i386 preservation repository verification (`M30-T03` — hard gate):**
   - Export via `bash tools/export_i386_preservation_repo.sh` from strict ancestry rooted at `i386-freeze-v0.2.38c` (`42b154ea93884e05ad7ede6e60aeb91dc2568467`).
   - Publish `https://github.com/SEASONINREVERSES/apex-os-i386` (archival).
   - Independently verify via `bash tools/publish_v040_release.sh --verify-archive-only`.
3. **Human new-user walkthrough (`M30-T12`):**
   - Download the CI artifact bundle (`m30-release-bundle`), follow `QUICKSTART.md` verbatim, record findings in `docs/RELEASE_CHECKLIST_v0.4.0.md`.

## 4. Tagging, Prerelease Publication & Parity Check (`M30-T14`)

Once all gates pass:

1. Download the exact qualified `m30-release-bundle` artifact from the passing CI run into a local directory (e.g. `./dist-v0.4.0`). Do **not** rebuild locally.
2. Dry-run the guarded publisher:
   ```bash
   bash tools/publish_v040_release.sh --bundle-dir ./dist-v0.4.0 --commit <QUALIFIED_SHA> --dry-run
   ```
3. Publish the annotated tag `v0.4.0` and GitHub **prerelease**:
   ```bash
   bash tools/publish_v040_release.sh --bundle-dir ./dist-v0.4.0 --commit <QUALIFIED_SHA>
   ```
   The script automatically:
   - Re-verifies `M30-T03` (`i386-freeze-v0.2.38c` → `42b154ea93884e05ad7ede6e60aeb91dc2568467`).
   - Verifies clean working tree, exact `HEAD == --commit`, `VERSION == 0.4.0`, and local `SHA256SUMS`.
   - Refuses to overwrite any existing local or remote `v0.4.0` tag.
   - Creates annotated tag `v0.4.0`, pushes it, and runs `gh release create v0.4.0 --prerelease`.
   - Re-downloads every uploaded asset into a fresh temp directory and asserts byte-for-byte SHA-256 parity against the uploaded files.
4. Record the final commit SHA, CI run URL, asset SHA-256 digests, and verified GitHub Release URL in `docs/RELEASE_CHECKLIST_v0.4.0.md` and `docs/RELEASE_NOTES_v0.4.0.md` (in a post-release documentation note or release body update — without replacing published binaries).
