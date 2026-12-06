#!/usr/bin/env python3
"""Apex OS Milestone 29 (v0.4.0) dual-boot negative-path & lifecycle hardening runner.

Boots a fresh copy of build/amd64/apex_disk64.img twice in headless QEMU:
  - Boot 1: sends `extm29` -> waits for `[EXTM29_64]` -> sends `ci-exit` (rc=33)
  - Boot 2 (cold reboot on mutated disk): sends `extm29-persist` -> waits for
    `[EXTM29_64]` -> sends `ci-exit` (rc=33)
  - Host FAT32 oracle: extracts MBR partition 1 (offset 1 MiB), runs `fsck.fat -n`,
    extracts `::/M29/SENTINEL.TXT` via `mcopy` (exact 64 B + IEEE CRC-32 match),
    and confirms all 7 temporary files (`LEAKTMP.TXT`, `PTRTMP.TXT`, `CYC0..4.TMP`)
    are absent.
"""

from __future__ import annotations

import argparse
import os
import select
import shutil
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

PART_OFFSET = 1048576  # 2048 * 512 bytes (1 MiB MBR partition 1)
PROMPT_BYTES = b"apex64-krnl>"
SENTINEL_BYTES = b"APEX-OS-V0.4.0-M29-SENTINEL-0123456789ABCDEF-DO-NOT-CORRUPT-END\n"
SENTINEL_CRC = zlib.crc32(SENTINEL_BYTES) & 0xFFFFFFFF
TEMP_NAMES = (
    "LEAKTMP.TXT",
    "PTRTMP.TXT",
    "CYC0.TMP",
    "CYC1.TMP",
    "CYC2.TMP",
    "CYC3.TMP",
    "CYC4.TMP",
)


def verify_sentinel_payload(data: bytes) -> None:
    if len(data) != len(SENTINEL_BYTES):
        raise AssertionError(
            f"SENTINEL.TXT length mismatch: got {len(data)}, expected {len(SENTINEL_BYTES)}"
        )
    if data != SENTINEL_BYTES:
        raise AssertionError("SENTINEL.TXT byte content mismatch")
    crc = zlib.crc32(data) & 0xFFFFFFFF
    if crc != SENTINEL_CRC:
        raise AssertionError(
            f"SENTINEL.TXT CRC-32 mismatch: got {crc:08X}, expected {SENTINEL_CRC:08X}"
        )


def verify_absent_set(present_names: set[str]) -> None:
    upper = {n.upper() for n in present_names}
    leaked = [n for n in TEMP_NAMES if n in upper]
    if leaked:
        raise AssertionError(f"Temporary M29 file(s) still present on FAT32: {leaked}")


def build_qemu_cmd(qemu: str, iso: str, disk: str) -> list[str]:
    return [
        qemu,
        "-cdrom", iso,
        "-boot", "d",
        "-drive", f"file={disk},format=raw,if=ide,index=0",
        "-m", "256M",
        "-display", "none",
        "-vga", "std",
        "-serial", "stdio",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        "-no-reboot",
    ]


