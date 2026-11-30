#ifndef APEX_COMPAT_NET_REG_H
#define APEX_COMPAT_NET_REG_H

#include "apex_types.h"
#include "apex_k32.h"

/* Win32 Predefined Root Registry Handles */
#define APEX_HKEY_CLASSES_ROOT      0x80000000U
#define APEX_HKEY_CURRENT_USER      0x80000001U
#define APEX_HKEY_LOCAL_MACHINE     0x80000002U

/* Win32 Registry Value Types */
#define APEX_REG_NONE               0U
#define APEX_REG_SZ                 1U
#define APEX_REG_BINARY             3U
#define APEX_REG_DWORD              4U

/* WinSock2 Constants & Error Codes */
#define APEX_AF_INET                2U
#define APEX_SOCK_STREAM            1U
#define APEX_SOCK_DGRAM             2U
#define APEX_INVALID_SOCKET         0xFFFFFFFFU
#define APEX_SOCKET_ERROR           (-1)

#define APEX_WSA_SUCCESS            0U
#define APEX_WSAEINVAL              10022U
#define APEX_WSAENOTSOCK            10038U
#define APEX_WSANOTINITIALISED      10093U

typedef ULONG APEX_HKEY;
typedef ULONG APEX_SOCKET;

typedef struct _APEX_WSADATA {
    uint16_t wVersion;
    uint16_t wHighVersion;
    char     szDescription[64];
    char     szSystemStatus[32];
} APEX_WSADATA;

void CompatNetRegInitialize(void);

/* ADVAPI32 Registry W-API Bridge -> Apex Configuration Manager (CM) */
ULONG AdvRegOpenKeyExW(APEX_HKEY root_key,
                       const uint16_t *subkey_w,
                       ULONG options,
                       ULONG sam_desired,
                       APEX_HKEY *out_key);

ULONG AdvRegQueryValueExW(APEX_HKEY key,
                          const uint16_t *value_name_w,
                          ULONG *reserved,
                          ULONG *out_type,
                          uint8_t *out_data,
                          ULONG *in_out_cbdata);

ULONG AdvRegCloseKey(APEX_HKEY key);

#ifdef APEX_HOST_BUILD
/* Host test helper to seed in-memory registry entries matching hivesys.inf */
void  AdvRegHostSeedSz(PCSTR nt_key_path, PCSTR value_name, PCSTR value_utf8);
void  AdvRegHostSeedDword(PCSTR nt_key_path, PCSTR value_name, ULONG value_dword);
#endif

/* WS2_32 Winsock2 Bridge -> Apex TCP/IP AFD */
int32_t     Ws2Startup(uint16_t version_req, APEX_WSADATA *out_data);
int32_t     Ws2Cleanup(void);
ULONG       Ws2GetLastError(void);
APEX_SOCKET Ws2Socket(ULONG af, ULONG type, ULONG protocol);
int32_t     Ws2Bind(APEX_SOCKET sock, uint32_t ipv4_be, uint16_t port_be);
int32_t     Ws2CloseSocket(APEX_SOCKET sock);
uint16_t    Ws2Htons(uint16_t host_val);
uint32_t    Ws2Htonl(uint32_t host_val);

#endif /* APEX_COMPAT_NET_REG_H */
