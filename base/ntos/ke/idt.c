#include "apex_types.h"
#include "apex_arch.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_seh.h"
#include "apex_ps.h"
#include "apex_win32k.h"

typedef struct __attribute__((packed)) _IDT_ENTRY {
    uint16_t OffsetLow;
    uint16_t Selector;
    uint8_t  Zero;
    uint8_t  TypeAttr;
    uint16_t OffsetHigh;
} IDT_ENTRY;

typedef struct __attribute__((packed)) _IDTR {
    uint16_t Limit;
    uint32_t Base;
} IDTR;

static IDT_ENTRY g_Idt[256];
static IDTR      g_Idtr;

#define DECL_ISR(n) extern void isr_stub_##n(void)
DECL_ISR(0);  DECL_ISR(1);  DECL_ISR(2);  DECL_ISR(3);
DECL_ISR(4);  DECL_ISR(5);  DECL_ISR(6);  DECL_ISR(7);
DECL_ISR(8);  DECL_ISR(9);  DECL_ISR(10); DECL_ISR(11);
DECL_ISR(12); DECL_ISR(13); DECL_ISR(14); DECL_ISR(15);
DECL_ISR(16); DECL_ISR(17); DECL_ISR(18); DECL_ISR(19);
DECL_ISR(20); DECL_ISR(21); DECL_ISR(22); DECL_ISR(23);
DECL_ISR(24); DECL_ISR(25); DECL_ISR(26); DECL_ISR(27);
DECL_ISR(28); DECL_ISR(29); DECL_ISR(30); DECL_ISR(31);
DECL_ISR(32); DECL_ISR(33); DECL_ISR(34); DECL_ISR(35);
DECL_ISR(36); DECL_ISR(37); DECL_ISR(38); DECL_ISR(39);
DECL_ISR(40); DECL_ISR(41); DECL_ISR(42); DECL_ISR(43);
DECL_ISR(44); DECL_ISR(45); DECL_ISR(46); DECL_ISR(47);

static void set_idt_gate(uint8_t vector, void (*handler)(void), uint8_t type_attr) {
    uint32_t addr = (uint32_t)(uintptr_t)handler;
    g_Idt[vector].OffsetLow  = (uint16_t)(addr & 0xFFFFU);
    g_Idt[vector].Selector   = KGDT_R0_CODE;
    g_Idt[vector].Zero       = 0;
    g_Idt[vector].TypeAttr   = type_attr;
    g_Idt[vector].OffsetHigh = (uint16_t)((addr >> 16) & 0xFFFFU);
}

void KiInitializeIdt(void) {
    void (*const stubs[48])(void) = {
        isr_stub_0,  isr_stub_1,  isr_stub_2,  isr_stub_3,
        isr_stub_4,  isr_stub_5,  isr_stub_6,  isr_stub_7,
        isr_stub_8,  isr_stub_9,  isr_stub_10, isr_stub_11,
        isr_stub_12, isr_stub_13, isr_stub_14, isr_stub_15,
        isr_stub_16, isr_stub_17, isr_stub_18, isr_stub_19,
        isr_stub_20, isr_stub_21, isr_stub_22, isr_stub_23,
        isr_stub_24, isr_stub_25, isr_stub_26, isr_stub_27,
        isr_stub_28, isr_stub_29, isr_stub_30, isr_stub_31,
        isr_stub_32, isr_stub_33, isr_stub_34, isr_stub_35,
        isr_stub_36, isr_stub_37, isr_stub_38, isr_stub_39,
        isr_stub_40, isr_stub_41, isr_stub_42, isr_stub_43,
        isr_stub_44, isr_stub_45, isr_stub_46, isr_stub_47
    };

    for (int i = 0; i < 256; ++i) {
        g_Idt[i].OffsetLow  = 0;
        g_Idt[i].Selector   = 0;
        g_Idt[i].Zero       = 0;
        g_Idt[i].TypeAttr   = 0;
        g_Idt[i].OffsetHigh = 0;
    }

    for (uint8_t i = 0; i < 48; ++i) {
        set_idt_gate(i, stubs[i], 0x8EU);
    }

    /* INT 2Eh (vector 46): DPL = 3 Trap Gate (0xEE) */
    set_idt_gate(0x2EU, isr_stub_46, 0xEEU);

    g_Idtr.Limit = (uint16_t)(sizeof(g_Idt) - 1U);
    g_Idtr.Base  = (uint32_t)(uintptr_t)g_Idt;

    KeGetPcr()->Idt = g_Idt;
    __asm__ __volatile__ ("lidt %0" : : "m"(g_Idtr));
}

