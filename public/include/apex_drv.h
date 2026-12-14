#ifndef APEX_DRV_H
#define APEX_DRV_H

#include "apex_types.h"
#include "apex_ob.h"
#include "apex_io.h"

/* ============================================================================
 * Milestone 32: Shared NT-Oriented Driver Foundation (AMD64 + Host Testable)
 * ============================================================================ */

/* Additional NTSTATUS codes for M32 driver contracts */
#ifndef STATUS_END_OF_FILE
#define STATUS_END_OF_FILE              ((NTSTATUS)0xC0000011L)
#endif
#ifndef STATUS_INVALID_INFO_CLASS
#define STATUS_INVALID_INFO_CLASS       ((NTSTATUS)0xC0000003L)
#endif
#ifndef STATUS_CANCELLED
#define STATUS_CANCELLED                ((NTSTATUS)0xC0000120L)
#endif
#ifndef STATUS_DELETE_PENDING
#define STATUS_DELETE_PENDING           ((NTSTATUS)0xC0000056L)
#endif
#ifndef STATUS_INSUFFICIENT_RESOURCES
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#endif
#ifndef STATUS_BUFFER_TOO_SMALL
#define STATUS_BUFFER_TOO_SMALL         ((NTSTATUS)0xC0000023L)
#endif
#ifndef STATUS_DEVICE_BUSY
#define STATUS_DEVICE_BUSY              ((NTSTATUS)0x80000011L)
#endif

/* ============================================================================
 * 1. IRQL Rank Assertions & Execution-Context Contracts
 * ============================================================================ */
ULONG KeGetIrqlViolationCount(void);
void  KeResetIrqlViolationCount(void);
void  KeCheckIrqlLe(KIRQL max_irql, PCSTR file, ULONG line);
void  KeCheckIrqlEq(KIRQL req_irql, PCSTR file, ULONG line);

#define ASSERT_IRQL_LE(max_irql) KeCheckIrqlLe((max_irql), __FILE__, __LINE__)
#define ASSERT_IRQL_EQ(req_irql) KeCheckIrqlEq((req_irql), __FILE__, __LINE__)
#define PAGED_CODE()             KeCheckIrqlLe(APC_LEVEL, __FILE__, __LINE__)

/* ============================================================================
 * 2. Kernel Synchronization: FAST_MUTEX & ERESOURCE (Shared / Exclusive)
 * ============================================================================ */
typedef struct _FAST_MUTEX {
    volatile LONG Count;       /* 1 = unlocked, 0 = locked */
    KIRQL         OldIrql;
    ULONG         OwnerTag;
    ULONG         Contention;
} FAST_MUTEX, *PFAST_MUTEX;

void    ExInitializeFastMutex(PFAST_MUTEX mutex);
void    ExAcquireFastMutex(PFAST_MUTEX mutex);
BOOLEAN ExTryToAcquireFastMutex(PFAST_MUTEX mutex);
void    ExReleaseFastMutex(PFAST_MUTEX mutex);

typedef struct _ERESOURCE {
    volatile LONG ActiveCount; /* >0 shared count, <0 exclusive depth, 0 free */
    BOOLEAN       Exclusive;
    ULONG         OwnerTag;
    ULONG         SharedWaiters;
    ULONG         ExclusiveWaiters;
    BOOLEAN       Initialized;
} ERESOURCE, *PERESOURCE;

NTSTATUS ExInitializeResourceLite(PERESOURCE resource);
NTSTATUS ExDeleteResourceLite(PERESOURCE resource);
BOOLEAN  ExAcquireResourceSharedLite(PERESOURCE resource, BOOLEAN wait);
BOOLEAN  ExAcquireResourceExclusiveLite(PERESOURCE resource, BOOLEAN wait);
void     ExReleaseResourceLite(PERESOURCE resource);
ULONG    ExIsResourceAcquiredSharedLite(PERESOURCE resource);
BOOLEAN  ExIsResourceAcquiredExclusiveLite(PERESOURCE resource);

/* ============================================================================
 * 3. Hardened Kernel Pool Accounting & Diagnostics
 * ============================================================================ */
