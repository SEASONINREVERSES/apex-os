/*
 * Apex OS Milestone 27 — External PE32+ Third-Party Utility Suite (EXTM27.EXE)
 *
 * Built with x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin
 * dynamically importing KERNEL32.DLL only.
 *
 * Orchestrates 3 pinned, unmodified upstream C CLI utilities inside Ring 3:
 *   - MD2HTML.EXE  (mity/md4c v0.6.0, MIT License)
 *   - MINIGZIP.EXE (madler/zlib v1.3.2, Zlib License)
 *   - XXD.EXE      (vim/vim v9.1.1616, Vim License)
 *
 * Modes:
 *   (default, Boot 1)  Exercises version, file-arg, stdin->stdout blocking pipes
 *                      (> 2048 B kernel pipe buffer via worker threads), subdir
 *                      CWD relative paths, in-place compress/unlink & decompress/
 *                      unlink (strict 8.3 extensionless 'data' <-> 'data.gz'),
 *                      3-utility chained pipeline (MD2HTML->MINIGZIP->MINIGZIP -d
 *                      ->XXD), and 4 negative error-exit + stderr cases. Writes
 *                      11 output files + C:\M27\MANIFEST.TXT for Boot 2 & host
 *                      mcopy reference oracle verification.
 *   --verify-persist   (Boot 2, fresh kernel boot against mutated disk image)
 *                      Verifies all 11 persisted files match MANIFEST.TXT sizes
 *                      and IEEE CRC-32 checksums and confirms unlinked DATA.GZ
 *                      remains absent, emitting [EXTM27_PERSIST].
 */
#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE         0xFFFFFFF5U
#define INVALID_HANDLE_VALUE      ((void *)(uintptr_t)0xFFFFFFFFFFFFFFFFULL)
#define INVALID_FILE_ATTRIBUTES   0xFFFFFFFFU

#define GENERIC_READ              0x80000000U
#define GENERIC_WRITE             0x40000000U
#define CREATE_ALWAYS             2U
#define OPEN_EXISTING             3U

#define FILE_ATTRIBUTE_NORMAL     0x00000080U
#define HANDLE_FLAG_INHERIT       0x00000001U
#define STARTF_USESTDHANDLES      0x00000100U

#define WAIT_OBJECT_0             0U
#define INFINITE                  0xFFFFFFFFU

#define ERROR_FILE_NOT_FOUND      2U
#define ERROR_ALREADY_EXISTS      183U

#define SYSCALL64_QUERY_PROC_INFO     0x001DULL
#define APEX64_PROC_INFO_OPEN_FILES   6ULL
#define APEX64_PROC_INFO_ACTIVE_PIPES 7ULL
#define APEX64_PROC_INFO_ACTIVE_PROCS 8ULL
#define APEX64_PROC_INFO_ACTIVE_SYNC  9ULL
#define APEX64_PROC_INFO_ACTIVE_FINDS 13ULL

/* Known deterministic fixture metadata (apps/ext_compat/m27_*) */
#define M27_DOC_EXP_LEN   3225U
#define M27_DOC_EXP_CRC   0xA62DEF9DU
#define M27_DATA_EXP_LEN  4096U
#define M27_DATA_EXP_CRC  0x448A2548U
#define M27_BAD_EXP_LEN   32U
#define M27_BAD_EXP_CRC   0xF8CB9600U

#define M27_MAX_DOC_OUT   20480U
#define M27_MAX_ERR_OUT   8192U
#define M27_MAX_FILE_BUF  20480U
#define M27_NUM_ARTIFACTS 11U

typedef struct _SEC_ATTR64 {
    uint32_t nLength;
    uint32_t Pad0;
    void    *lpSecurityDescriptor;
    int32_t  bInheritHandle;
    uint32_t Pad1;
} SEC_ATTR64;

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

typedef uint32_t (__attribute__((ms_abi)) *THREAD_START_FN)(void *);

__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) char *   __attribute__((ms_abi)) GetCommandLineA(void);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetLastError(void);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const char *b, uint32_t n, uint32_t *w, void *r);
__declspec(dllimport) void     __attribute__((ms_abi, noreturn)) ExitProcess(uint32_t code);

__declspec(dllimport) void *   __attribute__((ms_abi)) CreateFileA(const char *path, uint32_t acc, uint32_t share, void *sa, uint32_t disp, uint32_t flags, void *tmpl);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) ReadFile(void *h, void *buf, uint32_t n, uint32_t *got, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteFile(void *h, const void *buf, uint32_t n, uint32_t *put, void *ov);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CloseHandle(void *h);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetFileAttributesA(const char *path);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreateDirectoryA(const char *path, void *sa);

__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreatePipe(void **hRd, void **hWr, SEC_ATTR64 *sa, uint32_t sz);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) SetHandleInformation(void *h, uint32_t mask, uint32_t flags);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) CreateProcessA(const char *app, char *cmd, void *pa, void *ta, int32_t inh, uint32_t fl, void *env, const char *cwd, STARTUPINFOA *si, PROCESS_INFORMATION *pi);
__declspec(dllimport) void *   __attribute__((ms_abi)) CreateThread(void *sa, size_t stack, THREAD_START_FN fn, void *arg, uint32_t fl, uint32_t *tid);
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

