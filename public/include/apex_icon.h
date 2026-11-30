#ifndef APEX_ICON_H
#define APEX_ICON_H

#include "apex_types.h"

typedef enum _APEX_ICON_ID {
    ApexIconComputer   = 0,
    ApexIconFolder     = 1,
    ApexIconTerminal   = 2,
    ApexIconEditor     = 3,
    ApexIconCalculator = 4,
    ApexIconSystem     = 5,
    ApexIconRegedit    = 6,
    ApexIconPaint      = 7,
    ApexIconBrowser    = 8,
    ApexIconMedia      = 9,
    ApexIconGames      = 10,
    ApexIconNetwork    = 11,
    ApexIconInfo       = 12,
    ApexIconPower      = 13,
    ApexIconCount      = 14
} APEX_ICON_ID;

typedef struct _APEX_ICON_ENTRY {
    PCSTR           Name;
    const uint32_t *Pixels24;
    const uint32_t *Pixels16;
} APEX_ICON_ENTRY;

void  EngDrawIcon24(LONG x, LONG y, APEX_ICON_ID id);
void  EngDrawIcon16(LONG x, LONG y, APEX_ICON_ID id);
PCSTR EngGetIconName(APEX_ICON_ID id);

#endif /* APEX_ICON_H */
