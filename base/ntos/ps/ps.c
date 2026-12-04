#include "apex_types.h"
#include "apex_arch.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_mm.h"
#include "apex_pe.h"
#include "apex_ps.h"

#define IA32_SYSENTER_CS  0x174U
#define IA32_SYSENTER_ESP 0x175U
#define IA32_SYSENTER_EIP 0x176U

#define USER_TEB_VA       0x7FFDF000U
#define USER_PEB_VA       0x7FFE0000U
#define USER_STACK_BASE   0x00800000U
#define USER_STACK_SIZE   0x00004000U /* 16 KiB user stack */

extern void KiFastCallEntry(void);
extern NTSTATUS KiEnterUserMode(uint32_t entry_eip, uint32_t user_esp, uint32_t *return_ctx);
extern void __attribute__((noreturn)) KiReturnFromUserMode(const uint32_t *return_ctx, NTSTATUS exit_status);

static EPROCESS  g_SystemProcess;
static PEPROCESS g_CurrentProcess = &g_SystemProcess;
static ULONG     g_NextPid        = 8U;
static uint32_t  g_NativeReturnCtx[6];
static BOOLEAN         g_InNativeUserMode = FALSE;
static PS_USER_FAULT32 g_LastUserFault32;

static inline void wrmsr(uint32_t msr, uint64_t val) {
    uint32_t lo = (uint32_t)(val & 0xFFFFFFFFU);
    uint32_t hi = (uint32_t)(val >> 32);
    __asm__ __volatile__ ("wrmsr" : : "c"(msr), "a"(lo), "d"(hi));
}

static uint8_t g_Ring0SysenterStack32[16384] __attribute__((aligned(16)));