/* Static buffers keep per-function stacks small */
static uint8_t g_DocBuf[4096];
static uint8_t g_DataBuf[4096];
static uint8_t g_OutBuf[M27_MAX_DOC_OUT];
static uint8_t g_ErrBuf[M27_MAX_ERR_OUT];
static uint8_t g_PipeHtm[M27_MAX_DOC_OUT];
static uint8_t g_PipeGz[M27_MAX_DOC_OUT];
static uint8_t g_BinGz[8192];
static uint8_t g_TmpBuf[M27_MAX_FILE_BUF];
static char    g_ManifestBuf[2048];
static char    g_CmdBuf[256];

static void zero_mem(void *p, size_t n) {
    uint8_t *b = (uint8_t *)p;
    for (size_t i = 0; i < n; ++i) b[i] = 0U;
}

static void copy_mem(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
}

static int eq_mem(const void *a, const void *b, size_t n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) return 0;
    }
    return 1;
}

static uint32_t s_len(const char *s) {
    uint32_t n = 0U;
    while (s && s[n]) n++;
    return n;
}

static int s_contains(const char *hay, uint32_t hlen, const char *needle) {
    uint32_t nlen = s_len(needle);
    if (nlen == 0U) return 1;
    if (hlen < nlen) return 0;
    for (uint32_t i = 0U; i + nlen <= hlen; ++i) {
        uint32_t j = 0U;
        while (j < nlen && hay[i + j] == needle[j]) j++;
        if (j == nlen) return 1;
    }
    return 0;
}

static void copy_cmd(const char *src) {
    uint32_t i = 0U;
    while (src[i] && i + 1U < sizeof(g_CmdBuf)) {
        g_CmdBuf[i] = src[i];
        i++;
    }
    g_CmdBuf[i] = '\0';
}

static void put_str(const char *s) {
    uint32_t w = 0U;
    WriteConsoleA(g_hout, s, s_len(s), &w, NULL);
}

