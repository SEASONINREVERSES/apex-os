# Paragon OS Milestone 36 Report (`0.4.7` Target — Network Driver Path & Application Sockets)

## 1. Summary
Milestone 36 implements and verifies the clean-room MIT Intel e1000 64-bit DMA ring engine, IPv4/ARP/ICMP/DHCPv4/DNS stack, and UDP/TCP application socket API (`public/include/apex_net_m36.h`, `net/tcpip/net_stack_m36.c`), kernel-mode self-test (`net/tcpip/m36_selftest.c`), native ASan+UBSan host test suite (`tools/host_m36test.c`), and QEMU serial log verifier (`tools/verify_qemu_log.sh --m36` & `--m36-self-test`). `VERSION` remains held at `0.4.1` so M30.1 release-bundle checks stay green.

## 2. Verification Matrix (`M36-T01`–`T10`)

| Test ID | Scope | Offline Verification Result |
| :--- | :--- | :--- |
| **M36-T01** | Intel e1000 64-bit DMA TX/RX rings, MTU bounds & link-down guard | **PASS** (`host_m36test` ASan+UBSan + kernel self-test `nic=OK`) |
| **M36-T02** | Ethernet II framing & RFC 826 ARP Request/Reply + cache learning | **PASS** (`host_m36test` ASan+UBSan + kernel self-test `arp=OK`) |
| **M36-T03** | IPv4 RFC 1071 checksum & ICMP Echo Request/Reply | **PASS** (`host_m36test` ASan+UBSan + kernel self-test `icmp=OK`) |
| **M36-T04** | DHCPv4 4-way lease exchange (`DISCOVER`/`OFFER`/`REQ`/`ACK` + XID guard) | **PASS** (`host_m36test` ASan+UBSan + kernel self-test `dhcp=OK`) |
| **M36-T05** | RFC 1035 DNS wire codec, compression pointers, cache & `NXDOMAIN` | **PASS** (`host_m36test` ASan+UBSan + kernel self-test `dns=OK`) |
| **M36-T06** | UDP datagram sockets (`Bind`, collision guard, `SendTo`, `RecvFrom`) | **PASS** (`host_m36test` ASan+UBSan + kernel self-test `udp=OK`) |
| **M36-T07** | TCP 3-way handshake (`Listen`/`Connect`/`Accept` -> `ESTABLISHED`) | **PASS** (`host_m36test` ASan+UBSan + kernel self-test `tcp=OK`) |
| **M36-T08** | Bidirectional TCP stream (`Send`/`Recv`) & graceful `FIN`/`CLOSE_WAIT` EOF | **PASS** (`host_m36test` ASan+UBSan + kernel self-test `tcp=OK`) |
| **M36-T09** | `NetSockPoll` readiness, corrupted checksum drop & TCP `RST` handling | **PASS** (`host_m36test` ASan+UBSan + kernel self-test `poll=OK fault=OK`) |
| **M36-T10** | Zero pool/page leaks, `< 4 KiB` stack frames & negative verifier (`6/6`) | **PASS** (`61/61` host checks, `0` leaked bytes; `6/6` negative mutations -> `220/220` total / `211/211` auto) |

## 3. Offline Build & Gate Evidence
- `host_m36test_asan` (`-Wall -Wextra -Werror -fsanitize=address,undefined`): **`61/61` PASS, `0` leaked bytes**.
- `-Wstack-usage=4096 -Werror` on `net/tcpip/net_stack_m36.c` and `net/tcpip/m36_selftest.c`: **PASS** (`0` warnings).
- `make host-check`: **PASS** (all 14 host test suites including `host_m36test`).
- `make ARCH=amd64 build/amd64/apex_krnl64.elf` (normal + `RELAY=1`) & `make ARCH=i386 build/apex_krnl.elf`: **PASS** (`0` warnings).
- `tools/verify_m31_reuse_controls.py` (`--self-test` + `--repo-root .`): **PASS** (`8/8` negative mutations rejected).
- `tools/verify_qemu_log.sh --m36-self-test`: **PASS** (`6/6` negative mutations rejected -> **`220/220`** total / **`211/211`** automatic on `main`).
- Live GitHub Actions CI run: pending push of M36 commit.
