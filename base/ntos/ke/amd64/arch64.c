#include "apex_types.h"
#include "apex_ke.h"
#include "apex_seh.h"
#include "apex_io.h"
#include "apex_net_live.h"
#include "apex_clipboard.h"
#include "apex_sysmon.h"
#include "apex_mm65.h"
#include "apex_csprng.h"
#include "apex_blk.h"
#include "apex_iso9660.h"
#include "apex_cm.h"
#include "apex_win32k.h"
#include "apex_font.h"
#include "apex_ldr.h"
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
extern uint64_t Mm64CreateAddressSpace(void);

#ifndef STATUS_PIPE_BROKEN
#define STATUS_PIPE_BROKEN      ((NTSTATUS)0xC000014BL)
#endif
#define APEX64_MAX_FILE_HANDLES 16U
#define APEX64_FILE_HANDLE_BASE 0x100ULL
#define MAX_USER_PROCS64        4U
#define MAX_USER_THREADS64      8U
#define APEX64_STARTF_USESTDHANDLES 0x00000100U
#define APEX64_HANDLE_FLAG_INHERIT  0x00000001U
#define APEX64_STILL_ACTIVE         259U

typedef struct _APEX64_FILE_SLOT {
    BOOLEAN           InUse;
    BOOLEAN           Writable;
    BOOLEAN           AppendOnly;
    BOOLEAN           IsStream;
    FAT32_READ_HANDLE StreamHandle;
    uint8_t          *Buffer;
    SIZE_T            Size;
    SIZE_T            Offset;
    char              NormPath[128];
} APEX64_FILE_SLOT;

typedef struct _APEX64_FIND_SLOT {
    BOOLEAN           InUse;
    ULONG             Count;
    ULONG             Index;
    FAT32_ENUM_ENTRY *Entries;
} APEX64_FIND_SLOT;

typedef struct _APEX64_PIPE {
    BOOLEAN  InUse;
    uint32_t Head;
    uint32_t Tail;
    uint32_t Count;
    uint32_t Readers;
    uint32_t Writers;
    uint64_t BlockWriteCount;
    uint64_t BlockReadCount;
    uint8_t  Buf[APEX64_PIPE_BUF_SIZE];
} APEX64_PIPE;

typedef struct _PS64_USER_PROCESS {
    BOOLEAN          InUse;
    BOOLEAN          Exited;
    BOOLEAN          ProcHandleOpen;
    BOOLEAN          ThreadHandleOpen;
    uint64_t         Pid;
    uint64_t         PrimaryTid;
    uint64_t         Cr3Phys;
    NTSTATUS         ExitStatus;
    int32_t          StdInPipe;
    int32_t          StdOutPipe;
    int32_t          StdErrPipe;
    uint32_t         PipeRdMask;
    uint32_t         PipeWrMask;
    uint32_t         NonInheritRdMask;
    uint32_t         NonInheritWrMask;
    uint32_t         WorkerThrHandleMask;
    uint32_t         SyncHandleMask;
    char             CmdLine[256];
    char             Cwd[128];
    char             SearchDir[256];
    APEX64_FILE_SLOT FileHandles[APEX64_MAX_FILE_HANDLES];
    APEX64_FIND_SLOT FindHandles[APEX64_MAX_FIND_HANDLES];
    APEX_LDR_MODULE  LdrModules[APEX_LDR_MAX_MODULES];
} PS64_USER_PROCESS;

static PS64_USER_PROCESS g_UserProcs64[MAX_USER_PROCS64];
static APEX64_PIPE       g_Pipes64[APEX64_MAX_PIPES];
static KSPIN_LOCK64      g_PipeLock64 = { 0U, 0U };
static uint8_t           g_PipeCopyBuf64[APEX64_PIPE_BUF_SIZE];
static uint32_t          g_LdrOwnerProcIdx64 = 0U;
static uint64_t          g_NextChildPid64    = 16ULL;
static volatile uint64_t g_CrossCr3Switches64 = 0ULL;
static volatile uint64_t g_TotalPipeBlkWr64   = 0ULL;
static volatile uint64_t g_TotalPipeBlkRd64   = 0ULL;

static void ps64_reset_proc_file_handles(uint32_t pidx) {
    if (pidx >= MAX_USER_PROCS64) return;
    APEX64_FILE_SLOT *slots = g_UserProcs64[pidx].FileHandles;
    for (ULONG i = 0; i < APEX64_MAX_FILE_HANDLES; ++i) {
        if (slots[i].InUse && slots[i].Buffer) {
            ExFreePoolWithTag(slots[i].Buffer, FAT_POOL_TAG);
        }
        slots[i].InUse       = FALSE;
        slots[i].Writable    = FALSE;
        slots[i].AppendOnly  = FALSE;
        slots[i].Buffer      = NULL;
        slots[i].Size        = 0;
        slots[i].Offset      = 0;
        slots[i].NormPath[0] = '\0';
    }
    APEX64_FIND_SLOT *fnds = g_UserProcs64[pidx].FindHandles;
    for (ULONG i = 0; i < APEX64_MAX_FIND_HANDLES; ++i) {
        if (fnds[i].InUse && fnds[i].Entries) {
            ExFreePoolWithTag(fnds[i].Entries, FAT_POOL_TAG);
        }
        fnds[i].InUse   = FALSE;
        fnds[i].Count   = 0U;
        fnds[i].Index   = 0U;
        fnds[i].Entries = NULL;
    }
}

static void ps64_set_proc_cmdline(uint32_t pidx, PCSTR cmdline, PCSTR fallback_name) {
    if (pidx >= MAX_USER_PROCS64) return;
    PCSTR src = (cmdline && cmdline[0] != '\0') ? cmdline : (fallback_name ? fallback_name : "");
    char *dst = g_UserProcs64[pidx].CmdLine;
    SIZE_T cap = sizeof(g_UserProcs64[pidx].CmdLine);
    SIZE_T i = 0;
    while (src[i] && i + 1U < cap) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static BOOLEAN ps64_extract_first_token(PCSTR cmdline, char *out, SIZE_T out_cap) {
    if (!cmdline || !out || out_cap < 2U) return FALSE;
    SIZE_T i = 0;
    while (cmdline[i] == ' ' || cmdline[i] == '\t') i++;
    if (cmdline[i] == '\0') return FALSE;
    SIZE_T pos = 0;
    if (cmdline[i] == '"') {
        i++;
        while (cmdline[i] && cmdline[i] != '"') {
            if (pos + 1U >= out_cap) return FALSE;
            out[pos++] = cmdline[i++];
        }
    } else {
        while (cmdline[i] && cmdline[i] != ' ' && cmdline[i] != '\t') {
            if (pos + 1U >= out_cap) return FALSE;
            out[pos++] = cmdline[i++];
        }
    }
    out[pos] = '\0';
    return (pos > 0U) ? TRUE : FALSE;
}

static BOOLEAN is_valid_wildcard_seg64(PCSTR seg, SIZE_T len) {
    if (!seg || len == 0U || len > 24U) return FALSE;
    for (SIZE_T i = 0; i < len; ++i) {
        char c = seg[i];
        BOOLEAN ok = ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == '-' ||
                      c == '.' || c == '*' || c == '?');
        if (!ok) return FALSE;
    }
    return TRUE;
}

static BOOLEAN is_valid_lfn_seg64(PCSTR seg, SIZE_T len) {
    if (!seg || len == 0U || len > 63U) return FALSE;
    if (seg[len - 1U] == ' ' || seg[len - 1U] == '.') return FALSE;
    for (SIZE_T i = 0U; i < len; ++i) {
        unsigned char c = (unsigned char)seg[i];
        if (c < 0x20U || c == '<' || c == '>' || c == ':' || c == '"' ||
            c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            return FALSE;
        }
    }
    return TRUE;
}

static __attribute__((noinline)) BOOLEAN canonicalize_fat32_path64(PCSTR raw, PCSTR cwd, char *out,
                                         SIZE_T out_cap, BOOLEAN allow_wild_leaf) {
    if (!raw || raw[0] == '\0' || !out || out_cap < 4U) return FALSE;
    /* Strip Win32 extended-length path prefix (\\?\ or \\.\) */
    if ((raw[0] == '\\' || raw[0] == '/') && (raw[1] == '\\' || raw[1] == '/') &&
        (raw[2] == '?' || raw[2] == '.') && (raw[3] == '\\' || raw[3] == '/')) {
        raw += 4;
    }
    if (((raw[0] >= 'A' && raw[0] <= 'Z') || (raw[0] >= 'a' && raw[0] <= 'z')) && raw[1] == ':') {
        if (raw[0] != 'C' && raw[0] != 'c') return FALSE;
        raw += 2;
        if (raw[0] == '\0') {
            raw = ".";
        }
    }

    char segs[FAT32_MAX_PATH_DEPTH][64];
    ULONG seg_cnt = 0U;

    if (raw[0] != '\\' && raw[0] != '/') {
        PCSTR base = (cwd && cwd[0] == '\\') ? cwd : "\\APEX";
        PCSTR bp = base;
        while (*bp) {
            while (*bp == '\\' || *bp == '/') bp++;
            if (*bp == '\0') break;
            PCSTR s = bp;
            while (*bp && *bp != '\\' && *bp != '/') bp++;
            SIZE_T sl = (SIZE_T)(bp - s);
            if (sl == 0U) continue;
            if (seg_cnt >= FAT32_MAX_PATH_DEPTH || sl >= sizeof(segs[0])) return FALSE;
            for (SIZE_T k = 0; k < sl; ++k) {
                char ch = s[k];
                if (ch >= 'a' && ch <= 'z') ch = (char)(ch - ('a' - 'A'));
                segs[seg_cnt][k] = ch;
            }
            segs[seg_cnt][sl] = '\0';
            seg_cnt++;
        }
    }

    PCSTR p = raw;
    while (*p) {
        while (*p == '\\' || *p == '/') p++;
        if (*p == '\0') break;
        PCSTR s = p;
        while (*p && *p != '\\' && *p != '/') p++;
        SIZE_T sl = (SIZE_T)(p - s);
        PCSTR after = p;
        while (*after == '\\' || *after == '/') after++;
        BOOLEAN is_leaf = (*after == '\0') ? TRUE : FALSE;

        if (sl == 1U && s[0] == '.') {
            continue;
        }
        if (sl == 2U && s[0] == '.' && s[1] == '.') {
            if (seg_cnt > 0U) seg_cnt--;
            continue;
        }
        if (is_leaf && allow_wild_leaf) {
            if (!is_valid_wildcard_seg64(s, sl)) return FALSE;
        } else {
            if (!is_valid_lfn_seg64(s, sl)) return FALSE;
        }
        if (seg_cnt >= FAT32_MAX_PATH_DEPTH || sl >= sizeof(segs[0])) return FALSE;
        for (SIZE_T k = 0; k < sl; ++k) {
            char ch = s[k];
            if (ch >= 'a' && ch <= 'z') ch = (char)(ch - ('a' - 'A'));
            segs[seg_cnt][k] = ch;
        }
        segs[seg_cnt][sl] = '\0';
        seg_cnt++;
    }

    if (seg_cnt == 0U) {
        out[0] = '\\';
        out[1] = '\0';
        return TRUE;
    }
    SIZE_T pos = 0U;
    for (ULONG i = 0; i < seg_cnt; ++i) {
        if (pos + 1U >= out_cap) return FALSE;
        out[pos++] = '\\';
        for (SIZE_T k = 0; segs[i][k]; ++k) {
            if (pos + 1U >= out_cap) return FALSE;
            out[pos++] = segs[i][k];
        }
    }
    out[pos] = '\0';
    return TRUE;
}

static BOOLEAN is_cdrom_path64(PCSTR raw, char *out, SIZE_T out_cap) {
    if (!Iso9660IsMounted() || !raw || raw[0] == '\0' || !out || out_cap < 4U) return FALSE;
    if ((raw[0] == '\\' || raw[0] == '/') && (raw[1] == '\\' || raw[1] == '/') &&
        (raw[2] == '?' || raw[2] == '.') && (raw[3] == '\\' || raw[3] == '/')) {
        raw += 4;
    }
    if ((raw[0] == 'D' || raw[0] == 'd') && raw[1] == ':') {
        raw += 2;
    } else if ((raw[0] == '\\' || raw[0] == '/') &&
               (raw[1] == 'C' || raw[1] == 'c') && (raw[2] == 'D' || raw[2] == 'd') &&
               (raw[3] == 'R' || raw[3] == 'r') && (raw[4] == 'O' || raw[4] == 'o') &&
               (raw[5] == 'M' || raw[5] == 'm') &&
               (raw[6] == '\0' || raw[6] == '\\' || raw[6] == '/')) {
        raw += 6;
    } else {
        return FALSE;
    }
    SIZE_T pos = 0U;
    out[pos++] = '\\';
    PCSTR p = raw;
    while (*p == '\\' || *p == '/') p++;
    while (*p && pos + 1U < out_cap) {
        char c = *p++;
        if (c == '/') c = '\\';
        if (c == '\\' && out[pos - 1U] == '\\') continue;
        out[pos++] = c;
    }
    if (pos > 1U && out[pos - 1U] == '\\') pos--;
    out[pos] = '\0';
    return TRUE;
}

static BOOLEAN normalize_fat32_path64_cwd(PCSTR raw, PCSTR cwd, char *out, SIZE_T out_cap) {
    return canonicalize_fat32_path64(raw, cwd, out, out_cap, FALSE);
}

static BOOLEAN path64_eq_or_under(PCSTR target, PCSTR candidate) {
    if (!target || !candidate || target[0] == '\0' || candidate[0] == '\0') return FALSE;
    if (target[0] == '\\' && target[1] == '\0') return TRUE;
    SIZE_T i = 0U;
    while (target[i]) {
        char a = target[i];
        char b = candidate[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - ('a' - 'A'));
        if (b >= 'a' && b <= 'z') b = (char)(b - ('a' - 'A'));
        if (a != b) return FALSE;
        i++;
    }
    return (candidate[i] == '\0' || candidate[i] == '\\') ? TRUE : FALSE;
}

static BOOLEAN ps64_path_is_busy(PCSTR canon_path, BOOLEAN check_cwd) {
    for (uint32_t p = 0U; p < MAX_USER_PROCS64; ++p) {
        const PS64_USER_PROCESS *pr = &g_UserProcs64[p];
        if (!pr->InUse || pr->Exited) continue;
        for (ULONG f = 0U; f < APEX64_MAX_FILE_HANDLES; ++f) {
            if (pr->FileHandles[f].InUse && path64_eq_or_under(canon_path, pr->FileHandles[f].NormPath)) {
                return TRUE;
            }
        }
        if (check_cwd && path64_eq_or_under(canon_path, pr->Cwd)) {
            return TRUE;
        }
    }
    return FALSE;
}

static void ps64_copy_cwd(char dst[128], PCSTR src) {
    PCSTR s = (src && src[0] == '\\') ? src : "\\APEX";
    SIZE_T i = 0U;
    while (s[i] && i + 1U < 128U) { dst[i] = s[i]; i++; }
    dst[i] = '\0';
}

static BOOLEAN copy_user_cstr64(uint64_t user_ptr, char *kbuf, SIZE_T kbuf_sz) {
    if (!kbuf || kbuf_sz == 0 || user_ptr == 0 || user_ptr >= MM_USER_PROBE_ADDRESS64) {
        return FALSE;
    }
    volatile BOOLEAN ok = TRUE;
    APEX_TRY {
        const char *src = (const char *)(uintptr_t)user_ptr;
        SIZE_T i = 0;
        for (; i + 1U < kbuf_sz; ++i) {
            ProbeForRead(src + i, 1U, 1U);
            char c = src[i];
            kbuf[i] = c;
            if (c == '\0') break;
        }
        kbuf[kbuf_sz - 1U] = '\0';
        if (i + 1U == kbuf_sz) {
            ProbeForRead(src + i, 1U, 1U);
            if (src[i] != '\0') ok = FALSE;
        }
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        ok = FALSE;
    } APEX_END;
    return ok;
}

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
    Hal64PutChar('0');
    Hal64PutChar('x');
    for (int sh = 60; sh >= 0; sh -= 4) {
        int nib = (int)((val >> sh) & 0xFU);
        Hal64PutChar((char)(nib < 10 ? ('0' + nib) : ('A' + (nib - 10))));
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

static uint32_t g_PitHz64 = 100U;

void Hal64InitPicAndPit(ULONG hz) {
    uint64_t rflags = 0ULL;
    __asm__ __volatile__ ("pushfq; popq %0; cli" : "=r"(rflags) :: "memory");
    g_PitHz64 = (hz != 0U) ? (uint32_t)hz : 100U;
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
    if (rflags & (1ULL << 9)) {
        __asm__ __volatile__ ("sti" ::: "memory");
    }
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
static uint8_t     g_Ring0TrapStack64[16384] __attribute__((aligned(16)));
static IDT_ENTRY64 g_Idt64[256];
static IDTR64      g_Idtr64;
static KPCR64      g_BspPcr64;
static uint64_t    g_NativeReturnCtx64[8];
static BOOLEAN     g_InUser64 = FALSE;
static APEX_USER_FAULT_INFO g_LastUserFault64;
static NTSTATUS    g_LastUserExitStatus64 = STATUS_UNSUCCESSFUL;
static char        g_ConsoleCopyBuf64[4096];

void Ps64GetLastUserFault(APEX_USER_FAULT_INFO *out_info) {
    if (out_info) *out_info = g_LastUserFault64;
}

NTSTATUS Ps64GetLastExitStatus(void) {
    return g_LastUserExitStatus64;
}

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
    g_Tss64.Rsp0      = (uint64_t)(uintptr_t)(g_Ring0TrapStack64 + sizeof(g_Ring0TrapStack64));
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
    extern void isr64_stub_34(void); extern void isr64_stub_35(void);
    extern void isr64_stub_36(void); extern void isr64_stub_37(void);
    extern void isr64_stub_38(void); extern void isr64_stub_39(void);
    extern void isr64_stub_40(void); extern void isr64_stub_41(void);
    extern void isr64_stub_42(void); extern void isr64_stub_43(void);
    extern void isr64_stub_45(void); extern void isr64_stub_46(void);
    extern void isr64_stub_47(void);
    void (*const irq_stubs[16])(void) = {
        isr64_stub_32, isr64_stub_33, isr64_stub_34, isr64_stub_35,
        isr64_stub_36, isr64_stub_37, isr64_stub_38, isr64_stub_39,
        isr64_stub_40, isr64_stub_41, isr64_stub_42, isr64_stub_43,
        isr64_stub_44, isr64_stub_45, isr64_stub_46, isr64_stub_47
    };
    for (uint8_t q = 0; q < 16; ++q) set_idt64_gate((uint8_t)(32U + q), irq_stubs[q]);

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

extern void KiResumeUserTrapFrame64(const KTRAP_FRAME64 *frame, const void *fxsave);

/* Milestone 14: Uniprocessor Interrupt-Save IRQL Spinlocks & Ring 3 Preemption */
static volatile uint32_t g_PreemptDisableCount64    = 0;
static volatile BOOLEAN  g_PreemptMode64            = FALSE;
static volatile uint64_t g_PreemptSwitches64        = 0;
static volatile uint64_t g_KernelDeferredPreempts64 = 0;
static KSPIN_LOCK64      g_SchedLock64              = { 0U, 0U };

typedef enum _THR64_STATE {
    THR64_READY           = 0,
    THR64_BLOCKED_SYNC    = 1,
    THR64_BLOCKED_SLEEP   = 2,
    THR64_BLOCKED_PIPE_RD = 3,
    THR64_BLOCKED_PIPE_WR = 4
} THR64_STATE;

typedef struct _APEX64_SYNC_OBJ {
    BOOLEAN  InUse;
    BOOLEAN  ManualReset;
    BOOLEAN  Signaled;
    BOOLEAN  Abandoned;
    uint32_t Type;
    uint32_t OwnerProcIdx;
    uint32_t MutexOwnerProcIdx;
    uint32_t Recursion;
    uint64_t MutexOwnerTid;
    int32_t  Count;
    int32_t  MaxCount;
} APEX64_SYNC_OBJ;

typedef struct _PS64_USER_THREAD {
    BOOLEAN       Active;
    BOOLEAN       Exited;
    BOOLEAN       HasTimeout;
    BOOLEAN       WaitAll;
    uint8_t       WaitCount;
    THR64_STATE   State;
    uint32_t      ProcIdx;
    uint32_t      WaitPipeIdx;
    uint64_t      Cr3Phys;
    uint64_t      Tid;
    uint64_t      TebVa;
    uint64_t      StackBase;
    uint64_t      StackSize;
    uint64_t      WakeTick;
    uint64_t      WaitSeq;
    uint64_t      WaitHandles[APEX64_MAX_WAIT_HANDLES];
    NTSTATUS      ExitStatus;
    KTRAP_FRAME64 TrapFrame;
    uint8_t       FxSaveArea[512] __attribute__((aligned(16)));
} PS64_USER_THREAD;

static PS64_USER_THREAD  g_UserThreads64[MAX_USER_THREADS64];
static APEX64_SYNC_OBJ   g_SyncObjs64[APEX64_MAX_SYNC_OBJS];
static uint32_t          g_CurUserThreadIdx64 = 0;
static uint64_t          g_NextWaitSeq64      = 1ULL;
static volatile uint64_t g_BlockSwitches64    = 0ULL;
static volatile uint64_t g_IdleHltCount64     = 0ULL;
static KTRAP_FRAME64     g_BounceFrame64;
static uint8_t           g_BounceFx64[512] __attribute__((aligned(16)));

static inline void ps64_clear_thread_wait(PS64_USER_THREAD *t) {
    t->State       = THR64_READY;
    t->HasTimeout  = FALSE;
    t->WaitAll     = FALSE;
    t->WaitCount   = 0U;
    t->WaitPipeIdx = 0U;
    t->WakeTick    = 0ULL;
    t->WaitSeq     = 0ULL;
}

static inline void ps64_snapshot_frame_to_thread(PS64_USER_THREAD *t, const KTRAP_FRAME64 *frame) {
    t->TrapFrame        = *frame;
    t->TrapFrame.Cs     = 0x23ULL;
    t->TrapFrame.Ss     = 0x1BULL;
    t->TrapFrame.Rflags = (frame->Rflags | 0x202ULL);
    __asm__ __volatile__ ("fxsave64 %0" : "=m"(t->FxSaveArea) :: "memory");
}

static inline uint64_t ps64_ms_to_ticks(uint32_t ms) {
    if (ms == 0U) return 0ULL;
    uint64_t hz = (g_PitHz64 != 0U) ? (uint64_t)g_PitHz64 : 100ULL;
    uint64_t ticks = ((uint64_t)ms * hz + 999ULL) / 1000ULL;
    return (ticks == 0ULL) ? 1ULL : ticks;
}

static BOOLEAN ps64_can_restart_syscall(const KTRAP_FRAME64 *frame) {
    if (!frame || !g_InUser64 || frame->Rip < 0x1002ULL || frame->Rip >= MM_USER_PROBE_ADDRESS64) {
        return FALSE;
    }
    volatile BOOLEAN ok = FALSE;
    APEX_TRY {
        const uint8_t *code = (const uint8_t *)(uintptr_t)(frame->Rip - 2ULL);
        ProbeForRead(code, 2U, 1U);
        if (code[0] == 0x0FU && code[1] == 0x05U) ok = TRUE;
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        ok = FALSE;
    } APEX_END;
    return ok;
}

static void ps64_reset_all_sync_objs(void) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
    for (uint32_t i = 0U; i < APEX64_MAX_SYNC_OBJS; ++i) {
        g_SyncObjs64[i].InUse             = FALSE;
        g_SyncObjs64[i].ManualReset       = FALSE;
        g_SyncObjs64[i].Signaled          = FALSE;
        g_SyncObjs64[i].Abandoned         = FALSE;
        g_SyncObjs64[i].Type              = 0U;
        g_SyncObjs64[i].OwnerProcIdx      = 0U;
        g_SyncObjs64[i].MutexOwnerProcIdx = 0U;
        g_SyncObjs64[i].Recursion         = 0U;
        g_SyncObjs64[i].MutexOwnerTid     = 0ULL;
        g_SyncObjs64[i].Count             = 0;
        g_SyncObjs64[i].MaxCount          = 0;
    }
    g_NextWaitSeq64   = 1ULL;
    g_BlockSwitches64 = 0ULL;
    g_IdleHltCount64  = 0ULL;
    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
}

static void ps64_refresh_preempt_flag_locked(void) {
    BOOLEAN any_extra = FALSE;
    for (uint32_t i = 1U; i < MAX_USER_THREADS64; ++i) {
        if (g_UserThreads64[i].Active) { any_extra = TRUE; break; }
    }
    g_PreemptMode64 = any_extra;
}

static BOOLEAN ps64_handle_check_locked(uint32_t pidx, uint64_t tid, uint64_t h,
                                        BOOLEAN *out_signaled, BOOLEAN *out_abandoned) {
    *out_signaled  = FALSE;
    *out_abandoned = FALSE;
    if (pidx >= MAX_USER_PROCS64) return FALSE;
    const PS64_USER_PROCESS *pr = &g_UserProcs64[pidx];
    if (h >= APEX64_SYNC_HANDLE_BASE && h < APEX64_SYNC_HANDLE_BASE + APEX64_MAX_SYNC_OBJS) {
        uint32_t si = (uint32_t)(h - APEX64_SYNC_HANDLE_BASE);
        if ((pr->SyncHandleMask & (1U << si)) == 0U) return FALSE;
        const APEX64_SYNC_OBJ *so = &g_SyncObjs64[si];
        if (!so->InUse || so->OwnerProcIdx != pidx) return FALSE;
        if (so->Type == APEX64_SYNC_TYPE_EVENT) {
            *out_signaled = so->Signaled;
        } else if (so->Type == APEX64_SYNC_TYPE_MUTEX) {
            if (so->Recursion == 0U) {
                *out_signaled  = TRUE;
                *out_abandoned = so->Abandoned;
            } else if (so->MutexOwnerProcIdx == pidx && so->MutexOwnerTid == tid) {
                *out_signaled = (so->Recursion < APEX64_MAX_MUTEX_RECURSION) ? TRUE : FALSE;
            }
        } else if (so->Type == APEX64_SYNC_TYPE_SEMAPHORE) {
            *out_signaled = (so->Count > 0) ? TRUE : FALSE;
        } else {
            return FALSE;
        }
        return TRUE;
    }
    if (h >= 0x2001ULL && h < (0x2000ULL + MAX_USER_THREADS64)) {
        uint32_t slot = (uint32_t)(h - 0x2000ULL);
        if ((pr->WorkerThrHandleMask & (1U << slot)) == 0U) return FALSE;
        if (!g_UserThreads64[slot].Active || g_UserThreads64[slot].ProcIdx != pidx) return FALSE;
        *out_signaled = g_UserThreads64[slot].Exited;
        return TRUE;
    }
    if (h >= APEX64_CHILD_PROC_BASE + 1ULL && h < APEX64_CHILD_PROC_BASE + MAX_USER_PROCS64) {
        uint32_t cidx = (uint32_t)(h - APEX64_CHILD_PROC_BASE);
        if (cidx == pidx || !g_UserProcs64[cidx].InUse || !g_UserProcs64[cidx].ProcHandleOpen) return FALSE;
        *out_signaled = g_UserProcs64[cidx].Exited;
        return TRUE;
    }
    if (h >= APEX64_CHILD_THREAD_BASE + 1ULL && h < APEX64_CHILD_THREAD_BASE + MAX_USER_PROCS64) {
        uint32_t cidx = (uint32_t)(h - APEX64_CHILD_THREAD_BASE);
        if (cidx == pidx || !g_UserProcs64[cidx].InUse || !g_UserProcs64[cidx].ThreadHandleOpen) return FALSE;
        *out_signaled = g_UserProcs64[cidx].Exited;
        return TRUE;
    }
    return FALSE;
}

static void ps64_handle_acquire_locked(uint32_t pidx, uint64_t tid, uint64_t h, BOOLEAN *out_abandoned) {
    if (out_abandoned) *out_abandoned = FALSE;
    if (h >= APEX64_SYNC_HANDLE_BASE && h < APEX64_SYNC_HANDLE_BASE + APEX64_MAX_SYNC_OBJS) {
        uint32_t si = (uint32_t)(h - APEX64_SYNC_HANDLE_BASE);
        APEX64_SYNC_OBJ *so = &g_SyncObjs64[si];
        if (so->Type == APEX64_SYNC_TYPE_EVENT) {
            if (!so->ManualReset) so->Signaled = FALSE;
        } else if (so->Type == APEX64_SYNC_TYPE_MUTEX) {
            if (so->Recursion == 0U) {
                if (out_abandoned) *out_abandoned = so->Abandoned;
                so->Abandoned         = FALSE;
                so->MutexOwnerProcIdx = pidx;
                so->MutexOwnerTid     = tid;
                so->Recursion         = 1U;
            } else if (so->MutexOwnerProcIdx == pidx && so->MutexOwnerTid == tid) {
                so->Recursion++;
            }
        } else if (so->Type == APEX64_SYNC_TYPE_SEMAPHORE) {
            if (so->Count > 0) so->Count--;
        }
    }
}

static int ps64_try_satisfy_wait_locked(uint32_t pidx, uint64_t tid,
                                        const uint64_t *handles, uint32_t count,
                                        BOOLEAN wait_all, NTSTATUS *out_status) {
    if (count == 0U || count > APEX64_MAX_WAIT_HANDLES) {
        *out_status = STATUS_INVALID_PARAMETER;
        return -1;
    }
    uint32_t first_idx = count;
    BOOLEAN  all_sig   = TRUE;
    for (uint32_t i = 0U; i < count; ++i) {
        BOOLEAN sig = FALSE, ab = FALSE;
        if (!ps64_handle_check_locked(pidx, tid, handles[i], &sig, &ab)) {
            *out_status = STATUS_INVALID_HANDLE;
            return -1;
        }
        if (sig && first_idx == count) first_idx = i;
        if (!sig) all_sig = FALSE;
    }
    if (wait_all) {
        if (!all_sig) return 0;
        BOOLEAN any_ab = FALSE;
        for (uint32_t i = 0U; i < count; ++i) {
            BOOLEAN ab = FALSE;
            ps64_handle_acquire_locked(pidx, tid, handles[i], &ab);
            if (ab) any_ab = TRUE;
        }
        *out_status = any_ab ? STATUS_ABANDONED_WAIT_0 : STATUS_SUCCESS;
        return 1;
    }
    if (first_idx < count) {
        BOOLEAN ab = FALSE;
        ps64_handle_acquire_locked(pidx, tid, handles[first_idx], &ab);
        *out_status = ab ? (NTSTATUS)(STATUS_ABANDONED_WAIT_0 + (NTSTATUS)first_idx)
                         : (NTSTATUS)first_idx;
        return 1;
    }
    return 0;
}

static void ps64_wake_sync_waiters_locked(void) {
    for (;;) {
        uint32_t best = MAX_USER_THREADS64;
        uint64_t best_seq = 0xFFFFFFFFFFFFFFFFULL;
        for (uint32_t i = 0U; i < MAX_USER_THREADS64; ++i) {
            PS64_USER_THREAD *t = &g_UserThreads64[i];
            if (!t->Active || t->Exited || t->State != THR64_BLOCKED_SYNC) continue;
            BOOLEAN all_sig = TRUE;
            BOOLEAN any_sig = FALSE;
            BOOLEAN invalid = FALSE;
            for (uint32_t k = 0U; k < (uint32_t)t->WaitCount; ++k) {
                BOOLEAN sig = FALSE, ab = FALSE;
                if (!ps64_handle_check_locked(t->ProcIdx, t->Tid, t->WaitHandles[k], &sig, &ab)) {
                    invalid = TRUE;
                    break;
                }
                if (sig) any_sig = TRUE;
                else     all_sig = FALSE;
            }
            if (invalid || (t->WaitAll ? all_sig : any_sig)) {
                if (t->WaitSeq < best_seq) {
                    best_seq = t->WaitSeq;
                    best = i;
                }
            }
        }
        if (best == MAX_USER_THREADS64) break;
        PS64_USER_THREAD *w = &g_UserThreads64[best];
        NTSTATUS wst = STATUS_INVALID_HANDLE;
        int rc = ps64_try_satisfy_wait_locked(w->ProcIdx, w->Tid, w->WaitHandles,
                                              (uint32_t)w->WaitCount, w->WaitAll, &wst);
        if (rc != 0) {
            w->TrapFrame.Rax = (uint64_t)(int64_t)wst;
            ps64_clear_thread_wait(w);
        } else {
            break;
        }
    }
}

static void ps64_fail_waiters_on_handle_locked(uint32_t pidx, uint64_t closed_handle) {
    for (uint32_t i = 0U; i < MAX_USER_THREADS64; ++i) {
        PS64_USER_THREAD *t = &g_UserThreads64[i];
        if (!t->Active || t->Exited || t->State != THR64_BLOCKED_SYNC) continue;
        if (t->ProcIdx != pidx) continue;
        for (uint32_t k = 0U; k < (uint32_t)t->WaitCount; ++k) {
            if (t->WaitHandles[k] == closed_handle) {
                t->TrapFrame.Rax = (uint64_t)(int64_t)STATUS_INVALID_HANDLE;
                ps64_clear_thread_wait(t);
                break;
            }
        }
    }
}

static void ps64_abandon_thread_mutexes_locked(uint32_t pidx, uint64_t tid) {
    BOOLEAN any = FALSE;
    for (uint32_t i = 0U; i < APEX64_MAX_SYNC_OBJS; ++i) {
        APEX64_SYNC_OBJ *so = &g_SyncObjs64[i];
        if (so->InUse && so->Type == APEX64_SYNC_TYPE_MUTEX &&
            so->Recursion > 0U && so->MutexOwnerProcIdx == pidx && so->MutexOwnerTid == tid) {
            so->Recursion         = 0U;
            so->MutexOwnerTid     = 0ULL;
            so->MutexOwnerProcIdx = 0U;
            so->Abandoned         = TRUE;
            any = TRUE;
        }
    }
    if (any) ps64_wake_sync_waiters_locked();
}

static void ps64_release_proc_sync(uint32_t pidx) {
    if (pidx >= MAX_USER_PROCS64) return;
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
    PS64_USER_PROCESS *pr = &g_UserProcs64[pidx];
    for (uint32_t i = 0U; i < APEX64_MAX_SYNC_OBJS; ++i) {
        uint32_t bit = (1U << i);
        if ((pr->SyncHandleMask & bit) || (g_SyncObjs64[i].InUse && g_SyncObjs64[i].OwnerProcIdx == pidx)) {
            pr->SyncHandleMask &= ~bit;
            ps64_fail_waiters_on_handle_locked(pidx, APEX64_SYNC_HANDLE_BASE + (uint64_t)i);
            g_SyncObjs64[i].InUse             = FALSE;
            g_SyncObjs64[i].ManualReset       = FALSE;
            g_SyncObjs64[i].Signaled          = FALSE;
            g_SyncObjs64[i].Abandoned         = FALSE;
            g_SyncObjs64[i].Type              = 0U;
            g_SyncObjs64[i].OwnerProcIdx      = 0U;
            g_SyncObjs64[i].MutexOwnerProcIdx = 0U;
            g_SyncObjs64[i].Recursion         = 0U;
            g_SyncObjs64[i].MutexOwnerTid     = 0ULL;
            g_SyncObjs64[i].Count             = 0;
            g_SyncObjs64[i].MaxCount          = 0;
        }
    }
    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
}

static void ps64_wake_pipe_waiters_under_pipelock(uint32_t pipe_idx, BOOLEAN wake_readers, BOOLEAN wake_writers) {
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
    for (uint32_t i = 0U; i < MAX_USER_THREADS64; ++i) {
        PS64_USER_THREAD *t = &g_UserThreads64[i];
        if (!t->Active || t->Exited) continue;
        if (t->WaitPipeIdx != pipe_idx) continue;
        if (wake_readers && t->State == THR64_BLOCKED_PIPE_RD) {
            ps64_clear_thread_wait(t);
        } else if (wake_writers && t->State == THR64_BLOCKED_PIPE_WR) {
            ps64_clear_thread_wait(t);
        }
    }
    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
}

static void ps64_wake_expired_timers_locked(void) {
    uint64_t now = g_BspPcr64.TickCount;
    for (uint32_t i = 0U; i < MAX_USER_THREADS64; ++i) {
        PS64_USER_THREAD *t = &g_UserThreads64[i];
        if (!t->Active || t->Exited || !t->HasTimeout) continue;
        if ((int64_t)(now - t->WakeTick) >= 0) {
            if (t->State == THR64_BLOCKED_SLEEP) {
                t->TrapFrame.Rax = (uint64_t)(int64_t)STATUS_SUCCESS;
                ps64_clear_thread_wait(t);
            } else if (t->State == THR64_BLOCKED_SYNC) {
                t->TrapFrame.Rax = (uint64_t)(int64_t)STATUS_TIMEOUT;
                ps64_clear_thread_wait(t);
            }
        }
    }
}

static BOOLEAN ps64_has_other_live_progress_locked(uint32_t exclude_slot) {
    for (uint32_t i = 0U; i < MAX_USER_THREADS64; ++i) {
        if (i == exclude_slot) continue;
        const PS64_USER_THREAD *t = &g_UserThreads64[i];
        if (t->Active && !t->Exited && (t->State == THR64_READY || t->HasTimeout)) {
            return TRUE;
        }
    }
    return FALSE;
}

static void __attribute__((noreturn))
ps64_switch_or_idle_noreturn(KLOCK_STATE64 *ls, uint32_t from_slot,
                             uint64_t from_cr3, BOOLEAN count_block_switch) {
    for (;;) {
        ps64_wake_expired_timers_locked();
        uint32_t next = MAX_USER_THREADS64;
        for (uint32_t step = 1U; step <= MAX_USER_THREADS64; ++step) {
            uint32_t cand = (from_slot + step) % MAX_USER_THREADS64;
            if (g_UserThreads64[cand].Active && !g_UserThreads64[cand].Exited &&
                g_UserThreads64[cand].State == THR64_READY) {
                next = cand;
                break;
            }
        }
        if (next < MAX_USER_THREADS64) {
            ps64_refresh_preempt_flag_locked();
            uint64_t cur_hw_cr3 = 0ULL;
            __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_hw_cr3));
            cur_hw_cr3 &= ~0xFFFULL;
            uint64_t new_cr3 = g_UserThreads64[next].Cr3Phys & ~0xFFFULL;
            g_CurUserThreadIdx64 = next;
            if (count_block_switch) {
                g_BlockSwitches64++;
            }
            g_BounceFrame64 = g_UserThreads64[next].TrapFrame;
            for (uint32_t bi = 0U; bi < 512U; ++bi) {
                g_BounceFx64[bi] = g_UserThreads64[next].FxSaveArea[bi];
            }
            if (new_cr3 != 0ULL && new_cr3 != cur_hw_cr3) {
                __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(new_cr3) : "memory");
                g_CrossCr3Switches64++;
            } else if (from_cr3 != 0ULL && new_cr3 != 0ULL && (from_cr3 & ~0xFFFULL) != new_cr3) {
                g_CrossCr3Switches64++;
            }
            KiSetUserTebGs64(g_UserThreads64[next].TebVa);
            ls->SavedRflags &= ~0x200ULL;
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, ls);
            KiResumeUserTrapFrame64(&g_BounceFrame64, g_BounceFx64);
        }

        BOOLEAN any_timed = FALSE;
        uint32_t victim = MAX_USER_THREADS64;
        uint64_t victim_seq = 0xFFFFFFFFFFFFFFFFULL;
        for (uint32_t i = 0U; i < MAX_USER_THREADS64; ++i) {
            const PS64_USER_THREAD *t = &g_UserThreads64[i];
            if (!t->Active || t->Exited) continue;
            if (t->HasTimeout) {
                any_timed = TRUE;
                break;
            }
            if (t->WaitSeq < victim_seq) {
                victim_seq = t->WaitSeq;
                victim = i;
            }
        }
        if (any_timed) {
            ls->SavedRflags &= ~0x200ULL;
            ls->OldIrql      = PASSIVE_LEVEL;
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, ls);
            __asm__ __volatile__ ("sti; hlt; cli" ::: "memory");
            g_IdleHltCount64++;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, ls);
            continue;
        }
        if (victim < MAX_USER_THREADS64) {
            PS64_USER_THREAD *vt = &g_UserThreads64[victim];
            if (vt->State == THR64_BLOCKED_PIPE_RD || vt->State == THR64_BLOCKED_PIPE_WR) {
                vt->TrapFrame.Rip += 2ULL;
            }
            vt->TrapFrame.Rax = (uint64_t)(int64_t)STATUS_POSSIBLE_DEADLOCK;
            ps64_clear_thread_wait(vt);
            continue;
        }
        g_PreemptMode64 = FALSE;
        Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, ls);
        Ps64TerminateCurrentNative(STATUS_SUCCESS);
    }
}

