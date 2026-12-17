#include <windows.h>
#include <stdint.h>
#include <stdio.h>

typedef uint32_t (*m47_lfn_add_fn)(uint32_t, uint32_t);
typedef uint32_t (*m47_huge_verify_fn)(uint32_t *);
typedef uint32_t (*m47_reloc_eval_fn)(uint32_t);
typedef uint32_t (*m47_tls_verify_fn)(uint32_t *, uint32_t *);
typedef int (*m47_unwind_cb_t)(void *, uint64_t);
typedef int (*m47_unwind_trampoline_fn)(m47_unwind_cb_t, void *, uint64_t);

typedef struct _UNWIND_CHECK_CTX {
    uint64_t exe_base;
    uint64_t dll_base;
    int      saw_exe_frame0;
    int      saw_dll_frame1;
    int      saw_exe_frame2;
    int      steps;
} UNWIND_CHECK_CTX;

static __attribute__((noinline))
int m47_unwind_callback(void *arg, uint64_t cookie) {
    UNWIND_CHECK_CTX *u = (UNWIND_CHECK_CTX *)arg;
    if (cookie == 0ULL) return -1;

    CONTEXT ctx;
    RtlCaptureContext(&ctx);

    for (int step = 0; step < 8; ++step) {
        DWORD64 img_base = 0ULL;
        PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(ctx.Rip, &img_base, NULL);
        if (!rf || img_base == 0ULL) {
            break;
        }
        if (step == 0 && img_base == u->exe_base) {
            u->saw_exe_frame0 = 1;
        } else if (img_base == u->dll_base) {
            u->saw_dll_frame1 = 1;
        } else if (u->saw_dll_frame1 && img_base == u->exe_base) {
            u->saw_exe_frame2 = 1;
            u->steps = step + 1;
            break;
        }
        PVOID handler_data = NULL;
        DWORD64 establisher = 0ULL;
        RtlVirtualUnwind(0U /* UNW_FLAG_NHANDLER */,
                         img_base,
                         ctx.Rip,
                         rf,
                         &ctx,
                         &handler_data,
                         &establisher,
                         NULL);
        u->steps = step + 1;
        if (ctx.Rip == 0ULL) break;
    }
    return (u->saw_exe_frame0 && u->saw_dll_frame1 && u->saw_exe_frame2) ? 47 : -2;
}

static int test_t01_lfn_and_antishadow(void) {
    HMODULE hK32Base = GetModuleHandleA("kernel32.dll");
    HMODULE hK32Load = LoadLibraryA("kernel32.dll");
    if (!hK32Base || !hK32Load || hK32Base != hK32Load) {
        printf("[M47_QUAL] FAIL M47-T01 anti-shadow kernel32 base=%p load=%p\n",
               (void *)hK32Base, (void *)hK32Load);
        return 0;
    }
    FreeLibrary(hK32Load);

    HMODULE hLfn = LoadLibraryA("libm47_long_helper-1.0.dll");
    if (!hLfn) {
        printf("[M47_QUAL] FAIL M47-T01 LoadLibraryA(LFN) err=%lu\n",
               (unsigned long)GetLastError());
        return 0;
    }
    /* Case-insensitive repeat load must return the same module handle */
    HMODULE hLfnCi = LoadLibraryA("LIBM47_LONG_HELPER-1.0.DLL");
    if (hLfnCi != hLfn) {
        printf("[M47_QUAL] FAIL M47-T01 case-insensitive handle mismatch %p vs %p\n",
               (void *)hLfn, (void *)hLfnCi);
        if (hLfnCi) FreeLibrary(hLfnCi);
        FreeLibrary(hLfn);
        return 0;
    }
    m47_lfn_add_fn add_fn = (m47_lfn_add_fn)GetProcAddress(hLfn, "m47_lfn_add");
    uint32_t val = add_fn ? add_fn(10U, 20U) : 0U;
    FreeLibrary(hLfnCi);
    FreeLibrary(hLfn);
    if (!add_fn || val != (10U + 20U + 0x47U + 1U)) {
        printf("[M47_QUAL] FAIL M47-T01 m47_lfn_add=%u\n", (unsigned)val);
        return 0;
    }
    printf("[M47_QUAL] PASS M47-T01 lfn_lookup=1 case_insensitive=1 anti_shadow=1 val=0x%x\n",
           (unsigned)val);
    return 1;
}

