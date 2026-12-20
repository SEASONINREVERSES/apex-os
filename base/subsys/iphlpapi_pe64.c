/* ============================================================================
 * Apex OS Milestone 53 — Ring 3 IPHLPAPI.DLL (PE32+ IP Helper API)
 * MIT-licensed implementation of GetNetworkParams, GetAdaptersInfo, and
 * GetBestInterface backed by SYSCALL64_NET_GET_INFO (0x2008).
 * ============================================================================ */

#include <stdint.h>
#include <stddef.h>

#define IPH_EXPORT __declspec(dllexport)
#define IPH_API    __attribute__((ms_abi))

#define SYSCALL64_NET_GET_INFO     0x2008ULL

#define ERROR_SUCCESS              0U
#define ERROR_INVALID_PARAMETER    87U
#define ERROR_BUFFER_OVERFLOW      111U
#define ERROR_NO_DATA              232U

typedef struct _APEX_NET_LIVE_INFO {
    uint32_t HardwarePresent;
    uint32_t DhcpBound;
    uint32_t IpAddr;
    uint32_t Netmask;
    uint32_t GatewayIp;
    uint32_t DnsServerIp;
    uint32_t LeaseSec;
    uint32_t TxPackets;
    uint32_t RxPackets;
    uint8_t  MacAddress[6];
    uint8_t  Reserved[2];
} APEX_NET_LIVE_INFO;

typedef struct _IP_ADDRESS_STRING {
    char String[16];
} IP_ADDRESS_STRING;

typedef struct _IP_ADDR_STRING {
    struct _IP_ADDR_STRING *Next;
    IP_ADDRESS_STRING       IpAddress;
    IP_ADDRESS_STRING       IpMask;
    uint32_t                Context;
} IP_ADDR_STRING;

typedef struct _FIXED_INFO {
    char            HostName[132];
    char            DomainName[132];
    IP_ADDR_STRING *CurrentDnsServer;
    IP_ADDR_STRING  DnsServerList;
    uint32_t        NodeType;
    char            ScopeId[260];
    uint32_t        EnableRouting;
    uint32_t        EnableProxy;
    uint32_t        EnableDns;
} FIXED_INFO;

typedef struct _IP_ADAPTER_INFO {
    struct _IP_ADAPTER_INFO *Next;
    uint32_t                 ComboIndex;
    char                     AdapterName[260];
    char                     Description[132];
    uint32_t                 AddressLength;
    uint8_t                  Address[8];
    uint32_t                 Index;
    uint32_t                 Type;
    uint32_t                 DhcpEnabled;
    IP_ADDR_STRING          *CurrentIpAddress;
    IP_ADDR_STRING           IpAddressList;
    IP_ADDR_STRING           GatewayList;
    IP_ADDR_STRING           DhcpServer;
    int32_t                  HaveWins;
    IP_ADDR_STRING           PrimaryWinsServer;
    IP_ADDR_STRING           SecondaryWinsServer;
    int64_t                  LeaseObtained;
    int64_t                  LeaseExpires;
} IP_ADAPTER_INFO;

static inline int32_t iph_syscall4(uint64_t ord, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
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

static void iph_zero(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0U; i < n; ++i) p[i] = 0U;
}

static void iph_copy_str(char *dst, const char *src, size_t cap) {
    size_t i = 0U;
    while (src && src[i] != '\0' && i + 1U < cap) {
        dst[i] = src[i];
        i++;
    }
    if (cap > 0U) dst[i] = '\0';
}

static void iph_format_ip(uint32_t ip_host, char out[16]) {
    uint8_t octs[4] = {
        (uint8_t)((ip_host >> 24) & 0xFFU),
        (uint8_t)((ip_host >> 16) & 0xFFU),
        (uint8_t)((ip_host >> 8)  & 0xFFU),
        (uint8_t)(ip_host & 0xFFU)
    };
    size_t pos = 0U;
    for (int i = 0; i < 4; ++i) {
        if (i > 0) out[pos++] = '.';
        uint8_t v = octs[i];
        if (v >= 100U) {
            out[pos++] = (char)('0' + (v / 100U));
            out[pos++] = (char)('0' + ((v / 10U) % 10U));
            out[pos++] = (char)('0' + (v % 10U));
        } else if (v >= 10U) {
            out[pos++] = (char)('0' + (v / 10U));
            out[pos++] = (char)('0' + (v % 10U));
        } else {
            out[pos++] = (char)('0' + v);
        }
    }
    out[pos] = '\0';
}

