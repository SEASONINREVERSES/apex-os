/* ============================================================================
 * Apex OS Milestone 55 — APEXEXP.EXE (Source-Informed Win32 File Explorer)
 *
 * Exercises writable VFAT LFN creation/enumeration, file I/O, SHELL32.DLL
 * (SHFileOperationW, SHGetFolderPathW, CommandLineToArgvW, ShellExecuteExW),
 * and USER32.DLL Clipboard path copy/paste verification.
 * ============================================================================ */
#include <stdint.h>

#define STD_OUTPUT_HANDLE       ((uint32_t)-11)
#define INVALID_HANDLE_VALUE    ((void *)(intptr_t)-1)
#define GENERIC_READ            0x80000000U
#define GENERIC_WRITE           0x40000000U
#define CREATE_ALWAYS           2U
#define OPEN_EXISTING           3U
#define FILE_ATTRIBUTE_NORMAL   0x00000080U
#define CF_TEXT                 1U
#define CF_UNICODETEXT          13U
#define GMEM_MOVEABLE           0x0002U
#define CSIDL_PERSONAL          0x0005
#define FO_MOVE                 0x0001U
#define FO_COPY                 0x0002U
#define FO_DELETE               0x0003U

typedef void     *HANDLE;
typedef void     *HWND;
typedef void     *HINSTANCE;
typedef void     *HKEY;
typedef int       BOOL;
typedef uint32_t  DWORD;
typedef int32_t   HRESULT;
typedef uint16_t  WCHAR;
typedef WCHAR    *LPWSTR;
typedef const WCHAR *LPCWSTR;
typedef const char  *LPCSTR;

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

typedef struct _SHFILEOPSTRUCTW {
    HWND      hwnd;
    uint32_t  wFunc;
    LPCWSTR   pFrom;
    LPCWSTR   pTo;
    uint16_t  fFlags;
    BOOL      fAnyOperationsAborted;
    void     *hNameMappings;
    LPCWSTR   lpszProgressTitle;
} SHFILEOPSTRUCTW;

/* KERNEL32.DLL imports */
__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL   __stdcall WriteFile(HANDLE hFile, const void *lpBuffer, DWORD nBytes, DWORD *lpWritten, void *lpOverlapped);
__declspec(dllimport) BOOL   __stdcall ReadFile(HANDLE hFile, void *lpBuffer, DWORD nBytes, DWORD *lpRead, void *lpOverlapped);
__declspec(dllimport) HANDLE __stdcall CreateFileA(LPCSTR lpFileName, DWORD dwAccess, DWORD dwShare, void *lpSec, DWORD dwDisp, DWORD dwFlags, HANDLE hTmpl);
__declspec(dllimport) BOOL   __stdcall CloseHandle(HANDLE hObject);
__declspec(dllimport) BOOL   __stdcall CreateDirectoryA(LPCSTR lpPathName, void *lpSec);
__declspec(dllimport) BOOL   __stdcall RemoveDirectoryA(LPCSTR lpPathName);
__declspec(dllimport) BOOL   __stdcall MoveFileA(LPCSTR lpOld, LPCSTR lpNew);
__declspec(dllimport) BOOL   __stdcall DeleteFileA(LPCSTR lpFileName);
__declspec(dllimport) HANDLE __stdcall FindFirstFileA(LPCSTR lpFileName, WIN32_FIND_DATAA *lpFindFileData);
__declspec(dllimport) BOOL   __stdcall FindNextFileA(HANDLE hFindFile, WIN32_FIND_DATAA *lpFindFileData);
__declspec(dllimport) BOOL   __stdcall FindClose(HANDLE hFindFile);
__declspec(dllimport) HANDLE __stdcall GlobalAlloc(DWORD uFlags, uint64_t dwBytes);
__declspec(dllimport) void  *__stdcall GlobalLock(HANDLE hMem);
__declspec(dllimport) BOOL   __stdcall GlobalUnlock(HANDLE hMem);
__declspec(dllimport) HANDLE __stdcall LocalFree(HANDLE hMem);
__declspec(dllimport) void   __stdcall ExitProcess(DWORD uExitCode);

/* USER32.DLL imports */
__declspec(dllimport) BOOL   __stdcall OpenClipboard(HWND hWndNewOwner);
__declspec(dllimport) BOOL   __stdcall CloseClipboard(void);
__declspec(dllimport) BOOL   __stdcall EmptyClipboard(void);
__declspec(dllimport) HANDLE __stdcall SetClipboardData(DWORD uFormat, HANDLE hMem);
__declspec(dllimport) HANDLE __stdcall GetClipboardData(DWORD uFormat);

