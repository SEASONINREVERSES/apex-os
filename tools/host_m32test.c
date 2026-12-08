#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_io.h"
#include "apex_drv.h"

/* ============================================================================
 * Host HAL / VMM / Pool / PCI Mock Backing for Real M32 Production Sources
 * ============================================================================ */
static KIRQL   g_HostIrql       = PASSIVE_LEVEL;
static SIZE_T  g_HostAllocBytes = 0;
static ULONG   g_HostAllocCount = 0;
static uint64_t g_HostLastPteFlags = 0;
static BOOLEAN g_HostFailTranslate = FALSE;
static uint64_t g_HostTranslateFlags = 0x07ULL; /* Present | RW | User */

typedef struct _HOST_ALLOC_HDR {
    SIZE_T Size;
    ULONG  Tag;
    ULONG  Magic;
} HOST_ALLOC_HDR;

#define HOST_ALLOC_MAGIC 0x32334D41U

void HalDisplayString(PCSTR text) { (void)text; }
void HalPutChar(char c) { (void)c; }
void HalPrintHex(ULONG v) { (void)v; }
void HalPrintDec(ULONG v) { (void)v; }
void HalEnableSystemInterrupt(ULONG irq) { (void)irq; }
ULONGLONG KeQuerySystemTicks(void) { return 1ULL; }

KIRQL KeGetCurrentIrql(void) { return g_HostIrql; }
KIRQL KeRaiseIrql64(KIRQL new_irql) {
    KIRQL old = g_HostIrql;
    if (new_irql > g_HostIrql) g_HostIrql = new_irql;
    return old;
}
void KeLowerIrql64(KIRQL old_irql) { g_HostIrql = old_irql; }

void ExInitializePool(void) {
    g_HostAllocBytes = 0;
    g_HostAllocCount = 0;
}

PVOID ExAllocatePoolWithTag(SIZE_T num_bytes, ULONG tag) {
    if (num_bytes == 0) return NULL;
    HOST_ALLOC_HDR *h = (HOST_ALLOC_HDR *)calloc(1, sizeof(HOST_ALLOC_HDR) + num_bytes);
    if (!h) return NULL;
    h->Size  = num_bytes;
    h->Tag   = tag;
    h->Magic = HOST_ALLOC_MAGIC;
    g_HostAllocBytes += num_bytes;
    g_HostAllocCount++;
    return (PVOID)(h + 1);
}

void ExFreePoolWithTag(PVOID ptr, ULONG tag) {
    if (!ptr) return;
    HOST_ALLOC_HDR *h = ((HOST_ALLOC_HDR *)ptr) - 1;
    if (h->Magic != HOST_ALLOC_MAGIC) {
        fprintf(stderr, "[HOST_M32TEST] FATAL: double-free or corrupt pool header!\n");
        exit(2);
    }
    if (tag != 0 && h->Tag != tag) {
        fprintf(stderr, "[HOST_M32TEST] FATAL: pool tag mismatch!\n");
        exit(2);
    }
    h->Magic = 0;
    g_HostAllocBytes -= h->Size;
    g_HostAllocCount--;
    free(h);
}

BOOLEAN Mm64TranslateVaToPhys(uint64_t va, uint64_t *out_phys, uint64_t *out_flags) {
    if (g_HostFailTranslate || va == 0ULL) return FALSE;
    if (out_phys)  *out_phys  = (va & 0x0FFFFFFFULL); /* deterministic <256 MiB phys */
    if (out_flags) *out_flags = g_HostTranslateFlags;
    return TRUE;
}

NTSTATUS Mm64MapPage(uint64_t va, uint64_t phys, uint64_t flags) {
    (void)va; (void)phys;
    g_HostLastPteFlags = flags;
    return STATUS_SUCCESS;
}

void Mm64UnmapPage(uint64_t va) {
    (void)va;
    g_HostLastPteFlags = 0;
}

typedef struct _HOST_DMA_BLOCK {
    uint64_t Phys;
    void    *Ptr;
    ULONG    Pages;
    BOOLEAN  InUse;
} HOST_DMA_BLOCK;

