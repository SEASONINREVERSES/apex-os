#ifndef APEX_MM_H
#define APEX_MM_H

#include "apex_types.h"

/* x86 Hardware PTE/PDE Flags */
#define PTE_PRESENT     0x00000001U
#define PTE_WRITABLE    0x00000002U
#define PTE_USER        0x00000004U
#define PTE_PAE_NX      0x8000000000000000ULL
#define PAE_ADDR_MASK   0x000FFFFFFFFFF000ULL

/* Virtual Memory Protection Flags */
#define PAGE_NOACCESS          0x01U
#define PAGE_READONLY          0x02U
#define PAGE_READWRITE         0x04U
#define PAGE_WRITECOPY         0x08U
#define PAGE_EXECUTE           0x10U
#define PAGE_EXECUTE_READ      0x20U
#define PAGE_EXECUTE_READWRITE 0x40U

/* Allocation Types */
#define MEM_COMMIT             0x00001000U
#define MEM_RESERVE            0x00002000U
#define MEM_RELEASE            0x00008000U

/* Section Attributes */
#define SEC_IMAGE              0x01000000U
#define SEC_COMMIT             0x08000000U

/* Direct physical mapping window established by boot.S (16 MiB) */
#define MM_DIRECT_MAP_LIMIT    (16U * 1024U * 1024U)

static inline PVOID MmPhysToVirt(ULONG phys_addr) {
    return (PVOID)(uintptr_t)(KERNEL_VA_BASE + phys_addr);
}

static inline ULONG MmVirtToPhysDirect(PVOID virt_addr) {
    return (ULONG)(uintptr_t)virt_addr - KERNEL_VA_BASE;
}

/* Virtual Address Descriptor (Contract Section 13.6) */
typedef struct _MMVAD {
    LIST_ENTRY ListEntry;
    ULONG      StartingVpn;
    ULONG      EndingVpn;
    ULONG      Protection;
    ULONG      Flags;
    PVOID      SectionObject;
} MMVAD, *PMMVAD;

/* Section Object */
typedef struct _SECTION_OBJECT {
    ULONG  SizeOfSection;
    ULONG  Attributes;
    ULONG  Protection;
    ULONG  BasePhysPfn;
    ULONG  PageCount;
} SECTION_OBJECT, *PSECTION_OBJECT;

void     MmInitializeVirtualMemory(void);
NTSTATUS MmMapPage(ULONG virt_addr, ULONG phys_addr, ULONG pte_flags);
void     MmUnmapPage(ULONG virt_addr);
ULONG    MmQueryPhysicalAddress(ULONG virt_addr);
ULONG    MmQueryPteFlags(ULONG virt_addr);
uint64_t MmQueryPteFlags64(ULONG virt_addr);
BOOLEAN  MmIsPaeEnabled(void);
BOOLEAN  MmIsPaeNxEnabled(void);

/* Per-process VAD & Virtual Memory APIs */
void     MmInitializeVadList(PLIST_ENTRY vad_head);
void     MmCleanupVadList(PLIST_ENTRY vad_head);
NTSTATUS MmAllocateVirtualMemory(PLIST_ENTRY vad_head,
                                 ULONG *base_address,
                                 SIZE_T *region_size,
                                 ULONG allocation_type,
                                 ULONG protect);
NTSTATUS MmFreeVirtualMemory(PLIST_ENTRY vad_head, ULONG base_address);
NTSTATUS MmProtectVirtualMemory(PLIST_ENTRY vad_head,
                                ULONG base_address,
                                SIZE_T region_size,
                                ULONG new_protect);
NTSTATUS MmCreateSectionObject(SIZE_T max_size,
                               ULONG protect,
                               ULONG attributes,
                               PSECTION_OBJECT *out_section);
NTSTATUS MmMapViewOfSection(PSECTION_OBJECT section,
                            PLIST_ENTRY vad_head,
                            ULONG *base_address,
                            ULONG protect);
void     MmDumpVadList(PLIST_ENTRY vad_head);

/* Phase 13D: Guarded Page Allocations (trailing non-present guard page) */
PVOID    MmAllocateGuarded(SIZE_T size);
void     MmFreeGuarded(PVOID ptr);

#endif /* APEX_MM_H */
