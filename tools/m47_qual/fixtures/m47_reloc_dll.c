#include <windows.h>
#include <stdint.h>

#ifndef RELOC_TAG
#define RELOC_TAG 0xA1U
#endif

static uint32_t g_secret_val = 0x47000000U | RELOC_TAG;
/* Global pointer initialized to address of global -> emits DIR64 relocation */
static uint32_t *g_secret_ptr = &g_secret_val;

static uint32_t helper_fn(uint32_t x) {
    return (*g_secret_ptr) + x;
}

/* Global function pointer -> emits DIR64 relocation */
static uint32_t (*g_fn_ptr)(uint32_t) = helper_fn;

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst;
    (void)reason;
    (void)reserved;
    return TRUE;
}

__declspec(dllexport) uint32_t m47_reloc_eval(uint32_t x) {
    return g_fn_ptr(x);
}
