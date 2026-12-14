#!/usr/bin/env python3
"""
Apex OS — Milestone 44-06 Interactive AMD64 QEMU Graphical Installer QMP Harness
Pure Python stdlib (zero third-party dependencies; emits PNG screenshots via zlib).

Drives headless QEMU (`-display none -vga std -qmp ... -serial stdio`) against
separate fresh disposable zero-filled 8 MiB virtual target disks attached to
Primary Slave IDE (`if=ide,index=1,cache=writeback`). Never uses Primary Master
(`index=0`) as an install target and copies the source disk into a tempdir per run.

Scenarios executed with real guest PS/2 keyboard and mouse events via QMP:
  1. prewrite_cancel  (`inst-gui`):
       Welcome, Tab focus ring shift (Next -> Cancel -> Next), Disk Select,
       verify ext2 sole root option & Tab/arrow focus halo cycling (ext2 -> Back -> Next -> Cancel -> ext2), click Next -> Confirm Wipe,
       click Install unconfirmed (refused, 0 writes), Space checks wipe & moves
       focus to Install, Esc pre-write cancel, post-cancel Enter + click both
       return STATUS_ACCESS_DENIED (0xC0000022), host confirms all-zero disk.
  2. full_install_hold (`inst-gui hold`):
       Navigate with QMP keys + mouse click on wipe checkbox, pause strictly once
       immediately after synchronous BGA framebuffer blit of COPY_PAYLOAD (55%),
       dump screenshot, release with 'g', capture Complete (100%), record N_TOTAL
       sector-write calls and monotonic fb_present counts, press Esc for honest
       post-write exit screen, host validates MBR active 0x80 FAT32 (0x0C) +
       ext2 (0x83), runs `e2fsck -fn` on Partition 2, and verifies installed
       `/apex/bin/apex64.elf` SHA-256 via `debugfs` (when installed) matches
       `--kernel`.
  3. midwrite_fault   (`inst-gui fault 8`):
       Inject write failure after 8 writes, capture mid-write Error screen
       (truthful NOT rolled back status), mouse-click Exit, host confirms disk
       modified (SHA-256 != all-zero) and MBR Partition 1 inactive (0x00).
  4. activate_fault_retry (`inst-gui fault <N_TOTAL - 1>`):
       Inject write failure on the final ACTIVATE write, capture the longest
       89-char ACTIVATE Error message screen (zero overflow), press Enter (Retry),
       Space (confirm wipe), Enter (unpaused install with zero progress hold —
       records monotonic fb_present across every synchronous stage), capture
       Retry Complete screenshot, and press Enter (Finish -> reboot=1).
  5. nopayload_error  (`inst-gui nopayload`):
       Refuse install before any disk writes when no kernel payload is bound,
       capture pre-write Error screen, host confirms all-zero disk.
"""
import argparse
import hashlib
import json
import os
import queue
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib

EXPECTED_W = 800
EXPECTED_H = 600
TARGET_DISK_BYTES = 292 * 1024 * 1024  # 292 MiB (598,016 sectors, Design Rev 2 minimum)
ORIGIN_X = 400
ORIGIN_Y = 300
MAX_REL_STEP = 60

# Screen coordinates for 400x240 surface scaled 2x2 centered at (0, 60)
FB_OFF_Y = 60
SCALE = 2


def surf_pt(sx: int, sy: int) -> tuple[int, int]:
    return sx * SCALE, FB_OFF_Y + sy * SCALE


def surf_rect(sx: int, sy: int, sw: int, sh: int) -> tuple[int, int, int, int]:
    return sx * SCALE, FB_OFF_Y + sy * SCALE, (sx + sw) * SCALE, FB_OFF_Y + (sy + sh) * SCALE


PT_CHK_WIPE  = surf_pt(172 + 104, 122 + 13) # (552, 330)
PT_BTN_BACK  = surf_pt(162 + 34, 200 + 14)  # (392, 488)
PT_BTN_NEXT  = surf_pt(238 + 39, 200 + 14)  # (554, 488)
PT_BTN_CANCEL = surf_pt(324 + 33, 200 + 14) # (714, 488)

RECT_LOGO       = surf_rect(12, 16, 128, 128)
RECT_OPT_EXT2   = surf_rect(172, 94, 98, 26)
RECT_BTN_BACK   = surf_rect(162, 200, 68, 28)
RECT_CHK_WIPE   = surf_rect(172, 122, 208, 26)
RECT_BTN_NEXT   = surf_rect(238, 200, 78, 28)
RECT_BTN_CANCEL = surf_rect(324, 200, 66, 28)

BOX_HDR_SAMPLE   = (700, 82, 770, 118)
BOX_PROG_LEFT    = (360, 254, 540, 260)
BOX_PROG_RIGHT   = (620, 254, 740, 260)

COL_BRAND_GREEN = (0x10, 0x71, 0x3B)
COL_BLACK       = (0x00, 0x00, 0x00)
COL_WHITE       = (0xFF, 0xFF, 0xFF)
COL_ACCENT      = (0x22, 0xA0, 0x58)
COL_BTN_IDLE    = (0x26, 0x33, 0x2B)
COL_DANGER      = (0x99, 0x22, 0x22)
COL_CANCELLED   = (0x5A, 0x43, 0x12)
COL_FOCUS       = (0xFF, 0xD1, 0x66)

def _compute_zero_sha256(total_bytes: int) -> str:
    h = hashlib.sha256()
    blk = b"\x00" * (1024 * 1024)
    rem = total_bytes
    while rem > 0:
        n = min(len(blk), rem)
        h.update(blk if n == len(blk) else blk[:n])
        rem -= n
    return h.hexdigest()


ZERO_DISK_SHA256 = _compute_zero_sha256(TARGET_DISK_BYTES)
REQUIRED_RUNTIME_FILES = (
    "SYSTEM.HIV",
    "KERNEL32.DLL",
    "MSVCRT.DLL",
    "USER32.DLL",
    "GDI32.DLL",
    "EXTM28.EXE",
    "MD2HTML.EXE",
    "MINIGZIP.EXE",
    "XXD.EXE",
    "M27DOC.MD",
)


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
    px = raw[pos:]
    if len(px) != w * h * 3:
        raise ValueError(f"PPM payload mismatch: expected {w * h * 3}, got {len(px)}")
    return w, h, px


