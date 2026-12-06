#!/usr/bin/env python3
r"""
Apex OS — Milestone 28 Dual-Boot Desktop-Launched External App QMP & Oracle Harness
Pure Python stdlib (zero PIL / ImageMagick dependencies).

Drives QEMU headless with `-display none -vga std -boot d -qmp unix:<sock>,server,nowait -serial stdio`:
  Boot 1 (fresh temporary copy of apex_disk64.img):
    - Enters real interactive desktop shell (`gui`), skips OOBE (`esc`), clicks Logon window
    - Captures `m28_b1_frame0_desktop.ppm` (800x600 baseline with File Explorer + Task Manager)
    - Clicks APEX Start button -> captures `m28_b1_frame1_startmenu.ppm` (>20,000 px delta)
    - Clicks "Doc Studio (PE64)" -> launches external MinGW-w64 `\APEX\EXTM28.EXE`
    - Captures `m28_b1_frame2_app_idle.ppm` (steel-blue DIB swatch, dark-slate stage tiles, row 0 selected)
    - Clicks LISTBOX row 1 (`GFM+ZLIB+XXD`), clicks EDIT box, types `m28ok` via sync QMP key events,
      clicks "Run Pipeline" (MD2HTML --github -> MINIGZIP -c -6 -> MINIGZIP -d -c -> XXD -l 48)
    - Captures `m28_b1_frame3_processed.ppm` (teal swatch, 3x emerald stage tiles, row 1 selected, EDIT delta)
    - Clicks "Save C:\\M28" -> captures `m28_b1_frame4_saved.ppm` (emerald swatch)
    - Clicks "Bad Input" -> captures `m28_b1_frame5_error.ppm` (crimson swatch, stage 0 crimson)
    - Clicks window `[X]` -> returns to live desktop -> captures `m28_b1_frame6_restored.ppm`
      (FULL-FRAME 800x600 cursor-aware bit-exact match vs `frame0`!)
    - Clicks Start -> "Probe Missing App" (`\APEX\NOAPP.EXE`) -> captures `m28_b1_frame6b_missing_err.ppm`
      (verifies error line delta in File Explorer window + desktop still alive + 0 leaks)
    - Clicks Start -> "Exit to Serial" -> `ci-exit` (isa-debug-exit=33)

  Boot 2 (cold boot of fresh kernel against the SAME mutated disk image):
    - Enters interactive desktop shell (`gui`), skips OOBE, clicks Logon
    - Captures `m28_b2_frame0_desktop.ppm`
    - Clicks Start -> "Doc Studio (PE64)" -> re-launches `\APEX\EXTM28.EXE` from desktop shell
    - Clicks "Reopen Saved" -> verifies C:\M28\* CRCs & restores preset + `m28ok` tag
    - Captures `m28_b2_frame1_reopened.ppm` (gold swatch, 3x emerald stage tiles, row 1 selected, EDIT delta)
    - Clicks pure Ring 3 "Close" button -> returns to live desktop -> captures `m28_b2_frame2_restored.ppm`
      (FULL-FRAME 800x600 cursor-aware bit-exact match vs Boot 2 `frame0`!)
    - Clicks Start -> "Exit to Serial" -> `ci-exit` (isa-debug-exit=33)

  Independent Host Verification (after Boot 2 exits):
    - Extracts MBR partition 1 (`offset=1048576`) and runs rootless `fsck.fat -n` (zero errors)
    - Extracts `::/M28/{DOC.HTM,DOC.GZ,HDR.HEX,NOTE.TXT,STATE.TXT}` via `mcopy`
    - Compiles pinned unmodified upstream `md4c v0.6.0`, `zlib v1.3.2` (`-DOS_CODE=10` & default OS=3),
      and `vim v9.1.1616` `xxd` with native host `gcc` and asserts byte-for-byte SHA-256 parity,
      Python `gzip.decompress()` interoperability, single-byte header offset 9 diff (`0x0A` vs `0x03`),
      exact `NOTE.TXT` (`preset=1 tag=m28ok\n`), and `STATE.TXT` CRC-32 manifest parity.
"""
from __future__ import annotations

import argparse
import gzip
import hashlib
import json
import os
import queue
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import zlib
from pathlib import Path

EXPECTED_W = 800
EXPECTED_H = 600
ORIGIN_X = 400
ORIGIN_Y = 300
MAX_REL_STEP = 60
PART_OFFSET = 1048576  # 1 MiB MBR partition offset in apex_disk64.img

EXPECTED_TAG = "m28ok"
EXPECTED_NOTE = f"preset=1 tag={EXPECTED_TAG}\n".encode("ascii")

# Desktop shell coordinates (800x600x32, taskbar y=570..599, 8-item Start menu my=336..570)
PT_LOGON        = (400, 260)
PT_START_BTN    = (42, 585)
PT_MENU_EXTM28  = (120, 495)
PT_MENU_MISSING = (120, 523)
PT_MENU_EXIT    = (120, 551)

BOX_START_MENU  = (4, 336, 214, 570)
BOX_WEXP_LINE3  = (48, 104, 388, 128)

# EXTM28.EXE coordinates (outer 60,48,660,468 -> client origin 66,75 size 648x435)
PT_WIN_CLOSE    = (707, 60)
PT_LB_ROW1      = (160, 190)
PT_EDIT_TAG     = (200, 273)
PT_BTN_RUN      = (140, 328)
PT_BTN_SAVE     = (268, 328)
PT_BTN_REOPEN   = (396, 328)
PT_BTN_BAD      = (522, 328)
PT_BTN_CLOSE    = (642, 328)

