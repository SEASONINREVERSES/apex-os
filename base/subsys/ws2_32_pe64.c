/* ============================================================================
 * Apex OS Milestone 53 — Ring 3 WS2_32.DLL (PE32+ WinSock 2.2)
 * MIT-licensed WinSock2 implementation backed directly by Apex OS kernel
 * SSDT Table 2 syscalls (SYSCALL64_NET_* 0x2000..0x200A).
 * ============================================================================ */

#include <stdint.h>
#include <stddef.h>

#define WS2_EXPORT __declspec(dllexport)
#define WS2_API    __attribute__((ms_abi))

/* Kernel SSDT Table 2 syscall numbers (public/include/arch/amd64/apex_arch64.h) */
#define SYSCALL64_NET_SOCKET       0x2000ULL
#define SYSCALL64_NET_CONNECT      0x2001ULL
#define SYSCALL64_NET_SEND         0x2002ULL
#define SYSCALL64_NET_RECV         0x2003ULL
#define SYSCALL64_NET_SENDTO       0x2004ULL
#define SYSCALL64_NET_RECVFROM     0x2005ULL
#define SYSCALL64_NET_CLOSE        0x2006ULL
#define SYSCALL64_NET_DNS_RESOLVE  0x2007ULL
#define SYSCALL64_NET_GET_INFO     0x2008ULL
#define SYSCALL64_NET_BIND         0x2009ULL

#define APEX_SOCK_STREAM           1U
#define APEX_SOCK_DGRAM            2U

#define AF_INET                    2
#define SOCK_STREAM                1
#define SOCK_DGRAM                 2
#define IPPROTO_TCP                6
#define IPPROTO_UDP                17
#define INVALID_SOCKET             (~(uintptr_t)0)
#define SOCKET_ERROR               (-1)
#define INADDR_NONE                0xFFFFFFFFU

/* WinSock error codes */
#define WSAEFAULT                  10014
#define WSAEINVAL                  10022
#define WSAEMFILE                  10024
#define WSAEWOULDBLOCK             10035
#define WSAENOTSOCK                10038
#define WSAEAFNOSUPPORT            10047
#define WSAECONNRESET              10054
#define WSAETIMEDOUT               10060
#define WSAECONNREFUSED            10061
#define WSANOTINITIALISED          10093
#define WSAHOST_NOT_FOUND          11001

typedef struct _APEX_NET_LIVE_PEER {
    uint32_t IpAddr;
    uint16_t Port;
    uint16_t Reserved;
} APEX_NET_LIVE_PEER;

typedef struct _APEX_NET_IO_ARGS {
    uint32_t SockId;
    uint32_t FlagsOrTimeoutMs;
    uint64_t UserBuf;
    uint32_t LenOrCap;
    uint32_t DstIp;
    uint16_t DstPort;
    uint16_t Reserved;
    uint64_t OutLenPtr;
    uint64_t OutPeerPtr;
} APEX_NET_IO_ARGS;

typedef struct _WSADATA {
    uint16_t wVersion;
    uint16_t wHighVersion;
    uint16_t iMaxSockets;
    uint16_t iMaxUdpDg;
    char    *lpVendorInfo;
    char     szDescription[257];
    char     szSystemStatus[129];
} WSADATA;

typedef struct _SOCKADDR_IN {
    int16_t  sin_family;
    uint16_t sin_port;
    uint32_t sin_addr;
    uint8_t  sin_zero[8];
} SOCKADDR_IN;

typedef struct _HOSTENT {
    char   *h_name;
    char  **h_aliases;
    int16_t h_addrtype;
    int16_t h_length;
    char  **h_addr_list;
} HOSTENT;

typedef struct _ADDRINFOA {
    int32_t           ai_flags;
    int32_t           ai_family;
    int32_t           ai_socktype;
    int32_t           ai_protocol;
    size_t            ai_addrlen;
    char             *ai_canonname;
    struct _SOCKADDR_IN *ai_addr;
    struct _ADDRINFOA *ai_next;
} ADDRINFOA;

