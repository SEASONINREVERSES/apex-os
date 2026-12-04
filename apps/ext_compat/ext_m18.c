#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE       ((uint32_t)-11)
#define INVALID_HANDLE_VALUE    ((void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL)
#define GENERIC_READ            0x80000000U
#define GENERIC_WRITE           0x40000000U
#define CREATE_NEW              1U
#define CREATE_ALWAYS           2U
#define OPEN_EXISTING           3U
#define TRUNCATE_EXISTING       5U
#define FILE_ATTRIBUTE_NORMAL   0x80U

#define ERROR_FILE_NOT_FOUND    2U
#define ERROR_PATH_NOT_FOUND    3U
#define ERROR_INVALID_HANDLE    6U
#define ERROR_WRITE_FAULT       29U
#define ERROR_NOT_SUPPORTED     50U
#define ERROR_FILE_EXISTS       80U
#define ERROR_DISK_FULL         112U

#define SYSCALL64_FS_INJECT_FAIL 0x0019ULL

__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const void *buf, uint32_t n, uint32_t *w, void *res);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetLastError(void);
__declspec(dllimport) void     __attribute__((ms_abi)) ExitProcess(uint32_t code);
__declspec(dllimport) char *   __attribute__((ms_abi)) GetCommandLineA(void);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateFileA(const char *fn, uint32_t acc, uint32_t share, void *sa, uint32_t disp, uint32_t attr, void *tmpl);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ReadFile(void *h, void *buf, uint32_t n, uint32_t *got, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteFile(void *h, const void *buf, uint32_t n, uint32_t *wr, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CloseHandle(void *h);

static uint8_t g_OutBuf[10000];
static uint8_t g_ReadBuf[10240];
static uint8_t g_OvrBig[9000];
static uint8_t g_OvrSmall[128];

static void write_str(const char *s) {
    void *h = GetStdHandle(STD_OUTPUT_HANDLE);
    uint32_t len = 0;
    while (s[len]) len++;
    uint32_t w = 0;
    WriteConsoleA(h, s, len, &w, NULL);
}

static void write_hex(uint64_t v) {
    static const char hx[] = "0123456789ABCDEF";
    char buf[19];
    buf[0] = '0'; buf[1] = 'x';
    for (int i = 0; i < 16; ++i) buf[2 + i] = hx[(v >> ((15 - i) * 4)) & 0xFULL];
    buf[18] = '\0';
    write_str(buf);
}

static int64_t raw_syscall1(uint64_t num, uint64_t a0) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = 0;
    register uint64_t r8  __asm__("r8")  = 0;
    register uint64_t r9  __asm__("r9")  = 0;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(num), "r"(r10), "r"(rdx), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    return ret;
}

static void fill_expected_patterns(void) {
    for (uint32_t i = 0; i < 10000U; ++i) {
        if ((i % 64U) == 63U) g_OutBuf[i] = (uint8_t)'\n';
        else g_OutBuf[i] = (uint8_t)('A' + ((i * 7U + (i >> 8)) % 26U));
    }
    for (uint32_t i = 0; i < 9000U; ++i) {
        g_OvrBig[i] = (uint8_t)('a' + (i % 26U));
    }
    for (uint32_t i = 0; i < 128U; ++i) {
        g_OvrSmall[i] = (uint8_t)('0' + (i % 10U));
    }
}

static int str_contains(const char *hay, const char *needle) {
    if (!hay || !needle) return 0;
    for (uint32_t i = 0; hay[i]; ++i) {
        uint32_t j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (needle[j] == '\0') return 1;
    }
    return 0;
}

static int verify_file_exact(const char *path, const uint8_t *exp, uint32_t exp_len) {
    void *h = CreateFileA(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint32_t total = 0;
    for (;;) {
        uint32_t chunk_req = (sizeof(g_ReadBuf) - total > 1024U) ? 1024U : (uint32_t)(sizeof(g_ReadBuf) - total);
        if (chunk_req == 0U) break;
        uint32_t got = 0;
        if (!ReadFile(h, g_ReadBuf + total, chunk_req, &got, NULL)) {
            CloseHandle(h);
            return 0;
        }
        if (got == 0U) break;
        total += got;
    }
    /* Verify immediate EOF */
    uint8_t extra = 0;
    uint32_t got_eof = 1U;
    int32_t eof_ok = ReadFile(h, &extra, 1U, &got_eof, NULL);
    CloseHandle(h);
    if (!eof_ok || got_eof != 0U || total != exp_len) return 0;
    for (uint32_t i = 0; i < exp_len; ++i) {
        if (g_ReadBuf[i] != exp[i]) return 0;
    }
    return 1;
}

void mainCRTStartup(void) {
    fill_expected_patterns();
    static const uint8_t kInjBaseline[16] = "BASELINE-M18-OK\n";

    const char *cmd = GetCommandLineA();
    if (str_contains(cmd, "--verify-persist")) {
        if (!verify_file_exact("\\APEX\\M18OUT.TXT", g_OutBuf, 10000U)) {
            write_str("[EXTM18_PERSIST] FAIL: M18OUT.TXT mismatch\n");
            ExitProcess(21U);
        }
        if (!verify_file_exact("\\APEX\\M18OVR.TXT", g_OvrSmall, 128U)) {
            write_str("[EXTM18_PERSIST] FAIL: M18OVR.TXT mismatch\n");
            ExitProcess(22U);
        }
        if (!verify_file_exact("\\APEX\\M18ZERO.TXT", NULL, 0U)) {
            write_str("[EXTM18_PERSIST] FAIL: M18ZERO.TXT mismatch\n");
            ExitProcess(23U);
        }
        if (!verify_file_exact("\\APEX\\M18INJ.TXT", kInjBaseline, 16U)) {
            write_str("[EXTM18_PERSIST] FAIL: M18INJ.TXT mismatch\n");
            ExitProcess(24U);
        }
        write_str("[EXTM18_PERSIST] Fresh-boot FAT32 persistence PASS (M18OUT=10000B, M18OVR=128B, M18ZERO=0B, M18INJ=16B)\n");
        ExitProcess(0U);
    }

    /* 1. Multi-cluster create, sequential chunked write (3000 + 4000 + 3000 = 10000B), close, reopen & verify */
    void *hOut = CreateFileA("\\APEX\\M18OUT.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hOut == INVALID_HANDLE_VALUE) {
        write_str("[EXTM18] FAIL: create M18OUT.TXT err="); write_hex(GetLastError()); write_str("\n");
        ExitProcess(1U);
    }
    uint32_t w1 = 0, w2 = 0, w3 = 0;
    if (!WriteFile(hOut, g_OutBuf, 3000U, &w1, NULL) || w1 != 3000U ||
        !WriteFile(hOut, g_OutBuf + 3000U, 4000U, &w2, NULL) || w2 != 4000U ||
        !WriteFile(hOut, g_OutBuf + 7000U, 3000U, &w3, NULL) || w3 != 3000U) {
        write_str("[EXTM18] FAIL: write M18OUT.TXT err="); write_hex(GetLastError()); write_str("\n");
        CloseHandle(hOut);
        ExitProcess(2U);
    }
    if (!CloseHandle(hOut)) {
        write_str("[EXTM18] FAIL: close M18OUT.TXT\n");
        ExitProcess(3U);
    }
    if (!verify_file_exact("\\APEX\\M18OUT.TXT", g_OutBuf, 10000U)) {
        write_str("[EXTM18] FAIL: verify M18OUT.TXT\n");
        ExitProcess(4U);
    }

    /* 2. Multi-cluster overwrite/truncation (CREATE_ALWAYS: 9000B -> 128B, reclaiming clusters) */
    void *hOvr = CreateFileA("\\APEX\\M18OVR.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    uint32_t wBig = 0;
    if (hOvr == INVALID_HANDLE_VALUE || !WriteFile(hOvr, g_OvrBig, 9000U, &wBig, NULL) || wBig != 9000U || !CloseHandle(hOvr)) {
        write_str("[EXTM18] FAIL: initial 9000B M18OVR.TXT\n");
        ExitProcess(5U);
    }
    hOvr = CreateFileA("\\APEX\\M18OVR.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    uint32_t wSmall = 0;
    if (hOvr == INVALID_HANDLE_VALUE || !WriteFile(hOvr, g_OvrSmall, 128U, &wSmall, NULL) || wSmall != 128U || !CloseHandle(hOvr)) {
        write_str("[EXTM18] FAIL: truncate 128B M18OVR.TXT\n");
        ExitProcess(6U);
    }
    if (!verify_file_exact("\\APEX\\M18OVR.TXT", g_OvrSmall, 128U)) {
        write_str("[EXTM18] FAIL: verify M18OVR.TXT\n");
        ExitProcess(7U);
    }

    /* 3. 0-byte file creation (CREATE_NEW), close, reopen, verify 0B + immediate EOF */
    void *hZero = CreateFileA("\\APEX\\M18ZERO.TXT", GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hZero == INVALID_HANDLE_VALUE || !CloseHandle(hZero)) {
        write_str("[EXTM18] FAIL: create M18ZERO.TXT err="); write_hex(GetLastError()); write_str("\n");
        ExitProcess(8U);
    }
    if (!verify_file_exact("\\APEX\\M18ZERO.TXT", NULL, 0U)) {
        write_str("[EXTM18] FAIL: verify M18ZERO.TXT\n");
        ExitProcess(9U);
    }

    /* 4. Negative & error-path tests */
    void *hDup = CreateFileA("\\APEX\\M18ZERO.TXT", GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hDup != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_EXISTS) {
        write_str("[EXTM18] FAIL: CREATE_NEW duplicate check err="); write_hex(GetLastError()); write_str("\n");
        ExitProcess(10U);
    }
    void *hBadDir = CreateFileA("\\NOEXIST\\FOO.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hBadDir != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PATH_NOT_FOUND) {
        write_str("[EXTM18] FAIL: nonexistent path check err="); write_hex(GetLastError()); write_str("\n");
        ExitProcess(11U);
    }
    void *hBadDisp = CreateFileA("\\APEX\\M18BAD.TXT", GENERIC_WRITE, 0, NULL, 99U, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hBadDisp != INVALID_HANDLE_VALUE || GetLastError() != ERROR_NOT_SUPPORTED) {
        write_str("[EXTM18] FAIL: unsupported mode check err="); write_hex(GetLastError()); write_str("\n");
        ExitProcess(12U);
    }
    uint32_t dummy_n = 0;
    if (WriteFile((void *)(uintptr_t)0xDEADULL, g_OvrSmall, 16U, &dummy_n, NULL) != 0 || GetLastError() != ERROR_INVALID_HANDLE ||
        ReadFile((void *)(uintptr_t)0xDEADULL, g_ReadBuf, 16U, &dummy_n, NULL) != 0 || GetLastError() != ERROR_INVALID_HANDLE ||
        CloseHandle((void *)(uintptr_t)0xDEADULL) != 0 || GetLastError() != ERROR_INVALID_HANDLE) {
        write_str("[EXTM18] FAIL: invalid handle checks\n");
        ExitProcess(13U);
    }
    void *hFull = CreateFileA("\\APEX\\M18FULL.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFull == INVALID_HANDLE_VALUE) {
        write_str("[EXTM18] FAIL: open M18FULL.TXT\n");
        ExitProcess(14U);
    }
    uint32_t wFull = 0;
    int32_t full_rc = WriteFile(hFull, g_OutBuf, 300000U, &wFull, NULL);
    uint32_t full_err = GetLastError();
    CloseHandle(hFull);
    if (full_rc != 0 || full_err != ERROR_DISK_FULL) {
        write_str("[EXTM18] FAIL: disk-full/limit check err="); write_hex(full_err); write_str("\n");
        ExitProcess(15U);
    }

    /* 5. Injected write failure test: baseline file must remain intact on failed write */
    void *hInj = CreateFileA("\\APEX\\M18INJ.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    uint32_t wBase = 0;
    if (hInj == INVALID_HANDLE_VALUE || !WriteFile(hInj, kInjBaseline, 16U, &wBase, NULL) || wBase != 16U || !CloseHandle(hInj)) {
        write_str("[EXTM18] FAIL: baseline M18INJ.TXT\n");
        ExitProcess(16U);
    }
    hInj = CreateFileA("\\APEX\\M18INJ.TXT", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hInj == INVALID_HANDLE_VALUE) {
        write_str("[EXTM18] FAIL: reopen M18INJ.TXT\n");
        ExitProcess(17U);
    }
    /* Arm fault injection on the next sector write inside Fat32WriteWholeFile */
    raw_syscall1(SYSCALL64_FS_INJECT_FAIL, 1ULL);
    uint32_t wInj = 0;
    int32_t inj_rc = WriteFile(hInj, g_OutBuf, 5000U, &wInj, NULL);
    uint32_t inj_err = GetLastError();
    raw_syscall1(SYSCALL64_FS_INJECT_FAIL, 0ULL);
    CloseHandle(hInj);
    if (inj_rc != 0 || inj_err != ERROR_WRITE_FAULT) {
        write_str("[EXTM18] FAIL: injected write failure did not return ERROR_WRITE_FAULT err="); write_hex(inj_err); write_str("\n");
        ExitProcess(18U);
    }
    if (!verify_file_exact("\\APEX\\M18INJ.TXT", kInjBaseline, 16U)) {
        write_str("[EXTM18] FAIL: baseline M18INJ.TXT corrupted after injected write failure\n");
        ExitProcess(19U);
    }

    write_str("[EXTM18] Writable FAT32 PASS (multi_cluster=10000B, overwrite=128B, zero=0B, errors=OK, inject_fail=OK)\n");
    ExitProcess(0U);
}