typedef struct _APEX_POOL_STATS {
    SIZE_T TotalBytes;
    SIZE_T AllocatedBytes;
    SIZE_T FreeBytes;
    SIZE_T PeakAllocatedBytes;
    ULONG  ActiveAllocs;
    ULONG  FreeBlocks;
    ULONG  TagMismatchCount;
    ULONG  DoubleFreeCount;
} APEX_POOL_STATS, *PAPEX_POOL_STATS;

void ExQueryPoolStats(PAPEX_POOL_STATS out_stats);
void ExResetPoolPeak(void);

/* ============================================================================
 * 4. IO_REMOVE_LOCK (Teardown / In-Flight Drain Lifetime)
 * ============================================================================ */
typedef struct _IO_REMOVE_LOCK {
    volatile LONG IoCount;
    BOOLEAN       Removed;
    ULONG         AllocateTag;
    KEVENT        RemoveEvent;
    ULONG         AcquireCount;
    ULONG         ReleaseCount;
} IO_REMOVE_LOCK, *PIO_REMOVE_LOCK;

void     IoInitializeRemoveLock(PIO_REMOVE_LOCK lock, ULONG allocate_tag,
                                ULONG max_locked_minutes, ULONG high_watermark);
NTSTATUS IoAcquireRemoveLock(PIO_REMOVE_LOCK lock, PVOID tag);
void     IoReleaseRemoveLock(PIO_REMOVE_LOCK lock, PVOID tag);
void     IoReleaseRemoveLockAndWait(PIO_REMOVE_LOCK lock, PVOID tag);

/* ============================================================================
 * 5. 64-bit MDL (Memory Descriptor List) & User-Buffer Validation
 * ============================================================================ */
#define MDL_MAPPED_TO_SYSTEM_VA     0x0001U
#define MDL_PAGES_LOCKED            0x0002U
#define MDL_SOURCE_IS_NONPAGED_POOL 0x0004U
#define MDL_ALLOCATED_FIXED_SIZE    0x0008U
#define MDL_PARTIAL                 0x0010U
#define MDL_MAX_PAGES               256U

typedef enum _LOCK_OPERATION {
    IoReadAccess   = 0,
    IoWriteAccess  = 1,
    IoModifyAccess = 2
} LOCK_OPERATION;

PMDL     IoAllocateMdl(PVOID virtual_address, ULONG length,
                       BOOLEAN secondary_buffer, BOOLEAN charge_quota, PIRP irp);
void     IoFreeMdl(PMDL mdl);
NTSTATUS MmProbeAndLockPages(PMDL mdl, KPROCESSOR_MODE access_mode, LOCK_OPERATION op);
void     MmUnlockPages(PMDL mdl);
PVOID    MmGetSystemAddressForMdlSafe(PMDL mdl);
ULONG    MmGetMdlByteCount(PMDL mdl);
ULONG    MmGetMdlByteOffset(PMDL mdl);
uint64_t MmGetMdlPfn(PMDL mdl, ULONG page_index);

/* ============================================================================
 * 6. Shared Interrupts (KINTERRUPT), DPCs (KDPC) & Work Items (IO_WORKITEM)
 * ============================================================================ */
struct _KINTERRUPT;
typedef BOOLEAN (*PKSERVICE_ROUTINE)(struct _KINTERRUPT *interrupt, PVOID service_context);

typedef struct _KINTERRUPT {
    ULONG             Irq;
    PKSERVICE_ROUTINE ServiceRoutine;
    PVOID             ServiceContext;
    PKSPIN_LOCK       SpinLock;
    BOOLEAN           ShareVector;
    BOOLEAN           Connected;
    ULONG             FireCount;
    LIST_ENTRY        ListEntry;
} KINTERRUPT, *PKINTERRUPT;

void     KiInitializeInterruptAndDpcSubsystem(void);
NTSTATUS IoConnectInterrupt(PKINTERRUPT *out_interrupt,
                            PKSERVICE_ROUTINE service_routine,
                            PVOID service_context,
                            PKSPIN_LOCK spin_lock,
                            ULONG irq,
                            BOOLEAN share_vector);
