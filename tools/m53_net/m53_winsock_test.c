/* ============================================================================
 * Apex OS Milestone 53 — Ring 3 WinSock2 & IP Helper Qualification App
 * Real x86_64 PE32+ executable importing KERNEL32.DLL, WS2_32.DLL, IPHLPAPI.DLL.
 * Verifies:
 *   1. IPHLPAPI.DLL!GetNetworkParams + GetAdaptersInfo (DHCP IP/GW/DNS)
 *   2. WS2_32.DLL!WSAStartup + gethostname + gethostbyname + getaddrinfo
 *   3. Live TCP HTTP/1.0 GET to 10.0.2.2:18053 (QEMU SLIRP -> host HTTP server)
 *   4. Live UDP echo round-trip to 10.0.2.2:19053 (QEMU SLIRP -> host UDP server)
 * ============================================================================ */

#include <stdint.h>
#include <stddef.h>

#define WINAPI __attribute__((ms_abi))
#define STD_OUTPUT_HANDLE ((uint32_t)-11)

typedef void *HANDLE;

__declspec(dllimport) HANDLE   WINAPI GetStdHandle(uint32_t nStdHandle);
__declspec(dllimport) int32_t  WINAPI WriteConsoleA(HANDLE h, const void *buf, uint32_t n, uint32_t *wr, void *res);
__declspec(dllimport) void     WINAPI ExitProcess(uint32_t code);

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
    SOCKADDR_IN      *ai_addr;
    struct _ADDRINFOA *ai_next;
} ADDRINFOA;

__declspec(dllimport) int32_t   WINAPI WSAStartup(uint16_t ver, WSADATA *data);
__declspec(dllimport) int32_t   WINAPI WSACleanup(void);
__declspec(dllimport) int32_t   WINAPI WSAGetLastError(void);
__declspec(dllimport) uintptr_t WINAPI socket(int32_t af, int32_t type, int32_t proto);
__declspec(dllimport) int32_t   WINAPI closesocket(uintptr_t s);
__declspec(dllimport) int32_t   WINAPI bind(uintptr_t s, const SOCKADDR_IN *addr, int32_t len);
__declspec(dllimport) int32_t   WINAPI connect(uintptr_t s, const SOCKADDR_IN *addr, int32_t len);
__declspec(dllimport) int32_t   WINAPI send(uintptr_t s, const char *buf, int32_t len, int32_t flags);
__declspec(dllimport) int32_t   WINAPI recv(uintptr_t s, char *buf, int32_t len, int32_t flags);
__declspec(dllimport) int32_t   WINAPI sendto(uintptr_t s, const char *buf, int32_t len, int32_t flags, const SOCKADDR_IN *to, int32_t tolen);
__declspec(dllimport) int32_t   WINAPI recvfrom(uintptr_t s, char *buf, int32_t len, int32_t flags, SOCKADDR_IN *from, int32_t *fromlen);
__declspec(dllimport) int32_t   WINAPI gethostname(char *name, int32_t len);
__declspec(dllimport) HOSTENT * WINAPI gethostbyname(const char *name);
__declspec(dllimport) int32_t   WINAPI getaddrinfo(const char *node, const char *svc, const ADDRINFOA *hints, ADDRINFOA **res);
__declspec(dllimport) void      WINAPI freeaddrinfo(ADDRINFOA *res);
__declspec(dllimport) uint16_t  WINAPI htons(uint16_t v);
__declspec(dllimport) uint32_t  WINAPI inet_addr(const char *cp);

typedef struct _IP_ADDRESS_STRING { char String[16]; } IP_ADDRESS_STRING;
typedef struct _IP_ADDR_STRING {
    struct _IP_ADDR_STRING *Next;
    IP_ADDRESS_STRING IpAddress;
    IP_ADDRESS_STRING IpMask;
    uint32_t Context;
} IP_ADDR_STRING;
typedef struct _FIXED_INFO {
    char HostName[132];
    char DomainName[132];
    IP_ADDR_STRING *CurrentDnsServer;
    IP_ADDR_STRING DnsServerList;
    uint32_t NodeType;
    char ScopeId[260];
    uint32_t EnableRouting;
    uint32_t EnableProxy;
    uint32_t EnableDns;
} FIXED_INFO;
typedef struct _IP_ADAPTER_INFO {
    struct _IP_ADAPTER_INFO *Next;
    uint32_t ComboIndex;
    char AdapterName[260];
    char Description[132];
    uint32_t AddressLength;
    uint8_t Address[8];
    uint32_t Index;
    uint32_t Type;
    uint32_t DhcpEnabled;
    IP_ADDR_STRING *CurrentIpAddress;
    IP_ADDR_STRING IpAddressList;
    IP_ADDR_STRING GatewayList;
    IP_ADDR_STRING DhcpServer;
    int32_t HaveWins;
    IP_ADDR_STRING PrimaryWinsServer;
    IP_ADDR_STRING SecondaryWinsServer;
    int64_t LeaseObtained;
    int64_t LeaseExpires;
} IP_ADAPTER_INFO;

__declspec(dllimport) uint32_t WINAPI GetNetworkParams(FIXED_INFO *pFixedInfo, uint32_t *pOutBufLen);
__declspec(dllimport) uint32_t WINAPI GetAdaptersInfo(IP_ADAPTER_INFO *pAdapterInfo, uint32_t *pOutBufLen);

