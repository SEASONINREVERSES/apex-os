#!/usr/bin/env python3
r"""
M47 — Live QEMU PE64 Loader, VMM & Storage Qualification Harness (`M47-T01`..`M47-T06`).

Builds a disposable 128 MiB MBR+FAT32 qualification disk image from the immutable
16 MiB base disk template (verifying pre/post SHA-256 invariance), stages all
non-Qt stock MinGW-w64 M47 LFN fixtures under ::/QUAL/ (including a 34 MiB DLL
and a decoy ::/QUAL/KERNEL32.DLL for anti-shadowing), checks capacity and
fsck.fat -n, boots Apex OS in QEMU diag mode, and runs warm-up + 2 steady-state
cycles of `run-pe \QUAL\M47QUAL.EXE` asserting:
  - M47-T01: VFAT LFN lookup + case-insensitive match + anti-shadowing
  - M47-T02: >= 34 MiB page-backed streaming PE64 DLL load (cycle_pool_peak < 2 MiB)
  - M47-T03: Genuine base-conflict .reloc (DIR64) rebase + RELOCS_STRIPPED refusal
  - M47-T04: PE32+ IMAGE_DIRECTORY_ENTRY_TLS (dir 9) + static TLS callback + DllMain
  - M47-T05: Cross-DLL .pdata / RtlLookupFunctionEntry / RtlVirtualUnwind
  - M47-T06: Partial-load DllMain FALSE rollback + missing DLL refusal with 0 leaks
  - WO 6 [QUAL64_STATS] 0-leak invariants across steady cycles
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import queue
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
TOOLS_DIR = SCRIPT_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))
if str(TOOLS_DIR / "m45_wo6") not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR / "m45_wo6"))

import run_wo6_lifecycle as wo6  # noqa: E402

PART_OFFSET_SECTORS = 2048
PART_OFFSET_BYTES = PART_OFFSET_SECTORS * 512
QUAL_DISK_MIB = 128
QUAL_DISK_BYTES = QUAL_DISK_MIB * 1024 * 1024
POOL64_LIMIT_BYTES = 2 * 1024 * 1024


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def run_cmd(cmd: list[str]) -> subprocess.CompletedProcess:
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed (rc={proc.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}"
        )
    return proc


def build_disposable_128mib_disk(
    base_disk_template: Path,
    m47_fixtures_dir: Path,
    out_disk: Path,
) -> dict:
    """Create a fresh 128 MiB MBR+FAT32 disk, copy base OS files, and stage ::/QUAL/."""
    total_sectors = QUAL_DISK_BYTES // 512
    part_sectors = total_sectors - PART_OFFSET_SECTORS
    part_bytes = part_sectors * 512

    mkfs_fat = shutil.which("mkfs.fat") or "/usr/sbin/mkfs.fat"
    fsck_fat = shutil.which("fsck.fat") or "/usr/sbin/fsck.fat"

    with tempfile.TemporaryDirectory(prefix="apex_m47_disk_") as td:
        td_path = Path(td)
        part_img = td_path / "part1.img"
        with part_img.open("wb") as f:
            f.truncate(part_bytes)
        run_cmd([mkfs_fat, "-F", "32", "-n", "APEXM47", str(part_img)])

        # Write MBR + FAT32 partition into out_disk
        mbr = bytearray(512)
        # Partition entry 1 at 0x1BE: boot=0x80, type=0x0C (FAT32 LBA), LBA start, sector count
        struct.pack_into(
            "<BBBBBBBBII",
            mbr,
            0x1BE,
            0x80, 0x20, 0x21, 0x00,
            0x0C, 0xFE, 0xFF, 0xFF,
            PART_OFFSET_SECTORS,
            part_sectors,
        )
        mbr[510] = 0x55
        mbr[511] = 0xAA

        with out_disk.open("wb") as dst:
            dst.write(mbr)
            dst.seek(PART_OFFSET_BYTES)
            with part_img.open("rb") as src:
                shutil.copyfileobj(src, dst, 1024 * 1024)

        # Extract all files from base 16 MiB template and copy them into the 128 MiB disk
        extract_dir = td_path / "base_tree"
        extract_dir.mkdir(parents=True, exist_ok=True)
        run_cmd([
            "mcopy", "-s", "-o",
            "-i", f"{base_disk_template}@@{PART_OFFSET_BYTES}",
            "::/", str(extract_dir),
        ])
        for entry in sorted(extract_dir.iterdir()):
            run_cmd([
                "mcopy", "-s", "-o",
                "-i", f"{out_disk}@@{PART_OFFSET_BYTES}",
                str(entry), "::/",
            ])

        # Create ::/QUAL and stage all M47 fixtures (preserving exact LFN names)
        subprocess.run(
            ["mmd", "-i", f"{out_disk}@@{PART_OFFSET_BYTES}", "::/QUAL"],
            capture_output=True, text=True,
        )
        staged_files: list[str] = []
        for fpath in sorted(m47_fixtures_dir.iterdir()):
            if fpath.is_file() and fpath.suffix.lower() in (".exe", ".dll"):
                run_cmd([
                    "mcopy", "-o",
                    "-i", f"{out_disk}@@{PART_OFFSET_BYTES}",
                    str(fpath), f"::/QUAL/{fpath.name}",
                ])
                staged_files.append(fpath.name)

        # Stage a decoy ::/QUAL/KERNEL32.DLL (non-PE bytes) to prove anti-shadowing
        decoy = td_path / "KERNEL32.DLL"
        decoy.write_bytes(b"DECOY_KERNEL32_MUST_NOT_SHADOW_APEX_CORE_DLL\x00" * 16)
        run_cmd([
            "mcopy", "-o",
            "-i", f"{out_disk}@@{PART_OFFSET_BYTES}",
            str(decoy), "::/QUAL/KERNEL32.DLL",
        ])

        # Verify FAT32 integrity with rootless fsck.fat -n
        check_part = td_path / "check_part.img"
        with out_disk.open("rb") as src, check_part.open("wb") as dst:
            src.seek(PART_OFFSET_BYTES)
            shutil.copyfileobj(src, dst, 1024 * 1024)
        fsck_res = run_cmd([fsck_fat, "-n", str(check_part)])
        fsck_line = [ln.strip() for ln in fsck_res.stdout.splitlines() if "files," in ln]

    return {
        "disk_mib": QUAL_DISK_MIB,
        "staged_count": len(staged_files),
        "staged_files": staged_files,
        "decoy_staged": "KERNEL32.DLL",
        "fsck_fat": fsck_line[-1] if fsck_line else "clean",
    }


class SerialQemuSession:
    def __init__(self, qemu_bin: str, iso_path: Path, disk_img: Path, log_path: Path):
        self.qemu_bin = qemu_bin
        self.iso_path = iso_path
        self.disk_img = disk_img
        self.log_path = log_path
        self.proc: subprocess.Popen | None = None
        self.rx_q: queue.Queue = queue.Queue()
        self.log_chunks: list[str] = []
        self.log_f = None

    def start(self) -> None:
        self.log_f = open(self.log_path, "w", encoding="utf-8", errors="replace")
        cmd = [
            self.qemu_bin,
            "-m", "256M",
            "-display", "none",
            "-vga", "std",
            "-cdrom", str(self.iso_path),
            "-boot", "d",
            "-drive", f"file={self.disk_img},format=raw,if=ide,index=0,media=disk",
            "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
            "-serial", "stdio",
            "-no-reboot",
        ]
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )
        t = threading.Thread(target=self._reader, daemon=True)
        t.start()

    def _reader(self) -> None:
        assert self.proc and self.proc.stdout
        while True:
            chunk = self.proc.stdout.read(256)
            if not chunk:
                break
            text = chunk.decode("utf-8", errors="replace")
            self.log_chunks.append(text)
            if self.log_f:
                self.log_f.write(text)
                self.log_f.flush()
            self.rx_q.put(text)

    def full_log(self) -> str:
        return "".join(self.log_chunks)

    def wait_for(self, needle: str, timeout: float = 90.0, start_offset: int = 0) -> str:
        buf = self.full_log()
        if needle in buf[start_offset:]:
            return buf
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                _ = self.rx_q.get(timeout=0.2)
            except queue.Empty:
                if self.proc and self.proc.poll() is not None:
                    break
            buf = self.full_log()
            if needle in buf[start_offset:]:
                return buf
        raise RuntimeError(f"Timed out waiting for {needle!r}. Tail:\n{buf[-2000:]}")

    def send_raw(self, data: str) -> None:
        assert self.proc and self.proc.stdin
        self.proc.stdin.write(data.encode("ascii"))
        self.proc.stdin.flush()

    def send_line(self, line: str) -> None:
        self.send_raw(line + "\n")

    def wait_exit(self, timeout: float = 15.0) -> int:
        assert self.proc
        rc = self.proc.wait(timeout=timeout)
        if self.log_f:
            self.log_f.close()
            self.log_f = None
        return rc

    def close(self) -> None:
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
        if self.log_f:
            self.log_f.close()
            self.log_f = None


def verify_m47_cycle_output(chunk: str, label: str) -> dict:
    required_markers = [
        "[M47_QUAL] PASS M47-T01",
        "[M47_QUAL] PASS M47-T02",
        "[M47_QUAL] PASS M47-T03",
        "alpha_at_pref=1 fixed_refused=1",
        "[M47_QUAL] PASS M47-T04",
        "[M47_QUAL] PASS M47-T05",
        "[M47_QUAL] PASS M47-T06",
        "[M47_QUAL] ALL_PASS 6/6",
        "exit_status=0x0000000000000000 entered=1",
    ]
    for m in required_markers:
        if m not in chunk:
            raise AssertionError(f"{label}: missing required marker {m!r}\nChunk:\n{chunk[-2000:]}")
    stats = wo6.extract_last_qual_stats(chunk)
    if stats["cycle_pool_peak"] > POOL64_LIMIT_BYTES:
        raise AssertionError(
            f"{label}: cycle_pool_peak ({stats['cycle_pool_peak']}) exceeded 2 MiB ceiling!"
        )
    if stats["double_free"] != 0 or stats["tag_mismatch"] != 0:
        raise AssertionError(
            f"{label}: pool corruption double_free={stats['double_free']} tag_mismatch={stats['tag_mismatch']}"
        )
    for k in ("files", "finds", "pipes", "procs", "sync"):
        if stats[k] != 0:
            raise AssertionError(f"{label}: leaked kernel handle count {k}={stats[k]}")
    if stats["faulted"] != 0:
        raise AssertionError(f"{label}: unexpected user fault faulted={stats['faulted']}")
    return stats


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", type=Path, required=True)
    ap.add_argument("--disk-template", type=Path, required=True)
    ap.add_argument("--m47-fixtures-dir", type=Path, required=True)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--steady-cycles", type=int, default=2)
    args = ap.parse_args()

    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Verify immutable 16 MiB base disk template SHA-256 before run
    tpl_sha_pre = sha256_file(args.disk_template)

    # 2. Verify media capacity gate on disposable 128 MiB volume
    cap_res = run_cmd([
        sys.executable,
        str(SCRIPT_DIR / "check_media_capacity.py"),
        "--disk-mib", str(QUAL_DISK_MIB),
        "--free-margin-mib", "32",
        "--stage-dir", str(args.m47_fixtures_dir),
    ])
    print(cap_res.stdout.strip())

    # 3. Build disposable 128 MiB FAT32 qualification disk image
    qual_disk = out_dir / "apex_m47_qual_128mib.img"
    disk_info = build_disposable_128mib_disk(args.disk_template, args.m47_fixtures_dir, qual_disk)
    print(f"[M47_RUN] Built 128 MiB qualification disk: {disk_info['staged_count']} fixtures, fsck={disk_info['fsck_fat']}")

    # 4. Boot Apex OS in QEMU diag mode and run warm-up + steady cycles
    log_path = out_dir / "m47_qemu_serial.log"
    sess = SerialQemuSession(args.qemu, args.iso, qual_disk, log_path)
    cycles_summary: list[dict] = []
    try:
        sess.start()
        # Select GRUB diagnostic entry ('d') when GRUB menu appears
        sess.wait_for("GNU GRUB", timeout=30.0)
        time.sleep(0.3)
        sess.send_raw("d")
        sess.wait_for("apex64-krnl> ", timeout=90.0)
        print("[M47_RUN] Reached apex64-krnl> prompt in diag mode.")

        # Warm-up cycle
        off = len(sess.full_log())
        sess.send_line(r"run-pe \QUAL\M47QUAL.EXE")
        buf = sess.wait_for("apex64-krnl> ", timeout=120.0, start_offset=off)
        warm_chunk = buf[off:]
        warm_stats = verify_m47_cycle_output(warm_chunk, "warmup")
        baseline_pool = warm_stats["post_pool_live"]
        baseline_pfn = warm_stats["post_pfn"]
        cycles_summary.append({"cycle": "warmup", "stats": warm_stats})
        print(
            f"[M47_RUN] Warm-up PASS: pool_live={baseline_pool}B "
            f"peak={warm_stats['cycle_pool_peak']}B pfn={baseline_pfn}"
        )

        # Steady-state cycles (strict 0 B pool growth, 0 PFN leak)
        for idx in range(1, args.steady_cycles + 1):
            off = len(sess.full_log())
            sess.send_line(r"run-pe \QUAL\M47QUAL.EXE")
            buf = sess.wait_for("apex64-krnl> ", timeout=120.0, start_offset=off)
            chunk = buf[off:]
            st = verify_m47_cycle_output(chunk, f"steady_{idx}")
            wo6.verify_steady_cycle_stats(st, baseline_pool, baseline_pfn, f"steady_{idx}")
            cycles_summary.append({"cycle": f"steady_{idx}", "stats": st})
            print(
                f"[M47_RUN] Steady cycle {idx} PASS: "
                f"pool_delta={st['post_pool_live'] - baseline_pool}B "
                f"pfn_delta={st['post_pfn'] - baseline_pfn} "
                f"peak={st['cycle_pool_peak']}B"
            )

        # Clean ci-exit
        sess.send_line("ci-exit")
        rc = sess.wait_exit(timeout=15.0)
        if rc != 33:
            raise AssertionError(f"Expected ci-exit rc=33, got {rc}")
    finally:
        sess.close()
        # Remove the 128 MiB disposable disk image after verification to keep artifacts light
        if qual_disk.exists():
            qual_disk.unlink()

    # 5. Verify base disk template was never mutated
    tpl_sha_post = sha256_file(args.disk_template)
    if tpl_sha_pre != tpl_sha_post:
        raise AssertionError("Base 16 MiB disk template SHA-256 changed during qualification!")

    summary = {
        "schema": "apex-m47-qual-summary-v1",
        "status": "PASS",
        "base_template_sha256": tpl_sha_pre,
        "base_template_immutable": True,
        "disk": disk_info,
        "cycles": cycles_summary,
        "gates": ["M47-T01", "M47-T02", "M47-T03", "M47-T04", "M47-T05", "M47-T06"],
    }
    (out_dir / "m47_qual_summary.json").write_text(
        json.dumps(summary, indent=2) + "\n", encoding="utf-8"
    )
    print("[M47_RUN] ALL M47-T01..M47-T06 GATES PASSED WITH 0 LEAKS.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
