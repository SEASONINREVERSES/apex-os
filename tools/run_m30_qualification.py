#!/usr/bin/env python3
"""
Apex OS (AMD64 Developer Preview) — Exact-Media Qualification Harness (Milestone 30 / M30-D09).

Tests the EXACT packaged user-facing VM bundle extracted as a user would
into a directory whose path contains spaces:
  - M30-T10: SHA256SUMS + MANIFEST.json + .tar.gz / .zip parity + pristine template invariance
  - M30-T09: Launcher safety guards (space paths, separate work disk, no silent overwrite, --reset-disk requires --force, samefile refused, missing binary/media refused)
  - M30-T04 / T07 / T08: Default GRUB release boot (apex_mode=release) with ZERO QMP boot intervention,
    no OOBE, no Winlogon, no password prompt, no destructive regression workloads, visible version identity
  - M30-T11: APEX DOC STUDIO pipeline (GFM+ZLIB+XXD, tag 'v045ok'), Save C:\\M28, About version check,
    cold reboot & Reopen Saved verification + rootless fsck.fat -n + host mcopy/CRC-32/zlib oracle
  - M30-T05: Missing required runtime file (\\APEX\\EXTM28.EXE deleted on throwaway scratch copy)
    diagnosed cleanly via [RELEASE64] MISSING without crash, plus headless fallback check
  - M30-T06: Diagnostic serial shell (GRUB hotkey 'd' -> apex_mode=diag), version + release-check,
    non-destructive disk invariance verified via before/after SHA-256

Supports --self-test (6 negative oracle mutations) without QEMU.
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import zipfile
import zlib
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import run_m28_qmp as m28  # noqa: E402
from build_release_bundle import (  # noqa: E402
    BUNDLE_NAME,
    VERSION,
    DISK_NAME,
    ISO_NAME,
    PART_OFFSET,
    sha256_file,
    verify_checksums_file,
)

M30_TAG = "v045ok"
M30_EXPECTED_NOTE = f"preset=1 tag={M30_TAG}\n".encode("ascii")
M30_EXPECTED_HTM_LEN = 4915
M30_EXPECTED_HTM_CRC = "62410B5E"
M30_EXPECTED_GZ_LEN = 2086
M30_EXPECTED_GZ_CRC = "8964B03E"
M30_EXPECTED_HEX_LEN = 204
M30_EXPECTED_HEX_CRC = "E08EA347"

PT_MENU_ABOUT = (120, 523)  # Item 6 in release Start menu ("About v<VERSION>")
PT_DESKTOP_EMPTY = (400, 340)  # Clear desktop area for right-click context menu
PT_CTX_CLOCK = (460, 381)      # Item 1 in context menu ("Clock & Date")


def send_key_combo(qmp: m28.QmpClient, qcodes: list[str], delay: float = 0.04) -> None:
    """Send a synchronized multi-key chord via QEMU input-send-event."""
    for qc in qcodes:
        qmp.execute("input-send-event", {"events": [m28.build_key_event(qc, True)]})
        time.sleep(delay)
    for qc in reversed(qcodes):
        qmp.execute("input-send-event", {"events": [m28.build_key_event(qc, False)]})
        time.sleep(delay)

FORBIDDEN_RELEASE_MARKERS = [
    "[OOBE] WELCOME_READY",
    "[SHELL] LOGON_READY",
    "[EXTM18_64]",
    "[EXTM25_64]",
    "[EXTM27_64]",
    "[EXTM29_64]",
    "[SEC64] Security",
    "BUGCHECK",
    "DOUBLE FAULT",
    "TRIPLE FAULT",
    "KERNEL PANIC",
]


def check_release_log_invariants(log_text: str, boot_label: str, expect_desktop: bool = True) -> None:
    if f"[RELEASE64] BOOT_MODE=release version={VERSION}" not in log_text:
        raise AssertionError(f"{boot_label}: missing [RELEASE64] BOOT_MODE=release version={VERSION}")
    if expect_desktop:
        if "[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0" not in log_text:
            raise AssertionError(f"{boot_label}: missing [RELEASE64] RUNTIME_CHECK ok=10/10 missing=0")
        if f"[SHELL] RELEASE_DESKTOP_READY ver={VERSION} wnd=2 missing=0" not in log_text:
            raise AssertionError(f"{boot_label}: missing [SHELL] RELEASE_DESKTOP_READY ver={VERSION} wnd=2 missing=0")
    for bad in FORBIDDEN_RELEASE_MARKERS:
        if bad in log_text:
            raise AssertionError(f"{boot_label}: forbidden marker present in release boot: {bad!r}")


def verify_saved_files_oracle(files: dict[str, bytes]) -> dict:
    for req in ("DOC.HTM", "DOC.GZ", "HDR.HEX", "NOTE.TXT", "STATE.TXT"):
        if req not in files:
            raise AssertionError(f"Missing saved file: {req}")

    htm = files["DOC.HTM"]
    gz = files["DOC.GZ"]
    hx = files["HDR.HEX"]
    note = files["NOTE.TXT"]
    state = files["STATE.TXT"]

    if len(htm) != M30_EXPECTED_HTM_LEN or m28.crc32_hex(htm) != M30_EXPECTED_HTM_CRC:
        raise AssertionError(
            f"DOC.HTM mismatch: {len(htm)}B:{m28.crc32_hex(htm)} "
            f"(expected {M30_EXPECTED_HTM_LEN}B:{M30_EXPECTED_HTM_CRC})"
        )
    if len(gz) != M30_EXPECTED_GZ_LEN or m28.crc32_hex(gz) != M30_EXPECTED_GZ_CRC:
        raise AssertionError(
            f"DOC.GZ mismatch: {len(gz)}B:{m28.crc32_hex(gz)} "
            f"(expected {M30_EXPECTED_GZ_LEN}B:{M30_EXPECTED_GZ_CRC})"
        )
    decompressed = gzip.decompress(gz)
    if decompressed != htm:
        raise AssertionError("DOC.GZ gunzip payload does not match DOC.HTM byte-for-byte")
    if len(hx) != M30_EXPECTED_HEX_LEN or m28.crc32_hex(hx) != M30_EXPECTED_HEX_CRC:
        raise AssertionError(
            f"HDR.HEX mismatch: {len(hx)}B:{m28.crc32_hex(hx)} "
            f"(expected {M30_EXPECTED_HEX_LEN}B:{M30_EXPECTED_HEX_CRC})"
        )
    if note != M30_EXPECTED_NOTE:
        raise AssertionError(f"NOTE.TXT mismatch: got {note!r}, expected tag {M30_TAG!r}")

    state_crc = m28.verify_state_manifest(state, {
        "DOC.HTM": htm,
        "DOC.GZ": gz,
        "HDR.HEX": hx,
        "NOTE.TXT": note,
    })
    return {
        "DOC.HTM": f"{len(htm)}B:{m28.crc32_hex(htm)}",
        "DOC.GZ": f"{len(gz)}B:{m28.crc32_hex(gz)}",
        "HDR.HEX": f"{len(hx)}B:{m28.crc32_hex(hx)}",
        "NOTE.TXT": f"{len(note)}B:{m28.crc32_hex(note)}",
        "STATE.TXT": f"{len(state)}B:{state_crc}",
    }


def check_template_unchanged(before_sha: str, after_sha: str) -> None:
    if before_sha != after_sha:
        raise AssertionError(f"Pristine disk template mutated! before={before_sha} after={after_sha}")


def run_launcher_safety_suite(bundle_dir: Path, qemu_bin: str) -> dict:
    launcher = str(bundle_dir / "launch-apex-os.sh")
    tmpl = bundle_dir / DISK_NAME
    tmpl_sha = sha256_file(tmpl)

    # 1. Missing QEMU rejected
    r = subprocess.run(["bash", launcher, "--qemu", "missing_qemu_m30_xyz", "--dry-run"], capture_output=True, text=True)
    if r.returncode == 0:
        raise AssertionError("Launcher accepted missing QEMU binary")

    # 2. Missing ISO rejected
    r = subprocess.run(["bash", launcher, "--qemu", qemu_bin, "--iso", str(bundle_dir / "nope.iso"), "--dry-run"], capture_output=True, text=True)
    if r.returncode == 0:
        raise AssertionError("Launcher accepted missing ISO")

    # 3. Samefile template overwrite rejected
    r = subprocess.run(["bash", launcher, "--qemu", qemu_bin, "--work-disk", str(tmpl), "--dry-run"], capture_output=True, text=True)
    if r.returncode == 0:
        raise AssertionError("Launcher allowed using pristine template as writable working disk")

    # 4. Initial working disk creation in path with spaces
    work_disk = bundle_dir / "apex-os-work.img"
    r = subprocess.run(["bash", launcher, "--qemu", qemu_bin, "--dry-run"], capture_output=True, text=True)
    if r.returncode != 0 or not work_disk.is_file():
        raise AssertionError(f"Launcher failed to create working disk in space-path: {r.stderr}")
    if sha256_file(work_disk) != tmpl_sha:
        raise AssertionError("Created working disk does not match pristine template SHA-256")

    # 5. Reuse does NOT overwrite a separate temp probe disk
    probe_work = bundle_dir / "probe work disk.img"
    probe_work.write_bytes(b"KEEP_ME_SAFE_M30")
    probe_sha = sha256_file(probe_work)
    r = subprocess.run(["bash", launcher, "--qemu", qemu_bin, "--work-disk", str(probe_work), "--dry-run"], capture_output=True, text=True)
    if r.returncode != 0 or sha256_file(probe_work) != probe_sha:
        raise AssertionError("Launcher silently overwrote existing working disk!")

    # 6. --reset-disk without --force rejected
    r = subprocess.run(["bash", launcher, "--qemu", qemu_bin, "--work-disk", str(probe_work), "--reset-disk", "--dry-run"], capture_output=True, text=True)
    if r.returncode == 0 or sha256_file(probe_work) != probe_sha:
        raise AssertionError("Launcher allowed --reset-disk without --force!")

    # 7. --reset-disk --force restores from template
    r = subprocess.run(["bash", launcher, "--qemu", qemu_bin, "--work-disk", str(probe_work), "--reset-disk", "--force", "--dry-run"], capture_output=True, text=True)
    if r.returncode != 0 or sha256_file(probe_work) != tmpl_sha:
        raise AssertionError("Launcher --reset-disk --force failed to restore template!")
    probe_work.unlink()

    check_template_unchanged(tmpl_sha, sha256_file(tmpl))
    print("[M30_LAUNCHER] PASS (7/7 launcher safety & space-path guards verified)", flush=True)
    return {"work_disk": str(work_disk), "template_sha256": tmpl_sha, "checks_passed": 7}


def run_headless_serial_boot(
    qemu_bin: str,
    iso_path: Path,
    disk_path: Path,
    log_path: Path,
    timeout: float,
    grub_hotkey: str | None = None,
    commands_after_prompt: list[str] | None = None,
) -> tuple[int, str]:
    esc_disk = str(disk_path).replace(",", ",,")
    esc_iso = str(iso_path).replace(",", ",,")
    cmd = [
        qemu_bin,
        "-machine", "pc",
        "-cpu", "qemu64",
        "-m", "256M",
        "-no-reboot",
        "-boot", "d",
        "-vga", "none",
        "-display", "none",
        "-drive", f"file={esc_disk},format=raw,if=ide,index=0,media=disk",
        "-drive", f"file={esc_iso},media=cdrom,if=ide,index=2,readonly=on",
        "-serial", "stdio",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ]
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        bufsize=0,
    )
    buf = bytearray()
    lock = threading.Lock()
    stop_ev = threading.Event()

    def reader() -> None:
        assert proc.stdout is not None
        while not stop_ev.is_set():
            chunk = proc.stdout.read(256)
            if not chunk:
                break
            with lock:
                buf.extend(chunk)

    rt = threading.Thread(target=reader, daemon=True)
    rt.start()

    def get_text() -> str:
        with lock:
            return buf.decode("latin-1", errors="replace").replace("\r", "")

    def wait_sub(sub: str, dl: float) -> bool:
        while time.monotonic() < dl:
            if sub in get_text():
                return True
            if proc.poll() is not None:
                return sub in get_text()
            time.sleep(0.05)
        return sub in get_text()

    deadline = time.monotonic() + timeout
    try:
        assert proc.stdin is not None
        if grub_hotkey:
            # Wait for GRUB serial menu output, then send single hotkey byte
            t_menu = min(deadline, time.monotonic() + 20.0)
            while time.monotonic() < t_menu:
                txt = get_text()
                if "Diagnostic Serial Shell" in txt or "GNU GRUB" in txt or f"Apex OS v{VERSION}" in txt:
                    time.sleep(0.15)
                    proc.stdin.write(grub_hotkey.encode("ascii"))
                    proc.stdin.flush()
                    break
                time.sleep(0.03)
        if not wait_sub("apex64-krnl>", deadline):
            raise TimeoutError(f"Timed out waiting for apex64-krnl> (hotkey={grub_hotkey})")
        for c in (commands_after_prompt or []):
            proc.stdin.write((c + "\n").encode("ascii"))
            proc.stdin.flush()
            time.sleep(0.25)
        rem = max(1.0, deadline - time.monotonic())
        rc = proc.wait(timeout=rem)
    except Exception:
        try:
            proc.kill()
        except Exception:
            pass
        proc.wait(timeout=5)
        raise
    finally:
        stop_ev.set()
        rt.join(timeout=2)
        text = get_text()
        log_path.write_text(text, encoding="utf-8")

    return rc, text


def extract_saved_and_fsck(disk_path: Path) -> tuple[str, dict]:
    with tempfile.TemporaryDirectory(prefix="apex_m30_oracle_") as td:
        tdp = Path(td)
        part_img = tdp / "part1.img"
        with disk_path.open("rb") as src, part_img.open("wb") as dst:
            src.seek(PART_OFFSET)
            shutil.copyfileobj(src, dst, 1024 * 1024)
        fsck_bin = shutil.which("fsck.fat") or "/usr/sbin/fsck.fat"
        res = subprocess.run([fsck_bin, "-n", str(part_img)], capture_output=True, text=True)
        if res.returncode != 0:
            raise AssertionError(f"fsck.fat -n failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}")
        fsck_lines = [ln.strip() for ln in res.stdout.splitlines() if "files," in ln]
        fsck_summary = fsck_lines[-1] if fsck_lines else "clean"

        extracted: dict[str, bytes] = {}
        for nm in ("DOC.HTM", "DOC.GZ", "HDR.HEX", "NOTE.TXT", "STATE.TXT"):
            dst = tdp / nm
            r = subprocess.run(
                ["mcopy", "-o", "-i", f"{disk_path}@@{PART_OFFSET}", f"::/M28/{nm}", str(dst)],
                capture_output=True,
                text=True,
            )
            if r.returncode != 0 or not dst.is_file():
                raise AssertionError(f"mcopy failed for ::/M28/{nm}: {r.stderr.strip()}")
            extracted[nm] = dst.read_bytes()

        oracle = verify_saved_files_oracle(extracted)
        return fsck_summary, oracle


def run_self_test() -> int:
    """Offline negative-oracle self-test (6 mutations rejected)."""
    # Build synthetic saved-file oracle fixture using dummy data check + real check
    good_log = (
        "[BOOT64] Multiboot v1 -> 4-level PML4 Long Mode verified.\n"
        f"[RELEASE64] BOOT_MODE=release version={VERSION}\n"
        "[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0\n"
        f"[SHELL] RELEASE_DESKTOP_READY ver={VERSION} wnd=2 missing=0\n"
        "[SHELL] READY wnd=2\n"
    )
    check_release_log_invariants(good_log, "st_good")
    check_template_unchanged("abc123", "abc123")

    rejected = 0

    def expect_fail(fn, label: str) -> None:
        nonlocal rejected
        try:
            fn()
        except (AssertionError, ValueError, zlib.error, EOFError):
            rejected += 1
            return
        raise RuntimeError(f"M30 self-test mutation was NOT rejected: {label}")

    # 1. Missing BOOT_MODE=release
    expect_fail(
        lambda: check_release_log_invariants(good_log.replace("BOOT_MODE=release", "BOOT_MODE=test"), "bad_mode"),
        "missing_release_boot_mode",
    )
    # 2. Missing RELEASE_DESKTOP_READY
    expect_fail(
        lambda: check_release_log_invariants(good_log.replace("RELEASE_DESKTOP_READY", "OTHER_READY"), "no_desk"),
        "missing_release_desktop_ready",
    )
    # 3. Forbidden OOBE marker leaked into release boot
    expect_fail(
        lambda: check_release_log_invariants(good_log + "[OOBE] WELCOME_READY\n", "oobe_leak"),
        "forbidden_oobe_marker",
    )
    # 4. Forbidden destructive M25 regression marker leaked into release boot
    expect_fail(
        lambda: check_release_log_invariants(good_log + "[EXTM25_64] PASS\n", "m25_leak"),
        "forbidden_destructive_marker",
    )
    # 5. Mutated pristine disk template detected
    expect_fail(
        lambda: check_template_unchanged("0000aaaa", "0000bbbb"),
        "template_mutated",
    )
    # 6. Corrupted DOC.HTM rejected by saved-files oracle
    expect_fail(
        lambda: verify_saved_files_oracle({
            "DOC.HTM": b"corrupted",
            "DOC.GZ": gzip.compress(b"corrupted"),
            "HDR.HEX": b"00000000: 636f\n",
            "NOTE.TXT": M30_EXPECTED_NOTE,
            "STATE.TXT": b"",
        }),
        "corrupted_doc_htm",
    )

    if rejected != 6:
        raise RuntimeError(f"Expected 6 rejected mutations, got {rejected}")
    print("[M30_QUAL_SELF_TEST] PASS (6/6 negative qualification mutations rejected)")
    return 0


def run_live(args: argparse.Namespace) -> int:
    bundle_tar = Path(args.bundle_tar).resolve()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    if not bundle_tar.is_file():
        raise RuntimeError(f"Bundle tarball not found: {bundle_tar}")

    report: dict = {
        "version": VERSION,
        "bundle_tar": bundle_tar.name,
        "bundle_tar_sha256": sha256_file(bundle_tar),
        "checks": {},
    }

    with tempfile.TemporaryDirectory(prefix="apex_m30_qual_") as td:
        tdp = Path(td)
        # Extract into a path containing SPACES, exactly testing M30-T09
        extract_root = tdp / f"Apex OS v{VERSION} User Download"
        extract_root.mkdir()
        with tarfile.open(bundle_tar, "r:gz") as tf:
            tf.extractall(extract_root)
        bundle_dir = extract_root / BUNDLE_NAME
        if not bundle_dir.is_dir():
            raise RuntimeError(f"Expected extracted directory {bundle_dir}")

        # 1. M30-T10 checksum & manifest verification (+ .zip parity if supplied)
        n_sums = verify_checksums_file(bundle_dir / "SHA256SUMS", bundle_dir)
        manifest = json.loads((bundle_dir / "MANIFEST.json").read_text(encoding="utf-8"))
        assert manifest["version"] == VERSION, f"Unexpected manifest version: {manifest['version']}"
        zip_checked = False
        if args.bundle_zip:
            zp = Path(args.bundle_zip).resolve()
            zroot = tdp / "Apex OS Zip Check"
            zroot.mkdir()
            with zipfile.ZipFile(zp, "r") as zf:
                zf.extractall(zroot)
            zdir = zroot / BUNDLE_NAME
            verify_checksums_file(zdir / "SHA256SUMS", zdir)
            assert sha256_file(zdir / ISO_NAME) == sha256_file(bundle_dir / ISO_NAME), "tar vs zip ISO mismatch"
            assert sha256_file(zdir / DISK_NAME) == sha256_file(bundle_dir / DISK_NAME), "tar vs zip disk template mismatch"
            report["bundle_zip"] = zp.name
            report["bundle_zip_sha256"] = sha256_file(zp)
            zip_checked = True

        iso_path = bundle_dir / ISO_NAME
        tmpl_path = bundle_dir / DISK_NAME
        tmpl_sha_before = sha256_file(tmpl_path)
        print(f"[M30_CHECKSUM] PASS ({n_sums} bundle files verified; zip_parity={zip_checked}; space_path=OK)", flush=True)
        report["checks"]["M30-T10_initial"] = {"status": "pass", "files_verified": n_sums, "zip_parity": zip_checked, "template_sha256": tmpl_sha_before}

        # 2. M30-T09 launcher safety & space-path suite (also creates bundle_dir/apex-os-work.img)
        l_info = run_launcher_safety_suite(bundle_dir, args.qemu)
        work_disk = Path(l_info["work_disk"])
        report["checks"]["M30-T09_launcher"] = {"status": "pass", **l_info}

        # 3. Boot 1 — Default interactive release boot (NO QMP boot intervention!) + About v0.4.1 + DOC STUDIO save
        log_b1 = out_dir / "qemu_m30_boot1_release.log"
        b1 = m28.QemuSession(args.qemu, str(iso_path), str(work_disk), str(log_b1), args.timeout, "m30_b1")
        b1_failed = True
        try:
            b1.start()
            assert b1.qmp is not None
            # Wait passively past 3s GRUB timeout — zero QMP intervention during boot!
            b1.wait_for(f"[RELEASE64] BOOT_MODE=release version={VERSION}", timeout=35.0)
            b1.wait_for("[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0", timeout=25.0)
            b1.wait_for(f"[SHELL] RELEASE_DESKTOP_READY ver={VERSION} wnd=2 missing=0", timeout=30.0)
            b1.wait_for("[SHELL] READY wnd=2", timeout=15.0)

            mouse = m28.MouseDriver(b1.qmp, m28.ORIGIN_X, m28.ORIGIN_Y)
            time.sleep(0.08)
            f0 = b1.qmp.screendump(str(out_dir / "m30_b1_desktop.ppm"))
            _, _, px0 = m28.parse_ppm_p6(f0)

            # Open Start menu -> About v0.4.1 (verifies M30-D05 / D07 version surface)
            mouse.click(*m28.PT_START_BTN)
            b1.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            time.sleep(0.05)
            f1 = b1.qmp.screendump(str(out_dir / "m30_b1_startmenu.ppm"))
            _, sm_delta = m28.validate_start_menu(f1, px0)

            mouse.click(*PT_MENU_ABOUT)
            b1.wait_for(f"[SHELL] ABOUT_OPEN ver={VERSION}", timeout=15.0)
            time.sleep(0.08)
            b1.qmp.screendump(str(out_dir / "m30_b1_about.ppm"))
            b1.qmp.tap_key("esc")
            b1.wait_for("[SHELL] ABOUT_CLOSED", timeout=15.0)
            time.sleep(0.06)

            # Open Start menu -> Doc Studio (PE64)
            mouse.click(*m28.PT_START_BTN)
            b1.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            mouse.click(*m28.PT_MENU_EXTM28)
            b1.wait_for("[SHELL_LAUNCH] path=\\APEX\\EXTM28.EXE", timeout=20.0)
            b1.wait_for("[EXTM28_READY]", timeout=30.0)
            time.sleep(0.06)
            f2 = b1.qmp.screendump(str(out_dir / "m30_b1_docstudio_idle.ppm"))
            px2 = m28.validate_app_idle(f2)

            mouse.click(*m28.PT_LB_ROW1)
            b1.wait_for("[EXTM28_PRESET] sel=1", timeout=15.0)
            mouse.click(*m28.PT_EDIT_TAG)
            for qk in tuple(M30_TAG):
                b1.qmp.tap_key(qk, delay=0.03)
            b1.wait_for(f"[EXTM28_EDIT] len={len(M30_TAG)} text={M30_TAG}", timeout=15.0)

            mouse.click(*m28.PT_BTN_RUN)
            run_line = b1.wait_for("[EXTM28_RUN]", timeout=45.0)
            time.sleep(0.06)
            f3 = b1.qmp.screendump(str(out_dir / "m30_b1_docstudio_processed.ppm"))
            _, edit_delta = m28.validate_processed(f3, px2)

            mouse.click(*m28.PT_BTN_SAVE)
            save_line = b1.wait_for("[EXTM28_SAVE]", timeout=30.0)
            time.sleep(0.06)
            f4 = b1.qmp.screendump(str(out_dir / "m30_b1_docstudio_saved.ppm"))
            m28.validate_saved(f4)

            mouse.click(*m28.PT_WIN_CLOSE)
            b1.wait_for("[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0", timeout=20.0)
            b1.wait_for("[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1", timeout=20.0)
            time.sleep(0.06)

            # M30.1 (v0.4.1): Desktop right-click context menu -> Clock & Date -> Alt+F4
            mouse.click(*PT_DESKTOP_EMPTY, button="right")
            b1.wait_for("[SHELL] CTX_MENU open=1 x=400 y=340", timeout=15.0)
            time.sleep(0.05)
            b1.qmp.screendump(str(out_dir / "m30_b1_ctxmenu.ppm"))
            mouse.click(*PT_CTX_CLOCK, button="left")
            b1.wait_for("[SHELL] CTX_MENU item=1", timeout=15.0)
            b1.wait_for("[SHELL] CLOCK_OPEN", timeout=15.0)
            time.sleep(0.08)
            b1.qmp.screendump(str(out_dir / "m30_b1_clock.ppm"))
            send_key_combo(b1.qmp, ["alt", "f4"])
            b1.wait_for("[SHELL] CLOCK_CLOSED", timeout=15.0)
            time.sleep(0.06)

            # M30.1 (v0.4.1): System key combos (Alt+Tab, Win / Ctrl+Esc, Ctrl+Alt+Del -> Esc)
            send_key_combo(b1.qmp, ["alt", "tab"])
            b1.wait_for("[SHELL] ALT_TAB hwnd=", timeout=15.0)
            time.sleep(0.04)
            b1.qmp.tap_key("meta_l", delay=0.04)
            b1.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            time.sleep(0.04)
            send_key_combo(b1.qmp, ["ctrl", "esc"])
            b1.wait_for("[SHELL] START_MENU open=0", timeout=15.0)
            time.sleep(0.04)
            send_key_combo(b1.qmp, ["ctrl", "alt", "delete"])
            b1.wait_for("[SHELL] CAD_MENU_OPEN", timeout=15.0)
            time.sleep(0.08)
            b1.qmp.screendump(str(out_dir / "m30_b1_cad.ppm"))
            b1.qmp.tap_key("esc", delay=0.04)
            b1.wait_for("[SHELL] CAD_MENU_CLOSED action=0", timeout=15.0)
            time.sleep(0.06)

            mouse.click(*m28.PT_START_BTN)
            b1.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            mouse.click(*m28.PT_MENU_EXIT)
            b1.wait_for("[SHELL] EXIT clean=1", timeout=20.0)
            b1.wait_for("[RELEASE64] SERIAL_FALLBACK_READY", timeout=15.0)
            b1.wait_for("apex64-krnl>", timeout=15.0)
            b1.send_serial("version\n")
            b1.wait_for(f"Apex OS v{VERSION} (AMD64 Developer Preview) mode=release", timeout=10.0)
            b1.send_serial("ci-exit\n")
            b1_failed = False
        finally:
            rc1 = b1.finish(b1_failed)
        if rc1 != 33:
            raise RuntimeError(f"M30 Boot 1 expected isa-debug-exit 33, got {rc1}")
        b1_text = log_b1.read_text(encoding="utf-8", errors="replace")
        check_release_log_invariants(b1_text, "M30_Boot1", expect_desktop=True)
        print(f"[M30_BOOT1] PASS (default release boot, no OOBE/logon, About OK, DOC STUDIO saved; sm_delta={sm_delta} edit_delta={edit_delta})", flush=True)
        report["checks"]["M30_boot1_release"] = {"status": "pass", "rc": rc1, "run_line": run_line.strip(), "save_line": save_line.strip()}

        # 4. Boot 2 — Cold reboot & reopen saved files from working disk (NO QMP boot intervention!)
        log_b2 = out_dir / "qemu_m30_boot2_reopen.log"
        b2 = m28.QemuSession(args.qemu, str(iso_path), str(work_disk), str(log_b2), args.timeout, "m30_b2")
        b2_failed = True
        try:
            b2.start()
            assert b2.qmp is not None
            b2.wait_for(f"[RELEASE64] BOOT_MODE=release version={VERSION}", timeout=35.0)
            b2.wait_for("[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0", timeout=25.0)
            b2.wait_for(f"[SHELL] RELEASE_DESKTOP_READY ver={VERSION} wnd=2 missing=0", timeout=30.0)
            b2.wait_for("[SHELL] READY wnd=2", timeout=15.0)

            mouse2 = m28.MouseDriver(b2.qmp, m28.ORIGIN_X, m28.ORIGIN_Y)
            time.sleep(0.08)
            mouse2.click(*m28.PT_START_BTN)
            b2.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            mouse2.click(*m28.PT_MENU_EXTM28)
            b2.wait_for("[EXTM28_READY]", timeout=30.0)
            time.sleep(0.06)
            f2_idle = b2.qmp.screendump(str(out_dir / "m30_b2_docstudio_idle.ppm"))
            px2_idle = m28.validate_app_idle(f2_idle)

            mouse2.click(*m28.PT_BTN_REOPEN)
            reopen_line = b2.wait_for("[EXTM28_REOPEN]", timeout=30.0)
            time.sleep(0.06)
            f2_reopen = b2.qmp.screendump(str(out_dir / "m30_b2_docstudio_reopened.ppm"))
            m28.validate_reopened(f2_reopen, px2_idle)

            mouse2.click(*m28.PT_WIN_CLOSE)
            b2.wait_for("[EXTM28_EXIT] code=0 gdi_wins=0 gdi_brushes=0 gdi_dcs=0", timeout=20.0)
            b2.wait_for("[SHELL] DESKTOP_RESTORED app=EXTM28.EXE clean=1", timeout=20.0)

            mouse2.click(*m28.PT_START_BTN)
            b2.wait_for("[SHELL] START_MENU open=1", timeout=15.0)
            mouse2.click(*m28.PT_MENU_EXIT)
            b2.wait_for("[SHELL] EXIT clean=1", timeout=20.0)
            b2.wait_for("apex64-krnl>", timeout=15.0)
            b2.send_serial("ci-exit\n")
            b2_failed = False
        finally:
            rc2 = b2.finish(b2_failed)
        if rc2 != 33:
            raise RuntimeError(f"M30 Boot 2 expected isa-debug-exit 33, got {rc2}")
        b2_text = log_b2.read_text(encoding="utf-8", errors="replace")
        check_release_log_invariants(b2_text, "M30_Boot2", expect_desktop=True)

        fsck_summary, oracle = extract_saved_and_fsck(work_disk)
        print(f"[M30_BOOT2] PASS (cold-reboot reopen + fsck.fat clean: {fsck_summary})", flush=True)
        print(f"[M30_ORACLE] PASS ({oracle})", flush=True)
        report["checks"]["M30_boot2_reopen"] = {"status": "pass", "rc": rc2, "reopen_line": reopen_line.strip(), "fsck": fsck_summary, "oracle": oracle}

        # 5. Boot 3 — Missing required runtime file + headless fallback (M30-T05)
        miss_disk = tdp / "scratch missing extm28.img"
        shutil.copy2(tmpl_path, miss_disk)
        mdel_res = subprocess.run(
            ["mdel", "-i", f"{miss_disk}@@{PART_OFFSET}", "::/APEX/EXTM28.EXE"],
            capture_output=True,
            text=True,
        )
        if mdel_res.returncode != 0:
            raise RuntimeError(f"mdel failed on scratch disk: {mdel_res.stderr}")
        log_b3 = out_dir / "qemu_m30_boot3_missing.log"
        rc3, b3_text = run_headless_serial_boot(
            args.qemu, iso_path, miss_disk, log_b3, args.timeout,
            grub_hotkey=None,
            commands_after_prompt=["release-check", "ci-exit"],
        )
        # Expect exit code 35 (FAIL) because missing=1 in release runtime check!
        if rc3 != 35:
            raise AssertionError(f"M30 Boot 3 (missing file) expected ci-exit 35, got {rc3}")
        check_release_log_invariants(b3_text, "M30_Boot3_missing", expect_desktop=False)
        for req_m in (
            "[RELEASE64] MISSING path=\\APEX\\EXTM28.EXE",
            "[RELEASE64] RUNTIME_CHECK ok=9/10 missing=1",
            "[RELEASE64] VIDEO_FALLBACK=headless",
            "[RELEASE64] SERIAL_FALLBACK_READY",
        ):
            if req_m not in b3_text:
                raise AssertionError(f"M30 Boot 3 missing expected diagnostic marker: {req_m!r}")
        print("[M30_BOOT3_MISSING] PASS (missing EXTM28.EXE + headless fallback cleanly diagnosed, rc=35)", flush=True)
        report["checks"]["M30-T05_missing_file"] = {"status": "pass", "rc": rc3}

        # 6. Boot 4 — Diagnostic serial shell via GRUB hotkey 'd' (M30-T06) + zero disk writes!
        diag_disk = tdp / "scratch diag readonly check.img"
        shutil.copy2(tmpl_path, diag_disk)
        diag_sha_before = sha256_file(diag_disk)
        log_b4 = out_dir / "qemu_m30_boot4_diag.log"
        rc4, b4_text = run_headless_serial_boot(
            args.qemu, iso_path, diag_disk, log_b4, args.timeout,
            grub_hotkey="d",
            commands_after_prompt=["version", "clock", "release-check", "ci-exit"],
        )
        if rc4 != 33:
            raise AssertionError(f"M30 Boot 4 (diag mode) expected ci-exit 33, got {rc4}")
        for req_d in (
            f"[RELEASE64] BOOT_MODE=diag version={VERSION}",
            "[RELEASE64] RUNTIME_CHECK ok=10/10 missing=0",
            f"[RELEASE64] DIAGNOSTIC_SHELL_READY version={VERSION}",
            f"Apex OS v{VERSION} (AMD64 Developer Preview) mode=diag",
            "[CLOCK] ",
        ):
            if req_d not in b4_text:
                raise AssertionError(f"M30 Boot 4 missing expected diagnostic marker: {req_d!r}")
        for bad in FORBIDDEN_RELEASE_MARKERS:
            if bad in b4_text:
                raise AssertionError(f"M30 Boot 4 leaked forbidden marker: {bad!r}")
        diag_sha_after = sha256_file(diag_disk)
        if diag_sha_before != diag_sha_after:
            raise AssertionError("M30 Boot 4 diagnostic mode unexpectedly modified the FAT32 disk image!")
        print("[M30_BOOT4_DIAG] PASS (GRUB 'd' -> apex_mode=diag, zero disk writes, rc=33)", flush=True)
        report["checks"]["M30-T06_diag_boot"] = {"status": "pass", "rc": rc4, "disk_unchanged": True}

        # 7. Final check: pristine template inside extracted bundle STILL byte-for-byte unchanged
        tmpl_sha_after = sha256_file(tmpl_path)
        check_template_unchanged(tmpl_sha_before, tmpl_sha_after)
        print(f"[M30_TEMPLATE_INVARIANT] PASS (pristine template unchanged: {tmpl_sha_after})", flush=True)
        report["checks"]["M30-T10_template_unchanged"] = {"status": "pass", "sha256": tmpl_sha_after}

    report_path = out_dir / "m30_qualification_report.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"[M30_QUAL_ALL] PASS — report written to {report_path}", flush=True)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=f"Qualify exact packaged Apex OS v{VERSION} VM release bundle.")
    ap.add_argument("--bundle-tar", help=f"Path to apex-os-v{VERSION}-amd64.tar.gz")
    ap.add_argument("--bundle-zip", help=f"Optional path to apex-os-v{VERSION}-amd64.zip for parity verification")
    ap.add_argument("--out-dir", default="build/amd64/m30-qual", help="Directory for logs, PPMs, and JSON report")
    ap.add_argument("--qemu", default="qemu-system-x86_64", help="QEMU binary")
    ap.add_argument("--timeout", type=float, default=120.0, help="Per-boot timeout in seconds")
    ap.add_argument("--self-test", action="store_true", help="Run offline negative-oracle self-test")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()
    if not args.bundle_tar:
        ap.error("--bundle-tar is required unless --self-test is set")
    return run_live(args)


if __name__ == "__main__":
    sys.exit(main())