static void puts_con(const char *s) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    uint32_t n = 0U;
    while (s[n] != '\0') n++;
    uint32_t wr = 0U;
    WriteConsoleA(h, s, n, &wr, NULL);
}

static int str_contains(const char *hay, uint32_t hay_len, const char *needle) {
    uint32_t nlen = 0U;
    while (needle[nlen] != '\0') nlen++;
    if (nlen == 0U || hay_len < nlen) return 0;
    for (uint32_t i = 0U; i + nlen <= hay_len; ++i) {
        uint32_t j = 0U;
        while (j < nlen && hay[i + j] == needle[j]) j++;
        if (j == nlen) return 1;
    }
    return 0;
}

static void fail_exit(const char *step) {
    puts_con("[M53_WINSOCK_TEST] FAIL step=");
    puts_con(step);
    puts_con("\r\n");
    ExitProcess(1U);
}

void WINAPI mainCRTStartup(void) {
    /* 1. Verify IPHLPAPI.DLL */
    FIXED_INFO fi;
    uint32_t fi_len = (uint32_t)sizeof(fi);
    if (GetNetworkParams(&fi, &fi_len) != 0U || fi.HostName[0] == '\0' || fi.DnsServerList.IpAddress.String[0] == '\0') {
        fail_exit("GetNetworkParams");
    }
    IP_ADAPTER_INFO ai;
    uint32_t ai_len = (uint32_t)sizeof(ai);
    if (GetAdaptersInfo(&ai, &ai_len) != 0U || ai.IpAddressList.IpAddress.String[0] == '\0') {
        fail_exit("GetAdaptersInfo");
    }

    /* 2. Verify WS2_32.DLL WSAStartup, gethostname, gethostbyname, getaddrinfo */
    WSADATA wsa;
    if (WSAStartup(0x0202U, &wsa) != 0) fail_exit("WSAStartup");
    char hn[32];
    if (gethostname(hn, sizeof(hn)) != 0) fail_exit("gethostname");

    HOSTENT *he = gethostbyname("10.0.2.2");
    if (!he || !he->h_addr_list || !he->h_addr_list[0]) fail_exit("gethostbyname");

    ADDRINFOA *res = NULL;
    if (getaddrinfo("10.0.2.2", "18053", NULL, &res) != 0 || !res || !res->ai_addr) {
        fail_exit("getaddrinfo");
    }
    SOCKADDR_IN http_addr = *res->ai_addr;
    freeaddrinfo(res);

    /* 3. Live TCP HTTP/1.0 GET to 10.0.2.2:18053 */
    uintptr_t tsock = socket(2, 1, 6);
    if (tsock == ~(uintptr_t)0) fail_exit("tcp_socket");
    if (connect(tsock, &http_addr, (int32_t)sizeof(http_addr)) != 0) fail_exit("tcp_connect");

    const char *req = "GET /apex-m53 HTTP/1.0\r\nHost: 10.0.2.2\r\n\r\n";
    int32_t req_len = 0;
    while (req[req_len] != '\0') req_len++;
    if (send(tsock, req, req_len, 0) != req_len) fail_exit("tcp_send");

    char rxbuf[1024];
    uint32_t total = 0U;
    for (int iter = 0; iter < 8 && total + 1U < sizeof(rxbuf); ++iter) {
        int32_t n = recv(tsock, rxbuf + total, (int32_t)(sizeof(rxbuf) - 1U - total), 0);
        if (n <= 0) break;
        total += (uint32_t)n;
        if (str_contains(rxbuf, total, "APEX_M53_HTTP_OK_2026")) break;
    }
    rxbuf[total] = '\0';
    closesocket(tsock);
    if (!str_contains(rxbuf, total, "APEX_M53_HTTP_OK_2026")) fail_exit("tcp_http_body");

    /* 4. Live UDP echo to 10.0.2.2:19053 */
    uintptr_t usock = socket(2, 2, 17);
    if (usock == ~(uintptr_t)0) fail_exit("udp_socket");

    SOCKADDR_IN laddr;
    laddr.sin_family = 2;
    laddr.sin_port   = htons(42053U);
    laddr.sin_addr   = 0U;
    for (int i = 0; i < 8; ++i) laddr.sin_zero[i] = 0U;
    if (bind(usock, &laddr, (int32_t)sizeof(laddr)) != 0) fail_exit("udp_bind");

    SOCKADDR_IN upeer;
    upeer.sin_family = 2;
    upeer.sin_port   = htons(19053U);
    upeer.sin_addr   = inet_addr("10.0.2.2");
    for (int i = 0; i < 8; ++i) upeer.sin_zero[i] = 0U;

    const char *ping = "APEX_M53_UDP_PING";
    if (sendto(usock, ping, 17, 0, &upeer, (int32_t)sizeof(upeer)) != 17) fail_exit("udp_sendto");

    char ubuf[128];
    SOCKADDR_IN from;
    int32_t fromlen = (int32_t)sizeof(from);
    int32_t un = recvfrom(usock, ubuf, sizeof(ubuf) - 1U, 0, &from, &fromlen);
    closesocket(usock);
    if (un <= 0 || !str_contains(ubuf, (uint32_t)un, "APEX_M53_UDP_PONG")) fail_exit("udp_echo_body");

    if (WSACleanup() != 0) fail_exit("WSACleanup");

    puts_con("[M53_WINSOCK_TEST] PASS (iphlpapi=OK tcp_http=OK udp_echo=OK addrinfo=OK)\r\n");
    ExitProcess(0U);
}
