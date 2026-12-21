/* ============================================================================
 * Apex OS Milestone 58 — CMD.EXE (Full Ring 3 CP/M-DOS Command Processor)
 *
 * Built-in DOS/Windows commands:
 *   DIR, CD/CHDIR, MD/MKDIR, RD/RMDIR, COPY, MOVE, REN/RENAME, DEL/ERASE,
 *   TYPE, ECHO, SET, PATH, CLS, VER, REM, IF, GOTO, HELP, EXIT
 * Built-in NT admin commands:
 *   TASKLIST, TASKKILL /PID <n>, IPCONFIG, APEXCTL <SYSMON|CSPRNG|DISPLAY w h>
 * Supports > / >> output redirection, %VAR% expansion, and .bat execution.
 * ============================================================================ */
#include <stdint.h>
#include "cmd_engine.h"

#define STD_INPUT_HANDLE                ((uint32_t)-10)
#define STD_OUTPUT_HANDLE               ((uint32_t)-11)
#define INVALID_HANDLE_VALUE            ((void *)(intptr_t)-1)
#define GENERIC_READ                    0x80000000U
#define GENERIC_WRITE                   0x40000000U
#define CREATE_ALWAYS                   2U
#define OPEN_EXISTING                   3U
#define OPEN_ALWAYS                     4U
#define FILE_ATTRIBUTE_NORMAL           0x00000080U
#define FILE_ATTRIBUTE_DIRECTORY        0x00000010U
#define FILE_END                        2U

#define SYSCALL64_DISP_SET_MODE         0x2017ULL
#define SYSCALL64_SYSMON_SNAPSHOT       0x2020ULL
#define SYSCALL64_SYSMON_ENUM_PROCS     0x2021ULL
#define SYSCALL64_SYSMON_TERMINATE      0x2022ULL
#define SYSCALL64_CSPRNG_INFO           0x2025ULL
#define STATUS_ACCESS_DENIED            0xC0000022U

typedef void     *HANDLE;
typedef int       BOOL;
typedef uint32_t  DWORD;
typedef uint16_t  WCHAR;
typedef const char  *LPCSTR;
typedef const WCHAR *LPCWSTR;

typedef struct _FILETIME {
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
} FILETIME;

typedef struct _WIN32_FIND_DATAA {
    DWORD    dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD    nFileSizeHigh;
    DWORD    nFileSizeLow;
    DWORD    dwReserved0;
    DWORD    dwReserved1;
    char     cFileName[260];
    char     cAlternateFileName[14];
} WIN32_FIND_DATAA;

typedef struct _APEX_PROC_ENTRY {
    uint32_t Pid;
    uint32_t ParentPid;
    uint32_t State;
    uint32_t ThreadCount;
    uint32_t WorkingSetKb;
    uint32_t Protected;
    uint64_t CpuTicks;
    char     Name[32];
} APEX_PROC_ENTRY;

typedef struct _APEX_SYSMON_SNAPSHOT {
    uint64_t UptimeTicks;
    uint64_t TotalRamBytes;
    uint64_t ActivePfnPages;
    uint64_t PoolTotalBytes;
    uint64_t PoolUsedBytes;
    uint64_t PoolFreeBytes;
    uint32_t ActivePoolAllocs;
    uint32_t ProcessCount;
    uint32_t ThreadCount;
    uint32_t ShellExecCount;
} APEX_SYSMON_SNAPSHOT;

typedef struct _APEX_CSPRNG_INFO {
    uint32_t Initialized;
    uint32_t RdrandAvailable;
    uint64_t ReseedCount;
    uint64_t BytesGenerated;
} APEX_CSPRNG_INFO;

typedef struct _IP_ADDR_STRING {
    struct _IP_ADDR_STRING *Next;
    char     IpAddress[16];
    char     IpMask[16];
    uint32_t Context;
} IP_ADDR_STRING;

