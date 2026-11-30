#ifndef APEX_WALLPAPER_H
#define APEX_WALLPAPER_H

#include "apex_types.h"

typedef enum _APEX_WALLPAPER_ID {
    WallpaperMonolithAurora = 0,
    WallpaperApexBlueprint  = 1,
    WallpaperSolarHorizon   = 2,
    WallpaperNordicSlate    = 3,
    WallpaperCount          = 4
} APEX_WALLPAPER_ID;

typedef struct _APEX_WALLPAPER_DESC {
    APEX_WALLPAPER_ID Id;
    PCSTR             Name;
    PCSTR             Description;
} APEX_WALLPAPER_DESC;

const APEX_WALLPAPER_DESC *WallpaperGetActive(void);
const APEX_WALLPAPER_DESC *WallpaperGetByIndex(ULONG idx);
void                       WallpaperSetActive(APEX_WALLPAPER_ID id);
void                       WallpaperCycleNext(void);
void                       WallpaperSetGridEnabled(BOOLEAN enabled);
BOOLEAN                    WallpaperIsGridEnabled(void);
void                       WallpaperRenderBackground(LONG sw, LONG sh);

#endif /* APEX_WALLPAPER_H */
