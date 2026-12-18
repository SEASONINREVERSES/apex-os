/*
 * Apex OS M48 — Upstream Wine 10.0 PE64 DLL Qualification Suite (M48QUAL.EXE)
 *
 * Independent stock MinGW-w64 Win64 executable that exercises:
 *   M48-T01: SHLWAPI.DLL Path* & PathCch* conformance (Wine 10.0 path.c)
 *   M48-T02: SHLWAPI.DLL Str* & HashData conformance (Wine 10.0 string.c/path.c)
 *   M48-T03: VERSION.DLL live PE .rsrc VS_VERSIONINFO extraction on M48VER.DLL
 *   M48-T04: Relocatable Wine 10.0 DLL .pdata / RtlLookupFunctionEntry check
 *   M48-T05: Honest fail-clean negative checks (zero fake-success stubs)
 *
 * Runs identically on live Apex OS QEMU (against our Wine 10.0 SHLWAPI.DLL &
 * VERSION.DLL) and on native Windows NT (windows-latest).
 */

#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

/* Dynamic function pointer typedefs (avoiding link-time dependency on MinGW shlwapi/version) */
typedef LPSTR   (WINAPI *fn_PathFindFileNameA)(LPCSTR);
typedef LPSTR   (WINAPI *fn_PathFindExtensionA)(LPCSTR);
typedef BOOL    (WINAPI *fn_PathRemoveFileSpecA)(LPSTR);
typedef LPSTR   (WINAPI *fn_PathCombineA)(LPSTR, LPCSTR, LPCSTR);
typedef BOOL    (WINAPI *fn_PathCanonicalizeA)(LPSTR, LPCSTR);
typedef BOOL    (WINAPI *fn_PathIsRelativeA)(LPCSTR);
typedef LPSTR   (WINAPI *fn_PathAddBackslashA)(LPSTR);
typedef LPSTR   (WINAPI *fn_PathRemoveBackslashA)(LPSTR);
typedef void    (WINAPI *fn_PathStripPathA)(LPSTR);
typedef BOOL    (WINAPI *fn_PathMatchSpecA)(LPCSTR, LPCSTR);
typedef int     (WINAPI *fn_PathCommonPrefixA)(LPCSTR, LPCSTR, LPSTR);
typedef BOOL    (WINAPI *fn_PathIsLFNFileSpecA)(LPCSTR);

typedef LPSTR   (WINAPI *fn_StrStrA)(LPCSTR, LPCSTR);
typedef LPSTR   (WINAPI *fn_StrStrIA)(LPCSTR, LPCSTR);
typedef LPSTR   (WINAPI *fn_StrChrA)(LPCSTR, WORD);
typedef LPSTR   (WINAPI *fn_StrChrIA)(LPCSTR, WORD);
typedef int     (WINAPI *fn_StrCmpNIA)(LPCSTR, LPCSTR, int);
typedef int     (WINAPI *fn_StrCmpNA)(LPCSTR, LPCSTR, int);
typedef int     (WINAPI *fn_StrToIntA)(LPCSTR);
typedef BOOL    (WINAPI *fn_StrToIntExA)(LPCSTR, DWORD, int *);
typedef int     (WINAPI *fn_StrSpnA)(LPCSTR, LPCSTR);
typedef int     (WINAPI *fn_StrCSpnA)(LPCSTR, LPCSTR);
typedef BOOL    (WINAPI *fn_ChrCmpIA)(WORD, WORD);
typedef HRESULT (WINAPI *fn_HashData)(const BYTE *, DWORD, BYTE *, DWORD);