# Solid interior sample boxes (generous margin clear of borders, text, and cursor)
BOX_SWATCH      = (534, 101, 682, 157)
BOX_STAGE_MD4C  = (526, 183, 566, 199)
BOX_STAGE_ZLIB  = (588, 183, 628, 199)
BOX_STAGE_XXD   = (650, 183, 690, 199)
BOX_LB_ROW0     = (260, 166, 334, 178)
BOX_LB_ROW1     = (260, 184, 334, 196)
BOX_EDIT_TEXT   = (84, 261, 180, 285)

# Exact RGB colors matching apps/ext_compat/ext_m28.c and base/subsys/user32_pe64.c
COL_SW_IDLE      = (0x28, 0x58, 0x98)
COL_SW_PROCESSED = (0x10, 0xB8, 0x90)
COL_SW_SAVED     = (0x20, 0xC8, 0x58)
COL_SW_ERROR     = (0xDC, 0x28, 0x38)
COL_SW_REOPENED  = (0xF0, 0xB8, 0x18)
COL_STAGE_IDLE   = (0x24, 0x30, 0x44)
COL_STAGE_OK     = (0x20, 0xC8, 0x58)
COL_STAGE_ERR    = (0xDC, 0x28, 0x38)
COL_LB_BLUE      = (0x1C, 0x64, 0xD0)
COL_LB_WHITE     = (0xFF, 0xFF, 0xFF)

ZLIB_SRCS = [
    "test/minigzip.c",
    "adler32.c",
    "compress.c",
    "crc32.c",
    "deflate.c",
    "gzclose.c",
    "gzlib.c",
    "gzread.c",
    "gzwrite.c",
    "infback.c",
    "inffast.c",
    "inflate.c",
    "inftrees.c",
    "trees.c",
    "uncompr.c",
    "zutil.c",
]

MD4C_SRCS = [
    "src/md4c.c",
    "src/md4c-html.c",
    "src/entity.c",
    "md2html/cmdline.c",
    "md2html/md2html.c",
]


def cursor_box(pt: tuple[int, int]) -> tuple[int, int, int, int]:
    return (pt[0] - 1, pt[1] - 1, pt[0] + 11, pt[1] + 13)


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def crc32_hex(data: bytes) -> str:
    return f"{zlib.crc32(data) & 0xFFFFFFFF:08X}"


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


def validate_start_menu(raw: bytes, px_desk: bytes) -> tuple[bytes, int]:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"startmenu: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    delta = count_changed_box(px, px_desk, w, BOX_START_MENU)
    if delta < 20000:
        raise AssertionError(f"startmenu: expected >= 20000 changed px in Start menu rect, got {delta}")
    return px, delta


