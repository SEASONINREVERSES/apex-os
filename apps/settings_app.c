#include "apex_types.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_font.h"
#include "apex_icon.h"
#include "apex_wallpaper.h"
#include "apex_oobe.h"
#include "apex_apps.h"

static BOOLEAN pt_in(LONG px, LONG py, LONG x, LONG y, LONG w, LONG h) {
    return (BOOLEAN)(px >= x && px < x + w && py >= y && py < y + h);
}

static void draw_cursor_overlay(LONG mx, LONG my, uint32_t accent) {
    static const uint8_t cur[10] = { 0x80,0xC0,0xE0,0xF0,0xF8,0xFC,0xF0,0xD8,0x8C,0x0C };
    for (LONG r = 0; r < 10; ++r) {
        for (LONG c = 0; c < 8; ++c) {
            if (cur[r] & (0x80U >> c)) {
                EngFillRect(mx + c + 1, my + r + 1, 1, 1, 0xFF000000U);
                EngFillRect(mx + c, my + r, 1, 1, (c == 0) ? accent : 0xFFFFFFFFU);
            }
        }
    }
}

void AppRunSettingsControlPanel(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) return;

    int active_tab = 0; /* 0=Themes, 1=Wallpapers, 2=Account, 3=Services, 4=About */
    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn = in->MouseButtons;

    static const char *const kTabs[5] = {
        "Themes", "Wallpapers", "User Account", "Services", "About Apex"
    };
    static const APEX_ICON_ID kTabIcons[5] = {
        ApexIconPaint, ApexIconComputer, ApexIconInfo, ApexIconSystem, ApexIconRegedit
    };

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        LONG sw = (LONG)vm->Width;
        LONG sh = (LONG)vm->Height;

        WallpaperRenderBackground(sw, sh);

        LONG wx = 80, wy = 56, ww = 640, wh = 460;
        EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
        EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
        EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

        /* Titlebar */
        EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
        EngDrawIcon16(wx + 8, wy + 6, ApexIconSystem);
        EngDrawTextFont(wx + 28, wy + 8, "Apex Control Panel - System Settings", ApexFontUiBold, th->TitleText);

        /* Close button */
        LONG cx = wx + ww - 24, cy = wy + 5;
        EngFillRect(cx, cy, 18, 18, th->ButtonBg);
        EngDrawRect(cx, cy, 18, 18, th->WindowBorderDark);
        EngDrawTextFont(cx + 5, cy + 2, "X", ApexFontUiBold, th->ButtonText);

        /* Sidebar */
        LONG sx = wx + 8, sy = wy + 34, s_w = 152, s_h = wh - 42;
        EngFillRect(sx, sy, s_w, s_h, th->ClientBg);
        EngDrawRect(sx, sy, s_w, s_h, th->WindowBorderDark);

        for (int i = 0; i < 5; ++i) {
            LONG ty = sy + 10 + i * 38;
            BOOLEAN sel = (i == active_tab);
            EngFillRect(sx + 6, ty, s_w - 12, 30, sel ? th->TitleActiveLeft : th->ButtonBg);
            EngDrawRect(sx + 6, ty, s_w - 12, 30, sel ? th->AccentColor : th->WindowBorderLight);
            EngDrawIcon16(sx + 12, ty + 7, kTabIcons[i]);
            EngDrawTextFont(sx + 34, ty + 8, kTabs[i],
                            sel ? ApexFontUiBold : ApexFontUiRegular,
                            sel ? th->TitleText : th->ButtonText);
        }

        /* Content Panel */
        LONG px = sx + s_w + 10, py = sy, pw = ww - s_w - 26, ph = s_h;
        EngFillRect(px, py, pw, ph, th->ClientBg);
        EngDrawRect(px, py, pw, ph, th->WindowBorderDark);

        if (active_tab == 0) {
            EngDrawTextFont(px + 16, py + 14, "Desktop Visual Themes", ApexFontUiBold, th->ClientText);
            EngDrawTextFont(px + 16, py + 34, "Click a theme below to apply it immediately:", ApexFontUiRegular, th->ClientText);
            for (ULONG i = 0; i < (ULONG)ThemeCount; ++i) {
                const APEX_THEME *cand = ThemeGetById((APEX_THEME_ID)i);
                BOOLEAN is_cur = (cand == th);
                LONG by = py + 64 + (LONG)i * 56;
                EngFillRect(px + 16, by, pw - 32, 46, is_cur ? th->TitleActiveLeft : th->ButtonBg);
                EngDrawRect(px + 16, by, pw - 32, 46, is_cur ? th->AccentColor : th->WindowBorderLight);
                EngFillGradientH(px + 24, by + 10, 44, 26, cand->TitleActiveLeft, cand->TitleActiveRight);
                EngDrawRect(px + 24, by + 10, 44, 26, cand->AccentColor);
                EngDrawTextFont(px + 80, by + 14, cand->Name, ApexFontUiBold,
                                is_cur ? th->TitleText : th->ButtonText);
            }
        } else if (active_tab == 1) {
            EngDrawTextFont(px + 16, py + 14, "Free-to-Use Desktop Wallpapers", ApexFontUiBold, th->ClientText);
            EngDrawTextFont(px + 16, py + 34, "Select a built-in wallpaper and grid preference:", ApexFontUiRegular, th->ClientText);
            const APEX_WALLPAPER_DESC *cur_wp = WallpaperGetActive();
            for (ULONG i = 0; i < (ULONG)WallpaperCount; ++i) {
                const APEX_WALLPAPER_DESC *wp = WallpaperGetByIndex(i);
                BOOLEAN is_cur = (wp->Id == cur_wp->Id);
                LONG by = py + 64 + (LONG)i * 54;
                EngFillRect(px + 16, by, pw - 32, 44, is_cur ? th->TitleActiveLeft : th->ButtonBg);
                EngDrawRect(px + 16, by, pw - 32, 44, is_cur ? th->AccentColor : th->WindowBorderLight);
                EngDrawTextFont(px + 26, by + 6, wp->Name, ApexFontUiBold,
                                is_cur ? th->TitleText : th->ButtonText);
                EngDrawTextFont(px + 26, by + 23, wp->Description, ApexFontUiRegular,
                                is_cur ? th->TitleText : th->ButtonText);
            }
            LONG gy = py + 296;
            EngFillRect(px + 16, gy, 240, 32, th->ButtonBg);
            EngDrawRect(px + 16, gy, 240, 32, th->AccentColor);
            EngDrawTextFont(px + 28, gy + 9,
                            WallpaperIsGridEnabled() ? "Architectural Grid: ON (Click)" : "Architectural Grid: OFF (Click)",
                            ApexFontUiBold, th->ButtonText);
        } else if (active_tab == 2) {
            const APEX_USER_PROFILE *prof = OobeGetUserProfile();
            EngDrawTextFont(px + 16, py + 14, "User Account & OOBE Profile", ApexFontUiBold, th->ClientText);
            EngDrawTextFont(px + 16, py + 48, "Username:", ApexFontUiBold, th->ClientText);
            EngDrawTextFont(px + 130, py + 48, prof->Username, ApexFontUiRegular, th->ClientText);
            EngDrawTextFont(px + 16, py + 74, "Computer Name:", ApexFontUiBold, th->ClientText);
            EngDrawTextFont(px + 130, py + 74, prof->ComputerName, ApexFontUiRegular, th->ClientText);
            EngDrawTextFont(px + 16, py + 100, "Privilege Role:", ApexFontUiBold, th->ClientText);
            EngDrawTextFont(px + 130, py + 100, "Administrators (SID S-1-5-32-544)", ApexFontUiRegular, th->ClientText);
            EngFillRect(px + 16, py + 140, 220, 32, th->ButtonBg);
            EngDrawRect(px + 16, py + 140, 220, 32, th->AccentColor);
            EngDrawTextFont(px + 28, py + 149, "Re-run OOBE Setup Wizard", ApexFontUiBold, th->ButtonText);
        } else if (active_tab == 3) {
            EngDrawTextFont(px + 16, py + 14, "Network & Executive Services", ApexFontUiBold, th->ClientText);
            EngDrawTextFont(px + 16, py + 48, "NDIS Adapter : RTL8139 DMA Fast Ethernet", ApexFontMono, th->ClientText);
            EngDrawTextFont(px + 16, py + 70, "IPv4 Stack   : 10.0.2.15 / Gateway 10.0.2.2", ApexFontMono, th->ClientText);
            EngDrawTextFont(px + 16, py + 98, "Active Kernel Drivers:", ApexFontUiBold, th->ClientText);
            EngDrawTextFont(px + 24, py + 122, "atapi.sys    [RUNNING]  Start=0 (Boot)", ApexFontMono, th->ClientText);
            EngDrawTextFont(px + 24, py + 142, "fastfat.sys  [RUNNING]  Start=0 (Boot)", ApexFontMono, th->ClientText);
            EngDrawTextFont(px + 24, py + 162, "tjf.sys      [RUNNING]  Start=0 (ARIES WAL)", ApexFontMono, th->ClientText);
            EngDrawTextFont(px + 24, py + 182, "win32k.sys   [RUNNING]  Start=1 (System)", ApexFontMono, th->ClientText);
        } else {
            EngDrawTextFont(px + 16, py + 14, APEX_RELEASE_NAME, ApexFontUiBold, th->ClientText);
            EngDrawApexLogo(px + 340, py + 36, 1, th->WindowFrameBg, th->AccentColor);
            EngDrawTextFont(px + 16, py + 48, "Kernel Architecture : Dual-Arch (i386 / amd64)", ApexFontUiRegular, th->ClientText);
            EngDrawTextFont(px + 16, py + 72, "Typography          : DejaVu Sans / Bold / Mono (FOSS)", ApexFontUiRegular, th->ClientText);
            EngDrawTextFont(px + 16, py + 96, "Iconography         : GNOME Adwaita ARGB Pack (FOSS)", ApexFontUiRegular, th->ClientText);
            EngDrawTextFont(px + 16, py + 120, "Exception Model     : Clean-Room Portable SEH + Guarded MM", ApexFontUiRegular, th->ClientText);
            EngDrawTextFont(px + 16, py + 144, "Storage Engine      : FAT32 + TJF ($MFT USA + ARIES WAL)", ApexFontUiRegular, th->ClientText);
        }

        draw_cursor_overlay(in->MouseX, in->MouseY, th->AccentColor);

        if (in->KeyPending) {
            char k = in->LastKeyAscii;
            in->KeyPending = FALSE;
            if (k == 27) break;
            if (k >= '1' && k <= '5') active_tab = (int)(k - '1');
        }

        BOOLEAN ldown = (in->MouseButtons & 1U) != 0;
        BOOLEAN prev_ldown = (prev_btn & 1U) != 0;
        if (ldown && !prev_ldown) {
            if (pt_in(in->MouseX, in->MouseY, cx, cy, 18, 18)) break;

            for (int i = 0; i < 5; ++i) {
                LONG ty = sy + 10 + i * 38;
                if (pt_in(in->MouseX, in->MouseY, sx + 6, ty, s_w - 12, 30)) {
                    active_tab = i;
                }
            }

            if (active_tab == 0) {
                for (ULONG i = 0; i < (ULONG)ThemeCount; ++i) {
                    LONG by = py + 64 + (LONG)i * 56;
                    if (pt_in(in->MouseX, in->MouseY, px + 16, by, pw - 32, 46)) {
                        ThemeSetActive((APEX_THEME_ID)i);
                    }
                }
            } else if (active_tab == 1) {
                for (ULONG i = 0; i < (ULONG)WallpaperCount; ++i) {
                    LONG by = py + 64 + (LONG)i * 54;
                    if (pt_in(in->MouseX, in->MouseY, px + 16, by, pw - 32, 44)) {
                        WallpaperSetActive((APEX_WALLPAPER_ID)i);
                    }
                }
                if (pt_in(in->MouseX, in->MouseY, px + 16, py + 296, 240, 32)) {
                    WallpaperSetGridEnabled(!WallpaperIsGridEnabled());
                }
            } else if (active_tab == 2) {
                if (pt_in(in->MouseX, in->MouseY, px + 16, py + 140, 220, 32)) {
                    OobeRunGraphicalSetup();
                }
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("hlt");
    }
}
