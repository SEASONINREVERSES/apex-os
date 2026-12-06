#include "apex_types.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_font.h"
#include "apex_icon.h"
#include "apex_wallpaper.h"
#include "apex_apps.h"

typedef struct _EXPLORER_ITEM {
    PCSTR        Name;
    PCSTR        Type;
    PCSTR        SizeText;
    APEX_ICON_ID Icon;
    PCSTR        PreviewText;
} EXPLORER_ITEM;

static const EXPLORER_ITEM g_RootFiles[] = {
    { "APEX",       "Directory",  "<DIR>",   ApexIconFolder,   "System directory containing kernel, hives, and Ring 3 apps." },
    { "README.TXT", "Text File",  "1.2 KiB", ApexIconEditor,   "Apex OS v" APEX_VERSION_STRING " (AMD64 Developer Preview).\nDemo viewer: static sample listing." },
    { "SYSTEM.HIV", "Hive File",  "1.1 KiB", ApexIconRegedit,  "Binary APXH v1 Registry Hive (5 keys, 14 values)." },
    { "FONTS.PAK",  "Font Pack",  "23 KiB",  ApexIconPaint,    "FOSS DejaVu Sans / Bold / Mono 8-bit anti-aliased glyph pack." },
    { "ICONS.PAK",  "Icon Pack",  "46 KiB",  ApexIconPaint,    "FOSS GNOME Adwaita 24x24 + 16x16 ARGB icon pack." }
};

static const EXPLORER_ITEM g_ApexFiles[] = {
    { "NATIVE.EXE", "PE Binary",  "2.5 KiB", ApexIconTerminal, "Standalone Ring 3 Native-Mode executable (INT 2Eh / SYSCALL)." },
    { "CMD.EXE",    "PE32+ App",  "5.5 KiB", ApexIconTerminal, "64-bit Ring 3 Command Interpreter with FAT32 and Registry access." },
    { "GUIAPP.EXE", "PE32+ App",  "1.5 KiB", ApexIconComputer, "64-bit Ring 3 Win32 GUI app via Shadow SSDT Table 1." },
    { "NTDLL.DEF",  "Export Def", "483 B",   ApexIconEditor,   "Auto-generated declarative .spec export table for ntdll.dll." },
    { "USER32.DEF", "Export Def", "299 B",   ApexIconEditor,   "Auto-generated declarative .spec export table for user32.dll." }
};

static BOOLEAN pt_in(LONG px, LONG py, LONG x, LONG y, LONG w, LONG h) {
    return (BOOLEAN)(px >= x && px < x + w && py >= y && py < y + h);
}

