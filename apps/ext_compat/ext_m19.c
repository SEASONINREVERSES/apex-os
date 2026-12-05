#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE            ((uint32_t)-11)
#define STD_ERROR_HANDLE             ((uint32_t)-12)
#define MEM_COMMIT                   0x00001000U
#define MEM_RESERVE                  0x00002000U
#define MEM_RELEASE                  0x00008000U
#define PAGE_READWRITE               0x04U
#define FILE_TYPE_PIPE               3U
#define HANDLE_FLAG_INHERIT          0x00000001U
#define STARTF_USESTDHANDLES         0x00000100U
#define INFINITE_WAIT                0xFFFFFFFFU
#define WAIT_OBJECT_0                0U

#define ERROR_FILE_NOT_FOUND         2U
#define ERROR_INVALID_HANDLE         6U
#define ERROR_BROKEN_PIPE            109U

#define SYSCALL64_QUERY_PROC_INFO    0x001DULL
#define APEX64_PROC_INFO_ACTIVE_PFN  0ULL
#define APEX64_PROC_INFO_CR3         1ULL
#define APEX64_PROC_INFO_XCR3_SWITCH 2ULL
#define APEX64_PROC_INFO_PIPE_BLK_WR 3ULL
#define APEX64_PROC_INFO_PIPE_BLK_RD 4ULL
#define APEX64_PROC_INFO_PIPE_BUFSZ  5ULL

typedef struct _SEC_ATTR64 {
    uint32_t nLength;
    uint32_t Pad0;
    void    *lpSecurityDescriptor;
    int32_t  bInheritHandle;
    uint32_t Pad1;
} SEC_ATTR64;

typedef struct _SI64A {
    uint32_t cb;
    uint32_t Pad0;
    char    *lpReserved;
    char    *lpDesktop;
    char    *lpTitle;
    uint32_t dwX;
    uint32_t dwY;
    uint32_t dwXSize;
    uint32_t dwYSize;
    uint32_t dwXCountChars;
    uint32_t dwYCountChars;
    uint32_t dwFillAttribute;
    uint32_t dwFlags;
    uint16_t wShowWindow;
    uint16_t cbReserved2;
    uint32_t Pad1;
    uint8_t *lpReserved2;
    void    *hStdInput;
    void    *hStdOutput;
    void    *hStdError;
} SI64A;

typedef struct _PI64 {
    void    *hProcess;
    void    *hThread;
    uint32_t dwProcessId;
    uint32_t dwThreadId;
} PI64;

_Static_assert(sizeof(SEC_ATTR64) == 24, "SEC_ATTR64 size mismatch");
_Static_assert(sizeof(SI64A) == 104, "SI64A size mismatch");
_Static_assert(sizeof(PI64) == 24, "PI64 size mismatch");

__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const void *buf, uint32_t n, uint32_t *w, void *res);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetLastError(void);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetCurrentProcessId(void);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetFileType(void *h);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ReadFile(void *h, void *buf, uint32_t n, uint32_t *got, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CloseHandle(void *h);
__declspec(dllimport) void *   __attribute__((ms_abi)) VirtualAlloc(void *addr, size_t sz, uint32_t type, uint32_t prot);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) VirtualFree(void *addr, size_t sz, uint32_t type);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreatePipe(void **hRd, void **hWr, SEC_ATTR64 *sa, uint32_t sz);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetHandleInformation(void *h, uint32_t mask, uint32_t flags);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreateProcessA(const char *app, char *cmd, void *pa, void *ta, int32_t inh, uint32_t flags, void *env, const char *cwd, SI64A *si, PI64 *pi);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) WaitForSingleObject(void *h, uint32_t ms);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) GetExitCodeProcess(void *h, uint32_t *code);
__declspec(dllimport) void     __attribute__((ms_abi)) ExitProcess(uint32_t code);

static uint8_t g_Capture[16384];

static void zero_mem(void *p, size_t n) {
    uint8_t *b = (uint8_t *)p;
    for (size_t i = 0; i < n; ++i) b[i] = 0U;
}

