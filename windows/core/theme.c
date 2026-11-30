#include "apex_types.h"
#include "apex_win32k.h"
#include "apex_theme.h"

static const APEX_THEME g_Themes[ThemeCount] = {
    /* 0: MONOLITH OBSIDIAN (Signature Default) */
    {
        .Id                 = ThemeMonolithObsidian,
        .Name               = "MONOLITH OBSIDIAN",
        .Tagline            = "SLEEK DARK INDUSTRIAL",
        .DesktopBgTop       = 0xFF0B1120U,
        .DesktopBgBottom    = 0xFF172554U,
        .DesktopGrid        = 0xFF1E293BU,
        .WindowFrameBg      = 0xFF1E293BU,
        .WindowBorderDark   = 0xFF090D16U,
        .WindowBorderLight  = 0xFF475569U,
        .WindowShadow       = 0xFF050811U,
        .ClientBg           = 0xFF0F172AU,
        .ClientText         = 0xFFF1F5F9U,
        .TitleActiveLeft    = 0xFF0284C7U,
        .TitleActiveRight   = 0xFF1E3A8AU,
        .TitleInactiveLeft  = 0xFF334155U,
        .TitleInactiveRight = 0xFF1E293BU,
        .TitleText          = 0xFFFFFFFFU,
        .AccentColor        = 0xFF38BDF8U,
        .TaskbarBg          = 0xFF0F172AU,
        .TaskbarText        = 0xFFE2E8F0U,
        .ButtonBg           = 0xFF334155U,
        .ButtonText         = 0xFFF8FAFCU
    },
    /* 1: APEX CLASSIC 2003 */
    {
        .Id                 = ThemeApexClassic2003,
        .Name               = "APEX CLASSIC 2003",
        .Tagline            = "SERVER 2003 HERITAGE",
        .DesktopBgTop       = 0xFF006B6BU,
        .DesktopBgBottom    = 0xFF004D4DU,
        .DesktopGrid        = 0xFF005C5CU,
        .WindowFrameBg      = 0xFFD4D0C8U,
        .WindowBorderDark   = 0xFF404040U,
        .WindowBorderLight  = 0xFFFFFFFFU,
        .WindowShadow       = 0xFF003333U,
        .ClientBg           = 0xFFFFFFFFU,
        .ClientText         = 0xFF000000U,
        .TitleActiveLeft    = 0xFF0A246AU,
        .TitleActiveRight   = 0xFF3A6EA5U,
        .TitleInactiveLeft  = 0xFF808080U,
        .TitleInactiveRight = 0xFFA6A6A6U,
        .TitleText          = 0xFFFFFFFFU,
        .AccentColor        = 0xFF3A6EA5U,
        .TaskbarBg          = 0xFFD4D0C8U,
        .TaskbarText        = 0xFF000000U,
        .ButtonBg           = 0xFFD4D0C8U,
        .ButtonText         = 0xFF000000U
    },
    /* 2: AMBER WORKSTATION */
    {
        .Id                 = ThemeAmberWorkstation,
        .Name               = "AMBER WORKSTATION",
        .Tagline            = "WARM PHOSPHOR CONSOLE",
        .DesktopBgTop       = 0xFF14110FU,
        .DesktopBgBottom    = 0xFF291D14U,
        .DesktopGrid        = 0xFF2E2219U,
        .WindowFrameBg      = 0xFF261E18U,
        .WindowBorderDark   = 0xFF0D0A08U,
        .WindowBorderLight  = 0xFF574435U,
        .WindowShadow       = 0xFF090705U,
        .ClientBg           = 0xFF18130FU,
        .ClientText         = 0xFFFEF3C7U,
        .TitleActiveLeft    = 0xFFD97706U,
        .TitleActiveRight   = 0xFF78350FU,
        .TitleInactiveLeft  = 0xFF44372DU,
        .TitleInactiveRight = 0xFF29201AU,
        .TitleText          = 0xFFFFFFFFU,
        .AccentColor        = 0xFFF59E0BU,
        .TaskbarBg          = 0xFF1C1612U,
        .TaskbarText        = 0xFFFDE68AU,
        .ButtonBg           = 0xFF3B2E24U,
        .ButtonText         = 0xFFFEF3C7U
    },
    /* 3: ARCTIC SILVER */
    {
        .Id                 = ThemeArcticSilver,
        .Name               = "ARCTIC SILVER",
        .Tagline            = "CRISP LIGHT ENTERPRISE",
        .DesktopBgTop       = 0xFFCBD5E1U,
        .DesktopBgBottom    = 0xFF94A3B8U,
        .DesktopGrid        = 0xFFB0BEC5U,
        .WindowFrameBg      = 0xFFE2E8F0U,
        .WindowBorderDark   = 0xFF475569U,
        .WindowBorderLight  = 0xFFFFFFFFU,
        .WindowShadow       = 0xFF64748BU,
        .ClientBg           = 0xFFF8FAFCU,
        .ClientText         = 0xFF0F172AU,
        .TitleActiveLeft    = 0xFF1D4ED8U,
        .TitleActiveRight   = 0xFF2563EBU,
        .TitleInactiveLeft  = 0xFF94A3B8U,
        .TitleInactiveRight = 0xFFCBD5E1U,
        .TitleText          = 0xFFFFFFFFU,
        .AccentColor        = 0xFF2563EBU,
        .TaskbarBg          = 0xFFE2E8F0U,
        .TaskbarText        = 0xFF0F172AU,
        .ButtonBg           = 0xFFF1F5F9U,
        .ButtonText         = 0xFF0F172AU
    }
};

