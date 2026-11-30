#ifndef APEX_ARCH_H
#define APEX_ARCH_H

#include "apex_types.h"

/* GDT Segment Selectors (Flat 4 GB Ring 0 / Ring 3 + KPCR FS + TSS) */
#define KGDT_NULL       0x00U
#define KGDT_R0_CODE    0x08U
#define KGDT_R0_DATA    0x10U
#define KGDT_R3_CODE    0x18U
#define KGDT_R3_DATA    0x20U
#define KGDT_TSS        0x28U
#define KGDT_R0_PCR     0x30U
#define KGDT_R3_TEB     0x38U

/* Standardized x86 Trap Frame pushed by ISR / Syscall stubs (Contract Section 13.1) */
typedef struct __attribute__((packed)) _KTRAP_FRAME {
    uint32_t Gs;
    uint32_t Fs;
    uint32_t Es;
    uint32_t Ds;
    uint32_t Edi;
    uint32_t Esi;
    uint32_t Ebp;
    uint32_t DummyEsp;
    uint32_t Ebx;
    uint32_t Edx;
    uint32_t Ecx;
    uint32_t Eax;
    uint32_t Vector;
    uint32_t ErrCode;
    uint32_t Eip;
    uint32_t Cs;
    uint32_t Eflags;
    uint32_t HardwareEsp;
    uint32_t HardwareSs;
} KTRAP_FRAME, *PKTRAP_FRAME;

/* Forward declarations */
struct _KTHREAD;
struct _KPROCESS;

/* Kernel Processor Control Block (KPRCB) */
typedef struct _KPRCB {
    USHORT           MinorVersion;
    USHORT           MajorVersion;
    struct _KTHREAD *CurrentThread;
    struct _KTHREAD *NextThread;
    struct _KTHREAD *IdleThread;
    UCHAR            Number;
    UCHAR            Reserved[3];
    ULONG            InterruptCount;
    ULONG            SystemCalls;
    ULONG            ContextSwitches;
    ULONG            TickCount;
} KPRCB, *PKPRCB;

/* Kernel Processor Control Region (KPCR) anchored at Ring 0 FS:[0x00] */
typedef struct _KPCR {
    PVOID          ExceptionList;    /* 0x00 */
    PVOID          StackBase;        /* 0x04 */
    PVOID          StackLimit;       /* 0x08 */
    PVOID          SubSystemTib;     /* 0x0C */
    ULONG          Version;          /* 0x10 */
    PVOID          UserReserved;     /* 0x14 */
    struct _KPCR  *SelfPcr;          /* 0x18 */
    PKPRCB         Prcb;             /* 0x1C */
    KIRQL          Irql;             /* 0x20 */
    UCHAR          Padding[3];       /* 0x21 */
    ULONG          IRR;              /* 0x24 */
    ULONG          IrrActive;        /* 0x28 */
    ULONG          IDR;              /* 0x2C */
    PVOID          Idt;              /* 0x30 */
    PVOID          Gdt;              /* 0x34 */
    PVOID          Tss;              /* 0x38 */
    KPRCB          PrcbData;
} KPCR, *PKPCR;

/* Mandatory x86 PEB binary layout (Contract Section 13.4) */
typedef struct _PEB {
    UCHAR  InheritedAddressSpace;    /* 0x00 */
    UCHAR  ReadImageFileExecOptions; /* 0x01 */
    UCHAR  BeingDebugged;            /* 0x02 */
    UCHAR  SpareBool;                /* 0x03 */
    PVOID  Mutant;                   /* 0x04 */
    PVOID  ImageBaseAddress;         /* 0x08 */
    PVOID  Ldr;                      /* 0x0C */
    PVOID  ProcessParameters;        /* 0x10 */
    PVOID  SubSystemData;            /* 0x14 */
    PVOID  ProcessHeap;              /* 0x18 */
    PVOID  FastPebLock;              /* 0x1C */
    PVOID  KernelCallbackTable;      /* 0x20 */
} PEB, *PPEB;

/* Mandatory x86 TEB binary layout anchored at Ring 3 FS:[0x00] (Contract Section 13.4) */
typedef struct _TEB {
    PVOID     ExceptionList;             /* 0x00 */
    PVOID     StackBase;                 /* 0x04 */
    PVOID     StackLimit;                /* 0x08 */
    PVOID     SubSystemTib;              /* 0x0C */
    ULONG     FiberData;                 /* 0x10 */
    PVOID     ArbitraryUserPointer;      /* 0x14 */
    struct _TEB *Self;                   /* 0x18 */
    PVOID     EnvironmentPointer;        /* 0x1C */
    ULONG     UniqueProcess;             /* 0x20 */
    ULONG     UniqueThread;              /* 0x24 */
    PVOID     ActiveRpcHandle;           /* 0x28 */
    PVOID     ThreadLocalStoragePointer; /* 0x2C */
    PPEB      ProcessEnvironmentBlock;   /* 0x30 */
    ULONG     LastErrorValue;            /* 0x34 */
    UCHAR     ReservedPad[0xE10 - 0x38]; /* 0x38 .. 0xE0F */
    PVOID     TlsSlots[64];              /* 0xE10 .. 0xF0F */
} TEB, *PTEB;

/* Compile-time ABI verification against Section 13.4 */
_Static_assert(offsetof(TEB, ExceptionList)             == 0x00,  "TEB.ExceptionList must be at FS:[0x00]");
_Static_assert(offsetof(TEB, StackBase)                 == 0x04,  "TEB.StackBase must be at FS:[0x04]");
_Static_assert(offsetof(TEB, StackLimit)                == 0x08,  "TEB.StackLimit must be at FS:[0x08]");
_Static_assert(offsetof(TEB, Self)                      == 0x18,  "TEB.Self must be at FS:[0x18]");
_Static_assert(offsetof(TEB, UniqueProcess)             == 0x20,  "TEB.UniqueProcess must be at FS:[0x20]");
_Static_assert(offsetof(TEB, UniqueThread)              == 0x24,  "TEB.UniqueThread must be at FS:[0x24]");
_Static_assert(offsetof(TEB, ThreadLocalStoragePointer) == 0x2C,  "TEB.TLS must be at FS:[0x2C]");
_Static_assert(offsetof(TEB, ProcessEnvironmentBlock)   == 0x30,  "TEB.PEB must be at FS:[0x30]");
_Static_assert(offsetof(TEB, LastErrorValue)            == 0x34,  "TEB.LastErrorValue must be at FS:[0x34]");
_Static_assert(offsetof(TEB, TlsSlots)                  == 0xE10, "TEB.TlsSlots must be at FS:[0xE10]");

_Static_assert(offsetof(PEB, BeingDebugged)             == 0x02,  "PEB.BeingDebugged must be at +0x02");
_Static_assert(offsetof(PEB, ImageBaseAddress)          == 0x08,  "PEB.ImageBaseAddress must be at +0x08");
_Static_assert(offsetof(PEB, Ldr)                       == 0x0C,  "PEB.Ldr must be at +0x0C");
_Static_assert(offsetof(PEB, ProcessParameters)         == 0x10,  "PEB.ProcessParameters must be at +0x10");
_Static_assert(offsetof(PEB, ProcessHeap)               == 0x18,  "PEB.ProcessHeap must be at +0x18");

static inline PKPCR KeGetPcr(void) {
    PKPCR pcr;
    __asm__ __volatile__ ("movl %%fs:0x18, %0" : "=r"(pcr));
    return pcr;
}

#endif /* APEX_ARCH_H */
