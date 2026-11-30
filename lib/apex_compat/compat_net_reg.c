#include "apex_compat_net_reg.h"

#ifndef APEX_HOST_BUILD
#include "apex_cm.h"
#include "apex_net.h"
#endif

#define MAX_OPEN_HKEYS  32U
#define MAX_WS2_SOCKS   32U

typedef struct _ADV_KEY_SLOT {
    BOOLEAN   InUse;
    APEX_HKEY Handle;
    char      NtPath[192];
} ADV_KEY_SLOT;

static ADV_KEY_SLOT g_OpenKeys[MAX_OPEN_HKEYS];
static APEX_HKEY    g_NextHkey = 0x00040001U;

static ULONG        g_Ws2RefCount  = 0;
static ULONG        g_Ws2LastError = APEX_WSA_SUCCESS;

typedef struct _WS2_SOCK_SLOT {
    BOOLEAN     InUse;
    APEX_SOCKET Handle;
    ULONG       AfdId;
    ULONG       Af;
    ULONG       Type;
    uint32_t    BoundIp;
    uint16_t    BoundPort;
} WS2_SOCK_SLOT;

static WS2_SOCK_SLOT g_Ws2Socks[MAX_WS2_SOCKS];
static APEX_SOCKET   g_NextSock = 0x00050001U;

