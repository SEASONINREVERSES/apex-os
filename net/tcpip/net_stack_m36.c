/* ============================================================================
 * Apex OS Milestone 36 - Network Driver Path & Application Sockets
 * Clean-room MIT implementation (e1000 64-bit DMA ring, Ethernet II, ARP,
 * IPv4/ICMP, DHCPv4, DNS, UDP/TCP sockets, and NetSockPoll).
 * Strictly stack-light (< 2 KiB per frame) for AMD64 16 KiB kernel stacks.
 * ============================================================================ */

#include "apex_types.h"
#include "apex_net_m36.h"

#ifdef APEX_HOST_BUILD
#include <stddef.h>
extern PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag);
extern void  ExFreePoolWithTag(PVOID ptr, ULONG tag);
#else
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_drv.h"
#endif

#define NET36_POOL_TAG 0x36334E4DU /* 'MN36' */

static void n_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0; i < n; ++i) p[i] = 0U;
}

static void n_copy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0; i < n; ++i) d[i] = s[i];
}

static char n_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static BOOLEAN n_strieq(PCSTR a, PCSTR b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        if (n_lower(*a) != n_lower(*b)) return FALSE;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? TRUE : FALSE;
}

static uint16_t rd_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t rd_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |  (uint32_t)p[3];
}

static void wr_be16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)((v >> 8) & 0xFFU);
    p[1] = (uint8_t)(v & 0xFFU);
}

static void wr_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFU);
    p[1] = (uint8_t)((v >> 16) & 0xFFU);
    p[2] = (uint8_t)((v >> 8)  & 0xFFU);
    p[3] = (uint8_t)(v & 0xFFU);
}

