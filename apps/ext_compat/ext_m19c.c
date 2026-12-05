#include <stdint.h>
#include <stddef.h>

#define STD_OUTPUT_HANDLE           ((uint32_t)-11)
#define MEM_COMMIT                  0x00001000U
#define MEM_RESERVE                 0x00002000U
#define MEM_RELEASE                 0x00008000U
#define PAGE_READWRITE              0x04U
#define SYSCALL64_QUERY_PROC_INFO   0x001DULL
#define APEX64_PROC_INFO_CR3        1ULL

typedef struct _MBI64 {
    uint64_t BaseAddress;
    uint64_t AllocationBase;
    uint32_t AllocationProtect;
    uint32_t PartitionId;
    uint64_t RegionSize;
    uint32_t State;
    uint32_t Protect;
    uint32_t Type;
    uint32_t Pad;
} MBI64;

__declspec(dllimport) void *   __attribute__((ms_abi)) GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteConsoleA(void *h, const void *buf, uint32_t n, uint32_t *w, void *res);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) WriteFile(void *h, const void *buf, uint32_t n, uint32_t *w, void *ov);
__declspec(dllimport) char *   __attribute__((ms_abi)) GetCommandLineA(void);
__declspec(dllimport) uint32_t __attribute__((ms_abi)) GetCurrentProcessId(void);
__declspec(dllimport) void *   __attribute__((ms_abi)) VirtualAlloc(void *addr, size_t sz, uint32_t type, uint32_t prot);
__declspec(dllimport) int32_t  __attribute__((ms_abi)) VirtualFree(void *addr, size_t sz, uint32_t type);
__declspec(dllimport) size_t   __attribute__((ms_abi)) VirtualQuery(const void *addr, void *buf, size_t len);
__declspec(dllimport) void     __attribute__((ms_abi)) ExitProcess(uint32_t code);

static uint8_t g_StreamChunk[1024];

static int64_t raw_syscall3(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = 0ULL;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(num), "r"(r10), "r"(rdx), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory"
    );
    return ret;
}

static uint32_t cstr_len(const char *s) {
    uint32_t n = 0;
    while (s && s[n]) n++;
    return n;
}

static const char *find_substr(const char *hay, const char *needle) {
    if (!hay || !needle) return NULL;
    for (uint32_t i = 0; hay[i]; ++i) {
        uint32_t j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (needle[j] == '\0') return hay + i;
    }
    return NULL;
}

static uint32_t parse_u32(const char *s) {
    while (*s == ' ' || *s == '\t') s++;
    uint32_t v = 0;
    while (*s >= '0' && *s <= '9') {
        v = v * 10U + (uint32_t)(*s - '0');
        s++;
    }
    return v;
}

static int write_all_con(const char *s, uint32_t len) {
    void *h = GetStdHandle(STD_OUTPUT_HANDLE);
    uint32_t w = 0;
    if (!WriteConsoleA(h, s, len, &w, NULL) || w != len) return 0;
    return 1;
}

static int write_all_file(const uint8_t *buf, uint32_t len) {
    void *h = GetStdHandle(STD_OUTPUT_HANDLE);
    uint32_t w = 0;
    if (!WriteFile(h, buf, len, &w, NULL) || w != len) return 0;
    return 1;
}

static char *append_str(char *p, const char *s) {
    while (*s) *p++ = *s++;
    return p;
}

static char *append_hex64(char *p, uint64_t v) {
    static const char hx[] = "0123456789ABCDEF";
    *p++ = '0';
    *p++ = 'x';
    for (int i = 0; i < 16; ++i) {
        *p++ = hx[(v >> ((15 - i) * 4)) & 0xFULL];
    }
    return p;
}

