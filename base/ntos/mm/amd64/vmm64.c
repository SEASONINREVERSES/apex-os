#include "arch/amd64/apex_arch64.h"
#include "apex_ldr.h"
#include "apex_io.h"
#include "apex_ke.h"
#include "apex_mm65.h"

extern uint64_t boot64_pml4[512];

static uint64_t  g_NextFreePhys    = 0x01000000ULL;
static uint64_t  g_MaxPhysRam      = 0x10000000ULL;
static uint64_t  g_PagesAllocated  = 0;
static uint64_t  g_PagesFreed      = 0;
static uint64_t  g_FreePhysHead    = 0; /* M65 4-State PFN: Free list (unzeroed) */
static uint64_t  g_FreePhysCount   = 0;
static uint64_t  g_ZeroedPhysHead  = 0; /* M65 4-State PFN: Zeroed list */
static uint64_t  g_ZeroedPhysCount = 0;
static uint64_t  g_StandbyPhysHead = 0; /* M65 4-State PFN: Standby list */
static uint64_t  g_StandbyPhysCount = 0;
static uint64_t  g_StandbyReclaimed = 0;
static uint8_t         g_PhysUsedBitmap[32768]; /* 1 bit per 4 KiB frame up to 1 GiB */
static MM64_FAIL_STAGE g_InjectStage     = MM64_FAIL_NONE;
static uint32_t        g_InjectCountdown = 0;

void Mm64InjectFault(MM64_FAIL_STAGE stage, uint32_t countdown) {
    g_InjectStage     = stage;
    g_InjectCountdown = countdown;
}

static inline BOOLEAN mm64_should_fail(MM64_FAIL_STAGE stage) {
    if (g_InjectStage != stage) return FALSE;
    if (g_InjectCountdown == 0U) {
        g_InjectStage = MM64_FAIL_NONE;
        return TRUE;
    }
    g_InjectCountdown--;
    return FALSE;
}

static inline BOOLEAN phys_bmp_test(uint64_t phys) {
    uint64_t pfn = phys >> PAGE_SHIFT;
    if (pfn >= (sizeof(g_PhysUsedBitmap) * 8ULL)) return FALSE;
    return ((g_PhysUsedBitmap[pfn >> 3] & (uint8_t)(1U << (pfn & 7U))) != 0) ? TRUE : FALSE;
}
static inline void phys_bmp_set(uint64_t phys) {
    uint64_t pfn = phys >> PAGE_SHIFT;
    if (pfn < (sizeof(g_PhysUsedBitmap) * 8ULL)) {
        g_PhysUsedBitmap[pfn >> 3] |= (uint8_t)(1U << (pfn & 7U));
    }
}
static inline void phys_bmp_clear(uint64_t phys) {
    uint64_t pfn = phys >> PAGE_SHIFT;
    if (pfn < (sizeof(g_PhysUsedBitmap) * 8ULL)) {
        g_PhysUsedBitmap[pfn >> 3] &= (uint8_t)~(1U << (pfn & 7U));
    }
}

static inline void *phys_to_virt(uint64_t phys) {
    return (void *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + phys);
}

static inline void invlpg64(uint64_t va) {
    __asm__ __volatile__ ("invlpg (%0)" : : "r"(va) : "memory");
}

static inline uint64_t read_cr3_64(void) {
    uint64_t cr3 = 0;
    __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cr3));
    return cr3 & ~0xFFFULL;
}

/* Milestone 14: Uniprocessor Interrupt-Save IRQL Locks (Order: g_LdrLock64 -> g_VmmLock64 -> g_PfnLock64) */
static KSPIN_LOCK64 g_PfnLock64 = { 0U, 0U };
static KSPIN_LOCK64 g_VmmLock64 = { 0U, 0U };
static KSPIN_LOCK64 g_LdrLock64 = { 0U, 0U };

uint64_t Mm64GetTotalRamPages(void) {
    if (g_MaxPhysRam <= 0x01000000ULL) return 0ULL;
    return (g_MaxPhysRam - 0x01000000ULL) >> PAGE_SHIFT;
}

void Mm64Initialize(uint64_t total_ram_bytes) {
    if (total_ram_bytes >= 0x01000000ULL) {
        g_MaxPhysRam = total_ram_bytes;
    }
    if (g_MaxPhysRam > 0x40000000ULL) {
        g_MaxPhysRam = 0x40000000ULL;
    }
    g_NextFreePhys     = 0x01000000ULL;
    g_PagesAllocated   = 0;
    g_PagesFreed       = 0;
    g_FreePhysHead     = 0;
    g_FreePhysCount    = 0;
    g_ZeroedPhysHead   = 0;
    g_ZeroedPhysCount  = 0;
    g_StandbyPhysHead  = 0;
    g_StandbyPhysCount = 0;
    g_StandbyReclaimed = 0;
    for (SIZE_T i = 0; i < sizeof(g_PhysUsedBitmap); ++i) g_PhysUsedBitmap[i] = 0;

    /* Pre-seed 64 pages into the Zeroed PFN list for instant demand-zero fault-in */
    for (uint32_t i = 0U; i < 64U && g_NextFreePhys + PAGE_SIZE <= g_MaxPhysRam; ++i) {
        uint64_t phys = g_NextFreePhys;
        g_NextFreePhys += PAGE_SIZE;
        uint8_t *p = (uint8_t *)phys_to_virt(phys);
        for (SIZE_T b = 0; b < PAGE_SIZE; ++b) p[b] = 0U;
        *(uint64_t *)p = g_ZeroedPhysHead;
        g_ZeroedPhysHead = phys;
        g_ZeroedPhysCount++;
    }
    Mm65Initialize(Mm64GetTotalRamPages());
}

static uint64_t mm64_alloc_phys_internal(BOOLEAN prefer_zeroed) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PfnLock64, DISPATCH_LEVEL, &ls);
    if (mm64_should_fail(MM64_FAIL_ALLOC)) {
        Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
        return 0;
    }
    uint64_t phys = 0;
    BOOLEAN already_zero = FALSE;

    if (prefer_zeroed && g_ZeroedPhysHead != 0ULL) {
        phys = g_ZeroedPhysHead;
        uint64_t *slot = (uint64_t *)phys_to_virt(phys);
        g_ZeroedPhysHead = *slot;
        *slot = 0ULL;
        if (g_ZeroedPhysCount > 0ULL) g_ZeroedPhysCount--;
        already_zero = TRUE;
        g_PagesAllocated++;
    } else if (g_FreePhysHead != 0ULL) {
        phys = g_FreePhysHead;
        uint64_t *slot = (uint64_t *)phys_to_virt(phys);
        g_FreePhysHead = *slot;
        if (g_FreePhysCount > 0ULL) g_FreePhysCount--;
        g_PagesAllocated++;
    } else if (!prefer_zeroed && g_ZeroedPhysHead != 0ULL) {
        phys = g_ZeroedPhysHead;
        uint64_t *slot = (uint64_t *)phys_to_virt(phys);
        g_ZeroedPhysHead = *slot;
        *slot = 0ULL;
        if (g_ZeroedPhysCount > 0ULL) g_ZeroedPhysCount--;
        already_zero = TRUE;
        g_PagesAllocated++;
    } else if (g_NextFreePhys + PAGE_SIZE <= g_MaxPhysRam) {
        phys = g_NextFreePhys;
        g_NextFreePhys += PAGE_SIZE;
        g_PagesAllocated++;
    } else if (g_StandbyPhysHead != 0ULL) {
        /* Reclaim from Standby list under memory pressure */
        phys = g_StandbyPhysHead;
        uint64_t *slot = (uint64_t *)phys_to_virt(phys);
        g_StandbyPhysHead = *slot;
        if (g_StandbyPhysCount > 0ULL) g_StandbyPhysCount--;
        g_StandbyReclaimed++;
        g_PagesAllocated++;
    } else {
        Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
        return 0;
    }

    phys_bmp_set(phys);
    if (!already_zero) {
        uint8_t *p = (uint8_t *)phys_to_virt(phys);
        for (SIZE_T i = 0; i < PAGE_SIZE; ++i) p[i] = 0;
    }
    Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
    return phys;
}

uint64_t Mm64AllocPhysPage(void) {
    return mm64_alloc_phys_internal(FALSE);
}

uint64_t Mm64AllocZeroedPhysPage(void) {
    return mm64_alloc_phys_internal(TRUE);
}

void Mm64FreePhysPage(uint64_t phys) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PfnLock64, DISPATCH_LEVEL, &ls);
    phys &= ~0xFFFULL;
    if (phys < 0x01000000ULL || phys >= g_MaxPhysRam || !phys_bmp_test(phys)) {
        Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
        return; /* Reject unallocated or double-freed frame */
    }
    phys_bmp_clear(phys);
    uint64_t *slot = (uint64_t *)phys_to_virt(phys);
    *slot = g_FreePhysHead;
    g_FreePhysHead = phys;
    g_FreePhysCount++;
    g_PagesFreed++;
    Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
}

void Mm64FreePhysPageToStandby(uint64_t phys) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PfnLock64, DISPATCH_LEVEL, &ls);
    phys &= ~0xFFFULL;
    if (phys < 0x01000000ULL || phys >= g_MaxPhysRam || !phys_bmp_test(phys)) {
        Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
        return;
    }
    phys_bmp_clear(phys);
    uint64_t *slot = (uint64_t *)phys_to_virt(phys);
    *slot = g_StandbyPhysHead;
    g_StandbyPhysHead = phys;
    g_StandbyPhysCount++;
    g_PagesFreed++;
    Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
}

uint32_t Mm64ScrubFreePages(uint32_t max_pages) {
    uint32_t scrubbed = 0U;
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PfnLock64, DISPATCH_LEVEL, &ls);
    while (scrubbed < max_pages && g_FreePhysHead != 0ULL) {
        uint64_t phys = g_FreePhysHead;
        uint64_t *slot = (uint64_t *)phys_to_virt(phys);
        g_FreePhysHead = *slot;
        if (g_FreePhysCount > 0ULL) g_FreePhysCount--;
        uint8_t *p = (uint8_t *)phys_to_virt(phys);
        for (SIZE_T i = 0; i < PAGE_SIZE; ++i) p[i] = 0U;
        *(uint64_t *)p = g_ZeroedPhysHead;
        g_ZeroedPhysHead = phys;
        g_ZeroedPhysCount++;
        scrubbed++;
    }
    Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
    return scrubbed;
}

uint64_t Mm64GetActivePages(void) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PfnLock64, DISPATCH_LEVEL, &ls);
    uint64_t active = (g_PagesAllocated >= g_PagesFreed) ? (g_PagesAllocated - g_PagesFreed) : 0ULL;
    Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
    return active;
}

void Mm64GetPfnStats(APEX_MM_PFN_STATS *out_stats) {
    if (!out_stats) return;
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PfnLock64, DISPATCH_LEVEL, &ls);
    uint64_t total  = Mm64GetTotalRamPages();
    uint64_t active = (g_PagesAllocated >= g_PagesFreed) ? (g_PagesAllocated - g_PagesFreed) : 0ULL;
    uint64_t bump_rem = (g_MaxPhysRam > g_NextFreePhys) ? ((g_MaxPhysRam - g_NextFreePhys) >> PAGE_SHIFT) : 0ULL;
    out_stats->TotalPages       = total;
    out_stats->FreePages        = g_FreePhysCount + bump_rem;
    out_stats->ZeroedPages      = g_ZeroedPhysCount;
    out_stats->ActivePages      = active;
    out_stats->StandbyPages     = g_StandbyPhysCount;
    out_stats->AllocatedTotal   = g_PagesAllocated;
    out_stats->FreedTotal       = g_PagesFreed;
    out_stats->StandbyReclaimed = g_StandbyReclaimed;
    Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
}

BOOLEAN Mm64QueryPageInSpace(uint64_t cr3_phys, uint64_t va, uint64_t *out_phys, uint64_t *out_flags) {
    uint64_t root = cr3_phys & ~0xFFFULL;
    if (root == 0ULL) return FALSE;
    uint64_t *pml4 = (uint64_t *)phys_to_virt(root);
    uint64_t pml4e = pml4[(va >> 39) & 0x1FFULL];
    if (!(pml4e & PAGE64_PRESENT)) return FALSE;
    uint64_t *pdpt = (uint64_t *)phys_to_virt(pml4e & 0x000FFFFFFFFFF000ULL);
    uint64_t pdpte = pdpt[(va >> 30) & 0x1FFULL];
    if (!(pdpte & PAGE64_PRESENT) || (pdpte & 0x80ULL)) return FALSE;
    uint64_t *pd = (uint64_t *)phys_to_virt(pdpte & 0x000FFFFFFFFFF000ULL);
    uint64_t pde = pd[(va >> 21) & 0x1FFULL];
    if (!(pde & PAGE64_PRESENT) || (pde & 0x80ULL)) return FALSE;
    uint64_t *pt = (uint64_t *)phys_to_virt(pde & 0x000FFFFFFFFFF000ULL);
    uint64_t pte = pt[(va >> 12) & 0x1FFULL];
    if (!(pte & PAGE64_PRESENT)) return FALSE;
    if (out_phys)  *out_phys  = pte & 0x000FFFFFFFFFF000ULL;
    if (out_flags) *out_flags = pte & (0xFFFULL | PAGE64_NX);
    return TRUE;
}

