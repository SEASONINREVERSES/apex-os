/* ============================================================================
 * Apex OS Milestone 65 (v0.5.3 NT Fundamentals — WO-M65)
 * Per-Process VAD, Demand-Zero VirtualAlloc, Guard-Page Stacks,
 * 4-State PFN Lists, Commit Charge vs. Working Set/Private Bytes,
 * 4-Byte ASCII Pool Tagging, and Kernel Section Objects.
 * ============================================================================ */
#ifndef APEX_MM65_H
#define APEX_MM65_H

#include "apex_types.h"

/* NTSTATUS codes for M65 Memory Manager */
#ifndef STATUS_GUARD_PAGE_VIOLATION
#define STATUS_GUARD_PAGE_VIOLATION     ((NTSTATUS)0x80000001L)
#endif
#ifndef STATUS_STACK_OVERFLOW
#define STATUS_STACK_OVERFLOW           ((NTSTATUS)0xC00000FDL)
#endif
#ifndef STATUS_COMMITMENT_LIMIT
#define STATUS_COMMITMENT_LIMIT         ((NTSTATUS)0xC000012DL)
#endif
#ifndef STATUS_CONFLICTING_ADDRESSES
#define STATUS_CONFLICTING_ADDRESSES    ((NTSTATUS)0xC0000018L)
#endif
#ifndef STATUS_SECTION_PROTECTION
#define STATUS_SECTION_PROTECTION       ((NTSTATUS)0xC000004EL)
#endif

/* Win32 Virtual Memory Allocation / Free / Protection / Type constants */
#define MM65_MEM_COMMIT                 0x00001000U
#define MM65_MEM_RESERVE                0x00002000U
#define MM65_MEM_DECOMMIT               0x00004000U
#define MM65_MEM_RELEASE                0x00008000U
#define MM65_MEM_FREE                   0x00010000U

#define MM65_MEM_PRIVATE                0x00020000U
#define MM65_MEM_MAPPED                 0x00040000U
#define MM65_MEM_IMAGE                  0x01000000U

#define MM65_PAGE_NOACCESS              0x00000001U
#define MM65_PAGE_READONLY              0x00000002U
#define MM65_PAGE_READWRITE             0x00000004U
#define MM65_PAGE_WRITECOPY             0x00000008U
#define MM65_PAGE_EXECUTE               0x00000010U
#define MM65_PAGE_EXECUTE_READ          0x00000020U
#define MM65_PAGE_EXECUTE_READWRITE     0x00000040U
#define MM65_PAGE_GUARD                 0x00000100U

/* Win32 Section / FileMapping access & attributes */
#define MM65_SEC_FILE                   0x00800000U
#define MM65_SEC_IMAGE                  0x01000000U
#define MM65_SEC_COMMIT                 0x08000000U

#define MM65_FILE_MAP_COPY              0x00000001U
#define MM65_FILE_MAP_WRITE             0x00000002U
#define MM65_FILE_MAP_READ              0x00000004U
#define MM65_FILE_MAP_ALL_ACCESS        0x000F001FU

/* VAD internal flags */
#define MM65_VAD_FLAG_STACK             0x00000001U
#define MM65_VAD_FLAG_COW               0x00000002U

/* 64 KiB Null-Guard floor and user VA arena bounds */
#define MM65_NULL_GUARD_LIMIT           0x0000000000010000ULL
#define MM65_USER_VA_MAX                0x00007FFFFFFF0000ULL
#define MM65_AUTO_VA_MIN                0x0000000200000000ULL
#define MM65_AUTO_VA_MAX                0x0000000400000000ULL
#define MM65_MAX_ALLOC_SIZE             (256ULL * 1024ULL * 1024ULL)

/* Section handle namespace (distinct from file/pipe/sync handles) */
#define MM65_SECTION_HANDLE_BASE        0x00006000ULL
#define MM65_MAX_SECTIONS               32U
#define MM65_SECTION_NAME_LEN           64U
#define MM65_SECTION_PATH_LEN           128U

/* FlushImageSection types (NT MMFLUSH_TYPE) */
#define MM65_FLUSH_FOR_DELETE           0U
#define MM65_FLUSH_FOR_WRITE            1U

/* 4-State PFN Database Statistics */
typedef struct _APEX_MM_PFN_STATS {
    uint64_t TotalPages;
    uint64_t FreePages;
    uint64_t ZeroedPages;
    uint64_t ActivePages;
    uint64_t StandbyPages;
    uint64_t AllocatedTotal;
    uint64_t FreedTotal;
    uint64_t StandbyReclaimed;
    uint64_t CommitChargePages;
    uint64_t CommitLimitPages;
    uint64_t ProcessWorkingSetPages;
    uint64_t ProcessPrivatePages;
    uint64_t DemandZeroFaults;
    uint64_t GuardPageFaults;
    uint64_t CowFaults;
    uint64_t ActiveVads;
    uint64_t ActiveSections;
} APEX_MM_PFN_STATS;

/* Syscall ABI structs (Ring 3 <-> Ring 0) */
typedef struct _APEX_MM_VAD_ALLOC_REQ {
    uint64_t BaseAddress;     /* IN: preferred VA or 0; OUT: allocated VA */
    uint64_t Size;            /* IN: requested size; OUT: aligned size */
    uint32_t AllocationType;  /* MEM_RESERVE | MEM_COMMIT */
    uint32_t Protect;         /* PAGE_* (W^X enforced) */
} APEX_MM_VAD_ALLOC_REQ;

