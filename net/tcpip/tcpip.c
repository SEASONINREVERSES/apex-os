#include "apex_types.h"
#include "apex_hal.h"
#include "apex_io.h"
#include "apex_net.h"

#define MAX_AFD_SOCKETS 16U

typedef struct _AFD_SOCKET {
    BOOLEAN  InUse;
    ULONG    AddressFamily;
    ULONG    SocketType;
    uint32_t LocalIp;
    uint16_t LocalPort;
} AFD_SOCKET;

static AFD_SOCKET g_Sockets[MAX_AFD_SOCKETS];

static inline uint16_t htons(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }
static inline uint32_t htonl(uint32_t v) {
    return ((v & 0xFFU) << 24) | ((v & 0xFF00U) << 8) |
           ((v >> 8) & 0xFF00U) | ((v >> 24) & 0xFFU);
}

uint16_t IpComputeChecksum(const void *data, SIZE_T len) {
    const uint8_t *b = (const uint8_t *)data;
    uint32_t sum = 0;
    for (SIZE_T i = 0; i + 1 < len; i += 2) {
        sum += ((uint16_t)b[i] << 8) | (uint16_t)b[i + 1];
    }
    if (len & 1U) sum += (uint16_t)b[len - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)(~sum);
}

typedef struct __attribute__((packed)) _ETH_HDR {
    uint8_t  Dst[6];
    uint8_t  Src[6];
    uint16_t EtherType;
} ETH_HDR;

typedef struct __attribute__((packed)) _ARP_PKT {
    ETH_HDR  Eth;
    uint16_t HwType;
    uint16_t ProtoType;
    uint8_t  HwLen;
    uint8_t  ProtoLen;
    uint16_t Opcode;
    uint8_t  SenderMac[6];
    uint32_t SenderIp;
    uint8_t  TargetMac[6];
    uint32_t TargetIp;
} ARP_PKT;

typedef struct __attribute__((packed)) _ICMP_PING_PKT {
    ETH_HDR  Eth;
    /* IPv4 Header (20 bytes) */
    uint8_t  VerIhl;
    uint8_t  Tos;
    uint16_t TotalLen;
    uint16_t Id;
    uint16_t FlagsFrag;
    uint8_t  Ttl;
    uint8_t  Proto;
    uint16_t IpChecksum;
    uint32_t SrcIp;
    uint32_t DstIp;
    /* ICMP Echo Header + 16-byte payload */
    uint8_t  Type;
    uint8_t  Code;
    uint16_t IcmpChecksum;
    uint16_t EchoId;
    uint16_t EchoSeq;
    uint8_t  Payload[16];
} ICMP_PING_PKT;

