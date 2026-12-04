# Auberon-OS Milestone 13: File Input and Clean-Room CRT Target Policy (v0.2.28)

This document records the supported Win32 file-input subset, clean-room `MSVCRT.DLL` surface, compiler/linkage choices, and deterministic test fixture for Milestone 13.

## 1. File Input & Command-Line APIs (`KERNEL32.DLL`)

- **`CreateFileA`:** Read-only subset supporting `GENERIC_READ` (`0x80000000`) and `OPEN_EXISTING` (`3`). Write access flags or unsupported creation dispositions return `INVALID_HANDLE_VALUE` with `ERROR_ACCESS_DENIED` (`5`). Missing files return `INVALID_HANDLE_VALUE` with `ERROR_FILE_NOT_FOUND` (`2`).
- **Path normalization:** Accepts `\APEX\<NAME>`, `/APEX/<NAME>`, `C:\APEX\<NAME>`, or bare 8.3 filenames (resolved under `\APEX\`), case-insensitive.
- **`ReadFile`:** Synchronous reads into validated user buffers (`ProbeForWrite`). Returns `TRUE` with `*lpNumberOfBytesRead < nNumberOfBytesToRead` on short reads at end-of-file, and `TRUE` with `*lpNumberOfBytesRead == 0` at EOF.
- **`CloseHandle`:** Releases the kernel file-handle slot and backing buffer. Invalid or double-closed handles return `FALSE` with `ERROR_INVALID_HANDLE` (`6`). Open handles are also reclaimed automatically on process exit.
- **`GetCommandLineA`:** Returns the process command-line string stored in kernel process launch context (`Ps64RunNativePeImageEx`) via `SYSCALL64_GET_COMMAND_LINE`.

## 2. Clean-Room `MSVCRT.DLL` Surface (`base/subsys/msvcrt_pe64.c`)

- Packaged as a strict W^X PE32+ DLL at `0x0000000184000000` (`.text` RX, page-aligned `.data` RW+NX, `.edata` RO) via `tools/mkpe64_dll.py` and `tools/msvcrt_amd64.ld`.
- Exports writable CRT data symbols (`_fmode`, `_commode`, `_acmdln`, `__initenv`, `_iob`) and Win64 `ms_abi` startup/runtime functions required by standard MinGW-w64 `crt2.o` (`__getmainargs`, `__set_app_type`, `__setusermatherr`, `__lconv_init`, `_initterm`, `_initterm_e`, `_onexit`, `atexit`, `_cexit`, `exit`, `_exit`, `_amsg_exit`, `abort`, `__C_specific_handler`, `__iob_func`, `__acrt_iob_func`, `_lock`, `_unlock`, `signal`, `malloc`/`calloc`/`realloc`/`free`, `memcpy`/`memmove`/`memset`/`memcmp`/`strlen`/`strcmp`/`strncmp`/`strcpy`/`strchr`, `puts`/`putchar`/`fwrite`/`fputs`/`fputc`/`fflush`/`vfprintf`/`fprintf`/`printf`/`snprintf`/`sprintf`).
- Variadic formatting functions (`printf`, `fprintf`, `vfprintf`, `snprintf`, `sprintf`) use `__builtin_ms_va_list` to match the Win64 `ms_abi` calling convention.

## 3. Target Build & Deterministic Fixture

- **Target:** `apps/ext_compat/ext_cksum.c` -> `EXTCKSUM.EXE`.
- **Toolchain & flags:** Standard Ubuntu `x86_64-w64-mingw32-gcc -O2 -Wall -Wextra` with default CRT startup (`crt2.o`, no `-nostdlib` and no custom `-e` entry point). Exact imports are inspected in CI with `x86_64-w64-mingw32-objdump -p`.
- **Fixture:** `apps/ext_compat/m13_fixture.txt` staged at `\APEX\M13FIX.TXT` (64 bytes exact, standard IEEE CRC32 = `0x6F794936`).

## 4. Known Limitations

- Read-only FAT32 file I/O (no file creation, writes, or `SetFilePointer` seek yet).
- No overlapped/asynchronous I/O (`lpOverlapped` is ignored).
- No C++ exceptions, floating-point `printf` specifiers (`%f`/`%g`), or locale-dependent multibyte formatting.
