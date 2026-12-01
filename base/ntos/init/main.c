#include "apex_types.h"
#include "apex_arch.h"
#include "apex_loader.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ob.h"
#include "apex_mm.h"
#include "apex_pe.h"
#include "apex_ps.h"
#include "apex_io.h"
#include "apex_cm.h"
#include "apex_lpc.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_oobe.h"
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
#include "apex_com.h"
#include "apex_termsrv.h"
#include "native_pe_image.h"

#define FAT_POOL_TAG 0x33544146U

static int str_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void print_banner(PLOADER_PARAMETER_BLOCK loader_block) {
    HalDisplayString("\n============================================================\n");
    HalDisplayString("  Auberon-OS (Phases 1-5 Complete Clean-Room OS)\n");
    HalDisplayString("  Target: 32-bit x86 | Higher-Half Kernel @ 0x80000000\n");
    HalDisplayString("============================================================\n");
    HalDisplayString("  ARC Boot Device : ");
    HalDisplayString(loader_block->ArcBootDeviceName);
    HalDisplayString("\n  Load Options    : ");
    HalDisplayString(loader_block->LoadOptions);
    HalDisplayString("\n");
}

static void cmd_mem(void) {
    MM_MEMORY_STATS s;
    MmQueryMemoryStats(&s);
    HalDisplayString("PFN Memory Summary (4 KiB frames):\n");
    HalDisplayString("  Total Tracked Pages : "); HalPrintDec(s.TotalPages);
    HalDisplayString(" ("); HalPrintDec((s.TotalPages * 4U) / 1024U); HalDisplayString(" MiB)\n");
    HalDisplayString("  Free Pages          : "); HalPrintDec(s.FreePages);   HalDisplayString("\n");
    HalDisplayString("  Active Pages        : "); HalPrintDec(s.ActivePages); HalDisplayString("\n");
    HalDisplayString("  Non-Paged Pool Used : "); HalPrintDec(s.PoolBytesUsed);
    HalDisplayString(" / "); HalPrintDec(s.PoolBytesTotal); HalDisplayString(" bytes\n");
}

static void cmd_kpcr(void) {
    PKPCR pcr = KeGetPcr();
    HalDisplayString("KPCR / KPRCB Telemetry (via FS:[0x18]):\n");
    HalDisplayString("  KPCR SelfPcr        : "); HalPrintHex((ULONG)(uintptr_t)pcr); HalDisplayString("\n");
    HalDisplayString("  Current IRQL        : "); HalPrintDec(pcr->Irql); HalDisplayString("\n");
    HalDisplayString("  Interrupt Count     : "); HalPrintDec(pcr->Prcb->InterruptCount); HalDisplayString("\n");
    HalDisplayString("  Syscall Count       : "); HalPrintDec(pcr->Prcb->SystemCalls); HalDisplayString("\n");
    HalDisplayString("  PIT Clock Ticks     : "); HalPrintDec(pcr->Prcb->TickCount); HalDisplayString("\n");
}

static void cmd_run_native(void) {
    NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
    NTSTATUS run_st  = PsRunNativePeImage(g_NativePeImage,
                                          sizeof(g_NativePeImage),
                                          "native_hello.exe (RAM)",
                                          &exit_st);
    HalDisplayString("[PS] Native process returned: Launch=");
    HalPrintHex((ULONG)run_st);
    HalDisplayString(", ExitStatus=");
    HalPrintHex((ULONG)exit_st);
    HalDisplayString("\n");
}

