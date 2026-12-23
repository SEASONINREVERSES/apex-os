#!/usr/bin/env python3
r"""
Apex OS Milestone 65 Live QEMU Qualification Gate
(Per-Process VAD, Demand-Zero VirtualAlloc, Guard-Page Stacks, Dynamic Heaps,
 4-State PFN Lists, 4-Byte ASCII Pool Tagging, and Kernel Section Objects)
"""

import argparse
import os
import re
import select
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
BUILD_DIR = REPO_ROOT / "build" / "amd64"
ISO_PATH  = BUILD_DIR / "apex_os_amd64.iso"
DISK_SRC  = BUILD_DIR / "apex_disk64.img"
TEST_EXE  = BUILD_DIR / "M65TEST.EXE"
SOF_EXE   = BUILD_DIR / "M65SOF.EXE"


def run_cmd(cmd, check=True, capture=True):
    print(f"[M65_QUAL] $ {' '.join(str(c) for c in cmd)}")
    res = subprocess.run(cmd, capture_output=capture, text=True)
    if capture:
        if res.stdout:
            print(res.stdout.rstrip())
        if res.stderr:
            print(res.stderr.rstrip(), file=sys.stderr)
    if check and res.returncode != 0:
        raise RuntimeError(f"Command failed (rc={res.returncode}): {cmd}")
    return res


def stage_boot_disk(dst_img: Path):
    shutil.copyfile(DISK_SRC, dst_img)
    part_spec = f"{dst_img}@@1048576"
    run_cmd(["mmd", "-D", "s", "-i", part_spec, "::/QUAL"], check=False)
    run_cmd(["mcopy", "-o", "-i", part_spec, str(TEST_EXE), "::/QUAL/M65TEST.EXE"])
    run_cmd(["mcopy", "-o", "-i", part_spec, str(SOF_EXE),  "::/QUAL/M65SOF.EXE"])


def verify_transcript(transcript: str) -> list[str]:
    errors = []
    required = [
        ("[M65_WIN32_TEST] PASS (null_guard=1 vad_32m=1 crt_4m=1 heap_grow=1 section_cow=1 guard_stack=1)",
         "M65TEST.EXE did not print full PASS banner"),
        ("exit_status=0x00000000C00000FD",
         "M65SOF.EXE did not terminate with STATUS_STACK_OVERFLOW (0xC00000FD)"),
        ("[M65_MM] pfn_total=",
         "mm-stats did not print 4-state PFN summary"),
        ("[M65_MM] commit_pages=",
         "mm-stats did not print Commit Charge / Fault telemetry"),
        ("[M65_POOL_TAGS] count=",
         "pool-tags did not print Pool Tagging table"),
    ]
    for needle, msg in required:
        if needle not in transcript:
            errors.append(msg)

    m = re.search(
        r"\[M65_MM\] commit_pages=(\d+) commit_limit=(\d+) dz_faults=(\d+) guard_faults=(\d+) cow_faults=(\d+) vads=(\d+) sections=(\d+)",
        transcript,
    )
    if not m:
        errors.append("Could not parse [M65_MM] commit_pages/faults line")
    else:
        commit_p, commit_lim, dz, guard, cow, vads, secs = (int(x) for x in m.groups())
        if commit_lim < 4096:
            errors.append(f"Unexpected commit_limit={commit_lim}")
        if dz < 1:
            errors.append(f"Expected dz_faults >= 1, got {dz}")
        if guard < 1:
            errors.append(f"Expected guard_faults >= 1, got {guard}")
        if cow < 1:
            errors.append(f"Expected cow_faults >= 1, got {cow}")
        if vads != 0 or secs != 0 or commit_p != 0:
            errors.append(f"Expected 0 leaked VADs/Sections/Commit after exit, got commit={commit_p} vads={vads} sections={secs}")

    return errors