static inline uint32_t ps64_current_proc_idx(void) {
    uint32_t t = g_CurUserThreadIdx64;
    if (t < MAX_USER_THREADS64 && g_UserThreads64[t].Active &&
        g_UserThreads64[t].ProcIdx < MAX_USER_PROCS64) {
        return g_UserThreads64[t].ProcIdx;
    }
    return 0U;
}

static void ps64_sync_ldr_for_proc(uint32_t pidx) {
    if (pidx >= MAX_USER_PROCS64 || g_LdrOwnerProcIdx64 == pidx) return;
    if (g_LdrOwnerProcIdx64 < MAX_USER_PROCS64 && g_UserProcs64[g_LdrOwnerProcIdx64].InUse) {
        LdrSaveModuleTable(g_UserProcs64[g_LdrOwnerProcIdx64].LdrModules);
    }
    LdrRestoreModuleTable(g_UserProcs64[pidx].LdrModules);
    g_LdrOwnerProcIdx64 = pidx;
}

static void ps64_release_proc_handles(uint32_t pidx) {
    if (pidx >= MAX_USER_PROCS64) return;
    ps64_reset_proc_file_handles(pidx);
    KLOCK_STATE64 pls;
    Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
    PS64_USER_PROCESS *pr = &g_UserProcs64[pidx];
    for (uint32_t pi = 0; pi < APEX64_MAX_PIPES; ++pi) {
        uint32_t bit = (1U << pi);
        BOOLEAN rd_closed = FALSE;
        BOOLEAN wr_closed = FALSE;
        if (pr->PipeRdMask & bit) {
            pr->PipeRdMask &= ~bit;
            if (g_Pipes64[pi].Readers > 0U) g_Pipes64[pi].Readers--;
            if (g_Pipes64[pi].Readers == 0U) rd_closed = TRUE;
        }
        if (pr->PipeWrMask & bit) {
            pr->PipeWrMask &= ~bit;
            if (g_Pipes64[pi].Writers > 0U) g_Pipes64[pi].Writers--;
            if (g_Pipes64[pi].Writers == 0U) wr_closed = TRUE;
        }
        if (rd_closed || wr_closed) {
            ps64_wake_pipe_waiters_under_pipelock(pi, wr_closed, rd_closed);
        }
        if (g_Pipes64[pi].InUse && g_Pipes64[pi].Readers == 0U && g_Pipes64[pi].Writers == 0U) {
            g_Pipes64[pi].InUse = FALSE;
            g_Pipes64[pi].Head  = 0U;
            g_Pipes64[pi].Tail  = 0U;
            g_Pipes64[pi].Count = 0U;
        }
    }
    pr->NonInheritRdMask    = 0U;
    pr->NonInheritWrMask    = 0U;
    pr->WorkerThrHandleMask = 0U;
    pr->StdInPipe           = -1;
    pr->StdOutPipe          = -1;
    pr->StdErrPipe          = -1;
    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
    ps64_release_proc_sync(pidx);
}

static void ps64_init_proc_slot(uint32_t pidx) {
    if (pidx >= MAX_USER_PROCS64) return;
    PS64_USER_PROCESS *pr = &g_UserProcs64[pidx];
    pr->InUse            = FALSE;
    pr->Exited           = FALSE;
    pr->ProcHandleOpen   = FALSE;
    pr->ThreadHandleOpen = FALSE;
    pr->Pid              = 0ULL;
    pr->PrimaryTid       = 0ULL;
    pr->Cr3Phys          = 0ULL;
    pr->ExitStatus       = STATUS_UNSUCCESSFUL;
    pr->StdInPipe           = -1;
    pr->StdOutPipe          = -1;
    pr->StdErrPipe          = -1;
    pr->PipeRdMask          = 0U;
    pr->PipeWrMask          = 0U;
    pr->NonInheritRdMask    = 0U;
    pr->NonInheritWrMask    = 0U;
    pr->WorkerThrHandleMask = 0U;
    pr->SyncHandleMask      = 0U;
    pr->CmdLine[0]          = '\0';
    ps64_copy_cwd(pr->Cwd, "\\APEX");
    pr->SearchDir[0] = '\0';
    for (ULONG i = 0; i < APEX64_MAX_FILE_HANDLES; ++i) {
        pr->FileHandles[i].InUse       = FALSE;
        pr->FileHandles[i].Writable    = FALSE;
        pr->FileHandles[i].AppendOnly  = FALSE;
        pr->FileHandles[i].Buffer      = NULL;
        pr->FileHandles[i].Size        = 0;
        pr->FileHandles[i].Offset      = 0;
        pr->FileHandles[i].NormPath[0] = '\0';
    }
    for (ULONG i = 0; i < APEX64_MAX_FIND_HANDLES; ++i) {
        pr->FindHandles[i].InUse   = FALSE;
        pr->FindHandles[i].Count   = 0U;
        pr->FindHandles[i].Index   = 0U;
        pr->FindHandles[i].Entries = NULL;
    }
}

static void ps64_try_reap_child_locked(uint32_t pidx, uint64_t *out_cr3) {
    if (out_cr3) *out_cr3 = 0ULL;
    if (pidx == 0U || pidx >= MAX_USER_PROCS64) return;
    PS64_USER_PROCESS *pr = &g_UserProcs64[pidx];
    if (!pr->InUse || !pr->Exited) return;
    if (!pr->ProcHandleOpen && pr->Cr3Phys != 0ULL) {
        if (out_cr3) *out_cr3 = pr->Cr3Phys;
        pr->Cr3Phys = 0ULL;
    }
    if (!pr->ProcHandleOpen && !pr->ThreadHandleOpen) {
        pr->InUse  = FALSE;
        pr->Exited = FALSE;
    }
}

static void ps64_reset_all_pipes(void) {
    KLOCK_STATE64 pls;
    Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
    for (uint32_t pi = 0; pi < APEX64_MAX_PIPES; ++pi) {
        g_Pipes64[pi].InUse           = FALSE;
        g_Pipes64[pi].Head            = 0U;
        g_Pipes64[pi].Tail            = 0U;
        g_Pipes64[pi].Count           = 0U;
        g_Pipes64[pi].Readers         = 0U;
        g_Pipes64[pi].Writers         = 0U;
        g_Pipes64[pi].BlockWriteCount = 0ULL;
        g_Pipes64[pi].BlockReadCount  = 0ULL;
    }
    g_TotalPipeBlkWr64 = 0ULL;
    g_TotalPipeBlkRd64 = 0ULL;
    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
}

static NTSTATUS ps64_block_on_pipe_locked(KLOCK_STATE64 *pls, uint32_t pipe_idx,
                                          THR64_STATE bstate, const KTRAP_FRAME64 *frame,
                                          BOOLEAN can_restart) {
    uint32_t cur = g_CurUserThreadIdx64;
    if (!can_restart || !frame || cur >= MAX_USER_THREADS64 || !g_UserThreads64[cur].Active) {
        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, pls);
        return STATUS_PENDING;
    }
    KLOCK_STATE64 sls;
    Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &sls);
    if (!ps64_has_other_live_progress_locked(cur)) {
        Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &sls);
        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, pls);
        return STATUS_POSSIBLE_DEADLOCK;
    }
    PS64_USER_THREAD *t = &g_UserThreads64[cur];
    ps64_snapshot_frame_to_thread(t, frame);
    t->TrapFrame.Rip -= 2ULL;
    ps64_clear_thread_wait(t);
    t->State       = bstate;
    t->WaitPipeIdx = pipe_idx;
    t->WaitSeq     = g_NextWaitSeq64++;
    uint64_t cur_cr3 = t->Cr3Phys;
    __sync_lock_release(&g_PipeLock64.Locked);
    Ke64PreemptEnable();
    sls.SavedRflags = pls->SavedRflags;
    sls.OldIrql     = pls->OldIrql;
    ps64_switch_or_idle_noreturn(&sls, cur, cur_cr3, TRUE);
}

static NTSTATUS ps64_pipe_write_user(uint32_t pipe_idx, uint64_t user_buf,
                                     uint64_t req_len, uint64_t user_out_written,
                                     const KTRAP_FRAME64 *frame) {
    if (pipe_idx >= APEX64_MAX_PIPES) return STATUS_INVALID_HANDLE;
    if (req_len > 0ULL && user_buf == 0ULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (req_len > 0ULL && user_buf >= MM_USER_PROBE_ADDRESS64) {
        return STATUS_ACCESS_VIOLATION;
    }
    if (req_len > (4ULL * 1024ULL * 1024ULL)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (req_len > 0ULL && req_len > MM_USER_PROBE_ADDRESS64 - user_buf) {
        return STATUS_ACCESS_VIOLATION;
    }
    if (req_len == 0ULL) {
        if (user_out_written != 0ULL) {
            volatile NTSTATUS zst = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)user_out_written, sizeof(uint32_t), 4U);
                *(uint32_t *)(uintptr_t)user_out_written = 0U;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                zst = ApexGetExceptionCode();
            } APEX_END;
            return zst;
        }
        return STATUS_SUCCESS;
    }

    BOOLEAN can_restart = ps64_can_restart_syscall(frame);

    KLOCK_STATE64 pls;
    Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
    APEX64_PIPE *pipe = &g_Pipes64[pipe_idx];
    if (!pipe->InUse) {
        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
        return STATUS_INVALID_HANDLE;
    }
    if (pipe->Readers == 0U) {
        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
        return STATUS_PIPE_BROKEN;
    }
    uint32_t space = APEX64_PIPE_BUF_SIZE - pipe->Count;
    if (space == 0U) {
        pipe->BlockWriteCount++;
        g_TotalPipeBlkWr64++;
        return ps64_block_on_pipe_locked(&pls, pipe_idx, THR64_BLOCKED_PIPE_WR, frame, can_restart);
    }
    uint32_t to_write = (req_len < (uint64_t)space) ? (uint32_t)req_len : space;
    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);

    volatile NTSTATUS cp_st = STATUS_SUCCESS;
    APEX_TRY {
        if (user_out_written != 0ULL) {
            ProbeForWrite((void *)(uintptr_t)user_out_written, sizeof(uint32_t), 4U);
        }
        ProbeForRead((const void *)(uintptr_t)user_buf, to_write, 1U);
        const uint8_t *src = (const uint8_t *)(uintptr_t)user_buf;
        for (uint32_t i = 0; i < to_write; ++i) {
            g_PipeCopyBuf64[i] = src[i];
        }
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        cp_st = ApexGetExceptionCode();
    } APEX_END;
    if (!NT_SUCCESS(cp_st)) return cp_st;

    Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
    if (!pipe->InUse) {
        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
        return STATUS_INVALID_HANDLE;
    }
    if (pipe->Readers == 0U) {
        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
        return STATUS_PIPE_BROKEN;
    }
    uint32_t space2 = APEX64_PIPE_BUF_SIZE - pipe->Count;
    if (to_write > space2) to_write = space2;
    if (to_write == 0U) {
        pipe->BlockWriteCount++;
        g_TotalPipeBlkWr64++;
        return ps64_block_on_pipe_locked(&pls, pipe_idx, THR64_BLOCKED_PIPE_WR, frame, can_restart);
    }
    for (uint32_t i = 0; i < to_write; ++i) {
        pipe->Buf[pipe->Tail] = g_PipeCopyBuf64[i];
        pipe->Tail = (pipe->Tail + 1U) % APEX64_PIPE_BUF_SIZE;
    }
    pipe->Count += to_write;
    ps64_wake_pipe_waiters_under_pipelock(pipe_idx, TRUE, FALSE);
    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);

    if (user_out_written != 0ULL) {
        APEX_TRY {
            *(uint32_t *)(uintptr_t)user_out_written = to_write;
        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
            cp_st = ApexGetExceptionCode();
        } APEX_END;
    }
    return cp_st;
}

static void init_user_fxsave64(uint8_t fx[512]) {
    for (uint32_t i = 0; i < 512U; ++i) fx[i] = 0;
    fx[0]  = 0x7FU; /* x87 FCW = 0x037F */
    fx[1]  = 0x03U;
    fx[24] = 0x80U; /* MXCSR   = 0x1F80 */
    fx[25] = 0x1FU;
}

void Ke64InitializeSpinLock(KSPIN_LOCK64 *lock) {
    if (!lock) return;
    lock->Locked   = 0U;
    lock->OwnerCpu = 0U;
}

void Ke64PreemptDisable(void) {
    __sync_fetch_and_add(&g_PreemptDisableCount64, 1U);
    __asm__ __volatile__ ("" ::: "memory");
}

void Ke64PreemptEnable(void) {
    __asm__ __volatile__ ("" ::: "memory");
    if (g_PreemptDisableCount64 > 0U) {
        __sync_fetch_and_sub(&g_PreemptDisableCount64, 1U);
    }
}

void Ke64AcquireSpinLockIrqSave(KSPIN_LOCK64 *lock, KIRQL target_irql, KLOCK_STATE64 *state) {
    uint64_t rflags = 0;
    __asm__ __volatile__ ("pushfq; popq %0; cli" : "=r"(rflags) :: "memory");
    KIRQL old_irql = KeRaiseIrql64(target_irql);
    g_BspPcr64.Irql = (uint8_t)((target_irql > old_irql) ? target_irql : old_irql);
    Ke64PreemptDisable();
    if (state) {
        state->SavedRflags = rflags;
        state->OldIrql     = old_irql;
    }
    if (lock) {
        /* Uniprocessor invariant: interrupt-masked lock must never self-reenter */
        while (__sync_lock_test_and_set(&lock->Locked, 1U) != 0U) {
            __asm__ __volatile__ ("pause" ::: "memory");
        }
        lock->OwnerCpu = g_BspPcr64.CpuNumber;
    }
}

void Ke64ReleaseSpinLockIrqRestore(KSPIN_LOCK64 *lock, const KLOCK_STATE64 *state) {
    if (lock) {
        __sync_lock_release(&lock->Locked);
    }
    Ke64PreemptEnable();
    if (state) {
        KeLowerIrql64(state->OldIrql);
        g_BspPcr64.Irql = (uint8_t)state->OldIrql;
        if (state->SavedRflags & 0x200ULL) {
            __asm__ __volatile__ ("sti" ::: "memory");
        }
    }
}

uint64_t Ke64GetPreemptSwitchCount(void) { return g_PreemptSwitches64; }
uint64_t Ke64GetKernelDeferredPreemptCount(void) { return g_KernelDeferredPreempts64; }
uint64_t Ke64GetCurrentUserTid(void) {
    if (g_CurUserThreadIdx64 < MAX_USER_THREADS64 && g_UserThreads64[g_CurUserThreadIdx64].Active) {
        return g_UserThreads64[g_CurUserThreadIdx64].Tid;
    }
    return 1ULL;
}

void KiTrapHandler64(PKTRAP_FRAME64 frame) {
    g_BspPcr64.InterruptCount++;
    if (frame->Vector == 32ULL) {
        g_BspPcr64.TickCount++;
        if (g_PreemptMode64) {
            if ((frame->Cs & 0x3ULL) == 3ULL &&
                g_PreemptDisableCount64 == 0U &&
                g_BspPcr64.Irql < DISPATCH_LEVEL &&
                g_SchedLock64.Locked == 0U) {
                ps64_wake_expired_timers_locked();
                uint32_t cur = g_CurUserThreadIdx64;
                uint32_t next = cur;
                for (uint32_t step = 1U; step < MAX_USER_THREADS64; ++step) {
                    uint32_t cand = (cur + step) % MAX_USER_THREADS64;
                    if (g_UserThreads64[cand].Active && !g_UserThreads64[cand].Exited &&
                        g_UserThreads64[cand].State == THR64_READY) {
                        next = cand;
                        break;
                    }
                }
                if (next != cur && g_UserThreads64[cur].Active) {
                    g_UserThreads64[cur].TrapFrame = *frame;
                    __asm__ __volatile__ ("fxsave64 %0" : "=m"(g_UserThreads64[cur].FxSaveArea) :: "memory");
                    uint64_t old_cr3 = g_UserThreads64[cur].Cr3Phys;
                    uint64_t new_cr3 = g_UserThreads64[next].Cr3Phys;
                    g_CurUserThreadIdx64 = next;
                    g_PreemptSwitches64++;
                    if (new_cr3 != 0ULL && new_cr3 != old_cr3) {
                        __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(new_cr3) : "memory");
                        g_CrossCr3Switches64++;
                    }
                    __asm__ __volatile__ ("fxrstor64 %0" :: "m"(g_UserThreads64[next].FxSaveArea) : "memory");
                    wrmsr64(IA32_GS_BASE, g_UserThreads64[next].TebVa);
                    *frame = g_UserThreads64[next].TrapFrame;
                }
            } else if ((frame->Cs & 0x3ULL) == 0ULL) {
                g_KernelDeferredPreempts64++;
            }
        }
        Hal64EndInterrupt(0);
        return;
    }
    if (frame->Vector == 33ULL) {
        Ps2HandleKeyboardIrq();
        Hal64EndInterrupt(1);
        return;
    }
    if (frame->Vector == 44ULL) {
        extern BOOLEAN KiDispatchRegisteredIrq(ULONG irq);
        Ps2HandleMouseIrq();
        KiDispatchRegisteredIrq(12U);
        Hal64EndInterrupt(12);
        return;
    }
    if (frame->Vector >= 34ULL && frame->Vector <= 47ULL) {
        extern BOOLEAN KiDispatchRegisteredIrq(ULONG irq);
        extern ULONG   KiDrainDpcQueue(void);
        ULONG irq = (ULONG)(frame->Vector - 32ULL);
        KiDispatchRegisteredIrq(irq);
        Hal64EndInterrupt(irq);
        KiDrainDpcQueue();
        return;
    }
    uint64_t cr2 = 0;
    NTSTATUS m65_pf_st = STATUS_ACCESS_VIOLATION;
    if (frame->Vector == 14ULL) {
        __asm__ __volatile__ ("movq %%cr2, %0" : "=r"(cr2));
        if (g_InUser64 && cr2 >= MM65_NULL_GUARD_LIMIT && cr2 < MM_USER_PROBE_ADDRESS64) {
            uint64_t cur_cr3 = 0ULL;
            __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
            cur_cr3 &= ~0xFFFULL;
            uint64_t new_lim = 0ULL, teb_va = 0ULL;
            m65_pf_st = Mm65HandlePageFault(cur_cr3, cr2, frame->ErrCode, &new_lim, &teb_va);
            if (m65_pf_st == STATUS_SUCCESS) {
                if (new_lim != 0ULL && teb_va != 0ULL) {
                    ((PTEB64)(uintptr_t)teb_va)->StackLimit = new_lim;
                }
                return; /* Demand-zero / guard-stack / COW fault resolved transparently */
            }
        }
    }

    /* Phase 16B: Contain Ring 3 user-mode exceptions to the faulting process */
    if ((frame->Cs & 0x3ULL) == 3ULL && g_InUser64) {
        g_LastUserFault64.Faulted = TRUE;
        g_LastUserFault64.Vector  = frame->Vector;
        g_LastUserFault64.ErrCode = frame->ErrCode;
        g_LastUserFault64.Rip     = frame->Rip;
        g_LastUserFault64.Cr2     = cr2;
        NTSTATUS fault_st = STATUS_UNSUCCESSFUL;
        if (frame->Vector == 14ULL) {
            fault_st = (m65_pf_st == STATUS_STACK_OVERFLOW || m65_pf_st == STATUS_GUARD_PAGE_VIOLATION)
                       ? m65_pf_st : STATUS_ACCESS_VIOLATION;
        }
        else if (frame->Vector == 0ULL)  fault_st = (NTSTATUS)0xC0000094L; /* STATUS_INTEGER_DIVIDE_BY_ZERO */
        else if (frame->Vector == 6ULL)  fault_st = (NTSTATUS)0xC000001DL; /* STATUS_ILLEGAL_INSTRUCTION */
        Hal64Puts("[PS64] User-mode exception caught (Vec=");
        Hal64PrintHex(frame->Vector);
        Hal64Puts(" RIP="); Hal64PrintHex(frame->Rip);
        Hal64Puts(" CR2="); Hal64PrintHex(cr2);
        Hal64Puts(") — terminating faulting process safely.\n");
        __asm__ __volatile__ ("swapgs" ::: "memory");
        Pe64DbgDumpCrashBacktrace(frame->Vector, frame->ErrCode,
                                  frame->Rip, frame->Rsp, frame->Rbp, cr2);
        Ps64TerminateCurrentNative(fault_st);
    }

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

    static volatile BOOLEAN s_InBugcheck64 = FALSE;
    __asm__ __volatile__ ("cli");
    if (s_InBugcheck64) {
        Hal64Puts("\n*** DOUBLE KERNEL EXCEPTION — HALTING ***\n");
        for (;;) __asm__ __volatile__ ("hlt");
    }
    s_InBugcheck64 = TRUE;
    ULONG stop_code = g_InUser64 ? BUGCHECK_KERNEL_MODE_EXCEPTION : BUGCHECK_SYSTEM_THREAD_EXCEPTION;
    Hal64Puts("\n*** STOP: AMD64 KERNEL EXCEPTION (Code=");
    Hal64PrintHex(stop_code);
    Hal64Puts(") ***\n  Vector=");
    Hal64PrintHex(frame->Vector);
    Hal64Puts(" RIP="); Hal64PrintHex(frame->Rip);
    Hal64Puts(" Err="); Hal64PrintHex(frame->ErrCode);
    Hal64Puts(" CR2="); Hal64PrintHex(cr2); Hal64Puts("\n");
    for (;;) __asm__ __volatile__ ("hlt");
}


/* =========================================================================
 * Milestone 20: Bounded Ring 3 Win32k/GDI64 Subsystem (No KeUserModeCallback)
 * ========================================================================= */
#define APEX64_MAX_GUI_WNDS        16U
#define APEX64_MAX_GUI_BRUSHES     32U
#define APEX64_MAX_GUI_DCS         32U
#define APEX64_MAX_GUI_BITMAPS     16U
#define APEX64_MAX_GUI_RGNS        16U
#define APEX64_GUI_MSG_CAP         64U
#define APEX64_MAX_BMP_DIM         1024
#define APEX64_MAX_BMP_BYTES       (4ULL * 1024ULL * 1024ULL)
#define APEX64_MAX_PROC_BMP_BYTES  (8ULL * 1024ULL * 1024ULL)

#define APEX64_ROP_SRCCOPY         0x00CC0020U
#define APEX64_ROP_NOTSRCCOPY      0x00330008U
#define APEX64_ROP_SRCINVERT       0x00660046U
#define APEX64_ROP_PATCOPY         0x00F00021U
#define APEX64_ROP_BLACKNESS       0x00000042U
#define APEX64_ROP_WHITENESS       0x00FF0062U

#define APEX64_RGN_ERROR           0U
#define APEX64_RGN_NULLREGION      1U
#define APEX64_RGN_SIMPLEREGION    2U

typedef struct _GUI64_WND {
    BOOLEAN  InUse;
    BOOLEAN  Visible;
    BOOLEAN  NeedsPaint;
    BOOLEAN  EraseBg;
    uint32_t OwnerProcIdx;
    HWND     Handle;
    uint32_t Style;
    uint32_t ExStyle;
} GUI64_WND;

typedef struct _GUI64_BRUSH {
    BOOLEAN  InUse;
    uint32_t OwnerProcIdx;
    uint32_t Argb;
} GUI64_BRUSH;

typedef struct _GUI64_BITMAP {
    BOOLEAN  InUse;
    BOOLEAN  BottomUp;
    BOOLEAN  IsDib;
    uint32_t OwnerProcIdx;
    int32_t  Width;
    int32_t  Height;
    int32_t  SelectedByDc; /* -1 when unselected */
    uint64_t UserVa;
    SIZE_T   MappedBytes;
} GUI64_BITMAP;

typedef struct _GUI64_RGN {
    BOOLEAN  InUse;
    BOOLEAN  IsEmpty;
    uint32_t OwnerProcIdx;
    int32_t  Left;
    int32_t  Top;
    int32_t  Right;
    int32_t  Bottom;
} GUI64_RGN;

typedef struct _GUI64_DC {
    BOOLEAN  InUse;
    BOOLEAN  IsPaintDc;
    BOOLEAN  IsMemDc;
    BOOLEAN  HasClip;
    BOOLEAN  ClipEmpty;
    uint32_t OwnerProcIdx;
    HWND     Hwnd;
    uint32_t TextColorArgb;
    uint32_t BkColorArgb;
    uint32_t BkMode; /* 1=TRANSPARENT, 2=OPAQUE */
    uint64_t SelectedBrush;
    uint64_t SelectedBitmap;
    int32_t  ClipLeft;
    int32_t  ClipTop;
    int32_t  ClipRight;
    int32_t  ClipBottom;
} GUI64_DC;

typedef struct _GUI64_MSG_QUEUE {
    APEX64_WIN_MSG Items[APEX64_GUI_MSG_CAP];
    uint32_t Head;
    uint32_t Tail;
    uint32_t Count;
} GUI64_MSG_QUEUE;

static GUI64_WND       g_GuiWnds64[APEX64_MAX_GUI_WNDS];
static GUI64_BRUSH     g_GuiBrushes64[APEX64_MAX_GUI_BRUSHES];
static GUI64_BITMAP    g_GuiBitmaps64[APEX64_MAX_GUI_BITMAPS];
static GUI64_RGN       g_GuiRgns64[APEX64_MAX_GUI_RGNS];
static GUI64_DC        g_GuiDcs64[APEX64_MAX_GUI_DCS];
static GUI64_MSG_QUEUE g_GuiMsgQ64[MAX_USER_PROCS64];
static HWND            g_GuiFocusHwnd64[MAX_USER_PROCS64];
static uint32_t        g_LastGuiLeakWins64    = 0U;
static uint32_t        g_LastGuiLeakBrushes64 = 0U;
static uint32_t        g_LastGuiLeakDcs64     = 0U;
static uint32_t        g_LastGuiLeakBitmaps64 = 0U;
static uint32_t        g_LastGuiLeakRgns64    = 0U;

static uint32_t gui64_cur_proc_idx(void) {
    uint32_t t = g_CurUserThreadIdx64;
    if (g_InUser64 && t < MAX_USER_THREADS64 && g_UserThreads64[t].Active) {
        uint32_t pi = g_UserThreads64[t].ProcIdx;
        if (pi < MAX_USER_PROCS64) return pi;
    }
    return 0U;
}

static BOOLEAN gui64_copy_from_user(uint64_t user_ptr, void *kdst, SIZE_T len) {
    if (!kdst || len == 0 || user_ptr == 0 || user_ptr >= MM_USER_PROBE_ADDRESS64) return FALSE;
    if (len > MM_USER_PROBE_ADDRESS64 - user_ptr) return FALSE;
    volatile BOOLEAN ok = TRUE;
    APEX_TRY {
        ProbeForRead((const void *)(uintptr_t)user_ptr, len, 1U);
        const uint8_t *s = (const uint8_t *)(uintptr_t)user_ptr;
        uint8_t *d = (uint8_t *)kdst;
        for (SIZE_T i = 0; i < len; ++i) d[i] = s[i];
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        ok = FALSE;
    } APEX_END;
    return ok;
}

static BOOLEAN gui64_copy_to_user(uint64_t user_ptr, const void *ksrc, SIZE_T len) {
    if (!ksrc || len == 0 || user_ptr == 0 || user_ptr >= MM_USER_PROBE_ADDRESS64) return FALSE;
    if (len > MM_USER_PROBE_ADDRESS64 - user_ptr) return FALSE;
    volatile BOOLEAN ok = TRUE;
    APEX_TRY {
        ProbeForWrite((void *)(uintptr_t)user_ptr, len, 1U);
        const uint8_t *s = (const uint8_t *)ksrc;
        uint8_t *d = (uint8_t *)(uintptr_t)user_ptr;
        for (SIZE_T i = 0; i < len; ++i) d[i] = s[i];
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        ok = FALSE;
    } APEX_END;
    return ok;
}

BOOLEAN ApexCopyFromUser64(uint64_t user_va, void *kdst, size_t len) {
    return gui64_copy_from_user(user_va, kdst, (SIZE_T)len);
}

BOOLEAN ApexCopyToUser64(uint64_t user_va, const void *ksrc, size_t len) {
    return gui64_copy_to_user(user_va, ksrc, (SIZE_T)len);
}

BOOLEAN ApexCopyUserCStr64(uint64_t user_va, char *kdst, size_t cap) {
    return copy_user_cstr64(user_va, kdst, (SIZE_T)cap);
}

static GUI64_WND *gui64_find_wnd(uint32_t pidx, HWND hwnd) {
    if (hwnd == 0) return NULL;
    for (uint32_t i = 0; i < APEX64_MAX_GUI_WNDS; ++i) {
        if (g_GuiWnds64[i].InUse && g_GuiWnds64[i].OwnerProcIdx == pidx && g_GuiWnds64[i].Handle == hwnd) {
            return &g_GuiWnds64[i];
        }
    }
    return NULL;
}

static GUI64_DC *gui64_find_dc(uint32_t pidx, uint64_t hdc) {
    if (hdc < APEX64_GDI_DC_BASE || hdc >= APEX64_GDI_DC_BASE + APEX64_MAX_GUI_DCS) return NULL;
    GUI64_DC *dc = &g_GuiDcs64[hdc - APEX64_GDI_DC_BASE];
    if (!dc->InUse || dc->OwnerProcIdx != pidx) return NULL;
    return dc;
}

static GUI64_BITMAP *gui64_find_bitmap(uint32_t pidx, uint64_t hbm) {
    if (hbm < APEX64_GDI_BITMAP_BASE || hbm >= APEX64_GDI_BITMAP_BASE + APEX64_MAX_GUI_BITMAPS) return NULL;
    GUI64_BITMAP *bm = &g_GuiBitmaps64[hbm - APEX64_GDI_BITMAP_BASE];
    if (!bm->InUse || bm->OwnerProcIdx != pidx) return NULL;
    return bm;
}

static GUI64_RGN *gui64_find_rgn(uint32_t pidx, uint64_t hrgn) {
    if (hrgn < APEX64_GDI_RGN_BASE || hrgn >= APEX64_GDI_RGN_BASE + APEX64_MAX_GUI_RGNS) return NULL;
    GUI64_RGN *rg = &g_GuiRgns64[hrgn - APEX64_GDI_RGN_BASE];
    if (!rg->InUse || rg->OwnerProcIdx != pidx) return NULL;
    return rg;
}

static void gui64_dc_unselect_bitmap(uint32_t pidx, GUI64_DC *dc) {
    if (!dc || !dc->IsMemDc) return;
    GUI64_BITMAP *bm = gui64_find_bitmap(pidx, dc->SelectedBitmap);
    if (bm && bm->SelectedByDc == (int32_t)(dc - g_GuiDcs64)) {
        bm->SelectedByDc = -1;
    }
    dc->SelectedBitmap = APEX64_GDI_DEFAULT_BITMAP;
}

static uint32_t gui64_dc_effective_clip(uint32_t pidx, const GUI64_DC *dc,
                                        int32_t *out_x0, int32_t *out_y0,
                                        int32_t *out_x1, int32_t *out_y1,
                                        LONG *out_cx, LONG *out_cy) {
    LONG cx = 0, cy = 0, sw = 0, sh = 0;
    if (!dc) return APEX64_RGN_ERROR;
    if (!dc->IsMemDc) {
        if (!Win32kGetWindowClientRect(dc->Hwnd, &cx, &cy, &sw, &sh)) {
            return APEX64_RGN_ERROR;
        }
    } else {
        if (dc->SelectedBitmap == APEX64_GDI_DEFAULT_BITMAP) {
            sw = 1;
            sh = 1;
        } else {
            GUI64_BITMAP *bm = gui64_find_bitmap(pidx, dc->SelectedBitmap);
            if (!bm) return APEX64_RGN_ERROR;
            sw = (LONG)bm->Width;
            sh = (LONG)bm->Height;
        }
    }
    if (out_cx) *out_cx = cx;
    if (out_cy) *out_cy = cy;
    int32_t x0 = 0;
    int32_t y0 = 0;
    int32_t x1 = (int32_t)sw;
    int32_t y1 = (int32_t)sh;
    if (dc->ClipEmpty) {
        if (out_x0) *out_x0 = 0;
        if (out_y0) *out_y0 = 0;
        if (out_x1) *out_x1 = 0;
        if (out_y1) *out_y1 = 0;
        return APEX64_RGN_NULLREGION;
    }
    if (dc->HasClip) {
        if (dc->ClipLeft   > x0) x0 = dc->ClipLeft;
        if (dc->ClipTop    > y0) y0 = dc->ClipTop;
        if (dc->ClipRight  < x1) x1 = dc->ClipRight;
        if (dc->ClipBottom < y1) y1 = dc->ClipBottom;
    }
    if (x1 <= x0 || y1 <= y0) {
        if (out_x0) *out_x0 = 0;
        if (out_y0) *out_y0 = 0;
        if (out_x1) *out_x1 = 0;
        if (out_y1) *out_y1 = 0;
        return APEX64_RGN_NULLREGION;
    }
    if (out_x0) *out_x0 = x0;
    if (out_y0) *out_y0 = y0;
    if (out_x1) *out_x1 = x1;
    if (out_y1) *out_y1 = y1;
    return APEX64_RGN_SIMPLEREGION;
}

static NTSTATUS gui64_fill_dc_rect(uint32_t pidx, const GUI64_DC *dc,
                                   int64_t left, int64_t top,
                                   int64_t right, int64_t bottom,
                                   uint32_t argb) {
    int32_t ex0 = 0, ey0 = 0, ex1 = 0, ey1 = 0;
    LONG cx = 0, cy = 0;
    uint32_t ct = gui64_dc_effective_clip(pidx, dc, &ex0, &ey0, &ex1, &ey1, &cx, &cy);
    if (ct == APEX64_RGN_ERROR) return STATUS_INVALID_HANDLE;
    if (ct == APEX64_RGN_NULLREGION) return STATUS_SUCCESS;
    if (left   < (int64_t)ex0) left   = (int64_t)ex0;
    if (top    < (int64_t)ey0) top    = (int64_t)ey0;
    if (right  > (int64_t)ex1) right  = (int64_t)ex1;
    if (bottom > (int64_t)ey1) bottom = (int64_t)ey1;
    if (right <= left || bottom <= top) return STATUS_SUCCESS;

    if (!dc->IsMemDc) {
        Win32kFillRectClipped(dc->Hwnd, cx + (LONG)left, cy + (LONG)top,
                              (LONG)(right - left), (LONG)(bottom - top), argb);
        return STATUS_SUCCESS;
    }
    GUI64_BITMAP *bm = gui64_find_bitmap(pidx, dc->SelectedBitmap);
    if (!bm) return STATUS_SUCCESS; /* Default 1x1 stock bitmap is a no-op surface */
    SIZE_T byte_sz = (SIZE_T)bm->Width * (SIZE_T)bm->Height * 4U;
    volatile BOOLEAN ok = TRUE;
    APEX_TRY {
        ProbeForWrite((void *)(uintptr_t)bm->UserVa, byte_sz, 4U);
        uint32_t *pix = (uint32_t *)(uintptr_t)bm->UserVa;
        int32_t bw = bm->Width;
        int32_t bh = bm->Height;
        for (int32_t y = (int32_t)top; y < (int32_t)bottom; ++y) {
            int32_t my = bm->BottomUp ? (bh - 1 - y) : y;
            uint32_t *row = pix + (SIZE_T)my * (SIZE_T)bw;
            for (int32_t x = (int32_t)left; x < (int32_t)right; ++x) {
                row[x] = argb;
            }
        }
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        ok = FALSE;
    } APEX_END;
    return ok ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
}

