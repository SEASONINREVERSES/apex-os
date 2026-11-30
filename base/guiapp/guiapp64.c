/*
 * Project Monolith: Apex — Phase 8 Standalone 64-bit Ring 3 Win32 GUI Application (GUIAPP.EXE)
 * Invokes Shadow SSDT64 (Table 1) via SYSCALL to create and render a real Ring 3 window on win32k.sys.
 */
#include "../subsys/win32_user64.h"

void __attribute__((section(".text.entry"), noreturn)) NtProcessStartup64(void) {
    WriteConsoleA("  [RING 3 GUI64] Creating Win32 Window via Shadow SSDT64 (0x1000)...\n");

    HWND hwnd = CreateWindowExA("APEX 64-BIT RING 3 GUI APP", 140, 120, 480, 220, 0x10C00000U);
    if (hwnd == 0) {
        WriteConsoleA("  [RING 3 GUI64] CreateWindowExA failed.\n");
        ExitProcess(1);
    }

    SetWindowTextLinesA(hwnd,
                        "RENDERED FROM RING 3 PE32+ VIA SYSCALL",
                        "SHADOW SSDT TABLE 1 (0x1000-0x1005)",
                        "PRESS ANY KEY ON SERIAL TO CLOSE");

    UpdateDesktopWindow();
    WriteConsoleA("  [RING 3 GUI64] Window rendered to 800x600x32 framebuffer. Press any key to exit...\n");
    (void)ReadConsoleCharA();

    DestroyWindow(hwnd);
    UpdateDesktopWindow();
    WriteConsoleA("  [RING 3 GUI64] Window destroyed cleanly. Exiting.\n");
    ExitProcess(0);
}
