#!/usr/bin/env python3
r"""
M45 WO 6 — Lifecycle, Fault Containment & Same-Boot Post-Fault Desktop Harness.

Consumes the EXACT immutable release-candidate ISO + disk template (verifying
pre- and post-run SHA-256 invariance), stages independently compiled stock
MinGW-w64 fixtures strictly under ::/QUAL/ on a disposable scratch copy of the
disk template (Option A, zero /APEX modifications, rootless fsck.fat -n), and
executes all WO 6 gates inside ONE SINGLE QEMU boot:
  1. Warm-up cycle of W6LIFE.EXE (establishes warm steady-state baseline)
  2. N steady-state cycles (default 6) of W6LIFE.EXE (DLL load/unload, 2 threads
     + mutex, pipe I/O, file+find, child W6CHLD.EXE + surviving descendant
     W6GRND.EXE), asserting separately:
       - post_pool_live == pre_pool_live == warm_baseline_pool_live (0 B growth)
       - cycle_pool_peak > pre_pool_live (live in-cycle pool activity captured)
       - double_free == 0, tag_mismatch == 0, post_pfn == pre_pfn
       - files == finds == pipes == procs == sync == 0
  3. Routine user-mode page fault (W6FLT.EXE, Vector 0x0E, CR2=0x1000,
     0xC0000005), asserting clean kernel containment and zero resource leaks
  4. Same-boot post-fault desktop responsiveness & independent app completion
     (NO reboot): gui-release -> QMP screendump -> real QMP mouse click on Start
     -> QMP screendump proving >= 20,000 px framebuffer delta -> launch
     \APEX\EXTM28.EXE (DOC STUDIO) -> verify [EXTM28_READY] & app framebuffer ->
     close -> verify [EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0 &
     [SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1 -> clean desktop exit ->
     ci-exit (rc=33).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
TOOLS_DIR = SCRIPT_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import run_m28_qmp as m28  # noqa: E402

PART_OFFSET = 2048 * 512
POOL64_LIMIT_BYTES = 2 * 1024 * 1024

STATS_RE = re.compile(
    r"\[QUAL64_STATS\]\s+"
    r"path=(\S+)\s+"
    r"pre_pool_live=(\d+)\s+"
    r"post_pool_live=(\d+)\s+"
    r"cycle_pool_peak=(\d+)\s+"
    r"pool_free=(\d+)\s+"
    r"active_allocs=(\d+)\s+"
    r"double_free=(\d+)\s+"
    r"tag_mismatch=(\d+)\s+"
    r"pre_pfn=(\d+)\s+"
    r"post_pfn=(\d+)\s+"
    r"files=(\d+)\s+"
    r"finds=(\d+)\s+"
    r"pipes=(\d+)\s+"
    r"procs=(\d+)\s+"
    r"sync=(\d+)\s+"
    r"faulted=(\d+)\s+"
    r"fault_vec=0x([0-9A-Fa-f]+)\s+"
    r"fault_cr2=0x([0-9A-Fa-f]+)"
)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_qual_stats(line: str) -> dict:
    m = STATS_RE.search(line)
    if not m:
        raise AssertionError(f"Failed to parse [QUAL64_STATS] line: {line!r}")
    return {
        "path": m.group(1),
        "pre_pool_live": int(m.group(2)),
        "post_pool_live": int(m.group(3)),
        "cycle_pool_peak": int(m.group(4)),
        "pool_free": int(m.group(5)),
        "active_allocs": int(m.group(6)),
        "double_free": int(m.group(7)),
        "tag_mismatch": int(m.group(8)),
        "pre_pfn": int(m.group(9)),
        "post_pfn": int(m.group(10)),
        "files": int(m.group(11)),
        "finds": int(m.group(12)),
        "pipes": int(m.group(13)),
        "procs": int(m.group(14)),
        "sync": int(m.group(15)),
        "faulted": int(m.group(16)),
        "fault_vec": int(m.group(17), 16),
        "fault_cr2": int(m.group(18), 16),
    }


def extract_last_qual_stats(text_buf: str) -> dict:
    matches = [ln.strip() for ln in text_buf.splitlines() if "[QUAL64_STATS]" in ln]
    if not matches:
        raise AssertionError("No [QUAL64_STATS] line found in serial buffer")
    return parse_qual_stats(matches[-1])


def verify_steady_cycle_stats(stats: dict, baseline_pool: int, baseline_pfn: int, label: str) -> None:
    if stats["post_pool_live"] != stats["pre_pool_live"] or stats["post_pool_live"] != baseline_pool:
        raise AssertionError(
            f"{label}: pool live growth detected: pre={stats['pre_pool_live']} "
            f"post={stats['post_pool_live']} baseline={baseline_pool}"
        )
    if stats["cycle_pool_peak"] <= stats["pre_pool_live"]:
        raise AssertionError(
            f"{label}: cycle_pool_peak ({stats['cycle_pool_peak']}) did not exceed "
            f"pre_pool_live ({stats['pre_pool_live']})"
        )
    if stats["cycle_pool_peak"] > POOL64_LIMIT_BYTES:
        raise AssertionError(
            f"{label}: cycle_pool_peak ({stats['cycle_pool_peak']}) exceeded POOL64_SIZE ({POOL64_LIMIT_BYTES})"
        )
    if stats["double_free"] != 0 or stats["tag_mismatch"] != 0:
        raise AssertionError(
            f"{label}: pool corruption double_free={stats['double_free']} tag_mismatch={stats['tag_mismatch']}"
        )
    if stats["post_pfn"] != stats["pre_pfn"] or stats["post_pfn"] != baseline_pfn:
        raise AssertionError(
            f"{label}: PFN leak detected: pre={stats['pre_pfn']} post={stats['post_pfn']} baseline={baseline_pfn}"
        )
    for k in ("files", "finds", "pipes", "procs", "sync"):
        if stats[k] != 0:
            raise AssertionError(f"{label}: leaked kernel handle count {k}={stats[k]}")
    if stats["faulted"] != 0:
        raise AssertionError(f"{label}: unexpected user fault faulted={stats['faulted']}")


def verify_fault_stats(stats: dict, baseline_pool: int, baseline_pfn: int) -> None:
    if stats["faulted"] != 1 or stats["fault_vec"] != 0x0E or stats["fault_cr2"] != 0x1000:
        raise AssertionError(
            f"W6FLT: expected faulted=1 vec=0x0E cr2=0x1000, got "
            f"faulted={stats['faulted']} vec={hex(stats['fault_vec'])} cr2={hex(stats['fault_cr2'])}"
        )
    if stats["post_pool_live"] != stats["pre_pool_live"] or stats["post_pool_live"] != baseline_pool:
        raise AssertionError(
            f"W6FLT: pool live leaked on fault: pre={stats['pre_pool_live']} "
            f"post={stats['post_pool_live']} baseline={baseline_pool}"
        )
    if stats["double_free"] != 0 or stats["tag_mismatch"] != 0:
        raise AssertionError(
            f"W6FLT: pool corruption on fault double_free={stats['double_free']} tag_mismatch={stats['tag_mismatch']}"
        )
    if stats["post_pfn"] != stats["pre_pfn"] or stats["post_pfn"] != baseline_pfn:
        raise AssertionError(
            f"W6FLT: PFN leaked on fault: pre={stats['pre_pfn']} post={stats['post_pfn']} baseline={baseline_pfn}"
        )
    for k in ("files", "finds", "pipes", "procs", "sync"):
        if stats[k] != 0:
            raise AssertionError(f"W6FLT: leaked kernel handle count on fault {k}={stats[k]}")


def run_fsck_fat(disk_img: Path) -> str:
    with tempfile.TemporaryDirectory(prefix="wo6_fsck_") as td:
        part = Path(td) / "part1.img"
        with disk_img.open("rb") as src, part.open("wb") as dst:
            src.seek(PART_OFFSET)
            shutil.copyfileobj(src, dst, 1024 * 1024)
        fsck_bin = shutil.which("fsck.fat") or "/usr/sbin/fsck.fat"
        res = subprocess.run([fsck_bin, "-n", str(part)], capture_output=True, text=True)
        if res.returncode != 0:
            raise AssertionError(f"fsck.fat -n failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}")
        lines = [ln.strip() for ln in res.stdout.splitlines() if "files," in ln]
        return lines[-1] if lines else "clean"


def hash_apex_dir(disk_img: Path) -> dict[str, str]:
    img_spec = f"{disk_img}@@{PART_OFFSET}"
    r = subprocess.run(["mdir", "-b", "-i", img_spec, "::/APEX"], capture_output=True, text=True, check=True)
    digests: dict[str, str] = {}
    with tempfile.TemporaryDirectory(prefix="wo6_apex_") as td:
        for ln in r.stdout.splitlines():
            s = ln.strip()
            if not s.startswith("::/APEX/"):
                continue
            name = s.split("/")[-1].strip().upper()
            if not name:
                continue
            dst = Path(td) / name
            subprocess.run(["mcopy", "-i", img_spec, f"::/APEX/{name}", str(dst)], check=True, capture_output=True)
            digests[name] = sha256_file(dst)
    return dict(sorted(digests.items()))


def stage_option_a_disk(template_disk: Path, scratch_disk: Path, fixtures_dir: Path) -> dict:
    shutil.copy2(template_disk, scratch_disk)
    apex_before = hash_apex_dir(scratch_disk)
    img_spec = f"{scratch_disk}@@{PART_OFFSET}"
    subprocess.run(["mmd", "-i", img_spec, "::/QUAL"], check=True, capture_output=True, text=True)
    staged: dict[str, str] = {}
    for exe in ("W6LIFE.EXE", "W6CHLD.EXE", "W6GRND.EXE", "W6FLT.EXE"):
        src = fixtures_dir / exe
        if not src.is_file():
            raise FileNotFoundError(f"Missing WO 6 fixture: {src}")
        subprocess.run(
            ["mcopy", "-o", "-i", img_spec, str(src), f"::/QUAL/{exe}"],
            check=True, capture_output=True, text=True,
        )
        staged[exe] = sha256_file(src)
    apex_after = hash_apex_dir(scratch_disk)
    if apex_before != apex_after:
        raise AssertionError("Option A violation: /APEX directory mutated during ::/QUAL staging!")
    fsck_pre = run_fsck_fat(scratch_disk)
    return {
        "staged_fixtures": staged,
        "apex_file_count": len(apex_after),
        "apex_unchanged": True,
        "fsck_pre_boot": fsck_pre,
    }


def run_self_test() -> int:
    sample = (
        "[QUAL64_STATS] path=\\QUAL\\W6LIFE.EXE pre_pool_live=12288 post_pool_live=12288 "
        "cycle_pool_peak=65536 pool_free=2084864 active_allocs=12 double_free=0 tag_mismatch=0 "
        "pre_pfn=512 post_pfn=512 files=0 finds=0 pipes=0 procs=0 sync=0 "
        "faulted=0 fault_vec=0x00 fault_cr2=0x0000000000000000"
    )
    st = parse_qual_stats(sample)
    verify_steady_cycle_stats(st, 12288, 512, "st_ok")

    fault_sample = sample.replace("faulted=0 fault_vec=0x00 fault_cr2=0x0000000000000000",
                                  "faulted=1 fault_vec=0x0E fault_cr2=0x0000000000001000")
    verify_fault_stats(parse_qual_stats(fault_sample), 12288, 512)

    rejected = 0
    for mut_label, fn in [
        ("pool_leak", lambda: verify_steady_cycle_stats({**st, "post_pool_live": 12304}, 12288, 512, "m1")),
        ("flat_peak", lambda: verify_steady_cycle_stats({**st, "cycle_pool_peak": 12288}, 12288, 512, "m2")),
        ("pfn_leak", lambda: verify_steady_cycle_stats({**st, "post_pfn": 513}, 12288, 512, "m3")),
        ("pipe_leak", lambda: verify_steady_cycle_stats({**st, "pipes": 1}, 12288, 512, "m4")),
        ("wrong_fault", lambda: verify_fault_stats({**parse_qual_stats(fault_sample), "fault_cr2": 0}, 12288, 512)),
    ]:
        try:
            fn()
        except AssertionError:
            rejected += 1
            continue
        raise RuntimeError(f"WO 6 self-test failed to reject mutation: {mut_label}")
    if rejected != 5:
        raise RuntimeError(f"Expected 5 rejected mutations, got {rejected}")
    print("[WO6_SELF_TEST] PASS (5/5 negative telemetry mutations rejected)")
    return 0


def run_live(args: argparse.Namespace) -> int:
    iso_path = Path(args.iso).resolve()
    disk_tmpl = Path(args.disk_template).resolve()
    fixtures_dir = Path(args.fixtures_dir).resolve()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    iso_sha_before = sha256_file(iso_path)
    tmpl_sha_before = sha256_file(disk_tmpl)
    scratch_disk = out_dir / "wo6_scratch_disk.img"
    staging_info = stage_option_a_disk(disk_tmpl, scratch_disk, fixtures_dir)

    qemu_ver = subprocess.run(
        [args.qemu, "--version"], capture_output=True, text=True, check=True
    ).stdout.splitlines()[0]

    log_path = out_dir / "qemu_wo6_lifecycle.log"
    sess = m28.QemuSession(args.qemu, str(iso_path), str(scratch_disk), str(log_path), args.timeout, "wo6_life")
    failed = True
    report: dict = {
        "schema": "apex-m45-wo6-report-v1",
        "host_qemu_version": qemu_ver,
        "rc_bundle_inputs": {
            "iso_name": iso_path.name,
            "iso_sha256_before": iso_sha_before,
            "disk_template_name": disk_tmpl.name,
            "disk_template_sha256_before": tmpl_sha_before,
        },
        "option_a_staging": staging_info,
        "warmup_cycle": {},
        "steady_cycles": [],
        "fault_cycle": {},
        "same_boot_post_fault_desktop": {},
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
            raise TimeoutError("Timed out waiting for GRUB menu to select diag mode ('d')")

        sess.wait_for("apex64-krnl>", timeout=35.0)

        # 1. Warm-up cycle (cycle 0)
        sess.send_serial("run-pe \\QUAL\\W6LIFE.EXE\n")
        sess.wait_for("[WO6_LIFE] PASS dll=1 thr=2 pipe=1 child=7 grnd=1", timeout=35.0)
        sess.wait_for("apex64-krnl>", timeout=20.0)
        warm_stats = extract_last_qual_stats(sess.text_buf)
        for k in ("double_free", "tag_mismatch", "files", "finds", "pipes", "procs", "sync", "faulted"):
            if warm_stats[k] != 0:
                raise AssertionError(f"Warmup cycle non-zero {k}={warm_stats[k]}")
        baseline_pool = warm_stats["post_pool_live"]
        baseline_pfn = warm_stats["post_pfn"]
        report["warmup_cycle"] = warm_stats
        print(
            f"[WO6_WARMUP] PASS post_pool_live={baseline_pool} cycle_pool_peak={warm_stats['cycle_pool_peak']} "
            f"post_pfn={baseline_pfn}",
            flush=True,
        )

        # 2. Steady-state cycles (1..N)
        for cyc in range(1, args.cycles + 1):
            sess.send_serial("run-pe \\QUAL\\W6LIFE.EXE\n")
            sess.wait_for("[WO6_LIFE] PASS dll=1 thr=2 pipe=1 child=7 grnd=1", timeout=35.0)
            sess.wait_for("apex64-krnl>", timeout=20.0)
            st = extract_last_qual_stats(sess.text_buf)
            verify_steady_cycle_stats(st, baseline_pool, baseline_pfn, f"steady_cycle_{cyc}")
            st["cycle"] = cyc
            report["steady_cycles"].append(st)
            print(
                f"[WO6_CYCLE_{cyc}] PASS pre_pool={st['pre_pool_live']} post_pool={st['post_pool_live']} "
                f"peak={st['cycle_pool_peak']} pfn={st['post_pfn']}",
                flush=True,
            )

        # 3. Routine user-mode page fault (W6FLT.EXE)
        sess.send_serial("run-pe \\QUAL\\W6FLT.EXE\n")
        sess.wait_for("[WO6_FLT] TRIGGER_AV", timeout=25.0)
        sess.wait_for("apex64-krnl>", timeout=25.0)
        if "[WO6_FLT] UNEXPECTED_SURVIVAL" in sess.text_buf:
            raise AssertionError("W6FLT unexpectedly survived unmapped dereference!")
        flt_stats = extract_last_qual_stats(sess.text_buf)
        verify_fault_stats(flt_stats, baseline_pool, baseline_pfn)
        report["fault_cycle"] = flt_stats
        print(
            f"[WO6_FAULT] PASS faulted=1 vec={hex(flt_stats['fault_vec'])} cr2={hex(flt_stats['fault_cr2'])} "
            f"post_pool_live={flt_stats['post_pool_live']} peak={flt_stats['cycle_pool_peak']} pfn={flt_stats['post_pfn']}",
            flush=True,
        )

        # 4. Same-boot post-fault desktop responsiveness & independent app completion (NO REBOOT!)
        sess.send_serial("gui-release\n")
        sess.wait_for("[SHELL] RELEASE_DESKTOP_READY", timeout=30.0)
        sess.wait_for("[SHELL] READY wnd=2", timeout=20.0)
        time.sleep(0.35)

        f0 = out_dir / "wo6_frame0_desktop.ppm"
        raw_desk = sess.qmp.screendump(str(f0))
        w0, h0, px_desk = m28.parse_ppm_p6(raw_desk)
        if (w0, h0) != (m28.EXPECTED_W, m28.EXPECTED_H):
            raise AssertionError(f"Desktop screendump unexpected geometry {w0}x{h0}")

        mouse = m28.MouseDriver(sess.qmp, m28.ORIGIN_X, m28.ORIGIN_Y)
        mouse.click(*m28.PT_START_BTN)
        time.sleep(0.35)

        f1 = out_dir / "wo6_frame1_startmenu.ppm"
        raw_start = sess.qmp.screendump(str(f1))
        _, start_delta = m28.validate_start_menu(raw_start, px_desk)

        # Launch independent app (\APEX\EXTM28.EXE DOC STUDIO) via Start menu
        mouse.click(*m28.PT_MENU_EXTM28)
        sess.wait_for("[EXTM28_READY]", timeout=30.0)
        time.sleep(0.35)

        f2 = out_dir / "wo6_frame2_extm28.ppm"
        raw_app = sess.qmp.screendump(str(f2))
        m28.validate_app_idle(raw_app)

        # Close EXTM28.EXE cleanly via window close button
        mouse.click(*m28.PT_WIN_CLOSE)
        sess.wait_for("[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0", timeout=25.0)
        sess.wait_for("[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1", timeout=20.0)

        # Exit desktop back to serial prompt cleanly
        mouse.click(*m28.PT_START_BTN)
        time.sleep(0.30)
        mouse.click(*m28.PT_MENU_EXIT)
        sess.wait_for("[QUAL64] DESKTOP_SESSION_DONE clean=1", timeout=20.0)
        sess.wait_for("apex64-krnl>", timeout=15.0)

        sess.send_serial("ci-exit\n")
        failed = False
        report["same_boot_post_fault_desktop"] = {
            "status": "pass",
            "rebooted": False,
            "desktop_geometry": f"{w0}x{h0}",
            "start_menu_changed_pixels": start_delta,
            "independent_app": "\\APEX\\EXTM28.EXE",
            "extm28_clean_exit": True,
            "desktop_restored_clean": True,
            "desktop_session_done_clean": True,
        }
        print(
            f"[WO6_DESKTOP] PASS same_boot=1 start_delta_px={start_delta} "
            f"extm28_clean=1 desktop_restored=1",
            flush=True,
        )
    finally:
        rc = sess.finish(failed)

    if rc != 33:
        raise AssertionError(f"WO 6 QEMU session expected ci-exit rc=33, got {rc}")

    # Verify exact immutable RC bundle untouched post-run + fsck.fat on scratch disk
    iso_sha_after = sha256_file(iso_path)
    tmpl_sha_after = sha256_file(disk_tmpl)
    if iso_sha_after != iso_sha_before or tmpl_sha_after != tmpl_sha_before:
        raise AssertionError("Immutable RC bundle modified during WO 6 run!")
    fsck_post = run_fsck_fat(scratch_disk)

    report["rc_bundle_inputs"]["iso_sha256_after"] = iso_sha_after
    report["rc_bundle_inputs"]["disk_template_sha256_after"] = tmpl_sha_after
    report["rc_bundle_inputs"]["immutable_bundle_verified"] = True
    report["fsck_post_boot"] = fsck_post
    report["qemu_exit_code"] = rc
    report["status"] = "pass"

    report_path = out_dir / "wo6_lifecycle_report.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"[WO6_GATE] PASS ({args.cycles} steady cycles + 1 fault + same-boot desktop + EXTM28; report={report_path})", flush=True)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="M45 WO 6 lifecycle, fault containment & post-fault desktop gate")
    ap.add_argument("--self-test", action="store_true", help="Run offline negative-oracle self-test")
    ap.add_argument("--iso", help="Path to exact immutable RC ISO")
    ap.add_argument("--disk-template", help="Path to exact immutable RC disk template")
    ap.add_argument("--fixtures-dir", help="Directory containing compiled W6*.EXE fixtures")
    ap.add_argument("--out-dir", help="Output directory for logs, screenshots, and JSON report")
    ap.add_argument("--qemu", default="qemu-system-x86_64", help="QEMU binary")
    ap.add_argument("--cycles", type=int, default=6, help="Number of steady-state cycles after warm-up")
    ap.add_argument("--timeout", type=float, default=180.0, help="QEMU per-wait timeout")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()
    if not (args.iso and args.disk_template and args.fixtures_dir and args.out_dir):
        ap.error("--iso, --disk-template, --fixtures-dir, and --out-dir are required unless --self-test")
    return run_live(args)


if __name__ == "__main__":
    raise SystemExit(main())
