/* ============================================================================
 * Paragon OS Milestone 67 — Modular M67 win32k/GDI/Shell Syscall Dispatcher
 * Dispatches SYSCALL64_M67_* (0x2060..0x206F) with strict user-buffer probing
 * via Arch64CopyFromUser / Arch64CopyToUser (zero Ring 0 FP/SSE, bounded stack).
 * ============================================================================ */
#include "arch/amd64/apex_arch64.h"
#include "apex_m67.h"

static uint32_t m67_cur_pid(void) {
    uint64_t cr3 = 0ULL;
    __asm__ __volatile__ ("movq %%cr3, %0" : "=r"(cr3));
    uint32_t pid = (uint32_t)((cr3 >> 12) & 0xFFFFFFFFULL);
    return (pid != 0U) ? pid : 1U;
}

NTSTATUS Sys64DispatchM67(uint64_t ordinal, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)a3;
    uint32_t pid = m67_cur_pid();
    switch (ordinal) {
        case SYSCALL64_M67_GDI_CREATE_OBJ: {
            if (a1 == 0ULL) return STATUS_ACCESS_VIOLATION;
            uint64_t h = 0ULL;
            NTSTATUS st = Gdi67CreateObject(pid, (uint32_t)a0, &h);
            if (!NT_SUCCESS(st)) return st;
            return Arch64CopyToUser(a1, &h, sizeof(h)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M67_GDI_DELETE_OBJ:
            return Gdi67DeleteObject(pid, a0);
        case SYSCALL64_M67_GDI_CREATE_DIB: {
            M67_DIB_CREATE_REQ req;
            if (a0 == 0ULL || !Arch64CopyFromUser(a0, &req, sizeof(req))) {
                return STATUS_ACCESS_VIOLATION;
            }
            uint64_t h = 0ULL;
            void *bits = NULL;
            uint32_t stride = 0U, bytes = 0U;
            NTSTATUS st = Gdi67CreateDibSection(pid, req.Width, req.Height, req.BitCount,
                                                &h, &bits, &stride, &bytes);
            if (!NT_SUCCESS(st)) return st;
            req.OutHandle = h;
            req.OutBitsPtr = (uint64_t)(uintptr_t)bits;
            req.OutStride = stride;
            req.OutSizeBytes = bytes;
            return Arch64CopyToUser(a0, &req, sizeof(req)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M67_GDI_FLUSH_BATCH: {
            uint32_t count = (uint32_t)a1;
            if (a0 == 0ULL || count == 0U || count > M67_GDI_BATCH_MAX_OPS) {
                return STATUS_INVALID_PARAMETER;
            }
            /* Bounded stack buffer (max 16 ops per chunk -> <= 640 bytes on stack) */
            M67_GDI_BATCH_OP chunk[16];
            uint32_t total_done = 0U;
            uint32_t offset = 0U;
            while (offset < count) {
                uint32_t n = count - offset;
                if (n > 16U) n = 16U;
                if (!Arch64CopyFromUser(a0 + (uint64_t)offset * sizeof(M67_GDI_BATCH_OP),
                                        chunk, (SIZE_T)n * sizeof(M67_GDI_BATCH_OP))) {
                    return STATUS_ACCESS_VIOLATION;
                }
                uint32_t exec_n = 0U;
                NTSTATUS st = Gdi67ExecuteBatch(pid, chunk, n, &exec_n);
                if (!NT_SUCCESS(st)) return st;
                total_done += exec_n;
                offset += n;
            }
            if (a2 != 0ULL && !Arch64CopyToUser(a2, &total_done, sizeof(total_done))) {
                return STATUS_ACCESS_VIOLATION;
            }
            return STATUS_SUCCESS;
        }
        case SYSCALL64_M67_USER_WORKAREA: {
            M67_RECT rc;
            if (a1 == 0ULL) return STATUS_ACCESS_VIOLATION;
            if (a0 != 0ULL) {
                /* Set work area */
                if (!Arch64CopyFromUser(a1, &rc, sizeof(rc))) return STATUS_ACCESS_VIOLATION;
                return User67SetWorkArea(&rc, (a2 != 0ULL) ? TRUE : FALSE);
            } else {
                /* Get work area */
                User67GetWorkArea(&rc);
                return Arch64CopyToUser(a1, &rc, sizeof(rc)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
        }
        case SYSCALL64_M67_USER_CREATE_WND: {
            M67_WND_CREATE_REQ req;
            if (a0 == 0ULL || !Arch64CopyFromUser(a0, &req, sizeof(req))) {
                return STATUS_ACCESS_VIOLATION;
            }
            req.Title[63] = '\0';
            uint64_t hwnd = 0ULL;
            NTSTATUS st = User67CreateWindow(pid, req.OwnerTid ? req.OwnerTid : 1U, &req, &hwnd);
            if (!NT_SUCCESS(st)) return st;
            req.OutHwnd = hwnd;
            return Arch64CopyToUser(a0, &req, sizeof(req)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M67_USER_DESTROY_WND:
            return User67DestroyWindow(pid, a0);
        case SYSCALL64_M67_USER_LAYERED: {
            M67_LAYERED_REQ req;
            if (a0 == 0ULL || !Arch64CopyFromUser(a0, &req, sizeof(req))) {
                return STATUS_ACCESS_VIOLATION;
            }
            if (a1 == 0ULL) {
                return User67SetLayeredAttributes(pid, req.Hwnd, req.ColorKey, req.Alpha, req.Flags);
            }
            return User67UpdateLayeredWindow(pid, &req, NULL, 0, 0);
        }
        case SYSCALL64_M67_USER_SHELL_HOOK:
            return (a1 != 0ULL) ? User67RegisterShellHookWindow(a0) : User67DeregisterShellHookWindow(a0);
        case SYSCALL64_M67_USER_ANCESTOR: {
            if (a2 == 0ULL) return STATUS_ACCESS_VIOLATION;
            uint64_t anc = User67GetAncestor(a0, (uint32_t)a1);
            return Arch64CopyToUser(a2, &anc, sizeof(anc)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M67_USER_THREAD_INPUT:
            return User67AttachThreadInput((uint32_t)a0, (uint32_t)a1, (a2 != 0ULL) ? TRUE : FALSE);
        case SYSCALL64_M67_USER_SEND_TIMEOUT: {
            M67_SEND_TIMEOUT_REQ req;
            if (a0 == 0ULL || !Arch64CopyFromUser(a0, &req, sizeof(req))) {
                return STATUS_ACCESS_VIOLATION;
            }
            uint64_t res = 0ULL;
            NTSTATUS st = User67SendMessageTimeout(req.Hwnd, req.Message, req.WParam, req.LParam,
                                                   req.TimeoutMs, &res);
            req.OutResult = res;
            (void)Arch64CopyToUser(a0, &req, sizeof(req));
            return st;
        }
        case SYSCALL64_M67_USER_THREAD_MSG: {
            M67_MSG msg;
            if (a1 == 0ULL) return STATUS_ACCESS_VIOLATION;
            if (a2 == 0ULL) {
                /* Post */
                if (!Arch64CopyFromUser(a1, &msg, sizeof(msg))) return STATUS_ACCESS_VIOLATION;
                return User67PostThreadMsg((uint32_t)a0, &msg);
            } else {
                /* Peek (a2==1 keep, a2==2 remove) */
                NTSTATUS st = User67PeekThreadMsg((uint32_t)a0, &msg, (a2 == 2ULL) ? TRUE : FALSE);
                if (!NT_SUCCESS(st)) return st;
                return Arch64CopyToUser(a1, &msg, sizeof(msg)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
            }
        }
        case SYSCALL64_M67_USER_MAX_RECT: {
            M67_RECT rc;
            if (a1 == 0ULL) return STATUS_ACCESS_VIOLATION;
            NTSTATUS st = User67ComputeMaximizedRect(a0, &rc);
            if (!NT_SUCCESS(st)) return st;
            return Arch64CopyToUser(a1, &rc, sizeof(rc)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        case SYSCALL64_M67_REG_NOTIFY: {
            char kpath[96];
            if (a1 == 0ULL || !Arch64CopyFromUser(a1, kpath, sizeof(kpath))) {
                return STATUS_ACCESS_VIOLATION;
            }
            kpath[95] = '\0';
            if (a0 == 0ULL) {
                return Cm67RegisterNotify(kpath, (uint32_t)a2);
            } else if (a0 == 1ULL) {
                (void)Cm67SignalKeyChange(kpath);
                return STATUS_SUCCESS;
            } else {
                return Cm67ConsumeNotify((uint32_t)a2) ? STATUS_SUCCESS : STATUS_TIMEOUT;
            }
        }
        case SYSCALL64_M67_QUERY_STATS: {
            M67_WIN32K_STATS st;
            if (a0 == 0ULL) return STATUS_ACCESS_VIOLATION;
            M67GetStats(&st);
            return Arch64CopyToUser(a0, &st, sizeof(st)) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION;
        }
        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}
