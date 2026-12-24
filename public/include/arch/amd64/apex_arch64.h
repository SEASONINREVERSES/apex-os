#ifndef APEX_ARCH64_H
#define APEX_ARCH64_H
#include "apex_types.h"

#define DIRECT_PHYS_MAP_BASE          0xFFFF800000000000ULL
#define KERNEL_TEXT_BASE              0xFFFFFFFF80000000ULL
#define MM_USER_PROBE_ADDRESS64       0x00007FFFFFFF0000ULL
#define PAGE64_PRESENT                0x0000000000000001ULL
#define PAGE64_RW                     0x0000000000000002ULL
#define PAGE64_USER                   0x0000000000000004ULL
#define PAGE64_NX                     0x8000000000000000ULL

/* GDT Selectors matching IA32_STAR (STAR[47:32]=0x08, STAR[63:48]=0x10) */
#define KGDT64_NULL     0x00U
#define KGDT64_R0_CODE  0x08U
#define KGDT64_R0_DATA  0x10U
#define KGDT64_R3_DATA  0x18U /* RPL3 = 0x1B */
#define KGDT64_R3_CODE  0x20U /* RPL3 = 0x23 */
#define KGDT64_TSS      0x28U /* 16-byte system descriptor */

/* 64-bit Trap Frame */
typedef struct __attribute__((packed)) _KTRAP_FRAME64 {
    uint64_t R15, R14, R13, R12, R11, R10, R9, R8;
    uint64_t Rdi, Rsi, Rbp, Rbx, Rdx, Rcx, Rax;
    uint64_t Vector, ErrCode;
    uint64_t Rip, Cs, Rflags, Rsp, Ss;
} KTRAP_FRAME64, *PKTRAP_FRAME64;

_Static_assert(sizeof(KTRAP_FRAME64) == 176, "KTRAP_FRAME64 must be 176 bytes (22 qwords)");
_Static_assert(offsetof(KTRAP_FRAME64, Rax) == 112, "KTRAP_FRAME64.Rax offset must match arch64_asm.S");
_Static_assert(offsetof(KTRAP_FRAME64, Rip) == 136, "KTRAP_FRAME64.Rip offset must match arch64_asm.S");

/* 64-bit KPCR anchored at IA32_KERNEL_GS_BASE (Ring 0 GS:[0x00]) */
typedef struct _KPCR64 {
    uint64_t ExceptionList;       /* 0x00 */
    uint64_t StackBase;           /* 0x08 */
    uint64_t StackLimit;          /* 0x10 */
    uint64_t Self;                /* 0x18 */
    uint64_t KernelRsp;           /* 0x20: scratch RSP for SYSCALL entry */
    uint64_t UserRspScratch;      /* 0x28: scratch user RSP on SYSCALL */
    uint64_t InterruptCount;      /* 0x30 */
    uint64_t SystemCalls;         /* 0x38 */
    uint64_t TickCount;           /* 0x40 */
    uint8_t  Irql;                /* 0x48 */
    uint8_t  CpuNumber;           /* 0x49 */
    uint8_t  Pad[6];
} KPCR64, *PKPCR64;

/* Mandatory amd64 PEB64 binary layout */
typedef struct _PEB64 {
    UCHAR    InheritedAddressSpace;    /* 0x00 */
    UCHAR    ReadImageFileExecOptions; /* 0x01 */
    UCHAR    BeingDebugged;            /* 0x02 */
    UCHAR    BitField;                 /* 0x03 */
    UCHAR    Pad0[4];                  /* 0x04 */
    uint64_t Mutant;                   /* 0x08 */
    uint64_t ImageBaseAddress;         /* 0x10 */
    uint64_t Ldr;                      /* 0x18 */
    uint64_t ProcessParameters;        /* 0x20 */
    uint64_t SubSystemData;            /* 0x28 */
    uint64_t ProcessHeap;              /* 0x30 */
    uint64_t FastPebLock;              /* 0x38 */
    uint64_t AtlThunkSListPtr;         /* 0x40 */
    uint64_t IFEOKey;                  /* 0x48 */
    uint64_t CrossProcessFlags;        /* 0x50 */
    uint64_t KernelCallbackTable;      /* 0x58 */
} PEB64, *PPEB64;