def validate_app_idle(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"app_idle: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_SWATCH,     COL_SW_IDLE,    "app_idle.swatch_steel")
    assert_solid_box(px, w, BOX_STAGE_MD4C, COL_STAGE_IDLE, "app_idle.stage_md4c_idle")
    assert_solid_box(px, w, BOX_STAGE_ZLIB, COL_STAGE_IDLE, "app_idle.stage_zlib_idle")
    assert_solid_box(px, w, BOX_STAGE_XXD,  COL_STAGE_IDLE, "app_idle.stage_xxd_idle")
    assert_solid_box(px, w, BOX_LB_ROW0,    COL_LB_BLUE,    "app_idle.lb_row0_selected")
    assert_solid_box(px, w, BOX_LB_ROW1,    COL_LB_WHITE,   "app_idle.lb_row1_unselected")
    return px


def validate_processed(raw: bytes, px_idle: bytes) -> tuple[bytes, int]:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"processed: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_SWATCH,     COL_SW_PROCESSED, "processed.swatch_teal")
    assert_solid_box(px, w, BOX_STAGE_MD4C, COL_STAGE_OK,     "processed.stage_md4c_ok")
    assert_solid_box(px, w, BOX_STAGE_ZLIB, COL_STAGE_OK,     "processed.stage_zlib_ok")
    assert_solid_box(px, w, BOX_STAGE_XXD,  COL_STAGE_OK,     "processed.stage_xxd_ok")
    assert_solid_box(px, w, BOX_LB_ROW0,    COL_LB_WHITE,     "processed.lb_row0_unselected")
    assert_solid_box(px, w, BOX_LB_ROW1,    COL_LB_BLUE,      "processed.lb_row1_selected")
    edit_delta = count_changed_box(px, px_idle, w, BOX_EDIT_TEXT)
    if edit_delta < 20:
        raise AssertionError(f"processed: expected >= 20 changed EDIT glyph px vs idle, got {edit_delta}")
    return px, edit_delta


def validate_saved(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"saved: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_SWATCH,     COL_SW_SAVED, "saved.swatch_emerald")
    assert_solid_box(px, w, BOX_STAGE_MD4C, COL_STAGE_OK, "saved.stage_md4c_ok")
    assert_solid_box(px, w, BOX_STAGE_ZLIB, COL_STAGE_OK, "saved.stage_zlib_ok")
    assert_solid_box(px, w, BOX_STAGE_XXD,  COL_STAGE_OK, "saved.stage_xxd_ok")
    return px


def validate_error(raw: bytes) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"error: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_SWATCH,     COL_SW_ERROR,  "error.swatch_crimson")
    assert_solid_box(px, w, BOX_STAGE_MD4C, COL_STAGE_ERR, "error.stage_md4c_err")
    assert_solid_box(px, w, BOX_STAGE_ZLIB, COL_STAGE_OK,  "error.stage_zlib_preserved")
    assert_solid_box(px, w, BOX_STAGE_XXD,  COL_STAGE_OK,  "error.stage_xxd_preserved")
    return px


def validate_reopened(raw: bytes, px_idle_b2: bytes) -> tuple[bytes, int]:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"reopened: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    assert_solid_box(px, w, BOX_SWATCH,     COL_SW_REOPENED, "reopened.swatch_gold")
    assert_solid_box(px, w, BOX_STAGE_MD4C, COL_STAGE_OK,    "reopened.stage_md4c_ok")
    assert_solid_box(px, w, BOX_STAGE_ZLIB, COL_STAGE_OK,    "reopened.stage_zlib_ok")
    assert_solid_box(px, w, BOX_STAGE_XXD,  COL_STAGE_OK,    "reopened.stage_xxd_ok")
    assert_solid_box(px, w, BOX_LB_ROW0,    COL_LB_WHITE,    "reopened.lb_row0_unselected")
    assert_solid_box(px, w, BOX_LB_ROW1,    COL_LB_BLUE,     "reopened.lb_row1_restored")
    edit_delta = count_changed_box(px, px_idle_b2, w, BOX_EDIT_TEXT)
    if edit_delta < 20:
        raise AssertionError(f"reopened: expected >= 20 restored EDIT glyph px vs idle, got {edit_delta}")
    return px, edit_delta


def validate_desktop_restored(raw: bytes, px_base: bytes,
                              start_pt: tuple[int, int], end_pt: tuple[int, int],
                              label: str) -> tuple[int, int]:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"{label}: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    c_start = cursor_box(start_pt)
    c_end = cursor_box(end_pt)
    checked = 0
    for y in range(h):
        row_off = y * w * 3
        row_end = row_off + w * 3
        if px[row_off:row_end] == px_base[row_off:row_end]:
            checked += w
            continue
        for x in range(w):
            if _in_box(x, y, c_start) or _in_box(x, y, c_end):
                continue
            off = (y * w + x) * 3
            if px[off] != px_base[off] or px[off + 1] != px_base[off + 1] or px[off + 2] != px_base[off + 2]:
                raise AssertionError(
                    f"{label}: non-cursor desktop restore mismatch at ({x},{y}): "
                    f"got {(px[off], px[off+1], px[off+2])}, expected {(px_base[off], px_base[off+1], px_base[off+2])}"
                )
            checked += 1
    end_cursor_diff = count_changed_box(px, px_base, w, c_end)
    if end_cursor_diff < 10:
        raise AssertionError(
            f"{label}: expected >= 10 cursor sprite delta px at {end_pt}, got {end_cursor_diff}"
        )
    return checked, end_cursor_diff


def validate_missing_err_frame(raw: bytes, px_restored: bytes) -> int:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"missing_err: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    delta = count_changed_box(px, px_restored, w, BOX_WEXP_LINE3)
    if delta < 40:
        raise AssertionError(
            f"missing_err: expected >= 40 changed px in File Explorer status line 3, got {delta}"
        )
    return delta


def verify_state_manifest(state_bytes: bytes, files: dict[str, bytes]) -> str:
    expected_order = ["DOC.HTM", "DOC.GZ", "HDR.HEX", "NOTE.TXT"]
    lines = state_bytes.decode("ascii").splitlines()
    if len(lines) != len(expected_order):
        raise AssertionError(f"STATE.TXT line count mismatch: expected {len(expected_order)}, got {len(lines)}")
    for line, name in zip(lines, expected_order):
        parts = line.split(" ")
        if len(parts) != 3 or parts[0] != name:
            raise AssertionError(f"STATE.TXT malformed entry {line!r}, expected {name}")
        sz = int(parts[1])
        crc = parts[2].upper()
        data = files[name]
        if sz != len(data):
            raise AssertionError(f"STATE.TXT size mismatch for {name}: manifest={sz}, actual={len(data)}")
        actual_crc = crc32_hex(data)
        if crc != actual_crc:
            raise AssertionError(f"STATE.TXT CRC mismatch for {name}: manifest={crc}, actual={actual_crc}")
    return crc32_hex(state_bytes)


def verify_gzip_os_code_diff(guest_gz: bytes, linux_os3_gz: bytes, expected_plain: bytes) -> None:
    if len(guest_gz) < 18 or len(guest_gz) != len(linux_os3_gz):
        raise AssertionError(
            f"DOC.GZ length mismatch vs Linux OS_CODE=3 (guest={len(guest_gz)}, linux={len(linux_os3_gz)})"
        )
    if guest_gz[:3] != b"\x1f\x8b\x08":
        raise AssertionError(f"DOC.GZ invalid RFC 1952 magic {guest_gz[:3].hex()}")
    if guest_gz[9] != 0x0A or linux_os3_gz[9] != 0x03:
        raise AssertionError(
            f"DOC.GZ unexpected OS byte (guest=0x{guest_gz[9]:02x}, linux=0x{linux_os3_gz[9]:02x})"
        )
    if guest_gz[:9] != linux_os3_gz[:9] or guest_gz[10:] != linux_os3_gz[10:]:
        raise AssertionError("DOC.GZ differs from Linux OS_CODE=3 outside header byte 9")
    plain = gzip.decompress(guest_gz)
    if plain != expected_plain:
        raise AssertionError("Python gzip.decompress(DOC.GZ) mismatch vs DOC.HTM")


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


class QmpClient:
    def __init__(self, sock_path: str, timeout: float = 20.0) -> None:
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

    def screendump(self, out_path: str) -> bytes:
        self.execute("screendump", {"filename": out_path})
        return Path(out_path).read_bytes()

    def tap_key(self, qcode: str, delay: float = 0.03) -> None:
        self.execute("input-send-event", {"events": [build_key_event(qcode, True)]})
        time.sleep(delay)
        self.execute("input-send-event", {"events": [build_key_event(qcode, False)]})
        time.sleep(delay)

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
        time.sleep(0.045)
        self.qmp.execute("input-send-event", {
            "events": [{"type": "btn", "data": {"down": False, "button": button}}]
        })
        time.sleep(0.045)


class QemuSession:
    def __init__(self, qemu: str, iso: str, disk: str, log_path: str, timeout: float, label: str) -> None:
        self.qemu = qemu
        self.iso = iso
        self.disk = disk
        self.log_path = log_path
        self.timeout = timeout
        self.label = label
        self.tmpd = tempfile.mkdtemp(prefix=f"apex_m28_{label}_")
        self.sock_path = os.path.join(self.tmpd, "qmp.sock")
        self.proc: subprocess.Popen[bytes] | None = None
        self.qmp: QmpClient | None = None
        self.chunks: list[bytes] = []
        self.text_buf = ""
        self.scan_pos = 0
        self.q: queue.Queue[bytes | None] = queue.Queue()
        self.rt: threading.Thread | None = None

    def start(self) -> None:
        cmd = build_qemu_cmd(self.qemu, self.iso, self.disk, self.sock_path)
        print(f"[M28_QMP:{self.label}] Launching: " + " ".join(cmd), flush=True)
        self.proc = subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0
        )

        def _reader() -> None:
            assert self.proc and self.proc.stdout
            try:
                while True:
                    chunk = self.proc.stdout.read(1024)
                    if not chunk:
                        break
                    self.chunks.append(chunk)
                    self.q.put(chunk)
            finally:
                self.q.put(None)

        self.rt = threading.Thread(target=_reader, daemon=True)
        self.rt.start()

        deadline = time.monotonic() + 15.0
        while not os.path.exists(self.sock_path):
            if self.proc.poll() is not None:
                raise RuntimeError(f"{self.label}: QEMU exited early with code {self.proc.returncode}")
            if time.monotonic() > deadline:
                raise TimeoutError(f"{self.label}: timed out waiting for QMP socket")
            time.sleep(0.05)
        self.qmp = QmpClient(self.sock_path, timeout=20.0)

    def send_serial(self, text: str) -> None:
        assert self.proc and self.proc.stdin
        self.proc.stdin.write(text.encode("ascii"))
        self.proc.stdin.flush()

    def wait_for(self, needle: str, timeout: float | None = None) -> str:
        tlim = self.timeout if timeout is None else timeout
        deadline = time.monotonic() + tlim
        while True:
            idx = self.text_buf.find(needle, self.scan_pos)
            if idx != -1:
                eol = self.text_buf.find("\n", idx)
                end = (eol + 1) if eol != -1 else (idx + len(needle))
                self.scan_pos = idx + len(needle)
                return self.text_buf[idx:end].strip()
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"{self.label}: timed out after {tlim:.1f}s waiting for {needle!r}")
            try:
                item = self.q.get(timeout=min(0.25, rem))
            except queue.Empty:
                if self.proc and self.proc.poll() is not None:
                    raise RuntimeError(
                        f"{self.label}: QEMU exited ({self.proc.returncode}) while waiting for {needle!r}"
                    )
                continue
            if item is None:
                raise EOFError(f"{self.label}: serial stream ended before {needle!r}")
            self.text_buf += item.decode("latin-1", errors="replace").replace("\r", "")

    def finish(self, failed: bool) -> int:
        rc = -1
        try:
            if self.qmp is not None:
                try:
                    self.qmp.close()
                except Exception:
                    pass
            if self.proc is not None:
                if not failed:
                    try:
                        rc = self.proc.wait(timeout=15.0)
                    except subprocess.TimeoutExpired:
                        self.proc.kill()
                        rc = self.proc.wait(timeout=5.0)
                else:
                    self.proc.kill()
                    rc = self.proc.wait(timeout=5.0)
            if self.rt is not None:
                self.rt.join(timeout=2.0)
            raw = b"".join(self.chunks)
            if self.log_path:
                os.makedirs(os.path.dirname(os.path.abspath(self.log_path)), exist_ok=True)
                Path(self.log_path).write_bytes(raw)
            if failed:
                tail = raw.decode("latin-1", errors="replace").replace("\r", "").splitlines()[-45:]
                sys.stderr.write(f"[M28_QMP:{self.label}] Serial tail ({len(raw)} B):\n")
                for ln in tail:
                    sys.stderr.write(f"  | {ln}\n")
                sys.stderr.flush()
        finally:
            shutil.rmtree(self.tmpd, ignore_errors=True)
        return rc


