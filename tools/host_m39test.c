#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define APEX_HOST_BUILD 1
#include "apex_qt_m39.h"
#include "apex_wine_m38.h"

/* Host pool allocator with byte-exact leak tracking for M33 GDI + M34 ext2 */
typedef struct _M39_ALLOC_HDR {
    size_t   Size;
    uint32_t Tag;
    uint32_t Pad;
} M39_ALLOC_HDR;

static size_t g_PoolLiveBytes = 0;

void *ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    M39_ALLOC_HDR *h = (M39_ALLOC_HDR *)calloc(1, sizeof(M39_ALLOC_HDR) + (size_t)size);
    if (!h) return NULL;
    h->Size = (size_t)size;
    h->Tag  = (uint32_t)tag;
    g_PoolLiveBytes += (size_t)size;
    return (void *)(h + 1);
}

void ExFreePoolWithTag(void *ptr, ULONG tag) {
    (void)tag;
    if (!ptr) return;
    M39_ALLOC_HDR *h = ((M39_ALLOC_HDR *)ptr) - 1;
    g_PoolLiveBytes -= h->Size;
    free(h);
}

static uint32_t g_Checks = 0U;
static uint32_t g_Fails  = 0U;

static void check(int cond, const char *id, const char *desc) {
    g_Checks++;
    if (!cond) {
        g_Fails++;
        fprintf(stderr, "[HOST_M39TEST] FAIL %s: %s\n", id, desc);
    }
}

/* 512 KiB file-backed/RAM ext2 block device for M39-T05 */
static uint8_t g_Ext2Disk[512U * 1024U];

static NTSTATUS host_ram_read(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || !buf || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    memcpy(buf, base + (size_t)(lba * dev->SectorSize), (size_t)(count * dev->SectorSize));
    return STATUS_SUCCESS;
}

static NTSTATUS host_ram_write(APEX_BLOCK_DEV *dev, uint64_t lba, uint32_t count, const void *buf) {
    uint8_t *base = (uint8_t *)dev->Context;
    if (!base || !buf || lba + count > dev->SectorCount) return STATUS_INVALID_PARAMETER;
    memcpy(base + (size_t)(lba * dev->SectorSize), buf, (size_t)(count * dev->SectorSize));
    return STATUS_SUCCESS;
}

static NTSTATUS host_ram_flush(APEX_BLOCK_DEV *dev) {
    (void)dev;
    return STATUS_SUCCESS;
}

