# Paragon OS Milestone 27 — Broader Third-Party Utility Compatibility Policy (`v0.3.4-m27`)

This policy defines the provenance, build rules, runtime bounds, failure semantics, and independent host reference oracle contract for **Milestone 27 (`v0.3.4-m27`)**, expanding Paragon OS AMD64 from **1** unmodified upstream C utility (`XXD.EXE`, Milestone 16) to **3** independently verified, unmodified upstream C utilities spanning distinct real-world workloads:

1. **Binary hex dump & codec (existing, M16):** `XXD.EXE` (`vim/vim` `v9.1.1616`, commit `eeef7c77436a78cd27047b0f5fa6925d56de3cb0`, `src/xxd/xxd.c`, Vim License).
2. **RFC 1952 `gzip` / DEFLATE compression (new, M27):** `MINIGZIP.EXE` (`madler/zlib` `v1.3.2`, released 2026-02-17, Zlib License — addresses the 7ASecurity audit including CVE-2026-27171).
3. **CommonMark 0.31.2 + GFM Markdown-to-HTML compiler (new, M27):** `MD2HTML.EXE` (`mity/md4c` `v0.6.0`, released 2026-09-17, MIT License — zero-dependency SAX-style parser used by Qt, LibreOffice, Blender).

---

## 1. Pinned Upstream Provenance & Zero-Modification Rule

Every third-party source file is fetched at a pinned release tag and verified by SHA-256 before extraction or compilation (`tools/fetch_m16_xxd.sh`, `tools/fetch_m27_utils.sh`). **Zero source edits, sed patches, or wrapper `main()` shims are permitted.**

| Guest Binary | Upstream Project & Tag | License | Archive / File URL | Verified Size | Pinned SHA-256 |
| :--- | :--- | :--- | :--- | ---: | :--- |
| `XXD.EXE` | `vim/vim` `v9.1.1616` (`eeef7c77...`) | Vim License | `https://raw.githubusercontent.com/vim/vim/eeef7c77436a78cd27047b0f5fa6925d56de3cb0/src/xxd/xxd.c` | — | `722d845d0457d22648fb0a960f81c9098d59ad8df0a437a716edb8ac1a7d5fb3` |
| `MINIGZIP.EXE` | `madler/zlib` `v1.3.2` (`da607da`) | Zlib License | `https://github.com/madler/zlib/releases/download/v1.3.2/zlib-1.3.2.tar.gz` | `1,502,830 B` | `bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16` |
| `MD2HTML.EXE` | `mity/md4c` `v0.6.0` | MIT License | `https://github.com/mity/md4c/archive/refs/tags/v0.6.0.tar.gz` | `268,862 B` | `4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70` |

### Exact Unmodified Source Sets & Build Commands

- **`MINIGZIP.EXE`** (`third_party/zlib/`): `test/minigzip.c` plus the 15 root library C files (`adler32.c`, `compress.c`, `crc32.c`, `deflate.c`, `gzclose.c`, `gzlib.c`, `gzread.c`, `gzwrite.c`, `infback.c`, `inffast.c`, `inflate.c`, `inftrees.c`, `trees.c`, `uncompr.c`, `zutil.c`).
  - Guest PE32+: `x86_64-w64-mingw32-gcc -O2 -s -DNDEBUG -Ithird_party/zlib <sources> -o build/amd64/MINIGZIP.EXE`
  - Host oracle (RFC 1952 Win32 `OS_CODE=10` parity): `gcc -O2 -DNDEBUG -DHAVE_UNISTD_H -DOS_CODE=10 -Ithird_party/zlib <sources> -o <tmp>/minigzip_os10`
  - Host oracle (default Linux `OS_CODE=3`): `gcc -O2 -DNDEBUG -DHAVE_UNISTD_H -Ithird_party/zlib <sources> -o <tmp>/minigzip_host` — verified identical to guest output at every byte **except** RFC 1952 header byte index `9` (`0x0A` NTFS/Win32 per upstream `zutil.h` `#if defined(WIN32) && !defined(__CYGWIN__) #define OS_CODE 10`, vs `0x03` Unix).
- **`MD2HTML.EXE`** (`third_party/md4c/`): `src/md4c.c`, `src/md4c-html.c`, `src/entity.c`, `md2html/cmdline.c`, `md2html/md2html.c`.
  - Guest PE32+: `x86_64-w64-mingw32-gcc -O2 -s -DNDEBUG -DMD4C_USE_UTF8 -DMD_VERSION_MAJOR=0 -DMD_VERSION_MINOR=6 -DMD_VERSION_RELEASE=0 -Ithird_party/md4c/src -Ithird_party/md4c/md2html <sources> -o build/amd64/MD2HTML.EXE`
  - Host oracle: identical flags and unmodified `.c` files compiled with native `gcc` (`100%` byte-for-byte identical HTML/XHTML output).
