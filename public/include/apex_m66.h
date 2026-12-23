#ifndef APEX_M66_H
#define APEX_M66_H

#include "apex_types.h"

/* ============================================================================
 * Paragon OS Milestone 66 (v0.5.3 NT Fundamentals — WO-M66)
 * Executive Concurrency, IOCP/Overlapped I/O, RDTSC Accounting, Driver I/O
 * Primitives, WDM Bus PDO->FDO Lifecycle, and Kernel Verifier Harness.
 * ============================================================================ */

#define M66_MAX_IOCPS                16U
#define M66_IOCP_QUEUE_CAP           64U
#define M66_IOCP_MAX_WAITERS         16U
#define M66_IOCP_HANDLE_BASE         0x66000000ULL
#define M66_IOCP_MAX_ASSOC           32U

#define M66_MAX_IO_TIMERS            16U
#define M66_MAX_WDM_DEVICES          32U
#define M66_MAX_ERESOURCE_TRACK      32U
#define M66_MAX_VERIFIER_BLOCKS      64U

/* Priority levels (0..15 variable with boost+decay, 16..31 real-time RR) */
#define M66_PRIORITY_MIN             0U
#define M66_PRIORITY_DEFAULT         8U
#define M66_PRIORITY_VAR_MAX         15U
#define M66_PRIORITY_RT_MIN          16U
#define M66_PRIORITY_MAX             31U
#define M66_BOOST_IO_COMPLETE        2U

/* Kernel Verifier Flags */
#define M66_VERIFIER_SPECIAL_POOL    0x00000001U
#define M66_VERIFIER_SPECIAL_UNDER   0x00000002U /* Guard before alloc (underrun) */
#define M66_VERIFIER_FORCE_IRQL      0x00000004U
#define M66_VERIFIER_LOW_RESOURCE    0x00000008U
#define M66_VERIFIER_DISK_INTEGRITY  0x00000010U

/* Locking Hierarchy Levels (strictly ascending acquisition order) */
#define M66_LOCK_LEVEL_NONE          0U
#define M66_LOCK_LEVEL_FS            1U
#define M66_LOCK_LEVEL_VCB           2U
#define M66_LOCK_LEVEL_FCB           3U
#define M66_LOCK_LEVEL_CC            4U
#define M66_LOCK_LEVEL_MM            5U

/* NT-compatible status codes for M66 */
#ifndef STATUS_VERIFY_REQUIRED
#define STATUS_VERIFY_REQUIRED       ((NTSTATUS)0x80000016L)
#endif
#ifndef STATUS_BUFFER_OVERFLOW
#define STATUS_BUFFER_OVERFLOW       ((NTSTATUS)0x80000005L)
#endif
#ifndef STATUS_CANCELLED
#define STATUS_CANCELLED             ((NTSTATUS)0xC0000120L)
#endif
#ifndef STATUS_TIMEOUT
#define STATUS_TIMEOUT               ((NTSTATUS)0x00000102L)
#endif
#ifndef STATUS_BUFFER_TOO_SMALL
#define STATUS_BUFFER_TOO_SMALL      ((NTSTATUS)0xC0000023L)
#endif
#ifndef STATUS_DEVICE_BUSY
#define STATUS_DEVICE_BUSY           ((NTSTATUS)0x80000011L)
#endif
#ifndef STATUS_POSSIBLE_DEADLOCK
#define STATUS_POSSIBLE_DEADLOCK     ((NTSTATUS)0xC0000194L)
#endif

/* IOCP Completion Packet (FIFO completed queue) */
typedef struct _M66_IOCP_PACKET {
    uint64_t CompletionKey;
    uint64_t OverlappedPtr;
    uint32_t BytesTransferred;
    uint32_t Status;
} M66_IOCP_PACKET;

/* IOCP Create/Associate request */
typedef struct _M66_IOCP_CREATE_REQ {
    uint64_t FileHandle;        /* 0 or INVALID_HANDLE_VALUE for new port */
    uint64_t ExistingPort;      /* 0 for new port */
    uint64_t CompletionKey;
    uint32_t MaxConcurrent;
    uint32_t Pad;
    uint64_t OutPortHandle;
} M66_IOCP_CREATE_REQ;

/* IOCP Dequeue / Batch Dequeue request (GetQueuedCompletionStatus / Ex) */
typedef struct _M66_IOCP_DEQUEUE_REQ {
    uint64_t PortHandle;
    uint64_t EntriesUserPtr;    /* Pointer to M66_IOCP_PACKET[MaxCount] */
    uint32_t MaxCount;
    uint32_t TimeoutMs;
    uint32_t OutCount;
    uint32_t WorkerTid;
} M66_IOCP_DEQUEUE_REQ;