static int test_t02_huge_34mib(void) {
    HMODULE hHuge = LoadLibraryA("libm47_huge_34mib-1.0.dll");
    if (!hHuge) {
        printf("[M47_QUAL] FAIL M47-T02 LoadLibraryA(34MiB) err=%lu\n",
               (unsigned long)GetLastError());
        return 0;
    }
    m47_huge_verify_fn vfn = (m47_huge_verify_fn)GetProcAddress(hHuge, "m47_huge_verify");
    uint32_t payload_bytes = 0U;
    uint32_t rc = vfn ? vfn(&payload_bytes) : 99U;
    FreeLibrary(hHuge);
    if (!vfn || rc != 0x47340000U || payload_bytes < (34U * 1024U * 1024U)) {
        printf("[M47_QUAL] FAIL M47-T02 verify rc=0x%x bytes=%u\n",
               (unsigned)rc, (unsigned)payload_bytes);
        return 0;
    }
    printf("[M47_QUAL] PASS M47-T02 huge_dll_bytes=%u base=%p\n",
           (unsigned)payload_bytes, (void *)hHuge);
    return 1;
}

static int test_t03_reloc_and_fixed_refusal(void) {
    HMODULE hAlpha = LoadLibraryA("libm47_reloc_alpha-1.0.dll");
    if (!hAlpha) {
        printf("[M47_QUAL] FAIL M47-T03 alpha load err=%lu\n",
               (unsigned long)GetLastError());
        return 0;
    }
    HMODULE hBeta = LoadLibraryA("libm47_reloc_beta-1.0.dll");
    if (!hBeta) {
        printf("[M47_QUAL] FAIL M47-T03 beta rebase load err=%lu\n",
               (unsigned long)GetLastError());
        FreeLibrary(hAlpha);
        return 0;
    }
    if (hAlpha == hBeta) {
        printf("[M47_QUAL] FAIL M47-T03 alpha==beta=%p\n", (void *)hAlpha);
        FreeLibrary(hBeta);
        FreeLibrary(hAlpha);
        return 0;
    }

    m47_reloc_eval_fn fnA = (m47_reloc_eval_fn)GetProcAddress(hAlpha, "m47_reloc_eval");
    m47_reloc_eval_fn fnB = (m47_reloc_eval_fn)GetProcAddress(hBeta,  "m47_reloc_eval");
    uint32_t vA = fnA ? fnA(5U) : 0U;
    uint32_t vB = fnB ? fnB(7U) : 0U;

    int alpha_at_pref = ((uint64_t)(uintptr_t)hAlpha == 0x142000000ULL) ? 1 : 0;
    /* While alpha occupies preferred ImageBase 0x142000000, fixed-base DLL must be refused */
    HMODULE hFixed = LoadLibraryA("libm47_fixed_conflict.dll");
    int fixed_refused = (hFixed == NULL) ? 1 : 0;
    if (hFixed) FreeLibrary(hFixed);

    FreeLibrary(hBeta);
    FreeLibrary(hAlpha);

    if (vA != (0x470000A1U + 5U) || vB != (0x470000B2U + 7U) || (alpha_at_pref && !fixed_refused)) {
        printf("[M47_QUAL] FAIL M47-T03 vA=0x%x vB=0x%x alpha_at_pref=%d fixed_refused=%d\n",
               (unsigned)vA, (unsigned)vB, alpha_at_pref, fixed_refused);
        return 0;
    }
    printf("[M47_QUAL] PASS M47-T03 alpha=%p beta=%p rebased=1 alpha_at_pref=%d fixed_refused=%d\n",
           (void *)hAlpha, (void *)hBeta, alpha_at_pref, fixed_refused);
    return 1;
}

