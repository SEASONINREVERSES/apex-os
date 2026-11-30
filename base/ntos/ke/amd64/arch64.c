#include "apex_types.h"
#include "apex_ke.h"
#include "apex_seh.h"
#include "apex_io.h"
#include "apex_cm.h"
#include "apex_win32k.h"
#include "arch/amd64/apex_arch64.h"

#define COM1_PORT           0x3F8U
#define FAT_POOL_TAG        0x33544146U

#define IA32_STAR           0xC0000081U
#define IA32_LSTAR          0xC0000082U
#define IA32_FMASK          0xC0000084U
#define IA32_GS_BASE        0xC0000101U
#define IA32_KERNEL_GS_BASE 0xC0000102U

extern void KiFlushGdt64(const void *gdtr, uint16_t tss_sel);
extern void KiEnableSse64(void);
extern void KiSystemCall64Entry(void);
extern NTSTATUS KiEnterUserMode64(uint64_t entry_rip, uint64_t user_rsp, uint64_t *return_ctx);
extern void __attribute__((noreturn)) KiReturnFromUserMode64(const uint64_t *return_ctx, NTSTATUS exit_status);
extern void Win32kSetWindowTextLines(HWND hwnd, PCSTR l1, PCSTR l2, PCSTR l3);

#define DECL_ISR64(n) extern void isr64_stub_##n(void)
DECL_ISR64(0);  DECL_ISR64(1);  DECL_ISR64(2);  DECL_ISR64(3);
DECL_ISR64(4);  DECL_ISR64(5);  DECL_ISR64(6);  DECL_ISR64(7);
DECL_ISR64(8);  DECL_ISR64(9);  DECL_ISR64(10); DECL_ISR64(11);
DECL_ISR64(12); DECL_ISR64(13); DECL_ISR64(14); DECL_ISR64(15);
DECL_ISR64(16); DECL_ISR64(17); DECL_ISR64(18); DECL_ISR64(19);
DECL_ISR64(32); DECL_ISR64(33); DECL_ISR64(44);

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ __volatile__ ("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t val;
    __asm__ __volatile__ ("inb %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}
static inline void wrmsr64(uint32_t msr, uint64_t val) {
    uint32_t lo = (uint32_t)(val & 0xFFFFFFFFU);
    uint32_t hi = (uint32_t)(val >> 32);
    __asm__ __volatile__ ("wrmsr" : : "c"(msr), "a"(lo), "d"(hi));
}

void Hal64InitSerial(void) {
    outb(COM1_PORT + 1, 0x00);
    outb(COM1_PORT + 3, 0x80);
    outb(COM1_PORT + 0, 0x01);
    outb(COM1_PORT + 1, 0x00);
    outb(COM1_PORT + 3, 0x03);
    outb(COM1_PORT + 2, 0xC7);
    outb(COM1_PORT + 4, 0x0B);
}

void Hal64PutChar(char c) {
    if (c == '\n') {
        while ((inb(COM1_PORT + 5) & 0x20U) == 0) {}
        outb(COM1_PORT, '\r');
    }
    while ((inb(COM1_PORT + 5) & 0x20U) == 0) {}
    outb(COM1_PORT, (uint8_t)c);
}

void Hal64Puts(PCSTR s) {
    if (!s) return;
    while (*s) Hal64PutChar(*s++);
}

void Hal64PrintHex(uint64_t val) {
    static const char hex[] = "0123456789ABCDEF";
    Hal64Puts("0x");
    for (int sh = 60; sh >= 0; sh -= 4) {
        Hal64PutChar(hex[(val >> sh) & 0xFU]);
    }
}

void Hal64PrintDec(uint64_t val) {
    char buf[24];
    int i = 0;
    if (val == 0) { Hal64PutChar('0'); return; }
    while (val > 0 && i < 23) { buf[i++] = (char)('0' + (val % 10ULL)); val /= 10ULL; }
    while (i > 0) Hal64PutChar(buf[--i]);
}

char Hal64ReadSerialChar(void) {
    while ((inb(COM1_PORT + 5) & 0x01U) == 0) {
        __asm__ __volatile__ ("hlt");
    }
    return (char)inb(COM1_PORT);
}

void Hal64InitPicAndPit(ULONG hz) {
    outb(0x20, 0x11); outb(0x80, 0);
    outb(0xA0, 0x11); outb(0x80, 0);
    outb(0x21, 0x20); outb(0x80, 0);
    outb(0xA1, 0x28); outb(0x80, 0);
    outb(0x21, 0x04); outb(0x80, 0);
    outb(0xA1, 0x02); outb(0x80, 0);
    outb(0x21, 0x01); outb(0x80, 0);
    outb(0xA1, 0x01); outb(0x80, 0);
    outb(0x21, 0xFE);
    outb(0xA1, 0xFF);

    ULONG div = 1193182U / (hz ? hz : 100U);
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(div & 0xFFU));
    outb(0x40, (uint8_t)((div >> 8) & 0xFFU));
}

void Hal64EndInterrupt(ULONG irq) {
    if (irq >= 8U) outb(0xA0, 0x20);
    outb(0x20, 0x20);
}

KIRQL KeRaiseIrql64(KIRQL new_irql) {
    uint64_t old_cr8 = 0;
    __asm__ __volatile__ ("movq %%cr8, %0" : "=r"(old_cr8));
    uint64_t tgt = (uint64_t)(new_irql & 0x0FU);
    if (tgt > old_cr8) __asm__ __volatile__ ("movq %0, %%cr8" : : "r"(tgt));
    return (KIRQL)old_cr8;
}

void KeLowerIrql64(KIRQL old_irql) {
    uint64_t tgt = (uint64_t)(old_irql & 0x0FU);
    __asm__ __volatile__ ("movq %0, %%cr8" : : "r"(tgt));
}

typedef struct __attribute__((packed)) _TSS64 {
    uint32_t Reserved0;
    uint64_t Rsp0, Rsp1, Rsp2;
    uint64_t Reserved1;
    uint64_t Ist[7];
    uint64_t Reserved2;
    uint16_t Reserved3, IoMapBase;
} TSS64;

typedef struct __attribute__((packed)) _GDTR64 { uint16_t Limit; uint64_t Base; } GDTR64;
typedef struct __attribute__((packed)) _IDT_ENTRY64 {
    uint16_t OffsetLow, Selector;
    uint8_t  Ist, TypeAttr;
    uint16_t OffsetMid;
    uint32_t OffsetHigh, Zero;
} IDT_ENTRY64;
typedef struct __attribute__((packed)) _IDTR64 { uint16_t Limit; uint64_t Base; } IDTR64;

static uint64_t    g_Gdt64[7];
static GDTR64      g_Gdtr64;
static TSS64       g_Tss64;
static IDT_ENTRY64 g_Idt64[256];
static IDTR64      g_Idtr64;
static KPCR64      g_BspPcr64;
static uint64_t    g_NativeReturnCtx64[8];
static BOOLEAN     g_InUser64 = FALSE;

static void set_idt64_gate(uint8_t vec, void (*fn)(void)) {
    uint64_t addr = (uint64_t)(uintptr_t)fn;
    g_Idt64[vec].OffsetLow  = (uint16_t)(addr & 0xFFFFU);
    g_Idt64[vec].Selector   = KGDT64_R0_CODE;
    g_Idt64[vec].Ist        = 0;
    g_Idt64[vec].TypeAttr   = 0x8EU;
    g_Idt64[vec].OffsetMid  = (uint16_t)((addr >> 16) & 0xFFFFU);
    g_Idt64[vec].OffsetHigh = (uint32_t)((addr >> 32) & 0xFFFFFFFFU);
    g_Idt64[vec].Zero       = 0;
}

void KiInitializeArch64(uint64_t kernel_stack_top) {
    g_Gdt64[0] = 0x0000000000000000ULL;
    g_Gdt64[1] = 0x00AF9A000000FFFFULL;
    g_Gdt64[2] = 0x00CF92000000FFFFULL;
    g_Gdt64[3] = 0x00CFF2000000FFFFULL;
    g_Gdt64[4] = 0x00AFFA000000FFFFULL;

    uint8_t *p = (uint8_t *)&g_Tss64;
    for (size_t i = 0; i < sizeof(g_Tss64); ++i) p[i] = 0;
    g_Tss64.Rsp0      = kernel_stack_top;
    g_Tss64.IoMapBase = (uint16_t)sizeof(TSS64);

    uint64_t tss_base = (uint64_t)(uintptr_t)&g_Tss64;
    uint64_t tss_lim  = sizeof(TSS64) - 1ULL;
    g_Gdt64[5] = (tss_lim & 0xFFFFULL) |
                 ((tss_base & 0xFFFFFFULL) << 16) |
                 (0x89ULL << 40) |
                 (((tss_lim >> 16) & 0xFULL) << 48) |
                 (((tss_base >> 24) & 0xFFULL) << 56);
    g_Gdt64[6] = (tss_base >> 32) & 0xFFFFFFFFULL;

    g_Gdtr64.Limit = (uint16_t)(sizeof(g_Gdt64) - 1U);
    g_Gdtr64.Base  = (uint64_t)(uintptr_t)g_Gdt64;
    KiFlushGdt64(&g_Gdtr64, KGDT64_TSS);

    p = (uint8_t *)&g_BspPcr64;
    for (size_t i = 0; i < sizeof(g_BspPcr64); ++i) p[i] = 0;
    g_BspPcr64.Self       = (uint64_t)(uintptr_t)&g_BspPcr64;
    g_BspPcr64.StackBase  = kernel_stack_top;
    g_BspPcr64.StackLimit = kernel_stack_top - 16384ULL;
    g_BspPcr64.KernelRsp  = kernel_stack_top - 256ULL;

    wrmsr64(IA32_GS_BASE,        (uint64_t)(uintptr_t)&g_BspPcr64);
    wrmsr64(IA32_KERNEL_GS_BASE, 0ULL);

    uint64_t star = ((uint64_t)0x0010U << 48) | ((uint64_t)0x0008U << 32);
    wrmsr64(IA32_STAR,  star);
    wrmsr64(IA32_LSTAR, (uint64_t)(uintptr_t)KiSystemCall64Entry);
    wrmsr64(IA32_FMASK, 0x00000200ULL);

    void (*const stubs[20])(void) = {
        isr64_stub_0,  isr64_stub_1,  isr64_stub_2,  isr64_stub_3,
        isr64_stub_4,  isr64_stub_5,  isr64_stub_6,  isr64_stub_7,
        isr64_stub_8,  isr64_stub_9,  isr64_stub_10, isr64_stub_11,
        isr64_stub_12, isr64_stub_13, isr64_stub_14, isr64_stub_15,
        isr64_stub_16, isr64_stub_17, isr64_stub_18, isr64_stub_19
    };
    for (uint8_t i = 0; i < 20; ++i) set_idt64_gate(i, stubs[i]);
    set_idt64_gate(32, isr64_stub_32); /* IRQ0: PIT */
    set_idt64_gate(33, isr64_stub_33); /* IRQ1: Keyboard */
    set_idt64_gate(44, isr64_stub_44); /* IRQ12: Mouse */

    g_Idtr64.Limit = (uint16_t)(sizeof(g_Idt64) - 1U);
    g_Idtr64.Base  = (uint64_t)(uintptr_t)g_Idt64;
    __asm__ __volatile__ ("lidt %0" : : "m"(g_Idtr64));
    KiEnableSse64();
    Hal64Puts("[CPU64] Ring 3 SSE/SSE2 enabled (CR4.OSFXSR|OSXMMEXCPT, MXCSR=0x1F80).\n");
}

void KiSetUserTebGs64(uint64_t teb64_va) {
    wrmsr64(IA32_KERNEL_GS_BASE, teb64_va);
}

PKPCR64 KeGetPcr64(void) {
    return &g_BspPcr64;
}

void KiTrapHandler64(PKTRAP_FRAME64 frame) {
    g_BspPcr64.InterruptCount++;
    if (frame->Vector == 32ULL) {
        g_BspPcr64.TickCount++;
        Hal64EndInterrupt(0);
        return;
    }
    if (frame->Vector == 33ULL) {
        Ps2HandleKeyboardIrq();
        Hal64EndInterrupt(1);
        return;
    }
    if (frame->Vector == 44ULL) {
        Ps2HandleMouseIrq();
        Hal64EndInterrupt(12);
        return;
    }
    uint64_t cr2 = 0;
    if (frame->Vector == 14ULL) __asm__ __volatile__ ("movq %%cr2, %0" : "=r"(cr2));

    /* Phase 13B: Attempt kernel SEH dispatch before bugcheck */
    if ((frame->Cs & 0x3ULL) == 0ULL) {
        uintptr_t resume_ip = 0, resume_arg = 0;
        if (KiTryDispatchSehTrap((ULONG)frame->Vector, (uintptr_t)frame->Rip,
                                 (uintptr_t)cr2, (ULONG)frame->ErrCode,
                                 &resume_ip, &resume_arg)) {
            frame->Rip = (uint64_t)resume_ip;
            frame->Rdi = (uint64_t)resume_arg;
            return;
        }
    }

    ULONG stop_code = g_InUser64 ? BUGCHECK_KERNEL_MODE_EXCEPTION : BUGCHECK_SYSTEM_THREAD_EXCEPTION;
    Hal64Puts("\n*** STOP: AMD64 KERNEL EXCEPTION (Code=");
    Hal64PrintHex(stop_code);
    Hal64Puts(") ***\n  Vector=");
    Hal64PrintHex(frame->Vector);
    Hal64Puts(" RIP="); Hal64PrintHex(frame->Rip);
    Hal64Puts(" Err="); Hal64PrintHex(frame->ErrCode);
    Hal64Puts(" CR2="); Hal64PrintHex(cr2); Hal64Puts("\n");
    __asm__ __volatile__ ("cli");
    for (;;) __asm__ __volatile__ ("hlt");
}

NTSTATUS KiDispatchSyscall64(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    g_BspPcr64.SystemCalls++;

    /* Shadow SSDT Table 1 (0x1000+): Kernel Graphics & Windowing Engine */
    if ((ordinal & 0x3000ULL) == 0x1000ULL) {
        switch (ordinal) {
            case 0x1000ULL: /* NtUserCreateWindowEx64 */
                if (a0 == 0 || a0 >= MM_USER_PROBE_ADDRESS64) return STATUS_ACCESS_VIOLATION;
                return (NTSTATUS)Win32kCreateWindow((PCSTR)(uintptr_t)a0,
                                                    (LONG)(a1 & 0xFFFFU), (LONG)(a1 >> 16),
                                                    (LONG)(a2 & 0xFFFFU), (LONG)(a2 >> 16),
                                                    (ULONG)a3);
            case 0x1001ULL: /* NtUserDestroyWindow64 */
                Win32kDestroyWindow((HWND)a0);
                return STATUS_SUCCESS;
            case 0x1002ULL: /* NtUserSetWindowLines64 */
                if ((a1 && a1 >= MM_USER_PROBE_ADDRESS64) ||
                    (a2 && a2 >= MM_USER_PROBE_ADDRESS64) ||
                    (a3 && a3 >= MM_USER_PROBE_ADDRESS64)) return STATUS_ACCESS_VIOLATION;
                Win32kSetWindowTextLines((HWND)a0,
                                         (PCSTR)(uintptr_t)a1,
                                         (PCSTR)(uintptr_t)a2,
                                         (PCSTR)(uintptr_t)a3);
                return STATUS_SUCCESS;
            case 0x1003ULL: /* NtUserCompositeDesktop64 */
                Win32kCompositeDesktop();
                return STATUS_SUCCESS;
            case 0x1004ULL: /* NtGdiPatBlt64 */
                EngFillRect((LONG)(a0 & 0xFFFFU), (LONG)(a0 >> 16),
                            (LONG)(a1 & 0xFFFFU), (LONG)(a1 >> 16), (uint32_t)a2);
                return STATUS_SUCCESS;
            case 0x1005ULL: /* NtGdiTextOut64 */
                if (a1 == 0 || a1 >= MM_USER_PROBE_ADDRESS64) return STATUS_ACCESS_VIOLATION;
                EngDrawText((LONG)(a0 & 0xFFFFU), (LONG)(a0 >> 16),
                            (PCSTR)(uintptr_t)a1, (uint32_t)a2, (uint32_t)a3);
                return STATUS_SUCCESS;
            default:
                return STATUS_INVALID_SYSTEM_SERVICE;
        }
    }

    /* Primary SSDT Table 0 (Executive) */
    switch (ordinal & 0x0FFFULL) {
        case SYSCALL64_DISPLAY_STRING: {
            volatile NTSTATUS st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForRead((const void *)(uintptr_t)a0, 1U, 1U);
                Hal64Puts((PCSTR)(uintptr_t)a0);
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                st = ApexGetExceptionCode();
            } APEX_END;
            return st;
        }

        case SYSCALL64_QUERY_SYSTEM_TIME: {
            volatile NTSTATUS st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a0, sizeof(uint64_t), 8U);
                *(uint64_t *)(uintptr_t)a0 = g_BspPcr64.TickCount;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                st = ApexGetExceptionCode();
            } APEX_END;
            return st;
        }

        case SYSCALL64_ALLOC_VM:
            if (a0 == 0 || a0 >= MM_USER_PROBE_ADDRESS64 || a1 == 0 || a1 > (16ULL * 1024ULL * 1024ULL)) {
                return STATUS_INVALID_PARAMETER;
            }
            return Mm64AllocUserRegion(a0, a1, 0x07ULL);

        case SYSCALL64_TERMINATE_PROCESS:
            Ps64TerminateCurrentNative((NTSTATUS)a1);

        case SYSCALL64_READ_CONSOLE_CHAR: {
            volatile NTSTATUS st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a0, 1U, 1U);
                *(char *)(uintptr_t)a0 = Hal64ReadSerialChar();
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                st = ApexGetExceptionCode();
            } APEX_END;
            return st;
        }

        case SYSCALL64_LIST_DIRECTORY:
            if (a0 == 0 || a0 >= MM_USER_PROBE_ADDRESS64) return STATUS_ACCESS_VIOLATION;
            return Fat32ListDirectory((PCSTR)(uintptr_t)a0);

        case SYSCALL64_READ_FILE_TEXT: {
            if (a0 == 0 || a0 >= MM_USER_PROBE_ADDRESS64 ||
                a1 == 0 || a1 >= MM_USER_PROBE_ADDRESS64 || a2 == 0) {
                return STATUS_ACCESS_VIOLATION;
            }
            uint8_t *buf = NULL;
            SIZE_T   sz  = 0;
            NTSTATUS st = Fat32ReadWholeFile((PCSTR)(uintptr_t)a0, &buf, &sz);
            if (!NT_SUCCESS(st)) return st;
            SIZE_T copy_len = (sz < a2) ? sz : a2;
            char *dst = (char *)(uintptr_t)a1;
            for (SIZE_T i = 0; i < copy_len; ++i) dst[i] = (char)buf[i];
            dst[copy_len] = '\0';
            ExFreePoolWithTag(buf, FAT_POOL_TAG);
            return (NTSTATUS)copy_len;
        }

        case SYSCALL64_QUERY_REG_VALUE: {
            if (a0 == 0 || a0 >= MM_USER_PROBE_ADDRESS64 ||
                a1 == 0 || a1 >= MM_USER_PROBE_ADDRESS64 ||
                a2 == 0 || a2 >= MM_USER_PROBE_ADDRESS64 ||
                a3 == 0 || a3 >= MM_USER_PROBE_ADDRESS64) {
                return STATUS_ACCESS_VIOLATION;
            }
            ULONG type = 0;
            ULONG len32 = (ULONG)(*(uint64_t *)(uintptr_t)a3);
            NTSTATUS st = CmQueryValue((PCSTR)(uintptr_t)a0,
                                       (PCSTR)(uintptr_t)a1,
                                       &type,
                                       (PVOID)(uintptr_t)a2,
                                       &len32);
            *(uint64_t *)(uintptr_t)a3 = (uint64_t)len32;
            return st;
        }

        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}

