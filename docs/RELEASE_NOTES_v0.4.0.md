# Paragon OS `v0.4.0` — AMD64 Developer Preview *(Release Candidate — Untagged)*

> **Qualification Status:** `VERSION` is set to `0.4.0` on this Milestone 30 candidate commit so the CI-built VM bundle carries final version strings and hashes (*qualify what ships*). **The `v0.4.0` Git tag and GitHub prerelease have NOT been created yet.** Publication via `tools/publish_v040_release.sh` is gated on:
> 1. Passing CI qualification run on this candidate commit (`M30-T02`, `M30-T04–T11`).
> 2. Independent verification of the separate archival i386 preservation repository (`SEASONINREVERSES/paragon-os-i386`, tag `i386-freeze-v0.2.38c` → `42b154ea93884e05ad7ede6e60aeb91dc2568467`) (`M30-T03`).
> 3. Manual new-user walkthrough following `QUICKSTART.md` (`M30-T12`).

## Release Record

| Field | Value |
| :--- | :--- |
| Product & version | **Paragon OS `v0.4.0`** |
| Release type | **AMD64 Developer Preview** (GitHub **prerelease**) |
| License | MIT (see `LICENSE`, `THIRD_PARTY_LICENSES.md`, `NOTICES.txt`) |
| Sole actively developed kernel | **AMD64 (`x86-64`)** (`ARCH ?= amd64`) |
| Starting M29 engineering baseline | Tag `v0.4.0-rc1`, commit `1a9725d` — [CI Run #91](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47635646610) (`28` passed, `2` skipped, `0` failed; `3m 35s` job / `3m 40s` workflow) |
| Final qualified candidate commit SHA | `26a8cb7` *(initial M30 candidate `ebf019b` qualified in [Run #92](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47649768873); `26a8cb7` adds double-buffered GUI & PS/2 IRQ locking fix)* |
| Final CI qualification run URL | [CI Run #93](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47656629110) / [job](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47656629110/job/146104446313) (`31` passed, `2` skipped, `0` failed; `3m 47s` job / `3m 51s` workflow; `9` artifacts) |
| Deprecated i386 frozen baseline | Tag `i386-freeze-v0.2.38c`, commit `42b154ea93884e05ad7ede6e60aeb91dc2568467` ([CI Run #69](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47526285424/job/145693444952), `17/17`, `2m 57s`) |
| Archival i386 preservation repository | [`https://github.com/SEASONINREVERSES/paragon-os-i386`](https://github.com/SEASONINREVERSES/paragon-os-i386) (**`M30-T03 PASS`**, tag object `1f68fac86c64626eccdaf3713d798e5bfa44205f` → `42b154ea93884e05ad7ede6e60aeb91dc2568467`, `68` ancestry commits) |
| Qualified host environment | Linux `x86_64` with QEMU (`qemu-system-x86_64`, `-machine pc -cpu qemu64 -m 256M -vga std`) |
| Windows launcher (`launch-apex-os.bat`) | Included for convenience — **untested on a Windows host in automated CI** |

## Downloadable Assets & SHA-256 Checksums

| Asset | Role | SHA-256 |
| :--- | :--- | :--- |
| `apex-os-v0.4.0-amd64.tar.gz` | Primary Linux/POSIX VM bundle | `2ab7bc5e9cd904c5c1a247c95ad1632d5282c9123d7d558396558c3e40f9cc3e` |
| `apex-os-v0.4.0-amd64.zip` | ZIP archive with identical bytes + `+x` launcher bit | `b6f7a994d88a2e318794eae77a39f41c01090c64e7ff6840037bd1664a1df3dc` |
| `apex-os-v0.4.0-amd64.iso` | Standalone GRUB2 boot ISO (`release`/`diag`/`test` entries) | `e88050247538c7f7307af009586545f7429c0ff013d08a528a3f1cb6fbc40377` |
| `apex-os-v0.4.0-disk-template.img` | Pristine 16 MiB MBR+FAT32 runtime disk template | `f9296f71887d68ababa981192c0fae8f6adfc0a6428929660dedef9dc29ddc1f` |
| `apex-os-v0.4.0-SHA256SUMS.txt` | Top-level `sha256sum -c` manifest | Included in `m30-release-bundle` ([Run #93](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47656629110)) |

## What Is Included in `v0.4.0`

### 1. Non-Destructive Interactive Release Boot (M30)
- **GRUB2 3-entry boot menu** (`timeout=3`, console + serial `115200 8N1`):
  - **Default (`r`):** `apex_mode=release` — mounts ATA/FAT32 + `\APEX\SYSTEM.HIV`, verifies all 10 required runtime files read-only, shows a zero-delay static splash card, and boots directly to the interactive desktop with **zero setup wizard, zero password prompt, and zero destructive regression writes**.
  - **Diagnostic (`d`):** `apex_mode=diag` — non-destructive serial shell (`apex64-krnl>`) with `version`, `release-check`, `ls`, `mem`, `disk`, `gui-release`, and `shutdown`.
  - **Regression (`t`):** `apex_mode=test` — retains the full internal M1–M29 regression boot path.
- **Headless fallback:** Booting without BGA graphics (`-vga none`) skips the splash/desktop cleanly (`[RELEASE64] VIDEO_FALLBACK=headless`) and enters `apex64-krnl>`.
- **Diagnosable missing files:** Boot checks 10 required runtime files under `\APEX\` and reports any missing path via `[RELEASE64] MISSING path=...`.

### 2. Honest Presentation & Branding (M30)
- Consistent **Paragon OS `v0.4.0` — AMD64 Developer Preview** identity across GRUB, serial banner, zero-delay static splash, taskbar badge (`PARAGON OS v0.4.0`), Welcome/System Status windows, and **APEX → About v0.4.0**.
- Removed obsolete `MONOLITH`, `Enterprise Server Edition Build 5200`, `Dual-Arch`, fake `Qt 5.15`/`Wine`, and fake `RTL8139 DMA` claims from release-facing surfaces.
- Prototype OOBE setup wizard (`base/setup/oobe_gui.c`) and Winlogon dialog are bypassed in release mode, cleared of hardcoded default password `"APEX2003"`, disabled in Control Panel's Session tab during release boot, and explicitly labeled as retained prototypes.

### 3. Featured Application & Bundled Unmodified Utilities (M27–M28)
- **APEX DOC STUDIO** (`\APEX\EXTM28.EXE`) launched from **APEX → Doc Studio (PE64)**: reusable Ring 3 controls, 32-bpp DIB preview swatches, blocking anonymous stdin/stdout/stderr pipes, FAT32 save to `C:\M28\*`, cold-boot reopen with IEEE CRC-32 manifest checks, and clean resource teardown.
- Three **unmodified, pinned upstream C utilities** (zero source patches):
  - `MD2HTML.EXE` — `mity/md4c` `v0.6.0` (MIT)
  - `MINIGZIP.EXE` — `madler/zlib` `v1.3.2` (zlib)
  - `XXD.EXE` — `vim/vim` `v9.1.1616` (Vim)
- Clean-room PE32+ DLL suite: **`331` unique exports** (`KERNEL32.DLL` `108`, `MSVCRT.DLL` `159`, `USER32.DLL` `42`, `GDI32.DLL` `22` strictly 2 PE sections `.text` + `.edata`, zero `KeUserModeCallback`).

### 4. Release Hardening Baseline (M29 — Verified Green in Run #91)
- Commit `1a9725d` ([Run #91](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47635646610)) passed `28` steps (`2` skipped manual i386 dispatch, `0` failed) including `EXTM29.EXE` + `EXTM29L.EXE` negative-path and lifecycle hardening (`missing=6/6`, `utils=6/6`, `pipes=4/4` with `ERROR_BROKEN_PIPE=109`, `bounds=24` with standardized `87` vs `998`, `leak_rc=7`, `fault_rc=0xC0000005`, `cycles=5/5`, cold-boot sentinel `64 B` CRC-32 `978576E4` with `7/7` temps absent, `fsck.fat -n` `75 files, 457/3828 clusters`, `0` leaked resources).

### 5. Safe VM Packaging & Launchers (M30)
- `launch-apex-os.sh` (tested on Linux `x86_64` including **paths with spaces**) copies the pristine `apex-os-v0.4.0-disk-template.img` to a separate writable `apex-os-work.img`, prints its exact path, refuses to write to the pristine template, never silently overwrites an existing working disk, and requires both `--reset-disk --force` to discard saved data.
- `MANIFEST.json` records full provenance, tool versions, hashes, and the exact diff between the pristine release disk template and the internal regression disk (`apex_disk64.img`).

### 6. Standalone i386 Deprecation & Retained PE32 Infrastructure
- Standalone i386 (`x86-32`) is formally deprecated; frozen at `i386-freeze-v0.2.38c` (`42b154e`, Run #69). Later commits on `main` are **not** included in the frozen baseline.
- **Zero i386 source files were deleted in `v0.4.0`.** `make ARCH=i386` build-only smoke and independent `-m32` host/PE32 tests remain required in CI through `v0.4.0`.

## Known Limitations & Non-Goals (`v0.4.0`)

- **VM-only developer preview:** Not an installer; not qualified for bare-metal hardware.
- **Single-user live session:** No persistent user accounts or password authentication. Theme/wallpaper picks apply to the current boot session only.
- **Built-in `(Demo)` / `*` apps:** Static/in-memory kernel demos (Explorer, offline HTML viewer, audio demo, Notepad, Calculator, Paint, Games).
- **No live internet networking:** Software loopback NDIS stub only.
- **Strict 8.3 FAT32 filenames:** Long filenames (LFN) and multiple drive letters beyond `C:` are not implemented.
- **No 32-bit PE32 execution on AMD64:** Planned post-`v0.4.0` (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`).
- **No Qt 5 or Wine runtimes bundled.**
- **CI tier restructuring deferred to Milestone 31.**

## Quick Start

See `QUICKSTART.md` inside the extracted bundle (or [`docs/QUICKSTART.md`](QUICKSTART.md)) and [`docs/TROUBLESHOOTING.md`](TROUBLESHOOTING.md). Full qualification matrix: [`docs/RELEASE_CHECKLIST_v0.4.0.md`](RELEASE_CHECKLIST_v0.4.0.md).
