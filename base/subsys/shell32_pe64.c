/* ============================================================================
 * Apex OS Milestone 55 — Ring 3 SHELL32.DLL (PE32+ AMD64)
 * Source-informed implementation (ReactOS / Wine shell32) providing:
 *   ShellExecuteW, ShellExecuteA, ShellExecuteExW, ShellExecuteExA,
 *   SHGetFolderPathW, SHGetFolderPathA, CommandLineToArgvW, SHFileOperationW
 * ============================================================================ */
#include <stdint.h>

typedef int32_t  BOOL;
typedef int32_t  HRESULT;
typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef uint16_t WCHAR;
typedef void    *HANDLE;
typedef void    *HWND;
typedef void    *HINSTANCE;
typedef void    *HKEY;
typedef const char  *LPCSTR;
typedef char        *LPSTR;
typedef const WCHAR *LPCWSTR;
typedef WCHAR       *LPWSTR;

#define TRUE   1
#define FALSE  0
#define S_OK   ((HRESULT)0)
#define E_INVALIDARG ((HRESULT)0x80070057L)

#define SYSCALL64_SHELL_EXEC 0x2023ULL

/* CSIDL constants */
#define CSIDL_DESKTOP         0x0000
#define CSIDL_PERSONAL        0x0005
#define CSIDL_APPDATA         0x001A
#define CSIDL_WINDOWS         0x0024
#define CSIDL_SYSTEM          0x0025
#define CSIDL_PROGRAM_FILES   0x0026
#define CSIDL_PROFILE         0x0028

/* SHFileOperationW operations */
#define FO_MOVE   0x0001
#define FO_COPY   0x0002
#define FO_DELETE 0x0003
#define FO_RENAME 0x0004

typedef struct _SHELLEXECUTEINFOW {
    DWORD     cbSize;
    DWORD     fMask;
    HWND      hwnd;
    LPCWSTR   lpVerb;
    LPCWSTR   lpFile;
    LPCWSTR   lpParameters;
    LPCWSTR   lpDirectory;
    int32_t   nShow;
    HINSTANCE hInstApp;
    void     *lpIDList;
    LPCWSTR   lpClass;
    HKEY      hkeyClass;
    DWORD     dwHotKey;
    HANDLE    hIconOrMonitor;
    HANDLE    hProcess;
} SHELLEXECUTEINFOW;

typedef struct _SHELLEXECUTEINFOA {
    DWORD     cbSize;
    DWORD     fMask;
    HWND      hwnd;
    LPCSTR    lpVerb;
    LPCSTR    lpFile;
    LPCSTR    lpParameters;
    LPCSTR    lpDirectory;
    int32_t   nShow;
    HINSTANCE hInstApp;
    void     *lpIDList;
    LPCSTR    lpClass;
    HKEY      hkeyClass;
    DWORD     dwHotKey;
    HANDLE    hIconOrMonitor;
    HANDLE    hProcess;
} SHELLEXECUTEINFOA;

typedef struct _SHFILEOPSTRUCTW {
    HWND    hwnd;
    DWORD   wFunc;
    LPCWSTR pFrom;
    LPCWSTR pTo;
    WORD    fFlags;
    BOOL    fAnyOperationsAborted;
    void   *hNameMappings;
    LPCWSTR lpszProgressTitle;
} SHFILEOPSTRUCTW;

__declspec(dllimport) void *__stdcall LocalAlloc(DWORD uFlags, uint64_t uBytes);
__declspec(dllimport) BOOL  __stdcall DeleteFileA(LPCSTR lpFileName);
__declspec(dllimport) BOOL  __stdcall MoveFileA(LPCSTR lpExistingFileName, LPCSTR lpNewFileName);
__declspec(dllimport) BOOL  __stdcall CopyFileW(LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName, BOOL bFailIfExists);