void     IoDisconnectInterrupt(PKINTERRUPT interrupt);
BOOLEAN  KiDispatchRegisteredIrq(ULONG irq);

struct _KDPC;
typedef void (*PKDEFERRED_ROUTINE)(struct _KDPC *dpc, PVOID deferred_context,
                                   PVOID system_arg1, PVOID system_arg2);

typedef struct _KDPC {
    PKDEFERRED_ROUTINE DeferredRoutine;
    PVOID              DeferredContext;
    PVOID              SystemArgument1;
    PVOID              SystemArgument2;
    BOOLEAN            Inserted;
    LIST_ENTRY         DpcListEntry;
} KDPC, *PKDPC;

void    KeInitializeDpc(PKDPC dpc, PKDEFERRED_ROUTINE routine, PVOID context);
BOOLEAN KeInsertQueueDpc(PKDPC dpc, PVOID arg1, PVOID arg2);
BOOLEAN KeRemoveQueueDpc(PKDPC dpc);
ULONG   KiDrainDpcQueue(void);

struct _IO_WORKITEM;
typedef void (*PIO_WORKITEM_ROUTINE)(PDEVICE_OBJECT device_object, PVOID context);

typedef struct _IO_WORKITEM {
    PDEVICE_OBJECT       DeviceObject;
    PIO_WORKITEM_ROUTINE Routine;
    PVOID                Context;
    BOOLEAN              Queued;
    LIST_ENTRY           ListEntry;
} IO_WORKITEM, *PIO_WORKITEM;

PIO_WORKITEM IoAllocateWorkItem(PDEVICE_OBJECT device_object);
void         IoFreeWorkItem(PIO_WORKITEM work_item);
void         IoQueueWorkItem(PIO_WORKITEM work_item, PIO_WORKITEM_ROUTINE routine, PVOID context);
ULONG        KiDrainWorkItems(void);

/* ============================================================================
 * 7. Shared PCI Bus Enumeration & CM_RESOURCE_LIST
 * ============================================================================ */
#define PCI_MAX_BARS         6U
#define PCI_MAX_DEVICES      64U
#define CM_MAX_RESOURCES     8U

typedef enum _CM_RESOURCE_TYPE {
    CmResourceTypeNull      = 0,
    CmResourceTypePort      = 1,
    CmResourceTypeInterrupt = 2,
    CmResourceTypeMemory    = 3,
    CmResourceTypeDma       = 4
} CM_RESOURCE_TYPE;

typedef struct _CM_PARTIAL_RESOURCE_DESCRIPTOR {
    UCHAR     Type;
    UCHAR     ShareDisposition;
    USHORT    Flags;
    uint64_t  Start;
    uint64_t  Length;
} CM_PARTIAL_RESOURCE_DESCRIPTOR;

typedef struct _CM_RESOURCE_LIST {
    ULONG                          Count;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Descriptors[CM_MAX_RESOURCES];
} CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;

typedef struct _PCI_BAR_INFO {
    BOOLEAN  Present;
    BOOLEAN  IsIo;
    BOOLEAN  Is64Bit;
    BOOLEAN  Prefetchable;
    uint64_t BaseAddress;
    uint64_t Size;
} PCI_BAR_INFO;

typedef struct _PCI_DEVICE_INFO {
    uint8_t          Bus;
    uint8_t          Device;
    uint8_t          Function;
    uint16_t         VendorId;
    uint16_t         DeviceId;
    uint8_t          ClassCode;
    uint8_t          Subclass;
    uint8_t          ProgIf;
    uint8_t          RevisionId;
    uint8_t          HeaderType;
    uint8_t          IrqLine;
    uint8_t          IrqPin;
    PCI_BAR_INFO     Bars[PCI_MAX_BARS];
    CM_RESOURCE_LIST Resources;
} PCI_DEVICE_INFO, *PPCI_DEVICE_INFO;