uint64_t Mm64UnmapPageInSpaceKeepPhys(uint64_t cr3_phys, uint64_t va) {
    uint64_t root = cr3_phys & ~0xFFFULL;
    if (root == 0ULL) return 0ULL;
    uint64_t *pml4 = (uint64_t *)phys_to_virt(root);
    uint64_t pml4e = pml4[(va >> 39) & 0x1FFULL];
    if (!(pml4e & PAGE64_PRESENT)) return 0ULL;
    uint64_t *pdpt = (uint64_t *)phys_to_virt(pml4e & 0x000FFFFFFFFFF000ULL);
    uint64_t pdpte = pdpt[(va >> 30) & 0x1FFULL];
    if (!(pdpte & PAGE64_PRESENT) || (pdpte & 0x80ULL)) return 0ULL;
    uint64_t *pd = (uint64_t *)phys_to_virt(pdpte & 0x000FFFFFFFFFF000ULL);
    uint64_t pde = pd[(va >> 21) & 0x1FFULL];
    if (!(pde & PAGE64_PRESENT) || (pde & 0x80ULL)) return 0ULL;
    uint64_t *pt = (uint64_t *)phys_to_virt(pde & 0x000FFFFFFFFFF000ULL);
    uint64_t idx = (va >> 12) & 0x1FFULL;
    uint64_t pte = pt[idx];
    if (!(pte & PAGE64_PRESENT)) return 0ULL;
    uint64_t phys = pte & 0x000FFFFFFFFFF000ULL;
    pt[idx] = 0ULL;
    if (root == read_cr3_64()) invlpg64(va);
    return phys;
}

static uint64_t *ensure_table(uint64_t *parent, uint64_t idx, uint64_t flags) {
    if ((parent[idx] & 1ULL) != 0 && (parent[idx] & 0x80ULL) != 0) {
        return NULL; /* Refuse to overwrite an existing large-page mapping */
    }
    if ((parent[idx] & 1ULL) == 0) {
        uint64_t child_phys = Mm64AllocPhysPage();
        if (child_phys == 0) return NULL;
        parent[idx] = child_phys | (flags & 0x07ULL) | 0x03ULL;
    } else if ((flags & 0x04ULL) && ((parent[idx] & 0x04ULL) == 0)) {
        parent[idx] |= 0x04ULL;
    }
    return (uint64_t *)phys_to_virt(parent[idx] & 0x000FFFFFFFFFF000ULL);
}

static BOOLEAN pt_is_empty(const uint64_t *tbl) {
    for (uint64_t i = 0; i < 512ULL; ++i) {
        if ((tbl[i] & 1ULL) != 0) return FALSE;
    }
    return TRUE;
}

/* Reclaim empty lower-half (user-owned) PT/PD/PDPT frames safely without touching shared upper half */
static void prune_empty_user_tables(uint64_t cr3_phys, uint64_t va) {
    uint64_t root_phys = cr3_phys & ~0xFFFULL;
    if (root_phys == 0 || root_phys == (uint64_t)(uintptr_t)boot64_pml4) return;
    uint64_t pml4_i = (va >> 39) & 0x1FFULL;
    if (pml4_i >= 256ULL) return; /* Never prune shared kernel upper half */

    uint64_t pdpt_i = (va >> 30) & 0x1FFULL;
    uint64_t pd_i   = (va >> 21) & 0x1FFULL;
    uint64_t *pml4  = (uint64_t *)phys_to_virt(root_phys);
    if ((pml4[pml4_i] & 1ULL) == 0) return;

    uint64_t pdpt_phys = pml4[pml4_i] & 0x000FFFFFFFFFF000ULL;
    uint64_t *pdpt     = (uint64_t *)phys_to_virt(pdpt_phys);
    if ((pdpt[pdpt_i] & 1ULL) != 0 && (pdpt[pdpt_i] & 0x80ULL) == 0) {
        uint64_t pd_phys = pdpt[pdpt_i] & 0x000FFFFFFFFFF000ULL;
        uint64_t *pd     = (uint64_t *)phys_to_virt(pd_phys);
        if ((pd[pd_i] & 1ULL) != 0 && (pd[pd_i] & 0x80ULL) == 0) {
            uint64_t pt_phys = pd[pd_i] & 0x000FFFFFFFFFF000ULL;
            uint64_t *pt     = (uint64_t *)phys_to_virt(pt_phys);
            if (pt_is_empty(pt)) {
                pd[pd_i] = 0ULL;
                Mm64FreePhysPage(pt_phys);
            }
        }
        if (pt_is_empty(pd)) {
            pdpt[pdpt_i] = 0ULL;
            Mm64FreePhysPage(pd_phys);
        }
    }
    if (pt_is_empty(pdpt)) {
        pml4[pml4_i] = 0ULL;
        Mm64FreePhysPage(pdpt_phys);
    }
}

NTSTATUS Mm64MapPageInSpace(uint64_t cr3_phys, uint64_t va, uint64_t phys, uint64_t flags) {
    if ((flags & PAGE64_USER) != 0 && (flags & PAGE64_RW) != 0 && (flags & PAGE64_NX) == 0) {
        return STATUS_INVALID_PARAMETER; /* Enforce W^X at page-mapping layer */
    }
    if (mm64_should_fail(MM64_FAIL_MAP)) {
        return STATUS_NO_MEMORY;
    }
    uint64_t root_phys = cr3_phys & ~0xFFFULL;
    if (root_phys == 0) root_phys = (uint64_t)(uintptr_t)boot64_pml4;
    uint64_t *pml4 = (uint64_t *)phys_to_virt(root_phys);
    uint64_t pml4_i = (va >> 39) & 0x1FFULL;
    uint64_t pdpt_i = (va >> 30) & 0x1FFULL;
    uint64_t pd_i   = (va >> 21) & 0x1FFULL;
    uint64_t pt_i   = (va >> 12) & 0x1FFULL;

    uint64_t *pdpt = ensure_table(pml4, pml4_i, flags);
    if (!pdpt) return STATUS_NO_MEMORY;
    uint64_t *pd   = ensure_table(pdpt, pdpt_i, flags);
    if (!pd) { prune_empty_user_tables(root_phys, va); return STATUS_NO_MEMORY; }
    uint64_t *pt   = ensure_table(pd,   pd_i,   flags);
    if (!pt) { prune_empty_user_tables(root_phys, va); return STATUS_NO_MEMORY; }

    /* Reject overwriting an already-present mapping to prevent silent collisions */
    if ((pt[pt_i] & 1ULL) != 0) {
        return STATUS_INVALID_PARAMETER;
    }

    uint64_t pte_flags = (flags & (0xFFFULL | PAGE64_NX)) | PAGE64_PRESENT;
    pt[pt_i] = (phys & 0x000FFFFFFFFFF000ULL) | pte_flags;

    if (pml4_i >= 256ULL) {
        uint64_t *boot_pml4 = (uint64_t *)phys_to_virt((uint64_t)(uintptr_t)boot64_pml4);
        if (boot_pml4 != pml4 && (boot_pml4[pml4_i] & 1ULL) == 0) {
            boot_pml4[pml4_i] = pml4[pml4_i];
        }
    }

    invlpg64(va);
    return STATUS_SUCCESS;
}

static void unmap_and_free_page_in_space(uint64_t cr3_phys, uint64_t va) {
    uint64_t root_phys = cr3_phys & ~0xFFFULL;
    if (root_phys == 0) return;
    uint64_t *pml4 = (uint64_t *)phys_to_virt(root_phys);
    uint64_t pml4_i = (va >> 39) & 0x1FFULL;
    uint64_t pdpt_i = (va >> 30) & 0x1FFULL;
    uint64_t pd_i   = (va >> 21) & 0x1FFULL;
    uint64_t pt_i   = (va >> 12) & 0x1FFULL;
    if ((pml4[pml4_i] & 1ULL) == 0) return;
    uint64_t *pdpt = (uint64_t *)phys_to_virt(pml4[pml4_i] & 0x000FFFFFFFFFF000ULL);
    if ((pdpt[pdpt_i] & 1ULL) == 0 || (pdpt[pdpt_i] & 0x80ULL) != 0) return;
    uint64_t *pd = (uint64_t *)phys_to_virt(pdpt[pdpt_i] & 0x000FFFFFFFFFF000ULL);
    if ((pd[pd_i] & 1ULL) == 0 || (pd[pd_i] & 0x80ULL) != 0) return;
    uint64_t *pt = (uint64_t *)phys_to_virt(pd[pd_i] & 0x000FFFFFFFFFF000ULL);
    if ((pt[pt_i] & 1ULL) != 0) {
        uint64_t phys = pt[pt_i] & 0x000FFFFFFFFFF000ULL;
        pt[pt_i] = 0ULL;
        invlpg64(va);
        Mm64FreePhysPage(phys);
    }
    prune_empty_user_tables(root_phys, va);
}

void Mm64FreeUserRegion(uint64_t va, SIZE_T size) {
    if (size == 0 || va < 0x10000ULL || va >= MM_USER_PROBE_ADDRESS64 ||
        (uint64_t)size > MM_USER_PROBE_ADDRESS64 - va) {
        return;
    }
    uint64_t start = va & ~(PAGE_SIZE - 1ULL);
    uint64_t end   = (va + (uint64_t)size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    if (end <= start || end > MM_USER_PROBE_ADDRESS64) return;
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_VmmLock64, DISPATCH_LEVEL, &ls);
    uint64_t active_cr3 = read_cr3_64();
    for (uint64_t cur = start; cur < end; cur += PAGE_SIZE) {
        unmap_and_free_page_in_space(active_cr3, cur);
    }
    Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
}

NTSTATUS Mm64MapPage(uint64_t va, uint64_t phys, uint64_t flags) {
    return Mm64MapPageInSpace(read_cr3_64(), va, phys, flags);
}

