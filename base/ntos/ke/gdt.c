#include "apex_types.h"
#include "apex_arch.h"
#include "apex_ke.h"
#include "apex_ps.h"

typedef struct __attribute__((packed)) _GDT_ENTRY {
    uint16_t LimitLow;
    uint16_t BaseLow;
    uint8_t  BaseMiddle;
    uint8_t  Access;
    uint8_t  Granularity;
    uint8_t  BaseHigh;
} GDT_ENTRY;

typedef struct __attribute__((packed)) _GDTR {
    uint16_t Limit;
    uint32_t Base;
} GDTR;

typedef struct __attribute__((packed)) _KTSS32 {
    uint32_t PrevTaskLink;
    uint32_t Esp0;
    uint16_t Ss0;
    uint16_t Reserved0;
    uint32_t Esp1;
    uint16_t Ss1;
    uint16_t Reserved1;
    uint32_t Esp2;
    uint16_t Ss2;
    uint16_t Reserved2;
    uint32_t Cr3;
    uint32_t Eip;
    uint32_t Eflags;
    uint32_t Eax, Ecx, Edx, Ebx, Esp, Ebp, Esi, Edi;
    uint16_t Es, R1, Cs, R2, Ss, R3, Ds, R4, Fs, R5, Gs, R6;
    uint16_t Ldt, R7, Trap, IoMapBase;
} KTSS32;

extern void KiFlushGdt(const void *gdtr_ptr, uint16_t pcr_sel, uint16_t tss_sel);

static GDT_ENTRY g_Gdt[8];
static GDTR      g_Gdtr;
static KTSS32    g_BspTss;
static uint8_t   g_Ring0TrapStack32[16384] __attribute__((aligned(16)));
static KPCR      g_BspPcr;

static void set_gdt_entry(int idx, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    g_Gdt[idx].BaseLow     = (uint16_t)(base & 0xFFFFU);
    g_Gdt[idx].BaseMiddle  = (uint8_t)((base >> 16) & 0xFFU);
    g_Gdt[idx].BaseHigh    = (uint8_t)((base >> 24) & 0xFFU);
    g_Gdt[idx].LimitLow    = (uint16_t)(limit & 0xFFFFU);
    g_Gdt[idx].Granularity = (uint8_t)(((limit >> 16) & 0x0FU) | (gran & 0xF0U));
    g_Gdt[idx].Access      = access;
}

void KiSetUserTebBase(ULONG teb_linear_addr) {
    /* Update GDT entry 7 (selector 0x38 | RPL 3 = 0x3B) to point to active thread TEB */
    set_gdt_entry(7, teb_linear_addr, 0x0FFFU, 0xF2U, 0x40U);
}

void KiInitializeGdtAndPcr(ULONG kernel_stack_top) {
    uint8_t *p = (uint8_t *)&g_BspTss;
    for (size_t i = 0; i < sizeof(g_BspTss); ++i) p[i] = 0;
    p = (uint8_t *)&g_BspPcr;
    for (size_t i = 0; i < sizeof(g_BspPcr); ++i) p[i] = 0;

    g_BspTss.Ss0       = KGDT_R0_DATA;
    g_BspTss.Esp0      = (uint32_t)(uintptr_t)(g_Ring0TrapStack32 + sizeof(g_Ring0TrapStack32));
    g_BspTss.IoMapBase = (uint16_t)sizeof(KTSS32);

    g_BspPcr.ExceptionList = (PVOID)0xFFFFFFFFU;
    g_BspPcr.StackBase     = (PVOID)kernel_stack_top;
    g_BspPcr.StackLimit    = (PVOID)(kernel_stack_top - 16384U);
    g_BspPcr.Version       = 0x00020001U;
    g_BspPcr.SelfPcr       = &g_BspPcr;
    g_BspPcr.Prcb          = &g_BspPcr.PrcbData;
    g_BspPcr.Irql          = HIGH_LEVEL;
    g_BspPcr.Gdt           = g_Gdt;
    g_BspPcr.Tss           = &g_BspTss;

    g_BspPcr.PrcbData.MajorVersion = 2;
    g_BspPcr.PrcbData.MinorVersion = 0;
    g_BspPcr.PrcbData.Number       = 0;

    set_gdt_entry(0, 0, 0, 0, 0);
    set_gdt_entry(1, 0, 0xFFFFFU, 0x9AU, 0xCFU); /* 0x08: R0 Code */
    set_gdt_entry(2, 0, 0xFFFFFU, 0x92U, 0xCFU); /* 0x10: R0 Data */
    set_gdt_entry(3, 0, 0xFFFFFU, 0xFAU, 0xCFU); /* 0x18: R3 Code */
    set_gdt_entry(4, 0, 0xFFFFFU, 0xF2U, 0xCFU); /* 0x20: R3 Data */
    set_gdt_entry(5, (uint32_t)(uintptr_t)&g_BspTss, sizeof(KTSS32) - 1U, 0x89U, 0x40U); /* 0x28: TSS */
    set_gdt_entry(6, (uint32_t)(uintptr_t)&g_BspPcr, sizeof(KPCR) - 1U, 0x92U, 0x40U);   /* 0x30: KPCR */
    set_gdt_entry(7, 0, 0x0FFFU, 0xF2U, 0x40U);  /* 0x38: R3 TEB */

    g_Gdtr.Limit = (uint16_t)(sizeof(g_Gdt) - 1U);
    g_Gdtr.Base  = (uint32_t)(uintptr_t)g_Gdt;

    KiFlushGdt(&g_Gdtr, KGDT_R0_PCR, KGDT_TSS);
}
