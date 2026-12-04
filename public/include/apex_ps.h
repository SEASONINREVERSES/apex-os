#ifndef APEX_PS_H
#define APEX_PS_H

#include "apex_types.h"
#include "apex_arch.h"
#include "apex_ob.h"

typedef struct _EPROCESS {
    ULONG        UniqueProcessId;
    PCSTR        ImageFileName;
    PPEB         Peb;
    HANDLE_TABLE HandleTable;
    LIST_ENTRY   VadListHead;
    NTSTATUS     ExitStatus;
    BOOLEAN      Active;
} EPROCESS, *PEPROCESS;

typedef struct _ETHREAD {
    KTHREAD    Tcb;
    PEPROCESS  Process;
    PTEB       Teb;
    ULONG      UserStackBase;
    ULONG      UserStackLimit;
} ETHREAD, *PETHREAD;

/* GDT Ring 3 TEB base updater (base/ntos/ke/gdt.c) */
void KiSetUserTebBase(ULONG teb_linear_addr);

/* Fast Syscall MSR configuration (Contract Section 13.1) */
BOOLEAN KiInitializeSysenter(ULONG kernel_stack_top);

/* Process Manager APIs */
void      PsInitializeProcessManager(void);
PEPROCESS PsGetCurrentProcess(void);
NTSTATUS  PsRunNativePeImage(const uint8_t *raw_pe,
                             SIZE_T raw_size,
                             PCSTR image_name,
                             NTSTATUS *out_exit_status);
void __attribute__((noreturn)) PsTerminateCurrentNativeProcess(NTSTATUS exit_status);

/* Milestone 15 (v0.2.30): i386 Ring 3 hardware fault containment & stub runner */
typedef struct _PS_USER_FAULT32 {
    BOOLEAN Valid;
    ULONG   Vector;
    ULONG   Eip;
    ULONG   ErrCode;
    ULONG   Cr2;
} PS_USER_FAULT32;

BOOLEAN  PsIsInNativeUserMode(void);
void     PsGetLastUserFault32(PS_USER_FAULT32 *out_fault);
void     PsClearLastUserFault32(void);
void __attribute__((noreturn)) PsAbortCurrentUserFault32(ULONG vector, ULONG eip, ULONG err_code, ULONG cr2);
NTSTATUS PsRunUserCode32(ULONG entry_eip, ULONG user_esp, NTSTATUS *out_exit_status);

#endif /* APEX_PS_H */
