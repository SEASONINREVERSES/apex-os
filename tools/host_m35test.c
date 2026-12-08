/* ============================================================================
 * Apex OS Milestone 35 - Native Host Verification Suite (M35-T01..T10)
 * Compiled with -Wall -Wextra -Werror -fsanitize=address,undefined in CI.
 * Links lib/apex_rt/rt_cfg.c and lib/apex_ldr/ldr.c.
 * ============================================================================ */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "apex_types.h"
#include "apex_ldr.h"
#include "apex_rt_cfg.h"

/* Tracked host pool shim to catch leaks & tag mismatches */
typedef struct _HOST_ALLOC_HDR {
    SIZE_T Size;
    ULONG  Tag;
} HOST_ALLOC_HDR;

static SIZE_T g_alloc_bytes = 0U;
static SIZE_T g_alloc_count = 0U;
static int    g_checks_passed = 0;
static int    g_checks_failed = 0;

PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    HOST_ALLOC_HDR *hdr = (HOST_ALLOC_HDR *)calloc(1U, sizeof(HOST_ALLOC_HDR) + size);
    if (!hdr) return NULL;
    hdr->Size = size;
    hdr->Tag  = tag;
    g_alloc_bytes += size;
    g_alloc_count++;
    return (PVOID)(hdr + 1);
}

void ExFreePoolWithTag(PVOID ptr, ULONG tag) {
    if (!ptr) return;
    HOST_ALLOC_HDR *hdr = ((HOST_ALLOC_HDR *)ptr) - 1;
    if (hdr->Tag != tag) {
        fprintf(stderr, "[HOST_M35TEST] FAIL: pool tag mismatch expected=0x%08lX got=0x%08lX\n",
                (unsigned long)tag, (unsigned long)hdr->Tag);
        g_checks_failed++;
    }
    g_alloc_bytes -= hdr->Size;
    g_alloc_count--;
    free(hdr);
}

#define CHECK(cond, msg) do { \
    if (cond) { g_checks_passed++; } \
    else { fprintf(stderr, "[HOST_M35TEST] FAIL: %s (line %d)\n", (msg), __LINE__); g_checks_failed++; } \
} while (0)

typedef struct _MOCK_FS {
    const char *Files[12];
    uint32_t    Count;
} MOCK_FS;

static BOOLEAN mock_file_exists(void *ctx, PCSTR full_path) {
    const MOCK_FS *fs = (const MOCK_FS *)ctx;
    for (uint32_t i = 0; i < fs->Count; ++i) {
        if (strcmp(fs->Files[i], full_path) == 0) return TRUE;
    }
    return FALSE;
}

