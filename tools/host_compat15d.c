#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "apex_ldr.h"
#include "apex_k32.h"
#include "apex_win32_subsys.h"
#include "apex_compat_net_reg.h"

static int g_QtFramePainted = 0;

static APEX_LRESULT qt5_sim_wndproc(APEX_HWND hwnd, ULONG msg, uintptr_t wparam, intptr_t lparam) {
    if (msg == APEX_WM_PAINT) {
        g_QtFramePainted++;
        return 0;
    }
    if (msg == APEX_WM_DESTROY) {
        U32PostQuitMessage(0);
        return 0;
    }
    return U32DefWindowProcW(hwnd, msg, wparam, lparam);
}

static void ascii_to_w(const char *src, uint16_t *dst, int dst_cap) {
    K32MultiByteToWideChar(APEX_CP_UTF8, 0, src, -1, dst, dst_cap);
}

int main(void) {
    LdrInitialize();
    K32Initialize();
    Win32SubsysInitialize();
    CompatNetRegInitialize();

    /* 1. Seed host registry matching hivesys.inf Win7 SP1 + Qt5 compat keys */
    AdvRegHostSeedSz("\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion",
                     "CurrentVersion", "6.1");
    AdvRegHostSeedSz("\\Registry\\Machine\\Software\\Apex\\Compat",
                     "Qt5Platform", "windows:fontengine=gdi");

    /* 2. ADVAPI32 W-API Registry Lookup */
    uint16_t subkey_w[128], val_w[64], out_w[64];
    APEX_HKEY hkey = 0;
    ascii_to_w("Software\\Microsoft\\Windows NT\\CurrentVersion", subkey_w, 128);
    ascii_to_w("CurrentVersion", val_w, 64);

    if (AdvRegOpenKeyExW(APEX_HKEY_LOCAL_MACHINE, subkey_w, 0, 0, &hkey) != APEX_ERROR_SUCCESS) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: AdvRegOpenKeyExW failed\n");
        return 1;
    }
    ULONG reg_type = 0, cb = sizeof(out_w);
    if (AdvRegQueryValueExW(hkey, val_w, NULL, &reg_type, (uint8_t *)out_w, &cb) != APEX_ERROR_SUCCESS ||
        reg_type != APEX_REG_SZ) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: AdvRegQueryValueExW(CurrentVersion) failed\n");
        return 1;
    }
    char ver_utf8[32];
    K32WideCharToMultiByte(APEX_CP_UTF8, 0, out_w, -1, ver_utf8, sizeof(ver_utf8), NULL, NULL);
    if (strcmp(ver_utf8, "6.1") != 0) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: expected CurrentVersion='6.1', got '%s'\n", ver_utf8);
        return 1;
    }
    AdvRegCloseKey(hkey);

    ascii_to_w("Software\\Apex\\Compat", subkey_w, 128);
    ascii_to_w("Qt5Platform", val_w, 64);
    if (AdvRegOpenKeyExW(APEX_HKEY_LOCAL_MACHINE, subkey_w, 0, 0, &hkey) != APEX_ERROR_SUCCESS) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: AdvRegOpenKeyExW(Apex\\Compat) failed\n");
        return 1;
    }
    cb = sizeof(out_w);
    if (AdvRegQueryValueExW(hkey, val_w, NULL, &reg_type, (uint8_t *)out_w, &cb) != APEX_ERROR_SUCCESS) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: AdvRegQueryValueExW(Qt5Platform) failed\n");
        return 1;
    }
    char qt_plat[64];
    K32WideCharToMultiByte(APEX_CP_UTF8, 0, out_w, -1, qt_plat, sizeof(qt_plat), NULL, NULL);
    if (strcmp(qt_plat, "windows:fontengine=gdi") != 0) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: Qt5Platform mismatch '%s'\n", qt_plat);
        return 1;
    }
    AdvRegCloseKey(hkey);

    /* 3. WS2_32 Winsock2 Lifecycle (Qt5Network / VLC HTTP stream socket) */
    if (Ws2Socket(APEX_AF_INET, APEX_SOCK_STREAM, 0) != APEX_INVALID_SOCKET ||
        Ws2GetLastError() != APEX_WSANOTINITIALISED) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: expected WSANOTINITIALISED before WSAStartup\n");
        return 1;
    }
    APEX_WSADATA wsa;
    if (Ws2Startup(0x0202U, &wsa) != 0 || wsa.wVersion != 0x0202U) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: Ws2Startup failed\n");
        return 1;
    }
    APEX_SOCKET sock = Ws2Socket(APEX_AF_INET, APEX_SOCK_STREAM, 0);
    if (sock == APEX_INVALID_SOCKET) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: Ws2Socket failed\n");
        return 1;
    }
    if (Ws2Bind(sock, Ws2Htonl(0x0A00020FU), Ws2Htons(8080U)) != 0 ||
        Ws2CloseSocket(sock) != 0 ||
        Ws2Cleanup() != 0) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: Ws2Bind/Close/Cleanup failed\n");
        return 1;
    }

    /* 4. Simulated Qt 5.15 App Window + Software Raster Backing Store Frame */
    uint16_t cls_w[32], title_w[32];
    ascii_to_w("Qt515QWindowIcon", cls_w, 32);
    ascii_to_w("VLC 3.x (Qt5)", title_w, 32);

    APEX_WNDCLASSEXW wc;
    wc.CbSize = sizeof(wc); wc.Style = 0; wc.LpfnWndProc = qt5_sim_wndproc;
    wc.HInstance = 0x00400000U; wc.HbrBackground = 0; wc.LpszClassName = cls_w;
    if (!U32RegisterClassExW(&wc)) return 1;

    APEX_HWND hwnd = U32CreateWindowExW(0, cls_w, title_w, 0x10CF0000U,
                                        0, 0, 640, 360, 0, 0x00400000U, NULL);
    if (!hwnd) return 1;

    APEX_HDC dc = GdiCreateCompatibleDC(0);
    APEX_BITMAPINFOHEADER bmi = { sizeof(bmi), 32, -32, 1, 32, 0, 32U * 32U * 4U };
    void *bits = NULL;
    APEX_HGDIOBJ dib = GdiCreateDIBSection(dc, &bmi, &bits);
    if (!dib || !bits) return 1;
    ((uint32_t *)bits)[0] = 0xFF00AAFFU;
    GdiSelectObject(dc, dib);

    U32PostMessageW(hwnd, APEX_WM_PAINT, 0, 0);
    APEX_MSGW msg;
    while (U32PeekMessageW(&msg, 0, APEX_PM_REMOVE)) U32DispatchMessageW(&msg);

    GdiDeleteObject(dib);
    GdiDeleteDC(dc);
    U32DestroyWindow(hwnd);

    if (g_QtFramePainted != 1) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: simulated Qt5 WM_PAINT not dispatched\n");
        return 1;
    }

    if (U32GetSystemMetrics(APEX_SM_CXSCREEN) != 800 || U32GetSystemMetrics(APEX_SM_CYSCREEN) != 600) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: U32GetSystemMetrics mismatch\n");
        return 1;
    }
    APEX_LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -13; lf.lfWeight = 400;
    APEX_HGDIOBJ fnt = GdiCreateFontIndirectW(&lf);
    APEX_HGDIOBJ br  = GdiCreateSolidBrush(0x00224466U);
    APEX_TEXTMETRICW tm;
    if (!fnt || !br || !GdiGetStockObject(APEX_DEFAULT_GUI_FONT) ||
        !GdiGetTextMetricsW(0, &tm) || tm.tmHeight != 16 || tm.tmAscent != 13) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: GDI font/brush/metrics verification failed\n");
        return 1;
    }
    APEX_HDC sdc = GdiCreateCompatibleDC(0);
    APEX_BITMAPINFOHEADER sbmi = { sizeof(sbmi), 4, -4, 1, 32, 0, 4U * 4U * 4U };
    void *sbits = NULL;
    APEX_HGDIOBJ sdib = GdiCreateDIBSection(sdc, &sbmi, &sbits);
    GdiSelectObject(sdc, sdib);
    uint32_t src2x2[4] = { 0xFF112233U, 0xFF445566U, 0xFF778899U, 0xFFAABBCCU };
    APEX_BITMAPINFOHEADER src_hdr = { sizeof(src_hdr), 2, -2, 1, 32, 0, 16U };
    if (GdiStretchDIBits(sdc, 0, 0, 4, 4, 0, 0, 2, 2, src2x2, &src_hdr, 0, APEX_SRCCOPY) != 4 ||
        ((uint32_t *)sbits)[0] != 0xFF112233U ||
        ((uint32_t *)sbits)[3 * 4 + 3] != 0xFFAABBCCU) {
        fprintf(stderr, "[HOST_COMPAT15D] FAIL: GdiStretchDIBits 2x scale pixel mismatch\n");
        return 1;
    }
    GdiDeleteObject(sdib);
    GdiDeleteDC(sdc);

    printf("[HOST_COMPAT15D] PASS: ADVAPI32 RegW, WS2_32 AFD, Full GDI32 (StretchDIBits/Fonts/Brushes) + USER32\n");
    return 0;
}
