#include "apex_qt_m39.h"

/* ============================================================================
 * Milestone 39 (0.4.10): Original MIT C11 Qt Widgets Platform & Runtime
 * Qualification Layer wired to M33 GDI/USER and M34 writable ext2.
 * ============================================================================ */

#define APEX_VK_TAB    0x09U
#define APEX_VK_RETURN 0x0DU
#define APEX_VK_ESCAPE 0x1BU
#define APEX_VK_UP     0x26U
#define APEX_VK_DOWN   0x28U

static APEX_QT_RESOURCE_STATS g_QtStats;

static void qt_copy_str(char *dst, uint32_t cap, const char *src) {
    uint32_t i = 0U;
    if (!dst || cap == 0U) return;
    if (src) {
        while (src[i] != '\0' && i + 1U < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static void qt_zero(void *dst, uint32_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0U; i < n; ++i) p[i] = 0U;
}

static int qt_streq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

void ApexQtResetResourceStats(void) {
    qt_zero(&g_QtStats, (uint32_t)sizeof(g_QtStats));
}

void ApexQtGetResourceStats(APEX_QT_RESOURCE_STATS *out_stats) {
    if (!out_stats) return;
    *out_stats = g_QtStats;
}

void ApexQtGetDefaultPlugin(APEX_QT_PLATFORM_PLUGIN *out_plugin) {
    if (!out_plugin) return;
    out_plugin->PluginName    = "qwindows.dll";
    out_plugin->PlatformKey   = "windows";
    out_plugin->AbiVersion    = APEX_QT_PLUGIN_ABI_V1;
    out_plugin->HasGdiBacking = TRUE;
    out_plugin->HasCoreDep    = TRUE;
    out_plugin->HasGuiDep     = TRUE;
    out_plugin->HasWidgetsDep = TRUE;
}

static void qt_update_scroll_bounds(APEX_QT_APP *app) {
    APEX_QT_FONT_METRICS fm;
    uint32_t content_w = (app->Width > 24) ? (uint32_t)(app->Width - 24) : 64U;
    uint32_t visible_h = (app->Height > 48) ? (uint32_t)(app->Height - 48) : 16U;
    ApexQtMeasureText(app->DocText, app->DocLen, content_w, &fm);
    int32_t vis_lines = (int32_t)(visible_h / APEX_QT_FONT_GLYPH_H);
    if (vis_lines < 1) vis_lines = 1;
    int32_t max_s = (int32_t)fm.LineCount - vis_lines;
    if (max_s < 0) max_s = 0;
    app->MaxScrollY = max_s;
    if (app->ScrollY > app->MaxScrollY) app->ScrollY = app->MaxScrollY;
    if (app->ScrollY < 0) app->ScrollY = 0;
}

APEX_QT_ERROR ApexQtInitApp(APEX_QT_APP *app, const APEX_QT_PLATFORM_PLUGIN *plugin,
                            const char *title, LONG x, LONG y, LONG w, LONG h,
                            char *diag_buf, uint32_t diag_cap) {
    if (diag_buf && diag_cap > 0U) diag_buf[0] = '\0';
    if (!app || w < 64 || h < 64 || w > 1024 || h > 768) {
        qt_copy_str(diag_buf, diag_cap, "qt.qpa.plugin: invalid application geometry");
        return APEX_QT_ERR_INVALID_ARG;
    }
    qt_zero(app, (uint32_t)sizeof(*app));

    if (!plugin || !plugin->PluginName || plugin->PluginName[0] == '\0' ||
        !plugin->PlatformKey || !qt_streq(plugin->PlatformKey, "windows")) {
        qt_copy_str(diag_buf, diag_cap,
                    "qt.qpa.plugin: Could not find the Qt platform plugin 'windows' (qwindows.dll)");
        return APEX_QT_ERR_MISSING_PLUGIN;
    }
    if (plugin->AbiVersion != APEX_QT_PLUGIN_ABI_V1) {
        qt_copy_str(diag_buf, diag_cap,
                    "qt.qpa.plugin: Platform plugin ABI version mismatch");
        return APEX_QT_ERR_PLUGIN_ABI_MISMATCH;
    }
    if (!plugin->HasGdiBacking || !plugin->HasCoreDep ||
        !plugin->HasGuiDep || !plugin->HasWidgetsDep) {
        qt_copy_str(diag_buf, diag_cap,
                    "qt.qpa.plugin: Missing required Qt/GDI runtime dependency");
        return APEX_QT_ERR_MISSING_DEP;
    }

    APEX_SURFACE *surf = GdiSurfCreate((ULONG)w, (ULONG)h);
    if (!surf) {
        qt_copy_str(diag_buf, diag_cap, "qt.qpa.backingstore: GdiSurfCreate failed");
        return APEX_QT_ERR_SURFACE_ALLOC_FAILED;
    }
    g_QtStats.SurfacesCreated++;

    ULONG hwnd = UserWmCreateWindow(
        0U, title ? title : "Apex Qt Notes",
        APEX_WS_VISIBLE | APEX_WS_CLIPSIBLINGS,
        x, y, w, h, 0xFFF4F6F8U
    );
    if (hwnd == 0U) {
        GdiSurfRelease(surf);
        g_QtStats.SurfacesReleased++;
        qt_copy_str(diag_buf, diag_cap, "qt.qpa.window: UserWmCreateWindow failed");
        return APEX_QT_ERR_WINDOW_CREATE_FAILED;
    }
    g_QtStats.WindowsCreated++;
    UserWmSetFocus(hwnd);

    app->Initialized  = TRUE;
    qt_copy_str(app->PluginName, (uint32_t)sizeof(app->PluginName), plugin->PluginName);
    app->MainHwnd     = hwnd;
    app->Width        = w;
    app->Height       = h;
    app->BackingStore = surf;
    app->FocusWidget  = APEX_QT_WIDGET_EDITOR;

    /* Populate File and Edit menus */
    app->MenuCount = 2U;
    app->Menus[0].Title     = "File";
    app->Menus[0].ItemCount = 4U;
    app->Menus[0].Items[0]  = (APEX_QT_MENU_ITEM){ 101U, "New",  TRUE };
    app->Menus[0].Items[1]  = (APEX_QT_MENU_ITEM){ 102U, "Open", TRUE };
    app->Menus[0].Items[2]  = (APEX_QT_MENU_ITEM){ 103U, "Save", TRUE };
    app->Menus[0].Items[3]  = (APEX_QT_MENU_ITEM){ 104U, "Exit", TRUE };

    app->Menus[1].Title     = "Edit";
    app->Menus[1].ItemCount = 2U;
    app->Menus[1].Items[0]  = (APEX_QT_MENU_ITEM){ 201U, "Clear",      TRUE };
    app->Menus[1].Items[1]  = (APEX_QT_MENU_ITEM){ 202U, "Select All", TRUE };

    qt_copy_str(diag_buf, diag_cap, "qt.qpa.plugin: initialized qwindows.dll");
    return APEX_QT_OK;
}

void ApexQtShutdownApp(APEX_QT_APP *app) {
    if (!app || !app->Initialized) return;
    for (uint32_t i = 0U; i < APEX_QT_MAX_TIMERS; ++i) {
        if (app->Timers[i].Active) {
            app->Timers[i].Active = FALSE;
            g_QtStats.TimersDestroyed++;
        }
    }
    app->ActiveTimerCount = 0U;
    if (app->DialogHwnd != 0U) {
        UserWmDestroyWindow(app->DialogHwnd);
        g_QtStats.WindowsDestroyed++;
        app->DialogHwnd = 0U;
        app->DialogOpen = FALSE;
    }
    if (app->MainHwnd != 0U) {
        UserWmDestroyWindow(app->MainHwnd);
        g_QtStats.WindowsDestroyed++;
        app->MainHwnd = 0U;
    }
    if (app->BackingStore) {
        GdiSurfRelease(app->BackingStore);
        g_QtStats.SurfacesReleased++;
        app->BackingStore = NULL;
    }
    app->Initialized = FALSE;
}

BOOLEAN ApexQtOpenMenu(APEX_QT_APP *app, uint32_t menu_idx) {
    if (!app || !app->Initialized || menu_idx >= app->MenuCount) return FALSE;
    app->MenuOpen      = TRUE;
    app->ActiveMenuIdx = menu_idx;
    app->FocusWidget   = APEX_QT_WIDGET_MENUBAR;
    UserWmInvalidateRect(app->MainHwnd, NULL);
    return TRUE;
}

BOOLEAN ApexQtTriggerMenuItem(APEX_QT_APP *app, uint32_t menu_idx, uint32_t item_idx) {
    if (!app || !app->Initialized || menu_idx >= app->MenuCount) return FALSE;
    if (item_idx >= app->Menus[menu_idx].ItemCount) return FALSE;
    if (!app->Menus[menu_idx].Items[item_idx].Enabled) return FALSE;

    uint32_t cmd = app->Menus[menu_idx].Items[item_idx].CommandId;
    app->LastMenuCommand = cmd;
    app->MenuOpen        = FALSE;
    app->FocusWidget     = APEX_QT_WIDGET_EDITOR;

    if (cmd == 101U || cmd == 201U) {
        app->DocLen    = 0U;
        app->CursorPos = 0U;
        app->DocText[0] = '\0';
        qt_update_scroll_bounds(app);
    } else if (cmd == 104U) {
        UserWmPostMessage(app->MainHwnd, APEX_WM_QUIT, 0U, 0);
    }
    UserWmInvalidateRect(app->MainHwnd, NULL);
    return TRUE;
}

BOOLEAN ApexQtOpenDialog(APEX_QT_APP *app, const char *title) {
    if (!app || !app->Initialized || app->DialogOpen) return FALSE;
    ULONG dh = UserWmCreateWindow(
        app->MainHwnd, title ? title : "Dialog",
        APEX_WS_VISIBLE | APEX_WS_CLIPSIBLINGS,
        40, 40, 220, 120, 0xFFEAECEEU
    );
    if (dh == 0U) return FALSE;
    g_QtStats.WindowsCreated++;
    app->DialogHwnd  = dh;
    app->DialogOpen  = TRUE;
    app->FocusWidget = APEX_QT_WIDGET_DIALOG_OK;
    qt_copy_str(app->DialogTitle, (uint32_t)sizeof(app->DialogTitle), title ? title : "Dialog");
    UserWmSetFocus(dh);
    return TRUE;
}

BOOLEAN ApexQtCloseDialog(APEX_QT_APP *app, BOOLEAN accept) {
    (void)accept;
    if (!app || !app->Initialized || !app->DialogOpen) return FALSE;
    if (app->DialogHwnd != 0U) {
        UserWmDestroyWindow(app->DialogHwnd);
        g_QtStats.WindowsDestroyed++;
        app->DialogHwnd = 0U;
    }
    app->DialogOpen  = FALSE;
    app->FocusWidget = APEX_QT_WIDGET_EDITOR;
    UserWmSetFocus(app->MainHwnd);
    UserWmInvalidateRect(app->MainHwnd, NULL);
    return TRUE;
}

BOOLEAN ApexQtSendKeyChar(APEX_QT_APP *app, char ch) {
    if (!app || !app->Initialized) return FALSE;
    if (app->DialogOpen) return FALSE;
    if (ch == '\b') {
        if (app->DocLen > 0U) {
            app->DocLen--;
            app->DocText[app->DocLen] = '\0';
            if (app->CursorPos > app->DocLen) app->CursorPos = app->DocLen;
        }
    } else if (ch == '\n' || (ch >= 0x20 && ch <= 0x7E)) {
        if (app->DocLen + 1U >= APEX_QT_DOC_MAX_BYTES) return FALSE;
        app->DocText[app->DocLen++] = ch;
        app->DocText[app->DocLen]   = '\0';
        app->CursorPos              = app->DocLen;
    } else {
        return FALSE;
    }
    qt_update_scroll_bounds(app);
    UserWmPostMessage(app->MainHwnd, APEX_WM_KEYDOWN, (uint64_t)(unsigned char)ch, 0);
    UserWmInvalidateRect(app->MainHwnd, NULL);
    return TRUE;
}

BOOLEAN ApexQtSendKeyNav(APEX_QT_APP *app, uint32_t vk_code) {
    if (!app || !app->Initialized) return FALSE;
    if (vk_code == APEX_VK_TAB) {
        if (app->DialogOpen) {
            app->FocusWidget = (app->FocusWidget == APEX_QT_WIDGET_DIALOG_OK)
                               ? APEX_QT_WIDGET_DIALOG_CANCEL
                               : APEX_QT_WIDGET_DIALOG_OK;
        } else {
            if (app->FocusWidget == APEX_QT_WIDGET_MENUBAR) app->FocusWidget = APEX_QT_WIDGET_EDITOR;
            else if (app->FocusWidget == APEX_QT_WIDGET_EDITOR) app->FocusWidget = APEX_QT_WIDGET_SCROLLBAR;
            else app->FocusWidget = APEX_QT_WIDGET_MENUBAR;
        }
        return TRUE;
    }
    if (vk_code == APEX_VK_ESCAPE) {
        if (app->DialogOpen) return ApexQtCloseDialog(app, FALSE);
        if (app->MenuOpen) {
            app->MenuOpen    = FALSE;
            app->FocusWidget = APEX_QT_WIDGET_EDITOR;
            return TRUE;
        }
        return TRUE;
    }
    if (vk_code == APEX_VK_DOWN) return ApexQtScrollBy(app, 1);
    if (vk_code == APEX_VK_UP)   return ApexQtScrollBy(app, -1);
    if (vk_code == APEX_VK_RETURN && app->DialogOpen) {
        return ApexQtCloseDialog(app, app->FocusWidget == APEX_QT_WIDGET_DIALOG_OK);
    }
    return FALSE;
}

BOOLEAN ApexQtScrollBy(APEX_QT_APP *app, int32_t delta_lines) {
    if (!app || !app->Initialized) return FALSE;
    qt_update_scroll_bounds(app);
    int32_t next = app->ScrollY + delta_lines;
    if (next < 0) next = 0;
    if (next > app->MaxScrollY) next = app->MaxScrollY;
    app->ScrollY = next;
    UserWmInvalidateRect(app->MainHwnd, NULL);
    return TRUE;
}

BOOLEAN ApexQtStartTimer(APEX_QT_APP *app, uint32_t timer_id, uint32_t interval_ms) {
    if (!app || !app->Initialized || timer_id == 0U || interval_ms == 0U) return FALSE;
    for (uint32_t i = 0U; i < APEX_QT_MAX_TIMERS; ++i) {
        if (!app->Timers[i].Active) {
            app->Timers[i].Active     = TRUE;
            app->Timers[i].TimerId    = timer_id;
            app->Timers[i].IntervalMs = interval_ms;
            app->Timers[i].FireCount  = 0U;
            app->ActiveTimerCount++;
            g_QtStats.TimersCreated++;
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN ApexQtStopTimer(APEX_QT_APP *app, uint32_t timer_id) {
    if (!app || !app->Initialized) return FALSE;
    for (uint32_t i = 0U; i < APEX_QT_MAX_TIMERS; ++i) {
        if (app->Timers[i].Active && app->Timers[i].TimerId == timer_id) {
            app->Timers[i].Active = FALSE;
            if (app->ActiveTimerCount > 0U) app->ActiveTimerCount--;
            g_QtStats.TimersDestroyed++;
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN ApexQtDispatchTimerTick(APEX_QT_APP *app, uint32_t timer_id) {
    if (!app || !app->Initialized) return FALSE;
    for (uint32_t i = 0U; i < APEX_QT_MAX_TIMERS; ++i) {
        if (app->Timers[i].Active && app->Timers[i].TimerId == timer_id) {
            app->Timers[i].FireCount++;
            app->TotalTimerTicks++;
            UserWmPostMessage(app->MainHwnd, APEX_WM_TIMER, timer_id, 0);
            return TRUE;
        }
    }
    return FALSE;
}

void ApexQtMeasureText(const char *text, uint32_t text_len, uint32_t wrap_width_px,
                       APEX_QT_FONT_METRICS *out_metrics) {
    if (!out_metrics) return;
    out_metrics->GlyphWidth     = APEX_QT_FONT_GLYPH_W;
    out_metrics->GlyphHeight    = APEX_QT_FONT_GLYPH_H;
    out_metrics->LineCount      = 1U;
    out_metrics->MaxLineWidthPx = 0U;
    out_metrics->TotalHeightPx  = APEX_QT_FONT_GLYPH_H;

    uint32_t max_cols = (wrap_width_px >= APEX_QT_FONT_GLYPH_W)
                        ? (wrap_width_px / APEX_QT_FONT_GLYPH_W) : 1U;
    uint32_t cur_col = 0U;

    for (uint32_t i = 0U; text && i < text_len && text[i] != '\0'; ++i) {
        if (text[i] == '\n') {
            uint32_t wpx = cur_col * APEX_QT_FONT_GLYPH_W;
            if (wpx > out_metrics->MaxLineWidthPx) out_metrics->MaxLineWidthPx = wpx;
            cur_col = 0U;
            out_metrics->LineCount++;
        } else {
            cur_col++;
            if (cur_col > max_cols) {
                uint32_t wpx = max_cols * APEX_QT_FONT_GLYPH_W;
                if (wpx > out_metrics->MaxLineWidthPx) out_metrics->MaxLineWidthPx = wpx;
                cur_col = 1U;
                out_metrics->LineCount++;
            }
        }
    }
    {
        uint32_t wpx = cur_col * APEX_QT_FONT_GLYPH_W;
        if (wpx > out_metrics->MaxLineWidthPx) out_metrics->MaxLineWidthPx = wpx;
    }
    out_metrics->TotalHeightPx = out_metrics->LineCount * APEX_QT_FONT_GLYPH_H;
}

BOOLEAN ApexQtResize(APEX_QT_APP *app, LONG new_w, LONG new_h) {
    if (!app || !app->Initialized || new_w < 64 || new_h < 64 || new_w > 1024 || new_h > 768) {
        return FALSE;
    }
    APEX_SURFACE *new_surf = GdiSurfCreate((ULONG)new_w, (ULONG)new_h);
    if (!new_surf) return FALSE;
    g_QtStats.SurfacesCreated++;

    if (app->BackingStore) {
        GdiSurfRelease(app->BackingStore);
        g_QtStats.SurfacesReleased++;
    }
    app->BackingStore = new_surf;
    app->Width        = new_w;
    app->Height       = new_h;
    app->ResizeCount++;

    const APEX_USER_WND *w = UserWmGetWindow(app->MainHwnd);
    LONG cur_x = w ? w->Rect.Left : 0;
    LONG cur_y = w ? w->Rect.Top  : 0;
    UserWmMoveWindow(app->MainHwnd, cur_x, cur_y, new_w, new_h);
    UserWmPostMessage(app->MainHwnd, APEX_WM_SIZE, (uint64_t)(uint32_t)new_w, (int64_t)new_h);
    UserWmInvalidateRect(app->MainHwnd, NULL);
    qt_update_scroll_bounds(app);
    return TRUE;
}

BOOLEAN ApexQtPaint(APEX_QT_APP *app, uint32_t *out_crc) {
    if (!app || !app->Initialized || !app->BackingStore) return FALSE;
    USER_PAINTSTRUCT ps;
    UserWmInvalidateRect(app->MainHwnd, NULL);
    if (!UserWmBeginPaint(app->MainHwnd, &ps)) return FALSE;

    GDI_RECT full = { 0, 0, app->Width, app->Height };
    GDI_RECT menubar = { 0, 0, app->Width, 22 };
    GDI_RECT editor = { 8, 28, app->Width - 18, app->Height - 8 };
    GDI_RECT scrollbar = { app->Width - 14, 28, app->Width - 4, app->Height - 8 };

    GdiSurfFillRect(app->BackingStore, &full, 0xFFF4F6F8U, NULL);
    GdiSurfFillRect(app->BackingStore, &menubar, 0xFF2B3A4AU, NULL);
    GdiSurfFillRect(app->BackingStore, &editor, 0xFFFFFFFFU, NULL);
    GdiSurfFillRect(app->BackingStore, &scrollbar, 0xFFD8DEE6U, NULL);
    GdiSurfDrawLine(app->BackingStore, 0, 22, app->Width - 1, 22, 0xFF1A2530U, NULL);

    /* Render deterministic text-line bars using measured glyph metrics */
    LONG y = 32 - (LONG)(app->ScrollY * (int32_t)APEX_QT_FONT_GLYPH_H);
    LONG x = 12;
    for (uint32_t i = 0U; i < app->DocLen; ++i) {
        if (app->DocText[i] == '\n') {
            y += (LONG)APEX_QT_FONT_GLYPH_H;
            x = 12;
            continue;
        }
        if (x + (LONG)APEX_QT_FONT_GLYPH_W >= app->Width - 20) {
            y += (LONG)APEX_QT_FONT_GLYPH_H;
            x = 12;
        }
        if (y >= 28 && y + 10 < app->Height - 10) {
            GDI_RECT glyph = { x, y + 2, x + 6, y + 12 };
            uint32_t col = 0xFF1E293BU ^ ((uint32_t)(unsigned char)app->DocText[i] & 0x1FU);
            GdiSurfFillRect(app->BackingStore, &glyph, col, NULL);
        }
        x += (LONG)APEX_QT_FONT_GLYPH_W;
    }

    if (app->MenuOpen) {
        GDI_RECT drop = { 8, 22, 112, 94 };
        GdiSurfFillRect(app->BackingStore, &drop, 0xFFE2E8F0U, NULL);
    }

    UserWmEndPaint(app->MainHwnd);
    app->LastPaintCrc = GdiSurfCrc32(app->BackingStore);
    app->PaintCount++;
    if (out_crc) *out_crc = app->LastPaintCrc;
    return TRUE;
}

APEX_QT_ERROR ApexQtSaveToExt2(APEX_QT_APP *app, EXT2_VOLUME *vol, const char *path) {
    uint32_t ino = 0U;
    uint32_t written = 0U;
    if (!app || !app->Initialized || !vol || !vol->Mounted || !path) {
        return APEX_QT_ERR_INVALID_ARG;
    }
    if (!NT_SUCCESS(Ext2Lookup(vol, path, &ino))) {
        if (!NT_SUCCESS(Ext2CreateFile(vol, path, 0644U, &ino))) {
            return APEX_QT_ERR_EXT2_IO_FAILED;
        }
    } else {
        if (!NT_SUCCESS(Ext2Truncate(vol, ino, 0ULL))) {
            return APEX_QT_ERR_EXT2_IO_FAILED;
        }
    }
    if (app->DocLen > 0U) {
        if (!NT_SUCCESS(Ext2Write(vol, ino, 0ULL, app->DocText, app->DocLen, &written)) ||
            written != app->DocLen) {
            return APEX_QT_ERR_EXT2_IO_FAILED;
        }
    }
    if (!NT_SUCCESS(Ext2Sync(vol))) {
        return APEX_QT_ERR_EXT2_IO_FAILED;
    }
    return APEX_QT_OK;
}

APEX_QT_ERROR ApexQtOpenFromExt2(APEX_QT_APP *app, EXT2_VOLUME *vol, const char *path) {
    uint32_t ino = 0U;
    EXT2_STAT st;
    uint32_t got = 0U;
    if (!app || !app->Initialized || !vol || !vol->Mounted || !path) {
        return APEX_QT_ERR_INVALID_ARG;
    }
    if (!NT_SUCCESS(Ext2Lookup(vol, path, &ino))) return APEX_QT_ERR_EXT2_IO_FAILED;
    if (!NT_SUCCESS(Ext2Stat(vol, ino, &st)))     return APEX_QT_ERR_EXT2_IO_FAILED;
    if (st.Size >= APEX_QT_DOC_MAX_BYTES)         return APEX_QT_ERR_EXT2_IO_FAILED;

    if (st.Size > 0ULL) {
        if (!NT_SUCCESS(Ext2Read(vol, ino, 0ULL, app->DocText, (uint32_t)st.Size, &got)) ||
            got != (uint32_t)st.Size) {
            return APEX_QT_ERR_EXT2_IO_FAILED;
        }
    }
    app->DocLen             = got;
    app->DocText[got]       = '\0';
    app->CursorPos          = got;
    qt_update_scroll_bounds(app);
    UserWmInvalidateRect(app->MainHwnd, NULL);
    return APEX_QT_OK;
}
