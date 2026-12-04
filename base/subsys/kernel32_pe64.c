/*
 * Auberon-OS — Deployable Ring 3 PE32+ KERNEL32.DLL (Milestone 12)
 * Implements Win32 x64 (MS ABI: RCX, RDX, R8, R9) exported functions
 * backed by TEB64 (GS:[0x68]), PEB64 (GS:[0x60]), and Auberon amd64 SYSCALLs.
 *
 * NOTE: KERNEL32.DLL is packaged as pure RX .text + RO .edata (zero writable
 * static globals). Per-process VM tracking and default heap state live inside
 * the process's already-mapped RW+NX PEB64 page (GS:[0x60]).
 */
#include <stdint.h>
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
    uint32_t     Initialized;
    uint32_t     Pad;
    K32_VM_ENTRY VmRegions[K32_MAX_VM_REGIONS];
} K32_PROC_STATE;

typedef struct _K32_HEAP_BLOCK {
    uint32_t Magic;
    uint32_t InUse;
    uint64_t Size;
    struct _K32_HEAP_BLOCK *Next;
} K32_HEAP_BLOCK;

typedef struct _K32_HEAP_HEADER {
    uint32_t        Magic;
    uint32_t        IsProcessHeap;
    uint64_t        TotalSize;
    K32_HEAP_BLOCK *Head;
} K32_HEAP_HEADER;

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

__attribute__((ms_abi))
int32_t WriteConsoleA(uint64_t handle, const char *buf, uint32_t len, uint32_t *written, void *reserved) {
    (void)handle; (void)reserved;
    if (!buf && len > 0U) {
        if (written) *written = 0U;
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    uint32_t total = 0U;
    while (total < len) {
        uint32_t chunk = len - total;
        if (chunk > 4096U) chunk = 4096U;
        int32_t st = (int32_t)apex_syscall4(SYSCALL64_WRITE_CONSOLE,
                                   (uint64_t)(uintptr_t)(buf + total),
                                   (uint64_t)chunk, 0, 0);
        if (st < 0) {
            if (written) *written = total;
            k32_set_err(ERROR_NOACCESS);
            return 0;
        }
        total += chunk;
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
    uint32_t free_slot = K32_MAX_VM_REGIONS;
    for (uint32_t i = 0; i < K32_MAX_VM_REGIONS; ++i) {
        if (st_tbl->VmRegions[i].Base == 0ULL) {
            free_slot = i;
            break;
        }
    }
    if (free_slot == K32_MAX_VM_REGIONS) {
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
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }

    st_tbl->VmRegions[free_slot].Base = base;
    st_tbl->VmRegions[free_slot].Size = aligned_sz;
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
    for (uint32_t i = 0; i < K32_MAX_VM_REGIONS; ++i) {
        if (st_tbl->VmRegions[i].Base == base && st_tbl->VmRegions[i].Size > 0ULL) {
            uint64_t sz = st_tbl->VmRegions[i].Size;
            int32_t st = (int32_t)apex_syscall4(SYSCALL64_FREE_VM, base, sz, 0, 0);
            if (st < 0) {
                k32_set_err(ntstatus_to_win32_err(st));
                return 0;
            }
            st_tbl->VmRegions[i].Base = 0ULL;
            st_tbl->VmRegions[i].Size = 0ULL;
            k32_set_err(ERROR_SUCCESS);
            return 1;
        }
    }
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
    uint64_t *peb_heap = (uint64_t *)(k32_get_peb() + 0x30U);
    if (*peb_heap != 0ULL) {
        k32_set_err(ERROR_SUCCESS);
        return (void *)(uintptr_t)(*peb_heap);
    }
    void *h = k32_init_heap_arena(K32_DEFAULT_HEAP_SIZE, 1U);
    if (!h) return NULL;
    *peb_heap = (uint64_t)(uintptr_t)h;
    k32_set_err(ERROR_SUCCESS);
    return h;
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
    hdr->Magic = 0U;
    return VirtualFree(hHeap, 0, MEM_RELEASE);
}

__attribute__((ms_abi))
void *HeapAlloc(void *hHeap, uint32_t dwFlags, size_t dwBytes) {
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)hHeap;
    if (!hdr || hdr->Magic != K32_HEAP_MAGIC) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return NULL;
    }
    if (dwBytes > K32_MAX_HEAP_SIZE) {
        k32_set_err(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    uint64_t need = (dwBytes == 0) ? 16ULL : (((uint64_t)dwBytes + 15ULL) & ~15ULL);
    K32_HEAP_BLOCK *cur = hdr->Head;
    while (cur) {
        if (cur->Magic != K32_BLK_MAGIC) {
            k32_set_err(ERROR_INVALID_HANDLE);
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
            k32_set_err(ERROR_SUCCESS);
            return payload;
        }
        cur = cur->Next;
    }
    k32_set_err(ERROR_NOT_ENOUGH_MEMORY);
    return NULL;
}

__attribute__((ms_abi))
int32_t HeapFree(void *hHeap, uint32_t dwFlags, void *lpMem) {
    (void)dwFlags;
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)hHeap;
    if (!hdr || hdr->Magic != K32_HEAP_MAGIC) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return 0;
    }
    if (!lpMem) {
        k32_set_err(ERROR_SUCCESS);
        return 1;
    }
    uint64_t arena_lo = (uint64_t)(uintptr_t)hdr + sizeof(K32_HEAP_HEADER) + sizeof(K32_HEAP_BLOCK);
    uint64_t arena_hi = (uint64_t)(uintptr_t)hdr + hdr->TotalSize;
    uint64_t p = (uint64_t)(uintptr_t)lpMem;
    if (p < arena_lo || p >= arena_hi) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    K32_HEAP_BLOCK *blk = (K32_HEAP_BLOCK *)((uint8_t *)lpMem - sizeof(K32_HEAP_BLOCK));
    if (blk->Magic != K32_BLK_MAGIC || !blk->InUse) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    blk->InUse = 0U;
    /* Coalesce adjacent free blocks */
    K32_HEAP_BLOCK *cur = hdr->Head;
    while (cur && cur->Next) {
        if (!cur->InUse && !cur->Next->InUse) {
            cur->Size += sizeof(K32_HEAP_BLOCK) + cur->Next->Size;
            cur->Next  = cur->Next->Next;
        } else {
            cur = cur->Next;
        }
    }
    k32_set_err(ERROR_SUCCESS);
    return 1;
}

