/*
 * Apex OS — Clean-Room Ring 3 PE32+ MSVCRT.DLL (Milestone 13)
 * Provides the minimum Win64 MS-ABI C runtime surface required by a normally
 * CRT-linked MinGW-w64 console executable (crt2.o + standard stdio/stdlib/string).
 */
#include <stdint.h>
#include <stddef.h>

#define SYSCALL64_TERMINATE_PROCESS  0x0003ULL
#define SYSCALL64_WRITE_CONSOLE      0x0008ULL
#define SYSCALL64_ALLOC_VM_EX        0x000CULL
#define SYSCALL64_OPEN_FILE          0x0011ULL
#define SYSCALL64_READ_FILE          0x0012ULL
#define SYSCALL64_CLOSE_HANDLE       0x0013ULL
#define SYSCALL64_GET_COMMAND_LINE   0x0014ULL
#define SYSCALL64_SLEEP              0x0022ULL
#define CRT_STATUS_PENDING           ((int32_t)0x00000103L)
#define CRT_STATUS_END_OF_FILE       ((int32_t)0xC0000011L)
#define CRT_STATUS_PIPE_BROKEN       ((int32_t)0xC000014BL)
#define CRT_STD_INPUT_HANDLE         0xFFFFFFF6ULL

#define PAGE64_RW                    0x0000000000000002ULL
#define PAGE64_USER                  0x0000000000000004ULL
#define PAGE64_NX                    0x8000000000000000ULL

/* Exported writable CRT data symbols (placed in page-aligned .data RW+NX) */
int32_t _fmode   = 0;
int32_t _commode = 0;
static char g_cmdline_buf[256] = "APEX.EXE";
char *_acmdln    = g_cmdline_buf;
static char *g_empty_env[1] = { NULL };
char **__initenv = g_empty_env;
static int32_t g_argc = 0;
static char *g_argv[16] = { NULL };
static int32_t g_errno_val = 0;

/* Exact 48-byte MinGW-w64 x64 struct _iobuf layout */
typedef struct _CRT_FILE {
    char    *_ptr;
    int32_t  _cnt;
    int32_t  _pad0;
    char    *_base;
    int32_t  _flag;
    int32_t  _file;
    int32_t  _charbuf;
    int32_t  _bufsiz;
    char    *_tmpfname;
} CRT_FILE;

#define CRT_STREAM_MAGIC 0x46494C45U /* 'FILE' */
typedef struct _CRT_STREAM {
    CRT_FILE File;
    uint32_t Magic;
    uint32_t Eof;
    uint32_t Err;
    int32_t  UngetCh;
    uint64_t Handle;
    uint64_t Pos;
    uint32_t BufPos;
    uint32_t BufLen;
    uint8_t  Buf[512];
} CRT_STREAM;

CRT_FILE _iob[3] = {
    { NULL, 0, 0, NULL, 1, 0, 0, 0, NULL },
    { NULL, 0, 0, NULL, 2, 1, 0, 0, NULL },
    { NULL, 0, 0, NULL, 2, 2, 0, 0, NULL }
};
static int32_t g_next_fd = 3;

typedef void (__attribute__((ms_abi)) *CRT_ATEXIT_FN)(void);
typedef int  (__attribute__((ms_abi)) *CRT_INIT_E_FN)(void);

static CRT_ATEXIT_FN g_atexit_tbl[32];
static uint32_t      g_atexit_cnt = 0U;

/* Internal 256 KiB CRT heap arena */
#define CRT_HEAP_ARENA_SZ (256U * 1024U)
#define CRT_BLK_MAGIC     0x4D535643U

typedef struct _CRT_BLK {
    uint32_t        Magic;
    uint32_t        InUse;
    uint64_t        Size;
    struct _CRT_BLK *Next;
} CRT_BLK;

static CRT_BLK *g_crt_heap_head = NULL;

static inline int64_t crt_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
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

static CRT_STREAM g_stdin_stream;
static int32_t    g_stdin_init = 0;

static CRT_STREAM *crt_get_stdin_stream(void) {
    if (!g_stdin_init) {
        g_stdin_stream.File._file = 0;
        g_stdin_stream.File._flag = 1;
        g_stdin_stream.Magic      = CRT_STREAM_MAGIC;
        g_stdin_stream.Eof        = 0U;
        g_stdin_stream.Err        = 0U;
        g_stdin_stream.UngetCh    = -1;
        g_stdin_stream.Handle     = CRT_STD_INPUT_HANDLE;
        g_stdin_stream.Pos        = 0ULL;
        g_stdin_stream.BufPos     = 0U;
        g_stdin_stream.BufLen     = 0U;
        g_stdin_init = 1;
    }
    return &g_stdin_stream;
}

static inline uint64_t crt_is_stderr(void *stream) {
    if (!stream) return 0ULL;
    if (stream == &_iob[2]) return 1ULL;
    if (((const CRT_FILE *)stream)->_file == 2) return 1ULL;
    return 0ULL;
}

static void crt_write_stream(uint64_t is_stderr, const char *s, size_t len) {
    size_t off = 0;
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > 4096U) chunk = 4096U;
        uint32_t got_w = 0U;
        int32_t st = (int32_t)crt_syscall4(SYSCALL64_WRITE_CONSOLE,
                                           (uint64_t)(uintptr_t)(s + off),
                                           (uint64_t)chunk,
                                           (uint64_t)(uintptr_t)&got_w,
                                           is_stderr);
        if (st == CRT_STATUS_PENDING) {
            (void)crt_syscall4(SYSCALL64_SLEEP, 0ULL, 0ULL, 0ULL, 0ULL);
            continue;
        }
        if (st < 0) break;
        off += (got_w > 0U) ? (size_t)got_w : chunk;
    }
}

static void crt_write_stdout(const char *s, size_t len) {
    crt_write_stream(0ULL, s, len);
}

