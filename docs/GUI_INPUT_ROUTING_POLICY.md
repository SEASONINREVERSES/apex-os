# Paragon OS External GUI Input & Window Routing Policy (Milestone 23, `v0.3.0`)

This document defines the bounded routing, focus, z-order, occlusion-clipping, and failure semantics for interactive external Ring 3 Win64 GUI applications on **Paragon OS (`amd64`)**, extending `docs/GUI_AND_QMP_POLICY.md` while keeping the pure Ring 3 message-pump contract (**zero `KeUserModeCallback`**).

## 1. Architectural Boundaries

- **Pure Ring 3 dispatch:** `GetMessageW` / `PeekMessageW` dequeue messages from the per-process kernel queue (`SYSCALL64_USER_PEEK_MSG`), `TranslateMessage` synthesizes `WM_CHAR` from `WM_KEYDOWN`, and `DispatchMessageW` calls the Ring 3 `WndProc` directly. The kernel never upcalls into Ring 3.
- **Bounded capacity:** Maximum `16` concurrent windows (`APEX64_MAX_GUI_WNDS`), `32` solid brushes (`APEX64_MAX_GUI_BRUSHES`), `16` DCs (`APEX64_MAX_GUI_DCS`), `64` queued window messages per process (`APEX64_GUI_MSG_CAP`), `32` PS/2 keyboard IRQ events (`PS2_KEY_Q_CAP`), and `64` PS/2 mouse IRQ events (`PS2_MOUSE_Q_CAP`).
- **Explicit non-goals for Milestone 23:** No widget/control toolkit (deferred to M26), no DIB/bitmap surfaces (deferred to M26), no unrestricted window count, no multi-process cross-window drag/capture protocol, and no `KeUserModeCallback`.

## 2. PS/2 Input Driver Semantics (`drivers/input/ps2_input.c`)

- **Interrupt wiring:** `IRQ1` (vector `33`) -> `Ps2HandleKeyboardIrq()`; `IRQ12` (vector `44`, with master PIC cascade `IRQ2` unmasked) -> `Ps2HandleMouseIrq()`. Both send proper EOI (`0xA0` + `0x20` for `IRQ12`).
- **Strict status & packet validation:** `Ps2HandleMouseIrq()` checks i8042 status bits `(st & 0x21) == 0x21` (output buffer full + auxiliary port). Byte 0 requires sync bit `0x08`. Packets with X/Y overflow bits (`0xC0`) are dropped cleanly without corrupting cursor state. Signed deltas honor byte 0 sign bits (`0x10`, `0x20`) and clamp cursor position to `[0, ScreenWidth - 1] x [0, ScreenHeight - 1]`.
- **Coalescing mouse ring buffer:** Complete packets push `{X, Y, Buttons, Changed}` into the bounded 64-entry ring buffer. Consecutive pure-move packets (`Changed == 0`) coalesce in place at the tail so sustained pointer movement cannot overflow the queue or drop button press/release edges (`Changed != 0`).
- **Deterministic origin reset:** `Ps2ResetMousePosition(x, y)` resets cursor coordinates, clears `MouseButtons` and packet cycle state, and flushes pending mouse events. It is invoked before `extm23` so QMP relative-delta injection starts from known origin `(400, 300)` without affecting M20/M21 cursor placement.

## 3. Hit-Testing, Z-Order & Focus Semantics

- **Outer-rect hit-testing (`Win32kHitTest`):** Evaluates all in-use visible windows against `[X, X + W) x [Y, Y + H)` (drop shadows at `+5, +5` are **not** hit-tested). Ties/overlaps resolve strictly to the window with the highest `ZOrder`.
- **Regions:** `HIT_CLOSE_BTN` (`[X+W-22 .. X+W-4] x [Y+4 .. Y+22]`), `HIT_TITLEBAR` (`y <= Y+24`), `HIT_CLIENT` (remaining interior of outer rect), or `HIT_NONE` (outside all windows).
- **Drain order:** During `SYSCALL64_USER_PEEK_MSG` and `SYSCALL64_USER_WAIT_EVENT`, PS/2 mouse events are drained **before** PS/2 keyboard events under an interrupt-save critical section, ensuring click-to-focus resolves before subsequent keystrokes.
- **Overlapping & obscured windows:** Clicking inside an overlap region delivers events **only** to the topmost window covering `(mx, my)`. Obscured lower-z-order windows receive zero messages from that click.
- **Click-to-focus & raise:** A left or right mouse button press (`WM_LBUTTONDOWN` / `WM_RBUTTONDOWN`) on an unfocused visible window belonging to the current process:
  1. Raises the clicked window to topmost (`Win32kBringToFront`).
  2. Updates per-process `g_GuiFocusHwnd64[pidx]` and `win32k` active highlight (`g_ActiveHwnd`).
  3. Enqueues `WM_KILLFOCUS` (`0x0008`, `wParam = new_hwnd`) to the previous focus owner (if still valid) and `WM_SETFOCUS` (`0x0007`, `wParam = old_hwnd`) to the newly focused window.
  4. Re-composites desktop chrome (`Win32kCompositeDesktop`) and marks all visible windows `NeedsPaint = TRUE` so client contents repaint cleanly in bottom-to-top z-order.
