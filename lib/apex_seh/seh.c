#include "apex_seh.h"

#ifndef APEX_HOST_BUILD
#include "apex_hal.h"
#endif

static PAPEX_SEH_FRAME g_SehTop = NULL;

void ApexSehPushFrame(PAPEX_SEH_FRAME frame) {
    if (!frame) return;
    frame->Prev = g_SehTop;
    g_SehTop    = frame;
}

void ApexSehPopFrame(PAPEX_SEH_FRAME frame) {
    if (!frame) return;
    if (g_SehTop == frame) {
        g_SehTop = frame->Prev;
    } else {
        /* Defensive unlink if nested frame exited out of order */
        PAPEX_SEH_FRAME cur = g_SehTop;
        while (cur && cur->Prev) {
            if (cur->Prev == frame) {
                cur->Prev = frame->Prev;
                break;
            }
            cur = cur->Prev;
        }
    }
    frame->Prev = NULL;
}

PAPEX_SEH_FRAME ApexSehGetTopFrame(void) {
    return g_SehTop;
}

void __attribute__((noreturn)) ExRaiseExceptionRecord(const APEX_EXCEPTION_RECORD *record) {
    if (g_SehTop != NULL) {
        PAPEX_SEH_FRAME frame = g_SehTop;
        g_SehTop = frame->Prev;
        frame->Prev = NULL;
        if (record) {
            frame->Record = *record;
        } else {
            frame->Record.ExceptionCode = STATUS_UNSUCCESSFUL;
        }
        ApexSehLongJmp(&frame->JmpBuf, 1);
    }

#ifdef APEX_HOST_BUILD
    /* Host test harness: abort cleanly on unhandled exception */
    __builtin_trap();
#else
    /* Unhandled kernel exception -> bugcheck */
    NTSTATUS code = record ? record->ExceptionCode : STATUS_UNSUCCESSFUL;
    uintptr_t addr = record ? record->ExceptionAddress : 0U;
    HalDisplayString("\n*** STOP: UNHANDLED KERNEL SEH EXCEPTION ***\n  Status=");
    HalPrintHex((ULONG)code);
    HalDisplayString(" Addr=");
    HalPrintHex((ULONG)addr);
    HalDisplayString("\n");
    __asm__ __volatile__ ("cli");
    for (;;) {
        __asm__ __volatile__ ("hlt");
    }
#endif
}

void __attribute__((noreturn)) ExRaiseStatus(NTSTATUS status) {
    APEX_EXCEPTION_RECORD rec;
    rec.ExceptionCode           = status;
    rec.ExceptionFlags          = 0U;
    rec.ExceptionAddress        = (uintptr_t)__builtin_return_address(0);
    rec.NumberParameters        = 0U;
    rec.ExceptionInformation[0] = 0U;
    rec.ExceptionInformation[1] = 0U;
    rec.ExceptionInformation[2] = 0U;
    rec.ExceptionInformation[3] = 0U;
    ExRaiseExceptionRecord(&rec);
}

void __attribute__((noreturn)) ExRaiseAccessViolation(void) {
    ExRaiseStatus(STATUS_ACCESS_VIOLATION);
}

void __attribute__((noreturn)) ExRaiseDatatypeMisalignment(void) {
    ExRaiseStatus(STATUS_DATATYPE_MISALIGNMENT);
}

/*
 * Trap trampoline invoked after IRET/IRETQ unwinds the hardware exception frame.
 * Receives popped PAPEX_SEH_FRAME in the first argument register and jumps into
 * the active APEX_TRY handler on the normal kernel stack.
 */
