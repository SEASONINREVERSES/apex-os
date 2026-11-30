/*
 * Project Monolith: Apex — Phase 2 Standalone Native-Mode Ring 3 Binary
 * Zero external DLL dependencies; communicates exclusively via Ring 3 -> Ring 0 INT 2Eh.
 * Verifies:
 *   1. Exact x86 FS-segment TEB/PEB binary offsets (Contract Section 13.4)
 *   2. Per-thread SEH registration chain at FS:[0x00] (Contract Section 13.5)
 *   3. Dynamic Ring 3 virtual memory commit/free (NtAllocateVirtualMemory / NtFreeVirtualMemory)
 *   4. Object Manager handle allocation & cleanup (NtCreateEvent / NtClose)
 *   5. Kernel PreviousMode pointer probe rejecting >= 0x7FFF0000 with STATUS_ACCESS_VIOLATION
 */

#include <stdint.h>
#include <stddef.h>

typedef int32_t  NTSTATUS;
typedef uint32_t ULONG;
typedef uint32_t SIZE_T;
typedef uint32_t HANDLE;

#define STATUS_SUCCESS          ((NTSTATUS)0x00000000L)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005L)

#define PAGE_READWRITE          0x04U
#define MEM_COMMIT              0x00001000U
#define MEM_RESERVE             0x00002000U

/* SSDT Table 0 Ordinals */
#define ORD_YIELD               0x0000U
#define ORD_QUERY_TIME          0x0001U
#define ORD_DISPLAY_STRING      0x0002U
#define ORD_ALLOC_VM            0x0003U
#define ORD_FREE_VM             0x0004U
#define ORD_CREATE_SECTION      0x0005U
#define ORD_CLOSE               0x0006U
#define ORD_CREATE_EVENT        0x0007U
#define ORD_TERMINATE_PROCESS   0x0008U

static inline NTSTATUS do_syscall(ULONG ordinal, const ULONG *args) {
    NTSTATUS st;
    __asm__ __volatile__ (
        "int $0x2E"
        : "=a"(st)
        : "a"(ordinal), "d"(args)
        : "memory"
    );
    return st;
}

static NTSTATUS NtDisplayString(const char *s) {
    ULONG args[1] = { (ULONG)(uintptr_t)s };
    return do_syscall(ORD_DISPLAY_STRING, args);
}

static NTSTATUS NtAllocateVirtualMemory(ULONG *base, SIZE_T *size, ULONG alloc_type, ULONG protect) {
    ULONG args[4] = { (ULONG)(uintptr_t)base, (ULONG)(uintptr_t)size, alloc_type, protect };
    return do_syscall(ORD_ALLOC_VM, args);
}

static NTSTATUS NtFreeVirtualMemory(ULONG base) {
    ULONG args[1] = { base };
    return do_syscall(ORD_FREE_VM, args);
}

static NTSTATUS NtCreateEvent(HANDLE *out_handle, ULONG manual_reset, ULONG initial_state) {
    ULONG args[3] = { (ULONG)(uintptr_t)out_handle, manual_reset, initial_state };
    return do_syscall(ORD_CREATE_EVENT, args);
}

static NTSTATUS NtClose(HANDLE handle) {
    ULONG args[1] = { handle };
    return do_syscall(ORD_CLOSE, args);
}

static void __attribute__((noreturn)) NtTerminateProcess(HANDLE proc, NTSTATUS status) {
    ULONG args[2] = { proc, (ULONG)status };
    do_syscall(ORD_TERMINATE_PROCESS, args);
    for (;;) {}
}

typedef struct _EXCEPTION_REGISTRATION_RECORD {
    struct _EXCEPTION_REGISTRATION_RECORD *Next;
    void *Handler;
} EXCEPTION_REGISTRATION_RECORD;

static int dummy_seh_handler(void) {
    return 0;
}

