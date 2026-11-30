#include "apex_types.h"
#include "apex_win32k.h"
#include "apex_theme.h"
#include "apex_wallpaper.h"

static const APEX_WALLPAPER_DESC g_Wallpapers[WallpaperCount] = {
    { WallpaperMonolithAurora, "Monolith Aurora",  "Midnight alpine peaks with aurora glow" },
    { WallpaperApexBlueprint,  "Apex Blueprint",   "Clean architectural grid on theme gradient" },
    { WallpaperSolarHorizon,   "Solar Horizon",    "Warm amber dusk bands over obsidian horizon" },
    { WallpaperNordicSlate,    "Nordic Slate",     "Minimalist slate-blue geometric waves" }
};

static APEX_WALLPAPER_ID g_ActiveWallpaper = WallpaperMonolithAurora;
static BOOLEAN           g_ShowGrid        = TRUE;

const APEX_WALLPAPER_DESC *WallpaperGetActive(void) {
    return &g_Wallpapers[g_ActiveWallpaper];
}

const APEX_WALLPAPER_DESC *WallpaperGetByIndex(ULONG idx) {
    if (idx >= (ULONG)WallpaperCount) idx = 0;
    return &g_Wallpapers[idx];
}

void WallpaperSetActive(APEX_WALLPAPER_ID id) {
    if ((ULONG)id < (ULONG)WallpaperCount) {
        g_ActiveWallpaper = id;
    }
}

void WallpaperCycleNext(void) {
    g_ActiveWallpaper = (APEX_WALLPAPER_ID)(((ULONG)g_ActiveWallpaper + 1U) % (ULONG)WallpaperCount);
}

void WallpaperSetGridEnabled(BOOLEAN enabled) { g_ShowGrid = enabled; }
BOOLEAN WallpaperIsGridEnabled(void)          { return g_ShowGrid; }

static LONG abs_l(LONG v) { return (v < 0) ? -v : v; }

void WallpaperRenderBackground(LONG sw, LONG sh) {
    const APEX_THEME *th = ThemeGetActive();

    if (g_ActiveWallpaper == WallpaperMonolithAurora) {
        EngFillGradientV(0, 0, sw, sh, 0xFF070D1AU, 0xFF13263CU);
        /* Soft aurora ribbon */
        EngFillGradientH(0, 72, sw, 34, 0xFF0A2A3AU, 0xFF0E4D5CU);
        EngFillGradientH(80, 96, sw - 160, 22, 0xFF103F52U, 0xFF1A6B6EU);
        /* Mountain silhouettes */
        for (LONG x = 0; x < sw; x += 2) {
            LONG h1 = 150 - abs_l((x % 320) - 160) * 9 / 16;
            LONG h2 = 110 - abs_l(((x + 90) % 240) - 120) * 7 / 12;
            EngFillRect(x, sh - h1, 2, h1, 0xFF0B1524U);
            EngFillRect(x, sh - h2, 2, h2, 0xFF060C16U);
        }
        /* Subtle starfield */
        for (LONG s = 0; s < 36; ++s) {
            LONG sx = (s * 97 + 41) % sw;
            LONG sy = (s * 53 + 19) % (sh / 2);
            EngFillRect(sx, sy, 2, 2, (s % 3 == 0) ? 0xFFE2E8F0U : 0xFF94A3B8U);
        }
    } else if (g_ActiveWallpaper == WallpaperSolarHorizon) {
        EngFillGradientV(0, 0, sw, sh / 2, 0xFF1C1124U, 0xFF6B2D38U);
        EngFillGradientV(sh / 2, sh / 2, sw, sh / 2, 0xFFB85A2EU, 0xFF1A141EU);
        /* Stylized sun disc */
        LONG cx = sw / 2, cy = sh / 2 - 20, rad = 64;
        for (LONG dy = -rad; dy <= rad; dy += 2) {
            for (LONG dx = -rad; dx <= rad; dx += 2) {
                if (dx * dx + dy * dy <= rad * rad) {
                    uint32_t col = (dy < 0) ? 0xFFF59E0BU : 0xFFEA580CU;
                    EngFillRect(cx + dx, cy + dy, 2, 2, col);
                }
            }
        }
        EngFillRect(0, sh / 2 + 24, sw, sh / 2 - 24, 0xFF14111AU);
    } else if (g_ActiveWallpaper == WallpaperNordicSlate) {
        EngFillGradientV(0, 0, sw, sh, 0xFF1E293BU, 0xFF0F172AU);
        for (LONG x = 0; x < sw; x += 4) {
            LONG wave1 = 160 + ((x * 3) % 120) / 3 - abs_l((x % 200) - 100) / 3;
            LONG wave2 = 95  + abs_l(((x + 60) % 260) - 130) / 4;
            EngFillRect(x, sh - wave1, 4, wave1, 0xFF28374FU);
            EngFillRect(x, sh - wave2, 4, wave2, 0xFF172234U);
        }
    } else {
        /* WallpaperApexBlueprint */
        EngFillGradientV(0, 0, sw, sh, th->DesktopBgTop, th->DesktopBgBottom);
    }

    if (g_ShowGrid) {
        for (LONG gx = 0; gx < sw; gx += 48) EngFillRect(gx, 0, 1, sh, th->DesktopGrid);
        for (LONG gy = 0; gy < sh; gy += 48) EngFillRect(0, gy, sw, 1, th->DesktopGrid);
    }
}
