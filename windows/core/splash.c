#include "apex_types.h"
#include "apex_hal.h"
#include "apex_win32k.h"
#include "apex_theme.h"

/*
 * Static, zero-delay boot splash screen (Milestone 30 / v0.4.0).
 * - No simulated progress bar or fabricated initialization stages.
 * - No intentional spin delay.
 * - Clean no-op fallback when no BGA hardware framebuffer is active.
 */
void Win32kShowSplashScreen(void) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm || !vm->HardwareBacked || !vm->Framebuffer) {
        return;
    }

    const APEX_THEME *th = ThemeGetActive();
    LONG w = (LONG)vm->Width;
    LONG h = (LONG)vm->Height;

    /* 1. Deep slate vertical gradient backdrop with subtle grid */
    EngFillGradientV(0, 0, w, h, 0xFF050914U, 0xFF0F172AU);
    for (LONG gx = 0; gx < w; gx += 40) EngFillRect(gx, 0, 1, h, 0xFF111C33U);
    for (LONG gy = 0; gy < h; gy += 40) EngFillRect(0, gy, w, 1, 0xFF111C33U);

    /* 2. Top & bottom accent trim */
    EngFillGradientH(0, 0, w, 4, th->TitleActiveLeft, th->AccentColor);
    EngFillGradientH(0, h - 4, w, 4, th->AccentColor, th->TitleActiveRight);

    /* 3. Centered Apex geometric emblem */
    EngDrawApexLogo(w / 2, h / 2 - 72, 3, 0xFF1E293BU, th->AccentColor);

    /* 4. Honest static release identity (no simulated progress bar) */
    EngDrawText(w / 2 - 64,  h / 2 - 4,  "APEX OS V" APEX_VERSION_STRING,          0xFFFFFFFFU, 0);
#ifdef __x86_64__
    EngDrawText(w / 2 - 104, h / 2 + 18, "AMD64 DEVELOPER PREVIEW", 0xFF94A3B8U, 0);
#else
    EngDrawText(w / 2 - 124, h / 2 + 18, "DEPRECATED I386 BASELINE", 0xFF94A3B8U, 0);
#endif
    EngDrawRect(w / 2 - 140, h / 2 + 46, 280, 1, th->AccentColor);
    EngDrawText(w / 2 - 100, h / 2 + 60, "STARTING GRAPHICAL SHELL", 0xFFE2E8F0U, 0);
    VideoPresentFull();
}