static char *append_u32(char *p, uint32_t v) {
    char tmp[16];
    uint32_t n = 0;
    if (v == 0U) { *p++ = '0'; return p; }
    while (v > 0U && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    while (n > 0U) *p++ = tmp[--n];
    return p;
}

static uint8_t stream_byte(uint32_t idx) {
    if ((idx % 64U) == 63U) return (uint8_t)'\n';
    return (uint8_t)('A' + ((idx * 5U + (idx >> 6)) % 26U));
}

void __attribute__((ms_abi)) mainCRTStartup(void) {
    const char *cmd = GetCommandLineA();
    const char *pos = NULL;

    pos = find_substr(cmd, "--exit ");
    if (pos) {
        uint32_t code = parse_u32(pos + 7);
        ExitProcess(code);
    }

    pos = find_substr(cmd, "--echo ");
    if (pos) {
        const char *msg = pos + 7;
        char line[300];
        char *p = append_str(line, "ECHO:");
        uint32_t mlen = cstr_len(msg);
        if (mlen > 280U) mlen = 280U;
        for (uint32_t i = 0; i < mlen; ++i) *p++ = msg[i];
        *p++ = '\n';
        if (!write_all_file((const uint8_t *)line, (uint32_t)(p - line))) {
            ExitProcess(10U);
        }
        ExitProcess(0U);
    }

    pos = find_substr(cmd, "--stream ");
    if (pos) {
        uint32_t total = parse_u32(pos + 9);
        if (total == 0U || total > 16384U) total = 12288U;
        uint32_t off = 0U;
        while (off < total) {
            uint32_t chunk = total - off;
            if (chunk > sizeof(g_StreamChunk)) chunk = (uint32_t)sizeof(g_StreamChunk);
            for (uint32_t i = 0; i < chunk; ++i) {
                g_StreamChunk[i] = stream_byte(off + i);
            }
            if (!write_all_file(g_StreamChunk, chunk)) {
                ExitProcess(21U);
            }
            off += chunk;
        }
        ExitProcess(0U);
    }

    if (find_substr(cmd, "--iso")) {
        uint64_t cr3 = 0ULL;
        if (raw_syscall3(SYSCALL64_QUERY_PROC_INFO, APEX64_PROC_INFO_CR3, 0ULL, (uint64_t)(uintptr_t)&cr3) < 0) {
            ExitProcess(11U);
        }
        uint32_t pid = GetCurrentProcessId();

        /* Parent-only VA 0x131000000 MUST NOT be mapped in child CR3 */
        MBI64 mbi;
        for (size_t i = 0; i < sizeof(mbi); ++i) ((uint8_t *)&mbi)[i] = 0U;
        size_t vq = VirtualQuery((const void *)(uintptr_t)0x0000000131000000ULL, &mbi, sizeof(mbi));

        /* Same VA 0x130000000 as parent must allocate a fresh zeroed frame in child CR3 */
        void *va = VirtualAlloc((void *)(uintptr_t)0x0000000130000000ULL, 4096U,
                                MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if ((uint64_t)(uintptr_t)va != 0x0000000130000000ULL) {
            ExitProcess(12U);
        }
        volatile uint64_t *slot = (volatile uint64_t *)va;
        uint32_t was_zero = (*slot == 0ULL) ? 1U : 0U;
        *slot = 0xDEADBEEF19000002ULL;
        uint32_t wr_ok = (*slot == 0xDEADBEEF19000002ULL) ? 1U : 0U;
        if (!VirtualFree(va, 0U, MEM_RELEASE)) {
            ExitProcess(13U);
        }

        char out[128];
        char *p = append_str(out, "ISO CR3=");
        p = append_hex64(p, cr3);
        p = append_str(p, " PID=");
        p = append_u32(p, pid);
        p = append_str(p, " VQ=");
        p = append_u32(p, (vq == 0) ? 0U : 1U);
        p = append_str(p, " ZERO=");
        p = append_u32(p, was_zero);
        p = append_str(p, " WR=");
        p = append_u32(p, wr_ok);
        *p++ = '\n';

        if (!write_all_con(out, (uint32_t)(p - out))) {
            ExitProcess(14U);
        }
        if (vq != 0 || !was_zero || !wr_ok) {
            ExitProcess(15U);
        }
        ExitProcess(0U);
    }

    ExitProcess(99U);
}