int32_t IPH_API DllMain(void *hinst, uint32_t reason, void *reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return 1;
}

IPH_EXPORT uint32_t IPH_API GetNetworkParams(FIXED_INFO *pFixedInfo, uint32_t *pOutBufLen) {
    if (!pOutBufLen) return ERROR_INVALID_PARAMETER;
    if (!pFixedInfo || *pOutBufLen < (uint32_t)sizeof(FIXED_INFO)) {
        *pOutBufLen = (uint32_t)sizeof(FIXED_INFO);
        return ERROR_BUFFER_OVERFLOW;
    }
    APEX_NET_LIVE_INFO info;
    iph_zero(&info, sizeof(info));
    if (iph_syscall4(SYSCALL64_NET_GET_INFO, (uint64_t)(uintptr_t)&info, sizeof(info), 0ULL, 0ULL) < 0) {
        return ERROR_NO_DATA;
    }
    iph_zero(pFixedInfo, sizeof(FIXED_INFO));
    iph_copy_str(pFixedInfo->HostName, "apex-os", sizeof(pFixedInfo->HostName));
    iph_copy_str(pFixedInfo->DomainName, "local", sizeof(pFixedInfo->DomainName));
    iph_format_ip(info.DnsServerIp, pFixedInfo->DnsServerList.IpAddress.String);
    pFixedInfo->CurrentDnsServer = &pFixedInfo->DnsServerList;
    pFixedInfo->NodeType         = 1U;
    pFixedInfo->EnableDns        = (info.DnsServerIp != 0U) ? 1U : 0U;
    *pOutBufLen                  = (uint32_t)sizeof(FIXED_INFO);
    return ERROR_SUCCESS;
}

IPH_EXPORT uint32_t IPH_API GetAdaptersInfo(IP_ADAPTER_INFO *pAdapterInfo, uint32_t *pOutBufLen) {
    if (!pOutBufLen) return ERROR_INVALID_PARAMETER;
    if (!pAdapterInfo || *pOutBufLen < (uint32_t)sizeof(IP_ADAPTER_INFO)) {
        *pOutBufLen = (uint32_t)sizeof(IP_ADAPTER_INFO);
        return ERROR_BUFFER_OVERFLOW;
    }
    APEX_NET_LIVE_INFO info;
    iph_zero(&info, sizeof(info));
    if (iph_syscall4(SYSCALL64_NET_GET_INFO, (uint64_t)(uintptr_t)&info, sizeof(info), 0ULL, 0ULL) < 0) {
        return ERROR_NO_DATA;
    }
    iph_zero(pAdapterInfo, sizeof(IP_ADAPTER_INFO));
    iph_copy_str(pAdapterInfo->AdapterName, "NetAdapter0", sizeof(pAdapterInfo->AdapterName));
    iph_copy_str(pAdapterInfo->Description, "RTL8139 (Apex NDIS Miniport)", sizeof(pAdapterInfo->Description));
    pAdapterInfo->AddressLength = 6U;
    for (int i = 0; i < 6; ++i) pAdapterInfo->Address[i] = info.MacAddress[i];
    pAdapterInfo->Index       = 1U;
    pAdapterInfo->Type        = 6U; /* MIB_IF_TYPE_ETHERNET */
    pAdapterInfo->DhcpEnabled = info.DhcpBound ? 1U : 0U;
    iph_format_ip(info.IpAddr, pAdapterInfo->IpAddressList.IpAddress.String);
    iph_format_ip(info.Netmask, pAdapterInfo->IpAddressList.IpMask.String);
    pAdapterInfo->CurrentIpAddress = &pAdapterInfo->IpAddressList;
    iph_format_ip(info.GatewayIp, pAdapterInfo->GatewayList.IpAddress.String);
    iph_format_ip(info.GatewayIp, pAdapterInfo->DhcpServer.IpAddress.String);
    *pOutBufLen = (uint32_t)sizeof(IP_ADAPTER_INFO);
    return ERROR_SUCCESS;
}

IPH_EXPORT uint32_t IPH_API GetBestInterface(uint32_t dwDestAddr, uint32_t *pdwBestIfIndex) {
    (void)dwDestAddr;
    if (!pdwBestIfIndex) return ERROR_INVALID_PARAMETER;
    *pdwBestIfIndex = 1U;
    return ERROR_SUCCESS;
}
