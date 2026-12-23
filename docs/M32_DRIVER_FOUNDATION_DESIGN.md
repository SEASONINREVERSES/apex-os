# Paragon OS Milestone 32 — Shared NT-Oriented Driver Foundation Design & ReactOS Audit

- **Milestone:** M32 (`0.4.3` target; `VERSION` held at `0.4.1` during 0.5.0 work-order development to preserve M30.1 release-bundle checks)
- **Architecture:** AMD64 primary (`x86_64` freestanding kernel), Option 2 i386 build-only smoke preserved
- **ReactOS Pin:** `9425bc517909906e8299c99653e2558c618a48bd` (`https://github.com/reactos/reactos`)
- **Proof Port:** `third_party/imported/ros-null-drv/null.c` (unmodified 217-line ReactOS `drivers/base/null/null.c`, `GPL-2.0-or-later`)

## 1. Shared-Interface Contract (7-Row Architectural Matrix)

Every upcoming subsystem (M33 display, M34 storage/ext2, M36 network, M37 audio) builds on this shared NT-oriented driver ABI rather than bespoke kernel hooks.

| Subsystem / Layer | Public Header(s) | Core Primitives & Data Structures | Concurrency & IRQL Contract | Lifetime & Ownership Rules | Error & Teardown Semantics | Verification Surface |
| --- | --- | --- | --- | --- | --- | --- |
| 1. IRQL, Sync & Tagged Pool | `public/include/apex_drv.h`, `base/ntos/ke/amd64/hal64_bridge.c`, `base/ntos/io/io_irq_dpc.c` | `KIRQL` (`PASSIVE`/`APC`/`DISPATCH`/`DIRQL`), `FAST_MUTEX`, `ERESOURCE`, `APEX_POOL_STATS`, `ExAllocatePoolWithTag`/`ExFreePoolWithTag` (2 MiB coalescing pool) | `KeAssertIrqlPassive`/`KeAssertIrqlAtMost` record violations; `FAST_MUTEX` & `ERESOURCE` require `<= APC_LEVEL`; pool protected by `DISPATCH_LEVEL` spinlock | Every allocation tracks 4-byte tag, header magic, and bidirectional free-block coalescing | Tag mismatch & double-free rejected and counted; `ExQueryPoolStats()` must return to baseline after unload | `host_m32test` (`M32-T01..T03`), ASan+UBSan, `M32RunKernelSelfTest()` |
| 2. Object Manager & Handle ACL | `public/include/apex_ob.h`, `base/ntos/ob/ob.c` | `ObTypeDriver`, `ObTypeDevice`, `ObTypeFile`, `ObRemoveObjectFromDirectory`, `ObReferenceObjectByHandleWithAccess` | Atomic refcounts (`__sync_add_and_fetch` / `__sync_sub_and_fetch`) | Object deleted only when handle count and pointer refcount both reach zero | Insufficient `GrantedAccess` returns `STATUS_ACCESS_DENIED`; removed names reject new lookups immediately | `host_m32test` (`M32-T04..T05`) |
| 3. IRP, Cancel, RemoveLock & Driver Lifecycle | `public/include/apex_io.h`, `base/ntos/io/io.c` | `DRIVER_OBJECT`, `DEVICE_OBJECT`, `IRP`, `IO_STACK_LOCATION`, `IO_REMOVE_LOCK`, `IoLoadDriver`, `IoUnloadDriver`, `IoCancelIrp`, `IoCompleteRequestEx` | Cancel routine swapped atomically under global cancel spinlock (`IoAcquireCancelSpinLock`); `IoReleaseRemoveLockAndWaitEx` drains active I/O | `IoLoadDriver` rolls back all partial `DEVICE_OBJECT`s if `DriverEntry` fails; `IoDeleteDevice` detaches namespace before final deref | Double `IoCompleteRequest` rejected and counted; post-remove `IoAcquireRemoveLockEx` returns `STATUS_DELETE_PENDING` | `host_m32test` (`M32-T06..T12`), `M32RunKernelSelfTest()` |
| 4. 64-Bit MDL & Buffer Mapping | `public/include/apex_drv.h`, `base/ntos/io/io_mdl.c` | `MDL` (`PfnArray[]` 64-bit PFNs), `IoAllocateMdl`, `MmProbeAndLockPages`, `MmUnlockPages`, `MmGetSystemAddressForMdlSafe`, `IoFreeMdl` | `MmProbeAndLockPages` runs at `<= APC_LEVEL`; `MmGetSystemAddressForMdlSafe` safe at `<= DISPATCH_LEVEL` once locked | Caller pairs `MmProbeAndLockPages`/`MmUnlockPages` before `IoFreeMdl` | Unmapped/invalid VA or zero-length buffer rejected with `STATUS_ACCESS_VIOLATION` / `STATUS_INVALID_PARAMETER` | `host_m32test` (`M32-T13..T14`), `M32RunKernelSelfTest()` |
| 5. Shared IRQ, DPC & IO_WORKITEM | `public/include/apex_drv.h`, `base/ntos/io/io_irq_dpc.c`, `base/ntos/ke/amd64/arch64_asm.S`, `base/ntos/ke/amd64/arch64.c` | `KINTERRUPT` (shared IRQ0-15 chains), `KDPC` (FIFO + dedup), `IO_WORKITEM` (`IoAllocateWorkItem`/`IoQueueWorkItem`/`IoFreeWorkItem`) | ISR runs at `DIRQL` (must be non-blocking); `KiDrainDpcQueue()` runs at `DISPATCH_LEVEL`; `IoDrainWorkItems()` runs at `PASSIVE_LEVEL` | `IoQueueWorkItem` holds a device reference until callback completion | `IoDisconnectInterrupt` unlinks handler cleanly; duplicate `KeInsertQueueDpc` coalesces without corruption | `host_m32test` (`M32-T15..T17`), `M32RunKernelSelfTest()` |
| 6. PCI Bus & Resource Translation | `public/include/apex_drv.h`, `drivers/bus/pci_bus.c` | `PCI_DEVICE_INFO`, `CM_RESOURCE_LIST`, `PciEnumerateBus`, `PciFindDeviceById`, `PciFindDeviceByClass`, `PciBuildResourceList`, `PciSetConfigOps` | Config space reads/writes serialized; pluggable ops table supports deterministic host unit tests | Static enumerated bus table (`PCI_MAX_DEVICES`) owned by bus enumerator | Probes 32-bit I/O, 32-bit MMIO, and 64-bit MMIO BAR sizes and restores original BAR values | `host_m32test` (`M32-T18..T20`), live QEMU PCI scan |
| 7. MMIO & 64-Bit DMA Abstraction | `public/include/apex_drv.h`, `base/ntos/mm/amd64/mm_dma64.c`, `base/ntos/mm/amd64/vmm64.c` | `MmMapIoSpace`/`MmUnmapIoSpace` (`0xFFFF910000000000ULL`), `DMA_ADAPTER`, `HalAllocateCommonBuffer`, `IoBuildScatterGatherList`, `IoDmaDrainAdapter` | MMIO maps with `RW | NX | PCD | PWT` (`MmNonCached`) or `PWT` (`MmWriteCombined`); DMA buffer allocation enforces `MaxPhysicalAddress` & `BoundaryBytes` | `MmUnmapIoSpace` clears PTEs + `invlpg`; `IoDmaDrainAdapter` blocks new transfers before teardown | Exceeding `MaxPhysicalAddress` or draining adapter rejects new transfers (`STATUS_INSUFFICIENT_RESOURCES` / `STATUS_DELETE_PENDING`) | `host_m32test` (`M32-T21..T23`), `M32RunKernelSelfTest()` |