static int64_t apex_syscall3(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3) {
    int64_t ret;
    __asm__ __volatile__ (
        "movq %1, %%rax\n\t"
        "movq %2, %%rdi\n\t"
        "movq %3, %%rsi\n\t"
        "movq %4, %%rdx\n\t"
        "syscall\n\t"
        "movq %%rax, %0\n\t"
        : "=r"(ret)
        : "r"(num), "r"(a1), "r"(a2), "r"(a3)
        : "rax", "rdi", "rsi", "rdx", "rcx", "r11", "memory"
    );
    return ret;
}

static uint32_t w2a_copy(char *dst, uint32_t cap, LPCWSTR src) {
    uint32_t n = 0U;
    if (!dst || cap == 0U) return 0U;
    if (src) {
        while (src[n] && n + 1U < cap) {
            WCHAR wc = src[n];
            dst[n] = (wc < 128U) ? (char)wc : '?';
            n++;
        }
    }
    dst[n] = '\0';
    return n;
}

static uint32_t a2w_copy(WCHAR *dst, uint32_t cap, const char *src) {
    uint32_t n = 0U;
    if (!dst || cap == 0U) return 0U;
    if (src) {
        while (src[n] && n + 1U < cap) {
            dst[n] = (WCHAR)(uint8_t)src[n];
            n++;
        }
    }
    dst[n] = 0U;
    return n;
}

static uint32_t a_len(LPCSTR s) {
    uint32_t n = 0U;
    if (!s) return 0U;
    while (s[n]) n++;
    return n;
}

__declspec(dllexport) BOOL __stdcall ShellExecuteExA(SHELLEXECUTEINFOA *pExecInfo) {
    if (!pExecInfo || !pExecInfo->lpFile || !pExecInfo->lpFile[0]) return FALSE;
    uint32_t len = a_len(pExecInfo->lpFile);
    uint32_t exit_code = 0U;
    int64_t st = apex_syscall3(SYSCALL64_SHELL_EXEC,
                               (uint64_t)(uintptr_t)pExecInfo->lpFile,
                               (uint64_t)len,
                               (uint64_t)(uintptr_t)&exit_code);
    if (st >= 0) {
        pExecInfo->hInstApp = (HINSTANCE)(uintptr_t)42U;
        pExecInfo->hProcess = (HANDLE)(uintptr_t)0x5501U;
        return TRUE;
    }
    pExecInfo->hInstApp = (HINSTANCE)(uintptr_t)2U; /* SE_ERR_FNF */
    return FALSE;
}

__declspec(dllexport) BOOL __stdcall ShellExecuteExW(SHELLEXECUTEINFOW *pExecInfo) {
    if (!pExecInfo || !pExecInfo->lpFile || !pExecInfo->lpFile[0]) return FALSE;
    char path_a[260];
    uint32_t len = w2a_copy(path_a, sizeof(path_a), pExecInfo->lpFile);
    uint32_t exit_code = 0U;
    int64_t st = apex_syscall3(SYSCALL64_SHELL_EXEC,
                               (uint64_t)(uintptr_t)path_a,
                               (uint64_t)len,
                               (uint64_t)(uintptr_t)&exit_code);
    if (st >= 0) {
        pExecInfo->hInstApp = (HINSTANCE)(uintptr_t)42U;
        pExecInfo->hProcess = (HANDLE)(uintptr_t)0x5501U;
        return TRUE;
    }
    pExecInfo->hInstApp = (HINSTANCE)(uintptr_t)2U;
    return FALSE;
}

__declspec(dllexport) HINSTANCE __stdcall ShellExecuteA(
    HWND hwnd, LPCSTR lpOperation, LPCSTR lpFile, LPCSTR lpParameters, LPCSTR lpDirectory, int32_t nShowCmd) {
    SHELLEXECUTEINFOA sei;
    uint8_t *z = (uint8_t *)&sei;
    for (uint32_t i = 0U; i < sizeof(sei); ++i) z[i] = 0U;
    sei.cbSize       = sizeof(sei);
    sei.hwnd         = hwnd;
    sei.lpVerb       = lpOperation;
    sei.lpFile       = lpFile;
    sei.lpParameters = lpParameters;
    sei.lpDirectory  = lpDirectory;
    sei.nShow        = nShowCmd;
    (void)ShellExecuteExA(&sei);
    return sei.hInstApp;
}