static void crt_ensure_heap(void) {
    if (g_crt_heap_head) return;
    uint64_t base = 0ULL;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_ALLOC_VM_EX,
                                       0ULL,
                                       CRT_HEAP_ARENA_SZ,
                                       PAGE64_USER | PAGE64_RW | PAGE64_NX,
                                       (uint64_t)(uintptr_t)&base);
    if (st < 0 || base == 0ULL) return;
    CRT_BLK *blk = (CRT_BLK *)(uintptr_t)base;
    blk->Magic = CRT_BLK_MAGIC;
    blk->InUse = 0U;
    blk->Size  = CRT_HEAP_ARENA_SZ - sizeof(CRT_BLK);
    blk->Next  = NULL;
    g_crt_heap_head = blk;
}

__attribute__((ms_abi, section(".text.entry")))
int32_t DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}

/* =========================================================================
 * MinGW crt2.o Startup & Lifecycle Exports
 * ========================================================================= */
__attribute__((ms_abi))
int32_t __getmainargs(int32_t *pargc, char ***pargv, char ***penvp, int32_t dowildcard, void *startinfo) {
    (void)dowildcard; (void)startinfo;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_GET_COMMAND_LINE,
                                       (uint64_t)(uintptr_t)g_cmdline_buf,
                                       sizeof(g_cmdline_buf), 0, 0);
    if (st < 0) {
        g_cmdline_buf[0] = '\0';
    }
    g_argc = 0;
    char *p = g_cmdline_buf;
    while (*p && g_argc < 15) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (*p == '"') {
            p++;
            g_argv[g_argc++] = p;
            while (*p && *p != '"') p++;
            if (*p == '"') { *p = '\0'; p++; }
        } else {
            g_argv[g_argc++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) { *p = '\0'; p++; }
        }
    }
    if (g_argc == 0) {
        g_argv[0] = g_cmdline_buf;
        g_argc = 1;
    }
    g_argv[g_argc] = NULL;
    if (pargc) *pargc = g_argc;
    if (pargv) *pargv = g_argv;
    if (penvp) *penvp = g_empty_env;
    return 0;
}

__attribute__((ms_abi))
void __set_app_type(int32_t app_type) { (void)app_type; }

__attribute__((ms_abi))
void __setusermatherr(void *fn) { (void)fn; }

__attribute__((ms_abi))
int32_t __lconv_init(void) { return 0; }

__attribute__((ms_abi))
void _initterm(CRT_ATEXIT_FN *start, CRT_ATEXIT_FN *end) {
    if (!start || !end) return;
    while (start < end) {
        if (*start) (*start)();
        start++;
    }
}

__attribute__((ms_abi))
int32_t _initterm_e(CRT_INIT_E_FN *start, CRT_INIT_E_FN *end) {
    if (!start || !end) return 0;
    while (start < end) {
        if (*start) {
            int r = (*start)();
            if (r != 0) return r;
        }
        start++;
    }
    return 0;
}

__attribute__((ms_abi))
void *_onexit(void *fn) {
    if (!fn || g_atexit_cnt >= 32U) return NULL;
    g_atexit_tbl[g_atexit_cnt++] = (CRT_ATEXIT_FN)fn;
    return fn;
}

__attribute__((ms_abi))
int32_t atexit(void *fn) {
    return _onexit(fn) ? 0 : -1;
}

__attribute__((ms_abi))
void *__dllonexit(void *fn, void ***pbegin, void ***pend) {
    (void)pbegin; (void)pend;
    return _onexit(fn);
}

__attribute__((ms_abi))
void _cexit(void) {
    while (g_atexit_cnt > 0U) {
        g_atexit_cnt--;
        if (g_atexit_tbl[g_atexit_cnt]) g_atexit_tbl[g_atexit_cnt]();
    }
}

__attribute__((ms_abi))
void exit(int32_t code) {
    _cexit();
    crt_syscall4(SYSCALL64_TERMINATE_PROCESS, 0, (uint64_t)(uint32_t)code, 0, 0);
    for (;;) {}
}

__attribute__((ms_abi))
void _exit(int32_t code) {
    crt_syscall4(SYSCALL64_TERMINATE_PROCESS, 0, (uint64_t)(uint32_t)code, 0, 0);
    for (;;) {}
}

__attribute__((ms_abi))
void _amsg_exit(int32_t msg) {
    crt_syscall4(SYSCALL64_TERMINATE_PROCESS, 0, (uint64_t)(uint32_t)(0xE0000000U | (uint32_t)msg), 0, 0);
    for (;;) {}
}

__attribute__((ms_abi))
void abort(void) {
    crt_syscall4(SYSCALL64_TERMINATE_PROCESS, 0, 3ULL, 0, 0);
    for (;;) {}
}

__attribute__((ms_abi))
int32_t __C_specific_handler(void *a, void *b, void *c, void *d) {
    (void)a; (void)b; (void)c; (void)d;
    return 1;
}

__attribute__((ms_abi))
CRT_FILE *__iob_func(void) { return &_iob[0]; }

__attribute__((ms_abi))
CRT_FILE *__acrt_iob_func(uint32_t idx) { return (idx < 3U) ? &_iob[idx] : &_iob[1]; }

__attribute__((ms_abi))
void _lock(int32_t locknum) { (void)locknum; }

__attribute__((ms_abi))
void _unlock(int32_t locknum) { (void)locknum; }

__attribute__((ms_abi))
void *signal(int32_t sig, void *handler) { (void)sig; (void)handler; return NULL; }

__attribute__((ms_abi))
void *_set_invalid_parameter_handler(void *fn) { (void)fn; return NULL; }

__attribute__((ms_abi))
int32_t *__p__fmode(void) { return &_fmode; }

__attribute__((ms_abi))
int32_t *__p__commode(void) { return &_commode; }

__attribute__((ms_abi))
int32_t *__p___argc(void) { return &g_argc; }

__attribute__((ms_abi))
char ***__p___argv(void) { static char **p = g_argv; return &p; }

__attribute__((ms_abi))
char **__p__acmdln(void) { return &_acmdln; }

__attribute__((ms_abi))
int32_t *_errno(void) { return &g_errno_val; }

/* =========================================================================
 * Heap & Memory Functions
 * ========================================================================= */
