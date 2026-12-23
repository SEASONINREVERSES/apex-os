# Paragon OS — Upstream Reuse & Licensing Policy (`M31`–`M42`)

This policy implements the binding reuse, provenance, and licensing controls for Milestone 31 through `v0.5.0`.

## 1. Pinned ReactOS Reference Revision

- **Repository:** `https://github.com/reactos/reactos`
- **Pinned commit:** `9425bc517909906e8299c99653e2558c618a48bd`
- **Machine-readable manifest:** `third_party/UPSTREAM_MANIFEST.json` (enforced by `tools/verify_m31_reuse_controls.py` on every CI push/PR).
- **Sparse reference checkout helper:** `tools/fetch_reactos_pin.sh` (fetches into `build/reactos-pin/`, never into committed source directories).

## 2. ReactOS-First, Not ReactOS-Blind Procedure

Before implementing any substantial subsystem in M32–M40, follow these eight steps in order:

1. Inspect the Windows contract and available documentation.
2. Inspect the relevant ReactOS implementation at commit `9425bc517909906e8299c99653e2558c618a48bd`.
3. Trace the complete dependency closure (headers, HAL/RTL/Cc/FsRtl/PortCls/C++ runtime, locks, IRQL, DMA).
4. Audit licensing and original upstream provenance at file and component level.
5. Choose one explicit reuse decision (table below).
6. Implement the smallest coherent component (never copy isolated hardware-access routines while silently dropping ownership, locking, or completion rules).
7. Test semantics, failure paths, and AMD64 behavior (pointer width, packing, atomics, calling conventions, DMA address limits).
8. Document intentional deviations.

| Decision | Meaning |
| :--- | :--- |
| **`import`** | Preserve the upstream implementation substantially intact. |
| **`adapt`** | Preserve useful upstream implementation behind an explicit Paragon integration boundary. |
| **`reference`** | Implement independently using documented behavior and reviewed architecture. |
| **`defer`** | Exclude from the qualified release. |

*`pending` is permitted strictly for unimported candidate entries prior to file-level audit.*

## 3. Source Separation & Provenance Rules

To keep upstream code cleanly distinguishable from Paragon modifications:

- **Unmodified or adapted upstream files** live exclusively under `third_party/imported/<component-id>/` and must match a declared entry with `"imported": true` in `third_party/UPSTREAM_MANIFEST.json`. Undeclared directories fail `tools/verify_m31_reuse_controls.py`.
- **Unified diffs / delta records** for any `"modified": true` component are stored under `third_party/patches/<component-id>/` and referenced via `delta_doc`.
- **Inline modification markers:** Any local edit inside an adapted upstream source file must be bracketed with `/* APEX-MOD-BEGIN: <reason> */` and `/* APEX-MOD-END */`.
- **Adaptation glue written by Paragon** lives in Paragon-owned paths (e.g., `base/ntos/`, `drivers/apex_compat/`) rather than silently mixed into unmodified upstream files.
- **Preserved notices:** Upstream copyright headers, `COPYING` / `LICENSE` files, and provenance notes are never stripped; every distributed release bundle copies full notices into `THIRD_PARTY_LICENSES.md` and `NOTICES.txt`.

## 4. Licensing & Conflict Matrix (Mandatory Flags Before Implementation)

Paragon OS core source files are authored under the **MIT License** (`LICENSE`). Under the work order planning assumption, the project accepts compatible open-source obligations for selected reused components, **subject to flagging conflicts before implementation**:

| Component Class | Expected License | Interaction with Paragon OS (MIT) | Distribution & Source Obligation | Conflict Flag |
| :--- | :--- | :--- | :--- | :--- |
| Paragon native source (`base/`, `shell/`, `apps/`) | `MIT` | Native baseline | Retain MIT license notice. | None |
| `zlib` (`v1.3.2`), `md4c` (`v0.6.0`), `lwIP` core | `Zlib`, `MIT`, `BSD-3-Clause` | Compatible with both MIT and GPL-2.0+ | Retain copyright & disclaimer notices. | Low — check ReactOS `rosip/` glue headers separately. |
| `FreeType` | `FTL OR GPL-2.0-or-later` | Dual-licensed; compatible | Credit clause required under FTL, or GPL-2.0+ terms. | Low — verify `LICENSE.TXT` at pinned commit. |
| ReactOS kernel/driver/win32ss files | `GPL-2.0-or-later` (`COPYING`) | MIT code may be combined into a GPL-2.0+ work | **Combined kernel binary (`apex_krnl64.elf`) acquires GPL-2.0-or-later copyleft** and corresponding-source distribution obligations. | **Flag:** Maintainer must accept GPL-2.0+ terms on distributed kernel images containing imported/adapted ReactOS code (individual Paragon `.c` files remain MIT). |
| ReactOS `drivers/filesystems/ext2` (`Ext2fsd`) | `GPL-2.0` *(verify `-only` vs `-or-later`!)* | Compatible with MIT & GPL-2.0+; **incompatible with GPL-3.0 / LGPL-3.0 in the same binary if `GPL-2.0-only`** | Corresponding source under GPL-2.0. | **HIGH AUDIT PRIORITY:** Inspect every file header at `9425bc51...` before choosing `import`/`adapt`. |
| ReactOS `drivers/wdm/audio/drivers/ac97` | **Unverified** *(check WDK sample provenance!)* | Must confirm OSI-compatible open-source terms | **BLOCKED until file-level header audit completes.** | **HIGH AUDIT PRIORITY:** Verify whether files originate from Microsoft WDK samples before reuse; compare against BSD-3-Clause `CMIDriver` or clean C reference driver. |
| Selective Wine DLLs (`shlwapi.dll`, `version.dll`, etc.) | `LGPL-2.1-or-later` | Separate Ring 3 PE32+ DLLs | Retain notices, source access, and user relinking rights for the DLLs. | Low (separate dynamic DLL boundary). |
| Windows-targeted Qt runtime (`Qt5*.dll`, `qwindows.dll`) | `LGPL-3.0-only` *(or commercial/GPL)* | Runs as **separate Ring 3 user-mode process + dynamic DLLs** across the syscall boundary | Never statically link Qt into kernel or GPL-2.0-only binaries; provide notices, corresponding source, and relinking rights. | **Boundary rule:** Syscall/process isolation keeps Qt separate from kernel GPL-2.0 licensing. |

**Hard block rule:** `tools/verify_m31_reuse_controls.py` fails CI if any component marked `"imported": true` or `"decision": "import" | "adapt"` has `"license_audit_status" != "VERIFIED"` or lacks `notice_files`.

## 5. Required Evidence Separation

The following four claims must always be reported separately — establishing one does **not** establish the others:

1. **ReactOS-derived source runs after adaptation.**
2. **Paragon implements a defined NT driver-contract subset.**
3. **A specific unmodified external driver works.**
4. **A specific Windows application works.**

## 6. Shared-Interface Design Record Template (Required Before M32–M40 Implementation)

Before adding or expanding any shared kernel/driver/runtime interface, commit a completed table:

| Area | Required Record |
| :--- | :--- |
| **ABI** | Verified types, layout, alignment, packing, and calling convention (`x86_64` MS ABI vs SysV boundary) |
| **Execution context** | Allowed IRQL / preemption / interrupt context and whether blocking is permitted |
| **Ownership** | Who allocates, references, maps, completes, and frees the object or buffer |
| **Asynchrony** | Pending behavior, completion callbacks, cancellation lock/rules, single-completion guarantee |
| **Failure** | Error propagation (`NTSTATUS` / Win32 error) and partial-initialization rollback |
| **Teardown** | How new work is rejected and how outstanding work drains before resource release |
| **Coverage** | Concrete test IDs (host contract test + QEMU runtime + negative mutation) proving the subset |