/* Mandatory amd64 TEB64 binary layout anchored at Ring 3 GS:[0x00] */
typedef struct _TEB64 {
    uint64_t ExceptionList;             /* 0x00 */
    uint64_t StackBase;                 /* 0x08 */
    uint64_t StackLimit;                /* 0x10 */
    uint64_t SubSystemTib;              /* 0x18 */
    uint64_t FiberData;                 /* 0x20 */
    uint64_t ArbitraryUserPointer;      /* 0x28 */
    uint64_t Self;                      /* 0x30 */
    uint64_t EnvironmentPointer;        /* 0x38 */
    uint64_t UniqueProcess;             /* 0x40 */
    uint64_t UniqueThread;              /* 0x48 */
    uint64_t ActiveRpcHandle;           /* 0x50 */
    uint64_t ThreadLocalStoragePointer; /* 0x58 */
    uint64_t ProcessEnvironmentBlock;   /* 0x60 */
    uint32_t LastErrorValue;            /* 0x68 */
    uint8_t  ReservedPad[0x1480 - 0x6C];/* 0x6C .. 0x147F */
    uint64_t TlsSlots[64];              /* 0x1480 .. 0x167F */
} TEB64, *PTEB64;

/* Compile-time amd64 ABI assertions */
_Static_assert(offsetof(TEB64, ExceptionList)             == 0x00,   "TEB64.ExceptionList must be GS:[0x00]");
_Static_assert(offsetof(TEB64, StackBase)                 == 0x08,   "TEB64.StackBase must be GS:[0x08]");
_Static_assert(offsetof(TEB64, StackLimit)                == 0x10,   "TEB64.StackLimit must be GS:[0x10]");
_Static_assert(offsetof(TEB64, Self)                      == 0x30,   "TEB64.Self must be GS:[0x30]");
_Static_assert(offsetof(TEB64, UniqueProcess)             == 0x40,   "TEB64.UniqueProcess must be GS:[0x40]");
_Static_assert(offsetof(TEB64, UniqueThread)              == 0x48,   "TEB64.UniqueThread must be GS:[0x48]");
_Static_assert(offsetof(TEB64, ThreadLocalStoragePointer) == 0x58,   "TEB64.TLS must be GS:[0x58]");
_Static_assert(offsetof(TEB64, ProcessEnvironmentBlock)   == 0x60,   "TEB64.PEB must be GS:[0x60]");
_Static_assert(offsetof(TEB64, LastErrorValue)            == 0x68,   "TEB64.LastErrorValue must be GS:[0x68]");
_Static_assert(offsetof(TEB64, TlsSlots)                  == 0x1480, "TEB64.TlsSlots must be GS:[0x1480]");

_Static_assert(offsetof(PEB64, BeingDebugged)             == 0x02,   "PEB64.BeingDebugged must be +0x02");
_Static_assert(offsetof(PEB64, ImageBaseAddress)          == 0x10,   "PEB64.ImageBaseAddress must be +0x10");
_Static_assert(offsetof(PEB64, Ldr)                       == 0x18,   "PEB64.Ldr must be +0x18");
_Static_assert(offsetof(PEB64, ProcessParameters)         == 0x20,   "PEB64.ProcessParameters must be +0x20");
_Static_assert(offsetof(PEB64, ProcessHeap)               == 0x30,   "PEB64.ProcessHeap must be +0x30");
_Static_assert(offsetof(PEB64, KernelCallbackTable)       == 0x58,   "PEB64.KernelCallbackTable must be +0x58");

/* 64-bit Kernel Subsystems */
void     Hal64InitSerial(void);
void     Hal64Puts(PCSTR s);
void     Hal64PutChar(char c);
void     Hal64PrintHex(uint64_t val);
void     Hal64PrintDec(uint64_t val);
char     Hal64ReadSerialChar(void);
void     Hal64InitPicAndPit(ULONG hz);
void     Hal64EndInterrupt(ULONG irq);
KIRQL    KeRaiseIrql64(KIRQL new_irql);
void     KeLowerIrql64(KIRQL old_irql);

void     KiInitializeArch64(uint64_t kernel_stack_top);
void     KiSetUserTebGs64(uint64_t teb64_va);
PKPCR64  KeGetPcr64(void);