NTSTATUS NetPingGateway(void) {
    PNDIS_ADAPTER_INFO nic = NdisGetPrimaryAdapter();
    if (!nic->HardwarePresent) {
        HalDisplayString("[NET] No RTL8139 hardware NIC attached (boot QEMU with -device rtl8139).\n");
        return STATUS_UNSUCCESSFUL;
    }

    HalDisplayString("[NET] Resolving 10.0.2.2 via ARP broadcast...\n");
    ARP_PKT arp;
    for (int i = 0; i < 6; ++i) {
        arp.Eth.Dst[i]   = 0xFFU;
        arp.Eth.Src[i]   = nic->MacAddress[i];
        arp.SenderMac[i] = nic->MacAddress[i];
        arp.TargetMac[i] = 0x00U;
    }
    arp.Eth.EtherType = htons(0x0806U);
    arp.HwType        = htons(1U);
    arp.ProtoType     = htons(0x0800U);
    arp.HwLen         = 6;
    arp.ProtoLen      = 4;
    arp.Opcode        = htons(1U); /* ARP Request */
    arp.SenderIp      = htonl(nic->IpAddress);
    arp.TargetIp      = htonl(nic->GatewayIp);

    NdisTransmitRawFrame((const uint8_t *)&arp, sizeof(arp));

    uint8_t rx[1600];
    uint8_t gw_mac[6] = { 0 };
    BOOLEAN got_arp   = FALSE;

    for (ULONG tries = 0; tries < 500000U; ++tries) {
        uint16_t n = NdisPollReceiveFrame(rx, sizeof(rx));
        if (n >= sizeof(ARP_PKT)) {
            const ARP_PKT *r = (const ARP_PKT *)rx;
            if (r->Eth.EtherType == htons(0x0806U) && r->Opcode == htons(2U) &&
                r->SenderIp == htonl(nic->GatewayIp)) {
                for (int i = 0; i < 6; ++i) gw_mac[i] = r->SenderMac[i];
                got_arp = TRUE;
                break;
            }
        }
    }

    if (!got_arp) {
        HalDisplayString("[NET] ARP timeout waiting for 10.0.2.2.\n");
        return STATUS_UNSUCCESSFUL;
    }
    HalDisplayString("[NET] ARP resolved 10.0.2.2! Sending ICMP Echo Request...\n");

    ICMP_PING_PKT ping;
    for (int i = 0; i < 6; ++i) {
        ping.Eth.Dst[i] = gw_mac[i];
        ping.Eth.Src[i] = nic->MacAddress[i];
    }
    ping.Eth.EtherType = htons(0x0800U);
    ping.VerIhl        = 0x45U;
    ping.Tos           = 0;
    ping.TotalLen      = htons(20U + 24U);
    ping.Id            = htons(0x4150U);
    ping.FlagsFrag     = 0;
    ping.Ttl           = 64;
    ping.Proto         = 1; /* ICMP */
    ping.IpChecksum    = 0;
    ping.SrcIp         = htonl(nic->IpAddress);
    ping.DstIp         = htonl(nic->GatewayIp);
    ping.IpChecksum    = htons(IpComputeChecksum(&ping.VerIhl, 20U));

    ping.Type          = 8; /* Echo Request */
    ping.Code          = 0;
    ping.IcmpChecksum  = 0;
    ping.EchoId        = htons(0x1337U);
    ping.EchoSeq       = htons(1U);
    for (int i = 0; i < 16; ++i) ping.Payload[i] = (uint8_t)('A' + i);
    ping.IcmpChecksum  = htons(IpComputeChecksum(&ping.Type, 24U));

    NdisTransmitRawFrame((const uint8_t *)&ping, sizeof(ping));

    for (ULONG tries = 0; tries < 500000U; ++tries) {
        uint16_t n = NdisPollReceiveFrame(rx, sizeof(rx));
        if (n >= sizeof(ICMP_PING_PKT)) {
            const ICMP_PING_PKT *rep = (const ICMP_PING_PKT *)rx;
            if (rep->Eth.EtherType == htons(0x0800U) && rep->Proto == 1U &&
                rep->Type == 0U && rep->EchoId == htons(0x1337U)) {
                HalDisplayString("[NET] Reply from 10.0.2.2: bytes=16 TTL=");
                HalPrintDec(rep->Ttl);
                HalDisplayString(" (ICMP Echo Reply PASS!)\n");
                return STATUS_SUCCESS;
            }
        }
    }

    HalDisplayString("[NET] ICMP Echo Request timed out.\n");
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS TcpIpInitialize(void) {
    for (ULONG i = 0; i < MAX_AFD_SOCKETS; ++i) g_Sockets[i].InUse = FALSE;

    PDRIVER_OBJECT tcp_drv = IoCreateDriver("tcpip.sys");
    if (tcp_drv) {
        PDEVICE_OBJECT dev = NULL;
        IoCreateDevice(tcp_drv, 0, "\\Device\\Tcp", DO_DIRECT_IO, &dev);
        IoCreateDevice(tcp_drv, 0, "\\Device\\Udp", DO_DIRECT_IO, &dev);
    }

    PDRIVER_OBJECT afd_drv = IoCreateDriver("afd.sys");
    if (afd_drv) {
        PDEVICE_OBJECT dev = NULL;
        IoCreateDevice(afd_drv, 0, "\\Device\\Afd", DO_BUFFERED_IO, &dev);
    }

    ULONG s1 = 0, s2 = 0;
    if (NT_SUCCESS(AfdCreateSocket(AF_INET, SOCK_STREAM, &s1))) AfdBindSocket(s1, 0x0A00020FU, 135);
    if (NT_SUCCESS(AfdCreateSocket(AF_INET, SOCK_STREAM, &s2))) AfdBindSocket(s2, 0x0A00020FU, 445);
    return STATUS_SUCCESS;
}

NTSTATUS AfdCreateSocket(ULONG af, ULONG type, ULONG *out_sock_id) {
    if (!out_sock_id) return STATUS_INVALID_PARAMETER;
    for (ULONG i = 0; i < MAX_AFD_SOCKETS; ++i) {
        if (!g_Sockets[i].InUse) {
            g_Sockets[i].InUse = TRUE;
            g_Sockets[i].AddressFamily = af;
            g_Sockets[i].SocketType    = type;
            g_Sockets[i].LocalIp       = 0;
            g_Sockets[i].LocalPort     = 0;
            *out_sock_id = i + 1U;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

NTSTATUS AfdBindSocket(ULONG sock_id, uint32_t ipv4_addr, uint16_t port) {
    if (sock_id == 0 || sock_id > MAX_AFD_SOCKETS || !g_Sockets[sock_id - 1U].InUse) return STATUS_INVALID_HANDLE;
    g_Sockets[sock_id - 1U].LocalIp   = ipv4_addr;
    g_Sockets[sock_id - 1U].LocalPort = port;
    return STATUS_SUCCESS;
}

NTSTATUS AfdCloseSocket(ULONG sock_id) {
    if (sock_id == 0 || sock_id > MAX_AFD_SOCKETS || !g_Sockets[sock_id - 1U].InUse) return STATUS_INVALID_HANDLE;
    g_Sockets[sock_id - 1U].InUse = FALSE;
    return STATUS_SUCCESS;
}

static void print_hex_byte(uint8_t v) {
    static const char h[] = "0123456789ABCDEF";
    HalPutChar(h[(v >> 4) & 0xFU]);
    HalPutChar(h[v & 0xFU]);
}

void NetDumpStatus(void) {
    PNDIS_ADAPTER_INFO nic = NdisGetPrimaryAdapter();
    HalDisplayString("Layered Network Stack (NDIS -> TDI -> AFD):\n");
    HalDisplayString("  Adapter   : "); HalDisplayString(nic->AdapterName);
    HalDisplayString(nic->HardwarePresent ? " [PCI DMA HW]\n" : " [Software]\n");
    HalDisplayString("  MAC Addr  : ");
    for (int i = 0; i < 6; ++i) {
        print_hex_byte(nic->MacAddress[i]);
        if (i < 5) HalPutChar(':');
    }
    HalDisplayString("\n  IPv4 / GW : 10.0.2.15 / 10.0.2.2 (TX=");
    HalPrintDec(nic->TxPackets); HalDisplayString(", RX=");
    HalPrintDec(nic->RxPackets); HalDisplayString(")\n");
}
