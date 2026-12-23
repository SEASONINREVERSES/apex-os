/*
 * Apex OS — Clean-Room Ring 3 PE32+ MSVCRT.DLL (Milestone 13)
 * Provides the minimum Win64 MS-ABI C runtime surface required by a normally
 * CRT-linked MinGW-w64 console executable (crt2.o + standard stdio/stdlib/string).
 */
#include <stdint.h>
#include <stddef.h>

#define SYSCALL64_QUERY_SYSTEM_TIME  0x0001ULL
#define SYSCALL64_TERMINATE_PROCESS  0x0003ULL
#define SYSCALL64_WRITE_CONSOLE      0x0008ULL
#define SYSCALL64_ALLOC_VM_EX        0x000CULL
#define SYSCALL64_OPEN_FILE          0x0011ULL
#define SYSCALL64_READ_FILE          0x0012ULL
#define SYSCALL64_CLOSE_HANDLE       0x0013ULL
#define SYSCALL64_GET_COMMAND_LINE   0x0014ULL
#define SYSCALL64_WRITE_FILE         0x0018ULL
#define SYSCALL64_SLEEP              0x0022ULL
#define SYSCALL64_SEEK_FILE          0x0023ULL
#define SYSCALL64_FS_OP              0x0024ULL
#define SYSCALL64_MM_ALLOC_VAD       0x2040ULL
#define SYSCALL64_MM_FREE_VAD        0x2041ULL
#define CRT_MEM_COMMIT               0x00001000U
#define CRT_MEM_RESERVE              0x00002000U
#define CRT_MEM_RELEASE              0x00008000U
#define CRT_PAGE_READWRITE           0x00000004U
#define CRT_FILE_OP_GET_SIZE         0x10ULL
#define CRT_FS_OP_CREATE_DIR         2ULL
#define CRT_FS_OP_REMOVE_DIR         3ULL
#define CRT_FS_OP_DELETE             4ULL
#define CRT_FS_OP_MOVE               5ULL
#define CRT_FS_OP_GET_CWD            6ULL
#define CRT_FS_OP_SET_CWD            7ULL
#define CRT_STATUS_PENDING           ((int32_t)0x00000103L)
#define CRT_STATUS_INVALID_HANDLE    ((int32_t)0xC0000008L)
#define CRT_STATUS_INVALID_PARAMETER ((int32_t)0xC000000DL)
#define CRT_STATUS_END_OF_FILE       ((int32_t)0xC0000011L)
#define CRT_STATUS_NO_MEMORY         ((int32_t)0xC0000017L)
#define CRT_STATUS_ACCESS_DENIED     ((int32_t)0xC0000022L)
#define CRT_STATUS_NAME_NOT_FOUND    ((int32_t)0xC0000034L)
#define CRT_STATUS_NAME_COLLISION    ((int32_t)0xC0000035L)
#define CRT_STATUS_PATH_NOT_FOUND    ((int32_t)0xC000003AL)
#define CRT_STATUS_DATA_ERROR        ((int32_t)0xC000003EL)
#define CRT_STATUS_SHARING_VIOLATION ((int32_t)0xC0000043L)
#define CRT_STATUS_DISK_FULL         ((int32_t)0xC000007FL)
#define CRT_STATUS_IS_A_DIRECTORY    ((int32_t)0xC00000BAL)
#define CRT_STATUS_NOT_SUPPORTED     ((int32_t)0xC00000BBL)
#define CRT_STATUS_NEGATIVE_SEEK     ((int32_t)0xC00000F2L)
#define CRT_STATUS_DIR_NOT_EMPTY     ((int32_t)0xC0000101L)
#define CRT_STATUS_NOT_A_DIRECTORY   ((int32_t)0xC0000103L)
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
#define CRT_MAX_OPEN_STREAMS 16U
#define CRT_POSIX_FD_BASE    3
#define CRT_MAX_POSIX_FDS    16U
typedef struct _CRT_STREAM {
    CRT_FILE File;
    uint32_t Magic;
    uint32_t Eof;
    uint32_t Err;
    int32_t  UngetCh;
    uint32_t Readable;
    uint32_t Writable;
    uint32_t Append;
    uint32_t WrLen;
    uint64_t Handle;
    uint64_t Pos;
    uint32_t BufPos;
    uint32_t BufLen;
    uint8_t  Buf[512];
    uint8_t  WrBuf[512];
} CRT_STREAM;

typedef struct _CRT_FD_SLOT {
    uint32_t InUse;
    uint32_t Readable;
    uint32_t Writable;
    uint32_t Append;
    uint64_t Handle;
} CRT_FD_SLOT;

CRT_FILE _iob[3] = {
    { NULL, 0, 0, NULL, 1, 0, 0, 0, NULL },
    { NULL, 0, 0, NULL, 2, 1, 0, 0, NULL },
    { NULL, 0, 0, NULL, 2, 2, 0, 0, NULL }
};
static CRT_STREAM *g_open_streams[CRT_MAX_OPEN_STREAMS] = { NULL };
static CRT_FD_SLOT g_posix_fds[CRT_MAX_POSIX_FDS];
static int32_t g_next_fd = 19;

static int32_t crt_ntstatus_to_errno(int32_t st) {
    switch (st) {
        case CRT_STATUS_INVALID_HANDLE:    return 9;  /* EBADF */
        case CRT_STATUS_INVALID_PARAMETER: return 22; /* EINVAL */
        case CRT_STATUS_NO_MEMORY:         return 12; /* ENOMEM */
        case CRT_STATUS_ACCESS_DENIED:
        case CRT_STATUS_SHARING_VIOLATION:
        case CRT_STATUS_IS_A_DIRECTORY:    return 13; /* EACCES */
        case CRT_STATUS_NAME_NOT_FOUND:
        case CRT_STATUS_PATH_NOT_FOUND:    return 2;  /* ENOENT */
        case CRT_STATUS_NAME_COLLISION:    return 17; /* EEXIST */
        case CRT_STATUS_DISK_FULL:         return 28; /* ENOSPC */
        case CRT_STATUS_NOT_A_DIRECTORY:   return 20; /* ENOTDIR */
        case CRT_STATUS_DIR_NOT_EMPTY:     return 41; /* ENOTEMPTY (MSVCRT) */
        case CRT_STATUS_NEGATIVE_SEEK:
        case CRT_STATUS_NOT_SUPPORTED:     return 22; /* EINVAL */
        default:                           return 5;  /* EIO */
    }
}

typedef void (__attribute__((ms_abi)) *CRT_ATEXIT_FN)(void);
typedef int  (__attribute__((ms_abi)) *CRT_INIT_E_FN)(void);

static CRT_ATEXIT_FN g_atexit_tbl[32];
static uint32_t      g_atexit_cnt = 0U;

/* M65 Dynamic multi-segment + large-block VAD-backed CRT heap (zero external imports) */
#define CRT_HEAP_SEG_SZ   (2048U * 1024U)
#define CRT_LARGE_THRESH  (256U * 1024U)
#define CRT_BLK_MAGIC     0x4D535643U
#define CRT_LARGE_MAGIC   0x4D53564CU

typedef struct _CRT_VAD_ALLOC_REQ {
    uint64_t BaseAddress;
    uint64_t Size;
    uint32_t AllocationType;
    uint32_t Protect;
} CRT_VAD_ALLOC_REQ;

typedef struct _CRT_BLK {
    uint32_t        Magic;
    uint32_t        InUse;
    uint64_t        Size;
    struct _CRT_BLK *Next;
} CRT_BLK;

typedef struct _CRT_SEG {
    struct _CRT_SEG *NextSeg;
    uint64_t         SegSize;
    CRT_BLK         *Head;
} CRT_SEG;

static CRT_SEG *g_crt_seg_head = NULL;
static volatile uint32_t g_crt_heap_lock = 0U;

static inline void crt_heap_lock(void) {
    while (__sync_lock_test_and_set(&g_crt_heap_lock, 1U) != 0U) {
        __asm__ __volatile__ ("pause" ::: "memory");
    }
}

static inline void crt_heap_unlock(void) {
    __sync_lock_release(&g_crt_heap_lock);
}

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

static CRT_STREAM *crt_as_stream(void *fp) {
    if (!fp || fp == &_iob[0] || fp == &_iob[1] || fp == &_iob[2]) return NULL;
    CRT_STREAM *s = (CRT_STREAM *)fp;
    return (s->Magic == CRT_STREAM_MAGIC) ? s : NULL;
}

static int32_t crt_flush_stream(CRT_STREAM *s) {
    if (!s || s->WrLen == 0U) return 0;
    if (!s->Writable) {
        s->Err = 1U;
        g_errno_val = 9;
        return -1;
    }
    uint32_t written = 0U;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_WRITE_FILE,
                                       s->Handle,
                                       (uint64_t)(uintptr_t)s->WrBuf,
                                       (uint64_t)s->WrLen,
                                       (uint64_t)(uintptr_t)&written);
    if (st < 0 || written != s->WrLen) {
        s->Err = 1U;
        g_errno_val = (st < 0) ? crt_ntstatus_to_errno(st) : 5;
        return -1;
    }
    s->WrLen = 0U;
    if (s->Append) {
        uint64_t kpos = 0ULL;
        if ((int32_t)crt_syscall4(SYSCALL64_SEEK_FILE, s->Handle, 0ULL, 1ULL,
                                  (uint64_t)(uintptr_t)&kpos) >= 0) {
            s->Pos = kpos;
        }
    }
    return 0;
}

static int32_t crt_flush_all_streams(void) {
    int32_t rc = 0;
    for (uint32_t i = 0U; i < CRT_MAX_OPEN_STREAMS; ++i) {
        if (g_open_streams[i] && g_open_streams[i]->Magic == CRT_STREAM_MAGIC) {
            if (crt_flush_stream(g_open_streams[i]) != 0) rc = -1;
        }
    }
    return rc;
}

