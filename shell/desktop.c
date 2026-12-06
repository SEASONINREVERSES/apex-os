#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_io.h"
#include "apex_cm.h"
#include "apex_lpc.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_oobe.h"
#include "apex_wallpaper.h"
#include "apex_apps.h"
#include "apex_eventlog.h"
#include "apex_tjf.h"

#ifndef STATUS_NOT_SUPPORTED
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#endif

typedef struct _SCM_SERVICE_RECORD {
    PCSTR Name;
    PCSTR RegistryKey;
    ULONG StartType;
    PCSTR State;
} SCM_SERVICE_RECORD;

static SCM_SERVICE_RECORD g_Services[] = {
    { "atapi",   "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\atapi",   0, "RUNNING" },
    { "fastfat", "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\fastfat", 0, "RUNNING" },
    { "bga_vbe", "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\bga_vbe", 1, "RUNNING" },
    { "win32k",  "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\win32k",  1, "RUNNING" },
    { "csrss",   "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\csrss",   2, "RUNNING" }
};

static APEX_SHELL_LAUNCH_FN g_ExternalLauncher = NULL;
static BOOLEAN              g_LastShellExitClean = TRUE;
static BOOLEAN              g_ShellReleaseMode = FALSE;
static ULONG                g_RuntimeMissingCount = 0U;

void ShellRegisterExternalLauncher(APEX_SHELL_LAUNCH_FN fn) {
    g_ExternalLauncher = fn;
}

BOOLEAN ShellGetLastExitClean(void) {
    return g_LastShellExitClean;
}

void ShellSetReleaseMode(BOOLEAN release_mode) {
    g_ShellReleaseMode = release_mode ? TRUE : FALSE;
}

BOOLEAN ShellIsReleaseMode(void) {
    return g_ShellReleaseMode;
}

void ShellSetRuntimeMissingCount(ULONG missing_count) {
    g_RuntimeMissingCount = missing_count;
}

ULONG ShellGetRuntimeMissingCount(void) {
    return g_RuntimeMissingCount;
}

NTSTATUS ShellLaunchExternalApp(PCSTR path, NTSTATUS *out_exit, BOOLEAN *out_clean) {
    if (out_exit)  *out_exit  = STATUS_UNSUCCESSFUL;
    if (out_clean) *out_clean = FALSE;
    if (!path || path[0] == '\0') {
        HalDisplayString("[SHELL_LAUNCH_ERR] path=(empty) status=0xC000000D leaks=0\n");
        if (out_clean) *out_clean = TRUE;
        return STATUS_INVALID_PARAMETER;
    }
    if (!g_ExternalLauncher) {
        HalDisplayString("[SHELL_LAUNCH_ERR] path=");
        HalDisplayString(path);
        HalDisplayString(" status=0xC00000BB leaks=0\n");
        if (out_clean) *out_clean = TRUE;
        return STATUS_NOT_SUPPORTED;
    }
    return g_ExternalLauncher(path, out_exit, out_clean);
}

static void build_prefixed(char *dst, SIZE_T max_len, PCSTR prefix, PCSTR val) {
    SIZE_T p = 0;
    while (*prefix && p + 1 < max_len) dst[p++] = *prefix++;
    while (*val    && p + 1 < max_len) dst[p++] = *val++;
    dst[p] = '\0';
}

static PCSTR path_basename(PCSTR path) {
    PCSTR last = path;
    if (!path) return "";
    for (PCSTR p = path; *p; ++p) {
        if (*p == '\\' || *p == '/') last = p + 1;
    }
    return last;
}

void ScmInitializeServices(void) {
    for (ULONG i = 0; i < sizeof(g_Services) / sizeof(g_Services[0]); ++i) {
        ULONG type = 0, val = 0, len = sizeof(val);
        if (NT_SUCCESS(CmQueryValue(g_Services[i].RegistryKey, "Start", &type, &val, &len))) {
            g_Services[i].StartType = val;
        }
    }

    PLPC_PORT api_port = LpcLookupPort("\\ApiPort");
    if (api_port) {
        LPC_MESSAGE msg;
        msg.DataLength  = 12;
        msg.MessageType = 1;
        msg.ClientPid   = 4;
        msg.ApiNumber   = 0x00010000U;
        const char *tag = "SCM_READY";
        for (int i = 0; i < 10; ++i) msg.Data[i] = (UCHAR)tag[i];
        LpcSendMessage(api_port, &msg);
    }
}

