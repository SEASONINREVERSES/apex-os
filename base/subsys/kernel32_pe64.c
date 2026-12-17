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
#define MEM_RELEASE                  0x00008000U

#define PAGE_READONLY                0x02U
#define PAGE_READWRITE               0x04U
#define PAGE_EXECUTE_READ            0x20U
#define PAGE_EXECUTE_READWRITE       0x40U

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
#define K32_DEFAULT_HEAP_SIZE        (256U * 1024U)
#define K32_MAX_HEAP_SIZE            (1024U * 1024U)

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

typedef struct _K32_HEAP_HEADER {
    uint32_t          Magic;
    uint32_t          IsProcessHeap;
    volatile uint32_t Lock;
    uint32_t          Pad;
    uint64_t          TotalSize;
    K32_HEAP_BLOCK   *Head;
} K32_HEAP_HEADER;

typedef struct _K32_CRIT_SEC {
    volatile uint32_t Lock;
    uint32_t          OwnerTid;
    uint32_t          RecursionCount;
    uint32_t          Reserved[7];
} K32_CRIT_SEC;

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
    switch (flProtect) {
        case PAGE_READONLY:
            *out_pte = PAGE64_USER | PAGE64_NX;
            return 1;
        case PAGE_READWRITE:
            *out_pte = PAGE64_USER | PAGE64_RW | PAGE64_NX;
            return 1;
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
 * Milestone 12: Virtual Memory APIs (VirtualAlloc / VirtualFree / VirtualProtect)
 * ========================================================================= */
__attribute__((ms_abi))
void *VirtualAlloc(void *lpAddress, size_t dwSize, uint32_t flAllocationType, uint32_t flProtect) {
    if (dwSize == 0 || dwSize > (16U * 1024U * 1024U)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if ((flAllocationType & (MEM_COMMIT | MEM_RESERVE)) == 0U ||
        (flAllocationType & ~(MEM_COMMIT | MEM_RESERVE)) != 0U) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    uint64_t pte_flags = 0ULL;
    if (!win32_prot_to_pte(flProtect, &pte_flags)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    K32_PROC_STATE *st_tbl = k32_get_state();
    k32_spin_lock(&st_tbl->VmLock);
    uint32_t free_slot = K32_MAX_VM_REGIONS;
    for (uint32_t i = 0; i < K32_MAX_VM_REGIONS; ++i) {
        if (st_tbl->VmRegions[i].Base == 0ULL) {
            free_slot = i;
            break;
        }
    }
    if (free_slot == K32_MAX_VM_REGIONS) {
        k32_spin_unlock(&st_tbl->VmLock);
        k32_set_err(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    uint64_t aligned_sz = ((uint64_t)dwSize + 4095ULL) & ~4095ULL;
    uint64_t base = 0ULL;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_ALLOC_VM_EX,
                                        (uint64_t)(uintptr_t)lpAddress,
                                        aligned_sz,
                                        pte_flags,
                                        (uint64_t)(uintptr_t)&base);
    if (st < 0 || base == 0ULL) {
        k32_spin_unlock(&st_tbl->VmLock);
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }

    st_tbl->VmRegions[free_slot].Base = base;
    st_tbl->VmRegions[free_slot].Size = aligned_sz;
    k32_spin_unlock(&st_tbl->VmLock);
    k32_set_err(ERROR_SUCCESS);
    return (void *)(uintptr_t)base;
}

__attribute__((ms_abi))
int32_t VirtualFree(void *lpAddress, size_t dwSize, uint32_t dwFreeType) {
    if (!lpAddress || dwFreeType != MEM_RELEASE || dwSize != 0) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint64_t base = (uint64_t)(uintptr_t)lpAddress;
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
    k32_set_err(ERROR_INVALID_PARAMETER);
    return 0;
}

__attribute__((ms_abi))
int32_t VirtualProtect(void *lpAddress, size_t dwSize, uint32_t flNewProtect, uint32_t *lpflOldProtect) {
    if (!lpAddress || dwSize == 0 || !lpflOldProtect) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint64_t new_pte = 0ULL;
    if (!win32_prot_to_pte(flNewProtect, &new_pte)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint64_t old_pte = 0ULL;
    int32_t qst = (int32_t)apex_syscall4(SYSCALL64_QUERY_VM_PROT,
                                         (uint64_t)(uintptr_t)lpAddress,
                                         (uint64_t)(uintptr_t)&old_pte, 0, 0);
    if (qst < 0) {
        k32_set_err(ntstatus_to_win32_err(qst));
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
 * Milestone 12: Win32 Process Heap APIs (GetProcessHeap / HeapCreate / HeapAlloc / HeapReAlloc / HeapFree / HeapDestroy)
 * ========================================================================= */
static void *k32_init_heap_arena(size_t arena_size, uint32_t is_proc_heap) {
    if (arena_size < 65536U) arena_size = 65536U;
    if (arena_size > K32_MAX_HEAP_SIZE) arena_size = K32_MAX_HEAP_SIZE;
    void *mem = VirtualAlloc(NULL, arena_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem) return NULL;
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)mem;
    hdr->Magic         = K32_HEAP_MAGIC;
    hdr->IsProcessHeap = is_proc_heap;
    hdr->Lock          = 0U;
    hdr->Pad           = 0U;
    hdr->TotalSize     = (uint64_t)((arena_size + 4095U) & ~4095U);
    K32_HEAP_BLOCK *first = (K32_HEAP_BLOCK *)((uint8_t *)mem + sizeof(K32_HEAP_HEADER));
    first->Magic = K32_BLK_MAGIC;
    first->InUse = 0U;
    first->Size  = hdr->TotalSize - sizeof(K32_HEAP_HEADER) - sizeof(K32_HEAP_BLOCK);
    first->Next  = NULL;
    hdr->Head    = first;
    return mem;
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
        void *h = k32_init_heap_arena(K32_DEFAULT_HEAP_SIZE, 1U);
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
    size_t sz = (dwMaximumSize > 0) ? dwMaximumSize : ((dwInitialSize > 0) ? dwInitialSize : 65536U);
    if (sz > K32_MAX_HEAP_SIZE) {
        k32_set_err(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    return k32_init_heap_arena(sz, 0U);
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
    hdr->Magic = 0U;
    k32_spin_unlock(&hdr->Lock);
    return VirtualFree(hHeap, 0, MEM_RELEASE);
}

static void *k32_heap_alloc_locked(K32_HEAP_HEADER *hdr, uint32_t dwFlags, size_t dwBytes, uint32_t *out_err) {
    if (dwBytes > K32_MAX_HEAP_SIZE) {
        *out_err = ERROR_NOT_ENOUGH_MEMORY;
        return NULL;
    }
    uint64_t need = (dwBytes == 0) ? 16ULL : (((uint64_t)dwBytes + 15ULL) & ~15ULL);
    K32_HEAP_BLOCK *cur = hdr->Head;
    while (cur) {
        if (cur->Magic != K32_BLK_MAGIC) {
            *out_err = ERROR_INVALID_HANDLE;
            return NULL;
        }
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
            *out_err = ERROR_SUCCESS;
            return payload;
        }
        cur = cur->Next;
    }
    *out_err = ERROR_NOT_ENOUGH_MEMORY;
    return NULL;
}

static int32_t k32_heap_free_locked(K32_HEAP_HEADER *hdr, void *lpMem, uint32_t *out_err) {
    if (!lpMem) {
        *out_err = ERROR_SUCCESS;
        return 1;
    }
    uint64_t arena_lo = (uint64_t)(uintptr_t)hdr + sizeof(K32_HEAP_HEADER) + sizeof(K32_HEAP_BLOCK);
    uint64_t arena_hi = (uint64_t)(uintptr_t)hdr + hdr->TotalSize;
    uint64_t p = (uint64_t)(uintptr_t)lpMem;
    if (p < arena_lo || p >= arena_hi) {
        *out_err = ERROR_INVALID_PARAMETER;
        return 0;
    }
    K32_HEAP_BLOCK *blk = (K32_HEAP_BLOCK *)((uint8_t *)lpMem - sizeof(K32_HEAP_BLOCK));
    if (blk->Magic != K32_BLK_MAGIC || !blk->InUse) {
        *out_err = ERROR_INVALID_PARAMETER;
        return 0;
    }
    blk->InUse = 0U;
    K32_HEAP_BLOCK *cur = hdr->Head;
    while (cur && cur->Next) {
        if (!cur->InUse && !cur->Next->InUse) {
            cur->Size += sizeof(K32_HEAP_BLOCK) + cur->Next->Size;
            cur->Next  = cur->Next->Next;
        } else {
            cur = cur->Next;
        }
    }
    *out_err = ERROR_SUCCESS;
    return 1;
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
void *HeapReAlloc(void *hHeap, uint32_t dwFlags, void *lpMem, size_t dwBytes) {
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)hHeap;
    if (!hdr || hdr->Magic != K32_HEAP_MAGIC) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return NULL;
    }
    if (!lpMem) return HeapAlloc(hHeap, dwFlags, dwBytes);
    k32_spin_lock(&hdr->Lock);
    if (hdr->Magic != K32_HEAP_MAGIC) {
        k32_spin_unlock(&hdr->Lock);
        k32_set_err(ERROR_INVALID_HANDLE);
        return NULL;
    }
    K32_HEAP_BLOCK *old_blk = (K32_HEAP_BLOCK *)((uint8_t *)lpMem - sizeof(K32_HEAP_BLOCK));
    if (old_blk->Magic != K32_BLK_MAGIC || !old_blk->InUse) {
        k32_spin_unlock(&hdr->Lock);
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    uint64_t old_sz = old_blk->Size;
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

__attribute__((ms_abi))
int32_t ReadFile(void *hFile, void *lpBuffer, uint32_t nNumberOfBytesToRead,
                 uint32_t *lpNumberOfBytesRead, void *lpOverlapped) {
    (void)lpOverlapped;
    if (!lpNumberOfBytesRead || (nNumberOfBytesToRead > 0U && !lpBuffer)) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    for (;;) {
        uint32_t got = 0U;
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_READ_FILE,
                                            (uint64_t)(uintptr_t)hFile,
                                            (uint64_t)(uintptr_t)lpBuffer,
                                            (uint64_t)nNumberOfBytesToRead,
                                            (uint64_t)(uintptr_t)&got);
        if (st == STATUS_PENDING) {
            k32_pending_backoff();
            continue;
        }
        if (st < 0) {
            *lpNumberOfBytesRead = 0U;
            k32_set_err(ntstatus_to_win32_err(st));
            return 0;
        }
        *lpNumberOfBytesRead = got;
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
}

__attribute__((ms_abi))
int32_t WriteFile(void *hFile, const void *lpBuffer, uint32_t nNumberOfBytesToWrite,
                  uint32_t *lpNumberOfBytesWritten, void *lpOverlapped) {
    (void)lpOverlapped;
    uint64_t h = (uint64_t)(uintptr_t)hFile;
    if (h == 0xFFFFFFF5ULL || h == 0xFFFFFFF4ULL || h == 1ULL || h == 2ULL) {
        return WriteConsoleA(h, (const char *)lpBuffer, nNumberOfBytesToWrite, lpNumberOfBytesWritten, NULL);
    }
    if (nNumberOfBytesToWrite > 0U && !lpBuffer) {
        if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = 0U;
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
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
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
int32_t CloseHandle(void *hObject) {
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_CLOSE_HANDLE,
                                        (uint64_t)(uintptr_t)hObject, 0, 0, 0);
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
void EnterCriticalSection(void *lpCriticalSection) {
    K32_CRIT_SEC *cs = (K32_CRIT_SEC *)lpCriticalSection;
    if (!cs) return;
    uint32_t tid = k32_current_tid();
    if (cs->Lock != 0U && cs->OwnerTid == tid) {
        cs->RecursionCount++;
        return;
    }
    k32_spin_lock(&cs->Lock);
    cs->OwnerTid = tid;
    cs->RecursionCount = 1U;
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
    k32_spin_unlock(&cs->Lock);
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
    mbi->BaseAddress       = base;
    mbi->AllocationBase    = base;
    mbi->AllocationProtect = prot;
    mbi->PartitionId       = 0U;
    mbi->RegionSize        = 4096ULL;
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
static uint64_t g_tls_slots[64];
static uint32_t g_tls_next = 1U;

__attribute__((ms_abi))
uint32_t TlsAlloc(void) {
    if (g_tls_next >= 64U) return 0xFFFFFFFFU;
    uint32_t idx = g_tls_next++;
    g_tls_slots[idx] = 0ULL;
    return idx;
}

__attribute__((ms_abi))
int32_t TlsFree(uint32_t idx) {
    if (idx < 64U) { g_tls_slots[idx] = 0ULL; return 1; }
    return 0;
}

__attribute__((ms_abi))
int32_t TlsSetValue(uint32_t idx, void *val) {
    if (idx >= 64U) return 0;
    g_tls_slots[idx] = (uint64_t)(uintptr_t)val;
    return 1;
}

__attribute__((ms_abi))
void *GetModuleHandleW(const uint16_t *name) {
    if (!name) return (void *)(uintptr_t)0x0000000140000000ULL;
    return NULL;
}

__attribute__((ms_abi))
uint32_t GetModuleFileNameA(void *hmod, char *buf, uint32_t nsize) {
    (void)hmod;
    const char *s = "\\APEX\\APP.EXE";
    uint32_t i = 0;
    if (!buf || nsize == 0U) return 0U;
    while (s[i] && i + 1U < nsize) { buf[i] = s[i]; i++; }
    buf[i] = '\0';
    return i;
}

__attribute__((ms_abi))
uint32_t GetModuleFileNameW(void *hmod, uint16_t *buf, uint32_t nsize) {
    (void)hmod;
    const char *s = "\\APEX\\APP.EXE";
    uint32_t i = 0;
    if (!buf || nsize == 0U) return 0U;
    while (s[i] && i + 1U < nsize) { buf[i] = (uint16_t)(uint8_t)s[i]; i++; }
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
