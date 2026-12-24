/* ============================================================================
 * Apex OS Milestone 56 — ADVAPI32.DLL (Ring 3 CryptoAPI, RtlGenRandom & Reg)
 *
 * Exports:
 *   SystemFunction036 (RtlGenRandom backed by kernel CSPRNG 0x2024)
 *   CryptAcquireContextA / CryptAcquireContextW / CryptGenRandom / CryptReleaseContext
 *   GetUserNameA / GetUserNameW
 *   RegOpenKeyExA / RegOpenKeyExW / RegQueryValueExA / RegQueryValueExW / RegCloseKey
 * ============================================================================ */
#include <stdint.h>

#define SYSCALL64_CSPRNG_GEN    0x2024ULL
#define STATUS_SUCCESS          ((int32_t)0x00000000)
#define ERROR_SUCCESS           0L
#define ERROR_FILE_NOT_FOUND    2L
#define ERROR_INVALID_PARAMETER 87L
#define PROV_HANDLE_MAGIC       ((uint64_t)0xA9E5C001ULL)

typedef int32_t   LONG;
typedef int32_t   NTSTATUS;
typedef uint32_t  DWORD;
typedef uint32_t  ULONG;
typedef int       BOOL;
typedef uint16_t  WCHAR;
typedef const char  *LPCSTR;
typedef const WCHAR *LPCWSTR;
typedef void     *HKEY;
typedef void     *HINSTANCE;

static inline uint64_t apex_syscall2(uint64_t num, uint64_t a0, uint64_t a1) {
    uint64_t ret;
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret)
        : "a"(num), "r"(r10), "r"(rdx)
        : "rcx", "r11", "memory"
    );
    return ret;
}

__declspec(dllexport) BOOL __stdcall SystemFunction036(void *RandomBuffer, ULONG RandomBufferLength) {
    if (!RandomBuffer || RandomBufferLength == 0U) return 0;
    uint8_t *p = (uint8_t *)RandomBuffer;
    ULONG off = 0U;
    while (off < RandomBufferLength) {
        ULONG chunk = RandomBufferLength - off;
        if (chunk > 4096U) chunk = 4096U;
        if ((NTSTATUS)apex_syscall2(SYSCALL64_CSPRNG_GEN, (uint64_t)(uintptr_t)(p + off), (uint64_t)chunk) != STATUS_SUCCESS) {
            return 0;
        }
        off += chunk;
    }
    return 1;
}

__declspec(dllexport) BOOL __stdcall CryptAcquireContextA(
    uint64_t *phProv, LPCSTR szContainer, LPCSTR szProvider, DWORD dwProvType, DWORD dwFlags) {
    (void)szContainer; (void)szProvider; (void)dwProvType; (void)dwFlags;
    if (!phProv) return 0;
    *phProv = PROV_HANDLE_MAGIC;
    return 1;
}

__declspec(dllexport) BOOL __stdcall CryptAcquireContextW(
    uint64_t *phProv, LPCWSTR szContainer, LPCWSTR szProvider, DWORD dwProvType, DWORD dwFlags) {
    (void)szContainer; (void)szProvider; (void)dwProvType; (void)dwFlags;
    if (!phProv) return 0;
    *phProv = PROV_HANDLE_MAGIC;
    return 1;
}

__declspec(dllexport) BOOL __stdcall CryptGenRandom(uint64_t hProv, DWORD dwLen, uint8_t *pbBuffer) {
    (void)hProv;
    return SystemFunction036(pbBuffer, dwLen);
}

__declspec(dllexport) BOOL __stdcall CryptReleaseContext(uint64_t hProv, DWORD dwFlags) {
    (void)dwFlags;
    return (hProv == PROV_HANDLE_MAGIC) ? 1 : 0;
}