#ifdef __x86_64__
static void __attribute__((noreturn)) KiSehTrapTrampoline(PAPEX_SEH_FRAME frame) {
#else
static void __attribute__((noreturn, regparm(1))) KiSehTrapTrampoline(PAPEX_SEH_FRAME frame) {
#endif
    ApexSehLongJmp(&frame->JmpBuf, 1);
}

BOOLEAN KiTryDispatchSehTrap(ULONG vector,
                             uintptr_t fault_ip,
                             uintptr_t fault_addr,
                             ULONG err_code,
                             uintptr_t *out_resume_ip,
                             uintptr_t *out_resume_arg) {
    if (!g_SehTop || !out_resume_ip || !out_resume_arg) {
        return FALSE;
    }

    NTSTATUS status = STATUS_UNSUCCESSFUL;
    if (vector == 14U) {
        /* Only catch page faults on user-mode or explicit probe addresses */
        if (fault_addr >= (uintptr_t)MM_USER_PROBE_ADDRESS) {
            return FALSE;
        }
        status = STATUS_ACCESS_VIOLATION;
    } else if (vector == 13U) {
        status = STATUS_ACCESS_VIOLATION;
    } else if (vector == 0U) {
        status = STATUS_INTEGER_DIVIDE_BY_ZERO;
    } else if (vector == 6U) {
        status = STATUS_PRIVILEGED_INSTRUCTION;
    } else {
        return FALSE;
    }

    PAPEX_SEH_FRAME frame = g_SehTop;
    g_SehTop = frame->Prev;
    frame->Prev = NULL;

    frame->Record.ExceptionCode           = status;
    frame->Record.ExceptionFlags          = 0U;
    frame->Record.ExceptionAddress        = fault_ip;
    frame->Record.NumberParameters        = 2U;
    frame->Record.ExceptionInformation[0] = (err_code & 0x2U) ? 1U : 0U; /* 1=write, 0=read */
    frame->Record.ExceptionInformation[1] = fault_addr;
    frame->Record.ExceptionInformation[2] = vector;
    frame->Record.ExceptionInformation[3] = err_code;

    *out_resume_ip  = (uintptr_t)KiSehTrapTrampoline;
    *out_resume_arg = (uintptr_t)frame;
    return TRUE;
}

void ProbeForRead(const void *address, SIZE_T length, ULONG alignment) {
    if (length == 0U) return;

    uintptr_t addr = (uintptr_t)address;
    if (alignment > 1U && ((addr & (uintptr_t)(alignment - 1U)) != 0U)) {
        ExRaiseDatatypeMisalignment();
    }
    if (addr == 0U ||
        addr >= (uintptr_t)MM_USER_PROBE_ADDRESS ||
        addr + length < addr ||
        addr + length > (uintptr_t)MM_USER_PROBE_ADDRESS) {
        ExRaiseAccessViolation();
    }
}

void ProbeForWrite(void *address, SIZE_T length, ULONG alignment) {
    if (length == 0U) return;

    uintptr_t addr = (uintptr_t)address;
    if (alignment > 1U && ((addr & (uintptr_t)(alignment - 1U)) != 0U)) {
        ExRaiseDatatypeMisalignment();
    }
    if (addr == 0U ||
        addr >= (uintptr_t)MM_USER_PROBE_ADDRESS ||
        addr + length < addr ||
        addr + length > (uintptr_t)MM_USER_PROBE_ADDRESS) {
        ExRaiseAccessViolation();
    }

    /* Touch first byte of each spanned page and the final byte to force #PF if RO/unmapped */
    volatile uint8_t *cur = (volatile uint8_t *)addr;
    uintptr_t end = addr + length - 1U;
    for (;;) {
        uint8_t b = *cur;
        *cur = b;
        uintptr_t next_page = (((uintptr_t)cur) & ~(uintptr_t)(PAGE_SIZE - 1U)) + PAGE_SIZE;
        if (next_page > end || next_page < (uintptr_t)cur) break;
        cur = (volatile uint8_t *)next_page;
    }
    volatile uint8_t *last = (volatile uint8_t *)end;
    uint8_t lb = *last;
    *last = lb;
}

#ifndef APEX_HOST_BUILD
void SehRunSelfTest(void) {
    HalDisplayString("[SEH] Running Phase 13B Portable SEH & ProbeForRead/Write Self-Test...\n");

    volatile NTSTATUS caught_av = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForRead((const void *)(uintptr_t)KERNEL_VA_BASE, 16U, 1U);
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        caught_av = ApexGetExceptionCode();
    } APEX_END;

    volatile NTSTATUS caught_misalign = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForRead((const void *)(uintptr_t)0x00400001U, 4U, 4U);
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        caught_misalign = ApexGetExceptionCode();
    } APEX_END;

    volatile int finally_ran = 0;
    volatile NTSTATUS nested_caught = STATUS_SUCCESS;
    APEX_TRY {
        APEX_TRY {
            ExRaiseStatus(STATUS_ACCESS_DENIED);
        } APEX_FINALLY {
            finally_ran = 1;
        } APEX_END_FINALLY;
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        nested_caught = ApexGetExceptionCode();
    } APEX_END;

    volatile int leave_ok = 1;
    APEX_TRY {
        APEX_LEAVE;
        leave_ok = 0;
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        leave_ok = 0;
    } APEX_END;

    BOOLEAN ok1 = (caught_av == STATUS_ACCESS_VIOLATION);
    BOOLEAN ok2 = (caught_misalign == STATUS_DATATYPE_MISALIGNMENT);
    BOOLEAN ok3 = (finally_ran == 1 && nested_caught == STATUS_ACCESS_DENIED);
    BOOLEAN ok4 = (leave_ok == 1 && ApexSehGetTopFrame() == NULL);

    HalDisplayString("  [SEH] Kernel-addr ProbeForRead AV   : ");
    HalDisplayString(ok1 ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [SEH] Misaligned ProbeForRead trap  : ");
    HalDisplayString(ok2 ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [SEH] Nested TRY/FINALLY unwind     : ");
    HalDisplayString(ok3 ? "PASS\n" : "FAIL\n");
    HalDisplayString("  [SEH] APEX_LEAVE & clean chain pop  : ");
    HalDisplayString(ok4 ? "PASS\n" : "FAIL\n");
}
#endif