static APEX_THEME_ID g_ActiveTheme = ThemeMonolithObsidian;

const APEX_THEME *ThemeGetActive(void) {
    return &g_Themes[g_ActiveTheme];
}

const APEX_THEME *ThemeGetById(APEX_THEME_ID id) {
    if (id >= ThemeCount) return &g_Themes[0];
    return &g_Themes[id];
}

void ThemeSetActive(APEX_THEME_ID id) {
    if (id < ThemeCount) g_ActiveTheme = id;
}

void ThemeCycleNext(void) {
    g_ActiveTheme = (APEX_THEME_ID)((g_ActiveTheme + 1U) % ThemeCount);
}

static uint32_t lerp_argb(uint32_t c0, uint32_t c1, LONG num, LONG den) {
    if (den <= 0) return c0;
    uint32_t r0 = (c0 >> 16) & 0xFFU, g0 = (c0 >> 8) & 0xFFU, b0 = c0 & 0xFFU;
    uint32_t r1 = (c1 >> 16) & 0xFFU, g1 = (c1 >> 8) & 0xFFU, b1 = c1 & 0xFFU;
    uint32_t r = (uint32_t)((LONG)r0 + (((LONG)r1 - (LONG)r0) * num) / den);
    uint32_t g = (uint32_t)((LONG)g0 + (((LONG)g1 - (LONG)g0) * num) / den);
    uint32_t b = (uint32_t)((LONG)b0 + (((LONG)b1 - (LONG)b0) * num) / den);
    return 0xFF000000U | (r << 16) | (g << 8) | b;
}

void EngFillGradientH(LONG x, LONG y, LONG w, LONG h, uint32_t left_argb, uint32_t right_argb) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->Framebuffer || w <= 0 || h <= 0) return;

    LONG x0 = (x < 0) ? 0 : x;
    LONG y0 = (y < 0) ? 0 : y;
    LONG x1 = (x + w > (LONG)vm->Width)  ? (LONG)vm->Width  : (x + w);
    LONG y1 = (y + h > (LONG)vm->Height) ? (LONG)vm->Height : (y + h);

    for (LONG px = x0; px < x1; ++px) {
        uint32_t col = lerp_argb(left_argb, right_argb, px - x, w);
        for (LONG py = y0; py < y1; ++py) {
            vm->Framebuffer[py * (LONG)vm->Width + px] = col;
        }
    }
}

void EngFillGradientV(LONG x, LONG y, LONG w, LONG h, uint32_t top_argb, uint32_t bottom_argb) {
    PVIDEO_MODE_INFO vm = VideoGetModeInfo();
    if (!vm->Framebuffer || w <= 0 || h <= 0) return;

    LONG x0 = (x < 0) ? 0 : x;
    LONG y0 = (y < 0) ? 0 : y;
    LONG x1 = (x + w > (LONG)vm->Width)  ? (LONG)vm->Width  : (x + w);
    LONG y1 = (y + h > (LONG)vm->Height) ? (LONG)vm->Height : (y + h);

    for (LONG py = y0; py < y1; ++py) {
        uint32_t col = lerp_argb(top_argb, bottom_argb, py - y, h);
        uint32_t *row = vm->Framebuffer + (py * (LONG)vm->Width);
        for (LONG px = x0; px < x1; ++px) row[px] = col;
    }
}

/* Geometric Apex Monolith Emblem: sharp obelisk chevron + glowing core */
void EngDrawApexLogo(LONG cx, LONG cy, LONG scale, uint32_t primary_argb, uint32_t accent_argb) {
    if (scale < 1) scale = 1;
    LONG h = 28 * scale;
    LONG base_w = 24 * scale;

    /* Outer diamond/obelisk silhouette */
    for (LONG row = 0; row < h; ++row) {
        LONG half_w = (row * base_w) / (2 * h);
        if (half_w < 1) half_w = 1;
        EngFillRect(cx - half_w, cy - (h / 2) + row, half_w * 2, 1, primary_argb);
    }

    /* Inner glowing monolith pillar */
    LONG pillar_w = 4 * scale;
    LONG pillar_h = 16 * scale;
    EngFillRect(cx - pillar_w / 2, cy - pillar_h / 2 + (3 * scale), pillar_w, pillar_h, accent_argb);

    /* Accent horizon bar */
    EngFillRect(cx - (base_w / 2) - (4 * scale), cy + (h / 2) + (2 * scale),
                base_w + (8 * scale), 2 * scale, accent_argb);
}
