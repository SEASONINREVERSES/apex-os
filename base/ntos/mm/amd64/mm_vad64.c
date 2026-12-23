/* ============================================================================
 * Apex OS Milestone 65 (v0.5.3 NT Fundamentals — WO-M65)
 * Per-Process VAD Manager, Demand-Zero VirtualAlloc, Guard-Page Thread Stacks,
 * Commit Charge vs. Working Set/Private Bytes, and Kernel Section Objects.
 *
 * Compiles both in-kernel (amd64) and on host (-DAPEX_HOST_BUILD).
 * ============================================================================ */
#include "apex_mm65.h"

#ifndef APEX_HOST_BUILD
#include "arch/amd64/apex_arch64.h"
#include "apex_ke.h"
#else
#include <stdlib.h>
#include <string.h>
#ifndef PAGE_SIZE
#define PAGE_SIZE  4096ULL
#endif
#ifndef PAGE_SHIFT
#define PAGE_SHIFT 12U
#endif
#define PAGE64_PRESENT 0x0000000000000001ULL
#define PAGE64_RW      0x0000000000000002ULL
#define PAGE64_USER    0x0000000000000004ULL
#define PAGE64_NX      0x8000000000000000ULL
#endif

#define MM65_MAX_SPACES          16U
#define MM65_MAX_VADS_PER_SPACE  128U
#define MM65_SECT_POOL_TAG       0x54434553U /* 'SECT' */
#define MM65_INVALID_SECTION     0xFFFFFFFFU

typedef struct _MM65_VAD {
    BOOLEAN  InUse;
    uint32_t State;          /* MM65_MEM_RESERVE or MM65_MEM_COMMIT */
    uint32_t Protect;        /* MM65_PAGE_* (may include MM65_PAGE_GUARD) */
    uint32_t AllocProtect;
    uint32_t Type;           /* MM65_MEM_PRIVATE / MAPPED / IMAGE */
    uint32_t Flags;          /* MM65_VAD_FLAG_STACK / COW */
    uint32_t SectionId;      /* MM65_INVALID_SECTION if private */
    uint64_t AllocationBase;
    uint64_t StartVa;
    uint64_t EndVa;
    uint64_t GuardVa;        /* For stack VADs: current auto-grow guard page VA */
    uint64_t TebVa;          /* For stack VADs: thread TEB VA for StackLimit update */
    uint64_t SectionOffset;  /* Byte offset within section */
    uint64_t ResidentPages;  /* Pages currently mapped into PTEs */
} MM65_VAD;

typedef struct _MM65_SPACE {
    BOOLEAN  InUse;
    uint64_t Cr3Phys;
    uint64_t WorkingSetPages;
    uint64_t PrivateCommitPages;
    MM65_VAD Vads[MM65_MAX_VADS_PER_SPACE];
} MM65_SPACE;

typedef struct _MM65_SECTION {
    BOOLEAN  InUse;
    uint32_t Protect;
    uint32_t Flags;              /* MM65_SEC_IMAGE / MM65_SEC_COMMIT */
    uint32_t HandleRefCount;
    uint32_t ActiveViews;
    uint64_t MaxSize;
    uint64_t PageCount;
    uint64_t DataSectionObject;  /* Non-zero when data section active */
    uint64_t SharedCacheMap;     /* Non-zero when file-backed cache active */
    uint64_t ImageSectionObject; /* Non-zero when image section active */
    uint64_t *PhysPages;         /* Array of PageCount physical frame addresses */
    char     Name[MM65_SECTION_NAME_LEN];
    char     FilePath[MM65_SECTION_PATH_LEN];
} MM65_SECTION;

static MM65_SPACE   g_Spaces[MM65_MAX_SPACES];
static MM65_SECTION g_Sections[MM65_MAX_SECTIONS];
static BOOLEAN      g_Mm65Init = FALSE;

static uint64_t g_CommitChargePages = 0ULL;
static uint64_t g_CommitLimitPages  = 65536ULL; /* Default 256 MiB */
static uint64_t g_DemandZeroFaults  = 0ULL;
static uint64_t g_GuardPageFaults   = 0ULL;
static uint64_t g_CowFaults         = 0ULL;

#ifndef APEX_HOST_BUILD
static KSPIN_LOCK64 g_Mm65Lock = { 0U, 0U };
#define MM65_LOCK_DECLARE()   KLOCK_STATE64 _mm65_ls
#define MM65_LOCK()           Ke64AcquireSpinLockIrqSave(&g_Mm65Lock, DISPATCH_LEVEL, &_mm65_ls)
#define MM65_UNLOCK()         Ke64ReleaseSpinLockIrqRestore(&g_Mm65Lock, &_mm65_ls)

static inline void *mm65_phys_to_virt(uint64_t phys) {
    return (void *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + phys);
}

/* Kernel page-table helpers exported by vmm64.c */
extern NTSTATUS Mm64MapPageInSpace(uint64_t cr3_phys, uint64_t va, uint64_t phys, uint64_t flags);
extern BOOLEAN  Mm64QueryPageInSpace(uint64_t cr3_phys, uint64_t va, uint64_t *out_phys, uint64_t *out_flags);
extern uint64_t Mm64UnmapPageInSpaceKeepPhys(uint64_t cr3_phys, uint64_t va);
#else
#define MM65_LOCK_DECLARE()   ((void)0)
#define MM65_LOCK()           ((void)0)
#define MM65_UNLOCK()         ((void)0)

/* Host mock page table & PFN simulator for ASan/UBSan testing */
#define HOST_MAX_MOCK_PTES 4096U
typedef struct _HOST_MOCK_PTE {
    BOOLEAN  InUse;
    uint64_t Cr3;
    uint64_t Va;
    uint64_t Phys;
    uint64_t Flags;
} HOST_MOCK_PTE;

static HOST_MOCK_PTE g_HostPtes[HOST_MAX_MOCK_PTES];
static uint64_t      g_HostActivePages = 0ULL;
static uint64_t      g_HostStandbyPages = 0ULL;
static uint64_t      g_HostZeroedPages = 1024ULL;
static uint64_t      g_HostTotalPages = 32768ULL;

static inline void *mm65_phys_to_virt(uint64_t phys) {
    return (void *)(uintptr_t)phys;
}

uint64_t Mm64AllocZeroedPhysPage(void) {
    void *p = calloc(1, 4096);
    if (!p) return 0ULL;
    g_HostActivePages++;
    if (g_HostZeroedPages > 0ULL) g_HostZeroedPages--;
    return (uint64_t)(uintptr_t)p;
}

void Mm64FreePhysPageToStandby(uint64_t phys) {
    if (!phys) return;
    free((void *)(uintptr_t)phys);
    if (g_HostActivePages > 0ULL) g_HostActivePages--;
    g_HostStandbyPages++;
}

void Mm64GetPfnStats(APEX_MM_PFN_STATS *out) {
    if (!out) return;
    out->TotalPages       = g_HostTotalPages;
    out->FreePages        = (g_HostTotalPages > g_HostActivePages + g_HostZeroedPages + g_HostStandbyPages)
                            ? (g_HostTotalPages - g_HostActivePages - g_HostZeroedPages - g_HostStandbyPages) : 0ULL;
    out->ZeroedPages      = g_HostZeroedPages;
    out->ActivePages      = g_HostActivePages;
    out->StandbyPages     = g_HostStandbyPages;
    out->AllocatedTotal   = g_HostActivePages + g_HostStandbyPages;
    out->FreedTotal       = g_HostStandbyPages;
    out->StandbyReclaimed = 0ULL;
}