__attribute__((ms_abi))
void *malloc(size_t sz) {
    crt_ensure_heap();
    if (!g_crt_heap_head || sz > CRT_HEAP_ARENA_SZ) return NULL;
    uint64_t need = (sz == 0) ? 16ULL : (((uint64_t)sz + 15ULL) & ~15ULL);
    CRT_BLK *cur = g_crt_heap_head;
    while (cur) {
        if (!cur->InUse && cur->Size >= need) {
            if (cur->Size >= need + sizeof(CRT_BLK) + 16ULL) {
                CRT_BLK *sp = (CRT_BLK *)((uint8_t *)cur + sizeof(CRT_BLK) + need);
                sp->Magic = CRT_BLK_MAGIC;
                sp->InUse = 0U;
                sp->Size  = cur->Size - need - sizeof(CRT_BLK);
                sp->Next  = cur->Next;
                cur->Size = need;
                cur->Next = sp;
            }
            cur->InUse = 1U;
            return (uint8_t *)cur + sizeof(CRT_BLK);
        }
        cur = cur->Next;
    }
    return NULL;
}

__attribute__((ms_abi))
void *calloc(size_t nmemb, size_t sz) {
    if (nmemb != 0 && sz > (size_t)-1 / nmemb) return NULL;
    size_t total = nmemb * sz;
    uint8_t *p = (uint8_t *)malloc(total);
    if (!p) return NULL;
    for (size_t i = 0; i < total; ++i) p[i] = 0U;
    return p;
}

__attribute__((ms_abi))
void free(void *ptr) {
    if (!ptr) return;
    CRT_BLK *blk = (CRT_BLK *)((uint8_t *)ptr - sizeof(CRT_BLK));
    if (blk->Magic != CRT_BLK_MAGIC || !blk->InUse) return;
    blk->InUse = 0U;
    CRT_BLK *cur = g_crt_heap_head;
    while (cur && cur->Next) {
        if (!cur->InUse && !cur->Next->InUse) {
            cur->Size += sizeof(CRT_BLK) + cur->Next->Size;
            cur->Next  = cur->Next->Next;
        } else {
            cur = cur->Next;
        }
    }
}

__attribute__((ms_abi))
void *realloc(void *ptr, size_t sz) {
    if (!ptr) return malloc(sz);
    CRT_BLK *old = (CRT_BLK *)((uint8_t *)ptr - sizeof(CRT_BLK));
    if (old->Magic != CRT_BLK_MAGIC) return NULL;
    void *n = malloc(sz);
    if (!n) return NULL;
    size_t cp = (sz < (size_t)old->Size) ? sz : (size_t)old->Size;
    uint8_t *d = (uint8_t *)n;
    const uint8_t *s = (const uint8_t *)ptr;
    for (size_t i = 0; i < cp; ++i) d[i] = s[i];
    free(ptr);
    return n;
}

__attribute__((ms_abi))
void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

__attribute__((ms_abi))
void *memmove(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s) {
        for (size_t i = 0; i < n; ++i) d[i] = s[i];
    } else if (d > s) {
        for (size_t i = n; i > 0; --i) d[i - 1U] = s[i - 1U];
    }
    return dst;
}

__attribute__((ms_abi))
void *memset(void *dst, int32_t c, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    for (size_t i = 0; i < n; ++i) d[i] = (uint8_t)c;
    return dst;
}

__attribute__((ms_abi))
int32_t memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) return (int32_t)pa[i] - (int32_t)pb[i];
    }
    return 0;
}

__attribute__((ms_abi))
size_t strlen(const char *s) {
    size_t n = 0;
    while (s && s[n]) n++;
    return n;
}

__attribute__((ms_abi))
int32_t strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (int32_t)(uint8_t)*a - (int32_t)(uint8_t)*b;
}

__attribute__((ms_abi))
int32_t strncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (a[i] != b[i] || a[i] == '\0') return (int32_t)(uint8_t)a[i] - (int32_t)(uint8_t)b[i];
    }
    return 0;
}

__attribute__((ms_abi))
char *strcpy(char *dst, const char *src) {
    char *r = dst;
    while ((*dst++ = *src++) != '\0') {}
    return r;
}

__attribute__((ms_abi))
char *strchr(const char *s, int32_t c) {
    while (*s) {
        if (*s == (char)c) return (char *)s;
        s++;
    }
    return (c == 0) ? (char *)s : NULL;
}

__attribute__((ms_abi))
const char *strerror(int32_t errnum) {
    (void)errnum;
    return "error";
}

/* =========================================================================
 * Console Stdio & Win64 MS-ABI Formatter
 * ========================================================================= */