static HOST_DMA_BLOCK g_HostDma[16];
static ULONG g_HostDmaActive = 0;

uint64_t Mm64AllocContiguousPhys(ULONG page_count, uint64_t max_phys, uint64_t boundary) {
    (void)boundary;
    if (page_count == 0 || page_count > 64U) return 0;
    void *ptr = NULL;
    if (posix_memalign(&ptr, 4096, (size_t)page_count * 4096U) != 0 || !ptr) return 0;
    memset(ptr, 0, (size_t)page_count * 4096U);
    uint64_t phys = (uint64_t)(uintptr_t)ptr;
    if (max_phys != 0 && max_phys < 0x100000000ULL) {
        /* Host pointers may be >4 GiB; verify allocator enforces max_phys contract */
        if (max_phys < 0x10000ULL) {
            free(ptr);
            return 0;
        }
    }
    for (int i = 0; i < 16; ++i) {
        if (!g_HostDma[i].InUse) {
            g_HostDma[i].InUse = TRUE;
            g_HostDma[i].Phys  = phys;
            g_HostDma[i].Ptr   = ptr;
            g_HostDma[i].Pages = page_count;
            g_HostDmaActive++;
            return phys;
        }
    }
    free(ptr);
    return 0;
}

void Mm64FreeContiguousPhys(uint64_t phys, ULONG page_count) {
    (void)page_count;
    for (int i = 0; i < 16; ++i) {
        if (g_HostDma[i].InUse && g_HostDma[i].Phys == phys) {
            free(g_HostDma[i].Ptr);
            g_HostDma[i].InUse = FALSE;
            g_HostDmaActive--;
            return;
        }
    }
}

/* ============================================================================
 * Mock PCI Config Space (Multi-function, 32-bit I/O BAR, 32/64-bit MMIO BARs)
 * ============================================================================ */
static uint32_t g_MockPciBar0 = 0xE0000008U; /* 32-bit prefetchable MMIO, 16 MiB */
static uint32_t g_MockPciBar1 = 0x0000C001U; /* 32-bit I/O port, 256 B */
static uint32_t g_MockPciBar2 = 0xF0000004U; /* 64-bit MMIO low, 64 KiB */
static uint32_t g_MockPciBar3 = 0x00000001U; /* 64-bit MMIO high (0x1_F000_0000) */
static uint32_t g_MockPciCmd  = 0x00000000U;
static BOOLEAN  g_Bar0Probe = FALSE, g_Bar1Probe = FALSE, g_Bar2Probe = FALSE, g_Bar3Probe = FALSE;

static uint32_t mock_pci_read32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off) {
    if (bus == 0 && dev == 2 && func == 0) {
        switch (off) {
            case 0x00: return (0x1111U << 16) | 0x1234U; /* BGA VGA */
            case 0x04: return g_MockPciCmd;
            case 0x08: return 0x03000000U; /* Display/VGA */
            case 0x0C: return 0x00800000U; /* Multi-function Type 0 */
            case 0x10: return g_Bar0Probe ? 0xFF000008U : g_MockPciBar0;
            case 0x14: return g_Bar1Probe ? 0xFFFFFF01U : g_MockPciBar1;
            case 0x18: return g_Bar2Probe ? 0xFFFF0004U : g_MockPciBar2;
            case 0x1C: return g_Bar3Probe ? 0xFFFFFFFFU : g_MockPciBar3;
            case 0x3C: return 0x0000010BU; /* PIN A, IRQ 11 */
            default:   return 0U;
        }
    }
    if (bus == 0 && dev == 2 && func == 1) {
        switch (off) {
            case 0x00: return (0x100EU << 16) | 0x8086U; /* Intel E1000 */
            case 0x08: return 0x02000000U; /* Network/Ethernet */
            case 0x0C: return 0x00000000U;
            case 0x3C: return 0x0000020AU; /* PIN B, IRQ 10 */
            default:   return 0U;
        }
    }
    return 0xFFFFFFFFU;
}

