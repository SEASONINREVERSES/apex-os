#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_mm.h"

#define VAD_POOL_TAG 0x20646156U /* 'Vad ' */
#define IA32_EFER_MSR 0xC0000080U
#define IA32_EFER_NXE 0x00000800ULL

extern uint64_t boot_pdpt[4];
extern uint64_t boot_pds[4][512];

static uint64_t (*g_BootPds)[512] = NULL;
static BOOLEAN   g_PaeEnabled     = FALSE;
static BOOLEAN   g_PaeNxEnabled   = FALSE;

static inline void invlpg(ULONG va) {
    __asm__ __volatile__ ("invlpg (%0)" : : "r"(va) : "memory");
}

static inline uint32_t read_cr4(void) {
    uint32_t val;
    __asm__ __volatile__ ("movl %%cr4, %0" : "=r"(val));
    return val;
}

static inline uint64_t read_msr(uint32_t msr) {
    uint32_t lo = 0, hi = 0;
    __asm__ __volatile__ ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

static BOOLEAN cpu_has_nx_bit(void) {
    uint32_t eax = 0x80000000U, ebx = 0, ecx = 0, edx = 0;
    __asm__ __volatile__ ("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    if (eax < 0x80000001U) {
        return FALSE;
    }
    eax = 0x80000001U;
    __asm__ __volatile__ ("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    return ((edx & (1U << 20)) != 0U) ? TRUE : FALSE;
}

static uint64_t protect_to_pte_flags64(ULONG protect, BOOLEAN user_space) {
    if (protect == PAGE_NOACCESS) {
        return 0ULL;
    }
    uint64_t flags = (uint64_t)PTE_PRESENT;
    if (user_space) {
        flags |= (uint64_t)PTE_USER;
    }
    if (protect == PAGE_READWRITE || protect == PAGE_WRITECOPY) {
        flags |= (uint64_t)PTE_WRITABLE;
    }
    if (g_PaeNxEnabled &&
        protect != PAGE_EXECUTE &&
        protect != PAGE_EXECUTE_READ &&
        protect != PAGE_EXECUTE_READWRITE) {
        flags |= PTE_PAE_NX;
    }
    return flags;
}

static NTSTATUS mm_map_page_pae(ULONG virt_addr, ULONG phys_addr, uint64_t pte_flags64) {
    if (!g_BootPds) {
        return STATUS_UNSUCCESSFUL;
    }

    ULONG pdpt_idx = (virt_addr >> 30) & 0x3U;
    ULONG pd_idx   = (virt_addr >> 21) & 0x1FFU;
    ULONG pt_idx   = (virt_addr >> 12) & 0x1FFU;

    uint64_t *pd = g_BootPds[pdpt_idx];
    uint64_t pde = pd[pd_idx];
    uint64_t *pt_virt = NULL;

    if ((pde & PTE_PRESENT) == 0ULL) {
        ULONG pt_pfn = MmAllocatePhysicalPage();
        if (pt_pfn == 0 || (pt_pfn << PAGE_SHIFT) >= MM_DIRECT_MAP_LIMIT) {
            return STATUS_NO_MEMORY;
        }
        ULONG pt_phys = pt_pfn << PAGE_SHIFT;
        pt_virt = (uint64_t *)MmPhysToVirt(pt_phys);
        for (ULONG i = 0; i < 512U; ++i) {
            pt_virt[i] = 0ULL;
        }
        uint64_t pde_flags = (uint64_t)(PTE_PRESENT | PTE_WRITABLE);
        if (virt_addr < KERNEL_VA_BASE || (pte_flags64 & PTE_USER)) {
            pde_flags |= (uint64_t)PTE_USER;
        }
        pd[pd_idx] = ((uint64_t)pt_phys & PAE_ADDR_MASK) | pde_flags;
    } else {
        if ((pte_flags64 & PTE_USER) && ((pde & PTE_USER) == 0ULL)) {
            pd[pd_idx] |= (uint64_t)PTE_USER;
        }
        pt_virt = (uint64_t *)MmPhysToVirt((ULONG)(pde & PAE_ADDR_MASK));
    }

    if ((pte_flags64 & PTE_PRESENT) == 0ULL) {
        pt_virt[pt_idx] = 0ULL;
    } else {
        uint64_t mask = 0xFFFULL | (g_PaeNxEnabled ? PTE_PAE_NX : 0ULL);
        pt_virt[pt_idx] = ((uint64_t)(phys_addr & ~0xFFFU)) | (pte_flags64 & mask) | (uint64_t)PTE_PRESENT;
    }
    invlpg(virt_addr);
    return STATUS_SUCCESS;
}

void MmInitializeVirtualMemory(void) {
    ULONG pds_phys = (ULONG)(uintptr_t)boot_pds;
    g_BootPds = (uint64_t (*)[512])MmPhysToVirt(pds_phys);

    g_PaeEnabled = ((read_cr4() & 0x00000020U) != 0U) ? TRUE : FALSE;
    if (g_PaeEnabled && cpu_has_nx_bit()) {
        uint64_t efer = read_msr(IA32_EFER_MSR);
        g_PaeNxEnabled = ((efer & IA32_EFER_NXE) != 0ULL) ? TRUE : FALSE;
    } else {
        g_PaeNxEnabled = FALSE;
    }

    /* Tear down temporary 4 MiB boot identity mapping (0x00000000..0x003FFFFF) */
    g_BootPds[0][0] = 0ULL;
    g_BootPds[0][1] = 0ULL;
    ULONG pdpt_phys = (ULONG)(uintptr_t)boot_pdpt;
    __asm__ __volatile__ ("movl %0, %%cr3" : : "r"(pdpt_phys) : "memory");
}

BOOLEAN MmIsPaeEnabled(void) {
    return g_PaeEnabled;
}

BOOLEAN MmIsPaeNxEnabled(void) {
    return g_PaeNxEnabled;
}

NTSTATUS MmMapPage(ULONG virt_addr, ULONG phys_addr, ULONG pte_flags) {
    return mm_map_page_pae(virt_addr, phys_addr, (uint64_t)(pte_flags & 0xFFFU));
}

void MmUnmapPage(ULONG virt_addr) {
    if (!g_BootPds) {
        return;
    }
    ULONG pdpt_idx = (virt_addr >> 30) & 0x3U;
    ULONG pd_idx   = (virt_addr >> 21) & 0x1FFU;
    ULONG pt_idx   = (virt_addr >> 12) & 0x1FFU;
    uint64_t pde   = g_BootPds[pdpt_idx][pd_idx];
    if ((pde & PTE_PRESENT) == 0ULL) {
        return;
    }
    uint64_t *pt_virt = (uint64_t *)MmPhysToVirt((ULONG)(pde & PAE_ADDR_MASK));
    pt_virt[pt_idx] = 0ULL;
    invlpg(virt_addr);
}

ULONG MmQueryPhysicalAddress(ULONG virt_addr) {
    if (!g_BootPds) {
        return 0;
    }
    ULONG pdpt_idx = (virt_addr >> 30) & 0x3U;
    ULONG pd_idx   = (virt_addr >> 21) & 0x1FFU;
    ULONG pt_idx   = (virt_addr >> 12) & 0x1FFU;
    uint64_t pde   = g_BootPds[pdpt_idx][pd_idx];
    if ((pde & PTE_PRESENT) == 0ULL) {
        return 0;
    }
    uint64_t *pt_virt = (uint64_t *)MmPhysToVirt((ULONG)(pde & PAE_ADDR_MASK));
    uint64_t pte = pt_virt[pt_idx];
    if ((pte & PTE_PRESENT) == 0ULL) {
        return 0;
    }
    return (ULONG)(pte & PAE_ADDR_MASK) | (virt_addr & 0xFFFU);
}

uint64_t MmQueryPteFlags64(ULONG virt_addr) {
    if (!g_BootPds) {
        return 0ULL;
    }
    ULONG pdpt_idx = (virt_addr >> 30) & 0x3U;
    ULONG pd_idx   = (virt_addr >> 21) & 0x1FFU;
    ULONG pt_idx   = (virt_addr >> 12) & 0x1FFU;
    uint64_t pde   = g_BootPds[pdpt_idx][pd_idx];
    if ((pde & PTE_PRESENT) == 0ULL) {
        return 0ULL;
    }
    uint64_t *pt_virt = (uint64_t *)MmPhysToVirt((ULONG)(pde & PAE_ADDR_MASK));
    uint64_t pte = pt_virt[pt_idx];
    if ((pte & PTE_PRESENT) == 0ULL) {
        return 0ULL;
    }
    return pte & (0xFFFULL | PTE_PAE_NX);
}

ULONG MmQueryPteFlags(ULONG virt_addr) {
    return (ULONG)(MmQueryPteFlags64(virt_addr) & 0xFFFULL);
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
    /* Strict W^X: reject RWX allocations under PAE + NX policy */
    if (protect == PAGE_EXECUTE_READWRITE) {
        return STATUS_INVALID_PARAMETER;
    }
    UNUSED(allocation_type);

    ULONG num_pages = (*region_size + PAGE_SIZE - 1U) >> PAGE_SHIFT;
    if (num_pages == 0 || num_pages > (MM_USER_PROBE_ADDRESS >> PAGE_SHIFT)) {
        return STATUS_INVALID_PARAMETER;
    }
    ULONG va = (*base_address) & ~(PAGE_SIZE - 1U);

    if (va == 0) {
        va = find_free_user_va(vad_head, num_pages);
        if (va == 0) {
            return STATUS_NO_MEMORY;
        }
    } else {
        if (va < 0x10000U || va >= MM_USER_PROBE_ADDRESS ||
            (num_pages << PAGE_SHIFT) > (MM_USER_PROBE_ADDRESS - va)) {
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

    uint64_t pte_flags64 = protect_to_pte_flags64(protect, TRUE);
    for (ULONG i = 0; i < num_pages; ++i) {
        ULONG pfn = MmAllocatePhysicalPage();
        if (pfn == 0 || (pfn << PAGE_SHIFT) >= MM_DIRECT_MAP_LIMIT) {
            for (ULONG u = 0; u < i; ++u) {
                ULONG uva = va + (u << PAGE_SHIFT);
                ULONG uphys = MmQueryPhysicalAddress(uva);
                MmUnmapPage(uva);
                if (uphys != 0) MmFreePhysicalPage(uphys >> PAGE_SHIFT);
            }
            ExFreePoolWithTag(vad, VAD_POOL_TAG);
            return STATUS_NO_MEMORY;
        }
        ULONG phys = pfn << PAGE_SHIFT;
        uint8_t *kptr = (uint8_t *)MmPhysToVirt(phys);
        for (ULONG b = 0; b < PAGE_SIZE; ++b) {
            kptr[b] = 0;
        }
        NTSTATUS st = mm_map_page_pae(va + (i << PAGE_SHIFT), phys, pte_flags64);
        if (!NT_SUCCESS(st)) {
            MmFreePhysicalPage(pfn);
            for (ULONG u = 0; u < i; ++u) {
                ULONG uva = va + (u << PAGE_SHIFT);
                ULONG uphys = MmQueryPhysicalAddress(uva);
                MmUnmapPage(uva);
                if (uphys != 0) MmFreePhysicalPage(uphys >> PAGE_SHIFT);
            }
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
    if (!g_BootPds || region_size == 0 ||
        base_address < 0x10000U || base_address >= MM_USER_PROBE_ADDRESS ||
        region_size > (SIZE_T)(MM_USER_PROBE_ADDRESS - base_address)) {
        return STATUS_INVALID_PARAMETER;
    }
    /* Strict W^X: reject RWX protection requests under PAE + NX policy */
    if (new_protect == PAGE_EXECUTE_READWRITE) {
        return STATUS_INVALID_PARAMETER;
    }
    ULONG start = base_address & ~(PAGE_SIZE - 1U);
    ULONG end   = (base_address + (ULONG)region_size + PAGE_SIZE - 1U) & ~(PAGE_SIZE - 1U);
    if (end <= start || end > MM_USER_PROBE_ADDRESS) {
        return STATUS_INVALID_PARAMETER;
    }

    /* Preflight entire range before modifying any PTE */
    for (ULONG cur = start; cur < end; cur += PAGE_SIZE) {
        if ((MmQueryPteFlags64(cur) & PTE_PRESENT) == 0ULL) {
            return STATUS_INVALID_PARAMETER;
        }
    }

    uint64_t pte_flags64 = protect_to_pte_flags64(new_protect, TRUE);
    uint64_t flag_mask   = 0xFFFULL | (g_PaeNxEnabled ? PTE_PAE_NX : 0ULL);
    for (ULONG cur = start; cur < end; cur += PAGE_SIZE) {
        ULONG pdpt_idx = (cur >> 30) & 0x3U;
        ULONG pd_idx   = (cur >> 21) & 0x1FFU;
        ULONG pt_idx   = (cur >> 12) & 0x1FFU;
        uint64_t *pt_virt = (uint64_t *)MmPhysToVirt((ULONG)(g_BootPds[pdpt_idx][pd_idx] & PAE_ADDR_MASK));
        uint64_t phys = pt_virt[pt_idx] & PAE_ADDR_MASK;
        if ((pte_flags64 & PTE_PRESENT) == 0ULL) {
            pt_virt[pt_idx] = 0ULL;
        } else {
            pt_virt[pt_idx] = phys | (pte_flags64 & flag_mask) | (uint64_t)PTE_PRESENT;
        }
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
    if (!out_section || max_size == 0 || protect == PAGE_EXECUTE_READWRITE) {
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
    if (!section || !vad_head || !base_address || protect == PAGE_EXECUTE_READWRITE) {
        return STATUS_INVALID_PARAMETER;
    }
    ULONG va = (*base_address) & ~(PAGE_SIZE - 1U);
    if (va == 0) {
        va = find_free_user_va(vad_head, section->PageCount);
        if (va == 0) return STATUS_NO_MEMORY;
    }
    uint64_t pte_flags64 = protect_to_pte_flags64(protect, TRUE);
    NTSTATUS st = mm_map_page_pae(va, section->BasePhysPfn << PAGE_SHIFT, pte_flags64);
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

    uint64_t kflags = (uint64_t)(PTE_PRESENT | PTE_WRITABLE) | (g_PaeNxEnabled ? PTE_PAE_NX : 0ULL);
    for (ULONG p = 0; p < data_pages; ++p) {
        ULONG pfn = MmAllocatePhysicalPage();
        if (pfn == 0) {
            for (ULONG u = 0; u < p; ++u) MmUnmapPage(base_va + (u << PAGE_SHIFT));
            return NULL;
        }
        if (!NT_SUCCESS(mm_map_page_pae(base_va + (p << PAGE_SHIFT),
                                        pfn << PAGE_SHIFT,
                                        kflags))) {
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
