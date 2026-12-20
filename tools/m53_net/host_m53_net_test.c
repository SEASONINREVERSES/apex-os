/* ============================================================================
 * Apex OS Milestone 53 — Host Unit Tests (DHCPv4 Option 50/54/55, DNS CNAME,
 * CSPRNG Entropy Distribution, and 0 Pool Leaks)
 * ============================================================================ */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "apex_types.h"
#include "apex_mm.h"
#include "apex_net_m36.h"
#include "apex_net_live.h"

/* Host pool allocator with leak tracking */
static size_t g_AllocBytes = 0;
static size_t g_AllocCount = 0;

void *ExAllocatePoolWithTag(SIZE_T size, ULONG tag) {
    (void)tag;
    size_t *p = (size_t *)calloc(1, size + sizeof(size_t));
    if (!p) return NULL;
    p[0] = (size_t)size;
    g_AllocBytes += (size_t)size;
    g_AllocCount++;
    return (void *)(p + 1);
}

void ExFreePoolWithTag(void *ptr, ULONG tag) {
    (void)tag;
    if (!ptr) return;
    size_t *p = ((size_t *)ptr) - 1;
    g_AllocBytes -= p[0];
    g_AllocCount--;
    free(p);
}

static void assert_true(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "[HOST M53 NET TEST] FAIL: %s\n", msg);
        exit(1);
    }
}

static int find_dhcp_opt(const uint8_t *pkt, uint16_t len, uint8_t opt_code,
                         const uint8_t **out_val, uint8_t *out_len) {
    uint16_t pos = 240U;
    while (pos < len) {
        uint8_t code = pkt[pos++];
        if (code == 255U) break;
        if (code == 0U) continue;
        if (pos >= len) break;
        uint8_t olen = pkt[pos++];
        if (pos + olen > len) break;
        if (code == opt_code) {
            if (out_val) *out_val = pkt + pos;
            if (out_len) *out_len = olen;
            return 1;
        }
        pos = (uint16_t)(pos + olen);
    }
    return 0;
}