static size_t crt_write_disk(CRT_STREAM *s, const uint8_t *data, size_t len) {
    if (!s || !s->Writable) {
        if (s) s->Err = 1U;
        g_errno_val = 9;
        return 0;
    }
    if (s->BufPos < s->BufLen || s->UngetCh >= 0) {
        if (!s->Append) {
            (void)crt_syscall4(SYSCALL64_SEEK_FILE, s->Handle, s->Pos, 0ULL, 0ULL);
        }
        s->BufPos = 0U;
        s->BufLen = 0U;
        s->UngetCh = -1;
    }
    if (len == 0U) return 0U;
    if (s->WrLen + len <= sizeof(s->WrBuf)) {
        for (size_t i = 0U; i < len; ++i) s->WrBuf[s->WrLen++] = data[i];
        s->Pos += (uint64_t)len;
        s->Eof = 0U;
        return len;
    }
    if (crt_flush_stream(s) != 0) return 0U;
    if (len >= sizeof(s->WrBuf)) {
        uint32_t written = 0U;
        int32_t st = (int32_t)crt_syscall4(SYSCALL64_WRITE_FILE,
                                           s->Handle,
                                           (uint64_t)(uintptr_t)data,
                                           (uint64_t)len,
                                           (uint64_t)(uintptr_t)&written);
        if (st < 0) {
            s->Err = 1U;
            g_errno_val = crt_ntstatus_to_errno(st);
            return 0U;
        }
        if (s->Append) {
            uint64_t kpos = 0ULL;
            if ((int32_t)crt_syscall4(SYSCALL64_SEEK_FILE, s->Handle, 0ULL, 1ULL,
                                      (uint64_t)(uintptr_t)&kpos) >= 0) {
                s->Pos = kpos;
            } else {
                s->Pos += (uint64_t)written;
            }
        } else {
            s->Pos += (uint64_t)written;
        }
        s->Eof = 0U;
        return (size_t)written;
    }
    for (size_t i = 0U; i < len; ++i) s->WrBuf[s->WrLen++] = data[i];
    s->Pos += (uint64_t)len;
    s->Eof = 0U;
    return len;
}

static void *crt_vad_alloc(uint64_t sz) {
    CRT_VAD_ALLOC_REQ req;
    req.BaseAddress    = 0ULL;
    req.Size           = (sz + 4095ULL) & ~4095ULL;
    req.AllocationType = CRT_MEM_RESERVE | CRT_MEM_COMMIT;
    req.Protect        = CRT_PAGE_READWRITE;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_MM_ALLOC_VAD,
                                       (uint64_t)(uintptr_t)&req, 0ULL, 0ULL, 0ULL);
    if (st < 0 || req.BaseAddress == 0ULL) return NULL;
    return (void *)(uintptr_t)req.BaseAddress;
}

static void crt_vad_free(void *base) {
    if (!base) return;
    (void)crt_syscall4(SYSCALL64_MM_FREE_VAD,
                       (uint64_t)(uintptr_t)base, 0ULL, CRT_MEM_RELEASE, 0ULL);
}

static CRT_SEG *crt_add_segment_locked(uint64_t min_bytes) {
    uint64_t seg_sz = CRT_HEAP_SEG_SZ;
    uint64_t min_need = ((min_bytes + sizeof(CRT_SEG) + sizeof(CRT_BLK) + 4095ULL) & ~4095ULL);
    if (min_need > seg_sz) seg_sz = min_need;
    void *mem = crt_vad_alloc(seg_sz);
    if (!mem) return NULL;
    CRT_SEG *seg = (CRT_SEG *)mem;
    uint64_t hdr_off = (sizeof(CRT_SEG) + 15ULL) & ~15ULL;
    CRT_BLK *blk = (CRT_BLK *)((uint8_t *)mem + hdr_off);
    blk->Magic = CRT_BLK_MAGIC;
    blk->InUse = 0U;
    blk->Size  = seg_sz - hdr_off - sizeof(CRT_BLK);
    blk->Next  = NULL;
    seg->SegSize = seg_sz;
    seg->Head    = blk;
    seg->NextSeg = g_crt_seg_head;
    g_crt_seg_head = seg;
    return seg;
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
    (void)crt_flush_all_streams();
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
    uint64_t need = (sz == 0) ? 16ULL : (((uint64_t)sz + 15ULL) & ~15ULL);
    if (need >= CRT_LARGE_THRESH) {
        uint64_t total = (sizeof(CRT_BLK) + need + 4095ULL) & ~4095ULL;
        void *mem = crt_vad_alloc(total);
        if (!mem) return NULL;
        CRT_BLK *blk = (CRT_BLK *)mem;
        blk->Magic = CRT_LARGE_MAGIC;
        blk->InUse = 1U;
        blk->Size  = need;
        blk->Next  = NULL;
        return (uint8_t *)blk + sizeof(CRT_BLK);
    }

    crt_heap_lock();
    if (!g_crt_seg_head) {
        (void)crt_add_segment_locked(need);
    }
    for (int attempt = 0; attempt < 2; ++attempt) {
        CRT_SEG *seg = g_crt_seg_head;
        while (seg) {
            CRT_BLK *cur = seg->Head;
            while (cur) {
                if (cur->Magic != CRT_BLK_MAGIC) break;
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
                    crt_heap_unlock();
                    return (uint8_t *)cur + sizeof(CRT_BLK);
                }
                cur = cur->Next;
            }
            seg = seg->NextSeg;
        }
        if (attempt == 0 && !crt_add_segment_locked(need)) break;
    }
    crt_heap_unlock();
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
    if (blk->Magic == CRT_LARGE_MAGIC && blk->InUse) {
        blk->Magic = 0U;
        blk->InUse = 0U;
        crt_vad_free(blk);
        return;
    }
    if (blk->Magic != CRT_BLK_MAGIC || !blk->InUse) return;
    crt_heap_lock();
    blk->InUse = 0U;
    CRT_SEG *seg = g_crt_seg_head;
    while (seg) {
        uint64_t lo = (uint64_t)(uintptr_t)seg;
        uint64_t hi = lo + seg->SegSize;
        uint64_t p  = (uint64_t)(uintptr_t)blk;
        if (p >= lo && p < hi) {
            CRT_BLK *cur = seg->Head;
            while (cur && cur->Next) {
                if (!cur->InUse && !cur->Next->InUse &&
                    (uint8_t *)cur + sizeof(CRT_BLK) + cur->Size == (uint8_t *)cur->Next) {
                    cur->Size += sizeof(CRT_BLK) + cur->Next->Size;
                    cur->Next  = cur->Next->Next;
                } else {
                    cur = cur->Next;
                }
            }
            break;
        }
        seg = seg->NextSeg;
    }
    crt_heap_unlock();
}

__attribute__((ms_abi))
void *realloc(void *ptr, size_t sz) {
    if (!ptr) return malloc(sz);
    if (sz == 0U) { free(ptr); return NULL; }
    CRT_BLK *old = (CRT_BLK *)((uint8_t *)ptr - sizeof(CRT_BLK));
    if ((old->Magic != CRT_BLK_MAGIC && old->Magic != CRT_LARGE_MAGIC) || !old->InUse) return NULL;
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
    uint8_t ch = (uint8_t)c;
    CRT_STREAM *ds = crt_as_stream(stream);
    if (ds) {
        return (crt_write_disk(ds, &ch, 1U) == 1U) ? (int32_t)ch : -1;
    }
    crt_write_stream(crt_is_stderr(stream), (const char *)&ch, 1U);
    return (int32_t)ch;
}

__attribute__((ms_abi))
int32_t fputs(const char *s, void *stream) {
    if (!s) return -1;
    size_t slen = strlen(s);
    CRT_STREAM *ds = crt_as_stream(stream);
    if (ds) {
        return (crt_write_disk(ds, (const uint8_t *)s, slen) == slen) ? 0 : -1;
    }
    crt_write_stream(crt_is_stderr(stream), s, slen);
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
    size_t total = size * nmemb;
    CRT_STREAM *ds = crt_as_stream(stream);
    if (ds) {
        size_t w = crt_write_disk(ds, (const uint8_t *)ptr, total);
        return w / size;
    }
    crt_write_stream(crt_is_stderr(stream), (const char *)ptr, total);
    return nmemb;
}

__attribute__((ms_abi))
int32_t fflush(void *stream) {
    if (!stream) return crt_flush_all_streams();
    CRT_STREAM *ds = crt_as_stream(stream);
    if (ds) return crt_flush_stream(ds);
    return 0;
}

