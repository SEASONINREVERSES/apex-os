/*
 * Apex OS Milestone 38 (0.4.9): Standalone PE32+ SHLWAPI.DLL
 * Original MIT implementation conforming to the Win32/Wine shlwapi.dll ABI.
 * Compiled with x86_64-w64-mingw32-gcc -shared -nostdlib -fno-builtin:
 * zero Linux/POSIX/libwine runtime dependencies.
 */
#include <stdint.h>
#include <stddef.h>

#define APEX_HOST_BUILD 1
#include "apex_wine_m38.h"
#include "../../lib/apex_compat/wine_dll_m38.c"

__declspec(dllexport)
const char *__attribute__((ms_abi)) PathFindFileNameA(const char *path) {
    return ApexShlwapiPathFindFileNameA(path);
}

__declspec(dllexport)
const char *__attribute__((ms_abi)) PathFindExtensionA(const char *path) {
    return ApexShlwapiPathFindExtensionA(path);
}

__declspec(dllexport)
int32_t __attribute__((ms_abi)) PathRemoveFileSpecA(char *path) {
    return ApexShlwapiPathRemoveFileSpecA(path) ? 1 : 0;
}

__declspec(dllexport)
char *__attribute__((ms_abi)) PathCombineA(char *dst, const char *dir, const char *file) {
    return ApexShlwapiPathCombineA(dst, dir, file);
}

__declspec(dllexport)
int32_t __attribute__((ms_abi)) PathCanonicalizeA(char *dst, const char *src) {
    return ApexShlwapiPathCanonicalizeA(dst, src) ? 1 : 0;
}

__declspec(dllexport)
int32_t __attribute__((ms_abi)) PathIsRelativeA(const char *path) {
    return ApexShlwapiPathIsRelativeA(path) ? 1 : 0;
}

__declspec(dllexport)
int32_t __attribute__((ms_abi)) PathMatchSpecA(const char *file, const char *spec) {
    return ApexShlwapiPathMatchSpecA(file, spec) ? 1 : 0;
}

__declspec(dllexport)
const char *__attribute__((ms_abi)) StrStrIA(const char *haystack, const char *needle) {
    return ApexShlwapiStrStrIA(haystack, needle);
}

__declspec(dllexport)
const char *__attribute__((ms_abi)) StrChrIA(const char *str, char ch) {
    return ApexShlwapiStrChrIA(str, ch);
}

__declspec(dllexport)
int32_t __attribute__((ms_abi)) StrToIntExA(const char *str, uint32_t flags, int32_t *out_val) {
    return ApexShlwapiStrToIntExA(str, flags, out_val) ? 1 : 0;
}

int32_t __attribute__((ms_abi)) DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst;
    (void)reason;
    (void)reserved;
    return 1;
}
