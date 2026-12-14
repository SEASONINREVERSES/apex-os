#include <windows.h>

static volatile LONG g_child_worker_ran = 0;

static DWORD WINAPI child_worker(LPVOID param) {
    (void)param;
    InterlockedIncrement(&g_child_worker_ran);
    return 11;
}

static void write_str(HANDLE h, const char *s) {
    DWORD len = 0;
    while (s[len]) len++;
    DWORD wr = 0;
    WriteFile(h, s, len, &wr, NULL);
}

int main(void) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD tid = 0;
    HANDLE ht = CreateThread(NULL, 0, child_worker, NULL, 0, &tid);
    if (!ht) {
        write_str(out, "[WO6_CHLD] FAIL_THREAD\n");
        ExitProcess(1);
    }
    WaitForSingleObject(ht, 5000);
    CloseHandle(ht);

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);

    /* Spawn grandchild and exit immediately WITHOUT waiting for it */
    if (!CreateProcessA("C:\\QUAL\\W6GRND.EXE", NULL, NULL, NULL,
                        FALSE, 0, NULL, NULL, &si, &pi)) {
        write_str(out, "[WO6_CHLD] FAIL_SPAWN_GRND\n");
        ExitProcess(2);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    write_str(out, "[WO6_CHLD] SPAWNED_GRND_EXITING\n");
    ExitProcess(7);
    return 7;
}
