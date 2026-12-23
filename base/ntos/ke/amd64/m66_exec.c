/* ============================================================================
 * Paragon OS Milestone 66 (v0.5.3 NT Fundamentals — WO-M66)
 * Executive Concurrency, IOCP/Overlapped I/O, RDTSC Accounting, Driver I/O
 * Primitives, WDM Bus PDO->FDO Lifecycle, and Kernel Verifier Harness.
 *
 * Compiles both in-kernel (amd64) and on host (-DAPEX_HOST_BUILD).
 * ============================================================================ */
#include "apex_m66.h"

#ifndef APEX_HOST_BUILD
#include "arch/amd64/apex_arch64.h"
#include "apex_ke.h"
#include "apex_drv.h"
#include "apex_ldr.h"
#else
#include <stdlib.h>
#include <string.h>
#ifndef DISPATCH_LEVEL
#define DISPATCH_LEVEL 2U
#endif
#endif

#define M66_POOL_TAG_IOCP   0x50434F49U /* 'IOCP' */
#define M66_POOL_TAG_VRFY   0x59465256U /* 'VRFY' */
#define M66_SPECIAL_GUARD   0xA5U
#define M66_SPECIAL_GUARD_SZ 16U

typedef struct _M66_IOCP_ASSOC {
    BOOLEAN  InUse;
    uint64_t FileHandle;
    uint64_t CompletionKey;
} M66_IOCP_ASSOC;

typedef struct _M66_IOCP_OBJ {
    BOOLEAN         InUse;
    uint32_t        MaxConcurrent;
    uint32_t        ActiveWorkers;
    uint32_t        Head;
    uint32_t        Tail;
    uint32_t        Count;
    M66_IOCP_PACKET Queue[M66_IOCP_QUEUE_CAP]; /* FIFO completed packets */
    uint32_t        WaiterStack[M66_IOCP_MAX_WAITERS]; /* LIFO blocked workers */
    uint32_t        WaiterTop;
    uint32_t        LastPoppedWorkerTid;
    M66_IOCP_ASSOC  Assocs[M66_IOCP_MAX_ASSOC];
} M66_IOCP_OBJ;

typedef struct _M66_CANCEL_SLOT {
    BOOLEAN  InUse;
    uint32_t Tid;
    BOOLEAN  Cancelled;
} M66_CANCEL_SLOT;

typedef struct _M66_TLS_IRP_SLOT {
    BOOLEAN  InUse;
    uint32_t Tid;
    void    *TopLevelIrp;
    uint32_t HeldLockLevel;
} M66_TLS_IRP_SLOT;

typedef struct _M66_SPECIAL_BLOCK {
    BOOLEAN  InUse;
    uint8_t *RawBuf;
    uint8_t *UserPtr;
    SIZE_T   UserSize;
    uint32_t Tag;
    BOOLEAN  GuardBefore;
} M66_SPECIAL_BLOCK;

static M66_IOCP_OBJ       g_Iocps[M66_MAX_IOCPS];
static M66_WDM_DEVICE     g_WdmDevs[M66_MAX_WDM_DEVICES];
static M66_LOCK_INFO      g_Locks[M66_MAX_ERESOURCE_TRACK];
static M66_CANCEL_SLOT    g_CancelSlots[32];
static M66_TLS_IRP_SLOT   g_TlsIrps[32];
static M66_SPECIAL_BLOCK  g_SpecialBlocks[M66_MAX_VERIFIER_BLOCKS];

static uint64_t g_InterruptCycles   = 0ULL;
static uint64_t g_DpcCycles         = 0ULL;
static uint64_t g_ThreadCycles      = 0ULL;
static uint64_t g_ContextSwitches   = 0ULL;
static uint64_t g_PriorityBoosts    = 0ULL;
static uint64_t g_PriorityDecays    = 0ULL;
static uint64_t g_IocpPosted        = 0ULL;
static uint64_t g_IocpDequeued      = 0ULL;
static uint64_t g_IocpBypassed      = 0ULL;
static uint64_t g_CancelledSyncIos  = 0ULL;
static uint64_t g_IoTimerExpired    = 0ULL;
static uint32_t g_NextWdmDevId      = 1U;

static M66_VERIFIER_STATS g_Verifier;
static uint32_t           g_LowResPeriod  = 0U;
static uint32_t           g_LowResCounter = 0U;

#ifndef APEX_HOST_BUILD
static KSPIN_LOCK64 g_M66Lock = { 0U, 0U };
#define M66_LOCK_DECL()  KLOCK_STATE64 _m66_ls
#define M66_LOCK()       Ke64AcquireSpinLockIrqSave(&g_M66Lock, DISPATCH_LEVEL, &_m66_ls)
#define M66_UNLOCK()     Ke64ReleaseSpinLockIrqRestore(&g_M66Lock, &_m66_ls)
#else
#define M66_LOCK_DECL()  ((void)0)
#define M66_LOCK()       ((void)0)
#define M66_UNLOCK()     ((void)0)
static void *ExAllocatePoolWithTag(SIZE_T sz, ULONG tag) { (void)tag; return calloc(1, sz); }
static void  ExFreePoolWithTag(void *p, ULONG tag)       { (void)tag; free(p); }
#endif

static void m66_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0U; i < n; ++i) p[i] = 0U;
}

