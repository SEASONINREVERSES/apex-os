# Apex OS Core AMD64 DLL Export ABI Contracts

The JSON files in this directory are the single authoritative source of truth for the exported ABI of the four shipped Ring 3 PE32+ core DLLs under `\APEX\`:

- `kernel32.exports.json` (`KERNEL32.DLL`, fixed base `0x180000000`, baseline `v0.4.5` high-water mark `108`, 3 sections)
- `msvcrt.exports.json` (`MSVCRT.DLL`, fixed base `0x184000000`, baseline `v0.4.5` high-water mark `159`, 6 `DATA` exports, 3 sections)
- `user32.exports.json` (`USER32.DLL`, fixed base `0x188000000`, baseline `v0.4.5` high-water mark `42`, 3 sections, forbidden import: `GDI32.DLL`)
- `gdi32.exports.json` (`GDI32.DLL`, fixed base `0x18A000000`, baseline `v0.4.5` high-water mark `22`, strictly 2 sections)

## Binding Rules

1. **Append-only ordinals:** Every exported symbol keeps its assigned ordinal permanently from `v0.4.5` onward (`ordinal_base = 1`). Never derive ordinals from alphabetical sort order.
2. **Adding an export:** Assign the next unused integer strictly greater than `high_water_mark`, bump `high_water_mark` to match, and declare `kind` as either `CODE` (executable ELF section) or `DATA` (non-executable ELF section). The builder (`tools/mkpe64_dll.py --contract`) places the function RVA at `EAT[ordinal - ordinal_base]` while keeping the Export Name Table (ENT) strictly ASCII-sorted with `EOT` mapping each sorted name back to `ordinal - ordinal_base`.
3. **Retiring an export:** Move its integer ordinal into `retired_ordinals`, remove the entry from `exports`, and leave `high_water_mark` unchanged. Never recycle a retired ordinal; its EAT slot is emitted as `0`.
4. **Fixed-base PE header accuracy:** Because `mkpe64_dll.py` emits no base relocation directory (Data Directory 5 is `(0, 0)`), every generated core DLL sets `COFF.Characteristics = 0x2023` (`IMAGE_FILE_RELOCS_STRIPPED` set) and `OptionalHeader.DllCharacteristics = 0x0100` (`NX_COMPAT` only; `DYNAMIC_BASE` and `HIGH_ENTROPY_VA` cleared). `LdrApplyRelocationsEx` and `Pe64LoadImage` reject any attempt to load a `RELOCS_STRIPPED` image at an address other than its preferred `ImageBase` with `STATUS_INVALID_PARAMETER`.
5. **Unwind status:** Core DLLs emit no PE32+ `.pdata` Exception Directory (Data Directory 3 is `(0, 0)`). Exported unwind symbols in `KERNEL32.DLL` (`RtlAddFunctionTable`, `RtlCaptureContext`, `RtlLookupFunctionEntry`, `RtlVirtualUnwind`) and `MSVCRT.DLL` (`__C_specific_handler`) are minimal startup/link stubs, so structured SEH/C++ exception unwinding is currently **not guest-usable**.
6. **Independent verification:** `tools/verify_dll_contracts.py` shares no code with `tools/mkpe64_dll.py` and audits the built DLLs directly from the final release `disk-template.img` (plus a synthetic add-export non-renumbering test).
