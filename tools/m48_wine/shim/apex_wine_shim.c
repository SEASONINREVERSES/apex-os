/*
 * Apex OS M48 — Thin Apex-Wine NT / Win32 Shim (MIT License)
 *
 * Bridges unmodified upstream Wine 10.0 dlls/kernelbase/{path.c,string.c,version.c}
 * onto Apex OS's locked 331 core exports (KERNEL32.DLL + MSVCRT.DLL).
 *
 * Binding rules (docs/M48_NAMESPACE_BOUNDARY.md):
 *   - Separate from third_party/imported/wine-10.0/ (zero silent edits to upstream).
 *   - Zero fake-success stubs: unimplemented Win32/NT APIs fail explicitly with
 *     ERROR_CALL_NOT_IMPLEMENTED / STATUS_SXS_KEY_NOT_FOUND / ERROR_FILE_NOT_FOUND.
 */

#include <windows.h>
#include <winternl.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "kernelbase.h"

/* Minimal static TEB for NtCurrentTeb()->CurrentLocale */
typedef struct _APEX_MIN_TEB {
    void *Reserved1[12];
    void *ProcessEnvironmentBlock;
    LCID  CurrentLocale;
} APEX_MIN_TEB;

static APEX_MIN_TEB g_apex_min_teb = {
    { 0 }, NULL, MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT)
};

/* Override NtCurrentTeb() when linked inside Wine PE64 DLLs */
struct _TEB * WINAPI apex_wine_current_teb(void)
{
    return (struct _TEB *)&g_apex_min_teb;
}

BOOL apex_wine_set_ntstatus(NTSTATUS status)
{
    if (status == STATUS_SUCCESS) return TRUE;
    switch (status) {
    case STATUS_INVALID_PARAMETER: SetLastError(ERROR_INVALID_PARAMETER); break;
    case STATUS_BUFFER_TOO_SMALL:  SetLastError(ERROR_INSUFFICIENT_BUFFER); break;
    case STATUS_RESOURCE_DATA_NOT_FOUND: SetLastError(ERROR_RESOURCE_DATA_NOT_FOUND); break;
    case STATUS_NOT_IMPLEMENTED:   SetLastError(ERROR_CALL_NOT_IMPLEMENTED); break;
    default:                       SetLastError(ERROR_GEN_FAILURE); break;
    }
    return FALSE;
}

/* ── Locale & Character Helpers ─────────────────────────────────────────── */

LCID WINAPI GetThreadLocale(void)
{
    return MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT);
}

LANGID WINAPI GetSystemDefaultLangID(void)
{
    return MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
}

LANGID WINAPI GetUserDefaultLangID(void)
{
    return MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
}

BOOL WINAPI IsDBCSLeadByte(BYTE ch)
{
    return IsDBCSLeadByteEx(CP_ACP, ch);
}

WCHAR WINAPI RtlDowncaseUnicodeChar(WCHAR ch)
{
    if (ch >= L'A' && ch <= L'Z') return (WCHAR)(ch + (L'a' - L'A'));
    return ch;
}

static WCHAR apex_upcase_w(WCHAR ch)
{
    if (ch >= L'a' && ch <= L'z') return (WCHAR)(ch - (L'a' - L'A'));
    return ch;
}

int WINAPI CompareStringW(LCID lcid, DWORD flags, PCNZWCH s1, int c1, PCNZWCH s2, int c2)
{
    int i1 = 0, i2 = 0;
    BOOL nocase = (flags & (NORM_IGNORECASE | LINGUISTIC_IGNORECASE)) != 0;
    (void)lcid;
    if (!s1 || !s2) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (c1 < 0) { c1 = 0; while (s1[c1]) c1++; }
    if (c2 < 0) { c2 = 0; while (s2[c2]) c2++; }
    while (i1 < c1 && i2 < c2) {
        WCHAR a = nocase ? apex_upcase_w(s1[i1]) : s1[i1];
        WCHAR b = nocase ? apex_upcase_w(s2[i2]) : s2[i2];
        if (a < b) return CSTR_LESS_THAN;
        if (a > b) return CSTR_GREATER_THAN;
        i1++;
        i2++;
    }
    if (i1 < c1) return CSTR_GREATER_THAN;
    if (i2 < c2) return CSTR_LESS_THAN;
    return CSTR_EQUAL;
}

