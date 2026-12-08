#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_io.h"
#include "apex_drv.h"

#define IO_POOL_TAG 0x206F4941U /* 'AIo ' */

static LIST_ENTRY g_DriverListHead;
static LIST_ENTRY g_DeviceListHead;
static volatile ULONG g_CancelSpinLock = 0;
static volatile ULONG g_DoubleCompleteRejects = 0;

static int str_eq(PCSTR a, PCSTR b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void list_unlink(PLIST_ENTRY entry) {
    if (!entry || !entry->Flink || !entry->Blink) return;
    entry->Blink->Flink = entry->Flink;
    entry->Flink->Blink = entry->Blink;
    InitializeListHead(entry);
}

static NTSTATUS io_invalid_device_request(PDEVICE_OBJECT dev, PIRP irp) {
    UNUSED(dev);
    irp->IoStatus.Status      = STATUS_NOT_IMPLEMENTED;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp);
    return STATUS_NOT_IMPLEMENTED;
}

void IoInitializeManager(void) {
    InitializeListHead(&g_DriverListHead);
    InitializeListHead(&g_DeviceListHead);
    g_CancelSpinLock = 0;
    g_DoubleCompleteRejects = 0;
}

PDRIVER_OBJECT IoCreateDriver(PCSTR name) {
    PDRIVER_OBJECT drv = (PDRIVER_OBJECT)ExAllocatePoolWithTag(sizeof(DRIVER_OBJECT), IO_POOL_TAG);
    if (!drv) {
        return NULL;
    }
    uint8_t *raw = (uint8_t *)drv;
    for (SIZE_T i = 0; i < sizeof(DRIVER_OBJECT); ++i) raw[i] = 0;

    drv->DriverName     = name ? name : "UnnamedDriver";
    drv->DeviceObject   = NULL;
    drv->DriverUnload   = NULL;
    drv->AddDevice      = NULL;
    drv->FastIoDispatch = NULL;
    drv->Loaded         = TRUE;
    drv->Unloading      = FALSE;
    for (ULONG i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i) {
        drv->MajorFunction[i] = io_invalid_device_request;
    }
    InitializeListHead(&drv->DriverListEntry);
    InsertTailList(&g_DriverListHead, &drv->DriverListEntry);
    return drv;
}

NTSTATUS IoLoadDriver(PCSTR name, PDRIVER_INITIALIZE entry_fn, PDRIVER_OBJECT *out_driver) {
    if (!name || !entry_fn) {
        return STATUS_INVALID_PARAMETER;
    }
    PDRIVER_OBJECT drv = IoCreateDriver(name);
    if (!drv) {
        return STATUS_NO_MEMORY;
    }
    UNICODE_STRING reg_path = { 0, 0, NULL };
    NTSTATUS st = entry_fn(drv, &reg_path);
    if (!NT_SUCCESS(st)) {
        /* Rollback: delete any partially created devices and unlink/free driver */
        while (drv->DeviceObject != NULL) {
            IoDeleteDevice(drv->DeviceObject);
        }
        list_unlink(&drv->DriverListEntry);
        drv->Loaded = FALSE;
        ExFreePoolWithTag(drv, IO_POOL_TAG);
        if (out_driver) *out_driver = NULL;
        return st;
    }
    if (out_driver) {
        *out_driver = drv;
    }
    return STATUS_SUCCESS;
}

