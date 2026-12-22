#!/usr/bin/env python3
r"""
Apex OS Milestone 62 Live QEMU Qualification Gate (SATA / AHCI on -machine q35)
Verifies:
  1. ICH9 AHCI controller detection & initialization on QEMU -machine q35
     with zero legacy PIIX3 IDE hardware.
  2. AHCI DMA IDENTIFY, READ DMA EXT, WRITE DMA EXT, and FLUSH CACHE EXT
     registering ahci0 (boot/working disk) and ahci1 (64 MiB target disk)
     into apex_blk (bus=AHCI).
  3. Root FAT32 mount (\Device\Harddisk0\Partition1) directly off ahci0.
  4. Ring 3 DISKPART.EXE partitioning & formatting ahci1 (GPT + ESP FAT32 +
     ext2 Root + BIOS Boot) verified on host via sgdisk --verify,
     fsck.fat -n -v, and e2fsck -fn.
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
    print(f"[M62_QUAL] $ {' '.join(str(c) for c in cmd)}")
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


def run_qemu_q35(boot_disk: Path, target_disk: Path, commands: list[str], timeout_s: int = 90) -> str:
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
        "-drive", f"id=ahci1,file={target_disk},format=raw,if=none",
        "-device", "ide-hd,drive=ahci1,bus=ide.1",
        "-drive", f"id=cd0,file={ISO_PATH},format=raw,media=cdrom,readonly=on,if=none",
        "-device", "ide-cd,drive=cd0,bus=ide.2",
    ]

    print(f"[M62_QUAL] Launching QEMU -machine q35 ({len(commands)} commands)...")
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


def verify_gpt_and_filesystems(disk_path: Path, tmp_dir: Path):
    res = run_cmd(["sgdisk", "--verify", str(disk_path)], check=True)
    assert "No problems found" in res.stdout, "sgdisk --verify reported issues"

    data = disk_path.read_bytes()
    assert data[512:520] == b"EFI PART", "Missing GPT EFI PART header"
    part_lba = struct.unpack_from("<Q", data, 512 + 72)[0]
    parts = []
    for i in range(3):
        off = part_lba * 512 + i * 128
        first_lba, last_lba = struct.unpack_from("<QQ", data, off + 32)
        cnt = last_lba - first_lba + 1
        print(f"[M62_QUAL] GPT Part {i+1}: first_lba={first_lba} last_lba={last_lba} sectors={cnt}")
        assert first_lba > 0 and cnt > 0, f"Invalid GPT entry {i+1}"
        parts.append((first_lba, cnt))

    esp_img = tmp_dir / "ahci_esp.img"
    extract_slice(disk_path, parts[0][0], parts[0][1], esp_img)
    run_cmd(["fsck.fat", "-n", "-v", str(esp_img)], check=True)

    ext2_img = tmp_dir / "ahci_ext2.img"
    extract_slice(disk_path, parts[1][0], parts[1][1], ext2_img)
    run_cmd(["e2fsck", "-fn", str(ext2_img)], check=True)


def main() -> int:
    for p in (ISO_PATH, DISK_SRC, DP_EXE):
        if not p.exists():
            print(f"[M62_QUAL] ERROR: missing build artifact {p}", file=sys.stderr)
            return 1

    with tempfile.TemporaryDirectory(prefix="apex_m62_") as td:
        tmp = Path(td)
        boot_disk = tmp / "boot_ahci0.img"
        target_disk = tmp / "target_ahci1.img"
        with open(target_disk, "wb") as f:
            f.truncate(96 * 1024 * 1024)

        dp_script = "\n".join([
            "LIST DISK",
            "SELECT DISK 1",
            "CLEAN",
            "CONVERT GPT",
            "CREATE PARTITION EFI SIZE=36",
            "FORMAT FS=FAT32 LABEL=AHCIESP",
            "CREATE PARTITION PRIMARY SIZE=20 TYPE=EXT2",
            "FORMAT FS=EXT2 LABEL=AHCIROOT",
            "CREATE PARTITION BIOS SIZE=2",
            "LIST PARTITION",
            "LIST VOLUME",
            "EXIT",
        ]) + "\n"
        stage_boot_disk(boot_disk, dp_script)

        log = run_qemu_q35(
            boot_disk=boot_disk,
            target_disk=target_disk,
            commands=[
                "ahci-info",
                "disk-list",
                "run-pe \\QUAL\\DISKPART.EXE",
                "part-list 1",
                "vol-list",
            ],
        )

        assert "[AHCI] Controller pci=" in log, "AHCI controller not detected on Q35"
        assert "dev=ahci0" in log, "ahci0 not registered"
        assert "dev=ahci1" in log, "ahci1 not registered"
        assert "[FAT32] Mounted" in log, "Root FAT32 not mounted off AHCI disk 0"
        assert "bus=AHCI" in log, "apex_blk did not report bus=AHCI"
        assert "[M61_DISKPART] DONE failures=0" in log, "DISKPART script failed on AHCI disk"
        assert "[APEX_PART] disk=1 scheme=GPT count=3" in log, "GPT partitions not persisted on ahci1"

        verify_gpt_and_filesystems(target_disk, tmp)

    print("[M62_QUAL] PASS: Q35 ICH9 AHCI + FAT32 boot mount + GPT/ESP/ext2 verified.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