typedef uint32_t (*PCI_CFG_READ32_FN)(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off);
typedef void     (*PCI_CFG_WRITE32_FN)(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off, uint32_t val);

void                   PciSetConfigOps(PCI_CFG_READ32_FN rd, PCI_CFG_WRITE32_FN wr);
uint32_t               PciReadConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off);
void                   PciWriteConfig32(uint8_t bus, uint8_t dev, uint8_t func, uint8_t off, uint32_t val);
ULONG                  PciEnumerateBus(void);
ULONG                  PciGetDeviceCount(void);
const PCI_DEVICE_INFO *PciGetDevice(ULONG index);
const PCI_DEVICE_INFO *PciFindDeviceById(uint16_t vendor_id, uint16_t device_id);
const PCI_DEVICE_INFO *PciFindDeviceByClass(uint8_t class_code, uint8_t subclass);
void                   PciEnableBusMaster(const PCI_DEVICE_INFO *dev);
void                   PciDumpDevices(void);

/* ============================================================================
 * 8. MMIO Mapping (MmMapIoSpace) & DMA Adapter / Common Buffer / SGL
 * ============================================================================ */
typedef enum _MEMORY_CACHING_TYPE {
    MmNonCached     = 0,
    MmCached        = 1,
    MmWriteCombined = 2
} MEMORY_CACHING_TYPE;

PVOID MmMapIoSpace(uint64_t phys_addr, SIZE_T num_bytes, MEMORY_CACHING_TYPE cache_type);
void  MmUnmapIoSpace(PVOID base_va, SIZE_T num_bytes);

typedef struct _DMA_DESCRIPTION {
    BOOLEAN  Master;
    BOOLEAN  ScatterGather;
    BOOLEAN  Dma64BitAddresses;
    uint64_t MaxPhysicalAddress; /* e.g., 0xFFFFFFFFULL for 32-bit DMA */
    uint64_t BoundaryBytes;      /* 0 = no boundary, else power-of-2 */
    ULONG    MaxMapRegisters;
} DMA_DESCRIPTION, *PDMA_DESCRIPTION;

typedef struct _DMA_ADAPTER {
    DMA_DESCRIPTION Desc;
    volatile LONG   ActiveTransfers;
    ULONG           CommonBuffersAllocated;
    BOOLEAN         Draining;
} DMA_ADAPTER, *PDMA_ADAPTER;

#define DMA_MAX_SG_ELEMENTS 64U

typedef struct _SCATTER_GATHER_ELEMENT {
    uint64_t Address;
    ULONG    Length;
} SCATTER_GATHER_ELEMENT;

typedef struct _SCATTER_GATHER_LIST {
    ULONG                  NumberOfElements;
    SCATTER_GATHER_ELEMENT Elements[DMA_MAX_SG_ELEMENTS];
} SCATTER_GATHER_LIST, *PSCATTER_GATHER_LIST;

PDMA_ADAPTER IoGetDmaAdapter(const DMA_DESCRIPTION *desc);
void         HalPutDmaAdapter(PDMA_ADAPTER adapter);
PVOID        HalAllocateCommonBuffer(PDMA_ADAPTER adapter, SIZE_T length, uint64_t *out_logical_addr);
void         HalFreeCommonBuffer(PDMA_ADAPTER adapter, SIZE_T length, uint64_t logical_addr, PVOID va);
NTSTATUS     IoBuildScatterGatherList(PDMA_ADAPTER adapter, PMDL mdl, PSCATTER_GATHER_LIST out_sgl);
NTSTATUS     IoDmaBeginTransfer(PDMA_ADAPTER adapter);
void         IoDmaEndTransfer(PDMA_ADAPTER adapter);
NTSTATUS     IoDmaDrainAdapter(PDMA_ADAPTER adapter);

/* ============================================================================
 * 9. ReactOS Proof Driver Entry & M32 Kernel Verification
 * ============================================================================ */
NTSTATUS RosNullDriverEntry(PDRIVER_OBJECT driver_object, PUNICODE_STRING registry_path);
NTSTATUS M32RunKernelSelfTest(void);

#endif /* APEX_DRV_H */