void __attribute__((noreturn)) KeBugCheckEx(ULONG code, ULONG p1, ULONG p2, ULONG p3, ULONG p4) {
    __asm__ __volatile__ ("cli");
    KeRaiseIrql(HIGH_LEVEL);

    HalDisplayString("\n*** STOP: KERNEL BUGCHECK ***\n");
    HalDisplayString("  Code: "); HalPrintHex(code); HalDisplayString("\n");
    HalDisplayString("  P1:   "); HalPrintHex(p1);   HalDisplayString("\n");
    HalDisplayString("  P2:   "); HalPrintHex(p2);   HalDisplayString("\n");
    HalDisplayString("  P3:   "); HalPrintHex(p3);   HalDisplayString("\n");
    HalDisplayString("  P4:   "); HalPrintHex(p4);   HalDisplayString("\n");
    HalReturnToFirmware();
    for (;;) {
        __asm__ __volatile__ ("hlt");
    }
}

void KiTrapHandler(PKTRAP_FRAME frame) {
    PKPCR pcr = KeGetPcr();
    pcr->Prcb->InterruptCount++;

    if (frame->Vector == 0x2EU) {
        pcr->Prcb->SystemCalls++;
        KPROCESSOR_MODE prev_mode = ((frame->Cs & 0x3U) == 0x3U) ? UserMode : KernelMode;
        const ULONG *arg_ptr = (const ULONG *)(uintptr_t)frame->Edx;
        frame->Eax = (uint32_t)KiDispatchSystemService(frame->Eax, arg_ptr, prev_mode);
        return;
    }

    if (frame->Vector >= 0x20U && frame->Vector <= 0x2FU) {
        ULONG irq = frame->Vector - 0x20U;
        if (irq == 0U) {
            KeUpdateSystemTime();
        } else if (irq == 1U) {
            Ps2HandleKeyboardIrq();
        } else if (irq == 12U) {
            Ps2HandleMouseIrq();
        }
        HalEndSystemInterrupt(irq);
        return;
    }

    ULONG cr2 = 0;
    if (frame->Vector == 14U) {
        __asm__ __volatile__ ("movl %%cr2, %0" : "=r"(cr2));
    }

    /* Phase 13B: Attempt kernel SEH dispatch before bugcheck */
    if ((frame->Cs & 0x3U) == 0U) {
        uintptr_t resume_ip = 0, resume_arg = 0;
        if (KiTryDispatchSehTrap(frame->Vector, frame->Eip, cr2, frame->ErrCode,
                                 &resume_ip, &resume_arg)) {
            frame->Eip = (uint32_t)resume_ip;
            frame->Eax = (uint32_t)resume_arg;
            return;
        }
    }

    /* Milestone 15 (v0.2.30): Contain Ring 3 hardware exceptions instead of bugchecking kernel */
    if ((frame->Cs & 0x3U) == 0x3U && PsIsInNativeUserMode()) {
        PsAbortCurrentUserFault32(frame->Vector, frame->Eip, frame->ErrCode, cr2);
    }

    ULONG stop_code = ((frame->Cs & 0x3U) == 0x3U)
                          ? BUGCHECK_KERNEL_MODE_EXCEPTION
                          : BUGCHECK_SYSTEM_THREAD_EXCEPTION;
    KeBugCheckEx(stop_code, frame->Vector, frame->Eip, frame->ErrCode, cr2);
}
