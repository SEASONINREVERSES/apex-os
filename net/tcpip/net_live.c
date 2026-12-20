/* ============================================================================
 * Apex OS Milestone 53 — Persistent Live Kernel Network Service & CSPRNG
 * MIT-licensed persistent bridge over net/ndis/ndis.c (RTL8139 PCI DMA) and
 * net/tcpip/net_stack_m36.c (Ethernet/ARP/IPv4/ICMP/DHCPv4/DNS/UDP/TCP).
 * ============================================================================ */

#include "apex_types.h"
#include "apex_net.h"
#include "apex_net_m36.h"
#include "apex_net_live.h"

#ifndef APEX_HOST_BUILD
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#endif

#ifndef APEX_HOST_BUILD
static APEX_NET_STACK g_LiveNetStack;
static uint8_t        g_LiveRxBuf[APEX_ETH_FRAME_MAX];
static BOOLEAN        g_LiveNetReady = FALSE;
#endif
static uint64_t       g_RngState[4]  = {
    0x243F6A8885A308D3ULL, 0x13198A2E03707344ULL,
    0xA4093822299F31D0ULL, 0x082EFA98EC4E6C89ULL
};
static BOOLEAN        g_RngSeeded    = FALSE;

static void nl_zero(void *dst, SIZE_T n) {
    uint8_t *p = (uint8_t *)dst;
    for (SIZE_T i = 0U; i < n; ++i) p[i] = 0U;
}

static void nl_copy(void *dst, const void *src, SIZE_T n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (SIZE_T i = 0U; i < n; ++i) d[i] = s[i];
}

static void nl_wr_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFU);
    p[1] = (uint8_t)((v >> 16) & 0xFFU);
    p[2] = (uint8_t)((v >> 8)  & 0xFFU);
    p[3] = (uint8_t)(v & 0xFFU);
}

static uint64_t nl_rotl64(uint64_t x, uint32_t r) {
    return (x << r) | (x >> (64U - r));
}

static uint64_t nl_rdtsc(void) {
#if defined(__x86_64__)
    uint32_t lo = 0U, hi = 0U;
    __asm__ __volatile__ ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | (uint64_t)lo;
#else
    return 0x5A5A5A5A12345678ULL;
#endif
}

static uint64_t nl_try_rdrand(void) {
#if defined(__x86_64__)
    uint32_t eax = 1U, ebx = 0U, ecx = 0U, edx = 0U;
    __asm__ __volatile__ ("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    if ((ecx & (1U << 30)) != 0U) {
        uint64_t val = 0ULL;
        uint8_t ok = 0U;
        for (uint32_t i = 0U; i < 8U; ++i) {
            __asm__ __volatile__ ("rdrand %0; setc %1" : "=r"(val), "=qm"(ok));
            if (ok) return val;
        }
    }
#endif
    return 0ULL;
}

static uint64_t nl_now_ticks(void) {
#ifndef APEX_HOST_BUILD
    return (uint64_t)KeGetPcr64()->TickCount;
#else
    return nl_rdtsc() >> 16;
#endif
}

#ifndef APEX_HOST_BUILD
static uint64_t nl_ms_to_ticks(uint32_t ms) {
    /* Post-init PIT runs at 200 Hz (5 ms/tick) */
    uint64_t t = ((uint64_t)ms + 4ULL) / 5ULL;
    return (t == 0ULL) ? 1ULL : t;
}

static void nl_wait_step(void) {
    uint64_t rflags = 0ULL;
    __asm__ __volatile__ ("pushfq; popq %0" : "=r"(rflags));
    if ((rflags & 0x200ULL) != 0ULL) {
        __asm__ __volatile__ ("hlt");
    } else {
        __asm__ __volatile__ ("pause");
    }
}
#endif

/* ============================================================================
 * Early CSPRNG Entropy Pool (SplitMix64 + xoshiro256** + HW entropy mixing)
 * ============================================================================ */
