#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_drv.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_mm65.h"

/* M32: Expanded 2 MiB spinlock-protected pool with bidirectional coalescing & tag stats */
#define POOL64_SIZE (2U * 1024U * 1024U)
#define POOL64_FREE_TAG 0x45455246U /* 'FREE' */

typedef struct _POOL64_HDR {
    SIZE_T Size;
    ULONG  Tag;
    UCHAR  InUse;
    UCHAR  Pad[3];
    struct _POOL64_HDR *Prev;
    struct _POOL64_HDR *Next;
} POOL64_HDR;

static uint8_t __attribute__((aligned(16))) g_Pool64[POOL64_SIZE];
static POOL64_HDR   *g_Pool64Head        = NULL;
static KSPIN_LOCK64  g_PoolLock64        = { 0U, 0U };
static SIZE_T        g_PoolAllocBytes    = 0;
static SIZE_T        g_PoolPeakBytes     = 0;
static ULONG         g_PoolActiveAllocs  = 0;
static ULONG         g_PoolTagMismatches = 0;
static ULONG         g_PoolDoubleFrees   = 0;
static APEX_POOL_TAG_ENTRY g_PoolTagTbl[APEX_MAX_POOL_TAGS];
static uint32_t            g_PoolTagCount = 0U;

static void pool64_tag_to_str(ULONG tag, char out[5]) {
    for (uint32_t i = 0U; i < 4U; ++i) {
        char c = (char)((tag >> (i * 8U)) & 0xFFU);
        out[i] = (c >= 32 && c <= 126) ? c : '.';
    }
    out[4] = '\0';
}

static void pool64_record_tag_alloc_locked(ULONG tag, SIZE_T sz) {
    for (uint32_t i = 0U; i < g_PoolTagCount; ++i) {
        if (g_PoolTagTbl[i].Tag == tag) {
            g_PoolTagTbl[i].Allocs++;
            g_PoolTagTbl[i].BytesInUse += (uint64_t)sz;
            if (g_PoolTagTbl[i].BytesInUse > g_PoolTagTbl[i].PeakBytes) {
                g_PoolTagTbl[i].PeakBytes = g_PoolTagTbl[i].BytesInUse;
            }
            return;
        }
    }
    if (g_PoolTagCount < APEX_MAX_POOL_TAGS) {
        APEX_POOL_TAG_ENTRY *e = &g_PoolTagTbl[g_PoolTagCount++];
        e->Tag        = tag;
        pool64_tag_to_str(tag, e->TagStr);
        e->Allocs     = 1U;
        e->Frees      = 0U;
        e->BytesInUse = (uint64_t)sz;
        e->PeakBytes  = (uint64_t)sz;
    }
}

static void pool64_record_tag_free_locked(ULONG tag, SIZE_T sz) {
    for (uint32_t i = 0U; i < g_PoolTagCount; ++i) {
        if (g_PoolTagTbl[i].Tag == tag) {
            g_PoolTagTbl[i].Frees++;
            if (g_PoolTagTbl[i].BytesInUse >= (uint64_t)sz) g_PoolTagTbl[i].BytesInUse -= (uint64_t)sz;
            else g_PoolTagTbl[i].BytesInUse = 0ULL;
            return;
        }
    }
}
static uint16_t      g_PicMask64         = 0xFFFEU; /* IRQ0 unmasked by default */

void HalDisplayString(PCSTR text) { Hal64Puts(text); }
void HalPutChar(char c)           { Hal64PutChar(c); }
void HalPrintHex(ULONG value)     { Hal64PrintHex((uint64_t)value); }
void HalPrintDec(ULONG value)     { Hal64PrintDec((uint64_t)value); }

void HalEnableSystemInterrupt(ULONG irq) {
    if (irq >= 16U) return;
    g_PicMask64 &= (uint16_t)~(1U << irq);
    if (irq >= 8U) g_PicMask64 &= (uint16_t)~(1U << 2); /* Unmask cascade IRQ2 */
    HalOutByte(0x21, (uint8_t)(g_PicMask64 & 0xFFU));
    HalOutByte(0xA1, (uint8_t)((g_PicMask64 >> 8) & 0xFFU));
}

ULONGLONG KeQuerySystemTicks(void) {
    return KeGetPcr64()->TickCount;
}