static int32_t  g_WsaRefCount  = 0;
static int32_t  g_WsaLastError = 0;

/* Static storage for gethostbyname / inet_ntoa / getaddrinfo (freestanding DLL) */
static char        g_HostNameBuf[128];
static uint32_t    g_HostAddrVal = 0U;
static char       *g_HostAddrList[2] = { (char *)&g_HostAddrVal, NULL };
static char       *g_HostAliases[1]  = { NULL };
static HOSTENT     g_HostEnt;
static char        g_NtoaBuf[20];
static ADDRINFOA   g_StaticAddrInfo[8];
static SOCKADDR_IN g_StaticSockAddr[8];
static uint8_t     g_StaticAddrUsed[8];

static inline int32_t ws2_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    register uint64_t r10 __asm__("r10") = a0;
    register uint64_t rdx __asm__("rdx") = a1;
    register uint64_t r8  __asm__("r8")  = a2;
    register uint64_t r9  __asm__("r9")  = a3;
    uint64_t ret;
    __asm__ __volatile__ (
        "syscall"
        : "=a"(ret), "+r"(r10), "+r"(rdx), "+r"(r8), "+r"(r9)
        : "a"(ord)
        : "rcx", "r11", "memory"
    );
    return (int32_t)ret;
}

static uint16_t bswap16(uint16_t v) {
    return (uint16_t)((v >> 8) | (v << 8));
}

static uint32_t bswap32(uint32_t v) {
    return ((v & 0x000000FFU) << 24) |
           ((v & 0x0000FF00U) << 8)  |
           ((v & 0x00FF0000U) >> 8)  |
           ((v & 0xFF000000U) >> 24);
}