void ScmDumpServices(void) {
    HalDisplayString("Service Control Manager (SCM) Active Services:\n");
    for (ULONG i = 0; i < sizeof(g_Services) / sizeof(g_Services[0]); ++i) {
        HalDisplayString("  "); HalDisplayString(g_Services[i].Name);
        HalDisplayString(" [Start="); HalPrintDec(g_Services[i].StartType);
        HalDisplayString(", State="); HalDisplayString(g_Services[i].State);
        HalDisplayString("]\n");
    }
}

static BOOLEAN run_winlogon_screen(void) {
    const APEX_USER_PROFILE *prof = OobeGetUserProfile();
    char user_line[64];
    char host_line[64];
    build_prefixed(user_line, sizeof(user_line), "USER NAME : ", prof->Username);
    build_prefixed(host_line, sizeof(host_line), "HOST NAME : ", prof->ComputerName);

    HWND wlog = Win32kCreateWindow("APEX OS LOGON (PROTOTYPE)", 200, 170, 400, 175, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(wlog, user_line, host_line, "PRESS ENTER OR CLICK TO SIGN IN");

    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
    PINPUT_STATE in   = Ps2GetInputState();
    LONG prev_mx      = in->MouseX;
    LONG prev_my      = in->MouseY;
    BOOLEAN logged_in = FALSE;
    BOOLEAN done      = FALSE;
    BOOLEAN dirty     = TRUE;

    Win32kCompositeDesktop();
    dirty = FALSE;
    HalDisplayString("[SHELL] LOGON_READY\n");

    while (!done) {
        ULONG kind = 0U;
        while ((kind = Ps2PeekNextInputKind()) != 0U) {
            if (kind == 1U) {
                LONG mx = 0, my = 0;
                UCHAR btn = 0, chg = 0;
                if (!Ps2PopMouseEvent(&mx, &my, &btn, &chg)) break;
                dirty = TRUE;
                if ((chg & 1U) && (btn & 1U)) {
                    int reg = HIT_NONE;
                    if (Win32kHitTest(mx, my, &reg, NULL, NULL) == wlog) {
                        logged_in = (reg != HIT_CLOSE_BTN);
                        done = TRUE;
                        break;
                    }
                }
            } else if (kind == 2U) {
                ULONG vk = 0, sc = 0;
                char k = 0;
                if (!Ps2PopKeyEvent(&vk, &sc, &k)) break;
                (void)sc;
                if (k == '\n' || k == '\r' || k == ' ' || vk == 0x0DU || vk == 0x20U) {
                    logged_in = TRUE;
                    done = TRUE;
                    break;
                }
                if (k == 27 || vk == 0x1BU) {
                    logged_in = FALSE;
                    done = TRUE;
                    break;
                }
            } else {
                break;
            }
        }
        if (done) break;

        LONG cur_mx = in->MouseX;
        LONG cur_my = in->MouseY;
        if (dirty) {
            Win32kCompositeDesktop();
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            dirty   = FALSE;
        } else if (cur_mx != prev_mx || cur_my != prev_my) {
            if (!EngUpdateCursorOverlay(prev_mx, prev_my, cur_mx, cur_my, ThemeGetActive()->AccentColor)) {
                Win32kCompositeDesktop();
            }
            prev_mx = cur_mx;
            prev_my = cur_my;
        }
        __asm__ __volatile__ ("sti; hlt");
    }

    Win32kDestroyWindow(wlog);
    if (logged_in) {
        EventLogWrite(4624U, EventInfo, "Winlogon", "Interactive user logon succeeded.");
    }
    return logged_in;
}

static void fmt_missing_line(char *dst, SIZE_T max_len, ULONG missing) {
    PCSTR pfx = "RUNTIME : MISSING ";
    PCSTR sfx = " FILE(S) - SEE LOG";
    SIZE_T p = 0;
    char digits[12];
    int dn = 0;
    ULONG v = missing;
    if (v == 0U) {
        digits[dn++] = '0';
    } else {
        while (v > 0U && dn < 11) {
            digits[dn++] = (char)('0' + (v % 10U));
            v /= 10U;
        }
    }
    while (*pfx && p + 1 < max_len) dst[p++] = *pfx++;
    while (dn > 0 && p + 1 < max_len) dst[p++] = digits[--dn];
    while (*sfx && p + 1 < max_len) dst[p++] = *sfx++;
    dst[p] = '\0';
}

static HWND open_release_welcome(void) {
    HWND w = Win32kCreateWindow("APEX OS V" APEX_VERSION_STRING " - WELCOME", 40, 40, 370, 170, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(w,
                             "AMD64 DEVELOPER PREVIEW (V" APEX_VERSION_STRING ")",
                             "START -> DOC STUDIO (PE64) TO BEGIN",
                             "RIGHT-CLICK DESKTOP | WIN / ALT+TAB / CAD");
    return w;
}

static HWND open_release_status(void) {
    HWND w = Win32kCreateWindow("SYSTEM STATUS - V" APEX_VERSION_STRING, 430, 60, 330, 170, WS_VISIBLE | WS_CAPTION);
    char rt_line[64];
    if (!Fat32IsMounted()) {
        build_prefixed(rt_line, sizeof(rt_line), "RUNTIME : ", "DISK NOT MOUNTED (SEE LOG)");
    } else if (g_RuntimeMissingCount == 0U) {
        build_prefixed(rt_line, sizeof(rt_line), "RUNTIME : ", "10/10 REQUIRED FILES OK");
    } else {
        fmt_missing_line(rt_line, sizeof(rt_line), g_RuntimeMissingCount);
    }
    Win32kSetWindowTextLines(w,
                             "SESSION : SINGLE-USER LIVE (NO AUTH)",
                             Fat32IsMounted() ? "STORAGE : FAT32 WORKING DISK MOUNTED"
                                              : "STORAGE : FAT32 DISK NOT MOUNTED",
                             rt_line);
    return w;
}

static HWND open_file_explorer(void) {
    HWND w = Win32kCreateWindow("FILE EXPLORER - C:\\APEX", 40, 40, 360, 170, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(w,
                             "NATIVE.EXE   CMD.EXE   GUIAPP.EXE",
                             "SYSTEM.HIV   README.TXT",
                             "VOLUME: FAT32 / DEVICE HARDDISK0");
    return w;
}

static HWND open_task_manager(void) {
    const APEX_USER_PROFILE *prof = OobeGetUserProfile();
    char user_line[64];
    build_prefixed(user_line, sizeof(user_line), "ACTIVE USER: ", prof->Username);
    HWND w = Win32kCreateWindow("APEX TASK MANAGER", 420, 60, 330, 170, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(w,
                             user_line,
                             "SESSIONS   : 0 SERVICES, 1 CONSOLE",
                             "DRIVERS    : ATAPI, FASTFAT, BGA, NDIS");
    return w;
}

static HWND __attribute__((unused)) open_services_console(void) {
    HWND w = Win32kCreateWindow("SERVICES - SCM", 180, 260, 360, 170, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(w,
                             "ATAPI.SYS   : RUNNING  [START=0]",
                             "FASTFAT.SYS : RUNNING  [START=0]",
                             "WIN32K.SYS  : RUNNING  [START=1]");
    return w;
}

static BOOLEAN dispatch_external_from_shell(PCSTR path, BOOLEAN expect_missing, HWND w_status) {
    HWND saved_active = Win32kGetActiveWindow();
    Win32kCompositeDesktop();

    NTSTATUS exit_st = STATUS_UNSUCCESSFUL;
    BOOLEAN  clean   = FALSE;
    NTSTATUS lst     = ShellLaunchExternalApp(path, &exit_st, &clean);

    __asm__ __volatile__ ("sti" ::: "memory");
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();

    if (expect_missing) {
        BOOLEAN ok = (!NT_SUCCESS(lst) && clean);
        if (w_status != 0) {
            char err_line[64];
            build_prefixed(err_line, sizeof(err_line), "ERR: ", path);
            Win32kSetWindowTextLines(w_status,
                                     "NATIVE.EXE   CMD.EXE   GUIAPP.EXE",
                                     "SYSTEM.HIV   README.TXT",
                                     err_line);
        }
        if (saved_active != 0) Win32kSetActiveWindow(saved_active);
        Win32kCompositeDesktop();
        HalDisplayString("[SHELL] DESKTOP_ERR_RECOVERED app=");
        HalDisplayString(path_basename(path));
        HalDisplayString(ok ? " leaks=0\n" : " leaks=1\n");
        return ok;
    }

    BOOLEAN ok = (NT_SUCCESS(lst) && exit_st == STATUS_SUCCESS && clean);
    if (saved_active != 0) Win32kSetActiveWindow(saved_active);
    Win32kCompositeDesktop();
    HalDisplayString("[SHELL] DESKTOP_RESTORED app=");
    HalDisplayString(path_basename(path));
    HalDisplayString(ok ? " clean=1\n" : " clean=0\n");
    return ok;
}

void ShellRunInteractiveDesktop(void) {
    g_LastShellExitClean = TRUE;
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) {
        HalDisplayString("[SHELL] No BGA hardware framebuffer active (boot with -vga std for GUI).\n");
        return;
    }

    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
    Ps2ResetMousePosition(400, 300);

    /* In release mode (apex_mode=release), enter the desktop directly without
     * running the prototype OOBE setup wizard or prototype logon dialog. */
    if (!g_ShellReleaseMode) {
        if (!OobeIsCompleted()) {
            OobeRunGraphicalSetup();
        }
        if (!run_winlogon_screen()) {
            HalDisplayString("[WINLOGON] Logon cancelled.\n");
            return;
        }
    }

    HWND w_exp = g_ShellReleaseMode ? open_release_welcome() : open_file_explorer();
    HWND w_tsk = g_ShellReleaseMode ? open_release_status()  : open_task_manager();
    HWND w_scm = 0;

    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
    Ps2ResetMousePosition(400, 300);
    Win32kSetStartMenuOpen(FALSE);
    Win32kSetContextMenu(FALSE, 0, 0);
    (void)Ps2ConsumeSecureAttention();
    Win32kCompositeDesktop();

    PINPUT_STATE in  = Ps2GetInputState();
    HWND  drag_hwnd  = 0;
    LONG  drag_off_x = 0;
    LONG  drag_off_y = 0;
    LONG  sw         = (LONG)vm->Width;
    LONG  ty         = (LONG)vm->Height - 30;
    LONG  prev_mx    = in->MouseX;
    LONG  prev_my    = in->MouseY;
    BOOLEAN dirty    = FALSE;
    BOOLEAN running  = TRUE;
    BOOLEAN all_clean = TRUE;
    int last_rtc_min = -1;
    ULONGLONG last_rtc_tick = KeQuerySystemTicks();
    if (g_ShellReleaseMode) {
        APEX_RTC_TIME init_rtc;
        HalReadRtcTime(&init_rtc);
        if (init_rtc.Valid) last_rtc_min = (int)init_rtc.Minute;
    }

    if (g_ShellReleaseMode) {
        HalDisplayString("[SHELL] RELEASE_DESKTOP_READY ver=" APEX_VERSION_STRING " wnd=");
        HalPrintDec(Win32kGetActiveWindowCount());
        HalDisplayString(" missing=");
        HalPrintDec(g_RuntimeMissingCount);
        HalDisplayString("\n");
    }
    HalDisplayString("[SHELL] READY wnd=");
    HalPrintDec(Win32kGetActiveWindowCount());
    HalDisplayString("\n");

    while (running) {
        if (Ps2ConsumeSecureAttention()) {
            Win32kSetStartMenuOpen(FALSE);
            Win32kSetContextMenu(FALSE, 0, 0);
            Win32kCompositeDesktop();
            int cad_act = AppRunSecurityDialog();
            Ps2FlushKeyQueue();
            Ps2FlushMouseQueue();
            Win32kCompositeDesktop();
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            dirty   = FALSE;
            HalDisplayString("[SHELL] CAD_MENU_CLOSED action=");
            HalPrintDec((ULONG)cad_act);
            HalDisplayString("\n");
            if (cad_act == 1) {
                HalDisplayString("[SHELL] ABOUT_OPEN ver=" APEX_VERSION_STRING "\n");
                AppRunSettingsTab(4);
                Ps2FlushKeyQueue();
                Ps2FlushMouseQueue();
                Win32kCompositeDesktop();
                HalDisplayString("[SHELL] ABOUT_CLOSED\n");
            } else if (cad_act == 2) {
                AppRunClockApp();
                Ps2FlushKeyQueue();
                Ps2FlushMouseQueue();
                Win32kCompositeDesktop();
                HalDisplayString("[SHELL] CLOCK_CLOSED\n");
            } else if (cad_act == 3) {
                running = FALSE;
                break;
            } else if (cad_act == 4) {
                HalDisplayString("[SHELL] ACPI_REBOOT\n");
                AcpiRebootSystem();
            } else if (cad_act == 5) {
                HalDisplayString("[SHELL] ACPI_SHUTDOWN\n");
                AcpiShutdownSystem();
            }
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            continue;
        }

        if (g_ShellReleaseMode) {
            ULONGLONG now_t = KeQuerySystemTicks();
#ifdef __x86_64__
            ULONGLONG poll_iv = 200ULL;
#else
            ULONGLONG poll_iv = 100ULL;
#endif
            if (now_t - last_rtc_tick >= poll_iv) {
                last_rtc_tick = now_t;
                APEX_RTC_TIME cur_rtc;
                HalReadRtcTime(&cur_rtc);
                if (cur_rtc.Valid && (int)cur_rtc.Minute != last_rtc_min) {
                    last_rtc_min = (int)cur_rtc.Minute;
                    dirty = TRUE;
                }
            }
        }

        ULONG kind = 0U;
        while ((kind = Ps2PeekNextInputKind()) != 0U) {
            if (Ps2HasSecureAttention()) break;
            if (kind == 2U) {
                ULONG vk = 0, sc = 0;
                char k = 0;
                UCHAR mods = 0;
                if (!Ps2PopKeyEventEx(&vk, &sc, &k, &mods)) break;
                (void)sc;
                if (vk == 0x5BU || (vk == 0x1BU && (mods & PS2_MOD_CTRL) != 0U)) {
                    /* Win / Super key or Ctrl+Esc toggles Start menu */
                    if (Win32kIsContextMenuOpen()) {
                        Win32kSetContextMenu(FALSE, 0, 0);
                    }
                    BOOLEAN next_open = !Win32kIsStartMenuOpen();
                    Win32kSetStartMenuOpen(next_open);
                    Win32kCompositeDesktop();
                    prev_mx = in->MouseX;
                    prev_my = in->MouseY;
                    dirty   = FALSE;
                    HalDisplayString(next_open ? "[SHELL] START_MENU open=1\n" : "[SHELL] START_MENU open=0\n");
                } else if (vk == 0x5DU || (vk == 0x79U && (mods & PS2_MOD_SHIFT) != 0U)) {
                    /* Menu (Apps) key or Shift+F10 opens desktop context menu at cursor */
                    Win32kSetStartMenuOpen(FALSE);
                    Win32kSetContextMenu(TRUE, in->MouseX, in->MouseY);
                    LONG cmx = 0, cmy = 0;
                    Win32kGetContextMenuRect(&cmx, &cmy, NULL, NULL);
                    Win32kCompositeDesktop();
                    prev_mx = in->MouseX;
                    prev_my = in->MouseY;
                    dirty   = FALSE;
                    HalDisplayString("[SHELL] CTX_MENU open=1 x=");
                    HalPrintDec((ULONG)cmx);
                    HalDisplayString(" y=");
                    HalPrintDec((ULONG)cmy);
                    HalDisplayString("\n");
                } else if (vk == 0x09U && (mods & PS2_MOD_ALT) != 0U) {
                    /* Alt+Tab cycles active desktop shell windows */
                    Win32kSetStartMenuOpen(FALSE);
                    Win32kSetContextMenu(FALSE, 0, 0);
                    HWND nw = Win32kCycleActiveWindow();
                    Win32kCompositeDesktop();
                    prev_mx = in->MouseX;
                    prev_my = in->MouseY;
                    dirty   = FALSE;
                    HalDisplayString("[SHELL] ALT_TAB hwnd=");
                    HalPrintDec((ULONG)nw);
                    HalDisplayString("\n");
                } else if (vk == 0x73U && (mods & PS2_MOD_ALT) != 0U) {
                    /* Alt+F4 closes the active (or topmost) desktop shell window */
                    Win32kSetStartMenuOpen(FALSE);
                    Win32kSetContextMenu(FALSE, 0, 0);
                    HWND tw = Win32kGetActiveWindow();
                    if (tw == 0) tw = Win32kGetTopmostWindow();
                    if (tw != 0) {
                        Win32kDestroyWindow(tw);
                        if (tw == w_exp) w_exp = 0;
                        if (tw == w_tsk) w_tsk = 0;
                        if (tw == w_scm) w_scm = 0;
                    }
                    Win32kCompositeDesktop();
                    prev_mx = in->MouseX;
                    prev_my = in->MouseY;
                    dirty   = FALSE;
                    HalDisplayString("[SHELL] ALT_F4 hwnd=");
                    HalPrintDec((ULONG)tw);
                    HalDisplayString("\n");
                } else if (k == 27 || vk == 0x1BU) {
                    if (Win32kIsContextMenuOpen()) {
                        Win32kSetContextMenu(FALSE, 0, 0);
                        Win32kCompositeDesktop();
                        prev_mx = in->MouseX;
                        prev_my = in->MouseY;
                        dirty   = FALSE;
                        HalDisplayString("[SHELL] CTX_MENU open=0\n");
                    } else if (Win32kIsStartMenuOpen()) {
                        Win32kSetStartMenuOpen(FALSE);
                        Win32kCompositeDesktop();
                        prev_mx = in->MouseX;
                        prev_my = in->MouseY;
                        dirty   = FALSE;
                        HalDisplayString("[SHELL] START_MENU open=0\n");
                    } else {
                        running = FALSE;
                        break;
                    }
                } else if ((mods & (PS2_MOD_CTRL | PS2_MOD_ALT)) == 0U) {
                    if (k == 't' || k == 'T') { ThemeCycleNext(); dirty = TRUE; }
                    if (k == 'w' || k == 'W') { WallpaperCycleNext(); dirty = TRUE; }
                    if (!g_ShellReleaseMode && (k == 'a' || k == 'A')) { AppRunFossSuiteHub(); dirty = TRUE; }
                }
            } else if (kind == 1U) {
                LONG mx = 0, my = 0;
                UCHAR btn = 0, chg = 0;
                if (!Ps2PopMouseEvent(&mx, &my, &btn, &chg)) break;

                BOOLEAN l_press = ((chg & 1U) != 0U) && ((btn & 1U) != 0U);
                BOOLEAN r_press = ((chg & 2U) != 0U) && ((btn & 2U) != 0U);
                BOOLEAN l_down  = ((btn & 1U) != 0U);

                if (r_press && my < ty) {
                    drag_hwnd = 0;
                    Win32kSetStartMenuOpen(FALSE);
                    Win32kSetContextMenu(TRUE, mx, my);
                    LONG cmx = 0, cmy = 0;
                    Win32kGetContextMenuRect(&cmx, &cmy, NULL, NULL);
                    Win32kCompositeDesktop();
                    prev_mx = in->MouseX;
                    prev_my = in->MouseY;
                    dirty   = FALSE;
                    HalDisplayString("[SHELL] CTX_MENU open=1 x=");
                    HalPrintDec((ULONG)cmx);
                    HalDisplayString(" y=");
                    HalPrintDec((ULONG)cmy);
                    HalDisplayString("\n");
                } else if (l_press) {
                    dirty = TRUE;
                    BOOLEAN ctx_handled = FALSE;
                    if (Win32kIsContextMenuOpen()) {
                        LONG cmx = 0, cmy = 0, cmw = 0, cmh = 0;
                        Win32kGetContextMenuRect(&cmx, &cmy, &cmw, &cmh);
                        if (mx >= cmx && mx < cmx + cmw && my >= cmy && my < cmy + cmh) {
                            LONG rel_y = my - (cmy + 6);
                            int citem = (rel_y >= 0) ? (int)(rel_y / 25) : -1;
                            Win32kSetContextMenu(FALSE, 0, 0);
                            if (citem >= 0 && citem < 6) {
                                HalDisplayString("[SHELL] CTX_MENU item=");
                                HalPrintDec((ULONG)citem);
                                HalDisplayString("\n");
                                if (citem == 0) {
                                    if (!dispatch_external_from_shell("\\APEX\\EXTM28.EXE", FALSE, w_exp)) {
                                        all_clean = FALSE;
                                    }
                                    prev_mx = in->MouseX;
                                    prev_my = in->MouseY;
                                    dirty   = FALSE;
                                } else if (citem == 1) {
                                    Win32kCompositeDesktop();
                                    AppRunClockApp();
                                    Ps2FlushKeyQueue();
                                    Ps2FlushMouseQueue();
                                    Win32kCompositeDesktop();
                                    prev_mx = in->MouseX;
                                    prev_my = in->MouseY;
                                    dirty   = FALSE;
                                    HalDisplayString("[SHELL] CLOCK_CLOSED\n");
                                } else if (citem == 2) {
                                    Win32kCompositeDesktop();
                                    AppRunSettingsControlPanel();
                                    Ps2FlushKeyQueue();
                                    Ps2FlushMouseQueue();
                                    dirty = TRUE;
                                } else if (citem == 3) {
                                    WallpaperCycleNext();
                                    dirty = TRUE;
                                } else if (citem == 4) {
                                    WallpaperSetGridEnabled(WallpaperIsGridEnabled() ? FALSE : TRUE);
                                    dirty = TRUE;
                                } else if (citem == 5) {
                                    dirty = TRUE;
                                }
                            }
                            ctx_handled = TRUE;
                        } else {
                            Win32kSetContextMenu(FALSE, 0, 0);
                            HalDisplayString("[SHELL] CTX_MENU open=0\n");
                        }
                    }
                    if (ctx_handled) {
                        break;
                    }
                    if (mx >= 4 && mx <= 80 && my >= ty + 5) {
                        BOOLEAN next_open = !Win32kIsStartMenuOpen();
                        Win32kSetStartMenuOpen(next_open);
                        Win32kCompositeDesktop();
                        prev_mx = in->MouseX;
                        prev_my = in->MouseY;
                        dirty   = FALSE;
                        HalDisplayString(next_open ? "[SHELL] START_MENU open=1\n" : "[SHELL] START_MENU open=0\n");
                    } else if (g_ShellReleaseMode && mx >= sw - 62 && mx <= sw - 6 &&
                               my >= ty + 5 && my <= ty + 25) {
                        Win32kSetStartMenuOpen(FALSE);
                        Win32kCompositeDesktop();
                        AppRunClockApp();
                        Ps2FlushKeyQueue();
                        Ps2FlushMouseQueue();
                        Win32kCompositeDesktop();
                        prev_mx = in->MouseX;
                        prev_my = in->MouseY;
                        dirty   = FALSE;
                        HalDisplayString("[SHELL] CLOCK_CLOSED\n");
                        break;
                    } else if (Win32kIsStartMenuOpen() && mx >= 4 && mx <= 214 &&
                               my >= ty - 234 && my < ty) {
                        LONG rel_y = my - (ty - 226);
                        int item = (rel_y >= 0) ? (int)(rel_y / 28) : -1;
                        Win32kSetStartMenuOpen(FALSE);
                        if (item == 0)      { AppRunFileExplorer(); Ps2FlushKeyQueue(); Ps2FlushMouseQueue(); }
                        else if (item == 1) { AppRunSettingsControlPanel(); Ps2FlushKeyQueue(); Ps2FlushMouseQueue(); }
                        else if (item == 2) { AppRunNotepad("Notepad - Untitled.txt", "Welcome to Apex Notepad.\n"); Ps2FlushKeyQueue(); Ps2FlushMouseQueue(); }
                        else if (item == 3) { AppRunCalculator(); Ps2FlushKeyQueue(); Ps2FlushMouseQueue(); }
                        else if (item == 4) { AppRunRegedit(); Ps2FlushKeyQueue(); Ps2FlushMouseQueue(); }
                        else if (item == 5) {
                            if (!dispatch_external_from_shell("\\APEX\\EXTM28.EXE", FALSE, w_exp)) {
                                all_clean = FALSE;
                            }
                            prev_mx = in->MouseX;
                            prev_my = in->MouseY;
                            dirty   = FALSE;
                            break;
                        } else if (item == 6) {
                            if (g_ShellReleaseMode) {
                                HalDisplayString("[SHELL] ABOUT_OPEN ver=" APEX_VERSION_STRING "\n");
                                AppRunSettingsTab(4);
                                Ps2FlushKeyQueue();
                                Ps2FlushMouseQueue();
                                Win32kCompositeDesktop();
                                HalDisplayString("[SHELL] ABOUT_CLOSED\n");
                            } else {
                                if (!dispatch_external_from_shell("\\APEX\\NOAPP.EXE", TRUE, w_exp)) {
                                    all_clean = FALSE;
                                }
                            }
                            prev_mx = in->MouseX;
                            prev_my = in->MouseY;
                            dirty   = FALSE;
                            break;
                        } else if (item == 7) {
                            running = FALSE;
                            break;
                        }
                    } else {
                        Win32kSetStartMenuOpen(FALSE);
                        int reg = HIT_NONE;
                        LONG rx = 0, ry = 0;
                        HWND hit = Win32kHitTest(mx, my, &reg, &rx, &ry);
                        if (hit != 0) {
                            Win32kBringToFront(hit);
                            if (reg == HIT_CLOSE_BTN) {
                                Win32kDestroyWindow(hit);
                                if (hit == w_exp) w_exp = 0;
                                if (hit == w_tsk) w_tsk = 0;
                                if (hit == w_scm) w_scm = 0;
                            } else if (reg == HIT_TITLEBAR) {
                                drag_hwnd  = hit;
                                drag_off_x = rx;
                                drag_off_y = ry;
                            }
                        } else {
                            /* Desktop shortcut icon click dispatch */
                            for (int s = 0; s < 8; ++s) {
                                LONG ix = 22 + (s / 4) * 92;
                                LONG iy = 20 + (s % 4) * 72;
                                if (mx >= ix && mx < ix + 78 &&
                                    my >= iy && my < iy + 52) {
                                    if (s == 0)      AppRunSettingsControlPanel();
                                    else if (s == 1) AppRunFileExplorer();
                                    else if (s == 2) AppRunWebBrowser();
                                    else if (s == 3) AppRunMediaPlayer();
                                    else if (s == 4) AppRunNotepad("Notepad - Untitled.txt", "");
                                    else if (s == 5) AppRunCalculator();
                                    else if (s == 6) AppRunPaint();
                                    else if (s == 7) AppRunGamesHub();
                                    Ps2FlushKeyQueue();
                                    Ps2FlushMouseQueue();
                                    break;
                                }
                            }
                        }
                    }
                } else if (l_down && drag_hwnd != 0) {
                    Win32kMoveWindow(drag_hwnd, mx - drag_off_x, my - drag_off_y);
                    dirty = TRUE;
                } else if (!l_down) {
                    drag_hwnd = 0;
                }
            } else {
                break;
            }
        }
        if (!running) break;

        LONG cur_mx = in->MouseX;
        LONG cur_my = in->MouseY;
        if (dirty) {
            Win32kCompositeDesktop();
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            dirty   = FALSE;
        } else if (cur_mx != prev_mx || cur_my != prev_my) {
            if (!EngUpdateCursorOverlay(prev_mx, prev_my, cur_mx, cur_my, ThemeGetActive()->AccentColor)) {
                Win32kCompositeDesktop();
            }
            prev_mx = cur_mx;
            prev_my = cur_my;
        }
        __asm__ __volatile__ ("sti; hlt");
    }

    Win32kSetStartMenuOpen(FALSE);
    Win32kSetContextMenu(FALSE, 0, 0);
    if (w_exp) Win32kDestroyWindow(w_exp);
    if (w_tsk) Win32kDestroyWindow(w_tsk);
    if (w_scm) Win32kDestroyWindow(w_scm);
    Win32kCompositeDesktop();
    g_LastShellExitClean = all_clean;
    HalDisplayString(all_clean ? "[SHELL] EXIT clean=1\n" : "[SHELL] EXIT clean=0\n");
}
