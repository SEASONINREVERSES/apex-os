#include "apex_types.h"
#include "apex_loader.h"
#include "apex_hal.h"
#include "apex_ke.h"

/* Track up to 256 MiB of physical RAM in Phase 1 (65,536 4 KiB frames) */
#define MAX_PFN_ENTRIES 65536U

/* Static 256 KiB bootstrap Non-Paged Kernel Pool */
#define BOOT_POOL_SIZE  (256U * 1024U)

typedef struct _POOL_BLOCK_HEADER {
    ULONG Size;
    ULONG Tag;
    UCHAR InUse;
    UCHAR Reserved[3];
    struct _POOL_BLOCK_HEADER *Next;
} POOL_BLOCK_HEADER;

static MMPFN      g_PfnDatabase[MAX_PFN_ENTRIES];
static ULONG      g_HighestPfn = 0;
static KSPIN_LOCK g_PfnLock;

static uint8_t __attribute__((aligned(16))) g_NonPagedPool[BOOT_POOL_SIZE];
static POOL_BLOCK_HEADER *g_PoolHead = NULL;
static KSPIN_LOCK         g_PoolLock;

void MmInitializePfnDatabase(PLOADER_PARAMETER_BLOCK loader_block) {
    KeInitializeSpinLock(&g_PfnLock);

    /* Default all entries to Bad/Unavailable until E820 descriptors classify them */
    for (ULONG i = 0; i < MAX_PFN_ENTRIES; ++i) {
        g_PfnDatabase[i].State          = PfnStateBad;
        g_PfnDatabase[i].Reserved       = 0;
        g_PfnDatabase[i].ReferenceCount = 0;
    }

    /* Pass 1: Mark LoaderFree regions */
    for (PLIST_ENTRY cur = loader_block->MemoryDescriptorListHead.Flink;
         cur != &loader_block->MemoryDescriptorListHead;
         cur = cur->Flink) {
        PMEMORY_ALLOCATION_DESCRIPTOR desc =
            CONTAINING_RECORD(cur, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);

        ULONG start = desc->BasePage;
        ULONG end   = start + desc->PageCount;
        if (end > MAX_PFN_ENTRIES) {
            end = MAX_PFN_ENTRIES;
        }
        if (end > g_HighestPfn) {
            g_HighestPfn = end;
        }

        if (desc->MemoryType == LoaderFree) {
            for (ULONG p = start; p < end; ++p) {
                /* Preserve low 1 MiB (BIOS/VGA/BDA) as Active */
                if (p < 256U) {
                    g_PfnDatabase[p].State          = PfnStateActive;
                    g_PfnDatabase[p].ReferenceCount = 1;
                } else {
                    g_PfnDatabase[p].State          = PfnStateFree;
                    g_PfnDatabase[p].ReferenceCount = 0;
                }
            }
        }
    }

    /* Pass 2: Mark kernel/firmware/reserved pages as Active or Bad (overrides Free) */
    for (PLIST_ENTRY cur = loader_block->MemoryDescriptorListHead.Flink;
         cur != &loader_block->MemoryDescriptorListHead;
         cur = cur->Flink) {
        PMEMORY_ALLOCATION_DESCRIPTOR desc =
            CONTAINING_RECORD(cur, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);

        if (desc->MemoryType == LoaderFree) {
            continue;
        }

        ULONG start = desc->BasePage;
        ULONG end   = start + desc->PageCount;
        if (end > MAX_PFN_ENTRIES) {
            end = MAX_PFN_ENTRIES;
        }

        UCHAR target_state = (desc->MemoryType == LoaderBad) ? PfnStateBad : PfnStateActive;
        for (ULONG p = start; p < end; ++p) {
            g_PfnDatabase[p].State          = target_state;
            g_PfnDatabase[p].ReferenceCount = (target_state == PfnStateActive) ? 1U : 0U;
        }
    }
}

ULONG MmAllocatePhysicalPage(void) {
    KIRQL old_irql = KfAcquireSpinLock(&g_PfnLock);
    ULONG found = 0;

    for (ULONG p = 256U; p < g_HighestPfn; ++p) {
        if (g_PfnDatabase[p].State == PfnStateZeroed ||
            g_PfnDatabase[p].State == PfnStateFree) {
            g_PfnDatabase[p].State          = PfnStateActive;
            g_PfnDatabase[p].ReferenceCount = 1;
            found = p;
            break;
        }
    }

    KfReleaseSpinLock(&g_PfnLock, old_irql);
    return found;
}