static NTSTATUS mm64_alloc_user_region_locked(uint64_t va, SIZE_T size, uint64_t flags) {
    if (size == 0 || va < 0x10000ULL || va >= MM_USER_PROBE_ADDRESS64) {
        return STATUS_INVALID_PARAMETER;
    }
    if ((uint64_t)size > MM_USER_PROBE_ADDRESS64 - va) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t start = va & ~(PAGE_SIZE - 1ULL);
    uint64_t end   = (va + (uint64_t)size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    if (end <= start || end > MM_USER_PROBE_ADDRESS64) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t pages = (end - start) >> PAGE_SHIFT;
    uint64_t active_cr3 = read_cr3_64();
    /* System-wide W^X: reject any request for writable AND executable user pages */
    if ((flags & PAGE64_RW) != 0 && (flags & PAGE64_NX) == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t leaf_flags = (flags & (PAGE64_NX | PAGE64_RW)) | PAGE64_USER | PAGE64_PRESENT;
    if ((flags & (PAGE64_RW | PAGE64_NX)) == 0) {
        leaf_flags |= PAGE64_NX; /* Default non-executable unless explicitly RX */
    }

    for (uint64_t i = 0; i < pages; ++i) {
        uint64_t phys = Mm64AllocPhysPage();
        if (phys == 0) {
            for (uint64_t j = 0; j < i; ++j) {
                unmap_and_free_page_in_space(active_cr3, start + (j << PAGE_SHIFT));
            }
            return STATUS_NO_MEMORY;
        }
        NTSTATUS st = Mm64MapPageInSpace(active_cr3, start + (i << PAGE_SHIFT), phys, leaf_flags);
        if (!NT_SUCCESS(st)) {
            Mm64FreePhysPage(phys);
            for (uint64_t j = 0; j < i; ++j) {
                unmap_and_free_page_in_space(active_cr3, start + (j << PAGE_SHIFT));
            }
            return st;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS Mm64AllocUserRegion(uint64_t va, SIZE_T size, uint64_t flags) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_VmmLock64, DISPATCH_LEVEL, &ls);
    NTSTATUS st = mm64_alloc_user_region_locked(va, size, flags);
    Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
    return st;
}

static uint64_t mm64_query_pte_flags_locked(uint64_t va) {
    uint64_t *pml4 = (uint64_t *)phys_to_virt(read_cr3_64());
    uint64_t pml4_i = (va >> 39) & 0x1FFULL;
    uint64_t pdpt_i = (va >> 30) & 0x1FFULL;
    uint64_t pd_i   = (va >> 21) & 0x1FFULL;
    uint64_t pt_i   = (va >> 12) & 0x1FFULL;
    if ((pml4[pml4_i] & 1ULL) == 0) return 0ULL;
    uint64_t *pdpt = (uint64_t *)phys_to_virt(pml4[pml4_i] & 0x000FFFFFFFFFF000ULL);
    if ((pdpt[pdpt_i] & 1ULL) == 0 || (pdpt[pdpt_i] & 0x80ULL) != 0) return 0ULL;
    uint64_t *pd = (uint64_t *)phys_to_virt(pdpt[pdpt_i] & 0x000FFFFFFFFFF000ULL);
    if ((pd[pd_i] & 1ULL) == 0 || (pd[pd_i] & 0x80ULL) != 0) return 0ULL;
    uint64_t *pt = (uint64_t *)phys_to_virt(pd[pd_i] & 0x000FFFFFFFFFF000ULL);
    if ((pt[pt_i] & 1ULL) == 0) return 0ULL;
    return pt[pt_i] & (0xFFFULL | PAGE64_NX);
}

uint64_t Mm64QueryPteFlags(uint64_t va) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_VmmLock64, DISPATCH_LEVEL, &ls);
    uint64_t fl = mm64_query_pte_flags_locked(va);
    Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
    return fl;
}

/* M47-2: Wide user DLL rebase arena (0x160000000..0x200000000 = 2.5 GiB, 64 KiB granularity) */
static NTSTATUS mm64_alloc_rebase_region(SIZE_T size, uint64_t flags, uint64_t *out_base) {
    if (!out_base || size == 0 || size > (64ULL * 1024ULL * 1024ULL)) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t aligned_sz = ((uint64_t)size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    const uint64_t va_min = 0x0000000160000000ULL;
    const uint64_t va_max = 0x0000000200000000ULL;

    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_VmmLock64, DISPATCH_LEVEL, &ls);
    NTSTATUS res = STATUS_NO_MEMORY;
    for (uint64_t cand = va_min; cand + aligned_sz <= va_max; ) {
        BOOLEAN free_ok = TRUE;
        uint64_t busy_off = 0ULL;
        for (uint64_t off = 0ULL; off < aligned_sz; off += PAGE_SIZE) {
            if (mm64_query_pte_flags_locked(cand + off) != 0ULL) {
                free_ok = FALSE;
                busy_off = off;
                break;
            }
        }
        if (free_ok) {
            res = mm64_alloc_user_region_locked(cand, (SIZE_T)aligned_sz, flags);
            if (NT_SUCCESS(res)) {
                *out_base = cand;
            }
            break;
        }
        uint64_t next_cand = (cand + busy_off + 0x10000ULL) & ~0xFFFFULL;
        cand = (next_cand > cand) ? next_cand : (cand + 0x10000ULL);
    }
    Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
    return res;
}

/*
 * Atomic two-pass Mm64ProtectUserRegion:
 *   Pass 1 (preflight): verify every page in [start, end) is mapped (non-large 4 KiB PTE).
 *   Pass 2 (apply):     mutate PTEs and invlpg only after full-range preflight succeeds.
 *   Interrupts are masked across both passes under the uniprocessor kernel synchronization model
 *   so mappings cannot change between validation and update.
 */
NTSTATUS Mm64ProtectUserRegion(uint64_t va, SIZE_T size, uint64_t flags) {
    if ((flags & PAGE64_RW) != 0 && (flags & PAGE64_NX) == 0) {
        return STATUS_INVALID_PARAMETER; /* Enforce W^X at protection layer */
    }
    if (mm64_should_fail(MM64_FAIL_PROTECT)) {
        return STATUS_NO_MEMORY;
    }
    if (size == 0 || va < 0x10000ULL || va >= MM_USER_PROBE_ADDRESS64 ||
        (uint64_t)size > MM_USER_PROBE_ADDRESS64 - va) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t start = va & ~(PAGE_SIZE - 1ULL);
    uint64_t end   = (va + (uint64_t)size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    if (end <= start || end > MM_USER_PROBE_ADDRESS64) {
        return STATUS_INVALID_PARAMETER;
    }

    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_VmmLock64, DISPATCH_LEVEL, &ls);

    uint64_t *pml4 = (uint64_t *)phys_to_virt(read_cr3_64());
    /* Pass 1: Preflight entire range before mutating any PTE */
    for (uint64_t cur = start; cur < end; cur += PAGE_SIZE) {
        uint64_t pml4_i = (cur >> 39) & 0x1FFULL;
        uint64_t pdpt_i = (cur >> 30) & 0x1FFULL;
        uint64_t pd_i   = (cur >> 21) & 0x1FFULL;
        uint64_t pt_i   = (cur >> 12) & 0x1FFULL;
        if ((pml4[pml4_i] & 1ULL) == 0) goto fail_restore;
        uint64_t *pdpt = (uint64_t *)phys_to_virt(pml4[pml4_i] & 0x000FFFFFFFFFF000ULL);
        if ((pdpt[pdpt_i] & 1ULL) == 0 || (pdpt[pdpt_i] & 0x80ULL) != 0) goto fail_restore;
        uint64_t *pd = (uint64_t *)phys_to_virt(pdpt[pdpt_i] & 0x000FFFFFFFFFF000ULL);
        if ((pd[pd_i] & 1ULL) == 0 || (pd[pd_i] & 0x80ULL) != 0) goto fail_restore;
        uint64_t *pt = (uint64_t *)phys_to_virt(pd[pd_i] & 0x000FFFFFFFFFF000ULL);
        if ((pt[pt_i] & 1ULL) == 0) goto fail_restore;
    }

    /* Pass 2: Commit new protections atomically */
    uint64_t pte_flags = (flags & (0xFFFULL | PAGE64_NX)) | PAGE64_USER | PAGE64_PRESENT;
    for (uint64_t cur = start; cur < end; cur += PAGE_SIZE) {
        uint64_t pml4_i = (cur >> 39) & 0x1FFULL;
        uint64_t pdpt_i = (cur >> 30) & 0x1FFULL;
        uint64_t pd_i   = (cur >> 21) & 0x1FFULL;
        uint64_t pt_i   = (cur >> 12) & 0x1FFULL;
        uint64_t *pdpt = (uint64_t *)phys_to_virt(pml4[pml4_i] & 0x000FFFFFFFFFF000ULL);
        uint64_t *pd   = (uint64_t *)phys_to_virt(pdpt[pdpt_i] & 0x000FFFFFFFFFF000ULL);
        uint64_t *pt   = (uint64_t *)phys_to_virt(pd[pd_i] & 0x000FFFFFFFFFF000ULL);
        uint64_t phys  = pt[pt_i] & 0x000FFFFFFFFFF000ULL;
        pt[pt_i] = phys | pte_flags;
        invlpg64(cur);
    }

    Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
    return STATUS_SUCCESS;

fail_restore:
    Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
    return STATUS_INVALID_PARAMETER;
}

void Mm64DumpStats(void) {
    Hal64Puts("amd64 4-Level Virtual Memory (PML4 -> PDPT -> PD -> PT):\n");
    Hal64Puts("  Direct Physical Window : "); Hal64PrintHex(DIRECT_PHYS_MAP_BASE); Hal64Puts("\n");
    Hal64Puts("  Pages Active / Freed   : "); Hal64PrintDec(Mm64GetActivePages());
    Hal64Puts(" / "); Hal64PrintDec(g_PagesFreed); Hal64Puts(" (4 KiB frames)\n");
    Mm65DumpStats(read_cr3_64());
}

/* =========================================================================
 * PE32+ (Magic = 0x020B, Machine = 0x8664) Loader
 * ========================================================================= */
typedef struct __attribute__((packed)) _DOS_HDR {
    uint16_t e_magic;
    uint8_t  pad[58];
    int32_t  e_lfanew;
} DOS_HDR;

typedef struct __attribute__((packed)) _COFF_HDR {
    uint16_t Machine;
    uint16_t NumberOfSections;
    uint32_t TimeDateStamp;
    uint32_t PointerToSymbolTable;
    uint32_t NumberOfSymbols;
    uint16_t SizeOfOptionalHeader;
    uint16_t Characteristics;
} COFF_HDR;

typedef struct __attribute__((packed)) _OPT_HDR64 {
    uint16_t Magic;
    uint8_t  MajorLinkerVersion;
    uint8_t  MinorLinkerVersion;
    uint32_t SizeOfCode;
    uint32_t SizeOfInitializedData;
    uint32_t SizeOfUninitializedData;
    uint32_t AddressOfEntryPoint;
    uint32_t BaseOfCode;
    uint64_t ImageBase;
    uint32_t SectionAlignment;
    uint32_t FileAlignment;
    uint16_t MajorOs, MinorOs, MajorImg, MinorImg, MajorSub, MinorSub;
    uint32_t Win32VersionValue;
    uint32_t SizeOfImage;
    uint32_t SizeOfHeaders;
    uint32_t CheckSum;
    uint16_t Subsystem;
    uint16_t DllCharacteristics;
    uint64_t SizeOfStackReserve;
    uint64_t SizeOfStackCommit;
    uint64_t SizeOfHeapReserve;
    uint64_t SizeOfHeapCommit;
    uint32_t LoaderFlags;
    uint32_t NumberOfRvaAndSizes;
} OPT_HDR64;

typedef struct __attribute__((packed)) _SEC_HDR {
    uint8_t  Name[8];
    uint32_t VirtualSize;
    uint32_t VirtualAddress;
    uint32_t SizeOfRawData;
    uint32_t PointerToRawData;
    uint32_t PointerToRelocations;
    uint32_t PointerToLinenumbers;
    uint16_t NumberOfRelocations;
    uint16_t NumberOfLinenumbers;
    uint32_t Characteristics;
} SEC_HDR;


#define LDR64_FAT_TAG 0x33544146U

static void evict_module_region64(uintptr_t base, ULONG size) {
    Mm64FreeUserRegion((uint64_t)base, (SIZE_T)size);
}

static uint32_t g_NextLdrTxId64   = 0U;
static uint32_t g_ActiveLdrTxId64 = 0U;

/* Original freestanding FIPS 180-4 SHA-256 formatter for loader/PE telemetry (M45 WO 4). */
static inline uint32_t sha256_rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32U - n));
}

static void sha256_compress_block(uint32_t st[8], const uint8_t blk[64]) {
    static const uint32_t k[64] = {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
        0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
        0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
        0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
        0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
        0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
        0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
        0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
        0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
        0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
        0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
        0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
        0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
        0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
        0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
    };
    uint32_t w[64];
    for (uint32_t i = 0; i < 16U; ++i) {
        SIZE_T o = (SIZE_T)i * 4U;
        w[i] = ((uint32_t)blk[o] << 24) |
               ((uint32_t)blk[o + 1U] << 16) |
               ((uint32_t)blk[o + 2U] << 8) |
               ((uint32_t)blk[o + 3U]);
    }
    for (uint32_t i = 16U; i < 64U; ++i) {
        uint32_t s0 = sha256_rotr32(w[i - 15U], 7U) ^ sha256_rotr32(w[i - 15U], 18U) ^ (w[i - 15U] >> 3);
        uint32_t s1 = sha256_rotr32(w[i - 2U], 17U) ^ sha256_rotr32(w[i - 2U], 19U) ^ (w[i - 2U] >> 10);
        w[i] = w[i - 16U] + s0 + w[i - 7U] + s1;
    }
    uint32_t a = st[0], b = st[1], c = st[2], d = st[3];
    uint32_t e = st[4], f = st[5], g = st[6], h = st[7];
    for (uint32_t i = 0; i < 64U; ++i) {
        uint32_t S1 = sha256_rotr32(e, 6U) ^ sha256_rotr32(e, 11U) ^ sha256_rotr32(e, 25U);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + k[i] + w[i];
        uint32_t S0 = sha256_rotr32(a, 2U) ^ sha256_rotr32(a, 13U) ^ sha256_rotr32(a, 22U);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    st[0] += a; st[1] += b; st[2] += c; st[3] += d;
    st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}

void Pe64FormatSha256(const uint8_t *data, SIZE_T len, char out_hex[65]) {
    static const char hex[] = "0123456789abcdef";
    uint32_t st[8] = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };
    SIZE_T off = 0;
    while (data && len - off >= 64U) {
        sha256_compress_block(st, data + off);
        off += 64U;
    }
    uint8_t tail[64];
    volatile uint8_t *vtail = tail;
    for (SIZE_T i = 0; i < 64U; ++i) vtail[i] = 0U;
    SIZE_T rem = data ? (len - off) : 0U;
    for (SIZE_T i = 0; i < rem; ++i) tail[i] = data[off + i];
    tail[rem] = 0x80U;
    if (rem >= 56U) {
        sha256_compress_block(st, tail);
        for (SIZE_T i = 0; i < 64U; ++i) vtail[i] = 0U;
    }
    uint64_t bit_len = (uint64_t)(data ? len : 0U) * 8ULL;
    for (SIZE_T i = 0; i < 8U; ++i) {
        tail[63U - i] = (uint8_t)((bit_len >> (i * 8U)) & 0xFFULL);
    }
    sha256_compress_block(st, tail);
    for (SIZE_T i = 0; i < 8U; ++i) {
        uint32_t v = st[i];
        out_hex[i * 8U + 0U] = hex[(v >> 28) & 0xFU];
        out_hex[i * 8U + 1U] = hex[(v >> 24) & 0xFU];
        out_hex[i * 8U + 2U] = hex[(v >> 20) & 0xFU];
        out_hex[i * 8U + 3U] = hex[(v >> 16) & 0xFU];
        out_hex[i * 8U + 4U] = hex[(v >> 12) & 0xFU];
        out_hex[i * 8U + 5U] = hex[(v >> 8)  & 0xFU];
        out_hex[i * 8U + 6U] = hex[(v >> 4)  & 0xFU];
        out_hex[i * 8U + 7U] = hex[v & 0xFU];
    }
    out_hex[64] = '\0';
}

/* =========================================================================
 * M47-2: Fixture-Scoped Private DLL Lookup & \APEX\ Core Anti-Shadowing
 * ========================================================================= */
static char g_Pe64SearchDir[256];

static BOOLEAN pe64_ieq_ascii(PCSTR a, PCSTR b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + ('a' - 'A'));
        if (ca != cb) return FALSE;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

static BOOLEAN pe64_is_core_os_dll(PCSTR name) {
    if (!name) return FALSE;
    /* Strip any directory prefix when checking core OS DLL identity */
    PCSTR base = name;
    for (PCSTR p = name; *p; ++p) {
        if (*p == '\\' || *p == '/') base = p + 1;
    }
    /* Only core OS DLLs shipped in \APEX\ are strictly pinned to \APEX\.
     * Tier-2 OS DLLs (e.g. ADVAPI32.DLL, WS2_32.DLL) may be staged in \QUAL\
     * when \APEX\ is kept untouched during qualification. */
    return (pe64_ieq_ascii(base, "ntdll.dll")    ||
            pe64_ieq_ascii(base, "kernel32.dll") ||
            pe64_ieq_ascii(base, "msvcrt.dll")   ||
            pe64_ieq_ascii(base, "user32.dll")   ||
            pe64_ieq_ascii(base, "gdi32.dll")) ? TRUE : FALSE;
}

void Pe64SetSearchDirectory(PCSTR dir) {
    if (!dir || dir[0] == '\0') {
        g_Pe64SearchDir[0] = '\0';
        return;
    }
    SIZE_T i = 0U;
    while (dir[i] && i + 1U < sizeof(g_Pe64SearchDir)) {
        char c = (dir[i] == '/') ? '\\' : dir[i];
        g_Pe64SearchDir[i++] = c;
    }
    while (i > 1U && g_Pe64SearchDir[i - 1U] == '\\') i--;
    g_Pe64SearchDir[i] = '\0';
    if (pe64_ieq_ascii(g_Pe64SearchDir, "\\APEX") ||
        (g_Pe64SearchDir[0] == '\\' && g_Pe64SearchDir[1] == '\0')) {
        g_Pe64SearchDir[0] = '\0';
    }
}

