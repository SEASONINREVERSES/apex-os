#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_drv.h"
#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
#include "arch/amd64/apex_arch64.h"
#endif

#define DMA_POOL_TAG 0x414D4441U /* 'ADMA' */

/* Dedicated MMIO virtual window above LFB (0xFFFF900000000000) */
#define MMIO_VA_BASE        0xFFFF910000000000ULL
#define MMIO_MAX_SLOTS      64U
#define PAGE64_PWT_BIT      (1ULL << 3)
#define PAGE64_PCD_BIT      (1ULL << 4)

typedef struct _MMIO_MAPPING_SLOT {
    BOOLEAN  InUse;
    uint64_t VaBase;
    uint64_t PhysBase;
    ULONG    PageCount;
    uint64_t PteFlags;
} MMIO_MAPPING_SLOT;

static MMIO_MAPPING_SLOT g_MmioSlots[MMIO_MAX_SLOTS];
static uint64_t          g_NextMmioVa = MMIO_VA_BASE;

/* Kernel VMM64 hooks (or host-test shims) */
extern uint64_t Mm64AllocContiguousPhys(ULONG page_count, uint64_t max_phys, uint64_t boundary);
extern void     Mm64FreeContiguousPhys(uint64_t phys, ULONG page_count);
extern NTSTATUS Mm64MapPage(uint64_t va, uint64_t phys, uint64_t flags);
extern void     Mm64UnmapPage(uint64_t va);

PVOID MmMapIoSpace(uint64_t phys_addr, SIZE_T num_bytes, MEMORY_CACHING_TYPE cache_type) {
    if (num_bytes == 0) return NULL;
    uint64_t page_off   = phys_addr & (PAGE_SIZE - 1ULL);
    uint64_t phys_base  = phys_addr & ~((uint64_t)PAGE_SIZE - 1ULL);
    SIZE_T   total_span = (SIZE_T)page_off + num_bytes;
    ULONG    page_cnt   = (ULONG)((total_span + PAGE_SIZE - 1U) / PAGE_SIZE);
    if (page_cnt == 0 || page_cnt > 4096U) return NULL;

    ULONG slot_idx = MMIO_MAX_SLOTS;
    for (ULONG i = 0; i < MMIO_MAX_SLOTS; ++i) {
        if (!g_MmioSlots[i].InUse) {
            slot_idx = i;
            break;
        }
    }
    if (slot_idx >= MMIO_MAX_SLOTS) return NULL;

    uint64_t pte_flags = 0x02ULL | (1ULL << 63); /* RW | NX */
    if (cache_type == MmNonCached) {
        pte_flags |= PAGE64_PCD_BIT | PAGE64_PWT_BIT;
    } else if (cache_type == MmWriteCombined) {
        pte_flags |= PAGE64_PWT_BIT;
    }

    uint64_t va_base = g_NextMmioVa;
    g_NextMmioVa += ((uint64_t)(page_cnt + 1U)) << PAGE_SHIFT; /* +1 guard page */

    for (ULONG p = 0; p < page_cnt; ++p) {
        NTSTATUS st = Mm64MapPage(va_base + ((uint64_t)p << PAGE_SHIFT),
                                  phys_base + ((uint64_t)p << PAGE_SHIFT),
                                  pte_flags);
        if (!NT_SUCCESS(st)) {
            for (ULONG q = 0; q < p; ++q) {
                Mm64UnmapPage(va_base + ((uint64_t)q << PAGE_SHIFT));
            }
            return NULL;
        }
    }

    g_MmioSlots[slot_idx].InUse     = TRUE;
    g_MmioSlots[slot_idx].VaBase    = va_base;
    g_MmioSlots[slot_idx].PhysBase  = phys_base;
    g_MmioSlots[slot_idx].PageCount = page_cnt;
    g_MmioSlots[slot_idx].PteFlags  = pte_flags;

    return (PVOID)(uintptr_t)(va_base + page_off);
}

void MmUnmapIoSpace(PVOID base_va, SIZE_T num_bytes) {
    UNUSED(num_bytes);
    if (!base_va) return;
    uint64_t va_page = ((uint64_t)(uintptr_t)base_va) & ~((uint64_t)PAGE_SIZE - 1ULL);
    for (ULONG i = 0; i < MMIO_MAX_SLOTS; ++i) {
        if (g_MmioSlots[i].InUse && g_MmioSlots[i].VaBase == va_page) {
            for (ULONG p = 0; p < g_MmioSlots[i].PageCount; ++p) {
                Mm64UnmapPage(va_page + ((uint64_t)p << PAGE_SHIFT));
            }
            g_MmioSlots[i].InUse     = FALSE;
            g_MmioSlots[i].VaBase    = 0;
            g_MmioSlots[i].PhysBase  = 0;
            g_MmioSlots[i].PageCount = 0;
            return;
        }
    }
}

PDMA_ADAPTER IoGetDmaAdapter(const DMA_DESCRIPTION *desc) {
    if (!desc) return NULL;
    PDMA_ADAPTER ad = (PDMA_ADAPTER)ExAllocatePoolWithTag(sizeof(DMA_ADAPTER), DMA_POOL_TAG);
    if (!ad) return NULL;
    ad->Desc                   = *desc;
    if (ad->Desc.MaxPhysicalAddress == 0ULL) {
        ad->Desc.MaxPhysicalAddress = ad->Desc.Dma64BitAddresses
                                          ? 0xFFFFFFFFFFFFFFFFULL
                                          : 0xFFFFFFFFULL;
    }
    ad->ActiveTransfers        = 0;
    ad->CommonBuffersAllocated = 0;
    ad->Draining               = FALSE;
    return ad;
}

