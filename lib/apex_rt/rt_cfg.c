/* ============================================================================
 * Apex OS Milestone 35 - Runtime, Loader & Configuration Contracts
 * Clean-room MIT implementation (environment, TLS, cmdline/path, DLL search,
 * dependency DAG, SxS matching, and transactional CRC32 writable registry).
 * ============================================================================ */

#include "apex_types.h"
#include "apex_ldr.h"
#include "apex_rt_cfg.h"

#ifdef APEX_HOST_BUILD
#include <stddef.h>
extern PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag);
extern void  ExFreePoolWithTag(PVOID ptr, ULONG tag);
#else
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_drv.h"
#endif

#define RT_POOL_TAG 0x35334D52U /* 'RM35' */

static void rt_memzero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0; i < n; ++i) p[i] = 0U;
}

static void rt_memcpy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0; i < n; ++i) d[i] = s[i];
}

static uint32_t rt_strlen(PCSTR s) {
    uint32_t n = 0U;
    if (!s) return 0U;
    while (s[n] != '\0') n++;
    return n;
}

static char rt_tolower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static BOOLEAN rt_strieq(PCSTR a, PCSTR b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        if (rt_tolower(*a) != rt_tolower(*b)) return FALSE;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

static BOOLEAN rt_str_copy(char *dst, uint32_t cap, PCSTR src) {
    if (!dst || cap == 0U || !src) return FALSE;
    uint32_t n = rt_strlen(src);
    if (n >= cap) return FALSE;
    rt_memcpy(dst, src, n + 1U);
    return TRUE;
}

static uint32_t rt_crc32(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0U; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (uint32_t b = 0U; b < 8U; ++b) {
            if (crc & 1U) crc = (crc >> 1) ^ 0xEDB88320U;
            else          crc >>= 1;
        }
    }
    return ~crc;
}

/* ============================================================================
 * 1. Process Environment Block
 * ============================================================================ */
void RtEnvInit(APEX_ENV_BLOCK *env) {
    if (!env) return;
    rt_memzero(env, sizeof(*env));
}

NTSTATUS RtEnvSet(APEX_ENV_BLOCK *env, PCSTR key, PCSTR value) {
    if (!env || !key || key[0] == '\0' || !value) return STATUS_INVALID_PARAMETER;
    if (rt_strlen(key) >= APEX_ENV_KEY_MAX || rt_strlen(value) >= APEX_ENV_VAL_MAX) {
        return STATUS_BUFFER_TOO_SMALL;
    }
    int free_slot = -1;
    for (uint32_t i = 0U; i < APEX_ENV_MAX_VARS; ++i) {
        if (env->Entries[i].InUse) {
            if (rt_strieq(env->Entries[i].Key, key)) {
                (void)rt_str_copy(env->Entries[i].Value, APEX_ENV_VAL_MAX, value);
                return STATUS_SUCCESS;
            }
        } else if (free_slot < 0) {
            free_slot = (int)i;
        }
    }
    if (free_slot < 0) return STATUS_INSUFFICIENT_RESOURCES;
    env->Entries[free_slot].InUse = TRUE;
    (void)rt_str_copy(env->Entries[free_slot].Key, APEX_ENV_KEY_MAX, key);
    (void)rt_str_copy(env->Entries[free_slot].Value, APEX_ENV_VAL_MAX, value);
    env->Count++;
    return STATUS_SUCCESS;
}

