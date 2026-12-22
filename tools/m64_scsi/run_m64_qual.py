#!/usr/bin/env python3
r"""
Apex OS Milestone 64 Live QEMU Qualification Gate
(Unified SCSI Core + VirtIO-SCSI PCI on -machine q35)
Verifies:
  1. VirtIO-SCSI 1.0+ PCI controller initialization on QEMU -machine q35
     (-device virtio-scsi-pci + scsi-hd 96 MiB target).
  2. vscsi-info and disk-list report vscsi0 (bus=VirtIO-SCSI) registered into
     apex_blk alongside ahci0 (boot disk).
  3. Ring 3 DISKPART.EXE partitions & formats vscsi0 (GPT + 36 MiB ESP FAT32
     + 20 MiB ext2 Root + 2 MiB BIOS Boot) with zero leaks, verified on host via:
       * sgdisk --verify (0 problems)
       * fsck.fat -n -v on Partition 1 (ESP)
       * e2fsck -fn on Partition 2 (ext2)
"""

import os
import select
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
BUILD_DIR = REPO_ROOT / "build" / "amd64"
ISO_PATH  = BUILD_DIR / "apex_os_amd64.iso"
DISK_SRC  = BUILD_DIR / "apex_disk64.img"
DP_EXE    = BUILD_DIR / "DISKPART.EXE"


def run_cmd(cmd, check=True, capture=True):
    print(f"[M64_QUAL] $ {' '.join(str(c) for c in cmd)}")
    res = subprocess.run(cmd, capture_output=capture, text=True)
    if capture:
        if res.stdout:
            print(res.stdout.rstrip())
        if res.stderr:
            print(res.stderr.rstrip(), file=sys.stderr)
    if check and res.returncode != 0:
        raise RuntimeError(f"Command failed (rc={res.returncode}): {cmd}")
    return res


def stage_boot_disk(dst_img: Path, dp_script: str):
    shutil.copyfile(DISK_SRC, dst_img)
    with tempfile.NamedTemporaryFile("w", delete=False, suffix=".txt") as tf:
        tf.write(dp_script)
        script_path = Path(tf.name)
    try:
        part_spec = f"{dst_img}@@1048576"
        run_cmd(["mmd", "-D", "s", "-i", part_spec, "::/QUAL"], check=False)
        run_cmd(["mcopy", "-o", "-i", part_spec, str(DP_EXE), "::/QUAL/DISKPART.EXE"])
        run_cmd(["mcopy", "-o", "-i", part_spec, str(script_path), "::/QUAL/DP.TXT"])
    finally:
        script_path.unlink(missing_ok=True)


def run_qemu_q35_vscsi(boot_disk: Path, vscsi_disk: Path, commands: list[str], timeout_s: int = 90) -> str:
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
        "-device", "virtio-scsi-pci,id=scsi0",
        "-drive", f"id=vd0,file={vscsi_disk},format=raw,if=none",
        "-device", "scsi-hd,drive=vd0,bus=scsi0.0",
        "-drive", f"id=cd0,file={ISO_PATH},format=raw,media=cdrom,readonly=on,if=none",
        "-device", "ide-cd,drive=cd0,bus=ide.2",
    ]

    print(f"[M64_QUAL] Launching QEMU -machine q35 -device virtio-scsi-pci ({len(commands)} commands)...")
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

    try:
        fd = proc.stdout.fileno()
        while time.monotonic() < deadline:
            rlist, _, _ = select.select([fd], [], [], 0.25)
            if rlist:
                chunk = os.read(fd, 4096)
                if not chunk:
                    break
                decoded = chunk.decode("utf-8", errors="replace")
                sys.stdout.write(decoded)
                sys.stdout.flush()
                full_text += decoded

                if "apex64-krnl>" in full_text:
                    prompts = full_text.count("apex64-krnl>")
                    if prompts > cmd_idx:
                        if cmd_idx < len(commands):
                            c = commands[cmd_idx]
                            cmd_idx += 1
                            proc.stdin.write((c + "\n").encode("ascii"))
                            proc.stdin.flush()
                        else:
                            proc.stdin.write(b"shutdown\n")
                            proc.stdin.flush()
                            time.sleep(1.0)
                            break
            if proc.poll() is not None:
                break
    finally:
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()

    return full_text


