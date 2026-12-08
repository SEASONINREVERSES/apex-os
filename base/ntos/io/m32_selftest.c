#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_io.h"
#include "apex_drv.h"
#include "arch/amd64/apex_arch64.h"

/* Minimal structs matching WDM FastIoDispatch & FileStandardInformation for ros-null-drv */
typedef struct _M32_FILE_STD_INFO {
    int64_t AllocationSize;
    int64_t EndOfFile;
    ULONG   NumberOfLinks;
    BOOLEAN DeletePending;
    BOOLEAN Directory;
} M32_FILE_STD_INFO;

typedef BOOLEAN (*M32_FAST_IO_FN)(PFILE_OBJECT, int64_t *, ULONG, BOOLEAN, ULONG, PVOID, PIO_STATUS_BLOCK, PDEVICE_OBJECT);
typedef struct _M32_FAST_IO_DISPATCH {
    ULONG          SizeOfFastIoDispatch;
    M32_FAST_IO_FN FastIoRead;
    M32_FAST_IO_FN FastIoWrite;
} M32_FAST_IO_DISPATCH;

static volatile ULONG g_M32DpcHits = 0;
static volatile ULONG g_M32WiHits  = 0;
static volatile ULONG g_M32IrqHits = 0;

static void m32_test_dpc(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2) {
    UNUSED(dpc); UNUSED(ctx); UNUSED(a1); UNUSED(a2);
    g_M32DpcHits++;
}

static void m32_test_wi(PDEVICE_OBJECT dev, PVOID ctx) {
    UNUSED(dev); UNUSED(ctx);
    g_M32WiHits++;
}

static BOOLEAN m32_test_isr(PKINTERRUPT intr, PVOID ctx) {
    UNUSED(intr); UNUSED(ctx);
    g_M32IrqHits++;
    return TRUE;
}

static void m32_cancel_cb(PDEVICE_OBJECT dev, PIRP irp) {
    UNUSED(dev);
    IoReleaseCancelSpinLock(irp->CancelIrql);
    irp->IoStatus.Status      = STATUS_CANCELLED;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp);
}

