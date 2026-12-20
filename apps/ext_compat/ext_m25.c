/*
 * Apex OS Milestone 25 — External PE32+ Filesystem Namespace Test Suite (EXTM25.EXE)
 *
 * Built with x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin
 * dynamically importing KERNEL32.DLL only.
 *
 * Modes:
 *   (default, Boot 1)  Exercises full-volume strict 8.3 FAT32 namespace:
 *                      [M25_DIR], [M25_CWD], [M25_SEEK], [M25_RENAME],
 *                      [M25_ENUM], [M25_FAULT], [M25_CRT] (spawns EXTM25C.EXE),
 *                      [M25_XXD_SUB] (spawns unmodified XXD.EXE in C:\WORK\SUB2),
 *                      and [EXTM25] zero-leak summary.
 *   --verify-persist   (Boot 2, fresh kernel boot against mutated disk image)
 *                      Verifies persisted bytes, moved subdirectory '..' parent,
 *                      directory enumeration, and absence of deleted/rolled-back
 *                      entries, emitting [EXTM25_PERSIST].
 */
#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE         0xFFFFFFF5U
#define INVALID_HANDLE_VALUE      ((void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL)
#define INVALID_FILE_ATTRIBUTES   0xFFFFFFFFU
#define INVALID_SET_FILE_POINTER  0xFFFFFFFFU

#define GENERIC_READ              0x80000000U
#define GENERIC_WRITE             0x40000000U
#define FILE_APPEND_DATA          0x00000004U

#define CREATE_NEW                1U
#define CREATE_ALWAYS             2U
#define OPEN_EXISTING             3U
#define OPEN_ALWAYS               4U
#define TRUNCATE_EXISTING         5U

#define FILE_BEGIN                0U
#define FILE_CURRENT              1U
#define FILE_END                  2U

#define FILE_ATTRIBUTE_DIRECTORY  0x00000010U
#define MOVEFILE_REPLACE_EXISTING 0x00000001U

#define ERROR_FILE_NOT_FOUND      2U
#define ERROR_PATH_NOT_FOUND      3U
#define ERROR_ACCESS_DENIED       5U
#define ERROR_INVALID_HANDLE      6U
#define ERROR_NO_MORE_FILES       18U
#define ERROR_WRITE_FAULT         29U
#define ERROR_SHARING_VIOLATION   32U
#define ERROR_NOT_SUPPORTED       50U
#define ERROR_INVALID_PARAMETER   87U
#define ERROR_NEGATIVE_SEEK       131U
#define ERROR_DIR_NOT_EMPTY       145U
#define ERROR_ALREADY_EXISTS      183U
#define ERROR_DIRECTORY           267U

#define WAIT_OBJECT_0             0U
#define INFINITE                  0xFFFFFFFFU

#define SYSCALL64_FS_INJECT_FAIL     0x0019ULL
#define SYSCALL64_QUERY_PROC_INFO    0x001DULL
#define APEX64_PROC_INFO_ACTIVE_PFN  0ULL
#define APEX64_PROC_INFO_OPEN_FILES  6ULL
#define APEX64_PROC_INFO_ACTIVE_PIPES 7ULL
#define APEX64_PROC_INFO_ACTIVE_PROCS 8ULL
#define APEX64_PROC_INFO_ACTIVE_SYNC  9ULL
#define APEX64_PROC_INFO_ACTIVE_FINDS 13ULL

typedef struct _WIN32_FIND_DATAA {
    uint32_t dwFileAttributes;
    uint32_t ftCreationTime[2];
    uint32_t ftLastAccessTime[2];
    uint32_t ftLastWriteTime[2];
    uint32_t nFileSizeHigh;
    uint32_t nFileSizeLow;
    uint32_t dwReserved0;
    uint32_t dwReserved1;
    char     cFileName[260];
    char     cAlternateFileName[14];
    uint16_t Pad0;
} WIN32_FIND_DATAA;

_Static_assert(sizeof(WIN32_FIND_DATAA) == 320, "WIN32_FIND_DATAA must be 320 bytes");

typedef struct _STARTUPINFOA {
    uint32_t cb;
    uint32_t Pad0;
    char    *lpReserved;
    char    *lpDesktop;
    char    *lpTitle;
    uint32_t dwX, dwY, dwXSize, dwYSize;
    uint32_t dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
    uint16_t wShowWindow, cbReserved2;
    uint32_t Pad1;
    uint8_t *lpReserved2;
    void    *hStdInput;
    void    *hStdOutput;
    void    *hStdError;
} STARTUPINFOA;

typedef struct _PROCESS_INFORMATION {
    void    *hProcess;
    void    *hThread;
    uint32_t dwProcessId;
    uint32_t dwThreadId;
} PROCESS_INFORMATION;

__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const char *b, uint32_t n, uint32_t *w, void *r);
__declspec(dllimport) void     __attribute__((ms_abi, noreturn)) ExitProcess(uint32_t code);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetLastError(void);
__declspec(dllimport) char *   __attribute__((ms_abi)) GetCommandLineA(void);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateFileA(const char *name, uint32_t acc, uint32_t share, void *sa, uint32_t disp, uint32_t flags, void *tmpl);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ReadFile(void *h, void *buf, uint32_t n, uint32_t *got, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteFile(void *h, const void *buf, uint32_t n, uint32_t *wr, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CloseHandle(void *h);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetFileSize(void *h, uint32_t *hi);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) GetFileSizeEx(void *h, int64_t *sz);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) SetFilePointer(void *h, int32_t dist, int32_t *hi, uint32_t method);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetFilePointerEx(void *h, int64_t dist, int64_t *np, uint32_t method);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetEndOfFile(void *h);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) FlushFileBuffers(void *h);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetFileAttributesA(const char *path);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreateDirectoryA(const char *path, void *sa);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) RemoveDirectoryA(const char *path);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) DeleteFileA(const char *path);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) MoveFileA(const char *src, const char *dst);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) MoveFileExA(const char *src, const char *dst, uint32_t flags);
__declspec(dllimport) void *   __attribute__((ms_abi)) FindFirstFileA(const char *pat, WIN32_FIND_DATAA *fd);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) FindNextFileA(void *h, WIN32_FIND_DATAA *fd);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) FindClose(void *h);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetCurrentDirectoryA(uint32_t len, char *buf);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetCurrentDirectoryA(const char *path);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetFullPathNameA(const char *path, uint32_t len, char *buf, char **part);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreateProcessA(const char *app, char *cmd, void *pa, void *ta, int32_t inh, uint32_t fl, void *env, const char *cwd, STARTUPINFOA *si, PROCESS_INFORMATION *pi);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) WaitForSingleObject(void *h, uint32_t ms);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) GetExitCodeProcess(void *h, uint32_t *code);

