#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_eventlog.h"
#include "apex_oobe.h"
#include "apex_installer_logo.h"

static void oobe_logo_plot(void *ctx, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t rgb) {
    (void)ctx;
    EngFillRect((LONG)x, (LONG)y, (LONG)w, (LONG)h, 0xFF000000U | rgb);
}

/* Retained prototype setup profile (not used for persistent authentication). */
static APEX_USER_PROFILE g_UserProfile = {
    .SetupCompleted = FALSE,
    .ComputerName   = "APEX-VM",
    .Username       = "LOCAL",
    .Password       = ""
};

const APEX_USER_PROFILE *OobeGetUserProfile(void) {
    return &g_UserProfile;
}

BOOLEAN OobeIsCompleted(void) {
    return g_UserProfile.SetupCompleted;
}

static size_t str_len(PCSTR s) {
    size_t n = 0;
    while (s && s[n]) n++;
    return n;
}

static void oobe_delay(ULONG ticks) {
    for (ULONG t = 0; t < ticks; ++t) {
        for (volatile ULONG spin = 0; spin < 350000U; ++spin) {}
    }
}

static void draw_wizard_chrome(int active_step, PCSTR heading, PCSTR subheading) {
    const APEX_THEME *th = ThemeGetActive();
    PVIDEO_MODE_INFO vm  = VideoGetModeInfo();
    LONG w = (LONG)vm->Width;
    LONG h = (LONG)vm->Height;

    /* 1. Outer Branded Background */
    EngFillGradientV(0, 0, w, h, th->DesktopBgTop, th->DesktopBgBottom);

    /* 2. Centered Wizard Container (720 x 500) with Drop Shadow */
    LONG wx = 40, wy = 50, ww = 720, wh = 500;
    EngFillRect(wx + 8, wy + 8, ww, wh, th->WindowShadow);
    EngFillRect(wx, wy, ww, wh, th->WindowFrameBg);
    EngDrawRect(wx, wy, ww, wh, th->WindowBorderDark);

    /* 3. Left 220px Monolith Sidebar */
    LONG sb_w = 220;
    EngFillGradientV(wx + 2, wy + 2, sb_w, wh - 4, 0xFF090F1EU, 0xFF172554U);
    EngFillGradientH(wx + 2, wy + 2, ww - 4, 4, th->TitleActiveLeft, th->AccentColor);

    /* Official Ape X Installer Logo (128x128 from 1000427698.jpg) */
    LONG lx = wx + (sb_w - (LONG)APEX_INSTALLER_LOGO_WIDTH) / 2;
    LONG ly = wy + 18;
    ApexInstallerLogoRender((int32_t)lx, (int32_t)ly, 1U, oobe_logo_plot, NULL);
    EngDrawRect(lx - 1, ly - 1, (LONG)APEX_INSTALLER_LOGO_WIDTH + 2, (LONG)APEX_INSTALLER_LOGO_HEIGHT + 2, th->AccentColor);
    EngDrawText(wx + 42, wy + 154, "APEX OS V" APEX_VERSION_STRING, 0xFFFFFFFFU, 0);

    static const char *steps[4] = {
        "1. WELCOME",
        "2. VISUAL THEME",
        "3. SIMULATED COPY",
        "4. DEMO PROFILE"
    };
    for (int i = 0; i < 4; ++i) {
        LONG sy = wy + 180 + i * 44;
        BOOLEAN is_cur  = (i == active_step);
        BOOLEAN is_done = (i < active_step);
        uint32_t bg = is_cur ? th->TitleActiveLeft : 0xFF0F172AU;
        uint32_t bd = is_cur ? th->AccentColor : 0xFF334155U;
        EngFillRect(wx + 16, sy, sb_w - 30, 30, bg);
        EngDrawRect(wx + 16, sy, sb_w - 30, 30, bd);
        EngDrawText(wx + 26, sy + 11, steps[i], is_cur ? 0xFFFFFFFFU : (is_done ? th->AccentColor : 0xFF94A3B8U), 0);
    }

    EngDrawText(wx + 22, wy + wh - 28, "ESC: SKIP SETUP", 0xFF64748BU, 0);

    /* 4. Right Content Area */
    LONG cx = wx + sb_w + 16;
    LONG cw = ww - sb_w - 32;
    EngFillRect(cx, wy + 18, cw, wh - 36, th->ClientBg);
    EngDrawRect(cx, wy + 18, cw, wh - 36, th->WindowBorderDark);

    /* Content Header */
    EngFillGradientH(cx + 1, wy + 19, cw - 2, 54, th->TitleActiveLeft, th->TitleActiveRight);
    EngDrawText(cx + 18, wy + 30, heading, th->TitleText, 0);
    EngDrawText(cx + 18, wy + 50, subheading, 0xFFE2E8F0U, 0);

    /* Bottom Action Bar */
    LONG by = wy + wh - 62;
    EngFillRect(cx + 1, by, cw - 2, 43, th->WindowFrameBg);
    EngFillRect(cx + 1, by, cw - 2, 1, th->WindowBorderLight);

    EngFillGradientH(cx + cw - 150, by + 9, 134, 24, th->TitleActiveLeft, th->TitleActiveRight);
    EngDrawRect(cx + cw - 150, by + 9, 134, 24, th->AccentColor);
    EngDrawText(cx + cw - 134, by + 17, active_step == 3 ? "ENTER: FINISH" : "ENTER: NEXT", th->TitleText, 0);
}

