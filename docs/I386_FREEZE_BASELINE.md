# Paragon OS i386 Frozen Baseline & Archival Preservation (`i386-freeze-v0.2.38c`)

The **standalone i386 (`x86-32`) kernel is officially deprecated** in the main **Paragon OS** repository as of **Milestone 29 (`v0.4.0`)**. **AMD64 (`x86_64`)** is the sole actively developed kernel target.

The verified frozen i386 baseline is preserved both inside this repository (`i386-freeze-v0.2.38c` / branch `i386-frozen`) and via a dedicated **archival** standalone preservation repository exported strictly from commit `42b154ea93884e05ad7ede6e60aeb91dc2568467` (`42b154e`). **Zero i386 source files were deleted in `v0.4.0`.** (`M30-D02` / `M30-T03`: external publication and independent clone/fetch verification of `SEASONINREVERSES/paragon-os-i386` remains a required release gate before creating the `v0.4.0` Git tag.)

## 1. Designated Preservation References & Maintenance Status

| Field | Value |
| :--- | :--- |
| Mainline status | **Deprecated** (effective `v0.4.0`; AMD64 is the sole actively developed kernel) |
| Accepted frozen version | `v0.2.38c` (`VERSION`: `0.2.38-m21`) |
| Accepted commit SHA | `42b154ea93884e05ad7ede6e60aeb91dc2568467` (`42b154e`) |
| Commit subject | `v0.2.38c: Fix worker thread CloseHandle, M21 GUI stats/inject-open bugs, and QMP fail-fast` |
| Annotated Git tag (main repo & archive) | `i386-freeze-v0.2.38c` (immutable; never force-rewritten) |
| Preservation branch (main repo) | `i386-frozen` (points to `42b154ea93884e05ad7ede6e60aeb91dc2568467`) |
| Separate preservation repository | Target `SEASONINREVERSES/paragon-os-i386` *(pending publication via `tools/export_i386_preservation_repo.sh --push`; exact live URL recorded prior to final `v0.4.0` tag)* |
| Separate repository maintenance status | **Archival** (read-only historical preservation; no new features, no active pull-request backlog, no AMD64 parity) |
| Authoritative CI evidence | [GitHub Actions Run #69](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47526285424/job/145693444952) (`17/17` steps succeeded in `2m 57s`) |
| Clean-checkout verifier | `bash tools/verify_i386_freeze.sh [i386-freeze-v0.2.38c]` |
| Archival repo export tool | `bash tools/export_i386_preservation_repo.sh [--dry-run | --push]` |
| Independent `M30-T03` gate verifier | `bash tools/publish_v040_release.sh --verify-archive-only` *(hard gate before tagging `v0.4.0`)* |

## 2. Relationship Between Frozen Baseline (`42b154e`) and Later Changes on `main`

**Do not assume the frozen baseline includes any commit merged to `main` after `42b154e`.**

- **`i386-freeze-v0.2.38c` (`42b154e`)** contains the exact repository history up to and including `v0.2.38c` (verified in [CI Run #69](https://github.com/SEASONINREVERSES/paragon-os/actions/runs/47526285424/job/145693444952)). That snapshot predates Milestones 22–29.
- **Later i386-related changes on `main` (M22–M29)** — such as silencing the harmless serial pipe warning in `tools/build_and_boot.sh`, updating `base/ntos/init/main.c` boot-banner strings (`Paragon OS v0.4.0-rc1 (Deprecated i386 Baseline Build)`), compiling shared C files updated for AMD64 (`fat32.c`, `ps2_input.c`, `win32k.c`, `oobe_gui.c`, `shell/desktop.c`), or adding `ShellLaunchExternalApp` returning `STATUS_NOT_SUPPORTED` on i386 — live **only on `main`** for temporary build-only smoke testing (`make ARCH=i386`).
- **Strict ancestry export:** `tools/export_i386_preservation_repo.sh` uses `git bundle create ... i386-freeze-v0.2.38c` so **zero post-freeze commits from `main` leak** into the separate archival repository. By default it adds a single top-level `ARCHIVAL_NOTICE.md` commit on `main` of the exported repository while keeping the annotated tag `i386-freeze-v0.2.38c` pointing **verbatim** to `42b154ea93884e05ad7ede6e60aeb91dc2568467` (pass `--no-archive-doc` to export `42b154e` with no extra commit).
- **Future 32-bit user-mode apps:** Deprecating the standalone i386 kernel does **not** preclude running 32-bit Windows PE32 applications on the AMD64 kernel later; see `docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md` and `docs/I386_SHARED_CODE_AUDIT.md`.

## 3. Verified CI Evidence (Run #69, Commit `42b154e`)

### Step 4 — Host Tools & Shared 32-bit / 64-bit Parser Checks (`9s`)

- `host_tjfutil --self-test`: `PASS`
- `host_sehtest`: `6/6 PASS`
- `host_apextest`: `13 passed, 0 failed, 0 skipped`
- `host_ldrtest` (64-bit & `-m32` 32-bit): `PASS`
- `host_k32test`, `host_w32test`, `host_compat15d`: `PASS`
- `stage_compat_runtime.py`: `7 native, 15 Wine LGPL-2.1, 5 Qt 5.15 LTS` (`27` manifest DLLs, `0` binaries staged)
- `host_ldrfuzz` (64-bit ASan+UBSan & `-m32` 32-bit, `20,000` ops each): `PASS`
- `host_pe32test` (64-bit ASan+UBSan & `-m32` 32-bit raw i386 `PeLoadImage` policy/`mprotect` `SIGSEGV`, bounds & relocation checks): `PASS`

### Step 7 — `make ARCH=i386` Target Build (`5s`)

- `host_specgen` generated `112` i386 stub exports (`ntdll.dll`: `14`, `user32.dll`: `26`, `kernel32.dll`: `28`, `gdi32.dll`: `16`, `advapi32.dll`: `11`, `ws2_32.dll`: `17`).
- `mkfontpack.py`: `3` faces, `95` glyphs, `20,592 B` atlas.
- `mkiconpack.py`: `14` Adwaita icons (`24x24` + `16x16` ARGB).
- Linked outputs: `build/apex_krnl.elf`, `build/native_hello.exe`, `build/SYSTEM.HIV` (`7` keys, `20` values, `1,452` bytes, checksum `0x5A92010D`), `build/apex_disk.img` (`16 MiB` FAT32), `build/apex_tjf.img` (`10` MFT records, checksum `0x0C09B493`).

### Step 9 — `qemu-system-i386` Boot, Protection & CPU Fallback Suite (`57s`)

Packaged via `grub-mkrescue` (`xorriso 1.5.6`, `6,436` ISO sectors) and booted under three distinct CPU profiles:

1. **PAE + Hardware NX (`-M pc -cpu pentium3,+nx -m 256`):**
   - `[CPU32] Ring 3 SSE/SSE2 enabled (CR4.OSFXSR|OSXMMEXCPT, MXCSR=0x1F80).`
   - `[MM32] i386 PAE + hardware NX protection policy PASS (CR4.PAE=1, EFER.NXE=1, RX exec OK, NX #PF Err=0x15, RO write #PF Err=0x07, RWX/overlap rejected)`
   - `\APEX\NATIVE.EXE` launched from FAT32 (`PID=8`, Base `0x00400000`, Entry `0x00401000`, TEB `0x7FFDF000`, 5 Phase-2 checks `PASS`, `ExitStatus=0x0`)
   - `[TJF]` journaled FS self-test: `3/3 PASS`
   - `[SE]` Security Reference Monitor conformance test: `4/4 PASS`
   - `[COM]` `IUnknown` vtable ABI self-test: `3/3 PASS`
   - RTL8139 PCI DMA probe (`52:54:00:12:34:56`, `10.0.2.15/10.0.2.2`, `TX=0, RX=0`)
   - Terminal Services sessions `0` (`0xBF000000`) and `1` (`0xBE000000`)
   - Deterministic `isa-debug-exit=33`, `[VERIFY_QEMU_I386] PASS`, `[HARNESS_SELF_TEST_I386] PASS (4/4)`
2. **PAE Without Hardware NX (`-M pc -cpu pentium3 -m 256`):**
   - `[MM32] i386 PAE active without hardware NX (CPU lacks CPUID.80000001h:EDX[20]); RO/RWX/overlap enforced, NX skipped`
   - Full Ring 3 `NATIVE.EXE` and Phase 5 self-tests `PASS`, `isa-debug-exit=33`, `[VERIFY_QEMU_I386_PAE_NO_NX] PASS`
3. **No-PAE CPU Gate (`-M pc -cpu pentium -m 256`):**
   - `[BOOT32] FATAL: CPU lacks PAE (CPUID.01h:EDX[6]=0); halting.`
   - Cleanly bounded by `timeout 8s`, `[VERIFY_QEMU_I386_NO_PAE] PASS`, `[HARNESS_SELF_TEST_I386_FALLBACKS] PASS (5/5)`

## 4. Capabilities vs. Untested Paths & Limitations

### Verified Capabilities on Frozen i386
- Multiboot v1 -> 3-level PAE paging (`CR4.PAE=1`) with higher-half kernel at `0x80000000`
- Hardware NX (`EFER.NXE=1`, bit 63) when supported by CPUID, graceful RO/RWX/overlap-only fallback when absent, deterministic halt when PAE is absent (`docs/I386_MEMORY_PROTECTION_POLICY.md`)
- Strict W^X PE32 image loader (`base/ntos/mm/pe.c`) rejecting RWX sections and page-rounded overlaps
- Ring 3 `SSE`/`SSE2` initialization, single built-in PE32 user binary (`\APEX\NATIVE.EXE`) via read-only FAT32
- Shared `TJF`, `SE`, registry hive (`CM`), LPC/OB/IO subsystems, cooperative kernel scheduler, and in-kernel `COM` `IUnknown` self-test
- Serial console prompt (`apex-krnl>`) and deterministic `isa-debug-exit` signaling

### Not Implemented on i386 (AMD64-Only Features)
- Dynamic Ring 3 `VirtualAlloc`/`VirtualFree`/`VirtualProtect` and Process Heap (`M12`)
- Runtime PE DLL loading (`LoadLibraryA`/`GetProcAddress`/`FreeLibrary`, `M12`/`M17`)
- Preemptive `200 Hz` timer-driven Ring 3 scheduling, blocking sync (`Event`/`Mutex`/`Semaphore`), & `FXSAVE`/`FXRSTOR` switching (`M14`/`M24`)
- External MinGW-w64 Win32/MSVCRT compatibility DLLs (`KERNEL32.DLL`, `MSVCRT.DLL`, `USER32.DLL`, `GDI32.DLL`) and external applications (`EXTHELLO`–`EXTM29`, `XXD.EXE`, `MINIGZIP.EXE`, `MD2HTML.EXE`)
- Writable strict-8.3 FAT32 namespace (`M18`/`M25`)
- Multi-process dual-CR3 isolation and blocking `stdin`/`stdout`/`stderr` pipes (`M19`/`M24`)
- External Ring 3 bitmap GUI apps, pure Ring 3 controls, desktop launcher, and headless QMP pixel verification (`M20`/`M21`/`M23`/`M26`/`M28`)

### Paths NOT Exercised by CI at `42b154e`
- Interactive graphical i386 boot (`tools/build_and_boot_gui.sh` with `-vga std`)
- Live TCP/IP or ARP packet transmission (`TX=0, RX=0` loopback/probe only)
- Real bare-metal x86-32 hardware (verified strictly under QEMU TCG `-M pc`)
- Clang target builds for `ARCH=i386` (CI builds with `TOOLCHAIN=gcc`)
- External 32-bit third-party Win32 executables

## 5. Toolchain Requirements, Reproduction & Export Commands

Tested CI runner environment: Ubuntu x86_64 (`ubuntu-latest`) with:

    sudo apt-get install -y gcc-multilib nasm mtools grub-pc-bin xorriso \
      qemu-system-x86 python3 python3-pil fonts-dejavu-core

Validate a clean detached checkout of the frozen tag inside the main repo:

    bash tools/verify_i386_freeze.sh i386-freeze-v0.2.38c

Build & boot directly inside a clone of the separate archival repository (or checkout of `i386-freeze-v0.2.38c`):

    git checkout i386-freeze-v0.2.38c
    make ARCH=i386 TOOLCHAIN=gcc all
    TOOLCHAIN=gcc bash tools/build_and_boot.sh

Export and publish the standalone archival preservation repository (dry-run first, then push):

    bash tools/export_i386_preservation_repo.sh --dry-run
    bash tools/export_i386_preservation_repo.sh --push --target SEASONINREVERSES/paragon-os-i386

## 6. Known Issues & Cosmetic Drift at `42b154e`

The frozen commit is preserved verbatim (never force-rewritten). Known non-blocking items observed on `42b154e`:

1. **Stale boot banner (`base/ntos/init/main.c:42`):** Prints `Auberon-OS v0.2.33` despite `VERSION` being `0.2.38-m21`. Cosmetic only; left untouched on the frozen commit to preserve commit integrity.
2. **Pillow deprecation warning (`tools/mkiconpack.py:38`):** `Image.Image.getdata()` emits a Pillow 14 deprecation notice on newer runners.
3. **Harmless pipe warning on Step 9 serial shutdown:** Closing QEMU before the background `ci-exit` loop terminates emits `printf: write error: Broken pipe` on the first i386 run (silenced with `2>/dev/null` on `main` in Milestone 22).
4. **GitHub Actions Node.js 20 warning:** Run #69 logged 1 annotation warning that `actions/checkout@v4` and `actions/upload-artifact@v4` are transitioning to Node.js 24.

## 7. Archival Maintenance Policy

- **Status: Archival.** Once published to `SEASONINREVERSES/paragon-os-i386`, the standalone repository should be marked read-only (GitHub Archive) and carries no SLA for feature additions, PR reviews, or active maintenance.
- **No new features or parity:** All kernel subsystems, Win32/CRT APIs, filesystem write features, and GUI capabilities target **AMD64 only**.
- **Community forks:** Anyone wishing to maintain or extend the standalone 32-bit kernel may freely fork `i386-freeze-v0.2.38c` under the MIT License (preserving `THIRD_PARTY_LICENSES.md`).
- **Mainline preservation references:** `i386-freeze-v0.2.38c` and `i386-frozen` remain retained inside `SEASONINREVERSES/paragon-os` permanently.