def write_png_rgb(path: str, w: int, h: int, px: bytes) -> None:
    """Pure-stdlib RGB24 PNG writer using zlib."""
    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    stride = w * 3
    rows = bytearray((stride + 1) * h)
    for y in range(h):
        dst = y * (stride + 1)
        src = y * stride
        rows[dst] = 0
        rows[dst + 1 : dst + 1 + stride] = px[src : src + stride]
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(bytes(rows), level=6))
        + chunk(b"IEND", b"")
    )
    with open(path, "wb") as fh:
        fh.write(png)


def count_color_in_box(px: bytes, w: int, box: tuple[int, int, int, int],
                       rgb: tuple[int, int, int]) -> int:
    x0, y0, x1, y1 = box
    r, g, b = rgb
    cnt = 0
    for y in range(y0, y1):
        off = (y * w + x0) * 3
        for _ in range(x1 - x0):
            if px[off] == r and px[off + 1] == g and px[off + 2] == b:
                cnt += 1
            off += 3
    return cnt


def count_focus_halo(px: bytes, w: int, rect: tuple[int, int, int, int],
                     pad: int = 4) -> int:
    rx0, ry0, rx1, ry1 = rect
    r, g, b = COL_FOCUS
    cnt = 0
    for y in range(max(0, ry0 - pad), min(EXPECTED_H, ry1 + pad)):
        for x in range(max(0, rx0 - pad), min(w, rx1 + pad)):
            if rx0 <= x < rx1 and ry0 <= y < ry1:
                continue
            off = (y * w + x) * 3
            if px[off] == r and px[off + 1] == g and px[off + 2] == b:
                cnt += 1
    return cnt


def assert_dims(raw: bytes, label: str) -> bytes:
    w, h, px = parse_ppm_p6(raw)
    if (w, h) != (EXPECTED_W, EXPECTED_H):
        raise AssertionError(f"{label}: expected {EXPECTED_W}x{EXPECTED_H}, got {w}x{h}")
    return px


def assert_logo_2x(px: bytes, label: str) -> dict[str, int]:
    g = count_color_in_box(px, EXPECTED_W, RECT_LOGO, COL_BRAND_GREEN)
    k = count_color_in_box(px, EXPECTED_W, RECT_LOGO, COL_BLACK)
    wh = count_color_in_box(px, EXPECTED_W, RECT_LOGO, COL_WHITE)
    if g < 20000 or k < 16000 or wh < 8000:
        raise AssertionError(f"{label}: Ape X 2x logo counts too low (G={g}, K={k}, W={wh})")
    return {"green": g, "black": k, "white": wh}


def assert_box_mostly(px: bytes, box: tuple[int, int, int, int],
                      rgb: tuple[int, int, int], min_frac: float, label: str) -> None:
    area = (box[2] - box[0]) * (box[3] - box[1])
    got = count_color_in_box(px, EXPECTED_W, box, rgb)
    if got < int(area * min_frac):
        raise AssertionError(f"{label}: expected >= {int(area * min_frac)}/{area} px of {rgb}, got {got}")


def assert_distinct(px_a: bytes, px_b: bytes, label: str) -> None:
    if px_a == px_b:
        raise AssertionError(f"{label}: screenshots are byte-identical")


def parse_kv_line(line: str) -> dict[str, str]:
    out: dict[str, str] = {}
    for m in re.finditer(r'([a-z_]+)=("([^"]*)"|(\S+))', line):
        key = m.group(1)
        val = m.group(3) if m.group(3) is not None else m.group(4)
        out[key] = val
    return out


def sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        while True:
            blk = fh.read(65536)
            if not blk:
                break
            h.update(blk)
    return h.hexdigest()


def parse_mbr(disk_path: str) -> list[dict[str, int]]:
    with open(disk_path, "rb") as fh:
        mbr = fh.read(512)
    if len(mbr) != 512:
        raise AssertionError(f"Short MBR read: {len(mbr)}")
    sig = struct.unpack_from("<H", mbr, 510)[0]
    parts: list[dict[str, int]] = []
    for i in range(4):
        status, ptype, lba_start, sectors = struct.unpack_from("<BxxxBxxxII", mbr, 446 + i * 16)
        parts.append({
            "index": i + 1,
            "status": status,
            "type": ptype,
            "lba_start": lba_start,
            "sectors": sectors,
            "mbr_sig": sig,
        })
    return parts


def _slice_sectors(disk_path: str, start_lba: int, sector_count: int, out_path: str) -> None:
    with open(disk_path, "rb") as src, open(out_path, "wb") as dst:
        src.seek(start_lba * 512)
        rem = sector_count * 512
        while rem > 0:
            chunk = src.read(min(1024 * 1024, rem))
            if not chunk:
                raise AssertionError(f"Unexpected EOF slicing lba={start_lba} count={sector_count}")
            dst.write(chunk)
            rem -= len(chunk)


