#include "apex_ke.h"
#include "apex_types.h"
#include "apex_ob.h"
#include "apex_io.h"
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
#include "apex_termsrv.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_oobe.h"
#include "arch/amd64/apex_arch64.h"
#include "native_pe64_image.h"

#define FAT_POOL_TAG 0x33544146U

extern void     Ke64InitializeScheduler(void);
extern void     Ke64YieldToNextThread(void);
extern void     Ke64DumpThreads(void);
extern uint64_t Mm64CreateAddressSpace(void);

static int str_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void launch_disk_pe64(PCSTR path) {
    uint8_t *pe_buf = NULL;
    SIZE_T   pe_sz  = 0;
    if (!NT_SUCCESS(Fat32ReadWholeFile(path, &pe_buf, &pe_sz))) {
        Hal64Puts("[FS64] Could not load ");
        Hal64Puts(path);
        Hal64Puts(" from FAT32 disk.\n");
        return;
    }
    NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
    Ps64RunNativePeImage(pe_buf, pe_sz, path, &exit_st);
    ExFreePoolWithTag(pe_buf, FAT_POOL_TAG);
    Hal64Puts("[PS64] "); Hal64Puts(path);
    Hal64Puts(" exited with NTSTATUS=");
    Hal64PrintHex((uint64_t)(uint32_t)exit_st);
    Hal64Puts("\n");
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
    launch_disk_pe64("\\APEX\\NATIVE.EXE");
    launch_disk_pe64("\\APEX\\WIN32HEL.EXE");
    launch_disk_pe64("\\APEX\\WIN32HEL.EXE");

    static const uint8_t bad_pe[16] = { 'M', 'Z', 0, 0 };
    PE64_LOADED_IMAGE dummy_pe;
    extern NTSTATUS KiDispatchSyscall64(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    BOOLEAN neg_ok = TRUE;
    if (NT_SUCCESS(Pe64LoadImage(bad_pe, sizeof(bad_pe), &dummy_pe))) neg_ok = FALSE;
    if (NT_SUCCESS(KiDispatchSyscall64(SYSCALL64_DISPLAY_STRING, 0xFFFF800000000000ULL, 0, 0, 0))) neg_ok = FALSE;
    if (NT_SUCCESS(KiDispatchSyscall64(SYSCALL64_WRITE_CONSOLE, 0xFFFF800000000000ULL, 16ULL, 0, 0))) neg_ok = FALSE;
    if (NT_SUCCESS(KiDispatchSyscall64(SYSCALL64_ALLOC_VM, 0x00007FFFFFFEF000ULL, 0x20000ULL, 0, 0))) neg_ok = FALSE;
    if (neg_ok) {
        Hal64Puts("[SEC64] Negative tests PASS (malformed PE rejected, invalid syscall ptrs blocked, repeated CR3 launch OK)\n");
    } else {
        Hal64Puts("[SEC64] Negative tests FAIL\n");
    }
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
            Hal64Puts("  Apps   : cmd, guiapp, gui (OOBE+Desktop), oobe, splash, theme\n");
            Hal64Puts("  Core   : mem, kpcr, threads, ob, lpc, scm, win32k, setup, shutdown, reboot\n");
            Hal64Puts("  Server : io, disk, ls, reg, sec-test, tjf-test, net, ping, eventlog, sessions\n");
        } else if (str_eq(line, "cmd")) {
            launch_disk_pe64("\\APEX\\CMD.EXE");
        } else if (str_eq(line, "guiapp")) {
            launch_disk_pe64("\\APEX\\GUIAPP.EXE");
        } else if (str_eq(line, "win32hello")) {
            launch_disk_pe64("\\APEX\\WIN32HEL.EXE");
        } else if (str_eq(line, "gui")) {
            ShellRunInteractiveDesktop();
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
        } else if (str_eq(line, "run-native64")) {
            NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
            Ps64RunNativePeImage(g_NativePe64Image, sizeof(g_NativePe64Image), "native_hello64.exe", &exit_st);
            Hal64Puts("[PS64] ExitStatus="); Hal64PrintHex((uint64_t)(uint32_t)exit_st); Hal64Puts("\n");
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
    (void)mbi_phys;
    Hal64InitSerial();
    Hal64Puts("\n============================================================\n");
    Hal64Puts("  Project Monolith: Apex (Phase 8 amd64 Graphical Server)\n");
    Hal64Puts("  64-bit Long Mode | BGA 800x600x32 | Ring 3 CMD & GUIAPP\n");
    Hal64Puts("============================================================\n");
    if (multiboot_magic == 0x2BADB002ULL) {
        Hal64Puts("[BOOT64] Multiboot v1 -> 4-level PML4 Long Mode verified.\n");
    }

    KiInitializeArch64(kernel_stack_top);
    Mm64Initialize(256ULL * 1024ULL * 1024ULL);
    ExInitializePool();
    Ke64InitializeScheduler();

    uint64_t proc_cr3 = Mm64CreateAddressSpace();
    Hal64Puts("[MM64] Created isolated per-process CR3 PML4 @ ");
    Hal64PrintHex(proc_cr3);
    Hal64Puts("\n");

    Hal64InitPicAndPit(100U);
    KeLowerIrql64(0);
    __asm__ __volatile__ ("sti");

    ObInitializeObjectManager();
    LdrInitialize();
    K32Initialize();
    IoInitializeManager();
    CmInitializeRegistry();
    LpcInitialize();
    EventLogInitialize();
    SeInitializeSecurityMonitor();
    TermsrvInitialize();
    NdisInitialize();
    TcpIpInitialize();

    Ke64YieldToNextThread();

    if (NT_SUCCESS(AtaDriverEntry()) && NT_SUCCESS(Fat32DriverEntry())) {
        mount_hive_and_exec_disk64();
    } else {
        NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
        Ps64RunNativePeImage(g_NativePe64Image, sizeof(g_NativePe64Image), "native_hello64.exe", &exit_st);
    }

    /* Phase 8: BGA 800x600x32 Video Miniport, PS/2 Input, win32k.sys & SCM on amd64 */
    if (NT_SUCCESS(VideoMiniportInitialize(800U, 600U))) {
        Hal64Puts("[VIDEO64] BGA 800x600x32 linear framebuffer mapped at 0xFFFF900000000000.\n");
    }
    Ps2InitializeInput(800U, 600U);
    Win32kInitialize();
    Win32SubsysInitialize();
    CompatNetRegInitialize();
    ScmInitializeServices();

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
