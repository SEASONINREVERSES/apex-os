#!/usr/bin/env python3
r"""
Apex OS M49 — Live Upstream PE64 Qt 5.15 Qualification Runner (BGA 800x600x32).

Stages the exact SHA-256-verified ICU-free Qt 5.15.2 closure + M48 Wine 10.0 DLLs
+ M49 Tier 2 DLLs into a 64 MiB disposable FAT32 disk image under \QUAL\ while
preserving all \APEX\ files byte-for-byte identical to the immutable disk template.

Executes `run-pe \QUAL\WO8QT.EXE` live on Apex OS in QEMU and verifies:
  1. Complete static PE32+ import closure (0 missing OS symbols).
  2. Upstream platforms/qwindows.dll loads ([WO8_QT] PLATFORM=windows).
  3. Visible 360x220 QWidget renders blue (#1E50A0) ([WO8_QT] WINDOW_SHOWN).
  4. Real QMP Space key transitions to ACTIVE green (#1E963C) with pixel delta.
  5. Real QMP Escape exits cleanly ([WO8_QT] CLEAN_CLOSE, exit_status=0x0).
  6. WO 6 zero-leak teardown (0 B pool / 0 PFN / 0 handles) + same-boot gui-release recovery.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import time

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
sys.path.insert(0, str(REPO_ROOT / "tools" / "m45_wo6"))
sys.path.insert(0, str(REPO_ROOT / "tools" / "m45_wo8"))
sys.path.insert(0, str(REPO_ROOT / "tools" / "m46_virtio_gpu"))
import run_m28_qmp as m28  # type: ignore
import run_wo6_lifecycle as wo6  # type: ignore
import run_wo8_apex_probe as wo8p  # type: ignore
import run_m46_qual as m46  # type: ignore

PART_START_LBA = 2048
PART_OFFSET = PART_START_LBA * 512
DISK_SIZE_MIB = 64


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_pe64_exports(pe_path: Path) -> set[str]:
    data = pe_path.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    coff = pe + 4
    _, nsec, _, _, _, opt_sz, _ = struct.unpack_from("<HHIIIHH", data, coff)
    opt = coff + 20
    exp_rva, exp_sz = struct.unpack_from("<II", data, opt + 112)
    if not exp_rva or not exp_sz:
        return set()
    secs = []
    for i in range(nsec):
        off = opt + opt_sz + i * 40
        vsz, va, rsz, rptr = struct.unpack_from("<IIII", data, off + 8)
        secs.append((va, vsz, rptr, rsz))

    def r2o(rva: int) -> int:
        for va, vsz, rptr, rsz in secs:
            if va <= rva < va + max(vsz, rsz):
                return rptr + (rva - va)
        raise ValueError(f"{pe_path.name}: RVA 0x{rva:x} out of bounds")

    def cstr(o: int) -> str:
        return data[o : data.find(b"\x00", o)].decode("ascii", "replace")

    off = r2o(exp_rva)
    num_names = struct.unpack_from("<I", data, off + 24)[0]
    names_rva = struct.unpack_from("<I", data, off + 32)[0]
    names_off = r2o(names_rva)
    return {
        cstr(r2o(struct.unpack_from("<I", data, names_off + i * 4)[0]))
        for i in range(num_names)
    }


def parse_pe64_imports(pe_path: Path) -> dict[str, set[str]]:
    data = pe_path.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    coff = pe + 4
    _, nsec, _, _, _, opt_sz, _ = struct.unpack_from("<HHIIIHH", data, coff)
    opt = coff + 20
    imp_rva, imp_sz = struct.unpack_from("<II", data, opt + 112 + 8)
    if not imp_rva or not imp_sz:
        return {}
    secs = []
    for i in range(nsec):
        off = opt + opt_sz + i * 40
        vsz, va, rsz, rptr = struct.unpack_from("<IIII", data, off + 8)
        secs.append((va, vsz, rptr, rsz))

    def r2o(rva: int) -> int:
        for va, vsz, rptr, rsz in secs:
            if va <= rva < va + max(vsz, rsz):
                return rptr + (rva - va)
        raise ValueError(f"{pe_path.name}: RVA 0x{rva:x} out of bounds")

    def cstr(o: int) -> str:
        return data[o : data.find(b"\x00", o)].decode("ascii", "replace")

    out: dict[str, set[str]] = {}
    off = r2o(imp_rva)
    while True:
        ot, _, _, nrva, ft = struct.unpack_from("<IIIII", data, off)
        if ot == 0 and nrva == 0 and ft == 0:
            break
        dll = cstr(r2o(nrva)).upper()
        t = r2o(ot if ot else ft)
        syms: set[str] = set()
        while True:
            v = struct.unpack_from("<Q", data, t)[0]
            if v == 0:
                break
            if not (v & (1 << 63)):
                syms.add(cstr(r2o(int(v & 0x7FFFFFFF)) + 2))
            t += 8
        out.setdefault(dll, set()).update(syms)
        off += 20
    return out


def audit_qt_closure(
    repo_root: Path,
    bundle_dir: Path,
    wine_dlls_dir: Path,
    tier2_dlls_dir: Path,
) -> dict[str, object]:
    """Static PE32+ import audit of the exact Windows bundle against Apex Core + M48 + M49 DLLs."""
    available: dict[str, set[str]] = {}
    for name in ("kernel32", "msvcrt", "user32", "gdi32"):
        c = json.loads((repo_root / "base" / "subsys" / "contracts" / f"{name}.exports.json").read_text(encoding="utf-8"))
        available[c["dll_name"].upper()] = {e["name"] for e in c["exports"]}

    for extra_dir in (wine_dlls_dir, tier2_dlls_dir):
        for dll in sorted(extra_dir.glob("*.DLL")) + sorted(extra_dir.glob("*.dll")):
            available[dll.name.upper()] = parse_pe64_exports(dll)

    bundle_pes = sorted(
        [p for p in bundle_dir.rglob("*") if p.is_file() and p.suffix.lower() in (".exe", ".dll")]
    )
    bundle_dll_names = {p.name.upper() for p in bundle_pes if p.suffix.lower() == ".dll"}

    missing_dlls: set[str] = set()
    missing_symbols: dict[str, set[str]] = {}
    checked_refs = 0
    for pe in bundle_pes:
        for dll, syms in parse_pe64_imports(pe).items():
            if dll in bundle_dll_names:
                continue
            checked_refs += len(syms)
            if dll not in available:
                missing_dlls.add(dll)
                missing_symbols.setdefault(dll, set()).update(syms)
            else:
                miss = syms - available[dll]
                if miss:
                    missing_symbols.setdefault(dll, set()).update(miss)

    return {
        "bundle_pe_count": len(bundle_pes),
        "available_os_dll_count": len(available),
        "checked_os_import_refs": checked_refs,
        "missing_dlls": sorted(missing_dlls),
        "missing_symbols": {k: sorted(v) for k, v in sorted(missing_symbols.items())},
        "closure_complete": (len(missing_dlls) == 0 and len(missing_symbols) == 0),
    }


def build_64mib_qual_disk(
    disk_template: Path,
    out_disk: Path,
    bundle_dir: Path,
    wine_dlls_dir: Path,
    tier2_dlls_dir: Path,
) -> dict[str, object]:
    r"""Create a 64 MiB MBR+FAT32 disposable disk with verbatim \APEX\ + staged \QUAL\."""
    apex_template_hashes = wo6.hash_apex_dir(disk_template)

    total_bytes = DISK_SIZE_MIB * 1024 * 1024
    total_sectors = total_bytes // 512
    part_sectors = total_sectors - PART_START_LBA

    # Create raw 64 MiB image with MBR partition 1 (type 0x0C, LBA 2048)
    with out_disk.open("wb") as f:
        f.truncate(total_bytes)
        mbr = bytearray(512)
        struct.pack_into("<B3sB3sII", mbr, 446, 0x80, b"\x00\x00\x00", 0x0C, b"\x00\x00\x00", PART_START_LBA, part_sectors)
        mbr[510] = 0x55
        mbr[511] = 0xAA
        f.seek(0)
        f.write(mbr)

    # Format FAT32 partition in a temp file and splice at PART_OFFSET
    part_img = out_disk.with_suffix(".part.fat32")
    with part_img.open("wb") as pf:
        pf.truncate(part_sectors * 512)
    subprocess.run(
        ["mkfs.fat", "-F", "32", "-s", "8", "-n", "APEXQUAL", str(part_img)],
        check=True,
        capture_output=True,
        text=True,
    )
    with out_disk.open("r+b") as df, part_img.open("rb") as pf:
        df.seek(PART_OFFSET)
        shutil.copyfileobj(pf, df, length=1024 * 1024)
    part_img.unlink()

    # Copy entire \APEX tree verbatim from disk_template into out_disk
    tmp_apex = out_disk.parent / "_tmp_apex_extract"
    shutil.rmtree(tmp_apex, ignore_errors=True)
    tmp_apex.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        ["mcopy", "-s", "-i", f"{disk_template}@@{PART_OFFSET}", "::/APEX", str(tmp_apex)],
        check=True,
        capture_output=True,
        text=True,
    )
    img_spec = f"{out_disk}@@{PART_OFFSET}"
    subprocess.run(
        ["mcopy", "-s", "-i", img_spec, str(tmp_apex / "APEX"), "::/"],
        check=True,
        capture_output=True,
        text=True,
    )
    shutil.rmtree(tmp_apex, ignore_errors=True)

    # Stage \QUAL and \QUAL\platforms
    subprocess.run(["mmd", "-D", "o", "-i", img_spec, "::/QUAL"], check=True, capture_output=True, text=True)
    subprocess.run(["mmd", "-D", "o", "-i", img_spec, "::/QUAL/platforms"], check=True, capture_output=True, text=True)

    staged_files: list[str] = []
    # Stage Qt bundle
    for fp in sorted(bundle_dir.rglob("*")):
        if not fp.is_file():
            continue
        rel = fp.relative_to(bundle_dir).as_posix()
        dst = f"::/QUAL/{rel}"
        subprocess.run(["mcopy", "-o", "-i", img_spec, str(fp), dst], check=True, capture_output=True, text=True)
        staged_files.append(f"\\QUAL\\{rel.replace('/', chr(92))}")

    # Stage M48 Wine + M49 Tier 2 DLLs in \QUAL\
    for extra_dir in (wine_dlls_dir, tier2_dlls_dir):
        for dll in sorted(extra_dir.glob("*.DLL")) + sorted(extra_dir.glob("*.dll")):
            dst = f"::/QUAL/{dll.name}"
            subprocess.run(["mcopy", "-o", "-i", img_spec, str(dll), dst], check=True, capture_output=True, text=True)
            staged_files.append(f"\\QUAL\\{dll.name}")

    # Verify \APEX\ is 100% untouched byte-for-byte
    apex_after = wo6.hash_apex_dir(out_disk)
    if apex_template_hashes != apex_after:
        raise AssertionError(f"\\APEX\\ immutability violated: {apex_template_hashes} != {apex_after}")

    fsck_pre = wo6.run_fsck_fat(out_disk)
    return {
        "disk_size_mib": DISK_SIZE_MIB,
        "staged_count": len(staged_files),
        "staged_files": staged_files,
        "apex_dir_count": len(apex_after),
        "apex_dir_untouched": True,
        "fsck_fat_pre_clean": True,
        "fsck_fat_pre_summary": fsck_pre,
    }


def analyze_ppm_colors(ppm_bytes: bytes) -> dict[str, int]:
    w, h, px = m28.parse_ppm_p6(ppm_bytes)
    blue_px = 0
    green_px = 0
    for i in range(w * h):
        r = px[i * 3 + 0]
        g = px[i * 3 + 1]
        b = px[i * 3 + 2]
        if abs(r - 0x1E) <= 20 and abs(g - 0x50) <= 20 and abs(b - 0xA0) <= 20:
            blue_px += 1
        elif abs(r - 0x1E) <= 20 and abs(g - 0x96) <= 20 and abs(b - 0x3C) <= 20:
            green_px += 1
    return {"width": w, "height": h, "blue_px": blue_px, "green_px": green_px}


def run_qt_backend_pass(
    mode: str,
    qemu_bin: str,
    iso_path: Path,
    scratch_disk: Path,
    out_dir: Path,
    timeout: int,
    vga_args: list[str],
    expected_backend_marker: str,
) -> dict[str, object]:
    log_path = out_dir / f"qemu_m49_qt_{mode}.log"
    cmd_extra = list(vga_args) + ["-cdrom", str(iso_path), "-boot", "d"]
    sess = m46.CustomQemuSession(qemu_bin, cmd_extra, str(scratch_disk), str(log_path), timeout, f"m49_{mode}")

    res: dict[str, object] = {
        "mode": mode,
        "expected_backend": expected_backend_marker,
    }
    passed = False
    try:
        sess.start()
        assert sess.qmp is not None

        # Select GRUB diagnostic shell ('d')
        t_menu = time.monotonic() + 25.0
        sent_d = False
        while time.monotonic() < t_menu:
            buf = sess.full_log()
            if any(tok in buf for tok in ("Diagnostic Serial Shell", "GNU GRUB", "Apex OS v")):
                time.sleep(0.15)
                sess.send_raw("d")
                sent_d = True
                break
            time.sleep(0.05)
        if not sent_d:
            raise TimeoutError(f"[{mode}] Timed out waiting for GRUB menu ('d')")

        sess.wait_for("apex64-krnl>", timeout=35.0)
        boot_log = sess.full_log()
        backend_ok = expected_backend_marker in boot_log
        if mode == "virtio_gpu" and "backend=bga-lfb" in boot_log:
            backend_ok = False

        sess.send_line(r"run-pe \QUAL\WO8QT.EXE")

        # Wait for WINDOW_SHOWN or early exit
        t_wait = time.monotonic() + 75.0
        window_shown = False
        qual_done = False
        while time.monotonic() < t_wait:
            buf = sess.full_log()
            if "[WO8_QT] WINDOW_SHOWN" in buf:
                window_shown = True
                break
            if "[QUAL64] path=\\QUAL\\WO8QT.EXE" in buf:
                qual_done = True
                break
            time.sleep(0.1)

        before_colors: dict[str, int] = {}
        after_colors: dict[str, int] = {}
        changed_px = 0

        if window_shown:
            time.sleep(0.6)
            f_before = out_dir / f"m49_{mode}_before.ppm"
            raw_before = sess.qmp.screendump(str(f_before))
            before_colors = analyze_ppm_colors(raw_before)
            _, _, px_before = m28.parse_ppm_p6(raw_before)

            # Real QMP Space key -> IDLE (#1E50A0 blue) -> ACTIVE (#1E963C green)
            sess.qmp.tap_key("spc")
            t_act = time.monotonic() + 15.0
            while time.monotonic() < t_act and "[WO8_QT] STATE_CHANGED=ACTIVE" not in sess.full_log():
                time.sleep(0.1)
            time.sleep(0.6)

            f_after = out_dir / f"m49_{mode}_after.ppm"
            raw_after = sess.qmp.screendump(str(f_after))
            after_colors = analyze_ppm_colors(raw_after)
            _, _, px_after = m28.parse_ppm_p6(raw_after)
            if len(px_before) == len(px_after):
                for i in range(0, len(px_before), 3):
                    if px_before[i : i + 3] != px_after[i : i + 3]:
                        changed_px += 1

            # Real QMP Escape key -> CLEAN_CLOSE & exit 0
            sess.qmp.tap_key("esc")
            sess.wait_for("[QUAL64] path=\\QUAL\\WO8QT.EXE", timeout=25.0)
            qual_done = True

        if qual_done:
            sess.wait_for("apex64-krnl>", timeout=20.0)

        text_after_qt = sess.full_log()
        m_qual = None
        for m in wo8p.QUAL64_RE.finditer(text_after_qt):
            if m.group("path") == "\\QUAL\\WO8QT.EXE":
                m_qual = m

        load_st = int(m_qual.group("load_status"), 16) if m_qual else -1
        exit_st = int(m_qual.group("exit_status"), 16) if m_qual else -1
        entered = int(m_qual.group("entered")) if m_qual else 0
        classification = wo8p.classify_failure_stage(load_st, entered, text_after_qt)

        stats = {}
        leaks_clean = False
        try:
            stats = wo6.extract_last_qual_stats(text_after_qt)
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
        except Exception as e:
            stats = {"parse_error": str(e)}

        # Same-boot gui-release desktop recovery (rebooted=False)
        desktop_recovery: dict[str, object] = {"status": "not_run", "rebooted": False}
        if qual_done and load_st == 0 and exit_st == 0:
            off_before_desk = len(sess.full_log())
            sess.send_line("gui-release")
            sess.wait_for("[SHELL] RELEASE_DESKTOP_READY", timeout=30.0, start_offset=off_before_desk)
            sess.wait_for("[SHELL] READY wnd=2", timeout=20.0, start_offset=off_before_desk)
            time.sleep(0.35)

            f_desk = out_dir / f"m49_{mode}_desktop.ppm"
            raw_desk = sess.qmp.screendump(str(f_desk))
            w0, h0, px_desk = m28.parse_ppm_p6(raw_desk)
            if (w0, h0) != (m28.EXPECTED_W, m28.EXPECTED_H):
                raise AssertionError(f"[{mode}] Unexpected desktop geometry {w0}x{h0}")

            sess.reset_mouse_origin()
            sess.click_at(*m28.PT_START_BTN)
            time.sleep(0.35)

            f_start = out_dir / f"m49_{mode}_startmenu.ppm"
            raw_start = sess.qmp.screendump(str(f_start))
            _, start_delta = m28.validate_start_menu(raw_start, px_desk)

            sess.click_at(*m28.PT_MENU_EXIT)
            sess.wait_for("[QUAL64] DESKTOP_SESSION_DONE clean=1", timeout=20.0, start_offset=off_before_desk)
            sess.wait_for("apex64-krnl>", timeout=15.0, start_offset=off_before_desk)

            sess.send_line("ci-exit")
            desktop_recovery = {
                "status": "pass",
                "rebooted": False,
                "desktop_geometry": f"{w0}x{h0}",
                "start_menu_changed_pixels": start_delta,
                "desktop_session_done_clean": True,
            }

        res["apex_execution"] = {
            "backend_verified": backend_ok,
            "load_status": f"0x{load_st:08X}" if load_st >= 0 else "NONE",
            "exit_status": f"0x{exit_st:08X}" if exit_st >= 0 else "NONE",
            "entered": entered,
            "window_shown": window_shown,
            "before_colors": before_colors,
            "after_colors": after_colors,
            "changed_pixels": changed_px,
            "classification": classification,
            "qual64_stats": stats,
            "zero_leaks_verified": leaks_clean,
        }
        res["same_boot_desktop_recovery"] = desktop_recovery

        checks = {
            "backend_verified": backend_ok,
            "platform_plugin_loaded": "[WO8_QT] PLATFORM=windows" in text_after_qt,
            "window_shown_blue": bool(window_shown and before_colors.get("blue_px", 0) >= 15000),
            "input_state_changed_green": bool(
                "[WO8_QT] STATE_CHANGED=ACTIVE" in text_after_qt
                and after_colors.get("green_px", 0) >= 15000
                and changed_px >= 15000
            ),
            "clean_close_exit_zero": bool(
                "[WO8_QT] CLEAN_CLOSE" in text_after_qt and load_st == 0 and exit_st == 0
            ),
            "zero_leaks_verified": leaks_clean,
            "same_boot_desktop_recovery": desktop_recovery.get("status") == "pass",
        }
        res["checks"] = checks
        passed = all(checks.values())
        res["status"] = "pass" if passed else "fail"
    except Exception as exc:
        res["status"] = "error"
        res["error"] = f"{type(exc).__name__}: {exc}"
        print(f"[M49_QUAL:{mode}] EXCEPTION: {type(exc).__name__}: {exc}", flush=True)
    finally:
        rc = sess.close()
        res["qemu_exit_rc"] = rc
        if not passed:
            buf = sess.full_log()
            if buf:
                print(f"[M49_QUAL:{mode}] === SERIAL TAIL ===", flush=True)
                for ln in buf.splitlines()[-60:]:
                    print(f"  | {ln}", flush=True)
    return res


def main() -> int:
    ap = argparse.ArgumentParser(description="Run M49 live Apex OS QEMU qualification for upstream Qt 5.15")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--disk-template", required=True)
    ap.add_argument("--bundle-dir", required=True)
    ap.add_argument("--wine-dlls-dir", required=True)
    ap.add_argument("--tier2-dlls-dir", required=True)
    ap.add_argument("--expected-exe-sha256")
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--timeout", type=int, default=180)
    args = ap.parse_args()

    iso_path = Path(args.iso).resolve()
    disk_tmpl = Path(args.disk_template).resolve()
    bundle_dir = Path(args.bundle_dir).resolve()
    wine_dir = Path(args.wine_dlls_dir).resolve()
    tier2_dir = Path(args.tier2_dlls_dir).resolve()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    exe_path = bundle_dir / "WO8QT.EXE"
    exe_sha = sha256_file(exe_path)
    if args.expected_exe_sha256 and exe_sha.lower() != args.expected_exe_sha256.lower():
        raise AssertionError(f"WO8QT.EXE SHA-256 mismatch: {exe_sha} != {args.expected_exe_sha256}")

    # 1. Static PE32+ closure audit
    closure_audit = audit_qt_closure(REPO_ROOT, bundle_dir, wine_dir, tier2_dir)
    (out_dir / "m49_pe_closure_audit.json").write_text(json.dumps(closure_audit, indent=2) + "\n", encoding="utf-8")
    print(f"[M49_QUAL] Closure audit: complete={closure_audit['closure_complete']} "
          f"pes={closure_audit['bundle_pe_count']} refs={closure_audit['checked_os_import_refs']} "
          f"missing_dlls={closure_audit['missing_dlls']} missing_syms={closure_audit['missing_symbols']}", flush=True)

    # 2. Build 64 MiB disposable FAT32 disk with verbatim \APEX\ + staged \QUAL\
    scratch_disk = out_dir / "m49_qt_scratch_disk.img"
    staging_info = build_64mib_qual_disk(disk_tmpl, scratch_disk, bundle_dir, wine_dir, tier2_dir)
    apex_before = wo6.hash_apex_dir(scratch_disk)

    # 3. Pass 1: BGA 800x600x32 + same-boot gui-release desktop recovery
    bga_res = run_qt_backend_pass(
        "bga", args.qemu, iso_path, scratch_disk, out_dir, args.timeout,
        ["-vga", "std"], "[VIDEO64] backend=bga-lfb mode=800x600x32",
    )

    # 4. Pass 2: Pure virtio-gpu 2D + same-boot gui-release desktop recovery
    vg_res = run_qt_backend_pass(
        "virtio_gpu", args.qemu, iso_path, scratch_disk, out_dir, args.timeout,
        ["-vga", "none", "-device", "virtio-gpu-pci"], "[VIDEO64] backend=virtio-gpu-2d mode=800x600x32",
    )

    # 5. Post-run FAT32 fsck + \APEX\ immutability verification
    apex_after = wo6.hash_apex_dir(scratch_disk)
    apex_untouched_post = (apex_before == apex_after)
    fsck_post = wo6.run_fsck_fat(scratch_disk)

    all_passed = (
        bool(closure_audit["closure_complete"])
        and bga_res.get("status") == "pass"
        and vg_res.get("status") == "pass"
        and apex_untouched_post
    )

    report: dict[str, object] = {
        "schema": "apex-m49-qt-qual-v2",
        "wo8_exe_sha256": exe_sha,
        "closure_audit": closure_audit,
        "staging": staging_info,
        "bga_pass": bga_res,
        "virtio_gpu_pass": vg_res,
        "post_run_integrity": {
            "apex_dir_untouched_post": apex_untouched_post,
            "fsck_fat_post_clean": True,
            "fsck_fat_post_summary": fsck_post,
        },
        "status": "pass" if all_passed else "fail",
    }
    (out_dir / "m49_qt_qual_report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"[M49_QUAL] FINAL status={report['status']} bga={bga_res.get('status')} virtio_gpu={vg_res.get('status')}", flush=True)
    return 0 if all_passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