/* IOCP Post request */
typedef struct _M66_IOCP_POST_REQ {
    uint64_t PortHandle;
    uint64_t CompletionKey;
    uint64_t OverlappedPtr;
    uint32_t BytesTransferred;
    uint32_t Flags;             /* Bit 0: hEvent low-bit bypass check */
} M66_IOCP_POST_REQ;

/* RDTSC & Executive Telemetry Snapshot */
typedef struct _M66_EXEC_STATS {
    uint64_t TotalTsc;
    uint64_t InterruptCycles;
    uint64_t DpcCycles;
    uint64_t ThreadCycles;
    uint64_t ContextSwitches;
    uint64_t PriorityBoosts;
    uint64_t PriorityDecays;
    uint64_t ActiveIocps;
    uint64_t IocpPacketsPosted;
    uint64_t IocpPacketsDequeued;
    uint64_t IocpBypassedByEventBit;
    uint64_t CancelledSyncIos;
    uint64_t IoTimerExpirations;
    uint64_t WdmActiveDevices;
    uint64_t VerifierFaultsCaught;
    uint64_t VerifierOomInjected;
    uint64_t LoaderHintHits;
    uint64_t LoaderHintMisses;
} M66_EXEC_STATS;

/* 1-Second Per-Device I/O Timer callback */
typedef void (*M66_IO_TIMER_ROUTINE)(void *device_object, void *context);

/* WDM-Style Bus PDO -> FDO Driver Lifecycle */
typedef enum _M66_WDM_DEV_STATE {
    M66_WDM_STATE_FREE    = 0,
    M66_WDM_STATE_PDO     = 1,
    M66_WDM_STATE_ATTACHED = 2, /* AddDevice created FDO */
    M66_WDM_STATE_STARTED = 3,
    M66_WDM_STATE_STOPPED = 4
} M66_WDM_DEV_STATE;

typedef struct _M66_WDM_DEVICE {
    BOOLEAN           InUse;
    M66_WDM_DEV_STATE State;
    uint32_t          DeviceId;
    uint32_t          BusType;       /* 1=PCI, 2=USB, 3=Virtual */
    uint32_t          VendorId;
    uint32_t          DevicePid;
    BOOLEAN           Removable;
    BOOLEAN           WriteThrough;
    uint32_t          MediaChangeCount;
    uint32_t          MountedMediaGen;
    int32_t           TimerCountdown; /* -1 = idle */
    BOOLEAN           TimerRunning;
    M66_IO_TIMER_ROUTINE TimerRoutine;
    void             *TimerContext;
    char              Name[32];
} M66_WDM_DEVICE;

typedef NTSTATUS (*M66_WDM_CALLBACK)(M66_WDM_DEVICE *dev);

/* ERESOURCE tracked telemetry entry */
typedef struct _M66_LOCK_INFO {
    BOOLEAN  InUse;
    void    *ResourcePtr;
    uint32_t OwnerTid;
    uint32_t ExclusiveWaiters;
    uint32_t SharedWaiters;
    uint64_t AcquireTsc;
    uint32_t LockLevel;
    char     Name[24];
} M66_LOCK_INFO;

/* Kernel Verifier Stats */
typedef struct _M66_VERIFIER_STATS {
    uint32_t Flags;
    uint32_t SpecialPoolAllocs;
    uint32_t SpecialPoolFrees;
    uint32_t SpecialPoolOverruns;
    uint32_t ForceIrqlViolations;
    uint32_t LowResInjectedNulls;
    uint32_t DiskCrcChecks;
    uint32_t DiskCrcMismatches;
} M66_VERIFIER_STATS;

/* Self-relative IOCTL header (METHOD_NEITHER safety: no raw user pointers) */
typedef struct _M66_SELF_REL_IOCTL {
    uint32_t StructSize;
    uint32_t PayloadOffset;
    uint32_t PayloadLength;
    uint32_t Reserved;
} M66_SELF_REL_IOCTL;

/* ============================================================================
 * Public M66 API (Kernel + Host ASan/UBSan)
 * ============================================================================ */
void     M66Initialize(void);
uint64_t Ke66ReadTsc(void);
void     Ke66AccountInterruptCycles(uint64_t cycles);
void     Ke66AccountDpcCycles(uint64_t cycles);
void     Ke66AccountThreadCycles(uint64_t cycles);
void     Ke66RecordContextSwitch(void);

/* Priority boost on wait completion + quantum decay */
uint32_t Ke66ComputeBoostedPriority(uint32_t base_prio, uint32_t cur_prio, uint32_t boost);
uint32_t Ke66DecayPriorityQuantum(uint32_t base_prio, uint32_t cur_prio);