static BOOLEAN gui64_resolve_brush(uint32_t pidx, uint64_t hbrush, uint32_t *out_argb, BOOLEAN *out_is_null) {
    if (out_is_null) *out_is_null = FALSE;
    if (hbrush >= APEX64_GDI_STOCK_BASE && hbrush <= APEX64_GDI_STOCK_BASE + 5ULL) {
        switch (hbrush - APEX64_GDI_STOCK_BASE) {
            case 0ULL: *out_argb = 0xFFFFFFFFU; return TRUE; /* WHITE_BRUSH */
            case 1ULL: *out_argb = 0xFFC0C0C0U; return TRUE; /* LTGRAY_BRUSH */
            case 2ULL: *out_argb = 0xFF808080U; return TRUE; /* GRAY_BRUSH */
            case 3ULL: *out_argb = 0xFF404040U; return TRUE; /* DKGRAY_BRUSH */
            case 4ULL: *out_argb = 0xFF000000U; return TRUE; /* BLACK_BRUSH */
            case 5ULL: *out_argb = 0x00000000U; if (out_is_null) *out_is_null = TRUE; return TRUE; /* NULL_BRUSH */
            default: return FALSE;
        }
    }
    if (hbrush >= APEX64_GDI_BRUSH_BASE && hbrush < APEX64_GDI_BRUSH_BASE + APEX64_MAX_GUI_BRUSHES) {
        GUI64_BRUSH *b = &g_GuiBrushes64[hbrush - APEX64_GDI_BRUSH_BASE];
        if (!b->InUse || b->OwnerProcIdx != pidx) return FALSE;
        *out_argb = b->Argb;
        return TRUE;
    }
    return FALSE;
}

static void gui64_push_msg_pt(uint32_t pidx, HWND hwnd, uint32_t msg, uint64_t wp, uint64_t lp, int32_t ptx, int32_t pty) {
    if (pidx >= MAX_USER_PROCS64) return;
    GUI64_MSG_QUEUE *q = &g_GuiMsgQ64[pidx];
    if (msg == WM_MOUSEMOVE && q->Count > 0U) {
        uint32_t last = (q->Tail + APEX64_GUI_MSG_CAP - 1U) % APEX64_GUI_MSG_CAP;
        if (q->Items[last].Message == WM_MOUSEMOVE && (HWND)q->Items[last].Hwnd == hwnd) {
            q->Items[last].WParam = wp;
            q->Items[last].LParam = lp;
            q->Items[last].PtX    = ptx;
            q->Items[last].PtY    = pty;
            q->Items[last].Time   = (uint32_t)g_BspPcr64.TickCount;
            return;
        }
    }
    if (q->Count >= APEX64_GUI_MSG_CAP) return;
    APEX64_WIN_MSG *m = &q->Items[q->Tail];
    m->Hwnd    = (uint64_t)hwnd;
    m->Message = msg;
    m->Time    = (uint32_t)g_BspPcr64.TickCount;
    m->WParam  = wp;
    m->LParam  = lp;
    m->PtX     = ptx;
    m->PtY     = pty;
    q->Tail = (q->Tail + 1U) % APEX64_GUI_MSG_CAP;
    q->Count++;
}

static void gui64_push_msg(uint32_t pidx, HWND hwnd, uint32_t msg, uint64_t wp, uint64_t lp) {
    PINPUT_STATE in = Ps2GetInputState();
    int32_t ptx = in ? (int32_t)in->MouseX : 0;
    int32_t pty = in ? (int32_t)in->MouseY : 0;
    gui64_push_msg_pt(pidx, hwnd, msg, wp, lp, ptx, pty);
}

static void gui64_purge_wnd_msgs(uint32_t pidx, HWND hwnd) {
    if (pidx >= MAX_USER_PROCS64 || hwnd == 0) return;
    GUI64_MSG_QUEUE *q = &g_GuiMsgQ64[pidx];
    uint32_t write_k = 0U;
    for (uint32_t k = 0U; k < q->Count; ++k) {
        uint32_t src_i = (q->Head + k) % APEX64_GUI_MSG_CAP;
        if ((HWND)q->Items[src_i].Hwnd != hwnd) {
            uint32_t dst_i = (q->Head + write_k) % APEX64_GUI_MSG_CAP;
            if (dst_i != src_i) q->Items[dst_i] = q->Items[src_i];
            write_k++;
        }
    }
    q->Count = write_k;
    q->Tail  = (q->Head + write_k) % APEX64_GUI_MSG_CAP;
}

static void gui64_mark_all_visible_dirty(uint32_t pidx) {
    if (pidx >= MAX_USER_PROCS64) return;
    for (uint32_t i = 0; i < APEX64_MAX_GUI_WNDS; ++i) {
        if (g_GuiWnds64[i].InUse && g_GuiWnds64[i].OwnerProcIdx == pidx && g_GuiWnds64[i].Visible) {
            g_GuiWnds64[i].NeedsPaint = TRUE;
        }
    }
}

static HWND gui64_find_topmost_visible(uint32_t pidx) {
    HWND  best_hw = 0;
    ULONG best_z  = 0;
    for (uint32_t i = 0; i < APEX64_MAX_GUI_WNDS; ++i) {
        GUI64_WND *gw = &g_GuiWnds64[i];
        if (gw->InUse && gw->OwnerProcIdx == pidx && gw->Visible) {
            ULONG z = Win32kGetWindowZOrder(gw->Handle);
            if (z >= best_z) {
                best_z  = z;
                best_hw = gw->Handle;
            }
        }
    }
    return best_hw;
}

static BOOLEAN gui64_apply_focus_change_locked(uint32_t pidx, HWND new_hw, BOOLEAN do_raise, int32_t ptx, int32_t pty) {
    HWND old_hw = g_GuiFocusHwnd64[pidx];
    BOOLEAN changed_visual = FALSE;
    if (new_hw != 0) {
        if (do_raise && Win32kGetTopmostWindow() != new_hw) {
            Win32kBringToFront(new_hw);
            changed_visual = TRUE;
        } else if (Win32kGetActiveWindow() != new_hw) {
            Win32kSetActiveWindow(new_hw);
            changed_visual = TRUE;
        }
    } else if (Win32kGetActiveWindow() != 0) {
        Win32kSetActiveWindow(0);
        changed_visual = TRUE;
    }
    if (old_hw != new_hw) {
        g_GuiFocusHwnd64[pidx] = new_hw;
        if (old_hw != 0 && gui64_find_wnd(pidx, old_hw)) {
            gui64_push_msg_pt(pidx, old_hw, WM_KILLFOCUS, (uint64_t)new_hw, 0ULL, ptx, pty);
        }
        if (new_hw != 0 && gui64_find_wnd(pidx, new_hw)) {
            gui64_push_msg_pt(pidx, new_hw, WM_SETFOCUS, (uint64_t)old_hw, 0ULL, ptx, pty);
        }
        changed_visual = TRUE;
    }
    return changed_visual;
}

static uint64_t gui64_pack_mk_flags(UCHAR buttons) {
    uint64_t wp = 0ULL;
    if ((buttons & 0x01U) != 0U) wp |= (uint64_t)MK_LBUTTON;
    if ((buttons & 0x02U) != 0U) wp |= (uint64_t)MK_RBUTTON;
    if ((buttons & 0x04U) != 0U) wp |= (uint64_t)MK_MBUTTON;
    return wp;
}

static BOOLEAN gui64_drain_ps2_input_locked(uint32_t pidx) {
    BOOLEAN need_recomp = FALSE;
    if (pidx >= MAX_USER_PROCS64) return FALSE;

    /* Drain PS/2 mouse & keyboard events in strict IRQ sequence order so both
     * click-then-type (focus change before key) and type-then-click stay ordered. */
    for (;;) {
        ULONG kind = Ps2PeekNextInputKind();
        if (kind == 1U) {
            if (g_GuiMsgQ64[pidx].Count + 4U >= APEX64_GUI_MSG_CAP) break;
            LONG  mx = 0, my = 0;
            UCHAR buttons = 0, changed = 0;
            if (!Ps2PopMouseEvent(&mx, &my, &buttons, &changed)) break;
            int  region = HIT_NONE;
            LONG rx = 0, ry = 0;
            HWND hit_hw = Win32kHitTest(mx, my, &region, &rx, &ry);
            (void)rx; (void)ry;
            GUI64_WND *gw = (hit_hw != 0) ? gui64_find_wnd(pidx, hit_hw) : NULL;
            if (!gw || !gw->Visible) {
                continue; /* HIT_NONE or unowned/hidden window: do not misroute */
            }

            LONG cx0 = 0, cy0 = 0, cw = 0, ch = 0;
            if (!Win32kGetWindowClientRect(hit_hw, &cx0, &cy0, &cw, &ch)) {
                continue;
            }
            int16_t rel_x = (int16_t)(mx - cx0);
            int16_t rel_y = (int16_t)(my - cy0);
            uint64_t lp_xy = ((uint64_t)(uint16_t)rel_y << 16) | (uint64_t)(uint16_t)rel_x;
            uint64_t wp_mk = gui64_pack_mk_flags(buttons);

            BOOLEAN l_down = ((changed & 0x01U) != 0U) && ((buttons & 0x01U) != 0U);
            BOOLEAN l_up   = ((changed & 0x01U) != 0U) && ((buttons & 0x01U) == 0U);
            BOOLEAN r_down = ((changed & 0x02U) != 0U) && ((buttons & 0x02U) != 0U);
            BOOLEAN r_up   = ((changed & 0x02U) != 0U) && ((buttons & 0x02U) == 0U);

            if (l_down) {
                if (gui64_apply_focus_change_locked(pidx, hit_hw, TRUE, (int32_t)mx, (int32_t)my)) {
                    need_recomp = TRUE;
                }
                if (region == HIT_CLOSE_BTN) {
                    gui64_push_msg_pt(pidx, hit_hw, WM_CLOSE, 0ULL, 0ULL, (int32_t)mx, (int32_t)my);
                } else if (region == HIT_CLIENT) {
                    gui64_push_msg_pt(pidx, hit_hw, WM_LBUTTONDOWN, wp_mk, lp_xy, (int32_t)mx, (int32_t)my);
                }
            }
            if (l_up && region == HIT_CLIENT) {
                gui64_push_msg_pt(pidx, hit_hw, WM_LBUTTONUP, wp_mk, lp_xy, (int32_t)mx, (int32_t)my);
            }
            if (r_down) {
                if (gui64_apply_focus_change_locked(pidx, hit_hw, TRUE, (int32_t)mx, (int32_t)my)) {
                    need_recomp = TRUE;
                }
                if (region == HIT_CLIENT) {
                    gui64_push_msg_pt(pidx, hit_hw, WM_RBUTTONDOWN, wp_mk, lp_xy, (int32_t)mx, (int32_t)my);
                }
            }
            if (r_up && region == HIT_CLIENT) {
                gui64_push_msg_pt(pidx, hit_hw, WM_RBUTTONUP, wp_mk, lp_xy, (int32_t)mx, (int32_t)my);
            }
            if (changed == 0U && region == HIT_CLIENT) {
                gui64_push_msg_pt(pidx, hit_hw, WM_MOUSEMOVE, wp_mk, lp_xy, (int32_t)mx, (int32_t)my);
            }
        } else if (kind == 2U) {
            if (g_GuiMsgQ64[pidx].Count >= APEX64_GUI_MSG_CAP) break;
            ULONG vk = 0, sc = 0;
            char ch = 0;
            UCHAR mods = 0;
            if (!Ps2PopKeyEventEx(&vk, &sc, &ch, &mods)) break;
            (void)ch;
            HWND target = g_GuiFocusHwnd64[pidx];
            if (target != 0 && !gui64_find_wnd(pidx, target)) {
                target = 0;
                g_GuiFocusHwnd64[pidx] = 0;
            }
            if (target != 0) {
                if (vk == 0x73U && (mods & PS2_MOD_ALT) != 0U) {
                    gui64_push_msg(pidx, target, WM_CLOSE, 0ULL, 0ULL);
                } else {
                    uint64_t lp = ((uint64_t)(sc & 0xFFU) << 16) | 1ULL;
                    gui64_push_msg(pidx, target, WM_KEYDOWN, (uint64_t)vk, lp);
                    if (g_GuiMsgQ64[pidx].Count < APEX64_GUI_MSG_CAP) {
                        gui64_push_msg(pidx, target, 0x0101U /* WM_KEYUP */, (uint64_t)vk, lp | 0xC0000000ULL);
                    }
                }
            }
        } else {
            break;
        }
    }
    if (Ps2ConsumeSecureAttention()) {
        HWND target = g_GuiFocusHwnd64[pidx];
        if (target != 0 && !gui64_find_wnd(pidx, target)) {
            target = 0;
            g_GuiFocusHwnd64[pidx] = 0;
        }
        if (target != 0 && g_GuiMsgQ64[pidx].Count < APEX64_GUI_MSG_CAP) {
            gui64_push_msg(pidx, target, WM_CLOSE, 0ULL, 0ULL);
        }
    }
    return need_recomp;
}

static void gui64_drain_ps2_input(uint32_t pidx) {
    uint64_t saved_flags = 0;
    __asm__ __volatile__ ("pushfq; popq %0; cli" : "=r"(saved_flags) :: "memory");
    BOOLEAN need_recomp = gui64_drain_ps2_input_locked(pidx);
    if (saved_flags & 0x200ULL) {
        __asm__ __volatile__ ("sti" ::: "memory");
    }
    if (need_recomp && VideoGetModeInfo()->HardwareBacked) {
        Win32kCompositeDesktop();
        gui64_mark_all_visible_dirty(pidx);
    }
}

static void gui64_count_active_all(uint32_t *out_w, uint32_t *out_b, uint32_t *out_d,
                                   uint32_t *out_bm, uint32_t *out_rg) {
    uint32_t w = 0, b = 0, d = 0, bm = 0, rg = 0;
    for (uint32_t i = 0; i < APEX64_MAX_GUI_WNDS; ++i) {
        if (g_GuiWnds64[i].InUse) w++;
    }
    for (uint32_t i = 0; i < APEX64_MAX_GUI_BRUSHES; ++i) {
        if (g_GuiBrushes64[i].InUse) b++;
    }
    for (uint32_t i = 0; i < APEX64_MAX_GUI_DCS; ++i) {
        if (g_GuiDcs64[i].InUse) d++;
    }
    for (uint32_t i = 0; i < APEX64_MAX_GUI_BITMAPS; ++i) {
        if (g_GuiBitmaps64[i].InUse) bm++;
    }
    for (uint32_t i = 0; i < APEX64_MAX_GUI_RGNS; ++i) {
        if (g_GuiRgns64[i].InUse) rg++;
    }
    if (out_w)  *out_w  = w;
    if (out_b)  *out_b  = b;
    if (out_d)  *out_d  = d;
    if (out_bm) *out_bm = bm;
    if (out_rg) *out_rg = rg;
}

static void gui64_cleanup_proc(uint32_t pidx) {
    if (pidx >= MAX_USER_PROCS64) return;
    BOOLEAN destroyed_any = FALSE;
    for (uint32_t i = 0; i < APEX64_MAX_GUI_DCS; ++i) {
        if (g_GuiDcs64[i].InUse && g_GuiDcs64[i].OwnerProcIdx == pidx) {
            g_GuiDcs64[i].InUse = FALSE;
            g_GuiDcs64[i].SelectedBitmap = 0ULL;
        }
    }
    for (uint32_t i = 0; i < APEX64_MAX_GUI_BRUSHES; ++i) {
        if (g_GuiBrushes64[i].InUse && g_GuiBrushes64[i].OwnerProcIdx == pidx) {
            g_GuiBrushes64[i].InUse = FALSE;
        }
    }
    for (uint32_t i = 0; i < APEX64_MAX_GUI_RGNS; ++i) {
        if (g_GuiRgns64[i].InUse && g_GuiRgns64[i].OwnerProcIdx == pidx) {
            g_GuiRgns64[i].InUse = FALSE;
        }
    }
    /* Metadata-only bitmap cleanup: CR3 has already switched away before teardown,
     * and Mm64DestroyAddressSpace reclaims all remaining user pages without double-free. */
    for (uint32_t i = 0; i < APEX64_MAX_GUI_BITMAPS; ++i) {
        if (g_GuiBitmaps64[i].InUse && g_GuiBitmaps64[i].OwnerProcIdx == pidx) {
            g_GuiBitmaps64[i].InUse        = FALSE;
            g_GuiBitmaps64[i].SelectedByDc = -1;
            g_GuiBitmaps64[i].UserVa       = 0ULL;
            g_GuiBitmaps64[i].MappedBytes  = 0U;
        }
    }
    for (uint32_t i = 0; i < APEX64_MAX_GUI_WNDS; ++i) {
        if (g_GuiWnds64[i].InUse && g_GuiWnds64[i].OwnerProcIdx == pidx) {
            Win32kDestroyWindow(g_GuiWnds64[i].Handle);
            g_GuiWnds64[i].InUse = FALSE;
            destroyed_any = TRUE;
        }
    }
    g_GuiMsgQ64[pidx].Head  = 0U;
    g_GuiMsgQ64[pidx].Tail  = 0U;
    g_GuiMsgQ64[pidx].Count = 0U;
    g_GuiFocusHwnd64[pidx]  = 0;
    if (destroyed_any && VideoGetModeInfo()->HardwareBacked) {
        Win32kCompositeDesktop();
    }
}

void Win32k64ResetAllState(void) {
    for (uint32_t p = 0; p < MAX_USER_PROCS64; ++p) {
        gui64_cleanup_proc(p);
    }
    g_LastGuiLeakWins64    = 0U;
    g_LastGuiLeakBrushes64 = 0U;
    g_LastGuiLeakDcs64     = 0U;
    g_LastGuiLeakBitmaps64 = 0U;
    g_LastGuiLeakRgns64    = 0U;
}

static void gui64_snapshot_and_cleanup_all(void) {
    gui64_count_active_all(&g_LastGuiLeakWins64, &g_LastGuiLeakBrushes64, &g_LastGuiLeakDcs64,
                           &g_LastGuiLeakBitmaps64, &g_LastGuiLeakRgns64);
    for (uint32_t p = 0; p < MAX_USER_PROCS64; ++p) {
        gui64_cleanup_proc(p);
    }
}

void Win32k64QueryLastProcessLeaks(uint32_t *out_wins, uint32_t *out_brushes, uint32_t *out_dcs) {
    if (out_wins)    *out_wins    = g_LastGuiLeakWins64;
    if (out_brushes) *out_brushes = g_LastGuiLeakBrushes64;
    if (out_dcs)     *out_dcs     = g_LastGuiLeakDcs64;
}

void Win32k64QueryLastProcessGdiLeaks(uint32_t *out_wins, uint32_t *out_brushes, uint32_t *out_dcs,
                                      uint32_t *out_bitmaps, uint32_t *out_rgns) {
    if (out_wins)    *out_wins    = g_LastGuiLeakWins64;
    if (out_brushes) *out_brushes = g_LastGuiLeakBrushes64;
    if (out_dcs)     *out_dcs     = g_LastGuiLeakDcs64;
    if (out_bitmaps) *out_bitmaps = g_LastGuiLeakBitmaps64;
    if (out_rgns)    *out_rgns    = g_LastGuiLeakRgns64;
}

void Ps64QueryResourceCounts(uint32_t *out_files, uint32_t *out_pipes, uint32_t *out_procs) {
    uint32_t files = 0U;
    uint32_t pipes = 0U;
    uint32_t procs = 0U;
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
    for (uint32_t p = 0U; p < MAX_USER_PROCS64; ++p) {
        if (g_UserProcs64[p].InUse) {
            if (p > 0U) procs++;
            for (ULONG f = 0U; f < APEX64_MAX_FILE_HANDLES; ++f) {
                if (g_UserProcs64[p].FileHandles[f].InUse) files++;
            }
        }
    }
    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);

    KLOCK_STATE64 pls;
    Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
    for (uint32_t i = 0U; i < APEX64_MAX_PIPES; ++i) {
        if (g_Pipes64[i].InUse) pipes++;
    }
    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);

    if (out_files) *out_files = files;
    if (out_pipes) *out_pipes = pipes;
    if (out_procs) *out_procs = procs;
}

uint32_t Ps64QueryActiveSyncCount(void) {
    uint32_t cnt = 0U;
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
    for (uint32_t i = 0U; i < APEX64_MAX_SYNC_OBJS; ++i) {
        if (g_SyncObjs64[i].InUse) cnt++;
    }
    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
    return cnt;
}

uint32_t Ps64QueryActiveFindCount(void) {
    uint32_t cnt = 0U;
    KLOCK_STATE64 ls;
    Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
    for (uint32_t p = 0U; p < MAX_USER_PROCS64; ++p) {
        if (g_UserProcs64[p].InUse) {
            for (ULONG i = 0U; i < APEX64_MAX_FIND_HANDLES; ++i) {
                if (g_UserProcs64[p].FindHandles[i].InUse) cnt++;
            }
        }
    }
    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
    return cnt;
}

static __attribute__((noinline)) NTSTATUS ps64_handle_seek_file(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    if (a0 < APEX64_FILE_HANDLE_BASE || a0 >= APEX64_FILE_HANDLE_BASE + APEX64_MAX_FILE_HANDLES) {
        return STATUS_INVALID_HANDLE;
    }
    uint32_t cp = ps64_current_proc_idx();
    APEX64_FILE_SLOT *fs = &g_UserProcs64[cp].FileHandles[(ULONG)(a0 - APEX64_FILE_HANDLE_BASE)];
    if (!fs->InUse) return STATUS_INVALID_HANDLE;

    if (a2 == APEX64_FILE_OP_GET_SIZE) {
        if (a3 == 0ULL) return STATUS_INVALID_PARAMETER;
        volatile NTSTATUS cp_st = STATUS_SUCCESS;
        APEX_TRY {
            ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint64_t), 8U);
            *(uint64_t *)(uintptr_t)a3 = (uint64_t)fs->Size;
        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
            cp_st = ApexGetExceptionCode();
        } APEX_END;
        return cp_st;
    }
    if (a2 == APEX64_FILE_OP_FLUSH) {
        if (!fs->Writable) return STATUS_ACCESS_DENIED;
        return AtaMasterFlush();
    }
    if (a2 == APEX64_FILE_OP_SET_EOF) {
        if (!fs->Writable) return STATUS_ACCESS_DENIED;
        if (fs->Offset > FAT32_MAX_WRITE_BYTES) return (NTSTATUS)0xC000007FL;
        SIZE_T new_sz = fs->Offset;
        uint8_t *tmp = NULL;
        if (new_sz > 0U) {
            tmp = (uint8_t *)ExAllocatePoolWithTag(new_sz, FAT_POOL_TAG);
            if (!tmp) return STATUS_NO_MEMORY;
            for (SIZE_T i = 0U; i < new_sz; ++i) tmp[i] = 0U;
            SIZE_T copy_n = (fs->Size < new_sz) ? fs->Size : new_sz;
            if (fs->Buffer && copy_n > 0U) {
                for (SIZE_T i = 0U; i < copy_n; ++i) tmp[i] = fs->Buffer[i];
            }
        }
        NTSTATUS wst = Fat32WriteWholeFile(fs->NormPath, tmp, new_sz, 2U);
        if (!NT_SUCCESS(wst)) {
            if (tmp) ExFreePoolWithTag(tmp, FAT_POOL_TAG);
            return wst;
        }
        if (fs->Buffer) ExFreePoolWithTag(fs->Buffer, FAT_POOL_TAG);
        fs->Buffer = tmp;
        fs->Size   = new_sz;
        return STATUS_SUCCESS;
    }

    int64_t dist = (int64_t)a1;
    int64_t base = 0;
    if (a2 == 0ULL) {
        base = 0;
    } else if (a2 == 1ULL) {
        base = (int64_t)fs->Offset;
    } else if (a2 == 2ULL) {
        base = (int64_t)fs->Size;
    } else {
        return STATUS_INVALID_PARAMETER;
    }
    if (dist < -base) return STATUS_NEGATIVE_SEEK;
    int64_t target = base + dist;
    if (target < 0) return STATUS_NEGATIVE_SEEK;
    if ((uint64_t)target > (uint64_t)FAT32_MAX_WRITE_BYTES) return STATUS_INVALID_PARAMETER;
    fs->Offset = (SIZE_T)target;
    if (a3 != 0ULL) {
        volatile NTSTATUS cp_st = STATUS_SUCCESS;
        APEX_TRY {
            ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint64_t), 8U);
            *(uint64_t *)(uintptr_t)a3 = (uint64_t)target;
        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
            cp_st = ApexGetExceptionCode();
        } APEX_END;
        return cp_st;
    }
    return STATUS_SUCCESS;
}

static __attribute__((noinline)) NTSTATUS ps64_copy_dos_path_out(PCSTR canon, uint64_t u_buf,
                                                                 uint64_t u_cap, uint64_t u_out_len) {
    char full[132];
    full[0] = 'C';
    full[1] = ':';
    SIZE_T flen = 2U;
    for (SIZE_T i = 0U; canon[i] && flen + 1U < sizeof(full); ++i) {
        full[flen++] = canon[i];
    }
    full[flen] = '\0';

    volatile NTSTATUS cp_st = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForWrite((void *)(uintptr_t)u_out_len, sizeof(uint32_t), 4U);
        if (u_buf == 0ULL || u_cap < (uint64_t)(flen + 1U)) {
            *(uint32_t *)(uintptr_t)u_out_len = (uint32_t)(flen + 1U);
        } else {
            ProbeForWrite((void *)(uintptr_t)u_buf, flen + 1U, 1U);
            char *dst = (char *)(uintptr_t)u_buf;
            for (SIZE_T i = 0U; i <= flen; ++i) dst[i] = full[i];
            *(uint32_t *)(uintptr_t)u_out_len = (uint32_t)flen;
        }
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        cp_st = ApexGetExceptionCode();
    } APEX_END;
    return cp_st;
}

static __attribute__((noinline)) NTSTATUS ps64_handle_fs_op(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3) {
    uint32_t cp = ps64_current_proc_idx();
    PS64_USER_PROCESS *pr = &g_UserProcs64[cp];

    if (op == APEX64_FS_OP_GET_CWD) {
        if (a3 == 0ULL) return STATUS_INVALID_PARAMETER;
        return ps64_copy_dos_path_out(pr->Cwd, a1, a2, a3);
    }

    char raw1[128];
    char canon1[128];
    if (a1 == 0ULL) return STATUS_INVALID_PARAMETER;
    if (!copy_user_cstr64(a1, raw1, sizeof(raw1))) return STATUS_ACCESS_VIOLATION;
    if (raw1[0] == '\0') return STATUS_INVALID_PARAMETER;

    if (op == APEX64_FS_OP_FULL_PATH) {
        if (a3 == 0ULL) return STATUS_INVALID_PARAMETER;
        if (!normalize_fat32_path64_cwd(raw1, pr->Cwd, canon1, sizeof(canon1))) {
            return (NTSTATUS)0xC000003AL;
        }
        uint32_t cap = 0U;
        volatile NTSTATUS cp_st = STATUS_SUCCESS;
        APEX_TRY {
            ProbeForRead((const void *)(uintptr_t)a3, sizeof(uint32_t), 4U);
            cap = *(const uint32_t *)(uintptr_t)a3;
        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
            cp_st = ApexGetExceptionCode();
        } APEX_END;
        if (!NT_SUCCESS(cp_st)) return cp_st;
        return ps64_copy_dos_path_out(canon1, a2, (uint64_t)cap, a3);
    }

    if (is_cdrom_path64(raw1, canon1, sizeof(canon1))) {
        if (op == APEX64_FS_OP_GET_ATTR) {
            if (a2 == 0ULL) return STATUS_INVALID_PARAMETER;
            ULONG attr = 0U;
            NTSTATUS st = Iso9660GetAttributes(canon1, &attr, NULL);
            if (!NT_SUCCESS(st)) return st;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a2, sizeof(uint32_t), 4U);
                *(uint32_t *)(uintptr_t)a2 = (uint32_t)attr;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            return cp_st;
        }
        return STATUS_ACCESS_DENIED;
    }

    if (!normalize_fat32_path64_cwd(raw1, pr->Cwd, canon1, sizeof(canon1))) {
        return (NTSTATUS)0xC000003AL;
    }

    if (op == APEX64_FS_OP_GET_ATTR) {
        if (a2 == 0ULL) return STATUS_INVALID_PARAMETER;
        ULONG attr = 0U;
        NTSTATUS st = Fat32GetAttributes(canon1, &attr, NULL);
        if (!NT_SUCCESS(st)) return st;
        volatile NTSTATUS cp_st = STATUS_SUCCESS;
        APEX_TRY {
            ProbeForWrite((void *)(uintptr_t)a2, sizeof(uint32_t), 4U);
            *(uint32_t *)(uintptr_t)a2 = (uint32_t)attr;
        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
            cp_st = ApexGetExceptionCode();
        } APEX_END;
        return cp_st;
    }
    if (op == APEX64_FS_OP_SET_CWD) {
        ULONG attr = 0U;
        NTSTATUS st = Fat32GetAttributes(canon1, &attr, NULL);
        if (!NT_SUCCESS(st)) return (NTSTATUS)0xC000003AL;
        if ((attr & FAT32_ATTR_DIRECTORY) == 0U) return STATUS_NOT_A_DIRECTORY;
        ps64_copy_cwd(pr->Cwd, canon1);
        return STATUS_SUCCESS;
    }
    if (op == APEX64_FS_OP_CREATE_DIR) {
        return Fat32CreateDirectory(canon1);
    }
    if (op == APEX64_FS_OP_REMOVE_DIR) {
        if (canon1[0] == '\\' && canon1[1] == '\0') return STATUS_ACCESS_DENIED;
        if (ps64_path_is_busy(canon1, TRUE)) return STATUS_SHARING_VIOLATION;
        return Fat32RemoveDirectory(canon1);
    }
    if (op == APEX64_FS_OP_DELETE) {
        if (canon1[0] == '\\' && canon1[1] == '\0') return STATUS_ACCESS_DENIED;
        if (ps64_path_is_busy(canon1, FALSE)) return STATUS_SHARING_VIOLATION;
        return Fat32DeleteFile(canon1);
    }
    if (op == APEX64_FS_OP_MOVE) {
        char raw2[128];
        char canon2[128];
        if (a2 == 0ULL) return STATUS_INVALID_PARAMETER;
        if (!copy_user_cstr64(a2, raw2, sizeof(raw2))) return STATUS_ACCESS_VIOLATION;
        if (raw2[0] == '\0') return STATUS_INVALID_PARAMETER;
        if (!normalize_fat32_path64_cwd(raw2, pr->Cwd, canon2, sizeof(canon2))) {
            return (NTSTATUS)0xC000003AL;
        }
        if (ps64_path_is_busy(canon1, TRUE) || ps64_path_is_busy(canon2, FALSE)) {
            return STATUS_SHARING_VIOLATION;
        }
        return Fat32MovePath(canon1, canon2, (ULONG)a3);
    }
    return STATUS_INVALID_PARAMETER;
}

static __attribute__((noinline)) NTSTATUS ps64_write_find_info(uint64_t u_ptr, const FAT32_ENUM_ENTRY *e) {
    APEX64_FIND_INFO info;
    info.Attributes = (uint32_t)e->Attr;
    info.FileSize   = e->FileSize;
    for (SIZE_T i = 0U; i < sizeof(info.Name); ++i) info.Name[i] = '\0';
    for (SIZE_T i = 0U; i < 12U && e->Name[i]; ++i) info.Name[i] = e->Name[i];
    volatile NTSTATUS cp_st = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForWrite((void *)(uintptr_t)u_ptr, sizeof(APEX64_FIND_INFO), 4U);
        *(APEX64_FIND_INFO *)(uintptr_t)u_ptr = info;
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        cp_st = ApexGetExceptionCode();
    } APEX_END;
    return cp_st;
}

static __attribute__((noinline)) NTSTATUS ps64_handle_find_first(uint64_t a0, uint64_t a1, uint64_t a2) {
    if (a0 == 0ULL || a1 == 0ULL || a2 == 0ULL) return STATUS_INVALID_PARAMETER;
    char raw[128];
    char canon[128];
    if (!copy_user_cstr64(a0, raw, sizeof(raw))) return STATUS_ACCESS_VIOLATION;
    if (raw[0] == '\0') return STATUS_INVALID_PARAMETER;
    SIZE_T rlen = 0U;
    while (raw[rlen]) rlen++;
    if (raw[rlen - 1U] == '\\' || raw[rlen - 1U] == '/') return STATUS_OBJECT_NAME_NOT_FOUND;

    uint32_t cp = ps64_current_proc_idx();
    PS64_USER_PROCESS *pr = &g_UserProcs64[cp];
    BOOLEAN is_cdrom = is_cdrom_path64(raw, canon, sizeof(canon));
    if (!is_cdrom && !canonicalize_fat32_path64(raw, pr->Cwd, canon, sizeof(canon), TRUE)) {
        return (NTSTATUS)0xC000003AL;
    }
    if (canon[0] == '\\' && canon[1] == '\0') return STATUS_OBJECT_NAME_NOT_FOUND;

    SIZE_T last_sep = 0U;
    for (SIZE_T i = 0U; canon[i]; ++i) {
        if (canon[i] == '\\') last_sep = i;
    }
    char dir_path[128];
    char pat[32];
    if (last_sep == 0U) {
        dir_path[0] = '\\'; dir_path[1] = '\0';
    } else {
        for (SIZE_T i = 0U; i < last_sep; ++i) dir_path[i] = canon[i];
        dir_path[last_sep] = '\0';
    }
    SIZE_T pi = 0U;
    for (SIZE_T i = last_sep + 1U; canon[i] && pi + 1U < sizeof(pat); ++i) pat[pi++] = canon[i];
    pat[pi] = '\0';
    if (pat[0] == '\0') return STATUS_OBJECT_NAME_NOT_FOUND;

    ULONG slot = APEX64_MAX_FIND_HANDLES;
    for (ULONG i = 0U; i < APEX64_MAX_FIND_HANDLES; ++i) {
        if (!pr->FindHandles[i].InUse) { slot = i; break; }
    }
    if (slot == APEX64_MAX_FIND_HANDLES) return STATUS_NO_MEMORY;

    FAT32_ENUM_ENTRY *ents = (FAT32_ENUM_ENTRY *)ExAllocatePoolWithTag(
        APEX64_MAX_FIND_ENTRIES * sizeof(FAT32_ENUM_ENTRY), FAT_POOL_TAG);
    if (!ents) return STATUS_NO_MEMORY;

    ULONG cnt = 0U;
    NTSTATUS st = is_cdrom
        ? Iso9660EnumDirectory(dir_path, pat, ents, APEX64_MAX_FIND_ENTRIES, &cnt)
        : Fat32EnumDirectory(dir_path, pat, ents, APEX64_MAX_FIND_ENTRIES, &cnt);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(ents, FAT_POOL_TAG);
        return st;
    }
    if (cnt == 0U) {
        ExFreePoolWithTag(ents, FAT_POOL_TAG);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    st = ps64_write_find_info(a2, &ents[0]);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(ents, FAT_POOL_TAG);
        return st;
    }
    uint64_t handle = APEX64_FIND_HANDLE_BASE + (uint64_t)slot;
    volatile NTSTATUS cp_st = STATUS_SUCCESS;
    APEX_TRY {
        ProbeForWrite((void *)(uintptr_t)a1, sizeof(uint64_t), 8U);
        *(uint64_t *)(uintptr_t)a1 = handle;
    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        cp_st = ApexGetExceptionCode();
    } APEX_END;
    if (!NT_SUCCESS(cp_st)) {
        ExFreePoolWithTag(ents, FAT_POOL_TAG);
        return cp_st;
    }
    pr->FindHandles[slot].InUse   = TRUE;
    pr->FindHandles[slot].Count   = cnt;
    pr->FindHandles[slot].Index   = 1U;
    pr->FindHandles[slot].Entries = ents;
    return STATUS_SUCCESS;
}

static __attribute__((noinline)) NTSTATUS ps64_handle_find_next(uint64_t a0, uint64_t a1) {
    if (a1 == 0ULL) return STATUS_INVALID_PARAMETER;
    if (a0 < APEX64_FIND_HANDLE_BASE || a0 >= APEX64_FIND_HANDLE_BASE + APEX64_MAX_FIND_HANDLES) {
        return STATUS_INVALID_HANDLE;
    }
    uint32_t cp = ps64_current_proc_idx();
    APEX64_FIND_SLOT *fs = &g_UserProcs64[cp].FindHandles[(ULONG)(a0 - APEX64_FIND_HANDLE_BASE)];
    if (!fs->InUse || !fs->Entries) return STATUS_INVALID_HANDLE;
    if (fs->Index >= fs->Count) return STATUS_NO_MORE_FILES;
    NTSTATUS st = ps64_write_find_info(a1, &fs->Entries[fs->Index]);
    if (!NT_SUCCESS(st)) return st;
    fs->Index++;
    return STATUS_SUCCESS;
}

static __attribute__((noinline)) NTSTATUS ps64_handle_find_close(uint64_t a0) {
    if (a0 < APEX64_FIND_HANDLE_BASE || a0 >= APEX64_FIND_HANDLE_BASE + APEX64_MAX_FIND_HANDLES) {
        return STATUS_INVALID_HANDLE;
    }
    uint32_t cp = ps64_current_proc_idx();
    APEX64_FIND_SLOT *fs = &g_UserProcs64[cp].FindHandles[(ULONG)(a0 - APEX64_FIND_HANDLE_BASE)];
    if (!fs->InUse) return STATUS_INVALID_HANDLE;
    if (fs->Entries) ExFreePoolWithTag(fs->Entries, FAT_POOL_TAG);
    fs->InUse   = FALSE;
    fs->Count   = 0U;
    fs->Index   = 0U;
    fs->Entries = NULL;
    return STATUS_SUCCESS;
}

static int64_t ki_dispatch_syscall64_impl(uint64_t ordinal, uint64_t a0, uint64_t a1,
                                          uint64_t a2, uint64_t a3, PKTRAP_FRAME64 frame);

