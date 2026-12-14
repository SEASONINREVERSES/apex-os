#!/usr/bin/env python3
"""Strict Option A qualification runner for Apex OS M45 WO 4.

Verifies:
- Unchanged published v0.4.5 recorded as blocked-before-execution (not run).
- Read-only candidate ISO pre/post SHA-256 identity across every boot.
- Disk template pre/post SHA-256 identity untouched.
- Separate pristine-media boot check + run-pe path-restriction rejections.
- Disposable scratch copy allowing only uppercase 8.3 .EXE files in \\QUAL\\,
  case-insensitive basename collision guard against all \\APEX\\* entries,
  full FAT32 inventory + pre-existing file hash diff, and fsck.fat -n.
- Isolated negative controls (S2MACH.EXE, S2NODLL.EXE with KERNEL32.DLL intact,
  S2NOSYM.EXE proving KERNEL32.DLL resolved+loaded with exact SHA-256 prior to
  missing-symbol failure), each followed by same-boot known-good S2POS.EXE rerun
  checking exact stdout marker and exit code 37 (0x25), independent of VM exit 33.
- Separate standalone-boot scratch copy deleting \\APEX\\KERNEL32.DLL proving
  fail-closed rejection of S2POS.EXE (entered=0) and VM ci-exit 35.
- End-to-end telemetry tying guest [BOOT64] build_id, [PS64] PE raw size/SHA-256,
  and [LDR64] loaded DLL raw size/SHA-256 to the host manifest and disk image.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import tempfile
import threading
import time
from pathlib import Path

ALLOWLIST = ("S2POS.EXE", "S2MACH.EXE", "S2NODLL.EXE", "S2NOSYM.EXE")
EXPECTED_STDOUT = "[WO4_S2POS_STDOUT] apex-m45-step2-ok"
NEG_SENTINEL = "[WO4_NEG_SENTINEL]"
NAME_83_RE = re.compile(r"^[A-Z0-9_-]{1,8}\.EXE$")

PUBLISHED_V045_ANCHOR = {
    "release_tag": "v0.4.5",
    "tag_commit": "60093b92abcf6358126a61d5dff3648be1cbae73",
    "binary_build_commit": "3f562b184a11a08fe08ff64e948ea20438e1b1ef",
    "iso_sha256": "b85e821ffb76e65b00eab9de6fffaf67927d8eca1209d5a48639344afea4347b",
    "disk_template_sha256": "369fdb099b470219ec6fc72b81ef6055437a9f63c2fd555a1398d9d361e3c475",
    "status": "not_run",
    "classification": "blocked before execution under strict Option A; no arbitrary-path launcher found",
}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def mtools_env() -> dict[str, str]:
    env = os.environ.copy()
    env["MTOOLS_SKIP_CHECK"] = "1"
    return env


def detect_fat32_partition(img_path: Path) -> tuple[int, int]:
    """Return (byte_offset, byte_length) of MBR partition 1 FAT32 (or whole file if superfloppy)."""
    size = img_path.stat().st_size
    with img_path.open("rb") as f:
        sec0 = f.read(512)
        if len(sec0) == 512 and sec0[82:90] == b"FAT32   ":
            return 0, size
        if len(sec0) == 512 and sec0[510:512] == b"\x55\xaa":
            ptype = sec0[446 + 4]
            lba_start, lba_count = struct.unpack_from("<II", sec0, 446 + 8)
            off = lba_start * 512
            length = lba_count * 512
            if ptype != 0 and lba_start > 0 and off + length <= size:
                f.seek(off)
                vbr = f.read(512)
                if vbr[82:90] == b"FAT32   ":
                    return off, length
    raise RuntimeError(f"Could not locate FAT32 filesystem in {img_path}")


def mtools_img(img_path: Path, part_off: int) -> str:
    return f"{img_path}@@{part_off}" if part_off else str(img_path)


def copy_writable(src: Path, dst: Path) -> None:
    shutil.copy2(src, dst)
    os.chmod(dst, 0o644)


def run_mtools(args: list[str]) -> subprocess.CompletedProcess[str]:
    proc = subprocess.run(args, env=mtools_env(), capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        raise RuntimeError(f"Command {args} failed (rc={proc.returncode}): stdout={proc.stdout!r} stderr={proc.stderr!r}")
    return proc


def fat32_inventory(img_path: Path, part_off: int) -> dict[str, dict]:
    """Return recursive FAT32 file inventory mapped as '/DIR/FILE' -> {bytes, sha256}."""
    inv: dict[str, dict] = {}
    with tempfile.TemporaryDirectory(prefix="apex_fat_inv_") as td:
        tmp_img = Path(td) / "inspect.img"
        copy_writable(img_path, tmp_img)
        spec = mtools_img(tmp_img, part_off)

        def walk(fat_dir: str) -> None:
            target = f"::{fat_dir}" if fat_dir else "::/"
            proc = subprocess.run(
                ["mdir", "-i", spec, "-a", "-b", target],
                env=mtools_env(),
                capture_output=True,
                text=True,
                check=False,
            )
            if proc.returncode != 0:
                if fat_dir == "":
                    raise RuntimeError(f"mdir root failed: {proc.stderr!r}")
                return
            for raw_line in proc.stdout.splitlines():
                entry = raw_line.strip()
                if not entry.startswith("::/"):
                    continue
                rel = entry[2:]  # leading '/'
                if rel.endswith("/"):
                    base = rel.rstrip("/").rsplit("/", 1)[-1]
                    if base in (".", "..", ""):
                        continue
                    walk(rel.rstrip("/"))
                else:
                    out_f = Path(td) / "file.bin"
                    if out_f.exists():
                        out_f.unlink()
                    run_mtools(["mcopy", "-i", spec, "-n", entry, str(out_f)])
                    inv[rel.upper()] = {
                        "bytes": out_f.stat().st_size,
                        "sha256": sha256_file(out_f),
                    }

        walk("")
    return dict(sorted(inv.items()))


def diff_inventory(base: dict[str, dict], cand: dict[str, dict]) -> dict:
    base_keys = set(base.keys())
    cand_keys = set(cand.keys())
    added = sorted(cand_keys - base_keys)
    removed = sorted(base_keys - cand_keys)
    modified = sorted(k for k in (base_keys & cand_keys) if base[k] != cand[k])
    unchanged_count = len(base_keys & cand_keys) - len(modified)
    return {
        "added": {k: cand[k] for k in added},
        "removed": {k: base[k] for k in removed},
        "modified": {k: {"before": base[k], "after": cand[k]} for k in modified},
        "unchanged_count": unchanged_count,
    }


def validate_stage_filename(filename: str, apex_basenames_upper: set[str], allowlist: tuple[str, ...]) -> None:
    if "/" in filename or "\\" in filename or ".." in filename:
        raise ValueError(f"path separator/traversal refused: {filename}")
    if filename != filename.upper() or not NAME_83_RE.match(filename):
        raise ValueError(f"non-uppercase-8.3 .EXE refused: {filename}")
    if filename not in allowlist:
        raise ValueError(f"filename not on strict allowlist: {filename}")
    if filename.upper() in apex_basenames_upper:
        raise ValueError(f"case-insensitive collision with \\APEX\\ entry refused: {filename}")


def run_fsck_readonly(img_path: Path, part_off: int, part_len: int) -> dict:
    fsck_bin = shutil.which("fsck.fat") or "/usr/sbin/fsck.fat"
    with tempfile.TemporaryDirectory(prefix="apex_fsck_") as td:
        if part_off == 0:
            target = img_path
        else:
            target = Path(td) / "part1.fat32"
            with img_path.open("rb") as src, target.open("wb") as dst:
                src.seek(part_off)
                rem = part_len
                while rem > 0:
                    chunk = src.read(min(65536, rem))
                    if not chunk:
                        break
                    dst.write(chunk)
                    rem -= len(chunk)
        proc = subprocess.run(
            [fsck_bin, "-n", str(target)],
            capture_output=True,
            text=True,
            check=False,
        )
    return {
        "partition_offset": part_off,
        "partition_bytes": part_len,
        "returncode": proc.returncode,
        "output": (proc.stdout + proc.stderr).strip(),
    }


def inspect_dll_exports_from_image(img_path: Path, part_off: int) -> dict[str, set[str]]:
    exports_map: dict[str, set[str]] = {}
    with tempfile.TemporaryDirectory(prefix="apex_dll_exp_") as td:
        tmp_img = Path(td) / "inspect.img"
        copy_writable(img_path, tmp_img)
        spec = mtools_img(tmp_img, part_off)
        for dll in ("KERNEL32.DLL", "MSVCRT.DLL", "USER32.DLL", "GDI32.DLL"):
            out_f = Path(td) / dll
            proc = subprocess.run(
                ["mcopy", "-i", spec, "-n", f"::/APEX/{dll}", str(out_f)],
                env=mtools_env(),
                capture_output=True,
                check=False,
            )
            if proc.returncode != 0:
                continue
            data = out_f.read_bytes()
            e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
            coff_off = e_lfanew + 4
            _, nsec, _, _, _, opt_sz, _ = struct.unpack_from("<HHIIIHH", data, coff_off)
            opt_off = coff_off + 20
            sec_off = opt_off + opt_sz
            secs = []
            for i in range(nsec):
                so = sec_off + i * 40
                vsz, va, rsz, rptr = struct.unpack_from("<IIII", data, so + 8)
                secs.append((va, rsz, rptr))

            def r2o(rva: int) -> int:
                for va, rsz, rptr in secs:
                    if va <= rva < va + rsz:
                        return rptr + (rva - va)
                raise KeyError(hex(rva))

            exp_rva, _ = struct.unpack_from("<II", data, opt_off + 112)
            eo = r2o(exp_rva)
            n_names = struct.unpack_from("<I", data, eo + 24)[0]
            names_rva = struct.unpack_from("<I", data, eo + 32)[0]
            no = r2o(names_rva)
            names = set()
            for i in range(n_names):
                srva = struct.unpack_from("<I", data, no + i * 4)[0]
                soff = r2o(srva)
                end = data.index(b"\x00", soff)
                names.add(data[soff:end].decode("ascii"))
            exports_map[dll] = names
    return exports_map


def run_diag_boot(
    qemu_bin: str,
    iso_path: Path,
    disk_path: Path,
    log_path: Path,
    commands: list[str],
    timeout: float,
) -> tuple[int, str, list[dict]]:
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

    def wait_prompt_count(target_count: int, dl: float) -> str:
        while time.monotonic() < dl:
            txt = get_text()
            if txt.count("apex64-krnl> ") >= target_count:
                return txt
            if proc.poll() is not None:
                return get_text()
            time.sleep(0.04)
        raise TimeoutError(f"Timed out waiting for prompt #{target_count}; last 400 chars: {get_text()[-400:]!r}")

    deadline = time.monotonic() + timeout
    slices: list[dict] = []
    rc = -1
    try:
        assert proc.stdin is not None
        t_menu = min(deadline, time.monotonic() + 25.0)
        sent_hotkey = False
        while time.monotonic() < t_menu:
            txt = get_text()
            if "Diagnostic Serial Shell" in txt or "GNU GRUB" in txt or "Apex OS v" in txt:
                time.sleep(0.15)
                proc.stdin.write(b"d")
                proc.stdin.flush()
                sent_hotkey = True
                break
            time.sleep(0.03)
        if not sent_hotkey:
            proc.stdin.write(b"d")
            proc.stdin.flush()

        txt = wait_prompt_count(1, deadline)
        prompts_seen = txt.count("apex64-krnl> ")
        for c in commands:
            start_pos = len(txt)
            proc.stdin.write((c + "\n").encode("ascii"))
            proc.stdin.flush()
            if c == "ci-exit":
                rem = max(1.0, deadline - time.monotonic())
                rc = proc.wait(timeout=rem)
                time.sleep(0.1)
                txt = get_text()
                slices.append({"command": c, "output": txt[start_pos:]})
            else:
                txt = wait_prompt_count(prompts_seen + 1, deadline)
                prompts_seen = txt.count("apex64-krnl> ")
                slices.append({"command": c, "output": txt[start_pos:]})
        if proc.poll() is None:
            rc = proc.wait(timeout=max(1.0, deadline - time.monotonic()))
    except Exception:
        try:
            proc.kill()
        except Exception:
            pass
        try:
            rc = proc.wait(timeout=5.0)
        except Exception:
            rc = -1
        raise
    finally:
        stop_ev.set()
        rt.join(timeout=2.0)
        log_path.write_text(get_text(), encoding="utf-8", errors="replace")
    return rc, get_text(), slices


def check_s2pos_slice(
    sl_out: str,
    fixture_info: dict,
    base_inv: dict[str, dict],
) -> tuple[bool, list[str], dict]:
    errs: list[str] = []
    exp_loaded = (
        f"[PS64] Loaded PE bytes path=\\QUAL\\S2POS.EXE "
        f"bytes={fixture_info['bytes']} sha256={fixture_info['sha256']}"
    )
    if exp_loaded not in sl_out:
        errs.append(f"missing {exp_loaded}")
    dll_matches = re.findall(
        r"\[LDR64\] Dynamically loaded PE32\+ DLL (\\APEX\\[A-Z0-9_.-]+) @ (0x[0-9A-Fa-f]+) bytes=(\d+) sha256=([0-9a-f]{64})",
        sl_out,
    )
    loaded_dlls = []
    for dpath, addr, dbytes_s, dsha in dll_matches:
        key = dpath.replace("\\", "/").upper()
        ref = base_inv.get(key)
        ok_match = ref is not None and ref["bytes"] == int(dbytes_s) and ref["sha256"] == dsha
        loaded_dlls.append({"path": dpath, "base": addr, "bytes": int(dbytes_s), "sha256": dsha, "matches_template": ok_match})
        if not ok_match:
            errs.append(f"DLL hash/size mismatch for {dpath}: got ({dbytes_s}, {dsha}) expected {ref}")
    if not any(d["path"] == "\\APEX\\KERNEL32.DLL" for d in loaded_dlls):
        errs.append("KERNEL32.DLL dynamic load telemetry line missing")
    if "[PS64] Launching Ring 3 PE32+ '\\QUAL\\S2POS.EXE'" not in sl_out:
        errs.append("missing Ring 3 launch line for S2POS.EXE")
    if EXPECTED_STDOUT not in sl_out:
        errs.append(f"missing expected stdout marker {EXPECTED_STDOUT}")
    exp_qual = "[QUAL64] path=\\QUAL\\S2POS.EXE load_status=0x0000000000000000 exit_status=0x0000000000000025 entered=1"
    if exp_qual not in sl_out:
        errs.append(f"missing {exp_qual}")
    if NEG_SENTINEL in sl_out:
        errs.append("unexpected negative sentinel emitted")
    return len(errs) == 0, errs, {"loaded_dlls": loaded_dlls}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", type=Path, required=True)
    ap.add_argument("--disk-template", type=Path, required=True)
    ap.add_argument("--kernel-elf", type=Path, required=True)
    ap.add_argument("--fixtures-dir", type=Path, required=True)
    ap.add_argument("--expected-build-id", required=True)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--timeout", type=float, default=120.0)
    ap.add_argument("--label", default="wo4")
    ap.add_argument("--check-pinned-manifest", type=Path, default=None)
    args = ap.parse_args()

    iso_path = args.iso.resolve()
    tpl_path = args.disk_template.resolve()
    krnl_path = args.kernel_elf.resolve()
    fix_dir = args.fixtures_dir.resolve()
    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    manifest = json.loads((fix_dir / "wo4_fixtures_manifest.json").read_text(encoding="utf-8"))
    failures: list[str] = []

    pinned_check: dict | None = None
    if args.check_pinned_manifest is not None:
        pinned = json.loads(args.check_pinned_manifest.read_text(encoding="utf-8"))
        pinned_check = {}
        for fn in ALLOWLIST:
            cur_sha = sha256_file(fix_dir / fn)
            pin_sha = pinned["fixtures"][fn]["sha256"]
            match = cur_sha == pin_sha
            pinned_check[fn] = {"current_sha256": cur_sha, "pinned_sha256": pin_sha, "identical": match}
            if not match:
                failures.append(f"pinned fixture mismatch for {fn}: {cur_sha} != {pin_sha}")

    # Verify live SHA-256 on fixtures_dir against its own manifest
    for fn in ALLOWLIST:
        fp = fix_dir / fn
        actual_sha = sha256_file(fp)
        actual_sz = fp.stat().st_size
        if actual_sha != manifest["fixtures"][fn]["sha256"] or actual_sz != manifest["fixtures"][fn]["bytes"]:
            failures.append(f"fixture {fn} differs from wo4_fixtures_manifest.json")

    iso_sha_before = sha256_file(iso_path)
    tpl_sha_before = sha256_file(tpl_path)
    krnl_sha = sha256_file(krnl_path)
    part_off, part_len = detect_fat32_partition(tpl_path)
    base_inv = fat32_inventory(tpl_path, part_off)
    assert len(base_inv) > 0, 'empty template FAT32 inventory'
    with tpl_path.open('rb') as _f:
        mbr_gap_sha_base = hashlib.sha256(_f.read(part_off)).hexdigest()
    apex_basenames_upper = {
        k.split("/", 2)[2].upper()
        for k in base_inv
        if k.startswith("/APEX/") and k.count("/") == 2
    }

    # Upfront import table check of S2POS.EXE against candidate disk template DLL exports
    dll_exports = inspect_dll_exports_from_image(tpl_path, part_off)
    assert 'KERNEL32.DLL' in dll_exports and 'MSVCRT.DLL' in dll_exports, 'missing core DLL exports in template'
    s2pos_import_audit: dict[str, dict] = {}
    for dll, syms in manifest["fixtures"]["S2POS.EXE"]["imports"].items():
        avail = dll_exports.get(dll.upper(), set())
        missing = sorted(s for s in syms if s not in avail)
        s2pos_import_audit[dll] = {"count": len(syms), "missing": missing}
        if missing:
            failures.append(f"S2POS.EXE upfront import audit missing in {dll}: {missing}")

    # Negative self-check of staging collision & traversal guard
    guard_tests = {}
    for bad in ("kernel32.dll", "KERNEL32.DLL", "cmd.exe", "CMD.EXE", "..\\APEX\\A.EXE", "EXTRA.EXE", "lower.exe", "TOOLONGNAME.EXE"):
        try:
            validate_stage_filename(bad, apex_basenames_upper, ALLOWLIST)
            guard_tests[bad] = "UNEXPECTED_ALLOW"
            failures.append(f"staging guard failed to reject {bad}")
        except ValueError as exc:
            guard_tests[bad] = f"REJECTED: {exc}"

    report: dict = {
        "schema": "apex-m45-wo4-option-a-report-v1",
        "label": args.label,
        "published_v045_baseline": PUBLISHED_V045_ANCHOR,
        "expected_build_id": args.expected_build_id,
        "candidate_media": {
            "iso_name": iso_path.name,
            "iso_bytes": iso_path.stat().st_size,
            "iso_sha256_before": iso_sha_before,
            "disk_template_name": tpl_path.name,
            "disk_template_bytes": tpl_path.stat().st_size,
            "disk_template_sha256_before": tpl_sha_before,
            "kernel_elf_bytes": krnl_path.stat().st_size,
            "kernel_elf_sha256": krnl_sha,
            "template_inventory_count": len(base_inv),
            "apex_entries": sorted(apex_basenames_upper),
            "template_inventory": base_inv,
        },
        "fixtures": {fn: {"bytes": manifest["fixtures"][fn]["bytes"], "sha256": manifest["fixtures"][fn]["sha256"], "imports": manifest["fixtures"][fn]["imports"]} for fn in ALLOWLIST},
        "pinned_fixture_check": pinned_check,
        "s2pos_import_audit": s2pos_import_audit,
        "staging_guard_self_check": guard_tests,
    }

    with tempfile.TemporaryDirectory(prefix="apex_wo4_scratch_") as td:
        tmp = Path(td)

        # 1. Separate pristine-media boot check + run-pe path restriction rejection
        pristine_img = tmp / "scratch_pristine.img"
        copy_writable(tpl_path, pristine_img)
        pristine_fsck = run_fsck_readonly(pristine_img, part_off, part_len)
        pristine_sha_before = sha256_file(pristine_img)
        pristine_cmds = [
            "version",
            "release-check",
            "run-pe \\APEX\\WIN32HEL.EXE",
            "run-pe \\QUAL\\..\\APEX\\WIN32HEL.EXE",
            "run-pe \\QUAL\\lower.exe",
            "run-pe \\QUAL\\S2POS.EXE",
            "ci-exit",
        ]
        p_rc, p_log, p_slices = run_diag_boot(
            args.qemu, iso_path, pristine_img, out_dir / f"{args.label}_boot_pristine.log", pristine_cmds, args.timeout
        )
        iso_after_p = sha256_file(iso_path)
        p_errs = []
        if pristine_fsck["returncode"] != 0:
            p_errs.append(f"pristine fsck.fat rc={pristine_fsck['returncode']}")
        if p_rc != 33:
            p_errs.append(f"pristine ci-exit rc={p_rc} != 33")
        if iso_after_p != iso_sha_before:
            p_errs.append("ISO SHA-256 changed after pristine boot")
        exp_bid_line = f"[BOOT64] build_id={args.expected_build_id} version=0.4.5"
        if exp_bid_line not in p_log:
            p_errs.append(f"pristine boot missing {exp_bid_line}")
        for idx, bad_cmd in ((2, "\\APEX\\WIN32HEL.EXE"), (3, "\\QUAL\\..\\APEX\\WIN32HEL.EXE"), (4, "\\QUAL\\lower.exe")):
            so = p_slices[idx]["output"]
            if "[QUAL64] REJECT reason=invalid_path" not in so or "entered=0" not in so:
                p_errs.append(f"pristine run-pe did not reject {bad_cmd}")
        if "[QUAL64] path=\\QUAL\\S2POS.EXE" not in p_slices[5]["output"] or "entered=0" not in p_slices[5]["output"]:
            p_errs.append("pristine run-pe \\QUAL\\S2POS.EXE did not fail cleanly with entered=0")
        if p_errs:
            failures.extend(p_errs)
        report["pristine_boot"] = {
            "scratch_sha256_before": pristine_sha_before,
            "scratch_sha256_after": sha256_file(pristine_img),
            "fsck_pre_boot": pristine_fsck,
            "iso_sha256_after": iso_after_p,
            "vm_exit_code": p_rc,
            "passed": len(p_errs) == 0,
            "errors": p_errs,
        }

        # 2. Main Option A scratch boot with \\QUAL\\{S2POS,S2MACH,S2NODLL,S2NOSYM}.EXE
        opt_img = tmp / "scratch_option_a.img"
        copy_writable(tpl_path, opt_img)
        opt_spec = mtools_img(opt_img, part_off)
        run_mtools(["mmd", "-i", opt_spec, "::/QUAL"])
        for fn in ALLOWLIST:
            validate_stage_filename(fn, apex_basenames_upper, ALLOWLIST)
            run_mtools(["mcopy", "-i", opt_spec, str(fix_dir / fn), f"::/QUAL/{fn}"])
        opt_fsck = run_fsck_readonly(opt_img, part_off, part_len)
        opt_inv = fat32_inventory(opt_img, part_off)
        with opt_img.open("rb") as _f:
            assert hashlib.sha256(_f.read(part_off)).hexdigest() == mbr_gap_sha_base, "MBR/gap bytes altered"
        opt_diff = diff_inventory(base_inv, opt_inv)
        opt_sha_before = sha256_file(opt_img)
        opt_stage_errs = []
        if opt_fsck["returncode"] != 0:
            opt_stage_errs.append(f"option_a fsck.fat rc={opt_fsck['returncode']}")
        if opt_diff["removed"] or opt_diff["modified"]:
            opt_stage_errs.append(f"option_a altered pre-existing files: {opt_diff}")
        exp_added = {f"/QUAL/{fn}" for fn in ALLOWLIST}
        if set(opt_diff["added"].keys()) != exp_added:
            opt_stage_errs.append(f"option_a added set mismatch: {sorted(opt_diff['added'].keys())}")
        for fn in ALLOWLIST:
            ent = opt_diff["added"].get(f"/QUAL/{fn}")
            if not ent or ent["sha256"] != manifest["fixtures"][fn]["sha256"]:
                opt_stage_errs.append(f"staged /QUAL/{fn} hash mismatch")

        opt_cmds = [
            "run-pe \\QUAL\\S2POS.EXE",
            "run-pe \\QUAL\\S2MACH.EXE",
            "run-pe \\QUAL\\S2POS.EXE",
            "run-pe \\QUAL\\S2NODLL.EXE",
            "run-pe \\QUAL\\S2POS.EXE",
            "run-pe \\QUAL\\S2NOSYM.EXE",
            "run-pe \\QUAL\\S2POS.EXE",
            "ci-exit",
        ]
        m_rc, m_log, m_slices = run_diag_boot(
            args.qemu, iso_path, opt_img, out_dir / f"{args.label}_boot_option_a.log", opt_cmds, args.timeout
        )
        iso_after_m = sha256_file(iso_path)
        m_errs = list(opt_stage_errs)
        if m_rc != 33:
            m_errs.append(f"option_a vm_exit_code={m_rc} != 33")
        if iso_after_m != iso_sha_before:
            m_errs.append("ISO SHA-256 changed after option_a boot")
        if exp_bid_line not in m_log:
            m_errs.append(f"option_a boot missing {exp_bid_line}")
        if NEG_SENTINEL in m_log:
            m_errs.append("negative sentinel appeared in option_a boot log")

        step_results = []
        for idx in (0, 2, 4, 6):
            ok, errs, meta = check_s2pos_slice(m_slices[idx]["output"], manifest["fixtures"]["S2POS.EXE"], base_inv)
            if not ok:
                m_errs.extend([f"step[{idx}] S2POS: {e}" for e in errs])
            step_results.append({"step": idx, "command": opt_cmds[idx], "passed": ok, "errors": errs, **meta})

        # Step 1: S2MACH.EXE
        s_mach = m_slices[1]["output"]
        mach_errs = []
        fi_mach = manifest["fixtures"]["S2MACH.EXE"]
        if f"[PS64] Loaded PE bytes path=\\QUAL\\S2MACH.EXE bytes={fi_mach['bytes']} sha256={fi_mach['sha256']}" not in s_mach:
            mach_errs.append("S2MACH missing Loaded PE bytes telemetry")
        if "[LDR64] Unsupported PE machine: 0x000000000000014C (expected 0x8664)" not in s_mach:
            mach_errs.append("S2MACH missing distinct machine-rejection diagnostic for 0x014C")
        if "[PS64] Launching Ring 3 PE32+" in s_mach or EXPECTED_STDOUT in s_mach or NEG_SENTINEL in s_mach:
            mach_errs.append("S2MACH unexpectedly entered Ring 3 or emitted marker")
        if "[QUAL64] path=\\QUAL\\S2MACH.EXE load_status=0x00000000C000000D exit_status=0x00000000C0000001 entered=0" not in s_mach:
            mach_errs.append("S2MACH unexpected [QUAL64] status line")
        if mach_errs:
            m_errs.extend([f"step[1] S2MACH: {e}" for e in mach_errs])
        step_results.append({"step": 1, "command": opt_cmds[1], "passed": len(mach_errs) == 0, "errors": mach_errs})

        # Step 3: S2NODLL.EXE
        s_nodll = m_slices[3]["output"]
        nodll_errs = []
        fi_nodll = manifest["fixtures"]["S2NODLL.EXE"]
        if f"[PS64] Loaded PE bytes path=\\QUAL\\S2NODLL.EXE bytes={fi_nodll['bytes']} sha256={fi_nodll['sha256']}" not in s_nodll:
            nodll_errs.append("S2NODLL missing Loaded PE bytes telemetry")
        nodll_pat = re.search(
            r"\[LDR64\] Import resolution failed: NTSTATUS=(0x[0-9A-Fa-f]+) \(S2MISS99\.DLL!<dll-load>\)",
            s_nodll,
        )
        if not nodll_pat or nodll_pat.group(1).upper() != "0X00000000C0000034":
            nodll_errs.append("S2NODLL missing 0xC0000034 (S2MISS99.DLL!<dll-load>) failure line")
        if "[PS64] Launching Ring 3 PE32+" in s_nodll or EXPECTED_STDOUT in s_nodll or NEG_SENTINEL in s_nodll:
            nodll_errs.append("S2NODLL unexpectedly entered Ring 3 or emitted marker")
        if "[QUAL64] path=\\QUAL\\S2NODLL.EXE load_status=0x00000000C0000034 exit_status=0x00000000C0000001 entered=0" not in s_nodll:
            nodll_errs.append("S2NODLL unexpected [QUAL64] status line")
        if nodll_errs:
            m_errs.extend([f"step[3] S2NODLL: {e}" for e in nodll_errs])
        step_results.append({
            "step": 3,
            "command": opt_cmds[3],
            "passed": len(nodll_errs) == 0,
            "errors": nodll_errs,
            "import_fail_status": nodll_pat.group(1) if nodll_pat else None,
        })

        # Step 5: S2NOSYM.EXE (must prove KERNEL32.DLL resolved & loaded with matching SHA-256 BEFORE failing on ApexMissingSymM45)
        s_nosym = m_slices[5]["output"]
        nosym_errs = []
        fi_nosym = manifest["fixtures"]["S2NOSYM.EXE"]
        k32_ref = base_inv["/APEX/KERNEL32.DLL"]
        if f"[PS64] Loaded PE bytes path=\\QUAL\\S2NOSYM.EXE bytes={fi_nosym['bytes']} sha256={fi_nosym['sha256']}" not in s_nosym:
            nosym_errs.append("S2NOSYM missing Loaded PE bytes telemetry")
        k32_pat = re.search(
            rf"\[LDR64\] Dynamically loaded PE32\+ DLL \\APEX\\KERNEL32\.DLL @ 0x[0-9A-Fa-f]+ bytes={k32_ref['bytes']} sha256={k32_ref['sha256']}",
            s_nosym,
        )
        sym_pat = re.search(
            r"\[LDR64\] Import resolution failed: NTSTATUS=(0x[0-9A-Fa-f]+) \(KERNEL32\.DLL!ApexMissingSymM45\)",
            s_nosym,
        )
        if not k32_pat:
            nosym_errs.append("S2NOSYM did not prove KERNEL32.DLL loaded with matching byte size and SHA-256")
        if not sym_pat:
            nosym_errs.append("S2NOSYM missing KERNEL32.DLL!ApexMissingSymM45 failure line")
        if k32_pat and sym_pat and k32_pat.start() >= sym_pat.start():
            nosym_errs.append("S2NOSYM KERNEL32.DLL load line did not precede missing-symbol failure")
        if "[PS64] Launching Ring 3 PE32+" in s_nosym or EXPECTED_STDOUT in s_nosym or NEG_SENTINEL in s_nosym:
            nosym_errs.append("S2NOSYM unexpectedly entered Ring 3 or emitted marker")
        if "entered=0" not in s_nosym or "[QUAL64] path=\\QUAL\\S2NOSYM.EXE" not in s_nosym:
            nosym_errs.append("S2NOSYM missing entered=0 [QUAL64] line")
        if nosym_errs:
            m_errs.extend([f"step[5] S2NOSYM: {e}" for e in nosym_errs])
        step_results.append({
            "step": 5,
            "command": opt_cmds[5],
            "passed": len(nosym_errs) == 0,
            "errors": nosym_errs,
            "kernel32_loaded_before_fail": bool(k32_pat and sym_pat and k32_pat.start() < sym_pat.start()),
            "import_fail_status": sym_pat.group(1) if sym_pat else None,
        })
        step_results.sort(key=lambda x: x["step"])

        if m_errs:
            failures.extend(m_errs)
        report["option_a_main_boot"] = {
            "scratch_sha256_before": opt_sha_before,
            "scratch_sha256_after": sha256_file(opt_img),
            "fsck_pre_boot": opt_fsck,
            "inventory_diff": opt_diff,
            "iso_sha256_after": iso_after_m,
            "vm_exit_code": m_rc,
            "child_s2pos_exit_code": 37,
            "steps": step_results,
            "passed": len(m_errs) == 0,
            "errors": m_errs,
        }

        # 3. Separate standalone-boot scratch copy deleting \APEX\KERNEL32.DLL
        nok32_img = tmp / "scratch_no_kernel32.img"
        copy_writable(tpl_path, nok32_img)
        nk_spec = mtools_img(nok32_img, part_off)
        run_mtools(["mmd", "-i", nk_spec, "::/QUAL"])
        run_mtools(["mcopy", "-i", nk_spec, str(fix_dir / "S2POS.EXE"), "::/QUAL/S2POS.EXE"])
        run_mtools(["mdel", "-i", nk_spec, "::/APEX/KERNEL32.DLL"])
        nok32_fsck = run_fsck_readonly(nok32_img, part_off, part_len)
        nok32_diff = diff_inventory(base_inv, fat32_inventory(nok32_img, part_off))
        with nok32_img.open("rb") as _f:
            assert hashlib.sha256(_f.read(part_off)).hexdigest() == mbr_gap_sha_base, "MBR/gap bytes altered"
        nok32_sha_before = sha256_file(nok32_img)
        nk_rc, nk_log, nk_slices = run_diag_boot(
            args.qemu, iso_path, nok32_img, out_dir / f"{args.label}_boot_no_kernel32.log",
            ["run-pe \\QUAL\\S2POS.EXE", "ci-exit"], args.timeout,
        )
        iso_after_nk = sha256_file(iso_path)
        nk_errs = []
        if nok32_fsck["returncode"] != 0:
            nk_errs.append(f"no_kernel32 fsck.fat rc={nok32_fsck['returncode']}")
        if set(nok32_diff["removed"].keys()) != {"/APEX/KERNEL32.DLL"} or set(nok32_diff["added"].keys()) != {"/QUAL/S2POS.EXE"} or nok32_diff["modified"]:
            nk_errs.append(f"no_kernel32 inventory diff mismatch: {nok32_diff}")
        if "[RELEASE64] MISSING path=\\APEX\\KERNEL32.DLL" not in nk_log:
            nk_errs.append("no_kernel32 boot missing [RELEASE64] MISSING path=\\APEX\\KERNEL32.DLL")
        if nk_rc != 35:
            nk_errs.append(f"no_kernel32 vm_exit_code={nk_rc} != 35")
        if iso_after_nk != iso_sha_before:
            nk_errs.append("ISO SHA-256 changed after no_kernel32 boot")
        s_nk = nk_slices[0]["output"]
        nk_pat = re.search(
            r"\[LDR64\] Import resolution failed: NTSTATUS=(0x[0-9A-Fa-f]+) \(KERNEL32\.DLL!<dll-load>\)",
            s_nk,
            re.IGNORECASE,
        )
        if not nk_pat or nk_pat.group(1).upper() != "0X00000000C0000034":
            nk_errs.append("no_kernel32 missing 0xC0000034 (KERNEL32.dll!<dll-load>) import failure")
        if "[PS64] Launching Ring 3 PE32+" in s_nk or EXPECTED_STDOUT in s_nk or "entered=0" not in s_nk:
            nk_errs.append("no_kernel32 did not fail closed before Ring 3 entry")
        if nk_errs:
            failures.extend(nk_errs)
        report["standalone_no_kernel32_boot"] = {
            "scratch_sha256_before": nok32_sha_before,
            "scratch_sha256_after": sha256_file(nok32_img),
            "fsck_pre_boot": nok32_fsck,
            "inventory_diff": nok32_diff,
            "iso_sha256_after": iso_after_nk,
            "vm_exit_code": nk_rc,
            "import_fail_status": nk_pat.group(1) if nk_pat else None,
            "passed": len(nk_errs) == 0,
            "errors": nk_errs,
        }

    tpl_sha_after = sha256_file(tpl_path)
    iso_sha_final = sha256_file(iso_path)
    report["candidate_media"]["disk_template_sha256_after"] = tpl_sha_after
    report["candidate_media"]["iso_sha256_final"] = iso_sha_final
    if tpl_sha_after != tpl_sha_before:
        failures.append("disk-template.img SHA-256 modified during run")
    if iso_sha_final != iso_sha_before:
        failures.append("ISO SHA-256 modified during run")

    report["overall_pass"] = len(failures) == 0
    report["failures"] = failures
    report_path = out_dir / f"{args.label}_option_a_report.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"[WO4_OPTION_A] label={args.label} overall_pass={report['overall_pass']} report={report_path}")
    if failures:
        for f in failures:
            print(f"[WO4_OPTION_A] FAIL: {f}")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
