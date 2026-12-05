# Auberon-OS Shared-Code & Architecture Dependency Audit (`v0.2.39-m22`)

This audit classifies every architecture-specific file, shared kernel module, header, conditional compilation guard, declarative `.spec` table, tool, linker script, and test harness in **Auberon-OS** prior to proposing any future i386 removal.

**Milestone 22 compliance rule:** **Zero i386 source files have been deleted or disabled by this freeze.** Every potential later cleanup candidate documented below requires its own dedicated PR and validation plan before removal.

## 1. Executive Summary Counts

| Bucket | Count | Classification |
| :--- | ---: | :--- |
| AMD64 kernel total (`ASM_SRCS` + `C_SRCS`) | `48` (`4` ASM + `44` C) | Active primary target |
| i386 kernel total (`ASM_SRCS` + `C_SRCS`) | `58` (`5` ASM + `53` C) | Frozen reference / temp smoke |
| **Shared kernel C modules** (compiled into both kernels) | **`39`** | **A — Shared / AMD64-required** |
| **AMD64-only kernel modules** | **`9`** (`4` ASM + `5` C) | **A — AMD64-required** |
| **i386-only kernel modules** | **`19`** (`5` ASM + `14` C) | **B — i386-only on `main`** (`pe.c` also linked by host test) |
| Files containing `__x86_64__` / `__i386__` guards | **`8`** (`10` directive sites) | **A — Shared** (guard cleanup only if i386 retired) |
| Public headers (`public/include/**/*.h`) | **`34`** | `29` shared, `1` AMD64-only, `4` i386-only direct (`2` unused by AMD64/host) |
| Declarative `.spec` files (`base/**/*.spec`) | **`6`** (`112` i386 stub exports) | **A — Shared** (built for both `ARCH=amd64` and `ARCH=i386`) |

## 2. Classification Tier Definitions

- **Tier A — Shared or AMD64-Required:** Directly required to build, boot, or test `ARCH=amd64` (including Stage 1 host tools, host fuzzers/tests, assets, and external PE32+ binaries). **Never remove.**
- **Tier B — i386-Only Retained on `main`:** Built only when `ARCH=i386` (or by i386-specific host tests). Retained during the temporary i386 smoke-check window on `main`.
- **Tier C — Potential Later Cleanup Candidate:** Subset of Tier B that carries zero AMD64 runtime dependency and could be removed *after* CI smoke checks move exclusively to `i386-freeze-v0.2.38c`, subject to each item's validation plan in Section 7.

## 3. Kernel Source Classification (`Makefile`)

### 3.1 Shared Kernel C Modules — `39` Files (Tier A: AMD64-Required)

- **Built-in kernel apps (`7` files, `13` entrypoints):** `apps/browser_app.c` (1), `apps/explorer_app.c` (1), `apps/foss_suite_app.c` (4), `apps/games_app.c` (1), `apps/media_player_app.c` (1), `apps/productivity_apps.c` (4), `apps/settings_app.c` (1)
- **Executive subsystems (`6`):** `base/ntos/cm/cm.c`, `base/ntos/io/io.c`, `base/ntos/lpc/lpc.c`, `base/ntos/ob/ob.c`, `base/ntos/se/eventlog.c`, `base/ntos/se/se.c`
- **Setup (`2`):** `base/setup/oobe_gui.c`, `base/setup/setup_sif.c`
- **Drivers (`6`):** `drivers/acpi/acpi_pm.c`, `drivers/fs/fat32.c`, `drivers/fs/tjf.c`, `drivers/input/ps2_input.c`, `drivers/storage/ata_pio.c`, `drivers/video/bga_fb.c`
- **Freestanding shared libraries (`8`):** `lib/apex_cmlib/cmlib.c`, `lib/apex_compat/compat_net_reg.c`, `lib/apex_k32/k32.c`, `lib/apex_ldr/ldr.c`, `lib/apex_seh/seh.c`, `lib/apex_test/apex_test.c`, `lib/apex_tjflib/tjflib.c`, `lib/apex_win32/win32_subsys.c`
- **Networking, shell & sessions (`4`):** `net/ndis/ndis.c`, `net/tcpip/tcpip.c`, `shell/desktop.c`, `termsrv/session.c`
- **Win32k graphics core (`6`):** `windows/core/font.c`, `windows/core/icon.c`, `windows/core/splash.c`, `windows/core/theme.c`, `windows/core/wallpaper.c`, `windows/core/win32k.c`

