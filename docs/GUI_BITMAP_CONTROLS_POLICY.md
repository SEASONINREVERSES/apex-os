# Paragon OS Bitmap-Backed GUI & Reusable Controls Policy (Milestone 26, `v0.3.3`)

This document specifies the bounded offscreen surface, DIB, `BitBlt`, clipping, and pure Ring 3 child-control semantics for **Paragon OS (`amd64`)**, extending `docs/GUI_AND_QMP_POLICY.md` and `docs/GUI_INPUT_ROUTING_POLICY.md` with **zero `KeUserModeCallback`** kernel-to-user upcalls.

## 1. Architectural Boundaries & Non-Goals

- **Pure Ring 3 dispatch preserved:** All window procedures (both application top-level windows and built-in `USER32.DLL` child controls) execute strictly in Ring 3 inside `CreateWindowExW`, `DestroyWindow`, `DispatchMessageW`, `SendMessageW`, and `EndPaint`. The kernel never invokes user-mode callbacks.
- **Explicit non-goals for Milestone 26:** No `StretchBlt` / `AlphaBlend` / ROP3 arbitrary pattern-source blends, no 1/4/8/16/24-bpp palettized DIBs (`BI_RGB` 32-bpp only), no non-rectangular/polygon/complex multi-rect regions (rectangular `HRGN` only), no multi-line word-wrapping rich-edit control, no owner-drawn controls, no dialog-template binary resource parser, and no unrestricted window/bitmap counts.

## 2. Bounded GDI Object & Surface Limits (`arch64.c`)

| Resource | Handle Range | Capacity | Additional Bound |
| :--- | :--- | ---: | :--- |
| Top-level Windows | `0x00010000..` | `16` | Outer size `[1..1600] x [1..1200]` |
| Solid Brushes | `0x6000..0x601F` | `32` | Stock brushes `0x6F00..0x6F05` |
| Device Contexts (Window + Memory) | `0x6100..0x611F` | `32` | Shared table; tagged `IsMemDc` |
| Bitmaps / DIB Sections | `0x6200..0x620F` | `16` | `1..1024` px per axis, `<= 4 MiB` each, `<= 8 MiB` total per process; stock default 1×1 `0x6F10` |
| Clip Regions (`HRGN`) | `0x6300..0x630F` | `16` | Single normalized rectangle (or empty) |
| Ring 3 Child Controls (`USER32.DLL`) | `0x00020001..` | `32` | `48` total local slots (`16` top-level + `32` child); `8` `EDIT` buffers (`256` WCHARs), `4` `LISTBOX` stores (`32` × `64` WCHARs) |

## 3. Offscreen Bitmap / DIB Lifetime & Memory Rules

- **Pixel format:** 32-bpp `BI_RGB` (`XRGB8888`, little-endian `B, G, R, X` in memory, `0x00RRGGBB` / `0xFFRRGGBB`). Blits to the hardware framebuffer force opaque top byte `0xFF000000U`.
- **Orientation:**
  - `CreateCompatibleBitmap(hdc, cx, cy)` creates a **top-down** 32-bpp surface (`cx > 0`, `cy > 0`).
  - `CreateDIBSection(hdc, pbmi, DIB_RGB_COLORS, &ppvBits, NULL, 0)` requires `biSize >= 40`, `biPlanes == 1`, `biBitCount == 32`, `biCompression == 0 (BI_RGB)`, `iUsage == 0 (DIB_RGB_COLORS)`, `hSection == NULL`, `biWidth in [1..1024]`, `|biHeight| in [1..1024]` (`INT32_MIN` rejected without UB). Negative `biHeight` is **top-down** (memory row `0` = visual top); positive `biHeight` is **bottom-up** (memory row `0` = visual bottom). On failure, returns `NULL` and sets `*ppvBits = NULL` (if non-NULL).