void ExInitializePool(void) {
    Ke64InitializeSpinLock(&g_PoolLock64);
    g_Pool64Head        = (POOL64_HDR *)g_Pool64;
    g_Pool64Head->Size  = POOL64_SIZE - sizeof(POOL64_HDR);
    g_Pool64Head->Tag   = POOL64_FREE_TAG;
    g_Pool64Head->InUse = 0;
    g_Pool64Head->Prev  = NULL;
    g_Pool64Head->Next  = NULL;
    g_PoolAllocBytes    = 0;
    g_PoolPeakBytes     = 0;
    g_PoolActiveAllocs  = 0;
    g_PoolTagMismatches = 0;
    g_PoolDoubleFrees   = 0;
    g_PoolTagCount      = 0U;
    for (uint32_t i = 0U; i < APEX_MAX_POOL_TAGS; ++i) {
        g_PoolTagTbl[i].Tag        = 0U;
        g_PoolTagTbl[i].Allocs     = 0U;
        g_PoolTagTbl[i].Frees      = 0U;
        g_PoolTagTbl[i].BytesInUse = 0ULL;
        g_PoolTagTbl[i].PeakBytes  = 0ULL;
    }
}

PVOID ExAllocatePoolWithTag(SIZE_T num_bytes, ULONG tag) {
    if (num_bytes == 0 || !g_Pool64Head) return NULL;
    SIZE_T aligned = (num_bytes + 15U) & ~((SIZE_T)15U);

    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PoolLock64, DISPATCH_LEVEL, &ls);
    for (POOL64_HDR *cur = g_Pool64Head; cur != NULL; cur = cur->Next) {
        if (!cur->InUse && cur->Size >= aligned) {
            if (cur->Size >= aligned + sizeof(POOL64_HDR) + 16U) {
                POOL64_HDR *split = (POOL64_HDR *)((uint8_t *)(cur + 1) + aligned);
                split->Size  = cur->Size - aligned - sizeof(POOL64_HDR);
                split->Tag   = POOL64_FREE_TAG;
                split->InUse = 0;
                split->Prev  = cur;
                split->Next  = cur->Next;
                if (cur->Next) {
                    cur->Next->Prev = split;
                }
                cur->Size = aligned;
                cur->Next = split;
            }
            cur->InUse = 1;
            cur->Tag   = tag;
            g_PoolAllocBytes += cur->Size;
            if (g_PoolAllocBytes > g_PoolPeakBytes) {
                g_PoolPeakBytes = g_PoolAllocBytes;
            }
            g_PoolActiveAllocs++;
            pool64_record_tag_alloc_locked(tag, cur->Size);
            Ke64ReleaseSpinLockIrqRestore(&g_PoolLock64, &ls);
            return (PVOID)(cur + 1);
        }
    }
    Ke64ReleaseSpinLockIrqRestore(&g_PoolLock64, &ls);
    return NULL;
}

void ExFreePoolWithTag(PVOID ptr, ULONG tag) {
    if (!ptr) return;
    uintptr_t p = (uintptr_t)ptr;
    uintptr_t lo = (uintptr_t)g_Pool64 + sizeof(POOL64_HDR);
    uintptr_t hi = (uintptr_t)g_Pool64 + POOL64_SIZE;
    if (p < lo || p >= hi) return;

    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PoolLock64, DISPATCH_LEVEL, &ls);
    POOL64_HDR *hdr = ((POOL64_HDR *)ptr) - 1;
    if (!hdr->InUse) {
        g_PoolDoubleFrees++;
        Ke64ReleaseSpinLockIrqRestore(&g_PoolLock64, &ls);
        return;
    }
    if (tag != 0 && hdr->Tag != tag) {
        g_PoolTagMismatches++;
        Ke64ReleaseSpinLockIrqRestore(&g_PoolLock64, &ls);
        return;
    }

    if (g_PoolAllocBytes >= hdr->Size) g_PoolAllocBytes -= hdr->Size;
    else g_PoolAllocBytes = 0;
    if (g_PoolActiveAllocs > 0) g_PoolActiveAllocs--;
    pool64_record_tag_free_locked(hdr->Tag, hdr->Size);

    hdr->InUse = 0;
    hdr->Tag   = POOL64_FREE_TAG;

    /* Forward coalesce with Next */
    if (hdr->Next && !hdr->Next->InUse) {
        POOL64_HDR *nxt = hdr->Next;
        hdr->Size += sizeof(POOL64_HDR) + nxt->Size;
        hdr->Next  = nxt->Next;
        if (hdr->Next) {
            hdr->Next->Prev = hdr;
        }
    }
    /* Backward coalesce with Prev */
    if (hdr->Prev && !hdr->Prev->InUse) {
        POOL64_HDR *prv = hdr->Prev;
        prv->Size += sizeof(POOL64_HDR) + hdr->Size;
        prv->Next  = hdr->Next;
        if (prv->Next) {
            prv->Next->Prev = prv;
        }
    }
    Ke64ReleaseSpinLockIrqRestore(&g_PoolLock64, &ls);
}

