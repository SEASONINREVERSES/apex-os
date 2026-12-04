#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_io.h"

#define IO_POOL_TAG 0x206F4941U /* 'AIo ' */

static LIST_ENTRY g_DriverListHead;
static LIST_ENTRY g_DeviceListHead;

static int str_eq(PCSTR a, PCSTR b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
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
}

PDRIVER_OBJECT IoCreateDriver(PCSTR name) {
    PDRIVER_OBJECT drv = (PDRIVER_OBJECT)ExAllocatePoolWithTag(sizeof(DRIVER_OBJECT), IO_POOL_TAG);
    if (!drv) {
        return NULL;
    }
    drv->DriverName   = name ? name : "UnnamedDriver";
    drv->DeviceObject = NULL;
    drv->DriverUnload = NULL;
    drv->AddDevice    = NULL;
    for (ULONG i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i) {
        drv->MajorFunction[i] = io_invalid_device_request;
    }
    InsertTailList(&g_DriverListHead, &drv->DriverListEntry);
    return drv;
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
    dev->DeviceName      = device_name;
    dev->DeviceExtension = (extension_size > 0) ? (PVOID)(dev + 1) : NULL;

    InsertTailList(&g_DeviceListHead, &dev->DeviceListEntry);
    *out_device = dev;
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
    irp->StackLocations       = (PIO_STACK_LOCATION)(irp + 1);
    irp->CurrentStackLocation = &irp->StackLocations[stack_size];
    return irp;
}

void IoFreeIrp(PIRP irp) {
    if (irp) {
        ExFreePoolWithTag(irp, IO_POOL_TAG);
    }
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

NTSTATUS IoCallDriver(PDEVICE_OBJECT device, PIRP irp) {
    if (!device || !irp || irp->CurrentLocation <= 1) {
        return STATUS_INVALID_PARAMETER;
    }
    /* Contract Section 14.4: Advance stack pointer downward and invoke MajorFunction */
    irp->CurrentLocation--;
    irp->CurrentStackLocation--;
    irp->CurrentStackLocation->DeviceObject = device;

    UCHAR mj = irp->CurrentStackLocation->MajorFunction;
    if (mj > IRP_MJ_MAXIMUM_FUNCTION) {
        return STATUS_INVALID_PARAMETER;
    }
    return device->DriverObject->MajorFunction[mj](device, irp);
}

void IoCompleteRequest(PIRP irp) {
    if (!irp) return;

    /* Contract Section 14.4: Unwind stack locations upward invoking CompletionRoutines */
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
                    /* Halt unwind: driver retains IRP ownership */
                    return;
                }
            }
        }
    }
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
    irp->SystemBuffer = buffer;

    PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(irp);
    next->MajorFunction             = IRP_MJ_READ;
    next->Parameters.Read.Length    = length;
    next->Parameters.Read.ByteOffset = byte_offset;

    NTSTATUS st = IoCallDriver(device, irp);
    if (bytes_read) {
        *bytes_read = irp->IoStatus.Information;
    }
    if (NT_SUCCESS(st)) {
        st = irp->IoStatus.Status;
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
    PIRP irp = IoAllocateIrp((UCHAR)(device->StackSize + 1U));
    if (!irp) return STATUS_NO_MEMORY;

    irp->SystemBuffer = (PVOID)(uintptr_t)buffer;
    PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(irp);
    next->MajorFunction               = IRP_MJ_WRITE;
    next->Parameters.Write.Length     = length;
    next->Parameters.Write.ByteOffset = byte_offset;

    NTSTATUS st = IoCallDriver(device, irp);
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
    irp->SystemBuffer = out_buffer;

    PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(irp);
    next->MajorFunction                           = IRP_MJ_DEVICE_CONTROL;
    next->Parameters.DeviceIoControl.IoControlCode = ioctl_code;
    next->Parameters.DeviceIoControl.OutputBufferLength = out_length;

    NTSTATUS st = IoCallDriver(device, irp);
    if (NT_SUCCESS(st)) {
        st = irp->IoStatus.Status;
    }
    IoFreeIrp(irp);
    return st;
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
