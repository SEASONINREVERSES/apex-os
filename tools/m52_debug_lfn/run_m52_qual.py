#!/usr/bin/env python3
"""
Apex OS — Milestone 52 Live QEMU Qualification Runner
(Win NT Debugging Suite + Writable VFAT LFN)

Boots Apex OS ISO in headless QEMU with an MBR-partitioned FAT32 disk image
containing \\QUAL\\M52CRASH.EXE, executes:
  1. `lfn-test` (in-guest writable VFAT LFN create/write/read/delete/rmdir)
  2. `run-pe \\QUAL\\M52CRASH.EXE` (verifies [DBG_LOAD], [STUB_HIT],
     [DBG_CRASH], >=2 [DBG_FRAME] entries with [pdata ...], and safe return
     to `apex64-krnl>` shell without kernel panic)
  3. Clean exit (`ci-exit`) followed by host `fsck.fat -n` verification on the
     live-mutated FAT32 partition.
"""

import argparse
import json
import os
import re
import select
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

PROMPT = "apex64-krnl>"
REQUIRED_LOG_MARKERS = [
    "[M52_LFN_TEST] PASS",
    "[DBG_LOAD] module=M52CRASH.EXE",
    "[STUB_HIT] TESTDLL!TestFunc",
    "[DBG_CRASH] vec=0x000000000000000E",
    "terminating faulting process safely.",
]


def evaluate_serial_log(log_text: str) -> dict:
    missing = [m for m in REQUIRED_LOG_MARKERS if m not in log_text]
    pdata_frames = re.findall(
        r"\[DBG_FRAME\] #\d+ 0x[0-9a-fA-F]+ M52CRASH\.EXE\+0x[0-9a-fA-F]+ \[pdata 0x[0-9a-fA-F]+\.\.0x[0-9a-fA-F]+\]",
        log_text,
    )
    has_panic = ("KERNEL PANIC" in log_text) or ("BUGCHECK" in log_text)
    shell_prompts = log_text.count(PROMPT)
    passed = (
        len(missing) == 0
        and len(pdata_frames) >= 2
        and not has_panic
        and shell_prompts >= 3
    )
    return {
        "passed": passed,
        "missing_markers": missing,
        "pdata_frame_count": len(pdata_frames),
        "pdata_frames": pdata_frames,
        "has_panic": has_panic,
        "shell_prompts": shell_prompts,
    }


def _read_until(proc, buf: bytearray, needle: bytes, timeout_s: float) -> bool:
    deadline = time.monotonic() + timeout_s
    fd = proc.stdout.fileno()
    while time.monotonic() < deadline:
        if needle in buf:
            return True
        rem = max(0.05, deadline - time.monotonic())
        rlist, _, _ = select.select([fd], [], [], min(0.25, rem))
        if rlist:
            chunk = os.read(fd, 4096)
            if not chunk:
                break
            buf.extend(chunk)
    return needle in buf


def _wait_next_prompt(proc, buf: bytearray, prev_count: int, timeout_s: float) -> bool:
    deadline = time.monotonic() + timeout_s
    fd = proc.stdout.fileno()
    needle = PROMPT.encode("ascii")
    while time.monotonic() < deadline:
        if buf.count(needle) > prev_count:
            return True
        rem = max(0.05, deadline - time.monotonic())
        rlist, _, _ = select.select([fd], [], [], min(0.25, rem))
        if rlist:
            chunk = os.read(fd, 4096)
            if not chunk:
                break
            buf.extend(chunk)
    return buf.count(needle) > prev_count


def _extract_fat32_partition(disk_path: Path, out_part: Path) -> Path:
    raw = disk_path.read_bytes()
    bps = struct.unpack_from("<H", raw, 11)[0]
    if bps == 512:
        return disk_path
    if len(raw) >= 512 and raw[510] == 0x55 and raw[511] == 0xAA:
        ptype = raw[446 + 4]
        plba = struct.unpack_from("<I", raw, 446 + 8)[0]
        if ptype in (0x0B, 0x0C) and plba > 0:
            out_part.write_bytes(raw[plba * 512:])
            return out_part
    return disk_path


