#!/usr/bin/env python3
r"""
Apex OS Milestone 64 Part 2: UEFI OVMF GPT/ESP ISO-Detached Install-and-Boot
Qualification Gate (AHCI & NVMe on QEMU -machine q35).

End-to-end verification on BOTH SATA/AHCI (ich9-ahci) and NVMe (-device nvme):
  1. Boot Apex OS live from diagnostic ISO on QEMU -machine q35 with a blank
     96 MiB target disk (AHCI in pass 1, NVMe in pass 2).
  2. Run Ring 3 DISKPART.EXE inside Apex OS to clean, convert to GPT, create
     and format:
       - Partition 1: 36 MiB EFI System Partition (FAT32, label APEXESP)
       - Partition 2: 20 MiB Linux/Apex Root (ext2, label APEXROOT)
       - Partition 3:  2 MiB BIOS Boot Partition
  3. Verify structural & filesystem integrity on host via sgdisk, fsck.fat,
     and e2fsck.
  4. Stage standalone GRUB x86_64-efi (\EFI\BOOT\BOOTX64.EFI), grub.cfg, and
     \boot\apex_krnl64.elf directly onto the Apex-OS-formatted FAT32 ESP
     without reformatting.
  5. Detach the ISO completely and cold-boot the installed GPT disk under
     64-bit UEFI OVMF on QEMU -machine q35 (zero CD-ROM attached).
  6. Assert Multiboot2 + UEFI GOP framebuffer + ACPI MCFG + native AHCI/NVMe
     disk & GPT volume discovery at the interactive apex64-krnl> prompt.
"""

import os
import re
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
KRNL_ELF  = BUILD_DIR / "apex_krnl64.elf"


def run_cmd(cmd, check=True, capture=True):
    print(f"[M64_UEFI] $ {' '.join(str(c) for c in cmd)}")
    res = subprocess.run(cmd, capture_output=capture, text=True)
    if capture:
        if res.stdout:
            print(res.stdout.rstrip())
        if res.stderr:
            print(res.stderr.rstrip(), file=sys.stderr)
    if check and res.returncode != 0:
        raise RuntimeError(f"Command failed (rc={res.returncode}): {cmd}")
    return res


def find_ovmf():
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
    raise RuntimeError("OVMF firmware not found on host")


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


def run_qemu_serial(qemu_cmd: list[str], commands: list[str], timeout_s: int = 90) -> str:
    print(f"[M64_UEFI] Launching QEMU ({len(commands)} commands)...")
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
    if hdr[0:8] != b"EFI PART":
        raise RuntimeError(f"Missing GPT signature on {img_path}")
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
        rem = sectors * 512
        while rem > 0:
            chunk = f_in.read(min(rem, 1024 * 1024))
            if not chunk:
                break
            f_out.write(chunk)
            rem -= len(chunk)


def build_grub_efi(tmp: Path) -> tuple[Path, Path]:
    grub_cfg = tmp / "grub.cfg"
    grub_cfg.write_text(
        'set timeout=0\n'
        'set default=0\n'
        'insmod all_video\n'
        'insmod efi_gop\n'
        'menuentry "Apex OS Installed UEFI GPT" {\n'
        '    set gfxpayload=800x600x32\n'
        '    multiboot2 /boot/apex_krnl64.elf apex_mode=diag\n'
        '    boot\n'
        '}\n',
        encoding="utf-8",
    )
    bootx64 = tmp / "BOOTX64.EFI"
    # Embed config lookup inside standalone EFI binary so OVMF cold-boots directly
    embed_cfg = tmp / "embed.cfg"
    embed_cfg.write_text(
        'search --no-floppy --set=root --file /boot/apex_krnl64.elf\n'
        'configfile ($root)/boot/grub/grub.cfg\n',
        encoding="utf-8",
    )
    run_cmd([
        "grub-mkstandalone",
        "-O", "x86_64-efi",
        "-o", str(bootx64),
        "--modules=part_gpt fat ext2 multiboot2 all_video efi_gop efi_uga normal search search_fs_file configfile",
        f"boot/grub/grub.cfg={embed_cfg}",
    ])
    return bootx64, grub_cfg