void Pe64SetSearchDirFromExePath(PCSTR exe_path) {
    if (!exe_path || exe_path[0] == '\0') {
        g_Pe64SearchDir[0] = '\0';
        return;
    }
    SIZE_T last_sep = 0U;
    BOOLEAN has_sep = FALSE;
    for (SIZE_T i = 0U; exe_path[i]; ++i) {
        if (exe_path[i] == '\\' || exe_path[i] == '/') {
            last_sep = i;
            has_sep = TRUE;
        }
    }
    if (!has_sep || last_sep == 0U) {
        g_Pe64SearchDir[0] = '\0';
        return;
    }
    char dir_buf[256];
    SIZE_T n = (last_sep < sizeof(dir_buf) - 1U) ? last_sep : (sizeof(dir_buf) - 1U);
    for (SIZE_T i = 0U; i < n; ++i) dir_buf[i] = exe_path[i];
    dir_buf[n] = '\0';
    Pe64SetSearchDirectory(dir_buf);
}

PCSTR Pe64GetSearchDirectory(void) {
    return g_Pe64SearchDir;
}

static PCSTR pe64_basename(PCSTR path) {
    if (!path) return "";
    PCSTR base = path;
    for (PCSTR p = path; *p; ++p) {
        if (*p == '\\' || *p == '/') base = p + 1;
    }
    return base;
}

static void pe64_resolve_dll_disk_path(PCSTR resolved, char out_path[320]) {
    if (!resolved || !out_path) return;
    PCSTR base = pe64_basename(resolved);
    BOOLEAN is_core = pe64_is_core_os_dll(resolved);

    /* 1. Anti-shadowing: core OS DLLs ALWAYS resolve from \APEX\<BASENAME> */
    if (!is_core) {
        /* 1a. Absolute path (C:\QUAL\platforms\qwindows.dll or \QUAL\platforms\qwindows.dll) */
        PCSTR abs_src = NULL;
        if (((resolved[0] >= 'A' && resolved[0] <= 'Z') ||
             (resolved[0] >= 'a' && resolved[0] <= 'z')) &&
            resolved[1] == ':' &&
            (resolved[2] == '\\' || resolved[2] == '/')) {
            abs_src = resolved + 2;
        } else if (resolved[0] == '\\' || resolved[0] == '/') {
            abs_src = resolved;
        }
        if (abs_src) {
            SIZE_T idx = 0U;
            for (SIZE_T i = 0U; abs_src[i] && idx + 1U < 320U; ++i) {
                out_path[idx++] = (abs_src[i] == '/') ? '\\' : abs_src[i];
            }
            out_path[idx] = '\0';
            ULONG attr = 0U;
            if (NT_SUCCESS(Fat32GetAttributes(out_path, &attr, NULL)) &&
                (attr & FAT32_ATTR_DIRECTORY) == 0U) {
                return;
            }
        } else if (g_Pe64SearchDir[0] != '\0') {
            /* 1b. Relative path / subdirectory under executable search dir */
            SIZE_T idx = 0U;
            for (SIZE_T i = 0U; g_Pe64SearchDir[i] && idx + 2U < 320U; ++i) {
                out_path[idx++] = g_Pe64SearchDir[i];
            }
            out_path[idx++] = '\\';
            for (SIZE_T i = 0U; resolved[i] && idx + 1U < 320U; ++i) {
                char c = (resolved[i] == '/') ? '\\' : resolved[i];
                out_path[idx++] = c;
            }
            out_path[idx] = '\0';
            ULONG attr = 0U;
            if (NT_SUCCESS(Fat32GetAttributes(out_path, &attr, NULL)) &&
                (attr & FAT32_ATTR_DIRECTORY) == 0U) {
                return;
            }
        }
    }

    /* 2. Default \APEX\<BASENAME> (uppercase for canonical log parity) */
    const char *prefix = "\\APEX\\";
    SIZE_T idx = 0U;
    while (prefix[idx]) { out_path[idx] = prefix[idx]; idx++; }
    for (SIZE_T i = 0U; base[i] && idx + 1U < 320U; ++i) {
        char c = (base[i] == '/') ? '\\' : base[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - ('a' - 'A'));
        out_path[idx++] = c;
    }
    out_path[idx] = '\0';
}

static NTSTATUS on_demand_load_dll64(PCSTR dll_name, PAPEX_LDR_MODULE *out_mod) {
    if (!dll_name || !out_mod) return STATUS_INVALID_PARAMETER;
    PCSTR resolved = LdrResolveApiSet(dll_name);
    if (LdrIsModuleLoading(resolved)) {
        return STATUS_DLL_INIT_FAILED;
    }
    PAPEX_LDR_MODULE existing = LdrFindModuleByName(resolved);
    if (existing) {
        *out_mod = existing;
        return STATUS_SUCCESS;
    }

    PAPEX_LDR_MODULE loading_slot = NULL;
    NTSTATUS st = LdrBeginModuleLoad(resolved, &loading_slot);
    if (!NT_SUCCESS(st)) return st;
    loading_slot->TxId     = g_ActiveLdrTxId64;
    loading_slot->OwnerTid = Ke64GetCurrentUserTid();

    char path[320];
    pe64_resolve_dll_disk_path(resolved, path);

    PE64_LOADED_IMAGE dll_img;
    SIZE_T sz = 0U;
    st = Pe64LoadImageFromFile(path, &dll_img, &sz);
    if (!NT_SUCCESS(st)) {
        Hal64Puts("[LDR64] Pe64LoadImageFromFile failed path=");
        Hal64Puts(path);
        Hal64Puts(" status=");
        Hal64PrintHex((uint64_t)(uint32_t)st);
        Hal64Puts("\n");
        LdrAbortModuleLoad(loading_slot, NULL);
        return st;
    }

    st = LdrCommitModuleLoad(loading_slot,
                             (uintptr_t)dll_img.ImageBase,
                             (uintptr_t)dll_img.EntryPoint,
                             dll_img.SizeOfImage,
                             TRUE);
    if (!NT_SUCCESS(st)) {
        LdrAbortModuleLoad(loading_slot, NULL);
        Mm64FreeUserRegion(dll_img.ImageBase, dll_img.SizeOfImage);
        return st;
    }
    *out_mod = loading_slot;
    Hal64Puts("[LDR64] Dynamically loaded PE32+ DLL ");
    Hal64Puts(path);
    Hal64Puts(" @ ");
    Hal64PrintHex(dll_img.ImageBase);
    Hal64Puts(" bytes=");
    Hal64PrintDec((uint64_t)sz);
    Hal64Puts(" paged=1\n");
    return STATUS_SUCCESS;
}

/* Windows NT PE/COFF section virtual span: VirtualSize when non-zero, else SizeOfRawData. */
static inline uint64_t pe64_section_vspan(uint64_t vsz, uint64_t rsz) {
    return (vsz != 0ULL) ? vsz : rsz;
}