static size_t crt_vformat(char *out, size_t cap, const char *fmt, __builtin_ms_va_list ap) {
    size_t pos = 0;
    while (fmt && *fmt) {
        if (*fmt != '%') {
            if (pos + 1U < cap) out[pos] = *fmt;
            pos++; fmt++;
            continue;
        }
        fmt++;
        if (*fmt == '%') {
            if (pos + 1U < cap) out[pos] = '%';
            pos++; fmt++;
            continue;
        }
        int left_align = 0, zero_pad = 0, plus_sign = 0, space_sign = 0, alt_form = 0;
        for (;;) {
            if (*fmt == '-') { left_align = 1; fmt++; }
            else if (*fmt == '0') { zero_pad = 1; fmt++; }
            else if (*fmt == '+') { plus_sign = 1; fmt++; }
            else if (*fmt == ' ') { space_sign = 1; fmt++; }
            else if (*fmt == '#') { alt_form = 1; fmt++; }
            else break;
        }
        if (left_align) zero_pad = 0;

        int width = 0;
        if (*fmt == '*') {
            width = __builtin_va_arg(ap, int);
            if (width < 0) { left_align = 1; zero_pad = 0; width = -width; }
            fmt++;
        } else {
            while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); fmt++; }
        }

        int prec = -1;
        if (*fmt == '.') {
            fmt++;
            prec = 0;
            if (*fmt == '*') {
                prec = __builtin_va_arg(ap, int);
                if (prec < 0) prec = -1;
                fmt++;
            } else {
                while (*fmt >= '0' && *fmt <= '9') { prec = prec * 10 + (*fmt - '0'); fmt++; }
            }
        }

        int is_long = 0;
        if (*fmt == 'l') { is_long = 1; fmt++; if (*fmt == 'l') { is_long = 2; fmt++; } }
        else if (*fmt == 'z' || *fmt == 't' || *fmt == 'j') { is_long = 2; fmt++; }
        else if (*fmt == 'h') { fmt++; if (*fmt == 'h') fmt++; }
        else if (*fmt == 'I' && fmt[1] == '6' && fmt[2] == '4') { is_long = 2; fmt += 3; }

        char spec = *fmt ? *fmt++ : '\0';
        char tmp[64];
        size_t tlen = 0;
        if (spec == 's') {
            const char *s = __builtin_va_arg(ap, const char *);
            if (!s) s = "(null)";
            size_t slen = 0;
            while (s[slen] && (prec < 0 || (int)slen < prec)) slen++;
            int pad = (width > (int)slen) ? (width - (int)slen) : 0;
            if (!left_align) {
                for (int i = 0; i < pad; ++i) { if (pos + 1U < cap) out[pos] = ' '; pos++; }
            }
            for (size_t i = 0; i < slen; ++i) { if (pos + 1U < cap) out[pos] = s[i]; pos++; }
            if (left_align) {
                for (int i = 0; i < pad; ++i) { if (pos + 1U < cap) out[pos] = ' '; pos++; }
            }
            continue;
        } else if (spec == 'c') {
            char c = (char)__builtin_va_arg(ap, int);
            int pad = (width > 1) ? (width - 1) : 0;
            if (!left_align) {
                for (int i = 0; i < pad; ++i) { if (pos + 1U < cap) out[pos] = ' '; pos++; }
            }
            if (pos + 1U < cap) out[pos] = c;
            pos++;
            if (left_align) {
                for (int i = 0; i < pad; ++i) { if (pos + 1U < cap) out[pos] = ' '; pos++; }
            }
            continue;
        }

        char prefix[4];
        int plen = 0;
        if (spec == 'd' || spec == 'i') {
            int64_t v = (is_long == 2) ? __builtin_va_arg(ap, int64_t) : (int64_t)__builtin_va_arg(ap, int32_t);
            uint64_t uv = (v < 0) ? (uint64_t)(-v) : (uint64_t)v;
            if (v < 0) prefix[plen++] = '-';
            else if (plus_sign) prefix[plen++] = '+';
            else if (space_sign) prefix[plen++] = ' ';
            if (uv != 0ULL || prec != 0) {
                do { tmp[tlen++] = (char)('0' + (uv % 10ULL)); uv /= 10ULL; } while (uv > 0ULL);
            }
        } else if (spec == 'u') {
            uint64_t uv = (is_long == 2) ? __builtin_va_arg(ap, uint64_t) : (uint64_t)__builtin_va_arg(ap, uint32_t);
            if (uv != 0ULL || prec != 0) {
                do { tmp[tlen++] = (char)('0' + (uv % 10ULL)); uv /= 10ULL; } while (uv > 0ULL);
            }
        } else if (spec == 'x' || spec == 'X' || spec == 'p') {
            uint64_t uv = (spec == 'p' || is_long == 2) ? __builtin_va_arg(ap, uint64_t) : (uint64_t)__builtin_va_arg(ap, uint32_t);
            const char *hex = (spec == 'X') ? "0123456789ABCDEF" : "0123456789abcdef";
            if ((alt_form && uv != 0ULL) || spec == 'p') {
                prefix[plen++] = '0';
                prefix[plen++] = (spec == 'X') ? 'X' : 'x';
            }
            if (uv != 0ULL || prec != 0) {
                do { tmp[tlen++] = hex[uv & 0xFULL]; uv >>= 4; } while (uv > 0ULL);
            }
        } else if (spec == 'o') {
            uint64_t uv = (is_long == 2) ? __builtin_va_arg(ap, uint64_t) : (uint64_t)__builtin_va_arg(ap, uint32_t);
            if (uv != 0ULL || prec != 0) {
                do { tmp[tlen++] = (char)('0' + (uv & 7ULL)); uv >>= 3; } while (uv > 0ULL);
            }
            if (alt_form && (tlen == 0 || tmp[tlen - 1] != '0')) tmp[tlen++] = '0';
        } else {
            continue;
        }

        int num_zeros = (prec > (int)tlen) ? (prec - (int)tlen) : 0;
        int total_len = plen + num_zeros + (int)tlen;
        int pad = (width > total_len) ? (width - total_len) : 0;
        if (zero_pad && prec < 0) {
            num_zeros += pad;
            pad = 0;
        }
        if (!left_align) {
            for (int i = 0; i < pad; ++i) { if (pos + 1U < cap) out[pos] = ' '; pos++; }
        }
        for (int i = 0; i < plen; ++i) { if (pos + 1U < cap) out[pos] = prefix[i]; pos++; }
        for (int i = 0; i < num_zeros; ++i) { if (pos + 1U < cap) out[pos] = '0'; pos++; }
        while (tlen > 0U) {
            tlen--;
            if (pos + 1U < cap) out[pos] = tmp[tlen];
            pos++;
        }
        if (left_align) {
            for (int i = 0; i < pad; ++i) { if (pos + 1U < cap) out[pos] = ' '; pos++; }
        }
    }
    if (cap > 0U) out[(pos < cap) ? pos : (cap - 1U)] = '\0';
    return pos;
}

__attribute__((ms_abi))
int32_t putchar(int32_t c) {
    char ch = (char)c;
    crt_write_stdout(&ch, 1U);
    return (int32_t)(uint8_t)ch;
}

__attribute__((ms_abi))
int32_t fputc(int32_t c, void *stream) {
    if (stream) ((CRT_FILE *)stream)->_cnt = 0;
    char ch = (char)c;
    crt_write_stream(crt_is_stderr(stream), &ch, 1U);
    return (int32_t)(uint8_t)ch;
}

__attribute__((ms_abi))
int32_t fputs(const char *s, void *stream) {
    if (!s) return -1;
    crt_write_stream(crt_is_stderr(stream), s, strlen(s));
    return 0;
}