NTSTATUS Ps64RunNativePeImage(const uint8_t *raw_pe, SIZE_T raw_size, PCSTR name, NTSTATUS *out_exit) {
    PE64_LOADED_IMAGE pe;
    NTSTATUS st = Pe64LoadImage(raw_pe, raw_size, &pe);
    if (!NT_SUCCESS(st)) return st;

    const uint64_t user_stack_base = 0x0000000000800000ULL;
    const uint64_t user_stack_size = 0x0000000000004000ULL;
    const uint64_t user_peb_va     = 0x000000007FFE0000ULL;
    const uint64_t user_teb_va     = 0x000000007FFDF000ULL;

    st = Mm64AllocUserRegion(user_stack_base - user_stack_size, user_stack_size, 0x07ULL);
    if (!NT_SUCCESS(st)) return st;
    st = Mm64AllocUserRegion(user_peb_va, PAGE_SIZE, 0x07ULL);
    if (!NT_SUCCESS(st)) return st;
    st = Mm64AllocUserRegion(user_teb_va, PAGE_SIZE, 0x07ULL);
    if (!NT_SUCCESS(st)) return st;

    PPEB64 peb = (PPEB64)(uintptr_t)user_peb_va;
    peb->BeingDebugged    = 0;
    peb->ImageBaseAddress = pe.ImageBase;

    PTEB64 teb = (PTEB64)(uintptr_t)user_teb_va;
    teb->ExceptionList           = 0xFFFFFFFFFFFFFFFFULL;
    teb->StackBase               = user_stack_base;
    teb->StackLimit              = user_stack_base - user_stack_size;
    teb->Self                    = user_teb_va;
    teb->UniqueProcess           = 8ULL;
    teb->UniqueThread            = 9ULL;
    teb->ProcessEnvironmentBlock = user_peb_va;
    teb->LastErrorValue          = 0;

    KiSetUserTebGs64(user_teb_va);

    Hal64Puts("[PS64] Launching Ring 3 PE32+ '");
    Hal64Puts(name ? name : "native64.exe");
    Hal64Puts("' Entry="); Hal64PrintHex(pe.EntryPoint); Hal64Puts("\n");

    g_InUser64 = TRUE;
    NTSTATUS exit_st = KiEnterUserMode64(pe.EntryPoint, user_stack_base - 32ULL, g_NativeReturnCtx64);
    g_InUser64 = FALSE;

    if (out_exit) *out_exit = exit_st;
    return STATUS_SUCCESS;
}

void __attribute__((noreturn)) Ps64TerminateCurrentNative(NTSTATUS exit_status) {
    if (g_InUser64) KiReturnFromUserMode64(g_NativeReturnCtx64, exit_status);
    __asm__ __volatile__ ("cli");
    for (;;) __asm__ __volatile__ ("hlt");
}
