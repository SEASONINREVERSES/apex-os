/* ============================================================================
 * Paragon OS Milestone 66 — Modular M66 Executive Syscall Dispatcher (sys_m66.c)
 * Dispatches SYSCALL64_M66_* (0x2050..0x2056) for IOCP, Overlapped I/O,
 * CancelSynchronousIo, and RDTSC Executive Telemetry.
 * ============================================================================ */
#include "arch/amd64/apex_arch64.h"
#include "apex_m66.h"

NTSTATUS Sys64DispatchM66(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    switch (ordinal) {
        case SYSCALL64_M66_IOCP_CREATE: {
            M66_IOCP_CREATE_REQ req;
            if (a0 == 0ULL || !Arch64CopyFromUser(a0, &req, sizeof(req))) {
                return STATUS_ACCESS_VIOLATION;
            }
            NTSTATUS st = M66CreateOrAssociateIocp(&req);
            if (!NT_SUCCESS(st)) return st;
            return Arch64CopyToUser(a0, &req, sizeof(req)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M66_IOCP_POST: {
            M66_IOCP_POST_REQ req;
            if (a0 == 0ULL || !Arch64CopyFromUser(a0, &req, sizeof(req))) {
                return STATUS_ACCESS_VIOLATION;
            }
            return M66PostIocpPacket(req.PortHandle, req.CompletionKey,
                                     req.OverlappedPtr, req.BytesTransferred,
                                     (uint64_t)req.Flags);
        }
        case SYSCALL64_M66_IOCP_POST_FILE: {
            return M66PostForFileHandle(a0, a1, (uint32_t)a2, a3);
        }
        case SYSCALL64_M66_IOCP_DEQUEUE: {
            M66_IOCP_DEQUEUE_REQ req;
            if (a0 == 0ULL || !Arch64CopyFromUser(a0, &req, sizeof(req))) {
                return STATUS_ACCESS_VIOLATION;
            }
            if (req.MaxCount == 0U || req.EntriesUserPtr == 0ULL) {
                return STATUS_INVALID_PARAMETER;
            }
            uint32_t cap = (req.MaxCount > 16U) ? 16U : req.MaxCount;
            M66_IOCP_PACKET kpkts[16];
            uint32_t got = 0U;
            NTSTATUS st = M66DequeueIocpPackets(req.PortHandle, req.WorkerTid, kpkts, cap, &got);
            if (!NT_SUCCESS(st)) return st;
            if (got > 0U && !Arch64CopyToUser(req.EntriesUserPtr, kpkts, (SIZE_T)got * sizeof(M66_IOCP_PACKET))) {
                return STATUS_ACCESS_VIOLATION;
            }
            req.OutCount = got;
            return Arch64CopyToUser(a0, &req, sizeof(req)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M66_IOCP_CLOSE:
            return M66CloseIocp(a0);
        case SYSCALL64_M66_CANCEL_SYNC_IO:
            return M66CancelSynchronousIo((uint32_t)a0);
        case SYSCALL64_M66_QUERY_EXEC_STATS: {
            M66_EXEC_STATS st;
            if (a0 == 0ULL) return STATUS_INVALID_PARAMETER;
            M66GetExecStats(&st);
            return Arch64CopyToUser(a0, &st, sizeof(st)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}
