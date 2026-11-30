#ifndef APEX_WIN32_USER64_H
#define APEX_WIN32_USER64_H

#include <stdint.h>
#include <stddef.h>

typedef int32_t  NTSTATUS;
typedef uint32_t DWORD;
typedef int32_t  BOOL;
typedef uint32_t HWND;
typedef uint64_t ULONG_PTR;

#define TRUE  1
#define FALSE 0

#define STATUS_SUCCESS            ((NTSTATUS)0x00000000L)
#define STATUS_UNSUCCESSFUL       ((NTSTATUS)0xC0000001L)
#define STATUS_ACCESS_VIOLATION   ((NTSTATUS)0xC0000005L)
#define STATUS_INVALID_PARAMETER  ((NTSTATUS)0xC000000DL)
#define STATUS_NO_MEMORY          ((NTSTATUS)0xC0000017L)

#define ERROR_SUCCESS             0U
#define ERROR_FILE_NOT_FOUND      2U
#define ERROR_NOT_ENOUGH_MEMORY   8U
#define ERROR_INVALID_PARAMETER   87U
#define ERROR_NOACCESS            998U

/* Primary SSDT64 Ordinals (Table 0) */
#define ORD64_DISPLAY_STRING      0x0000ULL
#define ORD64_QUERY_TIME          0x0001ULL
#define ORD64_ALLOC_VM            0x0002ULL
#define ORD64_TERMINATE           0x0003ULL
#define ORD64_READ_CONSOLE_CHAR   0x0004ULL
#define ORD64_LIST_DIRECTORY      0x0005ULL
#define ORD64_READ_FILE_TEXT      0x0006ULL
#define ORD64_QUERY_REG_VALUE     0x0007ULL

/* Shadow SSDT64 Ordinals (Table 1: win32k.sys) */
#define ORD64_USER_CREATE_WINDOW  0x1000ULL
#define ORD64_USER_DESTROY_WINDOW 0x1001ULL
#define ORD64_USER_SET_LINES      0x1002ULL
#define ORD64_USER_COMPOSITE      0x1003ULL
#define ORD64_GDI_PAT_BLT         0x1004ULL
#define ORD64_GDI_TEXT_OUT        0x1005ULL

/* TIER 1: NTDLL */
static inline NTSTATUS NtSyscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(ord), "r"(r10), "d"(a1), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    return (NTSTATUS)ret;
}

static inline DWORD RtlNtStatusToDosError(NTSTATUS st) {
    switch (st) {
        case STATUS_SUCCESS:           return ERROR_SUCCESS;
        case STATUS_ACCESS_VIOLATION:  return ERROR_NOACCESS;
        case STATUS_INVALID_PARAMETER: return ERROR_INVALID_PARAMETER;
        case STATUS_NO_MEMORY:         return ERROR_NOT_ENOUGH_MEMORY;
        default:                       return ERROR_FILE_NOT_FOUND;
    }
}

/* TIER 2: KERNEL32 & ADVAPI32 */
static inline DWORD GetLastError(void) {
    DWORD err = 0;
    __asm__ __volatile__ ("movl %%gs:0x68, %0" : "=r"(err));
    return err;
}

static inline void SetLastError(DWORD err) {
    __asm__ __volatile__ ("movl %0, %%gs:0x68" : : "r"(err) : "memory");
}

static inline uint64_t GetCurrentProcessId(void) {
    uint64_t pid = 0;
    __asm__ __volatile__ ("movq %%gs:0x40, %0" : "=r"(pid));
    return pid;
}

static inline uint64_t GetCurrentThreadId(void) {
    uint64_t tid = 0;
    __asm__ __volatile__ ("movq %%gs:0x48, %0" : "=r"(tid));
    return tid;
}

static inline uint64_t GetModuleHandleBase(void) {
    uint64_t peb = 0;
    __asm__ __volatile__ ("movq %%gs:0x60, %0" : "=r"(peb));
    return *(const uint64_t *)(uintptr_t)(peb + 0x10ULL);
}

static inline BOOL WriteConsoleA(const char *text) {
    NTSTATUS st = NtSyscall4(ORD64_DISPLAY_STRING, (uint64_t)(uintptr_t)text, 0, 0, 0);
    if (st < 0) { SetLastError(RtlNtStatusToDosError(st)); return FALSE; }
    return TRUE;
}

static inline char ReadConsoleCharA(void) {
    char ch = 0;
    NtSyscall4(ORD64_READ_CONSOLE_CHAR, (uint64_t)(uintptr_t)&ch, 0, 0, 0);
    return ch;
}

static inline uint64_t GetTickCount64(void) {
    uint64_t ticks = 0;
    NtSyscall4(ORD64_QUERY_TIME, (uint64_t)(uintptr_t)&ticks, 0, 0, 0);
    return ticks;
}

static inline BOOL RegQueryValueExA(const char *key_path, const char *value_name, void *out_buf, uint64_t *in_out_len) {
    NTSTATUS st = NtSyscall4(ORD64_QUERY_REG_VALUE,
                             (uint64_t)(uintptr_t)key_path, (uint64_t)(uintptr_t)value_name,
                             (uint64_t)(uintptr_t)out_buf, (uint64_t)(uintptr_t)in_out_len);
    if (st < 0) { SetLastError(RtlNtStatusToDosError(st)); return FALSE; }
    return TRUE;
}

/* TIER 3: USER32 & GDI32 (Shadow SSDT64) */
static inline HWND CreateWindowExA(const char *title, uint16_t x, uint16_t y, uint16_t w, uint16_t h, DWORD style) {
    uint64_t xy = ((uint64_t)y << 16) | (uint64_t)x;
    uint64_t wh = ((uint64_t)h << 16) | (uint64_t)w;
    return (HWND)NtSyscall4(ORD64_USER_CREATE_WINDOW, (uint64_t)(uintptr_t)title, xy, wh, (uint64_t)style);
}

static inline void DestroyWindow(HWND hwnd) {
    NtSyscall4(ORD64_USER_DESTROY_WINDOW, (uint64_t)hwnd, 0, 0, 0);
}

static inline void SetWindowTextLinesA(HWND hwnd, const char *l1, const char *l2, const char *l3) {
    NtSyscall4(ORD64_USER_SET_LINES, (uint64_t)hwnd,
               (uint64_t)(uintptr_t)l1, (uint64_t)(uintptr_t)l2, (uint64_t)(uintptr_t)l3);
}

static inline void UpdateDesktopWindow(void) {
    NtSyscall4(ORD64_USER_COMPOSITE, 0, 0, 0, 0);
}

static inline void __attribute__((noreturn)) ExitProcess(DWORD exit_code) {
    NtSyscall4(ORD64_TERMINATE, 0, (uint64_t)exit_code, 0, 0);
    for (;;) {}
}

#endif /* APEX_WIN32_USER64_H */