BOOLEAN KiInitializeSysenter(ULONG kernel_stack_top) {
    uint32_t eax = 1, ebx = 0, ecx = 0, edx = 0;
    __asm__ __volatile__ ("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));

    /* CPUID.01h:EDX bit 11 = SEP (SYSENTER/SYSEXIT) */
    if ((edx & (1U << 11)) == 0) {
        return FALSE;
    }

    wrmsr(IA32_SYSENTER_CS,  (uint64_t)KGDT_R0_CODE);
    (void)kernel_stack_top;
    wrmsr(IA32_SYSENTER_ESP, (uint64_t)(uintptr_t)(g_Ring0SysenterStack32 + sizeof(g_Ring0SysenterStack32)));
    wrmsr(IA32_SYSENTER_EIP, (uint64_t)(uintptr_t)KiFastCallEntry);
    return TRUE;
}

void PsInitializeProcessManager(void) {
    g_SystemProcess.UniqueProcessId = 4U;
    g_SystemProcess.ImageFileName   = "System";
    g_SystemProcess.Peb             = NULL;
    g_SystemProcess.ExitStatus      = STATUS_PENDING;
    g_SystemProcess.Active          = TRUE;
    ObInitializeHandleTable(&g_SystemProcess.HandleTable);
    MmInitializeVadList(&g_SystemProcess.VadListHead);
    g_CurrentProcess = &g_SystemProcess;
}

PEPROCESS PsGetCurrentProcess(void) {
    return g_CurrentProcess;
}

NTSTATUS PsRunNativePeImage(const uint8_t *raw_pe,
                            SIZE_T raw_size,
                            PCSTR image_name,
                            NTSTATUS *out_exit_status) {
    if (!raw_pe || raw_size == 0) {
        return STATUS_INVALID_PARAMETER;
    }

    PEPROCESS proc = NULL;
    NTSTATUS st = ObCreateObject(ObTypeProcess, sizeof(EPROCESS),
                                 image_name ? image_name : "NativeProc",
                                 0, (PVOID *)&proc);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    proc->UniqueProcessId = g_NextPid;
    g_NextPid += 4U;
    proc->ImageFileName   = image_name ? image_name : "native.exe";
    proc->ExitStatus      = STATUS_PENDING;
    proc->Active          = TRUE;
    ObInitializeHandleTable(&proc->HandleTable);
    MmInitializeVadList(&proc->VadListHead);

    /* 1. Load PE32 image into user virtual address space */
    PE_LOADED_IMAGE pe_info;
    st = PeLoadImage(raw_pe, raw_size, &proc->VadListHead, 0, TRUE, &pe_info);
    if (!NT_SUCCESS(st)) {
        HalDisplayString("[PS] PeLoadImage failed: ");
        HalPrintHex((ULONG)st);
        HalDisplayString("\n");
        ObDestroyHandleTable(&proc->HandleTable);
        MmCleanupVadList(&proc->VadListHead);
        ObDereferenceObject(proc);
        return st;
    }

    /* 2. Allocate Ring 3 Stack (16 KiB) */
    ULONG  stack_va   = USER_STACK_BASE - USER_STACK_SIZE;
    SIZE_T stack_size = USER_STACK_SIZE;
    st = MmAllocateVirtualMemory(&proc->VadListHead, &stack_va, &stack_size,
                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!NT_SUCCESS(st)) {
        goto cleanup;
    }

    /* 3. Allocate Ring 3 PEB at 0x7FFE0000 and TEB at 0x7FFDF000 */
    ULONG  peb_va   = USER_PEB_VA;
    SIZE_T peb_size = PAGE_SIZE;
    st = MmAllocateVirtualMemory(&proc->VadListHead, &peb_va, &peb_size,
                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!NT_SUCCESS(st)) {
        goto cleanup;
    }

    ULONG  teb_va   = USER_TEB_VA;
    SIZE_T teb_size = PAGE_SIZE;
    st = MmAllocateVirtualMemory(&proc->VadListHead, &teb_va, &teb_size,
                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!NT_SUCCESS(st)) {
        goto cleanup;
    }

    /* Populate PEB & TEB honoring exact Section 13.4 binary offsets */
    PPEB peb = (PPEB)(uintptr_t)peb_va;
    peb->BeingDebugged    = 0;
    peb->ImageBaseAddress = (PVOID)(uintptr_t)pe_info.ImageBase;
    peb->Ldr              = NULL;
    peb->ProcessHeap      = NULL;
    proc->Peb             = peb;

    PTEB teb = (PTEB)(uintptr_t)teb_va;
    teb->ExceptionList           = (PVOID)0xFFFFFFFFU;
    teb->StackBase               = (PVOID)(uintptr_t)(stack_va + stack_size);
    teb->StackLimit              = (PVOID)(uintptr_t)stack_va;
    teb->Self                    = teb;
    teb->UniqueProcess           = proc->UniqueProcessId;
    teb->UniqueThread            = proc->UniqueProcessId + 1U;
    teb->ProcessEnvironmentBlock = peb;
    teb->LastErrorValue          = 0;

    /* Point GDT Ring 3 FS selector (0x3B) to the new TEB */
    KiSetUserTebBase(teb_va);

    HalDisplayString("[PS] Launching Ring 3 Native PE '");
    HalDisplayString(proc->ImageFileName);
    HalDisplayString("' (PID=");
    HalPrintDec(proc->UniqueProcessId);
    HalDisplayString(", Base=");
    HalPrintHex(pe_info.ImageBase);
    HalDisplayString(", Entry=");
    HalPrintHex(pe_info.EntryPoint);
    HalDisplayString(", TEB=");
    HalPrintHex(teb_va);
    HalDisplayString(")\n");

    PEPROCESS prev_proc = g_CurrentProcess;
    g_CurrentProcess    = proc;
    g_InNativeUserMode  = TRUE;

    /* Transition to Ring 3; returns when process calls NtTerminateProcess */
    NTSTATUS exit_st = KiEnterUserMode(pe_info.EntryPoint,
                                       stack_va + stack_size - 16U,
                                       g_NativeReturnCtx);

    __asm__ __volatile__ ("sti"); /* SYSENTER clears EFLAGS.IF; restore kernel IRQs */
    g_InNativeUserMode = FALSE;
    g_CurrentProcess   = prev_proc;
    proc->ExitStatus   = exit_st;
    proc->Active       = FALSE;

    if (out_exit_status) {
        *out_exit_status = exit_st;
    }

    st = STATUS_SUCCESS;

cleanup:
    ObDestroyHandleTable(&proc->HandleTable);
    MmCleanupVadList(&proc->VadListHead);
    ObDereferenceObject(proc);
    return st;
}

void __attribute__((noreturn)) PsTerminateCurrentNativeProcess(NTSTATUS exit_status) {
    if (g_InNativeUserMode) {
        KiReturnFromUserMode(g_NativeReturnCtx, exit_status);
    }
    KeBugCheckEx(0x000000EFU, (ULONG)exit_status, 0, 0, 0);
}

BOOLEAN PsIsInNativeUserMode(void) {
    return g_InNativeUserMode;
}

void PsGetLastUserFault32(PS_USER_FAULT32 *out_fault) {
    if (out_fault) {
        *out_fault = g_LastUserFault32;
    }
}

void PsClearLastUserFault32(void) {
    g_LastUserFault32.Valid   = FALSE;
    g_LastUserFault32.Vector  = 0;
    g_LastUserFault32.Eip     = 0;
    g_LastUserFault32.ErrCode = 0;
    g_LastUserFault32.Cr2     = 0;
}

void __attribute__((noreturn)) PsAbortCurrentUserFault32(ULONG vector,
                                                         ULONG eip,
                                                         ULONG err_code,
                                                         ULONG cr2) {
    g_LastUserFault32.Valid   = TRUE;
    g_LastUserFault32.Vector  = vector;
    g_LastUserFault32.Eip     = eip;
    g_LastUserFault32.ErrCode = err_code;
    g_LastUserFault32.Cr2     = cr2;
    if (g_InNativeUserMode) {
        NTSTATUS st = (vector == 14U) ? STATUS_ACCESS_VIOLATION : STATUS_UNSUCCESSFUL;
        KiReturnFromUserMode(g_NativeReturnCtx, st);
    }
    KeBugCheckEx(0x0000001EU, vector, eip, err_code, cr2);
}

NTSTATUS PsRunUserCode32(ULONG entry_eip, ULONG user_esp, NTSTATUS *out_exit_status) {
    PsClearLastUserFault32();
    g_InNativeUserMode = TRUE;
    NTSTATUS exit_st = KiEnterUserMode(entry_eip, user_esp, g_NativeReturnCtx);
    __asm__ __volatile__ ("sti");
    g_InNativeUserMode = FALSE;
    if (out_exit_status) {
        *out_exit_status = exit_st;
    }
    return STATUS_SUCCESS;
}