__attribute__((ms_abi))
int32_t vfprintf(void *stream, const char *fmt, __builtin_ms_va_list ap) {
    char buf[1024];
    size_t n = crt_vformat(buf, sizeof(buf), fmt, ap);
    size_t out_n = (n < sizeof(buf) - 1U) ? n : (sizeof(buf) - 1U);
    CRT_STREAM *ds = crt_as_stream(stream);
    if (ds) {
        size_t w = crt_write_disk(ds, (const uint8_t *)buf, out_n);
        return (w == out_n) ? (int32_t)out_n : -1;
    }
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

static CRT_STREAM *crt_as_read_stream(void *fp) {
    if (!fp) return NULL;
    if (fp == &_iob[0]) return crt_get_stdin_stream();
    return crt_as_stream(fp);
}

__attribute__((ms_abi))
void *fopen(const char *path, const char *mode) {
    if (!path || !path[0] || !mode || !mode[0]) { g_errno_val = 22; return NULL; }
    char base_m = mode[0];
    int plus = 0;
    for (size_t i = 1U; mode[i]; ++i) {
        if (mode[i] == '+') plus = 1;
        else if (mode[i] == 'b' || mode[i] == 't') {}
        else { g_errno_val = 22; return NULL; }
    }
    uint64_t access = 0ULL;
    uint64_t disp = 0ULL;
    uint32_t rd = 0U, wr = 0U, app = 0U;
    if (base_m == 'r') {
        rd = 1U; wr = plus ? 1U : 0U;
        access = plus ? 0xC0000000ULL : 0x80000000ULL;
        disp = 3ULL; /* OPEN_EXISTING */
    } else if (base_m == 'w') {
        rd = plus ? 1U : 0U; wr = 1U;
        access = plus ? 0xC0000000ULL : 0x40000000ULL;
        disp = 2ULL; /* CREATE_ALWAYS */
    } else if (base_m == 'a') {
        rd = plus ? 1U : 0U; wr = 1U; app = 1U;
        access = plus ? 0x80000004ULL : 0x00000004ULL;
        disp = 4ULL; /* OPEN_ALWAYS */
    } else {
        g_errno_val = 22;
        return NULL;
    }

    uint64_t handle = 0ULL;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_OPEN_FILE,
                                       (uint64_t)(uintptr_t)path,
                                       access,
                                       disp,
                                       (uint64_t)(uintptr_t)&handle);
    if (st < 0 || handle == 0ULL) {
        g_errno_val = crt_ntstatus_to_errno(st);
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
    s->File._flag = (int32_t)((rd ? 1U : 0U) | (wr ? 2U : 0U));
    s->Magic      = CRT_STREAM_MAGIC;
    s->UngetCh    = -1;
    s->Readable   = rd;
    s->Writable   = wr;
    s->Append     = app;
    s->Handle     = handle;
    if (app) {
        uint64_t sz = 0ULL;
        if ((int32_t)crt_syscall4(SYSCALL64_SEEK_FILE, handle, 0ULL, CRT_FILE_OP_GET_SIZE,
                                  (uint64_t)(uintptr_t)&sz) >= 0) {
            s->Pos = sz;
        }
    }
    for (uint32_t i = 0U; i < CRT_MAX_OPEN_STREAMS; ++i) {
        if (!g_open_streams[i]) { g_open_streams[i] = s; break; }
    }
    return &s->File;
}

__attribute__((ms_abi))
int32_t fgetc(void *stream) {
    if (stream == &_iob[0]) _iob[0]._cnt = 0;
    CRT_STREAM *s = crt_as_read_stream(stream);
    if (!s) return -1;
    if (s != &g_stdin_stream && !s->Readable) {
        s->Err = 1U;
        g_errno_val = 9;
        return -1;
    }
    if (s->WrLen > 0U && crt_flush_stream(s) != 0) return -1;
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

static int32_t crt_fseek_common(void *stream, int64_t off, int32_t whence) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    if (!s) { g_errno_val = 9; return -1; }
    if (s->Handle >= 0x100ULL && s->Handle < 0x110ULL) {
        if (s->WrLen > 0U && crt_flush_stream(s) != 0) return -1;
        int64_t eff_off = off;
        uint64_t method = (uint64_t)whence;
        if (whence == 1 /* SEEK_CUR */) {
            eff_off = (int64_t)s->Pos + off;
            method = 0ULL;
        } else if (whence != 0 && whence != 2) {
            g_errno_val = 22;
            return -1;
        }
        uint64_t new_pos = 0ULL;
        int32_t st = (int32_t)crt_syscall4(SYSCALL64_SEEK_FILE,
                                           s->Handle,
                                           (uint64_t)eff_off,
                                           method,
                                           (uint64_t)(uintptr_t)&new_pos);
        if (st < 0) {
            g_errno_val = crt_ntstatus_to_errno(st);
            return -1;
        }
        s->BufPos  = 0U;
        s->BufLen  = 0U;
        s->UngetCh = -1;
        s->Eof     = 0U;
        s->Pos     = new_pos;
        return 0;
    }
    if (whence == 1 /* SEEK_CUR */ && off >= 0) {
        for (int64_t i = 0; i < off; ++i) {
            if (fgetc(stream) < 0) return -1;
        }
        return 0;
    }
    if (whence == 0 /* SEEK_SET */ && off >= 0 && (uint64_t)off >= s->Pos) {
        uint64_t skip = (uint64_t)off - s->Pos;
        for (uint64_t i = 0; i < skip; ++i) {
            if (fgetc(stream) < 0) return -1;
        }
        return 0;
    }
    g_errno_val = 22;
    return -1;
}

/* Note: Win64 LLP64 `long` is 32-bit! Use int32_t so negative offsets from MinGW are sign-extended. */
__attribute__((ms_abi))
int32_t fseek(void *stream, int32_t off, int32_t whence) {
    return crt_fseek_common(stream, (int64_t)off, whence);
}

__attribute__((ms_abi))
int32_t ftell(void *stream) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    return s ? (int32_t)s->Pos : -1;
}

__attribute__((ms_abi))
void rewind(void *stream) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    if (s) {
        (void)crt_fseek_common(stream, 0, 0);
        s->Err = 0U;
        s->Eof = 0U;
    }
}

static void crt_release_posix_fd_if_handle(int32_t fd, uint64_t handle);

__attribute__((ms_abi))
int32_t fclose(void *stream) {
    CRT_STREAM *s = crt_as_stream(stream);
    if (!s) return 0;
    int32_t frc = crt_flush_stream(s);
    crt_syscall4(SYSCALL64_CLOSE_HANDLE, s->Handle, 0, 0, 0);
    crt_release_posix_fd_if_handle(s->File._file, s->Handle);
    for (uint32_t i = 0U; i < CRT_MAX_OPEN_STREAMS; ++i) {
        if (g_open_streams[i] == s) { g_open_streams[i] = NULL; break; }
    }
    s->Magic = 0U;
    free(s);
    return (frc == 0) ? 0 : -1;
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
 * Low-level CRT fd I/O (fd 3..18), 64-bit seek helpers & namespace exports
 * ========================================================================= */
static CRT_FD_SLOT *crt_get_fd_slot(int32_t fd) {
    if (fd < CRT_POSIX_FD_BASE || fd >= CRT_POSIX_FD_BASE + (int32_t)CRT_MAX_POSIX_FDS) {
        return NULL;
    }
    CRT_FD_SLOT *sl = &g_posix_fds[fd - CRT_POSIX_FD_BASE];
    return sl->InUse ? sl : NULL;
}

static int32_t crt_open_impl(const char *path, int32_t oflag) {
    if (!path || !path[0]) { g_errno_val = 22; return -1; }
    uint32_t slot = CRT_MAX_POSIX_FDS;
    for (uint32_t i = 0U; i < CRT_MAX_POSIX_FDS; ++i) {
        if (!g_posix_fds[i].InUse) { slot = i; break; }
    }
    if (slot == CRT_MAX_POSIX_FDS) { g_errno_val = 24; /* EMFILE */ return -1; }

    int32_t acc = oflag & 3;
    uint32_t is_app = ((oflag & 0x0008) != 0) ? 1U : 0U;
    uint32_t rd = 0U, wr = 0U;
    uint64_t desired = 0ULL;
    if (acc == 0) {
        rd = 1U; desired = 0x80000000ULL;
    } else if (acc == 1) {
        wr = 1U; desired = is_app ? 0x00000004ULL : 0x40000000ULL;
    } else if (acc == 2) {
        rd = 1U; wr = 1U; desired = is_app ? 0x80000004ULL : 0xC0000000ULL;
    } else {
        g_errno_val = 22;
        return -1;
    }

    uint64_t disp = 3ULL; /* OPEN_EXISTING */
    int is_creat = (oflag & 0x0100) != 0;
    int is_trunc = (oflag & 0x0200) != 0;
    int is_excl  = (oflag & 0x0400) != 0;
    if (is_creat && is_excl) disp = 1ULL;      /* CREATE_NEW */
    else if (is_creat && is_trunc) disp = 2ULL;/* CREATE_ALWAYS */
    else if (is_creat) disp = 4ULL;            /* OPEN_ALWAYS */
    else if (is_trunc) disp = 5ULL;            /* TRUNCATE_EXISTING */

    uint64_t handle = 0ULL;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_OPEN_FILE,
                                       (uint64_t)(uintptr_t)path,
                                       desired,
                                       disp,
                                       (uint64_t)(uintptr_t)&handle);
    if (st < 0 || handle == 0ULL) {
        g_errno_val = crt_ntstatus_to_errno(st);
        return -1;
    }
    g_posix_fds[slot].InUse    = 1U;
    g_posix_fds[slot].Readable = rd;
    g_posix_fds[slot].Writable = wr;
    g_posix_fds[slot].Append   = is_app;
    g_posix_fds[slot].Handle   = handle;
    return CRT_POSIX_FD_BASE + (int32_t)slot;
}

__attribute__((ms_abi))
int32_t _open(const char *path, int32_t oflag, ...) {
    return crt_open_impl(path, oflag);
}

__attribute__((ms_abi))
int32_t open(const char *path, int32_t oflag, ...) {
    return crt_open_impl(path, oflag);
}

__attribute__((ms_abi))
int32_t _close(int32_t fd) {
    if (fd >= 0 && fd <= 2) return 0;
    CRT_FD_SLOT *sl = crt_get_fd_slot(fd);
    if (!sl) { g_errno_val = 9; return -1; }
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_CLOSE_HANDLE, sl->Handle, 0ULL, 0ULL, 0ULL);
    sl->InUse    = 0U;
    sl->Readable = 0U;
    sl->Writable = 0U;
    sl->Append   = 0U;
    sl->Handle   = 0ULL;
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1; }
    return 0;
}

__attribute__((ms_abi))
int32_t close(int32_t fd) { return _close(fd); }

__attribute__((ms_abi))
int32_t _read(int32_t fd, void *buf, uint32_t count) {
    if (!buf && count > 0U) {
        g_errno_val = 22;
        return -1;
    }
    if (fd == 0) {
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
    CRT_FD_SLOT *sl = crt_get_fd_slot(fd);
    if (!sl || !sl->Readable) { g_errno_val = 9; return -1; }
    if (count == 0U) return 0;
    uint32_t got = 0U;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_READ_FILE,
                                       sl->Handle,
                                       (uint64_t)(uintptr_t)buf,
                                       (uint64_t)count,
                                       (uint64_t)(uintptr_t)&got);
    if (st == CRT_STATUS_END_OF_FILE) return 0;
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1; }
    return (int32_t)got;
}

__attribute__((ms_abi))
int32_t read(int32_t fd, void *buf, uint32_t count) { return _read(fd, buf, count); }

__attribute__((ms_abi))
int32_t _write(int32_t fd, const void *buf, uint32_t count) {
    if (!buf && count > 0U) { g_errno_val = 22; return -1; }
    if (fd == 1 || fd == 2) {
        if (count > 0U) {
            crt_write_stream((fd == 2) ? 1ULL : 0ULL, (const char *)buf, (size_t)count);
        }
        return (int32_t)count;
    }
    CRT_FD_SLOT *sl = crt_get_fd_slot(fd);
    if (!sl || !sl->Writable) { g_errno_val = 9; return -1; }
    if (count == 0U) return 0;
    uint32_t written = 0U;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_WRITE_FILE,
                                       sl->Handle,
                                       (uint64_t)(uintptr_t)buf,
                                       (uint64_t)count,
                                       (uint64_t)(uintptr_t)&written);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1; }
    return (int32_t)written;
}

