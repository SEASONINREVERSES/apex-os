# Paragon OS Milestone 32 — Milestone Report (Shared NT-Oriented Driver Foundation)

- **Milestone:** M32 (`0.4.3` target; `VERSION` held at `0.4.1` so M30.1 release qualification remains green)
- **Date:** 2026-12-07
- **Baseline:** M31 CI-verified at `066c02f` (GitHub Actions Run #97, `32/2/0`, `3m 55s`)
- **ReactOS Pin:** `9425bc517909906e8299c99653e2558c618a48bd`

## 1. Objective & Scope
Deliver the shared NT-oriented kernel driver foundation required by M33-M42 (IRQL/sync/pool, Object Manager handle ACLs, IRP cancel/remove-lock/lifecycle, 64-bit MDL, shared IRQ/DPC/IO_WORKITEM, PCI bus enumeration + `CM_RESOURCE_LIST`, `MmMapIoSpace` + 64-bit DMA/SGL) and prove the WDM compatibility boundary by compiling and running unmodified ReactOS `drivers/base/null/null.c` on both native host tests and the AMD64 kernel.

## 2. Files Added & Modified
- **Unmodified ReactOS Proof Port:** `third_party/imported/ros-null-drv/null.c` (217 lines, SHA-256 `56bfca7c575bfa800ad24ebea44ecb01a6823ca8543664344c5f0ebfeca17535`), `third_party/imported/ros-null-drv/NOTICE.txt`, `public/include/ddk/wdm.h`.
- **Shared Driver Foundation:** `public/include/apex_drv.h`, `base/ntos/io/io_irq_dpc.c`, `base/ntos/io/io_mdl.c`, `drivers/bus/pci_bus.c`, `base/ntos/mm/amd64/mm_dma64.c`, `base/ntos/io/m32_selftest.c`.
- **Core Kernel Updates:** `public/include/apex_ob.h`, `base/ntos/ob/ob.c`, `public/include/apex_io.h`, `base/ntos/io/io.c`, `base/ntos/ke/amd64/hal64_bridge.c`, `public/include/arch/amd64/apex_arch64.h`, `base/ntos/mm/amd64/vmm64.c`, `base/ntos/ke/amd64/arch64_asm.S`, `base/ntos/ke/amd64/arch64.c`, `base/ntos/init/main64.c`.
- **Verification & Governance:** `tools/host_m32test.c`, `tools/verify_qemu_log.sh` (`--m32` & `--m32-self-test`, 6 new negative mutations -> `196/196`), `third_party/UPSTREAM_MANIFEST.json`, `THIRD_PARTY_LICENSES.md`, `Makefile`, `.github/workflows/ci.yml`.

## 3. Hard-Invariant Check
- Zero `KeUserModeCallback` introduced.
- Zero i386 source deletions; Option 2 `make ARCH=i386 build/apex_krnl.elf` verified locally.
- Zero `continue-on-error` on required CI gates.
- `331` unique PE32+ exports and immutable M29 sentinel (`978576E4`) untouched (`verify_m31_reuse_controls.py` PASS).
- `VERSION` held at `0.4.1`; zero release-mode desktop behavior regressions.

## 4. Verification Matrix (`M32-T01` through `M32-T26`)

Offline verification ran locally with GCC 12.2.0 (`-Wall -Wextra -Werror`) and AddressSanitizer + UndefinedBehaviorSanitizer. Live QEMU AMD64 boot verification executes in GitHub Actions CI (`ci.yml`) upon push.

| Test ID | Area | Verification Scope | Local Host / Build Status | Live QEMU CI Status |
| --- | --- | --- | --- | --- |
| `M32-T01` | IRQL | `KeAssertIrqlPassive` / `KeAssertIrqlAtMost` violation tracking | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T02` | Sync | `FAST_MUTEX` & `ERESOURCE` shared/exclusive contention | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T03` | Pool | 2 MiB coalescing pool, tag-mismatch & double-free guards, 0 leaks | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T04` | Object Mgr | `ObTypeDriver`/`ObTypeDevice`/`ObTypeFile` atomic refcounts & directory removal | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T05` | Handle ACL | `ObReferenceObjectByHandleWithAccess` rejects insufficient access (`STATUS_ACCESS_DENIED`) | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T06` | Driver Lifecycle | `IoLoadDriver` rollback cleans up partial `DEVICE_OBJECT`s on failure | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T07` | Driver Unload | `IoUnloadDriver` + `IoDetachDevice` + `IoDeleteDevice` leak-free teardown | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T08` | IRP Dispatch | Sync + pending `IoCallDriver` / `IoMarkIrpPending` / `IoCompleteRequestEx` | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T09` | IRP Cancel | `IoSetCancelRoutine` / `IoCancelIrp` under global cancel spinlock | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T10` | IRP Guard | Double `IoCompleteRequest` rejected and counted | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T11` | RemoveLock | `IoAcquireRemoveLockEx` / `IoReleaseRemoveLockAndWaitEx` active drain | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T12` | RemoveLock Neg | Post-remove `IoAcquireRemoveLockEx` returns `STATUS_DELETE_PENDING` | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T13` | 64-Bit MDL | `IoAllocateMdl` / `MmProbeAndLockPages` / `MmGetSystemAddressForMdlSafe` / `MmUnlockPages` | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T14` | MDL Neg | Zero-length & unmapped VA rejected safely | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T15` | Shared IRQ | Shared `KINTERRUPT` chain on IRQ0-15 + `IoDisconnectInterrupt` | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T16` | DPC | `KDPC` FIFO ordering & duplicate-insert coalescing | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T17` | WorkItem | `IO_WORKITEM` device-ref hold & `PASSIVE_LEVEL` drain | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T18` | PCI Scan | Multi-function & PCI-to-PCI bridge enumeration | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T19` | PCI BARs | 32-bit I/O, 32-bit MMIO, and 64-bit MMIO BAR size probing | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T20` | Resources | `CM_RESOURCE_LIST` translation for I/O, MMIO, and IRQ lines | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T21` | MMIO | `MmMapIoSpace` (`PCD`/`PWT`/`NX`) & `MmUnmapIoSpace` PTE teardown | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T22` | DMA Buffer | `HalAllocateCommonBuffer` enforces `< 4 GiB` & boundary alignment | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T23` | DMA SGL/Drain | `IoBuildScatterGatherList` coalescing + `IoDmaDrainAdapter` rejection | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T24` | Proof Port Load | Unmodified ReactOS `null.c` `DriverEntry` + `IRP_MJ_CREATE`/`READ`/`WRITE`/`QUERY_INFORMATION`/`CLOSE` | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T25` | Proof Port FastIO | Unmodified ReactOS `null.c` `FastIoRead`/`FastIoWrite` + `NullUnload` (0 leaks) | `pass` (`host_m32test` + ASan/UBSan) | pending CI push |
| `M32-T26` | Governance & Build | `verify_m31_reuse_controls.py` (`8/8` + repo PASS), `verify_qemu_log.sh --m32-self-test` (`6/6`), AMD64 normal + `RELAY=1` + i386 builds | `pass` | pending CI push |

## 5. Offline Build & Test Evidence
- `make host-check`: PASS (`[HOST_M32TEST] PASS (68/68 M32-T01..T26 checks passed, 0 leaked bytes)`).
- `host_m32test` (`-fsanitize=address,undefined -fno-omit-frame-pointer`): PASS (`68/68`, `0` sanitizer errors, `0` leaked bytes).
- `make ARCH=amd64 build/amd64/apex_krnl64.elf` (normal and `RELAY=1`): PASS (0 errors, 0 warnings under `-Werror`).
- `make ARCH=i386 build/apex_krnl.elf`: PASS (Option 2 i386 build-only smoke preserved).
- `python3 -B tools/verify_m31_reuse_controls.py --self-test` & `--repo-root .`: PASS (`8/8` + `imported_candidates=1`, `sentinel=OK`).
- `bash tools/verify_qemu_log.sh --m32-self-test`: PASS (`6/6` negative mutations rejected; repo total `196/196`).

## 6. Known Risks & Next Milestone Handoff
- Live QEMU execution of `M32RunKernelSelfTest()` (`[M32_DRV_PASS]`) and `verify_qemu_log.sh --m32` will be confirmed in GitHub Actions Fast Gate upon push.
- Next milestone: **M33 (`0.4.4`)** — GDI/USER architecture + software display foundation on top of M32's driver/MMIO/PCI/IRP primitives.
