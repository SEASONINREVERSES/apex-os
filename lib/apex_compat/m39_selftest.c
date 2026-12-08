#include "apex_qt_m39.h"
#include "apex_hal.h"
#include "apex_mm.h"

/* Keep large M39 test structures static so kernel stack frame stays < 4 KiB */
static APEX_QT_APP g_M39App;
static EXT2_VOLUME g_M39Vol;
static uint8_t     g_M39RamDisk[256U * 1024U]; /* 256 KiB ext2 volume */

static NTSTATUS m39_ram_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || !buf || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    uint32_t bytes = count * dev->SectorSize;
    const uint8_t *src = base + (size_t)(lba * dev->SectorSize);
    uint8_t *dst = (uint8_t *)buf;
    for (uint32_t i = 0U; i < bytes; ++i) dst[i] = src[i];
    return STATUS_SUCCESS;
}

static NTSTATUS m39_ram_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || !buf || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    uint32_t bytes = count * dev->SectorSize;
    uint8_t *dst = base + (size_t)(lba * dev->SectorSize);
    const uint8_t *src = (const uint8_t *)buf;
    for (uint32_t i = 0U; i < bytes; ++i) dst[i] = src[i];
    return STATUS_SUCCESS;
}

static NTSTATUS m39_ram_flush(APEX_BLOCK_DEV *dev) {
    (void)dev;
    return STATUS_SUCCESS;
}