__attribute__((ms_abi))
int32_t write(int32_t fd, const void *buf, uint32_t count) { return _write(fd, buf, count); }

__attribute__((ms_abi))
int32_t _lseek(int32_t fd, int32_t off, int32_t whence) {
    CRT_FD_SLOT *sl = crt_get_fd_slot(fd);
    if (!sl) { g_errno_val = 9; return -1; }
    if (whence < 0 || whence > 2) { g_errno_val = 22; return -1; }
    uint64_t new_pos = 0ULL;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_SEEK_FILE,
                                       sl->Handle,
                                       (uint64_t)(int64_t)off,
                                       (uint64_t)whence,
                                       (uint64_t)(uintptr_t)&new_pos);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1; }
    return (int32_t)new_pos;
}

__attribute__((ms_abi))
int32_t lseek(int32_t fd, int32_t off, int32_t whence) { return _lseek(fd, off, whence); }

static void crt_release_posix_fd_if_handle(int32_t fd, uint64_t handle) {
    CRT_FD_SLOT *sl = crt_get_fd_slot(fd);
    if (sl && sl->Handle == handle) {
        sl->InUse    = 0U;
        sl->Readable = 0U;
        sl->Writable = 0U;
        sl->Append   = 0U;
        sl->Handle   = 0ULL;
    }
}

__attribute__((ms_abi))
void *_fdopen(int32_t fd, const char *mode) {
    if (fd == 0) return &_iob[0];
    if (fd == 1) return &_iob[1];
    if (fd == 2) return &_iob[2];
    CRT_FD_SLOT *sl = crt_get_fd_slot(fd);
    if (!sl) { g_errno_val = 9; /* EBADF */ return NULL; }
    if (!mode || !mode[0]) { g_errno_val = 22; /* EINVAL */ return NULL; }
    char base_m = mode[0];
    int plus = 0;
    for (size_t i = 1U; mode[i]; ++i) {
        if (mode[i] == '+') plus = 1;
        else if (mode[i] == 'b' || mode[i] == 't') {}
        else { g_errno_val = 22; return NULL; }
    }
    uint32_t rd = 0U, wr = 0U, app = 0U;
    if (base_m == 'r') {
        rd = 1U; wr = plus ? 1U : 0U;
    } else if (base_m == 'w') {
        rd = plus ? 1U : 0U; wr = 1U;
    } else if (base_m == 'a') {
        rd = plus ? 1U : 0U; wr = 1U; app = 1U;
    } else {
        g_errno_val = 22;
        return NULL;
    }
    if ((rd && !sl->Readable) || (wr && !sl->Writable)) {
        g_errno_val = 22; /* EINVAL */
        return NULL;
    }
    for (uint32_t i = 0U; i < CRT_MAX_OPEN_STREAMS; ++i) {
        CRT_STREAM *ex = g_open_streams[i];
        if (ex && ex->Magic == CRT_STREAM_MAGIC && ex->File._file == fd) {
            g_errno_val = 22;
            return NULL;
        }
    }
    uint32_t sslot = CRT_MAX_OPEN_STREAMS;
    for (uint32_t i = 0U; i < CRT_MAX_OPEN_STREAMS; ++i) {
        if (!g_open_streams[i]) { sslot = i; break; }
    }
    if (sslot == CRT_MAX_OPEN_STREAMS) { g_errno_val = 24; /* EMFILE */ return NULL; }
    CRT_STREAM *s = (CRT_STREAM *)malloc(sizeof(CRT_STREAM));
    if (!s) { g_errno_val = 12; /* ENOMEM */ return NULL; }
    memset(s, 0, sizeof(CRT_STREAM));
    s->File._file = fd;
    s->File._flag = (int32_t)((rd ? 1U : 0U) | (wr ? 2U : 0U));
    s->Magic      = CRT_STREAM_MAGIC;
    s->UngetCh    = -1;
    s->Readable   = rd;
    s->Writable   = wr;
    s->Append     = (app || sl->Append) ? 1U : 0U;
    s->Handle     = sl->Handle;
    uint64_t pos = 0ULL;
    uint64_t op = s->Append ? CRT_FILE_OP_GET_SIZE : 1ULL /* SEEK_CUR */;
    if ((int32_t)crt_syscall4(SYSCALL64_SEEK_FILE, s->Handle, 0ULL, op,
                              (uint64_t)(uintptr_t)&pos) >= 0) {
        s->Pos = pos;
    }
    g_open_streams[sslot] = s;
    return &s->File;
}

__attribute__((ms_abi))
void *fdopen(int32_t fd, const char *mode) { return _fdopen(fd, mode); }

__attribute__((ms_abi))
int32_t _fseeki64(void *stream, int64_t off, int32_t whence) {
    return crt_fseek_common(stream, off, whence);
}

__attribute__((ms_abi))
int64_t _ftelli64(void *stream) {
    CRT_STREAM *s = crt_as_read_stream(stream);
    return s ? (int64_t)s->Pos : -1LL;
}

static uint64_t crt_resolve_fd_handle(int32_t fd, CRT_STREAM **out_stream) {
    if (out_stream) *out_stream = NULL;
    for (uint32_t i = 0U; i < CRT_MAX_OPEN_STREAMS; ++i) {
        CRT_STREAM *s = g_open_streams[i];
        if (s && s->Magic == CRT_STREAM_MAGIC && s->File._file == fd) {
            if (out_stream) *out_stream = s;
            return s->Handle;
        }
    }
    CRT_FD_SLOT *sl = crt_get_fd_slot(fd);
    if (sl) return sl->Handle;
    return 0ULL;
}

__attribute__((ms_abi))
int64_t _filelengthi64(int32_t fd) {
    CRT_STREAM *s = NULL;
    uint64_t h = crt_resolve_fd_handle(fd, &s);
    if (h == 0ULL) { g_errno_val = 9; /* EBADF */ return -1LL; }
    if (s && s->WrLen > 0U && crt_flush_stream(s) != 0) return -1LL;
    uint64_t sz = 0ULL;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_SEEK_FILE,
                                       h, 0ULL, CRT_FILE_OP_GET_SIZE,
                                       (uint64_t)(uintptr_t)&sz);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1LL; }
    return (int64_t)sz;
}

__attribute__((ms_abi))
int32_t _filelength(int32_t fd) {
    int64_t sz = _filelengthi64(fd);
    if (sz < 0LL) return -1;
    if (sz > 0x7FFFFFFFLL) { g_errno_val = 132; /* EOVERFLOW */ return -1; }
    return (int32_t)sz;
}

__attribute__((ms_abi))
int64_t _lseeki64(int32_t fd, int64_t off, int32_t whence) {
    CRT_STREAM *s = NULL;
    uint64_t h = crt_resolve_fd_handle(fd, &s);
    if (h == 0ULL) { g_errno_val = 9; return -1LL; }
    if (whence < 0 || whence > 2) { g_errno_val = 22; return -1LL; }
    if (s && s->WrLen > 0U && crt_flush_stream(s) != 0) return -1LL;
    uint64_t new_pos = 0ULL;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_SEEK_FILE,
                                       h, (uint64_t)off, (uint64_t)whence,
                                       (uint64_t)(uintptr_t)&new_pos);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1LL; }
    if (s) {
        s->BufPos  = 0U;
        s->BufLen  = 0U;
        s->UngetCh = -1;
        s->Eof     = 0U;
        s->Pos     = new_pos;
    }
    return (int64_t)new_pos;
}

__attribute__((ms_abi))
intptr_t _get_osfhandle(int32_t fd) {
    if (fd == 0) return (intptr_t)CRT_STD_INPUT_HANDLE;
    if (fd == 1) return (intptr_t)(uint64_t)(int64_t)-11;
    if (fd == 2) return (intptr_t)(uint64_t)(int64_t)-12;
    uint64_t h = crt_resolve_fd_handle(fd, NULL);
    if (h == 0ULL) { g_errno_val = 9; return (intptr_t)-1; }
    return (intptr_t)h;
}

__attribute__((ms_abi))
int32_t fgetpos(void *stream, int64_t *pos) {
    if (!pos) { g_errno_val = 22; return -1; }
    CRT_STREAM *s = crt_as_read_stream(stream);
    if (!s) { g_errno_val = 9; return -1; }
    *pos = (int64_t)s->Pos;
    return 0;
}

__attribute__((ms_abi))
int32_t fsetpos(void *stream, const int64_t *pos) {
    if (!pos || *pos < 0LL) { g_errno_val = 22; return -1; }
    return crt_fseek_common(stream, *pos, 0);
}

__attribute__((ms_abi))
void _lock_file(void *stream) { (void)stream; }

__attribute__((ms_abi))
void _unlock_file(void *stream) { (void)stream; }

__attribute__((ms_abi))
int32_t remove(const char *path) {
    if (!path || !path[0]) { g_errno_val = 22; return -1; }
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_FS_OP,
                                       CRT_FS_OP_DELETE,
                                       (uint64_t)(uintptr_t)path,
                                       0ULL, 0ULL);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1; }
    return 0;
}

__attribute__((ms_abi))
int32_t rename(const char *oldpath, const char *newpath) {
    if (!oldpath || !oldpath[0] || !newpath || !newpath[0]) { g_errno_val = 22; return -1; }
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_FS_OP,
                                       CRT_FS_OP_MOVE,
                                       (uint64_t)(uintptr_t)oldpath,
                                       (uint64_t)(uintptr_t)newpath,
                                       0ULL);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1; }
    return 0;
}

__attribute__((ms_abi))
int32_t _mkdir(const char *path) {
    if (!path || !path[0]) { g_errno_val = 22; return -1; }
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_FS_OP,
                                       CRT_FS_OP_CREATE_DIR,
                                       (uint64_t)(uintptr_t)path,
                                       0ULL, 0ULL);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1; }
    return 0;
}