int WINAPI CompareStringA(LCID lcid, DWORD flags, PCNZCH s1, int c1, PCNZCH s2, int c2)
{
    int i1 = 0, i2 = 0;
    BOOL nocase = (flags & (NORM_IGNORECASE | LINGUISTIC_IGNORECASE)) != 0;
    (void)lcid;
    if (!s1 || !s2) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (c1 < 0) { c1 = 0; while (s1[c1]) c1++; }
    if (c2 < 0) { c2 = 0; while (s2[c2]) c2++; }
    while (i1 < c1 && i2 < c2) {
        unsigned char a = (unsigned char)s1[i1];
        unsigned char b = (unsigned char)s2[i2];
        if (nocase) {
            if (a >= 'a' && a <= 'z') a = (unsigned char)(a - ('a' - 'A'));
            if (b >= 'a' && b <= 'z') b = (unsigned char)(b - ('a' - 'A'));
        }
        if (a < b) return CSTR_LESS_THAN;
        if (a > b) return CSTR_GREATER_THAN;
        i1++;
        i2++;
    }
    if (i1 < c1) return CSTR_GREATER_THAN;
    if (i2 < c2) return CSTR_LESS_THAN;
    return CSTR_EQUAL;
}

int WINAPI CompareStringOrdinal(LPCWCH s1, int c1, LPCWCH s2, int c2, BOOL ignore_case)
{
    return CompareStringW(0, ignore_case ? NORM_IGNORECASE : 0, s1, c1, s2, c2);
}

int WINAPI LCMapStringW(LCID lcid, DWORD flags, LPCWSTR src, int srclen, LPWSTR dst, int dstlen)
{
    int i;
    (void)lcid;
    if (!src) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (srclen < 0) {
        srclen = 0;
        while (src[srclen]) srclen++;
        srclen++; /* include NUL */
    }
    if (dstlen == 0) return srclen;
    if (!dst || dstlen < srclen) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    for (i = 0; i < srclen; i++) {
        WCHAR ch = src[i];
        if (flags & LCMAP_LOWERCASE) ch = RtlDowncaseUnicodeChar(ch);
        else if (flags & LCMAP_UPPERCASE) ch = apex_upcase_w(ch);
        dst[i] = ch;
    }
    return srclen;
}

/* ── Heap / LocalAlloc Helpers ──────────────────────────────────────────── */

HLOCAL WINAPI LocalAlloc(UINT flags, SIZE_T bytes)
{
    DWORD hflags = (flags & LMEM_ZEROINIT) ? HEAP_ZERO_MEMORY : 0;
    return (HLOCAL)HeapAlloc(GetProcessHeap(), hflags, bytes ? bytes : 1);
}

HLOCAL WINAPI LocalFree(HLOCAL mem)
{
    if (!mem) return NULL;
    return HeapFree(GetProcessHeap(), 0, (LPVOID)mem) ? NULL : mem;
}

/* ── NT RTL String Conversion Helpers ───────────────────────────────────── */

BOOLEAN WINAPI RtlCreateUnicodeStringFromAsciiz(PUNICODE_STRING dst, LPCSTR src)
{
    int len;
    WCHAR *buf;
    if (!dst) return FALSE;
    dst->Length = 0;
    dst->MaximumLength = 0;
    dst->Buffer = NULL;
    if (!src) return TRUE;
    len = MultiByteToWideChar(CP_ACP, 0, src, -1, NULL, 0);
    if (len <= 0) return FALSE;
    buf = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)len * sizeof(WCHAR));
    if (!buf) return FALSE;
    MultiByteToWideChar(CP_ACP, 0, src, -1, buf, len);
    dst->Buffer = buf;
    dst->Length = (USHORT)((len - 1) * sizeof(WCHAR));
    dst->MaximumLength = (USHORT)(len * sizeof(WCHAR));
    return TRUE;
}

VOID WINAPI RtlFreeUnicodeString(PUNICODE_STRING str)
{
    if (str && str->Buffer) {
        HeapFree(GetProcessHeap(), 0, str->Buffer);
        str->Buffer = NULL;
        str->Length = 0;
        str->MaximumLength = 0;
    }
}