static void draw_mouse_overlay(void) {
    PINPUT_STATE in = Ps2GetInputState();
    const APEX_THEME *th = ThemeGetActive();
    static const uint8_t cur[10] = { 0x80,0xC0,0xE0,0xF0,0xF8,0xFC,0xF0,0xD8,0x8C,0x0C };
    for (LONG r = 0; r < 10; ++r) {
        for (LONG c = 0; c < 8; ++c) {
            if (cur[r] & (0x80U >> c)) {
                EngFillRect(in->MouseX + c, in->MouseY + r, 1, 1, (c == 0) ? th->AccentColor : 0xFFFFFFFFU);
            }
        }
    }
}

static BOOLEAN step_welcome(void) {
    Ps2FlushKeyQueue();
    Ps2FlushMouseQueue();
    PINPUT_STATE in = Ps2GetInputState();
    LONG prev_mx    = -1;
    LONG prev_my    = -1;
    BOOLEAN dirty   = TRUE;
    BOOLEAN emitted = FALSE;
    for (;;) {
        if (dirty || in->MouseX != prev_mx || in->MouseY != prev_my) {
            const APEX_THEME *th = ThemeGetActive();
            draw_wizard_chrome(0, "APEX OS V" APEX_VERSION_STRING " SETUP (PROTOTYPE)", "SIMULATED WIZARD - NO DISK INSTALL");

            LONG x = 294, y = 152;
            EngDrawText(x, y,      "RETAINED SETUP PROTOTYPE (NOT AN",    th->ClientText, 0);
            EngDrawText(x, y + 20, "INSTALLER). PRESS ESC TO SKIP.",       th->ClientText, 0);
#ifdef __x86_64__
            EngDrawText(x, y + 58, "ARCHITECTURE : AMD64 X86-64 LONG MODE", th->AccentColor, 0);
#else
            EngDrawText(x, y + 58, "ARCHITECTURE : I386 32-BIT PROTECTED",  th->AccentColor, 0);
#endif
            EngDrawText(x, y + 78, "DISPLAY MODE : 800X600X32 BGA LFB",     th->ClientText, 0);
            EngDrawText(x, y + 98, Fat32IsMounted() ? "STORAGE VOL  : FAT32 HARDDISK0 MOUNTED"
                                                    : "STORAGE VOL  : RAM BOOTSTRAP MODE",
                        th->ClientText, 0);
            EngDrawText(x, y + 148, "PRESS ENTER OR CLICK NEXT TO BEGIN.",  th->ClientText, 0);
            draw_mouse_overlay();
            prev_mx = in->MouseX;
            prev_my = in->MouseY;
            dirty   = FALSE;
            if (!emitted) {
                HalDisplayString("[OOBE] WELCOME_READY\n");
                emitted = TRUE;
            }
        }

        ULONG kind = 0U;
        while ((kind = Ps2PeekNextInputKind()) != 0U) {
            if (kind == 2U) {
                ULONG vk = 0, sc = 0;
                char k = 0;
                if (!Ps2PopKeyEvent(&vk, &sc, &k)) break;
                (void)sc;
                if (k == '\r' || k == '\n' || k == ' ' || vk == 0x0DU || vk == 0x20U) return TRUE;
                if (k == 27 || vk == 0x1BU) return FALSE;
            } else if (kind == 1U) {
                LONG mx = 0, my = 0;
                UCHAR btn = 0, chg = 0;
                if (!Ps2PopMouseEvent(&mx, &my, &btn, &chg)) break;
                dirty = TRUE;
                if ((chg & 1U) && (btn & 1U) && mx >= 590 && my >= 480) return TRUE;
            } else {
                break;
            }
        }
        __asm__ __volatile__ ("sti; hlt");
    }
}