static void ws2_copy_str(char *dst, const char *src, size_t cap) {
    if (!dst || cap == 0U) return;
    size_t i = 0U;
    if (src) {
        while (src[i] != '\0' && i + 1U < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static uint16_t ws2_parse_port_str(const char *s) {
    if (!s || s[0] == '\0') return 0U;
    uint32_t v = 0U;
    for (size_t i = 0U; s[i] != '\0'; ++i) {
        if (s[i] < '0' || s[i] > '9') return 0U;
        v = v * 10U + (uint32_t)(s[i] - '0');
        if (v > 65535U) return 0U;
    }
    return (uint16_t)v;
}

int32_t WS2_API DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}

WS2_EXPORT uint16_t WS2_API htons(uint16_t hostshort) { return bswap16(hostshort); }
WS2_EXPORT uint16_t WS2_API ntohs(uint16_t netshort)  { return bswap16(netshort); }
WS2_EXPORT uint32_t WS2_API htonl(uint32_t hostlong)  { return bswap32(hostlong); }
WS2_EXPORT uint32_t WS2_API ntohl(uint32_t netlong)   { return bswap32(netlong); }

WS2_EXPORT uint32_t WS2_API inet_addr(const char *cp) {
    if (!cp) return INADDR_NONE;
    uint32_t parts[4] = { 0U, 0U, 0U, 0U };
    uint32_t p = 0U;
    int has_digit = 0;
    while (*cp != '\0') {
        if (*cp >= '0' && *cp <= '9') {
            parts[p] = parts[p] * 10U + (uint32_t)(*cp - '0');
            if (parts[p] > 255U) return INADDR_NONE;
            has_digit = 1;
        } else if (*cp == '.') {
            if (!has_digit || p >= 3U) return INADDR_NONE;
            p++;
            has_digit = 0;
        } else {
            return INADDR_NONE;
        }
        cp++;
    }
    if (!has_digit || p != 3U) return INADDR_NONE;
    /* Network byte order (a.b.c.d -> little-endian uint32_t with 'a' in lowest byte) */
    return parts[0] | (parts[1] << 8) | (parts[2] << 16) | (parts[3] << 24);
}

WS2_EXPORT char * WS2_API inet_ntoa(uint32_t in_addr_be) {
    uint8_t b0 = (uint8_t)(in_addr_be & 0xFFU);
    uint8_t b1 = (uint8_t)((in_addr_be >> 8) & 0xFFU);
    uint8_t b2 = (uint8_t)((in_addr_be >> 16) & 0xFFU);
    uint8_t b3 = (uint8_t)((in_addr_be >> 24) & 0xFFU);
    uint8_t octs[4] = { b0, b1, b2, b3 };
    size_t pos = 0U;
    for (int i = 0; i < 4; ++i) {
        if (i > 0) g_NtoaBuf[pos++] = '.';
        uint8_t v = octs[i];
        if (v >= 100U) {
            g_NtoaBuf[pos++] = (char)('0' + (v / 100U));
            g_NtoaBuf[pos++] = (char)('0' + ((v / 10U) % 10U));
            g_NtoaBuf[pos++] = (char)('0' + (v % 10U));
        } else if (v >= 10U) {
            g_NtoaBuf[pos++] = (char)('0' + (v / 10U));
            g_NtoaBuf[pos++] = (char)('0' + (v % 10U));
        } else {
            g_NtoaBuf[pos++] = (char)('0' + v);
        }
    }
    g_NtoaBuf[pos] = '\0';
    return g_NtoaBuf;
}

WS2_EXPORT int32_t WS2_API WSAGetLastError(void) {
    return g_WsaLastError;
}

WS2_EXPORT void WS2_API WSASetLastError(int32_t iError) {
    g_WsaLastError = iError;
}

WS2_EXPORT int32_t WS2_API WSAStartup(uint16_t wVersionRequested, WSADATA *lpWSAData) {
    if (!lpWSAData) return WSAEFAULT;
    lpWSAData->wVersion     = wVersionRequested ? wVersionRequested : 0x0202U;
    lpWSAData->wHighVersion = 0x0202U;
    lpWSAData->iMaxSockets  = 16U;
    lpWSAData->iMaxUdpDg    = 1400U;
    lpWSAData->lpVendorInfo = NULL;
    ws2_copy_str(lpWSAData->szDescription, "Apex OS WinSock 2.2", sizeof(lpWSAData->szDescription));
    ws2_copy_str(lpWSAData->szSystemStatus, "Running", sizeof(lpWSAData->szSystemStatus));
    g_WsaRefCount++;
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT int32_t WS2_API WSACleanup(void) {
    if (g_WsaRefCount <= 0) {
        g_WsaLastError = WSANOTINITIALISED;
        return SOCKET_ERROR;
    }
    g_WsaRefCount--;
    g_WsaLastError = 0;
    return 0;
}

#define WS2_SOCK_HANDLE_TAG 0x53000000ULL
#define WS2_SOL_SOCKET      0xFFFF
#define WS2_SO_SNDBUF       0x1001
#define WS2_SO_SNDTIMEO     0x1005
#define WS2_SO_RCVTIMEO     0x1006

typedef struct _WS2_SOCK_OPTS {
    uint32_t SndTimeoMs;
    uint32_t RcvTimeoMs;
    uint32_t SndBuf;
} WS2_SOCK_OPTS;

static WS2_SOCK_OPTS g_Ws2SockOpts[64];

static inline uint32_t ws2_handle_to_sid(uintptr_t s) {
    uint64_t raw = (uint64_t)s;
    if ((raw & 0xFF000000ULL) == WS2_SOCK_HANDLE_TAG) {
        raw &= 0x00FFFFFFULL;
    }
    return (raw > 0ULL) ? (uint32_t)(raw - 1ULL) : 0xFFFFFFFFU;
}

WS2_EXPORT uintptr_t WS2_API socket(int32_t af, int32_t type, int32_t protocol) {
    (void)protocol;
    if (af != AF_INET) {
        g_WsaLastError = WSAEAFNOSUPPORT;
        return INVALID_SOCKET;
    }
    uint32_t ktype = (type == SOCK_DGRAM) ? APEX_SOCK_DGRAM :
                     (type == SOCK_STREAM) ? APEX_SOCK_STREAM : 0U;
    if (ktype == 0U) {
        g_WsaLastError = WSAEINVAL;
        return INVALID_SOCKET;
    }
    uint32_t sid = 0U;
    int32_t st = ws2_syscall4(SYSCALL64_NET_SOCKET, (uint64_t)ktype, (uint64_t)(uintptr_t)&sid, 0ULL, 0ULL);
    if (st < 0) {
        g_WsaLastError = WSAEMFILE;
        return INVALID_SOCKET;
    }
    if (sid < 64U) {
        g_Ws2SockOpts[sid].SndTimeoMs = 3000U;
        g_Ws2SockOpts[sid].RcvTimeoMs = 3000U;
        g_Ws2SockOpts[sid].SndBuf     = 8192U;
    }
    g_WsaLastError = 0;
    return (uintptr_t)(WS2_SOCK_HANDLE_TAG | (uint64_t)(sid + 1U)); /* M66 native tagged SOCKET handle */
}

WS2_EXPORT int32_t WS2_API closesocket(uintptr_t s) {
    if (s == 0U || s == INVALID_SOCKET) {
        g_WsaLastError = WSAENOTSOCK;
        return SOCKET_ERROR;
    }
    int32_t st = ws2_syscall4(SYSCALL64_NET_CLOSE, (uint64_t)ws2_handle_to_sid(s), 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        g_WsaLastError = WSAENOTSOCK;
        return SOCKET_ERROR;
    }
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT int32_t WS2_API bind(uintptr_t s, const SOCKADDR_IN *addr, int32_t namelen) {
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    if (!addr || namelen < (int32_t)sizeof(SOCKADDR_IN)) { g_WsaLastError = WSAEINVAL; return SOCKET_ERROR; }
    uint16_t port = bswap16(addr->sin_port);
    int32_t st = ws2_syscall4(SYSCALL64_NET_BIND, (uint64_t)ws2_handle_to_sid(s), (uint64_t)port, 0ULL, 0ULL);
    if (st < 0) { g_WsaLastError = WSAEINVAL; return SOCKET_ERROR; }
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT int32_t WS2_API connect(uintptr_t s, const SOCKADDR_IN *addr, int32_t namelen) {
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    if (!addr || namelen < (int32_t)sizeof(SOCKADDR_IN)) { g_WsaLastError = WSAEINVAL; return SOCKET_ERROR; }
    uint32_t ip_host = bswap32(addr->sin_addr);
    uint16_t port_host = bswap16(addr->sin_port);
    int32_t st = ws2_syscall4(SYSCALL64_NET_CONNECT, (uint64_t)ws2_handle_to_sid(s),
                              (uint64_t)ip_host, (uint64_t)port_host, 4000ULL);
    if (st < 0) {
        g_WsaLastError = ((uint32_t)st == 0xC000020DU) ? WSAECONNREFUSED : WSAETIMEDOUT;
        return SOCKET_ERROR;
    }
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT int32_t WS2_API send(uintptr_t s, const char *buf, int32_t len, int32_t flags) {
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    if ((!buf && len > 0) || len < 0) { g_WsaLastError = WSAEINVAL; return SOCKET_ERROR; }
    uint32_t sent = 0U;
    APEX_NET_IO_ARGS args;
    args.SockId           = ws2_handle_to_sid(s);
    args.FlagsOrTimeoutMs = (uint32_t)flags;
    args.UserBuf          = (uint64_t)(uintptr_t)buf;
    args.LenOrCap         = (uint32_t)len;
    args.DstIp            = 0U;
    args.DstPort          = 0U;
    args.Reserved         = 0U;
    args.OutLenPtr        = (uint64_t)(uintptr_t)&sent;
    args.OutPeerPtr       = 0ULL;
    int32_t st = ws2_syscall4(SYSCALL64_NET_SEND, (uint64_t)(uintptr_t)&args, 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        g_WsaLastError = WSAECONNRESET;
        return SOCKET_ERROR;
    }
    g_WsaLastError = 0;
    return (int32_t)sent;
}

WS2_EXPORT int32_t WS2_API recv(uintptr_t s, char *buf, int32_t len, int32_t flags) {
    (void)flags;
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    if (!buf || len <= 0) { g_WsaLastError = WSAEINVAL; return SOCKET_ERROR; }
    uint32_t got = 0U;
    APEX_NET_IO_ARGS args;
    args.SockId           = ws2_handle_to_sid(s);
    uint32_t _rsid = ws2_handle_to_sid(s);
    args.FlagsOrTimeoutMs = (_rsid < 64U && g_Ws2SockOpts[_rsid].RcvTimeoMs > 0U) ? g_Ws2SockOpts[_rsid].RcvTimeoMs : 3000U;
    args.UserBuf          = (uint64_t)(uintptr_t)buf;
    args.LenOrCap         = (uint32_t)len;
    args.DstIp            = 0U;
    args.DstPort          = 0U;
    args.Reserved         = 0U;
    args.OutLenPtr        = (uint64_t)(uintptr_t)&got;
    args.OutPeerPtr       = 0ULL;
    int32_t st = ws2_syscall4(SYSCALL64_NET_RECV, (uint64_t)(uintptr_t)&args, 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        g_WsaLastError = ((uint32_t)st == 0xC000020DU) ? WSAECONNRESET : WSAETIMEDOUT;
        return SOCKET_ERROR;
    }
    g_WsaLastError = 0;
    return (int32_t)got;
}

WS2_EXPORT int32_t WS2_API sendto(uintptr_t s, const char *buf, int32_t len, int32_t flags,
                                  const SOCKADDR_IN *to, int32_t tolen) {
    (void)flags;
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    if (!to || tolen < (int32_t)sizeof(SOCKADDR_IN) || len < 0) { g_WsaLastError = WSAEINVAL; return SOCKET_ERROR; }
    uint32_t sent = 0U;
    APEX_NET_IO_ARGS args;
    args.SockId           = ws2_handle_to_sid(s);
    args.FlagsOrTimeoutMs = 0U;
    args.UserBuf          = (uint64_t)(uintptr_t)buf;
    args.LenOrCap         = (uint32_t)len;
    args.DstIp            = bswap32(to->sin_addr);
    args.DstPort          = bswap16(to->sin_port);
    args.Reserved         = 0U;
    args.OutLenPtr        = (uint64_t)(uintptr_t)&sent;
    args.OutPeerPtr       = 0ULL;
    int32_t st = ws2_syscall4(SYSCALL64_NET_SENDTO, (uint64_t)(uintptr_t)&args, 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        g_WsaLastError = WSAETIMEDOUT;
        return SOCKET_ERROR;
    }
    g_WsaLastError = 0;
    return (int32_t)sent;
}

WS2_EXPORT int32_t WS2_API recvfrom(uintptr_t s, char *buf, int32_t len, int32_t flags,
                                    SOCKADDR_IN *from, int32_t *fromlen) {
    (void)flags;
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    if (!buf || len <= 0) { g_WsaLastError = WSAEINVAL; return SOCKET_ERROR; }
    uint32_t got = 0U;
    APEX_NET_LIVE_PEER peer;
    peer.IpAddr = 0U; peer.Port = 0U; peer.Reserved = 0U;
    APEX_NET_IO_ARGS args;
    args.SockId           = ws2_handle_to_sid(s);
    uint32_t _rsid = ws2_handle_to_sid(s);
    args.FlagsOrTimeoutMs = (_rsid < 64U && g_Ws2SockOpts[_rsid].RcvTimeoMs > 0U) ? g_Ws2SockOpts[_rsid].RcvTimeoMs : 3000U;
    args.UserBuf          = (uint64_t)(uintptr_t)buf;
    args.LenOrCap         = (uint32_t)len;
    args.DstIp            = 0U;
    args.DstPort          = 0U;
    args.Reserved         = 0U;
    args.OutLenPtr        = (uint64_t)(uintptr_t)&got;
    args.OutPeerPtr       = (uint64_t)(uintptr_t)&peer;
    int32_t st = ws2_syscall4(SYSCALL64_NET_RECVFROM, (uint64_t)(uintptr_t)&args, 0ULL, 0ULL, 0ULL);
    if (st < 0) {
        g_WsaLastError = WSAETIMEDOUT;
        return SOCKET_ERROR;
    }
    if (from && fromlen && *fromlen >= (int32_t)sizeof(SOCKADDR_IN)) {
        from->sin_family = AF_INET;
        from->sin_port   = bswap16(peer.Port);
        from->sin_addr   = bswap32(peer.IpAddr);
        for (int i = 0; i < 8; ++i) from->sin_zero[i] = 0U;
        *fromlen = (int32_t)sizeof(SOCKADDR_IN);
    }
    g_WsaLastError = 0;
    return (int32_t)got;
}

WS2_EXPORT int32_t WS2_API shutdown(uintptr_t s, int32_t how) {
    (void)how;
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT int32_t WS2_API setsockopt(uintptr_t s, int32_t level, int32_t optname,
                                      const char *optval, int32_t optlen) {
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    uint32_t sid = ws2_handle_to_sid(s);
    if (level == WS2_SOL_SOCKET && optval && optlen >= 4 && sid < 64U) {
        uint32_t v = *(const uint32_t *)optval;
        if (optname == WS2_SO_SNDTIMEO)      g_Ws2SockOpts[sid].SndTimeoMs = v;
        else if (optname == WS2_SO_RCVTIMEO) g_Ws2SockOpts[sid].RcvTimeoMs = v;
        else if (optname == WS2_SO_SNDBUF)   g_Ws2SockOpts[sid].SndBuf     = v;
    }
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT int32_t WS2_API getsockopt(uintptr_t s, int32_t level, int32_t optname,
                                      char *optval, int32_t *optlen) {
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    uint32_t sid = ws2_handle_to_sid(s);
    if (optval && optlen && *optlen >= 4) {
        uint32_t out_v = 0U;
        if (level == WS2_SOL_SOCKET && sid < 64U) {
            if (optname == WS2_SO_SNDTIMEO)      out_v = g_Ws2SockOpts[sid].SndTimeoMs;
            else if (optname == WS2_SO_RCVTIMEO) out_v = g_Ws2SockOpts[sid].RcvTimeoMs;
            else if (optname == WS2_SO_SNDBUF)   out_v = g_Ws2SockOpts[sid].SndBuf;
        }
        *(uint32_t *)optval = out_v;
        *optlen = 4;
    }
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT int32_t WS2_API ioctlsocket(uintptr_t s, int32_t cmd, uint32_t *argp) {
    (void)cmd; (void)argp;
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT int32_t WS2_API WSAAsyncSelect(uintptr_t s, void *hWnd, uint32_t wMsg, int32_t lEvent) {
    (void)hWnd; (void)wMsg; (void)lEvent;
    if (s == 0U || s == INVALID_SOCKET) { g_WsaLastError = WSAENOTSOCK; return SOCKET_ERROR; }
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT int32_t WS2_API gethostname(char *name, int32_t namelen) {
    if (!name || namelen < 8) { g_WsaLastError = WSAEFAULT; return SOCKET_ERROR; }
    ws2_copy_str(name, "apex-os", (size_t)namelen);
    g_WsaLastError = 0;
    return 0;
}

WS2_EXPORT HOSTENT * WS2_API gethostbyname(const char *name) {
    if (!name || name[0] == '\0') { g_WsaLastError = WSAHOST_NOT_FOUND; return NULL; }
    uint32_t ip_host = 0U;
    int32_t st = ws2_syscall4(SYSCALL64_NET_DNS_RESOLVE, (uint64_t)(uintptr_t)name,
                              (uint64_t)(uintptr_t)&ip_host, 3500ULL, 0ULL);
    if (st < 0) {
        g_WsaLastError = WSAHOST_NOT_FOUND;
        return NULL;
    }
    ws2_copy_str(g_HostNameBuf, name, sizeof(g_HostNameBuf));
    g_HostAddrVal      = bswap32(ip_host);
    g_HostAddrList[0]  = (char *)&g_HostAddrVal;
    g_HostAddrList[1]  = NULL;
    g_HostEnt.h_name      = g_HostNameBuf;
    g_HostEnt.h_aliases   = g_HostAliases;
    g_HostEnt.h_addrtype  = AF_INET;
    g_HostEnt.h_length    = 4;
    g_HostEnt.h_addr_list = g_HostAddrList;
    g_WsaLastError = 0;
    return &g_HostEnt;
}

WS2_EXPORT int32_t WS2_API getaddrinfo(const char *pNodeName, const char *pServiceName,
                                       const ADDRINFOA *pHints, ADDRINFOA **ppResult) {
    if (!ppResult) return WSAEFAULT;
    *ppResult = NULL;
    uint32_t ip_host = 0x7F000001U; /* 127.0.0.1 if pNodeName is NULL */
    if (pNodeName && pNodeName[0] != '\0') {
        int32_t st = ws2_syscall4(SYSCALL64_NET_DNS_RESOLVE, (uint64_t)(uintptr_t)pNodeName,
                                  (uint64_t)(uintptr_t)&ip_host, 3500ULL, 0ULL);
        if (st < 0) {
            g_WsaLastError = WSAHOST_NOT_FOUND;
            return WSAHOST_NOT_FOUND;
        }
    }
    int slot = -1;
    for (int i = 0; i < 8; ++i) {
        if (!g_StaticAddrUsed[i]) { slot = i; break; }
    }
    if (slot < 0) return WSAEMFILE;
    g_StaticAddrUsed[slot] = 1U;

    SOCKADDR_IN *sa = &g_StaticSockAddr[slot];
    sa->sin_family = AF_INET;
    sa->sin_port   = bswap16(ws2_parse_port_str(pServiceName));
    sa->sin_addr   = bswap32(ip_host);
    for (int i = 0; i < 8; ++i) sa->sin_zero[i] = 0U;

    ADDRINFOA *ai = &g_StaticAddrInfo[slot];
    ai->ai_flags     = 0;
    ai->ai_family    = AF_INET;
    ai->ai_socktype  = (pHints && pHints->ai_socktype) ? pHints->ai_socktype : SOCK_STREAM;
    ai->ai_protocol  = (ai->ai_socktype == SOCK_DGRAM) ? IPPROTO_UDP : IPPROTO_TCP;
    ai->ai_addrlen   = sizeof(SOCKADDR_IN);
    ai->ai_canonname = NULL;
    ai->ai_addr      = sa;
    ai->ai_next      = NULL;
    *ppResult        = ai;
    g_WsaLastError   = 0;
    return 0;
}

WS2_EXPORT void WS2_API freeaddrinfo(ADDRINFOA *pAddrInfo) {
    if (!pAddrInfo) return;
    for (int i = 0; i < 8; ++i) {
        if (&g_StaticAddrInfo[i] == pAddrInfo) {
            g_StaticAddrUsed[i] = 0U;
            return;
        }
    }
}