uint16_t NetChecksum16(const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t sum = 0U;
    while (len > 1U) {
        sum += (uint32_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
        p += 2;
        len -= 2U;
    }
    if (len == 1U) {
        sum += (uint32_t)((uint16_t)p[0] << 8);
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    return (uint16_t)(~sum & 0xFFFFU);
}

static uint16_t net_pseudo_checksum(uint32_t src_ip, uint32_t dst_ip, uint8_t proto,
                                    const uint8_t *seg, uint16_t seg_len) {
    uint32_t sum = 0U;
    sum += (src_ip >> 16) & 0xFFFFU;
    sum += src_ip & 0xFFFFU;
    sum += (dst_ip >> 16) & 0xFFFFU;
    sum += dst_ip & 0xFFFFU;
    sum += (uint32_t)proto;
    sum += (uint32_t)seg_len;
    const uint8_t *p = seg;
    uint32_t rem = seg_len;
    while (rem > 1U) {
        sum += (uint32_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
        p += 2;
        rem -= 2U;
    }
    if (rem == 1U) {
        sum += (uint32_t)((uint16_t)p[0] << 8);
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    return (uint16_t)(~sum & 0xFFFFU);
}

/* ============================================================================
 * 1. Intel e1000 (82540EM) 64-bit DMA Ring Engine
 * ============================================================================ */
void E1000Init(APEX_E1000_NIC *nic, const uint8_t mac[6], E1000_WIRE_TX_FN wire_tx, void *wire_ctx) {
    if (!nic || !mac) return;
    n_zero(nic, sizeof(*nic));
    n_copy(nic->Mac, mac, 6U);
    nic->LinkUp  = TRUE;
    nic->WireTx  = wire_tx;
    nic->WireCtx = wire_ctx;
    for (uint32_t i = 0U; i < E1000_RING_SIZE; ++i) {
        nic->TxRing[i].BufferAddr = (uint64_t)(uintptr_t)nic->TxBufs[i];
        nic->TxRing[i].Status     = E1000_TXD_STAT_DD;
        nic->RxRing[i].BufferAddr = (uint64_t)(uintptr_t)nic->RxBufs[i];
        nic->RxRing[i].Status     = 0U;
    }
}

void E1000SetLink(APEX_E1000_NIC *nic, BOOLEAN up) {
    if (nic) nic->LinkUp = up;
}

NTSTATUS E1000Transmit(APEX_E1000_NIC *nic, const uint8_t *frame, uint16_t len) {
    if (!nic || !frame || len < 14U || len > APEX_ETH_FRAME_MAX) return STATUS_INVALID_PARAMETER;
    if (!nic->LinkUp) {
        nic->DroppedFrames++;
        return STATUS_DEVICE_NOT_READY;
    }
    uint32_t idx = nic->TxTail % E1000_RING_SIZE;
    n_copy(nic->TxBufs[idx], frame, len);
    nic->TxRing[idx].BufferAddr = (uint64_t)(uintptr_t)nic->TxBufs[idx];
    nic->TxRing[idx].Length     = len;
    nic->TxRing[idx].Cmd        = E1000_TXD_CMD_EOP | E1000_TXD_CMD_IFCS | E1000_TXD_CMD_RS;
    nic->TxRing[idx].Status     = E1000_TXD_STAT_DD;
    nic->TxTail = (nic->TxTail + 1U) % E1000_RING_SIZE;
    nic->TxHead = nic->TxTail;
    nic->TxFrames++;
    if (nic->WireTx) {
        nic->WireTx(nic->WireCtx, nic->TxBufs[idx], len);
    }
    return STATUS_SUCCESS;
}

NTSTATUS E1000InjectRxFrame(APEX_E1000_NIC *nic, const uint8_t *frame, uint16_t len) {
    if (!nic || !frame || len < 14U || len > APEX_ETH_FRAME_MAX) return STATUS_INVALID_PARAMETER;
    if (!nic->LinkUp) {
        nic->DroppedFrames++;
        return STATUS_DEVICE_NOT_READY;
    }
    uint32_t next_tail = (nic->RxTail + 1U) % E1000_RING_SIZE;
    if (next_tail == nic->RxHead && (nic->RxRing[nic->RxTail].Status & E1000_RXD_STAT_DD) != 0U) {
        nic->DroppedFrames++;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    uint32_t idx = nic->RxTail;
    n_copy(nic->RxBufs[idx], frame, len);
    nic->RxRing[idx].BufferAddr = (uint64_t)(uintptr_t)nic->RxBufs[idx];
    nic->RxRing[idx].Length     = len;
    nic->RxRing[idx].Status     = E1000_RXD_STAT_DD | E1000_RXD_STAT_EOP;
    nic->RxTail = next_tail;
    nic->RxFrames++;
    return STATUS_SUCCESS;
}

uint16_t E1000PollRx(APEX_E1000_NIC *nic, uint8_t *out_frame, uint16_t max_len) {
    if (!nic || !out_frame || max_len == 0U) return 0U;
    uint32_t idx = nic->RxHead;
    if ((nic->RxRing[idx].Status & E1000_RXD_STAT_DD) == 0U) return 0U;
    uint16_t len = nic->RxRing[idx].Length;
    if (len > max_len) len = max_len;
    n_copy(out_frame, nic->RxBufs[idx], len);
    nic->RxRing[idx].Status = 0U;
    nic->RxRing[idx].Length = 0U;
    nic->RxHead = (nic->RxHead + 1U) % E1000_RING_SIZE;
    return len;
}

/* ============================================================================
 * 2. Stack Initialization, ARP & Ethernet+IPv4 TX Helpers
 * ============================================================================ */
void NetStackInit(APEX_NET_STACK *st, const uint8_t mac[6], uint32_t ip, uint32_t mask,
                  uint32_t gw, E1000_WIRE_TX_FN wire_tx, void *wire_ctx) {
    if (!st || !mac) return;
    n_zero(st, sizeof(*st));
    E1000Init(&st->Nic, mac, wire_tx, wire_ctx);
    st->IpAddr            = ip;
    st->Netmask           = mask;
    st->GatewayIp         = gw;
    st->NextEphemeralPort = 49152U;
    st->IpIdCounter       = 1U;
    for (uint32_t i = 0U; i < APEX_NET_MAX_SOCKETS; ++i) {
        st->Sockets[i].PendingChildIdx = -1;
    }
}

void NetArpInsert(APEX_NET_STACK *st, uint32_t ip, const uint8_t mac[6], uint32_t ttl) {
    if (!st || !mac) return;
    int free_slot = -1;
    for (uint32_t i = 0U; i < APEX_ARP_CACHE_SIZE; ++i) {
        if (st->ArpCache[i].Valid && st->ArpCache[i].Ip == ip) {
            n_copy(st->ArpCache[i].Mac, mac, 6U);
            st->ArpCache[i].TtlTicks = ttl;
            return;
        }
        if (!st->ArpCache[i].Valid && free_slot < 0) free_slot = (int)i;
    }
    if (free_slot < 0) free_slot = 0;
    st->ArpCache[free_slot].Valid    = TRUE;
    st->ArpCache[free_slot].Ip       = ip;
    n_copy(st->ArpCache[free_slot].Mac, mac, 6U);
    st->ArpCache[free_slot].TtlTicks = ttl;
}

BOOLEAN NetArpLookup(const APEX_NET_STACK *st, uint32_t ip, uint8_t out_mac[6]) {
    if (!st || !out_mac) return FALSE;
    for (uint32_t i = 0U; i < APEX_ARP_CACHE_SIZE; ++i) {
        if (st->ArpCache[i].Valid && st->ArpCache[i].Ip == ip && st->ArpCache[i].TtlTicks > 0U) {
            n_copy(out_mac, st->ArpCache[i].Mac, 6U);
            return TRUE;
        }
    }
    return FALSE;
}

static NTSTATUS net_send_arp_pkt(APEX_NET_STACK *st, uint16_t op, const uint8_t dst_mac[6],
                                 uint32_t dst_ip) {
    uint8_t frame[42];
    n_zero(frame, sizeof(frame));
    n_copy(frame + 0, dst_mac, 6U);
    n_copy(frame + 6, st->Nic.Mac, 6U);
    wr_be16(frame + 12, APEX_ETH_TYPE_ARP);
    /* ARP payload (28 bytes) */
    wr_be16(frame + 14, 1U);                 /* HTYPE = Ethernet */
    wr_be16(frame + 16, APEX_ETH_TYPE_IPV4); /* PTYPE = IPv4 */
    frame[18] = 6U;                          /* HLEN */
    frame[19] = 4U;                          /* PLEN */
    wr_be16(frame + 20, op);                 /* 1=REQ, 2=REPLY */
    n_copy(frame + 22, st->Nic.Mac, 6U);
    wr_be32(frame + 28, st->IpAddr);
    n_copy(frame + 32, (op == 1U) ? (const uint8_t *)"\0\0\0\0\0\0" : dst_mac, 6U);
    wr_be32(frame + 38, dst_ip);
    return E1000Transmit(&st->Nic, frame, (uint16_t)sizeof(frame));
}

NTSTATUS NetSendArpRequest(APEX_NET_STACK *st, uint32_t target_ip) {
    if (!st) return STATUS_INVALID_PARAMETER;
    static const uint8_t bcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    return net_send_arp_pkt(st, 1U, bcast, target_ip);
}

static NTSTATUS net_send_ipv4(APEX_NET_STACK *st, uint32_t dst_ip, uint8_t proto,
                              const uint8_t *payload, uint16_t payload_len) {
    if (!st || !payload || (uint32_t)payload_len + 34U > APEX_ETH_FRAME_MAX) {
        return STATUS_INVALID_PARAMETER;
    }
    uint8_t *frame = (uint8_t *)ExAllocatePoolWithTag(APEX_ETH_FRAME_MAX, NET36_POOL_TAG);
    if (!frame) return STATUS_INSUFFICIENT_RESOURCES;
    n_zero(frame, 34U);

    uint8_t dst_mac[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    if (dst_ip != 0xFFFFFFFFU) {
        if (!NetArpLookup(st, dst_ip, dst_mac)) {
            (void)NetArpLookup(st, st->GatewayIp, dst_mac);
        }
    }
    n_copy(frame + 0, dst_mac, 6U);
    n_copy(frame + 6, st->Nic.Mac, 6U);
    wr_be16(frame + 12, APEX_ETH_TYPE_IPV4);

    uint8_t *ip = frame + 14;
    uint16_t total_len = (uint16_t)(20U + payload_len);
    ip[0] = 0x45U;
    ip[1] = 0U;
    wr_be16(ip + 2, total_len);
    wr_be16(ip + 4, st->IpIdCounter++);
    wr_be16(ip + 6, 0x4000U); /* DF */
    ip[8] = 64U;              /* TTL */
    ip[9] = proto;
    wr_be16(ip + 10, 0U);
    wr_be32(ip + 12, st->IpAddr);
    wr_be32(ip + 16, dst_ip);
    wr_be16(ip + 10, NetChecksum16(ip, 20U));

    n_copy(frame + 34, payload, payload_len);
    NTSTATUS status = E1000Transmit(&st->Nic, frame, (uint16_t)(14U + total_len));
    ExFreePoolWithTag(frame, NET36_POOL_TAG);
    return status;
}

/* ============================================================================
 * 3. ICMP Echo Request / Reply
 * ============================================================================ */
NTSTATUS NetSendIcmpEcho(APEX_NET_STACK *st, uint32_t dst_ip, uint16_t id, uint16_t seq,
                         const uint8_t *payload, uint16_t payload_len) {
    if (!st || payload_len > 256U) return STATUS_INVALID_PARAMETER;
    uint8_t icmp[8U + 256U];
    icmp[0] = 8U; /* Echo Request */
    icmp[1] = 0U;
    wr_be16(icmp + 2, 0U);
    wr_be16(icmp + 4, id);
    wr_be16(icmp + 6, seq);
    if (payload && payload_len > 0U) n_copy(icmp + 8, payload, payload_len);
    wr_be16(icmp + 2, NetChecksum16(icmp, (uint32_t)(8U + payload_len)));
    return net_send_ipv4(st, dst_ip, APEX_IP_PROTO_ICMP, icmp, (uint16_t)(8U + payload_len));
}

/* ============================================================================
 * 4. DHCPv4 (RFC 2131) 4-Way Lease Exchange
 * ============================================================================ */
NTSTATUS NetDhcpBuildMsg(uint8_t msg_type, uint32_t xid, const uint8_t mac[6],
                         uint32_t yiaddr, uint32_t server_ip, uint32_t mask,
                         uint32_t gw, uint32_t dns, uint32_t lease_sec,
                         uint8_t *out_buf, uint16_t buf_cap, uint16_t *out_len) {
    if (!mac || !out_buf || !out_len || buf_cap < 300U) return STATUS_BUFFER_TOO_SMALL;
    n_zero(out_buf, 300U);
    out_buf[0] = (msg_type == 1U || msg_type == 3U) ? 1U : 2U; /* BOOTREQUEST / BOOTREPLY */
    out_buf[1] = 1U; /* Ethernet */
    out_buf[2] = 6U; /* HLEN */
    wr_be32(out_buf + 4, xid);
    wr_be32(out_buf + 16, yiaddr);
    wr_be32(out_buf + 20, server_ip);
    n_copy(out_buf + 28, mac, 6U);
    /* Magic cookie 99.130.83.99 */
    out_buf[236] = 99U; out_buf[237] = 130U; out_buf[238] = 83U; out_buf[239] = 99U;

    uint16_t pos = 240U;
    /* Option 53: DHCP Message Type */
    out_buf[pos++] = 53U; out_buf[pos++] = 1U; out_buf[pos++] = msg_type;
    if (mask != 0U) {
        out_buf[pos++] = 1U; out_buf[pos++] = 4U; wr_be32(out_buf + pos, mask); pos += 4U;
    }
    if (gw != 0U) {
        out_buf[pos++] = 3U; out_buf[pos++] = 4U; wr_be32(out_buf + pos, gw); pos += 4U;
    }
    if (dns != 0U) {
        out_buf[pos++] = 6U; out_buf[pos++] = 4U; wr_be32(out_buf + pos, dns); pos += 4U;
    }
    if (lease_sec != 0U) {
        out_buf[pos++] = 51U; out_buf[pos++] = 4U; wr_be32(out_buf + pos, lease_sec); pos += 4U;
    }
    if (server_ip != 0U) {
        out_buf[pos++] = 54U; out_buf[pos++] = 4U; wr_be32(out_buf + pos, server_ip); pos += 4U;
    }
    out_buf[pos++] = 255U; /* End option */
    *out_len = pos;
    return STATUS_SUCCESS;
}

NTSTATUS NetDhcpStart(APEX_NET_STACK *st, uint32_t xid) {
    if (!st) return STATUS_INVALID_PARAMETER;
    st->DhcpXid   = xid;
    st->DhcpState = APEX_DHCP_SELECTING;
    uint8_t *pkt = (uint8_t *)ExAllocatePoolWithTag(320U, NET36_POOL_TAG);
    if (!pkt) return STATUS_INSUFFICIENT_RESOURCES;
    uint16_t dlen = 0U;
    NTSTATUS rc = NetDhcpBuildMsg(1U, xid, st->Nic.Mac, 0U, 0U, 0U, 0U, 0U, 0U, pkt, 320U, &dlen);
    if (NT_SUCCESS(rc)) {
        /* Wrap in UDP 68 -> 67 broadcast */
        uint8_t *udp = (uint8_t *)ExAllocatePoolWithTag((SIZE_T)(8U + dlen), NET36_POOL_TAG);
        if (!udp) { ExFreePoolWithTag(pkt, NET36_POOL_TAG); return STATUS_INSUFFICIENT_RESOURCES; }
        wr_be16(udp + 0, 68U);
        wr_be16(udp + 2, 67U);
        wr_be16(udp + 4, (uint16_t)(8U + dlen));
        wr_be16(udp + 6, 0U);
        n_copy(udp + 8, pkt, dlen);
        wr_be16(udp + 6, net_pseudo_checksum(0U, 0xFFFFFFFFU, APEX_IP_PROTO_UDP, udp, (uint16_t)(8U + dlen)));
        rc = net_send_ipv4(st, 0xFFFFFFFFU, APEX_IP_PROTO_UDP, udp, (uint16_t)(8U + dlen));
        ExFreePoolWithTag(udp, NET36_POOL_TAG);
    }
    ExFreePoolWithTag(pkt, NET36_POOL_TAG);
    return rc;
}

NTSTATUS NetDhcpProcessReply(APEX_NET_STACK *st, const uint8_t *dhcp_pkt, uint16_t len) {
    if (!st || !dhcp_pkt || len < 244U) return STATUS_DATA_ERROR;
    if (dhcp_pkt[0] != 2U) return STATUS_DATA_ERROR;
    if (rd_be32(dhcp_pkt + 4) != st->DhcpXid) return STATUS_DATA_ERROR;
    if (dhcp_pkt[236] != 99U || dhcp_pkt[237] != 130U || dhcp_pkt[238] != 83U || dhcp_pkt[239] != 99U) {
        return STATUS_DATA_ERROR;
    }

    uint32_t yiaddr = rd_be32(dhcp_pkt + 16);
    uint8_t msg_type = 0U;
    uint32_t mask = 0U, gw = 0U, dns = 0U, srv = rd_be32(dhcp_pkt + 20), lease = 3600U;

    uint16_t pos = 240U;
    while (pos < len) {
        uint8_t opt = dhcp_pkt[pos++];
        if (opt == 255U) break;
        if (opt == 0U) continue;
        if (pos >= len) break;
        uint8_t olen = dhcp_pkt[pos++];
        if ((uint32_t)pos + olen > len) break;
        if (opt == 53U && olen >= 1U) msg_type = dhcp_pkt[pos];
        else if (opt == 1U && olen == 4U)  mask  = rd_be32(dhcp_pkt + pos);
        else if (opt == 3U && olen == 4U)  gw    = rd_be32(dhcp_pkt + pos);
        else if (opt == 6U && olen == 4U)  dns   = rd_be32(dhcp_pkt + pos);
        else if (opt == 51U && olen == 4U) lease = rd_be32(dhcp_pkt + pos);
        else if (opt == 54U && olen == 4U) srv   = rd_be32(dhcp_pkt + pos);
        pos = (uint16_t)(pos + olen);
    }

    if (msg_type == 2U && st->DhcpState == APEX_DHCP_SELECTING) { /* OFFER */
        st->DhcpOfferedIp = yiaddr;
        st->DhcpServerIp  = srv;
        st->DhcpState     = APEX_DHCP_REQUESTING;
        return STATUS_SUCCESS;
    }
    if (msg_type == 5U && st->DhcpState == APEX_DHCP_REQUESTING) { /* ACK */
        st->IpAddr       = yiaddr;
        st->Netmask      = mask;
        st->GatewayIp    = gw;
        st->DnsServerIp  = dns;
        st->DhcpLeaseSec = lease;
        st->DhcpState    = APEX_DHCP_BOUND;
        return STATUS_SUCCESS;
    }
    return STATUS_DATA_ERROR;
}

/* ============================================================================
 * 5. RFC 1035 DNS Wire Codec & Cache
 * ============================================================================ */
static uint16_t dns_encode_qname(PCSTR host, uint8_t *dst, uint16_t cap) {
    uint16_t pos = 0U;
    const char *p = host;
    while (*p != '\0') {
        const char *dot = p;
        while (*dot != '\0' && *dot != '.') dot++;
        uint16_t llen = (uint16_t)(dot - p);
        if (llen == 0U || llen > 63U || (uint32_t)pos + 1U + llen + 1U > cap) return 0U;
        dst[pos++] = (uint8_t)llen;
        for (uint16_t i = 0U; i < llen; ++i) dst[pos++] = (uint8_t)p[i];
        p = (*dot == '.') ? (dot + 1) : dot;
    }
    if (pos >= cap) return 0U;
    dst[pos++] = 0U;
    return pos;
}

NTSTATUS NetDnsBuildQuery(PCSTR hostname, uint16_t txid, uint8_t *out_buf, uint16_t buf_cap, uint16_t *out_len) {
    if (!hostname || hostname[0] == '\0' || !out_buf || !out_len || buf_cap < 32U) {
        return STATUS_INVALID_PARAMETER;
    }
    n_zero(out_buf, 12U);
    wr_be16(out_buf + 0, txid);
    wr_be16(out_buf + 2, 0x0100U); /* Standard query, RD=1 */
    wr_be16(out_buf + 4, 1U);      /* QDCOUNT = 1 */
    uint16_t qlen = dns_encode_qname(hostname, out_buf + 12, (uint16_t)(buf_cap - 16U));
    if (qlen == 0U) return STATUS_BUFFER_TOO_SMALL;
    uint16_t pos = (uint16_t)(12U + qlen);
    wr_be16(out_buf + pos, 1U); pos += 2U; /* QTYPE = A */
    wr_be16(out_buf + pos, 1U); pos += 2U; /* QCLASS = IN */
    *out_len = pos;
    return STATUS_SUCCESS;
}

NTSTATUS NetDnsBuildResponse(PCSTR hostname, uint16_t txid, uint8_t rcode, uint32_t ip_addr,
                             uint32_t ttl_sec, uint8_t *out_buf, uint16_t buf_cap, uint16_t *out_len) {
    if (!hostname || !out_buf || !out_len || buf_cap < 64U) return STATUS_INVALID_PARAMETER;
    uint16_t qlen = 0U;
    NTSTATUS st = NetDnsBuildQuery(hostname, txid, out_buf, buf_cap, &qlen);
    if (!NT_SUCCESS(st)) return st;
    wr_be16(out_buf + 2, (uint16_t)(0x8180U | (rcode & 0x0FU))); /* QR=1, RD=1, RA=1 */
    if (rcode != 0U) {
        wr_be16(out_buf + 6, 0U);
        *out_len = qlen;
        return STATUS_SUCCESS;
    }
    if ((uint32_t)qlen + 16U > buf_cap) return STATUS_BUFFER_TOO_SMALL;
    wr_be16(out_buf + 6, 1U); /* ANCOUNT = 1 */
    uint16_t pos = qlen;
    wr_be16(out_buf + pos, 0xC00CU); pos += 2U; /* Compression pointer to offset 12 */
    wr_be16(out_buf + pos, 1U);      pos += 2U; /* TYPE = A */
    wr_be16(out_buf + pos, 1U);      pos += 2U; /* CLASS = IN */
    wr_be32(out_buf + pos, ttl_sec); pos += 4U;
    wr_be16(out_buf + pos, 4U);      pos += 2U; /* RDLENGTH = 4 */
    wr_be32(out_buf + pos, ip_addr); pos += 4U;
    *out_len = pos;
    return STATUS_SUCCESS;
}

BOOLEAN NetDnsCacheLookup(const APEX_NET_STACK *st, PCSTR hostname, uint32_t *out_ip) {
    if (!st || !hostname || !out_ip) return FALSE;
    for (uint32_t i = 0U; i < APEX_DNS_CACHE_SIZE; ++i) {
        if (st->DnsCache[i].Valid && n_strieq(st->DnsCache[i].Host, hostname)) {
            *out_ip = st->DnsCache[i].Ip;
            return TRUE;
        }
    }
    return FALSE;
}

static void dns_cache_insert(APEX_NET_STACK *st, PCSTR host, uint32_t ip, uint32_t ttl) {
    int slot = -1;
    for (uint32_t i = 0U; i < APEX_DNS_CACHE_SIZE; ++i) {
        if (st->DnsCache[i].Valid && n_strieq(st->DnsCache[i].Host, host)) { slot = (int)i; break; }
        if (!st->DnsCache[i].Valid && slot < 0) slot = (int)i;
    }
    if (slot < 0) slot = 0;
    st->DnsCache[slot].Valid  = TRUE;
    st->DnsCache[slot].Ip     = ip;
    st->DnsCache[slot].TtlSec = ttl;
    uint32_t i = 0U;
    while (host[i] != '\0' && i < 63U) { st->DnsCache[slot].Host[i] = host[i]; i++; }
    st->DnsCache[slot].Host[i] = '\0';
}

static uint16_t dns_skip_name(const uint8_t *pkt, uint16_t len, uint16_t pos) {
    while (pos < len) {
        uint8_t c = pkt[pos];
        if (c == 0U) return (uint16_t)(pos + 1U);
        if ((c & 0xC0U) == 0xC0U) return (uint16_t)(pos + 2U);
        pos = (uint16_t)(pos + 1U + c);
    }
    return len;
}

NTSTATUS NetDnsParseResponse(APEX_NET_STACK *st, const uint8_t *pkt, uint16_t len,
                             PCSTR expected_host, uint16_t expected_txid, uint32_t *out_ip) {
    if (!st || !pkt || len < 12U || !expected_host || !out_ip) return STATUS_INVALID_PARAMETER;
    if (rd_be16(pkt + 0) != expected_txid) return STATUS_DATA_ERROR;
    uint16_t flags = rd_be16(pkt + 2);
    if ((flags & 0x8000U) == 0U) return STATUS_DATA_ERROR;
    if ((flags & 0x000FU) != 0U) return STATUS_OBJECT_NAME_NOT_FOUND; /* NXDOMAIN / SERVFAIL */
    uint16_t qd = rd_be16(pkt + 4);
    uint16_t an = rd_be16(pkt + 6);
    if (an == 0U) return STATUS_OBJECT_NAME_NOT_FOUND;

    uint16_t pos = 12U;
    for (uint16_t i = 0U; i < qd && pos < len; ++i) {
        pos = dns_skip_name(pkt, len, pos);
        pos = (uint16_t)(pos + 4U);
    }
    for (uint16_t i = 0U; i < an && pos + 12U <= len; ++i) {
        pos = dns_skip_name(pkt, len, pos);
        if ((uint32_t)pos + 10U > len) break;
        uint16_t rtype = rd_be16(pkt + pos);
        uint16_t rcls  = rd_be16(pkt + pos + 2);
        uint32_t ttl   = rd_be32(pkt + pos + 4);
        uint16_t rdlen = rd_be16(pkt + pos + 8);
        pos = (uint16_t)(pos + 10U);
        if ((uint32_t)pos + rdlen > len) break;
        if (rtype == 1U && rcls == 1U && rdlen == 4U) {
            uint32_t ip = rd_be32(pkt + pos);
            dns_cache_insert(st, expected_host, ip, ttl);
            *out_ip = ip;
            return STATUS_SUCCESS;
        }
        pos = (uint16_t)(pos + rdlen);
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

/* ============================================================================
 * 6. TCP Segment Builder & Sockets API (UDP + TCP + Poll)
 * ============================================================================ */
#define TCP_FL_FIN 0x01U
#define TCP_FL_SYN 0x02U
#define TCP_FL_RST 0x04U
#define TCP_FL_PSH 0x08U
#define TCP_FL_ACK 0x10U

static NTSTATUS tcp_send_seg(APEX_NET_STACK *st, uint16_t src_port, uint32_t dst_ip, uint16_t dst_port,
                             uint32_t seq, uint32_t ack, uint8_t flags,
                             const uint8_t *payload, uint16_t plen) {
    if (plen > 1400U) return STATUS_INVALID_PARAMETER;
    uint8_t *seg = (uint8_t *)ExAllocatePoolWithTag((SIZE_T)(20U + plen), NET36_POOL_TAG);
    if (!seg) return STATUS_INSUFFICIENT_RESOURCES;
    n_zero(seg, 20U);
    wr_be16(seg + 0, src_port);
    wr_be16(seg + 2, dst_port);
    wr_be32(seg + 4, seq);
    wr_be32(seg + 8, ack);
    seg[12] = 0x50U; /* Data offset = 5 (20 bytes) */
    seg[13] = flags;
    wr_be16(seg + 14, 4096U); /* Window */
    if (payload && plen > 0U) n_copy(seg + 20, payload, plen);
    wr_be16(seg + 16, net_pseudo_checksum(st->IpAddr, dst_ip, APEX_IP_PROTO_TCP, seg, (uint16_t)(20U + plen)));
    NTSTATUS rc = net_send_ipv4(st, dst_ip, APEX_IP_PROTO_TCP, seg, (uint16_t)(20U + plen));
    ExFreePoolWithTag(seg, NET36_POOL_TAG);
    return rc;
}

NTSTATUS NetSockCreate(APEX_NET_STACK *st, uint32_t type, uint32_t *out_sock_id) {
    if (!st || !out_sock_id || (type != APEX_SOCK_DGRAM && type != APEX_SOCK_STREAM)) {
        return STATUS_INVALID_PARAMETER;
    }
    for (uint32_t i = 0U; i < APEX_NET_MAX_SOCKETS; ++i) {
        if (!st->Sockets[i].InUse) {
            n_zero(&st->Sockets[i], sizeof(st->Sockets[i]));
            st->Sockets[i].InUse           = TRUE;
            st->Sockets[i].Type            = type;
            st->Sockets[i].PendingChildIdx = -1;
            *out_sock_id = i;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS NetSockBind(APEX_NET_STACK *st, uint32_t sock_id, uint32_t ip, uint16_t port) {
    if (!st || sock_id >= APEX_NET_MAX_SOCKETS || !st->Sockets[sock_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    if (port == 0U) {
        port = st->NextEphemeralPort++;
        if (st->NextEphemeralPort < 49152U) st->NextEphemeralPort = 49152U;
    } else {
        for (uint32_t i = 0U; i < APEX_NET_MAX_SOCKETS; ++i) {
            if (i != sock_id && st->Sockets[i].InUse &&
                st->Sockets[i].Type == st->Sockets[sock_id].Type &&
                st->Sockets[i].LocalPort == port &&
                st->Sockets[i].TcpState != APEX_TCP_ESTABLISHED) {
                return STATUS_ADDRESS_ALREADY_EXISTS;
            }
        }
    }
    st->Sockets[sock_id].LocalIp   = (ip == 0U) ? st->IpAddr : ip;
    st->Sockets[sock_id].LocalPort = port;
    return STATUS_SUCCESS;
}

NTSTATUS NetSockSendTo(APEX_NET_STACK *st, uint32_t sock_id, uint32_t dst_ip, uint16_t dst_port,
                       const void *data, uint16_t len) {
    if (!st || sock_id >= APEX_NET_MAX_SOCKETS || !st->Sockets[sock_id].InUse ||
        st->Sockets[sock_id].Type != APEX_SOCK_DGRAM || !data || len > APEX_UDP_DGRAM_MAX) {
        return STATUS_INVALID_PARAMETER;
    }
    if (st->Sockets[sock_id].LocalPort == 0U) {
        (void)NetSockBind(st, sock_id, st->IpAddr, 0U);
    }
    uint16_t ulen = (uint16_t)(8U + len);
    uint8_t *udp = (uint8_t *)ExAllocatePoolWithTag(ulen, NET36_POOL_TAG);
    if (!udp) return STATUS_INSUFFICIENT_RESOURCES;
    wr_be16(udp + 0, st->Sockets[sock_id].LocalPort);
    wr_be16(udp + 2, dst_port);
    wr_be16(udp + 4, ulen);
    wr_be16(udp + 6, 0U);
    n_copy(udp + 8, data, len);
    uint16_t csum = net_pseudo_checksum(st->IpAddr, dst_ip, APEX_IP_PROTO_UDP, udp, ulen);
    wr_be16(udp + 6, (csum == 0U) ? 0xFFFFU : csum);
    NTSTATUS rc = net_send_ipv4(st, dst_ip, APEX_IP_PROTO_UDP, udp, ulen);
    ExFreePoolWithTag(udp, NET36_POOL_TAG);
    return rc;
}

NTSTATUS NetSockRecvFrom(APEX_NET_STACK *st, uint32_t sock_id, void *out_buf, uint16_t cap,
                         uint16_t *out_len, uint32_t *out_src_ip, uint16_t *out_src_port) {
    if (!st || sock_id >= APEX_NET_MAX_SOCKETS || !st->Sockets[sock_id].InUse ||
        st->Sockets[sock_id].Type != APEX_SOCK_DGRAM || !out_buf || !out_len) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_NET_SOCKET *sk = &st->Sockets[sock_id];
    if (sk->UdpCount == 0U) return STATUS_MORE_ENTRIES; /* Non-blocking empty */
    APEX_UDP_PKT *pkt = &sk->UdpQ[sk->UdpHead];
    uint16_t n = (pkt->Len > cap) ? cap : pkt->Len;
    n_copy(out_buf, pkt->Data, n);
    *out_len = n;
    if (out_src_ip)   *out_src_ip   = pkt->SrcIp;
    if (out_src_port) *out_src_port = pkt->SrcPort;
    sk->UdpHead = (sk->UdpHead + 1U) % APEX_UDP_QUEUE_DEPTH;
    sk->UdpCount--;
    return STATUS_SUCCESS;
}

NTSTATUS NetSockListen(APEX_NET_STACK *st, uint32_t sock_id) {
    if (!st || sock_id >= APEX_NET_MAX_SOCKETS || !st->Sockets[sock_id].InUse ||
        st->Sockets[sock_id].Type != APEX_SOCK_STREAM || st->Sockets[sock_id].LocalPort == 0U) {
        return STATUS_INVALID_PARAMETER;
    }
    st->Sockets[sock_id].TcpState        = APEX_TCP_LISTEN;
    st->Sockets[sock_id].PendingChildIdx = -1;
    return STATUS_SUCCESS;
}

NTSTATUS NetSockConnect(APEX_NET_STACK *st, uint32_t sock_id, uint32_t dst_ip, uint16_t dst_port) {
    if (!st || sock_id >= APEX_NET_MAX_SOCKETS || !st->Sockets[sock_id].InUse ||
        st->Sockets[sock_id].Type != APEX_SOCK_STREAM) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_NET_SOCKET *sk = &st->Sockets[sock_id];
    if (sk->LocalPort == 0U) (void)NetSockBind(st, sock_id, st->IpAddr, 0U);
    sk->PeerIp   = dst_ip;
    sk->PeerPort = dst_port;
    sk->SndNext  = 1000U;
    sk->RcvNext  = 0U;
    sk->TcpState = APEX_TCP_SYN_SENT;
    NTSTATUS rc  = tcp_send_seg(st, sk->LocalPort, dst_ip, dst_port, sk->SndNext, 0U, TCP_FL_SYN, NULL, 0U);
    if (NT_SUCCESS(rc)) sk->SndNext++;
    return rc;
}

NTSTATUS NetSockAccept(APEX_NET_STACK *st, uint32_t listen_sock_id, uint32_t *out_client_sock_id) {
    if (!st || listen_sock_id >= APEX_NET_MAX_SOCKETS || !out_client_sock_id) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_NET_SOCKET *ls = &st->Sockets[listen_sock_id];
    if (!ls->InUse || ls->TcpState != APEX_TCP_LISTEN) return STATUS_INVALID_PARAMETER;
    if (ls->PendingChildIdx < 0) return STATUS_MORE_ENTRIES;
    *out_client_sock_id = (uint32_t)ls->PendingChildIdx;
    ls->PendingChildIdx = -1;
    return STATUS_SUCCESS;
}

NTSTATUS NetSockSend(APEX_NET_STACK *st, uint32_t sock_id, const void *data, uint16_t len, uint16_t *out_sent) {
    if (!st || sock_id >= APEX_NET_MAX_SOCKETS || !st->Sockets[sock_id].InUse || !data || len == 0U) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_NET_SOCKET *sk = &st->Sockets[sock_id];
    if (sk->ResetError) return STATUS_CONNECTION_RESET;
    if (sk->TcpState != APEX_TCP_ESTABLISHED) return STATUS_DEVICE_NOT_READY;
    uint16_t chunk = (len > 1024U) ? 1024U : len;
    NTSTATUS rc = tcp_send_seg(st, sk->LocalPort, sk->PeerIp, sk->PeerPort,
                               sk->SndNext, sk->RcvNext, TCP_FL_PSH | TCP_FL_ACK,
                               (const uint8_t *)data, chunk);
    if (NT_SUCCESS(rc)) {
        sk->SndNext += chunk;
        if (out_sent) *out_sent = chunk;
    }
    return rc;
}

NTSTATUS NetSockRecv(APEX_NET_STACK *st, uint32_t sock_id, void *out_buf, uint16_t cap, uint16_t *out_recv) {
    if (!st || sock_id >= APEX_NET_MAX_SOCKETS || !st->Sockets[sock_id].InUse || !out_buf || !out_recv) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_NET_SOCKET *sk = &st->Sockets[sock_id];
    if (sk->ResetError) return STATUS_CONNECTION_RESET;
    if (sk->RxLen == 0U) {
        if (sk->PeerFin) { *out_recv = 0U; return STATUS_SUCCESS; }
        return STATUS_MORE_ENTRIES;
    }
    uint16_t n = (sk->RxLen > cap) ? cap : (uint16_t)sk->RxLen;
    n_copy(out_buf, sk->RxStream, n);
    if (n < sk->RxLen) {
        for (uint32_t i = 0U; i < sk->RxLen - n; ++i) {
            sk->RxStream[i] = sk->RxStream[i + n];
        }
    }
    sk->RxLen -= n;
    *out_recv = n;
    return STATUS_SUCCESS;
}

NTSTATUS NetSockSendRst(APEX_NET_STACK *st, uint32_t sock_id) {
    if (!st || sock_id >= APEX_NET_MAX_SOCKETS || !st->Sockets[sock_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_NET_SOCKET *sk = &st->Sockets[sock_id];
    NTSTATUS rc = tcp_send_seg(st, sk->LocalPort, sk->PeerIp, sk->PeerPort,
                               sk->SndNext, sk->RcvNext, TCP_FL_RST | TCP_FL_ACK, NULL, 0U);
    sk->TcpState = APEX_TCP_CLOSED;
    return rc;
}

NTSTATUS NetSockClose(APEX_NET_STACK *st, uint32_t sock_id) {
    if (!st || sock_id >= APEX_NET_MAX_SOCKETS || !st->Sockets[sock_id].InUse) {
        return STATUS_INVALID_PARAMETER;
    }
    APEX_NET_SOCKET *sk = &st->Sockets[sock_id];
    if (sk->Type == APEX_SOCK_STREAM &&
        (sk->TcpState == APEX_TCP_ESTABLISHED || sk->TcpState == APEX_TCP_CLOSE_WAIT)) {
        (void)tcp_send_seg(st, sk->LocalPort, sk->PeerIp, sk->PeerPort,
                           sk->SndNext, sk->RcvNext, TCP_FL_FIN | TCP_FL_ACK, NULL, 0U);
        sk->SndNext++;
    }
    n_zero(sk, sizeof(*sk));
    sk->PendingChildIdx = -1;
    return STATUS_SUCCESS;
}

uint32_t NetSockPoll(const APEX_NET_STACK *st, APEX_POLLFD *fds, uint32_t nfds) {
    if (!st || !fds) return 0U;
    uint32_t ready = 0U;
    for (uint32_t i = 0U; i < nfds; ++i) {
        fds[i].Revents = 0U;
        if (fds[i].SockId >= APEX_NET_MAX_SOCKETS || !st->Sockets[fds[i].SockId].InUse) {
            fds[i].Revents = APEX_POLLERR;
            ready++;
            continue;
        }
        const APEX_NET_SOCKET *sk = &st->Sockets[fds[i].SockId];
        if (sk->ResetError) {
            fds[i].Revents |= APEX_POLLERR | APEX_POLLHUP;
        }
        if (sk->Type == APEX_SOCK_DGRAM) {
            if ((fds[i].Events & APEX_POLLIN) && sk->UdpCount > 0U) fds[i].Revents |= APEX_POLLIN;
            if (fds[i].Events & APEX_POLLOUT) fds[i].Revents |= APEX_POLLOUT;
        } else {
            if ((fds[i].Events & APEX_POLLIN) &&
                (sk->RxLen > 0U || sk->PeerFin || sk->PendingChildIdx >= 0)) {
                fds[i].Revents |= APEX_POLLIN;
            }
            if ((fds[i].Events & APEX_POLLOUT) && sk->TcpState == APEX_TCP_ESTABLISHED) {
                fds[i].Revents |= APEX_POLLOUT;
            }
            if (sk->PeerFin) fds[i].Revents |= APEX_POLLHUP;
        }
        if (fds[i].Revents != 0U) ready++;
    }
    return ready;
}

/* ============================================================================
 * 7. Inbound Packet Demultiplexer (Ethernet -> ARP / IPv4 -> ICMP / UDP / TCP)
 * ============================================================================ */
static void handle_arp(APEX_NET_STACK *st, const uint8_t *arp, uint16_t len) {
    if (len < 28U) { st->BadFrameDrops++; return; }
    uint16_t op      = rd_be16(arp + 6);
    const uint8_t *smac = arp + 8;
    uint32_t sip     = rd_be32(arp + 14);
    uint32_t tip     = rd_be32(arp + 24);
    NetArpInsert(st, sip, smac, 300U);
    if (op == 1U && tip == st->IpAddr && st->IpAddr != 0U) {
        (void)net_send_arp_pkt(st, 2U, smac, sip);
    }
}

static void handle_icmp(APEX_NET_STACK *st, uint32_t src_ip, const uint8_t *icmp, uint16_t len) {
    if (len < 8U) { st->BadFrameDrops++; return; }
    if (NetChecksum16(icmp, len) != 0U) { st->BadChecksumDrops++; return; }
    uint8_t type = icmp[0];
    uint16_t id  = rd_be16(icmp + 4);
    uint16_t seq = rd_be16(icmp + 6);
    if (type == 8U) { /* Echo Request -> send Echo Reply */
        uint8_t *rep = (uint8_t *)ExAllocatePoolWithTag(len, NET36_POOL_TAG);
        if (!rep) return;
        n_copy(rep, icmp, len);
        rep[0] = 0U; /* Echo Reply */
        wr_be16(rep + 2, 0U);
        wr_be16(rep + 2, NetChecksum16(rep, len));
        (void)net_send_ipv4(st, src_ip, APEX_IP_PROTO_ICMP, rep, len);
        ExFreePoolWithTag(rep, NET36_POOL_TAG);
    } else if (type == 0U) { /* Echo Reply */
        st->LastPingReplyId  = id;
        st->LastPingReplySeq = seq;
        st->PingRepliesRecv++;
    }
}

static void handle_udp(APEX_NET_STACK *st, uint32_t src_ip, uint32_t dst_ip,
                       const uint8_t *udp, uint16_t len) {
    if (len < 8U) { st->BadFrameDrops++; return; }
    uint16_t sport = rd_be16(udp + 0);
    uint16_t dport = rd_be16(udp + 2);
    uint16_t ulen  = rd_be16(udp + 4);
    uint16_t csum  = rd_be16(udp + 6);
    if (ulen < 8U || ulen > len) { st->BadFrameDrops++; return; }
    if (csum != 0U && net_pseudo_checksum(src_ip, dst_ip, APEX_IP_PROTO_UDP, udp, ulen) != 0U) {
        st->BadChecksumDrops++;
        return;
    }
    uint16_t plen = (uint16_t)(ulen - 8U);
    if (plen > APEX_UDP_DGRAM_MAX) plen = APEX_UDP_DGRAM_MAX;
    for (uint32_t i = 0U; i < APEX_NET_MAX_SOCKETS; ++i) {
        APEX_NET_SOCKET *sk = &st->Sockets[i];
        if (sk->InUse && sk->Type == APEX_SOCK_DGRAM && sk->LocalPort == dport) {
            if (sk->UdpCount < APEX_UDP_QUEUE_DEPTH) {
                uint32_t tail = (sk->UdpHead + sk->UdpCount) % APEX_UDP_QUEUE_DEPTH;
                sk->UdpQ[tail].SrcIp   = src_ip;
                sk->UdpQ[tail].SrcPort = sport;
                sk->UdpQ[tail].Len     = plen;
                n_copy(sk->UdpQ[tail].Data, udp + 8, plen);
                sk->UdpCount++;
            }
            return;
        }
    }
}

static void handle_tcp(APEX_NET_STACK *st, uint32_t src_ip, uint32_t dst_ip,
                       const uint8_t *tcp, uint16_t len) {
    if (len < 20U) { st->BadFrameDrops++; return; }
    if (net_pseudo_checksum(src_ip, dst_ip, APEX_IP_PROTO_TCP, tcp, len) != 0U) {
        st->BadChecksumDrops++;
        return;
    }
    uint16_t sport = rd_be16(tcp + 0);
    uint16_t dport = rd_be16(tcp + 2);
    uint32_t seq   = rd_be32(tcp + 4);
    uint32_t ack   = rd_be32(tcp + 8);
    uint8_t  doff  = (uint8_t)((tcp[12] >> 4) * 4U);
    uint8_t  flags = tcp[13];
    if (doff < 20U || doff > len) { st->BadFrameDrops++; return; }
    const uint8_t *payload = tcp + doff;
    uint16_t plen = (uint16_t)(len - doff);

    /* Match established / active socket first */
    APEX_NET_SOCKET *sk = NULL;
    APEX_NET_SOCKET *listener = NULL;
    for (uint32_t i = 0U; i < APEX_NET_MAX_SOCKETS; ++i) {
        APEX_NET_SOCKET *c = &st->Sockets[i];
        if (!c->InUse || c->Type != APEX_SOCK_STREAM || c->LocalPort != dport) continue;
        if (c->TcpState == APEX_TCP_LISTEN) {
            listener = c;
        } else if (c->PeerIp == src_ip && c->PeerPort == sport) {
            sk = c;
            break;
        }
    }

    if (!sk && listener && (flags & TCP_FL_SYN) != 0U && (flags & TCP_FL_ACK) == 0U) {
        uint32_t cid = 0U;
        if (NT_SUCCESS(NetSockCreate(st, APEX_SOCK_STREAM, &cid))) {
            APEX_NET_SOCKET *ch = &st->Sockets[cid];
            ch->LocalIp   = st->IpAddr;
            ch->LocalPort = dport;
            ch->PeerIp    = src_ip;
            ch->PeerPort  = sport;
            ch->SndNext   = 5000U;
            ch->RcvNext   = seq + 1U;
            ch->TcpState  = APEX_TCP_SYN_RCVD;
            listener->PendingChildIdx = (int32_t)cid;
            (void)tcp_send_seg(st, dport, src_ip, sport, ch->SndNext, ch->RcvNext,
                               TCP_FL_SYN | TCP_FL_ACK, NULL, 0U);
            ch->SndNext++;
        }
        return;
    }
    if (!sk) return;

    if ((flags & TCP_FL_RST) != 0U) {
        sk->ResetError = TRUE;
        sk->TcpState   = APEX_TCP_CLOSED;
        return;
    }

    if (sk->TcpState == APEX_TCP_SYN_SENT && (flags & (TCP_FL_SYN | TCP_FL_ACK)) == (TCP_FL_SYN | TCP_FL_ACK)) {
        if (ack == sk->SndNext) {
            sk->RcvNext  = seq + 1U;
            sk->TcpState = APEX_TCP_ESTABLISHED;
            (void)tcp_send_seg(st, sk->LocalPort, sk->PeerIp, sk->PeerPort,
                               sk->SndNext, sk->RcvNext, TCP_FL_ACK, NULL, 0U);
        }
        return;
    }

    if (sk->TcpState == APEX_TCP_SYN_RCVD && (flags & TCP_FL_ACK) != 0U) {
        if (ack == sk->SndNext) {
            sk->TcpState = APEX_TCP_ESTABLISHED;
        }
    }

    if (sk->TcpState == APEX_TCP_ESTABLISHED && plen > 0U) {
        if (seq == sk->RcvNext) {
            uint32_t avail = APEX_SOCK_BUF_SIZE - sk->RxLen;
            uint16_t take  = (plen > avail) ? (uint16_t)avail : plen;
            n_copy(sk->RxStream + sk->RxLen, payload, take);
            sk->RxLen   += take;
            sk->RcvNext += take;
        }
        (void)tcp_send_seg(st, sk->LocalPort, sk->PeerIp, sk->PeerPort,
                           sk->SndNext, sk->RcvNext, TCP_FL_ACK, NULL, 0U);
    }

    if ((flags & TCP_FL_FIN) != 0U && sk->TcpState == APEX_TCP_ESTABLISHED) {
        sk->PeerFin  = TRUE;
        sk->RcvNext += 1U;
        sk->TcpState = APEX_TCP_CLOSE_WAIT;
        (void)tcp_send_seg(st, sk->LocalPort, sk->PeerIp, sk->PeerPort,
                           sk->SndNext, sk->RcvNext, TCP_FL_ACK, NULL, 0U);
    }
}

uint32_t NetStackPollRx(APEX_NET_STACK *st) {
    if (!st) return 0U;
    uint8_t *frame = (uint8_t *)ExAllocatePoolWithTag(APEX_ETH_FRAME_MAX, NET36_POOL_TAG);
    if (!frame) return 0U;
    uint32_t processed = 0U;
    while (processed < 32U) {
        uint16_t flen = E1000PollRx(&st->Nic, frame, APEX_ETH_FRAME_MAX);
        if (flen == 0U) break;
        processed++;
        if (flen < 14U) { st->BadFrameDrops++; continue; }
        uint16_t etype = rd_be16(frame + 12);
        if (etype == APEX_ETH_TYPE_ARP) {
            handle_arp(st, frame + 14, (uint16_t)(flen - 14U));
        } else if (etype == APEX_ETH_TYPE_IPV4) {
            const uint8_t *ip = frame + 14;
            uint16_t ilen = (uint16_t)(flen - 14U);
            if (ilen < 20U || (ip[0] >> 4) != 4U) { st->BadFrameDrops++; continue; }
            uint8_t ihl = (uint8_t)((ip[0] & 0x0FU) * 4U);
            uint16_t tot = rd_be16(ip + 2);
            if (ihl < 20U || tot < ihl || tot > ilen) { st->BadFrameDrops++; continue; }
            if (NetChecksum16(ip, ihl) != 0U) { st->BadChecksumDrops++; continue; }
            uint8_t  proto  = ip[9];
            uint32_t src_ip = rd_be32(ip + 12);
            uint32_t dst_ip = rd_be32(ip + 16);
            NetArpInsert(st, src_ip, frame + 6, 300U);
            const uint8_t *pay = ip + ihl;
            uint16_t plen = (uint16_t)(tot - ihl);
            if (proto == APEX_IP_PROTO_ICMP)      handle_icmp(st, src_ip, pay, plen);
            else if (proto == APEX_IP_PROTO_UDP)  handle_udp(st, src_ip, dst_ip, pay, plen);
            else if (proto == APEX_IP_PROTO_TCP)  handle_tcp(st, src_ip, dst_ip, pay, plen);
        }
    }
    ExFreePoolWithTag(frame, NET36_POOL_TAG);
    return processed;
}