static void write_str(const char *s) {
    void *h = GetStdHandle(STD_OUTPUT_HANDLE);
    uint32_t n = 0;
    while (s[n]) n++;
    uint32_t w = 0;
    WriteConsoleA(h, s, n, &w, NULL);
}

static void write_u64(uint64_t v) {
    char buf[24];
    uint32_t n = 0;
    if (v == 0ULL) { write_str("0"); return; }
    while (v > 0ULL && n < sizeof(buf)) {
        buf[n++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    char out[24];
    for (uint32_t i = 0; i < n; ++i) out[i] = buf[n - 1U - i];
    out[n] = '\0';
    write_str(out);
}

static void write_hex64(uint64_t v) {
    static const char hx[] = "0123456789ABCDEF";
    char buf[19];
    buf[0] = '0'; buf[1] = 'x';
    for (int i = 0; i < 16; ++i) buf[2 + i] = hx[(v >> ((15 - i) * 4)) & 0xFULL];
    buf[18] = '\0';
    write_str(buf);
}

static void fail_at(const char *tag, uint64_t a, uint64_t b) {
    write_str("[EXTM19] FAIL ");
    write_str(tag);
    write_str(" a=");
    write_hex64(a);
    write_str(" b=");
    write_hex64(b);
    write_str("\n");
    ExitProcess(1U);
}

static uint64_t query_info(uint64_t kind, uint64_t arg) {
    uint64_t val = 0ULL;
    int64_t ret;
    register uint64_t r10 __asm__("r10") = kind;
    register uint64_t rdx __asm__("rdx") = arg;
    register uint64_t r8  __asm__("r8")  = (uint64_t)(uintptr_t)&val;
    register uint64_t r9  __asm__("r9")  = 0ULL;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(SYSCALL64_QUERY_PROC_INFO), "r"(r10), "r"(rdx), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    if (ret < 0) fail_at("query_info", kind, (uint64_t)ret);
    return val;
}

static int str_contains(const char *hay, const char *needle) {
    for (uint32_t i = 0; hay[i]; ++i) {
        uint32_t j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (needle[j] == '\0') return 1;
    }
    return 0;
}

static int parse_hex_after(const char *hay, const char *prefix, uint64_t *out) {
    for (uint32_t i = 0; hay[i]; ++i) {
        uint32_t j = 0;
        while (prefix[j] && hay[i + j] == prefix[j]) j++;
        if (prefix[j] == '\0') {
            const char *p = hay + i + j;
            if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
            uint64_t v = 0ULL;
            uint32_t digs = 0U;
            while (digs < 16U) {
                char c = p[digs];
                uint64_t nib;
                if (c >= '0' && c <= '9') nib = (uint64_t)(c - '0');
                else if (c >= 'A' && c <= 'F') nib = (uint64_t)(c - 'A' + 10);
                else if (c >= 'a' && c <= 'f') nib = (uint64_t)(c - 'a' + 10);
                else break;
                v = (v << 4) | nib;
                digs++;
            }
            if (digs == 0U) return 0;
            *out = v;
            return 1;
        }
    }
    return 0;
}

static uint8_t expected_stream_byte(uint32_t idx) {
    if ((idx % 64U) == 63U) return (uint8_t)'\n';
    return (uint8_t)('A' + ((idx * 5U + (idx >> 6)) % 26U));
}

static int run_child_capture(const char *app, char *cmd, uint32_t chunk_sz,
                             uint32_t *out_len, uint32_t *out_exit, uint32_t *out_pid,
                             uint64_t *out_blk_wr) {
    SEC_ATTR64 sa;
    zero_mem(&sa, sizeof(sa));
    sa.nLength = (uint32_t)sizeof(sa);
    sa.bInheritHandle = 1;

    void *hRd = NULL;
    void *hWr = NULL;
    if (!CreatePipe(&hRd, &hWr, &sa, 0U)) return 0;
    if (GetFileType(hRd) != FILE_TYPE_PIPE || GetFileType(hWr) != FILE_TYPE_PIPE) {
        CloseHandle(hRd);
        CloseHandle(hWr);
        return 0;
    }
    if (!SetHandleInformation(hRd, HANDLE_FLAG_INHERIT, 0U)) {
        CloseHandle(hRd);
        CloseHandle(hWr);
        return 0;
    }

    SI64A si;
    PI64  pi;
    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb         = (uint32_t)sizeof(si);
    si.dwFlags    = STARTF_USESTDHANDLES;
    si.hStdOutput = hWr;
    si.hStdError  = GetStdHandle(STD_ERROR_HANDLE);

    if (!CreateProcessA(app, cmd, NULL, NULL, 1, 0U, NULL, NULL, &si, &pi)) {
        CloseHandle(hRd);
        CloseHandle(hWr);
        return 0;
    }
    /* Parent closes its copy of write end so child exit yields clean EOF */
    if (!CloseHandle(hWr)) {
        CloseHandle(hRd);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }

    uint32_t total = 0U;
    for (;;) {
        uint32_t cap = (uint32_t)(sizeof(g_Capture) - 1U) - total;
        uint32_t req = (cap < chunk_sz) ? cap : chunk_sz;
        if (req == 0U) {
            uint8_t sink[16];
            uint32_t got = 0U;
            if (!ReadFile(hRd, sink, sizeof(sink), &got, NULL)) {
                if (GetLastError() == ERROR_BROKEN_PIPE && got == 0U) break;
                CloseHandle(hRd);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                return 0;
            }
            continue;
        }
        uint32_t got = 0U;
        if (!ReadFile(hRd, g_Capture + total, req, &got, NULL)) {
            uint32_t err = GetLastError();
            if (err == ERROR_BROKEN_PIPE && got == 0U) break;
            CloseHandle(hRd);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return 0;
        }
        total += got;
    }
    g_Capture[total] = 0U;

    uint64_t blk_wr = query_info(APEX64_PROC_INFO_PIPE_BLK_WR, (uint64_t)(uintptr_t)hRd);
    if (!CloseHandle(hRd)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }
    if (WaitForSingleObject(pi.hProcess, INFINITE_WAIT) != WAIT_OBJECT_0) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }
    uint32_t code = 0xFFFFFFFFU;
    if (!GetExitCodeProcess(pi.hProcess, &code)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }
    if (!CloseHandle(pi.hThread) || !CloseHandle(pi.hProcess)) return 0;

    if (out_len)    *out_len    = total;
    if (out_exit)   *out_exit   = code;
    if (out_pid)    *out_pid    = pi.dwProcessId;
    if (out_blk_wr) *out_blk_wr = blk_wr;
    return 1;
}

void __attribute__((ms_abi)) mainCRTStartup(void) {
    uint64_t parent_cr3 = query_info(APEX64_PROC_INFO_CR3, 0ULL);
    uint32_t parent_pid = GetCurrentProcessId();
    uint64_t pipe_bufsz = query_info(APEX64_PROC_INFO_PIPE_BUFSZ, 0ULL);
    if (parent_cr3 == 0ULL || pipe_bufsz != 2048ULL) {
        fail_at("init_info", parent_cr3, pipe_bufsz);
    }

    /* 1. Dual-CR3 process isolation test */
    void *va_same = VirtualAlloc((void *)(uintptr_t)0x0000000130000000ULL, 4096U,
                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    void *va_priv = VirtualAlloc((void *)(uintptr_t)0x0000000131000000ULL, 4096U,
                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if ((uint64_t)(uintptr_t)va_same != 0x0000000130000000ULL ||
        (uint64_t)(uintptr_t)va_priv != 0x0000000131000000ULL) {
        fail_at("iso_alloc", (uint64_t)(uintptr_t)va_same, (uint64_t)(uintptr_t)va_priv);
    }
    volatile uint64_t *p_same = (volatile uint64_t *)va_same;
    volatile uint64_t *p_priv = (volatile uint64_t *)va_priv;
    *p_same = 0xCAFEBABE19000001ULL;
    *p_priv = 0x1122334455667788ULL;

    static char cmd_iso[] = "EXTM19C.EXE --iso";
    uint32_t iso_len = 0, iso_exit = 99, iso_pid = 0;
    if (!run_child_capture("\\APEX\\EXTM19C.EXE", cmd_iso, 256U, &iso_len, &iso_exit, &iso_pid, NULL)) {
        fail_at("iso_run", GetLastError(), 0ULL);
    }
    uint64_t child_cr3 = 0ULL;
    if (iso_exit != 0U || iso_pid == 0U || iso_pid == parent_pid ||
        !parse_hex_after((const char *)g_Capture, "CR3=", &child_cr3) ||
        child_cr3 == 0ULL || child_cr3 == parent_cr3 ||
        !str_contains((const char *)g_Capture, "VQ=0 ZERO=1 WR=1")) {
        fail_at("iso_check", child_cr3, iso_exit);
    }
    if (*p_same != 0xCAFEBABE19000001ULL || *p_priv != 0x1122334455667788ULL) {
        fail_at("iso_leak", *p_same, *p_priv);
    }
    if (!VirtualFree(va_same, 0U, MEM_RELEASE) || !VirtualFree(va_priv, 0U, MEM_RELEASE)) {
        fail_at("iso_free", 0ULL, 0ULL);
    }

    /* 2. Argument passing + lpApplicationName=NULL first-token resolution + stdout capture */
    static char cmd_echo[] = "\\APEX\\EXTM19C.EXE --echo alpha beta-19 gamma";
    uint32_t echo_len = 0, echo_exit = 99;
    if (!run_child_capture(NULL, cmd_echo, 64U, &echo_len, &echo_exit, NULL, NULL)) {
        fail_at("echo_run", GetLastError(), 0ULL);
    }
    const char *exp_echo = "ECHO:alpha beta-19 gamma\n";
    uint32_t exp_echo_len = 0;
    while (exp_echo[exp_echo_len]) exp_echo_len++;
    if (echo_exit != 0U || echo_len != exp_echo_len) {
        fail_at("echo_len", echo_len, echo_exit);
    }
    for (uint32_t i = 0; i < exp_echo_len; ++i) {
        if (g_Capture[i] != (uint8_t)exp_echo[i]) fail_at("echo_byte", i, g_Capture[i]);
    }

    /* 3. Payload > pipe_buffer (12,288 B = 6x 2,048 B) blocking test under timer preemption */
    uint64_t xcr3_before = query_info(APEX64_PROC_INFO_XCR3_SWITCH, 0ULL);
    static char cmd_stream[] = "EXTM19C.EXE --stream 12288";
    uint32_t st_len = 0, st_exit = 99;
    uint64_t st_blk_wr = 0ULL;
    if (!run_child_capture("\\APEX\\EXTM19C.EXE", cmd_stream, 512U, &st_len, &st_exit, NULL, &st_blk_wr)) {
        fail_at("stream_run", GetLastError(), 0ULL);
    }
    uint64_t xcr3_after = query_info(APEX64_PROC_INFO_XCR3_SWITCH, 0ULL);
    if (st_exit != 0U || st_len != 12288U) {
        fail_at("stream_len", st_len, st_exit);
    }
    for (uint32_t i = 0; i < 12288U; ++i) {
        uint8_t exp = expected_stream_byte(i);
        if (g_Capture[i] != exp) fail_at("stream_byte", i, ((uint64_t)exp << 8) | g_Capture[i]);
    }
    uint64_t xcr3_delta = xcr3_after - xcr3_before;
    if (st_blk_wr == 0ULL || xcr3_delta < 2ULL) {
        fail_at("stream_preempt", st_blk_wr, xcr3_delta);
    }

    /* 4. Nonzero exit status retrieval + double-close invalid handle check */
    SI64A si4;
    PI64  pi4;
    zero_mem(&si4, sizeof(si4));
    zero_mem(&pi4, sizeof(pi4));
    si4.cb = (uint32_t)sizeof(si4);
    static char cmd_ex42[] = "EXTM19C.EXE --exit 42";
    if (!CreateProcessA("\\APEX\\EXTM19C.EXE", cmd_ex42, NULL, NULL, 0, 0U, NULL, NULL, &si4, &pi4)) {
        fail_at("exit42_spawn", GetLastError(), 0ULL);
    }
    if (WaitForSingleObject(pi4.hProcess, INFINITE_WAIT) != WAIT_OBJECT_0) {
        fail_at("exit42_wait", GetLastError(), 0ULL);
    }
    uint32_t ex42 = 0U;
    if (!GetExitCodeProcess(pi4.hProcess, &ex42) || ex42 != 42U) {
        fail_at("exit42_code", ex42, GetLastError());
    }
    if (!CloseHandle(pi4.hThread) || !CloseHandle(pi4.hProcess)) {
        fail_at("exit42_close", GetLastError(), 0ULL);
    }
    if (CloseHandle(pi4.hProcess) || GetLastError() != ERROR_INVALID_HANDLE) {
        fail_at("exit42_dblclose", GetLastError(), 0ULL);
    }

    /* 5. Repeated child launches verifying 0 leaked PFN frames */
    uint64_t pfn_base = query_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
    for (uint32_t iter = 0; iter < 3U; ++iter) {
        static char cmd_rep[] = "EXTM19C.EXE --echo repeat-0";
        cmd_rep[26] = (char)('1' + iter);
        uint32_t rlen = 0, rex = 99;
        if (!run_child_capture("\\APEX\\EXTM19C.EXE", cmd_rep, 128U, &rlen, &rex, NULL, NULL) ||
            rex != 0U || rlen != 14U) {
            fail_at("repeat_run", iter, rex);
        }
        uint64_t pfn_now = query_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
        if (pfn_now != pfn_base) {
            fail_at("repeat_leak", pfn_base, pfn_now);
        }
    }

    /* 6. Error paths: missing executable (ERROR_FILE_NOT_FOUND=2) & non-inheritable pipe reject */
    SI64A si_err;
    PI64  pi_err;
    zero_mem(&si_err, sizeof(si_err));
    zero_mem(&pi_err, sizeof(pi_err));
    si_err.cb = (uint32_t)sizeof(si_err);
    if (CreateProcessA("\\APEX\\NOEXIST9.EXE", NULL, NULL, NULL, 0, 0U, NULL, NULL, &si_err, &pi_err) ||
        GetLastError() != ERROR_FILE_NOT_FOUND) {
        fail_at("missing_exe", GetLastError(), 0ULL);
    }
    void *nhRd = NULL, *nhWr = NULL;
    if (!CreatePipe(&nhRd, &nhWr, NULL, 0U)) {
        fail_at("noninh_pipe", GetLastError(), 0ULL);
    }
    si_err.dwFlags    = STARTF_USESTDHANDLES;
    si_err.hStdOutput = nhWr;
    static char cmd_ni[] = "EXTM19C.EXE --exit 0";
    if (CreateProcessA("\\APEX\\EXTM19C.EXE", cmd_ni, NULL, NULL, 1, 0U, NULL, NULL, &si_err, &pi_err) ||
        GetLastError() != ERROR_INVALID_HANDLE) {
        fail_at("noninh_reject", GetLastError(), 0ULL);
    }
    if (!CloseHandle(nhRd) || !CloseHandle(nhWr)) {
        fail_at("noninh_close", GetLastError(), 0ULL);
    }
    uint64_t pfn_final = query_info(APEX64_PROC_INFO_ACTIVE_PFN, 0ULL);
    if (pfn_final != pfn_base) {
        fail_at("err_leak", pfn_base, pfn_final);
    }

    write_str("[EXTM19] Telemetry: parent_cr3=");
    write_hex64(parent_cr3);
    write_str(" child_cr3=");
    write_hex64(child_cr3);
    write_str(" blk_wr=");
    write_u64(st_blk_wr);
    write_str(" xcr3_sw=");
    write_u64(xcr3_delta);
    write_str(" pfn=");
    write_u64(pfn_base);
    write_str("->");
    write_u64(pfn_final);
    write_str("\n");

    write_str("[EXTM19] Child processes & redirected stdout PASS (iso=dual_cr3, echo=OK, stream=12288B>2048B, exit=42, repeat=3x, missing=ERR2, leaked_pfn=0)\n");
    ExitProcess(0U);
}