NTSTATUS IoUnloadDriver(PDRIVER_OBJECT driver) {
    if (!driver || !driver->Loaded) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!driver->DriverUnload) {
        return STATUS_NOT_IMPLEMENTED;
    }
    driver->Unloading = TRUE;
    driver->DriverUnload(driver);

    /* Ensure no dangling device objects remain */
    while (driver->DeviceObject != NULL) {
        IoDeleteDevice(driver->DeviceObject);
    }
    list_unlink(&driver->DriverListEntry);
    driver->Loaded = FALSE;
    ExFreePoolWithTag(driver, IO_POOL_TAG);
    return STATUS_SUCCESS;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver,
                        ULONG extension_size,
                        PCSTR device_name,
                        ULONG flags,
                        PDEVICE_OBJECT *out_device) {
    if (!driver || !out_device) {
        return STATUS_INVALID_PARAMETER;
    }
    SIZE_T total = sizeof(DEVICE_OBJECT) + extension_size;
    PDEVICE_OBJECT dev = (PDEVICE_OBJECT)ExAllocatePoolWithTag(total, IO_POOL_TAG);
    if (!dev) {
        return STATUS_NO_MEMORY;
    }
    uint8_t *raw = (uint8_t *)dev;
    for (SIZE_T i = 0; i < total; ++i) raw[i] = 0;

    dev->DriverObject    = driver;
    dev->NextDevice      = driver->DeviceObject;
    driver->DeviceObject = dev;
    dev->AttachedDevice  = NULL;
    dev->Vpb             = NULL;
    dev->Flags           = flags;
    dev->StackSize       = 1;
    dev->ReferenceCount  = 1;
    dev->DeviceExtension = (extension_size > 0) ? (PVOID)(dev + 1) : NULL;
    if (device_name) {
        SIZE_T i = 0;
        while (device_name[i] && i + 1 < sizeof(dev->DeviceNameBuf)) {
            dev->DeviceNameBuf[i] = device_name[i];
            i++;
        }
        dev->DeviceNameBuf[i] = '\0';
        dev->DeviceName = dev->DeviceNameBuf;
    } else {
        dev->DeviceName = NULL;
    }

    InitializeListHead(&dev->DeviceListEntry);
    InsertTailList(&g_DeviceListHead, &dev->DeviceListEntry);
    *out_device = dev;
    return STATUS_SUCCESS;
}

NTSTATUS IoCreateDeviceWdm(PDRIVER_OBJECT driver,
                           ULONG extension_size,
                           PUNICODE_STRING device_name,
                           ULONG device_type,
                           ULONG device_characteristics,
                           BOOLEAN exclusive,
                           PDEVICE_OBJECT *out_device) {
    UNUSED(exclusive);
    char ascii_name[64];
    PCSTR name_ptr = NULL;
    if (device_name && device_name->Buffer && device_name->Length > 0) {
        ULONG chars = device_name->Length / sizeof(WCHAR);
        if (chars >= sizeof(ascii_name)) {
            chars = (ULONG)(sizeof(ascii_name) - 1U);
        }
        for (ULONG i = 0; i < chars; ++i) {
            WCHAR ch = device_name->Buffer[i];
            ascii_name[i] = (ch < 128U) ? (char)ch : '?';
        }
        ascii_name[chars] = '\0';
        name_ptr = ascii_name;
    }
    PDEVICE_OBJECT dev = NULL;
    NTSTATUS st = IoCreateDevice(driver, extension_size, name_ptr, 0, &dev);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    dev->DeviceType      = device_type;
    dev->Characteristics = device_characteristics;
    *out_device          = dev;
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT source_device,
                                           PDEVICE_OBJECT target_device) {
    if (!source_device || !target_device) {
        return NULL;
    }
    PDEVICE_OBJECT top = target_device;
    while (top->AttachedDevice != NULL) {
        top = top->AttachedDevice;
    }
    top->AttachedDevice      = source_device;
    source_device->StackSize = (UCHAR)(top->StackSize + 1U);
    return top;
}

void IoDetachDevice(PDEVICE_OBJECT target_device) {
    if (!target_device) return;
    target_device->AttachedDevice = NULL;
}

void IoDeleteDevice(PDEVICE_OBJECT device_object) {
    if (!device_object) return;
    PDRIVER_OBJECT drv = device_object->DriverObject;
    if (drv) {
        PDEVICE_OBJECT *pp = &drv->DeviceObject;
        while (*pp) {
            if (*pp == device_object) {
                *pp = device_object->NextDevice;
                break;
            }
            pp = &(*pp)->NextDevice;
        }
    }
    /* Clear any lower device pointing AttachedDevice to us */
    for (PLIST_ENTRY e = g_DeviceListHead.Flink; e != &g_DeviceListHead; e = e->Flink) {
        PDEVICE_OBJECT other = CONTAINING_RECORD(e, DEVICE_OBJECT, DeviceListEntry);
        if (other->AttachedDevice == device_object) {
            other->AttachedDevice = NULL;
        }
    }
    list_unlink(&device_object->DeviceListEntry);
    ExFreePoolWithTag(device_object, IO_POOL_TAG);
}