int64_t KiDispatchSyscall64Ex(uint64_t ordinal, uint64_t a0, uint64_t a1,
                              uint64_t a2, uint64_t a3, PKTRAP_FRAME64 frame) {
    return ki_dispatch_syscall64_impl(ordinal, a0, a1, a2, a3, frame);
}

NTSTATUS KiDispatchSyscall64(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    return (NTSTATUS)ki_dispatch_syscall64_impl(ordinal, a0, a1, a2, a3, NULL);
}

static int64_t ki_dispatch_syscall64_impl(uint64_t ordinal, uint64_t a0, uint64_t a1,
                                          uint64_t a2, uint64_t a3, PKTRAP_FRAME64 frame) {
    g_BspPcr64.SystemCalls++;

    /* Shadow SSDT Table 1 (0x1000+): Kernel Graphics & Windowing Engine */
    if ((ordinal & 0x3000ULL) == 0x1000ULL) {
        switch (ordinal) {
            case 0x1000ULL: { /* NtUserCreateWindowEx64 */
                char title_k[64];
                if (!copy_user_cstr64(a0, title_k, sizeof(title_k))) return STATUS_ACCESS_VIOLATION;
                return (NTSTATUS)Win32kCreateWindow(title_k,
                                                    (LONG)(a1 & 0xFFFFU), (LONG)(a1 >> 16),
                                                    (LONG)(a2 & 0xFFFFU), (LONG)(a2 >> 16),
                                                    (ULONG)a3);
            }
            case 0x1001ULL: /* NtUserDestroyWindow64 */
                Win32kDestroyWindow((HWND)a0);
                return STATUS_SUCCESS;
            case 0x1002ULL: { /* NtUserSetWindowLines64 */
                char l1[64], l2[64], l3[64];
                PCSTR p1 = NULL, p2 = NULL, p3 = NULL;
                if (a1) { if (!copy_user_cstr64(a1, l1, sizeof(l1))) return STATUS_ACCESS_VIOLATION; p1 = l1; }
                if (a2) { if (!copy_user_cstr64(a2, l2, sizeof(l2))) return STATUS_ACCESS_VIOLATION; p2 = l2; }
                if (a3) { if (!copy_user_cstr64(a3, l3, sizeof(l3))) return STATUS_ACCESS_VIOLATION; p3 = l3; }
                Win32kSetWindowTextLines((HWND)a0, p1, p2, p3);
                return STATUS_SUCCESS;
            }
            case 0x1003ULL: /* NtUserCompositeDesktop64 */
                Win32kCompositeDesktop();
                return STATUS_SUCCESS;
            case 0x1004ULL: /* NtGdiPatBlt64 */
                EngFillRect((LONG)(a0 & 0xFFFFU), (LONG)(a0 >> 16),
                            (LONG)(a1 & 0xFFFFU), (LONG)(a1 >> 16), (uint32_t)a2);
                return STATUS_SUCCESS;
            case 0x1005ULL: { /* NtGdiTextOut64 */
                char text_k[128];
                if (!copy_user_cstr64(a1, text_k, sizeof(text_k))) return STATUS_ACCESS_VIOLATION;
                EngDrawText((LONG)(a0 & 0xFFFFU), (LONG)(a0 >> 16),
                            text_k, (uint32_t)a2, (uint32_t)a3);
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_CREATE_WND_EX: {
                uint32_t pidx = gui64_cur_proc_idx();
                APEX64_CREATE_WND_REQ req;
                req.TitleAsciiPtr = 0ULL;
                req.X = 0; req.Y = 0; req.W = 0; req.H = 0;
                req.Style = 0U; req.ExStyle = 0U;
                if (!gui64_copy_from_user(a0, &req, sizeof(req))) return STATUS_ACCESS_VIOLATION;
                if (req.W <= 0 || req.H <= 0 || req.W > 1600 || req.H > 1200) return STATUS_INVALID_PARAMETER;
                char title_k[48];
                title_k[0] = '\0';
                if (req.TitleAsciiPtr != 0ULL) {
                    if (!copy_user_cstr64(req.TitleAsciiPtr, title_k, sizeof(title_k))) {
                        return STATUS_ACCESS_VIOLATION;
                    }
                }
                uint32_t slot = APEX64_MAX_GUI_WNDS;
                for (uint32_t i = 0; i < APEX64_MAX_GUI_WNDS; ++i) {
                    if (!g_GuiWnds64[i].InUse) { slot = i; break; }
                }
                if (slot == APEX64_MAX_GUI_WNDS) return STATUS_NO_MEMORY;
                HWND hw = Win32kCreateWindow(title_k, (LONG)req.X, (LONG)req.Y,
                                             (LONG)req.W, (LONG)req.H, (ULONG)req.Style);
                if (hw == 0) return STATUS_NO_MEMORY;
                HWND prev_focus = g_GuiFocusHwnd64[pidx];
                g_GuiWnds64[slot].InUse        = TRUE;
                g_GuiWnds64[slot].Visible      = ((req.Style & WS_VISIBLE) != 0U) ? TRUE : FALSE;
                g_GuiWnds64[slot].NeedsPaint   = TRUE;
                g_GuiWnds64[slot].EraseBg      = TRUE;
                g_GuiWnds64[slot].OwnerProcIdx = pidx;
                g_GuiWnds64[slot].Handle       = hw;
                g_GuiWnds64[slot].Style        = req.Style;
                g_GuiWnds64[slot].ExStyle      = req.ExStyle;
                uint64_t hw64 = (uint64_t)hw;
                if (a1 != 0ULL && !gui64_copy_to_user(a1, &hw64, sizeof(hw64))) {
                    Win32kDestroyWindow(hw);
                    g_GuiWnds64[slot].InUse = FALSE;
                    if (prev_focus != 0) Win32kSetActiveWindow(prev_focus);
                    return STATUS_ACCESS_VIOLATION;
                }
                if (g_GuiWnds64[slot].Visible) {
                    g_GuiFocusHwnd64[pidx] = hw;
                    if (prev_focus != 0 && prev_focus != hw && gui64_find_wnd(pidx, prev_focus)) {
                        gui64_push_msg(pidx, prev_focus, WM_KILLFOCUS, (uint64_t)hw, 0ULL);
                    }
                    gui64_push_msg(pidx, hw, WM_SETFOCUS, (uint64_t)prev_focus, 0ULL);
                    if (VideoGetModeInfo()->HardwareBacked) {
                        Win32kCompositeDesktop();
                        gui64_mark_all_visible_dirty(pidx);
                    }
                } else if (prev_focus != 0) {
                    Win32kSetActiveWindow(prev_focus);
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_DESTROY_WND: {
                uint32_t pidx = gui64_cur_proc_idx();
                HWND hw = (HWND)a0;
                GUI64_WND *gw = gui64_find_wnd(pidx, hw);
                if (!gw) return STATUS_INVALID_HANDLE;
                BOOLEAN was_focused = (g_GuiFocusHwnd64[pidx] == hw) ? TRUE : FALSE;
                gw->InUse = FALSE;
                gui64_purge_wnd_msgs(pidx, hw);
                Win32kDestroyWindow(hw);
                if (was_focused) {
                    HWND next_hw = gui64_find_topmost_visible(pidx);
                    g_GuiFocusHwnd64[pidx] = next_hw;
                    Win32kSetActiveWindow(next_hw);
                    if (next_hw != 0) {
                        gui64_push_msg(pidx, next_hw, WM_SETFOCUS, (uint64_t)hw, 0ULL);
                    }
                }
                if (VideoGetModeInfo()->HardwareBacked) {
                    Win32kCompositeDesktop();
                    gui64_mark_all_visible_dirty(pidx);
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_GET_CLIENT_RECT: {
                uint32_t pidx = gui64_cur_proc_idx();
                HWND hw = (HWND)a0;
                if (!gui64_find_wnd(pidx, hw)) return STATUS_INVALID_HANDLE;
                LONG cx = 0, cy = 0, cw = 0, ch = 0;
                if (!Win32kGetWindowClientRect(hw, &cx, &cy, &cw, &ch)) return STATUS_INVALID_HANDLE;
                int32_t rc[4];
                rc[0] = 0; rc[1] = 0; rc[2] = (int32_t)cw; rc[3] = (int32_t)ch;
                if (!gui64_copy_to_user(a1, rc, sizeof(rc))) return STATUS_ACCESS_VIOLATION;
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_POST_MSG: {
                uint32_t pidx = gui64_cur_proc_idx();
                HWND hw = (HWND)a0;
                if (hw != 0 && !gui64_find_wnd(pidx, hw)) return STATUS_INVALID_HANDLE;
                gui64_push_msg(pidx, hw, (uint32_t)a1, a2, a3);
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_PEEK_MSG: {
                uint32_t pidx = gui64_cur_proc_idx();
                HWND filter = (HWND)a1;
                BOOLEAN remove = ((a2 & 1ULL) != 0ULL) ? TRUE : FALSE;
                uint32_t fmin = (uint32_t)(a3 & 0xFFFFFFFFULL);
                uint32_t fmax = (uint32_t)(a3 >> 32);
                BOOLEAN has_range = (fmin != 0U || fmax != 0U) ? TRUE : FALSE;
                gui64_drain_ps2_input(pidx);
                GUI64_MSG_QUEUE *q = &g_GuiMsgQ64[pidx];
                uint32_t k = 0;
                while (k < q->Count) {
                    uint32_t idx = (q->Head + k) % APEX64_GUI_MSG_CAP;
                    HWND m_hw = (HWND)q->Items[idx].Hwnd;
                    uint32_t m_id = q->Items[idx].Message;
                    /* Drop any stale message targeting a destroyed window */
                    if (m_hw != 0 && !gui64_find_wnd(pidx, m_hw)) {
                        for (uint32_t s = k; s + 1U < q->Count; ++s) {
                            uint32_t dst_i = (q->Head + s) % APEX64_GUI_MSG_CAP;
                            uint32_t src_i = (q->Head + s + 1U) % APEX64_GUI_MSG_CAP;
                            q->Items[dst_i] = q->Items[src_i];
                        }
                        q->Tail = (q->Tail + APEX64_GUI_MSG_CAP - 1U) % APEX64_GUI_MSG_CAP;
                        q->Count--;
                        continue;
                    }
                    if ((filter == 0 || m_hw == filter) &&
                        (!has_range || (m_id >= fmin && m_id <= fmax))) {
                        APEX64_WIN_MSG out_m = q->Items[idx];
                        if (!gui64_copy_to_user(a0, &out_m, sizeof(out_m))) return STATUS_ACCESS_VIOLATION;
                        if (remove) {
                            for (uint32_t s = k; s + 1U < q->Count; ++s) {
                                uint32_t dst_i = (q->Head + s) % APEX64_GUI_MSG_CAP;
                                uint32_t src_i = (q->Head + s + 1U) % APEX64_GUI_MSG_CAP;
                                q->Items[dst_i] = q->Items[src_i];
                            }
                            q->Tail = (q->Tail + APEX64_GUI_MSG_CAP - 1U) % APEX64_GUI_MSG_CAP;
                            q->Count--;
                        }
                        return STATUS_SUCCESS;
                    }
                    k++;
                }
                /* Synthesize low-priority WM_PAINT in bottom-to-top z-order (only if in range) */
                if (has_range && (WM_PAINT < fmin || WM_PAINT > fmax)) {
                    return STATUS_PENDING;
                }
                GUI64_WND *best_gw = NULL;
                ULONG best_z = 0xFFFFFFFFU;
                for (uint32_t i = 0; i < APEX64_MAX_GUI_WNDS; ++i) {
                    GUI64_WND *gw = &g_GuiWnds64[i];
                    if (gw->InUse && gw->OwnerProcIdx == pidx && gw->Visible && gw->NeedsPaint) {
                        if (filter != 0 && gw->Handle != filter) continue;
                        ULONG z = Win32kGetWindowZOrder(gw->Handle);
                        if (!best_gw || z < best_z) {
                            best_gw = gw;
                            best_z  = z;
                        }
                    }
                }
                if (best_gw) {
                    APEX64_WIN_MSG pm;
                    PINPUT_STATE in = Ps2GetInputState();
                    pm.Hwnd    = (uint64_t)best_gw->Handle;
                    pm.Message = WM_PAINT;
                    pm.Time    = (uint32_t)g_BspPcr64.TickCount;
                    pm.WParam  = 0ULL;
                    pm.LParam  = 0ULL;
                    pm.PtX     = in ? (int32_t)in->MouseX : 0;
                    pm.PtY     = in ? (int32_t)in->MouseY : 0;
                    if (!gui64_copy_to_user(a0, &pm, sizeof(pm))) return STATUS_ACCESS_VIOLATION;
                    return STATUS_SUCCESS;
                }
                return STATUS_PENDING;
            }
            case SYSCALL64_USER_INVALIDATE_RECT: {
                uint32_t pidx = gui64_cur_proc_idx();
                GUI64_WND *gw = gui64_find_wnd(pidx, (HWND)a0);
                if (!gw) return STATUS_INVALID_HANDLE;
                gw->NeedsPaint = TRUE;
                if (a1 != 0ULL) gw->EraseBg = TRUE;
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_SHOW_WND: {
                uint32_t pidx = gui64_cur_proc_idx();
                GUI64_WND *gw = gui64_find_wnd(pidx, (HWND)a0);
                if (!gw) return STATUS_INVALID_HANDLE;
                BOOLEAN show = (a1 != 0ULL) ? TRUE : FALSE;
                BOOLEAN was_vis = gw->Visible;
                gw->Visible = show;
                if (show) {
                    gw->NeedsPaint = TRUE;
                    PINPUT_STATE in = Ps2GetInputState();
                    int32_t ptx = in ? (int32_t)in->MouseX : 0;
                    int32_t pty = in ? (int32_t)in->MouseY : 0;
                    BOOLEAN changed = gui64_apply_focus_change_locked(pidx, gw->Handle, TRUE, ptx, pty);
                    if ((!was_vis || changed) && VideoGetModeInfo()->HardwareBacked) {
                        Win32kCompositeDesktop();
                        gui64_mark_all_visible_dirty(pidx);
                    }
                } else if (was_vis && g_GuiFocusHwnd64[pidx] == gw->Handle) {
                    HWND next_hw = gui64_find_topmost_visible(pidx);
                    g_GuiFocusHwnd64[pidx] = next_hw;
                    Win32kSetActiveWindow(next_hw);
                    if (next_hw != 0) {
                        gui64_push_msg(pidx, next_hw, WM_SETFOCUS, (uint64_t)gw->Handle, 0ULL);
                    }
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_BEGIN_PAINT: {
                /* a0=hwnd, a1=flags (bit0=is_paint_dc, bit1=erase_with_brush), a2=hbrush, a3=out_buf(uint64 hdc + int32 rc[4]) */
                uint32_t pidx = gui64_cur_proc_idx();
                HWND hw = (HWND)a0;
                GUI64_WND *gw = gui64_find_wnd(pidx, hw);
                if (!gw) return STATUS_INVALID_HANDLE;
                LONG cx = 0, cy = 0, cw = 0, ch = 0;
                if (!Win32kGetWindowClientRect(hw, &cx, &cy, &cw, &ch)) return STATUS_INVALID_HANDLE;
                uint32_t slot = APEX64_MAX_GUI_DCS;
                for (uint32_t i = 0; i < APEX64_MAX_GUI_DCS; ++i) {
                    if (!g_GuiDcs64[i].InUse) { slot = i; break; }
                }
                if (slot == APEX64_MAX_GUI_DCS) return STATUS_NO_MEMORY;
                BOOLEAN is_paint = ((a1 & 1ULL) != 0ULL) ? TRUE : FALSE;
                g_GuiDcs64[slot].InUse          = TRUE;
                g_GuiDcs64[slot].IsPaintDc      = is_paint;
                g_GuiDcs64[slot].IsMemDc        = FALSE;
                g_GuiDcs64[slot].HasClip        = FALSE;
                g_GuiDcs64[slot].ClipEmpty      = FALSE;
                g_GuiDcs64[slot].OwnerProcIdx   = pidx;
                g_GuiDcs64[slot].Hwnd           = hw;
                g_GuiDcs64[slot].TextColorArgb  = 0xFF000000U;
                g_GuiDcs64[slot].BkColorArgb    = 0xFFFFFFFFU;
                g_GuiDcs64[slot].BkMode         = 2U; /* OPAQUE */
                g_GuiDcs64[slot].SelectedBrush  = APEX64_GDI_STOCK_BASE; /* WHITE_BRUSH */
                g_GuiDcs64[slot].SelectedBitmap = 0ULL;
                g_GuiDcs64[slot].ClipLeft       = 0;
                g_GuiDcs64[slot].ClipTop        = 0;
                g_GuiDcs64[slot].ClipRight      = 0;
                g_GuiDcs64[slot].ClipBottom     = 0;

                uint64_t out_pkg[3];
                out_pkg[0] = APEX64_GDI_DC_BASE + (uint64_t)slot;
                out_pkg[1] = 0ULL; /* left=0, top=0 */
                out_pkg[2] = ((uint64_t)(uint32_t)ch << 32) | (uint64_t)(uint32_t)cw;
                if (!gui64_copy_to_user(a3, out_pkg, sizeof(out_pkg))) {
                    g_GuiDcs64[slot].InUse = FALSE;
                    return STATUS_ACCESS_VIOLATION;
                }
                if (is_paint) {
                    gw->NeedsPaint = FALSE;
                    if (gw->EraseBg && (a1 & 2ULL) != 0ULL && a2 != 0ULL) {
                        uint32_t bg_argb = 0U;
                        BOOLEAN is_null = FALSE;
                        if (gui64_resolve_brush(pidx, a2, &bg_argb, &is_null) && !is_null && cw > 0 && ch > 0) {
                            Win32kFillRectClipped(hw, cx, cy, cw, ch, bg_argb);
                        }
                    }
                    gw->EraseBg = FALSE;
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_END_PAINT: {
                /* a0=hdc, a1=0 for window DC (EndPaint/ReleaseDC), a1=1 for memory DC (DeleteDC) */
                uint32_t pidx = gui64_cur_proc_idx();
                GUI64_DC *dc = gui64_find_dc(pidx, a0);
                if (!dc) return STATUS_INVALID_HANDLE;
                if (a1 == 0ULL) {
                    if (dc->IsMemDc) return STATUS_INVALID_HANDLE;
                    LONG cx = 0, cy = 0, cw = 0, ch = 0;
                    if (VideoGetModeInfo()->HardwareBacked &&
                        Win32kGetWindowClientRect(dc->Hwnd, &cx, &cy, &cw, &ch) &&
                        cw > 0 && ch > 0) {
                        VideoPresentRect(cx, cy, cw, ch);
                    }
                } else if (a1 == 1ULL) {
                    if (!dc->IsMemDc) return STATUS_INVALID_HANDLE;
                    gui64_dc_unselect_bitmap(pidx, dc);
                } else {
                    return STATUS_INVALID_PARAMETER;
                }
                dc->InUse = FALSE;
                return STATUS_SUCCESS;
            }
            case SYSCALL64_GDI_CREATE_SOLID_BRUSH: {
                uint32_t pidx = gui64_cur_proc_idx();
                uint32_t slot = APEX64_MAX_GUI_BRUSHES;
                for (uint32_t i = 0; i < APEX64_MAX_GUI_BRUSHES; ++i) {
                    if (!g_GuiBrushes64[i].InUse) { slot = i; break; }
                }
                if (slot == APEX64_MAX_GUI_BRUSHES) return STATUS_NO_MEMORY;
                uint64_t h = APEX64_GDI_BRUSH_BASE + (uint64_t)slot;
                g_GuiBrushes64[slot].InUse        = TRUE;
                g_GuiBrushes64[slot].OwnerProcIdx = pidx;
                g_GuiBrushes64[slot].Argb         = (uint32_t)a0 | 0xFF000000U;
                if (!gui64_copy_to_user(a1, &h, sizeof(h))) {
                    g_GuiBrushes64[slot].InUse = FALSE;
                    return STATUS_ACCESS_VIOLATION;
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_GDI_DELETE_OBJECT: {
                uint32_t pidx = gui64_cur_proc_idx();
                if ((a0 >= APEX64_GDI_STOCK_BASE && a0 <= APEX64_GDI_STOCK_BASE + 5ULL) ||
                    a0 == APEX64_GDI_DEFAULT_BITMAP) {
                    return STATUS_SUCCESS; /* Deleting stock object is a valid no-op in Win32 */
                }
                if (a0 >= APEX64_GDI_BRUSH_BASE && a0 < APEX64_GDI_BRUSH_BASE + APEX64_MAX_GUI_BRUSHES) {
                    GUI64_BRUSH *b = &g_GuiBrushes64[a0 - APEX64_GDI_BRUSH_BASE];
                    if (!b->InUse || b->OwnerProcIdx != pidx) return STATUS_INVALID_HANDLE;
                    b->InUse = FALSE;
                    return STATUS_SUCCESS;
                }
                if (a0 >= APEX64_GDI_BITMAP_BASE && a0 < APEX64_GDI_BITMAP_BASE + APEX64_MAX_GUI_BITMAPS) {
                    GUI64_BITMAP *bm = gui64_find_bitmap(pidx, a0);
                    if (!bm) return STATUS_INVALID_HANDLE;
                    if (bm->SelectedByDc >= 0) return STATUS_SHARING_VIOLATION;
                    uint64_t va = bm->UserVa;
                    SIZE_T mapped = bm->MappedBytes;
                    bm->InUse        = FALSE;
                    bm->SelectedByDc = -1;
                    bm->UserVa       = 0ULL;
                    bm->MappedBytes  = 0U;
                    if (va != 0ULL && mapped > 0U) {
                        Mm64FreeUserRegion(va, mapped);
                    }
                    return STATUS_SUCCESS;
                }
                if (a0 >= APEX64_GDI_RGN_BASE && a0 < APEX64_GDI_RGN_BASE + APEX64_MAX_GUI_RGNS) {
                    GUI64_RGN *rg = gui64_find_rgn(pidx, a0);
                    if (!rg) return STATUS_INVALID_HANDLE;
                    rg->InUse = FALSE;
                    return STATUS_SUCCESS;
                }
                return STATUS_INVALID_HANDLE;
            }
            case SYSCALL64_GDI_FILL_RECT: {
                uint32_t pidx = gui64_cur_proc_idx();
                GUI64_DC *dc = gui64_find_dc(pidx, a0);
                if (!dc) return STATUS_INVALID_HANDLE;
                int32_t rc[4];
                rc[0] = 0; rc[1] = 0; rc[2] = 0; rc[3] = 0;
                if (!gui64_copy_from_user(a1, rc, sizeof(rc))) return STATUS_ACCESS_VIOLATION;
                uint64_t hb = (a2 != 0ULL) ? a2 : dc->SelectedBrush;
                uint32_t argb = 0U;
                BOOLEAN is_null = FALSE;
                if (!gui64_resolve_brush(pidx, hb, &argb, &is_null)) return STATUS_INVALID_HANDLE;
                if (is_null) return STATUS_SUCCESS;
                return gui64_fill_dc_rect(pidx, dc, (int64_t)rc[0], (int64_t)rc[1],
                                          (int64_t)rc[2], (int64_t)rc[3], argb);
            }
            case SYSCALL64_GDI_TEXT_OUT: {
                uint32_t pidx = gui64_cur_proc_idx();
                GUI64_DC *dc = gui64_find_dc(pidx, a0);
                if (!dc) return STATUS_INVALID_HANDLE;
                int32_t lx = (int32_t)(uint32_t)(a1 & 0xFFFFFFFFULL);
                int32_t ly = (int32_t)(uint32_t)((a1 >> 32) & 0xFFFFFFFFULL);
                SIZE_T len = (SIZE_T)a3;
                if (len == 0) return STATUS_SUCCESS;
                if (len > 127U) len = 127U;
                char ktext[128];
                for (SIZE_T i = 0; i < sizeof(ktext); ++i) ktext[i] = '\0';
                if (!gui64_copy_from_user(a2, ktext, len)) return STATUS_ACCESS_VIOLATION;
                ktext[len] = '\0';
                int32_t ex0 = 0, ey0 = 0, ex1 = 0, ey1 = 0;
                LONG cx = 0, cy = 0;
                uint32_t ct = gui64_dc_effective_clip(pidx, dc, &ex0, &ey0, &ex1, &ey1, &cx, &cy);
                if (ct == APEX64_RGN_ERROR) return STATUS_INVALID_HANDLE;
                if (ct == APEX64_RGN_NULLREGION) return STATUS_SUCCESS;
                uint32_t bg = (dc->BkMode == 2U) ? dc->BkColorArgb : 0U;
                if (!dc->IsMemDc) {
                    Win32kDrawTextRectClipped(dc->Hwnd,
                                              cx + (LONG)ex0, cy + (LONG)ey0,
                                              cx + (LONG)ex1, cy + (LONG)ey1,
                                              cx + (LONG)lx, cy + (LONG)ly,
                                              ktext, dc->TextColorArgb, bg);
                    return STATUS_SUCCESS;
                }
                GUI64_BITMAP *bm = gui64_find_bitmap(pidx, dc->SelectedBitmap);
                if (!bm) return STATUS_SUCCESS;
                SIZE_T byte_sz = (SIZE_T)bm->Width * (SIZE_T)bm->Height * 4U;
                volatile BOOLEAN ok = TRUE;
                APEX_TRY {
                    ProbeForWrite((void *)(uintptr_t)bm->UserVa, byte_sz, 4U);
                    EngDrawTextToBufferClipped((uint32_t *)(uintptr_t)bm->UserVa,
                                               (LONG)bm->Width, (LONG)bm->Height, bm->BottomUp,
                                               (LONG)ex0, (LONG)ey0, (LONG)ex1, (LONG)ey1,
                                               (LONG)lx, (LONG)ly, ktext, ApexFontUiRegular,
                                               dc->TextColorArgb, bg);
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    ok = FALSE;
                } APEX_END;
                return ok ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            case SYSCALL64_GDI_SET_DC_STATE: {
                uint32_t pidx = gui64_cur_proc_idx();
                GUI64_DC *dc = gui64_find_dc(pidx, a0);
                if (!dc) return STATUS_INVALID_HANDLE;
                uint64_t prev = 0ULL;
                switch (a1) {
                    case APEX64_GDI_PROP_TEXT_COLOR:
                        prev = (uint64_t)dc->TextColorArgb;
                        dc->TextColorArgb = (uint32_t)a2 | 0xFF000000U;
                        break;
                    case APEX64_GDI_PROP_BK_COLOR:
                        prev = (uint64_t)dc->BkColorArgb;
                        dc->BkColorArgb = (uint32_t)a2 | 0xFF000000U;
                        break;
                    case APEX64_GDI_PROP_BK_MODE:
                        if (a2 != 1ULL && a2 != 2ULL) return STATUS_INVALID_PARAMETER;
                        prev = (uint64_t)dc->BkMode;
                        dc->BkMode = (uint32_t)a2;
                        break;
                    case APEX64_GDI_PROP_SELECT_BRUSH: {
                        if (a2 == APEX64_GDI_DEFAULT_BITMAP ||
                            (a2 >= APEX64_GDI_BITMAP_BASE && a2 < APEX64_GDI_BITMAP_BASE + APEX64_MAX_GUI_BITMAPS)) {
                            if (!dc->IsMemDc) return STATUS_INVALID_HANDLE;
                            int32_t dc_idx = (int32_t)(dc - g_GuiDcs64);
                            prev = dc->SelectedBitmap;
                            if (a2 == APEX64_GDI_DEFAULT_BITMAP) {
                                if (a3 != 0ULL && !gui64_copy_to_user(a3, &prev, sizeof(prev))) {
                                    return STATUS_ACCESS_VIOLATION;
                                }
                                gui64_dc_unselect_bitmap(pidx, dc);
                                return STATUS_SUCCESS;
                            }
                            GUI64_BITMAP *bm = gui64_find_bitmap(pidx, a2);
                            if (!bm) return STATUS_INVALID_HANDLE;
                            if (bm->SelectedByDc >= 0 && bm->SelectedByDc != dc_idx) {
                                return STATUS_SHARING_VIOLATION;
                            }
                            if (a3 != 0ULL && !gui64_copy_to_user(a3, &prev, sizeof(prev))) {
                                return STATUS_ACCESS_VIOLATION;
                            }
                            if (bm->SelectedByDc != dc_idx) {
                                gui64_dc_unselect_bitmap(pidx, dc);
                                dc->SelectedBitmap = a2;
                                bm->SelectedByDc = dc_idx;
                            }
                            return STATUS_SUCCESS;
                        }
                        uint32_t dummy = 0U;
                        if (!gui64_resolve_brush(pidx, a2, &dummy, NULL)) return STATUS_INVALID_HANDLE;
                        prev = dc->SelectedBrush;
                        dc->SelectedBrush = a2;
                        break;
                    }
                    default:
                        return STATUS_INVALID_PARAMETER;
                }
                if (a3 != 0ULL && !gui64_copy_to_user(a3, &prev, sizeof(prev))) {
                    return STATUS_ACCESS_VIOLATION;
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_WAIT_EVENT: {
                uint32_t pidx = gui64_cur_proc_idx();
                __asm__ __volatile__ ("cli" ::: "memory");
                BOOLEAN need_recomp = gui64_drain_ps2_input_locked(pidx);
                BOOLEAN ready = (need_recomp || g_GuiMsgQ64[pidx].Count > 0U) ? TRUE : FALSE;
                if (!ready) {
                    for (uint32_t i = 0; i < APEX64_MAX_GUI_WNDS; ++i) {
                        if (g_GuiWnds64[i].InUse && g_GuiWnds64[i].OwnerProcIdx == pidx &&
                            g_GuiWnds64[i].Visible && g_GuiWnds64[i].NeedsPaint) {
                            ready = TRUE;
                            break;
                        }
                    }
                }
                if (!ready) {
                    __asm__ __volatile__ ("sti; hlt" ::: "memory");
                } else {
                    __asm__ __volatile__ ("sti" ::: "memory");
                    if (need_recomp && VideoGetModeInfo()->HardwareBacked) {
                        Win32kCompositeDesktop();
                        gui64_mark_all_visible_dirty(pidx);
                    }
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_GDI_QUERY_STATS: {
                APEX64_GUI_STATS st_out;
                st_out.ActiveWindows = 0U;
                st_out.ActiveBrushes = 0U;
                st_out.ActiveDcs     = 0U;
                uint32_t active_bm = 0U, active_rg = 0U;
                gui64_count_active_all(&st_out.ActiveWindows, &st_out.ActiveBrushes, &st_out.ActiveDcs,
                                       &active_bm, &active_rg);
                PVIDEO_MODE_INFO vm = VideoGetModeInfo();
                st_out.ScreenWidth  = vm ? (uint32_t)vm->Width : 0U;
                st_out.ScreenHeight = vm ? (uint32_t)vm->Height : 0U;
                st_out.Reserved     = ((active_rg & 0xFFFFU) << 16) | (active_bm & 0xFFFFU);
                if (!gui64_copy_to_user(a0, &st_out, sizeof(st_out))) return STATUS_ACCESS_VIOLATION;
                return STATUS_SUCCESS;
            }
            case SYSCALL64_USER_FOCUS_OP: {
                uint32_t pidx = gui64_cur_proc_idx();
                uint64_t res_hw = 0ULL;
                if (a0 == APEX64_FOCUS_OP_GET_FOCUS) {
                    HWND cur = g_GuiFocusHwnd64[pidx];
                    if (cur != 0 && !gui64_find_wnd(pidx, cur)) {
                        cur = 0;
                        g_GuiFocusHwnd64[pidx] = 0;
                    }
                    res_hw = (uint64_t)cur;
                } else if (a0 == APEX64_FOCUS_OP_SET_FOCUS) {
                    HWND target = (HWND)a1;
                    if (target != 0) {
                        GUI64_WND *gw = gui64_find_wnd(pidx, target);
                        if (!gw || !gw->Visible) return STATUS_INVALID_HANDLE;
                    }
                    HWND prev = g_GuiFocusHwnd64[pidx];
                    PINPUT_STATE in = Ps2GetInputState();
                    int32_t ptx = in ? (int32_t)in->MouseX : 0;
                    int32_t pty = in ? (int32_t)in->MouseY : 0;
                    BOOLEAN changed = gui64_apply_focus_change_locked(pidx, target, (target != 0) ? TRUE : FALSE, ptx, pty);
                    if (changed && VideoGetModeInfo()->HardwareBacked) {
                        Win32kCompositeDesktop();
                        gui64_mark_all_visible_dirty(pidx);
                    }
                    res_hw = (uint64_t)prev;
                } else if (a0 == APEX64_FOCUS_OP_WND_FROM_POINT) {
                    LONG sx = (LONG)(int32_t)(uint32_t)(a1 & 0xFFFFFFFFULL);
                    LONG sy = (LONG)(int32_t)(uint32_t)((a1 >> 32) & 0xFFFFFFFFULL);
                    int region = HIT_NONE;
                    HWND hit = Win32kHitTest(sx, sy, &region, NULL, NULL);
                    GUI64_WND *gw = (hit != 0) ? gui64_find_wnd(pidx, hit) : NULL;
                    res_hw = (gw && gw->Visible) ? (uint64_t)hit : 0ULL;
                } else {
                    return STATUS_INVALID_PARAMETER;
                }
                if (a2 != 0ULL && !gui64_copy_to_user(a2, &res_hw, sizeof(res_hw))) {
                    return STATUS_ACCESS_VIOLATION;
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_GDI_CREATE_MEM_DC: {
                /* a0=optional ref hdc (0 allowed), a1=out_hdc_ptr */
                uint32_t pidx = gui64_cur_proc_idx();
                if (a0 != 0ULL && !gui64_find_dc(pidx, a0)) return STATUS_INVALID_HANDLE;
                uint32_t slot = APEX64_MAX_GUI_DCS;
                for (uint32_t i = 0; i < APEX64_MAX_GUI_DCS; ++i) {
                    if (!g_GuiDcs64[i].InUse) { slot = i; break; }
                }
                if (slot == APEX64_MAX_GUI_DCS) return STATUS_NO_MEMORY;
                uint64_t h = APEX64_GDI_DC_BASE + (uint64_t)slot;
                g_GuiDcs64[slot].InUse          = TRUE;
                g_GuiDcs64[slot].IsPaintDc      = FALSE;
                g_GuiDcs64[slot].IsMemDc        = TRUE;
                g_GuiDcs64[slot].HasClip        = FALSE;
                g_GuiDcs64[slot].ClipEmpty      = FALSE;
                g_GuiDcs64[slot].OwnerProcIdx   = pidx;
                g_GuiDcs64[slot].Hwnd           = 0;
                g_GuiDcs64[slot].TextColorArgb  = 0xFF000000U;
                g_GuiDcs64[slot].BkColorArgb    = 0xFFFFFFFFU;
                g_GuiDcs64[slot].BkMode         = 2U; /* OPAQUE */
                g_GuiDcs64[slot].SelectedBrush  = APEX64_GDI_STOCK_BASE;
                g_GuiDcs64[slot].SelectedBitmap = APEX64_GDI_DEFAULT_BITMAP;
                g_GuiDcs64[slot].ClipLeft       = 0;
                g_GuiDcs64[slot].ClipTop        = 0;
                g_GuiDcs64[slot].ClipRight      = 0;
                g_GuiDcs64[slot].ClipBottom     = 0;
                if (!gui64_copy_to_user(a1, &h, sizeof(h))) {
                    g_GuiDcs64[slot].InUse = FALSE;
                    return STATUS_ACCESS_VIOLATION;
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_GDI_CREATE_BITMAP: {
                /* a0=req_ptr, a1=out_hbm_ptr, a2=optional out_bits_va_ptr, a3=optional ref_hdc */
                uint32_t pidx = gui64_cur_proc_idx();
                if (a3 != 0ULL && !gui64_find_dc(pidx, a3)) return STATUS_INVALID_HANDLE;
                APEX64_CREATE_BMP_REQ req;
                req.Width = 0; req.Height = 0; req.Bpp = 0U; req.Flags = 0U;
                if (!gui64_copy_from_user(a0, &req, sizeof(req))) return STATUS_ACCESS_VIOLATION;
                if (req.Bpp != 32U || req.Width < 1 || req.Width > APEX64_MAX_BMP_DIM) {
                    return STATUS_INVALID_PARAMETER;
                }
                if (req.Height == 0 || req.Height == (int32_t)0x80000000U) {
                    return STATUS_INVALID_PARAMETER;
                }
                BOOLEAN is_dib = ((req.Flags & APEX64_BMP_FLAG_DIB) != 0U) ? TRUE : FALSE;
                int64_t h64 = (int64_t)req.Height;
                int64_t abs_h = (h64 < 0) ? -h64 : h64;
                if (!is_dib && h64 < 0) return STATUS_INVALID_PARAMETER;
                if (abs_h < 1 || abs_h > (int64_t)APEX64_MAX_BMP_DIM) {
                    return STATUS_INVALID_PARAMETER;
                }
                uint64_t raw_bytes = (uint64_t)(uint32_t)req.Width * (uint64_t)abs_h * 4ULL;
                if (raw_bytes == 0ULL || raw_bytes > APEX64_MAX_BMP_BYTES) {
                    return STATUS_INVALID_PARAMETER;
                }
                SIZE_T mapped = (SIZE_T)((raw_bytes + 4095ULL) & ~4095ULL);
                uint64_t proc_used = 0ULL;
                uint32_t slot = APEX64_MAX_GUI_BITMAPS;
                for (uint32_t i = 0; i < APEX64_MAX_GUI_BITMAPS; ++i) {
                    if (g_GuiBitmaps64[i].InUse) {
                        if (g_GuiBitmaps64[i].OwnerProcIdx == pidx) {
                            proc_used += (uint64_t)g_GuiBitmaps64[i].MappedBytes;
                        }
                    } else if (slot == APEX64_MAX_GUI_BITMAPS) {
                        slot = i;
                    }
                }
                if (slot == APEX64_MAX_GUI_BITMAPS || proc_used + (uint64_t)mapped > APEX64_MAX_PROC_BMP_BYTES) {
                    return STATUS_NO_MEMORY;
                }
                uint64_t user_va = 0ULL;
                NTSTATUS ast = Mm64AllocUserRegionAuto(0ULL, mapped,
                                                       PAGE64_PRESENT | PAGE64_RW | PAGE64_USER | PAGE64_NX,
                                                       &user_va);
                if (!NT_SUCCESS(ast) || user_va == 0ULL) return STATUS_NO_MEMORY;
                volatile BOOLEAN ok = TRUE;
                APEX_TRY {
                    ProbeForWrite((void *)(uintptr_t)user_va, mapped, 8U);
                    uint64_t *p64 = (uint64_t *)(uintptr_t)user_va;
                    SIZE_T qwords = mapped / 8U;
                    for (SIZE_T q = 0; q < qwords; ++q) p64[q] = 0ULL;
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    ok = FALSE;
                } APEX_END;
                if (!ok) {
                    Mm64FreeUserRegion(user_va, mapped);
                    return STATUS_ACCESS_VIOLATION;
                }
                uint64_t hbm = APEX64_GDI_BITMAP_BASE + (uint64_t)slot;
                if (!gui64_copy_to_user(a1, &hbm, sizeof(hbm)) ||
                    (a2 != 0ULL && !gui64_copy_to_user(a2, &user_va, sizeof(user_va)))) {
                    Mm64FreeUserRegion(user_va, mapped);
                    return STATUS_ACCESS_VIOLATION;
                }
                g_GuiBitmaps64[slot].InUse        = TRUE;
                g_GuiBitmaps64[slot].BottomUp     = (is_dib && h64 > 0) ? TRUE : FALSE;
                g_GuiBitmaps64[slot].IsDib        = is_dib;
                g_GuiBitmaps64[slot].OwnerProcIdx = pidx;
                g_GuiBitmaps64[slot].Width        = req.Width;
                g_GuiBitmaps64[slot].Height       = (int32_t)abs_h;
                g_GuiBitmaps64[slot].SelectedByDc = -1;
                g_GuiBitmaps64[slot].UserVa       = user_va;
                g_GuiBitmaps64[slot].MappedBytes  = mapped;
                return STATUS_SUCCESS;
            }
            case SYSCALL64_GDI_BITBLT: {
                uint32_t pidx = gui64_cur_proc_idx();
                APEX64_BITBLT_REQ req;
                req.DstDc = 0ULL; req.DstX = 0; req.DstY = 0; req.W = 0; req.H = 0;
                req.SrcDc = 0ULL; req.SrcX = 0; req.SrcY = 0; req.Rop = 0U; req.Pad = 0U;
                if (!gui64_copy_from_user(a0, &req, sizeof(req))) return STATUS_ACCESS_VIOLATION;
                if (req.W <= 0 || req.H <= 0) return STATUS_INVALID_PARAMETER;
                GUI64_DC *dst_dc = gui64_find_dc(pidx, req.DstDc);
                if (!dst_dc) return STATUS_INVALID_HANDLE;

                if (req.Rop == APEX64_ROP_BLACKNESS || req.Rop == APEX64_ROP_WHITENESS ||
                    req.Rop == APEX64_ROP_PATCOPY) {
                    uint64_t hb = dst_dc->SelectedBrush;
                    if (req.Rop == APEX64_ROP_BLACKNESS) hb = APEX64_GDI_STOCK_BASE + 4ULL;
                    else if (req.Rop == APEX64_ROP_WHITENESS) hb = APEX64_GDI_STOCK_BASE + 0ULL;
                    uint32_t argb = 0U;
                    BOOLEAN is_null = FALSE;
                    if (!gui64_resolve_brush(pidx, hb, &argb, &is_null)) return STATUS_INVALID_HANDLE;
                    if (is_null) return STATUS_SUCCESS;
                    return gui64_fill_dc_rect(pidx, dst_dc,
                                              (int64_t)req.DstX, (int64_t)req.DstY,
                                              (int64_t)req.DstX + (int64_t)req.W,
                                              (int64_t)req.DstY + (int64_t)req.H, argb);
                }

                if (req.Rop != APEX64_ROP_SRCCOPY && req.Rop != APEX64_ROP_NOTSRCCOPY &&
                    req.Rop != APEX64_ROP_SRCINVERT) {
                    return STATUS_INVALID_PARAMETER;
                }
                GUI64_DC *src_dc = gui64_find_dc(pidx, req.SrcDc);
                if (!src_dc || !src_dc->IsMemDc) return STATUS_INVALID_HANDLE;
                GUI64_BITMAP *src_bm = gui64_find_bitmap(pidx, src_dc->SelectedBitmap);
                if (!src_bm) return STATUS_SUCCESS;

                int32_t ex0 = 0, ey0 = 0, ex1 = 0, ey1 = 0;
                LONG cx = 0, cy = 0;
                uint32_t ct = gui64_dc_effective_clip(pidx, dst_dc, &ex0, &ey0, &ex1, &ey1, &cx, &cy);
                if (ct == APEX64_RGN_ERROR) return STATUS_INVALID_HANDLE;
                if (ct == APEX64_RGN_NULLREGION) return STATUS_SUCCESS;

                int64_t dx = (int64_t)req.DstX;
                int64_t dy = (int64_t)req.DstY;
                int64_t sx = (int64_t)req.SrcX;
                int64_t sy = (int64_t)req.SrcY;
                int64_t w  = (int64_t)req.W;
                int64_t h  = (int64_t)req.H;

                if (dx < (int64_t)ex0) { int64_t d = (int64_t)ex0 - dx; dx = (int64_t)ex0; sx += d; w -= d; }
                if (dy < (int64_t)ey0) { int64_t d = (int64_t)ey0 - dy; dy = (int64_t)ey0; sy += d; h -= d; }
                if (sx < 0)            { int64_t d = -sx; sx = 0; dx += d; w -= d; }
                if (sy < 0)            { int64_t d = -sy; sy = 0; dy += d; h -= d; }
                if (w <= 0 || h <= 0) return STATUS_SUCCESS;

                if (dx + w > (int64_t)ex1)            w = (int64_t)ex1 - dx;
                if (dy + h > (int64_t)ey1)            h = (int64_t)ey1 - dy;
                if (sx + w > (int64_t)src_bm->Width)  w = (int64_t)src_bm->Width - sx;
                if (sy + h > (int64_t)src_bm->Height) h = (int64_t)src_bm->Height - sy;
                if (w <= 0 || h <= 0) return STATUS_SUCCESS;

                SIZE_T src_bytes = (SIZE_T)src_bm->Width * (SIZE_T)src_bm->Height * 4U;
                if (!dst_dc->IsMemDc) {
                    volatile BOOLEAN ok = TRUE;
                    APEX_TRY {
                        ProbeForRead((const void *)(uintptr_t)src_bm->UserVa, src_bytes, 4U);
                        Win32kBlitBufferClipped(dst_dc->Hwnd,
                                                cx + (LONG)dx, cy + (LONG)dy,
                                                (LONG)w, (LONG)h,
                                                (const uint32_t *)(uintptr_t)src_bm->UserVa,
                                                (LONG)src_bm->Width, (LONG)src_bm->Height,
                                                src_bm->BottomUp,
                                                (LONG)sx, (LONG)sy, req.Rop);
                    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                        ok = FALSE;
                    } APEX_END;
                    return ok ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
                }

                GUI64_BITMAP *dst_bm = gui64_find_bitmap(pidx, dst_dc->SelectedBitmap);
                if (!dst_bm) return STATUS_SUCCESS;
                SIZE_T dst_bytes = (SIZE_T)dst_bm->Width * (SIZE_T)dst_bm->Height * 4U;
                BOOLEAN rev_y = (src_bm == dst_bm && dy > sy) ? TRUE : FALSE;
                BOOLEAN rev_x = (src_bm == dst_bm && dy == sy && dx > sx) ? TRUE : FALSE;
                volatile BOOLEAN ok = TRUE;
                APEX_TRY {
                    ProbeForRead((const void *)(uintptr_t)src_bm->UserVa, src_bytes, 4U);
                    ProbeForWrite((void *)(uintptr_t)dst_bm->UserVa, dst_bytes, 4U);
                    const uint32_t *spix = (const uint32_t *)(uintptr_t)src_bm->UserVa;
                    uint32_t       *dpix = (uint32_t *)(uintptr_t)dst_bm->UserVa;
                    int32_t sw = src_bm->Width, sh = src_bm->Height;
                    int32_t dw = dst_bm->Width, dh = dst_bm->Height;
                    int32_t cw = (int32_t)w, ch = (int32_t)h;
                    for (int32_t ri = 0; ri < ch; ++ri) {
                        int32_t r = rev_y ? (ch - 1 - ri) : ri;
                        int32_t svy = (int32_t)sy + r;
                        int32_t dvy = (int32_t)dy + r;
                        int32_t smy = src_bm->BottomUp ? (sh - 1 - svy) : svy;
                        int32_t dmy = dst_bm->BottomUp ? (dh - 1 - dvy) : dvy;
                        const uint32_t *srow = spix + (SIZE_T)smy * (SIZE_T)sw;
                        uint32_t       *drow = dpix + (SIZE_T)dmy * (SIZE_T)dw;
                        for (int32_t ci = 0; ci < cw; ++ci) {
                            int32_t c = rev_x ? (cw - 1 - ci) : ci;
                            uint32_t sp = srow[(int32_t)sx + c];
                            uint32_t *dp = &drow[(int32_t)dx + c];
                            if (req.Rop == APEX64_ROP_SRCCOPY) {
                                *dp = sp;
                            } else if (req.Rop == APEX64_ROP_NOTSRCCOPY) {
                                *dp = (~sp) | 0xFF000000U;
                            } else {
                                *dp = (*dp ^ sp) | 0xFF000000U;
                            }
                        }
                    }
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    ok = FALSE;
                } APEX_END;
                return ok ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            case SYSCALL64_GDI_CLIP_OP: {
                uint32_t pidx = gui64_cur_proc_idx();
                if (a0 == APEX64_CLIP_OP_CREATE_RECT_RGN) {
                    int32_t rc[4] = { 0, 0, 0, 0 };
                    if (!gui64_copy_from_user(a1, rc, sizeof(rc))) return STATUS_ACCESS_VIOLATION;
                    if (rc[0] > rc[2]) { int32_t t = rc[0]; rc[0] = rc[2]; rc[2] = t; }
                    if (rc[1] > rc[3]) { int32_t t = rc[1]; rc[1] = rc[3]; rc[3] = t; }
                    uint32_t slot = APEX64_MAX_GUI_RGNS;
                    for (uint32_t i = 0; i < APEX64_MAX_GUI_RGNS; ++i) {
                        if (!g_GuiRgns64[i].InUse) { slot = i; break; }
                    }
                    if (slot == APEX64_MAX_GUI_RGNS) return STATUS_NO_MEMORY;
                    uint64_t hrgn = APEX64_GDI_RGN_BASE + (uint64_t)slot;
                    if (!gui64_copy_to_user(a2, &hrgn, sizeof(hrgn))) return STATUS_ACCESS_VIOLATION;
                    g_GuiRgns64[slot].InUse        = TRUE;
                    g_GuiRgns64[slot].IsEmpty      = (rc[0] == rc[2] || rc[1] == rc[3]) ? TRUE : FALSE;
                    g_GuiRgns64[slot].OwnerProcIdx = pidx;
                    g_GuiRgns64[slot].Left         = rc[0];
                    g_GuiRgns64[slot].Top          = rc[1];
                    g_GuiRgns64[slot].Right        = rc[2];
                    g_GuiRgns64[slot].Bottom       = rc[3];
                    return STATUS_SUCCESS;
                } else if (a0 == APEX64_CLIP_OP_SELECT_RGN) {
                    GUI64_DC *dc = gui64_find_dc(pidx, a1);
                    if (!dc) return STATUS_INVALID_HANDLE;
                    if (a2 == 0ULL) {
                        dc->HasClip   = FALSE;
                        dc->ClipEmpty = FALSE;
                    } else {
                        GUI64_RGN *rg = gui64_find_rgn(pidx, a2);
                        if (!rg) return STATUS_INVALID_HANDLE;
                        dc->HasClip    = TRUE;
                        dc->ClipEmpty  = rg->IsEmpty;
                        dc->ClipLeft   = rg->Left;
                        dc->ClipTop    = rg->Top;
                        dc->ClipRight  = rg->Right;
                        dc->ClipBottom = rg->Bottom;
                    }
                    uint32_t rtype = gui64_dc_effective_clip(pidx, dc, NULL, NULL, NULL, NULL, NULL, NULL);
                    if (a3 != 0ULL && !gui64_copy_to_user(a3, &rtype, sizeof(rtype))) {
                        return STATUS_ACCESS_VIOLATION;
                    }
                    return STATUS_SUCCESS;
                } else if (a0 == APEX64_CLIP_OP_INTERSECT_RECT) {
                    GUI64_DC *dc = gui64_find_dc(pidx, a1);
                    if (!dc) return STATUS_INVALID_HANDLE;
                    int32_t rc[4] = { 0, 0, 0, 0 };
                    if (!gui64_copy_from_user(a2, rc, sizeof(rc))) return STATUS_ACCESS_VIOLATION;
                    if (rc[2] <= rc[0] || rc[3] <= rc[1]) {
                        dc->HasClip    = TRUE;
                        dc->ClipEmpty  = TRUE;
                        dc->ClipLeft   = 0;
                        dc->ClipTop    = 0;
                        dc->ClipRight  = 0;
                        dc->ClipBottom = 0;
                    } else if (!dc->HasClip) {
                        dc->HasClip    = TRUE;
                        dc->ClipEmpty  = FALSE;
                        dc->ClipLeft   = rc[0];
                        dc->ClipTop    = rc[1];
                        dc->ClipRight  = rc[2];
                        dc->ClipBottom = rc[3];
                    } else if (!dc->ClipEmpty) {
                        if (rc[0] > dc->ClipLeft)   dc->ClipLeft   = rc[0];
                        if (rc[1] > dc->ClipTop)    dc->ClipTop    = rc[1];
                        if (rc[2] < dc->ClipRight)  dc->ClipRight  = rc[2];
                        if (rc[3] < dc->ClipBottom) dc->ClipBottom = rc[3];
                        if (dc->ClipRight <= dc->ClipLeft || dc->ClipBottom <= dc->ClipTop) {
                            dc->ClipEmpty = TRUE;
                        }
                    }
                    uint32_t rtype = gui64_dc_effective_clip(pidx, dc, NULL, NULL, NULL, NULL, NULL, NULL);
                    if (a3 != 0ULL && !gui64_copy_to_user(a3, &rtype, sizeof(rtype))) {
                        return STATUS_ACCESS_VIOLATION;
                    }
                    return STATUS_SUCCESS;
                } else if (a0 == APEX64_CLIP_OP_GET_CLIP_BOX) {
                    GUI64_DC *dc = gui64_find_dc(pidx, a1);
                    if (!dc) return STATUS_INVALID_HANDLE;
                    int32_t rc[4] = { 0, 0, 0, 0 };
                    uint32_t rtype = gui64_dc_effective_clip(pidx, dc, &rc[0], &rc[1], &rc[2], &rc[3], NULL, NULL);
                    if (!gui64_copy_to_user(a2, rc, sizeof(rc))) return STATUS_ACCESS_VIOLATION;
                    if (a3 != 0ULL && !gui64_copy_to_user(a3, &rtype, sizeof(rtype))) {
                        return STATUS_ACCESS_VIOLATION;
                    }
                    return STATUS_SUCCESS;
                }
                return STATUS_INVALID_PARAMETER;
            }
            case SYSCALL64_GDI_TEXT_EXTENT: {
                uint32_t pidx = gui64_cur_proc_idx();
                if (!gui64_find_dc(pidx, a0)) return STATUS_INVALID_HANDLE;
                SIZE_T len = (SIZE_T)a2;
                if (len > 127U) len = 127U;
                char ktext[128];
                for (SIZE_T i = 0; i < sizeof(ktext); ++i) ktext[i] = '\0';
                if (len > 0U) {
                    if (!gui64_copy_from_user(a1, ktext, len)) return STATUS_ACCESS_VIOLATION;
                    ktext[len] = '\0';
                }
                int32_t sz[2];
                sz[0] = (len > 0U) ? (int32_t)EngMeasureTextWidth(ktext, ApexFontUiRegular) : 0;
                sz[1] = (int32_t)EngGetFontLineHeight(ApexFontUiRegular);
                if (!gui64_copy_to_user(a3, sz, sizeof(sz))) return STATUS_ACCESS_VIOLATION;
                return STATUS_SUCCESS;
            }
            default:
                return STATUS_INVALID_SYSTEM_SERVICE;
        }
    }

    /* SSDT Table 2: Milestone 53 Live Networking & CSPRNG (0x2000..0x200A) */
    if (ordinal >= 0x2000ULL && ordinal < 0x3000ULL) {
        switch (ordinal) {
            case SYSCALL64_NET_SOCKET: {
                uint32_t sock_id = 0U;
                NTSTATUS st = NetLiveSockCreate((uint32_t)a0, &sock_id);
                if (!NT_SUCCESS(st)) return st;
                if (a1 != 0ULL && !gui64_copy_to_user(a1, &sock_id, sizeof(sock_id))) {
                    (void)NetLiveSockClose(sock_id);
                    return STATUS_ACCESS_VIOLATION;
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_NET_BIND: {
                return NetLiveSockBind((uint32_t)a0, (uint16_t)a1);
            }
            case SYSCALL64_NET_CONNECT: {
                return NetLiveSockConnect((uint32_t)a0, (uint32_t)a1, (uint16_t)a2, (uint32_t)a3);
            }
            case SYSCALL64_NET_SEND: {
                APEX_NET_IO_ARGS args;
                if (!gui64_copy_from_user(a0, &args, sizeof(args))) return STATUS_ACCESS_VIOLATION;
                if (args.LenOrCap > 8192U) return STATUS_INVALID_PARAMETER;
                uint8_t *kbuf = NULL;
                if (args.LenOrCap > 0U) {
                    kbuf = (uint8_t *)ExAllocatePoolWithTag(args.LenOrCap, 0x33354D4EU);
                    if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
                    if (!gui64_copy_from_user(args.UserBuf, kbuf, args.LenOrCap)) {
                        ExFreePoolWithTag(kbuf, 0x33354D4EU);
                        return STATUS_ACCESS_VIOLATION;
                    }
                }
                uint32_t sent = 0U;
                NTSTATUS st = NetLiveSockSend(args.SockId, kbuf, args.LenOrCap, &sent);
                if (kbuf) ExFreePoolWithTag(kbuf, 0x33354D4EU);
                if (NT_SUCCESS(st) && args.OutLenPtr != 0ULL) {
                    if (!gui64_copy_to_user(args.OutLenPtr, &sent, sizeof(sent))) return STATUS_ACCESS_VIOLATION;
                }
                return st;
            }
            case SYSCALL64_NET_RECV: {
                APEX_NET_IO_ARGS args;
                if (!gui64_copy_from_user(a0, &args, sizeof(args))) return STATUS_ACCESS_VIOLATION;
                uint32_t cap = args.LenOrCap;
                if (cap == 0U) return STATUS_INVALID_PARAMETER;
                if (cap > APEX_SOCK_BUF_SIZE) cap = APEX_SOCK_BUF_SIZE;
                uint8_t *kbuf = (uint8_t *)ExAllocatePoolWithTag(cap, 0x33354D4EU);
                if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
                uint32_t got = 0U;
                NTSTATUS st = NetLiveSockRecv(args.SockId, kbuf, cap, args.FlagsOrTimeoutMs, &got);
                if (NT_SUCCESS(st)) {
                    if (got > 0U && !gui64_copy_to_user(args.UserBuf, kbuf, got)) {
                        ExFreePoolWithTag(kbuf, 0x33354D4EU);
                        return STATUS_ACCESS_VIOLATION;
                    }
                    if (args.OutLenPtr != 0ULL && !gui64_copy_to_user(args.OutLenPtr, &got, sizeof(got))) {
                        ExFreePoolWithTag(kbuf, 0x33354D4EU);
                        return STATUS_ACCESS_VIOLATION;
                    }
                }
                ExFreePoolWithTag(kbuf, 0x33354D4EU);
                return st;
            }
            case SYSCALL64_NET_SENDTO: {
                APEX_NET_IO_ARGS args;
                if (!gui64_copy_from_user(a0, &args, sizeof(args))) return STATUS_ACCESS_VIOLATION;
                if (args.LenOrCap > 1400U) return STATUS_INVALID_PARAMETER;
                uint8_t *kbuf = NULL;
                if (args.LenOrCap > 0U) {
                    kbuf = (uint8_t *)ExAllocatePoolWithTag(args.LenOrCap, 0x33354D4EU);
                    if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
                    if (!gui64_copy_from_user(args.UserBuf, kbuf, args.LenOrCap)) {
                        ExFreePoolWithTag(kbuf, 0x33354D4EU);
                        return STATUS_ACCESS_VIOLATION;
                    }
                }
                uint32_t sent = 0U;
                NTSTATUS st = NetLiveSockSendTo(args.SockId, args.DstIp, args.DstPort, kbuf, args.LenOrCap, &sent);
                if (kbuf) ExFreePoolWithTag(kbuf, 0x33354D4EU);
                if (NT_SUCCESS(st) && args.OutLenPtr != 0ULL) {
                    if (!gui64_copy_to_user(args.OutLenPtr, &sent, sizeof(sent))) return STATUS_ACCESS_VIOLATION;
                }
                return st;
            }
            case SYSCALL64_NET_RECVFROM: {
                APEX_NET_IO_ARGS args;
                if (!gui64_copy_from_user(a0, &args, sizeof(args))) return STATUS_ACCESS_VIOLATION;
                uint32_t cap = args.LenOrCap;
                if (cap == 0U) return STATUS_INVALID_PARAMETER;
                if (cap > APEX_UDP_DGRAM_MAX) cap = APEX_UDP_DGRAM_MAX;
                uint8_t *kbuf = (uint8_t *)ExAllocatePoolWithTag(cap, 0x33354D4EU);
                if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
                uint32_t got = 0U;
                APEX_NET_LIVE_PEER peer;
                peer.IpAddr = 0U; peer.Port = 0U; peer.Reserved = 0U;
                NTSTATUS st = NetLiveSockRecvFrom(args.SockId, kbuf, cap, args.FlagsOrTimeoutMs, &got, &peer);
                if (NT_SUCCESS(st)) {
                    if (got > 0U && !gui64_copy_to_user(args.UserBuf, kbuf, got)) {
                        ExFreePoolWithTag(kbuf, 0x33354D4EU);
                        return STATUS_ACCESS_VIOLATION;
                    }
                    if (args.OutLenPtr != 0ULL && !gui64_copy_to_user(args.OutLenPtr, &got, sizeof(got))) {
                        ExFreePoolWithTag(kbuf, 0x33354D4EU);
                        return STATUS_ACCESS_VIOLATION;
                    }
                    if (args.OutPeerPtr != 0ULL && !gui64_copy_to_user(args.OutPeerPtr, &peer, sizeof(peer))) {
                        ExFreePoolWithTag(kbuf, 0x33354D4EU);
                        return STATUS_ACCESS_VIOLATION;
                    }
                }
                ExFreePoolWithTag(kbuf, 0x33354D4EU);
                return st;
            }
            case SYSCALL64_NET_CLOSE: {
                return NetLiveSockClose((uint32_t)a0);
            }
            case SYSCALL64_NET_DNS_RESOLVE: {
                char khost[128];
                if (!copy_user_cstr64(a0, khost, sizeof(khost))) return STATUS_ACCESS_VIOLATION;
                uint32_t ip = 0U;
                NTSTATUS st = NetLiveDnsResolve(khost, &ip, (uint32_t)(a2 ? a2 : 3000ULL));
                if (!NT_SUCCESS(st)) return st;
                if (a1 != 0ULL && !gui64_copy_to_user(a1, &ip, sizeof(ip))) return STATUS_ACCESS_VIOLATION;
                return STATUS_SUCCESS;
            }
            case SYSCALL64_NET_GET_INFO: {
                APEX_NET_LIVE_INFO info;
                NTSTATUS st = NetLiveGetInfo(&info);
                if (!NT_SUCCESS(st)) return st;
                if (a0 == 0ULL || a1 < sizeof(info)) return STATUS_BUFFER_TOO_SMALL;
                if (!gui64_copy_to_user(a0, &info, sizeof(info))) return STATUS_ACCESS_VIOLATION;
                return STATUS_SUCCESS;
            }
            case SYSCALL64_NET_RANDOM: {
                uint32_t rlen = (uint32_t)a1;
                if (rlen == 0U) return STATUS_SUCCESS;
                if (rlen > 4096U) return STATUS_INVALID_PARAMETER;
                uint8_t *kbuf = (uint8_t *)ExAllocatePoolWithTag(rlen, 0x33354D4EU);
                if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
                NTSTATUS st = NetLiveGetRandomBytes(kbuf, rlen);
                if (NT_SUCCESS(st) && !gui64_copy_to_user(a0, kbuf, rlen)) {
                    ExFreePoolWithTag(kbuf, 0x33354D4EU);
                    return STATUS_ACCESS_VIOLATION;
                }
                ExFreePoolWithTag(kbuf, 0x33354D4EU);
                return st;
            }
            case SYSCALL64_CLIP_OPEN: {
                uint32_t pid = gui64_cur_proc_idx() + 1U;
                return ClipOpen(a0, pid);
            }
            case SYSCALL64_CLIP_CLOSE: {
                uint32_t pid = gui64_cur_proc_idx() + 1U;
                return ClipClose(pid);
            }
            case SYSCALL64_CLIP_EMPTY: {
                uint32_t pid = gui64_cur_proc_idx() + 1U;
                return ClipEmpty(pid);
            }
            case SYSCALL64_CLIP_SET_DATA: {
                uint32_t pid = gui64_cur_proc_idx() + 1U;
                uint32_t fmt = (uint32_t)a0;
                uint32_t len = (uint32_t)a2;
                if (len > APEX_CLIP_MAX_BYTES) return STATUS_INVALID_PARAMETER;
                uint8_t *kbuf = NULL;
                if (len > 0U) {
                    kbuf = (uint8_t *)ExAllocatePoolWithTag(len, 0x504C4341U);
                    if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
                    if (!gui64_copy_from_user(a1, kbuf, len)) {
                        ExFreePoolWithTag(kbuf, 0x504C4341U);
                        return STATUS_ACCESS_VIOLATION;
                    }
                }
                NTSTATUS st = ClipSetData(pid, fmt, kbuf, len);
                if (kbuf) ExFreePoolWithTag(kbuf, 0x504C4341U);
                return st;
            }
            case SYSCALL64_CLIP_GET_DATA: {
                uint32_t fmt = (uint32_t)a0;
                uint32_t cap = (uint32_t)a2;
                if (cap > APEX_CLIP_MAX_BYTES) cap = APEX_CLIP_MAX_BYTES;
                uint8_t *kbuf = NULL;
                if (a1 != 0ULL && cap > 0U) {
                    kbuf = (uint8_t *)ExAllocatePoolWithTag(cap, 0x504C4341U);
                    if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
                }
                uint32_t out_len = 0U;
                NTSTATUS st = ClipGetData(fmt, kbuf, cap, &out_len);
                if (NT_SUCCESS(st) && kbuf != NULL && out_len > 0U) {
                    uint32_t to_copy = (out_len < cap) ? out_len : cap;
                    if (!gui64_copy_to_user(a1, kbuf, to_copy)) {
                        ExFreePoolWithTag(kbuf, 0x504C4341U);
                        return STATUS_ACCESS_VIOLATION;
                    }
                }
                if (kbuf) ExFreePoolWithTag(kbuf, 0x504C4341U);
                if (a3 != 0ULL) {
                    if (!gui64_copy_to_user(a3, &out_len, sizeof(out_len))) return STATUS_ACCESS_VIOLATION;
                }
                return st;
            }
            case SYSCALL64_CLIP_HAS_FMT: {
                return ClipIsFormatAvailable((uint32_t)a0) ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
            }
            case SYSCALL64_CLIP_ENUM_FMT: {
                uint32_t next_fmt = ClipEnumFormats((uint32_t)a0);
                uint32_t cnt      = ClipCountFormats();
                if (a1 != 0ULL && !gui64_copy_to_user(a1, &next_fmt, sizeof(next_fmt))) return STATUS_ACCESS_VIOLATION;
                if (a2 != 0ULL && !gui64_copy_to_user(a2, &cnt, sizeof(cnt))) return STATUS_ACCESS_VIOLATION;
                return STATUS_SUCCESS;
            }
            case SYSCALL64_DISP_SET_MODE: {
                return VideoSetMode((ULONG)a0, (ULONG)a1);
            }
            case SYSCALL64_SYSMON_SNAPSHOT: {
                APEX_SYSMON_SNAPSHOT snap;
                if (a0 == 0ULL) return STATUS_INVALID_PARAMETER;
                NTSTATUS st = SysmonGetSnapshot(&snap);
                if (!NT_SUCCESS(st)) return st;
                return gui64_copy_to_user(a0, &snap, sizeof(snap)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            case SYSCALL64_SYSMON_ENUM_PROCS: {
                APEX_PROC_ENTRY ents[APEX_SYSMON_MAX_PROCS];
                uint32_t max_e = (uint32_t)a1;
                if (max_e > APEX_SYSMON_MAX_PROCS) max_e = APEX_SYSMON_MAX_PROCS;
                uint32_t cnt = 0U;
                NTSTATUS st = SysmonEnumProcesses(ents, max_e, &cnt);
                if (!NT_SUCCESS(st)) return st;
                if (a0 != 0ULL && cnt > 0U) {
                    if (!gui64_copy_to_user(a0, ents, (size_t)cnt * sizeof(APEX_PROC_ENTRY))) {
                        return STATUS_ACCESS_VIOLATION;
                    }
                }
                if (a2 != 0ULL) {
                    if (!gui64_copy_to_user(a2, &cnt, sizeof(cnt))) {
                        return STATUS_ACCESS_VIOLATION;
                    }
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_SYSMON_TERMINATE: {
                return SysmonTerminateProcess((uint32_t)a0);
            }
            case SYSCALL64_SHELL_EXEC: {
                char kpath[128];
                ULONG attr = 0U;
                (void)a1;
                if (!copy_user_cstr64(a0, kpath, sizeof(kpath))) return STATUS_ACCESS_VIOLATION;
                if (kpath[0] == '\0') return STATUS_INVALID_PARAMETER;
                if (!NT_SUCCESS(Fat32GetAttributes(kpath, &attr, NULL))) {
                    return STATUS_OBJECT_NAME_NOT_FOUND;
                }
                return SysmonRecordShellExec(kpath);
            }
            case SYSCALL64_CSPRNG_GEN: {
                uint8_t kbuf[256];
                size_t req = (size_t)a1;
                if (a0 == 0ULL || req == 0U || req > APEX_CSPRNG_MAX_REQUEST) {
                    return STATUS_INVALID_PARAMETER;
                }
                size_t off = 0U;
                while (off < req) {
                    size_t chunk = req - off;
                    if (chunk > sizeof(kbuf)) chunk = sizeof(kbuf);
                    NTSTATUS st = CsprngGenerateBytes(kbuf, chunk);
                    if (!NT_SUCCESS(st)) return st;
                    if (!gui64_copy_to_user(a0 + (uint64_t)off, kbuf, chunk)) {
                        return STATUS_ACCESS_VIOLATION;
                    }
                    off += chunk;
                }
                return STATUS_SUCCESS;
            }
            case SYSCALL64_CSPRNG_INFO: {
                APEX_CSPRNG_INFO info;
                if (a0 == 0ULL) return STATUS_INVALID_PARAMETER;
                NTSTATUS st = CsprngGetInfo(&info);
                if (!NT_SUCCESS(st)) return st;
                return gui64_copy_to_user(a0, &info, sizeof(info)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            case SYSCALL64_BLK_LIST_DISKS:
            case SYSCALL64_BLK_LIST_PARTS:
            case SYSCALL64_BLK_LIST_VOLS:
            case SYSCALL64_BLK_CLEAN:
            case SYSCALL64_BLK_CONVERT:
            case SYSCALL64_BLK_CREATE_PART:
            case SYSCALL64_BLK_DELETE_PART:
            case SYSCALL64_BLK_SET_ACTIVE:
            case SYSCALL64_BLK_FORMAT_PART:
            case SYSCALL64_BLK_RESCAN:
                return ApexDispatchBlkSyscall64(ordinal, a0, a1, a2, a3);
            case SYSCALL64_MM_ALLOC_VAD: {
                APEX_MM_VAD_ALLOC_REQ req;
                if (a0 == 0ULL || !gui64_copy_from_user(a0, &req, sizeof(req))) return STATUS_ACCESS_VIOLATION;
                uint64_t cur_cr3 = 0ULL;
                __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
                NTSTATUS st = Mm65AllocVad(cur_cr3 & ~0xFFFULL, &req);
                if (!NT_SUCCESS(st)) return st;
                return gui64_copy_to_user(a0, &req, sizeof(req)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            case SYSCALL64_MM_FREE_VAD: {
                uint64_t cur_cr3 = 0ULL;
                __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
                return Mm65FreeVad(cur_cr3 & ~0xFFFULL, a0, a1, (uint32_t)a2);
            }
            case SYSCALL64_MM_PROTECT_VAD: {
                uint64_t cur_cr3 = 0ULL;
                __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
                uint32_t old_prot = 0U;
                NTSTATUS st = Mm65ProtectVad(cur_cr3 & ~0xFFFULL, a0, a1, (uint32_t)a2, &old_prot);
                if (!NT_SUCCESS(st)) return st;
                if (a3 != 0ULL && !gui64_copy_to_user(a3, &old_prot, sizeof(old_prot))) return STATUS_ACCESS_VIOLATION;
                return STATUS_SUCCESS;
            }
            case SYSCALL64_MM_QUERY_VAD: {
                APEX_MM_VAD_QUERY_OUT mbi;
                if (a1 == 0ULL) return STATUS_INVALID_PARAMETER;
                uint64_t cur_cr3 = 0ULL;
                __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
                NTSTATUS st = Mm65QueryVad(cur_cr3 & ~0xFFFULL, a0, &mbi);
                if (!NT_SUCCESS(st)) return st;
                return gui64_copy_to_user(a1, &mbi, sizeof(mbi)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            case SYSCALL64_MM_CREATE_SECTION: {
                APEX_MM_SECTION_CREATE_REQ req;
                if (a0 == 0ULL || !gui64_copy_from_user(a0, &req, sizeof(req))) return STATUS_ACCESS_VIOLATION;
                req.Name[MM65_SECTION_NAME_LEN - 1U] = '\0';
                req.FilePath[MM65_SECTION_PATH_LEN - 1U] = '\0';
                uint64_t cur_cr3 = 0ULL;
                __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
                const uint8_t *fdata = NULL;
                SIZE_T flen = 0U;
                uint32_t pidx = ps64_current_proc_idx();
                if (req.FileHandle >= 0x100ULL && req.FileHandle < (0x100ULL + APEX64_MAX_FILE_HANDLES)) {
                    uint32_t fslot = (uint32_t)(req.FileHandle - 0x100ULL);
                    if (g_UserProcs64[pidx].FileHandles[fslot].InUse) {
                        fdata = g_UserProcs64[pidx].FileHandles[fslot].Buffer;
                        flen  = g_UserProcs64[pidx].FileHandles[fslot].Size;
                        if (req.FilePath[0] == '\0') {
                            SIZE_T k = 0U;
                            const char *fp = g_UserProcs64[pidx].FileHandles[fslot].NormPath;
                            while (fp[k] && k + 1U < MM65_SECTION_PATH_LEN) { req.FilePath[k] = fp[k]; k++; }
                            req.FilePath[k] = '\0';
                        }
                    }
                }
                BOOLEAN is_stream_file = FALSE;
                uint32_t stream_fslot = 0U;
                if (req.FileHandle >= 0x100ULL && req.FileHandle < (0x100ULL + APEX64_MAX_FILE_HANDLES)) {
                    uint32_t fs = (uint32_t)(req.FileHandle - 0x100ULL);
                    if (g_UserProcs64[pidx].FileHandles[fs].InUse && g_UserProcs64[pidx].FileHandles[fs].IsStream) {
                        is_stream_file = TRUE;
                        stream_fslot = fs;
                    }
                }
                NTSTATUS st = Mm65CreateSection(cur_cr3 & ~0xFFFULL, &req, fdata, flen);
                if (!NT_SUCCESS(st)) return st;
                if (is_stream_file && flen > 0U) {
                    uint8_t kchunk[2048];
                    SIZE_T done = 0U;
                    SIZE_T target_len = (req.MaxSize > 0ULL && req.MaxSize < (uint64_t)flen)
                                      ? (SIZE_T)req.MaxSize : flen;
                    while (done < target_len) {
                        ULONG chunk = ((target_len - done) > sizeof(kchunk))
                                    ? (ULONG)sizeof(kchunk) : (ULONG)(target_len - done);
                        ULONG got_r = 0U;
                        NTSTATUS rst = Fat32ReadFileRange(
                            &g_UserProcs64[pidx].FileHandles[stream_fslot].StreamHandle,
                            (ULONG)done, kchunk, chunk, &got_r);
                        if (!NT_SUCCESS(rst) || got_r == 0U) break;
                        NTSTATUS wst = Mm65WriteSectionBytes(req.OutHandle, (uint64_t)done, kchunk, (SIZE_T)got_r);
                        if (!NT_SUCCESS(wst)) {
                            (void)Mm65CloseSection(req.OutHandle);
                            return wst;
                        }
                        done += (SIZE_T)got_r;
                    }
                }
                return gui64_copy_to_user(a0, &req, sizeof(req)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            case SYSCALL64_MM_OPEN_SECTION: {
                char name_k[MM65_SECTION_NAME_LEN];
                if (a0 == 0ULL || a1 == 0ULL || !copy_user_cstr64(a0, name_k, sizeof(name_k))) return STATUS_ACCESS_VIOLATION;
                uint64_t h = 0ULL;
                NTSTATUS st = Mm65OpenSection(name_k, &h);
                if (!NT_SUCCESS(st)) return st;
                return gui64_copy_to_user(a1, &h, sizeof(h)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            case SYSCALL64_MM_MAP_SECTION: {
                APEX_MM_SECTION_MAP_REQ req;
                if (a0 == 0ULL || !gui64_copy_from_user(a0, &req, sizeof(req))) return STATUS_ACCESS_VIOLATION;
                uint64_t cur_cr3 = 0ULL;
                __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
                NTSTATUS st = Mm65MapViewOfSection(cur_cr3 & ~0xFFFULL, &req);
                if (!NT_SUCCESS(st)) return st;
                return gui64_copy_to_user(a0, &req, sizeof(req)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            case SYSCALL64_MM_UNMAP_SECTION: {
                uint64_t cur_cr3 = 0ULL;
                __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
                return Mm65UnmapViewOfSection(cur_cr3 & ~0xFFFULL, a0);
            }
            case SYSCALL64_MM_CLOSE_SECTION:
                return Mm65CloseSection(a0);
            case SYSCALL64_MM_QUERY_STATS: {
                if (a0 == 0ULL) return STATUS_INVALID_PARAMETER;
                uint64_t cur_cr3 = 0ULL;
                __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
                APEX_MM_PFN_STATS st_out;
                Mm65GetStats(cur_cr3 & ~0xFFFULL, &st_out);
                return gui64_copy_to_user(a0, &st_out, sizeof(st_out)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
            default:
                return STATUS_INVALID_SYSTEM_SERVICE;
        }
    }

    /* Primary SSDT Table 0 (Executive) */
    switch (ordinal & 0x0FFFULL) {
        case SYSCALL64_DISPLAY_STRING: {
            char kbuf[256];
            if (!copy_user_cstr64(a0, kbuf, sizeof(kbuf))) {
                return STATUS_ACCESS_VIOLATION;
            }
            Hal64Puts(kbuf);
            return STATUS_SUCCESS;
        }

        case SYSCALL64_WRITE_CONSOLE: {
            if (a1 == 0) {
                if (a2 != 0ULL) {
                    volatile NTSTATUS zst = STATUS_SUCCESS;
                    APEX_TRY {
                        ProbeForWrite((void *)(uintptr_t)a2, sizeof(uint32_t), 4U);
                        *(uint32_t *)(uintptr_t)a2 = 0U;
                    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                        zst = ApexGetExceptionCode();
                    } APEX_END;
                    return zst;
                }
                return STATUS_SUCCESS;
            }
            if (a0 == 0 || a0 >= MM_USER_PROBE_ADDRESS64 || a1 > sizeof(g_ConsoleCopyBuf64)) {
                return STATUS_INVALID_PARAMETER;
            }
            if (a1 > MM_USER_PROBE_ADDRESS64 - a0) {
                return STATUS_ACCESS_VIOLATION;
            }
            int32_t redir_pipe = -1;
            if (g_InUser64) {
                uint32_t cp = ps64_current_proc_idx();
                if (g_UserProcs64[cp].InUse) {
                    redir_pipe = (a3 != 0ULL) ? g_UserProcs64[cp].StdErrPipe : g_UserProcs64[cp].StdOutPipe;
                }
            }
            if (redir_pipe >= 0 && (uint32_t)redir_pipe < APEX64_MAX_PIPES) {
                return (int64_t)ps64_pipe_write_user((uint32_t)redir_pipe, a0, a1, a2, frame);
            }
            /* Single-capture copy into kernel-owned buffer before emitting any output */
            volatile NTSTATUS st = STATUS_SUCCESS;
            APEX_TRY {
                if (a2 != 0ULL) {
                    ProbeForWrite((void *)(uintptr_t)a2, sizeof(uint32_t), 4U);
                }
                const char *src = (const char *)(uintptr_t)a0;
                ProbeForRead(src, (SIZE_T)a1, 1U);
                for (SIZE_T i = 0; i < (SIZE_T)a1; ++i) {
                    g_ConsoleCopyBuf64[i] = src[i];
                }
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(st)) return st;

            for (SIZE_T i = 0; i < (SIZE_T)a1; ++i) {
                Hal64PutChar(g_ConsoleCopyBuf64[i]);
            }
            if (a2 != 0ULL) {
                APEX_TRY {
                    *(uint32_t *)(uintptr_t)a2 = (uint32_t)a1;
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    st = ApexGetExceptionCode();
                } APEX_END;
            }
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

        case SYSCALL64_ALLOC_VM: {
            if (a0 < 0x10000ULL || a0 >= MM_USER_PROBE_ADDRESS64 ||
                a1 == 0 || a1 > (16ULL * 1024ULL * 1024ULL)) {
                return STATUS_INVALID_PARAMETER;
            }
            if (a1 > MM_USER_PROBE_ADDRESS64 - a0) {
                return STATUS_INVALID_PARAMETER;
            }
            uint64_t aligned_start = a0 & ~(PAGE_SIZE - 1ULL);
            uint64_t aligned_end   = (a0 + a1 + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
            if (aligned_end <= aligned_start || aligned_end > MM_USER_PROBE_ADDRESS64) {
                return STATUS_INVALID_PARAMETER;
            }
            return Mm64AllocUserRegion(a0, (SIZE_T)a1, PAGE64_USER | PAGE64_RW | PAGE64_NX);
        }

        case SYSCALL64_PROTECT_VM: {
            if (a0 < 0x10000ULL || a0 >= MM_USER_PROBE_ADDRESS64 ||
                a1 == 0 || a1 > (16ULL * 1024ULL * 1024ULL) ||
                a1 > MM_USER_PROBE_ADDRESS64 - a0) {
                return STATUS_INVALID_PARAMETER;
            }
            return Mm64ProtectUserRegion(a0, (SIZE_T)a1, a2);
        }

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

        case SYSCALL64_LIST_DIRECTORY: {
            char dir_k[128];
            if (!copy_user_cstr64(a0, dir_k, sizeof(dir_k))) return STATUS_ACCESS_VIOLATION;
            return Fat32ListDirectory(dir_k);
        }

        case SYSCALL64_READ_FILE_TEXT: {
            char path_k[128];
            if (!copy_user_cstr64(a0, path_k, sizeof(path_k))) return STATUS_ACCESS_VIOLATION;
            if (a1 == 0 || a2 == 0 || a2 > (4ULL * 1024ULL * 1024ULL)) return STATUS_INVALID_PARAMETER;
            uint8_t *buf = NULL;
            SIZE_T   sz  = 0;
            NTSTATUS st = Fat32ReadWholeFile(path_k, &buf, &sz);
            if (!NT_SUCCESS(st)) return st;
            /* a2 is total destination capacity in bytes (including NUL terminator) */
            SIZE_T copy_len = (sz < (a2 - 1U)) ? sz : (a2 - 1U);
            volatile NTSTATUS copy_st = (NTSTATUS)copy_len;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a1, a2, 1U);
                char *dst = (char *)(uintptr_t)a1;
                for (SIZE_T i = 0; i < copy_len; ++i) dst[i] = (char)buf[i];
                dst[copy_len] = '\0';
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                copy_st = ApexGetExceptionCode();
            } APEX_END;
            ExFreePoolWithTag(buf, FAT_POOL_TAG);
            return copy_st;
        }

        case SYSCALL64_QUERY_REG_VALUE: {
            char key_k[128], val_k[64];
            if (!copy_user_cstr64(a0, key_k, sizeof(key_k)) ||
                !copy_user_cstr64(a1, val_k, sizeof(val_k))) {
                return STATUS_ACCESS_VIOLATION;
            }
            volatile NTSTATUS st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint64_t), 8U);
                uint64_t user_cap = *(uint64_t *)(uintptr_t)a3;
                if (user_cap == 0 || user_cap > 4096ULL) {
                    st = STATUS_INVALID_PARAMETER;
                } else {
                    ProbeForWrite((void *)(uintptr_t)a2, (SIZE_T)user_cap, 1U);
                    ULONG type = 0;
                    ULONG len32 = (ULONG)user_cap;
                    st = CmQueryValue(key_k, val_k, &type, (PVOID)(uintptr_t)a2, &len32);
                    *(uint64_t *)(uintptr_t)a3 = (uint64_t)len32;
                }
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                st = ApexGetExceptionCode();
            } APEX_END;
            return st;
        }

        case SYSCALL64_FREE_VM: {
            if (a0 < 0x10000ULL || a0 >= MM_USER_PROBE_ADDRESS64 ||
                (a0 & (PAGE_SIZE - 1ULL)) != 0 ||
                a1 == 0 || a1 > (16ULL * 1024ULL * 1024ULL) ||
                a1 > MM_USER_PROBE_ADDRESS64 - a0) {
                return STATUS_INVALID_PARAMETER;
            }
            if (Mm64QueryPteFlags(a0) == 0ULL) {
                return STATUS_INVALID_PARAMETER;
            }
            Mm64FreeUserRegion(a0, (SIZE_T)a1);
            return STATUS_SUCCESS;
        }

        case SYSCALL64_QUERY_VM_PROT: {
            if (a0 < 0x10000ULL || a0 >= MM_USER_PROBE_ADDRESS64 || a1 == 0) {
                return STATUS_INVALID_PARAMETER;
            }
            uint64_t pte = Mm64QueryPteFlags(a0);
            if (pte == 0ULL) return STATUS_INVALID_PARAMETER;
            volatile NTSTATUS st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a1, sizeof(uint64_t), 8U);
                *(uint64_t *)(uintptr_t)a1 = pte;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                st = ApexGetExceptionCode();
            } APEX_END;
            return st;
        }

        case SYSCALL64_ALLOC_VM_EX: {
            if (a3 == 0 || a1 == 0 || a1 > (16ULL * 1024ULL * 1024ULL)) {
                return STATUS_INVALID_PARAMETER;
            }
            uint64_t base = 0;
            NTSTATUS st = Mm64AllocUserRegionAuto(a0, (SIZE_T)a1, a2, &base);
            if (!NT_SUCCESS(st)) return st;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint64_t), 8U);
                *(uint64_t *)(uintptr_t)a3 = base;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) {
                Mm64FreeUserRegion(base, (SIZE_T)a1);
                return cp_st;
            }
            return STATUS_SUCCESS;
        }

        case SYSCALL64_LDR_LOAD_DLL: {
            uint32_t ldr_pidx = ps64_current_proc_idx();
            ps64_sync_ldr_for_proc(ldr_pidx);
            Pe64SetSearchDirectory(g_UserProcs64[ldr_pidx].SearchDir);
            char dll_k[260];
            if (!copy_user_cstr64(a0, dll_k, sizeof(dll_k)) || a1 == 0) {
                return STATUS_INVALID_PARAMETER;
            }
            APEX_LDR64_LOAD_INFO info;
            info.ImageBase = 0; info.EntryPoint = 0; info.SizeOfImage = 0; info.NeedsDllMain = 0;
            NTSTATUS st;
            if (a2 == 1ULL) {
                PCSTR resolved = LdrResolveApiSet(dll_k);
                PAPEX_LDR_MODULE existing = LdrFindModuleByName(resolved);
                if (!existing) return STATUS_DLL_NOT_FOUND;
                info.ImageBase   = (uint64_t)existing->ImageBase;
                info.EntryPoint  = (uint64_t)existing->EntryPoint;
                info.SizeOfImage = existing->SizeOfImage;
                info.NeedsDllMain = 0U;
                st = STATUS_SUCCESS;
            } else {
                st = Pe64DynamicLoadDll(dll_k, &info);
            }
            if (st == STATUS_PENDING || !NT_SUCCESS(st)) return st;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a1, sizeof(APEX_LDR64_LOAD_INFO), 8U);
                *(APEX_LDR64_LOAD_INFO *)(uintptr_t)a1 = info;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) {
                if (info.NeedsDllMain) {
                    Pe64DynamicFinishLoadDll(info.ImageBase, FALSE);
                }
                return cp_st;
            }
            return STATUS_SUCCESS;
        }

        case SYSCALL64_LDR_FINISH_LOAD: {
            ps64_sync_ldr_for_proc(ps64_current_proc_idx());
            return Pe64DynamicFinishLoadDll(a0, (a1 != 0) ? TRUE : FALSE);
        }

        case SYSCALL64_LDR_GET_PROC: {
            ps64_sync_ldr_for_proc(ps64_current_proc_idx());
            if (a0 == 0 || a1 == 0 || a2 == 0) return STATUS_INVALID_PARAMETER;
            uint64_t va = 0;
            NTSTATUS st;
            if ((a1 >> 16) == 0ULL) {
                st = Pe64DynamicGetProcAddress(a0, TRUE, (uint16_t)(a1 & 0xFFFFU), NULL, &va);
            } else {
                char fn_k[128];
                if (!copy_user_cstr64(a1, fn_k, sizeof(fn_k))) return STATUS_ACCESS_VIOLATION;
                st = Pe64DynamicGetProcAddress(a0, FALSE, 0, fn_k, &va);
            }
            if (!NT_SUCCESS(st)) return st;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a2, sizeof(uint64_t), 8U);
                *(uint64_t *)(uintptr_t)a2 = va;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            return cp_st;
        }

        case SYSCALL64_LDR_UNLOAD_DLL: {
            ps64_sync_ldr_for_proc(ps64_current_proc_idx());
            if (a0 == 0) return STATUS_INVALID_HANDLE;
            if (a2 != 0) {
                return Pe64DynamicUnloadDll(a0, TRUE, NULL);
            }
            if (a1 == 0) return STATUS_INVALID_PARAMETER;
            uint64_t ep = 0;
            NTSTATUS st = Pe64DynamicUnloadDll(a0, FALSE, &ep);
            if (!NT_SUCCESS(st)) return st;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a1, sizeof(uint64_t), 8U);
                *(uint64_t *)(uintptr_t)a1 = ep;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            return cp_st;
        }

        case SYSCALL64_OPEN_FILE: {
            char user_path[128];
            char norm_path[128];
            if (a0 == 0ULL || a3 == 0ULL) {
                return STATUS_INVALID_PARAMETER;
            }
            if (!copy_user_cstr64(a0, user_path, sizeof(user_path))) {
                return STATUS_ACCESS_VIOLATION;
            }
            if (user_path[0] == '\0') {
                return STATUS_INVALID_PARAMETER;
            }
            BOOLEAN has_gen_wr  = ((a1 & (0x40000000ULL | 0x00000002ULL)) != 0ULL) ? TRUE : FALSE;
            BOOLEAN has_append  = ((a1 & 0x00000004ULL) != 0ULL) ? TRUE : FALSE;
            BOOLEAN want_write  = (has_gen_wr || has_append) ? TRUE : FALSE;
            BOOLEAN append_only = (has_append && !has_gen_wr) ? TRUE : FALSE;
            if (!want_write) {
                if (a2 != 3ULL && a2 != 4ULL) {
                    return (NTSTATUS)0xC00000BBL; /* STATUS_NOT_SUPPORTED */
                }
            } else {
                if (a2 < 1ULL || a2 > 5ULL) {
                    return (NTSTATUS)0xC00000BBL; /* STATUS_NOT_SUPPORTED */
                }
            }
            uint32_t cur_p = ps64_current_proc_idx();
            PS64_USER_PROCESS *cur_pr = &g_UserProcs64[cur_p];
            BOOLEAN is_cdrom = is_cdrom_path64(user_path, norm_path, sizeof(norm_path));
            if (!is_cdrom && !normalize_fat32_path64_cwd(user_path, cur_pr->Cwd, norm_path, sizeof(norm_path))) {
                return (NTSTATUS)0xC000003AL; /* STATUS_OBJECT_PATH_NOT_FOUND */
            }
            if (norm_path[0] == '\\' && norm_path[1] == '\0') {
                return STATUS_ACCESS_DENIED;
            }
            APEX64_FILE_SLOT *fslots = cur_pr->FileHandles;
            ULONG slot = APEX64_MAX_FILE_HANDLES;
            for (ULONG i = 0; i < APEX64_MAX_FILE_HANDLES; ++i) {
                if (!fslots[i].InUse) { slot = i; break; }
            }
            if (slot == APEX64_MAX_FILE_HANDLES) return STATUS_NO_MEMORY;

            uint8_t *buf = NULL;
            SIZE_T   sz  = 0;
            BOOLEAN  is_stream = FALSE;
            FAT32_READ_HANDLE stream_rh;
            stream_rh.FirstCluster = 0U; stream_rh.FileSize = 0U;
            stream_rh.CurCluster = 0U; stream_rh.CurClusterIndex = 0U; stream_rh.ClusterBytes = 0U;
            NTSTATUS ok_status = STATUS_SUCCESS;
            if (is_cdrom) {
                if (want_write) return STATUS_ACCESS_DENIED;
                NTSTATUS fst = Iso9660ReadWholeFile(norm_path, &buf, &sz);
                if (!NT_SUCCESS(fst)) {
                    if (fst == STATUS_FILE_IS_A_DIRECTORY) return STATUS_ACCESS_DENIED;
                    if (fst == (NTSTATUS)0xC000003AL) return fst;
                    return STATUS_OBJECT_NAME_NOT_FOUND;
                }
            } else if (!want_write) {
                NTSTATUS fst = Fat32OpenReadFile(norm_path, &stream_rh);
                if (!NT_SUCCESS(fst)) {
                    if (fst == STATUS_FILE_IS_A_DIRECTORY) return STATUS_ACCESS_DENIED;
                    if (fst == (NTSTATUS)0xC000003AL) return fst;
                    return STATUS_OBJECT_NAME_NOT_FOUND;
                }
                is_stream = TRUE;
                sz = (SIZE_T)stream_rh.FileSize;
            } else if (a2 == 3ULL) {
                NTSTATUS fst = Fat32ReadWholeFile(norm_path, &buf, &sz);
                if (!NT_SUCCESS(fst)) {
                    if (fst == STATUS_FILE_IS_A_DIRECTORY) return STATUS_ACCESS_DENIED;
                    if (fst == (NTSTATUS)0xC000003AL) return fst;
                    return STATUS_OBJECT_NAME_NOT_FOUND;
                }
            } else if (a2 == 4ULL) {
                NTSTATUS fst = Fat32ReadWholeFile(norm_path, &buf, &sz);
                if (NT_SUCCESS(fst)) {
                    ok_status = STATUS_OBJECT_NAME_EXISTS;
                } else if (fst == STATUS_FILE_IS_A_DIRECTORY) {
                    return STATUS_ACCESS_DENIED;
                } else if (fst == (NTSTATUS)0xC000003AL) {
                    return fst;
                } else {
                    NTSTATUS wst = Fat32WriteWholeFile(norm_path, NULL, 0U, 1U);
                    if (!NT_SUCCESS(wst)) return wst;
                    buf = NULL;
                    sz  = 0U;
                }
            } else {
                BOOLEAN existed = FALSE;
                if (a2 == 2ULL) {
                    ULONG prev_attr = 0U;
                    if (NT_SUCCESS(Fat32GetAttributes(norm_path, &prev_attr, NULL))) {
                        if (prev_attr & FAT32_ATTR_DIRECTORY) return STATUS_ACCESS_DENIED;
                        existed = TRUE;
                    }
                }
                NTSTATUS wst = Fat32WriteWholeFile(norm_path, NULL, 0U, (ULONG)a2);
                if (!NT_SUCCESS(wst)) return wst;
                if (existed) ok_status = STATUS_OBJECT_NAME_EXISTS;
                buf = NULL;
                sz  = 0U;
            }

            uint64_t handle = APEX64_FILE_HANDLE_BASE + (uint64_t)slot;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint64_t), 8U);
                *(uint64_t *)(uintptr_t)a3 = handle;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) {
                if (buf) ExFreePoolWithTag(buf, FAT_POOL_TAG);
                return cp_st;
            }
            fslots[slot].InUse        = TRUE;
            fslots[slot].Writable     = want_write;
            fslots[slot].AppendOnly   = append_only;
            fslots[slot].IsStream     = is_stream;
            fslots[slot].StreamHandle = stream_rh;
            fslots[slot].Buffer       = buf;
            fslots[slot].Size         = sz;
            fslots[slot].Offset       = append_only ? sz : 0U;
            SIZE_T pi = 0;
            while (norm_path[pi] && pi + 1U < sizeof(fslots[slot].NormPath)) {
                fslots[slot].NormPath[pi] = norm_path[pi];
                pi++;
            }
            fslots[slot].NormPath[pi] = '\0';
            return ok_status;
        }

        case SYSCALL64_READ_FILE: {
            uint32_t cur_pidx = ps64_current_proc_idx();
            PS64_USER_PROCESS *cur_pr = &g_UserProcs64[cur_pidx];
            int32_t read_pipe_idx = -1;
            if (a0 == 0xFFFFFFF6ULL || a0 == 0ULL) {
                if (a3 == 0 || (a2 > 0 && a1 == 0) || a2 > (4ULL * 1024ULL * 1024ULL)) {
                    return STATUS_INVALID_PARAMETER;
                }
                if (cur_pr->StdInPipe < 0) {
                    volatile NTSTATUS zst = STATUS_SUCCESS;
                    APEX_TRY {
                        ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint32_t), 4U);
                        *(uint32_t *)(uintptr_t)a3 = 0U;
                    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                        zst = ApexGetExceptionCode();
                    } APEX_END;
                    return zst;
                }
                read_pipe_idx = cur_pr->StdInPipe;
            } else if (a0 >= APEX64_PIPE_RD_BASE && a0 < APEX64_PIPE_RD_BASE + APEX64_MAX_PIPES) {
                read_pipe_idx = (int32_t)(a0 - APEX64_PIPE_RD_BASE);
            }
            if (read_pipe_idx >= 0) {
                uint32_t pi = (uint32_t)read_pipe_idx;
                if (pi >= APEX64_MAX_PIPES || (cur_pr->PipeRdMask & (1U << pi)) == 0U) {
                    return STATUS_INVALID_HANDLE;
                }
                if (a3 == 0 || (a2 > 0 && a1 == 0) || a2 > (4ULL * 1024ULL * 1024ULL)) {
                    return STATUS_INVALID_PARAMETER;
                }
                if (a2 == 0ULL) {
                    volatile NTSTATUS zst = STATUS_SUCCESS;
                    APEX_TRY {
                        ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint32_t), 4U);
                        *(uint32_t *)(uintptr_t)a3 = 0U;
                    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                        zst = ApexGetExceptionCode();
                    } APEX_END;
                    return zst;
                }
                BOOLEAN can_restart = ps64_can_restart_syscall(frame);
                KLOCK_STATE64 pls;
                Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
                APEX64_PIPE *pipe = &g_Pipes64[pi];
                if (!pipe->InUse) {
                    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                    return STATUS_INVALID_HANDLE;
                }
                if (pipe->Count == 0U) {
                    if (pipe->Writers == 0U) {
                        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                        APEX_TRY {
                            ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint32_t), 4U);
                            *(uint32_t *)(uintptr_t)a3 = 0U;
                        } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                        } APEX_END;
                        return STATUS_PIPE_BROKEN;
                    }
                    pipe->BlockReadCount++;
                    g_TotalPipeBlkRd64++;
                    return (int64_t)ps64_block_on_pipe_locked(&pls, pi, THR64_BLOCKED_PIPE_RD, frame, can_restart);
                }
                uint32_t to_read = (a2 < (uint64_t)pipe->Count) ? (uint32_t)a2 : pipe->Count;
                if (to_read > APEX64_PIPE_BUF_SIZE) to_read = APEX64_PIPE_BUF_SIZE;
                for (uint32_t i = 0; i < to_read; ++i) {
                    g_PipeCopyBuf64[i] = pipe->Buf[(pipe->Head + i) % APEX64_PIPE_BUF_SIZE];
                }
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);

                volatile NTSTATUS cp_st = STATUS_SUCCESS;
                APEX_TRY {
                    ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint32_t), 4U);
                    ProbeForWrite((void *)(uintptr_t)a1, to_read, 1U);
                    uint8_t *dst = (uint8_t *)(uintptr_t)a1;
                    for (uint32_t i = 0; i < to_read; ++i) dst[i] = g_PipeCopyBuf64[i];
                    *(uint32_t *)(uintptr_t)a3 = to_read;
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    cp_st = ApexGetExceptionCode();
                } APEX_END;
                if (!NT_SUCCESS(cp_st)) return cp_st;

                Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
                if (pipe->InUse && pipe->Count >= to_read) {
                    pipe->Head   = (pipe->Head + to_read) % APEX64_PIPE_BUF_SIZE;
                    pipe->Count -= to_read;
                    ps64_wake_pipe_waiters_under_pipelock(pi, FALSE, TRUE);
                }
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                return STATUS_SUCCESS;
            }
            if (a0 < APEX64_FILE_HANDLE_BASE || a0 >= APEX64_FILE_HANDLE_BASE + APEX64_MAX_FILE_HANDLES) {
                return STATUS_INVALID_HANDLE;
            }
            ULONG slot = (ULONG)(a0 - APEX64_FILE_HANDLE_BASE);
            APEX64_FILE_SLOT *fslots = cur_pr->FileHandles;
            if (!fslots[slot].InUse) return STATUS_INVALID_HANDLE;
            if (a3 == 0 || (a2 > 0 && a1 == 0) || a2 > (4ULL * 1024ULL * 1024ULL)) {
                return STATUS_INVALID_PARAMETER;
            }
            SIZE_T avail = (fslots[slot].Offset < fslots[slot].Size)
                         ? (fslots[slot].Size - fslots[slot].Offset)
                         : 0U;
            SIZE_T to_copy = ((SIZE_T)a2 < avail) ? (SIZE_T)a2 : avail;
            if (fslots[slot].IsStream) {
                volatile NTSTATUS cp_st = STATUS_SUCCESS;
                APEX_TRY {
                    ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint32_t), 4U);
                    if (to_copy > 0) ProbeForWrite((void *)(uintptr_t)a1, to_copy, 1U);
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    cp_st = ApexGetExceptionCode();
                } APEX_END;
                if (!NT_SUCCESS(cp_st)) return cp_st;
                SIZE_T done = 0U;
                uint8_t ktmp[2048];
                while (done < to_copy) {
                    ULONG chunk = (to_copy - done > sizeof(ktmp)) ? (ULONG)sizeof(ktmp) : (ULONG)(to_copy - done);
                    ULONG got_r = 0U;
                    NTSTATUS rst = Fat32ReadFileRange(&fslots[slot].StreamHandle,
                                                      (ULONG)(fslots[slot].Offset + done),
                                                      ktmp, chunk, &got_r);
                    if (!NT_SUCCESS(rst)) return rst;
                    if (got_r == 0U) break;
                    APEX_TRY {
                        uint8_t *dst = (uint8_t *)(uintptr_t)a1 + done;
                        for (ULONG i = 0U; i < got_r; ++i) dst[i] = ktmp[i];
                    } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                        cp_st = ApexGetExceptionCode();
                    } APEX_END;
                    if (!NT_SUCCESS(cp_st)) return cp_st;
                    done += (SIZE_T)got_r;
                }
                APEX_TRY {
                    *(uint32_t *)(uintptr_t)a3 = (uint32_t)done;
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    cp_st = ApexGetExceptionCode();
                } APEX_END;
                if (!NT_SUCCESS(cp_st)) return cp_st;
                fslots[slot].Offset += done;
                return STATUS_SUCCESS;
            }
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint32_t), 4U);
                if (to_copy > 0) {
                    ProbeForWrite((void *)(uintptr_t)a1, to_copy, 1U);
                    uint8_t *dst = (uint8_t *)(uintptr_t)a1;
                    const uint8_t *src = fslots[slot].Buffer + fslots[slot].Offset;
                    for (SIZE_T i = 0; i < to_copy; ++i) dst[i] = src[i];
                }
                *(uint32_t *)(uintptr_t)a3 = (uint32_t)to_copy;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) return cp_st;
            fslots[slot].Offset += to_copy;
            return STATUS_SUCCESS;
        }

        case SYSCALL64_CLOSE_HANDLE: {
            uint32_t cur_pidx = ps64_current_proc_idx();
            PS64_USER_PROCESS *cur_pr = &g_UserProcs64[cur_pidx];
            if (a0 >= APEX64_PIPE_RD_BASE && a0 < APEX64_PIPE_RD_BASE + APEX64_MAX_PIPES) {
                uint32_t pi = (uint32_t)(a0 - APEX64_PIPE_RD_BASE);
                uint32_t bit = (1U << pi);
                KLOCK_STATE64 pls;
                Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
                if ((cur_pr->PipeRdMask & bit) == 0U) {
                    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                    return STATUS_INVALID_HANDLE;
                }
                cur_pr->PipeRdMask &= ~bit;
                cur_pr->NonInheritRdMask &= ~bit;
                if (cur_pr->StdInPipe == (int32_t)pi) cur_pr->StdInPipe = -1;
                if (g_Pipes64[pi].Readers > 0U) g_Pipes64[pi].Readers--;
                if (g_Pipes64[pi].Readers == 0U) {
                    ps64_wake_pipe_waiters_under_pipelock(pi, FALSE, TRUE);
                }
                if (g_Pipes64[pi].Readers == 0U && g_Pipes64[pi].Writers == 0U) {
                    g_Pipes64[pi].InUse = FALSE;
                    g_Pipes64[pi].Head  = 0U;
                    g_Pipes64[pi].Tail  = 0U;
                    g_Pipes64[pi].Count = 0U;
                }
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                return STATUS_SUCCESS;
            }
            if (a0 >= APEX64_PIPE_WR_BASE && a0 < APEX64_PIPE_WR_BASE + APEX64_MAX_PIPES) {
                uint32_t pi = (uint32_t)(a0 - APEX64_PIPE_WR_BASE);
                uint32_t bit = (1U << pi);
                KLOCK_STATE64 pls;
                Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
                if ((cur_pr->PipeWrMask & bit) == 0U) {
                    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                    return STATUS_INVALID_HANDLE;
                }
                cur_pr->PipeWrMask &= ~bit;
                cur_pr->NonInheritWrMask &= ~bit;
                if (cur_pr->StdOutPipe == (int32_t)pi) cur_pr->StdOutPipe = -1;
                if (cur_pr->StdErrPipe == (int32_t)pi) cur_pr->StdErrPipe = -1;
                if (g_Pipes64[pi].Writers > 0U) g_Pipes64[pi].Writers--;
                if (g_Pipes64[pi].Writers == 0U) {
                    ps64_wake_pipe_waiters_under_pipelock(pi, TRUE, FALSE);
                }
                if (g_Pipes64[pi].Readers == 0U && g_Pipes64[pi].Writers == 0U) {
                    g_Pipes64[pi].InUse = FALSE;
                    g_Pipes64[pi].Head  = 0U;
                    g_Pipes64[pi].Tail  = 0U;
                    g_Pipes64[pi].Count = 0U;
                }
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                return STATUS_SUCCESS;
            }
            if (a0 >= APEX64_SYNC_HANDLE_BASE && a0 < APEX64_SYNC_HANDLE_BASE + APEX64_MAX_SYNC_OBJS) {
                uint32_t si = (uint32_t)(a0 - APEX64_SYNC_HANDLE_BASE);
                uint32_t bit = (1U << si);
                KLOCK_STATE64 ls;
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                if ((cur_pr->SyncHandleMask & bit) == 0U || !g_SyncObjs64[si].InUse ||
                    g_SyncObjs64[si].OwnerProcIdx != cur_pidx) {
                    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                    return STATUS_INVALID_HANDLE;
                }
                cur_pr->SyncHandleMask &= ~bit;
                ps64_fail_waiters_on_handle_locked(cur_pidx, a0);
                g_SyncObjs64[si].InUse             = FALSE;
                g_SyncObjs64[si].ManualReset       = FALSE;
                g_SyncObjs64[si].Signaled          = FALSE;
                g_SyncObjs64[si].Abandoned         = FALSE;
                g_SyncObjs64[si].Type              = 0U;
                g_SyncObjs64[si].OwnerProcIdx      = 0U;
                g_SyncObjs64[si].MutexOwnerProcIdx = 0U;
                g_SyncObjs64[si].Recursion         = 0U;
                g_SyncObjs64[si].MutexOwnerTid     = 0ULL;
                g_SyncObjs64[si].Count             = 0;
                g_SyncObjs64[si].MaxCount          = 0;
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return STATUS_SUCCESS;
            }
            if (a0 >= APEX64_CHILD_PROC_BASE + 1ULL && a0 < APEX64_CHILD_PROC_BASE + MAX_USER_PROCS64) {
                uint32_t cidx = (uint32_t)(a0 - APEX64_CHILD_PROC_BASE);
                if (cidx == cur_pidx) return STATUS_INVALID_HANDLE;
                uint64_t cr3_to_free = 0ULL;
                KLOCK_STATE64 ls;
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                if (!g_UserProcs64[cidx].InUse || !g_UserProcs64[cidx].ProcHandleOpen) {
                    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                    return STATUS_INVALID_HANDLE;
                }
                g_UserProcs64[cidx].ProcHandleOpen = FALSE;
                ps64_fail_waiters_on_handle_locked(cur_pidx, a0);
                ps64_try_reap_child_locked(cidx, &cr3_to_free);
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                if (cr3_to_free != 0ULL) Mm64DestroyAddressSpace(cr3_to_free);
                return STATUS_SUCCESS;
            }
            if (a0 >= APEX64_CHILD_THREAD_BASE + 1ULL && a0 < APEX64_CHILD_THREAD_BASE + MAX_USER_PROCS64) {
                uint32_t cidx = (uint32_t)(a0 - APEX64_CHILD_THREAD_BASE);
                if (cidx == cur_pidx) return STATUS_INVALID_HANDLE;
                uint64_t cr3_to_free = 0ULL;
                KLOCK_STATE64 ls;
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                if (!g_UserProcs64[cidx].InUse || !g_UserProcs64[cidx].ThreadHandleOpen) {
                    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                    return STATUS_INVALID_HANDLE;
                }
                g_UserProcs64[cidx].ThreadHandleOpen = FALSE;
                ps64_fail_waiters_on_handle_locked(cur_pidx, a0);
                ps64_try_reap_child_locked(cidx, &cr3_to_free);
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                if (cr3_to_free != 0ULL) Mm64DestroyAddressSpace(cr3_to_free);
                return STATUS_SUCCESS;
            }
            if (a0 >= 0x2001ULL && a0 < (0x2000ULL + MAX_USER_THREADS64)) {
                uint32_t slot = (uint32_t)(a0 - 0x2000ULL);
                uint32_t bit  = (1U << slot);
                uint64_t s_base = 0ULL, s_size = 0ULL, t_va = 0ULL;
                KLOCK_STATE64 ls;
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                if ((cur_pr->WorkerThrHandleMask & bit) == 0U) {
                    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                    return STATUS_INVALID_HANDLE;
                }
                cur_pr->WorkerThrHandleMask &= ~bit;
                ps64_fail_waiters_on_handle_locked(cur_pidx, a0);
                if (g_UserThreads64[slot].Active && g_UserThreads64[slot].Exited &&
                    g_UserThreads64[slot].ProcIdx == cur_pidx) {
                    s_base = g_UserThreads64[slot].StackBase;
                    s_size = g_UserThreads64[slot].StackSize;
                    t_va   = g_UserThreads64[slot].TebVa;
                    g_UserThreads64[slot].Active    = FALSE;
                    g_UserThreads64[slot].Exited    = FALSE;
                    g_UserThreads64[slot].ProcIdx   = 0U;
                    g_UserThreads64[slot].Cr3Phys   = 0ULL;
                    g_UserThreads64[slot].StackBase = 0ULL;
                    g_UserThreads64[slot].StackSize = 0ULL;
                    g_UserThreads64[slot].TebVa     = 0ULL;
                    ps64_clear_thread_wait(&g_UserThreads64[slot]);
                    ps64_refresh_preempt_flag_locked();
                }
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                if (s_base != 0ULL && s_size > 0ULL) { (void)Mm65UnregisterGuardStack(cur_pr->Cr3Phys, s_base); Mm64FreeUserRegion(s_base, s_size); }
                if (t_va != 0ULL) Mm64FreeUserRegion(t_va, PAGE_SIZE);
                return STATUS_SUCCESS;
            }
            if (a0 < APEX64_FILE_HANDLE_BASE || a0 >= APEX64_FILE_HANDLE_BASE + APEX64_MAX_FILE_HANDLES) {
                return STATUS_INVALID_HANDLE;
            }
            ULONG slot = (ULONG)(a0 - APEX64_FILE_HANDLE_BASE);
            APEX64_FILE_SLOT *fslots = cur_pr->FileHandles;
            if (!fslots[slot].InUse) return STATUS_INVALID_HANDLE;
            if (fslots[slot].Buffer) {
                ExFreePoolWithTag(fslots[slot].Buffer, FAT_POOL_TAG);
            }
            fslots[slot].InUse       = FALSE;
            fslots[slot].Writable    = FALSE;
            fslots[slot].AppendOnly  = FALSE;
            fslots[slot].Buffer      = NULL;
            fslots[slot].Size        = 0;
            fslots[slot].Offset      = 0;
            fslots[slot].NormPath[0] = '\0';
            return STATUS_SUCCESS;
        }

        case SYSCALL64_WRITE_FILE: {
            uint32_t cur_pidx = ps64_current_proc_idx();
            PS64_USER_PROCESS *cur_pr = &g_UserProcs64[cur_pidx];
            if (a0 >= APEX64_PIPE_WR_BASE && a0 < APEX64_PIPE_WR_BASE + APEX64_MAX_PIPES) {
                uint32_t pi = (uint32_t)(a0 - APEX64_PIPE_WR_BASE);
                if ((cur_pr->PipeWrMask & (1U << pi)) == 0U) return STATUS_INVALID_HANDLE;
                if (a3 == 0 || (a2 > 0 && a1 == 0)) return STATUS_INVALID_PARAMETER;
                return (int64_t)ps64_pipe_write_user(pi, a1, a2, a3, frame);
            }
            if (a0 < APEX64_FILE_HANDLE_BASE || a0 >= APEX64_FILE_HANDLE_BASE + APEX64_MAX_FILE_HANDLES) {
                return STATUS_INVALID_HANDLE;
            }
            ULONG slot = (ULONG)(a0 - APEX64_FILE_HANDLE_BASE);
            APEX64_FILE_SLOT *fslots = cur_pr->FileHandles;
            if (!fslots[slot].InUse) return STATUS_INVALID_HANDLE;
            if (!fslots[slot].Writable) return STATUS_ACCESS_DENIED;
            if (a3 == 0 || (a2 > 0 && a1 == 0)) return STATUS_INVALID_PARAMETER;
            SIZE_T wr_off = fslots[slot].AppendOnly ? fslots[slot].Size : fslots[slot].Offset;
            if (a2 > (256ULL * 1024ULL) || wr_off + (SIZE_T)a2 > (256U * 1024U)) {
                return (NTSTATUS)0xC000007FL; /* STATUS_DISK_FULL */
            }
            fslots[slot].Offset = wr_off;
            SIZE_T write_len = (SIZE_T)a2;
            SIZE_T new_end   = fslots[slot].Offset + write_len;
            SIZE_T new_size  = (new_end > fslots[slot].Size) ? new_end : fslots[slot].Size;

            uint8_t *tmp = (uint8_t *)ExAllocatePoolWithTag(new_size > 0 ? new_size : 1U, FAT_POOL_TAG);
            if (!tmp) return STATUS_NO_MEMORY;
            for (SIZE_T i = 0; i < new_size; ++i) tmp[i] = 0U;
            if (fslots[slot].Buffer && fslots[slot].Size > 0U) {
                for (SIZE_T i = 0; i < fslots[slot].Size; ++i) {
                    tmp[i] = fslots[slot].Buffer[i];
                }
            }
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint32_t), 4U);
                if (write_len > 0U) {
                    ProbeForRead((const void *)(uintptr_t)a1, write_len, 1U);
                    const uint8_t *src = (const uint8_t *)(uintptr_t)a1;
                    for (SIZE_T i = 0; i < write_len; ++i) {
                        tmp[fslots[slot].Offset + i] = src[i];
                    }
                }
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) {
                ExFreePoolWithTag(tmp, FAT_POOL_TAG);
                return cp_st;
            }

            /* Synchronously flush to FAT32 so errors are never silently masked */
            NTSTATUS wst = Fat32WriteWholeFile(fslots[slot].NormPath, tmp, new_size, 2U);
            if (!NT_SUCCESS(wst)) {
                ExFreePoolWithTag(tmp, FAT_POOL_TAG);
                return wst;
            }
            if (fslots[slot].Buffer) {
                ExFreePoolWithTag(fslots[slot].Buffer, FAT_POOL_TAG);
            }
            fslots[slot].Buffer = tmp;
            fslots[slot].Size   = new_size;
            fslots[slot].Offset = new_end;
            APEX_TRY {
                *(uint32_t *)(uintptr_t)a3 = (uint32_t)write_len;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            return cp_st;
        }

        case SYSCALL64_FS_INJECT_FAIL: {
            Fat32InjectWriteFailure((ULONG)a0);
            return STATUS_SUCCESS;
        }

        case SYSCALL64_SEEK_FILE:
            return (int64_t)ps64_handle_seek_file(a0, a1, a2, a3);

        case SYSCALL64_FS_OP:
            return (int64_t)ps64_handle_fs_op(a0, a1, a2, a3);

        case SYSCALL64_FIND_FIRST:
            return (int64_t)ps64_handle_find_first(a0, a1, a2);

        case SYSCALL64_FIND_NEXT:
            return (int64_t)ps64_handle_find_next(a0, a1);

        case SYSCALL64_FIND_CLOSE:
            return (int64_t)ps64_handle_find_close(a0);

        case SYSCALL64_CREATE_PIPE: {
            if (a0 == 0ULL || a1 == 0ULL) return STATUS_INVALID_PARAMETER;
            BOOLEAN inherit = (a2 != 0ULL) ? TRUE : FALSE;
            (void)a3; /* Fixed deterministic APEX64_PIPE_BUF_SIZE (2048 B) */
            uint32_t cur_pidx = ps64_current_proc_idx();
            PS64_USER_PROCESS *cur_pr = &g_UserProcs64[cur_pidx];

            KLOCK_STATE64 pls;
            Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
            uint32_t pi = APEX64_MAX_PIPES;
            for (uint32_t i = 0; i < APEX64_MAX_PIPES; ++i) {
                if (!g_Pipes64[i].InUse) { pi = i; break; }
            }
            if (pi == APEX64_MAX_PIPES) {
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                return STATUS_NO_MEMORY;
            }
            g_Pipes64[pi].InUse           = TRUE;
            g_Pipes64[pi].Head            = 0U;
            g_Pipes64[pi].Tail            = 0U;
            g_Pipes64[pi].Count           = 0U;
            g_Pipes64[pi].Readers         = 1U;
            g_Pipes64[pi].Writers         = 1U;
            g_Pipes64[pi].BlockWriteCount = 0ULL;
            g_Pipes64[pi].BlockReadCount  = 0ULL;
            Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);

            uint64_t rd_h = APEX64_PIPE_RD_BASE + (uint64_t)pi;
            uint64_t wr_h = APEX64_PIPE_WR_BASE + (uint64_t)pi;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a0, sizeof(uint64_t), 8U);
                ProbeForWrite((void *)(uintptr_t)a1, sizeof(uint64_t), 8U);
                *(uint64_t *)(uintptr_t)a0 = rd_h;
                *(uint64_t *)(uintptr_t)a1 = wr_h;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) {
                Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
                g_Pipes64[pi].InUse   = FALSE;
                g_Pipes64[pi].Readers = 0U;
                g_Pipes64[pi].Writers = 0U;
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                return cp_st;
            }

            Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
            uint32_t bit = (1U << pi);
            cur_pr->PipeRdMask |= bit;
            cur_pr->PipeWrMask |= bit;
            if (inherit) {
                cur_pr->NonInheritRdMask &= ~bit;
                cur_pr->NonInheritWrMask &= ~bit;
            } else {
                cur_pr->NonInheritRdMask |= bit;
                cur_pr->NonInheritWrMask |= bit;
            }
            Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
            return STATUS_SUCCESS;
        }

        case SYSCALL64_SET_HANDLE_INFO: {
            uint32_t cur_pidx = ps64_current_proc_idx();
            PS64_USER_PROCESS *cur_pr = &g_UserProcs64[cur_pidx];
            uint32_t mask  = (uint32_t)a1;
            uint32_t flags = (uint32_t)a2;
            if (a0 >= APEX64_PIPE_RD_BASE && a0 < APEX64_PIPE_RD_BASE + APEX64_MAX_PIPES) {
                uint32_t pi = (uint32_t)(a0 - APEX64_PIPE_RD_BASE);
                uint32_t bit = (1U << pi);
                KLOCK_STATE64 pls;
                Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
                if ((cur_pr->PipeRdMask & bit) == 0U) {
                    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                    return STATUS_INVALID_HANDLE;
                }
                if (mask & APEX64_HANDLE_FLAG_INHERIT) {
                    if (flags & APEX64_HANDLE_FLAG_INHERIT) cur_pr->NonInheritRdMask &= ~bit;
                    else                                    cur_pr->NonInheritRdMask |= bit;
                }
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                return STATUS_SUCCESS;
            }
            if (a0 >= APEX64_PIPE_WR_BASE && a0 < APEX64_PIPE_WR_BASE + APEX64_MAX_PIPES) {
                uint32_t pi = (uint32_t)(a0 - APEX64_PIPE_WR_BASE);
                uint32_t bit = (1U << pi);
                KLOCK_STATE64 pls;
                Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
                if ((cur_pr->PipeWrMask & bit) == 0U) {
                    Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                    return STATUS_INVALID_HANDLE;
                }
                if (mask & APEX64_HANDLE_FLAG_INHERIT) {
                    if (flags & APEX64_HANDLE_FLAG_INHERIT) cur_pr->NonInheritWrMask &= ~bit;
                    else                                    cur_pr->NonInheritWrMask |= bit;
                }
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                return STATUS_SUCCESS;
            }
            if (a0 >= APEX64_FILE_HANDLE_BASE && a0 < APEX64_FILE_HANDLE_BASE + APEX64_MAX_FILE_HANDLES) {
                ULONG slot = (ULONG)(a0 - APEX64_FILE_HANDLE_BASE);
                if (!cur_pr->FileHandles[slot].InUse) return STATUS_INVALID_HANDLE;
                return STATUS_SUCCESS;
            }
            return STATUS_INVALID_HANDLE;
        }

        case SYSCALL64_CREATE_PROCESS: {
            if (a0 == 0ULL || a1 == 0ULL) return STATUS_INVALID_PARAMETER;
            APEX64_CREATE_PROC_REQ req;
            req.AppNamePtr      = 0ULL;
            req.CmdLinePtr      = 0ULL;
            req.InheritHandles  = 0U;
            req.StartupFlags    = 0U;
            req.StdInputHandle  = 0ULL;
            req.StdOutputHandle = 0ULL;
            req.StdErrorHandle  = 0ULL;
            req.CurrentDirPtr   = 0ULL;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForRead((const void *)(uintptr_t)a0, sizeof(APEX64_CREATE_PROC_REQ), 8U);
                req = *(const APEX64_CREATE_PROC_REQ *)(uintptr_t)a0;
                ProbeForWrite((void *)(uintptr_t)a1, sizeof(APEX64_CREATE_PROC_OUT), 8U);
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) return cp_st;

            char app_buf[128];
            char cmd_buf[256];
            app_buf[0] = '\0';
            cmd_buf[0] = '\0';
            if (req.AppNamePtr != 0ULL) {
                if (!copy_user_cstr64(req.AppNamePtr, app_buf, sizeof(app_buf))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            if (req.CmdLinePtr != 0ULL) {
                if (!copy_user_cstr64(req.CmdLinePtr, cmd_buf, sizeof(cmd_buf))) {
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            char raw_exe[128];
            if (app_buf[0] != '\0') {
                SIZE_T i = 0;
                while (app_buf[i] && i + 1U < sizeof(raw_exe)) { raw_exe[i] = app_buf[i]; i++; }
                raw_exe[i] = '\0';
            } else {
                if (!ps64_extract_first_token(cmd_buf, raw_exe, sizeof(raw_exe))) {
                    return STATUS_INVALID_PARAMETER;
                }
            }
            uint32_t parent_idx = ps64_current_proc_idx();
            PS64_USER_PROCESS *parent = &g_UserProcs64[parent_idx];
            char norm_path[128];
            if (!normalize_fat32_path64_cwd(raw_exe, parent->Cwd, norm_path, sizeof(norm_path))) {
                return (NTSTATUS)0xC000003AL;
            }
            char child_cwd[128];
            ps64_copy_cwd(child_cwd, parent->Cwd);
            if (req.CurrentDirPtr != 0ULL) {
                char raw_cwd[128];
                if (!copy_user_cstr64(req.CurrentDirPtr, raw_cwd, sizeof(raw_cwd))) {
                    return STATUS_ACCESS_VIOLATION;
                }
                if (!normalize_fat32_path64_cwd(raw_cwd, parent->Cwd, child_cwd, sizeof(child_cwd))) {
                    return (NTSTATUS)0xC000003AL;
                }
                ULONG cwd_attr = 0U;
                NTSTATUS cst = Fat32GetAttributes(child_cwd, &cwd_attr, NULL);
                if (!NT_SUCCESS(cst)) return (NTSTATUS)0xC000003AL;
                if ((cwd_attr & FAT32_ATTR_DIRECTORY) == 0U) return STATUS_NOT_A_DIRECTORY;
            }
            BOOLEAN inherit_handles = (req.InheritHandles != 0U) ? TRUE : FALSE;
            int32_t child_stdin_pipe  = -1;
            int32_t child_stdout_pipe = -1;
            int32_t child_stderr_pipe = -1;
            uint32_t inh_rd_mask = 0U;
            uint32_t inh_wr_mask = 0U;

            if (inherit_handles) {
                KLOCK_STATE64 pls;
                Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
                inh_rd_mask = parent->PipeRdMask & ~parent->NonInheritRdMask;
                inh_wr_mask = parent->PipeWrMask & ~parent->NonInheritWrMask;
                if (req.StartupFlags & APEX64_STARTF_USESTDHANDLES) {
                    uint64_t hi = req.StdInputHandle;
                    uint64_t ho = req.StdOutputHandle;
                    uint64_t he = req.StdErrorHandle;
                    if (hi >= APEX64_PIPE_RD_BASE && hi < APEX64_PIPE_RD_BASE + APEX64_MAX_PIPES) {
                        uint32_t pi_in = (uint32_t)(hi - APEX64_PIPE_RD_BASE);
                        if ((inh_rd_mask & (1U << pi_in)) == 0U || !g_Pipes64[pi_in].InUse) {
                            Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                            return STATUS_INVALID_HANDLE;
                        }
                        child_stdin_pipe = (int32_t)pi_in;
                    } else if (hi == 0xFFFFFFF6ULL) {
                        if (parent->StdInPipe >= 0 && (inh_rd_mask & (1U << (uint32_t)parent->StdInPipe))) {
                            child_stdin_pipe = parent->StdInPipe;
                        }
                    } else if (hi != 0ULL && hi != 0xFFFFFFFFFFFFFFFFULL) {
                        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                        return STATUS_INVALID_HANDLE;
                    }
                    if (ho >= APEX64_PIPE_WR_BASE && ho < APEX64_PIPE_WR_BASE + APEX64_MAX_PIPES) {
                        uint32_t po = (uint32_t)(ho - APEX64_PIPE_WR_BASE);
                        if ((inh_wr_mask & (1U << po)) == 0U || !g_Pipes64[po].InUse) {
                            Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                            return STATUS_INVALID_HANDLE;
                        }
                        child_stdout_pipe = (int32_t)po;
                    } else if (ho == 0xFFFFFFF5ULL || ho == 1ULL) {
                        if (parent->StdOutPipe >= 0 && (inh_wr_mask & (1U << (uint32_t)parent->StdOutPipe))) {
                            child_stdout_pipe = parent->StdOutPipe;
                        }
                    } else if (ho != 0ULL && ho != 0xFFFFFFFFFFFFFFFFULL) {
                        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                        return STATUS_INVALID_HANDLE;
                    }

                    if (he >= APEX64_PIPE_WR_BASE && he < APEX64_PIPE_WR_BASE + APEX64_MAX_PIPES) {
                        uint32_t pe_i = (uint32_t)(he - APEX64_PIPE_WR_BASE);
                        if ((inh_wr_mask & (1U << pe_i)) == 0U || !g_Pipes64[pe_i].InUse) {
                            Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                            return STATUS_INVALID_HANDLE;
                        }
                        child_stderr_pipe = (int32_t)pe_i;
                    } else if (he == 0xFFFFFFF4ULL || he == 2ULL) {
                        if (parent->StdErrPipe >= 0 && (inh_wr_mask & (1U << (uint32_t)parent->StdErrPipe))) {
                            child_stderr_pipe = parent->StdErrPipe;
                        }
                    } else if (he != 0ULL && he != 0xFFFFFFFFFFFFFFFFULL) {
                        Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
                        return STATUS_INVALID_HANDLE;
                    }
                }
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
            }

            /* Verify child PE exists BEFORE allocating address space or process/thread slots */
            FAT32_READ_HANDLE child_rh_probe;
            NTSTATUS fst = Fat32OpenReadFile(norm_path, &child_rh_probe);
            if (!NT_SUCCESS(fst)) {
                return STATUS_OBJECT_NAME_NOT_FOUND;
            }

            /* Reserve free child process slot (1..MAX_USER_PROCS64-1) and thread slot (1..MAX_USER_THREADS64-1) */
            KLOCK_STATE64 ls;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            uint32_t cidx = MAX_USER_PROCS64;
            for (uint32_t i = 1U; i < MAX_USER_PROCS64; ++i) {
                if (!g_UserProcs64[i].InUse) { cidx = i; break; }
            }
            uint32_t tidx = MAX_USER_THREADS64;
            for (uint32_t i = 1U; i < MAX_USER_THREADS64; ++i) {
                if (!g_UserThreads64[i].Active) { tidx = i; break; }
            }
            if (cidx == MAX_USER_PROCS64 || tidx == MAX_USER_THREADS64) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return STATUS_NO_MEMORY;
            }
            ps64_init_proc_slot(cidx);
            g_UserProcs64[cidx].InUse  = TRUE;
            g_UserProcs64[cidx].Exited = TRUE;
            g_UserThreads64[tidx].Active = TRUE;
            g_UserThreads64[tidx].Exited = TRUE;
            uint64_t child_pid = g_NextChildPid64++;
            uint64_t child_tid = 100ULL + child_pid;
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);

            uint64_t child_cr3 = Mm64CreateAddressSpace();
            if (child_cr3 == 0ULL) {
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                g_UserProcs64[cidx].InUse    = FALSE;
                g_UserProcs64[cidx].Exited   = FALSE;
                g_UserThreads64[tidx].Active = FALSE;
                g_UserThreads64[tidx].Exited = FALSE;
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return STATUS_NO_MEMORY;
            }

            uint64_t parent_cr3 = parent->Cr3Phys;
            ps64_sync_ldr_for_proc(parent_idx);
            LdrSaveModuleTable(parent->LdrModules);

            Ke64PreemptDisable();
            __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(child_cr3) : "memory");
            LdrInitialize();

            PE64_LOADED_IMAGE child_pe;
            child_pe.ImageBase   = 0ULL;
            child_pe.EntryPoint  = 0ULL;
            child_pe.SizeOfImage = 0U;
            child_pe.Subsystem   = 0U;
            Pe64SetSearchDirFromExePath(norm_path);
            {
                PCSTR cdir = Pe64GetSearchDirectory();
                SIZE_T ci = 0U;
                while (cdir && cdir[ci] && ci + 1U < sizeof(g_UserProcs64[cidx].SearchDir)) {
                    g_UserProcs64[cidx].SearchDir[ci] = cdir[ci];
                    ci++;
                }
                g_UserProcs64[cidx].SearchDir[ci] = '\0';
            }
            NTSTATUS lst = Pe64LoadImageFromFile(norm_path, &child_pe, NULL);
            Pe64SetSearchDirectory(parent->SearchDir);

            const uint64_t c_stack_top = 0x0000000000800000ULL;
            const uint64_t c_stack_sz  = 0x0000000000040000ULL; /* M49: 256 KiB isolated user stack */
            const uint64_t c_peb_va    = 0x000000007FFE0000ULL;
            const uint64_t c_teb_va    = 0x000000007FFDF000ULL;

            if (NT_SUCCESS(lst)) {
                lst = Mm64AllocUserRegion(c_stack_top - c_stack_sz, c_stack_sz, PAGE64_USER | PAGE64_RW | PAGE64_NX);
            }
            if (NT_SUCCESS(lst)) {
                lst = Mm64AllocUserRegion(c_peb_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
            }
            if (NT_SUCCESS(lst)) {
                lst = Mm64AllocUserRegion(c_teb_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
            }
            if (NT_SUCCESS(lst)) {
                PPEB64 cpeb = (PPEB64)(uintptr_t)c_peb_va;
                cpeb->BeingDebugged    = 0;
                cpeb->ImageBaseAddress = child_pe.ImageBase;

                PTEB64 cteb = (PTEB64)(uintptr_t)c_teb_va;
                cteb->ExceptionList           = 0xFFFFFFFFFFFFFFFFULL;
                cteb->StackBase               = c_stack_top;
                cteb->StackLimit              = c_stack_top - c_stack_sz;
                cteb->Self                    = c_teb_va;
                cteb->UniqueProcess           = child_pid;
                cteb->UniqueThread            = child_tid;
                cteb->ProcessEnvironmentBlock = c_peb_va;
                cteb->LastErrorValue          = 0U;

                LdrSaveModuleTable(g_UserProcs64[cidx].LdrModules);
            }

            /* Restore parent loader table and CR3 */
            LdrRestoreModuleTable(parent->LdrModules);
            g_LdrOwnerProcIdx64 = parent_idx;
            __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(parent_cr3) : "memory");
            Ke64PreemptEnable();

            if (!NT_SUCCESS(lst)) {
                Mm64DestroyAddressSpace(child_cr3);
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                g_UserProcs64[cidx].InUse    = FALSE;
                g_UserProcs64[cidx].Exited   = FALSE;
                g_UserThreads64[tidx].Active = FALSE;
                g_UserThreads64[tidx].Exited = FALSE;
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return lst;
            }

            APEX64_CREATE_PROC_OUT out_info;
            out_info.ProcessHandle = APEX64_CHILD_PROC_BASE + (uint64_t)cidx;
            out_info.ThreadHandle  = APEX64_CHILD_THREAD_BASE + (uint64_t)cidx;
            out_info.ProcessId     = (uint32_t)child_pid;
            out_info.ThreadId      = (uint32_t)child_tid;

            cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a1, sizeof(APEX64_CREATE_PROC_OUT), 8U);
                *(APEX64_CREATE_PROC_OUT *)(uintptr_t)a1 = out_info;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) {
                Mm64DestroyAddressSpace(child_cr3);
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                g_UserProcs64[cidx].InUse    = FALSE;
                g_UserProcs64[cidx].Exited   = FALSE;
                g_UserThreads64[tidx].Active = FALSE;
                g_UserThreads64[tidx].Exited = FALSE;
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return cp_st;
            }

            /* Commit inherited pipe reference counts atomically */
            if (inherit_handles) {
                KLOCK_STATE64 pls;
                Ke64AcquireSpinLockIrqSave(&g_PipeLock64, DISPATCH_LEVEL, &pls);
                for (uint32_t pi = 0; pi < APEX64_MAX_PIPES; ++pi) {
                    uint32_t bit = (1U << pi);
                    if ((inh_rd_mask & bit) && g_Pipes64[pi].InUse) {
                        g_UserProcs64[cidx].PipeRdMask |= bit;
                        g_Pipes64[pi].Readers++;
                    }
                    if ((inh_wr_mask & bit) && g_Pipes64[pi].InUse) {
                        g_UserProcs64[cidx].PipeWrMask |= bit;
                        g_Pipes64[pi].Writers++;
                    }
                }
                g_UserProcs64[cidx].StdInPipe  = child_stdin_pipe;
                g_UserProcs64[cidx].StdOutPipe = child_stdout_pipe;
                g_UserProcs64[cidx].StdErrPipe = child_stderr_pipe;
                Ke64ReleaseSpinLockIrqRestore(&g_PipeLock64, &pls);
            }

            ps64_set_proc_cmdline(cidx, (cmd_buf[0] != '\0') ? cmd_buf : norm_path, norm_path);
            ps64_copy_cwd(g_UserProcs64[cidx].Cwd, child_cwd);

            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            g_UserProcs64[cidx].Pid              = child_pid;
            g_UserProcs64[cidx].PrimaryTid       = child_tid;
            g_UserProcs64[cidx].Cr3Phys          = child_cr3;
            g_UserProcs64[cidx].ExitStatus       = STATUS_PENDING;
            g_UserProcs64[cidx].ProcHandleOpen   = TRUE;
            g_UserProcs64[cidx].ThreadHandleOpen = TRUE;
            g_UserProcs64[cidx].Exited           = FALSE;

            g_UserThreads64[tidx].ProcIdx    = cidx;
            g_UserThreads64[tidx].Cr3Phys    = child_cr3;
            g_UserThreads64[tidx].Tid        = child_tid;
            g_UserThreads64[tidx].TebVa      = c_teb_va;
            g_UserThreads64[tidx].StackBase  = c_stack_top - c_stack_sz;
            g_UserThreads64[tidx].StackSize  = c_stack_sz;
            g_UserThreads64[tidx].ExitStatus = STATUS_PENDING;
            init_user_fxsave64(g_UserThreads64[tidx].FxSaveArea);
            {
                uint8_t *tf = (uint8_t *)&g_UserThreads64[tidx].TrapFrame;
                for (uint32_t j = 0; j < sizeof(KTRAP_FRAME64); ++j) tf[j] = 0;
                g_UserThreads64[tidx].TrapFrame.Rip    = child_pe.EntryPoint;
                g_UserThreads64[tidx].TrapFrame.Cs     = 0x23ULL;
                g_UserThreads64[tidx].TrapFrame.Rflags = 0x202ULL;
                g_UserThreads64[tidx].TrapFrame.Rsp    = c_stack_top - 40ULL;
                g_UserThreads64[tidx].TrapFrame.Ss     = 0x1BULL;
            }
            ps64_clear_thread_wait(&g_UserThreads64[tidx]);
            g_UserThreads64[tidx].Exited = FALSE;
            g_PreemptMode64 = TRUE;
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
            return STATUS_SUCCESS;
        }

        case SYSCALL64_WAIT_PROCESS: {
            uint32_t cidx = MAX_USER_PROCS64;
            BOOLEAN is_thread_h = FALSE;
            if (a0 >= APEX64_CHILD_PROC_BASE + 1ULL && a0 < APEX64_CHILD_PROC_BASE + MAX_USER_PROCS64) {
                cidx = (uint32_t)(a0 - APEX64_CHILD_PROC_BASE);
            } else if (a0 >= APEX64_CHILD_THREAD_BASE + 1ULL && a0 < APEX64_CHILD_THREAD_BASE + MAX_USER_PROCS64) {
                cidx = (uint32_t)(a0 - APEX64_CHILD_THREAD_BASE);
                is_thread_h = TRUE;
            } else {
                return STATUS_INVALID_HANDLE;
            }
            BOOLEAN poll_only = (a2 != 0ULL) ? TRUE : FALSE;
            KLOCK_STATE64 ls;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            PS64_USER_PROCESS *cpr = &g_UserProcs64[cidx];
            BOOLEAN open_ok = cpr->InUse && (is_thread_h ? cpr->ThreadHandleOpen : cpr->ProcHandleOpen);
            if (!open_ok) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return STATUS_INVALID_HANDLE;
            }
            BOOLEAN exited = cpr->Exited;
            uint32_t code  = exited ? (uint32_t)cpr->ExitStatus : APEX64_STILL_ACTIVE;
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);

            if (!exited && !poll_only) {
                return STATUS_PENDING;
            }
            if (a1 != 0ULL) {
                volatile NTSTATUS cp_st = STATUS_SUCCESS;
                APEX_TRY {
                    ProbeForWrite((void *)(uintptr_t)a1, sizeof(uint32_t), 4U);
                    *(uint32_t *)(uintptr_t)a1 = code;
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    cp_st = ApexGetExceptionCode();
                } APEX_END;
                if (!NT_SUCCESS(cp_st)) return cp_st;
            }
            return STATUS_SUCCESS;
        }

        case SYSCALL64_QUERY_PROC_INFO: {
            if (a2 == 0ULL) return STATUS_INVALID_PARAMETER;
            uint64_t val = 0ULL;
            switch (a0) {
                case APEX64_PROC_INFO_ACTIVE_PFN:
                    val = Mm64GetActivePages();
                    break;
                case APEX64_PROC_INFO_CR3: {
                    uint64_t cur_cr3 = 0ULL;
                    __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cur_cr3));
                    val = cur_cr3 & ~0xFFFULL;
                    break;
                }
                case APEX64_PROC_INFO_XCR3_SWITCH:
                    val = g_CrossCr3Switches64;
                    break;
                case APEX64_PROC_INFO_PIPE_BLK_WR: {
                    if (a1 >= APEX64_PIPE_RD_BASE && a1 < APEX64_PIPE_RD_BASE + APEX64_MAX_PIPES) {
                        val = g_Pipes64[a1 - APEX64_PIPE_RD_BASE].BlockWriteCount;
                    } else if (a1 >= APEX64_PIPE_WR_BASE && a1 < APEX64_PIPE_WR_BASE + APEX64_MAX_PIPES) {
                        val = g_Pipes64[a1 - APEX64_PIPE_WR_BASE].BlockWriteCount;
                    } else {
                        val = g_TotalPipeBlkWr64;
                    }
                    break;
                }
                case APEX64_PROC_INFO_PIPE_BLK_RD: {
                    if (a1 >= APEX64_PIPE_RD_BASE && a1 < APEX64_PIPE_RD_BASE + APEX64_MAX_PIPES) {
                        val = g_Pipes64[a1 - APEX64_PIPE_RD_BASE].BlockReadCount;
                    } else if (a1 >= APEX64_PIPE_WR_BASE && a1 < APEX64_PIPE_WR_BASE + APEX64_MAX_PIPES) {
                        val = g_Pipes64[a1 - APEX64_PIPE_WR_BASE].BlockReadCount;
                    } else {
                        val = g_TotalPipeBlkRd64;
                    }
                    break;
                }
                case APEX64_PROC_INFO_PIPE_BUFSZ:
                    val = (uint64_t)APEX64_PIPE_BUF_SIZE;
                    break;
                case APEX64_PROC_INFO_OPEN_FILES: {
                    uint32_t cp = ps64_current_proc_idx();
                    uint32_t cnt = 0U;
                    for (ULONG f = 0U; f < APEX64_MAX_FILE_HANDLES; ++f) {
                        if (g_UserProcs64[cp].FileHandles[f].InUse) cnt++;
                    }
                    val = (uint64_t)cnt;
                    break;
                }
                case APEX64_PROC_INFO_ACTIVE_PIPES: {
                    uint32_t pcnt = 0U;
                    Ps64QueryResourceCounts(NULL, &pcnt, NULL);
                    val = (uint64_t)pcnt;
                    break;
                }
                case APEX64_PROC_INFO_ACTIVE_PROCS: {
                    uint32_t prcnt = 0U;
                    Ps64QueryResourceCounts(NULL, NULL, &prcnt);
                    val = (uint64_t)prcnt;
                    break;
                }
                case APEX64_PROC_INFO_ACTIVE_SYNC:
                    val = (uint64_t)Ps64QueryActiveSyncCount();
                    break;
                case APEX64_PROC_INFO_ACTIVE_FINDS:
                    val = (uint64_t)Ps64QueryActiveFindCount();
                    break;
                case APEX64_PROC_INFO_BLOCK_SWITCH:
                    val = g_BlockSwitches64;
                    break;
                case APEX64_PROC_INFO_IDLE_HLT:
                    val = g_IdleHltCount64;
                    break;
                case APEX64_PROC_INFO_STD_FLAGS: {
                    uint32_t cp = ps64_current_proc_idx();
                    uint64_t flags = 0ULL;
                    if (g_UserProcs64[cp].StdInPipe  >= 0) flags |= APEX64_STD_FLAG_STDIN_PIPE;
                    if (g_UserProcs64[cp].StdOutPipe >= 0) flags |= APEX64_STD_FLAG_STDOUT_PIPE;
                    if (g_UserProcs64[cp].StdErrPipe >= 0) flags |= APEX64_STD_FLAG_STDERR_PIPE;
                    val = flags;
                    break;
                }
                default:
                    return STATUS_INVALID_PARAMETER;
            }
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a2, sizeof(uint64_t), 8U);
                *(uint64_t *)(uintptr_t)a2 = val;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            return cp_st;
        }

        case SYSCALL64_EXIT_THREAD: {
            if (!g_PreemptMode64) {
                Ps64TerminateCurrentNative((NTSTATUS)a0);
            }
            KLOCK_STATE64 ls;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            uint32_t cur = g_CurUserThreadIdx64;
            uint32_t cur_pidx = (cur < MAX_USER_THREADS64) ? g_UserThreads64[cur].ProcIdx : 0U;
            if (cur_pidx > 0U) {
                BOOLEAN sibling_alive = FALSE;
                for (uint32_t i = 0U; i < MAX_USER_THREADS64; ++i) {
                    if (i != cur && g_UserThreads64[i].Active && !g_UserThreads64[i].Exited &&
                        g_UserThreads64[i].ProcIdx == cur_pidx) {
                        sibling_alive = TRUE;
                        break;
                    }
                }
                if (!sibling_alive) {
                    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                    Ps64TerminateCurrentNative((NTSTATUS)a0);
                }
            }
            uint64_t old_cr3 = 0ULL;
            if (cur < MAX_USER_THREADS64) {
                old_cr3 = g_UserThreads64[cur].Cr3Phys;
                uint64_t cur_tid = g_UserThreads64[cur].Tid;
                g_UserThreads64[cur].Exited = TRUE;
                g_UserThreads64[cur].ExitStatus = (NTSTATUS)a0;
                ps64_clear_thread_wait(&g_UserThreads64[cur]);
                ps64_abandon_thread_mutexes_locked(cur_pidx, cur_tid);
                ps64_wake_sync_waiters_locked();
            }
            ps64_switch_or_idle_noreturn(&ls, cur, old_cr3, FALSE);
        }

        case SYSCALL64_CREATE_THREAD: {
            uint64_t entry_va  = a0;
            uint64_t param     = a1;
            uint64_t req_stack = (a2 >= 0x4000ULL && a2 <= 0x40000ULL) ? ((a2 + 4095ULL) & ~4095ULL) : 0x20000ULL;
            if (entry_va == 0ULL || entry_va >= 0x0000800000000000ULL) {
                return STATUS_INVALID_PARAMETER;
            }
            uint32_t cur_pidx = ps64_current_proc_idx();
            KLOCK_STATE64 ls;
            for (;;) {
                uint64_t rb = 0ULL, rs = 0ULL, rt = 0ULL;
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                for (uint32_t i = 1U; i < MAX_USER_THREADS64; ++i) {
                    if (g_UserThreads64[i].Active && g_UserThreads64[i].Exited &&
                        g_UserThreads64[i].ProcIdx == cur_pidx &&
                        (g_UserProcs64[cur_pidx].WorkerThrHandleMask & (1U << i)) == 0U) {
                        rb = g_UserThreads64[i].StackBase;
                        rs = g_UserThreads64[i].StackSize;
                        rt = g_UserThreads64[i].TebVa;
                        g_UserThreads64[i].Active    = FALSE;
                        g_UserThreads64[i].Exited    = FALSE;
                        g_UserThreads64[i].ProcIdx   = 0U;
                        g_UserThreads64[i].Cr3Phys   = 0ULL;
                        g_UserThreads64[i].StackBase = 0ULL;
                        g_UserThreads64[i].StackSize = 0ULL;
                        g_UserThreads64[i].TebVa     = 0ULL;
                        ps64_clear_thread_wait(&g_UserThreads64[i]);
                        break;
                    }
                }
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                if (rb == 0ULL && rt == 0ULL) break;
                if (rb != 0ULL && rs > 0ULL) { (void)Mm65UnregisterGuardStack(g_UserProcs64[cur_pidx].Cr3Phys, rb); Mm64FreeUserRegion(rb, rs); }
                if (rt != 0ULL) Mm64FreeUserRegion(rt, PAGE_SIZE);
            }
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            uint32_t slot = MAX_USER_THREADS64;
            for (uint32_t i = 1U; i < MAX_USER_THREADS64; ++i) {
                if (!g_UserThreads64[i].Active) {
                    slot = i;
                    break;
                }
            }
            if (slot == MAX_USER_THREADS64) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return STATUS_NO_MEMORY;
            }
            g_UserThreads64[slot].Active = TRUE;
            g_UserThreads64[slot].Exited = TRUE;
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);

            uint64_t w_stack_lo  = 0x0000000000900000ULL + ((uint64_t)slot * 0x00040000ULL);
            uint64_t w_stack_top = w_stack_lo + req_stack;
            uint64_t w_teb_va    = 0x000000007FFDF000ULL - ((uint64_t)slot * 0x2000ULL);
            uint64_t w_init_commit = (req_stack >= 32768ULL) ? 16384ULL : 8192ULL;
            NTSTATUS st1 = Mm65RegisterGuardStack(g_UserProcs64[cur_pidx].Cr3Phys, w_stack_lo, req_stack, w_init_commit, w_teb_va);
            if (!NT_SUCCESS(st1)) {
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                g_UserThreads64[slot].Active = FALSE;
                g_UserThreads64[slot].Exited = FALSE;
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return st1;
            }
            NTSTATUS st2 = Mm64AllocUserRegion(w_teb_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
            if (!NT_SUCCESS(st2)) {
                (void)Mm65UnregisterGuardStack(g_UserProcs64[cur_pidx].Cr3Phys, w_stack_lo);
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                g_UserThreads64[slot].Active = FALSE;
                g_UserThreads64[slot].Exited = FALSE;
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return st2;
            }

            uint64_t w_tid = 9ULL + (uint64_t)slot;
            PTEB64 w_teb = (PTEB64)(uintptr_t)w_teb_va;
            w_teb->ExceptionList           = 0xFFFFFFFFFFFFFFFFULL;
            w_teb->StackBase               = w_stack_top;
            w_teb->StackLimit              = w_stack_top - w_init_commit;
            w_teb->Self                    = w_teb_va;
            w_teb->UniqueProcess           = g_UserProcs64[cur_pidx].Pid ? g_UserProcs64[cur_pidx].Pid : 8ULL;
            w_teb->UniqueThread            = w_tid;
            w_teb->ProcessEnvironmentBlock = 0x000000007FFE0000ULL;
            w_teb->LastErrorValue          = 0U;

            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            g_UserThreads64[slot].ProcIdx    = cur_pidx;
            g_UserThreads64[slot].Cr3Phys    = g_UserProcs64[cur_pidx].Cr3Phys;
            g_UserThreads64[slot].Tid        = w_tid;
            g_UserThreads64[slot].TebVa      = w_teb_va;
            g_UserThreads64[slot].StackBase  = w_stack_lo;
            g_UserThreads64[slot].StackSize  = req_stack;
            g_UserThreads64[slot].ExitStatus = STATUS_PENDING;
            init_user_fxsave64(g_UserThreads64[slot].FxSaveArea);
            {
                uint8_t *tf = (uint8_t *)&g_UserThreads64[slot].TrapFrame;
                for (uint32_t j = 0; j < sizeof(KTRAP_FRAME64); ++j) tf[j] = 0;
                g_UserThreads64[slot].TrapFrame.Rip    = entry_va;
                g_UserThreads64[slot].TrapFrame.Rcx    = param;
                g_UserThreads64[slot].TrapFrame.Cs     = 0x23ULL;
                g_UserThreads64[slot].TrapFrame.Rflags = 0x202ULL;
                g_UserThreads64[slot].TrapFrame.Rsp    = w_stack_top - 40ULL;
                g_UserThreads64[slot].TrapFrame.Ss     = 0x1BULL;
            }
            g_UserProcs64[cur_pidx].WorkerThrHandleMask |= (1U << slot);
            ps64_clear_thread_wait(&g_UserThreads64[slot]);
            g_UserThreads64[slot].Exited = FALSE;
            g_PreemptMode64 = TRUE;
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);

            if (a3 != 0ULL) {
                volatile NTSTATUS cp_st = STATUS_SUCCESS;
                APEX_TRY {
                    ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint64_t), 1U);
                    *(uint64_t *)(uintptr_t)a3 = w_tid;
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    cp_st = ApexGetExceptionCode();
                } APEX_END;
                (void)cp_st;
            }
            return (int64_t)(0x2000ULL + (uint64_t)slot);
        }

        case SYSCALL64_WAIT_THREAD: {
            if (a0 < 0x2001ULL || a0 >= (0x2000ULL + MAX_USER_THREADS64)) {
                return STATUS_INVALID_HANDLE;
            }
            uint32_t slot = (uint32_t)(a0 - 0x2000ULL);
            uint32_t cur_pidx = ps64_current_proc_idx();
            KLOCK_STATE64 ls;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            if (!g_UserThreads64[slot].Active || g_UserThreads64[slot].ProcIdx != cur_pidx) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return STATUS_INVALID_HANDLE;
            }
            if (!g_UserThreads64[slot].Exited) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return STATUS_PENDING;
            }
            NTSTATUS ex_st  = g_UserThreads64[slot].ExitStatus;
            uint64_t s_base = g_UserThreads64[slot].StackBase;
            uint64_t s_size = g_UserThreads64[slot].StackSize;
            uint64_t t_va   = g_UserThreads64[slot].TebVa;
            g_UserThreads64[slot].Active    = FALSE;
            g_UserThreads64[slot].Exited    = FALSE;
            g_UserThreads64[slot].ProcIdx   = 0U;
            g_UserThreads64[slot].Cr3Phys   = 0ULL;
            g_UserThreads64[slot].StackBase = 0ULL;
            g_UserThreads64[slot].StackSize = 0ULL;
            g_UserThreads64[slot].TebVa     = 0ULL;
            BOOLEAN any_worker = FALSE;
            for (uint32_t i = 1U; i < MAX_USER_THREADS64; ++i) {
                if (g_UserThreads64[i].Active) { any_worker = TRUE; break; }
            }
            if (!any_worker) g_PreemptMode64 = FALSE;
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);

            if (s_base != 0ULL && s_size > 0ULL) { (void)Mm65UnregisterGuardStack(g_UserProcs64[cur_pidx].Cr3Phys, s_base); Mm64FreeUserRegion(s_base, s_size); }
            if (t_va != 0ULL) Mm64FreeUserRegion(t_va, PAGE_SIZE);
            if (a1 != 0ULL) {
                volatile NTSTATUS cp_st = STATUS_SUCCESS;
                APEX_TRY {
                    ProbeForWrite((void *)(uintptr_t)a1, sizeof(uint32_t), 1U);
                    *(uint32_t *)(uintptr_t)a1 = (uint32_t)ex_st;
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    cp_st = ApexGetExceptionCode();
                } APEX_END;
                (void)cp_st;
            }
            return STATUS_SUCCESS;
        }

        case SYSCALL64_GET_COMMAND_LINE: {
            if (a0 == 0 || a1 == 0 || a1 > 1024ULL) return STATUS_INVALID_PARAMETER;
            const char *cmd = g_UserProcs64[ps64_current_proc_idx()].CmdLine;
            SIZE_T len = 0;
            while (cmd[len] && len + 1U < (SIZE_T)a1) len++;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a0, len + 1U, 1U);
                char *dst = (char *)(uintptr_t)a0;
                for (SIZE_T i = 0; i < len; ++i) dst[i] = cmd[i];
                dst[len] = '\0';
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            return cp_st;
        }

        case SYSCALL64_SYNC_CREATE: {
            uint32_t stype = (uint32_t)a0;
            if (a3 == 0ULL || a3 >= MM_USER_PROBE_ADDRESS64) return STATUS_INVALID_PARAMETER;
            if (stype != APEX64_SYNC_TYPE_EVENT &&
                stype != APEX64_SYNC_TYPE_MUTEX &&
                stype != APEX64_SYNC_TYPE_SEMAPHORE) {
                return STATUS_INVALID_PARAMETER;
            }
            if (stype == APEX64_SYNC_TYPE_SEMAPHORE) {
                int32_t init_c = (int32_t)(uint32_t)a1;
                int32_t max_c  = (int32_t)(uint32_t)a2;
                if (max_c <= 0 || init_c < 0 || init_c > max_c) {
                    return STATUS_INVALID_PARAMETER;
                }
            }
            uint32_t cur_pidx = ps64_current_proc_idx();
            uint64_t cur_tid  = Ke64GetCurrentUserTid();
            KLOCK_STATE64 ls;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            uint32_t si = APEX64_MAX_SYNC_OBJS;
            for (uint32_t i = 0U; i < APEX64_MAX_SYNC_OBJS; ++i) {
                if (!g_SyncObjs64[i].InUse) { si = i; break; }
            }
            if (si == APEX64_MAX_SYNC_OBJS) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return STATUS_NO_MEMORY;
            }
            APEX64_SYNC_OBJ *so = &g_SyncObjs64[si];
            so->InUse             = TRUE;
            so->ManualReset       = FALSE;
            so->Signaled          = FALSE;
            so->Abandoned         = FALSE;
            so->Type              = stype;
            so->OwnerProcIdx      = cur_pidx;
            so->MutexOwnerProcIdx = 0U;
            so->Recursion         = 0U;
            so->MutexOwnerTid     = 0ULL;
            so->Count             = 0;
            so->MaxCount          = 0;
            if (stype == APEX64_SYNC_TYPE_EVENT) {
                so->ManualReset = (a1 != 0ULL) ? TRUE : FALSE;
                so->Signaled    = (a2 != 0ULL) ? TRUE : FALSE;
            } else if (stype == APEX64_SYNC_TYPE_MUTEX) {
                if (a1 != 0ULL) {
                    so->MutexOwnerProcIdx = cur_pidx;
                    so->MutexOwnerTid     = cur_tid;
                    so->Recursion         = 1U;
                }
            } else {
                so->Count    = (int32_t)(uint32_t)a1;
                so->MaxCount = (int32_t)(uint32_t)a2;
            }
            g_UserProcs64[cur_pidx].SyncHandleMask |= (1U << si);
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);

            uint64_t out_h = APEX64_SYNC_HANDLE_BASE + (uint64_t)si;
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForWrite((void *)(uintptr_t)a3, sizeof(uint64_t), 8U);
                *(uint64_t *)(uintptr_t)a3 = out_h;
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) {
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
                g_UserProcs64[cur_pidx].SyncHandleMask &= ~(1U << si);
                g_SyncObjs64[si].InUse = FALSE;
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return cp_st;
            }
            return STATUS_SUCCESS;
        }

        case SYSCALL64_SYNC_OP: {
            if (a0 < APEX64_SYNC_HANDLE_BASE || a0 >= APEX64_SYNC_HANDLE_BASE + APEX64_MAX_SYNC_OBJS) {
                return STATUS_INVALID_HANDLE;
            }
            uint32_t si       = (uint32_t)(a0 - APEX64_SYNC_HANDLE_BASE);
            uint32_t op       = (uint32_t)a1;
            uint32_t cur_pidx = ps64_current_proc_idx();
            uint64_t cur_tid  = Ke64GetCurrentUserTid();
            int32_t  prev_cnt = 0;
            BOOLEAN  write_prev = FALSE;

            if (op == APEX64_SYNC_OP_SEM_RELEASE && a3 != 0ULL) {
                volatile NTSTATUS p_st = STATUS_SUCCESS;
                APEX_TRY {
                    ProbeForWrite((void *)(uintptr_t)a3, sizeof(int32_t), 4U);
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    p_st = ApexGetExceptionCode();
                } APEX_END;
                if (!NT_SUCCESS(p_st)) return p_st;
                write_prev = TRUE;
            }

            KLOCK_STATE64 ls;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            if ((g_UserProcs64[cur_pidx].SyncHandleMask & (1U << si)) == 0U ||
                !g_SyncObjs64[si].InUse || g_SyncObjs64[si].OwnerProcIdx != cur_pidx) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return STATUS_INVALID_HANDLE;
            }
            APEX64_SYNC_OBJ *so = &g_SyncObjs64[si];
            NTSTATUS op_st = STATUS_SUCCESS;
            switch (op) {
                case APEX64_SYNC_OP_EVENT_SET:
                    if (so->Type != APEX64_SYNC_TYPE_EVENT) { op_st = STATUS_INVALID_HANDLE; break; }
                    so->Signaled = TRUE;
                    ps64_wake_sync_waiters_locked();
                    break;
                case APEX64_SYNC_OP_EVENT_RESET:
                    if (so->Type != APEX64_SYNC_TYPE_EVENT) { op_st = STATUS_INVALID_HANDLE; break; }
                    so->Signaled = FALSE;
                    break;
                case APEX64_SYNC_OP_MUTEX_RELEASE:
                    if (so->Type != APEX64_SYNC_TYPE_MUTEX) { op_st = STATUS_INVALID_HANDLE; break; }
                    if (so->Recursion == 0U || so->MutexOwnerProcIdx != cur_pidx || so->MutexOwnerTid != cur_tid) {
                        op_st = STATUS_MUTANT_NOT_OWNED;
                        break;
                    }
                    so->Recursion--;
                    if (so->Recursion == 0U) {
                        so->MutexOwnerTid     = 0ULL;
                        so->MutexOwnerProcIdx = 0U;
                        ps64_wake_sync_waiters_locked();
                    }
                    break;
                case APEX64_SYNC_OP_SEM_RELEASE: {
                    if (so->Type != APEX64_SYNC_TYPE_SEMAPHORE) { op_st = STATUS_INVALID_HANDLE; break; }
                    int32_t rel = (int32_t)(uint32_t)a2;
                    if (rel <= 0) { op_st = STATUS_INVALID_PARAMETER; break; }
                    int64_t next_c = (int64_t)so->Count + (int64_t)rel;
                    if (next_c > (int64_t)so->MaxCount) {
                        op_st = STATUS_SEMAPHORE_LIMIT_EXCEEDED;
                        break;
                    }
                    prev_cnt  = so->Count;
                    so->Count = (int32_t)next_c;
                    ps64_wake_sync_waiters_locked();
                    break;
                }
                default:
                    op_st = STATUS_INVALID_PARAMETER;
                    break;
            }
            Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);

            if (NT_SUCCESS(op_st) && write_prev) {
                APEX_TRY {
                    *(int32_t *)(uintptr_t)a3 = prev_cnt;
                } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                    op_st = ApexGetExceptionCode();
                } APEX_END;
            }
            return (int64_t)op_st;
        }

        case SYSCALL64_WAIT_OBJECTS: {
            uint32_t count = (uint32_t)a1;
            BOOLEAN wait_all = (a2 != 0ULL) ? TRUE : FALSE;
            uint32_t timeout_ms = (uint32_t)a3;
            if (a0 == 0ULL || a0 >= MM_USER_PROBE_ADDRESS64 ||
                count == 0U || count > APEX64_MAX_WAIT_HANDLES) {
                return STATUS_INVALID_PARAMETER;
            }
            uint64_t khandles[APEX64_MAX_WAIT_HANDLES];
            volatile NTSTATUS cp_st = STATUS_SUCCESS;
            APEX_TRY {
                ProbeForRead((const void *)(uintptr_t)a0, (SIZE_T)count * sizeof(uint64_t), 8U);
                const uint64_t *uh = (const uint64_t *)(uintptr_t)a0;
                for (uint32_t i = 0U; i < count; ++i) khandles[i] = uh[i];
            } APEX_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
                cp_st = ApexGetExceptionCode();
            } APEX_END;
            if (!NT_SUCCESS(cp_st)) return cp_st;

            if (wait_all) {
                for (uint32_t i = 0U; i < count; ++i) {
                    for (uint32_t j = i + 1U; j < count; ++j) {
                        if (khandles[i] == khandles[j]) return STATUS_INVALID_PARAMETER;
                    }
                }
            }

            uint32_t cur = g_CurUserThreadIdx64;
            uint32_t cur_pidx = ps64_current_proc_idx();
            KLOCK_STATE64 ls;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            uint64_t cur_tid = (cur < MAX_USER_THREADS64 && g_UserThreads64[cur].Active)
                             ? g_UserThreads64[cur].Tid : 1ULL;
            NTSTATUS wst = STATUS_SUCCESS;
            int rc = ps64_try_satisfy_wait_locked(cur_pidx, cur_tid, khandles, count, wait_all, &wst);
            if (rc != 0) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return (int64_t)wst;
            }
            if (timeout_ms == 0U) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return (int64_t)STATUS_TIMEOUT;
            }
            if (!frame || !g_InUser64 || cur >= MAX_USER_THREADS64 || !g_UserThreads64[cur].Active) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return (int64_t)STATUS_PENDING;
            }
            BOOLEAN has_to = (timeout_ms != 0xFFFFFFFFU) ? TRUE : FALSE;
            if (!has_to && !ps64_has_other_live_progress_locked(cur)) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return (int64_t)STATUS_POSSIBLE_DEADLOCK;
            }
            PS64_USER_THREAD *t = &g_UserThreads64[cur];
            ps64_snapshot_frame_to_thread(t, frame);
            ps64_clear_thread_wait(t);
            t->State      = THR64_BLOCKED_SYNC;
            t->WaitAll    = wait_all;
            t->WaitCount  = (uint8_t)count;
            t->HasTimeout = has_to;
            t->WakeTick   = has_to ? (g_BspPcr64.TickCount + ps64_ms_to_ticks(timeout_ms)) : 0ULL;
            t->WaitSeq    = g_NextWaitSeq64++;
            for (uint32_t i = 0U; i < count; ++i) t->WaitHandles[i] = khandles[i];
            uint64_t cur_cr3 = t->Cr3Phys;
            ps64_switch_or_idle_noreturn(&ls, cur, cur_cr3, TRUE);
        }

        case SYSCALL64_SLEEP: {
            uint32_t ms = (uint32_t)a0;
            uint32_t cur = g_CurUserThreadIdx64;
            if (!frame || !g_InUser64 || cur >= MAX_USER_THREADS64 || !g_UserThreads64[cur].Active) {
                return STATUS_SUCCESS;
            }
            KLOCK_STATE64 ls;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            if (ms == 0U) {
                BOOLEAN other_ready = FALSE;
                for (uint32_t i = 0U; i < MAX_USER_THREADS64; ++i) {
                    if (i != cur && g_UserThreads64[i].Active && !g_UserThreads64[i].Exited &&
                        g_UserThreads64[i].State == THR64_READY) {
                        other_ready = TRUE;
                        break;
                    }
                }
                if (!other_ready) {
                    Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                    return STATUS_SUCCESS;
                }
                PS64_USER_THREAD *t = &g_UserThreads64[cur];
                ps64_snapshot_frame_to_thread(t, frame);
                t->TrapFrame.Rax = (uint64_t)(int64_t)STATUS_SUCCESS;
                ps64_clear_thread_wait(t);
                uint64_t cur_cr3 = t->Cr3Phys;
                ps64_switch_or_idle_noreturn(&ls, cur, cur_cr3, TRUE);
            }
            if (ms == 0xFFFFFFFFU && !ps64_has_other_live_progress_locked(cur)) {
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                return (int64_t)STATUS_POSSIBLE_DEADLOCK;
            }
            PS64_USER_THREAD *t = &g_UserThreads64[cur];
            ps64_snapshot_frame_to_thread(t, frame);
            ps64_clear_thread_wait(t);
            t->State      = THR64_BLOCKED_SLEEP;
            t->HasTimeout = (ms != 0xFFFFFFFFU) ? TRUE : FALSE;
            t->WakeTick   = t->HasTimeout ? (g_BspPcr64.TickCount + ps64_ms_to_ticks(ms)) : 0ULL;
            t->WaitSeq    = g_NextWaitSeq64++;
            uint64_t cur_cr3 = t->Cr3Phys;
            ps64_switch_or_idle_noreturn(&ls, cur, cur_cr3, TRUE);
        }

        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}