### 3.2 AMD64-Only Kernel Modules — `9` Files (Tier A: AMD64-Required)

- Assembly (`4`): `base/boot/amd64/boot64.S`, `base/ntos/ke/amd64/arch64_asm.S`, `base/ntos/ke/amd64/ctx64.S`, `lib/apex_seh/seh64_asm.S`
- C (`5`): `base/ntos/init/main64.c`, `base/ntos/ke/amd64/arch64.c`, `base/ntos/ke/amd64/hal64_bridge.c`, `base/ntos/ke/amd64/sched64.c`, `base/ntos/mm/amd64/vmm64.c`

### 3.3 i386-Only Kernel Modules — `19` Files (Tier B; Cleanup Candidates Only Under Tier C Plan)

| File | Type | Also Used Outside `ARCH=i386`? | Notes |
| :--- | :--- | :--- | :--- |
| `base/boot/boot.S` | ASM | No | Multiboot v1 + PAE/NX early gate |
| `base/boot/loader_block.c` | C | No | i386 loader parameter block |
| `base/hal/hal_pic.c` | C | No | 8259A PIC driver (amd64 uses `hal64_bridge.c`/`arch64.c`) |
| `base/hal/hal_pit.c` | C | No | i386 PIT timer |
| `base/hal/hal_serial.c` | C | No | i386 COM1 serial driver |
| `base/ntos/init/main.c` | C | No | i386 kernel entry & shell (`v0.2.33` banner at line 42) |
| `base/ntos/ke/gdt.c` | C | No | 32-bit GDT/TSS setup |
| `base/ntos/ke/gdt_flush.S` | ASM | No | Segment register reload |
| `base/ntos/ke/idt.c` | C | No | 32-bit IDT & `#PF` policy handler |
| `base/ntos/ke/isr.S` | ASM | No | 32-bit interrupt stubs |
| `base/ntos/ke/sched.c` | C | No | Cooperative 32-bit scheduler |
| `base/ntos/ke/ssdt.c` | C | No | 32-bit `int 0x2E` SSDT |
| `base/ntos/ke/usermode.S` | ASM | No | 32-bit `iret` Ring 3 transition |
| `base/ntos/mm/pe.c` | C | **Yes (`tools/host_pe32test.c`)** | Raw PE32 image loader tested on host (`64-bit` ASan + `-m32`) |
| `base/ntos/mm/pfn.c` | C | No | 32-bit physical frame allocator |
| `base/ntos/mm/vmm.c` | C | No | 3-level PAE/NX page-table manager |
| `base/ntos/ps/ps.c` | C | No | 32-bit process launcher (`NATIVE.EXE`) |
| `com/com_abi.c` | C | No | In-kernel COM `IUnknown` vtable self-test |
| `lib/apex_seh/seh32_asm.S` | ASM | No | 32-bit `setjmp`/`longjmp` SEH frame support |

## 4. Conditional Architecture Guards (`8` Files, `10` Directive Sites)

No `__i386__` directives exist anywhere in the codebase; all architecture splits in shared files use `__x86_64__`:

| File | Line(s) | Directive | Purpose |
| :--- | :--- | :--- | :--- |
| `base/setup/oobe_gui.c` | `123` | `#ifdef __x86_64__` | Platform architecture string/label |
| `drivers/video/bga_fb.c` | `5`, `110` | `#ifdef __x86_64__` | Include `apex_arch64.h` and map LFB at `0xFFFF900000000000` |
| `lib/apex_seh/seh.c` | `95` | `#ifdef __x86_64__` | Dispatch to 64-bit vs 32-bit SEH unwind context |
| `net/ndis/ndis.c` | `43` | `#ifdef __x86_64__` | 64-bit vs 32-bit DMA/MMIO mapping helper |
| `public/include/apex_ke.h` | `5`–`101` | `#ifndef __x86_64__` | Guard i386 `apex_arch.h`/`apex_loader.h` & 32-bit trap/SSDT decls |
| `public/include/apex_seh.h` | `40` | `#ifdef __x86_64__` | 64-bit vs 32-bit `APEX_JMP_BUF` register layout |
| `public/include/apex_types.h` | `66` | `#ifdef __x86_64__` | Pointer-width typedefs (`ULONG_PTR`, `SIZE_T`, `HANDLE`) |
| `windows/core/win32k.c` | `141`, `183` | `#ifndef __x86_64__` | i386 Shadow SSDT table (`NtUser*`/`NtGdi*`) registration |

## 5. Header Audit (`public/include/`, `34` Files)

- **Shared headers (`29`, Tier A):** `apex_apps.h`, `apex_cm.h`, `apex_cmlib.h`, `apex_compat_net_reg.h`, `apex_eventlog.h`, `apex_font.h`, `apex_hal.h`, `apex_icon.h`, `apex_io.h`, `apex_k32.h`, `apex_ke.h`, `apex_ldr.h`, `apex_lpc.h`, `apex_mm.h`, `apex_net.h`, `apex_ob.h`, `apex_oobe.h`, **`apex_pe.h`** *(included transitively by `apex_ldr.h` for PE header structs on AMD64, i386, and host tests!)*, `apex_se.h`, `apex_seh.h`, `apex_termsrv.h`, `apex_test.h`, `apex_theme.h`, `apex_tjf.h`, `apex_tjflib.h`, `apex_types.h`, `apex_wallpaper.h`, `apex_win32_subsys.h`, `apex_win32k.h`.
- **AMD64-only header (`1`, Tier A):** `arch/amd64/apex_arch64.h` (included by AMD64 kernel sources and `drivers/video/bga_fb.c` under `#ifdef __x86_64__`).
- **i386-only direct headers (`4`, Tier B):**
  - `apex_arch.h` (included by i386 sources + `apex_ke.h` under `#ifndef __x86_64__` + `apex_ps.h`)
  - `apex_loader.h` (included by i386 sources + `apex_ke.h` under `#ifndef __x86_64__`)
  - `apex_com.h` (included only by `base/ntos/init/main.c` and `com/com_abi.c` — zero AMD64/host reference)
  - `apex_ps.h` (included only by i386 kernel files — zero AMD64/host reference)

## 6. User-Mode, `.spec`, Tools, Linker Scripts & Assets

- **Tier A — AMD64-only user-mode & compatibility apps:** `base/cmd/cmd64.c`, `base/guiapp/guiapp64.c`, `base/ntdll/ntdll_native64.c`, `base/ntdll/preempt64_test.c`, `base/subsys/{gdi32,kernel32,msvcrt,user32}_pe64.c`, `base/subsys/win32_user64.h`, `base/subsys/win32hello64.c`, all `16` files under `apps/ext_compat/`.
- **Tier A — Shared `.spec` & manifest files:** `base/ntdll/ntdll.spec`, `base/subsys/{advapi32,gdi32,kernel32,user32,ws2_32}.spec`, `mergedcomponents/{hivesys.inf,txtsetup.sif,wine_tier_manifest.inf}`.
- **Tier A — Shared / AMD64 tools & linker scripts:** `tools/host_{apextest,compat15d,k32test,ldrfuzz,ldrtest,mkhive,sehtest,specgen,tjfutil,w32test}.c`, `tools/mk{disk,fontpack,hive,iconpack,pe64,pe64_dll,pe64_imp}.py`, `tools/stage_compat_runtime.py`, `tools/run_m20_qmp.py`, `tools/run_m21_qmp.py`, `tools/verify_qemu_log.sh`, `tools/verify_i386_freeze.sh`, `tools/fetch_{m16_xxd,upstream_qt5_wine}.sh`, `tools/toolchain-{gcc,clang}.mk`, `tools/build_and_boot_amd64*.sh`, `tools/{apex,dll,gdi32,msvcrt,native,user32}_amd64.ld`, `tools/conformance/apex_probe.c`.
- **Tier B — i386-only user-mode, tools, linker scripts & boot scripts (`7` files):**
  - `base/ntdll/ntdll_native.c` (builds `build/native_hello.exe` for i386)
  - `tools/apex_i386.ld`, `tools/native_i386.ld`
  - `tools/mkpe32.py`
  - `tools/build_and_boot.sh`, `tools/build_and_boot_gui.sh` (updated in M22 to pass explicit `ARCH=i386`)
  - `tools/host_pe32test.c` (links `base/ntos/mm/pe.c` on host — keep even longer if PE32 parser coverage is desired)