PDEVICE_OBJECT IoGetDeviceByName(PCSTR device_name) {
    if (!device_name) return NULL;
    for (PLIST_ENTRY e = g_DeviceListHead.Flink; e != &g_DeviceListHead; e = e->Flink) {
        PDEVICE_OBJECT dev = CONTAINING_RECORD(e, DEVICE_OBJECT, DeviceListEntry);
        if (dev->DeviceName && str_eq(dev->DeviceName, device_name)) {
            return dev;
        }
    }
    return NULL;
}

PIRP IoAllocateIrp(UCHAR stack_size) {
    if (stack_size == 0) stack_size = 1;
    SIZE_T total = sizeof(IRP) + (SIZE_T)stack_size * sizeof(IO_STACK_LOCATION);
    PIRP irp = (PIRP)ExAllocatePoolWithTag(total, IO_POOL_TAG);
    if (!irp) {
        return NULL;
    }
    uint8_t *raw = (uint8_t *)irp;
    for (SIZE_T i = 0; i < total; ++i) raw[i] = 0;

    irp->StackCount           = stack_size;
    irp->CurrentLocation      = (UCHAR)(stack_size + 1U);
    irp->State                = IRP_STATE_ALLOCATED;
    irp->StackLocations       = (PIO_STACK_LOCATION)(irp + 1);
    irp->CurrentStackLocation = &irp->StackLocations[stack_size];
    return irp;
}

void IoFreeIrp(PIRP irp) {
    if (!irp) return;
    irp->State = IRP_STATE_FREED;
    ExFreePoolWithTag(irp, IO_POOL_TAG);
}

PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP irp) {
    return irp->CurrentStackLocation;
}

PIO_STACK_LOCATION IoGetNextIrpStackLocation(PIRP irp) {
    return irp->CurrentStackLocation - 1;
}

void IoSetCompletionRoutine(PIRP irp,
                            PIO_COMPLETION_ROUTINE routine,
                            PVOID context,
                            BOOLEAN on_success,
                            BOOLEAN on_error,
                            BOOLEAN on_cancel) {
    PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(irp);
    next->CompletionRoutine = routine;
    next->Context           = context;
    next->Control           = 0;
    if (on_success) next->Control |= SL_INVOKE_ON_SUCCESS;
    if (on_error)   next->Control |= SL_INVOKE_ON_ERROR;
    if (on_cancel)  next->Control |= SL_INVOKE_ON_CANCEL;
}

void IoMarkIrpPending(PIRP irp) {
    IoGetCurrentIrpStackLocation(irp)->Control |= SL_PENDING_RETURNED;
}

void IoAcquireCancelSpinLock(KIRQL *out_irql) {
    KIRQL old = KeGetCurrentIrql();
    while (__sync_lock_test_and_set(&g_CancelSpinLock, 1U) != 0U) {
        /* Uniprocessor spin */
    }
    if (out_irql) *out_irql = old;
}

void IoReleaseCancelSpinLock(KIRQL old_irql) {
    UNUSED(old_irql);
    __sync_lock_release(&g_CancelSpinLock);
}

PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL cancel_routine) {
    if (!irp) return NULL;
    return __sync_lock_test_and_set(&irp->CancelRoutine, cancel_routine);
}