static NTSTATUS Mm64MapPageInSpace(uint64_t cr3_phys, uint64_t va, uint64_t phys, uint64_t flags) {
    va &= ~(PAGE_SIZE - 1ULL);
    for (uint32_t i = 0U; i < HOST_MAX_MOCK_PTES; ++i) {
        if (g_HostPtes[i].InUse && g_HostPtes[i].Cr3 == cr3_phys && g_HostPtes[i].Va == va) {
            /* Match kernel vmm64.c: reject overwriting an already-present PTE */
            return STATUS_INVALID_PARAMETER;
        }
    }
    for (uint32_t i = 0U; i < HOST_MAX_MOCK_PTES; ++i) {
        if (!g_HostPtes[i].InUse) {
            g_HostPtes[i].InUse = TRUE;
            g_HostPtes[i].Cr3   = cr3_phys;
            g_HostPtes[i].Va    = va;
            g_HostPtes[i].Phys  = phys;
            g_HostPtes[i].Flags = flags;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

static BOOLEAN Mm64QueryPageInSpace(uint64_t cr3_phys, uint64_t va, uint64_t *out_phys, uint64_t *out_flags) {
    va &= ~(PAGE_SIZE - 1ULL);
    for (uint32_t i = 0U; i < HOST_MAX_MOCK_PTES; ++i) {
        if (g_HostPtes[i].InUse && g_HostPtes[i].Cr3 == cr3_phys && g_HostPtes[i].Va == va) {
            if (out_phys)  *out_phys  = g_HostPtes[i].Phys;
            if (out_flags) *out_flags = g_HostPtes[i].Flags;
            return TRUE;
        }
    }
    return FALSE;
}

static uint64_t Mm64UnmapPageInSpaceKeepPhys(uint64_t cr3_phys, uint64_t va) {
    va &= ~(PAGE_SIZE - 1ULL);
    for (uint32_t i = 0U; i < HOST_MAX_MOCK_PTES; ++i) {
        if (g_HostPtes[i].InUse && g_HostPtes[i].Cr3 == cr3_phys && g_HostPtes[i].Va == va) {
            uint64_t phys = g_HostPtes[i].Phys;
            g_HostPtes[i].InUse = FALSE;
            return phys;
        }
    }
    return 0ULL;
}

static void *ExAllocatePoolWithTag(SIZE_T sz, ULONG tag) { (void)tag; return calloc(1, sz); }
static void  ExFreePoolWithTag(void *p, ULONG tag)       { (void)tag; free(p); }
#endif /* APEX_HOST_BUILD */

static inline void mm65_invlpg(uint64_t va) {
#ifndef APEX_HOST_BUILD
    __asm__ __volatile__ ("invlpg (%0)" :: "r"(va) : "memory");
#else
    (void)va;
#endif
}

static void mm65_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0U; i < n; ++i) p[i] = 0U;
}

static void mm65_copy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0U; i < n; ++i) d[i] = s[i];
}

static char mm65_toupper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
}

static BOOLEAN mm65_strieq(const char *a, const char *b) {
    if (!a || !b) return FALSE;
    SIZE_T i = 0U;
    while (a[i] && b[i]) {
        if (mm65_toupper(a[i]) != mm65_toupper(b[i])) return FALSE;
        i++;
    }
    return (a[i] == '\0' && b[i] == '\0') ? TRUE : FALSE;
}

static void mm65_strncpy(char *dst, const char *src, SIZE_T cap) {
    if (!dst || cap == 0U) return;
    SIZE_T i = 0U;
    if (src) {
        while (src[i] && i + 1U < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

/* Convert Win32 PAGE_* to AMD64 PTE flags; strictly enforces W^X! */
static BOOLEAN mm65_prot_to_pte(uint32_t prot, uint64_t *out_pte) {
    uint32_t base = prot & 0xFFU;
    if (prot & ~(0xFFU | MM65_PAGE_GUARD)) return FALSE;
    if (base == MM65_PAGE_EXECUTE_READWRITE) return FALSE; /* Strict W^X */
    switch (base) {
        case MM65_PAGE_NOACCESS:
            *out_pte = 0ULL;
            return TRUE;
        case MM65_PAGE_READONLY:
            *out_pte = PAGE64_USER | PAGE64_PRESENT | PAGE64_NX;
            return TRUE;
        case MM65_PAGE_READWRITE:
        case MM65_PAGE_WRITECOPY:
            *out_pte = PAGE64_USER | PAGE64_PRESENT | PAGE64_RW | PAGE64_NX;
            return TRUE;
        case MM65_PAGE_EXECUTE:
        case MM65_PAGE_EXECUTE_READ:
            *out_pte = PAGE64_USER | PAGE64_PRESENT;
            return TRUE;
        default:
            return FALSE;
    }
}

static MM65_SPACE *mm65_get_space_locked(uint64_t cr3_phys, BOOLEAN create) {
    for (uint32_t i = 0U; i < MM65_MAX_SPACES; ++i) {
        if (g_Spaces[i].InUse && g_Spaces[i].Cr3Phys == cr3_phys) {
            return &g_Spaces[i];
        }
    }
    if (!create) return NULL;
    for (uint32_t i = 0U; i < MM65_MAX_SPACES; ++i) {
        if (!g_Spaces[i].InUse) {
            mm65_zero(&g_Spaces[i], sizeof(g_Spaces[i]));
            g_Spaces[i].InUse   = TRUE;
            g_Spaces[i].Cr3Phys = cr3_phys;
            return &g_Spaces[i];
        }
    }
    return NULL;
}

static MM65_VAD *mm65_alloc_vad_slot(MM65_SPACE *sp) {
    for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
        if (!sp->Vads[i].InUse) {
            mm65_zero(&sp->Vads[i], sizeof(sp->Vads[i]));
            sp->Vads[i].InUse     = TRUE;
            sp->Vads[i].SectionId = MM65_INVALID_SECTION;
            return &sp->Vads[i];
        }
    }
    return NULL;
}

static BOOLEAN mm65_range_overlaps_vad(const MM65_SPACE *sp, uint64_t start, uint64_t end) {
    for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
        if (!sp->Vads[i].InUse) continue;
        if (start < sp->Vads[i].EndVa && end > sp->Vads[i].StartVa) return TRUE;
    }
    return FALSE;
}

static uint64_t mm65_find_free_va_locked(const MM65_SPACE *sp, uint64_t aligned_sz) {
    for (uint64_t cand = MM65_AUTO_VA_MIN; cand + aligned_sz <= MM65_AUTO_VA_MAX; cand += 0x10000ULL) {
        if (!mm65_range_overlaps_vad(sp, cand, cand + aligned_sz)) {
            return cand;
        }
    }
    return 0ULL;
}

static void mm65_maybe_destroy_section_locked(uint32_t sec_id) {
    if (sec_id >= MM65_MAX_SECTIONS || !g_Sections[sec_id].InUse) return;
    MM65_SECTION *sec = &g_Sections[sec_id];
    if (sec->HandleRefCount > 0U || sec->ActiveViews > 0U) return;
    if (sec->PhysPages) {
        for (uint64_t p = 0ULL; p < sec->PageCount; ++p) {
            if (sec->PhysPages[p] != 0ULL) {
                Mm64FreePhysPageToStandby(sec->PhysPages[p]);
                sec->PhysPages[p] = 0ULL;
            }
        }
        ExFreePoolWithTag(sec->PhysPages, MM65_SECT_POOL_TAG);
        sec->PhysPages = NULL;
    }
    mm65_zero(sec, sizeof(*sec));
}

static void mm65_unmap_vad_pages_locked(MM65_SPACE *sp, MM65_VAD *vad, uint64_t start, uint64_t end) {
    BOOLEAN is_section = (vad->SectionId != MM65_INVALID_SECTION && vad->SectionId < MM65_MAX_SECTIONS);
    MM65_SECTION *sec = is_section ? &g_Sections[vad->SectionId] : NULL;
    for (uint64_t va = start; va < end; va += PAGE_SIZE) {
        uint64_t phys = Mm64UnmapPageInSpaceKeepPhys(sp->Cr3Phys, va);
        if (phys != 0ULL) {
            if (sp->WorkingSetPages > 0ULL) sp->WorkingSetPages--;
            if (vad->ResidentPages > 0ULL) vad->ResidentPages--;
            if (is_section && sec && sec->InUse) {
                uint64_t sec_page = ((va - vad->StartVa) + vad->SectionOffset) >> PAGE_SHIFT;
                BOOLEAN shared_page = (sec_page < sec->PageCount && sec->PhysPages && sec->PhysPages[sec_page] == phys);
                if (!shared_page) {
                    /* Private COW page: free back to Standby */
                    Mm64FreePhysPageToStandby(phys);
                    if (sp->PrivateCommitPages > 0ULL) sp->PrivateCommitPages--;
                    if (g_CommitChargePages > 0ULL) g_CommitChargePages--;
                }
            } else {
                Mm64FreePhysPageToStandby(phys);
            }
        }
    }
}

void Mm65Initialize(uint64_t total_ram_pages) {
    MM65_LOCK_DECLARE();
    MM65_LOCK();
    mm65_zero(g_Spaces, sizeof(g_Spaces));
    mm65_zero(g_Sections, sizeof(g_Sections));
    g_CommitChargePages = 0ULL;
    g_CommitLimitPages  = (total_ram_pages >= 4096ULL) ? total_ram_pages : 65536ULL;
    g_DemandZeroFaults  = 0ULL;
    g_GuardPageFaults   = 0ULL;
    g_CowFaults         = 0ULL;
    g_Mm65Init          = TRUE;
#ifdef APEX_HOST_BUILD
    mm65_zero(g_HostPtes, sizeof(g_HostPtes));
    g_HostActivePages  = 0ULL;
    g_HostStandbyPages = 0ULL;
    g_HostZeroedPages  = 1024ULL;
    g_HostTotalPages   = g_CommitLimitPages;
#endif
    MM65_UNLOCK();
}

void Mm65DestroyAddressSpace(uint64_t cr3_phys) {
    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, FALSE);
    if (!sp) {
        MM65_UNLOCK();
        return;
    }
    for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
        MM65_VAD *v = &sp->Vads[i];
        if (!v->InUse) continue;
        mm65_unmap_vad_pages_locked(sp, v, v->StartVa, v->EndVa);
        if (v->SectionId != MM65_INVALID_SECTION && v->SectionId < MM65_MAX_SECTIONS) {
            MM65_SECTION *sec = &g_Sections[v->SectionId];
            if (sec->InUse && sec->ActiveViews > 0U) {
                sec->ActiveViews--;
                if (sec->ActiveViews == 0U) {
                    sec->DataSectionObject  = 0ULL;
                    sec->ImageSectionObject = 0ULL;
                }
                mm65_maybe_destroy_section_locked(v->SectionId);
            }
        } else if (v->State == MM65_MEM_COMMIT) {
            uint64_t pages = (v->EndVa - v->StartVa) >> PAGE_SHIFT;
            if (v->Flags & MM65_VAD_FLAG_STACK) {
                /* Stack VAD: only pages above GuardVa were committed */
                uint64_t commit_start = v->GuardVa + PAGE_SIZE;
                pages = (v->EndVa > commit_start) ? ((v->EndVa - commit_start) >> PAGE_SHIFT) : 0ULL;
            }
            if (g_CommitChargePages >= pages) g_CommitChargePages -= pages;
            else g_CommitChargePages = 0ULL;
            if (sp->PrivateCommitPages >= pages) sp->PrivateCommitPages -= pages;
            else sp->PrivateCommitPages = 0ULL;
        }
        v->InUse = FALSE;
    }
    mm65_zero(sp, sizeof(*sp));
    MM65_UNLOCK();
}

