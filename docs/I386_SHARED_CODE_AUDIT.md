# Paragon OS Shared-Code & Architecture Dependency Audit (`v0.4.0-rc1`)

This refreshed **Milestone 29** audit classifies every kernel module, header, conditional compilation guard, declarative `.spec` table, user-mode component, tool, linker script, and test harness in **Paragon OS** against the **`v0.4.0-rc1` (M28/M29)** source tree *before* any standalone i386 kernel code is removed.

> **Milestone 29 Compliance Rule:** **Zero i386 source files have been deleted or disabled in `v0.4.0-rc1`.** Do **not** remove any file solely because it uses 32-bit types, compiles with `-m32`, or originated in the i386 implementation. Every future removal must be submitted as a separately reviewable post-`v0.4.0` PR that passes all retained AMD64, PE32, and host-side tests.

## 1. Four-Bucket Classification Definitions

| Bucket | Label | Meaning | Removal Eligibility |
| :--- | :--- | :--- | :--- |
| **B1** | **i386-kernel-only** | Required solely to build/boot the deprecated standalone `ARCH=i386` kernel (`apex_krnl.elf` + `native_hello.exe`). Zero AMD64 runtime or future PE32 user-mode dependency. | **Defer** through `v0.4.0`; candidate for post-`v0.4.0` removal once criteria in `docs/CI_POLICY.md` §5 are met. |
| **B2** | **Shared with AMD64** | Directly required to build, boot, or run `ARCH=amd64` (including shared kernel subsystems, headers, `.spec` tables, AMD64-only modules, and PE32+ DLLs/apps). | **Keep permanently.** |
| **B3** | **Useful to future PE32 compatibility** | PE32 structures, loader logic, or 32-bit image builders reusable for executing 32-bit Windows PE32 user-mode binaries on the AMD64 kernel (`docs/PE32_ON_AMD64_COMPATIBILITY_PLAN.md`). | **Keep** independently of the standalone i386 kernel. |
| **B4** | **Host-side validation infrastructure** | Native host test suites, fuzzers (including `-m32` arithmetic/overflow coverage), disk/asset generators, QMP/oracle verifiers, and freeze-reproduction/export scripts. | **Keep** independently of the standalone i386 kernel. |

## 2. Executive Summary Counts (`v0.4.0-rc1` Tree)

| Category | Count | Primary Bucket(s) | Decision for `v0.4.0` |
| :--- | ---: | :--- | :--- |
| AMD64 kernel total (`ASM_SRCS` + `C_SRCS`) | `48` (`4` ASM + `44` C) | **B2** | **Keep** (sole actively developed kernel) |
| i386 kernel total (`ASM_SRCS` + `C_SRCS`) | `58` (`5` ASM + `53` C) | **B2** (`39`) + **B3** (`1`) + **B1** (`18`) | **Defer** removals (`make ARCH=i386` retained) |
| Shared kernel C modules (both kernels) | `39` | **B2** | **Keep** |
| AMD64-only kernel modules | `9` (`4` ASM + `5` C) | **B2** | **Keep** |
| i386-only kernel modules (`pe.c` separated) | `19` (`5` ASM + `14` C) | **`18` B1 + `1` B3 (`pe.c`)** | **Keep `pe.c`; defer `18` B1** |
| Files with `__x86_64__` guards (`0` `__i386__`) | `8` (`10` directive sites) | **B2** | **Keep** (`oobe_gui.c` updated to line `129`) |
| Public headers (`public/include/**/*.h`) | `34` | `28` B2 + `1` B2/B3 (`apex_pe.h`) + `1` B2 (`apex_arch64.h`) + `4` B1 | **Keep** `30`; **defer** `4` B1 |
| Declarative `.spec` files (`base/**/*.spec`) | `6` (`116` stub exports) | **B2** | **Keep** |
| External compatibility sources & fixtures (`apps/ext_compat/`) | `29` (`23` `.c` + `6` fixtures) | **B2** | **Keep** |
| Tools directory entries (`tools/`) | `49` (`48` files + `conformance/`) | **B2 / B3 / B4** (`4` B1 scripts/ld) | **Keep** B2/B3/B4; **defer** `4` B1 |

## 3. Explicitly Reviewed PE32 & 32-Bit Retention Table

