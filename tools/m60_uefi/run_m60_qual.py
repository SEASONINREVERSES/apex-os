#!/usr/bin/env python3
"""M60 Live Dual Legacy BIOS + 64-bit UEFI OVMF QEMU Qualification Harness."""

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

BIOS_MARKERS = [
    ("bios_prompt", r"apex64-krnl>"),
    ("bios_info",   r"\[BOOT_INFO\]\s+protocol=multiboot1\s+firmware=bios\b"),
]

UEFI_MARKERS = [
    ("uefi_prompt", r"apex64-krnl>"),
    ("uefi_gop_log", r"\[VIDEO64\]\s+backend=uefi-gop\s+mode=\d+x\d+x32"),
    ("uefi_info",   r"\[BOOT_INFO\]\s+protocol=multiboot2\s+firmware=uefi\s+fb=gop\s+res=\d+x\d+\s+acpi_rev=[12]"),
]


def evaluate(bios_log: str, uefi_log: str) -> dict:
    checks = {}
    for name, pat in BIOS_MARKERS:
        checks[name] = bool(re.search(pat, bios_log))
    for name, pat in UEFI_MARKERS:
        checks[name] = bool(re.search(pat, uefi_log))
    return {"passed": all(checks.values()), "checks": checks}


def self_test() -> int:
    bios_ok = "apex64-krnl>\n[BOOT_INFO] protocol=multiboot1 firmware=bios fb=bga res=800x600 acpi_rev=0 oem=NONE\n"
    uefi_ok = "[VIDEO64] backend=uefi-gop mode=800x600x32\napex64-krnl>\n[BOOT_INFO] protocol=multiboot2 firmware=uefi fb=gop res=800x600 acpi_rev=2 oem=BOCHS\n"
    r = evaluate(bios_ok, uefi_ok)
    assert r["passed"], f"Expected pass, got {r}"
    r2 = evaluate(bios_ok, uefi_ok.replace("firmware=uefi", "firmware=bios"))
    assert not r2["passed"] and not r2["checks"]["uefi_info"]
    print("[M60 SELF-TEST] PASS")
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


def find_ovmf_firmware():
    pairs = [
        ("/usr/share/OVMF/OVMF_CODE_4M.fd", "/usr/share/OVMF/OVMF_VARS_4M.fd"),
        ("/usr/share/OVMF/OVMF_CODE.fd",    "/usr/share/OVMF/OVMF_VARS.fd"),
        ("/usr/share/edk2/ovmf/OVMF_CODE.fd", "/usr/share/edk2/ovmf/OVMF_VARS.fd"),
    ]
    for code, vars_f in pairs:
        if os.path.isfile(code) and os.path.isfile(vars_f):
            return ("pflash", code, vars_f)
    for single in ("/usr/share/ovmf/OVMF.fd", "/usr/share/OVMF/OVMF.fd"):
        if os.path.isfile(single):
            return ("bios", single, None)
    return None


def build_hybrid_iso(kernel_elf: Path, iso_out: Path, work_dir: Path) -> None:
    isodir = work_dir / "hybrid_iso"
    (isodir / "boot" / "grub").mkdir(parents=True, exist_ok=True)
    shutil.copy2(kernel_elf, isodir / "boot" / "apex_krnl64.elf")
    grub_cfg = (
        'set timeout=0\n'
        'set default=0\n'
        'insmod all_video\n'
        'menuentry "Apex OS M60 Hybrid" {\n'
        '    if [ "$grub_platform" = "efi" ]; then\n'
        '        set gfxpayload=800x600x32\n'
        '        multiboot2 /boot/apex_krnl64.elf apex_mode=diag\n'
        '    else\n'
        '        multiboot /boot/apex_krnl64.elf apex_mode=diag\n'
        '    fi\n'
        '    boot\n'
        '}\n'
    )
    (isodir / "boot" / "grub" / "grub.cfg").write_text(grub_cfg, encoding="utf-8")
    subprocess.run(["grub-mkrescue", "-o", str(iso_out), str(isodir)], check=True)


def boot_and_probe(qemu_cmd: list, timeout_s: float = 45.0) -> str:
    proc = subprocess.Popen(
        qemu_cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        bufsize=0,
    )
    buf = []
    try:
        read_until(proc, "apex64-krnl>", timeout_s, buf)
        send_cmd(proc, "boot-info", "apex64-krnl>", 15.0, buf)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
    return "".join(buf)


def main() -> int:
    if "--self-test" in sys.argv:
        return self_test()

    repo = Path(".").resolve()
    kernel = repo / "build" / "amd64" / "apex_krnl64.elf"
    disk = repo / "build" / "amd64" / "apex_disk64.img"
    if not kernel.is_file() or not disk.is_file():
        print("[M60 ERROR] Build kernel and disk first (make ARCH=amd64 all)", file=sys.stderr)
        return 2

    ovmf = find_ovmf_firmware()
    if not ovmf:
        print("[M60 ERROR] OVMF firmware not found (install ovmf package)", file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory(prefix="apex_m60_") as td:
        tdir = Path(td)
        iso_path = tdir / "apex_m60_hybrid.iso"
        work_disk = tdir / "work_disk.img"
        shutil.copy2(disk, work_disk)
        build_hybrid_iso(kernel, iso_path, tdir)

        base_args = [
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
            "-serial", "stdio",
            "-monitor", "none",
        ]

        print("[M60] Boot 1/2: Legacy BIOS (hybrid ISO)...")
        bios_log = boot_and_probe(base_args)

        uefi_args = list(base_args)
        if ovmf[0] == "pflash":
            vars_copy = tdir / "OVMF_VARS.fd"
            shutil.copy2(ovmf[2], vars_copy)
            uefi_args += [
                "-drive", f"if=pflash,format=raw,readonly=on,file={ovmf[1]}",
                "-drive", f"if=pflash,format=raw,file={vars_copy}",
            ]
        else:
            uefi_args += ["-bios", ovmf[1]]

        print("[M60] Boot 2/2: 64-bit UEFI OVMF (same hybrid ISO)...")
        uefi_log = boot_and_probe(uefi_args, timeout_s=60.0)

        res = evaluate(bios_log, uefi_log)
        report = {
            "passed": res["passed"],
            "checks": res["checks"],
            "ovmf": ovmf,
            "bios_tail": bios_log[-1200:],
            "uefi_tail": uefi_log[-1200:],
        }
        out_path = repo / "build" / "amd64" / "m60_qual_report.json"
        out_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(json.dumps({"passed": res["passed"], "checks": res["checks"]}, indent=2))
        if not res["passed"]:
            print("--- BIOS LOG TAIL ---\n" + bios_log[-1200:])
            print("--- UEFI LOG TAIL ---\n" + uefi_log[-1200:])
            return 1
        print("[M60 QUAL] PASS — Dual Legacy BIOS + 64-bit UEFI OVMF verified!")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
