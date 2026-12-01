#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_mm.h"

#define VAD_POOL_TAG 0x20646156U /* 'Vad ' */

extern uint32_t boot_page_directory[1024];

static uint32_t *g_PageDirectory = NULL;

static inline void invlpg(ULONG va) {
    __asm__ __volatile__ ("invlpg (%0)" : : "r"(va) : "memory");
}

static ULONG protect_to_pte_flags(ULONG protect, BOOLEAN user_space) {
    ULONG flags = PTE_PRESENT;
    if (user_space) {
        flags |= PTE_USER;
    }
    if (protect == PAGE_READWRITE ||
        protect == PAGE_EXECUTE_READWRITE ||
        protect == PAGE_WRITECOPY) {
        flags |= PTE_WRITABLE;
    }
    return flags;
}

void MmInitializeVirtualMemory(void) {
    /* Access the active bootstrap page directory through the higher-half direct window */
    ULONG pd_phys = (ULONG)(uintptr_t)boot_page_directory;
    g_PageDirectory = (uint32_t *)MmPhysToVirt(pd_phys);
}

NTSTATUS MmMapPage(ULONG virt_addr, ULONG phys_addr, ULONG pte_flags) {
    if (!g_PageDirectory) {
        return STATUS_UNSUCCESSFUL;
    }

    ULONG pde_idx = (virt_addr >> 22) & 0x3FFU;
    ULONG pte_idx = (virt_addr >> 12) & 0x3FFU;

    uint32_t pde = g_PageDirectory[pde_idx];
    uint32_t *pt_virt = NULL;

    if ((pde & PTE_PRESENT) == 0) {
        ULONG pt_pfn = MmAllocatePhysicalPage();
        if (pt_pfn == 0 || (pt_pfn << PAGE_SHIFT) >= MM_DIRECT_MAP_LIMIT) {
            return STATUS_NO_MEMORY;
        }
        ULONG pt_phys = pt_pfn << PAGE_SHIFT;
        pt_virt = (uint32_t *)MmPhysToVirt(pt_phys);
        for (ULONG i = 0; i < 1024U; ++i) {
            pt_virt[i] = 0;
        }
        ULONG pde_flags = PTE_PRESENT | PTE_WRITABLE;
        if (virt_addr < KERNEL_VA_BASE || (pte_flags & PTE_USER)) {
            pde_flags |= PTE_USER;
        }
        g_PageDirectory[pde_idx] = pt_phys | pde_flags;
    } else {
        /* Ensure PDE allows user access if mapping a user page */
        if ((pte_flags & PTE_USER) && ((pde & PTE_USER) == 0)) {
            g_PageDirectory[pde_idx] |= PTE_USER;
        }
        pt_virt = (uint32_t *)MmPhysToVirt(pde & ~0xFFFU);
    }

    pt_virt[pte_idx] = (phys_addr & ~0xFFFU) | (pte_flags & 0xFFFU) | PTE_PRESENT;
    invlpg(virt_addr);
    return STATUS_SUCCESS;
}

void MmUnmapPage(ULONG virt_addr) {
    if (!g_PageDirectory) {
        return;
    }
    ULONG pde_idx = (virt_addr >> 22) & 0x3FFU;
    ULONG pte_idx = (virt_addr >> 12) & 0x3FFU;
    uint32_t pde = g_PageDirectory[pde_idx];
    if ((pde & PTE_PRESENT) == 0) {
        return;
    }
    uint32_t *pt_virt = (uint32_t *)MmPhysToVirt(pde & ~0xFFFU);
    pt_virt[pte_idx] = 0;
    invlpg(virt_addr);
}

ULONG MmQueryPhysicalAddress(ULONG virt_addr) {
    if (!g_PageDirectory) {
        return 0;
    }
    ULONG pde_idx = (virt_addr >> 22) & 0x3FFU;
    ULONG pte_idx = (virt_addr >> 12) & 0x3FFU;
    uint32_t pde = g_PageDirectory[pde_idx];
    if ((pde & PTE_PRESENT) == 0) {
        return 0;
    }
    uint32_t *pt_virt = (uint32_t *)MmPhysToVirt(pde & ~0xFFFU);
    uint32_t pte = pt_virt[pte_idx];
    if ((pte & PTE_PRESENT) == 0) {
        return 0;
    }
    return (pte & ~0xFFFU) | (virt_addr & 0xFFFU);
}

ULONG MmQueryPteFlags(ULONG virt_addr) {
    if (!g_PageDirectory) return 0;
    ULONG pde_idx = (virt_addr >> 22) & 0x3FFU;
    ULONG pte_idx = (virt_addr >> 12) & 0x3FFU;
    uint32_t pde = g_PageDirectory[pde_idx];
    if ((pde & PTE_PRESENT) == 0) return 0;
    uint32_t *pt_virt = (uint32_t *)MmPhysToVirt(pde & ~0xFFFU);
    uint32_t pte = pt_virt[pte_idx];
    if ((pte & PTE_PRESENT) == 0) return 0;
    return pte & 0xFFFU;
}

