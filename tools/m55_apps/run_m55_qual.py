#!/usr/bin/env python3
"""
Apex OS Milestone 55 — Live QEMU File Explorer, Task Manager & SHELL32.DLL CI Harness.

Verifies:
  1. Kernel `sysmon` command reports live process/memory/PFN/pool telemetry
  2. Ring 3 `APEXEXP.EXE` exercises VFAT LFN create/write/read/enum, SHELL32.DLL
     (`SHFileOperationW`, `SHGetFolderPathW`, `CommandLineToArgvW`, `ShellExecuteExW`),
     `MoveFileA`, and `USER32.DLL` Clipboard UTF-16 round-trip, exiting 0
  3. Ring 3 `APEXTMGR.EXE` exercises SSDT Table 2 `0x2020..0x2022` live snapshot,
     process enumeration (PID 0, PID 4, self PID 1000), and protected-PID kill
     denial on PID 4, exiting 0
  4. Post-run `sysmon` confirms `shell_exec=1` persisted across Ring 3 invocations
"""
import argparse
import json
import os
import re
import select
import subprocess
import sys
import time


REQUIRED_MARKERS = [
    ("sysmon_boot",    r"\[SYSMON\]\s+procs=[5-9]\d*\s+threads=[5-9]\d*"),
    ("sysmon_pid4",    r"\[SYSMON_PROC\]\s+pid=4\b[^\n]*prot=1"),
    ("explorer_pass",  r"\[M55_EXPLORER\]\s+PASS\s+lfn=1\s+enum=[1-9]\d*\s+copy=1\s+move=1\s+clip=1\s+shfolder=1\s+argv=3\s+shellexec=1"),
    ("explorer_exit",  r"\[QUAL64\]\s+path=\\QUAL\\APEXEXP\.EXE\s+load_status=0x0000000000000000\s+exit_status=0x0000000000000000\s+entered=1"),
    ("taskmgr_pass",   r"\[M55_TASKMGR\]\s+PASS\s+procs=[6-9]\d*\s+threads=[6-9]\d*[^\n]*shellexec=1\s+prot_deny=1\s+self_pid=1000"),
    ("taskmgr_exit",   r"\[QUAL64\]\s+path=\\QUAL\\APEXTMGR\.EXE\s+load_status=0x0000000000000000\s+exit_status=0x0000000000000000\s+entered=1"),
    ("sysmon_after",   r"\[SYSMON\][^\n]*shell_exec=1"),
]


def evaluate_transcript(log: str) -> dict:
    checks = {}
    for name, pat in REQUIRED_MARKERS:
        checks[name] = bool(re.search(pat, log))
    passed = all(checks.values())
    return {"passed": passed, "checks": checks}


def self_test() -> int:
    sample_pass = "\n".join([
        "[SYSMON] procs=5 threads=5 pfn=128 pool_used=102400 shell_exec=0",
        "[SYSMON_PROC] pid=4 ppid=0 prot=1 ws_kb=4096 name=System",
        "[M55_EXPLORER] PASS lfn=1 enum=1 copy=1 move=1 clip=1 shfolder=1 argv=3 shellexec=1",
        r"[QUAL64] path=\QUAL\APEXEXP.EXE load_status=0x0000000000000000 exit_status=0x0000000000000000 entered=1",
        "[M55_TASKMGR] PASS procs=6 threads=6 pfn=256 pool_used=102400 shellexec=1 prot_deny=1 self_pid=1000",
        r"[QUAL64] path=\QUAL\APEXTMGR.EXE load_status=0x0000000000000000 exit_status=0x0000000000000000 entered=1",
        "[SYSMON] procs=5 threads=5 pfn=128 pool_used=102400 shell_exec=1",
    ])
    res = evaluate_transcript(sample_pass)
    assert res["passed"], f"Expected pass on synthetic transcript, got {res}"

    sample_fail = sample_pass.replace("prot_deny=1", "prot_deny=0")
    res2 = evaluate_transcript(sample_fail)
    assert not res2["passed"] and not res2["checks"]["taskmgr_pass"]
    print("[M55 SELF-TEST] PASS")
    return 0


def send_cmd(proc: subprocess.Popen, cmd: str, wait_sec: float = 2.0, buf_list=None) -> str:
    assert proc.stdin is not None and proc.stdout is not None
    proc.stdin.write((cmd + "\r\n").encode("ascii"))
    proc.stdin.flush()
    end = time.time() + wait_sec
    chunk_out = []
    fd = proc.stdout.fileno()
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.1)
        if r:
            data = os.read(fd, 4096)
            if not data:
                break
            text = data.decode("latin1", errors="replace")
            chunk_out.append(text)
            if buf_list is not None:
                buf_list.append(text)
    return "".join(chunk_out)


def wait_for_prompt(proc: subprocess.Popen, timeout: float, buf_list) -> bool:
    assert proc.stdout is not None
    fd = proc.stdout.fileno()
    end = time.time() + timeout
    acc = ""
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.2)
        if r:
            data = os.read(fd, 4096)
            if not data:
                break
            text = data.decode("latin1", errors="replace")
            buf_list.append(text)
            acc += text
            if "apex64-krnl>" in acc or "apex64>" in acc or "ApeX64>" in acc or "apex>" in acc:
                return True
    return False


def run_qemu(iso: str, disk: str, timeout: int, json_out: str) -> int:
    cmd = [
        "qemu-system-x86_64",
        "-m", "512M",
        "-boot", "d",
        "-cdrom", iso,
        "-drive", f"file={disk},format=raw,if=ide,index=0",
        "-vga", "std",
        "-serial", "stdio",
        "-display", "none",
        "-no-reboot",
    ]
    print("[M55 QUAL] Launching QEMU:", " ".join(cmd), flush=True)
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    buf = []
    try:
        got_prompt = wait_for_prompt(proc, min(25.0, float(timeout)), buf)
        if not got_prompt:
            print("[M55 QUAL] WARNING: prompt not detected within initial timeout", flush=True)
        send_cmd(proc, "sysmon", 2.0, buf)
        send_cmd(proc, r"run-pe \QUAL\APEXEXP.EXE", 5.0, buf)
        send_cmd(proc, r"run-pe \QUAL\APEXTMGR.EXE", 4.0, buf)
        send_cmd(proc, "sysmon", 2.0, buf)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()

    transcript = "".join(buf)
    print("----- M55 SERIAL TRANSCRIPT START -----")
    print(transcript)
    print("----- M55 SERIAL TRANSCRIPT END -----")

    report = evaluate_transcript(transcript)
    report["transcript_len"] = len(transcript)
    if json_out:
        with open(json_out, "w", encoding="utf-8") as f:
            json.dump(report, f, indent=2)
    return 0 if report["passed"] else 1


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--iso", default="")
    ap.add_argument("--disk", default="")
    ap.add_argument("--timeout", type=int, default=60)
    ap.add_argument("--json-out", default="")
    args = ap.parse_args()

    if args.self_test:
        return self_test()
    if not (args.iso and args.disk):
        ap.error("--iso and --disk are required")
    return run_qemu(args.iso, args.disk, args.timeout, args.json_out)


if __name__ == "__main__":
    sys.exit(main())
