#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_io.h"
#include "apex_drv.h"
#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
#include "arch/amd64/apex_arch64.h"
#endif

#define MDL_POOL_TAG 0x4C444D41U /* 'AMDL' */

/* Kernel-provided or host-mocked VA -> Phys translation */
extern BOOLEAN Mm64TranslateVaToPhys(uint64_t va, uint64_t *out_phys, uint64_t *out_flags);

PMDL IoAllocateMdl(PVOID virtual_address, ULONG length,
                   BOOLEAN secondary_buffer, BOOLEAN charge_quota, PIRP irp) {
    UNUSED(charge_quota);
    if (!virtual_address || length == 0) {
        return NULL;
    }
    uintptr_t va = (uintptr_t)virtual_address;
    if (va + (uintptr_t)length < va) {
        return NULL; /* Address overflow */
    }
    ULONG byte_off = (ULONG)(va & (PAGE_SIZE - 1U));
    ULONG total_span = byte_off + length;
    if (total_span < length) {
        return NULL; /* Overflow */
    }
    ULONG page_cnt = (total_span + PAGE_SIZE - 1U) / PAGE_SIZE;
    if (page_cnt == 0 || page_cnt > MDL_MAX_PAGES) {
        return NULL;
    }

    SIZE_T alloc_sz = sizeof(MDL) + (SIZE_T)(page_cnt - 1U) * sizeof(uint64_t);
    PMDL mdl = (PMDL)ExAllocatePoolWithTag(alloc_sz, MDL_POOL_TAG);
    if (!mdl) {
        return NULL;
    }
    uint8_t *raw = (uint8_t *)mdl;
    for (SIZE_T i = 0; i < alloc_sz; ++i) raw[i] = 0;

    mdl->Next       = NULL;
    mdl->Size       = (USHORT)alloc_sz;
    mdl->MdlFlags   = MDL_ALLOCATED_FIXED_SIZE;
    mdl->StartVa    = (PVOID)(va & ~((uintptr_t)PAGE_SIZE - 1U));
    mdl->ByteOffset = byte_off;
    mdl->ByteCount  = length;
    mdl->PfnCount   = page_cnt;
    mdl->PhysAddr   = 0;

    if (irp) {
        if (!secondary_buffer) {
            irp->MdlAddress = mdl;
        } else {
            PMDL cur = irp->MdlAddress;
            if (!cur) {
                irp->MdlAddress = mdl;
            } else {
                while (cur->Next) cur = cur->Next;
                cur->Next = mdl;
            }
        }
    }
    return mdl;
}

void IoFreeMdl(PMDL mdl) {
    if (!mdl) return;
    if (mdl->MdlFlags & MDL_PAGES_LOCKED) {
        MmUnlockPages(mdl);
    }
    ExFreePoolWithTag(mdl, MDL_POOL_TAG);
}

NTSTATUS MmProbeAndLockPages(PMDL mdl, KPROCESSOR_MODE access_mode, LOCK_OPERATION op) {
    if (!mdl || mdl->ByteCount == 0 || mdl->PfnCount == 0 || mdl->PfnCount > MDL_MAX_PAGES) {
        return STATUS_INVALID_PARAMETER;
    }
    if (mdl->MdlFlags & MDL_PAGES_LOCKED) {
        return STATUS_SUCCESS;
    }

    uint64_t base_va = (uint64_t)(uintptr_t)mdl->StartVa;
    uint64_t end_va  = base_va + (uint64_t)mdl->ByteOffset + (uint64_t)mdl->ByteCount;
    if (end_va <= base_va) {
        return STATUS_ACCESS_VIOLATION;
    }

    if (access_mode == UserMode) {
        if (base_va < PAGE_SIZE || end_va >= MM_USER_PROBE_ADDRESS) {
            return STATUS_ACCESS_VIOLATION;
        }
    }

    for (ULONG i = 0; i < mdl->PfnCount; ++i) {
        uint64_t page_va = base_va + ((uint64_t)i << PAGE_SHIFT);
        uint64_t phys = 0, flags = 0;
        if (!Mm64TranslateVaToPhys(page_va, &phys, &flags)) {
            return STATUS_ACCESS_VIOLATION;
        }
        /* Reject user-mode access to supervisor-only pages */
        if (access_mode == UserMode && !(flags & 0x04ULL)) {
            return STATUS_ACCESS_VIOLATION;
        }
        /* Reject write/modify probe on read-only pages */
        if ((op == IoWriteAccess || op == IoModifyAccess) && !(flags & 0x02ULL)) {
            return STATUS_ACCESS_VIOLATION;
        }
        mdl->PfnArray[i] = phys >> PAGE_SHIFT;
    }

    mdl->PhysAddr = (mdl->PfnArray[0] << PAGE_SHIFT) + mdl->ByteOffset;
    mdl->MdlFlags |= MDL_PAGES_LOCKED;
    return STATUS_SUCCESS;
}

void MmUnlockPages(PMDL mdl) {
    if (!mdl || !(mdl->MdlFlags & MDL_PAGES_LOCKED)) return;
    for (ULONG i = 0; i < mdl->PfnCount; ++i) {
        mdl->PfnArray[i] = 0;
    }
    mdl->PhysAddr       = 0;
    mdl->MappedSystemVa = NULL;
    mdl->MdlFlags &= (USHORT)~(MDL_PAGES_LOCKED | MDL_MAPPED_TO_SYSTEM_VA);
}

PVOID MmGetSystemAddressForMdlSafe(PMDL mdl) {
    if (!mdl || !(mdl->MdlFlags & MDL_PAGES_LOCKED)) {
        return NULL;
    }
    if (mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA) {
        return mdl->MappedSystemVa;
    }
#if defined(APEX_HOST_BUILD)
    mdl->MappedSystemVa = (PVOID)((uint8_t *)mdl->StartVa + mdl->ByteOffset);
#elif defined(__x86_64__)
    /* Single-page or physically contiguous MDL maps directly via DIRECT_PHYS_MAP_BASE */
    BOOLEAN contig = TRUE;
    for (ULONG i = 1; i < mdl->PfnCount; ++i) {
        if (mdl->PfnArray[i] != mdl->PfnArray[i - 1] + 1ULL) {
            contig = FALSE;
            break;
        }
    }
    if (contig) {
        uint64_t phys = (mdl->PfnArray[0] << PAGE_SHIFT) + mdl->ByteOffset;
        mdl->MappedSystemVa = (PVOID)(uintptr_t)(DIRECT_PHYS_MAP_BASE + phys);
    } else {
        /* Fallback for kernel-accessible VA already mapped in current CR3 */
        mdl->MappedSystemVa = (PVOID)((uint8_t *)mdl->StartVa + mdl->ByteOffset);
    }
#else
    mdl->MappedSystemVa = (PVOID)((uint8_t *)mdl->StartVa + mdl->ByteOffset);
#endif
    mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return mdl->MappedSystemVa;
}

ULONG MmGetMdlByteCount(PMDL mdl) {
    return mdl ? mdl->ByteCount : 0U;
}

ULONG MmGetMdlByteOffset(PMDL mdl) {
    return mdl ? mdl->ByteOffset : 0U;
}

uint64_t MmGetMdlPfn(PMDL mdl, ULONG page_index) {
    if (!mdl || !(mdl->MdlFlags & MDL_PAGES_LOCKED) || page_index >= mdl->PfnCount) {
        return 0;
    }
    return mdl->PfnArray[page_index];
}