__attribute__((ms_abi))
int32_t _rmdir(const char *path) {
    if (!path || !path[0]) { g_errno_val = 22; return -1; }
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_FS_OP,
                                       CRT_FS_OP_REMOVE_DIR,
                                       (uint64_t)(uintptr_t)path,
                                       0ULL, 0ULL);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1; }
    return 0;
}

__attribute__((ms_abi))
int32_t _chdir(const char *path) {
    if (!path || !path[0]) { g_errno_val = 22; return -1; }
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_FS_OP,
                                       CRT_FS_OP_SET_CWD,
                                       (uint64_t)(uintptr_t)path,
                                       0ULL, 0ULL);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return -1; }
    return 0;
}

__attribute__((ms_abi))
char *_getcwd(char *buf, int32_t maxlen) {
    if (buf && maxlen <= 0) { g_errno_val = 22; return NULL; }
    uint32_t out_len = 0U;
    if (!buf) {
        int32_t st = (int32_t)crt_syscall4(SYSCALL64_FS_OP,
                                           CRT_FS_OP_GET_CWD,
                                           0ULL, 0ULL,
                                           (uint64_t)(uintptr_t)&out_len);
        if (st < 0 || out_len == 0U) {
            g_errno_val = (st < 0) ? crt_ntstatus_to_errno(st) : 22;
            return NULL;
        }
        uint32_t alloc_sz = (maxlen > (int32_t)out_len) ? (uint32_t)maxlen : out_len;
        char *abuf = (char *)malloc(alloc_sz);
        if (!abuf) { g_errno_val = 12; return NULL; }
        uint32_t got = 0U;
        st = (int32_t)crt_syscall4(SYSCALL64_FS_OP,
                                   CRT_FS_OP_GET_CWD,
                                   (uint64_t)(uintptr_t)abuf,
                                   (uint64_t)alloc_sz,
                                   (uint64_t)(uintptr_t)&got);
        if (st < 0 || got >= alloc_sz) {
            free(abuf);
            g_errno_val = (st < 0) ? crt_ntstatus_to_errno(st) : 34;
            return NULL;
        }
        return abuf;
    }
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_FS_OP,
                                       CRT_FS_OP_GET_CWD,
                                       (uint64_t)(uintptr_t)buf,
                                       (uint64_t)(uint32_t)maxlen,
                                       (uint64_t)(uintptr_t)&out_len);
    if (st < 0) { g_errno_val = crt_ntstatus_to_errno(st); return NULL; }
    if (out_len >= (uint32_t)maxlen) { g_errno_val = 34; /* ERANGE */ return NULL; }
    return buf;
}

__attribute__((ms_abi))
int32_t vprintf(const char *fmt, __builtin_ms_va_list ap) {
    return vfprintf(&_iob[1], fmt, ap);
}

__attribute__((ms_abi))
int32_t vsprintf(char *dst, const char *fmt, __builtin_ms_va_list ap) {
    return (int32_t)crt_vformat(dst, 1024U, fmt, ap);
}

/* =========================================================================
 * Milestone 27: Exercised Upstream Utility CRT Surface (+6 exports)
 *   - bsearch, clock        (mity/md4c v0.6.0 md2html)
 *   - _unlink, unlink,
 *     wcstombs, _wopen      (madler/zlib v1.3.2 minigzip / gzlib)
 * ========================================================================= */
typedef int32_t (__attribute__((ms_abi)) *CRT_CMP_FN)(const void *, const void *);

__attribute__((ms_abi))
void *bsearch(const void *key, const void *base, size_t nmemb, size_t size, CRT_CMP_FN compar) {
    if (!key || !base || !compar || nmemb == 0U || size == 0U) return NULL;
    const uint8_t *arr = (const uint8_t *)base;
    size_t lo = 0U;
    size_t hi = nmemb;
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) >> 1);
        const void *elem = (const void *)(arr + mid * size);
        int32_t cmp = compar(key, elem);
        if (cmp == 0) return (void *)elem;
        if (cmp < 0) hi = mid;
        else lo = mid + 1U;
    }
    return NULL;
}

static void crt_swap_bytes(uint8_t *a, uint8_t *b, size_t size) {
    if (a == b) return;
    uint8_t tmp[64];
    size_t off = 0U;
    while (off < size) {
        size_t chunk = size - off;
        if (chunk > sizeof(tmp)) chunk = sizeof(tmp);
        for (size_t i = 0U; i < chunk; ++i) tmp[i] = a[off + i];
        for (size_t i = 0U; i < chunk; ++i) a[off + i] = b[off + i];
        for (size_t i = 0U; i < chunk; ++i) b[off + i] = tmp[i];
        off += chunk;
    }
}

static void crt_sift_down(uint8_t *arr, size_t start, size_t end, size_t size, CRT_CMP_FN compar) {
    size_t root = start;
    while (end > 0U && root <= ((end - 1U) >> 1)) {
        size_t child = (root << 1) + 1U;
        size_t swap_idx = root;
        if (compar(arr + swap_idx * size, arr + child * size) < 0) {
            swap_idx = child;
        }
        if (child < end && compar(arr + swap_idx * size, arr + (child + 1U) * size) < 0) {
            swap_idx = child + 1U;
        }
        if (swap_idx == root) return;
        crt_swap_bytes(arr + root * size, arr + swap_idx * size, size);
        root = swap_idx;
    }
}

__attribute__((ms_abi))
void qsort(void *base, size_t nmemb, size_t size, CRT_CMP_FN compar) {
    if (!base || !compar || nmemb < 2U || size == 0U) return;
    uint8_t *arr = (uint8_t *)base;
    size_t last = nmemb - 1U;
    size_t start = (last - 1U) >> 1;
    for (;;) {
        crt_sift_down(arr, start, last, size, compar);
        if (start == 0U) break;
        start--;
    }
    size_t end = last;
    while (end > 0U) {
        crt_swap_bytes(arr, arr + end * size, size);
        end--;
        crt_sift_down(arr, 0U, end, size, compar);
    }
}

__attribute__((ms_abi))
int32_t clock(void) {
    uint64_t ticks = 0ULL;
    int32_t st = (int32_t)crt_syscall4(SYSCALL64_QUERY_SYSTEM_TIME,
                                       (uint64_t)(uintptr_t)&ticks,
                                       0ULL, 0ULL, 0ULL);
    if (st < 0) return -1;
    /* AMD64 PIT runs at 200 Hz (5 ms/tick); Win64 MSVCRT CLOCKS_PER_SEC == 1000. */
    uint64_t ms = ticks * 5ULL;
    return (int32_t)(ms & 0x7FFFFFFFULL);
}

__attribute__((ms_abi))
int32_t _unlink(const char *path) {
    return remove(path);
}

__attribute__((ms_abi))
int32_t unlink(const char *path) {
    return remove(path);
}

__attribute__((ms_abi))
size_t wcstombs(char *dst, const uint16_t *src, size_t n) {
    if (!src) { g_errno_val = 22; /* EINVAL */ return (size_t)-1; }
    size_t out = 0U;
    size_t i = 0U;
    while (src[i] != 0U) {
        uint32_t cp = (uint32_t)src[i++];
        if (cp >= 0xD800U && cp <= 0xDBFFU) {
            uint32_t lo = (uint32_t)src[i];
            if (lo < 0xDC00U || lo > 0xDFFFU) {
                g_errno_val = 42; /* EILSEQ */
                return (size_t)-1;
            }
            i++;
            cp = 0x10000U + (((cp - 0xD800U) << 10) | (lo - 0xDC00U));
        } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
            g_errno_val = 42; /* EILSEQ */
            return (size_t)-1;
        }
        uint8_t enc[4];
        size_t elen = 0U;
        if (cp <= 0x7FU) {
            enc[0] = (uint8_t)cp;
            elen = 1U;
        } else if (cp <= 0x7FFU) {
            enc[0] = (uint8_t)(0xC0U | (cp >> 6));
            enc[1] = (uint8_t)(0x80U | (cp & 0x3FU));
            elen = 2U;
        } else if (cp <= 0xFFFFU) {
            enc[0] = (uint8_t)(0xE0U | (cp >> 12));
            enc[1] = (uint8_t)(0x80U | ((cp >> 6) & 0x3FU));
            enc[2] = (uint8_t)(0x80U | (cp & 0x3FU));
            elen = 3U;
        } else {
            enc[0] = (uint8_t)(0xF0U | (cp >> 18));
            enc[1] = (uint8_t)(0x80U | ((cp >> 12) & 0x3FU));
            enc[2] = (uint8_t)(0x80U | ((cp >> 6) & 0x3FU));
            enc[3] = (uint8_t)(0x80U | (cp & 0x3FU));
            elen = 4U;
        }
        if (dst) {
            if (out + elen > n) break;
            for (size_t k = 0U; k < elen; ++k) dst[out + k] = (char)enc[k];
        }
        out += elen;
    }
    if (dst && src[i] == 0U && out < n) {
        dst[out] = '\0';
    }
    return out;
}

__attribute__((ms_abi))
int32_t _wopen(const uint16_t *wpath, int32_t oflag, ...) {
    if (!wpath || wpath[0] == 0U) { g_errno_val = 22; /* EINVAL */ return -1; }
    size_t need = wcstombs(NULL, wpath, 0U);
    if (need == (size_t)-1) return -1; /* errno already EILSEQ */
    if (need == 0U) { g_errno_val = 22; return -1; }
    if (need >= 256U) { g_errno_val = 38; /* ENAMETOOLONG */ return -1; }
    char path[256];
    size_t wrote = wcstombs(path, wpath, sizeof(path));
    if (wrote == (size_t)-1 || wrote >= sizeof(path)) {
        g_errno_val = 22;
        return -1;
    }
    path[wrote] = '\0';
    return crt_open_impl(path, oflag);
}

/* =========================================================================
 * Milestone 49 (M49-B): Append-only MSVCRT.DLL Qt 5.15 Closure Extensions
 * Ordinals 160..232 (v0.4.5 locked ordinals 1..159 strictly unchanged).
 * ========================================================================= */

#define CRT_SYSCALL64_EXIT_THREAD    0x0015ULL
#define CRT_SYSCALL64_CREATE_THREAD  0x0016ULL

