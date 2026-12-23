# Paragon OS Milestone 16 — Unmodified Third-Party Console Utility (`xxd`, v0.2.31)

## 1. Pinned Upstream Selection
- **Utility:** `xxd` (canonical hexadecimal dump utility from the Vim project)
- **Upstream Repository:** `https://github.com/vim/vim`
- **Source File:** `src/xxd/xxd.c` (unmodified)
- **Pinned Version / Commit:** `v9.1.1616` (commit `eeef7c77436a78cd27047b0f5fa6925d56de3cb0`, which includes the CVE-2025-9390 fix)
- **License:** Vim License (open-source, GPL-compatible, Juergen Weigert / Vim Project)
- **Fetch Script:** `tools/fetch_m16_xxd.sh` downloads the exact pinned commit into `third_party/xxd/xxd.c` and verifies its pinned SHA-256 digest (`722d845d0457d22648fb0a960f81c9098d59ad8df0a437a716edb8ac1a7d5fb3`) in CI.

## 2. Build Configuration (Zero Source Modifications)
- **Compiler:** `x86_64-w64-mingw32-gcc` (Ubuntu CI MinGW-w64 cross-toolchain)
- **Command:** `x86_64-w64-mingw32-gcc -O2 -DWIN32 third_party/xxd/xxd.c -o build/amd64/XXD.EXE`
- **Linkage:** Standard dynamic CRT linkage against `MSVCRT.DLL` and `KERNEL32.DLL` (`crt2.o` startup, zero custom linker scripts or source patches).

## 3. Deterministic Fixture & Verified Output
- **Fixture:** `apps/ext_compat/m16_fixture.txt` (48 bytes), staged on FAT32 as `\APEX\M16FIX.TXT`.
- **Invocation:** `XXD.EXE \APEX\M16FIX.TXT` in Ring 3 on `amd64`.
- **Verified Exact Output (`tools/verify_qemu_log.sh`):**
  ```text
  00000000: 4170 6578 204f 5320 2d2d 204d 3136 210a  Paragon OS -- M16!.
  00000010: 556e 6d6f 6469 6669 6564 2078 7864 200a  Unmodified xxd .
  00000020: 5269 6e67 3320 4352 5420 7465 7374 2e0a  Ring3 CRT test..
  [EXTM16_64] Unmodified third-party XXD.EXE PASS (0 leaked pages)
  ```

## 4. Exercised Runtime Surface vs. Known Limitations
- **Exercised `MSVCRT.DLL` surface (138 exports):** `crt2.o` startup (`__getmainargs`, `_initterm`, `_initterm_e`, `atexit`, `exit`, `_cexit`, `_iob` 48-byte `_iobuf` ABI), buffered `FILE *` stdio (`fopen`, `fgetc`/`getc`/`_filbuf`, `fputc`/`putc`/`_flsbuf`, `fputs`, `fwrite`, `fprintf`/`vfprintf`, `fflush`, `fclose`, `feof`, `ferror`, `perror`, `_fileno`/`fileno`, `_setmode`/`setmode`), heap (`malloc`/`calloc`/`realloc`/`free`), string/ctype/parsing (`strlen`, `strcmp`, `strncmp`, `strtol`, `isalnum`, `tolower`, `toupper`, `__pctype_func`, `_isctype`).
- **Exercised `KERNEL32.DLL` surface (78 exports):** `GetCommandLineA`, `GetStdHandle`, `WriteConsoleA`, `CreateFileA`, `ReadFile`, `CloseHandle`, `ExitProcess`, `VirtualAlloc`/`VirtualFree`/`VirtualProtect`, `SetConsoleMode`, `GetConsoleOutputCP`, plus MinGW startup hooks.
- **Known Limitations (Explicitly Outside Milestone 16 Scope):**
  - Read-only FAT32 file I/O (`fopen(..., "wb")` output-file creation is not implemented yet; `xxd` writes to `stdout`).
  - No `stdin` piping or shell I/O redirection (`xxd -r` from stdin or `>` file redirection).
  - Uniprocessor scheduling only; no `CreateProcessA` child spawning or POSIX compatibility layer.
