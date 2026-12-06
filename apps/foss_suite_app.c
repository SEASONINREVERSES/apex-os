#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_ldr.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_apps.h"

/*
 * Phase 16: Preinstalled FOSS App Suite Launcher & Utilities
 *   1. System Monitor & Qt 5.15 / SSE2 Runtime Inspector
 *   2. Archive & Asset Pack Inspector (FONTS.PAK / ICONS.PAK / FAT32)
 *   3. Document & License Reader
 */
static void wait_app_close(HWND w) {
    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn  = in->MouseButtons;
    LONG prev_mx    = -1;
    LONG prev_my    = -1;
    BOOLEAN dirty   = TRUE;
    for (;;) {
        LONG cur_mx = in->MouseX, cur_my = in->MouseY;
        if (dirty) {
            Win32kCompositeDesktop();
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            dirty = FALSE;
        } else if (cur_mx != prev_mx || cur_my != prev_my) {
            if (!EngUpdateCursorOverlay(prev_mx, prev_my, cur_mx, cur_my, ThemeGetActive()->AccentColor)) {
                Win32kCompositeDesktop();
            }
            prev_mx = cur_mx;
            prev_my = cur_my;
        }
        {
            char k = 0;
            BOOLEAN want_close = FALSE;
            if (Ps2PopLegacyAppKey(&k, &want_close)) {
                if (want_close || k == 27 || k == 'q' || k == 'Q' || k == '\r' || k == '\n') break;
            }
        }
        if ((in->MouseButtons & 1U) && !(prev_btn & 1U)) {
            int reg = HIT_NONE;
            if (Win32kHitTest(in->MouseX, in->MouseY, &reg, NULL, NULL) == w &&
                reg == HIT_CLOSE_BTN) {
                break;
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("sti; hlt");
    }
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}

void AppRunSystemMonitor(void) {
    HWND w = Win32kCreateWindow("APEX SYSTEM INFO (DEMO)", 110, 90, 560, 210, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(w,
                             "APEX OS v" APEX_VERSION_STRING " - AMD64 Developer Preview (MIT)",
                             "PE32+ DLLS: KERNEL32, MSVCRT, USER32, GDI32 (331 exports)",
                             "NOTE: Qt5 and Wine runtimes are NOT bundled in v" APEX_VERSION_STRING);
    wait_app_close(w);
    Win32kDestroyWindow(w);
}

void AppRunArchiveInspector(void) {
    HWND w = Win32kCreateWindow("APEX ASSET INSPECTOR (DEMO)", 130, 110, 540, 200, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(w,
                             "FONTS.PAK : DejaVu Sans/Bold/Mono glyph pack",
                             "ICONS.PAK : GNOME Adwaita 16x16 / 24x24 ARGB icons",
                             "UTILS     : MD2HTML.EXE, MINIGZIP.EXE, XXD.EXE");
    wait_app_close(w);
    Win32kDestroyWindow(w);
}

void AppRunDocumentReader(void) {
    HWND w = Win32kCreateWindow("APEX LICENSE SUMMARY (DEMO)", 140, 120, 540, 200, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(w,
                             "APEX OS v" APEX_VERSION_STRING " - AMD64 Developer Preview (MIT)",
                             "UTILITIES: md4c (MIT), zlib (Zlib), xxd (Vim)",
                             "ASSETS   : DejaVu Fonts, GNOME Adwaita Icons");
    wait_app_close(w);
    Win32kDestroyWindow(w);
}

void AppRunFossSuiteHub(void) {
    HWND w = Win32kCreateWindow("APEX BUILT-IN DEMO HUB (INTERNAL)", 90, 70, 620, 240, WS_VISIBLE | WS_CAPTION);
    Win32kSetWindowTextLines(w,
                             "[1] System Monitor  [2] Archive Inspector  [3] Doc Reader",
                             "[4] Browser  [5] Media Player  [6] Paint  [7] Games Suite",
                             "[8] Settings [9] File Explorer [ESC] Close Hub");

    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn  = in->MouseButtons;
    LONG prev_mx    = -1;
    LONG prev_my    = -1;
    BOOLEAN dirty   = TRUE;
    for (;;) {
        LONG cur_mx = in->MouseX, cur_my = in->MouseY;
        if (dirty) {
            Win32kCompositeDesktop();
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            dirty = FALSE;
        } else if (cur_mx != prev_mx || cur_my != prev_my) {
            if (!EngUpdateCursorOverlay(prev_mx, prev_my, cur_mx, cur_my, ThemeGetActive()->AccentColor)) {
                Win32kCompositeDesktop();
            }
            prev_mx = cur_mx;
            prev_my = cur_my;
        }
        char k = 0;
        BOOLEAN want_close = FALSE;
        if (Ps2PopLegacyAppKey(&k, &want_close)) {
            if (want_close || k == 27 || k == 'q' || k == 'Q') break;
            if (k == '1') { AppRunSystemMonitor(); dirty = TRUE; }
            else if (k == '2') { AppRunArchiveInspector(); dirty = TRUE; }
            else if (k == '3') { AppRunDocumentReader(); dirty = TRUE; }
            else if (k == '4') { AppRunWebBrowser(); dirty = TRUE; }
            else if (k == '5') { AppRunMediaPlayer(); dirty = TRUE; }
            else if (k == '6') { AppRunPaint(); dirty = TRUE; }
            else if (k == '7') { AppRunGamesHub(); dirty = TRUE; }
            else if (k == '8') { AppRunSettingsControlPanel(); dirty = TRUE; }
            else if (k == '9') { AppRunFileExplorer(); dirty = TRUE; }
        }
        if ((in->MouseButtons & 1U) && !(prev_btn & 1U)) {
            int reg = HIT_NONE;
            if (Win32kHitTest(in->MouseX, in->MouseY, &reg, NULL, NULL) == w &&
                reg == HIT_CLOSE_BTN) {
                break;
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("sti; hlt");
    }
    Win32kDestroyWindow(w);
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}