NTSTATUS Ps64RunNativePeImage(const uint8_t *raw_pe, SIZE_T raw_size, PCSTR name, NTSTATUS *out_exit) {
    return Ps64RunNativePeImageEx(raw_pe, raw_size, name, name, out_exit);
}

NTSTATUS Ps64RunNativePeImageEx(const uint8_t *raw_pe, SIZE_T raw_size, PCSTR name, PCSTR cmdline, NTSTATUS *out_exit) {
    uint64_t saved_cr3 = 0;
    __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(saved_cr3));
    uint64_t proc_cr3 = Mm64CreateAddressSpace();
    if (proc_cr3 == 0) return STATUS_NO_MEMORY;
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(proc_cr3) : "memory");

    /* Fresh per-process tables, anonymous pipes & sync objects for isolated address space */
    ps64_reset_all_pipes();
    ps64_reset_all_sync_objs();
    for (uint32_t pi = 0; pi < MAX_USER_PROCS64; ++pi) {
        ps64_init_proc_slot(pi);
    }
    g_UserProcs64[0].InUse      = TRUE;
    g_UserProcs64[0].Pid        = 8ULL;
    g_UserProcs64[0].PrimaryTid = 9ULL;
    g_UserProcs64[0].Cr3Phys    = proc_cr3;
    g_LdrOwnerProcIdx64         = 0U;
    g_CrossCr3Switches64        = 0ULL;

    LdrInitialize();
    Pe64ResetDynamicLoadState();
    if (name && name[0] == '\\') {
        Pe64SetSearchDirFromExePath(name);
    } else {
        Pe64SetSearchDirectory("");
    }
    {
        PCSTR sdir = Pe64GetSearchDirectory();
        SIZE_T si = 0U;
        while (sdir && sdir[si] && si + 1U < sizeof(g_UserProcs64[0].SearchDir)) {
            g_UserProcs64[0].SearchDir[si] = sdir[si];
            si++;
        }
        g_UserProcs64[0].SearchDir[si] = '\0';
    }
    ps64_set_proc_cmdline(0U, cmdline, name);

    NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
    PE64_LOADED_IMAGE pe;
    NTSTATUS st = Pe64LoadImage(raw_pe, raw_size, &pe);
    if (!NT_SUCCESS(st)) goto cleanup;

    const uint64_t user_stack_base = 0x0000000000800000ULL;
    const uint64_t user_stack_size = 0x0000000000040000ULL; /* M49: 256 KiB main user stack for C++/Qt */
    const uint64_t user_peb_va     = 0x000000007FFE0000ULL;
    const uint64_t user_teb_va     = 0x000000007FFDF000ULL;

    st = Mm64AllocUserRegion(user_stack_base - user_stack_size, user_stack_size, PAGE64_USER | PAGE64_RW | PAGE64_NX);
    if (!NT_SUCCESS(st)) goto cleanup;
    st = Mm64AllocUserRegion(user_peb_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
    if (!NT_SUCCESS(st)) goto cleanup;
    st = Mm64AllocUserRegion(user_teb_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
    if (!NT_SUCCESS(st)) goto cleanup;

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

    LdrSaveModuleTable(g_UserProcs64[0].LdrModules);
    for (uint32_t i = 0; i < MAX_USER_THREADS64; ++i) {
        g_UserThreads64[i].Active    = FALSE;
        g_UserThreads64[i].Exited    = FALSE;
        g_UserThreads64[i].ProcIdx   = 0U;
        g_UserThreads64[i].Cr3Phys   = 0ULL;
        g_UserThreads64[i].Tid       = 0ULL;
        g_UserThreads64[i].TebVa     = 0ULL;
        g_UserThreads64[i].StackBase = 0ULL;
        g_UserThreads64[i].StackSize = 0ULL;
        ps64_clear_thread_wait(&g_UserThreads64[i]);
    }
    g_UserThreads64[0].Active  = TRUE;
    g_UserThreads64[0].Exited  = FALSE;
    g_UserThreads64[0].ProcIdx = 0U;
    g_UserThreads64[0].Cr3Phys = proc_cr3;
    g_UserThreads64[0].Tid     = 9ULL;
    g_UserThreads64[0].TebVa   = user_teb_va;
    init_user_fxsave64(g_UserThreads64[0].FxSaveArea);
    g_CurUserThreadIdx64 = 0U;
    g_PreemptMode64      = FALSE;

    KiSetUserTebGs64(user_teb_va);

    Pe64DbgRegisterModule(name ? name : "native64.exe", &pe);
    Hal64Puts("[PS64] Launching Ring 3 PE32+ '");
    Hal64Puts(name ? name : "native64.exe");
    Hal64Puts("' Entry="); Hal64PrintHex(pe.EntryPoint); Hal64Puts("\n");

    g_LastUserFault64.Faulted = FALSE;
    g_LastUserFault64.Vector  = 0;
    g_LastUserFault64.ErrCode = 0;
    g_LastUserFault64.Rip     = 0;
    g_LastUserFault64.Cr2     = 0;
    g_LastUserExitStatus64    = STATUS_UNSUCCESSFUL;
    Win32k64ResetAllState();
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
    /* Build Ring 3 LdrInitializeThunk trampoline to run DllMain(DLL_PROCESS_ATTACH)
     * for all statically-imported DLLs in load order before jumping to pe.EntryPoint. */
    uint64_t launch_rip = pe.EntryPoint;
    uint64_t tramp_va   = 0ULL;
    {
        uint32_t init_cnt = 0U;
        for (ULONG mi = 0U; mi < APEX_LDR_MAX_MODULES; ++mi) {
            const APEX_LDR_MODULE *m = &g_UserProcs64[0].LdrModules[mi];
            if (m->InUse && m->EntryPoint != 0 && m->ImageBase != 0) {
                init_cnt++;
            }
        }
        if (init_cnt > 0U &&
            NT_SUCCESS(Mm64AllocUserRegionAuto(0ULL, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX, &tramp_va))) {
            static const uint8_t k_ldr_thunk[] = {
                0x53,                                     /* push rbx */
                0x48, 0x83, 0xEC, 0x20,                   /* sub rsp, 0x20 */
                0x48, 0x8D, 0x1D, 0xF4, 0x00, 0x00, 0x00, /* lea rbx, [rip + 0xF4] -> 0x100 */
                0x48, 0x8B, 0x43, 0x08,                   /* mov rax, [rbx + 8] */
                0x48, 0x85, 0xC0,                         /* test rax, rax */
                0x74, 0x16,                               /* jz +0x16 -> 0x2B */
                0x48, 0x8B, 0x0B,                         /* mov rcx, [rbx] */
                0xBA, 0x01, 0x00, 0x00, 0x00,             /* mov edx, 1 (DLL_PROCESS_ATTACH) */
                0x41, 0xB8, 0x01, 0x00, 0x00, 0x00,       /* mov r8d, 1 (static load) */
                0xFF, 0xD0,                               /* call rax */
                0x48, 0x83, 0xC3, 0x10,                   /* add rbx, 16 */
                0xEB, 0xE1,                               /* jmp -0x1F -> 0x0C */
                0x48, 0x83, 0xC4, 0x20,                   /* add rsp, 0x20 */
                0x5B,                                     /* pop rbx */
                0x48, 0x8B, 0x05, 0x49, 0x00, 0x00, 0x00, /* mov rax, [rip + 0x49] -> 0x80 */
                0xFF, 0xE0                                /* jmp rax */
            };
            uint8_t *tp = (uint8_t *)(uintptr_t)tramp_va;
            for (SIZE_T bi = 0U; bi < PAGE_SIZE; ++bi) tp[bi] = 0U;
            for (SIZE_T bi = 0U; bi < sizeof(k_ldr_thunk); ++bi) tp[bi] = k_ldr_thunk[bi];
            *(uint64_t *)(uintptr_t)(tramp_va + 0x80ULL) = pe.EntryPoint;
            uint64_t *tbl = (uint64_t *)(uintptr_t)(tramp_va + 0x100ULL);
            uint32_t wi = 0U;
            for (ULONG mi = 0U; mi < APEX_LDR_MAX_MODULES; ++mi) {
                const APEX_LDR_MODULE *m = &g_UserProcs64[0].LdrModules[mi];
                if (m->InUse && m->EntryPoint != 0 && m->ImageBase != 0) {
                    tbl[wi * 2U + 0U] = (uint64_t)m->ImageBase;
                    tbl[wi * 2U + 1U] = (uint64_t)m->EntryPoint;
                    wi++;
                }
            }
            tbl[wi * 2U + 0U] = 0ULL;
            tbl[wi * 2U + 1U] = 0ULL;
            if (NT_SUCCESS(Mm64ProtectUserRegion(tramp_va, PAGE_SIZE, PAGE64_USER))) {
                launch_rip = tramp_va;
            }
        }
    }
    g_InUser64 = TRUE;
    exit_st = KiEnterUserMode64(launch_rip, user_stack_base - 40ULL, g_NativeReturnCtx64);
    g_InUser64 = FALSE;
    st = STATUS_SUCCESS;

cleanup:
    g_PreemptMode64 = FALSE;
    for (uint32_t i = 0; i < MAX_USER_THREADS64; ++i) {
        g_UserThreads64[i].Active  = FALSE;
        g_UserThreads64[i].Exited  = FALSE;
        g_UserThreads64[i].ProcIdx = 0U;
        g_UserThreads64[i].Cr3Phys = 0ULL;
        ps64_clear_thread_wait(&g_UserThreads64[i]);
    }
    if (g_LdrOwnerProcIdx64 != 0U) {
        LdrRestoreModuleTable(g_UserProcs64[0].LdrModules);
        g_LdrOwnerProcIdx64 = 0U;
    }
    g_InUser64 = FALSE;
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(saved_cr3) : "memory");
    for (uint32_t pi = 1U; pi < MAX_USER_PROCS64; ++pi) {
        ps64_release_proc_handles(pi);
        if (g_UserProcs64[pi].Cr3Phys != 0ULL) {
            Mm64DestroyAddressSpace(g_UserProcs64[pi].Cr3Phys);
            g_UserProcs64[pi].Cr3Phys = 0ULL;
        }
        g_UserProcs64[pi].InUse = FALSE;
    }
    gui64_snapshot_and_cleanup_all();
    ps64_release_proc_handles(0U);
    g_UserProcs64[0].InUse   = FALSE;
    g_UserProcs64[0].Cr3Phys = 0ULL;
    ps64_reset_all_pipes();
    ps64_reset_all_sync_objs();
    Mm64DestroyAddressSpace(proc_cr3);
    /* Ring 3 CPU exceptions enter via an IDT interrupt gate (IF=0) and unwind via
     * KiReturnFromUserMode64 without IRETQ; explicitly re-enable hardware IRQs here
     * so post-fault serial/PS2/PIT/desktop responsiveness is preserved in the same boot. */
    __asm__ __volatile__ ("sti" ::: "memory");
    if (NT_SUCCESS(st) && out_exit) *out_exit = exit_st;
    return st;
}

