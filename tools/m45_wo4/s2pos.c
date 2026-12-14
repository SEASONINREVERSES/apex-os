#include <windows.h>

int main(void) {
    static const char msg[] = "[WO4_S2POS_STDOUT] apex-m45-step2-ok\n";
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD written = 0;
    if (hOut != NULL && hOut != INVALID_HANDLE_VALUE) {
        WriteFile(hOut, msg, (DWORD)(sizeof(msg) - 1U), &written, NULL);
    }
    ExitProcess(37U);
    return 37;
}
