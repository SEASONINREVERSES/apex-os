# Auberon-OS External Ring 3 GUI & QMP Verification Policy (Milestone 20)

This policy defines the bounded `amd64` Ring 3 Win32 GUI subsystem (`USER32.DLL`, `GDI32.DLL`), Shadow SSDT64 contract, resource teardown accounting, and headless QMP verification harness introduced in **v0.2.37**.

## Ring 3 Message Pump Contract (No `KeUserModeCallback`)
- `USER32.DLL` (ImageBase `0x188000000`, `27` exports) stores window class registrations (`16` slots) and `HWND -> WNDPROC` bindings (`16` slots) in private per-process `.bss` pages.
- `CreateWindowExW` dispatches `WM_CREATE` synchronously in Ring 3 after kernel window allocation.
- `GetMessageW` / `PeekMessageW` pull queued window/input messages via `SYSCALL64_USER_PEEK_MSG` (`0x100A`), sleeping via atomic `cli` / check / `sti; hlt` (`SYSCALL64_USER_WAIT_EVENT`, `0x1014`) when idle.
- `DispatchMessageW` and `SendMessageW` invoke `WndProc` directly in Ring 3. No kernel-to-user `KeUserModeCallback` re-entrancy exists.
- `DestroyWindow` dispatches `WM_DESTROY` synchronously in Ring 3 before freeing the kernel window (`0x1007`) and re-compositing the desktop.

## Shadow SSDT64 & Tracked GDI Bounds
- Preserves legacy `0x1000..0x1005` (`GUIAPP.EXE`) untouched.
- Adds `0x1006..0x1015` with `ProbeForRead`/`ProbeForWrite` under kernel SEH (`APEX_TRY`/`APEX_EXCEPT`) on every user-pointer operand.
- Capacity limits: `16` Ring 3 windows, `32` dynamic solid brushes (`0x6000..0x601F`), `16` active window DCs (`0x6100..0x610F`), `32` queued messages per process, plus `6` stock brush pseudo-handles (`0x6F00..0x6F05`).
- `GDI32.DLL` (ImageBase `0x18A000000`, `12` exports) is stateless and translates Win32 `COLORREF` (`0x00BBGGRR`) to framebuffer `XRGB8888` (`0xFFRRGGBB`).
- All `FillRect`, `PatBlt`, `Rectangle`, and `TextOutW`/`TextOutA` calls clip strictly to the owning window's client rectangle (`x+6, y+27, w-12, h-33`).
- `Ps2HandleKeyboardIrq` pushes Set 1 make scancodes (ignoring auxiliary mouse status bit `0x20`) into a `32`-entry FIFO drained as `WM_KEYDOWN` by `SYSCALL64_USER_PEEK_MSG`.

## Leak Detection & Teardown
- On process exit, `Ps64RunNativePeImageEx` snapshots active window, brush, and DC counts **before** emergency cleanup so real leaks in Ring 3 binaries are accurately reported via `Win32k64QueryLastProcessLeaks`.
- Child process termination (`cur_p > 0`) cleans only child-owned handles, preserving parent GUI windows for Milestone 21.
- Double-deletion of dynamic GDI brushes returns `STATUS_INVALID_HANDLE` (`FALSE` in `DeleteObject`); deleting stock objects is a valid no-op (`TRUE`).

## Serial-Synced Headless QMP Harness
- `tools/run_m20_qmp.py` uses Python stdlib only (no PIL/ImageMagick) and **zero sleep-based screenshot waits**:
  1. Launches QEMU with `-display none -vga std -qmp unix:<sock>,server,nowait -serial stdio`.
  2. Triggers `extm20` after `[PHASE 8 AMD64 GRAPHICAL SERVER READY]`.
  3. On `[M20_PAINTED]`, captures `m20_frame1.ppm` (`800x600` PPM P6) and asserts exact RGB values across background, banner (`#2060E0`), Swatch A (`#E03030`), Swatch B (`#F0B010`), plus rasterized `TextOutW` pixels.
  4. Injects `send-key ret`, waits for `[M20_INPUT_ACK]`, captures `m20_frame2.ppm`, asserts state-1 exact RGB values (`#18B858`, `#20D0D0`, `#A838E8`, `#142E20`), `>= 150,000` changed client pixels, `>= 50` changed text pixels, and `0` changed desktop corner pixels outside the window.
  5. Injects `send-key esc`, waits for `[EXTM20_64] External Ring 3 GUI PASS (0 leaked windows, 0 leaked gdi, 0 leaked pages)`, captures `m20_frame3_closed.ppm` confirming desktop restoration, sends `ci-exit`, and verifies `isa-debug-exit=33`.
- Verified with `6/6` negative PPM/pixel self-test mutations (`run_m20_qmp.py --self-test`) and `5/5` negative M20 serial log mutations (`verify_qemu_log.sh --m20-self-test`).