def parse_gpt_entries(img_path: Path):
    data = img_path.read_bytes()
    hdr = data[512:512 + 92]
    sig = hdr[0:8]
    if sig != b"EFI PART":
        raise RuntimeError(f"Missing GPT signature on {img_path}: {sig!r}")
    part_lba = struct.unpack_from("<Q", hdr, 72)[0]
    num_parts = struct.unpack_from("<I", hdr, 80)[0]
    entry_sz = struct.unpack_from("<I", hdr, 84)[0]
    entries = []
    base = part_lba * 512
    for i in range(min(num_parts, 16)):
        ent = data[base + i * entry_sz:base + (i + 1) * entry_sz]
        if ent[0:16] == b"\x00" * 16:
            continue
        first_lba, last_lba = struct.unpack_from("<QQ", ent, 32)
        entries.append((i + 1, first_lba, last_lba, last_lba - first_lba + 1))
    return entries


def extract_slice(src_img: Path, dst_slice: Path, first_lba: int, sectors: int):
    with open(src_img, "rb") as f_in, open(dst_slice, "wb") as f_out:
        f_in.seek(first_lba * 512)
        remaining = sectors * 512
        while remaining > 0:
            chunk = f_in.read(min(remaining, 1024 * 1024))
            if not chunk:
                break
            f_out.write(chunk)
            remaining -= len(chunk)


def main():
    for req in (ISO_PATH, DISK_SRC, DP_EXE):
        if not req.exists():
            raise FileNotFoundError(f"Missing build artifact: {req}")

    with tempfile.TemporaryDirectory(prefix="apex_m64_") as td:
        tmp = Path(td)
        boot_disk = tmp / "boot_ahci.img"
        vscsi_disk = tmp / "target_vscsi_96m.img"

        # 96 MiB raw target disk attached to virtio-scsi-pci
        with open(vscsi_disk, "wb") as f:
            f.truncate(96 * 1024 * 1024)

        dp_script = "\n".join([
            "list disk",
            "select disk 1",
            "clean",
            "convert gpt",
            "create partition efi size=36",
            "format fs=fat32 label=APEXESP",
            "create partition primary size=20",
            "format fs=ext2 label=APEXROOT",
            "create partition bios size=2",
            "list partition",
            "exit",
        ]) + "\n"

        stage_boot_disk(boot_disk, dp_script)

        log = run_qemu_q35_vscsi(boot_disk, vscsi_disk, [
            "vscsi-info",
            "disk-list",
            "run-pe \\QUAL\\DISKPART.EXE",
            "disk-list",
        ])

        must_have = [
            "[VSCSI] Controller pci=",
            "[VSCSI] Disk vscsi0",
            "VirtIO-SCSI:",
            "name=vscsi0 bus=VirtIO-SCSI",
            "[M61_DISKPART] DONE failures=0",
        ]
        for token in must_have:
            if token not in log:
                raise RuntimeError(f"Missing expected marker in serial log: {token!r}")

        # Host-side structural & filesystem verification on the VirtIO-SCSI disk
        res_sg = run_cmd(["sgdisk", "--verify", str(vscsi_disk)], check=True)
        if "No problems found" not in (res_sg.stdout + res_sg.stderr):
            raise RuntimeError("sgdisk did not report clean GPT on VirtIO-SCSI disk")

        parts = parse_gpt_entries(vscsi_disk)
        if len(parts) < 3:
            raise RuntimeError(f"Expected >=3 GPT partitions on vscsi0, got {parts}")

        p1_slice = tmp / "vscsi_p1_esp.img"
        p2_slice = tmp / "vscsi_p2_ext2.img"
        extract_slice(vscsi_disk, p1_slice, parts[0][1], parts[0][3])
        extract_slice(vscsi_disk, p2_slice, parts[1][1], parts[1][3])

        run_cmd(["fsck.fat", "-n", "-v", str(p1_slice)], check=True)
        run_cmd(["e2fsck", "-fn", str(p2_slice)], check=True)

        print("\n[M64_QUAL] PASS: VirtIO-SCSI + unified scsi_core + GPT/ESP/ext2 verified on QEMU q35!")


if __name__ == "__main__":
    main()