typedef struct _IP_ADAPTER_INFO {
    struct _IP_ADAPTER_INFO *Next;
    uint32_t                 ComboIndex;
    char                     AdapterName[260];
    char                     Description[132];
    uint32_t                 AddressLength;
    uint8_t                  Address[8];
    uint32_t                 Index;
    uint32_t                 Type;
    uint32_t                 DhcpEnabled;
    IP_ADDR_STRING          *CurrentIpAddress;
    IP_ADDR_STRING           IpAddressList;
    IP_ADDR_STRING           GatewayList;
    IP_ADDR_STRING           DhcpServer;
    int32_t                  HaveWins;
    IP_ADDR_STRING           PrimaryWinsServer;
    IP_ADDR_STRING           SecondaryWinsServer;
    int64_t                  LeaseObtained;
    int64_t                  LeaseExpires;
} IP_ADAPTER_INFO;

/* KERNEL32.DLL */
__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL   __stdcall WriteFile(HANDLE hFile, const void *lpBuffer, DWORD nBytes, DWORD *lpWritten, void *lpOverlapped);
__declspec(dllimport) BOOL   __stdcall ReadFile(HANDLE hFile, void *lpBuffer, DWORD nBytes, DWORD *lpRead, void *lpOverlapped);
__declspec(dllimport) HANDLE __stdcall CreateFileA(LPCSTR lpFileName, DWORD dwAccess, DWORD dwShare, void *lpSec, DWORD dwDisp, DWORD dwFlags, HANDLE hTmpl);
__declspec(dllimport) BOOL   __stdcall CloseHandle(HANDLE hObject);
__declspec(dllimport) BOOL   __stdcall CreateDirectoryA(LPCSTR lpPathName, void *lpSec);
__declspec(dllimport) BOOL   __stdcall RemoveDirectoryA(LPCSTR lpPathName);
__declspec(dllimport) BOOL   __stdcall CopyFileW(LPCWSTR lpOld, LPCWSTR lpNew, BOOL bFail);
__declspec(dllimport) BOOL   __stdcall MoveFileA(LPCSTR lpOld, LPCSTR lpNew);
__declspec(dllimport) BOOL   __stdcall DeleteFileA(LPCSTR lpFileName);
__declspec(dllimport) HANDLE __stdcall FindFirstFileA(LPCSTR lpFileName, WIN32_FIND_DATAA *lpFindFileData);
__declspec(dllimport) BOOL   __stdcall FindNextFileA(HANDLE hFindFile, WIN32_FIND_DATAA *lpFindFileData);
__declspec(dllimport) BOOL   __stdcall FindClose(HANDLE hFindFile);
__declspec(dllimport) DWORD  __stdcall GetFileAttributesA(LPCSTR lpFileName);
__declspec(dllimport) void   __stdcall ExitProcess(DWORD uExitCode);

/* IPHLPAPI.DLL */
__declspec(dllimport) uint32_t __stdcall GetAdaptersInfo(IP_ADAPTER_INFO *pAdapterInfo, uint32_t *pOutBufLen);

static HANDLE    g_StdOut;
static HANDLE    g_StdIn;
static CMD_STATE g_State;
static int       g_ShouldExit = 0;

/* Output capture buffer for > / >> redirection */
static int      g_RedirActive = 0;
static char     g_RedirBuf[2048];
static uint32_t g_RedirLen = 0U;

static char g_BatBuf[4096];
static char g_FileBuf[4096];

static inline uint64_t apex_syscall3(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2) {
    uint64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(num), "r"(r10), "r"(rdx), "r"(r8)
        : "rcx", "r11", "memory"
    );
    return ret;
}

static void out_puts(const char *s) {
    if (!s) return;
    DWORD len = (DWORD)cmd_strlen(s);
    if (len == 0U) return;
    if (g_RedirActive) {
        for (DWORD i = 0U; i < len && g_RedirLen + 1U < sizeof(g_RedirBuf); ++i) {
            g_RedirBuf[g_RedirLen++] = s[i];
        }
        g_RedirBuf[g_RedirLen] = '\0';
        return;
    }
    DWORD wr = 0U;
    WriteFile(g_StdOut, s, len, &wr, (void *)0);
}

