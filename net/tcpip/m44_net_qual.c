/* ============================================================================
 * Apex OS Milestone 44-08 — Emulated Network Qualification (AMD64)
 * MIT-licensed qualification harness bridging APEX_NET_STACK (M36 TCP/IPv4
 * socket stack) directly onto the real PCI DMA Realtek RTL8139 driver
 * (net/ndis/ndis.c, PCI 0x10EC:0x8139).
 *
 * NOTE: APEX_E1000_NIC inside net_stack_m36.c is used solely as a software
 * descriptor queue callback facade whose WireTx transmits via
 * NdisTransmitRawFrame() and whose RX queue is fed from NdisPollReceiveFrame().
 * No Intel e1000 PCI/MMIO hardware driver is exercised here.
 *
 * Serial command: m44-net-qual
 * ============================================================================ */

#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_drv.h"
#include "apex_net.h"
#include "apex_net_m36.h"
#include "arch/amd64/apex_arch64.h"
#include "apex_m44_qual.h"

#define M44_NET_TAG          0x4E34344DU /* 'M44N' */
#define M44_RTL8139_VENDOR   0x10ECU
#define M44_RTL8139_DEVICE   0x8139U

#define M44_LOCAL_IP         APEX_IPV4(10, 0, 2, 15)
#define M44_NETMASK          APEX_IPV4(255, 255, 255, 0)
#define M44_PEER_IP          APEX_IPV4(10, 0, 2, 2)
#define M44_UNREACH_IP       APEX_IPV4(10, 0, 2, 99)

#define M44_ICMP_ID          0x4408U
#define M44_UDP_LOCAL_PORT   40044U
#define M44_UDP_PEER_PORT    9044U
#define M44_TCP_LOCAL_PORT   40045U
#define M44_TCP_PEER_PORT    8044U
#define M44_TCP_RST_LPORT    40046U
#define M44_TCP_RST_PPORT    8045U
#define M44_UDP_WRAP_LPORT   40047U
#define M44_UDP_WRAP_PPORT   9045U
#define M44_UDP_WRAP_LEN     500U
#define M44_UDP_WRAP_FRAMES  18U

#define M44_RTL_REG_CAPR     0x38U
#define M44_RTL_REG_CBR      0x3AU
#define M44_RTL_REG_RCR      0x44U
#define M44_RTL_RCR_EXPECTED 0x0000000FU
#define M44_RTL_RX_RING_SIZE 8192U
/* 14 (Eth) + 20 (IPv4) + 8 (UDP) + 500 (payload) + 4 (FCS) = 546 B;
 * aligned RTL8139 RX ring entry = (4-byte header + 546 + 3) & ~3 = 552 B. */
#define M44_RTL_WRAP_RAW_LEN 546U
#define M44_RTL_WRAP_STRIDE  552U

/* Ticks assume 200 Hz PIT in post-init release/diag mode. */
#define M44_ARP_TIMEOUT      600ULL
#define M44_ARP_RETRY_STEP   100ULL
#define M44_IO_TIMEOUT       400ULL
#define M44_UNREACH_WAIT     120ULL
#define M44_UNREACH_RETRY    50ULL
#define M44_FIN_DRAIN_TICKS  24ULL

typedef struct _M44_NET_WIRE_CTX {
    uint32_t TxOk;
    uint32_t TxErr;
    uint32_t RxPolled;
    uint32_t RxInjected;
    uint32_t RxDrop;
} M44_NET_WIRE_CTX;

