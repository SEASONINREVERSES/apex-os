# External Compatibility Target (Milestone 11)

This document records the first independently compiled external PE32+ program executed on **Auberon-OS** (amd64), its exact build recipe, required imports, observable success criteria, and current loader/API limitations.

## 1. Selected Target

- **Source:** apps/ext_compat/ext_hello.c
- **Binary:** EXTHELLO.EXE (standard PE32+ x86_64 console executable)
- **Toolchain:** Upstream MinGW-w64 (x86_64-w64-mingw32-gcc + GNU ld, completely independent of tools/mkpe64*.py)
- **Target Architecture:** amd64 (Ring 3 Long Mode, MS x64 ABI)

## 2. Reproducible Build Command

    x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-asynchronous-unwind-tables \
      -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 \
      apps/ext_compat/ext_hello.c -lkernel32 -o build/ext_compat/EXTHELLO.EXE

Inspect imports independently with:

    x86_64-w64-mingw32-objdump -p build/ext_compat/EXTHELLO.EXE

## 3. Required Imports

EXTHELLO.EXE imports 6 standard Win32 functions from KERNEL32.dll:

- GetStdHandle
- WriteConsoleA
- SetLastError
- GetLastError
- GetTickCount64
- ExitProcess

## 4. Observable Success Criteria

When launched from \APEX\EXTHELLO.EXE inside qemu-system-x86_64, the test succeeds only when:

1. Pe64LoadImage validates and maps the MinGW-w64 PE32+ sections under strict W^X/NX, dynamically loads \APEX\KERNEL32.DLL, and binds all 6 IAT entries.
2. EXTHELLO.EXE executes in Ring 3, verifies GetStdHandle(STD_OUTPUT_HANDLE) and SetLastError(0x2026) / GetLastError(), calls GetTickCount64(), and emits:
   [EXTCOMPAT64] External MinGW-w64 PE32+ EXTHELLO.EXE PASS (GetStdHandle+WriteConsoleA+LastError+GetTickCount64+ExitProcess)
3. EXTHELLO.EXE terminates cleanly via ExitProcess(0) with NTSTATUS=0x00000000 and zero leaked physical frames.

## 5. Observed Limitations & Missing APIs (Scope Boundary)

A single successful -nostdlib console executable validates the PE32+ loader, MS x64 ABI entry/stack alignment, and dynamic KERNEL32.DLL IAT binding, **not** general Win32 application compatibility. Known limitations include:

- **No C runtime (msvcrt.dll / ucrtbase.dll) staged on disk yet:** Standard MinGW-w64 builds without -nostdlib fail import resolution due to missing CRT DLLs.
- **Minimal KERNEL32.DLL export surface:** Only GetStdHandle, WriteConsoleA, SetLastError, GetLastError, GetTickCount64, and ExitProcess are currently exported in the Ring 3 PE32+ KERNEL32.DLL (no VirtualAlloc, HeapAlloc, CreateFileA, LoadLibraryA, or GetProcAddress yet).
- **Loader features not yet executed:** DllMain is not yet invoked for dynamically loaded DLLs, TLS directories/callbacks are not processed, and .pdata/.xdata SEH unwind tables are not registered.
- **Architecture scope:** This target runs on amd64; i386 does not yet have a matching Ring 3 KERNEL32.DLL import-binding runtime.
