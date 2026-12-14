#include <windows.h>

extern __declspec(dllimport) void __cdecl MissingFn(void);

int main(void) {
    static const char sentinel[] = "[WO4_NEG_SENTINEL] S2NODLL_ENTERED_UNEXPECTEDLY\n";
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD written = 0;
    if (hOut != NULL && hOut != INVALID_HANDLE_VALUE) {
        WriteFile(hOut, sentinel, (DWORD)(sizeof(sentinel) - 1U), &written, NULL);
    }
    MissingFn();
    ExitProcess(91U);
    return 91;
}