/* Entry point placed strictly at start of .text (RVA 0x1000) */
void __attribute__((section(".text.entry"), noreturn)) NtProcessStartup(void) {
    NtDisplayString("  [RING 3 NATIVE] NtProcessStartup executing in User Mode (CPL=3)!\n");

    /* 1. Verify TEB/PEB offsets via FS segment register (Section 13.4) */
    uint32_t fs_00 = 0, fs_18 = 0, fs_20 = 0, fs_30 = 0;
    __asm__ __volatile__ (
        "movl %%fs:0x00, %0\n\t"
        "movl %%fs:0x18, %1\n\t"
        "movl %%fs:0x20, %2\n\t"
        "movl %%fs:0x30, %3\n\t"
        : "=r"(fs_00), "=r"(fs_18), "=r"(fs_20), "=r"(fs_30)
    );

    uint32_t peb_image_base = *(uint32_t *)(uintptr_t)(fs_30 + 0x08U);
    if (fs_00 == 0xFFFFFFFFU && fs_18 == 0x7FFDF000U && fs_20 >= 8U && peb_image_base == 0x00400000U) {
        NtDisplayString("  [RING 3 NATIVE] [PASS] TEB/PEB FS-segment offsets verified.\n");
    } else {
        NtDisplayString("  [RING 3 NATIVE] [FAIL] TEB/PEB offset mismatch.\n");
        NtTerminateProcess(0, (NTSTATUS)0xC0000001L);
    }

    /* 2. Verify per-thread SEH registration chain at FS:[0x00] (Section 13.5) */
    EXCEPTION_REGISTRATION_RECORD seh_rec;
    seh_rec.Next    = (EXCEPTION_REGISTRATION_RECORD *)(uintptr_t)fs_00;
    seh_rec.Handler = (void *)dummy_seh_handler;
    __asm__ __volatile__ ("movl %0, %%fs:0x00" : : "r"(&seh_rec) : "memory");

    uint32_t active_seh = 0;
    __asm__ __volatile__ ("movl %%fs:0x00, %0" : "=r"(active_seh));
    __asm__ __volatile__ ("movl %0, %%fs:0x00" : : "r"(seh_rec.Next) : "memory");

    if (active_seh == (uint32_t)(uintptr_t)&seh_rec) {
        NtDisplayString("  [RING 3 NATIVE] [PASS] SEH registration frame push/pop verified.\n");
    } else {
        NtDisplayString("  [RING 3 NATIVE] [FAIL] SEH frame mismatch.\n");
        NtTerminateProcess(0, (NTSTATUS)0xC0000001L);
    }

    /* 3. Verify Ring 3 virtual memory commit/write/free via NtAllocateVirtualMemory */
    ULONG  vm_base = 0;
    SIZE_T vm_size = 4096U;
    NTSTATUS st = NtAllocateVirtualMemory(&vm_base, &vm_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (st == STATUS_SUCCESS && vm_base != 0) {
        volatile uint32_t *buf = (volatile uint32_t *)(uintptr_t)vm_base;
        buf[0] = 0x58455041U; /* 'APEX' */
        if (buf[0] == 0x58455041U && NtFreeVirtualMemory(vm_base) == STATUS_SUCCESS) {
            NtDisplayString("  [RING 3 NATIVE] [PASS] NtAllocateVirtualMemory / NtFreeVirtualMemory.\n");
        } else {
            NtDisplayString("  [RING 3 NATIVE] [FAIL] Virtual memory readback/free failed.\n");
            NtTerminateProcess(0, (NTSTATUS)0xC0000001L);
        }
    } else {
        NtDisplayString("  [RING 3 NATIVE] [FAIL] NtAllocateVirtualMemory failed.\n");
        NtTerminateProcess(0, st);
    }

    /* 4. Verify Object Manager Handle allocation & close (multiples of 4) */
    HANDLE hEvent = 0;
    st = NtCreateEvent(&hEvent, 1, 0);
    if (st == STATUS_SUCCESS && hEvent != 0 && (hEvent & 3U) == 0 && NtClose(hEvent) == STATUS_SUCCESS) {
        NtDisplayString("  [RING 3 NATIVE] [PASS] NtCreateEvent / NtClose (aligned handle).\n");
    } else {
        NtDisplayString("  [RING 3 NATIVE] [FAIL] Event handle lifecycle failed.\n");
        NtTerminateProcess(0, (NTSTATUS)0xC0000001L);
    }

    /* 5. Verify PreviousMode pointer probe blocks Ring 3 kernel-address spoofing */
    NTSTATUS probe_st = NtDisplayString((const char *)0x80100000U);
    if (probe_st == STATUS_ACCESS_VIOLATION) {
        NtDisplayString("  [RING 3 NATIVE] [PASS] PreviousMode probe rejected 0x80100000 (STATUS_ACCESS_VIOLATION).\n");
    } else {
        NtDisplayString("  [RING 3 NATIVE] [FAIL] PreviousMode probe did not block kernel pointer!\n");
        NtTerminateProcess(0, (NTSTATUS)0xC0000005L);
    }

    NtDisplayString("  [RING 3 NATIVE] All Phase-2 checks passed. Calling NtTerminateProcess(STATUS_SUCCESS).\n");
    NtTerminateProcess(0, STATUS_SUCCESS);
}
