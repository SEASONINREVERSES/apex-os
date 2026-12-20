#!/usr/bin/env python3
r"""
Apex OS M45 WO 8 — Live Apex OS QEMU Probe for Pinned Windows PE Qt Fixture.

Strictly honors the WO 8 contract:
  - Consumes the exact immutable RC ISO + disk template (SHA-256 verified pre/post).
  - Stages ONLY \QUAL\WO8QT.EXE on a disposable copy of the disk template
    (all 14 \APEX\ files untouched, verified via mdir/SHA-256 + fsck.fat -n).
  - Runs `run-pe \QUAL\WO8QT.EXE` in Apex OS (QEMU), captures exact [QUAL64] and
    [QUAL64_STATS] telemetry, classifies failure explicitly in the 4-stage WO 8 attribution taxonomy
    (loader | plugin | rendering | input), verifies zero kernel pool/PFN/handle leaks,
    and launches `gui-release` in the same boot (rebooted=false) with a live QMP Start
    button click to prove the BGA 800x600x32 desktop remains usable.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
sys.path.insert(0, str(REPO_ROOT / "tools" / "m45_wo6"))
import run_m28_qmp as m28  # type: ignore
import run_wo6_lifecycle as wo6  # type: ignore

PART_OFFSET = 2048 * 512

QUAL64_RE = re.compile(
    r"\[QUAL64\]\s+path=(?P<path>\S+)\s+load_status=(?P<load_status>0x[0-9A-Fa-f]+)\s+"
    r"exit_status=(?P<exit_status>0x[0-9A-Fa-f]+)\s+entered=(?P<entered>\d+)"
)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def classify_failure_stage(load_status: int, entered: int, serial_text: str) -> dict[str, object]:
    """Classify WO 8 execution outcome into the 4-stage WO 8 attribution taxonomy."""
    if load_status != 0 or entered == 0:
        reason = "pe64_loader_rejected"
        if load_status == 0xC0000135:
            reason = "STATUS_DLL_NOT_FOUND (missing upstream Qt/MinGW DLL in \\APEX\\ search path)"
        elif load_status == 0xC0000017:
            reason = "STATUS_NO_MEMORY (pool/allocation limit exceeded)"
        elif load_status == 0xC0000139:
            reason = "STATUS_ENTRYPOINT_NOT_FOUND (missing Win32 import)"
        return {
            "stage": "loader",
            "load_status": f"0x{load_status:08X}",
            "entered": entered,
            "reason": reason,
        }
    if "[WO8_QT] PLATFORM=windows" not in serial_text:
        return {"stage": "plugin", "load_status": "0x00000000", "entered": entered, "reason": "qwindows.dll plugin did not initialize"}
    if "[WO8_QT] WINDOW_SHOWN" not in serial_text:
        return {"stage": "rendering", "load_status": "0x00000000", "entered": entered, "reason": "Qt window did not render"}
    if "[WO8_QT] STATE_CHANGED=ACTIVE" not in serial_text:
        return {"stage": "input", "load_status": "0x00000000", "entered": entered, "reason": "Input did not trigger visible state transition"}
    return {"stage": "passed", "load_status": "0x00000000", "entered": entered, "reason": "All stages passed"}


def run_self_test() -> None:
    c1 = classify_failure_stage(0xC0000135, 0, "")
    assert c1["stage"] == "loader"
    c2 = classify_failure_stage(0, 1, "")
    assert c2["stage"] == "plugin"
    c3 = classify_failure_stage(0, 1, "[WO8_QT] PLATFORM=windows")
    assert c3["stage"] == "rendering"
    c4 = classify_failure_stage(0, 1, "[WO8_QT] PLATFORM=windows\n[WO8_QT] WINDOW_SHOWN")
    assert c4["stage"] == "input"
    print("[WO8_PROBE_SELF_TEST] PASS (4/4 failure taxonomy classifications verified)")


def stage_wo8_qual_disk(disk_template: Path, out_disk: Path, exe_path: Path) -> dict[str, object]:
    shutil.copy2(disk_template, out_disk)
    img_spec = f"{out_disk}@@{PART_OFFSET}"

    apex_before = wo6.hash_apex_dir(out_disk)
    subprocess.run(["mmd", "-D", "o", "-i", img_spec, "::/QUAL"], check=True, capture_output=True, text=True)
    subprocess.run(["mcopy", "-o", "-i", img_spec, str(exe_path), "::/QUAL/WO8QT.EXE"], check=True, capture_output=True, text=True)

    apex_after = wo6.hash_apex_dir(out_disk)
    if apex_before != apex_after:
        raise AssertionError(f"Option A staging violated \\APEX\\ immutability: {apex_before} != {apex_after}")
    fsck_pre = wo6.run_fsck_fat(out_disk)
    return {
        "staging_dir": "\\QUAL\\",
        "staged_file": "WO8QT.EXE",
        "staged_sha256": sha256_file(exe_path),
        "staged_bytes": exe_path.stat().st_size,
        "apex_dir_count": len(apex_after),
        "apex_dir_untouched": True,
        "fsck_fat_pre_clean": True,
        "fsck_fat_pre_summary": fsck_pre,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Run WO 8 live Apex OS QEMU probe on pinned WO8QT.EXE")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--iso", help="Path to immutable RC ISO")
    ap.add_argument("--disk-template", help="Path to immutable RC disk template")
    ap.add_argument("--wo8-exe", help="Path to pinned WO8QT.EXE from Windows reference job")
    ap.add_argument("--expected-exe-sha256", help="Optional expected SHA-256 of WO8QT.EXE")
    ap.add_argument("--out-dir", help="Output directory")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--timeout", type=int, default=120)
    args = ap.parse_args()

    if args.self_test:
        run_self_test()
        return 0

    if not args.iso or not args.disk_template or not args.wo8_exe or not args.out_dir:
        ap.error("--iso, --disk-template, --wo8-exe, and --out-dir are required")

    iso_path = Path(args.iso).resolve()
    disk_tmpl = Path(args.disk_template).resolve()
    exe_path = Path(args.wo8_exe).resolve()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    exe_sha = sha256_file(exe_path)
    if args.expected_exe_sha256 and exe_sha.lower() != args.expected_exe_sha256.lower():
        raise AssertionError(f"WO8QT.EXE SHA-256 mismatch: {exe_sha} != {args.expected_exe_sha256}")

    iso_sha_before = sha256_file(iso_path)
    tmpl_sha_before = sha256_file(disk_tmpl)
    scratch_disk = out_dir / "wo8_scratch_disk.img"
    staging_info = stage_wo8_qual_disk(disk_tmpl, scratch_disk, exe_path)

    qemu_ver = subprocess.run([args.qemu, "--version"], capture_output=True, text=True, check=True).stdout.splitlines()[0]
    log_path = out_dir / "qemu_wo8_probe.log"
    sess = m28.QemuSession(args.qemu, str(iso_path), str(scratch_disk), str(log_path), args.timeout, "wo8_qt")
    failed = True

    report: dict[str, object] = {
        "schema": "apex-m45-wo8-apex-probe-v1",
        "host_qemu_version": qemu_ver,
        "rc_bundle_inputs": {
            "iso_name": iso_path.name,
            "iso_sha256_before": iso_sha_before,
            "disk_template_name": disk_tmpl.name,
            "disk_template_sha256_before": tmpl_sha_before,
        },
        "option_a_staging": staging_info,
    }

    try:
        sess.start()
        assert sess.qmp is not None

        # Select GRUB hotkey 'd' -> Diagnostic Serial Shell (apex_mode=diag)
        t_menu = time.monotonic() + 25.0
        sent_d = False
        while time.monotonic() < t_menu:
            if any(tok in sess.text_buf for tok in ("Diagnostic Serial Shell", "GNU GRUB", "Apex OS v")):
                time.sleep(0.15)
                sess.send_serial("d")
                sent_d = True
                break
            try:
                item = sess.q.get(timeout=0.05)
                if item is None:
                    break
                sess.text_buf += item.decode("latin-1", errors="replace").replace("\r", "")
            except Exception:
                pass
        if not sent_d:
            raise TimeoutError("Timed out waiting for GRUB menu ('d')")

        sess.wait_for("apex64-krnl>", timeout=35.0)

        # Execute exact pinned WO8QT.EXE from \QUAL\
        sess.send_serial("run-pe \\QUAL\\WO8QT.EXE\n")
        sess.wait_for("[QUAL64] path=\\QUAL\\WO8QT.EXE", timeout=35.0)
        sess.wait_for("apex64-krnl>", timeout=20.0)

        m_qual = None
        for m in QUAL64_RE.finditer(sess.text_buf):
            if m.group("path") == "\\QUAL\\WO8QT.EXE":
                m_qual = m
        if not m_qual:
            raise AssertionError("Missing [QUAL64] result line for \\QUAL\\WO8QT.EXE")

        load_st = int(m_qual.group("load_status"), 16)
        exit_st = int(m_qual.group("exit_status"), 16)
        entered = int(m_qual.group("entered"))
        stats = wo6.extract_last_qual_stats(sess.text_buf)

        # Verify zero leaks on failed/completed load
        pool_delta = stats["post_pool_live"] - stats["pre_pool_live"]
        pfn_delta = stats["post_pfn"] - stats["pre_pfn"]
        leaks_clean = (
            pool_delta == 0
            and pfn_delta == 0
            and stats["double_free"] == 0
            and stats["tag_mismatch"] == 0
            and stats["files"] == 0
            and stats["finds"] == 0
            and stats["pipes"] == 0
            and stats["procs"] == 0
            and stats["sync"] == 0
        )
        if not leaks_clean:
            raise AssertionError(f"WO 8 probe leaked resources: {stats}")

        classification = classify_failure_stage(load_st, entered, sess.text_buf)
        report["apex_execution"] = {
            "path": "\\QUAL\\WO8QT.EXE",
            "load_status": f"0x{load_st:08X}",
            "exit_status": f"0x{exit_st:08X}",
            "entered": entered,
            "classification": classification,
            "qual64_stats": stats,
            "zero_leaks_verified": leaks_clean,
        }

        # Verify BGA 800x600x32 desktop remains usable in the same boot (NO REBOOT!)
        sess.send_serial("gui-release\n")
        sess.wait_for("[SHELL] RELEASE_DESKTOP_READY", timeout=30.0)
        sess.wait_for("[SHELL] READY wnd=2", timeout=20.0)
        time.sleep(0.35)

        f0 = out_dir / "wo8_apex_frame0_desktop.ppm"
        raw_desk = sess.qmp.screendump(str(f0))
        w0, h0, px_desk = m28.parse_ppm_p6(raw_desk)
        if (w0, h0) != (m28.EXPECTED_W, m28.EXPECTED_H):
            raise AssertionError(f"Unexpected desktop geometry {w0}x{h0}")

        mouse = m28.MouseDriver(sess.qmp, m28.ORIGIN_X, m28.ORIGIN_Y)
        mouse.click(*m28.PT_START_BTN)
        time.sleep(0.35)

        f1 = out_dir / "wo8_apex_frame1_startmenu.ppm"
        raw_start = sess.qmp.screendump(str(f1))
        _, start_delta = m28.validate_start_menu(raw_start, px_desk)

        mouse.click(*m28.PT_MENU_EXIT)
        sess.wait_for("[QUAL64] DESKTOP_SESSION_DONE clean=1", timeout=20.0)
        sess.wait_for("apex64-krnl>", timeout=15.0)

        sess.send_serial("ci-exit\n")
        failed = False
        report["same_boot_post_probe_desktop"] = {
            "status": "pass",
            "rebooted": False,
            "desktop_geometry": f"{w0}x{h0}",
            "start_menu_changed_pixels": start_delta,
            "desktop_session_done_clean": True,
        }
    finally:
        rc = sess.finish(failed)

    if rc != 33:
        raise AssertionError(f"Expected ci-exit rc=33, got {rc}")

    iso_sha_after = sha256_file(iso_path)
    tmpl_sha_after = sha256_file(disk_tmpl)
    if iso_sha_after != iso_sha_before or tmpl_sha_after != tmpl_sha_before:
        raise AssertionError("Immutable RC bundle modified during WO 8 probe!")
    fsck_post = wo6.run_fsck_fat(scratch_disk)

    report["rc_bundle_inputs"]["iso_sha256_after"] = iso_sha_after  # type: ignore[index]
    report["rc_bundle_inputs"]["disk_template_sha256_after"] = tmpl_sha_after  # type: ignore[index]
    report["rc_bundle_inputs"]["immutable_bundle_verified"] = True  # type: ignore[index]
    report["option_a_staging"]["fsck_fat_post_clean"] = True  # type: ignore[index]
    report["option_a_staging"]["fsck_fat_post_summary"] = fsck_post  # type: ignore[index]
    report["qemu_exit_code"] = rc

    out_report = out_dir / "wo8_apex_probe_report.json"
    out_report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    cls = report["apex_execution"]["classification"]  # type: ignore[index]
    print(
        f"[WO8_APEX_PROBE] DONE stage={cls['stage']} load_status={cls['load_status']} "
        f"zero_leaks=1 desktop_start_delta_px={start_delta} rc={rc}",
        flush=True,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
