/*
 * Apex OS Milestone 38 (0.4.9): Standalone PE32+ VERSION.DLL
 * Original MIT implementation conforming to the Win32/Wine version.dll ABI.
 * Compiled with x86_64-w64-mingw32-gcc -shared -nostdlib -fno-builtin:
 * zero Linux/POSIX/libwine runtime dependencies.
 */
#include <stdint.h>
#include <stddef.h>

#define APEX_HOST_BUILD 1
#include "apex_wine_m38.h"
#include "../../lib/apex_compat/wine_dll_m38.c"

static uint8_t g_VerModuleBlob[1024];
static uint32_t g_VerModuleLen = 0U;

static void ensure_default_blob(void) {
    if (g_VerModuleLen == 0U) {
        g_VerModuleLen = ApexVersionBuildResourceBlob(
            g_VerModuleBlob, (uint32_t)sizeof(g_VerModuleBlob),
            0x00000004U, 0x00090000U,
            0x00000004U, 0x00090000U,
            0x0409U, 0x04B0U,
            "Apex OS", "Apex OS Version Runtime", "0.4.9.0", "Apex OS"
        );
    }
}

__declspec(dllexport)
uint32_t __attribute__((ms_abi)) GetFileVersionInfoSizeA(const char *filename, uint32_t *out_handle) {
    if (out_handle) *out_handle = 0U;
    if (!filename || filename[0] == '\0') return 0U;
    ensure_default_blob();
    return ApexVersionGetInfoSizeFromBuffer(g_VerModuleBlob, g_VerModuleLen, out_handle);
}

__declspec(dllexport)
int32_t __attribute__((ms_abi)) GetFileVersionInfoA(const char *filename, uint32_t handle,
                                                    uint32_t len, void *data) {
    (void)handle;
    if (!filename || filename[0] == '\0' || !data) return 0;
    ensure_default_blob();
    return ApexVersionGetInfoFromBuffer(g_VerModuleBlob, g_VerModuleLen, len, data) ? 1 : 0;
}

__declspec(dllexport)
int32_t __attribute__((ms_abi)) VerQueryValueA(const void *block, const char *sub_block,
                                               const void **out_buf, uint32_t *out_len) {
    uint32_t total_len;
    if (!block) return 0;
    total_len = (uint32_t)(((const uint8_t *)block)[0]) |
                ((uint32_t)(((const uint8_t *)block)[1]) << 8);
    return ApexVersionQueryValueA(block, total_len, sub_block, out_buf, out_len) ? 1 : 0;
}

__declspec(dllexport)
uint32_t __attribute__((ms_abi)) VerLanguageNameA(uint32_t lang_id, char *out_buf, uint32_t buf_cch) {
    return ApexVersionVerLanguageNameA(lang_id, out_buf, buf_cch);
}

int32_t __attribute__((ms_abi)) DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst;
    (void)reason;
    (void)reserved;
    return 1;
}
