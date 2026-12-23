/* ============================================================================
 * Paragon OS Milestone 66 — Modular Network Syscall Dispatcher (sys_net.c)
 * Extracted from base/ntos/ke/amd64/arch64.c (SYSCALL64_NET_* 0x2000..0x200A).
 * ============================================================================ */
#include "arch/amd64/apex_arch64.h"
#include "apex_net_live.h"
#include "apex_ke.h"

NTSTATUS Sys64DispatchNet(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    switch (ordinal) {
        case SYSCALL64_NET_SOCKET: {
            uint32_t sock_id = 0U;
            NTSTATUS st = NetLiveSockCreate((uint32_t)a0, &sock_id);
            if (!NT_SUCCESS(st)) return st;
            if (a1 != 0ULL && !Arch64CopyToUser(a1, &sock_id, sizeof(sock_id))) {
                (void)NetLiveSockClose(sock_id);
                return STATUS_ACCESS_VIOLATION;
            }
            return STATUS_SUCCESS;
        }
        case SYSCALL64_NET_BIND:
            return NetLiveSockBind((uint32_t)a0, (uint16_t)a1);
        case SYSCALL64_NET_CONNECT:
            return NetLiveSockConnect((uint32_t)a0, (uint32_t)a1, (uint16_t)a2, (uint32_t)a3);
        case SYSCALL64_NET_SEND: {
            APEX_NET_IO_ARGS args;
            if (!Arch64CopyFromUser(a0, &args, sizeof(args))) return STATUS_ACCESS_VIOLATION;
            if (args.LenOrCap > 8192U) return STATUS_INVALID_PARAMETER;
            uint8_t *kbuf = NULL;
            if (args.LenOrCap > 0U) {
                kbuf = (uint8_t *)ExAllocatePoolWithTag(args.LenOrCap, 0x33354D4EU);
                if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
                if (!Arch64CopyFromUser(args.UserBuf, kbuf, args.LenOrCap)) {
                    ExFreePoolWithTag(kbuf, 0x33354D4EU);
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            uint32_t sent = 0U;
            NTSTATUS st = NetLiveSockSend(args.SockId, kbuf, args.LenOrCap, &sent);
            if (kbuf) ExFreePoolWithTag(kbuf, 0x33354D4EU);
            if (NT_SUCCESS(st) && args.OutLenPtr != 0ULL) {
                if (!Arch64CopyToUser(args.OutLenPtr, &sent, sizeof(sent))) return STATUS_ACCESS_VIOLATION;
            }
            return st;
        }
        case SYSCALL64_NET_RECV: {
            APEX_NET_IO_ARGS args;
            if (!Arch64CopyFromUser(a0, &args, sizeof(args))) return STATUS_ACCESS_VIOLATION;
            uint32_t cap = args.LenOrCap;
            if (cap == 0U) return STATUS_INVALID_PARAMETER;
            if (cap > APEX_SOCK_BUF_SIZE) cap = APEX_SOCK_BUF_SIZE;
            uint8_t *kbuf = (uint8_t *)ExAllocatePoolWithTag(cap, 0x33354D4EU);
            if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
            uint32_t got = 0U;
            NTSTATUS st = NetLiveSockRecv(args.SockId, kbuf, cap, args.FlagsOrTimeoutMs, &got);
            if (NT_SUCCESS(st)) {
                if (got > 0U && !Arch64CopyToUser(args.UserBuf, kbuf, got)) {
                    ExFreePoolWithTag(kbuf, 0x33354D4EU);
                    return STATUS_ACCESS_VIOLATION;
                }
                if (args.OutLenPtr != 0ULL && !Arch64CopyToUser(args.OutLenPtr, &got, sizeof(got))) {
                    ExFreePoolWithTag(kbuf, 0x33354D4EU);
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            ExFreePoolWithTag(kbuf, 0x33354D4EU);
            return st;
        }
        case SYSCALL64_NET_SENDTO: {
            APEX_NET_IO_ARGS args;
            if (!Arch64CopyFromUser(a0, &args, sizeof(args))) return STATUS_ACCESS_VIOLATION;
            if (args.LenOrCap > 1400U) return STATUS_INVALID_PARAMETER;
            uint8_t *kbuf = NULL;
            if (args.LenOrCap > 0U) {
                kbuf = (uint8_t *)ExAllocatePoolWithTag(args.LenOrCap, 0x33354D4EU);
                if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
                if (!Arch64CopyFromUser(args.UserBuf, kbuf, args.LenOrCap)) {
                    ExFreePoolWithTag(kbuf, 0x33354D4EU);
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            uint32_t sent = 0U;
            NTSTATUS st = NetLiveSockSendTo(args.SockId, args.DstIp, args.DstPort, kbuf, args.LenOrCap, &sent);
            if (kbuf) ExFreePoolWithTag(kbuf, 0x33354D4EU);
            if (NT_SUCCESS(st) && args.OutLenPtr != 0ULL) {
                if (!Arch64CopyToUser(args.OutLenPtr, &sent, sizeof(sent))) return STATUS_ACCESS_VIOLATION;
            }
            return st;
        }
        case SYSCALL64_NET_RECVFROM: {
            APEX_NET_IO_ARGS args;
            if (!Arch64CopyFromUser(a0, &args, sizeof(args))) return STATUS_ACCESS_VIOLATION;
            uint32_t cap = args.LenOrCap;
            if (cap == 0U) return STATUS_INVALID_PARAMETER;
            if (cap > APEX_UDP_DGRAM_MAX) cap = APEX_UDP_DGRAM_MAX;
            uint8_t *kbuf = (uint8_t *)ExAllocatePoolWithTag(cap, 0x33354D4EU);
            if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
            uint32_t got = 0U;
            APEX_NET_LIVE_PEER peer;
            peer.IpAddr = 0U; peer.Port = 0U; peer.Reserved = 0U;
            NTSTATUS st = NetLiveSockRecvFrom(args.SockId, kbuf, cap, args.FlagsOrTimeoutMs, &got, &peer);
            if (NT_SUCCESS(st)) {
                if (got > 0U && !Arch64CopyToUser(args.UserBuf, kbuf, got)) {
                    ExFreePoolWithTag(kbuf, 0x33354D4EU);
                    return STATUS_ACCESS_VIOLATION;
                }
                if (args.OutLenPtr != 0ULL && !Arch64CopyToUser(args.OutLenPtr, &got, sizeof(got))) {
                    ExFreePoolWithTag(kbuf, 0x33354D4EU);
                    return STATUS_ACCESS_VIOLATION;
                }
                if (args.OutPeerPtr != 0ULL && !Arch64CopyToUser(args.OutPeerPtr, &peer, sizeof(peer))) {
                    ExFreePoolWithTag(kbuf, 0x33354D4EU);
                    return STATUS_ACCESS_VIOLATION;
                }
            }
            ExFreePoolWithTag(kbuf, 0x33354D4EU);
            return st;
        }
        case SYSCALL64_NET_CLOSE:
            return NetLiveSockClose((uint32_t)a0);
        case SYSCALL64_NET_DNS_RESOLVE: {
            char khost[128];
            if (!Arch64CopyUserCstr(a0, khost, sizeof(khost))) return STATUS_ACCESS_VIOLATION;
            uint32_t ip = 0U;
            NTSTATUS st = NetLiveDnsResolve(khost, &ip, (uint32_t)(a2 ? a2 : 3000ULL));
            if (!NT_SUCCESS(st)) return st;
            if (a1 != 0ULL && !Arch64CopyToUser(a1, &ip, sizeof(ip))) return STATUS_ACCESS_VIOLATION;
            return STATUS_SUCCESS;
        }
        case SYSCALL64_NET_GET_INFO: {
            APEX_NET_LIVE_INFO info;
            NTSTATUS st = NetLiveGetInfo(&info);
            if (!NT_SUCCESS(st)) return st;
            if (a0 == 0ULL || a1 < sizeof(info)) return STATUS_BUFFER_TOO_SMALL;
            if (!Arch64CopyToUser(a0, &info, sizeof(info))) return STATUS_ACCESS_VIOLATION;
            return STATUS_SUCCESS;
        }
        case SYSCALL64_NET_RANDOM: {
            uint32_t rlen = (uint32_t)a1;
            if (rlen == 0U) return STATUS_SUCCESS;
            if (rlen > 4096U) return STATUS_INVALID_PARAMETER;
            uint8_t *kbuf = (uint8_t *)ExAllocatePoolWithTag(rlen, 0x33354D4EU);
            if (!kbuf) return STATUS_INSUFFICIENT_RESOURCES;
            NTSTATUS st = NetLiveGetRandomBytes(kbuf, rlen);
            if (NT_SUCCESS(st) && !Arch64CopyToUser(a0, kbuf, rlen)) {
                ExFreePoolWithTag(kbuf, 0x33354D4EU);
                return STATUS_ACCESS_VIOLATION;
            }
            ExFreePoolWithTag(kbuf, 0x33354D4EU);
            return st;
        }
        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}
