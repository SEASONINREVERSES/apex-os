#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_io.h"
#include "apex_drv.h"
#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
#include "arch/amd64/apex_arch64.h"
#endif

#define DRV_SYNC_POOL_TAG 0x53524441U /* 'ADRS' */
#define MAX_PIC_IRQS      16U

/* ============================================================================
 * 1. IRQL Assertions & Execution-Context Tracking
 * ============================================================================ */
static volatile ULONG g_IrqlViolations = 0;

ULONG KeGetIrqlViolationCount(void) {
    return g_IrqlViolations;
}

void KeResetIrqlViolationCount(void) {
    g_IrqlViolations = 0;
}

void KeCheckIrqlLe(KIRQL max_irql, PCSTR file, ULONG line) {
    KIRQL cur = KeGetCurrentIrql();
    if (cur > max_irql) {
        __sync_fetch_and_add(&g_IrqlViolations, 1U);
        UNUSED(file);
        UNUSED(line);
    }
}

void KeCheckIrqlEq(KIRQL req_irql, PCSTR file, ULONG line) {
    KIRQL cur = KeGetCurrentIrql();
    if (cur != req_irql) {
        __sync_fetch_and_add(&g_IrqlViolations, 1U);
        UNUSED(file);
        UNUSED(line);
    }
}

static KIRQL drv_raise_irql(KIRQL new_irql) {
#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
    return KeRaiseIrql64(new_irql);
#else
    extern KIRQL KeRaiseIrql64(KIRQL new_irql);
    return KeRaiseIrql64(new_irql);
#endif
}

static void drv_lower_irql(KIRQL old_irql) {
#if defined(__x86_64__) && !defined(APEX_HOST_BUILD)
    KeLowerIrql64(old_irql);
#else
    extern void KeLowerIrql64(KIRQL old_irql);
    KeLowerIrql64(old_irql);
#endif
}

/* ============================================================================
 * 2. FAST_MUTEX & ERESOURCE (Shared / Exclusive)
 * ============================================================================ */
void ExInitializeFastMutex(PFAST_MUTEX mutex) {
    if (!mutex) return;
    mutex->Count      = 1;
    mutex->OldIrql    = PASSIVE_LEVEL;
    mutex->OwnerTag   = 0;
    mutex->Contention = 0;
}

BOOLEAN ExTryToAcquireFastMutex(PFAST_MUTEX mutex) {
    if (!mutex) return FALSE;
    ASSERT_IRQL_LE(APC_LEVEL);
    KIRQL old = drv_raise_irql(APC_LEVEL);
    if (__sync_bool_compare_and_swap(&mutex->Count, 1, 0)) {
        mutex->OldIrql  = old;
        mutex->OwnerTag = 1U;
        return TRUE;
    }
    drv_lower_irql(old);
    mutex->Contention++;
    return FALSE;
}

void ExAcquireFastMutex(PFAST_MUTEX mutex) {
    if (!mutex) return;
    ASSERT_IRQL_LE(APC_LEVEL);
    KIRQL old = drv_raise_irql(APC_LEVEL);
    while (!__sync_bool_compare_and_swap(&mutex->Count, 1, 0)) {
        mutex->Contention++;
    }
    mutex->OldIrql  = old;
    mutex->OwnerTag = 1U;
}

void ExReleaseFastMutex(PFAST_MUTEX mutex) {
    if (!mutex) return;
    KIRQL old = mutex->OldIrql;
    mutex->OwnerTag = 0;
    __sync_lock_release(&mutex->Count);
    mutex->Count = 1;
    drv_lower_irql(old);
}