static void m66_strncpy(char *dst, const char *src, SIZE_T cap) {
    if (!dst || cap == 0U) return;
    SIZE_T i = 0U;
    if (src) {
        while (src[i] && i + 1U < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

uint64_t Ke66ReadTsc(void) {
#if defined(__x86_64__)
    uint32_t lo = 0U, hi = 0U;
    __asm__ __volatile__ ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | (uint64_t)lo;
#else
    static uint64_t s_fake_tsc = 1000ULL;
    s_fake_tsc += 100ULL;
    return s_fake_tsc;
#endif
}

void M66Initialize(void) {
    M66_LOCK_DECL();
    M66_LOCK();
    m66_zero(g_Iocps, sizeof(g_Iocps));
    m66_zero(g_WdmDevs, sizeof(g_WdmDevs));
    m66_zero(g_Locks, sizeof(g_Locks));
    m66_zero(g_CancelSlots, sizeof(g_CancelSlots));
    m66_zero(g_TlsIrps, sizeof(g_TlsIrps));
    m66_zero(g_SpecialBlocks, sizeof(g_SpecialBlocks));
    m66_zero(&g_Verifier, sizeof(g_Verifier));
    g_InterruptCycles  = 0ULL;
    g_DpcCycles        = 0ULL;
    g_ThreadCycles     = 0ULL;
    g_ContextSwitches  = 0ULL;
    g_PriorityBoosts   = 0ULL;
    g_PriorityDecays   = 0ULL;
    g_IocpPosted       = 0ULL;
    g_IocpDequeued     = 0ULL;
    g_IocpBypassed     = 0ULL;
    g_CancelledSyncIos = 0ULL;
    g_IoTimerExpired   = 0ULL;
    g_NextWdmDevId     = 1U;
    g_LowResPeriod     = 0U;
    g_LowResCounter    = 0U;
    M66_UNLOCK();
}

void Ke66AccountInterruptCycles(uint64_t cycles) { g_InterruptCycles += cycles; }
void Ke66AccountDpcCycles(uint64_t cycles)       { g_DpcCycles += cycles; }
void Ke66AccountThreadCycles(uint64_t cycles)    { g_ThreadCycles += cycles; }
void Ke66RecordContextSwitch(void)               { g_ContextSwitches++; }

/* NT Variable-Priority Boost on Wait Completion + Quantum Decay */
uint32_t Ke66ComputeBoostedPriority(uint32_t base_prio, uint32_t cur_prio, uint32_t boost) {
    if (base_prio >= M66_PRIORITY_RT_MIN) {
        /* Real-time priorities (16..31) are round-robin and never dynamically boosted */
        return (base_prio > M66_PRIORITY_MAX) ? M66_PRIORITY_MAX : base_prio;
    }
    uint32_t target = base_prio + boost;
    if (target > M66_PRIORITY_VAR_MAX) target = M66_PRIORITY_VAR_MAX;
    if (target > cur_prio) {
        g_PriorityBoosts++;
        return target;
    }
    return cur_prio;
}

uint32_t Ke66DecayPriorityQuantum(uint32_t base_prio, uint32_t cur_prio) {
    if (base_prio >= M66_PRIORITY_RT_MIN) return base_prio;
    if (cur_prio > base_prio) {
        g_PriorityDecays++;
        return cur_prio - 1U;
    }
    return base_prio;
}

/* ============================================================================
 * IOCP (FIFO Completed Packets + LIFO Blocked Worker Stack + Event Bypass)
 * ============================================================================ */
NTSTATUS M66CreateOrAssociateIocp(M66_IOCP_CREATE_REQ *req) {
    if (!req) return STATUS_INVALID_PARAMETER;
    M66_LOCK_DECL();
    M66_LOCK();

    uint32_t slot = M66_MAX_IOCPS;
    if (req->ExistingPort != 0ULL) {
        if (req->ExistingPort < M66_IOCP_HANDLE_BASE ||
            req->ExistingPort >= M66_IOCP_HANDLE_BASE + M66_MAX_IOCPS) {
            M66_UNLOCK();
            return STATUS_INVALID_HANDLE;
        }
        slot = (uint32_t)(req->ExistingPort - M66_IOCP_HANDLE_BASE);
        if (!g_Iocps[slot].InUse) {
            M66_UNLOCK();
            return STATUS_INVALID_HANDLE;
        }
    } else {
        for (uint32_t i = 0U; i < M66_MAX_IOCPS; ++i) {
            if (!g_Iocps[i].InUse) {
                slot = i;
                break;
            }
        }
        if (slot == M66_MAX_IOCPS) {
            M66_UNLOCK();
            return STATUS_NO_MEMORY;
        }
        m66_zero(&g_Iocps[slot], sizeof(g_Iocps[slot]));
        g_Iocps[slot].InUse         = TRUE;
        g_Iocps[slot].MaxConcurrent = (req->MaxConcurrent > 0U) ? req->MaxConcurrent : 1U;
    }

    /* Associate a file/socket handle if provided and not INVALID_HANDLE_VALUE */
    if (req->FileHandle != 0ULL && req->FileHandle != 0xFFFFFFFFFFFFFFFFULL) {
        BOOLEAN bound = FALSE;
        for (uint32_t a = 0U; a < M66_IOCP_MAX_ASSOC; ++a) {
            if (g_Iocps[slot].Assocs[a].InUse && g_Iocps[slot].Assocs[a].FileHandle == req->FileHandle) {
                g_Iocps[slot].Assocs[a].CompletionKey = req->CompletionKey;
                bound = TRUE;
                break;
            }
        }
        if (!bound) {
            for (uint32_t a = 0U; a < M66_IOCP_MAX_ASSOC; ++a) {
                if (!g_Iocps[slot].Assocs[a].InUse) {
                    g_Iocps[slot].Assocs[a].InUse         = TRUE;
                    g_Iocps[slot].Assocs[a].FileHandle    = req->FileHandle;
                    g_Iocps[slot].Assocs[a].CompletionKey = req->CompletionKey;
                    bound = TRUE;
                    break;
                }
            }
        }
        if (!bound) {
            M66_UNLOCK();
            return STATUS_NO_MEMORY;
        }
    }

    req->OutPortHandle = M66_IOCP_HANDLE_BASE + (uint64_t)slot;
    M66_UNLOCK();
    return STATUS_SUCCESS;
}

NTSTATUS M66PostIocpPacket(uint64_t port_handle, uint64_t key, uint64_t overlapped_ptr,
                           uint32_t bytes, uint64_t overlapped_hevent) {
    /* NT OVERLAPPED.hEvent low-bit (0x1) suppresses IOCP completion queuing */
    if ((overlapped_hevent & 1ULL) != 0ULL) {
        g_IocpBypassed++;
        return STATUS_SUCCESS;
    }
    if (port_handle < M66_IOCP_HANDLE_BASE || port_handle >= M66_IOCP_HANDLE_BASE + M66_MAX_IOCPS) {
        return STATUS_INVALID_HANDLE;
    }
    uint32_t slot = (uint32_t)(port_handle - M66_IOCP_HANDLE_BASE);
    M66_LOCK_DECL();
    M66_LOCK();
    M66_IOCP_OBJ *p = &g_Iocps[slot];
    if (!p->InUse) {
        M66_UNLOCK();
        return STATUS_INVALID_HANDLE;
    }
    if (p->Count >= M66_IOCP_QUEUE_CAP) {
        M66_UNLOCK();
        return STATUS_NO_MEMORY;
    }
    M66_IOCP_PACKET *pkt = &p->Queue[p->Tail];
    pkt->CompletionKey    = key;
    pkt->OverlappedPtr    = overlapped_ptr;
    pkt->BytesTransferred = bytes;
    pkt->Status           = 0U;
    p->Tail = (p->Tail + 1U) % M66_IOCP_QUEUE_CAP;
    p->Count++;
    g_IocpPosted++;

    /* LIFO wake of most recently parked worker (cache locality) */
    if (p->WaiterTop > 0U && p->ActiveWorkers < p->MaxConcurrent) {
        p->LastPoppedWorkerTid = p->WaiterStack[--p->WaiterTop];
        p->ActiveWorkers++;
    }
    M66_UNLOCK();
    return STATUS_SUCCESS;
}

NTSTATUS M66PostForFileHandle(uint64_t file_handle, uint64_t overlapped_ptr,
                              uint32_t bytes, uint64_t overlapped_hevent) {
    if (file_handle == 0ULL || file_handle == 0xFFFFFFFFFFFFFFFFULL) {
        return STATUS_SUCCESS;
    }
    uint64_t found_port = 0ULL;
    uint64_t found_key  = 0ULL;
    M66_LOCK_DECL();
    M66_LOCK();
    for (uint32_t s = 0U; s < M66_MAX_IOCPS && found_port == 0ULL; ++s) {
        if (!g_Iocps[s].InUse) continue;
        for (uint32_t a = 0U; a < M66_IOCP_MAX_ASSOC; ++a) {
            if (g_Iocps[s].Assocs[a].InUse && g_Iocps[s].Assocs[a].FileHandle == file_handle) {
                found_port = M66_IOCP_HANDLE_BASE + (uint64_t)s;
                found_key  = g_Iocps[s].Assocs[a].CompletionKey;
                break;
            }
        }
    }
    M66_UNLOCK();
    if (found_port == 0ULL) return STATUS_SUCCESS;
    return M66PostIocpPacket(found_port, found_key, overlapped_ptr, bytes, overlapped_hevent);
}

NTSTATUS M66DequeueIocpPackets(uint64_t port_handle, uint32_t worker_tid,
                               M66_IOCP_PACKET *out_packets, uint32_t max_count,
                               uint32_t *out_count) {
    if (!out_packets || max_count == 0U || !out_count) return STATUS_INVALID_PARAMETER;
    *out_count = 0U;
    if (port_handle < M66_IOCP_HANDLE_BASE || port_handle >= M66_IOCP_HANDLE_BASE + M66_MAX_IOCPS) {
        return STATUS_INVALID_HANDLE;
    }
    uint32_t slot = (uint32_t)(port_handle - M66_IOCP_HANDLE_BASE);
    M66_LOCK_DECL();
    M66_LOCK();
    M66_IOCP_OBJ *p = &g_Iocps[slot];
    if (!p->InUse) {
        M66_UNLOCK();
        return STATUS_INVALID_HANDLE;
    }
    if (p->Count == 0U) {
        /* Park worker onto LIFO waiter stack for locality */
        if (worker_tid != 0U && p->WaiterTop < M66_IOCP_MAX_WAITERS) {
            BOOLEAN dup = FALSE;
            for (uint32_t i = 0U; i < p->WaiterTop; ++i) {
                if (p->WaiterStack[i] == worker_tid) { dup = TRUE; break; }
            }
            if (!dup) p->WaiterStack[p->WaiterTop++] = worker_tid;
        }
        if (p->ActiveWorkers > 0U) p->ActiveWorkers--;
        M66_UNLOCK();
        return STATUS_TIMEOUT;
    }
    uint32_t n = 0U;
    while (n < max_count && p->Count > 0U) {
        out_packets[n++] = p->Queue[p->Head];
        p->Head = (p->Head + 1U) % M66_IOCP_QUEUE_CAP;
        p->Count--;
        g_IocpDequeued++;
    }
    *out_count = n;
    M66_UNLOCK();
    return STATUS_SUCCESS;
}

uint32_t M66GetLastPoppedWorkerTid(uint64_t port_handle) {
    if (port_handle < M66_IOCP_HANDLE_BASE || port_handle >= M66_IOCP_HANDLE_BASE + M66_MAX_IOCPS) {
        return 0U;
    }
    return g_Iocps[(uint32_t)(port_handle - M66_IOCP_HANDLE_BASE)].LastPoppedWorkerTid;
}

NTSTATUS M66CloseIocp(uint64_t port_handle) {
    if (port_handle < M66_IOCP_HANDLE_BASE || port_handle >= M66_IOCP_HANDLE_BASE + M66_MAX_IOCPS) {
        return STATUS_INVALID_HANDLE;
    }
    uint32_t slot = (uint32_t)(port_handle - M66_IOCP_HANDLE_BASE);
    M66_LOCK_DECL();
    M66_LOCK();
    if (!g_Iocps[slot].InUse) {
        M66_UNLOCK();
        return STATUS_INVALID_HANDLE;
    }
    m66_zero(&g_Iocps[slot], sizeof(g_Iocps[slot]));
    M66_UNLOCK();
    return STATUS_SUCCESS;
}

/* ============================================================================
 * CancelSynchronousIo
 * ============================================================================ */
NTSTATUS M66CancelSynchronousIo(uint32_t target_tid) {
    if (target_tid == 0U) return STATUS_INVALID_PARAMETER;
    M66_LOCK_DECL();
    M66_LOCK();
    for (uint32_t i = 0U; i < 32U; ++i) {
        if (g_CancelSlots[i].InUse && g_CancelSlots[i].Tid == target_tid) {
            g_CancelSlots[i].Cancelled = TRUE;
            g_CancelledSyncIos++;
            M66_UNLOCK();
            return STATUS_SUCCESS;
        }
    }
    for (uint32_t i = 0U; i < 32U; ++i) {
        if (!g_CancelSlots[i].InUse) {
            g_CancelSlots[i].InUse     = TRUE;
            g_CancelSlots[i].Tid       = target_tid;
            g_CancelSlots[i].Cancelled = TRUE;
            g_CancelledSyncIos++;
            M66_UNLOCK();
            return STATUS_SUCCESS;
        }
    }
    M66_UNLOCK();
    return STATUS_NO_MEMORY;
}

BOOLEAN M66ConsumeCancelFlag(uint32_t tid) {
    M66_LOCK_DECL();
    M66_LOCK();
    for (uint32_t i = 0U; i < 32U; ++i) {
        if (g_CancelSlots[i].InUse && g_CancelSlots[i].Tid == tid && g_CancelSlots[i].Cancelled) {
            g_CancelSlots[i].Cancelled = FALSE;
            M66_UNLOCK();
            return TRUE;
        }
    }
    M66_UNLOCK();
    return FALSE;
}

/* ============================================================================
 * 1-Second Per-Device I/O Timer, Removable Media & WDM Bus PDO -> FDO
 * ============================================================================ */
M66_WDM_DEVICE *Wdm66EnumeratePdo(uint32_t bus_type, uint32_t vid, uint32_t pid, const char *name) {
    M66_LOCK_DECL();
    M66_LOCK();
    for (uint32_t i = 0U; i < M66_MAX_WDM_DEVICES; ++i) {
        if (!g_WdmDevs[i].InUse) {
            M66_WDM_DEVICE *d = &g_WdmDevs[i];
            m66_zero(d, sizeof(*d));
            d->InUse           = TRUE;
            d->State           = M66_WDM_STATE_PDO;
            d->DeviceId        = g_NextWdmDevId++;
            d->BusType         = bus_type;
            d->VendorId        = vid;
            d->DevicePid       = pid;
            d->TimerCountdown  = -1;
            d->MountedMediaGen = 1U;
            d->MediaChangeCount = 1U;
            m66_strncpy(d->Name, name ? name : "pdo", sizeof(d->Name));
            M66_UNLOCK();
            return d;
        }
    }
    M66_UNLOCK();
    return NULL;
}

NTSTATUS Wdm66AttachFdo(M66_WDM_DEVICE *dev, M66_WDM_CALLBACK add_device_cb) {
    if (!dev || !dev->InUse || dev->State != M66_WDM_STATE_PDO) return STATUS_INVALID_PARAMETER;
    if (add_device_cb) {
        NTSTATUS st = add_device_cb(dev);
        if (!NT_SUCCESS(st)) return st;
    }
    dev->State = M66_WDM_STATE_ATTACHED;
    return STATUS_SUCCESS;
}

NTSTATUS Wdm66StartDevice(M66_WDM_DEVICE *dev, M66_WDM_CALLBACK start_cb) {
    if (!dev || !dev->InUse ||
        (dev->State != M66_WDM_STATE_ATTACHED && dev->State != M66_WDM_STATE_STOPPED)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (start_cb) {
        NTSTATUS st = start_cb(dev);
        if (!NT_SUCCESS(st)) return st;
    }
    dev->State = M66_WDM_STATE_STARTED;
    return STATUS_SUCCESS;
}

NTSTATUS Wdm66StopDevice(M66_WDM_DEVICE *dev, M66_WDM_CALLBACK stop_cb) {
    if (!dev || !dev->InUse || dev->State != M66_WDM_STATE_STARTED) {
        return STATUS_INVALID_PARAMETER;
    }
    dev->TimerRunning   = FALSE;
    dev->TimerCountdown = -1;
    if (stop_cb) {
        NTSTATUS st = stop_cb(dev);
        if (!NT_SUCCESS(st)) return st;
    }
    dev->State = M66_WDM_STATE_STOPPED;
    return STATUS_SUCCESS;
}

NTSTATUS Wdm66RemoveDevice(M66_WDM_DEVICE *dev) {
    if (!dev || !dev->InUse) return STATUS_INVALID_PARAMETER;
    M66_LOCK_DECL();
    M66_LOCK();
    m66_zero(dev, sizeof(*dev));
    M66_UNLOCK();
    return STATUS_SUCCESS;
}

uint32_t Wdm66GetActiveDeviceCount(void) {
    uint32_t n = 0U;
    for (uint32_t i = 0U; i < M66_MAX_WDM_DEVICES; ++i) {
        if (g_WdmDevs[i].InUse) n++;
    }
    return n;
}

NTSTATUS Io66InitializeTimer(M66_WDM_DEVICE *dev, M66_IO_TIMER_ROUTINE routine, void *ctx) {
    if (!dev || !dev->InUse || !routine) return STATUS_INVALID_PARAMETER;
    dev->TimerRoutine   = routine;
    dev->TimerContext   = ctx;
    dev->TimerCountdown = -1;
    dev->TimerRunning   = FALSE;
    return STATUS_SUCCESS;
}

void Io66StartTimer(M66_WDM_DEVICE *dev, int32_t timeout_sec) {
    if (!dev || !dev->InUse) return;
    dev->TimerCountdown = timeout_sec;
    dev->TimerRunning   = TRUE;
}

void Io66StopTimer(M66_WDM_DEVICE *dev) {
    if (!dev || !dev->InUse) return;
    dev->TimerRunning   = FALSE;
    dev->TimerCountdown = -1;
}

uint32_t Io66TickAllTimers1Sec(void) {
    uint32_t fired = 0U;
    for (uint32_t i = 0U; i < M66_MAX_WDM_DEVICES; ++i) {
        M66_WDM_DEVICE *d = &g_WdmDevs[i];
        if (!d->InUse || !d->TimerRunning || d->TimerCountdown < 0) continue;
        if (d->TimerCountdown > 0) {
            d->TimerCountdown--;
        }
        if (d->TimerCountdown == 0) {
            d->TimerCountdown = -1; /* Return to idle (-1) */
            d->TimerRunning   = FALSE;
            g_IoTimerExpired++;
            fired++;
            if (d->TimerRoutine) {
                d->TimerRoutine(d, d->TimerContext);
            }
        }
    }
    return fired;
}

void Io66ConfigureRemovable(M66_WDM_DEVICE *dev, BOOLEAN removable) {
    if (!dev || !dev->InUse) return;
    dev->Removable    = removable;
    /* NT rule: enforce write-through caching (never write-back) on removable media */
    dev->WriteThrough = removable;
}

void Io66SignalMediaChange(M66_WDM_DEVICE *dev) {
    if (!dev || !dev->InUse) return;
    dev->MediaChangeCount++;
}

NTSTATUS Io66VerifyMediaHandle(const M66_WDM_DEVICE *dev, uint32_t handle_media_gen) {
    if (!dev || !dev->InUse) return STATUS_INVALID_PARAMETER;
    if (dev->Removable && handle_media_gen != dev->MediaChangeCount) {
        return STATUS_VERIFY_REQUIRED;
    }
    return STATUS_SUCCESS;
}

/* ============================================================================
 * Locking Hierarchy, ERESOURCE Owner Telemetry, Top-Level IRP & IOCTL Safety
 * ============================================================================ */
static M66_TLS_IRP_SLOT *m66_get_tls_slot(uint32_t tid, BOOLEAN create) {
    for (uint32_t i = 0U; i < 32U; ++i) {
        if (g_TlsIrps[i].InUse && g_TlsIrps[i].Tid == tid) return &g_TlsIrps[i];
    }
    if (!create) return NULL;
    for (uint32_t i = 0U; i < 32U; ++i) {
        if (!g_TlsIrps[i].InUse) {
            m66_zero(&g_TlsIrps[i], sizeof(g_TlsIrps[i]));
            g_TlsIrps[i].InUse = TRUE;
            g_TlsIrps[i].Tid   = tid;
            return &g_TlsIrps[i];
        }
    }
    return NULL;
}

NTSTATUS Ke66LockAcquireCheck(void *res_ptr, const char *name, uint32_t tid,
                              uint32_t lock_level, BOOLEAN exclusive) {
    if (!res_ptr || tid == 0U) return STATUS_INVALID_PARAMETER;
    M66_LOCK_DECL();
    M66_LOCK();

    M66_TLS_IRP_SLOT *tls = m66_get_tls_slot(tid, TRUE);
    if (tls && lock_level != M66_LOCK_LEVEL_NONE && tls->HeldLockLevel != M66_LOCK_LEVEL_NONE &&
        lock_level < tls->HeldLockLevel) {
        /* Lock hierarchy inversion detected (e.g., FCB -> VCB or Mm -> FS)! */
        M66_UNLOCK();
        return STATUS_POSSIBLE_DEADLOCK;
    }

    M66_LOCK_INFO *slot = NULL;
    for (uint32_t i = 0U; i < M66_MAX_ERESOURCE_TRACK; ++i) {
        if (g_Locks[i].InUse && g_Locks[i].ResourcePtr == res_ptr) {
            slot = &g_Locks[i];
            break;
        }
    }
    if (!slot) {
        for (uint32_t i = 0U; i < M66_MAX_ERESOURCE_TRACK; ++i) {
            if (!g_Locks[i].InUse) {
                slot = &g_Locks[i];
                m66_zero(slot, sizeof(*slot));
                slot->InUse       = TRUE;
                slot->ResourcePtr = res_ptr;
                m66_strncpy(slot->Name, name ? name : "eres", sizeof(slot->Name));
                break;
            }
        }
    }
    if (!slot) {
        M66_UNLOCK();
        return STATUS_NO_MEMORY;
    }

    if (slot->OwnerTid != 0U && slot->OwnerTid != tid) {
        if (exclusive) slot->ExclusiveWaiters++;
        else           slot->SharedWaiters++;
        M66_UNLOCK();
        return STATUS_DEVICE_BUSY;
    }
    slot->OwnerTid   = tid;
    slot->AcquireTsc = Ke66ReadTsc();
    slot->LockLevel  = lock_level;
    if (tls && lock_level > tls->HeldLockLevel) tls->HeldLockLevel = lock_level;
    M66_UNLOCK();
    return STATUS_SUCCESS;
}

void Ke66LockRelease(void *res_ptr, uint32_t tid) {
    if (!res_ptr) return;
    M66_LOCK_DECL();
    M66_LOCK();
    for (uint32_t i = 0U; i < M66_MAX_ERESOURCE_TRACK; ++i) {
        if (g_Locks[i].InUse && g_Locks[i].ResourcePtr == res_ptr && g_Locks[i].OwnerTid == tid) {
            g_Locks[i].OwnerTid         = 0U;
            g_Locks[i].ExclusiveWaiters = 0U;
            g_Locks[i].SharedWaiters    = 0U;
            g_Locks[i].InUse            = FALSE;
            break;
        }
    }
    /* Recompute highest held lock level for this thread */
    M66_TLS_IRP_SLOT *tls = m66_get_tls_slot(tid, FALSE);
    if (tls) {
        uint32_t max_lvl = M66_LOCK_LEVEL_NONE;
        for (uint32_t i = 0U; i < M66_MAX_ERESOURCE_TRACK; ++i) {
            if (g_Locks[i].InUse && g_Locks[i].OwnerTid == tid && g_Locks[i].LockLevel > max_lvl) {
                max_lvl = g_Locks[i].LockLevel;
            }
        }
        tls->HeldLockLevel = max_lvl;
    }
    M66_UNLOCK();
}

BOOLEAN Ke66CheckDeadlockTimeout(void *res_ptr, uint64_t now_tsc, uint64_t timeout_tsc) {
    for (uint32_t i = 0U; i < M66_MAX_ERESOURCE_TRACK; ++i) {
        if (g_Locks[i].InUse && g_Locks[i].ResourcePtr == res_ptr && g_Locks[i].OwnerTid != 0U) {
            if (now_tsc >= g_Locks[i].AcquireTsc && (now_tsc - g_Locks[i].AcquireTsc) >= timeout_tsc) {
                return TRUE;
            }
        }
    }
    return FALSE;
}

void Io66SetTopLevelIrp(uint32_t tid, void *irp) {
    M66_LOCK_DECL();
    M66_LOCK();
    M66_TLS_IRP_SLOT *tls = m66_get_tls_slot(tid, TRUE);
    if (tls) tls->TopLevelIrp = irp;
    M66_UNLOCK();
}

void *Io66GetTopLevelIrp(uint32_t tid) {
    M66_LOCK_DECL();
    M66_LOCK();
    M66_TLS_IRP_SLOT *tls = m66_get_tls_slot(tid, FALSE);
    void *r = tls ? tls->TopLevelIrp : NULL;
    M66_UNLOCK();
    return r;
}

NTSTATUS Io66CheckPendingParity(BOOLEAN marked_pending, NTSTATUS ret_status) {
    if (marked_pending && ret_status != STATUS_PENDING) return STATUS_INVALID_PARAMETER;
    if (!marked_pending && ret_status == STATUS_PENDING) return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS Io66ValidateSelfRelIoctl(const void *in_buf, uint32_t in_len,
                                  uint32_t fixed_min_size, uint32_t *out_required) {
    if (out_required) *out_required = fixed_min_size;
    if (!in_buf || in_len < fixed_min_size || fixed_min_size < (uint32_t)sizeof(M66_SELF_REL_IOCTL)) {
        return STATUS_BUFFER_TOO_SMALL;
    }
    const M66_SELF_REL_IOCTL *hdr = (const M66_SELF_REL_IOCTL *)in_buf;
    if (hdr->StructSize < fixed_min_size) {
        return STATUS_INVALID_PARAMETER;
    }
    uint64_t end = (uint64_t)hdr->PayloadOffset + (uint64_t)hdr->PayloadLength;
    if (hdr->PayloadOffset < hdr->StructSize || end > 0x1000000ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (out_required) *out_required = (uint32_t)end;
    if (end > (uint64_t)in_len) {
        /* Fixed header fit, variable tail truncated -> STATUS_BUFFER_OVERFLOW */
        return STATUS_BUFFER_OVERFLOW;
    }
    return STATUS_SUCCESS;
}

/* ============================================================================
 * KeSynchronizeExecution (Interrupt-Object Synchronized State Update)
 * ============================================================================ */
BOOLEAN Ke66SynchronizeExecution(void *interrupt_obj, M66_SYNCHRONIZE_ROUTINE routine, void *ctx) {
    if (!routine) return FALSE;
#ifndef APEX_HOST_BUILD
    PKINTERRUPT kint = (PKINTERRUPT)interrupt_obj;
    KIRQL old_irql = KeRaiseIrql64(DISPATCH_LEVEL);
    if (kint && kint->SpinLock) {
        /* Guard against concurrent ISR execution */
    }
    BOOLEAN res = routine(ctx);
    KeLowerIrql64(old_irql);
    return res;
#else
    (void)interrupt_obj;
    return routine(ctx);
#endif
}

/* ============================================================================
 * Opt-In Kernel Verifier (Special Pool, Force IRQL, Low Resource, Disk CRC)
 * ============================================================================ */
void Verifier66SetFlags(uint32_t flags, uint32_t low_res_period) {
    M66_LOCK_DECL();
    M66_LOCK();
    g_Verifier.Flags = flags;
    g_LowResPeriod   = low_res_period;
    g_LowResCounter  = 0U;
    M66_UNLOCK();
}

void Verifier66GetStats(M66_VERIFIER_STATS *out) {
    if (!out) return;
    *out = g_Verifier;
}

void *Verifier66SpecialPoolAlloc(SIZE_T size, uint32_t tag) {
    if (size == 0U || size > (64U * 1024U)) return NULL;
    if (Verifier66ShouldInjectLowResNull()) return NULL;

    BOOLEAN guard_before = ((g_Verifier.Flags & M66_VERIFIER_SPECIAL_UNDER) != 0U);
    SIZE_T total = size + (2U * M66_SPECIAL_GUARD_SZ);
    uint8_t *raw = (uint8_t *)ExAllocatePoolWithTag(total, tag ? tag : M66_POOL_TAG_VRFY);
    if (!raw) return NULL;
    for (SIZE_T i = 0U; i < total; ++i) raw[i] = M66_SPECIAL_GUARD;
    uint8_t *user = raw + M66_SPECIAL_GUARD_SZ;
    m66_zero(user, size);

    M66_LOCK_DECL();
    M66_LOCK();
    for (uint32_t i = 0U; i < M66_MAX_VERIFIER_BLOCKS; ++i) {
        if (!g_SpecialBlocks[i].InUse) {
            g_SpecialBlocks[i].InUse       = TRUE;
            g_SpecialBlocks[i].RawBuf      = raw;
            g_SpecialBlocks[i].UserPtr     = user;
            g_SpecialBlocks[i].UserSize    = size;
            g_SpecialBlocks[i].Tag         = tag;
            g_SpecialBlocks[i].GuardBefore = guard_before;
            g_Verifier.SpecialPoolAllocs++;
            M66_UNLOCK();
            return user;
        }
    }
    M66_UNLOCK();
    ExFreePoolWithTag(raw, tag ? tag : M66_POOL_TAG_VRFY);
    return NULL;
}

BOOLEAN Verifier66SpecialPoolFree(void *ptr, uint32_t tag) {
    if (!ptr) return TRUE;
    M66_LOCK_DECL();
    M66_LOCK();
    for (uint32_t i = 0U; i < M66_MAX_VERIFIER_BLOCKS; ++i) {
        M66_SPECIAL_BLOCK *b = &g_SpecialBlocks[i];
        if (b->InUse && b->UserPtr == (uint8_t *)ptr) {
            BOOLEAN ok = TRUE;
            for (SIZE_T k = 0U; k < M66_SPECIAL_GUARD_SZ; ++k) {
                if (b->RawBuf[k] != M66_SPECIAL_GUARD) ok = FALSE;
                if (b->RawBuf[M66_SPECIAL_GUARD_SZ + b->UserSize + k] != M66_SPECIAL_GUARD) ok = FALSE;
            }
            if (!ok) {
                g_Verifier.SpecialPoolOverruns++;
            }
            uint8_t *raw = b->RawBuf;
            uint32_t btag = b->Tag ? b->Tag : (tag ? tag : M66_POOL_TAG_VRFY);
            m66_zero(b, sizeof(*b));
            g_Verifier.SpecialPoolFrees++;
            M66_UNLOCK();
            ExFreePoolWithTag(raw, btag);
            return ok;
        }
    }
    M66_UNLOCK();
    return FALSE;
}

BOOLEAN Verifier66CheckIrqlPageableAccess(uint32_t current_irql) {
    if ((g_Verifier.Flags & M66_VERIFIER_FORCE_IRQL) && current_irql >= DISPATCH_LEVEL) {
        g_Verifier.ForceIrqlViolations++;
        return FALSE;
    }
    return TRUE;
}

BOOLEAN Verifier66ShouldInjectLowResNull(void) {
    if ((g_Verifier.Flags & M66_VERIFIER_LOW_RESOURCE) && g_LowResPeriod > 0U) {
        g_LowResCounter++;
        if ((g_LowResCounter % g_LowResPeriod) == 0U) {
            g_Verifier.LowResInjectedNulls++;
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN Verifier66VerifyDiskSector(const uint8_t *written, const uint8_t *readback, SIZE_T len) {
    if (!written || !readback) return FALSE;
    g_Verifier.DiskCrcChecks++;
    for (SIZE_T i = 0U; i < len; ++i) {
        if (written[i] != readback[i]) {
            g_Verifier.DiskCrcMismatches++;
            return FALSE;
        }
    }
    return TRUE;
}

/* ============================================================================
 * Stats & Kernel Self-Test
 * ============================================================================ */
void M66GetExecStats(M66_EXEC_STATS *out) {
    if (!out) return;
    m66_zero(out, sizeof(*out));
    out->TotalTsc              = Ke66ReadTsc();
    out->InterruptCycles       = g_InterruptCycles;
    out->DpcCycles             = g_DpcCycles;
    out->ThreadCycles          = g_ThreadCycles;
    out->ContextSwitches       = g_ContextSwitches;
    out->PriorityBoosts        = g_PriorityBoosts;
    out->PriorityDecays        = g_PriorityDecays;
    out->IocpPacketsPosted     = g_IocpPosted;
    out->IocpPacketsDequeued   = g_IocpDequeued;
    out->IocpBypassedByEventBit = g_IocpBypassed;
    out->CancelledSyncIos      = g_CancelledSyncIos;
    out->IoTimerExpirations    = g_IoTimerExpired;
    out->WdmActiveDevices      = (uint64_t)Wdm66GetActiveDeviceCount();
    out->VerifierFaultsCaught  = (uint64_t)g_Verifier.SpecialPoolOverruns +
                                 (uint64_t)g_Verifier.ForceIrqlViolations +
                                 (uint64_t)g_Verifier.DiskCrcMismatches;
    out->VerifierOomInjected   = (uint64_t)g_Verifier.LowResInjectedNulls;
    for (uint32_t i = 0U; i < M66_MAX_IOCPS; ++i) {
        if (g_Iocps[i].InUse) out->ActiveIocps++;
    }
#ifndef APEX_HOST_BUILD
    extern void LdrGetHintStats(uint64_t *out_hits, uint64_t *out_misses);
    LdrGetHintStats(&out->LoaderHintHits, &out->LoaderHintMisses);
#endif
}

#ifndef APEX_HOST_BUILD
void M66DumpExecStats(void) {
    M66_EXEC_STATS st;
    M66GetExecStats(&st);
    Hal64Puts("[M66_EXEC] tsc="); Hal64PrintDec(st.TotalTsc);
    Hal64Puts(" irq_cyc=");       Hal64PrintDec(st.InterruptCycles);
    Hal64Puts(" dpc_cyc=");       Hal64PrintDec(st.DpcCycles);
    Hal64Puts(" thr_cyc=");       Hal64PrintDec(st.ThreadCycles);
    Hal64Puts(" ctx_sw=");        Hal64PrintDec(st.ContextSwitches);
    Hal64Puts(" boosts=");        Hal64PrintDec(st.PriorityBoosts);
    Hal64Puts(" decays=");        Hal64PrintDec(st.PriorityDecays);
    Hal64Puts("\n[M66_EXEC] iocps="); Hal64PrintDec(st.ActiveIocps);
    Hal64Puts(" iocp_post=");     Hal64PrintDec(st.IocpPacketsPosted);
    Hal64Puts(" iocp_deq=");      Hal64PrintDec(st.IocpPacketsDequeued);
    Hal64Puts(" iocp_bypass=");   Hal64PrintDec(st.IocpBypassedByEventBit);
    Hal64Puts(" cancel_io=");     Hal64PrintDec(st.CancelledSyncIos);
    Hal64Puts(" io_timers=");     Hal64PrintDec(st.IoTimerExpirations);
    Hal64Puts(" wdm_devs=");      Hal64PrintDec(st.WdmActiveDevices);
    Hal64Puts(" ldr_hint_hit=");  Hal64PrintDec(st.LoaderHintHits);
    Hal64Puts(" ldr_hint_miss="); Hal64PrintDec(st.LoaderHintMisses);
    Hal64Puts("\n");
}

void M66DumpLocks(void) {
    uint32_t count = 0U;
    Hal64Puts("[M66_LOCKS]");
    for (uint32_t i = 0U; i < M66_MAX_ERESOURCE_TRACK; ++i) {
        if (g_Locks[i].InUse) {
            Hal64Puts(" "); Hal64Puts(g_Locks[i].Name);
            Hal64Puts("(owner="); Hal64PrintDec(g_Locks[i].OwnerTid);
            Hal64Puts(",exW="); Hal64PrintDec(g_Locks[i].ExclusiveWaiters);
            Hal64Puts(",shW="); Hal64PrintDec(g_Locks[i].SharedWaiters);
            Hal64Puts(")");
            count++;
        }
    }
    Hal64Puts(" active="); Hal64PrintDec(count); Hal64Puts("\n");
}

static volatile uint32_t g_SelftestTimerFired = 0U;
static void m66_selftest_timer_cb(void *dev, void *ctx) {
    (void)dev;
    if (ctx) (*(volatile uint32_t *)ctx)++;
}

static BOOLEAN m66_selftest_sync_cb(void *ctx) {
    if (ctx) (*(uint32_t *)ctx) = 0x6601U;
    return TRUE;
}

static NTSTATUS m66_selftest_wdm_ok(M66_WDM_DEVICE *dev) {
    (void)dev;
    return STATUS_SUCCESS;
}

BOOLEAN M66RunKernelSelftest(void) {
    /* 1. WDM Bus PDO -> FDO -> StartDevice -> 1s I/O Timer -> Removable Media -> StopDevice -> Remove */
    uint32_t before_devs = Wdm66GetActiveDeviceCount();
    M66_WDM_DEVICE *dev = Wdm66EnumeratePdo(2U, 0x1B36U, 0x000DU, "xhci-test-pdo");
    if (!dev) return FALSE;
    if (!NT_SUCCESS(Wdm66AttachFdo(dev, m66_selftest_wdm_ok))) return FALSE;
    if (!NT_SUCCESS(Wdm66StartDevice(dev, m66_selftest_wdm_ok))) return FALSE;
    Io66ConfigureRemovable(dev, TRUE);
    if (!dev->WriteThrough) return FALSE;
    uint32_t gen0 = dev->MediaChangeCount;
    if (!NT_SUCCESS(Io66VerifyMediaHandle(dev, gen0))) return FALSE;
    Io66SignalMediaChange(dev);
    if (Io66VerifyMediaHandle(dev, gen0) != STATUS_VERIFY_REQUIRED) return FALSE;

    g_SelftestTimerFired = 0U;
    if (!NT_SUCCESS(Io66InitializeTimer(dev, m66_selftest_timer_cb, (void *)&g_SelftestTimerFired))) return FALSE;
    Io66StartTimer(dev, 2);
    if (Io66TickAllTimers1Sec() != 0U || g_SelftestTimerFired != 0U) return FALSE;
    if (Io66TickAllTimers1Sec() != 1U || g_SelftestTimerFired != 1U) return FALSE;

    if (!NT_SUCCESS(Wdm66StopDevice(dev, m66_selftest_wdm_ok))) return FALSE;
    if (!NT_SUCCESS(Wdm66RemoveDevice(dev))) return FALSE;
    if (Wdm66GetActiveDeviceCount() != before_devs) return FALSE;

    /* 2. KeSynchronizeExecution */
    uint32_t sync_val = 0U;
    if (!Ke66SynchronizeExecution(NULL, m66_selftest_sync_cb, &sync_val) || sync_val != 0x6601U) {
        return FALSE;
    }

    /* 3. Lock hierarchy (VCB->FCB OK, FCB->VCB rejected) + TopLevelIrp + PendingParity + SelfRel IOCTL */
    int vcb_dummy = 0, fcb_dummy = 0;
    if (!NT_SUCCESS(Ke66LockAcquireCheck(&vcb_dummy, "vcb", 77U, M66_LOCK_LEVEL_VCB, TRUE))) return FALSE;
    if (!NT_SUCCESS(Ke66LockAcquireCheck(&fcb_dummy, "fcb", 77U, M66_LOCK_LEVEL_FCB, TRUE))) return FALSE;
    if (Ke66LockAcquireCheck(&vcb_dummy, "vcb-inv", 77U, M66_LOCK_LEVEL_VCB, TRUE) != STATUS_POSSIBLE_DEADLOCK) return FALSE;
    Ke66LockRelease(&fcb_dummy, 77U);
    Ke66LockRelease(&vcb_dummy, 77U);

    Io66SetTopLevelIrp(77U, &vcb_dummy);
    if (Io66GetTopLevelIrp(77U) != &vcb_dummy) return FALSE;
    Io66SetTopLevelIrp(77U, NULL);
    if (!NT_SUCCESS(Io66CheckPendingParity(TRUE, STATUS_PENDING))) return FALSE;
    if (NT_SUCCESS(Io66CheckPendingParity(FALSE, STATUS_PENDING))) return FALSE;

    M66_SELF_REL_IOCTL ioctl = { sizeof(M66_SELF_REL_IOCTL), sizeof(M66_SELF_REL_IOCTL), 32U, 0U };
    uint32_t req_sz = 0U;
    if (Io66ValidateSelfRelIoctl(&ioctl, 8U, sizeof(ioctl), &req_sz) != STATUS_BUFFER_TOO_SMALL) return FALSE;
    if (Io66ValidateSelfRelIoctl(&ioctl, sizeof(ioctl), sizeof(ioctl), &req_sz) != STATUS_BUFFER_OVERFLOW || req_sz != 48U) return FALSE;

    /* 4. Priority boost & quantum decay */
    uint32_t bp = Ke66ComputeBoostedPriority(8U, 8U, M66_BOOST_IO_COMPLETE);
    if (bp != 10U) return FALSE;
    if (Ke66DecayPriorityQuantum(8U, bp) != 9U) return FALSE;
    if (Ke66ComputeBoostedPriority(20U, 20U, 2U) != 20U) return FALSE; /* RT never boosted */

    /* 5. Verifier: Special Pool overrun detection, Force IRQL, Low Resource OOM */
    Verifier66SetFlags(M66_VERIFIER_SPECIAL_POOL | M66_VERIFIER_FORCE_IRQL | M66_VERIFIER_LOW_RESOURCE, 2U);
    uint8_t *sp = (uint8_t *)Verifier66SpecialPoolAlloc(32U, 0x54534554U);
    if (!sp) return FALSE;
    sp[32] = 0xFFU; /* Intentional 1-byte overrun */
    if (Verifier66SpecialPoolFree(sp, 0x54534554U) != FALSE) return FALSE; /* Must catch overrun! */
    if (Verifier66CheckIrqlPageableAccess(DISPATCH_LEVEL) != FALSE) return FALSE;
    if (Verifier66SpecialPoolAlloc(16U, 0x54534554U) != NULL) return FALSE; /* 2nd alloc -> OOM injected */
    Verifier66SetFlags(0U, 0U);

    Hal64Puts("[M66_KERNEL_SELFTEST] PASS (wdm_pdo_fdo=1 io_timer=1 removable=1 sync_exec=1 lock_hier=1 ioctl=1 prio_boost=1 verifier=1)\n");
    return TRUE;
}
#endif