NTSTATUS Mm65AllocVad(uint64_t cr3_phys, APEX_MM_VAD_ALLOC_REQ *req) {
    if (!req || req->Size == 0ULL || req->Size > MM65_MAX_ALLOC_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }
    uint32_t atype = req->AllocationType;
    if ((atype & (MM65_MEM_COMMIT | MM65_MEM_RESERVE)) == 0U ||
        (atype & ~(MM65_MEM_COMMIT | MM65_MEM_RESERVE)) != 0U) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t pte_check = 0ULL;
    if (!mm65_prot_to_pte(req->Protect, &pte_check)) {
        return STATUS_INVALID_PARAMETER;
    }
    /* 64 KiB Null-Guard Enforcement */
    if (req->BaseAddress != 0ULL && req->BaseAddress < MM65_NULL_GUARD_LIMIT) {
        return STATUS_INVALID_PARAMETER;
    }

    uint64_t aligned_sz = (req->Size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    if (aligned_sz == 0ULL || aligned_sz > MM65_MAX_ALLOC_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }

    MM65_LOCK_DECLARE();
    MM65_LOCK();
    if (!g_Mm65Init) {
        MM65_UNLOCK();
        return STATUS_UNSUCCESSFUL;
    }
    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, TRUE);
    if (!sp) {
        MM65_UNLOCK();
        return STATUS_NO_MEMORY;
    }

    /* Case 1: MEM_COMMIT only on an already-reserved VAD range */
    if (atype == MM65_MEM_COMMIT && req->BaseAddress != 0ULL) {
        uint64_t start = req->BaseAddress & ~(PAGE_SIZE - 1ULL);
        uint64_t end   = (req->BaseAddress + req->Size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
        if (start < MM65_NULL_GUARD_LIMIT || end <= start || end > MM65_USER_VA_MAX) {
            MM65_UNLOCK();
            return STATUS_INVALID_PARAMETER;
        }
        /* Find containing VAD */
        MM65_VAD *target = NULL;
        for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
            if (sp->Vads[i].InUse && start >= sp->Vads[i].StartVa && end <= sp->Vads[i].EndVa) {
                target = &sp->Vads[i];
                break;
            }
        }
        if (!target) {
            MM65_UNLOCK();
            return STATUS_CONFLICTING_ADDRESSES;
        }
        if (target->State == MM65_MEM_COMMIT) {
            /* Already committed — update protection and return */
            target->Protect = req->Protect;
            req->BaseAddress = start;
            req->Size        = end - start;
            MM65_UNLOCK();
            return STATUS_SUCCESS;
        }
        uint64_t pages = (end - start) >> PAGE_SHIFT;
        if (g_CommitChargePages + pages > g_CommitLimitPages) {
            MM65_UNLOCK();
            return STATUS_COMMITMENT_LIMIT;
        }
        /* Split prefix/suffix if committing a sub-range of a MEM_RESERVE VAD */
        if (start > target->StartVa) {
            MM65_VAD *pre = mm65_alloc_vad_slot(sp);
            if (!pre) { MM65_UNLOCK(); return STATUS_NO_MEMORY; }
            *pre = *target;
            pre->EndVa = start;
            target->StartVa = start;
        }
        if (end < target->EndVa) {
            MM65_VAD *post = mm65_alloc_vad_slot(sp);
            if (!post) { MM65_UNLOCK(); return STATUS_NO_MEMORY; }
            *post = *target;
            post->StartVa = end;
            target->EndVa = end;
        }
        target->State   = MM65_MEM_COMMIT;
        target->Protect = req->Protect;
        g_CommitChargePages    += pages;
        sp->PrivateCommitPages += pages;
        req->BaseAddress = start;
        req->Size        = end - start;
        MM65_UNLOCK();
        return STATUS_SUCCESS;
    }

    /* Case 2: New reservation (MEM_RESERVE or MEM_RESERVE | MEM_COMMIT or MEM_COMMIT with BaseAddress==0) */
    uint64_t base = 0ULL;
    if (req->BaseAddress != 0ULL) {
        base = req->BaseAddress & ~0xFFFFULL; /* 64 KiB allocation granularity */
        if (base < MM65_NULL_GUARD_LIMIT || base + aligned_sz > MM65_USER_VA_MAX) {
            MM65_UNLOCK();
            return STATUS_INVALID_PARAMETER;
        }
        if (mm65_range_overlaps_vad(sp, base, base + aligned_sz)) {
            MM65_UNLOCK();
            return STATUS_CONFLICTING_ADDRESSES;
        }
    } else {
        base = mm65_find_free_va_locked(sp, aligned_sz);
        if (base == 0ULL) {
            MM65_UNLOCK();
            return STATUS_NO_MEMORY;
        }
    }

    BOOLEAN do_commit = ((atype & MM65_MEM_COMMIT) != 0U);
    uint64_t pages = aligned_sz >> PAGE_SHIFT;
    if (do_commit && (g_CommitChargePages + pages > g_CommitLimitPages)) {
        MM65_UNLOCK();
        return STATUS_COMMITMENT_LIMIT;
    }

    MM65_VAD *vad = mm65_alloc_vad_slot(sp);
    if (!vad) {
        MM65_UNLOCK();
        return STATUS_NO_MEMORY;
    }
    vad->AllocationBase = base;
    vad->StartVa        = base;
    vad->EndVa          = base + aligned_sz;
    vad->State          = do_commit ? MM65_MEM_COMMIT : MM65_MEM_RESERVE;
    vad->Protect        = req->Protect;
    vad->AllocProtect   = req->Protect;
    vad->Type           = MM65_MEM_PRIVATE;
    vad->Flags          = 0U;
    vad->SectionId      = MM65_INVALID_SECTION;
    vad->ResidentPages  = 0ULL;

    if (do_commit) {
        /* Demand-zero: charge Commit Charge now, allocate 0 physical frames until #PF! */
        g_CommitChargePages    += pages;
        sp->PrivateCommitPages += pages;
    }

    req->BaseAddress = base;
    req->Size        = aligned_sz;
    MM65_UNLOCK();
    return STATUS_SUCCESS;
}