void     Mm64Initialize(uint64_t total_ram_bytes);
uint64_t Mm64AllocPhysPage(void);
void     Mm64FreePhysPage(uint64_t phys);
uint64_t Mm64GetActivePages(void);
NTSTATUS Mm64MapPageInSpace(uint64_t cr3_phys, uint64_t va, uint64_t phys, uint64_t flags);
NTSTATUS Mm64MapPage(uint64_t va, uint64_t phys, uint64_t flags);
void     Mm64DestroyAddressSpace(uint64_t pml4_phys);
NTSTATUS Mm64AllocUserRegion(uint64_t va, SIZE_T size, uint64_t flags);
NTSTATUS Mm64ProtectUserRegion(uint64_t va, SIZE_T size, uint64_t flags);
uint64_t Mm64QueryPteFlags(uint64_t va);
BOOLEAN  Mm64TranslateVaToPhys(uint64_t va, uint64_t *out_phys, uint64_t *out_flags);
void     Mm64UnmapPage(uint64_t va);
uint64_t Mm64AllocContiguousPhys(ULONG page_count, uint64_t max_phys, uint64_t boundary);
void     Mm64FreeContiguousPhys(uint64_t phys, ULONG page_count);
void     Mm64FreeUserRegion(uint64_t va, SIZE_T size);
typedef enum _MM64_FAIL_STAGE {
    MM64_FAIL_NONE    = 0,
    MM64_FAIL_ALLOC   = 1,
    MM64_FAIL_MAP     = 2,
    MM64_FAIL_PROTECT = 3
} MM64_FAIL_STAGE;
void     Mm64InjectFault(MM64_FAIL_STAGE stage, uint32_t countdown);
void     Mm64DumpStats(void);

typedef struct _PE64_LOADED_IMAGE {
    uint64_t ImageBase;
    uint64_t EntryPoint;
    uint32_t SizeOfImage;
    uint16_t Subsystem;
    uint32_t PdataRva;
    uint32_t PdataSize;
} PE64_LOADED_IMAGE;

NTSTATUS Pe64LoadImage(const uint8_t *raw_pe, SIZE_T raw_size, PE64_LOADED_IMAGE *out_info);
NTSTATUS Pe64LoadImageFromFile(PCSTR path, PE64_LOADED_IMAGE *out_info, SIZE_T *out_file_size);
void     Pe64SetSearchDirectory(PCSTR dir);
void     Pe64SetSearchDirFromExePath(PCSTR exe_path);
PCSTR    Pe64GetSearchDirectory(void);
void     Pe64FormatSha256(const uint8_t *data, SIZE_T len, char out_hex[65]);
void     Pe64DbgSetLoadTelemetry(BOOLEAN enabled);
void     Pe64DbgRegisterModule(PCSTR name, const PE64_LOADED_IMAGE *img);
void     Pe64DbgDumpCrashBacktrace(uint64_t vector, uint64_t err_code,
                                   uint64_t rip, uint64_t rsp,
                                   uint64_t rbp, uint64_t cr2);
typedef struct _APEX_USER_FAULT_INFO {
    BOOLEAN  Faulted;
    uint64_t Vector;
    uint64_t ErrCode;
    uint64_t Rip;
    uint64_t Cr2;
} APEX_USER_FAULT_INFO;
void     Ps64GetLastUserFault(APEX_USER_FAULT_INFO *out_info);
NTSTATUS Ps64GetLastExitStatus(void);
NTSTATUS Ps64RunNativePeImage(const uint8_t *raw_pe, SIZE_T raw_size, PCSTR name, NTSTATUS *out_exit);
void __attribute__((noreturn)) Ps64TerminateCurrentNative(NTSTATUS exit_status);

/* 64-bit SSDT Syscall Ordinals (Phases 6-7) */
#define SYSCALL64_DISPLAY_STRING     0x0000U
#define SYSCALL64_QUERY_SYSTEM_TIME  0x0001U
#define SYSCALL64_ALLOC_VM           0x0002U
#define SYSCALL64_TERMINATE_PROCESS  0x0003U
#define SYSCALL64_READ_CONSOLE_CHAR  0x0004U
#define SYSCALL64_LIST_DIRECTORY     0x0005U
#define SYSCALL64_READ_FILE_TEXT     0x0006U
#define SYSCALL64_QUERY_REG_VALUE    0x0007U
#define SYSCALL64_WRITE_CONSOLE      0x0008U
#define SYSCALL64_PROTECT_VM         0x0009U
#define SYSCALL64_FREE_VM            0x000AU
#define SYSCALL64_QUERY_VM_PROT      0x000BU
#define SYSCALL64_ALLOC_VM_EX        0x000CU
#define SYSCALL64_LDR_LOAD_DLL       0x000DU
#define SYSCALL64_LDR_FINISH_LOAD    0x000EU
#define SYSCALL64_LDR_GET_PROC       0x000FU
#define SYSCALL64_LDR_UNLOAD_DLL     0x0010U
#define SYSCALL64_OPEN_FILE          0x0011U
#define SYSCALL64_READ_FILE          0x0012U
#define SYSCALL64_CLOSE_HANDLE       0x0013U
#define SYSCALL64_GET_COMMAND_LINE   0x0014U
NTSTATUS Ps64RunNativePeImageEx(const uint8_t *raw_pe, SIZE_T raw_size, PCSTR name, PCSTR cmdline, NTSTATUS *out_exit);