def run_serial_boot(
    qemu: str,
    iso: str,
    disk: str,
    log_path: str,
    command: str,
    done_marker: str,
    timeout: float,
    label: str,
) -> str:
    cmd = build_qemu_cmd(qemu, iso, disk)
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        bufsize=0,
    )
    assert proc.stdin is not None and proc.stdout is not None
    fd = proc.stdout.fileno()
    buf = bytearray()
    deadline = time.monotonic() + timeout
    stage = 0  # 0=wait prompt, 1=wait done_marker, 2=wait exit

    def read_until(needle: bytes, step_name: str, start: int = 0) -> int:
        while True:
            idx = buf.find(needle, start)
            if idx != -1:
                return idx
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"[{label}] timed out waiting for {step_name} ({needle!r})")
            if proc.poll() is not None:
                chunk = os.read(fd, 65536)
                if chunk:
                    buf.extend(chunk)
                    idx = buf.find(needle, start)
                    if idx != -1:
                        return idx
                raise RuntimeError(
                    f"[{label}] QEMU exited early (rc={proc.returncode}) waiting for {step_name}"
                )
            r, _, _ = select.select([fd], [], [], min(0.25, rem))
            if r:
                chunk = os.read(fd, 65536)
                if not chunk:
                    continue
                buf.extend(chunk)
                if b"*** STOP:" in buf or b"DOUBLE KERNEL EXCEPTION" in buf:
                    raise RuntimeError(f"[{label}] kernel bugcheck detected")

    try:
        p0 = read_until(PROMPT_BYTES, "boot prompt")
        stage = 1
        proc.stdin.write((command + "\n").encode("ascii"))
        proc.stdin.flush()

        marker_b = done_marker.encode("ascii")
        m_pos = read_until(marker_b, done_marker, start=p0 + len(PROMPT_BYTES))
        read_until(PROMPT_BYTES, "post-command prompt", start=m_pos + len(marker_b))
        stage = 2
        proc.stdin.write(b"ci-exit\n")
        proc.stdin.flush()

        while proc.poll() is None:
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"[{label}] timed out waiting for isa-debug-exit=33")
            r, _, _ = select.select([fd], [], [], min(0.25, rem))
            if r:
                chunk = os.read(fd, 65536)
                if chunk:
                    buf.extend(chunk)
        # Drain residual stdout
        while True:
            r, _, _ = select.select([fd], [], [], 0.05)
            if not r:
                break
            chunk = os.read(fd, 65536)
            if not chunk:
                break
            buf.extend(chunk)
        rc = proc.returncode
        if rc != 33:
            raise RuntimeError(f"[{label}] expected isa-debug-exit rc=33, got {rc} (stage={stage})")
    except Exception:
        tail = buf.decode("utf-8", errors="replace")[-4000:]
        sys.stderr.write(f"\n--- [{label}] serial log tail ({len(buf)} B total) ---\n{tail}\n--- end ---\n")
        sys.stderr.flush()
        raise
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5.0)
        Path(log_path).parent.mkdir(parents=True, exist_ok=True)
        Path(log_path).write_bytes(bytes(buf))

    return buf.decode("utf-8", errors="replace")


def verify_disk_oracle(disk_path: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="apex_m29_oracle_") as td:
        tdp = Path(td)
        part_img = tdp / "part1.img"
        raw = disk_path.read_bytes()
        if len(raw) <= PART_OFFSET:
            raise AssertionError(f"Disk image too small: {len(raw)} bytes")
        part_img.write_bytes(raw[PART_OFFSET:])

        fsck_bin = shutil.which("fsck.fat") or "/usr/sbin/fsck.fat"
        fsck_res = subprocess.run(
            [fsck_bin, "-n", str(part_img)],
            capture_output=True,
            text=True,
            check=False,
        )
        if fsck_res.returncode != 0:
            raise AssertionError(
                f"fsck.fat -n failed (rc={fsck_res.returncode}):\n{fsck_res.stdout}\n{fsck_res.stderr}"
            )
        summary_line = ""
        for ln in fsck_res.stdout.splitlines():
            if "files," in ln and "clusters" in ln:
                summary_line = ln.strip()
        print(f"[M29_FSCK] PASS ({summary_line or 'clean'})", flush=True)

        sent_dst = tdp / "SENTINEL.TXT"
        mc = subprocess.run(
            ["mcopy", "-o", "-i", f"{disk_path}@@{PART_OFFSET}", "::/M29/SENTINEL.TXT", str(sent_dst)],
            capture_output=True,
            text=True,
            check=False,
        )
        if mc.returncode != 0:
            raise AssertionError(f"mcopy failed for ::/M29/SENTINEL.TXT: {mc.stderr.strip()}")
        verify_sentinel_payload(sent_dst.read_bytes())

        mdir = subprocess.run(
            ["mdir", "-b", "-i", f"{disk_path}@@{PART_OFFSET}", "::/M29"],
            capture_output=True,
            text=True,
            check=False,
        )
        if mdir.returncode != 0:
            raise AssertionError(f"mdir failed for ::/M29: {mdir.stderr.strip()}")
        present: set[str] = set()
        for ln in mdir.stdout.splitlines():
            s = ln.strip()
            if s.upper().startswith("::/M29/"):
                present.add(s.split("/")[-1].upper())
        verify_absent_set(present)
        print(
            f"[M29_ORACLE] PASS: C:\\M29\\SENTINEL.TXT verified "
            f"({len(SENTINEL_BYTES)}B:{SENTINEL_CRC:08X}, 7/7 temps absent)",
            flush=True,
        )