def enter_desktop_from_prompt(sess: QemuSession) -> MouseDriver:
    assert sess.qmp is not None
    sess.wait_for("apex64-krnl>")
    sess.send_serial("gui\n")
    sess.wait_for("[OOBE] WELCOME_READY", timeout=30.0)
    sess.qmp.tap_key("esc")
    sess.wait_for("[SHELL] LOGON_READY", timeout=20.0)
    mouse = MouseDriver(sess.qmp, ORIGIN_X, ORIGIN_Y)
    mouse.click(*PT_LOGON)
    sess.wait_for("[SHELL] READY wnd=2", timeout=20.0)
    # Kernel calls Ps2ResetMousePosition(400, 300) right before emitting [SHELL] READY wnd=2
    mouse.x = ORIGIN_X
    mouse.y = ORIGIN_Y
    time.sleep(0.08)
    return mouse


def verify_disk_and_host_oracles(disk_path: Path, repo_root: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="apex_m28_oracle_") as td:
        tdp = Path(td)
        # 1. Rootless fsck.fat -n on MBR partition 1 (offset 1 MiB)
        part_img = tdp / "part1.img"
        with disk_path.open("rb") as src, part_img.open("wb") as dst:
            src.seek(PART_OFFSET)
            shutil.copyfileobj(src, dst, 1024 * 1024)
        fsck_bin = shutil.which("fsck.fat") or "/usr/sbin/fsck.fat"
        fsck_res = subprocess.run([fsck_bin, "-n", str(part_img)], capture_output=True, text=True)
        if fsck_res.returncode != 0:
            raise AssertionError(
                f"fsck.fat -n failed (rc={fsck_res.returncode}):\n{fsck_res.stdout}\n{fsck_res.stderr}"
            )
        fsck_summary = [ln.strip() for ln in fsck_res.stdout.splitlines() if "files," in ln]
        print(f"[M28_FSCK] PASS ({fsck_summary[-1] if fsck_summary else 'clean'})", flush=True)

        # 2. Extract C:\M28\* via mcopy
        names = ["DOC.HTM", "DOC.GZ", "HDR.HEX", "NOTE.TXT", "STATE.TXT"]
        extracted: dict[str, bytes] = {}
        for nm in names:
            dst = tdp / nm
            r = subprocess.run(
                ["mcopy", "-o", "-i", f"{disk_path}@@{PART_OFFSET}", f"::/M28/{nm}", str(dst)],
                capture_output=True,
                text=True,
            )
            if r.returncode != 0 or not dst.is_file():
                raise AssertionError(f"mcopy failed for ::/M28/{nm}: {r.stderr.strip()}")
            extracted[nm] = dst.read_bytes()

        # 3. Verify NOTE.TXT exact typed content + STATE.TXT manifest CRCs
        if extracted["NOTE.TXT"] != EXPECTED_NOTE:
            raise AssertionError(
                f"NOTE.TXT mismatch: got {extracted['NOTE.TXT']!r}, expected {EXPECTED_NOTE!r}"
            )
        state_crc = verify_state_manifest(extracted["STATE.TXT"], extracted)

        # 4. Compile exact pinned unmodified upstream sources with native host gcc
        md4c_dir = repo_root / "third_party" / "md4c"
        zlib_dir = repo_root / "third_party" / "zlib"
        xxd_src  = repo_root / "third_party" / "xxd" / "xxd.c"
        doc_fix  = repo_root / "apps" / "ext_compat" / "m27_doc.md"
        for req in (md4c_dir / "md2html" / "md2html.c", zlib_dir / "test" / "minigzip.c", xxd_src, doc_fix):
            if not req.is_file():
                raise AssertionError(f"Missing oracle source/fixture: {req}")

        md2html_bin = tdp / "md2html_host"
        mgz_os10_bin = tdp / "minigzip_os10"
        mgz_os3_bin = tdp / "minigzip_os3"
        xxd_bin = tdp / "xxd_host"

        subprocess.run(
            ["gcc", "-O2", "-DNDEBUG", "-DMD4C_USE_UTF8",
             "-DMD_VERSION_MAJOR=0", "-DMD_VERSION_MINOR=6", "-DMD_VERSION_RELEASE=0",
             f"-I{md4c_dir / 'src'}", f"-I{md4c_dir / 'md2html'}"]
            + [str(md4c_dir / s) for s in MD4C_SRCS]
            + ["-o", str(md2html_bin)],
            check=True,
        )
        for out_bin, extra_defs in ((mgz_os10_bin, ["-DOS_CODE=10"]), (mgz_os3_bin, [])):
            subprocess.run(
                ["gcc", "-O2", "-DNDEBUG", "-DHAVE_UNISTD_H", f"-I{zlib_dir}"]
                + extra_defs
                + [str(zlib_dir / s) for s in ZLIB_SRCS]
                + ["-o", str(out_bin)],
                check=True,
            )
        subprocess.run(["gcc", "-O2", str(xxd_src), "-o", str(xxd_bin)], check=True)

        doc_bytes = doc_fix.read_bytes()
        exp_htm = subprocess.run([str(md2html_bin), "--github"], input=doc_bytes, capture_output=True, check=True).stdout
        exp_gz10 = subprocess.run([str(mgz_os10_bin), "-c", "-6"], input=exp_htm, capture_output=True, check=True).stdout
        exp_gz3 = subprocess.run([str(mgz_os3_bin), "-c", "-6"], input=exp_htm, capture_output=True, check=True).stdout
        exp_hex = subprocess.run([str(xxd_bin), "-l", "48"], input=exp_htm, capture_output=True, check=True).stdout

        for nm, oracle in (("DOC.HTM", exp_htm), ("DOC.GZ", exp_gz10), ("HDR.HEX", exp_hex)):
            if extracted[nm] != oracle:
                raise AssertionError(
                    f"Oracle mismatch for {nm}: guest={len(extracted[nm])}B "
                    f"sha={sha256_hex(extracted[nm])[:16]} vs oracle={len(oracle)}B sha={sha256_hex(oracle)[:16]}"
                )
        verify_gzip_os_code_diff(extracted["DOC.GZ"], exp_gz3, exp_htm)

        print(
            f"[M28_ORACLE] PASS: 5/5 desktop-saved C:\\M28 artifacts verified "
            f"(DOC.HTM={len(exp_htm)}B:{crc32_hex(exp_htm)}, DOC.GZ={len(exp_gz10)}B:{crc32_hex(exp_gz10)} os=10/3-diff=1B, "
            f"HDR.HEX={len(exp_hex)}B:{crc32_hex(exp_hex)}, NOTE.TXT={len(EXPECTED_NOTE)}B exact, "
            f"STATE.TXT crc={state_crc})",
            flush=True,
        )


