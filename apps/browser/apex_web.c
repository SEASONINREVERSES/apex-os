/* ============================================================================
 * Apex OS Milestone 57 — APEXWEB.EXE (Stepping-Stone Win32 HTTP/HTML Browser)
 *
 * End-to-end v0.5.1 integration binary exercising:
 *   - WS2_32.DLL live TCP HTTP/1.1 fetch over QEMU SLIRP (10.0.2.2:18057)
 *   - HTML/DOM <title>, <a href>, and text extraction (html_parser.h)
 *   - Writable VFAT LFN cache persistence (\APEX\BROWSER\Apex_Web_Cache.html)
 *   - BCRYPT.DLL FIPS 180-4 SHA-256 cache digest
 *   - USER32.DLL Clipboard UTF-16 URL round-trip
 * ============================================================================ */
#include <stdint.h>
#include "html_parser.h"

#define STD_OUTPUT_HANDLE       ((uint32_t)-11)
#define INVALID_HANDLE_VALUE    ((void *)(intptr_t)-1)
#define INVALID_SOCKET          ((uintptr_t)(~(uintptr_t)0))
#define AF_INET                 2
#define SOCK_STREAM             1
#define IPPROTO_TCP             6
#define GENERIC_READ            0x80000000U
#define GENERIC_WRITE           0x40000000U
#define CREATE_ALWAYS           2U
#define OPEN_EXISTING           3U
#define FILE_ATTRIBUTE_NORMAL   0x00000080U
#define CF_TEXT                 1U
#define CF_UNICODETEXT          13U
#define GMEM_MOVEABLE           0x0002U

typedef void     *HANDLE;
typedef void     *HWND;
typedef void     *BCRYPT_ALG_HANDLE;
typedef void     *BCRYPT_HASH_HANDLE;
typedef int       BOOL;
typedef int32_t   NTSTATUS;
typedef uint32_t  DWORD;
typedef uint32_t  ULONG;
typedef uint16_t  WCHAR;
typedef const char  *LPCSTR;
typedef const WCHAR *LPCWSTR;

typedef struct _WSADATA {
    uint16_t wVersion;
    uint16_t wHighVersion;
    char     szDescription[257];
    char     szSystemStatus[129];
    uint16_t iMaxSockets;
    uint16_t iMaxUdpDg;
    char    *lpVendorInfo;
} WSADATA;

typedef struct _SOCKADDR_IN {
    int16_t  sin_family;
    uint16_t sin_port;
    uint32_t sin_addr;
    char     sin_zero[8];
} SOCKADDR_IN;

/* KERNEL32.DLL */
__declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL   __stdcall WriteFile(HANDLE hFile, const void *lpBuffer, DWORD nBytes, DWORD *lpWritten, void *lpOverlapped);
__declspec(dllimport) BOOL   __stdcall ReadFile(HANDLE hFile, void *lpBuffer, DWORD nBytes, DWORD *lpRead, void *lpOverlapped);
__declspec(dllimport) HANDLE __stdcall CreateFileA(LPCSTR lpFileName, DWORD dwAccess, DWORD dwShare, void *lpSec, DWORD dwDisp, DWORD dwFlags, HANDLE hTmpl);
__declspec(dllimport) BOOL   __stdcall CloseHandle(HANDLE hObject);
__declspec(dllimport) BOOL   __stdcall CreateDirectoryA(LPCSTR lpPathName, void *lpSec);
__declspec(dllimport) HANDLE __stdcall GlobalAlloc(DWORD uFlags, uint64_t dwBytes);
__declspec(dllimport) void  *__stdcall GlobalLock(HANDLE hMem);
__declspec(dllimport) BOOL   __stdcall GlobalUnlock(HANDLE hMem);
__declspec(dllimport) void   __stdcall ExitProcess(DWORD uExitCode);

/* WS2_32.DLL */
__declspec(dllimport) int32_t   __stdcall WSAStartup(uint16_t wVersionRequested, WSADATA *lpWSAData);
__declspec(dllimport) int32_t   __stdcall WSACleanup(void);
__declspec(dllimport) uintptr_t __stdcall socket(int32_t af, int32_t type, int32_t protocol);
__declspec(dllimport) int32_t   __stdcall connect(uintptr_t s, const SOCKADDR_IN *addr, int32_t namelen);
__declspec(dllimport) int32_t   __stdcall send(uintptr_t s, const char *buf, int32_t len, int32_t flags);
__declspec(dllimport) int32_t   __stdcall recv(uintptr_t s, char *buf, int32_t len, int32_t flags);
__declspec(dllimport) int32_t   __stdcall closesocket(uintptr_t s);
__declspec(dllimport) uint16_t  __stdcall htons(uint16_t hostshort);
__declspec(dllimport) uint32_t  __stdcall inet_addr(const char *cp);