__declspec(dllexport) HINSTANCE __stdcall ShellExecuteW(
    HWND hwnd, LPCWSTR lpOperation, LPCWSTR lpFile, LPCWSTR lpParameters, LPCWSTR lpDirectory, int32_t nShowCmd) {
    SHELLEXECUTEINFOW sei;
    uint8_t *z = (uint8_t *)&sei;
    for (uint32_t i = 0U; i < sizeof(sei); ++i) z[i] = 0U;
    sei.cbSize       = sizeof(sei);
    sei.hwnd         = hwnd;
    sei.lpVerb       = lpOperation;
    sei.lpFile       = lpFile;
    sei.lpParameters = lpParameters;
    sei.lpDirectory  = lpDirectory;
    sei.nShow        = nShowCmd;
    (void)ShellExecuteExW(&sei);
    return sei.hInstApp;
}

static const char *csidl_to_path(int32_t csidl) {
    switch (csidl & 0x00FF) {
        case CSIDL_DESKTOP:       return "C:\\APEX\\DESKTOP";
        case CSIDL_PERSONAL:      return "C:\\APEX\\DOCS";
        case CSIDL_APPDATA:       return "C:\\APEX\\APPDATA";
        case CSIDL_WINDOWS:       return "C:\\APEX";
        case CSIDL_SYSTEM:        return "C:\\APEX";
        case CSIDL_PROGRAM_FILES: return "C:\\APEX\\APPS";
        case CSIDL_PROFILE:       return "C:\\APEX";
        default:                  return "C:\\APEX";
    }
}

__declspec(dllexport) HRESULT __stdcall SHGetFolderPathA(
    HWND hwnd, int32_t csidl, HANDLE hToken, DWORD dwFlags, LPSTR pszPath) {
    (void)hwnd; (void)hToken; (void)dwFlags;
    if (!pszPath) return E_INVALIDARG;
    const char *p = csidl_to_path(csidl);
    uint32_t i = 0U;
    while (p[i] && i < 259U) { pszPath[i] = p[i]; i++; }
    pszPath[i] = '\0';
    return S_OK;
}

__declspec(dllexport) HRESULT __stdcall SHGetFolderPathW(
    HWND hwnd, int32_t csidl, HANDLE hToken, DWORD dwFlags, LPWSTR pszPath) {
    (void)hwnd; (void)hToken; (void)dwFlags;
    if (!pszPath) return E_INVALIDARG;
    (void)a2w_copy(pszPath, 260U, csidl_to_path(csidl));
    return S_OK;
}

__declspec(dllexport) LPWSTR * __stdcall CommandLineToArgvW(LPCWSTR lpCmdLine, int32_t *pNumArgs) {
    if (!pNumArgs) return (LPWSTR *)0;
    *pNumArgs = 0;
    if (!lpCmdLine || !lpCmdLine[0]) return (LPWSTR *)0;

    uint32_t slen = 0U;
    while (lpCmdLine[slen]) slen++;

    /* Pass 1: count args */
    int32_t argc = 0;
    uint32_t i = 0U;
    while (i < slen) {
        while (i < slen && (lpCmdLine[i] == ' ' || lpCmdLine[i] == '\t')) i++;
        if (i >= slen) break;
        argc++;
        BOOL in_q = FALSE;
        while (i < slen) {
            if (lpCmdLine[i] == '"') { in_q = !in_q; i++; continue; }
            if (!in_q && (lpCmdLine[i] == ' ' || lpCmdLine[i] == '\t')) break;
            i++;
        }
    }

    uint64_t ptr_bytes = (uint64_t)(argc + 1) * sizeof(LPWSTR);
    uint64_t str_bytes = (uint64_t)(slen + (uint32_t)argc + 2U) * sizeof(WCHAR);
    uint8_t *blk = (uint8_t *)LocalAlloc(0x0040U, ptr_bytes + str_bytes);
    if (!blk) return (LPWSTR *)0;

    LPWSTR *argv = (LPWSTR *)blk;
    WCHAR  *out  = (WCHAR *)(blk + ptr_bytes);

    int32_t a = 0;
    i = 0U;
    while (i < slen && a < argc) {
        while (i < slen && (lpCmdLine[i] == ' ' || lpCmdLine[i] == '\t')) i++;
        if (i >= slen) break;
        argv[a++] = out;
        BOOL in_q = FALSE;
        while (i < slen) {
            if (lpCmdLine[i] == '"') { in_q = !in_q; i++; continue; }
            if (!in_q && (lpCmdLine[i] == ' ' || lpCmdLine[i] == '\t')) break;
            *out++ = lpCmdLine[i++];
        }
        *out++ = 0U;
    }
    argv[a] = (LPWSTR)0;
    *pNumArgs = a;
    return argv;
}

