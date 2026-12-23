#!/usr/bin/env python3
"""
Paragon OS Milestone 67 (WO-M67) Dual-Chipset Live QEMU Qualification Harness.
Boots Paragon OS amd64 in diagnostic shell mode on both:
  - pc  (i440FX + BGA/std VGA + IDE)
  - q35 (Q35 + virtio-gpu-pci 2D + AHCI)
Stages M67TEST.EXE into \\QUAL\\M67TEST.EXE and runs:
  1. m67-selftest
  2. run-pe \\QUAL\\M67TEST.EXE
  3. win32k-stats
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import time

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ISO_PATH = os.path.join(REPO_ROOT, "build", "amd64", "apex_os_amd64.iso")
DISK_PATH = os.path.join(REPO_ROOT, "build", "amd64", "apex_disk64.img")
M67TEST_EXE = os.path.join(REPO_ROOT, "build", "amd64", "M67TEST.EXE")

REQUIRED_MARKERS = [
    "[M67_KERNEL_SELFTEST] PASS",
    "[M67TEST] GDI_SCALE: dcs=128/128 dibs=64/64 flush=1",
    "[M67TEST] INVALID_PTR: PASS",
    "[M67TEST] SPI_WORKAREA: PASS",
    "[M67TEST] LAYERED_1000_SSE: PASS",
    "[M67TEST] USER_SYNC_AND_MSGWAIT: PASS",
    "M67TEST_RING3_ALL_PASS",
    "[M67_WIN32K] gdi_active=",
]

FORBIDDEN_MARKERS = [
    "KERNEL PANIC",
    "PAGE FAULT",
    "GENERAL PROTECTION FAULT",
    "DOUBLE FAULT",
    "[M67_KERNEL_SELFTEST] FAIL",
    "[M67TEST] FAIL",
]


def stage_test_disk(src_disk: str, dst_disk: str) -> None:
    shutil.copyfile(src_disk, dst_disk)
    part_spec = f"{dst_disk}@@1048576"
    subprocess.run(["mmd", "-D", "s", "-i", part_spec, "::/QUAL"], check=False,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    subprocess.run(["mcopy", "-o", "-i", part_spec, M67TEST_EXE, "::/QUAL/M67TEST.EXE"], check=True)


def run_machine(machine: str, timeout_s: int = 90) -> str:
    with tempfile.TemporaryDirectory(prefix=f"m67_{machine}_") as td:
        disk_copy = os.path.join(td, "apex_disk64.img")
        stage_test_disk(DISK_PATH, disk_copy)

        cmd = [
            "qemu-system-x86_64",
            "-machine", machine,
            "-m", "256M",
            "-display", "none",
            "-boot", "order=d",
            "-no-reboot",
            "-serial", "stdio",
            "-monitor", "none",
        ]
        if machine == "pc":
            cmd += [
                "-vga", "std",
                "-cdrom", ISO_PATH,
                "-drive", f"file={disk_copy},format=raw,if=ide,index=0,media=disk",
            ]
        else:
            cmd += [
                "-device", "virtio-gpu-pci",
                "-drive", f"id=ahci0,file={disk_copy},format=raw,if=none",
                "-device", "ide-hd,drive=ahci0,bus=ide.0",
                "-drive", f"id=cd0,file={ISO_PATH},format=raw,if=none,media=cdrom",
                "-device", "ide-cd,drive=cd0,bus=ide.2",
            ]

        proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        out_chunks = []
        stage = 0
        start = time.monotonic()
        os.set_blocking(proc.stdout.fileno(), False)

        try:
            while time.monotonic() - start < timeout_s:
                try:
                    data = proc.stdout.read(4096)
                except BlockingIOError:
                    data = None
                if data:
                    text = data.decode("utf-8", errors="replace")
                    out_chunks.append(text)
                    joined = "".join(out_chunks)
                    if stage == 0 and "apex64-krnl>" in joined:
                        proc.stdin.write(b"m67-selftest\r\n")
                        proc.stdin.flush()
                        stage = 1
                    elif stage == 1 and "[M67_KERNEL_SELFTEST]" in joined:
                        proc.stdin.write(b"run-pe \\QUAL\\M67TEST.EXE\r\n")
                        proc.stdin.flush()
                        stage = 2
                    elif stage == 2 and ("M67TEST_RING3_ALL_PASS" in joined or "[M67TEST] FAIL" in joined):
                        time.sleep(0.5)
                        proc.stdin.write(b"win32k-stats\r\n")
                        proc.stdin.flush()
                        stage = 3
                    elif stage == 3 and "[M67_WIN32K] gdi_active=" in joined:
                        time.sleep(0.5)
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
    print("[M67_QUAL] --self-test PASS")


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
        print(f"[M67_QUAL] Booting machine={machine}...")
        log = run_machine(machine, timeout_s=args.timeout)
        print(log[-3000:] if len(log) > 3000 else log)
        verify_log(machine, log)
        print(f"[M67_QUAL] machine={machine} PASS")

    print("[M67_QUAL] ALL MACHINES PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