static void verify_pe_file(const char *path, const char *const *exports, uint32_t nexp, const char *id) {
    FILE *f = fopen(path, "rb");
    check(f != NULL, id, "open built PE32+ file");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    check(sz > 256 && sz < 16 * 1024 * 1024, id, "PE32+ size valid");
    if (sz <= 256 || sz >= 16 * 1024 * 1024) {
        fclose(f);
        return;
    }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    check(buf != NULL, id, "alloc PE32+ buffer");
    if (!buf) {
        fclose(f);
        return;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    check(rd == (size_t)sz, id, "read PE32+ buffer");
    APEX_M38_PE_AUDIT audit;
    BOOLEAN ok = ApexWineVerifyPeImage(buf, (uint32_t)sz, exports, nexp, &audit);
    check(ok && audit.ValidPe32Plus && !audit.HasForbiddenLinuxImport &&
          audit.MatchedExports == nexp, id, "PE32+ valid exports and zero Linux imports");
    free(buf);
}

int main(int argc, char **argv) {
    APEX_QT_APP app;
    APEX_QT_PLATFORM_PLUGIN plug;
    char diag[128];

    ApexQtResetResourceStats();
    UserWmInit(800U, 600U);

    /* M39-T01: Reproducible PE32+ build verification (optional live DLL/EXE check in CI) */
    ApexQtGetDefaultPlugin(&plug);
    check(strcmp(plug.PluginName, "qwindows.dll") == 0 &&
          strcmp(plug.PlatformKey, "windows") == 0 &&
          plug.AbiVersion == APEX_QT_PLUGIN_ABI_V1,
          "M39-T01", "recorded qwindows.dll plugin descriptor");
    if (argc >= 4 && strcmp(argv[1], "--check-pe") == 0) {
        static const char *const kQWinExp[] = {
            "QtPluginQueryMetadata", "QWindowsGetAbiVersion",
            "QWindowsCreateIntegration", "QWindowsDestroyIntegration"
        };
        verify_pe_file(argv[2], kQWinExp, 4U, "M39-T01-QWINDOWS");
        verify_pe_file(argv[3], NULL, 0U, "M39-T01-APEXQT");
    }

    /* M39-T02: Platform plugin initialization */
    check(ApexQtInitApp(&app, &plug, "Apex Qt Notes", 24, 24, 360, 240, diag, sizeof(diag)) == APEX_QT_OK,
          "M39-T02", "initialize through qwindows.dll platform plugin");
    check(strcmp(app.PluginName, "qwindows.dll") == 0 && app.MainHwnd != 0U && app.BackingStore != NULL,
          "M39-T02", "plugin name, window handle, and backing store active");

    /* M39-T03: Menus, dialogs, text input, scrolling, timers, keyboard navigation */
    check(ApexQtOpenMenu(&app, 0U) && app.MenuOpen && app.FocusWidget == APEX_QT_WIDGET_MENUBAR,
          "M39-T03", "open File menu");
    check(ApexQtTriggerMenuItem(&app, 0U, 0U) && !app.MenuOpen && app.LastMenuCommand == 101U,
          "M39-T03", "trigger File -> New");
    check(ApexQtOpenDialog(&app, "Open Document") && app.DialogOpen &&
          app.FocusWidget == APEX_QT_WIDGET_DIALOG_OK,
          "M39-T03", "open modal dialog and transfer focus");
    check(ApexQtSendKeyNav(&app, 0x09U) && app.FocusWidget == APEX_QT_WIDGET_DIALOG_CANCEL,
          "M39-T03", "Tab keyboard navigation inside dialog");
    check(ApexQtSendKeyNav(&app, 0x1BU) && !app.DialogOpen &&
          app.FocusWidget == APEX_QT_WIDGET_EDITOR,
          "M39-T03", "Escape closes dialog and restores editor focus");

    const char *doc = "Apex OS M39 Qt Widgets\nLine 02\nLine 03\nLine 04\nLine 05\n"
                      "Line 06\nLine 07\nLine 08\nLine 09\nLine 10\nLine 11\nLine 12\n"
                      "Line 13\nLine 14\nLine 15\nLine 16";
    for (size_t i = 0; doc[i] != '\0'; ++i) {
        check(ApexQtSendKeyChar(&app, doc[i]) == TRUE, "M39-T03", "text input char");
    }
    check(ApexQtSendKeyChar(&app, 'X') && ApexQtSendKeyChar(&app, '\b') &&
          strcmp(app.DocText, doc) == 0,
          "M39-T03", "backspace editing preserves document");
    check(ApexQtScrollBy(&app, 3) && app.ScrollY > 0, "M39-T03", "scroll down clamped");
    check(ApexQtSendKeyNav(&app, 0x26U), "M39-T03", "Up arrow scroll");
    check(ApexQtStartTimer(&app, 1U, 100U) && ApexQtDispatchTimerTick(&app, 1U) &&
          ApexQtDispatchTimerTick(&app, 1U) && app.TotalTimerTicks == 2U,
          "M39-T03", "timer start and periodic ticks");
    check(ApexQtSendKeyNav(&app, 0x09U) && app.FocusWidget == APEX_QT_WIDGET_SCROLLBAR,
          "M39-T03", "Tab keyboard navigation across widgets");

    /* M39-T04: Font measurement and painting coherent through resize and expose */
    APEX_QT_FONT_METRICS fm;
    ApexQtMeasureText(app.DocText, app.DocLen, 320U, &fm);
    check(fm.GlyphWidth == 8U && fm.GlyphHeight == 16U && fm.LineCount == 16U &&
          fm.TotalHeightPx == 256U,
          "M39-T04", "font measurement metrics accurate");
    uint32_t crc1 = 0U, crc2 = 0U, crc3 = 0U;
    check(ApexQtPaint(&app, &crc1) && crc1 != 0U, "M39-T04", "initial expose paint non-zero CRC");
    check(ApexQtPaint(&app, &crc2) && crc2 == crc1, "M39-T04", "repeated expose paint deterministic");
    check(ApexQtResize(&app, 480, 320) && app.Width == 480 && app.Height == 320,
          "M39-T04", "resize reallocates backing store");
    check(ApexQtPaint(&app, &crc3) && crc3 != 0U && crc3 != crc1,
          "M39-T04", "post-resize paint coherent with new geometry");

    /* M39-T05: Open/save on existing writable ext2 filesystem */
    APEX_BLOCK_DEV bdev = {0};
    bdev.SectorSize   = 512U;
    bdev.SectorCount = (uint64_t)(sizeof(g_Ext2Disk) / 512U);
    bdev.ReadSectors  = host_ram_read;
    bdev.WriteSectors = host_ram_write;
    bdev.Flush        = host_ram_flush;
    bdev.Context      = g_Ext2Disk;

    EXT2_VOLUME vol;
    uint32_t dir_ino = 0U;
    check(NT_SUCCESS(Ext2Format(&bdev, 1024U, "APEXM39")), "M39-T05", "format ext2 volume");
    check(NT_SUCCESS(Ext2Mount(&vol, &bdev, FALSE)), "M39-T05", "mount ext2 read/write");
    check(NT_SUCCESS(Ext2Mkdir(&vol, "/notes", 0755U, &dir_ino)), "M39-T05", "mkdir /notes on ext2");
    check(ApexQtSaveToExt2(&app, &vol, "/notes/m39_qt_doc.txt") == APEX_QT_OK,
          "M39-T05", "save Qt Widgets document to ext2");
    check(NT_SUCCESS(Ext2Unmount(&vol)), "M39-T05", "clean ext2 unmount");

    /* Remount and reopen to verify persistence */
    check(NT_SUCCESS(Ext2Mount(&vol, &bdev, FALSE)), "M39-T05", "remount ext2 volume");
    check(ApexQtTriggerMenuItem(&app, 1U, 0U) && app.DocLen == 0U, "M39-T05", "Edit -> Clear buffer");
    check(ApexQtOpenFromExt2(&app, &vol, "/notes/m39_qt_doc.txt") == APEX_QT_OK &&
          strcmp(app.DocText, doc) == 0,
          "M39-T05", "reopened ext2 document matches byte-for-byte");
    Ext2Unmount(&vol);

    /* Independent e2fsck verification when available on host */
    if (system("command -v e2fsck >/dev/null 2>&1") == 0) {
        const char *img_path = "build/host/m39_ext2_verify.img";
        FILE *f = fopen(img_path, "wb");
        if (f) {
            fwrite(g_Ext2Disk, 1, sizeof(g_Ext2Disk), f);
            fclose(f);
            int rc = system("e2fsck -fn build/host/m39_ext2_verify.img >/dev/null 2>&1");
            check(rc == 0, "M39-T05", "independent e2fsck -fn passes on Qt-written ext2 image");
            remove(img_path);
        }
    }

    /* M39-T06: Concurrent native GUI app stays interactive */
    ULONG native_hwnd = UserWmCreateWindow(
        0U, "Native Apex Explorer", APEX_WS_VISIBLE | APEX_WS_CLIPSIBLINGS,
        400, 180, 260, 200, 0xFF203040U
    );
    check(native_hwnd != 0U && UserWmGetWindowCount() >= 2U,
          "M39-T06", "concurrent native GUI window created alongside Qt app");
    { APEX_USER_MSG _m; while (UserWmGetQueueCount() > 0U && UserWmPeekMessage(&_m, TRUE)) {} }
    UserWmSetFocus(native_hwnd);
    check(UserWmHitTest(450, 220) == native_hwnd &&
          UserWmGetFocus() == native_hwnd,
          "M39-T06", "native GUI window responds to hit-test and focus");
    check(UserWmPostMessage(native_hwnd, APEX_WM_KEYDOWN, 'A', 0),
          "M39-T06", "native GUI window receives input events");
    UserWmDestroyWindow(native_hwnd);

    ApexQtShutdownApp(&app);

    /* M39-T07: Repeated launch/exit does not accumulate tracked resources */
    for (uint32_t iter = 0U; iter < 32U; ++iter) {
        APEX_QT_ERROR e = ApexQtInitApp(&app, &plug, "StressQt", 10, 10, 200, 160, diag, sizeof(diag));
        if (e != APEX_QT_OK) {
            check(0, "M39-T07", "stress init failed");
            break;
        }
        ApexQtStartTimer(&app, 7U, 50U);
        ApexQtSendKeyChar(&app, 'Q');
        ApexQtPaint(&app, &crc1);
        ApexQtShutdownApp(&app);
    }
    APEX_QT_RESOURCE_STATS st;
    ApexQtGetResourceStats(&st);
    check(st.SurfacesCreated == st.SurfacesReleased &&
          st.WindowsCreated == st.WindowsDestroyed &&
          st.TimersCreated == st.TimersDestroyed &&
          st.LeakedBytes == 0U && g_PoolLiveBytes == 0U,
          "M39-T07", "32 launch/exit cycles leave 0 leaked surfaces, windows, timers, or bytes");

    /* M39-T08: Missing dependencies or plugins produce controlled diagnostic failure */
    check(ApexQtInitApp(&app, NULL, "NoPlug", 0, 0, 200, 160, diag, sizeof(diag)) ==
          APEX_QT_ERR_MISSING_PLUGIN && strstr(diag, "qwindows.dll") != NULL,
          "M39-T08", "missing platform plugin yields controlled diagnostic");
    APEX_QT_PLATFORM_PLUGIN bad_abi = plug;
    bad_abi.AbiVersion = 0xDEADBEEFU;
    check(ApexQtInitApp(&app, &bad_abi, "BadAbi", 0, 0, 200, 160, diag, sizeof(diag)) ==
          APEX_QT_ERR_PLUGIN_ABI_MISMATCH && diag[0] != '\0',
          "M39-T08", "ABI mismatch yields controlled diagnostic");
    APEX_QT_PLATFORM_PLUGIN missing_dep = plug;
    missing_dep.HasWidgetsDep = FALSE;
    check(ApexQtInitApp(&app, &missing_dep, "NoWidgets", 0, 0, 200, 160, diag, sizeof(diag)) ==
          APEX_QT_ERR_MISSING_DEP && diag[0] != '\0',
          "M39-T08", "missing QtWidgets dependency yields controlled diagnostic");

    if (g_Fails != 0U) {
        fprintf(stderr, "[HOST_M39TEST] FAILED (%u/%u checks failed)\n", g_Fails, g_Checks);
        return 1;
    }
    printf("[HOST_M39TEST] PASS (%u/%u M39-T01..T08 checks passed, 0 leaked resources)\n",
           g_Checks, g_Checks);
    return 0;
}