static void mock_pci_write32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off, uint32_t val) {
    if (bus == 0 && dev == 2 && func == 0) {
        if (off == 0x04) g_MockPciCmd = val;
        else if (off == 0x10) g_Bar0Probe = (val == 0xFFFFFFFFU);
        else if (off == 0x14) g_Bar1Probe = (val == 0xFFFFFFFFU);
        else if (off == 0x18) g_Bar2Probe = (val == 0xFFFFFFFFU);
        else if (off == 0x1C) g_Bar3Probe = (val == 0xFFFFFFFFU);
    }
}

/* ============================================================================
 * Test Helpers & Assertions
 * ============================================================================ */
static int g_TestsPassed = 0;
static int g_TestsFailed = 0;

#define CHECK(cond, name) do { \
    if (cond) { g_TestsPassed++; } \
    else { fprintf(stderr, "[FAIL] %s (line %d)\n", (name), __LINE__); g_TestsFailed++; } \
} while (0)

typedef struct _H_FILE_STD_INFO {
    int64_t AllocationSize;
    int64_t EndOfFile;
    ULONG   NumberOfLinks;
    BOOLEAN DeletePending;
    BOOLEAN Directory;
} H_FILE_STD_INFO;

typedef BOOLEAN (*H_FAST_IO_FN)(PFILE_OBJECT, int64_t *, ULONG, BOOLEAN, ULONG, PVOID, PIO_STATUS_BLOCK, PDEVICE_OBJECT);
typedef struct _H_FAST_IO_DISPATCH {
    ULONG        SizeOfFastIoDispatch;
    H_FAST_IO_FN FastIoRead;
    H_FAST_IO_FN FastIoWrite;
} H_FAST_IO_DISPATCH;

static NTSTATUS failing_entry(PDRIVER_OBJECT drv, PUNICODE_STRING reg) {
    (void)reg;
    PDEVICE_OBJECT d = NULL;
    IoCreateDevice(drv, 16, "\\Device\\PartialFail", 0, &d);
    return STATUS_UNSUCCESSFUL;
}

static KDPC g_PendingDpc;
static PIRP g_PendingIrp = NULL;
static void pending_complete_dpc(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2) {
    (void)dpc; (void)ctx; (void)a1; (void)a2;
    if (g_PendingIrp) {
        g_PendingIrp->IoStatus.Status      = STATUS_SUCCESS;
        g_PendingIrp->IoStatus.Information = 42U;
        IoCompleteRequest(g_PendingIrp);
        g_PendingIrp = NULL;
    }
}

static NTSTATUS pending_read_dispatch(PDEVICE_OBJECT dev, PIRP irp) {
    (void)dev;
    IoMarkIrpPending(irp);
    g_PendingIrp = irp;
    KeInitializeDpc(&g_PendingDpc, pending_complete_dpc, NULL);
    KeInsertQueueDpc(&g_PendingDpc, NULL, NULL);
    return STATUS_PENDING;
}

static void pending_unload(PDRIVER_OBJECT drv) {
    if (drv->DeviceObject) IoDeleteDevice(drv->DeviceObject);
}

static NTSTATUS pending_entry(PDRIVER_OBJECT drv, PUNICODE_STRING reg) {
    (void)reg;
    PDEVICE_OBJECT dev = NULL;
    NTSTATUS st = IoCreateDevice(drv, 0, "\\Device\\AsyncTest", 0, &dev);
    if (!NT_SUCCESS(st)) return st;
    drv->MajorFunction[IRP_MJ_READ] = pending_read_dispatch;
    drv->DriverUnload = pending_unload;
    return STATUS_SUCCESS;
}

static void cancel_routine_cb(PDEVICE_OBJECT dev, PIRP irp) {
    (void)dev;
    IoReleaseCancelSpinLock(irp->CancelIrql);
    irp->IoStatus.Status      = STATUS_CANCELLED;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp);
}