/* BCRYPT.DLL */
__declspec(dllimport) NTSTATUS __stdcall BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE *phAlg, LPCWSTR pszAlgId, LPCWSTR pszImpl, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE hAlg, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptCreateHash(BCRYPT_ALG_HANDLE hAlg, BCRYPT_HASH_HANDLE *phHash, uint8_t *pbObj, ULONG cbObj, uint8_t *pbSec, ULONG cbSec, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptHashData(BCRYPT_HASH_HANDLE hHash, uint8_t *pbIn, ULONG cbIn, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptFinishHash(BCRYPT_HASH_HANDLE hHash, uint8_t *pbOut, ULONG cbOut, ULONG dwFlags);
__declspec(dllimport) NTSTATUS __stdcall BCryptDestroyHash(BCRYPT_HASH_HANDLE hHash);

/* USER32.DLL */
__declspec(dllimport) BOOL   __stdcall OpenClipboard(HWND hWndNewOwner);
__declspec(dllimport) BOOL   __stdcall CloseClipboard(void);
__declspec(dllimport) BOOL   __stdcall EmptyClipboard(void);
__declspec(dllimport) HANDLE __stdcall SetClipboardData(DWORD uFormat, HANDLE hMem);
__declspec(dllimport) HANDLE __stdcall GetClipboardData(DWORD uFormat);

static HANDLE g_Out;
static char g_HttpBuf[4096];
static char g_CacheReadBuf[4096];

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

void mainCRTStartup(void) {
    g_Out = GetStdHandle(STD_OUTPUT_HANDLE);

    const char *url = "http://10.0.2.2:18057/";
    APEX_PARSED_URL pu;
    int url_ok = apex_url_parse(url, &pu);

    int32_t http_status = 0;
    APEX_HTML_DOC doc;
    for (size_t i = 0U; i < sizeof(doc); ++i) ((uint8_t *)&doc)[i] = 0U;
    int cache_ok = 0, sha256_ok = 0, clip_ok = 0;
    size_t body_len = 0U;
    const char *body_ptr = (const char *)0;

    /* 1. Live HTTP/1.1 fetch via WS2_32.DLL */
    WSADATA wsa;
    if (url_ok && WSAStartup(0x0202U, &wsa) == 0) {
        uintptr_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s != INVALID_SOCKET) {
            SOCKADDR_IN sa;
            for (size_t i = 0U; i < sizeof(sa); ++i) ((uint8_t *)&sa)[i] = 0U;
            sa.sin_family = AF_INET;
            sa.sin_port = htons(pu.Port);
            sa.sin_addr = inet_addr(pu.Host);

            if (connect(s, &sa, (int32_t)sizeof(sa)) == 0) {
                const char *req = "GET / HTTP/1.1\r\nHost: 10.0.2.2:18057\r\nUser-Agent: ApexWeb/0.5.1\r\nConnection: close\r\n\r\n";
                int32_t rlen = 0;
                while (req[rlen]) rlen++;
                if (send(s, req, rlen, 0) > 0) {
                    size_t total = 0U;
                    while (total + 1U < sizeof(g_HttpBuf)) {
                        int32_t n = recv(s, g_HttpBuf + total, (int32_t)(sizeof(g_HttpBuf) - 1U - total), 0);
                        if (n <= 0) break;
                        total += (size_t)n;
                    }
                    g_HttpBuf[total] = '\0';

                    APEX_HTTP_RESPONSE resp;
                    if (apex_http_parse_response(g_HttpBuf, total, &resp)) {
                        http_status = resp.StatusCode;
                        body_ptr = resp.Body;
                        body_len = resp.BodyLen;
                        apex_html_parse(body_ptr, body_len, &doc);
                    }
                }
            }
            closesocket(s);
        }
        WSACleanup();
    }

    /* 2. Persist fetched HTML to writable VFAT LFN cache & read back */
    const char *cache_dir  = "\\APEX\\BROWSER";
    const char *cache_file = "\\APEX\\BROWSER\\Apex_Web_Cache.html";
    if (http_status == 200 && body_ptr && body_len > 0U) {
        (void)CreateDirectoryA(cache_dir, (void *)0);
        HANDLE hf = CreateFileA(cache_file, GENERIC_WRITE, 0U, (void *)0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
        if (hf != INVALID_HANDLE_VALUE && hf != (HANDLE)0) {
            DWORD wr = 0U;
            BOOL wok = WriteFile(hf, body_ptr, (DWORD)body_len, &wr, (void *)0);
            CloseHandle(hf);
            if (wok && wr == (DWORD)body_len) {
                HANDLE hr = CreateFileA(cache_file, GENERIC_READ, 0U, (void *)0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
                if (hr != INVALID_HANDLE_VALUE && hr != (HANDLE)0) {
                    DWORD rd = 0U;
                    if (ReadFile(hr, g_CacheReadBuf, (DWORD)(sizeof(g_CacheReadBuf) - 1U), &rd, (void *)0) && rd == (DWORD)body_len) {
                        int match = 1;
                        for (DWORD i = 0U; i < rd; ++i) {
                            if (g_CacheReadBuf[i] != body_ptr[i]) { match = 0; break; }
                        }
                        if (match) cache_ok = 1;
                    }
                    CloseHandle(hr);
                }
            }
        }
    }

    /* 3. Compute FIPS 180-4 SHA-256 digest of cached HTML via BCRYPT.DLL */
    if (cache_ok) {
        static const WCHAR w_sha256[] = {'S','H','A','2','5','6',0};
        BCRYPT_ALG_HANDLE halg = (BCRYPT_ALG_HANDLE)0;
        if (BCryptOpenAlgorithmProvider(&halg, w_sha256, (LPCWSTR)0, 0U) == 0) {
            BCRYPT_HASH_HANDLE hhash = (BCRYPT_HASH_HANDLE)0;
            if (BCryptCreateHash(halg, &hhash, (uint8_t *)0, 0U, (uint8_t *)0, 0U, 0U) == 0) {
                uint8_t dig[32];
                if (BCryptHashData(hhash, (uint8_t *)g_CacheReadBuf, (ULONG)body_len, 0U) == 0 &&
                    BCryptFinishHash(hhash, dig, 32U, 0U) == 0) {
                    int nz = 0;
                    for (int i = 0; i < 32; ++i) if (dig[i] != 0U) nz = 1;
                    sha256_ok = nz;
                }
                BCryptDestroyHash(hhash);
            }
            BCryptCloseAlgorithmProvider(halg, 0U);
        }
    }

    /* 4. Copy active URL to Win32 Clipboard & verify UTF-16 round-trip */
    if (OpenClipboard((HWND)0)) {
        if (EmptyClipboard()) {
            DWORD n = 0U;
            while (url[n]) n++;
            HANDLE hmem = GlobalAlloc(GMEM_MOVEABLE, (uint64_t)(n + 1U));
            if (hmem) {
                char *dst = (char *)GlobalLock(hmem);
                for (DWORD i = 0U; i <= n; ++i) dst[i] = url[i];
                GlobalUnlock(hmem);
                if (SetClipboardData(CF_TEXT, hmem) != (HANDLE)0) {
                    HANDLE hu = GetClipboardData(CF_UNICODETEXT);
                    if (hu) {
                        const WCHAR *wp = (const WCHAR *)GlobalLock(hu);
                        int match = 1;
                        for (DWORD i = 0U; i <= n; ++i) {
                            if (wp[i] != (WCHAR)(uint8_t)url[i]) { match = 0; break; }
                        }
                        GlobalUnlock(hu);
                        if (match) clip_ok = 1;
                    }
                }
            }
        }
        CloseClipboard();
    }

    int all_ok = (http_status == 200 && doc.Title[0] != '\0' && doc.LinkCount >= 2U &&
                  cache_ok && sha256_ok && clip_ok);

    puts_raw(all_ok ? "[M57_BROWSER] PASS " : "[M57_BROWSER] FAIL ");
    puts_raw("http="); put_dec((uint32_t)http_status);
    puts_raw(" title=\""); puts_raw(doc.Title); puts_raw("\"");
    puts_raw(" links="); put_dec(doc.LinkCount);
    puts_raw(" cache_lfn="); puts_raw(cache_ok ? "1" : "0");
    puts_raw(" sha256="); puts_raw(sha256_ok ? "1" : "0");
    puts_raw(" clip="); puts_raw(clip_ok ? "1\r\n" : "0\r\n");

    ExitProcess(all_ok ? 0U : 1U);
}
