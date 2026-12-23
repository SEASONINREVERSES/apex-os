/* ============================================================================
 * Paragon OS Milestone 66 — Real Win64 PE32+ Live Qualification Test (M66TEST.EXE)
 * Compiled with x86_64-w64-mingw32-gcc; exercises:
 *   1. 4-thread CRITICAL_SECTION (Ring 3 atomic fast path + spin count)
 *   2. WaitForMultipleObjects (wait-any, wait-all, timeout)
 *   3. IOCP (Create/Post/GetQueuedCompletionStatus/GetQueuedCompletionStatusEx)
 *   4. OVERLAPPED.hEvent bit-0 IOCP bypass + GetOverlappedResult
 *   5. CancelSynchronousIo
 *   6. WS2_32.DLL native socket handle SO_RCVTIMEO + CloseHandle rejection
 * ============================================================================ */
#define _WIN32_WINNT 0x0600
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>

typedef BOOL (WINAPI *PFN_GQCS_EX)(HANDLE, LPOVERLAPPED_ENTRY, ULONG, PULONG, DWORD, BOOL);
typedef BOOL (WINAPI *PFN_CANCEL_SYNC_IO)(HANDLE);
typedef int  (WINAPI *PFN_WSASTARTUP)(WORD, void *);
typedef UINT_PTR (WINAPI *PFN_SOCKET)(int, int, int);
typedef int  (WINAPI *PFN_SETSOCKOPT)(UINT_PTR, int, int, const char *, int);
typedef int  (WINAPI *PFN_GETSOCKOPT)(UINT_PTR, int, int, char *, int *);
typedef int  (WINAPI *PFN_CLOSESOCKET)(UINT_PTR);

static CRITICAL_SECTION g_cs;
static volatile LONG g_counter = 0;

static DWORD WINAPI cs_worker(LPVOID param) {
    (void)param;
    for (int i = 0; i < 500; ++i) {
        if ((i & 7) == 0 && TryEnterCriticalSection(&g_cs)) {
            g_counter++;
            LeaveCriticalSection(&g_cs);
        } else {
            EnterCriticalSection(&g_cs);
            g_counter++;
            LeaveCriticalSection(&g_cs);
        }
    }
    return 0;
}