def run_qemu(boot_disk: Path, commands: list[str], timeout_s: int = 90) -> str:
    qemu_cmd = [
        "qemu-system-x86_64",
        "-machine", "q35",
        "-m", "256M",
        "-display", "none",
        "-serial", "stdio",
        "-monitor", "none",
        "-no-reboot",
        "-boot", "order=d",
        "-drive", f"id=ahci0,file={boot_disk},format=raw,if=none",
        "-device", "ide-hd,drive=ahci0,bus=ide.0",
        "-drive", f"id=cd0,file={ISO_PATH},format=raw,media=cdrom,readonly=on,if=none",
        "-device", "ide-cd,drive=cd0,bus=ide.2",
    ]
    print(f"[M65_QUAL] Launching QEMU ({len(commands)} commands)...")
    proc = subprocess.Popen(
        qemu_cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        bufsize=0,
    )
    full_text = ""
    cmd_idx = 0
    deadline = time.monotonic() + timeout_s
    last_sent_at = 0.0
    sent_len = 0

    try:
        fd = proc.stdout.fileno()
        while time.monotonic() < deadline:
            rlist, _, _ = select.select([fd], [], [], 0.2)
            if rlist:
                chunk = os.read(fd, 4096)
                if not chunk:
                    break
                text = chunk.decode("utf-8", errors="replace")
                sys.stdout.write(text)
                sys.stdout.flush()
                full_text += text

            tail = full_text[sent_len:]
            if tail.rstrip().endswith("apex64-krnl>") and (time.monotonic() - last_sent_at) >= 0.35:
                if cmd_idx < len(commands):
                    cmd = commands[cmd_idx]
                    cmd_idx += 1
                    sent_len = len(full_text)
                    last_sent_at = time.monotonic()
                    proc.stdin.write((cmd + "\n").encode("ascii"))
                    proc.stdin.flush()
                else:
                    break
            elif proc.poll() is not None:
                break
    finally:
        try:
            proc.terminate()
            proc.wait(timeout=5)
        except Exception:
            proc.kill()
    return full_text


def self_test() -> int:
    sample_ok = """
apex64-krnl> run-pe \QUAL\M65TEST.EXE
[M65_WIN32_TEST] PASS (null_guard=1 vad_32m=1 crt_4m=1 heap_grow=1 section_cow=1 guard_stack=1)
[QUAL64] path=\QUAL\M65TEST.EXE load_status=0x0000000000000000 exit_status=0x0000000000000000 entered=1
apex64-krnl> run-pe \QUAL\M65SOF.EXE
[QUAL64] path=\QUAL\M65SOF.EXE load_status=0x0000000000000000 exit_status=0x00000000C00000FD entered=1
apex64-krnl> mm-stats
[M65_MM] pfn_total=61440 free=61364 zeroed=0 active=11 standby=65 reclaimed=0
[M65_MM] commit_pages=0 commit_limit=61440 dz_faults=64 guard_faults=80 cow_faults=1 vads=0 sections=0
apex64-krnl> pool-tags
[M65_POOL_TAGS] count=3
"""
    errs = verify_transcript(sample_ok)
    if errs:
        print(f"[M65_QUAL] SELF-TEST FAIL (expected pass): {errs}")
        return 1
    bad = sample_ok.replace("vads=0", "vads=2")
    errs_bad = verify_transcript(bad)
    if not errs_bad:
        print("[M65_QUAL] SELF-TEST FAIL (leak not caught)")
        return 1
    print("[M65_QUAL] SELF-TEST PASS")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        return self_test()

    for req_file in (ISO_PATH, DISK_SRC, TEST_EXE, SOF_EXE):
        if not req_file.exists():
            print(f"[M65_QUAL] Missing required artifact: {req_file}", file=sys.stderr)
            return 2

    with tempfile.TemporaryDirectory(prefix="apex_m65_") as td:
        boot_disk = Path(td) / "apex_m65_disk.img"
        stage_boot_disk(boot_disk)
        commands = [
            "run-pe \\QUAL\\M65TEST.EXE",
            "run-pe \\QUAL\\M65SOF.EXE",
            "mm-stats",
            "pool-tags",
        ]
        transcript = run_qemu(boot_disk, commands, timeout_s=90)
        errors = verify_transcript(transcript)
        if errors:
            print("\n[M65_QUAL] FAIL:")
            for e in errors:
                print(f"  - {e}")
            return 1
        print("\n[M65_QUAL] PASS: All M65 VAD, Demand-Zero, Guard-Stack, Dynamic Heap, Section COW, PFN & Pool-Tag checks green!")
        return 0


if __name__ == "__main__":
    sys.exit(main())