NTSTATUS Mm65FreeVad(uint64_t cr3_phys, uint64_t base_va, uint64_t size, uint32_t free_type) {
    if (base_va < MM65_NULL_GUARD_LIMIT || base_va >= MM65_USER_VA_MAX) {
        return STATUS_INVALID_PARAMETER;
    }
    if (free_type != MM65_MEM_RELEASE && free_type != MM65_MEM_DECOMMIT) {
        return STATUS_INVALID_PARAMETER;
    }
    if (free_type == MM65_MEM_RELEASE && size != 0ULL) {
        return STATUS_INVALID_PARAMETER;
    }

    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, FALSE);
    if (!sp) {
        MM65_UNLOCK();
        return STATUS_INVALID_PARAMETER;
    }

    if (free_type == MM65_MEM_RELEASE) {
        BOOLEAN found = FALSE;
        for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
            MM65_VAD *v = &sp->Vads[i];
            if (!v->InUse || v->AllocationBase != base_va || v->SectionId != MM65_INVALID_SECTION) {
                continue;
            }
            found = TRUE;
            mm65_unmap_vad_pages_locked(sp, v, v->StartVa, v->EndVa);
            if (v->State == MM65_MEM_COMMIT) {
                uint64_t pages = (v->EndVa - v->StartVa) >> PAGE_SHIFT;
                if (g_CommitChargePages >= pages) g_CommitChargePages -= pages;
                else g_CommitChargePages = 0ULL;
                if (sp->PrivateCommitPages >= pages) sp->PrivateCommitPages -= pages;
                else sp->PrivateCommitPages = 0ULL;
            }
            v->InUse = FALSE;
        }
        MM65_UNLOCK();
        return found ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    }

    /* MM65_MEM_DECOMMIT */
    uint64_t start = base_va & ~(PAGE_SIZE - 1ULL);
    uint64_t end   = (size == 0ULL) ? 0ULL : ((base_va + size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL));
    BOOLEAN any = FALSE;
    for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
        MM65_VAD *v = &sp->Vads[i];
        if (!v->InUse || v->SectionId != MM65_INVALID_SECTION) continue;
        if (size == 0ULL) {
            if (v->AllocationBase != base_va) continue;
            any = TRUE;
            if (v->State == MM65_MEM_COMMIT) {
                mm65_unmap_vad_pages_locked(sp, v, v->StartVa, v->EndVa);
                uint64_t pages = (v->EndVa - v->StartVa) >> PAGE_SHIFT;
                if (g_CommitChargePages >= pages) g_CommitChargePages -= pages;
                else g_CommitChargePages = 0ULL;
                if (sp->PrivateCommitPages >= pages) sp->PrivateCommitPages -= pages;
                else sp->PrivateCommitPages = 0ULL;
                v->State = MM65_MEM_RESERVE;
            }
        } else if (start < v->EndVa && end > v->StartVa) {
            any = TRUE;
            uint64_t ds = (start > v->StartVa) ? start : v->StartVa;
            uint64_t de = (end < v->EndVa) ? end : v->EndVa;
            if (v->State == MM65_MEM_COMMIT) {
                mm65_unmap_vad_pages_locked(sp, v, ds, de);
                uint64_t pages = (de - ds) >> PAGE_SHIFT;
                if (g_CommitChargePages >= pages) g_CommitChargePages -= pages;
                else g_CommitChargePages = 0ULL;
                if (sp->PrivateCommitPages >= pages) sp->PrivateCommitPages -= pages;
                else sp->PrivateCommitPages = 0ULL;
                if (ds == v->StartVa && de == v->EndVa) {
                    v->State = MM65_MEM_RESERVE;
                } else {
                    if (ds > v->StartVa) {
                        MM65_VAD *pre = mm65_alloc_vad_slot(sp);
                        if (pre) { *pre = *v; pre->EndVa = ds; v->StartVa = ds; }
                    }
                    if (de < v->EndVa) {
                        MM65_VAD *post = mm65_alloc_vad_slot(sp);
                        if (post) { *post = *v; post->StartVa = de; v->EndVa = de; }
                    }
                    v->State = MM65_MEM_RESERVE;
                }
            }
        }
    }
    MM65_UNLOCK();
    return any ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS Mm65ProtectVad(uint64_t cr3_phys, uint64_t base_va, uint64_t size, uint32_t new_prot, uint32_t *out_old_prot) {
    if (base_va < MM65_NULL_GUARD_LIMIT || base_va >= MM65_USER_VA_MAX || size == 0ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t new_pte = 0ULL;
    if (!mm65_prot_to_pte(new_prot, &new_pte)) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t start = base_va & ~(PAGE_SIZE - 1ULL);
    uint64_t end   = (base_va + size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);

    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, FALSE);
    if (!sp) {
        MM65_UNLOCK();
        return STATUS_INVALID_PARAMETER;
    }
    MM65_VAD *target = NULL;
    for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
        if (sp->Vads[i].InUse && start >= sp->Vads[i].StartVa && start < sp->Vads[i].EndVa) {
            target = &sp->Vads[i];
            break;
        }
    }
    if (!target || target->State != MM65_MEM_COMMIT) {
        MM65_UNLOCK();
        return STATUS_INVALID_PARAMETER;
    }
    if (out_old_prot) *out_old_prot = target->Protect;
    target->Protect = new_prot;

    /* Update any already-present PTEs in range */
    uint64_t limit = (end < target->EndVa) ? end : target->EndVa;
    for (uint64_t va = start; va < limit; va += PAGE_SIZE) {
        uint64_t phys = 0ULL, fl = 0ULL;
        if (Mm64QueryPageInSpace(cr3_phys, va, &phys, &fl)) {
            if ((new_prot & MM65_PAGE_GUARD) || (new_prot & 0xFFU) == MM65_PAGE_NOACCESS) {
                /* Unmap present PTE so next touch triggers #PF for guard/noaccess check */
                uint64_t old_p = Mm64UnmapPageInSpaceKeepPhys(cr3_phys, va);
                mm65_invlpg(va);
                if (old_p != 0ULL) {
                    Mm64FreePhysPageToStandby(old_p);
                    if (sp->WorkingSetPages > 0ULL) sp->WorkingSetPages--;
                    if (target->ResidentPages > 0ULL) target->ResidentPages--;
                }
            } else {
                (void)Mm64UnmapPageInSpaceKeepPhys(cr3_phys, va);
                (void)Mm64MapPageInSpace(cr3_phys, va, phys, new_pte);
                mm65_invlpg(va);
            }
        }
    }
    MM65_UNLOCK();
    return STATUS_SUCCESS;
}

