#!/usr/bin/env python3
"""
Apex OS — Milestone 26 Serial-Synced Headless QMP Bitmap GUI & Controls Harness
Pure Python stdlib (zero PIL / ImageMagick dependencies).

Drives QEMU with:
  -display none -vga std -qmp unix:<sock>,server,nowait -serial stdio
and independently verifies:
  - Top-down & bottom-up 32-bpp BI_RGB DIB orientation
  - Offscreen CreateCompatibleBitmap + CreateRectRgn copy semantics +
    IntersectClipRect + disjoint NULLREGION (zero hot-pink pixels) +
    overlapping self-BitBlt
  - Pure Ring 3 child controls (BUTTON w/ drag-off cancel & disabled swallow,
    EDIT w/ extended 0xE0 arrows + Backspace + End, TAB+SPACE focus activation,
    LISTBOX click/Down/PgDn/scrollbar-down/End with Royal Blue highlight)
  - Higher-ZOrder occlusion clipping when WndMain repaints behind WndOverlay
  - Full-frame cursor-aware 800x600 desktop teardown vs frame0 baseline
"""
import argparse
import json
import os
import queue
import socket
import subprocess
import sys
import tempfile
import threading
import time

EXPECTED_W = 800
EXPECTED_H = 600
ORIGIN_X = 400
ORIGIN_Y = 300
MAX_REL_STEP = 60

# WndMain outer (40,40,620,480) -> client origin (46,67), size 608x447
# Sample boxes (strictly inside solid zones, clear of text, borders, and cursor)
BOX_TD_RED         = (68, 89, 114, 127)     # Top-down DIB left half (Red, stays clear of WndOverlay x>=120)
BOX_TD_CYAN        = (128, 89, 174, 127)    # Top-down DIB right half (Cyan)
BOX_TD_GOLD        = (68, 137, 174, 157)    # Top-down DIB bottom stripe (Gold)
BOX_BU_TOP_EMERALD = (204, 89, 290, 117)    # Bottom-up DIB visual top (mem rows 40..79 = Emerald)
BOX_BU_BOT_PURPLE  = (204, 129, 290, 157)   # Bottom-up DIB visual bottom (mem rows 0..39 = Purple)
BOX_OFF_PANEL      = (314, 83, 454, 163)    # Full offscreen bitmap panel (for zero-hot-pink scan)
BOX_OFF_BASE       = (318, 87, 330, 155)    # Offscreen unclipped dark slate margin
BOX_OFF_ORANGE     = (338, 103, 350, 142)   # CreateRectRgn(20,16,80,64) orange (after hrgn deleted)
BOX_OFF_LIME       = (358, 111, 390, 142)   # IntersectClipRect(40,24,120,72) lime
BOX_OFF_SKY        = (422, 115, 438, 131)   # Overlapping self-blit sky blue (104,28,24,24)
BOX_SWATCH         = (478, 91, 622, 155)    # Dynamic status swatch
BOX_LB_ROW0        = (500, 212, 604, 224)   # Listbox visual row 0 right side (clear of item text)
BOX_LB_ROW5        = (500, 302, 604, 314)   # Listbox visual row 5 right side (clear of cursor at 620,325)
BOX_OVERLAY        = (140, 128, 290, 200)   # Transient WndOverlay client area (outer 120,90,200,160)

# Exact RGB colors matching apps/ext_compat/ext_m26.c and base/subsys/user32_pe64.c
COL_TD_RED     = (0xE8, 0x28, 0x28)
COL_TD_CYAN    = (0x18, 0xD0, 0xE0)
COL_TD_GOLD    = (0xF0, 0xC0, 0x10)
COL_BU_EMERALD = (0x20, 0xC8, 0x58)
COL_BU_PURPLE  = (0x98, 0x30, 0xE0)
COL_OFF_SLATE  = (0x24, 0x30, 0x44)
COL_OFF_ORANGE = (0xF4, 0x80, 0x18)
COL_OFF_LIME   = (0x70, 0xE8, 0x20)
COL_OFF_PINK   = (0xFF, 0x00, 0xFF)
COL_OFF_SKY    = (0x38, 0xA8, 0xF8)
COL_SW_STEEL   = (0x28, 0x58, 0x98)
COL_SW_TEAL    = (0x10, 0xB8, 0x90)
COL_SW_AMBER   = (0xE8, 0xA8, 0x18)
COL_LB_BLUE    = (0x1C, 0x64, 0xD0)
COL_LB_WHITE   = (0xFF, 0xFF, 0xFF)
COL_OVERLAY    = (0x68, 0x18, 0x28)