NTSTATUS ExInitializeResourceLite(PERESOURCE resource) {
    if (!resource) return STATUS_INVALID_PARAMETER;
    resource->ActiveCount      = 0;
    resource->Exclusive        = FALSE;
    resource->OwnerTag         = 0;
    resource->SharedWaiters    = 0;
    resource->ExclusiveWaiters = 0;
    resource->Initialized      = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS ExDeleteResourceLite(PERESOURCE resource) {
    if (!resource || !resource->Initialized) return STATUS_INVALID_PARAMETER;
    if (resource->ActiveCount != 0) return STATUS_DEVICE_BUSY;
    resource->Initialized = FALSE;
    return STATUS_SUCCESS;
}

BOOLEAN ExAcquireResourceSharedLite(PERESOURCE resource, BOOLEAN wait) {
    UNUSED(wait);
    if (!resource || !resource->Initialized) return FALSE;
    ASSERT_IRQL_LE(APC_LEVEL);
    if (resource->Exclusive) {
        resource->SharedWaiters++;
        return FALSE;
    }
    __sync_add_and_fetch(&resource->ActiveCount, 1);
    return TRUE;
}

BOOLEAN ExAcquireResourceExclusiveLite(PERESOURCE resource, BOOLEAN wait) {
    UNUSED(wait);
    if (!resource || !resource->Initialized) return FALSE;
    ASSERT_IRQL_LE(APC_LEVEL);
    if (resource->Exclusive && resource->OwnerTag == 1U) {
        /* Recursive exclusive acquire */
        __sync_sub_and_fetch(&resource->ActiveCount, 1);
        return TRUE;
    }
    if (resource->ActiveCount != 0) {
        resource->ExclusiveWaiters++;
        return FALSE;
    }
    resource->Exclusive   = TRUE;
    resource->OwnerTag    = 1U;
    resource->ActiveCount = -1;
    return TRUE;
}

void ExReleaseResourceLite(PERESOURCE resource) {
    if (!resource || !resource->Initialized) return;
    if (resource->Exclusive) {
        LONG v = __sync_add_and_fetch(&resource->ActiveCount, 1);
        if (v >= 0) {
            resource->ActiveCount = 0;
            resource->Exclusive   = FALSE;
            resource->OwnerTag    = 0;
        }
    } else if (resource->ActiveCount > 0) {
        __sync_sub_and_fetch(&resource->ActiveCount, 1);
    }
}

ULONG ExIsResourceAcquiredSharedLite(PERESOURCE resource) {
    if (!resource || !resource->Initialized) return 0;
    if (resource->Exclusive) {
        return (ULONG)(-resource->ActiveCount);
    }
    return (resource->ActiveCount > 0) ? (ULONG)resource->ActiveCount : 0U;
}

BOOLEAN ExIsResourceAcquiredExclusiveLite(PERESOURCE resource) {
    if (!resource || !resource->Initialized) return FALSE;
    return (BOOLEAN)(resource->Exclusive && resource->ActiveCount < 0);
}

/* ============================================================================
 * 3. Shared Interrupts (KINTERRUPT), DPCs (KDPC) & Work Items (IO_WORKITEM)
 * ============================================================================ */
static LIST_ENTRY g_IrqChains[MAX_PIC_IRQS];
static LIST_ENTRY g_DpcQueueHead;
static LIST_ENTRY g_WorkItemQueueHead;
static BOOLEAN    g_IrqDpcInit = FALSE;

static void drv_list_unlink(PLIST_ENTRY e) {
    if (!e || !e->Flink || !e->Blink) return;
    e->Blink->Flink = e->Flink;
    e->Flink->Blink = e->Blink;
    InitializeListHead(e);
}

void KiInitializeInterruptAndDpcSubsystem(void) {
    for (ULONG i = 0; i < MAX_PIC_IRQS; ++i) {
        InitializeListHead(&g_IrqChains[i]);
    }
    InitializeListHead(&g_DpcQueueHead);
    InitializeListHead(&g_WorkItemQueueHead);
    g_IrqDpcInit = TRUE;
}

NTSTATUS IoConnectInterrupt(PKINTERRUPT *out_interrupt,
                            PKSERVICE_ROUTINE service_routine,
                            PVOID service_context,
                            PKSPIN_LOCK spin_lock,
                            ULONG irq,
                            BOOLEAN share_vector) {
    if (!out_interrupt || !service_routine || irq >= MAX_PIC_IRQS) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!g_IrqDpcInit) {
        KiInitializeInterruptAndDpcSubsystem();
    }

    /* Enforce NT vector sharing contract */
    if (!IsListEmpty(&g_IrqChains[irq])) {
        if (!share_vector) {
            return STATUS_CONFLICTING_ADDRESSES;
        }
        for (PLIST_ENTRY e = g_IrqChains[irq].Flink; e != &g_IrqChains[irq]; e = e->Flink) {
            PKINTERRUPT existing = CONTAINING_RECORD(e, KINTERRUPT, ListEntry);
            if (!existing->ShareVector) {
                return STATUS_CONFLICTING_ADDRESSES;
            }
        }
    }

    PKINTERRUPT obj = (PKINTERRUPT)ExAllocatePoolWithTag(sizeof(KINTERRUPT), DRV_SYNC_POOL_TAG);
    if (!obj) {
        return STATUS_NO_MEMORY;
    }
    obj->Irq            = irq;
    obj->ServiceRoutine = service_routine;
    obj->ServiceContext = service_context;
    obj->SpinLock       = spin_lock;
    obj->ShareVector    = share_vector;
    obj->Connected      = TRUE;
    obj->FireCount      = 0;
    InitializeListHead(&obj->ListEntry);
    InsertTailList(&g_IrqChains[irq], &obj->ListEntry);

    HalEnableSystemInterrupt(irq);
    *out_interrupt = obj;
    return STATUS_SUCCESS;
}

void IoDisconnectInterrupt(PKINTERRUPT interrupt) {
    if (!interrupt || !interrupt->Connected) return;
    interrupt->Connected = FALSE;
    drv_list_unlink(&interrupt->ListEntry);
    ExFreePoolWithTag(interrupt, DRV_SYNC_POOL_TAG);
}

BOOLEAN KiDispatchRegisteredIrq(ULONG irq) {
    if (!g_IrqDpcInit || irq >= MAX_PIC_IRQS) return FALSE;
    BOOLEAN claimed = FALSE;
    for (PLIST_ENTRY e = g_IrqChains[irq].Flink; e != &g_IrqChains[irq]; e = e->Flink) {
        PKINTERRUPT obj = CONTAINING_RECORD(e, KINTERRUPT, ListEntry);
        if (obj->Connected && obj->ServiceRoutine) {
            obj->FireCount++;
            if (obj->ServiceRoutine(obj, obj->ServiceContext)) {
                claimed = TRUE;
            }
        }
    }
    return claimed;
}

