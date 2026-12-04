# Auberon-OS i386 Memory Protection Policy (PAE + Hardware NX, v0.2.30)

## 1. Paging Architecture
Starting with **v0.2.30 (Milestone 15)**, the `i386` kernel boots directly into **3-level Physical Address Extension (PAE)** paging with 64-bit page-table entries (`uint64_t`):

- **Bootstrap tables (`base/boot/boot.S`):**
  - `boot_pdpt[4]` (4 KiB-aligned): 4 Page Directory Pointer Table entries (`P=1` only; reserved bits `[2:1]`, `[8:5]`, and `[63]` remain strictly `0` per Intel/AMD PAE rules).
  - `boot_pds[4][512]`: 4 pre-allocated Page Directories covering all four 1 GiB virtual quadrants so runtime mappings never require PDPTE mutations or `CR3` reloads.
  - `boot_pts[8][512]`: 8 Page Tables (4096 4 KiB pages = 16 MiB) establishing the higher-half direct physical window at `0x80000000..0x80FFFFFF`.
  - Temporary low identity mapping (`0x00000000..0x003FFFFF`) is torn down by `MmInitializeVirtualMemory()` via `CR3` reload so NULL dereferences fault cleanly.
- **Control registers:** `CR4.PAE = 1`, `CR0.PG = 1`, `CR0.WP = 1`, and (when supported) `IA32_EFER.NXE = 1`.

## 2. CPU Feature Gating & Unsupported-CPU Behavior
1. **No PAE (`CPUID.01h:EDX[6] == 0`):** PAE is required for `i386` v0.2.30+. `boot.S` writes `[BOOT32] FATAL: CPU lacks PAE (CPUID.01h:EDX[6]=0); halting.` to COM1 (`0x3F8`) and halts cleanly.
2. **PAE present, no NX (`CPUID.80000000h < 0x80000001` or `CPUID.80000001h:EDX[20] == 0`):** `boot.S` skips `IA32_EFER` programming, `MmIsPaeNxEnabled()` returns `FALSE`, and `vmm.c` masks out bit 63 (`PTE_PAE_NX`) to avoid reserved-bit page faults. W^X API rejection and `CR0.WP` read-only enforcement remain active, and boot logs `[MM32] i386 PAE active without hardware NX ...` (CI requires `-cpu pentium3,+nx` or `-cpu qemu32,+nx` so hardware NX is actively verified).

## 3. W^X and Page-Protection Mapping (`base/ntos/mm/vmm.c`)
| Win32 Protection | Hardware PAE PTE Flags |
|---|---|
| `PAGE_READONLY` | `P \| U \| NX` (`RW=0, NX=1`) |
| `PAGE_READWRITE`, `PAGE_WRITECOPY` | `P \| U \| RW \| NX` (`RW=1, NX=1`) |
| `PAGE_EXECUTE`, `PAGE_EXECUTE_READ` | `P \| U` (`RW=0, NX=0`) |
| `PAGE_EXECUTE_READWRITE` | **Rejected** (`STATUS_INVALID_PARAMETER`) in `MmAllocateVirtualMemory`, `MmProtectVirtualMemory`, `MmCreateSectionObject`, `MmMapViewOfSection`, and `PeLoadImage` |

Kernel guarded allocations (`MmAllocateGuarded`) are also marked `P | RW | NX` with a non-present trailing guard page.

## 4. Hardware Fault Verification (`qemu-system-i386` + CI)
`base/ntos/ke/idt.c` and `base/ntos/ps/ps.c` contain Ring 3 hardware exceptions cleanly (recording `Vector`, `EIP`, `ErrCode`, and `CR2` via `PsGetLastUserFault32` and returning `STATUS_ACCESS_VIOLATION` without bugchecking the kernel).

During every i386 boot, `run_i386_mem_policy_test()` verifies:
1. `CR4.PAE == 1` and `IA32_EFER.NXE == 1`.
2. PE32 image section PTEs: headers `RO+NX`, `.text` `RX (RO, NX=0)`, `.data` `RW+NX`; RWX sections, direct RWX allocations, and overlapping page-rounded sections rejected.
3. **Ring 3 RX execution succeeds:** executes a 32-bit stub on a `PAGE_EXECUTE_READ` page (`INT 0x2E` -> `NtTerminateProcess(0, 0x1234)`).
4. **Ring 3 write to protected code faults:** writing to the `PAGE_EXECUTE_READ` page triggers hardware `#PF` (`Vector=14`, `ErrCode & 0x07 == 0x07`, `CR2 == code_va`).
5. **Ring 3 execution from NX data page faults:** jumping to a `PAGE_READWRITE` (`NX=1`) page triggers hardware `#PF` (`Vector=14`, `ErrCode & 0x15 == 0x15`, `CR2 == EIP == nx_data_va`).

`tools/verify_qemu_log.sh --i386` strictly asserts the resulting `[MM32] i386 PAE + hardware NX protection policy PASS (...)` line in CI.

## 5. Remaining Differences from AMD64
- **Dynamic linking & CRT parity:** Runtime DLL loading (`LoadLibraryA`/`GetProcAddress`/`FreeLibrary`), dynamic `VirtualAlloc`/`VirtualProtect` syscalls, CRT-linked external binaries, and timer-driven Ring 3 preemption are currently implemented and verified on `amd64` only; `i386` dynamic-linking parity is tracked separately from Milestone 15.
- **Address space:** `i386` uses 3-level PAE (32-bit virtual addresses, 4 GiB space, 16 MiB kernel direct map), whereas `amd64` uses 4-level paging (`PML4 -> PDPT -> PD -> PT`) with canonical 48-bit addresses and `SYSCALL`/`SYSRET`.
