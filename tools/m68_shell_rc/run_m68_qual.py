#!/usr/bin/env python3
"""
Paragon OS Milestone 68 — Live QEMU Qualification Harness (WO-M68)

Runs both pc (BGA) and q35 (virtio-gpu 2D) chipsets with apex_mode=diag and
verifies:
  1. m68-selftest (kernel Winlogon + LKG + Lucovsky SEH + stack-trash capture)
  2. run-pe \\APEX\\PRGNDESK.EXE (Ring 3 decoupled desktop shell + M67 contracts)
  3. run-pe \\APEX\\WINLOGON.EXE (Ring 3 session supervisor + crash-only respawn + LKG)
  4. run-pe \\QUAL\\M68CRASH.EXE (live Ring 3 0xC0000005 containment + OOP crash capture)
  5. run-pe \\QUAL\\M68TEST.EXE (live OOP crash readback + invalid-ptr rejection + stats)
  6. winlogon-stats (Ring 0 telemetry dump)
"""
import argparse
import os
import select
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ISO_PATH = ROOT / "build" / "amd64" / "apex_os_amd64.iso"
DISK_PATH = ROOT / "build" / "amd64" / "apex_disk64.img"
PRGNDESK_EXE = ROOT / "build" / "amd64" / "PRGNDESK.EXE"
WINLOGON_EXE = ROOT / "build" / "amd64" / "WINLOGON.EXE"
CRASH_EXE = ROOT / "build" / "amd64" / "M68CRASH.EXE"
TEST_EXE = ROOT / "build" / "amd64" / "M68TEST.EXE"

REQUIRED_MARKERS = [
    "[M68_KERNEL_SELFTEST] PASS",
    "[PARAGONDESK] READY workarea=1024x728 boot_ok=1",
    "[WINLOGON] SUPERVISION_PASS",
    "[M68CRASH] Triggering deliberate Ring 3 0xC0000005 fault",
    "[PS64] User-mode exception caught",
    "[M68TEST] OOP_CRASH_CAPTURE: PASS",
    "[M68TEST] INVALID_PTR: PASS",
    "[M68TEST] SUPERVISOR_STATS: PASS",
    "[M68TEST] ALL_PASS",
    "[M68_WINLOGON] shell=\\APEX\\PRGNDESK.EXE",
    "[M68_SEH] first_chance=",
]

FORBIDDEN_MARKERS = [
    "*** STOP:",
    "KERNEL PANIC",
    "DOUBLE KERNEL EXCEPTION",
    "[M68_KERNEL_SELFTEST] FAIL",
    "[PARAGONDESK] FAIL",
    "[PARAGONDESK] INIT_FAIL",
    "[WINLOGON] FAIL",
    "[WINLOGON] SUPERVISION_FAIL",
    "[M68CRASH] FAIL",
    "[M68TEST] FAIL",
]


def stage_qual_binaries(disk_copy: Path) -> None:
    part_img = f"{disk_copy}@@1048576"
    subprocess.run(["mmd", "-D", "s", "-i", part_img, "::/QUAL"], check=False)
    for exe in (PRGNDESK_EXE, WINLOGON_EXE, CRASH_EXE, TEST_EXE):
        if not exe.exists():
            raise FileNotFoundError(f"Missing M68 qualification binary: {exe}")
        subprocess.run(
            ["mcopy", "-o", "-i", part_img, str(exe), f"::/QUAL/{exe.name}"],
            check=True,
        )


def build_qemu_cmd(machine: str, disk_copy: Path) -> list[str]:
    base = [
        "qemu-system-x86_64",
        "-m", "512M",
        "-smp", "1",
        "-display", "none",
        "-boot", "order=d",
        "-no-reboot",
        "-serial", "stdio",
        "-monitor", "none",
    ]
    if machine == "pc":
        return base + [
            "-machine", "pc",
            "-vga", "std",
            "-cdrom", str(ISO_PATH),
            "-drive", f"file={disk_copy},format=raw,if=ide,index=0,media=disk",
        ]
    elif machine == "q35":
        return base + [
            "-machine", "q35",
            "-device", "virtio-gpu-pci",
            "-drive", f"id=ahci0,file={disk_copy},format=raw,if=none",
            "-device", "ide-hd,drive=ahci0,bus=ide.0",
            "-drive", f"id=cd0,file={ISO_PATH},format=raw,if=none,media=cdrom",
            "-device", "ide-cd,drive=cd0,bus=ide.2",
        ]
    raise ValueError(f"Unsupported machine: {machine}")


