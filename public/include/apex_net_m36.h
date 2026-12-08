#ifndef APEX_NET_M36_H
#define APEX_NET_M36_H

#include "apex_types.h"

/* ============================================================================
 * Apex OS Milestone 36 - Network Driver Path & Application Sockets (M36-T01..T10)
 * Clean-room MIT implementation providing:
 *   1. Intel e1000 (82540EM) 64-bit DMA TX/RX descriptor ring engine
 *   2. Ethernet II framing + RFC 826 ARP request/reply & cache
 *   3. IPv4 + RFC 1071 checksum + ICMP Echo Request/Reply
 *   4. DHCPv4 4-way lease exchange (DISCOVER/OFFER/REQUEST/ACK)
 *   5. RFC 1035 DNS wire encoder/decoder + A-record cache
 *   6. BSD/Winsock-style UDP & TCP sockets + NetSockPoll + RST/checksum faults
 * ============================================================================ */

#ifndef STATUS_BUFFER_TOO_SMALL
#define STATUS_BUFFER_TOO_SMALL        ((NTSTATUS)0xC0000023U)
#endif
#ifndef STATUS_INSUFFICIENT_RESOURCES
#define STATUS_INSUFFICIENT_RESOURCES  ((NTSTATUS)0xC000009AU)
#endif
#ifndef STATUS_ADDRESS_ALREADY_EXISTS
#define STATUS_ADDRESS_ALREADY_EXISTS  ((NTSTATUS)0xC000020AU)
#endif
#ifndef STATUS_CONNECTION_RESET
#define STATUS_CONNECTION_RESET        ((NTSTATUS)0xC000020DU)
#endif
#ifndef STATUS_DEVICE_NOT_READY
#define STATUS_DEVICE_NOT_READY        ((NTSTATUS)0xC00000A3U)
#endif
#ifndef STATUS_DATA_ERROR
#define STATUS_DATA_ERROR              ((NTSTATUS)0xC000003EU)
#endif
#ifndef STATUS_MORE_ENTRIES
#define STATUS_MORE_ENTRIES            ((NTSTATUS)0x00000105U)
#endif

/* Ethernet & IP constants */
#define APEX_ETH_MTU          1500U
#define APEX_ETH_FRAME_MAX    1518U
#define APEX_ETH_TYPE_IPV4    0x0800U
#define APEX_ETH_TYPE_ARP     0x0806U

#define APEX_IP_PROTO_ICMP    1U
#define APEX_IP_PROTO_TCP     6U
#define APEX_IP_PROTO_UDP     17U

#define APEX_IPV4(a,b,c,d)    ((((uint32_t)(a)) << 24) | (((uint32_t)(b)) << 16) | \
                               (((uint32_t)(c)) << 8)  |  ((uint32_t)(d)))

/* ============================================================================
 * 1. Intel e1000 (82540EM) 64-bit DMA NIC Ring Abstraction
 * ============================================================================ */
#define E1000_RING_SIZE       8U
#define E1000_TXD_CMD_EOP     0x01U
#define E1000_TXD_CMD_IFCS    0x02U
#define E1000_TXD_CMD_RS      0x08U
#define E1000_TXD_STAT_DD     0x01U
#define E1000_RXD_STAT_DD     0x01U
#define E1000_RXD_STAT_EOP    0x02U

typedef struct _E1000_TX_DESC {
    uint64_t BufferAddr;
    uint16_t Length;
    uint8_t  Cso;
    uint8_t  Cmd;
    uint8_t  Status;
    uint8_t  Css;
    uint16_t Special;
} E1000_TX_DESC;

typedef struct _E1000_RX_DESC {
    uint64_t BufferAddr;
    uint16_t Length;
    uint16_t Checksum;
    uint8_t  Status;
    uint8_t  Errors;
    uint16_t Special;
} E1000_RX_DESC;

struct _APEX_E1000_NIC;
typedef void (*E1000_WIRE_TX_FN)(void *wire_ctx, const uint8_t *frame, uint16_t len);

typedef struct _APEX_E1000_NIC {
    uint8_t          Mac[6];
    BOOLEAN          LinkUp;
    E1000_TX_DESC    TxRing[E1000_RING_SIZE];
    E1000_RX_DESC    RxRing[E1000_RING_SIZE];
    uint8_t          TxBufs[E1000_RING_SIZE][APEX_ETH_FRAME_MAX];
    uint8_t          RxBufs[E1000_RING_SIZE][APEX_ETH_FRAME_MAX];
    uint32_t         TxHead;
    uint32_t         TxTail;
    uint32_t         RxHead;
    uint32_t         RxTail;
    uint64_t         TxFrames;
    uint64_t         RxFrames;
    uint64_t         DroppedFrames;
    E1000_WIRE_TX_FN WireTx;
    void            *WireCtx;
} APEX_E1000_NIC;