def verify_installed_disk(disk_path: str, kernel_path: str | None, src_disk_path: str | None = None) -> dict:
    parts = parse_mbr(disk_path)
    if parts[0]["mbr_sig"] != 0xAA55:
        raise AssertionError(f"Bad MBR signature: 0x{parts[0]['mbr_sig']:04X}")
    p1, p2 = parts[0], parts[1]
    if p1["status"] != 0x80 or p1["type"] != 0x0C or p1["lba_start"] != 2048 or p1["sectors"] != 532480:
        raise AssertionError(f"Unexpected MBR partition 1 (expected 0x80/0x0C 2048+532480): {p1}")
    total_sectors = os.path.getsize(disk_path) // 512
    exp_p2_lba = 2048 + 532480
    exp_p2_secs = ((total_sectors - exp_p2_lba) // 8) * 8
    if p2["type"] != 0x83 or p2["lba_start"] != exp_p2_lba or p2["sectors"] != exp_p2_secs or p2["sectors"] == 0:
        raise AssertionError(f"Unexpected MBR partition 2 (expected 0x83 {exp_p2_lba}+{exp_p2_secs}): {p2}")
    if p2["lba_start"] + p2["sectors"] > total_sectors:
        raise AssertionError(f"Partition 2 exceeds disk bounds: {p2} > {total_sectors}")

    result: dict = {
        "disk_sha256": sha256_file(disk_path),
        "mbr_sig": "0xAA55",
        "part1": {k: p1[k] for k in ("status", "type", "lba_start", "sectors")},
        "part2": {k: p2[k] for k in ("status", "type", "lba_start", "sectors")},
        "fsck_fat": "SKIP",
        "runtime_files_verified": 0,
        "e2fsck": "SKIP",
        "grub_cfg_present": "SKIP",
        "payload_sha256_match": "SKIP",
    }

    with tempfile.TemporaryDirectory(prefix="apex_m44_part_") as td:
        p1_img = os.path.join(td, "part1_fat32.img")
        _slice_sectors(disk_path, p1["lba_start"], p1["sectors"], p1_img)
        fsck_fat_bin = shutil.which("fsck.fat")
        if fsck_fat_bin:
            cp = subprocess.run([fsck_fat_bin, "-n", "-v", p1_img], capture_output=True, text=True)
            if cp.returncode != 0:
                raise AssertionError(f"fsck.fat -n -v failed (rc={cp.returncode}): {cp.stdout}\n{cp.stderr}")
            result["fsck_fat"] = "PASS"
        mcopy_bin = shutil.which("mcopy")
        if mcopy_bin:
            rt_hashes: dict[str, str] = {}
            for name in REQUIRED_RUNTIME_FILES:
                dst_f = os.path.join(td, f"dst_{name}")
                cp = subprocess.run(
                    [mcopy_bin, "-o", "-i", p1_img, f"::/APEX/{name}", dst_f],
                    capture_output=True, text=True,
                )
                if cp.returncode != 0 or not os.path.isfile(dst_f):
                    raise AssertionError(f"Missing Part 1 runtime file /APEX/{name}: {cp.stderr}")
                got_h = sha256_file(dst_f)
                if src_disk_path and os.path.isfile(src_disk_path):
                    src_f = os.path.join(td, f"src_{name}")
                    cps = subprocess.run(
                        [mcopy_bin, "-o", "-i", f"{src_disk_path}@@1048576", f"::/APEX/{name}", src_f],
                        capture_output=True, text=True,
                    )
                    if cps.returncode != 0 or sha256_file(src_f) != got_h:
                        raise AssertionError(f"Part 1 runtime file /APEX/{name} SHA-256 mismatch vs source media")
                rt_hashes[name] = got_h
            result["runtime_files_verified"] = len(rt_hashes)
            result["runtime_files_sha256"] = rt_hashes
        os.unlink(p1_img)

        p2_img = os.path.join(td, "part2_ext2.img")
        _slice_sectors(disk_path, p2["lba_start"], p2["sectors"], p2_img)
        e2fsck_bin = shutil.which("e2fsck")
        if e2fsck_bin:
            cp = subprocess.run([e2fsck_bin, "-fn", p2_img], capture_output=True, text=True)
            if cp.returncode != 0:
                raise AssertionError(f"e2fsck -fn failed (rc={cp.returncode}): {cp.stdout}\n{cp.stderr}")
            result["e2fsck"] = "PASS"

        debugfs_bin = shutil.which("debugfs")
        if debugfs_bin:
            gcfg = os.path.join(td, "grub.cfg")
            cpg = subprocess.run(
                [debugfs_bin, "-R", f"dump /boot/grub/grub.cfg {gcfg}", p2_img],
                capture_output=True, text=True,
            )
            if cpg.returncode != 0 or not os.path.isfile(gcfg) or os.path.getsize(gcfg) == 0:
                raise AssertionError(f"Missing /boot/grub/grub.cfg on ext2 root: {cpg.stdout}\n{cpg.stderr}")
            result["grub_cfg_present"] = "PASS"
            result["grub_cfg_sha256"] = sha256_file(gcfg)
            if kernel_path and os.path.isfile(kernel_path):
                dumped = os.path.join(td, "apex64.elf")
                cp = subprocess.run(
                    [debugfs_bin, "-R", f"dump /apex/bin/apex64.elf {dumped}", p2_img],
                    capture_output=True, text=True,
                )
                if cp.returncode != 0 or not os.path.isfile(dumped):
                    raise AssertionError(f"debugfs dump failed: {cp.stdout}\n{cp.stderr}")
                exp_sha = sha256_file(kernel_path)
                got_sha = sha256_file(dumped)
                if exp_sha != got_sha:
                    raise AssertionError(f"Installed kernel SHA-256 mismatch: expected {exp_sha}, got {got_sha}")
                result["payload_sha256_expected"] = exp_sha
                result["payload_sha256_installed"] = got_sha
                result["payload_bytes_installed"] = os.path.getsize(dumped)
                result["payload_sha256_match"] = "PASS"

    return result


def build_key_event(qcode: str, down: bool) -> dict:
    return {
        "type": "key",
        "data": {"down": down, "key": {"type": "qcode", "data": qcode}},
    }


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


def build_qemu_cmd(qemu: str, iso: str, src_disk: str, target_disk: str, sock_path: str) -> list[str]:
    return [
        qemu,
        "-drive", f"file={iso},format=raw,if=ide,media=cdrom,index=2,readonly=on",
        "-boot", "d",
        "-drive", f"file={src_disk},format=raw,if=ide,index=0",
        "-drive", f"file={target_disk},format=raw,if=ide,index=1,cache=writethrough",
        "-m", "512M",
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

    def close(self) -> None:
        try:
            self.rfile.close()
        finally:
            self.sock.close()


class QemuSession:
    def __init__(self, name: str, args: argparse.Namespace, tmpd: str) -> None:
        self.name = name
        self.args = args
        self.tmpd = tmpd
        self.sock_path = os.path.join(tmpd, "qmp.sock")
        self.src_disk = os.path.join(tmpd, "src_master.img")
        self.target_disk = os.path.join(tmpd, "target_slave.img")
        shutil.copy2(args.disk, self.src_disk)
        with open(self.target_disk, "wb") as tfh:
            tfh.truncate(TARGET_DISK_BYTES)
        self.log_path = os.path.join(args.out_dir, f"qemu_m44_{name}.log")
        self.proc: subprocess.Popen | None = None
        self.qmp: QmpClient | None = None
        self.line_q: queue.Queue[str | None] = queue.Queue()
        self.log_chunks: list[bytes] = []
        self.stages: list[dict[str, int]] = []
        self.hold_seen = False
        self.mx = ORIGIN_X
        self.my = ORIGIN_Y
        self._rt: threading.Thread | None = None
        self.failed = True

    def __enter__(self) -> "QemuSession":
        cmd = build_qemu_cmd(self.args.qemu, self.args.iso, self.src_disk, self.target_disk, self.sock_path)
        print(f"[M44_QMP:{self.name}] Launching QEMU...", flush=True)
        self.proc = subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0
        )

        def reader() -> None:
            buf = b""
            assert self.proc is not None and self.proc.stdout is not None
            while True:
                chunk = self.proc.stdout.read(256)
                if not chunk:
                    if buf:
                        self.line_q.put(buf.decode("latin-1", errors="replace"))
                    self.line_q.put(None)
                    return
                self.log_chunks.append(chunk)
                buf += chunk
                while b"\n" in buf:
                    ln, buf = buf.split(b"\n", 1)
                    self.line_q.put(ln.decode("latin-1", errors="replace").rstrip("\r"))

        self._rt = threading.Thread(target=reader, daemon=True)
        self._rt.start()

        deadline = time.monotonic() + 20.0
        while not os.path.exists(self.sock_path):
            if time.monotonic() > deadline:
                raise TimeoutError(f"[{self.name}] QMP socket did not appear")
            time.sleep(0.05)
        self.qmp = QmpClient(self.sock_path, timeout=20.0)
        self.wait_for("[PHASE 8 AMD64 GRAPHICAL SERVER READY]", self.args.timeout)
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        if self.qmp is not None:
            try:
                self.qmp.close()
            except Exception:
                pass
        if self.proc is not None and self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(timeout=5.0)
        if self._rt is not None:
            self._rt.join(timeout=2.0)
        raw_log = b"".join(self.log_chunks)
        with open(self.log_path, "wb") as lfh:
            lfh.write(raw_log)
        if self.failed:
            tail = raw_log.decode("latin-1", errors="replace").replace("\r", "").splitlines()[-45:]
            sys.stderr.write(f"[M44_QMP:{self.name}] FAILED — serial log tail ({len(raw_log)} B):\n")
            for ln in tail:
                sys.stderr.write(f"  | {ln}\n")
            sys.stderr.flush()

    def send_serial(self, text: str) -> None:
        assert self.proc is not None and self.proc.stdin is not None
        self.proc.stdin.write(text.encode("ascii"))
        self.proc.stdin.flush()

    def wait_for(self, marker: str, timeout_s: float) -> str:
        deadline = time.monotonic() + timeout_s
        while True:
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"[{self.name}] Timed out waiting for {marker!r}")
            try:
                ln = self.line_q.get(timeout=min(rem, 0.5))
            except queue.Empty:
                continue
            if ln is None:
                raise RuntimeError(f"[{self.name}] QEMU exited before {marker!r}")
            if "[M44_INST_STAGE]" in ln:
                kv = parse_kv_line(ln)
                self.stages.append({
                    "stage": int(kv["stage"]),
                    "pct": int(kv["pct"]),
                    "fb_present": int(kv["fb_present"]),
                    "writes": int(kv["writes"]),
                    "overflow": int(kv["overflow"]),
                })
            if "[M44_INST_PROGRESS_HOLD]" in ln:
                self.hold_seen = True
            if "[M44_INST_FAIL]" in ln or "*** STOP:" in ln:
                raise RuntimeError(f"[{self.name}] Guest error while waiting for {marker!r}: {ln}")
            if marker in ln:
                return ln

    def send_key(self, qcode: str, expect_state: bool = True, timeout_s: float = 30.0) -> dict[str, str]:
        assert self.qmp is not None
        self.qmp.execute("input-send-event", {"events": [build_key_event(qcode, True)]})
        time.sleep(0.025)
        self.qmp.execute("input-send-event", {"events": [build_key_event(qcode, False)]})
        if not expect_state:
            return {}
        ln = self.wait_for("[M44_INST_STATE]", timeout_s)
        return parse_kv_line(ln)

    def move_to(self, tx: int, ty: int) -> None:
        assert self.qmp is not None
        for sx, sy in split_rel_move(self.mx, self.my, tx, ty):
            ev = []
            if sx != 0:
                ev.append({"type": "rel", "data": {"axis": "x", "value": sx}})
            if sy != 0:
                ev.append({"type": "rel", "data": {"axis": "y", "value": sy}})
            self.qmp.execute("input-send-event", {"events": ev})
            self.mx += sx
            self.my += sy
            time.sleep(0.02)

    def click(self, pt: tuple[int, int], expect_state: bool = True, timeout_s: float = 30.0) -> dict[str, str]:
        assert self.qmp is not None
        self.move_to(pt[0], pt[1])
        self.qmp.execute("input-send-event", {"events": [{"type": "btn", "data": {"down": True, "button": "left"}}]})
        time.sleep(0.035)
        self.qmp.execute("input-send-event", {"events": [{"type": "btn", "data": {"down": False, "button": "left"}}]})
        if not expect_state:
            return {}
        ln = self.wait_for("[M44_INST_STATE]", timeout_s)
        return parse_kv_line(ln)

    def capture(self, stem: str) -> bytes:
        assert self.qmp is not None
        ppm_p = os.path.join(self.tmpd, f"{stem}.ppm")
        if os.path.exists(ppm_p):
            os.unlink(ppm_p)
        self.qmp.execute("screendump", {"filename": ppm_p})
        with open(ppm_p, "rb") as fh:
            raw = fh.read()
        px = assert_dims(raw, stem)
        png_p = os.path.join(self.args.out_dir, f"{stem}.png")
        write_png_rgb(png_p, EXPECTED_W, EXPECTED_H, px)
        return px

    def shutdown(self) -> int:
        assert self.proc is not None
        self.send_serial("ci-exit\n")
        rc = self.proc.wait(timeout=25.0)
        if rc != 33:
            raise RuntimeError(f"[{self.name}] Expected isa-debug-exit rc=33, got {rc}")
        self.failed = False
        return rc


