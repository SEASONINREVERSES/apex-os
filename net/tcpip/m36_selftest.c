/* ============================================================================
 * Apex OS Milestone 36 - Kernel-Mode Network Driver & Application Sockets Test
 * Runs during APEX_BOOT_TEST regression boot and via 'm36-test' serial command.
 * Emits: [M36_NET_PASS] nic=OK arp=OK icmp=OK dhcp=OK dns=OK udp=OK tcp=OK poll=OK fault=OK leaks=0
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_drv.h"
#include "apex_net_m36.h"

#define M36_ST_TAG 0x5436334DU /* 'M36T' */

static void m36_wire_deliver(void *peer_ctx, const uint8_t *frame, uint16_t len) {
    APEX_NET_STACK *peer = (APEX_NET_STACK *)peer_ctx;
    if (peer) (void)E1000InjectRxFrame(&peer->Nic, frame, len);
}

static void m36_pump(APEX_NET_STACK *a, APEX_NET_STACK *b) {
    for (uint32_t i = 0U; i < 6U; ++i) {
        uint32_t n = NetStackPollRx(a) + NetStackPollRx(b);
        if (n == 0U) break;
    }
}

BOOLEAN M36RunKernelSelfTest(void) {
    HalDisplayString("[M36] Running network driver path & application sockets self-test...\n");
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    BOOLEAN ok_nic = FALSE, ok_arp = FALSE, ok_icmp = FALSE, ok_dhcp = FALSE;
    BOOLEAN ok_dns = FALSE, ok_udp = FALSE, ok_tcp = FALSE, ok_poll = FALSE, ok_fault = FALSE;

    APEX_NET_STACK *cli = (APEX_NET_STACK *)ExAllocatePoolWithTag(sizeof(APEX_NET_STACK), M36_ST_TAG);
    APEX_NET_STACK *srv = (APEX_NET_STACK *)ExAllocatePoolWithTag(sizeof(APEX_NET_STACK), M36_ST_TAG);
    uint8_t *scratch = (uint8_t *)ExAllocatePoolWithTag(512U, M36_ST_TAG);
    if (!cli || !srv || !scratch) {
        if (cli) ExFreePoolWithTag(cli, M36_ST_TAG);
        if (srv) ExFreePoolWithTag(srv, M36_ST_TAG);
        if (scratch) ExFreePoolWithTag(scratch, M36_ST_TAG);
        HalDisplayString("[M36_NET_FAIL] pool_alloc\n");
        return FALSE;
    }

    static const uint8_t mac_c[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
    static const uint8_t mac_s[6] = { 0x52, 0x54, 0x00, 0xAB, 0xCD, 0xEF };
    const uint32_t ip_c = APEX_IPV4(10, 0, 2, 15);
    const uint32_t ip_s = APEX_IPV4(10, 0, 2, 2);
    const uint32_t mask = APEX_IPV4(255, 255, 255, 0);

    NetStackInit(cli, mac_c, ip_c, mask, ip_s, m36_wire_deliver, srv);
    NetStackInit(srv, mac_s, ip_s, mask, ip_s, m36_wire_deliver, cli);

    /* 1. e1000 64-bit DMA ring & link-down rejection */
    E1000SetLink(&cli->Nic, FALSE);
    if (E1000Transmit(&cli->Nic, scratch, 64U) == STATUS_DEVICE_NOT_READY) {
        E1000SetLink(&cli->Nic, TRUE);
        ok_nic = (cli->Nic.TxRing[0].BufferAddr == (uint64_t)(uintptr_t)cli->Nic.TxBufs[0]);
    }

    /* 2. ARP request/reply over wire */
    uint8_t resolved_mac[6] = { 0 };
    if (ok_nic && NT_SUCCESS(NetSendArpRequest(cli, ip_s))) {
        m36_pump(cli, srv);
        if (NetArpLookup(cli, ip_s, resolved_mac) &&
            resolved_mac[0] == mac_s[0] && resolved_mac[5] == mac_s[5]) {
            ok_arp = TRUE;
        }
    }

    /* 3. ICMP Echo Request/Reply */
    static const uint8_t ping_pay[8] = { 'A','P','E','X','P','I','N','G' };
    if (ok_arp && NT_SUCCESS(NetSendIcmpEcho(cli, ip_s, 0x1234U, 1U, ping_pay, 8U))) {
        m36_pump(cli, srv);
        ok_icmp = (cli->PingRepliesRecv == 1U && cli->LastPingReplyId == 0x1234U && cli->LastPingReplySeq == 1U);
    }

    /* 4. DHCPv4 4-way state machine */
    uint16_t dlen = 0U;
    const uint32_t xid = 0x3600ABCDU;
    if (ok_icmp && NT_SUCCESS(NetDhcpStart(cli, xid)) &&
        NT_SUCCESS(NetDhcpBuildMsg(2U, xid, mac_c, ip_c, ip_s, mask, ip_s, APEX_IPV4(10,0,2,3), 3600U, scratch, 512U, &dlen)) &&
        NT_SUCCESS(NetDhcpProcessReply(cli, scratch, dlen)) &&
        cli->DhcpState == APEX_DHCP_REQUESTING &&
        NT_SUCCESS(NetDhcpBuildMsg(5U, xid, mac_c, ip_c, ip_s, mask, ip_s, APEX_IPV4(10,0,2,3), 3600U, scratch, 512U, &dlen)) &&
        NT_SUCCESS(NetDhcpProcessReply(cli, scratch, dlen)) &&
        cli->DhcpState == APEX_DHCP_BOUND && cli->DnsServerIp == APEX_IPV4(10, 0, 2, 3)) {
        ok_dhcp = TRUE;
    }

    /* 5. RFC 1035 DNS wire response & cache */
    uint16_t dns_len = 0U;
    uint32_t dns_ip = 0U, cached_ip = 0U;
    if (ok_dhcp &&
        NT_SUCCESS(NetDnsBuildResponse("apex.local", 0x55AAU, 0U, APEX_IPV4(192,168,50,10), 120U, scratch, 512U, &dns_len)) &&
        NT_SUCCESS(NetDnsParseResponse(cli, scratch, dns_len, "apex.local", 0x55AAU, &dns_ip)) &&
        dns_ip == APEX_IPV4(192,168,50,10) &&
        NetDnsCacheLookup(cli, "APEX.LOCAL", &cached_ip) && cached_ip == dns_ip) {
        ok_dns = TRUE;
    }

    /* 6. UDP datagram exchange */
    uint32_t uc = 0U, us = 0U;
    if (ok_dns &&
        NT_SUCCESS(NetSockCreate(cli, APEX_SOCK_DGRAM, &uc)) &&
        NT_SUCCESS(NetSockCreate(srv, APEX_SOCK_DGRAM, &us)) &&
        NT_SUCCESS(NetSockBind(srv, us, ip_s, 9000U)) &&
        NT_SUCCESS(NetSockSendTo(cli, uc, ip_s, 9000U, "UDP_M36", 7U))) {
        m36_pump(cli, srv);
        uint16_t rlen = 0U, sport = 0U;
        uint32_t sip = 0U;
        if (NT_SUCCESS(NetSockRecvFrom(srv, us, scratch, 64U, &rlen, &sip, &sport)) &&
            rlen == 7U && sip == ip_c && scratch[0] == 'U' && scratch[6] == '6') {
            ok_udp = TRUE;
        }
        (void)NetSockClose(cli, uc);
        (void)NetSockClose(srv, us);
    }

    /* 7 & 8. TCP 3-way handshake, stream data, NetSockPoll, and RST fault */
    uint32_t tl = 0U, tc = 0U, ta = 0U;
    if (ok_udp &&
        NT_SUCCESS(NetSockCreate(srv, APEX_SOCK_STREAM, &tl)) &&
        NT_SUCCESS(NetSockBind(srv, tl, ip_s, 8080U)) &&
        NT_SUCCESS(NetSockListen(srv, tl)) &&
        NT_SUCCESS(NetSockCreate(cli, APEX_SOCK_STREAM, &tc)) &&
        NT_SUCCESS(NetSockConnect(cli, tc, ip_s, 8080U))) {
        m36_pump(cli, srv);
        if (NT_SUCCESS(NetSockAccept(srv, tl, &ta)) &&
            cli->Sockets[tc].TcpState == APEX_TCP_ESTABLISHED &&
            srv->Sockets[ta].TcpState == APEX_TCP_ESTABLISHED) {
            uint16_t sent = 0U, rcvd = 0U;
            if (NT_SUCCESS(NetSockSend(cli, tc, "HELLO_TCP36", 11U, &sent)) && sent == 11U) {
                m36_pump(cli, srv);
                APEX_POLLFD pfd;
                pfd.SockId = ta; pfd.Events = APEX_POLLIN | APEX_POLLOUT; pfd.Revents = 0U;
                if (NetSockPoll(srv, &pfd, 1U) == 1U &&
                    (pfd.Revents & APEX_POLLIN) != 0U && (pfd.Revents & APEX_POLLOUT) != 0U) {
                    ok_poll = TRUE;
                }
                if (NT_SUCCESS(NetSockRecv(srv, ta, scratch, 64U, &rcvd)) &&
                    rcvd == 11U && scratch[0] == 'H' && scratch[10] == '6') {
                    ok_tcp = TRUE;
                }
            }
            /* Inject TCP RST and verify POLLERR + STATUS_CONNECTION_RESET */
            if (ok_tcp && NT_SUCCESS(NetSockSendRst(srv, ta))) {
                m36_pump(cli, srv);
                uint16_t dummy = 0U;
                if (NetSockRecv(cli, tc, scratch, 16U, &dummy) == STATUS_CONNECTION_RESET) {
                    ok_fault = TRUE;
                }
            }
            (void)NetSockClose(srv, ta);
        }
        (void)NetSockClose(cli, tc);
        (void)NetSockClose(srv, tl);
    }

    ExFreePoolWithTag(scratch, M36_ST_TAG);
    ExFreePoolWithTag(srv, M36_ST_TAG);
    ExFreePoolWithTag(cli, M36_ST_TAG);

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN ok_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                       (pages_after == pages_before);

    if (ok_nic && ok_arp && ok_icmp && ok_dhcp && ok_dns &&
        ok_udp && ok_tcp && ok_poll && ok_fault && ok_leaks) {
        HalDisplayString("[M36_NET_PASS] nic=OK arp=OK icmp=OK dhcp=OK dns=OK udp=OK tcp=OK poll=OK fault=OK leaks=0\n");
        return TRUE;
    }

    HalDisplayString("[M36_NET_FAIL] ");
    if (!ok_nic)   HalDisplayString("nic ");
    if (!ok_arp)   HalDisplayString("arp ");
    if (!ok_icmp)  HalDisplayString("icmp ");
    if (!ok_dhcp)  HalDisplayString("dhcp ");
    if (!ok_dns)   HalDisplayString("dns ");
    if (!ok_udp)   HalDisplayString("udp ");
    if (!ok_tcp)   HalDisplayString("tcp ");
    if (!ok_poll)  HalDisplayString("poll ");
    if (!ok_fault) HalDisplayString("fault ");
    if (!ok_leaks) HalDisplayString("leaks ");
    HalDisplayString("\n");
    return FALSE;
}