typedef struct _APEX_LDR64_LOAD_INFO {
    uint64_t ImageBase;
    uint64_t EntryPoint;
    uint32_t SizeOfImage;
    uint32_t NeedsDllMain;
} APEX_LDR64_LOAD_INFO;

NTSTATUS Mm64AllocUserRegionAuto(uint64_t preferred_va, SIZE_T size, uint64_t flags, uint64_t *out_base);
void     Pe64ResetDynamicLoadState(void);
NTSTATUS Pe64DynamicLoadDll(PCSTR dll_name, APEX_LDR64_LOAD_INFO *out_info);
NTSTATUS Pe64DynamicFinishLoadDll(uint64_t image_base, BOOLEAN init_ok);
NTSTATUS Pe64DynamicGetProcAddress(uint64_t image_base, BOOLEAN is_ordinal, uint16_t ordinal, PCSTR proc_name, uint64_t *out_va);
NTSTATUS Pe64DynamicUnloadDll(uint64_t image_base, BOOLEAN finalize, uint64_t *out_detach_ep);


/* Milestone 14: Uniprocessor Interrupt-Save IRQL Spinlocks & Preemptive Scheduling */
typedef struct _KSPIN_LOCK64 {
    volatile uint32_t Locked;
    uint32_t          OwnerCpu;
} KSPIN_LOCK64;

typedef struct _KLOCK_STATE64 {
    uint64_t SavedRflags;
    KIRQL    OldIrql;
    uint8_t  Pad[7];
} KLOCK_STATE64;

void     Ke64InitializeSpinLock(KSPIN_LOCK64 *lock);
void     Ke64AcquireSpinLockIrqSave(KSPIN_LOCK64 *lock, KIRQL target_irql, KLOCK_STATE64 *state);
void     Ke64ReleaseSpinLockIrqRestore(KSPIN_LOCK64 *lock, const KLOCK_STATE64 *state);
void     Ke64PreemptDisable(void);
void     Ke64PreemptEnable(void);
uint64_t Ke64GetPreemptSwitchCount(void);
uint64_t Ke64GetKernelDeferredPreemptCount(void);
uint64_t Ke64GetCurrentUserTid(void);

#define SYSCALL64_EXIT_THREAD        0x0015U
#define SYSCALL64_CREATE_THREAD      0x0016U
#define SYSCALL64_WAIT_THREAD        0x0017U
#define SYSCALL64_WRITE_FILE         0x0018U
#define SYSCALL64_FS_INJECT_FAIL     0x0019U
#define SYSCALL64_CREATE_PIPE        0x001AU
#define SYSCALL64_CREATE_PROCESS     0x001BU
#define SYSCALL64_WAIT_PROCESS       0x001CU
#define SYSCALL64_QUERY_PROC_INFO    0x001DU
#define SYSCALL64_SET_HANDLE_INFO    0x001EU
#define SYSCALL64_SYNC_CREATE        0x001FU
#define SYSCALL64_SYNC_OP            0x0020U
#define SYSCALL64_WAIT_OBJECTS       0x0021U
#define SYSCALL64_SLEEP              0x0022U
#define SYSCALL64_SEEK_FILE          0x0023U
#define SYSCALL64_FS_OP              0x0024U
#define SYSCALL64_FIND_FIRST         0x0025U
#define SYSCALL64_FIND_NEXT          0x0026U
#define SYSCALL64_FIND_CLOSE         0x0027U

