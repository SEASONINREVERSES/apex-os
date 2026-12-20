#ifndef APEX_NET_LIVE_H
#define APEX_NET_LIVE_H

#include "apex_types.h"
#include "apex_net_m36.h"

/* ============================================================================
 * Apex OS Milestone 53 — Persistent Live Kernel Network Service & CSPRNG
 * Bridges APEX_NET_STACK onto the real RTL8139 PCI DMA driver (net/ndis/ndis.c)
 * for live DHCPv4, ARP, RFC 1035 UDP DNS, UDP datagrams, and RFC 793 TCP
 * sockets accessible to both kernel shell commands and Ring 3 WS2_32/IPHLPAPI.
 * ============================================================================ */

typedef struct _APEX_NET_LIVE_INFO {
    uint32_t HardwarePresent;
    uint32_t DhcpBound;
    uint32_t IpAddr;       /* Host byte order (APEX_IPV4(a,b,c,d)) */
    uint32_t Netmask;      /* Host byte order */
    uint32_t GatewayIp;    /* Host byte order */
    uint32_t DnsServerIp;  /* Host byte order */
    uint32_t LeaseSec;
    uint32_t TxPackets;
    uint32_t RxPackets;
    uint8_t  MacAddress[6];
    uint8_t  Reserved[2];
} APEX_NET_LIVE_INFO;

typedef struct _APEX_NET_LIVE_PEER {
    uint32_t IpAddr;       /* Host byte order */
    uint16_t Port;         /* Host byte order */
    uint16_t Reserved;
} APEX_NET_LIVE_PEER;

/* Syscall packed argument structs (Ring 3 <-> Ring 0 ABI) */
typedef struct _APEX_NET_IO_ARGS {
    uint32_t SockId;
    uint32_t FlagsOrTimeoutMs;
    uint64_t UserBuf;
    uint32_t LenOrCap;
    uint32_t DstIp;        /* Host byte order (used by SENDTO) */
    uint16_t DstPort;      /* Host byte order (used by SENDTO) */
    uint16_t Reserved;
    uint64_t OutLenPtr;    /* uint32_t * */
    uint64_t OutPeerPtr;   /* APEX_NET_LIVE_PEER * (used by RECVFROM) */
} APEX_NET_IO_ARGS;

NTSTATUS NetLiveInit(void);
void     NetLivePumpRx(void);
NTSTATUS NetLiveDhcpAcquire(uint32_t timeout_ms);
NTSTATUS NetLiveEnsureRouteArp(uint32_t dst_ip, uint32_t timeout_ms);
NTSTATUS NetLiveDnsResolve(PCSTR hostname, uint32_t *out_ip, uint32_t timeout_ms);

NTSTATUS NetLiveSockCreate(uint32_t type, uint32_t *out_sock_id);
NTSTATUS NetLiveSockBind(uint32_t sock_id, uint16_t port);
NTSTATUS NetLiveSockConnect(uint32_t sock_id, uint32_t dst_ip, uint16_t dst_port, uint32_t timeout_ms);
NTSTATUS NetLiveSockSend(uint32_t sock_id, const void *buf, uint32_t len, uint32_t *out_sent);
NTSTATUS NetLiveSockRecv(uint32_t sock_id, void *buf, uint32_t cap, uint32_t timeout_ms, uint32_t *out_len);
NTSTATUS NetLiveSockSendTo(uint32_t sock_id, uint32_t dst_ip, uint16_t dst_port,
                           const void *buf, uint32_t len, uint32_t *out_sent);
NTSTATUS NetLiveSockRecvFrom(uint32_t sock_id, void *buf, uint32_t cap, uint32_t timeout_ms,
                             uint32_t *out_len, APEX_NET_LIVE_PEER *out_peer);
NTSTATUS NetLiveSockClose(uint32_t sock_id);
NTSTATUS NetLiveGetInfo(APEX_NET_LIVE_INFO *out_info);
NTSTATUS NetLiveGetRandomBytes(void *out_buf, uint32_t len);

/* Helper exposed for host testing of DHCPv4 RFC 2131 REQUEST builder */
NTSTATUS NetLiveBuildDhcpClientMsg(uint8_t msg_type, uint32_t xid, const uint8_t mac[6],
                                   uint32_t req_ip, uint32_t server_ip,
                                   uint8_t *out_buf, uint16_t buf_cap, uint16_t *out_len);

#endif /* APEX_NET_LIVE_H */