__declspec(dllexport) int32_t __stdcall SHFileOperationW(SHFILEOPSTRUCTW *lpFileOp) {
    if (!lpFileOp || !lpFileOp->pFrom) return 87; /* ERROR_INVALID_PARAMETER */
    char from_a[260], to_a[260];
    (void)w2a_copy(from_a, sizeof(from_a), lpFileOp->pFrom);
    (void)w2a_copy(to_a, sizeof(to_a), lpFileOp->pTo);
    lpFileOp->fAnyOperationsAborted = FALSE;

    switch (lpFileOp->wFunc) {
        case FO_DELETE:
            return DeleteFileA(from_a) ? 0 : 2;
        case FO_MOVE:
        case FO_RENAME:
            return MoveFileA(from_a, to_a) ? 0 : 2;
        case FO_COPY:
            return (lpFileOp->pTo && CopyFileW(lpFileOp->pFrom, lpFileOp->pTo, FALSE)) ? 0 : 2;
        default:
            return 87;
    }
}

static int32_t sh32_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    uint64_t ret;
    __asm__ __volatile__ ("syscall"
        : "=a"(ret), "+r"(r10), "+r"(rdx), "+r"(r8), "+r"(r9)
        : "a"(ord) : "rcx", "r11", "memory");
    return (int32_t)ret;
}

typedef struct _SH32_RECT { int32_t left, top, right, bottom; } SH32_RECT;
typedef struct _SH32_APPBARDATA {
    DWORD     cbSize;
    HWND      hWnd;
    uint32_t  uCallbackMessage;
    uint32_t  uEdge;
    SH32_RECT rc;
    int64_t   lParam;
} SH32_APPBARDATA;

__declspec(dllexport) uint64_t __stdcall SHAppBarMessage(DWORD dwMessage, SH32_APPBARDATA *pData) {
    if (!pData) return 0ULL;
    if (dwMessage == 0U /* ABM_NEW */ || dwMessage == 1U /* ABM_REMOVE */) {
        return 1ULL;
    }
    if (dwMessage == 2U /* ABM_QUERYPOS */ || dwMessage == 3U /* ABM_SETPOS */) {
        SH32_RECT wa = { 0, 0, 800, 600 };
        (void)sh32_syscall4(0x2064ULL, 0ULL, (uint64_t)(uintptr_t)&wa, 0ULL, 0ULL);
        if (dwMessage == 3U && pData->uEdge == 3U /* ABE_BOTTOM */ && pData->rc.top > 0) {
            wa.bottom = pData->rc.top;
            (void)sh32_syscall4(0x2064ULL, 1ULL, (uint64_t)(uintptr_t)&wa, 1ULL, 0ULL);
        }
        return 1ULL;
    }
    return 1ULL;
}

__declspec(dllexport) BOOL __stdcall SHGetSpecialFolderPathA(HWND hwnd, char *pszPath, int csidl, BOOL fCreate) {
    (void)fCreate;
    return (SHGetFolderPathA(hwnd, csidl, (void *)0, 0U, pszPath) == 0) ? TRUE : FALSE;
}

BOOL __stdcall DllMain(HINSTANCE hinst, DWORD reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return TRUE;
}