BOOLEAN IoCancelIrp(PIRP irp) {
    if (!irp) return FALSE;
    KIRQL old_irql = PASSIVE_LEVEL;
    IoAcquireCancelSpinLock(&old_irql);
    irp->Cancel = TRUE;
    PDRIVER_CANCEL cancel_fn = __sync_lock_test_and_set(&irp->CancelRoutine, NULL);
    if (!cancel_fn) {
        IoReleaseCancelSpinLock(old_irql);
        return FALSE;
    }
    irp->CancelIrql = old_irql;
    PDEVICE_OBJECT dev = (irp->CurrentLocation <= irp->StackCount)
                             ? irp->CurrentStackLocation->DeviceObject
                             : NULL;
    /* NT WDM contract: CancelRoutine is called with cancel spinlock held and must release it */
    cancel_fn(dev, irp);
    return TRUE;
}

NTSTATUS IoCallDriver(PDEVICE_OBJECT device, PIRP irp) {
    if (!device || !irp || irp->CurrentLocation <= 1) {
        return STATUS_INVALID_PARAMETER;
    }
    irp->State = IRP_STATE_IN_FLIGHT;
    irp->CurrentLocation--;
    irp->CurrentStackLocation--;
    irp->CurrentStackLocation->DeviceObject = device;

    UCHAR mj = irp->CurrentStackLocation->MajorFunction;
    if (mj > IRP_MJ_MAXIMUM_FUNCTION) {
        return STATUS_INVALID_PARAMETER;
    }
    return device->DriverObject->MajorFunction[mj](device, irp);
}

ULONG IoGetDoubleCompleteRejectCount(void) {
    return g_DoubleCompleteRejects;
}

void IoResetDoubleCompleteRejectCount(void) {
    g_DoubleCompleteRejects = 0;
}

void IoCompleteRequestEx(PIRP irp, UCHAR priority_boost) {
    UNUSED(priority_boost);
    if (!irp) return;

    /* M32 Double-Completion Guard */
    if (irp->State == IRP_STATE_COMPLETED || irp->State == IRP_STATE_FREED) {
        __sync_fetch_and_add(&g_DoubleCompleteRejects, 1U);
        return;
    }
    irp->State = IRP_STATE_COMPLETED;
    (void)__sync_lock_test_and_set(&irp->CancelRoutine, NULL);

    while (irp->CurrentLocation <= irp->StackCount) {
        PIO_STACK_LOCATION loc = irp->CurrentStackLocation;
        if (loc->Control & SL_PENDING_RETURNED) {
            irp->PendingReturned = TRUE;
        }
        PIO_COMPLETION_ROUTINE routine = loc->CompletionRoutine;
        PVOID ctx                      = loc->Context;
        UCHAR ctrl                     = loc->Control;
        PDEVICE_OBJECT dev             = loc->DeviceObject;

        irp->CurrentLocation++;
        irp->CurrentStackLocation++;

        if (routine) {
            BOOLEAN ok  = NT_SUCCESS(irp->IoStatus.Status);
            BOOLEAN run = (ok && (ctrl & SL_INVOKE_ON_SUCCESS)) ||
                          (!ok && (ctrl & SL_INVOKE_ON_ERROR))  ||
                          (irp->Cancel && (ctrl & SL_INVOKE_ON_CANCEL));
            if (run) {
                NTSTATUS st = routine(dev, irp, ctx);
                if (st == STATUS_MORE_PROCESSING_REQUIRED) {
                    /* Driver retains ownership and may re-complete later */
                    irp->State = IRP_STATE_IN_FLIGHT;
                    return;
                }
            }
        }
    }

    if (irp->UserEvent) {
        irp->UserEvent->Signaled = 1U;
    }
}

void IoCompleteRequest(PIRP irp) {
    IoCompleteRequestEx(irp, 0);
}

static ULONG io_drain_deferred(void) {
#if defined(__x86_64__) || defined(APEX_HOST_BUILD)
    return KiDrainDpcQueue() + KiDrainWorkItems();
#else
    return 0U;
#endif
}

static NTSTATUS io_sync_wait_pending(PIRP irp, KEVENT *ev) {
    ULONG spins = 0;
    while (!ev->Signaled && spins < 1024U) {
        /* Drive queued DPCs / work items so async lower drivers complete */
        ULONG drained = io_drain_deferred();
        if (ev->Signaled) break;
        if (drained == 0U) {
            spins++;
        }
    }
    return ev->Signaled ? irp->IoStatus.Status : STATUS_DEVICE_BUSY;
}

