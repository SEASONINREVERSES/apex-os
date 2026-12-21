/* ============================================================================
 * Apex OS Milestone 56 — NTDLL.DLL (Ring 3 Core NT Native Runtime Exports)
 *
 * Exports:
 *   RtlGetVersion / RtlNtStatusToDosError / RtlGenRandom
 *   RtlZeroMemory / RtlFillMemory / RtlCopyMemory / RtlMoveMemory
 *   RtlInitAnsiString / RtlInitUnicodeString
 *   NtQuerySystemInformation / NtClose
 * ============================================================================ */
#include <stdint.h>

#define SYSCALL64_SYSMON_SNAPSHOT   0x2020ULL
#define SYSCALL64_CSPRNG_GEN        0x2024ULL
#define STATUS_SUCCESS              ((int32_t)0x00000000)
#define STATUS_INVALID_PARAMETER    ((int32_t)0xC000000D)
#define STATUS_INFO_LENGTH_MISMATCH ((int32_t)0xC0000004)
#define STATUS_NOT_IMPLEMENTED      ((int32_t)0xC0000002)

typedef int32_t   NTSTATUS;
typedef uint32_t  ULONG;
typedef uint32_t  DWORD;
typedef int       BOOL;
typedef uint16_t  WCHAR;
typedef void     *HANDLE;
typedef void     *HINSTANCE;

typedef struct _RTL_OSVERSIONINFOW {
    ULONG dwOSVersionInfoSize;
    ULONG dwMajorVersion;
    ULONG dwMinorVersion;
    ULONG dwBuildNumber;
    ULONG dwPlatformId;
    WCHAR szCSDVersion[128];
} RTL_OSVERSIONINFOW;

typedef struct _ANSI_STRING {
    uint16_t Length;
    uint16_t MaximumLength;
    char    *Buffer;
} ANSI_STRING;

typedef struct _UNICODE_STRING {
    uint16_t Length;
    uint16_t MaximumLength;
    WCHAR   *Buffer;
} UNICODE_STRING;

typedef struct _APEX_SYSMON_SNAPSHOT {
    uint64_t UptimeTicks;
    uint64_t TotalRamBytes;
    uint64_t ActivePfnPages;
    uint64_t PoolTotalBytes;
    uint64_t PoolUsedBytes;
    uint64_t PoolFreeBytes;
    uint32_t ActivePoolAllocs;
    uint32_t ProcessCount;
    uint32_t ThreadCount;
    uint32_t ShellExecCount;
} APEX_SYSMON_SNAPSHOT;

typedef struct _SYSTEM_BASIC_INFORMATION {
    ULONG    Reserved;
    ULONG    TimerResolution;
    ULONG    PageSize;
    ULONG    NumberOfPhysicalPages;
    ULONG    LowestPhysicalPageNumber;
    ULONG    HighestPhysicalPageNumber;
    ULONG    AllocationGranularity;
    uint64_t MinimumUserModeAddress;
    uint64_t MaximumUserModeAddress;
    uint64_t ActiveProcessorsAffinityMask;
    uint8_t  NumberOfProcessors;
} SYSTEM_BASIC_INFORMATION;

__declspec(dllimport) BOOL __stdcall CloseHandle(HANDLE hObject);

static inline uint64_t apex_syscall2(uint64_t num, uint64_t a0, uint64_t a1) {
    uint64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(num), "r"(r10), "r"(rdx)
        : "rcx", "r11", "memory"
    );
    return ret;
}

__declspec(dllexport) NTSTATUS __stdcall RtlGetVersion(RTL_OSVERSIONINFOW *lpVersionInformation) {
    if (!lpVersionInformation) return STATUS_INVALID_PARAMETER;
    lpVersionInformation->dwMajorVersion = 10U;
    lpVersionInformation->dwMinorVersion = 0U;
    lpVersionInformation->dwBuildNumber  = 19045U;
    lpVersionInformation->dwPlatformId   = 2U; /* VER_PLATFORM_WIN32_NT */
    lpVersionInformation->szCSDVersion[0] = 0U;
    return STATUS_SUCCESS;
}

__declspec(dllexport) ULONG __stdcall RtlNtStatusToDosError(NTSTATUS Status) {
    switch ((uint32_t)Status) {
        case 0x00000000U: return 0U;    /* ERROR_SUCCESS */
        case 0xC0000002U: return 120U;  /* ERROR_CALL_NOT_IMPLEMENTED */
        case 0xC0000005U: return 998U;  /* ERROR_NOACCESS */
        case 0xC0000008U: return 6U;    /* ERROR_INVALID_HANDLE */
        case 0xC000000DU: return 87U;   /* ERROR_INVALID_PARAMETER */
        case 0xC000000FU: return 2U;    /* ERROR_FILE_NOT_FOUND */
        case 0xC0000017U: return 14U;   /* ERROR_OUTOFMEMORY */
        case 0xC0000022U: return 5U;    /* ERROR_ACCESS_DENIED */
        case 0xC0000023U: return 122U;  /* ERROR_INSUFFICIENT_BUFFER */
        case 0xC0000034U: return 2U;    /* ERROR_FILE_NOT_FOUND */
        case 0xC0000035U: return 183U;  /* ERROR_ALREADY_EXISTS */
        case 0xC000003AU: return 3U;    /* ERROR_PATH_NOT_FOUND */
        case 0xC00000BBU: return 50U;   /* ERROR_NOT_SUPPORTED */
        default:          return 317U;  /* ERROR_MR_MID_NOT_FOUND */
    }
}