static void put_u32(uint32_t v) {
    char buf[16];
    uint32_t i = 0U;
    if (v == 0U) {
        put_str("0");
        return;
    }
    while (v > 0U && i < 15U) {
        buf[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    char out[16];
    for (uint32_t j = 0U; j < i; ++j) out[j] = buf[i - 1U - j];
    out[i] = '\0';
    put_str(out);
}

static void put_hex8(uint32_t v) {
    static const char hd[] = "0123456789ABCDEF";
    char out[9];
    for (uint32_t i = 0U; i < 8U; ++i) {
        out[7U - i] = hd[(v >> (i * 4U)) & 0xFU];
    }
    out[8] = '\0';
    put_str(out);
}

static void __attribute__((noreturn)) fail(const char *tag, uint32_t detail) {
    put_str("[EXTM27] FAIL at ");
    put_str(tag);
    put_str(" detail=");
    put_u32(detail);
    put_str(" gle=");
    put_u32(GetLastError());
    put_str("\n");
    ExitProcess(1U);
}

static void __attribute__((noreturn)) fail_neg(const char *tag, uint32_t ex, uint32_t out_len,
                                               uint32_t err_len, const uint8_t *err_buf) {
    put_str("[EXTM27] FAIL at ");
    put_str(tag);
    put_str(" detail=");
    put_u32(ex);
    put_str(" out=");
    put_u32(out_len);
    put_str(" err=");
    put_u32(err_len);
    put_str(" gle=");
    put_u32(GetLastError());
    if (err_buf && err_len > 0U) {
        char snip[65];
        uint32_t n = (err_len < 64U) ? err_len : 64U;
        for (uint32_t i = 0U; i < n; ++i) {
            uint8_t c = err_buf[i];
            snip[i] = (c >= 32U && c <= 126U) ? (char)c : ' ';
        }
        snip[n] = '\0';
        put_str(" msg=\"");
        put_str(snip);
        put_str("\"");
    }
    put_str("\n");
    ExitProcess(1U);
}

static uint32_t crc32_ieee(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0U; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (uint32_t b = 0U; b < 8U; ++b) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

static uint32_t read_whole_file(const char *path, uint8_t *dst, uint32_t cap) {
    void *h = CreateFileA(path, GENERIC_READ, 1U, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE || !h) fail(path, 1U);
    uint32_t total = 0U;
    for (;;) {
        uint32_t chunk = (cap - total > 2048U) ? 2048U : (cap - total);
        if (chunk == 0U) {
            uint8_t extra = 0U;
            uint32_t got = 0U;
            if (ReadFile(h, &extra, 1U, &got, NULL) && got > 0U) {
                CloseHandle(h);
                fail("file_overflow", cap);
            }
            break;
        }
        uint32_t got = 0U;
        if (!ReadFile(h, dst + total, chunk, &got, NULL)) {
            CloseHandle(h);
            fail("read_file", total);
        }
        if (got == 0U) break;
        total += got;
    }
    if (!CloseHandle(h)) fail("close_rd", total);
    return total;
}

static void write_whole_file(const char *path, const uint8_t *src, uint32_t len) {
    void *h = CreateFileA(path, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE || !h) fail(path, 2U);
    uint32_t off = 0U;
    while (off < len) {
        uint32_t chunk = (len - off > 4096U) ? 4096U : (len - off);
        uint32_t put = 0U;
        if (!WriteFile(h, src + off, chunk, &put, NULL) || put == 0U) {
            CloseHandle(h);
            fail("write_file", off);
        }
        off += put;
    }
    if (!CloseHandle(h)) fail("close_wr", len);
}

typedef struct _FEED_CTX {
    void          *hWr;
    const uint8_t *data;
    uint32_t       len;
    uint32_t       written;
    int32_t        broken_ok;
    int32_t        err;
} FEED_CTX;

typedef struct _DRAIN_CTX {
    void     *hRd;
    uint8_t  *buf;
    uint32_t  cap;
    uint32_t  len;
    uint32_t  truncated;
} DRAIN_CTX;

static uint32_t __attribute__((ms_abi)) stdin_feeder_thread(void *arg) {
    FEED_CTX *ctx = (FEED_CTX *)arg;
    uint32_t off = 0U;
    while (off < ctx->len) {
        uint32_t chunk = (ctx->len - off > 768U) ? 768U : (ctx->len - off);
        uint32_t put = 0U;
        if (!WriteFile(ctx->hWr, ctx->data + off, chunk, &put, NULL)) {
            if (!ctx->broken_ok) ctx->err = 1;
            break;
        }
        if (put == 0U) {
            if (!ctx->broken_ok) ctx->err = 2;
            break;
        }
        off += put;
    }
    ctx->written = off;
    CloseHandle(ctx->hWr);
    return 0U;
}

static uint32_t __attribute__((ms_abi)) pipe_drain_thread(void *arg) {
    DRAIN_CTX *ctx = (DRAIN_CTX *)arg;
    uint8_t scratch[256];
    for (;;) {
        uint32_t got = 0U;
        if (ctx->len < ctx->cap) {
            uint32_t want = (ctx->cap - ctx->len > 512U) ? 512U : (ctx->cap - ctx->len);
            if (!ReadFile(ctx->hRd, ctx->buf + ctx->len, want, &got, NULL) || got == 0U) break;
            ctx->len += got;
        } else {
            if (!ReadFile(ctx->hRd, scratch, sizeof(scratch), &got, NULL) || got == 0U) break;
            ctx->truncated = 1U;
        }
    }
    CloseHandle(ctx->hRd);
    return 0U;
}

static void make_pipe_pair(void **hRd, void **hWr, int keepRdInherit, int keepWrInherit) {
    SEC_ATTR64 sa;
    zero_mem(&sa, sizeof(sa));
    sa.nLength = (uint32_t)sizeof(sa);
    sa.bInheritHandle = 1;
    if (!CreatePipe(hRd, hWr, &sa, 0U)) fail("CreatePipe", 0U);
    if (!keepRdInherit && !SetHandleInformation(*hRd, HANDLE_FLAG_INHERIT, 0U)) fail("SetHandleInfo_rd", 0U);
    if (!keepWrInherit && !SetHandleInformation(*hWr, HANDLE_FLAG_INHERIT, 0U)) fail("SetHandleInfo_wr", 0U);
}

typedef struct _RUN_RES {
    uint32_t exit_code;
    uint32_t out_len;
    uint32_t err_len;
    uint32_t out_trunc;
    uint32_t err_trunc;
    int32_t  feed_err;
} RUN_RES;

static RUN_RES run_child_piped(const char *app, const char *cmdline, const char *cwd,
                               const uint8_t *in_data, uint32_t in_len, int broken_stdin_ok,
                               uint8_t *out_buf, uint32_t out_cap,
                               uint8_t *err_buf, uint32_t err_cap) {
    void *in_rd = NULL, *in_wr = NULL;
    void *out_rd = NULL, *out_wr = NULL;
    void *err_rd = NULL, *err_wr = NULL;
    make_pipe_pair(&in_rd, &in_wr, 1, 0);
    make_pipe_pair(&out_rd, &out_wr, 0, 1);
    make_pipe_pair(&err_rd, &err_wr, 0, 1);

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    zero_mem(&si, sizeof(si));
    zero_mem(&pi, sizeof(pi));
    si.cb = (uint32_t)sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput  = in_rd;
    si.hStdOutput = out_wr;
    si.hStdError  = err_wr;

    copy_cmd(cmdline);
    if (!CreateProcessA(app, g_CmdBuf, NULL, NULL, 1, 0U, NULL, cwd, &si, &pi)) {
        CloseHandle(in_rd); CloseHandle(in_wr);
        CloseHandle(out_rd); CloseHandle(out_wr);
        CloseHandle(err_rd); CloseHandle(err_wr);
        fail(app, 3U);
    }

    /* Parent closes child-owned pipe ends immediately so EOF propagates cleanly */
    CloseHandle(in_rd);
    CloseHandle(out_wr);
    CloseHandle(err_wr);

    static FEED_CTX  fctx;
    static DRAIN_CTX ectx;
    zero_mem(&fctx, sizeof(fctx));
    zero_mem(&ectx, sizeof(ectx));

    void *hFeed = NULL;
    if (in_data && in_len > 0U) {
        fctx.hWr       = in_wr;
        fctx.data      = in_data;
        fctx.len       = in_len;
        fctx.broken_ok = broken_stdin_ok;
        hFeed = CreateThread(NULL, 0U, stdin_feeder_thread, &fctx, 0U, NULL);
        if (!hFeed) fail("CreateThread_feed", in_len);
    } else {
        CloseHandle(in_wr);
    }

    ectx.hRd = err_rd;
    ectx.buf = err_buf;
    ectx.cap = err_cap;
    void *hErr = CreateThread(NULL, 0U, pipe_drain_thread, &ectx, 0U, NULL);
    if (!hErr) fail("CreateThread_err", 0U);

    /* Main thread drains stdout concurrently */
    DRAIN_CTX octx;
    zero_mem(&octx, sizeof(octx));
    octx.hRd = out_rd;
    octx.buf = out_buf;
    octx.cap = out_cap;
    (void)pipe_drain_thread(&octx);

    if (hFeed) {
        if (WaitForSingleObject(hFeed, INFINITE) != WAIT_OBJECT_0) fail("wait_feed", 0U);
        CloseHandle(hFeed);
    }
    if (WaitForSingleObject(hErr, INFINITE) != WAIT_OBJECT_0) fail("wait_err", 0U);
    CloseHandle(hErr);

    if (WaitForSingleObject(pi.hProcess, INFINITE) != WAIT_OBJECT_0) fail("wait_proc", 0U);
    uint32_t ex = 0xFFFFFFFFU;
    if (!GetExitCodeProcess(pi.hProcess, &ex)) fail("get_exit", 0U);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    RUN_RES res;
    res.exit_code = ex;
    res.out_len   = octx.len;
    res.err_len   = ectx.len;
    res.out_trunc = octx.truncated;
    res.err_trunc = ectx.truncated;
    res.feed_err  = fctx.err;
    return res;
}

static const char *g_ArtifactPaths[M27_NUM_ARTIFACTS] = {
    "\\M27\\GFM.HTM",
    "\\M27\\XHTML.HTM",
    "\\M27\\SUB\\SUB.HTM",
    "\\M27\\BIN.GZ",
    "\\M27\\BIN.OUT",
    "\\M27\\FILE.GZ",
    "\\M27\\SUB\\DATA",
    "\\M27\\PIPE.HTM",
    "\\M27\\PIPE.GZ",
    "\\M27\\PIPE.OUT",
    "\\M27\\GZHDR.HEX",
};

static uint32_t append_str(char *dst, uint32_t pos, uint32_t cap, const char *s) {
    while (*s && pos + 1U < cap) dst[pos++] = *s++;
    dst[pos] = '\0';
    return pos;
}

static uint32_t append_u32(char *dst, uint32_t pos, uint32_t cap, uint32_t v) {
    char tmp[16];
    uint32_t n = 0U;
    if (v == 0U) {
        if (pos + 1U < cap) dst[pos++] = '0';
        dst[pos] = '\0';
        return pos;
    }
    while (v > 0U && n < 15U) { tmp[n++] = (char)('0' + (v % 10U)); v /= 10U; }
    while (n > 0U && pos + 1U < cap) dst[pos++] = tmp[--n];
    dst[pos] = '\0';
    return pos;
}

static uint32_t append_hex8(char *dst, uint32_t pos, uint32_t cap, uint32_t v) {
    static const char hd[] = "0123456789ABCDEF";
    for (uint32_t i = 0U; i < 8U && pos + 1U < cap; ++i) {
        dst[pos++] = hd[(v >> ((7U - i) * 4U)) & 0xFU];
    }
    dst[pos] = '\0';
    return pos;
}

static int parse_u32_dec(const char *s, uint32_t *idx, uint32_t len, uint32_t *out) {
    uint32_t i = *idx;
    if (i >= len || s[i] < '0' || s[i] > '9') return 0;
    uint32_t v = 0U;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        v = v * 10U + (uint32_t)(s[i] - '0');
        i++;
    }
    *idx = i;
    *out = v;
    return 1;
}

static int parse_hex8(const char *s, uint32_t *idx, uint32_t len, uint32_t *out) {
    uint32_t i = *idx;
    if (i + 8U > len) return 0;
    uint32_t v = 0U;
    for (uint32_t k = 0U; k < 8U; ++k) {
        char c = s[i + k];
        uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else return 0;
        v = (v << 4) | d;
    }
    *idx = i + 8U;
    *out = v;
    return 1;
}

static void verify_persist_mode(void) {
    uint32_t mlen = read_whole_file("\\M27\\MANIFEST.TXT", (uint8_t *)g_ManifestBuf, sizeof(g_ManifestBuf) - 1U);
    g_ManifestBuf[mlen] = '\0';

    uint32_t pos = 0U;
    uint32_t verified = 0U;
    for (uint32_t a = 0U; a < M27_NUM_ARTIFACTS; ++a) {
        const char *exp_path = g_ArtifactPaths[a];
        uint32_t plen = s_len(exp_path);
        if (pos + plen + 1U > mlen || !eq_mem(g_ManifestBuf + pos, exp_path, plen) || g_ManifestBuf[pos + plen] != ' ') {
            fail("manifest_path", a);
        }
        pos += plen + 1U;
        uint32_t exp_len = 0U, exp_crc = 0U;
        if (!parse_u32_dec(g_ManifestBuf, &pos, mlen, &exp_len)) fail("manifest_len", a);
        if (pos >= mlen || g_ManifestBuf[pos] != ' ') fail("manifest_sp", a);
        pos++;
        if (!parse_hex8(g_ManifestBuf, &pos, mlen, &exp_crc)) fail("manifest_crc", a);
        if (pos >= mlen || g_ManifestBuf[pos] != '\n') fail("manifest_nl", a);
        pos++;

        uint32_t got_len = read_whole_file(exp_path, g_TmpBuf, sizeof(g_TmpBuf));
        uint32_t got_crc = crc32_ieee(g_TmpBuf, got_len);
        if (got_len != exp_len || got_crc != exp_crc) {
            fail("persist_mismatch", a);
        }
        verified++;
    }
    if (pos != mlen || verified != M27_NUM_ARTIFACTS) fail("manifest_tail", verified);

    /* Confirm unlinked temporary DATA.GZ remains absent after reboot */
    if (GetFileAttributesA("\\M27\\SUB\\DATA.GZ") != INVALID_FILE_ATTRIBUTES) {
        fail("datagz_revived", 0U);
    }

    uint32_t files = (uint32_t)query_info(APEX64_PROC_INFO_OPEN_FILES);
    uint32_t finds = (uint32_t)query_info(APEX64_PROC_INFO_ACTIVE_FINDS);
    uint32_t pipes = (uint32_t)query_info(APEX64_PROC_INFO_ACTIVE_PIPES);
    uint32_t procs = (uint32_t)query_info(APEX64_PROC_INFO_ACTIVE_PROCS);
    uint32_t syncs = (uint32_t)query_info(APEX64_PROC_INFO_ACTIVE_SYNC);
    if (files || finds || pipes || procs || syncs) fail("persist_leaks", files + pipes + procs);

    put_str("[EXTM27_PERSIST] PASS files=");
    put_u32(verified);
    put_str(" unlinked_absent=OK manifest_crc=");
    put_hex8(crc32_ieee((const uint8_t *)g_ManifestBuf, mlen));
    put_str(" leaks=0\n");
    ExitProcess(0U);
}

static void ensure_dir(const char *path) {
    if (!CreateDirectoryA(path, NULL)) {
        if (GetLastError() != ERROR_ALREADY_EXISTS) fail(path, 4U);
    }
}

void __attribute__((ms_abi, noreturn)) mainCRTStartup(void) {
    g_hout = GetStdHandle(STD_OUTPUT_HANDLE);

    const char *cl = GetCommandLineA();
    if (cl && s_contains(cl, s_len(cl), "--verify-persist")) {
        verify_persist_mode();
    }

    /* Load deterministic fixtures from \APEX\ */
    uint32_t doc_len = read_whole_file("\\APEX\\M27DOC.MD", g_DocBuf, sizeof(g_DocBuf));
    uint32_t doc_crc = crc32_ieee(g_DocBuf, doc_len);
    if (doc_len != M27_DOC_EXP_LEN || doc_crc != M27_DOC_EXP_CRC) {
        fail("doc_fixture", doc_len);
    }
    uint32_t data_len = read_whole_file("\\APEX\\M27DATA.BIN", g_DataBuf, sizeof(g_DataBuf));
    uint32_t data_crc = crc32_ieee(g_DataBuf, data_len);
    if (data_len != M27_DATA_EXP_LEN || data_crc != M27_DATA_EXP_CRC) {
        fail("data_fixture", data_len);
    }
    uint32_t bad_len = read_whole_file("\\APEX\\M27BAD.GZ", g_TmpBuf, sizeof(g_TmpBuf));
    uint32_t bad_crc = crc32_ieee(g_TmpBuf, bad_len);
    if (bad_len != M27_BAD_EXP_LEN || bad_crc != M27_BAD_EXP_CRC) {
        fail("bad_fixture", bad_len);
    }

    ensure_dir("\\M27");
    ensure_dir("\\M27\\SUB");

    /* ---------------------------------------------------------------------
     * 1. MD2HTML.EXE (unmodified mity/md4c v0.6.0, MIT)
     * --------------------------------------------------------------------- */
    RUN_RES r = run_child_piped("\\APEX\\MD2HTML.EXE", "MD2HTML.EXE --version",
                                NULL, NULL, 0U, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U || !s_contains((const char *)g_OutBuf, r.out_len, "0.6.0")) {
        fail("md2html_ver", r.exit_code);
    }

    /* 1a. File-to-file GFM compilation */
    r = run_child_piped("\\APEX\\MD2HTML.EXE", "MD2HTML.EXE --github -o \\M27\\GFM.HTM \\APEX\\M27DOC.MD",
                        NULL, NULL, 0U, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U) fail("md2html_gfm", r.exit_code);
    uint32_t gfm_len = read_whole_file("\\M27\\GFM.HTM", g_TmpBuf, sizeof(g_TmpBuf));
    if (gfm_len < 1500U ||
        !s_contains((const char *)g_TmpBuf, gfm_len, "<table>") ||
        !s_contains((const char *)g_TmpBuf, gfm_len, "<del>stale claim</del>") ||
        !s_contains((const char *)g_TmpBuf, gfm_len, "APEX")) {
        fail("md2html_gfm_chk", gfm_len);
    }
    uint32_t gfm_crc = crc32_ieee(g_TmpBuf, gfm_len);

    /* 1b. Blocking stdin->stdout pipe (> 2048 B) full XHTML document */
    r = run_child_piped("\\APEX\\MD2HTML.EXE", "MD2HTML.EXE --full-html --xhtml",
                        NULL, g_DocBuf, doc_len, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U || r.feed_err != 0 || r.out_trunc || r.out_len < 1500U ||
        !s_contains((const char *)g_OutBuf, r.out_len, "<?xml version=") ||
        !s_contains((const char *)g_OutBuf, r.out_len, "</html>")) {
        fail("md2html_pipe", r.exit_code);
    }
    write_whole_file("\\M27\\XHTML.HTM", g_OutBuf, r.out_len);
    uint32_t xhtml_len = r.out_len;
    uint32_t xhtml_crc = crc32_ieee(g_OutBuf, xhtml_len);

    /* 1c. Inherited subdir CWD relative paths */
    write_whole_file("\\M27\\SUB\\SUB.MD", g_DocBuf, doc_len);
    r = run_child_piped("\\APEX\\MD2HTML.EXE", "MD2HTML.EXE -o sub.htm sub.md",
                        "C:\\M27\\SUB", NULL, 0U, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U) fail("md2html_sub", r.exit_code);
    uint32_t sub_len = read_whole_file("\\M27\\SUB\\SUB.HTM", g_TmpBuf, sizeof(g_TmpBuf));
    if (sub_len < 1500U || !s_contains((const char *)g_TmpBuf, sub_len, "<h1>")) {
        fail("md2html_sub_chk", sub_len);
    }
    uint32_t sub_crc = crc32_ieee(g_TmpBuf, sub_len);

    put_str("[M27_MD4C] ver=0.6.0 gfm=");
    put_u32(gfm_len); put_str(":"); put_hex8(gfm_crc);
    put_str(" xhtml=");
    put_u32(xhtml_len); put_str(":"); put_hex8(xhtml_crc);
    put_str(" sub=");
    put_u32(sub_len); put_str(":"); put_hex8(sub_crc);
    put_str("\n");

    /* ---------------------------------------------------------------------
     * 2. MINIGZIP.EXE (unmodified madler/zlib v1.3.2, Zlib License)
     * --------------------------------------------------------------------- */
    /* 2a. 8-bit binary-clean stdin->stdout compression (all 256 byte values, 4096 B) */
    r = run_child_piped("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE -c -6",
                        NULL, g_DataBuf, data_len, 0, g_BinGz, sizeof(g_BinGz), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U || r.feed_err != 0 || r.out_trunc || r.out_len < 20U || r.out_len >= data_len) {
        fail("zlib_pipe_comp", r.exit_code);
    }
    if (g_BinGz[0] != 0x1FU || g_BinGz[1] != 0x8BU || g_BinGz[2] != 0x08U) {
        fail("zlib_magic", g_BinGz[0]);
    }
    uint32_t bin_gz_len = r.out_len;
    uint32_t bin_gz_crc = crc32_ieee(g_BinGz, bin_gz_len);
    write_whole_file("\\M27\\BIN.GZ", g_BinGz, bin_gz_len);

    /* 2b. 8-bit binary-clean stdin->stdout decompression round-trip */
    r = run_child_piped("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE -d -c",
                        NULL, g_BinGz, bin_gz_len, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U || r.feed_err != 0 || r.out_trunc || r.out_len != data_len ||
        !eq_mem(g_OutBuf, g_DataBuf, data_len)) {
        fail("zlib_pipe_decomp", r.out_len);
    }
    write_whole_file("\\M27\\BIN.OUT", g_OutBuf, r.out_len);

    /* 2c. Subdir CWD in-place compress+unlink & decompress+unlink (lowercase strict 8.3) */
    write_whole_file("\\M27\\SUB\\DATA", g_DataBuf, data_len);
    r = run_child_piped("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE -1 data",
                        "C:\\M27\\SUB", NULL, 0U, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U) fail("zlib_file_comp", r.exit_code);
    if (GetFileAttributesA("\\M27\\SUB\\DATA") != INVALID_FILE_ATTRIBUTES) {
        fail("zlib_unlink_src", 0U);
    }
    uint32_t fgz_len = read_whole_file("\\M27\\SUB\\DATA.GZ", g_TmpBuf, sizeof(g_TmpBuf));
    if (fgz_len < 20U || fgz_len >= data_len || g_TmpBuf[0] != 0x1FU || g_TmpBuf[1] != 0x8BU) {
        fail("zlib_fgz_chk", fgz_len);
    }
    uint32_t fgz_crc = crc32_ieee(g_TmpBuf, fgz_len);
    write_whole_file("\\M27\\FILE.GZ", g_TmpBuf, fgz_len);

    r = run_child_piped("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE -d data.gz",
                        "C:\\M27\\SUB", NULL, 0U, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U) fail("zlib_file_decomp", r.exit_code);
    if (GetFileAttributesA("\\M27\\SUB\\DATA.GZ") != INVALID_FILE_ATTRIBUTES) {
        fail("zlib_unlink_gz", 0U);
    }
    uint32_t fraw_len = read_whole_file("\\M27\\SUB\\DATA", g_TmpBuf, sizeof(g_TmpBuf));
    if (fraw_len != data_len || !eq_mem(g_TmpBuf, g_DataBuf, data_len)) {
        fail("zlib_fraw_chk", fraw_len);
    }

    put_str("[M27_ZLIB] ver=1.3.2 bin_gz=");
    put_u32(bin_gz_len); put_str(":"); put_hex8(bin_gz_crc);
    put_str(" rt="); put_u32(data_len);
    put_str(" os="); put_u32((uint32_t)g_BinGz[9]);
    put_str(" file_gz=");
    put_u32(fgz_len); put_str(":"); put_hex8(fgz_crc);
    put_str(" unlink=OK\n");

    /* ---------------------------------------------------------------------
     * 3. 3-Utility Chained Pipeline:
     *    M27DOC.MD -> MD2HTML --github -> MINIGZIP -c -6 -> MINIGZIP -d -c
     *              -> XXD -l 48 (first 48 B of compressed gzip stream)
     * --------------------------------------------------------------------- */
    r = run_child_piped("\\APEX\\MD2HTML.EXE", "MD2HTML.EXE --github",
                        NULL, g_DocBuf, doc_len, 0, g_PipeHtm, sizeof(g_PipeHtm), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U || r.feed_err != 0 || r.out_trunc || r.out_len != gfm_len) {
        fail("pipe_md2html", r.out_len);
    }
    uint32_t pipe_htm_len = r.out_len;
    uint32_t pipe_htm_crc = crc32_ieee(g_PipeHtm, pipe_htm_len);
    if (pipe_htm_crc != gfm_crc) fail("pipe_vs_file_gfm", pipe_htm_crc);
    write_whole_file("\\M27\\PIPE.HTM", g_PipeHtm, pipe_htm_len);

    r = run_child_piped("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE -c -6",
                        NULL, g_PipeHtm, pipe_htm_len, 0, g_PipeGz, sizeof(g_PipeGz), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U || r.feed_err != 0 || r.out_trunc || r.out_len < 48U || r.out_len >= pipe_htm_len) {
        fail("pipe_gzip", r.out_len);
    }
    uint32_t pipe_gz_len = r.out_len;
    uint32_t pipe_gz_crc = crc32_ieee(g_PipeGz, pipe_gz_len);
    write_whole_file("\\M27\\PIPE.GZ", g_PipeGz, pipe_gz_len);

    r = run_child_piped("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE -d -c",
                        NULL, g_PipeGz, pipe_gz_len, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U || r.feed_err != 0 || r.out_trunc || r.out_len != pipe_htm_len ||
        !eq_mem(g_OutBuf, g_PipeHtm, pipe_htm_len)) {
        fail("pipe_gunzip", r.out_len);
    }
    write_whole_file("\\M27\\PIPE.OUT", g_OutBuf, r.out_len);

    /* XXD.EXE reads first 48 B of PIPE.GZ and exits early (broken_stdin_ok=1) */
    r = run_child_piped("\\APEX\\XXD.EXE", "XXD.EXE -l 48",
                        NULL, g_PipeGz, pipe_gz_len, 1, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (r.exit_code != 0U || r.out_trunc || r.out_len != 204U ||
        !s_contains((const char *)g_OutBuf, r.out_len, "00000000: 1f8b 08")) {
        fail("pipe_xxd", r.out_len);
    }
    uint32_t hdr_hex_len = r.out_len;
    uint32_t hdr_hex_crc = crc32_ieee(g_OutBuf, hdr_hex_len);
    write_whole_file("\\M27\\GZHDR.HEX", g_OutBuf, hdr_hex_len);

    put_str("[M27_CHAIN] htm=");
    put_u32(pipe_htm_len);
    put_str(" gz="); put_u32(pipe_gz_len); put_str(":"); put_hex8(pipe_gz_crc);
    put_str(" rt=OK xxd="); put_u32(hdr_hex_len); put_str(":"); put_hex8(hdr_hex_crc);
    put_str("\n");

    /* ---------------------------------------------------------------------
     * 4. Negative Error-Exit & stderr Capture (4 cases)
     * --------------------------------------------------------------------- */
    RUN_RES n1 = run_child_piped("\\APEX\\MD2HTML.EXE", "MD2HTML.EXE --no-such-flag",
                                 NULL, NULL, 0U, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (n1.exit_code == 0U || n1.err_len == 0U) {
        fail_neg("neg_md_flag", n1.exit_code, n1.out_len, n1.err_len, g_ErrBuf);
    }

    RUN_RES n2 = run_child_piped("\\APEX\\MD2HTML.EXE", "MD2HTML.EXE \\M27\\NOFILE.MD",
                                 NULL, NULL, 0U, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (n2.exit_code == 0U || n2.err_len == 0U ||
        !s_contains((const char *)g_ErrBuf, n2.err_len, "Cannot open")) {
        fail_neg("neg_md_missing", n2.exit_code, n2.out_len, n2.err_len, g_ErrBuf);
    }

    RUN_RES n3 = run_child_piped("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE \\M27\\NOFILE",
                                 NULL, NULL, 0U, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (n3.exit_code == 0U || n3.err_len == 0U) {
        fail_neg("neg_gz_missing", n3.exit_code, n3.out_len, n3.err_len, g_ErrBuf);
    }

    RUN_RES n4 = run_child_piped("\\APEX\\MINIGZIP.EXE", "MINIGZIP.EXE -d -c \\APEX\\M27BAD.GZ",
                                 NULL, NULL, 0U, 0, g_OutBuf, sizeof(g_OutBuf), g_ErrBuf, sizeof(g_ErrBuf));
    if (n4.exit_code == 0U || n4.err_len == 0U) {
        fail_neg("neg_gz_corrupt", n4.exit_code, n4.out_len, n4.err_len, g_ErrBuf);
    }

    put_str("[M27_NEG] md_flag="); put_u32(n1.exit_code);
    put_str(" md_miss="); put_u32(n2.exit_code);
    put_str(" gz_miss="); put_u32(n3.exit_code);
    put_str(" gz_bad="); put_u32(n4.exit_code);
    put_str(" stderr_all=OK\n");

    /* ---------------------------------------------------------------------
     * 5. Write deterministic manifest for Boot 2 fresh-boot persistence
     * --------------------------------------------------------------------- */
    uint32_t mpos = 0U;
    for (uint32_t a = 0U; a < M27_NUM_ARTIFACTS; ++a) {
        uint32_t flen = read_whole_file(g_ArtifactPaths[a], g_TmpBuf, sizeof(g_TmpBuf));
        uint32_t fcrc = crc32_ieee(g_TmpBuf, flen);
        mpos = append_str(g_ManifestBuf, mpos, sizeof(g_ManifestBuf), g_ArtifactPaths[a]);
        mpos = append_str(g_ManifestBuf, mpos, sizeof(g_ManifestBuf), " ");
        mpos = append_u32(g_ManifestBuf, mpos, sizeof(g_ManifestBuf), flen);
        mpos = append_str(g_ManifestBuf, mpos, sizeof(g_ManifestBuf), " ");
        mpos = append_hex8(g_ManifestBuf, mpos, sizeof(g_ManifestBuf), fcrc);
        mpos = append_str(g_ManifestBuf, mpos, sizeof(g_ManifestBuf), "\n");
    }
    write_whole_file("\\M27\\MANIFEST.TXT", (const uint8_t *)g_ManifestBuf, mpos);
    uint32_t manifest_crc = crc32_ieee((const uint8_t *)g_ManifestBuf, mpos);

    uint32_t files = (uint32_t)query_info(APEX64_PROC_INFO_OPEN_FILES);
    uint32_t finds = (uint32_t)query_info(APEX64_PROC_INFO_ACTIVE_FINDS);
    uint32_t pipes = (uint32_t)query_info(APEX64_PROC_INFO_ACTIVE_PIPES);
    uint32_t procs = (uint32_t)query_info(APEX64_PROC_INFO_ACTIVE_PROCS);
    uint32_t syncs = (uint32_t)query_info(APEX64_PROC_INFO_ACTIVE_SYNC);
    if (files || finds || pipes || procs || syncs) fail("final_leaks", files + pipes + procs);

    put_str("[EXTM27] PASS utils=3 artifacts=11 neg=4 manifest_crc=");
    put_hex8(manifest_crc);
    put_str(" files=0 finds=0 pipes=0 procs=0 sync=0\n");
    ExitProcess(0U);
}
