#ifndef APEX_SEH_H
#define APEX_SEH_H

#include "apex_types.h"

/* Standard NT Exception Status Codes */
#ifndef STATUS_DATATYPE_MISALIGNMENT
#define STATUS_DATATYPE_MISALIGNMENT        ((NTSTATUS)0x80000002L)
#endif
#ifndef STATUS_BREAKPOINT
#define STATUS_BREAKPOINT                   ((NTSTATUS)0x80000003L)
#endif
#ifndef STATUS_NONCONTINUABLE_EXCEPTION
#define STATUS_NONCONTINUABLE_EXCEPTION     ((NTSTATUS)0xC0000025L)
#endif
#ifndef STATUS_INTEGER_DIVIDE_BY_ZERO
#define STATUS_INTEGER_DIVIDE_BY_ZERO       ((NTSTATUS)0xC0000094L)
#endif
#ifndef STATUS_PRIVILEGED_INSTRUCTION
#define STATUS_PRIVILEGED_INSTRUCTION       ((NTSTATUS)0xC0000096L)
#endif

/* Filter disposition codes */
#define EXCEPTION_CONTINUE_EXECUTION        (-1)
#define EXCEPTION_CONTINUE_SEARCH           (0)
#define EXCEPTION_EXECUTE_HANDLER           (1)

/* Bugcheck stop codes for unhandled exceptions */
#define BUGCHECK_SYSTEM_THREAD_EXCEPTION    0x0000007EU
#define BUGCHECK_KERNEL_MODE_EXCEPTION      0x0000008EU

typedef struct _APEX_EXCEPTION_RECORD {
    NTSTATUS  ExceptionCode;
    ULONG     ExceptionFlags;
    uintptr_t ExceptionAddress;
    ULONG     NumberParameters;
    uintptr_t ExceptionInformation[4];
} APEX_EXCEPTION_RECORD, *PAPEX_EXCEPTION_RECORD;

#ifdef __x86_64__
/* Callee-saved registers for x86_64: rbx, rbp, r12, r13, r14, r15, rsp, rip */
typedef struct _APEX_SEH_JMPBUF {
    uint64_t Rbx;
    uint64_t Rbp;
    uint64_t R12;
    uint64_t R13;
    uint64_t R14;
    uint64_t R15;
    uint64_t Rsp;
    uint64_t Rip;
} APEX_SEH_JMPBUF;
#else
/* Callee-saved registers for i386: ebx, esi, edi, ebp, esp, eip */
typedef struct _APEX_SEH_JMPBUF {
    uint32_t Ebx;
    uint32_t Esi;
    uint32_t Edi;
    uint32_t Ebp;
    uint32_t Esp;
    uint32_t Eip;
} APEX_SEH_JMPBUF;
#endif

typedef struct _APEX_SEH_FRAME {
    struct _APEX_SEH_FRAME *Prev;
    APEX_SEH_JMPBUF         JmpBuf;
    APEX_EXCEPTION_RECORD   Record;
    volatile ULONG          State; /* 0=try, 1=except, 2=done */
} APEX_SEH_FRAME, *PAPEX_SEH_FRAME;

/* Low-level freestanding context save/restore implemented in assembly */
int  ApexSehSetJmp(APEX_SEH_JMPBUF *buf);
void __attribute__((noreturn)) ApexSehLongJmp(APEX_SEH_JMPBUF *buf, int val);

/* SEH registration and dispatch core */
void            ApexSehPushFrame(PAPEX_SEH_FRAME frame);
void            ApexSehPopFrame(PAPEX_SEH_FRAME frame);
PAPEX_SEH_FRAME ApexSehGetTopFrame(void);

void __attribute__((noreturn)) ExRaiseStatus(NTSTATUS status);
void __attribute__((noreturn)) ExRaiseExceptionRecord(const APEX_EXCEPTION_RECORD *record);
void __attribute__((noreturn)) ExRaiseAccessViolation(void);
void __attribute__((noreturn)) ExRaiseDatatypeMisalignment(void);

/* Hardware trap integration (called from i386 idt.c and amd64 arch64.c) */
BOOLEAN KiTryDispatchSehTrap(ULONG vector,
                             uintptr_t fault_ip,
                             uintptr_t fault_addr,
                             ULONG err_code,
                             uintptr_t *out_resume_ip,
                             uintptr_t *out_resume_arg);

/* Ring 3 pointer probing (raises STATUS_ACCESS_VIOLATION / STATUS_DATATYPE_MISALIGNMENT) */
void ProbeForRead(const void *address, SIZE_T length, ULONG alignment);
void ProbeForWrite(void *address, SIZE_T length, ULONG alignment);

/* Self-test routine */
void SehRunSelfTest(void);

/*
 * Clean-room portable SEH macros (GCC & Clang compatible, i386 & amd64):
 * Rules:
 *   - Never use `return` or `goto` out of an APEX_TRY block; use APEX_LEAVE instead.
 *   - Variables modified inside APEX_TRY and read in APEX_EXCEPT must be declared `volatile`.
 */
#define APEX_TRY \
    do { \
        APEX_SEH_FRAME _apex_seh_frame; \
        _apex_seh_frame.Prev = NULL; \
        _apex_seh_frame.State = 0U; \
        _apex_seh_frame.Record.ExceptionCode = STATUS_SUCCESS; \
        _apex_seh_frame.Record.ExceptionFlags = 0U; \
        _apex_seh_frame.Record.ExceptionAddress = 0U; \
        _apex_seh_frame.Record.NumberParameters = 0U; \
        ApexSehPushFrame(&_apex_seh_frame); \
        if (ApexSehSetJmp(&_apex_seh_frame.JmpBuf) == 0) { \
            do

#define APEX_LEAVE break

#define APEX_EXCEPT(filter_expr) \
            while (0); \
            ApexSehPopFrame(&_apex_seh_frame); \
            _apex_seh_frame.State = 2U; \
        } else { \
            _apex_seh_frame.State = 1U; \
            int _apex_seh_disp = (filter_expr); \
            if (_apex_seh_disp == EXCEPTION_CONTINUE_SEARCH) { \
                ExRaiseExceptionRecord(&_apex_seh_frame.Record); \
            } \
            if (_apex_seh_disp == EXCEPTION_EXECUTE_HANDLER)

#define APEX_END \
        } \
    } while (0)

#define APEX_FINALLY \
            while (0); \
            ApexSehPopFrame(&_apex_seh_frame); \
            _apex_seh_frame.State = 2U; \
        } else { \
            _apex_seh_frame.State = 1U; \
        } \
        do

#define APEX_END_FINALLY \
        while (0); \
        if (_apex_seh_frame.State == 1U) { \
            ExRaiseExceptionRecord(&_apex_seh_frame.Record); \
        } \
    } while (0)

#define ApexGetExceptionCode()   (_apex_seh_frame.Record.ExceptionCode)
#define ApexGetExceptionRecord() (&_apex_seh_frame.Record)

#endif /* APEX_SEH_H */
