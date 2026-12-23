#!/usr/bin/env python3
r"""
Apex OS Milestone 65 Live QEMU Qualification Gate
(Per-Process VAD, Demand-Zero VirtualAlloc, Guard-Page Stacks, Dynamic Heaps,
 4-State PFN Lists, 4-Byte ASCII Pool Tagging, and Kernel Section Objects)

Verifies in live QEMU:
  1. M65TEST.EXE (real MinGW-w64 PE32+ linking KERNEL32.DLL + MSVCRT.DLL):
     - 64 KiB null-guard rejection
     - 32 MiB MEM_RESERVE + 4 MiB demand-zero MEM_COMMIT + VirtualQuery + DECOMMIT + RELEASE
     - Dynamic MSVCRT malloc/realloc/free > 2 MiB + multi-segment growth
     - Dynamic growable Win32 HeapCreate/HeapAlloc/HeapSize/HeapReAlloc/HeapFree/HeapDestroy
     - Named Kernel Section Object shared RW views + FILE_MAP_COPY COW isolation
     - Guard-page worker thread stack auto-growth (96 KiB > 16 KiB initial commit)
  2. M65SOF.EXE (real MinGW-w64 PE32+):
     - Deliberate worker-thread stack exhaustion caught cleanly by kernel with
       exit_status=0x00000000C00000FD (STATUS_STACK_OVERFLOW).
  3. Kernel shell telemetry commands:
     - `mm-stats`: 4-state PFN lists (Free/Zeroed/Active/Standby), Commit Charge/Limit,
       DemandZero/Guard/COW fault counters, and 0 leaked VADs/Sections after exit.
     - `pool-tags`: 4-byte ASCII Pool Tag table with active allocations.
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
        ("[MM65] PFN:",
         "mm-stats did not print 4-state PFN summary"),
        ("[MM65] CommitCharge:",
         "mm-stats did not print Commit Charge / Limit telemetry"),
        ("[MM65] Faults:",
         "mm-stats did not print DemandZero/Guard/COW fault counters"),
        ("[POOL] 4-Byte ASCII Pool Tagging",
         "pool-tags did not print Pool Tagging table"),
    ]
    for needle, msg in required:
        if needle not in transcript:
            errors.append(msg)

    m = re.search(r"\[MM65\] Faults: DemandZero=(\d+) Guard=(\d+) COW=(\d+) ActiveVADs=(\d+) ActiveSections=(\d+)",
                  transcript)
    if not m:
        errors.append("Could not parse [MM65] Faults line")
    else:
        dz, guard, cow, vads, secs = (int(x) for x in m.groups())
        if dz < 1:
            errors.append(f"Expected DemandZero >= 1, got {dz}")
        if guard < 1:
            errors.append(f"Expected Guard >= 1, got {guard}")
        if cow < 1:
            errors.append(f"Expected COW >= 1, got {cow}")
        if vads != 0 or secs != 0:
            errors.append(f"Expected 0 leaked VADs/Sections after exit, got ActiveVADs={vads} ActiveSections={secs}")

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
    last_prompt_count = 0

    try:
        fd = proc.stdout.fileno()
        while time.monotonic() < deadline:
            rlist, _, _ = select.select([fd], [], [], 0.25)
            if rlist:
                chunk = os.read(fd, 4096)
                if not chunk:
                    break
                text = chunk.decode("utf-8", errors="replace")
                sys.stdout.write(text)
                sys.stdout.flush()
                full_text += text

                prompt_count = full_text.count("apex64-krnl>")
                if prompt_count > last_prompt_count and cmd_idx < len(commands):
                    last_prompt_count = prompt_count
                    cmd = commands[cmd_idx]
                    cmd_idx += 1
                    time.sleep(0.15)
                    proc.stdin.write((cmd + "\r\n").encode("ascii"))
                    proc.stdin.flush()
                elif prompt_count > last_prompt_count and cmd_idx >= len(commands):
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
[PE64] Process exited: exit_status=0x0000000000000000
apex64-krnl> run-pe \QUAL\M65SOF.EXE
[M65_SOF_TEST] Launching intentional stack-overflow worker...
[PE64] Process exited: exit_status=0x00000000C00000FD
apex64-krnl> mm-stats
[MM65] PFN: Total=65536 Free=50000 Zeroed=64 Active=1200 Standby=100 Reclaimed=12
[MM65] CommitCharge: 1200 / 57344 pages | ProcWS=0 ProcPrivate=0
[MM65] Faults: DemandZero=64 Guard=20 COW=1 ActiveVADs=0 ActiveSections=0
apex64-krnl> pool-tags
[POOL] 4-Byte ASCII Pool Tagging (3 active tags):
"""
    errs = verify_transcript(sample_ok)
    if errs:
        print(f"[M65_QUAL] SELF-TEST FAIL (expected pass): {errs}")
        return 1
    bad = sample_ok.replace("ActiveVADs=0", "ActiveVADs=2")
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
