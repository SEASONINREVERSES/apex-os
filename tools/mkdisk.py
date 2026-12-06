#!/usr/bin/env python3
r"""
Pure-Python MBR + FAT32 disk image generator for Project Monolith: Apex.
Populates:
  \APEX\NATIVE.EXE, SYSTEM.HIV, README.TXT, [CMD.EXE, GUIAPP.EXE]
  \APEX\QT5\QT5CORE.DLL, QT5GUI.DLL, QT5WIDG.DLL, QT5NET.DLL, QWINDOWS.DLL
  \APEX\APPS\SUITE.INF, FONTS.PAK, ICONS.PAK
"""

import struct
import sys
from pathlib import Path

SECTOR_SIZE = 512
TOTAL_SECTORS = 32768      # 16 MiB
PART_START_LBA = 2048      # 1 MiB alignment
PART_SECTORS = TOTAL_SECTORS - PART_START_LBA
SPC = 8                    # 4 KiB clusters
CLUSTER_BYTES = SECTOR_SIZE * SPC
RESERVED_SECTORS = 32
NUM_FATS = 2
FAT_SIZE_SECTORS = 32
DATA_START_REL = RESERVED_SECTORS + (NUM_FATS * FAT_SIZE_SECTORS)


def to_83(filename: str) -> bytes:
    name = filename.upper()
    if "." in name:
        base, ext = name.rsplit(".", 1)
    else:
        base, ext = name, ""
    return (base[:8].ljust(8) + ext[:3].ljust(3)).encode("ascii")


def make_dir_entry(name83: bytes, attr: int, first_cluster: int, file_size: int) -> bytes:
    assert len(name83) == 11
    return struct.pack(
        "<11sBBBHHHHHHHI",
        name83, attr, 0, 0, 0, 0, 0,
        (first_cluster >> 16) & 0xFFFF, 0, 0,
        first_cluster & 0xFFFF, file_size,
    )


