#ifndef APEX_KE_H
#define APEX_KE_H

#include "apex_types.h"
#ifndef __x86_64__
#include "apex_arch.h"
#include "apex_loader.h"

/* Kernel Entry Point (32-bit) */
void KiSystemStartup(PLOADER_PARAMETER_BLOCK loader_block);
void KiInitializeGdtAndPcr(ULONG kernel_stack_top);
void KiInitializeIdt(void);
void KiEnableSse32(void);
void KiSaveFxState32(void *fxsave_buf);
void KiRestoreFxState32(const void *fxsave_buf);
void KiTrapHandler(PKTRAP_FRAME frame);

/* System Service Dispatch Table (SSDT) */
#define SSDT_TABLE_EXECUTIVE 0U
#define SSDT_TABLE_SHADOW    1U

typedef NTSTATUS (*KSERVICE_ROUTINE)(ULONG arg0, ULONG arg1, ULONG arg2, ULONG arg3);

typedef struct _KSERVICE_TABLE_DESCRIPTOR {
    KSERVICE_ROUTINE *ServiceTableBase;
    ULONG            *ServiceCounterTableBase;
    ULONG             NumberOfServices;
    const UCHAR      *ParamTableBase;
} KSERVICE_TABLE_DESCRIPTOR, *PKSERVICE_TABLE_DESCRIPTOR;

void     KiInitializeSsdt(void);
BOOLEAN  KeAddSystemServiceTable(KSERVICE_ROUTINE *base,
                                 ULONG *count,
                                 ULONG limit,
                                 const UCHAR *number,
                                 ULONG index);
NTSTATUS KiDispatchSystemService(ULONG ordinal, const ULONG *args, KPROCESSOR_MODE prev_mode);
ULONG    KiGetSsdtServiceCount(ULONG table_index);

#define SYSCALL_YIELD_EXECUTION    0x0000U
#define SYSCALL_QUERY_SYSTEM_TIME  0x0001U
#define SYSCALL_DISPLAY_STRING     0x0002U

typedef enum _PFN_PAGE_STATE {
    PfnStateZeroed   = 0,
    PfnStateFree     = 1,
    PfnStateStandby  = 2,
    PfnStateModified = 3,
    PfnStateActive   = 4,
    PfnStateBad      = 5
} PFN_PAGE_STATE;

typedef struct _MMPFN {
    UCHAR  State;
    UCHAR  Reserved;
    USHORT ReferenceCount;
} MMPFN, *PMMPFN;

typedef struct _MM_MEMORY_STATS {
    ULONG TotalPages;
    ULONG FreePages;
    ULONG ZeroedPages;
    ULONG ActivePages;
    ULONG BadPages;
    ULONG PoolBytesUsed;
    ULONG PoolBytesTotal;
} MM_MEMORY_STATS, *PMM_MEMORY_STATS;

void  MmInitializePfnDatabase(PLOADER_PARAMETER_BLOCK loader_block);
ULONG MmAllocatePhysicalPage(void);
void  MmFreePhysicalPage(ULONG pfn);
void  MmQueryMemoryStats(PMM_MEMORY_STATS stats);

#define MAXIMUM_PRIORITY 32U

typedef enum _KTHREAD_STATE {
    ThreadInitialized = 0,
    ThreadReady,
    ThreadRunning,
    ThreadWaiting,
    ThreadTerminated
} KTHREAD_STATE;

typedef struct _KTHREAD {
    LIST_ENTRY      ReadyListEntry;
    ULONG           ThreadId;
    UCHAR           Priority;
    UCHAR           State;
    UCHAR           PreviousMode;
    UCHAR           Reserved;
    ULONG           KernelStack;
    ULONG           QuantumRemaining;
    PCSTR           Name;
    uint8_t         FxSaveArea[512] __attribute__((aligned(16)));
} KTHREAD, *PKTHREAD;

void      KeInitializeScheduler(void);
void      KeUpdateSystemTime(void);
PKTHREAD  KeGetCurrentThread(void);
void      KeYieldExecution(void);
#endif /* !__x86_64__ */

/* Shared Cross-Architecture Executive Pool & Clock APIs */
void      ExInitializePool(void);
PVOID     ExAllocatePoolWithTag(SIZE_T num_bytes, ULONG tag);
void      ExFreePoolWithTag(PVOID ptr, ULONG tag);
ULONGLONG KeQuerySystemTicks(void);
void __attribute__((noreturn)) KeBugCheckEx(ULONG code, ULONG p1, ULONG p2, ULONG p3, ULONG p4);

#endif /* APEX_KE_H */
