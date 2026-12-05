#!/usr/bin/env python3
"""
tools/run_m21_qmp.py — Serial-synced headless QEMU QMP & persistence harness
for Auberon-OS Milestone 21 (hardened in Milestone 22: Integrated Application
Workflow: XXD.EXE -> redirected pipe -> writable FAT32 -> Ring 3 GUI summary ->
full-frame desktop teardown restoration -> fresh-boot persistence verification).

Pure Python 3 standard library only (zero PIL/ImageMagick/numpy dependencies).
No sleep-based screenshot synchronization: every QMP command waits for an
exact guest serial milestone marker.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import queue
import socket
import subprocess
import sys
import tempfile
import threading
import time

SCREEN_W = 800
SCREEN_H = 600
SCREEN_PX = SCREEN_W * SCREEN_H

# Window (100, 80, 600, 420) with 5px drop shadow -> outer footprint (100..704, 80..504)
BOX_WINDOW_OUTER   = (100, 80, 705, 505)   # 605 x 425 = 257,125 px (chrome + client + drop shadow)
BOX_TASKBAR_TABS   = (88, 570, 640, 600)   # 552 x 30  = 16,560 px (taskbar window tab strip)
# Client origin (106, 107), size 588x387 (x=106..693, y=107..493)
BOX_CLIENT         = (106, 107, 694, 494)
BOX_BANNER         = (150, 145, 650, 210)  # inside client (24..564, 24..116) = screen (130..670, 131..223)
BOX_SWATCH_A       = (150, 260, 360, 325)  # inside client (24..276, 140..232) = screen (130..382, 247..339)
BOX_SWATCH_B       = (440, 260, 650, 325)  # inside client (312..564, 140..232) = screen (418..670, 247..339)
BOX_BG_TL          = (112, 113, 124, 125)  # client (6..18, 6..18)
BOX_BG_BR          = (670, 472, 684, 486)  # client (564..578, 365..379)
BOX_TEXT           = (138, 362, 520, 452)  # encloses all 3 DejaVu Sans 13px summary lines
BOX_HEX            = (138, 426, 460, 452)  # encloses line 3 (live captured XXD.EXE hex output)
BOX_DESKTOP_CORNER = (0, 0, 80, 16)        # outside window chrome & desktop icons

STATE0_COLORS = {
    "banner":   (0x18, 0xA8, 0x58),
    "swatch_a": (0x20, 0xC0, 0xD8),
    "swatch_b": (0xE8, 0xB0, 0x18),
    "bg_tl":    (0x16, 0x22, 0x38),
    "bg_br":    (0x16, 0x22, 0x38),
}

STATE1_COLORS = {
    "banner":   (0x28, 0x68, 0xE0),
    "swatch_a": (0x98, 0x48, 0xE8),
    "swatch_b": (0xE8, 0x58, 0x38),
    "bg_tl":    (0x14, 0x2E, 0x28),
    "bg_br":    (0x14, 0x2E, 0x28),
}

ALL_WINDOW_COLORS = frozenset(STATE0_COLORS.values()) | frozenset(STATE1_COLORS.values())

MIN_LAUNCH_DELTA = 200000
MIN_CLIENT_DELTA = 180000
MIN_TEXT_DELTA   = 1000

# Canonical SHA-256 expectations for persisted FAT32 workflow files
M21_EXPECTED_HASHES = {
    "M21OUT.TXT": ("204",  "8a949b268c821971aef07da6a12afe657158beec695304b87c34869d9ca20320"),
    "M21BIG.TXT": ("4352", "bcd10c06a71d420b7265a26b6738195ee416a53355d4267e50a04a64a1d302e0"),
    "M21IN.BIN":  ("1024", "c8d93d2928ef076d2ad606a6bd8f8dc2bba712bf1401cefebcca8d0496060871"),
    "M21INJ.TXT": ("16",   "d73ecb5acd9ca3630b54319356854b786f8276b3ab5753ca368bf4145592c160"),
}


def compute_expected_hashes() -> dict[str, tuple[int, str]]:
    m16_in = b"Auberon-OS M16!\nUnmodified xxd \nRing3 CRT test.\n"
    m21_in = b"".join(f"M21R{i:02d}_APEX_OK!\n".encode("ascii") for i in range(64))
    m21_inj = b"M21-INJ-SAFE-OK!"

    def xxd_fmt(data: bytes) -> bytes:
        rows = []
        for off in range(0, len(data), 16):
            ch = data[off:off + 16]
            hp = " ".join(f"{ch[i]:02x}{ch[i+1]:02x}" for i in range(0, 16, 2))
            asc = "".join(chr(b) if 0x20 <= b <= 0x7E else "." for b in ch)
            rows.append(f"{off:08x}: {hp}  {asc}\n")
        return "".join(rows).encode("ascii")

    items = {
        "M21OUT.TXT": xxd_fmt(m16_in),
        "M21BIG.TXT": xxd_fmt(m21_in),
        "M21IN.BIN":  m21_in,
        "M21INJ.TXT": m21_inj,
    }
    return {k: (len(v), hashlib.sha256(v).hexdigest()) for k, v in items.items()}


def parse_ppm_p6(raw: bytes) -> tuple[int, int, bytes]:
    """Parse a binary PPM P6 image strictly in pure Python."""
    tokens: list[bytes] = []
    pos = 0
    n = len(raw)
    while len(tokens) < 4:
        while pos < n and raw[pos] in (9, 10, 11, 12, 13, 32):
            pos += 1
        if pos >= n:
            raise ValueError("Truncated PPM header")
        if raw[pos] == ord("#"):
            while pos < n and raw[pos] != 10:
                pos += 1
            continue
        start = pos
        while pos < n and raw[pos] not in (9, 10, 11, 12, 13, 32, ord("#")):
            pos += 1
        tokens.append(raw[start:pos])
    if tokens[0] != b"P6":
        raise ValueError(f"Expected PPM P6 magic, got {tokens[0]!r}")
    w = int(tokens[1])
    h = int(tokens[2])
    maxval = int(tokens[3])
    if maxval != 255:
        raise ValueError(f"Expected PPM maxval 255, got {maxval}")
    if pos >= n or raw[pos] not in (9, 10, 11, 12, 13, 32):
        raise ValueError("Missing single whitespace delimiter after PPM maxval")
    pos += 1
    expected_bytes = w * h * 3
    pixels = raw[pos:]
    if len(pixels) != expected_bytes:
        raise ValueError(f"PPM payload length {len(pixels)} != expected {expected_bytes}")
    return w, h, pixels


def assert_solid_box(pixels: bytes, w: int, box: tuple[int, int, int, int],
                     rgb: tuple[int, int, int], label: str) -> None:
    x0, y0, x1, y1 = box
    r_exp, g_exp, b_exp = rgb
    row_exp = bytes((r_exp, g_exp, b_exp)) * (x1 - x0)
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        row = pixels[off:off + (x1 - x0) * 3]
        if row != row_exp:
            for dx in range(x1 - x0):
                px = row[dx * 3:dx * 3 + 3]
                if (px[0], px[1], px[2]) != rgb:
                    raise AssertionError(
                        f"{label}: pixel ({x0 + dx},{y}) got RGB{(px[0], px[1], px[2])}, expected {rgb}"
                    )


def count_bright_pixels(pixels: bytes, w: int, box: tuple[int, int, int, int], thresh: int = 180) -> int:
    x0, y0, x1, y1 = box
    cnt = 0
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        for _ in range(x1 - x0):
            if pixels[off] >= thresh and pixels[off + 1] >= thresh and pixels[off + 2] >= thresh:
                cnt += 1
            off += 3
    return cnt


def count_changed_pixels(p1: bytes, p2: bytes, w: int, box: tuple[int, int, int, int]) -> int:
    x0, y0, x1, y1 = box
    row_bytes = (x1 - x0) * 3
    changed = 0
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        if p1[off:off + row_bytes] == p2[off:off + row_bytes]:
            continue
        for dx in range(x1 - x0):
            po = off + dx * 3
            if p1[po] != p2[po] or p1[po + 1] != p2[po + 1] or p1[po + 2] != p2[po + 2]:
                changed += 1
    return changed


def first_diff_pixel(p1: bytes, p2: bytes, w: int,
                     box: tuple[int, int, int, int]) -> tuple[int, int, tuple[int, int, int], tuple[int, int, int]] | None:
    x0, y0, x1, y1 = box
    row_bytes = (x1 - x0) * 3
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        if p1[off:off + row_bytes] == p2[off:off + row_bytes]:
            continue
        for dx in range(x1 - x0):
            po = off + dx * 3
            c1 = (p1[po], p1[po + 1], p1[po + 2])
            c2 = (p2[po], p2[po + 1], p2[po + 2])
            if c1 != c2:
                return (x0 + dx, y, c1, c2)
    return None


def validate_desktop_baseline(raw: bytes, frame_name: str = "m21_frame0_desktop.ppm") -> tuple[int, int, bytes]:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (SCREEN_W, SCREEN_H):
        raise AssertionError(f"{frame_name}: expected {SCREEN_W}x{SCREEN_H}, got {w}x{h}")
    return w, h, px


def validate_frame_state(raw: bytes, colors: dict[str, tuple[int, int, int]],
                         frame_name: str, min_text_px: int,
                         min_hex_px: int) -> tuple[int, int, bytes, int, int]:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (SCREEN_W, SCREEN_H):
        raise AssertionError(f"{frame_name}: expected {SCREEN_W}x{SCREEN_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_BANNER,   colors["banner"],   f"{frame_name}.banner")
    assert_solid_box(px, w, BOX_SWATCH_A, colors["swatch_a"], f"{frame_name}.swatch_a")
    assert_solid_box(px, w, BOX_SWATCH_B, colors["swatch_b"], f"{frame_name}.swatch_b")
    assert_solid_box(px, w, BOX_BG_TL,    colors["bg_tl"],    f"{frame_name}.bg_tl")
    assert_solid_box(px, w, BOX_BG_BR,    colors["bg_br"],    f"{frame_name}.bg_br")
    bright_all = count_bright_pixels(px, w, BOX_TEXT)
    if bright_all < min_text_px:
        raise AssertionError(f"{frame_name}.text: expected >= {min_text_px} bright glyph px, got {bright_all}")
    bright_hex = count_bright_pixels(px, w, BOX_HEX)
    if bright_hex < min_hex_px:
        raise AssertionError(f"{frame_name}.hex_line: expected >= {min_hex_px} bright glyph px, got {bright_hex}")
    return w, h, px, bright_all, bright_hex


def validate_launch_delta(px0: bytes, px1: bytes, w: int) -> int:
    launch_delta = count_changed_pixels(px0, px1, w, BOX_WINDOW_OUTER)
    if launch_delta < MIN_LAUNCH_DELTA:
        raise AssertionError(
            f"launch_delta {launch_delta} < required {MIN_LAUNCH_DELTA} inside BOX_WINDOW_OUTER"
        )
    return launch_delta


def validate_pair_delta(px1: bytes, px2: bytes, w: int) -> tuple[int, int, int]:
    client_delta = count_changed_pixels(px1, px2, w, BOX_CLIENT)
    if client_delta < MIN_CLIENT_DELTA:
        raise AssertionError(f"client_delta {client_delta} < required {MIN_CLIENT_DELTA}")
    text_delta = count_changed_pixels(px1, px2, w, BOX_TEXT)
    if text_delta < MIN_TEXT_DELTA:
        raise AssertionError(f"text_delta {text_delta} < required {MIN_TEXT_DELTA}")
    corner_delta = count_changed_pixels(px1, px2, w, BOX_DESKTOP_CORNER)
    if corner_delta != 0:
        raise AssertionError(f"desktop_corner_delta {corner_delta} != 0 (paint leaked outside window)")
    return client_delta, text_delta, corner_delta


def validate_closed_frame(raw3: bytes, px0: bytes) -> dict[str, object]:
    """
    Verify deterministic full-frame desktop teardown after DestroyWindow:
      1. 0 diff across all 257,125 px of BOX_WINDOW_OUTER (chrome + client + 5px drop shadow)
      2. 0 diff across all 16,560 px of BOX_TASKBAR_TABS (taskbar window tab removed)
      3. 0 residual window palette pixels added inside BOX_WINDOW_OUTER
      4. 0 diff across the entire 800x600 (480,000 px) framebuffer vs pre-launch frame0
    """
    w, h, px3 = parse_ppm_p6(raw3)
    if (w, h) != (SCREEN_W, SCREEN_H):
        raise AssertionError(f"frame3: expected {SCREEN_W}x{SCREEN_H}, got {w}x{h}")
    if len(px0) != SCREEN_PX * 3:
        raise AssertionError(f"frame0: invalid pixel buffer length {len(px0)}")

    outer_px = (BOX_WINDOW_OUTER[2] - BOX_WINDOW_OUTER[0]) * (BOX_WINDOW_OUTER[3] - BOX_WINDOW_OUTER[1])
    taskbar_px = (BOX_TASKBAR_TABS[2] - BOX_TASKBAR_TABS[0]) * (BOX_TASKBAR_TABS[3] - BOX_TASKBAR_TABS[1])

    outer_diff = count_changed_pixels(px0, px3, w, BOX_WINDOW_OUTER)
    if outer_diff != 0:
        first = first_diff_pixel(px0, px3, w, BOX_WINDOW_OUTER)
        raise AssertionError(
            f"frame3: {outer_diff}/{outer_px} stale pixel(s) in BOX_WINDOW_OUTER; first={first}"
        )

    taskbar_diff = count_changed_pixels(px0, px3, w, BOX_TASKBAR_TABS)
    if taskbar_diff != 0:
        first = first_diff_pixel(px0, px3, w, BOX_TASKBAR_TABS)
        raise AssertionError(
            f"frame3: {taskbar_diff}/{taskbar_px} stale pixel(s) in BOX_TASKBAR_TABS; first={first}"
        )

    full_diff = 0 if px3 == px0 else count_changed_pixels(px0, px3, w, (0, 0, SCREEN_W, SCREEN_H))
    if full_diff != 0:
        first = first_diff_pixel(px0, px3, w, (0, 0, SCREEN_W, SCREEN_H))
        raise AssertionError(
            f"frame3: {full_diff}/{SCREEN_PX} pixel(s) differ from pre-launch frame0; first={first}"
        )

    off = (180 * w + 220) * 3
    sample = (px3[off], px3[off + 1], px3[off + 2])
    if sample in ALL_WINDOW_COLORS:
        orig = (px0[off], px0[off + 1], px0[off + 2])
        if sample != orig:
            raise AssertionError(f"frame3: stale M21 palette pixel {sample} at (220,180)")

    return {
        "outer_px": outer_px,
        "outer_diff": outer_diff,
        "taskbar_px": taskbar_px,
        "taskbar_diff": taskbar_diff,
        "full_px": SCREEN_PX,
        "full_diff": full_diff,
        "sample_rgb": sample,
    }


def _make_blank_desktop_ppm(desktop_rgb: tuple[int, int, int] = (10, 20, 36)) -> bytes:
    header = f"P6\n{SCREEN_W} {SCREEN_H}\n255\n".encode("ascii")
    return header + bytes(desktop_rgb) * SCREEN_PX


def _make_synthetic_ppm(colors: dict[str, tuple[int, int, int]], text_shift: int,
                        desktop_rgb: tuple[int, int, int] = (10, 20, 36),
                        draw_text: bool = True, draw_hex: bool = True) -> bytes:
    buf = bytearray(bytes(desktop_rgb) * SCREEN_PX)

    def fill(box: tuple[int, int, int, int], rgb: tuple[int, int, int]) -> None:
        x0, y0, x1, y1 = box
        row = bytes(rgb) * (x1 - x0)
        for y in range(y0, y1):
            off = (y * SCREEN_W + x0) * 3
            buf[off:off + len(row)] = row

    fill(BOX_WINDOW_OUTER, (0x08, 0x0C, 0x14))
    fill(BOX_CLIENT, colors["bg_tl"])
    fill((130, 131, 670, 223), colors["banner"])
    fill((130, 247, 382, 339), colors["swatch_a"])
    fill((418, 247, 670, 339), colors["swatch_b"])
    fill((88, 575, 208, 595), (0xC8, 0xD2, 0xE0))
    if draw_text:
        fill((150 + text_shift, 370, 310 + text_shift, 380), (255, 255, 255))
        fill((150 + text_shift, 400, 310 + text_shift, 410), (255, 255, 255))
    if draw_hex:
        fill((150 + text_shift, 432, 310 + text_shift, 442), (255, 255, 255))
    header = f"P6\n{SCREEN_W} {SCREEN_H}\n255\n".encode("ascii")
    return header + bytes(buf)


def _set_ppm_pixel(raw: bytes, x: int, y: int, rgb: tuple[int, int, int]) -> bytes:
    hdr_end = raw.index(b"\n255\n") + 5
    buf = bytearray(raw)
    off = hdr_end + (y * SCREEN_W + x) * 3
    buf[off:off + 3] = bytes(rgb)
    return bytes(buf)


def run_self_test() -> int:
    # Verify canonical SHA-256 table matches runtime generator
    comp = compute_expected_hashes()
    for name, (sz_s, sha_s) in M21_EXPECTED_HASHES.items():
        csz, csha = comp[name]
        assert str(csz) == sz_s and csha == sha_s, f"Hash constant mismatch for {name}"

    f0 = _make_blank_desktop_ppm()
    w, _, px0 = validate_desktop_baseline(f0, "synth0")
    f1 = _make_synthetic_ppm(STATE0_COLORS, 0)
    f2 = _make_synthetic_ppm(STATE1_COLORS, 12)
    _, _, px1, b1, h1 = validate_frame_state(f1, STATE0_COLORS, "synth1", 400, 150)
    _, _, px2, b2, h2 = validate_frame_state(f2, STATE1_COLORS, "synth2", 400, 150)
    ld = validate_launch_delta(px0, px1, w)
    cd, td, kd = validate_pair_delta(px1, px2, w)
    close_info = validate_closed_frame(f0, px0)
    assert close_info["outer_diff"] == 0 and close_info["taskbar_diff"] == 0 and close_info["full_diff"] == 0

    # 1. Wrong magic
    try:
        parse_ppm_p6(b"P3\n1 1\n255\n0 0 0")
        raise RuntimeError("M1 failed: P3 accepted")
    except ValueError:
        pass

    # 2. Truncated payload
    try:
        parse_ppm_p6(f1[:-17])
        raise RuntimeError("M2 failed: truncated PPM accepted")
    except ValueError:
        pass

    # 3. Single-channel RGB drift in banner
    bad = dict(STATE0_COLORS)
    bad["banner"] = (0x18, 0xA8, 0x59)
    try:
        validate_frame_state(_make_synthetic_ppm(bad, 0), STATE0_COLORS, "bad_rgb", 400, 150)
        raise RuntimeError("M3 failed: RGB drift accepted")
    except AssertionError:
        pass

    # 4. Missing live XXD hex line
    try:
        validate_frame_state(_make_synthetic_ppm(STATE0_COLORS, 0, draw_hex=False),
                             STATE0_COLORS, "no_hex", 400, 150)
        raise RuntimeError("M4 failed: missing XXD hex line accepted")
    except AssertionError:
        pass

    # 5. Identical frame2 (zero input delta)
    try:
        validate_pair_delta(px1, px1, w)
        raise RuntimeError("M5 failed: zero delta accepted")
    except AssertionError:
        pass

    # 6. Paint leak into desktop corner
    f2_leak = _make_synthetic_ppm(STATE1_COLORS, 12, desktop_rgb=(0x88, 0x11, 0x22))
    _, _, px2_leak, _, _ = validate_frame_state(f2_leak, STATE1_COLORS, "leak", 400, 150)
    try:
        validate_pair_delta(px1, px2_leak, w)
        raise RuntimeError("M6 failed: desktop corner leak accepted")
    except AssertionError:
        pass

    # 7. Single stale drop-shadow pixel inside BOX_WINDOW_OUTER (not at legacy (220,180))
    f3_shadow = _set_ppm_pixel(f0, 703, 503, (0x08, 0x0C, 0x14))
    try:
        validate_closed_frame(f3_shadow, px0)
        raise RuntimeError("M7 failed: stale BOX_WINDOW_OUTER pixel accepted")
    except AssertionError:
        pass

    # 8. Single stale taskbar tab pixel inside BOX_TASKBAR_TABS
    f3_tab = _set_ppm_pixel(f0, 140, 585, (0xC8, 0xD2, 0xE0))
    try:
        validate_closed_frame(f3_tab, px0)
        raise RuntimeError("M8 failed: stale BOX_TASKBAR_TABS pixel accepted")
    except AssertionError:
        pass

    print(
        f"[M21_QMP_SELF_TEST] PASS (8/8 negative PPM/pixel mutations rejected; "
        f"launch_delta={ld} synth_bright={b1}/{b2} hex={h1}/{h2} "
        f"client_delta={cd} text_delta={td} corner_delta={kd} "
        f"outer_px={close_info['outer_px']} taskbar_px={close_info['taskbar_px']} full_px={close_info['full_px']})"
    )
    return 0


class QmpClient:
    def __init__(self, sock_path: str, timeout: float = 15.0) -> None:
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.settimeout(timeout)
        deadline = time.monotonic() + timeout
        while True:
            try:
                self.sock.connect(sock_path)
                break
            except OSError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.05)
        self.buf = b""
        greeting = self._read_json()
        if "QMP" not in greeting:
            raise RuntimeError(f"Unexpected QMP greeting: {greeting!r}")
        self.execute("qmp_capabilities")

    def _read_json(self) -> dict:
        while b"\n" not in self.buf:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise EOFError("QMP socket closed unexpectedly")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return json.loads(line.decode("utf-8"))

    def execute(self, cmd: str, arguments: dict | None = None) -> dict:
        payload: dict = {"execute": cmd}
        if arguments is not None:
            payload["arguments"] = arguments
        self.sock.sendall((json.dumps(payload) + "\n").encode("utf-8"))
        while True:
            msg = self._read_json()
            if "event" in msg:
                continue
            if "error" in msg:
                raise RuntimeError(f"QMP {cmd} failed: {msg['error']}")
            if "return" in msg:
                return msg["return"]

    def close(self) -> None:
        self.sock.close()


def _spawn_serial_reader(proc: subprocess.Popen, log_path: str,
                         line_q: queue.Queue[str | None]) -> threading.Thread:
    def _reader() -> None:
        assert proc.stdout is not None
        with open(log_path, "wb") as lf:
            pending = b""
            while True:
                ch = proc.stdout.read(256)
                if not ch:
                    if pending:
                        line_q.put(pending.decode("utf-8", errors="replace").rstrip("\r\n"))
                    break
                lf.write(ch)
                lf.flush()
                pending += ch
                while b"\n" in pending:
                    ln, pending = pending.split(b"\n", 1)
                    line_q.put(ln.decode("utf-8", errors="replace").rstrip("\r\n"))
        line_q.put(None)

    t = threading.Thread(target=_reader, daemon=True)
    t.start()
    return t


def run_live_gui(args: argparse.Namespace) -> int:
    iso_path = os.path.abspath(args.iso)
    disk_path = os.path.abspath(args.disk)
    out_dir = os.path.abspath(args.out_dir)
    log_path = os.path.abspath(args.log)
    os.makedirs(out_dir, exist_ok=True)
    os.makedirs(os.path.dirname(log_path), exist_ok=True)

    f0_path = os.path.join(out_dir, "m21_frame0_desktop.ppm")
    f1_path = os.path.join(out_dir, "m21_frame1.ppm")
    f2_path = os.path.join(out_dir, "m21_frame2.ppm")
    f3_path = os.path.join(out_dir, "m21_frame3_closed.ppm")
    for p in (f0_path, f1_path, f2_path, f3_path):
        if os.path.exists(p):
            os.remove(p)

    sock_dir = tempfile.mkdtemp(prefix="apex_m21_qmp_")
    sock_path = os.path.join(sock_dir, "qmp.sock")
    cmd = [
        "qemu-system-x86_64",
        "-M", "pc",
        "-cpu", "qemu64",
        "-m", "256",
        "-display", "none",
        "-vga", "std",
        "-boot", "d",
        "-cdrom", iso_path,
        "-drive", f"file={disk_path},format=raw,if=ide,index=0",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        "-qmp", f"unix:{sock_path},server,nowait",
        "-serial", "stdio",
    ]
    print("[M21_QMP] Launching Boot 1 headless QEMU (-display none -vga std -qmp unix:...):")
    print("  " + " ".join(cmd))

    line_q: queue.Queue[str | None] = queue.Queue()
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        bufsize=0,
    )
    t = _spawn_serial_reader(proc, log_path, line_q)
    deadline = time.monotonic() + float(args.timeout)
    seen_video = False

    def wait_for(needle: str) -> str:
        nonlocal seen_video
        while True:
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"Timed out waiting for serial marker: {needle!r}")
            try:
                line = line_q.get(timeout=min(rem, 1.0))
            except queue.Empty:
                if proc.poll() is not None:
                    raise RuntimeError(f"QEMU exited early (rc={proc.returncode}) before {needle!r}")
                continue
            if line is None:
                raise RuntimeError(f"Serial EOF before marker: {needle!r}")
            if "BGA 800x600x32" in line:
                seen_video = True
            if any(k in line for k in ("[M21_", "[EXTM21", "VIDE064", "VIDEO64", "[CI64]", "USER32.DLL", "GDI32.DLL", "XXD.EXE", "STOP:")):
                print("  " + line)
            if needle in line:
                return line
            if "FAIL" not in needle and "STOP:" not in needle:
                if any(f in line for f in ("[EXTM21] FAIL", "[EXTM21_64] FAIL", "*** STOP:", "DOUBLE KERNEL EXCEPTION")):
                    drain_end = time.monotonic() + 0.5
                    while time.monotonic() < drain_end:
                        try:
                            extra = line_q.get(timeout=0.1)
                        except queue.Empty:
                            break
                        if extra is None:
                            break
                        if any(k in extra for k in ("[M21_", "[EXTM21", "[CI64]", "STOP:")):
                            print("  " + extra)
                    raise RuntimeError(f"Guest failure before {needle!r}: {line}")

    qmp: QmpClient | None = None
    try:
        wait_for("[PHASE 8 AMD64 GRAPHICAL SERVER READY]")
        if not seen_video:
            raise RuntimeError("BGA 800x600x32 linear framebuffer was not initialized")

        qmp = QmpClient(sock_path)
        qmp.execute("screendump", {"filename": f0_path})
        raw0 = open(f0_path, "rb").read()
        w, _, px0 = validate_desktop_baseline(raw0, "m21_frame0_desktop.ppm")
        f0_sha = hashlib.sha256(px0).hexdigest()[:16]
        print(f"[M21_QMP] frame0 captured: 800x600 P6 pre-launch desktop baseline (sha256={f0_sha}...)")

        assert proc.stdin is not None
        proc.stdin.write(b"extm21\n")
        proc.stdin.flush()

        wait_for("[M21_PAINTED]")
        qmp.execute("screendump", {"filename": f1_path})
        raw1 = open(f1_path, "rb").read()
        _, _, px1, br1, hx1 = validate_frame_state(raw1, STATE0_COLORS, "m21_frame1.ppm", 400, 150)
        ld = validate_launch_delta(px0, px1, w)
        print(
            f"[M21_QMP] frame1 verified: 800x600 P6, exact RGB regions, "
            f"launch_delta={ld}, text_bright_px={br1}, hex_bright_px={hx1}"
        )

        qmp.execute("send-key", {"keys": [{"type": "qcode", "data": "ret"}]})
        wait_for("[M21_INPUT_ACK]")
        qmp.execute("screendump", {"filename": f2_path})
        raw2 = open(f2_path, "rb").read()
        _, _, px2, br2, hx2 = validate_frame_state(raw2, STATE1_COLORS, "m21_frame2.ppm", 400, 150)
        cd, td, kd = validate_pair_delta(px1, px2, w)
        print(
            f"[M21_QMP] frame2 verified: 800x600 P6, exact RGB regions, "
            f"text_bright_px={br2}, hex_bright_px={hx2}, client_delta={cd}, text_delta={td}, desktop_corner_delta={kd}"
        )

        qmp.execute("send-key", {"keys": [{"type": "qcode", "data": "esc"}]})
        wait_for("[EXTM21_64] Integrated XXD+FAT32+GUI workflow PASS (0 leaked windows, 0 leaked gdi, 0 leaked handles, 0 leaked pages)")
        qmp.execute("screendump", {"filename": f3_path})
        raw3 = open(f3_path, "rb").read()
        cinfo = validate_closed_frame(raw3, px0)
        print(
            f"[M21_QMP] frame3 verified: exact desktop restore vs frame0 "
            f"(outer_diff={cinfo['outer_diff']}/{cinfo['outer_px']}, "
            f"taskbar_diff={cinfo['taskbar_diff']}/{cinfo['taskbar_px']}, "
            f"full_diff={cinfo['full_diff']}/{cinfo['full_px']}, "
            f"sample_220_180={cinfo['sample_rgb']})"
        )

        proc.stdin.write(b"ci-exit\n")
        proc.stdin.flush()
        wait_for("[CI64] Guest completion signal: PASS (isa-debug-exit=33)")

        rc = proc.wait(timeout=10.0)
        if rc != 33:
            raise RuntimeError(f"Expected QEMU isa-debug-exit code 33, got {rc}")
        t.join(timeout=2.0)

        print(
            f"[M21_QMP] PASS: frame0/frame1/frame2/frame3 exact RGB, delta & bit-exact teardown verified "
            f"(launch_delta={ld}, changed_client_px={cd}, text_delta={td}, desktop_corner_delta={kd}, "
            f"full_teardown_diff={cinfo['full_diff']}/{cinfo['full_px']}, exit={rc})"
        )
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
        try:
            if os.path.exists(sock_path):
                os.remove(sock_path)
            os.rmdir(sock_dir)
        except OSError:
            pass


def run_verify_persist(args: argparse.Namespace) -> int:
    iso_path = os.path.abspath(args.iso)
    disk_path = os.path.abspath(args.disk)
    log_path = os.path.abspath(args.log)
    os.makedirs(os.path.dirname(log_path), exist_ok=True)

    cmd = [
        "qemu-system-x86_64",
        "-M", "pc",
        "-cpu", "qemu64",
        "-m", "256",
        "-display", "none",
        "-vga", "none",
        "-boot", "d",
        "-cdrom", iso_path,
        "-drive", f"file={disk_path},format=raw,if=ide,index=0",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        "-serial", "stdio",
    ]
    print("[M21_PERSIST] Launching Boot 2 fresh-boot persistence check:")
    print("  " + " ".join(cmd))

    line_q: queue.Queue[str | None] = queue.Queue()
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        bufsize=0,
    )
    t = _spawn_serial_reader(proc, log_path, line_q)
    deadline = time.monotonic() + float(args.timeout)

    def wait_for(needle: str) -> str:
        while True:
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"Timed out waiting for Boot 2 marker: {needle!r}")
            try:
                line = line_q.get(timeout=min(rem, 1.0))
            except queue.Empty:
                if proc.poll() is not None:
                    raise RuntimeError(f"QEMU Boot 2 exited early (rc={proc.returncode}) before {needle!r}")
                continue
            if line is None:
                raise RuntimeError(f"Serial EOF on Boot 2 before marker: {needle!r}")
            if any(k in line for k in ("[EXTM21", "[CI64]", "STOP:")):
                print("  " + line)
            if needle in line:
                return line
            if "FAIL" not in needle and "STOP:" not in needle:
                if any(f in line for f in ("[EXTM21] FAIL", "[EXTM21_64] FAIL", "*** STOP:", "DOUBLE KERNEL EXCEPTION")):
                    drain_end = time.monotonic() + 0.5
                    while time.monotonic() < drain_end:
                        try:
                            extra = line_q.get(timeout=0.1)
                        except queue.Empty:
                            break
                        if extra is None:
                            break
                        if any(k in extra for k in ("[EXTM21", "[CI64]", "STOP:")):
                            print("  " + extra)
                    raise RuntimeError(f"Guest Boot 2 failure before {needle!r}: {line}")

    try:
        wait_for("[PHASE 8 AMD64 GRAPHICAL SERVER READY]")
        assert proc.stdin is not None
        proc.stdin.write(b"extm21-verify\n")
        proc.stdin.flush()

        wait_for("[EXTM21_PERSIST] Fresh-boot XXD workflow persistence PASS (M21OUT=204B, M21BIG=4352B, M21IN=1024B, M21INJ=16B)")
        wait_for("[EXTM21_64] Fresh-boot XXD workflow persistence PASS (0 leaked handles, 0 leaked pages)")

        proc.stdin.write(b"ci-exit\n")
        proc.stdin.flush()
        wait_for("[CI64] Guest completion signal: PASS (isa-debug-exit=33)")

        rc = proc.wait(timeout=10.0)
        if rc != 33:
            raise RuntimeError(f"Expected Boot 2 isa-debug-exit code 33, got {rc}")
        t.join(timeout=2.0)
        print(f"[M21_PERSIST] PASS: fresh-boot XXD workflow persistence verified (exit={rc}).")
        return 0
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5.0)


def main() -> int:
    ap = argparse.ArgumentParser(description="Auberon-OS Milestone 21/22 QMP & persistence harness")
    ap.add_argument("--self-test", action="store_true", help="Run pure-Python PPM P6 & hash negative self-test (8/8)")
    ap.add_argument("--verify-persist", action="store_true", help="Run Boot 2 fresh-boot FAT32 persistence verification")
    ap.add_argument("--print-hashes", action="store_true", help="Print canonical NAME SIZE SHA256 lines")
    ap.add_argument("--iso", help="Path to amd64 Multiboot ISO")
    ap.add_argument("--disk", help="Path to writable copy of apex_disk64.img")
    ap.add_argument("--log", default="build/amd64/qemu_m21_serial.log", help="Output serial log path")
    ap.add_argument("--out-dir", default="build/amd64", help="Directory for captured PPM P6 screenshots")
    ap.add_argument("--timeout", type=int, default=180, help="Overall deadline in seconds")
    args = ap.parse_args()

    if args.print_hashes:
        for name, (sz, sha) in compute_expected_hashes().items():
            print(f"{name} {sz} {sha}")
        return 0
    if args.self_test:
        return run_self_test()
    if not args.iso or not args.disk:
        ap.error("--iso and --disk are required unless --self-test or --print-hashes is specified")
    if args.verify_persist:
        return run_verify_persist(args)
    return run_live_gui(args)


if __name__ == "__main__":
    sys.exit(main())
