#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"

#define OB_POOL_TAG 0x206A624FU /* 'Obj ' */

static OBJECT_TYPE g_ObjectTypes[6];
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

    /* Create root namespace directory '\' */
    if (NT_SUCCESS(ObCreateObject(ObTypeDirectory, sizeof(OBJECT_DIRECTORY),
                                  "\\", OBJ_PERMANENT, (PVOID *)&g_RootDirectory))) {
        InitializeListHead(&g_RootDirectory->ChildrenHead);
        g_RootDirectory->EntryCount = 0;
    }

    /* Seed core Stage-4/5 directories (Contract Section 3 & 20.4) */
    create_subdir("KernelObjects");
    create_subdir("BaseNamedObjects");
    create_subdir("KnownDlls");
    create_subdir("Device");
}

NTSTATUS ObCreateObject(OB_TYPE_INDEX type_index,
                        SIZE_T body_size,
                        PCSTR name,
                        ULONG flags,
                        PVOID *out_body) {
    if (!out_body || type_index < ObTypeDirectory || type_index > ObTypeEvent) {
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

    hdr->PointerCount = 1;
    hdr->HandleCount  = 0;
    hdr->Type         = &g_ObjectTypes[type_index];
    hdr->Flags        = flags;
    str_copy(hdr->Name, name ? name : "", OB_MAX_NAME_LEN);
    InitializeListHead(&hdr->DirectoryLink);

    hdr->Type->TotalNumberOfObjects++;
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
    InsertTailList(&dir->ChildrenHead, &hdr->DirectoryLink);
    dir->EntryCount++;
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
            return STATUS_UNSUCCESSFUL;
        }
        if (!has_more) {
            PVOID body = OBJECT_HEADER_TO_BODY(match);
            ObReferenceObject(body);
            *out_body = body;
            return STATUS_SUCCESS;
        }
        if (match->Type->TypeIndex != ObTypeDirectory) {
            return STATUS_UNSUCCESSFUL;
        }
        cur_dir = (POBJECT_DIRECTORY)OBJECT_HEADER_TO_BODY(match);
    }
    return STATUS_UNSUCCESSFUL;
}

void ObReferenceObject(PVOID object_body) {
    if (!object_body) return;
    POBJECT_HEADER hdr = OBJECT_TO_OBJECT_HEADER(object_body);
    hdr->PointerCount++;
}

void ObDereferenceObject(PVOID object_body) {
    if (!object_body) return;
    POBJECT_HEADER hdr = OBJECT_TO_OBJECT_HEADER(object_body);
    if (hdr->PointerCount > 0) {
        hdr->PointerCount--;
    }
    if (hdr->PointerCount == 0 && hdr->HandleCount == 0 && !(hdr->Flags & OBJ_PERMANENT)) {
        if (hdr->Type->DeleteProcedure) {
            hdr->Type->DeleteProcedure(object_body);
        }
        if (hdr->Type->TotalNumberOfObjects > 0) {
            hdr->Type->TotalNumberOfObjects--;
        }
        ExFreePoolWithTag(hdr, OB_POOL_TAG);
    }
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
            hdr->PointerCount++;
            hdr->HandleCount++;
            hdr->Type->TotalNumberOfHandles++;
            table->Entries[i].ObjectHeader  = hdr;
            table->Entries[i].GrantedAccess = granted_access;
            table->HandleCount++;
            *out_handle = (HANDLE)(i << 2);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

NTSTATUS ObReferenceObjectByHandle(PHANDLE_TABLE table,
                                   HANDLE handle,
                                   OB_TYPE_INDEX expected_type,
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
    PVOID body = OBJECT_HEADER_TO_BODY(hdr);
    ObReferenceObject(body);
    *out_body = body;
    return STATUS_SUCCESS;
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
    if (hdr->HandleCount > 0) hdr->HandleCount--;
    if (hdr->Type->TotalNumberOfHandles > 0) hdr->Type->TotalNumberOfHandles--;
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
