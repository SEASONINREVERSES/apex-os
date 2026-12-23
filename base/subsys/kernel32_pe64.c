/*
 * Apex OS — Deployable Ring 3 PE32+ KERNEL32.DLL (Milestone 12)
 * Implements Win32 x64 (MS ABI: RCX, RDX, R8, R9) exported functions
 * backed by TEB64 (GS:[0x68]), PEB64 (GS:[0x60]), and Apex OS amd64 SYSCALLs.
 *
 * NOTE: KERNEL32.DLL is packaged as pure RX .text + RO .edata (zero writable
 * static globals). Per-process VM tracking and default heap state live inside
 * the process's already-mapped RW+NX PEB64 page (GS:[0x60]).
 */
#include <stdint.h>
#include "../../public/include/apex_seh_x64.h"
#include <stddef.h>

#define SYSCALL64_DISPLAY_STRING     0x0000ULL
#define SYSCALL64_QUERY_SYSTEM_TIME  0x0001ULL
#define SYSCALL64_ALLOC_VM           0x0002ULL
#define SYSCALL64_TERMINATE_PROCESS  0x0003ULL
#define SYSCALL64_WRITE_CONSOLE      0x0008ULL
#define SYSCALL64_PROTECT_VM         0x0009ULL
#define SYSCALL64_FREE_VM            0x000AULL
#define SYSCALL64_QUERY_VM_PROT      0x000BULL
#define SYSCALL64_ALLOC_VM_EX        0x000CULL
#define SYSCALL64_LDR_LOAD_DLL       0x000DULL
#define SYSCALL64_LDR_FINISH_LOAD    0x000EULL
#define SYSCALL64_LDR_GET_PROC       0x000FULL
#define SYSCALL64_LDR_UNLOAD_DLL     0x0010ULL
#define SYSCALL64_OPEN_FILE          0x0011ULL
#define SYSCALL64_READ_FILE          0x0012ULL
#define SYSCALL64_CLOSE_HANDLE       0x0013ULL
#define SYSCALL64_GET_COMMAND_LINE   0x0014ULL
#define SYSCALL64_EXIT_THREAD        0x0015ULL
#define SYSCALL64_CREATE_THREAD      0x0016ULL
#define SYSCALL64_WAIT_THREAD        0x0017ULL
#define SYSCALL64_WRITE_FILE         0x0018ULL
#define SYSCALL64_FS_INJECT_FAIL     0x0019ULL
#define SYSCALL64_CREATE_PIPE        0x001AULL
#define SYSCALL64_CREATE_PROCESS     0x001BULL
#define SYSCALL64_WAIT_PROCESS       0x001CULL
#define SYSCALL64_QUERY_PROC_INFO    0x001DULL
#define SYSCALL64_SET_HANDLE_INFO    0x001EULL
#define SYSCALL64_SYNC_CREATE        0x001FULL
#define SYSCALL64_SYNC_OP            0x0020ULL
#define SYSCALL64_WAIT_OBJECTS       0x0021ULL
#define SYSCALL64_SLEEP              0x0022ULL
#define SYSCALL64_SEEK_FILE          0x0023ULL
#define SYSCALL64_FS_OP              0x0024ULL
#define SYSCALL64_FIND_FIRST         0x0025ULL
#define SYSCALL64_FIND_NEXT          0x0026ULL
#define SYSCALL64_FIND_CLOSE         0x0027ULL
#define SYSCALL64_MM_ALLOC_VAD       0x2040ULL
#define SYSCALL64_MM_FREE_VAD        0x2041ULL
#define SYSCALL64_MM_PROTECT_VAD     0x2042ULL
#define SYSCALL64_MM_QUERY_VAD       0x2043ULL
#define SYSCALL64_MM_CREATE_SECTION  0x2044ULL
#define SYSCALL64_MM_OPEN_SECTION    0x2045ULL
#define SYSCALL64_MM_MAP_SECTION     0x2046ULL
#define SYSCALL64_MM_UNMAP_SECTION   0x2047ULL
#define SYSCALL64_MM_CLOSE_SECTION   0x2048ULL
#define SYSCALL64_MM_QUERY_STATS     0x2049ULL
#define SYSCALL64_NET_SEND           0x2002ULL
#define SYSCALL64_NET_RECV           0x2003ULL
#define SYSCALL64_M66_IOCP_CREATE    0x2050ULL
#define SYSCALL64_M66_IOCP_POST      0x2051ULL
#define SYSCALL64_M66_IOCP_DEQUEUE   0x2052ULL
#define SYSCALL64_M66_IOCP_CLOSE     0x2053ULL
#define SYSCALL64_M66_IOCP_POST_FILE 0x2054ULL
#define SYSCALL64_M66_CANCEL_SYNC_IO 0x2055ULL
#define SYSCALL64_M66_QUERY_EXEC_STATS 0x2056ULL
#define K32_M66_IOCP_HANDLE_BASE     0x66000000ULL
#define K32_M66_MAX_IOCPS            16ULL
#define K32_WS2_SOCK_TAG             0x53000000ULL
#define K32_WS2_SOCK_MASK            0xFF000000ULL
#define APEX64_FILE_OP_GET_SIZE      0x10ULL
#define APEX64_FILE_OP_SET_EOF       0x11ULL
#define APEX64_FILE_OP_FLUSH         0x12ULL
#define APEX64_FS_OP_GET_ATTR        1ULL
#define APEX64_FS_OP_CREATE_DIR      2ULL
#define APEX64_FS_OP_REMOVE_DIR      3ULL
#define APEX64_FS_OP_DELETE          4ULL
#define APEX64_FS_OP_MOVE            5ULL
#define APEX64_FS_OP_GET_CWD         6ULL
#define APEX64_FS_OP_SET_CWD         7ULL
#define APEX64_FS_OP_FULL_PATH       8ULL
#define STATUS_OBJECT_NAME_EXISTS    ((int32_t)0x40000000L)
#define STATUS_NO_MORE_FILES         ((int32_t)0x80000006L)
#define STATUS_SHARING_VIOLATION     ((int32_t)0xC0000043L)
#define STATUS_FILE_IS_A_DIRECTORY   ((int32_t)0xC00000BAL)
#define STATUS_NEGATIVE_SEEK         ((int32_t)0xC00000F2L)
#define STATUS_DIRECTORY_NOT_EMPTY   ((int32_t)0xC0000101L)
#define STATUS_NOT_A_DIRECTORY       ((int32_t)0xC0000103L)
#define ERROR_NO_MORE_FILES          18U
#define ERROR_SHARING_VIOLATION      32U
#define ERROR_NEGATIVE_SEEK          131U
#define ERROR_DIR_NOT_EMPTY          145U
#define ERROR_ALREADY_EXISTS         183U
#define ERROR_DIRECTORY              267U
#define INVALID_FILE_ATTRIBUTES      0xFFFFFFFFU
#define INVALID_SET_FILE_POINTER     0xFFFFFFFFU
#define MOVEFILE_REPLACE_EXISTING    0x00000001U
#define MOVEFILE_WRITE_THROUGH       0x00000008U
#define APEX64_PROC_INFO_STD_FLAGS   12ULL
#define APEX64_MAX_WAIT_HANDLES      8U
#define APEX64_SYNC_TYPE_EVENT       1ULL
#define APEX64_SYNC_TYPE_MUTEX       2ULL
#define APEX64_SYNC_TYPE_SEMAPHORE   3ULL
#define APEX64_SYNC_OP_EVENT_SET     1ULL
#define APEX64_SYNC_OP_EVENT_RESET   2ULL
#define APEX64_SYNC_OP_MUTEX_RELEASE 3ULL
#define APEX64_SYNC_OP_SEM_RELEASE   4ULL
#define STATUS_ABANDONED_WAIT_0      ((int32_t)0x00000080L)
#define STATUS_TIMEOUT               ((int32_t)0x00000102L)
#define STATUS_PENDING               ((int32_t)0x00000103L)
#define STATUS_END_OF_FILE           ((int32_t)0xC0000011L)
#define STATUS_MUTANT_NOT_OWNED      ((int32_t)0xC0000046L)
#define STATUS_SEMAPHORE_LIMIT_EXCEEDED ((int32_t)0xC0000047L)
#define STATUS_PIPE_BROKEN           ((int32_t)0xC000014BL)
#define STATUS_MUTANT_LIMIT_EXCEEDED ((int32_t)0xC0000191L)
#define STATUS_POSSIBLE_DEADLOCK     ((int32_t)0xC0000194L)
#define ERROR_BROKEN_PIPE            109U
#define ERROR_NOT_OWNER              288U
#define ERROR_TOO_MANY_POSTS         298U
#define ERROR_POSSIBLE_DEADLOCK      1131U
#define WAIT_OBJECT_0                0U
#define WAIT_ABANDONED_0             0x00000080U
#define WAIT_TIMEOUT                 0x00000102U
#define WAIT_FAILED                  0xFFFFFFFFU
#define ERROR_FILE_NOT_FOUND         2U
#define ERROR_ACCESS_DENIED          5U
#define STATUS_ACCESS_DENIED         ((int32_t)0xC0000022L)
#define STATUS_OBJECT_NAME_NOT_FOUND ((int32_t)0xC0000034L)
#define STATUS_OBJECT_NAME_COLLISION ((int32_t)0xC0000035L)
#define STATUS_OBJECT_PATH_NOT_FOUND ((int32_t)0xC000003AL)
#define STATUS_DATA_ERROR            ((int32_t)0xC000003EL)
#define STATUS_DISK_FULL             ((int32_t)0xC000007FL)
#define STATUS_NOT_SUPPORTED         ((int32_t)0xC00000BBL)
#define ERROR_PATH_NOT_FOUND         3U
#define ERROR_WRITE_FAULT            29U
#define ERROR_NOT_SUPPORTED          50U
#define ERROR_FILE_EXISTS            80U
#define ERROR_DISK_FULL              112U

#define PAGE64_PRESENT               0x0000000000000001ULL
#define PAGE64_RW                    0x0000000000000002ULL
#define PAGE64_USER                  0x0000000000000004ULL
#define PAGE64_NX                    0x8000000000000000ULL

#define MEM_COMMIT                   0x00001000U
#define MEM_RESERVE                  0x00002000U
#define MEM_DECOMMIT                 0x00004000U
#define MEM_RELEASE                  0x00008000U
#define MEM_FREE                     0x00010000U
#define MEM_PRIVATE                  0x00020000U
#define MEM_MAPPED                   0x00040000U

#define PAGE_NOACCESS                0x01U
#define PAGE_READONLY                0x02U
#define PAGE_READWRITE               0x04U
#define PAGE_WRITECOPY               0x08U
#define PAGE_EXECUTE_READ            0x20U
#define PAGE_EXECUTE_READWRITE       0x40U
#define PAGE_GUARD                   0x100U

#define K32_MM65_SEC_HANDLE_BASE     0x00006000ULL
#define K32_MM65_MAX_SECTIONS        32U
#define K32_MM65_SEC_NAME_LEN        64U
#define K32_MM65_SEC_PATH_LEN        128U

#define HEAP_ZERO_MEMORY             0x00000008U

#define ERROR_SUCCESS                0U
#define ERROR_INVALID_HANDLE         6U
#define ERROR_NOT_ENOUGH_MEMORY      8U
#define ERROR_INVALID_PARAMETER      87U
#define ERROR_MOD_NOT_FOUND          126U
#define ERROR_PROC_NOT_FOUND         127U
#define ERROR_INVALID_ADDRESS        487U
#define ERROR_NOACCESS               998U
#define ERROR_DLL_INIT_FAILED        1114U

#define STATUS_INVALID_HANDLE        ((int32_t)0xC0000008L)
#define STATUS_INVALID_PARAMETER     ((int32_t)0xC000000DL)
#define STATUS_NO_MEMORY             ((int32_t)0xC0000017L)
#define STATUS_CONFLICTING_ADDRESSES ((int32_t)0xC0000018L)
#define STATUS_PROCEDURE_NOT_FOUND   ((int32_t)0xC000007AL)
#define STATUS_DLL_NOT_FOUND         ((int32_t)0xC0000135L)
#define STATUS_DLL_INIT_FAILED       ((int32_t)0xC0000142L)

#define K32_MAX_VM_REGIONS           64U
#define K32_HEAP_MAGIC               0x41505848U
#define K32_BLK_MAGIC                0x4150424BU
#define K32_LARGE_BLK_MAGIC          0x41504C42U
#define K32_DEFAULT_HEAP_SIZE        (256U * 1024U)
#define K32_HEAP_GROW_SEG_SIZE       (512U * 1024U)
#define K32_HEAP_LARGE_THRESH        (256U * 1024U)
#define K32_MAX_HEAP_SIZE            (256U * 1024U * 1024U)

typedef struct _K32_MM_VAD_ALLOC_REQ {
    uint64_t BaseAddress;
    uint64_t Size;
    uint32_t AllocationType;
    uint32_t Protect;
} K32_MM_VAD_ALLOC_REQ;

typedef struct _K32_MM_SECTION_CREATE_REQ {
    uint64_t FileHandle;
    uint64_t MaxSize;
    uint32_t Protect;
    uint32_t Flags;
    uint64_t OutHandle;
    char     Name[K32_MM65_SEC_NAME_LEN];
    char     FilePath[K32_MM65_SEC_PATH_LEN];
} K32_MM_SECTION_CREATE_REQ;

typedef struct _K32_MM_SECTION_MAP_REQ {
    uint64_t SectionHandle;
    uint64_t FileOffset;
    uint64_t ViewSize;
    uint64_t BaseAddress;
    uint32_t DesiredAccess;
    uint32_t Pad;
} K32_MM_SECTION_MAP_REQ;

typedef struct _K32_VM_ENTRY {
    uint64_t Base;
    uint64_t Size;
} K32_VM_ENTRY;

/* Stored at PEB64 + 0x200 inside the per-process 4 KiB RW+NX PEB page */
typedef struct _K32_PROC_STATE {
    uint32_t          Initialized;
    volatile uint32_t VmLock;
    volatile uint32_t ProcHeapInitLock;
    uint32_t          Pad;
    K32_VM_ENTRY      VmRegions[K32_MAX_VM_REGIONS];
} K32_PROC_STATE;

typedef struct _K32_HEAP_BLOCK {
    uint32_t Magic;
    uint32_t InUse;
    uint64_t Size;
    struct _K32_HEAP_BLOCK *Next;
} K32_HEAP_BLOCK;

typedef struct _K32_HEAP_SEG {
    struct _K32_HEAP_SEG *NextSeg;
    uint64_t              SegSize;
    K32_HEAP_BLOCK       *Head;
} K32_HEAP_SEG;

typedef struct _K32_HEAP_LARGE {
    uint32_t               Magic;
    uint32_t               InUse;
    uint64_t               Size;
    struct _K32_HEAP_LARGE *Next;
} K32_HEAP_LARGE;

typedef struct _K32_HEAP_HEADER {
    uint32_t          Magic;
    uint32_t          IsProcessHeap;
    volatile uint32_t Lock;
    uint32_t          Growable;
    uint64_t          TotalSize;
    uint64_t          MaxSize;
    K32_HEAP_BLOCK   *Head;
    K32_HEAP_SEG     *ExtraSegs;
    K32_HEAP_LARGE   *LargeList;
} K32_HEAP_HEADER;

typedef struct _K32_CRIT_SEC {
    volatile uint32_t Lock;
    uint32_t          OwnerTid;
    uint32_t          RecursionCount;
    uint32_t          Reserved[7];
} K32_CRIT_SEC;

typedef struct _K32_OVERLAPPED {
    uint64_t Internal;
    uint64_t InternalHigh;
    uint32_t Offset;
    uint32_t OffsetHigh;
    void    *hEvent;
} K32_OVERLAPPED;

typedef struct _K32_OVERLAPPED_ENTRY {
    uint64_t        lpCompletionKey;
    K32_OVERLAPPED *lpOverlapped;
    uint64_t        Internal;
    uint32_t        dwNumberOfBytesTransferred;
    uint32_t        Pad;
} K32_OVERLAPPED_ENTRY;

typedef struct _K32_M66_IOCP_PACKET {
    uint64_t CompletionKey;
    uint64_t OverlappedPtr;
    uint32_t BytesTransferred;
    uint32_t Status;
} K32_M66_IOCP_PACKET;

typedef struct _K32_M66_IOCP_CREATE_REQ {
    uint64_t FileHandle;
    uint64_t ExistingPort;
    uint64_t CompletionKey;
    uint32_t MaxConcurrent;
    uint32_t Pad;
    uint64_t OutPortHandle;
} K32_M66_IOCP_CREATE_REQ;

typedef struct _K32_M66_IOCP_DEQUEUE_REQ {
    uint64_t PortHandle;
    uint64_t EntriesUserPtr;
    uint32_t MaxCount;
    uint32_t TimeoutMs;
    uint32_t OutCount;
    uint32_t WorkerTid;
} K32_M66_IOCP_DEQUEUE_REQ;

typedef struct _K32_M66_IOCP_POST_REQ {
    uint64_t PortHandle;
    uint64_t CompletionKey;
    uint64_t OverlappedPtr;
    uint32_t BytesTransferred;
    uint32_t Flags;
} K32_M66_IOCP_POST_REQ;

typedef struct _K32_NET_IO_ARGS {
    uint32_t SockId;
    uint32_t FlagsOrTimeoutMs;
    uint64_t UserBuf;
    uint32_t LenOrCap;
    uint32_t DstIp;
    uint16_t DstPort;
    uint16_t Reserved;
    uint64_t OutLenPtr;
    uint64_t OutPeerPtr;
} K32_NET_IO_ARGS;

typedef uint32_t (__attribute__((ms_abi)) *K32_THREAD_FN)(void *param);
typedef struct _K32_THREAD_START {
    K32_THREAD_FN Fn;
    void         *Param;
} K32_THREAD_START;

static inline void k32_spin_lock(volatile uint32_t *lk) {
    while (__sync_lock_test_and_set(lk, 1U) != 0U) {
        __asm__ __volatile__ ("pause" ::: "memory");
    }
}

static inline void k32_spin_unlock(volatile uint32_t *lk) {
    __sync_lock_release(lk);
}

static inline uint32_t k32_current_tid(void) {
    uint64_t tid = 0ULL;
    __asm__ __volatile__ ("movq %%gs:0x48, %0" : "=r"(tid));
    return (tid != 0ULL) ? (uint32_t)tid : 1U;
}

typedef struct _K32_LDR_LOAD_INFO {
    uint64_t ImageBase;
    uint64_t EntryPoint;
    uint32_t SizeOfImage;
    uint32_t NeedsDllMain;
} K32_LDR_LOAD_INFO;

typedef int32_t (__attribute__((ms_abi)) *K32_DLLMAIN_FN)(void *hinst, uint32_t reason, void *reserved);

static inline int64_t apex_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(ord), "r"(r10), "r"(rdx), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    return ret;
}

static inline uint8_t *k32_get_peb(void) {
    uint64_t peb;
    __asm__ __volatile__ ("movq %%gs:0x60, %0" : "=r"(peb));
    return (uint8_t *)(uintptr_t)peb;
}

static inline K32_PROC_STATE *k32_get_state(void) {
    return (K32_PROC_STATE *)(k32_get_peb() + 0x200U);
}

static inline void k32_set_err(uint32_t err) {
    __asm__ __volatile__ ("movl %0, %%gs:0x68" : : "r"(err) : "memory");
}

static int win32_prot_to_pte(uint32_t flProtect, uint64_t *out_pte) {
    switch (flProtect & 0xFFU) {
        case PAGE_READONLY:
            *out_pte = PAGE64_USER | PAGE64_NX;
            return 1;
        case PAGE_READWRITE:
        case 0x08U: /* PAGE_WRITECOPY */
            *out_pte = PAGE64_USER | PAGE64_RW | PAGE64_NX;
            return 1;
        case 0x10U: /* PAGE_EXECUTE */
        case PAGE_EXECUTE_READ:
            *out_pte = PAGE64_USER;
            return 1;
        default:
            /* Strict W^X: PAGE_EXECUTE_READWRITE and unsupported flags rejected */
            return 0;
    }
}

static uint32_t pte_to_win32_prot(uint64_t pte) {
    int is_rw = ((pte & PAGE64_RW) != 0ULL);
    int is_nx = ((pte & PAGE64_NX) != 0ULL);
    if (is_rw && is_nx)  return PAGE_READWRITE;
    if (!is_rw && is_nx) return PAGE_READONLY;
    if (!is_rw && !is_nx) return PAGE_EXECUTE_READ;
    return PAGE_READONLY;
}

static uint32_t ntstatus_to_win32_err(int32_t st) {
    if (st >= 0) return ERROR_SUCCESS;
    switch (st) {
        case STATUS_INVALID_HANDLE:        return ERROR_INVALID_HANDLE;
        case STATUS_INVALID_PARAMETER:     return ERROR_INVALID_PARAMETER;
        case STATUS_NO_MEMORY:             return ERROR_NOT_ENOUGH_MEMORY;
        case STATUS_CONFLICTING_ADDRESSES: return ERROR_INVALID_ADDRESS;
        case STATUS_PROCEDURE_NOT_FOUND:   return ERROR_PROC_NOT_FOUND;
        case STATUS_DLL_NOT_FOUND:         return ERROR_MOD_NOT_FOUND;
        case STATUS_DLL_INIT_FAILED:       return ERROR_DLL_INIT_FAILED;
        case STATUS_ACCESS_DENIED:         return ERROR_ACCESS_DENIED;
        case STATUS_OBJECT_NAME_NOT_FOUND: return ERROR_FILE_NOT_FOUND;
        case STATUS_OBJECT_NAME_COLLISION: return ERROR_FILE_EXISTS;
        case STATUS_OBJECT_PATH_NOT_FOUND: return ERROR_PATH_NOT_FOUND;
        case STATUS_DATA_ERROR:            return ERROR_WRITE_FAULT;
        case STATUS_DISK_FULL:             return ERROR_DISK_FULL;
        case STATUS_NOT_SUPPORTED:         return ERROR_NOT_SUPPORTED;
        case STATUS_PIPE_BROKEN:           return ERROR_BROKEN_PIPE;
        case STATUS_MUTANT_NOT_OWNED:      return ERROR_NOT_OWNER;
        case STATUS_SEMAPHORE_LIMIT_EXCEEDED: return ERROR_TOO_MANY_POSTS;
        case STATUS_MUTANT_LIMIT_EXCEEDED: return ERROR_TOO_MANY_POSTS;
        case STATUS_POSSIBLE_DEADLOCK:     return ERROR_POSSIBLE_DEADLOCK;
        case STATUS_NO_MORE_FILES:         return ERROR_NO_MORE_FILES;
        case STATUS_SHARING_VIOLATION:     return ERROR_SHARING_VIOLATION;
        case STATUS_FILE_IS_A_DIRECTORY:   return ERROR_ACCESS_DENIED;
        case STATUS_NEGATIVE_SEEK:         return ERROR_NEGATIVE_SEEK;
        case STATUS_DIRECTORY_NOT_EMPTY:   return ERROR_DIR_NOT_EMPTY;
        case STATUS_NOT_A_DIRECTORY:       return ERROR_DIRECTORY;
        default:                           return ERROR_NOACCESS;
    }
}