NTSTATUS RtEnvGet(const APEX_ENV_BLOCK *env, PCSTR key, char *out_val, uint32_t out_cap) {
    if (!env || !key || !out_val || out_cap == 0U) return STATUS_INVALID_PARAMETER;
    for (uint32_t i = 0U; i < APEX_ENV_MAX_VARS; ++i) {
        if (env->Entries[i].InUse && rt_strieq(env->Entries[i].Key, key)) {
            if (!rt_str_copy(out_val, out_cap, env->Entries[i].Value)) {
                return STATUS_BUFFER_TOO_SMALL;
            }
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS RtEnvDelete(APEX_ENV_BLOCK *env, PCSTR key) {
    if (!env || !key) return STATUS_INVALID_PARAMETER;
    for (uint32_t i = 0U; i < APEX_ENV_MAX_VARS; ++i) {
        if (env->Entries[i].InUse && rt_strieq(env->Entries[i].Key, key)) {
            rt_memzero(&env->Entries[i], sizeof(env->Entries[i]));
            if (env->Count > 0U) env->Count--;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS RtEnvExpandStrings(const APEX_ENV_BLOCK *env, PCSTR src, char *dst, uint32_t dst_cap) {
    if (!src || !dst || dst_cap == 0U) return STATUS_INVALID_PARAMETER;
    uint32_t out = 0U;
    for (uint32_t i = 0U; src[i] != '\0'; ) {
        if (src[i] == '%') {
            uint32_t j = i + 1U;
            while (src[j] != '\0' && src[j] != '%') j++;
            if (src[j] == '%' && j > i + 1U && (j - i - 1U) < APEX_ENV_KEY_MAX && env) {
                char vkey[APEX_ENV_KEY_MAX];
                uint32_t klen = j - i - 1U;
                rt_memcpy(vkey, src + i + 1U, klen);
                vkey[klen] = '\0';
                char vval[APEX_ENV_VAL_MAX];
                if (NT_SUCCESS(RtEnvGet(env, vkey, vval, sizeof(vval)))) {
                    uint32_t vlen = rt_strlen(vval);
                    if (out + vlen >= dst_cap) return STATUS_BUFFER_TOO_SMALL;
                    rt_memcpy(dst + out, vval, vlen);
                    out += vlen;
                    i = j + 1U;
                    continue;
                }
            }
        }
        if (out + 1U >= dst_cap) return STATUS_BUFFER_TOO_SMALL;
        dst[out++] = src[i++];
    }
    dst[out] = '\0';
    return STATUS_SUCCESS;
}

NTSTATUS RtEnvClone(const APEX_ENV_BLOCK *src, APEX_ENV_BLOCK *dst) {
    if (!src || !dst) return STATUS_INVALID_PARAMETER;
    rt_memcpy(dst, src, sizeof(*dst));
    return STATUS_SUCCESS;
}

/* ============================================================================
 * 2. Thread-Local Storage
 * ============================================================================ */
void RtTlsInit(APEX_TLS_TABLE *tbl) {
    if (!tbl) return;
    rt_memzero(tbl, sizeof(*tbl));
}

uint32_t RtTlsAlloc(APEX_TLS_TABLE *tbl) {
    if (!tbl) return APEX_TLS_OUT_OF_INDEXES;
    for (uint32_t i = 0U; i < APEX_TLS_MAX_SLOTS; ++i) {
        if ((tbl->AllocMask & (1ULL << i)) == 0ULL) {
            tbl->AllocMask |= (1ULL << i);
            for (uint32_t t = 0U; t < APEX_TLS_MAX_THREADS; ++t) {
                tbl->Values[t][i] = 0U;
            }
            return i;
        }
    }
    return APEX_TLS_OUT_OF_INDEXES;
}

BOOLEAN RtTlsFree(APEX_TLS_TABLE *tbl, uint32_t index) {
    if (!tbl || index >= APEX_TLS_MAX_SLOTS) return FALSE;
    if ((tbl->AllocMask & (1ULL << index)) == 0ULL) return FALSE;
    tbl->AllocMask &= ~(1ULL << index);
    for (uint32_t t = 0U; t < APEX_TLS_MAX_THREADS; ++t) {
        tbl->Values[t][index] = 0U;
    }
    return TRUE;
}

BOOLEAN RtTlsSetValue(APEX_TLS_TABLE *tbl, uint32_t tid_slot, uint32_t index, uintptr_t val) {
    if (!tbl || tid_slot >= APEX_TLS_MAX_THREADS || index >= APEX_TLS_MAX_SLOTS) return FALSE;
    if ((tbl->AllocMask & (1ULL << index)) == 0ULL) return FALSE;
    tbl->Values[tid_slot][index] = val;
    return TRUE;
}

BOOLEAN RtTlsGetValue(const APEX_TLS_TABLE *tbl, uint32_t tid_slot, uint32_t index, uintptr_t *out_val) {
    if (!tbl || !out_val || tid_slot >= APEX_TLS_MAX_THREADS || index >= APEX_TLS_MAX_SLOTS) return FALSE;
    if ((tbl->AllocMask & (1ULL << index)) == 0ULL) return FALSE;
    *out_val = tbl->Values[tid_slot][index];
    return TRUE;
}

void RtTlsClearThread(APEX_TLS_TABLE *tbl, uint32_t tid_slot) {
    if (!tbl || tid_slot >= APEX_TLS_MAX_THREADS) return;
    for (uint32_t i = 0U; i < APEX_TLS_MAX_SLOTS; ++i) {
        tbl->Values[tid_slot][i] = 0U;
    }
}

/* ============================================================================
 * 3. Win32 Command-Line Parser & Canonical Path Normalizer
 * ============================================================================ */
NTSTATUS RtSplitCommandLine(PCSTR cmdline, APEX_ARGV *out_argv) {
    if (!cmdline || !out_argv) return STATUS_INVALID_PARAMETER;
    rt_memzero(out_argv, sizeof(*out_argv));

    const char *p = cmdline;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        if (out_argv->Argc >= APEX_CMDLINE_MAX_ARGS) return STATUS_BUFFER_TOO_SMALL;

        char *dst = out_argv->Argv[out_argv->Argc];
        uint32_t out = 0U;
        BOOLEAN in_quote = FALSE;

        while (*p != '\0') {
            if (!in_quote && (*p == ' ' || *p == '\t')) break;
            if (*p == '\\') {
                uint32_t bs = 0U;
                while (*p == '\\') { bs++; p++; }
                if (*p == '"') {
                    uint32_t emit = bs / 2U;
                    for (uint32_t k = 0U; k < emit; ++k) {
                        if (out + 1U >= APEX_CMDLINE_ARG_MAX) return STATUS_BUFFER_TOO_SMALL;
                        dst[out++] = '\\';
                    }
                    if ((bs & 1U) != 0U) {
                        if (out + 1U >= APEX_CMDLINE_ARG_MAX) return STATUS_BUFFER_TOO_SMALL;
                        dst[out++] = '"';
                        p++;
                    } else {
                        in_quote = !in_quote;
                        p++;
                    }
                } else {
                    for (uint32_t k = 0U; k < bs; ++k) {
                        if (out + 1U >= APEX_CMDLINE_ARG_MAX) return STATUS_BUFFER_TOO_SMALL;
                        dst[out++] = '\\';
                    }
                }
            } else if (*p == '"') {
                in_quote = !in_quote;
                p++;
            } else {
                if (out + 1U >= APEX_CMDLINE_ARG_MAX) return STATUS_BUFFER_TOO_SMALL;
                dst[out++] = *p++;
            }
        }
        dst[out] = '\0';
        out_argv->Argc++;
    }
    return STATUS_SUCCESS;
}

NTSTATUS RtNormalizePath(PCSTR input_path, char *out_path, uint32_t out_cap) {
    if (!input_path || !out_path || out_cap < 4U) return STATUS_INVALID_PARAMETER;
    const char *p = input_path;

    /* Strip optional \??\ prefix */
    if (p[0] == '\\' && p[1] == '?' && p[2] == '?' && p[3] == '\\') p += 4;

    char prefix[4] = {0};
    uint32_t plen = 0U;
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') {
        char drv = p[0];
        if (drv >= 'a' && drv <= 'z') drv = (char)(drv - ('a' - 'A'));
        prefix[0] = drv;
        prefix[1] = ':';
        prefix[2] = '\\';
        plen = 3U;
        p += 2;
        while (*p == '/' || *p == '\\') p++;
    } else if (*p == '/' || *p == '\\') {
        prefix[0] = '\\';
        plen = 1U;
        while (*p == '/' || *p == '\\') p++;
    } else {
        return STATUS_INVALID_PARAMETER;
    }

    const char *segs[32];
    uint32_t    lens[32];
    uint32_t    depth = 0U;

    while (*p != '\0') {
        const char *seg = p;
        while (*p != '\0' && *p != '/' && *p != '\\') p++;
        uint32_t slen = (uint32_t)(p - seg);
        while (*p == '/' || *p == '\\') p++;
        if (slen == 0U || (slen == 1U && seg[0] == '.')) continue;
        if (slen == 2U && seg[0] == '.' && seg[1] == '.') {
            if (depth > 0U) depth--;
            continue;
        }
        if (depth >= 32U) return STATUS_BUFFER_TOO_SMALL;
        segs[depth] = seg;
        lens[depth] = slen;
        depth++;
    }

    uint32_t out = 0U;
    if (plen >= out_cap) return STATUS_BUFFER_TOO_SMALL;
    rt_memcpy(out_path, prefix, plen);
    out = plen;

    for (uint32_t i = 0U; i < depth; ++i) {
        if (i > 0U) {
            if (out + 1U >= out_cap) return STATUS_BUFFER_TOO_SMALL;
            out_path[out++] = '\\';
        }
        if (out + lens[i] >= out_cap) return STATUS_BUFFER_TOO_SMALL;
        rt_memcpy(out_path + out, segs[i], lens[i]);
        out += lens[i];
    }
    out_path[out] = '\0';
    return STATUS_SUCCESS;
}

/* ============================================================================
 * 4. Deterministic DLL Search Order, Dependency DAG & SxS Matcher
 * ============================================================================ */
static BOOLEAN rt_is_known_dll(PCSTR name) {
    static const char *const kKnown[] = {
        "ntdll.dll", "kernel32.dll", "user32.dll", "gdi32.dll",
        "msvcrt.dll", "advapi32.dll", "ws2_32.dll"
    };
    for (uint32_t i = 0U; i < (uint32_t)(sizeof(kKnown) / sizeof(kKnown[0])); ++i) {
        if (rt_strieq(name, kKnown[i])) return TRUE;
    }
    return FALSE;
}

static BOOLEAN rt_join_path(char *out, uint32_t cap, PCSTR dir, PCSTR file) {
    uint32_t dlen = rt_strlen(dir);
    uint32_t flen = rt_strlen(file);
    BOOLEAN need_sep = (dlen > 0U && dir[dlen - 1U] != '\\' && dir[dlen - 1U] != '/');
    uint32_t total = dlen + (need_sep ? 1U : 0U) + flen;
    if (total >= cap) return FALSE;
    rt_memcpy(out, dir, dlen);
    uint32_t pos = dlen;
    if (need_sep) out[pos++] = '\\';
    rt_memcpy(out + pos, file, flen + 1U);
    return TRUE;
}

NTSTATUS LdrResolveDllSearchPath(const APEX_LDR_SEARCH_CTX *ctx,
                                 PCSTR dll_name,
                                 char *out_path,
                                 uint32_t out_cap,
                                 APEX_LDR_SEARCH_ORIGIN *out_origin) {
    if (!ctx || !dll_name || dll_name[0] == '\0' || !out_path || out_cap == 0U || !ctx->FileExists) {
        return STATUS_INVALID_PARAMETER;
    }
    if (out_origin) *out_origin = APEX_SEARCH_NONE;

    /* Apply API-Set redirection before searching */
    PCSTR resolved = LdrResolveApiSet(dll_name);
    if (!resolved) resolved = dll_name;

    /* 1. KnownDLLs always resolve directly to System32 */
    if (rt_is_known_dll(resolved) && ctx->System32Dir[0] != '\0') {
        if (!rt_join_path(out_path, out_cap, ctx->System32Dir, resolved)) return STATUS_BUFFER_TOO_SMALL;
        if (ctx->FileExists(ctx->FileExistsCtx, out_path)) {
            if (out_origin) *out_origin = APEX_SEARCH_KNOWN_DLL;
            return STATUS_SUCCESS;
        }
    }

    /* 2. Application directory, 3. System32, 4. Windows directory */
    struct { PCSTR dir; APEX_LDR_SEARCH_ORIGIN orig; } dirs[3] = {
        { ctx->AppDir,      APEX_SEARCH_APP_DIR  },
        { ctx->System32Dir, APEX_SEARCH_SYSTEM32 },
        { ctx->WindowsDir,  APEX_SEARCH_WINDOWS  }
    };
    for (uint32_t i = 0U; i < 3U; ++i) {
        if (dirs[i].dir[0] == '\0') continue;
        if (!rt_join_path(out_path, out_cap, dirs[i].dir, resolved)) return STATUS_BUFFER_TOO_SMALL;
        if (ctx->FileExists(ctx->FileExistsCtx, out_path)) {
            if (out_origin) *out_origin = dirs[i].orig;
            return STATUS_SUCCESS;
        }
    }

    /* 5. PATH environment variable (semicolon-delimited) */
    if (ctx->Env) {
        char path_env[APEX_ENV_VAL_MAX];
        if (NT_SUCCESS(RtEnvGet(ctx->Env, "PATH", path_env, sizeof(path_env)))) {
            const char *p = path_env;
            while (*p != '\0') {
                const char *seg = p;
                while (*p != '\0' && *p != ';') p++;
                uint32_t slen = (uint32_t)(p - seg);
                if (slen > 0U && slen < 128U) {
                    char dir_buf[128];
                    rt_memcpy(dir_buf, seg, slen);
                    dir_buf[slen] = '\0';
                    if (rt_join_path(out_path, out_cap, dir_buf, resolved) &&
                        ctx->FileExists(ctx->FileExistsCtx, out_path)) {
                        if (out_origin) *out_origin = APEX_SEARCH_PATH_ENV;
                        return STATUS_SUCCESS;
                    }
                }
                if (*p == ';') p++;
            }
        }
    }
    return STATUS_DLL_NOT_FOUND;
}

static BOOLEAN dag_dfs(const APEX_DAG_GRAPH *g, uint32_t u, uint8_t color[APEX_DAG_MAX_NODES],
                       uint32_t out[APEX_DAG_MAX_NODES], uint32_t *pos) {
    color[u] = 1U; /* visiting */
    for (uint32_t i = 0U; i < g->Nodes[u].DepCount; ++i) {
        uint32_t v = g->Nodes[u].Deps[i];
        if (v >= g->NodeCount) return FALSE;
        if (color[v] == 1U) return FALSE; /* cycle! */
        if (color[v] == 0U && !dag_dfs(g, v, color, out, pos)) return FALSE;
    }
    color[u] = 2U; /* visited */
    out[(*pos)++] = u;
    return TRUE;
}

NTSTATUS LdrPlanInitOrder(const APEX_DAG_GRAPH *graph,
                          uint32_t out_attach_order[APEX_DAG_MAX_NODES],
                          uint32_t out_detach_order[APEX_DAG_MAX_NODES],
                          uint32_t *out_count) {
    if (!graph || !out_attach_order || !out_detach_order || !out_count ||
        graph->NodeCount > APEX_DAG_MAX_NODES) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t color[APEX_DAG_MAX_NODES];
    rt_memzero(color, sizeof(color));
    uint32_t pos = 0U;
    for (uint32_t i = 0U; i < graph->NodeCount; ++i) {
        if (color[i] == 0U) {
            if (!dag_dfs(graph, i, color, out_attach_order, &pos)) {
                return STATUS_DLL_INIT_FAILED;
            }
        }
    }
    for (uint32_t i = 0U; i < pos; ++i) {
        out_detach_order[i] = out_attach_order[pos - 1U - i];
    }
    *out_count = pos;
    return STATUS_SUCCESS;
}

static uint64_t sxs_pack_ver(uint16_t maj, uint16_t min, uint16_t bld, uint16_t rev) {
    return ((uint64_t)maj << 48) | ((uint64_t)min << 32) | ((uint64_t)bld << 16) | (uint64_t)rev;
}

BOOLEAN LdrMatchSxsAssembly(const APEX_SXS_ASSEMBLY *candidates,
                            uint32_t count,
                            PCSTR req_name,
                            PCSTR req_arch,
                            uint16_t min_major,
                            uint16_t min_minor,
                            uint32_t *out_best_idx) {
    if (!candidates || !req_name || !req_arch || !out_best_idx) return FALSE;
    BOOLEAN found = FALSE;
    uint64_t best_ver = 0ULL;
    uint32_t best_idx = 0U;
    uint64_t min_ver = sxs_pack_ver(min_major, min_minor, 0U, 0U);

    for (uint32_t i = 0U; i < count; ++i) {
        if (!rt_strieq(candidates[i].Name, req_name)) continue;
        if (!rt_strieq(candidates[i].Arch, req_arch)) continue;
        uint64_t v = sxs_pack_ver(candidates[i].Major, candidates[i].Minor,
                                  candidates[i].Build, candidates[i].Revision);
        if (v < min_ver) continue;
        if (!found || v > best_ver) {
            found = TRUE;
            best_ver = v;
            best_idx = i;
        }
    }
    if (found) *out_best_idx = best_idx;
    return found;
}

/* ============================================================================
 * 5. Writable Hierarchical Registry with Transactions & CRC32 Hive Persistence
 * ============================================================================ */
typedef struct _APEX_REG_SNAPSHOT {
    APEX_REG_KEY   Keys[APEX_REG_MAX_KEYS];
    APEX_REG_VALUE Values[APEX_REG_MAX_VALUES];
    uint32_t       KeyCount;
    uint32_t       ValueCount;
} APEX_REG_SNAPSHOT;

typedef struct __attribute__((packed)) _APEX_HIVE2_HDR {
    uint32_t Magic;
    uint32_t Version;
    uint32_t KeyCount;
    uint32_t ValueCount;
    uint32_t PayloadSize;
    uint32_t PayloadCrc32;
} APEX_HIVE2_HDR;

void RegStoreInit(APEX_REG_STORE *store) {
    if (!store) return;
    rt_memzero(store, sizeof(*store));
}

void RegStoreDestroy(APEX_REG_STORE *store) {
    if (!store) return;
    if (store->TxSnapshot) {
        ExFreePoolWithTag(store->TxSnapshot, RT_POOL_TAG);
        store->TxSnapshot = NULL;
    }
    store->TxActive = FALSE;
}

static BOOLEAN reg_is_direct_child(PCSTR parent, PCSTR candidate) {
    uint32_t plen = rt_strlen(parent);
    uint32_t clen = rt_strlen(candidate);
    if (clen <= plen + 1U) return FALSE;
    for (uint32_t i = 0U; i < plen; ++i) {
        if (rt_tolower(parent[i]) != rt_tolower(candidate[i])) return FALSE;
    }
    if (candidate[plen] != '\\') return FALSE;
    /* Must not contain another '\' after parent\ */
    for (uint32_t i = plen + 1U; i < clen; ++i) {
        if (candidate[i] == '\\') return FALSE;
    }
    return TRUE;
}

static BOOLEAN reg_is_descendant(PCSTR parent, PCSTR candidate) {
    uint32_t plen = rt_strlen(parent);
    uint32_t clen = rt_strlen(candidate);
    if (clen <= plen + 1U) return FALSE;
    for (uint32_t i = 0U; i < plen; ++i) {
        if (rt_tolower(parent[i]) != rt_tolower(candidate[i])) return FALSE;
    }
    return (candidate[plen] == '\\') ? TRUE : FALSE;
}

NTSTATUS RegOpenKey(const APEX_REG_STORE *store, PCSTR key_path, uint32_t *out_key_idx) {
    if (!store || !key_path || key_path[0] == '\0' || !out_key_idx) return STATUS_INVALID_PARAMETER;
    for (uint32_t i = 0U; i < APEX_REG_MAX_KEYS; ++i) {
        if (store->Keys[i].InUse && rt_strieq(store->Keys[i].Path, key_path)) {
            *out_key_idx = i;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS reg_create_single_key(APEX_REG_STORE *store, PCSTR key_path, uint32_t *out_key_idx) {
    uint32_t existing = 0U;
    if (NT_SUCCESS(RegOpenKey(store, key_path, &existing))) {
        if (out_key_idx) *out_key_idx = existing;
        return STATUS_SUCCESS;
    }
    int free_slot = -1;
    for (uint32_t i = 0U; i < APEX_REG_MAX_KEYS; ++i) {
        if (!store->Keys[i].InUse) { free_slot = (int)i; break; }
    }
    if (free_slot < 0) return STATUS_INSUFFICIENT_RESOURCES;

    store->Keys[free_slot].InUse = TRUE;
    (void)rt_str_copy(store->Keys[free_slot].Path, APEX_REG_PATH_MAX, key_path);
    store->KeyCount++;
    if (out_key_idx) *out_key_idx = (uint32_t)free_slot;
    return STATUS_SUCCESS;
}

NTSTATUS RegCreateKey(APEX_REG_STORE *store, PCSTR key_path, uint32_t *out_key_idx) {
    if (!store || !key_path || key_path[0] == '\0') return STATUS_INVALID_PARAMETER;
    uint32_t len = rt_strlen(key_path);
    if (len >= APEX_REG_PATH_MAX) return STATUS_BUFFER_TOO_SMALL;

    /* Ensure intermediate parent keys exist */
    char prefix[APEX_REG_PATH_MAX];
    for (uint32_t i = 0U; i < len; ++i) {
        if (key_path[i] == '\\' && i > 0U) {
            rt_memcpy(prefix, key_path, i);
            prefix[i] = '\0';
            NTSTATUS pst = reg_create_single_key(store, prefix, NULL);
            if (!NT_SUCCESS(pst)) return pst;
        }
    }
    return reg_create_single_key(store, key_path, out_key_idx);
}

NTSTATUS RegDeleteKey(APEX_REG_STORE *store, PCSTR key_path) {
    if (!store || !key_path) return STATUS_INVALID_PARAMETER;
    uint32_t kidx = 0U;
    NTSTATUS st = RegOpenKey(store, key_path, &kidx);
    if (!NT_SUCCESS(st)) return st;

    /* Reject deleting a key that still has child subkeys */
    for (uint32_t i = 0U; i < APEX_REG_MAX_KEYS; ++i) {
        if (store->Keys[i].InUse && i != kidx && reg_is_descendant(store->Keys[kidx].Path, store->Keys[i].Path)) {
            return STATUS_DIRECTORY_NOT_EMPTY;
        }
    }
    /* Remove values belonging to this key */
    for (uint32_t v = 0U; v < APEX_REG_MAX_VALUES; ++v) {
        if (store->Values[v].InUse && store->Values[v].KeyIndex == kidx) {
            rt_memzero(&store->Values[v], sizeof(store->Values[v]));
            if (store->ValueCount > 0U) store->ValueCount--;
        }
    }
    rt_memzero(&store->Keys[kidx], sizeof(store->Keys[kidx]));
    if (store->KeyCount > 0U) store->KeyCount--;
    return STATUS_SUCCESS;
}

NTSTATUS RegEnumSubKeys(const APEX_REG_STORE *store, PCSTR parent_path,
                        char out_names[][APEX_REG_PATH_MAX], uint32_t max_names, uint32_t *out_count) {
    if (!store || !parent_path || !out_names || !out_count) return STATUS_INVALID_PARAMETER;
    uint32_t cnt = 0U;
    for (uint32_t i = 0U; i < APEX_REG_MAX_KEYS && cnt < max_names; ++i) {
        if (store->Keys[i].InUse && reg_is_direct_child(parent_path, store->Keys[i].Path)) {
            (void)rt_str_copy(out_names[cnt], APEX_REG_PATH_MAX, store->Keys[i].Path);
            cnt++;
        }
    }
    *out_count = cnt;
    return STATUS_SUCCESS;
}

NTSTATUS RegSetValue(APEX_REG_STORE *store, uint32_t key_idx, PCSTR val_name,
                     uint32_t type, const void *data, uint32_t data_len) {
    if (!store || key_idx >= APEX_REG_MAX_KEYS || !store->Keys[key_idx].InUse || !val_name) {
        return STATUS_INVALID_PARAMETER;
    }
    if (rt_strlen(val_name) >= APEX_REG_VNAME_MAX || data_len > APEX_REG_VDATA_MAX) {
        return STATUS_BUFFER_TOO_SMALL;
    }
    if (data_len > 0U && !data) return STATUS_INVALID_PARAMETER;

    int free_slot = -1;
    for (uint32_t i = 0U; i < APEX_REG_MAX_VALUES; ++i) {
        if (store->Values[i].InUse) {
            if (store->Values[i].KeyIndex == key_idx && rt_strieq(store->Values[i].Name, val_name)) {
                store->Values[i].Type    = type;
                store->Values[i].DataLen = data_len;
                rt_memzero(store->Values[i].Data, APEX_REG_VDATA_MAX);
                if (data_len > 0U) rt_memcpy(store->Values[i].Data, data, data_len);
                return STATUS_SUCCESS;
            }
        } else if (free_slot < 0) {
            free_slot = (int)i;
        }
    }
    if (free_slot < 0) return STATUS_INSUFFICIENT_RESOURCES;
    store->Values[free_slot].InUse    = TRUE;
    store->Values[free_slot].KeyIndex = key_idx;
    store->Values[free_slot].Type     = type;
    store->Values[free_slot].DataLen  = data_len;
    (void)rt_str_copy(store->Values[free_slot].Name, APEX_REG_VNAME_MAX, val_name);
    if (data_len > 0U) rt_memcpy(store->Values[free_slot].Data, data, data_len);
    store->ValueCount++;
    return STATUS_SUCCESS;
}

NTSTATUS RegQueryValue(const APEX_REG_STORE *store, uint32_t key_idx, PCSTR val_name,
                       uint32_t *out_type, void *out_data, uint32_t *in_out_len,
                       const APEX_ENV_BLOCK *expand_env) {
    if (!store || key_idx >= APEX_REG_MAX_KEYS || !store->Keys[key_idx].InUse || !val_name || !in_out_len) {
        return STATUS_INVALID_PARAMETER;
    }
    for (uint32_t i = 0U; i < APEX_REG_MAX_VALUES; ++i) {
        if (store->Values[i].InUse && store->Values[i].KeyIndex == key_idx &&
            rt_strieq(store->Values[i].Name, val_name)) {
            if (out_type) *out_type = store->Values[i].Type;
            if (store->Values[i].Type == APEX_REG_TYPE_EXPAND_SZ && expand_env) {
                char exp[APEX_ENV_VAL_MAX];
                NTSTATUS est = RtEnvExpandStrings(expand_env, (PCSTR)store->Values[i].Data, exp, sizeof(exp));
                if (!NT_SUCCESS(est)) return est;
                uint32_t elen = rt_strlen(exp) + 1U;
                if (*in_out_len < elen) { *in_out_len = elen; return STATUS_BUFFER_TOO_SMALL; }
                if (out_data) rt_memcpy(out_data, exp, elen);
                *in_out_len = elen;
                return STATUS_SUCCESS;
            }
            if (*in_out_len < store->Values[i].DataLen) {
                *in_out_len = store->Values[i].DataLen;
                return STATUS_BUFFER_TOO_SMALL;
            }
            if (out_data && store->Values[i].DataLen > 0U) {
                rt_memcpy(out_data, store->Values[i].Data, store->Values[i].DataLen);
            }
            *in_out_len = store->Values[i].DataLen;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS RegDeleteValue(APEX_REG_STORE *store, uint32_t key_idx, PCSTR val_name) {
    if (!store || key_idx >= APEX_REG_MAX_KEYS || !val_name) return STATUS_INVALID_PARAMETER;
    for (uint32_t i = 0U; i < APEX_REG_MAX_VALUES; ++i) {
        if (store->Values[i].InUse && store->Values[i].KeyIndex == key_idx &&
            rt_strieq(store->Values[i].Name, val_name)) {
            rt_memzero(&store->Values[i], sizeof(store->Values[i]));
            if (store->ValueCount > 0U) store->ValueCount--;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS RegEnumValues(const APEX_REG_STORE *store, uint32_t key_idx,
                       char out_names[][APEX_REG_VNAME_MAX], uint32_t max_names, uint32_t *out_count) {
    if (!store || key_idx >= APEX_REG_MAX_KEYS || !out_names || !out_count) return STATUS_INVALID_PARAMETER;
    uint32_t cnt = 0U;
    for (uint32_t i = 0U; i < APEX_REG_MAX_VALUES && cnt < max_names; ++i) {
        if (store->Values[i].InUse && store->Values[i].KeyIndex == key_idx) {
            (void)rt_str_copy(out_names[cnt], APEX_REG_VNAME_MAX, store->Values[i].Name);
            cnt++;
        }
    }
    *out_count = cnt;
    return STATUS_SUCCESS;
}

NTSTATUS RegBeginTx(APEX_REG_STORE *store) {
    if (!store || store->TxActive) return STATUS_INVALID_PARAMETER;
    APEX_REG_SNAPSHOT *snap = (APEX_REG_SNAPSHOT *)ExAllocatePoolWithTag(sizeof(APEX_REG_SNAPSHOT), RT_POOL_TAG);
    if (!snap) return STATUS_INSUFFICIENT_RESOURCES;
    rt_memcpy(snap->Keys, store->Keys, sizeof(store->Keys));
    rt_memcpy(snap->Values, store->Values, sizeof(store->Values));
    snap->KeyCount   = store->KeyCount;
    snap->ValueCount = store->ValueCount;
    store->TxSnapshot = snap;
    store->TxActive   = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS RegCommitTx(APEX_REG_STORE *store) {
    if (!store || !store->TxActive) return STATUS_INVALID_PARAMETER;
    if (store->TxSnapshot) {
        ExFreePoolWithTag(store->TxSnapshot, RT_POOL_TAG);
        store->TxSnapshot = NULL;
    }
    store->TxActive = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS RegRollbackTx(APEX_REG_STORE *store) {
    if (!store || !store->TxActive || !store->TxSnapshot) return STATUS_INVALID_PARAMETER;
    APEX_REG_SNAPSHOT *snap = (APEX_REG_SNAPSHOT *)store->TxSnapshot;
    rt_memcpy(store->Keys, snap->Keys, sizeof(store->Keys));
    rt_memcpy(store->Values, snap->Values, sizeof(store->Values));
    store->KeyCount   = snap->KeyCount;
    store->ValueCount = snap->ValueCount;
    ExFreePoolWithTag(snap, RT_POOL_TAG);
    store->TxSnapshot = NULL;
    store->TxActive   = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS RegSaveHive(const APEX_REG_STORE *store, uint8_t *out_buf, uint32_t buf_cap, uint32_t *out_size) {
    if (!store || !out_buf || !out_size) return STATUS_INVALID_PARAMETER;
    uint32_t payload_sz = (uint32_t)sizeof(APEX_REG_SNAPSHOT);
    uint32_t total_sz   = (uint32_t)sizeof(APEX_HIVE2_HDR) + payload_sz;
    if (buf_cap < total_sz) {
        *out_size = total_sz;
        return STATUS_BUFFER_TOO_SMALL;
    }

    APEX_REG_SNAPSHOT *payload = (APEX_REG_SNAPSHOT *)(out_buf + sizeof(APEX_HIVE2_HDR));
    rt_memcpy(payload->Keys, store->Keys, sizeof(store->Keys));
    rt_memcpy(payload->Values, store->Values, sizeof(store->Values));
    payload->KeyCount   = store->KeyCount;
    payload->ValueCount = store->ValueCount;

    APEX_HIVE2_HDR hdr;
    hdr.Magic        = APEX_HIVE2_MAGIC;
    hdr.Version      = APEX_HIVE2_VERSION;
    hdr.KeyCount     = store->KeyCount;
    hdr.ValueCount   = store->ValueCount;
    hdr.PayloadSize  = payload_sz;
    hdr.PayloadCrc32 = rt_crc32((const uint8_t *)payload, payload_sz);
    rt_memcpy(out_buf, &hdr, sizeof(hdr));
    *out_size = total_sz;
    return STATUS_SUCCESS;
}

NTSTATUS RegLoadHive(APEX_REG_STORE *store, const uint8_t *buf, uint32_t buf_size) {
    if (!store || !buf || buf_size < sizeof(APEX_HIVE2_HDR)) return STATUS_DATA_ERROR;
    APEX_HIVE2_HDR hdr;
    rt_memcpy(&hdr, buf, sizeof(hdr));
    if (hdr.Magic != APEX_HIVE2_MAGIC || hdr.Version != APEX_HIVE2_VERSION) return STATUS_DATA_ERROR;
    if (hdr.PayloadSize != sizeof(APEX_REG_SNAPSHOT)) return STATUS_DATA_ERROR;
    if (buf_size < sizeof(APEX_HIVE2_HDR) + hdr.PayloadSize) return STATUS_DATA_ERROR;

    const uint8_t *payload_raw = buf + sizeof(APEX_HIVE2_HDR);
    if (rt_crc32(payload_raw, hdr.PayloadSize) != hdr.PayloadCrc32) return STATUS_DATA_ERROR;

    APEX_REG_SNAPSHOT *snap = (APEX_REG_SNAPSHOT *)ExAllocatePoolWithTag(sizeof(APEX_REG_SNAPSHOT), RT_POOL_TAG);
    if (!snap) return STATUS_INSUFFICIENT_RESOURCES;
    rt_memcpy(snap, payload_raw, sizeof(*snap));
    RegStoreDestroy(store);
    rt_memcpy(store->Keys, snap->Keys, sizeof(store->Keys));
    rt_memcpy(store->Values, snap->Values, sizeof(store->Values));
    store->KeyCount   = snap->KeyCount;
    store->ValueCount = snap->ValueCount;
    ExFreePoolWithTag(snap, RT_POOL_TAG);
    return STATUS_SUCCESS;
}
