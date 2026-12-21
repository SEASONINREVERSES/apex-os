#!/usr/bin/env python3
"""
Apex OS Milestone 58 — Live QEMU Ring 3 CMD.EXE CP/M-DOS Shell CI Harness.

Boots Apex OS with RTL8139 + SLIRP, runs `net-dhcp` + `run-pe \\QUAL\\CMD.EXE`
which executes `\\APEX\\M58TEST.BAT` exercising full DOS commands, redirection,
batch control flow, TASKLIST, TASKKILL /PID 4 guard, IPCONFIG, and APEXCTL.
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
    ("dhcp_bound",    r"\[M53_DHCP\]\s+status=BOUND\s+ip=10\.0\.2\.15"),
    ("ver_out",       r"Apex OS \[Version 0\.5\.1-preview"),
    ("type_redir",    r"FirstLine_ApexDOS58"),
    ("type_append",   r"SecondLine_OK"),
    ("copy_out",      r"1 file\(s\) copied\."),
    ("dir_out",       r"M58REN\.TXT"),
    ("tasklist_out",  r"PID=4\b"),
    ("taskkill_deny", r"Access is denied \(protected system PID\)"),
    ("ipconfig_out",  r"IPv4 Address\. \. \. \. : 10\.0\.2\.15"),
    ("apexctl_sys",   r"\[APEXCTL\]\s+procs=[5-9]\d*"),
    ("apexctl_rng",   r"\[APEXCTL\]\s+csprng_init=1"),
    ("cmd_pass",      r"\[M58_CMD\]\s+PASS\s+dos=1\s+batch=1\s+redir=1\s+tasklist=1\s+taskkill_guard=1\s+ipconfig=1\s+apexctl=1"),
    ("cmd_exit",      r"\[QUAL64\]\s+path=\\QUAL\\CMD\.EXE\s+load_status=0x0000000000000000\s+exit_status=0x0000000000000000\s+entered=1"),
]


def evaluate_transcript(log: str) -> dict:
    checks = {}
    for name, pat in REQUIRED_MARKERS:
        checks[name] = bool(re.search(pat, log))
    passed = all(checks.values())
    return {"passed": passed, "checks": checks}


def self_test() -> int:
    sample_pass = "\n".join([
        "[M53_DHCP] status=BOUND ip=10.0.2.15 gw=10.0.2.2 dns=10.0.2.3",
        "Apex OS [Version 0.5.1-preview / NT 10.0.19045 AMD64]",
        "FirstLine_ApexDOS58",
        "SecondLine_OK",
        "        1 file(s) copied.",
        "                 M58REN.TXT",
        "System  PID=4  WS=512K",
        "ERROR: Access is denied (protected system PID).",
        "   IPv4 Address. . . . : 10.0.2.15",
        "[APEXCTL] procs=6 pfn=128 pool_used=24000",
        "[APEXCTL] csprng_init=1 bytes=0",
        "[M58_CMD] PASS dos=1 batch=1 redir=1 tasklist=1 taskkill_guard=1 ipconfig=1 apexctl=1",
        r"[QUAL64] path=\QUAL\CMD.EXE load_status=0x0000000000000000 exit_status=0x0000000000000000 entered=1",
    ])
    res = evaluate_transcript(sample_pass)
    assert res["passed"], f"Expected pass on synthetic transcript, got {res}"

    res2 = evaluate_transcript(sample_pass.replace("SecondLine_OK", ""))
    assert not res2["passed"] and not res2["checks"]["type_append"]
    print("[M58 SELF-TEST] PASS")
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
        "-netdev", "user,id=net0",
        "-device", "rtl8139,netdev=net0",
        "-serial", "stdio",
        "-display", "none",
        "-no-reboot",
    ]
    print("[M58 QUAL] Launching QEMU:", " ".join(cmd), flush=True)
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
            print("[M58 QUAL] WARNING: prompt not detected within initial timeout", flush=True)
        send_cmd(proc, "net-dhcp", 4.0, buf)
        send_cmd(proc, r"run-pe \QUAL\CMD.EXE", 6.0, buf)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()

    transcript = "".join(buf)
    print("----- M58 SERIAL TRANSCRIPT START -----")
    print(transcript)
    print("----- M58 SERIAL TRANSCRIPT END -----")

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