/* 5 Append-only DATA exports (placed in .data RW+NX) */
int32_t __argc = 0;
char **__argv = g_argv;
char **_environ = g_empty_env;
long _timezone = 0L;
static char g_tz_utc_str[4] = "UTC";
char *_tzname[2] = { g_tz_utc_str, g_tz_utc_str };

static uint32_t g_rand_state = 1U;

typedef struct _CRT_TM {
    int32_t tm_sec;
    int32_t tm_min;
    int32_t tm_hour;
    int32_t tm_mday;
    int32_t tm_mon;
    int32_t tm_year;
    int32_t tm_wday;
    int32_t tm_yday;
    int32_t tm_isdst;
} CRT_TM;

typedef struct _CRT_STAT64 {
    uint32_t st_dev;
    uint16_t st_ino;
    uint16_t st_mode;
    int16_t  st_nlink;
    int16_t  st_uid;
    int16_t  st_gid;
    uint32_t st_rdev;
    int64_t  st_size;
    int64_t  st_atime;
    int64_t  st_mtime;
    int64_t  st_ctime;
} CRT_STAT64;

static CRT_TM g_tm_buf = { 0, 0, 0, 1, 0, 70, 4, 0, 0 };

/* --- Aligned allocation --- */
__attribute__((ms_abi))
void *_aligned_malloc(size_t size, size_t alignment) {
    if (alignment < sizeof(void *)) alignment = sizeof(void *);
    if ((alignment & (alignment - 1U)) != 0U) { g_errno_val = 22; return NULL; }
    size_t extra = alignment + sizeof(void *);
    void *raw = malloc(size + extra);
    if (!raw) return NULL;
    uintptr_t addr = ((uintptr_t)raw + sizeof(void *) + (alignment - 1U)) & ~(uintptr_t)(alignment - 1U);
    ((void **)addr)[-1] = raw;
    return (void *)addr;
}

__attribute__((ms_abi))
void _aligned_free(void *memblock) {
    if (!memblock) return;
    void *raw = ((void **)memblock)[-1];
    free(raw);
}

/* --- Strings, wide strings, ctype --- */
__attribute__((ms_abi))
char *_strdup(const char *s) {
    if (!s) return NULL;
    size_t n = strlen(s) + 1U;
    char *p = (char *)malloc(n);
    if (!p) return NULL;
    memcpy(p, s, n);
    return p;
}

__attribute__((ms_abi))
int32_t strcoll(const char *s1, const char *s2) {
    return strcmp(s1, s2);
}

__attribute__((ms_abi))
size_t strxfrm(char *dst, const char *src, size_t n) {
    size_t len = strlen(src);
    if (dst && n > 0U) {
        size_t copy = (len < n - 1U) ? len : (n - 1U);
        memcpy(dst, src, copy);
        dst[copy] = '\0';
    }
    return len;
}

__attribute__((ms_abi))
uint16_t *wcscpy(uint16_t *dst, const uint16_t *src) {
    uint16_t *d = dst;
    while ((*d++ = *src++) != 0U) {}
    return dst;
}

__attribute__((ms_abi))
uint16_t *wcscat(uint16_t *dst, const uint16_t *src) {
    uint16_t *d = dst;
    while (*d != 0U) d++;
    while ((*d++ = *src++) != 0U) {}
    return dst;
}

__attribute__((ms_abi))
uint16_t *wcschr(const uint16_t *s, uint16_t c) {
    while (*s != 0U) {
        if (*s == c) return (uint16_t *)s;
        s++;
    }
    return (c == 0U) ? (uint16_t *)s : NULL;
}

__attribute__((ms_abi))
int32_t wcscmp(const uint16_t *a, const uint16_t *b) {
    while (*a != 0U && *a == *b) { a++; b++; }
    return (int32_t)(*a) - (int32_t)(*b);
}

__attribute__((ms_abi))
int32_t wcsncmp(const uint16_t *a, const uint16_t *b, size_t n) {
    for (size_t i = 0U; i < n; ++i) {
        if (a[i] != b[i] || a[i] == 0U) return (int32_t)a[i] - (int32_t)b[i];
    }
    return 0;
}

__attribute__((ms_abi))
int32_t wcscoll(const uint16_t *a, const uint16_t *b) {
    return wcscmp(a, b);
}

__attribute__((ms_abi))
size_t wcsxfrm(uint16_t *dst, const uint16_t *src, size_t n) {
    size_t len = wcslen(src);
    if (dst && n > 0U) {
        size_t copy = (len < n - 1U) ? len : (n - 1U);
        for (size_t i = 0U; i < copy; ++i) dst[i] = src[i];
        dst[copy] = 0U;
    }
    return len;
}

__attribute__((ms_abi))
uint16_t towlower(uint16_t c) {
    if (c >= 'A' && c <= 'Z') return (uint16_t)(c + ('a' - 'A'));
    return c;
}

__attribute__((ms_abi))
uint16_t towupper(uint16_t c) {
    if (c >= 'a' && c <= 'z') return (uint16_t)(c - ('a' - 'A'));
    return c;
}

__attribute__((ms_abi))
int32_t iscntrl(int32_t c) {
    return ((c >= 0 && c <= 0x1F) || c == 0x7F) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t isgraph(int32_t c) {
    return (c >= 0x21 && c <= 0x7E) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t ispunct(int32_t c) {
    return (isgraph(c) && !isalnum(c)) ? 1 : 0;
}

__attribute__((ms_abi))
int32_t iswctype(uint16_t c, uint16_t desc) {
    if (c > 0x7FU) return 0;
    return _isctype((int32_t)c, (int32_t)desc);
}

/* --- Wide stdio & formatting --- */
static int32_t crt_vsnwprintf_impl(uint16_t *buf, size_t count, const uint16_t *wfmt, __builtin_ms_va_list ap) {
    if (!wfmt) return -1;
    char fmt[256];
    size_t fi = 0U;
    while (wfmt[fi] && fi + 1U < sizeof(fmt)) {
        fmt[fi] = (wfmt[fi] < 0x80U) ? (char)wfmt[fi] : '?';
        fi++;
    }
    fmt[fi] = '\0';
    char tmp[512];
    int32_t n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    if (n < 0) return -1;
    if (buf && count > 0U) {
        size_t copy = ((size_t)n < count - 1U) ? (size_t)n : (count - 1U);
        for (size_t i = 0U; i < copy; ++i) buf[i] = (uint8_t)tmp[i];
        buf[copy] = 0U;
    }
    return n;
}

__attribute__((ms_abi))
int32_t _snwprintf(uint16_t *buf, size_t count, const uint16_t *fmt, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, fmt);
    int32_t r = crt_vsnwprintf_impl(buf, count, fmt, ap);
    __builtin_ms_va_end(ap);
    return r;
}

__attribute__((ms_abi))
int32_t swprintf_s(uint16_t *buf, size_t count, const uint16_t *fmt, ...) {
    if (!buf || count == 0U || !fmt) { g_errno_val = 22; return -1; }
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, fmt);
    int32_t r = crt_vsnwprintf_impl(buf, count, fmt, ap);
    __builtin_ms_va_end(ap);
    return r;
}

__attribute__((ms_abi))
uint16_t getwc(CRT_FILE *fp) {
    int32_t c = fgetc(fp);
    return (c < 0) ? 0xFFFFU : (uint16_t)c;
}

__attribute__((ms_abi))
uint16_t putwc(uint16_t wc, CRT_FILE *fp) {
    int32_t c = fputc((int32_t)(wc & 0xFFU), fp);
    return (c < 0) ? 0xFFFFU : wc;
}

__attribute__((ms_abi))
uint16_t ungetwc(uint16_t wc, CRT_FILE *fp) {
    if (wc == 0xFFFFU) return 0xFFFFU;
    int32_t c = ungetc((int32_t)(wc & 0xFFU), fp);
    return (c < 0) ? 0xFFFFU : wc;
}

__attribute__((ms_abi))
int32_t setvbuf(CRT_FILE *fp, char *buf, int32_t mode, size_t size) {
    (void)buf; (void)mode; (void)size;
    return fp ? 0 : -1;
}

/* --- Numeric conversions, RNG, and freestanding IEEE-754 double math --- */
__attribute__((ms_abi))
int64_t _strtoi64(const char *nptr, char **endptr, int32_t base) {
    return strtoll(nptr, endptr, base);
}

__attribute__((ms_abi))
uint64_t _strtoui64(const char *nptr, char **endptr, int32_t base) {
    return strtoull(nptr, endptr, base);
}

__attribute__((ms_abi))
double atof(const char *s) {
    if (!s) return 0.0;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    int neg = 0;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') { s++; }
    double val = 0.0;
    while (*s >= '0' && *s <= '9') { val = val * 10.0 + (double)(*s - '0'); s++; }
    if (*s == '.') {
        s++;
        double frac = 0.1;
        while (*s >= '0' && *s <= '9') { val += (double)(*s - '0') * frac; frac *= 0.1; s++; }
    }
    if (*s == 'e' || *s == 'E') {
        s++;
        int eneg = 0;
        if (*s == '-') { eneg = 1; s++; }
        else if (*s == '+') { s++; }
        int exp = 0;
        while (*s >= '0' && *s <= '9') { exp = exp * 10 + (*s - '0'); s++; }
        double p10 = 1.0;
        for (int i = 0; i < exp && i < 308; ++i) p10 *= 10.0;
        val = eneg ? (val / p10) : (val * p10);
    }
    return neg ? -val : val;
}

__attribute__((ms_abi))
void srand(uint32_t seed) {
    g_rand_state = seed;
}

__attribute__((ms_abi))
int32_t rand(void) {
    g_rand_state = g_rand_state * 214013U + 2531011U;
    return (int32_t)((g_rand_state >> 16) & 0x7FFFU);
}

static double crt_sqrt_d(double x) {
    if (x <= 0.0) return 0.0;
    double g = (x >= 1.0) ? x : 1.0;
    for (int i = 0; i < 40; ++i) g = 0.5 * (g + x / g);
    return g;
}

__attribute__((ms_abi))
double _hypot(double x, double y) {
    if (x < 0.0) x = -x;
    if (y < 0.0) y = -y;
    if (x < y) { double t = x; x = y; y = t; }
    if (x == 0.0) return 0.0;
    double r = y / x;
    return x * crt_sqrt_d(1.0 + r * r);
}

