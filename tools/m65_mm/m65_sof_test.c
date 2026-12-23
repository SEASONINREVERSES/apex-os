/* ============================================================================
 * Apex OS Milestone 65 Stack Overflow Qualification Binary (M65SOF.EXE)
 * Spawns a worker thread with a 256 KiB guard-page stack and deliberately
 * exhausts it downward so the kernel catches the stack overflow and terminates
 * the process with STATUS_STACK_OVERFLOW (0xC00000FD).
 * ============================================================================ */
#include <windows.h>
#include <stdio.h>
#include <stdint.h>

static volatile uint32_t g_sink = 0;

static DWORD WINAPI overflow_worker(LPVOID param) {
    (void)param;
    volatile uint8_t *sp_probe;
    /* Touch 4 KiB frames downward past the 256 KiB reserve floor */
    volatile uint8_t frame[320 * 1024];
    sp_probe = frame;
    for (int i = (int)sizeof(frame) - 1; i >= 0; i -= 4096) {
        sp_probe[i] = (uint8_t)(i & 0xFF);
        g_sink += sp_probe[i];
    }
    return g_sink;
}

int main(void) {
    printf("[M65_SOF_TEST] Launching intentional stack-overflow worker...\n");
    fflush(stdout);
    DWORD tid = 0;
    HANDLE hTh = CreateThread(NULL, 256U * 1024U, overflow_worker, NULL, 0, &tid);
    if (!hTh) {
        printf("[M65_SOF_TEST] FAIL CreateThread\n");
        return 1;
    }
    WaitForSingleObject(hTh, 5000);
    CloseHandle(hTh);
    printf("[M65_SOF_TEST] FAIL overflow was not caught!\n");
    return 2;
}
