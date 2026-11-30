#include "apex_hal.h"

#define PIT_CHANNEL0_DATA 0x40U
#define PIT_COMMAND_PORT  0x43U
#define PIT_BASE_FREQ_HZ  1193182U

void HalInitializeClock(ULONG hz) {
    if (hz == 0) {
        hz = 100U;
    }
    ULONG divisor = PIT_BASE_FREQ_HZ / hz;
    if (divisor > 65535U) {
        divisor = 65535U;
    }

    /* Channel 0, lobyte/hibyte, mode 3 (square wave), binary */
    HalOutByte(PIT_COMMAND_PORT, 0x36);
    HalOutByte(PIT_CHANNEL0_DATA, (uint8_t)(divisor & 0xFFU));
    HalOutByte(PIT_CHANNEL0_DATA, (uint8_t)((divisor >> 8) & 0xFFU));

    HalEnableSystemInterrupt(0); /* Unmask IRQ0 (System Clock) */
}

ULONGLONG KeQueryPerformanceCounter(void) {
    uint32_t lo = 0, hi = 0;
    __asm__ __volatile__ ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((ULONGLONG)hi << 32) | (ULONGLONG)lo;
}

void KeStallExecutionProcessor(ULONG microseconds) {
    /* Approximate busy-wait using port 0x80 (~1 us per I/O cycle on PC/AT) */
    for (ULONG i = 0; i < microseconds; ++i) {
        HalIoWait();
    }
}

void HalReturnToFirmware(void) {
    HalDisplayString("\n[HAL] Returning to firmware / halting CPU...\n");
    __asm__ __volatile__ ("cli");
    for (;;) {
        __asm__ __volatile__ ("hlt");
    }
}
