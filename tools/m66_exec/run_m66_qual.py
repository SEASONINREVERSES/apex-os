#!/usr/bin/env python3
r"""
Paragon OS Milestone 66 Live QEMU Qualification Gate (Dual pc + q35)
Verifies Executive Concurrency (CRITICAL_SECTION, WFMO, IOCP, Overlapped hEvent&1
bypass, CancelSynchronousIo), RDTSC exec-stats, ERESOURCE locks, m66-selftest,
and WinSock2 native socket handles + SO_RCVTIMEO.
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

REPO_ROOT = Path(__file__).resolve().parents[2]
BUILD_DIR = REPO_ROOT / "build" / "amd64"
ISO_PATH  = BUILD_DIR / "apex_os_amd64.iso"
DISK_SRC  = BUILD_DIR / "apex_disk64.img"
TEST_EXE  = BUILD_DIR / "M66TEST.EXE"
WS2_DLL   = BUILD_DIR / "WS2_32.DLL"


def run_cmd(cmd, check=True, capture=True):
    print(f"[M66_QUAL] $ {' '.join(str(c) for c in cmd)}")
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
    run_cmd(["mcopy", "-o", "-i", part_spec, str(TEST_EXE), "::/QUAL/M66TEST.EXE"])
    if WS2_DLL.exists():
        run_cmd(["mcopy", "-o", "-i", part_spec, str(WS2_DLL), "::/APEX/WS2_32.DLL"])


def verify_transcript(transcript: str) -> list[str]:
    errors = []
    required = [
        ("[M66_KERNEL_SELFTEST] PASS",
         "m66-selftest did not report PASS"),
        ("[M66_WIN32_TEST] PASS (cs_4t=1 wfmo=1 iocp=1 ov_bypass=1 cancel_io=1 ws2_opt=1)",
         "M66TEST.EXE did not print full PASS banner"),
        ("[M66_EXEC] tsc=",
         "exec-stats did not print RDTSC summary"),
        ("[M66_EXEC] iocps=",
         "exec-stats did not print IOCP telemetry"),
        ("[M66_LOCKS] active=",
         "locks command did not print ERESOURCE table"),
    ]
    for needle, msg in required:
        if needle not in transcript:
            errors.append(msg)

    forbidden = [
        ("KERNEL PANIC", "Unexpected KERNEL PANIC"),
        ("Double Fault", "Unexpected Double Fault"),
        ("General Protection Fault", "Unexpected General Protection Fault"),
        ("Page Fault", "Unexpected kernel Page Fault"),
        ("[M66_WIN32_TEST] FAIL", "M66TEST.EXE reported FAIL"),
    ]
    for needle, msg in forbidden:
        if needle in transcript:
            errors.append(msg)

    return errors


def build_qemu_cmd(machine: str, boot_disk: Path) -> list[str]:
    base = [
        "qemu-system-x86_64",
        "-machine", machine,
        "-m", "256M",
        "-display", "none",
        "-serial", "stdio",
        "-monitor", "none",
        "-no-reboot",
        "-boot", "order=d",
    ]
    if machine == "q35":
        base += [
            "-drive", f"id=ahci0,file={boot_disk},format=raw,if=none",
            "-device", "ide-hd,drive=ahci0,bus=ide.0",
            "-drive", f"id=cd0,file={ISO_PATH},format=raw,media=cdrom,readonly=on,if=none",
            "-device", "ide-cd,drive=cd0,bus=ide.2",
        ]
    else:
        base += [
            "-cdrom", str(ISO_PATH),
            "-drive", f"file={boot_disk},format=raw,if=ide,index=0,media=disk",
        ]
    base += [
        "-netdev", "user,id=net0",
        "-device", "rtl8139,netdev=net0",
    ]
    return base


def run_qemu_for_machine(machine: str, timeout_s: float = 90.0) -> str:
    commands = [
        "m66-selftest",
        r"run-pe \QUAL\M66TEST.EXE",
        "exec-stats",
        "locks",
    ]
    with tempfile.TemporaryDirectory(prefix=f"m66_{machine}_") as td:
        disk_copy = Path(td) / "apex_disk64.img"
        stage_boot_disk(disk_copy)
        qemu_cmd = build_qemu_cmd(machine, disk_copy)
        print(f"[M66_QUAL] Launching QEMU ({machine}): {' '.join(qemu_cmd)}")
        proc = subprocess.Popen(
            qemu_cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        assert proc.stdout is not None and proc.stdin is not None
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
    good = (
        "apex64-krnl> m66-selftest\n"
        "[M66_KERNEL_SELFTEST] PASS (iocp=1 cancel=1 prio=1 wdm=1 locks=1 verifier=1)\n"
        "apex64-krnl> run-pe \\QUAL\\M66TEST.EXE\n"
        "[M66_WIN32_TEST] PASS (cs_4t=1 wfmo=1 iocp=1 ov_bypass=1 cancel_io=1 ws2_opt=1)\n"
        "apex64-krnl> exec-stats\n"
        "[M66_EXEC] tsc=12345 intr=100 dpc=200 thr=300 csw=10 boost=2 decay=1\n"
        "[M66_EXEC] iocps=0 posted=5 dequeued=5 bypassed=1 cancelled=1 timers=1 wdm=0\n"
        "apex64-krnl> locks\n"
        "[M66_LOCKS] active=0 tracked=0\n"
    )
    errs = verify_transcript(good)
    assert not errs, f"Expected pass, got: {errs}"

    bad = good + "KERNEL PANIC: simulated\n"
    errs2 = verify_transcript(bad)
    assert any("KERNEL PANIC" in e for e in errs2), f"Expected panic detection, got: {errs2}"

    print("[M66_QUAL] Self-test PASS")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--machines", default="pc,q35")
    args = ap.parse_args()

    if args.self_test:
        return self_test()

    for m in [x.strip() for x in args.machines.split(",") if x.strip()]:
        transcript = run_qemu_for_machine(m)
        errs = verify_transcript(transcript)
        if errs:
            print(f"[M66_QUAL] FAIL ({m}):", file=sys.stderr)
            for e in errs:
                print(f"  - {e}", file=sys.stderr)
            return 1
        print(f"[M66_QUAL] PASS ({m})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