static void cmd_exec_disk(void) {
    if (!Fat32IsMounted()) {
        HalDisplayString("[FS] No FAT32 volume mounted.\n");
        return;
    }
    uint8_t *pe_buf = NULL;
    SIZE_T   pe_sz  = 0;
    NTSTATUS st = Fat32ReadWholeFile("\\APEX\\NATIVE.EXE", &pe_buf, &pe_sz);
    if (!NT_SUCCESS(st)) {
        HalDisplayString("[FS] Failed to read \\APEX\\NATIVE.EXE.\n");
        return;
    }
    NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
    NTSTATUS run_st  = PsRunNativePeImage(pe_buf, pe_sz, "\\APEX\\NATIVE.EXE", &exit_st);
    ExFreePoolWithTag(pe_buf, FAT_POOL_TAG);

    HalDisplayString("[PS] Disk PE returned: Launch=");
    HalPrintHex((ULONG)run_st);
    HalDisplayString(", ExitStatus=");
    HalPrintHex((ULONG)exit_st);
    HalDisplayString("\n");
}

static void mount_system_hive_from_disk(void) {
    uint8_t *hiv_buf = NULL;
    SIZE_T   hiv_sz  = 0;
    NTSTATUS st = Fat32ReadWholeFile("\\APEX\\SYSTEM.HIV", &hiv_buf, &hiv_sz);
    if (!NT_SUCCESS(st)) return;
    st = CmLoadHiveFromBuffer(hiv_buf, hiv_sz);
    ExFreePoolWithTag(hiv_buf, FAT_POOL_TAG);
    if (NT_SUCCESS(st)) {
        HalDisplayString("[CM] Mounted \\APEX\\SYSTEM.HIV (checksum verified).\n");
    }
}

static void run_serial_prompt(void) {
    char line[64];
    HalDisplayString("\n[PHASES 1-5 READY] Serial Kernel Prompt Online. Type 'help' for commands.\n");

    for (;;) {
        HalDisplayString("apex-krnl> ");
        size_t len = 0;
        for (;;) {
            char c = HalReadSerialChar();
            if (c == '\r' || c == '\n') {
                HalPutChar('\n');
                line[len] = '\0';
                break;
            } else if ((c == '\b' || c == 0x7F) && len > 0) {
                len--;
                HalDisplayString("\b \b");
            } else if (c >= 0x20 && c < 0x7F && len + 1 < sizeof(line)) {
                line[len++] = c;
                HalPutChar(c);
            }
        }

        if (len == 0) {
            continue;
        } else if (str_eq(line, "help")) {
            HalDisplayString("Commands:\n");
            HalDisplayString("  Core    : help, mem, kpcr, ob, lpc, scm, ticks, halt\n");
            HalDisplayString("  Storage : io, disk, ls, reg, exec-disk, run-native\n");
            HalDisplayString("  GUI     : win32k, gui (OOBE+Desktop), oobe, splash, theme\n");
            HalDisplayString("  Server  : sec-test, tjf-test, setup, net, ping, eventlog, com-test, sessions, shutdown, reboot\n");
        } else if (str_eq(line, "mem")) {
            cmd_mem();
        } else if (str_eq(line, "kpcr")) {
            cmd_kpcr();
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
        } else if (str_eq(line, "scm")) {
            ScmDumpServices();
        } else if (str_eq(line, "win32k")) {
            Win32kDumpState();
        } else if (str_eq(line, "gui")) {
            ShellRunInteractiveDesktop();
        } else if (str_eq(line, "oobe")) {
            OobeRunGraphicalSetup();
        } else if (str_eq(line, "splash")) {
            Win32kShowSplashScreen();
        } else if (str_eq(line, "theme")) {
            ThemeCycleNext();
            HalDisplayString("[THEME] Active theme: "); HalDisplayString(ThemeGetActive()->Name); HalDisplayString("\n");
            Win32kCompositeDesktop();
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
        } else if (str_eq(line, "com-test")) {
            ComRunAbiSelfTest();
        } else if (str_eq(line, "sessions")) {
            TermsrvDumpSessions();
        } else if (str_eq(line, "exec-disk")) {
            cmd_exec_disk();
        } else if (str_eq(line, "run-native")) {
            cmd_run_native();
        } else if (str_eq(line, "ticks")) {
            HalDisplayString("System Clock Ticks (100 Hz): ");
            HalPrintDec((ULONG)KeQuerySystemTicks());
            HalDisplayString("\n");
        } else if (str_eq(line, "ci-exit")) {
            HalDisplayString("[CI32] Guest completion signal: PASS (isa-debug-exit=33)\n");
            __asm__ __volatile__ ("outl %0, %1" : : "a"((uint32_t)0x10U), "Nd"((uint16_t)0xF4U));
        } else if (str_eq(line, "halt")) {
            HalReturnToFirmware();
        } else {
            HalDisplayString("Unknown command: ");
            HalDisplayString(line);
            HalDisplayString("\n");
        }
    }
}


