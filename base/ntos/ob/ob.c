#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"

#define OB_POOL_TAG 0x206A624FU /* 'Obj ' */

static OBJECT_TYPE g_ObjectTypes[ObTypeMax + 1];
static POBJECT_DIRECTORY g_RootDirectory = NULL;

static void str_copy(char *dst, PCSTR src, size_t max_len) {
    size_t i = 0;
    if (src) {
        while (src[i] && i + 1 < max_len) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static int str_eq_n(PCSTR a, PCSTR b, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (a[i] != b[i]) return 0;
        if (a[i] == '\0') return 1;
    }
    return b[n] == '\0';
}

static void init_type(OB_TYPE_INDEX idx, PCSTR name) {
    g_ObjectTypes[idx].TypeIndex            = idx;
    g_ObjectTypes[idx].Name                 = name;
    g_ObjectTypes[idx].TotalNumberOfObjects = 0;
    g_ObjectTypes[idx].TotalNumberOfHandles = 0;
    g_ObjectTypes[idx].DeleteProcedure      = NULL;
}

static NTSTATUS create_subdir(PCSTR name) {
    POBJECT_DIRECTORY dir = NULL;
    NTSTATUS st = ObCreateObject(ObTypeDirectory, sizeof(OBJECT_DIRECTORY),
                                 name, OBJ_PERMANENT, (PVOID *)&dir);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    InitializeListHead(&dir->ChildrenHead);
    dir->EntryCount = 0;
    return ObInsertObject(dir, "\\");
}

void ObInitializeObjectManager(void) {
    init_type(ObTypeDirectory, "Directory");
    init_type(ObTypeProcess,   "Process");
    init_type(ObTypeThread,    "Thread");
    init_type(ObTypeSection,   "Section");
    init_type(ObTypeEvent,     "Event");
    init_type(ObTypeDriver,    "Driver");
    init_type(ObTypeDevice,    "Device");
    init_type(ObTypeFile,      "File");

    /* Create root namespace directory '\' */
    if (NT_SUCCESS(ObCreateObject(ObTypeDirectory, sizeof(OBJECT_DIRECTORY),
                                  "\\", OBJ_PERMANENT, (PVOID *)&g_RootDirectory))) {
        InitializeListHead(&g_RootDirectory->ChildrenHead);
        g_RootDirectory->EntryCount = 0;
    }

    /* Seed core Stage-4/5 & M32 directories */
    create_subdir("KernelObjects");
    create_subdir("BaseNamedObjects");
    create_subdir("KnownDlls");
    create_subdir("Device");
    create_subdir("Driver");
}

NTSTATUS ObCreateObject(OB_TYPE_INDEX type_index,
                        SIZE_T body_size,
                        PCSTR name,
                        ULONG flags,
                        PVOID *out_body) {
    if (!out_body || type_index < ObTypeDirectory || type_index > ObTypeMax) {
        return STATUS_INVALID_PARAMETER;
    }

    SIZE_T total = sizeof(OBJECT_HEADER) + body_size;
    POBJECT_HEADER hdr = (POBJECT_HEADER)ExAllocatePoolWithTag(total, OB_POOL_TAG);
    if (!hdr) {
        return STATUS_NO_MEMORY;
    }

    uint8_t *raw = (uint8_t *)hdr;
    for (SIZE_T i = 0; i < total; ++i) {
        raw[i] = 0;
    }

    hdr->PointerCount    = 1;
    hdr->HandleCount     = 0;
    hdr->Type            = &g_ObjectTypes[type_index];
    hdr->Flags           = flags;
    hdr->ParentDirectory = NULL;
    str_copy(hdr->Name, name ? name : "", OB_MAX_NAME_LEN);
    InitializeListHead(&hdr->DirectoryLink);

    __sync_fetch_and_add(&hdr->Type->TotalNumberOfObjects, 1U);
    *out_body = OBJECT_HEADER_TO_BODY(hdr);
    return STATUS_SUCCESS;
}

static POBJECT_DIRECTORY find_directory(PCSTR path) {
    if (!g_RootDirectory || !path || path[0] != '\\') {
        return NULL;
    }
    if (path[1] == '\0') {
        return g_RootDirectory;
    }

    POBJECT_DIRECTORY cur_dir = g_RootDirectory;
    PCSTR p = path + 1;
    while (*p) {
        PCSTR seg_start = p;
        while (*p && *p != '\\') p++;
        size_t seg_len = (size_t)(p - seg_start);
        if (*p == '\\') p++;

        POBJECT_DIRECTORY next_dir = NULL;
        for (PLIST_ENTRY e = cur_dir->ChildrenHead.Flink;
             e != &cur_dir->ChildrenHead;
             e = e->Flink) {
            POBJECT_HEADER ch = CONTAINING_RECORD(e, OBJECT_HEADER, DirectoryLink);
            if (ch->Type->TypeIndex == ObTypeDirectory &&
                str_eq_n(seg_start, ch->Name, seg_len)) {
                next_dir = (POBJECT_DIRECTORY)OBJECT_HEADER_TO_BODY(ch);
                break;
            }
        }
        if (!next_dir) {
            return NULL;
        }
        cur_dir = next_dir;
    }
    return cur_dir;
}

NTSTATUS ObInsertObject(PVOID object_body, PCSTR directory_path) {
    if (!object_body || !directory_path) {
        return STATUS_INVALID_PARAMETER;
    }
    POBJECT_DIRECTORY dir = find_directory(directory_path);
    if (!dir) {
        return STATUS_INVALID_PARAMETER;
    }
    POBJECT_HEADER hdr = OBJECT_TO_OBJECT_HEADER(object_body);
    if (hdr->ParentDirectory != NULL) {
        return STATUS_CONFLICTING_ADDRESSES;
    }
    InsertTailList(&dir->ChildrenHead, &hdr->DirectoryLink);
    hdr->ParentDirectory = dir;
    dir->EntryCount++;
    return STATUS_SUCCESS;
}

NTSTATUS ObRemoveObjectFromDirectory(PVOID object_body) {
    if (!object_body) {
        return STATUS_INVALID_PARAMETER;
    }
    POBJECT_HEADER hdr = OBJECT_TO_OBJECT_HEADER(object_body);
    POBJECT_DIRECTORY dir = (POBJECT_DIRECTORY)hdr->ParentDirectory;
    if (!dir) {
        return STATUS_SUCCESS;
    }
    hdr->DirectoryLink.Blink->Flink = hdr->DirectoryLink.Flink;
    hdr->DirectoryLink.Flink->Blink = hdr->DirectoryLink.Blink;
    InitializeListHead(&hdr->DirectoryLink);
    if (dir->EntryCount > 0) {
        dir->EntryCount--;
    }
    hdr->ParentDirectory = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS ObLookupObjectByName(PCSTR full_path, PVOID *out_body) {
    if (!full_path || !out_body || full_path[0] != '\\' || !g_RootDirectory) {
        return STATUS_INVALID_PARAMETER;
    }
    if (full_path[1] == '\0') {
        ObReferenceObject(g_RootDirectory);
        *out_body = g_RootDirectory;
        return STATUS_SUCCESS;
    }

    POBJECT_DIRECTORY cur_dir = g_RootDirectory;
    PCSTR p = full_path + 1;
    while (*p) {
        PCSTR seg_start = p;
        while (*p && *p != '\\') p++;
        size_t seg_len = (size_t)(p - seg_start);
        BOOLEAN has_more = (*p == '\\');
        if (has_more) p++;

        POBJECT_HEADER match = NULL;
        for (PLIST_ENTRY e = cur_dir->ChildrenHead.Flink;
             e != &cur_dir->ChildrenHead;
             e = e->Flink) {
            POBJECT_HEADER ch = CONTAINING_RECORD(e, OBJECT_HEADER, DirectoryLink);
            if (str_eq_n(seg_start, ch->Name, seg_len)) {
                match = ch;
                break;
            }
        }
        if (!match) {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        if (!has_more) {
            PVOID body = OBJECT_HEADER_TO_BODY(match);
            ObReferenceObject(body);
            *out_body = body;
            return STATUS_SUCCESS;
        }
        if (match->Type->TypeIndex != ObTypeDirectory) {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        cur_dir = (POBJECT_DIRECTORY)OBJECT_HEADER_TO_BODY(match);
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

void ObReferenceObject(PVOID object_body) {
    if (!object_body) return;
    POBJECT_HEADER hdr = OBJECT_TO_OBJECT_HEADER(object_body);
    __sync_fetch_and_add(&hdr->PointerCount, 1);
}

void ObDereferenceObject(PVOID object_body) {
    if (!object_body) return;
    POBJECT_HEADER hdr = OBJECT_TO_OBJECT_HEADER(object_body);
    LONG rem = __sync_sub_and_fetch(&hdr->PointerCount, 1);
    if (rem < 0) {
        hdr->PointerCount = 0;
        return;
    }
    if (rem == 0 && hdr->HandleCount == 0 && !(hdr->Flags & OBJ_PERMANENT)) {
        if (hdr->ParentDirectory != NULL) {
            ObRemoveObjectFromDirectory(object_body);
        }
        if (hdr->Type->DeleteProcedure) {
            hdr->Type->DeleteProcedure(object_body);
        }
        if (hdr->Type->TotalNumberOfObjects > 0) {
            __sync_fetch_and_sub(&hdr->Type->TotalNumberOfObjects, 1U);
        }
        ExFreePoolWithTag(hdr, OB_POOL_TAG);
    }
}

ULONG ObGetTypeObjectCount(OB_TYPE_INDEX type_index) {
    if (type_index < ObTypeDirectory || type_index > ObTypeMax) return 0;
    return g_ObjectTypes[type_index].TotalNumberOfObjects;
}

ULONG ObGetTypeHandleCount(OB_TYPE_INDEX type_index) {
    if (type_index < ObTypeDirectory || type_index > ObTypeMax) return 0;
    return g_ObjectTypes[type_index].TotalNumberOfHandles;
}

void ObInitializeHandleTable(PHANDLE_TABLE table) {
    if (!table) return;
    for (ULONG i = 0; i < OB_MAX_HANDLES; ++i) {
        table->Entries[i].ObjectHeader  = NULL;
        table->Entries[i].GrantedAccess = 0;
    }
    table->HandleCount = 0;
}

void ObDestroyHandleTable(PHANDLE_TABLE table) {
    if (!table) return;
    for (ULONG i = 1; i < OB_MAX_HANDLES; ++i) {
        if (table->Entries[i].ObjectHeader) {
            ObCloseHandle(table, i << 2);
        }
    }
}

NTSTATUS ObCreateHandle(PHANDLE_TABLE table,
                        PVOID object_body,
                        ACCESS_MASK granted_access,
                        PHANDLE out_handle) {
    if (!table || !object_body || !out_handle) {
        return STATUS_INVALID_PARAMETER;
    }
    /* Slot 0 reserved (NULL handle); valid handles are multiples of 4 (0x04, 0x08, ...) */
    for (ULONG i = 1; i < OB_MAX_HANDLES; ++i) {
        if (table->Entries[i].ObjectHeader == NULL) {
            POBJECT_HEADER hdr = OBJECT_TO_OBJECT_HEADER(object_body);
            __sync_fetch_and_add(&hdr->PointerCount, 1);
            __sync_fetch_and_add(&hdr->HandleCount, 1);
            __sync_fetch_and_add(&hdr->Type->TotalNumberOfHandles, 1U);
            table->Entries[i].ObjectHeader  = hdr;
            table->Entries[i].GrantedAccess = granted_access;
            table->HandleCount++;
            *out_handle = (HANDLE)(i << 2);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

NTSTATUS ObReferenceObjectByHandleWithAccess(PHANDLE_TABLE table,
                                             HANDLE handle,
                                             OB_TYPE_INDEX expected_type,
                                             ACCESS_MASK desired_access,
                                             PVOID *out_body) {
    if (!table || !out_body || handle == 0 || (handle & 0x3U) != 0) {
        return STATUS_INVALID_HANDLE;
    }
    ULONG idx = handle >> 2;
    if (idx == 0 || idx >= OB_MAX_HANDLES || !table->Entries[idx].ObjectHeader) {
        return STATUS_INVALID_HANDLE;
    }
    POBJECT_HEADER hdr = table->Entries[idx].ObjectHeader;
    if (expected_type != 0 && hdr->Type->TypeIndex != expected_type) {
        return STATUS_INVALID_HANDLE;
    }
    ACCESS_MASK granted = table->Entries[idx].GrantedAccess;
    if (desired_access != 0 && !(granted & GENERIC_ALL) &&
        ((granted & desired_access) != desired_access)) {
        return STATUS_ACCESS_DENIED;
    }
    PVOID body = OBJECT_HEADER_TO_BODY(hdr);
    ObReferenceObject(body);
    *out_body = body;
    return STATUS_SUCCESS;
}

NTSTATUS ObReferenceObjectByHandle(PHANDLE_TABLE table,
                                   HANDLE handle,
                                   OB_TYPE_INDEX expected_type,
                                   PVOID *out_body) {
    return ObReferenceObjectByHandleWithAccess(table, handle, expected_type, 0, out_body);
}

NTSTATUS ObCloseHandle(PHANDLE_TABLE table, HANDLE handle) {
    if (!table || handle == 0 || (handle & 0x3U) != 0) {
        return STATUS_INVALID_HANDLE;
    }
    ULONG idx = handle >> 2;
    if (idx == 0 || idx >= OB_MAX_HANDLES || !table->Entries[idx].ObjectHeader) {
        return STATUS_INVALID_HANDLE;
    }
    POBJECT_HEADER hdr = table->Entries[idx].ObjectHeader;
    table->Entries[idx].ObjectHeader  = NULL;
    table->Entries[idx].GrantedAccess = 0;
    if (table->HandleCount > 0) table->HandleCount--;
    __sync_fetch_and_sub(&hdr->HandleCount, 1);
    if (hdr->Type->TotalNumberOfHandles > 0) {
        __sync_fetch_and_sub(&hdr->Type->TotalNumberOfHandles, 1U);
    }
    ObDereferenceObject(OBJECT_HEADER_TO_BODY(hdr));
    return STATUS_SUCCESS;
}

static void dump_dir_recursive(POBJECT_DIRECTORY dir, int depth) {
    for (PLIST_ENTRY e = dir->ChildrenHead.Flink;
         e != &dir->ChildrenHead;
         e = e->Flink) {
        POBJECT_HEADER hdr = CONTAINING_RECORD(e, OBJECT_HEADER, DirectoryLink);
        for (int i = 0; i < depth; ++i) HalDisplayString("  ");
        HalDisplayString("\\");
        HalDisplayString(hdr->Name);
        HalDisplayString(" [");
        HalDisplayString(hdr->Type->Name);
        HalDisplayString("] (Ptr=");
        HalPrintDec((ULONG)hdr->PointerCount);
        HalDisplayString(", Hnd=");
        HalPrintDec((ULONG)hdr->HandleCount);
        HalDisplayString(")\n");
        if (hdr->Type->TypeIndex == ObTypeDirectory) {
            dump_dir_recursive((POBJECT_DIRECTORY)OBJECT_HEADER_TO_BODY(hdr), depth + 1);
        }
    }
}

void ObDumpNamespace(void) {
    HalDisplayString("Object Manager Namespace (root '\\'):\n");
    if (g_RootDirectory) {
        dump_dir_recursive(g_RootDirectory, 1);
    }
}