NTSTATUS WINAPI RtlUnicodeToMultiByteN(CHAR *dst, DWORD dstlen, DWORD *reslen,
                                       const WCHAR *src, DWORD srclen)
{
    int nchars = (int)(srclen / sizeof(WCHAR));
    int out;
    if (!src || nchars == 0) {
        if (reslen) *reslen = 0;
        return STATUS_SUCCESS;
    }
    out = WideCharToMultiByte(CP_ACP, 0, src, nchars, dst, (int)dstlen, NULL, NULL);
    if (out <= 0 && nchars > 0) {
        if (reslen) *reslen = 0;
        return STATUS_BUFFER_TOO_SMALL;
    }
    if (reslen) *reslen = (DWORD)out;
    return STATUS_SUCCESS;
}

NTSTATUS WINAPI RtlUnicodeToMultiByteSize(DWORD *size, const WCHAR *str, DWORD len)
{
    int nchars = (int)(len / sizeof(WCHAR));
    int out = 0;
    if (str && nchars > 0) {
        out = WideCharToMultiByte(CP_ACP, 0, str, nchars, NULL, 0, NULL, NULL);
        if (out < 0) out = 0;
    }
    if (size) *size = (DWORD)out;
    return STATUS_SUCCESS;
}

/* ── Wide File & Path Bridges onto Apex KERNEL32.DLL ────────────────────── */

static int apex_w2a(LPCWSTR w, char *a, int cap)
{
    int n;
    if (!w || !a || cap <= 0) return 0;
    n = WideCharToMultiByte(CP_ACP, 0, w, -1, a, cap, NULL, NULL);
    return (n > 0) ? n : 0;
}

HANDLE WINAPI CreateFileW(LPCWSTR filename, DWORD access, DWORD share,
                          LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl)
{
    char path_a[512];
    if (!apex_w2a(filename, path_a, (int)sizeof(path_a))) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    return CreateFileA(path_a, access, share, sa, disp, flags, tmpl);
}

DWORD WINAPI GetFileAttributesW(LPCWSTR filename)
{
    char path_a[512];
    if (!apex_w2a(filename, path_a, (int)sizeof(path_a))) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_FILE_ATTRIBUTES;
    }
    return GetFileAttributesA(path_a);
}

DWORD WINAPI GetFullPathNameW(LPCWSTR filename, DWORD buflen, LPWSTR buf, LPWSTR *filepart)
{
    char in_a[512], out_a[512];
    char *fp_a = NULL;
    DWORD n_a;
    int wlen;
    if (!apex_w2a(filename, in_a, (int)sizeof(in_a))) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    n_a = GetFullPathNameA(in_a, (DWORD)sizeof(out_a), out_a, &fp_a);
    if (n_a == 0 || n_a >= sizeof(out_a)) return 0;
    wlen = MultiByteToWideChar(CP_ACP, 0, out_a, -1, NULL, 0);
    if (wlen <= 0) return 0;
    if (!buf || (DWORD)wlen > buflen) return (DWORD)wlen;
    MultiByteToWideChar(CP_ACP, 0, out_a, -1, buf, (int)buflen);
    if (filepart) {
        if (fp_a && fp_a >= out_a) {
            int prefix_w = MultiByteToWideChar(CP_ACP, 0, out_a, (int)(fp_a - out_a), NULL, 0);
            *filepart = buf + prefix_w;
        } else {
            *filepart = NULL;
        }
    }
    return (DWORD)(wlen - 1);
}

UINT WINAPI GetSystemDirectoryA(LPSTR buf, UINT size)
{
    static const char sysdir[] = "C:\\APEX";
    UINT len = (UINT)(sizeof(sysdir) - 1);
    if (!buf || size <= len) return len + 1;
    memcpy(buf, sysdir, len + 1);
    return len;
}

UINT WINAPI GetWindowsDirectoryA(LPSTR buf, UINT size)
{
    return GetSystemDirectoryA(buf, size);
}

UINT WINAPI SetErrorMode(UINT mode)
{
    static UINT g_err_mode = 0;
    UINT prev = g_err_mode;
    g_err_mode = mode;
    return prev;
}

BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE init_once, PINIT_ONCE_FN init_fn,
                                PVOID param, LPVOID *context)
{
    if (!init_once || !init_fn) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (init_once->Ptr == (PVOID)1) return TRUE;
    if (init_fn(init_once, param, context)) {
        init_once->Ptr = (PVOID)1;
        return TRUE;
    }
    return FALSE;
}