NTSTATUS Mm65QueryVad(uint64_t cr3_phys, uint64_t query_va, APEX_MM_VAD_QUERY_OUT *out_mbi) {
    if (!out_mbi) return STATUS_INVALID_PARAMETER;
    uint64_t page_va = query_va & ~(PAGE_SIZE - 1ULL);

    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, FALSE);
    if (sp) {
        for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
            MM65_VAD *v = &sp->Vads[i];
            if (v->InUse && page_va >= v->StartVa && page_va < v->EndVa) {
                out_mbi->BaseAddress       = page_va;
                out_mbi->AllocationBase    = v->AllocationBase;
                out_mbi->AllocationProtect = v->AllocProtect;
                out_mbi->PartitionId       = 0U;
                out_mbi->RegionSize        = v->EndVa - page_va;
                out_mbi->State             = v->State;
                out_mbi->Protect           = (v->State == MM65_MEM_COMMIT) ? v->Protect : 0U;
                out_mbi->Type              = v->Type;
                out_mbi->Pad               = 0U;
                MM65_UNLOCK();
                return STATUS_SUCCESS;
            }
        }
    }
    MM65_UNLOCK();
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS Mm65RegisterGuardStack(uint64_t cr3_phys, uint64_t stack_lo, uint64_t stack_size,
                                uint64_t initial_commit_bytes, uint64_t teb_va) {
    if (stack_lo < MM65_NULL_GUARD_LIMIT || stack_size < (3ULL * PAGE_SIZE)) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t lo  = stack_lo & ~(PAGE_SIZE - 1ULL);
    uint64_t sz  = (stack_size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    uint64_t top = lo + sz;
    uint64_t init_commit = (initial_commit_bytes + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    if (init_commit < PAGE_SIZE) init_commit = PAGE_SIZE;
    if (init_commit > sz - (2ULL * PAGE_SIZE)) init_commit = sz - (2ULL * PAGE_SIZE);

    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, TRUE);
    if (!sp) { MM65_UNLOCK(); return STATUS_NO_MEMORY; }

    /* Remove any stale stack VAD at exact same base */
    for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
        if (sp->Vads[i].InUse && sp->Vads[i].StartVa == lo && (sp->Vads[i].Flags & MM65_VAD_FLAG_STACK)) {
            sp->Vads[i].InUse = FALSE;
        }
    }

    MM65_VAD *vad = mm65_alloc_vad_slot(sp);
    if (!vad) { MM65_UNLOCK(); return STATUS_NO_MEMORY; }

    uint64_t commit_lo = top - init_commit;
    uint64_t guard_va  = commit_lo - PAGE_SIZE; /* Immediately below committed stack */
    uint64_t commit_pages = init_commit >> PAGE_SHIFT;

    if (g_CommitChargePages + commit_pages > g_CommitLimitPages) {
        vad->InUse = FALSE;
        MM65_UNLOCK();
        return STATUS_COMMITMENT_LIMIT;
    }

    /* Map initial top pages so thread starts with valid RSP immediately */
    uint64_t rw_flags = PAGE64_USER | PAGE64_PRESENT | PAGE64_RW | PAGE64_NX;
    for (uint64_t va = commit_lo; va < top; va += PAGE_SIZE) {
        uint64_t phys = Mm64AllocZeroedPhysPage();
        if (phys == 0ULL) {
            mm65_unmap_vad_pages_locked(sp, vad, commit_lo, va);
            vad->InUse = FALSE;
            MM65_UNLOCK();
            return STATUS_NO_MEMORY;
        }
        NTSTATUS mst = Mm64MapPageInSpace(cr3_phys, va, phys, rw_flags);
        if (!NT_SUCCESS(mst)) {
            Mm64FreePhysPageToStandby(phys);
            mm65_unmap_vad_pages_locked(sp, vad, commit_lo, va);
            vad->InUse = FALSE;
            MM65_UNLOCK();
            return mst;
        }
        sp->WorkingSetPages++;
        vad->ResidentPages++;
    }

    vad->AllocationBase = lo;
    vad->StartVa        = lo;
    vad->EndVa          = top;
    vad->GuardVa        = guard_va;
    vad->TebVa          = teb_va;
    vad->State          = MM65_MEM_COMMIT;
    vad->Protect        = MM65_PAGE_READWRITE;
    vad->AllocProtect   = MM65_PAGE_READWRITE;
    vad->Type           = MM65_MEM_PRIVATE;
    vad->Flags          = MM65_VAD_FLAG_STACK;
    vad->SectionId      = MM65_INVALID_SECTION;

    g_CommitChargePages    += commit_pages;
    sp->PrivateCommitPages += commit_pages;

    MM65_UNLOCK();
    return STATUS_SUCCESS;
}

