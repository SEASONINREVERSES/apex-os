# Third-Party FOSS Assets, Utilities & Licenses

Apex OS bundles pre-rasterized assets and downloads pinned, **unmodified** upstream C utilities (not committed in-tree; fetched and SHA-256 verified at build/CI time) from the following Free and Open Source Software (FOSS) projects:

## 1. DejaVu Fonts (`DejaVuSans`, `DejaVuSans-Bold`, `DejaVuSansMono`)
- **Source:** DejaVu Fonts Project (`/usr/share/fonts/truetype/dejavu/`)
- **License:** Bitstream Vera Fonts License & Arev Fonts License (permissive free software license allowing redistribution and modification with copyright notice).
- **Usage:** Pre-rasterized into 8-bit anti-aliased glyph atlases (`FONTS.PAK` / `apex_fonts_data.h`) by `tools/mkfontpack.py`.

## 2. Adwaita Icon Theme
- **Source:** GNOME Adwaita Icon Theme (`/usr/share/icons/Adwaita/`)
- **License:** Dual-licensed under GNU LGPL-3.0 and Creative Commons Attribution-ShareAlike 3.0 Unported (CC BY-SA 3.0).
- **Usage:** Pre-rasterized into 32-bit ARGB desktop and application icons (`ICONS.PAK` / `apex_icons_data.h`) by `tools/mkiconpack.py`.

## 3. Vim `xxd` (`XXD.EXE`, Milestone 16+)
- **Upstream:** `vim/vim` `v9.1.1616` (commit `eeef7c77436a78cd27047b0f5fa6925d56de3cb0`), `src/xxd/xxd.c`
- **SHA-256:** `722d845d0457d22648fb0a960f81c9098d59ad8df0a437a716edb8ac1a7d5fb3`
- **License:** Vim License (GPL-compatible charityware license; unmodified upstream source).
- **Usage:** Fetched and SHA-256 verified by `tools/fetch_m16_xxd.sh` into `third_party/xxd/xxd.c`; compiled unmodified with MinGW-w64 (`\APEX\XXD.EXE`) and host `gcc` (independent reference oracle).

## 4. `zlib` / `minigzip` (`MINIGZIP.EXE`, Milestone 27+)
- **Upstream:** `madler/zlib` `v1.3.2` (tag commit `da607da`, 2026-02-17), `zlib-1.3.2.tar.gz` (`1,502,830 B`)
- **SHA-256:** `bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16`
- **License:** zlib License (permissive OSI-approved license; unmodified upstream source).
- **Usage:** Fetched and SHA-256 verified by `tools/fetch_m27_utils.sh` into `third_party/zlib/`; compiled unmodified with MinGW-w64 (`\APEX\MINIGZIP.EXE`) and host `gcc` (independent reference oracle).

## 5. `md4c` / `md2html` (`MD2HTML.EXE`, Milestone 27+)
- **Upstream:** `mity/md4c` `v0.6.0` (2026-09-17), `v0.6.0.tar.gz` (`268,862 B`)
- **SHA-256:** `4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70`
- **License:** MIT License (permissive OSI-approved license; unmodified upstream source).
- **Usage:** Fetched and SHA-256 verified by `tools/fetch_m27_utils.sh` into `third_party/md4c/`; compiled unmodified with MinGW-w64 (`\APEX\MD2HTML.EXE`) and host `gcc` (independent reference oracle).