__declspec(dllexport) BOOL __stdcall RtlGenRandom(void *RandomBuffer, ULONG RandomBufferLength) {
    if (!RandomBuffer || RandomBufferLength == 0U) return 0;
    uint8_t *p = (uint8_t *)RandomBuffer;
    ULONG off = 0U;
    while (off < RandomBufferLength) {
        ULONG chunk = RandomBufferLength - off;
        if (chunk > 4096U) chunk = 4096U;
        if ((NTSTATUS)apex_syscall2(SYSCALL64_CSPRNG_GEN, (uint64_t)(uintptr_t)(p + off), (uint64_t)chunk) != STATUS_SUCCESS) {
            return 0;
        }
        off += chunk;
    }
    return 1;
}

__declspec(dllexport) void __stdcall RtlZeroMemory(void *dst, uint64_t len) {
    uint8_t *p = (uint8_t *)dst;
    for (uint64_t i = 0ULL; i < len; ++i) p[i] = 0U;
}

__declspec(dllexport) void __stdcall RtlFillMemory(void *dst, uint64_t len, uint8_t fill) {
    uint8_t *p = (uint8_t *)dst;
    for (uint64_t i = 0ULL; i < len; ++i) p[i] = fill;
}

__declspec(dllexport) void __stdcall RtlCopyMemory(void *dst, const void *src, uint64_t len) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint64_t i = 0ULL; i < len; ++i) d[i] = s[i];
}

__declspec(dllexport) void __stdcall RtlMoveMemory(void *dst, const void *src, uint64_t len) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s) {
        for (uint64_t i = 0ULL; i < len; ++i) d[i] = s[i];
    } else if (d > s) {
        for (uint64_t i = len; i > 0ULL; --i) d[i - 1ULL] = s[i - 1ULL];
    }
}

__declspec(dllexport) void __stdcall RtlInitAnsiString(ANSI_STRING *dst, const char *src) {
    if (!dst) return;
    if (!src) { dst->Length = 0U; dst->MaximumLength = 0U; dst->Buffer = (char *)0; return; }
    uint16_t n = 0U;
    while (src[n] && n < 32766U) n++;
    dst->Length = n;
    dst->MaximumLength = (uint16_t)(n + 1U);
    dst->Buffer = (char *)src;
}

__declspec(dllexport) void __stdcall RtlInitUnicodeString(UNICODE_STRING *dst, const WCHAR *src) {
    if (!dst) return;
    if (!src) { dst->Length = 0U; dst->MaximumLength = 0U; dst->Buffer = (WCHAR *)0; return; }
    uint16_t n = 0U;
    while (src[n] && n < 16380U) n++;
    dst->Length = (uint16_t)(n * 2U);
    dst->MaximumLength = (uint16_t)((n + 1U) * 2U);
    dst->Buffer = (WCHAR *)src;
}

__declspec(dllexport) NTSTATUS __stdcall NtQuerySystemInformation(
    ULONG SystemInformationClass, void *SystemInformation, ULONG SystemInformationLength, ULONG *ReturnLength) {
    if (SystemInformationClass == 0U) { /* SystemBasicInformation */
        if (ReturnLength) *ReturnLength = (ULONG)sizeof(SYSTEM_BASIC_INFORMATION);
        if (!SystemInformation || SystemInformationLength < sizeof(SYSTEM_BASIC_INFORMATION)) {
            return STATUS_INFO_LENGTH_MISMATCH;
        }
        APEX_SYSMON_SNAPSHOT snap;
        RtlZeroMemory(&snap, sizeof(snap));
        (void)apex_syscall2(SYSCALL64_SYSMON_SNAPSHOT, (uint64_t)(uintptr_t)&snap, 0ULL);

        SYSTEM_BASIC_INFORMATION *sbi = (SYSTEM_BASIC_INFORMATION *)SystemInformation;
        RtlZeroMemory(sbi, sizeof(*sbi));
        sbi->TimerResolution = 156250U;
        sbi->PageSize = 4096U;
        sbi->NumberOfPhysicalPages = (ULONG)(snap.TotalRamBytes / 4096ULL);
        sbi->HighestPhysicalPageNumber = sbi->NumberOfPhysicalPages;
        sbi->AllocationGranularity = 65536U;
        sbi->MinimumUserModeAddress = 0x00010000ULL;
        sbi->MaximumUserModeAddress = 0x00007FFFFFFEFFFFULL;
        sbi->ActiveProcessorsAffinityMask = 1ULL;
        sbi->NumberOfProcessors = 1U;
        return STATUS_SUCCESS;
    }
    return STATUS_NOT_IMPLEMENTED;
}

__declspec(dllexport) NTSTATUS __stdcall NtClose(HANDLE Handle) {
    return CloseHandle(Handle) ? STATUS_SUCCESS : (NTSTATUS)0xC0000008;
}

BOOL __stdcall DllMain(HINSTANCE hinst, DWORD reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}