def run_live_qual(iso: Path, disk: Path, timeout_s: int, json_out: Path | None) -> int:
    qemu_bin = shutil.which("qemu-system-x86_64")
    if not qemu_bin:
        print("[M52_QUAL] ERROR: qemu-system-x86_64 not found in PATH", file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory(prefix="m52_qual_") as tmpdir:
        work_disk = Path(tmpdir) / "m52_live_disk.img"
        shutil.copy2(disk, work_disk)

        cmd = [
            qemu_bin,
            "-boot", "d",
            "-cdrom", str(iso),
            "-drive", f"file={work_disk},format=raw,index=0,media=disk",
            "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
            "-m", "512M",
            "-display", "none",
            "-serial", "stdio",
            "-monitor", "none",
            "-no-reboot",
        ]
        proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        buf = bytearray()
        try:
            if not _read_until(proc, buf, PROMPT.encode("ascii"), timeout_s):
                raise RuntimeError("Timed out waiting for initial apex64-krnl> shell prompt")

            # 1. Run in-guest writable VFAT LFN test
            prev_prompts = buf.count(PROMPT.encode("ascii"))
            proc.stdin.write(b"lfn-test\n")
            proc.stdin.flush()
            _wait_next_prompt(proc, buf, prev_prompts, timeout_s)

            # 2. Run Ring 3 .pdata crash test PE
            prev_prompts = buf.count(PROMPT.encode("ascii"))
            proc.stdin.write(b"run-pe \\QUAL\\M52CRASH.EXE\n")
            proc.stdin.flush()
            _wait_next_prompt(proc, buf, prev_prompts, timeout_s)

            # 3. Clean exit
            proc.stdin.write(b"ci-exit\n")
            proc.stdin.flush()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.terminate()
                proc.wait(timeout=5)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()

        log_text = buf.decode("utf-8", errors="replace")
        res = evaluate_serial_log(log_text)

        # Verify live-mutated FAT32 partition with fsck.fat -n
        fsck_bin = (
            shutil.which("fsck.fat")
            or ("/usr/sbin/fsck.fat" if Path("/usr/sbin/fsck.fat").is_file() else None)
            or shutil.which("dosfsck")
        )
        fsck_ok = True
        fsck_out = "skipped (fsck.fat not installed)"
        if fsck_bin:
            part_img = _extract_fat32_partition(work_disk, Path(tmpdir) / "part1.img")
            p = subprocess.run([fsck_bin, "-n", str(part_img)], capture_output=True, text=True)
            fsck_ok = (p.returncode == 0)
            fsck_out = (p.stdout + p.stderr).strip()

        res["fsck_ok"] = fsck_ok
        res["fsck_output"] = fsck_out
        res["passed"] = bool(res["passed"] and fsck_ok)

        if json_out:
            json_out.parent.mkdir(parents=True, exist_ok=True)
            json_out.write_text(json.dumps(res, indent=2) + "\n")

        if res["passed"]:
            print(
                f"[M52_QUAL] PASS (pdata_frames={res['pdata_frame_count']}, "
                f"prompts={res['shell_prompts']}, fsck_ok={res['fsck_ok']})"
            )
            return 0

        print("[M52_QUAL] FAIL:", json.dumps(res, indent=2), file=sys.stderr)
        print("--- SERIAL LOG TAIL ---", file=sys.stderr)
        print(log_text[-4000:], file=sys.stderr)
        return 1


def run_self_test() -> int:
    good_log = "\n".join([
        "apex64-krnl> lfn-test",
        "[M52_LFN_TEST] PASS",
        "apex64-krnl> run-pe \\QUAL\\M52CRASH.EXE",
        "[DBG_LOAD] module=M52CRASH.EXE base=0x140000000 size=0x8000 entry=0x140001000 pdata=0x5000:0x30",
        "[STUB_HIT] TESTDLL!TestFunc",
        "[PS64] User-mode exception caught (Vec=0xe RIP=0x140001040 CR2=0x0) — terminating faulting process safely.",
        "[DBG_CRASH] vec=0x000000000000000E err=0x6 rip=0x140001040 rsp=0x7ff000 rbp=0x7ff020 cr2=0x0",
        "[DBG_FRAME] #0 0x140001040 M52CRASH.EXE+0x1040 [pdata 0x1020..0x1060]",
        "[DBG_FRAME] #1 0x140001090 M52CRASH.EXE+0x1090 [pdata 0x1070..0x10c0]",
        "apex64-krnl> ci-exit",
    ])
    r1 = evaluate_serial_log(good_log)
    assert r1["passed"] and r1["pdata_frame_count"] == 2, f"Expected pass, got {r1}"

    bad_log = good_log.replace("[DBG_FRAME] #1 0x140001090 M52CRASH.EXE+0x1090 [pdata 0x1070..0x10c0]", "")
    r2 = evaluate_serial_log(bad_log)
    assert not r2["passed"] and r2["pdata_frame_count"] == 1, f"Expected fail on 1 frame, got {r2}"

    panic_log = good_log + "\nKERNEL PANIC\n"
    r3 = evaluate_serial_log(panic_log)
    assert not r3["passed"] and r3["has_panic"], f"Expected fail on panic, got {r3}"

    print("[M52_QUAL_SELF_TEST] PASS (3/3 positive, insufficient-frame, and panic-guard checks verified)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Apex OS M52 Live QEMU Qualification Runner")
    ap.add_argument("--self-test", action="store_true", help="Run offline evaluator unit tests")
    ap.add_argument("--iso", type=Path, help="Path to apex_os64.iso")
    ap.add_argument("--disk", type=Path, help="Path to FAT32 disk image with \\QUAL\\M52CRASH.EXE")
    ap.add_argument("--timeout", type=int, default=60, help="Per-phase timeout in seconds")
    ap.add_argument("--json-out", type=Path, default=None, help="Optional JSON report output path")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()
    if not args.iso or not args.disk:
        ap.error("--iso and --disk are required unless --self-test is specified")
    return run_live_qual(args.iso, args.disk, args.timeout, args.json_out)


if __name__ == "__main__":
    sys.exit(main())