NTSTATUS Mm65UnregisterGuardStack(uint64_t cr3_phys, uint64_t stack_lo) {
    uint64_t lo = stack_lo & ~(PAGE_SIZE - 1ULL);
    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, FALSE);
    if (!sp) { MM65_UNLOCK(); return STATUS_INVALID_PARAMETER; }
    for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
        MM65_VAD *v = &sp->Vads[i];
        if (v->InUse && v->StartVa == lo && (v->Flags & MM65_VAD_FLAG_STACK)) {
            mm65_unmap_vad_pages_locked(sp, v, v->StartVa, v->EndVa);
            uint64_t commit_start = v->GuardVa + PAGE_SIZE;
            uint64_t pages = (v->EndVa > commit_start) ? ((v->EndVa - commit_start) >> PAGE_SHIFT) : 0ULL;
            if (g_CommitChargePages >= pages) g_CommitChargePages -= pages;
            else g_CommitChargePages = 0ULL;
            if (sp->PrivateCommitPages >= pages) sp->PrivateCommitPages -= pages;
            else sp->PrivateCommitPages = 0ULL;
            v->InUse = FALSE;
            MM65_UNLOCK();
            return STATUS_SUCCESS;
        }
    }
    MM65_UNLOCK();
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS Mm65HandlePageFault(uint64_t cr3_phys, uint64_t fault_va, uint64_t err_code,
                             uint64_t *out_new_stack_limit, uint64_t *out_teb_va) {
    if (out_new_stack_limit) *out_new_stack_limit = 0ULL;
    if (out_teb_va)          *out_teb_va          = 0ULL;
    if (fault_va < MM65_NULL_GUARD_LIMIT || fault_va >= MM65_USER_VA_MAX) {
        return STATUS_ACCESS_VIOLATION;
    }

    uint64_t page_va   = fault_va & ~(PAGE_SIZE - 1ULL);
    BOOLEAN  is_present = ((err_code & 1ULL) != 0ULL);
    BOOLEAN  is_write   = ((err_code & 2ULL) != 0ULL);

    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, FALSE);
    if (!sp) {
        MM65_UNLOCK();
        return STATUS_ACCESS_VIOLATION;
    }

    MM65_VAD *vad = NULL;
    for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
        if (sp->Vads[i].InUse && page_va >= sp->Vads[i].StartVa && page_va < sp->Vads[i].EndVa) {
            vad = &sp->Vads[i];
            break;
        }
    }
    if (!vad || vad->State != MM65_MEM_COMMIT || (vad->Protect & 0xFFU) == MM65_PAGE_NOACCESS) {
        MM65_UNLOCK();
        return STATUS_ACCESS_VIOLATION;
    }

    /* 1. Guard-Page Thread Stack Growth & Hard Stack Overflow Detection */
    if (vad->Flags & MM65_VAD_FLAG_STACK) {
        if (page_va == vad->StartVa) {
            /* Touched bottommost reserved sentinel page -> STATUS_STACK_OVERFLOW! */
            g_GuardPageFaults++;
            MM65_UNLOCK();
            return STATUS_STACK_OVERFLOW;
        }
        if (page_va <= vad->GuardVa && page_va > vad->StartVa) {
            uint64_t rw_flags = PAGE64_USER | PAGE64_PRESENT | PAGE64_RW | PAGE64_NX;
            uint64_t grow_pages = ((vad->GuardVa - page_va) >> PAGE_SHIFT) + 1ULL;
            if (g_CommitChargePages + grow_pages > g_CommitLimitPages) {
                MM65_UNLOCK();
                return STATUS_STACK_OVERFLOW;
            }
            for (uint64_t va = page_va; va <= vad->GuardVa; va += PAGE_SIZE) {
                uint64_t phys = Mm64AllocZeroedPhysPage();
                if (phys == 0ULL) {
                    MM65_UNLOCK();
                    return STATUS_STACK_OVERFLOW;
                }
                NTSTATUS mst = Mm64MapPageInSpace(cr3_phys, va, phys, rw_flags);
                if (!NT_SUCCESS(mst)) {
                    Mm64FreePhysPageToStandby(phys);
                    MM65_UNLOCK();
                    return STATUS_STACK_OVERFLOW;
                }
                sp->WorkingSetPages++;
                vad->ResidentPages++;
            }
            g_CommitChargePages    += grow_pages;
            sp->PrivateCommitPages += grow_pages;
            vad->GuardVa = page_va - PAGE_SIZE;
            g_GuardPageFaults++;
            if (out_new_stack_limit) *out_new_stack_limit = page_va;
            if (out_teb_va)          *out_teb_va          = vad->TebVa;
            MM65_UNLOCK();
            return STATUS_SUCCESS;
        }
        MM65_UNLOCK();
        return STATUS_ACCESS_VIOLATION;
    }

    /* 2. Non-stack one-shot PAGE_GUARD handling */
    if (vad->Protect & MM65_PAGE_GUARD) {
        vad->Protect &= ~MM65_PAGE_GUARD;
        g_GuardPageFaults++;
        uint64_t pte_flags = 0ULL;
        if (mm65_prot_to_pte(vad->Protect, &pte_flags) && pte_flags != 0ULL) {
            uint64_t phys = Mm64AllocZeroedPhysPage();
            if (phys != 0ULL) {
                if (NT_SUCCESS(Mm64MapPageInSpace(cr3_phys, page_va, phys, pte_flags))) {
                    sp->WorkingSetPages++;
                    vad->ResidentPages++;
                } else {
                    Mm64FreePhysPageToStandby(phys);
                }
            }
        }
        MM65_UNLOCK();
        return STATUS_GUARD_PAGE_VIOLATION;
    }

    /* 3. Section-Backed View (Shared + Copy-on-Write) */
    if (vad->SectionId != MM65_INVALID_SECTION && vad->SectionId < MM65_MAX_SECTIONS) {
        MM65_SECTION *sec = &g_Sections[vad->SectionId];
        if (!sec->InUse || !sec->PhysPages) {
            MM65_UNLOCK();
            return STATUS_ACCESS_VIOLATION;
        }
        uint64_t sec_page = ((page_va - vad->StartVa) + vad->SectionOffset) >> PAGE_SHIFT;
        if (sec_page >= sec->PageCount) {
            MM65_UNLOCK();
            return STATUS_ACCESS_VIOLATION;
        }

        /* 3a. Copy-on-Write write fault on an already-present RO page */
        if (is_present && is_write && (vad->Flags & MM65_VAD_FLAG_COW)) {
            uint64_t old_phys = 0ULL, old_fl = 0ULL;
            if (!Mm64QueryPageInSpace(cr3_phys, page_va, &old_phys, &old_fl)) {
                MM65_UNLOCK();
                return STATUS_ACCESS_VIOLATION;
            }
            if (g_CommitChargePages + 1ULL > g_CommitLimitPages) {
                MM65_UNLOCK();
                return STATUS_COMMITMENT_LIMIT;
            }
            uint64_t priv_phys = Mm64AllocZeroedPhysPage();
            if (priv_phys == 0ULL) {
                MM65_UNLOCK();
                return STATUS_NO_MEMORY;
            }
            mm65_copy(mm65_phys_to_virt(priv_phys), mm65_phys_to_virt(old_phys), PAGE_SIZE);
            uint64_t rw_flags = PAGE64_USER | PAGE64_PRESENT | PAGE64_RW | PAGE64_NX;
            (void)Mm64UnmapPageInSpaceKeepPhys(cr3_phys, page_va);
            NTSTATUS mst = Mm64MapPageInSpace(cr3_phys, page_va, priv_phys, rw_flags);
            if (!NT_SUCCESS(mst)) {
                (void)Mm64MapPageInSpace(cr3_phys, page_va, old_phys, old_fl);
                mm65_invlpg(page_va);
                Mm64FreePhysPageToStandby(priv_phys);
                MM65_UNLOCK();
                return mst;
            }
            mm65_invlpg(page_va);
            g_CommitChargePages++;
            sp->PrivateCommitPages++;
            g_CowFaults++;
            MM65_UNLOCK();
            return STATUS_SUCCESS;
        }

        if (is_present) {
            MM65_UNLOCK();
            return STATUS_ACCESS_VIOLATION;
        }

        /* 3b. Not-present section page fault-in */
        if (is_write && (vad->Protect & 0xFFU) == MM65_PAGE_READONLY) {
            MM65_UNLOCK();
            return STATUS_ACCESS_VIOLATION;
        }
        if (sec->PhysPages[sec_page] == 0ULL) {
            uint64_t sp_phys = Mm64AllocZeroedPhysPage();
            if (sp_phys == 0ULL) {
                MM65_UNLOCK();
                return STATUS_NO_MEMORY;
            }
            sec->PhysPages[sec_page] = sp_phys;
        }

        uint64_t map_flags = PAGE64_USER | PAGE64_PRESENT | PAGE64_NX;
        if (vad->Flags & MM65_VAD_FLAG_COW) {
            /* If first touch is already a write on COW, allocate private copy immediately */
            if (is_write) {
                if (g_CommitChargePages + 1ULL > g_CommitLimitPages) {
                    MM65_UNLOCK();
                    return STATUS_COMMITMENT_LIMIT;
                }
                uint64_t priv_phys = Mm64AllocZeroedPhysPage();
                if (priv_phys == 0ULL) { MM65_UNLOCK(); return STATUS_NO_MEMORY; }
                mm65_copy(mm65_phys_to_virt(priv_phys), mm65_phys_to_virt(sec->PhysPages[sec_page]), PAGE_SIZE);
                NTSTATUS mst = Mm64MapPageInSpace(cr3_phys, page_va, priv_phys, map_flags | PAGE64_RW);
                if (!NT_SUCCESS(mst)) {
                    Mm64FreePhysPageToStandby(priv_phys);
                    MM65_UNLOCK();
                    return mst;
                }
                sp->WorkingSetPages++;
                vad->ResidentPages++;
                g_CommitChargePages++;
                sp->PrivateCommitPages++;
                g_CowFaults++;
                MM65_UNLOCK();
                return STATUS_SUCCESS;
            }
            /* Read touch on COW: map shared page Read-Only so future write triggers COW */
        } else if ((vad->Protect & 0xFFU) == MM65_PAGE_READWRITE) {
            map_flags |= PAGE64_RW;
        } else if ((vad->Protect & 0xFFU) == MM65_PAGE_EXECUTE_READ) {
            map_flags = PAGE64_USER | PAGE64_PRESENT;
        }

        NTSTATUS mst = Mm64MapPageInSpace(cr3_phys, page_va, sec->PhysPages[sec_page], map_flags);
        if (!NT_SUCCESS(mst)) {
            MM65_UNLOCK();
            return mst;
        }
        sp->WorkingSetPages++;
        vad->ResidentPages++;
        g_DemandZeroFaults++;
        MM65_UNLOCK();
        return STATUS_SUCCESS;
    }

    /* 4. Private Demand-Zero Page Fault-In */
    if (is_present) {
        MM65_UNLOCK();
        return STATUS_ACCESS_VIOLATION;
    }
    uint32_t base_prot = vad->Protect & 0xFFU;
    if (is_write && base_prot != MM65_PAGE_READWRITE && base_prot != MM65_PAGE_WRITECOPY) {
        MM65_UNLOCK();
        return STATUS_ACCESS_VIOLATION;
    }
    uint64_t pte_flags = 0ULL;
    if (!mm65_prot_to_pte(vad->Protect, &pte_flags) || pte_flags == 0ULL) {
        MM65_UNLOCK();
        return STATUS_ACCESS_VIOLATION;
    }
    uint64_t phys = Mm64AllocZeroedPhysPage();
    if (phys == 0ULL) {
        MM65_UNLOCK();
        return STATUS_NO_MEMORY;
    }
    NTSTATUS mst = Mm64MapPageInSpace(cr3_phys, page_va, phys, pte_flags);
    if (!NT_SUCCESS(mst)) {
        Mm64FreePhysPageToStandby(phys);
        MM65_UNLOCK();
        return mst;
    }
    sp->WorkingSetPages++;
    vad->ResidentPages++;
    g_DemandZeroFaults++;
    MM65_UNLOCK();
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Kernel Section Objects (CreateFileMapping / OpenFileMapping / MapViewOfFile)
 * ============================================================================ */
