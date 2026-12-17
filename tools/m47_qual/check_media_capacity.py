#!/usr/bin/env python3
"""
M47-1 Disposable Qualification Media Capacity Checker.

Verifies that a staged fixture closure (EXE + transitive DLLs + plugins/assets)
fits inside a target disposable FAT32 qualification disk image (e.g. 128 MiB or
256 MiB) with explicit cluster-rounding, VFAT LFN directory-entry overhead, FAT
metadata, MBR 1 MiB alignment, and required free-space margin, while leaving the
default 16 MiB base disk template untouched.
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

SECTOR_SIZE = 512
MBR_ALIGN_BYTES = 1 * 1024 * 1024  # 1 MiB partition start (LBA 2048)
RESERVED_SECTORS = 32
NUM_FATS = 2
DEFAULT_CLUSTER_BYTES = 4096
DEFAULT_FREE_MARGIN_MIB = 16


def ceil_div(a: int, b: int) -> int:
    return (a + b - 1) // b


def lfn_slots_for_name(name: str) -> int:
    """Number of 32-byte directory slots (LFN entries + 1 short 8.3 entry)."""
    upper = name.upper()
    parts = upper.split(".")
    is_simple_83 = (
        len(parts) <= 2
        and 1 <= len(parts[0]) <= 8
        and (len(parts) == 1 or 1 <= len(parts[1]) <= 3)
        and all(c.isalnum() or c in "_-" for p in parts for c in p)
    )
    if is_simple_83:
        return 1
    return ceil_div(len(name), 13) + 1


def compute_fat32_layout(
    files: list[tuple[str, int]],
    disk_mib: int,
    cluster_bytes: int = DEFAULT_CLUSTER_BYTES,
    free_margin_mib: int = DEFAULT_FREE_MARGIN_MIB,
    base_os_overhead_bytes: int = 8 * 1024 * 1024,
) -> dict:
    disk_bytes = disk_mib * 1024 * 1024
    part_bytes = disk_bytes - MBR_ALIGN_BYTES
    if part_bytes <= 0:
        raise ValueError("disk_mib too small for 1 MiB MBR alignment")

    part_sectors = part_bytes // SECTOR_SIZE
    spc = cluster_bytes // SECTOR_SIZE
    est_clusters = part_sectors // spc
    fat_sectors = ceil_div((est_clusters + 2) * 4, SECTOR_SIZE)
    metadata_bytes = (RESERVED_SECTORS + NUM_FATS * fat_sectors) * SECTOR_SIZE
    usable_data_bytes = part_bytes - metadata_bytes
    usable_clusters = usable_data_bytes // cluster_bytes

    raw_file_bytes = 0
    file_clusters = 0
    dir_slots: dict[str, int] = {"": 2}  # root dir

    for rel_path, size in files:
        norm = rel_path.replace("\\", "/").strip("/")
        segs = [s for s in norm.split("/") if s]
        if not segs:
            continue
        raw_file_bytes += size
        file_clusters += ceil_div(size, cluster_bytes) if size > 0 else 0
        # Register parent directories and leaf slots
        cur = ""
        for d in segs[:-1]:
            parent = cur
            cur = f"{cur}/{d}" if cur else d
            if cur not in dir_slots:
                dir_slots[parent] = dir_slots.get(parent, 2) + lfn_slots_for_name(d)
                dir_slots[cur] = 2  # '.' and '..'
        leaf = segs[-1]
        dir_slots[cur] = dir_slots.get(cur, 2) + lfn_slots_for_name(leaf)

    slots_per_cluster = cluster_bytes // 32
    dir_clusters = sum(ceil_div(slots, slots_per_cluster) for slots in dir_slots.values())
    base_clusters = ceil_div(base_os_overhead_bytes, cluster_bytes)
    margin_clusters = ceil_div(free_margin_mib * 1024 * 1024, cluster_bytes)

    total_required_clusters = base_clusters + file_clusters + dir_clusters + margin_clusters
    free_after_staging_bytes = (usable_clusters - (base_clusters + file_clusters + dir_clusters)) * cluster_bytes
    fits = total_required_clusters <= usable_clusters

    return {
        "disk_mib": disk_mib,
        "cluster_bytes": cluster_bytes,
        "usable_data_bytes": usable_data_bytes,
        "usable_clusters": usable_clusters,
        "file_count": len(files),
        "raw_file_bytes": raw_file_bytes,
        "allocated_file_bytes": file_clusters * cluster_bytes,
        "dir_count": len(dir_slots),
        "dir_overhead_bytes": dir_clusters * cluster_bytes,
        "base_os_overhead_bytes": base_clusters * cluster_bytes,
        "required_margin_bytes": margin_clusters * cluster_bytes,
        "free_after_staging_bytes": free_after_staging_bytes,
        "fits": fits,
    }


def scan_directory(root: Path) -> list[tuple[str, int]]:
    out: list[tuple[str, int]] = []
    for p in sorted(root.rglob("*")):
        if p.is_file():
            out.append((p.relative_to(root).as_posix(), p.stat().st_size))
    return out


def run_self_test() -> int:
    # Simulate a Qt5-scale MinGW-w64 closure (~64 MiB with 33.1 MiB libicudt78.dll)
    qt5_closure = [
        ("M47FIX/app.exe", 256 * 1024),
        ("M47FIX/Qt5Core.dll", 6_500_000),
        ("M47FIX/Qt5Gui.dll", 7_200_000),
        ("M47FIX/Qt5Widgets.dll", 6_800_000),
        ("M47FIX/libicudt78.dll", 34_707_865),  # ~33.1 MiB
        ("M47FIX/libicuin78.dll", 3_400_000),
        ("M47FIX/libicuuc78.dll", 2_200_000),
        ("M47FIX/libstdc++-6.dll", 2_400_000),
        ("M47FIX/libgcc_s_seh-1.dll", 140_000),
        ("M47FIX/libwinpthread-1.dll", 60_000),
        ("M47FIX/platforms/qwindows.dll", 1_800_000),
    ]
    # Must fail on 16 MiB base template
    res16 = compute_fat32_layout(qt5_closure, disk_mib=16)
    assert not res16["fits"], "Qt5 closure must NOT fit in 16 MiB base disk"
    # Must pass on 128 MiB disposable qualification disk with >= 16 MiB free margin
    res128 = compute_fat32_layout(qt5_closure, disk_mib=128, free_margin_mib=16)
    assert res128["fits"], f"Qt5 closure must fit in 128 MiB disk: {res128}"
    assert res128["free_after_staging_bytes"] >= 16 * 1024 * 1024
    # Must pass on 256 MiB disposable qualification disk with generous headroom
    res256 = compute_fat32_layout(qt5_closure, disk_mib=256, free_margin_mib=64)
    assert res256["fits"], f"Qt5 closure must fit in 256 MiB disk: {res256}"

    print(
        f"[M47 MEDIA CAPACITY SELF-TEST] PASS "
        f"(16MiB=reject, 128MiB=fits free={res128['free_after_staging_bytes'] // (1024*1024)}MiB, "
        f"256MiB=fits free={res256['free_after_staging_bytes'] // (1024*1024)}MiB)"
    )
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="M47 disposable FAT32 media capacity gate")
    ap.add_argument("--self-test", action="store_true", help="Run built-in self-test")
    ap.add_argument("--stage-dir", type=Path, help="Directory containing staged fixture closure")
    ap.add_argument("--disk-mib", type=int, default=128, help="Target disposable FAT32 disk size in MiB")
    ap.add_argument("--free-margin-mib", type=int, default=DEFAULT_FREE_MARGIN_MIB)
    ap.add_argument("--json-out", type=Path, help="Optional JSON output report path")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()
    if not args.stage_dir or not args.stage_dir.is_dir():
        print("ERROR: --stage-dir must point to an existing directory (or pass --self-test)", file=sys.stderr)
        return 2

    files = scan_directory(args.stage_dir)
    res = compute_fat32_layout(files, disk_mib=args.disk_mib, free_margin_mib=args.free_margin_mib)
    if args.json_out:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps(res, indent=2) + "\n")
    print(json.dumps(res, indent=2))
    return 0 if res["fits"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