__attribute__((ms_abi, section(".text.entry")))
int32_t DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}

__attribute__((ms_abi))
uint32_t GetLastError(void) {
    uint32_t err;
    __asm__ __volatile__ ("movl %%gs:0x68, %0" : "=r"(err));
    return err;
}

__attribute__((ms_abi))
void SetLastError(uint32_t err) {
    k32_set_err(err);
}

__attribute__((ms_abi))
uint64_t GetTickCount64(void) {
    uint64_t ticks = 0;
    apex_syscall4(SYSCALL64_QUERY_SYSTEM_TIME, (uint64_t)(uintptr_t)&ticks, 0, 0, 0);
    return ticks * 10ULL;
}

__attribute__((ms_abi))
uint64_t GetStdHandle(uint32_t std_handle) {
    if (std_handle == 0xFFFFFFF6U || std_handle == 0xFFFFFFF5U || std_handle == 0xFFFFFFF4U) {
        return (uint64_t)std_handle;
    }
    k32_set_err(ERROR_INVALID_HANDLE);
    return 0xFFFFFFFFFFFFFFFFULL;
}

static inline void k32_pending_backoff(void) {
    (void)apex_syscall4(SYSCALL64_SLEEP, 0ULL, 0ULL, 0ULL, 0ULL);
}

__attribute__((ms_abi))
int32_t WriteConsoleA(uint64_t handle, const char *buf, uint32_t len, uint32_t *written, void *reserved) {
    (void)reserved;
    if (!buf && len > 0U) {
        if (written) *written = 0U;
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint64_t is_stderr = (handle == 0xFFFFFFF4ULL || handle == 2ULL) ? 1ULL : 0ULL;
    uint32_t total = 0U;
    while (total < len) {
        uint32_t chunk = len - total;
        if (chunk > 4096U) chunk = 4096U;
        uint32_t got_w = 0U;
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_WRITE_CONSOLE,
                                   (uint64_t)(uintptr_t)(buf + total),
                                   (uint64_t)chunk,
                                   (uint64_t)(uintptr_t)&got_w,
                                   is_stderr);
        if (st == STATUS_PENDING) {
            k32_pending_backoff();
            continue;
        }
        if (st < 0) {
            if (written) *written = total;
            k32_set_err(ntstatus_to_win32_err(st));
            return 0;
        }
        total += (got_w > 0U) ? got_w : chunk;
    }
    if (written) *written = total;
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
void ExitProcess(uint32_t exit_code) {
    apex_syscall4(SYSCALL64_TERMINATE_PROCESS, 0, (uint64_t)exit_code, 0, 0);
    for (;;) {}
}

/* =========================================================================
 * Milestone 12 / 65: Virtual Memory APIs (VAD-backed Demand-Zero VirtualAlloc / VirtualFree / VirtualProtect)
 * ========================================================================= */
__attribute__((ms_abi))
void *VirtualAlloc(void *lpAddress, size_t dwSize, uint32_t flAllocationType, uint32_t flProtect) {
    if (dwSize == 0 || dwSize > (256U * 1024U * 1024U)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if ((flAllocationType & (MEM_COMMIT | MEM_RESERVE)) == 0U ||
        (flAllocationType & ~(MEM_COMMIT | MEM_RESERVE)) != 0U) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    K32_MM_VAD_ALLOC_REQ req;
    req.BaseAddress    = (uint64_t)(uintptr_t)lpAddress;
    req.Size           = (uint64_t)dwSize;
    req.AllocationType = flAllocationType;
    req.Protect        = flProtect;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_MM_ALLOC_VAD,
                                        (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
    if (st < 0 || req.BaseAddress == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)req.BaseAddress;
}

__attribute__((ms_abi))
int32_t VirtualFree(void *lpAddress, size_t dwSize, uint32_t dwFreeType) {
    if (!lpAddress || (dwFreeType != MEM_RELEASE && dwFreeType != MEM_DECOMMIT)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (dwFreeType == MEM_RELEASE && dwSize != 0U) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint64_t base = (uint64_t)(uintptr_t)lpAddress;
    int32_t vst = (int32_t)apex_syscall4(SYSCALL64_MM_FREE_VAD,
                                         base, (uint64_t)dwSize, (uint64_t)dwFreeType, 0ULL);
    if (vst >= 0) {
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
    if (dwFreeType == MEM_RELEASE) {
        K32_PROC_STATE *st_tbl = k32_get_state();
        k32_spin_lock(&st_tbl->VmLock);
        for (uint32_t i = 0; i < K32_MAX_VM_REGIONS; ++i) {
            if (st_tbl->VmRegions[i].Base == base && st_tbl->VmRegions[i].Size > 0ULL) {
                uint64_t sz = st_tbl->VmRegions[i].Size;
                int32_t st = (int32_t)apex_syscall4(SYSCALL64_FREE_VM, base, sz, 0, 0);
                if (st < 0) {
                    k32_spin_unlock(&st_tbl->VmLock);
                    k32_set_err(ntstatus_to_win32_err(st));
                    return 0;
                }
                st_tbl->VmRegions[i].Base = 0ULL;
                st_tbl->VmRegions[i].Size = 0ULL;
                k32_spin_unlock(&st_tbl->VmLock);
                k32_set_err(ERROR_SUCCESS);
                return 1;
            }
        }
        k32_spin_unlock(&st_tbl->VmLock);
    }
    k32_set_err(ntstatus_to_win32_err(vst));
    return 0;
}

__attribute__((ms_abi))
int32_t VirtualProtect(void *lpAddress, size_t dwSize, uint32_t flNewProtect, uint32_t *lpflOldProtect) {
    if (!lpAddress || dwSize == 0 || !lpflOldProtect) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint32_t vad_old = 0U;
    int32_t vst = (int32_t)apex_syscall4(SYSCALL64_MM_PROTECT_VAD,
                                         (uint64_t)(uintptr_t)lpAddress,
                                         (uint64_t)dwSize,
                                         (uint64_t)flNewProtect,
                                         (uint64_t)(uintptr_t)&vad_old);
    if (vst >= 0) {
        *lpflOldProtect = vad_old;
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
    /* Fallback for non-VAD regions (e.g. PE image sections / pseudo-reloc) */
    uint64_t old_pte = 0ULL;
    int32_t qst = (int32_t)apex_syscall4(SYSCALL64_QUERY_VM_PROT,
                                         (uint64_t)(uintptr_t)lpAddress,
                                         (uint64_t)(uintptr_t)&old_pte, 0, 0);
    if (qst < 0) {
        k32_set_err(ntstatus_to_win32_err(vst));
        return 0;
    }
    uint64_t new_pte = 0ULL;
    uint32_t base_prot = flNewProtect & 0xFFU;
    if ((base_prot == PAGE_EXECUTE_READWRITE || base_prot == 0x80U /* PAGE_EXECUTE_WRITECOPY */) &&
        (old_pte & PAGE64_NX) != 0ULL && (old_pte & PAGE64_RW) == 0ULL) {
        new_pte = PAGE64_USER | PAGE64_RW | PAGE64_NX;
    } else if (!win32_prot_to_pte(flNewProtect, &new_pte)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    int32_t pst = (int32_t)apex_syscall4(SYSCALL64_PROTECT_VM,
                                         (uint64_t)(uintptr_t)lpAddress,
                                         (uint64_t)dwSize,
                                         new_pte, 0);
    if (pst < 0) {
        k32_set_err(ntstatus_to_win32_err(pst));
        return 0;
    }
    *lpflOldProtect = pte_to_win32_prot(old_pte);
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

/* =========================================================================
 * Milestone 12 / 65: Dynamic Win32 Process Heap APIs (Multi-Segment + Large VAD Blocks)
 * ========================================================================= */
static void *k32_init_heap_arena(size_t arena_size, size_t max_size, uint32_t is_proc_heap) {
    if (arena_size < 65536U) arena_size = 65536U;
    if (arena_size > K32_MAX_HEAP_SIZE) arena_size = K32_MAX_HEAP_SIZE;
    void *mem = VirtualAlloc(NULL, arena_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem) return NULL;
    uint64_t aligned = ((uint64_t)arena_size + 4095ULL) & ~4095ULL;
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)mem;
    hdr->Magic         = K32_HEAP_MAGIC;
    hdr->IsProcessHeap = is_proc_heap;
    hdr->Lock          = 0U;
    hdr->Growable      = (max_size == 0U) ? 1U : 0U;
    hdr->TotalSize     = aligned;
    hdr->MaxSize       = (uint64_t)max_size;
    hdr->ExtraSegs     = NULL;
    hdr->LargeList     = NULL;
    uint64_t hdr_off   = (sizeof(K32_HEAP_HEADER) + 15ULL) & ~15ULL;
    K32_HEAP_BLOCK *first = (K32_HEAP_BLOCK *)((uint8_t *)mem + hdr_off);
    first->Magic = K32_BLK_MAGIC;
    first->InUse = 0U;
    first->Size  = aligned - hdr_off - sizeof(K32_HEAP_BLOCK);
    first->Next  = NULL;
    hdr->Head    = first;
    return mem;
}

static K32_HEAP_SEG *k32_heap_add_seg_locked(K32_HEAP_HEADER *hdr, uint64_t min_bytes) {
    if (!hdr->Growable) return NULL;
    uint64_t seg_sz = K32_HEAP_GROW_SEG_SIZE;
    uint64_t min_need = ((min_bytes + sizeof(K32_HEAP_SEG) + sizeof(K32_HEAP_BLOCK) + 4095ULL) & ~4095ULL);
    if (min_need > seg_sz) seg_sz = min_need;
    void *mem = VirtualAlloc(NULL, (size_t)seg_sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem) return NULL;
    K32_HEAP_SEG *seg = (K32_HEAP_SEG *)mem;
    uint64_t off = (sizeof(K32_HEAP_SEG) + 15ULL) & ~15ULL;
    K32_HEAP_BLOCK *first = (K32_HEAP_BLOCK *)((uint8_t *)mem + off);
    first->Magic = K32_BLK_MAGIC;
    first->InUse = 0U;
    first->Size  = seg_sz - off - sizeof(K32_HEAP_BLOCK);
    first->Next  = NULL;
    seg->SegSize   = seg_sz;
    seg->Head      = first;
    seg->NextSeg   = hdr->ExtraSegs;
    hdr->ExtraSegs = seg;
    return seg;
}

__attribute__((ms_abi))
void *GetProcessHeap(void) {
    volatile uint64_t *peb_heap = (volatile uint64_t *)(k32_get_peb() + 0x30U);
    uint64_t existing = *peb_heap;
    if (existing != 0ULL) {
        k32_set_err(ERROR_SUCCESS);
        return (void *)(uintptr_t)existing;
    }
    K32_PROC_STATE *st_tbl = k32_get_state();
    k32_spin_lock(&st_tbl->ProcHeapInitLock);
    existing = *peb_heap;
    if (existing == 0ULL) {
        void *h = k32_init_heap_arena(K32_DEFAULT_HEAP_SIZE, 0U, 1U);
        if (!h) {
            k32_spin_unlock(&st_tbl->ProcHeapInitLock);
            return NULL;
        }
        existing = (uint64_t)(uintptr_t)h;
        *peb_heap = existing;
    }
    k32_spin_unlock(&st_tbl->ProcHeapInitLock);
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)existing;
}

__attribute__((ms_abi))
void *HeapCreate(uint32_t flOptions, size_t dwInitialSize, size_t dwMaximumSize) {
    (void)flOptions;
    size_t init_sz = (dwInitialSize > 0U) ? dwInitialSize : ((dwMaximumSize > 0U) ? dwMaximumSize : 65536U);
    if (dwMaximumSize > 0U && init_sz > dwMaximumSize) init_sz = dwMaximumSize;
    if (init_sz > K32_MAX_HEAP_SIZE) {
        k32_set_err(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    return k32_init_heap_arena(init_sz, dwMaximumSize, 0U);
}

__attribute__((ms_abi))
int32_t HeapDestroy(void *hHeap) {
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)hHeap;
    if (!hdr || hdr->Magic != K32_HEAP_MAGIC || hdr->IsProcessHeap) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return 0;
    }
    k32_spin_lock(&hdr->Lock);
    if (hdr->Magic != K32_HEAP_MAGIC || hdr->IsProcessHeap) {
        k32_spin_unlock(&hdr->Lock);
        k32_set_err(ERROR_INVALID_HANDLE);
        return 0;
    }
    K32_HEAP_SEG *seg = hdr->ExtraSegs;
    K32_HEAP_LARGE *lrg = hdr->LargeList;
    hdr->ExtraSegs = NULL;
    hdr->LargeList = NULL;
    hdr->Magic = 0U;
    k32_spin_unlock(&hdr->Lock);

    while (lrg) {
        K32_HEAP_LARGE *next = lrg->Next;
        lrg->Magic = 0U;
        (void)VirtualFree(lrg, 0U, MEM_RELEASE);
        lrg = next;
    }
    while (seg) {
        K32_HEAP_SEG *next = seg->NextSeg;
        (void)VirtualFree(seg, 0U, MEM_RELEASE);
        seg = next;
    }
    return VirtualFree(hHeap, 0U, MEM_RELEASE);
}

static void *k32_heap_try_list_alloc(K32_HEAP_BLOCK *head, uint64_t need, uint32_t dwFlags) {
    K32_HEAP_BLOCK *cur = head;
    while (cur) {
        if (cur->Magic != K32_BLK_MAGIC) return NULL;
        if (!cur->InUse && cur->Size >= need) {
            if (cur->Size >= need + sizeof(K32_HEAP_BLOCK) + 16ULL) {
                K32_HEAP_BLOCK *split = (K32_HEAP_BLOCK *)((uint8_t *)cur + sizeof(K32_HEAP_BLOCK) + need);
                split->Magic = K32_BLK_MAGIC;
                split->InUse = 0U;
                split->Size  = cur->Size - need - sizeof(K32_HEAP_BLOCK);
                split->Next  = cur->Next;
                cur->Size    = need;
                cur->Next    = split;
            }
            cur->InUse = 1U;
            uint8_t *payload = (uint8_t *)cur + sizeof(K32_HEAP_BLOCK);
            if (dwFlags & HEAP_ZERO_MEMORY) {
                for (uint64_t i = 0; i < need; ++i) payload[i] = 0U;
            }
            return payload;
        }
        cur = cur->Next;
    }
    return NULL;
}

static void *k32_heap_alloc_locked(K32_HEAP_HEADER *hdr, uint32_t dwFlags, size_t dwBytes, uint32_t *out_err) {
    if (dwBytes > K32_MAX_HEAP_SIZE) {
        *out_err = ERROR_NOT_ENOUGH_MEMORY;
        return NULL;
    }
    uint64_t need = (dwBytes == 0) ? 16ULL : (((uint64_t)dwBytes + 15ULL) & ~15ULL);
    if (hdr->Growable && need >= K32_HEAP_LARGE_THRESH) {
        uint64_t total = (sizeof(K32_HEAP_LARGE) + need + 4095ULL) & ~4095ULL;
        void *mem = VirtualAlloc(NULL, (size_t)total, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!mem) {
            *out_err = ERROR_NOT_ENOUGH_MEMORY;
            return NULL;
        }
        K32_HEAP_LARGE *lrg = (K32_HEAP_LARGE *)mem;
        lrg->Magic = K32_LARGE_BLK_MAGIC;
        lrg->InUse = 1U;
        lrg->Size  = need;
        lrg->Next  = hdr->LargeList;
        hdr->LargeList = lrg;
        *out_err = ERROR_SUCCESS;
        return (uint8_t *)lrg + sizeof(K32_HEAP_LARGE);
    }

    void *p = k32_heap_try_list_alloc(hdr->Head, need, dwFlags);
    if (p) { *out_err = ERROR_SUCCESS; return p; }

    K32_HEAP_SEG *seg = hdr->ExtraSegs;
    while (seg) {
        p = k32_heap_try_list_alloc(seg->Head, need, dwFlags);
        if (p) { *out_err = ERROR_SUCCESS; return p; }
        seg = seg->NextSeg;
    }

    if (hdr->Growable) {
        K32_HEAP_SEG *nseg = k32_heap_add_seg_locked(hdr, need);
        if (nseg) {
            p = k32_heap_try_list_alloc(nseg->Head, need, dwFlags);
            if (p) { *out_err = ERROR_SUCCESS; return p; }
        }
    }
    *out_err = ERROR_NOT_ENOUGH_MEMORY;
    return NULL;
}

static void k32_heap_coalesce(K32_HEAP_BLOCK *head) {
    K32_HEAP_BLOCK *cur = head;
    while (cur && cur->Next) {
        if (!cur->InUse && !cur->Next->InUse &&
            (uint8_t *)cur + sizeof(K32_HEAP_BLOCK) + cur->Size == (uint8_t *)cur->Next) {
            cur->Size += sizeof(K32_HEAP_BLOCK) + cur->Next->Size;
            cur->Next  = cur->Next->Next;
        } else {
            cur = cur->Next;
        }
    }
}

static int32_t k32_heap_free_locked(K32_HEAP_HEADER *hdr, void *lpMem, uint32_t *out_err) {
    if (!lpMem) {
        *out_err = ERROR_SUCCESS;
        return 1;
    }
    /* Check large VAD-backed blocks first */
    K32_HEAP_LARGE **lpp = &hdr->LargeList;
    while (*lpp) {
        K32_HEAP_LARGE *cur = *lpp;
        if ((uint8_t *)cur + sizeof(K32_HEAP_LARGE) == (uint8_t *)lpMem) {
            *lpp = cur->Next;
            cur->Magic = 0U;
            cur->InUse = 0U;
            (void)VirtualFree(cur, 0U, MEM_RELEASE);
            *out_err = ERROR_SUCCESS;
            return 1;
        }
        lpp = &cur->Next;
    }

    uint64_t p = (uint64_t)(uintptr_t)lpMem;
    uint64_t lo = (uint64_t)(uintptr_t)hdr;
    uint64_t hi = lo + hdr->TotalSize;
    K32_HEAP_BLOCK *seg_head = NULL;
    if (p >= lo + sizeof(K32_HEAP_HEADER) && p < hi) {
        seg_head = hdr->Head;
    } else {
        K32_HEAP_SEG *seg = hdr->ExtraSegs;
        while (seg) {
            uint64_t slo = (uint64_t)(uintptr_t)seg;
            uint64_t shi = slo + seg->SegSize;
            if (p >= slo + sizeof(K32_HEAP_SEG) && p < shi) {
                seg_head = seg->Head;
                break;
            }
            seg = seg->NextSeg;
        }
    }
    if (!seg_head) {
        *out_err = ERROR_INVALID_PARAMETER;
        return 0;
    }
    K32_HEAP_BLOCK *blk = (K32_HEAP_BLOCK *)((uint8_t *)lpMem - sizeof(K32_HEAP_BLOCK));
    if (blk->Magic != K32_BLK_MAGIC || !blk->InUse) {
        *out_err = ERROR_INVALID_PARAMETER;
        return 0;
    }
    blk->InUse = 0U;
    k32_heap_coalesce(seg_head);
    *out_err = ERROR_SUCCESS;
    return 1;
}

static int32_t k32_heap_block_size_locked(K32_HEAP_HEADER *hdr, const void *lpMem, uint64_t *out_sz) {
    if (!lpMem || !out_sz) return 0;
    K32_HEAP_LARGE *lrg = hdr->LargeList;
    while (lrg) {
        if ((const uint8_t *)lrg + sizeof(K32_HEAP_LARGE) == (const uint8_t *)lpMem) {
            *out_sz = lrg->Size;
            return 1;
        }
        lrg = lrg->Next;
    }
    const K32_HEAP_BLOCK *blk = (const K32_HEAP_BLOCK *)((const uint8_t *)lpMem - sizeof(K32_HEAP_BLOCK));
    if (blk->Magic == K32_BLK_MAGIC && blk->InUse) {
        *out_sz = blk->Size;
        return 1;
    }
    return 0;
}

__attribute__((ms_abi))
void *HeapAlloc(void *hHeap, uint32_t dwFlags, size_t dwBytes) {
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)hHeap;
    if (!hdr || hdr->Magic != K32_HEAP_MAGIC) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return NULL;
    }
    k32_spin_lock(&hdr->Lock);
    uint32_t err = ERROR_SUCCESS;
    void *res = NULL;
    if (hdr->Magic != K32_HEAP_MAGIC) {
        err = ERROR_INVALID_HANDLE;
    } else {
        res = k32_heap_alloc_locked(hdr, dwFlags, dwBytes, &err);
    }
    k32_spin_unlock(&hdr->Lock);
    k32_set_err(err);
    return res;
}

__attribute__((ms_abi))
int32_t HeapFree(void *hHeap, uint32_t dwFlags, void *lpMem) {
    (void)dwFlags;
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)hHeap;
    if (!hdr || hdr->Magic != K32_HEAP_MAGIC) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return 0;
    }
    k32_spin_lock(&hdr->Lock);
    uint32_t err = ERROR_SUCCESS;
    int32_t ok = 0;
    if (hdr->Magic != K32_HEAP_MAGIC) {
        err = ERROR_INVALID_HANDLE;
    } else {
        ok = k32_heap_free_locked(hdr, lpMem, &err);
    }
    k32_spin_unlock(&hdr->Lock);
    k32_set_err(err);
    return ok;
}

__attribute__((ms_abi))
size_t HeapSize(void *hHeap, uint32_t dwFlags, const void *lpMem) {
    (void)dwFlags;
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)hHeap;
    if (!hdr || hdr->Magic != K32_HEAP_MAGIC || !lpMem) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return (size_t)-1;
    }
    k32_spin_lock(&hdr->Lock);
    uint64_t sz = 0ULL;
    int32_t ok = (hdr->Magic == K32_HEAP_MAGIC) ? k32_heap_block_size_locked(hdr, lpMem, &sz) : 0;
    k32_spin_unlock(&hdr->Lock);
    if (!ok) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return (size_t)-1;
    }
    k32_set_err(ERROR_SUCCESS);
    return (size_t)sz;
}

