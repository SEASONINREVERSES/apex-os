#ifndef APEX_RT_CFG_H
#define APEX_RT_CFG_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 35 - Runtime, Loader & Configuration Contracts (M35-T01..T10)
 * Clean-room MIT implementation providing:
 *   1. Process Environment Block (%VAR% expansion, case-insensitive, cloneable)
 *   2. 64-slot Per-Thread TLS (TlsAlloc/Free/Get/Set + exhaustion guard)
 *   3. Win32 Command-Line Parser & Canonical Path Normalizer
 *   4. Deterministic DLL Search-Order Resolver, Dependency DAG & SxS Matcher
 *   5. Writable Hierarchical Registry with Transactions & CRC32 Hive Persistence
 * ============================================================================ */

#ifndef STATUS_INSUFFICIENT_RESOURCES
#define STATUS_INSUFFICIENT_RESOURCES  ((NTSTATUS)0xC000009AU)
#endif
#ifndef STATUS_OBJECT_NAME_COLLISION
#define STATUS_OBJECT_NAME_COLLISION   ((NTSTATUS)0xC0000035U)
#endif
#ifndef STATUS_BUFFER_TOO_SMALL
#define STATUS_BUFFER_TOO_SMALL        ((NTSTATUS)0xC0000023U)
#endif
#ifndef STATUS_DLL_INIT_FAILED
#define STATUS_DLL_INIT_FAILED         ((NTSTATUS)0xC0000142U)
#endif
#ifndef STATUS_DATA_ERROR
#define STATUS_DATA_ERROR              ((NTSTATUS)0xC000003EU)
#endif
#ifndef STATUS_DIRECTORY_NOT_EMPTY
#define STATUS_DIRECTORY_NOT_EMPTY     ((NTSTATUS)0xC0000101L)
#endif

/* ============================================================================
 * 1. Process Environment Block
 * ============================================================================ */
#define APEX_ENV_MAX_VARS      64U
#define APEX_ENV_KEY_MAX       48U
#define APEX_ENV_VAL_MAX       192U

typedef struct _APEX_ENV_ENTRY {
    BOOLEAN InUse;
    char    Key[APEX_ENV_KEY_MAX];
    char    Value[APEX_ENV_VAL_MAX];
} APEX_ENV_ENTRY;

typedef struct _APEX_ENV_BLOCK {
    APEX_ENV_ENTRY Entries[APEX_ENV_MAX_VARS];
    uint32_t       Count;
} APEX_ENV_BLOCK;

void     RtEnvInit(APEX_ENV_BLOCK *env);
NTSTATUS RtEnvSet(APEX_ENV_BLOCK *env, PCSTR key, PCSTR value);
NTSTATUS RtEnvGet(const APEX_ENV_BLOCK *env, PCSTR key, char *out_val, uint32_t out_cap);
NTSTATUS RtEnvDelete(APEX_ENV_BLOCK *env, PCSTR key);
NTSTATUS RtEnvExpandStrings(const APEX_ENV_BLOCK *env, PCSTR src, char *dst, uint32_t dst_cap);
NTSTATUS RtEnvClone(const APEX_ENV_BLOCK *src, APEX_ENV_BLOCK *dst);

/* ============================================================================
 * 2. Thread-Local Storage (64 slots x up to 16 threads)
 * ============================================================================ */
#define APEX_TLS_MAX_SLOTS     64U
#define APEX_TLS_MAX_THREADS   16U
#define APEX_TLS_OUT_OF_INDEXES 0xFFFFFFFFU

typedef struct _APEX_TLS_TABLE {
    uint64_t  AllocMask;
    uintptr_t Values[APEX_TLS_MAX_THREADS][APEX_TLS_MAX_SLOTS];
} APEX_TLS_TABLE;