def _synth_ppm(base_rgb: tuple[int, int, int],
               rects: list[tuple[tuple[int, int, int, int], tuple[int, int, int]]]) -> bytes:
    buf = bytearray(bytes(base_rgb) * (EXPECTED_W * EXPECTED_H))
    for (x0, y0, x1, y1), rgb in rects:
        row = bytes(rgb) * (x1 - x0)
        for y in range(y0, y1):
            off = (y * EXPECTED_W + x0) * 3
            buf[off : off + len(row)] = row
    return f"P6\n{EXPECTED_W} {EXPECTED_H}\n255\n".encode("ascii") + bytes(buf)


def _idle_rects() -> list[tuple[tuple[int, int, int, int], tuple[int, int, int]]]:
    return [
        (BOX_SWATCH, COL_SW_IDLE),
        (BOX_STAGE_MD4C, COL_STAGE_IDLE),
        (BOX_STAGE_ZLIB, COL_STAGE_IDLE),
        (BOX_STAGE_XXD, COL_STAGE_IDLE),
        (BOX_LB_ROW0, COL_LB_BLUE),
        (BOX_LB_ROW1, COL_LB_WHITE),
        (BOX_EDIT_TEXT, COL_LB_WHITE),
    ]


def run_self_test() -> int:
    desk = (0x1B, 0x26, 0x3B)
    f0 = _synth_ppm(desk, [((ORIGIN_X, ORIGIN_Y, ORIGIN_X + 6, ORIGIN_Y + 6), (0xFF, 0xFF, 0xFF))])
    _, _, px0 = parse_ppm_p6(f0)

    f1 = _synth_ppm(desk, [(BOX_START_MENU, (0x33, 0x41, 0x55))])
    f2 = _synth_ppm(desk, _idle_rects())
    px2 = validate_app_idle(f2)

    proc_rects = [
        (BOX_SWATCH, COL_SW_PROCESSED),
        (BOX_STAGE_MD4C, COL_STAGE_OK),
        (BOX_STAGE_ZLIB, COL_STAGE_OK),
        (BOX_STAGE_XXD, COL_STAGE_OK),
        (BOX_LB_ROW0, COL_LB_WHITE),
        (BOX_LB_ROW1, COL_LB_BLUE),
        (BOX_EDIT_TEXT, COL_LB_WHITE),
        ((90, 266, 130, 276), (0x10, 0x10, 0x10)),
    ]
    f3 = _synth_ppm(desk, proc_rects)
    f4 = _synth_ppm(desk, proc_rects + [(BOX_SWATCH, COL_SW_SAVED)])
    f5 = _synth_ppm(desk, proc_rects + [(BOX_SWATCH, COL_SW_ERROR), (BOX_STAGE_MD4C, COL_STAGE_ERR)])
    f6 = _synth_ppm(desk, [((PT_WIN_CLOSE[0], PT_WIN_CLOSE[1], PT_WIN_CLOSE[0] + 6, PT_WIN_CLOSE[1] + 6), (0xFF, 0xFF, 0xFF))])
    f6b = _synth_ppm(desk, [
        ((PT_MENU_MISSING[0], PT_MENU_MISSING[1], PT_MENU_MISSING[0] + 6, PT_MENU_MISSING[1] + 6), (0xFF, 0xFF, 0xFF)),
        ((56, 110, 140, 118), (0xE0, 0x40, 0x40)),
    ])
    f7 = _synth_ppm(desk, proc_rects + [(BOX_SWATCH, COL_SW_REOPENED)])

    _, sm_d = validate_start_menu(f1, px0)
    assert sm_d >= 20000
    _, ed_d = validate_processed(f3, px2)
    assert ed_d >= 20
    validate_saved(f4)
    validate_error(f5)
    chk, cd = validate_desktop_restored(f6, px0, (ORIGIN_X, ORIGIN_Y), PT_WIN_CLOSE, "st_f6")
    assert chk >= 479664 and cd == 36
    _, _, px6 = parse_ppm_p6(f6)
    assert validate_missing_err_frame(f6b, px6) >= 40
    _, rd = validate_reopened(f7, px2)
    assert rd >= 20

    # Positive oracle helpers check
    plain = b"<h1>Apex M28</h1>\n"
    gz3 = bytearray(gzip.compress(plain, compresslevel=6, mtime=0))
    gz3[9] = 0x03
    gz10 = bytearray(gz3)
    gz10[9] = 0x0A
    verify_gzip_os_code_diff(bytes(gz10), bytes(gz3), plain)
    files_ok = {
        "DOC.HTM": plain,
        "DOC.GZ": bytes(gz10),
        "HDR.HEX": b"00000000: 3c68 313e\n",
        "NOTE.TXT": EXPECTED_NOTE,
    }
    state_ok = "".join(f"{k} {len(v)} {crc32_hex(v)}\n" for k, v in files_ok.items()).encode("ascii")
    verify_state_manifest(state_ok, files_ok)

    rejected = 0

    def expect_fail(fn, name: str) -> None:
        nonlocal rejected
        try:
            fn()
        except (AssertionError, ValueError):
            rejected += 1
            return
        raise RuntimeError(f"M28 self-test mutation was NOT rejected: {name}")

    # 1. Wrong PPM magic
    expect_fail(lambda: parse_ppm_p6(b"P3\n800 600\n255\n" + px0), "wrong_magic")
    # 2. Start menu failed to open (unchanged desktop)
    expect_fail(lambda: validate_start_menu(f0, px0), "start_menu_not_opened")
    # 3. Idle app swatch wrong color
    expect_fail(lambda: validate_app_idle(_synth_ppm(desk, _idle_rects() + [(BOX_SWATCH, COL_SW_SAVED)])), "idle_swatch_wrong")
    # 4. Stage badge stuck idle after Run Pipeline
    expect_fail(lambda: validate_processed(_synth_ppm(desk, proc_rects + [(BOX_STAGE_ZLIB, COL_STAGE_IDLE)]), px2), "stage_stuck_idle")
    # 5. LISTBOX row 1 highlight missing after Run Pipeline
    expect_fail(lambda: validate_processed(_synth_ppm(desk, proc_rects + [(BOX_LB_ROW1, COL_LB_WHITE)]), px2), "listbox_row1_missing")
    # 6. EDIT glyph delta missing (typed tag never drawn)
    expect_fail(lambda: validate_processed(_synth_ppm(desk, proc_rects + [(BOX_EDIT_TEXT, COL_LB_WHITE)]), px2), "edit_text_delta_missing")
    # 7. Bad input error swatch stayed emerald instead of crimson
    expect_fail(lambda: validate_error(f4), "error_swatch_missing")
    # 8. Boot 2 reopened swatch stayed teal instead of gold
    expect_fail(lambda: validate_reopened(f3, px2), "reopen_swatch_not_gold")
    # 9. Non-cursor ghost pixel left on desktop after closing EXTM28.EXE
    bad_f6 = _synth_ppm(desk, [
        ((PT_WIN_CLOSE[0], PT_WIN_CLOSE[1], PT_WIN_CLOSE[0] + 6, PT_WIN_CLOSE[1] + 6), (0xFF, 0xFF, 0xFF)),
        ((200, 200, 201, 201), (0xFF, 0x00, 0x00)),
    ])
    expect_fail(lambda: validate_desktop_restored(bad_f6, px0, (ORIGIN_X, ORIGIN_Y), PT_WIN_CLOSE, "bad_f6"), "ghost_pixel_on_teardown")
    # 10. Tampered STATE.TXT CRC-32 / gzip OS byte
    bad_state = state_ok.replace(crc32_hex(plain).encode("ascii"), b"DEADBEEF")
    expect_fail(lambda: verify_state_manifest(bad_state, files_ok), "state_crc_tampered")

    sample_cmd = build_qemu_cmd("qemu-system-x86_64", "a.iso", "a.img", "/tmp/q.sock")
    if "-boot" not in sample_cmd or sample_cmd[sample_cmd.index("-boot") + 1] != "d":
        raise RuntimeError(f"M28 QEMU command missing '-boot d': {sample_cmd!r}")

    if rejected != 10:
        raise RuntimeError(f"Expected 10 rejected mutations, got {rejected}")
    print("[M28_QMP_SELF_TEST] PASS (10/10 negative PPM & oracle mutations rejected)")
    return 0


