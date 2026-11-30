#ifndef APEX_THEME_H
#define APEX_THEME_H

#include "apex_types.h"

typedef enum _APEX_THEME_ID {
    ThemeMonolithObsidian = 0,
    ThemeApexClassic2003  = 1,
    ThemeAmberWorkstation = 2,
    ThemeArcticSilver     = 3,
    ThemeCount            = 4
} APEX_THEME_ID;

typedef struct _APEX_THEME {
    APEX_THEME_ID Id;
    PCSTR         Name;
    PCSTR         Tagline;
    uint32_t      DesktopBgTop;
    uint32_t      DesktopBgBottom;
    uint32_t      DesktopGrid;
    uint32_t      WindowFrameBg;
    uint32_t      WindowBorderDark;
    uint32_t      WindowBorderLight;
    uint32_t      WindowShadow;
    uint32_t      ClientBg;
    uint32_t      ClientText;
    uint32_t      TitleActiveLeft;
    uint32_t      TitleActiveRight;
    uint32_t      TitleInactiveLeft;
    uint32_t      TitleInactiveRight;
    uint32_t      TitleText;
    uint32_t      AccentColor;
    uint32_t      TaskbarBg;
    uint32_t      TaskbarText;
    uint32_t      ButtonBg;
    uint32_t      ButtonText;
} APEX_THEME, *PAPEX_THEME;

const APEX_THEME *ThemeGetActive(void);
const APEX_THEME *ThemeGetById(APEX_THEME_ID id);
void              ThemeSetActive(APEX_THEME_ID id);
void              ThemeCycleNext(void);

/* Visual style primitives */
void EngFillGradientH(LONG x, LONG y, LONG w, LONG h, uint32_t left_argb, uint32_t right_argb);
void EngFillGradientV(LONG x, LONG y, LONG w, LONG h, uint32_t top_argb, uint32_t bottom_argb);
void EngDrawApexLogo(LONG cx, LONG cy, LONG scale, uint32_t primary_argb, uint32_t accent_argb);

/* Animated Boot Splash Screen */
void Win32kShowSplashScreen(void);

#endif /* APEX_THEME_H */
