#!/usr/bin/env python3
r"""M59 Live QEMU ATAPI CD-ROM + Read-Only ISO9660 (D:\) Qualification Harness."""
import argparse
import os
import select
import shutil
import subprocess
import sys
import tempfile
import time

REQUIRED_MARKERS = [
    "[ATAPI] CD-ROM detected:",
    "[ISO9660] Mounted D:\\",
    "[CDROM] present=1",
    "iso_mounted=1",
    "[CDROM] ls \\",
    "[CDROM] cat \\BOOT\\GRUB\\GRUB.CFG",
    "[M59_CDROM_R3] STAT D:\\BOOT OK",
    "[M59_CDROM_R3] ENUM D:\\* OK",
    "[M59_CDROM_R3] READ D:\\BOOT\\GRUB\\GRUB.CFG OK",
    "[M59_CDROM_R3] RO_DENY D:\\ OK",
    "[M59_CDROM_R3] PASS",
]


def check_markers(log_text: str):
    return [m for m in REQUIRED_MARKERS if m not in log_text]


def self_test() -> int:
    sample = "\n".join(REQUIRED_MARKERS) + "\n"
    missing = check_markers(sample)
    if missing:
        print(f"[M59 SELF-TEST] FAIL missing={missing}", file=sys.stderr)
        return 1
    if not check_markers("incomplete log"):
        print("[M59 SELF-TEST] FAIL negative test", file=sys.stderr)
        return 1
    print("[M59 SELF-TEST] PASS")
    return 0


def send_and_wait(proc, cmd: str, wait_token: str, timeout: float, buf: list) -> bool:
    if cmd:
        proc.stdin.write((cmd + "\n").encode("ascii"))
        proc.stdin.flush()
    deadline = time.time() + timeout
    while time.time() < deadline:
        r, _, _ = select.select([proc.stdout], [], [], 0.25)
        if r:
            chunk = os.read(proc.stdout.fileno(), 4096)
            if not chunk:
                break
            text = chunk.decode("latin-1", errors="replace")
            buf.append(text)
            sys.stdout.write(text)
            sys.stdout.flush()
            if wait_token in "".join(buf):
                return True
    return wait_token in "".join(buf)


def run_live(iso: str, disk: str, m59_exe: str, timeout: int) -> int:
    work_dir = tempfile.mkdtemp(prefix="apex_m59_")
    work_disk = os.path.join(work_dir, "apex_m59_disk.img")
    shutil.copyfile(disk, work_disk)

    part_spec = f"{work_disk}@@1048576"
    subprocess.run(["mmd", "-D", "s", "-i", part_spec, "::/QUAL"], check=False)
    subprocess.run(["mcopy", "-o", "-i", part_spec, m59_exe, "::/QUAL/M59CD.EXE"], check=True)

    qemu_cmd = [
        "qemu-system-x86_64",
        "-m", "256M",
        "-cdrom", iso,
        "-hda", work_disk,
        "-boot", "d",
        "-display", "none",
        "-serial", "stdio",
        "-monitor", "none",
        "-no-reboot",
    ]
    print("[M59 QUAL] Launching:", " ".join(qemu_cmd))
    proc = subprocess.Popen(
        qemu_cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    buf = []
    try:
        if not send_and_wait(proc, "", "apex64-krnl>", float(timeout), buf):
            print("[M59 QUAL] FAIL: timed out waiting for apex64-krnl>", file=sys.stderr)
            return 1

        send_and_wait(proc, "cd-info", "iso_mounted=1", 15.0, buf)
        send_and_wait(proc, "cd-ls", "apex64-krnl>", 15.0, buf)
        send_and_wait(proc, "cd-cat \\BOOT\\GRUB\\GRUB.CFG", "multiboot", 15.0, buf)
        send_and_wait(proc, "run-pe \\QUAL\\M59CD.EXE", "[M59_CDROM_R3] PASS", 45.0, buf)
        time.sleep(1.0)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
        shutil.rmtree(work_dir, ignore_errors=True)

    full_log = "".join(buf)
    missing = check_markers(full_log)
    if missing:
        print(f"[M59 QUAL] FAIL missing markers: {missing}", file=sys.stderr)
        return 1
    print("[M59 QUAL] PASS (ATAPI CD-ROM + ISO9660 D:\\ kernel & Ring 3 verified)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--iso", default="build/amd64/apex_os64.iso")
    ap.add_argument("--disk", default="build/amd64/apex_disk64.img")
    ap.add_argument("--m59-exe", default="build/amd64/M59CD.EXE")
    ap.add_argument("--timeout", type=int, default=60)
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    return run_live(args.iso, args.disk, args.m59_exe, args.timeout)


if __name__ == "__main__":
    sys.exit(main())
