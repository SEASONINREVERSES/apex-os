#include "apex_ke.h"
#include "apex_types.h"
#include "apex_ob.h"
#include "apex_io.h"
#include "apex_drv.h"
#include "apex_gdi_user.h"
#include "apex_ext2.h"
#include "apex_usb.h"
#include "apex_rt_cfg.h"
#include "apex_net_m36.h"
#include "apex_audio_m37.h"
#include "apex_m44_qual.h"
#include "apex_wine_m38.h"
#include "apex_qt_m39.h"
#include "apex_install.h"
#include "apex_gui_installer.h"
#include "apex_cm.h"
#include "apex_lpc.h"
#include "apex_se.h"
#include "apex_eventlog.h"
#include "apex_tjf.h"
#include "apex_seh.h"
#include "apex_test.h"
#include "apex_ldr.h"
#include "apex_k32.h"
#include "apex_win32_subsys.h"
#include "apex_compat_net_reg.h"
#include "apex_net.h"
#include "apex_net_live.h"
#include "apex_clipboard.h"
#include "apex_sysmon.h"
#include "apex_csprng.h"
#include "apex_atapi.h"
#include "apex_iso9660.h"
#include "apex_multiboot2.h"
#include "apex_gop_fb.h"
#include "apex_termsrv.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_oobe.h"
#include "apex_apps.h"
#include "arch/amd64/apex_arch64.h"
#include "native_pe64_image.h"
#include "preempt64_test_image.h"

#define FAT_POOL_TAG 0x33544146U

extern void     Ke64InitializeScheduler(void);
extern void     Ke64YieldToNextThread(void);
extern void     Ke64DumpThreads(void);
extern uint64_t Mm64CreateAddressSpace(void);

typedef enum _APEX_BOOT_MODE64 {
    APEX_BOOT_TEST    = 0,
    APEX_BOOT_RELEASE = 1,
    APEX_BOOT_DIAG    = 2
} APEX_BOOT_MODE64;

static APEX_BOOT_MODE64 g_BootMode64 = APEX_BOOT_TEST;
static ULONG            g_BootResW64 = 800U;
static ULONG            g_BootResH64 = 600U;
static char             g_BootCmdline64[256];
static ULONG            g_ReleaseMissingCount64 = 0U;

static int str_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static int str_starts_with(const char *s, const char *p) {
    while (*p) {
        if (*s != *p) return 0;
        s++; p++;
    }
    return 1;
}

static BOOLEAN cmdline_has_token(const char *cmd, const char *tok) {
    if (!cmd || !tok || !tok[0]) return FALSE;
    size_t tlen = 0;
    while (tok[tlen]) tlen++;
    const char *p = cmd;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        size_t len = (size_t)(p - start);
        if (len == tlen) {
            BOOLEAN match = TRUE;
            for (size_t i = 0; i < tlen; ++i) {
                if (start[i] != tok[i]) { match = FALSE; break; }
            }
            if (match) return TRUE;
        }
    }
    return FALSE;
}

static uint64_t g_MbMagic64 = 0ULL;
static uint64_t g_MbiPhys64 = 0ULL;
static uint32_t g_MbFlags64 = 0U;
static uint32_t g_MbCmdPhys64 = 0U;
static APEX_MB2_INFO g_Mb2Info64;

static void parse_multiboot_cmdline64(uint64_t multiboot_magic, uint64_t mbi_phys) {
    g_MbMagic64 = multiboot_magic;
    g_MbiPhys64 = mbi_phys;
    g_MbFlags64 = 0U;
    g_MbCmdPhys64 = 0U;
    g_BootCmdline64[0] = '\0';
    g_BootMode64 = APEX_BOOT_TEST;
    g_Mb2Info64.Valid = FALSE;
    g_Mb2Info64.HasEfi64 = FALSE;
    if (mbi_phys < 0x1000ULL || mbi_phys > 0xFFFF0000ULL) return;

    if (multiboot_magic == 0x2BADB002ULL) {
        const volatile uint32_t *mbi = (const volatile uint32_t *)(uintptr_t)(0xFFFF800000000000ULL + mbi_phys);
        uint32_t flags = mbi[0];
        g_MbFlags64 = flags;
        if ((flags & (1U << 2)) == 0U) return;

        uint32_t cmd_phys = mbi[4]; /* Multiboot v1 cmdline field at offset +16 */
        g_MbCmdPhys64 = cmd_phys;
        if (cmd_phys < 0x1000U || cmd_phys > 0xFFFF0000U) return;

        const volatile char *src = (const volatile char *)(uintptr_t)(0xFFFF800000000000ULL + (uint64_t)cmd_phys);
        size_t n = 0;
        while (n + 1 < sizeof(g_BootCmdline64)) {
            char c = src[n];
            if (c == '\0') break;
            g_BootCmdline64[n++] = c;
        }
        g_BootCmdline64[n] = '\0';
    } else if (multiboot_magic == (uint64_t)MULTIBOOT2_BOOTLOADER_MAGIC) {
        const void *mb2_va = (const void *)(uintptr_t)(0xFFFF800000000000ULL + mbi_phys);
        if (!Mb2ParseInfo(mb2_va, 65536U, &g_Mb2Info64)) return;
        g_MbFlags64 = g_Mb2Info64.TagCount;
        if (g_Mb2Info64.HasCmdline) {
            size_t n = 0;
            while (n + 1 < sizeof(g_BootCmdline64) && g_Mb2Info64.Cmdline[n]) {
                g_BootCmdline64[n] = g_Mb2Info64.Cmdline[n];
                n++;
            }
            g_BootCmdline64[n] = '\0';
        }
        if (g_Mb2Info64.HasFramebuffer &&
            g_Mb2Info64.FbType == MB2_FB_TYPE_RGB &&
            g_Mb2Info64.FbBpp == 32U) {
            GopFbRegisterBootFramebuffer(g_Mb2Info64.FbAddr,
                                         g_Mb2Info64.FbWidth,
                                         g_Mb2Info64.FbHeight,
                                         g_Mb2Info64.FbPitch,
                                         g_Mb2Info64.FbBpp);
        }
        if (g_Mb2Info64.HasAcpiRsdp) {
            AcpiRegisterRsdp(g_Mb2Info64.AcpiRsdtOrXsdtAddr,
                             g_Mb2Info64.AcpiRevision,
                             g_Mb2Info64.AcpiOemId);
        }
    } else {
        return;
    }

    if (cmdline_has_token(g_BootCmdline64, "apex_virtio_gpu=fail")) {
        VideoSetVirtioGpuMode(VIDEO_VIRTIO_FAIL);
    } else if (cmdline_has_token(g_BootCmdline64, "apex_virtio_gpu=off")) {
        VideoSetVirtioGpuMode(VIDEO_VIRTIO_OFF);
    }
    if (cmdline_has_token(g_BootCmdline64, "apex_res=1024x768")) {
        g_BootResW64 = 1024U;
        g_BootResH64 = 768U;
    } else if (cmdline_has_token(g_BootCmdline64, "apex_res=1280x720")) {
        g_BootResW64 = 1280U;
        g_BootResH64 = 720U;
    }
    if (cmdline_has_token(g_BootCmdline64, "apex_mode=release")) {
        g_BootMode64 = APEX_BOOT_RELEASE;
    } else if (cmdline_has_token(g_BootCmdline64, "apex_mode=diag")) {
        g_BootMode64 = APEX_BOOT_DIAG;
        Pe64DbgSetLoadTelemetry(TRUE);
    } else {
        g_BootMode64 = APEX_BOOT_TEST;
    }
}

static PCSTR boot_mode_name64(APEX_BOOT_MODE64 m) {
    if (m == APEX_BOOT_RELEASE) return "release";
    if (m == APEX_BOOT_DIAG)    return "diag";
    return "test";
}

static ULONG verify_release_runtime_files64(void) {
    static const PCSTR kReq[10] = {
        "\\APEX\\SYSTEM.HIV",
        "\\APEX\\KERNEL32.DLL",
        "\\APEX\\MSVCRT.DLL",
        "\\APEX\\USER32.DLL",
        "\\APEX\\GDI32.DLL",
        "\\APEX\\EXTM28.EXE",
        "\\APEX\\MD2HTML.EXE",
        "\\APEX\\MINIGZIP.EXE",
        "\\APEX\\XXD.EXE",
        "\\APEX\\M27DOC.MD"
    };
    if (!Fat32IsMounted()) {
        Hal64Puts("[RELEASE64] MISSING disk=FAT32_NOT_MOUNTED\n");
        Hal64Puts("[RELEASE64] RUNTIME_CHECK ok=0/10 missing=10\n");
        g_ReleaseMissingCount64 = 10U;
        ShellSetRuntimeMissingCount(10U);
        return 10U;
    }
    ULONG ok = 0U;
    ULONG missing = 0U;
    for (ULONG i = 0U; i < 10U; ++i) {
        uint8_t *buf = NULL;
        SIZE_T   sz  = 0U;
        if (NT_SUCCESS(Fat32ReadWholeFile(kReq[i], &buf, &sz)) && buf && sz > 0U) {
            ExFreePoolWithTag(buf, FAT_POOL_TAG);
            ok++;
        } else {
            if (buf) ExFreePoolWithTag(buf, FAT_POOL_TAG);
            Hal64Puts("[RELEASE64] MISSING path=");
            Hal64Puts(kReq[i]);
            Hal64Puts("\n");
            missing++;
        }
    }
    Hal64Puts("[RELEASE64] RUNTIME_CHECK ok=");
    Hal64PrintDec(ok);
    Hal64Puts("/10 missing=");
    Hal64PrintDec(missing);
    Hal64Puts("\n");
    g_ReleaseMissingCount64 = missing;
    ShellSetRuntimeMissingCount(missing);
    return missing;
}

static void mount_hive_readonly64(void) {
    uint8_t *hiv_buf = NULL;
    SIZE_T   hiv_sz  = 0U;
    if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\SYSTEM.HIV", &hiv_buf, &hiv_sz))) {
        if (NT_SUCCESS(CmLoadHiveFromBuffer(hiv_buf, hiv_sz))) {
            Hal64Puts("[CM64] Mounted \\APEX\\SYSTEM.HIV from FAT32 disk.\n");
        } else {
            Hal64Puts("[RELEASE64] WARN: failed to parse \\APEX\\SYSTEM.HIV\n");
        }
        ExFreePoolWithTag(hiv_buf, FAT_POOL_TAG);
    } else {
        Hal64Puts("[RELEASE64] MISSING path=\\APEX\\SYSTEM.HIV\n");
    }
}

static NTSTATUS launch_disk_pe64_ex(PCSTR path, NTSTATUS *out_exit) {
    uint8_t *pe_buf = NULL;
    SIZE_T   pe_sz  = 0;
    NTSTATUS fs_st = Fat32ReadWholeFile(path, &pe_buf, &pe_sz);
    if (!NT_SUCCESS(fs_st)) {
        Hal64Puts("[FS64] Could not load ");
        Hal64Puts(path);
        Hal64Puts(" from FAT32 disk.\n");
        return fs_st;
    }
    char pe_sha[65];
    Pe64FormatSha256(pe_buf, pe_sz, pe_sha);
    Hal64Puts("[PS64] Loaded PE bytes path=");
    Hal64Puts(path);
    Hal64Puts(" bytes=");
    Hal64PrintDec((uint64_t)pe_sz);
    Hal64Puts(" sha256=");
    Hal64Puts(pe_sha);
    Hal64Puts("\n");
    NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
    NTSTATUS run_st = Ps64RunNativePeImage(pe_buf, pe_sz, path, &exit_st);
    ExFreePoolWithTag(pe_buf, FAT_POOL_TAG);
    Hal64Puts("[PS64] "); Hal64Puts(path);
    Hal64Puts(" exited with NTSTATUS=");
    Hal64PrintHex((uint64_t)(uint32_t)exit_st);
    Hal64Puts("\n");
    if (out_exit) *out_exit = exit_st;
    return run_st;
}

static void launch_disk_pe64(PCSTR path) {
    (void)launch_disk_pe64_ex(path, NULL);
}

static NTSTATUS shell_launch_external_pe64(PCSTR path, NTSTATUS *out_exit, BOOLEAN *out_clean) {
    Hal64Puts("[SHELL_LAUNCH] path=");
    Hal64Puts(path);
    Hal64Puts("\n");

    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();

    uint64_t pg_before = Mm64GetActivePages();
    ULONG    wn_before = Win32kGetActiveWindowCount();
    uint32_t f0 = 0U, p0 = 0U, pr0 = 0U;
    Ps64QueryResourceCounts(&f0, &p0, &pr0);
    uint32_t s0  = Ps64QueryActiveSyncCount();
    uint32_t fn0 = Ps64QueryActiveFindCount();

    NTSTATUS ex_st = STATUS_UNSUCCESSFUL;
    NTSTATUS run_st = launch_disk_pe64_ex(path, &ex_st);

    uint64_t pg_after = Mm64GetActivePages();
    ULONG    wn_after = Win32kGetActiveWindowCount();
    uint32_t f1 = 0U, p1 = 0U, pr1 = 0U;
    Ps64QueryResourceCounts(&f1, &p1, &pr1);
    uint32_t s1  = Ps64QueryActiveSyncCount();
    uint32_t fn1 = Ps64QueryActiveFindCount();

    uint64_t pg_delta = (pg_after >= pg_before) ? (pg_after - pg_before) : (pg_before - pg_after);
    BOOLEAN base_clean = (pg_after == pg_before && wn_after == wn_before &&
                          f1 == f0 && p1 == p0 && pr1 == pr0 && s1 == s0 && fn1 == fn0);

    if (!NT_SUCCESS(run_st)) {
        if (out_exit)  *out_exit  = run_st;
        if (out_clean) *out_clean = base_clean;
        Hal64Puts("[SHELL_LAUNCH_ERR] path=");
        Hal64Puts(path);
        Hal64Puts(" status=");
        Hal64PrintHex((uint64_t)(uint32_t)run_st);
        Hal64Puts(base_clean ? " leaks=0\n" : " leaks=1\n");
        return run_st;
    }

    uint32_t lk_w = 0U, lk_b = 0U, lk_d = 0U, lk_bm = 0U, lk_rg = 0U;
    Win32k64QueryLastProcessGdiLeaks(&lk_w, &lk_b, &lk_d, &lk_bm, &lk_rg);
    BOOLEAN clean = (base_clean && ex_st == STATUS_SUCCESS &&
                     lk_w == 0U && lk_b == 0U && lk_d == 0U && lk_bm == 0U && lk_rg == 0U);
    if (out_exit)  *out_exit  = ex_st;
    if (out_clean) *out_clean = clean;

    Hal64Puts("[SHELL_RETURN] path=");
    Hal64Puts(path);
    Hal64Puts(" exit="); Hal64PrintHex((uint64_t)(uint32_t)ex_st);
    Hal64Puts(" win="); Hal64PrintDec(lk_w);
    Hal64Puts(" brush="); Hal64PrintDec(lk_b);
    Hal64Puts(" dc="); Hal64PrintDec(lk_d);
    Hal64Puts(" bmp="); Hal64PrintDec(lk_bm);
    Hal64Puts(" rgn="); Hal64PrintDec(lk_rg);
    Hal64Puts(" files="); Hal64PrintDec(f1 - f0);
    Hal64Puts(" finds="); Hal64PrintDec(fn1 - fn0);
    Hal64Puts(" pipes="); Hal64PrintDec(p1 - p0);
    Hal64Puts(" procs="); Hal64PrintDec(pr1 - pr0);
    Hal64Puts(" sync="); Hal64PrintDec(s1 - s0);
    Hal64Puts(" pg_delta="); Hal64PrintDec(pg_delta);
    Hal64Puts(" wnd_cnt="); Hal64PrintDec(wn_before);
    Hal64Puts("->"); Hal64PrintDec(wn_after);
    Hal64Puts(clean ? " clean=1\n" : " clean=0\n");
    return run_st;
}

static void build_ring3_test_pe64(uint8_t buf[1024], const uint8_t *code, SIZE_T code_len) {
    for (SIZE_T i = 0; i < 1024U; ++i) buf[i] = 0;
    buf[0] = 'M'; buf[1] = 'Z';
    *(uint32_t *)(buf + 0x3C) = 0x80U;
    buf[0x80] = 'P'; buf[0x81] = 'E';
    *(uint16_t *)(buf + 0x84) = 0x8664U;
    *(uint16_t *)(buf + 0x86) = 1U;
    *(uint16_t *)(buf + 0x94) = 0x00F0U;
    *(uint16_t *)(buf + 0x96) = 0x0022U;
    *(uint16_t *)(buf + 0x98) = 0x020BU;
    *(uint32_t *)(buf + 0xA8) = 0x1000U;
    *(uint64_t *)(buf + 0xB0) = 0x0000000150000000ULL;
    *(uint32_t *)(buf + 0xB8) = 0x1000U;
    *(uint32_t *)(buf + 0xBC) = 0x0200U;
    *(uint32_t *)(buf + 0xD0) = 0x2000U;
    *(uint32_t *)(buf + 0xD4) = 0x0200U;
    *(uint16_t *)(buf + 0xDC) = 3U;
    *(uint32_t *)(buf + 0x104) = 16U;
    buf[0x188] = '.'; buf[0x189] = 't'; buf[0x18A] = 'e'; buf[0x18B] = 'x'; buf[0x18C] = 't';
    *(uint32_t *)(buf + 0x190) = 0x0200U;
    *(uint32_t *)(buf + 0x194) = 0x1000U;
    *(uint32_t *)(buf + 0x198) = 0x0200U;
    *(uint32_t *)(buf + 0x19C) = 0x0200U;
    *(uint32_t *)(buf + 0x1AC) = 0x60000020U; /* Strict RX */
    for (SIZE_T i = 0; i < code_len && i < 512U; ++i) buf[0x200U + i] = code[i];
}


static void copy_ascii(uint8_t *dst, const char *s) {
    while (*s) *dst++ = (uint8_t)*s++;
    *dst = 0;
}