void     E1000Init(APEX_E1000_NIC *nic, const uint8_t mac[6], E1000_WIRE_TX_FN wire_tx, void *wire_ctx);
void     E1000SetLink(APEX_E1000_NIC *nic, BOOLEAN up);
NTSTATUS E1000Transmit(APEX_E1000_NIC *nic, const uint8_t *frame, uint16_t len);
NTSTATUS E1000InjectRxFrame(APEX_E1000_NIC *nic, const uint8_t *frame, uint16_t len);
uint16_t E1000PollRx(APEX_E1000_NIC *nic, uint8_t *out_frame, uint16_t max_len);

/* ============================================================================
 * 2. ARP, ICMP, DHCPv4, DNS & Socket Stack
 * ============================================================================ */
#define APEX_ARP_CACHE_SIZE   16U
#define APEX_DNS_CACHE_SIZE   16U
#define APEX_NET_MAX_SOCKETS  16U
#define APEX_SOCK_BUF_SIZE    2048U
#define APEX_UDP_QUEUE_DEPTH  4U
#define APEX_UDP_DGRAM_MAX    512U

#define APEX_SOCK_DGRAM       2U
#define APEX_SOCK_STREAM      1U

#define APEX_POLLIN           0x0001U
#define APEX_POLLOUT          0x0004U
#define APEX_POLLERR          0x0008U
#define APEX_POLLHUP          0x0010U

typedef enum _APEX_DHCP_STATE {
    APEX_DHCP_INIT       = 0,
    APEX_DHCP_SELECTING  = 1,
    APEX_DHCP_REQUESTING = 2,
    APEX_DHCP_BOUND      = 3
} APEX_DHCP_STATE;

typedef enum _APEX_TCP_STATE {
    APEX_TCP_CLOSED      = 0,
    APEX_TCP_LISTEN      = 1,
    APEX_TCP_SYN_SENT    = 2,
    APEX_TCP_SYN_RCVD    = 3,
    APEX_TCP_ESTABLISHED = 4,
    APEX_TCP_FIN_WAIT_1  = 5,
    APEX_TCP_CLOSE_WAIT  = 6,
    APEX_TCP_TIME_WAIT   = 7
} APEX_TCP_STATE;

typedef struct _APEX_ARP_ENTRY {
    BOOLEAN  Valid;
    uint32_t Ip;
    uint8_t  Mac[6];
    uint32_t TtlTicks;
} APEX_ARP_ENTRY;

typedef struct _APEX_DNS_ENTRY {
    BOOLEAN  Valid;
    char     Host[64];
    uint32_t Ip;
    uint32_t TtlSec;
} APEX_DNS_ENTRY;

typedef struct _APEX_UDP_PKT {
    uint32_t SrcIp;
    uint16_t SrcPort;
    uint16_t Len;
    uint8_t  Data[APEX_UDP_DGRAM_MAX];
} APEX_UDP_PKT;

typedef struct _APEX_NET_SOCKET {
    BOOLEAN        InUse;
    uint32_t       Type; /* APEX_SOCK_STREAM or APEX_SOCK_DGRAM */
    uint32_t       LocalIp;
    uint16_t       LocalPort;
    uint32_t       PeerIp;
    uint16_t       PeerPort;
    APEX_TCP_STATE TcpState;
    uint32_t       SndNext;
    uint32_t       RcvNext;
    BOOLEAN        ResetError;
    BOOLEAN        PeerFin;
    int32_t        PendingChildIdx; /* For LISTEN sockets */
    /* UDP datagram queue */
    APEX_UDP_PKT   UdpQ[APEX_UDP_QUEUE_DEPTH];
    uint32_t       UdpHead;
    uint32_t       UdpCount;
    /* TCP stream receive ring */
    uint8_t        RxStream[APEX_SOCK_BUF_SIZE];
    uint32_t       RxLen;
} APEX_NET_SOCKET;

typedef struct _APEX_NET_STACK {
    APEX_E1000_NIC  Nic;
    uint32_t        IpAddr;
    uint32_t        Netmask;
    uint32_t        GatewayIp;
    uint32_t        DnsServerIp;
    uint16_t        NextEphemeralPort;
    uint16_t        IpIdCounter;
    /* ARP & DNS caches */
    APEX_ARP_ENTRY  ArpCache[APEX_ARP_CACHE_SIZE];
    APEX_DNS_ENTRY  DnsCache[APEX_DNS_CACHE_SIZE];
    /* ICMP tracking */
    uint16_t        LastPingReplyId;
    uint16_t        LastPingReplySeq;
    uint32_t        PingRepliesRecv;
    /* DHCPv4 state */
    APEX_DHCP_STATE DhcpState;
    uint32_t        DhcpXid;
    uint32_t        DhcpOfferedIp;
    uint32_t        DhcpServerIp;
    uint32_t        DhcpLeaseSec;
    /* Fault & integrity counters */
    uint32_t        BadChecksumDrops;
    uint32_t        BadFrameDrops;
    /* Sockets */
    APEX_NET_SOCKET     Sockets[APEX_NET_MAX_SOCKETS];
} APEX_NET_STACK;

