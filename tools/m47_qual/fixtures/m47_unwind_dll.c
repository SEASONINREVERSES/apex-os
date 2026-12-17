#include <windows.h>
#include <stdint.h>

typedef int (*m47_unwind_cb_t)(void *ctx, uint64_t cookie);

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst;
    (void)reason;
    (void)reserved;
    return TRUE;
}

/* Non-leaf function with saved frame/nonvolatiles so MinGW-w64 emits .pdata + .xdata UNWIND_INFO */
__declspec(dllexport) __attribute__((noinline))
int m47_unwind_trampoline(m47_unwind_cb_t cb, void *ctx, uint64_t seed) {
    volatile uint64_t guard[8];
    uint64_t acc = seed ^ 0x47554E57494E4400ULL;
    for (int i = 0; i < 8; ++i) {
        guard[i] = acc + (uint64_t)i * 0x1111ULL;
    }
    int r = cb(ctx, guard[3]);
    /* Touch guard after callback so nonvolatile registers stay live across the call */
    if (guard[0] != acc || guard[7] != acc + 7ULL * 0x1111ULL) {
        return -99;
    }
    return r + 1;
}