__attribute__((ms_abi))
int32_t puts(const char *s) {
    if (!s) return -1;
    crt_write_stream(0ULL, s, strlen(s));
    crt_write_stream(0ULL, "\n", 1U);
    return 0;
}

__attribute__((ms_abi))
size_t fwrite(const void *ptr, size_t size, size_t nmemb, void *stream) {
    if (!ptr || size == 0 || nmemb == 0) return 0;
    crt_write_stream(crt_is_stderr(stream), (const char *)ptr, size * nmemb);
    return nmemb;
}

__attribute__((ms_abi))
int32_t fflush(void *stream) { (void)stream; return 0; }

__attribute__((ms_abi))
int32_t vfprintf(void *stream, const char *fmt, __builtin_ms_va_list ap) {
    char buf[1024];
    size_t n = crt_vformat(buf, sizeof(buf), fmt, ap);
    size_t out_n = (n < sizeof(buf) - 1U) ? n : (sizeof(buf) - 1U);
    crt_write_stream(crt_is_stderr(stream), buf, out_n);
    return (int32_t)out_n;
}

__attribute__((ms_abi))
int32_t fprintf(void *stream, const char *fmt, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, fmt);
    int32_t r = vfprintf(stream, fmt, ap);
    __builtin_ms_va_end(ap);
    return r;
}

__attribute__((ms_abi))
int32_t printf(const char *fmt, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, fmt);
    int32_t r = vfprintf(&_iob[1], fmt, ap);
    __builtin_ms_va_end(ap);
    return r;
}

__attribute__((ms_abi))
int32_t snprintf(char *dst, size_t cap, const char *fmt, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, fmt);
    size_t n = crt_vformat(dst, cap, fmt, ap);
    __builtin_ms_va_end(ap);
    return (int32_t)n;
}

__attribute__((ms_abi))
int32_t sprintf(char *dst, const char *fmt, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, fmt);
    size_t n = crt_vformat(dst, 1024U, fmt, ap);
    __builtin_ms_va_end(ap);
    return (int32_t)n;
}

/* Additional MinGW-w64 v11 CRT / libmingwex exports */
int32_t __mb_cur_max = 1;

__attribute__((ms_abi))
uint32_t ___lc_codepage_func(void) { return 0U; }

__attribute__((ms_abi))
int32_t ___mb_cur_max_func(void) { return __mb_cur_max; }

__attribute__((ms_abi))
void _fpreset(void) {}

__attribute__((ms_abi))
void _c_exit(void) {}

__attribute__((ms_abi))
int32_t _setmode(int32_t fd, int32_t mode) { (void)fd; return mode; }

__attribute__((ms_abi))
int32_t _fileno(void *stream) { return stream ? ((CRT_FILE *)stream)->_file : -1; }

typedef struct _CRT_LCONV {
    char *decimal_point;
    char *thousands_sep;
    char *grouping;
    char *int_curr_symbol;
    char *currency_symbol;
    char *mon_decimal_point;
    char *mon_thousands_sep;
    char *mon_grouping;
    char *positive_sign;
    char *negative_sign;
} CRT_LCONV;

static char g_lconv_dot[] = ".";
static char g_lconv_empty[] = "";
static CRT_LCONV g_lconv = {
    g_lconv_dot, g_lconv_empty, g_lconv_empty, g_lconv_empty, g_lconv_empty,
    g_lconv_empty, g_lconv_empty, g_lconv_empty, g_lconv_empty, g_lconv_empty
};

__attribute__((ms_abi))
void *localeconv(void) { return &g_lconv; }

__attribute__((ms_abi))
char *setlocale(int32_t cat, const char *loc) {
    (void)cat; (void)loc;
    static char c_loc[] = "C";
    return c_loc;
}

__attribute__((ms_abi))
int32_t vsnprintf(char *dst, size_t cap, const char *fmt, __builtin_ms_va_list ap) {
    return (int32_t)crt_vformat(dst, cap, fmt, ap);
}

__attribute__((ms_abi))
int32_t _vsnprintf(char *dst, size_t cap, const char *fmt, __builtin_ms_va_list ap) {
    return (int32_t)crt_vformat(dst, cap, fmt, ap);
}

__attribute__((ms_abi))
int32_t _snprintf(char *dst, size_t cap, const char *fmt, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, fmt);
    size_t n = crt_vformat(dst, cap, fmt, ap);
    __builtin_ms_va_end(ap);
    return (int32_t)n;
}

__attribute__((ms_abi))
int32_t _vscprintf(const char *fmt, __builtin_ms_va_list ap) {
    char tmp[1024];
    return (int32_t)crt_vformat(tmp, sizeof(tmp), fmt, ap);
}

__attribute__((ms_abi))
size_t strnlen(const char *s, size_t maxlen) {
    size_t n = 0;
    if (!s) return 0;
    while (n < maxlen && s[n]) n++;
    return n;
}