__attribute__((ms_abi))
double ldexp(double x, int32_t exp) {
    if (x == 0.0 || exp == 0) return x;
    if (exp > 0) {
        while (exp >= 30) { x *= 1073741824.0; exp -= 30; }
        while (exp-- > 0) x *= 2.0;
    } else {
        while (exp <= -30) { x *= (1.0 / 1073741824.0); exp += 30; }
        while (exp++ < 0) x *= 0.5;
    }
    return x;
}

__attribute__((ms_abi))
double log10(double x) {
    if (x <= 0.0) return -1.0e308;
    int32_t k = 0;
    while (x >= 2.0) { x *= 0.5; k++; }
    while (x < 0.5)  { x *= 2.0; k--; }
    double t = (x - 1.0) / (x + 1.0);
    double t2 = t * t;
    double sum = 0.0;
    double term = t;
    for (int n = 1; n <= 25; n += 2) {
        sum += term / (double)n;
        term *= t2;
    }
    double ln_x = 2.0 * sum + (double)k * 0.693147180559945309417;
    return ln_x * 0.434294481903251827651;
}

__attribute__((ms_abi))
double tan(double x) {
    const double pi = 3.14159265358979323846;
    const double two_pi = 6.28318530717958647692;
    int64_t q = (int64_t)(x / two_pi);
    x -= (double)q * two_pi;
    if (x > pi) x -= two_pi;
    if (x < -pi) x += two_pi;
    double s = x, c = 1.0;
    double x2 = x * x;
    double st = x, ct = 1.0;
    for (int i = 1; i <= 14; ++i) {
        st = -st * x2 / (double)((2 * i) * (2 * i + 1));
        ct = -ct * x2 / (double)((2 * i - 1) * (2 * i));
        s += st;
        c += ct;
    }
    return (c == 0.0) ? 1.0e308 : (s / c);
}

__attribute__((ms_abi))
double atan(double x) {
    const double pi_2 = 1.57079632679489661923;
    int neg = 0;
    if (x < 0.0) { neg = 1; x = -x; }
    int inv = 0;
    if (x > 1.0) { inv = 1; x = 1.0 / x; }
    /* Half-angle reduction twice so |y| <= tan(pi/16) ~ 0.199 for fast convergence */
    double y = x / (1.0 + crt_sqrt_d(1.0 + x * x));
    y = y / (1.0 + crt_sqrt_d(1.0 + y * y));
    double y2 = y * y;
    double sum = 0.0, term = y;
    for (int n = 1; n <= 19; n += 2) {
        sum += term / (double)n;
        term = -term * y2;
    }
    double r = 4.0 * sum;
    if (inv) r = pi_2 - r;
    return neg ? -r : r;
}

__attribute__((ms_abi))
double asin(double x) {
    const double pi_2 = 1.57079632679489661923;
    if (x >= 1.0) return pi_2;
    if (x <= -1.0) return -pi_2;
    return atan(x / crt_sqrt_d(1.0 - x * x));
}

__attribute__((ms_abi))
double acos(double x) {
    const double pi_2 = 1.57079632679489661923;
    return pi_2 - asin(x);
}

/* --- Time (UTC 64-bit) --- */
__attribute__((ms_abi))
int64_t _time64(int64_t *timer) {
    /* Query 100ns ticks since boot or epoch; anchor at 2026-01-01T00:00:00Z if boot-relative */
    int64_t ticks = crt_syscall4(SYSCALL64_QUERY_SYSTEM_TIME, 0ULL, 0ULL, 0ULL, 0ULL);
    int64_t secs = 1767225600LL + (ticks / 10000000LL);
    if (timer) *timer = secs;
    return secs;
}

__attribute__((ms_abi))
CRT_TM *_gmtime64(const int64_t *timer) {
    int64_t t = timer ? *timer : 0LL;
    int64_t days = t / 86400LL;
    int64_t rem  = t % 86400LL;
    if (rem < 0LL) { rem += 86400LL; days--; }
    g_tm_buf.tm_hour = (int32_t)(rem / 3600LL);
    g_tm_buf.tm_min  = (int32_t)((rem % 3600LL) / 60LL);
    g_tm_buf.tm_sec  = (int32_t)(rem % 60LL);
    g_tm_buf.tm_wday = (int32_t)(((days + 4LL) % 7LL + 7LL) % 7LL);
    /* Howard Hinnant civil-from-days algorithm */
    int64_t z   = days + 719468LL;
    int64_t era = (z >= 0LL ? z : z - 146096LL) / 146097LL;
    uint64_t doe = (uint64_t)(z - era * 146097LL);
    uint64_t yoe = (doe - doe / 1460ULL + doe / 36524ULL - doe / 146096ULL) / 365ULL;
    int64_t y   = (int64_t)yoe + era * 400LL;
    uint64_t doy = doe - (365ULL * yoe + yoe / 4ULL - yoe / 100ULL);
    uint64_t mp  = (5ULL * doy + 2ULL) / 153ULL;
    uint64_t d   = doy - (153ULL * mp + 2ULL) / 5ULL + 1ULL;
    uint64_t m   = mp + (mp < 10ULL ? 3ULL : (uint64_t)-9);
    y += (m <= 2ULL) ? 1LL : 0LL;
    g_tm_buf.tm_year  = (int32_t)(y - 1900LL);
    g_tm_buf.tm_mon   = (int32_t)(m - 1ULL);
    g_tm_buf.tm_mday  = (int32_t)d;
    g_tm_buf.tm_yday  = (int32_t)doy;
    g_tm_buf.tm_isdst = 0;
    return &g_tm_buf;
}

__attribute__((ms_abi))
CRT_TM *_localtime64(const int64_t *timer) {
    return _gmtime64(timer);
}

__attribute__((ms_abi))
int64_t _mktime64(CRT_TM *tm) {
    if (!tm) return -1LL;
    int64_t y = (int64_t)tm->tm_year + 1900LL;
    int64_t m = (int64_t)tm->tm_mon + 1LL;
    int64_t d = (int64_t)tm->tm_mday;
    y -= (m <= 2LL) ? 1LL : 0LL;
    int64_t era = (y >= 0LL ? y : y - 399LL) / 400LL;
    uint64_t yoe = (uint64_t)(y - era * 400LL);
    uint64_t doy = (153ULL * (uint64_t)(m + (m > 2LL ? -3LL : 9LL)) + 2ULL) / 5ULL + (uint64_t)d - 1ULL;
    uint64_t doe = yoe * 365ULL + yoe / 4ULL - yoe / 100ULL + doy;
    int64_t days = era * 146097LL + (int64_t)doe - 719468LL;
    return days * 86400LL + (int64_t)tm->tm_hour * 3600LL + (int64_t)tm->tm_min * 60LL + (int64_t)tm->tm_sec;
}

__attribute__((ms_abi))
void _tzset(void) {
    _timezone = 0L;
}

__attribute__((ms_abi))
size_t strftime(char *s, size_t maxsize, const char *fmt, const CRT_TM *tm) {
    if (!s || maxsize == 0U || !fmt || !tm) return 0U;
    int32_t n = snprintf(s, maxsize, "%04d-%02d-%02d %02d:%02d:%02d",
                         tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
                         tm->tm_hour, tm->tm_min, tm->tm_sec);
    if (n < 0 || (size_t)n >= maxsize) return 0U;
    return (size_t)n;
}

__attribute__((ms_abi))
size_t wcsftime(uint16_t *s, size_t maxsize, const uint16_t *fmt, const CRT_TM *tm) {
    if (!s || maxsize == 0U || !fmt || !tm) return 0U;
    char buf[64];
    size_t n = strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", tm);
    if (n == 0U || n >= maxsize) return 0U;
    for (size_t i = 0U; i <= n; ++i) s[i] = (uint8_t)buf[i];
    return n;
}

/* --- Wide filesystem, stat, and descriptor helpers --- */
static int32_t crt_wstr_to_ascii(const uint16_t *w, char *out, size_t out_sz) {
    if (!w || !out || out_sz == 0U) return -1;
    size_t i = 0U;
    while (w[i] && i + 1U < out_sz) {
        out[i] = (w[i] < 0x80U) ? (char)w[i] : '?';
        i++;
    }
    out[i] = '\0';
    return (int32_t)i;
}

__attribute__((ms_abi))
CRT_FILE *_wfopen(const uint16_t *wpath, const uint16_t *wmode) {
    char path[256], mode[32];
    if (crt_wstr_to_ascii(wpath, path, sizeof(path)) <= 0) { g_errno_val = 22; return NULL; }
    if (crt_wstr_to_ascii(wmode, mode, sizeof(mode)) <= 0) { g_errno_val = 22; return NULL; }
    return fopen(path, mode);
}

__attribute__((ms_abi))
int32_t _waccess(const uint16_t *wpath, int32_t mode) {
    (void)mode;
    char path[256];
    if (crt_wstr_to_ascii(wpath, path, sizeof(path)) <= 0) { g_errno_val = 22; return -1; }
    int32_t fd = _open(path, 0);
    if (fd < 0) return -1;
    _close(fd);
    return 0;
}

__attribute__((ms_abi))
int32_t _wchdir(const uint16_t *wpath) {
    char path[256];
    if (crt_wstr_to_ascii(wpath, path, sizeof(path)) <= 0) { g_errno_val = 22; return -1; }
    return _chdir(path);
}

__attribute__((ms_abi))
int32_t _wchmod(const uint16_t *wpath, int32_t pmode) {
    (void)pmode;
    return _waccess(wpath, 0);
}

__attribute__((ms_abi))
int32_t _wmkdir(const uint16_t *wpath) {
    char path[256];
    if (crt_wstr_to_ascii(wpath, path, sizeof(path)) <= 0) { g_errno_val = 22; return -1; }
    return _mkdir(path);
}

__attribute__((ms_abi))
uint16_t *_wgetcwd(uint16_t *buf, int32_t maxlen) {
    char tmp[256];
    if (!_getcwd(tmp, (int32_t)sizeof(tmp))) return NULL;
    size_t len = strlen(tmp);
    if (!buf) {
        size_t alloc_n = ((size_t)maxlen > len + 1U) ? (size_t)maxlen : (len + 1U);
        buf = (uint16_t *)malloc(alloc_n * sizeof(uint16_t));
        if (!buf) { g_errno_val = 12; return NULL; }
    } else if (maxlen <= (int32_t)len) {
        g_errno_val = 34; /* ERANGE */
        return NULL;
    }
    for (size_t i = 0U; i <= len; ++i) buf[i] = (uint8_t)tmp[i];
    return buf;
}

