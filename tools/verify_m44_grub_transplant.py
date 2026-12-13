#!/usr/bin/env python3
"""Apex OS M44 (Task D / M44-04) — Checkpoint 1 Independent GRUB 2.14 Transplant Test.

Builds a fresh 320 MiB (655,360 sectors) disk image from scratch WITHOUT running
grub-bios-setup on it — stamping only grub_boot.bin (440 B), Apex MBR signature/table
(440..511), grub_core.img (LBA 1..embed_end_lba), a formatted 260 MiB FAT32 Part 1,
and a formatted 59 MiB ext2 Part 2 containing /boot/grub/grub.cfg and /apex/bin/apex64.elf.

Verifies two independent QEMU boots (-machine pc -m 512M -boot c, zero ISO):
  1. Positive transplant: installed grub.cfg on hd0,msdos2 loads with zero ISO attached,
     logs resolved $prefix/$root/$cmdpath, and boots apex_krnl64.elf in apex_mode=release.
  2. Negative missing-config + armed decoy disk (index=1): removing /boot/grub/grub.cfg
     from index=0 prints [GRUB_APEX] ERR_MISSING_CFG, NEVER loads [GRUB_APEX] DECOY_BOOTED_FAIL,
     NEVER enters the kernel or a GRUB shell prompt, and halts.

Usage:
  python3 -B tools/verify_m44_grub_transplant.py --self-test
  python3 -B tools/verify_m44_grub_transplant.py \
    --boot-bin build/amd64/grub_boot.bin \
    --core-img build/amd64/grub_core.img \
    --kernel build/amd64/apex_krnl64.elf \
    --out-dir build/amd64/m44_grub_checkpoint1 \
    --timeout 45
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from pathlib import Path

SECTOR_SIZE = 512
DISK_SECTORS = 655360  # 320 MiB (distinct from 292 MiB extraction fixture)
DISK_BYTES = DISK_SECTORS * SECTOR_SIZE  # 335,544,320 bytes
PART1_START = 2048
PART1_SECTORS = 532480  # 260 MiB FAT32
PART2_START = 534528
PART2_SECTORS = DISK_SECTORS - PART2_START  # 120,832 sectors = 59 MiB ext2

INSTALLED_CFG = """\
serial --unit=0 --speed=115200 --word=8 --parity=no --stop=1
terminal_input serial
terminal_output serial
echo "[GRUB_APEX] installed_cfg_loaded root=$root prefix=$prefix"
set timeout=0
set default=0
menuentry "Apex OS Installed (Checkpoint 1)" {
    echo "[GRUB_APEX] booting_kernel apex_mode=release"
    multiboot /apex/bin/apex64.elf apex_mode=release
    boot
}
"""

DECOY_CFG = """\
serial --unit=0 --speed=115200 --word=8 --parity=no --stop=1
terminal_input serial
terminal_output serial
echo "[GRUB_APEX] DECOY_BOOTED_FAIL root=$root prefix=$prefix"
set timeout=0
set default=0
menuentry "DECOY" {
    multiboot /apex/bin/apex64.elf apex_mode=release
    boot
}
"""


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            b = f.read(1024 * 1024)
            if not b:
                break
            h.update(b)
    return h.hexdigest()


class QmpClient:
    def __init__(self, sock_path: Path, timeout: float = 15.0) -> None:
        deadline = time.monotonic() + timeout
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.settimeout(2.0)
        while True:
            try:
                self.sock.connect(str(sock_path))
                break
            except OSError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.05)
        self.buf = b""
        self.greeting = self._read_msg(timeout=5.0)
        self.cmd("qmp_capabilities")

    def _read_msg(self, timeout: float = 5.0) -> dict:
        deadline = time.monotonic() + timeout
        while b"\n" not in self.buf:
            if time.monotonic() >= deadline:
                raise TimeoutError("QMP read timeout")
            chunk = self.sock.recv(65536)
            if not chunk:
                raise EOFError("QMP socket closed")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return json.loads(line.decode("utf-8", errors="replace"))

    def cmd(self, execute: str, arguments: dict | None = None, timeout: float = 5.0) -> dict:
        payload: dict = {"execute": execute}
        if arguments:
            payload["arguments"] = arguments
        self.sock.sendall((json.dumps(payload) + "\r\n").encode("utf-8"))
        while True:
            msg = self._read_msg(timeout=timeout)
            if "return" in msg or "error" in msg:
                return msg

    def close(self) -> None:
        try:
            self.sock.close()
        except OSError:
            pass


def build_mbr(boot_bin: bytes) -> bytes:
    assert len(boot_bin) == 440
    sig = b"APEX\x00\x00"  # bytes 440..445
    p0 = struct.pack(
        "<BBBBBBBBII", 0x80, 0x20, 0x21, 0x00, 0x0C, 0xFE, 0xFF, 0xFF, PART1_START, PART1_SECTORS
    )
    p1 = struct.pack(
        "<BBBBBBBBII", 0x00, 0xFE, 0xFF, 0xFF, 0x83, 0xFE, 0xFF, 0xFF, PART2_START, PART2_SECTORS
    )
    mbr = boot_bin + sig + p0 + p1 + (b"\x00" * 32) + b"\x55\xAA"
    assert len(mbr) == 512
    return mbr


def assemble_disk(
    out_img: Path,
    boot_bin: bytes | None,
    core_img: bytes | None,
    kernel_path: Path,
    grub_cfg_text: str,
    fat_vol_id: str,
    ext2_uuid: str,
    fat_label: str,
    ext2_label: str,
    stage_fat_grub_cfg: bool = False,
) -> None:
    with tempfile.TemporaryDirectory(prefix="apex_m44_mkdisk_") as td:
        td_p = Path(td)
        part1_p = td_p / "part1.fat32"
        part2_p = td_p / "part2.ext2"
        root_dir = td_p / "ext2_root"
        (root_dir / "boot" / "grub").mkdir(parents=True)
        (root_dir / "apex" / "bin").mkdir(parents=True)
        (root_dir / "boot" / "grub" / "grub.cfg").write_text(grub_cfg_text, encoding="utf-8")
        shutil.copy2(kernel_path, root_dir / "apex" / "bin" / "apex64.elf")

        with open(part1_p, "wb") as f:
            f.truncate(PART1_SECTORS * SECTOR_SIZE)
        subprocess.run(
            [
                "mkfs.fat",
                "-F", "32",
                "-s", "8",
                "-R", "32",
                "-f", "2",
                "-h", str(PART1_START),
                "-n", fat_label,
                "-i", fat_vol_id,
                str(part1_p),
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        if stage_fat_grub_cfg:
            fat_cfg = td_p / "decoy_grub.cfg"
            fat_cfg.write_text(grub_cfg_text, encoding="utf-8")
            subprocess.run(["mmd", "-i", str(part1_p), "::/boot", "::/boot/grub"], check=True)
            subprocess.run(["mcopy", "-i", str(part1_p), str(fat_cfg), "::/boot/grub/grub.cfg"], check=True)

        mke2fs = shutil.which("mke2fs") or "/sbin/mke2fs"
        with open(part2_p, "wb") as f:
            f.truncate(PART2_SECTORS * SECTOR_SIZE)
        subprocess.run(
            [
                mke2fs,
                "-q",
                "-F",
                "-t", "ext2",
                "-b", "4096",
                "-I", "128",
                "-r", "1",
                "-O", "filetype",
                "-L", ext2_label,
                "-U", ext2_uuid,
                "-d", str(root_dir),
                str(part2_p),
                str(PART2_SECTORS // 8),
            ],
            check=True,
            capture_output=True,
            text=True,
        )

        # Assemble raw 320 MiB disk without invoking grub-bios-setup.
        with open(out_img, "wb") as f:
            f.truncate(DISK_BYTES)
            f.seek(0)
            f.write(build_mbr(boot_bin if boot_bin is not None else (b"\x00" * 440)))
            if core_img is not None:
                assert len(core_img) <= 2047 * SECTOR_SIZE
                f.seek(SECTOR_SIZE)
                f.write(core_img)
            f.seek(PART1_START * SECTOR_SIZE)
            with open(part1_p, "rb") as p1:
                shutil.copyfileobj(p1, f, length=4 * 1024 * 1024)
            f.seek(PART2_START * SECTOR_SIZE)
            with open(part2_p, "rb") as p2:
                shutil.copyfileobj(p2, f, length=4 * 1024 * 1024)

    assert out_img.stat().st_size == DISK_BYTES


def remove_grub_cfg(disk_img: Path) -> None:
    debugfs = shutil.which("debugfs") or "/sbin/debugfs"
    with tempfile.TemporaryDirectory(prefix="apex_m44_rmcfg_") as td:
        part2_p = Path(td) / "part2.ext2"
        with open(disk_img, "r+b") as f:
            f.seek(PART2_START * SECTOR_SIZE)
            with open(part2_p, "wb") as p2:
                rem = PART2_SECTORS * SECTOR_SIZE
                while rem > 0:
                    chunk = f.read(min(rem, 4 * 1024 * 1024))
                    p2.write(chunk)
                    rem -= len(chunk)
            subprocess.run(
                [debugfs, "-w", "-R", "rm /boot/grub/grub.cfg", str(part2_p)],
                check=True,
                capture_output=True,
                text=True,
            )
            f.seek(PART2_START * SECTOR_SIZE)
            with open(part2_p, "rb") as p2:
                shutil.copyfileobj(p2, f, length=4 * 1024 * 1024)


def run_qemu_case(
    argv: list[str],
    qmp_sock: Path,
    timeout: float,
    stop_marker: str | None = None,
    quiet_after_marker: str | None = None,
    quiet_seconds: float = 6.0,
) -> dict:
    if qmp_sock.exists():
        qmp_sock.unlink()

    proc = subprocess.Popen(
        argv,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    chunks: list[bytes] = []
    lock = threading.Lock()
    last_rx = [time.monotonic()]
    marker_seen_at: list[float | None] = [None]
    stop_hit = threading.Event()

    def reader() -> None:
        assert proc.stdout is not None
        while True:
            data = proc.stdout.read(256)
            if not data:
                break
            now = time.monotonic()
            with lock:
                chunks.append(data)
                last_rx[0] = now
                text = b"".join(chunks).decode("utf-8", errors="replace")
                if stop_marker and stop_marker in text:
                    stop_hit.set()
                if quiet_after_marker and marker_seen_at[0] is None and quiet_after_marker in text:
                    marker_seen_at[0] = now

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    qmp: QmpClient | None = None
    query_block: dict | None = None
    final_status: dict | None = None
    termination_reason = "unknown"

    try:
        qmp = QmpClient(qmp_sock, timeout=12.0)
        query_block = qmp.cmd("query-block")
        qmp.cmd("cont")
    except Exception as exc:
        query_block = {"error": f"QMP attach failed: {exc}"}

    deadline = time.monotonic() + timeout
    while True:
        rc = proc.poll()
        if rc is not None:
            termination_reason = f"guest_self_exit_rc_{rc}"
            break
        now = time.monotonic()
        if stop_marker and stop_hit.is_set():
            # Allow a brief drain so trailing release lines flush to serial.
            time.sleep(0.75)
            if qmp is not None:
                try:
                    final_status = qmp.cmd("query-status")
                    qmp.cmd("quit")
                except Exception:
                    pass
            termination_reason = "stop_marker_reached_qmp_quit"
            break
        with lock:
            m_at = marker_seen_at[0]
            lr = last_rx[0]
        if quiet_after_marker and m_at is not None and (now - lr) >= quiet_seconds:
            if qmp is not None:
                try:
                    final_status = qmp.cmd("query-status")
                    qmp.cmd("quit")
                except Exception:
                    pass
            termination_reason = f"halted_quiet_{quiet_seconds:.1f}s_after_marker"
            break
        if now >= deadline:
            if qmp is not None:
                try:
                    final_status = qmp.cmd("query-status")
                    qmp.cmd("quit")
                except Exception:
                    pass
            termination_reason = "timeout"
            break
        time.sleep(0.1)

    try:
        rc = proc.wait(timeout=10.0)
    except subprocess.TimeoutExpired:
        proc.kill()
        rc = proc.wait(timeout=5.0)
    t.join(timeout=5.0)
    if qmp is not None:
        qmp.close()

    with lock:
        serial_text = b"".join(chunks).decode("utf-8", errors="replace")

    return {
        "argv": argv,
        "returncode": rc,
        "termination_reason": termination_reason,
        "query_block": query_block,
        "final_query_status": final_status,
        "serial_text": serial_text,
    }


def extract_inserted_blocks(query_block: dict | None) -> list[dict]:
    if not isinstance(query_block, dict) or not isinstance(query_block.get("return"), list):
        return []
    inserted = []
    for entry in query_block["return"]:
        if "inserted" in entry and isinstance(entry["inserted"], dict):
            ins = entry["inserted"]
            inserted.append(
                {
                    "device": entry.get("device"),
                    "qdev": entry.get("qdev"),
                    "type": entry.get("type"),
                    "removable": entry.get("removable"),
                    "ro": ins.get("ro"),
                    "drv": ins.get("drv"),
                    "file": ins.get("file"),
                    "cache": ins.get("cache"),
                }
            )
    return inserted


def parse_early_vars(serial_text: str) -> dict | None:
    m = re.search(
        r"\[GRUB_APEX\]\s+early\s+prefix=(\S*)\s+root=(\S*)\s+cmdpath=(\S*)",
        serial_text,
    )
    if not m:
        return None
    return {"prefix": m.group(1), "root": m.group(2), "cmdpath": m.group(3)}


def evaluate_results(pos: dict, neg: dict) -> tuple[list[str], dict]:
    errors: list[str] = []
    pos_text = pos.get("serial_text", "")
    neg_text = neg.get("serial_text", "")

    pos_blocks = extract_inserted_blocks(pos.get("query_block"))
    neg_blocks = extract_inserted_blocks(neg.get("query_block"))

    pos_early = parse_early_vars(pos_text)
    neg_early = parse_early_vars(neg_text)

    if len(pos_blocks) != 1:
        errors.append(f"Positive boot expected exactly 1 inserted block device, got {len(pos_blocks)}")
    else:
        b0 = pos_blocks[0]
        if b0.get("removable") is True or str(b0.get("file", "")).endswith(".iso"):
            errors.append(f"Positive boot unexpectedly attached ISO/removable media: {b0}")

    if pos_early is None:
        errors.append("Positive boot missing '[GRUB_APEX] early prefix=... root=... cmdpath=...'")
    else:
        if pos_early["root"] != "hd0,msdos2":
            errors.append(f"Positive boot resolved unexpected root={pos_early['root']!r}, expected 'hd0,msdos2'")
        if pos_early["prefix"] != "(hd0,msdos2)/boot/grub":
            errors.append(f"Positive boot resolved unexpected prefix={pos_early['prefix']!r}, expected '(hd0,msdos2)/boot/grub'")

    if "[GRUB_APEX] installed_cfg_loaded" not in pos_text:
        errors.append("Positive boot missing '[GRUB_APEX] installed_cfg_loaded'")
    if "[GRUB_APEX] booting_kernel apex_mode=release" not in pos_text:
        errors.append("Positive boot missing '[GRUB_APEX] booting_kernel apex_mode=release'")
    if "[RELEASE64] BOOT_MODE=release" not in pos_text:
        errors.append("Positive boot missing kernel marker '[RELEASE64] BOOT_MODE=release'")
    if "[GRUB_APEX] ERR_MISSING_CFG" in pos_text:
        errors.append("Positive boot unexpectedly emitted ERR_MISSING_CFG")

    if len(neg_blocks) != 2:
        errors.append(f"Negative decoy boot expected exactly 2 inserted disks, got {len(neg_blocks)}")
    else:
        for b in neg_blocks:
            if b.get("removable") is True or str(b.get("file", "")).endswith(".iso"):
                errors.append(f"Negative decoy boot unexpectedly attached ISO/removable media: {b}")

    if neg_early is None:
        errors.append("Negative boot missing '[GRUB_APEX] early prefix=... root=... cmdpath=...'")
    if "[GRUB_APEX] ERR_MISSING_CFG" not in neg_text:
        errors.append("Negative boot missing '[GRUB_APEX] ERR_MISSING_CFG'")
    for forbidden in (
        "[GRUB_APEX] DECOY_BOOTED_FAIL",
        "[GRUB_APEX] installed_cfg_loaded",
        "[GRUB_APEX] booting_kernel",
        "[RELEASE64]",
        "grub rescue>",
        "grub>",
    ):
        if forbidden in neg_text:
            errors.append(f"Negative boot unexpectedly emitted forbidden string: {forbidden!r}")

    neg_reason = neg.get("termination_reason", "")
    if not (neg_reason.startswith("guest_self_exit_") or neg_reason.startswith("halted_quiet_")):
        errors.append(f"Negative boot did not halt cleanly: termination_reason={neg_reason!r}")

    summary = {
        "status": "PASS" if not errors else "FAIL",
        "positive": {
            "termination_reason": pos.get("termination_reason"),
            "returncode": pos.get("returncode"),
            "early_vars": pos_early,
            "inserted_blocks": pos_blocks,
            "final_query_status": pos.get("final_query_status"),
            "installed_cfg_loaded": "[GRUB_APEX] installed_cfg_loaded" in pos_text,
            "kernel_release_mode_entered": "[RELEASE64] BOOT_MODE=release" in pos_text,
        },
        "negative_missing_cfg_with_decoy": {
            "termination_reason": neg_reason,
            "returncode": neg.get("returncode"),
            "early_vars": neg_early,
            "inserted_blocks": neg_blocks,
            "final_query_status": neg.get("final_query_status"),
            "err_missing_cfg_seen": "[GRUB_APEX] ERR_MISSING_CFG" in neg_text,
            "decoy_booted": "[GRUB_APEX] DECOY_BOOTED_FAIL" in neg_text,
            "kernel_entered": "[RELEASE64]" in neg_text,
            "grub_shell_entered": ("grub>" in neg_text or "grub rescue>" in neg_text),
        },
        "errors": errors,
    }
    return errors, summary


def run_self_test() -> int:
    good_pos = {
        "termination_reason": "stop_marker_reached_qmp_quit",
        "returncode": 0,
        "query_block": {
            "return": [
                {"device": "ide0-hd0", "type": "unknown", "removable": False, "inserted": {"file": "transplant.img", "ro": False, "drv": "raw"}}
            ]
        },
        "serial_text": (
            "[GRUB_APEX] early prefix=(hd0,msdos2)/boot/grub root=hd0,msdos2 cmdpath=\n"
            "[GRUB_APEX] installed_cfg_loaded root=hd0,msdos2 prefix=(hd0,msdos2)/boot/grub\n"
            "[GRUB_APEX] booting_kernel apex_mode=release\n"
            "[RELEASE64] BOOT_MODE=release version=0.4.5\n"
        ),
    }
    good_neg = {
        "termination_reason": "guest_self_exit_rc_0",
        "returncode": 0,
        "query_block": {
            "return": [
                {"device": "ide0-hd0", "type": "unknown", "removable": False, "inserted": {"file": "transplant_nocfg.img", "ro": False, "drv": "raw"}},
                {"device": "ide0-hd1", "type": "unknown", "removable": False, "inserted": {"file": "decoy.img", "ro": True, "drv": "raw"}},
            ]
        },
        "serial_text": (
            "[GRUB_APEX] early prefix=(hd0,msdos2)/boot/grub root=hd0,msdos2 cmdpath=\n"
            "[GRUB_APEX] ERR_MISSING_CFG root=hd0,msdos2\n"
        ),
    }
    errs, _ = evaluate_results(good_pos, good_neg)
    if errs:
        sys.stderr.write(f"[M44_TRANSPLANT_SELF_TEST] FAIL baseline rejected: {errs}\n")
        return 1

    import copy
    muts = [
        ("m1_missing_early", lambda p, n: p.update(serial_text=p["serial_text"].replace("early prefix", "x"))),
        ("m2_wrong_root", lambda p, n: p.update(serial_text=p["serial_text"].replace("root=hd0,msdos2", "root=hd1,msdos2"))),
        ("m3_missing_kernel_release", lambda p, n: p.update(serial_text=p["serial_text"].replace("BOOT_MODE=release", "BOOT_MODE=test"))),
        ("m4_iso_attached", lambda p, n: p["query_block"]["return"].append({"device": "ide1-cd0", "removable": True, "inserted": {"file": "boot.iso", "ro": True}})),
        ("m5_decoy_booted", lambda p, n: n.update(serial_text=n["serial_text"] + "[GRUB_APEX] DECOY_BOOTED_FAIL\n")),
        ("m6_grub_rescue_shell", lambda p, n: n.update(serial_text=n["serial_text"] + "grub rescue>\n")),
    ]
    for name, fn in muts:
        pc, nc = copy.deepcopy(good_pos), copy.deepcopy(good_neg)
        fn(pc, nc)
        me, _ = evaluate_results(pc, nc)
        if not me:
            sys.stderr.write(f"[M44_TRANSPLANT_SELF_TEST] FAIL mutation not rejected: {name}\n")
            return 1

    print(f"[M44_TRANSPLANT_SELF_TEST] PASS ({len(muts)}/{len(muts)} negative transplant mutations rejected)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Verify independent GRUB 2.14 stage transplant in QEMU.")
    ap.add_argument("--boot-bin", type=Path)
    ap.add_argument("--core-img", type=Path)
    ap.add_argument("--kernel", type=Path)
    ap.add_argument("--out-dir", type=Path)
    ap.add_argument("--timeout", type=float, default=45.0)
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    if not (args.boot_bin and args.core_img and args.kernel and args.out_dir):
        sys.stderr.write("[M44_TRANSPLANT] ERROR: --boot-bin, --core-img, --kernel, and --out-dir are required\n")
        return 2

    boot_bin = args.boot_bin.read_bytes()
    core_img = args.core_img.read_bytes()
    if len(boot_bin) != 440:
        sys.stderr.write(f"[M44_TRANSPLANT] FAIL: boot_bin must be 440 bytes, got {len(boot_bin)}\n")
        return 1
    if len(core_img) == 0 or len(core_img) % 512 != 0 or len(core_img) > 2047 * 512:
        sys.stderr.write(f"[M44_TRANSPLANT] FAIL: invalid core_img size: {len(core_img)}\n")
        return 1

    args.out_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="apex_m44_transplant_") as td:
        td_p = Path(td)
        pos_img = td_p / "transplant.img"
        neg_img = td_p / "transplant_nocfg.img"
        decoy_img = td_p / "decoy.img"

        pos_uuid = str(uuid.uuid4())
        decoy_uuid = str(uuid.uuid4())
        assemble_disk(
            pos_img,
            boot_bin=boot_bin,
            core_img=core_img,
            kernel_path=args.kernel,
            grub_cfg_text=INSTALLED_CFG,
            fat_vol_id="41505831",
            ext2_uuid=pos_uuid,
            fat_label="APEX_SYS",
            ext2_label="APEX_ROOT",
            stage_fat_grub_cfg=False,
        )
        shutil.copy2(pos_img, neg_img)
        remove_grub_cfg(neg_img)
        assemble_disk(
            decoy_img,
            boot_bin=None,
            core_img=None,
            kernel_path=args.kernel,
            grub_cfg_text=DECOY_CFG,
            fat_vol_id="44454331",
            ext2_uuid=decoy_uuid,
            fat_label="DECOY_SYS",
            ext2_label="APEX_ROOT",
            stage_fat_grub_cfg=True,
        )

        decoy_sha_before = sha256_file(decoy_img)

        pos_qmp = td_p / "pos.qmp"
        pos_argv = [
            "qemu-system-x86_64",
            "-machine", "pc",
            "-m", "512M",
            "-vga", "std",
            "-serial", "stdio",
            "-display", "none",
            "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
            "-no-reboot",
            "-qmp", f"unix:{pos_qmp},server=on,wait=off",
            "-drive", f"file={pos_img},format=raw,if=ide,index=0,media=disk,cache=writethrough",
            "-boot", "c",
            "-S",
        ]
        pos_res = run_qemu_case(
            pos_argv,
            qmp_sock=pos_qmp,
            timeout=args.timeout,
            stop_marker="[RELEASE64] BOOT_MODE=release",
        )

        neg_qmp = td_p / "neg.qmp"
        neg_argv = [
            "qemu-system-x86_64",
            "-machine", "pc",
            "-m", "512M",
            "-vga", "std",
            "-serial", "stdio",
            "-display", "none",
            "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
            "-no-reboot",
            "-qmp", f"unix:{neg_qmp},server=on,wait=off",
            "-drive", f"file={neg_img},format=raw,if=ide,index=0,media=disk,cache=writethrough",
            "-drive", f"file={decoy_img},format=raw,if=ide,index=1,media=disk,cache=writethrough",
            "-boot", "c",
            "-S",
        ]
        neg_res = run_qemu_case(
            neg_argv,
            qmp_sock=neg_qmp,
            timeout=args.timeout,
            quiet_after_marker="[GRUB_APEX] ERR_MISSING_CFG",
            quiet_seconds=6.0,
        )
        decoy_sha_after = sha256_file(decoy_img)

    (args.out_dir / "transplant_serial.log").write_text(pos_res["serial_text"], encoding="utf-8")
    (args.out_dir / "transplant_launch.json").write_text(
        json.dumps({"argv": pos_res["argv"]}, indent=2) + "\n", encoding="utf-8"
    )
    (args.out_dir / "transplant_query_block.json").write_text(
        json.dumps(pos_res["query_block"], indent=2) + "\n", encoding="utf-8"
    )

    (args.out_dir / "transplant_nocfg_serial.log").write_text(neg_res["serial_text"], encoding="utf-8")
    (args.out_dir / "transplant_nocfg_launch.json").write_text(
        json.dumps({"argv": neg_res["argv"]}, indent=2) + "\n", encoding="utf-8"
    )
    (args.out_dir / "transplant_nocfg_query_block.json").write_text(
        json.dumps(neg_res["query_block"], indent=2) + "\n", encoding="utf-8"
    )

    errors, summary = evaluate_results(pos_res, neg_res)
    if decoy_sha_before != decoy_sha_after:
        errors.append("Read-only decoy disk SHA-256 changed during negative boot test")
        summary["status"] = "FAIL"
    summary["disk_geometry"] = {
        "sectors": DISK_SECTORS,
        "bytes": DISK_BYTES,
        "part1_fat32": {"start_lba": PART1_START, "sectors": PART1_SECTORS, "vol_id": "41505831"},
        "part2_ext2": {"start_lba": PART2_START, "sectors": PART2_SECTORS, "uuid": pos_uuid},
        "decoy_ext2_uuid": decoy_uuid,
        "decoy_sha256_before": decoy_sha_before,
        "decoy_sha256_after": decoy_sha_after,
        "decoy_unchanged": (decoy_sha_before == decoy_sha_after),
        "decoy_readonly_note": "QEMU ide-hd rejects readonly=on on ATA hard disks; immutability verified by host SHA-256 before and after boot.",
    }
    summary["inputs"] = {
        "boot_bin_bytes": len(boot_bin),
        "boot_bin_sha256": sha256_file(args.boot_bin),
        "core_img_bytes": len(core_img),
        "core_img_sha256": sha256_file(args.core_img),
        "kernel_bytes": args.kernel.stat().st_size,
        "kernel_sha256": sha256_file(args.kernel),
    }
    (args.out_dir / "transplant_summary.json").write_text(
        json.dumps(summary, indent=2) + "\n", encoding="utf-8"
    )

    if errors:
        for e in errors:
            sys.stderr.write(f"[M44_TRANSPLANT] FAIL: {e}\n")
        sys.stderr.write("--- positive serial tail ---\n" + pos_res["serial_text"][-2000:] + "\n")
        sys.stderr.write("--- negative serial tail ---\n" + neg_res["serial_text"][-2000:] + "\n")
        return 1

    print(
        f"[M44_TRANSPLANT] PASS positive=(root={summary['positive']['early_vars']['root']}, "
        f"prefix={summary['positive']['early_vars']['prefix']}, "
        f"reason={summary['positive']['termination_reason']}) "
        f"negative=(err_missing_cfg=True, decoy_booted=False, "
        f"reason={summary['negative_missing_cfg_with_decoy']['termination_reason']})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