__attribute__((ms_abi))
void *HeapReAlloc(void *hHeap, uint32_t dwFlags, void *lpMem, size_t dwBytes) {
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)hHeap;
    if (!hdr || hdr->Magic != K32_HEAP_MAGIC) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return NULL;
    }
    if (!lpMem) return HeapAlloc(hHeap, dwFlags, dwBytes);
    k32_spin_lock(&hdr->Lock);
    uint64_t old_sz = 0ULL;
    if (hdr->Magic != K32_HEAP_MAGIC || !k32_heap_block_size_locked(hdr, lpMem, &old_sz)) {
        k32_spin_unlock(&hdr->Lock);
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    uint32_t err = ERROR_SUCCESS;
    void *new_mem = k32_heap_alloc_locked(hdr, dwFlags, dwBytes, &err);
    if (!new_mem) {
        k32_spin_unlock(&hdr->Lock);
        k32_set_err(err);
        return NULL;
    }
    uint64_t copy_sz = ((uint64_t)dwBytes < old_sz) ? (uint64_t)dwBytes : old_sz;
    uint8_t *dst = (uint8_t *)new_mem;
    const uint8_t *src = (const uint8_t *)lpMem;
    for (uint64_t i = 0; i < copy_sz; ++i) dst[i] = src[i];
    (void)k32_heap_free_locked(hdr, lpMem, &err);
    k32_spin_unlock(&hdr->Lock);
    k32_set_err(ERROR_SUCCESS);
    return new_mem;
}

static APEX_SEH_REGISTRY g_k32_seh_reg;

/* =========================================================================
 * Milestone 47: Ring 3 PE32+ Static TLS (IMAGE_DIRECTORY_ENTRY_TLS, dir 9)
 * ========================================================================= */
#define K32_MAX_STATIC_TLS_MODS 64U

typedef void (__attribute__((ms_abi)) *K32_TLS_CALLBACK_FN)(void *DllHandle, uint32_t Reason, void *Reserved);

typedef struct _K32_TLS_DIR64 {
    uint64_t StartAddressOfRawData;
    uint64_t EndAddressOfRawData;
    uint64_t AddressOfIndex;
    uint64_t AddressOfCallBacks;
    uint32_t SizeOfZeroFill;
    uint32_t Characteristics;
} K32_TLS_DIR64;

typedef struct _K32_TLS_MOD_RECORD {
    uint32_t InUse;
    uint32_t TlsIndex;
    uint64_t ImageBase;
    uint64_t CallbacksVa;
    void    *TlsBlock;
} K32_TLS_MOD_RECORD;

static void              *g_k32_tls_ptrs[K32_MAX_STATIC_TLS_MODS];
static K32_TLS_MOD_RECORD g_k32_tls_mods[K32_MAX_STATIC_TLS_MODS];

static void k32_set_teb_tls_ptr(void *tls_array) {
    uint64_t val = (uint64_t)(uintptr_t)tls_array;
    __asm__ __volatile__ ("movq %0, %%gs:0x58" : : "r"(val) : "memory");
}

static void k32_invoke_tls_callbacks(uint64_t image_base, uint64_t callbacks_va, uint32_t reason) {
    if (callbacks_va == 0ULL) return;
    const uint64_t *cbs = (const uint64_t *)(uintptr_t)callbacks_va;
    for (uint32_t i = 0U; i < 64U; ++i) {
        uint64_t cb = cbs[i];
        if (cb == 0ULL) break;
        K32_TLS_CALLBACK_FN fn = (K32_TLS_CALLBACK_FN)(uintptr_t)cb;
        fn((void *)(uintptr_t)image_base, reason, NULL);
    }
}

static void k32_tls_attach_module(uint64_t image_base) {
    if (image_base == 0ULL) return;
    for (uint32_t i = 0U; i < K32_MAX_STATIC_TLS_MODS; ++i) {
        if (g_k32_tls_mods[i].InUse && g_k32_tls_mods[i].ImageBase == image_base) return;
    }
    const uint8_t *base = (const uint8_t *)(uintptr_t)image_base;
    uint16_t mz = (uint16_t)((uint16_t)base[0] | ((uint16_t)base[1] << 8));
    if (mz != 0x5A4DU) return;
    int32_t lfanew = *(const int32_t *)(const void *)(base + 0x3C);
    if (lfanew < 0x40 || lfanew > 0x4000) return;
    const uint8_t *nt = base + (uint32_t)lfanew;
    if (nt[0] != 'P' || nt[1] != 'E' || nt[2] != 0 || nt[3] != 0) return;
    const uint8_t *opt = nt + 24U;
    uint16_t opt_magic = *(const uint16_t *)(const void *)opt;
    if (opt_magic != 0x020BU) return;
    uint32_t num_dirs = *(const uint32_t *)(const void *)(opt + 108U);
    if (num_dirs <= 9U) return;
    const uint8_t *dd9 = opt + 112U + (9U * 8U);
    uint32_t tls_rva = *(const uint32_t *)(const void *)dd9;
    uint32_t tls_sz  = *(const uint32_t *)(const void *)(dd9 + 4U);
    if (tls_rva == 0U || tls_sz < sizeof(K32_TLS_DIR64)) return;

    const K32_TLS_DIR64 *dir = (const K32_TLS_DIR64 *)(const void *)(base + tls_rva);
    uint64_t raw_sz = 0ULL;
    if (dir->EndAddressOfRawData > dir->StartAddressOfRawData && dir->StartAddressOfRawData != 0ULL) {
        raw_sz = dir->EndAddressOfRawData - dir->StartAddressOfRawData;
    }
    uint64_t total_sz = raw_sz + (uint64_t)dir->SizeOfZeroFill;
    if (total_sz < 16ULL) total_sz = 16ULL;
    if (total_sz > (1024ULL * 1024ULL)) return;

    uint32_t slot = K32_MAX_STATIC_TLS_MODS;
    for (uint32_t i = 0U; i < K32_MAX_STATIC_TLS_MODS; ++i) {
        if (!g_k32_tls_mods[i].InUse) { slot = i; break; }
    }
    if (slot == K32_MAX_STATIC_TLS_MODS) return;

    void *blk = HeapAlloc(GetProcessHeap(), 0x00000008U, (size_t)total_sz);
    if (!blk) return;
    if (raw_sz > 0ULL && dir->StartAddressOfRawData != 0ULL) {
        const uint8_t *src = (const uint8_t *)(uintptr_t)dir->StartAddressOfRawData;
        uint8_t *dst = (uint8_t *)blk;
        for (uint64_t k = 0ULL; k < raw_sz; ++k) dst[k] = src[k];
    }

    uint32_t tls_idx = slot;
    g_k32_tls_ptrs[tls_idx] = blk;
    if (dir->AddressOfIndex != 0ULL) {
        *(uint32_t *)(uintptr_t)dir->AddressOfIndex = tls_idx;
    }
    k32_set_teb_tls_ptr(g_k32_tls_ptrs);

    g_k32_tls_mods[slot].InUse       = 1U;
    g_k32_tls_mods[slot].TlsIndex    = tls_idx;
    g_k32_tls_mods[slot].ImageBase   = image_base;
    g_k32_tls_mods[slot].CallbacksVa = dir->AddressOfCallBacks;
    g_k32_tls_mods[slot].TlsBlock    = blk;

    k32_invoke_tls_callbacks(image_base, dir->AddressOfCallBacks, 1U);
}

static void k32_tls_detach_module(uint64_t image_base) {
    if (image_base == 0ULL) return;
    for (uint32_t i = 0U; i < K32_MAX_STATIC_TLS_MODS; ++i) {
        if (g_k32_tls_mods[i].InUse && g_k32_tls_mods[i].ImageBase == image_base) {
            uint64_t cbs = g_k32_tls_mods[i].CallbacksVa;
            void    *blk = g_k32_tls_mods[i].TlsBlock;
            uint32_t idx = g_k32_tls_mods[i].TlsIndex;
            k32_invoke_tls_callbacks(image_base, cbs, 0U);
            g_k32_tls_mods[i].InUse       = 0U;
            g_k32_tls_mods[i].ImageBase   = 0ULL;
            g_k32_tls_mods[i].CallbacksVa = 0ULL;
            g_k32_tls_mods[i].TlsBlock    = NULL;
            if (idx < K32_MAX_STATIC_TLS_MODS) g_k32_tls_ptrs[idx] = NULL;
            if (blk) HeapFree(GetProcessHeap(), 0U, blk);
            return;
        }
    }
}

/* =========================================================================
 * Milestone 12: Runtime Dynamic Loader APIs (LoadLibraryA / GetProcAddress / FreeLibrary / GetModuleHandleA)
 * ========================================================================= */
__attribute__((ms_abi))
void *LoadLibraryA(const char *lpLibFileName) {
    if (!lpLibFileName || lpLibFileName[0] == '\0') {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    K32_LDR_LOAD_INFO info;
    int32_t st = STATUS_PENDING;
    for (uint32_t spin = 0; spin < 200000U; ++spin) {
        info.ImageBase = 0ULL; info.EntryPoint = 0ULL; info.SizeOfImage = 0U; info.NeedsDllMain = 0U;
        st = (int32_t)apex_syscall4(SYSCALL64_LDR_LOAD_DLL,
                                    (uint64_t)(uintptr_t)lpLibFileName,
                                    (uint64_t)(uintptr_t)&info, 0, 0);
        if (st != STATUS_PENDING) break;
        /* Spend backoff in Ring 3 so PIT timer preemption can schedule the owning loader thread */
        for (volatile uint32_t w = 0; w < 8192U; ++w) {
            __asm__ __volatile__ ("pause" ::: "memory");
        }
    }
    if (st < 0 || info.ImageBase == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }

    (void)ApexSehRegisterPeModule(&g_k32_seh_reg, info.ImageBase);
    k32_tls_attach_module(info.ImageBase);

    if (info.NeedsDllMain && info.EntryPoint != 0ULL) {
        /* Execute DllMain(DLL_PROCESS_ATTACH) in Ring 3 completely outside kernel locks */
        K32_DLLMAIN_FN entry = (K32_DLLMAIN_FN)(uintptr_t)info.EntryPoint;
        int32_t ok = entry((void *)(uintptr_t)info.ImageBase, 1U, NULL);
        if (ok == 0) {
            k32_tls_detach_module(info.ImageBase);
            ApexSehRemoveFunctionTableByBase(&g_k32_seh_reg, info.ImageBase);
        }
        int32_t fin_st = (int32_t)apex_syscall4(SYSCALL64_LDR_FINISH_LOAD,
                                                info.ImageBase,
                                                (ok != 0) ? 1ULL : 0ULL, 0, 0);
        if (ok == 0 || fin_st < 0) {
            if (ok != 0) {
                k32_tls_detach_module(info.ImageBase);
                ApexSehRemoveFunctionTableByBase(&g_k32_seh_reg, info.ImageBase);
            }
            k32_set_err((ok == 0) ? ERROR_DLL_INIT_FAILED : ntstatus_to_win32_err(fin_st));
            return NULL;
        }
    }

    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)info.ImageBase;
}

__attribute__((ms_abi))
void *GetProcAddress(void *hModule, const char *lpProcName) {
    if (!hModule || !lpProcName) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    uint64_t va = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_LDR_GET_PROC,
                                        (uint64_t)(uintptr_t)hModule,
                                        (uint64_t)(uintptr_t)lpProcName,
                                        (uint64_t)(uintptr_t)&va, 0);
    if (st < 0 || va == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)va;
}

__attribute__((ms_abi))
int32_t FreeLibrary(void *hLibModule) {
    if (!hLibModule) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return 0;
    }
    uint64_t detach_ep = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_LDR_UNLOAD_DLL,
                                        (uint64_t)(uintptr_t)hLibModule,
                                        (uint64_t)(uintptr_t)&detach_ep, 0ULL, 0);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    if (detach_ep != 0ULL) {
        if (detach_ep != 1ULL) {
            /* Execute DllMain(DLL_PROCESS_DETACH) in Ring 3 outside kernel locks */
            K32_DLLMAIN_FN entry = (K32_DLLMAIN_FN)(uintptr_t)detach_ep;
            entry(hLibModule, 0U, NULL);
        }
        k32_tls_detach_module((uint64_t)(uintptr_t)hLibModule);
        ApexSehRemoveFunctionTableByBase(&g_k32_seh_reg, (uint64_t)(uintptr_t)hLibModule);
        int32_t fin_st = (int32_t)apex_syscall4(SYSCALL64_LDR_UNLOAD_DLL,
                                                (uint64_t)(uintptr_t)hLibModule,
                                                0ULL, 1ULL, 0);
        if (fin_st < 0) {
            k32_set_err(ntstatus_to_win32_err(fin_st));
            return 0;
        }
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
void *GetModuleHandleA(const char *lpModuleName) {
    if (!lpModuleName) {
        uint64_t img_base = *(uint64_t *)(k32_get_peb() + 0x10U);
        k32_set_err(ERROR_SUCCESS);
        return (void *)(uintptr_t)img_base;
    }
    if (lpModuleName[0] == '\0') {
        k32_set_err(ERROR_MOD_NOT_FOUND);
        return NULL;
    }
    K32_LDR_LOAD_INFO info;
    info.ImageBase = 0ULL; info.EntryPoint = 0ULL; info.SizeOfImage = 0U; info.NeedsDllMain = 0U;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_LDR_LOAD_DLL,
                                        (uint64_t)(uintptr_t)lpModuleName,
                                        (uint64_t)(uintptr_t)&info, 1ULL, 0ULL);
    if (st < 0 || info.ImageBase == 0ULL) {
        k32_set_err(ERROR_MOD_NOT_FOUND);
        return NULL;
    }
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)info.ImageBase;
}

/* =========================================================================
 * Milestone 13: File Input, Command Line, and MinGW CRT Startup Support APIs
 * ========================================================================= */
__attribute__((ms_abi))
void *CreateFileA(const char *lpFileName, uint32_t dwDesiredAccess, uint32_t dwShareMode,
                  void *lpSecurityAttributes, uint32_t dwCreationDisposition,
                  uint32_t dwFlagsAndAttributes, void *hTemplateFile) {
    (void)dwShareMode; (void)lpSecurityAttributes; (void)dwFlagsAndAttributes; (void)hTemplateFile;
    if (!lpFileName) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return (void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL;
    }
    uint64_t handle = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_OPEN_FILE,
                                        (uint64_t)(uintptr_t)lpFileName,
                                        (uint64_t)dwDesiredAccess,
                                        (uint64_t)dwCreationDisposition,
                                        (uint64_t)(uintptr_t)&handle);
    if (st < 0 || handle == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return (void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL;
    }
    k32_set_err((st == STATUS_OBJECT_NAME_EXISTS) ? ERROR_ALREADY_EXISTS : ERROR_SUCCESS);
    return (void *)(uintptr_t)handle;
}

static void k32_complete_overlapped(uint64_t h, void *lpOverlapped, uint32_t bytes) {
    if (!lpOverlapped) return;
    K32_OVERLAPPED *ov = (K32_OVERLAPPED *)lpOverlapped;
    ov->Internal = 0ULL;
    ov->InternalHigh = (uint64_t)bytes;
    uint64_t hev = (uint64_t)(uintptr_t)ov->hEvent;
    (void)apex_syscall4(SYSCALL64_M66_IOCP_POST_FILE,
                        h, (uint64_t)(uintptr_t)ov, (uint64_t)bytes, hev);
}