/* ── PE Header & Version Helpers ────────────────────────────────────────── */

PIMAGE_NT_HEADERS WINAPI RtlImageNtHeader(HMODULE mod)
{
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)mod;
    PIMAGE_NT_HEADERS nt;
    if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE) return NULL;
    nt = (PIMAGE_NT_HEADERS)((const BYTE *)mod + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return NULL;
    return nt;
}

NTSTATUS WINAPI RtlGetVersion(RTL_OSVERSIONINFOEXW *info)
{
    OSVERSIONINFOA a;
    if (!info || info->dwOSVersionInfoSize < sizeof(RTL_OSVERSIONINFOW))
        return STATUS_INVALID_PARAMETER;
    memset(&a, 0, sizeof(a));
    a.dwOSVersionInfoSize = sizeof(a);
    if (!GetVersionExA(&a)) return STATUS_NOT_IMPLEMENTED;
    info->dwMajorVersion = a.dwMajorVersion;
    info->dwMinorVersion = a.dwMinorVersion;
    info->dwBuildNumber  = a.dwBuildNumber;
    info->dwPlatformId   = a.dwPlatformId;
    info->szCSDVersion[0] = 0;
    return STATUS_SUCCESS;
}

/*
 * LoadLibraryExW:
 *   - For LOAD_LIBRARY_AS_IMAGE_RESOURCE / LOAD_LIBRARY_AS_DATAFILE, return NULL
 *     so Wine 10.0 version.c uses its built-in CreateFileW + find_version_resource()
 *     PE .rsrc reader directly against Apex's FAT32 filesystem (zero handle leaks).
 *   - Otherwise delegate to Apex KERNEL32.DLL!LoadLibraryA.
 */
HMODULE WINAPI LoadLibraryExW(LPCWSTR filename, HANDLE file, DWORD flags)
{
    char path_a[512];
    (void)file;
    if (flags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)) {
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        return NULL;
    }
    if (!apex_w2a(filename, path_a, (int)sizeof(path_a))) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return LoadLibraryA(path_a);
}

HMODULE WINAPI LoadLibraryW(LPCWSTR filename)
{
    return LoadLibraryExW(filename, NULL, 0);
}

/* ── Honest Fail-Clean Unimplemented APIs (Zero Fake Success Stubs) ─────── */

