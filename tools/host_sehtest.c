#include <stdio.h>
#include <stdint.h>

#include "apex_seh.h"

int main(void) {
    int failures = 0;

    /* Test 1: ProbeForRead rejects kernel-space address */
    volatile NTSTATUS st1 = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForRead((const void *)(uintptr_t)KERNEL_VA_BASE, 64U, 1U);
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        st1 = ApexGetExceptionCode();
    } APEX_END;
    if (st1 != STATUS_ACCESS_VIOLATION) {
        fprintf(stderr, "[HOST_SEHTEST] FAIL: Test 1 expected AV, got 0x%08X\n", (unsigned)st1);
        failures++;
    }

    /* Test 2: ProbeForRead rejects misaligned user pointer */
    volatile NTSTATUS st2 = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForRead((const void *)(uintptr_t)0x00400003U, 8U, 4U);
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        st2 = ApexGetExceptionCode();
    } APEX_END;
    if (st2 != STATUS_DATATYPE_MISALIGNMENT) {
        fprintf(stderr, "[HOST_SEHTEST] FAIL: Test 2 expected MISALIGNMENT, got 0x%08X\n", (unsigned)st2);
        failures++;
    }

    /* Test 3: ProbeForWrite succeeds on valid user-range writable stack buffer */
    volatile NTSTATUS st3 = STATUS_SUCCESS;
    uint8_t local_buf[32];
    for (int i = 0; i < 32; ++i) local_buf[i] = (uint8_t)i;
    APEX_TRY {
        ProbeForWrite(local_buf, sizeof(local_buf), 1U);
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        st3 = ApexGetExceptionCode();
    } APEX_END;
    if (st3 != STATUS_SUCCESS) {
        fprintf(stderr, "[HOST_SEHTEST] FAIL: Test 3 valid ProbeForWrite failed 0x%08X\n", (unsigned)st3);
        failures++;
    }

    /* Test 4: Nested APEX_TRY + APEX_FINALLY + CONTINUE_SEARCH propagation */
    volatile int finally_ran = 0;
    volatile NTSTATUS outer_code = STATUS_SUCCESS;
    APEX_TRY {
        APEX_TRY {
            APEX_TRY {
                ExRaiseStatus(STATUS_ACCESS_DENIED);
            } APEX_EXCEPT(EXCEPTION_CONTINUE_SEARCH) {
                /* Must not execute */
                failures++;
            } APEX_END;
        } APEX_FINALLY {
            finally_ran = 1;
        } APEX_END_FINALLY;
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        outer_code = ApexGetExceptionCode();
    } APEX_END;
    if (finally_ran != 1 || outer_code != STATUS_ACCESS_DENIED) {
        fprintf(stderr, "[HOST_SEHTEST] FAIL: Test 4 nested unwind (finally=%d, code=0x%08X)\n",
                finally_ran, (unsigned)outer_code);
        failures++;
    }

    /* Test 5: APEX_LEAVE cleanly unwinds registration chain */
    volatile int reached_after_leave = 0;
    APEX_TRY {
        APEX_LEAVE;
        reached_after_leave = 1;
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        failures++;
    } APEX_END;
    if (reached_after_leave != 0 || ApexSehGetTopFrame() != NULL) {
        fprintf(stderr, "[HOST_SEHTEST] FAIL: Test 5 APEX_LEAVE or non-empty SEH chain\n");
        failures++;
    }

    /* Test 6: Simulated hardware #PF trap dispatch redirection */
    APEX_SEH_FRAME dummy;
    dummy.Prev = NULL;
    ApexSehPushFrame(&dummy);
    uintptr_t resume_ip = 0, resume_arg = 0;
    BOOLEAN handled = KiTryDispatchSehTrap(14U, 0xFFFF800000100000ULL, 0x0000000000000040ULL,
                                           0x2U, &resume_ip, &resume_arg);
    if (!handled || resume_ip == 0 || resume_arg != (uintptr_t)&dummy ||
        dummy.Record.ExceptionCode != STATUS_ACCESS_VIOLATION ||
        dummy.Record.ExceptionInformation[0] != 1U ||
        dummy.Record.ExceptionInformation[1] != 0x40ULL ||
        ApexSehGetTopFrame() != NULL) {
        fprintf(stderr, "[HOST_SEHTEST] FAIL: Test 6 KiTryDispatchSehTrap\n");
        failures++;
    }

    if (failures == 0) {
        printf("[HOST_SEHTEST] All 6 SEH & ProbeForRead/Write tests PASS\n");
        return 0;
    }
    return 1;
}