static uint64_t nl_splitmix64(uint64_t *x) {
    uint64_t z = (*x += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void nl_rng_reseed(void) {
    uint64_t seed = nl_rdtsc() ^ nl_try_rdrand() ^ (nl_now_ticks() << 17);
#ifndef APEX_HOST_BUILD
    PNDIS_ADAPTER_INFO nic = NdisGetPrimaryAdapter();
    if (nic) {
        uint64_t mac_mix = 0ULL;
        for (uint32_t i = 0U; i < 6U; ++i) {
            mac_mix = (mac_mix << 8) | (uint64_t)nic->MacAddress[i];
        }
        seed ^= mac_mix ^ ((uint64_t)nic->TxPackets << 32) ^ (uint64_t)nic->RxPackets;
    }
#endif
    for (uint32_t i = 0U; i < 4U; ++i) {
        g_RngState[i] ^= nl_splitmix64(&seed);
    }
    if ((g_RngState[0] | g_RngState[1] | g_RngState[2] | g_RngState[3]) == 0ULL) {
        g_RngState[0] = 0x9E3779B97F4A7C15ULL;
    }
    g_RngSeeded = TRUE;
}

static uint64_t nl_rng_next64(void) {
    if (!g_RngSeeded) nl_rng_reseed();
    /* Mix live RDTSC jitter every step for forward resistance */
    g_RngState[0] ^= nl_rdtsc();
    uint64_t result = nl_rotl64(g_RngState[1] * 5ULL, 7U) * 9ULL;
    uint64_t t = g_RngState[1] << 17;
    g_RngState[2] ^= g_RngState[0];
    g_RngState[3] ^= g_RngState[1];
    g_RngState[1] ^= g_RngState[2];
    g_RngState[0] ^= g_RngState[3];
    g_RngState[2] ^= t;
    g_RngState[3] = nl_rotl64(g_RngState[3], 45U);
    return result;
}

NTSTATUS NetLiveGetRandomBytes(void *out_buf, uint32_t len) {
    if (!out_buf && len > 0U) return STATUS_INVALID_PARAMETER;
    if (len > 65536U) return STATUS_INVALID_PARAMETER;
    uint8_t *dst = (uint8_t *)out_buf;
    uint32_t off = 0U;
    while (off < len) {
        uint64_t v = nl_rng_next64();
        for (uint32_t b = 0U; b < 8U && off < len; ++b) {
            dst[off++] = (uint8_t)((v >> (b * 8U)) & 0xFFU);
        }
    }
    return STATUS_SUCCESS;
}

/* ============================================================================
 * RFC 2131 DHCPv4 Client Message Builder (DISCOVER / REQUEST with Opt 50/54/55)
 * ============================================================================ */
NTSTATUS NetLiveBuildDhcpClientMsg(uint8_t msg_type, uint32_t xid, const uint8_t mac[6],
                                   uint32_t req_ip, uint32_t server_ip,
                                   uint8_t *out_buf, uint16_t buf_cap, uint16_t *out_len) {
    if (!mac || !out_buf || !out_len || buf_cap < 300U) return STATUS_BUFFER_TOO_SMALL;
    if (msg_type != 1U && msg_type != 3U) return STATUS_INVALID_PARAMETER;

    nl_zero(out_buf, 300U);
    out_buf[0]  = 1U;     /* BOOTREQUEST */
    out_buf[1]  = 1U;     /* HTYPE = Ethernet */
    out_buf[2]  = 6U;     /* HLEN = 6 */
    nl_wr_be32(out_buf + 4, xid);
    out_buf[10] = 0x80U;  /* FLAGS = Broadcast (0x8000) */
    nl_copy(out_buf + 28, mac, 6U);
    /* Magic cookie 99.130.83.99 */
    out_buf[236] = 99U; out_buf[237] = 130U; out_buf[238] = 83U; out_buf[239] = 99U;

    uint16_t pos = 240U;
    /* Option 53: DHCP Message Type */
    out_buf[pos++] = 53U; out_buf[pos++] = 1U; out_buf[pos++] = msg_type;
    /* Option 50: Requested IP Address (for REQUEST) */
    if (req_ip != 0U) {
        out_buf[pos++] = 50U; out_buf[pos++] = 4U; nl_wr_be32(out_buf + pos, req_ip); pos += 4U;
    }
    /* Option 54: Server Identifier (for REQUEST) */
    if (server_ip != 0U) {
        out_buf[pos++] = 54U; out_buf[pos++] = 4U; nl_wr_be32(out_buf + pos, server_ip); pos += 4U;
    }
    /* Option 55: Parameter Request List (1=Subnet, 3=Router, 6=DNS) */
    out_buf[pos++] = 55U; out_buf[pos++] = 3U;
    out_buf[pos++] = 1U;  out_buf[pos++] = 3U; out_buf[pos++] = 6U;
    /* Option 255: End */
    out_buf[pos++] = 255U;

    /* Pad to 300 bytes for strict BOOTP/DHCP server compatibility */
    *out_len = (pos < 300U) ? 300U : pos;
    return STATUS_SUCCESS;
}

#ifndef APEX_HOST_BUILD

static void nl_wire_tx(void *wire_ctx, const uint8_t *frame, uint16_t len) {
    (void)wire_ctx;
    __asm__ __volatile__ ("" ::: "memory");
    (void)NdisTransmitRawFrame(frame, len);
}

NTSTATUS NetLiveInit(void) {
    if (g_LiveNetReady) return STATUS_SUCCESS;
    PNDIS_ADAPTER_INFO nic = NdisGetPrimaryAdapter();
    if (!nic) return STATUS_DEVICE_NOT_READY;

    /* Default to QEMU SLIRP layout (10.0.2.15/24, gw 10.0.2.2, dns 10.0.2.3) until DHCP updates */
    uint32_t ip   = (nic->IpAddress != 0U) ? nic->IpAddress : APEX_IPV4(10, 0, 2, 15);
    uint32_t gw   = (nic->GatewayIp != 0U) ? nic->GatewayIp : APEX_IPV4(10, 0, 2, 2);
    uint32_t mask = APEX_IPV4(255, 255, 255, 0);

    NetStackInit(&g_LiveNetStack, nic->MacAddress, ip, mask, gw, nl_wire_tx, NULL);
    g_LiveNetStack.DnsServerIp = APEX_IPV4(10, 0, 2, 3);
    g_LiveNetReady = TRUE;
    nl_rng_reseed();
    return STATUS_SUCCESS;
}

void NetLivePumpRx(void) {
    if (!g_LiveNetReady) return;
    PNDIS_ADAPTER_INFO nic = NdisGetPrimaryAdapter();
    if (!nic || !nic->HardwarePresent) return;

    for (uint32_t i = 0U; i < 16U; ++i) {
        uint16_t n = NdisPollReceiveFrame(g_LiveRxBuf, APEX_ETH_FRAME_MAX);
        __asm__ __volatile__ ("" ::: "memory");
        if (n == 0U) break;
        NTSTATUS irc = E1000InjectRxFrame(&g_LiveNetStack.Nic, g_LiveRxBuf, n);
        if (!NT_SUCCESS(irc)) {
            (void)NetStackPollRx(&g_LiveNetStack);
            (void)E1000InjectRxFrame(&g_LiveNetStack.Nic, g_LiveRxBuf, n);
        }
    }
    (void)NetStackPollRx(&g_LiveNetStack);
}

NTSTATUS NetLiveEnsureRouteArp(uint32_t dst_ip, uint32_t timeout_ms) {
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;
    if (dst_ip == 0xFFFFFFFFU || dst_ip == 0U) return STATUS_SUCCESS;

    PNDIS_ADAPTER_INFO nic = NdisGetPrimaryAdapter();
    if (!nic || !nic->HardwarePresent) return STATUS_DEVICE_NOT_READY;

    uint32_t next_hop = dst_ip;
    if (g_LiveNetStack.Netmask != 0U &&
        (dst_ip & g_LiveNetStack.Netmask) != (g_LiveNetStack.IpAddr & g_LiveNetStack.Netmask)) {
        next_hop = g_LiveNetStack.GatewayIp;
    }

    uint8_t mac[6];
    if (NetArpLookup(&g_LiveNetStack, next_hop, mac)) {
        return STATUS_SUCCESS;
    }

    uint64_t t0 = nl_now_ticks();
    uint64_t deadline = t0 + nl_ms_to_ticks(timeout_ms);
    uint64_t next_tx = t0;
    uint32_t sent = 0U;

    while (nl_now_ticks() < deadline) {
        uint64_t now = nl_now_ticks();
        if (sent < 4U && now >= next_tx) {
            (void)NetSendArpRequest(&g_LiveNetStack, next_hop);
            sent++;
            next_tx = now + nl_ms_to_ticks(250U);
        }
        NetLivePumpRx();
        if (NetArpLookup(&g_LiveNetStack, next_hop, mac)) {
            return STATUS_SUCCESS;
        }
        nl_wait_step();
    }
    return STATUS_DEVICE_NOT_READY;
}

NTSTATUS NetLiveDhcpAcquire(uint32_t timeout_ms) {
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;

    PNDIS_ADAPTER_INFO nic = NdisGetPrimaryAdapter();
    if (!nic || !nic->HardwarePresent) return STATUS_DEVICE_NOT_READY;

    uint32_t sock_id = 0U;
    st = NetSockCreate(&g_LiveNetStack, APEX_SOCK_DGRAM, &sock_id);
    if (!NT_SUCCESS(st)) return st;

    st = NetSockBind(&g_LiveNetStack, sock_id, 0U, 68U);
    if (!NT_SUCCESS(st)) {
        (void)NetSockClose(&g_LiveNetStack, sock_id);
        return st;
    }

    uint32_t xid = (uint32_t)(nl_rng_next64() & 0xFFFFFFFFULL);
    if (xid == 0U) xid = 0x53415058U;

    uint8_t tx_pkt[320];
    uint8_t rx_pkt[APEX_UDP_DGRAM_MAX];
    uint16_t tx_len = 0U;

    g_LiveNetStack.DhcpXid   = xid;
    g_LiveNetStack.DhcpState = APEX_DHCP_SELECTING;

    uint32_t saved_ip = g_LiveNetStack.IpAddr;
    g_LiveNetStack.IpAddr = 0U; /* RFC 2131: source IP 0.0.0.0 during DISCOVER/REQUEST */

    st = NetLiveBuildDhcpClientMsg(1U, xid, nic->MacAddress, 0U, 0U, tx_pkt, sizeof(tx_pkt), &tx_len);
    if (NT_SUCCESS(st)) {
        (void)NetSockSendTo(&g_LiveNetStack, sock_id, 0xFFFFFFFFU, 67U, tx_pkt, tx_len);
    }

    uint64_t t0 = nl_now_ticks();
    uint64_t deadline = t0 + nl_ms_to_ticks(timeout_ms);
    BOOLEAN req_sent = FALSE;
    uint64_t next_retry = t0 + nl_ms_to_ticks(800U);

    while (nl_now_ticks() < deadline) {
        NetLivePumpRx();
        uint16_t rlen = 0U;
        uint32_t sip = 0U;
        uint16_t sport = 0U;
        while (NetSockRecvFrom(&g_LiveNetStack, sock_id, rx_pkt, sizeof(rx_pkt), &rlen, &sip, &sport) == STATUS_SUCCESS) {
            if (rlen >= 244U) {
                (void)NetDhcpProcessReply(&g_LiveNetStack, rx_pkt, rlen);
            }
        }

        if (g_LiveNetStack.DhcpState == APEX_DHCP_REQUESTING && !req_sent) {
            if (NT_SUCCESS(NetLiveBuildDhcpClientMsg(3U, xid, nic->MacAddress,
                                                     g_LiveNetStack.DhcpOfferedIp,
                                                     g_LiveNetStack.DhcpServerIp,
                                                     tx_pkt, sizeof(tx_pkt), &tx_len))) {
                (void)NetSockSendTo(&g_LiveNetStack, sock_id, 0xFFFFFFFFU, 67U, tx_pkt, tx_len);
                req_sent = TRUE;
                next_retry = nl_now_ticks() + nl_ms_to_ticks(800U);
            }
        } else if (g_LiveNetStack.DhcpState == APEX_DHCP_BOUND) {
            break;
        } else if (nl_now_ticks() >= next_retry) {
            if (!req_sent) {
                (void)NetLiveBuildDhcpClientMsg(1U, xid, nic->MacAddress, 0U, 0U, tx_pkt, sizeof(tx_pkt), &tx_len);
            } else {
                (void)NetLiveBuildDhcpClientMsg(3U, xid, nic->MacAddress,
                                                g_LiveNetStack.DhcpOfferedIp,
                                                g_LiveNetStack.DhcpServerIp,
                                                tx_pkt, sizeof(tx_pkt), &tx_len);
            }
            (void)NetSockSendTo(&g_LiveNetStack, sock_id, 0xFFFFFFFFU, 67U, tx_pkt, tx_len);
            next_retry = nl_now_ticks() + nl_ms_to_ticks(800U);
        }
        nl_wait_step();
    }

    (void)NetSockClose(&g_LiveNetStack, sock_id);

    if (g_LiveNetStack.DhcpState == APEX_DHCP_BOUND) {
        if (g_LiveNetStack.Netmask == 0U)     g_LiveNetStack.Netmask     = APEX_IPV4(255, 255, 255, 0);
        if (g_LiveNetStack.GatewayIp == 0U)   g_LiveNetStack.GatewayIp   = APEX_IPV4(10, 0, 2, 2);
        if (g_LiveNetStack.DnsServerIp == 0U) g_LiveNetStack.DnsServerIp = APEX_IPV4(10, 0, 2, 3);
        nic->IpAddress = g_LiveNetStack.IpAddr;
        nic->GatewayIp = g_LiveNetStack.GatewayIp;
        return STATUS_SUCCESS;
    }

    g_LiveNetStack.IpAddr = saved_ip;
    return STATUS_DEVICE_NOT_READY;
}

static BOOLEAN nl_parse_ipv4_literal(PCSTR s, uint32_t *out_ip) {
    if (!s || !out_ip) return FALSE;
    uint32_t parts[4] = { 0U, 0U, 0U, 0U };
    uint32_t p = 0U;
    BOOLEAN has_digit = FALSE;
    while (*s != '\0') {
        if (*s >= '0' && *s <= '9') {
            parts[p] = parts[p] * 10U + (uint32_t)(*s - '0');
            if (parts[p] > 255U) return FALSE;
            has_digit = TRUE;
        } else if (*s == '.') {
            if (!has_digit || p >= 3U) return FALSE;
            p++;
            has_digit = FALSE;
        } else {
            return FALSE;
        }
        s++;
    }
    if (!has_digit || p != 3U) return FALSE;
    *out_ip = APEX_IPV4(parts[0], parts[1], parts[2], parts[3]);
    return TRUE;
}

NTSTATUS NetLiveDnsResolve(PCSTR hostname, uint32_t *out_ip, uint32_t timeout_ms) {
    if (!hostname || hostname[0] == '\0' || !out_ip) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;

    if (nl_parse_ipv4_literal(hostname, out_ip)) {
        return STATUS_SUCCESS;
    }
    if (NetDnsCacheLookup(&g_LiveNetStack, hostname, out_ip)) {
        return STATUS_SUCCESS;
    }

    uint32_t dns_ip = (g_LiveNetStack.DnsServerIp != 0U)
                    ? g_LiveNetStack.DnsServerIp
                    : g_LiveNetStack.GatewayIp;
    st = NetLiveEnsureRouteArp(dns_ip, 1500U);
    if (!NT_SUCCESS(st)) return st;

    uint32_t sock_id = 0U;
    st = NetSockCreate(&g_LiveNetStack, APEX_SOCK_DGRAM, &sock_id);
    if (!NT_SUCCESS(st)) return st;

    uint16_t lport = (uint16_t)(41000U + (uint16_t)(nl_rng_next64() % 16000ULL));
    st = NetSockBind(&g_LiveNetStack, sock_id, g_LiveNetStack.IpAddr, lport);
    if (!NT_SUCCESS(st)) {
        (void)NetSockClose(&g_LiveNetStack, sock_id);
        return st;
    }

    uint16_t txid = (uint16_t)((nl_rng_next64() & 0xFFFFULL) | 0x1000U);
    uint8_t qbuf[256];
    uint16_t qlen = 0U;
    st = NetDnsBuildQuery(hostname, txid, qbuf, sizeof(qbuf), &qlen);
    if (!NT_SUCCESS(st)) {
        (void)NetSockClose(&g_LiveNetStack, sock_id);
        return st;
    }

    uint64_t t0 = nl_now_ticks();
    uint64_t deadline = t0 + nl_ms_to_ticks(timeout_ms);
    uint64_t next_tx = t0;
    uint32_t tries = 0U;
    uint8_t rbuf[APEX_UDP_DGRAM_MAX];
    NTSTATUS res = STATUS_OBJECT_NAME_NOT_FOUND;

    while (nl_now_ticks() < deadline) {
        if (tries < 3U && nl_now_ticks() >= next_tx) {
            (void)NetSockSendTo(&g_LiveNetStack, sock_id, dns_ip, 53U, qbuf, qlen);
            tries++;
            next_tx = nl_now_ticks() + nl_ms_to_ticks(700U);
        }
        NetLivePumpRx();
        uint16_t rlen = 0U;
        uint32_t sip = 0U;
        uint16_t sport = 0U;
        if (NetSockRecvFrom(&g_LiveNetStack, sock_id, rbuf, sizeof(rbuf), &rlen, &sip, &sport) == STATUS_SUCCESS) {
            NTSTATUS pst = NetDnsParseResponse(&g_LiveNetStack, rbuf, rlen, hostname, txid, out_ip);
            if (NT_SUCCESS(pst)) {
                res = STATUS_SUCCESS;
                break;
            }
            if (pst == STATUS_OBJECT_NAME_NOT_FOUND) {
                res = STATUS_OBJECT_NAME_NOT_FOUND;
                break;
            }
        }
        nl_wait_step();
    }

    (void)NetSockClose(&g_LiveNetStack, sock_id);
    return res;
}

NTSTATUS NetLiveSockCreate(uint32_t type, uint32_t *out_sock_id) {
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;
    return NetSockCreate(&g_LiveNetStack, type, out_sock_id);
}

NTSTATUS NetLiveSockBind(uint32_t sock_id, uint16_t port) {
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;
    return NetSockBind(&g_LiveNetStack, sock_id, g_LiveNetStack.IpAddr, port);
}

NTSTATUS NetLiveSockConnect(uint32_t sock_id, uint32_t dst_ip, uint16_t dst_port, uint32_t timeout_ms) {
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;
    if (sock_id >= APEX_NET_MAX_SOCKETS) return STATUS_INVALID_HANDLE;

    st = NetLiveEnsureRouteArp(dst_ip, 1500U);
    if (!NT_SUCCESS(st)) return st;

    st = NetSockConnect(&g_LiveNetStack, sock_id, dst_ip, dst_port);
    if (!NT_SUCCESS(st)) return st;

    uint64_t deadline = nl_now_ticks() + nl_ms_to_ticks(timeout_ms ? timeout_ms : 3000U);
    while (nl_now_ticks() < deadline) {
        NetLivePumpRx();
        APEX_NET_SOCKET *sk = &g_LiveNetStack.Sockets[sock_id];
        if (!sk->InUse) return STATUS_INVALID_HANDLE;
        if (sk->ResetError) return STATUS_CONNECTION_RESET;
        if (sk->TcpState == APEX_TCP_ESTABLISHED) return STATUS_SUCCESS;
        nl_wait_step();
    }
    return STATUS_DEVICE_NOT_READY;
}

NTSTATUS NetLiveSockSend(uint32_t sock_id, const void *buf, uint32_t len, uint32_t *out_sent) {
    if (!buf && len > 0U) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;

    const uint8_t *p = (const uint8_t *)buf;
    uint32_t total = 0U;
    while (total < len) {
        uint32_t chunk = len - total;
        if (chunk > 1400U) chunk = 1400U;
        uint16_t sent = 0U;
        st = NetSockSend(&g_LiveNetStack, sock_id, p + total, (uint16_t)chunk, &sent);
        if (!NT_SUCCESS(st)) {
            if (out_sent) *out_sent = total;
            return (total > 0U) ? STATUS_SUCCESS : st;
        }
        total += sent;
        NetLivePumpRx();
    }
    if (out_sent) *out_sent = total;
    return STATUS_SUCCESS;
}

NTSTATUS NetLiveSockRecv(uint32_t sock_id, void *buf, uint32_t cap, uint32_t timeout_ms, uint32_t *out_len) {
    if (!buf || cap == 0U || !out_len) return STATUS_INVALID_PARAMETER;
    *out_len = 0U;
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;
    if (sock_id >= APEX_NET_MAX_SOCKETS) return STATUS_INVALID_HANDLE;

    uint16_t req = (cap > APEX_SOCK_BUF_SIZE) ? (uint16_t)APEX_SOCK_BUF_SIZE : (uint16_t)cap;
    uint64_t deadline = nl_now_ticks() + nl_ms_to_ticks(timeout_ms ? timeout_ms : 2500U);

    for (;;) {
        NetLivePumpRx();
        uint16_t got = 0U;
        st = NetSockRecv(&g_LiveNetStack, sock_id, buf, req, &got);
        if (st == STATUS_SUCCESS) {
            if (got > 0U) {
                *out_len = (uint32_t)got;
                return STATUS_SUCCESS;
            }
            /* EOF (PeerFin with empty stream) */
            if (g_LiveNetStack.Sockets[sock_id].PeerFin) {
                *out_len = 0U;
                return STATUS_SUCCESS;
            }
        } else if (st == STATUS_CONNECTION_RESET || st == STATUS_INVALID_HANDLE) {
            return st;
        }
        if (nl_now_ticks() >= deadline) {
            return STATUS_DEVICE_NOT_READY;
        }
        nl_wait_step();
    }
}

NTSTATUS NetLiveSockSendTo(uint32_t sock_id, uint32_t dst_ip, uint16_t dst_port,
                           const void *buf, uint32_t len, uint32_t *out_sent) {
    if (!buf && len > 0U) return STATUS_INVALID_PARAMETER;
    if (len > 1400U) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;

    st = NetLiveEnsureRouteArp(dst_ip, 1500U);
    if (!NT_SUCCESS(st)) return st;

    st = NetSockSendTo(&g_LiveNetStack, sock_id, dst_ip, dst_port, buf, (uint16_t)len);
    if (NT_SUCCESS(st) && out_sent) *out_sent = len;
    return st;
}

NTSTATUS NetLiveSockRecvFrom(uint32_t sock_id, void *buf, uint32_t cap, uint32_t timeout_ms,
                             uint32_t *out_len, APEX_NET_LIVE_PEER *out_peer) {
    if (!buf || cap == 0U || !out_len) return STATUS_INVALID_PARAMETER;
    *out_len = 0U;
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;

    uint16_t req = (cap > APEX_UDP_DGRAM_MAX) ? (uint16_t)APEX_UDP_DGRAM_MAX : (uint16_t)cap;
    uint64_t deadline = nl_now_ticks() + nl_ms_to_ticks(timeout_ms ? timeout_ms : 2500U);

    for (;;) {
        NetLivePumpRx();
        uint16_t got = 0U;
        uint32_t sip = 0U;
        uint16_t sport = 0U;
        st = NetSockRecvFrom(&g_LiveNetStack, sock_id, buf, req, &got, &sip, &sport);
        if (st == STATUS_SUCCESS) {
            *out_len = (uint32_t)got;
            if (out_peer) {
                out_peer->IpAddr   = sip;
                out_peer->Port     = sport;
                out_peer->Reserved = 0U;
            }
            return STATUS_SUCCESS;
        }
        if (st == STATUS_INVALID_HANDLE) return st;
        if (nl_now_ticks() >= deadline) return STATUS_DEVICE_NOT_READY;
        nl_wait_step();
    }
}

NTSTATUS NetLiveSockClose(uint32_t sock_id) {
    if (!g_LiveNetReady) return STATUS_SUCCESS;
    NTSTATUS st = NetSockClose(&g_LiveNetStack, sock_id);
    /* Briefly drain peer FIN/ACK */
    for (uint32_t i = 0U; i < 4U; ++i) {
        NetLivePumpRx();
    }
    return st;
}

NTSTATUS NetLiveGetInfo(APEX_NET_LIVE_INFO *out_info) {
    if (!out_info) return STATUS_INVALID_PARAMETER;
    NTSTATUS st = NetLiveInit();
    if (!NT_SUCCESS(st)) return st;

    PNDIS_ADAPTER_INFO nic = NdisGetPrimaryAdapter();
    nl_zero(out_info, sizeof(*out_info));
    out_info->HardwarePresent = (nic && nic->HardwarePresent) ? 1U : 0U;
    out_info->DhcpBound       = (g_LiveNetStack.DhcpState == APEX_DHCP_BOUND) ? 1U : 0U;
    out_info->IpAddr          = g_LiveNetStack.IpAddr;
    out_info->Netmask         = g_LiveNetStack.Netmask;
    out_info->GatewayIp       = g_LiveNetStack.GatewayIp;
    out_info->DnsServerIp     = g_LiveNetStack.DnsServerIp;
    out_info->LeaseSec        = g_LiveNetStack.DhcpLeaseSec;
    out_info->TxPackets       = nic ? nic->TxPackets : 0U;
    out_info->RxPackets       = nic ? nic->RxPackets : 0U;
    if (nic) {
        nl_copy(out_info->MacAddress, nic->MacAddress, 6U);
    }
    return STATUS_SUCCESS;
}

#endif /* !APEX_HOST_BUILD */
