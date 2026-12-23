# Milestone 53 — Live Internet Connectivity & Ring 3 WinSock2 (`m53-live-internet`)

## Objective
Promote Paragon OS's existing RTL8139 PCI DMA driver (`net/ndis/ndis.c`) and TCP/IPv4 stack (`net/tcpip/net_stack_m36.c`) from an isolated self-test harness into a persistent live kernel networking service accessible to Ring 3 Win32 PE32+ applications via `WS2_32.DLL` and `IPHLPAPI.DLL`, verified end-to-end over QEMU `-netdev user` (SLIRP) with real DHCPv4, ARP, UDP DNS, UDP datagrams, and TCP HTTP traffic.

## Components
1. **Persistent Live Kernel Network Service (`net/tcpip/net_live.c`, `public/include/apex_net_live.h`)**
   - Bridges a persistent `APEX_NET_STACK` instance onto `NdisTransmitRawFrame` / `NdisPollReceiveFrame` (RTL8139 PCI `0x10EC:0x8139`).
   - **DHCPv4 4-way client (`NetLiveDhcpAcquire`)**: Broadcasts DHCP DISCOVER, parses OFFER, sends DHCP REQUEST (Option 50 Requested IP + Option 54 Server Identifier), processes ACK, and applies IPv4 address, netmask, gateway, and DNS server to both `APEX_NET_STACK` and `NdisGetPrimaryAdapter()`.
   - **RFC 1035 DNS Resolver (`NetLiveDnsResolve`)**: Queries `DnsServerIp` over UDP port 53 with pointer-compressed name & CNAME skipping so standard SLIRP and internet DNS responses resolve cleanly into IPv4 A records.
   - **Active-Pumping Socket Operations**: Blocking/timed `NetLiveSockConnect`, `NetLiveSockSend`, `NetLiveSockRecv`, `NetLiveSockSendTo`, `NetLiveSockRecvFrom`, `NetLiveSockClose`, and `NetLiveGetInfo` with automatic gateway ARP resolution for off-subnet destinations.
   - **Early CSPRNG Entropy Pool (`NetLiveGetRandomBytes`)**: Mixes `RDTSC`, `RDRAND` (when supported by CPUID), PIT tick count, and NIC MAC/packet counters for TCP ISNs, DNS TxIDs, ephemeral ports, and Ring 3 crypto seeding (`SYSCALL64_NET_RANDOM`).
2. **Kernel Syscall Surface (`SYSCALL64_NET_*`, `0x2000..0x200A`)**
   - `SYSCALL64_NET_SOCKET` (`0x2000`), `SYSCALL64_NET_CONNECT` (`0x2001`), `SYSCALL64_NET_SEND` (`0x2002`), `SYSCALL64_NET_RECV` (`0x2003`), `SYSCALL64_NET_SENDTO` (`0x2004`), `SYSCALL64_NET_RECVFROM` (`0x2005`), `SYSCALL64_NET_CLOSE` (`0x2006`), `SYSCALL64_NET_DNS_RESOLVE` (`0x2007`), `SYSCALL64_NET_GET_INFO` (`0x2008`), `SYSCALL64_NET_BIND` (`0x2009`), `SYSCALL64_NET_RANDOM` (`0x200A`).
   - Strict `Mm64IsUserRangeValid` + `APEX_TRY` user-buffer validation on every syscall.
3. **Ring 3 Win32 Networking DLLs**
   - `base/subsys/ws2_32_pe64.c` -> `WS2_32.DLL`: `WSAStartup`, `WSACleanup`, `WSAGetLastError`, `WSASetLastError`, `socket`, `closesocket`, `bind`, `connect`, `send`, `recv`, `sendto`, `recvfrom`, `shutdown`, `setsockopt`, `getsockopt`, `ioctlsocket`, `select`, `gethostbyname`, `getaddrinfo`, `freeaddrinfo`, `gethostname`, `htons`, `ntohs`, `htonl`, `ntohl`, `inet_addr`, `inet_ntoa`, `WSAAsyncSelect`.
   - `base/subsys/iphlpapi_pe64.c` -> `IPHLPAPI.DLL`: `GetAdaptersInfo`, `GetNetworkParams`, `GetBestInterface`.
4. **Diagnostic Shell Commands (`base/ntos/init/main64.c`)**
   - `net-dhcp`, `net-info`, `net-dns <host>`.
5. **Qualification & CI Gates (`.github/workflows/m53-live-internet.yml`)**
   - `tools/m53_net/host_m53_net_test.c`: Host unit tests for DHCPv4 Option 50/54 4-way handshake, RFC 1035 compressed/CNAME DNS parsing, CSPRNG non-repetition, and TCP stream delivery (0 pool leaks).
   - `tools/m53_net/m53_winsock_test.c` (`M53NET.EXE`): Ring 3 PE32+ app audited by `tools/apex_deps.py` and executed in live QEMU (`-netdev user,id=net0 -device rtl8139,netdev=net0`) via `tools/m53_net/run_m53_qual.py`, verifying live DHCPv4 lease acquisition, `IPHLPAPI.DLL!GetNetworkParams`, TCP HTTP GET against a host server via `10.0.2.2`, UDP echo round-trip via `10.0.2.2`, and `WS2_32.DLL` cleanup with zero kernel panics or leaks.