static void out_u64(uint64_t v) {
    char buf[24], rev[24];
    int i = 0;
    if (v == 0ULL) { out_puts("0"); return; }
    while (v > 0ULL && i < 23) {
        buf[i++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    for (int j = 0; j < i; ++j) rev[j] = buf[i - 1 - j];
    rev[i] = '\0';
    out_puts(rev);
}

static uint32_t parse_u32(const char *s) {
    uint32_t v = 0U;
    if (!s) return 0U;
    while (*s >= '0' && *s <= '9') {
        v = v * 10U + (uint32_t)(*s - '0');
        s++;
    }
    return v;
}

static void a2w_lit(WCHAR *dst, size_t max_w, const char *src) {
    size_t i = 0U;
    while (src && src[i] && i + 1U < max_w) {
        dst[i] = (WCHAR)(uint8_t)src[i];
        i++;
    }
    dst[i] = 0U;
}

static int file_exists(const char *path) {
    DWORD a = GetFileAttributesA(path);
    return (a != 0xFFFFFFFFU) ? 1 : 0;
}

static int write_file_all(const char *path, const char *data, uint32_t len, int append) {
    static char merged[4096];
    uint32_t total = 0U;
    if (append) {
        HANDLE hr = CreateFileA(path, GENERIC_READ, 0U, (void *)0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
        if (hr != INVALID_HANDLE_VALUE && hr != (HANDLE)0) {
            DWORD rd = 0U;
            if (ReadFile(hr, merged, sizeof(merged) - 1U, &rd, (void *)0)) {
                total = rd;
            }
            CloseHandle(hr);
        }
    }
    for (uint32_t i = 0U; i < len && total < sizeof(merged); ++i) {
        merged[total++] = data[i];
    }
    HANDLE hw = CreateFileA(path, GENERIC_WRITE, 0U, (void *)0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
    if (hw == INVALID_HANDLE_VALUE || hw == (HANDLE)0) return 0;
    DWORD wr = 0U;
    BOOL ok = WriteFile(hw, merged, total, &wr, (void *)0);
    CloseHandle(hw);
    return (ok && wr == total) ? 1 : 0;
}

static int exec_parsed(const CMD_PARSED_LINE *pl, char *goto_label_out, size_t goto_sz);

static int exec_line_str(const char *raw_line, char *goto_label_out, size_t goto_sz) {
    char expanded[CMD_MAX_LINE];
    cmd_expand_vars(&g_State, raw_line, expanded, sizeof(expanded));

    CMD_PARSED_LINE pl;
    cmd_parse_line(expanded, &pl);
    if (pl.IsEmpty || pl.IsComment || pl.IsLabel) return 0;

    if (pl.RedirMode != 0 && pl.RedirPath[0]) {
        g_RedirActive = 1;
        g_RedirLen = 0U;
        g_RedirBuf[0] = '\0';
    }

    int rc = exec_parsed(&pl, goto_label_out, goto_sz);

    if (g_RedirActive) {
        g_RedirActive = 0;
        char rpath[CMD_MAX_PATH];
        cmd_resolve_path(g_State.Cwd, pl.RedirPath, rpath, sizeof(rpath));
        if (!write_file_all(rpath, g_RedirBuf, g_RedirLen, (pl.RedirMode == 2))) {
            rc = 1;
        }
    }
    g_State.LastErrorLevel = rc;
    return rc;
}

static int exec_parsed(const CMD_PARSED_LINE *pl, char *goto_label_out, size_t goto_sz) {
    const char *cmd = pl->Argv[0];

    if (cmd_strieq(cmd, "HELP")) {
        out_puts("Apex OS CMD.EXE Built-in Commands:\r\n");
        out_puts("  DIR CD MD RD COPY MOVE REN DEL TYPE ECHO SET PATH CLS VER\r\n");
        out_puts("  IF GOTO REM TASKLIST TASKKILL IPCONFIG APEXCTL HELP EXIT\r\n");
        return 0;
    }
    if (cmd_strieq(cmd, "VER")) {
        out_puts("Apex OS [Version 0.5.1-preview / NT 10.0.19045 AMD64]\r\n");
        return 0;
    }
    if (cmd_strieq(cmd, "CLS")) {
        out_puts("\x1b[2J\x1b[H");
        return 0;
    }
    if (cmd_strieq(cmd, "EXIT")) {
        g_ShouldExit = 1;
        return (pl->Argc >= 2) ? (int)parse_u32(pl->Argv[1]) : 0;
    }
    if (cmd_strieq(cmd, "ECHO")) {
        if (pl->Argc == 2 && cmd_strieq(pl->Argv[1], "OFF")) {
            g_State.EchoOn = 0;
            return 0;
        }
        if (pl->Argc == 2 && cmd_strieq(pl->Argv[1], "ON")) {
            g_State.EchoOn = 1;
            return 0;
        }
        out_puts(pl->RestAfterCmd);
        out_puts("\r\n");
        return 0;
    }
    if (cmd_strieq(cmd, "SET")) {
        if (pl->Argc == 1) {
            for (uint32_t i = 0U; i < CMD_MAX_VARS; ++i) {
                if (g_State.Vars[i].InUse) {
                    out_puts(g_State.Vars[i].Name);
                    out_puts("=");
                    out_puts(g_State.Vars[i].Value);
                    out_puts("\r\n");
                }
            }
            return 0;
        }
        const char *expr = pl->RestAfterCmd;
        size_t eq = 0U;
        while (expr[eq] && expr[eq] != '=') eq++;
        if (expr[eq] == '=') {
            char vname[CMD_MAX_NAME];
            size_t k = 0U;
            while (k < eq && k + 1U < sizeof(vname)) { vname[k] = expr[k]; k++; }
            vname[k] = '\0';
            return cmd_env_set(&g_State, vname, expr + eq + 1U) ? 0 : 1;
        }
        return 1;
    }
    if (cmd_strieq(cmd, "PATH")) {
        if (pl->Argc == 1) {
            const char *p = cmd_env_get(&g_State, "PATH", (char *)0, 0U);
            out_puts("PATH=");
            out_puts(p ? p : "C:\\APEX");
            out_puts("\r\n");
            return 0;
        }
        return cmd_env_set(&g_State, "PATH", pl->RestAfterCmd) ? 0 : 1;
    }
    if (cmd_strieq(cmd, "CD") || cmd_strieq(cmd, "CHDIR")) {
        if (pl->Argc == 1) {
            out_puts("C:");
            out_puts(g_State.Cwd);
            out_puts("\r\n");
            return 0;
        }
        char np[CMD_MAX_PATH];
        cmd_resolve_path(g_State.Cwd, pl->Argv[1], np, sizeof(np));
        DWORD a = GetFileAttributesA(np);
        if (a != 0xFFFFFFFFU && (a & FILE_ATTRIBUTE_DIRECTORY)) {
            cmd_strcpy_lim(g_State.Cwd, sizeof(g_State.Cwd), np);
            return 0;
        }
        out_puts("The system cannot find the path specified.\r\n");
        return 1;
    }
    if (cmd_strieq(cmd, "MD") || cmd_strieq(cmd, "MKDIR")) {
        if (pl->Argc < 2) return 1;
        char np[CMD_MAX_PATH];
        cmd_resolve_path(g_State.Cwd, pl->Argv[1], np, sizeof(np));
        return CreateDirectoryA(np, (void *)0) ? 0 : 1;
    }
    if (cmd_strieq(cmd, "RD") || cmd_strieq(cmd, "RMDIR")) {
        if (pl->Argc < 2) return 1;
        char np[CMD_MAX_PATH];
        cmd_resolve_path(g_State.Cwd, pl->Argv[1], np, sizeof(np));
        return RemoveDirectoryA(np) ? 0 : 1;
    }
    if (cmd_strieq(cmd, "DEL") || cmd_strieq(cmd, "ERASE")) {
        if (pl->Argc < 2) return 1;
        char np[CMD_MAX_PATH];
        cmd_resolve_path(g_State.Cwd, pl->Argv[1], np, sizeof(np));
        return DeleteFileA(np) ? 0 : 1;
    }
    if (cmd_strieq(cmd, "COPY")) {
        if (pl->Argc < 3) return 1;
        char s1[CMD_MAX_PATH], s2[CMD_MAX_PATH];
        cmd_resolve_path(g_State.Cwd, pl->Argv[1], s1, sizeof(s1));
        cmd_resolve_path(g_State.Cwd, pl->Argv[2], s2, sizeof(s2));
        WCHAR w1[CMD_MAX_PATH], w2[CMD_MAX_PATH];
        a2w_lit(w1, CMD_MAX_PATH, s1);
        a2w_lit(w2, CMD_MAX_PATH, s2);
        if (CopyFileW(w1, w2, 0)) {
            out_puts("        1 file(s) copied.\r\n");
            return 0;
        }
        return 1;
    }
    if (cmd_strieq(cmd, "MOVE") || cmd_strieq(cmd, "REN") || cmd_strieq(cmd, "RENAME")) {
        if (pl->Argc < 3) return 1;
        char s1[CMD_MAX_PATH], s2[CMD_MAX_PATH];
        cmd_resolve_path(g_State.Cwd, pl->Argv[1], s1, sizeof(s1));
        cmd_resolve_path(g_State.Cwd, pl->Argv[2], s2, sizeof(s2));
        return MoveFileA(s1, s2) ? 0 : 1;
    }
    if (cmd_strieq(cmd, "TYPE")) {
        if (pl->Argc < 2) return 1;
        char np[CMD_MAX_PATH];
        cmd_resolve_path(g_State.Cwd, pl->Argv[1], np, sizeof(np));
        HANDLE hr = CreateFileA(np, GENERIC_READ, 0U, (void *)0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
        if (hr == INVALID_HANDLE_VALUE || hr == (HANDLE)0) {
            out_puts("The system cannot find the file specified.\r\n");
            return 1;
        }
        DWORD rd = 0U;
        if (ReadFile(hr, g_FileBuf, sizeof(g_FileBuf) - 1U, &rd, (void *)0)) {
            g_FileBuf[rd] = '\0';
            out_puts(g_FileBuf);
        }
        CloseHandle(hr);
        return 0;
    }
    if (cmd_strieq(cmd, "DIR")) {
        char base[CMD_MAX_PATH], pat[CMD_MAX_PATH + 4U];
        cmd_resolve_path(g_State.Cwd, (pl->Argc >= 2) ? pl->Argv[1] : ".", base, sizeof(base));
        size_t bl = cmd_strlen(base);
        cmd_strcpy_lim(pat, sizeof(pat), base);
        if (bl > 0U && pat[bl - 1U] != '\\') { pat[bl++] = '\\'; }
        pat[bl++] = '*'; pat[bl] = '\0';

        out_puts(" Directory of C:");
        out_puts(base);
        out_puts("\r\n");
        WIN32_FIND_DATAA fd;
        HANDLE hf = FindFirstFileA(pat, &fd);
        uint32_t cnt = 0U;
        if (hf != INVALID_HANDLE_VALUE && hf != (HANDLE)0) {
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    out_puts("  <DIR>          ");
                } else {
                    out_puts("                 ");
                }
                out_puts(fd.cFileName);
                out_puts("\r\n");
                cnt++;
            } while (FindNextFileA(hf, &fd));
            FindClose(hf);
        }
        out_puts("  "); out_u64(cnt); out_puts(" item(s)\r\n");
        return 0;
    }
    if (cmd_strieq(cmd, "GOTO")) {
        if (pl->Argc < 2 || !goto_label_out) return 1;
        const char *lbl = pl->Argv[1];
        if (lbl[0] == ':') lbl++;
        cmd_strcpy_lim(goto_label_out, goto_sz, lbl);
        return 0;
    }
    if (cmd_strieq(cmd, "IF")) {
        int idx = 1;
        int neg = 0;
        if (idx < pl->Argc && cmd_strieq(pl->Argv[idx], "NOT")) {
            neg = 1;
            idx++;
        }
        int cond = 0;
        if (idx + 1 < pl->Argc && cmd_strieq(pl->Argv[idx], "EXIST")) {
            char np[CMD_MAX_PATH];
            cmd_resolve_path(g_State.Cwd, pl->Argv[idx + 1], np, sizeof(np));
            cond = file_exists(np);
            idx += 2;
        } else if (idx < pl->Argc) {
            /* Parse lhs==rhs inside Argv[idx] */
            const char *eqp = pl->Argv[idx];
            size_t pos = 0U;
            while (eqp[pos] && !(eqp[pos] == '=' && eqp[pos + 1U] == '=')) pos++;
            if (eqp[pos] == '=' && eqp[pos + 1U] == '=') {
                char lhs[CMD_MAX_VAL];
                for (size_t j = 0U; j < pos && j + 1U < sizeof(lhs); ++j) lhs[j] = eqp[j];
                lhs[pos] = '\0';
                cond = cmd_strieq(lhs, eqp + pos + 2U);
                idx++;
            }
        }
        if (neg) cond = !cond;
        if (cond && idx < pl->Argc) {
            char sub[CMD_MAX_LINE];
            size_t o = 0U;
            for (int a = idx; a < pl->Argc; ++a) {
                if (a > idx && o + 1U < sizeof(sub)) sub[o++] = ' ';
                for (size_t k = 0U; pl->Argv[a][k] && o + 1U < sizeof(sub); ++k) {
                    sub[o++] = pl->Argv[a][k];
                }
            }
            sub[o] = '\0';
            return exec_line_str(sub, goto_label_out, goto_sz);
        }
        return 0;
    }
    if (cmd_strieq(cmd, "TASKLIST")) {
        APEX_PROC_ENTRY ents[32];
        uint32_t cnt = 0U;
        if (apex_syscall3(SYSCALL64_SYSMON_ENUM_PROCS, (uint64_t)(uintptr_t)ents, 32ULL, (uint64_t)(uintptr_t)&cnt) != 0ULL) {
            return 1;
        }
        out_puts("Image Name                   PID    Mem Usage\r\n");
        for (uint32_t i = 0U; i < cnt && i < 32U; ++i) {
            out_puts(ents[i].Name);
            out_puts("  PID="); out_u64(ents[i].Pid);
            out_puts("  WS="); out_u64(ents[i].WorkingSetKb); out_puts("K\r\n");
        }
        return 0;
    }
    if (cmd_strieq(cmd, "TASKKILL")) {
        uint32_t pid = 0xFFFFFFFFU;
        for (int a = 1; a + 1 < pl->Argc; ++a) {
            if (cmd_strieq(pl->Argv[a], "/PID")) pid = parse_u32(pl->Argv[a + 1]);
        }
        if (pid == 0xFFFFFFFFU) return 1;
        uint64_t st = apex_syscall3(SYSCALL64_SYSMON_TERMINATE, (uint64_t)pid, 0ULL, 0ULL);
        if ((uint32_t)st == STATUS_ACCESS_DENIED) {
            out_puts("ERROR: Access is denied (protected system PID).\r\n");
            return 5;
        }
        if (st == 0ULL) {
            out_puts("SUCCESS: Terminated PID "); out_u64(pid); out_puts("\r\n");
            return 0;
        }
        return 1;
    }
    if (cmd_strieq(cmd, "IPCONFIG")) {
        IP_ADAPTER_INFO info;
        uint32_t sz = (uint32_t)sizeof(info);
        if (GetAdaptersInfo(&info, &sz) == 0U) {
            out_puts("Apex OS IP Configuration\r\n");
            out_puts("   IPv4 Address. . . . : "); out_puts(info.IpAddressList.IpAddress); out_puts("\r\n");
            out_puts("   Subnet Mask . . . . : "); out_puts(info.IpAddressList.IpMask); out_puts("\r\n");
            out_puts("   Default Gateway . . : "); out_puts(info.GatewayList.IpAddress); out_puts("\r\n");
            return 0;
        }
        return 1;
    }
    if (cmd_strieq(cmd, "APEXCTL")) {
        if (pl->Argc >= 2 && cmd_strieq(pl->Argv[1], "SYSMON")) {
            APEX_SYSMON_SNAPSHOT snap;
            if (apex_syscall3(SYSCALL64_SYSMON_SNAPSHOT, (uint64_t)(uintptr_t)&snap, 0ULL, 0ULL) == 0ULL) {
                out_puts("[APEXCTL] procs="); out_u64(snap.ProcessCount);
                out_puts(" pfn="); out_u64(snap.ActivePfnPages);
                out_puts(" pool_used="); out_u64(snap.PoolUsedBytes); out_puts("\r\n");
                return 0;
            }
            return 1;
        }
        if (pl->Argc >= 2 && cmd_strieq(pl->Argv[1], "CSPRNG")) {
            APEX_CSPRNG_INFO ci;
            if (apex_syscall3(SYSCALL64_CSPRNG_INFO, (uint64_t)(uintptr_t)&ci, 0ULL, 0ULL) == 0ULL) {
                out_puts("[APEXCTL] csprng_init="); out_u64(ci.Initialized);
                out_puts(" bytes="); out_u64(ci.BytesGenerated); out_puts("\r\n");
                return 0;
            }
            return 1;
        }
        if (pl->Argc >= 4 && cmd_strieq(pl->Argv[1], "DISPLAY")) {
            uint32_t w = parse_u32(pl->Argv[2]);
            uint32_t h = parse_u32(pl->Argv[3]);
            return (apex_syscall3(SYSCALL64_DISP_SET_MODE, (uint64_t)w, (uint64_t)h, 0ULL) == 0ULL) ? 0 : 1;
        }
        return 1;
    }

    out_puts("'"); out_puts(cmd); out_puts("' is not recognized as an internal or external command.\r\n");
    return 1;
}

static int run_batch_file(const char *path) {
    HANDLE hr = CreateFileA(path, GENERIC_READ, 0U, (void *)0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
    if (hr == INVALID_HANDLE_VALUE || hr == (HANDLE)0) return -1;
    DWORD rd = 0U;
    BOOL ok = ReadFile(hr, g_BatBuf, sizeof(g_BatBuf) - 1U, &rd, (void *)0);
    CloseHandle(hr);
    if (!ok || rd == 0U) return -1;
    g_BatBuf[rd] = '\0';

    /* Split lines */
    const char *lines[128];
    uint32_t lcnt = 0U;
    char *p = g_BatBuf;
    while (*p && lcnt < 128U) {
        lines[lcnt++] = p;
        while (*p && *p != '\n') {
            if (*p == '\r') *p = '\0';
            p++;
        }
        if (*p == '\n') { *p = '\0'; p++; }
    }

    uint32_t pc = 0U;
    uint32_t steps = 0U;
    while (pc < lcnt && !g_ShouldExit && steps < 512U) {
        steps++;
        char goto_lbl[CMD_MAX_NAME];
        goto_lbl[0] = '\0';
        (void)exec_line_str(lines[pc], goto_lbl, sizeof(goto_lbl));
        if (goto_lbl[0]) {
            int found = 0;
            for (uint32_t j = 0U; j < lcnt; ++j) {
                CMD_PARSED_LINE lp;
                cmd_parse_line(lines[j], &lp);
                if (lp.IsLabel && cmd_strieq(lp.Label, goto_lbl)) {
                    pc = j + 1U;
                    found = 1;
                    break;
                }
            }
            if (!found) break;
        } else {
            pc++;
        }
    }
    return g_State.LastErrorLevel;
}

void mainCRTStartup(void) {
    g_StdOut = GetStdHandle(STD_OUTPUT_HANDLE);
    g_StdIn  = GetStdHandle(STD_INPUT_HANDLE);
    cmd_state_init(&g_State);
    cmd_env_set(&g_State, "PATH", "C:\\APEX;C:\\APEX\\BROWSER");
    cmd_env_set(&g_State, "OS", "Apex_NT");

    /* If \APEX\M58TEST.BAT exists, execute it directly for automated/scripted runs */
    if (file_exists("\\APEX\\M58TEST.BAT")) {
        int rc = run_batch_file("\\APEX\\M58TEST.BAT");
        ExitProcess((DWORD)(rc < 0 ? 1 : rc));
    }

    out_puts("Apex OS [Version 0.5.1-preview]\r\nType HELP for commands or EXIT to quit.\r\n\r\n");
    while (!g_ShouldExit) {
        out_puts("C:"); out_puts(g_State.Cwd); out_puts(">");
        char line[CMD_MAX_LINE];
        DWORD rd = 0U;
        if (!ReadFile(g_StdIn, line, sizeof(line) - 1U, &rd, (void *)0) || rd == 0U) break;
        line[rd] = '\0';
        (void)exec_line_str(line, (char *)0, 0U);
    }
    ExitProcess((DWORD)(g_State.LastErrorLevel < 0 ? 1 : g_State.LastErrorLevel));
}
