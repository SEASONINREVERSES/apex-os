/*
 * Apex OS M49 — SHELL32.DLL (14 Qt 5.15 exports)
 * Real Win32 CommandLineToArgvW (LocalAlloc-backed for LocalFree compatibility);
 * honest failure codes for unavailable Windows Explorer shell services.
 */
#include "tier2_common.h"

APEX_TIER2_DLLMAIN()

APEX_DLLEXPORT LPWSTR *APEX_WINAPI CommandLineToArgvW(LPCWSTR lpCmdLine, INT *pNumArgs) {
    if (!pNumArgs) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (!lpCmdLine || lpCmdLine[0] == 0) {
        /* Return single empty argv[0] if empty string */
        size_t alloc_sz = sizeof(LPWSTR) * 2 + sizeof(WCHAR);
        BYTE *buf = (BYTE *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, alloc_sz);
        if (!buf) {
            *pNumArgs = 0;
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return NULL;
        }
        LPWSTR *argv = (LPWSTR *)buf;
        argv[0] = (LPWSTR)(buf + sizeof(LPWSTR) * 2);
        argv[1] = NULL;
        *pNumArgs = 1;
        return argv;
    }

    /* Two-pass Win32 CommandLineToArgvW parser */
    INT argc = 0;
    size_t total_chars = 0;
    for (int pass = 0; pass < 2; ++pass) {
        static LPWSTR *argv_out;
        static WCHAR *str_out;
        if (pass == 1) {
            size_t ptr_bytes = (size_t)(argc + 1) * sizeof(LPWSTR);
            size_t str_bytes = (total_chars + (size_t)argc + 1) * sizeof(WCHAR);
            BYTE *buf = (BYTE *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, ptr_bytes + str_bytes);
            if (!buf) {
                *pNumArgs = 0;
                SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                return NULL;
            }
            argv_out = (LPWSTR *)buf;
            str_out = (WCHAR *)(buf + ptr_bytes);
        }

        LPCWSTR p = lpCmdLine;
        INT idx = 0;
        size_t chars = 0;

        /* argv[0]: special Win32 rule (quotes toggle, no backslash escaping) */
        if (*p) {
            BOOL in_quote = FALSE;
            if (pass == 1) argv_out[idx] = str_out;
            while (*p) {
                if (*p == '"') {
                    in_quote = !in_quote;
                    p++;
                } else if (!in_quote && (*p == ' ' || *p == '\t')) {
                    break;
                } else {
                    if (pass == 1) *str_out++ = *p;
                    chars++;
                    p++;
                }
            }
            if (pass == 1) *str_out++ = 0;
            idx++;
        }

        /* Remaining args: standard Win32 backslash + quote rules */
        while (*p) {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
            if (pass == 1) argv_out[idx] = str_out;
            BOOL in_quote = FALSE;
            while (*p) {
                if (!in_quote && (*p == ' ' || *p == '\t')) break;
                if (*p == '\\') {
                    size_t bs = 0;
                    while (*p == '\\') { bs++; p++; }
                    if (*p == '"') {
                        for (size_t k = 0; k < bs / 2; ++k) {
                            if (pass == 1) *str_out++ = '\\';
                            chars++;
                        }
                        if (bs & 1) {
                            if (pass == 1) *str_out++ = '"';
                            chars++;
                            p++;
                        } else {
                            in_quote = !in_quote;
                            p++;
                        }
                    } else {
                        for (size_t k = 0; k < bs; ++k) {
                            if (pass == 1) *str_out++ = '\\';
                            chars++;
                        }
                    }
                } else if (*p == '"') {
                    if (in_quote && p[1] == '"') {
                        if (pass == 1) *str_out++ = '"';
                        chars++;
                        p += 2;
                    } else {
                        in_quote = !in_quote;
                        p++;
                    }
                } else {
                    if (pass == 1) *str_out++ = *p;
                    chars++;
                    p++;
                }
            }
            if (pass == 1) *str_out++ = 0;
            idx++;
        }

        if (pass == 0) {
            argc = idx;
            total_chars = chars;
        } else {
            argv_out[idx] = NULL;
            *pNumArgs = idx;
            return argv_out;
        }
    }
    *pNumArgs = 0;
    return NULL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI SHGetKnownFolderPath(
    const APEX_GUID *rfid, DWORD dwFlags, HANDLE hToken, LPWSTR *ppszPath) {
    (void)rfid; (void)dwFlags; (void)hToken;
    if (ppszPath) *ppszPath = NULL;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI SHGetKnownFolderIDList(
    const APEX_GUID *rfid, DWORD dwFlags, HANDLE hToken, LPVOID *ppidl) {
    (void)rfid; (void)dwFlags; (void)hToken;
    if (ppidl) *ppidl = NULL;
    return E_NOTIMPL;
}

APEX_DLLEXPORT BOOL APEX_WINAPI SHGetPathFromIDListW(LPCVOID pidl, LPWSTR pszPath) {
    (void)pidl;
    if (pszPath) pszPath[0] = 0;
    return FALSE;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI SHCreateItemFromIDList(LPCVOID pidl, const APEX_GUID *riid, LPVOID *ppv) {
    (void)pidl; (void)riid;
    if (ppv) *ppv = NULL;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI SHCreateItemFromParsingName(
    LPCWSTR pszPath, LPVOID pbc, const APEX_GUID *riid, LPVOID *ppv) {
    (void)pszPath; (void)pbc; (void)riid;
    if (ppv) *ppv = NULL;
    return E_NOTIMPL;
}

APEX_DLLEXPORT uintptr_t APEX_WINAPI SHGetFileInfoW(
    LPCWSTR pszPath, DWORD dwFileAttributes, LPVOID psfi, UINT cbFileInfo, UINT uFlags) {
    (void)pszPath; (void)dwFileAttributes; (void)psfi; (void)cbFileInfo; (void)uFlags;
    return 0;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI SHGetStockIconInfo(DWORD siid, UINT uFlags, LPVOID psii) {
    (void)siid; (void)uFlags; (void)psii;
    return E_NOTIMPL;
}

APEX_DLLEXPORT LPVOID APEX_WINAPI SHBrowseForFolderW(LPVOID lpbi) {
    (void)lpbi;
    return NULL;
}

APEX_DLLEXPORT INT APEX_WINAPI SHFileOperationW(LPVOID lpFileOp) {
    (void)lpFileOp;
    return (INT)ERROR_CALL_NOT_IMPLEMENTED;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI SHGetMalloc(LPVOID *ppMalloc) {
    if (ppMalloc) *ppMalloc = NULL;
    return E_NOTIMPL;
}

APEX_DLLEXPORT HINSTANCE APEX_WINAPI ShellExecuteW(
    HWND hwnd, LPCWSTR lpOperation, LPCWSTR lpFile, LPCWSTR lpParameters,
    LPCWSTR lpDirectory, INT nShowCmd) {
    (void)hwnd; (void)lpOperation; (void)lpFile; (void)lpParameters;
    (void)lpDirectory; (void)nShowCmd;
    return (HINSTANCE)(uintptr_t)5; /* SE_ERR_ACCESSDENIED (<= 32 indicates error) */
}

APEX_DLLEXPORT BOOL APEX_WINAPI Shell_NotifyIconW(DWORD dwMessage, LPVOID lpData) {
    (void)dwMessage; (void)lpData;
    return FALSE;
}

APEX_DLLEXPORT HRESULT APEX_WINAPI Shell_NotifyIconGetRect(LPCVOID identifier, LPVOID iconLocation) {
    (void)identifier; (void)iconLocation;
    return E_NOTIMPL;
}
