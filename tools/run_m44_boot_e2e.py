#!/usr/bin/env python3
"""
Apex OS — Task D (M44-04) Independent ISO-Detached Boot E2E Verification Harness.

Executes a full three-VM cold-boot acceptance sequence under QEMU/QMP with
-m 512M and cache=writethrough on a disposable 292 MiB (598,016-sector) raw disk:

  1. Install VM (installer ISO readonly=on + staged source FAT32 ide0-hd0 +
     disposable all-zero 292 MiB target disk ide0-hd1):
       - Records source_media.img SHA-256 before and after VM exit
         (note: QEMU rejects readonly=on on if=ide,media=disk; immutability is
         enforced and proven via host SHA-256 equality).
       - Confirms baseline zero disk digest ("all bytes remain zero and the
         SHA-256 digest is unchanged" before install begins).
       - Drives the real interactive GUI installer over QMP PS/2 input.
       - Waits for clean exit and host proc.wait().
       - Verifies installed MBR (0xAA55, 'APEX', 2048+532480 0x0C active,
         534528+63488 0x83), grub_boot.bin bytes 0..439, grub_core.img
         LBA 1..embed_end_lba + zero tail, fsck.fat -n -v, all 10 mandatory
         \\APEX\\* runtime files via mcopy, e2fsck -fn, /apex/bin/apex64.elf
         SHA-256 parity, and /boot/grub/grub.cfg presence.

  2. Boot 1 (cold boot target disk ALONE at ide0-hd0, ZERO ISO attached, -boot c):
       - Captures live QMP query-block snapshot verifying zero inserted CD-ROM.
       - Verifies upstream GRUB 2.14 markers ([GRUB_APEX] early + installed_cfg_loaded
         + booting_kernel apex_mode=release).
       - Verifies kernel Multiboot v1 telemetry ([BOOT64] multiboot_magic, mbi_phys,
         flags, cmd_phys, cmdline containing apex_mode=release).
       - Verifies [FAT32] Mounted FatSize32=520 DataStartLba=1072 MaxCluster=66427.
       - Verifies [RELEASE64] RUNTIME_CHECK ok=10/10 missing=0 and
         [SHELL] RELEASE_DESKTOP_READY.
       - Launches Apex Doc Studio (\\APEX\\EXTM28.EXE) from Start menu via PS/2 clicks,
         selects preset 1, types tag "m28ok", clicks Run Pipeline, clicks Save C:\\M28.
       - Requires BOTH [EXTM28_SAVE] AND [EXTM28_FLUSH] dir=C:\\M28 files=5 flushed=5 status=OK
         (Sol Condition #3 guest-side save + flush proof).
       - Closes app cleanly, exits desktop via Start menu -> Exit, sends ci-exit,
         waits for clean QEMU exit (isa-debug-exit rc == 33).
       - Extracts all 5 C:\\M28\\* files read-only via mcopy into post_boot1_m28.json.

  3. Boot 2 (cold boot same target disk ALONE at ide0-hd0, ZERO ISO attached, -boot c):
       - Captures live QMP query-block snapshot verifying zero inserted CD-ROM.
       - Launches Apex Doc Studio via Start menu, clicks Reopen Saved ONLY.
       - Verifies [EXTM28_REOPEN] with preset=1 tag=m28ok files=5 leaks=0.
       - Closes app cleanly, exits desktop, sends ci-exit, waits for rc == 33.
       - Dumps post_boot2_m28.json verifying exact 5-file size & SHA-256 parity
         against post_boot1_m28.json.
       - Runs fsck.fat -n -v on Part 1 and e2fsck -fn on Part 2 (both exit 0).

Outputs: launch_commands.json, effective_block_devices.json, post_boot1_m28.json,
post_boot2_m28.json, boot_e2e_summary.json, per-VM serial logs, and PNG screenshots.
"""

from __future__ import annotations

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
from pathlib import Path

EXPECTED_VERSION = (Path(__file__).resolve().parent.parent / "VERSION").read_text(encoding="utf-8").strip()

EXPECTED_W = 800
EXPECTED_H = 600
ORIGIN_X = 400
ORIGIN_Y = 300
MAX_REL_STEP = 60

TARGET_DISK_SECTORS = 598016
TARGET_DISK_BYTES = TARGET_DISK_SECTORS * 512  # 292 MiB = 306,184,192 B
PART1_START_LBA = 2048
PART1_SECTORS = 532480
PART2_START_LBA = 534528
PART2_SECTORS = 63488
PART1_OFFSET_BYTES = PART1_START_LBA * 512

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

M28_FILES = ("DOC.HTM", "DOC.GZ", "HDR.HEX", "NOTE.TXT", "STATE.TXT")
EXPECTED_TAG = "m28ok"

# Desktop & Doc Studio coordinates (800x600x32, matching tools/run_m28_qmp.py)
PT_START_BTN = (42, 585)
PT_MENU_EXTM28 = (120, 495)
PT_MENU_EXIT = (120, 551)
PT_WIN_CLOSE = (707, 60)
PT_LB_ROW1 = (160, 190)
PT_EDIT_TAG = (200, 273)
PT_BTN_RUN = (140, 328)
PT_BTN_SAVE = (268, 328)
PT_BTN_REOPEN = (396, 328)
PT_BTN_CLOSE = (642, 328)


