#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "arch/amd64/apex_arch64.h"

#define POOL64_SIZE (1024U * 1024U)

typedef struct _POOL64_HDR {
    SIZE_T Size;
    ULONG  Tag;
    UCHAR  InUse;
    UCHAR  Pad[3];
    struct _POOL64_HDR *Next;
} POOL64_HDR;

static uint8_t __attribute__((aligned(16))) g_Pool64[POOL64_SIZE];
static POOL64_HDR *g_Pool64Head = NULL;
static uint16_t    g_PicMask64  = 0xFFFEU; /* IRQ0 unmasked by default */

void HalDisplayString(PCSTR text) { Hal64Puts(text); }
void HalPutChar(char c)           { Hal64PutChar(c); }
void HalPrintHex(ULONG value)     { Hal64PrintHex((uint64_t)value); }
void HalPrintDec(ULONG value)     { Hal64PrintDec((uint64_t)value); }

void HalEnableSystemInterrupt(ULONG irq) {
    if (irq >= 16U) return;
    g_PicMask64 &= (uint16_t)~(1U << irq);
    if (irq >= 8U) g_PicMask64 &= (uint16_t)~(1U << 2); /* Unmask cascade IRQ2 */
    HalOutByte(0x21, (uint8_t)(g_PicMask64 & 0xFFU));
    HalOutByte(0xA1, (uint8_t)((g_PicMask64 >> 8) & 0xFFU));
}

ULONGLONG KeQuerySystemTicks(void) {
    return KeGetPcr64()->TickCount;
}

void ExInitializePool(void) {
    g_Pool64Head        = (POOL64_HDR *)g_Pool64;
    g_Pool64Head->Size  = POOL64_SIZE - sizeof(POOL64_HDR);
    g_Pool64Head->Tag   = 0x45455246U;
    g_Pool64Head->InUse = 0;
    g_Pool64Head->Next  = NULL;
}

PVOID ExAllocatePoolWithTag(SIZE_T num_bytes, ULONG tag) {
    if (num_bytes == 0 || !g_Pool64Head) return NULL;
    SIZE_T aligned = (num_bytes + 15U) & ~((SIZE_T)15U);
    for (POOL64_HDR *cur = g_Pool64Head; cur != NULL; cur = cur->Next) {
        if (!cur->InUse && cur->Size >= aligned) {
            if (cur->Size >= aligned + sizeof(POOL64_HDR) + 16U) {
                POOL64_HDR *split = (POOL64_HDR *)((uint8_t *)(cur + 1) + aligned);
                split->Size  = cur->Size - aligned - sizeof(POOL64_HDR);
                split->Tag   = 0x45455246U;
                split->InUse = 0;
                split->Next  = cur->Next;
                cur->Size    = aligned;
                cur->Next    = split;
            }
            cur->InUse = 1;
            cur->Tag   = tag;
            return (PVOID)(cur + 1);
        }
    }
    return NULL;
}

void ExFreePoolWithTag(PVOID ptr, ULONG tag) {
    if (!ptr) return;
    POOL64_HDR *hdr = ((POOL64_HDR *)ptr) - 1;
    if (hdr->InUse && (tag == 0 || hdr->Tag == tag)) {
        hdr->InUse = 0;
        hdr->Tag   = 0x45455246U;
        if (hdr->Next && !hdr->Next->InUse) {
            hdr->Size += sizeof(POOL64_HDR) + hdr->Next->Size;
            hdr->Next  = hdr->Next->Next;
        }
    }
}

void __attribute__((noreturn)) KeBugCheckEx(ULONG code, ULONG p1, ULONG p2, ULONG p3, ULONG p4) {
    Hal64Puts("\n*** STOP: AMD64 BUGCHECK *** Code=");
    Hal64PrintHex(code); Hal64Puts(" P1="); Hal64PrintHex(p1);
    Hal64Puts(" P2="); Hal64PrintHex(p2); Hal64Puts(" P3="); Hal64PrintHex(p3);
    Hal64Puts(" P4="); Hal64PrintHex(p4); Hal64Puts("\n");
    __asm__ __volatile__ ("cli");
    for (;;) __asm__ __volatile__ ("hlt");
}

KIRQL KeGetCurrentIrql(void) {
    uint64_t cr8 = 0;
    __asm__ __volatile__ ("movq %%cr8, %0" : "=r"(cr8));
    return (KIRQL)(cr8 & 0x0FU);
}