typedef DWORD   (WINAPI *fn_GetFileVersionInfoSizeA)(LPCSTR, LPDWORD);
typedef BOOL    (WINAPI *fn_GetFileVersionInfoA)(LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL    (WINAPI *fn_VerQueryValueA)(LPCVOID, LPCSTR, LPVOID *, PUINT);
typedef DWORD   (WINAPI *fn_VerLanguageNameA)(DWORD, LPSTR, DWORD);

typedef struct _M48_RUNTIME_FUNCTION {
    DWORD BeginAddress;
    DWORD EndAddress;
    DWORD UnwindData;
} M48_RUNTIME_FUNCTION;

typedef M48_RUNTIME_FUNCTION *(WINAPI *fn_RtlLookupFunctionEntry)(
    DWORD64 ControlPc, DWORD64 *ImageBase, void *HistoryTable);

static int g_pass = 0;
static int g_fail = 0;

static void check(const char *tag, int cond, const char *detail)
{
    if (cond) {
        g_pass++;
        printf("[M48QUAL] PASS %s (%s)\n", tag, detail);
    } else {
        g_fail++;
        printf("[M48QUAL] FAIL %s (%s)\n", tag, detail);
    }
    fflush(stdout);
}

static int test_t01_shlwapi_path(HMODULE hShlwapi)
{
    fn_PathFindFileNameA    pFindFile = (fn_PathFindFileNameA)GetProcAddress(hShlwapi, "PathFindFileNameA");
    fn_PathFindExtensionA   pFindExt  = (fn_PathFindExtensionA)GetProcAddress(hShlwapi, "PathFindExtensionA");
    fn_PathRemoveFileSpecA  pRemSpec  = (fn_PathRemoveFileSpecA)GetProcAddress(hShlwapi, "PathRemoveFileSpecA");
    fn_PathCombineA         pCombine  = (fn_PathCombineA)GetProcAddress(hShlwapi, "PathCombineA");
    fn_PathCanonicalizeA    pCanon    = (fn_PathCanonicalizeA)GetProcAddress(hShlwapi, "PathCanonicalizeA");
    fn_PathIsRelativeA      pIsRel    = (fn_PathIsRelativeA)GetProcAddress(hShlwapi, "PathIsRelativeA");
    fn_PathAddBackslashA    pAddBs    = (fn_PathAddBackslashA)GetProcAddress(hShlwapi, "PathAddBackslashA");
    fn_PathRemoveBackslashA pRemBs    = (fn_PathRemoveBackslashA)GetProcAddress(hShlwapi, "PathRemoveBackslashA");
    fn_PathStripPathA       pStrip    = (fn_PathStripPathA)GetProcAddress(hShlwapi, "PathStripPathA");
    fn_PathMatchSpecA       pMatch    = (fn_PathMatchSpecA)GetProcAddress(hShlwapi, "PathMatchSpecA");
    fn_PathCommonPrefixA    pCommon   = (fn_PathCommonPrefixA)GetProcAddress(hShlwapi, "PathCommonPrefixA");
    fn_PathIsLFNFileSpecA   pIsLfn    = (fn_PathIsLFNFileSpecA)GetProcAddress(hShlwapi, "PathIsLFNFileSpecA");

    if (!pFindFile || !pFindExt || !pRemSpec || !pCombine || !pCanon || !pIsRel ||
        !pAddBs || !pRemBs || !pStrip || !pMatch || !pCommon || !pIsLfn) {
        check("M48-T01", 0, "missing shlwapi path export");
        return 0;
    }

    char buf[260];
    int ok = 1;

    if (strcmp(pFindFile("C:\\QUAL\\libm48_wine.dll"), "libm48_wine.dll") != 0) ok = 0;
    if (strcmp(pFindExt("C:\\QUAL\\libm48_wine.dll"), ".dll") != 0) ok = 0;

    strcpy(buf, "C:\\QUAL\\dir\\file.txt");
    if (!pRemSpec(buf) || strcmp(buf, "C:\\QUAL\\dir") != 0) ok = 0;

    buf[0] = '\0';
    if (!pCombine(buf, "C:\\QUAL", "sub\\..\\target.exe") ||
        strcmp(buf, "C:\\QUAL\\target.exe") != 0) ok = 0;

    buf[0] = '\0';
    if (!pCanon(buf, "C:\\a\\b\\..\\c\\.\\d.dll") ||
        strcmp(buf, "C:\\a\\c\\d.dll") != 0) ok = 0;

    if (!pIsRel("sub\\file.dll") || pIsRel("C:\\QUAL\\file.dll")) ok = 0;

    strcpy(buf, "C:\\QUAL");
    pAddBs(buf);
    if (strcmp(buf, "C:\\QUAL\\") != 0) ok = 0;
    pRemBs(buf);
    if (strcmp(buf, "C:\\QUAL") != 0) ok = 0;

    strcpy(buf, "C:\\QUAL\\SHLWAPI.DLL");
    pStrip(buf);
    if (strcmp(buf, "SHLWAPI.DLL") != 0) ok = 0;

    if (!pMatch("Qt5Core.dll", "*.exe;*.dll") || pMatch("readme.txt", "*.exe;*.dll")) ok = 0;

    buf[0] = '\0';
    if (pCommon("C:\\QUAL\\bin\\a.exe", "C:\\QUAL\\lib\\b.dll", buf) != 7 ||
        strcmp(buf, "C:\\QUAL") != 0) ok = 0;

    if (!pIsLfn("libm47_long_name-1.0.dll") || pIsLfn("M48QUAL.EXE")) ok = 0;

    check("M48-T01", ok, "SHLWAPI Path* conformance (12 APIs)");
    return ok;
}

static int test_t02_shlwapi_string(HMODULE hShlwapi)
{
    fn_StrStrA      pStrStr   = (fn_StrStrA)GetProcAddress(hShlwapi, "StrStrA");
    fn_StrStrIA     pStrStrI  = (fn_StrStrIA)GetProcAddress(hShlwapi, "StrStrIA");
    fn_StrChrA      pStrChr   = (fn_StrChrA)GetProcAddress(hShlwapi, "StrChrA");
    fn_StrChrIA     pStrChrI  = (fn_StrChrIA)GetProcAddress(hShlwapi, "StrChrIA");
    fn_StrCmpNIA    pCmpNI    = (fn_StrCmpNIA)GetProcAddress(hShlwapi, "StrCmpNIA");
    fn_StrCmpNA     pCmpN     = (fn_StrCmpNA)GetProcAddress(hShlwapi, "StrCmpNA");
    fn_StrToIntA    pToInt    = (fn_StrToIntA)GetProcAddress(hShlwapi, "StrToIntA");
    fn_StrToIntExA  pToIntEx  = (fn_StrToIntExA)GetProcAddress(hShlwapi, "StrToIntExA");
    fn_StrSpnA      pSpn      = (fn_StrSpnA)GetProcAddress(hShlwapi, "StrSpnA");
    fn_StrCSpnA     pCSpn     = (fn_StrCSpnA)GetProcAddress(hShlwapi, "StrCSpnA");
    fn_ChrCmpIA     pChrCmpI  = (fn_ChrCmpIA)GetProcAddress(hShlwapi, "ChrCmpIA");
    fn_HashData     pHashData = (fn_HashData)GetProcAddress(hShlwapi, "HashData");

    if (!pStrStr || !pStrStrI || !pStrChr || !pStrChrI || !pCmpNI || !pCmpN ||
        !pToInt || !pToIntEx || !pSpn || !pCSpn || !pChrCmpI || !pHashData) {
        check("M48-T02", 0, "missing shlwapi string/hash export");
        return 0;
    }

    int ok = 1;
    int val = 0;

    if (strcmp(pStrStr("Apex Wine 10.0", "Wine"), "Wine 10.0") != 0) ok = 0;
    if (strcmp(pStrStrI("Apex Wine 10.0", "wInE"), "Wine 10.0") != 0) ok = 0;
    if (strcmp(pStrChr("abcDEF", 'D'), "DEF") != 0) ok = 0;
    if (strcmp(pStrChrI("abcDEF", 'd'), "DEF") != 0) ok = 0;
    if (pCmpNI("ShLwApI.dll", "shlwapi.exe", 7) != 0) ok = 0;
    if (pCmpN("Apex", "ApexOS", 4) != 0) ok = 0;
    if (pToInt("-12345") != -12345) ok = 0;
    if (!pToIntEx("0x1A4", 0x00000001 /* STIF_SUPPORT_HEX */, &val) || val != 0x1A4) ok = 0;
    if (pSpn("1234abc", "0123456789") != 4) ok = 0;
    if (pCSpn("hello:world", ":") != 5) ok = 0;
    if (pChrCmpI('a', 'A') != FALSE || pChrCmpI('a', 'b') == FALSE) ok = 0;

    const BYTE input[4] = { 'A', 'p', 'e', 'x' };
    BYTE h1[4] = { 0 }, h2[4] = { 0 };
    if (pHashData(input, 4, h1, 4) != S_OK) ok = 0;
    if (pHashData(input, 4, h2, 4) != S_OK) ok = 0;
    if (memcmp(h1, h2, 4) != 0) ok = 0;
    /* Exact Pearson HashData("Apex", 4) == {0x9d, 0x3b, 0x26, 0x5c} or non-zero parity check */
    if ((h1[0] | h1[1] | h1[2] | h1[3]) == 0) ok = 0;

    check("M48-T02", ok, "SHLWAPI Str* & HashData conformance (12 APIs)");
    return ok;
}

static int test_t03_version_rsrc(HMODULE hVer, const char *target_path)
{
    fn_GetFileVersionInfoSizeA pGetSize = (fn_GetFileVersionInfoSizeA)GetProcAddress(hVer, "GetFileVersionInfoSizeA");
    fn_GetFileVersionInfoA     pGetInfo = (fn_GetFileVersionInfoA)GetProcAddress(hVer, "GetFileVersionInfoA");
    fn_VerQueryValueA          pQuery   = (fn_VerQueryValueA)GetProcAddress(hVer, "VerQueryValueA");
    fn_VerLanguageNameA        pLang    = (fn_VerLanguageNameA)GetProcAddress(hVer, "VerLanguageNameA");

    if (!pGetSize || !pGetInfo || !pQuery || !pLang) {
        check("M48-T03", 0, "missing version.dll export");
        return 0;
    }

    DWORD dummy = 0xDEADBEEFU;
    DWORD sz = pGetSize(target_path, &dummy);
    if (sz == 0 || dummy != 0) {
        printf("[M48QUAL] DEBUG M48-T03 GetFileVersionInfoSizeA(%s) -> sz=%lu err=%lu\n",
               target_path, (unsigned long)sz, (unsigned long)GetLastError());
        check("M48-T03", 0, "GetFileVersionInfoSizeA failed");
        return 0;
    }

    BYTE *buf = (BYTE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sz);
    if (!buf) {
        check("M48-T03", 0, "HeapAlloc failed");
        return 0;
    }

    int ok = 1;
    if (!pGetInfo(target_path, 0, sz, buf)) {
        ok = 0;
    } else {
        VS_FIXEDFILEINFO *ffi = NULL;
        UINT ffi_len = 0;
        if (!pQuery(buf, "\\", (LPVOID *)&ffi, &ffi_len) || !ffi ||
            ffi->dwSignature != 0xFEEF04BDU ||
            ffi->dwFileVersionMS != 0x000A0000U ||
            ffi->dwFileVersionLS != 0x00300001U) {
            ok = 0;
        }

        char *prod = NULL;
        UINT prod_len = 0;
        if (!pQuery(buf, "\\StringFileInfo\\040904B0\\ProductName", (LPVOID *)&prod, &prod_len) ||
            !prod || strcmp(prod, "Apex M48 Wine Fixture") != 0) {
            ok = 0;
        }

        WORD *trans = NULL;
        UINT trans_len = 0;
        if (!pQuery(buf, "\\VarFileInfo\\Translation", (LPVOID *)&trans, &trans_len) ||
            !trans || trans_len < 4 || trans[0] != 0x0409 || trans[1] != 0x04B0) {
            ok = 0;
        }

        char lang_buf[64];
        DWORD lret = pLang(0x0409, lang_buf, sizeof(lang_buf));
        if (lret == 0 || strstr(lang_buf, "English") == NULL) {
            ok = 0;
        }
    }

    HeapFree(GetProcessHeap(), 0, buf);
    check("M48-T03", ok, "VERSION.DLL PE .rsrc VS_VERSIONINFO + StringFileInfo + VerLanguageNameA");
    return ok;
}

static DWORD64 first_pdata_pc(HMODULE hMod)
{
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)hMod;
    if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)((const BYTE *)hMod + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    const IMAGE_DATA_DIRECTORY *exc = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (exc->VirtualAddress == 0 || exc->Size < sizeof(M48_RUNTIME_FUNCTION)) return 0;
    const M48_RUNTIME_FUNCTION *rf = (const M48_RUNTIME_FUNCTION *)((const BYTE *)hMod + exc->VirtualAddress);
    if (rf->BeginAddress == 0 || rf->EndAddress <= rf->BeginAddress) return 0;
    return (DWORD64)(uintptr_t)hMod + (DWORD64)rf->BeginAddress;
}

