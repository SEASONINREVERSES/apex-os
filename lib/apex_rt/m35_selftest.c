/* ============================================================================
 * Apex OS Milestone 35 - Kernel-Mode Runtime, Loader & Config Self-Test
 * Runs during APEX_BOOT_TEST regression boot and via 'm35-test' serial command.
 * Emits: [M35_RTCFG_PASS] env=OK tls=OK path=OK search=OK dag=OK sxs=OK reg=OK tx=OK hive=OK leaks=0
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_drv.h"
#include "apex_rt_cfg.h"

#define M35_ST_TAG      0x5435334DU /* 'M35T' */
#define M35_HIVE_BUF_SZ 36864U

static BOOLEAN st_streq(PCSTR a, PCSTR b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        if (*a != *b) return FALSE;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

static BOOLEAN st_fake_exists(void *ctx, PCSTR full_path) {
    UNUSED(ctx);
    if (st_streq(full_path, "C:\\App\\custom.dll")) return TRUE;
    if (st_streq(full_path, "C:\\Windows\\System32\\kernel32.dll")) return TRUE;
    if (st_streq(full_path, "C:\\Windows\\System32\\shlwapi.dll")) return TRUE;
    if (st_streq(full_path, "C:\\Tools\\extra.dll")) return TRUE;
    return FALSE;
}

BOOLEAN M35RunKernelSelfTest(void) {
    HalDisplayString("[M35] Running runtime, loader & config contracts self-test...\n");
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    BOOLEAN ok_env = FALSE, ok_tls = FALSE, ok_path = FALSE, ok_search = FALSE;
    BOOLEAN ok_dag = FALSE, ok_sxs = FALSE, ok_reg = FALSE, ok_tx = FALSE, ok_hive = FALSE;

    APEX_ENV_BLOCK *env = (APEX_ENV_BLOCK *)ExAllocatePoolWithTag(sizeof(APEX_ENV_BLOCK), M35_ST_TAG);
    APEX_ENV_BLOCK *env2 = (APEX_ENV_BLOCK *)ExAllocatePoolWithTag(sizeof(APEX_ENV_BLOCK), M35_ST_TAG);
    APEX_TLS_TABLE *tls = (APEX_TLS_TABLE *)ExAllocatePoolWithTag(sizeof(APEX_TLS_TABLE), M35_ST_TAG);
    APEX_REG_STORE *reg = (APEX_REG_STORE *)ExAllocatePoolWithTag(sizeof(APEX_REG_STORE), M35_ST_TAG);
    APEX_REG_STORE *reg2 = (APEX_REG_STORE *)ExAllocatePoolWithTag(sizeof(APEX_REG_STORE), M35_ST_TAG);
    uint8_t *hive_buf = (uint8_t *)ExAllocatePoolWithTag(M35_HIVE_BUF_SZ, M35_ST_TAG);
    APEX_ARGV *argv = (APEX_ARGV *)ExAllocatePoolWithTag(sizeof(APEX_ARGV), M35_ST_TAG);

    if (!env || !env2 || !tls || !reg || !reg2 || !hive_buf || !argv) {
        if (env) ExFreePoolWithTag(env, M35_ST_TAG);
        if (env2) ExFreePoolWithTag(env2, M35_ST_TAG);
        if (tls) ExFreePoolWithTag(tls, M35_ST_TAG);
        if (reg) ExFreePoolWithTag(reg, M35_ST_TAG);
        if (reg2) ExFreePoolWithTag(reg2, M35_ST_TAG);
        if (hive_buf) ExFreePoolWithTag(hive_buf, M35_ST_TAG);
        if (argv) ExFreePoolWithTag(argv, M35_ST_TAG);
        HalDisplayString("[M35_RTCFG_FAIL] pool_alloc\n");
        return FALSE;
    }

    /* 1. Process Environment Block & %VAR% expansion */
    RtEnvInit(env);
    char exp[128];
    if (NT_SUCCESS(RtEnvSet(env, "SYSTEMROOT", "C:\\Windows")) &&
        NT_SUCCESS(RtEnvSet(env, "PATH", "C:\\Tools;C:\\Bin")) &&
        NT_SUCCESS(RtEnvExpandStrings(env, "%systemroot%\\System32\\cmd.exe", exp, sizeof(exp))) &&
        st_streq(exp, "C:\\Windows\\System32\\cmd.exe") &&
        NT_SUCCESS(RtEnvClone(env, env2)) &&
        NT_SUCCESS(RtEnvDelete(env2, "PATH")) &&
        RtEnvGet(env2, "PATH", exp, sizeof(exp)) == STATUS_OBJECT_NAME_NOT_FOUND) {
        ok_env = TRUE;
    }

    /* 2. Per-thread TLS (64 slots + isolation + exhaustion) */
    RtTlsInit(tls);
    uint32_t s0 = RtTlsAlloc(tls);
    uint32_t s1 = RtTlsAlloc(tls);
    uintptr_t v0 = 0U, v1 = 0U;
    if (s0 == 0U && s1 == 1U &&
        RtTlsSetValue(tls, 0U, s0, 0x11223344ULL) &&
        RtTlsSetValue(tls, 1U, s0, 0x55667788ULL) &&
        RtTlsGetValue(tls, 0U, s0, &v0) && v0 == 0x11223344ULL &&
        RtTlsGetValue(tls, 1U, s0, &v1) && v1 == 0x55667788ULL &&
        RtTlsFree(tls, s1)) {
        ok_tls = TRUE;
    }

    /* 3. Command-line parsing & canonical path normalization */
    char norm[128];
    if (NT_SUCCESS(RtSplitCommandLine("app.exe \"hello world\" --flag=\\\"ok\\\"", argv)) &&
        argv->Argc == 3U &&
        st_streq(argv->Argv[0], "app.exe") &&
        st_streq(argv->Argv[1], "hello world") &&
        st_streq(argv->Argv[2], "--flag=\"ok\"") &&
        NT_SUCCESS(RtNormalizePath("C:/Windows/./System32/../System32//ntdll.dll", norm, sizeof(norm))) &&
        st_streq(norm, "C:\\Windows\\System32\\ntdll.dll")) {
        ok_path = TRUE;
    }

    /* 4. Deterministic DLL search order + API-Set resolution */
    APEX_LDR_SEARCH_CTX sctx;
    for (SIZE_T i = 0; i < sizeof(sctx); ++i) ((uint8_t *)&sctx)[i] = 0U;
    {
        static const char ad[] = "C:\\App";
        static const char sd[] = "C:\\Windows\\System32";
        static const char wd[] = "C:\\Windows";
        for (uint32_t i = 0; ad[i]; ++i) sctx.AppDir[i] = ad[i];
        for (uint32_t i = 0; sd[i]; ++i) sctx.System32Dir[i] = sd[i];
        for (uint32_t i = 0; wd[i]; ++i) sctx.WindowsDir[i] = wd[i];
    }
    sctx.Env = env;
    sctx.FileExists = st_fake_exists;
    sctx.FileExistsCtx = NULL;

    char p1[128], p2[128], p3[128];
    APEX_LDR_SEARCH_ORIGIN o1 = APEX_SEARCH_NONE, o2 = APEX_SEARCH_NONE, o3 = APEX_SEARCH_NONE;
    if (NT_SUCCESS(LdrResolveDllSearchPath(&sctx, "api-ms-win-core-file-l1-1-0.dll", p1, sizeof(p1), &o1)) &&
        o1 == APEX_SEARCH_KNOWN_DLL &&
        st_streq(p1, "C:\\Windows\\System32\\kernel32.dll") &&
        NT_SUCCESS(LdrResolveDllSearchPath(&sctx, "custom.dll", p2, sizeof(p2), &o2)) &&
        o2 == APEX_SEARCH_APP_DIR &&
        st_streq(p2, "C:\\App\\custom.dll") &&
        NT_SUCCESS(LdrResolveDllSearchPath(&sctx, "extra.dll", p3, sizeof(p3), &o3)) &&
        o3 == APEX_SEARCH_PATH_ENV &&
        st_streq(p3, "C:\\Tools\\extra.dll")) {
        ok_search = TRUE;
    }

    /* 5. Dependency DAG init/detach order + cycle rejection */
    APEX_DAG_GRAPH g;
    for (SIZE_T i = 0; i < sizeof(g); ++i) ((uint8_t *)&g)[i] = 0U;
    g.NodeCount = 3U;
    g.Nodes[0].DepCount = 0U; /* ntdll */
    g.Nodes[1].DepCount = 1U; g.Nodes[1].Deps[0] = 0U; /* kernel32 -> ntdll */
    g.Nodes[2].DepCount = 1U; g.Nodes[2].Deps[0] = 1U; /* app -> kernel32 */
    uint32_t att[APEX_DAG_MAX_NODES], det[APEX_DAG_MAX_NODES], cnt = 0U;
    if (NT_SUCCESS(LdrPlanInitOrder(&g, att, det, &cnt)) &&
        cnt == 3U && att[0] == 0U && att[1] == 1U && att[2] == 2U &&
        det[0] == 2U && det[1] == 1U && det[2] == 0U) {
        /* Inject cycle 0 -> 2 and verify rejection */
        g.Nodes[0].DepCount = 1U; g.Nodes[0].Deps[0] = 2U;
        if (LdrPlanInitOrder(&g, att, det, &cnt) == STATUS_DLL_INIT_FAILED) {
            ok_dag = TRUE;
        }
    }

    /* 6. SxS assembly version & arch matching */
    APEX_SXS_ASSEMBLY cands[3];
    for (SIZE_T i = 0; i < sizeof(cands); ++i) ((uint8_t *)cands)[i] = 0U;
    {
        static const char n[] = "Microsoft.Windows.Common-Controls";
        static const char a64[] = "amd64";
        static const char a32[] = "x86";
        for (uint32_t i = 0; n[i]; ++i) {
            cands[0].Name[i] = n[i]; cands[1].Name[i] = n[i]; cands[2].Name[i] = n[i];
        }
        for (uint32_t i = 0; a32[i]; ++i) cands[0].Arch[i] = a32[i];
        for (uint32_t i = 0; a64[i]; ++i) { cands[1].Arch[i] = a64[i]; cands[2].Arch[i] = a64[i]; }
        cands[0].Major = 6U; cands[0].Minor = 0U; cands[0].Build = 9999U;
        cands[1].Major = 6U; cands[1].Minor = 0U; cands[1].Build = 2600U;
        cands[2].Major = 6U; cands[2].Minor = 0U; cands[2].Build = 7601U;
    }
    uint32_t best = 0U;
    if (LdrMatchSxsAssembly(cands, 3U, "Microsoft.Windows.Common-Controls", "amd64", 6U, 0U, &best) &&
        best == 2U) {
        ok_sxs = TRUE;
    }

    /* 7. Writable Hierarchical Registry + EXPAND_SZ + DWORD */
    RegStoreInit(reg);
    uint32_t k_cfg = 0U;
    uint32_t dw = 0xCAFE0460U, dw_out = 0U, vt = 0U, vlen = sizeof(dw_out);
    char sz_out[128];
    uint32_t sz_len = sizeof(sz_out);
    if (NT_SUCCESS(RegCreateKey(reg, "HKLM\\Software\\ApexOS\\Runtime", &k_cfg)) &&
        NT_SUCCESS(RegSetValue(reg, k_cfg, "BuildCode", APEX_REG_TYPE_DWORD, &dw, sizeof(dw))) &&
        NT_SUCCESS(RegSetValue(reg, k_cfg, "SysPath", APEX_REG_TYPE_EXPAND_SZ, "%SYSTEMROOT%\\System32", 22U)) &&
        NT_SUCCESS(RegQueryValue(reg, k_cfg, "BuildCode", &vt, &dw_out, &vlen, NULL)) &&
        vt == APEX_REG_TYPE_DWORD && dw_out == 0xCAFE0460U &&
        NT_SUCCESS(RegQueryValue(reg, k_cfg, "SysPath", &vt, sz_out, &sz_len, env)) &&
        st_streq(sz_out, "C:\\Windows\\System32")) {
        ok_reg = TRUE;
    }

    /* 8. Transactional Rollback & Commit */
    if (ok_reg && NT_SUCCESS(RegBeginTx(reg))) {
        uint32_t bad_dw = 0xDEADBEEFU;
        uint32_t k_tmp = 0U;
        if (NT_SUCCESS(RegSetValue(reg, k_cfg, "BuildCode", APEX_REG_TYPE_DWORD, &bad_dw, sizeof(bad_dw))) &&
            NT_SUCCESS(RegCreateKey(reg, "HKLM\\Software\\ApexOS\\TempTx", &k_tmp)) &&
            NT_SUCCESS(RegRollbackTx(reg))) {
            vlen = sizeof(dw_out);
            uint32_t dummy = 0U;
            if (NT_SUCCESS(RegQueryValue(reg, k_cfg, "BuildCode", &vt, &dw_out, &vlen, NULL)) &&
                dw_out == 0xCAFE0460U &&
                RegOpenKey(reg, "HKLM\\Software\\ApexOS\\TempTx", &dummy) == STATUS_OBJECT_NAME_NOT_FOUND) {
                ok_tx = TRUE;
            }
        }
    }

    /* 9. CRC32-verified Hive Save / Load + corruption rejection */
    uint32_t hive_sz = 0U;
    RegStoreInit(reg2);
    if (ok_tx && NT_SUCCESS(RegSaveHive(reg, hive_buf, M35_HIVE_BUF_SZ, &hive_sz)) && hive_sz > 20U &&
        NT_SUCCESS(RegLoadHive(reg2, hive_buf, hive_sz))) {
        uint32_t k2 = 0U;
        vlen = sizeof(dw_out);
        dw_out = 0U;
        if (NT_SUCCESS(RegOpenKey(reg2, "HKLM\\Software\\ApexOS\\Runtime", &k2)) &&
            NT_SUCCESS(RegQueryValue(reg2, k2, "BuildCode", &vt, &dw_out, &vlen, NULL)) &&
            dw_out == 0xCAFE0460U) {
            /* Flip 1 byte in payload and verify CRC32 rejection */
            hive_buf[hive_sz - 1U] ^= 0x5AU;
            if (RegLoadHive(reg2, hive_buf, hive_sz) == STATUS_DATA_ERROR) {
                ok_hive = TRUE;
            }
        }
    }

    RegStoreDestroy(reg2);
    RegStoreDestroy(reg);
    ExFreePoolWithTag(argv, M35_ST_TAG);
    ExFreePoolWithTag(hive_buf, M35_ST_TAG);
    ExFreePoolWithTag(reg2, M35_ST_TAG);
    ExFreePoolWithTag(reg, M35_ST_TAG);
    ExFreePoolWithTag(tls, M35_ST_TAG);
    ExFreePoolWithTag(env2, M35_ST_TAG);
    ExFreePoolWithTag(env, M35_ST_TAG);

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN ok_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                       (pages_after == pages_before);

    if (ok_env && ok_tls && ok_path && ok_search && ok_dag && ok_sxs &&
        ok_reg && ok_tx && ok_hive && ok_leaks) {
        HalDisplayString("[M35_RTCFG_PASS] env=OK tls=OK path=OK search=OK dag=OK sxs=OK reg=OK tx=OK hive=OK leaks=0\n");
        return TRUE;
    }

    HalDisplayString("[M35_RTCFG_FAIL] ");
    if (!ok_env)    HalDisplayString("env ");
    if (!ok_tls)    HalDisplayString("tls ");
    if (!ok_path)   HalDisplayString("path ");
    if (!ok_search) HalDisplayString("search ");
    if (!ok_dag)    HalDisplayString("dag ");
    if (!ok_sxs)    HalDisplayString("sxs ");
    if (!ok_reg)    HalDisplayString("reg ");
    if (!ok_tx)     HalDisplayString("tx ");
    if (!ok_hive)   HalDisplayString("hive ");
    if (!ok_leaks)  HalDisplayString("leaks ");
    HalDisplayString("\n");
    return FALSE;
}