int main(void) {
    int ok_cs = 0, ok_wfmo = 0, ok_iocp = 0, ok_ov = 0, ok_cancel = 0, ok_ws2 = 0;

    /* 1. 4-thread CRITICAL_SECTION stress test */
    if (InitializeCriticalSectionAndSpinCount(&g_cs, 128)) {
        HANDLE th[4];
        int launched = 1;
        for (int i = 0; i < 4; ++i) {
            th[i] = CreateThread(NULL, 0, cs_worker, NULL, 0, NULL);
            if (!th[i]) launched = 0;
        }
        if (launched) {
            WaitForMultipleObjects(4, th, TRUE, 10000);
            for (int i = 0; i < 4; ++i) CloseHandle(th[i]);
            if (g_counter == 2000) ok_cs = 1;
        }
        DeleteCriticalSection(&g_cs);
    }

    /* 2. WaitForMultipleObjects (wait-any, wait-all, timeout) */
    {
        HANDLE ev1 = CreateEventA(NULL, TRUE, FALSE, NULL);
        HANDLE ev2 = CreateEventA(NULL, TRUE, FALSE, NULL);
        if (ev1 && ev2) {
            HANDLE arr[2] = { ev1, ev2 };
            DWORD w_to = WaitForMultipleObjects(2, arr, FALSE, 5);
            SetEvent(ev2);
            DWORD w_any = WaitForMultipleObjects(2, arr, FALSE, 1000);
            SetEvent(ev1);
            DWORD w_all = WaitForMultipleObjects(2, arr, TRUE, 1000);
            if (w_to == WAIT_TIMEOUT && w_any == (WAIT_OBJECT_0 + 1) && w_all == WAIT_OBJECT_0) {
                ok_wfmo = 1;
            }
            CloseHandle(ev1);
            CloseHandle(ev2);
        }
    }

    /* 3. IOCP Create / Post / GetQueuedCompletionStatus / Ex */
    HMODULE hk32 = GetModuleHandleA("KERNEL32.DLL");
    PFN_GQCS_EX pGqcsEx = hk32 ? (PFN_GQCS_EX)(void *)GetProcAddress(hk32, "GetQueuedCompletionStatusEx") : NULL;
    PFN_CANCEL_SYNC_IO pCancelSync = hk32 ? (PFN_CANCEL_SYNC_IO)(void *)GetProcAddress(hk32, "CancelSynchronousIo") : NULL;

    HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 2);
    if (port && pGqcsEx) {
        OVERLAPPED ov1 = {0}, ov2 = {0}, ov3 = {0};
        BOOL p1 = PostQueuedCompletionStatus(port, 111, 0x1010ULL, &ov1);
        BOOL p2 = PostQueuedCompletionStatus(port, 222, 0x2020ULL, &ov2);
        BOOL p3 = PostQueuedCompletionStatus(port, 333, 0x3030ULL, &ov3);

        DWORD bytes = 0;
        ULONG_PTR key = 0;
        LPOVERLAPPED out_ov = NULL;
        BOOL g1 = GetQueuedCompletionStatus(port, &bytes, &key, &out_ov, 100);

        OVERLAPPED_ENTRY entries[4];
        ULONG removed = 0;
        BOOL g2 = pGqcsEx(port, entries, 4, &removed, 100, FALSE);

        if (p1 && p2 && p3 && g1 && bytes == 111 && key == 0x1010ULL && out_ov == &ov1 &&
            g2 && removed == 2 &&
            entries[0].lpCompletionKey == 0x2020ULL && entries[0].dwNumberOfBytesTransferred == 222 &&
            entries[1].lpCompletionKey == 0x3030ULL && entries[1].dwNumberOfBytesTransferred == 333) {
            ok_iocp = 1;
        }
    }

    /* 4. OVERLAPPED.hEvent bit-0 IOCP bypass + GetOverlappedResult */
    if (port) {
        HANDLE hf = CreateFileA("C:\\QUAL\\M66OV.TMP", GENERIC_READ | GENERIC_WRITE,
                                0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf != INVALID_HANDLE_VALUE) {
            HANDLE assoc = CreateIoCompletionPort(hf, port, 0x7777ULL, 0);
            if (assoc == port) {
                OVERLAPPED ov_byp = {0};
                ov_byp.hEvent = (HANDLE)(uintptr_t)1ULL; /* Bit 0 set -> bypass IOCP */
                DWORD wr1 = 0;
                BOOL w1 = WriteFile(hf, "BYP!", 4, &wr1, &ov_byp);
                DWORD rb = 0; ULONG_PTR rk = 0; LPOVERLAPPED rov = NULL;
                BOOL should_timeout = !GetQueuedCompletionStatus(port, &rb, &rk, &rov, 0);

                OVERLAPPED ov_ok = {0};
                DWORD wr2 = 0;
                BOOL w2 = WriteFile(hf, "IOCP", 4, &wr2, &ov_ok);
                DWORD ov_res_bytes = 0;
                BOOL got_res = GetOverlappedResult(hf, &ov_ok, &ov_res_bytes, FALSE);
                BOOL got_pkt = GetQueuedCompletionStatus(port, &rb, &rk, &rov, 100);

                if (w1 && should_timeout && w2 && got_res && ov_res_bytes == 4 &&
                    got_pkt && rk == 0x7777ULL && rb == 4 && rov == &ov_ok) {
                    ok_ov = 1;
                }
            }
            CloseHandle(hf);
        }
        CloseHandle(port);
    }

    /* 5. CancelSynchronousIo */
    if (pCancelSync && pCancelSync(GetCurrentThread())) {
        ok_cancel = 1;
    }

    /* 6. WS2_32.DLL SO_RCVTIMEO + native socket CloseHandle rejection */
    {
        HMODULE hws = LoadLibraryA("WS2_32.DLL");
        if (hws) {
            PFN_WSASTARTUP pStart = (PFN_WSASTARTUP)(void *)GetProcAddress(hws, "WSAStartup");
            PFN_SOCKET pSock = (PFN_SOCKET)(void *)GetProcAddress(hws, "socket");
            PFN_SETSOCKOPT pSet = (PFN_SETSOCKOPT)(void *)GetProcAddress(hws, "setsockopt");
            PFN_GETSOCKOPT pGet = (PFN_GETSOCKOPT)(void *)GetProcAddress(hws, "getsockopt");
            PFN_CLOSESOCKET pClose = (PFN_CLOSESOCKET)(void *)GetProcAddress(hws, "closesocket");
            if (pStart && pSock && pSet && pGet && pClose) {
                char wsadata[512];
                if (pStart(0x0202, wsadata) == 0) {
                    UINT_PTR s = pSock(2 /* AF_INET */, 1 /* SOCK_STREAM */, 6 /* IPPROTO_TCP */);
                    if (s != (UINT_PTR)-1) {
                        DWORD tv = 1250;
                        DWORD out_tv = 0;
                        int optlen = sizeof(out_tv);
                        int r_set = pSet(s, 0xFFFF /* SOL_SOCKET */, 0x1006 /* SO_RCVTIMEO */,
                                         (const char *)&tv, sizeof(tv));
                        int r_get = pGet(s, 0xFFFF, 0x1006, (char *)&out_tv, &optlen);
                        BOOL close_rejected = !CloseHandle((HANDLE)s);
                        int r_cls = pClose(s);
                        if (r_set == 0 && r_get == 0 && out_tv == 1250 && close_rejected && r_cls == 0) {
                            ok_ws2 = 1;
                        }
                    }
                }
            }
        }
    }

    printf("[M66_WIN32_TEST] %s (cs_4t=%d wfmo=%d iocp=%d ov_bypass=%d cancel_io=%d ws2_opt=%d)\n",
           (ok_cs && ok_wfmo && ok_iocp && ok_ov && ok_cancel && ok_ws2) ? "PASS" : "FAIL",
           ok_cs, ok_wfmo, ok_iocp, ok_ov, ok_cancel, ok_ws2);
    fflush(stdout);
    return (ok_cs && ok_wfmo && ok_iocp && ok_ov && ok_cancel && ok_ws2) ? 0 : 1;
}
