#!/usr/bin/env python3
"""
Apex OS Milestone 61 Live QEMU Qualification Gate
Verifies:
  1. Unified apex_blk / apex_vol registration across ATA PIO (ata0, ata1),
     ATAPI CD-ROM (atapi0), and USB xHCI Mass Storage (usb0).
  2. Ring 3 DISKPART.EXE (SSDT Table 2 syscalls 0x2030..0x2039) creating:
     - Boot 1: Clean MBR + Active Primary FAT32 partition -> verified on host
       via fsck.fat -n -v (exit code 0).
     - Boot 2: Clean UEFI GPT + EFI System Partition (FAT32) + ext2 Root
       partition + BIOS Boot Partition -> verified on host via:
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
    print(f"[M61_QUAL] $ {' '.join(str(c) for c in cmd)}")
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


def run_qemu_session(boot_disk: Path, target_disk: Path, cd_iso: Path | None, usb_img: Path | None,
                     commands: list[str], timeout_s: int = 90) -> str:
    qemu_cmd = [
        "qemu-system-x86_64",
        "-m", "256M",
        "-display", "none",
        "-serial", "stdio",
        "-monitor", "none",
        "-no-reboot",
        "-cdrom", str(ISO_PATH),
        "-boot", "d",
        "-drive", f"file={boot_disk},format=raw,if=ide,index=0",
        "-drive", f"file={target_disk},format=raw,if=ide,index=1",
    ]
    if usb_img is not None:
        qemu_cmd += [
            "-device", "qemu-xhci,id=xhci",
            "-drive", f"id=usbdisk,file={usb_img},format=raw,if=none",
            "-device", "usb-storage,bus=xhci.0,drive=usbdisk",
        ]

    print(f"[M61_QUAL] Launching QEMU ({len(commands)} commands)...")
    proc = subprocess.Popen(
        qemu_cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        bufsize=0,
    )

    log_chunks: list[bytes] = []
    full_text = ""
    prompt_seen = False
    cmd_idx = 0
    waiting_for_prompt = True
    deadline = time.monotonic() + timeout_s

    try:
        fd = proc.stdout.fileno()
        while time.monotonic() < deadline:
            rlist, _, _ = select.select([fd], [], [], 0.25)
            if rlist:
                chunk = os.read(fd, 4096)
                if not chunk:
                    break
                log_chunks.append(chunk)
                decoded = chunk.decode("utf-8", errors="replace")
                sys.stdout.write(decoded)
                sys.stdout.flush()
                full_text += decoded

                if "apex64-krnl>" in full_text:
                    if not prompt_seen:
                        prompt_seen = True
                    # Count prompts seen
                    prompts = full_text.count("apex64-krnl>")
                    if waiting_for_prompt and prompts > cmd_idx:
                        if cmd_idx < len(commands):
                            c = commands[cmd_idx]
                            cmd_idx += 1
                            proc.stdin.write((c + "\r\n").encode("ascii"))
                            proc.stdin.flush()
                        else:
                            # All commands completed
                            proc.stdin.write(b"shutdown\r\n")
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


def extract_slice(disk_path: Path, start_lba: int, sector_count: int, out_path: Path):
    with open(disk_path, "rb") as src, open(out_path, "wb") as dst:
        src.seek(start_lba * 512)
        remaining = sector_count * 512
        while remaining > 0:
            buf = src.read(min(remaining, 1024 * 1024))
            if not buf:
                break
            dst.write(buf)
            remaining -= len(buf)


def verify_mbr_and_fat32(disk_path: Path, tmp_dir: Path):
    data = disk_path.read_bytes()
    assert data[510] == 0x55 and data[511] == 0xAA, "Missing MBR 0x55AA signature"
    status, ptype, start_lba, sec_cnt = struct.unpack_from("<B3xB3xII", data, 446)
    print(f"[M61_QUAL] MBR Part 1: status=0x{status:02X} type=0x{ptype:02X} start={start_lba} sectors={sec_cnt}")
    assert status == 0x80, f"Expected active flag 0x80, got 0x{status:02X}"
    assert ptype == 0x0C, f"Expected FAT32 LBA type 0x0C, got 0x{ptype:02X}"
    assert start_lba == 2048, f"Expected 1 MiB alignment (LBA 2048), got {start_lba}"
    assert sec_cnt == 40 * 2048, f"Expected 40 MiB ({40*2048} sectors), got {sec_cnt}"

    part_img = tmp_dir / "mbr_p1_fat32.img"
    extract_slice(disk_path, start_lba, sec_cnt, part_img)
    run_cmd(["fsck.fat", "-n", "-v", str(part_img)])
    print("[M61_QUAL] PASS: MBR + fsck.fat -n -v clean!")


def verify_gpt_esp_and_ext2(disk_path: Path, tmp_dir: Path):
    # 1. Host sgdisk --verify (strict UEFI GPT CRC32 + primary/backup consistency)
    res = run_cmd(["sgdisk", "--verify", str(disk_path)])
    assert "No problems found" in res.stdout, f"sgdisk --verify did not report clean GPT:\n{res.stdout}"
    run_cmd(["sgdisk", "--print", str(disk_path)])

    # 2. Parse GPT entries directly to extract Partition 1 (ESP FAT32) and Partition 2 (ext2)
    with open(disk_path, "rb") as f:
        f.seek(2 * 512)
        arr = f.read(128 * 128)

    p1_first, p1_last = struct.unpack_from("<QQ", arr, 0 * 128 + 32)
    p2_first, p2_last = struct.unpack_from("<QQ", arr, 1 * 128 + 32)
    p3_first, p3_last = struct.unpack_from("<QQ", arr, 2 * 128 + 32)
    print(f"[M61_QUAL] GPT P1 (ESP): {p1_first}..{p1_last} ({p1_last - p1_first + 1} secs)")
    print(f"[M61_QUAL] GPT P2 (ext2): {p2_first}..{p2_last} ({p2_last - p2_first + 1} secs)")
    print(f"[M61_QUAL] GPT P3 (BIOS): {p3_first}..{p3_last} ({p3_last - p3_first + 1} secs)")
    assert p1_first == 2048 and p1_last > p1_first
    assert p2_first > p1_last and p2_last > p2_first
    assert p3_first > p2_last and p3_last > p3_first

    esp_img = tmp_dir / "gpt_p1_esp.img"
    extract_slice(disk_path, p1_first, p1_last - p1_first + 1, esp_img)
    run_cmd(["fsck.fat", "-n", "-v", str(esp_img)])

    ext2_img = tmp_dir / "gpt_p2_ext2.img"
    extract_slice(disk_path, p2_first, p2_last - p2_first + 1, ext2_img)
    run_cmd(["e2fsck", "-fn", str(ext2_img)])
    print("[M61_QUAL] PASS: GPT sgdisk --verify + ESP fsck.fat -n -v + ext2 e2fsck -fn ALL CLEAN!")


def main():
    for req in (ISO_PATH, DISK_SRC, DP_EXE):
        if not req.is_file():
            raise FileNotFoundError(f"Missing build artifact: {req}")

    with tempfile.TemporaryDirectory(prefix="apex_m61_qual_") as td:
        tmp = Path(td)

        # Create blank 8 MiB USB stick image for apex_blk bus enumeration
        usb_img = tmp / "usb0.img"
        with open(usb_img, "wb") as f:
            f.truncate(8 * 1024 * 1024)

        # ---- BOOT 1: Unified apex_blk check + MBR + FAT32 ----
        boot1_disk = tmp / "boot1.img"
        mbr_disk   = tmp / "m61_mbr.img"
        with open(mbr_disk, "wb") as f:
            f.truncate(64 * 1024 * 1024)

        mbr_script = "\n".join([
            "LIST DISK",
            "SELECT DISK 1",
            "CLEAN",
            "CONVERT MBR",
            "CREATE PARTITION PRIMARY SIZE=40",
            "ACTIVE",
            "FORMAT FS=FAT32 LABEL=APEXMBR",
            "LIST PARTITION",
            "LIST VOLUME",
            "EXIT",
        ]) + "\n"
        stage_boot_disk(boot1_disk, mbr_script)

        log1 = run_qemu_session(
            boot1_disk, mbr_disk, None, usb_img,
            ["disk-list", "run-pe \\QUAL\\DISKPART.EXE", "part-list 1", "vol-list"],
            timeout_s=120,
        )
        for marker in [
            "name=ata0 bus=ATA-PIO",
            "name=ata1 bus=ATA-PIO",
            "name=atapi0 bus=ATAPI",
            "name=usb0 bus=USB-MSC",
            "[M61_DISKPART] CONVERT MBR OK",
            "[M61_DISKPART] CREATE PARTITION idx=1",
            "[M61_DISKPART] ACTIVE part=1 OK",
            "[M61_DISKPART] FORMAT part=1 fs=FAT32 OK",
            "[M61_DISKPART] DONE failures=0",
            "[APEX_PART] disk=1 scheme=MBR count=1",
        ]:
            assert marker in log1, f"Boot 1 missing expected marker: {marker}"

        verify_mbr_and_fat32(mbr_disk, tmp)

        # ---- BOOT 2: UEFI GPT + ESP (FAT32) + ext2 + BIOS Boot ----
        boot2_disk = tmp / "boot2.img"
        gpt_disk   = tmp / "m61_gpt.img"
        with open(gpt_disk, "wb") as f:
            f.truncate(96 * 1024 * 1024)

        gpt_script = "\n".join([
            "SELECT DISK 1",
            "CLEAN",
            "CONVERT GPT",
            "CREATE PARTITION EFI SIZE=36",
            "FORMAT FS=FAT32 LABEL=APEXESP",
            "CREATE PARTITION PRIMARY SIZE=20 TYPE=EXT2",
            "FORMAT FS=EXT2 LABEL=APEXROOT",
            "CREATE PARTITION BIOS SIZE=2",
            "LIST PARTITION",
            "LIST VOLUME",
            "EXIT",
        ]) + "\n"
        stage_boot_disk(boot2_disk, gpt_script)

        log2 = run_qemu_session(
            boot2_disk, gpt_disk, None, None,
            ["run-pe \\QUAL\\DISKPART.EXE", "part-list 1", "vol-list"],
            timeout_s=120,
        )
        for marker in [
            "[M61_DISKPART] CONVERT GPT OK",
            "[M61_DISKPART] FORMAT part=1 fs=FAT32 OK",
            "[M61_DISKPART] FORMAT part=2 fs=EXT2 OK",
            "[M61_DISKPART] CREATE PARTITION idx=3 kind=4 size_mib=2 OK",
            "[M61_DISKPART] DONE failures=0",
            "[APEX_PART] disk=1 scheme=GPT count=3",
        ]:
            assert marker in log2, f"Boot 2 missing expected marker: {marker}"

        verify_gpt_esp_and_ext2(gpt_disk, tmp)

    print("[M61_QUAL] ALL M61 UNIFIED BLOCK, MBR/GPT, DISKPART & FSCK CHECKS PASSED!")


if __name__ == "__main__":
    main()