void __attribute__((noreturn)) Ps64TerminateCurrentNative(NTSTATUS exit_status) {
    if (g_InUser64) {
        uint32_t cur_t = g_CurUserThreadIdx64;
        uint32_t cur_p = (cur_t < MAX_USER_THREADS64 && g_UserThreads64[cur_t].Active)
                       ? g_UserThreads64[cur_t].ProcIdx : 0U;
        if (cur_p > 0U && cur_p < MAX_USER_PROCS64 && g_UserProcs64[cur_p].InUse) {
            /* Release child files and pipe ends IMMEDIATELY so parent sees EOF */
            ps64_release_proc_handles(cur_p);
            gui64_cleanup_proc(cur_p);

            KLOCK_STATE64 ls;
            Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            if (g_LdrOwnerProcIdx64 == cur_p) {
                LdrRestoreModuleTable(g_UserProcs64[0].LdrModules);
                g_LdrOwnerProcIdx64 = 0U;
            }
            uint64_t child_old_cr3 = g_UserProcs64[cur_p].Cr3Phys;
            for (uint32_t i = 0U; i < MAX_USER_THREADS64; ++i) {
                if (g_UserThreads64[i].Active && g_UserThreads64[i].ProcIdx == cur_p) {
                    ps64_abandon_thread_mutexes_locked(cur_p, g_UserThreads64[i].Tid);
                    g_UserThreads64[i].Active  = FALSE;
                    g_UserThreads64[i].Exited  = FALSE;
                    g_UserThreads64[i].ProcIdx = 0U;
                    g_UserThreads64[i].Cr3Phys = 0ULL;
                    ps64_clear_thread_wait(&g_UserThreads64[i]);
                }
            }
            g_UserProcs64[cur_p].Exited     = TRUE;
            g_UserProcs64[cur_p].ExitStatus = exit_status;
            ps64_wake_sync_waiters_locked();
            uint64_t cr3_to_free = 0ULL;
            ps64_try_reap_child_locked(cur_p, &cr3_to_free);
            if (cr3_to_free != 0ULL && g_UserProcs64[0].Cr3Phys != 0ULL && cr3_to_free != g_UserProcs64[0].Cr3Phys) {
                __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(g_UserProcs64[0].Cr3Phys) : "memory");
                ls.SavedRflags &= ~0x200ULL;
                Ke64ReleaseSpinLockIrqRestore(&g_SchedLock64, &ls);
                Mm64DestroyAddressSpace(cr3_to_free);
                Ke64AcquireSpinLockIrqSave(&g_SchedLock64, DISPATCH_LEVEL, &ls);
            }
            ps64_switch_or_idle_noreturn(&ls, cur_t, child_old_cr3, FALSE);
        }
    }
    g_PreemptMode64 = FALSE;
    g_LastUserExitStatus64 = exit_status;
    if (g_InUser64) KiReturnFromUserMode64(g_NativeReturnCtx64, exit_status);
    __asm__ __volatile__ ("cli");
    for (;;) __asm__ __volatile__ ("hlt");
}