| Path | Size | Bucket | Decision | Rationale |
| :--- | ---: | :--- | :--- | :--- |
| `public/include/apex_pe.h` | `153` lines | **B2 + B3** | **KEEP** | Included transitively by `public/include/apex_ldr.h` for AMD64, i386, and host tests; defines core PE32/PE32+ structures (`IMAGE_DOS_HEADER`, `IMAGE_NT_HEADERS32`, section/export/reloc headers) required for future PE32-on-AMD64 loading. |
| `base/ntos/mm/pe.c` | `382` lines | **B3** | **KEEP** | Implements strict W^X PE32 loader (`PeComputeChecksum`, `PeLoadImage`, `PeGetExportAddress`, `PE32_MAX_IMAGE_SIZE = 64 MiB`, `PE32_MAX_SECTIONS = 96`, pairwise page-overlap check). Linked today by `tools/host_pe32test.c` and directly reusable via a mapping-callback adapter for Phase 1 PE32-on-AMD64. |
| `tools/host_pe32test.c` | `369` lines | **B4** | **KEEP** | Exercises `base/ntos/mm/pe.c` under both 64-bit ASan+UBSan and `-m32` using `mmap(MAP_32BIT)` + `mprotect` `SIGSEGV` verification for NX/RO/RWX/overlap policy. Independent of `qemu-system-i386`. |
| `tools/host_ldrtest.c` (`-m32` build) | host test | **B4** | **KEEP** | Catches 32-bit `size_t` / pointer-width integer truncation in shared `lib/apex_ldr/ldr.c` independently of the i386 kernel. |
| `tools/host_ldrfuzz.c` (`-m32` build) | host fuzz | **B4** | **KEEP** | `20,000`-op 32-bit arithmetic & bounds fuzzer over shared `lib/apex_ldr/ldr.c` (paired with 64-bit ASan+UBSan `20,000`-op run). |
| `tools/mkpe32.py` | tool | **B3 + B4** | **KEEP** | Builds deterministic synthetic PE32 binaries; useful for negative malformed-PE32 test fixtures during future PE32-on-AMD64 work. |
| `tools/verify_i386_freeze.sh` | tool | **B4** | **KEEP** | Authoritative clean-checkout verifier for frozen tag `i386-freeze-v0.2.38c` (`42b154e`). |
| `tools/export_i386_preservation_repo.sh` | tool | **B4** | **KEEP** | Exports standalone archival repository strictly rooted at `i386-freeze-v0.2.38c` (`42b154e`) with zero post-freeze commit leakage. |
| `public/include/apex_types.h` (`#ifdef __x86_64__`) | shared hdr | **B2 + B4** | **KEEP** | Preserves dual-width `ULONG_PTR`/`SIZE_T`/`HANDLE` typedefs required for `-m32` host tests and future 32-bit struct definitions. |
| `lib/apex_seh/seh.c` (`#ifdef __x86_64__`) | shared lib | **B2 + B4** | **KEEP** | Verified by `host_sehtest` (`6/6 PASS`); keep 32-bit guard intact while `-m32` / `ARCH=i386` builds remain active. |

## 4. Kernel Source Classification (`Makefile`)

### 4.1 Shared Kernel C Modules — `39` Files (**B2 — Keep**)

- **Built-in kernel apps (`7` files, `13` entrypoints):** `apps/browser_app.c` (1), `apps/explorer_app.c` (1), `apps/foss_suite_app.c` (4), `apps/games_app.c` (1), `apps/media_player_app.c` (1), `apps/productivity_apps.c` (4), `apps/settings_app.c` (1)
- **Executive subsystems (`6`):** `base/ntos/cm/cm.c`, `base/ntos/io/io.c`, `base/ntos/lpc/lpc.c`, `base/ntos/ob/ob.c`, `base/ntos/se/eventlog.c`, `base/ntos/se/se.c`
- **Setup (`2`):** `base/setup/oobe_gui.c`, `base/setup/setup_sif.c`
- **Drivers (`6`):** `drivers/acpi/acpi_pm.c`, `drivers/fs/fat32.c`, `drivers/fs/tjf.c`, `drivers/input/ps2_input.c`, `drivers/storage/ata_pio.c`, `drivers/video/bga_fb.c`
- **Freestanding shared libraries (`8`):** `lib/apex_cmlib/cmlib.c`, `lib/apex_compat/compat_net_reg.c`, `lib/apex_k32/k32.c`, `lib/apex_ldr/ldr.c`, `lib/apex_seh/seh.c`, `lib/apex_test/apex_test.c`, `lib/apex_tjflib/tjflib.c`, `lib/apex_win32/win32_subsys.c`
- **Networking, shell & sessions (`4`):** `net/ndis/ndis.c`, `net/tcpip/tcpip.c`, `shell/desktop.c`, `termsrv/session.c`
- **Win32k graphics core (`6`):** `windows/core/font.c`, `windows/core/icon.c`, `windows/core/splash.c`, `windows/core/theme.c`, `windows/core/wallpaper.c`, `windows/core/win32k.c`