NTSTATUS Pe64LoadImage(const uint8_t *raw_pe, SIZE_T raw_size, PE64_LOADED_IMAGE *out_info) {
    if (!raw_pe || !out_info || raw_size < sizeof(DOS_HDR)) {
        return STATUS_INVALID_PARAMETER;
    }
    const DOS_HDR *dos = (const DOS_HDR *)raw_pe;
    if (dos->e_magic != 0x5A4DU || dos->e_lfanew < (int32_t)sizeof(DOS_HDR)) {
        return STATUS_INVALID_PARAMETER;
    }
    SIZE_T nt_off = (SIZE_T)dos->e_lfanew;
    if (nt_off >= raw_size || raw_size - nt_off < 4U + sizeof(COFF_HDR) + sizeof(OPT_HDR64)) {
        return STATUS_INVALID_PARAMETER;
    }
    uint32_t sig = *(const uint32_t *)(raw_pe + nt_off);
    const COFF_HDR  *coff = (const COFF_HDR  *)(raw_pe + nt_off + 4U);
    const OPT_HDR64 *opt  = (const OPT_HDR64 *)(raw_pe + nt_off + 4U + sizeof(COFF_HDR));

    if (sig != 0x00004550U) {
        return STATUS_INVALID_PARAMETER;
    }
    if (coff->Machine != 0x8664U) {
        Hal64Puts("[LDR64] Unsupported PE machine: ");
        Hal64PrintHex((uint64_t)coff->Machine);
        Hal64Puts(" (expected 0x8664)\n");
        return STATUS_INVALID_PARAMETER;
    }
    if (opt->Magic != 0x020BU) {
        Hal64Puts("[LDR64] Unsupported PE optional magic: ");
        Hal64PrintHex((uint64_t)opt->Magic);
        Hal64Puts(" (expected 0x20B)\n");
        return STATUS_INVALID_PARAMETER;
    }
    if (coff->SizeOfOptionalHeader < sizeof(OPT_HDR64) || coff->NumberOfSections > 96U) {
        return STATUS_INVALID_PARAMETER;
    }
    SIZE_T sec_off = nt_off + 4U + sizeof(COFF_HDR) + (SIZE_T)coff->SizeOfOptionalHeader;
    if (sec_off > raw_size ||
        (SIZE_T)coff->NumberOfSections * sizeof(SEC_HDR) > raw_size - sec_off) {
        return STATUS_INVALID_PARAMETER;
    }

    /* Validate image base, total mapped range, headers, and entry point */
    if (opt->SizeOfImage < PAGE_SIZE || opt->SizeOfImage > (64U * 1024U * 1024U)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (opt->SizeOfHeaders == 0 || opt->SizeOfHeaders > opt->SizeOfImage || opt->SizeOfHeaders > raw_size) {
        return STATUS_INVALID_PARAMETER;
    }
    if ((opt->ImageBase & (PAGE_SIZE - 1ULL)) != 0 ||
        opt->ImageBase < 0x10000ULL ||
        opt->ImageBase >= MM_USER_PROBE_ADDRESS64 ||
        (uint64_t)opt->SizeOfImage > MM_USER_PROBE_ADDRESS64 - opt->ImageBase) {
        return STATUS_INVALID_PARAMETER;
    }
    BOOLEAN is_dll = ((coff->Characteristics & 0x2000U) != 0) ? TRUE : FALSE;
    if ((!is_dll || opt->AddressOfEntryPoint != 0) && opt->AddressOfEntryPoint >= opt->SizeOfImage) {
        return STATUS_INVALID_PARAMETER;
    }

    /* Validate every section table entry: strict W^X, page-rounded non-overlap, executable entry */
    const SEC_HDR *sec = (const SEC_HDR *)(raw_pe + sec_off);
    uint64_t hdr_end_aligned = ((uint64_t)opt->SizeOfHeaders + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    BOOLEAN entry_in_exec = FALSE;
    for (uint16_t s = 0; s < coff->NumberOfSections; ++s) {
        uint64_t va   = sec[s].VirtualAddress;
        uint64_t vsz  = sec[s].VirtualSize;
        uint64_t rsz  = sec[s].SizeOfRawData;
        uint64_t rptr = sec[s].PointerToRawData;
        uint64_t span = pe64_section_vspan(vsz, rsz);
        uint64_t copy_len = (vsz != 0ULL && rsz > vsz) ? vsz : rsz;
        /* Strict W^X: reject any section marked both writable and executable */
        if ((sec[s].Characteristics & 0xA0000000U) == 0xA0000000U) {
            return STATUS_INVALID_PARAMETER;
        }
        if (va < hdr_end_aligned || va > opt->SizeOfImage || span > (uint64_t)opt->SizeOfImage - va) {
            return STATUS_INVALID_PARAMETER;
        }
        if (copy_len > 0 && (rptr > raw_size || copy_len > (uint64_t)raw_size - rptr)) {
            return STATUS_INVALID_PARAMETER;
        }
        /* Pairwise page-rounded overlap check to prevent section & permission aliasing */
        if (span > 0) {
            uint64_t s_pg_start = va & ~(PAGE_SIZE - 1ULL);
            uint64_t s_pg_end   = (va + span + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
            for (uint16_t prev = 0; prev < s; ++prev) {
                uint64_t p_span = pe64_section_vspan(sec[prev].VirtualSize, sec[prev].SizeOfRawData);
                if (p_span == 0) continue;
                uint64_t p_pg_start = (uint64_t)sec[prev].VirtualAddress & ~(PAGE_SIZE - 1ULL);
                uint64_t p_pg_end   = ((uint64_t)sec[prev].VirtualAddress + p_span + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
                if (s_pg_start < p_pg_end && p_pg_start < s_pg_end) {
                    return STATUS_INVALID_PARAMETER;
                }
            }
        }
        if (opt->AddressOfEntryPoint >= va && opt->AddressOfEntryPoint < va + span &&
            (sec[s].Characteristics & 0x20000000U) != 0) {
            entry_in_exec = TRUE;
        }
    }
    if ((!is_dll || opt->AddressOfEntryPoint != 0) && !entry_in_exec) {
        return STATUS_INVALID_PARAMETER;
    }

    /* Map entire image RW+NX during loading; fall back to alternate user base on collision */
    uint64_t load_base = opt->ImageBase;
    NTSTATUS st = Mm64AllocUserRegion(load_base, opt->SizeOfImage, PAGE64_USER | PAGE64_RW | PAGE64_NX);
    if (!NT_SUCCESS(st)) {
        if ((coff->Characteristics & IMAGE_FILE_RELOCS_STRIPPED) != 0) {
            Hal64Puts("[LDR64] Refusing rebase of fixed-base image (RELOCS_STRIPPED) preferred=");
            Hal64PrintHex(opt->ImageBase);
            Hal64Puts("\n");
            return STATUS_INVALID_PARAMETER;
        }
        st = mm64_alloc_rebase_region(opt->SizeOfImage, PAGE64_USER | PAGE64_RW | PAGE64_NX, &load_base);
        if (!NT_SUCCESS(st)) return st;
    }

    uint8_t *dst_base = (uint8_t *)(uintptr_t)load_base;
    for (SIZE_T i = 0; i < opt->SizeOfHeaders; ++i) {
        dst_base[i] = raw_pe[i];
    }

    for (uint16_t s = 0; s < coff->NumberOfSections; ++s) {
        uint32_t copy_len = (sec[s].VirtualSize != 0U && sec[s].SizeOfRawData > sec[s].VirtualSize)
                          ? sec[s].VirtualSize : sec[s].SizeOfRawData;
        for (uint32_t b = 0; b < copy_len; ++b) {
            dst_base[sec[s].VirtualAddress + b] = raw_pe[sec[s].PointerToRawData + b];
        }
    }

    APEX_LDR_SNAPSHOT pre_snap;
    LdrSnapshotState(&pre_snap);
    NTSTATUS fail_st = STATUS_UNSUCCESSFUL;

    /* Apply bounds-checked PE32+ relocations (active when load_base != opt->ImageBase) */
    NTSTATUS rel_st = LdrApplyRelocationsEx((uintptr_t)dst_base, (SIZE_T)opt->SizeOfImage, (uintptr_t)opt->ImageBase);
    if (!NT_SUCCESS(rel_st)) {
        Hal64Puts("[LDR64] Relocation failed: NTSTATUS=");
        Hal64PrintHex((uint64_t)(uint32_t)rel_st);
        Hal64Puts("\n");
        fail_st = rel_st;
        goto fail_rollback;
    }

    ULONG bound_cnt = 0;
    NTSTATUS imp_st = LdrResolveImportsEx((uintptr_t)dst_base, (SIZE_T)opt->SizeOfImage, on_demand_load_dll64, &bound_cnt);
    if (!NT_SUCCESS(imp_st)) {
        PCSTR mdll = NULL, msym = NULL;
        LdrGetLastMissingImport(&mdll, &msym);
        Hal64Puts("[LDR64] Import resolution failed: NTSTATUS=");
        Hal64PrintHex((uint64_t)(uint32_t)imp_st);
        if (mdll && mdll[0]) {
            Hal64Puts(" (");
            Hal64Puts(mdll);
            Hal64Puts("!");
            Hal64Puts((msym && msym[0]) ? msym : "?");
            Hal64Puts(")");
        }
        Hal64Puts("\n");
        fail_st = imp_st;
        goto fail_rollback;
    }
    if (bound_cnt > 0) {
        Hal64Puts("[LDR64] Bound "); Hal64PrintDec(bound_cnt); Hal64Puts(" PE32+ IAT imports.\n");
    }

    /* Apply final strict W^X / NX page protections and roll back atomically on error */
    st = Mm64ProtectUserRegion(load_base, opt->SizeOfHeaders, PAGE64_USER | PAGE64_NX);
    if (!NT_SUCCESS(st)) { fail_st = st; goto fail_rollback; }
    for (uint16_t s = 0; s < coff->NumberOfSections; ++s) {
        uint64_t span = pe64_section_vspan(sec[s].VirtualSize, sec[s].SizeOfRawData);
        if (span == 0) continue;
        uint64_t prot = PAGE64_USER;
        if ((sec[s].Characteristics & 0x20000000U) != 0) {
            prot = PAGE64_USER;
        } else if ((sec[s].Characteristics & 0x80000000U) != 0) {
            prot = PAGE64_USER | PAGE64_RW | PAGE64_NX;
        } else {
            prot = PAGE64_USER | PAGE64_NX;
        }
        st = Mm64ProtectUserRegion(load_base + sec[s].VirtualAddress, (SIZE_T)span, prot);
        if (!NT_SUCCESS(st)) { fail_st = st; goto fail_rollback; }
    }

    uint32_t pdata_rva = 0U, pdata_sz = 0U;
    if (coff->SizeOfOptionalHeader >= (uint16_t)(sizeof(OPT_HDR64) + 4U * 8U) &&
        opt->NumberOfRvaAndSizes > 3U) {
        const uint32_t *dd3 = (const uint32_t *)(raw_pe + nt_off + 4U + sizeof(COFF_HDR) + sizeof(OPT_HDR64) + 3U * 8U);
        if (dd3[0] < opt->SizeOfImage && dd3[1] <= opt->SizeOfImage - dd3[0]) {
            pdata_rva = dd3[0];
            pdata_sz  = dd3[1];
        }
    }
    out_info->ImageBase   = load_base;
    out_info->EntryPoint  = load_base + opt->AddressOfEntryPoint;
    out_info->SizeOfImage = opt->SizeOfImage;
    out_info->Subsystem   = opt->Subsystem;
    out_info->PdataRva    = pdata_rva;
    out_info->PdataSize   = pdata_sz;
    return STATUS_SUCCESS;

fail_rollback:
    LdrRollbackState(&pre_snap, evict_module_region64);
    Mm64FreeUserRegion(load_base, opt->SizeOfImage);
    return fail_st;
}

/* M47-2: Page-Backed Streaming PE64 Loader (supports >2 MiB .. >=34 MiB images with O(1) pool) */
NTSTATUS Pe64LoadImageFromFile(PCSTR path, PE64_LOADED_IMAGE *out_info, SIZE_T *out_file_size) {
    if (!path || !out_info) return STATUS_INVALID_PARAMETER;

    FAT32_READ_HANDLE rh;
    NTSTATUS st = Fat32OpenReadFile(path, &rh);
    if (!NT_SUCCESS(st)) return st;
    if (out_file_size) *out_file_size = (SIZE_T)rh.FileSize;
    if (rh.FileSize < sizeof(DOS_HDR)) return STATUS_INVALID_PARAMETER;

    DOS_HDR dos;
    ULONG got = 0U;
    st = Fat32ReadFileRange(&rh, 0U, &dos, (ULONG)sizeof(DOS_HDR), &got);
    if (!NT_SUCCESS(st) || got != (ULONG)sizeof(DOS_HDR)) {
        return NT_SUCCESS(st) ? STATUS_INVALID_PARAMETER : st;
    }
    if (dos.e_magic != 0x5A4DU || dos.e_lfanew < (int32_t)sizeof(DOS_HDR)) {
        return STATUS_INVALID_PARAMETER;
    }
    ULONG nt_off = (ULONG)dos.e_lfanew;
    ULONG nt_min = 4U + (ULONG)sizeof(COFF_HDR) + (ULONG)sizeof(OPT_HDR64);
    if (nt_off >= rh.FileSize || rh.FileSize - nt_off < nt_min) {
        return STATUS_INVALID_PARAMETER;
    }

    uint8_t nt_buf[4U + sizeof(COFF_HDR) + sizeof(OPT_HDR64)];
    st = Fat32ReadFileRange(&rh, nt_off, nt_buf, nt_min, &got);
    if (!NT_SUCCESS(st) || got != nt_min) {
        return NT_SUCCESS(st) ? STATUS_INVALID_PARAMETER : st;
    }
    uint32_t sig = *(const uint32_t *)nt_buf;
    const COFF_HDR  *coff_p = (const COFF_HDR  *)(nt_buf + 4U);
    const OPT_HDR64 *opt_p  = (const OPT_HDR64 *)(nt_buf + 4U + sizeof(COFF_HDR));
    if (sig != 0x00004550U || coff_p->Machine != 0x8664U || opt_p->Magic != 0x020BU) {
        return STATUS_INVALID_PARAMETER;
    }
    if (coff_p->SizeOfOptionalHeader < sizeof(OPT_HDR64) || coff_p->NumberOfSections > 96U) {
        return STATUS_INVALID_PARAMETER;
    }

    ULONG size_of_headers = opt_p->SizeOfHeaders;
    ULONG size_of_image   = opt_p->SizeOfImage;
    uint64_t pref_base    = opt_p->ImageBase;
    uint32_t entry_rva    = opt_p->AddressOfEntryPoint;
    uint16_t subsystem    = opt_p->Subsystem;
    uint16_t coff_chars   = coff_p->Characteristics;
    uint16_t opt_hdr_sz   = coff_p->SizeOfOptionalHeader;
    uint32_t num_rvas     = opt_p->NumberOfRvaAndSizes;
    uint16_t num_secs     = coff_p->NumberOfSections;
    ULONG sec_off         = nt_off + 4U + (ULONG)sizeof(COFF_HDR) + (ULONG)coff_p->SizeOfOptionalHeader;

    if (size_of_image < PAGE_SIZE || size_of_image > (64U * 1024U * 1024U)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (size_of_headers == 0U || size_of_headers > 65536U ||
        size_of_headers > size_of_image || size_of_headers > rh.FileSize) {
        return STATUS_INVALID_PARAMETER;
    }
    if (sec_off > size_of_headers || (ULONG)num_secs * (ULONG)sizeof(SEC_HDR) > size_of_headers - sec_off) {
        return STATUS_INVALID_PARAMETER;
    }
    if ((pref_base & (PAGE_SIZE - 1ULL)) != 0ULL ||
        pref_base < 0x10000ULL ||
        pref_base >= MM_USER_PROBE_ADDRESS64 ||
        (uint64_t)size_of_image > MM_USER_PROBE_ADDRESS64 - pref_base) {
        return STATUS_INVALID_PARAMETER;
    }
    BOOLEAN is_dll = ((coff_chars & 0x2000U) != 0U) ? TRUE : FALSE;
    if ((!is_dll || entry_rva != 0U) && entry_rva >= size_of_image) {
        return STATUS_INVALID_PARAMETER;
    }

    /* Read full PE headers (<= 64 KiB) to validate section table before mapping */
    uint8_t *hdr_buf = (uint8_t *)ExAllocatePoolWithTag(size_of_headers, LDR64_FAT_TAG);
    if (!hdr_buf) return STATUS_NO_MEMORY;
    st = Fat32ReadFileRange(&rh, 0U, hdr_buf, size_of_headers, &got);
    if (!NT_SUCCESS(st) || got != size_of_headers) {
        ExFreePoolWithTag(hdr_buf, LDR64_FAT_TAG);
        return NT_SUCCESS(st) ? STATUS_INVALID_PARAMETER : st;
    }

    uint32_t pdata_rva = 0U, pdata_sz = 0U;
    if (opt_hdr_sz >= (uint16_t)(sizeof(OPT_HDR64) + 4U * 8U) && num_rvas > 3U) {
        ULONG dd3_off = nt_off + 4U + (ULONG)sizeof(COFF_HDR) + (ULONG)sizeof(OPT_HDR64) + 3U * 8U;
        if (dd3_off + 8U <= size_of_headers) {
            const uint32_t *dd3 = (const uint32_t *)(hdr_buf + dd3_off);
            if (dd3[0] < size_of_image && dd3[1] <= size_of_image - dd3[0]) {
                pdata_rva = dd3[0];
                pdata_sz  = dd3[1];
            }
        }
    }
    const SEC_HDR *sec_v = (const SEC_HDR *)(hdr_buf + sec_off);
    uint64_t hdr_end_aligned = ((uint64_t)size_of_headers + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    BOOLEAN entry_in_exec = FALSE;
    for (uint16_t s = 0; s < num_secs; ++s) {
        uint64_t va   = sec_v[s].VirtualAddress;
        uint64_t vsz  = sec_v[s].VirtualSize;
        uint64_t rsz  = sec_v[s].SizeOfRawData;
        uint64_t rptr = sec_v[s].PointerToRawData;
        uint64_t span = pe64_section_vspan(vsz, rsz);
        uint64_t copy_len = (vsz != 0ULL && rsz > vsz) ? vsz : rsz;
        if ((sec_v[s].Characteristics & 0xA0000000U) == 0xA0000000U) {
            ExFreePoolWithTag(hdr_buf, LDR64_FAT_TAG);
            return STATUS_INVALID_PARAMETER;
        }
        if (va < hdr_end_aligned || va > size_of_image || span > (uint64_t)size_of_image - va) {
            ExFreePoolWithTag(hdr_buf, LDR64_FAT_TAG);
            return STATUS_INVALID_PARAMETER;
        }
        if (copy_len > 0ULL && (rptr > (uint64_t)rh.FileSize || copy_len > (uint64_t)rh.FileSize - rptr)) {
            ExFreePoolWithTag(hdr_buf, LDR64_FAT_TAG);
            return STATUS_INVALID_PARAMETER;
        }
        if (span > 0ULL) {
            uint64_t s_pg_start = va & ~(PAGE_SIZE - 1ULL);
            uint64_t s_pg_end   = (va + span + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
            for (uint16_t prev = 0; prev < s; ++prev) {
                uint64_t p_span = pe64_section_vspan(sec_v[prev].VirtualSize, sec_v[prev].SizeOfRawData);
                if (p_span == 0ULL) continue;
                uint64_t p_pg_start = (uint64_t)sec_v[prev].VirtualAddress & ~(PAGE_SIZE - 1ULL);
                uint64_t p_pg_end   = ((uint64_t)sec_v[prev].VirtualAddress + p_span + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
                if (s_pg_start < p_pg_end && p_pg_start < s_pg_end) {
                    ExFreePoolWithTag(hdr_buf, LDR64_FAT_TAG);
                    return STATUS_INVALID_PARAMETER;
                }
            }
        }
        if (entry_rva >= va && entry_rva < va + span &&
            (sec_v[s].Characteristics & 0x20000000U) != 0U) {
            entry_in_exec = TRUE;
        }
    }
    if ((!is_dll || entry_rva != 0U) && !entry_in_exec) {
        ExFreePoolWithTag(hdr_buf, LDR64_FAT_TAG);
        return STATUS_INVALID_PARAMETER;
    }

    /* Map entire image RW+NX (page-backed from PFN; rebase via wide VA arena if relocatable) */
    uint64_t load_base = pref_base;
    st = Mm64AllocUserRegion(load_base, size_of_image, PAGE64_USER | PAGE64_RW | PAGE64_NX);
    if (!NT_SUCCESS(st)) {
        if ((coff_chars & IMAGE_FILE_RELOCS_STRIPPED) != 0U) {
            ExFreePoolWithTag(hdr_buf, LDR64_FAT_TAG);
            Hal64Puts("[LDR64] Refusing rebase of fixed-base image (RELOCS_STRIPPED) preferred=");
            Hal64PrintHex(pref_base);
            Hal64Puts("\n");
            return STATUS_INVALID_PARAMETER;
        }
        st = mm64_alloc_rebase_region(size_of_image, PAGE64_USER | PAGE64_RW | PAGE64_NX, &load_base);
        if (!NT_SUCCESS(st)) {
            ExFreePoolWithTag(hdr_buf, LDR64_FAT_TAG);
            return st;
        }
    }

    uint8_t *dst_base = (uint8_t *)(uintptr_t)load_base;
    for (ULONG i = 0U; i < size_of_headers; ++i) {
        dst_base[i] = hdr_buf[i];
    }
    /* Free header pool buffer BEFORE streaming sections or recursing into imports */
    ExFreePoolWithTag(hdr_buf, LDR64_FAT_TAG);
    hdr_buf = NULL;

    const SEC_HDR *sec = (const SEC_HDR *)(dst_base + sec_off);
    APEX_LDR_SNAPSHOT pre_snap;
    LdrSnapshotState(&pre_snap);
    NTSTATUS fail_st = STATUS_UNSUCCESSFUL;

    /* Stream each section's raw bytes directly from FAT32 into mapped user pages */
    for (uint16_t s = 0; s < num_secs; ++s) {
        ULONG vsz  = sec[s].VirtualSize;
        ULONG rsz  = sec[s].SizeOfRawData;
        ULONG copy_len = (vsz != 0U && rsz > vsz) ? vsz : rsz;
        ULONG rptr = sec[s].PointerToRawData;
        ULONG va   = sec[s].VirtualAddress;
        if (copy_len == 0U) continue;
        ULONG done = 0U;
        while (done < copy_len) {
            ULONG chunk = (copy_len - done > 16384U) ? 16384U : (copy_len - done);
            ULONG got_c = 0U;
            st = Fat32ReadFileRange(&rh, rptr + done, dst_base + va + done, chunk, &got_c);
            if (!NT_SUCCESS(st) || got_c != chunk) {
                fail_st = !NT_SUCCESS(st) ? st : STATUS_INVALID_PARAMETER;
                goto fail_rollback;
            }
            done += got_c;
        }
    }

    /* Apply bounds-checked PE32+ relocations (active when load_base != pref_base) */
    NTSTATUS rel_st = LdrApplyRelocationsEx((uintptr_t)dst_base, (SIZE_T)size_of_image, (uintptr_t)pref_base);
    if (!NT_SUCCESS(rel_st)) {
        Hal64Puts("[LDR64] Relocation failed: NTSTATUS=");
        Hal64PrintHex((uint64_t)(uint32_t)rel_st);
        Hal64Puts("\n");
        fail_st = rel_st;
        goto fail_rollback;
    }

    ULONG bound_cnt = 0U;
    NTSTATUS imp_st = LdrResolveImportsEx((uintptr_t)dst_base, (SIZE_T)size_of_image, on_demand_load_dll64, &bound_cnt);
    if (!NT_SUCCESS(imp_st)) {
        PCSTR mdll = NULL, msym = NULL;
        LdrGetLastMissingImport(&mdll, &msym);
        Hal64Puts("[LDR64] Import resolution failed: NTSTATUS=");
        Hal64PrintHex((uint64_t)(uint32_t)imp_st);
        if (mdll && mdll[0]) {
            Hal64Puts(" (");
            Hal64Puts(mdll);
            Hal64Puts("!");
            Hal64Puts((msym && msym[0]) ? msym : "?");
            Hal64Puts(")");
        }
        Hal64Puts("\n");
        fail_st = imp_st;
        goto fail_rollback;
    }
    if (bound_cnt > 0U) {
        Hal64Puts("[LDR64] Bound "); Hal64PrintDec(bound_cnt); Hal64Puts(" PE32+ IAT imports.\n");
    }

    /* Apply final strict W^X / NX per-section protections */
    st = Mm64ProtectUserRegion(load_base, size_of_headers, PAGE64_USER | PAGE64_NX);
    if (!NT_SUCCESS(st)) { fail_st = st; goto fail_rollback; }
    for (uint16_t s = 0; s < num_secs; ++s) {
        uint64_t span = pe64_section_vspan(sec[s].VirtualSize, sec[s].SizeOfRawData);
        if (span == 0ULL) continue;
        uint64_t prot = PAGE64_USER;
        if ((sec[s].Characteristics & 0x20000000U) != 0U) {
            prot = PAGE64_USER;
        } else if ((sec[s].Characteristics & 0x80000000U) != 0U) {
            prot = PAGE64_USER | PAGE64_RW | PAGE64_NX;
        } else {
            prot = PAGE64_USER | PAGE64_NX;
        }
        st = Mm64ProtectUserRegion(load_base + sec[s].VirtualAddress, (SIZE_T)span, prot);
        if (!NT_SUCCESS(st)) { fail_st = st; goto fail_rollback; }
    }

    out_info->ImageBase   = load_base;
    out_info->EntryPoint  = load_base + entry_rva;
    out_info->SizeOfImage = size_of_image;
    out_info->Subsystem   = subsystem;
    out_info->PdataRva    = pdata_rva;
    out_info->PdataSize   = pdata_sz;
    Pe64DbgRegisterModule(path, out_info);
    return STATUS_SUCCESS;

fail_rollback:
    LdrRollbackState(&pre_snap, evict_module_region64);
    Mm64FreeUserRegion(load_base, size_of_image);
    return fail_st;
}

/* Milestone 12: User VM Auto-Allocator & Runtime Dynamic DLL Loader (Ring 3 DllMain outside kernel locks) */
NTSTATUS Mm64AllocUserRegionAuto(uint64_t preferred_va, SIZE_T size, uint64_t flags, uint64_t *out_base) {
    if (!out_base || size == 0 || size > (64ULL * 1024ULL * 1024ULL)) {
        return STATUS_INVALID_PARAMETER;
    }
    if ((flags & PAGE64_RW) != 0 && (flags & PAGE64_NX) == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t aligned_sz = ((uint64_t)size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    if (aligned_sz == 0 || aligned_sz > (64ULL * 1024ULL * 1024ULL)) {
        return STATUS_INVALID_PARAMETER;
    }

    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_VmmLock64, DISPATCH_LEVEL, &ls);
    NTSTATUS res = STATUS_NO_MEMORY;

    if (preferred_va != 0) {
        if (preferred_va < 0x10000ULL || preferred_va >= MM_USER_PROBE_ADDRESS64 ||
            aligned_sz > MM_USER_PROBE_ADDRESS64 - preferred_va) {
            res = STATUS_INVALID_PARAMETER;
            goto out_unlock;
        }
        uint64_t start = preferred_va & ~(PAGE_SIZE - 1ULL);
        uint64_t end   = (preferred_va + (uint64_t)size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
        if (end <= start || end > MM_USER_PROBE_ADDRESS64) {
            res = STATUS_INVALID_PARAMETER;
            goto out_unlock;
        }
        for (uint64_t cur = start; cur < end; cur += PAGE_SIZE) {
            if (mm64_query_pte_flags_locked(cur) != 0ULL) {
                res = STATUS_CONFLICTING_ADDRESSES;
                goto out_unlock;
            }
        }
        res = mm64_alloc_user_region_locked(start, (SIZE_T)(end - start), flags);
        if (NT_SUCCESS(res)) *out_base = start;
        goto out_unlock;
    }

    {
        const uint64_t va_min = 0x0000000120000000ULL;
        const uint64_t va_max = 0x0000000140000000ULL;
        for (uint64_t cand = va_min; cand + aligned_sz <= va_max; cand += 0x10000ULL) {
            BOOLEAN free_ok = TRUE;
            for (uint64_t off = 0; off < aligned_sz; off += PAGE_SIZE) {
                if (mm64_query_pte_flags_locked(cand + off) != 0ULL) {
                    free_ok = FALSE;
                    break;
                }
            }
            if (free_ok) {
                res = mm64_alloc_user_region_locked(cand, (SIZE_T)aligned_sz, flags);
                if (NT_SUCCESS(res)) *out_base = cand;
                goto out_unlock;
            }
        }
    }

out_unlock:
    Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
    return res;
}

#define APEX_MAX_PENDING_DYN_LOADS 8U
typedef struct _APEX_PENDING_DYN_LOAD {
    BOOLEAN           InUse;
    uint32_t          TxId;
    uint64_t          OwnerTid;
    uint64_t          ImageBase;
    PAPEX_LDR_MODULE  Slot;
} APEX_PENDING_DYN_LOAD;

static APEX_PENDING_DYN_LOAD g_PendingDynLoads[APEX_MAX_PENDING_DYN_LOADS];

/* M52: In-guest Win NT Debugging Telemetry & .pdata Crash Stack-Trace Dumper */
#define APEX_DBG_MAX_MODULES64 64U
typedef struct _APEX_DBG_MODULE64 {
    BOOLEAN  InUse;
    uint64_t ImageBase;
    uint32_t SizeOfImage;
    uint64_t EntryPoint;
    uint32_t PdataRva;
    uint32_t PdataSize;
    char     Name[64];
} APEX_DBG_MODULE64;

typedef struct __attribute__((packed)) _APEX_RUNTIME_FUNCTION64 {
    uint32_t BeginAddress;
    uint32_t EndAddress;
    uint32_t UnwindData;
} APEX_RUNTIME_FUNCTION64;

static APEX_DBG_MODULE64 g_DbgModules64[APEX_DBG_MAX_MODULES64];
static BOOLEAN           g_DbgLoadTelemetry64 = FALSE;

void Pe64DbgSetLoadTelemetry(BOOLEAN enabled) {
    g_DbgLoadTelemetry64 = enabled;
}

void Pe64DbgRegisterModule(PCSTR name, const PE64_LOADED_IMAGE *img) {
    if (!img || img->ImageBase == 0ULL || img->SizeOfImage == 0U) return;
    PCSTR base_name = (name && name[0] != '\0') ? pe64_basename(name) : "unknown.pe";
    if (!base_name || base_name[0] == '\0') base_name = "unknown.pe";

    ULONG slot = APEX_DBG_MAX_MODULES64;
    for (ULONG i = 0U; i < APEX_DBG_MAX_MODULES64; ++i) {
        if (g_DbgModules64[i].InUse && g_DbgModules64[i].ImageBase == img->ImageBase) {
            slot = i;
            break;
        }
        if (!g_DbgModules64[i].InUse && slot == APEX_DBG_MAX_MODULES64) {
            slot = i;
        }
    }
    if (slot == APEX_DBG_MAX_MODULES64) slot = APEX_DBG_MAX_MODULES64 - 1U;

    APEX_DBG_MODULE64 *m = &g_DbgModules64[slot];
    m->InUse       = TRUE;
    m->ImageBase   = img->ImageBase;
    m->SizeOfImage = img->SizeOfImage;
    m->EntryPoint  = img->EntryPoint;
    m->PdataRva    = img->PdataRva;
    m->PdataSize   = img->PdataSize;
    SIZE_T ni = 0U;
    for (; base_name[ni] != '\0' && ni + 1U < sizeof(m->Name); ++ni) {
        m->Name[ni] = base_name[ni];
    }
    m->Name[ni] = '\0';

    if (g_DbgLoadTelemetry64) {
        Hal64Puts("[DBG_LOAD] module="); Hal64Puts(m->Name);
        Hal64Puts(" base=");  Hal64PrintHex(m->ImageBase);
        Hal64Puts(" size=");  Hal64PrintHex((uint64_t)m->SizeOfImage);
        Hal64Puts(" entry="); Hal64PrintHex(m->EntryPoint);
        Hal64Puts(" pdata="); Hal64PrintHex((uint64_t)m->PdataRva);
        Hal64Puts(":");       Hal64PrintHex((uint64_t)m->PdataSize);
        Hal64Puts("\n");
    }
}

static BOOLEAN dbg64_read_user_bytes(uint64_t va, void *dst, SIZE_T len) {
    if (!dst || len == 0U) return FALSE;
    if (va < 0x10000ULL || va >= MM_USER_PROBE_ADDRESS64 ||
        len > (SIZE_T)(MM_USER_PROBE_ADDRESS64 - va)) {
        return FALSE;
    }
    uint8_t *out = (uint8_t *)dst;
    SIZE_T copied = 0U;
    while (copied < len) {
        uint64_t cur = va + (uint64_t)copied;
        uint64_t phys = 0ULL, flags = 0ULL;
        if (!Mm64TranslateVaToPhys(cur, &phys, &flags)) return FALSE;
        if ((flags & (PAGE64_PRESENT | PAGE64_USER)) != (PAGE64_PRESENT | PAGE64_USER)) {
            return FALSE;
        }
        SIZE_T page_off = (SIZE_T)(cur & (PAGE_SIZE - 1ULL));
        SIZE_T chunk = (SIZE_T)PAGE_SIZE - page_off;
        if (chunk > len - copied) chunk = len - copied;
        const uint8_t *src = (const uint8_t *)phys_to_virt(phys);
        for (SIZE_T i = 0U; i < chunk; ++i) {
            out[copied + i] = src[i];
        }
        copied += chunk;
    }
    return TRUE;
}

static const APEX_DBG_MODULE64 *dbg64_find_module(uint64_t addr) {
    for (ULONG i = 0U; i < APEX_DBG_MAX_MODULES64; ++i) {
        const APEX_DBG_MODULE64 *m = &g_DbgModules64[i];
        if (!m->InUse) continue;
        if (addr >= m->ImageBase && addr < m->ImageBase + (uint64_t)m->SizeOfImage) {
            return m;
        }
    }
    return NULL;
}

static BOOLEAN dbg64_lookup_pdata(const APEX_DBG_MODULE64 *m, uint64_t addr,
                                  uint32_t *out_begin, uint32_t *out_end) {
    if (!m || m->PdataRva == 0U || m->PdataSize < sizeof(APEX_RUNTIME_FUNCTION64)) return FALSE;
    uint32_t count = m->PdataSize / (uint32_t)sizeof(APEX_RUNTIME_FUNCTION64);
    if (count == 0U) return FALSE;
    if (count > 65536U) count = 65536U;
    uint32_t rva = (uint32_t)(addr - m->ImageBase);

    uint32_t lo = 0U, hi = count;
    while (lo < hi) {
        uint32_t mid = lo + ((hi - lo) >> 1U);
        APEX_RUNTIME_FUNCTION64 rf;
        uint64_t entry_va = m->ImageBase + (uint64_t)m->PdataRva +
                            (uint64_t)mid * (uint64_t)sizeof(APEX_RUNTIME_FUNCTION64);
        if (!dbg64_read_user_bytes(entry_va, &rf, sizeof(rf))) return FALSE;
        if (rva < rf.BeginAddress) {
            hi = mid;
        } else if (rva >= rf.EndAddress) {
            lo = mid + 1U;
        } else {
            if (out_begin) *out_begin = rf.BeginAddress;
            if (out_end)   *out_end   = rf.EndAddress;
            return TRUE;
        }
    }
    return FALSE;
}

static void dbg64_print_frame(uint32_t idx, uint64_t addr) {
    Hal64Puts("[DBG_FRAME] #"); Hal64PrintDec((uint64_t)idx);
    Hal64Puts(" "); Hal64PrintHex(addr);
    const APEX_DBG_MODULE64 *m = dbg64_find_module(addr);
    if (m) {
        Hal64Puts(" "); Hal64Puts(m->Name);
        Hal64Puts("+"); Hal64PrintHex(addr - m->ImageBase);
        uint32_t fn_beg = 0U, fn_end = 0U;
        if (dbg64_lookup_pdata(m, addr, &fn_beg, &fn_end)) {
            Hal64Puts(" [pdata "); Hal64PrintHex((uint64_t)fn_beg);
            Hal64Puts("..");       Hal64PrintHex((uint64_t)fn_end);
            Hal64Puts("]");
        }
    } else {
        Hal64Puts(" <unknown>");
    }
    Hal64Puts("\n");
}

void Pe64DbgDumpCrashBacktrace(uint64_t vector, uint64_t err_code,
                               uint64_t rip, uint64_t rsp,
                               uint64_t rbp, uint64_t cr2) {
    Hal64Puts("[DBG_CRASH] vec="); Hal64PrintHex(vector);
    Hal64Puts(" err="); Hal64PrintHex(err_code);
    Hal64Puts(" rip="); Hal64PrintHex(rip);
    Hal64Puts(" rsp="); Hal64PrintHex(rsp);
    Hal64Puts(" rbp="); Hal64PrintHex(rbp);
    Hal64Puts(" cr2="); Hal64PrintHex(cr2);
    Hal64Puts("\n");

    dbg64_print_frame(0U, rip);

    uint64_t cur_rbp = rbp;
    for (uint32_t depth = 1U; depth < 8U; ++depth) {
        if (cur_rbp < 0x10000ULL || (cur_rbp & 7ULL) != 0ULL ||
            cur_rbp >= MM_USER_PROBE_ADDRESS64 - 16ULL) {
            break;
        }
        uint64_t pair[2];
        if (!dbg64_read_user_bytes(cur_rbp, pair, sizeof(pair))) break;
        uint64_t next_rbp = pair[0];
        uint64_t ret_rip  = pair[1];
        if (ret_rip < 0x10000ULL || ret_rip >= MM_USER_PROBE_ADDRESS64) break;
        dbg64_print_frame(depth, ret_rip);
        if (next_rbp <= cur_rbp || (next_rbp - cur_rbp) > 0x100000ULL) break;
        cur_rbp = next_rbp;
    }
}

void Pe64ResetDynamicLoadState(void) {
    g_Pe64SearchDir[0] = '\0';
    g_NextLdrTxId64   = 0U;
    g_ActiveLdrTxId64 = 0U;
    for (ULONG i = 0; i < APEX_MAX_PENDING_DYN_LOADS; ++i) {
        g_PendingDynLoads[i].InUse     = FALSE;
        g_PendingDynLoads[i].TxId      = 0U;
        g_PendingDynLoads[i].OwnerTid  = 0ULL;
        g_PendingDynLoads[i].ImageBase = 0;
        g_PendingDynLoads[i].Slot      = NULL;
    }
    for (ULONG i = 0U; i < APEX_DBG_MAX_MODULES64; ++i) {
        g_DbgModules64[i].InUse       = FALSE;
        g_DbgModules64[i].ImageBase   = 0ULL;
        g_DbgModules64[i].SizeOfImage = 0U;
        g_DbgModules64[i].EntryPoint  = 0ULL;
        g_DbgModules64[i].PdataRva    = 0U;
        g_DbgModules64[i].PdataSize   = 0U;
        g_DbgModules64[i].Name[0]     = '\0';
    }
}

static int ieq_ascii64(PCSTR a, PCSTR b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + ('a' - 'A'));
        if (ca != cb) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static NTSTATUS pe64_dynamic_load_dll_locked(PCSTR dll_name, APEX_LDR64_LOAD_INFO *out_info) {
    if (!dll_name || dll_name[0] == '\0' || !out_info) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t cur_tid = Ke64GetCurrentUserTid();
    PCSTR resolved = LdrResolveApiSet(dll_name);
    PCSTR mod_key  = pe64_basename(resolved);
    if (mod_key[0] == '\0') mod_key = resolved;

    /* Milestone 17/v0.2.34: distinguish cross-thread unload wait vs same-thread recursion */
    PAPEX_LDR_MODULE unloading = LdrFindUnloadingModuleByName(mod_key);
    if (unloading) {
        if (unloading->OwnerTid == cur_tid) {
            return STATUS_DLL_INIT_FAILED;
        }
        return STATUS_PENDING;
    }

    /* Milestone 17: distinguish cross-thread concurrent load (wait) vs same-thread cycle (fail) */
    PAPEX_LDR_MODULE in_prog = LdrFindLoadingModuleByName(mod_key);
    if (in_prog) {
        if (in_prog->OwnerTid == cur_tid) {
            return STATUS_DLL_INIT_FAILED;
        }
        return STATUS_PENDING;
    }

    PAPEX_LDR_MODULE existing = LdrFindModuleByName(mod_key);
    if (existing) {
        existing->RefCount++;
        out_info->ImageBase    = (uint64_t)existing->ImageBase;
        out_info->EntryPoint   = (uint64_t)existing->EntryPoint;
        out_info->SizeOfImage  = existing->SizeOfImage;
        out_info->NeedsDllMain = 0U;
        return STATUS_SUCCESS;
    }

    ULONG pend_idx = APEX_MAX_PENDING_DYN_LOADS;
    for (ULONG i = 0; i < APEX_MAX_PENDING_DYN_LOADS; ++i) {
        if (!g_PendingDynLoads[i].InUse) {
            pend_idx = i;
            break;
        }
    }
    if (pend_idx == APEX_MAX_PENDING_DYN_LOADS) {
        return STATUS_NO_MEMORY;
    }

    uint32_t tx_id = ++g_NextLdrTxId64;
    if (tx_id == 0U) tx_id = ++g_NextLdrTxId64;
    g_ActiveLdrTxId64 = tx_id;

    PAPEX_LDR_MODULE loading_slot = NULL;
    NTSTATUS st = LdrBeginModuleLoad(mod_key, &loading_slot);
    if (!NT_SUCCESS(st)) {
        g_ActiveLdrTxId64 = 0U;
        return st;
    }
    loading_slot->OwnerTid = cur_tid;
    loading_slot->TxId     = tx_id;

    char path[320];
    pe64_resolve_dll_disk_path(resolved, path);

    ULONG attr_chk = 0U;
    if (!NT_SUCCESS(Fat32GetAttributes(path, &attr_chk, NULL)) ||
        (attr_chk & FAT32_ATTR_DIRECTORY) != 0U) {
        LdrRollbackTransaction(tx_id, evict_module_region64);
        g_ActiveLdrTxId64 = 0U;
        return STATUS_DLL_NOT_FOUND;
    }

    PE64_LOADED_IMAGE dll_img;
    st = Pe64LoadImageFromFile(path, &dll_img, NULL);
    if (!NT_SUCCESS(st)) {
        LdrRollbackTransaction(tx_id, evict_module_region64);
        g_ActiveLdrTxId64 = 0U;
        return st;
    }
    g_ActiveLdrTxId64 = 0U;

    if (dll_img.EntryPoint != 0) {
        st = LdrStageLoadingModule(loading_slot,
                                   (uintptr_t)dll_img.ImageBase,
                                   (uintptr_t)dll_img.EntryPoint,
                                   dll_img.SizeOfImage,
                                   TRUE);
        if (!NT_SUCCESS(st)) {
            Mm64FreeUserRegion(dll_img.ImageBase, dll_img.SizeOfImage);
            LdrRollbackTransaction(tx_id, evict_module_region64);
            return st;
        }
        g_PendingDynLoads[pend_idx].InUse     = TRUE;
        g_PendingDynLoads[pend_idx].TxId      = tx_id;
        g_PendingDynLoads[pend_idx].OwnerTid  = cur_tid;
        g_PendingDynLoads[pend_idx].ImageBase = dll_img.ImageBase;
        g_PendingDynLoads[pend_idx].Slot      = loading_slot;
        out_info->ImageBase    = dll_img.ImageBase;
        out_info->EntryPoint   = dll_img.EntryPoint;
        out_info->SizeOfImage  = dll_img.SizeOfImage;
        out_info->NeedsDllMain = 1U;
        return STATUS_SUCCESS;
    }

    st = LdrCommitModuleLoad(loading_slot,
                             (uintptr_t)dll_img.ImageBase,
                             0,
                             dll_img.SizeOfImage,
                             TRUE);
    if (!NT_SUCCESS(st)) {
        Mm64FreeUserRegion(dll_img.ImageBase, dll_img.SizeOfImage);
        LdrRollbackTransaction(tx_id, evict_module_region64);
        return st;
    }
    out_info->ImageBase    = dll_img.ImageBase;
    out_info->EntryPoint   = 0ULL;
    out_info->SizeOfImage  = dll_img.SizeOfImage;
    out_info->NeedsDllMain = 0U;
    return STATUS_SUCCESS;
}

static NTSTATUS pe64_dynamic_finish_load_dll_locked(uint64_t image_base, BOOLEAN init_ok) {
    if (image_base == 0) return STATUS_INVALID_PARAMETER;
    for (ULONG i = 0; i < APEX_MAX_PENDING_DYN_LOADS; ++i) {
        if (g_PendingDynLoads[i].InUse && g_PendingDynLoads[i].ImageBase == image_base) {
            PAPEX_LDR_MODULE slot = g_PendingDynLoads[i].Slot;
            uint32_t tx_id        = g_PendingDynLoads[i].TxId;
            g_PendingDynLoads[i].InUse     = FALSE;
            g_PendingDynLoads[i].TxId      = 0U;
            g_PendingDynLoads[i].OwnerTid  = 0ULL;
            g_PendingDynLoads[i].ImageBase = 0;
            g_PendingDynLoads[i].Slot      = NULL;
            if (init_ok) {
                return LdrFinalizeModuleLoad(slot, TRUE, NULL);
            }
            /* Milestone 17: per-transaction rollback leaves unrelated concurrent loads intact */
            LdrRollbackTransaction(tx_id, evict_module_region64);
            return STATUS_DLL_INIT_FAILED;
        }
    }
    return STATUS_INVALID_PARAMETER;
}

static NTSTATUS pe64_dynamic_get_proc_address_locked(uint64_t image_base, BOOLEAN is_ordinal, uint16_t ordinal, PCSTR proc_name, uint64_t *out_va) {
    if (image_base == 0 || !out_va) return STATUS_INVALID_PARAMETER;
    PAPEX_LDR_MODULE mod = LdrFindModuleByBase((uintptr_t)image_base);
    if (!mod) {
        PAPEX_LDR_MODULE loading = LdrFindLoadingModuleByBase((uintptr_t)image_base);
        if (loading && loading->OwnerTid == Ke64GetCurrentUserTid()) {
            mod = loading;
        }
    }
    /* Modules in UNLOADING or FREE state (or LOADING by another thread) are rejected */
    if (!mod) return STATUS_INVALID_HANDLE;

    uintptr_t va = 0;
    NTSTATUS st;
    if (is_ordinal) {
        st = LdrGetExportByOrdinalEx(mod->ImageBase, (SIZE_T)mod->SizeOfImage, ordinal, &va);
    } else {
        if (!proc_name || proc_name[0] == '\0') return STATUS_INVALID_PARAMETER;
        st = LdrGetExportByNameEx(mod->ImageBase, (SIZE_T)mod->SizeOfImage, proc_name, &va);
    }
    if (!NT_SUCCESS(st)) return STATUS_PROCEDURE_NOT_FOUND;
    *out_va = (uint64_t)va;
    return STATUS_SUCCESS;
}

static NTSTATUS pe64_dynamic_unload_dll_locked(uint64_t image_base, BOOLEAN finalize, uint64_t *out_detach_ep) {
    if (image_base == 0) return STATUS_INVALID_HANDLE;

    if (!finalize) {
        if (!out_detach_ep) return STATUS_INVALID_PARAMETER;
        PAPEX_LDR_MODULE mod = LdrFindModuleByBase((uintptr_t)image_base);
        if (!mod) return STATUS_INVALID_HANDLE;
        if (mod->RefCount > 1U) {
            mod->RefCount--;
            *out_detach_ep = 0ULL;
            return STATUS_SUCCESS;
        }
        /* Keep core kernel32.dll pinned while active FreeLibrary returns */
        if (ieq_ascii64(mod->Name, "kernel32.dll")) {
            *out_detach_ep = 0ULL;
            return STATUS_SUCCESS;
        }
        uint64_t ep = (mod->EntryPoint != 0) ? (uint64_t)mod->EntryPoint : 1ULL;
        NTSTATUS ust = LdrBeginModuleUnload(mod);
        if (!NT_SUCCESS(ust)) return ust;
        mod->OwnerTid = Ke64GetCurrentUserTid();
        *out_detach_ep = ep;
        return STATUS_SUCCESS;
    }

    PAPEX_LDR_MODULE umod = LdrFindUnloadingModuleByBase((uintptr_t)image_base);
    if (!umod) return STATUS_INVALID_HANDLE;
    return LdrFinalizeModuleUnload(umod, evict_module_region64);
}

/* Phase 13D: amd64 Guarded Page Allocations (right-aligned against trailing non-present guard page) */
#define MM64_GUARDED_VA_BASE   0xFFFFA00000000000ULL
#define MM64_MAX_GUARDED_SLOTS 16U

typedef struct _MM64_GUARDED_SLOT {
    BOOLEAN  InUse;
    uint64_t BaseVa;
    uint64_t DataPages;
    PVOID    ReturnedPtr;
} MM64_GUARDED_SLOT;

static MM64_GUARDED_SLOT g_GuardedSlots64[MM64_MAX_GUARDED_SLOTS];
static uint64_t          g_NextGuardedVa64 = MM64_GUARDED_VA_BASE;

static void mm64_unmap_page(uint64_t va) {
    uint64_t *pml4 = (uint64_t *)phys_to_virt(read_cr3_64());
    uint64_t pml4_i = (va >> 39) & 0x1FFULL;
    uint64_t pdpt_i = (va >> 30) & 0x1FFULL;
    uint64_t pd_i   = (va >> 21) & 0x1FFULL;
    uint64_t pt_i   = (va >> 12) & 0x1FFULL;
    if ((pml4[pml4_i] & 1ULL) == 0) return;
    uint64_t *pdpt = (uint64_t *)phys_to_virt(pml4[pml4_i] & ~0xFFFULL);
    if ((pdpt[pdpt_i] & 1ULL) == 0 || (pdpt[pdpt_i] & 0x80ULL) != 0) return;
    uint64_t *pd   = (uint64_t *)phys_to_virt(pdpt[pdpt_i] & ~0xFFFULL);
    if ((pd[pd_i] & 1ULL) == 0 || (pd[pd_i] & 0x80ULL) != 0) return;
    uint64_t *pt   = (uint64_t *)phys_to_virt(pd[pd_i] & 0x000FFFFFFFFFF000ULL);
    if ((pt[pt_i] & 1ULL) != 0) {
        uint64_t phys = pt[pt_i] & 0x000FFFFFFFFFF000ULL;
        pt[pt_i] = 0ULL;
        invlpg64(va);
        Mm64FreePhysPage(phys);
    }
}

PVOID MmAllocateGuarded(SIZE_T size) {
    if (size == 0 || size > (64U * 1024U)) return NULL;
    ULONG slot_idx = MM64_MAX_GUARDED_SLOTS;
    for (ULONG i = 0; i < MM64_MAX_GUARDED_SLOTS; ++i) {
        if (!g_GuardedSlots64[i].InUse) { slot_idx = i; break; }
    }
    if (slot_idx == MM64_MAX_GUARDED_SLOTS) return NULL;

    uint64_t data_pages = (uint64_t)((size + PAGE_SIZE - 1U) >> PAGE_SHIFT);
    uint64_t base_va    = g_NextGuardedVa64;
    uint64_t guard_va   = base_va + (data_pages << PAGE_SHIFT);
    g_NextGuardedVa64   = guard_va + PAGE_SIZE;

    for (uint64_t p = 0; p < data_pages; ++p) {
        uint64_t phys = Mm64AllocPhysPage();
        if (phys == 0) {
            for (uint64_t u = 0; u < p; ++u) mm64_unmap_page(base_va + (u << PAGE_SHIFT));
            return NULL;
        }
        if (!NT_SUCCESS(Mm64MapPage(base_va + (p << PAGE_SHIFT), phys, PAGE64_RW | PAGE64_NX))) {
            Mm64FreePhysPage(phys);
            for (uint64_t u = 0; u < p; ++u) mm64_unmap_page(base_va + (u << PAGE_SHIFT));
            return NULL;
        }
    }

    mm64_unmap_page(guard_va);

    PVOID ret_ptr = (PVOID)(uintptr_t)(guard_va - (uint64_t)size);
    g_GuardedSlots64[slot_idx].InUse       = TRUE;
    g_GuardedSlots64[slot_idx].BaseVa      = base_va;
    g_GuardedSlots64[slot_idx].DataPages   = data_pages;
    g_GuardedSlots64[slot_idx].ReturnedPtr = ret_ptr;
    return ret_ptr;
}

void MmFreeGuarded(PVOID ptr) {
    if (!ptr) return;
    for (ULONG i = 0; i < MM64_MAX_GUARDED_SLOTS; ++i) {
        if (g_GuardedSlots64[i].InUse && g_GuardedSlots64[i].ReturnedPtr == ptr) {
            for (uint64_t p = 0; p < g_GuardedSlots64[i].DataPages; ++p) {
                mm64_unmap_page(g_GuardedSlots64[i].BaseVa + (p << PAGE_SHIFT));
            }
            g_GuardedSlots64[i].InUse = FALSE;
            return;
        }
    }
}

NTSTATUS Pe64DynamicLoadDll(PCSTR dll_name, APEX_LDR64_LOAD_INFO *out_info) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_LdrLock64, DISPATCH_LEVEL, &ls);
    NTSTATUS st = pe64_dynamic_load_dll_locked(dll_name, out_info);
    Ke64ReleaseSpinLockIrqRestore(&g_LdrLock64, &ls);
    return st;
}

NTSTATUS Pe64DynamicFinishLoadDll(uint64_t image_base, BOOLEAN init_ok) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_LdrLock64, DISPATCH_LEVEL, &ls);
    NTSTATUS st = pe64_dynamic_finish_load_dll_locked(image_base, init_ok);
    Ke64ReleaseSpinLockIrqRestore(&g_LdrLock64, &ls);
    return st;
}

NTSTATUS Pe64DynamicGetProcAddress(uint64_t image_base, BOOLEAN is_ordinal, uint16_t ordinal, PCSTR proc_name, uint64_t *out_va) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_LdrLock64, DISPATCH_LEVEL, &ls);
    NTSTATUS st = pe64_dynamic_get_proc_address_locked(image_base, is_ordinal, ordinal, proc_name, out_va);
    Ke64ReleaseSpinLockIrqRestore(&g_LdrLock64, &ls);
    return st;
}

NTSTATUS Pe64DynamicUnloadDll(uint64_t image_base, BOOLEAN finalize, uint64_t *out_detach_ep) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_LdrLock64, DISPATCH_LEVEL, &ls);
    NTSTATUS st = pe64_dynamic_unload_dll_locked(image_base, finalize, out_detach_ep);
    Ke64ReleaseSpinLockIrqRestore(&g_LdrLock64, &ls);
    return st;
}


/* ============================================================================
 * Milestone 32: VA->Phys Translation, Page Unmap & Contiguous DMA Allocator
 * ============================================================================ */
BOOLEAN Mm64TranslateVaToPhys(uint64_t va, uint64_t *out_phys, uint64_t *out_flags) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_VmmLock64, DISPATCH_LEVEL, &ls);
    uint64_t *pml4 = (uint64_t *)phys_to_virt(read_cr3_64());
    uint64_t pml4e = pml4[(va >> 39) & 0x1FFU];
    if (!(pml4e & PAGE64_PRESENT)) {
        Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
        return FALSE;
    }
    uint64_t *pdpt = (uint64_t *)phys_to_virt(pml4e & 0x000FFFFFFFFFF000ULL);
    uint64_t pdpte = pdpt[(va >> 30) & 0x1FFU];
    if (!(pdpte & PAGE64_PRESENT)) {
        Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
        return FALSE;
    }
    if (pdpte & 0x80ULL) { /* 1 GiB page */
        if (out_phys)  *out_phys  = (pdpte & 0x000FFFFFC0000000ULL) | (va & 0x3FFFFFFFULL);
        if (out_flags) *out_flags = pdpte & ~0x000FFFFFFFFFF000ULL;
        Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
        return TRUE;
    }
    uint64_t *pd = (uint64_t *)phys_to_virt(pdpte & 0x000FFFFFFFFFF000ULL);
    uint64_t pde = pd[(va >> 21) & 0x1FFU];
    if (!(pde & PAGE64_PRESENT)) {
        Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
        return FALSE;
    }
    if (pde & 0x80ULL) { /* 2 MiB page */
        if (out_phys)  *out_phys  = (pde & 0x000FFFFFFFE00000ULL) | (va & 0x1FFFFFULL);
        if (out_flags) *out_flags = pde & ~0x000FFFFFFFFFF000ULL;
        Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
        return TRUE;
    }
    uint64_t *pt = (uint64_t *)phys_to_virt(pde & 0x000FFFFFFFFFF000ULL);
    uint64_t pte = pt[(va >> 12) & 0x1FFU];
    if (!(pte & PAGE64_PRESENT)) {
        Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
        return FALSE;
    }
    if (out_phys)  *out_phys  = (pte & 0x000FFFFFFFFFF000ULL) | (va & 0xFFFULL);
    if (out_flags) *out_flags = pte & ~0x000FFFFFFFFFF000ULL;
    Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
    return TRUE;
}