void HalPutDmaAdapter(PDMA_ADAPTER adapter) {
    if (!adapter) return;
    ExFreePoolWithTag(adapter, DMA_POOL_TAG);
}

PVOID HalAllocateCommonBuffer(PDMA_ADAPTER adapter, SIZE_T length, uint64_t *out_logical_addr) {
    if (!adapter || length == 0 || !out_logical_addr) return NULL;
    if (adapter->Draining) return NULL;
    ULONG pages = (ULONG)((length + PAGE_SIZE - 1U) / PAGE_SIZE);
    if (pages == 0 || pages > 256U) return NULL;

    uint64_t phys = Mm64AllocContiguousPhys(pages,
                                            adapter->Desc.MaxPhysicalAddress,
                                            adapter->Desc.BoundaryBytes);
    if (phys == 0ULL) {
        return NULL;
    }
    *out_logical_addr = phys;
    adapter->CommonBuffersAllocated++;
#if defined(APEX_HOST_BUILD)
    return (PVOID)(uintptr_t)phys;
#elif defined(__x86_64__)
    return (PVOID)(uintptr_t)(DIRECT_PHYS_MAP_BASE + phys);
#else
    return (PVOID)(uintptr_t)phys;
#endif
}

void HalFreeCommonBuffer(PDMA_ADAPTER adapter, SIZE_T length, uint64_t logical_addr, PVOID va) {
    UNUSED(va);
    if (!adapter || length == 0 || logical_addr == 0ULL) return;
    ULONG pages = (ULONG)((length + PAGE_SIZE - 1U) / PAGE_SIZE);
    Mm64FreeContiguousPhys(logical_addr, pages);
    if (adapter->CommonBuffersAllocated > 0) {
        adapter->CommonBuffersAllocated--;
    }
}

NTSTATUS IoBuildScatterGatherList(PDMA_ADAPTER adapter, PMDL mdl, PSCATTER_GATHER_LIST out_sgl) {
    if (!adapter || !mdl || !out_sgl) return STATUS_INVALID_PARAMETER;
    if (!(mdl->MdlFlags & MDL_PAGES_LOCKED)) return STATUS_INVALID_PARAMETER;
    if (adapter->Draining) return STATUS_DELETE_PENDING;

    out_sgl->NumberOfElements = 0;
    ULONG remaining = mdl->ByteCount;
    ULONG page_off  = mdl->ByteOffset;

    for (ULONG i = 0; i < mdl->PfnCount && remaining > 0; ++i) {
        uint64_t phys = (mdl->PfnArray[i] << PAGE_SHIFT) + page_off;
        ULONG chunk = PAGE_SIZE - page_off;
        if (chunk > remaining) chunk = remaining;
        page_off = 0;

        /* Enforce DMA physical address limit (e.g., < 4 GiB for 32-bit adapters) */
        if (phys + (uint64_t)chunk - 1ULL > adapter->Desc.MaxPhysicalAddress) {
            out_sgl->NumberOfElements = 0;
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        /* Coalesce physically contiguous pages respecting BoundaryBytes */
        BOOLEAN merged = FALSE;
        if (out_sgl->NumberOfElements > 0) {
            SCATTER_GATHER_ELEMENT *prev = &out_sgl->Elements[out_sgl->NumberOfElements - 1];
            uint64_t prev_end = prev->Address + (uint64_t)prev->Length;
            BOOLEAN crosses_boundary = FALSE;
            if (adapter->Desc.BoundaryBytes > 0ULL) {
                uint64_t mask = ~(adapter->Desc.BoundaryBytes - 1ULL);
                if ((prev->Address & mask) != ((phys + (uint64_t)chunk - 1ULL) & mask)) {
                    crosses_boundary = TRUE;
                }
            }
            if (prev_end == phys && !crosses_boundary) {
                prev->Length += chunk;
                merged = TRUE;
            }
        }
        if (!merged) {
            if (out_sgl->NumberOfElements >= DMA_MAX_SG_ELEMENTS) {
                return STATUS_INSUFFICIENT_RESOURCES;
            }
            SCATTER_GATHER_ELEMENT *el = &out_sgl->Elements[out_sgl->NumberOfElements++];
            el->Address = phys;
            el->Length  = chunk;
        }
        remaining -= chunk;
    }
    return STATUS_SUCCESS;
}

NTSTATUS IoDmaBeginTransfer(PDMA_ADAPTER adapter) {
    if (!adapter) return STATUS_INVALID_PARAMETER;
    if (adapter->Draining) return STATUS_DELETE_PENDING;
    __sync_add_and_fetch(&adapter->ActiveTransfers, 1);
    return STATUS_SUCCESS;
}

void IoDmaEndTransfer(PDMA_ADAPTER adapter) {
    if (!adapter) return;
    if (__sync_sub_and_fetch(&adapter->ActiveTransfers, 1) < 0) {
        adapter->ActiveTransfers = 0;
    }
}

NTSTATUS IoDmaDrainAdapter(PDMA_ADAPTER adapter) {
    if (!adapter) return STATUS_INVALID_PARAMETER;
    adapter->Draining = TRUE;
    ULONG spins = 0;
    while (adapter->ActiveTransfers > 0 && spins < 1024U) {
        KiDrainDpcQueue();
        if (adapter->ActiveTransfers <= 0) break;
        spins++;
    }
    return (adapter->ActiveTransfers == 0) ? STATUS_SUCCESS : STATUS_DEVICE_BUSY;
}