def run_self_test() -> int:
    assert len(SENTINEL_BYTES) == 64, f"expected 64B sentinel, got {len(SENTINEL_BYTES)}"
    verify_sentinel_payload(SENTINEL_BYTES)
    verify_absent_set({"SENTINEL.TXT"})

    rejected = 0

    # 1. Truncated sentinel rejected
    try:
        verify_sentinel_payload(SENTINEL_BYTES[:-1])
        raise SystemExit("FAIL: truncated sentinel accepted")
    except AssertionError:
        rejected += 1

    # 2. Single-bit flip rejected
    flipped = bytearray(SENTINEL_BYTES)
    flipped[10] ^= 0x01
    try:
        verify_sentinel_payload(bytes(flipped))
        raise SystemExit("FAIL: flipped sentinel accepted")
    except AssertionError:
        rejected += 1

    # 3. Leftover LEAKTMP.TXT rejected
    try:
        verify_absent_set({"SENTINEL.TXT", "LEAKTMP.TXT"})
        raise SystemExit("FAIL: leftover LEAKTMP.TXT accepted")
    except AssertionError:
        rejected += 1

    # 4. Leftover CYC3.TMP rejected
    try:
        verify_absent_set({"SENTINEL.TXT", "CYC3.TMP"})
        raise SystemExit("FAIL: leftover CYC3.TMP accepted")
    except AssertionError:
        rejected += 1

    # 5. Extended sentinel rejected
    try:
        verify_sentinel_payload(SENTINEL_BYTES + b"\x00")
        raise SystemExit("FAIL: extended sentinel accepted")
    except AssertionError:
        rejected += 1

    # 6. Case-insensitive leftover ptrtmp.txt rejected
    try:
        verify_absent_set({"SENTINEL.TXT", "ptrtmp.txt"})
        raise SystemExit("FAIL: leftover ptrtmp.txt accepted")
    except AssertionError:
        rejected += 1

    sample = build_qemu_cmd("qemu-system-x86_64", "a.iso", "a.img")
    assert "-vga" in sample and "std" in sample and "-no-reboot" in sample
    assert PROMPT_BYTES == b"apex64-krnl>"

    print(
        f"[M29_HARNESS_SELF_TEST] PASS ({rejected}/6 negative oracle mutations rejected; "
        f"sentinel=64B:{SENTINEL_CRC:08X})",
        flush=True,
    )
    return 0


def run_live(args: argparse.Namespace) -> int:
    iso = Path(args.iso)
    disk = Path(args.disk)
    if not iso.is_file():
        sys.stderr.write(f"[M29_RUN] ERROR: ISO not found: {iso}\n")
        return 2
    if not disk.is_file():
        sys.stderr.write(f"[M29_RUN] ERROR: disk image not found: {disk}\n")
        return 2

    with tempfile.TemporaryDirectory(prefix="apex_m29_run_") as td:
        work_disk = Path(td) / "apex_disk64_m29.img"
        shutil.copy2(disk, work_disk)

        t0 = time.monotonic()
        b1_txt = run_serial_boot(
            args.qemu, str(iso), str(work_disk), args.log_b1,
            "extm29", "[EXTM29_64]", args.timeout, "m29-boot1",
        )
        if "[EXTM29_64] Release hardening PASS" not in b1_txt:
            sys.stderr.write(b1_txt[-4000:] + "\n")
            raise RuntimeError("[m29-boot1] missing Release hardening PASS marker")
        print(f"[M29_RUN:boot1] PASS ({time.monotonic() - t0:.1f}s)", flush=True)

        t1 = time.monotonic()
        b2_txt = run_serial_boot(
            args.qemu, str(iso), str(work_disk), args.log_b2,
            "extm29-persist", "[EXTM29_64]", args.timeout, "m29-boot2",
        )
        if "[EXTM29_64] Fresh-boot sentinel persistence PASS" not in b2_txt:
            sys.stderr.write(b2_txt[-4000:] + "\n")
            raise RuntimeError("[m29-boot2] missing Fresh-boot sentinel persistence PASS marker")
        print(f"[M29_RUN:boot2] PASS ({time.monotonic() - t1:.1f}s)", flush=True)

        verify_disk_oracle(work_disk)

    print(
        "[M29_RUN] ALL PASS (Boot 1 hardening + Boot 2 persistence + fsck.fat -n + sentinel oracle)",
        flush=True,
    )
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Apex OS Milestone 29 release hardening harness")
    ap.add_argument("--self-test", action="store_true", help="Run synthetic negative oracle self-tests")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--iso", default="build/amd64/apex_os64.iso")
    ap.add_argument("--disk", default="build/amd64/apex_disk64.img")
    ap.add_argument("--log-b1", default="build/amd64/qemu_m29_boot1_serial.log")
    ap.add_argument("--log-b2", default="build/amd64/qemu_m29_boot2_serial.log")
    ap.add_argument("--timeout", type=float, default=90.0)
    args = ap.parse_args()
    if args.self_test:
        return run_self_test()
    return run_live(args)


if __name__ == "__main__":
    sys.exit(main())