void KeInitializeDpc(PKDPC dpc, PKDEFERRED_ROUTINE routine, PVOID context) {
    if (!dpc) return;
    dpc->DeferredRoutine = routine;
    dpc->DeferredContext = context;
    dpc->SystemArgument1 = NULL;
    dpc->SystemArgument2 = NULL;
    dpc->Inserted        = FALSE;
    InitializeListHead(&dpc->DpcListEntry);
}

BOOLEAN KeInsertQueueDpc(PKDPC dpc, PVOID arg1, PVOID arg2) {
    if (!dpc || !dpc->DeferredRoutine) return FALSE;
    if (!g_IrqDpcInit) {
        KiInitializeInterruptAndDpcSubsystem();
    }
    /* NT contract: a DPC already in the queue is not inserted a second time */
    if (dpc->Inserted) {
        return FALSE;
    }
    dpc->SystemArgument1 = arg1;
    dpc->SystemArgument2 = arg2;
    dpc->Inserted        = TRUE;
    InsertTailList(&g_DpcQueueHead, &dpc->DpcListEntry);
    return TRUE;
}

BOOLEAN KeRemoveQueueDpc(PKDPC dpc) {
    if (!dpc || !dpc->Inserted) return FALSE;
    drv_list_unlink(&dpc->DpcListEntry);
    dpc->Inserted = FALSE;
    return TRUE;
}

ULONG KiDrainDpcQueue(void) {
    if (!g_IrqDpcInit || IsListEmpty(&g_DpcQueueHead)) return 0;
    ULONG count = 0;
    KIRQL old = drv_raise_irql(DISPATCH_LEVEL);
    while (!IsListEmpty(&g_DpcQueueHead)) {
        PLIST_ENTRY entry = RemoveHeadList(&g_DpcQueueHead);
        PKDPC dpc = CONTAINING_RECORD(entry, KDPC, DpcListEntry);
        InitializeListHead(&dpc->DpcListEntry);
        dpc->Inserted = FALSE;
        PKDEFERRED_ROUTINE fn = dpc->DeferredRoutine;
        PVOID ctx = dpc->DeferredContext;
        PVOID a1  = dpc->SystemArgument1;
        PVOID a2  = dpc->SystemArgument2;
        if (fn) {
            fn(dpc, ctx, a1, a2);
            count++;
        }
    }
    drv_lower_irql(old);
    return count;
}

PIO_WORKITEM IoAllocateWorkItem(PDEVICE_OBJECT device_object) {
    if (!device_object) return NULL;
    PIO_WORKITEM wi = (PIO_WORKITEM)ExAllocatePoolWithTag(sizeof(IO_WORKITEM), DRV_SYNC_POOL_TAG);
    if (!wi) return NULL;
    wi->DeviceObject = device_object;
    wi->Routine      = NULL;
    wi->Context      = NULL;
    wi->Queued       = FALSE;
    InitializeListHead(&wi->ListEntry);
    return wi;
}

void IoFreeWorkItem(PIO_WORKITEM work_item) {
    if (!work_item || work_item->Queued) return;
    ExFreePoolWithTag(work_item, DRV_SYNC_POOL_TAG);
}

void IoQueueWorkItem(PIO_WORKITEM work_item, PIO_WORKITEM_ROUTINE routine, PVOID context) {
    if (!work_item || !routine || work_item->Queued) return;
    if (!g_IrqDpcInit) {
        KiInitializeInterruptAndDpcSubsystem();
    }
    work_item->Routine = routine;
    work_item->Context = context;
    work_item->Queued  = TRUE;
    /* Hold a device reference while queued so device cannot disappear mid-callback */
    if (work_item->DeviceObject) {
        __sync_fetch_and_add(&work_item->DeviceObject->ReferenceCount, 1);
    }
    InsertTailList(&g_WorkItemQueueHead, &work_item->ListEntry);
}

ULONG KiDrainWorkItems(void) {
    if (!g_IrqDpcInit || IsListEmpty(&g_WorkItemQueueHead)) return 0;
    ASSERT_IRQL_LE(PASSIVE_LEVEL);
    ULONG count = 0;
    while (!IsListEmpty(&g_WorkItemQueueHead)) {
        PLIST_ENTRY entry = RemoveHeadList(&g_WorkItemQueueHead);
        PIO_WORKITEM wi = CONTAINING_RECORD(entry, IO_WORKITEM, ListEntry);
        InitializeListHead(&wi->ListEntry);
        wi->Queued = FALSE;
        PDEVICE_OBJECT dev = wi->DeviceObject;
        PIO_WORKITEM_ROUTINE fn = wi->Routine;
        PVOID ctx = wi->Context;
        if (fn) {
            fn(dev, ctx);
            count++;
        }
        if (dev) {
            __sync_fetch_and_sub(&dev->ReferenceCount, 1);
        }
    }
    return count;
}
