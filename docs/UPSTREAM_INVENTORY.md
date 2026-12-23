# Paragon OS — Upstream Component & Candidate Inventory (`M44`)

Authoritative machine-readable source: `third_party/UPSTREAM_MANIFEST.json` (`milestone: "M44"`, verified on every CI run by `tools/verify_m31_reuse_controls.py`). Full license texts and notices live in `THIRD_PARTY_LICENSES.md` and `COPYING.GPL-3.0`. See `docs/CREDITS.md` for acknowledgments.

**Pinned ReactOS Reference Revision:** `9425bc517909906e8299c99653e2558c618a48bd` (`https://github.com/reactos/reactos/commit/9425bc517909906e8299c99653e2558c618a48bd`).

> **Provenance & Terminology Note (M44-12 / Work Order §24.8):** Entries marked `decision: reference` below (`ros-remlock`, `ros-win32ss-gdi`, `ros-ext2fs`, `wine-dll-candidates`) were inspected as architectural references with **zero upstream source code copied**. Because upstream source was consulted, those independently written MIT implementations are described as **independent source-informed MIT** implementations rather than "clean-room." Entries still marked `PENDING_EXACT_COMMIT_FILE_AUDIT` (`ros-e1000`, `ros-rtl8139`, `ros-lwip`, `ros-ac97-audio`) remain `imported: false` and `decision: pending`.

## 1. Active Third-Party Components (`7` Verified)

| ID | Milestone | Upstream Revision / Tag | License (SPDX) | Audit Status | Decision | SHA-256 / Acquisition Script |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `dejavu-fonts` | pre-M30 | System package (`DejaVuSans*`) | `Bitstream-Vera` | `VERIFIED` | `import` (unmodified) | Pre-rasterized via `tools/mkfontpack.py` |
| `adwaita-icon-theme` | pre-M30 | System package (`Adwaita`) | `LGPL-3.0-only OR CC-BY-SA-3.0` | `VERIFIED` | `import` (unmodified) | Pre-rasterized via `tools/mkiconpack.py` |
| `vim-xxd` | M16 | `v9.1.1616` (`eeef7c77436a...`) | `Vim` | `VERIFIED` | `import` (unmodified) | `722d845d0457d22648fb0a960f81c9098d59ad8df0a437a716edb8ac1a7d5fb3` (`tools/fetch_m16_xxd.sh`) |
| `zlib-minigzip` | M27 | `v1.3.2` (`da607da`) | `Zlib` | `VERIFIED` | `import` (unmodified) | `bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16` (`tools/fetch_m27_utils.sh`) |
| `md4c-md2html` | M27 | `v0.6.0` | `MIT` | `VERIFIED` | `import` (unmodified) | `4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70` (`tools/fetch_m27_utils.sh`) |
| `gnu-grub` | M44-04 | `2.14` (`grub-2.14.tar.xz`) | `GPL-3.0-or-later` | `VERIFIED` | `import` (unmodified) | `bc8d3c73535b8838d8c8e2654d73edc4e6ae8c8acdb45d5df5dc9a1547446d43` (`tools/fetch_m44_grub.sh`, `tools/verify_m44_gpg.py`, `tools/build_m44_grub_stages.sh`, `tools/verify_m44_grub_transplant.py`); OpenPGP primary key `BE5C23209ACDDACEB20DB0A28C8189F1988C2166` |
| `wine-10.0` | M48 | `wine-10.0` (`2e9cb99369e5...`) | `LGPL-2.1-or-later` | `VERIFIED` | `adapt` (unmodified upstream + Paragon shim) | `c5e0b3f5f7efafb30e9cd4d9c624b85c583171d33549d933cd3402f341ac3601` (`third_party/wine/UPSTREAM_PIN.json`, `tools/m48_wine/verify_wine_pin.py`) |

## 2. Tracked Upstream Candidates (`12` Tracked, `1` Imported)