/* Milestone 19: Dual-CR3 Child Processes & Anonymous Pipes */
#define APEX64_PIPE_BUF_SIZE         2048U
#define APEX64_MAX_PIPES             8U
#define APEX64_PIPE_RD_BASE          0x400ULL
#define APEX64_PIPE_WR_BASE          0x500ULL
#define APEX64_CHILD_THREAD_BASE     0x2800ULL
#define APEX64_CHILD_PROC_BASE       0x3000ULL
#define APEX64_PROC_INFO_ACTIVE_PFN  0ULL
#define APEX64_PROC_INFO_CR3         1ULL
#define APEX64_PROC_INFO_XCR3_SWITCH 2ULL
#define APEX64_PROC_INFO_PIPE_BLK_WR 3ULL
#define APEX64_PROC_INFO_PIPE_BLK_RD 4ULL
#define APEX64_PROC_INFO_PIPE_BUFSZ   5ULL
#define APEX64_PROC_INFO_OPEN_FILES   6ULL
#define APEX64_PROC_INFO_ACTIVE_PIPES 7ULL
#define APEX64_PROC_INFO_ACTIVE_PROCS 8ULL
#define APEX64_PROC_INFO_ACTIVE_SYNC  9ULL
#define APEX64_PROC_INFO_BLOCK_SWITCH 10ULL
#define APEX64_PROC_INFO_IDLE_HLT     11ULL
#define APEX64_PROC_INFO_STD_FLAGS    12ULL
#define APEX64_PROC_INFO_ACTIVE_FINDS 13ULL

/* Milestone 24: Bounded Blocking Synchronization Primitives */
#define APEX64_MAX_SYNC_OBJS          32U
#define APEX64_SYNC_HANDLE_BASE       0x7000ULL
#define APEX64_MAX_WAIT_HANDLES       8U
#define APEX64_MAX_MUTEX_RECURSION    0x7FFFFFFFU
#define APEX64_SYNC_TYPE_EVENT        1U
#define APEX64_SYNC_TYPE_MUTEX        2U
#define APEX64_SYNC_TYPE_SEMAPHORE    3U
#define APEX64_SYNC_OP_EVENT_SET      1U
#define APEX64_SYNC_OP_EVENT_RESET    2U
#define APEX64_SYNC_OP_MUTEX_RELEASE  3U
#define APEX64_SYNC_OP_SEM_RELEASE    4U
#define APEX64_STD_FLAG_STDIN_PIPE    0x1ULL
#define APEX64_STD_FLAG_STDOUT_PIPE   0x2ULL
#define APEX64_STD_FLAG_STDERR_PIPE   0x4ULL
#define STATUS_ABANDONED_WAIT_0       ((NTSTATUS)0x00000080L)
#define STATUS_TIMEOUT                ((NTSTATUS)0x00000102L)
#define STATUS_END_OF_FILE            ((NTSTATUS)0xC0000011L)
#define STATUS_MUTANT_NOT_OWNED       ((NTSTATUS)0xC0000046L)
#define STATUS_SEMAPHORE_LIMIT_EXCEEDED ((NTSTATUS)0xC0000047L)
#define STATUS_MUTANT_LIMIT_EXCEEDED  ((NTSTATUS)0xC0000191L)
#define STATUS_POSSIBLE_DEADLOCK      ((NTSTATUS)0xC0000194L)

/* Milestone 25: Practical Filesystem Namespace & File Operations */
#define APEX64_MAX_FIND_HANDLES       8U
#define APEX64_MAX_FIND_ENTRIES       128U
#define APEX64_FIND_HANDLE_BASE       0x7200ULL
#define APEX64_FILE_OP_GET_SIZE       0x10ULL
#define APEX64_FILE_OP_SET_EOF        0x11ULL
#define APEX64_FILE_OP_FLUSH          0x12ULL
#define APEX64_FS_OP_GET_ATTR         1ULL
#define APEX64_FS_OP_CREATE_DIR       2ULL
#define APEX64_FS_OP_REMOVE_DIR       3ULL
#define APEX64_FS_OP_DELETE           4ULL
#define APEX64_FS_OP_MOVE             5ULL
#define APEX64_FS_OP_GET_CWD          6ULL
#define APEX64_FS_OP_SET_CWD          7ULL
#define APEX64_FS_OP_FULL_PATH        8ULL
#define STATUS_OBJECT_NAME_EXISTS     ((NTSTATUS)0x40000000L)
#define STATUS_NO_MORE_FILES          ((NTSTATUS)0x80000006L)
#define STATUS_SHARING_VIOLATION      ((NTSTATUS)0xC0000043L)
#define STATUS_FILE_IS_A_DIRECTORY    ((NTSTATUS)0xC00000BAL)
#define STATUS_DIRECTORY_NOT_EMPTY    ((NTSTATUS)0xC0000101L)
#define STATUS_NOT_A_DIRECTORY        ((NTSTATUS)0xC0000103L)
#define STATUS_NEGATIVE_SEEK          ((NTSTATUS)0xC00000F2L)