static void copy_str_n(char *dst, PCSTR src, SIZE_T max_sz) {
    if (!dst || max_sz == 0) return;
    SIZE_T i = 0;
    if (src) {
        while (src[i] && i + 1U < max_sz) { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

static void append_str_n(char *dst, PCSTR src, SIZE_T max_sz) {
    if (!dst || !src || max_sz == 0) return;
    SIZE_T len = 0;
    while (len < max_sz && dst[len] != '\0') len++;
    SIZE_T i = 0;
    while (src[i] && len + 1U < max_sz) {
        dst[len++] = src[i++];
    }
    if (len < max_sz) dst[len] = '\0';
}

#ifdef APEX_HOST_BUILD
#define MAX_HOST_REG_ENTRIES 32U
typedef struct _HOST_REG_ENTRY {
    BOOLEAN InUse;
    char    KeyPath[192];
    char    ValueName[64];
    ULONG   Type;
    uint8_t Data[128];
    ULONG   DataLen;
} HOST_REG_ENTRY;

static HOST_REG_ENTRY g_HostReg[MAX_HOST_REG_ENTRIES];

static char lower_c(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}
static BOOLEAN str_ieq_local(PCSTR a, PCSTR b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        if (lower_c(*a) != lower_c(*b)) return FALSE;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

void AdvRegHostSeedSz(PCSTR nt_key_path, PCSTR value_name, PCSTR value_utf8) {
    for (ULONG i = 0; i < MAX_HOST_REG_ENTRIES; ++i) {
        if (!g_HostReg[i].InUse) {
            g_HostReg[i].InUse = TRUE;
            copy_str_n(g_HostReg[i].KeyPath, nt_key_path, sizeof(g_HostReg[i].KeyPath));
            copy_str_n(g_HostReg[i].ValueName, value_name, sizeof(g_HostReg[i].ValueName));
            g_HostReg[i].Type = APEX_REG_SZ;
            SIZE_T n = 0;
            while (value_utf8 && value_utf8[n] && n + 1U < sizeof(g_HostReg[i].Data)) {
                g_HostReg[i].Data[n] = (uint8_t)value_utf8[n];
                n++;
            }
            g_HostReg[i].Data[n++] = 0;
            g_HostReg[i].DataLen = (ULONG)n;
            return;
        }
    }
}

void AdvRegHostSeedDword(PCSTR nt_key_path, PCSTR value_name, ULONG value_dword) {
    for (ULONG i = 0; i < MAX_HOST_REG_ENTRIES; ++i) {
        if (!g_HostReg[i].InUse) {
            g_HostReg[i].InUse = TRUE;
            copy_str_n(g_HostReg[i].KeyPath, nt_key_path, sizeof(g_HostReg[i].KeyPath));
            copy_str_n(g_HostReg[i].ValueName, value_name, sizeof(g_HostReg[i].ValueName));
            g_HostReg[i].Type = APEX_REG_DWORD;
            g_HostReg[i].Data[0] = (uint8_t)(value_dword & 0xFFU);
            g_HostReg[i].Data[1] = (uint8_t)((value_dword >> 8) & 0xFFU);
            g_HostReg[i].Data[2] = (uint8_t)((value_dword >> 16) & 0xFFU);
            g_HostReg[i].Data[3] = (uint8_t)((value_dword >> 24) & 0xFFU);
            g_HostReg[i].DataLen = 4U;
            return;
        }
    }
}

static NTSTATUS query_cm_value(PCSTR key_path, PCSTR val_name, ULONG *out_type, void *out_buf, ULONG *in_out_len) {
    for (ULONG i = 0; i < MAX_HOST_REG_ENTRIES; ++i) {
        if (g_HostReg[i].InUse &&
            str_ieq_local(g_HostReg[i].KeyPath, key_path) &&
            str_ieq_local(g_HostReg[i].ValueName, val_name)) {
            if (out_type) *out_type = g_HostReg[i].Type;
            if (!out_buf || *in_out_len < g_HostReg[i].DataLen) {
                *in_out_len = g_HostReg[i].DataLen;
                return ((NTSTATUS)0xC0000023L);
            }
            uint8_t *dst = (uint8_t *)out_buf;
            for (ULONG k = 0; k < g_HostReg[i].DataLen; ++k) dst[k] = g_HostReg[i].Data[k];
            *in_out_len = g_HostReg[i].DataLen;
            return STATUS_SUCCESS;
        }
    }
    return ((NTSTATUS)0xC0000034L);
}
#else
static NTSTATUS query_cm_value(PCSTR key_path, PCSTR val_name, ULONG *out_type, void *out_buf, ULONG *in_out_len) {
    return CmQueryValue(key_path, val_name, out_type, out_buf, in_out_len);
}
#endif

void CompatNetRegInitialize(void) {
    for (ULONG i = 0; i < MAX_OPEN_HKEYS; ++i) g_OpenKeys[i].InUse = FALSE;
    for (ULONG i = 0; i < MAX_WS2_SOCKS; ++i)  g_Ws2Socks[i].InUse = FALSE;
#ifdef APEX_HOST_BUILD
    for (ULONG i = 0; i < MAX_HOST_REG_ENTRIES; ++i) g_HostReg[i].InUse = FALSE;
#endif
    g_NextHkey     = 0x00040001U;
    g_Ws2RefCount  = 0;
    g_Ws2LastError = APEX_WSA_SUCCESS;
    g_NextSock     = 0x00050001U;
}

/* =========================================================================
 * ADVAPI32 Registry W-API Bridge
 * ========================================================================= */
static ADV_KEY_SLOT *find_hkey(APEX_HKEY h) {
    for (ULONG i = 0; i < MAX_OPEN_HKEYS; ++i) {
        if (g_OpenKeys[i].InUse && g_OpenKeys[i].Handle == h) return &g_OpenKeys[i];
    }
    return NULL;
}

ULONG AdvRegOpenKeyExW(APEX_HKEY root_key,
                       const uint16_t *subkey_w,
                       ULONG options,
                       ULONG sam_desired,
                       APEX_HKEY *out_key) {
    UNUSED(options);
    UNUSED(sam_desired);
    if (!out_key) return APEX_ERROR_INVALID_PARAMETER;

    char base_path[192];
    base_path[0] = '\0';

    if (root_key == APEX_HKEY_LOCAL_MACHINE) {
        copy_str_n(base_path, "\\Registry\\Machine", sizeof(base_path));
    } else if (root_key == APEX_HKEY_CURRENT_USER) {
        copy_str_n(base_path, "\\Registry\\User\\Default", sizeof(base_path));
    } else if (root_key == APEX_HKEY_CLASSES_ROOT) {
        copy_str_n(base_path, "\\Registry\\Machine\\Software\\Classes", sizeof(base_path));
    } else {
        ADV_KEY_SLOT *parent = find_hkey(root_key);
        if (!parent) return APEX_ERROR_INVALID_HANDLE;
        copy_str_n(base_path, parent->NtPath, sizeof(base_path));
    }

    if (subkey_w && subkey_w[0] != 0) {
        char sub_utf8[128];
        if (K32WideCharToMultiByte(APEX_CP_UTF8, 0, subkey_w, -1,
                                   sub_utf8, (int32_t)sizeof(sub_utf8), NULL, NULL) <= 0) {
            return APEX_ERROR_INVALID_PARAMETER;
        }
        if (sub_utf8[0] != '\\') append_str_n(base_path, "\\", sizeof(base_path));
        append_str_n(base_path, sub_utf8, sizeof(base_path));
    }

    for (ULONG i = 0; i < MAX_OPEN_HKEYS; ++i) {
        if (!g_OpenKeys[i].InUse) {
            g_OpenKeys[i].InUse  = TRUE;
            g_OpenKeys[i].Handle = g_NextHkey++;
            copy_str_n(g_OpenKeys[i].NtPath, base_path, sizeof(g_OpenKeys[i].NtPath));
            *out_key = g_OpenKeys[i].Handle;
            return APEX_ERROR_SUCCESS;
        }
    }
    return APEX_ERROR_NOT_ENOUGH_MEMORY;
}

ULONG AdvRegQueryValueExW(APEX_HKEY key,
                          const uint16_t *value_name_w,
                          ULONG *reserved,
                          ULONG *out_type,
                          uint8_t *out_data,
                          ULONG *in_out_cbdata) {
    UNUSED(reserved);
    ADV_KEY_SLOT *slot = find_hkey(key);
    if (!slot || !value_name_w || !in_out_cbdata) return APEX_ERROR_INVALID_PARAMETER;

    char val_utf8[64];
    if (K32WideCharToMultiByte(APEX_CP_UTF8, 0, value_name_w, -1,
                               val_utf8, (int32_t)sizeof(val_utf8), NULL, NULL) <= 0) {
        return APEX_ERROR_INVALID_PARAMETER;
    }

    uint8_t raw_buf[128];
    ULONG   raw_len = (ULONG)sizeof(raw_buf);
    ULONG   raw_type = 0;
    NTSTATUS st = query_cm_value(slot->NtPath, val_utf8, &raw_type, raw_buf, &raw_len);
    if (!NT_SUCCESS(st)) {
        return APEX_ERROR_FILE_NOT_FOUND;
    }

    if (out_type) *out_type = raw_type;

    if (raw_type == APEX_REG_SZ) {
        /* Convert UTF-8 registry string to UTF-16LE for RegQueryValueExW callers */
        raw_buf[(raw_len < sizeof(raw_buf)) ? raw_len : (sizeof(raw_buf) - 1U)] = '\0';
        int32_t wchars = K32MultiByteToWideChar(APEX_CP_UTF8, 0, (PCSTR)raw_buf, -1, NULL, 0);
        if (wchars <= 0) return APEX_ERROR_INVALID_PARAMETER;
        ULONG needed_bytes = (ULONG)wchars * 2U;
        if (!out_data || *in_out_cbdata < needed_bytes) {
            *in_out_cbdata = needed_bytes;
            return APEX_ERROR_INSUFFICIENT_BUFFER;
        }
        K32MultiByteToWideChar(APEX_CP_UTF8, 0, (PCSTR)raw_buf, -1,
                               (uint16_t *)out_data, wchars);
        *in_out_cbdata = needed_bytes;
        return APEX_ERROR_SUCCESS;
    }

    if (!out_data || *in_out_cbdata < raw_len) {
        *in_out_cbdata = raw_len;
        return APEX_ERROR_INSUFFICIENT_BUFFER;
    }
    for (ULONG i = 0; i < raw_len; ++i) out_data[i] = raw_buf[i];
    *in_out_cbdata = raw_len;
    return APEX_ERROR_SUCCESS;
}

ULONG AdvRegCloseKey(APEX_HKEY key) {
    ADV_KEY_SLOT *slot = find_hkey(key);
    if (!slot) return APEX_ERROR_INVALID_HANDLE;
    slot->InUse = FALSE;
    return APEX_ERROR_SUCCESS;
}

/* =========================================================================
 * WS2_32 Winsock2 Bridge -> Apex TCP/IP AFD
 * ========================================================================= */
int32_t Ws2Startup(uint16_t version_req, APEX_WSADATA *out_data) {
    if (!out_data) {
        g_Ws2LastError = APEX_WSAEINVAL;
        return (int32_t)APEX_WSAEINVAL;
    }
    g_Ws2RefCount++;
    out_data->wVersion     = version_req ? version_req : 0x0202U;
    out_data->wHighVersion = 0x0202U;
    copy_str_n(out_data->szDescription, "Apex OS WinSock 2.2 (AFD/TCP-IP Bridge)", sizeof(out_data->szDescription));
    copy_str_n(out_data->szSystemStatus, "Running", sizeof(out_data->szSystemStatus));
    g_Ws2LastError = APEX_WSA_SUCCESS;
    return 0;
}

int32_t Ws2Cleanup(void) {
    if (g_Ws2RefCount == 0) {
        g_Ws2LastError = APEX_WSANOTINITIALISED;
        return APEX_SOCKET_ERROR;
    }
    g_Ws2RefCount--;
    g_Ws2LastError = APEX_WSA_SUCCESS;
    return 0;
}

ULONG Ws2GetLastError(void) {
    return g_Ws2LastError;
}

APEX_SOCKET Ws2Socket(ULONG af, ULONG type, ULONG protocol) {
    UNUSED(protocol);
    if (g_Ws2RefCount == 0) {
        g_Ws2LastError = APEX_WSANOTINITIALISED;
        return APEX_INVALID_SOCKET;
    }
    if (af != APEX_AF_INET || (type != APEX_SOCK_STREAM && type != APEX_SOCK_DGRAM)) {
        g_Ws2LastError = APEX_WSAEINVAL;
        return APEX_INVALID_SOCKET;
    }

    ULONG afd_id = 0;
#ifndef APEX_HOST_BUILD
    NTSTATUS st = AfdCreateSocket(af, type, &afd_id);
    if (!NT_SUCCESS(st)) {
        g_Ws2LastError = APEX_WSAEINVAL;
        return APEX_INVALID_SOCKET;
    }
#endif

    for (ULONG i = 0; i < MAX_WS2_SOCKS; ++i) {
        if (!g_Ws2Socks[i].InUse) {
            g_Ws2Socks[i].InUse     = TRUE;
            g_Ws2Socks[i].Handle    = g_NextSock++;
            g_Ws2Socks[i].AfdId     = afd_id;
            g_Ws2Socks[i].Af        = af;
            g_Ws2Socks[i].Type      = type;
            g_Ws2Socks[i].BoundIp   = 0;
            g_Ws2Socks[i].BoundPort = 0;
            g_Ws2LastError = APEX_WSA_SUCCESS;
            return g_Ws2Socks[i].Handle;
        }
    }
    g_Ws2LastError = APEX_WSAEINVAL;
    return APEX_INVALID_SOCKET;
}

int32_t Ws2Bind(APEX_SOCKET sock, uint32_t ipv4_be, uint16_t port_be) {
    if (g_Ws2RefCount == 0) {
        g_Ws2LastError = APEX_WSANOTINITIALISED;
        return APEX_SOCKET_ERROR;
    }
    for (ULONG i = 0; i < MAX_WS2_SOCKS; ++i) {
        if (g_Ws2Socks[i].InUse && g_Ws2Socks[i].Handle == sock) {
#ifndef APEX_HOST_BUILD
            NTSTATUS st = AfdBindSocket(g_Ws2Socks[i].AfdId, ipv4_be, port_be);
            if (!NT_SUCCESS(st)) {
                g_Ws2LastError = APEX_WSAEINVAL;
                return APEX_SOCKET_ERROR;
            }
#endif
            g_Ws2Socks[i].BoundIp   = ipv4_be;
            g_Ws2Socks[i].BoundPort = port_be;
            g_Ws2LastError = APEX_WSA_SUCCESS;
            return 0;
        }
    }
    g_Ws2LastError = APEX_WSAENOTSOCK;
    return APEX_SOCKET_ERROR;
}

int32_t Ws2CloseSocket(APEX_SOCKET sock) {
    if (g_Ws2RefCount == 0) {
        g_Ws2LastError = APEX_WSANOTINITIALISED;
        return APEX_SOCKET_ERROR;
    }
    for (ULONG i = 0; i < MAX_WS2_SOCKS; ++i) {
        if (g_Ws2Socks[i].InUse && g_Ws2Socks[i].Handle == sock) {
#ifndef APEX_HOST_BUILD
            AfdCloseSocket(g_Ws2Socks[i].AfdId);
#endif
            g_Ws2Socks[i].InUse = FALSE;
            g_Ws2LastError = APEX_WSA_SUCCESS;
            return 0;
        }
    }
    g_Ws2LastError = APEX_WSAENOTSOCK;
    return APEX_SOCKET_ERROR;
}

uint16_t Ws2Htons(uint16_t v) {
    return (uint16_t)((v >> 8) | (v << 8));
}

uint32_t Ws2Htonl(uint32_t v) {
    return ((v & 0x000000FFU) << 24) |
           ((v & 0x0000FF00U) << 8)  |
           ((v & 0x00FF0000U) >> 8)  |
           ((v & 0xFF000000U) >> 24);
}
