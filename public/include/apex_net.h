#ifndef APEX_NET_H
#define APEX_NET_H

#include "apex_types.h"

#define OID_802_3_CURRENT_ADDRESS 0x01010102U
#define OID_GEN_LINK_SPEED        0x00010107U

typedef struct _NDIS_BUFFER {
    struct _NDIS_BUFFER *Next;
    PVOID                VirtualAddress;
    ULONG                Length;
} NDIS_BUFFER, *PNDIS_BUFFER;

typedef struct _NDIS_PACKET {
    PNDIS_BUFFER Head;
    ULONG        TotalLength;
    ULONG        Flags;
} NDIS_PACKET, *PNDIS_PACKET;

typedef struct _NDIS_ADAPTER_INFO {
    PCSTR    AdapterName;
    BOOLEAN  HardwarePresent;
    uint16_t IoBase;
    uint8_t  MacAddress[6];
    uint32_t IpAddress;     /* 10.0.2.15 (QEMU SLIRP default) */
    uint32_t GatewayIp;     /* 10.0.2.2 */
    ULONG    TxPackets;
    ULONG    RxPackets;
} NDIS_ADAPTER_INFO, *PNDIS_ADAPTER_INFO;

/* NDIS Wrapper + RTL8139 Hardware DMA Miniport */
NTSTATUS           NdisInitialize(void);
PNDIS_ADAPTER_INFO NdisGetPrimaryAdapter(void);
NTSTATUS           NdisSendPacket(PNDIS_PACKET packet);
NTSTATUS           NdisTransmitRawFrame(const uint8_t *frame, uint16_t length);
uint16_t           NdisPollReceiveFrame(uint8_t *out_frame, uint16_t max_len);

/* TCP/IPv4 + ARP + ICMP + TDI + AFD */
#define AF_INET      2U
#define SOCK_STREAM  1U
#define SOCK_DGRAM   2U

NTSTATUS TcpIpInitialize(void);
uint16_t IpComputeChecksum(const void *data, SIZE_T len);
NTSTATUS NetPingGateway(void);
NTSTATUS AfdCreateSocket(ULONG af, ULONG type, ULONG *out_sock_id);
NTSTATUS AfdBindSocket(ULONG sock_id, uint32_t ipv4_addr, uint16_t port);
NTSTATUS AfdCloseSocket(ULONG sock_id);
void     NetDumpStatus(void);

#endif /* APEX_NET_H */
