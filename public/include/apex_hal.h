#ifndef APEX_HAL_H
#define APEX_HAL_H

#include "apex_types.h"

/* Low-level x86 Port I/O */
static inline void HalOutByte(uint16_t port, uint8_t value) {
    __asm__ __volatile__ ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t HalInByte(uint16_t port) {
    uint8_t value;
    __asm__ __volatile__ ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void HalIoWait(void) {
    HalOutByte(0x80, 0);
}

/* Early Serial / Framebuffer Diagnostics */
void    HalInitializeSerial(void);
void    HalDisplayString(PCSTR text);
void    HalPutChar(char c);
void    HalPrintHex(ULONG value);
void    HalPrintDec(ULONG value);
int     HalTryReadSerialChar(void);
char    HalReadSerialChar(void);

/* Dual 8259A PIC & IRQL Management (Contract Section 12.4) */
void    HalInitializePic(void);
void    HalEnableSystemInterrupt(ULONG irq);
void    HalDisableSystemInterrupt(ULONG irq);
void    HalEndSystemInterrupt(ULONG irq);

KIRQL   KeGetCurrentIrql(void);
KIRQL   KeRaiseIrql(KIRQL new_irql);
void    KeLowerIrql(KIRQL old_irql);

/* Spinlocks */
void    KeInitializeSpinLock(PKSPIN_LOCK lock);
KIRQL   KfAcquireSpinLock(PKSPIN_LOCK lock);
void    KfReleaseSpinLock(PKSPIN_LOCK lock, KIRQL old_irql);

/* PIT 8254 Clock & Performance Counter */
void    HalInitializeClock(ULONG hz);
ULONGLONG KeQueryPerformanceCounter(void);
void    KeStallExecutionProcessor(ULONG microseconds);

/* System Reset / Halt */
void    HalReturnToFirmware(void);

#endif /* APEX_HAL_H */