__attribute__((ms_abi))
size_t wcslen(const uint16_t *s) {
    size_t n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

__attribute__((ms_abi))
void *memchr(const void *s, int32_t c, size_t n) {
    const uint8_t *p = (const uint8_t *)s;
    for (size_t i = 0; i < n; ++i) {
        if (p[i] == (uint8_t)c) return (void *)(uintptr_t)(p + i);
    }
    return NULL;
}

__attribute__((ms_abi))
char *strncpy(char *dst, const char *src, size_t n) {
    size_t i = 0;
    while (i < n && src[i]) { dst[i] = src[i]; i++; }
    while (i < n) { dst[i] = '\0'; i++; }
    return dst;
}

__attribute__((ms_abi))
char *strcat(char *dst, const char *src) {
    char *p = dst;
    while (*p) p++;
    while ((*p++ = *src++) != '\0') {}
    return dst;
}

__attribute__((ms_abi))
char *strrchr(const char *s, int32_t c) {
    const char *last = NULL;
    if (!s) return NULL;
    for (;;) {
        if (*s == (char)c) last = s;
        if (!*s) break;
        s++;
    }
    return (char *)(uintptr_t)last;
}

__attribute__((ms_abi))
char *strstr(const char *hay, const char *needle) {
    if (!hay || !needle) return NULL;
    if (!*needle) return (char *)(uintptr_t)hay;
    for (; *hay; hay++) {
        const char *h = hay, *n = needle;
        while (*h && *n && *h == *n) { h++; n++; }
        if (!*n) return (char *)(uintptr_t)hay;
    }
    return NULL;
}

__attribute__((ms_abi))
size_t mbrtowc(uint16_t *pwc, const char *s, size_t n, void *ps) {
    (void)ps;
    if (!s) return 0;
    if (n == 0) return (size_t)-2;
    if (pwc) *pwc = (uint16_t)(uint8_t)s[0];
    return (s[0] == '\0') ? 0U : 1U;
}

__attribute__((ms_abi))
size_t wcrtomb(char *s, uint16_t wc, void *ps) {
    (void)ps;
    if (!s) return 1U;
    s[0] = (char)(wc & 0x7FU);
    return 1U;
}

__attribute__((ms_abi))
int32_t _ismbblead(uint32_t c) { (void)c; return 0; }

__attribute__((ms_abi))
int32_t raise(int32_t sig) { (void)sig; exit(3); return 0; }

__attribute__((ms_abi))
char *getenv(const char *name) { (void)name; return NULL; }

__attribute__((ms_abi))
int32_t _matherr(void *ex) { (void)ex; return 0; }

static CRT_STREAM *crt_as_stream(void *fp) {
    if (!fp || fp == &_iob[0] || fp == &_iob[1] || fp == &_iob[2]) return NULL;
    CRT_STREAM *s = (CRT_STREAM *)fp;
    return (s->Magic == CRT_STREAM_MAGIC) ? s : NULL;
}

static CRT_STREAM *crt_as_read_stream(void *fp) {
    if (!fp) return NULL;
    if (fp == &_iob[0] || ((const CRT_FILE *)fp)->_file == 0) {
        if (fp == &_iob[0]) return crt_get_stdin_stream();
    }
    return crt_as_stream(fp);
}

__attribute__((ms_abi))
void *fopen(const char *path, const char *mode) {
    if (!path || !path[0]) { g_errno_val = 22; return NULL; }
    (void)mode;
    uint64_t handle = 0ULL;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_OPEN_FILE,
                                       (uint64_t)(uintptr_t)path,
                                       0x80000000ULL, /* GENERIC_READ */
                                       3ULL,          /* OPEN_EXISTING */
                                       (uint64_t)(uintptr_t)&handle);
    if (st < 0 || handle == 0ULL) {
        g_errno_val = 2; /* ENOENT */
        return NULL;
    }
    CRT_STREAM *s = (CRT_STREAM *)malloc(sizeof(CRT_STREAM));
    if (!s) {
        crt_syscall4(SYSCALL64_CLOSE_HANDLE, handle, 0, 0, 0);
        g_errno_val = 12; /* ENOMEM */
        return NULL;
    }
    memset(s, 0, sizeof(CRT_STREAM));
    s->File._file = g_next_fd++;
    s->File._flag = 1;
    s->Magic      = CRT_STREAM_MAGIC;
    s->UngetCh    = -1;
    s->Handle     = handle;
    return &s->File;
}

__attribute__((ms_abi))
int32_t fgetc(void *stream) {
    if (stream == &_iob[0]) _iob[0]._cnt = 0;
    CRT_STREAM *s = crt_as_read_stream(stream);
    if (!s) return -1;
    s->File._cnt = 0;
    if (s->UngetCh >= 0) {
        int32_t c = s->UngetCh;
        s->UngetCh = -1;
        s->Pos++;
        return c;
    }
    if (s->BufPos < s->BufLen) {
        s->Pos++;
        return (int32_t)s->Buf[s->BufPos++];
    }
    for (;;) {
        uint32_t got = 0U;
        int32_t st = (int32_t)crt_syscall4(SYSCALL64_READ_FILE,
                                           s->Handle,
                                           (uint64_t)(uintptr_t)s->Buf,
                                           sizeof(s->Buf),
                                           (uint64_t)(uintptr_t)&got);
        if (st == CRT_STATUS_PENDING) {
            (void)crt_syscall4(SYSCALL64_SLEEP, 0ULL, 0ULL, 0ULL, 0ULL);
            continue;
        }
        if (st == CRT_STATUS_PIPE_BROKEN || st == CRT_STATUS_END_OF_FILE) {
            s->Eof = 1U;
            return -1;
        }
        if (st < 0) {
            s->Err = 1U;
            return -1;
        }
        if (got == 0U) {
            s->Eof = 1U;
            return -1;
        }
        s->BufPos = 0U;
        s->BufLen = got;
        s->Pos++;
        return (int32_t)s->Buf[s->BufPos++];
    }
}

__attribute__((ms_abi))
int32_t getc(void *stream) { return fgetc(stream); }

__attribute__((ms_abi))
int32_t _filbuf(void *stream) { return fgetc(stream); }

__attribute__((ms_abi))
int32_t putc(int32_t c, void *stream) { return fputc(c, stream); }

__attribute__((ms_abi))
int32_t _flsbuf(int32_t c, void *stream) {
    if (stream) ((CRT_FILE *)stream)->_cnt = 0;
    return fputc(c, stream);
}

__attribute__((ms_abi))
int32_t ungetc(int32_t c, void *stream) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    if (!s || c < 0) return -1;
    s->UngetCh = c & 0xFF;
    s->Eof = 0U;
    if (s->Pos > 0ULL) s->Pos--;
    return s->UngetCh;
}

__attribute__((ms_abi))
char *fgets(char *buf, int32_t n, void *stream) {
    if (!buf || n <= 0) return NULL;
    int32_t i = 0;
    while (i + 1 < n) {
        int32_t c = fgetc(stream);
        if (c < 0) break;
        buf[i++] = (char)c;
        if (c == '\n') break;
    }
    if (i == 0) return NULL;
    buf[i] = '\0';
    return buf;
}