__declspec(dllexport) BOOL __stdcall GetUserNameA(char *lpBuffer, DWORD *pcbBuffer) {
    static const char user[] = "ApexUser";
    DWORD needed = (DWORD)sizeof(user);
    if (!pcbBuffer) return 0;
    if (!lpBuffer || *pcbBuffer < needed) {
        *pcbBuffer = needed;
        return 0;
    }
    for (DWORD i = 0U; i < needed; ++i) lpBuffer[i] = user[i];
    *pcbBuffer = needed;
    return 1;
}

__declspec(dllexport) BOOL __stdcall GetUserNameW(WCHAR *lpBuffer, DWORD *pcbBuffer) {
    static const char user[] = "ApexUser";
    DWORD needed = (DWORD)sizeof(user);
    if (!pcbBuffer) return 0;
    if (!lpBuffer || *pcbBuffer < needed) {
        *pcbBuffer = needed;
        return 0;
    }
    for (DWORD i = 0U; i < needed; ++i) lpBuffer[i] = (WCHAR)(uint8_t)user[i];
    *pcbBuffer = needed;
    return 1;
}

__declspec(dllexport) LONG __stdcall RegOpenKeyExA(
    HKEY hKey, LPCSTR lpSubKey, DWORD ulOptions, DWORD samDesired, HKEY *phkResult) {
    (void)hKey; (void)lpSubKey; (void)ulOptions; (void)samDesired;
    if (!phkResult) return ERROR_INVALID_PARAMETER;
    *phkResult = (HKEY)(uintptr_t)0x52454731ULL;
    return ERROR_SUCCESS;
}

__declspec(dllexport) LONG __stdcall RegOpenKeyExW(
    HKEY hKey, LPCWSTR lpSubKey, DWORD ulOptions, DWORD samDesired, HKEY *phkResult) {
    (void)hKey; (void)lpSubKey; (void)ulOptions; (void)samDesired;
    if (!phkResult) return ERROR_INVALID_PARAMETER;
    *phkResult = (HKEY)(uintptr_t)0x52454731ULL;
    return ERROR_SUCCESS;
}

__declspec(dllexport) LONG __stdcall RegQueryValueExA(
    HKEY hKey, LPCSTR lpValueName, DWORD *lpReserved, DWORD *lpType, uint8_t *lpData, DWORD *lpcbData) {
    (void)hKey; (void)lpValueName; (void)lpReserved; (void)lpType; (void)lpData; (void)lpcbData;
    return ERROR_FILE_NOT_FOUND;
}

__declspec(dllexport) LONG __stdcall RegQueryValueExW(
    HKEY hKey, LPCWSTR lpValueName, DWORD *lpReserved, DWORD *lpType, uint8_t *lpData, DWORD *lpcbData) {
    (void)hKey; (void)lpValueName; (void)lpReserved; (void)lpType; (void)lpData; (void)lpcbData;
    return ERROR_FILE_NOT_FOUND;
}

__declspec(dllexport) LONG __stdcall RegCloseKey(HKEY hKey) {
    (void)hKey;
    return ERROR_SUCCESS;
}

static int32_t adv32_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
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

__declspec(dllexport) LONG __stdcall RegNotifyChangeKeyValue(
    HKEY hKey, BOOL bWatchSubtree, DWORD dwNotifyFilter, void *hEvent, BOOL fAsynchronous) {
    (void)hKey; (void)bWatchSubtree; (void)dwNotifyFilter; (void)hEvent; (void)fAsynchronous;
    uint64_t tid = 0ULL;
    __asm__ __volatile__ ("movq %%gs:0x48, %0" : "=r"(tid));
    const char *kpath = "HKLM\\SOFTWARE\\PARAGON";
    int32_t st = adv32_syscall4(0x206EULL, 0ULL, (uint64_t)(uintptr_t)kpath, tid ? tid : 1ULL, 0ULL);
    return (st >= 0) ? ERROR_SUCCESS : 87;
}

BOOL __stdcall DllMain(HINSTANCE hinst, DWORD reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}