void     RtTlsInit(APEX_TLS_TABLE *tbl);
uint32_t RtTlsAlloc(APEX_TLS_TABLE *tbl);
BOOLEAN  RtTlsFree(APEX_TLS_TABLE *tbl, uint32_t index);
BOOLEAN  RtTlsSetValue(APEX_TLS_TABLE *tbl, uint32_t tid_slot, uint32_t index, uintptr_t val);
BOOLEAN  RtTlsGetValue(const APEX_TLS_TABLE *tbl, uint32_t tid_slot, uint32_t index, uintptr_t *out_val);
void     RtTlsClearThread(APEX_TLS_TABLE *tbl, uint32_t tid_slot);

/* ============================================================================
 * 3. Command-Line Splitting & Canonical Path Normalization
 * ============================================================================ */
#define APEX_CMDLINE_MAX_ARGS  16U
#define APEX_CMDLINE_ARG_MAX   96U

typedef struct _APEX_ARGV {
    uint32_t Argc;
    char     Argv[APEX_CMDLINE_MAX_ARGS][APEX_CMDLINE_ARG_MAX];
} APEX_ARGV;

NTSTATUS RtSplitCommandLine(PCSTR cmdline, APEX_ARGV *out_argv);
NTSTATUS RtNormalizePath(PCSTR input_path, char *out_path, uint32_t out_cap);

/* ============================================================================
 * 4. Deterministic DLL Search Order, Dependency DAG & SxS Manifest Matching
 * ============================================================================ */
typedef BOOLEAN (*APEX_FILE_EXISTS_FN)(void *ctx, PCSTR full_path);

typedef struct _APEX_LDR_SEARCH_CTX {
    char                AppDir[128];
    char                System32Dir[128];
    char                WindowsDir[128];
    const APEX_ENV_BLOCK *Env;
    APEX_FILE_EXISTS_FN FileExists;
    void               *FileExistsCtx;
} APEX_LDR_SEARCH_CTX;

typedef enum _APEX_LDR_SEARCH_ORIGIN {
    APEX_SEARCH_NONE      = 0,
    APEX_SEARCH_KNOWN_DLL = 1,
    APEX_SEARCH_APP_DIR   = 2,
    APEX_SEARCH_SYSTEM32  = 3,
    APEX_SEARCH_WINDOWS   = 4,
    APEX_SEARCH_PATH_ENV  = 5
} APEX_LDR_SEARCH_ORIGIN;

NTSTATUS LdrResolveDllSearchPath(const APEX_LDR_SEARCH_CTX *ctx,
                                 PCSTR dll_name,
                                 char *out_path,
                                 uint32_t out_cap,
                                 APEX_LDR_SEARCH_ORIGIN *out_origin);

#define APEX_DAG_MAX_NODES     16U
#define APEX_DAG_MAX_DEPS      8U

typedef struct _APEX_DAG_NODE {
    char     Name[48];
    uint32_t DepCount;
    uint32_t Deps[APEX_DAG_MAX_DEPS];
    BOOLEAN  Pinned;
} APEX_DAG_NODE;

typedef struct _APEX_DAG_GRAPH {
    uint32_t      NodeCount;
    APEX_DAG_NODE Nodes[APEX_DAG_MAX_NODES];
} APEX_DAG_GRAPH;

NTSTATUS LdrPlanInitOrder(const APEX_DAG_GRAPH *graph,
                          uint32_t out_attach_order[APEX_DAG_MAX_NODES],
                          uint32_t out_detach_order[APEX_DAG_MAX_NODES],
                          uint32_t *out_count);

typedef struct _APEX_SXS_ASSEMBLY {
    char     Name[48];
    char     Arch[16]; /* "amd64" or "x86" */
    uint16_t Major;
    uint16_t Minor;
    uint16_t Build;
    uint16_t Revision;
} APEX_SXS_ASSEMBLY;

BOOLEAN LdrMatchSxsAssembly(const APEX_SXS_ASSEMBLY *candidates,
                            uint32_t count,
                            PCSTR req_name,
                            PCSTR req_arch,
                            uint16_t min_major,
                            uint16_t min_minor,
                            uint32_t *out_best_idx);