NTSTATUS IoSynchronousRead(PDEVICE_OBJECT device,
                           ULONGLONG byte_offset,
                           PVOID buffer,
                           ULONG length,
                           ULONG *bytes_read) {
    if (!device || !buffer || length == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    PIRP irp = IoAllocateIrp(device->StackSize);
    if (!irp) {
        return STATUS_NO_MEMORY;
    }
    KEVENT done_ev = { 0U, TRUE };
    irp->UserEvent    = &done_ev;
    irp->SystemBuffer = buffer;

    PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(irp);
    next->MajorFunction              = IRP_MJ_READ;
    next->Parameters.Read.Length     = length;
    next->Parameters.Read.ByteOffset = byte_offset;

    NTSTATUS st = IoCallDriver(device, irp);
    if (st == STATUS_PENDING) {
        st = io_sync_wait_pending(irp, &done_ev);
        if (st == STATUS_DEVICE_BUSY) {
            /* Do NOT free an IRP still owned by an incomplete lower driver */
            return STATUS_PENDING;
        }
    } else if (NT_SUCCESS(st)) {
        st = irp->IoStatus.Status;
    }
    if (bytes_read) {
        *bytes_read = (ULONG)irp->IoStatus.Information;
    }
    IoFreeIrp(irp);
    return st;
}

NTSTATUS IoSynchronousWrite(PDEVICE_OBJECT device,
                            ULONGLONG byte_offset,
                            const void *buffer,
                            ULONG length,
                            ULONG *bytes_written) {
    if (!device || !buffer || length == 0) {
        return STATUS_INVALID_PARAMETER;
    }
    PIRP irp = IoAllocateIrp(device->StackSize);
    if (!irp) return STATUS_NO_MEMORY;

    KEVENT done_ev = { 0U, TRUE };
    irp->UserEvent    = &done_ev;
    irp->SystemBuffer = (PVOID)(uintptr_t)buffer;
    PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(irp);
    next->MajorFunction               = IRP_MJ_WRITE;
    next->Parameters.Write.Length     = length;
    next->Parameters.Write.ByteOffset = byte_offset;

    NTSTATUS st = IoCallDriver(device, irp);
    if (st == STATUS_PENDING) {
        st = io_sync_wait_pending(irp, &done_ev);
        if (st == STATUS_DEVICE_BUSY) {
            return STATUS_PENDING;
        }
    } else if (NT_SUCCESS(st)) {
        st = irp->IoStatus.Status;
    }
    if (bytes_written) {
        *bytes_written = (ULONG)irp->IoStatus.Information;
    }
    IoFreeIrp(irp);
    return st;
}

NTSTATUS IoSynchronousDeviceControl(PDEVICE_OBJECT device,
                                    ULONG ioctl_code,
                                    PVOID out_buffer,
                                    ULONG out_length) {
    if (!device) {
        return STATUS_INVALID_PARAMETER;
    }
    PIRP irp = IoAllocateIrp(device->StackSize);
    if (!irp) {
        return STATUS_NO_MEMORY;
    }
    KEVENT done_ev = { 0U, TRUE };
    irp->UserEvent    = &done_ev;
    irp->SystemBuffer = out_buffer;

    PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(irp);
    next->MajorFunction                           = IRP_MJ_DEVICE_CONTROL;
    next->Parameters.DeviceIoControl.IoControlCode = ioctl_code;
    next->Parameters.DeviceIoControl.OutputBufferLength = out_length;

    NTSTATUS st = IoCallDriver(device, irp);
    if (st == STATUS_PENDING) {
        st = io_sync_wait_pending(irp, &done_ev);
        if (st == STATUS_DEVICE_BUSY) {
            return STATUS_PENDING;
        }
    } else if (NT_SUCCESS(st)) {
        st = irp->IoStatus.Status;
    }
    IoFreeIrp(irp);
    return st;
}

/* ============================================================================
 * M32 IO_REMOVE_LOCK (Clean-Room MIT Implementation Matching NT Contract)
 * ============================================================================ */
void IoInitializeRemoveLock(PIO_REMOVE_LOCK lock, ULONG allocate_tag,
                            ULONG max_locked_minutes, ULONG high_watermark) {
    UNUSED(max_locked_minutes);
    UNUSED(high_watermark);
    if (!lock) return;
    lock->IoCount              = 1; /* Base bias held until ReleaseAndWait */
    lock->Removed              = FALSE;
    lock->AllocateTag          = allocate_tag;
    lock->RemoveEvent.Signaled = 0;
    lock->RemoveEvent.ManualReset = TRUE;
    lock->AcquireCount         = 0;
    lock->ReleaseCount         = 0;
}

NTSTATUS IoAcquireRemoveLock(PIO_REMOVE_LOCK lock, PVOID tag) {
    UNUSED(tag);
    if (!lock) return STATUS_INVALID_PARAMETER;
    LONG val = __sync_add_and_fetch(&lock->IoCount, 1);
    if (lock->Removed) {
        if (__sync_sub_and_fetch(&lock->IoCount, 1) == 0) {
            lock->RemoveEvent.Signaled = 1U;
        }
        return STATUS_DELETE_PENDING;
    }
    if (val <= 0) {
        return STATUS_DELETE_PENDING;
    }
    lock->AcquireCount++;
    return STATUS_SUCCESS;
}

void IoReleaseRemoveLock(PIO_REMOVE_LOCK lock, PVOID tag) {
    UNUSED(tag);
    if (!lock) return;
    lock->ReleaseCount++;
    if (__sync_sub_and_fetch(&lock->IoCount, 1) == 0) {
        lock->RemoveEvent.Signaled = 1U;
    }
}

void IoReleaseRemoveLockAndWait(PIO_REMOVE_LOCK lock, PVOID tag) {
    UNUSED(tag);
    if (!lock) return;
    lock->Removed = TRUE;
    /* Release the caller's acquire and the initial base bias */
    __sync_sub_and_fetch(&lock->IoCount, 1);
    if (__sync_sub_and_fetch(&lock->IoCount, 1) > 0) {
        ULONG spins = 0;
        while (!lock->RemoveEvent.Signaled && spins < 1024U) {
            io_drain_deferred();
            if (lock->IoCount <= 0) {
                lock->RemoveEvent.Signaled = 1U;
                break;
            }
            spins++;
        }
    } else {
        lock->RemoveEvent.Signaled = 1U;
    }
}

void IoDumpDriversAndDevices(void) {
    HalDisplayString("Loaded Kernel Drivers:\n");
    for (PLIST_ENTRY e = g_DriverListHead.Flink; e != &g_DriverListHead; e = e->Flink) {
        PDRIVER_OBJECT drv = CONTAINING_RECORD(e, DRIVER_OBJECT, DriverListEntry);
        HalDisplayString("  Driver: ");
        HalDisplayString(drv->DriverName);
        HalDisplayString("\n");
    }
    HalDisplayString("Registered Device Objects:\n");
    for (PLIST_ENTRY e = g_DeviceListHead.Flink; e != &g_DeviceListHead; e = e->Flink) {
        PDEVICE_OBJECT dev = CONTAINING_RECORD(e, DEVICE_OBJECT, DeviceListEntry);
        HalDisplayString("  ");
        HalDisplayString(dev->DeviceName ? dev->DeviceName : "(unnamed)");
        HalDisplayString(" [Driver=");
        HalDisplayString(dev->DriverObject->DriverName);
        HalDisplayString(", StackSize=");
        HalPrintDec(dev->StackSize);
        if (dev->Vpb && dev->Vpb->DeviceObject) {
            HalDisplayString(", MountedFS=");
            HalDisplayString(dev->Vpb->DeviceObject->DriverObject->DriverName);
        }
        HalDisplayString("]\n");
    }
}