typedef struct _APEX64_CREATE_PROC_REQ {
    uint64_t AppNamePtr;
    uint64_t CmdLinePtr;
    uint32_t InheritHandles;
    uint32_t StartupFlags;
    uint64_t StdInputHandle;
    uint64_t StdOutputHandle;
    uint64_t StdErrorHandle;
    uint64_t CurrentDirPtr;
} APEX64_CREATE_PROC_REQ;

typedef struct _APEX64_FIND_INFO {
    uint32_t Attributes;
    uint32_t FileSize;
    char     Name[16];
} APEX64_FIND_INFO;

typedef struct _APEX64_CREATE_PROC_OUT {
    uint64_t ProcessHandle;
    uint64_t ThreadHandle;
    uint32_t ProcessId;
    uint32_t ThreadId;
} APEX64_CREATE_PROC_OUT;


/* Milestone 20: Shadow SSDT64 Ring 3 GUI & Tracked GDI Objects (No KeUserModeCallback) */
#define SYSCALL64_USER_CREATE_WND_EX     0x1006U
#define SYSCALL64_USER_DESTROY_WND       0x1007U
#define SYSCALL64_USER_GET_CLIENT_RECT   0x1008U
#define SYSCALL64_USER_POST_MSG          0x1009U
#define SYSCALL64_USER_PEEK_MSG          0x100AU
#define SYSCALL64_USER_INVALIDATE_RECT   0x100BU
#define SYSCALL64_USER_SHOW_WND          0x100CU
#define SYSCALL64_USER_BEGIN_PAINT       0x100DU
#define SYSCALL64_USER_END_PAINT         0x100EU
#define SYSCALL64_GDI_CREATE_SOLID_BRUSH 0x100FU
#define SYSCALL64_GDI_DELETE_OBJECT      0x1010U
#define SYSCALL64_GDI_FILL_RECT          0x1011U
#define SYSCALL64_GDI_TEXT_OUT           0x1012U
#define SYSCALL64_GDI_SET_DC_STATE       0x1013U
#define SYSCALL64_USER_WAIT_EVENT        0x1014U
#define SYSCALL64_GDI_QUERY_STATS        0x1015U
#define SYSCALL64_USER_FOCUS_OP          0x1016U
#define SYSCALL64_GDI_CREATE_MEM_DC      0x1017U
#define SYSCALL64_GDI_CREATE_BITMAP      0x1018U
#define SYSCALL64_GDI_BITBLT             0x1019U
#define SYSCALL64_GDI_CLIP_OP            0x101AU
#define SYSCALL64_GDI_TEXT_EXTENT        0x101BU

/* Milestone 53: Live Networking & CSPRNG Syscall Table (0x2000..0x200A) */
#define SYSCALL64_NET_SOCKET             0x2000U
#define SYSCALL64_NET_CONNECT            0x2001U
#define SYSCALL64_NET_SEND               0x2002U
#define SYSCALL64_NET_RECV               0x2003U
#define SYSCALL64_NET_SENDTO             0x2004U
#define SYSCALL64_NET_RECVFROM           0x2005U
#define SYSCALL64_NET_CLOSE              0x2006U
#define SYSCALL64_NET_DNS_RESOLVE        0x2007U
#define SYSCALL64_NET_GET_INFO           0x2008U
#define SYSCALL64_NET_BIND               0x2009U
#define SYSCALL64_NET_RANDOM             0x200AU

/* Milestone 54: Win32 Clipboard & Display Mode Syscalls (SSDT Table 2) */
#define SYSCALL64_CLIP_OPEN              0x2010U
#define SYSCALL64_CLIP_CLOSE             0x2011U
#define SYSCALL64_CLIP_EMPTY             0x2012U
#define SYSCALL64_CLIP_SET_DATA          0x2013U
#define SYSCALL64_CLIP_GET_DATA          0x2014U
#define SYSCALL64_CLIP_HAS_FMT           0x2015U
#define SYSCALL64_CLIP_ENUM_FMT          0x2016U
#define SYSCALL64_DISP_SET_MODE          0x2017U
#define SYSCALL64_SYSMON_SNAPSHOT        0x2020U
#define SYSCALL64_SYSMON_ENUM_PROCS      0x2021U
#define SYSCALL64_SYSMON_TERMINATE       0x2022U
#define SYSCALL64_SHELL_EXEC             0x2023U
#define SYSCALL64_CSPRNG_GEN             0x2024U
#define SYSCALL64_CSPRNG_INFO            0x2025U

