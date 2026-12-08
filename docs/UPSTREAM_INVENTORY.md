# Apex OS / Ape X — Upstream Component & Candidate Inventory (`M31.2`)

Authoritative machine-readable source: `third_party/UPSTREAM_MANIFEST.json` (verified in CI by `tools/verify_m31_reuse_controls.py`).

**Pinned ReactOS Reference Revision:** `9425bc517909906e8299c99653e2558c618a48bd` (`https://github.com/reactos/reactos/commit/9425bc517909906e8299c99653e2558c618a48bd`).

> **Audit Honesty Note:** Commit `9425bc517909906e8299c99653e2558c618a48bd` was confirmed present in ReactOS project history (author Julen Urizar Compains, Oct 2026), and candidate directory layouts were cross-checked against ReactOS source documentation. Because the offline build sandbox has no outbound network access, **file-by-file license header verification at exact commit `9425bc517909906e8299c99653e2558c618a48bd` has NOT yet completed**. All 12 ReactOS/upstream candidates therefore remain **`imported: false`**, **`decision: pending`**, and **`license_audit_status: PENDING_EXACT_COMMIT_FILE_AUDIT`** until `bash tools/fetch_reactos_pin.sh` is executed on a networked host or CI runner and headers are inspected.

## 1. Currently Active Third-Party Components (`5` Verified)

| ID | Milestone | Upstream Revision / Tag | License (SPDX) | Audit Status | Decision | SHA-256 / Source |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `dejavu-fonts` | pre-M30 | System package (`DejaVuSans*`) | `Bitstream-Vera` | `VERIFIED` | `import` (unmodified) | Pre-rasterized via `tools/mkfontpack.py` |
| `adwaita-icon-theme` | pre-M30 | System package (`Adwaita`) | `LGPL-3.0-only OR CC-BY-SA-3.0` | `VERIFIED` | `import` (unmodified) | Pre-rasterized via `tools/mkiconpack.py` |
| `vim-xxd` | M16 | `v9.1.1616` (`eeef7c77436a...`) | `Vim` | `VERIFIED` | `import` (unmodified) | `722d845d0457d22648fb0a960f81c9098d59ad8df0a437a716edb8ac1a7d5fb3` |
| `zlib-minigzip` | M27 | `v1.3.2` (`da607da`) | `Zlib` | `VERIFIED` | `import` (unmodified) | `bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16` |
| `md4c-md2html` | M27 | `v0.6.0` | `MIT` | `VERIFIED` | `import` (unmodified) | `4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70` |

## 2. Candidate Upstream Components for `M32`–`M39` (`12` Tracked, `1` Imported in M32)

| ID | Target | Upstream Path(s) | Original Provenance | Preliminary License | Audit Status | Key Risk / Flag |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `ros-null-drv` | M32 | `drivers/base/null/null.c` | ReactOS Project | `GPL-2.0-or-later` | `VERIFIED` (**imported unmodified**) | SHA-256 `56bfca7c575b...`; `third_party/imported/ros-null-drv/` + `NOTICE.txt` |
| `ros-beep-drv` | M32 | `drivers/base/beep/beep.c` | ReactOS Project | `GPL-2.0-or-later` | `VERIFIED` (`defer` to M37) | Audited (411 lines); deferred in favor of `ros-null-drv` for M32 |
| `ros-remlock` | M32 | `ntoskrnl/io/iomgr/remlock.c` | ReactOS Project | `GPL-2.0-or-later` | `VERIFIED` (`reference`, clean-room MIT) | Implemented clean-room in `base/ntos/io/io.c` |
| `ros-win32ss-gdi` | M33 | `win32ss/gdi/eng/bitblt.c`, `win32ss/gdi/dib/` | ReactOS Project | `GPL-2.0-or-later` | `VERIFIED` (`reference`, clean-room MIT) | Heavy `win32k.h` coupling; implemented clean-room in `windows/core/gdi_surf.c` |
| `ros-freetype` | M33 | `sdk/lib/3rdparty/freetype/` | FreeType Project | `FTL OR GPL-2.0-or-later` | `VERIFIED` (`defer` to M38/M39) | Credit clause under FTL; Apex OS already ships FOSS DejaVu `FONTS.PAK` |
| `ros-ext2fs` | M34 | `drivers/filesystems/ext2/` | **Ext2fsd** (Matt Wu, r69509 / `897634c`) | `GPL-2.0` | `VERIFIED` (`reference`, clean-room MIT) | Heavy `Cc`/`FsRtl` closure (>40K LOC); writable `ext2` rev 1 (`> 4 GiB`, `e2fsck -fn` verified) implemented clean-room in `drivers/fs/ext2.c` |
| `ros-e1000` | M36 | `drivers/network/dd/e1000/` | ReactOS Project (M. Jansen, V. Perevertkin) | `GPL-2.0-or-later` | `PENDING_EXACT_COMMIT_FILE_AUDIT` | Primary NIC candidate: 64-bit DMA descriptors (`UINT64 Address`) |
| `ros-rtl8139` | M36 | `drivers/network/dd/rtl8139/` | ReactOS Project | `GPL-2.0-or-later` | `PENDING_EXACT_COMMIT_FILE_AUDIT` | Secondary NIC candidate: 32-bit `< 4 GiB` DMA limit |
| `ros-lwip` | M36 | `sdk/lib/drivers/lwip/` | SICS / lwIP Project | `BSD-3-Clause` | `PENDING_EXACT_COMMIT_FILE_AUDIT` | Check ReactOS `rosip/` wrapper license separately |
| `ros-ac97-audio` | M37 | `drivers/wdm/audio/drivers/ac97/`, `backpln/portcls/` | ReactOS / **verify WDK origin** | **Unverified** | `PENDING_EXACT_COMMIT_FILE_AUDIT` | **HIGH PRIORITY:** Verify WDK sample header terms + C++ `portcls` closure |
| `wine-dll-candidates` | M38 | `dll/win32/shlwapi/`, `dll/win32/version/` | Wine Project | `LGPL-2.1-or-later` | `PENDING_EXACT_COMMIT_FILE_AUDIT` | Separate Ring 3 DLLs; low `wineserver` coupling |
| `qt-widgets-target` | M39 | `Qt5Core`, `Qt5Gui`, `Qt5Widgets`, `qwindows.dll` | The Qt Company / Qt Project | `LGPL-3.0-only` | `PENDING_EXACT_COMMIT_FILE_AUDIT` | Separate Ring 3 process across syscall boundary; pin exact version in M35.0/M39.0 |

## 3. Completing the Exact-Commit File-Level Audit

On any host or runner with GitHub access:

```bash
unset BASH_ENV
cd ~/apex-os
bash tools/fetch_reactos_pin.sh
head -n 80 build/reactos-pin/LICENSE_HEADER_SCAN.txt
```

Inspect the generated `build/reactos-pin/LICENSE_HEADER_SCAN.txt` and `COPYING*` files before changing any candidate entry's `license_audit_status` from `PENDING_EXACT_COMMIT_FILE_AUDIT` to `VERIFIED` or switching `decision` to `import` / `adapt`.
