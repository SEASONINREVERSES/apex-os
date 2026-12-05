#!/usr/bin/env python3
"""
Apex OS — Milestone 23 Serial-Synced Headless QMP Multi-Window Input Harness
Pure Python stdlib (zero PIL / ImageMagick dependencies).

Drives QEMU with:
  -display none -vga std -qmp unix:<sock>,server,nowait -serial stdio
and verifies interactive PS/2 mouse + keyboard routing across two overlapping
external Ring 3 windows (WndA & WndB) using QMP input-send-event (clamped
relative mouse deltas <= 60 px per packet from known origin (400, 300)),
send-key, serial markers, and 6 exact PPM P6 screendumps.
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

# Sample boxes (screen coords, strictly inside solid regions, clear of borders/text/cursor)
BOX_A_KEY_A  = (112, 123, 198, 171)  # WndA key-'a' swatch (gold when 'a' hit)
BOX_A_RCLICK = (112, 203, 198, 251)  # WndA right-click swatch (magenta when r-clicked)
BOX_A_BASE   = (112, 283, 218, 336)  # WndA exposed body (always clear of WndB)
BOX_OVERLAP  = (290, 220, 380, 290)  # Inside BOTH WndA & WndB client areas
BOX_B_KEY_C  = (492, 263, 578, 311)  # WndB key-'c' swatch (cyan after WndA closes)
BOX_B_KEY_B  = (492, 343, 578, 391)  # WndB key-'b' swatch (orange when 'b' hit)
BOX_B_BASE   = (492, 411, 598, 446)  # WndB exposed body (always clear of WndA)

# Colors matching apps/ext_compat/ext_m23.c
COL_A_UNFOCUSED = (0x1E, 0x3A, 0x8A)
COL_A_FOCUSED   = (0x20, 0x80, 0xF0)
COL_A_GOLD      = (0xF0, 0xC0, 0x10)
COL_A_MAGENTA   = (0xE0, 0x30, 0xD0)
COL_B_UNFOCUSED = (0x14, 0x53, 0x2D)
COL_B_FOCUSED   = (0x18, 0xC8, 0x60)
COL_B_ORANGE    = (0xF0, 0x78, 0x18)
COL_B_CYAN      = (0x18, 0xD8, 0xE8)

# Click target screen coords
PT_OVERLAP    = (395, 315)
PT_EXPOSED_A  = (150, 108)
PT_RCLICK_A   = (215, 108)
PT_DESKTOP    = (720, 300)
PT_CLOSE_A    = (427, 82)
PT_FINAL_B    = (460, 220)

# Cursor exclusion rects for frame0 vs frame5 full-frame teardown comparison
CURSOR_BOX_START = (ORIGIN_X - 1, ORIGIN_Y - 1, ORIGIN_X + 11, ORIGIN_Y + 13)
CURSOR_BOX_END   = (PT_FINAL_B[0] - 1, PT_FINAL_B[1] - 1, PT_FINAL_B[0] + 11, PT_FINAL_B[1] + 13)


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


def assert_box_matches(px_a: bytes, px_b: bytes, w: int,
                       box: tuple[int, int, int, int], label: str) -> None:
    x0, y0, x1, y1 = box
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        end = off + (x1 - x0) * 3
        if px_a[off:end] != px_b[off:end]:
            for dx in range(x1 - x0):
                ga = get_rgb(px_a, w, x0 + dx, y)
                gb = get_rgb(px_b, w, x0 + dx, y)
                if ga != gb:
                    raise AssertionError(
                        f"{label}: mismatch at ({x0 + dx},{y}): {ga} != {gb}"
                    )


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
    assert_solid_box(px, w, BOX_A_BASE,   COL_A_UNFOCUSED, "frame1.a_base")
    assert_solid_box(px, w, BOX_A_KEY_A,  COL_A_UNFOCUSED, "frame1.a_key_a_clear")
    assert_solid_box(px, w, BOX_A_RCLICK, COL_A_UNFOCUSED, "frame1.a_rclick_clear")
    assert_solid_box(px, w, BOX_OVERLAP,  COL_B_FOCUSED,   "frame1.overlap_b_on_top")
    assert_solid_box(px, w, BOX_B_BASE,   COL_B_FOCUSED,   "frame1.b_base")
    assert_solid_box(px, w, BOX_B_KEY_B,  COL_B_FOCUSED,   "frame1.b_key_b_clear")
    assert_solid_box(px, w, BOX_B_KEY_C,  COL_B_FOCUSED,   "frame1.b_key_c_clear")
    return px


def validate_focus_a_frame(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame2: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_A_BASE,   COL_A_FOCUSED,   "frame2.a_base_focused")
    assert_solid_box(px, w, BOX_OVERLAP,  COL_A_FOCUSED,   "frame2.overlap_a_on_top")
    assert_solid_box(px, w, BOX_B_BASE,   COL_B_UNFOCUSED, "frame2.b_base_unfocused")
    assert_solid_box(px, w, BOX_B_KEY_B,  COL_B_ORANGE,    "frame2.b_key_b_orange")
    return px


def validate_a_active_inputs_frame(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame2b: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_A_KEY_A,  COL_A_GOLD,      "frame2b.a_key_a_gold")
    assert_solid_box(px, w, BOX_A_RCLICK, COL_A_MAGENTA,   "frame2b.a_rclick_magenta")
    assert_solid_box(px, w, BOX_OVERLAP,  COL_A_FOCUSED,   "frame2b.overlap_still_a")
    assert_solid_box(px, w, BOX_B_BASE,   COL_B_UNFOCUSED, "frame2b.b_still_unfocused")
    return px


def validate_after_close_a_frame(raw: bytes, px0: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame3: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_OVERLAP,  COL_B_FOCUSED, "frame3.overlap_b_restored")
    assert_solid_box(px, w, BOX_B_BASE,   COL_B_FOCUSED, "frame3.b_base_focused")
    assert_solid_box(px, w, BOX_B_KEY_B,  COL_B_ORANGE,  "frame3.b_key_b_preserved")
    assert_solid_box(px, w, BOX_B_KEY_C,  COL_B_FOCUSED, "frame3.b_key_c_clear")
    assert_box_matches(px, px0, w, BOX_A_BASE, "frame3.a_area_restored_to_desktop")
    return px


def validate_b_interactive_frame(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame4: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_B_KEY_C, COL_B_CYAN,    "frame4.b_key_c_cyan")
    assert_solid_box(px, w, BOX_B_KEY_B, COL_B_ORANGE,  "frame4.b_key_b_orange")
    assert_solid_box(px, w, BOX_OVERLAP, COL_B_FOCUSED, "frame4.overlap_b_focused")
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
            f"frame5: expected >= 10 cursor sprite delta pixels at final pointer {PT_FINAL_B}, got {end_cursor_diff}"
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


def _synth_ppm(base_rgb: tuple[int, int, int],
               rects: list[tuple[tuple[int, int, int, int], tuple[int, int, int]]]) -> bytes:
    buf = bytearray(bytes(base_rgb) * (EXPECTED_W * EXPECTED_H))
    for (x0, y0, x1, y1), rgb in rects:
        row = bytes(rgb) * (x1 - x0)
        for y in range(y0, y1):
            off = (y * EXPECTED_W + x0) * 3
            buf[off : off + len(row)] = row
    return f"P6\n{EXPECTED_W} {EXPECTED_H}\n255\n".encode("ascii") + bytes(buf)


def run_self_test() -> int:
    desk = (0x22, 0x33, 0x44)
    f0 = _synth_ppm(desk, [((ORIGIN_X, ORIGIN_Y, ORIGIN_X + 6, ORIGIN_Y + 6), (0xFF, 0xFF, 0xFF))])
    _, _, px0 = parse_ppm_p6(f0)

    f1 = _synth_ppm(desk, [
        ((86, 97, 434, 364), COL_A_UNFOCUSED),
        ((266, 197, 634, 464), COL_B_FOCUSED),
    ])
    f2 = _synth_ppm(desk, [
        ((266, 197, 634, 464), COL_B_UNFOCUSED),
        ((486, 337, 586, 397), COL_B_ORANGE),
        ((86, 97, 434, 364), COL_A_FOCUSED),
    ])
    f2b = _synth_ppm(desk, [
        ((266, 197, 634, 464), COL_B_UNFOCUSED),
        ((486, 337, 586, 397), COL_B_ORANGE),
        ((86, 97, 434, 364), COL_A_FOCUSED),
        ((106, 117, 206, 177), COL_A_GOLD),
        ((106, 197, 206, 257), COL_A_MAGENTA),
    ])
    f3 = _synth_ppm(desk, [
        ((266, 197, 634, 464), COL_B_FOCUSED),
        ((486, 337, 586, 397), COL_B_ORANGE),
    ])
    f4 = _synth_ppm(desk, [
        ((266, 197, 634, 464), COL_B_FOCUSED),
        ((486, 337, 586, 397), COL_B_ORANGE),
        ((486, 257, 586, 317), COL_B_CYAN),
    ])
    f5 = _synth_ppm(desk, [
        ((PT_FINAL_B[0], PT_FINAL_B[1], PT_FINAL_B[0] + 6, PT_FINAL_B[1] + 6), (0xFF, 0xFF, 0xFF)),
    ])

    validate_initial_frame(f1)
    validate_focus_a_frame(f2)
    validate_a_active_inputs_frame(f2b)
    validate_after_close_a_frame(f3, px0)
    validate_b_interactive_frame(f4)
    checked, cdiff = validate_closed_teardown(f5, px0)
    assert checked >= 479664 and cdiff == 36

    # Verify delta splitter respects signed PS/2 bounds
    steps = split_rel_move(400, 300, 150, 108)
    assert all(-MAX_REL_STEP <= sx <= MAX_REL_STEP and -MAX_REL_STEP <= sy <= MAX_REL_STEP for sx, sy in steps)
    assert sum(sx for sx, _ in steps) == 150 - 400 and sum(sy for _, sy in steps) == 108 - 300

    rejected = 0

    def expect_fail(fn, name: str) -> None:
        nonlocal rejected
        try:
            fn()
        except (AssertionError, ValueError):
            rejected += 1
            return
        raise RuntimeError(f"M23 self-test mutation was NOT rejected: {name}")

    # 1. Wrong PPM magic
    expect_fail(lambda: parse_ppm_p6(b"P3\n800 600\n255\n" + px0), "wrong_magic")
    # 2. Inverted initial z-order (WndA on top of WndB in overlap)
    bad_f1 = _synth_ppm(desk, [((266, 197, 634, 464), COL_B_FOCUSED), ((86, 97, 434, 364), COL_A_UNFOCUSED)])
    expect_fail(lambda: validate_initial_frame(bad_f1), "initial_zorder_inverted")
    # 3. Click on WndA failed to raise WndA over WndB in overlap
    bad_f2 = _synth_ppm(desk, [
        ((86, 97, 434, 364), COL_A_FOCUSED),
        ((266, 197, 634, 464), COL_B_UNFOCUSED),
        ((486, 337, 586, 397), COL_B_ORANGE),
    ])
    expect_fail(lambda: validate_focus_a_frame(bad_f2), "focus_a_not_raised")
    # 4. Missing gold key-'a' swatch on WndA
    expect_fail(lambda: validate_a_active_inputs_frame(f2), "missing_key_a_gold")
    # 5. Missing magenta right-click swatch on WndA
    bad_f2b = _synth_ppm(desk, [
        ((266, 197, 634, 464), COL_B_UNFOCUSED),
        ((486, 337, 586, 397), COL_B_ORANGE),
        ((86, 97, 434, 364), COL_A_FOCUSED),
        ((106, 117, 206, 177), COL_A_GOLD),
    ])
    expect_fail(lambda: validate_a_active_inputs_frame(bad_f2b), "missing_rclick_magenta")
    # 6. Ghost of WndA left on desktop after closing WndA
    bad_f3 = _synth_ppm(desk, [
        ((86, 97, 434, 364), COL_A_UNFOCUSED),
        ((266, 197, 634, 464), COL_B_FOCUSED),
        ((486, 337, 586, 397), COL_B_ORANGE),
    ])
    expect_fail(lambda: validate_after_close_a_frame(bad_f3, px0), "ghost_wnda_after_close")
    # 7. Missing cyan key-'c' swatch after WndA closed
    expect_fail(lambda: validate_b_interactive_frame(f3), "missing_key_c_cyan")
    # 8. Single leaked shadow/window pixel outside cursor exclusion rects on final teardown
    bad_f5 = bytearray(f5)
    hdr_end = f5.index(b"\n255\n") + 5
    leak_off = hdr_end + (120 * EXPECTED_W + 120) * 3
    bad_f5[leak_off] ^= 0x11
    expect_fail(lambda: validate_closed_teardown(bytes(bad_f5), px0), "single_pixel_teardown_leak")

    print(f"[M23_QMP_SELF_TEST] PASS ({rejected}/8 negative PPM mutations rejected; checked_px={checked}, cursor_delta={cdiff})")
    return 0


def run_live(args: argparse.Namespace) -> int:
    os.makedirs(args.out_dir, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="apex_m23_qmp_") as tmpd:
        sock_path = os.path.join(tmpd, "qmp.sock")
        cmd = [
            args.qemu,
            "-cdrom", args.iso,
            "-boot", "d",
            "-drive", f"file={args.disk},format=raw,if=ide,index=0",
            "-m", "256M",
            "-display", "none",
            "-vga", "std",
            "-qmp", f"unix:{sock_path},server,nowait",
            "-serial", "stdio",
            "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
            "-no-reboot",
        ]
        proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        line_q: queue.Queue[str | None] = queue.Queue()
        log_chunks: list[bytes] = []

        def reader() -> None:
            buf = b""
            assert proc.stdout is not None
            while True:
                ch = proc.stdout.read(256)
                if not ch:
                    if buf:
                        line_q.put(buf.decode("latin-1", errors="replace"))
                    line_q.put(None)
                    return
                log_chunks.append(ch)
                buf += ch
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
                if "[EXTM23] FAIL:" in ln or "[EXTM23_64] FAIL" in ln or "*** STOP:" in ln:
                    raise RuntimeError(f"Guest reported failure while waiting for {marker!r}: {ln}")
                if marker in ln:
                    return ln

        def send_serial(text: str) -> None:
            assert proc.stdin is not None
            proc.stdin.write(text.encode("ascii"))
            proc.stdin.flush()

        qmp: QmpClient | None = None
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

            def send_key(qcode: str) -> None:
                assert qmp is not None
                qmp.execute("send-key", {
                    "keys": [{"type": "qcode", "data": qcode}],
                    "hold-time": 40,
                })

            mouse = MouseDriver(qmp, ORIGIN_X, ORIGIN_Y)

            # 0. Wait for graphical server ready & capture baseline desktop frame0
            wait_for("[PHASE 8 AMD64 GRAPHICAL SERVER READY]", args.timeout)
            f0_raw = screendump("m23_frame0_desktop.ppm")
            w0, h0, px0 = parse_ppm_p6(f0_raw)
            if (w0, h0) != (EXPECTED_W, EXPECTED_H):
                raise AssertionError(f"frame0 dimensions: expected {EXPECTED_W}x{EXPECTED_H}, got {w0}x{h0}")

            # 1. Launch EXTM23.EXE & verify initial z-order (WndB on top of WndA)
            send_serial("extm23\n")
            wait_for("[M23_READY]", args.timeout)
            f1_raw = screendump("m23_frame1_initial.ppm")
            validate_initial_frame(f1_raw)
            print("[M23_QMP] Step 1 OK: WndB initially focused and atop WndA in overlap region")

            # 2. Send key 'b' -> strictly reaches WndB
            send_key("b")
            wait_for("[M23_KEY_B]", 20.0)
            print("[M23_QMP] Step 2 OK: key 'b' routed strictly to WndB")

            # 3. Click overlap region covered by WndB -> WndA must stay obscured (0 clicks)
            mouse.click(*PT_OVERLAP, button="left")
            wait_for("[M23_CLICK_OV_B]", 20.0)
            print("[M23_QMP] Step 3 OK: overlap click (395,315) routed strictly to topmost WndB")

            # 4. Click exposed WndA -> raises WndA, transfers focus, repaints both windows
            mouse.click(*PT_EXPOSED_A, button="left")
            wait_for("[M23_FOCUS_A]", 20.0)
            f2_raw = screendump("m23_frame2_focus_a.ppm")
            validate_focus_a_frame(f2_raw)
            print("[M23_QMP] Step 4 OK: click (150,108) raised WndA atop WndB & switched focus")

            # 5. Send key 'a' -> strictly reaches WndA
            send_key("a")
            wait_for("[M23_KEY_A]", 20.0)
            print("[M23_QMP] Step 5 OK: key 'a' routed strictly to newly focused WndA")

            # 6. Click same overlap point -> now hits ONLY WndA (WndB obscured!)
            mouse.click(*PT_OVERLAP, button="left")
            wait_for("[M23_CLICK_OV_A]", 20.0)
            print("[M23_QMP] Step 6 OK: overlap click (395,315) now routed strictly to topmost WndA")

            # 7. Right-click WndA -> magenta swatch
            mouse.click(*PT_RCLICK_A, button="right")
            wait_for("[M23_RCLICK_A]", 20.0)
            f2b_raw = screendump("m23_frame2b_a_inputs.ppm")
            validate_a_active_inputs_frame(f2b_raw)
            print("[M23_QMP] Step 7 OK: right-click (215,108) & gold/magenta swatches verified")

            # 8. Click empty desktop (ignored), then click WndA close [X] -> focus transfers to WndB
            mouse.click(*PT_DESKTOP, button="left")
            time.sleep(0.05)
            mouse.click(*PT_CLOSE_A, button="left")
            wait_for("[M23_CLOSED_A]", 20.0)
            f3_raw = screendump("m23_frame3_after_close_a.ppm")
            validate_after_close_a_frame(f3_raw, px0)
            print("[M23_QMP] Step 8 OK: desktop click ignored, WndA [X] closed, stale ops rejected, focus -> WndB")

            # 9. Send key 'c' + click remaining WndB -> cyan swatch & b_lbtn=2
            send_key("c")
            time.sleep(0.05)
            mouse.click(*PT_FINAL_B, button="left")
            wait_for("[M23_AFTER_CLOSE_B]", 20.0)
            f4_raw = screendump("m23_frame4_b_interactive.ppm")
            validate_b_interactive_frame(f4_raw)
            print("[M23_QMP] Step 9 OK: remaining WndB received key 'c' + click (460,220)")

            # 10. ESC closes WndB -> verify 0 leaks & full-frame cursor-aware teardown
            send_key("esc")
            wait_for("[EXTM23_64] Interactive GUI input & routing PASS", 25.0)
            f5_raw = screendump("m23_frame5_closed.ppm")
            checked_px, cursor_delta = validate_closed_teardown(f5_raw, px0)
            print(f"[M23_QMP] Step 10 OK: teardown verified ({checked_px} exact desktop px, cursor_delta={cursor_delta})")

            send_serial("ci-exit\n")
            rc = proc.wait(timeout=20.0)
            if rc != 33:
                raise RuntimeError(f"Expected isa-debug-exit rc=33, got {rc}")
            print("[M23_QMP] PASS: all 6 screendumps, mouse/key routing, z-order, occlusion, focus transfer, and exit=33 verified")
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
            if args.log:
                os.makedirs(os.path.dirname(os.path.abspath(args.log)), exist_ok=True)
                with open(args.log, "wb") as lfh:
                    lfh.write(b"".join(log_chunks))


def main() -> int:
    ap = argparse.ArgumentParser(description="Apex OS Milestone 23 QMP multi-window GUI input harness")
    ap.add_argument("--self-test", action="store_true", help="Run synthetic negative PPM self-tests")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--iso", default="build/amd64/apex_os64.iso")
    ap.add_argument("--disk", default="build/amd64/apex_disk64.img")
    ap.add_argument("--log", default="build/amd64/qemu_m23_serial.log")
    ap.add_argument("--out-dir", default="build/amd64")
    ap.add_argument("--timeout", type=float, default=120.0)
    args = ap.parse_args()
    if args.self_test:
        return run_self_test()
    return run_live(args)


if __name__ == "__main__":
    sys.exit(main())
