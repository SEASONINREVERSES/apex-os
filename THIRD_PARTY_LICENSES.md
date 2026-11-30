# Third-Party Licenses & Provenance

All core files under `base/`, `drivers/`, `windows/`, `shell/`, `apps/`, `lib/`, `net/`, `com/`, `termsrv/`, and `tools/` are clean-room Apex OS source code.

## Bundled Build-Time FOSS Assets
- **DejaVu Fonts (`FONTS.PAK`):** Bitstream Vera / DejaVu License (permissive FOSS). Compiled at build time from system `fonts-dejavu-core`.
- **GNOME Adwaita Icons (`ICONS.PAK`):** LGPL-3.0 / CC-BY-SA-3.0. Compiled at build time from system `adwaita-icon-theme` / `adwaita-icon-theme-legacy`.

## Optional Out-of-Tree Upstream Compatibility Sources
Fetched on demand into git-ignored `third_party/` via `tools/fetch_upstream_sources.sh` (not vendored in core Git history):
- **Wine (Selective Upper-Layer DLLs):** GNU LGPL-2.1+ (`https://github.com/wine-mirror/wine`)
- **Qt 5.15 LTS (`qtbase`):** GNU LGPL-3.0 / GPL-3.0 (`https://github.com/qt/qtbase`, branch `5.15`)
- **VLC 3.0 LTS:** GNU GPL-2.0+ / LGPL-2.1+ (`https://github.com/videolan/vlc-3.0`)
- **Mozilla Firefox ESR 115 (Aspirational Tier 4):** MPL-2.0 (`https://archive.mozilla.org/pub/firefox/releases/`)
