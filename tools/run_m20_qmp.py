#!/usr/bin/env python3
"""
Auberon-OS — Milestone 20 Serial-Synced Headless QMP GUI Harness
Pure Python stdlib (zero PIL / ImageMagick dependencies).

Drives QEMU with:
  -display none -vga std -qmp unix:<sock>,server,nowait -serial stdio
and synchronizes strictly on serial markers (zero sleep-based screenshot waits):
  1. Wait for [PHASE 8 AMD64 GRAPHICAL SERVER READY] -> send 'extm20\\n'
  2. Wait for [M20_PAINTED] -> QMP screendump m20_frame1.ppm -> assert exact RGB regions + glyphs
  3. QMP send-key ret -> wait for [M20_INPUT_ACK] -> QMP screendump m20_frame2.ppm -> assert exact RGB + delta
  4. QMP send-key esc -> wait for [EXTM20_64] ... PASS -> QMP screendump m20_frame3_closed.ppm -> assert teardown
  5. Send 'ci-exit\\n' -> assert isa-debug-exit code 33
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

# Window: (x=120, y=90, w=560, h=380) -> Client: (cx=126, cy=117, cw=548, ch=347)
CLIENT_X0, CLIENT_Y0 = 126, 117
CLIENT_X1, CLIENT_Y1 = 126 + 548, 117 + 347

# Sample boxes strictly inside drawn rects (clear of borders and text)
BOX_BANNER = (180, 160, 620, 220)   # client (54..494, 43..103) inside (24..524, 24..124)
BOX_SWATCH_A = (170, 285, 330, 345) # client (44..204, 168..228) inside (24..224, 148..248)
BOX_SWATCH_B = (420, 285, 550, 345) # client (294..424, 168..228) inside (248..448, 148..248)
BOX_BG_TL = (132, 123, 146, 137)    # client (6..20, 6..20)
BOX_BG_BR = (654, 442, 668, 456)    # client (528..542, 325..339)
BOX_TEXT = (164, 384, 520, 416)     # client (38..394, 267..299) around TextOutW(40, 272)
BOX_DESKTOP_CORNER = (0, 0, 80, 16) # well outside window chrome & icons

STATE0_COLORS = {
    "banner":   (0x20, 0x60, 0xE0),
    "swatch_a": (0xE0, 0x30, 0x30),
    "swatch_b": (0xF0, 0xB0, 0x10),
    "bg_tl":    (0x18, 0x24, 0x3C),
    "bg_br":    (0x18, 0x24, 0x3C),
}

STATE1_COLORS = {
    "banner":   (0x18, 0xB8, 0x58),
    "swatch_a": (0x20, 0xD0, 0xD0),
    "swatch_b": (0xA8, 0x38, 0xE8),
    "bg_tl":    (0x14, 0x2E, 0x20),
    "bg_br":    (0x14, 0x2E, 0x20),
}


def parse_ppm_p6(raw: bytes) -> tuple[int, int, bytes]:
    """Parse a binary PPM P6 image strictly in pure Python."""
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
        raise ValueError("Missing single whitespace byte after PPM maxval")
    pos += 1
    w = int(tokens[1])
    h = int(tokens[2])
    maxval = int(tokens[3])
    if maxval != 255:
        raise ValueError(f"Expected PPM maxval 255, got {maxval}")
    pixels = raw[pos:]
    expected_len = w * h * 3
    if len(pixels) != expected_len:
        raise ValueError(f"PPM payload length mismatch: expected {expected_len}, got {len(pixels)}")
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
    changed = 0
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        for _ in range(x1 - x0):
            if p1[off] != p2[off] or p1[off + 1] != p2[off + 1] or p1[off + 2] != p2[off + 2]:
                changed += 1
            off += 3
    return changed


def validate_frame_state(raw: bytes, colors: dict[str, tuple[int, int, int]],
                         frame_name: str, min_text_px: int) -> tuple[int, int, bytes, int]:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"{frame_name}: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_BANNER,   colors["banner"],   f"{frame_name}.banner")
    assert_solid_box(px, w, BOX_SWATCH_A, colors["swatch_a"], f"{frame_name}.swatch_a")
    assert_solid_box(px, w, BOX_SWATCH_B, colors["swatch_b"], f"{frame_name}.swatch_b")
    assert_solid_box(px, w, BOX_BG_TL,    colors["bg_tl"],    f"{frame_name}.bg_tl")
    assert_solid_box(px, w, BOX_BG_BR,    colors["bg_br"],    f"{frame_name}.bg_br")
    bright = count_bright_pixels(px, w, BOX_TEXT)
    if bright < min_text_px:
        raise AssertionError(f"{frame_name}.text: expected >= {min_text_px} bright glyph pixels, got {bright}")
    return w, h, px, bright


def validate_pair_delta(px1: bytes, px2: bytes, w: int) -> tuple[int, int, int]:
    client_delta = count_changed_pixels(px1, px2, w, (CLIENT_X0, CLIENT_Y0, CLIENT_X1, CLIENT_Y1))
    text_delta = count_changed_pixels(px1, px2, w, BOX_TEXT)
    corner_delta = count_changed_pixels(px1, px2, w, BOX_DESKTOP_CORNER)
    if client_delta < 150000:
        raise AssertionError(f"Expected >= 150000 changed client pixels, got {client_delta}")
    if text_delta < 50:
        raise AssertionError(f"Expected >= 50 changed text pixels, got {text_delta}")
    if corner_delta != 0:
        raise AssertionError(f"Expected 0 changed desktop corner pixels, got {corner_delta}")
    return client_delta, text_delta, corner_delta


def validate_closed_frame(raw: bytes) -> tuple[int, int, int]:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"frame3: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    sample = get_rgb(px, w, 200, 180)
    if sample == STATE1_COLORS["banner"] or sample == STATE0_COLORS["banner"]:
        raise AssertionError(f"frame3: window banner color {sample} still visible after DestroyWindow")
    return sample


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


def _make_synthetic_ppm(colors: dict[str, tuple[int, int, int]], text_x_off: int,
                        desktop_rgb: tuple[int, int, int] = (0x22, 0x33, 0x44)) -> bytes:
    buf = bytearray(bytes(desktop_rgb) * (EXPECTED_W * EXPECTED_H))

    def fill(x0: int, y0: int, x1: int, y1: int, rgb: tuple[int, int, int]) -> None:
        row = bytes(rgb) * (x1 - x0)
        for y in range(y0, y1):
            off = (y * EXPECTED_W + x0) * 3
            buf[off : off + len(row)] = row

    fill(CLIENT_X0, CLIENT_Y0, CLIENT_X1, CLIENT_Y1, colors["bg_tl"])
    fill(150, 141, 650, 241, colors["banner"])
    fill(150, 265, 350, 365, colors["swatch_a"])
    fill(374, 265, 574, 365, colors["swatch_b"])
    fill(170 + text_x_off, 390, 210 + text_x_off, 400, (0xFF, 0xFF, 0xFF))
    header = f"P6\n# synthetic test\n{EXPECTED_W} {EXPECTED_H}\n255\n".encode("ascii")
    return header + bytes(buf)


def run_self_test() -> int:
    f1 = _make_synthetic_ppm(STATE0_COLORS, 0)
    f2 = _make_synthetic_ppm(STATE1_COLORS, 10)
    f3 = f"P6\n{EXPECTED_W} {EXPECTED_H}\n255\n".encode("ascii") + bytes((0x22, 0x33, 0x44)) * (EXPECTED_W * EXPECTED_H)

    w, _, px1, b1 = validate_frame_state(f1, STATE0_COLORS, "synth1", 50)
    _, _, px2, b2 = validate_frame_state(f2, STATE1_COLORS, "synth2", 50)
    cd, td, kd = validate_pair_delta(px1, px2, w)
    validate_closed_frame(f3)

    # 1. Wrong magic rejected
    try:
        parse_ppm_p6(b"P3\n800 600\n255\n" + px1)
        raise RuntimeError("P3 magic was not rejected")
    except ValueError:
        pass

    # 2. Truncated PPM rejected
    try:
        parse_ppm_p6(f1[:-3])
        raise RuntimeError("truncated PPM was not rejected")
    except ValueError:
        pass

    # 3. Wrong banner RGB rejected
    bad_colors = dict(STATE0_COLORS)
    bad_colors["banner"] = (0x20, 0x60, 0xE1)
    try:
        validate_frame_state(_make_synthetic_ppm(bad_colors, 0), STATE0_COLORS, "bad_rgb", 50)
        raise RuntimeError("wrong banner RGB was not rejected")
    except AssertionError:
        pass

    # 4. Zero pixel delta rejected
    try:
        validate_pair_delta(px1, px1, w)
        raise RuntimeError("zero pixel delta was not rejected")
    except AssertionError:
        pass

    # 5. Desktop outside-window pixel leak rejected
    f2_leak = _make_synthetic_ppm(STATE1_COLORS, 10, desktop_rgb=(0x99, 0x00, 0x00))
    _, _, px2_leak, _ = validate_frame_state(f2_leak, STATE1_COLORS, "leak", 50)
    try:
        validate_pair_delta(px1, px2_leak, w)
        raise RuntimeError("outside-window mutation was not rejected")
    except AssertionError:
        pass

    # 6. Residual window after close rejected
    try:
        validate_closed_frame(f2)
        raise RuntimeError("unclosed window frame was not rejected")
    except AssertionError:
        pass

    print(
        f"[M20_QMP_SELF_TEST] PASS (6/6 negative PPM/pixel mutations rejected; "
        f"synth_bright={b1}/{b2} client_delta={cd} text_delta={td} corner_delta={kd})"
    )
    return 0


def run_live(args: argparse.Namespace) -> int:
    iso_path = os.path.abspath(args.iso)
    disk_path = os.path.abspath(args.disk)
    log_path = os.path.abspath(args.log)
    out_dir = os.path.abspath(args.out_dir)
    os.makedirs(out_dir, exist_ok=True)
    os.makedirs(os.path.dirname(log_path), exist_ok=True)

    f1_path = os.path.join(out_dir, "m20_frame1.ppm")
    f2_path = os.path.join(out_dir, "m20_frame2.ppm")
    f3_path = os.path.join(out_dir, "m20_frame3_closed.ppm")
    for p in (f1_path, f2_path, f3_path):
        if os.path.exists(p):
            os.remove(p)

    sock_dir = tempfile.mkdtemp(prefix="apex_m20_qmp_")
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
    print("[M20_QMP] Launching headless QEMU (-display none -vga std -qmp unix:...):")
    print("  " + " ".join(cmd))

    line_q: queue.Queue[str | None] = queue.Queue()
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        bufsize=0,
    )

    def reader() -> None:
        assert proc.stdout is not None
        buf = bytearray()
        with open(log_path, "wb") as lf:
            while True:
                chunk = proc.stdout.read(256)
                if not chunk:
                    if buf:
                        line_q.put(buf.decode("utf-8", errors="replace"))
                    line_q.put(None)
                    return
                lf.write(chunk)
                lf.flush()
                buf.extend(chunk)
                while True:
                    nl = buf.find(b"\n")
                    if nl < 0:
                        break
                    line = bytes(buf[:nl]).decode("utf-8", errors="replace").rstrip("\r")
                    del buf[: nl + 1]
                    line_q.put(line)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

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
                    raise RuntimeError(f"QEMU exited early (rc={proc.returncode}) while waiting for {needle!r}")
                continue
            if line is None:
                raise EOFError(f"Serial stream ended while waiting for {needle!r}")
            if "[VIDEO64] BGA 800x600x32" in line:
                seen_video = True
                print("  " + line)
            elif any(tag in line for tag in ("[M20_", "[EXTM20", "[LDR64]", "[CI64]", "STOP:", "FAIL:")):
                print("  " + line)
            if needle in line:
                return line

    qmp: QmpClient | None = None
    try:
        wait_for("[PHASE 8 AMD64 GRAPHICAL SERVER READY]")
        if not seen_video:
            raise RuntimeError("BGA 800x600x32 linear framebuffer was not initialized")
        assert proc.stdin is not None
        proc.stdin.write(b"extm20\n")
        proc.stdin.flush()

        wait_for("[M20_PAINTED]")
        qmp = QmpClient(sock_path)
        qmp.execute("screendump", {"filename": f1_path})
        with open(f1_path, "rb") as f:
            raw1 = f.read()
        w, _, px1, bright1 = validate_frame_state(raw1, STATE0_COLORS, "m20_frame1.ppm", 40)
        print(f"[M20_QMP] frame1 verified: 800x600 P6, exact RGB regions, text_bright_px={bright1}")

        qmp.execute("send-key", {"keys": [{"type": "qcode", "data": "ret"}]})
        wait_for("[M20_INPUT_ACK]")
        qmp.execute("screendump", {"filename": f2_path})
        with open(f2_path, "rb") as f:
            raw2 = f.read()
        _, _, px2, bright2 = validate_frame_state(raw2, STATE1_COLORS, "m20_frame2.ppm", 60)
        cd, td, kd = validate_pair_delta(px1, px2, w)
        print(
            f"[M20_QMP] frame2 verified: 800x600 P6, exact RGB regions, "
            f"text_bright_px={bright2}, client_delta={cd}, text_delta={td}, desktop_corner_delta={kd}"
        )

        qmp.execute("send-key", {"keys": [{"type": "qcode", "data": "esc"}]})
        wait_for("[EXTM20_64] External Ring 3 GUI PASS (0 leaked windows, 0 leaked gdi, 0 leaked pages)")
        qmp.execute("screendump", {"filename": f3_path})
        with open(f3_path, "rb") as f:
            raw3 = f.read()
        post_rgb = validate_closed_frame(raw3)
        print(f"[M20_QMP] frame3 verified: window torn down, desktop restored at (200,180)={post_rgb}")

        proc.stdin.write(b"ci-exit\n")
        proc.stdin.flush()
        wait_for("[CI64] Guest completion signal: PASS (isa-debug-exit=33)")

        rc = proc.wait(timeout=10.0)
        if rc != 33:
            raise RuntimeError(f"Expected QEMU isa-debug-exit code 33, got {rc}")
        t.join(timeout=2.0)

        print(
            f"[M20_QMP] PASS: frame1/frame2/frame3 exact RGB & pixel delta verified "
            f"(changed_client_px={cd}, text_delta={td}, desktop_corner_delta={kd}, exit={rc})"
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


def main() -> int:
    ap = argparse.ArgumentParser(description="Auberon-OS Milestone 20 QMP GUI harness")
    ap.add_argument("--self-test", action="store_true", help="Run pure-Python PPM P6 negative self-test")
    ap.add_argument("--iso", help="Path to amd64 Multiboot ISO")
    ap.add_argument("--disk", help="Path to writable copy of apex_disk64.img")
    ap.add_argument("--log", default="build/amd64/qemu_m20_serial.log", help="Output serial log path")
    ap.add_argument("--out-dir", default="build/amd64", help="Directory for captured PPM P6 screenshots")
    ap.add_argument("--timeout", type=int, default=120, help="Overall deadline in seconds")
    args = ap.parse_args()
    if args.self_test:
        return run_self_test()
    if not args.iso or not args.disk:
        ap.error("--iso and --disk are required unless --self-test is specified")
    return run_live(args)


if __name__ == "__main__":
    sys.exit(main())
