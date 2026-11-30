#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_cm.h"
#include "apex_lpc.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_oobe.h"
#include "apex_wallpaper.h"
#include "apex_apps.h"
#include "apex_eventlog.h"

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

static void build_prefixed(char *dst, SIZE_T max_len, PCSTR prefix, PCSTR val) {
    SIZE_T p = 0;
    while (*prefix && p + 1 < max_len) dst[p++] = *prefix++;
    while (*val    && p + 1 < max_len) dst[p++] = *val++;
    dst[p] = '\0';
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

    HWND wlog = Win32kCreateWindow("APEX // MONOLITH LOGON", 200, 170, 400, 175, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(wlog, user_line, host_line, "PRESS ENTER OR CLICK TO SIGN IN");

    PINPUT_STATE in   = Ps2GetInputState();
    UCHAR prev_btn    = in->MouseButtons;
    BOOLEAN logged_in = FALSE;

    for (;;) {
        Win32kCompositeDesktop();

        if (in->KeyPending) {
            char k = in->LastKeyAscii;
            in->KeyPending = FALSE;
            if (k == '\n' || k == '\r' || k == ' ') { logged_in = TRUE; break; }
            if (k == 27) { logged_in = FALSE; break; }
        }
        if ((in->MouseButtons & 1U) && !(prev_btn & 1U)) {
            int reg = HIT_NONE;
            if (Win32kHitTest(in->MouseX, in->MouseY, &reg, NULL, NULL) == wlog) {
                logged_in = (reg != HIT_CLOSE_BTN);
                break;
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("hlt");
    }

    Win32kDestroyWindow(wlog);
    if (logged_in) {
        EventLogWrite(4624U, EventInfo, "Winlogon", "Interactive user logon succeeded.");
    }
    return logged_in;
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

void ShellRunInteractiveDesktop(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) {
        HalDisplayString("[SHELL] No BGA hardware framebuffer active (boot with -vga std for GUI).\n");
        return;
    }

    /* First-time boot launches the Graphical Installer & User Account Setup Wizard */
    if (!OobeIsCompleted()) {
        OobeRunGraphicalSetup();
    }

    if (!run_winlogon_screen()) {
        HalDisplayString("[WINLOGON] Logon cancelled.\n");
        return;
    }

    HWND w_exp = open_file_explorer();
    HWND w_tsk = open_task_manager();
    HWND w_scm = 0;

    PINPUT_STATE in  = Ps2GetInputState();
    UCHAR prev_btn   = 0;
    HWND  drag_hwnd  = 0;
    LONG  drag_off_x = 0;
    LONG  drag_off_y = 0;
    LONG  ty         = (LONG)vm->Height - 30;
    LONG  prev_mx    = -1;
    LONG  prev_my    = -1;
    BOOLEAN dirty    = TRUE;

    for (;;) {
        if (dirty || in->MouseX != prev_mx || in->MouseY != prev_my || in->MouseButtons != prev_btn || in->KeyPending) {
            Win32kCompositeDesktop();
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            dirty   = FALSE;
        }

        if (in->KeyPending) {
            char k = in->LastKeyAscii;
            in->KeyPending = FALSE;
            if (k == 27) break;
            if (k == 't' || k == 'T') { ThemeCycleNext(); dirty = TRUE; }
            if (k == 'w' || k == 'W') { WallpaperCycleNext(); dirty = TRUE; }
            if (k == 'a' || k == 'A') { AppRunFossSuiteHub(); dirty = TRUE; }
        }

        BOOLEAN ldown = (in->MouseButtons & 1U) != 0;
        BOOLEAN prev_ldown = (prev_btn & 1U) != 0;

        if (ldown && !prev_ldown) {
            dirty = TRUE;
            if (in->MouseX >= 4 && in->MouseX <= 80 && in->MouseY >= ty + 5) {
                Win32kSetStartMenuOpen(!Win32kIsStartMenuOpen());
            } else if (Win32kIsStartMenuOpen() && in->MouseX >= 4 && in->MouseX <= 214 &&
                       in->MouseY >= ty - 178 && in->MouseY < ty) {
                int item = (int)((in->MouseY - (ty - 170)) / 28);
                Win32kSetStartMenuOpen(FALSE);
                if (item == 0)      AppRunFileExplorer();
                else if (item == 1) AppRunSettingsControlPanel();
                else if (item == 2) AppRunNotepad("Notepad - Untitled.txt", "Welcome to Apex Notepad.\n");
                else if (item == 3) AppRunCalculator();
                else if (item == 4) AppRunRegedit();
                else if (item == 5) break;
            } else {
                Win32kSetStartMenuOpen(FALSE);
                int reg = HIT_NONE;
                LONG rx = 0, ry = 0;
                HWND hit = Win32kHitTest(in->MouseX, in->MouseY, &reg, &rx, &ry);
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
                        if (in->MouseX >= ix && in->MouseX < ix + 78 &&
                            in->MouseY >= iy && in->MouseY < iy + 52) {
                            if (s == 0)      AppRunSettingsControlPanel();
                            else if (s == 1) AppRunFileExplorer();
                            else if (s == 2) AppRunWebBrowser();
                            else if (s == 3) AppRunMediaPlayer();
                            else if (s == 4) AppRunNotepad("Notepad - Untitled.txt", "");
                            else if (s == 5) AppRunCalculator();
                            else if (s == 6) AppRunPaint();
                            else if (s == 7) AppRunGamesHub();
                            break;
                        }
                    }
                }
            }
        } else if (ldown && drag_hwnd != 0) {
            Win32kMoveWindow(drag_hwnd, in->MouseX - drag_off_x, in->MouseY - drag_off_y);
        } else if (!ldown) {
            drag_hwnd = 0;
        }

        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("hlt");
    }

    Win32kSetStartMenuOpen(FALSE);
    if (w_exp) Win32kDestroyWindow(w_exp);
    if (w_tsk) Win32kDestroyWindow(w_tsk);
    if (w_scm) Win32kDestroyWindow(w_scm);
}
