#include "apex_hal.h"

#define COM1_PORT 0x3F8U

void HalInitializeSerial(void) {
    HalOutByte(COM1_PORT + 1, 0x00); /* Disable interrupts */
    HalOutByte(COM1_PORT + 3, 0x80); /* Enable DLAB */
    HalOutByte(COM1_PORT + 0, 0x01); /* 115200 baud (divisor 1) */
    HalOutByte(COM1_PORT + 1, 0x00);
    HalOutByte(COM1_PORT + 3, 0x03); /* 8N1 */
    HalOutByte(COM1_PORT + 2, 0xC7); /* Enable & clear FIFO */
    HalOutByte(COM1_PORT + 4, 0x0B); /* IRQs enabled, RTS/DSR set */
}

void HalPutChar(char c) {
    if (c == '\n') {
        while ((HalInByte(COM1_PORT + 5) & 0x20U) == 0) {}
        HalOutByte(COM1_PORT, '\r');
    }
    while ((HalInByte(COM1_PORT + 5) & 0x20U) == 0) {}
    HalOutByte(COM1_PORT, (uint8_t)c);
}

void HalDisplayString(PCSTR text) {
    if (!text) {
        return;
    }
    while (*text) {
        HalPutChar(*text++);
    }
}

void HalPrintHex(ULONG value) {
    static const char hex[] = "0123456789ABCDEF";
    HalDisplayString("0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        HalPutChar(hex[(value >> shift) & 0xFU]);
    }
}

void HalPrintDec(ULONG value) {
    char buf[12];
    int i = 0;
    if (value == 0) {
        HalPutChar('0');
        return;
    }
    while (value > 0 && i < 11) {
        buf[i++] = (char)('0' + (value % 10U));
        value /= 10U;
    }
    while (i > 0) {
        HalPutChar(buf[--i]);
    }
}

int HalTryReadSerialChar(void) {
    if ((HalInByte(COM1_PORT + 5) & 0x01U) == 0) {
        return -1;
    }
    return (int)HalInByte(COM1_PORT);
}

char HalReadSerialChar(void) {
    while ((HalInByte(COM1_PORT + 5) & 0x01U) == 0) {
        __asm__ __volatile__ ("hlt");
    }
    return (char)HalInByte(COM1_PORT);
}