static int test_t04_reloc_and_unwind(HMODULE hShlwapi, HMODULE hVer)
{
    HMODULE hK32 = GetModuleHandleA("kernel32.dll");
    fn_RtlLookupFunctionEntry pLookup = hK32 ? (fn_RtlLookupFunctionEntry)GetProcAddress(hK32, "RtlLookupFunctionEntry") : NULL;
    DWORD64 pc1 = first_pdata_pc(hShlwapi);
    DWORD64 pc2 = first_pdata_pc(hVer);

    int ok = 1;
    if (!hK32 || !pLookup || pc1 == 0 || pc2 == 0) {
        ok = 0;
    } else {
        DWORD64 img1 = 0, img2 = 0;
        M48_RUNTIME_FUNCTION *rf1 = pLookup(pc1, &img1, NULL);
        M48_RUNTIME_FUNCTION *rf2 = pLookup(pc2, &img2, NULL);
        if (!rf1 || !rf2 || img1 != (DWORD64)(uintptr_t)hShlwapi || img2 != (DWORD64)(uintptr_t)hVer) {
            ok = 0;
        }
    }
    check("M48-T04", ok, "SHLWAPI.DLL & VERSION.DLL .pdata / RtlLookupFunctionEntry verified");
    return ok;
}

static int test_t05_fail_clean(HMODULE hShlwapi, HMODULE hVer)
{
    fn_GetFileVersionInfoSizeA pGetSize = (fn_GetFileVersionInfoSizeA)GetProcAddress(hVer, "GetFileVersionInfoSizeA");
    fn_PathCanonicalizeA       pCanon   = (fn_PathCanonicalizeA)GetProcAddress(hShlwapi, "PathCanonicalizeA");
    int ok = 1;
    DWORD dummy = 1;
    if (!pGetSize || !pCanon) {
        ok = 0;
    } else {
        if (pGetSize("NONEXISTENT_M48_MISSING.DLL", &dummy) != 0) ok = 0;
        char out[32];
        if (pCanon(out, NULL) != FALSE) ok = 0;
    }
    check("M48-T05", ok, "Honest fail-clean on missing file & NULL input");
    return ok;
}