void AppRunFileExplorer(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    int cur_dir = 0; /* 0 = C:\, 1 = C:\APEX */
    int sel_idx = 0;
    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;
    LONG prev_mx = -1, prev_my = -1;
    BOOLEAN dirty = TRUE;

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG wx = 70, wy = 50, ww = 660, wh = 468;
        LONG cx = wx + ww - 24, cy = wy + 5;
        LONG sx = wx + 8, sy = wy + 62, s_w = 148, s_h = wh - 70;
        LONG fx = sx + s_w + 8, fy = sy, fw = ww - s_w - 24, fh = s_h - 86;
        LONG dx = fx, dy = fy + fh + 6, dw = fw, dh = 80;
        LONG bx = dx + dw - 146, by = dy + 44;
        const EXPLORER_ITEM *items = (cur_dir == 0) ? g_RootFiles : g_ApexFiles;
        int item_count = 5;
        LONG cur_mx = in->MouseX, cur_my = in->MouseY;

        if (dirty) {
            LONG sw = (LONG)vm->Width;
            LONG sh = (LONG)vm->Height;
            uint32_t *hw_fb = EngBeginFrame();
            WallpaperRenderBackground(sw, sh);
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconFolder);
        EngDrawTextFont(wx + 28, wy + 8, "Apex File Explorer", ApexFontUiBold, th->TitleText);

        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        /* Address Bar */
        EngFillRect(wx + 8, wy + 32, ww - 16, 24, th->ClientBg);
        EngDrawRect(wx + 8, wy + 32, ww - 16, 24, th->WindowBorderDark);
        EngDrawTextFont(wx + 16, wy + 37,
                        (cur_dir == 0) ? "Location: C:\\ (FAT32 / Device\\Harddisk0)"
                                       : "Location: C:\\APEX\\ (System Binaries)",
                        ApexFontMono, th->ClientText);

        /* Left Navigation Pane */
        EngFillRect(sx, sy, s_w, s_h, th->ClientBg);
        EngDrawRect(sx, sy, s_w, s_h, th->WindowBorderDark);

        static const char *const kPlaces[2] = { "Local Disk (C:)", "C:\\APEX" };
        for (int i = 0; i < 2; ++i) {
            LONG py = sy + 10 + i * 36;
            BOOLEAN act = (i == cur_dir);
            EngFillRect(sx + 6, py, s_w - 12, 28, act ? th->TitleActiveLeft : th->ButtonBg);
            EngDrawRect(sx + 6, py, s_w - 12, 28, act ? th->AccentColor : th->WindowBorderLight);
            EngDrawIcon16(sx + 10, py + 6, (i == 0) ? ApexIconComputer : ApexIconFolder);
            EngDrawTextFont(sx + 30, py + 7, kPlaces[i], ApexFontUiRegular,
                            act ? th->TitleText : th->ButtonText);
        }

        /* File List Pane */
        EngFillRect(fx, fy, fw, fh, th->ClientBg);
        EngDrawRect(fx, fy, fw, fh, th->WindowBorderDark);

        EngFillRect(fx + 1, fy + 1, fw - 2, 24, th->ButtonBg);
        EngDrawTextFont(fx + 30, fy + 6, "Name", ApexFontUiBold, th->ButtonText);
        EngDrawTextFont(fx + 210, fy + 6, "Type", ApexFontUiBold, th->ButtonText);
        EngDrawTextFont(fx + 340, fy + 6, "Size", ApexFontUiBold, th->ButtonText);


        for (int i = 0; i < item_count; ++i) {
            LONG ry = fy + 28 + i * 30;
            BOOLEAN sel = (i == sel_idx);
            if (sel) {
                EngFillRect(fx + 4, ry, fw - 8, 26, th->TitleActiveLeft);
            }
            EngDrawIcon16(fx + 10, ry + 5, items[i].Icon);
            uint32_t tc = sel ? th->TitleText : th->ClientText;
            EngDrawTextFont(fx + 32, ry + 6, items[i].Name, ApexFontUiRegular, tc);
            EngDrawTextFont(fx + 210, ry + 6, items[i].Type, ApexFontUiRegular, tc);
            EngDrawTextFont(fx + 340, ry + 6, items[i].SizeText, ApexFontMono, tc);
        }

        /* Bottom Details & Open Action Bar */
        EngFillRect(dx, dy, dw, dh, th->ClientBg);
        EngDrawRect(dx, dy, dw, dh, th->WindowBorderDark);
        EngDrawTextFont(dx + 10, dy + 8, items[sel_idx].Name, ApexFontUiBold, th->ClientText);
        EngDrawTextFont(dx + 10, dy + 28, items[sel_idx].PreviewText, ApexFontUiRegular, th->ClientText);

        EngFillRect(bx, by, 136, 26, th->ButtonBg);
        EngDrawRect(bx, by, 136, 26, th->AccentColor);
        EngDrawTextFont(bx + 14, by + 6, "Open in Notepad", ApexFontUiBold, th->ButtonText);

            EngPresentFrame(hw_fb);
            cur_mx = in->MouseX;
            cur_my = in->MouseY;
            EngUpdateCursorOverlay(-1, -1, cur_mx, cur_my, th->AccentColor);
            prev_mx = cur_mx;
            prev_my = cur_my;
            dirty = FALSE;
        } else if (cur_mx != prev_mx || cur_my != prev_my) {
            if (!EngUpdateCursorOverlay(prev_mx, prev_my, cur_mx, cur_my, th->AccentColor)) {
                dirty = TRUE;
                continue;
            }
            prev_mx = cur_mx;
            prev_my = cur_my;
        }

        {
            char k = 0;
            BOOLEAN want_close = FALSE;
            if (Ps2PopLegacyAppKey(&k, &want_close) && (want_close || k == 27)) break;
        }

        BOOLEAN ldown = (in->MouseButtons & 1U) != 0;
        BOOLEAN prev_ldown = (prev_btn & 1U) != 0;
        if (ldown && !prev_ldown) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;

            for (int i = 0; i < 2; ++i) {
                LONG py = sy + 10 + i * 36;
                if (pt_in(in->MouseX, in->MouseY, sx + 6, py, s_w - 12, 28)) {
                    cur_dir = i;
                    sel_idx = 0;
                    dirty = TRUE;
                }
            }
            for (int i = 0; i < item_count; ++i) {
                LONG ry = fy + 28 + i * 30;
                if (pt_in(in->MouseX, in->MouseY, fx + 4, ry, fw - 8, 26)) {
                    if (cur_dir == 0 && i == 0 && sel_idx == 0) {
                        cur_dir = 1;
                        sel_idx = 0;
                    } else {
                        sel_idx = i;
                    }
                    dirty = TRUE;
                }
            }
            if (pt_in(in->MouseX, in->MouseY, bx, by, 136, 26)) {
                AppRunNotepad(items[sel_idx].Name, items[sel_idx].PreviewText);
                dirty = TRUE;
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("sti; hlt");
    }
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}
