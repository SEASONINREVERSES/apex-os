/* ============================================================================
 * Apex OS Milestone 36 - Native Host Verification Suite (M36-T01..T10)
 * Compiled with -Wall -Wextra -Werror -fsanitize=address,undefined in CI.
 * Links net/tcpip/net_stack_m36.c.
 * ============================================================================ */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "apex_types.h"
#include "apex_net_m36.h"

typedef struct _HOST_ALLOC_HDR {
    SIZE_T Size;
    ULONG  Tag;
} HOST_ALLOC_HDR;

static SIZE_T g_alloc_bytes   = 0U;
static SIZE_T g_alloc_count   = 0U;
static int    g_checks_passed = 0;
static int    g_checks_failed = 0;

PVOID ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    HOST_ALLOC_HDR *hdr = (HOST_ALLOC_HDR *)calloc(1U, sizeof(HOST_ALLOC_HDR) + size);
    if (!hdr) return NULL;
    hdr->Size = size;
    hdr->Tag  = tag;
    g_alloc_bytes += size;
    g_alloc_count++;
    return (PVOID)(hdr + 1);
}

void ExFreePoolWithTag(PVOID ptr, ULONG tag) {
    if (!ptr) return;
    HOST_ALLOC_HDR *hdr = ((HOST_ALLOC_HDR *)ptr) - 1;
    if (hdr->Tag != tag) {
        fprintf(stderr, "[HOST_M36TEST] FAIL: pool tag mismatch expected=0x%08lX got=0x%08lX\n",
                (unsigned long)tag, (unsigned long)hdr->Tag);
        g_checks_failed++;
    }
    g_alloc_bytes -= hdr->Size;
    g_alloc_count--;
    free(hdr);
}

#define CHECK(cond, msg) do { \
    if (cond) { g_checks_passed++; } \
    else { fprintf(stderr, "[HOST_M36TEST] FAIL: %s (line %d)\n", (msg), __LINE__); g_checks_failed++; } \
} while (0)

typedef struct _WIRE_CTX {
    APEX_NET_STACK *Peer;
    BOOLEAN         CorruptNextFrame;
} WIRE_CTX;

static void host_wire_tx(void *ctx, const uint8_t *frame, uint16_t len) {
    WIRE_CTX *w = (WIRE_CTX *)ctx;
    if (!w || !w->Peer) return;
    if (w->CorruptNextFrame && len > 24U) {
        uint8_t bad[APEX_ETH_FRAME_MAX];
        memcpy(bad, frame, len);
        bad[20] ^= 0xFFU; /* Corrupt IPv4 header checksum */
        w->CorruptNextFrame = FALSE;
        (void)E1000InjectRxFrame(&w->Peer->Nic, bad, len);
        return;
    }
    (void)E1000InjectRxFrame(&w->Peer->Nic, frame, len);
}

static void pump(APEX_NET_STACK *a, APEX_NET_STACK *b) {
    for (int i = 0; i < 8; ++i) {
        if (NetStackPollRx(a) + NetStackPollRx(b) == 0U) break;
    }
}