/* ============================================================================
 * 5. Writable Hierarchical Registry with Transactions & CRC32 Hive Persistence
 * ============================================================================ */
#define APEX_REG_TYPE_NONE       0U
#define APEX_REG_TYPE_SZ         1U
#define APEX_REG_TYPE_EXPAND_SZ  2U
#define APEX_REG_TYPE_BINARY     3U
#define APEX_REG_TYPE_DWORD      4U
#define APEX_REG_TYPE_MULTI_SZ   7U
#define APEX_REG_TYPE_QWORD      11U

#define APEX_REG_MAX_KEYS        64U
#define APEX_REG_MAX_VALUES      128U
#define APEX_REG_PATH_MAX        96U
#define APEX_REG_VNAME_MAX       48U
#define APEX_REG_VDATA_MAX       128U

#define APEX_HIVE2_MAGIC         0x32585041U /* "APX2" */
#define APEX_HIVE2_VERSION       2U

typedef struct _APEX_REG_KEY {
    BOOLEAN InUse;
    char    Path[APEX_REG_PATH_MAX];
} APEX_REG_KEY;

typedef struct _APEX_REG_VALUE {
    BOOLEAN  InUse;
    uint32_t KeyIndex;
    uint32_t Type;
    uint32_t DataLen;
    char     Name[APEX_REG_VNAME_MAX];
    uint8_t  Data[APEX_REG_VDATA_MAX];
} APEX_REG_VALUE;

typedef struct _APEX_REG_STORE {
    APEX_REG_KEY   Keys[APEX_REG_MAX_KEYS];
    APEX_REG_VALUE Values[APEX_REG_MAX_VALUES];
    uint32_t       KeyCount;
    uint32_t       ValueCount;
    BOOLEAN        TxActive;
    void          *TxSnapshot; /* Pool-allocated snapshot while TxActive */
} APEX_REG_STORE;

void     RegStoreInit(APEX_REG_STORE *store);
void     RegStoreDestroy(APEX_REG_STORE *store);
NTSTATUS RegCreateKey(APEX_REG_STORE *store, PCSTR key_path, uint32_t *out_key_idx);
NTSTATUS RegOpenKey(const APEX_REG_STORE *store, PCSTR key_path, uint32_t *out_key_idx);
NTSTATUS RegDeleteKey(APEX_REG_STORE *store, PCSTR key_path);
NTSTATUS RegEnumSubKeys(const APEX_REG_STORE *store, PCSTR parent_path,
                        char out_names[][APEX_REG_PATH_MAX], uint32_t max_names, uint32_t *out_count);

NTSTATUS RegSetValue(APEX_REG_STORE *store, uint32_t key_idx, PCSTR val_name,
                     uint32_t type, const void *data, uint32_t data_len);
NTSTATUS RegQueryValue(const APEX_REG_STORE *store, uint32_t key_idx, PCSTR val_name,
                       uint32_t *out_type, void *out_data, uint32_t *in_out_len,
                       const APEX_ENV_BLOCK *expand_env);
NTSTATUS RegDeleteValue(APEX_REG_STORE *store, uint32_t key_idx, PCSTR val_name);
NTSTATUS RegEnumValues(const APEX_REG_STORE *store, uint32_t key_idx,
                       char out_names[][APEX_REG_VNAME_MAX], uint32_t max_names, uint32_t *out_count);

NTSTATUS RegBeginTx(APEX_REG_STORE *store);
NTSTATUS RegCommitTx(APEX_REG_STORE *store);
NTSTATUS RegRollbackTx(APEX_REG_STORE *store);

NTSTATUS RegSaveHive(const APEX_REG_STORE *store, uint8_t *out_buf, uint32_t buf_cap, uint32_t *out_size);
NTSTATUS RegLoadHive(APEX_REG_STORE *store, const uint8_t *buf, uint32_t buf_size);

/* Kernel M35 self-test entrypoint */
BOOLEAN M35RunKernelSelfTest(void);

#endif /* APEX_RT_CFG_H */