typedef struct _APEX_MM_VAD_QUERY_OUT {
    uint64_t BaseAddress;
    uint64_t AllocationBase;
    uint32_t AllocationProtect;
    uint32_t PartitionId;
    uint64_t RegionSize;
    uint32_t State;
    uint32_t Protect;
    uint32_t Type;
    uint32_t Pad;
} APEX_MM_VAD_QUERY_OUT;

typedef struct _APEX_MM_SECTION_CREATE_REQ {
    uint64_t FileHandle;      /* 0 or INVALID_HANDLE_VALUE for pagefile-backed */
    uint64_t MaxSize;         /* Section size in bytes */
    uint32_t Protect;         /* PAGE_READONLY / PAGE_READWRITE / PAGE_EXECUTE_READ */
    uint32_t Flags;           /* MM65_SEC_IMAGE / MM65_SEC_COMMIT */
    uint64_t OutHandle;       /* OUT: kernel section handle */
    char     Name[MM65_SECTION_NAME_LEN];
    char     FilePath[MM65_SECTION_PATH_LEN];
} APEX_MM_SECTION_CREATE_REQ;

typedef struct _APEX_MM_SECTION_MAP_REQ {
    uint64_t SectionHandle;
    uint64_t FileOffset;
    uint64_t ViewSize;        /* IN: 0 = full section; OUT: mapped bytes */
    uint64_t BaseAddress;     /* IN: preferred or 0; OUT: mapped VA */
    uint32_t DesiredAccess;   /* MM65_FILE_MAP_* */
    uint32_t Pad;
} APEX_MM_SECTION_MAP_REQ;

/* 4-Byte ASCII Pool Tagging Entry */
#define APEX_MAX_POOL_TAGS 64U
typedef struct _APEX_POOL_TAG_ENTRY {
    uint32_t Tag;
    char     TagStr[5];
    uint8_t  Pad[3];
    uint32_t Allocs;
    uint32_t Frees;
    uint64_t BytesInUse;
    uint64_t PeakBytes;
} APEX_POOL_TAG_ENTRY;

/* Kernel 4-state PFN APIs (implemented in vmm64.c) */
void     Mm64GetPfnStats(APEX_MM_PFN_STATS *out_stats);
uint64_t Mm64AllocZeroedPhysPage(void);
void     Mm64FreePhysPageToStandby(uint64_t phys);
uint32_t Mm64ScrubFreePages(uint32_t max_pages);
uint64_t Mm64GetTotalRamPages(void);

/* Kernel 4-byte ASCII Pool Tagging APIs (implemented in hal64_bridge.c) */
void     ExQueryPoolTagStats(APEX_POOL_TAG_ENTRY *out_entries, uint32_t max_entries, uint32_t *out_count);
void     ExDumpPoolTags(void);

/* Kernel M65 VAD, Guard-Page Stack, Demand-Zero & Section Manager APIs (mm_vad64.c) */
void     Mm65Initialize(uint64_t total_ram_pages);
void     Mm65DestroyAddressSpace(uint64_t cr3_phys);
NTSTATUS Mm65AllocVad(uint64_t cr3_phys, APEX_MM_VAD_ALLOC_REQ *req);
NTSTATUS Mm65FreeVad(uint64_t cr3_phys, uint64_t base_va, uint64_t size, uint32_t free_type);
NTSTATUS Mm65ProtectVad(uint64_t cr3_phys, uint64_t base_va, uint64_t size, uint32_t new_prot, uint32_t *out_old_prot);
NTSTATUS Mm65QueryVad(uint64_t cr3_phys, uint64_t query_va, APEX_MM_VAD_QUERY_OUT *out_mbi);
NTSTATUS Mm65RegisterGuardStack(uint64_t cr3_phys, uint64_t stack_lo, uint64_t stack_size, uint64_t initial_commit_bytes, uint64_t teb_va);
NTSTATUS Mm65UnregisterGuardStack(uint64_t cr3_phys, uint64_t stack_lo);
NTSTATUS Mm65HandlePageFault(uint64_t cr3_phys, uint64_t fault_va, uint64_t err_code, uint64_t *out_new_stack_limit, uint64_t *out_teb_va);

/* Kernel Section Object & Coherence Primitives */
NTSTATUS Mm65CreateSection(uint64_t cr3_phys, APEX_MM_SECTION_CREATE_REQ *req, const uint8_t *initial_file_data, SIZE_T initial_file_len);
NTSTATUS Mm65OpenSection(const char *name, uint64_t *out_handle);
NTSTATUS Mm65MapViewOfSection(uint64_t cr3_phys, APEX_MM_SECTION_MAP_REQ *req);
NTSTATUS Mm65UnmapViewOfSection(uint64_t cr3_phys, uint64_t base_va);
NTSTATUS Mm65WriteSectionBytes(uint64_t section_handle, uint64_t offset, const uint8_t *src, SIZE_T len);
NTSTATUS Mm65CloseSection(uint64_t section_handle);
BOOLEAN  MmFlushImageSection(const char *file_path, uint32_t flush_type);
BOOLEAN  MmCanFileBeTruncated(const char *file_path, uint64_t new_file_size);

/* Telemetry Query & Diagnostic Dump */
void     Mm65GetStats(uint64_t cr3_phys, APEX_MM_PFN_STATS *out_stats);
void     Mm65DumpStats(uint64_t cr3_phys);

#endif /* APEX_MM65_H */