# Screen click coordinates
PT_BTN_LOCKED = (260, 308)
PT_BTN_APPLY  = (120, 308)
PT_DRAG_OFF   = (120, 390)
PT_EDIT       = (180, 221)
PT_LB_ROW2    = (430, 254)
PT_LB_SBDOWN  = (620, 325)

# Cursor exclusion rects for frame0 vs frame5 full-frame teardown
CURSOR_BOX_START = (ORIGIN_X - 1, ORIGIN_Y - 1, ORIGIN_X + 11, ORIGIN_Y + 13)
CURSOR_BOX_END   = (PT_LB_SBDOWN[0] - 1, PT_LB_SBDOWN[1] - 1, PT_LB_SBDOWN[0] + 11, PT_LB_SBDOWN[1] + 13)


def parse_ppm_p6(raw: bytes) -> tuple[int, int, bytes]:
    tokens: list[bytes] = []
    pos = 0
    n = len(raw)
    while len(tokens) < 4:
        while pos < n and raw[pos] in b" \t\r\n":
            pos += 1
        if pos >= n:
            raise ValueError("Truncated PPM P6 header")
        if raw[pos] == ord("#"):
            while pos < n and raw[pos] != ord("\n"):
                pos += 1
            continue
        start = pos
        while pos < n and raw[pos] not in b" \t\r\n#":
            pos += 1
        tokens.append(raw[start:pos])
    if tokens[0] != b"P6":
        raise ValueError(f"Expected PPM magic P6, got {tokens[0]!r}")
    if pos >= n or raw[pos] not in b" \t\r\n":
        raise ValueError("Missing whitespace after PPM maxval")
    pos += 1
    w, h, maxval = int(tokens[1]), int(tokens[2]), int(tokens[3])
    if maxval != 255:
        raise ValueError(f"Expected PPM maxval 255, got {maxval}")
    pixels = raw[pos:]
    if len(pixels) != w * h * 3:
        raise ValueError(f"PPM payload length mismatch: expected {w * h * 3}, got {len(pixels)}")
    return w, h, pixels


def get_rgb(pixels: bytes, w: int, x: int, y: int) -> tuple[int, int, int]:
    off = (y * w + x) * 3
    return pixels[off], pixels[off + 1], pixels[off + 2]


def assert_solid_box(pixels: bytes, w: int, box: tuple[int, int, int, int],
                     expected: tuple[int, int, int], label: str) -> None:
    x0, y0, x1, y1 = box
    exp_row = bytes(expected) * (x1 - x0)
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        row = pixels[off : off + (x1 - x0) * 3]
        if row != exp_row:
            for dx in range(x1 - x0):
                got = get_rgb(pixels, w, x0 + dx, y)
                if got != expected:
                    raise AssertionError(
                        f"{label}: pixel mismatch at ({x0 + dx},{y}): expected {expected}, got {got}"
                    )


def assert_no_color_in_box(pixels: bytes, w: int, box: tuple[int, int, int, int],
                           forbidden: tuple[int, int, int], label: str) -> None:
    x0, y0, x1, y1 = box
    fr, fg, fb = forbidden
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        for dx in range(x1 - x0):
            if pixels[off] == fr and pixels[off + 1] == fg and pixels[off + 2] == fb:
                raise AssertionError(f"{label}: forbidden color {forbidden} leaked at ({x0 + dx},{y})")
            off += 3


def count_changed_box(px_a: bytes, px_b: bytes, w: int, box: tuple[int, int, int, int]) -> int:
    x0, y0, x1, y1 = box
    changed = 0
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        for _ in range(x1 - x0):
            if px_a[off] != px_b[off] or px_a[off + 1] != px_b[off + 1] or px_a[off + 2] != px_b[off + 2]:
                changed += 1
            off += 3
    return changed