static inline int64_t raw_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(ord), "r"(r10), "r"(rdx), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    return ret;
}

static uint64_t query_info(uint64_t kind) {
    uint64_t v = 0ULL;
    (void)raw_syscall4(SYSCALL64_QUERY_PROC_INFO, kind, 0ULL, (uint64_t)(uintptr_t)&v, 0ULL);
    return v;
}

static void *g_hout = NULL;
static uint8_t g_big_buf[9000];
static uint8_t g_rd_buf[5120];

static const char g_expected_crt[34] =
    "APEX-M25-CRT:SEEK=OK,APP=OK,FD=OK\n";

static const char g_expected_xxd[204] =
    "00000000: 4170 6578 204f 5320 2d2d 204d 3136 210a  Apex OS -- M16!.\n"
    "00000010: 556e 6d6f 6469 6669 6564 2078 7864 200a  Unmodified xxd .\n"
    "00000020: 5269 6e67 3320 4352 5420 7465 7374 2e0a  Ring3 CRT test..\n";

static uint32_t s_len(const char *s) {
    uint32_t n = 0U;
    while (s && s[n]) n++;
    return n;
}

static int s_eq(const char *a, const char *b) {
    uint32_t i = 0U;
    while (a[i] && b[i]) {
        if (a[i] != b[i]) return 0;
        i++;
    }
    return a[i] == b[i];
}

static int s_contains(const char *hay, const char *needle) {
    uint32_t nl = s_len(needle);
    if (nl == 0U) return 1;
    for (uint32_t i = 0U; hay && hay[i]; ++i) {
        uint32_t j = 0U;
        while (j < nl && hay[i + j] == needle[j]) j++;
        if (j == nl) return 1;
    }
    return 0;
}

static int b_eq(const void *a, const void *b, uint32_t n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (uint32_t i = 0U; i < n; ++i) {
        if (pa[i] != pb[i]) return 0;
    }
    return 1;
}

static void zero_mem(void *p, uint32_t n) {
    uint8_t *b = (uint8_t *)p;
    for (uint32_t i = 0U; i < n; ++i) b[i] = 0U;
}

static void out_str(const char *s) {
    uint32_t w = 0U;
    WriteConsoleA(g_hout, s, s_len(s), &w, NULL);
}