__attribute__((ms_abi))
int32_t ReadFile(void *hFile, void *lpBuffer, uint32_t nNumberOfBytesToRead,
                 uint32_t *lpNumberOfBytesRead, void *lpOverlapped) {
    if ((!lpNumberOfBytesRead && !lpOverlapped) || (nNumberOfBytesToRead > 0U && !lpBuffer)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint64_t h = (uint64_t)(uintptr_t)hFile;
    if ((h & K32_WS2_SOCK_MASK) == K32_WS2_SOCK_TAG) {
        uint32_t raw_id = (uint32_t)(h & 0x00FFFFFFULL);
        if (raw_id == 0U) {
            if (lpNumberOfBytesRead) *lpNumberOfBytesRead = 0U;
            k32_set_err(ERROR_INVALID_HANDLE);
            return 0;
        }
        uint32_t got = 0U;
        K32_NET_IO_ARGS args;
        args.SockId = raw_id - 1U;
        args.FlagsOrTimeoutMs = 3000U;
        args.UserBuf = (uint64_t)(uintptr_t)lpBuffer;
        args.LenOrCap = nNumberOfBytesToRead;
        args.DstIp = 0U;
        args.DstPort = 0U;
        args.Reserved = 0U;
        args.OutLenPtr = (uint64_t)(uintptr_t)&got;
        args.OutPeerPtr = 0ULL;
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_NET_RECV, (uint64_t)(uintptr_t)&args, 0ULL, 0ULL, 0ULL);
        if (st < 0) {
            if (lpNumberOfBytesRead) *lpNumberOfBytesRead = 0U;
            k32_set_err(ntstatus_to_win32_err(st));
            return 0;
        }
        if (lpNumberOfBytesRead) *lpNumberOfBytesRead = got;
        k32_complete_overlapped(h, lpOverlapped, got);
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
    for (;;) {
        uint32_t got = 0U;
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_READ_FILE,
                                            h,
                                            (uint64_t)(uintptr_t)lpBuffer,
                                            (uint64_t)nNumberOfBytesToRead,
                                            (uint64_t)(uintptr_t)&got);
        if (st == STATUS_PENDING) {
            k32_pending_backoff();
            continue;
        }
        if (st < 0) {
            if (lpNumberOfBytesRead) *lpNumberOfBytesRead = 0U;
            k32_set_err(ntstatus_to_win32_err(st));
            return 0;
        }
        if (lpNumberOfBytesRead) *lpNumberOfBytesRead = got;
        k32_complete_overlapped(h, lpOverlapped, got);
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
}

__attribute__((ms_abi))
int32_t WriteFile(void *hFile, const void *lpBuffer, uint32_t nNumberOfBytesToWrite,
                  uint32_t *lpNumberOfBytesWritten, void *lpOverlapped) {
    uint64_t h = (uint64_t)(uintptr_t)hFile;
    if (h == 0xFFFFFFF5ULL || h == 0xFFFFFFF4ULL || h == 1ULL || h == 2ULL) {
        return WriteConsoleA(h, (const char *)lpBuffer, nNumberOfBytesToWrite, lpNumberOfBytesWritten, NULL);
    }
    if (nNumberOfBytesToWrite > 0U && !lpBuffer) {
        if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = 0U;
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if ((h & K32_WS2_SOCK_MASK) == K32_WS2_SOCK_TAG) {
        uint32_t raw_id = (uint32_t)(h & 0x00FFFFFFULL);
        if (raw_id == 0U) {
            if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = 0U;
            k32_set_err(ERROR_INVALID_HANDLE);
            return 0;
        }
        uint32_t sent = 0U;
        K32_NET_IO_ARGS args;
        args.SockId = raw_id - 1U;
        args.FlagsOrTimeoutMs = 0U;
        args.UserBuf = (uint64_t)(uintptr_t)lpBuffer;
        args.LenOrCap = nNumberOfBytesToWrite;
        args.DstIp = 0U;
        args.DstPort = 0U;
        args.Reserved = 0U;
        args.OutLenPtr = (uint64_t)(uintptr_t)&sent;
        args.OutPeerPtr = 0ULL;
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_NET_SEND, (uint64_t)(uintptr_t)&args, 0ULL, 0ULL, 0ULL);
        if (st < 0) {
            if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = 0U;
            k32_set_err(ntstatus_to_win32_err(st));
            return 0;
        }
        if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = sent;
        k32_complete_overlapped(h, lpOverlapped, sent);
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
    if (h >= 0x500ULL && h < 0x508ULL) {
        uint32_t total = 0U;
        const uint8_t *bp = (const uint8_t *)lpBuffer;
        do {
            uint32_t rem = nNumberOfBytesToWrite - total;
            uint32_t got_w = 0U;
            int32_t st = (int32_t)apex_syscall4(SYSCALL64_WRITE_FILE,
                                                h,
                                                (uint64_t)(uintptr_t)(bp + total),
                                                (uint64_t)rem,
                                                (uint64_t)(uintptr_t)&got_w);
            if (st == STATUS_PENDING) {
                k32_pending_backoff();
                continue;
            }
            if (st < 0) {
                if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = total;
                k32_set_err(ntstatus_to_win32_err(st));
                return 0;
            }
            total += got_w;
        } while (total < nNumberOfBytesToWrite);
        if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = total;
        k32_complete_overlapped(h, lpOverlapped, total);
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
    uint32_t written = 0U;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_WRITE_FILE,
                                        h,
                                        (uint64_t)(uintptr_t)lpBuffer,
                                        (uint64_t)nNumberOfBytesToWrite,
                                        (uint64_t)(uintptr_t)&written);
    if (st < 0) {
        if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = 0U;
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = written;
    k32_complete_overlapped(h, lpOverlapped, written);
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t CloseHandle(void *hObject) {
    uint64_t h = (uint64_t)(uintptr_t)hObject;
    if (h >= K32_M66_IOCP_HANDLE_BASE && h < K32_M66_IOCP_HANDLE_BASE + K32_M66_MAX_IOCPS) {
        int32_t ist = (int32_t)apex_syscall4(SYSCALL64_M66_IOCP_CLOSE, h, 0, 0, 0);
        if (ist < 0) {
            k32_set_err(ntstatus_to_win32_err(ist));
            return 0;
        }
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
    if ((h & K32_WS2_SOCK_MASK) == K32_WS2_SOCK_TAG) {
        /* WinSock sockets must be closed via closesocket(), not CloseHandle(). */
        k32_set_err(ERROR_INVALID_HANDLE);
        return 0;
    }
    if (h >= K32_MM65_SEC_HANDLE_BASE && h < K32_MM65_SEC_HANDLE_BASE + K32_MM65_MAX_SECTIONS) {
        int32_t sst = (int32_t)apex_syscall4(SYSCALL64_MM_CLOSE_SECTION, h, 0, 0, 0);
        if (sst < 0) {
            k32_set_err(ntstatus_to_win32_err(sst));
            return 0;
        }
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_CLOSE_HANDLE,
                                        h, 0, 0, 0);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
uint32_t GetFileType(void *hFile) {
    uint64_t h = (uint64_t)(uintptr_t)hFile;
    if (h == 0xFFFFFFF6ULL || h == 0xFFFFFFF5ULL || h == 0xFFFFFFF4ULL) {
        uint64_t flags = 0ULL;
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_QUERY_PROC_INFO,
                                            APEX64_PROC_INFO_STD_FLAGS,
                                            0ULL,
                                            (uint64_t)(uintptr_t)&flags,
                                            0ULL);
        if (st >= 0) {
            if (h == 0xFFFFFFF6ULL && (flags & 0x1ULL)) return 3U; /* FILE_TYPE_PIPE */
            if (h == 0xFFFFFFF5ULL && (flags & 0x2ULL)) return 3U; /* FILE_TYPE_PIPE */
            if (h == 0xFFFFFFF4ULL && (flags & 0x4ULL)) return 3U; /* FILE_TYPE_PIPE */
        }
        return 2U; /* FILE_TYPE_CHAR */
    }
    if (h >= 0x100ULL && h < 0x110ULL) return 1U; /* FILE_TYPE_DISK */
    if ((h >= 0x400ULL && h < 0x408ULL) || (h >= 0x500ULL && h < 0x508ULL)) return 3U; /* FILE_TYPE_PIPE */
    return 0U;
}

__attribute__((ms_abi))
char *GetCommandLineA(void) {
    char *cmd = (char *)(k32_get_peb() + 0xA00U);
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_GET_COMMAND_LINE,
                                        (uint64_t)(uintptr_t)cmd, 256ULL, 0, 0);
    if (st < 0) cmd[0] = '\0';
    return cmd;
}

__attribute__((ms_abi))
void InitializeCriticalSection(void *lpCriticalSection) {
    if (lpCriticalSection) {
        uint8_t *p = (uint8_t *)lpCriticalSection;
        for (uint32_t i = 0; i < 40U; ++i) p[i] = 0U;
    }
}

__attribute__((ms_abi))
int32_t InitializeCriticalSectionAndSpinCount(void *lpCriticalSection, uint32_t dwSpinCount) {
    if (!lpCriticalSection) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    InitializeCriticalSection(lpCriticalSection);
    K32_CRIT_SEC *cs = (K32_CRIT_SEC *)lpCriticalSection;
    cs->Reserved[0] = dwSpinCount & 0x00FFFFFFU;
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
void EnterCriticalSection(void *lpCriticalSection) {
    K32_CRIT_SEC *cs = (K32_CRIT_SEC *)lpCriticalSection;
    if (!cs) return;
    uint32_t tid = k32_current_tid();
    if (cs->Lock != 0U && cs->OwnerTid == tid) {
        cs->RecursionCount++;
        return;
    }
    /* Fast path: pure Ring 3 uncontended atomic CAS (zero syscalls). */
    if (__sync_bool_compare_and_swap(&cs->Lock, 0U, 1U)) {
        cs->OwnerTid = tid;
        cs->RecursionCount = 1U;
        return;
    }
    /* Contended path: spin up to SpinCount with pause, then yield to scheduler. */
    uint32_t spin_limit = (cs->Reserved[0] != 0U) ? cs->Reserved[0] : 256U;
    for (;;) {
        for (uint32_t i = 0; i < spin_limit; ++i) {
            if (cs->Lock == 0U && __sync_bool_compare_and_swap(&cs->Lock, 0U, 1U)) {
                cs->OwnerTid = tid;
                cs->RecursionCount = 1U;
                return;
            }
            __asm__ __volatile__ ("pause" ::: "memory");
        }
        __sync_fetch_and_add(&cs->Reserved[1], 1U);
        (void)apex_syscall4(SYSCALL64_SLEEP, 0ULL, 0ULL, 0ULL, 0ULL);
    }
}

__attribute__((ms_abi))
void LeaveCriticalSection(void *lpCriticalSection) {
    K32_CRIT_SEC *cs = (K32_CRIT_SEC *)lpCriticalSection;
    if (!cs) return;
    uint32_t tid = k32_current_tid();
    if (cs->OwnerTid != tid) return;
    if (cs->RecursionCount > 1U) {
        cs->RecursionCount--;
        return;
    }
    cs->RecursionCount = 0U;
    cs->OwnerTid = 0U;
    __sync_lock_release(&cs->Lock);
}

__attribute__((ms_abi))
void DeleteCriticalSection(void *lpCriticalSection) {
    if (lpCriticalSection) {
        uint8_t *p = (uint8_t *)lpCriticalSection;
        for (uint32_t i = 0; i < 40U; ++i) p[i] = 0U;
    }
}

__attribute__((ms_abi))
void GetStartupInfoA(void *lpStartupInfo) {
    if (!lpStartupInfo) return;
    uint8_t *p = (uint8_t *)lpStartupInfo;
    for (uint32_t i = 0; i < 104U; ++i) p[i] = 0U;
    *(uint32_t *)p = 104U;
}

__attribute__((ms_abi))
void *GetCurrentProcess(void) { return (void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL; }

__attribute__((ms_abi))
uint32_t GetCurrentProcessId(void) {
    uint64_t pid = 0ULL;
    __asm__ __volatile__ ("movq %%gs:0x40, %0" : "=r"(pid));
    return (pid != 0ULL) ? (uint32_t)pid : 1U;
}

__attribute__((ms_abi))
uint32_t GetCurrentThreadId(void) { return k32_current_tid(); }

__attribute__((ms_abi))
void ExitThread(uint32_t dwExitCode) {
    apex_syscall4(SYSCALL64_EXIT_THREAD, (uint64_t)dwExitCode, 0, 0, 0);
    for (;;) {}
}

__attribute__((ms_abi))
static void k32_thread_trampoline(void *raw_ctx) {
    K32_THREAD_START *ctx = (K32_THREAD_START *)raw_ctx;
    K32_THREAD_FN fn = ctx->Fn;
    void *param = ctx->Param;
    HeapFree(GetProcessHeap(), 0U, ctx);
    uint32_t rc = fn ? fn(param) : 0U;
    ExitThread(rc);
}

__attribute__((ms_abi))
void *CreateThread(void *lpThreadAttributes, size_t dwStackSize,
                   void *lpStartAddress, void *lpParameter,
                   uint32_t dwCreationFlags, uint32_t *lpThreadId) {
    (void)lpThreadAttributes;
    (void)dwCreationFlags;
    if (!lpStartAddress) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    void *heap = GetProcessHeap();
    if (!heap) return NULL;
    K32_THREAD_START *ctx = (K32_THREAD_START *)HeapAlloc(heap, 0U, sizeof(K32_THREAD_START));
    if (!ctx) return NULL;
    ctx->Fn    = (K32_THREAD_FN)lpStartAddress;
    ctx->Param = lpParameter;
    uint64_t tid = 0ULL;
    int64_t h = apex_syscall4(SYSCALL64_CREATE_THREAD,
                              (uint64_t)(uintptr_t)k32_thread_trampoline,
                              (uint64_t)(uintptr_t)ctx,
                              (uint64_t)dwStackSize,
                              (uint64_t)(uintptr_t)&tid);
    if (h < 0) {
        HeapFree(heap, 0U, ctx);
        k32_set_err(ntstatus_to_win32_err((int32_t)h));
        return NULL;
    }
    if (lpThreadId) *lpThreadId = (uint32_t)tid;
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)(uint64_t)h;
}

__attribute__((ms_abi))
uint32_t WaitForMultipleObjects(uint32_t nCount, void *const *lpHandles,
                                int32_t bWaitAll, uint32_t dwMilliseconds) {
    if (!lpHandles || nCount == 0U || nCount > APEX64_MAX_WAIT_HANDLES) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return WAIT_FAILED;
    }
    uint64_t handles[APEX64_MAX_WAIT_HANDLES];
    for (uint32_t i = 0U; i < nCount; ++i) {
        handles[i] = (uint64_t)(uintptr_t)lpHandles[i];
    }
    for (;;) {
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_WAIT_OBJECTS,
                                            (uint64_t)(uintptr_t)handles,
                                            (uint64_t)nCount,
                                            (bWaitAll != 0) ? 1ULL : 0ULL,
                                            (uint64_t)dwMilliseconds);
        if (st == STATUS_PENDING) {
            if (dwMilliseconds == 0U) {
                k32_set_err(ERROR_SUCCESS);
                return WAIT_TIMEOUT;
            }
            k32_pending_backoff();
            continue;
        }
        if (st < 0) {
            k32_set_err(ntstatus_to_win32_err(st));
            return WAIT_FAILED;
        }
        if (st == STATUS_TIMEOUT) {
            k32_set_err(ERROR_SUCCESS);
            return WAIT_TIMEOUT;
        }
        k32_set_err(ERROR_SUCCESS);
        return (uint32_t)st;
    }
}

__attribute__((ms_abi))
uint32_t WaitForSingleObject(void *hHandle, uint32_t dwMilliseconds) {
    void *arr[1];
    arr[0] = hHandle;
    return WaitForMultipleObjects(1U, arr, 0, dwMilliseconds);
}

__attribute__((ms_abi))
int32_t SwitchToThread(void) {
    (void)apex_syscall4(SYSCALL64_SLEEP, 0ULL, 0ULL, 0ULL, 0ULL);
    return 1;
}

__attribute__((ms_abi))
int32_t TerminateProcess(void *hProcess, uint32_t uExitCode) {
    (void)hProcess;
    ExitProcess(uExitCode);
    return 1;
}

__attribute__((ms_abi))
uint32_t GetTickCount(void) { return (uint32_t)GetTickCount64(); }

__attribute__((ms_abi))
void GetSystemTimeAsFileTime(uint64_t *lpFileTime) {
    if (lpFileTime) *lpFileTime = GetTickCount64() * 10000ULL;
}

__attribute__((ms_abi))
int32_t QueryPerformanceCounter(uint64_t *lpPerfCount) {
    if (lpPerfCount) *lpPerfCount = GetTickCount64();
    return 1;
}

__attribute__((ms_abi))
void Sleep(uint32_t dwMilliseconds) {
    (void)apex_syscall4(SYSCALL64_SLEEP, (uint64_t)dwMilliseconds, 0ULL, 0ULL, 0ULL);
}

__attribute__((ms_abi))
void *TlsGetValue(uint32_t dwTlsIndex) {
    if (dwTlsIndex >= 64U) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    uint64_t val = 0ULL;
    uint64_t off = 0x1480ULL + ((uint64_t)dwTlsIndex * 8ULL);
    __asm__ __volatile__ ("movq %%gs:(%1), %0" : "=r"(val) : "r"(off));
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)val;
}

__attribute__((ms_abi))
void *SetUnhandledExceptionFilter(void *lpTopLevelExceptionFilter) {
    (void)lpTopLevelExceptionFilter;
    return NULL;
}

__attribute__((ms_abi))
int32_t UnhandledExceptionFilter(void *ExceptionInfo) {
    (void)ExceptionInfo;
    return 0;
}

typedef struct _K32_MBI {
    uint64_t BaseAddress;
    uint64_t AllocationBase;
    uint32_t AllocationProtect;
    uint32_t PartitionId;
    uint64_t RegionSize;
    uint32_t State;
    uint32_t Protect;
    uint32_t Type;
    uint32_t Pad;
} K32_MBI;

__attribute__((ms_abi))
size_t VirtualQuery(const void *lpAddress, void *lpBuffer, size_t dwLength) {
    if (!lpBuffer || dwLength < sizeof(K32_MBI)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    K32_MBI vad_mbi;
    int32_t vst = (int32_t)apex_syscall4(SYSCALL64_MM_QUERY_VAD,
                                         (uint64_t)(uintptr_t)lpAddress,
                                         (uint64_t)(uintptr_t)&vad_mbi, 0ULL, 0ULL);
    if (vst >= 0 && vad_mbi.State != MEM_FREE) {
        *(K32_MBI *)lpBuffer = vad_mbi;
        k32_set_err(ERROR_SUCCESS);
        return sizeof(K32_MBI);
    }
    uint64_t pte = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_QUERY_VM_PROT,
                                        (uint64_t)(uintptr_t)lpAddress,
                                        (uint64_t)(uintptr_t)&pte, 0, 0);
    if (st < 0) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    K32_MBI *mbi = (K32_MBI *)lpBuffer;
    uint64_t base = ((uint64_t)(uintptr_t)lpAddress) & ~4095ULL;
    uint32_t prot = pte_to_win32_prot(pte);
    uint64_t reg_size = 4096ULL;
    const uint64_t max_scan = 16ULL * 1024ULL * 1024ULL;
    while (reg_size < max_scan) {
        uint64_t next_pte = 0ULL;
        int32_t nst = (int32_t)apex_syscall4(SYSCALL64_QUERY_VM_PROT,
                                             base + reg_size,
                                             (uint64_t)(uintptr_t)&next_pte, 0, 0);
        if (nst < 0 || pte_to_win32_prot(next_pte) != prot) {
            break;
        }
        reg_size += 4096ULL;
    }
    mbi->BaseAddress       = base;
    mbi->AllocationBase    = base;
    mbi->AllocationProtect = prot;
    mbi->PartitionId       = 0U;
    mbi->RegionSize        = reg_size;
    mbi->State             = MEM_COMMIT;
    mbi->Protect           = prot;
    mbi->Type              = 0x20000U; /* MEM_PRIVATE */
    mbi->Pad               = 0U;
    return sizeof(K32_MBI);
}

static void k32_ensure_main_exe_pdata(void) {
    if (!g_k32_seh_reg.MainExeRegistered) {
        g_k32_seh_reg.MainExeRegistered = 1U;
        uint8_t *peb = k32_get_peb();
        if (peb != NULL) {
            uint64_t img_base = *(const uint64_t *)(peb + 0x10U);
            if (img_base != 0ULL) {
                (void)ApexSehRegisterPeModule(&g_k32_seh_reg, img_base);
            }
        }
    }
}

__attribute__((ms_abi))
int32_t RtlAddFunctionTable(void *FunctionTable, uint32_t EntryCount, uint64_t BaseAddress) {
    return ApexSehAddFunctionTable(&g_k32_seh_reg, FunctionTable, EntryCount, BaseAddress);
}

__attribute__((ms_abi))
void RtlCaptureContext(void *ContextRecord) {
    if (!ContextRecord) return;
    uint8_t *ctx = (uint8_t *)ContextRecord;
    uint64_t *regs = (uint64_t *)(ctx + APEX_CTX64_OFF_RAX);
    uint64_t rbx_v = 0, rbp_v = 0, rsi_v = 0, rdi_v = 0;
    uint64_t r12_v = 0, r13_v = 0, r14_v = 0, r15_v = 0, rsp_v = 0;
    __asm__ __volatile__ (
        "movq %%rbx, %0\n\t"
        "movq %%rbp, %1\n\t"
        "movq %%rsi, %2\n\t"
        "movq %%rdi, %3\n\t"
        "movq %%r12, %4\n\t"
        "movq %%r13, %5\n\t"
        "movq %%r14, %6\n\t"
        "movq %%r15, %7\n\t"
        "movq %%rsp, %8\n\t"
        : "=m"(rbx_v), "=m"(rbp_v), "=m"(rsi_v), "=m"(rdi_v),
          "=m"(r12_v), "=m"(r13_v), "=m"(r14_v), "=m"(r15_v), "=m"(rsp_v)
        : : "memory"
    );
    *(uint32_t *)(ctx + APEX_CTX64_OFF_CONTEXT_FLAGS) = 0x0010000BU; /* CONTEXT_AMD64 | CONTROL | INTEGER */
    regs[3]  = rbx_v;
    regs[4]  = rsp_v;
    regs[5]  = rbp_v;
    regs[6]  = rsi_v;
    regs[7]  = rdi_v;
    regs[12] = r12_v;
    regs[13] = r13_v;
    regs[14] = r14_v;
    regs[15] = r15_v;
    *(uint64_t *)(ctx + APEX_CTX64_OFF_RIP) = (uint64_t)(uintptr_t)__builtin_return_address(0);
}

__attribute__((ms_abi))
void *RtlLookupFunctionEntry(uint64_t ControlPc, uint64_t *ImageBase, void *HistoryTable) {
    (void)HistoryTable;
    k32_ensure_main_exe_pdata();
    return (void *)ApexSehLookupFunctionEntry(&g_k32_seh_reg, ControlPc, ImageBase);
}

__attribute__((ms_abi))
void *RtlVirtualUnwind(uint32_t HandlerType, uint64_t ImageBase, uint64_t ControlPc,
                       void *FunctionEntry, void *ContextRecord, void **HandlerData,
                       uint64_t *EstablisherFrame, void *ContextPointers) {
    return ApexSehVirtualUnwind(HandlerType, ImageBase, ControlPc, FunctionEntry,
                                ContextRecord, HandlerData, EstablisherFrame, ContextPointers);
}

__attribute__((ms_abi))
int32_t IsDBCSLeadByteEx(uint32_t CodePage, uint8_t TestChar) {
    (void)CodePage; (void)TestChar;
    return 0;
}

__attribute__((ms_abi))
int32_t MultiByteToWideChar(uint32_t cp, uint32_t flags, const char *src, int32_t src_len,
                            uint16_t *dst, int32_t dst_len) {
    (void)cp; (void)flags;
    if (!src) return 0;
    int32_t len = src_len;
    if (len < 0) { len = 0; while (src[len]) len++; len++; }
    if (!dst || dst_len == 0) return len;
    int32_t n = (len < dst_len) ? len : dst_len;
    for (int32_t i = 0; i < n; ++i) dst[i] = (uint16_t)(uint8_t)src[i];
    return n;
}

__attribute__((ms_abi))
int32_t WideCharToMultiByte(uint32_t cp, uint32_t flags, const uint16_t *src, int32_t src_len,
                            char *dst, int32_t dst_len, const char *def_ch, int32_t *used_def) {
    (void)cp; (void)flags; (void)def_ch;
    if (used_def) *used_def = 0;
    if (!src) return 0;
    int32_t len = src_len;
    if (len < 0) { len = 0; while (src[len]) len++; len++; }
    if (!dst || dst_len == 0) return len;
    int32_t n = (len < dst_len) ? len : dst_len;
    for (int32_t i = 0; i < n; ++i) dst[i] = (char)(src[i] & 0x7FU);
    return n;
}

/* Additional MinGW-w64 v11 CRT / libmingw32 / libmingwex Win32 APIs */
static uint32_t g_tls_next = 1U;

static void k32_teb_tls_set(uint32_t idx, uint64_t val) {
    uint64_t off = 0x1480ULL + ((uint64_t)idx * 8ULL);
    __asm__ __volatile__ ("movq %0, %%gs:(%1)" :: "r"(val), "r"(off) : "memory");
}

__attribute__((ms_abi))
uint32_t TlsAlloc(void) {
    if (g_tls_next >= 64U) {
        k32_set_err(ERROR_NOT_ENOUGH_MEMORY);
        return 0xFFFFFFFFU;
    }
    uint32_t idx = __sync_fetch_and_add(&g_tls_next, 1U);
    if (idx >= 64U) {
        k32_set_err(ERROR_NOT_ENOUGH_MEMORY);
        return 0xFFFFFFFFU;
    }
    k32_teb_tls_set(idx, 0ULL);
    k32_set_err(ERROR_SUCCESS);
    return idx;
}

__attribute__((ms_abi))
int32_t TlsFree(uint32_t idx) {
    if (idx >= 64U) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    k32_teb_tls_set(idx, 0ULL);
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t TlsSetValue(uint32_t idx, void *val) {
    if (idx >= 64U) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    k32_teb_tls_set(idx, (uint64_t)(uintptr_t)val);
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
void *GetModuleHandleW(const uint16_t *name) {
    if (!name) return GetModuleHandleA(NULL);
    char abuf[260];
    uint32_t i = 0U;
    while (name[i] && i + 1U < sizeof(abuf)) {
        abuf[i] = (char)(name[i] & 0x7FU);
        i++;
    }
    abuf[i] = '\0';
    return GetModuleHandleA(abuf);
}

static uint32_t k32_extract_exe_path(char *out, uint32_t cap) {
    if (!out || cap == 0U) return 0U;
    const char *cmd = GetCommandLineA();
    while (cmd && (*cmd == ' ' || *cmd == '\t')) cmd++;
    char raw[260];
    uint32_t rlen = 0U;
    if (cmd && cmd[0] != '\0') {
        if (*cmd == '"') {
            cmd++;
            while (*cmd && *cmd != '"' && rlen + 1U < sizeof(raw)) raw[rlen++] = *cmd++;
        } else {
            while (*cmd && *cmd != ' ' && *cmd != '\t' && rlen + 1U < sizeof(raw)) raw[rlen++] = *cmd++;
        }
    }
    raw[rlen] = '\0';
    const char *src = (rlen > 0U) ? raw : "\\APEX\\APP.EXE";
    uint32_t idx = 0U;
    if (src[0] == '\\' || src[0] == '/') {
        if (idx + 2U < cap) { out[idx++] = 'C'; out[idx++] = ':'; }
    }
    for (uint32_t i = 0U; src[i] && idx + 1U < cap; ++i) {
        out[idx++] = (src[i] == '/') ? '\\' : src[i];
    }
    out[idx] = '\0';
    return idx;
}

__attribute__((ms_abi))
uint32_t GetModuleFileNameA(void *hmod, char *buf, uint32_t nsize) {
    (void)hmod;
    if (!buf || nsize == 0U) return 0U;
    return k32_extract_exe_path(buf, nsize);
}

__attribute__((ms_abi))
uint32_t GetModuleFileNameW(void *hmod, uint16_t *buf, uint32_t nsize) {
    (void)hmod;
    if (!buf || nsize == 0U) return 0U;
    char abuf[260];
    uint32_t n = k32_extract_exe_path(abuf, (uint32_t)sizeof(abuf));
    uint32_t i = 0U;
    while (i < n && i + 1U < nsize) { buf[i] = (uint16_t)(uint8_t)abuf[i]; i++; }
    buf[i] = 0U;
    return i;
}

static uint16_t g_cmdline_w[256];

__attribute__((ms_abi))
uint16_t *GetCommandLineW(void) {
    const char *a = GetCommandLineA();
    uint32_t i = 0;
    while (a && a[i] && i + 1U < 256U) { g_cmdline_w[i] = (uint16_t)(uint8_t)a[i]; i++; }
    g_cmdline_w[i] = 0U;
    return g_cmdline_w;
}

static char g_env_a[4] = { '\0', '\0', '\0', '\0' };
static uint16_t g_env_w[4] = { 0U, 0U, 0U, 0U };

__attribute__((ms_abi))
char *GetEnvironmentStrings(void) { return g_env_a; }

__attribute__((ms_abi))
uint16_t *GetEnvironmentStringsW(void) { return g_env_w; }

__attribute__((ms_abi))
int32_t FreeEnvironmentStringsA(char *p) { (void)p; return 1; }

__attribute__((ms_abi))
int32_t FreeEnvironmentStringsW(uint16_t *p) { (void)p; return 1; }

__attribute__((ms_abi))
uint32_t GetFileSize(void *hfile, uint32_t *high) {
    uint64_t sz = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SEEK_FILE,
                                        (uint64_t)(uintptr_t)hfile,
                                        0ULL,
                                        APEX64_FILE_OP_GET_SIZE,
                                        (uint64_t)(uintptr_t)&sz);
    if (st < 0) {
        if (high) *high = 0U;
        k32_set_err(ntstatus_to_win32_err(st));
        return 0xFFFFFFFFU;
    }
    if (high) *high = (uint32_t)(sz >> 32);
    k32_set_err(ERROR_SUCCESS);
    return (uint32_t)(sz & 0xFFFFFFFFULL);
}

__attribute__((ms_abi))
int32_t GetFileSizeEx(void *hfile, int64_t *out_size) {
    if (!out_size) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint64_t sz = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SEEK_FILE,
                                        (uint64_t)(uintptr_t)hfile,
                                        0ULL,
                                        APEX64_FILE_OP_GET_SIZE,
                                        (uint64_t)(uintptr_t)&sz);
    if (st < 0) {
        *out_size = 0;
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    *out_size = (int64_t)sz;
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
uint32_t SetFilePointer(void *hfile, int32_t dist, int32_t *dist_hi, uint32_t method) {
    if (method > 2U) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return INVALID_SET_FILE_POINTER;
    }
    int64_t d = dist_hi
        ? (int64_t)(((uint64_t)(uint32_t)(*dist_hi) << 32) | (uint64_t)(uint32_t)dist)
        : (int64_t)dist;
    uint64_t pos = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SEEK_FILE,
                                        (uint64_t)(uintptr_t)hfile,
                                        (uint64_t)d,
                                        (uint64_t)method,
                                        (uint64_t)(uintptr_t)&pos);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return INVALID_SET_FILE_POINTER;
    }
    if (dist_hi) *dist_hi = (int32_t)(uint32_t)(pos >> 32);
    k32_set_err(ERROR_SUCCESS);
    return (uint32_t)(pos & 0xFFFFFFFFULL);
}

__attribute__((ms_abi))
int32_t SetFilePointerEx(void *hfile, int64_t dist, int64_t *new_pos, uint32_t method) {
    if (method > 2U) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint64_t pos = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SEEK_FILE,
                                        (uint64_t)(uintptr_t)hfile,
                                        (uint64_t)dist,
                                        (uint64_t)method,
                                        (uint64_t)(uintptr_t)&pos);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    if (new_pos) *new_pos = (int64_t)pos;
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t GetConsoleMode(void *hcon, uint32_t *mode) {
    (void)hcon;
    if (mode) *mode = 0U;
    return 0;
}

__attribute__((ms_abi))
int32_t WriteConsoleW(void *hcon, const uint16_t *buf, uint32_t nchars,
                      uint32_t *written, void *reserved) {
    (void)reserved;
    char tmp[256];
    uint32_t done = 0U;
    while (done < nchars) {
        uint32_t chunk = nchars - done;
        if (chunk > sizeof(tmp)) chunk = (uint32_t)sizeof(tmp);
        for (uint32_t i = 0; i < chunk; ++i) tmp[i] = (char)(buf[done + i] & 0x7FU);
        uint32_t w = 0U;
        WriteConsoleA((uint64_t)(uintptr_t)hcon, tmp, chunk, &w, NULL);
        done += chunk;
    }
    if (written) *written = done;
    return 1;
}

__attribute__((ms_abi))
uint32_t GetACP(void) { return 1252U; }

typedef struct _K32_CPINFO {
    uint32_t MaxCharSize;
    uint8_t  DefaultChar[2];
    uint8_t  LeadByte[12];
} K32_CPINFO;

__attribute__((ms_abi))
int32_t GetCPInfo(uint32_t cp, K32_CPINFO *info) {
    (void)cp;
    if (!info) return 0;
    info->MaxCharSize = 1U;
    info->DefaultChar[0] = '?'; info->DefaultChar[1] = 0U;
    for (uint32_t i = 0; i < 12U; ++i) info->LeadByte[i] = 0U;
    return 1;
}

__attribute__((ms_abi))
int32_t IsValidCodePage(uint32_t cp) { (void)cp; return 1; }

__attribute__((ms_abi))
int32_t IsProcessorFeaturePresent(uint32_t feat) {
    /* SSE/SSE2/CMPXCHG8B present on amd64 */
    if (feat == 6U || feat == 10U || feat == 12U) return 1;
    return 0;
}

__attribute__((ms_abi))
void *EncodePointer(void *ptr) { return ptr; }

__attribute__((ms_abi))
void *DecodePointer(void *ptr) { return ptr; }

__attribute__((ms_abi))
void RaiseException(uint32_t code, uint32_t flags, uint32_t nargs, const uint64_t *args) {
    (void)flags; (void)nargs; (void)args;
    ExitProcess(code ? code : 1U);
}

__attribute__((ms_abi))
void OutputDebugStringA(const char *s) {
    if (!s) return;
    uint32_t n = 0;
    while (s[n]) n++;
    uint32_t w = 0;
    WriteConsoleA((uint64_t)(uintptr_t)GetStdHandle((uint32_t)-11), s, n, &w, NULL);
}

__attribute__((ms_abi))
uint32_t GetVersion(void) { return 0x0A280105U; }

__attribute__((ms_abi))
int32_t GetVersionExA(void *vinfo) { (void)vinfo; return 1; }

__attribute__((ms_abi))
int32_t SetConsoleMode(void *hConsoleHandle, uint32_t dwMode) {
    (void)hConsoleHandle; (void)dwMode;
    return 1;
}

__attribute__((ms_abi))
uint32_t GetConsoleOutputCP(void) {
    return 65001U;
}

/* =========================================================================
 * Milestone 19: Anonymous Pipes & Dual-CR3 Child Processes (Zero static globals)
 * ========================================================================= */
typedef struct _K32_SECURITY_ATTRIBUTES {
    uint32_t nLength;
    uint32_t Pad0;
    void    *lpSecurityDescriptor;
    int32_t  bInheritHandle;
    uint32_t Pad1;
} K32_SECURITY_ATTRIBUTES;

typedef struct _K32_STARTUPINFOA {
    uint32_t cb;
    uint32_t Pad0;
    char    *lpReserved;
    char    *lpDesktop;
    char    *lpTitle;
    uint32_t dwX;
    uint32_t dwY;
    uint32_t dwXSize;
    uint32_t dwYSize;
    uint32_t dwXCountChars;
    uint32_t dwYCountChars;
    uint32_t dwFillAttribute;
    uint32_t dwFlags;
    uint16_t wShowWindow;
    uint16_t cbReserved2;
    uint32_t Pad1;
    uint8_t *lpReserved2;
    void    *hStdInput;
    void    *hStdOutput;
    void    *hStdError;
} K32_STARTUPINFOA;

typedef struct _K32_PROCESS_INFORMATION {
    void    *hProcess;
    void    *hThread;
    uint32_t dwProcessId;
    uint32_t dwThreadId;
} K32_PROCESS_INFORMATION;

typedef struct _K32_CREATE_PROC_REQ {
    uint64_t AppNamePtr;
    uint64_t CmdLinePtr;
    uint32_t InheritHandles;
    uint32_t StartupFlags;
    uint64_t StdInputHandle;
    uint64_t StdOutputHandle;
    uint64_t StdErrorHandle;
    uint64_t CurrentDirPtr;
} K32_CREATE_PROC_REQ;

typedef struct _K32_CREATE_PROC_OUT {
    uint64_t ProcessHandle;
    uint64_t ThreadHandle;
    uint32_t ProcessId;
    uint32_t ThreadId;
} K32_CREATE_PROC_OUT;

_Static_assert(sizeof(K32_SECURITY_ATTRIBUTES) == 24, "Win64 SECURITY_ATTRIBUTES must be 24 bytes");
_Static_assert(offsetof(K32_SECURITY_ATTRIBUTES, bInheritHandle) == 0x10, "bInheritHandle offset mismatch");
_Static_assert(sizeof(K32_STARTUPINFOA) == 104, "Win64 STARTUPINFOA must be 104 bytes");
_Static_assert(offsetof(K32_STARTUPINFOA, dwFlags) == 0x3C, "STARTUPINFOA.dwFlags offset mismatch");
_Static_assert(offsetof(K32_STARTUPINFOA, hStdInput) == 0x50, "STARTUPINFOA.hStdInput offset mismatch");
_Static_assert(offsetof(K32_STARTUPINFOA, hStdOutput) == 0x58, "STARTUPINFOA.hStdOutput offset mismatch");
_Static_assert(offsetof(K32_STARTUPINFOA, hStdError) == 0x60, "STARTUPINFOA.hStdError offset mismatch");
_Static_assert(sizeof(K32_PROCESS_INFORMATION) == 24, "Win64 PROCESS_INFORMATION must be 24 bytes");
_Static_assert(offsetof(K32_PROCESS_INFORMATION, hProcess) == 0x00, "PROCESS_INFORMATION.hProcess offset mismatch");
_Static_assert(offsetof(K32_PROCESS_INFORMATION, hThread) == 0x08, "PROCESS_INFORMATION.hThread offset mismatch");
_Static_assert(offsetof(K32_PROCESS_INFORMATION, dwProcessId) == 0x10, "PROCESS_INFORMATION.dwProcessId offset mismatch");
_Static_assert(offsetof(K32_PROCESS_INFORMATION, dwThreadId) == 0x14, "PROCESS_INFORMATION.dwThreadId offset mismatch");

__attribute__((ms_abi))
int32_t CreatePipe(void **hReadPipe, void **hWritePipe,
                   K32_SECURITY_ATTRIBUTES *lpPipeAttributes, uint32_t nSize) {
    if (!hReadPipe || !hWritePipe) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint64_t inherit = (lpPipeAttributes && lpPipeAttributes->bInheritHandle != 0) ? 1ULL : 0ULL;
    uint64_t rd_h = 0ULL;
    uint64_t wr_h = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_CREATE_PIPE,
                                        (uint64_t)(uintptr_t)&rd_h,
                                        (uint64_t)(uintptr_t)&wr_h,
                                        inherit,
                                        (uint64_t)nSize);
    if (st < 0) {
        *hReadPipe  = NULL;
        *hWritePipe = NULL;
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    *hReadPipe  = (void *)(uintptr_t)rd_h;
    *hWritePipe = (void *)(uintptr_t)wr_h;
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t SetHandleInformation(void *hObject, uint32_t dwMask, uint32_t dwFlags) {
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SET_HANDLE_INFO,
                                        (uint64_t)(uintptr_t)hObject,
                                        (uint64_t)dwMask,
                                        (uint64_t)dwFlags,
                                        0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t CreateProcessA(const char *lpApplicationName, char *lpCommandLine,
                       void *lpProcessAttributes, void *lpThreadAttributes,
                       int32_t bInheritHandles, uint32_t dwCreationFlags,
                       void *lpEnvironment, const char *lpCurrentDirectory,
                       K32_STARTUPINFOA *lpStartupInfo,
                       K32_PROCESS_INFORMATION *lpProcessInformation) {
    (void)lpProcessAttributes; (void)lpThreadAttributes;
    (void)dwCreationFlags; (void)lpEnvironment;
    if (!lpStartupInfo || !lpProcessInformation || (!lpApplicationName && !lpCommandLine)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    K32_CREATE_PROC_REQ req;
    req.AppNamePtr      = (uint64_t)(uintptr_t)lpApplicationName;
    req.CmdLinePtr      = (uint64_t)(uintptr_t)lpCommandLine;
    req.InheritHandles  = (bInheritHandles != 0) ? 1U : 0U;
    req.StartupFlags    = lpStartupInfo->dwFlags;
    req.StdInputHandle  = (uint64_t)(uintptr_t)lpStartupInfo->hStdInput;
    req.StdOutputHandle = (uint64_t)(uintptr_t)lpStartupInfo->hStdOutput;
    req.StdErrorHandle  = (uint64_t)(uintptr_t)lpStartupInfo->hStdError;
    req.CurrentDirPtr   = (uint64_t)(uintptr_t)lpCurrentDirectory;

    K32_CREATE_PROC_OUT out;
    out.ProcessHandle = 0ULL;
    out.ThreadHandle  = 0ULL;
    out.ProcessId     = 0U;
    out.ThreadId      = 0U;

    int32_t st = (int32_t)apex_syscall4(SYSCALL64_CREATE_PROCESS,
                                        (uint64_t)(uintptr_t)&req,
                                        (uint64_t)(uintptr_t)&out,
                                        0ULL, 0ULL);
    if (st < 0) {
        lpProcessInformation->hProcess    = NULL;
        lpProcessInformation->hThread     = NULL;
        lpProcessInformation->dwProcessId = 0U;
        lpProcessInformation->dwThreadId  = 0U;
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    lpProcessInformation->hProcess    = (void *)(uintptr_t)out.ProcessHandle;
    lpProcessInformation->hThread     = (void *)(uintptr_t)out.ThreadHandle;
    lpProcessInformation->dwProcessId = out.ProcessId;
    lpProcessInformation->dwThreadId  = out.ThreadId;
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t GetExitCodeProcess(void *hProcess, uint32_t *lpExitCode) {
    if (!lpExitCode) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint32_t code = 0U;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_WAIT_PROCESS,
                                        (uint64_t)(uintptr_t)hProcess,
                                        (uint64_t)(uintptr_t)&code,
                                        1ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    *lpExitCode = code;
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

/* =========================================================================
 * Milestone 24: Kernel Synchronization Primitives (Zero static globals)
 * ========================================================================= */
__attribute__((ms_abi))
void *CreateEventA(void *lpEventAttributes, int32_t bManualReset,
                   int32_t bInitialState, const char *lpName) {
    (void)lpEventAttributes;
    if (lpName && lpName[0] != '\0') {
        k32_set_err(ERROR_NOT_SUPPORTED);
        return NULL;
    }
    uint64_t h = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SYNC_CREATE,
                                        APEX64_SYNC_TYPE_EVENT,
                                        (bManualReset != 0) ? 1ULL : 0ULL,
                                        (bInitialState != 0) ? 1ULL : 0ULL,
                                        (uint64_t)(uintptr_t)&h);
    if (st < 0 || h == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)h;
}

__attribute__((ms_abi))
int32_t SetEvent(void *hEvent) {
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SYNC_OP,
                                        (uint64_t)(uintptr_t)hEvent,
                                        APEX64_SYNC_OP_EVENT_SET,
                                        0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t ResetEvent(void *hEvent) {
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SYNC_OP,
                                        (uint64_t)(uintptr_t)hEvent,
                                        APEX64_SYNC_OP_EVENT_RESET,
                                        0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
void *CreateMutexA(void *lpMutexAttributes, int32_t bInitialOwner, const char *lpName) {
    (void)lpMutexAttributes;
    if (lpName && lpName[0] != '\0') {
        k32_set_err(ERROR_NOT_SUPPORTED);
        return NULL;
    }
    uint64_t h = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SYNC_CREATE,
                                        APEX64_SYNC_TYPE_MUTEX,
                                        (bInitialOwner != 0) ? 1ULL : 0ULL,
                                        0ULL,
                                        (uint64_t)(uintptr_t)&h);
    if (st < 0 || h == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)h;
}

__attribute__((ms_abi))
int32_t ReleaseMutex(void *hMutex) {
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SYNC_OP,
                                        (uint64_t)(uintptr_t)hMutex,
                                        APEX64_SYNC_OP_MUTEX_RELEASE,
                                        0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
void *CreateSemaphoreA(void *lpSemaphoreAttributes, int32_t lInitialCount,
                       int32_t lMaximumCount, const char *lpName) {
    (void)lpSemaphoreAttributes;
    if (lpName && lpName[0] != '\0') {
        k32_set_err(ERROR_NOT_SUPPORTED);
        return NULL;
    }
    if (lMaximumCount <= 0 || lInitialCount < 0 || lInitialCount > lMaximumCount) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    uint64_t h = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SYNC_CREATE,
                                        APEX64_SYNC_TYPE_SEMAPHORE,
                                        (uint64_t)(uint32_t)lInitialCount,
                                        (uint64_t)(uint32_t)lMaximumCount,
                                        (uint64_t)(uintptr_t)&h);
    if (st < 0 || h == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)h;
}

__attribute__((ms_abi))
int32_t ReleaseSemaphore(void *hSemaphore, int32_t lReleaseCount, int32_t *lpPreviousCount) {
    if (lReleaseCount <= 0) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SYNC_OP,
                                        (uint64_t)(uintptr_t)hSemaphore,
                                        APEX64_SYNC_OP_SEM_RELEASE,
                                        (uint64_t)(uint32_t)lReleaseCount,
                                        (uint64_t)(uintptr_t)lpPreviousCount);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

/* =========================================================================
 * Milestone 25: Filesystem Namespace, Seek/Truncate, CWD & Enumeration
 * (Zero new static writable globals — pure RX .text stateless syscalls)
 * ========================================================================= */
typedef struct _K32_FIND_INFO {
    uint32_t Attributes;
    uint32_t FileSize;
    char     Name[16];
} K32_FIND_INFO;

typedef struct _K32_WIN32_FIND_DATAA {
    uint32_t dwFileAttributes;       /* 0x00 */
    uint32_t ftCreationTime[2];      /* 0x04 */
    uint32_t ftLastAccessTime[2];    /* 0x0C */
    uint32_t ftLastWriteTime[2];     /* 0x14 */
    uint32_t nFileSizeHigh;          /* 0x1C */
    uint32_t nFileSizeLow;           /* 0x20 */
    uint32_t dwReserved0;            /* 0x24 */
    uint32_t dwReserved1;            /* 0x28 */
    char     cFileName[260];         /* 0x2C */
    char     cAlternateFileName[14]; /* 0x130 */
    uint16_t Pad0;                   /* 0x13E */
} K32_WIN32_FIND_DATAA;

_Static_assert(sizeof(K32_WIN32_FIND_DATAA) == 320, "Win64 WIN32_FIND_DATAA must be 320 bytes");
_Static_assert(offsetof(K32_WIN32_FIND_DATAA, nFileSizeLow) == 0x20, "WIN32_FIND_DATAA.nFileSizeLow offset");
_Static_assert(offsetof(K32_WIN32_FIND_DATAA, cFileName) == 0x2C, "WIN32_FIND_DATAA.cFileName offset");
_Static_assert(offsetof(K32_WIN32_FIND_DATAA, cAlternateFileName) == 0x130, "WIN32_FIND_DATAA.cAlternateFileName offset");

static void k32_fill_find_data(K32_WIN32_FIND_DATAA *dst, const K32_FIND_INFO *src) {
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0U; i < (uint32_t)sizeof(*dst); ++i) p[i] = 0U;
    dst->dwFileAttributes = src->Attributes ? src->Attributes : 0x80U; /* FILE_ATTRIBUTE_NORMAL fallback */
    dst->nFileSizeHigh    = 0U;
    dst->nFileSizeLow     = src->FileSize;
    uint32_t n = 0U;
    while (n < 12U && src->Name[n] != '\0') {
        dst->cFileName[n] = src->Name[n];
        n++;
    }
    dst->cFileName[n] = '\0';
    int is_dot = (n == 1U && dst->cFileName[0] == '.') ||
                 (n == 2U && dst->cFileName[0] == '.' && dst->cFileName[1] == '.');
    if (!is_dot) {
        for (uint32_t i = 0U; i <= n && i < 14U; ++i) {
            dst->cAlternateFileName[i] = dst->cFileName[i];
        }
    }
}

__attribute__((ms_abi))
int32_t SetEndOfFile(void *hFile) {
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SEEK_FILE,
                                        (uint64_t)(uintptr_t)hFile,
                                        0ULL,
                                        APEX64_FILE_OP_SET_EOF,
                                        0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t FlushFileBuffers(void *hFile) {
    uint64_t h = (uint64_t)(uintptr_t)hFile;
    if (h == 0xFFFFFFF5ULL || h == 0xFFFFFFF4ULL || h == 1ULL || h == 2ULL ||
        (h >= 0x500ULL && h < 0x508ULL)) {
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_SEEK_FILE,
                                        h,
                                        0ULL,
                                        APEX64_FILE_OP_FLUSH,
                                        0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
uint32_t GetFileAttributesA(const char *lpFileName) {
    if (!lpFileName) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return INVALID_FILE_ATTRIBUTES;
    }
    uint32_t attr = 0U;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FS_OP,
                                        APEX64_FS_OP_GET_ATTR,
                                        (uint64_t)(uintptr_t)lpFileName,
                                        (uint64_t)(uintptr_t)&attr,
                                        0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return INVALID_FILE_ATTRIBUTES;
    }
    k32_set_err(ERROR_SUCCESS);
    return attr ? attr : 0x80U;
}

__attribute__((ms_abi))
int32_t CreateDirectoryA(const char *lpPathName, void *lpSecurityAttributes) {
    (void)lpSecurityAttributes;
    if (!lpPathName) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FS_OP,
                                        APEX64_FS_OP_CREATE_DIR,
                                        (uint64_t)(uintptr_t)lpPathName,
                                        0ULL, 0ULL);
    if (st < 0) {
        k32_set_err((st == STATUS_OBJECT_NAME_COLLISION)
                    ? ERROR_ALREADY_EXISTS
                    : ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t RemoveDirectoryA(const char *lpPathName) {
    if (!lpPathName) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FS_OP,
                                        APEX64_FS_OP_REMOVE_DIR,
                                        (uint64_t)(uintptr_t)lpPathName,
                                        0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t DeleteFileA(const char *lpFileName) {
    if (!lpFileName) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FS_OP,
                                        APEX64_FS_OP_DELETE,
                                        (uint64_t)(uintptr_t)lpFileName,
                                        0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t MoveFileExA(const char *lpExistingFileName, const char *lpNewFileName, uint32_t dwFlags) {
    if (!lpExistingFileName || !lpNewFileName) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if ((dwFlags & ~(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) != 0U) {
        k32_set_err(ERROR_NOT_SUPPORTED);
        return 0;
    }
    uint64_t kflags = (dwFlags & MOVEFILE_REPLACE_EXISTING) ? 1ULL : 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FS_OP,
                                        APEX64_FS_OP_MOVE,
                                        (uint64_t)(uintptr_t)lpExistingFileName,
                                        (uint64_t)(uintptr_t)lpNewFileName,
                                        kflags);
    if (st < 0) {
        k32_set_err((st == STATUS_OBJECT_NAME_COLLISION)
                    ? ERROR_ALREADY_EXISTS
                    : ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t MoveFileA(const char *lpExistingFileName, const char *lpNewFileName) {
    return MoveFileExA(lpExistingFileName, lpNewFileName, 0U);
}

__attribute__((ms_abi))
void *FindFirstFileA(const char *lpFileName, K32_WIN32_FIND_DATAA *lpFindFileData) {
    if (!lpFileName || !lpFindFileData) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return (void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL;
    }
    uint64_t handle = 0ULL;
    K32_FIND_INFO info;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FIND_FIRST,
                                        (uint64_t)(uintptr_t)lpFileName,
                                        (uint64_t)(uintptr_t)&handle,
                                        (uint64_t)(uintptr_t)&info,
                                        0ULL);
    if (st < 0 || handle == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return (void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL;
    }
    k32_fill_find_data(lpFindFileData, &info);
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)handle;
}

__attribute__((ms_abi))
int32_t FindNextFileA(void *hFindFile, K32_WIN32_FIND_DATAA *lpFindFileData) {
    if (!lpFindFileData) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    K32_FIND_INFO info;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FIND_NEXT,
                                        (uint64_t)(uintptr_t)hFindFile,
                                        (uint64_t)(uintptr_t)&info,
                                        0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_fill_find_data(lpFindFileData, &info);
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t FindClose(void *hFindFile) {
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FIND_CLOSE,
                                        (uint64_t)(uintptr_t)hFindFile,
                                        0ULL, 0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
uint32_t GetCurrentDirectoryA(uint32_t nBufferLength, char *lpBuffer) {
    uint32_t out_len = 0U;
    uint64_t cap = lpBuffer ? (uint64_t)nBufferLength : 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FS_OP,
                                        APEX64_FS_OP_GET_CWD,
                                        (uint64_t)(uintptr_t)lpBuffer,
                                        cap,
                                        (uint64_t)(uintptr_t)&out_len);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0U;
    }
    k32_set_err(ERROR_SUCCESS);
    return out_len;
}

__attribute__((ms_abi))
int32_t SetCurrentDirectoryA(const char *lpPathName) {
    if (!lpPathName) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FS_OP,
                                        APEX64_FS_OP_SET_CWD,
                                        (uint64_t)(uintptr_t)lpPathName,
                                        0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
uint32_t GetFullPathNameA(const char *lpFileName, uint32_t nBufferLength,
                          char *lpBuffer, char **lpFilePart) {
    if (lpFilePart) *lpFilePart = NULL;
    if (!lpFileName) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0U;
    }
    uint32_t io_len = lpBuffer ? nBufferLength : 0U;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_FS_OP,
                                        APEX64_FS_OP_FULL_PATH,
                                        (uint64_t)(uintptr_t)lpFileName,
                                        (uint64_t)(uintptr_t)lpBuffer,
                                        (uint64_t)(uintptr_t)&io_len);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0U;
    }
    if (lpFilePart && lpBuffer && nBufferLength > 0U && io_len < nBufferLength) {
        char *last = NULL;
        for (uint32_t i = 0U; i < io_len; ++i) {
            if (lpBuffer[i] == '\\') last = &lpBuffer[i];
        }
        if (last && last[1] != '\0') {
            *lpFilePart = last + 1;
        }
    }
    k32_set_err(ERROR_SUCCESS);
    return io_len;
}

/* =========================================================================
 * Milestone 49 (M49-B): Append-only KERNEL32.DLL Qt 5.15 Closure Extensions
 * Ordinals 109..218 (v0.4.5 locked ordinals 1..108 strictly unchanged).
 * ========================================================================= */

#define K32_ERROR_NOT_SUPPORTED       50U
#define K32_ERROR_FILE_NOT_FOUND      2U
#define K32_ERROR_ACCESS_DENIED       5U
#define K32_ERROR_INVALID_HANDLE      6U
#define K32_ERROR_NOT_ENOUGH_MEMORY   8U
#define K32_ERROR_INSUFFICIENT_BUF    122U
#define K32_ERROR_NOT_FOUND           1168U
#define K32_INVALID_HANDLE            ((void *)(uintptr_t)-1)

typedef struct _K32_SYSTEMTIME {
    uint16_t wYear;
    uint16_t wMonth;
    uint16_t wDayOfWeek;
    uint16_t wDay;
    uint16_t wHour;
    uint16_t wMinute;
    uint16_t wSecond;
    uint16_t wMilliseconds;
} K32_SYSTEMTIME;

typedef struct _K32_SYSTEM_INFO {
    uint16_t wProcessorArchitecture;
    uint16_t wReserved;
    uint32_t dwPageSize;
    void    *lpMinimumApplicationAddress;
    void    *lpMaximumApplicationAddress;
    uint64_t dwActiveProcessorMask;
    uint32_t dwNumberOfProcessors;
    uint32_t dwProcessorType;
    uint32_t dwAllocationGranularity;
    uint16_t wProcessorLevel;
    uint16_t wProcessorRevision;
} K32_SYSTEM_INFO;

typedef struct _K32_WIN32_FIND_DATAW {
    uint32_t dwFileAttributes;
    uint32_t ftCreationTimeLo, ftCreationTimeHi;
    uint32_t ftLastAccessTimeLo, ftLastAccessTimeHi;
    uint32_t ftLastWriteTimeLo, ftLastWriteTimeHi;
    uint32_t nFileSizeHigh;
    uint32_t nFileSizeLow;
    uint32_t dwReserved0;
    uint32_t dwReserved1;
    uint16_t cFileName[260];
    uint16_t cAlternateFileName[14];
} K32_WIN32_FIND_DATAW;

typedef struct _K32_WIN32_FILE_ATTR_DATA {
    uint32_t dwFileAttributes;
    uint32_t ftCreationTimeLo, ftCreationTimeHi;
    uint32_t ftLastAccessTimeLo, ftLastAccessTimeHi;
    uint32_t ftLastWriteTimeLo, ftLastWriteTimeHi;
    uint32_t nFileSizeHigh;
    uint32_t nFileSizeLow;
} K32_WIN32_FILE_ATTR_DATA;

typedef struct _K32_BY_HANDLE_FILE_INFO {
    uint32_t dwFileAttributes;
    uint32_t ftCreationTimeLo, ftCreationTimeHi;
    uint32_t ftLastAccessTimeLo, ftLastAccessTimeHi;
    uint32_t ftLastWriteTimeLo, ftLastWriteTimeHi;
    uint32_t dwVolumeSerialNumber;
    uint32_t nFileSizeHigh;
    uint32_t nFileSizeLow;
    uint32_t nNumberOfLinks;
    uint32_t nFileIndexHigh;
    uint32_t nFileIndexLow;
} K32_BY_HANDLE_FILE_INFO;

typedef struct _K32_TIME_ZONE_INFO {
    int32_t        Bias;
    uint16_t       StandardName[32];
    K32_SYSTEMTIME StandardDate;
    int32_t        StandardBias;
    uint16_t       DaylightName[32];
    K32_SYSTEMTIME DaylightDate;
    int32_t        DaylightBias;
} K32_TIME_ZONE_INFO;

typedef struct _K32_DYNAMIC_TIME_ZONE_INFO {
    K32_TIME_ZONE_INFO Base;
    uint16_t           TimeZoneKeyName[128];
    uint8_t            DynamicDaylightTimeDisabled;
    uint8_t            _pad[3];
} K32_DYNAMIC_TIME_ZONE_INFO;

typedef struct _K32_GLOBAL_HDR {
    uint64_t Magic;
    uint64_t Size;
} K32_GLOBAL_HDR;

#define K32_GLOBAL_MAGIC 0x41504558474C4F42ULL

/* M65: File mappings are backed by Ring 0 kernel Section objects (0x6000..0x601F) */
static uint32_t g_error_mode = 0U;

static int32_t k32_w2a(const uint16_t *w, char *out, uint32_t out_sz) {
    if (!w || !out || out_sz == 0U) return -1;
    uint32_t i = 0U;
    while (w[i] && i + 1U < out_sz) {
        out[i] = (w[i] < 0x80U) ? (char)w[i] : '?';
        i++;
    }
    out[i] = '\0';
    return (int32_t)i;
}

static uint32_t k32_a2w(const char *a, uint16_t *out, uint32_t out_cch) {
    if (!a) return 0U;
    uint32_t len = 0U;
    while (a[len]) len++;
    if (!out || out_cch == 0U) return len + 1U;
    uint32_t copy = (len < out_cch - 1U) ? len : (out_cch - 1U);
    for (uint32_t i = 0U; i < copy; ++i) out[i] = (uint8_t)a[i];
    out[copy] = 0U;
    return (len < out_cch) ? len : (len + 1U);
}

static void k32_zero(void *p, size_t n) {
    uint8_t *b = (uint8_t *)p;
    for (size_t i = 0U; i < n; ++i) b[i] = 0U;
}

/* --- UTF-16 W-wrappers over existing ANSI A-APIs --- */
__attribute__((ms_abi))
int32_t lstrlenW(const uint16_t *s) {
    if (!s) return 0;
    int32_t n = 0;
    while (s[n]) n++;
    return n;
}

__attribute__((ms_abi))
void *LoadLibraryW(const uint16_t *lpLibFileName) {
    char buf[300];
    if (k32_w2a(lpLibFileName, buf, sizeof(buf)) <= 0) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return LoadLibraryA(buf);
}

__attribute__((ms_abi))
int32_t GetModuleHandleExA(uint32_t dwFlags, const char *lpModuleName, void **phModule) {
    if (!phModule) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    *phModule = NULL;
    if ((dwFlags & 0x00000004U) != 0U) { /* GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS */
        *phModule = GetModuleHandleA(NULL);
        return (*phModule != NULL) ? 1 : 0;
    }
    void *h = GetModuleHandleA(lpModuleName);
    if (!h) return 0;
    *phModule = h;
    return 1;
}

__attribute__((ms_abi))
int32_t GetModuleHandleExW(uint32_t dwFlags, const uint16_t *lpModuleName, void **phModule) {
    if (!phModule) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    if ((dwFlags & 0x00000004U) != 0U) {
        return GetModuleHandleExA(dwFlags, (const char *)lpModuleName, phModule);
    }
    if (!lpModuleName) return GetModuleHandleExA(dwFlags, NULL, phModule);
    char buf[300];
    if (k32_w2a(lpModuleName, buf, sizeof(buf)) <= 0) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return GetModuleHandleExA(dwFlags, buf, phModule);
}

__attribute__((ms_abi))
void *CreateFileW(const uint16_t *lpFileName, uint32_t dwDesiredAccess, uint32_t dwShareMode,
                  void *lpSecurityAttributes, uint32_t dwCreationDisposition,
                  uint32_t dwFlagsAndAttributes, void *hTemplateFile) {
    char buf[300];
    if (k32_w2a(lpFileName, buf, sizeof(buf)) <= 0) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return K32_INVALID_HANDLE;
    }
    return CreateFileA(buf, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
                       dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
}

__attribute__((ms_abi))
int32_t DeleteFileW(const uint16_t *lpFileName) {
    char buf[300];
    if (k32_w2a(lpFileName, buf, sizeof(buf)) <= 0) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    return DeleteFileA(buf);
}

__attribute__((ms_abi))
int32_t CreateDirectoryW(const uint16_t *lpPathName, void *lpSec) {
    char buf[300];
    if (k32_w2a(lpPathName, buf, sizeof(buf)) <= 0) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    return CreateDirectoryA(buf, lpSec);
}

__attribute__((ms_abi))
int32_t RemoveDirectoryW(const uint16_t *lpPathName) {
    char buf[300];
    if (k32_w2a(lpPathName, buf, sizeof(buf)) <= 0) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    return RemoveDirectoryA(buf);
}

__attribute__((ms_abi))
int32_t MoveFileW(const uint16_t *lpExisting, const uint16_t *lpNew) {
    char a[300], b[300];
    if (k32_w2a(lpExisting, a, sizeof(a)) <= 0 || k32_w2a(lpNew, b, sizeof(b)) <= 0) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return MoveFileA(a, b);
}

__attribute__((ms_abi))
int32_t MoveFileExW(const uint16_t *lpExisting, const uint16_t *lpNew, uint32_t dwFlags) {
    char a[300], b[300];
    if (k32_w2a(lpExisting, a, sizeof(a)) <= 0 || k32_w2a(lpNew, b, sizeof(b)) <= 0) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return MoveFileExA(a, b, dwFlags);
}

__attribute__((ms_abi))
int32_t CopyFileW(const uint16_t *lpExisting, const uint16_t *lpNew, int32_t bFailIfExists) {
    void *src = CreateFileW(lpExisting, 0x80000000U, 1U, NULL, 3U, 0x80U, NULL);
    if (src == K32_INVALID_HANDLE) return 0;
    void *dst = CreateFileW(lpNew, 0x40000000U, 0U, NULL, bFailIfExists ? 1U : 2U, 0x80U, NULL);
    if (dst == K32_INVALID_HANDLE) { CloseHandle(src); return 0; }
    uint8_t buf[512];
    uint32_t nr = 0U, nw = 0U;
    int32_t ok = 1;
    while (ReadFile(src, buf, sizeof(buf), &nr, NULL) && nr > 0U) {
        if (!WriteFile(dst, buf, nr, &nw, NULL) || nw != nr) { ok = 0; break; }
    }
    CloseHandle(dst);
    CloseHandle(src);
    return ok;
}

__attribute__((ms_abi))
uint32_t GetFileAttributesW(const uint16_t *lpFileName) {
    char buf[300];
    if (k32_w2a(lpFileName, buf, sizeof(buf)) <= 0) { k32_set_err(ERROR_INVALID_PARAMETER); return 0xFFFFFFFFU; }
    return GetFileAttributesA(buf);
}

__attribute__((ms_abi))
int32_t GetFileAttributesExW(const uint16_t *lpFileName, int32_t fInfoLevelId, void *lpFileInformation) {
    if (fInfoLevelId != 0 || !lpFileInformation) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    uint32_t attr = GetFileAttributesW(lpFileName);
    if (attr == 0xFFFFFFFFU) return 0;
    K32_WIN32_FILE_ATTR_DATA *ad = (K32_WIN32_FILE_ATTR_DATA *)lpFileInformation;
    k32_zero(ad, sizeof(*ad));
    ad->dwFileAttributes = attr;
    if ((attr & 0x10U) == 0U) {
        void *hf = CreateFileW(lpFileName, 0x80000000U, 1U, NULL, 3U, 0x80U, NULL);
        if (hf != K32_INVALID_HANDLE) {
            uint32_t hi = 0U;
            uint32_t lo = GetFileSize(hf, &hi);
            if (lo != 0xFFFFFFFFU) { ad->nFileSizeLow = lo; ad->nFileSizeHigh = hi; }
            CloseHandle(hf);
        }
    }
    return 1;
}

static void k32_finda_to_findw(const K32_WIN32_FIND_DATAA *a, K32_WIN32_FIND_DATAW *w) {
    k32_zero(w, sizeof(*w));
    w->dwFileAttributes = a->dwFileAttributes;
    w->nFileSizeHigh    = a->nFileSizeHigh;
    w->nFileSizeLow     = a->nFileSizeLow;
    k32_a2w(a->cFileName, w->cFileName, 260U);
    k32_a2w(a->cAlternateFileName, w->cAlternateFileName, 14U);
}

__attribute__((ms_abi))
void *FindFirstFileW(const uint16_t *lpFileName, K32_WIN32_FIND_DATAW *lpFindFileData) {
    if (!lpFindFileData) { k32_set_err(ERROR_INVALID_PARAMETER); return K32_INVALID_HANDLE; }
    char buf[300];
    if (k32_w2a(lpFileName, buf, sizeof(buf)) <= 0) { k32_set_err(ERROR_INVALID_PARAMETER); return K32_INVALID_HANDLE; }
    K32_WIN32_FIND_DATAA fa;
    k32_zero(&fa, sizeof(fa));
    void *h = FindFirstFileA(buf, &fa);
    if (h != K32_INVALID_HANDLE) k32_finda_to_findw(&fa, lpFindFileData);
    return h;
}

__attribute__((ms_abi))
void *FindFirstFileExW(const uint16_t *lpFileName, int32_t fInfoLevelId, void *lpFindFileData,
                       int32_t fSearchOp, void *lpSearchFilter, uint32_t dwAdditionalFlags) {
    (void)fInfoLevelId; (void)fSearchOp; (void)lpSearchFilter; (void)dwAdditionalFlags;
    return FindFirstFileW(lpFileName, (K32_WIN32_FIND_DATAW *)lpFindFileData);
}

__attribute__((ms_abi))
int32_t FindNextFileW(void *hFindFile, K32_WIN32_FIND_DATAW *lpFindFileData) {
    if (!lpFindFileData) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    K32_WIN32_FIND_DATAA fa;
    k32_zero(&fa, sizeof(fa));
    int32_t ok = FindNextFileA(hFindFile, &fa);
    if (ok) k32_finda_to_findw(&fa, lpFindFileData);
    return ok;
}

__attribute__((ms_abi))
uint32_t GetCurrentDirectoryW(uint32_t nBufferLength, uint16_t *lpBuffer) {
    char buf[300];
    uint32_t n = GetCurrentDirectoryA(sizeof(buf), buf);
    if (n == 0U || n >= sizeof(buf)) return 0U;
    return k32_a2w(buf, lpBuffer, nBufferLength);
}

__attribute__((ms_abi))
int32_t SetCurrentDirectoryW(const uint16_t *lpPathName) {
    char buf[300];
    if (k32_w2a(lpPathName, buf, sizeof(buf)) <= 0) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    return SetCurrentDirectoryA(buf);
}

__attribute__((ms_abi))
uint32_t GetFullPathNameW(const uint16_t *lpFileName, uint32_t nBufferLength,
                          uint16_t *lpBuffer, uint16_t **lpFilePart) {
    if (lpFilePart) *lpFilePart = NULL;
    char in_a[300], out_a[300];
    if (k32_w2a(lpFileName, in_a, sizeof(in_a)) <= 0) { k32_set_err(ERROR_INVALID_PARAMETER); return 0U; }
    uint32_t n = GetFullPathNameA(in_a, sizeof(out_a), out_a, NULL);
    if (n == 0U || n >= sizeof(out_a)) return 0U;
    uint32_t r = k32_a2w(out_a, lpBuffer, nBufferLength);
    if (lpFilePart && lpBuffer && r > 0U && r < nBufferLength) {
        uint16_t *last = NULL;
        for (uint32_t i = 0U; i < r; ++i) {
            if (lpBuffer[i] == '\\') last = &lpBuffer[i];
        }
        if (last && last[1] != 0U) *lpFilePart = last + 1;
    }
    return r;
}

__attribute__((ms_abi))
uint32_t GetLongPathNameW(const uint16_t *lpszShortPath, uint16_t *lpszLongPath, uint32_t cchBuffer) {
    if (!lpszShortPath) { k32_set_err(ERROR_INVALID_PARAMETER); return 0U; }
    uint32_t len = (uint32_t)lstrlenW(lpszShortPath);
    if (!lpszLongPath || cchBuffer <= len) return len + 1U;
    for (uint32_t i = 0U; i <= len; ++i) lpszLongPath[i] = lpszShortPath[i];
    return len;
}

__attribute__((ms_abi))
void *CreateEventW(void *lpSec, int32_t bManualReset, int32_t bInitialState, const uint16_t *lpName) {
    if (!lpName) return CreateEventA(lpSec, bManualReset, bInitialState, NULL);
    char buf[128];
    k32_w2a(lpName, buf, sizeof(buf));
    return CreateEventA(lpSec, bManualReset, bInitialState, buf);
}

__attribute__((ms_abi))
void *CreateMutexW(void *lpSec, int32_t bInitialOwner, const uint16_t *lpName) {
    if (!lpName) return CreateMutexA(lpSec, bInitialOwner, NULL);
    char buf[128];
    k32_w2a(lpName, buf, sizeof(buf));
    return CreateMutexA(lpSec, bInitialOwner, buf);
}

__attribute__((ms_abi))
void *CreateSemaphoreW(void *lpSec, int32_t lInitialCount, int32_t lMaximumCount, const uint16_t *lpName) {
    if (!lpName) return CreateSemaphoreA(lpSec, lInitialCount, lMaximumCount, NULL);
    char buf[128];
    k32_w2a(lpName, buf, sizeof(buf));
    return CreateSemaphoreA(lpSec, lInitialCount, lMaximumCount, buf);
}

__attribute__((ms_abi))
int32_t CreateProcessW(const uint16_t *lpAppName, uint16_t *lpCmdLine, void *lpProcAttr,
                       void *lpThrAttr, int32_t bInherit, uint32_t dwFlags, void *lpEnv,
                       const uint16_t *lpCurDir, void *lpStartupInfo, void *lpProcInfo) {
    char app[300], cmd[300], dir[300];
    const char *papp = (lpAppName && k32_w2a(lpAppName, app, sizeof(app)) > 0) ? app : NULL;
    char *pcmd = (lpCmdLine && k32_w2a(lpCmdLine, cmd, sizeof(cmd)) > 0) ? cmd : NULL;
    const char *pdir = (lpCurDir && k32_w2a(lpCurDir, dir, sizeof(dir)) > 0) ? dir : NULL;
    return CreateProcessA(papp, pcmd, lpProcAttr, lpThrAttr, bInherit, dwFlags, lpEnv,
                          pdir, lpStartupInfo, lpProcInfo);
}

__attribute__((ms_abi))
void GetStartupInfoW(void *lpStartupInfo) {
    GetStartupInfoA(lpStartupInfo);
}

__attribute__((ms_abi))
void OutputDebugStringW(const uint16_t *lpOutputString) {
    if (!lpOutputString) return;
    char buf[256];
    if (k32_w2a(lpOutputString, buf, sizeof(buf)) > 0) OutputDebugStringA(buf);
}

__attribute__((ms_abi))
uint32_t ExpandEnvironmentStringsW(const uint16_t *lpSrc, uint16_t *lpDst, uint32_t nSize) {
    if (!lpSrc) return 0U;
    uint32_t len = (uint32_t)lstrlenW(lpSrc);
    if (!lpDst || nSize <= len) return len + 1U;
    for (uint32_t i = 0U; i <= len; ++i) lpDst[i] = lpSrc[i];
    return len + 1U;
}

/* --- Global / Local heap --- */
__attribute__((ms_abi))
void *LocalAlloc(uint32_t uFlags, size_t uBytes) {
    uint32_t hflags = ((uFlags & 0x0040U) != 0U) ? 0x00000008U : 0U; /* LMEM_ZEROINIT -> HEAP_ZERO_MEMORY */
    K32_GLOBAL_HDR *hdr = (K32_GLOBAL_HDR *)HeapAlloc(GetProcessHeap(), hflags, sizeof(K32_GLOBAL_HDR) + uBytes);
    if (!hdr) return NULL;
    hdr->Magic = K32_GLOBAL_MAGIC;
    hdr->Size  = (uint64_t)uBytes;
    return (void *)(hdr + 1);
}

__attribute__((ms_abi))
void *LocalFree(void *hMem) {
    if (!hMem) return NULL;
    K32_GLOBAL_HDR *hdr = ((K32_GLOBAL_HDR *)hMem) - 1;
    if (hdr->Magic == K32_GLOBAL_MAGIC) {
        hdr->Magic = 0ULL;
        HeapFree(GetProcessHeap(), 0U, hdr);
        return NULL;
    }
    HeapFree(GetProcessHeap(), 0U, hMem);
    return NULL;
}

__attribute__((ms_abi))
void *GlobalAlloc(uint32_t uFlags, size_t dwBytes) {
    return LocalAlloc(uFlags, dwBytes);
}

__attribute__((ms_abi))
void *GlobalLock(void *hMem) {
    return hMem;
}

__attribute__((ms_abi))
int32_t GlobalUnlock(void *hMem) {
    (void)hMem;
    return 0;
}

__attribute__((ms_abi))
size_t GlobalSize(void *hMem) {
    if (!hMem) return 0U;
    K32_GLOBAL_HDR *hdr = ((K32_GLOBAL_HDR *)hMem) - 1;
    return (hdr->Magic == K32_GLOBAL_MAGIC) ? (size_t)hdr->Size : 0U;
}

/* --- M65 Kernel Section Objects (CreateFileMappingA/W, OpenFileMappingA/W, MapViewOfFile, UnmapViewOfFile) --- */
static void *k32_create_section_common(void *hFile, uint32_t flProtect,
                                       uint32_t dwMaxSizeHigh, uint32_t dwMaxSizeLow,
                                       const char *ascii_name) {
    K32_MM_SECTION_CREATE_REQ req;
    uint8_t *rp = (uint8_t *)&req;
    for (size_t i = 0U; i < sizeof(req); ++i) rp[i] = 0U;
    req.FileHandle = (uint64_t)(uintptr_t)hFile;
    req.MaxSize    = ((uint64_t)dwMaxSizeHigh << 32) | (uint64_t)dwMaxSizeLow;
    req.Protect    = flProtect & 0xFFFFU;
    req.Flags      = flProtect & 0xFFFF0000U;
    if (ascii_name && ascii_name[0] != '\0') {
        size_t i = 0U;
        while (i + 1U < K32_MM65_SEC_NAME_LEN && ascii_name[i] != '\0') {
            req.Name[i] = ascii_name[i];
            i++;
        }
        req.Name[i] = '\0';
    }
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_MM_CREATE_SECTION,
                                        (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
    if (st < 0 || req.OutHandle == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }
    k32_set_err((st == STATUS_OBJECT_NAME_EXISTS) ? ERROR_ALREADY_EXISTS : ERROR_SUCCESS);
    return (void *)(uintptr_t)req.OutHandle;
}

__attribute__((ms_abi))
void *CreateFileMappingA(void *hFile, void *lpAttr, uint32_t flProtect,
                         uint32_t dwMaxSizeHigh, uint32_t dwMaxSizeLow, const char *lpName) {
    (void)lpAttr;
    return k32_create_section_common(hFile, flProtect, dwMaxSizeHigh, dwMaxSizeLow, lpName);
}

__attribute__((ms_abi))
void *CreateFileMappingW(void *hFile, void *lpAttr, uint32_t flProtect,
                         uint32_t dwMaxSizeHigh, uint32_t dwMaxSizeLow, const uint16_t *lpName) {
    (void)lpAttr;
    char name_buf[K32_MM65_SEC_NAME_LEN];
    name_buf[0] = '\0';
    if (lpName) {
        size_t i = 0U;
        while (i + 1U < K32_MM65_SEC_NAME_LEN && lpName[i] != 0U) {
            name_buf[i] = (lpName[i] < 128U) ? (char)lpName[i] : '?';
            i++;
        }
        name_buf[i] = '\0';
    }
    return k32_create_section_common(hFile, flProtect, dwMaxSizeHigh, dwMaxSizeLow,
                                     (name_buf[0] != '\0') ? name_buf : NULL);
}

__attribute__((ms_abi))
void *OpenFileMappingA(uint32_t dwDesiredAccess, int32_t bInheritHandle, const char *lpName) {
    (void)dwDesiredAccess; (void)bInheritHandle;
    if (!lpName || lpName[0] == '\0') {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    uint64_t h = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_MM_OPEN_SECTION,
                                        (uint64_t)(uintptr_t)lpName,
                                        (uint64_t)(uintptr_t)&h, 0ULL, 0ULL);
    if (st < 0 || h == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)h;
}

__attribute__((ms_abi))
void *OpenFileMappingW(uint32_t dwDesiredAccess, int32_t bInheritHandle, const uint16_t *lpName) {
    if (!lpName || lpName[0] == 0U) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    char name_buf[K32_MM65_SEC_NAME_LEN];
    size_t i = 0U;
    while (i + 1U < K32_MM65_SEC_NAME_LEN && lpName[i] != 0U) {
        name_buf[i] = (lpName[i] < 128U) ? (char)lpName[i] : '?';
        i++;
    }
    name_buf[i] = '\0';
    return OpenFileMappingA(dwDesiredAccess, bInheritHandle, name_buf);
}

__attribute__((ms_abi))
void *MapViewOfFile(void *hFileMappingObject, uint32_t dwDesiredAccess,
                    uint32_t dwFileOffsetHigh, uint32_t dwFileOffsetLow, size_t dwNumberOfBytesToMap) {
    K32_MM_SECTION_MAP_REQ req;
    req.SectionHandle = (uint64_t)(uintptr_t)hFileMappingObject;
    req.FileOffset    = ((uint64_t)dwFileOffsetHigh << 32) | (uint64_t)dwFileOffsetLow;
    req.ViewSize      = (uint64_t)dwNumberOfBytesToMap;
    req.BaseAddress   = 0ULL;
    req.DesiredAccess = dwDesiredAccess;
    req.Pad           = 0U;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_MM_MAP_SECTION,
                                        (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
    if (st < 0 || req.BaseAddress == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)req.BaseAddress;
}

__attribute__((ms_abi))
int32_t UnmapViewOfFile(const void *lpBaseAddress) {
    if (!lpBaseAddress) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_MM_UNMAP_SECTION,
                                        (uint64_t)(uintptr_t)lpBaseAddress, 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

/* --- Time / QPC / Timezone --- */
__attribute__((ms_abi))
int32_t QueryPerformanceFrequency(int64_t *lpFrequency) {
    if (!lpFrequency) return 0;
    *lpFrequency = 10000000LL; /* 100ns tick frequency matching SYSCALL64_QUERY_SYSTEM_TIME */
    return 1;
}

__attribute__((ms_abi))
int32_t FileTimeToSystemTime(const uint64_t *lpFileTime, K32_SYSTEMTIME *lpSystemTime) {
    if (!lpFileTime || !lpSystemTime) return 0;
    uint64_t ft = *lpFileTime;
    const uint64_t EPOCH_DIFF = 116444736000000000ULL;
    uint64_t unix_100ns = (ft >= EPOCH_DIFF) ? (ft - EPOCH_DIFF) : 0ULL;
    uint64_t secs = unix_100ns / 10000000ULL;
    uint32_t ms   = (uint32_t)((unix_100ns % 10000000ULL) / 10000ULL);
    int64_t days = (int64_t)(secs / 86400ULL);
    uint64_t rem = secs % 86400ULL;
    int64_t z    = days + 719468LL;
    int64_t era  = (z >= 0LL ? z : z - 146096LL) / 146097LL;
    uint64_t doe = (uint64_t)(z - era * 146097LL);
    uint64_t yoe = (doe - doe / 1460ULL + doe / 36524ULL - doe / 146096ULL) / 365ULL;
    int64_t y    = (int64_t)yoe + era * 400LL;
    uint64_t doy = doe - (365ULL * yoe + yoe / 4ULL - yoe / 100ULL);
    uint64_t mp  = (5ULL * doy + 2ULL) / 153ULL;
    uint64_t d   = doy - (153ULL * mp + 2ULL) / 5ULL + 1ULL;
    uint64_t m   = mp + (mp < 10ULL ? 3ULL : (uint64_t)-9);
    y += (m <= 2ULL) ? 1LL : 0LL;
    lpSystemTime->wYear         = (uint16_t)y;
    lpSystemTime->wMonth        = (uint16_t)m;
    lpSystemTime->wDayOfWeek    = (uint16_t)(((days + 4LL) % 7LL + 7LL) % 7LL);
    lpSystemTime->wDay          = (uint16_t)d;
    lpSystemTime->wHour         = (uint16_t)(rem / 3600ULL);
    lpSystemTime->wMinute       = (uint16_t)((rem % 3600ULL) / 60ULL);
    lpSystemTime->wSecond       = (uint16_t)(rem % 60ULL);
    lpSystemTime->wMilliseconds = (uint16_t)ms;
    return 1;
}

__attribute__((ms_abi))
int32_t SystemTimeToFileTime(const K32_SYSTEMTIME *lpSystemTime, uint64_t *lpFileTime) {
    if (!lpSystemTime || !lpFileTime) return 0;
    int64_t y = (int64_t)lpSystemTime->wYear;
    int64_t m = (int64_t)lpSystemTime->wMonth;
    int64_t d = (int64_t)lpSystemTime->wDay;
    y -= (m <= 2LL) ? 1LL : 0LL;
    int64_t era  = (y >= 0LL ? y : y - 399LL) / 400LL;
    uint64_t yoe = (uint64_t)(y - era * 400LL);
    uint64_t doy = (153ULL * (uint64_t)(m + (m > 2LL ? -3LL : 9LL)) + 2ULL) / 5ULL + (uint64_t)d - 1ULL;
    uint64_t doe = yoe * 365ULL + yoe / 4ULL - yoe / 100ULL + doy;
    int64_t days = era * 146097LL + (int64_t)doe - 719468LL;
    int64_t secs = days * 86400LL + (int64_t)lpSystemTime->wHour * 3600LL +
                   (int64_t)lpSystemTime->wMinute * 60LL + (int64_t)lpSystemTime->wSecond;
    const uint64_t EPOCH_DIFF = 116444736000000000ULL;
    *lpFileTime = EPOCH_DIFF + (uint64_t)secs * 10000000ULL + (uint64_t)lpSystemTime->wMilliseconds * 10000ULL;
    return 1;
}

__attribute__((ms_abi))
void GetSystemTime(K32_SYSTEMTIME *lpSystemTime) {
    uint64_t ft = 0ULL;
    GetSystemTimeAsFileTime(&ft);
    FileTimeToSystemTime(&ft, lpSystemTime);
}

__attribute__((ms_abi))
void GetLocalTime(K32_SYSTEMTIME *lpSystemTime) {
    GetSystemTime(lpSystemTime);
}

__attribute__((ms_abi))
int32_t SetSystemTime(const K32_SYSTEMTIME *lpSystemTime) {
    (void)lpSystemTime;
    k32_set_err(K32_ERROR_ACCESS_DENIED);
    return 0;
}

__attribute__((ms_abi))
int32_t GetSystemTimeAdjustment(uint32_t *lpTimeAdjustment, uint32_t *lpTimeIncrement, int32_t *lpTimeAdjustmentDisabled) {
    if (lpTimeAdjustment) *lpTimeAdjustment = 156250U;
    if (lpTimeIncrement)  *lpTimeIncrement  = 156250U;
    if (lpTimeAdjustmentDisabled) *lpTimeAdjustmentDisabled = 1;
    return 1;
}

__attribute__((ms_abi))
uint32_t GetTimeZoneInformation(K32_TIME_ZONE_INFO *lpTzi) {
    if (!lpTzi) return 0xFFFFFFFFU;
    k32_zero(lpTzi, sizeof(*lpTzi));
    k32_a2w("UTC", lpTzi->StandardName, 32U);
    k32_a2w("UTC", lpTzi->DaylightName, 32U);
    return 0U; /* TIME_ZONE_ID_UNKNOWN (UTC, no DST) */
}

__attribute__((ms_abi))
uint32_t GetDynamicTimeZoneInformation(K32_DYNAMIC_TIME_ZONE_INFO *lpDtzi) {
    if (!lpDtzi) return 0xFFFFFFFFU;
    k32_zero(lpDtzi, sizeof(*lpDtzi));
    GetTimeZoneInformation(&lpDtzi->Base);
    k32_a2w("UTC", lpDtzi->TimeZoneKeyName, 128U);
    lpDtzi->DynamicDaylightTimeDisabled = 1U;
    return 0U;
}

__attribute__((ms_abi))
int32_t TzSpecificLocalTimeToSystemTime(const void *lpTzi, const K32_SYSTEMTIME *lpLocal, K32_SYSTEMTIME *lpUniversal) {
    (void)lpTzi;
    if (!lpLocal || !lpUniversal) return 0;
    *lpUniversal = *lpLocal;
    return 1;
}

/* --- System, Volume, Sync, Thread, Process, Locale, FormatMessage --- */
__attribute__((ms_abi))
void GetSystemInfo(K32_SYSTEM_INFO *lpSysInfo) {
    if (!lpSysInfo) return;
    k32_zero(lpSysInfo, sizeof(*lpSysInfo));
    lpSysInfo->wProcessorArchitecture      = 9U; /* PROCESSOR_ARCHITECTURE_AMD64 */
    lpSysInfo->dwPageSize                  = 4096U;
    lpSysInfo->lpMinimumApplicationAddress = (void *)0x00010000ULL;
    lpSysInfo->lpMaximumApplicationAddress = (void *)0x00007FFFFFFEFFFFULL;
    lpSysInfo->dwActiveProcessorMask       = 1ULL;
    lpSysInfo->dwNumberOfProcessors        = 1U;
    lpSysInfo->dwProcessorType             = 8664U;
    lpSysInfo->dwAllocationGranularity     = 65536U;
    lpSysInfo->wProcessorLevel             = 6U;
}

__attribute__((ms_abi))
void GetNativeSystemInfo(K32_SYSTEM_INFO *lpSysInfo) {
    GetSystemInfo(lpSysInfo);
}

__attribute__((ms_abi))
uint32_t GetSystemDirectoryW(uint16_t *lpBuffer, uint32_t uSize) {
    return k32_a2w("C:\\APEX", lpBuffer, uSize);
}

__attribute__((ms_abi))
uint32_t GetTempPathW(uint32_t nBufferLength, uint16_t *lpBuffer) {
    return k32_a2w("C:\\QUAL\\", lpBuffer, nBufferLength);
}

__attribute__((ms_abi))
uint32_t GetLogicalDrives(void) {
    return (1U << 2); /* C: */
}

__attribute__((ms_abi))
uint32_t GetDriveTypeW(const uint16_t *lpRootPathName) {
    if (!lpRootPathName || lpRootPathName[0] == 'C' || lpRootPathName[0] == 'c' || lpRootPathName[0] == '\\') {
        return 3U; /* DRIVE_FIXED */
    }
    return 1U; /* DRIVE_NO_ROOT_DIR */
}

__attribute__((ms_abi))
int32_t GetDiskFreeSpaceExW(const uint16_t *lpDir, uint64_t *lpFreeAvail, uint64_t *lpTotal, uint64_t *lpTotalFree) {
    (void)lpDir;
    if (lpFreeAvail) *lpFreeAvail = 32ULL * 1024ULL * 1024ULL;
    if (lpTotal)     *lpTotal     = 64ULL * 1024ULL * 1024ULL;
    if (lpTotalFree) *lpTotalFree = 32ULL * 1024ULL * 1024ULL;
    return 1;
}

__attribute__((ms_abi))
int32_t GetVolumeInformationW(const uint16_t *lpRoot, uint16_t *lpVolName, uint32_t nVolNameSize,
                              uint32_t *lpSerial, uint32_t *lpMaxCompLen, uint32_t *lpFsFlags,
                              uint16_t *lpFsName, uint32_t nFsNameSize) {
    (void)lpRoot;
    if (lpVolName && nVolNameSize > 0U) k32_a2w("APEXOS", lpVolName, nVolNameSize);
    if (lpSerial)     *lpSerial     = 0x41504558U;
    if (lpMaxCompLen) *lpMaxCompLen = 255U;
    if (lpFsFlags)    *lpFsFlags    = 0x00000006U; /* CASE_PRESERVED | UNICODE */
    if (lpFsName && nFsNameSize > 0U) k32_a2w("FAT32", lpFsName, nFsNameSize);
    return 1;
}

__attribute__((ms_abi))
int32_t GetVolumePathNameW(const uint16_t *lpszFileName, uint16_t *lpszVolumePathName, uint32_t cchBufferLength) {
    (void)lpszFileName;
    if (!lpszVolumePathName || cchBufferLength < 4U) { k32_set_err(K32_ERROR_INSUFFICIENT_BUF); return 0; }
    k32_a2w("C:\\", lpszVolumePathName, cchBufferLength);
    return 1;
}

__attribute__((ms_abi))
int32_t GetVolumeNameForVolumeMountPointW(const uint16_t *lpszMount, uint16_t *lpszVolName, uint32_t cchBuf) {
    (void)lpszMount;
    if (!lpszVolName || cchBuf < 4U) { k32_set_err(K32_ERROR_INSUFFICIENT_BUF); return 0; }
    k32_a2w("C:\\", lpszVolName, cchBuf);
    return 1;
}

__attribute__((ms_abi))
int32_t GetVolumePathNamesForVolumeNameW(const uint16_t *lpszVolName, uint16_t *lpszPaths,
                                         uint32_t cchBuf, uint32_t *lpcchReturnLength) {
    (void)lpszVolName;
    if (lpcchReturnLength) *lpcchReturnLength = 5U;
    if (!lpszPaths || cchBuf < 5U) { k32_set_err(K32_ERROR_INSUFFICIENT_BUF); return 0; }
    lpszPaths[0] = 'C'; lpszPaths[1] = ':'; lpszPaths[2] = '\\'; lpszPaths[3] = 0; lpszPaths[4] = 0;
    return 1;
}

__attribute__((ms_abi))
void *GetCurrentThread(void) {
    return (void *)(uintptr_t)-2;
}

__attribute__((ms_abi))
uint32_t GetProcessId(void *Process) {
    (void)Process;
    return GetCurrentProcessId();
}

__attribute__((ms_abi))
int32_t GetProcessAffinityMask(void *hProcess, uint64_t *lpProcMask, uint64_t *lpSysMask) {
    (void)hProcess;
    if (lpProcMask) *lpProcMask = 1ULL;
    if (lpSysMask)  *lpSysMask  = 1ULL;
    return 1;
}

__attribute__((ms_abi))
int32_t SetProcessAffinityMask(void *hProcess, uint64_t dwMask) {
    (void)hProcess;
    return (dwMask & 1ULL) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t GetProcessTimes(void *hProcess, uint64_t *c, uint64_t *e, uint64_t *k, uint64_t *u) {
    (void)hProcess;
    if (c) *c = 0ULL;
    if (e) *e = 0ULL;
    if (k) *k = 0ULL;
    if (u) *u = 0ULL;
    return 1;
}

__attribute__((ms_abi))
int32_t GetThreadTimes(void *hThread, uint64_t *c, uint64_t *e, uint64_t *k, uint64_t *u) {
    return GetProcessTimes(hThread, c, e, k, u);
}

__attribute__((ms_abi))
int32_t GetThreadPriority(void *hThread) {
    (void)hThread;
    return 0; /* THREAD_PRIORITY_NORMAL */
}

__attribute__((ms_abi))
int32_t SetThreadPriority(void *hThread, int32_t nPriority) {
    (void)hThread; (void)nPriority;
    return 1;
}

__attribute__((ms_abi))
uint32_t SetErrorMode(uint32_t uMode) {
    uint32_t prev = g_error_mode;
    g_error_mode = uMode;
    return prev;
}

__attribute__((ms_abi))
int32_t TryEnterCriticalSection(void *lpCriticalSection) {
    K32_CRIT_SEC *cs = (K32_CRIT_SEC *)lpCriticalSection;
    if (!cs) return 0;
    uint32_t tid = k32_current_tid();
    if (cs->Lock != 0U && cs->OwnerTid == tid) {
        cs->RecursionCount++;
        return 1;
    }
    if (__sync_bool_compare_and_swap(&cs->Lock, 0U, 1U)) {
        cs->OwnerTid = tid;
        cs->RecursionCount = 1U;
        return 1;
    }
    return 0;
}

__attribute__((ms_abi))
uint32_t SleepEx(uint32_t dwMilliseconds, int32_t bAlertable) {
    (void)bAlertable;
    Sleep(dwMilliseconds);
    return 0U;
}

__attribute__((ms_abi))
uint32_t WaitForSingleObjectEx(void *hHandle, uint32_t dwMilliseconds, int32_t bAlertable) {
    (void)bAlertable;
    return WaitForSingleObject(hHandle, dwMilliseconds);
}

__attribute__((ms_abi))
int32_t GetFileInformationByHandle(void *hFile, K32_BY_HANDLE_FILE_INFO *lpInfo) {
    if (!lpInfo || hFile == K32_INVALID_HANDLE || !hFile) { k32_set_err(K32_ERROR_INVALID_HANDLE); return 0; }
    k32_zero(lpInfo, sizeof(*lpInfo));
    uint32_t hi = 0U;
    uint32_t lo = GetFileSize(hFile, &hi);
    lpInfo->dwFileAttributes = 0x80U;
    lpInfo->nFileSizeLow     = (lo == 0xFFFFFFFFU) ? 0U : lo;
    lpInfo->nFileSizeHigh    = hi;
    lpInfo->nNumberOfLinks   = 1U;
    lpInfo->nFileIndexLow    = (uint32_t)(uintptr_t)hFile;
    return 1;
}

__attribute__((ms_abi))
int32_t GetFileInformationByHandleEx(void *hFile, int32_t cls, void *lpInfo, uint32_t dwBufferSize) {
    (void)hFile; (void)cls; (void)lpInfo; (void)dwBufferSize;
    k32_set_err(K32_ERROR_NOT_SUPPORTED);
    return 0;
}

__attribute__((ms_abi))
int32_t SetFileTime(void *hFile, const void *c, const void *a, const void *w) {
    (void)hFile; (void)c; (void)a; (void)w;
    k32_set_err(K32_ERROR_NOT_SUPPORTED);
    return 0;
}

__attribute__((ms_abi))
int32_t GetHandleInformation(void *hObject, uint32_t *lpdwFlags) {
    if (!hObject || hObject == K32_INVALID_HANDLE || !lpdwFlags) { k32_set_err(K32_ERROR_INVALID_HANDLE); return 0; }
    *lpdwFlags = 0U;
    return 1;
}

__attribute__((ms_abi))
int32_t DuplicateHandle(void *hSrcProc, void *hSrcHandle, void *hDstProc,
                        void **lpTargetHandle, uint32_t dwAccess, int32_t bInherit, uint32_t dwOptions) {
    (void)hSrcProc; (void)hDstProc; (void)dwAccess; (void)bInherit; (void)dwOptions;
    if (!lpTargetHandle) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    *lpTargetHandle = hSrcHandle;
    return 1;
}

__attribute__((ms_abi))
uint32_t GetUserDefaultLCID(void) { return 0x0409U; }

__attribute__((ms_abi))
uint16_t GetUserDefaultLangID(void) { return 0x0409U; }

__attribute__((ms_abi))
int32_t GetUserGeoID(int32_t geoClass) { (void)geoClass; return 244; /* US */ }

__attribute__((ms_abi))
int32_t GetGeoInfoW(int32_t location, int32_t geoType, uint16_t *lpGeoData, int32_t cchData, uint16_t langId) {
    (void)location; (void)geoType; (void)langId;
    return (int32_t)k32_a2w("US", lpGeoData, (uint32_t)(cchData > 0 ? cchData : 0));
}

__attribute__((ms_abi))
int32_t GetLocaleInfoW(uint32_t locale, uint32_t lcType, uint16_t *lpLCData, int32_t cchData) {
    (void)locale;
    const char *val = "en-US";
    uint32_t t = lcType & 0xFFFFU;
    if (t == 0x000EU) val = ".";       /* LOCALE_SDECIMAL */
    else if (t == 0x000FU) val = ",";  /* LOCALE_STHOUSAND */
    else if (t == 0x0014U) val = "$";  /* LOCALE_SCURRENCY */
    else if (t == 0x005CU) val = "en"; /* LOCALE_SISO639LANGNAME */
    else if (t == 0x005AU) val = "US"; /* LOCALE_SISO3166CTRYNAME */
    return (int32_t)k32_a2w(val, lpLCData, (uint32_t)(cchData > 0 ? cchData : 0));
}

__attribute__((ms_abi))
int32_t GetDateFormatW(uint32_t loc, uint32_t fl, const void *lpDate, const uint16_t *lpFmt, uint16_t *lpStr, int32_t cch) {
    (void)loc; (void)fl; (void)lpDate; (void)lpFmt;
    return (int32_t)k32_a2w("2026-01-01", lpStr, (uint32_t)(cch > 0 ? cch : 0));
}

__attribute__((ms_abi))
int32_t GetTimeFormatW(uint32_t loc, uint32_t fl, const void *lpTime, const uint16_t *lpFmt, uint16_t *lpStr, int32_t cch) {
    (void)loc; (void)fl; (void)lpTime; (void)lpFmt;
    return (int32_t)k32_a2w("00:00:00", lpStr, (uint32_t)(cch > 0 ? cch : 0));
}

__attribute__((ms_abi))
int32_t GetCurrencyFormatW(uint32_t loc, uint32_t fl, const uint16_t *lpVal, const void *lpFmt, uint16_t *lpStr, int32_t cch) {
    (void)loc; (void)fl; (void)lpVal; (void)lpFmt;
    return (int32_t)k32_a2w("$0.00", lpStr, (uint32_t)(cch > 0 ? cch : 0));
}

__attribute__((ms_abi))
int32_t GetUserPreferredUILanguages(uint32_t dwFlags, uint32_t *pulNumLanguages,
                                    uint16_t *pwszLanguagesBuffer, uint32_t *pcchLanguagesBuffer) {
    (void)dwFlags;
    if (pulNumLanguages) *pulNumLanguages = 1U;
    if (!pcchLanguagesBuffer) return 0;
    if (!pwszLanguagesBuffer || *pcchLanguagesBuffer < 7U) {
        *pcchLanguagesBuffer = 7U;
        return 1;
    }
    pwszLanguagesBuffer[0] = 'e'; pwszLanguagesBuffer[1] = 'n'; pwszLanguagesBuffer[2] = '-';
    pwszLanguagesBuffer[3] = 'U'; pwszLanguagesBuffer[4] = 'S'; pwszLanguagesBuffer[5] = 0;
    pwszLanguagesBuffer[6] = 0;
    *pcchLanguagesBuffer = 7U;
    return 1;
}

__attribute__((ms_abi))
uint32_t FormatMessageA(uint32_t dwFlags, const void *lpSrc, uint32_t dwMsgId, uint32_t dwLangId,
                        char *lpBuffer, uint32_t nSize, void *Arguments) {
    (void)lpSrc; (void)dwMsgId; (void)dwLangId; (void)Arguments;
    if (!lpBuffer) return 0U;
    const char *msg = "Win32 error";
    if ((dwFlags & 0x00000100U) != 0U) { /* FORMAT_MESSAGE_ALLOCATE_BUFFER */
        char *p = (char *)LocalAlloc(0U, 16U);
        if (!p) return 0U;
        for (uint32_t i = 0U; i <= 11U; ++i) p[i] = msg[i];
        *(char **)lpBuffer = p;
        return 11U;
    }
    if (nSize == 0U) return 0U;
    uint32_t copy = (11U < nSize - 1U) ? 11U : (nSize - 1U);
    for (uint32_t i = 0U; i < copy; ++i) lpBuffer[i] = msg[i];
    lpBuffer[copy] = '\0';
    return copy;
}

__attribute__((ms_abi))
uint32_t FormatMessageW(uint32_t dwFlags, const void *lpSrc, uint32_t dwMsgId, uint32_t dwLangId,
                        uint16_t *lpBuffer, uint32_t nSize, void *Arguments) {
    (void)lpSrc; (void)dwMsgId; (void)dwLangId; (void)Arguments;
    if (!lpBuffer) return 0U;
    if ((dwFlags & 0x00000100U) != 0U) {
        uint16_t *p = (uint16_t *)LocalAlloc(0U, 32U);
        if (!p) return 0U;
        uint32_t r = k32_a2w("Win32 error", p, 16U);
        *(uint16_t **)lpBuffer = p;
        return r;
    }
    if (nSize == 0U) return 0U;
    return k32_a2w("Win32 error", lpBuffer, nSize);
}

__attribute__((ms_abi))
uint32_t WTSGetActiveConsoleSessionId(void) {
    return 1U;
}

__attribute__((ms_abi))
int32_t CheckRemoteDebuggerPresent(void *hProcess, int32_t *pbDebuggerPresent) {
    (void)hProcess;
    if (!pbDebuggerPresent) { k32_set_err(ERROR_INVALID_PARAMETER); return 0; }
    *pbDebuggerPresent = 0;
    return 1;
}

__attribute__((ms_abi))
void *GetConsoleWindow(void) { return NULL; }

/* --- Honest unsupported optional / async / named-pipe / threadpool-wait APIs --- */
__attribute__((ms_abi))
void *OpenProcess(uint32_t a, int32_t b, uint32_t c) { (void)a; (void)b; (void)c; k32_set_err(K32_ERROR_ACCESS_DENIED); return NULL; }

__attribute__((ms_abi))
int32_t CreateHardLinkW(const uint16_t *a, const uint16_t *b, void *c) { (void)a; (void)b; (void)c; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0; }

__attribute__((ms_abi))
int32_t DeviceIoControl(void *a, uint32_t b, void *c, uint32_t d, void *e, uint32_t f, uint32_t *g, void *h) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h;
    k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0;
}

__attribute__((ms_abi))
int32_t CancelIoEx(void *a, void *b) { (void)a; (void)b; k32_set_err(K32_ERROR_NOT_FOUND); return 0; }

__attribute__((ms_abi))
int32_t ReadFileEx(void *a, void *b, uint32_t c, void *d, void *e) { (void)a; (void)b; (void)c; (void)d; (void)e; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0; }

__attribute__((ms_abi))
int32_t WriteFileEx(void *a, const void *b, uint32_t c, void *d, void *e) { (void)a; (void)b; (void)c; (void)d; (void)e; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0; }

__attribute__((ms_abi))
void *CreateNamedPipeW(const uint16_t *a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f, uint32_t g, void *h) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h;
    k32_set_err(K32_ERROR_NOT_SUPPORTED); return K32_INVALID_HANDLE;
}

__attribute__((ms_abi))
int32_t ConnectNamedPipe(void *a, void *b) { (void)a; (void)b; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0; }

__attribute__((ms_abi))
int32_t PeekNamedPipe(void *a, void *b, uint32_t c, uint32_t *d, uint32_t *e, uint32_t *f) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
    k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0;
}

__attribute__((ms_abi))
void *FindFirstChangeNotificationW(const uint16_t *a, int32_t b, uint32_t c) {
    (void)a; (void)b; (void)c; k32_set_err(K32_ERROR_NOT_SUPPORTED); return K32_INVALID_HANDLE;
}

__attribute__((ms_abi))
int32_t FindNextChangeNotification(void *a) { (void)a; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0; }

__attribute__((ms_abi))
int32_t FindCloseChangeNotification(void *a) { (void)a; return 1; }

__attribute__((ms_abi))
int32_t RegisterWaitForSingleObject(void **a, void *b, void *c, void *d, uint32_t e, uint32_t f) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
    k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0;
}

__attribute__((ms_abi))
int32_t UnregisterWaitEx(void *a, void *b) { (void)a; (void)b; return 1; }

__attribute__((ms_abi))
uint32_t SuspendThread(void *a) { (void)a; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0xFFFFFFFFU; }

__attribute__((ms_abi))
uint32_t ResumeThread(void *a) { (void)a; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0xFFFFFFFFU; }

__attribute__((ms_abi))
int32_t TerminateThread(void *a, uint32_t b) { (void)a; (void)b; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0; }

__attribute__((ms_abi))
int32_t GetThreadContext(void *a, void *b) { (void)a; (void)b; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0; }

__attribute__((ms_abi))
int32_t SetThreadContext(void *a, const void *b) { (void)a; (void)b; k32_set_err(K32_ERROR_NOT_SUPPORTED); return 0; }

__attribute__((ms_abi))
void RaiseFailFastException(void *a, void *b, uint32_t c) {
    (void)a; (void)b; (void)c;
    ExitProcess(0xC0000409U);
}

__attribute__((ms_abi))
void RtlUnwindEx(void *a, void *b, void *c, void *d, void *e, void *f) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
    ExitProcess(0xC0000025U);
}

/* --- M49 Commit 9: Final 6 Qt 5.15.2 KERNEL32.DLL append-only exports --- */
static void *g_veh_handlers[16];

__attribute__((ms_abi))
void *AddVectoredExceptionHandler(uint32_t first, void *handler) {
    (void)first;
    if (!handler) return NULL;
    for (int i = 0; i < 16; ++i) {
        if (!g_veh_handlers[i]) {
            g_veh_handlers[i] = handler;
            return (void *)&g_veh_handlers[i];
        }
    }
    return NULL;
}

__attribute__((ms_abi))
uint32_t RemoveVectoredExceptionHandler(void *handle) {
    if (!handle) return 0U;
    for (int i = 0; i < 16; ++i) {
        if ((void *)&g_veh_handlers[i] == handle && g_veh_handlers[i]) {
            g_veh_handlers[i] = NULL;
            return 1U;
        }
    }
    return 0U;
}

__attribute__((ms_abi))
int32_t IsDebuggerPresent(void) {
    return 0;
}

static uint16_t k32_wlower(uint16_t ch) {
    return (ch >= 'A' && ch <= 'Z') ? (uint16_t)(ch + 32U) : ch;
}

static uint16_t k32_wupper(uint16_t ch) {
    return (ch >= 'a' && ch <= 'z') ? (uint16_t)(ch - 32U) : ch;
}

__attribute__((ms_abi))
int32_t CompareStringW(uint32_t locale, uint32_t flags,
                       const uint16_t *s1, int32_t c1,
                       const uint16_t *s2, int32_t c2) {
    (void)locale;
    if (!s1 || !s2) { k32_set_err(87U); return 0; }
    int32_t n1 = c1, n2 = c2;
    if (n1 < 0) { n1 = 0; while (s1[n1]) n1++; }
    if (n2 < 0) { n2 = 0; while (s2[n2]) n2++; }
    int32_t n = (n1 < n2) ? n1 : n2;
    int32_t nocase = (flags & 1U) != 0U; /* NORM_IGNORECASE */
    for (int32_t i = 0; i < n; ++i) {
        uint16_t a = nocase ? k32_wlower(s1[i]) : s1[i];
        uint16_t b = nocase ? k32_wlower(s2[i]) : s2[i];
        if (a < b) return 1; /* CSTR_LESS_THAN */
        if (a > b) return 3; /* CSTR_GREATER_THAN */
    }
    if (n1 < n2) return 1;
    if (n1 > n2) return 3;
    return 2; /* CSTR_EQUAL */
}

__attribute__((ms_abi))
int32_t CompareStringEx(const uint16_t *locale_name, uint32_t flags,
                        const uint16_t *s1, int32_t c1,
                        const uint16_t *s2, int32_t c2,
                        void *ver, void *reserved, int64_t lparam) {
    (void)locale_name; (void)ver; (void)reserved; (void)lparam;
    return CompareStringW(0U, flags, s1, c1, s2, c2);
}

__attribute__((ms_abi))
int32_t LCMapStringW(uint32_t locale, uint32_t flags,
                     const uint16_t *src, int32_t cch_src,
                     uint16_t *dst, int32_t cch_dst) {
    (void)locale;
    if (!src) { k32_set_err(87U); return 0; }
    int32_t len = cch_src;
    int32_t incl_nul = 0;
    if (len < 0) {
        len = 0;
        while (src[len]) len++;
        len++;
        incl_nul = 1;
    }
    if (cch_dst == 0) return len;
    if (!dst || cch_dst < len) { k32_set_err(122U); return 0; }
    int32_t to_lower = (flags & 0x00000100U) != 0U; /* LCMAP_LOWERCASE */
    int32_t to_upper = (flags & 0x00000200U) != 0U; /* LCMAP_UPPERCASE */
    for (int32_t i = 0; i < len; ++i) {
        uint16_t ch = src[i];
        if (to_lower) ch = k32_wlower(ch);
        else if (to_upper) ch = k32_wupper(ch);
        dst[i] = ch;
    }
    (void)incl_nul;
    return len;
}


/* ============================================================================
 * Milestone 66 (v0.5.3): IOCP, Overlapped I/O, and CancelSynchronousIo
 * ============================================================================ */

__attribute__((ms_abi))
void *CreateIoCompletionPort(void *FileHandle, void *ExistingCompletionPort,
                             uint64_t CompletionKey, uint32_t NumberOfConcurrentThreads) {
    K32_M66_IOCP_CREATE_REQ req;
    req.FileHandle = (uint64_t)(uintptr_t)FileHandle;
    req.ExistingPort = (uint64_t)(uintptr_t)ExistingCompletionPort;
    req.CompletionKey = CompletionKey;
    req.MaxConcurrent = NumberOfConcurrentThreads;
    req.Pad = 0U;
    req.OutPortHandle = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_M66_IOCP_CREATE,
                                        (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
    if (st < 0 || req.OutPortHandle == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)req.OutPortHandle;
}

__attribute__((ms_abi))
int32_t PostQueuedCompletionStatus(void *CompletionPort, uint32_t dwNumberOfBytesTransferred,
                                   uint64_t dwCompletionKey, void *lpOverlapped) {
    K32_M66_IOCP_POST_REQ req;
    req.PortHandle = (uint64_t)(uintptr_t)CompletionPort;
    req.CompletionKey = dwCompletionKey;
    req.OverlappedPtr = (uint64_t)(uintptr_t)lpOverlapped;
    req.BytesTransferred = dwNumberOfBytesTransferred;
    req.Flags = 0U;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_M66_IOCP_POST,
                                        (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t GetQueuedCompletionStatusEx(void *CompletionPort, void *lpCompletionPortEntries,
                                    uint32_t ulCount, uint32_t *ulNumEntriesRemoved,
                                    uint32_t dwMilliseconds, int32_t fAlertable) {
    (void)fAlertable;
    if (!CompletionPort || !lpCompletionPortEntries || ulCount == 0U || !ulNumEntriesRemoved) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint32_t cap = (ulCount > 16U) ? 16U : ulCount;
    K32_M66_IOCP_PACKET kpkts[16];
    uint64_t start_ms = GetTickCount64();
    uint32_t tid = k32_current_tid();

    for (;;) {
        K32_M66_IOCP_DEQUEUE_REQ req;
        req.PortHandle = (uint64_t)(uintptr_t)CompletionPort;
        req.EntriesUserPtr = (uint64_t)(uintptr_t)kpkts;
        req.MaxCount = cap;
        req.TimeoutMs = dwMilliseconds;
        req.OutCount = 0U;
        req.WorkerTid = tid;
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_M66_IOCP_DEQUEUE,
                                            (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
        if (st < 0) {
            *ulNumEntriesRemoved = 0U;
            k32_set_err(ntstatus_to_win32_err(st));
            return 0;
        }
        if (req.OutCount > 0U) {
            K32_OVERLAPPED_ENTRY *out = (K32_OVERLAPPED_ENTRY *)lpCompletionPortEntries;
            for (uint32_t i = 0; i < req.OutCount; ++i) {
                out[i].lpCompletionKey = kpkts[i].CompletionKey;
                out[i].lpOverlapped = (K32_OVERLAPPED *)(uintptr_t)kpkts[i].OverlappedPtr;
                out[i].Internal = (uint64_t)kpkts[i].Status;
                out[i].dwNumberOfBytesTransferred = kpkts[i].BytesTransferred;
                out[i].Pad = 0U;
            }
            *ulNumEntriesRemoved = req.OutCount;
            k32_set_err(ERROR_SUCCESS);
            return 1;
        }
        if (dwMilliseconds == 0U) {
            *ulNumEntriesRemoved = 0U;
            k32_set_err(258U); /* WAIT_TIMEOUT */
            return 0;
        }
        if (dwMilliseconds != 0xFFFFFFFFU) {
            uint64_t now_ms = GetTickCount64();
            if (now_ms >= start_ms + (uint64_t)dwMilliseconds) {
                *ulNumEntriesRemoved = 0U;
                k32_set_err(258U); /* WAIT_TIMEOUT */
                return 0;
            }
        }
        (void)apex_syscall4(SYSCALL64_SLEEP, 1ULL, 0ULL, 0ULL, 0ULL);
    }
}

__attribute__((ms_abi))
int32_t GetQueuedCompletionStatus(void *CompletionPort, uint32_t *lpNumberOfBytesTransferred,
                                  uint64_t *lpCompletionKey, void **lpOverlapped,
                                  uint32_t dwMilliseconds) {
    if (!lpNumberOfBytesTransferred || !lpCompletionKey || !lpOverlapped) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    K32_OVERLAPPED_ENTRY entry;
    uint32_t removed = 0U;
    int32_t ok = GetQueuedCompletionStatusEx(CompletionPort, &entry, 1U, &removed, dwMilliseconds, 0);
    if (!ok || removed == 0U) {
        *lpOverlapped = NULL;
        return 0;
    }
    *lpNumberOfBytesTransferred = entry.dwNumberOfBytesTransferred;
    *lpCompletionKey = entry.lpCompletionKey;
    *lpOverlapped = (void *)entry.lpOverlapped;
    return 1;
}

__attribute__((ms_abi))
int32_t CancelSynchronousIo(void *hThread) {
    if (!hThread) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return 0;
    }
    uint32_t tid = (uint32_t)((uint64_t)(uintptr_t)hThread & 0xFFFFFFFFULL);
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_M66_CANCEL_SYNC_IO, (uint64_t)tid, 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        k32_set_err(ntstatus_to_win32_err(st));
        return 0;
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t GetOverlappedResult(void *hFile, void *lpOverlapped,
                            uint32_t *lpNumberOfBytesTransferred, int32_t bWait) {
    (void)hFile;
    (void)bWait;
    if (!lpOverlapped || !lpNumberOfBytesTransferred) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    K32_OVERLAPPED *ov = (K32_OVERLAPPED *)lpOverlapped;
    *lpNumberOfBytesTransferred = (uint32_t)ov->InternalHigh;
    k32_set_err(ERROR_SUCCESS);
    return 1;
}