static inline uint16_t m44_inw(uint16_t port) {
    uint16_t val;
    __asm__ __volatile__ ("inw %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline uint32_t m44_inl(uint16_t port) {
    uint32_t val;
    __asm__ __volatile__ ("inl %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static uint64_t m44_now_ticks(void) {
    return (uint64_t)KeGetPcr64()->TickCount;
}

static void m44_wait_step(void) {
    uint64_t rflags = 0ULL;
    __asm__ __volatile__ ("pushfq; popq %0" : "=r"(rflags));
    if ((rflags & 0x200ULL) != 0ULL) {
        __asm__ __volatile__ ("hlt");
    } else {
        __asm__ __volatile__ ("pause");
    }
}

static void m44_put_hex_nibble(uint8_t n) {
    static const char k_hex[] = "0123456789ABCDEF";
    Hal64PutChar(k_hex[n & 0x0FU]);
}

static void m44_put_hex8(uint8_t v) {
    m44_put_hex_nibble((uint8_t)(v >> 4));
    m44_put_hex_nibble(v);
}

static void m44_put_hex16(uint16_t v) {
    m44_put_hex8((uint8_t)(v >> 8));
    m44_put_hex8((uint8_t)(v & 0xFFU));
}

static void m44_put_hex32(uint32_t v) {
    m44_put_hex16((uint16_t)(v >> 16));
    m44_put_hex16((uint16_t)(v & 0xFFFFU));
}

static void m44_put_mac(const uint8_t mac[6]) {
    static const char k_lhex[] = "0123456789abcdef";
    for (uint32_t i = 0U; i < 6U; ++i) {
        if (i > 0U) Hal64PutChar(':');
        Hal64PutChar(k_lhex[(mac[i] >> 4) & 0x0FU]);
        Hal64PutChar(k_lhex[mac[i] & 0x0FU]);
    }
}

static BOOLEAN m44_mem_eq(const void *a, const void *b, uint32_t n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (uint32_t i = 0U; i < n; ++i) {
        if (pa[i] != pb[i]) return FALSE;
    }
    return TRUE;
}

static void m44_rtl_wire_tx(void *wire_ctx, const uint8_t *frame, uint16_t len) {
    M44_NET_WIRE_CTX *wctx = (M44_NET_WIRE_CTX *)wire_ctx;
    __asm__ __volatile__ ("" ::: "memory");
    NTSTATUS rc = NdisTransmitRawFrame(frame, len);
    if (wctx) {
        if (NT_SUCCESS(rc)) wctx->TxOk++;
        else wctx->TxErr++;
    }
}

static void m44_pump_rtl_rx(APEX_NET_STACK *st, M44_NET_WIRE_CTX *wctx, uint8_t *rx_buf) {
    for (uint32_t i = 0U; i < 16U; ++i) {
        uint16_t n = NdisPollReceiveFrame(rx_buf, APEX_ETH_FRAME_MAX);
        __asm__ __volatile__ ("" ::: "memory");
        if (n == 0U) break;
        wctx->RxPolled++;
        NTSTATUS irc = E1000InjectRxFrame(&st->Nic, rx_buf, n);
        if (!NT_SUCCESS(irc)) {
            (void)NetStackPollRx(st);
            irc = E1000InjectRxFrame(&st->Nic, rx_buf, n);
        }
        if (NT_SUCCESS(irc)) wctx->RxInjected++;
        else wctx->RxDrop++;
    }
    (void)NetStackPollRx(st);
}

BOOLEAN M44RunNetQual(void) {
    APEX_POOL_STATS pool_before;
    ExQueryPoolStats(&pool_before);
    uint64_t pages_before = Mm64GetActivePages();

    (void)PciEnumerateBus();
    const PCI_DEVICE_INFO *pci_nic = PciFindDeviceById(M44_RTL8139_VENDOR, M44_RTL8139_DEVICE);
    PNDIS_ADAPTER_INFO nic = NdisGetPrimaryAdapter();

    if (!pci_nic || !nic || !nic->HardwarePresent || nic->IoBase == 0U) {
        APEX_POOL_STATS pool_after;
        ExQueryPoolStats(&pool_after);
        uint64_t pages_after = Mm64GetActivePages();
        BOOLEAN clean = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                        (pages_after == pages_before);
        Hal64Puts("[M44_NET_QUAL_DONE] status=NO_DEVICE hw_present=0 driver=rtl8139 leaks=");
        Hal64PrintDec(clean ? 0ULL : 1ULL);
        Hal64Puts("\n");
        return FALSE;
    }

    Hal64Puts("[M44_NET_QUAL_DEV] driver=rtl8139.sys vendor=0x");
    m44_put_hex16(pci_nic->VendorId);
    Hal64Puts(" device=0x");
    m44_put_hex16(pci_nic->DeviceId);
    Hal64Puts(" bus=");   Hal64PrintDec(pci_nic->Bus);
    Hal64Puts(" dev=");   Hal64PrintDec(pci_nic->Device);
    Hal64Puts(" fn=");    Hal64PrintDec(pci_nic->Function);
    Hal64Puts(" irq=");   Hal64PrintDec(pci_nic->IrqLine);
    Hal64Puts(" io=0x");  m44_put_hex16(nic->IoBase);
    Hal64Puts(" mac=");   m44_put_mac(nic->MacAddress);
    Hal64Puts(" ip=10.0.2.15 gw=10.0.2.2\n");

    APEX_NET_STACK *st = (APEX_NET_STACK *)ExAllocatePoolWithTag(sizeof(APEX_NET_STACK), M44_NET_TAG);
    uint8_t *rx_buf = (uint8_t *)ExAllocatePoolWithTag(APEX_ETH_FRAME_MAX, M44_NET_TAG);
    uint8_t *wrap_buf = (uint8_t *)ExAllocatePoolWithTag(1536U, M44_NET_TAG);
    if (!st || !rx_buf || !wrap_buf) {
        if (st) ExFreePoolWithTag(st, M44_NET_TAG);
        if (rx_buf) ExFreePoolWithTag(rx_buf, M44_NET_TAG);
        if (wrap_buf) ExFreePoolWithTag(wrap_buf, M44_NET_TAG);
        Hal64Puts("[M44_NET_QUAL_DONE] status=FAIL hw_present=1 reason=pool_alloc leaks=0\n");
        return FALSE;
    }

    /* Discard any stale frames queued before the qualification session starts. */
    for (uint32_t d = 0U; d < 32U; ++d) {
        if (NdisPollReceiveFrame(rx_buf, APEX_ETH_FRAME_MAX) == 0U) break;
    }

    ULONG ndis_tx_before = nic->TxPackets;
    ULONG ndis_rx_before = nic->RxPackets;
    M44_NET_WIRE_CTX wctx = { 0U, 0U, 0U, 0U, 0U };
    NetStackInit(st, nic->MacAddress, M44_LOCAL_IP, M44_NETMASK, M44_PEER_IP, m44_rtl_wire_tx, &wctx);

    BOOLEAN ok_arp = FALSE;
    BOOLEAN ok_icmp = FALSE;
    BOOLEAN ok_udp = FALSE;
    BOOLEAN ok_tcp = FALSE;
    BOOLEAN ok_rst = FALSE;
    BOOLEAN ok_unreach = FALSE;
    BOOLEAN ok_recovery = FALSE;
    BOOLEAN ok_rxwrap = FALSE;

    /* 1. ARP resolution for 10.0.2.2 (up to 3 requests in case socket connects just after boot). */
    {
        uint8_t gw_mac[6] = { 0, 0, 0, 0, 0, 0 };
        uint64_t t0 = m44_now_ticks();
        uint64_t next_tx = t0;
        uint32_t sent = 0U;
        while ((m44_now_ticks() - t0) < M44_ARP_TIMEOUT) {
            uint64_t now = m44_now_ticks();
            if (sent < 3U && now >= next_tx) {
                (void)NetSendArpRequest(st, M44_PEER_IP);
                sent++;
                next_tx = now + M44_ARP_RETRY_STEP;
            }
            m44_pump_rtl_rx(st, &wctx, rx_buf);
            if (NetArpLookup(st, M44_PEER_IP, gw_mac)) {
                ok_arp = TRUE;
                break;
            }
            m44_wait_step();
        }
        uint64_t dt = m44_now_ticks() - t0;
        Hal64Puts("[M44_NET_QUAL_ARP] target=10.0.2.2 probes=");
        Hal64PrintDec(sent);
        Hal64Puts(" mac=");
        m44_put_mac(gw_mac);
        Hal64Puts(" ticks=");
        Hal64PrintDec(dt);
        Hal64Puts(ok_arp ? " status=OK\n" : " status=FAIL\n");
    }

    /* 2. ICMP Echo Request/Reply to 10.0.2.2 */
    if (ok_arp) {
        static const uint8_t k_ping_payload[] = "APEX_M44_PING_OK";
        uint64_t t0 = m44_now_ticks();
        (void)NetSendIcmpEcho(st, M44_PEER_IP, M44_ICMP_ID, 1U, k_ping_payload, 16U);
        while ((m44_now_ticks() - t0) < M44_IO_TIMEOUT) {
            m44_pump_rtl_rx(st, &wctx, rx_buf);
            if (st->PingRepliesRecv >= 1U &&
                st->LastPingReplyId == M44_ICMP_ID &&
                st->LastPingReplySeq == 1U) {
                ok_icmp = TRUE;
                break;
            }
            m44_wait_step();
        }
        uint64_t dt = m44_now_ticks() - t0;
        Hal64Puts("[M44_NET_QUAL_ICMP] target=10.0.2.2 id=0x4408 seq=1 replies=");
        Hal64PrintDec(st->PingRepliesRecv);
        Hal64Puts(" ticks=");
        Hal64PrintDec(dt);
        Hal64Puts(ok_icmp ? " status=OK\n" : " status=FAIL\n");
    }

    /* 3. UDP bidirectional exchange (40044 -> 10.0.2.2:9044) */
    if (ok_arp) {
        static const uint8_t k_udp_req[] = "APEX_M44_UDP_REQ_01";
        static const uint8_t k_udp_ack[] = "APEX_M44_UDP_ACK_01";
        uint32_t udp_sk = 0U;
        uint16_t rlen = 0U;
        uint32_t src_ip = 0U;
        uint16_t src_port = 0U;
        BOOLEAN match = FALSE;
        uint8_t rbuf[64];
        uint64_t t0 = m44_now_ticks();
        if (NT_SUCCESS(NetSockCreate(st, APEX_SOCK_DGRAM, &udp_sk)) &&
            NT_SUCCESS(NetSockBind(st, udp_sk, M44_LOCAL_IP, M44_UDP_LOCAL_PORT)) &&
            NT_SUCCESS(NetSockSendTo(st, udp_sk, M44_PEER_IP, M44_UDP_PEER_PORT, k_udp_req, 19U))) {
            while ((m44_now_ticks() - t0) < M44_IO_TIMEOUT) {
                m44_pump_rtl_rx(st, &wctx, rx_buf);
                NTSTATUS rrc = NetSockRecvFrom(st, udp_sk, rbuf, (uint16_t)sizeof(rbuf),
                                               &rlen, &src_ip, &src_port);
                if (rrc == STATUS_SUCCESS) {
                    if (src_ip == M44_PEER_IP && src_port == M44_UDP_PEER_PORT &&
                        rlen == 19U && m44_mem_eq(rbuf, k_udp_ack, 19U)) {
                        match = TRUE;
                        ok_udp = TRUE;
                    }
                    break;
                }
                m44_wait_step();
            }
            (void)NetSockClose(st, udp_sk);
        }
        uint64_t dt = m44_now_ticks() - t0;
        Hal64Puts("[M44_NET_QUAL_UDP] local=40044 peer=10.0.2.2:9044 tx_bytes=19 rx_bytes=");
        Hal64PrintDec(rlen);
        Hal64Puts(" payload_match=");
        Hal64PrintDec(match ? 1ULL : 0ULL);
        Hal64Puts(" ticks=");
        Hal64PrintDec(dt);
        Hal64Puts(ok_udp ? " status=OK\n" : " status=FAIL\n");
    }

    /* 4. TCP 3-way handshake, payload exchange, and clean FIN (40045 -> 10.0.2.2:8044) */
    if (ok_arp) {
        static const uint8_t k_tcp_req[] = "APEX_M44_TCP_REQ_01";
        static const uint8_t k_tcp_ack[] = "APEX_M44_TCP_ACK_01";
        uint32_t tcp_sk = 0U;
        uint16_t sent_bytes = 0U;
        uint16_t total_rx = 0U;
        BOOLEAN established = FALSE;
        BOOLEAN match = FALSE;
        uint8_t rbuf[64];
        uint64_t t0 = m44_now_ticks();
        if (NT_SUCCESS(NetSockCreate(st, APEX_SOCK_STREAM, &tcp_sk)) &&
            NT_SUCCESS(NetSockBind(st, tcp_sk, M44_LOCAL_IP, M44_TCP_LOCAL_PORT)) &&
            NT_SUCCESS(NetSockConnect(st, tcp_sk, M44_PEER_IP, M44_TCP_PEER_PORT))) {
            while ((m44_now_ticks() - t0) < M44_IO_TIMEOUT) {
                m44_pump_rtl_rx(st, &wctx, rx_buf);
                if (st->Sockets[tcp_sk].TcpState == APEX_TCP_ESTABLISHED) {
                    established = TRUE;
                    break;
                }
                if (st->Sockets[tcp_sk].ResetError) break;
                m44_wait_step();
            }
            if (established &&
                NT_SUCCESS(NetSockSend(st, tcp_sk, k_tcp_req, 19U, &sent_bytes)) &&
                sent_bytes == 19U) {
                uint64_t tr = m44_now_ticks();
                while ((m44_now_ticks() - tr) < M44_IO_TIMEOUT && total_rx < 19U) {
                    m44_pump_rtl_rx(st, &wctx, rx_buf);
                    uint16_t chunk = 0U;
                    NTSTATUS rrc = NetSockRecv(st, tcp_sk, rbuf + total_rx,
                                               (uint16_t)(sizeof(rbuf) - total_rx), &chunk);
                    if (rrc == STATUS_SUCCESS) {
                        if (chunk == 0U) break;
                        total_rx = (uint16_t)(total_rx + chunk);
                    } else if (rrc == STATUS_CONNECTION_RESET) {
                        break;
                    }
                    m44_wait_step();
                }
                if (total_rx == 19U && m44_mem_eq(rbuf, k_tcp_ack, 19U)) {
                    match = TRUE;
                    ok_tcp = TRUE;
                }
            }
            (void)NetSockClose(st, tcp_sk);
            uint64_t tf = m44_now_ticks();
            while ((m44_now_ticks() - tf) < M44_FIN_DRAIN_TICKS) {
                m44_pump_rtl_rx(st, &wctx, rx_buf);
                m44_wait_step();
            }
        }
        uint64_t dt = m44_now_ticks() - t0;
        Hal64Puts("[M44_NET_QUAL_TCP] local=40045 peer=10.0.2.2:8044 established=");
        Hal64PrintDec(established ? 1ULL : 0ULL);
        Hal64Puts(" tx_bytes=");
        Hal64PrintDec(sent_bytes);
        Hal64Puts(" rx_bytes=");
        Hal64PrintDec(total_rx);
        Hal64Puts(" payload_match=");
        Hal64PrintDec(match ? 1ULL : 0ULL);
        Hal64Puts(" ticks=");
        Hal64PrintDec(dt);
        Hal64Puts(ok_tcp ? " status=OK\n" : " status=FAIL\n");
    }

    /* 5. Negative control: TCP closed port expecting peer RST (40046 -> 10.0.2.2:8045) */
    if (ok_arp) {
        uint32_t rst_sk = 0U;
        NTSTATUS observed_rc = STATUS_MORE_ENTRIES;
        uint16_t observed_revents = 0U;
        uint8_t dummy[16];
        uint16_t got = 0U;
        uint64_t t0 = m44_now_ticks();
        if (NT_SUCCESS(NetSockCreate(st, APEX_SOCK_STREAM, &rst_sk)) &&
            NT_SUCCESS(NetSockBind(st, rst_sk, M44_LOCAL_IP, M44_TCP_RST_LPORT)) &&
            NT_SUCCESS(NetSockConnect(st, rst_sk, M44_PEER_IP, M44_TCP_RST_PPORT))) {
            while ((m44_now_ticks() - t0) < M44_IO_TIMEOUT) {
                m44_pump_rtl_rx(st, &wctx, rx_buf);
                APEX_POLLFD pfd = { rst_sk, APEX_POLLIN | APEX_POLLOUT, 0U };
                (void)NetSockPoll(st, &pfd, 1U);
                observed_rc = NetSockRecv(st, rst_sk, dummy, (uint16_t)sizeof(dummy), &got);
                if (observed_rc == STATUS_CONNECTION_RESET && (pfd.Revents & APEX_POLLERR) != 0U) {
                    observed_revents = pfd.Revents;
                    ok_rst = TRUE;
                    break;
                }
                m44_wait_step();
            }
            (void)NetSockClose(st, rst_sk);
        }
        uint64_t dt = m44_now_ticks() - t0;
        Hal64Puts("[M44_NET_QUAL_TCP_RST] local=40046 peer=10.0.2.2:8045 rc=0x");
        m44_put_hex32((uint32_t)observed_rc);
        Hal64Puts(" revents=0x");
        m44_put_hex16(observed_revents);
        Hal64Puts(" ticks=");
        Hal64PrintDec(dt);
        Hal64Puts(ok_rst ? " status=OK\n" : " status=FAIL\n");
    }

    /* 6. Negative control: Unreachable endpoint 10.0.2.99 (bounded timeout, zero hang)
     *    followed by recovery ICMP Echo seq=2 to 10.0.2.2. */
    if (ok_arp) {
        static const uint8_t k_unreach_payload[] = "APEX_M44_UNREACH";
        static const uint8_t k_recover_payload[] = "APEX_M44_RECOVER";
        uint8_t tmp_mac[6] = { 0, 0, 0, 0, 0, 0 };
        uint32_t replies_before = st->PingRepliesRecv;
        BOOLEAN unexpected_arp = FALSE;
        BOOLEAN retry_sent = FALSE;
        uint64_t t0 = m44_now_ticks();
        (void)NetSendArpRequest(st, M44_UNREACH_IP);
        (void)NetSendIcmpEcho(st, M44_UNREACH_IP, M44_ICMP_ID, 99U, k_unreach_payload, 16U);
        while ((m44_now_ticks() - t0) < M44_UNREACH_WAIT) {
            if (!retry_sent && (m44_now_ticks() - t0) >= M44_UNREACH_RETRY) {
                (void)NetSendArpRequest(st, M44_UNREACH_IP);
                retry_sent = TRUE;
            }
            m44_pump_rtl_rx(st, &wctx, rx_buf);
            if (NetArpLookup(st, M44_UNREACH_IP, tmp_mac)) {
                unexpected_arp = TRUE;
                break;
            }
            m44_wait_step();
        }
        uint64_t dt_unreach = m44_now_ticks() - t0;
        BOOLEAN no_unreach_reply = (st->PingRepliesRecv == replies_before);
        ok_unreach = (!unexpected_arp && no_unreach_reply && dt_unreach >= M44_UNREACH_WAIT);

        uint64_t tr = m44_now_ticks();
        (void)NetSendIcmpEcho(st, M44_PEER_IP, M44_ICMP_ID, 2U, k_recover_payload, 16U);
        while ((m44_now_ticks() - tr) < M44_IO_TIMEOUT) {
            m44_pump_rtl_rx(st, &wctx, rx_buf);
            if (st->PingRepliesRecv == replies_before + 1U &&
                st->LastPingReplyId == M44_ICMP_ID &&
                st->LastPingReplySeq == 2U) {
                ok_recovery = TRUE;
                break;
            }
            m44_wait_step();
        }
        uint64_t dt_rec = m44_now_ticks() - tr;
        Hal64Puts("[M44_NET_QUAL_UNREACH] target=10.0.2.99 arp_probes=2 icmp_probes=1 resolved=");
        Hal64PrintDec(unexpected_arp ? 1ULL : 0ULL);
        Hal64Puts(" unreach_replies=");
        Hal64PrintDec(no_unreach_reply ? 0ULL : 1ULL);
        Hal64Puts(" wait_ticks=");
        Hal64PrintDec(dt_unreach);
        Hal64Puts(" recovery_icmp=");
        Hal64Puts(ok_recovery ? "OK" : "FAIL");
        Hal64Puts(" recovery_ticks=");
        Hal64PrintDec(dt_rec);
        Hal64Puts(ok_unreach ? " status=OK\n" : " status=FAIL\n");
    }

    /* 7. RTL8139 8 KiB receive-ring boundary-crossing regression:
     *    18 sequential ordinary valid 500-byte UDP frames (40047 -> 10.0.2.2:9045;
     *    18 * 552 = 9,936 B > 8,192 B). Verifies RCR WRAP=0 (0x0000000F), byte-exact
     *    transformed replies across the 8,192-byte wrap boundary, modulo-8,192 CAPR
     *    and CBR pointer advancement, and clean delivery of subsequent post-wrap frames. */
    if (ok_arp && ok_recovery) {
        uint8_t *tx_pay  = wrap_buf;
        uint8_t *exp_pay = wrap_buf + 512U;
        uint8_t *rbuf    = wrap_buf + 1024U;
        uint32_t rcr     = m44_inl((uint16_t)(nic->IoBase + M44_RTL_REG_RCR));
        uint32_t wrap_sk = 0U;
        uint32_t frames_ok = 0U;
        uint32_t wraps = 0U;
        uint32_t wrap_idx = 0U;
        uint16_t wrap_start = 0U;
        uint16_t wrap_end = 0U;
        uint16_t wrap_capr = 0U;
        uint16_t wrap_cbr = 0U;
        uint32_t post_wrap_ok = 0U;
        BOOLEAN ptr_ok = TRUE;
        uint64_t t0 = m44_now_ticks();

        if (NT_SUCCESS(NetSockCreate(st, APEX_SOCK_DGRAM, &wrap_sk)) &&
            NT_SUCCESS(NetSockBind(st, wrap_sk, M44_LOCAL_IP, M44_UDP_WRAP_LPORT))) {
            for (uint32_t seq = 0U; seq < M44_UDP_WRAP_FRAMES; ++seq) {
                tx_pay[0] = (uint8_t)'M';
                tx_pay[1] = (uint8_t)'4';
                tx_pay[2] = (uint8_t)'4';
                tx_pay[3] = (uint8_t)'W';
                tx_pay[4] = (uint8_t)seq;
                tx_pay[5] = (uint8_t)(seq ^ 0xA5U);
                exp_pay[0] = (uint8_t)'M';
                exp_pay[1] = (uint8_t)'4';
                exp_pay[2] = (uint8_t)'4';
                exp_pay[3] = (uint8_t)'R';
                exp_pay[4] = tx_pay[4];
                exp_pay[5] = tx_pay[5];
                for (uint32_t i = 6U; i < M44_UDP_WRAP_LEN; ++i) {
                    uint8_t b = (uint8_t)(((seq * 37U) + (i * 13U) + 0x29U) & 0xFFU);
                    tx_pay[i]  = b;
                    exp_pay[i] = (uint8_t)(b ^ 0x3CU);
                }

                uint16_t capr_before = m44_inw((uint16_t)(nic->IoBase + M44_RTL_REG_CAPR));
                uint16_t off_before  = (uint16_t)(capr_before + 16U);
                if (!NT_SUCCESS(NetSockSendTo(st, wrap_sk, M44_PEER_IP, M44_UDP_WRAP_PPORT,
                                              tx_pay, M44_UDP_WRAP_LEN))) {
                    break;
                }

                BOOLEAN got_ok = FALSE;
                uint64_t tf = m44_now_ticks();
                while ((m44_now_ticks() - tf) < M44_IO_TIMEOUT) {
                    m44_pump_rtl_rx(st, &wctx, rx_buf);
                    uint16_t rlen = 0U;
                    uint32_t src_ip = 0U;
                    uint16_t src_port = 0U;
                    NTSTATUS rrc = NetSockRecvFrom(st, wrap_sk, rbuf, 512U,
                                                   &rlen, &src_ip, &src_port);
                    if (rrc == STATUS_SUCCESS) {
                        if (src_ip == M44_PEER_IP && src_port == M44_UDP_WRAP_PPORT &&
                            rlen == M44_UDP_WRAP_LEN && m44_mem_eq(rbuf, exp_pay, M44_UDP_WRAP_LEN)) {
                            got_ok = TRUE;
                        }
                        break;
                    }
                    m44_wait_step();
                }
                if (!got_ok) break;

                uint16_t capr_after = m44_inw((uint16_t)(nic->IoBase + M44_RTL_REG_CAPR));
                uint16_t cbr_after  = m44_inw((uint16_t)(nic->IoBase + M44_RTL_REG_CBR));
                uint16_t off_after  = (uint16_t)(capr_after + 16U);
                uint16_t exp_after  = (uint16_t)(((uint32_t)off_before + M44_RTL_WRAP_STRIDE) %
                                                 M44_RTL_RX_RING_SIZE);
                if (off_before >= M44_RTL_RX_RING_SIZE || off_after != exp_after ||
                    cbr_after != off_after) {
                    ptr_ok = FALSE;
                    break;
                }

                if ((uint32_t)off_before + 4U + M44_RTL_WRAP_RAW_LEN > M44_RTL_RX_RING_SIZE &&
                    off_after < off_before) {
                    if (wraps == 0U) {
                        wrap_idx   = seq;
                        wrap_start = off_before;
                        wrap_end   = off_after;
                        wrap_capr  = capr_after;
                        wrap_cbr   = cbr_after;
                    }
                    wraps++;
                } else if (wraps >= 1U) {
                    post_wrap_ok++;
                }
                frames_ok++;
            }
            (void)NetSockClose(st, wrap_sk);
        }

        uint64_t dt = m44_now_ticks() - t0;
        ok_rxwrap = (rcr == M44_RTL_RCR_EXPECTED && frames_ok == M44_UDP_WRAP_FRAMES &&
                     ptr_ok && wraps >= 1U && post_wrap_ok >= 1U);
        Hal64Puts("[M44_NET_QUAL_RXWRAP] rcr=0x"); m44_put_hex32(rcr);
        Hal64Puts(" ring=8192 frames=");           Hal64PrintDec(frames_ok);
        Hal64Puts("/18 payload_bytes=500 stride=552 ptr_ok=");
        Hal64PrintDec(ptr_ok ? 1ULL : 0ULL);
        Hal64Puts(" wraps=");                      Hal64PrintDec(wraps);
        Hal64Puts(" wrap_idx=");                   Hal64PrintDec(wrap_idx);
        Hal64Puts(" start_off=");                  Hal64PrintDec(wrap_start);
        Hal64Puts(" end_off=");                    Hal64PrintDec(wrap_end);
        Hal64Puts(" capr_after=0x");               m44_put_hex16(wrap_capr);
        Hal64Puts(" cbr_after=");                  Hal64PrintDec(wrap_cbr);
        Hal64Puts(" post_wrap_ok=");               Hal64PrintDec(post_wrap_ok);
        Hal64Puts(" ticks=");                      Hal64PrintDec(dt);
        Hal64Puts(ok_rxwrap ? " status=OK\n" : " status=FAIL\n");
    }

    uint64_t stack_tx = st->Nic.TxFrames;
    uint64_t stack_rx = st->Nic.RxFrames;
    uint32_t bad_csum = st->BadChecksumDrops;
    uint32_t bad_frame = st->BadFrameDrops;
    ULONG ndis_tx_delta = nic->TxPackets - ndis_tx_before;
    ULONG ndis_rx_delta = nic->RxPackets - ndis_rx_before;

    ExFreePoolWithTag(wrap_buf, M44_NET_TAG);
    ExFreePoolWithTag(rx_buf, M44_NET_TAG);
    ExFreePoolWithTag(st, M44_NET_TAG);

    APEX_POOL_STATS pool_after;
    ExQueryPoolStats(&pool_after);
    uint64_t pages_after = Mm64GetActivePages();
    BOOLEAN ok_leaks = (pool_after.AllocatedBytes == pool_before.AllocatedBytes) &&
                       (pages_after == pages_before);
    BOOLEAN ok_clean_io = (bad_csum == 0U && bad_frame == 0U && wctx.TxErr == 0U && wctx.RxDrop == 0U);
    BOOLEAN all_ok = ok_arp && ok_icmp && ok_udp && ok_tcp && ok_rst &&
                     ok_unreach && ok_recovery && ok_rxwrap && ok_leaks && ok_clean_io;

    Hal64Puts("[M44_NET_QUAL_STATS] ndis_tx="); Hal64PrintDec(ndis_tx_delta);
    Hal64Puts(" ndis_rx=");   Hal64PrintDec(ndis_rx_delta);
    Hal64Puts(" wire_tx=");   Hal64PrintDec(wctx.TxOk);
    Hal64Puts(" wire_rx=");   Hal64PrintDec(wctx.RxPolled);
    Hal64Puts(" stack_tx=");  Hal64PrintDec(stack_tx);
    Hal64Puts(" stack_rx=");  Hal64PrintDec(stack_rx);
    Hal64Puts(" bad_csum=");  Hal64PrintDec(bad_csum);
    Hal64Puts(" bad_frame="); Hal64PrintDec(bad_frame);
    Hal64Puts(" tx_err=");    Hal64PrintDec(wctx.TxErr);
    Hal64Puts(" rx_drop=");   Hal64PrintDec(wctx.RxDrop);
    Hal64Puts("\n");

    Hal64Puts("[M44_NET_QUAL_DONE] status=");
    Hal64Puts(all_ok ? "PASS" : "FAIL");
    Hal64Puts(" hw_present=1 arp=");      Hal64Puts(ok_arp ? "OK" : "FAIL");
    Hal64Puts(" icmp=");                  Hal64Puts(ok_icmp ? "OK" : "FAIL");
    Hal64Puts(" udp=");                   Hal64Puts(ok_udp ? "OK" : "FAIL");
    Hal64Puts(" tcp=");                   Hal64Puts(ok_tcp ? "OK" : "FAIL");
    Hal64Puts(" tcp_rst=");               Hal64Puts(ok_rst ? "OK" : "FAIL");
    Hal64Puts(" unreach=");               Hal64Puts(ok_unreach ? "OK" : "FAIL");
    Hal64Puts(" recovery=");              Hal64Puts(ok_recovery ? "OK" : "FAIL");
    Hal64Puts(" rxwrap=");                Hal64Puts(ok_rxwrap ? "OK" : "FAIL");
    Hal64Puts(" leaks=");                 Hal64PrintDec(ok_leaks ? 0ULL : 1ULL);
    Hal64Puts("\n");
    return all_ok;
}
