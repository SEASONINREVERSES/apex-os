#ifndef APEX_QT_M39_H
#define APEX_QT_M39_H

#include <stdint.h>
#include <stddef.h>
#include "apex_gdi_user.h"
#include "apex_ext2.h"

/* ============================================================================
 * Milestone 39 (0.4.10): Qt Widgets Application & Platform Plugin Qualification
 *
 * Scoped Apex-native Windows platform plugin (QWINDOWS.DLL) and Widgets
 * document editor (APEXQT.EXE) exercising M33 GDI/USER, M34 writable ext2,
 * M35 runtime/config, and M38 shlwapi/version contracts (M39-T01..T08).
 * ============================================================================ */

#define APEX_QT_PLUGIN_ABI_V1          0x00050F01U /* Qt 5.15-aligned ABI v1 */
#define APEX_QT_DOC_MAX_BYTES          2048U
#define APEX_QT_MAX_MENUS              4U
#define APEX_QT_MAX_MENU_ITEMS         6U
#define APEX_QT_MAX_TIMERS             4U
#define APEX_QT_FONT_GLYPH_W           8U
#define APEX_QT_FONT_GLYPH_H           16U

typedef enum _APEX_QT_ERROR {
    APEX_QT_OK                         = 0,
    APEX_QT_ERR_INVALID_ARG            = 1,
    APEX_QT_ERR_MISSING_PLUGIN         = 2,
    APEX_QT_ERR_PLUGIN_ABI_MISMATCH    = 3,
    APEX_QT_ERR_MISSING_DEP            = 4,
    APEX_QT_ERR_WINDOW_CREATE_FAILED   = 5,
    APEX_QT_ERR_SURFACE_ALLOC_FAILED   = 6,
    APEX_QT_ERR_EXT2_IO_FAILED         = 7
} APEX_QT_ERROR;

typedef enum _APEX_QT_FOCUS_WIDGET {
    APEX_QT_WIDGET_MENUBAR             = 0,
    APEX_QT_WIDGET_EDITOR              = 1,
    APEX_QT_WIDGET_SCROLLBAR           = 2,
    APEX_QT_WIDGET_DIALOG_OK           = 3,
    APEX_QT_WIDGET_DIALOG_CANCEL       = 4
} APEX_QT_FOCUS_WIDGET;

typedef struct _APEX_QT_PLATFORM_PLUGIN {
    const char *PluginName;        /* e.g. "qwindows.dll" */
    const char *PlatformKey;       /* e.g. "windows" */
    uint32_t    AbiVersion;        /* Must equal APEX_QT_PLUGIN_ABI_V1 */
    BOOLEAN     HasGdiBacking;     /* TRUE for Win32 GDI software raster */
    BOOLEAN     HasCoreDep;        /* Required runtime dependency present */
    BOOLEAN     HasGuiDep;         /* Required GUI dependency present */
    BOOLEAN     HasWidgetsDep;     /* Required Widgets dependency present */
} APEX_QT_PLATFORM_PLUGIN;

typedef struct _APEX_QT_FONT_METRICS {
    uint32_t GlyphWidth;
    uint32_t GlyphHeight;
    uint32_t LineCount;
    uint32_t MaxLineWidthPx;
    uint32_t TotalHeightPx;
} APEX_QT_FONT_METRICS;

typedef struct _APEX_QT_MENU_ITEM {
    uint32_t    CommandId;
    const char *Label;
    BOOLEAN     Enabled;
} APEX_QT_MENU_ITEM;

typedef struct _APEX_QT_MENU {
    const char        *Title;
    uint32_t           ItemCount;
    APEX_QT_MENU_ITEM  Items[APEX_QT_MAX_MENU_ITEMS];
} APEX_QT_MENU;

typedef struct _APEX_QT_TIMER {
    BOOLEAN  Active;
    uint32_t TimerId;
    uint32_t IntervalMs;
    uint32_t FireCount;
} APEX_QT_TIMER;