void ExResetPoolPeak(void) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PoolLock64, DISPATCH_LEVEL, &ls);
    g_PoolPeakBytes = g_PoolAllocBytes;
    Ke64ReleaseSpinLockIrqRestore(&g_PoolLock64, &ls);
}

void ExQueryPoolStats(PAPEX_POOL_STATS out_stats) {
    if (!out_stats) return;
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PoolLock64, DISPATCH_LEVEL, &ls);
    SIZE_T free_bytes = 0;
    ULONG  free_blocks = 0;
    for (POOL64_HDR *cur = g_Pool64Head; cur != NULL; cur = cur->Next) {
        if (!cur->InUse) {
            free_bytes += cur->Size;
            free_blocks++;
        }
    }
    out_stats->TotalBytes         = POOL64_SIZE;
    out_stats->AllocatedBytes     = g_PoolAllocBytes;
    out_stats->FreeBytes          = free_bytes;
    out_stats->PeakAllocatedBytes = g_PoolPeakBytes;
    out_stats->ActiveAllocs       = g_PoolActiveAllocs;
    out_stats->FreeBlocks         = free_blocks;
    out_stats->TagMismatchCount   = g_PoolTagMismatches;
    out_stats->DoubleFreeCount    = g_PoolDoubleFrees;
    Ke64ReleaseSpinLockIrqRestore(&g_PoolLock64, &ls);
}

void __attribute__((noreturn)) KeBugCheckEx(ULONG code, ULONG p1, ULONG p2, ULONG p3, ULONG p4) {
    Hal64Puts("\n*** STOP: AMD64 BUGCHECK *** Code=");
    Hal64PrintHex(code); Hal64Puts(" P1="); Hal64PrintHex(p1);
    Hal64Puts(" P2="); Hal64PrintHex(p2); Hal64Puts(" P3="); Hal64PrintHex(p3);
    Hal64Puts(" P4="); Hal64PrintHex(p4); Hal64Puts("\n");
    __asm__ __volatile__ ("cli");
    for (;;) __asm__ __volatile__ ("hlt");
}

KIRQL KeGetCurrentIrql(void) {
    uint64_t cr8 = 0;
    __asm__ __volatile__ ("movq %%cr8, %0" : "=r"(cr8));
    return (KIRQL)(cr8 & 0x0FU);
}

void ExQueryPoolTagStats(APEX_POOL_TAG_ENTRY *out_entries, uint32_t max_entries, uint32_t *out_count) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_PoolLock64, DISPATCH_LEVEL, &ls);
    uint32_t n = g_PoolTagCount;
    if (out_entries && max_entries > 0U) {
        uint32_t cp = (n < max_entries) ? n : max_entries;
        for (uint32_t i = 0U; i < cp; ++i) out_entries[i] = g_PoolTagTbl[i];
    }
    if (out_count) *out_count = n;
    Ke64ReleaseSpinLockIrqRestore(&g_PoolLock64, &ls);
}

void ExDumpPoolTags(void) {
    APEX_POOL_TAG_ENTRY snap[APEX_MAX_POOL_TAGS];
    uint32_t cnt = 0U;
    ExQueryPoolTagStats(snap, APEX_MAX_POOL_TAGS, &cnt);
    Hal64Puts("[M65_POOL_TAGS] count="); Hal64PrintDec((uint64_t)cnt); Hal64Puts("\n");
    for (uint32_t i = 0U; i < cnt; ++i) {
        Hal64Puts("  tag="); Hal64Puts(snap[i].TagStr);
        Hal64Puts(" allocs="); Hal64PrintDec((uint64_t)snap[i].Allocs);
        Hal64Puts(" frees="); Hal64PrintDec((uint64_t)snap[i].Frees);
        Hal64Puts(" bytes="); Hal64PrintDec(snap[i].BytesInUse);
        Hal64Puts(" peak="); Hal64PrintDec(snap[i].PeakBytes);
        Hal64Puts("\n");
    }
}