static void run_i386_mem_policy_test(void) {
    LIST_ENTRY test_vad;
    MmInitializeVadList(&test_vad);

    static uint8_t pe[0x600];
    for (SIZE_T i = 0; i < sizeof(pe); ++i) pe[i] = 0;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)pe;
    dos->e_magic  = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x80;

    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(pe + 0x80);
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine              = IMAGE_FILE_MACHINE_I386;
    nt->FileHeader.NumberOfSections     = 2U;
    nt->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    nt->FileHeader.Characteristics      = 0x0102U;
    nt->OptionalHeader.Magic               = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    nt->OptionalHeader.AddressOfEntryPoint = 0x1000U;
    nt->OptionalHeader.ImageBase           = 0x00450000U;
    nt->OptionalHeader.SectionAlignment    = 0x1000U;
    nt->OptionalHeader.FileAlignment       = 0x0200U;
    nt->OptionalHeader.SizeOfImage         = 0x3000U;
    nt->OptionalHeader.SizeOfHeaders       = 0x0200U;
    nt->OptionalHeader.Subsystem           = IMAGE_SUBSYSTEM_NATIVE;
    nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;

    IMAGE_SECTION_HEADER *sec = (IMAGE_SECTION_HEADER *)(pe + 0x80 + sizeof(IMAGE_NT_HEADERS32));
    sec[0].Name[0]='.'; sec[0].Name[1]='t'; sec[0].Name[2]='e'; sec[0].Name[3]='x'; sec[0].Name[4]='t';
    sec[0].VirtualSize = 0x200U; sec[0].VirtualAddress = 0x1000U;
    sec[0].SizeOfRawData = 0x200U; sec[0].PointerToRawData = 0x200U;
    sec[0].Characteristics = IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;
    pe[0x200] = 0xC3U;

    sec[1].Name[0]='.'; sec[1].Name[1]='d'; sec[1].Name[2]='a'; sec[1].Name[3]='t'; sec[1].Name[4]='a';
    sec[1].VirtualSize = 0x200U; sec[1].VirtualAddress = 0x2000U;
    sec[1].SizeOfRawData = 0x200U; sec[1].PointerToRawData = 0x400U;
    sec[1].Characteristics = IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;

    PE_LOADED_IMAGE info;
    BOOLEAN ok = TRUE;

    sec[0].Characteristics = IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &test_vad, 0, FALSE, &info))) ok = FALSE;
    sec[0].Characteristics = IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;

    sec[1].VirtualAddress = 0x1400U;
    if (NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &test_vad, 0, FALSE, &info))) ok = FALSE;
    sec[1].VirtualAddress = 0x2000U;

    if (!NT_SUCCESS(PeLoadImage(pe, sizeof(pe), &test_vad, 0, FALSE, &info))) {
        ok = FALSE;
    } else {
        ULONG pte_hdr  = MmQueryPteFlags(info.ImageBase);
        ULONG pte_text = MmQueryPteFlags(info.ImageBase + 0x1000U);
        ULONG pte_data = MmQueryPteFlags(info.ImageBase + 0x2000U);
        if ((pte_hdr  & (PTE_PRESENT | PTE_USER | PTE_WRITABLE)) != (PTE_PRESENT | PTE_USER)) ok = FALSE;
        if ((pte_text & (PTE_PRESENT | PTE_USER | PTE_WRITABLE)) != (PTE_PRESENT | PTE_USER)) ok = FALSE;
        if ((pte_data & (PTE_PRESENT | PTE_USER | PTE_WRITABLE)) != (PTE_PRESENT | PTE_USER | PTE_WRITABLE)) ok = FALSE;
        if (NT_SUCCESS(MmProtectVirtualMemory(&test_vad, info.ImageBase + 0x1000U, PAGE_SIZE, PAGE_EXECUTE_READWRITE))) ok = FALSE;
        MmFreeVirtualMemory(&test_vad, info.ImageBase);
    }

    if (ok) {
        HalDisplayString("[MM32] i386 non-PAE protection policy PASS (RWX/overlap rejected, headers/.text RO PTE, .data RW PTE; non-PAE has no hardware NX)\n");
    } else {
        HalDisplayString("[MM32] i386 non-PAE protection policy FAIL\n");
    }
}