def build_disk(native_exe: bytes, system_hiv: bytes, out_path: Path,
               cmd_exe: bytes | None = None, gui_exe: bytes | None = None,
               stage_dir: Path | None = None,
               fonts_pak: bytes | None = None, icons_pak: bytes | None = None,
               extra_files: list[tuple[str, bytes]] | None = None,
               readme_bytes_override: bytes | None = None) -> None:
    img = bytearray(TOTAL_SECTORS * SECTOR_SIZE)

    struct.pack_into("<B3sB3sII", img, 446, 0x80, b"\x00\x00\x00", 0x0C, b"\x00\x00\x00", PART_START_LBA, PART_SECTORS)
    img[510] = 0x55
    img[511] = 0xAA

    part_off = PART_START_LBA * SECTOR_SIZE
    bpb = bytearray(512)
    bpb[0:3] = b"\xEB\x58\x90"
    bpb[3:11] = b"APEXOS  "
    struct.pack_into("<H", bpb, 11, SECTOR_SIZE)
    bpb[13] = SPC
    struct.pack_into("<H", bpb, 14, RESERVED_SECTORS)
    bpb[16] = NUM_FATS
    bpb[21] = 0xF8
    struct.pack_into("<H", bpb, 24, 63)
    struct.pack_into("<H", bpb, 26, 255)
    struct.pack_into("<I", bpb, 28, PART_START_LBA)
    struct.pack_into("<I", bpb, 32, PART_SECTORS)
    struct.pack_into("<I", bpb, 36, FAT_SIZE_SECTORS)
    struct.pack_into("<I", bpb, 44, 2)
    struct.pack_into("<H", bpb, 48, 1)
    struct.pack_into("<H", bpb, 50, 6)
    bpb[64] = 0x80
    bpb[66] = 0x29
    struct.pack_into("<I", bpb, 67, 0x41504558)
    bpb[71:82] = b"APEX_SYSTEM"
    bpb[82:90] = b"FAT32   "
    bpb[510] = 0x55
    bpb[511] = 0xAA
    img[part_off : part_off + 512] = bpb
    # Backup Boot Sector at sector 6 (BPB BackupBootSector=6)
    img[part_off + 6 * SECTOR_SIZE : part_off + 7 * SECTOR_SIZE] = bpb

    fat = [0] * (FAT_SIZE_SECTORS * SECTOR_SIZE // 4)
    fat[0] = 0x0FFFFFF8
    fat[1] = 0x0FFFFFFF
    fat[2] = 0x0FFFFFFF  # Root dir cluster
    fat[3] = 0x0FFFFFFF  # \APEX dir cluster
    next_cluster = 4

    def alloc_cluster() -> int:
        nonlocal next_cluster
        c = next_cluster
        fat[c] = 0x0FFFFFFF
        next_cluster += 1
        return c

    def write_cluster_data(payload: bytes) -> int:
        nonlocal next_cluster
        start_cluster = next_cluster
        needed = max(1, (len(payload) + CLUSTER_BYTES - 1) // CLUSTER_BYTES)
        for i in range(needed):
            c = start_cluster + i
            fat[c] = (c + 1) if (i + 1 < needed) else 0x0FFFFFFF
            chunk = payload[i * CLUSTER_BYTES : (i + 1) * CLUSTER_BYTES]
            off = part_off + (DATA_START_REL + (c - 2) * SPC) * SECTOR_SIZE
            img[off : off + len(chunk)] = chunk
        next_cluster = start_cluster + needed
        return start_cluster

    def cluster_offset(c: int) -> int:
        return part_off + (DATA_START_REL + (c - 2) * SPC) * SECTOR_SIZE

    native_cluster = write_cluster_data(native_exe)
    hive_cluster = write_cluster_data(system_hiv)
    if readme_bytes_override is not None:
        readme_bytes = readme_bytes_override
    else:
        readme_bytes = (
            b"Project Monolith: Apex OS (Phase 16: Qt 5.15 Runtime + FOSS Suite)\r\n"
            b"Preinstalled: \\APEX\\QT5\\ (Qt 5.15 ABI Pack) & \\APEX\\APPS\\ (FOSS Suite).\r\n"
        )
    readme_cluster = write_cluster_data(readme_bytes)

    root_off = cluster_offset(2)
    img[root_off : root_off + 32] = make_dir_entry(b"APEX_SYSTEM", 0x08, 0, 0)
    img[root_off + 32 : root_off + 64] = make_dir_entry(b"APEX       ", 0x10, 3, 0)

    apex_entries = (
        make_dir_entry(b".          ", 0x10, 3, 0)
        + make_dir_entry(b"..         ", 0x10, 0, 0)
        + make_dir_entry(b"NATIVE  EXE", 0x20, native_cluster, len(native_exe))
        + make_dir_entry(b"SYSTEM  HIV", 0x20, hive_cluster, len(system_hiv))
        + make_dir_entry(b"README  TXT", 0x20, readme_cluster, len(readme_bytes))
    )
    if cmd_exe is not None:
        cmd_cluster = write_cluster_data(cmd_exe)
        apex_entries += make_dir_entry(b"CMD     EXE", 0x20, cmd_cluster, len(cmd_exe))
    if gui_exe is not None:
        gui_cluster = write_cluster_data(gui_exe)
        apex_entries += make_dir_entry(b"GUIAPP  EXE", 0x20, gui_cluster, len(gui_exe))
    if extra_files:
        for ename, edata in extra_files:
            ec = write_cluster_data(edata)
            apex_entries += make_dir_entry(to_83(ename), 0x20, ec, len(edata))

    # Optional \APEX\QT5 subdirectory
    if stage_dir and (stage_dir / "qt5").is_dir():
        qt_dir_cluster = alloc_cluster()
        qt_entries = (
            make_dir_entry(b".          ", 0x10, qt_dir_cluster, 0)
            + make_dir_entry(b"..         ", 0x10, 3, 0)
        )
        for p in sorted((stage_dir / "qt5").iterdir()):
            if p.is_file():
                data = p.read_bytes()
                c = write_cluster_data(data)
                qt_entries += make_dir_entry(to_83(p.name), 0x20, c, len(data))
        img[cluster_offset(qt_dir_cluster) : cluster_offset(qt_dir_cluster) + len(qt_entries)] = qt_entries
        apex_entries += make_dir_entry(b"QT5        ", 0x10, qt_dir_cluster, 0)

    # Optional \APEX\APPS subdirectory
    if stage_dir and (stage_dir / "apps").is_dir():
        apps_dir_cluster = alloc_cluster()
        apps_entries = (
            make_dir_entry(b".          ", 0x10, apps_dir_cluster, 0)
            + make_dir_entry(b"..         ", 0x10, 3, 0)
        )
        for p in sorted((stage_dir / "apps").iterdir()):
            if p.is_file():
                data = p.read_bytes()
                c = write_cluster_data(data)
                apps_entries += make_dir_entry(to_83(p.name), 0x20, c, len(data))
        if fonts_pak is not None:
            c = write_cluster_data(fonts_pak)
            apps_entries += make_dir_entry(b"FONTS   PAK", 0x20, c, len(fonts_pak))
        if icons_pak is not None:
            c = write_cluster_data(icons_pak)
            apps_entries += make_dir_entry(b"ICONS   PAK", 0x20, c, len(icons_pak))
        img[cluster_offset(apps_dir_cluster) : cluster_offset(apps_dir_cluster) + len(apps_entries)] = apps_entries
        apex_entries += make_dir_entry(b"APPS       ", 0x10, apps_dir_cluster, 0)

    apex_off = cluster_offset(3)
    img[apex_off : apex_off + len(apex_entries)] = apex_entries

    fat_bytes = struct.pack(f"<{len(fat)}I", *fat)
    fat1_off = part_off + RESERVED_SECTORS * SECTOR_SIZE
    fat2_off = fat1_off + FAT_SIZE_SECTORS * SECTOR_SIZE
    img[fat1_off : fat1_off + len(fat_bytes)] = fat_bytes
    img[fat2_off : fat2_off + len(fat_bytes)] = fat_bytes

    total_data_clusters = (PART_SECTORS - DATA_START_REL) // SPC
    used_clusters = sum(1 for c in range(2, 2 + total_data_clusters) if fat[c] != 0)
    free_clusters = total_data_clusters - used_clusters
    fsinfo = bytearray(512)
    struct.pack_into("<I", fsinfo, 0, 0x41615252)
    struct.pack_into("<I", fsinfo, 484, 0x61417272)
    struct.pack_into("<I", fsinfo, 488, free_clusters)
    struct.pack_into("<I", fsinfo, 492, next_cluster)
    struct.pack_into("<I", fsinfo, 508, 0xAA550000)
    img[part_off + 1 * SECTOR_SIZE : part_off + 2 * SECTOR_SIZE] = fsinfo
    img[part_off + 7 * SECTOR_SIZE : part_off + 8 * SECTOR_SIZE] = fsinfo

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(img)


def main() -> None:
    args = sys.argv[1:]
    stage_dir = None
    fonts_pak = None
    icons_pak = None
    readme_override = None
    extra_files: list[tuple[str, bytes]] = []
    positional = []
    i = 0
    while i < len(args):
        if args[i] == "--stage-dir" and i + 1 < len(args):
            stage_dir = Path(args[i + 1])
            i += 2
        elif args[i] == "--fonts-pak" and i + 1 < len(args):
            fonts_pak = Path(args[i + 1]).read_bytes()
            i += 2
        elif args[i] == "--icons-pak" and i + 1 < len(args):
            icons_pak = Path(args[i + 1]).read_bytes()
            i += 2
        elif args[i] == "--readme-file" and i + 1 < len(args):
            readme_override = Path(args[i + 1]).read_bytes()
            i += 2
        elif args[i] == "--extra" and i + 1 < len(args):
            ename, epath = args[i + 1].split("=", 1)
            extra_files.append((ename, Path(epath).read_bytes()))
            i += 2
        else:
            positional.append(args[i])
            i += 1

    if len(positional) not in (3, 4, 5):
        print("Usage: mkdisk.py <native.exe> <system.hiv> <output.img> [cmd.exe] [guiapp.exe] [--stage-dir DIR] [--fonts-pak FILE] [--icons-pak FILE]", file=sys.stderr)
        sys.exit(1)

    cmd_bytes = Path(positional[3]).read_bytes() if len(positional) >= 4 else None
    gui_bytes = Path(positional[4]).read_bytes() if len(positional) >= 5 else None
    build_disk(
        Path(positional[0]).read_bytes(),
        Path(positional[1]).read_bytes(),
        Path(positional[2]),
        cmd_bytes,
        gui_bytes,
        stage_dir=stage_dir,
        fonts_pak=fonts_pak,
        icons_pak=icons_pak,
        extra_files=extra_files,
        readme_bytes_override=readme_override,
    )


if __name__ == "__main__":
    main()
