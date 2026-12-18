#!/usr/bin/env python3
r"""
Apex OS M48 — Live QEMU Upstream Wine 10.0 PE64 DLL Qualification Harness.

Stages reproducible upstream Wine 10.0 SHLWAPI.DLL + VERSION.DLL along with
stock MinGW-w64 M48QUAL.EXE + M48VER.DLL under ::/QUAL/ on a disposable 128 MiB
FAT32 volume (verifying immutable 16 MiB base template SHA-256 and fsck.fat -n),
boots Apex OS in QEMU diag mode, and runs warm-up + 2 steady-state cycles of
`run-pe \QUAL\M48QUAL.EXE`, asserting:
  - M48-T01: Wine 10.0 SHLWAPI.DLL Path* conformance (12 APIs)
  - M48-T02: Wine 10.0 SHLWAPI.DLL Str* & HashData conformance (12 APIs)
  - M48-T03: Wine 10.0 VERSION.DLL live PE .rsrc VS_VERSIONINFO on M48VER.DLL
  - M48-T04: Relocatable Wine 10.0 DLLs .pdata / RtlLookupFunctionEntry check
  - M48-T05: Honest fail-clean negative checks (zero fake-success stubs)
  - M48-T06: WO 6 0-leak teardown (0 B pool delta, 0 PFN leak, 0 handle leaks)
"""

from __future__ import annotations

import argparse
import json
import shutil
import sys
import tempfile
import time
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
TOOLS_DIR = SCRIPT_DIR.parent
for p in (TOOLS_DIR, TOOLS_DIR / "m45_wo6", TOOLS_DIR / "m47_qual"):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

import run_m47_qual as m47  # noqa: E402
import run_wo6_lifecycle as wo6  # noqa: E402


def verify_m48_cycle_output(chunk: str, label: str) -> dict:
    required = [
        "[M48QUAL] PASS M48-T01",
        "[M48QUAL] PASS M48-T02",
        "[M48QUAL] PASS M48-T03",
        "[M48QUAL] PASS M48-T04",
        "[M48QUAL] PASS M48-T05",
        "[M48QUAL] SUMMARY pass=5 fail=0",
        "exit_status=0x0000000000000000 entered=1",
    ]
    for marker in required:
        if marker not in chunk:
            raise AssertionError(
                f"{label}: missing required marker {marker!r}\nTail:\n{chunk[-2000:]}"
            )
    stats = wo6.extract_last_qual_stats(chunk)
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
    ap = argparse.ArgumentParser(description="Run M48 live QEMU qualification for Wine 10.0 DLLs.")
    ap.add_argument("--iso", type=Path, required=True)
    ap.add_argument("--disk-template", type=Path, required=True)
    ap.add_argument("--wine-dlls-dir", type=Path, required=True)
    ap.add_argument("--fixtures-dir", type=Path, required=True)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--steady-cycles", type=int, default=2)
    args = ap.parse_args()

    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    tpl_sha_pre = m47.sha256_file(args.disk_template)

    with tempfile.TemporaryDirectory(prefix="apex_m48_stage_") as td:
        stage_dir = Path(td)
        for name in ("SHLWAPI.DLL", "VERSION.DLL"):
            src = args.wine_dlls_dir / name
            if not src.is_file():
                raise FileNotFoundError(f"Missing Wine 10.0 DLL: {src}")
            shutil.copy2(src, stage_dir / name)
        for name in ("M48QUAL.EXE", "M48VER.DLL"):
            src = args.fixtures_dir / name
            if not src.is_file():
                raise FileNotFoundError(f"Missing M48 fixture: {src}")
            shutil.copy2(src, stage_dir / name)

        qual_disk = out_dir / "apex_m48_qual_128mib.img"
        disk_info = m47.build_disposable_128mib_disk(args.disk_template, stage_dir, qual_disk)
        print(
            f"[M48_RUN] Built 128 MiB qualification disk: {disk_info['staged_count']} files, "
            f"fsck={disk_info['fsck_fat']}"
        )

    log_path = out_dir / "m48_qemu_serial.log"
    sess = m47.SerialQemuSession(args.qemu, args.iso, qual_disk, log_path)
    cycles_summary: list[dict] = []
    try:
        sess.start()
        sess.wait_for("GNU GRUB", timeout=30.0)
        time.sleep(0.3)
        sess.send_raw("d")
        sess.wait_for("apex64-krnl> ", timeout=90.0)
        print("[M48_RUN] Reached apex64-krnl> prompt in diag mode.")

        # Warm-up cycle
        off = len(sess.full_log())
        sess.send_line(r"run-pe \QUAL\M48QUAL.EXE")
        sess.wait_for("apex64-krnl> ", timeout=60.0, start_offset=off)
        warm_chunk = sess.full_log()[off:]
        warm_stats = verify_m48_cycle_output(warm_chunk, "warmup")
        cycles_summary.append({"cycle": "warmup", "stats": warm_stats})
        print(
            f"[M48_RUN] Warm-up PASS (pool_used={warm_stats['post_pool_live']}, "
            f"pfn_used={warm_stats['post_pfn']}, peak={warm_stats['cycle_pool_peak']})"
        )

        baseline_pool = warm_stats["post_pool_live"]
        baseline_pfn = warm_stats["post_pfn"]

        for i in range(1, args.steady_cycles + 1):
            off = len(sess.full_log())
            sess.send_line(r"run-pe \QUAL\M48QUAL.EXE")
            sess.wait_for("apex64-krnl> ", timeout=60.0, start_offset=off)
            chunk = sess.full_log()[off:]
            st = verify_m48_cycle_output(chunk, f"steady-{i}")
            pool_delta = st["post_pool_live"] - baseline_pool
            pfn_delta = st["post_pfn"] - baseline_pfn
            if pool_delta != 0 or pfn_delta != 0:
                raise AssertionError(
                    f"steady-{i}: WO 6 leak detected! pool_delta={pool_delta} B, pfn_delta={pfn_delta}"
                )
            cycles_summary.append(
                {"cycle": f"steady-{i}", "stats": st, "pool_delta": pool_delta, "pfn_delta": pfn_delta}
            )
            print(
                f"[M48_RUN] Steady-{i} PASS (pool_delta={pool_delta} B, pfn_delta={pfn_delta}, "
                f"peak={st['cycle_pool_peak']})"
            )

        sess.send_line("shutdown")
        sess.wait_exit(timeout=15.0)
    finally:
        sess.close()

    tpl_sha_post = m47.sha256_file(args.disk_template)
    if tpl_sha_pre != tpl_sha_post:
        raise AssertionError("Immutable 16 MiB base disk template SHA-256 changed!")

    report = {
        "milestone": "M48",
        "status": "PASS",
        "base_template_sha256": tpl_sha_pre,
        "base_template_immutable": True,
        "disk_info": disk_info,
        "cycles": cycles_summary,
    }
    (out_dir / "m48_qual_report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("[M48_RUN] ALL_PASS (M48-T01..M48-T06 + WO 6 0-leak teardown verified)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