- **IAT Audit Gate:** `tools/check_pe64_imports.py` must confirm **100%** of PE32+ IAT imports for `MINIGZIP.EXE`, `MD2HTML.EXE`, `XXD.EXE`, and `EXTM27.EXE` resolve against `KERNEL32.DLL` and `MSVCRT.DLL` at build time.

---

## 2. Minimal Runtime Surface Extensions (Zero Padding)

In accordance with roadmap Execution Rule #4, only runtime capacities and exports directly required by unmodified `zlib v1.3.2` and `md4c v0.6.0` are added:

- **`base/ntos/ke/amd64/hal64_bridge.c`:** Bump static kernel pool `POOL64_SIZE` from `512 KiB` to `1,024 KiB` (`1 MiB`) so `Fat32ReadWholeFile` can load stripped third-party PE32+ executables (`~100–200 KiB`) alongside active parent file buffers without exhausting pool memory. Kernel `.bss` end stays well below the `0x00800000` (`8 MiB`) physical frame allocator floor (within `boot64_pd_1g`'s `1 GiB` identity map).
- **`base/subsys/msvcrt_pe64.c`:**
  - Bump lazily allocated per-process `CRT_HEAP_ARENA_SZ` from `256 KiB` to `2,048 KiB` (`2 MiB`, well within `SYSCALL64_ALLOC_VM_EX`'s `16 MiB` cap and automatically reclaimed on process CR3 teardown) because `zlib` DEFLATE state (`~260 KiB` at level 6) exceeds `256 KiB`.
  - Guard `_read()` on disk fds `>= 3` against `CRT_STATUS_END_OF_FILE` (`return 0` rather than `-1`).
  - Add **`+7` exercised standard C/MSVCRT exports** (`152 -> 159` `MSVCRT.DLL` exports; **`331` unique PE32+ exports total** across `KERNEL32`/`MSVCRT`/`USER32`/`GDI32`):
    1. `bsearch` — binary search with explicit `__attribute__((ms_abi))` comparator callback pointer (Win64 ABI; prevents System V register mismatch). Exercised by `md4c/src/entity.c` and `md4c/src/md4c.c`.
    2. `qsort` — non-recursive, `O(n log n)` worst-case heapsort (`O(1)` stack, zero heap allocation, 64-byte chunked swap for arbitrary element sizes) with explicit `__attribute__((ms_abi))` comparator callback pointer. Exercised by `md4c/src/md4c.c`.
    3. `clock` — returns Win64 LLP64 `int32_t` (`clock_t`) milliseconds (`CLOCKS_PER_SEC = 1000`) from `SYSCALL64_QUERY_SYSTEM_TIME` (`200 Hz` PIT ticks × `5`). Exercised by `md4c/md2html/md2html.c`.
    4. `_unlink` — deletes a file via `remove(path)`. Exercised by `zlib/test/minigzip.c`.
    5. `unlink` — alias for `_unlink`. Exercised by `zlib/test/minigzip.c`.
    6. `wcstombs` — UTF-16 (`uint16_t`) to UTF-8 conversion supporting `dst == NULL` length queries and rejecting invalid/unpaired surrogates (`(size_t)-1`, `errno = EILSEQ = 42`). Referenced by `zlib/gzlib.c` (`gzopen_w`).
    7. `_wopen` — converts bounded UTF-16 path (`<= 255` UTF-8 bytes) and delegates to `crt_open_impl()`. Referenced by `zlib/gzlib.c` (`gzopen_w`).
  - Zero changes to `GDI32.DLL` (`22` stateless exports, 2 PE sections), `USER32.DLL` (`42` exports, zero `KeUserModeCallback`), or `KERNEL32.DLL` (`108` exports).

---

## 3. Bounded Scope, Failure Semantics & Edge-Case Matrix

| Failure / Edge Condition | Required Behavior |
| :--- | :--- |
| **`MINIGZIP.EXE` missing input file (`\M27\NOFILE`)** | Emits diagnostic to `stderr` (non-empty), leaves no stray output file, exits **non-zero**. |
| **`MINIGZIP.EXE` corrupt gzip stream (`-d -c \APEX\M27BAD.GZ`)** | Valid RFC 1952 header `1f 8b 08 ... 0a` + 9-byte stored DEFLATE block (`APEX-M27\n`) + inverted CRC-32 trailer (`0x74C5CC16` vs `0x8B3A33E9`); emitting `9 B` clears `state->junk` in unmodified `zlib v1.3.2` (avoiding upstream `gz_look()` trailing-garbage regression fixed in `madler/zlib` commit `03a7e0d` / `v1.4`) so `gzread()` reports `Z_DATA_ERROR` (`incorrect data check`) to `stderr` and exits **non-zero**. |
| **`MD2HTML.EXE` unknown CLI flag (`--no-such-flag`)** | Emits error/usage message to `stderr`, writes zero HTML output file, exits **non-zero**. |
| **`MD2HTML.EXE` missing input file (`\M27\NOFILE.MD`)** | Emits `Cannot open` diagnostic to `stderr`, leaves no stray output file, exits **non-zero**. |
| **`bsearch` edge cases (`nmemb == 0`, `size == 0`, `NULL` pointers, not-found)** | Returns `NULL` without dereferencing invalid pointers or invoking comparator. |
| **`qsort` edge cases (`nmemb < 2`, `size == 0`, `NULL` pointers, adversarial/sorted input)** | Returns immediately without dereferencing or invoking comparator; non-recursive heapsort guarantees `O(n log n)` time and `O(1)` stack without `malloc`. |
| **`wcstombs` invalid UTF-16 / lone surrogate / `dst == NULL` / truncation** | `dst == NULL` returns exact required byte count without NUL; lone surrogate returns `(size_t)-1` with `errno = EILSEQ (42)`; buffer boundary stops cleanly without splitting a multi-byte UTF-8 sequence or writing past `n`. |
| **`_wopen` `NULL`/empty/overlong (`> 255 B`) or invalid surrogate path** | Returns `-1` with `errno = EINVAL (22)` / `ENAMETOOLONG (38)` / `EILSEQ (42)` without invoking syscall. |
| **Pipe payload > `2,048 B` kernel pipe capacity** | Parent `EXTM27.EXE` feeds `stdin` on a dedicated `CreateThread` worker and closes `hStdinWr` at EOF while draining `stdout` and `stderr` pipes concurrently — zero pipe deadlock, 8-bit binary clean for all `256` byte values (`0x00..0xFF`). |
| **Strict-8.3 FAT32 naming for `minigzip` in-place compress/decompress** | `minigzip.c` matches `".gz"` case-sensitively; tests run in subdir CWD `C:\M27\SUB` using extensionless lowercase `data` <-> `data.gz` (`DATA` <-> `DATA.GZ` on FAT32), valid strict-8.3 and identical on case-sensitive Linux host oracles. |
| **File size ceiling** | All generated FAT32 artifacts remain well within the `256 KiB` single-file write ceiling (`Fat32WriteWholeFile`). |
| **Resource reclamation** | After both Boot 1 (`EXTM27.EXE`) and Boot 2 (`EXTM27.EXE --verify-persist`), kernel verifies `0` leaked pages, `0` open files, `0` find handles, `0` pipes, `0` child processes, and `0` sync objects. |

---

## 4. Verification Matrix & Independent Host Oracles

Deterministic fixtures staged into `\APEX\`:
- `M27DOC.MD` (`apps/ext_compat/m27_doc.md`, `> 2,500 B` — exceeds `2,048 B` pipe buffer): CommonMark + GFM headings, fenced code blocks, tables, strikethrough, task lists, nested blockquotes, autolinks, reference links, percent-encoded URLs, named HTML entities (`&copy;`, `&mdash;`, `&euro;`, `&nbsp;`, `&lt;`, `&amp;`, `&gt;`), and numeric/hex entities (`&#65;`, `&#x2605;`).
- `M27DATA.BIN` (`apps/ext_compat/m27_data.bin`, `4,096 B` — exceeds `2,048 B` pipe buffer): all `256` byte values `0x00..0xFF` (including `NUL`, `LF`, `CR`, `0x1A` Ctrl-Z, `0xFF`) plus structured compressible blocks.
- `M27BAD.GZ` (`apps/ext_compat/m27_bad.gz`, `32 B`, IEEE CRC-32 `0xF8CB9600`): valid 10-byte RFC 1952 header (`1f 8b 08 ... 0a`) + valid 14-byte stored DEFLATE block (`APEX-M27\n`) + inverted 4-byte CRC-32 trailer (`0x74C5CC16`) + 4-byte `ISIZE` (`9`), triggering `Z_DATA_ERROR` (`incorrect data check`) consistently across unmodified `zlib v1.3.2`, GNU `gzip`, and Python `gzip`.

Guest execution (`EXTM27.EXE`, artifacts persisted under `C:\M27\`):
1. **`MD2HTML.EXE --version`** -> exits `0`, `stdout` contains `0.6.0`.
2. **`MD2HTML.EXE --github -o \M27\GFM.HTM \APEX\M27DOC.MD`** -> file-to-file GFM HTML output.
3. **`MD2HTML.EXE --full-html --xhtml`** (`stdin` pipe `M27DOC.MD` -> `stdout` pipe -> `C:\M27\XHTML.HTM`) -> multi-chunk blocking pipe streaming.
4. **`MD2HTML.EXE -o sub.htm sub.md`** with child CWD `C:\M27\SUB` -> inherited relative subdir CWD paths (`C:\M27\SUB\SUB.HTM`).
5. **`MINIGZIP.EXE -c -6`** (`stdin` pipe `M27DATA.BIN` -> `stdout` pipe -> `C:\M27\BIN.GZ`) -> 8-bit binary-clean gzip compression (`len < 4096`, starts with `1f 8b 08`).
6. **`MINIGZIP.EXE -d -c`** (`stdin` pipe `BIN.GZ` -> `stdout` pipe -> `C:\M27\BIN.OUT`) -> exact `4,096 B` binary round-trip matching `M27DATA.BIN`.
7. **Subdir CWD in-place compress/unlink & decompress/unlink (`C:\M27\SUB`):** `MINIGZIP.EXE -1 data` -> confirms `data` unlinked and `data.gz` created (copied to `C:\M27\FILE.GZ`), then `MINIGZIP.EXE -d data.gz` -> confirms `data.gz` unlinked and `data` restored identically to `M27DATA.BIN` (`C:\M27\SUB\DATA`).
8. **3-Utility Chained Pipeline (`MD2HTML` -> `MINIGZIP` -> `MINIGZIP -d` -> `XXD`):** `M27DOC.MD` -> `MD2HTML.EXE --github` (`C:\M27\PIPE.HTM`) -> `MINIGZIP.EXE -c -6` (`C:\M27\PIPE.GZ`) -> `MINIGZIP.EXE -d -c` (`C:\M27\PIPE.OUT` == `PIPE.HTM`) -> `XXD.EXE -l 48` on `PIPE.GZ` (`C:\M27\GZHDR.HEX`).
9. **Negative Error-Exit & `stderr` Paths:** `MD2HTML.EXE --no-such-flag`, `MD2HTML.EXE \M27\NOFILE.MD`, `MINIGZIP.EXE \M27\NOFILE`, and `MINIGZIP.EXE -d -c \APEX\M27BAD.GZ` must all return non-zero exit codes with non-empty `stderr`.
10. **Fresh-Boot Persistence (Boot 2 `--verify-persist`):** Reopens all persisted `C:\M27\*` and `C:\M27\SUB\*` files on cold reboot and verifies sizes and CRC-32 checksums match Boot 1 (`C:\M27\MANIFEST.TXT`), plus `fsck.fat 4.2` clean check.
11. **Independent Host Reference Oracles (`tools/verify_m27_oracles.py`):** Compiles the exact same unmodified upstream `third_party/zlib` and `third_party/md4c` (and `third_party/xxd/xxd.c`) with native host `gcc`, extracts every `C:\M27\*` artifact from `apex_disk64.img` via `mcopy`, asserts **byte-for-byte SHA-256 identity** against host reference outputs (plus Python `gzip.decompress()` independent check and default Linux `OS_CODE=3` single-byte header diff check), and ships `--self-test` (`6/6` negative oracle mutations rejected).
12. **Log Verification (`tools/verify_qemu_log.sh --m27` / `--m27-self-test`):** Rejects `10/10` synthetic log mutations.

---

## 5. Known Out-of-Scope Items

- `MD2HTML.EXE --stat` floating-point timing readout (`%4.2f` in `crt_vformat` is non-deterministic timing output, not part of M27 acceptance).
- `MINIGZIP.EXE` on filenames that already contain an extension during in-place compression (`FOO.TXT` -> `FOO.TXT.gz` violates strict 8.3; use `-c` stdout or extensionless filenames).
- Long filenames (LFN), symbolic links, `mmap`, `fork`/`exec`, and multi-drive letters remain explicitly deferred for `v0.3.0`–`v0.4.0`.
