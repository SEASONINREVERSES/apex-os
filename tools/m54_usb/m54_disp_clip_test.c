/* ============================================================================
 * Apex OS Milestone 54 — Ring 3 Display Metrics & Win32 Clipboard Test PE64
 * Built with x86_64-w64-mingw32-gcc against KERNEL32.DLL + USER32.DLL.
 * ============================================================================ */
#include <stdint.h>

#define STD_OUTPUT_HANDLE ((uint32_t)-11)
#define CF_TEXT           1U
#define CF_UNICODETEXT    13U
#define GMEM_MOVEABLE     0x0002U

typedef void *HANDLE;
typedef void *HWND;
typedef int   BOOL;

__declspec(dllimport) HANDLE   __stdcall GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) BOOL     __stdcall WriteFile(HANDLE hFile, const void *lpBuffer, uint32_t nBytes, uint32_t *lpWritten, void *lpOverlapped);
__declspec(dllimport) void     __stdcall ExitProcess(uint32_t uExitCode);
__declspec(dllimport) HANDLE   __stdcall GlobalAlloc(uint32_t uFlags, uint64_t dwBytes);
__declspec(dllimport) void    *__stdcall GlobalLock(HANDLE hMem);
__declspec(dllimport) BOOL     __stdcall GlobalUnlock(HANDLE hMem);

__declspec(dllimport) int      __stdcall GetSystemMetrics(int nIndex);
__declspec(dllimport) BOOL     __stdcall OpenClipboard(HWND hWndNewOwner);
__declspec(dllimport) BOOL     __stdcall CloseClipboard(void);
__declspec(dllimport) BOOL     __stdcall EmptyClipboard(void);
__declspec(dllimport) HANDLE   __stdcall SetClipboardData(uint32_t uFormat, HANDLE hMem);
__declspec(dllimport) HANDLE   __stdcall GetClipboardData(uint32_t uFormat);
__declspec(dllimport) BOOL     __stdcall IsClipboardFormatAvailable(uint32_t format);
__declspec(dllimport) uint32_t __stdcall EnumClipboardFormats(uint32_t format);
__declspec(dllimport) int      __stdcall CountClipboardFormats(void);

static HANDLE g_Out;

static void puts_raw(const char *s) {
    uint32_t len = 0;
    while (s[len]) len++;
    uint32_t wr = 0;
    WriteFile(g_Out, s, len, &wr, (void *)0);
}

static void put_dec(int v) {
    char buf[16];
    int i = 0;
    if (v < 0) {
        puts_raw("-");
        v = -v;
    }
    if (v == 0) {
        puts_raw("0");
        return;
    }
    while (v > 0 && i < 15) {
        buf[i++] = (char)('0' + (v % 10));
        v /= 10;
    }
    char rev[16];
    for (int j = 0; j < i; ++j) rev[j] = buf[i - 1 - j];
    rev[i] = '\0';
    puts_raw(rev);
}

void mainCRTStartup(void) {
    g_Out = GetStdHandle(STD_OUTPUT_HANDLE);

    int cx = GetSystemMetrics(0);
    int cy = GetSystemMetrics(1);

    int clip_ok = 0;
    if (OpenClipboard((HWND)0)) {
        if (EmptyClipboard()) {
            const char *txt = "Apex_M54_Ring3_Clipboard_OK";
            uint32_t n = 0;
            while (txt[n]) n++;
            HANDLE hmem = GlobalAlloc(GMEM_MOVEABLE, (uint64_t)(n + 1U));
            if (hmem) {
                char *dst = (char *)GlobalLock(hmem);
                for (uint32_t i = 0; i <= n; ++i) dst[i] = txt[i];
                GlobalUnlock(hmem);
                if (SetClipboardData(CF_TEXT, hmem) != (HANDLE)0) {
                    if (IsClipboardFormatAvailable(CF_TEXT) &&
                        IsClipboardFormatAvailable(CF_UNICODETEXT) &&
                        CountClipboardFormats() >= 2) {
                        HANDLE hu = GetClipboardData(CF_UNICODETEXT);
                        if (hu) {
                            const uint16_t *wptr = (const uint16_t *)GlobalLock(hu);
                            int match = 1;
                            for (uint32_t i = 0; i <= n; ++i) {
                                if (wptr[i] != (uint16_t)(uint8_t)txt[i]) {
                                    match = 0;
                                    break;
                                }
                            }
                            GlobalUnlock(hu);
                            if (match && EnumClipboardFormats(0U) != 0U) {
                                clip_ok = 1;
                            }
                        }
                    }
                }
            }
        }
        CloseClipboard();
    }

    puts_raw("[M54_R3] metrics=");
    put_dec(cx);
    puts_raw("x");
    put_dec(cy);
    puts_raw(" clip=");
    puts_raw(clip_ok ? "PASS\r\n" : "FAIL\r\n");

    ExitProcess((cx == 1280 && cy == 720 && clip_ok) ? 0U : 1U);
}
