> *Historical archive note (2026-12-13 UTC, M44-10): Actual upstream Wine DLL binaries are not bundled in `v0.4.5` and remain deferred to `v0.5.0`. `lib/apex_compat/wine_dll_m38.c`, `apps/ext_compat/shlwapi_m38.c`, and `apps/ext_compat/version_m38.c` are internal Paragon-native MIT C11 implementations covering a narrow contract subset; see `docs/M44_CAPABILITY_MATRIX.md`. This historical milestone record is preserved verbatim.*

# Milestone 38 (`0.4.9`) Qualification Report

## 1. Commit & CI Status

- **Target milestone:** M38 (`0.4.9`, Nightly + Fast Gate; `VERSION` held at `0.4.1` for M30.1 release-bundle compatibility).
- **Previous verified CI baseline:** M37 (`7d0243e285ea751e4bb19221bb79048c506b604b`, `38` passed / `2` skipped / `0` failed, `4m 32s`).
- **Offline verification:** `47/47` ASan + UBSan `host_m38test` checks PASS (`0` leaked bytes), `-Wstack-usage=4096 -Werror` kernel stack check PASS, `make host-check` PASS, `make ARCH=amd64` + `RELAY=1` + `ARCH=i386` PASS, `verify_m31_reuse_controls.py` (`8/8`) PASS, `verify_qemu_log.sh --m38-self-test` (`6/6`) PASS.
- **Live CI status:** Pending push of M38 commit (including MinGW-w64 `SHLWAPI.DLL` + `VERSION.DLL` PE32+ build, `--check-pe` export/import verification, and live QEMU `[M38_WINE_PASS]` gate).

## 2. Test Matrix (`M38-T01`–`M38-T10`)

| Test ID | Description | Offline Status | Live CI Status |
| :--- | :--- | :--- | :--- |
| `M38-T01` | `shlwapi.dll` path manipulation (`PathFindFileNameA`, `PathFindExtensionA`, `PathRemoveFileSpecA`, `PathCombineA`, `PathCanonicalizeA`, `PathIsRelativeA`) | PASS | Pending push |
| `M38-T02` | `shlwapi.dll` wildcards & strings (`PathMatchSpecA`, `StrStrIA`, `StrChrIA`, `StrToIntExA`) | PASS | Pending push |
| `M38-T03` | `version.dll` `VS_VERSIONINFO` / `VS_FIXEDFILEINFO` binary validation (`\` query) | PASS | Pending push |
| `M38-T04` | `version.dll` `\VarFileInfo\Translation`, `\StringFileInfo\040904B0\*`, `VerLanguageNameA` | PASS | Pending push |
| `M38-T05` | Corrupt/truncated `VS_VERSIONINFO` negative rejection (ASan+UBSan clean) | PASS | Pending push |
| `M38-T06` | Dependency-closure audit (zero `libc.so`/`libwine`/`wineserver` imports) | PASS | Pending push |
| `M38-T07` | PE32+ export/import table audit (synthetic PE32+ offline; live `SHLWAPI.DLL` & `VERSION.DLL` in CI `--check-pe`) | PASS (synthetic); SKIPPED offline (no `mingw-w64` in sandbox) | Pending push |
| `M38-T08` | Manifest qualification state enforcement (`proposed` vs `built` vs `staged` vs `runtime-qualified`) | PASS | Pending push |
| `M38-T09` | Native `ApexNativeCore` coexistence & non-override enforcement | PASS | Pending push |
| `M38-T10` | 256-iteration stress & zero leaked bytes + QEMU `[M38_WINE_PASS]` + `6/6` negative verifier | PASS (host + verifier) | Pending push |

## 3. Reuse & Provenance Decisions

- **`wine-dll-candidates` (`shlwapi.dll`, `version.dll`):** Decision = **`Reference`** (recorded in `third_party/UPSTREAM_MANIFEST.json` and `THIRD_PARTY_LICENSES.md`). Shipped runtime and PE32+ DLLs are **`original`** (Paragon OS MIT) with zero Linux runtime dependencies.
- **Remaining 14 `[WineSelectiveUpperLayer]` DLLs:** Stay explicitly marked `status=proposed` (`provenance=proposed-upstream`) in `mergedcomponents/wine_tier_manifest.inf`.

## 4. Known Limitations & Open Items

- ANSI (`*A`) APIs are implemented for `shlwapi.dll` and `version.dll`; `*W` Unicode variants and on-disk `.rsrc` extraction from arbitrary PE images remain open for M39+.
- `VERSION.DLL` and `SHLWAPI.DLL` PE32+ binaries are built in CI where `x86_64-w64-mingw32-gcc` is installed (skipped on hosts without MinGW-w64).
- Verifier self-test count advances from `226/226` (`217/217` auto) to **`232/232` (`223/223` auto)**.