def run_machine(machine: str, timeout_s: int = 90) -> str:
    with tempfile.TemporaryDirectory(prefix=f"m68_{machine}_") as td:
        disk_copy = Path(td) / "apex_disk64.img"
        shutil.copy2(DISK_PATH, disk_copy)
        stage_qual_binaries(disk_copy)

        cmd = build_qemu_cmd(machine, disk_copy)
        proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        assert proc.stdin is not None and proc.stdout is not None
        fd = proc.stdout.fileno()
        os.set_blocking(fd, False)

        out_chunks: list[str] = []
        deadline = time.time() + timeout_s
        stage = 0
        # Stage progression:
        # 0 -> wait for prompt -> send m68-selftest
        # 1 -> wait for M68_KERNEL_SELFTEST -> send run-pe \APEX\PRGNDESK.EXE
        # 2 -> wait for PARAGONDESK READY -> send run-pe \APEX\WINLOGON.EXE
        # 3 -> wait for WINLOGON SUPERVISION_PASS -> send run-pe \QUAL\M68CRASH.EXE
        # 4 -> wait for User-mode exception caught -> send run-pe \QUAL\M68TEST.EXE
        # 5 -> wait for M68TEST ALL_PASS -> send winlogon-stats
        # 6 -> wait for [M68_SEH] first_chance= -> done

        def send_cmd(s: str) -> None:
            time.sleep(0.35)
            proc.stdin.write((s + "\r\n").encode("ascii"))
            proc.stdin.flush()

        try:
            while time.time() < deadline:
                rlist, _, _ = select.select([fd], [], [], 0.2)
                if rlist:
                    try:
                        data = os.read(fd, 4096)
                    except BlockingIOError:
                        data = b""
                    if data:
                        out_chunks.append(data.decode("utf-8", errors="replace"))
                        joined = "".join(out_chunks)
                        if stage == 0 and ("apex64-krnl>" in joined or "paragon64-krnl>" in joined):
                            send_cmd("m68-selftest")
                            stage = 1
                        elif stage == 1 and ("[M68_KERNEL_SELFTEST] PASS" in joined or "[M68_KERNEL_SELFTEST] FAIL" in joined):
                            send_cmd(r"run-pe \QUAL\PRGNDESK.EXE")
                            stage = 2
                        elif stage == 2 and ("[PARAGONDESK] READY" in joined or "[PARAGONDESK] INIT_FAIL" in joined):
                            send_cmd(r"run-pe \QUAL\WINLOGON.EXE")
                            stage = 3
                        elif stage == 3 and ("[WINLOGON] SUPERVISION_PASS" in joined or "[WINLOGON] SUPERVISION_FAIL" in joined):
                            send_cmd(r"run-pe \QUAL\M68CRASH.EXE")
                            stage = 4
                        elif stage == 4 and ("[PS64] User-mode exception caught" in joined or "[M68CRASH] FAIL" in joined):
                            time.sleep(0.5)
                            send_cmd(r"run-pe \QUAL\M68TEST.EXE")
                            stage = 5
                        elif stage == 5 and ("[M68TEST] ALL_PASS" in joined or "[M68TEST] FAIL" in joined):
                            send_cmd("winlogon-stats")
                            stage = 6
                        elif stage == 6 and "[M68_SEH] first_chance=" in joined:
                            time.sleep(0.4)
                            break
                if proc.poll() is not None:
                    break
                time.sleep(0.05)
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()

        return "".join(out_chunks)


def verify_log(machine: str, log: str) -> None:
    for bad in FORBIDDEN_MARKERS:
        if bad in log:
            raise AssertionError(f"[{machine}] Forbidden marker detected: {bad}")
    for req in REQUIRED_MARKERS:
        if req not in log:
            raise AssertionError(f"[{machine}] Missing required marker: {req}")


def self_test() -> None:
    sample = "\n".join(REQUIRED_MARKERS)
    verify_log("selftest", sample)
    try:
        verify_log("selftest", sample + "\nKERNEL PANIC")
        raise RuntimeError("self-test failed to reject panic")
    except AssertionError:
        pass
    print("[M68_QUAL] --self-test PASS")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--machines", default="pc,q35")
    ap.add_argument("--timeout", type=int, default=90)
    args = ap.parse_args()

    if args.self_test:
        self_test()
        return 0

    for machine in [m.strip() for m in args.machines.split(",") if m.strip()]:
        print(f"[M68_QUAL] Booting machine={machine}...")
        log = run_machine(machine, timeout_s=args.timeout)
        print(log[-3500:] if len(log) > 3500 else log)
        verify_log(machine, log)
        print(f"[M68_QUAL] machine={machine} PASS")

    print("[M68_QUAL] ALL MACHINES PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
