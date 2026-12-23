# Paragon OS Milestone 36: Network Driver Path & Application Sockets Design (`0.4.7`)

## 1. Scope & ReactOS/lwIP Candidate Audit
Milestone 36 delivers the clean-room MIT 64-bit DMA NIC ring engine, IPv4/ARP/ICMP/DHCPv4/DNS protocol stack, and BSD/Winsock-style UDP/TCP application socket layer (`public/include/apex_net_m36.h`, `net/tcpip/net_stack_m36.c`).
- **`ros-e1000` & `ros-rtl8139` (`GPL-2.0-or-later`):** Audited at ReactOS pin `9425bc517909906e8299c99653e2558c618a48bd` and recorded as `VERIFIED` / `reference` in `third_party/UPSTREAM_MANIFEST.json`. Native 64-bit DMA descriptor addresses (`uint64_t BufferAddr`) are implemented clean-room under MIT without GPL contamination.
- **`ros-lwip` (`BSD-3-Clause` + ReactOS `rosip` glue):** Audited and recorded as `VERIFIED` / `reference`. Ownership, timer/TTL, and pool-allocated frame buffer semantics are implemented clean-room with strictly `< 4 KiB` stack frames (`-Wstack-usage=4096 -Werror`) for the 16 KiB AMD64 kernel stack.

## 2. 7-Row Network & Socket Contract Matrix

| Contract Area | Interface / Entrypoints | Deterministic Behavior & Invariants | Fault & Boundary Guarantees |
| :--- | :--- | :--- | :--- |
| **1. Intel e1000 64-bit DMA Ring** | `E1000Init`, `E1000SetLink`, `E1000Transmit`, `E1000InjectRxFrame`, `E1000PollRx` | 8-entry TX/RX rings with native 64-bit `BufferAddr`, `EOP|IFCS|RS` and `DD|EOP` status flags, link state tracking | Rejects undersize (`<14 B`), oversize (`>1518 B`), and link-down TX (`STATUS_DEVICE_NOT_READY`) |
| **2. Ethernet II & RFC 826 ARP** | `NetArpInsert`, `NetArpLookup`, `NetSendArpRequest`, `NetStackPollRx` | Ethernet II (`0x0806` / `0x0800`), 16-entry TTL ARP cache, automatic ARP Reply generation & passive sender learning | Drops truncated ARP frames (`BadFrameDrops`) |
| **3. IPv4 & ICMP Echo (`ping`)** | `NetChecksum16`, `NetSendIcmpEcho` | RFC 1071 header checksum verification, automatic ICMP Echo Reply (`type=0`) to Echo Request (`type=8`) | Drops corrupted IPv4/ICMP checksums (`BadChecksumDrops`) |
| **4. DHCPv4 Lease State Machine** | `NetDhcpStart`, `NetDhcpBuildMsg`, `NetDhcpProcessReply` | RFC 2131 4-way (`INIT -> SELECTING -> REQUESTING -> BOUND`), magic cookie `99.130.83.99`, options `53/1/3/6/51/54` | Rejects mismatched `xid` or malformed options with `STATUS_DATA_ERROR` |
| **5. RFC 1035 DNS Codec & Cache** | `NetDnsBuildQuery`, `NetDnsBuildResponse`, `NetDnsParseResponse`, `NetDnsCacheLookup` | Wire label encoding, compression pointer (`0xC0xx`) parsing, A-record extraction, case-insensitive 16-entry cache | Maps non-zero `RCODE` (e.g. `NXDOMAIN=3`) to `STATUS_OBJECT_NAME_NOT_FOUND` |
| **6. UDP & TCP Sockets** | `NetSockCreate`, `Bind`, `SendTo`, `RecvFrom`, `Listen`, `Connect`, `Accept`, `Send`, `Recv`, `Close` | Ephemeral ports (`49152+`), RFC 768/793 pseudo-header checksums, full TCP 3-way handshake, bidirectional stream, `FIN`/`CLOSE_WAIT` EOF | Port collision returns `STATUS_ADDRESS_ALREADY_EXISTS`; empty non-blocking recv returns `STATUS_MORE_ENTRIES` |
| **7. Multiplexed Poll & RST Faults** | `NetSockPoll`, `NetSockSendRst` | `APEX_POLLIN`, `APEX_POLLOUT`, `APEX_POLLERR`, `APEX_POLLHUP` readiness across UDP/TCP/listen sockets | `RST` transitions to `CLOSED`, sets `POLLERR|POLLHUP`, returns `STATUS_CONNECTION_RESET`; `0` leaked bytes |