static void build_ring3_import_fail_pe64(uint8_t buf[1536]) {
    for (SIZE_T i = 0; i < 1536U; ++i) buf[i] = 0;
    buf[0] = 'M'; buf[1] = 'Z';
    *(uint32_t *)(buf + 0x3C) = 0x80U;
    buf[0x80] = 'P'; buf[0x81] = 'E';
    *(uint16_t *)(buf + 0x84) = 0x8664U;
    *(uint16_t *)(buf + 0x86) = 2U; /* .text + .idata */
    *(uint16_t *)(buf + 0x94) = 0x00F0U;
    *(uint16_t *)(buf + 0x96) = 0x0022U;
    *(uint16_t *)(buf + 0x98) = 0x020BU;
    *(uint32_t *)(buf + 0xA8) = 0x1000U;
    *(uint64_t *)(buf + 0xB0) = 0x0000000152000000ULL;
    *(uint32_t *)(buf + 0xB8) = 0x1000U;
    *(uint32_t *)(buf + 0xBC) = 0x0200U;
    *(uint32_t *)(buf + 0xD0) = 0x3000U;
    *(uint32_t *)(buf + 0xD4) = 0x0200U;
    *(uint16_t *)(buf + 0xDC) = 3U;
    *(uint32_t *)(buf + 0x104) = 16U;
    /* DataDirectory[1] = Import Directory at RVA 0x2000, Size 60 (2 descs + NULL terminator) */
    *(uint32_t *)(buf + 0x110) = 0x2000U;
    *(uint32_t *)(buf + 0x114) = 60U;

    /* Section 0: .text (RX) */
    buf[0x188] = '.'; buf[0x189] = 't'; buf[0x18A] = 'e'; buf[0x18B] = 'x'; buf[0x18C] = 't';
    *(uint32_t *)(buf + 0x190) = 0x0200U;
    *(uint32_t *)(buf + 0x194) = 0x1000U;
    *(uint32_t *)(buf + 0x198) = 0x0200U;
    *(uint32_t *)(buf + 0x19C) = 0x0200U;
    *(uint32_t *)(buf + 0x1AC) = 0x60000020U;
    buf[0x200] = 0xC3U;

    /* Section 1: .idata (RW) */
    buf[0x1B0] = '.'; buf[0x1B1] = 'i'; buf[0x1B2] = 'd'; buf[0x1B3] = 'a'; buf[0x1B4] = 't'; buf[0x1B5] = 'a';
    *(uint32_t *)(buf + 0x1B8) = 0x0200U;
    *(uint32_t *)(buf + 0x1BC) = 0x2000U;
    *(uint32_t *)(buf + 0x1C0) = 0x0200U;
    *(uint32_t *)(buf + 0x1C4) = 0x0400U;
    *(uint32_t *)(buf + 0x1D4) = 0xC0000040U;

    /* Import Descriptor 0: KERNEL32.DLL!ExitProcess (loads & registers KERNEL32.DLL) */
    *(uint32_t *)(buf + 0x400) = 0x2060U; /* OriginalFirstThunk */
    *(uint32_t *)(buf + 0x40C) = 0x20A0U; /* Name */
    *(uint32_t *)(buf + 0x410) = 0x2080U; /* FirstThunk */
    /* Import Descriptor 1: NOEXIST.DLL!MissingFn (triggers partial-progress import failure) */
    *(uint32_t *)(buf + 0x414) = 0x2070U;
    *(uint32_t *)(buf + 0x420) = 0x20B0U;
    *(uint32_t *)(buf + 0x424) = 0x2090U;
    /* Descriptor 2 at 0x428 is all zeros (NULL terminator) */

    *(uint64_t *)(buf + 0x460) = 0x20C0ULL;
    *(uint64_t *)(buf + 0x470) = 0x20D8ULL;
    copy_ascii(buf + 0x4A0, "KERNEL32.DLL");
    copy_ascii(buf + 0x4B0, "NOEXIST.DLL");
    copy_ascii(buf + 0x4C2, "ExitProcess");
    copy_ascii(buf + 0x4DA, "MissingFn");
}

static BOOLEAN g_BootAllTestsPass64 = FALSE;

static void build_2sec_pe64(uint8_t buf[1536]) {
    for (SIZE_T i = 0; i < 1536U; ++i) buf[i] = 0;
    buf[0] = 'M'; buf[1] = 'Z';
    *(uint32_t *)(buf + 0x3C) = 0x80U;
    *(uint32_t *)(buf + 0x80) = 0x00004550U;
    *(uint16_t *)(buf + 0x84) = 0x8664U;
    *(uint16_t *)(buf + 0x86) = 2U;
    *(uint16_t *)(buf + 0x94) = 0xF0U;
    *(uint16_t *)(buf + 0x96) = 0x0022U;
    *(uint16_t *)(buf + 0x98) = 0x020BU;
    *(uint32_t *)(buf + 0xA8) = 0x1000U;
    *(uint64_t *)(buf + 0xB0) = 0x0000000174100000ULL;
    *(uint32_t *)(buf + 0xB8) = 0x1000U;
    *(uint32_t *)(buf + 0xBC) = 0x200U;
    *(uint32_t *)(buf + 0xD0) = 0x3000U;
    *(uint32_t *)(buf + 0xD4) = 0x200U;
    *(uint16_t *)(buf + 0xDC) = 1U;
    *(uint32_t *)(buf + 0x104) = 16U;

    /* .text at RVA 0x1000 (RX) */
    uint8_t *s0 = buf + 0x188;
    s0[0]='.'; s0[1]='t'; s0[2]='e'; s0[3]='x'; s0[4]='t';
    *(uint32_t *)(s0 + 8)  = 0x200U;
    *(uint32_t *)(s0 + 12) = 0x1000U;
    *(uint32_t *)(s0 + 16) = 0x200U;
    *(uint32_t *)(s0 + 20) = 0x200U;
    *(uint32_t *)(s0 + 36) = 0x60000020U;
    buf[0x200] = 0xC3U;

    /* .data at RVA 0x2000 (RW) */
    uint8_t *s1 = buf + 0x1B0;
    s1[0]='.'; s1[1]='d'; s1[2]='a'; s1[3]='t'; s1[4]='a';
    *(uint32_t *)(s1 + 8)  = 0x200U;
    *(uint32_t *)(s1 + 12) = 0x2000U;
    *(uint32_t *)(s1 + 16) = 0x200U;
    *(uint32_t *)(s1 + 20) = 0x400U;
    *(uint32_t *)(s1 + 36) = 0xC0000040U;
    *(uint32_t *)(buf + 0x400) = 0x12345678U;
}

static BOOLEAN run_adversarial_sweep_tests64(void) {
    uint64_t pages_0 = Mm64GetActivePages();
    uint32_t fail_mask = 0U;

    uint64_t saved_cr3 = 0;
    __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(saved_cr3));
    uint64_t test_cr3 = Mm64CreateAddressSpace();
    if (test_cr3 == 0) return FALSE;
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(test_cr3) : "memory");
    LdrInitialize();

    /* Pre-existing unrelated mappings bracketing a 2 MiB PD boundary (0x180000000) */
    const uint64_t unrel_rw = 0x000000017FF00000ULL;
    const uint64_t unrel_rx = 0x0000000180100000ULL;
    if (!NT_SUCCESS(Mm64AllocUserRegion(unrel_rw, 2U * PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX)) ||
        !NT_SUCCESS(Mm64AllocUserRegion(unrel_rx, 2U * PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX))) {
        fail_mask |= 0x01U;
    } else {
        *(volatile uint64_t *)(uintptr_t)unrel_rw = 0xCAFEBABE12345678ULL;
        *(volatile uint8_t  *)(uintptr_t)unrel_rx = 0xC3U;
        if (!NT_SUCCESS(Mm64ProtectUserRegion(unrel_rx, 2U * PAGE_SIZE, PAGE64_USER))) {
            fail_mask |= 0x02U;
        }
    }

    uint64_t base_pages = Mm64GetActivePages();
    uint64_t pte_rw0 = Mm64QueryPteFlags(unrel_rw);
    uint64_t pte_rx0 = Mm64QueryPteFlags(unrel_rx);

    /* PD-boundary-crossing target: 4 pages [0x17FFFE000, 0x180002000) across 0x180000000 */
    const uint64_t cross_va = 0x000000017FFFE000ULL;

    /* 1. Sweep MM64_FAIL_ALLOC across countdowns 0..15 */
    for (uint32_t c = 0U; c <= 15U; ++c) {
        Mm64InjectFault(MM64_FAIL_ALLOC, c);
        NTSTATUS st = Mm64AllocUserRegion(cross_va, 4U * PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
        Mm64InjectFault(MM64_FAIL_NONE, 0U);
        if (NT_SUCCESS(st)) {
            Mm64FreeUserRegion(cross_va, 4U * PAGE_SIZE);
        }
        if (Mm64GetActivePages() != base_pages ||
            *(volatile uint64_t *)(uintptr_t)unrel_rw != 0xCAFEBABE12345678ULL ||
            Mm64QueryPteFlags(unrel_rw) != pte_rw0 ||
            Mm64QueryPteFlags(unrel_rx) != pte_rx0) {
            fail_mask |= 0x04U;
            break;
        }
    }

    /* 2. Sweep MM64_FAIL_MAP across countdowns 0..5 */
    for (uint32_t c = 0U; c <= 5U; ++c) {
        Mm64InjectFault(MM64_FAIL_MAP, c);
        NTSTATUS st = Mm64AllocUserRegion(cross_va, 4U * PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
        Mm64InjectFault(MM64_FAIL_NONE, 0U);
        if (c < 4U && NT_SUCCESS(st)) { fail_mask |= 0x08U; break; }
        if (NT_SUCCESS(st)) Mm64FreeUserRegion(cross_va, 4U * PAGE_SIZE);
        if (Mm64GetActivePages() != base_pages ||
            *(volatile uint64_t *)(uintptr_t)unrel_rw != 0xCAFEBABE12345678ULL ||
            Mm64QueryPteFlags(unrel_rw) != pte_rw0 ||
            Mm64QueryPteFlags(unrel_rx) != pte_rx0) {
            fail_mask |= 0x10U;
            break;
        }
    }

    /* 3. Sweep MM64_FAIL_PROTECT across countdowns 0..2 on 2-section PE64 (headers, .text, .data) */
    uint8_t pe2[1536];
    PE64_LOADED_IMAGE img2;
    build_2sec_pe64(pe2);
    for (uint32_t c = 0U; c <= 2U; ++c) {
        Mm64InjectFault(MM64_FAIL_PROTECT, c);
        NTSTATUS st = Pe64LoadImage(pe2, sizeof(pe2), &img2);
        Mm64InjectFault(MM64_FAIL_NONE, 0U);
        if (NT_SUCCESS(st) || LdrGetLoadedModuleCount() != 0U ||
            Mm64GetActivePages() != base_pages ||
            *(volatile uint64_t *)(uintptr_t)unrel_rw != 0xCAFEBABE12345678ULL) {
            fail_mask |= 0x20U;
            break;
        }
    }

    /* 4. Raw Pe64LoadImage logical boundary rejections */
    build_2sec_pe64(pe2);
    *(uint32_t *)(pe2 + 0x188 + 12) = 0x0400U; /* .text overlaps page-rounded headers */
    if (NT_SUCCESS(Pe64LoadImage(pe2, sizeof(pe2), &img2))) fail_mask |= 0x40U;

    build_2sec_pe64(pe2);
    *(uint32_t *)(pe2 + 0x1B0 + 8) = 0x2000U; /* .data VirtualSize past SizeOfImage (0x3000) */
    if (NT_SUCCESS(Pe64LoadImage(pe2, sizeof(pe2), &img2))) fail_mask |= 0x40U;

    build_2sec_pe64(pe2);
    *(uint64_t *)(pe2 + 0xB0) = 0x0000000174100100ULL; /* Unaligned ImageBase */
    if (NT_SUCCESS(Pe64LoadImage(pe2, sizeof(pe2), &img2))) fail_mask |= 0x40U;

    if (Mm64GetActivePages() != base_pages) fail_mask |= 0x80U;

    Mm64FreeUserRegion(unrel_rw, 2U * PAGE_SIZE);
    Mm64FreeUserRegion(unrel_rx, 2U * PAGE_SIZE);
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(saved_cr3) : "memory");
    Mm64DestroyAddressSpace(test_cr3);
    if (Mm64GetActivePages() != pages_0) fail_mask |= 0x100U;

    if (fail_mask == 0U) {
        Hal64Puts("[ADV64] Adversarial sweep PASS (alloc 0..15, map 0..5, protect 0..2 across PD boundary, unrelated mappings & raw Pe64 boundaries verified)\n");
        return TRUE;
    }
    Hal64Puts("[ADV64] Adversarial sweep FAIL (mask=");
    Hal64PrintHex(fail_mask);
    Hal64Puts(")\n");
    return FALSE;
}

static BOOLEAN run_rollback_tests64(void) {
    uint64_t pages_0 = Mm64GetActivePages();
    uint32_t fail_mask = 0U;

    uint64_t saved_cr3 = 0;
    __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(saved_cr3));
    uint64_t test_cr3 = Mm64CreateAddressSpace();
    if (test_cr3 == 0) return FALSE;
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(test_cr3) : "memory");
    LdrInitialize();

    uint64_t cr3_base_pages = Mm64GetActivePages();
    uint8_t imp_fail_pe[1536];
    uint8_t prot_fail_pe[1024];
    static const uint8_t ret_stub[] = { 0xC3 };
    build_ring3_import_fail_pe64(imp_fail_pe);
    build_ring3_test_pe64(prot_fail_pe, ret_stub, sizeof(ret_stub));
    PE64_LOADED_IMAGE dummy;

    for (uint32_t iter = 0; iter < 3U; ++iter) {
        /* 1. Alloc failure after partial progress (2 leaf frames + 3 PT frames -> 6th alloc fails) */
        Mm64InjectFault(MM64_FAIL_ALLOC, 5U);
        NTSTATUS st = Mm64AllocUserRegion(0x0000000170000000ULL, 4U * PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
        Mm64InjectFault(MM64_FAIL_NONE, 0U);
        if (NT_SUCCESS(st) || Mm64GetActivePages() != cr3_base_pages) fail_mask |= 0x01U;

        /* 2. Map failure after partial progress (2 pages mapped -> 3rd map fails) */
        Mm64InjectFault(MM64_FAIL_MAP, 2U);
        st = Mm64AllocUserRegion(0x0000000170000000ULL, 4U * PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
        Mm64InjectFault(MM64_FAIL_NONE, 0U);
        if (NT_SUCCESS(st) || Mm64GetActivePages() != cr3_base_pages) fail_mask |= 0x02U;

        /* 3. Import-resolution failure after dynamically loading & registering KERNEL32.DLL */
        st = Pe64LoadImage(imp_fail_pe, sizeof(imp_fail_pe), &dummy);
        if (NT_SUCCESS(st) || Mm64GetActivePages() != cr3_base_pages || LdrGetLoadedModuleCount() != 0U) {
            fail_mask |= 0x04U;
        }

        /* 4. Protection failure after headers succeed & .text protect fails */
        Mm64InjectFault(MM64_FAIL_PROTECT, 1U);
        st = Pe64LoadImage(prot_fail_pe, sizeof(prot_fail_pe), &dummy);
        Mm64InjectFault(MM64_FAIL_NONE, 0U);
        if (NT_SUCCESS(st) || Mm64GetActivePages() != cr3_base_pages || LdrGetLoadedModuleCount() != 0U) {
            fail_mask |= 0x08U;
        }
    }

    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(saved_cr3) : "memory");
    Mm64DestroyAddressSpace(test_cr3);
    if (Mm64GetActivePages() != pages_0) fail_mask |= 0x10U;

    /* 5. Subsequent valid launch after repeated injected failures */
    NTSTATUS post_ex = STATUS_UNSUCCESSFUL;
    NTSTATUS post_r  = launch_disk_pe64_ex("\\APEX\\WIN32HEL.EXE", &post_ex);
    if (!NT_SUCCESS(post_r) || post_ex != STATUS_SUCCESS || Mm64GetActivePages() != pages_0) {
        fail_mask |= 0x20U;
    }

    if (fail_mask == 0U) {
        Hal64Puts("[ROLLBACK64] Partial-failure rollback & PT reclamation PASS (alloc/map/import/protect x3, 0 leaked frames, post-fail WIN32HEL OK)\n");
        return TRUE;
    }
    Hal64Puts("[ROLLBACK64] Partial-failure rollback & PT reclamation FAIL (mask=");
    Hal64PrintHex(fail_mask);
    Hal64Puts(" pages "); Hal64PrintDec(pages_0); Hal64Puts("->"); Hal64PrintDec(Mm64GetActivePages());
    Hal64Puts(")\n");
    return FALSE;
}


typedef struct _KDEPS_SPEC64 {
    PCSTR    Name;
    uint64_t VaBase;
    PCSTR    ExpName;
    uint32_t ExpRva;
    PCSTR    ImpDll0;
    PCSTR    ImpFn0;
    PCSTR    ImpDll1;
    PCSTR    ImpFn1;
    PCSTR    ImpDll2;
    PCSTR    ImpFn2;
} KDEPS_SPEC64;

static const KDEPS_SPEC64 g_KDepsCatalog64[] = {
    { "SELF.DLL",   0x0000000174000000ULL, "SelfFn",   0x0500U, "SELF.DLL",   "SelfFn",   NULL,       NULL,       NULL,       NULL     },
    { "GOOD.DLL",   0x0000000174010000ULL, "GoodFn",   0x0510U, NULL,         NULL,       NULL,       NULL,       NULL,       NULL     },
    { "CYCA.DLL",   0x0000000174020000ULL, "CycAFn",   0x0520U, "BASE.DLL",   "BaseFn",   "GOOD.DLL", "GoodFn",   "CYCB.DLL", "CycBFn" },
    { "CYCB.DLL",   0x0000000174030000ULL, "CycBFn",   0x0530U, "CYCA.DLL",   "CycAFn",   NULL,       NULL,       NULL,       NULL     },
    { "LEAF.DLL",   0x0000000174040000ULL, "LeafFn",   0x0540U, "BASE.DLL",   "BaseFn",   NULL,       NULL,       NULL,       NULL     },
    { "MID.DLL",    0x0000000174050000ULL, "MidFn",    0x0550U, "LEAF.DLL",   "LeafFn",   NULL,       NULL,       NULL,       NULL     },
    { "TOP.DLL",    0x0000000174060000ULL, "TopFn",    0x0560U, "MID.DLL",    "MidFn",    NULL,       NULL,       NULL,       NULL     }
};

static uint32_t g_KDepsCurDepth64 = 0U;
static uint32_t g_KDepsMaxDepth64 = 0U;

static void kdeps_evict64(uintptr_t base, ULONG size) {
    if (base != 0 && size > 0) {
        Mm64FreeUserRegion((uint64_t)base, (SIZE_T)size);
    }
}

static void kdeps_init_pe64(uint8_t *buf, uint32_t exp_rva, uint32_t exp_sz,
                            uint32_t imp_rva, uint32_t imp_sz) {
    for (SIZE_T i = 0; i < PAGE_SIZE; ++i) buf[i] = 0;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)buf;
    dos->e_magic  = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x40;
    uint8_t *nt = buf + 0x40;
    *(uint32_t *)nt = IMAGE_NT_SIGNATURE;
    IMAGE_FILE_HEADER *fh = (IMAGE_FILE_HEADER *)(nt + 4);
    fh->SizeOfOptionalHeader = 0xF0;
    uint8_t *opt = nt + 4 + sizeof(IMAGE_FILE_HEADER);
    *(uint16_t *)opt = 0x020B;
    *(uint32_t *)(opt + 56)  = PAGE_SIZE;
    *(uint32_t *)(opt + 108) = 16;
    IMAGE_DATA_DIRECTORY *dirs = (IMAGE_DATA_DIRECTORY *)(opt + 112);
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress = exp_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_EXPORT].Size           = exp_sz;
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = imp_rva;
    dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].Size           = imp_sz;
}