static BOOLEAN m39_eq(const char *a, const char *b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        if (*a != *b) return FALSE;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

BOOLEAN M39RunKernelSelfTest(void) {
    BOOLEAN plugin_ok  = TRUE;
    BOOLEAN widgets_ok = TRUE;
    BOOLEAN paint_ok   = TRUE;
    BOOLEAN ext2_ok    = TRUE;
    BOOLEAN concur_ok  = TRUE;
    BOOLEAN diag_ok    = TRUE;
    char diag[96];
    APEX_QT_PLATFORM_PLUGIN plug;
    uint32_t crc1 = 0U, crc2 = 0U;

    HalDisplayString("[M39] Running Qt Widgets & qwindows platform plugin self-test...\n");
    ApexQtResetResourceStats();
    UserWmInit(640U, 480U);

    /* 1. Missing plugin diagnostic check (M39-T08) */
    if (ApexQtInitApp(&g_M39App, NULL, "Bad", 0, 0, 320, 240, diag, (uint32_t)sizeof(diag)) !=
        APEX_QT_ERR_MISSING_PLUGIN || diag[0] == '\0') {
        diag_ok = FALSE;
    }

    /* 2. Platform plugin init (M39-T02) */
    ApexQtGetDefaultPlugin(&plug);
    if (ApexQtInitApp(&g_M39App, &plug, "Apex Qt Notes", 20, 20, 320, 220, diag, (uint32_t)sizeof(diag)) !=
        APEX_QT_OK) {
        plugin_ok = FALSE;
    }

    /* 3. Menus, dialogs, text input, scrolling, timers, keyboard nav (M39-T03) */
    if (plugin_ok) {
        const char *sample = "Apex OS M39\nQt Widgets\nLine3\nLine4";
        if (!ApexQtOpenMenu(&g_M39App, 0U) || !ApexQtTriggerMenuItem(&g_M39App, 0U, 0U)) {
            widgets_ok = FALSE;
        }
        if (!ApexQtOpenDialog(&g_M39App, "Save As") ||
            !ApexQtSendKeyNav(&g_M39App, 0x09U) ||
            !ApexQtCloseDialog(&g_M39App, TRUE)) {
            widgets_ok = FALSE;
        }
        for (uint32_t i = 0U; sample[i] != '\0'; ++i) {
            if (!ApexQtSendKeyChar(&g_M39App, sample[i])) widgets_ok = FALSE;
        }
        if (!ApexQtStartTimer(&g_M39App, 1U, 250U) ||
            !ApexQtDispatchTimerTick(&g_M39App, 1U) ||
            g_M39App.TotalTimerTicks != 1U) {
            widgets_ok = FALSE;
        }
        ApexQtScrollBy(&g_M39App, 1);
    }

    /* 4. Font measurement, paint, resize & expose coherence (M39-T04) */
    if (plugin_ok) {
        APEX_QT_FONT_METRICS fm;
        ApexQtMeasureText(g_M39App.DocText, g_M39App.DocLen, 280U, &fm);
        if (fm.LineCount != 4U || fm.TotalHeightPx != 64U) paint_ok = FALSE;
        if (!ApexQtPaint(&g_M39App, &crc1) || crc1 == 0U) paint_ok = FALSE;
        if (!ApexQtResize(&g_M39App, 400, 280) || !ApexQtPaint(&g_M39App, &crc2) ||
            crc2 == 0U || crc2 == crc1) {
            paint_ok = FALSE;
        }
    }

    /* 5. Open/save on writable ext2 (M39-T05) */
    if (plugin_ok) {
        APEX_BLOCK_DEV bdev = {0};
        bdev.SectorSize   = 512U;
        bdev.SectorCount = (uint64_t)(sizeof(g_M39RamDisk) / 512U);
        bdev.ReadSectors  = m39_ram_read;
        bdev.WriteSectors = m39_ram_write;
        bdev.Flush        = m39_ram_flush;
        bdev.Context      = g_M39RamDisk;

        if (!NT_SUCCESS(Ext2Format(&bdev, 1024U, "APEXM39")) ||
            !NT_SUCCESS(Ext2Mount(&g_M39Vol, &bdev, FALSE))) {
            ext2_ok = FALSE;
        } else {
            uint32_t dir_ino = 0U;
            if (!NT_SUCCESS(Ext2Mkdir(&g_M39Vol, "/notes", 0755U, &dir_ino)) ||
                ApexQtSaveToExt2(&g_M39App, &g_M39Vol, "/notes/m39_qt.txt") != APEX_QT_OK) {
                ext2_ok = FALSE;
            }
            Ext2Unmount(&g_M39Vol);
            if (ext2_ok && NT_SUCCESS(Ext2Mount(&g_M39Vol, &bdev, FALSE))) {
                ApexQtTriggerMenuItem(&g_M39App, 1U, 0U); /* Edit -> Clear */
                if (ApexQtOpenFromExt2(&g_M39App, &g_M39Vol, "/notes/m39_qt.txt") != APEX_QT_OK ||
                    !m39_eq(g_M39App.DocText, "Apex OS M39\nQt Widgets\nLine3\nLine4")) {
                    ext2_ok = FALSE;
                }
                Ext2Unmount(&g_M39Vol);
            } else {
                ext2_ok = FALSE;
            }
        }
    }

    /* 6. Concurrent native GUI window stays interactive (M39-T06) */
    if (plugin_ok) {
        ULONG native_hwnd = UserWmCreateWindow(
            0U, "Native Apex App", APEX_WS_VISIBLE | APEX_WS_CLIPSIBLINGS,
            260, 120, 220, 160, 0xFF334455U
        );
        { APEX_USER_MSG _m; while (UserWmGetQueueCount() > 0U && UserWmPeekMessage(&_m, TRUE)) {} }
        if (native_hwnd != 0U) UserWmSetFocus(native_hwnd);
        if (native_hwnd == 0U ||
            UserWmHitTest(300, 160) != native_hwnd ||
            UserWmGetFocus() != native_hwnd) {
            concur_ok = FALSE;
        }
        if (native_hwnd != 0U) UserWmDestroyWindow(native_hwnd);
    }

    ApexQtShutdownApp(&g_M39App);

    APEX_QT_RESOURCE_STATS st;
    ApexQtGetResourceStats(&st);
    BOOLEAN leaks_ok = (st.SurfacesCreated == st.SurfacesReleased &&
                        st.WindowsCreated == st.WindowsDestroyed &&
                        st.TimersCreated == st.TimersDestroyed &&
                        st.LeakedBytes == 0U);

    BOOLEAN all_ok = (plugin_ok && widgets_ok && paint_ok && ext2_ok &&
                      concur_ok && diag_ok && leaks_ok);
    if (all_ok) {
        HalDisplayString("[M39_QT_PASS] plugin=OK widgets=OK paint=OK ext2=OK concur=OK diag=OK leaks=0\n");
    } else {
        HalDisplayString("[M39_QT_FAIL] M39 Qt Widgets qualification self-test failed\n");
    }
    return all_ok;
}
