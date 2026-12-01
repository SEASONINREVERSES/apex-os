# i386 Memory Protection Policy (Non-PAE 32-Bit Paging)

## Hardware Capability Assessment
The `i386` target (`base/ntos/mm/vmm.c`) uses classic 2-level 32-bit non-PAE paging (`uint32_t` PDE/PTE entries with `PTE_PRESENT`, `PTE_WRITABLE`, and `PTE_USER`). Classic non-PAE 32-bit x86 page tables **do not have a hardware No-Execute (NX/XD) bit** (hardware NX requires 64-bit PAE PTEs or Long Mode with `EFER.NXE`).

## Enforced Policy on `i386`
1. **No Writable-and-Executable Sections (`RWX` Rejected):** `PeLoadImage` (`base/ntos/mm/pe.c`) rejects any PE32 section that sets both `IMAGE_SCN_MEM_WRITE` and `IMAGE_SCN_MEM_EXECUTE`, and `MmProtectVirtualMemory` (`base/ntos/mm/vmm.c`) rejects `PAGE_EXECUTE_READWRITE`.
2. **No Page-Aligned Permission Aliasing:** `PeLoadImage` validates pairwise page-rounded `[va, va + span)` ranges across all sections (and against PE headers) and rejects any overlap before mapping.
3. **Load RW, Then Apply Final Section Protections:** Images are allocated and relocated in `PAGE_READWRITE` (not `PAGE_EXECUTE_READWRITE`). Once relocation succeeds, `PeLoadImage` applies final per-section protections via `MmProtectVirtualMemory`:
   - PE headers: `PAGE_READONLY` (`PTE_WRITABLE = 0`)
   - Executable sections (`.text`): `PAGE_EXECUTE_READ` (`PTE_WRITABLE = 0`, write-protected in hardware)
   - Writable data sections (`.data`): `PAGE_READWRITE` (`PTE_WRITABLE = 1`)
   - Read-only data sections (`.rdata`, `.reloc`): `PAGE_READONLY` (`PTE_WRITABLE = 0`)

## Explicit Non-PAE Limitation
Because non-PAE 32-bit PTEs lack an NX/XD bit, `i386` enforces **read-only code/header protection and RWX/overlap rejection**, but **does not claim hardware non-executable data (NX) enforcement**. Full hardware W^X + NX enforcement is provided on `amd64` (4-level PML4 with `EFER.NXE` and `PAGE64_NX`).