static void kdeps_build_from_spec64(uint8_t *buf, const KDEPS_SPEC64 *sp) {
    uint32_t imp_cnt = 0U;
    if (sp->ImpDll0) imp_cnt++;
    if (sp->ImpDll1) imp_cnt++;
    if (sp->ImpDll2) imp_cnt++;
    uint32_t exp_rva = sp->ExpName ? 0x200U : 0U;
    uint32_t exp_sz  = sp->ExpName ? 0x100U : 0U;
    uint32_t imp_rva = imp_cnt ? 0x300U : 0U;
    uint32_t imp_sz  = imp_cnt ? (imp_cnt + 1U) * (uint32_t)sizeof(IMAGE_IMPORT_DESCRIPTOR) : 0U;
    kdeps_init_pe64(buf, exp_rva, exp_sz, imp_rva, imp_sz);

    if (sp->ExpName) {
        IMAGE_EXPORT_DIRECTORY *ed = (IMAGE_EXPORT_DIRECTORY *)(buf + 0x200);
        ed->Base                  = 1;
        ed->NumberOfFunctions     = 1;
        ed->NumberOfNames         = 1;
        ed->AddressOfFunctions    = 0x240;
        ed->AddressOfNames        = 0x250;
        ed->AddressOfNameOrdinals = 0x260;
        *(uint32_t *)(buf + 0x240) = sp->ExpRva;
        *(uint32_t *)(buf + 0x250) = 0x270U;
        *(uint16_t *)(buf + 0x260) = 0U;
        copy_ascii(buf + 0x270, sp->ExpName);
    }

    PCSTR dlls[3] = { sp->ImpDll0, sp->ImpDll1, sp->ImpDll2 };
    PCSTR fns[3]  = { sp->ImpFn0,  sp->ImpFn1,  sp->ImpFn2  };
    IMAGE_IMPORT_DESCRIPTOR *desc = (IMAGE_IMPORT_DESCRIPTOR *)(buf + 0x300);
    for (uint32_t i = 0; i < imp_cnt; ++i) {
        uint32_t int_rva  = 0x380U + i * 0x20U;
        uint32_t iat_rva  = 0x400U + i * 0x20U;
        uint32_t name_rva = 0x480U + i * 0x40U;
        uint32_t ibn_rva  = 0x580U + i * 0x40U;
        desc[i].OriginalFirstThunk = int_rva;
        desc[i].Name               = name_rva;
        desc[i].FirstThunk         = iat_rva;
        copy_ascii(buf + name_rva, dlls[i]);
        *(uint64_t *)(buf + int_rva)      = (uint64_t)ibn_rva;
        *(uint64_t *)(buf + int_rva + 8U) = 0ULL;
        copy_ascii(buf + ibn_rva + 2U, fns[i]);
    }
}

static NTSTATUS kdeps_on_demand64(PCSTR dll_name, PAPEX_LDR_MODULE *out_mod) {
    if (!dll_name || !out_mod) return STATUS_INVALID_PARAMETER;
    if (LdrIsModuleLoading(dll_name)) return STATUS_DLL_INIT_FAILED;
    PAPEX_LDR_MODULE existing = LdrFindModuleByName(dll_name);
    if (existing) {
        *out_mod = existing;
        return STATUS_SUCCESS;
    }

    const KDEPS_SPEC64 *sp = NULL;
    for (SIZE_T i = 0; i < sizeof(g_KDepsCatalog64) / sizeof(g_KDepsCatalog64[0]); ++i) {
        if (str_eq(g_KDepsCatalog64[i].Name, dll_name)) { sp = &g_KDepsCatalog64[i]; break; }
    }
    if (!sp) return STATUS_UNSUCCESSFUL;

    PAPEX_LDR_MODULE slot = NULL;
    NTSTATUS st = LdrBeginModuleLoad(dll_name, &slot);
    if (!NT_SUCCESS(st)) return st;
    if (LdrFindModuleByName(dll_name) != NULL || !LdrIsModuleLoading(dll_name)) {
        LdrAbortModuleLoad(slot, NULL);
        return STATUS_UNSUCCESSFUL;
    }

    g_KDepsCurDepth64++;
    if (g_KDepsCurDepth64 > g_KDepsMaxDepth64) g_KDepsMaxDepth64 = g_KDepsCurDepth64;

    st = Mm64AllocUserRegion(sp->VaBase, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
    if (!NT_SUCCESS(st)) {
        g_KDepsCurDepth64--;
        LdrAbortModuleLoad(slot, NULL);
        return st;
    }
    kdeps_build_from_spec64((uint8_t *)(uintptr_t)sp->VaBase, sp);

    APEX_LDR_SNAPSHOT snap;
    LdrSnapshotState(&snap);

    ULONG bound = 0;
    st = LdrResolveImportsEx((uintptr_t)sp->VaBase, PAGE_SIZE, kdeps_on_demand64, &bound);
    if (!NT_SUCCESS(st)) {
        LdrRollbackState(&snap, kdeps_evict64);
        LdrAbortModuleLoad(slot, NULL);
        Mm64FreeUserRegion(sp->VaBase, PAGE_SIZE);
        g_KDepsCurDepth64--;
        return st;
    }

    st = LdrCommitModuleLoad(slot, (uintptr_t)sp->VaBase, 0, PAGE_SIZE, TRUE);
    if (!NT_SUCCESS(st)) {
        LdrRollbackState(&snap, kdeps_evict64);
        LdrAbortModuleLoad(slot, NULL);
        Mm64FreeUserRegion(sp->VaBase, PAGE_SIZE);
        g_KDepsCurDepth64--;
        return st;
    }

    g_KDepsCurDepth64--;
    *out_mod = slot;
    return STATUS_SUCCESS;
}

static BOOLEAN run_dependency_edge_tests64(void) {
    uint64_t pages_0 = Mm64GetActivePages();
    uint32_t fail_mask = 0U;

    uint64_t saved_cr3 = 0;
    __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(saved_cr3));
    uint64_t test_cr3 = Mm64CreateAddressSpace();
    if (test_cr3 == 0) return FALSE;
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(test_cr3) : "memory");
    LdrInitialize();

    /* Map pre-existing baseline module BASE.DLL with one zero-RVA export + one valid export */
    const uint64_t base_va = 0x0000000173000000ULL;
    NTSTATUS st = Mm64AllocUserRegion(base_va, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX);
    if (!NT_SUCCESS(st)) {
        fail_mask |= 0x01U;
    } else {
        uint8_t *b = (uint8_t *)(uintptr_t)base_va;
        kdeps_init_pe64(b, 0x200U, 0x100U, 0U, 0U);
        IMAGE_EXPORT_DIRECTORY *ed = (IMAGE_EXPORT_DIRECTORY *)(b + 0x200);
        ed->Base = 1; ed->NumberOfFunctions = 2; ed->NumberOfNames = 2;
        ed->AddressOfFunctions = 0x240; ed->AddressOfNames = 0x250; ed->AddressOfNameOrdinals = 0x260;
        *(uint32_t *)(b + 0x240) = 0x0000U; /* Zero-RVA slot (ordinal 1) */
        *(uint32_t *)(b + 0x244) = 0x0500U; /* Valid slot (ordinal 2) */
        *(uint32_t *)(b + 0x250) = 0x270U;
        *(uint32_t *)(b + 0x254) = 0x280U;
        *(uint16_t *)(b + 0x260) = 0U;
        *(uint16_t *)(b + 0x262) = 1U;
        copy_ascii(b + 0x270, "ZeroFn");
        copy_ascii(b + 0x280, "BaseFn");

        PAPEX_LDR_MODULE base_mod = NULL;
        st = LdrRegisterModule("BASE.DLL", (uintptr_t)base_va, 0, PAGE_SIZE, TRUE, &base_mod);
        uint64_t base_pages = Mm64GetActivePages();
        if (!NT_SUCCESS(st) || !base_mod || base_mod->RefCount != 1U) {
            fail_mask |= 0x02U;
        } else {
            /* 1. Reject zero-RVA export by name & ordinal; accept valid BaseFn */
            uintptr_t va = 0;
            if (NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)base_va, PAGE_SIZE, "ZeroFn", &va)) ||
                NT_SUCCESS(LdrGetExportByOrdinalEx((uintptr_t)base_va, PAGE_SIZE, 1, &va)) ||
                !NT_SUCCESS(LdrGetExportByNameEx((uintptr_t)base_va, PAGE_SIZE, "BaseFn", &va)) ||
                va != (uintptr_t)(base_va + 0x0500U)) {
                fail_mask |= 0x04U;
            }

            /* 2. Self-import must reject with STATUS_DLL_INIT_FAILED and 0 leaks */
            PAPEX_LDR_MODULE out_m = NULL;
            g_KDepsCurDepth64 = 0U; g_KDepsMaxDepth64 = 0U;
            st = kdeps_on_demand64("SELF.DLL", &out_m);
            if (st != STATUS_DLL_INIT_FAILED || g_KDepsMaxDepth64 != 1U ||
                LdrGetLoadedModuleCount() != 1U || LdrGetLoadingModuleCount() != 0U ||
                base_mod->RefCount != 1U || Mm64GetActivePages() != base_pages) {
                fail_mask |= 0x08U;
            }

            /* 3. Two-DLL cycle (CYCA -> BASE + GOOD + CYCB -> CYCA) must unwind GOOD/CYCA/CYCB & BASE RefCount */
            g_KDepsCurDepth64 = 0U; g_KDepsMaxDepth64 = 0U;
            st = kdeps_on_demand64("CYCA.DLL", &out_m);
            if (st != STATUS_DLL_INIT_FAILED || g_KDepsMaxDepth64 != 2U ||
                LdrFindModuleByName("GOOD.DLL") != NULL || LdrFindModuleByName("CYCA.DLL") != NULL ||
                LdrFindModuleByName("CYCB.DLL") != NULL || LdrGetLoadedModuleCount() != 1U ||
                LdrGetLoadingModuleCount() != 0U || base_mod->RefCount != 1U ||
                Mm64GetActivePages() != base_pages) {
                fail_mask |= 0x10U;
            }

            /* 4. Normal 3-level chain (TOP -> MID -> LEAF -> BASE) succeeds & rolls back cleanly */
            APEX_LDR_SNAPSHOT ch_snap;
            LdrSnapshotState(&ch_snap);
            g_KDepsCurDepth64 = 0U; g_KDepsMaxDepth64 = 0U;
            st = kdeps_on_demand64("TOP.DLL", &out_m);
            PAPEX_LDR_MODULE mid_m  = LdrFindModuleByName("MID.DLL");
            PAPEX_LDR_MODULE leaf_m = LdrFindModuleByName("LEAF.DLL");
            if (!NT_SUCCESS(st) || !out_m || !mid_m || !leaf_m || g_KDepsMaxDepth64 != 3U ||
                LdrGetLoadedModuleCount() != 4U || LdrGetLoadingModuleCount() != 0U ||
                base_mod->RefCount != 2U ||
                *(uint64_t *)(out_m->ImageBase + 0x400U)  != (uint64_t)(mid_m->ImageBase + 0x0550U) ||
                *(uint64_t *)(mid_m->ImageBase + 0x400U)  != (uint64_t)(leaf_m->ImageBase + 0x0540U) ||
                *(uint64_t *)(leaf_m->ImageBase + 0x400U) != (uint64_t)(base_va + 0x0500U)) {
                fail_mask |= 0x20U;
            }
            LdrRollbackState(&ch_snap, kdeps_evict64);
            if (LdrGetLoadedModuleCount() != 1U || base_mod->RefCount != 1U ||
                Mm64GetActivePages() != base_pages) {
                fail_mask |= 0x40U;
            }
        }
        Mm64FreeUserRegion(base_va, PAGE_SIZE);
    }

    LdrInitialize();
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(saved_cr3) : "memory");
    Mm64DestroyAddressSpace(test_cr3);
    if (Mm64GetActivePages() != pages_0) fail_mask |= 0x80U;

    /* 5. Subsequent valid disk PE launch after failed cyclic loads */
    NTSTATUS post_ex = STATUS_UNSUCCESSFUL;
    NTSTATUS post_r  = launch_disk_pe64_ex("\\APEX\\WIN32HEL.EXE", &post_ex);
    if (!NT_SUCCESS(post_r) || post_ex != STATUS_SUCCESS || Mm64GetActivePages() != pages_0) {
        fail_mask |= 0x100U;
    }

    if (fail_mask == 0U) {
        Hal64Puts("[DEPS64] Loader dependency edge cases PASS (zero-RVA, self-import, 2-DLL cycle, chain, refcount/page unwind, post-fail WIN32HEL OK)\n");
        return TRUE;
    }
    Hal64Puts("[DEPS64] Loader dependency edge cases FAIL (mask=");
    Hal64PrintHex(fail_mask);
    Hal64Puts(" pages "); Hal64PrintDec(pages_0); Hal64Puts("->"); Hal64PrintDec(Mm64GetActivePages());
    Hal64Puts(")\n");
    return FALSE;
}

static BOOLEAN run_wx_transition_tests64(void) {
    uint64_t pages_0 = Mm64GetActivePages();
    /* Fixture 1: Alloc RW+NX @ 0x171000000 -> reject RWX protect -> write payload -> protect RX -> call -> exit 0x1337 */
    static const uint8_t code_wx_exec[] = {
        0x49, 0xBA, 0x00, 0x00, 0x00, 0x71, 0x01, 0x00, 0x00, 0x00,
        0xBA, 0x00, 0x10, 0x00, 0x00,
        0xB8, 0x02, 0x00, 0x00, 0x00,
        0x0F, 0x05,
        0x85, 0xC0, 0x75, 0x3F,
        0x41, 0xB8, 0x06, 0x00, 0x00, 0x00,
        0xB8, 0x09, 0x00, 0x00, 0x00,
        0x0F, 0x05,
        0x85, 0xC0, 0x79, 0x2E,
        0x41, 0xC7, 0x02, 0xB8, 0x37, 0x13, 0x00,
        0x66, 0x41, 0xC7, 0x42, 0x04, 0x00, 0xC3,
        0x41, 0xB8, 0x04, 0x00, 0x00, 0x00,
        0xB8, 0x09, 0x00, 0x00, 0x00,
        0x0F, 0x05,
        0x85, 0xC0, 0x75, 0x0F,
        0x41, 0xFF, 0xD2,
        0x89, 0xC2,
        0x45, 0x31, 0xD2,
        0xB8, 0x03, 0x00, 0x00, 0x00,
        0x0F, 0x05,
        0xBA, 0xAD, 0xDE, 0x00, 0x00,
        0x45, 0x31, 0xD2,
        0xB8, 0x03, 0x00, 0x00, 0x00,
        0x0F, 0x05
    };
    /* Fixture 2: Alloc RW+NX @ 0x171000000 -> write succeeds -> protect RX -> write faults (#PF P|W|U @ RIP+0x27, CR2=0x171000000) */
    static const uint8_t code_wx_ro[] = {
        0x49, 0xBA, 0x00, 0x00, 0x00, 0x71, 0x01, 0x00, 0x00, 0x00,
        0xBA, 0x00, 0x10, 0x00, 0x00,
        0xB8, 0x02, 0x00, 0x00, 0x00,
        0x0F, 0x05,
        0x41, 0xC6, 0x02, 0x42,
        0x41, 0xB8, 0x04, 0x00, 0x00, 0x00,
        0xB8, 0x09, 0x00, 0x00, 0x00,
        0x0F, 0x05,
        0x41, 0xC6, 0x02, 0x90,
        0xBA, 0xAD, 0xDE, 0x00, 0x00,
        0x45, 0x31, 0xD2,
        0xB8, 0x03, 0x00, 0x00, 0x00,
        0x0F, 0x05
    };

    uint8_t pe_buf[1024];
    NTSTATUS ex_exec = STATUS_UNSUCCESSFUL, ex_ro = STATUS_SUCCESS;
    APEX_USER_FAULT_INFO fi_ro;

    build_ring3_test_pe64(pe_buf, code_wx_exec, sizeof(code_wx_exec));
    NTSTATUS r_exec = Ps64RunNativePeImage(pe_buf, sizeof(pe_buf), "wx_trans_exec64.exe", &ex_exec);

    build_ring3_test_pe64(pe_buf, code_wx_ro, sizeof(code_wx_ro));
    NTSTATUS r_ro = Ps64RunNativePeImage(pe_buf, sizeof(pe_buf), "wx_trans_ro64.exe", &ex_ro);
    Ps64GetLastUserFault(&fi_ro);

    BOOLEAN ok = (NT_SUCCESS(r_exec) && ex_exec == (NTSTATUS)0x00001337L &&
                  NT_SUCCESS(r_ro) && ex_ro == STATUS_ACCESS_VIOLATION &&
                  fi_ro.Faulted && fi_ro.Vector == 14ULL &&
                  (fi_ro.ErrCode & 0x07ULL) == 0x07ULL &&
                  fi_ro.Rip == 0x0000000150001027ULL &&
                  fi_ro.Cr2 == 0x0000000171000000ULL &&
                  Mm64GetActivePages() == pages_0);

    if (ok) {
        Hal64Puts("[WXTRANS64] RW+NX->RX transition & effective perm tests PASS (RWX blocked, RX exec=0x1337, post-RX write #PF CR2=0x171000000)\n");
        return TRUE;
    }
    Hal64Puts("[WXTRANS64] RW+NX->RX transition & effective perm tests FAIL (exec=");
    Hal64PrintHex((uint64_t)(uint32_t)ex_exec);
    Hal64Puts(" ro="); Hal64PrintHex((uint64_t)(uint32_t)ex_ro);
    Hal64Puts(" cr2="); Hal64PrintHex(fi_ro.Cr2);
    Hal64Puts(" rip="); Hal64PrintHex(fi_ro.Rip);
    Hal64Puts(")\n");
    return FALSE;
}


