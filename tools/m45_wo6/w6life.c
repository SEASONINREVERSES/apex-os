#include <windows.h>

typedef struct {
    HANDLE mtx;
    LONG *counter;
    DWORD id;
} WORKER_CTX;

static DWORD WINAPI worker_fn(LPVOID arg) {
    WORKER_CTX *ctx = (WORKER_CTX *)arg;
    if (WaitForSingleObject(ctx->mtx, 5000) == WAIT_OBJECT_0) {
        (*(ctx->counter)) += (LONG)(ctx->id + 1);
        ReleaseMutex(ctx->mtx);
    }
    return ctx->id + 10;
}

static void write_str(HANDLE h, const char *s) {
    DWORD len = 0;
    while (s[len]) len++;
    DWORD wr = 0;
    WriteFile(h, s, len, &wr, NULL);
}

int main(void) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);

    /* 1. Dynamic DLL load, export resolution, and unload from exact release \APEX\GDI32.DLL */
    HMODULE hGdi = LoadLibraryA("GDI32.DLL");
    if (!hGdi) {
        write_str(out, "[WO6_LIFE] FAIL_DLL_LOAD\n");
        ExitProcess(10);
    }
    FARPROC pBrush = GetProcAddress(hGdi, "CreateSolidBrush");
    if (!pBrush) {
        FreeLibrary(hGdi);
        write_str(out, "[WO6_LIFE] FAIL_DLL_PROC\n");
        ExitProcess(11);
    }
    if (!FreeLibrary(hGdi)) {
        write_str(out, "[WO6_LIFE] FAIL_DLL_FREE\n");
        ExitProcess(12);
    }

    /* 2. Multi-thread + Mutex lifecycle */
    HANDLE mtx = CreateMutexA(NULL, FALSE, NULL);
    if (!mtx) {
        write_str(out, "[WO6_LIFE] FAIL_MUTEX\n");
        ExitProcess(20);
    }
    LONG counter = 0;
    WORKER_CTX ctx[2];
    HANDLE th[2];
    for (DWORD i = 0; i < 2; ++i) {
        ctx[i].mtx = mtx;
        ctx[i].counter = &counter;
        ctx[i].id = i;
        DWORD tid = 0;
        th[i] = CreateThread(NULL, 0, worker_fn, &ctx[i], 0, &tid);
        if (!th[i]) {
            write_str(out, "[WO6_LIFE] FAIL_THREAD\n");
            ExitProcess(21);
        }
    }
    WaitForSingleObject(th[0], 5000);
    WaitForSingleObject(th[1], 5000);
    CloseHandle(th[0]);
    CloseHandle(th[1]);
    CloseHandle(mtx);
    if (counter != 3) {
        write_str(out, "[WO6_LIFE] FAIL_THREAD_SUM\n");
        ExitProcess(22);
    }

    /* 3. Anonymous pipe write/read/close */
    HANDLE hRd = NULL, hWr = NULL;
    if (!CreatePipe(&hRd, &hWr, NULL, 0)) {
        write_str(out, "[WO6_LIFE] FAIL_PIPE\n");
        ExitProcess(30);
    }
    const char *pmsg = "WO6_PIPE_PAYLOAD";
    char pbuf[32];
    ZeroMemory(pbuf, sizeof(pbuf));
    DWORD nwr = 0, nrd = 0;
    if (!WriteFile(hWr, pmsg, 16, &nwr, NULL) || nwr != 16) {
        CloseHandle(hRd); CloseHandle(hWr);
        write_str(out, "[WO6_LIFE] FAIL_PIPE_WR\n");
        ExitProcess(31);
    }
    if (!ReadFile(hRd, pbuf, 16, &nrd, NULL) || nrd != 16 || pbuf[0] != 'W' || pbuf[15] != 'D') {
        CloseHandle(hRd); CloseHandle(hWr);
        write_str(out, "[WO6_LIFE] FAIL_PIPE_RD\n");
        ExitProcess(32);
    }
    CloseHandle(hRd);
    CloseHandle(hWr);

    /* 4. File + FindFirstFile + DeleteFile lifecycle */
    HANDLE hf = CreateFileA("C:\\QUAL\\W6IO.TMP", GENERIC_WRITE, 0, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        write_str(out, "[WO6_LIFE] FAIL_FILE_CREATE\n");
        ExitProcess(40);
    }
    WriteFile(hf, "IO_OK\n", 6, &nwr, NULL);
    CloseHandle(hf);

    WIN32_FIND_DATAA fd;
    HANDLE hfind = FindFirstFileA("C:\\QUAL\\W6IO.TMP", &fd);
    if (hfind == INVALID_HANDLE_VALUE) {
        DeleteFileA("C:\\QUAL\\W6IO.TMP");
        write_str(out, "[WO6_LIFE] FAIL_FIND\n");
        ExitProcess(41);
    }
    FindClose(hfind);
    DeleteFileA("C:\\QUAL\\W6IO.TMP");

    /* 5. Child + surviving descendant lifecycle */
    DeleteFileA("C:\\QUAL\\W6GRND.TMP");
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    if (!CreateProcessA("C:\\QUAL\\W6CHLD.EXE", NULL, NULL, NULL,
                        FALSE, 0, NULL, NULL, &si, &pi)) {
        write_str(out, "[WO6_LIFE] FAIL_SPAWN_CHLD\n");
        ExitProcess(50);
    }
    WaitForSingleObject(pi.hProcess, 5000);
    DWORD chld_rc = 0xFFFFFFFFU;
    GetExitCodeProcess(pi.hProcess, &chld_rc);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (chld_rc != 7) {
        write_str(out, "[WO6_LIFE] FAIL_CHLD_RC\n");
        ExitProcess(51);
    }

    /* Poll up to ~2.5s for W6GRND.EXE (descendant) to finish after its parent exited */
    int grnd_ok = 0;
    for (int attempt = 0; attempt < 100; ++attempt) {
        HANDLE hg = CreateFileA("C:\\QUAL\\W6GRND.TMP", GENERIC_READ,
                                FILE_SHARE_READ, NULL, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, NULL);
        if (hg != INVALID_HANDLE_VALUE) {
            char gbuf[16];
            DWORD grd = 0;
            ZeroMemory(gbuf, sizeof(gbuf));
            if (ReadFile(hg, gbuf, 8, &grd, NULL) && grd >= 7 && gbuf[0] == 'G' && gbuf[6] == 'K') {
                grnd_ok = 1;
            }
            CloseHandle(hg);
            if (grnd_ok) break;
        }
        Sleep(25);
    }
    DeleteFileA("C:\\QUAL\\W6GRND.TMP");
    /* Allow W6GRND.EXE final ExitProcess teardown before root exits */
    Sleep(40);
    if (!grnd_ok) {
        write_str(out, "[WO6_LIFE] FAIL_GRND_SURVIVAL\n");
        ExitProcess(52);
    }

    write_str(out, "[WO6_LIFE] PASS dll=1 thr=2 pipe=1 child=7 grnd=1\n");
    ExitProcess(0);
    return 0;
}