void KiSystemStartup(PLOADER_PARAMETER_BLOCK loader_block) {
    /* PHASE 1 & 2: Bare-Metal Core & Native Executive */
    HalInitializeSerial();
    print_banner(loader_block);

    KiInitializeGdtAndPcr(loader_block->KernelStack);
    KiInitializeIdt();
    KiEnableSse32();
    HalDisplayString("[CPU32] Ring 3 SSE/SSE2 enabled (CR4.OSFXSR|OSXMMEXCPT, MXCSR=0x1F80).\n");
    HalInitializePic();
    MmInitializePfnDatabase(loader_block);
    ExInitializePool();
    MmInitializeVirtualMemory();
    ObInitializeObjectManager();
    LdrInitialize();
    K32Initialize();
    PsInitializeProcessManager();
    KiInitializeSsdt();
    KeInitializeScheduler();
    KiInitializeSysenter(loader_block->KernelStack);

    HalInitializeClock(100U);
    KeLowerIrql(PASSIVE_LEVEL);
    __asm__ __volatile__ ("sti");

    /* PHASE 3: I/O Manager, ATA Storage, FAT32 & Registry */
    IoInitializeManager();
    CmInitializeRegistry();
    LpcInitialize();

    run_i386_mem_policy_test();

    if (NT_SUCCESS(AtaDriverEntry()) && NT_SUCCESS(Fat32DriverEntry())) {
        mount_system_hive_from_disk();
        cmd_exec_disk();
    } else {
        cmd_run_native();
    }

    /* PHASE 4: Video Miniport, PS/2 Input, Win32k Shadow SSDT & SCM */
    VideoMiniportInitialize(800U, 600U);
    Ps2InitializeInput(800U, 600U);
    Win32kInitialize();
    Win32SubsysInitialize();
    CompatNetRegInitialize();
    ScmInitializeServices();

    /* PHASE 5: Security Reference Monitor, NDIS/TCP/IP, COM & Multi-Session */
    HalDisplayString("\n[PHASE 5] Bringing up SRM, NDIS/TCP-IP, COM & Multi-Session Server Stack...\n");
    EventLogInitialize();
    SeInitializeSecurityMonitor();
    TermsrvInitialize();
    NdisInitialize();
    TcpIpInitialize();
    ComInitialize();

    TjfDriverEntry();
    TjfRunSelfTest();
    SeRunConformanceTests();
    ComRunAbiSelfTest();
    NetDumpStatus();
    TermsrvDumpSessions();

    if (VideoGetModeInfo()->HardwareBacked) {
        Win32kShowSplashScreen();
        Win32kCompositeDesktop();
        HalDisplayString("[SHELL] Initial 800x600x32 desktop rendered. Type 'gui' for interactive mode.\n");
    }

    run_serial_prompt();
}