HRSRC WINAPI FindResourceExW(HMODULE mod, LPCWSTR type, LPCWSTR name, WORD lang)
{
    (void)mod; (void)type; (void)name; (void)lang;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

HRSRC WINAPI FindResourceW(HMODULE mod, LPCWSTR name, LPCWSTR type)
{
    return FindResourceExW(mod, type, name, 0);
}

HGLOBAL WINAPI LoadResource(HMODULE mod, HRSRC rsrc)
{
    (void)mod; (void)rsrc;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

LPVOID WINAPI LockResource(HGLOBAL mem)
{
    (void)mem;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

DWORD WINAPI SizeofResource(HMODULE mod, HRSRC rsrc)
{
    (void)mod; (void)rsrc;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return 0;
}

BOOL WINAPI FreeResource(HGLOBAL mem)
{
    (void)mem;
    return TRUE;
}

NTSTATUS WINAPI LdrFindResource_U(HMODULE mod, const LDR_RESOURCE_INFO *info,
                                  ULONG level, const IMAGE_RESOURCE_DATA_ENTRY **entry)
{
    (void)mod; (void)info; (void)level;
    if (entry) *entry = NULL;
    return STATUS_RESOURCE_DATA_NOT_FOUND;
}

BOOL WINAPI RtlGetProductInfo(DWORD major, DWORD minor, DWORD sp_major,
                              DWORD sp_minor, DWORD *type)
{
    (void)major; (void)minor; (void)sp_major; (void)sp_minor;
    if (type) *type = 0;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

NTSTATUS WINAPI RtlQueryInformationActivationContext(ULONG flags, HANDLE handle,
                                                     PVOID subinst, ULONG infoclass,
                                                     PVOID buf, SIZE_T buflen, SIZE_T *written)
{
    (void)flags; (void)handle; (void)subinst; (void)infoclass; (void)buf; (void)buflen;
    if (written) *written = 0;
    return STATUS_SXS_KEY_NOT_FOUND;
}

DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR src, LPWSTR dst, DWORD size)
{
    (void)src; (void)dst; (void)size;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return 0;
}

DWORD WINAPI SearchPathA(LPCSTR path, LPCSTR filename, LPCSTR ext, DWORD buflen, LPSTR buf, LPSTR *fp)
{
    (void)path; (void)filename; (void)ext; (void)buflen; (void)buf; (void)fp;
    SetLastError(ERROR_FILE_NOT_FOUND);
    return 0;
}

DWORD WINAPI SearchPathW(LPCWSTR path, LPCWSTR filename, LPCWSTR ext, DWORD buflen, LPWSTR buf, LPWSTR *fp)
{
    (void)path; (void)filename; (void)ext; (void)buflen; (void)buf; (void)fp;
    SetLastError(ERROR_FILE_NOT_FOUND);
    return 0;
}

LSTATUS WINAPI RegOpenKeyExW(HKEY key, LPCWSTR subkey, DWORD opts, REGSAM sam, PHKEY out)
{
    (void)key; (void)subkey; (void)opts; (void)sam;
    if (out) *out = NULL;
    return ERROR_CALL_NOT_IMPLEMENTED;
}

LSTATUS WINAPI RegQueryValueExW(HKEY key, LPCWSTR name, LPDWORD res, LPDWORD type, LPBYTE data, LPDWORD cb)
{
    (void)key; (void)name; (void)res; (void)type; (void)data; (void)cb;
    return ERROR_CALL_NOT_IMPLEMENTED;
}

LSTATUS WINAPI RegEnumValueW(HKEY key, DWORD idx, LPWSTR name, LPDWORD cch, LPDWORD res,
                             LPDWORD type, LPBYTE data, LPDWORD cb)
{
    (void)key; (void)idx; (void)name; (void)cch; (void)res; (void)type; (void)data; (void)cb;
    return ERROR_CALL_NOT_IMPLEMENTED;
}

LSTATUS WINAPI RegCloseKey(HKEY key)
{
    (void)key;
    return ERROR_CALL_NOT_IMPLEMENTED;
}

/* VerInstallFileA/W: explicitly fail-clean (never silent success) */
DWORD WINAPI VerInstallFileA(DWORD flags, LPCSTR src, LPCSTR dst, LPCSTR srcdir,
                             LPCSTR dstdir, LPCSTR curdir, LPSTR tmp, PUINT tmplen)
{
    (void)flags; (void)src; (void)dst; (void)srcdir; (void)dstdir; (void)curdir; (void)tmp; (void)tmplen;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return VIF_SRCOLD;
}

DWORD WINAPI VerInstallFileW(DWORD flags, LPCWSTR src, LPCWSTR dst, LPCWSTR srcdir,
                             LPCWSTR dstdir, LPCWSTR curdir, LPWSTR tmp, PUINT tmplen)
{
    (void)flags; (void)src; (void)dst; (void)srcdir; (void)dstdir; (void)curdir; (void)tmp; (void)tmplen;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return VIF_SRCOLD;
}

DWORD WINAPI VerLanguageNameA(DWORD lang, LPSTR buf, DWORD size)
{
    const char *name;
    DWORD len;
    switch (lang & 0xFFFFU) {
    case 0x0409U: name = "English (United States)"; break;
    case 0x0809U: name = "English (United Kingdom)"; break;
    case 0x0407U: name = "German (Germany)"; break;
    case 0x040CU: name = "French (France)"; break;
    case 0x0411U: name = "Japanese (Japan)"; break;
    case 0x0C0AU: name = "Spanish (Spain)"; break;
    default:      name = "Language Neutral"; break;
    }
    len = (DWORD)strlen(name);
    if (!buf || size == 0) return len;
    if (len >= size) len = size - 1;
    memcpy(buf, name, len);
    buf[len] = '\0';
    return len;
}

/* StrCpyNA helper used by Wine string.c */
LPSTR WINAPI StrCpyNA(LPSTR dst, LPCSTR src, int count)
{
    int i;
    if (!dst || count <= 0) return dst;
    if (!src) {
        dst[0] = '\0';
        return dst;
    }
    for (i = 0; i < count - 1 && src[i]; i++) dst[i] = src[i];
    dst[i] = '\0';
    return dst;
}

/* Standard PE32+ DLL entry point */
BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    (void)hinst;
    (void)reason;
    (void)reserved;
    return TRUE;
}