__attribute__((ms_abi))
size_t fread(void *ptr, size_t sz, size_t nm, void *stream) {
    if (!ptr || sz == 0 || nm == 0) return 0;
    uint8_t *dst = (uint8_t *)ptr;
    size_t total = sz * nm;
    size_t got = 0;
    while (got < total) {
        int32_t c = fgetc(stream);
        if (c < 0) break;
        dst[got++] = (uint8_t)c;
    }
    return got / sz;
}

__attribute__((ms_abi))
int32_t fseek(void *stream, long off, int32_t whence) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    if (!s) return -1;
    if (whence == 1 /* SEEK_CUR */ && off >= 0) {
        for (long i = 0; i < off; ++i) {
            if (fgetc(stream) < 0) return -1;
        }
        return 0;
    }
    if (whence == 0 /* SEEK_SET */ && (uint64_t)off >= s->Pos) {
        uint64_t skip = (uint64_t)off - s->Pos;
        for (uint64_t i = 0; i < skip; ++i) {
            if (fgetc(stream) < 0) return -1;
        }
        return 0;
    }
    return -1;
}

__attribute__((ms_abi))
long ftell(void *stream) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    return s ? (long)s->Pos : -1L;
}

__attribute__((ms_abi))
void rewind(void *stream) {
    (void)fseek(stream, 0L, 0);
}

__attribute__((ms_abi))
int32_t fclose(void *stream) {
    CRT_STREAM *s = crt_as_stream(stream);
    if (!s) return 0;
    crt_syscall4(SYSCALL64_CLOSE_HANDLE, s->Handle, 0, 0, 0);
    s->Magic = 0U;
    free(s);
    return 0;
}

__attribute__((ms_abi))
int32_t ferror(void *stream) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    return s ? (int32_t)s->Err : 0;
}

__attribute__((ms_abi))
int32_t feof(void *stream) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    return s ? (int32_t)s->Eof : 0;
}

__attribute__((ms_abi))
void clearerr(void *stream) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    if (s) { s->Eof = 0U; s->Err = 0U; }
}

__attribute__((ms_abi))
void perror(const char *msg) {
    if (msg && msg[0]) {
        crt_write_stream(1ULL, msg, strlen(msg));
        crt_write_stream(1ULL, ": ", 2U);
    }
    crt_write_stream(1ULL, "error\n", 6U);
}

__attribute__((ms_abi))
int32_t setmode(int32_t fd, int32_t mode) { return _setmode(fd, mode); }

__attribute__((ms_abi))
int32_t fileno(void *f) { return _fileno(f); }

__attribute__((ms_abi))
int32_t _isatty(int32_t fd) { (void)fd; return 0; }

__attribute__((ms_abi))
int32_t isatty(int32_t fd) { return _isatty(fd); }

/* =========================================================================
 * ctype & integer parsing (strtol / strtoul / atoi)
 * ========================================================================= */
static uint16_t g_pctype_tbl[256] = { 0 };
static int32_t  g_pctype_init = 0;

static void ensure_pctype(void) {
    if (g_pctype_init) return;
    for (int i = 0; i < 256; ++i) {
        uint16_t f = 0;
        if (i >= 'A' && i <= 'Z') f |= 0x0001U; /* _UPPER */
        if (i >= 'a' && i <= 'z') f |= 0x0002U; /* _LOWER */
        if (i >= '0' && i <= '9') f |= 0x0004U; /* _DIGIT */
        if (i == ' ' || (i >= 9 && i <= 13)) f |= 0x0008U; /* _SPACE */
        if ((i >= '!' && i <= '/') || (i >= ':' && i <= '@') ||
            (i >= '[' && i <= '`') || (i >= '{' && i <= '~')) f |= 0x0010U; /* _PUNCT */
        if (i < 32 || i == 127) f |= 0x0020U; /* _CONTROL */
        if (i == ' ') f |= 0x0040U; /* _BLANK */
        if ((i >= '0' && i <= '9') || (i >= 'a' && i <= 'f') || (i >= 'A' && i <= 'F')) f |= 0x0080U; /* _HEX */
        g_pctype_tbl[i] = f;
    }
    g_pctype_init = 1;
}

__attribute__((ms_abi))
const uint16_t *__pctype_func(void) {
    ensure_pctype();
    return g_pctype_tbl;
}

__attribute__((ms_abi))
int32_t _isctype(int32_t c, int32_t mask) {
    ensure_pctype();
    if (c < 0 || c > 255) return 0;
    return (g_pctype_tbl[c] & (uint16_t)mask) ? 1 : 0;
}

__attribute__((ms_abi)) int32_t isupper(int32_t c)  { return (c >= 'A' && c <= 'Z') ? 1 : 0; }
__attribute__((ms_abi)) int32_t islower(int32_t c)  { return (c >= 'a' && c <= 'z') ? 1 : 0; }
__attribute__((ms_abi)) int32_t isalpha(int32_t c)  { return (isupper(c) || islower(c)) ? 1 : 0; }
__attribute__((ms_abi)) int32_t isdigit(int32_t c)  { return (c >= '0' && c <= '9') ? 1 : 0; }
__attribute__((ms_abi)) int32_t isalnum(int32_t c)  { return (isalpha(c) || isdigit(c)) ? 1 : 0; }
__attribute__((ms_abi)) int32_t isxdigit(int32_t c) { return (isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) ? 1 : 0; }
__attribute__((ms_abi)) int32_t isspace(int32_t c)  { return (c == ' ' || (c >= 9 && c <= 13)) ? 1 : 0; }
__attribute__((ms_abi)) int32_t isprint(int32_t c)  { return (c >= 32 && c <= 126) ? 1 : 0; }
__attribute__((ms_abi)) int32_t toupper(int32_t c)  { return islower(c) ? (c - 'a' + 'A') : c; }
__attribute__((ms_abi)) int32_t tolower(int32_t c)  { return isupper(c) ? (c - 'A' + 'a') : c; }