def _in_box(x: int, y: int, box: tuple[int, int, int, int]) -> bool:
    return box[0] <= x < box[2] and box[1] <= y < box[3]


def validate_initial_frame(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame1: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    # Top-down DIB orientation
    assert_solid_box(px, w, BOX_TD_RED,  COL_TD_RED,  "frame1.td_red")
    assert_solid_box(px, w, BOX_TD_CYAN, COL_TD_CYAN, "frame1.td_cyan")
    assert_solid_box(px, w, BOX_TD_GOLD, COL_TD_GOLD, "frame1.td_gold")
    # Bottom-up DIB orientation (Emerald on top, Purple on bottom)
    assert_solid_box(px, w, BOX_BU_TOP_EMERALD, COL_BU_EMERALD, "frame1.bu_top_emerald")
    assert_solid_box(px, w, BOX_BU_BOT_PURPLE,  COL_BU_PURPLE,  "frame1.bu_bot_purple")
    # Offscreen bitmap + clipping + zero NULLREGION hot-pink + overlapping self-blit
    assert_solid_box(px, w, BOX_OFF_BASE,   COL_OFF_SLATE,  "frame1.off_base_slate")
    assert_solid_box(px, w, BOX_OFF_ORANGE, COL_OFF_ORANGE, "frame1.off_clip_orange")
    assert_solid_box(px, w, BOX_OFF_LIME,   COL_OFF_LIME,   "frame1.off_clip_lime")
    assert_solid_box(px, w, BOX_OFF_SKY,    COL_OFF_SKY,    "frame1.off_selfblit_sky")
    assert_no_color_in_box(px, w, BOX_OFF_PANEL, COL_OFF_PINK, "frame1.off_nullrgn_no_pink")
    # Initial status swatch & listbox row 0 highlight
    assert_solid_box(px, w, BOX_SWATCH,  COL_SW_STEEL, "frame1.swatch_steel")
    assert_solid_box(px, w, BOX_LB_ROW0, COL_LB_BLUE,  "frame1.lb_row0_selected")
    assert_solid_box(px, w, BOX_LB_ROW5, COL_LB_WHITE, "frame1.lb_row5_unselected")
    return px


def validate_apply_frame(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame2: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_SWATCH, COL_SW_TEAL, "frame2.swatch_teal_after_apply")
    assert_solid_box(px, w, BOX_TD_RED, COL_TD_RED,  "frame2.td_red_preserved")
    return px


def validate_space_frame(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame3: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_SWATCH, COL_SW_AMBER, "frame3.swatch_amber_after_space")
    return px


def validate_listbox_frame(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame4: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_LB_ROW0, COL_LB_WHITE, "frame4.lb_row0_scrolled_off")
    assert_solid_box(px, w, BOX_LB_ROW5, COL_LB_BLUE,  "frame4.lb_row5_selected_end")
    assert_solid_box(px, w, BOX_SWATCH,  COL_SW_AMBER, "frame4.swatch_amber_preserved")
    return px


def validate_occluded_frame(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame4b: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_OVERLAY, COL_OVERLAY,  "frame4b.overlay_uncorrupted")
    assert_solid_box(px, w, BOX_TD_RED,  COL_TD_RED,   "frame4b.exposed_td_red_intact")
    assert_solid_box(px, w, BOX_SWATCH,  COL_SW_AMBER, "frame4b.exposed_swatch_intact")
    return px


def validate_closed_teardown(raw: bytes, px0: bytes) -> tuple[int, int]:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame5: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    checked = 0
    for y in range(h):
        row_off = y * w * 3
        row_end = row_off + w * 3
        if px[row_off:row_end] == px0[row_off:row_end]:
            checked += w
            continue
        for x in range(w):
            if _in_box(x, y, CURSOR_BOX_START) or _in_box(x, y, CURSOR_BOX_END):
                continue
            off = (y * w + x) * 3
            if px[off] != px0[off] or px[off + 1] != px0[off + 1] or px[off + 2] != px0[off + 2]:
                raise AssertionError(
                    f"frame5: non-cursor teardown mismatch at ({x},{y}): "
                    f"got {(px[off], px[off+1], px[off+2])}, expected {(px0[off], px0[off+1], px0[off+2])}"
                )
            checked += 1
    end_cursor_diff = count_changed_box(px, px0, w, CURSOR_BOX_END)
    if end_cursor_diff < 10:
        raise AssertionError(
            f"frame5: expected >= 10 cursor sprite delta pixels at final pointer {PT_LB_SBDOWN}, got {end_cursor_diff}"
        )
    return checked, end_cursor_diff


def split_rel_move(cur_x: int, cur_y: int, dst_x: int, dst_y: int,
                   max_step: int = MAX_REL_STEP) -> list[tuple[int, int]]:
    steps: list[tuple[int, int]] = []
    rx = dst_x - cur_x
    ry = dst_y - cur_y
    while rx != 0 or ry != 0:
        sx = max(-max_step, min(max_step, rx))
        sy = max(-max_step, min(max_step, ry))
        steps.append((sx, sy))
        rx -= sx
        ry -= sy
    return steps


class QmpClient:
    def __init__(self, sock_path: str, timeout: float = 15.0) -> None:
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.settimeout(timeout)
        self.sock.connect(sock_path)
        self.rfile = self.sock.makefile("rb")
        greeting = self._read_json()
        if "QMP" not in greeting:
            raise RuntimeError(f"Unexpected QMP greeting: {greeting!r}")
        self.execute("qmp_capabilities")

    def _read_json(self) -> dict:
        line = self.rfile.readline()
        if not line:
            raise EOFError("QMP socket closed unexpectedly")
        return json.loads(line.decode("utf-8"))

    def execute(self, cmd: str, arguments: dict | None = None) -> dict:
        req: dict = {"execute": cmd}
        if arguments is not None:
            req["arguments"] = arguments
        self.sock.sendall((json.dumps(req) + "\n").encode("utf-8"))
        while True:
            msg = self._read_json()
            if "event" in msg:
                continue
            if "error" in msg:
                raise RuntimeError(f"QMP {cmd} failed: {msg['error']}")
            if "return" in msg:
                return msg["return"]

    def close(self) -> None:
        try:
            self.rfile.close()
        finally:
            self.sock.close()


class MouseDriver:
    def __init__(self, qmp: QmpClient, x: int = ORIGIN_X, y: int = ORIGIN_Y) -> None:
        self.qmp = qmp
        self.x = x
        self.y = y

    def move_to(self, tx: int, ty: int) -> None:
        for sx, sy in split_rel_move(self.x, self.y, tx, ty):
            ev = []
            if sx != 0:
                ev.append({"type": "rel", "data": {"axis": "x", "value": sx}})
            if sy != 0:
                ev.append({"type": "rel", "data": {"axis": "y", "value": sy}})
            self.qmp.execute("input-send-event", {"events": ev})
            self.x += sx
            self.y += sy
            time.sleep(0.025)

    def click(self, tx: int, ty: int, button: str = "left") -> None:
        self.move_to(tx, ty)
        self.qmp.execute("input-send-event", {
            "events": [{"type": "btn", "data": {"down": True, "button": button}}]
        })
        time.sleep(0.04)
        self.qmp.execute("input-send-event", {
            "events": [{"type": "btn", "data": {"down": False, "button": button}}]
        })
        time.sleep(0.04)

    def drag_release(self, sx: int, sy: int, ex: int, ey: int, button: str = "left") -> None:
        self.move_to(sx, sy)
        self.qmp.execute("input-send-event", {
            "events": [{"type": "btn", "data": {"down": True, "button": button}}]
        })
        time.sleep(0.04)
        self.move_to(ex, ey)
        self.qmp.execute("input-send-event", {
            "events": [{"type": "btn", "data": {"down": False, "button": button}}]
        })
        time.sleep(0.04)


def _synth_ppm(base_rgb: tuple[int, int, int],
               rects: list[tuple[tuple[int, int, int, int], tuple[int, int, int]]]) -> bytes:
    buf = bytearray(bytes(base_rgb) * (EXPECTED_W * EXPECTED_H))
    for (x0, y0, x1, y1), rgb in rects:
        row = bytes(rgb) * (x1 - x0)
        for y in range(y0, y1):
            off = (y * EXPECTED_W + x0) * 3
            buf[off : off + len(row)] = row
    return f"P6\n{EXPECTED_W} {EXPECTED_H}\n255\n".encode("ascii") + bytes(buf)


def _base_f1_rects() -> list[tuple[tuple[int, int, int, int], tuple[int, int, int]]]:
    return [
        ((62, 83, 122, 133), COL_TD_RED),
        ((122, 83, 182, 133), COL_TD_CYAN),
        ((62, 133, 182, 163), COL_TD_GOLD),
        ((198, 83, 298, 123), COL_BU_EMERALD),
        ((198, 123, 298, 163), COL_BU_PURPLE),
        (BOX_OFF_PANEL, COL_OFF_SLATE),
        ((334, 99, 394, 147), COL_OFF_ORANGE),
        ((354, 107, 394, 147), COL_OFF_LIME),
        ((418, 111, 442, 135), COL_OFF_SKY),
        ((470, 83, 630, 163), COL_SW_STEEL),
        ((362, 209, 612, 317), COL_LB_WHITE),
        ((362, 209, 612, 227), COL_LB_BLUE),
    ]


def run_self_test() -> int:
    desk = (0x20, 0x30, 0x40)
    f0 = _synth_ppm(desk, [((ORIGIN_X, ORIGIN_Y, ORIGIN_X + 6, ORIGIN_Y + 6), (0xFF, 0xFF, 0xFF))])
    _, _, px0 = parse_ppm_p6(f0)

    f1 = _synth_ppm(desk, _base_f1_rects())
    f2 = _synth_ppm(desk, _base_f1_rects() + [((470, 83, 630, 163), COL_SW_TEAL)])
    f3 = _synth_ppm(desk, _base_f1_rects() + [((470, 83, 630, 163), COL_SW_AMBER)])
    f4 = _synth_ppm(desk, _base_f1_rects() + [
        ((470, 83, 630, 163), COL_SW_AMBER),
        ((362, 209, 612, 317), COL_LB_WHITE),
        ((362, 299, 612, 317), COL_LB_BLUE),
    ])
    f4b = _synth_ppm(desk, _base_f1_rects() + [
        ((470, 83, 630, 163), COL_SW_AMBER),
        ((120, 90, 320, 250), COL_OVERLAY),
    ])
    f5 = _synth_ppm(desk, [
        ((PT_LB_SBDOWN[0], PT_LB_SBDOWN[1], PT_LB_SBDOWN[0] + 6, PT_LB_SBDOWN[1] + 6), (0xFF, 0xFF, 0xFF)),
    ])

    validate_initial_frame(f1)
    validate_apply_frame(f2)
    validate_space_frame(f3)
    validate_listbox_frame(f4)
    validate_occluded_frame(f4b)
    checked, cdiff = validate_closed_teardown(f5, px0)
    assert checked >= 479664 and cdiff == 36

    rejected = 0

    def expect_fail(fn, name: str) -> None:
        nonlocal rejected
        try:
            fn()
        except (AssertionError, ValueError):
            rejected += 1
            return
        raise RuntimeError(f"M26 self-test mutation was NOT rejected: {name}")

    # 1. Wrong PPM magic
    expect_fail(lambda: parse_ppm_p6(b"P3\n800 600\n255\n" + px0), "wrong_magic")
    # 2. Inverted bottom-up DIB (Purple rendered on top instead of Emerald)
    bad_bu = _synth_ppm(desk, _base_f1_rects() + [
        ((198, 83, 298, 123), COL_BU_PURPLE),
        ((198, 123, 298, 163), COL_BU_EMERALD),
    ])
    expect_fail(lambda: validate_initial_frame(bad_bu), "bottom_up_dib_inverted")
    # 3. Disjoint NULLREGION hot-pink bleed inside offscreen panel
    bad_pink = _synth_ppm(desk, _base_f1_rects() + [((315, 84, 316, 85), COL_OFF_PINK)])
    expect_fail(lambda: validate_initial_frame(bad_pink), "nullregion_hotpink_bleed")
    # 4. Clip overflow (orange leaked into dark slate margin)
    bad_clip = _synth_ppm(desk, _base_f1_rects() + [((320, 100, 326, 110), COL_OFF_ORANGE)])
    expect_fail(lambda: validate_initial_frame(bad_clip), "clip_region_overflow")
    # 5. Missing overlapping self-blit sky-blue region
    bad_self = _synth_ppm(desk, _base_f1_rects() + [(BOX_OFF_SKY, COL_OFF_SLATE)])
    expect_fail(lambda: validate_initial_frame(bad_self), "missing_self_blit")
    # 6. Apply button failed to switch swatch to teal
    expect_fail(lambda: validate_apply_frame(f1), "apply_swatch_unchanged")
    # 7. Listbox scroll failed (row 0 still highlighted instead of row 5)
    expect_fail(lambda: validate_listbox_frame(f3), "listbox_scroll_highlight_missing")
    # 8. Occlusion bleed (WndMain bitmap leaked onto WndOverlay)
    bad_occ = _synth_ppm(desk, _base_f1_rects() + [
        ((470, 83, 630, 163), COL_SW_AMBER),
        ((120, 90, 320, 250), COL_OVERLAY),
        ((200, 140, 210, 150), COL_BU_PURPLE),
    ])
    expect_fail(lambda: validate_occluded_frame(bad_occ), "overlay_occlusion_bleed")

    # Verify QEMU command boots from optical ISO (-boot d) rather than raw FAT32 disk
    sample_cmd = build_qemu_cmd("qemu-system-x86_64", "a.iso", "a.img", "/tmp/q.sock")
    if "-boot" not in sample_cmd or sample_cmd[sample_cmd.index("-boot") + 1] != "d":
        raise RuntimeError(f"M26 QEMU command missing '-boot d': {sample_cmd!r}")
    sample_kev = build_key_event("end", True)
    if sample_kev != {"type": "key", "data": {"down": True, "key": {"type": "qcode", "data": "end"}}}:
        raise RuntimeError(f"Unexpected QMP key event schema: {sample_kev!r}")

    if rejected != 8:
        raise RuntimeError(f"Expected 8 rejected mutations, got {rejected}")
    print("[M26_QMP_SELF_TEST] PASS (8/8 negative PPM assertions rejected)")
    return 0


def build_key_event(qcode: str, down: bool) -> dict:
    return {
        "type": "key",
        "data": {
            "down": down,
            "key": {"type": "qcode", "data": qcode},
        },
    }


def build_qemu_cmd(qemu: str, iso: str, disk: str, sock_path: str) -> list[str]:
    return [
        qemu,
        "-cdrom", iso,
        "-boot", "d",
        "-drive", f"file={disk},format=raw,if=ide,index=0",
        "-m", "256M",
        "-display", "none",
        "-vga", "std",
        "-qmp", f"unix:{sock_path},server,nowait",
        "-serial", "stdio",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        "-no-reboot",
    ]


def run_live(args: argparse.Namespace) -> int:
    os.makedirs(args.out_dir, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="apex_m26_qmp_") as tmpd:
        sock_path = os.path.join(tmpd, "qmp.sock")
        cmd = build_qemu_cmd(args.qemu, args.iso, args.disk, sock_path)
        print("[M26_QMP] Launching headless QEMU: " + " ".join(cmd), flush=True)
        proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        log_chunks: list[bytes] = []
        line_q: queue.Queue[str | None] = queue.Queue()

        def reader() -> None:
            buf = b""
            assert proc.stdout is not None
            while True:
                chunk = proc.stdout.read(256)
                if not chunk:
                    if buf:
                        line_q.put(buf.decode("latin-1", errors="replace"))
                    line_q.put(None)
                    return
                log_chunks.append(chunk)
                buf += chunk
                while b"\n" in buf:
                    ln, buf = buf.split(b"\n", 1)
                    line_q.put(ln.decode("latin-1", errors="replace").rstrip("\r"))

        rt = threading.Thread(target=reader, daemon=True)
        rt.start()

        def wait_for(marker: str, timeout_s: float) -> str:
            deadline = time.monotonic() + timeout_s
            while True:
                rem = deadline - time.monotonic()
                if rem <= 0:
                    raise TimeoutError(f"Timed out waiting for serial marker: {marker!r}")
                try:
                    ln = line_q.get(timeout=min(rem, 0.5))
                except queue.Empty:
                    continue
                if ln is None:
                    raise RuntimeError(f"QEMU exited before serial marker: {marker!r}")
                if "[EXTM26] FAIL:" in ln or "[EXTM26_64] FAIL" in ln or "*** STOP:" in ln:
                    raise RuntimeError(f"Guest reported failure while waiting for {marker!r}: {ln}")
                if marker in ln:
                    return ln

        def send_serial(text: str) -> None:
            assert proc.stdin is not None
            proc.stdin.write(text.encode("ascii"))
            proc.stdin.flush()

        qmp: QmpClient | None = None
        failed = True
        try:
            deadline = time.monotonic() + 15.0
            while not os.path.exists(sock_path):
                if time.monotonic() > deadline:
                    raise TimeoutError("QMP socket did not appear")
                time.sleep(0.05)
            qmp = QmpClient(sock_path, timeout=15.0)

            def screendump(name: str) -> bytes:
                out_p = os.path.abspath(os.path.join(args.out_dir, name))
                if os.path.exists(out_p):
                    os.unlink(out_p)
                assert qmp is not None
                qmp.execute("screendump", {"filename": out_p})
                with open(out_p, "rb") as fh:
                    return fh.read()

            def send_key(qcode: str, gap_s: float = 0.05) -> None:
                assert qmp is not None
                # Use synchronous input-send-event (matching MouseDriver) instead of send-key's
                # async virtual-clock kbd_queue so mouse clicks never overtake queued keystrokes.
                qmp.execute("input-send-event", {"events": [build_key_event(qcode, True)]})
                time.sleep(0.025)
                qmp.execute("input-send-event", {"events": [build_key_event(qcode, False)]})
                time.sleep(gap_s)

            mouse = MouseDriver(qmp, ORIGIN_X, ORIGIN_Y)

            # 0. Wait for graphical server ready & capture baseline desktop frame0
            wait_for("[PHASE 8 AMD64 GRAPHICAL SERVER READY]", args.timeout)
            f0_raw = screendump("m26_frame0_desktop.ppm")
            w0, h0, px0 = parse_ppm_p6(f0_raw)
            if (w0, h0) != (EXPECTED_W, EXPECTED_H):
                raise AssertionError(f"frame0 dimensions: expected {EXPECTED_W}x{EXPECTED_H}, got {w0}x{h0}")

            # 1. Launch EXTM26.EXE (runs [M26_NEG] + [M26_DIB] + paints initial bitmaps & 7 controls)
            send_serial("extm26\n")
            wait_for("[M26_NEG]", args.timeout)
            wait_for("[M26_DIB]", 20.0)
            wait_for("[M26_READY]", 20.0)
            f1_raw = screendump("m26_frame1_initial.ppm")
            validate_initial_frame(f1_raw)
            print("[M26_QMP] Step 1 OK: top-down/bottom-up DIBs, clipping, NULLREGION, self-blit, initial listbox verified")

            # 2. Disabled click swallowed, drag-off cancelled, EDIT typing+0xE0 arrows, Apply click -> Teal
            mouse.click(*PT_BTN_LOCKED, button="left")
            mouse.drag_release(PT_BTN_APPLY[0], PT_BTN_APPLY[1], PT_DRAG_OFF[0], PT_DRAG_OFF[1], button="left")
            mouse.click(*PT_EDIT, button="left")
            for k in ("a", "b", "c", "left", "backspace", "end", "z"):
                send_key(k)
            time.sleep(0.12)
            mouse.click(*PT_BTN_APPLY, button="left")
            wait_for("[M26_BTN_APPLY] clicks=1 locked=0 edit=hiacz en_chg=5", 20.0)
            f2_raw = screendump("m26_frame2_apply.ppm")
            validate_apply_frame(f2_raw)
            print("[M26_QMP] Step 2 OK: disabled swallow, drag-off cancel, EDIT -> hiacz, Apply -> Teal")

            # 3. TAB focus cycling (Apply 101 -> Add Item 102) + SPACE activation -> Amber + lb_cnt=13
            send_key("tab", 0.08)
            send_key("spc", 0.08)
            wait_for("[M26_BTN_SPACE] add_clicks=1 lb_cnt=13 focus_id=102", 20.0)
            f3_raw = screendump("m26_frame3_space.ppm")
            validate_space_frame(f3_raw)
            print("[M26_QMP] Step 3 OK: TAB+SPACE added item (lb_cnt=13) & switched swatch -> Amber")

            # 4. LISTBOX click row 2 -> down -> pgdn -> scrollbar down arrow -> end -> sel=12 top=7
            mouse.click(*PT_LB_ROW2, button="left")
            send_key("down", 0.06)
            send_key("pgdn", 0.06)
            time.sleep(0.12)
            mouse.click(*PT_LB_SBDOWN, button="left")
            time.sleep(0.25)
            send_key("end", 0.06)
            wait_for("[M26_LIST_SCROLL] sel=12 top=7 sb_top5=1 item=hiacz sel_chg=4", 20.0)
            f4_raw = screendump("m26_frame4_listbox.ppm")
            validate_listbox_frame(f4_raw)
            print("[M26_QMP] Step 4 OK: LISTBOX click/Down/PgDn/scrollbar/End scrolled to hiacz (row 5 Royal Blue)")

            # 5. Unhandled key 'o' bubbles from LISTBOX to WndMain -> spawns WndOverlay + repaints occluded WndMain
            send_key("o", 0.08)
            wait_for("[M26_OCCLUDED] overlay=OK bubble_key=O main_repaint=1", 20.0)
            f4b_raw = screendump("m26_frame4b_occluded.ppm")
            validate_occluded_frame(f4b_raw)
            print("[M26_QMP] Step 5 OK: key 'o' bubbled, WndOverlay occlusion uncorrupted after WndMain repaint")

            # 6. ESC closes both windows, verifies 0 leaks across all 5 GDI pools + full-frame teardown
            send_key("esc")
            wait_for("[EXTM26_64] Bitmap GUI & reusable controls PASS", 25.0)
            f5_raw = screendump("m26_frame5_closed.ppm")
            checked_px, cursor_delta = validate_closed_teardown(f5_raw, px0)
            print(f"[M26_QMP] Step 6 OK: teardown verified ({checked_px} exact desktop px, cursor_delta={cursor_delta})")

            send_serial("ci-exit\n")
            rc = proc.wait(timeout=20.0)
            if rc != 33:
                raise RuntimeError(f"Expected isa-debug-exit rc=33, got {rc}")
            print("[M26_QMP] PASS: all 7 screendumps, DIBs, clipping, self-blit, controls, occlusion, and exit=33 verified")
            failed = False
            return 0
        finally:
            if qmp is not None:
                try:
                    qmp.close()
                except Exception:
                    pass
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5.0)
            rt.join(timeout=2.0)
            raw_log = b"".join(log_chunks)
            if args.log:
                os.makedirs(os.path.dirname(os.path.abspath(args.log)), exist_ok=True)
                with open(args.log, "wb") as lfh:
                    lfh.write(raw_log)
            if failed:
                tail_lines = raw_log.decode("latin-1", errors="replace").replace("\r", "").splitlines()[-40:]
                sys.stderr.write(
                    f"[M26_QMP] Serial log tail ({len(raw_log)} bytes total, showing last {len(tail_lines)} lines):\n"
                )
                for tln in tail_lines:
                    sys.stderr.write(f"  | {tln}\n")
                sys.stderr.flush()


def main() -> int:
    ap = argparse.ArgumentParser(description="Apex OS Milestone 26 QMP bitmap GUI & controls harness")
    ap.add_argument("--self-test", action="store_true", help="Run synthetic negative PPM self-tests")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--iso", default="build/amd64/apex_os64.iso")
    ap.add_argument("--disk", default="build/amd64/apex_disk64.img")
    ap.add_argument("--log", default="build/amd64/qemu_m26_serial.log")
    ap.add_argument("--out-dir", default="build/amd64")
    ap.add_argument("--timeout", type=float, default=120.0)
    args = ap.parse_args()
    if args.self_test:
        return run_self_test()
    return run_live(args)


if __name__ == "__main__":
    sys.exit(main())