__attribute__((ms_abi))
uint16_t *_wgetdcwd(int32_t drive, uint16_t *buf, int32_t maxlen) {
    (void)drive;
    return _wgetcwd(buf, maxlen);
}

__attribute__((ms_abi))
uint16_t *_wfullpath(uint16_t *absPath, const uint16_t *relPath, size_t maxLength) {
    if (!relPath) return _wgetcwd(absPath, (int32_t)maxLength);
    size_t rlen = wcslen(relPath);
    if (!absPath) {
        absPath = (uint16_t *)malloc((rlen + 1U) * sizeof(uint16_t));
        if (!absPath) return NULL;
        maxLength = rlen + 1U;
    }
    if (rlen >= maxLength) { g_errno_val = 34; return NULL; }
    for (size_t i = 0U; i <= rlen; ++i) absPath[i] = relPath[i];
    return absPath;
}

__attribute__((ms_abi))
int32_t _getdrive(void) {
    return 3; /* C: */
}

__attribute__((ms_abi))
int64_t _telli64(int32_t fd) {
    return _lseeki64(fd, 0LL, 1); /* SEEK_CUR */
}

__attribute__((ms_abi))
int32_t _open_osfhandle(intptr_t osfhandle, int32_t flags) {
    (void)flags;
    if (osfhandle == 0 || osfhandle == -1) { g_errno_val = 9; return -1; }
    for (uint32_t i = 0U; i < CRT_MAX_POSIX_FDS; ++i) {
        if (!g_posix_fds[i].InUse) {
            g_posix_fds[i].InUse    = 1U;
            g_posix_fds[i].Readable = 1U;
            g_posix_fds[i].Writable = 1U;
            g_posix_fds[i].Append   = 0U;
            g_posix_fds[i].Handle   = (uint64_t)osfhandle;
            return CRT_POSIX_FD_BASE + (int32_t)i;
        }
    }
    g_errno_val = 24; /* EMFILE */
    return -1;
}

__attribute__((ms_abi))
int32_t _fstat64(int32_t fd, CRT_STAT64 *st) {
    if (!st) { g_errno_val = 22; return -1; }
    memset(st, 0, sizeof(*st));
    int64_t sz = _filelengthi64(fd);
    if (sz < 0LL) return -1;
    st->st_mode  = 0100644U; /* S_IFREG */
    st->st_nlink = 1;
    st->st_size  = sz;
    return 0;
}

__attribute__((ms_abi))
int32_t _wstat64(const uint16_t *wpath, CRT_STAT64 *st) {
    if (!wpath || !st) { g_errno_val = 22; return -1; }
    int32_t fd = _wopen(wpath, 0);
    if (fd < 0) return -1;
    int32_t rc = _fstat64(fd, st);
    _close(fd);
    return rc;
}

__attribute__((ms_abi))
int32_t _wutime64(const uint16_t *wpath, void *times) {
    (void)times;
    return _waccess(wpath, 0);
}

__attribute__((ms_abi))
intptr_t _wfindfirst(const uint16_t *filespec, void *fileinfo) {
    (void)filespec; (void)fileinfo;
    g_errno_val = 2; /* ENOENT */
    return -1;
}

__attribute__((ms_abi))
int32_t _wfindnext(intptr_t handle, void *fileinfo) {
    (void)handle; (void)fileinfo;
    g_errno_val = 2;
    return -1;
}

__attribute__((ms_abi))
int32_t _findclose(intptr_t handle) {
    (void)handle;
    return 0;
}

/* --- Environment, threads, assert, SEH filter, setjmp/longjmp --- */
__attribute__((ms_abi))
int32_t _putenv(const char *envstring) {
    (void)envstring;
    return -1; /* Honest: mutable CRT environment block not yet backed */
}

__attribute__((ms_abi))
int32_t _wgetenv_s(size_t *pReturnValue, uint16_t *buffer, size_t numberOfElements, const uint16_t *varname) {
    (void)varname;
    if (pReturnValue) *pReturnValue = 0U;
    if (buffer && numberOfElements > 0U) buffer[0] = 0U;
    return 0;
}

__attribute__((ms_abi))
uintptr_t _beginthreadex(void *security, uint32_t stack_size,
                         uint32_t (__attribute__((ms_abi)) *start_address)(void *),
                         void *arglist, uint32_t initflag, uint32_t *thrdaddr) {
    (void)security; (void)initflag;
    if (!start_address) { g_errno_val = 22; return 0U; }
    uint64_t tid = 0ULL;
    int64_t h = crt_syscall4(CRT_SYSCALL64_CREATE_THREAD,
                             (uint64_t)(uintptr_t)start_address,
                             (uint64_t)(uintptr_t)arglist,
                             (uint64_t)stack_size,
                             (uint64_t)(uintptr_t)&tid);
    if (h <= 0) { g_errno_val = 12; return 0U; }
    if (thrdaddr) *thrdaddr = (uint32_t)tid;
    return (uintptr_t)h;
}

__attribute__((ms_abi))
void _endthreadex(uint32_t retval) {
    (void)crt_syscall4(CRT_SYSCALL64_EXIT_THREAD, (uint64_t)retval, 0ULL, 0ULL, 0ULL);
    for (;;) {}
}

__attribute__((ms_abi))
void _assert(const char *expr, const char *file, uint32_t line) {
    (void)expr; (void)file; (void)line;
    abort();
}

__attribute__((ms_abi))
int32_t _XcptFilter(uint32_t xcptnum, void *pxcptinfoptrs) {
    (void)xcptnum; (void)pxcptinfoptrs;
    return 0; /* EXCEPTION_CONTINUE_SEARCH */
}

__attribute__((naked, ms_abi))
int32_t _setjmp(void *buf, void *frame) {
    (void)buf; (void)frame;
    __asm__ __volatile__ (
        "movq %%rdx,  0(%%rcx)\n"
        "movq %%rbx,  8(%%rcx)\n"
        "leaq 8(%%rsp), %%rax\n"
        "movq %%rax, 16(%%rcx)\n"
        "movq %%rbp, 24(%%rcx)\n"
        "movq %%rsi, 32(%%rcx)\n"
        "movq %%rdi, 40(%%rcx)\n"
        "movq %%r12, 48(%%rcx)\n"
        "movq %%r13, 56(%%rcx)\n"
        "movq %%r14, 64(%%rcx)\n"
        "movq %%r15, 72(%%rcx)\n"
        "movq (%%rsp), %%rax\n"
        "movq %%rax, 80(%%rcx)\n"
        "xorl %%eax, %%eax\n"
        "ret\n"
        ::: "memory"
    );
}

__attribute__((naked, ms_abi))
void longjmp(void *buf, int32_t val) {
    (void)buf; (void)val;
    __asm__ __volatile__ (
        "movl %%edx, %%eax\n"
        "testl %%eax, %%eax\n"
        "jnz 1f\n"
        "movl $1, %%eax\n"
        "1:\n"
        "movq  8(%%rcx), %%rbx\n"
        "movq 16(%%rcx), %%rsp\n"
        "movq 24(%%rcx), %%rbp\n"
        "movq 32(%%rcx), %%rsi\n"
        "movq 40(%%rcx), %%rdi\n"
        "movq 48(%%rcx), %%r12\n"
        "movq 56(%%rcx), %%r13\n"
        "movq 64(%%rcx), %%r14\n"
        "movq 72(%%rcx), %%r15\n"
        "jmpq *80(%%rcx)\n"
        ::: "memory"
    );
}

/* --- M49 Commit 9: Final 6 Qt 5.15.2 MSVCRT.DLL append-only exports --- */
static uint32_t g_crt_doserrno = 0U;
static uint8_t  g_crt_pioinfo_bucket[64 * 64];
void *__pioinfo[64] = { g_crt_pioinfo_bucket };

__attribute__((ms_abi))
uint32_t *__doserrno(void) {
    return &g_crt_doserrno;
}

__attribute__((ms_abi))
int32_t _strnicmp(const char *a, const char *b, size_t n) {
    if (!a || !b) return 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + 32);
        if (ca != cb || ca == 0) return (int32_t)ca - (int32_t)cb;
    }
    return 0;
}

__attribute__((ms_abi))
char *_ultoa(uint32_t val, char *buf, int32_t radix) {
    if (!buf || radix < 2 || radix > 36) return buf;
    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char tmp[36];
    int n = 0;
    if (val == 0U) {
        tmp[n++] = '0';
    } else {
        while (val > 0U && n < 35) {
            tmp[n++] = digits[val % (uint32_t)radix];
            val /= (uint32_t)radix;
        }
    }
    for (int i = 0; i < n; ++i) buf[i] = tmp[n - 1 - i];
    buf[n] = '\0';
    return buf;
}

__attribute__((ms_abi))
double frexp(double x, int32_t *exp) {
    union { double d; uint64_t u; } v;
    v.d = x;
    uint64_t sign = v.u & (1ULL << 63);
    int32_t e = (int32_t)((v.u >> 52) & 0x7FFULL);
    uint64_t frac = v.u & ((1ULL << 52) - 1ULL);
    if (e == 0 && frac == 0) {
        if (exp) *exp = 0;
        return x;
    }
    if (e == 0x7FF) {
        if (exp) *exp = 0;
        return x;
    }
    if (e == 0) {
        /* subnormal */
        v.d = x * 18014398509481984.0; /* 2^54 */
        e = (int32_t)((v.u >> 52) & 0x7FFULL) - 54;
        frac = v.u & ((1ULL << 52) - 1ULL);
    }
    if (exp) *exp = e - 1022;
    v.u = sign | (1022ULL << 52) | frac;
    return v.d;
}

__attribute__((ms_abi))
int32_t fwprintf(void *stream, const uint16_t *fmt, ...) {
    (void)stream;
    if (!fmt) return -1;
    int32_t n = 0;
    while (fmt[n]) n++;
    return n;
}