static int test_t04_tls_and_dllmain(void) {
    HMODULE hTls = LoadLibraryA("libm47_tls_lifecycle-1.0.dll");
    if (!hTls) {
        printf("[M47_QUAL] FAIL M47-T04 LoadLibraryA(TLS) err=%lu\n",
               (unsigned long)GetLastError());
        return 0;
    }
    m47_tls_verify_fn fn = (m47_tls_verify_fn)GetProcAddress(hTls, "m47_tls_verify");
    uint32_t cb_att = 0U, dm_att = 0U;
    uint32_t rc = fn ? fn(&cb_att, &dm_att) : 99U;
    FreeLibrary(hTls);
    if (!fn || rc != 0x47715000U) {
        printf("[M47_QUAL] FAIL M47-T04 tls_verify rc=0x%x cb=%u dm=%u\n",
               (unsigned)rc, (unsigned)cb_att, (unsigned)dm_att);
        return 0;
    }
    printf("[M47_QUAL] PASS M47-T04 tls_dir9=1 cb_attach=%u dllmain_attach=%u\n",
           (unsigned)cb_att, (unsigned)dm_att);
    return 1;
}

static int test_t05_cross_dll_unwind(void) {
    HMODULE hExe = GetModuleHandleA(NULL);
    HMODULE hUnw = LoadLibraryA("libm47_unwind-1.0.dll");
    if (!hExe || !hUnw) {
        printf("[M47_QUAL] FAIL M47-T05 load exe=%p unw=%p\n", (void *)hExe, (void *)hUnw);
        if (hUnw) FreeLibrary(hUnw);
        return 0;
    }
    m47_unwind_trampoline_fn tramp =
        (m47_unwind_trampoline_fn)GetProcAddress(hUnw, "m47_unwind_trampoline");
    UNWIND_CHECK_CTX uctx;
    uctx.exe_base       = (uint64_t)(uintptr_t)hExe;
    uctx.dll_base       = (uint64_t)(uintptr_t)hUnw;
    uctx.saw_exe_frame0 = 0;
    uctx.saw_dll_frame1 = 0;
    uctx.saw_exe_frame2 = 0;
    uctx.steps          = 0;

    int r = tramp ? tramp(m47_unwind_callback, &uctx, 0x12345678ULL) : -1;
    FreeLibrary(hUnw);

    if (!tramp || r != 48 || !uctx.saw_exe_frame0 || !uctx.saw_dll_frame1 || !uctx.saw_exe_frame2) {
        printf("[M47_QUAL] FAIL M47-T05 r=%d f0=%d f1=%d f2=%d steps=%d\n",
               r, uctx.saw_exe_frame0, uctx.saw_dll_frame1, uctx.saw_exe_frame2, uctx.steps);
        return 0;
    }
    printf("[M47_QUAL] PASS M47-T05 cross_dll_unwind=1 steps=%d\n", uctx.steps);
    return 1;
}

static int test_t06_partial_load_rollback(void) {
    HMODULE hFail = LoadLibraryA("libm47_fail_init-1.0.dll");
    if (hFail != NULL) {
        printf("[M47_QUAL] FAIL M47-T06 expected DllMain FALSE refusal, got %p\n", (void *)hFail);
        FreeLibrary(hFail);
        return 0;
    }
    HMODULE hMiss = LoadLibraryA("libm47_nonexistent_missing-9.9.dll");
    if (hMiss != NULL) {
        printf("[M47_QUAL] FAIL M47-T06 expected missing DLL refusal, got %p\n", (void *)hMiss);
        FreeLibrary(hMiss);
        return 0;
    }
    printf("[M47_QUAL] PASS M47-T06 dllmain_false_rollback=1 missing_dll_refused=1\n");
    return 1;
}

int main(void) {
    int ok = 1;
    ok &= test_t01_lfn_and_antishadow();
    ok &= test_t02_huge_34mib();
    ok &= test_t03_reloc_and_fixed_refusal();
    ok &= test_t04_tls_and_dllmain();
    ok &= test_t05_cross_dll_unwind();
    ok &= test_t06_partial_load_rollback();
    if (ok) {
        printf("[M47_QUAL] ALL_PASS 6/6\n");
        fflush(stdout);
        return 0;
    }
    printf("[M47_QUAL] SUITE_FAIL\n");
    fflush(stdout);
    return 1;
}