typedef struct _APEX_POLLFD {
    uint32_t SockId;
    uint16_t Events;
    uint16_t Revents;
} APEX_POLLFD;

/* Stack lifecycle & packet pump */
void     NetStackInit(APEX_NET_STACK *st, const uint8_t mac[6], uint32_t ip, uint32_t mask,
                      uint32_t gw, E1000_WIRE_TX_FN wire_tx, void *wire_ctx);
uint32_t NetStackPollRx(APEX_NET_STACK *st);
uint16_t NetChecksum16(const void *data, uint32_t len);

/* ARP & ICMP */
void     NetArpInsert(APEX_NET_STACK *st, uint32_t ip, const uint8_t mac[6], uint32_t ttl);
BOOLEAN  NetArpLookup(const APEX_NET_STACK *st, uint32_t ip, uint8_t out_mac[6]);
NTSTATUS NetSendArpRequest(APEX_NET_STACK *st, uint32_t target_ip);
NTSTATUS NetSendIcmpEcho(APEX_NET_STACK *st, uint32_t dst_ip, uint16_t id, uint16_t seq,
                         const uint8_t *payload, uint16_t payload_len);

/* DHCPv4 (RFC 2131) */
NTSTATUS NetDhcpBuildMsg(uint8_t msg_type, uint32_t xid, const uint8_t mac[6],
                         uint32_t yiaddr, uint32_t server_ip, uint32_t mask,
                         uint32_t gw, uint32_t dns, uint32_t lease_sec,
                         uint8_t *out_buf, uint16_t buf_cap, uint16_t *out_len);
NTSTATUS NetDhcpStart(APEX_NET_STACK *st, uint32_t xid);
NTSTATUS NetDhcpProcessReply(APEX_NET_STACK *st, const uint8_t *dhcp_pkt, uint16_t len);

/* DNS (RFC 1035) */
NTSTATUS NetDnsBuildQuery(PCSTR hostname, uint16_t txid, uint8_t *out_buf, uint16_t buf_cap, uint16_t *out_len);
NTSTATUS NetDnsBuildResponse(PCSTR hostname, uint16_t txid, uint8_t rcode, uint32_t ip_addr,
                             uint32_t ttl_sec, uint8_t *out_buf, uint16_t buf_cap, uint16_t *out_len);
NTSTATUS NetDnsParseResponse(APEX_NET_STACK *st, const uint8_t *pkt, uint16_t len,
                             PCSTR expected_host, uint16_t expected_txid, uint32_t *out_ip);
BOOLEAN  NetDnsCacheLookup(const APEX_NET_STACK *st, PCSTR hostname, uint32_t *out_ip);

/* Application Sockets (UDP & TCP) */
NTSTATUS NetSockCreate(APEX_NET_STACK *st, uint32_t type, uint32_t *out_sock_id);
NTSTATUS NetSockBind(APEX_NET_STACK *st, uint32_t sock_id, uint32_t ip, uint16_t port);
NTSTATUS NetSockSendTo(APEX_NET_STACK *st, uint32_t sock_id, uint32_t dst_ip, uint16_t dst_port,
                       const void *data, uint16_t len);
NTSTATUS NetSockRecvFrom(APEX_NET_STACK *st, uint32_t sock_id, void *out_buf, uint16_t cap,
                         uint16_t *out_len, uint32_t *out_src_ip, uint16_t *out_src_port);

NTSTATUS NetSockListen(APEX_NET_STACK *st, uint32_t sock_id);
NTSTATUS NetSockConnect(APEX_NET_STACK *st, uint32_t sock_id, uint32_t dst_ip, uint16_t dst_port);
NTSTATUS NetSockAccept(APEX_NET_STACK *st, uint32_t listen_sock_id, uint32_t *out_client_sock_id);
NTSTATUS NetSockSend(APEX_NET_STACK *st, uint32_t sock_id, const void *data, uint16_t len, uint16_t *out_sent);
NTSTATUS NetSockRecv(APEX_NET_STACK *st, uint32_t sock_id, void *out_buf, uint16_t cap, uint16_t *out_recv);
NTSTATUS NetSockSendRst(APEX_NET_STACK *st, uint32_t sock_id);
NTSTATUS NetSockClose(APEX_NET_STACK *st, uint32_t sock_id);
uint32_t NetSockPoll(const APEX_NET_STACK *st, APEX_POLLFD *fds, uint32_t nfds);

/* Kernel M36 self-test entrypoint */
BOOLEAN M36RunKernelSelfTest(void);

#endif /* APEX_NET_M36_H */
