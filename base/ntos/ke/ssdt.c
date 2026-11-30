#include "apex_types.h"
#include "apex_arch.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_seh.h"
#include "apex_ob.h"
#include "apex_mm.h"
#include "apex_ps.h"

/* Primary Executive Syscall Implementations (SSDT Table 0) */
static NTSTATUS NtYieldExecution(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a0); UNUSED(a1); UNUSED(a2); UNUSED(a3);
    KeYieldExecution();
    return STATUS_SUCCESS;
}

static NTSTATUS NtQuerySystemTime(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a1); UNUSED(a2); UNUSED(a3);
    ULONGLONG *out_time = (ULONGLONG *)(uintptr_t)a0;
    if (!out_time) return STATUS_INVALID_PARAMETER;
    volatile NTSTATUS st = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForWrite(out_time, sizeof(ULONGLONG), 4U);
        *out_time = KeQuerySystemTicks();
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        st = ApexGetExceptionCode();
    } APEX_END;
    return st;
}

static NTSTATUS NtDisplayString(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a1); UNUSED(a2); UNUSED(a3);
    PCSTR msg = (PCSTR)(uintptr_t)a0;
    if (!msg) return STATUS_INVALID_PARAMETER;
    volatile NTSTATUS st = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForRead(msg, 1U, 1U);
        HalDisplayString(msg);
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        st = ApexGetExceptionCode();
    } APEX_END;
    return st;
}

static NTSTATUS NtAllocateVirtualMemory(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    ULONG  *base_ptr = (ULONG *)(uintptr_t)a0;
    SIZE_T *size_ptr = (SIZE_T *)(uintptr_t)a1;
    if (!base_ptr || !size_ptr) return STATUS_INVALID_PARAMETER;
    volatile NTSTATUS st = STATUS_SUCCESS;
    ULONG local_base = 0;
    SIZE_T local_size = 0;
    APEX_TRY {
        ProbeForWrite(base_ptr, sizeof(ULONG), 4U);
        ProbeForWrite(size_ptr, sizeof(SIZE_T), 4U);
        local_base = *base_ptr;
        local_size = *size_ptr;
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        st = ApexGetExceptionCode();
    } APEX_END;
    if (!NT_SUCCESS(st)) return st;

    PEPROCESS proc = PsGetCurrentProcess();
    st = MmAllocateVirtualMemory(&proc->VadListHead, &local_base, &local_size, a2, a3);
    if (NT_SUCCESS(st)) {
        APEX_TRY {
            *base_ptr = local_base;
            *size_ptr = local_size;
        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
            st = ApexGetExceptionCode();
        } APEX_END;
    }
    return st;
}

static NTSTATUS NtFreeVirtualMemory(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a1); UNUSED(a2); UNUSED(a3);
    PEPROCESS proc = PsGetCurrentProcess();
    return MmFreeVirtualMemory(&proc->VadListHead, a0);
}

static NTSTATUS NtCreateSection(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    PHANDLE out_handle = (PHANDLE)(uintptr_t)a0;
    if (!out_handle) return STATUS_INVALID_PARAMETER;
    volatile NTSTATUS st = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForWrite(out_handle, sizeof(HANDLE), 4U);
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        st = ApexGetExceptionCode();
    } APEX_END;
    if (!NT_SUCCESS(st)) return st;

    PSECTION_OBJECT sec = NULL;
    st = MmCreateSectionObject((SIZE_T)a1, a2, a3, &sec);
    if (!NT_SUCCESS(st)) return st;
    PEPROCESS proc = PsGetCurrentProcess();
    HANDLE local_h = 0;
    st = ObCreateHandle(&proc->HandleTable, sec, GENERIC_ALL, &local_h);
    ObDereferenceObject(sec);
    if (NT_SUCCESS(st)) {
        APEX_TRY {
            *out_handle = local_h;
        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
            st = ApexGetExceptionCode();
        } APEX_END;
    }
    return st;
}

static NTSTATUS NtClose(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a1); UNUSED(a2); UNUSED(a3);
    PEPROCESS proc = PsGetCurrentProcess();
    return ObCloseHandle(&proc->HandleTable, (HANDLE)a0);
}

static NTSTATUS NtCreateEvent(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a3);
    PHANDLE out_handle = (PHANDLE)(uintptr_t)a0;
    if (!out_handle) return STATUS_INVALID_PARAMETER;
    volatile NTSTATUS st = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForWrite(out_handle, sizeof(HANDLE), 4U);
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        st = ApexGetExceptionCode();
    } APEX_END;
    if (!NT_SUCCESS(st)) return st;

    PKEVENT evt = NULL;
    st = ObCreateObject(ObTypeEvent, sizeof(KEVENT), "Event", 0, (PVOID *)&evt);
    if (!NT_SUCCESS(st)) return st;
    evt->ManualReset = (BOOLEAN)(a1 != 0);
    evt->Signaled    = (a2 != 0) ? 1U : 0U;
    PEPROCESS proc = PsGetCurrentProcess();
    HANDLE local_h = 0;
    st = ObCreateHandle(&proc->HandleTable, evt, GENERIC_ALL, &local_h);
    ObDereferenceObject(evt);
    if (NT_SUCCESS(st)) {
        APEX_TRY {
            *out_handle = local_h;
        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
            st = ApexGetExceptionCode();
        } APEX_END;
    }
    return st;
}