- **W^X backing & immediate reclamation:** Pixel buffers are allocated inside the owning process's user virtual address space via `Mm64AllocUserRegionAuto` with `PAGE64_PRESENT | PAGE64_RW | PAGE64_USER | PAGE64_NX` (strict W^X) and zero-initialized before return. `DeleteObject(hbm)` immediately calls `Mm64FreeUserRegion` on the active owning CR3, returning physical frames to `Mm64GetActivePages()` before process exit.
- **Process teardown safety:** On process termination (`gui64_snapshot_and_cleanup_all` / `gui64_cleanup_proc`), remaining active bitmaps and regions are counted as leaks (`Win32k64QueryLastProcessGdiLeaks`) and slot metadata is cleared without touching user page tables under a foreign CR3; `Mm64DestroyAddressSpace` then frees all remaining process pages without double-free.
- **Strict selection & destructor rules:**
  - An `HBITMAP` may only be selected into a **memory DC** (`SelectObject(winDC, hbm)` returns `NULL`).
  - An `HBITMAP` may be selected into **at most one** active memory DC at a time (`SelectObject` into a second DC returns `NULL`).
  - `DeleteObject(hbm)` while selected into any active memory DC is rejected (`STATUS_SHARING_VIOLATION`, returns `0`). Callers unselect via `SelectObject(memDC, oldBmp)` or destroy the memory DC via `DeleteDC(memDC)` first.
  - `DeleteDC(hdc)` accepts **only** memory DCs (returns `0` on a window DC); `EndPaint` and `ReleaseDC` accept **only** window DCs (returns `0` on a memory DC).
  - Deleting a stock object (`0x6F00..0x6F05`, `0x6F10`) is a valid no-op returning `1`.

## 4. `BitBlt` & Rectangular Clipping Semantics

- **Supported raster operations:**
  - Pattern / fill ROPs (valid on both window DCs and memory DCs): `BLACKNESS` (`0x00000042`), `WHITENESS` (`0x00FF0062`), `PATCOPY` (`0x00F00021`).
  - Source ROPs (MemDC → WindowDC and MemDC → MemDC): `SRCCOPY` (`0x00CC0020`), `NOTSRCCOPY` (`0x00330008`), `SRCINVERT` (`0x00660046`).
  - Unsupported ROPs, non-positive width/height, invalid/wrong-process DCs, or WindowDC-as-source return `0` cleanly.
- **Origin & bounds clamping:** Negative `DstX`/`DstY` or `SrcX`/`SrcY` advance the paired origin and reduce width/height before blitting. Blits extending past source bitmap bounds or destination clip bounds are clamped cleanly with zero out-of-bounds memory access. All user pixel accesses execute under `APEX_TRY` / `APEX_EXCEPT`.
- **Overlapping self-blit:** When `src_bm == dst_bm` in MemDC → MemDC `BitBlt`, row copy order (`top->bottom` vs `bottom->top`) and column copy order (`left->right` vs `right->left`) are selected based on overlap direction so source pixels are never overwritten before being read.
- **Clipping APIs (`CreateRectRgn`, `SelectClipRgn`, `IntersectClipRect`, `GetClipBox`):**
  - Effective clip on a window DC is `client_rect ∩ dc_clip_rect` **plus** pixel-level occlusion against all higher-`ZOrder` windows (`Win32kFillRectClipped`, `Win32kDrawTextRectClipped`, `Win32kBlitBufferClipped`).
  - Effective clip on a memory DC is `[0, W) × [0, H) ∩ dc_clip_rect`.
  - `SelectClipRgn(hdc, hrgn)` **copies** the region rectangle into the DC so the caller may immediately call `DeleteObject(hrgn)`. Passing `hrgn == NULL` resets the DC clip to the full surface.
  - Disjoint intersections enter `NULLREGION` (`1`) where all subsequent `FillRect`, `PatBlt`, `Rectangle`, `TextOutA`/`W`, and `BitBlt` calls write zero pixels until clip is reset.
  - `SIMPLEREGION` (`2`) is returned for non-empty effective clip rectangles; `ERROR` (`0`) on invalid handles.

## 5. Pure Ring 3 Reusable Child Controls (`USER32.DLL`)

Child windows (`WS_CHILD = 0x40000000U`, non-NULL valid top-level `hWndParent`) are managed entirely inside `USER32.DLL` without creating top-level kernel window frames or taskbar tabs:

- **Pre-registered classes (initialized in `DllMain(DLL_PROCESS_ATTACH)`):**
  - `BUTTON` (`BS_PUSHBUTTON`): raised, pressed, focused, and `WS_DISABLED` visuals; mouse capture on `WM_LBUTTONDOWN` with drag-off cancellation (`BN_CLICKED` emitted only if `WM_LBUTTONUP` occurs inside the button rect); keyboard `VK_SPACE` / `VK_RETURN` activation when focused; `BM_CLICK` (`0x00F5`). Notifies parent via `WM_COMMAND(MAKEWPARAM(id, BN_CLICKED), hwndCtrl)`.
  - `EDIT` (single-line, optional `ES_READONLY = 0x0800`): `256`-WCHAR bounded buffer, focus border and caret bar, horizontal scrolling clipped via `IntersectClipRect`, ASCII `WM_CHAR` insertion, `VK_BACK`, `VK_DELETE`, `VK_LEFT`, `VK_RIGHT`, `VK_HOME`, `VK_END`, `EM_LIMITTEXT`, `EM_GETSEL`, `EM_SETREADONLY`. Read-only edits ignore mutating keystrokes while allowing focus and `WM_SETTEXT` / `WM_GETTEXT`. Notifies parent via `WM_COMMAND(MAKEWPARAM(id, EN_CHANGE), hwndCtrl)`.
  - `LISTBOX` (`LBS_NOTIFY`, optional `WS_VSCROLL`): up to `32` items (`64` WCHARs each), `18 px` row height, `16 px` clickable right-hand vertical scrollbar (up arrow, down arrow, track page up/down, proportional thumb), click-to-select, keyboard `VK_UP`, `VK_DOWN`, `VK_HOME`, `VK_END`, `VK_PRIOR`, `VK_NEXT` with auto-scroll. Supports `LB_ADDSTRING` (returns `LB_ERRSPACE = -2` when full), `LB_DELETESTRING`, `LB_RESETCONTENT`, `LB_SETCURSEL` (`LB_ERR = -1` out of range), `LB_GETCURSEL`, `LB_GETTEXT`, `LB_GETTEXTLEN`, `LB_GETCOUNT`, `LB_GETTOPINDEX`, `LB_SETTOPINDEX`. Notifies parent via `WM_COMMAND(MAKEWPARAM(id, LBN_SELCHANGE), hwndCtrl)`.
  - `STATIC`: clipped label display (`WM_SETTEXT` / `WM_GETTEXT` / `WM_GETTEXTLENGTH`).
- **Painting & occlusion:** Visible children paint at the end of their parent's `EndPaint(hwndParent, &ps)`, each clipped strictly to its child rectangle via `IntersectClipRect`, inheriting the kernel's higher-`ZOrder` occlusion clipping automatically. Ephemeral brushes created during control painting are deleted immediately before returning (`0` residual active brushes).
- **Input routing & failure semantics:**
  - Mouse clicks inside `hwndParent` hit-test visible children in reverse creation order; disabled children swallow clicks without firing notifications or taking focus.
  - `VK_TAB` cycles focus across visible enabled `WS_TABSTOP` children of the active top-level window. Keys not consumed by the focused child bubble to `hwndParent`'s `WndProc`.
  - Destroying `hwndParent` synchronously cascades `WM_DESTROY` and slot cleanup to every child, clearing `FocusedChild` and `CaptureHwnd`.
  - Operations against stale/destroyed child handles fail cleanly with `ERROR_INVALID_WINDOW_HANDLE` (`1400`) and `IsWindow(stale) == 0`.

## 6. Added Surface & Independent Verification

- **Shadow SSDT64 ordinals (`+5`):** `SYSCALL64_GDI_CREATE_MEM_DC` (`0x1017`), `SYSCALL64_GDI_CREATE_BITMAP` (`0x1018`), `SYSCALL64_GDI_BITBLT` (`0x1019`), `SYSCALL64_GDI_CLIP_OP` (`0x101A`), `SYSCALL64_GDI_TEXT_EXTENT` (`0x101B`).
- **`GDI32.DLL` (`12 -> 22`, `+10` stateless exports):** `CreateCompatibleDC`, `DeleteDC`, `CreateCompatibleBitmap`, `CreateDIBSection`, `BitBlt`, `CreateRectRgn`, `SelectClipRgn`, `IntersectClipRect`, `GetClipBox`, `GetTextExtentPoint32W`.
- **`USER32.DLL` (`31 -> 42`, `+11` exports):** `SetWindowTextW`, `GetWindowTextW`, `GetWindowTextLengthW`, `EnableWindow`, `IsWindowEnabled`, `GetDlgItem`, `GetDlgCtrlID`, `GetParent`, `IsWindow`, `SetCapture`, `ReleaseCapture`.
- **Total unique PE32+ exports:** **`324`** (`108` `KERNEL32` + `152` `MSVCRT` + `42` `USER32` + `22` `GDI32`), verified at build time by `tools/check_pe64_imports.py`.
- **Independent oracles:** `apps/ext_compat/ext_m26.c` (`\APEX\EXTM26.EXE`), `tools/run_m26_qmp.py` (`6` PPM P6 screendumps, cursor-aware teardown, `8/8` negative PPM self-tests), and `tools/verify_qemu_log.sh --m26` / `--m26-self-test` (`8/8` negative log mutations).
