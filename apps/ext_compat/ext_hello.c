#include <windows.h>

static void write_str(HANDLE hOut, const char *s) {
    DWORD len = 0;
    DWORD written = 0;
    while (s[len] != '\0') {
        len++;
    }
    WriteConsoleA(hOut, s, len, &written, NULL);
}

void mainCRTStartup(void) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == NULL || hOut == INVALID_HANDLE_VALUE) {
        ExitProcess(1U);
    }

    SetLastError(0x2026U);
    DWORD err = GetLastError();
    if (err != 0x2026U) {
        write_str(hOut, "[EXTCOMPAT64] FAIL: SetLastError/GetLastError mismatch\n");
        ExitProcess(2U);
    }

    ULONGLONG t0 = GetTickCount64();
    (void)t0;

    write_str(hOut,
              "[EXTCOMPAT64] External MinGW-w64 PE32+ EXTHELLO.EXE PASS "
              "(GetStdHandle+WriteConsoleA+LastError+GetTickCount64+ExitProcess)\n");
    ExitProcess(0U);
}
