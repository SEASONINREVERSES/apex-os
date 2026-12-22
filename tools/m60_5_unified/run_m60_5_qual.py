#!/usr/bin/env python3
"""M60.5 Integrated Unified Bundle Boot Smoke Gate (M52-M60 in one session).

Verifies that the single unified disk image produced by `make ARCH=amd64 all`
(without any ad-hoc per-milestone mcopy staging of DLLs or apps) boots cleanly
with RTL8139 SLIRP + ATAPI CD-ROM + USB xHCI and executes APEXEXP.EXE,
APEXTMGR.EXE, APEXWEB.EXE, and CMD.EXE directly from \\APEX\\ in one session.
"""

import json
import os
import re
import select
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REQUIRED_MARKERS = [
    ("prompt",       r"apex64-krnl>"),
    ("boot_info",    r"\[BOOT_INFO\]\s+protocol=multiboot[12]"),
    ("cdrom_mount",  r"\[CDROM\]\s+present=1\b.*iso_mounted=1"),
    ("dhcp_lease",   r"10\.0\.2\.15"),
    ("apexexp_ok",   r"\[QUAL64\]\s+path=\\APEX\\APEXEXP\.EXE\s+load_status=0x0000000000000000\s+exit_status=0x0000000000000000\s+entered=1"),
    ("apextmgr_ok",  r"\[QUAL64\]\s+path=\\APEX\\APEXTMGR\.EXE\s+load_status=0x0000000000000000\s+exit_status=0x0000000000000000\s+entered=1"),
    ("apexweb_ok",   r"\[QUAL64\]\s+path=\\APEX\\APEXWEB\.EXE\s+load_status=0x0000000000000000\s+exit_status=0x0000000000000000\s+entered=1"),
    ("cmd_prompt",   r"Apex OS \[Version "),
]


def evaluate(log: str) -> dict:
    checks = {name: bool(re.search(pat, log)) for name, pat in REQUIRED_MARKERS}
    return {"passed": all(checks.values()), "checks": checks}


def self_test() -> int:
    sample = (
        "apex64-krnl>\n"
        "[BOOT_INFO] protocol=multiboot1 firmware=bios fb=bga res=800x600 acpi_rev=0 oem=NONE\n"
        "[CDROM] present=1 model=QEMU DVD-ROM iso_mounted=1 vol=ISOIMAGE blocks=100 blksize=2048\n"
        "[NET] DHCP bound IP=10.0.2.15\n"
        "[QUAL64] path=\\APEX\\APEXEXP.EXE load_status=0x0000000000000000 exit_status=0x0000000000000000 entered=1\n"
        "[QUAL64] path=\\APEX\\APEXTMGR.EXE load_status=0x0000000000000000 exit_status=0x0000000000000000 entered=1\n"
        "[QUAL64] path=\\APEX\\APEXWEB.EXE load_status=0x0000000000000000 exit_status=0x0000000000000000 entered=1\n"
        "Apex OS [Version 0.5.1 / NT 10.0.19045 AMD64]\n"
    )
    r = evaluate(sample)
    assert r["passed"], f"Expected pass, got {r}"
    r2 = evaluate(sample.replace("10.0.2.15", "0.0.0.0"))
    assert not r2["passed"] and not r2["checks"]["dhcp_lease"]
    print("[M60.5 SELF-TEST] PASS")
    return 0


def read_until(proc, marker: str, timeout_s: float, buf: list, start_idx: int = 0) -> str:
    deadline = time.time() + timeout_s
    fd = proc.stdout.fileno()
    while time.time() < deadline:
        rem = max(0.05, min(0.2, deadline - time.time()))
        r, _, _ = select.select([fd], [], [], rem)
        if not r:
            if proc.poll() is not None:
                break
            continue
        chunk = os.read(fd, 4096)
        if not chunk:
            if proc.poll() is not None:
                break
            continue
        buf.append(chunk.decode("latin1", errors="replace"))
        if marker and marker in "".join(buf[start_idx:]):
            return "".join(buf)
    return "".join(buf)


def send_cmd(proc, cmd: str, wait_marker: str, timeout_s: float, buf: list) -> str:
    start_idx = len(buf)
    proc.stdin.write((cmd + "\n").encode("ascii"))
    proc.stdin.flush()
    return read_until(proc, wait_marker, timeout_s, buf, start_idx=start_idx)


def main() -> int:
    if "--self-test" in sys.argv:
        return self_test()

    repo = Path(".").resolve()
    iso_path = repo / "build" / "amd64" / "apex_os64.iso"
    disk_path = repo / "build" / "amd64" / "apex_disk64.img"
    if not iso_path.is_file() or not disk_path.is_file():
        print("[M60.5 ERROR] Missing ISO or disk image", file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory(prefix="apex_m60_5_") as td:
        work_disk = Path(td) / "unified_disk.img"
        shutil.copy2(disk_path, work_disk)

        qemu_cmd = [
            "qemu-system-x86_64",
            "-machine", "pc",
            "-cpu", "qemu64",
            "-m", "256",
            "-no-reboot",
            "-display", "none",
            "-vga", "std",
            "-drive", f"file={work_disk},format=raw,if=ide,index=0,media=disk",
            "-drive", f"file={iso_path},media=cdrom,if=ide,index=2,readonly=on",
            "-boot", "d",
            "-netdev", "user,id=n0",
            "-device", "rtl8139,netdev=n0",
            "-device", "qemu-xhci",
            "-serial", "stdio",
            "-monitor", "none",
        ]

        proc = subprocess.Popen(
            qemu_cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        buf = []
        try:
            read_until(proc, "apex64-krnl>", 45.0, buf)
            send_cmd(proc, "boot-info", "apex64-krnl>", 10.0, buf)
            send_cmd(proc, "cd-info", "apex64-krnl>", 10.0, buf)
            send_cmd(proc, "usb-info", "apex64-krnl>", 10.0, buf)
            send_cmd(proc, "net-dhcp", "apex64-krnl>", 20.0, buf)
            send_cmd(proc, r"run-pe \APEX\APEXEXP.EXE", "apex64-krnl>", 20.0, buf)
            send_cmd(proc, r"run-pe \APEX\APEXTMGR.EXE", "apex64-krnl>", 20.0, buf)
            send_cmd(proc, r"run-pe \APEX\APEXWEB.EXE", "apex64-krnl>", 20.0, buf)
            send_cmd(proc, r"run-pe \APEX\CMD.EXE", "C:\\>", 15.0, buf)
            send_cmd(proc, "VER", "C:\\>", 10.0, buf)
            send_cmd(proc, "EXIT", "apex64-krnl>", 10.0, buf)
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()

        log = "".join(buf)
        res = evaluate(log)
        out_path = repo / "build" / "amd64" / "m60_5_qual_report.json"
        out_path.write_text(json.dumps({
            "passed": res["passed"],
            "checks": res["checks"],
            "log_tail": log[-2500:],
        }, indent=2), encoding="utf-8")
        print(json.dumps(res, indent=2))
        if not res["passed"]:
            print("--- LOG TAIL ---\n" + log[-2500:])
            return 1
        print("[M60.5 UNIFIED QUAL] PASS — All M52-M60 components verified together in one boot!")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
