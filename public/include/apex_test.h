#ifndef APEX_TEST_H
#define APEX_TEST_H

#include "apex_types.h"
#include "apex_seh.h"

typedef struct _APEX_TEST_CONTEXT {
    PCSTR SuiteName;
    ULONG Passed;
    ULONG Failed;
    ULONG Skipped;
} APEX_TEST_CONTEXT;

void    ApexTestBegin(APEX_TEST_CONTEXT *ctx, PCSTR suite_name);
void    ApexTestRecord(APEX_TEST_CONTEXT *ctx, BOOLEAN cond, PCSTR file, ULONG line, PCSTR msg);
void    ApexTestRecordHex(APEX_TEST_CONTEXT *ctx, ULONG actual, ULONG expected, PCSTR file, ULONG line, PCSTR msg);
BOOLEAN ApexTestSkipCheck(APEX_TEST_CONTEXT *ctx, BOOLEAN cond, PCSTR msg);
ULONG   ApexTestEnd(const APEX_TEST_CONTEXT *ctx);

/* Dual-mode test suites */
ULONG   ApexRunSharedUnitTests(void);
#ifndef APEX_HOST_BUILD
void    ApexRunKernelTestSuite(void);
#endif

#define APEX_OK(ctx, cond, msg) \
    ApexTestRecord((ctx), (BOOLEAN)((cond) ? TRUE : FALSE), __FILE__, (ULONG)__LINE__, (msg))

#define APEX_OK_EQ_HEX(ctx, actual, expected, msg) \
    ApexTestRecordHex((ctx), (ULONG)(actual), (ULONG)(expected), __FILE__, (ULONG)__LINE__, (msg))

#ifdef APEX_HOST_BUILD
#define APEX_OK_IRQL(ctx, expected_irql) \
    ApexTestRecord((ctx), (BOOLEAN)((expected_irql) == PASSIVE_LEVEL), __FILE__, (ULONG)__LINE__, "IRQL check (host emulated PASSIVE_LEVEL)")
#else
#define APEX_OK_IRQL(ctx, expected_irql) \
    ApexTestRecord((ctx), (BOOLEAN)(KeGetCurrentIrql() == (expected_irql)), __FILE__, (ULONG)__LINE__, "IRQL check")
#endif

#define APEX_SKIP(ctx, cond, msg) \
    ApexTestSkipCheck((ctx), (BOOLEAN)((cond) ? TRUE : FALSE), (msg))

#define APEX_TEST_SEH_START() \
    do { \
        volatile NTSTATUS _apex_test_seh_st = STATUS_SUCCESS; \
        APEX_TRY {

#define APEX_TEST_SEH_END(ctx, expected_status, msg) \
        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) { \
            _apex_test_seh_st = ApexGetExceptionCode(); \
        } APEX_END; \
        ApexTestRecordHex((ctx), (ULONG)_apex_test_seh_st, (ULONG)(expected_status), \
                          __FILE__, (ULONG)__LINE__, (msg)); \
    } while (0)

#endif /* APEX_TEST_H */