void MmFreePhysicalPage(ULONG pfn) {
    if (pfn < 256U || pfn >= g_HighestPfn) {
        return;
    }
    KIRQL old_irql = KfAcquireSpinLock(&g_PfnLock);
    if (g_PfnDatabase[pfn].State == PfnStateActive) {
        g_PfnDatabase[pfn].State          = PfnStateFree;
        g_PfnDatabase[pfn].ReferenceCount = 0;
    }
    KfReleaseSpinLock(&g_PfnLock, old_irql);
}

void ExInitializePool(void) {
    KeInitializeSpinLock(&g_PoolLock);
    g_PoolHead        = (POOL_BLOCK_HEADER *)g_NonPagedPool;
    g_PoolHead->Size  = BOOT_POOL_SIZE - sizeof(POOL_BLOCK_HEADER);
    g_PoolHead->Tag   = 0x45455246U; /* 'FREE' */
    g_PoolHead->InUse = 0;
    g_PoolHead->Next  = NULL;
}

PVOID ExAllocatePoolWithTag(SIZE_T num_bytes, ULONG tag) {
    if (num_bytes == 0) {
        return NULL;
    }
    SIZE_T aligned = (num_bytes + 15U) & ~15U;
    KIRQL old_irql = KfAcquireSpinLock(&g_PoolLock);

    POOL_BLOCK_HEADER *cur = g_PoolHead;
    while (cur) {
        if (!cur->InUse && cur->Size >= aligned) {
            if (cur->Size >= aligned + sizeof(POOL_BLOCK_HEADER) + 16U) {
                POOL_BLOCK_HEADER *split =
                    (POOL_BLOCK_HEADER *)((uint8_t *)(cur + 1) + aligned);
                split->Size  = cur->Size - aligned - sizeof(POOL_BLOCK_HEADER);
                split->Tag   = 0x45455246U;
                split->InUse = 0;
                split->Next  = cur->Next;
                cur->Size    = aligned;
                cur->Next    = split;
            }
            cur->InUse = 1;
            cur->Tag   = tag;
            KfReleaseSpinLock(&g_PoolLock, old_irql);
            return (PVOID)(cur + 1);
        }
        cur = cur->Next;
    }

    KfReleaseSpinLock(&g_PoolLock, old_irql);
    return NULL;
}

void ExFreePoolWithTag(PVOID ptr, ULONG tag) {
    if (!ptr) {
        return;
    }
    KIRQL old_irql = KfAcquireSpinLock(&g_PoolLock);
    POOL_BLOCK_HEADER *hdr = ((POOL_BLOCK_HEADER *)ptr) - 1;
    if (hdr->InUse && (tag == 0 || hdr->Tag == tag)) {
        hdr->InUse = 0;
        hdr->Tag   = 0x45455246U;
        if (hdr->Next && !hdr->Next->InUse) {
            hdr->Size += sizeof(POOL_BLOCK_HEADER) + hdr->Next->Size;
            hdr->Next  = hdr->Next->Next;
        }
    }
    KfReleaseSpinLock(&g_PoolLock, old_irql);
}

void MmQueryMemoryStats(PMM_MEMORY_STATS stats) {
    if (!stats) {
        return;
    }
    stats->TotalPages     = g_HighestPfn;
    stats->FreePages      = 0;
    stats->ZeroedPages    = 0;
    stats->ActivePages    = 0;
    stats->BadPages       = 0;
    stats->PoolBytesUsed  = 0;
    stats->PoolBytesTotal = BOOT_POOL_SIZE;

    for (ULONG p = 0; p < g_HighestPfn; ++p) {
        switch (g_PfnDatabase[p].State) {
            case PfnStateFree:   stats->FreePages++;   break;
            case PfnStateZeroed: stats->ZeroedPages++; break;
            case PfnStateActive: stats->ActivePages++; break;
            case PfnStateBad:    stats->BadPages++;    break;
            default: break;
        }
    }

    for (POOL_BLOCK_HEADER *cur = g_PoolHead; cur != NULL; cur = cur->Next) {
        if (cur->InUse) {
            stats->PoolBytesUsed += cur->Size + sizeof(POOL_BLOCK_HEADER);
        }
    }
}