| ID | Target | Upstream Path(s) | Original Provenance | License / Preliminary License | Audit Status & Decision | Key Notes / Boundary |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `ros-null-drv` | M32 | `drivers/base/null/null.c` | ReactOS Project | `GPL-2.0-or-later` | `VERIFIED` — **`import` (unmodified)** | SHA-256 `56bfca7c575b...`; `third_party/imported/ros-null-drv/null.c` + `NOTICE.txt` |
| `ros-beep-drv` | M32 | `drivers/base/beep/beep.c` | ReactOS Project | `GPL-2.0-or-later` | `VERIFIED` — `defer` | Audited (411 lines); deferred in favor of `ros-null-drv` |
| `ros-remlock` | M32 | `ntoskrnl/io/iomgr/remlock.c` | ReactOS Project | `GPL-2.0-or-later` | `VERIFIED` — `reference` | Reference only (no code copied); independent source-informed MIT implementation in `base/ntos/io/io.c` |
| `ros-win32ss-gdi` | M33 | `win32ss/gdi/eng/bitblt.c`, `win32ss/gdi/dib/` | ReactOS Project | `GPL-2.0-or-later` | `VERIFIED` — `reference` | Heavy `win32k.h` coupling; reference only (no code copied); independent source-informed MIT implementation in `windows/core/gdi_surf.c` |
| `ros-freetype` | M33 | `sdk/lib/3rdparty/freetype/` | FreeType Project | `FTL OR GPL-2.0-or-later` | `VERIFIED` — `defer` | Credit clause under FTL; deferred to future `v0.5.0` font support (currently uses pre-rasterized DejaVu `FONTS.PAK`) |
| `ros-ext2fs` | M34 | `drivers/filesystems/ext2/` | **Ext2fsd** (Matt Wu, r69509 / `897634c`) | `GPL-2.0` | `VERIFIED` — `reference` | Heavy `Cc`/`FsRtl` closure (`>40K` LOC); reference only (no code copied); independent source-informed MIT writable `ext2` rev 1 (`> 4 GiB`, `e2fsck -fn` verified) in `drivers/fs/ext2.c` |
| `ros-e1000` | M36 | `drivers/network/dd/e1000/` | ReactOS Project (M. Jansen, V. Perevertkin) | `GPL-2.0-or-later` (prelim.) | `PENDING_EXACT_COMMIT_FILE_AUDIT` — `pending` | Not imported; `APEX_E1000_NIC` in `net_stack_m36.c` is an in-memory software ring facade only |
| `ros-rtl8139` | M36 | `drivers/network/dd/rtl8139/` | ReactOS Project | `GPL-2.0-or-later` (prelim.) | `PENDING_EXACT_COMMIT_FILE_AUDIT` — `pending` | Not imported; Paragon uses its own MIT `net/ndis/ndis.c` RTL8139 polling driver (`< 4 GiB` 32-bit DMA) |
| `ros-lwip` | M36 | `sdk/lib/drivers/lwip/` | SICS / lwIP Project | `BSD-3-Clause` (prelim.) | `PENDING_EXACT_COMMIT_FILE_AUDIT` — `pending` | Not imported; Paragon uses its own MIT `net/tcpip/net_stack_m36.c` |
| `ros-ac97-audio` | M37 | `drivers/wdm/audio/drivers/ac97/`, `backpln/portcls/` | ReactOS / verify WDK origin | **Unverified** (prelim.) | `PENDING_EXACT_COMMIT_FILE_AUDIT` — `pending` | Not imported; Paragon uses its own MIT playback-only `drivers/audio/ac97_hw_m44.c` + `drivers/audio/ac97_audio.c` |
| `wine-dll-candidates` | M38 | `dll/win32/shlwapi/`, `dll/win32/version/` | Wine Project (synced into ReactOS) | `LGPL-2.1-or-later` | `VERIFIED` — `reference` | **Upstream Wine DLLs NOT shipped** (deferred to `v0.5.0`); `wine_dll_m38.c`, `shlwapi_m38.c`, and `version_m38.c` are internal Paragon-native MIT C11 prototypes |
| `qt-widgets-target` | M39 | `Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, `platforms/qwindows.dll` | The Qt Company / Qt Project | `LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only` | `VERIFIED` — `defer` | **Upstream Qt libraries NOT shipped** (deferred to `v0.5.0`); `qt_widgets_m39.c` is an internal Paragon-native MIT prototype frozen from expansion |

## 3. Shelved Components (`1`)

| ID | Former Target | Status | Date Shelved | Notes |
| :--- | :--- | :--- | :--- | :--- |
| `exfat-spec-reference` | M40 | `SHELVED_REMOVED` | `2026-12-13` UTC (`2026-12-12` PST) | Shelved indefinitely and removed from the active tree per owner decision in favor of integrating `ext3` at an undetermined future date (`d17fef7`). Regression guard enforced in `tools/verify_m43_release_audit.py` (`exfat=SHELVED_REMOVED`). |

## 4. Auditing Pending Candidates at the Pinned ReactOS Commit

Before changing any `PENDING_EXACT_COMMIT_FILE_AUDIT` candidate to `VERIFIED` or switching its `decision` to `import` or `adapt`, run on a networked host or CI runner:

```bash
bash tools/fetch_reactos_pin.sh
head -n 80 build/reactos-pin/LICENSE_HEADER_SCAN.txt
```

Inspect every relevant file header and `COPYING*` notice first, record the audit result in `third_party/UPSTREAM_MANIFEST.json`, add corresponding notices to `THIRD_PARTY_LICENSES.md`, and keep `tools/verify_m31_reuse_controls.py` passing.