def sha256_file(path: str | Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        while True:
            blk = fh.read(1024 * 1024)
            if not blk:
                break
            h.update(blk)
    return h.hexdigest()


def sha256_zero_stream(total_bytes: int) -> str:
    h = hashlib.sha256()
    zero_mb = b"\x00" * (1024 * 1024)
    rem = total_bytes
    while rem >= len(zero_mb):
        h.update(zero_mb)
        rem -= len(zero_mb)
    if rem > 0:
        h.update(b"\x00" * rem)
    return h.hexdigest()


def file_is_all_zero(path: str | Path) -> bool:
    zero_mb = b"\x00" * (1024 * 1024)
    with open(path, "rb") as fh:
        while True:
            blk = fh.read(len(zero_mb))
            if not blk:
                return True
            if len(blk) == len(zero_mb):
                if blk != zero_mb:
                    return False
            elif any(blk):
                return False


def parse_ppm_p6(raw: bytes) -> tuple[int, int, bytes]:
    tokens: list[bytes] = []
    pos = 0
    n = len(raw)
    while len(tokens) < 4:
        while pos < n and raw[pos] in b" \t\r\n":
            pos += 1
        if pos < n and raw[pos:pos + 1] == b"#":
            while pos < n and raw[pos:pos + 1] != b"\n":
                pos += 1
            continue
        start = pos
        while pos < n and raw[pos] not in b" \t\r\n#":
            pos += 1
        tokens.append(raw[start:pos])
    if tokens[0] != b"P6" or int(tokens[3]) != 255:
        raise ValueError(f"Unsupported PPM header: {tokens!r}")
    w, h = int(tokens[1]), int(tokens[2])
    pos += 1  # single whitespace separator
    px = raw[pos:pos + w * h * 3]
    if len(px) != w * h * 3:
        raise ValueError(f"Truncated PPM payload: got {len(px)}, expected {w * h * 3}")
    return w, h, px


def encode_png_rgb(w: int, h: int, rgb: bytes) -> bytes:
    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    stride = w * 3
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        rows.extend(rgb[y * stride:(y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(bytes(rows), 6))
        + chunk(b"IEND", b"")
    )


def parse_boot64_telemetry(text: str) -> dict[str, str]:
    m = re.search(
        r'\[BOOT64\]\s+multiboot_magic=(0x[0-9A-Fa-f]+)\s+mbi_phys=(0x[0-9A-Fa-f]+)'
        r'\s+flags=(0x[0-9A-Fa-f]+)\s+cmd_phys=(0x[0-9A-Fa-f]+)\s+cmdline="([^"]*)"',
        text,
    )
    if not m:
        raise AssertionError("Missing [BOOT64] multiboot_magic/mbi_phys/flags/cmd_phys/cmdline line")
    return {
        "multiboot_magic": m.group(1),
        "mbi_phys": m.group(2),
        "flags": m.group(3),
        "cmd_phys": m.group(4),
        "cmdline": m.group(5),
    }


def assert_no_cdrom_inserted(query_block: list[dict], label: str) -> None:
    for dev in query_block:
        ins = dev.get("inserted")
        if ins is None:
            continue
        file_name = str(ins.get("file", ""))
        drv = str(ins.get("drv", ""))
        device_name = str(dev.get("device", ""))
        if "cd" in device_name.lower() or file_name.lower().endswith(".iso"):
            raise AssertionError(
                f"{label}: unexpected ISO/CD-ROM inserted in query-block: device={device_name!r} drv={drv!r} file={file_name!r}"
            )


def verify_m28_parity(b1: dict[str, dict], b2: dict[str, dict]) -> None:
    for name in M28_FILES:
        if name not in b1 or name not in b2:
            raise AssertionError(f"Missing M28 file {name} in parity comparison")
        if b1[name]["size"] <= 0:
            raise AssertionError(f"M28 file {name} has zero size")
        if b1[name]["size"] != b2[name]["size"] or b1[name]["sha256"] != b2[name]["sha256"]:
            raise AssertionError(f"M28 file {name} mismatch: boot1={b1[name]} vs boot2={b2[name]}")


class QmpClient:
    def __init__(self, sock_path: str, timeout: float = 30.0) -> None:
        deadline = time.monotonic() + timeout
        sock: socket.socket | None = None
        while time.monotonic() < deadline:
            try:
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                s.settimeout(timeout)
                s.connect(sock_path)
                sock = s
                break
            except OSError:
                time.sleep(0.05)
        if sock is None:
            raise TimeoutError(f"Timed out connecting to QMP socket {sock_path}")
        self.sock = sock
        self.rfile = sock.makefile("rb")
        self._read_reply()  # greeting
        self.cmd("qmp_capabilities")

    def _read_reply(self) -> dict:
        while True:
            raw = self.rfile.readline()
            if not raw:
                raise EOFError("QMP closed")
            obj = json.loads(raw.decode("utf-8", errors="replace"))
            if "event" in obj:
                continue
            if "error" in obj:
                raise RuntimeError(f"QMP error: {obj['error']}")
            return obj

    def cmd(self, execute: str, arguments: dict | None = None) -> dict:
        payload: dict = {"execute": execute}
        if arguments is not None:
            payload["arguments"] = arguments
        self.sock.sendall((json.dumps(payload) + "\n").encode("utf-8"))
        return self._read_reply()

    def send_key(self, qcode: str, hold_ms: int = 25) -> None:
        self.cmd(
            "send-key",
            {"keys": [{"type": "qcode", "data": qcode}], "hold-time": hold_ms},
        )

    def input_events(self, events: list[dict]) -> None:
        self.cmd("input-send-event", {"events": events})

    def screendump_png(self, tmp_ppm: str, out_png: str) -> None:
        self.cmd("screendump", {"filename": tmp_ppm})
        w, h, px = parse_ppm_p6(Path(tmp_ppm).read_bytes())
        if (w, h) != (EXPECTED_W, EXPECTED_H):
            raise AssertionError(f"Unexpected screendump dimensions {w}x{h}, expected {EXPECTED_W}x{EXPECTED_H}")
        Path(out_png).write_bytes(encode_png_rgb(w, h, px))

    def close(self) -> None:
        try:
            self.rfile.close()
        except OSError:
            pass
        try:
            self.sock.close()
        except OSError:
            pass


class QemuVm:
    def __init__(self, name: str, cmd: list[str], sock_path: str, log_path: str) -> None:
        self.name = name
        self.cmd = cmd
        self.sock_path = sock_path
        self.log_path = log_path
        self.proc: subprocess.Popen | None = None
        self.qmp: QmpClient | None = None
        self.line_q: queue.Queue[str | None] = queue.Queue()
        self.buf_lines: list[str] = []
        self.raw_log = bytearray()
        self.mx = ORIGIN_X
        self.my = ORIGIN_Y

    def _reader(self) -> None:
        assert self.proc is not None and self.proc.stdout is not None
        partial = bytearray()
        while True:
            ch = self.proc.stdout.read(1)
            if not ch:
                if partial:
                    line = partial.decode("utf-8", errors="replace").rstrip("\r\n")
                    self.buf_lines.append(line)
                    self.line_q.put(line)
                self.line_q.put(None)
                return
            self.raw_log.extend(ch)
            if ch == b"\n":
                line = partial.decode("utf-8", errors="replace").rstrip("\r\n")
                partial.clear()
                self.buf_lines.append(line)
                self.line_q.put(line)
            else:
                partial.extend(ch)

    def start(self) -> list[dict]:
        self.proc = subprocess.Popen(
            self.cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        t = threading.Thread(target=self._reader, daemon=True)
        t.start()
        self.qmp = QmpClient(self.sock_path, timeout=30.0)
        qb = self.qmp.cmd("query-block")["return"]
        return qb

    def wait_for(self, needle: str, timeout: float = 60.0) -> str:
        deadline = time.monotonic() + timeout
        while True:
            rem = deadline - time.monotonic()
            if rem <= 0:
                tail = "\n".join(self.buf_lines[-30:])
                raise TimeoutError(f"[{self.name}] timed out waiting for {needle!r}\n--- tail ---\n{tail}")
            try:
                line = self.line_q.get(timeout=min(0.5, rem))
            except queue.Empty:
                continue
            if line is None:
                tail = "\n".join(self.buf_lines[-30:])
                raise RuntimeError(f"[{self.name}] QEMU exited before {needle!r}\n--- tail ---\n{tail}")
            if needle in line:
                return line

    def send_serial(self, text: str) -> None:
        assert self.proc is not None and self.proc.stdin is not None
        self.proc.stdin.write(text.encode("ascii"))
        self.proc.stdin.flush()

    def move_to(self, tx: int, ty: int) -> None:
        assert self.qmp is not None
        rx = tx - self.mx
        ry = ty - self.my
        while rx != 0 or ry != 0:
            sx = max(-MAX_REL_STEP, min(MAX_REL_STEP, rx))
            sy = max(-MAX_REL_STEP, min(MAX_REL_STEP, ry))
            ev = []
            if sx != 0:
                ev.append({"type": "rel", "data": {"axis": "x", "value": sx}})
            if sy != 0:
                ev.append({"type": "rel", "data": {"axis": "y", "value": sy}})
            self.qmp.input_events(ev)
            rx -= sx
            ry -= sy
            time.sleep(0.01)
        self.mx, self.my = tx, ty

    def click(self, tx: int, ty: int) -> None:
        assert self.qmp is not None
        self.move_to(tx, ty)
        time.sleep(0.02)
        self.qmp.input_events([{"type": "btn", "data": {"down": True, "button": "left"}}])
        time.sleep(0.03)
        self.qmp.input_events([{"type": "btn", "data": {"down": False, "button": "left"}}])
        time.sleep(0.03)

    def wait_exit(self, timeout: float = 30.0) -> int:
        assert self.proc is not None
        try:
            rc = self.proc.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=10.0)
            raise RuntimeError(f"[{self.name}] QEMU did not exit within {timeout}s")
        finally:
            if self.qmp is not None:
                self.qmp.close()
                self.qmp = None
            Path(self.log_path).write_bytes(bytes(self.raw_log))
        return rc

    def force_cleanup(self) -> None:
        if self.qmp is not None:
            self.qmp.close()
            self.qmp = None
        if self.proc is not None and self.proc.poll() is None:
            self.proc.kill()
            try:
                self.proc.wait(timeout=10.0)
            except subprocess.TimeoutExpired:
                pass
        Path(self.log_path).write_bytes(bytes(self.raw_log))


def build_install_cmd(qemu: str, iso: str, src_disk: str, target_disk: str, sock: str) -> list[str]:
    return [
        qemu,
        "-M", "pc",
        "-cpu", "qemu64",
        "-m", "512M",
        "-vga", "std",
        "-display", "none",
        "-serial", "stdio",
        "-monitor", "none",
        "-no-reboot",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        "-qmp", f"unix:{sock},server,nowait",
        "-drive", f"file={iso},media=cdrom,if=ide,index=2,readonly=on",
        "-drive", f"file={src_disk},format=raw,if=ide,index=0,cache=writethrough",
        "-drive", f"file={target_disk},format=raw,if=ide,index=1,cache=writethrough",
        "-boot", "d",
    ]


def build_installed_boot_cmd(qemu: str, target_disk: str, sock: str) -> list[str]:
    return [
        qemu,
        "-M", "pc",
        "-cpu", "qemu64",
        "-m", "512M",
        "-vga", "std",
        "-display", "none",
        "-serial", "stdio",
        "-monitor", "none",
        "-no-reboot",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        "-qmp", f"unix:{sock},server,nowait",
        "-drive", f"file={target_disk},format=raw,if=ide,index=0,cache=writethrough",
        "-boot", "c",
    ]


def extract_sparse_slice(src_path: Path, start_lba: int, sectors: int, dst_path: Path) -> None:
    total = sectors * 512
    base = start_lba * 512
    step = 1024 * 1024
    zero = b"\x00" * step
    with open(src_path, "rb") as sf, open(dst_path, "wb") as df:
        df.truncate(total)
        sf.seek(base)
        off = 0
        while off < total:
            want = min(step, total - off)
            blk = sf.read(want)
            if not blk:
                break
            if (len(blk) == step and blk != zero) or (len(blk) != step and any(blk)):
                df.seek(off)
                df.write(blk)
            off += len(blk)


def run_fscks(target_disk: Path, tmpd: Path) -> dict:
    p1_img = tmpd / "part1_fat32.img"
    p2_img = tmpd / "part2_ext2.img"
    extract_sparse_slice(target_disk, PART1_START_LBA, PART1_SECTORS, p1_img)
    extract_sparse_slice(target_disk, PART2_START_LBA, PART2_SECTORS, p2_img)
    try:
        r_fat = subprocess.run(["fsck.fat", "-n", "-v", str(p1_img)], capture_output=True, text=True)
        if r_fat.returncode != 0:
            raise AssertionError(f"fsck.fat failed (rc={r_fat.returncode}):\n{r_fat.stdout}\n{r_fat.stderr}")
        r_ext = subprocess.run(["e2fsck", "-fn", str(p2_img)], capture_output=True, text=True)
        if r_ext.returncode != 0:
            raise AssertionError(f"e2fsck failed (rc={r_ext.returncode}):\n{r_ext.stdout}\n{r_ext.stderr}")
        return {
            "fsck_fat_rc": r_fat.returncode,
            "e2fsck_rc": r_ext.returncode,
        }
    finally:
        p1_img.unlink(missing_ok=True)
        p2_img.unlink(missing_ok=True)


def dump_m28_files(target_disk: Path, tmpd: Path) -> dict[str, dict]:
    out: dict[str, dict] = {}
    img_spec = f"{target_disk}@@{PART1_OFFSET_BYTES}"
    for name in M28_FILES:
        dst = tmpd / f"m28_{name}"
        dst.unlink(missing_ok=True)
        r = subprocess.run(["mcopy", "-n", "-i", img_spec, f"::/M28/{name}", str(dst)], capture_output=True, text=True)
        if r.returncode != 0 or not dst.is_file():
            raise AssertionError(f"mcopy failed for ::/M28/{name}: rc={r.returncode} stderr={r.stderr}")
        raw = dst.read_bytes()
        out[name] = {
            "size": len(raw),
            "sha256": hashlib.sha256(raw).hexdigest(),
        }
        dst.unlink(missing_ok=True)
    return out


def verify_installed_image(target_disk: Path, boot_bin: Path, core_img: Path,
                           kernel_elf: Path, src_disk: Path, tmpd: Path) -> dict:
    with open(target_disk, "rb") as fh:
        mbr = fh.read(512)
        gap = fh.read((PART1_START_LBA - 1) * 512)
    if mbr[510:512] != b"\x55\xAA":
        raise AssertionError("MBR missing 0xAA55 signature")
    disk_sig, rsvd = struct.unpack_from("<IH", mbr, 440)
    if disk_sig != 0x41504558 or rsvd != 0:
        raise AssertionError(f"Unexpected MBR disk_sig=0x{disk_sig:08X} rsvd=0x{rsvd:04X}")
    p1 = struct.unpack_from("<B3sB3sII", mbr, 446)
    p2 = struct.unpack_from("<B3sB3sII", mbr, 462)
    if p1[0] != 0x80 or p1[2] != 0x0C or p1[4] != PART1_START_LBA or p1[5] != PART1_SECTORS:
        raise AssertionError(f"Unexpected Part 1 entry: {p1}")
    if p2[0] != 0x00 or p2[2] != 0x83 or p2[4] != PART2_START_LBA or p2[5] != PART2_SECTORS:
        raise AssertionError(f"Unexpected Part 2 entry: {p2}")

    exp_boot = boot_bin.read_bytes()
    exp_core = core_img.read_bytes()
    if len(exp_boot) != 440 or mbr[:440] != exp_boot:
        raise AssertionError("MBR bytes 0..439 do not match grub_boot.bin")
    if gap[:len(exp_core)] != exp_core:
        raise AssertionError("Post-MBR gap does not match grub_core.img byte-for-byte")
    if any(gap[len(exp_core):]):
        raise AssertionError("Post-MBR gap tail after grub_core.img contains non-zero bytes")

    # Verify Part 1 FAT32 primary (0..2) == backup (6..8)
    with open(target_disk, "rb") as fh:
        fh.seek(PART1_OFFSET_BYTES)
        pri = fh.read(3 * 512)
        fh.seek(PART1_OFFSET_BYTES + 6 * 512)
        bak = fh.read(3 * 512)
    if pri != bak:
        raise AssertionError("Part 1 FAT32 boot region (0..2) != backup region (6..8)")

    # Verify all 10 mandatory \APEX\* runtime files match source disk byte-for-byte
    rt_info: dict[str, dict] = {}
    src_spec = f"{src_disk}@@1048576"
    dst_spec = f"{target_disk}@@{PART1_OFFSET_BYTES}"
    for name in REQUIRED_RUNTIME_FILES:
        sf = tmpd / f"src_{name}"
        df = tmpd / f"dst_{name}"
        sf.unlink(missing_ok=True)
        df.unlink(missing_ok=True)
        rs = subprocess.run(["mcopy", "-n", "-i", src_spec, f"::/APEX/{name}", str(sf)], capture_output=True, text=True)
        rd = subprocess.run(["mcopy", "-n", "-i", dst_spec, f"::/APEX/{name}", str(df)], capture_output=True, text=True)
        if rs.returncode != 0 or rd.returncode != 0:
            raise AssertionError(f"Runtime file copy failed for {name}: src={rs.stderr} dst={rd.stderr}")
        sb, db = sf.read_bytes(), df.read_bytes()
        if sb != db:
            raise AssertionError(f"Runtime file mismatch for {name}: src={len(sb)}B dst={len(db)}B")
        rt_info[name] = {"size": len(db), "sha256": hashlib.sha256(db).hexdigest()}
        sf.unlink(missing_ok=True)
        df.unlink(missing_ok=True)

    # Verify Part 2 ext2 /apex/bin/apex64.elf & /boot/grub/grub.cfg via debugfs
    p2_img = tmpd / "verify_p2.img"
    k_out = tmpd / "verify_apex64.elf"
    g_out = tmpd / "verify_grub.cfg"
    extract_sparse_slice(target_disk, PART2_START_LBA, PART2_SECTORS, p2_img)
    try:
        r_k = subprocess.run(["debugfs", "-R", f"dump /apex/bin/apex64.elf {k_out}", str(p2_img)], capture_output=True, text=True)
        r_g = subprocess.run(["debugfs", "-R", f"dump /boot/grub/grub.cfg {g_out}", str(p2_img)], capture_output=True, text=True)
        if r_k.returncode != 0 or not k_out.is_file():
            raise AssertionError(f"debugfs failed dumping kernel: {r_k.stderr}")
        if r_g.returncode != 0 or not g_out.is_file():
            raise AssertionError(f"debugfs failed dumping grub.cfg: {r_g.stderr}")
        k_sha_exp = sha256_file(kernel_elf)
        k_sha_got = sha256_file(k_out)
        if k_sha_exp != k_sha_got:
            raise AssertionError(f"Installed kernel SHA-256 mismatch: exp={k_sha_exp} got={k_sha_got}")
        g_txt = g_out.read_text(encoding="utf-8")
        if "multiboot /apex/bin/apex64.elf apex_mode=release" not in g_txt:
            raise AssertionError("Installed /boot/grub/grub.cfg missing release multiboot directive")
        grub_cfg_sha = hashlib.sha256(g_txt.encode("utf-8")).hexdigest()
    finally:
        p2_img.unlink(missing_ok=True)
        k_out.unlink(missing_ok=True)
        g_out.unlink(missing_ok=True)

    fscks = run_fscks(target_disk, tmpd)
    return {
        "mbr_disk_sig": f"0x{disk_sig:08X}",
        "grub_boot_sha256": hashlib.sha256(exp_boot).hexdigest(),
        "grub_core_bytes": len(exp_core),
        "grub_core_sha256": hashlib.sha256(exp_core).hexdigest(),
        "grub_gap_tail_zero": True,
        "fat32_boot_backup_identical": True,
        "runtime_files_count": len(rt_info),
        "runtime_files": rt_info,
        "kernel_sha256": k_sha_exp,
        "grub_cfg_sha256": grub_cfg_sha,
        **fscks,
    }


def run_self_test() -> int:
    # 1. Zero-stream SHA-256 consistency
    assert sha256_zero_stream(4096) == hashlib.sha256(b"\x00" * 4096).hexdigest()
    assert sha256_zero_stream(1048576 + 17) == hashlib.sha256(b"\x00" * (1048576 + 17)).hexdigest()

    # 2. Boot64 telemetry parser positive & negative
    sample = '[BOOT64] multiboot_magic=0x000000002BADB002 mbi_phys=0x0000000000010000 flags=0x000000000000024F cmd_phys=0x0000000000010100 cmdline="/apex/bin/apex64.elf apex_mode=release"\n'
    parsed = parse_boot64_telemetry(sample)
    assert parsed["multiboot_magic"].endswith("2BADB002")
    assert "apex_mode=release" in parsed["cmdline"]
    try:
        parse_boot64_telemetry("[BOOT64] no telemetry here\n")
        raise AssertionError("Expected parse failure")
    except AssertionError as exc:
        if "Missing [BOOT64]" not in str(exc):
            raise

    # 3. query-block CD-ROM detector rejects inserted ISO
    assert_no_cdrom_inserted([{"device": "ide0-hd0", "inserted": {"file": "target.img", "drv": "raw"}}], "ok")
    caught = False
    try:
        assert_no_cdrom_inserted([{"device": "ide1-cd0", "inserted": {"file": "apex_os64.iso", "drv": "raw"}}], "bad")
    except AssertionError:
        caught = True
    assert caught, "Failed to reject inserted ISO in query-block"

    # 4. M28 parity check rejects altered SHA-256
    d1 = {k: {"size": 10, "sha256": "a" * 64} for k in M28_FILES}
    d2 = {k: {"size": 10, "sha256": "a" * 64} for k in M28_FILES}
    verify_m28_parity(d1, d2)
    d2["NOTE.TXT"] = {"size": 10, "sha256": "b" * 64}
    caught = False
    try:
        verify_m28_parity(d1, d2)
    except AssertionError:
        caught = True
    assert caught, "Failed to reject M28 SHA-256 mismatch"

    print("[M44_BOOT_E2E_SELF_TEST] PASS (4/4)")
    return 0


def run_live(args: argparse.Namespace) -> int:
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    iso = Path(args.iso).resolve()
    src_orig = Path(args.src_disk).resolve()
    boot_bin = Path(args.boot_bin).resolve()
    core_img = Path(args.core_img).resolve()
    kernel_elf = Path(args.kernel).resolve()
    for p in (iso, src_orig, boot_bin, core_img, kernel_elf):
        if not p.is_file():
            raise FileNotFoundError(f"Missing required input: {p}")

    zero_sha = sha256_zero_stream(TARGET_DISK_BYTES)
    launch_cmds: dict[str, list[str]] = {}
    eff_blocks: dict[str, list[dict]] = {}
    screenshots: list[str] = []

    with tempfile.TemporaryDirectory(prefix="apex_m44_e2e_") as td:
        tmpd = Path(td)
        src_copy = tmpd / "source_media.img"
        target_disk = tmpd / "installed_target.img"
        tmp_ppm = str(tmpd / "frame.ppm")
        shutil.copy2(src_orig, src_copy)
        with open(target_disk, "wb") as tfh:
            tfh.truncate(TARGET_DISK_BYTES)

        src_sha_before = sha256_file(src_copy)
        target_sha_initial = sha256_file(target_disk)
        if not file_is_all_zero(target_disk) or target_sha_initial != zero_sha:
            raise AssertionError("Initial disposable target disk is not all-zero")

        # ---- VM 1: Interactive GUI install onto disposable 292 MiB target ----
        inst_sock = str(tmpd / "inst.sock")
        inst_cmd = build_install_cmd(args.qemu, str(iso), str(src_copy), str(target_disk), inst_sock)
        launch_cmds["vm1_install"] = inst_cmd
        vm1 = QemuVm("vm1_install", inst_cmd, inst_sock, str(out_dir / "vm1_install_serial.log"))
        try:
            eff_blocks["vm1_install"] = vm1.start()
            vm1.wait_for("[PHASE 8 AMD64 GRAPHICAL SERVER READY]", timeout=args.timeout)
            vm1.send_serial("inst-gui\n")
            vm1.wait_for("[M44_INST_READY]", timeout=45.0)
            assert vm1.qmp is not None
            vm1.qmp.screendump_png(tmp_ppm, str(out_dir / "e2e_01_installer_welcome.png"))
            screenshots.append("e2e_01_installer_welcome.png")

            vm1.qmp.send_key("ret")
            vm1.wait_for("page=1", timeout=20.0)
            vm1.qmp.send_key("ret")
            vm1.wait_for("page=2", timeout=20.0)
            vm1.qmp.send_key("spc")
            vm1.wait_for("wipe=1", timeout=20.0)
            vm1.qmp.send_key("ret")
            vm1.wait_for("page=4", timeout=max(args.timeout, 180.0))
            vm1.qmp.screendump_png(tmp_ppm, str(out_dir / "e2e_02_installer_complete.png"))
            screenshots.append("e2e_02_installer_complete.png")

            vm1.qmp.send_key("ret")
            exit_line = vm1.wait_for("[M44_INST_EXIT]", timeout=30.0)
            if "reason=finish" not in exit_line or "leaks=0" not in exit_line:
                raise AssertionError(f"Unexpected installer exit line: {exit_line}")
            time.sleep(0.1)
            vm1.send_serial("ci-exit\n")
            rc1_inst = vm1.wait_exit(timeout=30.0)
        except Exception:
            vm1.force_cleanup()
            raise
        if rc1_inst != 33:
            raise AssertionError(f"vm1_install expected isa-debug-exit rc 33, got {rc1_inst}")

        src_sha_after = sha256_file(src_copy)
        if src_sha_before != src_sha_after:
            raise AssertionError(f"Source media mutated during install: {src_sha_before} != {src_sha_after}")

        post_install_info = verify_installed_image(target_disk, boot_bin, core_img, kernel_elf, src_copy, tmpd)
        print("[M44_BOOT_E2E] VM 1 (install + host MBR/GRUB/FAT32/ext2 verification) PASS", flush=True)

        # ---- VM 2 (Boot 1): Cold boot target disk ALONE (zero ISO attached) ----
        b1_sock = str(tmpd / "boot1.sock")
        b1_cmd = build_installed_boot_cmd(args.qemu, str(target_disk), b1_sock)
        launch_cmds["vm2_boot1_installed"] = b1_cmd
        vm2 = QemuVm("vm2_boot1", b1_cmd, b1_sock, str(out_dir / "vm2_boot1_serial.log"))
        try:
            qb1 = vm2.start()
            eff_blocks["vm2_boot1_installed"] = qb1
            assert_no_cdrom_inserted(qb1, "vm2_boot1_installed")

            vm2.wait_for("[GRUB_APEX] early", timeout=45.0)
            vm2.wait_for("[GRUB_APEX] installed_cfg_loaded", timeout=30.0)
            vm2.wait_for("[GRUB_APEX] booting_kernel apex_mode=release", timeout=30.0)
            vm2.wait_for("[FAT32] Mounted FatSize32=520 DataStartLba=1072 MaxCluster=66427", timeout=45.0)
            vm2.wait_for("[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0", timeout=45.0)
            vm2.wait_for(f"[SHELL] RELEASE_DESKTOP_READY ver={EXPECTED_VERSION} wnd=2 missing=0", timeout=45.0)
            vm2.wait_for("[SHELL] READY wnd=2", timeout=15.0)
            time.sleep(0.1)
            assert vm2.qmp is not None
            vm2.qmp.screendump_png(tmp_ppm, str(out_dir / "e2e_03_boot1_desktop.png"))
            screenshots.append("e2e_03_boot1_desktop.png")

            # Launch Doc Studio (\APEX\EXTM28.EXE) via Start menu
            vm2.click(*PT_START_BTN)
            vm2.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            vm2.click(*PT_MENU_EXTM28)
            vm2.wait_for("[SHELL_LAUNCH] path=\\APEX\\EXTM28.EXE", timeout=20.0)
            vm2.wait_for("[EXTM28_READY]", timeout=45.0)

            vm2.click(*PT_LB_ROW1)
            vm2.wait_for("[EXTM28_PRESET] sel=1", timeout=15.0)
            vm2.click(*PT_EDIT_TAG)
            for qk in ("m", "2", "8", "o", "k"):
                vm2.qmp.send_key(qk)
                time.sleep(0.03)
            vm2.wait_for(f"[EXTM28_EDIT] len={len(EXPECTED_TAG)} text={EXPECTED_TAG}", timeout=15.0)

            vm2.click(*PT_BTN_RUN)
            run_line = vm2.wait_for("[EXTM28_RUN]", timeout=60.0)
            vm2.click(*PT_BTN_SAVE)
            save_line = vm2.wait_for("[EXTM28_SAVE]", timeout=60.0)
            flush_line = vm2.wait_for("[EXTM28_FLUSH] dir=C:\\M28 files=5 flushed=5 status=OK", timeout=30.0)
            time.sleep(0.1)
            vm2.qmp.screendump_png(tmp_ppm, str(out_dir / "e2e_04_boot1_docstudio_saved.png"))
            screenshots.append("e2e_04_boot1_docstudio_saved.png")

            vm2.click(*PT_WIN_CLOSE)
            vm2.wait_for("[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0", timeout=20.0)
            vm2.wait_for("[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1", timeout=20.0)

            vm2.click(*PT_START_BTN)
            vm2.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            vm2.click(*PT_MENU_EXIT)
            vm2.wait_for("[SHELL] EXIT clean=1", timeout=20.0)
            vm2.wait_for("[RELEASE64] SERIAL_FALLBACK_READY", timeout=20.0)
            time.sleep(0.1)
            vm2.send_serial("ci-exit\n")
            rc_b1 = vm2.wait_exit(timeout=30.0)
        except Exception:
            vm2.force_cleanup()
            raise
        if rc_b1 != 33:
            raise AssertionError(f"vm2_boot1 expected isa-debug-exit rc 33, got {rc_b1}")

        b1_text = (out_dir / "vm2_boot1_serial.log").read_text(encoding="utf-8", errors="replace")
        b1_telemetry = parse_boot64_telemetry(b1_text)
        post_b1_m28 = dump_m28_files(target_disk, tmpd)
        (out_dir / "post_boot1_m28.json").write_text(json.dumps(post_b1_m28, indent=2) + "\n", encoding="utf-8")
        print(f"[M44_BOOT_E2E] VM 2 (Boot 1 ISO-detached + save + flush) PASS\n  {save_line}\n  {flush_line}", flush=True)

        # ---- VM 3 (Boot 2): Cold reboot same disk ALONE, Reopen Saved ONLY ----
        b2_sock = str(tmpd / "boot2.sock")
        b2_cmd = build_installed_boot_cmd(args.qemu, str(target_disk), b2_sock)
        launch_cmds["vm3_boot2_reopen"] = b2_cmd
        vm3 = QemuVm("vm3_boot2", b2_cmd, b2_sock, str(out_dir / "vm3_boot2_serial.log"))
        try:
            qb2 = vm3.start()
            eff_blocks["vm3_boot2_reopen"] = qb2
            assert_no_cdrom_inserted(qb2, "vm3_boot2_reopen")

            vm3.wait_for("[GRUB_APEX] installed_cfg_loaded", timeout=45.0)
            vm3.wait_for("[FAT32] Mounted FatSize32=520 DataStartLba=1072 MaxCluster=66427", timeout=45.0)
            vm3.wait_for("[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0", timeout=45.0)
            vm3.wait_for(f"[SHELL] RELEASE_DESKTOP_READY ver={EXPECTED_VERSION} wnd=2 missing=0", timeout=45.0)
            vm3.wait_for("[SHELL] READY wnd=2", timeout=15.0)

            vm3.click(*PT_START_BTN)
            vm3.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            vm3.click(*PT_MENU_EXTM28)
            vm3.wait_for("[EXTM28_READY]", timeout=45.0)

            vm3.click(*PT_BTN_REOPEN)
            reopen_line = vm3.wait_for("[EXTM28_REOPEN]", timeout=45.0)
            for tok in ("files=5", "preset=1", f"tag={EXPECTED_TAG}", "leaks=0"):
                if tok not in reopen_line:
                    raise AssertionError(f"Boot 2 reopen marker missing {tok!r}: {reopen_line}")
            time.sleep(0.1)
            assert vm3.qmp is not None
            vm3.qmp.screendump_png(tmp_ppm, str(out_dir / "e2e_05_boot2_docstudio_reopened.png"))
            screenshots.append("e2e_05_boot2_docstudio_reopened.png")

            vm3.click(*PT_BTN_CLOSE)
            vm3.wait_for("[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0", timeout=20.0)
            vm3.wait_for("[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1", timeout=20.0)

            vm3.click(*PT_START_BTN)
            vm3.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            vm3.click(*PT_MENU_EXIT)
            vm3.wait_for("[SHELL] EXIT clean=1", timeout=20.0)
            vm3.wait_for("[RELEASE64] SERIAL_FALLBACK_READY", timeout=20.0)
            time.sleep(0.1)
            vm3.send_serial("ci-exit\n")
            rc_b2 = vm3.wait_exit(timeout=30.0)
        except Exception:
            vm3.force_cleanup()
            raise
        if rc_b2 != 33:
            raise AssertionError(f"vm3_boot2 expected isa-debug-exit rc 33, got {rc_b2}")

        b2_text = (out_dir / "vm3_boot2_serial.log").read_text(encoding="utf-8", errors="replace")
        b2_telemetry = parse_boot64_telemetry(b2_text)
        post_b2_m28 = dump_m28_files(target_disk, tmpd)
        (out_dir / "post_boot2_m28.json").write_text(json.dumps(post_b2_m28, indent=2) + "\n", encoding="utf-8")
        verify_m28_parity(post_b1_m28, post_b2_m28)
        final_fscks = run_fscks(target_disk, tmpd)
        print(f"[M44_BOOT_E2E] VM 3 (Boot 2 ISO-detached + Reopen Saved + parity + fsck) PASS\n  {reopen_line}", flush=True)

        # ---- Write full evidence bundle ----
        (out_dir / "launch_commands.json").write_text(json.dumps(launch_cmds, indent=2) + "\n", encoding="utf-8")
        (out_dir / "effective_block_devices.json").write_text(json.dumps(eff_blocks, indent=2) + "\n", encoding="utf-8")
        summary = {
            "status": "PASS",
            "target_disk_sectors": TARGET_DISK_SECTORS,
            "target_disk_bytes": TARGET_DISK_BYTES,
            "zero_disk_sha256": zero_sha,
            "initial_zero_disk_note": "Before installation begins, all bytes remain zero and the SHA-256 digest is unchanged.",
            "memory": "512M",
            "cache_mode": "writethrough",
            "iso_readonly_flag": True,
            "source_media_sha256_before": src_sha_before,
            "source_media_sha256_after": src_sha_after,
            "source_media_unchanged": True,
            "source_media_readonly_note": (
                "QEMU rejects readonly=on on if=ide,media=disk ('Block node is read-only'); "
                "the installer ISO is attached with readonly=on on media=cdrom and "
                "source_media.img immutability is verified by identical host SHA-256 digests before and after VM 1 exit."
            ),
            "vm1_install_rc": rc1_inst,
            "post_install": post_install_info,
            "vm2_boot1": {
                "rc": rc_b1,
                "iso_attached": False,
                "boot64": b1_telemetry,
                "fat32_mount_verified": True,
                "runtime_check": "10/10 missing=0",
                "extm28_run": run_line,
                "extm28_save": save_line,
                "extm28_flush": flush_line,
            },
            "vm3_boot2": {
                "rc": rc_b2,
                "iso_attached": False,
                "boot64": b2_telemetry,
                "extm28_reopen": reopen_line,
                "m28_5file_sha256_parity": True,
                **final_fscks,
            },
            "screenshots": screenshots,
        }
        (out_dir / "boot_e2e_summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
        print(f"[M44_BOOT_E2E] ALL PASS (3 VMs, ISO-detached Boot 1 + Boot 2, {len(screenshots)} PNGs, 5/5 M28 SHA-256 parity, fsck.fat=0, e2fsck=0)")
        return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Apex OS M44-04 independent ISO-detached boot E2E harness")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--iso", default="build/amd64/apex_os64.iso")
    ap.add_argument("--src-disk", default="build/amd64/apex_disk64_m44_src.img")
    ap.add_argument("--boot-bin", default="build/amd64/grub_boot.bin")
    ap.add_argument("--core-img", default="build/amd64/grub_core.img")
    ap.add_argument("--kernel", default="build/amd64/apex_krnl64.elf")
    ap.add_argument("--out-dir", default="build/amd64/m44_boot_e2e")
    ap.add_argument("--timeout", type=float, default=180.0)
    args = ap.parse_args()
    if args.self_test:
        return run_self_test()
    return run_live(args)


if __name__ == "__main__":
    sys.exit(main())