static BOOLEAN run_protect_atomicity_tests64(void) {
    uint64_t pages_0 = Mm64GetActivePages();
    BOOLEAN ok = TRUE;

    /* Part 1: Kernel PTE preflight check on mapped-hole-mapped + invalid range boundaries */
    uint64_t saved_cr3 = 0;
    __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(saved_cr3));
    uint64_t test_cr3 = Mm64CreateAddressSpace();
    if (test_cr3 == 0) return FALSE;
    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(test_cr3) : "memory");

    const uint64_t p0 = 0x0000000172000000ULL;
    const uint64_t p2 = 0x0000000172002000ULL;
    if (!NT_SUCCESS(Mm64AllocUserRegion(p0, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX)) ||
        !NT_SUCCESS(Mm64AllocUserRegion(p2, PAGE_SIZE, PAGE64_USER | PAGE64_RW | PAGE64_NX))) {
        ok = FALSE;
    } else {
        uint64_t f0_before = Mm64QueryPteFlags(p0);
        uint64_t f2_before = Mm64QueryPteFlags(p2);
        /* Mapped-hole-mapped must fail AND leave both p0 and p2 PTEs completely unchanged */
        if (NT_SUCCESS(Mm64ProtectUserRegion(p0, 3U * PAGE_SIZE, PAGE64_USER))) ok = FALSE;
        if (Mm64QueryPteFlags(p0) != f0_before || Mm64QueryPteFlags(p2) != f2_before) ok = FALSE;
        /* Invalid boundaries: size=0, low VA, kernel VA, wrap past probe, RWX */
        if (NT_SUCCESS(Mm64ProtectUserRegion(p0, 0U, PAGE64_USER))) ok = FALSE;
        if (NT_SUCCESS(Mm64ProtectUserRegion(0x1000ULL, PAGE_SIZE, PAGE64_USER))) ok = FALSE;
        if (NT_SUCCESS(Mm64ProtectUserRegion(0xFFFF800000000000ULL, PAGE_SIZE, PAGE64_USER))) ok = FALSE;
        if (NT_SUCCESS(Mm64ProtectUserRegion(0x00007FFFFFFEF000ULL, 0x20000U, PAGE64_USER))) ok = FALSE;
        if (NT_SUCCESS(Mm64ProtectUserRegion(p0, PAGE_SIZE, PAGE64_USER | PAGE64_RW))) ok = FALSE;
        if (Mm64QueryPteFlags(p0) != f0_before || Mm64QueryPteFlags(p2) != f2_before) ok = FALSE;
    }

    __asm__ __volatile__ ("movq %0, %%cr3" : : "r"(saved_cr3) : "memory");
    Mm64DestroyAddressSpace(test_cr3);

    /* Part 2: Live Ring 3 effective-access proof (mapped-hole-mapped stays writable, 3-page RX executes 0x2468) */
    static const uint8_t code_prot_atomic[] = {
        0x49, 0xBA, 0x00, 0x00, 0x00, 0x72, 0x01, 0x00, 0x00, 0x00, 0xBA, 0x00,
        0x10, 0x00, 0x00, 0xB8, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x05, 0x85, 0xC0,
        0x0F, 0x85, 0xFE, 0x00, 0x00, 0x00, 0x49, 0xBA, 0x00, 0x20, 0x00, 0x72,
        0x01, 0x00, 0x00, 0x00, 0xBA, 0x00, 0x10, 0x00, 0x00, 0xB8, 0x02, 0x00,
        0x00, 0x00, 0x0F, 0x05, 0x85, 0xC0, 0x0F, 0x85, 0xE0, 0x00, 0x00, 0x00,
        0x49, 0xBA, 0x00, 0x00, 0x00, 0x72, 0x01, 0x00, 0x00, 0x00, 0xBA, 0x00,
        0x30, 0x00, 0x00, 0x41, 0xB8, 0x04, 0x00, 0x00, 0x00, 0xB8, 0x09, 0x00,
        0x00, 0x00, 0x0F, 0x05, 0x85, 0xC0, 0x0F, 0x89, 0xBC, 0x00, 0x00, 0x00,
        0x41, 0xC6, 0x02, 0x33, 0x41, 0x8A, 0x02, 0x3C, 0x33, 0x0F, 0x85, 0xAD,
        0x00, 0x00, 0x00, 0x49, 0xBB, 0x00, 0x20, 0x00, 0x72, 0x01, 0x00, 0x00,
        0x00, 0x41, 0xC6, 0x03, 0x44, 0x41, 0x8A, 0x03, 0x3C, 0x44, 0x0F, 0x85,
        0x94, 0x00, 0x00, 0x00, 0x49, 0xBA, 0x00, 0x10, 0x00, 0x72, 0x01, 0x00,
        0x00, 0x00, 0xBA, 0x00, 0x10, 0x00, 0x00, 0xB8, 0x02, 0x00, 0x00, 0x00,
        0x0F, 0x05, 0x85, 0xC0, 0x75, 0x7A, 0x49, 0xBA, 0x00, 0x00, 0x00, 0x72,
        0x01, 0x00, 0x00, 0x00, 0x41, 0xC7, 0x02, 0xB8, 0x68, 0x24, 0x00, 0x66,
        0x41, 0xC7, 0x42, 0x04, 0x00, 0xC3, 0x49, 0xBB, 0x00, 0x20, 0x00, 0x72,
        0x01, 0x00, 0x00, 0x00, 0x41, 0xC7, 0x03, 0xB8, 0x68, 0x24, 0x00, 0x66,
        0x41, 0xC7, 0x43, 0x04, 0x00, 0xC3, 0x49, 0xBA, 0x00, 0x00, 0x00, 0x72,
        0x01, 0x00, 0x00, 0x00, 0xBA, 0x00, 0x30, 0x00, 0x00, 0x41, 0xB8, 0x04,
        0x00, 0x00, 0x00, 0xB8, 0x09, 0x00, 0x00, 0x00, 0x0F, 0x05, 0x85, 0xC0,
        0x75, 0x2A, 0x41, 0xFF, 0xD2, 0x3D, 0x68, 0x24, 0x00, 0x00, 0x75, 0x20,
        0x49, 0xBA, 0x00, 0x20, 0x00, 0x72, 0x01, 0x00, 0x00, 0x00, 0x41, 0xFF,
        0xD2, 0x3D, 0x68, 0x24, 0x00, 0x00, 0x75, 0x0C, 0x89, 0xC2, 0x45, 0x31,
        0xD2, 0xB8, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x05, 0xBA, 0xAD, 0xDE, 0x00,
        0x00, 0x45, 0x31, 0xD2, 0xB8, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x05
    };
    uint8_t pe_buf[1024];
    NTSTATUS ex_atom = STATUS_UNSUCCESSFUL;
    build_ring3_test_pe64(pe_buf, code_prot_atomic, sizeof(code_prot_atomic));
    NTSTATUS r_atom = Ps64RunNativePeImage(pe_buf, sizeof(pe_buf), "prot_atomic64.exe", &ex_atom);
    if (!NT_SUCCESS(r_atom) || ex_atom != (NTSTATUS)0x00002468L || Mm64GetActivePages() != pages_0) {
        ok = FALSE;
    }

    if (ok) {
        Hal64Puts("[PROT64] Atomic preflight Mm64ProtectUserRegion PASS (mapped-hole-mapped unchanged in Ring3+PTE, 3-page RX exec=0x2468, invalid bounds rejected)\n");
        return TRUE;
    }
    Hal64Puts("[PROT64] Atomic preflight Mm64ProtectUserRegion FAIL (ex=");
    Hal64PrintHex((uint64_t)(uint32_t)ex_atom);
    Hal64Puts(" pages "); Hal64PrintDec(pages_0); Hal64Puts("->"); Hal64PrintDec(Mm64GetActivePages());
    Hal64Puts(")\n");
    return FALSE;
}