def check_state(kv: dict[str, str], label: str, **expected: str) -> None:
    if kv.get("overflow") != "0":
        raise AssertionError(f"{label}: bitmap-font text overflow detected: {kv}")
    for k, v in expected.items():
        if kv.get(k) != v:
            raise AssertionError(f"{label}: expected {k}={v!r}, got {kv.get(k)!r} (full={kv})")


def run_live(args: argparse.Namespace) -> int:
    os.makedirs(args.out_dir, exist_ok=True)
    src_sha_before = sha256_file(args.disk)
    summary: dict = {
        "iso": args.iso,
        "src_disk": args.disk,
        "src_disk_sha256_before": src_sha_before,
        "src_disk_readonly_note": "QEMU rejects readonly=on on if=ide,media=disk; immutability is verified by host SHA-256 before/after across all scenarios.",
        "target_disk_bytes": TARGET_DISK_BYTES,
        "target_disk_sectors": TARGET_DISK_BYTES // 512,
        "zero_disk_sha256": ZERO_DISK_SHA256,
        "scenarios": {},
        "screenshots": [],
    }

    def record_shot(stem: str) -> None:
        summary["screenshots"].append(f"{stem}.png")

    # Scenario 1: Pre-write cancel, Tab/arrow focus ring cycling on ext2-only Disk Select, wipe gate refusal, post-cancel lock
    with tempfile.TemporaryDirectory(prefix="apex_m44_s1_") as td:
        with QemuSession("s1_prewrite_cancel", args, td) as q:
            q.send_serial("inst-gui\n")
            ready = parse_kv_line(q.wait_for("[M44_INST_READY]", 30.0))
            check_state(ready, "s1.ready", page="0", focus="5")
            if int(ready["payload_bytes"]) <= 0:
                raise AssertionError(f"s1.ready: expected real payload bytes, got {ready}")
            px_w = q.capture("01_welcome")
            record_shot("01_welcome")
            logo_counts = assert_logo_2x(px_w, "01_welcome")
            if count_focus_halo(px_w, EXPECTED_W, RECT_BTN_NEXT) < 500:
                raise AssertionError("01_welcome: missing focus halo on Next button")
            if count_focus_halo(px_w, EXPECTED_W, RECT_BTN_CANCEL) != 0:
                raise AssertionError("01_welcome: unexpected focus halo on Cancel button")

            st = q.send_key("tab")
            check_state(st, "s1.welcome_tab", page="0", focus="6", writes="0")
            px_wc = q.capture("01b_welcome_focus_cancel")
            record_shot("01b_welcome_focus_cancel")
            if count_focus_halo(px_wc, EXPECTED_W, RECT_BTN_CANCEL) < 500:
                raise AssertionError("01b_welcome_focus_cancel: focus halo did not shift to Cancel")
            if count_focus_halo(px_wc, EXPECTED_W, RECT_BTN_NEXT) != 0:
                raise AssertionError("01b_welcome_focus_cancel: stale focus halo left on Next")
            assert_distinct(px_w, px_wc, "s1.focus_shift")

            st = q.send_key("tab")
            check_state(st, "s1.welcome_tab_back", page="0", focus="5", writes="0")

            st = q.send_key("ret")
            check_state(st, "s1.disk_select", page="1", focus="1", fs="1", writes="0")
            px_ds = q.capture("02_disk_select")
            record_shot("02_disk_select")
            assert_distinct(px_w, px_ds, "s1.welcome_to_disk")
            if count_focus_halo(px_ds, EXPECTED_W, RECT_OPT_EXT2) < 500:
                raise AssertionError("02_disk_select: missing focus halo on ext2")

            # Verify Tab focus halo cycles cleanly across ext2 -> Back -> Next -> Cancel -> ext2 (zero writes, fs stays ext2=1)
            st = q.send_key("tab")
            check_state(st, "s1.disk_tab_back", page="1", focus="4", fs="1", writes="0")
            px_db = q.capture("03_disk_focus_back")
            record_shot("03_disk_focus_back")
            assert_distinct(px_ds, px_db, "s1.disk_focus_shift")
            if count_focus_halo(px_db, EXPECTED_W, RECT_BTN_BACK) < 500:
                raise AssertionError("03_disk_focus_back: focus halo did not shift to Back")
            if count_focus_halo(px_db, EXPECTED_W, RECT_OPT_EXT2) != 0:
                raise AssertionError("03_disk_focus_back: stale focus halo left on ext2")

            st = q.send_key("tab")
            check_state(st, "s1.disk_tab_next", page="1", focus="5", fs="1", writes="0")
            st = q.send_key("tab")
            check_state(st, "s1.disk_tab_cancel", page="1", focus="6", fs="1", writes="0")
            st = q.send_key("tab")
            check_state(st, "s1.disk_tab_wrap_ext2", page="1", focus="1", fs="1", writes="0")
            st = q.send_key("right")
            check_state(st, "s1.disk_right_back", page="1", focus="4", fs="1", writes="0")
            st = q.send_key("left")
            check_state(st, "s1.disk_left_ext2", page="1", focus="1", fs="1", writes="0")

            # Mouse click Next -> Confirm Wipe
            st = q.click(PT_BTN_NEXT)
            check_state(st, "s1.confirm_wipe", page="2", focus="3", wipe="0", writes="0")
            px_cw = q.capture("04_confirm_wipe")
            record_shot("04_confirm_wipe")
            if count_focus_halo(px_cw, EXPECTED_W, RECT_CHK_WIPE) < 500:
                raise AssertionError("04_confirm_wipe: missing focus halo on wipe checkbox")

            # Mouse click Install while unchecked -> refused with zero writes
            st = q.click(PT_BTN_NEXT)
            check_state(st, "s1.wipe_refused", page="2", wipe="0", writes="0")
            if "c0000022" not in st.get("st", "").lower():
                raise AssertionError(f"s1.wipe_refused: expected STATUS_ACCESS_DENIED, got {st}")
            px_wr = q.capture("05_confirm_wipe_refused")
            record_shot("05_confirm_wipe_refused")
            assert_distinct(px_cw, px_wr, "s1.wipe_refused_note")

            # Space checks wipe & shifts focus to Install
            st = q.send_key("spc")
            check_state(st, "s1.wipe_checked", page="2", wipe="1", focus="5", writes="0")
            px_wc2 = q.capture("05b_confirm_wipe_checked")
            record_shot("05b_confirm_wipe_checked")
            if count_focus_halo(px_wc2, EXPECTED_W, RECT_BTN_NEXT) < 500:
                raise AssertionError("05b_confirm_wipe_checked: focus halo did not shift to Install")

            # Esc cancels pre-write
            st = q.send_key("esc")
            check_state(st, "s1.prewrite_cancel", cancel="1", wipe="0", writes="0")
            if "zero writes" not in st.get("status", ""):
                raise AssertionError(f"s1.prewrite_cancel: unexpected status {st}")
            q.wait_for("[M44_INST_WAIT_CLOSE]", 10.0)
            px_can = q.capture("06_cancel_prewrite")
            record_shot("06_cancel_prewrite")
            assert_box_mostly(px_can, BOX_HDR_SAMPLE, COL_CANCELLED, 0.90, "06_cancel_prewrite.hdr")

            # Post-cancel Enter and click are both locked out (STATUS_ACCESS_DENIED) with 0 writes
            st_k = q.send_key("ret")
            st_c = q.click(PT_BTN_NEXT)
            if "c0000022" not in st_k.get("st", "").lower() or st_k.get("writes") != "0":
                raise AssertionError(f"s1.post_cancel_key: expected 0xC0000022 & writes=0, got {st_k}")
            if "c0000022" not in st_c.get("st", "").lower() or st_c.get("writes") != "0":
                raise AssertionError(f"s1.post_cancel_click: expected 0xC0000022 & writes=0, got {st_c}")

            q.send_key("q", expect_state=False)
            ex = parse_kv_line(q.wait_for("[M44_INST_EXIT]", 15.0))
            if ex.get("reason") != "cancel" or ex.get("writes") != "0" or ex.get("leaks") != "0":
                raise AssertionError(f"s1.exit: {ex}")
            rc = q.shutdown()
            disk_sha = sha256_file(q.target_disk)
            if disk_sha != ZERO_DISK_SHA256:
                raise AssertionError(f"s1: target disk modified despite pre-write cancel! sha={disk_sha}")
            summary["scenarios"]["s1_prewrite_cancel"] = {
                "status": "PASS",
                "model": ready.get("model", ""),
                "payload_bytes": int(ready["payload_bytes"]),
                "payload_fnv": ready.get("payload_fnv", ""),
                "logo_2x_pixels": logo_counts,
                "writes": 0,
                "disk_sha256": disk_sha,
                "disk_sha256_all_zero": True,
                "disk_integrity_note": "all bytes remain zero and the SHA-256 digest is unchanged",
                "leaks": 0,
                "qemu_rc": rc,
            }
            print("[M44_QMP] Scenario 1 PASS: pre-write cancel, focus halo cycling, ext2-only disk select, wipe gate, 0 writes")

    # Scenario 2: Full interactive install + single post-blit hold on COPY_PAYLOAD (55%) + post-write exit
    n_total_writes = 0
    with tempfile.TemporaryDirectory(prefix="apex_m44_s2_") as td:
        with QemuSession("s2_full_install_hold", args, td) as q:
            q.send_serial("inst-gui hold\n")
            q.wait_for("[M44_INST_READY]", 30.0)
            check_state(q.send_key("ret"), "s2.to_disk", page="1")
            check_state(q.send_key("ret"), "s2.to_confirm", page="2")
            check_state(q.click(PT_CHK_WIPE), "s2.click_wipe", page="2", wipe="1", focus="5")

            # Trigger install via Enter; wait for single post-blit hold at COPY_PAYLOAD 55%
            q.send_key("ret", expect_state=False)
            hold_kv = parse_kv_line(q.wait_for("[M44_INST_PROGRESS_HOLD]", 60.0))
            px_prog = q.capture("07_installing_55")
            record_shot("07_installing_55")
            assert_box_mostly(px_prog, BOX_PROG_LEFT, COL_ACCENT, 0.90, "07_installing_55.bar_filled")
            assert_box_mostly(px_prog, BOX_PROG_RIGHT, COL_BTN_IDLE, 0.90, "07_installing_55.bar_empty")

            # Resume synchronous write stream
            q.send_serial("g")
            st_done = parse_kv_line(q.wait_for("[M44_INST_STATE]", 240.0))
            check_state(st_done, "s2.complete", page="4", done="1", pct="100")
            if "bootable" in st_done.get("status", "").lower():
                raise AssertionError(f"s2.complete: forbidden word 'bootable' in status: {st_done}")
            n_total_writes = int(st_done["writes"])
            if n_total_writes < 20:
                raise AssertionError(f"s2.complete: implausibly low write count {n_total_writes}")
            px_done = q.capture("08_complete")
            record_shot("08_complete")
            assert_box_mostly(px_done, BOX_PROG_LEFT, COL_ACCENT, 0.90, "08_complete.bar_left")
            assert_box_mostly(px_done, BOX_PROG_RIGHT, COL_ACCENT, 0.90, "08_complete.bar_right")

            # Post-write exit via Escape on Complete screen
            st_ex = q.send_key("esc")
            check_state(st_ex, "s2.post_write_exit", cancel="1", done="1")
            if "modified" not in st_ex.get("status", "") or "zero writes" in st_ex.get("status", ""):
                raise AssertionError(f"s2.post_write_exit: dishonest status {st_ex}")
            q.wait_for("[M44_INST_WAIT_CLOSE]", 10.0)
            px_exit = q.capture("09_post_write_exit")
            record_shot("09_post_write_exit")
            assert_box_mostly(px_exit, BOX_HDR_SAMPLE, COL_CANCELLED, 0.90, "09_post_write_exit.hdr")

            q.send_key("q", expect_state=False)
            ex = parse_kv_line(q.wait_for("[M44_INST_EXIT]", 15.0))
            if ex.get("leaks") != "0":
                raise AssertionError(f"s2.exit leak: {ex}")
            rc = q.shutdown()
            # Ensure stage overflow=0 and strictly monotonic fb_present across every stage
            if len(q.stages) < 6:
                raise AssertionError(f"s2: expected >=6 stage callbacks, got {q.stages}")
            prev_p = -1
            for s in q.stages:
                if s["overflow"] != 0 or s["fb_present"] <= prev_p:
                    raise AssertionError(f"s2: non-monotonic or overflowing stage {s} (prev={prev_p})")
                prev_p = s["fb_present"]
            disk_info = verify_installed_disk(q.target_disk, args.kernel, args.disk)
            summary["scenarios"]["s2_full_install_hold"] = {
                "status": "PASS",
                "total_writes": n_total_writes,
                "hold_fb_present": int(hold_kv["fb_present"]),
                "hold_note": "Single post-blit hold at COPY_PAYLOAD (55%) after synchronous 2x2 BGA VRAM blit + sfence.",
                "stages": q.stages,
                "final_fb_present": int(ex["fb_present"]),
                "leaks": 0,
                "qemu_rc": rc,
                "disk_verification": disk_info,
            }
            print(f"[M44_QMP] Scenario 2 PASS: writes={n_total_writes}, stages={len(q.stages)}, "
                  f"e2fsck={disk_info['e2fsck']}, payload_sha256={disk_info['payload_sha256_match']}")

    # Scenario 3: Mid-write fault after 8 writes -> truthful Error + mouse click Exit + inactive MBR
    with tempfile.TemporaryDirectory(prefix="apex_m44_s3_") as td:
        with QemuSession("s3_midwrite_fault", args, td) as q:
            q.send_serial("inst-gui fault 8\n")
            q.wait_for("[M44_INST_READY]", 30.0)
            check_state(q.send_key("ret"), "s3.to_disk", page="1")
            check_state(q.send_key("ret"), "s3.to_confirm", page="2")
            check_state(q.send_key("spc"), "s3.wipe", page="2", wipe="1")
            st_err = q.send_key("ret", timeout_s=180.0)
            check_state(st_err, "s3.midwrite_err", page="5", fail_kind="2")
            if "NOT rolled back" not in st_err.get("status", ""):
                raise AssertionError(f"s3.midwrite_err: missing NOT rolled back: {st_err}")
            px_err = q.capture("10_error_midwrite")
            record_shot("10_error_midwrite")
            assert_box_mostly(px_err, BOX_HDR_SAMPLE, COL_DANGER, 0.90, "10_error_midwrite.hdr")

            # Click Exit button via mouse
            st_ex = q.click(PT_BTN_CANCEL)
            check_state(st_ex, "s3.click_exit", cancel="1")
            if "modified" not in st_ex.get("status", "") or "zero writes" in st_ex.get("status", ""):
                raise AssertionError(f"s3.click_exit: dishonest status {st_ex}")
            q.wait_for("[M44_INST_WAIT_CLOSE]", 10.0)
            px_ex = q.capture("11_error_midwrite_exit")
            record_shot("11_error_midwrite_exit")
            assert_box_mostly(px_ex, BOX_HDR_SAMPLE, COL_CANCELLED, 0.90, "11_error_midwrite_exit.hdr")

            q.send_key("q", expect_state=False)
            ex = parse_kv_line(q.wait_for("[M44_INST_EXIT]", 15.0))
            if ex.get("leaks") != "0":
                raise AssertionError(f"s3.exit leak: {ex}")
            rc = q.shutdown()
            disk_sha = sha256_file(q.target_disk)
            if disk_sha == ZERO_DISK_SHA256:
                raise AssertionError("s3: disk unexpectedly all-zero after 8 writes")
            parts = parse_mbr(q.target_disk)
            if parts[0]["status"] != 0x00:
                raise AssertionError(f"s3: MBR partition 1 unexpectedly active: {parts[0]}")
            summary["scenarios"]["s3_midwrite_fault"] = {
                "status": "PASS",
                "writes": int(ex["writes"]),
                "fail_stage": int(st_err["fail_stage"]),
                "error_status": st_err["status"],
                "disk_modified": True,
                "mbr_part1_status": f"0x{parts[0]['status']:02X}",
                "leaks": 0,
                "qemu_rc": rc,
            }
            print("[M44_QMP] Scenario 3 PASS: mid-write fault, truthful error, Exit click, inactive MBR")

    # Scenario 4: Final-write ACTIVATE 89-char error + unpaused Retry completing synchronously (no hold)
    with tempfile.TemporaryDirectory(prefix="apex_m44_s4_") as td:
        with QemuSession("s4_activate_fault_retry", args, td) as q:
            q.send_serial(f"inst-gui fault {n_total_writes - 1}\n")
            q.wait_for("[M44_INST_READY]", 30.0)
            check_state(q.send_key("ret"), "s4.to_disk", page="1")
            check_state(q.send_key("ret"), "s4.to_confirm", page="2")
            check_state(q.send_key("spc"), "s4.wipe", page="2", wipe="1")
            st_err = q.send_key("ret", timeout_s=240.0)
            check_state(st_err, "s4.activate_err", page="5", fail_kind="2", fail_stage="6")
            exp_msg = "Install failed during MBR activation; partition table state is unknown (NOT rolled back)."
            if st_err.get("status") != exp_msg:
                raise AssertionError(f"s4.activate_err: expected {exp_msg!r}, got {st_err.get('status')!r}")
            px_act = q.capture("12_error_activate_89char")
            record_shot("12_error_activate_89char")
            assert_box_mostly(px_act, BOX_HDR_SAMPLE, COL_DANGER, 0.90, "12_error_activate_89char.hdr")

            # Retry unpaused (no progress hold!) and confirm synchronous fb_present updates on every stage
            q.stages.clear()
            check_state(q.send_key("ret"), "s4.retry_confirm", page="2", wipe="0")
            check_state(q.send_key("spc"), "s4.retry_wipe", page="2", wipe="1")
            st_done = q.send_key("ret", timeout_s=240.0)
            check_state(st_done, "s4.retry_complete", page="4", done="1", pct="100")
            if q.hold_seen:
                raise AssertionError("s4: unexpected progress hold during unpaused retry")
            if len(q.stages) < 6:
                raise AssertionError(f"s4.retry: expected >=6 synchronous stages, got {q.stages}")
            prev_p = -1
            for s in q.stages:
                if s["overflow"] != 0 or s["fb_present"] <= prev_p:
                    raise AssertionError(f"s4.retry: bad stage progression {s} (prev={prev_p})")
                prev_p = s["fb_present"]
            px_rc = q.capture("12b_retry_complete")
            record_shot("12b_retry_complete")
            assert_box_mostly(px_rc, BOX_PROG_RIGHT, COL_ACCENT, 0.90, "12b_retry_complete.bar")

            # Finish via Enter -> reboot=1, reason=finish
            st_fin = q.send_key("ret")
            check_state(st_fin, "s4.finish", reboot="1")
            ex = parse_kv_line(q.wait_for("[M44_INST_EXIT]", 15.0))
            if ex.get("reason") != "finish" or ex.get("leaks") != "0":
                raise AssertionError(f"s4.exit: {ex}")
            rc = q.shutdown()
            disk_info = verify_installed_disk(q.target_disk, args.kernel, args.disk)
            summary["scenarios"]["s4_activate_fault_retry"] = {
                "status": "PASS",
                "fail_after_writes": n_total_writes - 1,
                "error_status": st_err["status"],
                "error_status_len": len(st_err["status"]),
                "unpaused_retry_hold_used": False,
                "unpaused_retry_stages": q.stages,
                "final_reason": "finish",
                "leaks": 0,
                "qemu_rc": rc,
                "disk_verification": disk_info,
            }
            print(f"[M44_QMP] Scenario 4 PASS: 89-char ACTIVATE error + unpaused retry ({len(q.stages)} sync stages) + Finish")

    # Scenario 5: Pre-write missing-payload error -> zero writes on disposable target disk
    with tempfile.TemporaryDirectory(prefix="apex_m44_s5_") as td:
        with QemuSession("s5_nopayload_error", args, td) as q:
            q.send_serial("inst-gui nopayload\n")
            ready = parse_kv_line(q.wait_for("[M44_INST_READY]", 30.0))
            if int(ready["payload_bytes"]) != 0:
                raise AssertionError(f"s5.ready: expected payload_bytes=0, got {ready}")
            check_state(q.send_key("ret"), "s5.to_disk", page="1", writes="0")
            check_state(q.send_key("ret"), "s5.to_confirm", page="2", writes="0")
            check_state(q.send_key("spc"), "s5.wipe", page="2", wipe="1", writes="0")
            st_err = q.send_key("ret")
            check_state(st_err, "s5.nopayload_err", page="5", fail_kind="1", writes="0")
            if "untouched" not in st_err.get("status", ""):
                raise AssertionError(f"s5.nopayload_err: expected 'untouched' in status, got {st_err}")
            px_np = q.capture("13_error_prewrite_nopayload")
            record_shot("13_error_prewrite_nopayload")
            assert_box_mostly(px_np, BOX_HDR_SAMPLE, COL_DANGER, 0.90, "13_error_prewrite_nopayload.hdr")

            check_state(q.send_key("esc"), "s5.cancel", cancel="1", writes="0")
            q.wait_for("[M44_INST_WAIT_CLOSE]", 10.0)
            q.send_key("q", expect_state=False)
            ex = parse_kv_line(q.wait_for("[M44_INST_EXIT]", 15.0))
            if ex.get("writes") != "0" or ex.get("leaks") != "0":
                raise AssertionError(f"s5.exit: {ex}")
            rc = q.shutdown()
            s5_sha = sha256_file(q.target_disk)
            if s5_sha != ZERO_DISK_SHA256:
                raise AssertionError("s5: disk modified despite missing-payload pre-write refusal")
            summary["scenarios"]["s5_nopayload_error"] = {
                "status": "PASS",
                "error_status": st_err["status"],
                "writes": 0,
                "disk_sha256": s5_sha,
                "disk_sha256_all_zero": True,
                "disk_integrity_note": "all bytes remain zero and the SHA-256 digest is unchanged",
                "leaks": 0,
                "qemu_rc": rc,
            }
            print("[M44_QMP] Scenario 5 PASS: missing-payload pre-write error with 0 writes")

    src_sha_after = sha256_file(args.disk)
    if src_sha_after != src_sha_before:
        raise AssertionError(f"Source media modified during QMP run: {src_sha_before} != {src_sha_after}")
    summary["src_disk_sha256_after"] = src_sha_after
    summary["src_disk_immutable"] = True
    summary["overall"] = "PASS"
    sum_path = os.path.join(args.out_dir, "summary.json")
    with open(sum_path, "w", encoding="utf-8") as sfh:
        json.dump(summary, sfh, indent=2)
    print(f"[M44_QMP] ALL 5 SCENARIOS PASS ({len(summary['screenshots'])} PNG screenshots) -> {sum_path}")
    return 0


