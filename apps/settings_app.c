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

void AppRunSettingsTab(int initial_tab) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm || !vm->HardwareBacked || !vm->Framebuffer) return;

    int active_tab = initial_tab;
    if (active_tab < 0 || active_tab > 4) active_tab = 0;

    BOOLEAN is_rel = ShellIsReleaseMode();
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
    PINPUT_STATE in = Ps2GetInputState();
    LONG prev_mx = -1;
    LONG prev_my = -1;
    BOOLEAN dirty = TRUE;
    BOOLEAN running = TRUE;

    static const char *const kTabs[5] = {
        "Themes", "Wallpapers", "Session", "Services", "About Apex"
    };
    static const APEX_ICON_ID kTabIcons[5] = {
        ApexIconPaint, ApexIconComputer, ApexIconInfo, ApexIconSystem, ApexIconRegedit
    };

    while (running) {
        const APEX_THEME *th = ThemeGetActive();
        LONG cur_mx = in->MouseX;
        LONG cur_my = in->MouseY;
        if (dirty) {
            LONG sw = (LONG)vm->Width;
            LONG sh = (LONG)vm->Height;
            uint32_t *hw_fb = EngBeginFrame();

            WallpaperRenderBackground(sw, sh);

            LONG wx = 80, wy = 56, ww = 640, wh = 460;
            EngFillRect(wx + 6, wy + 6, ww, wh, th->WindowShadow);
            EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
            EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

            /* Titlebar */
            EngFillGradientH(wx + 2, wy + 2, ww - 4, 24, th->TitleActiveLeft, th->TitleActiveRight);
            EngDrawIcon16(wx + 8, wy + 6, ApexIconSystem);
            EngDrawTextFont(wx + 28, wy + 8, "Apex OS v" APEX_VERSION_STRING " - Control Panel", ApexFontUiBold, th->TitleText);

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
                EngDrawTextFont(px + 16, py + 14, "Desktop Visual Themes (Session Only)", ApexFontUiBold, th->ClientText);
                EngDrawTextFont(px + 16, py + 34, "Click a theme below to apply for this session:", ApexFontUiRegular, th->ClientText);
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
                EngDrawTextFont(px + 16, py + 14, "Built-In Wallpapers (Session Only)", ApexFontUiBold, th->ClientText);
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
                EngDrawTextFont(px + 16, py + 14, "Local Session Information", ApexFontUiBold, th->ClientText);
                EngDrawTextFont(px + 16, py + 48, "Session Mode:", ApexFontUiBold, th->ClientText);
                EngDrawTextFont(px + 140, py + 48, "Single-user live VM (no auth)", ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 74, "Session Label:", ApexFontUiBold, th->ClientText);
                EngDrawTextFont(px + 140, py + 74, prof->Username, ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 100, "Host Label:", ApexFontUiBold, th->ClientText);
                EngDrawTextFont(px + 140, py + 100, prof->ComputerName, ApexFontUiRegular, th->ClientText);
                if (is_rel) {
                    EngDrawTextFont(px + 16, py + 144, "Persistent accounts and password authentication", ApexFontUiRegular, th->ClientText);
                    EngDrawTextFont(px + 16, py + 164, "are not implemented in v" APEX_VERSION_STRING ".", ApexFontUiRegular, th->ClientText);
                    EngDrawTextFont(px + 16, py + 194, "Prototype setup wizard is disabled in release mode.", ApexFontUiRegular, th->ClientText);
                    EngDrawTextFont(px + 16, py + 214, "No OS installer is included; save work to FAT32.", ApexFontUiRegular, th->ClientText);
                } else {
                    EngFillRect(px + 16, py + 140, 260, 32, th->ButtonBg);
                    EngDrawRect(px + 16, py + 140, 260, 32, th->AccentColor);
                    EngDrawTextFont(px + 28, py + 149, "Run Setup Wizard (Prototype)", ApexFontUiBold, th->ButtonText);
                }
            } else if (active_tab == 3) {
                EngDrawTextFont(px + 16, py + 14, "Network & Executive Services", ApexFontUiBold, th->ClientText);
                EngDrawTextFont(px + 16, py + 48, "NDIS Adapter : Software Loopback (QEMU demo)", ApexFontMono, th->ClientText);
                EngDrawTextFont(px + 16, py + 70, "Networking   : Demo stub only (not production)", ApexFontMono, th->ClientText);
                EngDrawTextFont(px + 16, py + 98, "Registered Boot Services (SCM):", ApexFontUiBold, th->ClientText);
                EngDrawTextFont(px + 24, py + 122, "atapi.sys    [RUNNING]  Start=0 (ATA PIO)", ApexFontMono, th->ClientText);
                EngDrawTextFont(px + 24, py + 142, "fastfat.sys  [RUNNING]  Start=0 (FAT32)", ApexFontMono, th->ClientText);
                EngDrawTextFont(px + 24, py + 162, "bga_vbe.sys  [RUNNING]  Start=1 (800x600)", ApexFontMono, th->ClientText);
                EngDrawTextFont(px + 24, py + 182, "win32k.sys   [RUNNING]  Start=1 (GUI/GDI)", ApexFontMono, th->ClientText);
            } else {
                EngDrawTextFont(px + 16, py + 14, "Apex OS v" APEX_VERSION_STRING " - AMD64 Developer Preview", ApexFontUiBold, th->ClientText);
                EngDrawApexLogo(px + 370, py + 46, 1, th->WindowFrameBg, th->AccentColor);
                EngDrawTextFont(px + 16, py + 48, "Version      : " APEX_VERSION_STRING " (" APEX_PREVIEW_LABEL ")", ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 72, "Architecture : AMD64 (x86-64); i386 frozen at v0.2.38c", ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 96, "License      : MIT (see LICENSE & NOTICES.txt)", ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 120, "Featured App : APEX DOC STUDIO (\\APEX\\EXTM28.EXE)", ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 144, "Utilities    : md2html 0.6.0, minigzip 1.3.2, xxd 9.1", ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 168, "PE32+ DLLs   : KERNEL32, MSVCRT, USER32, GDI32 (331)", ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 192, "Storage      : Writable FAT32 (ATA PIO, 8.3 names)", ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 216, "Assets       : DejaVu Fonts + GNOME Adwaita Icons", ApexFontUiRegular, th->ClientText);
                EngDrawTextFont(px + 16, py + 252, "Press ESC or click [X] to return to desktop.", ApexFontUiRegular, th->AccentColor);
            }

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

        if (Ps2HasSecureAttention()) { running = FALSE; break; }
        ULONG kind = 0U;
        while ((kind = Ps2PeekNextInputKind()) != 0U) {
            if (kind == 2U) {
                ULONG vk = 0, sc = 0;
                char k = 0;
                UCHAR mods = 0;
                if (!Ps2PopKeyEventEx(&vk, &sc, &k, &mods)) break;
                (void)sc;
                if ((k == 27 || vk == 0x1BU) && (mods & PS2_MOD_CTRL) == 0U) { running = FALSE; break; }
                if (vk == 0x73U && (mods & PS2_MOD_ALT) != 0U) { running = FALSE; break; }
                if (k >= '1' && k <= '5') { active_tab = (int)(k - '1'); dirty = TRUE; }
            } else if (kind == 1U) {
                LONG mx = 0, my = 0;
                UCHAR btn = 0, chg = 0;
                if (!Ps2PopMouseEvent(&mx, &my, &btn, &chg)) break;
                if ((chg & 1U) && (btn & 1U)) {
                    LONG wx = 80, wy = 56, ww = 640;
                    LONG cx = wx + ww - 24, cy = wy + 5;
                    LONG sx = wx + 8, sy = wy + 34, s_w = 152;
                    LONG px = sx + s_w + 10, py = sy, pw = ww - s_w - 26;
                    if (pt_in(mx, my, cx, cy, 18, 18)) { running = FALSE; break; }
                    for (int i = 0; i < 5; ++i) {
                        LONG ty = sy + 10 + i * 38;
                        if (pt_in(mx, my, sx + 6, ty, s_w - 12, 30)) {
                            if (active_tab != i) {
                                active_tab = i;
                                dirty = TRUE;
                            }
                        }
                    }
                    if (active_tab == 0) {
                        for (ULONG i = 0; i < (ULONG)ThemeCount; ++i) {
                            LONG by = py + 64 + (LONG)i * 56;
                            if (pt_in(mx, my, px + 16, by, pw - 32, 46)) {
                                ThemeSetActive((APEX_THEME_ID)i);
                                dirty = TRUE;
                            }
                        }
                    } else if (active_tab == 1) {
                        for (ULONG i = 0; i < (ULONG)WallpaperCount; ++i) {
                            LONG by = py + 64 + (LONG)i * 54;
                            if (pt_in(mx, my, px + 16, by, pw - 32, 44)) {
                                WallpaperSetActive((APEX_WALLPAPER_ID)i);
                                dirty = TRUE;
                            }
                        }
                        if (pt_in(mx, my, px + 16, py + 296, 240, 32)) {
                            WallpaperSetGridEnabled(!WallpaperIsGridEnabled());
                            dirty = TRUE;
                        }
                    } else if (active_tab == 2 && !is_rel) {
                        if (pt_in(mx, my, px + 16, py + 140, 260, 32)) {
                            OobeRunGraphicalSetup();
                            Ps2FlushKeyQueue();
                            Ps2FlushMouseQueue();
                            dirty = TRUE;
                        }
                    }
                }
            } else {
                break;
            }
        }
        if (!running) break;
        __asm__ __volatile__ ("sti; hlt");
    }

    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
}

void AppRunSettingsControlPanel(void) {
    AppRunSettingsTab(0);
}