- **Client coordinates & button flags:** Mouse messages delivered to `HIT_CLIENT` encode client-relative `(mx - client_x0, my - client_y0)` as `lParam = ((uint16_t)cy << 16) | (uint16_t)cx`, preserve **event-time** screen coordinates in `MSG.pt`, and encode `MK_LBUTTON` (`0x0001`), `MK_RBUTTON` (`0x0002`), and `MK_MBUTTON` (`0x0004`) in `wParam`.
- **Close button (`[X]`):** Left-button press in `HIT_CLOSE_BTN` enqueues `WM_CLOSE` (`0x0010`) to the topmost hit window rather than `WM_LBUTTONDOWN`. `DefWindowProcW` calls `DestroyWindow(hwnd)` on `WM_CLOSE`.
- **Empty desktop click (`HIT_NONE`):** Delivers zero click or move messages to any external window and leaves existing window focus unchanged.
- **Keyboard routing:** `WM_KEYDOWN` (and Ring 3 `TranslateMessage` -> `WM_CHAR`) routes **strictly** to `g_GuiFocusHwnd64[pidx]`. If no window is focused (`0`), key events are drained and discarded rather than misrouted.
- **Painter's order & occlusion clipping:** Synthetic `WM_PAINT` is emitted in ascending `ZOrder` (bottom-to-top). In addition, `SYSCALL64_USER_BEGIN_PAINT` background erase, `SYSCALL64_GDI_FILL_RECT`, and `SYSCALL64_GDI_TEXT_OUT` clip pixels against all higher-`ZOrder` windows (`Win32kFillRectClipped` / `Win32kDrawTextClipped`) so a background window repainting never draws over a foreground window.

## 4. Destroyed-Window & Failure Semantics

- **Synchronous `WM_DESTROY` & kernel teardown:** `DestroyWindow(hwnd)` dispatches `WM_DESTROY` in Ring 3, clears the local `USER32.DLL` slot, and invokes `SYSCALL64_USER_DESTROY_WND`.
- **Stale message purge:** `SYSCALL64_USER_DESTROY_WND` compacts `g_GuiMsgQ64[pidx]` in place to remove all queued messages targeting the destroyed `hwnd`. `SYSCALL64_USER_PEEK_MSG` also discards any stale message whose `hwnd` is no longer live.
- **Deterministic focus transfer on close:** If the destroyed window held focus, focus transfers immediately to the remaining visible window owned by the same process with the highest `ZOrder` (updating active chrome and queueing `WM_SETFOCUS`), or to `0` if none remain. Remaining visible windows are marked `NeedsPaint = TRUE` after desktop re-composite.
- **Invalid/stale handle rejection:**
  - `DestroyWindow(stale_hwnd)` -> returns `0` (`FALSE`), `LastError = 1400` (`ERROR_INVALID_WINDOW_HANDLE`).
  - `PostMessageW(stale_hwnd, ...)` -> kernel returns `STATUS_INVALID_HANDLE`; wrapper returns `0` (`FALSE`), `LastError = 1400`.
  - `SetFocus(stale_hwnd)` -> kernel returns `STATUS_INVALID_HANDLE`; wrapper returns `NULL`, `LastError = 1400`. (`SetFocus(NULL)` explicitly clears focus to `0` and returns the previous focus `HWND`.)
  - `GetFocus()` / `GetActiveWindow()` -> returns `NULL` when no window is focused.
  - `WindowFromPoint(pt)` -> returns `NULL` outside all owned visible windows, or the topmost owned visible `HWND` covering `pt`.

## 5. Minimal `USER32.DLL` Addition & Verification Oracle

- **Added syscall:** `SYSCALL64_USER_FOCUS_OP` (`0x1016`, sub-ops `0=GetFocus`, `1=SetFocus`, `2=WindowFromPoint`).
- **Added exports (`+4`, `USER32.DLL`: `27` -> `31`):** `GetFocus`, `SetFocus`, `GetActiveWindow`, `WindowFromPoint`.
- **External verification binary:** `apps/ext_compat/ext_m23.c` -> `\APEX\EXTM23.EXE` (two overlapping windows `WndA` and `WndB`).
- **Independent QMP & log oracle:** `tools/run_m23_qmp.py` (relative PS/2 `input-send-event` chunked to `<= 60 px` per packet + `send-key`, exact PPM P6 RGB/z-order/occlusion/teardown checks across `6` screendumps, negative self-test) and `tools/verify_qemu_log.sh --m23` / `--m23-self-test`.
