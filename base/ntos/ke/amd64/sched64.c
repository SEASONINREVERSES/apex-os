#include "arch/amd64/apex_arch64.h"
#include "apex_mm65.h"
#include "apex_m67.h"

#define MAX_KTHREADS64 8U

extern uint64_t boot64_pml4[512];
extern void KiSwapContext64(uint64_t *old_rsp_slot,
                            uint64_t new_rsp,
                            uint64_t new_cr3,
                            void *old_fxsave,
                            const void *new_fxsave);

typedef struct _KTHREAD64 {
    BOOLEAN  InUse;
    ULONG    ThreadId;
    PCSTR    Name;
    uint64_t SavedRsp;
    uint64_t Cr3Phys;
    uint64_t RunCount;
    uint8_t  FxSaveArea[512] __attribute__((aligned(16)));
    uint8_t  Stack[8192] __attribute__((aligned(16)));
} KTHREAD64;

static KTHREAD64 g_Threads64[MAX_KTHREADS64];
static ULONG     g_CurrentIdx    = 0;
static ULONG     g_ThreadCount   = 0;
static uint64_t  g_CtxSwitches64 = 0;

static void init_fxsave_area(uint8_t fx[512]) {
    for (ULONG i = 0; i < 512U; ++i) fx[i] = 0;
    /* Default x87 FPU Control Word (0x037F) at offset 0 */
    fx[0] = 0x7FU;
    fx[1] = 0x03U;
    /* Default MXCSR (0x00001F80) at offset 24 */
    fx[24] = 0x80U;
    fx[25] = 0x1FU;
}

/* Allocate an isolated per-process 4-level PML4 sharing upper-half kernel PDEs */
uint64_t Mm64CreateAddressSpace(void) {
    uint64_t pml4_phys = Mm64AllocPhysPage();
    if (pml4_phys == 0) return 0;

    uint64_t *dst = (uint64_t *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + pml4_phys);
    const uint64_t *src = (const uint64_t *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + (uint64_t)(uintptr_t)boot64_pml4);

    for (int i = 0; i < 256; ++i) dst[i] = 0;       /* Isolated lower-half user space */
    for (int i = 256; i < 512; ++i) dst[i] = src[i]; /* Shared upper-half kernel space */
    return pml4_phys;
}

void Mm64DestroyAddressSpace(uint64_t pml4_phys) {
    if (pml4_phys != 0ULL) { (void)User67CleanupProcess((uint32_t)((pml4_phys >> 12) & 0xFFFFFFFFULL)); }
    uint64_t boot_phys = (uint64_t)(uintptr_t)boot64_pml4;
    pml4_phys &= ~0xFFFULL;
    if (pml4_phys == 0 || pml4_phys == (boot_phys & ~0xFFFULL)) {
        return;
    }
    Mm65DestroyAddressSpace(pml4_phys);
    uint64_t *pml4 = (uint64_t *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + pml4_phys);
    for (int p4 = 0; p4 < 256; ++p4) {
        if ((pml4[p4] & 1ULL) == 0) continue;
        uint64_t pdpt_phys = pml4[p4] & 0x000FFFFFFFFFF000ULL;
        uint64_t *pdpt = (uint64_t *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + pdpt_phys);
        for (int p3 = 0; p3 < 512; ++p3) {
            if ((pdpt[p3] & 1ULL) == 0 || (pdpt[p3] & 0x80ULL) != 0) continue;
            uint64_t pd_phys = pdpt[p3] & 0x000FFFFFFFFFF000ULL;
            uint64_t *pd = (uint64_t *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + pd_phys);
            for (int p2 = 0; p2 < 512; ++p2) {
                if ((pd[p2] & 1ULL) == 0 || (pd[p2] & 0x80ULL) != 0) continue;
                uint64_t pt_phys = pd[p2] & 0x000FFFFFFFFFF000ULL;
                uint64_t *pt = (uint64_t *)(uintptr_t)(DIRECT_PHYS_MAP_BASE + pt_phys);
                for (int p1 = 0; p1 < 512; ++p1) {
                    if ((pt[p1] & 1ULL) == 0) continue;
                    Mm64FreePhysPage(pt[p1] & 0x000FFFFFFFFFF000ULL);
                    pt[p1] = 0;
                }
                Mm64FreePhysPage(pt_phys);
                pd[p2] = 0;
            }
            Mm64FreePhysPage(pd_phys);
            pdpt[p3] = 0;
        }
        Mm64FreePhysPage(pdpt_phys);
        pml4[p4] = 0;
    }
    Mm64FreePhysPage(pml4_phys);
}