__attribute__((ms_abi))
uint64_t strtoull(const char *s, char **endptr, int32_t base) {
    const char *p = s;
    while (p && isspace((uint8_t)*p)) p++;
    int neg = 0;
    if (p && (*p == '-' || *p == '+')) { neg = (*p == '-'); p++; }
    if (base == 0) {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) { base = 16; p += 2; }
        else if (p[0] == '0') { base = 8; p++; }
        else base = 10;
    } else if (base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
    }
    uint64_t acc = 0ULL;
    while (p && *p) {
        int d = -1;
        if (*p >= '0' && *p <= '9') d = *p - '0';
        else if (*p >= 'a' && *p <= 'z') d = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'Z') d = *p - 'A' + 10;
        if (d < 0 || d >= base) break;
        acc = acc * (uint64_t)base + (uint64_t)d;
        p++;
    }
    if (endptr) *endptr = (char *)(uintptr_t)p;
    return neg ? (uint64_t)(-(int64_t)acc) : acc;
}

__attribute__((ms_abi))
int64_t strtoll(const char *s, char **endptr, int32_t base) {
    return (int64_t)strtoull(s, endptr, base);
}

__attribute__((ms_abi))
long strtol(const char *s, char **endptr, int32_t base) {
    return (long)strtoll(s, endptr, base);
}

__attribute__((ms_abi))
unsigned long strtoul(const char *s, char **endptr, int32_t base) {
    return (unsigned long)strtoull(s, endptr, base);
}

__attribute__((ms_abi))
int32_t atoi(const char *s) { return (int32_t)strtoll(s, NULL, 10); }

__attribute__((ms_abi))
long atol(const char *s) { return (long)strtoll(s, NULL, 10); }

/* =========================================================================
 * Low-level CRT fd I/O & 64-bit seek helpers (for unmodified upstream C utilities)
 * ========================================================================= */
__attribute__((ms_abi))
int32_t _open(const char *path, int32_t oflag, ...) {
    (void)path; (void)oflag;
    g_errno_val = 13; /* EACCES (read-only FAT32) */
    return -1;
}

__attribute__((ms_abi))
int32_t open(const char *path, int32_t oflag, ...) {
    (void)path; (void)oflag;
    g_errno_val = 13;
    return -1;
}

__attribute__((ms_abi))
int32_t _close(int32_t fd) { (void)fd; return 0; }

__attribute__((ms_abi))
int32_t close(int32_t fd) { (void)fd; return 0; }

__attribute__((ms_abi))
int32_t _read(int32_t fd, void *buf, uint32_t count) {
    if (fd != 0 || (!buf && count > 0U)) {
        g_errno_val = 9; /* EBADF */
        return -1;
    }
    if (count == 0U) return 0;
    uint8_t *dst = (uint8_t *)buf;
    uint32_t drained = 0U;
    CRT_STREAM *si = crt_get_stdin_stream();
    if (si->UngetCh >= 0 && drained < count) {
        dst[drained++] = (uint8_t)si->UngetCh;
        si->UngetCh = -1;
        si->Pos++;
    }
    while (si->BufPos < si->BufLen && drained < count) {
        dst[drained++] = si->Buf[si->BufPos++];
        si->Pos++;
    }
    if (drained > 0U) return (int32_t)drained;
    for (;;) {
        uint32_t got = 0U;
        int32_t st = (int32_t)crt_syscall4(SYSCALL64_READ_FILE,
                                           CRT_STD_INPUT_HANDLE,
                                           (uint64_t)(uintptr_t)dst,
                                           (uint64_t)count,
                                           (uint64_t)(uintptr_t)&got);
        if (st == CRT_STATUS_PENDING) {
            (void)crt_syscall4(SYSCALL64_SLEEP, 0ULL, 0ULL, 0ULL, 0ULL);
            continue;
        }
        if (st == CRT_STATUS_PIPE_BROKEN || st == CRT_STATUS_END_OF_FILE) {
            si->Eof = 1U;
            return 0;
        }
        if (st < 0) {
            si->Err = 1U;
            g_errno_val = 5; /* EIO */
            return -1;
        }
        si->Pos += (uint64_t)got;
        if (got == 0U) si->Eof = 1U;
        return (int32_t)got;
    }
}

__attribute__((ms_abi))
int32_t read(int32_t fd, void *buf, uint32_t count) { return _read(fd, buf, count); }

__attribute__((ms_abi))
int32_t _write(int32_t fd, const void *buf, uint32_t count) {
    if ((fd == 1 || fd == 2) && (buf || count == 0U)) {
        if (count > 0U) {
            crt_write_stream((fd == 2) ? 1ULL : 0ULL, (const char *)buf, (size_t)count);
        }
        return (int32_t)count;
    }
    g_errno_val = 9; /* EBADF */
    return -1;
}

__attribute__((ms_abi))
int32_t write(int32_t fd, const void *buf, uint32_t count) { return _write(fd, buf, count); }

__attribute__((ms_abi))
long _lseek(int32_t fd, long off, int32_t whence) {
    (void)fd; (void)off; (void)whence;
    return -1L;
}

__attribute__((ms_abi))
long lseek(int32_t fd, long off, int32_t whence) { return _lseek(fd, off, whence); }

__attribute__((ms_abi))
void *_fdopen(int32_t fd, const char *mode) {
    (void)mode;
    if (fd == 0) return &_iob[0];
    if (fd == 1) return &_iob[1];
    if (fd == 2) return &_iob[2];
    return NULL;
}

__attribute__((ms_abi))
void *fdopen(int32_t fd, const char *mode) { return _fdopen(fd, mode); }

__attribute__((ms_abi))
int32_t _fseeki64(void *stream, int64_t off, int32_t whence) {
    return fseek(stream, (long)off, whence);
}

__attribute__((ms_abi))
int64_t _ftelli64(void *stream) {
    return (int64_t)ftell(stream);
}

__attribute__((ms_abi))
int32_t vprintf(const char *fmt, __builtin_ms_va_list ap) {
    return vfprintf(&_iob[1], fmt, ap);
}

__attribute__((ms_abi))
int32_t vsprintf(char *dst, const char *fmt, __builtin_ms_va_list ap) {
    return (int32_t)crt_vformat(dst, 1024U, fmt, ap);
}