NTSTATUS Mm65CreateSection(uint64_t cr3_phys, APEX_MM_SECTION_CREATE_REQ *req,
                           const uint8_t *initial_file_data, SIZE_T initial_file_len) {
    (void)cr3_phys;
    if (!req) return STATUS_INVALID_PARAMETER;
    uint64_t sz = req->MaxSize;
    if (sz == 0ULL && initial_file_len > 0U) sz = (uint64_t)initial_file_len;
    if (sz == 0ULL || sz > (64ULL * 1024ULL * 1024ULL)) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t pte_check = 0ULL;
    if (!mm65_prot_to_pte(req->Protect, &pte_check)) {
        return STATUS_SECTION_PROTECTION;
    }
    uint64_t aligned_sz = (sz + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    uint64_t page_count = aligned_sz >> PAGE_SHIFT;

    MM65_LOCK_DECLARE();
    MM65_LOCK();

    /* If named section already exists, open and increment handle refcount (NT semantics) */
    if (req->Name[0] != '\0') {
        for (uint32_t i = 0U; i < MM65_MAX_SECTIONS; ++i) {
            if (g_Sections[i].InUse && g_Sections[i].Name[0] != '\0' &&
                mm65_strieq(g_Sections[i].Name, req->Name)) {
                g_Sections[i].HandleRefCount++;
                req->OutHandle = MM65_SECTION_HANDLE_BASE + (uint64_t)i;
                MM65_UNLOCK();
                return STATUS_SUCCESS;
            }
        }
    }

    uint32_t slot = MM65_MAX_SECTIONS;
    for (uint32_t i = 0U; i < MM65_MAX_SECTIONS; ++i) {
        if (!g_Sections[i].InUse) {
            slot = i;
            break;
        }
    }
    if (slot == MM65_MAX_SECTIONS) {
        MM65_UNLOCK();
        return STATUS_NO_MEMORY;
    }

    uint64_t *pages_arr = (uint64_t *)ExAllocatePoolWithTag((SIZE_T)(page_count * sizeof(uint64_t)), MM65_SECT_POOL_TAG);
    if (!pages_arr) {
        MM65_UNLOCK();
        return STATUS_NO_MEMORY;
    }
    mm65_zero(pages_arr, (SIZE_T)(page_count * sizeof(uint64_t)));

    /* Populate initial file data into section backing pages if file-backed */
    if (initial_file_data && initial_file_len > 0U) {
        SIZE_T copy_total = (initial_file_len < (SIZE_T)aligned_sz) ? initial_file_len : (SIZE_T)aligned_sz;
        SIZE_T off = 0U;
        while (off < copy_total) {
            uint64_t pidx = (uint64_t)(off >> PAGE_SHIFT);
            uint64_t phys = Mm64AllocZeroedPhysPage();
            if (phys == 0ULL) {
                for (uint64_t k = 0ULL; k < pidx; ++k) {
                    if (pages_arr[k]) Mm64FreePhysPageToStandby(pages_arr[k]);
                }
                ExFreePoolWithTag(pages_arr, MM65_SECT_POOL_TAG);
                MM65_UNLOCK();
                return STATUS_NO_MEMORY;
            }
            SIZE_T chunk = copy_total - off;
            if (chunk > PAGE_SIZE) chunk = PAGE_SIZE;
            mm65_copy(mm65_phys_to_virt(phys), initial_file_data + off, chunk);
            pages_arr[pidx] = phys;
            off += chunk;
        }
    }

    MM65_SECTION *sec = &g_Sections[slot];
    mm65_zero(sec, sizeof(*sec));
    sec->InUse          = TRUE;
    sec->Protect        = req->Protect;
    sec->Flags          = req->Flags;
    sec->HandleRefCount = 1U;
    sec->ActiveViews    = 0U;
    sec->MaxSize        = aligned_sz;
    sec->PageCount      = page_count;
    sec->PhysPages      = pages_arr;
    mm65_strncpy(sec->Name, req->Name, sizeof(sec->Name));
    mm65_strncpy(sec->FilePath, req->FilePath, sizeof(sec->FilePath));

    if (req->Flags & MM65_SEC_IMAGE) {
        sec->ImageSectionObject = 0x10000ULL + (uint64_t)slot;
    } else {
        sec->DataSectionObject  = 0x20000ULL + (uint64_t)slot;
    }
    if (req->FilePath[0] != '\0') {
        sec->SharedCacheMap     = 0x30000ULL + (uint64_t)slot;
    }

    req->OutHandle = MM65_SECTION_HANDLE_BASE + (uint64_t)slot;
    MM65_UNLOCK();
    return STATUS_SUCCESS;
}

NTSTATUS Mm65WriteSectionBytes(uint64_t section_handle, uint64_t offset,
                               const uint8_t *src, SIZE_T len) {
    if (!src || len == 0U) return STATUS_SUCCESS;
    if (section_handle < MM65_SECTION_HANDLE_BASE ||
        section_handle >= MM65_SECTION_HANDLE_BASE + MM65_MAX_SECTIONS) {
        return STATUS_INVALID_HANDLE;
    }
    uint32_t sid = (uint32_t)(section_handle - MM65_SECTION_HANDLE_BASE);

    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SECTION *sec = &g_Sections[sid];
    if (!sec->InUse || !sec->PhysPages) {
        MM65_UNLOCK();
        return STATUS_INVALID_HANDLE;
    }
    uint64_t max_bytes = sec->PageCount << PAGE_SHIFT;
    SIZE_T done = 0U;
    while (done < len && (offset + done) < max_bytes) {
        uint64_t cur_off = offset + done;
        uint64_t pg_idx  = cur_off >> PAGE_SHIFT;
        SIZE_T   pg_off  = (SIZE_T)(cur_off & (PAGE_SIZE - 1ULL));
        SIZE_T   chunk   = PAGE_SIZE - pg_off;
        if (chunk > (len - done)) chunk = len - done;
        if (sec->PhysPages[pg_idx] == 0ULL) {
            uint64_t phys = Mm64AllocZeroedPhysPage();
            if (phys == 0ULL) {
                MM65_UNLOCK();
                return STATUS_NO_MEMORY;
            }
            sec->PhysPages[pg_idx] = phys;
        }
        uint8_t *dst = (uint8_t *)mm65_phys_to_virt(sec->PhysPages[pg_idx]) + pg_off;
        mm65_copy(dst, src + done, chunk);
        done += chunk;
    }
    MM65_UNLOCK();
    return STATUS_SUCCESS;
}

NTSTATUS Mm65OpenSection(const char *name, uint64_t *out_handle) {
    if (!name || !name[0] || !out_handle) return STATUS_INVALID_PARAMETER;
    MM65_LOCK_DECLARE();
    MM65_LOCK();
    for (uint32_t i = 0U; i < MM65_MAX_SECTIONS; ++i) {
        if (g_Sections[i].InUse && g_Sections[i].Name[0] != '\0' &&
            mm65_strieq(g_Sections[i].Name, name)) {
            g_Sections[i].HandleRefCount++;
            *out_handle = MM65_SECTION_HANDLE_BASE + (uint64_t)i;
            MM65_UNLOCK();
            return STATUS_SUCCESS;
        }
    }
    MM65_UNLOCK();
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS Mm65MapViewOfSection(uint64_t cr3_phys, APEX_MM_SECTION_MAP_REQ *req) {
    if (!req) return STATUS_INVALID_PARAMETER;
    if (req->SectionHandle < MM65_SECTION_HANDLE_BASE ||
        req->SectionHandle >= MM65_SECTION_HANDLE_BASE + MM65_MAX_SECTIONS) {
        return STATUS_INVALID_HANDLE;
    }
    if ((req->FileOffset & (PAGE_SIZE - 1ULL)) != 0ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    uint32_t sec_id = (uint32_t)(req->SectionHandle - MM65_SECTION_HANDLE_BASE);

    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SECTION *sec = &g_Sections[sec_id];
    if (!sec->InUse) {
        MM65_UNLOCK();
        return STATUS_INVALID_HANDLE;
    }
    if (req->FileOffset >= sec->MaxSize) {
        MM65_UNLOCK();
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t view_sz = (req->ViewSize == 0ULL) ? (sec->MaxSize - req->FileOffset)
                                               : ((req->ViewSize + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL));
    if (view_sz == 0ULL || req->FileOffset + view_sz > sec->MaxSize) {
        MM65_UNLOCK();
        return STATUS_INVALID_PARAMETER;
    }

    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, TRUE);
    if (!sp) { MM65_UNLOCK(); return STATUS_NO_MEMORY; }

    uint64_t base = 0ULL;
    if (req->BaseAddress != 0ULL) {
        base = req->BaseAddress & ~0xFFFFULL;
        if (base < MM65_NULL_GUARD_LIMIT || base + view_sz > MM65_USER_VA_MAX ||
            mm65_range_overlaps_vad(sp, base, base + view_sz)) {
            MM65_UNLOCK();
            return STATUS_CONFLICTING_ADDRESSES;
        }
    } else {
        base = mm65_find_free_va_locked(sp, view_sz);
        if (base == 0ULL) { MM65_UNLOCK(); return STATUS_NO_MEMORY; }
    }

    MM65_VAD *vad = mm65_alloc_vad_slot(sp);
    if (!vad) { MM65_UNLOCK(); return STATUS_NO_MEMORY; }

    BOOLEAN is_cow = ((req->DesiredAccess & MM65_FILE_MAP_COPY) != 0U);
    BOOLEAN is_wr  = ((req->DesiredAccess & MM65_FILE_MAP_WRITE) != 0U) && !is_cow;
    uint32_t vprot = is_cow ? MM65_PAGE_WRITECOPY : (is_wr ? MM65_PAGE_READWRITE : MM65_PAGE_READONLY);
    if ((sec->Flags & MM65_SEC_IMAGE) && !is_wr && !is_cow) {
        vprot = MM65_PAGE_EXECUTE_READ;
    }

    vad->AllocationBase = base;
    vad->StartVa        = base;
    vad->EndVa          = base + view_sz;
    vad->State          = MM65_MEM_COMMIT;
    vad->Protect        = vprot;
    vad->AllocProtect   = vprot;
    vad->Type           = (sec->Flags & MM65_SEC_IMAGE) ? MM65_MEM_IMAGE : MM65_MEM_MAPPED;
    vad->Flags          = is_cow ? MM65_VAD_FLAG_COW : 0U;
    vad->SectionId      = sec_id;
    vad->SectionOffset  = req->FileOffset;
    vad->ResidentPages  = 0ULL;

    sec->ActiveViews++;
    if (sec->Flags & MM65_SEC_IMAGE) {
        sec->ImageSectionObject = 0x10000ULL + (uint64_t)sec_id;
    } else {
        sec->DataSectionObject  = 0x20000ULL + (uint64_t)sec_id;
    }

    req->BaseAddress = base;
    req->ViewSize    = view_sz;
    MM65_UNLOCK();
    return STATUS_SUCCESS;
}

NTSTATUS Mm65UnmapViewOfSection(uint64_t cr3_phys, uint64_t base_va) {
    MM65_LOCK_DECLARE();
    MM65_LOCK();
    MM65_SPACE *sp = mm65_get_space_locked(cr3_phys, FALSE);
    if (!sp) { MM65_UNLOCK(); return STATUS_INVALID_PARAMETER; }

    for (uint32_t i = 0U; i < MM65_MAX_VADS_PER_SPACE; ++i) {
        MM65_VAD *v = &sp->Vads[i];
        if (v->InUse && v->StartVa == base_va && v->SectionId != MM65_INVALID_SECTION) {
            uint32_t sid = v->SectionId;
            mm65_unmap_vad_pages_locked(sp, v, v->StartVa, v->EndVa);
            v->InUse = FALSE;
            if (sid < MM65_MAX_SECTIONS && g_Sections[sid].InUse) {
                if (g_Sections[sid].ActiveViews > 0U) g_Sections[sid].ActiveViews--;
                if (g_Sections[sid].ActiveViews == 0U) {
                    g_Sections[sid].DataSectionObject  = 0ULL;
                    g_Sections[sid].ImageSectionObject = 0ULL;
                }
                mm65_maybe_destroy_section_locked(sid);
            }
            MM65_UNLOCK();
            return STATUS_SUCCESS;
        }
    }
    MM65_UNLOCK();
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS Mm65CloseSection(uint64_t section_handle) {
    if (section_handle < MM65_SECTION_HANDLE_BASE ||
        section_handle >= MM65_SECTION_HANDLE_BASE + MM65_MAX_SECTIONS) {
        return STATUS_INVALID_HANDLE;
    }
    uint32_t sid = (uint32_t)(section_handle - MM65_SECTION_HANDLE_BASE);
    MM65_LOCK_DECLARE();
    MM65_LOCK();
    if (!g_Sections[sid].InUse || g_Sections[sid].HandleRefCount == 0U) {
        MM65_UNLOCK();
        return STATUS_INVALID_HANDLE;
    }
    g_Sections[sid].HandleRefCount--;
    mm65_maybe_destroy_section_locked(sid);
    MM65_UNLOCK();
    return STATUS_SUCCESS;
}

/* NT MmFlushImageSection: prevents deleting/overwriting a file with active image views */
BOOLEAN MmFlushImageSection(const char *file_path, uint32_t flush_type) {
    (void)flush_type;
    if (!file_path || !file_path[0]) return TRUE;
    MM65_LOCK_DECLARE();
    MM65_LOCK();
    for (uint32_t i = 0U; i < MM65_MAX_SECTIONS; ++i) {
        if (g_Sections[i].InUse && g_Sections[i].FilePath[0] != '\0' &&
            mm65_strieq(g_Sections[i].FilePath, file_path)) {
            if (g_Sections[i].ImageSectionObject != 0ULL && g_Sections[i].ActiveViews > 0U) {
                MM65_UNLOCK();
                return FALSE; /* Image actively mapped for execution */
            }
        }
    }
    MM65_UNLOCK();
    return TRUE;
}

/* NT MmCanFileBeTruncated: blocks truncation below active Data/Image section extent */
BOOLEAN MmCanFileBeTruncated(const char *file_path, uint64_t new_file_size) {
    if (!file_path || !file_path[0]) return TRUE;
    MM65_LOCK_DECLARE();
    MM65_LOCK();
    for (uint32_t i = 0U; i < MM65_MAX_SECTIONS; ++i) {
        if (g_Sections[i].InUse && g_Sections[i].FilePath[0] != '\0' &&
            mm65_strieq(g_Sections[i].FilePath, file_path)) {
            if (g_Sections[i].ActiveViews > 0U &&
                (g_Sections[i].DataSectionObject != 0ULL || g_Sections[i].ImageSectionObject != 0ULL) &&
                new_file_size < g_Sections[i].MaxSize) {
                MM65_UNLOCK();
                return FALSE;
            }
        }
    }
    MM65_UNLOCK();
    return TRUE;
}

void Mm65GetStats(uint64_t cr3_phys, APEX_MM_PFN_STATS *out_stats) {
    if (!out_stats) return;
    mm65_zero(out_stats, sizeof(*out_stats));
    Mm64GetPfnStats(out_stats);

    MM65_LOCK_DECLARE();
    MM65_LOCK();
    out_stats->CommitChargePages = g_CommitChargePages;
    out_stats->CommitLimitPages  = g_CommitLimitPages;
    out_stats->DemandZeroFaults  = g_DemandZeroFaults;
    out_stats->GuardPageFaults   = g_GuardPageFaults;
    out_stats->CowFaults         = g_CowFaults;

    uint64_t active_vads = 0ULL;
    for (uint32_t s = 0U; s < MM65_MAX_SPACES; ++s) {
        if (!g_Spaces[s].InUse) continue;
        for (uint32_t v = 0U; v < MM65_MAX_VADS_PER_SPACE; ++v) {
            if (g_Spaces[s].Vads[v].InUse) active_vads++;
        }
        if (g_Spaces[s].Cr3Phys == cr3_phys) {
            out_stats->ProcessWorkingSetPages = g_Spaces[s].WorkingSetPages;
            out_stats->ProcessPrivatePages    = g_Spaces[s].PrivateCommitPages;
        }
    }
    uint64_t active_secs = 0ULL;
    for (uint32_t i = 0U; i < MM65_MAX_SECTIONS; ++i) {
        if (g_Sections[i].InUse) active_secs++;
    }
    out_stats->ActiveVads     = active_vads;
    out_stats->ActiveSections = active_secs;
    MM65_UNLOCK();
}

#ifndef APEX_HOST_BUILD
void Mm65DumpStats(uint64_t cr3_phys) {
    APEX_MM_PFN_STATS st;
    Mm65GetStats(cr3_phys, &st);
    Hal64Puts("[M65_MM] pfn_total="); Hal64PrintDec(st.TotalPages);
    Hal64Puts(" free=");              Hal64PrintDec(st.FreePages);
    Hal64Puts(" zeroed=");            Hal64PrintDec(st.ZeroedPages);
    Hal64Puts(" active=");            Hal64PrintDec(st.ActivePages);
    Hal64Puts(" standby=");           Hal64PrintDec(st.StandbyPages);
    Hal64Puts(" reclaimed=");         Hal64PrintDec(st.StandbyReclaimed);
    Hal64Puts("\n[M65_MM] commit_pages="); Hal64PrintDec(st.CommitChargePages);
    Hal64Puts(" commit_limit=");      Hal64PrintDec(st.CommitLimitPages);
    Hal64Puts(" dz_faults=");         Hal64PrintDec(st.DemandZeroFaults);
    Hal64Puts(" guard_faults=");      Hal64PrintDec(st.GuardPageFaults);
    Hal64Puts(" cow_faults=");        Hal64PrintDec(st.CowFaults);
    Hal64Puts(" vads=");              Hal64PrintDec(st.ActiveVads);
    Hal64Puts(" sections=");          Hal64PrintDec(st.ActiveSections);
    Hal64Puts("\n");
}
#endif
