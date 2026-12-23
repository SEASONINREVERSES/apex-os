# Paragon OS — Upstream Wine 10.0 Patch Directory (`patches/wine/`)

## Discipline (`docs/M48_WINE_PE64_DESIGN.md` & `docs/REUSE_POLICY.md`)

1. **Zero silent edits to vendored upstream files:** Every file under `third_party/imported/wine-10.0/` is kept byte-for-byte identical to the pinned `wine-10.0.tar.xz` archive (`SHA-256: c5e0b3f5f7efafb30e9cd4d9c624b85c583171d33549d933cd3402f341ac3601`), verified on every CI run by `tools/m48_wine/verify_wine_pin.py`.
2. **Discrete reviewable patches:** Any modification required to compile or adapt upstream Wine 10.0 C sources for Paragon OS is stored here as a numbered unified diff (`0001-*.patch`, etc.) and applied in an ephemeral build directory during offline compilation.
3. **Paragon-owned glue lives outside `third_party/imported/`:** The MIT-licensed Paragon-Wine thin NT/Debug shim lives under `tools/m48_wine/shim/` rather than modifying upstream Wine sources directly.
4. **Corresponding source:** Every M48 build emits a corresponding-source bundle containing `COPYING.LGPL-2.1`, `THIRD_PARTY_LICENSES.md`, `third_party/wine/UPSTREAM_PIN.json`, the exact vendored upstream Wine 10.0 sources, all patches in `patches/wine/`, `tools/m48_wine/shim/`, and the offline build script.

## Active Patch Series

- *(None required for initial `wine-10.0` `SHLWAPI.DLL` and `VERSION.DLL` build — upstream `dlls/kernelbase/{path,string,version}.c` compile unmodified against `tools/m48_wine/shim/`.)*