void Mm64UnmapPage(uint64_t va) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_VmmLock64, DISPATCH_LEVEL, &ls);
    uint64_t *pml4 = (uint64_t *)phys_to_virt(read_cr3_64());
    uint64_t pml4e = pml4[(va >> 39) & 0x1FFU];
    if (pml4e & PAGE64_PRESENT) {
        uint64_t *pdpt = (uint64_t *)phys_to_virt(pml4e & 0x000FFFFFFFFFF000ULL);
        uint64_t pdpte = pdpt[(va >> 30) & 0x1FFU];
        if ((pdpte & PAGE64_PRESENT) && !(pdpte & 0x80ULL)) {
            uint64_t *pd = (uint64_t *)phys_to_virt(pdpte & 0x000FFFFFFFFFF000ULL);
            uint64_t pde = pd[(va >> 21) & 0x1FFU];
            if ((pde & PAGE64_PRESENT) && !(pde & 0x80ULL)) {
                uint64_t *pt = (uint64_t *)phys_to_virt(pde & 0x000FFFFFFFFFF000ULL);
                pt[(va >> 12) & 0x1FFU] = 0ULL;
                invlpg64(va);
            }
        }
    }
    Ke64ReleaseSpinLockIrqRestore(&g_VmmLock64, &ls);
}