def qualify_bus(bus: str, bootx64: Path, grub_cfg: Path, ovmf_info, tmp: Path):
    print(f"\n========== [M64_UEFI] Qualifying ISO-detached UEFI GPT boot on {bus.upper()} ==========")
    boot_disk = tmp / f"live_boot_{bus}.img"
    target_disk = tmp / f"installed_gpt_{bus}.img"

    with open(target_disk, "wb") as f:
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

    # Pass 1: Live boot from ISO to partition & format target_disk inside Apex OS
    live_cmd = [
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
    ]
    if bus == "ahci":
        live_cmd += [
            "-drive", f"id=tgt0,file={target_disk},format=raw,if=none",
            "-device", "ide-hd,drive=tgt0,bus=ide.1",
        ]
    elif bus == "nvme":
        live_cmd += [
            "-drive", f"id=tgt0,file={target_disk},format=raw,if=none",
            "-device", "nvme,serial=APEXUEFI0,drive=tgt0",
        ]
    else:
        raise ValueError(bus)

    live_cmd += [
        "-drive", f"id=cd0,file={ISO_PATH},format=raw,media=cdrom,readonly=on,if=none",
        "-device", "ide-cd,drive=cd0,bus=ide.2",
    ]

    log1 = run_qemu_serial(live_cmd, [
        "disk-list",
        "run-pe \\QUAL\\DISKPART.EXE",
    ])
    if "[M61_DISKPART] DONE failures=0" not in log1:
        raise RuntimeError(f"[{bus}] DISKPART.EXE failed during GPT install")

    # Verify Apex-created GPT & filesystems on host
    res_sg = run_cmd(["sgdisk", "--verify", str(target_disk)])
    if "No problems found" not in (res_sg.stdout + res_sg.stderr):
        raise RuntimeError(f"[{bus}] sgdisk reported GPT errors")

    parts = parse_gpt_entries(target_disk)
    if len(parts) < 3:
        raise RuntimeError(f"[{bus}] Expected >=3 GPT partitions, got {parts}")

    esp_lba, esp_secs = parts[0][1], parts[0][3]
    root_lba, root_secs = parts[1][1], parts[1][3]

    p2_slice = tmp / f"{bus}_p2_ext2.img"
    extract_slice(target_disk, p2_slice, root_lba, root_secs)
    run_cmd(["e2fsck", "-fn", str(p2_slice)])

    # Stage GRUB x86_64-efi + grub.cfg + apex_krnl64.elf directly onto Apex's FAT32 ESP
    esp_spec = f"{target_disk}@@{esp_lba * 512}"
    run_cmd(["mmd", "-i", esp_spec, "::/EFI"])
    run_cmd(["mmd", "-i", esp_spec, "::/EFI/BOOT"])
    run_cmd(["mmd", "-i", esp_spec, "::/boot"])
    run_cmd(["mmd", "-i", esp_spec, "::/boot/grub"])
    run_cmd(["mcopy", "-o", "-i", esp_spec, str(bootx64), "::/EFI/BOOT/BOOTX64.EFI"])
    run_cmd(["mcopy", "-o", "-i", esp_spec, str(grub_cfg), "::/boot/grub/grub.cfg"])
    run_cmd(["mcopy", "-o", "-i", esp_spec, str(KRNL_ELF), "::/boot/apex_krnl64.elf"])

    p1_slice = tmp / f"{bus}_p1_esp.img"
    extract_slice(target_disk, p1_slice, esp_lba, esp_secs)
    run_cmd(["fsck.fat", "-n", "-v", str(p1_slice)])

    # Pass 2: ISO-DETACHED cold boot under 64-bit UEFI OVMF (ZERO ISO / CD-ROM!)
    ovmf_mode, ovmf_code, ovmf_vars = ovmf_info
    boot_cmd = [
        "qemu-system-x86_64",
        "-machine", "q35",
        "-m", "256M",
        "-vga", "std",
        "-display", "none",
        "-serial", "stdio",
        "-monitor", "none",
        "-no-reboot",
    ]
    if ovmf_mode == "pflash":
        vars_copy = tmp / f"OVMF_VARS_{bus}.fd"
        shutil.copyfile(ovmf_vars, vars_copy)
        boot_cmd += [
            "-drive", f"if=pflash,format=raw,readonly=on,file={ovmf_code}",
            "-drive", f"if=pflash,format=raw,file={vars_copy}",
        ]
    else:
        boot_cmd += ["-bios", ovmf_code]

    if bus == "ahci":
        boot_cmd += [
            "-drive", f"id=disk0,file={target_disk},format=raw,if=none",
            "-device", "ide-hd,drive=disk0,bus=ide.0",
        ]
    else:
        boot_cmd += [
            "-drive", f"id=disk0,file={target_disk},format=raw,if=none",
            "-device", "nvme,serial=APEXUEFI0,drive=disk0",
        ]

    log2 = run_qemu_serial(boot_cmd, [
        "boot-info",
        "mcfg-info",
        "disk-list",
        "vol-list",
    ], timeout_s=90)

    required_patterns = [
        (r"\[VIDEO64\]\s+backend=uefi-gop\s+mode=\d+x\d+x32", "UEFI GOP framebuffer"),
        (r"\[BOOT_INFO\]\s+protocol=multiboot2\s+firmware=uefi\s+fb=gop\b", "Multiboot2 UEFI boot-info"),
        (r"\[PCIE\]\s+MCFG\s+segments=1", "ACPI MCFG / PCIe ECAM"),
        (r"scheme=GPT", "GPT partition table detected after reboot"),
    ]
    if bus == "ahci":
        required_patterns.append((r"name=ahci0\s+bus=AHCI", "AHCI disk detected after reboot"))
    else:
        required_patterns.append((r"name=nvme0\s+bus=NVMe", "NVMe disk detected after reboot"))

    for pat, desc in required_patterns:
        if not re.search(pat, log2):
            raise RuntimeError(f"[{bus}] ISO-detached UEFI boot missing {desc} (pattern={pat!r})")

    print(f"[M64_UEFI] PASS: ISO-detached UEFI OVMF GPT/ESP cold boot verified on {bus.upper()}!")


def main():
    for req in (ISO_PATH, DISK_SRC, DP_EXE, KRNL_ELF):
        if not req.exists():
            raise FileNotFoundError(f"Missing build artifact: {req}")

    ovmf_info = find_ovmf()
    with tempfile.TemporaryDirectory(prefix="apex_m64_uefi_") as td:
        tmp = Path(td)
        bootx64, grub_cfg = build_grub_efi(tmp)
        qualify_bus("ahci", bootx64, grub_cfg, ovmf_info, tmp)
        qualify_bus("nvme", bootx64, grub_cfg, ovmf_info, tmp)

    print("\n[M64_UEFI] ALL PASS: ISO-detached UEFI OVMF GPT/ESP boot verified on BOTH AHCI and NVMe!")


if __name__ == "__main__":
    main()
