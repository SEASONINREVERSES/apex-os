#include <windows.h>

extern __declspec(dllimport) void __cdecl ApexMissingSymM45(void);

int main(void) {
    static const char sentinel[] = "[WO4_NEG_SENTINEL] S2NOSYM_ENTERED_UNEXPECTEDLY\n";
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD written = 0;
    if (hOut != NULL && hOut != INVALID_HANDLE_VALUE) {
        WriteFile(hOut, sentinel, (DWORD)(sizeof(sentinel) - 1U), &written, NULL);
    }
    ApexMissingSymM45();
    ExitProcess(92U);
    return 92;
}
