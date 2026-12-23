> *Historical archive note (2026-12-13 UTC, M44-10): Actual upstream Wine DLL binaries are not bundled in `v0.4.5` and remain deferred to `v0.5.0`. `lib/apex_compat/wine_dll_m38.c`, `apps/ext_compat/shlwapi_m38.c`, and `apps/ext_compat/version_m38.c` are internal Paragon-native MIT C11 implementations covering a narrow contract subset; see `docs/M44_CAPABILITY_MATRIX.md`. This historical milestone record is preserved verbatim.*

# Milestone 38 (`0.4.9`): Exercised Wine DLL Integration Design

## 1. Objective & Scope

Milestone 38 moves Paragon OS beyond static manifest listings (`mergedcomponents/wine_tier_manifest.inf`) by genuinely integrating, building, staging, and functionally exercising **two selected Win32/Wine-interface DLLs**:

1. **`shlwapi.dll`** — Shell Lightweight Utility API (path parsing, canonicalization, wildcard matching, case-insensitive string search, integer parsing).
2. **`version.dll`** — Win32 PE Version Resource API (`VS_VERSIONINFO` / `VS_FIXEDFILEINFO` binary resource parser, `StringFileInfo` UTF-16LE lookup, `VarFileInfo\Translation`, `VerLanguageNameA`).

## 2. Provenance, Licensing & Reuse Decision (Binding Rules 2 & 3)

- **Upstream reference audited:** ReactOS pin `9425bc517909906e8299c99653e2558c618a48bd` (`dll/win32/shlwapi/`, `dll/win32/version/`, upstream Wine LGPL-2.1-or-later).
- **Dependency-closure finding:** Direct import of upstream Wine C sources pulls in `wine/debug.h`, `wine/unicode.h`, `wineserver` / Unix-lib shims, and Wine's autoconf/widl build tree, violating the M38 zero-Linux-runtime-dependency requirement.
- **Recorded decision:** **`Reference`** (not imported) in `third_party/UPSTREAM_MANIFEST.json` (`wine-dll-candidates`) and `THIRD_PARTY_LICENSES.md`.
- **Honest provenance label:** **`original`** (Paragon OS MIT license). Both DLLs are implemented in freestanding C11 (`lib/apex_compat/wine_dll_m38.c`, `public/include/apex_wine_m38.h`) and compiled as reproducible standalone PE32+ DLLs (`apps/ext_compat/shlwapi_m38.c` -> `SHLWAPI.DLL`, `apps/ext_compat/version_m38.c` -> `VERSION.DLL`) via `x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin`.

## 3. Qualification State Machine (`mergedcomponents/wine_tier_manifest.inf`)

A manifest listing is not integration. `mergedcomponents/wine_tier_manifest.inf` and `tools/stage_compat_runtime.py` now enforce four explicit states per entry:

| State | Meaning |
| :--- | :--- |
| `proposed` | Candidate listed for future work; not built, not staged, not tested |
| `built` | Reproducibly compiled as a PE32+ DLL; not yet staged or runtime-qualified |
| `staged` | Placed in the disk image / `\APEX\SYSTEM32\`; not yet functionally qualified |
| `runtime-qualified` | Genuinely exercised with functional assertions in CI + QEMU |

As of M38:
- `[ApexNativeCore]` (`6` DLLs): `runtime-qualified`, `original (Paragon MIT)`. Never shadowed or overridden by the Wine layer.
- `[WineSelectiveUpperLayer]` (`16` DLLs): **`2` `runtime-qualified`** (`shlwapi.dll`, `version.dll`), **`14` `proposed`** (`msvcrt.dll` through `bcrypt.dll`).
- `[Qt515Runtime]` (`5` DLLs): **`5` `proposed`** (reserved for M39).

## 4. Documented Behavior Contracts & Limitations

### `shlwapi.dll` Contract
- **Exported/exercised APIs:** `PathFindFileNameA`, `PathFindExtensionA`, `PathRemoveFileSpecA`, `PathCombineA`, `PathCanonicalizeA`, `PathIsRelativeA`, `PathMatchSpecA`, `StrStrIA`, `StrChrIA`, `StrToIntExA`.
- **Limitations:** ANSI (`*A`) subset implemented for M38; wide-char (`*W`), COM `IStream`/`SHReg*`, and shell URL helpers (`UrlCanonicalize*`) are not yet implemented and remain out of scope until required by M39+.

### `version.dll` Contract
- **Exported/exercised APIs:** `GetFileVersionInfoSizeA`, `GetFileVersionInfoA`, `VerQueryValueA` (`\`, `\VarFileInfo\Translation`, `\StringFileInfo\<langcp>\<key>`), `VerLanguageNameA`.
- **Limitations:** Parses standard UTF-16LE `VS_VERSIONINFO` binary resource trees and supports common Win32 LANGIDs (`0x0409`, `0x0809`, `0x0407`, `0x040C`, `0x0411`, `0x0C0A`); wide-char `*W` variants and on-disk PE `.rsrc` extraction from arbitrary third-party EXEs remain follow-up work for M39+.
