#include "apex_types.h"
#include "apex_arch.h"
#include "apex_ke.h"

static LIST_ENTRY g_ReadyQueues[MAXIMUM_PRIORITY];
static KTHREAD    g_IdleThread;
static KTHREAD    g_SystemInitThread;
static volatile ULONGLONG g_SystemTicks = 0;

static void init_fxsave32(uint8_t fx[512]) {
    for (ULONG i = 0; i < 512U; ++i) fx[i] = 0;
    fx[0]  = 0x7FU;
    fx[1]  = 0x03U;
    fx[24] = 0x80U;
    fx[25] = 0x1FU;
}

void KeInitializeScheduler(void) {
    for (ULONG prio = 0; prio < MAXIMUM_PRIORITY; ++prio) {
        InitializeListHead(&g_ReadyQueues[prio]);
    }

    /* Priority 0: Zero-page / Idle Thread (Contract Section 4) */
    g_IdleThread.ThreadId         = 0;
    g_IdleThread.Priority         = 0;
    g_IdleThread.State            = ThreadReady;
    g_IdleThread.PreviousMode     = KernelMode;
    g_IdleThread.QuantumRemaining = 0;
    g_IdleThread.Name             = "Idle";
    init_fxsave32(g_IdleThread.FxSaveArea);

    /* Priority 8: Initial System Process Thread */
    g_SystemInitThread.ThreadId         = 4;
    g_SystemInitThread.Priority         = 8;
    g_SystemInitThread.State            = ThreadRunning;
    g_SystemInitThread.PreviousMode     = KernelMode;
    g_SystemInitThread.QuantumRemaining = 6;
    g_SystemInitThread.Name             = "System";
    init_fxsave32(g_SystemInitThread.FxSaveArea);

    PKPCR pcr = KeGetPcr();
    pcr->Prcb->IdleThread    = &g_IdleThread;
    pcr->Prcb->CurrentThread = &g_SystemInitThread;
    pcr->Prcb->NextThread    = NULL;
}

void KeUpdateSystemTime(void) {
    g_SystemTicks++;
    PKPRCB prcb = KeGetPcr()->Prcb;
    prcb->TickCount++;

    PKTHREAD cur = prcb->CurrentThread;
    if (cur && cur->QuantumRemaining > 0) {
        cur->QuantumRemaining--;
        if (cur->QuantumRemaining == 0) {
            cur->QuantumRemaining = 6;
        }
    }
}

ULONGLONG KeQuerySystemTicks(void) {
    return g_SystemTicks;
}

PKTHREAD KeGetCurrentThread(void) {
    return KeGetPcr()->Prcb->CurrentThread;
}

void KeYieldExecution(void) {
    PKPRCB prcb = KeGetPcr()->Prcb;
    prcb->ContextSwitches++;
}
