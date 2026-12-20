/*
 * Apex OS — Milestone 52 Ring 3 Debugging & .pdata Crash Backtrace Probe
 *
 * Compiled with x86_64-w64-mingw32-gcc -fno-omit-frame-pointer so the PE32+
 * binary emits real x64 .pdata RUNTIME_FUNCTION entries and RBP stack frames.
 * Emits a [STUB_HIT] telemetry line via OutputDebugStringA, then triggers a
 * controlled Ring 3 NULL-pointer access violation inside nested functions so
 * the kernel's M52 crash backtrace dumper emits [DBG_LOAD], [DBG_CRASH], and
 * >=2 [DBG_FRAME] entries with [pdata Begin..End] ranges before safely
 * returning to the Apex diagnostic shell.
 */
#include <stdint.h>

__declspec(dllimport) void __stdcall OutputDebugStringA(const char *lpOutputString);
__declspec(dllimport) void __stdcall ExitProcess(uint32_t uExitCode);

static __attribute__((noinline)) int level2_trigger_fault(volatile int *ptr) {
    /* Intentional Ring 3 #PF (CR2=0x0) to exercise M52 .pdata backtrace dumper */
    *ptr = 0x52;
    return *ptr;
}

static __attribute__((noinline)) int level1_dispatch(volatile int *ptr) {
    volatile int anchor = 0x11223344;
    int r = level2_trigger_fault(ptr);
    return r + anchor;
}

void mainCRTStartup(void) {
    OutputDebugStringA("[STUB_HIT] TESTDLL!TestFunc\n");
    volatile int *null_ptr = (volatile int *)(uintptr_t)0x0;
    int rc = level1_dispatch(null_ptr);
    ExitProcess((uint32_t)rc);
}