## 2. ReactOS-First 8-Step Candidate Audit (M32)

All M32 candidates were audited directly at pinned ReactOS commit `9425bc517909906e8299c99653e2558c618a48bd`.

### Candidate A: `ros-null-drv` (`drivers/base/null/null.c`) — **IMPORTED (UNMODIFIED)**
1. **Upstream Path & Size:** `drivers/base/null/null.c` (217 lines, 6,294 bytes).
2. **Exact SHA-256:** `56bfca7c575bfa800ad24ebea44ecb01a6823ca8543664344c5f0ebfeca17535`.
3. **License & Authors:** `GPL-2.0-or-later` (SPDX `GPL-2.0+`), David Welch (1998-2018) and Alex Ionescu (2007-2018).
4. **Copyleft Boundary Disclosure:** Linking `GPL-2.0-or-later` source into `apex_krnl64.elf` invokes `GPL-2.0-or-later` corresponding-source obligations for the combined distributed binary. Explicitly approved by the project owner before import.
5. **Local Placement:** `third_party/imported/ros-null-drv/null.c` + `third_party/imported/ros-null-drv/NOTICE.txt`.
6. **Delta (`0` lines modified):** Zero edits to `null.c`. Compiled cleanly on both Linux host GCC (`host_m32test`) and freestanding AMD64 kernel GCC (`apex_krnl64.elf`) via `public/include/ddk/wdm.h` and `-fshort-wchar -Ipublic/include/ddk -DDriverEntry=RosNullDriverEntry`.
7. **Exercised NT Surface:** `DriverEntry`, `IoCreateDevice` (7-arg WDM -> `IoCreateDeviceWdm`), `FAST_IO_DISPATCH` (`FastIoRead`, `FastIoWrite`), `IRP_MJ_CREATE`, `IRP_MJ_READ` (`STATUS_END_OF_FILE`), `IRP_MJ_WRITE`, `IRP_MJ_LOCK_CONTROL`, `IRP_MJ_QUERY_INFORMATION` (`FileStandardInformation` / `FileBasicInformation` / `FilePositionInformation`), `IRP_MJ_CLOSE`, and `NullUnload` (`IoDeleteDevice` + `ExFreePoolWithTag`).
8. **Reuse Gate Compliance:** Declared in `third_party/UPSTREAM_MANIFEST.json` (`decision: "import"`, `imported: true`, `modified: false`, `license_audit_status: "VERIFIED"`) and hashed in `THIRD_PARTY_LICENSES.md`; verified by `tools/verify_m31_reuse_controls.py`.

### Candidate B: `ros-remlock` (`ntoskrnl/io/iomgr/remlock.c`) — **REFERENCE ONLY (CLEAN-ROOM MIT)**
1. **Upstream Path & Size:** `ntoskrnl/io/iomgr/remlock.c` (290 lines).
2. **License:** `GPL-2.0-or-later`.
3. **Decision:** `reference` (`imported: false`). Audited semantics (`IoInitializeRemoveLockEx`, `IoAcquireRemoveLockEx`, `IoReleaseRemoveLockEx`, `IoReleaseRemoveLockAndWaitEx`) and implemented clean-room under MIT in `base/ntos/io/io.c`.

### Candidate C: `ros-beep-drv` (`drivers/base/beep/beep.c`) — **DEFERRED TO M37**
1. **Upstream Path & Size:** `drivers/base/beep/beep.c` (411 lines).
2. **License:** `GPL-2.0-or-later`.
3. **Decision:** `defer` (`imported: false`). Deferred in favor of `ros-null-drv` for M32 because `ros-null-drv` exercises the full WDM dispatch + FastIO + unload path with zero legacy PIT speaker dependency; retained as a candidate for M37 audio/beep follow-up.