static void out_dec(uint64_t v) {
    char tmp[24];
    uint32_t n = 0U;
    if (v == 0ULL) { out_str("0"); return; }
    while (v > 0ULL && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    char rev[24];
    for (uint32_t i = 0U; i < n; ++i) rev[i] = tmp[n - 1U - i];
    rev[n] = '\0';
    out_str(rev);
}

static void __attribute__((noreturn)) fail(const char *tag, uint32_t code) {
    (void)raw_syscall4(SYSCALL64_FS_INJECT_FAIL, 0ULL, 0ULL, 0ULL, 0ULL);
    out_str("[EXTM25] FAIL ");
    out_str(tag);
    out_str(" err=");
    out_dec(code);
    out_str("\n");
    ExitProcess(1U);
}

static int write_exact(const char *path, const void *data, uint32_t len, uint32_t disp) {
    void *h = CreateFileA(path, GENERIC_WRITE, 0U, NULL, disp, 0U, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint32_t wr = 0U;
    int32_t ok = WriteFile(h, data, len, &wr, NULL);
    CloseHandle(h);
    return (ok && wr == len) ? 1 : 0;
}

static int read_and_check(const char *path, const void *exp, uint32_t exp_len) {
    void *h = CreateFileA(path, GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint32_t sz = GetFileSize(h, NULL);
    if (sz != exp_len) { CloseHandle(h); return 0; }
    uint32_t got = 0U;
    int32_t ok = ReadFile(h, g_rd_buf, exp_len, &got, NULL);
    CloseHandle(h);
    if (!ok || got != exp_len) return 0;
    return b_eq(g_rd_buf, exp, exp_len);
}

static void fill_persist_pattern(uint8_t *buf, uint32_t len) {
    for (uint32_t i = 0U; i < len; ++i) {
        buf[i] = (uint8_t)((i * 37U + 11U) & 0xFFU);
    }
}

static void __attribute__((noreturn)) run_verify_persist(void) {
    uint8_t pexp[256];
    fill_persist_pattern(pexp, 256U);
    if (!read_and_check("\\WORK\\PERSIST.BIN", pexp, 256U)) fail("persist_bin", GetLastError());
    if (!read_and_check("\\WORK\\SUB2\\CRT.TXT", g_expected_crt, 34U)) fail("persist_crt", GetLastError());
    if (!read_and_check("\\WORK\\SUB2\\XXD.HEX", g_expected_xxd, 204U)) fail("persist_xxd", GetLastError());
    if (!read_and_check("\\WORK\\SUB2\\MV1.TXT", "ORIG-PAYLOAD-M25", 16U)) fail("persist_mv1", GetLastError());
    if (!read_and_check("\\WORK\\SUB2\\MOVEDIR\\INSIDE.TXT", "INSIDE-MOVED-DIR", 16U)) fail("persist_inside", GetLastError());
    if (!read_and_check("\\WORK\\SUB2\\NOEXT", "NE", 2U)) fail("persist_noext", GetLastError());

    /* Verify empty subdir survived */
    uint32_t s1_attr = GetFileAttributesA("\\WORK\\SUB1");
    if (s1_attr == INVALID_FILE_ATTRIBUTES || (s1_attr & FILE_ATTRIBUTE_DIRECTORY) == 0U) {
        fail("persist_sub1", GetLastError());
    }

    /* Verify deleted / moved / rolled-back entries remain absent */
    const char *absent[6] = {
        "\\WORK\\TMPDIR",
        "\\WORK\\SEEK.BIN",
        "\\WORK\\SUB1\\ORIG.TXT",
        "\\WORK\\SUB1\\MOVEDIR",
        "\\WORK\\SUB2\\MV2.TXT",
        "\\WORK\\FAILDIR"
    };
    for (uint32_t i = 0U; i < 6U; ++i) {
        if (GetFileAttributesA(absent[i]) != INVALID_FILE_ATTRIBUTES) {
            fail("persist_absent", i);
        }
    }

    /* Verify '..' traversal out of moved subdirectory */
    char cwd[128];
    if (!SetCurrentDirectoryA("\\WORK\\SUB2\\MOVEDIR")) fail("persist_cd_mv", GetLastError());
    if (!SetCurrentDirectoryA("..")) fail("persist_cd_up", GetLastError());
    uint32_t clen = GetCurrentDirectoryA(sizeof(cwd), cwd);
    if (clen == 0U || !s_eq(cwd, "C:\\WORK\\SUB2")) fail("persist_cwd_chk", clen);

    /* Verify directory enumeration after reboot: ., .., MOVEDIR, MV1.TXT, NOEXT, CRT.TXT, XXD.HEX */
    WIN32_FIND_DATAA fd;
    void *fh = FindFirstFileA("\\WORK\\SUB2\\*", &fd);
    if (fh == INVALID_HANDLE_VALUE) fail("persist_find", GetLastError());
    uint32_t cnt = 0U;
    uint32_t mask = 0U;
    for (;;) {
        cnt++;
        if (s_eq(fd.cFileName, ".")) mask |= 1U;
        else if (s_eq(fd.cFileName, "..")) mask |= 2U;
        else if (s_eq(fd.cFileName, "MOVEDIR")) mask |= 4U;
        else if (s_eq(fd.cFileName, "MV1.TXT")) mask |= 8U;
        else if (s_eq(fd.cFileName, "NOEXT")) mask |= 16U;
        else if (s_eq(fd.cFileName, "CRT.TXT")) mask |= 32U;
        else if (s_eq(fd.cFileName, "XXD.HEX")) mask |= 64U;
        if (!FindNextFileA(fh, &fd)) {
            if (GetLastError() != ERROR_NO_MORE_FILES) fail("persist_fnext", GetLastError());
            break;
        }
    }
    if (!FindClose(fh)) fail("persist_fclose", GetLastError());
    if (cnt != 7U || mask != 127U) fail("persist_enum_cnt", (cnt << 8) | mask);

    uint64_t files = query_info(APEX64_PROC_INFO_OPEN_FILES);
    uint64_t finds = query_info(APEX64_PROC_INFO_ACTIVE_FINDS);
    if (files != 0ULL || finds != 0ULL) fail("persist_leak", (uint32_t)(files + finds));

    out_str("[EXTM25_PERSIST] PASS persist=256 crt=34 xxd=204 mv1=16 inside=16 enum=");
    out_dec(cnt);
    out_str(" absent=6 finds=0 files=0\n");
    ExitProcess(0U);
}

static void __attribute__((noreturn)) run_boot1(void) {
    uint64_t pfn_start = query_info(APEX64_PROC_INFO_ACTIVE_PFN);

    /* 1. [M25_DIR] Directories, nesting, validation, non-empty/root removal */
    uint32_t apex_attr = GetFileAttributesA("\\APEX");
    if (apex_attr == INVALID_FILE_ATTRIBUTES || (apex_attr & FILE_ATTRIBUTE_DIRECTORY) == 0U) {
        fail("dir_apex_attr", GetLastError());
    }
    if (!CreateDirectoryA("\\WORK", NULL)) fail("mkdir_work", GetLastError());
    if (CreateDirectoryA("\\WORK", NULL)) fail("mkdir_dup_ok", 0U);
    uint32_t dup_err = GetLastError();
    if (dup_err != ERROR_ALREADY_EXISTS) fail("mkdir_dup_err", dup_err);

    if (!CreateDirectoryA("\\WORK\\SUB1", NULL)) fail("mkdir_sub1", GetLastError());
    if (!CreateDirectoryA("\\WORK\\SUB1\\DEEP", NULL)) fail("mkdir_deep", GetLastError());
    if (!CreateDirectoryA("\\WORK\\SUB1\\MOVEDIR", NULL)) fail("mkdir_movedir", GetLastError());
    if (!CreateDirectoryA("\\WORK\\SUB2", NULL)) fail("mkdir_sub2", GetLastError());
    if (!CreateDirectoryA("\\WORK\\TMPDIR", NULL)) fail("mkdir_tmpdir", GetLastError());

    /* M52: writable VFAT LFN accepts >8.3 & multi-dot names; verify illegal VFAT chars, trailing dot, bad drive & missing parent fail */
    const char *bad_paths[6] = {
        "\\WORK\\BAD:NAME.TXT",
        "\\WORK\\BAD*NAME.TXT",
        "\\WORK\\FOO.",
        "\\WORK\\BAD?NAME.TXT",
        "D:\\APEX\\FOO.TXT",
        "\\A\\B\\C\\D\\E\\F\\G\\H\\I"
    };
    uint32_t bad83_err = 0U;
    for (uint32_t i = 0U; i < 6U; ++i) {
        if (CreateDirectoryA(bad_paths[i], NULL)) fail("bad83_ok", i);
        bad83_err = GetLastError();
        if (bad83_err != ERROR_PATH_NOT_FOUND) fail("bad83_err", bad83_err);
    }
    if (CreateDirectoryA("\\NOEXIST\\CHILD", NULL) || GetLastError() != ERROR_PATH_NOT_FOUND) {
        fail("mkdir_noparent", GetLastError());
    }

    if (!write_exact("\\WORK\\TMPDIR\\TEMP.TXT", "TEMP-16-BYTES!!!", 16U, CREATE_NEW)) {
        fail("tmpdir_file", GetLastError());
    }
    if (RemoveDirectoryA("\\WORK\\TMPDIR")) fail("rmdir_nonempty_ok", 0U);
    uint32_t notempty_err = GetLastError();
    if (notempty_err != ERROR_DIR_NOT_EMPTY) fail("rmdir_nonempty_err", notempty_err);

    if (DeleteFileA("\\WORK\\TMPDIR")) fail("deldir_ok", 0U);
    uint32_t deldir_err = GetLastError();
    if (deldir_err != ERROR_ACCESS_DENIED) fail("deldir_err", deldir_err);

    void *hd = CreateFileA("\\WORK\\TMPDIR", GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL);
    if (hd != INVALID_HANDLE_VALUE || GetLastError() != ERROR_ACCESS_DENIED) {
        fail("open_dir_err", GetLastError());
    }

    if (!DeleteFileA("\\WORK\\TMPDIR\\TEMP.TXT")) fail("del_temp", GetLastError());
    if (!RemoveDirectoryA("\\WORK\\TMPDIR")) fail("rmdir_tmp", GetLastError());
    if (RemoveDirectoryA("\\WORK\\TMPDIR")) fail("rmdir_twice", 0U);

    if (RemoveDirectoryA("\\")) fail("rmdir_root_ok", 0U);
    uint32_t root_err = GetLastError();
    if (root_err != ERROR_ACCESS_DENIED) fail("rmdir_root_err", root_err);

    out_str("[M25_DIR] work=OK dup_err="); out_dec(dup_err);
    out_str(" notempty_err="); out_dec(notempty_err);
    out_str(" deldir_err="); out_dec(deldir_err);
    out_str(" bad83_err="); out_dec(bad83_err);
    out_str(" rmdir=OK root_err="); out_dec(root_err);
    out_str("\n");

    /* 2. [M25_CWD] Per-process CWD, relative paths, GetFullPathNameA, CWD busy */
    char cwd[128];
    uint32_t need = GetCurrentDirectoryA(4U, cwd);
    if (need != 8U) fail("cwd_small", need);
    uint32_t clen = GetCurrentDirectoryA(sizeof(cwd), cwd);
    if (clen != 7U || !s_eq(cwd, "C:\\APEX")) fail("cwd_init", clen);

    if (!SetCurrentDirectoryA("\\WORK\\SUB1\\DEEP")) fail("cd_deep", GetLastError());
    if (!SetCurrentDirectoryA("..")) fail("cd_dotdot", GetLastError());
    clen = GetCurrentDirectoryA(sizeof(cwd), cwd);
    if (!s_eq(cwd, "C:\\WORK\\SUB1")) fail("cd_sub1_chk", clen);

    char full[128];
    char *part = NULL;
    uint32_t flen = GetFullPathNameA("..\\SUB2/./NOTE.TXT", sizeof(full), full, &part);
    if (flen == 0U || !s_eq(full, "C:\\WORK\\SUB2\\NOTE.TXT") || !part || !s_eq(part, "NOTE.TXT")) {
        fail("fullpath_rel", flen);
    }
    char rfull[16];
    char *rpart = (char *)(uintptr_t)1ULL;
    uint32_t rlen = GetFullPathNameA("\\", sizeof(rfull), rfull, &rpart);
    if (rlen != 3U || !s_eq(rfull, "C:\\") || rpart != NULL) {
        fail("fullpath_root", rlen);
    }

    if (!write_exact("REL.TXT", "RELATIVE", 8U, CREATE_NEW)) fail("rel_create", GetLastError());
    if (GetFileAttributesA("\\WORK\\SUB1\\REL.TXT") == INVALID_FILE_ATTRIBUTES) fail("rel_attr", GetLastError());

    if (RemoveDirectoryA("\\WORK\\SUB1")) fail("cwd_busy_self_ok", 0U);
    uint32_t busy_err = GetLastError();
    if (busy_err != ERROR_SHARING_VIOLATION) fail("cwd_busy_self_err", busy_err);
    if (RemoveDirectoryA("\\WORK") || GetLastError() != ERROR_SHARING_VIOLATION) {
        fail("cwd_busy_anc_err", GetLastError());
    }

    if (SetCurrentDirectoryA("REL.TXT")) fail("cd_file_ok", 0U);
    uint32_t notdir_err = GetLastError();
    if (notdir_err != ERROR_DIRECTORY) fail("cd_file_err", notdir_err);
    if (SetCurrentDirectoryA("\\NOEXIST") || GetLastError() != ERROR_PATH_NOT_FOUND) {
        fail("cd_noexist", GetLastError());
    }
    if (!SetCurrentDirectoryA("\\WORK")) fail("cd_work", GetLastError());

    out_str("[M25_CWD] init=C:\\APEX rel=OK full="); out_str(full);
    out_str(" part="); out_str(part);
    out_str(" busy_err="); out_dec(busy_err);
    out_str(" notdir_err="); out_dec(notdir_err);
    out_str("\n");

    /* 3. [M25_SEEK] OPEN_ALWAYS, SetFilePointer/Ex, GetFileSize/Ex, SetEndOfFile, FILE_APPEND_DATA */
    void *hs = CreateFileA("SEEK.BIN", GENERIC_READ | GENERIC_WRITE, 0U, NULL, OPEN_ALWAYS, 0U, NULL);
    if (hs == INVALID_HANDLE_VALUE) fail("seek_oa_new", GetLastError());
    uint32_t oa_new = GetLastError();
    if (oa_new != 0U) fail("seek_oa_new_err", oa_new);
    uint32_t wr = 0U;
    if (!WriteFile(hs, "HEAD0123456789", 14U, &wr, NULL) || wr != 14U) fail("seek_wr1", GetLastError());
    CloseHandle(hs);

    hs = CreateFileA("SEEK.BIN", GENERIC_READ | GENERIC_WRITE, 0U, NULL, OPEN_ALWAYS, 0U, NULL);
    if (hs == INVALID_HANDLE_VALUE) fail("seek_oa_ex", GetLastError());
    uint32_t oa_ex = GetLastError();
    if (oa_ex != ERROR_ALREADY_EXISTS) fail("seek_oa_ex_err", oa_ex);

    uint32_t hi_sz = 99U;
    uint32_t lo_sz = GetFileSize(hs, &hi_sz);
    int64_t ex_sz = 0;
    if (lo_sz != 14U || hi_sz != 0U || !GetFileSizeEx(hs, &ex_sz) || ex_sz != 14) {
        fail("seek_sz14", lo_sz);
    }

    if (SetFilePointer(hs, 4, NULL, FILE_BEGIN) != 4U) fail("seek_pos4", GetLastError());
    if (!WriteFile(hs, "ABCD", 4U, &wr, NULL) || wr != 4U) fail("seek_ovr4", GetLastError());

    if (SetFilePointer(hs, -100, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER) fail("seek_neg_ok", 0U);
    uint32_t neg_err = GetLastError();
    if (neg_err != ERROR_NEGATIVE_SEEK) fail("seek_neg_err", neg_err);

    int64_t np = 0;
    if (!SetFilePointerEx(hs, 5000, &np, FILE_BEGIN) || np != 5000) fail("seek_5000", GetLastError());
    if (!WriteFile(hs, "TAIL", 4U, &wr, NULL) || wr != 4U) fail("seek_tail", GetLastError());
    uint32_t grow_sz = GetFileSize(hs, NULL);
    if (grow_sz != 5004U) fail("seek_grow_sz", grow_sz);

    if (SetFilePointer(hs, 0, NULL, FILE_BEGIN) != 0U) fail("seek_zero", GetLastError());
    uint32_t got = 0U;
    if (!ReadFile(hs, g_rd_buf, 5004U, &got, NULL) || got != 5004U) fail("seek_rd5004", GetLastError());
    if (!b_eq(g_rd_buf, "HEADABCD456789", 14U) || !b_eq(g_rd_buf + 5000, "TAIL", 4U)) {
        fail("seek_data", 0U);
    }
    for (uint32_t i = 14U; i < 5000U; ++i) {
        if (g_rd_buf[i] != 0U) fail("seek_hole_nz", i);
    }

    if (SetFilePointer(hs, -4, NULL, FILE_END) != 5000U) fail("seek_end_m4", GetLastError());
    if (!ReadFile(hs, g_rd_buf, 4U, &got, NULL) || got != 4U || !b_eq(g_rd_buf, "TAIL", 4U)) {
        fail("seek_tail_chk", got);
    }

    if (SetFilePointer(hs, 20, NULL, FILE_BEGIN) != 20U) fail("seek_p20", GetLastError());
    if (!SetEndOfFile(hs)) fail("seek_trunc20", GetLastError());
    uint32_t trunc_sz = GetFileSize(hs, NULL);
    if (trunc_sz != 20U) fail("seek_trunc_sz", trunc_sz);

    if (SetFilePointer(hs, 32, NULL, FILE_BEGIN) != 32U) fail("seek_p32", GetLastError());
    if (!SetEndOfFile(hs)) fail("seek_ext32", GetLastError());
    uint32_t ext_sz = GetFileSize(hs, NULL);
    if (ext_sz != 32U) fail("seek_ext_sz", ext_sz);
    if (!FlushFileBuffers(hs)) fail("seek_flush", GetLastError());
    CloseHandle(hs);

    void *ha = CreateFileA("SEEK.BIN", FILE_APPEND_DATA, 0U, NULL, OPEN_ALWAYS, 0U, NULL);
    if (ha == INVALID_HANDLE_VALUE) fail("seek_app_open", GetLastError());
    if (SetFilePointer(ha, 0, NULL, FILE_BEGIN) != 0U) fail("seek_app_pos0", GetLastError());
    if (!WriteFile(ha, "APP!", 4U, &wr, NULL) || wr != 4U) fail("seek_app_wr", GetLastError());
    uint32_t app_sz = GetFileSize(ha, NULL);
    CloseHandle(ha);
    if (app_sz != 36U) fail("seek_app_sz", app_sz);

    hs = CreateFileA("SEEK.BIN", GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL);
    if (hs == INVALID_HANDLE_VALUE) fail("seek_ver_open", GetLastError());
    if (!ReadFile(hs, g_rd_buf, 36U, &got, NULL) || got != 36U) fail("seek_ver_rd", got);
    CloseHandle(hs);
    if (!b_eq(g_rd_buf, "HEADABCD456789", 14U) || !b_eq(g_rd_buf + 32, "APP!", 4U)) fail("seek_ver_cmp", 0U);
    for (uint32_t i = 14U; i < 32U; ++i) {
        if (g_rd_buf[i] != 0U) fail("seek_ver_zero", i);
    }

    /* Multi-cluster write (9000 B = 3 clusters) then shrink via CREATE_ALWAYS to 256 B PERSIST.BIN */
    for (uint32_t i = 0U; i < 9000U; ++i) g_big_buf[i] = (uint8_t)(i & 0xFFU);
    if (!write_exact("\\WORK\\PERSIST.BIN", g_big_buf, 9000U, CREATE_ALWAYS)) fail("persist_9k", GetLastError());
    fill_persist_pattern(g_big_buf, 256U);
    if (!write_exact("\\WORK\\PERSIST.BIN", g_big_buf, 256U, CREATE_ALWAYS)) fail("persist_256", GetLastError());
    if (!read_and_check("\\WORK\\PERSIST.BIN", g_big_buf, 256U)) fail("persist_chk", GetLastError());

    out_str("[M25_SEEK] oa_new="); out_dec(oa_new);
    out_str(" oa_ex="); out_dec(oa_ex);
    out_str(" neg_err="); out_dec(neg_err);
    out_str(" grow="); out_dec(grow_sz);
    out_str(" trunc="); out_dec(trunc_sz);
    out_str(" ext="); out_dec(ext_sz);
    out_str(" append="); out_dec(app_sz);
    out_str(" shrink=256\n");

    /* 4. [M25_RENAME] Rename, replace, cross-dir file + subdir move, sharing violation, cycle */
    if (!write_exact("\\WORK\\SUB1\\ORIG.TXT", "ORIG-PAYLOAD-M25", 16U, CREATE_NEW)) fail("ren_orig", GetLastError());
    if (!write_exact("\\WORK\\SUB1\\TGT.TXT", "OLD-TARGET", 10U, CREATE_NEW)) fail("ren_tgt", GetLastError());

    void *hlock = CreateFileA("\\WORK\\SUB1\\ORIG.TXT", GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL);
    if (hlock == INVALID_HANDLE_VALUE) fail("ren_lock", GetLastError());
    if (DeleteFileA("\\WORK\\SUB1\\ORIG.TXT")) fail("share_del_ok", 0U);
    uint32_t share_del = GetLastError();
    if (share_del != ERROR_SHARING_VIOLATION) fail("share_del_err", share_del);
    if (MoveFileA("\\WORK\\SUB1\\ORIG.TXT", "\\WORK\\SUB1\\REN.TXT")) fail("share_mv_ok", 0U);
    uint32_t share_mv = GetLastError();
    if (share_mv != ERROR_SHARING_VIOLATION) fail("share_mv_err", share_mv);
    CloseHandle(hlock);

    if (MoveFileA("\\WORK\\SUB1\\ORIG.TXT", "\\WORK\\SUB1\\TGT.TXT")) fail("mv_exists_ok", 0U);
    uint32_t exists_err = GetLastError();
    if (exists_err != ERROR_ALREADY_EXISTS) fail("mv_exists_err", exists_err);

    if (!MoveFileA("\\WORK\\SUB1\\ORIG.TXT", "\\WORK\\SUB1\\REN.TXT")) fail("mv_samedir", GetLastError());
    if (GetFileAttributesA("\\WORK\\SUB1\\ORIG.TXT") != INVALID_FILE_ATTRIBUTES) fail("mv_orig_left", 0U);

    if (!MoveFileExA("\\WORK\\SUB1\\REN.TXT", "\\WORK\\SUB1\\TGT.TXT", MOVEFILE_REPLACE_EXISTING)) {
        fail("mv_replace", GetLastError());
    }
    if (!read_and_check("\\WORK\\SUB1\\TGT.TXT", "ORIG-PAYLOAD-M25", 16U)) fail("mv_replace_chk", GetLastError());

    if (!MoveFileA("\\WORK\\SUB1\\TGT.TXT", "\\WORK\\SUB2\\MV1.TXT")) fail("mv_xdir_file", GetLastError());
    if (!read_and_check("\\WORK\\SUB2\\MV1.TXT", "ORIG-PAYLOAD-M25", 16U)) fail("mv_xdir_chk", GetLastError());
    if (!MoveFileA("\\WORK\\SUB2\\MV1.TXT", "\\WORK\\SUB2\\MV1.TXT")) fail("mv_noop", GetLastError());
    if (MoveFileExA("\\WORK\\SUB2\\MV1.TXT", "\\WORK\\SUB2\\MV2.TXT", 4U) || GetLastError() != ERROR_NOT_SUPPORTED) {
        fail("mv_badflag", GetLastError());
    }

    if (!write_exact("\\WORK\\SUB1\\MOVEDIR\\INSIDE.TXT", "INSIDE-MOVED-DIR", 16U, CREATE_NEW)) {
        fail("movedir_file", GetLastError());
    }
    if (MoveFileA("\\WORK\\SUB1", "\\WORK\\SUB1\\DEEP\\BAD")) fail("mv_cycle_ok", 0U);
    uint32_t cycle_err = GetLastError();
    if (cycle_err != ERROR_INVALID_PARAMETER) fail("mv_cycle_err", cycle_err);

    if (!MoveFileA("\\WORK\\SUB1\\MOVEDIR", "\\WORK\\SUB2\\MOVEDIR")) fail("mv_xdir_dir", GetLastError());
    if (!read_and_check("\\WORK\\SUB2\\MOVEDIR\\INSIDE.TXT", "INSIDE-MOVED-DIR", 16U)) fail("mv_dir_inside", GetLastError());
    if (!SetCurrentDirectoryA("\\WORK\\SUB2\\MOVEDIR")) fail("mv_dir_cd", GetLastError());
    if (!SetCurrentDirectoryA("..")) fail("mv_dir_up", GetLastError());
    clen = GetCurrentDirectoryA(sizeof(cwd), cwd);
    if (!s_eq(cwd, "C:\\WORK\\SUB2")) fail("mv_dir_parent", clen);
    if (!SetCurrentDirectoryA("\\WORK")) fail("mv_dir_back", GetLastError());

    out_str("[M25_RENAME] share_del="); out_dec(share_del);
    out_str(" share_mv="); out_dec(share_mv);
    out_str(" exists_err="); out_dec(exists_err);
    out_str(" same_dir=OK replace=OK xdir_file=OK xdir_dir=OK cycle_err="); out_dec(cycle_err);
    out_str("\n");

    /* 5. [M25_ENUM] FindFirstFileA / FindNextFileA / FindClose & wildcards */
    if (!write_exact("\\WORK\\SUB2\\MV2.TXT", "TWO", 3U, CREATE_NEW)) fail("enum_mv2", GetLastError());
    if (!write_exact("\\WORK\\SUB2\\NOEXT", "NE", 2U, CREATE_NEW)) fail("enum_noext", GetLastError());

    WIN32_FIND_DATAA fd;
    void *fh = FindFirstFileA("\\WORK\\SUB2\\*", &fd);
    if (fh == INVALID_HANDLE_VALUE) fail("enum_star", GetLastError());
    uint32_t cnt_all = 0U, mask_all = 0U;
    for (;;) {
        cnt_all++;
        if (s_eq(fd.cFileName, ".") && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) mask_all |= 1U;
        else if (s_eq(fd.cFileName, "..") && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) mask_all |= 2U;
        else if (s_eq(fd.cFileName, "MOVEDIR") && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) mask_all |= 4U;
        else if (s_eq(fd.cFileName, "MV1.TXT") && fd.nFileSizeLow == 16U) mask_all |= 8U;
        else if (s_eq(fd.cFileName, "MV2.TXT") && fd.nFileSizeLow == 3U) mask_all |= 16U;
        else if (s_eq(fd.cFileName, "NOEXT") && fd.nFileSizeLow == 2U) mask_all |= 32U;
        if (!FindNextFileA(fh, &fd)) break;
    }
    uint32_t end_err = GetLastError();
    if (end_err != ERROR_NO_MORE_FILES) fail("enum_end_err", end_err);
    if (!FindClose(fh)) fail("enum_close", GetLastError());
    if (FindClose(fh)) fail("enum_dclose_ok", 0U);
    uint32_t dclose_err = GetLastError();
    if (dclose_err != ERROR_INVALID_HANDLE) fail("enum_dclose_err", dclose_err);
    if (cnt_all != 6U || mask_all != 63U) fail("enum_all_cnt", (cnt_all << 8) | mask_all);

    fh = FindFirstFileA("\\WORK\\SUB2\\*.*", &fd);
    if (fh == INVALID_HANDLE_VALUE) fail("enum_sds", GetLastError());
    uint32_t cnt_sds = 0U;
    do { cnt_sds++; } while (FindNextFileA(fh, &fd));
    FindClose(fh);
    if (cnt_sds != 6U) fail("enum_sds_cnt", cnt_sds);

    fh = FindFirstFileA("\\WORK\\SUB2\\*.TXT", &fd);
    if (fh == INVALID_HANDLE_VALUE) fail("enum_txt", GetLastError());
    uint32_t cnt_txt = 0U;
    do { cnt_txt++; } while (FindNextFileA(fh, &fd));
    FindClose(fh);
    if (cnt_txt != 2U) fail("enum_txt_cnt", cnt_txt);

    fh = FindFirstFileA("\\WORK\\SUB2\\MV?.TXT", &fd);
    if (fh == INVALID_HANDLE_VALUE) fail("enum_q", GetLastError());
    uint32_t cnt_q = 0U;
    do { cnt_q++; } while (FindNextFileA(fh, &fd));
    FindClose(fh);
    if (cnt_q != 2U) fail("enum_q_cnt", cnt_q);

    fh = FindFirstFileA("\\WORK\\SUB2\\NOMATCH.*", &fd);
    if (fh != INVALID_HANDLE_VALUE) fail("enum_nomatch_ok", 0U);
    uint32_t nomatch_err = GetLastError();
    if (nomatch_err != ERROR_FILE_NOT_FOUND) fail("enum_nomatch_err", nomatch_err);

    if (!DeleteFileA("\\WORK\\SUB2\\MV2.TXT")) fail("enum_del_mv2", GetLastError());

    out_str("[M25_ENUM] all="); out_dec(cnt_all);
    out_str(" star_dot_star="); out_dec(cnt_sds);
    out_str(" txt="); out_dec(cnt_txt);
    out_str(" qmark="); out_dec(cnt_q);
    out_str(" nomatch_err="); out_dec(nomatch_err);
    out_str(" end_err="); out_dec(end_err);
    out_str(" dclose_err="); out_dec(dclose_err);
    out_str("\n");

    /* 6. [M25_FAULT] Injected write-failure rollback across mkdir/del/move/write */
    (void)raw_syscall4(SYSCALL64_FS_INJECT_FAIL, 1ULL, 0ULL, 0ULL, 0ULL);
    if (CreateDirectoryA("\\WORK\\FAILDIR", NULL)) fail("flt_mkdir_ok", 0U);
    uint32_t mkdir_rb = GetLastError();
    (void)raw_syscall4(SYSCALL64_FS_INJECT_FAIL, 0ULL, 0ULL, 0ULL, 0ULL);
    if (mkdir_rb != ERROR_WRITE_FAULT || GetFileAttributesA("\\WORK\\FAILDIR") != INVALID_FILE_ATTRIBUTES) {
        fail("flt_mkdir_rb", mkdir_rb);
    }

    (void)raw_syscall4(SYSCALL64_FS_INJECT_FAIL, 1ULL, 0ULL, 0ULL, 0ULL);
    if (DeleteFileA("\\WORK\\SUB2\\MV1.TXT")) fail("flt_del_ok", 0U);
    uint32_t del_rb = GetLastError();
    (void)raw_syscall4(SYSCALL64_FS_INJECT_FAIL, 0ULL, 0ULL, 0ULL, 0ULL);
    if (del_rb != ERROR_WRITE_FAULT || !read_and_check("\\WORK\\SUB2\\MV1.TXT", "ORIG-PAYLOAD-M25", 16U)) {
        fail("flt_del_rb", del_rb);
    }

    (void)raw_syscall4(SYSCALL64_FS_INJECT_FAIL, 1ULL, 0ULL, 0ULL, 0ULL);
    if (MoveFileA("\\WORK\\SUB2\\MV1.TXT", "\\WORK\\SUB1\\FAILDST.TXT")) fail("flt_mv_ok", 0U);
    uint32_t mv_rb = GetLastError();
    (void)raw_syscall4(SYSCALL64_FS_INJECT_FAIL, 0ULL, 0ULL, 0ULL, 0ULL);
    if (mv_rb != ERROR_WRITE_FAULT ||
        !read_and_check("\\WORK\\SUB2\\MV1.TXT", "ORIG-PAYLOAD-M25", 16U) ||
        GetFileAttributesA("\\WORK\\SUB1\\FAILDST.TXT") != INVALID_FILE_ATTRIBUTES) {
        fail("flt_mv_rb", mv_rb);
    }

    void *hw = CreateFileA("\\WORK\\SUB2\\MV1.TXT", GENERIC_WRITE, 0U, NULL, OPEN_EXISTING, 0U, NULL);
    if (hw == INVALID_HANDLE_VALUE) fail("flt_wr_open", GetLastError());
    (void)raw_syscall4(SYSCALL64_FS_INJECT_FAIL, 1ULL, 0ULL, 0ULL, 0ULL);
    int32_t wok = WriteFile(hw, "CORRUPT", 7U, &wr, NULL);
    uint32_t wr_rb = GetLastError();
    (void)raw_syscall4(SYSCALL64_FS_INJECT_FAIL, 0ULL, 0ULL, 0ULL, 0ULL);
    CloseHandle(hw);
    if (wok || wr_rb != ERROR_WRITE_FAULT || !read_and_check("\\WORK\\SUB2\\MV1.TXT", "ORIG-PAYLOAD-M25", 16U)) {
        fail("flt_wr_rb", wr_rb);
    }

    /* Clean temporary entries so Boot 2 verifies deletion & empty SUB1 persistence */
    if (!DeleteFileA("\\WORK\\SEEK.BIN")) fail("del_seek", GetLastError());
    if (!DeleteFileA("\\WORK\\SUB1\\REL.TXT")) fail("del_rel", GetLastError());
    if (!RemoveDirectoryA("\\WORK\\SUB1\\DEEP")) fail("rmdir_deep", GetLastError());

    out_str("[M25_FAULT] mkdir_rb="); out_dec(mkdir_rb);
    out_str(" del_rb="); out_dec(del_rb);
    out_str(" mv_rb="); out_dec(mv_rb);
    out_str(" wr_rb="); out_dec(wr_rb);
    out_str(" intact=OK\n");

    /* 7. [M25_CRT] Spawn CRT-linked EXTM25C.EXE with lpCurrentDirectory="C:\\WORK\\SUB2" */
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb = (uint32_t)sizeof(si);
    char bad_cmd[] = "\\APEX\\EXTM25C.EXE";
    if (CreateProcessA("\\APEX\\EXTM25C.EXE", bad_cmd, NULL, NULL, 0, 0U, NULL, "C:\\NOEXIST", &si, &pi)) {
        fail("crt_badcwd_ok", 0U);
    }
    uint32_t bad_cwd_err = GetLastError();
    if (bad_cwd_err != ERROR_PATH_NOT_FOUND && bad_cwd_err != ERROR_DIRECTORY) {
        fail("crt_badcwd_err", bad_cwd_err);
    }

    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb = (uint32_t)sizeof(si);
    char crt_cmd[] = "\\APEX\\EXTM25C.EXE";
    if (!CreateProcessA("\\APEX\\EXTM25C.EXE", crt_cmd, NULL, NULL, 0, 0U, NULL, "C:\\WORK\\SUB2", &si, &pi)) {
        fail("crt_spawn", GetLastError());
    }
    if (WaitForSingleObject(pi.hProcess, INFINITE) != WAIT_OBJECT_0) fail("crt_wait", GetLastError());
    uint32_t crt_exit = 999U;
    if (!GetExitCodeProcess(pi.hProcess, &crt_exit)) fail("crt_exit_q", GetLastError());
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (crt_exit != 0U) fail("crt_exit", crt_exit);
    if (!read_and_check("\\WORK\\SUB2\\CRT.TXT", g_expected_crt, 34U)) fail("crt_verify", GetLastError());

    out_str("[M25_CRT] bad_cwd_err="); out_dec(bad_cwd_err);
    out_str(" exit="); out_dec(crt_exit);
    out_str(" crt_bytes=34 exact=OK\n");

    /* 8. [M25_XXD_SUB] Spawn unmodified upstream XXD.EXE in C:\WORK\SUB2 writing XXD.HEX */
    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb = (uint32_t)sizeof(si);
    char xxd_cmd[] = "\\APEX\\XXD.EXE ..\\..\\APEX\\M16FIX.TXT XXD.HEX";
    if (!CreateProcessA("\\APEX\\XXD.EXE", xxd_cmd, NULL, NULL, 0, 0U, NULL, "C:\\WORK\\SUB2", &si, &pi)) {
        fail("xxd_spawn", GetLastError());
    }
    if (WaitForSingleObject(pi.hProcess, INFINITE) != WAIT_OBJECT_0) fail("xxd_wait", GetLastError());
    uint32_t xxd_exit = 999U;
    if (!GetExitCodeProcess(pi.hProcess, &xxd_exit)) fail("xxd_exit_q", GetLastError());
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (xxd_exit != 0U) fail("xxd_exit", xxd_exit);
    if (!read_and_check("\\WORK\\SUB2\\XXD.HEX", g_expected_xxd, 204U)) fail("xxd_verify", GetLastError());

    out_str("[M25_XXD_SUB] cwd=C:\\WORK\\SUB2 out_bytes=204 exact=OK exit=");
    out_dec(xxd_exit);
    out_str("\n");

    /* 9. [EXTM25] Zero-leak resource summary */
    uint64_t files = query_info(APEX64_PROC_INFO_OPEN_FILES);
    uint64_t finds = query_info(APEX64_PROC_INFO_ACTIVE_FINDS);
    uint64_t pipes = query_info(APEX64_PROC_INFO_ACTIVE_PIPES);
    uint64_t procs = query_info(APEX64_PROC_INFO_ACTIVE_PROCS);
    uint64_t sync  = query_info(APEX64_PROC_INFO_ACTIVE_SYNC);
    uint64_t pfn_end = query_info(APEX64_PROC_INFO_ACTIVE_PFN);
    uint64_t leaked_pfn = (pfn_end > pfn_start) ? (pfn_end - pfn_start) : 0ULL;

    out_str("[EXTM25] PASS files="); out_dec(files);
    out_str(" finds="); out_dec(finds);
    out_str(" pipes="); out_dec(pipes);
    out_str(" procs="); out_dec(procs);
    out_str(" sync="); out_dec(sync);
    out_str(" leaked_pfn="); out_dec(leaked_pfn);
    out_str("\n");

    if (files != 0ULL || finds != 0ULL || pipes != 0ULL || procs != 0ULL || sync != 0ULL || leaked_pfn != 0ULL) {
        ExitProcess(2U);
    }
    ExitProcess(0U);
}

void __attribute__((ms_abi, noreturn)) mainCRTStartup(void) {
    g_hout = GetStdHandle(STD_OUTPUT_HANDLE);
    const char *cmd = GetCommandLineA();
    if (cmd && s_contains(cmd, "--verify-persist")) {
        run_verify_persist();
    }
    run_boot1();
}