int main(void) {
    /* ======================================================================
     * M35-T01: Process Environment Block (set/get/update/delete/expand/clone)
     * ====================================================================== */
    APEX_ENV_BLOCK env, env_clone;
    RtEnvInit(&env);
    CHECK(NT_SUCCESS(RtEnvSet(&env, "SystemRoot", "C:\\Windows")), "M35-T01: set SystemRoot");
    CHECK(NT_SUCCESS(RtEnvSet(&env, "PATH", "C:\\Tools;C:\\Apps\\Bin")), "M35-T01: set PATH");
    CHECK(NT_SUCCESS(RtEnvSet(&env, "USER", "ApeX")), "M35-T01: set USER");
    CHECK(env.Count == 3U, "M35-T01: env count == 3");

    char buf[256];
    CHECK(NT_SUCCESS(RtEnvGet(&env, "systemroot", buf, sizeof(buf))) &&
          strcmp(buf, "C:\\Windows") == 0, "M35-T01: case-insensitive get");
    CHECK(NT_SUCCESS(RtEnvSet(&env, "SYSTEMROOT", "C:\\ApexWin")), "M35-T01: overwrite case-insensitively");
    CHECK(env.Count == 3U, "M35-T01: overwrite preserves count");
    CHECK(NT_SUCCESS(RtEnvSet(&env, "SYSTEMROOT", "C:\\Windows")), "M35-T01: restore SystemRoot");

    CHECK(NT_SUCCESS(RtEnvExpandStrings(&env, "%systemroot%\\System32\\%USER%_%MISSING%.dat", buf, sizeof(buf))),
          "M35-T01: expand strings");
    CHECK(strcmp(buf, "C:\\Windows\\System32\\ApeX_%MISSING%.dat") == 0,
          "M35-T01: expanded known vars and preserved unknown %MISSING%");

    CHECK(NT_SUCCESS(RtEnvClone(&env, &env_clone)), "M35-T01: clone env");
    CHECK(NT_SUCCESS(RtEnvDelete(&env_clone, "USER")), "M35-T01: delete from clone");
    CHECK(RtEnvGet(&env_clone, "USER", buf, sizeof(buf)) == STATUS_OBJECT_NAME_NOT_FOUND,
          "M35-T01: deleted key absent in clone");
    CHECK(NT_SUCCESS(RtEnvGet(&env, "USER", buf, sizeof(buf))) && strcmp(buf, "ApeX") == 0,
          "M35-T01: original env unaffected by clone delete");

    /* ======================================================================
     * M35-T02: Per-Thread TLS (64 slots, multi-thread isolation, exhaustion)
     * ====================================================================== */
    APEX_TLS_TABLE tls;
    RtTlsInit(&tls);
    uint32_t slots[APEX_TLS_MAX_SLOTS];
    for (uint32_t i = 0; i < APEX_TLS_MAX_SLOTS; ++i) {
        slots[i] = RtTlsAlloc(&tls);
    }
    CHECK(slots[0] == 0U && slots[63] == 63U, "M35-T02: allocated all 64 TLS slots");
    CHECK(RtTlsAlloc(&tls) == APEX_TLS_OUT_OF_INDEXES, "M35-T02: 65th alloc returns TLS_OUT_OF_INDEXES");

    CHECK(RtTlsSetValue(&tls, 0U, 5U, 0xAAAA1111ULL), "M35-T02: set tid 0 slot 5");
    CHECK(RtTlsSetValue(&tls, 3U, 5U, 0xBBBB2222ULL), "M35-T02: set tid 3 slot 5");
    uintptr_t tv0 = 0U, tv3 = 0U;
    CHECK(RtTlsGetValue(&tls, 0U, 5U, &tv0) && tv0 == 0xAAAA1111ULL, "M35-T02: tid 0 value isolated");
    CHECK(RtTlsGetValue(&tls, 3U, 5U, &tv3) && tv3 == 0xBBBB2222ULL, "M35-T02: tid 3 value isolated");

    CHECK(RtTlsFree(&tls, 5U), "M35-T02: free slot 5");
    CHECK(!RtTlsGetValue(&tls, 0U, 5U, &tv0), "M35-T02: get on freed slot fails");
    uint32_t reused = RtTlsAlloc(&tls);
    CHECK(reused == 5U, "M35-T02: freed slot 5 reused deterministically");
    CHECK(RtTlsGetValue(&tls, 0U, 5U, &tv0) && tv0 == 0U, "M35-T02: reused slot zero-initialized");
    RtTlsClearThread(&tls, 3U);
    CHECK(RtTlsGetValue(&tls, 3U, 5U, &tv3) && tv3 == 0U, "M35-T02: ClearThread zeroes thread slots");

    /* ======================================================================
     * M35-T03: Win32 Command-Line Parser & Canonical Path Normalization
     * ====================================================================== */
    APEX_ARGV argv;
    CHECK(NT_SUCCESS(RtSplitCommandLine("\"C:\\Program Files\\app.exe\" --name=\"Ape \\\"X\\\"\"   plain\\arg", &argv)),
          "M35-T03: split complex quoted cmdline");
    CHECK(argv.Argc == 3U, "M35-T03: argc == 3");
    CHECK(strcmp(argv.Argv[0], "C:\\Program Files\\app.exe") == 0, "M35-T03: argv[0] unquoted path");
    CHECK(strcmp(argv.Argv[1], "--name=Ape \"X\"") == 0, "M35-T03: argv[1] escaped quotes");
    CHECK(strcmp(argv.Argv[2], "plain\\arg") == 0, "M35-T03: argv[2] literal backslash");

    CHECK(NT_SUCCESS(RtNormalizePath("c:/windows/./system32/../system32//kernel32.dll", buf, sizeof(buf))),
          "M35-T03: normalize drive path");
    CHECK(strcmp(buf, "C:\\windows\\system32\\kernel32.dll") == 0,
          "M35-T03: canonical drive path collapses . .. and slashes");
    CHECK(NT_SUCCESS(RtNormalizePath("C:\\..\\..\\foo\\bar\\..", buf, sizeof(buf))) &&
          strcmp(buf, "C:\\foo") == 0, "M35-T03: root clamp prevents escaping drive root");
    CHECK(NT_SUCCESS(RtNormalizePath("/usr/local/../bin/./sh", buf, sizeof(buf))) &&
          strcmp(buf, "\\usr\\bin\\sh") == 0, "M35-T03: POSIX-style absolute path normalized");

    /* ======================================================================
     * M35-T04: Deterministic DLL Search Order + KnownDLLs + API-Set
     * ====================================================================== */
    MOCK_FS fs;
    memset(&fs, 0, sizeof(fs));
    fs.Files[0] = "C:\\Windows\\System32\\kernel32.dll";
    fs.Files[1] = "C:\\App\\kernel32.dll"; /* Shadow attempt: KnownDLLs must win! */
    fs.Files[2] = "C:\\App\\localmod.dll";
    fs.Files[3] = "C:\\Windows\\System32\\localmod.dll"; /* AppDir must win over System32 */
    fs.Files[4] = "C:\\Windows\\System32\\sysonly.dll";
    fs.Files[5] = "C:\\Windows\\winonly.dll";
    fs.Files[6] = "C:\\Apps\\Bin\\pathonly.dll";
    fs.Count = 7U;

    APEX_LDR_SEARCH_CTX sctx;
    memset(&sctx, 0, sizeof(sctx));
    strcpy(sctx.AppDir, "C:\\App");
    strcpy(sctx.System32Dir, "C:\\Windows\\System32");
    strcpy(sctx.WindowsDir, "C:\\Windows");
    sctx.Env = &env;
    sctx.FileExists = mock_file_exists;
    sctx.FileExistsCtx = &fs;

    APEX_LDR_SEARCH_ORIGIN orig = APEX_SEARCH_NONE;
    CHECK(NT_SUCCESS(LdrResolveDllSearchPath(&sctx, "api-ms-win-core-heap-l1-1-0.dll", buf, sizeof(buf), &orig)) &&
          orig == APEX_SEARCH_KNOWN_DLL && strcmp(buf, "C:\\Windows\\System32\\kernel32.dll") == 0,
          "M35-T04: API-Set resolves via KnownDLLs (blocks AppDir shadowing)");
    CHECK(NT_SUCCESS(LdrResolveDllSearchPath(&sctx, "localmod.dll", buf, sizeof(buf), &orig)) &&
          orig == APEX_SEARCH_APP_DIR && strcmp(buf, "C:\\App\\localmod.dll") == 0,
          "M35-T04: AppDir beats System32 for non-KnownDLL");
    CHECK(NT_SUCCESS(LdrResolveDllSearchPath(&sctx, "sysonly.dll", buf, sizeof(buf), &orig)) &&
          orig == APEX_SEARCH_SYSTEM32 && strcmp(buf, "C:\\Windows\\System32\\sysonly.dll") == 0,
          "M35-T04: System32 fallback");
    CHECK(NT_SUCCESS(LdrResolveDllSearchPath(&sctx, "winonly.dll", buf, sizeof(buf), &orig)) &&
          orig == APEX_SEARCH_WINDOWS && strcmp(buf, "C:\\Windows\\winonly.dll") == 0,
          "M35-T04: WindowsDir fallback");
    CHECK(NT_SUCCESS(LdrResolveDllSearchPath(&sctx, "pathonly.dll", buf, sizeof(buf), &orig)) &&
          orig == APEX_SEARCH_PATH_ENV && strcmp(buf, "C:\\Apps\\Bin\\pathonly.dll") == 0,
          "M35-T04: PATH env fallback");
    CHECK(LdrResolveDllSearchPath(&sctx, "nonexistent.dll", buf, sizeof(buf), &orig) == STATUS_DLL_NOT_FOUND,
          "M35-T04: missing DLL returns STATUS_DLL_NOT_FOUND");

    /* ======================================================================
     * M35-T05: Dependency DAG Init/Detach Planner & Cycle Detection
     * ====================================================================== */
    APEX_DAG_GRAPH dag;
    memset(&dag, 0, sizeof(dag));
    dag.NodeCount = 4U;
    strcpy(dag.Nodes[0].Name, "ntdll.dll");
    strcpy(dag.Nodes[1].Name, "kernel32.dll"); dag.Nodes[1].DepCount = 1U; dag.Nodes[1].Deps[0] = 0U;
    strcpy(dag.Nodes[2].Name, "user32.dll");   dag.Nodes[2].DepCount = 2U; dag.Nodes[2].Deps[0] = 0U; dag.Nodes[2].Deps[1] = 1U;
    strcpy(dag.Nodes[3].Name, "app.exe");      dag.Nodes[3].DepCount = 1U; dag.Nodes[3].Deps[0] = 2U;

    uint32_t att[APEX_DAG_MAX_NODES], det[APEX_DAG_MAX_NODES], cnt = 0U;
    CHECK(NT_SUCCESS(LdrPlanInitOrder(&dag, att, det, &cnt)) && cnt == 4U, "M35-T05: DAG plan succeeds");
    CHECK(att[0] == 0U && att[1] == 1U && att[2] == 2U && att[3] == 3U, "M35-T05: attach order bottom-up");
    CHECK(det[0] == 3U && det[1] == 2U && det[2] == 1U && det[3] == 0U, "M35-T05: detach order strict reverse");

    dag.Nodes[1].Deps[1] = 3U; dag.Nodes[1].DepCount = 2U; /* Cycle 1 -> 3 -> 2 -> 1 */
    CHECK(LdrPlanInitOrder(&dag, att, det, &cnt) == STATUS_DLL_INIT_FAILED, "M35-T05: cycle rejected with STATUS_DLL_INIT_FAILED");

    /* ======================================================================
     * M35-T06: Side-by-Side (SxS) Manifest Assembly Matching
     * ====================================================================== */
    APEX_SXS_ASSEMBLY sxs[4];
    memset(sxs, 0, sizeof(sxs));
    strcpy(sxs[0].Name, "Microsoft.VC90.CRT"); strcpy(sxs[0].Arch, "x86");   sxs[0].Major = 9U; sxs[0].Minor = 0U; sxs[0].Build = 30729U;
    strcpy(sxs[1].Name, "Microsoft.VC90.CRT"); strcpy(sxs[1].Arch, "amd64"); sxs[1].Major = 9U; sxs[1].Minor = 0U; sxs[1].Build = 21022U;
    strcpy(sxs[2].Name, "Microsoft.VC90.CRT"); strcpy(sxs[2].Arch, "amd64"); sxs[2].Major = 9U; sxs[2].Minor = 0U; sxs[2].Build = 30729U; sxs[2].Revision = 6161U;
    strcpy(sxs[3].Name, "Microsoft.VC90.CRT"); strcpy(sxs[3].Arch, "amd64"); sxs[3].Major = 9U; sxs[3].Minor = 0U; sxs[3].Build = 30729U; sxs[3].Revision = 1U;
    uint32_t best_idx = 0U;
    CHECK(LdrMatchSxsAssembly(sxs, 4U, "microsoft.vc90.crt", "AMD64", 9U, 0U, &best_idx) && best_idx == 2U,
          "M35-T06: selects highest matching amd64 revision");
    CHECK(!LdrMatchSxsAssembly(sxs, 4U, "Microsoft.VC90.CRT", "amd64", 10U, 0U, &best_idx),
          "M35-T06: rejects when min version unsatisfied");

    /* ======================================================================
     * M35-T07: Writable Hierarchical Registry CRUD + Enumeration
     * ====================================================================== */
    APEX_REG_STORE *reg = (APEX_REG_STORE *)calloc(1U, sizeof(APEX_REG_STORE));
    APEX_REG_STORE *reg2 = (APEX_REG_STORE *)calloc(1U, sizeof(APEX_REG_STORE));
    RegStoreInit(reg);
    RegStoreInit(reg2);

    uint32_t k_root = 0U, k_a = 0U, k_b = 0U;
    CHECK(NT_SUCCESS(RegCreateKey(reg, "HKLM\\Software\\ApexOS\\SubA", &k_a)), "M35-T07: create nested key SubA");
    CHECK(NT_SUCCESS(RegCreateKey(reg, "HKLM\\Software\\ApexOS\\SubB", &k_b)), "M35-T07: create sibling key SubB");
    CHECK(NT_SUCCESS(RegOpenKey(reg, "hklm\\software\\apexos", &k_root)), "M35-T07: intermediate parent auto-created");

    char subkeys[8][APEX_REG_PATH_MAX];
    uint32_t sub_cnt = 0U;
    CHECK(NT_SUCCESS(RegEnumSubKeys(reg, "HKLM\\Software\\ApexOS", subkeys, 8U, &sub_cnt)) && sub_cnt == 2U,
          "M35-T07: enum 2 direct subkeys");
    CHECK(RegDeleteKey(reg, "HKLM\\Software\\ApexOS") == STATUS_DIRECTORY_NOT_EMPTY,
          "M35-T07: non-empty key delete rejected");

    /* Typed values: SZ, EXPAND_SZ, DWORD, QWORD, BINARY */
    uint32_t dw = 0x12345678U, dw_out = 0U;
    uint64_t qw = 0x1122334455667788ULL, qw_out = 0U;
    uint8_t  bin[4] = { 0xDE, 0xAD, 0xBE, 0xEF }, bin_out[4] = { 0 };
    uint32_t vt = 0U, vlen = 0U;
    CHECK(NT_SUCCESS(RegSetValue(reg, k_a, "Title", APEX_REG_TYPE_SZ, "ApexOS", 7U)), "M35-T07: set SZ");
    CHECK(NT_SUCCESS(RegSetValue(reg, k_a, "EnvPath", APEX_REG_TYPE_EXPAND_SZ, "%SYSTEMROOT%\\Sys", 17U)), "M35-T07: set EXPAND_SZ");
    CHECK(NT_SUCCESS(RegSetValue(reg, k_a, "Flags", APEX_REG_TYPE_DWORD, &dw, sizeof(dw))), "M35-T07: set DWORD");
    CHECK(NT_SUCCESS(RegSetValue(reg, k_a, "BigVal", APEX_REG_TYPE_QWORD, &qw, sizeof(qw))), "M35-T07: set QWORD");
    CHECK(NT_SUCCESS(RegSetValue(reg, k_a, "Blob", APEX_REG_TYPE_BINARY, bin, sizeof(bin))), "M35-T07: set BINARY");

    vlen = sizeof(dw_out);
    CHECK(NT_SUCCESS(RegQueryValue(reg, k_a, "Flags", &vt, &dw_out, &vlen, NULL)) && vt == APEX_REG_TYPE_DWORD && dw_out == dw,
          "M35-T07: query DWORD");
    vlen = sizeof(qw_out);
    CHECK(NT_SUCCESS(RegQueryValue(reg, k_a, "BigVal", &vt, &qw_out, &vlen, NULL)) && vt == APEX_REG_TYPE_QWORD && qw_out == qw,
          "M35-T07: query QWORD");
    vlen = sizeof(bin_out);
    CHECK(NT_SUCCESS(RegQueryValue(reg, k_a, "Blob", &vt, bin_out, &vlen, NULL)) && memcmp(bin_out, bin, 4U) == 0,
          "M35-T07: query BINARY");
    vlen = sizeof(buf);
    CHECK(NT_SUCCESS(RegQueryValue(reg, k_a, "EnvPath", &vt, buf, &vlen, &env)) && strcmp(buf, "C:\\Windows\\Sys") == 0,
          "M35-T07: query EXPAND_SZ expands with env");

    char vnames[8][APEX_REG_VNAME_MAX];
    uint32_t vcnt = 0U;
    CHECK(NT_SUCCESS(RegEnumValues(reg, k_a, vnames, 8U, &vcnt)) && vcnt == 5U, "M35-T07: enum 5 values");
    CHECK(NT_SUCCESS(RegDeleteValue(reg, k_a, "Blob")), "M35-T07: delete value Blob");
    CHECK(NT_SUCCESS(RegDeleteKey(reg, "HKLM\\Software\\ApexOS\\SubB")), "M35-T07: delete leaf key SubB");

    /* ======================================================================
     * M35-T08: Registry Transactions (Rollback & Commit)
     * ====================================================================== */
    CHECK(NT_SUCCESS(RegBeginTx(reg)), "M35-T08: begin tx 1");
    uint32_t dw_bad = 0xBAD00000U;
    uint32_t k_tx = 0U;
    CHECK(NT_SUCCESS(RegSetValue(reg, k_a, "Flags", APEX_REG_TYPE_DWORD, &dw_bad, sizeof(dw_bad))), "M35-T08: mutate in tx");
    CHECK(NT_SUCCESS(RegCreateKey(reg, "HKLM\\Software\\ApexOS\\Ephemeral", &k_tx)), "M35-T08: create key in tx");
    CHECK(NT_SUCCESS(RegRollbackTx(reg)), "M35-T08: rollback tx");
    vlen = sizeof(dw_out);
    CHECK(NT_SUCCESS(RegQueryValue(reg, k_a, "Flags", &vt, &dw_out, &vlen, NULL)) && dw_out == dw,
          "M35-T08: rollback restored original DWORD");
    CHECK(RegOpenKey(reg, "HKLM\\Software\\ApexOS\\Ephemeral", &k_tx) == STATUS_OBJECT_NAME_NOT_FOUND,
          "M35-T08: rollback removed ephemeral key");

    CHECK(NT_SUCCESS(RegBeginTx(reg)), "M35-T08: begin tx 2");
    uint32_t dw_good = 0x00460035U;
    CHECK(NT_SUCCESS(RegSetValue(reg, k_a, "Flags", APEX_REG_TYPE_DWORD, &dw_good, sizeof(dw_good))), "M35-T08: update in tx 2");
    CHECK(NT_SUCCESS(RegCommitTx(reg)), "M35-T08: commit tx 2");
    vlen = sizeof(dw_out);
    CHECK(NT_SUCCESS(RegQueryValue(reg, k_a, "Flags", &vt, &dw_out, &vlen, NULL)) && dw_out == dw_good,
          "M35-T08: commit persisted new DWORD");

    /* ======================================================================
     * M35-T09: CRC32 Binary Hive Persistence & Corruption Detection
     * ====================================================================== */
    uint8_t *hive = (uint8_t *)calloc(1U, 32768U);
    uint32_t hive_sz = 0U;
    CHECK(NT_SUCCESS(RegSaveHive(reg, hive, 32768U, &hive_sz)) && hive_sz > 20U, "M35-T09: save binary hive");
    CHECK(NT_SUCCESS(RegLoadHive(reg2, hive, hive_sz)), "M35-T09: load binary hive into fresh store");

    uint32_t k_a2 = 0U;
    CHECK(NT_SUCCESS(RegOpenKey(reg2, "HKLM\\Software\\ApexOS\\SubA", &k_a2)), "M35-T09: reloaded key present");
    vlen = sizeof(dw_out);
    dw_out = 0U;
    CHECK(NT_SUCCESS(RegQueryValue(reg2, k_a2, "Flags", &vt, &dw_out, &vlen, NULL)) && dw_out == dw_good,
          "M35-T09: reloaded DWORD matches committed value");

    /* Corrupt 1 byte -> CRC32 must reject */
    hive[hive_sz / 2U] ^= 0xFFU;
    CHECK(RegLoadHive(reg2, hive, hive_sz) == STATUS_DATA_ERROR, "M35-T09: corrupted hive rejected with STATUS_DATA_ERROR");
    /* Truncated buffer -> rejected */
    CHECK(RegLoadHive(reg2, hive, 8U) == STATUS_DATA_ERROR, "M35-T09: truncated hive rejected");

    /* ======================================================================
     * M35-T10: Zero Pool Leaks & Teardown Cleanliness
     * ====================================================================== */
    RegStoreDestroy(reg2);
    RegStoreDestroy(reg);
    free(hive);
    free(reg2);
    free(reg);
    CHECK(g_alloc_bytes == 0U && g_alloc_count == 0U, "M35-T10: zero leaked pool bytes & allocations");

    if (g_checks_failed == 0) {
        printf("[HOST_M35TEST] PASS (%d/%d M35-T01..T10 checks passed, 0 leaked bytes)\n",
               g_checks_passed, g_checks_passed);
        return 0;
    }
    fprintf(stderr, "[HOST_M35TEST] FAIL (%d passed, %d failed)\n", g_checks_passed, g_checks_failed);
    return 1;
}
