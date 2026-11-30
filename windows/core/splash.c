#include "apex_types.h"
#include "apex_hal.h"
#include "apex_win32k.h"
#include "apex_theme.h"

static void splash_delay(ULONG ticks) {
    for (ULONG t = 0; t < ticks; ++t) {
        for (volatile ULONG spin = 0; spin < 450000U; ++spin) {}
    }
}

void Win32kShowSplashScreen(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->HardwareBacked || !vm->Framebuffer) {
        return;
    }

    const APEX_THEME *th = ThemeGetActive();
    LONG w = (LONG)vm->Width;
    LONG h = (LONG)vm->Height;

    /* 1. Deep Obsidian Gradient Backdrop with Subtle Architectural Grid */
    EngFillGradientV(0, 0, w, h, 0xFF050914U, 0xFF0F172AU);
    for (LONG gx = 0; gx < w; gx += 40) EngFillRect(gx, 0, 1, h, 0xFF111C33U);
    for (LONG gy = 0; gy < h; gy += 40) EngFillRect(0, gy, w, 1, 0xFF111C33U);

    /* 2. Top & Bottom Accent Trim */
    EngFillGradientH(0, 0, w, 4, th->TitleActiveLeft, th->AccentColor);
    EngFillGradientH(0, h - 4, w, 4, th->AccentColor, th->TitleActiveRight);

    /* 3. Centered Apex Monolith Emblem */
    EngDrawApexLogo(w / 2, h / 2 - 90, 3, 0xFF1E293BU, th->AccentColor);

    /* 4. Brand Typography */
    EngDrawText(w / 2 - 112, h / 2 - 18, "APEX // MONOLITH OS", 0xFFFFFFFFU, 0);
    EngDrawText(w / 2 - 150, h / 2 + 2,  "ENTERPRISE SERVER EDITION  BUILD 5200", 0xFF94A3B8U, 0);

    /* 5. Progress Bar Frame */
    LONG bx = w / 2 - 160;
    LONG by = h / 2 + 44;
    LONG bw = 320;
    LONG bh = 14;
    EngFillRect(bx, by, bw, bh, 0xFF0B1120U);
    EngDrawRect(bx, by, bw, bh, th->AccentColor);

    static const char *stages[5] = {
        "INITIALIZING HAL AND 4-LEVEL PAGING...",
        "MOUNTING ATA STORAGE AND FAT32 VOLUME...",
        "VERIFYING REGISTRY HIVES AND SRM...",
        "STARTING WIN32K GRAPHICS AND SHELL...",
        "APEX MONOLITH SERVER READY"
    };

    for (int s = 0; s < 5; ++s) {
        LONG fill_w = ((s + 1) * (bw - 4)) / 5;
        EngFillGradientH(bx + 2, by + 2, fill_w, bh - 4, th->TitleActiveLeft, th->AccentColor);

        /* Clear & redraw status label */
        EngFillRect(w / 2 - 180, by + 24, 360, 16, 0xFF0B1324U);
        EngDrawText(w / 2 - 140, by + 28, stages[s], 0xFFE2E8F0U, 0);
        splash_delay(4U);
    }
}