typedef struct _M14_SHARED_STATE {
    volatile uint64_t a_iters;
    volatile uint64_t b_iters;
    volatile uint64_t a_syscalls;
    volatile uint64_t b_syscalls;
    volatile uint64_t a_failpaths;
    volatile uint64_t b_failpaths;
    volatile uint64_t a_simd_ok;
    volatile uint64_t b_simd_ok;
    volatile uint64_t a_teb_ok;
    volatile uint64_t b_teb_ok;
    volatile uint64_t a_done;
    volatile uint64_t b_done;
} M14_SHARED_STATE;

BOOLEAN Ps64RunPreemptiveTest64(const uint8_t *code_bin, SIZE_T code_size) {
    if (!code_bin || code_size == 0 || code_size > 0x10000U) return FALSE;

    uint64_t pages_before = Mm64GetActivePages();
    uint64_t saved_cr3 = 0;
    __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(saved_cr3));
    uint64_t proc_cr3 = Mm64CreateAddressSpace();
    if (proc_cr3 == 0) return FALSE;
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(proc_cr3) : "memory");

    LdrInitialize();
    Pe64ResetDynamicLoadState();

    const uint64_t code_va   = 0x0000000150001000ULL;
    const uint64_t shm_va    = 0x0000000060000000ULL;
    const uint64_t stack_a   = 0x0000000000800000ULL;
    const uint64_t stack_b   = 0x00000000007F0000ULL;
    const uint64_t stack_sz  = 0x0000000000004000ULL;
    const uint64_t peb_va    = 0x000000007FFE0000ULL;
    const uint64_t teb_a_va  = 0x000000007FFDF000ULL;
    const uint64_t teb_b_va  = 0x000000007FFDE000ULL;

    BOOLEAN ok = FALSE;
    SIZE_T code_map_sz = (code_size + PAGE_SIZE - 1U) & ~(PAGE_SIZE - 1U);

    if (!NT_SUCCESS(Mm64AllocUserRegion(code_va, code_map_sz, PAGE64_USER | PAGE64_RW | PAGE64_NX))) goto done;
    {
        uint8_t *dst = (uint8_t *)(uintptr_t)code_va;
        for (SIZE_T i = 0; i < code_size; ++i) dst[i] = code_bin[i];
    }
    if (!NT_SUCCESS(Mm64ProtectUserRegion(code_va, code_map_sz, PAGE64_USER))) goto done;

    if (!NT_SUCCESS(Mm64AllocUserRegion(shm_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX))) goto done;
    if (!NT_SUCCESS(Mm64AllocUserRegion(stack_a - stack_sz, stack_sz, PAGE64_USER | PAGE64_RW | PAGE64_NX))) goto done;
    if (!NT_SUCCESS(Mm64AllocUserRegion(stack_b - stack_sz, stack_sz, PAGE64_USER | PAGE64_RW | PAGE64_NX))) goto done;
    if (!NT_SUCCESS(Mm64AllocUserRegion(peb_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX))) goto done;
    if (!NT_SUCCESS(Mm64AllocUserRegion(teb_a_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX))) goto done;
    if (!NT_SUCCESS(Mm64AllocUserRegion(teb_b_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX))) goto done;

    PPEB64 peb = (PPEB64)(uintptr_t)peb_va;
    peb->ImageBaseAddress = code_va;

    PTEB64 teb_a = (PTEB64)(uintptr_t)teb_a_va;
    teb_a->ExceptionList           = 0xFFFFFFFFFFFFFFFFULL;
    teb_a->StackBase               = stack_a;
    teb_a->StackLimit              = stack_a - stack_sz;
    teb_a->Self                    = teb_a_va;
    teb_a->UniqueProcess           = 14ULL;
    teb_a->UniqueThread            = 1ULL;
    teb_a->ProcessEnvironmentBlock = peb_va;

    PTEB64 teb_b = (PTEB64)(uintptr_t)teb_b_va;
    teb_b->ExceptionList           = 0xFFFFFFFFFFFFFFFFULL;
    teb_b->StackBase               = stack_b;
    teb_b->StackLimit              = stack_b - stack_sz;
    teb_b->Self                    = teb_b_va;
    teb_b->UniqueProcess           = 14ULL;
    teb_b->UniqueThread            = 2ULL;
    teb_b->ProcessEnvironmentBlock = peb_va;

    ps64_init_proc_slot(0U);
    g_UserProcs64[0].InUse      = TRUE;
    g_UserProcs64[0].Pid        = 14ULL;
    g_UserProcs64[0].PrimaryTid = 1ULL;
    g_UserProcs64[0].Cr3Phys    = proc_cr3;

    ps64_reset_all_sync_objs();
    for (uint32_t i = 0; i < MAX_USER_THREADS64; ++i) {
        g_UserThreads64[i].Active  = FALSE;
        g_UserThreads64[i].Exited  = FALSE;
        g_UserThreads64[i].ProcIdx = 0U;
        g_UserThreads64[i].Cr3Phys = 0ULL;
        ps64_clear_thread_wait(&g_UserThreads64[i]);
    }

    /* Thread 0 (A) */
    g_UserThreads64[0].Active  = TRUE;
    g_UserThreads64[0].ProcIdx = 0U;
    g_UserThreads64[0].Cr3Phys = proc_cr3;
    g_UserThreads64[0].Tid     = 1ULL;
    g_UserThreads64[0].TebVa   = teb_a_va;
    init_user_fxsave64(g_UserThreads64[0].FxSaveArea);

    /* Thread 1 (B) initial trap frame ready for first IRQ0 preemption */
    g_UserThreads64[1].Active  = TRUE;
    g_UserThreads64[1].ProcIdx = 0U;
    g_UserThreads64[1].Cr3Phys = proc_cr3;
    g_UserThreads64[1].Tid     = 2ULL;
    g_UserThreads64[1].TebVa   = teb_b_va;
    init_user_fxsave64(g_UserThreads64[1].FxSaveArea);
    {
        uint8_t *tf = (uint8_t *)&g_UserThreads64[1].TrapFrame;
        for (SIZE_T i = 0; i < sizeof(KTRAP_FRAME64); ++i) tf[i] = 0;
        g_UserThreads64[1].TrapFrame.Rip    = code_va;
        g_UserThreads64[1].TrapFrame.Cs     = 0x23ULL;
        g_UserThreads64[1].TrapFrame.Rflags = 0x202ULL;
        g_UserThreads64[1].TrapFrame.Rsp    = stack_b - 40ULL;
        g_UserThreads64[1].TrapFrame.Ss     = 0x1BULL;
    }

    g_CurUserThreadIdx64       = 0U;
    g_PreemptSwitches64        = 0ULL;
    g_KernelDeferredPreempts64 = 0ULL;
    g_LastUserFault64.Faulted  = FALSE;

    KiSetUserTebGs64(teb_a_va);
    g_InUser64      = TRUE;
    g_PreemptMode64 = TRUE;
    (void)KiEnterUserMode64(code_va, stack_a - 40ULL, g_NativeReturnCtx64);
    g_PreemptMode64 = FALSE;
    g_InUser64      = FALSE;

    M14_SHARED_STATE res = *(const M14_SHARED_STATE *)(uintptr_t)shm_va;
    ok = (!g_LastUserFault64.Faulted &&
          g_PreemptSwitches64 >= 4ULL &&
          res.a_iters >= 64ULL && res.b_iters >= 64ULL &&
          res.a_syscalls >= 64ULL && res.b_syscalls >= 64ULL &&
          res.a_failpaths >= 64ULL && res.b_failpaths >= 64ULL &&
          res.a_simd_ok == 1ULL && res.b_simd_ok == 1ULL &&
          res.a_teb_ok == 1ULL && res.b_teb_ok == 1ULL &&
          res.a_done == 1ULL && res.b_done == 1ULL);

