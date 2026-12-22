#ifndef APEX_TYPES_H
#define APEX_TYPES_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define APEX_VERSION_MAJOR  0U
#define APEX_VERSION_MINOR  5U
#define APEX_VERSION_PATCH  1U
#define APEX_VERSION_STRING "0.5.1.1"
#define APEX_RELEASE_NAME   "Apex OS v0.5.1.1"
#define APEX_PREVIEW_LABEL  "AMD64 Developer Preview"

typedef int32_t   NTSTATUS;
typedef uint8_t   KIRQL;
typedef uint8_t   UCHAR;
typedef uint16_t  USHORT;
typedef uint32_t  ULONG;
typedef uint64_t  ULONGLONG;
typedef int32_t   LONG;
typedef int64_t   LONGLONG;
typedef uintptr_t ULONG_PTR;
typedef size_t    SIZE_T;
typedef uint32_t  ACCESS_MASK;
typedef uint16_t  WCHAR;
typedef WCHAR    *PWSTR;
typedef char     *PSTR;
typedef const char *PCSTR;
typedef void     *PVOID;
typedef uint8_t   BOOLEAN;

#define TRUE  1
#define FALSE 0

/* Standard NTSTATUS values */
#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
#define STATUS_UNSUCCESSFUL             ((NTSTATUS)0xC0000001L)
#define STATUS_NOT_IMPLEMENTED          ((NTSTATUS)0xC0000002L)
#define STATUS_ACCESS_VIOLATION         ((NTSTATUS)0xC0000005L)
#define STATUS_INVALID_HANDLE           ((NTSTATUS)0xC0000008L)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000DL)
#define STATUS_NO_MEMORY                ((NTSTATUS)0xC0000017L)
#define STATUS_CONFLICTING_ADDRESSES    ((NTSTATUS)0xC0000018L)
#define STATUS_INVALID_SYSTEM_SERVICE   ((NTSTATUS)0xC000001CL)
#define STATUS_ACCESS_DENIED            ((NTSTATUS)0xC0000022L)
#define STATUS_PRIVILEGE_NOT_HELD       ((NTSTATUS)0xC0000061L)
#define STATUS_IMAGE_CHECKSUM_MISMATCH  ((NTSTATUS)0xC0000221L)
#define STATUS_DLL_INIT_FAILED          ((NTSTATUS)0xC0000142L)
#define STATUS_PROCEDURE_NOT_FOUND      ((NTSTATUS)0xC000007AL)
#define STATUS_DLL_NOT_FOUND            ((NTSTATUS)0xC0000135L)
#define STATUS_OBJECT_NAME_NOT_FOUND    ((NTSTATUS)0xC0000034L)

#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)

/* Interrupt Request Levels */
#define PASSIVE_LEVEL   ((KIRQL)0)
#define APC_LEVEL       ((KIRQL)1)
#define DISPATCH_LEVEL  ((KIRQL)2)
#define DIRQL_BASE      ((KIRQL)3)
#define CLOCK_LEVEL     ((KIRQL)28)
#define IPI_LEVEL       ((KIRQL)29)
#define POWER_LEVEL     ((KIRQL)30)
#define HIGH_LEVEL      ((KIRQL)31)

/* Virtual Address Space Split */
#ifdef __x86_64__
#define KERNEL_VA_BASE          0xFFFF800000000000ULL
#define MM_USER_PROBE_ADDRESS   0x00007FFFFFFF0000ULL
#else
#define KERNEL_VA_BASE          0x80000000U
#define MM_USER_PROBE_ADDRESS   0x7FFF0000U
#endif

#define PAGE_SIZE               4096U
#define PAGE_SHIFT              12U

/* Processor modes */
typedef enum _KPROCESSOR_MODE {
    KernelMode = 0,
    UserMode   = 1
} KPROCESSOR_MODE;

/* Doubly-linked intrusive list */
typedef struct _LIST_ENTRY {
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

static inline void InitializeListHead(PLIST_ENTRY head) {
    head->Flink = head;
    head->Blink = head;
}

static inline BOOLEAN IsListEmpty(const LIST_ENTRY *head) {
    return (BOOLEAN)(head->Flink == head);
}

static inline void InsertTailList(PLIST_ENTRY head, PLIST_ENTRY entry) {
    PLIST_ENTRY blink = head->Blink;
    entry->Flink = head;
    entry->Blink = blink;
    blink->Flink = entry;
    head->Blink  = entry;
}

static inline PLIST_ENTRY RemoveHeadList(PLIST_ENTRY head) {
    PLIST_ENTRY entry = head->Flink;
    PLIST_ENTRY next  = entry->Flink;
    head->Flink = next;
    next->Blink = head;
    return entry;
}

/* Length-prefixed UTF-16LE string */
typedef struct _UNICODE_STRING {
    USHORT Length;
    USHORT MaximumLength;
    PWSTR  Buffer;
} UNICODE_STRING, *PUNICODE_STRING;

/* Spinlock */
typedef volatile ULONG KSPIN_LOCK, *PKSPIN_LOCK;

#define CONTAINING_RECORD(address, type, field) \
    ((type *)((uint8_t *)(address) - offsetof(type, field)))

#define UNUSED(x) ((void)(x))

#endif /* APEX_TYPES_H */