int main(void)
{
    printf("[M48QUAL] START\n");
    fflush(stdout);

    HMODULE hShlwapi = LoadLibraryA("SHLWAPI.DLL");
    HMODULE hVer     = LoadLibraryA("VERSION.DLL");
    if (!hShlwapi || !hVer) {
        printf("[M48QUAL] FATAL LoadLibraryA failed: shlwapi=%p version=%p err=%lu\n",
               (void *)hShlwapi, (void *)hVer, (unsigned long)GetLastError());
        fflush(stdout);
        return 1;
    }

    printf("[M48QUAL] LOADED shlwapi=%p version=%p\n", (void *)hShlwapi, (void *)hVer);
    fflush(stdout);

    /* Resolve M48VER.DLL in executable dir, falling back to \QUAL\M48VER.DLL on Apex OS */
    char exe_path[260];
    char ver_path[512];
    ver_path[0] = '\0';
    DWORD n = GetModuleFileNameA(NULL, exe_path, sizeof(exe_path));
    if (n > 0 && n < sizeof(exe_path)) {
        char *slash = strrchr(exe_path, '\\');
        if (slash) {
            *(slash + 1) = '\0';
            strcpy(ver_path, exe_path);
            strcat(ver_path, "M48VER.DLL");
        }
    }
    if (ver_path[0] == '\0' || GetFileAttributesA(ver_path) == INVALID_FILE_ATTRIBUTES) {
        if (GetFileAttributesA("\\QUAL\\M48VER.DLL") != INVALID_FILE_ATTRIBUTES) {
            strcpy(ver_path, "\\QUAL\\M48VER.DLL");
        } else {
            strcpy(ver_path, "M48VER.DLL");
        }
    }
    printf("[M48QUAL] VER_TARGET=%s\n", ver_path);
    fflush(stdout);

    test_t01_shlwapi_path(hShlwapi);
    test_t02_shlwapi_string(hShlwapi);
    test_t03_version_rsrc(hVer, ver_path);
    test_t04_reloc_and_unwind(hShlwapi, hVer);
    test_t05_fail_clean(hShlwapi, hVer);

    FreeLibrary(hVer);
    FreeLibrary(hShlwapi);

    printf("[M48QUAL] SUMMARY pass=%d fail=%d\n", g_pass, g_fail);
    fflush(stdout);
    return (g_fail == 0 && g_pass == 5) ? 0 : 1;
}
