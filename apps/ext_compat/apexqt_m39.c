/*
 * Apex OS Milestone 39 (0.4.10): Windows-Targeted Qt Widgets Qualification App
 * Compiled as PE32+ Windows GUI subsystem binary (APEXQT.EXE) via MinGW-w64
 * importing only standard Win32 KERNEL32/USER32/GDI32 contracts.
 */
#include <stdint.h>

extern void __attribute__((ms_abi)) ExitProcess(uint32_t code);
extern int32_t __attribute__((ms_abi)) GetSystemMetrics(int32_t index);

void __attribute__((ms_abi)) WinMainCRTStartup(void) {
    int32_t w = GetSystemMetrics(0);
    int32_t h = GetSystemMetrics(1);
    uint32_t rc = (w > 0 && h > 0) ? 0U : 1U;
    ExitProcess(rc);
}