/* Milestone 61: Unified Block Device, Volume & Partition Manager Syscalls (0x2030..0x2039) */
#define SYSCALL64_BLK_LIST_DISKS         0x2030U
#define SYSCALL64_BLK_LIST_PARTS         0x2031U
#define SYSCALL64_BLK_LIST_VOLS          0x2032U
#define SYSCALL64_BLK_CLEAN              0x2033U
#define SYSCALL64_BLK_CONVERT            0x2034U
#define SYSCALL64_BLK_CREATE_PART        0x2035U
#define SYSCALL64_BLK_DELETE_PART        0x2036U
#define SYSCALL64_BLK_SET_ACTIVE         0x2037U
#define SYSCALL64_BLK_FORMAT_PART        0x2038U
#define SYSCALL64_BLK_RESCAN             0x2039U

/* M65 (v0.5.3): Demand-Zero VAD, Guard-Page Stacks, Sections, 4-State PFN & Pool Tags */
#define SYSCALL64_MM_ALLOC_VAD           0x2040U
#define SYSCALL64_MM_FREE_VAD            0x2041U
#define SYSCALL64_MM_PROTECT_VAD         0x2042U
#define SYSCALL64_MM_QUERY_VAD           0x2043U
#define SYSCALL64_MM_CREATE_SECTION      0x2044U
#define SYSCALL64_MM_OPEN_SECTION        0x2045U
#define SYSCALL64_MM_MAP_SECTION         0x2046U
#define SYSCALL64_MM_UNMAP_SECTION       0x2047U
#define SYSCALL64_MM_CLOSE_SECTION       0x2048U
#define SYSCALL64_MM_QUERY_STATS         0x2049U

/* M66 (v0.5.3): Executive Concurrency, IOCP/Overlapped I/O, CancelSynchronousIo & RDTSC Telemetry */
#define SYSCALL64_M66_IOCP_CREATE        0x2050U
#define SYSCALL64_M66_IOCP_POST          0x2051U
#define SYSCALL64_M66_IOCP_DEQUEUE       0x2052U
#define SYSCALL64_M66_IOCP_CLOSE         0x2053U
#define SYSCALL64_M66_IOCP_POST_FILE     0x2054U
#define SYSCALL64_M66_CANCEL_SYNC_IO     0x2055U
#define SYSCALL64_M66_QUERY_EXEC_STATS   0x2056U

/* Milestone 67: win32k.sys Scaling, GDI Batching, Input Queues & Shell Contracts */
#define SYSCALL64_M67_GDI_CREATE_OBJ     0x2060U
#define SYSCALL64_M67_GDI_DELETE_OBJ     0x2061U
#define SYSCALL64_M67_GDI_CREATE_DIB     0x2062U
#define SYSCALL64_M67_GDI_FLUSH_BATCH    0x2063U
#define SYSCALL64_M67_USER_WORKAREA      0x2064U
#define SYSCALL64_M67_USER_CREATE_WND    0x2065U
#define SYSCALL64_M67_USER_DESTROY_WND   0x2066U
#define SYSCALL64_M67_USER_LAYERED       0x2067U
#define SYSCALL64_M67_USER_SHELL_HOOK    0x2068U
#define SYSCALL64_M67_USER_ANCESTOR      0x2069U
#define SYSCALL64_M67_USER_THREAD_INPUT  0x206AU
#define SYSCALL64_M67_USER_SEND_TIMEOUT  0x206BU
#define SYSCALL64_M67_USER_THREAD_MSG    0x206CU
#define SYSCALL64_M67_USER_MAX_RECT      0x206DU
#define SYSCALL64_M67_REG_NOTIFY         0x206EU
#define SYSCALL64_M67_QUERY_STATS        0x206FU

/* Milestone 68: Ring 3 Shell Decoupling (Winlogon + PARAGONDESK), SEH & Out-of-Process Crash Capture */
#define SYSCALL64_M68_GET_SHELL_PATH     0x2070U
#define SYSCALL64_M68_SET_SHELL_PATH     0x2071U
#define SYSCALL64_M68_REPORT_SHELL_EXIT  0x2072U
#define SYSCALL64_M68_MARK_BOOT_OK       0x2073U
#define SYSCALL64_M68_QUERY_CRASH_LOG    0x2074U
#define SYSCALL64_M68_REPORT_CRASH       0x2075U
#define SYSCALL64_M68_QUERY_STATS        0x2076U
#define SYSCALL64_M68_TRIGGER_ROLLBACK   0x2077U

