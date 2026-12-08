#ifndef APEX_OB_H
#define APEX_OB_H

#include "apex_types.h"

typedef ULONG HANDLE;
typedef HANDLE *PHANDLE;

#define INVALID_HANDLE_VALUE ((HANDLE)0xFFFFFFFFU)
#define OB_MAX_NAME_LEN      64U
#define OB_MAX_HANDLES       64U

/* Object Header Flags */
#define OBJ_PERMANENT        0x00000010U
#define OBJ_KERNEL_HANDLE    0x00000200U

/* Standard Access Rights */
#define DELETE               0x00010000U
#define READ_CONTROL         0x00020000U
#define WRITE_DAC            0x00040000U
#define WRITE_OWNER          0x00080000U
#define SYNCHRONIZE          0x00100000U
#define GENERIC_READ         0x80000000U
#define GENERIC_WRITE        0x40000000U
#define GENERIC_EXECUTE      0x20000000U
#define GENERIC_ALL          0x10000000U

typedef enum _OB_TYPE_INDEX {
    ObTypeDirectory = 1,
    ObTypeProcess   = 2,
    ObTypeThread    = 3,
    ObTypeSection   = 4,
    ObTypeEvent     = 5,
    ObTypeDriver    = 6,
    ObTypeDevice    = 7,
    ObTypeFile      = 8,
    ObTypeMax       = 8
} OB_TYPE_INDEX;

typedef struct _OBJECT_TYPE {
    OB_TYPE_INDEX TypeIndex;
    PCSTR         Name;
    ULONG         TotalNumberOfObjects;
    ULONG         TotalNumberOfHandles;
    void        (*DeleteProcedure)(PVOID object_body);
} OBJECT_TYPE, *POBJECT_TYPE;

/* Placed immediately preceding every Object Body (Contract Section 13.6) */
typedef struct _OBJECT_HEADER {
    volatile LONG PointerCount;
    volatile LONG HandleCount;
    POBJECT_TYPE  Type;
    ULONG         Flags;
    PVOID         SecurityDescriptor;
    char          Name[OB_MAX_NAME_LEN];
    LIST_ENTRY    DirectoryLink;
    PVOID         ParentDirectory;
} OBJECT_HEADER, *POBJECT_HEADER;

#define OBJECT_TO_OBJECT_HEADER(body) (((POBJECT_HEADER)(body)) - 1)
#define OBJECT_HEADER_TO_BODY(hdr)    ((PVOID)((hdr) + 1))

typedef struct _OBJECT_DIRECTORY {
    LIST_ENTRY ChildrenHead;
    ULONG      EntryCount;
} OBJECT_DIRECTORY, *POBJECT_DIRECTORY;

typedef struct _HANDLE_TABLE_ENTRY {
    POBJECT_HEADER ObjectHeader;
    ACCESS_MASK    GrantedAccess;
} HANDLE_TABLE_ENTRY, *PHANDLE_TABLE_ENTRY;

/* Per-process Handle Table (handles are multiples of 4 per Section 13.6) */
typedef struct _HANDLE_TABLE {
    HANDLE_TABLE_ENTRY Entries[OB_MAX_HANDLES];
    ULONG              HandleCount;
} HANDLE_TABLE, *PHANDLE_TABLE;

/* Kernel Event Dispatcher Object */
typedef struct _KEVENT {
    ULONG   Signaled;
    BOOLEAN ManualReset;
} KEVENT, *PKEVENT;

void     ObInitializeObjectManager(void);
NTSTATUS ObCreateObject(OB_TYPE_INDEX type_index,
                        SIZE_T body_size,
                        PCSTR name,
                        ULONG flags,
                        PVOID *out_body);
NTSTATUS ObInsertObject(PVOID object_body, PCSTR directory_path);
NTSTATUS ObRemoveObjectFromDirectory(PVOID object_body);
NTSTATUS ObLookupObjectByName(PCSTR full_path, PVOID *out_body);
void     ObReferenceObject(PVOID object_body);
void     ObDereferenceObject(PVOID object_body);
ULONG    ObGetTypeObjectCount(OB_TYPE_INDEX type_index);
ULONG    ObGetTypeHandleCount(OB_TYPE_INDEX type_index);

/* Handle Table operations */
void     ObInitializeHandleTable(PHANDLE_TABLE table);
void     ObDestroyHandleTable(PHANDLE_TABLE table);
NTSTATUS ObCreateHandle(PHANDLE_TABLE table,
                        PVOID object_body,
                        ACCESS_MASK granted_access,
                        PHANDLE out_handle);
NTSTATUS ObReferenceObjectByHandle(PHANDLE_TABLE table,
                                   HANDLE handle,
                                   OB_TYPE_INDEX expected_type,
                                   PVOID *out_body);
NTSTATUS ObReferenceObjectByHandleWithAccess(PHANDLE_TABLE table,
                                             HANDLE handle,
                                             OB_TYPE_INDEX expected_type,
                                             ACCESS_MASK desired_access,
                                             PVOID *out_body);
NTSTATUS ObCloseHandle(PHANDLE_TABLE table, HANDLE handle);

/* Diagnostics */
void     ObDumpNamespace(void);

#endif /* APEX_OB_H */