## 7. Future Cleanup Candidates & Required Validation Plans (Not Executed in M22)

If a future milestone retires i386 smoke checks from `main`:

1. **Bucket C1 — Isolated i386 boot/HAL/kernel (`18` of the `19` kernel files excluding `pe.c`, plus `apex_{arch,com,loader,ps}.h`, `ntdll_native.c`, `apex_i386.ld`, `native_i386.ld`, `mkpe32.py`, `build_and_boot{,_gui}.sh`):**
   - *Validation plan:* Remove in a single dedicated PR after `docs/CI_POLICY.md` updates; verify `make ARCH=amd64 all` (both `RELEASE` and `RELAY=1`), `make host-check`, 64-bit ASan+UBSan tests, full M1–M21 AMD64 CI suite, and verify `bash tools/verify_i386_freeze.sh i386-freeze-v0.2.38c` still passes cleanly against the tag.
2. **Bucket C2 — `base/ntos/mm/pe.c` & `tools/host_pe32test.c`:**
   - *Validation plan:* Decide whether PE32 `PeLoadImage` host fuzzing/testing still protects future WOW64/32-bit exploration. Keep `public/include/apex_pe.h` regardless because `public/include/apex_ldr.h` depends on it.
3. **Bucket C3 — `#ifdef __x86_64__` branches in the `8` shared files:**
   - *Validation plan:* Simplify only after Bucket C1 lands; do NOT delete `apex_types.h` pointer-width sanity or `-m32` `lib/apex_ldr/ldr.c` overflow tests (`host_ldrtest32` / `host_ldrfuzz32`) unless 32-bit arithmetic checking is intentionally dropped.

## 8. Recommendation: Retain Dormant Code vs. Remove vs. Fork

**Recommended path: Retain dormant i386 code on `main` during the temporary smoke-check window (`3–5` AMD64 milestones).**

- **Why not remove now:** The `19` i386-only kernel files are well isolated (only `8` shared files have `#ifdef __x86_64__` guards, and none block current AMD64 features). Keeping `-m32` host parser tests (`host_ldrtest`, `host_ldrfuzz`) catches real integer-truncation bugs in shared `lib/apex_ldr/ldr.c` for under `3s` of CI time.
- **Why not create a separate fork repo now:** Without a dedicated i386 maintainer, a separate repository immediately adds sync overhead and visibility fragmentation; the immutable `i386-freeze-v0.2.38c` tag and `i386-frozen` branch already provide clean preservation inside `SEASONINREVERSES/apex-os`.
- **When to reconsider:** Reassess after `3–5` AMD64 milestones (for example, once SMP/APIC, AHCI, or mouse/GUI refactors touch shared drivers/headers). If an AMD64 change starts requiring non-trivial throwaway i386 shims, retire the `main` i386 boot step first, update docs to state `main` may no longer build/boot on i386, and execute Bucket C1 as a separate planned cleanup PR.