done:
    g_PreemptMode64 = FALSE;
    g_InUser64      = FALSE;
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(saved_cr3) : "memory");
    Mm64DestroyAddressSpace(proc_cr3);
    uint64_t pages_after = Mm64GetActivePages();
    if (pages_after != pages_before) ok = FALSE;

    if (ok) {
        Hal64Puts("[PREEMPT64] Timer-driven Ring 3 preemption PASS (switches=");
        Hal64PrintDec(g_PreemptSwitches64);
        Hal64Puts(", kdef=");
        Hal64PrintDec(g_KernelDeferredPreempts64);
        Hal64Puts(", simd=OK, teb=OK, failpaths=OK, 0 leaked pages)\n");
    } else {
        Hal64Puts("[PREEMPT64] Timer-driven Ring 3 preemption FAIL (switches=");
        Hal64PrintDec(g_PreemptSwitches64);
        Hal64Puts(", A="); Hal64PrintDec(res.a_iters);
        Hal64Puts(", B="); Hal64PrintDec(res.b_iters);
        Hal64Puts(", simd="); Hal64PrintDec(res.a_simd_ok & res.b_simd_ok);
        Hal64Puts(", teb="); Hal64PrintDec(res.a_teb_ok & res.b_teb_ok);
        Hal64Puts(", pages ");
        Hal64PrintDec(pages_before);
        Hal64Puts("->");
        Hal64PrintDec(pages_after);
        Hal64Puts(")\n");
    }
    return ok;
}