void Ke64YieldToNextThread(void);

static void worker_a_entry(void) {
    for (;;) {
        g_Threads64[g_CurrentIdx].RunCount++;
        Ke64YieldToNextThread();
    }
}

static void worker_b_entry(void) {
    for (;;) {
        g_Threads64[g_CurrentIdx].RunCount++;
        Ke64YieldToNextThread();
    }
}

static void create_kthread64(PCSTR name, void (*entry)(void), uint64_t cr3_phys) {
    if (g_ThreadCount >= MAX_KTHREADS64) return;
    KTHREAD64 *t = &g_Threads64[g_ThreadCount];
    t->InUse    = TRUE;
    t->ThreadId = (g_ThreadCount + 1U) * 4U;
    t->Name     = name;
    t->Cr3Phys  = cr3_phys;
    t->RunCount = 0;
    init_fxsave_area(t->FxSaveArea);

    if (entry != NULL) {
        uint64_t *sp = (uint64_t *)(t->Stack + sizeof(t->Stack));
        *--sp = (uint64_t)(uintptr_t)entry; /* Initial return RIP for KiSwapContext64 */
        *--sp = 0; /* RBP */
        *--sp = 0; /* RBX */
        *--sp = 0; /* R12 */
        *--sp = 0; /* R13 */
        *--sp = 0; /* R14 */
        *--sp = 0; /* R15 */
        t->SavedRsp = (uint64_t)(uintptr_t)sp;
    }
    g_ThreadCount++;
}

void Ke64InitializeScheduler(void) {
    for (ULONG i = 0; i < MAX_KTHREADS64; ++i) g_Threads64[i].InUse = FALSE;
    g_ThreadCount = 0;
    g_CurrentIdx  = 0;

    uint64_t kcr3 = (uint64_t)(uintptr_t)boot64_pml4;
    create_kthread64("System",  NULL,           kcr3);
    create_kthread64("WorkerA", worker_a_entry, kcr3);
    create_kthread64("WorkerB", worker_b_entry, kcr3);
}

void Ke64YieldToNextThread(void) {
    if (g_ThreadCount < 2U) return;
    ULONG prev = g_CurrentIdx;
    ULONG next = (g_CurrentIdx + 1U) % g_ThreadCount;
    g_CurrentIdx = next;
    g_CtxSwitches64++;
    g_Threads64[next].RunCount++;
    KiSwapContext64(&g_Threads64[prev].SavedRsp,
                    g_Threads64[next].SavedRsp,
                    g_Threads64[next].Cr3Phys,
                    g_Threads64[prev].FxSaveArea,
                    g_Threads64[next].FxSaveArea);
}

void Ke64DumpThreads(void) {
    Hal64Puts("amd64 Cooperative Thread Table (ContextSwitches=");
    Hal64PrintDec(g_CtxSwitches64);
    Hal64Puts("):\n");
    for (ULONG i = 0; i < g_ThreadCount; ++i) {
        Hal64Puts("  TID="); Hal64PrintDec(g_Threads64[i].ThreadId);
        Hal64Puts(" ["); Hal64Puts(g_Threads64[i].Name);
        Hal64Puts("] CR3="); Hal64PrintHex(g_Threads64[i].Cr3Phys);
        Hal64Puts(" Runs="); Hal64PrintDec(g_Threads64[i].RunCount);
        Hal64Puts("\n");
    }
}