typedef struct _APEX_QT_APP {
    BOOLEAN                 Initialized;
    char                    PluginName[64];
    ULONG                   MainHwnd;
    ULONG                   DialogHwnd;
    LONG                    Width;
    LONG                    Height;
    APEX_SURFACE           *BackingStore;
    uint32_t                LastPaintCrc;
    uint32_t                PaintCount;
    uint32_t                ResizeCount;

    /* Menus, dialogs, editor text, scrolling, timers, focus */
    APEX_QT_MENU            Menus[APEX_QT_MAX_MENUS];
    uint32_t                MenuCount;
    BOOLEAN                 MenuOpen;
    uint32_t                ActiveMenuIdx;
    uint32_t                LastMenuCommand;
    BOOLEAN                 DialogOpen;
    char                    DialogTitle[48];
    APEX_QT_FOCUS_WIDGET    FocusWidget;

    char                    DocText[APEX_QT_DOC_MAX_BYTES];
    uint32_t                DocLen;
    uint32_t                CursorPos;
    int32_t                 ScrollY;
    int32_t                 MaxScrollY;

    APEX_QT_TIMER           Timers[APEX_QT_MAX_TIMERS];
    uint32_t                ActiveTimerCount;
    uint32_t                TotalTimerTicks;
} APEX_QT_APP;

typedef struct _APEX_QT_RESOURCE_STATS {
    uint32_t SurfacesCreated;
    uint32_t SurfacesReleased;
    uint32_t WindowsCreated;
    uint32_t WindowsDestroyed;
    uint32_t TimersCreated;
    uint32_t TimersDestroyed;
    uint32_t LeakedBytes;
} APEX_QT_RESOURCE_STATS;

/* --- M39 Platform Plugin & Application Lifecycle --- */
void          ApexQtGetDefaultPlugin(APEX_QT_PLATFORM_PLUGIN *out_plugin);
APEX_QT_ERROR ApexQtInitApp(APEX_QT_APP *app, const APEX_QT_PLATFORM_PLUGIN *plugin,
                            const char *title, LONG x, LONG y, LONG w, LONG h,
                            char *diag_buf, uint32_t diag_cap);
void          ApexQtShutdownApp(APEX_QT_APP *app);

/* --- M39-T03: Menus, Dialogs, Input, Scrolling, Timers, Keyboard Nav --- */
BOOLEAN       ApexQtOpenMenu(APEX_QT_APP *app, uint32_t menu_idx);
BOOLEAN       ApexQtTriggerMenuItem(APEX_QT_APP *app, uint32_t menu_idx, uint32_t item_idx);
BOOLEAN       ApexQtOpenDialog(APEX_QT_APP *app, const char *title);
BOOLEAN       ApexQtCloseDialog(APEX_QT_APP *app, BOOLEAN accept);
BOOLEAN       ApexQtSendKeyChar(APEX_QT_APP *app, char ch);
BOOLEAN       ApexQtSendKeyNav(APEX_QT_APP *app, uint32_t vk_code);
BOOLEAN       ApexQtScrollBy(APEX_QT_APP *app, int32_t delta_lines);
BOOLEAN       ApexQtStartTimer(APEX_QT_APP *app, uint32_t timer_id, uint32_t interval_ms);
BOOLEAN       ApexQtStopTimer(APEX_QT_APP *app, uint32_t timer_id);
BOOLEAN       ApexQtDispatchTimerTick(APEX_QT_APP *app, uint32_t timer_id);

/* --- M39-T04: Font Measurement, Painting, Resize & Expose --- */
void          ApexQtMeasureText(const char *text, uint32_t text_len, uint32_t wrap_width_px,
                                APEX_QT_FONT_METRICS *out_metrics);
BOOLEAN       ApexQtResize(APEX_QT_APP *app, LONG new_w, LONG new_h);
BOOLEAN       ApexQtPaint(APEX_QT_APP *app, uint32_t *out_crc);

/* --- M39-T05: Open/Save on Existing Writable ext2 Filesystem --- */
APEX_QT_ERROR ApexQtSaveToExt2(APEX_QT_APP *app, EXT2_VOLUME *vol, const char *path);
APEX_QT_ERROR ApexQtOpenFromExt2(APEX_QT_APP *app, EXT2_VOLUME *vol, const char *path);

/* --- M39-T07: Resource Tracking --- */
void          ApexQtResetResourceStats(void);
void          ApexQtGetResourceStats(APEX_QT_RESOURCE_STATS *out_stats);

#ifndef APEX_HOST_BUILD
BOOLEAN       M39RunKernelSelfTest(void);
#endif

#endif /* APEX_QT_M39_H */