/* SHELL32.DLL imports */
__declspec(dllimport) BOOL     __stdcall ShellExecuteExW(SHELLEXECUTEINFOW *pExecInfo);
__declspec(dllimport) HRESULT  __stdcall SHGetFolderPathW(HWND hwnd, int32_t csidl, HANDLE hToken, DWORD dwFlags, LPWSTR pszPath);
__declspec(dllimport) LPWSTR * __stdcall CommandLineToArgvW(LPCWSTR lpCmdLine, int32_t *pNumArgs);
__declspec(dllimport) int32_t  __stdcall SHFileOperationW(SHFILEOPSTRUCTW *lpFileOp);

static HANDLE g_Out;

static void puts_raw(const char *s) {
    DWORD len = 0U, wr = 0U;
    while (s[len]) len++;
    WriteFile(g_Out, s, len, &wr, (void *)0);
}

static void put_dec(uint32_t v) {
    char buf[16], rev[16];
    int i = 0;
    if (v == 0U) { puts_raw("0"); return; }
    while (v > 0U && i < 15) {
        buf[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    for (int j = 0; j < i; ++j) rev[j] = buf[i - 1 - j];
    rev[i] = '\0';
    puts_raw(rev);
}

static int str_eq_a(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return *a == *b;
}

static void a2w_lit(WCHAR *dst, const char *src) {
    while (*src) {
        *dst++ = (WCHAR)(uint8_t)(*src++);
    }
    *dst = 0U;
}

void mainCRTStartup(void) {
    g_Out = GetStdHandle(STD_OUTPUT_HANDLE);

    const char *dir_path   = "\\APEX\\M55_Explorer_Dir";
    const char *file_orig  = "\\APEX\\M55_Explorer_Dir\\Long_File_Name_Report.txt";
    const char *file_copy  = "\\APEX\\M55_Explorer_Dir\\Copied_Long_Report.txt";
    const char *file_moved = "\\APEX\\M55_Explorer_Dir\\Renamed_Long_Report.txt";
    const char *payload    = "Apex OS M55 File Explorer LFN Verification Payload\n";

    int lfn_ok = 0, copy_ok = 0, move_ok = 0, clip_ok = 0, shfolder_ok = 0, shellexec_ok = 0;
    uint32_t enum_count = 0U;
    int32_t argc_w = 0;

    /* 1. Create LFN directory and write/read-back LFN file */
    (void)CreateDirectoryA(dir_path, (void *)0);
    HANDLE hf = CreateFileA(file_orig, GENERIC_WRITE, 0U, (void *)0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
    if (hf != INVALID_HANDLE_VALUE && hf != (HANDLE)0) {
        DWORD plen = 0U, wr = 0U;
        while (payload[plen]) plen++;
        BOOL wok = WriteFile(hf, payload, plen, &wr, (void *)0);
        CloseHandle(hf);
        if (wok && wr == plen) {
            HANDLE hr = CreateFileA(file_orig, GENERIC_READ, 0U, (void *)0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
            if (hr != INVALID_HANDLE_VALUE && hr != (HANDLE)0) {
                char rbuf[128];
                DWORD rd = 0U;
                if (ReadFile(hr, rbuf, sizeof(rbuf) - 1U, &rd, (void *)0) && rd == plen) {
                    rbuf[rd] = '\0';
                    if (str_eq_a(rbuf, payload)) lfn_ok = 1;
                }
                CloseHandle(hr);
            }
        }
    }

    /* 2. Enumerate LFN directory */
    WIN32_FIND_DATAA fd;
    HANDLE hfind = FindFirstFileA("\\APEX\\M55_Explorer_Dir\\*", &fd);
    if (hfind != INVALID_HANDLE_VALUE && hfind != (HANDLE)0) {
        do {
            enum_count++;
        } while (FindNextFileA(hfind, &fd));
        FindClose(hfind);
    }

    /* 3. SHELL32 SHFileOperationW (FO_COPY) */
    WCHAR wfrom[128], wto[128];
    a2w_lit(wfrom, file_orig);
    a2w_lit(wto, file_copy);
    SHFILEOPSTRUCTW fop;
    fop.hwnd = (HWND)0;
    fop.wFunc = FO_COPY;
    fop.pFrom = wfrom;
    fop.pTo = wto;
    fop.fFlags = 0U;
    fop.fAnyOperationsAborted = 0;
    fop.hNameMappings = (void *)0;
    fop.lpszProgressTitle = (LPCWSTR)0;
    if (SHFileOperationW(&fop) == 0) {
        copy_ok = 1;
    }

    /* 4. Move/Rename copied file */
    if (copy_ok && MoveFileA(file_copy, file_moved)) {
        move_ok = 1;
    }

    /* 5. Copy path to Win32 Clipboard & verify UTF-16 round-trip */
    if (OpenClipboard((HWND)0)) {
        if (EmptyClipboard()) {
            DWORD n = 0U;
            while (file_moved[n]) n++;
            HANDLE hmem = GlobalAlloc(GMEM_MOVEABLE, (uint64_t)(n + 1U));
            if (hmem) {
                char *dst = (char *)GlobalLock(hmem);
                for (DWORD i = 0U; i <= n; ++i) dst[i] = file_moved[i];
                GlobalUnlock(hmem);
                if (SetClipboardData(CF_TEXT, hmem) != (HANDLE)0) {
                    HANDLE hu = GetClipboardData(CF_UNICODETEXT);
                    if (hu) {
                        const WCHAR *wp = (const WCHAR *)GlobalLock(hu);
                        int match = 1;
                        for (DWORD i = 0U; i <= n; ++i) {
                            if (wp[i] != (WCHAR)(uint8_t)file_moved[i]) {
                                match = 0;
                                break;
                            }
                        }
                        GlobalUnlock(hu);
                        if (match) clip_ok = 1;
                    }
                }
            }
        }
        CloseClipboard();
    }

    /* 6. SHELL32 SHGetFolderPathW + CommandLineToArgvW + ShellExecuteExW */
    WCHAR folder_w[260];
    if (SHGetFolderPathW((HWND)0, CSIDL_PERSONAL, (HANDLE)0, 0U, folder_w) == 0 && folder_w[0] == (WCHAR)'\\') {
        shfolder_ok = 1;
    }

    WCHAR cmd_w[128];
    a2w_lit(cmd_w, "APEXEXP.EXE \"\\APEX\\M55_Explorer_Dir\" --verify");
    LPWSTR *argv_w = CommandLineToArgvW(cmd_w, &argc_w);
    if (argv_w) {
        LocalFree((HANDLE)argv_w);
    }

    WCHAR verb_w[16], target_w[64];
    a2w_lit(verb_w, "open");
    a2w_lit(target_w, "\\APEX\\APEXTMGR.EXE");
    SHELLEXECUTEINFOW sei;
    for (uint32_t i = 0U; i < sizeof(sei); ++i) ((uint8_t *)&sei)[i] = 0U;
    sei.cbSize = (DWORD)sizeof(sei);
    sei.lpVerb = verb_w;
    sei.lpFile = target_w;
    sei.nShow  = 1;
    if (ShellExecuteExW(&sei)) {
        shellexec_ok = 1;
    }

    /* 7. Clean up temporary LFN workspace so disk stays spotless for fsck.fat */
    (void)DeleteFileA(file_moved);
    (void)DeleteFileA(file_copy);
    (void)DeleteFileA(file_orig);
    (void)RemoveDirectoryA(dir_path);

    int all_ok = (lfn_ok && enum_count >= 1U && copy_ok && move_ok &&
                  clip_ok && shfolder_ok && argc_w == 3 && shellexec_ok);

    puts_raw(all_ok ? "[M55_EXPLORER] PASS " : "[M55_EXPLORER] FAIL ");
    puts_raw("lfn="); put_dec((uint32_t)lfn_ok);
    puts_raw(" enum="); put_dec(enum_count);
    puts_raw(" copy="); put_dec((uint32_t)copy_ok);
    puts_raw(" move="); put_dec((uint32_t)move_ok);
    puts_raw(" clip="); put_dec((uint32_t)clip_ok);
    puts_raw(" shfolder="); put_dec((uint32_t)shfolder_ok);
    puts_raw(" argv="); put_dec((uint32_t)argc_w);
    puts_raw(" shellexec="); put_dec((uint32_t)shellexec_ok);
    puts_raw("\r\n");

    ExitProcess(all_ok ? 0U : 1U);
}