static int g_Isr1Hits = 0, g_Isr2Hits = 0, g_DpcOrder = 0, g_WiHits = 0;
static BOOLEAN isr1(PKINTERRUPT i, PVOID c) { (void)i; (void)c; g_Isr1Hits++; return FALSE; }
static BOOLEAN isr2(PKINTERRUPT i, PVOID c) { (void)i; (void)c; g_Isr2Hits++; return TRUE; }
static void dpc_cb(PKDPC d, PVOID c, PVOID a1, PVOID a2) {
    (void)d; (void)c; (void)a2;
    g_DpcOrder = g_DpcOrder * 10 + (int)(uintptr_t)a1;
}
static void wi_cb(PDEVICE_OBJECT dev, PVOID c) { (void)dev; (void)c; g_WiHits++; }

int main(void) {
    ExInitializePool();
    ObInitializeObjectManager();
    IoInitializeManager();
    KiInitializeInterruptAndDpcSubsystem();
    SIZE_T base_bytes = g_HostAllocBytes;

    /* T01-T03: Driver load rollback + ReactOS unmodified null.c full lifecycle */
    PDRIVER_OBJECT bad_drv = NULL;
    CHECK(!NT_SUCCESS(IoLoadDriver("fail.sys", failing_entry, &bad_drv)), "M32-T01 DriverEntry fail status");
    CHECK(IoGetDeviceByName("\\Device\\PartialFail") == NULL, "M32-T01 rollback deletes partial device");

    PDRIVER_OBJECT null_drv = NULL;
    CHECK(NT_SUCCESS(IoLoadDriver("null.sys", RosNullDriverEntry, &null_drv)), "M32-T02 ReactOS null.c load");
    PDEVICE_OBJECT null_dev = IoGetDeviceByName("\\Device\\Null");
    CHECK(null_dev != NULL && null_drv->FastIoDispatch != NULL, "M32-T02 \\Device\\Null registered");

    FILE_OBJECT fobj;
    memset(&fobj, 0, sizeof(fobj));
    fobj.DeviceObject = null_dev;
    fobj.Flags        = FO_SYNCHRONOUS_IO;

    PIRP irp = IoAllocateIrp(null_dev->StackSize);
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_CREATE;
    sp->FileObject    = &fobj;
    CHECK(NT_SUCCESS(IoCallDriver(null_dev, irp)) && fobj.PrivateCacheMap == (PVOID)1, "M32-T02 Null CREATE");
    IoFreeIrp(irp);

    irp = IoAllocateIrp(null_dev->StackSize);
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_READ;
    sp->Parameters.Read.Length = 100;
    sp->FileObject = &fobj;
    CHECK(IoCallDriver(null_dev, irp) == STATUS_END_OF_FILE && irp->IoStatus.Information == 0, "M32-T02 Null READ EOF");
    IoResetDoubleCompleteRejectCount();
    IoCompleteRequest(irp);
    CHECK(IoGetDoubleCompleteRejectCount() == 1U, "M32-T06 Double-completion rejected");
    IoFreeIrp(irp);

    irp = IoAllocateIrp(null_dev->StackSize);
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_WRITE;
    sp->Parameters.Write.Length = 256;
    sp->FileObject = &fobj;
    CHECK(NT_SUCCESS(IoCallDriver(null_dev, irp)) && irp->IoStatus.Information == 256, "M32-T02 Null WRITE");
    IoFreeIrp(irp);

    H_FILE_STD_INFO sinfo;
    irp = IoAllocateIrp(null_dev->StackSize);
    irp->AssociatedIrp.SystemBuffer = &sinfo;
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_QUERY_INFORMATION;
    sp->Parameters.QueryFile.Length = (ULONG)sizeof(sinfo);
    sp->Parameters.QueryFile.FileInformationClass = 5U; /* FileStandardInformation */
    sp->FileObject = &fobj;
    CHECK(NT_SUCCESS(IoCallDriver(null_dev, irp)) && sinfo.NumberOfLinks == 1U, "M32-T02 Null QUERY_INFO valid");
    IoFreeIrp(irp);

    irp = IoAllocateIrp(null_dev->StackSize);
    irp->AssociatedIrp.SystemBuffer = &sinfo;
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_QUERY_INFORMATION;
    sp->Parameters.QueryFile.Length = (ULONG)sizeof(sinfo);
    sp->Parameters.QueryFile.FileInformationClass = 1U; /* Invalid class */
    sp->FileObject = &fobj;
    CHECK(IoCallDriver(null_dev, irp) == STATUS_INVALID_INFO_CLASS, "M32-T02 Null QUERY_INFO invalid class");
    IoFreeIrp(irp);

    H_FAST_IO_DISPATCH *fio = (H_FAST_IO_DISPATCH *)null_drv->FastIoDispatch;
    IO_STATUS_BLOCK iosb = { 0, 0 };
    int64_t off0 = 0;
    CHECK(fio->FastIoRead(&fobj, &off0, 16, TRUE, 0, NULL, &iosb, null_dev) &&
          iosb.Status == STATUS_END_OF_FILE && iosb.Information == 0, "M32-T02 Null FastIoRead");
    CHECK(fio->FastIoWrite(&fobj, &off0, 99, TRUE, 0, NULL, &iosb, null_dev) &&
          iosb.Status == STATUS_SUCCESS && iosb.Information == 99, "M32-T02 Null FastIoWrite");

    /* T04-T05: Object Manager ObTypeDriver/Device/File + GrantedAccess enforcement */
    PVOID ob_dev = NULL;
    CHECK(NT_SUCCESS(ObCreateObject(ObTypeDevice, 32, "M32ObDev", 0, &ob_dev)), "M32-T04 ObTypeDevice create");
    CHECK(NT_SUCCESS(ObInsertObject(ob_dev, "\\Device")), "M32-T04 ObInsertObject \\Device");
    HANDLE_TABLE htbl;
    ObInitializeHandleTable(&htbl);
    HANDLE hdev = 0;
    CHECK(NT_SUCCESS(ObCreateHandle(&htbl, ob_dev, GENERIC_READ, &hdev)), "M32-T04 ObCreateHandle READ");
    PVOID out_b = NULL;
    CHECK(ObReferenceObjectByHandleWithAccess(&htbl, hdev, ObTypeDevice, GENERIC_WRITE, &out_b) == STATUS_ACCESS_DENIED,
          "M32-T05 GrantedAccess denies WRITE on READ handle");
    CHECK(NT_SUCCESS(ObReferenceObjectByHandleWithAccess(&htbl, hdev, ObTypeDevice, GENERIC_READ, &out_b)),
          "M32-T05 GrantedAccess permits READ");
    ObDereferenceObject(out_b);
    ObCloseHandle(&htbl, hdev);
    ObRemoveObjectFromDirectory(ob_dev);
    ObDereferenceObject(ob_dev);
    CHECK(ObGetTypeObjectCount(ObTypeDevice) == 0, "M32-T04 ObTypeDevice refcount freed to 0");

    /* T07-T08: STATUS_PENDING synchronous wait + IoCancelIrp */
    PDRIVER_OBJECT async_drv = NULL;
    CHECK(NT_SUCCESS(IoLoadDriver("async.sys", pending_entry, &async_drv)), "M32-T07 Async driver load");
    PDEVICE_OBJECT async_dev = IoGetDeviceByName("\\Device\\AsyncTest");
    uint8_t rbuf[64];
    ULONG nread = 0;
    CHECK(NT_SUCCESS(IoSynchronousRead(async_dev, 0, rbuf, sizeof(rbuf), &nread)) && nread == 42U,
          "M32-T07 IoSynchronousRead waits for STATUS_PENDING DPC completion");
    CHECK(NT_SUCCESS(IoUnloadDriver(async_drv)), "M32-T07 Async driver unload");

    PIRP cirp = IoAllocateIrp(1);
    IoSetCancelRoutine(cirp, cancel_routine_cb);
    CHECK(IoCancelIrp(cirp) && cirp->Cancel && cirp->IoStatus.Status == STATUS_CANCELLED,
          "M32-T08 IoCancelIrp invokes cancel routine");
    CHECK(!IoCancelIrp(cirp), "M32-T08 second IoCancelIrp returns FALSE");
    IoFreeIrp(cirp);

    /* T09-T11: 64-bit MDL probe/lock/reject/unlock */
    static uint8_t __attribute__((aligned(4096))) kbuf[8192];
    PMDL mdl = IoAllocateMdl(kbuf + 128, 4096, FALSE, FALSE, NULL);
    CHECK(mdl != NULL && mdl->PfnCount == 2U && mdl->ByteOffset == 128U, "M32-T09 IoAllocateMdl multi-page");
    g_HostTranslateFlags = 0x07ULL; /* Present | RW | User */
    CHECK(NT_SUCCESS(MmProbeAndLockPages(mdl, KernelMode, IoWriteAccess)), "M32-T10 MmProbeAndLockPages valid");
    CHECK(MmGetSystemAddressForMdlSafe(mdl) == (PVOID)(kbuf + 128), "M32-T10 MmGetSystemAddressForMdlSafe");
    MmUnlockPages(mdl);
    g_HostTranslateFlags = 0x05ULL; /* Present | Read-only | User */
    CHECK(MmProbeAndLockPages(mdl, KernelMode, IoWriteAccess) == STATUS_ACCESS_VIOLATION,
          "M32-T11 MmProbeAndLockPages rejects write on read-only page");
    g_HostFailTranslate = TRUE;
    CHECK(MmProbeAndLockPages(mdl, KernelMode, IoReadAccess) == STATUS_ACCESS_VIOLATION,
          "M32-T11 MmProbeAndLockPages rejects unmapped page");
    g_HostFailTranslate = FALSE;
    g_HostTranslateFlags = 0x07ULL;
    IoFreeMdl(mdl);

    /* T12-T14: Shared IRQ chaining, conflict rejection, KDPC dedup/FIFO, IO_WORKITEM */
    PKINTERRUPT k1 = NULL, k2 = NULL, k3 = NULL;
    CHECK(NT_SUCCESS(IoConnectInterrupt(&k1, isr1, NULL, NULL, 11U, TRUE)), "M32-T12 connect shared IRQ11 #1");
    CHECK(NT_SUCCESS(IoConnectInterrupt(&k2, isr2, NULL, NULL, 11U, TRUE)), "M32-T12 connect shared IRQ11 #2");
    CHECK(IoConnectInterrupt(&k3, isr1, NULL, NULL, 11U, FALSE) == STATUS_CONFLICTING_ADDRESSES,
          "M32-T12 unshared conflict rejected");
    CHECK(KiDispatchRegisteredIrq(11U) && g_Isr1Hits == 1 && g_Isr2Hits == 1, "M32-T12 shared IRQ chain fires both");
    IoDisconnectInterrupt(k1);
    IoDisconnectInterrupt(k2);

    KDPC d1, d2;
    KeInitializeDpc(&d1, dpc_cb, NULL);
    KeInitializeDpc(&d2, dpc_cb, NULL);
    CHECK(KeInsertQueueDpc(&d1, (PVOID)1, NULL), "M32-T13 DPC1 insert");
    CHECK(!KeInsertQueueDpc(&d1, (PVOID)9, NULL), "M32-T13 DPC1 duplicate suppressed");
    CHECK(KeInsertQueueDpc(&d2, (PVOID)2, NULL), "M32-T13 DPC2 insert");
    CHECK(KiDrainDpcQueue() == 2U && g_DpcOrder == 12, "M32-T13 DPC FIFO drain order");

    PIO_WORKITEM wi = IoAllocateWorkItem(null_dev);
    IoQueueWorkItem(wi, wi_cb, NULL);
    CHECK(null_dev->ReferenceCount == 2, "M32-T14 WorkItem holds device ref while queued");
    CHECK(KiDrainWorkItems() == 1U && g_WiHits == 1 && null_dev->ReferenceCount == 1,
          "M32-T14 WorkItem drains at PASSIVE and releases ref");
    IoFreeWorkItem(wi);

    /* T15-T17: IRQL assertions, FAST_MUTEX, ERESOURCE */
    KeResetIrqlViolationCount();
    g_HostIrql = DISPATCH_LEVEL;
    PAGED_CODE();
    CHECK(KeGetIrqlViolationCount() == 1U, "M32-T15 PAGED_CODE catches DISPATCH_LEVEL violation");
    g_HostIrql = PASSIVE_LEVEL;
    KeResetIrqlViolationCount();

    FAST_MUTEX fm;
    ExInitializeFastMutex(&fm);
    ExAcquireFastMutex(&fm);
    CHECK(KeGetCurrentIrql() == APC_LEVEL && !ExTryToAcquireFastMutex(&fm), "M32-T16 FAST_MUTEX raises IRQL & blocks");
    ExReleaseFastMutex(&fm);
    CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL, "M32-T16 FAST_MUTEX restores IRQL");

    ERESOURCE er;
    CHECK(NT_SUCCESS(ExInitializeResourceLite(&er)), "M32-T17 ERESOURCE init");
    CHECK(ExAcquireResourceSharedLite(&er, FALSE) && ExAcquireResourceSharedLite(&er, FALSE), "M32-T17 concurrent shared");
    CHECK(!ExAcquireResourceExclusiveLite(&er, FALSE), "M32-T17 exclusive blocked by shared");
    ExReleaseResourceLite(&er);
    ExReleaseResourceLite(&er);
    CHECK(ExAcquireResourceExclusiveLite(&er, FALSE) && ExIsResourceAcquiredExclusiveLite(&er), "M32-T17 exclusive acquire");
    CHECK(!ExAcquireResourceSharedLite(&er, FALSE), "M32-T17 shared blocked by exclusive");
    ExReleaseResourceLite(&er);
    CHECK(NT_SUCCESS(ExDeleteResourceLite(&er)), "M32-T17 ERESOURCE delete");

    /* T18-T19: PCI multi-function, 32-bit I/O, 32-bit MMIO, 64-bit MMIO BARs & CM_RESOURCE_LIST */
    PciSetConfigOps(mock_pci_read32, mock_pci_write32);
    CHECK(PciEnumerateBus() == 2U, "M32-T18 PCI multi-function scan finds 2 devices");
    const PCI_DEVICE_INFO *vga = PciFindDeviceById(0x1234U, 0x1111U);
    const PCI_DEVICE_INFO *nic = PciFindDeviceById(0x8086U, 0x100EU);
    CHECK(vga != NULL && nic != NULL, "M32-T18 PciFindDeviceById");
    CHECK(vga->Bars[0].Present && !vga->Bars[0].IsIo && vga->Bars[0].Size == 0x1000000ULL, "M32-T19 32-bit MMIO BAR size");
    CHECK(vga->Bars[1].Present && vga->Bars[1].IsIo && vga->Bars[1].BaseAddress == 0xC000ULL && vga->Bars[1].Size == 256ULL, "M32-T19 I/O BAR");
    CHECK(vga->Bars[2].Present && vga->Bars[2].Is64Bit && vga->Bars[2].BaseAddress == 0x1F0000000ULL && vga->Bars[2].Size == 65536ULL, "M32-T19 64-bit MMIO BAR");
    CHECK(vga->Resources.Count == 4U, "M32-T19 CM_RESOURCE_LIST count (3 BARs + 1 IRQ)");
    PciEnableBusMaster(vga);
    CHECK((g_MockPciCmd & 0x07U) == 0x07U, "M32-T19 PciEnableBusMaster");

    /* T20-T23: MmMapIoSpace cache flags, DMA common buffer, SGL, active-transfer drain */
    PVOID mva = MmMapIoSpace(0xE0000000ULL, 4096, MmNonCached);
    CHECK(mva != NULL && (g_HostLastPteFlags & ((1ULL << 3) | (1ULL << 4) | (1ULL << 63))) == ((1ULL << 3) | (1ULL << 4) | (1ULL << 63)),
          "M32-T20 MmMapIoSpace MmNonCached sets PCD|PWT|NX");
    MmUnmapIoSpace(mva, 4096);
    CHECK(g_HostLastPteFlags == 0ULL, "M32-T20 MmUnmapIoSpace clears PTE");

    DMA_DESCRIPTION ddesc = { TRUE, TRUE, FALSE, 0xFFFFFFFFULL, 65536ULL, 16U };
    PDMA_ADAPTER ad = IoGetDmaAdapter(&ddesc);
    uint64_t laddr = 0;
    PVOID cbuf = HalAllocateCommonBuffer(ad, 8192, &laddr);
    CHECK(cbuf != NULL && laddr != 0ULL && g_HostDmaActive == 1U, "M32-T21 HalAllocateCommonBuffer");
    PMDL dmdl = IoAllocateMdl(kbuf, 8192, FALSE, FALSE, NULL);
    CHECK(NT_SUCCESS(MmProbeAndLockPages(dmdl, KernelMode, IoReadAccess)), "M32-T22 DMA MDL lock");
    SCATTER_GATHER_LIST sgl;
    CHECK(NT_SUCCESS(IoBuildScatterGatherList(ad, dmdl, &sgl)) && sgl.NumberOfElements >= 1U, "M32-T22 IoBuildScatterGatherList");
    CHECK(NT_SUCCESS(IoDmaBeginTransfer(ad)), "M32-T23 IoDmaBeginTransfer");
    IoDmaEndTransfer(ad);
    CHECK(NT_SUCCESS(IoDmaDrainAdapter(ad)), "M32-T23 IoDmaDrainAdapter");
    CHECK(IoDmaBeginTransfer(ad) == STATUS_DELETE_PENDING, "M32-T23 post-drain transfer rejected");
    MmUnlockPages(dmdl);
    IoFreeMdl(dmdl);
    HalFreeCommonBuffer(ad, 8192, laddr, cbuf);
    HalPutDmaAdapter(ad);
    CHECK(g_HostDmaActive == 0U, "M32-T21 HalFreeCommonBuffer zero leaked DMA blocks");

    /* T24-T26: IO_REMOVE_LOCK + ReactOS null.c unload + zero memory leaks */
    IO_REMOVE_LOCK rl;
    IoInitializeRemoveLock(&rl, 0x32334D41U, 0, 0);
    CHECK(NT_SUCCESS(IoAcquireRemoveLock(&rl, (PVOID)1)), "M32-T24 RemoveLock acquire #1");
    CHECK(NT_SUCCESS(IoAcquireRemoveLock(&rl, (PVOID)2)), "M32-T24 RemoveLock acquire #2");
    IoReleaseRemoveLock(&rl, (PVOID)2);
    IoReleaseRemoveLockAndWait(&rl, (PVOID)1);
    CHECK(IoAcquireRemoveLock(&rl, (PVOID)3) == STATUS_DELETE_PENDING, "M32-T24 RemoveLock post-remove rejected");

    CHECK(NT_SUCCESS(IoUnloadDriver(null_drv)) && IoGetDeviceByName("\\Device\\Null") == NULL,
          "M32-T25 ReactOS null.c NullUnload deletes \\Device\\Null");
    CHECK(g_HostAllocBytes == base_bytes, "M32-T26 Zero leaked pool bytes across full M32 suite");

    if (g_TestsFailed > 0) {
        fprintf(stderr, "[HOST_M32TEST] FAILED (%d passed, %d failed)\n", g_TestsPassed, g_TestsFailed);
        return 1;
    }
    printf("[HOST_M32TEST] PASS (%d/%d M32-T01..T26 checks passed, 0 leaked bytes)\n",
           g_TestsPassed, g_TestsPassed);
    return 0;
}
