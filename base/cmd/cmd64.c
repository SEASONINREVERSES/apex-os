/*
 * Project Monolith: Apex — Phase 7 Ring 3 Interactive Command Prompt (CMD.EXE)
 * Standalone 64-bit PE32+ executable running in User Mode (CPL = 3).
 * Uses kernel32/advapi32 wrappers over x86-64 SYSCALL/SYSRETQ.
 */
#include "../subsys/win32_user64.h"

static int str_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void print_u64_dec(uint64_t val) {
    char buf[24];
    int i = 0;
    if (val == 0) { WriteConsoleA("0"); return; }
    while (val > 0 && i < 23) { buf[i++] = (char)('0' + (val % 10ULL)); val /= 10ULL; }
    char out[24];
    int j = 0;
    while (i > 0) out[j++] = buf[--i];
    out[j] = '\0';
    WriteConsoleA(out);
}

static void print_u64_hex(uint64_t val) {
    static const char h[] = "0123456789ABCDEF";
    char buf[19];
    buf[0] = '0'; buf[1] = 'x';
    for (int i = 0; i < 16; ++i) {
        buf[2 + i] = h[(val >> (60 - i * 4)) & 0xFU];
    }
    buf[18] = '\0';
    WriteConsoleA(buf);
}

static size_t read_line(char *buf, size_t max_len) {
    size_t len = 0;
    for (;;) {
        char c = ReadConsoleCharA();
        if (c == '\r' || c == '\n') {
            WriteConsoleA("\n");
            buf[len] = '\0';
            return len;
        } else if ((c == '\b' || c == 0x7F) && len > 0) {
            len--;
            WriteConsoleA("\b \b");
        } else if (c >= 0x20 && c < 0x7F && len + 1 < max_len) {
            buf[len++] = c;
            char echo[2] = { c, '\0' };
            WriteConsoleA(echo);
        }
    }
}

static void cmd_ver(void) {
    WriteConsoleA("\nApex Server 2003 x64 [Version 5.2.3790]\n");
    WriteConsoleA("  Ring 3 PID        : "); print_u64_dec(GetCurrentProcessId()); WriteConsoleA("\n");
    WriteConsoleA("  Ring 3 TID        : "); print_u64_dec(GetCurrentThreadId()); WriteConsoleA("\n");
    WriteConsoleA("  PE32+ ImageBase   : "); print_u64_hex(GetModuleHandleBase()); WriteConsoleA("\n\n");
}

static void cmd_errtest(void) {
    SetLastError(0x1337BEEFU);
    WriteConsoleA("  [CMD] Testing LastErrorValue preservation across WriteConsoleA...\n");
    DWORD e1 = GetLastError();
    WriteConsoleA("  [CMD] Preserved on success (0x1337BEEF): ");
    WriteConsoleA(e1 == 0x1337BEEFU ? "PASS\n" : "FAIL\n");

    BOOL ok = WriteConsoleA((const char *)0xFFFFFFFF80100000ULL);
    DWORD e2 = GetLastError();
    WriteConsoleA("  [CMD] Kernel-ptr probe -> ERROR_NOACCESS (998): ");
    WriteConsoleA((!ok && e2 == ERROR_NOACCESS) ? "PASS\n" : "FAIL\n");
}

static void cmd_reg(void) {
    char val_buf[128];
    uint64_t len = sizeof(val_buf) - 1;
    for (size_t i = 0; i < sizeof(val_buf); ++i) val_buf[i] = 0;

    if (RegQueryValueExA("\\Registry\\Machine\\System\\CurrentControlSet\\Control",
                         "SystemStartOptions", val_buf, &len)) {
        WriteConsoleA("  HKLM\\SYSTEM\\CurrentControlSet\\Control\\SystemStartOptions = \"");
        WriteConsoleA(val_buf);
        WriteConsoleA("\"\n");
    } else {
        WriteConsoleA("  RegQueryValueExA failed (LastError=");
        print_u64_dec(GetLastError());
        WriteConsoleA(")\n");
    }
}

static void cmd_type_readme(void) {
    char file_buf[512];
    for (size_t i = 0; i < sizeof(file_buf); ++i) file_buf[i] = 0;
    NTSTATUS st = NtSyscall4(ORD64_READ_FILE_TEXT,
                             (uint64_t)(uintptr_t)"\\APEX\\README.TXT",
                             (uint64_t)(uintptr_t)file_buf,
                             sizeof(file_buf) - 1,
                             0);
    if (st >= 0) {
        WriteConsoleA(file_buf);
        WriteConsoleA("\n");
    } else {
        WriteConsoleA("  File not found: \\APEX\\README.TXT\n");
    }
}

void __attribute__((section(".text.entry"), noreturn)) NtProcessStartup64(void) {
    WriteConsoleA("\nApex Server 2003 x64 Command Processor [Version 5.2.3790]\n");
    WriteConsoleA("Running in Ring 3 (CPL = 3) via PE32+ Loader + SYSCALL.\n");
    WriteConsoleA("Type 'help' for commands or 'exit' to return to kernel.\n\n");

    char line[64];
    for (;;) {
        WriteConsoleA("C:\\APEX> ");
        size_t len = read_line(line, sizeof(line));
        if (len == 0) continue;

        if (str_eq(line, "help")) {
            WriteConsoleA("Commands: help, ver, dir, type, reg, errtest, uptime, exit\n");
        } else if (str_eq(line, "ver")) {
            cmd_ver();
        } else if (str_eq(line, "dir")) {
            NtSyscall4(ORD64_LIST_DIRECTORY, (uint64_t)(uintptr_t)"\\APEX", 0, 0, 0);
        } else if (str_eq(line, "type")) {
            cmd_type_readme();
        } else if (str_eq(line, "reg")) {
            cmd_reg();
        } else if (str_eq(line, "errtest")) {
            cmd_errtest();
        } else if (str_eq(line, "uptime")) {
            WriteConsoleA("  System Ticks (100 Hz): ");
            print_u64_dec(GetTickCount64());
            WriteConsoleA("\n");
        } else if (str_eq(line, "exit")) {
            WriteConsoleA("Exiting Ring 3 CMD.EXE...\n");
            ExitProcess(0);
        } else {
            WriteConsoleA("'");
            WriteConsoleA(line);
            WriteConsoleA("' is not recognized as an internal command.\n");
        }
    }
}