__attribute__((ms_abi))
void *HeapReAlloc(void *hHeap, uint32_t dwFlags, void *lpMem, size_t dwBytes) {
    K32_HEAP_HEADER *hdr = (K32_HEAP_HEADER *)hHeap;
    if (!hdr || hdr->Magic != K32_HEAP_MAGIC) {
        k32_set_err(ERROR_INVALID_HANDLE);
        return NULL;
    }
    if (!lpMem) return HeapAlloc(hHeap, dwFlags, dwBytes);
    K32_HEAP_BLOCK *old_blk = (K32_HEAP_BLOCK *)((uint8_t *)lpMem - sizeof(K32_HEAP_BLOCK));
    if (old_blk->Magic != K32_BLK_MAGIC || !old_blk->InUse) {
        k32_set_err(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    uint64_t old_sz = old_blk->Size;
    void *new_mem = HeapAlloc(hHeap, dwFlags, dwBytes);
    if (!new_mem) return NULL;
    uint64_t copy_sz = ((uint64_t)dwBytes < old_sz) ? (uint64_t)dwBytes : old_sz;
    uint8_t *dst = (uint8_t *)new_mem;
    const uint8_t *src = (const uint8_t *)lpMem;
    for (uint64_t i = 0; i < copy_sz; ++i) dst[i] = src[i];
    HeapFree(hHeap, 0U, lpMem);
    k32_set_err(ERROR_SUCCESS);
    return new_mem;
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
    info.ImageBase = 0ULL; info.EntryPoint = 0ULL; info.SizeOfImage = 0U; info.NeedsDllMain = 0U;
    int32_t st = (int32_t)apex_syscall4(SYSCALL64_LDR_LOAD_DLL,
                                        (uint64_t)(uintptr_t)lpLibFileName,
                                        (uint64_t)(uintptr_t)&info, 0, 0);
    if (st < 0 || info.ImageBase == 0ULL) {
        k32_set_err(ntstatus_to_win32_err(st));
        return NULL;
    }

    if (info.NeedsDllMain && info.EntryPoint != 0ULL) {
        /* Execute DllMain(DLL_PROCESS_ATTACH) in Ring 3 completely outside kernel locks */
        K32_DLLMAIN_FN entry = (K32_DLLMAIN_FN)(uintptr_t)info.EntryPoint;
        int32_t ok = entry((void *)(uintptr_t)info.ImageBase, 1U, NULL);
        int32_t fin_st = (int32_t)apex_syscall4(SYSCALL64_LDR_FINISH_LOAD,
                                                info.ImageBase,
                                                (ok != 0) ? 1ULL : 0ULL, 0, 0);
        if (ok == 0 || fin_st < 0) {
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
    k32_set_err(ERROR_MOD_NOT_FOUND);
    return NULL;
}