static void mount_hive_and_exec_disk64(void) {
    uint8_t *hiv_buf = NULL;
    SIZE_T   hiv_sz  = 0;
    if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\SYSTEM.HIV", &hiv_buf, &hiv_sz))) {
        if (NT_SUCCESS(CmLoadHiveFromBuffer(hiv_buf, hiv_sz))) {
            Hal64Puts("[CM64] Mounted \\APEX\\SYSTEM.HIV from FAT32 disk.\n");
        }
        ExFreePoolWithTag(hiv_buf, FAT_POOL_TAG);
    }
    NTSTATUS native_ex = STATUS_UNSUCCESSFUL;
    NTSTATUS native_run = launch_disk_pe64_ex("\\APEX\\NATIVE.EXE", &native_ex);
    NTSTATUS native_k = Ps64GetLastExitStatus();

    /* End-to-end exit-status regression fixtures:
     * Both issue SYSCALL64_DISPLAY_STRING (touching COM1 0x3F8 in kernel)
     * then reuse %rdx across SYSCALL64_TERMINATE_PROCESS without reloading it. */
    static const uint8_t code_exit_zero[] = {
        0x66, 0xC7, 0x44, 0x24, 0xF8, 0x0D, 0x00, /* mov word ptr [rsp-8], 0x000D ("\r\0") */
        0x4C, 0x8D, 0x54, 0x24, 0xF8,             /* lea r10, [rsp-8] */
        0x31, 0xD2,                               /* xor edx, edx (STATUS_SUCCESS = 0) */
        0x31, 0xC0,                               /* xor eax, eax (SYSCALL64_DISPLAY_STRING) */
        0x0F, 0x05,                               /* syscall */
        0x45, 0x31, 0xD2,                         /* xor r10d, r10d */
        0xB8, 0x03, 0x00, 0x00, 0x00,             /* mov eax, 3 (SYSCALL64_TERMINATE_PROCESS) */
        0x0F, 0x05                                /* syscall (reuses preserved %rdx == 0) */
    };
    static const uint8_t code_exit_nonzero[] = {
        0x66, 0xC7, 0x44, 0x24, 0xF8, 0x0D, 0x00, /* mov word ptr [rsp-8], 0x000D ("\r\0") */
        0x4C, 0x8D, 0x54, 0x24, 0xF8,             /* lea r10, [rsp-8] */
        0xBA, 0x37, 0x13, 0x00, 0xC0,             /* mov edx, 0xC0001337 */
        0x31, 0xC0,                               /* xor eax, eax (SYSCALL64_DISPLAY_STRING) */
        0x0F, 0x05,                               /* syscall */
        0x45, 0x31, 0xD2,                         /* xor r10d, r10d */
        0xB8, 0x03, 0x00, 0x00, 0x00,             /* mov eax, 3 (SYSCALL64_TERMINATE_PROCESS) */
        0x0F, 0x05                                /* syscall (reuses preserved %rdx == 0xC0001337) */
    };
    uint8_t exit_pe[1024];
    NTSTATUS ex_zero = STATUS_UNSUCCESSFUL, ex_nz = STATUS_UNSUCCESSFUL;
    build_ring3_test_pe64(exit_pe, code_exit_zero, sizeof(code_exit_zero));
    NTSTATUS r_zero = Ps64RunNativePeImage(exit_pe, sizeof(exit_pe), "exit_zero64.exe", &ex_zero);
    NTSTATUS k_zero = Ps64GetLastExitStatus();

    build_ring3_test_pe64(exit_pe, code_exit_nonzero, sizeof(code_exit_nonzero));
    NTSTATUS r_nz = Ps64RunNativePeImage(exit_pe, sizeof(exit_pe), "exit_nonzero64.exe", &ex_nz);
    NTSTATUS k_nz = Ps64GetLastExitStatus();

    BOOLEAN exit_ok = (NT_SUCCESS(native_run) && native_ex == STATUS_SUCCESS && native_k == STATUS_SUCCESS &&
                       NT_SUCCESS(r_zero) && ex_zero == STATUS_SUCCESS && k_zero == STATUS_SUCCESS &&
                       NT_SUCCESS(r_nz) && ex_nz == (NTSTATUS)0xC0001337L && k_nz == (NTSTATUS)0xC0001337L);
    if (exit_ok) {
        Hal64Puts("[EXIT64] Native/Zero/NonZero exit-status tests PASS (NATIVE=0x00000000 ZERO=0x00000000 NONZERO=0xC0001337)\n");
    } else {
        Hal64Puts("[EXIT64] Native/Zero/NonZero exit-status tests FAIL (NATIVE=");
        Hal64PrintHex((uint64_t)(uint32_t)native_ex);
        Hal64Puts("/"); Hal64PrintHex((uint64_t)(uint32_t)native_k);
        Hal64Puts(" ZERO="); Hal64PrintHex((uint64_t)(uint32_t)ex_zero);
        Hal64Puts("/"); Hal64PrintHex((uint64_t)(uint32_t)k_zero);
        Hal64Puts(" NONZERO="); Hal64PrintHex((uint64_t)(uint32_t)ex_nz);
        Hal64Puts("/"); Hal64PrintHex((uint64_t)(uint32_t)k_nz);
        Hal64Puts(")\n");
    }

    uint64_t pages_before = Mm64GetActivePages();
    NTSTATUS ex1 = STATUS_UNSUCCESSFUL, ex2 = STATUS_UNSUCCESSFUL;
    NTSTATUS fex_null = STATUS_SUCCESS, fex_ro = STATUS_SUCCESS, fex_nx = STATUS_SUCCESS;

    NTSTATUS r1 = launch_disk_pe64_ex("\\APEX\\WIN32HEL.EXE", &ex1);

    /* Ring 3 fault 1: NULL pointer dereference -> non-present read #PF at CR2=0 */
    static const uint8_t code_null[] = {
        0x31, 0xC0,                         /* xor eax, eax */
        0x8B, 0x00,                         /* mov eax, [rax] (#PF CR2=0, RIP=+2) */
        0xB8, 0x03, 0x00, 0x00, 0x00,       /* mov eax, 3 (SYSCALL64_TERMINATE_PROCESS) */
        0xBA, 0xAD, 0xDE, 0x00, 0x00,       /* mov edx, 0xDEAD (fail sentinel) */
        0x0F, 0x05                          /* syscall */
    };
    /* Ring 3 fault 2: Write into RX .text -> present user write #PF at exact RIP/CR2 (+7) */
    static const uint8_t code_ro[] = {
        0x48, 0x8D, 0x05, 0x00, 0x00, 0x00, 0x00, /* lea rax, [rip+0] (0x150001007) */
        0xC6, 0x00, 0x90,                         /* mov byte ptr [rax], 0x90 (#PF P|W|U @ +7) */
        0xB8, 0x03, 0x00, 0x00, 0x00,             /* mov eax, 3 (if write succeeded -> exit 0xDEAD) */
        0xBA, 0xAD, 0xDE, 0x00, 0x00,             /* mov edx, 0xDEAD */
        0x0F, 0x05                                /* syscall */
    };
    /* Ring 3 fault 3: Execute on RW+NX stack -> present user instr-fetch #PF at stack VA */
    static const uint8_t code_nx[] = {
        0x48, 0x8D, 0x44, 0x24, 0xE0,             /* lea rax, [rsp-32] (stack addr in 0x7FC000..0x800000) */
        /* Write clean SYSCALL64_TERMINATE_PROCESS(0xDEAD) onto stack (succeeds since stack is RW) */
        0xC7, 0x00, 0xB8, 0x03, 0x00, 0x00,       /* mov dword ptr [rax+0], 0x000003B8 (mov eax, 3) */
        0xC7, 0x40, 0x04, 0x00, 0xBA, 0xAD, 0xDE, /* mov dword ptr [rax+4], 0xDEADBA00 */
        0xC7, 0x40, 0x08, 0x00, 0x00, 0x0F, 0x05, /* mov dword ptr [rax+8], 0x050F0000 (syscall) */
        0xFF, 0xE0                                /* jmp rax -> #PF P|U|I/D (0x15) at RIP==CR2==stack */
    };

    uint8_t test_pe[1024];
    APEX_USER_FAULT_INFO fi_null, fi_ro, fi_nx;

    build_ring3_test_pe64(test_pe, code_null, sizeof(code_null));
    NTSTATUS rf_null = Ps64RunNativePeImage(test_pe, sizeof(test_pe), "fault_null64.exe", &fex_null);
    Ps64GetLastUserFault(&fi_null);

    build_ring3_test_pe64(test_pe, code_ro, sizeof(code_ro));
    NTSTATUS rf_ro = Ps64RunNativePeImage(test_pe, sizeof(test_pe), "fault_ro64.exe", &fex_ro);
    Ps64GetLastUserFault(&fi_ro);

    build_ring3_test_pe64(test_pe, code_nx, sizeof(code_nx));
    NTSTATUS rf_nx = Ps64RunNativePeImage(test_pe, sizeof(test_pe), "fault_nx64.exe", &fex_nx);
    Ps64GetLastUserFault(&fi_nx);

    /* Reject RWX PE section (strict W^X loader check) */
    *(uint32_t *)(test_pe + 0x1AC) = 0xE0000020U;
    NTSTATUS rf_rwx = Ps64RunNativePeImage(test_pe, sizeof(test_pe), "reject_rwx64.exe", NULL);

    NTSTATUS r2 = launch_disk_pe64_ex("\\APEX\\WIN32HEL.EXE", &ex2);
    {
        uint8_t *ext_raw = NULL;
        SIZE_T ext_sz = 0;
        if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\EXTHELLO.EXE", &ext_raw, &ext_sz))) {
            ExFreePoolWithTag(ext_raw, FAT_POOL_TAG);
            NTSTATUS ext_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS ext_r  = launch_disk_pe64_ex("\\APEX\\EXTHELLO.EXE", &ext_ex);
            if (NT_SUCCESS(ext_r) && ext_ex == STATUS_SUCCESS) {
                Hal64Puts("[EXTCOMPAT64] External PE32+ exited cleanly with NTSTATUS=0x00000000 (PASS)\n");
            } else {
                Hal64Puts("[EXTCOMPAT64] External PE32+ FAIL\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
        }
    }
    {
        uint8_t *m12_raw = NULL;
        SIZE_T m12_sz = 0;
        if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\EXTM12.EXE", &m12_raw, &m12_sz))) {
            ExFreePoolWithTag(m12_raw, FAT_POOL_TAG);
            uint64_t m12_pages_before = Mm64GetActivePages();
            NTSTATUS m12_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m12_r  = launch_disk_pe64_ex("\\APEX\\EXTM12.EXE", &m12_ex);
            uint64_t m12_pages_after = Mm64GetActivePages();
            ULONG stale_loaded  = LdrGetLoadedModuleCount();
            ULONG stale_loading = LdrGetLoadingModuleCount();
            if (NT_SUCCESS(m12_r) && m12_ex == STATUS_SUCCESS &&
                m12_pages_before == m12_pages_after && stale_loading == 0U) {
                Hal64Puts("[EXTM12_64] External MinGW-w64 Milestone 12 PASS (0 leaked pages, 0 stale modules)\n");
            } else {
                Hal64Puts("[EXTM12_64] External MinGW-w64 Milestone 12 FAIL\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
            (void)stale_loaded;
        }
    }
    {
        uint8_t *m13_raw = NULL;
        SIZE_T m13_sz = 0;
        if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\EXTCKSUM.EXE", &m13_raw, &m13_sz))) {
            uint64_t m13_pages_before = Mm64GetActivePages();
            NTSTATUS m13_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m13_r  = Ps64RunNativePeImageEx(m13_raw, m13_sz, "EXTCKSUM.EXE", "EXTCKSUM.EXE \\APEX\\M13FIX.TXT", &m13_ex);
            ExFreePoolWithTag(m13_raw, FAT_POOL_TAG);
            uint64_t m13_pages_after = Mm64GetActivePages();
            if (NT_SUCCESS(m13_r) && m13_ex == STATUS_SUCCESS && m13_pages_before == m13_pages_after) {
                Hal64Puts("[EXTM13_64] External CRT-linked EXTCKSUM.EXE PASS (0 leaked pages)\n");
            } else {
                Hal64Puts("[EXTM13_64] External CRT-linked EXTCKSUM.EXE FAIL\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
        }
    }
    {
        uint8_t *m16_raw = NULL;
        SIZE_T m16_sz = 0;
        if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\XXD.EXE", &m16_raw, &m16_sz))) {
            uint64_t m16_pages_before = Mm64GetActivePages();
            NTSTATUS m16_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m16_r  = Ps64RunNativePeImageEx(m16_raw, m16_sz, "XXD.EXE", "XXD.EXE \\APEX\\M16FIX.TXT", &m16_ex);
            Hal64Puts("[EXTM16_64] END_OUTPUT\n");
            ExFreePoolWithTag(m16_raw, FAT_POOL_TAG);
            uint64_t m16_pages_after = Mm64GetActivePages();
            if (NT_SUCCESS(m16_r) && m16_ex == STATUS_SUCCESS && m16_pages_before == m16_pages_after) {
                Hal64Puts("[EXTM16_64] Unmodified third-party XXD.EXE PASS (0 leaked pages)\n");
            } else {
                Hal64Puts("[EXTM16_64] Unmodified third-party XXD.EXE FAIL\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
        }
    }
    {
        uint8_t *m17_raw = NULL;
        SIZE_T m17_sz = 0;
        if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\EXTM17.EXE", &m17_raw, &m17_sz))) {
            ExFreePoolWithTag(m17_raw, FAT_POOL_TAG);
            uint64_t m17_pages_before = Mm64GetActivePages();
            NTSTATUS m17_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m17_r  = launch_disk_pe64_ex("\\APEX\\EXTM17.EXE", &m17_ex);
            uint64_t m17_pages_after = Mm64GetActivePages();
            ULONG stale_loading = LdrGetLoadingModuleCount();
            if (NT_SUCCESS(m17_r) && m17_ex == STATUS_SUCCESS &&
                m17_pages_before == m17_pages_after && stale_loading == 0U) {
                Hal64Puts("[EXTM17_64] Preemptive heap & loader concurrency PASS (0 leaked pages, 0 stale modules)\n");
            } else {
                Hal64Puts("[EXTM17_64] Preemptive heap & loader concurrency FAIL\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
        }
        uint8_t *m18_raw = NULL;
        SIZE_T m18_sz = 0;
        if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\EXTM18.EXE", &m18_raw, &m18_sz))) {
            ExFreePoolWithTag(m18_raw, FAT_POOL_TAG);
            /* Detect Boot 2 (fresh-boot persistence check) if M18OUT.TXT already exists on disk */
            uint8_t *probe_out = NULL;
            SIZE_T probe_sz = 0;
            BOOLEAN is_persist_boot = FALSE;
            if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\M18OUT.TXT", &probe_out, &probe_sz))) {
                ExFreePoolWithTag(probe_out, FAT_POOL_TAG);
                is_persist_boot = TRUE;
            }
            uint64_t m18_pages_before = Mm64GetActivePages();
            NTSTATUS m18_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m18_r;
            if (is_persist_boot) {
                uint8_t *pe_buf = NULL;
                SIZE_T pe_sz = 0;
                m18_r = Fat32ReadWholeFile("\\APEX\\EXTM18.EXE", &pe_buf, &pe_sz);
                if (NT_SUCCESS(m18_r)) {
                    m18_r = Ps64RunNativePeImageEx(pe_buf, pe_sz, "EXTM18.EXE",
                                                   "\\APEX\\EXTM18.EXE --verify-persist", &m18_ex);
                    ExFreePoolWithTag(pe_buf, FAT_POOL_TAG);
                }
            } else {
                m18_r = launch_disk_pe64_ex("\\APEX\\EXTM18.EXE", &m18_ex);
            }
            uint64_t m18_pages_after = Mm64GetActivePages();
            if (NT_SUCCESS(m18_r) && m18_ex == STATUS_SUCCESS && m18_pages_before == m18_pages_after) {
                if (is_persist_boot) {
                    Hal64Puts("[EXTM18_64] Fresh-boot FAT32 persistence PASS (0 leaked pages)\n");
                } else {
                    Hal64Puts("[EXTM18_64] Writable FAT32 application file tests PASS (0 leaked pages)\n");
                }
            } else {
                Hal64Puts("[EXTM18_64] Writable FAT32 application file tests FAIL\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
        }
        uint8_t *m19_raw = NULL;
        SIZE_T m19_sz = 0;
        if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\EXTM19.EXE", &m19_raw, &m19_sz))) {
            ExFreePoolWithTag(m19_raw, FAT_POOL_TAG);
            uint64_t m19_pages_before = Mm64GetActivePages();
            NTSTATUS m19_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m19_r  = launch_disk_pe64_ex("\\APEX\\EXTM19.EXE", &m19_ex);
            uint64_t m19_pages_after = Mm64GetActivePages();
            if (NT_SUCCESS(m19_r) && m19_ex == STATUS_SUCCESS && m19_pages_before == m19_pages_after) {
                Hal64Puts("[EXTM19_64] Child processes & dual-CR3 isolation PASS (0 leaked pages)\n");
            } else {
                Hal64Puts("[EXTM19_64] Child processes & dual-CR3 isolation FAIL (pages ");
                Hal64PrintDec(m19_pages_before);
                Hal64Puts("->");
                Hal64PrintDec(m19_pages_after);
                Hal64Puts(")\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
        }
        uint8_t *m24_raw = NULL;
        SIZE_T m24_sz = 0;
        if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\EXTM24.EXE", &m24_raw, &m24_sz))) {
            ExFreePoolWithTag(m24_raw, FAT_POOL_TAG);
            uint64_t m24_pages_before = Mm64GetActivePages();
            NTSTATUS m24_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m24_r  = launch_disk_pe64_ex("\\APEX\\EXTM24.EXE", &m24_ex);
            uint64_t m24_pages_after = Mm64GetActivePages();
            uint32_t m24_files = 0U, m24_pipes = 0U, m24_procs = 0U;
            Ps64QueryResourceCounts(&m24_files, &m24_pipes, &m24_procs);
            uint32_t m24_sync = Ps64QueryActiveSyncCount();
            if (NT_SUCCESS(m24_r) && m24_ex == STATUS_SUCCESS &&
                m24_pages_before == m24_pages_after &&
                m24_sync == 0U && m24_files == 0U && m24_pipes == 0U && m24_procs == 0U) {
                Hal64Puts("[EXTM24_64] Blocking sync & stdin/stdout/stderr redirection PASS (0 leaked sync, 0 leaked pipes, 0 leaked pages)\n");
            } else {
                Hal64Puts("[EXTM24_64] Blocking sync & stdin/stdout/stderr redirection FAIL (pages ");
                Hal64PrintDec(m24_pages_before);
                Hal64Puts("->");
                Hal64PrintDec(m24_pages_after);
                Hal64Puts(" sync=");
                Hal64PrintDec(m24_sync);
                Hal64Puts(" pipes=");
                Hal64PrintDec(m24_pipes);
                Hal64Puts(" files=");
                Hal64PrintDec(m24_files);
                Hal64Puts(" procs=");
                Hal64PrintDec(m24_procs);
                Hal64Puts(")\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
        }
        uint8_t *m25_raw = NULL;
        SIZE_T m25_sz = 0;
        if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\EXTM25.EXE", &m25_raw, &m25_sz))) {
            ExFreePoolWithTag(m25_raw, FAT_POOL_TAG);
            uint8_t *m25_probe = NULL;
            SIZE_T m25_probe_sz = 0;
            BOOLEAN m25_persist = FALSE;
            if (NT_SUCCESS(Fat32ReadWholeFile("\\WORK\\PERSIST.BIN", &m25_probe, &m25_probe_sz))) {
                ExFreePoolWithTag(m25_probe, FAT_POOL_TAG);
                m25_persist = TRUE;
            }
            uint64_t m25_pages_before = Mm64GetActivePages();
            NTSTATUS m25_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m25_r;
            if (m25_persist) {
                uint8_t *pe_buf = NULL;
                SIZE_T pe_sz = 0;
                m25_r = Fat32ReadWholeFile("\\APEX\\EXTM25.EXE", &pe_buf, &pe_sz);
                if (NT_SUCCESS(m25_r)) {
                    m25_r = Ps64RunNativePeImageEx(pe_buf, pe_sz, "EXTM25.EXE",
                                                   "\\APEX\\EXTM25.EXE --verify-persist", &m25_ex);
                    ExFreePoolWithTag(pe_buf, FAT_POOL_TAG);
                }
            } else {
                m25_r = launch_disk_pe64_ex("\\APEX\\EXTM25.EXE", &m25_ex);
            }
            uint64_t m25_pages_after = Mm64GetActivePages();
            uint32_t m25_files = 0U, m25_pipes = 0U, m25_procs = 0U;
            Ps64QueryResourceCounts(&m25_files, &m25_pipes, &m25_procs);
            uint32_t m25_sync  = Ps64QueryActiveSyncCount();
            uint32_t m25_finds = Ps64QueryActiveFindCount();
            if (NT_SUCCESS(m25_r) && m25_ex == STATUS_SUCCESS &&
                m25_pages_before == m25_pages_after &&
                m25_files == 0U && m25_finds == 0U && m25_pipes == 0U &&
                m25_procs == 0U && m25_sync == 0U) {
                if (m25_persist) {
                    Hal64Puts("[EXTM25_64] Fresh-boot FAT32 namespace persistence PASS (0 leaked finds, 0 leaked files, 0 leaked pages)\n");
                } else {
                    Hal64Puts("[EXTM25_64] FAT32 namespace & CRT file operations PASS (0 leaked finds, 0 leaked files, 0 leaked pages)\n");
                }
            } else {
                Hal64Puts("[EXTM25_64] FAT32 namespace & CRT file operations FAIL (pages ");
                Hal64PrintDec(m25_pages_before);
                Hal64Puts("->");
                Hal64PrintDec(m25_pages_after);
                Hal64Puts(" files="); Hal64PrintDec(m25_files);
                Hal64Puts(" finds="); Hal64PrintDec(m25_finds);
                Hal64Puts(" pipes="); Hal64PrintDec(m25_pipes);
                Hal64Puts(" procs="); Hal64PrintDec(m25_procs);
                Hal64Puts(" sync=");  Hal64PrintDec(m25_sync);
                Hal64Puts(")\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
        }
        /* Milestone 27: Third-party unmodified C utility suite (EXTM27.EXE) */
        BOOLEAN m27_ready = TRUE;
        static const char *const m27_req_bins[4] = {
            "\\APEX\\EXTM27.EXE",
            "\\APEX\\MINIGZIP.EXE",
            "\\APEX\\MD2HTML.EXE",
            "\\APEX\\XXD.EXE"
        };
        for (uint32_t m27_i = 0U; m27_i < 4U; ++m27_i) {
            uint8_t *m27_p = NULL;
            SIZE_T m27_psz = 0;
            if (NT_SUCCESS(Fat32ReadWholeFile(m27_req_bins[m27_i], &m27_p, &m27_psz))) {
                ExFreePoolWithTag(m27_p, FAT_POOL_TAG);
            } else {
                m27_ready = FALSE;
                break;
            }
        }
        if (m27_ready) {
            uint8_t *m27_probe = NULL;
            SIZE_T m27_probe_sz = 0;
            BOOLEAN m27_persist = FALSE;
            if (NT_SUCCESS(Fat32ReadWholeFile("\\M27\\MANIFEST.TXT", &m27_probe, &m27_probe_sz))) {
                ExFreePoolWithTag(m27_probe, FAT_POOL_TAG);
                m27_persist = TRUE;
            }
            uint64_t m27_pages_before = Mm64GetActivePages();
            NTSTATUS m27_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m27_r;
            if (m27_persist) {
                uint8_t *pe_buf = NULL;
                SIZE_T pe_sz = 0;
                m27_r = Fat32ReadWholeFile("\\APEX\\EXTM27.EXE", &pe_buf, &pe_sz);
                if (NT_SUCCESS(m27_r)) {
                    m27_r = Ps64RunNativePeImageEx(pe_buf, pe_sz, "EXTM27.EXE",
                                                   "\\APEX\\EXTM27.EXE --verify-persist", &m27_ex);
                    ExFreePoolWithTag(pe_buf, FAT_POOL_TAG);
                }
            } else {
                m27_r = launch_disk_pe64_ex("\\APEX\\EXTM27.EXE", &m27_ex);
            }
            uint64_t m27_pages_after = Mm64GetActivePages();
            uint32_t m27_files = 0U, m27_pipes = 0U, m27_procs = 0U;
            Ps64QueryResourceCounts(&m27_files, &m27_pipes, &m27_procs);
            uint32_t m27_sync  = Ps64QueryActiveSyncCount();
            uint32_t m27_finds = Ps64QueryActiveFindCount();
            if (NT_SUCCESS(m27_r) && m27_ex == STATUS_SUCCESS &&
                m27_pages_before == m27_pages_after &&
                m27_files == 0U && m27_finds == 0U && m27_pipes == 0U &&
                m27_procs == 0U && m27_sync == 0U) {
                if (m27_persist) {
                    Hal64Puts("[EXTM27_64] Fresh-boot third-party utility persistence PASS (0 leaked finds, 0 leaked files, 0 leaked pages)\n");
                } else {
                    Hal64Puts("[EXTM27_64] Third-party utilities (md2html/minigzip/xxd) PASS (0 leaked finds, 0 leaked files, 0 leaked pipes, 0 leaked procs, 0 leaked sync, 0 leaked pages)\n");
                }
            } else {
                Hal64Puts("[EXTM27_64] Third-party utilities FAIL (st=");
                Hal64PrintDec((uint64_t)(uint32_t)m27_r);
                Hal64Puts(" ex="); Hal64PrintDec((uint64_t)(uint32_t)m27_ex);
                Hal64Puts(" pages "); Hal64PrintDec(m27_pages_before);
                Hal64Puts("->"); Hal64PrintDec(m27_pages_after);
                Hal64Puts(" files="); Hal64PrintDec(m27_files);
                Hal64Puts(" finds="); Hal64PrintDec(m27_finds);
                Hal64Puts(" pipes="); Hal64PrintDec(m27_pipes);
                Hal64Puts(" procs="); Hal64PrintDec(m27_procs);
                Hal64Puts(" sync=");  Hal64PrintDec(m27_sync);
                Hal64Puts(")\n");
                r2 = STATUS_UNSUCCESSFUL;
            }
        }
    }
    uint64_t pages_after = Mm64GetActivePages();

    static const uint8_t bad_pe[16] = { 'M', 'Z', 0, 0 };
    PE64_LOADED_IMAGE dummy_pe;
    extern NTSTATUS KiDispatchSyscall64(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    BOOLEAN wx_ok = run_wx_transition_tests64();
    BOOLEAN prot_ok = run_protect_atomicity_tests64();
    BOOLEAN rb_ok = run_rollback_tests64();
    BOOLEAN deps_ok = run_dependency_edge_tests64();
    BOOLEAN adv_ok  = run_adversarial_sweep_tests64();
    Hal64InitPicAndPit(200U);
    BOOLEAN preempt_ok = Ps64RunPreemptiveTest64(g_Preempt64TestBin, sizeof(g_Preempt64TestBin));
    BOOLEAN m32_ok  = NT_SUCCESS(M32RunKernelSelfTest());
    BOOLEAN m33_ok  = NT_SUCCESS(M33RunKernelSelfTest());
    BOOLEAN m34_ok  = M34RunKernelSelfTest();
    BOOLEAN m35_ok  = M35RunKernelSelfTest();
    BOOLEAN m36_ok  = M36RunKernelSelfTest();
    BOOLEAN m37_ok  = M37RunKernelSelfTest();
    BOOLEAN m38_ok  = M38RunKernelSelfTest();
    BOOLEAN m39_ok  = M39RunKernelSelfTest();
    BOOLEAN m41_ok  = M41RunKernelSelfTest();
    BOOLEAN m42_ok  = M42RunKernelSelfTest();
    BOOLEAN sec_ok  = (exit_ok && wx_ok && prot_ok && rb_ok && deps_ok && adv_ok && preempt_ok && m32_ok && m33_ok && m34_ok && m35_ok && m36_ok && m37_ok && m38_ok && m39_ok && m41_ok && m42_ok);
    if (!NT_SUCCESS(r1) || ex1 != STATUS_SUCCESS) sec_ok = FALSE;
    /* Assert exact hardware fault vector, error-code bits, RIP, and CR2 for all 3 fixtures */
    if (!NT_SUCCESS(rf_null) || fex_null != STATUS_ACCESS_VIOLATION ||
        !fi_null.Faulted || fi_null.Vector != 14ULL || fi_null.Rip != 0x0000000150001002ULL || fi_null.Cr2 != 0ULL ||
        (fi_null.ErrCode & 0x05ULL) != 0x04ULL) sec_ok = FALSE;
    if (!NT_SUCCESS(rf_ro) || fex_ro != STATUS_ACCESS_VIOLATION ||
        !fi_ro.Faulted || fi_ro.Vector != 14ULL ||
        (fi_ro.ErrCode & 0x07ULL) != 0x07ULL ||
        fi_ro.Rip != 0x0000000150001007ULL || fi_ro.Cr2 != 0x0000000150001007ULL) sec_ok = FALSE;
    if (!NT_SUCCESS(rf_nx) || fex_nx != STATUS_ACCESS_VIOLATION ||
        !fi_nx.Faulted || fi_nx.Vector != 14ULL ||
        (fi_nx.ErrCode & 0x15ULL) != 0x15ULL ||
        fi_nx.Cr2 < 0x00000000007FC000ULL || fi_nx.Cr2 >= 0x0000000000800000ULL ||
        fi_nx.Rip != fi_nx.Cr2) sec_ok = FALSE;
    if (NT_SUCCESS(rf_rwx)) sec_ok = FALSE;
    if (!NT_SUCCESS(r2) || ex2 != STATUS_SUCCESS) sec_ok = FALSE;
    if (pages_after > pages_before) sec_ok = FALSE;
    if (NT_SUCCESS(Pe64LoadImage(bad_pe, sizeof(bad_pe), &dummy_pe))) sec_ok = FALSE;
    /* Reject RWX allocation directly at VMM layer */
    if (NT_SUCCESS(Mm64AllocUserRegion(0x0000000020000000ULL, PAGE_SIZE, PAGE64_USER | PAGE64_RW))) sec_ok = FALSE;
    if (NT_SUCCESS(KiDispatchSyscall64(SYSCALL64_DISPLAY_STRING, 0xFFFF800000000000ULL, 0, 0, 0))) sec_ok = FALSE;
    if (NT_SUCCESS(KiDispatchSyscall64(SYSCALL64_WRITE_CONSOLE, 0xFFFF800000000000ULL, 16ULL, 0, 0))) sec_ok = FALSE;
    if (NT_SUCCESS(KiDispatchSyscall64(SYSCALL64_ALLOC_VM, 0x00007FFFFFFEF000ULL, 0x20000ULL, 0, 0))) sec_ok = FALSE;

    g_BootAllTestsPass64 = sec_ok;
    if (sec_ok) {
        Hal64Puts("[SEC64] Security & W^X/NX tests PASS (NULL/RO RIP+CR2+ErrCode & NX stack-range verified, RWX blocked, 2x WIN32HEL OK)\n");
    } else {
        Hal64Puts("[SEC64] Security & W^X/NX tests FAIL (pages ");
        Hal64PrintDec(pages_before); Hal64Puts("->"); Hal64PrintDec(pages_after); Hal64Puts(")\n");
    }
}

#ifndef APEX_BUILD_ID
#define APEX_BUILD_ID "unknown"
#endif

static BOOLEAN is_qual_upper_char64(char c) {
    return ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') ? TRUE : FALSE;
}

/* Strictly allow flat uppercase 8.3 .EXE paths directly inside \QUAL\ or \APEX\QT5\ (no traversal or subdirs). */
static BOOLEAN is_valid_qual_pe_path64(PCSTR p) {
    static const char p_qual[] = "\\QUAL\\";
    static const char p_qt5[]  = "\\APEX\\QT5\\";
    if (!p) return FALSE;
    SIZE_T idx = 0U;
    BOOLEAN match_qual = TRUE;
    for (SIZE_T i = 0; i < 6U; ++i) {
        if (p[i] != p_qual[i]) { match_qual = FALSE; break; }
    }
    if (match_qual) {
        idx = 6U;
    } else {
        for (SIZE_T i = 0; i < 10U; ++i) {
            if (p[i] != p_qt5[i]) return FALSE;
        }
        idx = 10U;
    }
    SIZE_T stem_len = 0U;
    while (p[idx] && p[idx] != '.') {
        if (!is_qual_upper_char64(p[idx]) || stem_len >= 8U) return FALSE;
        stem_len++;
        idx++;
    }
    if (stem_len == 0U || p[idx] != '.') return FALSE;
    if (p[idx + 1U] != 'E' || p[idx + 2U] != 'X' || p[idx + 3U] != 'E' || p[idx + 4U] != '\0') {
        return FALSE;
    }
    return TRUE;
}

static void run_prompt64(void) {
    char line[64];
    Hal64Puts("\n[PHASE 8 AMD64 GRAPHICAL SERVER READY] Type 'cmd', 'guiapp', 'gui', or 'help'.\n");

    for (;;) {
        Hal64Puts("apex64-krnl> ");
        size_t len = 0;
        for (;;) {
            char c = Hal64ReadSerialChar();
            if (c == '\r' || c == '\n') {
                Hal64PutChar('\n');
                line[len] = '\0';
                break;
            } else if ((c == '\b' || c == 0x7F) && len > 0) {
                len--;
                Hal64Puts("\b \b");
            } else if (c >= 0x20 && c < 0x7F && len + 1 < sizeof(line)) {
                line[len++] = c;
                Hal64PutChar(c);
            }
        }

        if (len == 0) continue;
        if (str_eq(line, "help")) {
            Hal64Puts("Commands:\n");
            Hal64Puts("  Apps   : cmd, guiapp, gui-release, gui (regression), splash, theme\n");
            Hal64Puts("  Info   : version, clock, release-check, oobe (prototype), setup (dry-run)\n");
            Hal64Puts("  Core   : mem, kpcr, threads, ob, lpc, scm, win32k, shutdown, reboot\n");
            Hal64Puts("  Server : io, disk, ls, reg, sec-test, tjf-test, net, ping, eventlog, sessions\n");
        } else if (str_eq(line, "version")) {
            Hal64Puts("Apex OS v" APEX_VERSION_STRING " (" APEX_PREVIEW_LABEL ") mode=");
            Hal64Puts(boot_mode_name64(g_BootMode64));
            Hal64Puts("\n");
        } else if (str_eq(line, "clock")) {
            static const char *kDays[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
            APEX_RTC_TIME rtc;
            HalReadRtcTime(&rtc);
            if (rtc.Valid) {
                char buf[36];
                buf[0]  = (char)('0' + ((rtc.Year / 1000U) % 10U));
                buf[1]  = (char)('0' + ((rtc.Year / 100U)  % 10U));
                buf[2]  = (char)('0' + ((rtc.Year / 10U)   % 10U));
                buf[3]  = (char)('0' + (rtc.Year % 10U));
                buf[4]  = '-';
                buf[5]  = (char)('0' + (rtc.Month / 10U));
                buf[6]  = (char)('0' + (rtc.Month % 10U));
                buf[7]  = '-';
                buf[8]  = (char)('0' + (rtc.Day / 10U));
                buf[9]  = (char)('0' + (rtc.Day % 10U));
                buf[10] = ' ';
                buf[11] = (char)('0' + (rtc.Hour / 10U));
                buf[12] = (char)('0' + (rtc.Hour % 10U));
                buf[13] = ':';
                buf[14] = (char)('0' + (rtc.Minute / 10U));
                buf[15] = (char)('0' + (rtc.Minute % 10U));
                buf[16] = ':';
                buf[17] = (char)('0' + (rtc.Second / 10U));
                buf[18] = (char)('0' + (rtc.Second % 10U));
                buf[19] = '\0';
                Hal64Puts("[CLOCK] ");
                Hal64Puts(buf);
                Hal64Puts(" UTC (");
                Hal64Puts(kDays[rtc.Weekday % 7U]);
                Hal64Puts(")\n");
            } else {
                Hal64Puts("[CLOCK] RTC read unavailable\n");
            }
        } else if (str_eq(line, "release-check")) {
            (void)verify_release_runtime_files64();
        } else if (str_eq(line, "cmd")) {
            launch_disk_pe64("\\APEX\\CMD.EXE");
        } else if (str_eq(line, "guiapp")) {
            launch_disk_pe64("\\APEX\\GUIAPP.EXE");
        } else if (str_eq(line, "extm20")) {
            if (!VideoGetModeInfo()->HardwareBacked) {
                Hal64Puts("[EXTM20_64] FAIL: BGA hardware framebuffer not active (launch with -vga std)\n");
                g_BootAllTestsPass64 = FALSE;
            } else {
                uint64_t pg_before = Mm64GetActivePages();
                ULONG    wn_before = Win32kGetActiveWindowCount();
                NTSTATUS m20_ex = STATUS_UNSUCCESSFUL;
                NTSTATUS m20_r  = launch_disk_pe64_ex("\\APEX\\EXTM20.EXE", &m20_ex);
                uint32_t lk_w = 0, lk_b = 0, lk_d = 0;
                Win32k64QueryLastProcessLeaks(&lk_w, &lk_b, &lk_d);
                uint64_t pg_after = Mm64GetActivePages();
                ULONG    wn_after = Win32kGetActiveWindowCount();
                if (NT_SUCCESS(m20_r) && m20_ex == STATUS_SUCCESS &&
                    lk_w == 0U && lk_b == 0U && lk_d == 0U &&
                    wn_after == wn_before && pg_after == pg_before) {
                    Hal64Puts("[EXTM20_64] External Ring 3 GUI PASS (0 leaked windows, 0 leaked gdi, 0 leaked pages)\n");
                } else {
                    Hal64Puts("[EXTM20_64] FAIL (st=");
                    Hal64PrintHex((uint64_t)(uint32_t)m20_r);
                    Hal64Puts(" ex="); Hal64PrintHex((uint64_t)(uint32_t)m20_ex);
                    Hal64Puts(" win="); Hal64PrintDec(lk_w);
                    Hal64Puts(" brush="); Hal64PrintDec(lk_b);
                    Hal64Puts(" dc="); Hal64PrintDec(lk_d);
                    Hal64Puts(" wnd_cnt="); Hal64PrintDec(wn_before);
                    Hal64Puts("->"); Hal64PrintDec(wn_after);
                    Hal64Puts(" pg="); Hal64PrintDec(pg_before);
                    Hal64Puts("->"); Hal64PrintDec(pg_after);
                    Hal64Puts(")\n");
                    g_BootAllTestsPass64 = FALSE;
                }
            }
        } else if (str_eq(line, "extm21")) {
            if (!VideoGetModeInfo()->HardwareBacked) {
                Hal64Puts("[EXTM21_64] FAIL: BGA hardware framebuffer not active (launch with -vga std)\n");
                g_BootAllTestsPass64 = FALSE;
            } else {
                uint64_t pg_before = Mm64GetActivePages();
                ULONG    wn_before = Win32kGetActiveWindowCount();
                uint32_t f_before = 0, pi_before = 0, pr_before = 0;
                Ps64QueryResourceCounts(&f_before, &pi_before, &pr_before);
                NTSTATUS m21_ex = STATUS_UNSUCCESSFUL;
                NTSTATUS m21_r  = launch_disk_pe64_ex("\\APEX\\EXTM21.EXE", &m21_ex);
                uint32_t lk_w = 0, lk_b = 0, lk_d = 0;
                Win32k64QueryLastProcessLeaks(&lk_w, &lk_b, &lk_d);
                uint32_t f_after = 0, pi_after = 0, pr_after = 0;
                Ps64QueryResourceCounts(&f_after, &pi_after, &pr_after);
                uint64_t pg_after = Mm64GetActivePages();
                ULONG    wn_after = Win32kGetActiveWindowCount();
                if (NT_SUCCESS(m21_r) && m21_ex == STATUS_SUCCESS &&
                    lk_w == 0U && lk_b == 0U && lk_d == 0U &&
                    wn_after == wn_before &&
                    f_after == f_before && pi_after == pi_before && pr_after == pr_before &&
                    pg_after == pg_before) {
                    Hal64Puts("[EXTM21_64] Integrated XXD+FAT32+GUI workflow PASS (0 leaked windows, 0 leaked gdi, 0 leaked handles, 0 leaked pages)\n");
                } else {
                    Hal64Puts("[EXTM21_64] FAIL (st=");
                    Hal64PrintHex((uint64_t)(uint32_t)m21_r);
                    Hal64Puts(" ex="); Hal64PrintHex((uint64_t)(uint32_t)m21_ex);
                    Hal64Puts(" win="); Hal64PrintDec(lk_w);
                    Hal64Puts(" brush="); Hal64PrintDec(lk_b);
                    Hal64Puts(" dc="); Hal64PrintDec(lk_d);
                    Hal64Puts(" f="); Hal64PrintDec(f_before); Hal64Puts("->"); Hal64PrintDec(f_after);
                    Hal64Puts(" p="); Hal64PrintDec(pi_before); Hal64Puts("->"); Hal64PrintDec(pi_after);
                    Hal64Puts(" pr="); Hal64PrintDec(pr_before); Hal64Puts("->"); Hal64PrintDec(pr_after);
                    Hal64Puts(" pg="); Hal64PrintDec(pg_before); Hal64Puts("->"); Hal64PrintDec(pg_after);
                    Hal64Puts(")\n");
                    g_BootAllTestsPass64 = FALSE;
                }
            }
        } else if (str_eq(line, "extm21-verify")) {
            uint64_t pg_before = Mm64GetActivePages();
            uint32_t f_before = 0, pi_before = 0, pr_before = 0;
            Ps64QueryResourceCounts(&f_before, &pi_before, &pr_before);
            uint8_t *pe_buf = NULL;
            SIZE_T   pe_sz  = 0;
            NTSTATUS m21_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m21_r  = Fat32ReadWholeFile("\\APEX\\EXTM21.EXE", &pe_buf, &pe_sz);
            if (NT_SUCCESS(m21_r)) {
                m21_r = Ps64RunNativePeImageEx(pe_buf, pe_sz, "EXTM21.EXE",
                                               "\\APEX\\EXTM21.EXE --verify-persist", &m21_ex);
                ExFreePoolWithTag(pe_buf, FAT_POOL_TAG);
            }
            uint32_t f_after = 0, pi_after = 0, pr_after = 0;
            Ps64QueryResourceCounts(&f_after, &pi_after, &pr_after);
            uint64_t pg_after = Mm64GetActivePages();
            if (NT_SUCCESS(m21_r) && m21_ex == STATUS_SUCCESS &&
                f_after == f_before && pi_after == pi_before && pr_after == pr_before &&
                pg_after == pg_before) {
                Hal64Puts("[EXTM21_64] Fresh-boot XXD workflow persistence PASS (0 leaked handles, 0 leaked pages)\n");
            } else {
                Hal64Puts("[EXTM21_64] FAIL persist (st=");
                Hal64PrintHex((uint64_t)(uint32_t)m21_r);
                Hal64Puts(" ex="); Hal64PrintHex((uint64_t)(uint32_t)m21_ex);
                Hal64Puts(" f="); Hal64PrintDec(f_before); Hal64Puts("->"); Hal64PrintDec(f_after);
                Hal64Puts(" pg="); Hal64PrintDec(pg_before); Hal64Puts("->"); Hal64PrintDec(pg_after);
                Hal64Puts(")\n");
                g_BootAllTestsPass64 = FALSE;
            }
        } else if (str_eq(line, "extm23")) {
            if (!VideoGetModeInfo()->HardwareBacked) {
                Hal64Puts("[EXTM23_64] FAIL: BGA hardware framebuffer not active (launch with -vga std)\n");
                g_BootAllTestsPass64 = FALSE;
            } else {
                Ps2FlushKeyQueue();
                Ps2ResetMousePosition(400, 300);
                uint64_t pg_before = Mm64GetActivePages();
                ULONG    wn_before = Win32kGetActiveWindowCount();
                NTSTATUS m23_ex = STATUS_UNSUCCESSFUL;
                NTSTATUS m23_r  = launch_disk_pe64_ex("\\APEX\\EXTM23.EXE", &m23_ex);
                uint32_t lk_w = 0, lk_b = 0, lk_d = 0;
                Win32k64QueryLastProcessLeaks(&lk_w, &lk_b, &lk_d);
                uint64_t pg_after = Mm64GetActivePages();
                ULONG    wn_after = Win32kGetActiveWindowCount();
                if (NT_SUCCESS(m23_r) && m23_ex == STATUS_SUCCESS &&
                    lk_w == 0U && lk_b == 0U && lk_d == 0U &&
                    wn_after == wn_before && pg_after == pg_before) {
                    Hal64Puts("[EXTM23_64] Interactive GUI input & routing PASS (0 leaked windows, 0 leaked gdi, 0 leaked pages)\n");
                } else {
                    Hal64Puts("[EXTM23_64] FAIL (st=");
                    Hal64PrintHex((uint64_t)(uint32_t)m23_r);
                    Hal64Puts(" ex="); Hal64PrintHex((uint64_t)(uint32_t)m23_ex);
                    Hal64Puts(" win="); Hal64PrintDec(lk_w);
                    Hal64Puts(" brush="); Hal64PrintDec(lk_b);
                    Hal64Puts(" dc="); Hal64PrintDec(lk_d);
                    Hal64Puts(" wnd_cnt="); Hal64PrintDec(wn_before);
                    Hal64Puts("->"); Hal64PrintDec(wn_after);
                    Hal64Puts(" pg="); Hal64PrintDec(pg_before);
                    Hal64Puts("->"); Hal64PrintDec(pg_after);
                    Hal64Puts(")\n");
                    g_BootAllTestsPass64 = FALSE;
                }
            }
        } else if (str_eq(line, "extm26")) {
            if (!VideoGetModeInfo()->HardwareBacked) {
                Hal64Puts("[EXTM26_64] FAIL: BGA hardware framebuffer not active (launch with -vga std)\n");
                g_BootAllTestsPass64 = FALSE;
            } else {
                Ps2FlushKeyQueue();
                Ps2FlushMouseQueue();
                Ps2ResetMousePosition(400, 300);
                uint64_t pg_before = Mm64GetActivePages();
                ULONG    wn_before = Win32kGetActiveWindowCount();
                NTSTATUS m26_ex = STATUS_UNSUCCESSFUL;
                NTSTATUS m26_r  = launch_disk_pe64_ex("\\APEX\\EXTM26.EXE", &m26_ex);
                uint32_t lk_w = 0, lk_b = 0, lk_d = 0, lk_bm = 0, lk_rg = 0;
                Win32k64QueryLastProcessGdiLeaks(&lk_w, &lk_b, &lk_d, &lk_bm, &lk_rg);
                uint64_t pg_after = Mm64GetActivePages();
                ULONG    wn_after = Win32kGetActiveWindowCount();
                if (NT_SUCCESS(m26_r) && m26_ex == STATUS_SUCCESS &&
                    lk_w == 0U && lk_b == 0U && lk_d == 0U && lk_bm == 0U && lk_rg == 0U &&
                    wn_after == wn_before && pg_after == pg_before) {
                    Hal64Puts("[EXTM26_64] Bitmap GUI & reusable controls PASS (0 leaked windows, 0 leaked brushes, 0 leaked dcs, 0 leaked bitmaps, 0 leaked rgns, 0 leaked pages)\n");
                } else {
                    Hal64Puts("[EXTM26_64] FAIL (st=");
                    Hal64PrintHex((uint64_t)(uint32_t)m26_r);
                    Hal64Puts(" ex="); Hal64PrintHex((uint64_t)(uint32_t)m26_ex);
                    Hal64Puts(" win="); Hal64PrintDec(lk_w);
                    Hal64Puts(" brush="); Hal64PrintDec(lk_b);
                    Hal64Puts(" dc="); Hal64PrintDec(lk_d);
                    Hal64Puts(" bmp="); Hal64PrintDec(lk_bm);
                    Hal64Puts(" rgn="); Hal64PrintDec(lk_rg);
                    Hal64Puts(" wnd_cnt="); Hal64PrintDec(wn_before);
                    Hal64Puts("->"); Hal64PrintDec(wn_after);
                    Hal64Puts(" pg="); Hal64PrintDec(pg_before);
                    Hal64Puts("->"); Hal64PrintDec(pg_after);
                    Hal64Puts(")\n");
                    g_BootAllTestsPass64 = FALSE;
                }
            }
        } else if (str_eq(line, "extm29")) {
            uint64_t pg_before = Mm64GetActivePages();
            ULONG    wn_before = Win32kGetActiveWindowCount();
            NTSTATUS m29_ex = STATUS_UNSUCCESSFUL;
            NTSTATUS m29_r  = launch_disk_pe64_ex("\\APEX\\EXTM29.EXE", &m29_ex);
            uint32_t lk_w = 0, lk_b = 0, lk_d = 0, lk_bm = 0, lk_rg = 0;
            Win32k64QueryLastProcessGdiLeaks(&lk_w, &lk_b, &lk_d, &lk_bm, &lk_rg);
            uint32_t m29_files = 0U, m29_pipes = 0U, m29_procs = 0U;
            Ps64QueryResourceCounts(&m29_files, &m29_pipes, &m29_procs);
            uint32_t m29_sync  = Ps64QueryActiveSyncCount();
            uint32_t m29_finds = Ps64QueryActiveFindCount();
            uint64_t pg_after  = Mm64GetActivePages();
            ULONG    wn_after  = Win32kGetActiveWindowCount();
            if (NT_SUCCESS(m29_r) && m29_ex == STATUS_SUCCESS &&
                lk_w == 0U && lk_b == 0U && lk_d == 0U && lk_bm == 0U && lk_rg == 0U &&
                m29_files == 0U && m29_finds == 0U && m29_pipes == 0U &&
                m29_procs == 0U && m29_sync == 0U &&
                wn_after == wn_before && pg_after == pg_before) {
                Hal64Puts("[EXTM29_64] Release hardening PASS (0 leaked windows, 0 leaked brushes, 0 leaked dcs, 0 leaked bitmaps, 0 leaked rgns, 0 leaked files, 0 leaked finds, 0 leaked pipes, 0 leaked procs, 0 leaked sync, 0 leaked pages)\n");
            } else {
                Hal64Puts("[EXTM29_64] FAIL (st=");
                Hal64PrintHex((uint64_t)(uint32_t)m29_r);
                Hal64Puts(" ex="); Hal64PrintHex((uint64_t)(uint32_t)m29_ex);
                Hal64Puts(" win="); Hal64PrintDec(lk_w);
                Hal64Puts(" brush="); Hal64PrintDec(lk_b);
                Hal64Puts(" dc="); Hal64PrintDec(lk_d);
                Hal64Puts(" bmp="); Hal64PrintDec(lk_bm);
                Hal64Puts(" rgn="); Hal64PrintDec(lk_rg);
                Hal64Puts(" files="); Hal64PrintDec(m29_files);
                Hal64Puts(" finds="); Hal64PrintDec(m29_finds);
                Hal64Puts(" pipes="); Hal64PrintDec(m29_pipes);
                Hal64Puts(" procs="); Hal64PrintDec(m29_procs);
                Hal64Puts(" sync="); Hal64PrintDec(m29_sync);
                Hal64Puts(" wnd_cnt="); Hal64PrintDec(wn_before);
                Hal64Puts("->"); Hal64PrintDec(wn_after);
                Hal64Puts(" pg="); Hal64PrintDec(pg_before);
                Hal64Puts("->"); Hal64PrintDec(pg_after);
                Hal64Puts(")\n");
                g_BootAllTestsPass64 = FALSE;
            }
        } else if (str_eq(line, "extm29-persist")) {
            uint64_t pg_before = Mm64GetActivePages();
            ULONG    wn_before = Win32kGetActiveWindowCount();
            NTSTATUS m29_ex = STATUS_UNSUCCESSFUL;
            uint8_t *pe_buf = NULL;
            SIZE_T   pe_sz  = 0U;
            NTSTATUS m29_r  = Fat32ReadWholeFile("\\APEX\\EXTM29.EXE", &pe_buf, &pe_sz);
            if (NT_SUCCESS(m29_r)) {
                m29_r = Ps64RunNativePeImageEx(pe_buf, pe_sz, "EXTM29.EXE",
                                               "\\APEX\\EXTM29.EXE --verify-persist", &m29_ex);
                ExFreePoolWithTag(pe_buf, FAT_POOL_TAG);
            }
            uint32_t m29_files = 0U, m29_pipes = 0U, m29_procs = 0U;
            Ps64QueryResourceCounts(&m29_files, &m29_pipes, &m29_procs);
            uint32_t m29_sync  = Ps64QueryActiveSyncCount();
            uint32_t m29_finds = Ps64QueryActiveFindCount();
            uint64_t pg_after  = Mm64GetActivePages();
            ULONG    wn_after  = Win32kGetActiveWindowCount();
            if (NT_SUCCESS(m29_r) && m29_ex == STATUS_SUCCESS &&
                m29_files == 0U && m29_finds == 0U && m29_pipes == 0U &&
                m29_procs == 0U && m29_sync == 0U &&
                wn_after == wn_before && pg_after == pg_before) {
                Hal64Puts("[EXTM29_64] Fresh-boot sentinel persistence PASS (0 leaked files, 0 leaked finds, 0 leaked pipes, 0 leaked procs, 0 leaked sync, 0 leaked pages)\n");
            } else {
                Hal64Puts("[EXTM29_64] FAIL persist (st=");
                Hal64PrintHex((uint64_t)(uint32_t)m29_r);
                Hal64Puts(" ex="); Hal64PrintHex((uint64_t)(uint32_t)m29_ex);
                Hal64Puts(" pg="); Hal64PrintDec(pg_before);
                Hal64Puts("->"); Hal64PrintDec(pg_after);
                Hal64Puts(")\n");
                g_BootAllTestsPass64 = FALSE;
            }
        } else if (str_eq(line, "display-mode 1024 768") || str_eq(line, "display-mode 1280 720") || str_eq(line, "display-mode 800 600")) {
            ULONG tw = (line[13] == '1' && line[14] == '0') ? 1024U :
                       (line[13] == '1' && line[14] == '2') ? 1280U : 800U;
            ULONG th = (tw == 1024U) ? 768U : (tw == 1280U) ? 720U : 600U;
            NTSTATUS vst = VideoSetMode(tw, th);
            PVIDEO_MODE_INFO vm = VideoGetModeInfo();
            if (NT_SUCCESS(vst) && vm) {
                Hal64Puts("[M54_DISP] status=OK mode=");
                Hal64PrintDec(vm->Width); Hal64PutChar('x'); Hal64PrintDec(vm->Height);
                Hal64Puts("x32 backend=");
                Hal64Puts((vm->Backend == VideoBackendVirtioGpu2d) ? "virtio-gpu-2d\n" : "bga-lfb\n");
            } else {
                Hal64Puts("[M54_DISP] status=FAILED\n");
            }
        } else if (str_eq(line, "net-dhcp")) {
            NTSTATUS dst = NetLiveDhcpAcquire(4000U);
            APEX_NET_LIVE_INFO ninfo;
            if (NT_SUCCESS(dst) && NT_SUCCESS(NetLiveGetInfo(&ninfo))) {
                Hal64Puts("[M53_DHCP] status=BOUND ip=");
                Hal64PrintDec((ninfo.IpAddr >> 24) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((ninfo.IpAddr >> 16) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((ninfo.IpAddr >> 8)  & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec(ninfo.IpAddr & 0xFFU);
                Hal64Puts(" gw=");
                Hal64PrintDec((ninfo.GatewayIp >> 24) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((ninfo.GatewayIp >> 16) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((ninfo.GatewayIp >> 8)  & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec(ninfo.GatewayIp & 0xFFU);
                Hal64Puts(" dns=");
                Hal64PrintDec((ninfo.DnsServerIp >> 24) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((ninfo.DnsServerIp >> 16) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((ninfo.DnsServerIp >> 8)  & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec(ninfo.DnsServerIp & 0xFFU);
                Hal64Puts("\n");
            } else {
                Hal64Puts("[M53_DHCP] status=ERR st=");
                Hal64PrintHex((uint64_t)(uint32_t)dst);
                Hal64Puts("\n");
            }
        } else if (str_eq(line, "usb-info")) {
            const APEX_USB_INFO *uinfo = UsbGetInfo();
            Hal64Puts("[M54_USB] ctrl="); Hal64PrintDec(uinfo->ControllerFound);
            Hal64Puts(" ports="); Hal64PrintDec(uinfo->MaxPorts);
            Hal64Puts(" devs="); Hal64PrintDec(uinfo->DeviceCount);
            Hal64Puts(" kbd="); Hal64PrintDec(uinfo->HidKbdCount);
            Hal64Puts(" mouse="); Hal64PrintDec(uinfo->HidMouseCount);
            Hal64Puts(" msc="); Hal64PrintDec(uinfo->MassStorageCount);
            Hal64Puts("\n");
            for (ULONG d = 0U; d < uinfo->DeviceCount && d < APEX_USB_MAX_DEVICES; ++d) {
                const APEX_USB_DEV_SUMMARY *dv = &uinfo->Devices[d];
                if (!dv->Present) continue;
                Hal64Puts("[M54_USB_DEV] slot="); Hal64PrintDec(dv->SlotId);
                Hal64Puts(" port="); Hal64PrintDec(dv->PortId);
                Hal64Puts(" kind="); Hal64PrintDec((ULONG)dv->Kind);
                Hal64Puts(" blocks="); Hal64PrintDec((ULONG)dv->BlockCount);
                if (dv->VendorStr[0]) {
                    Hal64Puts(" vendor="); Hal64Puts(dv->VendorStr);
                }
                Hal64Puts("\n");
            }
        } else if (str_eq(line, "usb-test-fat32")) {
            const APEX_USB_INFO *uinfo = UsbGetInfo();
            BOOLEAN ok = FALSE;
            for (ULONG d = 0U; d < uinfo->MassStorageCount; ++d) {
                APEX_BLOCK_DEV *bdev = UsbMscGetBlockDev(d);
                if (!bdev) continue;
                if (NT_SUCCESS(Fat32MountBlockDev(bdev))) {
                    const uint8_t payload[] = "APEX_M54_USB_FAT32_LFN_OK";
                    SIZE_T plen = sizeof(payload) - 1U;
                    NTSTATUS wst = Fat32WriteWholeFile("\\Apex_USB_LongFile_M54.txt", payload, plen, 2U);
                    if (NT_SUCCESS(wst)) {
                        uint8_t *rbuf = NULL;
                        SIZE_T rsz = 0U;
                        if (NT_SUCCESS(Fat32ReadWholeFile("\\Apex_USB_LongFile_M54.txt", &rbuf, &rsz))) {
                            BOOLEAN eq = (rsz == plen);
                            for (SIZE_T i = 0U; eq && i < plen; ++i) {
                                if (rbuf[i] != payload[i]) eq = FALSE;
                            }
                            ExFreePoolWithTag(rbuf, 0x33544146U);
                            if (eq) {
                                ok = TRUE;
                                Hal64Puts("[M54_USB_FAT32] drive="); Hal64PrintDec(d);
                                Hal64Puts(" rw_lfn=PASS\n");
                            }
                        }
                    }
                    Fat32RestorePrimaryVolume();
                    if (ok) break;
                }
            }
            if (!ok) {
                Hal64Puts("[M54_USB_FAT32] rw_lfn=FAIL\n");
            }
        } else if (str_eq(line, "usb-test-ext2")) {
            const APEX_USB_INFO *uinfo = UsbGetInfo();
            BOOLEAN ok = FALSE;
            for (ULONG d = 0U; d < uinfo->MassStorageCount; ++d) {
                APEX_BLOCK_DEV *bdev = UsbMscGetBlockDev(d);
                if (!bdev) continue;
                EXT2_VOLUME vol;
                if (NT_SUCCESS(Ext2Mount(&vol, bdev, FALSE))) {
                    const uint8_t payload[] = "APEX_M54_USB_EXT2_RW_OK";
                    uint32_t plen = (uint32_t)(sizeof(payload) - 1U);
                    uint32_t ino = 0U;
                    NTSTATUS cst = Ext2CreateFile(&vol, "/apex_usb_m54.txt", 0644U, &ino);
                    if (!NT_SUCCESS(cst)) {
                        cst = Ext2Lookup(&vol, "/apex_usb_m54.txt", &ino);
                    }
                    if (NT_SUCCESS(cst) && ino != 0U) {
                        uint32_t wr = 0U, rd = 0U;
                        uint8_t rbuf[64];
                        if (NT_SUCCESS(Ext2Write(&vol, ino, 0ULL, payload, plen, &wr)) && wr == plen &&
                            NT_SUCCESS(Ext2Sync(&vol)) &&
                            NT_SUCCESS(Ext2Read(&vol, ino, 0ULL, rbuf, plen, &rd)) && rd == plen) {
                            BOOLEAN eq = TRUE;
                            for (uint32_t i = 0U; i < plen; ++i) {
                                if (rbuf[i] != payload[i]) eq = FALSE;
                            }
                            if (eq) {
                                ok = TRUE;
                                Hal64Puts("[M54_USB_EXT2] drive="); Hal64PrintDec(d);
                                Hal64Puts(" rw=PASS\n");
                            }
                        }
                    }
                    (void)Ext2Unmount(&vol);
                    if (ok) break;
                }
            }
            if (!ok) {
                Hal64Puts("[M54_USB_EXT2] rw=FAIL\n");
            }
        } else if (str_eq(line, "net-info")) {
            APEX_NET_LIVE_INFO ninfo;
            if (NT_SUCCESS(NetLiveGetInfo(&ninfo))) {
                Hal64Puts("[M53_NET_INFO] hw="); Hal64PrintDec(ninfo.HardwarePresent);
                Hal64Puts(" dhcp="); Hal64PrintDec(ninfo.DhcpBound);
                Hal64Puts(" ip=");
                Hal64PrintDec((ninfo.IpAddr >> 24) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((ninfo.IpAddr >> 16) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((ninfo.IpAddr >> 8)  & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec(ninfo.IpAddr & 0xFFU);
                Hal64Puts(" tx="); Hal64PrintDec(ninfo.TxPackets);
                Hal64Puts(" rx="); Hal64PrintDec(ninfo.RxPackets);
                Hal64Puts("\n");
            }
        } else if (line[0] == 'n' && line[1] == 'e' && line[2] == 't' && line[3] == '-' &&
                   line[4] == 'd' && line[5] == 'n' && line[6] == 's' && line[7] == ' ') {
            uint32_t rip = 0U;
            NTSTATUS rst = NetLiveDnsResolve(&line[8], &rip, 3500U);
            if (NT_SUCCESS(rst)) {
                Hal64Puts("[M53_DNS] host="); Hal64Puts(&line[8]);
                Hal64Puts(" ip=");
                Hal64PrintDec((rip >> 24) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((rip >> 16) & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec((rip >> 8)  & 0xFFU); Hal64PutChar('.');
                Hal64PrintDec(rip & 0xFFU);
                Hal64Puts("\n");
            } else {
                Hal64Puts("[M53_DNS] host="); Hal64Puts(&line[8]);
                Hal64Puts(" status=ERR\n");
            }
        } else if (str_eq(line, "lfn-test")) {
            const uint8_t payload[] = "APEX_M52_WRITABLE_LFN_OK";
            SIZE_T plen = sizeof(payload) - 1U;
            BOOLEAN ok = FALSE;
            if (NT_SUCCESS(Fat32CreateDirectory("\\APEX\\LongDir_M52")) &&
                NT_SUCCESS(Fat32WriteWholeFile("\\APEX\\LongDir_M52\\Apex_Long_File_Test_01.txt",
                                               payload, plen, 2U))) {
                uint8_t *rbuf = NULL;
                SIZE_T rsz = 0U;
                if (NT_SUCCESS(Fat32ReadWholeFile("\\APEX\\LongDir_M52\\Apex_Long_File_Test_01.txt",
                                                  &rbuf, &rsz))) {
                    BOOLEAN eq = (rsz == plen);
                    for (SIZE_T i = 0U; eq && i < plen; ++i) {
                        if (rbuf[i] != payload[i]) eq = FALSE;
                    }
                    ExFreePoolWithTag(rbuf, FAT_POOL_TAG);
                    if (eq &&
                        NT_SUCCESS(Fat32DeleteFile("\\APEX\\LongDir_M52\\Apex_Long_File_Test_01.txt")) &&
                        NT_SUCCESS(Fat32RemoveDirectory("\\APEX\\LongDir_M52"))) {
                        ok = TRUE;
                    }
                }
            }
            Hal64Puts(ok ? "[M52_LFN_TEST] PASS\n" : "[M52_LFN_TEST] FAIL\n");
        } else if (str_eq(line, "win32hello")) {
            launch_disk_pe64("\\APEX\\WIN32HEL.EXE");
        } else if (str_eq(line, "gui")) {
            ShellSetReleaseMode(FALSE);
            ShellRunInteractiveDesktop();
            if (!ShellGetLastExitClean()) {
                g_BootAllTestsPass64 = FALSE;
            }
        } else if (str_eq(line, "gui-release")) {
            ShellSetReleaseMode(TRUE);
            if (VideoGetModeInfo()->HardwareBacked) {
                Win32kCompositeDesktop();
                ShellRunInteractiveDesktop();
                if (!ShellGetLastExitClean()) {
                    g_BootAllTestsPass64 = FALSE;
                }
            }
            Hal64Puts("[QUAL64] DESKTOP_SESSION_DONE clean=");
            Hal64Puts(ShellGetLastExitClean() ? "1\n" : "0\n");
        } else if (str_eq(line, "oobe")) {
            OobeRunGraphicalSetup();
        } else if (str_eq(line, "splash")) {
            Win32kShowSplashScreen();
        } else if (str_eq(line, "theme")) {
            ThemeCycleNext();
            Hal64Puts("[THEME] Active theme: "); Hal64Puts(ThemeGetActive()->Name); Hal64Puts("\n");
            Win32kCompositeDesktop();
        } else if (str_eq(line, "win32k")) {
            Win32kDumpState();
        } else if (str_eq(line, "scm")) {
            ScmDumpServices();
        } else if (str_eq(line, "mem")) {
            Mm64DumpStats();
        } else if (str_eq(line, "kpcr")) {
            PKPCR64 pcr = KeGetPcr64();
            Hal64Puts("KPCR64 (IA32_GS_BASE): Self="); Hal64PrintHex(pcr->Self);
            Hal64Puts(" Syscalls="); Hal64PrintDec(pcr->SystemCalls);
            Hal64Puts(" Ticks="); Hal64PrintDec(pcr->TickCount); Hal64Puts("\n");
        } else if (str_eq(line, "threads")) {
            Ke64DumpThreads();
        } else if (str_eq(line, "ob")) {
            ObDumpNamespace();
        } else if (str_eq(line, "io")) {
            IoDumpDriversAndDevices();
        } else if (str_eq(line, "pci")) {
            PciEnumerateBus();
            PciDumpDevices();
        } else if (str_eq(line, "m32-test")) {
            M32RunKernelSelfTest();
        } else if (str_eq(line, "m33-test")) {
            M33RunKernelSelfTest();
        } else if (str_eq(line, "m34-test")) {
            M34RunKernelSelfTest();
        } else if (str_eq(line, "m35-test")) {
            M35RunKernelSelfTest();
        } else if (str_eq(line, "m36-test")) {
            M36RunKernelSelfTest();
        } else if (str_eq(line, "m37-test")) {
            M37RunKernelSelfTest();
        } else if (str_eq(line, "m38-test")) {
            M38RunKernelSelfTest();
        } else if (str_eq(line, "m39-test")) {
            M39RunKernelSelfTest();
        } else if (str_eq(line, "m41-test")) {
            M41RunKernelSelfTest();
        } else if (str_eq(line, "m42-test")) {
            M42RunKernelSelfTest();
        } else if (str_eq(line, "m44-net-qual")) {
            M44RunNetQual();
        } else if (str_eq(line, "m44-audio-qual")) {
            M44RunAudioQual(FALSE);
        } else if (str_eq(line, "m44-audio-qual mute")) {
            M44RunAudioQual(TRUE);
        } else if (str_eq(line, "inst-gui")) {
            M44RunInteractiveInstaller(0U, 0U);
        } else if (str_eq(line, "inst-gui hold")) {
            M44RunInteractiveInstaller(M44_INST_MODE_HOLD_PROGRESS, 0U);
        } else if (str_eq(line, "inst-gui nopayload")) {
            M44RunInteractiveInstaller(M44_INST_MODE_NO_PAYLOAD, 0U);
        } else if (line[0]=='i' && line[1]=='n' && line[2]=='s' && line[3]=='t' &&
                   line[4]=='-' && line[5]=='g' && line[6]=='u' && line[7]=='i' &&
                   line[8]==' ' && line[9]=='f' && line[10]=='a' && line[11]=='u' &&
                   line[12]=='l' && line[13]=='t' && line[14]==' ') {
            const char *np = line + 15;
            uint32_t fail_n = 0U;
            BOOLEAN valid = (*np >= '0' && *np <= '9') ? TRUE : FALSE;
            while (*np >= '0' && *np <= '9') {
                uint32_t d = (uint32_t)(*np - '0');
                if (fail_n > (0xFFFFFFFFU - d) / 10U) { valid = FALSE; break; }
                fail_n = fail_n * 10U + d;
                np++;
            }
            if (!valid || *np != '\0') {
                Hal64Puts("[M44_INST_FAIL] reason=bad_fault_arg\n");
            } else {
                M44RunInteractiveInstaller(M44_INST_MODE_FAULT_INJECT, fail_n);
            }
        } else if (str_eq(line, "disk")) {
            AtaDumpDiskInfo();
        } else if (str_eq(line, "ls")) {
            Fat32ListDirectory("\\");
            Fat32ListDirectory("\\APEX");
        } else if (str_eq(line, "reg")) {
            CmDumpRegistry();
        } else if (str_eq(line, "lpc")) {
            LpcDumpPorts();
        } else if (str_eq(line, "sec-test")) {
            TjfDriverEntry();
    TjfRunSelfTest();
    SehRunSelfTest();
    ApexRunKernelTestSuite();
    SeRunConformanceTests();
        } else if (str_eq(line, "net")) {
            NetDumpStatus();
        } else if (str_eq(line, "ping")) {
            NetPingGateway();
        } else if (str_eq(line, "eventlog")) {
            EventLogDump();
        } else if (str_eq(line, "tjf-test")) {
            TjfRunSelfTest();
        } else if (str_eq(line, "setup")) {
            SetupRunStage1DryRun();
        } else if (str_eq(line, "shutdown")) {
            AcpiShutdownSystem();
        } else if (str_eq(line, "reboot")) {
            AcpiRebootSystem();
        } else if (str_eq(line, "sessions")) {
            TermsrvDumpSessions();
        } else if (str_eq(line, "boot-info")) {
            PVIDEO_MODE_INFO vm = VideoGetModeInfo();
            PCSTR proto = (g_MbMagic64 == (uint64_t)MULTIBOOT2_BOOTLOADER_MAGIC) ? "multiboot2" : "multiboot1";
            PCSTR fw = g_Mb2Info64.HasEfi64 ? "uefi" : "bios";
            PCSTR fb = "none";
            if (vm) {
                if (vm->Backend == VideoBackendUefiGop) fb = "gop";
                else if (vm->Backend == VideoBackendVirtioGpu2d) fb = "virtio";
                else if (vm->Backend == VideoBackendBga) fb = "bga";
            }
            Hal64Puts("[BOOT_INFO] protocol=");
            Hal64Puts(proto);
            Hal64Puts(" firmware=");
            Hal64Puts(fw);
            Hal64Puts(" fb=");
            Hal64Puts(fb);
            Hal64Puts(" res=");
            Hal64PrintDec(vm ? vm->Width : 0U);
            Hal64Puts("x");
            Hal64PrintDec(vm ? vm->Height : 0U);
            Hal64Puts(" acpi_rev=");
            Hal64PrintDec((ULONG)AcpiGetRsdpRevision());
            Hal64Puts(" oem=");
            Hal64Puts(AcpiGetRsdpOemId());
            Hal64Puts("\n");
        } else if (str_eq(line, "cd-info")) {
            const APEX_ATAPI_INFO *ai = AtapiGetInfo();
            const ISO9660_VOLUME_INFO *vi = Iso9660GetVolumeInfo();
            Hal64Puts("[CDROM] present="); Hal64PrintDec(ai->Present ? 1U : 0U);
            Hal64Puts(" model="); Hal64Puts(ai->Model[0] ? ai->Model : "none");
            Hal64Puts(" iso_mounted="); Hal64PrintDec(vi->Mounted ? 1U : 0U);
            Hal64Puts(" vol="); Hal64Puts(vi->VolumeId[0] ? vi->VolumeId : "none");
            Hal64Puts(" blocks="); Hal64PrintDec(vi->VolumeBlocks);
            Hal64Puts(" blksize="); Hal64PrintDec(vi->LogicalBlockSize);
            Hal64Puts("\n");
        } else if (str_eq(line, "cd-ls") || str_starts_with(line, "cd-ls ")) {
            const char *cpath = str_eq(line, "cd-ls") ? "\\" : (line + 6);
            FAT32_ENUM_ENTRY *ents = (FAT32_ENUM_ENTRY *)ExAllocatePoolWithTag(
                32U * sizeof(FAT32_ENUM_ENTRY), 0x33544146U);
            if (!ents) {
                Hal64Puts("[CDROM] out of memory\n");
            } else {
                ULONG cnt = 0U;
                NTSTATUS st = Iso9660EnumDirectory(cpath, "*", ents, 32U, &cnt);
                if (!NT_SUCCESS(st)) {
                    Hal64Puts("[CDROM] cd-ls failed\n");
                } else {
                    Hal64Puts("[CDROM] ls "); Hal64Puts(cpath);
                    Hal64Puts(" count="); Hal64PrintDec(cnt); Hal64Puts("\n");
                    for (ULONG i = 0U; i < cnt; ++i) {
                        Hal64Puts((ents[i].Attr & 0x10U) ? "  <DIR> " : "  FILE  ");
                        Hal64Puts(ents[i].LongName[0] ? ents[i].LongName : ents[i].Name);
                        Hal64Puts(" ("); Hal64PrintDec(ents[i].FileSize); Hal64Puts("B)\n");
                    }
                }
                ExFreePoolWithTag(ents, 0x33544146U);
            }
        } else if (str_starts_with(line, "cd-cat ")) {
            const char *cpath = line + 7;
            uint8_t *cbuf = NULL;
            SIZE_T csz = 0U;
            NTSTATUS st = Iso9660ReadWholeFile(cpath, &cbuf, &csz);
            if (!NT_SUCCESS(st)) {
                Hal64Puts("[CDROM] cd-cat failed\n");
            } else {
                Hal64Puts("[CDROM] cat "); Hal64Puts(cpath);
                Hal64Puts(" bytes="); Hal64PrintDec((ULONG)csz); Hal64Puts("\n");
                SIZE_T lim = (csz > 512U) ? 512U : csz;
                for (SIZE_T i = 0U; i < lim; ++i) {
                    char ch[2]; ch[0] = (char)cbuf[i]; ch[1] = '\0';
                    Hal64Puts(ch);
                }
                Hal64Puts("\n");
                ExFreePoolWithTag(cbuf, 0x33544146U);
            }
        } else if (str_eq(line, "csprng")) {
            APEX_CSPRNG_INFO info;
            uint8_t sample[8];
            if (NT_SUCCESS(CsprngGenerateBytes(sample, sizeof(sample))) &&
                NT_SUCCESS(CsprngGetInfo(&info))) {
                uint64_t s64 = 0ULL;
                for (int i = 0; i < 8; ++i) s64 = (s64 << 8) | (uint64_t)sample[i];
                Hal64Puts("[CSPRNG] init="); Hal64PrintDec(info.Initialized);
                Hal64Puts(" rdrand="); Hal64PrintDec(info.RdrandAvailable);
                Hal64Puts(" reseeds="); Hal64PrintDec(info.ReseedCount);
                Hal64Puts(" bytes="); Hal64PrintDec(info.BytesGenerated);
                Hal64Puts(" sample="); Hal64PrintHex(s64);
                Hal64Puts("\n");
            }
        } else if (str_eq(line, "sysmon")) {
            APEX_SYSMON_SNAPSHOT snap;
            APEX_PROC_ENTRY ents[APEX_SYSMON_MAX_PROCS];
            uint32_t cnt = 0U;
            if (NT_SUCCESS(SysmonGetSnapshot(&snap))) {
                Hal64Puts("[SYSMON] procs="); Hal64PrintDec(snap.ProcessCount);
                Hal64Puts(" threads="); Hal64PrintDec(snap.ThreadCount);
                Hal64Puts(" pfn="); Hal64PrintDec(snap.ActivePfnPages);
                Hal64Puts(" pool_used="); Hal64PrintDec(snap.PoolUsedBytes);
                Hal64Puts(" shell_exec="); Hal64PrintDec(snap.ShellExecCount);
                Hal64Puts("\n");
            }
            if (NT_SUCCESS(SysmonEnumProcesses(ents, APEX_SYSMON_MAX_PROCS, &cnt))) {
                for (uint32_t i = 0U; i < cnt; ++i) {
                    Hal64Puts("[SYSMON_PROC] pid="); Hal64PrintDec(ents[i].Pid);
                    Hal64Puts(" ppid="); Hal64PrintDec(ents[i].ParentPid);
                    Hal64Puts(" prot="); Hal64PrintDec(ents[i].Protected);
                    Hal64Puts(" ws_kb="); Hal64PrintDec(ents[i].WorkingSetKb);
                    Hal64Puts(" name="); Hal64Puts(ents[i].Name);
                    Hal64Puts("\n");
                }
            }
        } else if (str_eq(line, "run-native64")) {
            NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
            Ps64RunNativePeImage(g_NativePe64Image, sizeof(g_NativePe64Image), "native_hello64.exe", &exit_st);
            Hal64Puts("[PS64] ExitStatus="); Hal64PrintHex((uint64_t)(uint32_t)exit_st); Hal64Puts("\n");
        } else if (line[0] == 'r' && line[1] == 'u' && line[2] == 'n' &&
                   line[3] == '-' && line[4] == 'p' && line[5] == 'e' &&
                   (line[6] == '\0' || line[6] == ' ')) {
            PCSTR arg = (line[6] == ' ') ? &line[7] : "";
            if (g_BootMode64 != APEX_BOOT_DIAG) {
                Hal64Puts("[QUAL64] REJECT reason=not_diag_mode path=");
                Hal64Puts(arg);
                Hal64Puts(" load_status=0x00000000C0000022 exit_status=0x00000000C0000022 entered=0\n");
            } else if (!is_valid_qual_pe_path64(arg)) {
                Hal64Puts("[QUAL64] REJECT reason=invalid_path path=");
                Hal64Puts(arg);
                Hal64Puts(" load_status=0x00000000C000000D exit_status=0x00000000C000000D entered=0\n");
            } else {
                APEX_POOL_STATS pool_pre, pool_post;
                ExResetPoolPeak();
                ExQueryPoolStats(&pool_pre);
                uint64_t pfn_pre = Mm64GetActivePages();
                NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
                (void)SysmonRegisterProcess(1000U, 240U, arg, 256U, FALSE);
                NTSTATUS load_st = launch_disk_pe64_ex(arg, &exit_st);
                SysmonUnregisterProcess(1000U);
                int entered = NT_SUCCESS(load_st) ? 1 : 0;
                ExQueryPoolStats(&pool_post);
                uint64_t pfn_post = Mm64GetActivePages();
                uint32_t q_files = 0U, q_pipes = 0U, q_procs = 0U;
                Ps64QueryResourceCounts(&q_files, &q_pipes, &q_procs);
                uint32_t q_sync = Ps64QueryActiveSyncCount();
                uint32_t q_finds = Ps64QueryActiveFindCount();
                APEX_USER_FAULT_INFO q_flt;
                Ps64GetLastUserFault(&q_flt);
                Hal64Puts("[QUAL64] path=");
                Hal64Puts(arg);
                Hal64Puts(" load_status=");
                Hal64PrintHex((uint64_t)(uint32_t)load_st);
                Hal64Puts(" exit_status=");
                Hal64PrintHex((uint64_t)(uint32_t)exit_st);
                Hal64Puts(" entered=");
                Hal64Puts(entered ? "1\n" : "0\n");
                Hal64Puts("[QUAL64_STATS] path=");
                Hal64Puts(arg);
                Hal64Puts(" pre_pool_live="); Hal64PrintDec((uint64_t)pool_pre.AllocatedBytes);
                Hal64Puts(" post_pool_live="); Hal64PrintDec((uint64_t)pool_post.AllocatedBytes);
                Hal64Puts(" cycle_pool_peak="); Hal64PrintDec((uint64_t)pool_post.PeakAllocatedBytes);
                Hal64Puts(" pool_free="); Hal64PrintDec((uint64_t)pool_post.FreeBytes);
                Hal64Puts(" active_allocs="); Hal64PrintDec((uint64_t)pool_post.ActiveAllocs);
                Hal64Puts(" double_free="); Hal64PrintDec((uint64_t)pool_post.DoubleFreeCount);
                Hal64Puts(" tag_mismatch="); Hal64PrintDec((uint64_t)pool_post.TagMismatchCount);
                Hal64Puts(" pre_pfn="); Hal64PrintDec(pfn_pre);
                Hal64Puts(" post_pfn="); Hal64PrintDec(pfn_post);
                Hal64Puts(" files="); Hal64PrintDec((uint64_t)q_files);
                Hal64Puts(" finds="); Hal64PrintDec((uint64_t)q_finds);
                Hal64Puts(" pipes="); Hal64PrintDec((uint64_t)q_pipes);
                Hal64Puts(" procs="); Hal64PrintDec((uint64_t)q_procs);
                Hal64Puts(" sync="); Hal64PrintDec((uint64_t)q_sync);
                Hal64Puts(" faulted="); Hal64Puts(q_flt.Faulted ? "1" : "0");
                Hal64Puts(" fault_vec="); Hal64PrintHex(q_flt.Vector);
                Hal64Puts(" fault_cr2="); Hal64PrintHex(q_flt.Cr2);
                Hal64Puts("\n");
            }
        } else if (str_eq(line, "ci-exit")) {
            if (g_BootAllTestsPass64) {
                Hal64Puts("[CI64] Guest completion signal: PASS (isa-debug-exit=33)\n");
                __asm__ __volatile__ ("outl %0, %1" : : "a"((uint32_t)0x10U), "Nd"((uint16_t)0xF4U));
            } else {
                Hal64Puts("[CI64] Guest completion signal: FAIL (isa-debug-exit=35)\n");
                __asm__ __volatile__ ("outl %0, %1" : : "a"((uint32_t)0x11U), "Nd"((uint16_t)0xF4U));
            }
        } else if (str_eq(line, "halt")) {
            Hal64Puts("[HAL64] Halting CPU...\n");
            __asm__ __volatile__ ("cli");
            for (;;) __asm__ __volatile__ ("hlt");
        } else {
            Hal64Puts("Unknown command: "); Hal64Puts(line); Hal64Puts("\n");
        }
    }
}

void KiSystemStartup64(uint64_t multiboot_magic, uint64_t mbi_phys, uint64_t kernel_stack_top) {
    parse_multiboot_cmdline64(multiboot_magic, mbi_phys);
    Hal64InitSerial();
    Hal64Puts("\n============================================================\n");
    Hal64Puts("  Apex OS v" APEX_VERSION_STRING " (" APEX_PREVIEW_LABEL ")\n");
    Hal64Puts("  64-bit Long Mode | BGA 800x600x32 | Writable FAT32\n");
    Hal64Puts("============================================================\n");
    if (multiboot_magic == 0x2BADB002ULL) {
        Hal64Puts("[BOOT64] Multiboot v1 -> 4-level PML4 Long Mode verified.\n");
    }
    Hal64Puts("[BOOT64] multiboot_magic=");
    Hal64PrintHex(g_MbMagic64);
    Hal64Puts(" mbi_phys=");
    Hal64PrintHex(g_MbiPhys64);
    Hal64Puts(" flags=");
    Hal64PrintHex((uint64_t)g_MbFlags64);
    Hal64Puts(" cmd_phys=");
    Hal64PrintHex((uint64_t)g_MbCmdPhys64);
    Hal64Puts(" cmdline=\"");
    Hal64Puts(g_BootCmdline64);
    Hal64Puts("\"\n");
    Hal64Puts("[BOOT64] build_id=" APEX_BUILD_ID " version=" APEX_VERSION_STRING "\n");
    if (g_BootMode64 != APEX_BOOT_TEST) {
        Hal64Puts("[RELEASE64] BOOT_MODE=");
        Hal64Puts(boot_mode_name64(g_BootMode64));
        Hal64Puts(" version=" APEX_VERSION_STRING "\n");
    }

    KiInitializeArch64(kernel_stack_top);
    Mm64Initialize(256ULL * 1024ULL * 1024ULL);
    ExInitializePool();
    Ke64InitializeScheduler();

    uint64_t proc_cr3 = Mm64CreateAddressSpace();
    Hal64Puts("[MM64] Created & reclaimed diagnostic CR3 PML4 @ ");
    Hal64PrintHex(proc_cr3);
    Hal64Puts("\n");
    Mm64DestroyAddressSpace(proc_cr3);

    Hal64InitPicAndPit(100U);
    KeLowerIrql64(0);
    __asm__ __volatile__ ("sti");

    ObInitializeObjectManager();
    LdrInitialize();
    K32Initialize();
    IoInitializeManager();
    KiInitializeInterruptAndDpcSubsystem();
    CmInitializeRegistry();
    LpcInitialize();
    EventLogInitialize();
    SeInitializeSecurityMonitor();
    TermsrvInitialize();
    NdisInitialize();
    TcpIpInitialize();
    (void)UsbXhciInitialize();

    Ke64YieldToNextThread();

    BOOLEAN disk_ok = (NT_SUCCESS(AtaDriverEntry()) && NT_SUCCESS(Fat32DriverEntry()));
    if (g_BootMode64 == APEX_BOOT_TEST) {
        if (disk_ok) {
            mount_hive_and_exec_disk64();
        } else {
            NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
            Ps64RunNativePeImage(g_NativePe64Image, sizeof(g_NativePe64Image), "native_hello64.exe", &exit_st);
        }
    } else {
        /* Non-destructive boot: mount hive and verify required runtime files read-only. */
        if (disk_ok) {
            mount_hive_readonly64();
        } else {
            Hal64Puts("[RELEASE64] WARN: ATA/FAT32 disk not mounted; attach the v" APEX_VERSION_STRING " working disk image.\n");
        }
        ULONG miss_cnt = verify_release_runtime_files64();
        g_BootAllTestsPass64 = (BOOLEAN)(disk_ok && miss_cnt == 0U);
        Hal64InitPicAndPit(200U);
    }

    /* Video Miniport (800x600 / 1024x768 / 1280x720 x 32-bpp), PS/2 Input, win32k.sys & Clipboard */
    if (NT_SUCCESS(VideoMiniportInitialize(g_BootResW64, g_BootResH64))) {
        PVIDEO_MODE_INFO vm = VideoGetModeInfo();
        ULONG mw = vm ? vm->Width : g_BootResW64;
        ULONG mh = vm ? vm->Height : g_BootResH64;
        if (vm && vm->Backend == VideoBackendVirtioGpu2d) {
            uint8_t vb = 0, vd = 0, vf = 0;
            VirtioGpuGetPciLocation(&vb, &vd, &vf);
            Hal64Puts("[VIDEO64] backend=virtio-gpu-2d mode=");
            Hal64PrintDec(mw); Hal64PutChar('x'); Hal64PrintDec(mh); Hal64Puts("x32 pci=");
            Hal64PrintDec(vb); Hal64PutChar(':'); Hal64PrintDec(vd); Hal64PutChar('.'); Hal64PrintDec(vf);
            Hal64Puts(" resource_id=1 scanout=0\n");
        } else if (vm && vm->Backend == VideoBackendUefiGop) {
            Hal64Puts("[VIDEO64] backend=uefi-gop mode=");
            Hal64PrintDec(mw); Hal64PutChar('x'); Hal64PrintDec(mh);
            Hal64Puts("x32 lfb=0xFFFF900000000000 fallback_reason=");
            Hal64Puts(VideoGetFallbackReason());
            Hal64Puts("\n");
        } else {
            Hal64Puts("[VIDEO64] backend=bga-lfb mode=");
            Hal64PrintDec(mw); Hal64PutChar('x'); Hal64PrintDec(mh);
            Hal64Puts("x32 lfb=0xFFFF900000000000 fallback_reason=");
            Hal64Puts(VideoGetFallbackReason());
            Hal64Puts("\n");
            Hal64Puts("[VIDEO64] BGA ");
            Hal64PrintDec(mw); Hal64PutChar('x'); Hal64PrintDec(mh);
            Hal64Puts("x32 linear framebuffer mapped at 0xFFFF900000000000.\n");
        }
    } else if (g_BootMode64 == APEX_BOOT_RELEASE) {
        Hal64Puts("[RELEASE64] VIDEO_FALLBACK=headless (boot with -vga std for desktop)\n");
    }
    Ps2InitializeInput(g_BootResW64, g_BootResH64);
    ClipInit();
    SysmonInitialize();
    CsprngInitialize();
    if (NT_SUCCESS(AtapiDriverEntry())) { (void)Iso9660MountAtapi(); }
    Win32kInitialize();
    Win32SubsysInitialize();
    CompatNetRegInitialize();
    ScmInitializeServices();
    ShellRegisterExternalLauncher(shell_launch_external_pe64);

    if (g_BootMode64 == APEX_BOOT_RELEASE) {
        ShellSetReleaseMode(TRUE);
        if (VideoGetModeInfo()->HardwareBacked) {
            Win32kShowSplashScreen();
            Win32kCompositeDesktop();
            ShellRunInteractiveDesktop();
            if (!ShellGetLastExitClean()) {
                g_BootAllTestsPass64 = FALSE;
            }
        }
        Hal64Puts("[RELEASE64] SERIAL_FALLBACK_READY\n");
        run_prompt64();
    } else if (g_BootMode64 == APEX_BOOT_DIAG) {
        ShellSetReleaseMode(TRUE);
        if (VideoGetModeInfo()->HardwareBacked) {
            Win32kShowSplashScreen();
        }
        Hal64Puts("[RELEASE64] DIAGNOSTIC_SHELL_READY version=" APEX_VERSION_STRING "\n");
        run_prompt64();
    }

    ShellSetReleaseMode(FALSE);
    if (VideoGetModeInfo()->HardwareBacked) {
        Win32kShowSplashScreen();
        Win32kCompositeDesktop();
    }

    TjfDriverEntry();
    TjfRunSelfTest();
    SeRunConformanceTests();
    NetDumpStatus();
    Win32kDumpState();

    run_prompt64();
}
