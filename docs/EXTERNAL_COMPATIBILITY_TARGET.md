# External Compatibility Target — Historical M11 Record & `v0.4.0` Status

This document preserves the original **Milestone 11** (`v0.2.26`) record of the first independently compiled external PE32+ executable run on **Paragon OS** (AMD64), and reconciles its Section 5 historical limitations against **`v0.4.0-rc1` (M29)**.

> **Current Status Summary (`v0.4.0-rc1`):** Many limitations originally listed at Milestone 11 have been superseded by Milestones 12–29. See Section 5 below for the exact side-by-side reconciliation, `docs/STATUS.md` for verified CI evidence, and `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md` for the planned (not yet implemented) 32-bit PE32 subsystem.

## 1. Original Milestone 11 Target (`EXTHELLO.EXE`)

- **Source:** `apps/ext_compat/ext_hello.c`
- **Binary:** `EXTHELLO.EXE` (standard PE32+ `x86_64` console executable)
- **Toolchain:** Upstream MinGW-w64 (`x86_64-w64-mingw32-gcc` + GNU `ld`, independent of `tools/mkpe64*.py`)
- **Target Architecture:** `amd64` (Ring 3 Long Mode, MS x64 ABI)

## 2. Reproducible Build Command

    x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-asynchronous-unwind-tables \
      -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 \
      apps/ext_compat/ext_hello.c -lkernel32 -o build/ext_compat/EXTHELLO.EXE

Inspect imports independently with:

    x86_64-w64-mingw32-objdump -p build/ext_compat/EXTHELLO.EXE

## 3. Original M11 Required Imports (`6` Functions)

`EXTHELLO.EXE` imports 6 standard Win32 functions from `KERNEL32.dll`:

- `GetStdHandle`
- `WriteConsoleA`
- `SetLastError`
- `GetLastError`
- `GetTickCount64`
- `ExitProcess`

## 4. Observable Success Criteria (Still Active in CI)

When launched from `\APEX\EXTHELLO.EXE` inside `qemu-system-x86_64`, the test succeeds only when:

1. `Pe64LoadImage` validates and maps the MinGW-w64 PE32+ sections under strict W^X/NX, dynamically loads `\APEX\KERNEL32.DLL`, and binds all 6 IAT entries.
2. `EXTHELLO.EXE` executes in Ring 3, verifies `GetStdHandle(STD_OUTPUT_HANDLE)` and `SetLastError(0x2026)` / `GetLastError()`, calls `GetTickCount64()`, and emits:
   `[EXTCOMPAT64] External MinGW-w64 PE32+ EXTHELLO.EXE PASS (GetStdHandle+WriteConsoleA+LastError+GetTickCount64+ExitProcess)`
3. `EXTHELLO.EXE` terminates cleanly via `ExitProcess(0)` with `NTSTATUS=0x00000000` and zero leaked physical frames.

## 5. Reconciliation: M11 Historical Limitations vs. `v0.4.0-rc1`

| Original M11 (`v0.2.26`) Limitation | Current Status (`v0.4.0-rc1` / M29) |
| :--- | :--- |
| *"No C runtime (`msvcrt.dll` / `ucrtbase.dll`) staged on disk yet"* | **Superseded (M13–M27):** `\APEX\MSVCRT.DLL` is built and staged with **`159` unique exports** and a `2 MiB` heap arena, executing unmodified upstream C utilities (`XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`). `ucrtbase.dll` remains out of scope. |
| *"Minimal `KERNEL32.DLL` export surface (`6` exports; no `VirtualAlloc`, `HeapAlloc`, `CreateFileA`, `LoadLibraryA`, `GetProcAddress`)"* | **Superseded (M12–M27):** Four PE32+ DLLs provide **`331` unique exports** (`KERNEL32.DLL`: `108`, `MSVCRT.DLL`: `159`, `USER32.DLL`: `42`, `GDI32.DLL`: `22`), including `VirtualAlloc`/`VirtualFree`/`VirtualProtect`, Process Heap, dynamic DLL loading, blocking sync, anonymous pipes, writable strict-8.3 FAT32, and bitmap/control GUI APIs. |
| *"`DllMain` not yet invoked; TLS callbacks & `.pdata`/`.xdata` SEH unwind not registered"* | **Partially superseded:** Ring 3 `DllMain` **is** invoked for dynamically loaded DLLs outside kernel locks with atomic `LOADING`->`LOADED` commit/rollback (`M12`/`M17`). TLS directory callbacks and Ring 3 `.pdata`/`.xdata` table-based SEH unwinding remain **not implemented** (`EXTM29L.EXE --fault` verifies isolated child termination with `0xC0000005` instead). |
| *"i386 does not yet have a matching Ring 3 `KERNEL32.DLL` import-binding runtime"* | **Superseded by deprecation policy (M22/M29):** The standalone i386 kernel is **deprecated** and preserved separately at `i386-freeze-v0.2.38c` (`42b154e`); it will not receive a Ring 3 Win32 DLL runtime. Future 32-bit Windows PE32 user-mode execution on AMD64 is planned post-`v0.4.0` (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`). |

## 6. Four-Tier Compatibility Boundary (`v0.4.0`)

- **Supported & tested:** The `331`-export AMD64 PE32+ subset exercised by `15` MinGW-w64 images (`tools/check_pe64_imports.py`), including desktop-launched **APEX DOC STUDIO** (`EXTM28.EXE`), unmodified upstream `XXD.EXE`, `MINIGZIP.EXE`, and `MD2HTML.EXE`, and the M29 negative-path & lifecycle hardening suite (`EXTM29.EXE` + `EXTM29L.EXE`).
- **Deprecated & preserved separately:** Standalone i386 kernel (`i386-freeze-v0.2.38c`, commit `42b154e`, archival export).
- **Planned, not currently supported:** 32-bit PE32 user-mode applications on the AMD64 kernel (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`).
- **Outside this milestone:** General-purpose arbitrary Windows binary compatibility, `ucrtbase.dll`, 32-bit kernel drivers, COM/OLE/DirectX, Wine/Qt runtime execution, SMP/APIC, AHCI/NVMe, FAT32 LFN, named sync/pipes, and overlapped I/O.