def _synth_ppm(base: tuple[int, int, int],
               rects: list[tuple[tuple[int, int, int, int], tuple[int, int, int]]]) -> bytes:
    buf = bytearray(bytes(base) * (EXPECTED_W * EXPECTED_H))
    for (x0, y0, x1, y1), rgb in rects:
        row = bytes(rgb) * (x1 - x0)
        for y in range(y0, y1):
            off = (y * EXPECTED_W + x0) * 3
            buf[off : off + len(row)] = row
    return f"P6\n{EXPECTED_W} {EXPECTED_H}\n255\n".encode("ascii") + bytes(buf)


def run_self_test() -> int:
    rejected = 0

    def expect_fail(fn, name: str) -> None:
        nonlocal rejected
        try:
            fn()
        except (AssertionError, ValueError):
            rejected += 1
            return
        raise RuntimeError(f"M44 QMP self-test mutation NOT rejected: {name}")

    bg = (0x12, 0x18, 0x14)
    blank = _synth_ppm(bg, [])
    px_blank = assert_dims(blank, "blank")
    expect_fail(lambda: parse_ppm_p6(b"P3\n800 600\n255\n" + px_blank), "wrong_magic")
    expect_fail(lambda: assert_dims(b"P6\n400 240\n255\n" + b"\x00" * (400 * 240 * 3), "dim"), "wrong_dims")
    expect_fail(lambda: assert_logo_2x(px_blank, "nologo"), "missing_logo")
    expect_fail(lambda: assert_box_mostly(px_blank, BOX_HDR_SAMPLE, COL_DANGER, 0.9, "nodanger"), "missing_danger_hdr")
    expect_fail(lambda: assert_distinct(px_blank, px_blank, "same"), "identical_frames")
    expect_fail(lambda: check_state({"overflow": "1", "page": "0"}, "ovf", page="0"), "text_overflow")

    # Verify PNG writer produces valid header/IEND
    with tempfile.TemporaryDirectory(prefix="apex_m44_st_") as td:
        out_png = os.path.join(td, "t.png")
        write_png_rgb(out_png, 4, 2, b"\x10\x20\x30" * 8)
        with open(out_png, "rb") as fh:
            data = fh.read()
        assert data.startswith(b"\x89PNG\r\n\x1a\n") and data.endswith(b"IEND\xaeB`\x82")

    # Verify focus halo counter detects outer ring and ignores interior fill
    rx0, ry0, rx1, ry1 = RECT_BTN_NEXT
    ring_ppm = _synth_ppm(bg, [((rx0 - 4, ry0 - 4, rx1 + 4, ry1 + 4), COL_FOCUS), (RECT_BTN_NEXT, COL_ACCENT)])
    assert count_focus_halo(assert_dims(ring_ppm, "ring"), EXPECTED_W, RECT_BTN_NEXT) > 500
    assert count_focus_halo(px_blank, EXPECTED_W, RECT_BTN_NEXT) == 0

    # Verify kv parser preserves quoted strings with spaces and parentheses
    kv = parse_kv_line('[M44_INST_STATE] page=5 overflow=0 status="Install failed (NOT rolled back)."')
    assert kv["page"] == "5" and kv["overflow"] == "0" and kv["status"] == "Install failed (NOT rolled back)."

    # Verify QEMU command boots ISO (-boot d) and attaches slave target at index=1
    cmd = build_qemu_cmd("qemu-system-x86_64", "a.iso", "master.img", "slave.img", "/tmp/q.sock")
    assert cmd[cmd.index("-boot") + 1] == "d"
    assert any("index=1" in tok and "slave.img" in tok for tok in cmd)

    assert rejected == 6, f"Expected 6 rejected mutations, got {rejected}"
    print("[M44_QMP_SELF_TEST] PASS (6/6 negative assertions rejected + PNG/focus/KV/QEMU checks OK)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Apex OS Milestone 44-06 interactive GUI installer QMP harness")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--iso", default="build/amd64/apex_os64.iso")
    ap.add_argument("--disk", default="build/amd64/apex_disk64_m44_src.img")
    ap.add_argument("--kernel", default="build/amd64/apex_krnl64.elf")
    ap.add_argument("--out-dir", default="build/amd64/m44_qmp_artifacts")
    ap.add_argument("--timeout", type=float, default=120.0)
    args = ap.parse_args()
    if args.self_test:
        return run_self_test()
    return run_live(args)


if __name__ == "__main__":
    sys.exit(main())