static BOOLEAN step_theme_picker(void) {
    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn  = in->MouseButtons;
    for (;;) {
        const APEX_THEME *cur = ThemeGetActive();
        draw_wizard_chrome(1, "CHOOSE YOUR VISUAL STYLE", "PRESS 1-4 OR CLICK A THEME CARD");

        for (int i = 0; i < ThemeCount; ++i) {
            const APEX_THEME *t = ThemeGetById((APEX_THEME_ID)i);
            LONG bx = 292 + (i % 2) * 224;
            LONG by = 148 + (i / 2) * 140;
            LONG bw = 208, bh = 122;
            BOOLEAN sel = (t->Id == cur->Id);

            EngFillRect(bx, by, bw, bh, t->DesktopBgTop);
            EngFillGradientH(bx + 2, by + 2, bw - 4, 22, t->TitleActiveLeft, t->TitleActiveRight);
            EngDrawText(bx + 10, by + 9, t->Name, t->TitleText, 0);

            EngFillRect(bx + 10, by + 32, bw - 20, 52, t->ClientBg);
            EngDrawRect(bx + 10, by + 32, bw - 20, 52, t->WindowBorderLight);
            EngDrawText(bx + 16, by + 44, t->Tagline, t->ClientText, 0);

            char badge[24];
            badge[0] = (char)('1' + i); badge[1] = ':'; badge[2] = ' ';
            const char *lbl = sel ? "SELECTED" : "SELECT";
            int k = 0; while (lbl[k]) { badge[3 + k] = lbl[k]; k++; } badge[3 + k] = '\0';
            EngDrawText(bx + 16, by + 96, badge, sel ? t->AccentColor : t->TitleText, 0);
            EngDrawRect(bx, by, bw, bh, sel ? cur->AccentColor : cur->WindowBorderDark);
            if (sel) EngDrawRect(bx - 1, by - 1, bw + 2, bh + 2, cur->AccentColor);
        }

        draw_mouse_overlay();

        if (in->KeyPending) {
            char k = in->LastKeyAscii; in->KeyPending = FALSE;
            if (k >= '1' && k <= '4') ThemeSetActive((APEX_THEME_ID)(k - '1'));
            else if (k == '\r' || k == '\n') return TRUE;
            else if (k == 27) return FALSE;
        }
        if ((in->MouseButtons & 1U) && !(prev_btn & 1U)) {
            if (in->MouseX >= 590 && in->MouseY >= 480) return TRUE;
            for (int i = 0; i < ThemeCount; ++i) {
                LONG bx = 292 + (i % 2) * 224;
                LONG by = 148 + (i / 2) * 140;
                if (in->MouseX >= bx && in->MouseX <= bx + 208 && in->MouseY >= by && in->MouseY <= by + 122) {
                    ThemeSetActive((APEX_THEME_ID)i);
                }
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("hlt");
    }
}

static BOOLEAN step_install_progress(void) {
    static const char *tasks[5] = {
        "VERIFYING PARTITION TABLE AND FAT32 VOLUME...",
        "DEPLOYING NATIVE.EXE, CMD.EXE AND GUIAPP.EXE...",
        "SYNTHESIZING SYSTEM.HIV REGISTRY DATABASE...",
        "INITIALIZING TJF JOURNAL AND SECURITY MONITOR...",
        "CORE SYSTEM INSTALLATION COMPLETE"
    };

    const APEX_THEME *th = ThemeGetActive();
    for (int s = 0; s < 5; ++s) {
        draw_wizard_chrome(2, "SIMULATED INSTALL (PROTOTYPE)", "NO FILES ARE INSTALLED OR MODIFIED");
        LONG x = 294, y = 164;
        EngDrawText(x, y, "TARGET : \\DEVICE\\HARDDISK0\\PARTITION1", th->ClientText, 0);
        EngDrawText(x, y + 24, tasks[s], th->AccentColor, 0);

        LONG bx = x, by = y + 66, bw = 420, bh = 22;
        EngFillRect(bx, by, bw, bh, th->WindowFrameBg);
        EngDrawRect(bx, by, bw, bh, th->AccentColor);
        LONG fill = ((s + 1) * (bw - 4)) / 5;
        EngFillGradientH(bx + 2, by + 2, fill, bh - 4, th->TitleActiveLeft, th->AccentColor);
        oobe_delay(4U);
    }
    return TRUE;
}

static BOOLEAN step_user_account(void) {
    PINPUT_STATE in = Ps2GetInputState();
    UCHAR prev_btn  = in->MouseButtons;
    int active_field = 1; /* 0 = ComputerName, 1 = Username, 2 = Password */

    for (;;) {
        const APEX_THEME *th = ThemeGetActive();
        draw_wizard_chrome(3, "SESSION LABEL (PROTOTYPE ONLY)", "NOT PERSISTED  |  NO PASSWORD AUTH");

        LONG x = 294, y = 148;
        static const char *labels[3] = {
            "SESSION HOST LABEL (IN-MEMORY):",
            "SESSION USER LABEL (IN-MEMORY):",
            "UNUSED (NO AUTH IN V" APEX_VERSION_STRING "):"
        };
        char *fields[3] = {
            g_UserProfile.ComputerName,
            g_UserProfile.Username,
            g_UserProfile.Password
        };

        for (int f = 0; f < 3; ++f) {
            LONG fy = y + f * 84;
            EngDrawText(x, fy, labels[f], f == active_field ? th->AccentColor : th->ClientText, 0);
            EngFillRect(x, fy + 18, 410, 30, th->WindowFrameBg);
            EngDrawRect(x, fy + 18, 410, 30, f == active_field ? th->AccentColor : th->WindowBorderDark);

            char display[36];
            size_t len = str_len(fields[f]);
            if (f == 2) {
                for (size_t i = 0; i < len && i < 31; ++i) display[i] = '*';
                display[len < 31 ? len : 31] = '\0';
            } else {
                for (size_t i = 0; i < len && i < 31; ++i) display[i] = fields[f][i];
                display[len < 31 ? len : 31] = '\0';
            }
            if (f == active_field && len < 30) {
                display[len] = '_';
                display[len + 1] = '\0';
            }
            EngDrawText(x + 10, fy + 29, display, th->ClientText, 0);
        }

        draw_mouse_overlay();

        if (in->KeyPending) {
            char k = in->LastKeyAscii; in->KeyPending = FALSE;
            if (k == 27) return FALSE;
            if (k == '\t') {
                active_field = (active_field + 1) % 3;
            } else if (k == '\r' || k == '\n') {
                if (active_field < 2) {
                    active_field++;
                } else {
                    if (g_UserProfile.Username[0] == '\0') {
                        g_UserProfile.Username[0] = 'A'; g_UserProfile.Username[1] = 'D';
                        g_UserProfile.Username[2] = 'M'; g_UserProfile.Username[3] = 'I';
                        g_UserProfile.Username[4] = 'N'; g_UserProfile.Username[5] = '\0';
                    }
                    g_UserProfile.SetupCompleted = TRUE;
                    EventLogWrite(4720U, EventInfo, "OOBE", "First-time user account created.");
                    return TRUE;
                }
            } else if (k == '\b') {
                size_t len = str_len(fields[active_field]);
                if (len > 0) fields[active_field][len - 1] = '\0';
            } else if (k >= 0x20 && k < 0x7F) {
                size_t len = str_len(fields[active_field]);
                if (len < 24) {
                    fields[active_field][len]     = k;
                    fields[active_field][len + 1] = '\0';
                }
            }
        }
        if ((in->MouseButtons & 1U) && !(prev_btn & 1U)) {
            if (in->MouseX >= 590 && in->MouseY >= 480) {
                g_UserProfile.SetupCompleted = TRUE;
                EventLogWrite(4720U, EventInfo, "OOBE", "First-time user account created.");
                return TRUE;
            }
            for (int f = 0; f < 3; ++f) {
                LONG fy = y + f * 84 + 18;
                if (in->MouseX >= x && in->MouseX <= x + 410 && in->MouseY >= fy && in->MouseY <= fy + 30) {
                    active_field = f;
                }
            }
        }
        prev_btn = in->MouseButtons;
        __asm__ __volatile__ ("hlt");
    }
}

BOOLEAN OobeRunGraphicalSetup(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) {
        HalDisplayString("[OOBE] Graphical installer requires BGA framebuffer (-vga std).\n");
        return FALSE;
    }

    if (!step_welcome())          return FALSE;
    if (!step_theme_picker())     return FALSE;
    if (!step_install_progress()) return FALSE;
    if (!step_user_account())     return FALSE;

    HalDisplayString("[OOBE] First-time setup complete! User='");
    HalDisplayString(g_UserProfile.Username);
    HalDisplayString("' Host='");
    HalDisplayString(g_UserProfile.ComputerName);
    HalDisplayString("' Theme='");
    HalDisplayString(ThemeGetActive()->Name);
    HalDisplayString("'\n");
    return TRUE;
}
