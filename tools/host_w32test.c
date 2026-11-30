#include <stdio.h>
#include <stdint.h>
#include "apex_ldr.h"
#include "apex_k32.h"
#include "apex_win32_subsys.h"

static int g_SawCreate  = 0;
static int g_SawKeyDown = 0;
static int g_SawPaint   = 0;
static int g_SawDestroy = 0;

static APEX_LRESULT test_wndproc(APEX_HWND hwnd, ULONG msg, uintptr_t wparam, intptr_t lparam) {
    switch (msg) {
        case APEX_WM_CREATE:
            g_SawCreate++;
            return 0;
        case APEX_WM_KEYDOWN:
            if (wparam == 0x41U) g_SawKeyDown++;
            return 0;
        case APEX_WM_PAINT:
            g_SawPaint++;
            return 0;
        case APEX_WM_DESTROY:
            g_SawDestroy++;
            U32PostQuitMessage(42);
            return 0;
        default:
            return U32DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

int main(void) {
    LdrInitialize();
    K32Initialize();
    Win32SubsysInitialize();

    /* 1. RegisterClassExW + CreateWindowExW + Message Loop */
    static const uint16_t cls_name[] = { 'A','p','e','x','Q','t','5','W','n','d', 0 };
    static const uint16_t title[]    = { 'V','L','C',' ','Q','t','5', 0 };

    APEX_WNDCLASSEXW wc;
    wc.CbSize        = sizeof(wc);
    wc.Style         = 0;
    wc.LpfnWndProc   = test_wndproc;
    wc.HInstance     = 0x00400000U;
    wc.HbrBackground = 0;
    wc.LpszClassName = cls_name;

    APEX_ATOM atom = U32RegisterClassExW(&wc);
    if (atom == 0) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: U32RegisterClassExW returned 0\n");
        return 1;
    }

    APEX_HWND hwnd = U32CreateWindowExW(0, cls_name, title, 0x10CF0000U,
                                        10, 20, 320, 200, 0, 0x00400000U, NULL);
    if (hwnd == 0 || g_SawCreate != 1) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: U32CreateWindowExW / WM_CREATE failed\n");
        return 1;
    }

    APEX_RECT rc;
    if (!U32GetClientRect(hwnd, &rc) || rc.right != 320 || rc.bottom != 200) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: U32GetClientRect mismatch\n");
        return 1;
    }

    U32PostMessageW(hwnd, APEX_WM_KEYDOWN, 0x41U, 0);
    U32PostMessageW(hwnd, APEX_WM_PAINT, 0, 0);

    APEX_MSGW msg;
    while (U32PeekMessageW(&msg, 0, APEX_PM_REMOVE)) {
        U32DispatchMessageW(&msg);
    }
    if (g_SawKeyDown != 1 || g_SawPaint != 1) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: WM_KEYDOWN/WM_PAINT dispatch failed\n");
        return 1;
    }

    /* 2. GDI32 Software Raster Backing Store (Qt 5.15 qwindows.dll path) */
    APEX_HDC src_dc = GdiCreateCompatibleDC(0);
    APEX_HDC dst_dc = GdiCreateCompatibleDC(0);
    APEX_BITMAPINFOHEADER bmi;
    bmi.biSize        = sizeof(bmi);
    bmi.biWidth       = 16;
    bmi.biHeight      = -16; /* Top-down 32-bpp BGRA */
    bmi.biPlanes      = 1;
    bmi.biBitCount    = 32;
    bmi.biCompression = 0;
    bmi.biSizeImage   = 16U * 16U * 4U;

    void *src_bits = NULL;
    void *dst_bits = NULL;
    APEX_HGDIOBJ src_dib = GdiCreateDIBSection(src_dc, &bmi, &src_bits);
    APEX_HGDIOBJ dst_dib = GdiCreateDIBSection(dst_dc, &bmi, &dst_bits);
    if (!src_dib || !dst_dib || !src_bits || !dst_bits) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: GdiCreateDIBSection failed\n");
        return 1;
    }

    uint32_t *sp = (uint32_t *)src_bits;
    uint32_t *dp = (uint32_t *)dst_bits;
    sp[3 * 16 + 5] = 0xFF336699U;

    GdiSelectObject(src_dc, src_dib);
    GdiSelectObject(dst_dc, dst_dib);
    if (!GdiBitBlt(dst_dc, 2, 1, 8, 8, src_dc, 3, 2, APEX_SRCCOPY)) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: GdiBitBlt failed\n");
        return 1;
    }
    /* src(5,3) -> offset (2,1) from (3,2) -> dst(4,2) */
    if (dp[2 * 16 + 4] != 0xFF336699U) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: GdiBitBlt pixel mismatch (got 0x%08X)\n",
                dp[2 * 16 + 4]);
        return 1;
    }
    if (GdiGetDeviceCaps(dst_dc, APEX_LOGPIXELSX) != 96 ||
        GdiGetDeviceCaps(dst_dc, APEX_BITSPIXEL) != 32) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: GdiGetDeviceCaps mismatch\n");
        return 1;
    }

    APEX_HGDIOBJ brush = GdiCreateSolidBrush(0x00112233U);
    APEX_LOGFONTW lf;
    lf.lfHeight = -20;
    lf.lfWeight = 700;
    APEX_HGDIOBJ font = GdiCreateFontIndirectW(&lf);
    if (!brush || !font) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: GdiCreateSolidBrush/CreateFontIndirectW failed\n");
        return 1;
    }
    GdiSelectObject(dst_dc, brush);
    GdiSelectObject(dst_dc, font);
    APEX_TEXTMETRICW tm;
    if (!GdiGetTextMetricsW(dst_dc, &tm) || tm.tmHeight != 20 || tm.tmWeight != 700) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: GdiGetTextMetricsW did not reflect selected font\n");
        return 1;
    }
    if (GdiDeleteObject(GdiGetStockObject(0)) || !GdiDeleteObject(brush) || !GdiDeleteObject(font)) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: GdiDeleteObject brush/font/stock semantics failed\n");
        return 1;
    }
    if (!U32ShowWindow(hwnd, 0) || U32ShowWindow(hwnd, 5)) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: U32ShowWindow hide/show state transition failed\n");
        return 1;
    }

    GdiDeleteObject(src_dib);
    GdiDeleteObject(dst_dib);
    GdiDeleteDC(src_dc);
    GdiDeleteDC(dst_dc);

    /* DestroyWindow -> WM_DESTROY -> WM_QUIT(42) */
    U32DestroyWindow(hwnd);
    if (!U32PeekMessageW(&msg, 0, APEX_PM_REMOVE) ||
        msg.message != APEX_WM_QUIT || msg.wParam != 42U || g_SawDestroy != 1) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: WM_DESTROY / WM_QUIT failed\n");
        return 1;
    }

    /* 3. Selective Wine LGPL-2.1 vs Apex-Native vs Qt 5.15 DLL Policy */
    if (LdrGetDllLoadPolicy("api-ms-win-core-file-l1-1-0.dll") != APEX_DLL_NATIVE ||
        LdrGetDllLoadPolicy("gdi32.dll") != APEX_DLL_NATIVE ||
        LdrGetDllLoadPolicy("api-ms-win-crt-runtime-l1-1-0.dll") != APEX_DLL_WINE_LGPL ||
        LdrGetDllLoadPolicy("comctl32.dll") != APEX_DLL_WINE_LGPL ||
        LdrGetDllLoadPolicy("Qt5Widgets.dll") != APEX_DLL_QT5_RUNTIME ||
        LdrGetDllLoadPolicy("qwindows.dll") != APEX_DLL_QT5_RUNTIME) {
        fprintf(stderr, "[HOST_W32TEST] FAIL: LdrGetDllLoadPolicy classification mismatch\n");
        return 1;
    }

    printf("[HOST_W32TEST] PASS: USER32 WndProc/MsgLoop, GDI32 DIB+BitBlt (Qt5 raster), Wine/Qt5 DLL Policy\n");
    return 0;
}