static NTSTATUS NtTerminateProcess(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a0); UNUSED(a2); UNUSED(a3);
    PsTerminateCurrentNativeProcess((NTSTATUS)a1);
}

static NTSTATUS NtRaiseException(ULONG a0, ULONG a1, ULONG a2, ULONG a3) {
    UNUSED(a2); UNUSED(a3);
    HalDisplayString("[SEH] Unhandled Ring 3 exception raised: Code=");
    HalPrintHex(a0);
    HalDisplayString(", Addr=");
    HalPrintHex(a1);
    HalDisplayString("\n");
    PsTerminateCurrentNativeProcess((NTSTATUS)a0);
}

static KSERVICE_ROUTINE g_PrimaryServiceTable[] = {
    NtYieldExecution,
    NtQuerySystemTime,
    NtDisplayString,
    NtAllocateVirtualMemory,
    NtFreeVirtualMemory,
    NtCreateSection,
    NtClose,
    NtCreateEvent,
    NtTerminateProcess,
    NtRaiseException
};

static const UCHAR g_PrimaryParamTable[] = { 0, 4, 4, 16, 4, 16, 4, 12, 8, 8 };
static ULONG g_PrimaryCounters[10];

static KSERVICE_TABLE_DESCRIPTOR g_KeServiceDescriptorTable[2];

void KiInitializeSsdt(void) {
    g_KeServiceDescriptorTable[SSDT_TABLE_EXECUTIVE].ServiceTableBase        = g_PrimaryServiceTable;
    g_KeServiceDescriptorTable[SSDT_TABLE_EXECUTIVE].ServiceCounterTableBase = g_PrimaryCounters;
    g_KeServiceDescriptorTable[SSDT_TABLE_EXECUTIVE].NumberOfServices        =
        (ULONG)(sizeof(g_PrimaryServiceTable) / sizeof(g_PrimaryServiceTable[0]));
    g_KeServiceDescriptorTable[SSDT_TABLE_EXECUTIVE].ParamTableBase          = g_PrimaryParamTable;

    g_KeServiceDescriptorTable[SSDT_TABLE_SHADOW].ServiceTableBase        = NULL;
    g_KeServiceDescriptorTable[SSDT_TABLE_SHADOW].ServiceCounterTableBase = NULL;
    g_KeServiceDescriptorTable[SSDT_TABLE_SHADOW].NumberOfServices        = 0;
    g_KeServiceDescriptorTable[SSDT_TABLE_SHADOW].ParamTableBase          = NULL;
}

BOOLEAN KeAddSystemServiceTable(KSERVICE_ROUTINE *base,
                                ULONG *count,
                                ULONG limit,
                                const UCHAR *number,
                                ULONG index) {
    if (index > 1U || !base || !number || limit == 0) {
        return FALSE;
    }
    g_KeServiceDescriptorTable[index].ServiceTableBase        = base;
    g_KeServiceDescriptorTable[index].ServiceCounterTableBase = count;
    g_KeServiceDescriptorTable[index].NumberOfServices        = limit;
    g_KeServiceDescriptorTable[index].ParamTableBase          = number;
    return TRUE;
}

ULONG KiGetSsdtServiceCount(ULONG table_index) {
    if (table_index > 1U) return 0;
    return g_KeServiceDescriptorTable[table_index].NumberOfServices;
}

NTSTATUS KiDispatchSystemService(ULONG ordinal, const ULONG *args, KPROCESSOR_MODE prev_mode) {
    ULONG service_index = ordinal & 0x0FFFU;
    ULONG table_index   = (ordinal >> 12) & 0x03U;

    if (table_index > 1U) {
        return STATUS_INVALID_SYSTEM_SERVICE;
    }

    PKSERVICE_TABLE_DESCRIPTOR desc = &g_KeServiceDescriptorTable[table_index];
    if (!desc->ServiceTableBase || service_index >= desc->NumberOfServices) {
        return STATUS_INVALID_SYSTEM_SERVICE;
    }

    ULONG param_bytes = desc->ParamTableBase[service_index];
    ULONG kargs[4] = { 0, 0, 0, 0 };

    if (param_bytes > 0) {
        if (!args) return STATUS_ACCESS_VIOLATION;
        ULONG count = param_bytes / sizeof(ULONG);
        if (count > 4U) count = 4U;

        if (prev_mode == UserMode) {
            volatile NTSTATUS probe_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForRead(args, count * sizeof(ULONG), 4U);
                for (ULONG i = 0; i < count; ++i) kargs[i] = args[i];
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                probe_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(probe_st)) return probe_st;
        } else {
            for (ULONG i = 0; i < count; ++i) kargs[i] = args[i];
        }
    }

    if (desc->ServiceCounterTableBase) {
        desc->ServiceCounterTableBase[service_index]++;
    }

    return desc->ServiceTableBase[service_index](kargs[0], kargs[1], kargs[2], kargs[3]);
}
