#include <windows.h>

static void write_str(HANDLE h, const char *s) {
    DWORD len = 0;
    while (s[len]) len++;
    DWORD wr = 0;
    WriteFile(h, s, len, &wr, NULL);
}

int main(void) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    /* Sleep past parent W6CHLD.EXE exit to prove Win32-consistent descendant survival */
    Sleep(60);

    HANDLE hf = CreateFileA("C:\\QUAL\\W6GRND.TMP",
                            GENERIC_WRITE, 0, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        write_str(out, "[WO6_GRND] FAIL_CREATE\n");
        ExitProcess(2);
    }
    const char *msg = "GRND_OK\n";
    DWORD wr = 0;
    WriteFile(hf, msg, 8, &wr, NULL);
    CloseHandle(hf);

    write_str(out, "[WO6_GRND] ALIVE_AFTER_PARENT_EXIT\n");
    ExitProcess(42);
    return 42;
}