int main(void) {
    APEX_NET_STACK *cli = (APEX_NET_STACK *)calloc(1U, sizeof(APEX_NET_STACK));
    APEX_NET_STACK *srv = (APEX_NET_STACK *)calloc(1U, sizeof(APEX_NET_STACK));
    WIRE_CTX wc = { srv, FALSE };
    WIRE_CTX ws = { cli, FALSE };

    const uint8_t mac_c[6] = { 0x52, 0x54, 0x00, 0x11, 0x22, 0x33 };
    const uint8_t mac_s[6] = { 0x52, 0x54, 0x00, 0x44, 0x55, 0x66 };
    const uint32_t ip_c    = APEX_IPV4(10, 0, 2, 15);
    const uint32_t ip_s    = APEX_IPV4(10, 0, 2, 2);
    const uint32_t mask    = APEX_IPV4(255, 255, 255, 0);

    NetStackInit(cli, mac_c, ip_c, mask, ip_s, host_wire_tx, &wc);
    NetStackInit(srv, mac_s, ip_s, mask, ip_s, host_wire_tx, &ws);

    /* ======================================================================
     * M36-T01: Intel e1000 64-bit DMA Ring & Link-State Enforcement
     * ====================================================================== */
    CHECK(cli->Nic.TxRing[0].BufferAddr == (uint64_t)(uintptr_t)cli->Nic.TxBufs[0],
          "M36-T01: e1000 TX ring uses native 64-bit buffer addresses");
    CHECK(cli->Nic.RxRing[0].BufferAddr == (uint64_t)(uintptr_t)cli->Nic.RxBufs[0],
          "M36-T01: e1000 RX ring uses native 64-bit buffer addresses");
    uint8_t dummy_frame[64];
    memset(dummy_frame, 0xAA, sizeof(dummy_frame));
    E1000SetLink(&cli->Nic, FALSE);
    CHECK(E1000Transmit(&cli->Nic, dummy_frame, 64U) == STATUS_DEVICE_NOT_READY,
          "M36-T01: TX rejected when link is down");
    E1000SetLink(&cli->Nic, TRUE);
    CHECK(E1000Transmit(&cli->Nic, dummy_frame, 10U) == STATUS_INVALID_PARAMETER,
          "M36-T01: undersized Ethernet frame rejected");
    CHECK(E1000Transmit(&cli->Nic, dummy_frame, APEX_ETH_FRAME_MAX + 1U) == STATUS_INVALID_PARAMETER,
          "M36-T01: oversized Ethernet frame rejected");

    /* ======================================================================
     * M36-T02: Ethernet II Framing & RFC 826 ARP Request/Reply + Cache
     * ====================================================================== */
    uint8_t mac_out[6] = { 0 };
    CHECK(!NetArpLookup(cli, ip_s, mac_out), "M36-T02: ARP cache initially empty");
    CHECK(NT_SUCCESS(NetSendArpRequest(cli, ip_s)), "M36-T02: send ARP request");
    pump(cli, srv);
    CHECK(NetArpLookup(cli, ip_s, mac_out) && memcmp(mac_out, mac_s, 6U) == 0,
          "M36-T02: client resolved server MAC via ARP reply");
    CHECK(NetArpLookup(srv, ip_c, mac_out) && memcmp(mac_out, mac_c, 6U) == 0,
          "M36-T02: server learned client MAC from ARP request");

    /* ======================================================================
     * M36-T03: IPv4 Checksum & ICMP Echo Request/Reply
     * ====================================================================== */
    const uint8_t ping_data[16] = "APEX_M36_ICMP!!";
    CHECK(NT_SUCCESS(NetSendIcmpEcho(cli, ip_s, 0xBEEFU, 42U, ping_data, 16U)),
          "M36-T03: send ICMP Echo Request");
    pump(cli, srv);
    CHECK(cli->PingRepliesRecv == 1U, "M36-T03: received ICMP Echo Reply");
    CHECK(cli->LastPingReplyId == 0xBEEFU && cli->LastPingReplySeq == 42U,
          "M36-T03: ICMP reply ID and sequence match");

    /* ======================================================================
     * M36-T04: DHCPv4 4-Way Lease Exchange (DISCOVER -> OFFER -> REQ -> ACK)
     * ====================================================================== */
    uint8_t dhcp_buf[512];
    uint16_t dlen = 0U;
    const uint32_t xid = 0xCAFE3600U;
    const uint32_t leased_ip = APEX_IPV4(10, 0, 2, 20);
    const uint32_t dns_srv   = APEX_IPV4(10, 0, 2, 3);
    CHECK(NT_SUCCESS(NetDhcpStart(cli, xid)) && cli->DhcpState == APEX_DHCP_SELECTING,
          "M36-T04: DHCP DISCOVER enters SELECTING");
    CHECK(NT_SUCCESS(NetDhcpBuildMsg(2U, xid, mac_c, leased_ip, ip_s, mask, ip_s, dns_srv, 7200U,
                                     dhcp_buf, sizeof(dhcp_buf), &dlen)),
          "M36-T04: build DHCP OFFER");
    CHECK(NT_SUCCESS(NetDhcpProcessReply(cli, dhcp_buf, dlen)) &&
          cli->DhcpState == APEX_DHCP_REQUESTING && cli->DhcpOfferedIp == leased_ip,
          "M36-T04: DHCP OFFER transitions to REQUESTING");
    /* Mismatched XID must be rejected */
    CHECK(NT_SUCCESS(NetDhcpBuildMsg(5U, xid + 1U, mac_c, leased_ip, ip_s, mask, ip_s, dns_srv, 7200U,
                                     dhcp_buf, sizeof(dhcp_buf), &dlen)),
          "M36-T04: build wrong-XID ACK");
    CHECK(NetDhcpProcessReply(cli, dhcp_buf, dlen) == STATUS_DATA_ERROR,
          "M36-T04: wrong-XID DHCP reply rejected");
    CHECK(NT_SUCCESS(NetDhcpBuildMsg(5U, xid, mac_c, leased_ip, ip_s, mask, ip_s, dns_srv, 7200U,
                                     dhcp_buf, sizeof(dhcp_buf), &dlen)),
          "M36-T04: build matching DHCP ACK");
    CHECK(NT_SUCCESS(NetDhcpProcessReply(cli, dhcp_buf, dlen)) &&
          cli->DhcpState == APEX_DHCP_BOUND && cli->IpAddr == leased_ip &&
          cli->DnsServerIp == dns_srv && cli->DhcpLeaseSec == 7200U,
          "M36-T04: DHCP ACK binds IP/mask/gw/DNS/lease");
    /* Restore client IP for subsequent socket tests */
    cli->IpAddr = ip_c;

    /* ======================================================================
     * M36-T05: RFC 1035 DNS Wire Codec, Cache & NXDOMAIN
     * ====================================================================== */
    uint8_t dns_buf[256];
    uint16_t dns_len = 0U;
    uint32_t resolved_ip = 0U, cached_ip = 0U;
    CHECK(NT_SUCCESS(NetDnsBuildQuery("api.apexos.dev", 0x1357U, dns_buf, sizeof(dns_buf), &dns_len)) &&
          dns_len > 20U, "M36-T05: encode DNS A query");
    CHECK(NT_SUCCESS(NetDnsBuildResponse("api.apexos.dev", 0x1357U, 0U, APEX_IPV4(203, 0, 113, 42),
                                         300U, dns_buf, sizeof(dns_buf), &dns_len)),
          "M36-T05: encode DNS A response with compression pointer");
    CHECK(NT_SUCCESS(NetDnsParseResponse(cli, dns_buf, dns_len, "api.apexos.dev", 0x1357U, &resolved_ip)) &&
          resolved_ip == APEX_IPV4(203, 0, 113, 42), "M36-T05: parse DNS A record");
    CHECK(NetDnsCacheLookup(cli, "API.APEXOS.DEV", &cached_ip) && cached_ip == resolved_ip,
          "M36-T05: case-insensitive DNS cache hit");
    /* NXDOMAIN */
    CHECK(NT_SUCCESS(NetDnsBuildResponse("missing.invalid", 0x2468U, 3U, 0U, 0U,
                                         dns_buf, sizeof(dns_buf), &dns_len)),
          "M36-T05: encode NXDOMAIN response");
    CHECK(NetDnsParseResponse(cli, dns_buf, dns_len, "missing.invalid", 0x2468U, &resolved_ip) ==
          STATUS_OBJECT_NAME_NOT_FOUND, "M36-T05: NXDOMAIN returns STATUS_OBJECT_NAME_NOT_FOUND");

    /* ======================================================================
     * M36-T06: UDP Datagram Sockets (bind, collision, sendto, recvfrom)
     * ====================================================================== */
    uint32_t u_cli = 0U, u_srv = 0U, u_dup = 0U;
    CHECK(NT_SUCCESS(NetSockCreate(cli, APEX_SOCK_DGRAM, &u_cli)), "M36-T06: create client UDP socket");
    CHECK(NT_SUCCESS(NetSockCreate(srv, APEX_SOCK_DGRAM, &u_srv)), "M36-T06: create server UDP socket");
    CHECK(NT_SUCCESS(NetSockCreate(srv, APEX_SOCK_DGRAM, &u_dup)), "M36-T06: create dup UDP socket");
    CHECK(NT_SUCCESS(NetSockBind(srv, u_srv, ip_s, 5353U)), "M36-T06: bind server UDP port 5353");
    CHECK(NetSockBind(srv, u_dup, ip_s, 5353U) == STATUS_ADDRESS_ALREADY_EXISTS,
          "M36-T06: duplicate UDP port bind rejected");
    CHECK(NT_SUCCESS(NetSockClose(srv, u_dup)), "M36-T06: close dup UDP socket");

    char rbuf[256];
    uint16_t rlen = 0U, sport = 0U;
    uint32_t sip = 0U;
    CHECK(NetSockRecvFrom(srv, u_srv, rbuf, sizeof(rbuf), &rlen, &sip, &sport) == STATUS_MORE_ENTRIES,
          "M36-T06: empty UDP queue returns STATUS_MORE_ENTRIES");
    CHECK(NT_SUCCESS(NetSockSendTo(cli, u_cli, ip_s, 5353U, "HELLO_UDP_M36", 13U)),
          "M36-T06: send UDP datagram");
    pump(cli, srv);
    CHECK(NT_SUCCESS(NetSockRecvFrom(srv, u_srv, rbuf, sizeof(rbuf), &rlen, &sip, &sport)) &&
          rlen == 13U && memcmp(rbuf, "HELLO_UDP_M36", 13U) == 0 && sip == ip_c && sport >= 49152U,
          "M36-T06: received UDP datagram with ephemeral source port");
    CHECK(NT_SUCCESS(NetSockClose(cli, u_cli)) && NT_SUCCESS(NetSockClose(srv, u_srv)),
          "M36-T06: close UDP sockets");

    /* ======================================================================
     * M36-T07 & M36-T08: TCP 3-Way Handshake, Bidirectional Stream & FIN Close
     * ====================================================================== */
    uint32_t t_listen = 0U, t_cli = 0U, t_acc = 0U;
    CHECK(NT_SUCCESS(NetSockCreate(srv, APEX_SOCK_STREAM, &t_listen)), "M36-T07: create listen socket");
    CHECK(NT_SUCCESS(NetSockBind(srv, t_listen, ip_s, 80U)), "M36-T07: bind TCP port 80");
    CHECK(NT_SUCCESS(NetSockListen(srv, t_listen)), "M36-T07: listen TCP port 80");
    CHECK(NT_SUCCESS(NetSockCreate(cli, APEX_SOCK_STREAM, &t_cli)), "M36-T07: create client TCP socket");
    CHECK(NT_SUCCESS(NetSockConnect(cli, t_cli, ip_s, 80U)), "M36-T07: initiate TCP SYN");
    pump(cli, srv);
    CHECK(NT_SUCCESS(NetSockAccept(srv, t_listen, &t_acc)), "M36-T07: accept established client");
    CHECK(cli->Sockets[t_cli].TcpState == APEX_TCP_ESTABLISHED &&
          srv->Sockets[t_acc].TcpState == APEX_TCP_ESTABLISHED,
          "M36-T07: both peers reached TCP ESTABLISHED");

    uint16_t sent = 0U, rcvd = 0U;
    const char *req = "GET / HTTP/1.1\r\nHost: apex.local\r\n\r\n";
    const char *rsp = "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nAPEX";
    CHECK(NT_SUCCESS(NetSockSend(cli, t_cli, req, (uint16_t)strlen(req), &sent)) && sent == strlen(req),
          "M36-T08: client sends HTTP request over TCP");
    pump(cli, srv);
    CHECK(NT_SUCCESS(NetSockRecv(srv, t_acc, rbuf, sizeof(rbuf), &rcvd)) &&
          rcvd == strlen(req) && memcmp(rbuf, req, rcvd) == 0,
          "M36-T08: server receives exact TCP byte stream");
    CHECK(NT_SUCCESS(NetSockSend(srv, t_acc, rsp, (uint16_t)strlen(rsp), &sent)) && sent == strlen(rsp),
          "M36-T08: server sends HTTP response over TCP");
    pump(cli, srv);
    CHECK(NT_SUCCESS(NetSockRecv(cli, t_cli, rbuf, sizeof(rbuf), &rcvd)) &&
          rcvd == strlen(rsp) && memcmp(rbuf, rsp, rcvd) == 0,
          "M36-T08: client receives exact HTTP response");

    /* Graceful FIN close */
    CHECK(NT_SUCCESS(NetSockClose(cli, t_cli)), "M36-T08: client sends FIN");
    pump(cli, srv);
    CHECK(srv->Sockets[t_acc].PeerFin && srv->Sockets[t_acc].TcpState == APEX_TCP_CLOSE_WAIT,
          "M36-T08: server observed PeerFin and entered CLOSE_WAIT");
    CHECK(NT_SUCCESS(NetSockRecv(srv, t_acc, rbuf, sizeof(rbuf), &rcvd)) && rcvd == 0U,
          "M36-T08: recv returns 0 (EOF) after PeerFin");
    CHECK(NT_SUCCESS(NetSockClose(srv, t_acc)), "M36-T08: server closes accepted socket");

    /* ======================================================================
     * M36-T09: NetSockPoll Readiness, Checksum Drop & TCP RST Injection
     * ====================================================================== */
    uint32_t t_cli2 = 0U, t_acc2 = 0U;
    CHECK(NT_SUCCESS(NetSockCreate(cli, APEX_SOCK_STREAM, &t_cli2)) &&
          NT_SUCCESS(NetSockConnect(cli, t_cli2, ip_s, 80U)), "M36-T09: open 2nd TCP connection");
    pump(cli, srv);
    CHECK(NT_SUCCESS(NetSockAccept(srv, t_listen, &t_acc2)), "M36-T09: accept 2nd TCP connection");

    /* Inject corrupted IPv4 header checksum -> must be dropped cleanly */
    uint32_t bad_before = srv->BadChecksumDrops;
    wc.CorruptNextFrame = TRUE;
    CHECK(NT_SUCCESS(NetSendIcmpEcho(cli, ip_s, 0x9999U, 1U, ping_data, 8U)),
          "M36-T09: send frame destined for wire corruption");
    pump(cli, srv);
    CHECK(srv->BadChecksumDrops == bad_before + 1U, "M36-T09: corrupted IPv4 checksum frame dropped");

    /* Poll readiness check */
    CHECK(NT_SUCCESS(NetSockSend(cli, t_cli2, "PING", 4U, &sent)), "M36-T09: send data for poll");
    pump(cli, srv);
    APEX_POLLFD pfds[2];
    pfds[0].SockId = t_acc2; pfds[0].Events = APEX_POLLIN | APEX_POLLOUT; pfds[0].Revents = 0U;
    pfds[1].SockId = t_listen; pfds[1].Events = APEX_POLLIN; pfds[1].Revents = 0U;
    CHECK(NetSockPoll(srv, pfds, 2U) == 1U &&
          (pfds[0].Revents & (APEX_POLLIN | APEX_POLLOUT)) == (APEX_POLLIN | APEX_POLLOUT) &&
          pfds[1].Revents == 0U,
          "M36-T09: NetSockPoll reports accurate POLLIN|POLLOUT");

    /* Inject RST -> client sees POLLERR|POLLHUP and STATUS_CONNECTION_RESET */
    CHECK(NT_SUCCESS(NetSockSendRst(srv, t_acc2)), "M36-T09: server sends RST");
    pump(cli, srv);
    APEX_POLLFD pcli = { t_cli2, APEX_POLLIN | APEX_POLLOUT, 0U };
    CHECK(NetSockPoll(cli, &pcli, 1U) == 1U &&
          (pcli.Revents & (APEX_POLLERR | APEX_POLLHUP)) == (APEX_POLLERR | APEX_POLLHUP),
          "M36-T09: client poll reports POLLERR|POLLHUP after RST");
    CHECK(NetSockRecv(cli, t_cli2, rbuf, sizeof(rbuf), &rcvd) == STATUS_CONNECTION_RESET,
          "M36-T09: client recv returns STATUS_CONNECTION_RESET");

    CHECK(NT_SUCCESS(NetSockClose(cli, t_cli2)) &&
          NT_SUCCESS(NetSockClose(srv, t_acc2)) &&
          NT_SUCCESS(NetSockClose(srv, t_listen)),
          "M36-T09: close remaining sockets");

    /* ======================================================================
     * M36-T10: Zero Pool Leaks & Teardown Cleanliness
     * ====================================================================== */
    free(srv);
    free(cli);
    CHECK(g_alloc_bytes == 0U && g_alloc_count == 0U, "M36-T10: zero leaked pool bytes & allocations");

    if (g_checks_failed == 0) {
        printf("[HOST_M36TEST] PASS (%d/%d M36-T01..T10 checks passed, 0 leaked bytes)\n",
               g_checks_passed, g_checks_passed);
        return 0;
    }
    fprintf(stderr, "[HOST_M36TEST] FAIL (%d passed, %d failed)\n", g_checks_passed, g_checks_failed);
    return 1;
}