/* IOCP & Overlapped I/O */
NTSTATUS M66CreateOrAssociateIocp(M66_IOCP_CREATE_REQ *req);
NTSTATUS M66PostIocpPacket(uint64_t port_handle, uint64_t key, uint64_t overlapped_ptr,
                           uint32_t bytes, uint64_t overlapped_hevent);
NTSTATUS M66PostForFileHandle(uint64_t file_handle, uint64_t overlapped_ptr,
                              uint32_t bytes, uint64_t overlapped_hevent);
NTSTATUS M66DequeueIocpPackets(uint64_t port_handle, uint32_t worker_tid,
                               M66_IOCP_PACKET *out_packets, uint32_t max_count,
                               uint32_t *out_count);
NTSTATUS M66CloseIocp(uint64_t port_handle);
uint32_t M66GetLastPoppedWorkerTid(uint64_t port_handle);

/* Synchronous I/O cancellation */
NTSTATUS M66CancelSynchronousIo(uint32_t target_tid);
BOOLEAN  M66ConsumeCancelFlag(uint32_t tid);

/* 1-Second Per-Device I/O Timer */
NTSTATUS Io66InitializeTimer(M66_WDM_DEVICE *dev, M66_IO_TIMER_ROUTINE routine, void *ctx);
void     Io66StartTimer(M66_WDM_DEVICE *dev, int32_t timeout_sec);
void     Io66StopTimer(M66_WDM_DEVICE *dev);
uint32_t Io66TickAllTimers1Sec(void);

/* Removable-Media Write-Through & Media-Change Verification */
void     Io66ConfigureRemovable(M66_WDM_DEVICE *dev, BOOLEAN removable);
void     Io66SignalMediaChange(M66_WDM_DEVICE *dev);
NTSTATUS Io66VerifyMediaHandle(const M66_WDM_DEVICE *dev, uint32_t handle_media_gen);

/* WDM-Style Bus PDO -> FDO Lifecycle */
M66_WDM_DEVICE *Wdm66EnumeratePdo(uint32_t bus_type, uint32_t vid, uint32_t pid, const char *name);
NTSTATUS Wdm66AttachFdo(M66_WDM_DEVICE *dev, M66_WDM_CALLBACK add_device_cb);
NTSTATUS Wdm66StartDevice(M66_WDM_DEVICE *dev, M66_WDM_CALLBACK start_cb);
NTSTATUS Wdm66StopDevice(M66_WDM_DEVICE *dev, M66_WDM_CALLBACK stop_cb);
NTSTATUS Wdm66RemoveDevice(M66_WDM_DEVICE *dev);
uint32_t Wdm66GetActiveDeviceCount(void);

/* Locking Hierarchy, ERESOURCE Telemetry & IoGetTopLevelIrp */
NTSTATUS Ke66LockAcquireCheck(void *res_ptr, const char *name, uint32_t tid,
                              uint32_t lock_level, BOOLEAN exclusive);
void     Ke66LockRelease(void *res_ptr, uint32_t tid);
BOOLEAN  Ke66CheckDeadlockTimeout(void *res_ptr, uint64_t now_tsc, uint64_t timeout_tsc);
void     Io66SetTopLevelIrp(uint32_t tid, void *irp);
void    *Io66GetTopLevelIrp(uint32_t tid);
NTSTATUS Io66CheckPendingParity(BOOLEAN marked_pending, NTSTATUS ret_status);
NTSTATUS Io66ValidateSelfRelIoctl(const void *in_buf, uint32_t in_len,
                                  uint32_t fixed_min_size, uint32_t *out_required);

/* KeSynchronizeExecution */
typedef BOOLEAN (*M66_SYNCHRONIZE_ROUTINE)(void *context);
BOOLEAN Ke66SynchronizeExecution(void *interrupt_obj, M66_SYNCHRONIZE_ROUTINE routine, void *ctx);

/* Opt-In Kernel Verifier */
void     Verifier66SetFlags(uint32_t flags, uint32_t low_res_period);
void     Verifier66GetStats(M66_VERIFIER_STATS *out);
void    *Verifier66SpecialPoolAlloc(SIZE_T size, uint32_t tag);
BOOLEAN  Verifier66SpecialPoolFree(void *ptr, uint32_t tag);
BOOLEAN  Verifier66CheckIrqlPageableAccess(uint32_t current_irql);
BOOLEAN  Verifier66ShouldInjectLowResNull(void);
BOOLEAN  Verifier66VerifyDiskSector(const uint8_t *written, const uint8_t *readback, SIZE_T len);

/* Stats & Diagnostics */
void     M66GetExecStats(M66_EXEC_STATS *out);
#ifndef APEX_HOST_BUILD
void     M66DumpExecStats(void);
void     M66DumpLocks(void);
BOOLEAN  M66RunKernelSelftest(void);
#endif

#endif /* APEX_M66_H */