void MmInitializeVadList(PLIST_ENTRY vad_head) {
    InitializeListHead(vad_head);
}

static BOOLEAN vad_range_overlaps(PLIST_ENTRY vad_head, ULONG start_vpn, ULONG end_vpn) {
    for (PLIST_ENTRY e = vad_head->Flink; e != vad_head; e = e->Flink) {
        PMMVAD v = CONTAINING_RECORD(e, MMVAD, ListEntry);
        if (start_vpn <= v->EndingVpn && end_vpn >= v->StartingVpn) {
            return TRUE;
        }
    }
    return FALSE;
}

static ULONG find_free_user_va(PLIST_ENTRY vad_head, ULONG num_pages) {
    /* Scan user virtual space starting at 0x10000000 in 64 KiB steps */
    for (ULONG va = 0x10000000U; va < 0x70000000U; va += 0x10000U) {
        ULONG start_vpn = va >> PAGE_SHIFT;
        ULONG end_vpn   = start_vpn + num_pages - 1U;
        if (!vad_range_overlaps(vad_head, start_vpn, end_vpn)) {
            return va;
        }
    }
    return 0;
}

NTSTATUS MmAllocateVirtualMemory(PLIST_ENTRY vad_head,
                                 ULONG *base_address,
                                 SIZE_T *region_size,
                                 ULONG allocation_type,
                                 ULONG protect) {
    if (!vad_head || !base_address || !region_size || *region_size == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    UNUSED(allocation_type);

    ULONG num_pages = (*region_size + PAGE_SIZE - 1U) >> PAGE_SHIFT;
    ULONG va = (*base_address) & ~(PAGE_SIZE - 1U);

    if (va == 0) {
        va = find_free_user_va(vad_head, num_pages);
        if (va == 0) {
            return STATUS_NO_MEMORY;
        }
    } else {
        if (va >= MM_USER_PROBE_ADDRESS) {
            return STATUS_ACCESS_VIOLATION;
        }
        if (vad_range_overlaps(vad_head, va >> PAGE_SHIFT, (va >> PAGE_SHIFT) + num_pages - 1U)) {
            return STATUS_CONFLICTING_ADDRESSES;
        }
    }

    PMMVAD vad = (PMMVAD)ExAllocatePoolWithTag(sizeof(MMVAD), VAD_POOL_TAG);
    if (!vad) {
        return STATUS_NO_MEMORY;
    }
    vad->StartingVpn   = va >> PAGE_SHIFT;
    vad->EndingVpn     = (va >> PAGE_SHIFT) + num_pages - 1U;
    vad->Protection    = protect;
    vad->Flags         = MEM_COMMIT;
    vad->SectionObject = NULL;

    ULONG pte_flags = protect_to_pte_flags(protect, TRUE);
    for (ULONG i = 0; i < num_pages; ++i) {
        ULONG pfn = MmAllocatePhysicalPage();
        if (pfn == 0 || (pfn << PAGE_SHIFT) >= MM_DIRECT_MAP_LIMIT) {
            ExFreePoolWithTag(vad, VAD_POOL_TAG);
            return STATUS_NO_MEMORY;
        }
        ULONG phys = pfn << PAGE_SHIFT;
        uint8_t *kptr = (uint8_t *)MmPhysToVirt(phys);
        for (ULONG b = 0; b < PAGE_SIZE; ++b) {
            kptr[b] = 0;
        }
        NTSTATUS st = MmMapPage(va + (i << PAGE_SHIFT), phys, pte_flags);
        if (!NT_SUCCESS(st)) {
            MmFreePhysicalPage(pfn);
            ExFreePoolWithTag(vad, VAD_POOL_TAG);
            return st;
        }
    }

    InsertTailList(vad_head, &vad->ListEntry);
    *base_address = va;
    *region_size  = num_pages << PAGE_SHIFT;
    return STATUS_SUCCESS;
}

NTSTATUS MmFreeVirtualMemory(PLIST_ENTRY vad_head, ULONG base_address) {
    if (!vad_head) {
        return STATUS_INVALID_PARAMETER;
    }
    ULONG target_vpn = base_address >> PAGE_SHIFT;
    for (PLIST_ENTRY e = vad_head->Flink; e != vad_head; e = e->Flink) {
        PMMVAD vad = CONTAINING_RECORD(e, MMVAD, ListEntry);
        if (vad->StartingVpn == target_vpn) {
            for (ULONG vpn = vad->StartingVpn; vpn <= vad->EndingVpn; ++vpn) {
                ULONG va   = vpn << PAGE_SHIFT;
                ULONG phys = MmQueryPhysicalAddress(va);
                MmUnmapPage(va);
                if (phys != 0 && !vad->SectionObject) {
                    MmFreePhysicalPage(phys >> PAGE_SHIFT);
                }
            }
            e->Blink->Flink = e->Flink;
            e->Flink->Blink = e->Blink;
            ExFreePoolWithTag(vad, VAD_POOL_TAG);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS MmProtectVirtualMemory(PLIST_ENTRY vad_head,
                                ULONG base_address,
                                SIZE_T region_size,
                                ULONG new_protect) {
    (void)vad_head;
    if (!g_PageDirectory || region_size == 0 ||
        base_address < 0x10000U || base_address >= MM_USER_PROBE_ADDRESS ||
        region_size > (SIZE_T)(MM_USER_PROBE_ADDRESS - base_address)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (new_protect == PAGE_EXECUTE_READWRITE) {
        return STATUS_INVALID_PARAMETER;
    }
    ULONG start = base_address & ~(PAGE_SIZE - 1U);
    ULONG end   = (base_address + (ULONG)region_size + PAGE_SIZE - 1U) & ~(PAGE_SIZE - 1U);
    if (end <= start || end > MM_USER_PROBE_ADDRESS) {
        return STATUS_INVALID_PARAMETER;
    }

    for (ULONG cur = start; cur < end; cur += PAGE_SIZE) {
        if ((MmQueryPteFlags(cur) & PTE_PRESENT) == 0) {
            return STATUS_INVALID_PARAMETER;
        }
    }

    ULONG pte_flags = protect_to_pte_flags(new_protect, TRUE);
    for (ULONG cur = start; cur < end; cur += PAGE_SIZE) {
        ULONG pde_idx = (cur >> 22) & 0x3FFU;
        ULONG pte_idx = (cur >> 12) & 0x3FFU;
        uint32_t *pt_virt = (uint32_t *)MmPhysToVirt(g_PageDirectory[pde_idx] & ~0xFFFU);
        uint32_t phys = pt_virt[pte_idx] & ~0xFFFU;
        pt_virt[pte_idx] = phys | (pte_flags & 0xFFFU) | PTE_PRESENT;
        invlpg(cur);
    }
    return STATUS_SUCCESS;
}

void MmCleanupVadList(PLIST_ENTRY vad_head) {
    if (!vad_head) return;
    while (!IsListEmpty(vad_head)) {
        PLIST_ENTRY e = vad_head->Flink;
        PMMVAD vad = CONTAINING_RECORD(e, MMVAD, ListEntry);
        MmFreeVirtualMemory(vad_head, vad->StartingVpn << PAGE_SHIFT);
    }
}

NTSTATUS MmCreateSectionObject(SIZE_T max_size,
                               ULONG protect,
                               ULONG attributes,
                               PSECTION_OBJECT *out_section) {
    if (!out_section || max_size == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    PSECTION_OBJECT sec = NULL;
    NTSTATUS st = ObCreateObject(ObTypeSection, sizeof(SECTION_OBJECT),
                                 "Section", 0, (PVOID *)&sec);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    ULONG pages = (max_size + PAGE_SIZE - 1U) >> PAGE_SHIFT;
    ULONG base_pfn = MmAllocatePhysicalPage();
    if (base_pfn == 0) {
        ObDereferenceObject(sec);
        return STATUS_NO_MEMORY;
    }
    sec->SizeOfSection = pages << PAGE_SHIFT;
    sec->Attributes    = attributes;
    sec->Protection    = protect;
    sec->BasePhysPfn   = base_pfn;
    sec->PageCount     = 1;
    *out_section = sec;
    return STATUS_SUCCESS;
}

NTSTATUS MmMapViewOfSection(PSECTION_OBJECT section,
                            PLIST_ENTRY vad_head,
                            ULONG *base_address,
                            ULONG protect) {
    if (!section || !vad_head || !base_address) {
        return STATUS_INVALID_PARAMETER;
    }
    ULONG va = (*base_address) & ~(PAGE_SIZE - 1U);
    if (va == 0) {
        va = find_free_user_va(vad_head, section->PageCount);
        if (va == 0) return STATUS_NO_MEMORY;
    }
    ULONG pte_flags = protect_to_pte_flags(protect, TRUE);
    NTSTATUS st = MmMapPage(va, section->BasePhysPfn << PAGE_SHIFT, pte_flags);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    PMMVAD vad = (PMMVAD)ExAllocatePoolWithTag(sizeof(MMVAD), VAD_POOL_TAG);
    if (!vad) {
        MmUnmapPage(va);
        return STATUS_NO_MEMORY;
    }
    vad->StartingVpn   = va >> PAGE_SHIFT;
    vad->EndingVpn     = (va >> PAGE_SHIFT) + section->PageCount - 1U;
    vad->Protection    = protect;
    vad->Flags         = SEC_COMMIT;
    vad->SectionObject = section;
    InsertTailList(vad_head, &vad->ListEntry);
    *base_address = va;
    return STATUS_SUCCESS;
}

void MmDumpVadList(PLIST_ENTRY vad_head) {
    if (!vad_head || IsListEmpty(vad_head)) {
        HalDisplayString("  (No active user VADs)\n");
        return;
    }
    for (PLIST_ENTRY e = vad_head->Flink; e != vad_head; e = e->Flink) {
        PMMVAD v = CONTAINING_RECORD(e, MMVAD, ListEntry);
        HalDisplayString("  VAD [");
        HalPrintHex(v->StartingVpn << PAGE_SHIFT);
        HalDisplayString(" .. ");
        HalPrintHex(((v->EndingVpn + 1U) << PAGE_SHIFT) - 1U);
        HalDisplayString("] Prot=");
        HalPrintHex(v->Protection);
        HalDisplayString("\n");
    }
}

/* Phase 13D: Guarded Page Allocations (right-aligned against trailing non-present guard page) */
#define MM_GUARDED_VA_BASE   0xC4000000U
#define MM_MAX_GUARDED_SLOTS 16U

typedef struct _MM_GUARDED_SLOT {
    BOOLEAN InUse;
    ULONG   BaseVa;
    ULONG   DataPages;
    PVOID   ReturnedPtr;
} MM_GUARDED_SLOT;

static MM_GUARDED_SLOT g_GuardedSlots[MM_MAX_GUARDED_SLOTS];
static ULONG           g_NextGuardedVa = MM_GUARDED_VA_BASE;

PVOID MmAllocateGuarded(SIZE_T size) {
    if (size == 0 || size > (64U * 1024U)) return NULL;
    ULONG slot_idx = MM_MAX_GUARDED_SLOTS;
    for (ULONG i = 0; i < MM_MAX_GUARDED_SLOTS; ++i) {
        if (!g_GuardedSlots[i].InUse) { slot_idx = i; break; }
    }
    if (slot_idx == MM_MAX_GUARDED_SLOTS) return NULL;

    ULONG data_pages = (ULONG)((size + PAGE_SIZE - 1U) >> PAGE_SHIFT);
    ULONG base_va    = g_NextGuardedVa;
    ULONG guard_va   = base_va + (data_pages << PAGE_SHIFT);
    g_NextGuardedVa  = guard_va + PAGE_SIZE;

    for (ULONG p = 0; p < data_pages; ++p) {
        ULONG pfn = MmAllocatePhysicalPage();
        if (pfn == 0) {
            for (ULONG u = 0; u < p; ++u) MmUnmapPage(base_va + (u << PAGE_SHIFT));
            return NULL;
        }
        if (!NT_SUCCESS(MmMapPage(base_va + (p << PAGE_SHIFT),
                                  pfn << PAGE_SHIFT,
                                  PTE_PRESENT | PTE_WRITABLE))) {
            MmFreePhysicalPage(pfn);
            for (ULONG u = 0; u < p; ++u) MmUnmapPage(base_va + (u << PAGE_SHIFT));
            return NULL;
        }
    }

    /* Explicitly ensure trailing guard page is non-present */
    MmUnmapPage(guard_va);

    PVOID ret_ptr = (PVOID)(uintptr_t)(guard_va - (ULONG)size);
    g_GuardedSlots[slot_idx].InUse       = TRUE;
    g_GuardedSlots[slot_idx].BaseVa      = base_va;
    g_GuardedSlots[slot_idx].DataPages   = data_pages;
    g_GuardedSlots[slot_idx].ReturnedPtr = ret_ptr;
    return ret_ptr;
}

void MmFreeGuarded(PVOID ptr) {
    if (!ptr) return;
    for (ULONG i = 0; i < MM_MAX_GUARDED_SLOTS; ++i) {
        if (g_GuardedSlots[i].InUse && g_GuardedSlots[i].ReturnedPtr == ptr) {
            for (ULONG p = 0; p < g_GuardedSlots[i].DataPages; ++p) {
                ULONG va   = g_GuardedSlots[i].BaseVa + (p << PAGE_SHIFT);
                ULONG phys = MmQueryPhysicalAddress(va);
                MmUnmapPage(va);
                if (phys != 0) MmFreePhysicalPage(phys >> PAGE_SHIFT);
            }
            g_GuardedSlots[i].InUse = FALSE;
            return;
        }
    }
}