def run_live(args: argparse.Namespace) -> int:
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    work_dir = Path(tempfile.mkdtemp(prefix="apex_m28_disk_"))
    work_disk = work_dir / "m28_work_disk.img"
    shutil.copy2(args.disk, work_disk)

    try:
        # ---- BOOT 1: Launch EXTM28.EXE from Start menu, run pipeline, save, error, return, probe missing ----
        b1 = QemuSession(args.qemu, args.iso, str(work_disk), args.log_b1, args.timeout, "boot1")
        b1_failed = True
        try:
            b1.start()
            assert b1.qmp is not None
            mouse = enter_desktop_from_prompt(b1)

            f0 = b1.qmp.screendump(str(out_dir / "m28_b1_frame0_desktop.ppm"))
            _, _, px0 = parse_ppm_p6(f0)

            mouse.click(*PT_START_BTN)
            b1.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            time.sleep(0.05)
            f1 = b1.qmp.screendump(str(out_dir / "m28_b1_frame1_startmenu.ppm"))
            _, sm_delta = validate_start_menu(f1, px0)

            mouse.click(*PT_MENU_EXTM28)
            b1.wait_for("[SHELL_LAUNCH] path=\\APEX\\EXTM28.EXE", timeout=20.0)
            b1.wait_for("[EXTM28_READY]", timeout=30.0)
            time.sleep(0.05)
            f2 = b1.qmp.screendump(str(out_dir / "m28_b1_frame2_app_idle.ppm"))
            px2 = validate_app_idle(f2)

            mouse.click(*PT_LB_ROW1)
            b1.wait_for("[EXTM28_PRESET] sel=1", timeout=15.0)

            mouse.click(*PT_EDIT_TAG)
            for qk in ("m", "2", "8", "o", "k"):
                b1.qmp.tap_key(qk, delay=0.03)
            b1.wait_for(f"[EXTM28_EDIT] len={len(EXPECTED_TAG)} text={EXPECTED_TAG}", timeout=15.0)

            mouse.click(*PT_BTN_RUN)
            run_line = b1.wait_for("[EXTM28_RUN]", timeout=45.0)
            time.sleep(0.05)
            f3 = b1.qmp.screendump(str(out_dir / "m28_b1_frame3_processed.ppm"))
            _, edit_delta_b1 = validate_processed(f3, px2)

            mouse.click(*PT_BTN_SAVE)
            save_line = b1.wait_for("[EXTM28_SAVE]", timeout=30.0)
            time.sleep(0.05)
            f4 = b1.qmp.screendump(str(out_dir / "m28_b1_frame4_saved.ppm"))
            validate_saved(f4)

            mouse.click(*PT_BTN_BAD)
            neg_line = b1.wait_for("[EXTM28_NEG]", timeout=30.0)
            time.sleep(0.05)
            f5 = b1.qmp.screendump(str(out_dir / "m28_b1_frame5_error.ppm"))
            validate_error(f5)

            mouse.click(*PT_WIN_CLOSE)
            b1.wait_for("[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0", timeout=20.0)
            b1.wait_for("[SHELL_RETURN] path=\\APEX\\EXTM28.EXE", timeout=20.0)
            b1.wait_for("[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1", timeout=20.0)
            time.sleep(0.06)
            f6 = b1.qmp.screendump(str(out_dir / "m28_b1_frame6_restored.ppm"))
            chk_b1, cur_b1 = validate_desktop_restored(
                f6, px0, (ORIGIN_X, ORIGIN_Y), PT_WIN_CLOSE, "b1_restored"
            )
            _, _, px6 = parse_ppm_p6(f6)

            # Negative desktop shell launch: \APEX\NOAPP.EXE
            mouse.click(*PT_START_BTN)
            b1.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            mouse.click(*PT_MENU_MISSING)
            b1.wait_for("[SHELL_LAUNCH_ERR] path=\\APEX\\NOAPP.EXE", timeout=20.0)
            b1.wait_for("[SHELL] DESKTOP_ERR_RECOVERED app=NOAPP.EXE leaks=0", timeout=20.0)
            time.sleep(0.06)
            f6b = b1.qmp.screendump(str(out_dir / "m28_b1_frame6b_missing_err.ppm"))
            err_line_delta = validate_missing_err_frame(f6b, px6)

            # Exit desktop shell cleanly -> ci-exit
            mouse.click(*PT_START_BTN)
            b1.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            mouse.click(*PT_MENU_EXIT)
            b1.wait_for("[SHELL] EXIT clean=1", timeout=20.0)
            b1.wait_for("apex64-krnl>", timeout=20.0)
            b1.send_serial("ci-exit\n")
            b1_failed = False
        finally:
            rc1 = b1.finish(b1_failed)
        if rc1 != 33:
            raise RuntimeError(f"Boot 1 isa-debug-exit expected 33, got {rc1}")
        print(
            f"[M28_QMP:boot1] PASS (start_delta={sm_delta}, edit_delta={edit_delta_b1}, "
            f"restored_px={chk_b1}, cursor_delta={cur_b1}, err_delta={err_line_delta})",
            flush=True,
        )
        print(f"  {run_line}\n  {save_line}\n  {neg_line}", flush=True)

        # ---- BOOT 2: Cold reboot on mutated disk, launch from Start menu, reopen & verify ----
        b2 = QemuSession(args.qemu, args.iso, str(work_disk), args.log_b2, args.timeout, "boot2")
        b2_failed = True
        try:
            b2.start()
            assert b2.qmp is not None
            mouse2 = enter_desktop_from_prompt(b2)

            b2_f0 = b2.qmp.screendump(str(out_dir / "m28_b2_frame0_desktop.ppm"))
            _, _, b2_px0 = parse_ppm_p6(b2_f0)

            mouse2.click(*PT_START_BTN)
            b2.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            mouse2.click(*PT_MENU_EXTM28)
            b2.wait_for("[SHELL_LAUNCH] path=\\APEX\\EXTM28.EXE", timeout=20.0)
            b2.wait_for("[EXTM28_READY]", timeout=30.0)
            time.sleep(0.05)
            b2_idle_raw = b2.qmp.screendump(str(out_dir / "m28_b2_frame0b_app_idle.ppm"))
            b2_px_idle = validate_app_idle(b2_idle_raw)

            mouse2.click(*PT_BTN_REOPEN)
            reopen_line = b2.wait_for("[EXTM28_REOPEN]", timeout=30.0)
            time.sleep(0.05)
            b2_f1 = b2.qmp.screendump(str(out_dir / "m28_b2_frame1_reopened.ppm"))
            _, edit_delta_b2 = validate_reopened(b2_f1, b2_px_idle)

            # Close via pure Ring 3 BUTTON (second close path)
            mouse2.click(*PT_BTN_CLOSE)
            b2.wait_for("[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0", timeout=20.0)
            b2.wait_for("[SHELL_RETURN] path=\\APEX\\EXTM28.EXE", timeout=20.0)
            b2.wait_for("[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1", timeout=20.0)
            time.sleep(0.06)
            b2_f2 = b2.qmp.screendump(str(out_dir / "m28_b2_frame2_restored.ppm"))
            chk_b2, cur_b2 = validate_desktop_restored(
                b2_f2, b2_px0, (ORIGIN_X, ORIGIN_Y), PT_BTN_CLOSE, "b2_restored"
            )

            mouse2.click(*PT_START_BTN)
            b2.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            mouse2.click(*PT_MENU_EXIT)
            b2.wait_for("[SHELL] EXIT clean=1", timeout=20.0)
            b2.wait_for("apex64-krnl>", timeout=20.0)
            b2.send_serial("ci-exit\n")
            b2_failed = False
        finally:
            rc2 = b2.finish(b2_failed)
        if rc2 != 33:
            raise RuntimeError(f"Boot 2 isa-debug-exit expected 33, got {rc2}")
        print(
            f"[M28_QMP:boot2] PASS (edit_delta={edit_delta_b2}, restored_px={chk_b2}, cursor_delta={cur_b2})",
            flush=True,
        )
        print(f"  {reopen_line}", flush=True)

        # ---- HOST DISK & REFERENCE ORACLE PARITY ----
        verify_disk_and_host_oracles(work_disk, Path(args.repo_root))
        print("[M28_QMP] ALL PASS (Boot 1 + Boot 2 desktop-launched external workflow, 12 PPM screendumps, fsck.fat, host gcc oracles)", flush=True)
        return 0
    finally:
        shutil.rmtree(work_dir, ignore_errors=True)


def main() -> int:
    ap = argparse.ArgumentParser(description="Apex OS Milestone 28 dual-boot desktop-launched external app QMP & oracle harness")
    ap.add_argument("--self-test", action="store_true", help="Run synthetic negative PPM & oracle self-tests")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--iso", default="build/amd64/apex_os64.iso")
    ap.add_argument("--disk", default="build/amd64/apex_disk64.img")
    ap.add_argument("--repo-root", default=".")
    ap.add_argument("--log-b1", default="build/amd64/qemu_m28_boot1_serial.log")
    ap.add_argument("--log-b2", default="build/amd64/qemu_m28_boot2_serial.log")
    ap.add_argument("--out-dir", default="build/amd64")
    ap.add_argument("--timeout", type=float, default=120.0)
    args = ap.parse_args()
    if args.self_test:
        return run_self_test()
    return run_live(args)


if __name__ == "__main__":
    sys.exit(main())