/* M66 Modular Syscall Dispatchers & Safe User-Copy Primitives */
BOOLEAN  Arch64CopyFromUser(uint64_t user_ptr, void *kbuf, SIZE_T len);
BOOLEAN  Arch64CopyToUser(uint64_t user_ptr, const void *kbuf, SIZE_T len);
BOOLEAN  Arch64CopyUserCstr(uint64_t user_ptr, char *kbuf, SIZE_T kbuf_sz);
NTSTATUS Sys64DispatchNet(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
NTSTATUS Sys64DispatchSysmon(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
NTSTATUS Sys64DispatchCrypto(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
NTSTATUS Sys64DispatchM66(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
NTSTATUS Sys64DispatchM67(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
NTSTATUS Sys64DispatchM68(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);

#define APEX64_FOCUS_OP_GET_FOCUS        0ULL
#define APEX64_FOCUS_OP_SET_FOCUS        1ULL
#define APEX64_FOCUS_OP_WND_FROM_POINT   2ULL

#define APEX64_GDI_BRUSH_BASE            0x6000ULL
#define APEX64_GDI_DC_BASE               0x6100ULL
#define APEX64_GDI_BITMAP_BASE           0x6200ULL
#define APEX64_GDI_RGN_BASE              0x6300ULL
#define APEX64_GDI_STOCK_BASE            0x6F00ULL
#define APEX64_GDI_DEFAULT_BITMAP        0x6F10ULL

#define APEX64_BMP_FLAG_DIB              0x00000001U
#define APEX64_CLIP_OP_CREATE_RECT_RGN   0ULL
#define APEX64_CLIP_OP_SELECT_RGN        1ULL
#define APEX64_CLIP_OP_INTERSECT_RECT    2ULL
#define APEX64_CLIP_OP_GET_CLIP_BOX      3ULL
#define APEX64_GDI_PROP_TEXT_COLOR       0ULL
#define APEX64_GDI_PROP_BK_COLOR         1ULL
#define APEX64_GDI_PROP_BK_MODE          2ULL
#define APEX64_GDI_PROP_SELECT_BRUSH     3ULL

typedef struct _APEX64_CREATE_WND_REQ {
    uint64_t TitleAsciiPtr;
    int32_t  X;
    int32_t  Y;
    int32_t  W;
    int32_t  H;
    uint32_t Style;
    uint32_t ExStyle;
} APEX64_CREATE_WND_REQ;

typedef struct _APEX64_WIN_MSG {
    uint64_t Hwnd;
    uint32_t Message;
    uint32_t Time;
    uint64_t WParam;
    uint64_t LParam;
    int32_t  PtX;
    int32_t  PtY;
} APEX64_WIN_MSG;

typedef struct _APEX64_GUI_STATS {
    uint32_t ActiveWindows;
    uint32_t ActiveBrushes;
    uint32_t ActiveDcs;
    uint32_t ScreenWidth;
    uint32_t ScreenHeight;
    uint32_t Reserved;
} APEX64_GUI_STATS;

typedef struct _APEX64_CREATE_BMP_REQ {
    int32_t  Width;
    int32_t  Height;
    uint32_t Bpp;
    uint32_t Flags;
} APEX64_CREATE_BMP_REQ;

typedef struct _APEX64_BITBLT_REQ {
    uint64_t DstDc;
    int32_t  DstX;
    int32_t  DstY;
    int32_t  W;
    int32_t  H;
    uint64_t SrcDc;
    int32_t  SrcX;
    int32_t  SrcY;
    uint32_t Rop;
    uint32_t Pad;
} APEX64_BITBLT_REQ;

void Win32k64QueryLastProcessLeaks(uint32_t *out_wins, uint32_t *out_brushes, uint32_t *out_dcs);
void Win32k64QueryLastProcessGdiLeaks(uint32_t *out_wins, uint32_t *out_brushes, uint32_t *out_dcs,
                                      uint32_t *out_bitmaps, uint32_t *out_rgns);
void Win32k64ResetAllState(void);
void Ps64QueryResourceCounts(uint32_t *out_files, uint32_t *out_pipes, uint32_t *out_procs);
uint32_t Ps64QueryActiveSyncCount(void);
uint32_t Ps64QueryActiveFindCount(void);

BOOLEAN  Ps64RunPreemptiveTest64(const uint8_t *code_bin, SIZE_T code_size);

#endif /* APEX_ARCH64_H */