uint64_t Mm64AllocContiguousPhys(ULONG page_count, uint64_t max_phys, uint64_t boundary) {
    if (page_count == 0 || page_count > 256U) return 0ULL;
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PfnLock64, DISPATCH_LEVEL, &ls);
    uint64_t limit = g_MaxPhysRam;
    if (max_phys > 0ULL && max_phys < limit) {
        limit = (max_phys + 1ULL) & ~((uint64_t)PAGE_SIZE - 1ULL);
    }
    uint64_t span = ((uint64_t)page_count) << PAGE_SHIFT;
    /* Align g_NextFreePhys to boundary if needed so run does not cross boundary */
    uint64_t cand = g_NextFreePhys;
    if (boundary > PAGE_SIZE && ((boundary & (boundary - 1ULL)) == 0ULL)) {
        uint64_t bmask = ~(boundary - 1ULL);
        if ((cand & bmask) != ((cand + span - 1ULL) & bmask)) {
            cand = (cand + boundary - 1ULL) & bmask;
        }
    }
    if (cand + span > limit || cand + span > g_MaxPhysRam) {
        Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
        return 0ULL;
    }
    /* Ensure every page in [cand, cand+span) is currently free */
    for (ULONG i = 0; i < page_count; ++i) {
        if (phys_bmp_test(cand + ((uint64_t)i << PAGE_SHIFT))) {
            Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
            return 0ULL;
        }
    }
    g_NextFreePhys = cand + span;
    for (ULONG i = 0; i < page_count; ++i) {
        uint64_t p = cand + ((uint64_t)i << PAGE_SHIFT);
        phys_bmp_set(p);
        g_PagesAllocated++;
        uint8_t *vp = (uint8_t *)phys_to_virt(p);
        for (SIZE_T j = 0; j < PAGE_SIZE; ++j) vp[j] = 0;
    }
    Ke64ReleaseSpinLockIrqRestore(&g_PfnLock64, &ls);
    return cand;
}

void Mm64FreeContiguousPhys(uint64_t phys, ULONG page_count) {
    for (ULONG i = 0; i < page_count; ++i) {
        Mm64FreePhysPage(phys + ((uint64_t)i << PAGE_SHIFT));
    }
}