### 4.2 AMD64-Only Kernel Modules — `9` Files (**B2 — Keep**)

- **Assembly (`4`):** `base/boot/amd64/boot64.S`, `base/ntos/ke/amd64/arch64_asm.S`, `base/ntos/ke/amd64/ctx64.S`, `lib/apex_seh/seh64_asm.S`
- **C (`5`):** `base/ntos/init/main64.c`, `base/ntos/ke/amd64/arch64.c`, `base/ntos/ke/amd64/hal64_bridge.c`, `base/ntos/ke/amd64/sched64.c`, `base/ntos/mm/amd64/vmm64.c`

### 4.3 i386-Only Kernel Modules — `19` Files (`1` **B3 Keep** + `18` **B1 Defer**)

| File | Type | Bucket | Decision | Rationale / External Dependency |
| :--- | :--- | :--- | :--- | :--- |
| `base/ntos/mm/pe.c` | C | **B3** | **Keep** | Linked by `tools/host_pe32test.c` (`64-bit` ASan+UBSan & `-m32`); future PE32-on-AMD64 loader base |
| `base/boot/boot.S` | ASM | **B1** | **Defer** | Multiboot v1 + PAE/NX early i386 gate; no AMD64 or PE32 user-mode reuse |
| `base/boot/loader_block.c` | C | **B1** | **Defer** | i386 loader parameter block |
| `base/hal/hal_pic.c` | C | **B1** | **Defer** | 8259A PIC driver (AMD64 uses `hal64_bridge.c`/`arch64.c`) |
| `base/hal/hal_pit.c` | C | **B1** | **Defer** | i386 PIT timer |
| `base/hal/hal_serial.c` | C | **B1** | **Defer** | i386 COM1 serial driver |
| `base/ntos/init/main.c` | C | **B1** | **Defer** | Deprecated i386 kernel entry & serial shell (`Paragon OS v0.4.0-rc1 (Deprecated i386 Baseline Build)`) |
| `base/ntos/ke/gdt.c` | C | **B1** | **Defer** | 32-bit kernel GDT/TSS setup |
| `base/ntos/ke/gdt_flush.S` | ASM | **B1** | **Defer** | 32-bit segment register reload |
| `base/ntos/ke/idt.c` | C | **B1** | **Defer** | 32-bit IDT & `#PF` policy handler |
| `base/ntos/ke/isr.S` | ASM | **B1** | **Defer** | 32-bit interrupt stubs |
| `base/ntos/ke/sched.c` | C | **B1** | **Defer** | Cooperative 32-bit kernel scheduler |
| `base/ntos/ke/ssdt.c` | C | **B1** | **Defer** | 32-bit `int 0x2E` SSDT (conceptual reference only; preserved in `i386-freeze-v0.2.38c`) |
| `base/ntos/ke/usermode.S` | ASM | **B1** | **Defer** | 32-bit `iret` Ring 3 transition |
| `base/ntos/mm/pfn.c` | C | **B1** | **Defer** | 32-bit physical frame allocator |
| `base/ntos/mm/vmm.c` | C | **B1** | **Defer** | 3-level PAE/NX page-table manager (superseded by 4-level PML4 `vmm64.c`) |
| `base/ntos/ps/ps.c` | C | **B1** | **Defer** | 32-bit process launcher (`NATIVE.EXE`) |
| `com/com_abi.c` | C | **B1** | **Defer** | In-kernel COM `IUnknown` vtable self-test (i386-only) |
| `lib/apex_seh/seh32_asm.S` | ASM | **B1** | **Defer** | 32-bit `setjmp`/`longjmp` SEH frame assembly (check `-m32` host link before ever removing) |

## 5. Conditional Architecture Guards (`8` Files, `10` Directive Sites)

Verified directly across `base/`, `drivers/`, `lib/`, `net/`, `public/`, and `windows/`: zero `__i386__` directives exist anywhere; all guards use `__x86_64__`:

| File | Line(s) | Directive | Bucket | Decision | Notes |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `base/setup/oobe_gui.c` | **`129`** | `#ifdef __x86_64__` | **B2** | **Keep** | Line moved from `123` (M23 audit) to `129` after M28 PS/2 queue update |
| `drivers/video/bga_fb.c` | `5`, `110` | `#ifdef __x86_64__` | **B2** | **Keep** | Includes `apex_arch64.h`; maps LFB at `0xFFFF900000000000` |
| `lib/apex_seh/seh.c` | `95` | `#ifdef __x86_64__` | **B2** | **Keep** | 64-bit vs 32-bit SEH trap unwind context |
| `net/ndis/ndis.c` | `43` | `#ifdef __x86_64__` | **B2** | **Keep** | 64-bit vs 32-bit DMA/MMIO mapping helper |
| `public/include/apex_ke.h` | `5`–`101` | `#ifndef __x86_64__` | **B2** | **Keep** | Guards i386 `apex_arch.h`/`apex_loader.h` & 32-bit trap/SSDT decls |
| `public/include/apex_seh.h` | `40` | `#ifdef __x86_64__` | **B2** | **Keep** | 64-bit vs 32-bit `APEX_JMP_BUF` register layout |
| `public/include/apex_types.h` | `66` | `#ifdef __x86_64__` | **B2 + B4** | **Keep** | Pointer-width typedefs needed by `-m32` host tests |
| `windows/core/win32k.c` | `141`, `183` | `#ifndef __x86_64__` | **B2** | **Keep** | i386 Shadow SSDT registration |

## 6. Public Headers (`public/include/`, `34` Files)

- **B2 — Shared headers (`28`, Keep):** `apex_apps.h`, `apex_cm.h`, `apex_cmlib.h`, `apex_compat_net_reg.h`, `apex_eventlog.h`, `apex_font.h`, `apex_hal.h`, `apex_icon.h`, `apex_io.h`, `apex_k32.h`, `apex_ke.h`, `apex_ldr.h`, `apex_lpc.h`, `apex_mm.h`, `apex_net.h`, `apex_ob.h`, `apex_oobe.h`, `apex_se.h`, `apex_seh.h`, `apex_termsrv.h`, `apex_test.h`, `apex_theme.h`, `apex_tjf.h`, `apex_tjflib.h`, `apex_types.h`, `apex_wallpaper.h`, `apex_win32_subsys.h`, `apex_win32k.h`.
- **B2 + B3 — Shared PE definitions (`1`, Keep):** `apex_pe.h` (`153` lines; required by `apex_ldr.h` and future PE32-on-AMD64).
- **B2 — AMD64-only header (`1`, Keep):** `arch/amd64/apex_arch64.h`.
- **B1 — i386-only direct headers (`4`, Defer):** `apex_arch.h`, `apex_loader.h`, `apex_com.h`, `apex_ps.h` (`apex_com.h` and `apex_ps.h` have zero AMD64 or host reference).

## 7. User-Mode, `.spec`, External Targets & Tools (`v0.4.0-rc1`)

- **B2 — AMD64 user-mode & PE32+ DLLs (Keep):** `base/cmd/cmd64.c`, `base/guiapp/guiapp64.c`, `base/ntdll/ntdll_native64.c`, `base/ntdll/preempt64_test.c`, `base/subsys/{gdi32,kernel32,msvcrt,user32}_pe64.c` (`331` unique exports), `base/subsys/win32_user64.h`, `base/subsys/win32hello64.c`.
- **B2 — External compatibility targets & fixtures (`apps/ext_compat/`, `29` files — Keep):**
  - `23` C sources: `ext_hello.c`, `ext_fail.c`, `ext_mod.c`, `ext_m12.c`, `ext_cksum.c`, `ext_m17.c`, `ext_m17a.c`, `ext_m17f.c`, `ext_m18.c`, `ext_m19.c`, `ext_m19c.c`, `ext_m20.c`, `ext_m21.c`, `ext_m23.c`, `ext_m24.c`, `ext_m24c.c`, `ext_m25.c`, `ext_m25c.c`, `ext_m26.c`, `ext_m27.c`, `ext_m28.c`, `ext_m29.c`, `ext_m29l.c` *(added in M29)*.
  - `6` fixtures: `m13_fixture.txt`, `m16_fixture.txt`, `m16_expected.txt`, `m27_doc.md`, `m27_data.bin`, `m27_bad.gz`.
