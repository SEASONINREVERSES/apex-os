#include <windows.h>
#include <stdint.h>

/* __declspec(thread) emits native PE32+ IMAGE_DIRECTORY_ENTRY_TLS (dir 9) */
static __declspec(thread) uint32_t g_tls_init = 0x47112233U;
static __declspec(thread) uint32_t g_tls_bss  = 0U;

static volatile uint32_t g_tls_cb_attach = 0U;
static volatile uint32_t g_dllmain_attach = 0U;
static volatile uint32_t g_order_seq = 0U;
static volatile uint32_t g_tls_cb_order = 0U;
static volatile uint32_t g_dllmain_order = 0U;

static VOID NTAPI m47_tls_callback(PVOID dll_handle, DWORD reason, PVOID reserved) {
    (void)dll_handle;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_tls_cb_attach++;
        if (g_tls_cb_order == 0U) g_tls_cb_order = ++g_order_seq;
    }
}

/* Register static TLS callback in MinGW-w64 .CRT$XLD section */
__attribute__((section(".CRT$XLD"), used))
PIMAGE_TLS_CALLBACK p_m47_tls_cb = m47_tls_callback;

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_dllmain_attach++;
        if (g_dllmain_order == 0U) g_dllmain_order = ++g_order_seq;
    }
    return TRUE;
}

__declspec(dllexport) uint32_t m47_tls_verify(uint32_t *out_cb_attach, uint32_t *out_dm_attach) {
    if (out_cb_attach) *out_cb_attach = g_tls_cb_attach;
    if (out_dm_attach) *out_dm_attach = g_dllmain_attach;

    if (g_tls_init != 0x47112233U) return 1U;
    if (g_tls_bss != 0U) return 2U;

    g_tls_init += 1U;
    g_tls_bss = 0x47AABBCCU;
    if (g_tls_init != 0x47112234U || g_tls_bss != 0x47AABBCCU) return 3U;

    g_tls_init = 0x47112233U;
    g_tls_bss = 0U;

    if (g_tls_cb_attach == 0U) return 4U;
    if (g_dllmain_attach == 0U) return 5U;
    if (g_tls_cb_order >= g_dllmain_order) return 6U;
    return 0x47715000U;
}