static NTSTATUS m32_failing_driver_entry(PDRIVER_OBJECT drv, PUNICODE_STRING reg) {
    UNUSED(reg);
    PDEVICE_OBJECT partial = NULL;
    IoCreateDevice(drv, 32, "\\Device\\M32FailPartial", 0, &partial);
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS M32RunKernelSelfTest(void) {
    Hal64Puts("[M32] Running shared NT-oriented driver foundation & ReactOS proof-port self-test...\n");

    /* Warm up the persistent kernel MMIO PT once before measuring page leaks */
    {
        PVOID mmio_warm = MmMapIoSpace(0x000B8000ULL, PAGE_SIZE, MmNonCached);
        if (mmio_warm) MmUnmapIoSpace(mmio_warm, PAGE_SIZE);
    }

    APEX_POOL_STATS pool_before, pool_after;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();
    KeResetIrqlViolationCount();
    IoResetDoubleCompleteRejectCount();

    /* 1. PCI bus enumeration */
    ULONG pci_cnt = PciEnumerateBus();
    if (pci_cnt == 0) {
        Hal64Puts("[M32] FAIL: PCI enumeration found 0 devices\n");
        return STATUS_UNSUCCESSFUL;
    }
    const PCI_DEVICE_INFO *vga = PciFindDeviceById(0x1234U, 0x1111U);
    if (!vga) {
        vga = PciFindDeviceByClass(0x03U, 0x00U);
    }
    Hal64Puts("[M32] PCI enumerated="); Hal64PrintDec(pci_cnt);
    Hal64Puts(vga ? " (VGA found)\n" : " (no BGA VGA)\n");

    /* 2. MmMapIoSpace (MmNonCached -> PCD|PWT|NX) + MmUnmapIoSpace */
    uint64_t test_phys = 0x000B8000ULL;
    PVOID mmio_va = MmMapIoSpace(test_phys, PAGE_SIZE, MmNonCached);
    if (!mmio_va) {
        Hal64Puts("[M32] FAIL: MmMapIoSpace returned NULL\n");
        return STATUS_UNSUCCESSFUL;
    }
    uint64_t pte_fl = Mm64QueryPteFlags((uint64_t)(uintptr_t)mmio_va);
    if ((pte_fl & ((1ULL << 3) | (1ULL << 4) | (1ULL << 63))) !=
        ((1ULL << 3) | (1ULL << 4) | (1ULL << 63))) {
        Hal64Puts("[M32] FAIL: MmMapIoSpace PTE missing PCD|PWT|NX\n");
        MmUnmapIoSpace(mmio_va, PAGE_SIZE);
        return STATUS_UNSUCCESSFUL;
    }
    MmUnmapIoSpace(mmio_va, PAGE_SIZE);
    if (Mm64QueryPteFlags((uint64_t)(uintptr_t)mmio_va) != 0ULL) {
        Hal64Puts("[M32] FAIL: MmUnmapIoSpace left PTE mapped\n");
        return STATUS_UNSUCCESSFUL;
    }

    /* 3. DMA adapter, contiguous <4 GiB common buffer, 64-bit MDL & SGL, drain */
    DMA_DESCRIPTION ddesc = { TRUE, TRUE, FALSE, 0xFFFFFFFFULL, 65536ULL, 16U };
    PDMA_ADAPTER ad = IoGetDmaAdapter(&ddesc);
    if (!ad) {
        Hal64Puts("[M32] FAIL: IoGetDmaAdapter\n");
        return STATUS_NO_MEMORY;
    }
    uint64_t dma_phys = 0;
    PVOID dma_va = HalAllocateCommonBuffer(ad, 8192U, &dma_phys);
    if (!dma_va || dma_phys == 0ULL || (dma_phys + 8191ULL) > 0xFFFFFFFFULL) {
        Hal64Puts("[M32] FAIL: HalAllocateCommonBuffer\n");
        HalPutDmaAdapter(ad);
        return STATUS_NO_MEMORY;
    }
    ((uint32_t *)dma_va)[0] = 0xA532BEEFU;
    ((uint32_t *)dma_va)[1024] = 0x5A32CAFEU;

    PMDL mdl = IoAllocateMdl(dma_va, 8192U, FALSE, FALSE, NULL);
    if (!mdl || !NT_SUCCESS(MmProbeAndLockPages(mdl, KernelMode, IoWriteAccess))) {
        Hal64Puts("[M32] FAIL: MDL probe/lock\n");
        if (mdl) IoFreeMdl(mdl);
        HalFreeCommonBuffer(ad, 8192U, dma_phys, dma_va);
        HalPutDmaAdapter(ad);
        return STATUS_UNSUCCESSFUL;
    }
    SCATTER_GATHER_LIST sgl;
    if (!NT_SUCCESS(IoBuildScatterGatherList(ad, mdl, &sgl)) ||
        sgl.NumberOfElements == 0 || sgl.Elements[0].Address != dma_phys) {
        Hal64Puts("[M32] FAIL: IoBuildScatterGatherList\n");
        MmUnlockPages(mdl); IoFreeMdl(mdl);
        HalFreeCommonBuffer(ad, 8192U, dma_phys, dma_va);
        HalPutDmaAdapter(ad);
        return STATUS_UNSUCCESSFUL;
    }
    IoDmaBeginTransfer(ad);
    IoDmaEndTransfer(ad);
    if (!NT_SUCCESS(IoDmaDrainAdapter(ad))) {
        Hal64Puts("[M32] FAIL: IoDmaDrainAdapter\n");
        return STATUS_UNSUCCESSFUL;
    }
    MmUnlockPages(mdl);
    IoFreeMdl(mdl);
    HalFreeCommonBuffer(ad, 8192U, dma_phys, dma_va);
    HalPutDmaAdapter(ad);

    /* 4. Driver rollback on failed DriverEntry */
    PDRIVER_OBJECT fail_drv = NULL;
    if (NT_SUCCESS(IoLoadDriver("m32_fail.sys", m32_failing_driver_entry, &fail_drv)) ||
        IoGetDeviceByName("\\Device\\M32FailPartial") != NULL) {
        Hal64Puts("[M32] FAIL: DriverEntry failure did not roll back device\n");
        return STATUS_UNSUCCESSFUL;
    }

    /* 5. ReactOS unmodified proof port: third_party/imported/ros-null-drv/null.c */
    PDRIVER_OBJECT null_drv = NULL;
    NTSTATUS st = IoLoadDriver("null.sys", RosNullDriverEntry, &null_drv);
    PDEVICE_OBJECT null_dev = IoGetDeviceByName("\\Device\\Null");
    if (!NT_SUCCESS(st) || !null_drv || !null_dev || !null_drv->FastIoDispatch) {
        Hal64Puts("[M32] FAIL: ReactOS null.sys DriverEntry\n");
        return STATUS_UNSUCCESSFUL;
    }

    FILE_OBJECT fobj;
    for (SIZE_T i = 0; i < sizeof(fobj); ++i) ((uint8_t *)&fobj)[i] = 0;
    fobj.DeviceObject = null_dev;
    fobj.Flags        = FO_SYNCHRONOUS_IO;

    /* CREATE */
    PIRP irp = IoAllocateIrp(null_dev->StackSize);
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_CREATE;
    sp->FileObject    = &fobj;
    st = IoCallDriver(null_dev, irp);
    if (!NT_SUCCESS(st) || fobj.PrivateCacheMap != (PVOID)1) {
        Hal64Puts("[M32] FAIL: Null IRP_MJ_CREATE\n");
        IoFreeIrp(irp);
        return STATUS_UNSUCCESSFUL;
    }
    IoFreeIrp(irp);

    /* READ -> STATUS_END_OF_FILE, 0 bytes */
    irp = IoAllocateIrp(null_dev->StackSize);
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction        = IRP_MJ_READ;
    sp->Parameters.Read.Length = 64U;
    sp->FileObject           = &fobj;
    st = IoCallDriver(null_dev, irp);
    if (st != STATUS_END_OF_FILE || irp->IoStatus.Information != 0) {
        Hal64Puts("[M32] FAIL: Null IRP_MJ_READ\n");
        IoFreeIrp(irp);
        return STATUS_UNSUCCESSFUL;
    }
    /* Double-complete guard check */
    IoCompleteRequest(irp);
    if (IoGetDoubleCompleteRejectCount() != 1U) {
        Hal64Puts("[M32] FAIL: Double-completion guard\n");
        IoFreeIrp(irp);
        return STATUS_UNSUCCESSFUL;
    }
    IoFreeIrp(irp);

    /* WRITE -> STATUS_SUCCESS, 128 bytes */
    irp = IoAllocateIrp(null_dev->StackSize);
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction           = IRP_MJ_WRITE;
    sp->Parameters.Write.Length = 128U;
    sp->FileObject              = &fobj;
    st = IoCallDriver(null_dev, irp);
    if (!NT_SUCCESS(st) || irp->IoStatus.Information != 128U) {
        Hal64Puts("[M32] FAIL: Null IRP_MJ_WRITE\n");
        IoFreeIrp(irp);
        return STATUS_UNSUCCESSFUL;
    }
    IoFreeIrp(irp);

    /* QUERY_INFORMATION (FileStandardInformation = 5 -> NumberOfLinks=1; class 1 -> INVALID) */
    M32_FILE_STD_INFO std_info;
    irp = IoAllocateIrp(null_dev->StackSize);
    irp->AssociatedIrp.SystemBuffer = &std_info;
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_QUERY_INFORMATION;
    sp->Parameters.QueryFile.Length = (ULONG)sizeof(std_info);
    sp->Parameters.QueryFile.FileInformationClass = 5U;
    sp->FileObject = &fobj;
    st = IoCallDriver(null_dev, irp);
    if (!NT_SUCCESS(st) || std_info.NumberOfLinks != 1U) {
        Hal64Puts("[M32] FAIL: Null IRP_MJ_QUERY_INFORMATION\n");
        IoFreeIrp(irp);
        return STATUS_UNSUCCESSFUL;
    }
    IoFreeIrp(irp);

    /* FastIoRead & FastIoWrite */
    M32_FAST_IO_DISPATCH *fio = (M32_FAST_IO_DISPATCH *)null_drv->FastIoDispatch;
    IO_STATUS_BLOCK iosb = { 0, 0 };
    int64_t off0 = 0;
    if (!fio->FastIoRead(&fobj, &off0, 32U, TRUE, 0, NULL, &iosb, null_dev) ||
        iosb.Status != STATUS_END_OF_FILE || iosb.Information != 0) {
        Hal64Puts("[M32] FAIL: Null FastIoRead\n");
        return STATUS_UNSUCCESSFUL;
    }
    if (!fio->FastIoWrite(&fobj, &off0, 77U, TRUE, 0, NULL, &iosb, null_dev) ||
        iosb.Status != STATUS_SUCCESS || iosb.Information != 77U) {
        Hal64Puts("[M32] FAIL: Null FastIoWrite\n");
        return STATUS_UNSUCCESSFUL;
    }

    /* 6. WorkItem + DPC + Shared IRQ + Cancel + RemoveLock + FastMutex + ERESOURCE */
    PIO_WORKITEM wi = IoAllocateWorkItem(null_dev);
    g_M32WiHits = 0;
    IoQueueWorkItem(wi, m32_test_wi, NULL);
    KiDrainWorkItems();
    IoFreeWorkItem(wi);
    if (g_M32WiHits != 1U || null_dev->ReferenceCount != 1) {
        Hal64Puts("[M32] FAIL: IO_WORKITEM\n");
        return STATUS_UNSUCCESSFUL;
    }

    KDPC dpc;
    g_M32DpcHits = 0;
    KeInitializeDpc(&dpc, m32_test_dpc, NULL);
    BOOLEAN q1 = KeInsertQueueDpc(&dpc, NULL, NULL);
    BOOLEAN q2 = KeInsertQueueDpc(&dpc, NULL, NULL); /* Must deduplicate */
    KiDrainDpcQueue();
    if (!q1 || q2 || g_M32DpcHits != 1U) {
        Hal64Puts("[M32] FAIL: KDPC queue/dedup/drain\n");
        return STATUS_UNSUCCESSFUL;
    }

    PKINTERRUPT intr1 = NULL, intr2 = NULL;
    g_M32IrqHits = 0;
    if (!NT_SUCCESS(IoConnectInterrupt(&intr1, m32_test_isr, NULL, NULL, 10U, TRUE)) ||
        !NT_SUCCESS(IoConnectInterrupt(&intr2, m32_test_isr, NULL, NULL, 10U, TRUE))) {
        Hal64Puts("[M32] FAIL: Shared IoConnectInterrupt\n");
        return STATUS_UNSUCCESSFUL;
    }
    KiDispatchRegisteredIrq(10U);
    IoDisconnectInterrupt(intr1);
    IoDisconnectInterrupt(intr2);
    if (g_M32IrqHits != 2U) {
        Hal64Puts("[M32] FAIL: Shared IRQ chain dispatch\n");
        return STATUS_UNSUCCESSFUL;
    }

    PIRP cirp = IoAllocateIrp(1);
    IoSetCancelRoutine(cirp, m32_cancel_cb);
    if (!IoCancelIrp(cirp) || cirp->IoStatus.Status != STATUS_CANCELLED) {
        Hal64Puts("[M32] FAIL: IoCancelIrp\n");
        IoFreeIrp(cirp);
        return STATUS_UNSUCCESSFUL;
    }
    IoFreeIrp(cirp);

    IO_REMOVE_LOCK rl;
    IoInitializeRemoveLock(&rl, 0x32334D41U, 0, 0);
    if (!NT_SUCCESS(IoAcquireRemoveLock(&rl, NULL))) return STATUS_UNSUCCESSFUL;
    IoReleaseRemoveLockAndWait(&rl, NULL);
    if (IoAcquireRemoveLock(&rl, NULL) != STATUS_DELETE_PENDING) {
        Hal64Puts("[M32] FAIL: IO_REMOVE_LOCK post-remove rejection\n");
        return STATUS_UNSUCCESSFUL;
    }

    FAST_MUTEX fm;
    ExInitializeFastMutex(&fm);
    ExAcquireFastMutex(&fm);
    BOOLEAN try_busy = ExTryToAcquireFastMutex(&fm);
    ExReleaseFastMutex(&fm);
    if (try_busy) {
        Hal64Puts("[M32] FAIL: FAST_MUTEX contention\n");
        return STATUS_UNSUCCESSFUL;
    }

    ERESOURCE er;
    ExInitializeResourceLite(&er);
    BOOLEAN s1 = ExAcquireResourceSharedLite(&er, FALSE);
    BOOLEAN s2 = ExAcquireResourceSharedLite(&er, FALSE);
    BOOLEAN ex_blocked = ExAcquireResourceExclusiveLite(&er, FALSE);
    ExReleaseResourceLite(&er);
    ExReleaseResourceLite(&er);
    BOOLEAN ex_ok = ExAcquireResourceExclusiveLite(&er, FALSE);
    ExReleaseResourceLite(&er);
    ExDeleteResourceLite(&er);
    if (!s1 || !s2 || ex_blocked || !ex_ok) {
        Hal64Puts("[M32] FAIL: ERESOURCE shared/exclusive\n");
        return STATUS_UNSUCCESSFUL;
    }

    /* Unload ReactOS null.sys and verify 0 leaks! */
    if (!NT_SUCCESS(IoUnloadDriver(null_drv)) || IoGetDeviceByName("\\Device\\Null") != NULL) {
        Hal64Puts("[M32] FAIL: ReactOS null.sys NullUnload\n");
        return STATUS_UNSUCCESSFUL;
    }

    uint64_t pages_after = Mm64GetActivePages();
    ExQueryPoolStats(&pool_after);
    if (pages_after != pages_before || pool_after.AllocatedBytes != pool_before.AllocatedBytes) {
        Hal64Puts("[M32] FAIL: Resource leak detected (pages or pool)\n");
        return STATUS_UNSUCCESSFUL;
    }
    if (KeGetIrqlViolationCount() != 0U) {
        Hal64Puts("[M32] FAIL: Unexpected IRQL violation\n");
        return STATUS_UNSUCCESSFUL;
    }

    Hal64Puts("[M32_DRV_PASS] pci="); Hal64PrintDec(pci_cnt);
    Hal64Puts(" ros_null=OK mmio=OK dma_sgl=OK irq_dpc_wi=OK locks=OK leaks=0\n");
    return STATUS_SUCCESS;
}