- **B2 — Shared `.spec` & manifests (`6` `.spec` files = `116` stub exports — Keep):** `base/ntdll/ntdll.spec` (`18`), `base/subsys/advapi32.spec` (`11`), `base/subsys/gdi32.spec` (`16`), `base/subsys/kernel32.spec` (`28`), `base/subsys/user32.spec` (`26`), `base/subsys/ws2_32.spec` (`17`), plus `mergedcomponents/{hivesys.inf,txtsetup.sif,wine_tier_manifest.inf}`.
- **Tools directory (`tools/`, `49` entries total):**
  - **B4 — Host tests & fuzzers (`11` files, Keep):** `host_apextest.c`, `host_compat15d.c`, `host_k32test.c`, `host_ldrfuzz.c`, `host_ldrtest.c`, `host_mkhive.c`, `host_pe32test.c`, `host_sehtest.c`, `host_specgen.c`, `host_tjfutil.c`, `host_w32test.c`.
  - **B4 — QMP, hardening, oracle, fetch, freeze & export tooling (`15` files + `conformance/`, Keep):** `check_pe64_imports.py`, `export_i386_preservation_repo.sh` *(M29)*, `fetch_m16_xxd.sh`, `fetch_m27_utils.sh`, `fetch_upstream_qt5_wine.sh`, `run_m20_qmp.py`, `run_m21_qmp.py`, `run_m23_qmp.py`, `run_m26_qmp.py`, `run_m28_qmp.py`, `run_m29_hardening.py` *(M29)*, `stage_compat_runtime.py`, `verify_i386_freeze.sh`, `verify_m27_oracles.py`, `verify_qemu_log.sh`, `conformance/`.
  - **B2 — Asset, PE32+, build & AMD64 linker scripts (`17` files, Keep):** `mkdisk.py`, `mkfontpack.py`, `mkhive.py`, `mkiconpack.py`, `mkpe64.py`, `mkpe64_dll.py`, `mkpe64_imp.py`, `build_and_boot_amd64.sh`, `build_and_boot_amd64_gui.sh`, `toolchain-gcc.mk`, `toolchain-clang.mk`, `apex_amd64.ld`, `dll_amd64.ld`, `gdi32_amd64.ld`, `msvcrt_amd64.ld`, `native_amd64.ld`, `user32_amd64.ld`.
  - **B3 + B4 — PE32 generator (`1` file, Keep):** `tools/mkpe32.py`.
  - **B1 — i386-only linker & boot scripts (`4` files, Defer):** `tools/apex_i386.ld`, `tools/native_i386.ld`, `tools/build_and_boot.sh`, `tools/build_and_boot_gui.sh`.
- **B1 — i386-only user-mode source (`1` file, Defer):** `base/ntdll/ntdll_native.c` (builds `build/native_hello.exe` for `ARCH=i386`).

*(Check sum for `tools/`: `11` host C files + `15` test/oracle/export scripts + `1` `conformance` dir + `17` AMD64/shared mk/boot/toolchain/ld files + `1` `mkpe32.py` + `4` B1 i386 ld/boot files = **`49`** entries exact.)*

## 8. Post-`v0.4.0` Removal Sequence & Validation Checklist (Deferred)

None of the steps below are executed in `v0.4.0`. When the post-`v0.4.0` criteria in `docs/CI_POLICY.md` §5 are met:

1. **PR 1 — Standalone i386 kernel sources (`B1` only):** Remove the `18` **B1** kernel files (explicitly **excluding** `base/ntos/mm/pe.c`), the `4` **B1** headers (`apex_{arch,com,loader,ps}.h`), `base/ntdll/ntdll_native.c`, `tools/{apex,native}_i386.ld`, and `tools/build_and_boot{,_gui}.sh`.
   - *Required validation:* Confirm `make host-check` (including **both** 64-bit ASan+UBSan and **`-m32`** `host_ldrtest`, `host_ldrfuzz`, and `host_pe32test` linking `base/ntos/mm/pe.c`), `make ARCH=amd64 all` (`RELEASE` + `RELAY=1`), full AMD64 CI gates (M1–M29), and confirm the separate archival preservation repository plus `i386-freeze-v0.2.38c` tag still pass clean reproduction.
2. **PR 2 — Optional `__x86_64__` guard simplification:** Only simplify kernel-only guards in `oobe_gui.c`, `bga_fb.c`, `ndis.c`, `apex_ke.h`, and `win32k.c`. **Retain** `apex_types.h`, `apex_seh.h`, and `lib/apex_seh/seh.c` width handling required by `-m32` host tests.
3. **Never bundle PE32 removal with i386 kernel removal:** `public/include/apex_pe.h`, `base/ntos/mm/pe.c`, `tools/host_pe32test.c`, and `tools/mkpe32.py` remain active unless a separate explicit RFC retires the `PE32_ON_AMD64_COMPATIBILITY_PLAN.md` roadmap.