int main(void) {
    static const uint8_t mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };

    /* 1. Test RFC 2131 DHCPv4 DISCOVER & REQUEST builder + Option 50/54/55 */
    uint8_t disc[320], req[320];
    uint16_t dlen = 0U, rlen = 0U;
    uint32_t xid = 0x53A1B2C3U;
    assert_true(NT_SUCCESS(NetLiveBuildDhcpClientMsg(1U, xid, mac, 0U, 0U, disc, sizeof(disc), &dlen)),
                "DHCP DISCOVER build");
    assert_true(dlen == 300U, "DHCP DISCOVER padded to 300 bytes");
    assert_true(disc[0] == 1U && disc[10] == 0x80U, "DHCP DISCOVER BOOTREQUEST + broadcast flag");

    const uint8_t *optv = NULL;
    uint8_t optl = 0U;
    assert_true(find_dhcp_opt(disc, dlen, 53U, &optv, &optl) && optl == 1U && optv[0] == 1U,
                "DISCOVER Option 53 == 1");
    assert_true(find_dhcp_opt(disc, dlen, 55U, &optv, &optl) && optl == 3U &&
                optv[0] == 1U && optv[1] == 3U && optv[2] == 6U,
                "DISCOVER Option 55 requests subnet/router/dns");

    uint32_t offer_ip = APEX_IPV4(10, 0, 2, 15);
    uint32_t srv_ip   = APEX_IPV4(10, 0, 2, 2);
    assert_true(NT_SUCCESS(NetLiveBuildDhcpClientMsg(3U, xid, mac, offer_ip, srv_ip, req, sizeof(req), &rlen)),
                "DHCP REQUEST build");
    assert_true(find_dhcp_opt(req, rlen, 53U, &optv, &optl) && optl == 1U && optv[0] == 3U,
                "REQUEST Option 53 == 3");
    assert_true(find_dhcp_opt(req, rlen, 50U, &optv, &optl) && optl == 4U &&
                optv[0] == 10U && optv[1] == 0U && optv[2] == 2U && optv[3] == 15U,
                "REQUEST Option 50 == 10.0.2.15");
    assert_true(find_dhcp_opt(req, rlen, 54U, &optv, &optl) && optl == 4U &&
                optv[0] == 10U && optv[1] == 0U && optv[2] == 2U && optv[3] == 2U,
                "REQUEST Option 54 == 10.0.2.2");

    /* 2. Test full 4-way DHCPv4 state transition via NetDhcpProcessReply */
    APEX_NET_STACK *st = (APEX_NET_STACK *)calloc(1, sizeof(APEX_NET_STACK));
    assert_true(st != NULL, "alloc stack");
    NetStackInit(st, mac, 0U, 0U, 0U, NULL, NULL);
    st->DhcpXid   = xid;
    st->DhcpState = APEX_DHCP_SELECTING;

    uint8_t offer[320], ack[320];
    uint16_t olen = 0U, alen = 0U;
    assert_true(NT_SUCCESS(NetDhcpBuildMsg(2U, xid, mac, offer_ip, srv_ip,
                                           APEX_IPV4(255,255,255,0), srv_ip, APEX_IPV4(10,0,2,3),
                                           86400U, offer, sizeof(offer), &olen)),
                "DHCP OFFER fixture");
    assert_true(NT_SUCCESS(NetDhcpProcessReply(st, offer, olen)), "Process OFFER");
    assert_true(st->DhcpState == APEX_DHCP_REQUESTING && st->DhcpOfferedIp == offer_ip,
                "DHCP state -> REQUESTING");

    assert_true(NT_SUCCESS(NetDhcpBuildMsg(5U, xid, mac, offer_ip, srv_ip,
                                           APEX_IPV4(255,255,255,0), srv_ip, APEX_IPV4(10,0,2,3),
                                           86400U, ack, sizeof(ack), &alen)),
                "DHCP ACK fixture");
    assert_true(NT_SUCCESS(NetDhcpProcessReply(st, ack, alen)), "Process ACK");
    assert_true(st->DhcpState == APEX_DHCP_BOUND &&
                st->IpAddr == offer_ip &&
                st->GatewayIp == srv_ip &&
                st->DnsServerIp == APEX_IPV4(10, 0, 2, 3),
                "DHCP state -> BOUND with IP/GW/DNS");

    /* 3. Test RFC 1035 DNS parsing with CNAME record before A record */
    uint8_t dns_resp[256];
    uint16_t qlen = 0U;
    assert_true(NT_SUCCESS(NetDnsBuildQuery("www.apex.test", 0xBEEFU, dns_resp, sizeof(dns_resp), &qlen)),
                "DNS query build");
    /* Turn into response with ANCOUNT = 2 (1 CNAME + 1 A record) */
    dns_resp[2] = 0x81U; dns_resp[3] = 0x80U;
    dns_resp[6] = 0x00U; dns_resp[7] = 0x02U;
    uint16_t p = qlen;
    /* Answer 1: CNAME (type=5, class=1, ttl=60, rdlen=2 -> compression pointer) */
    dns_resp[p++] = 0xC0U; dns_resp[p++] = 0x0CU;
    dns_resp[p++] = 0x00U; dns_resp[p++] = 0x05U;
    dns_resp[p++] = 0x00U; dns_resp[p++] = 0x01U;
    dns_resp[p++] = 0x00U; dns_resp[p++] = 0x00U; dns_resp[p++] = 0x00U; dns_resp[p++] = 60U;
    dns_resp[p++] = 0x00U; dns_resp[p++] = 0x02U;
    dns_resp[p++] = 0xC0U; dns_resp[p++] = 0x0CU;
    /* Answer 2: A (type=1, class=1, ttl=120, rdlen=4 -> 93.184.216.34) */
    dns_resp[p++] = 0xC0U; dns_resp[p++] = 0x0CU;
    dns_resp[p++] = 0x00U; dns_resp[p++] = 0x01U;
    dns_resp[p++] = 0x00U; dns_resp[p++] = 0x01U;
    dns_resp[p++] = 0x00U; dns_resp[p++] = 0x00U; dns_resp[p++] = 0x00U; dns_resp[p++] = 120U;
    dns_resp[p++] = 0x00U; dns_resp[p++] = 0x04U;
    dns_resp[p++] = 93U; dns_resp[p++] = 184U; dns_resp[p++] = 216U; dns_resp[p++] = 34U;

    uint32_t resolved = 0U;
    assert_true(NT_SUCCESS(NetDnsParseResponse(st, dns_resp, p, "www.apex.test", 0xBEEFU, &resolved)),
                "DNS CNAME+A parse");
    assert_true(resolved == APEX_IPV4(93, 184, 216, 34), "DNS resolved 93.184.216.34");
    uint32_t cached = 0U;
    assert_true(NetDnsCacheLookup(st, "www.apex.test", &cached) && cached == resolved,
                "DNS cache hit");

    /* 4. Test early CSPRNG entropy pool non-repetition */
    uint8_t r1[64], r2[64];
    memset(r1, 0, sizeof(r1));
    memset(r2, 0, sizeof(r2));
    assert_true(NT_SUCCESS(NetLiveGetRandomBytes(r1, sizeof(r1))), "CSPRNG draw 1");
    assert_true(NT_SUCCESS(NetLiveGetRandomBytes(r2, sizeof(r2))), "CSPRNG draw 2");
    assert_true(memcmp(r1, r2, sizeof(r1)) != 0, "CSPRNG draws differ");

    free(st);
    assert_true(g_AllocBytes == 0 && g_AllocCount == 0, "zero pool leaks");

    printf("[HOST M53 NET TEST] PASS (DHCPv4 Opt 50/54/55 4-way, DNS CNAME+A parse/cache, CSPRNG non-repeat, 0 pool leaks)\n");
    return 0;
}
