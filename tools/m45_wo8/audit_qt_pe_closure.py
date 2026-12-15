#!/usr/bin/env python3
"""
Apex OS M45 WO 8 — Machine-Verified PE32+ Qt Closure & Apex OS Gap Audit.

Pure-stdlib PE32+ analyzer that inspects the exact pinned Windows x64/MinGW-w64
Qt bundle (WO8QT.EXE + all deployed Qt/MinGW DLLs) against the exact Apex OS RC
disk template (16 MiB strict-8.3 FAT32, 2 MiB kernel pool, 4 core Win32 DLLs).
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile

PART_OFFSET = 2048 * 512
APEX_DISK_TEMPLATE_BYTES = 16 * 1024 * 1024
APEX_POOL64_BYTES = 2 * 1024 * 1024
APEX_CORE_DLLS = ("KERNEL32.DLL", "MSVCRT.DLL", "USER32.DLL", "GDI32.DLL")
VALID_83_RE = re.compile(r"^[A-Z0-9!#$%&'()\-@^_`{}~]{1,8}(\.[A-Z0-9!#$%&'()\-@^_`{}~]{1,3})?$")


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def is_valid_83_segment(seg: str) -> bool:
    return bool(VALID_83_RE.match(seg.upper()))


def rva_to_offset(rva: int, sections: list[tuple[int, int, int, int]]) -> int | None:
    for vaddr, vsize, raw_ptr, raw_sz in sections:
        span = max(vsize, raw_sz)
        if vaddr <= rva < vaddr + span:
            off = raw_ptr + (rva - vaddr)
            if off < raw_ptr + raw_sz:
                return off
    return None


def read_cstr(data: bytes, off: int) -> str:
    if off < 0 or off >= len(data):
        return ""
    end = data.find(b"\x00", off)
    if end == -1:
        end = len(data)
    return data[off:end].decode("latin-1", errors="replace")


def parse_pe64(data: bytes) -> dict[str, object]:
    if len(data) < 0x40 or data[:2] != b"MZ":
        raise ValueError("Not a PE file (missing MZ)")
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e_lfanew : e_lfanew + 4] != b"PE\x00\x00":
        raise ValueError("Missing PE signature")

    coff_off = e_lfanew + 4
    machine, num_sec, _ts, _sym, _nsym, opt_sz, chars = struct.unpack_from("<HHIIIHH", data, coff_off)
    if machine != 0x8664:
        raise ValueError(f"Expected AMD64 PE32+ (0x8664), got {hex(machine)}")

    opt_off = coff_off + 20
    magic = struct.unpack_from("<H", data, opt_off)[0]
    if magic != 0x20B:
        raise ValueError(f"Expected PE32+ optional header (0x20B), got {hex(magic)}")

    entry_rva = struct.unpack_from("<I", data, opt_off + 16)[0]
    image_base = struct.unpack_from("<Q", data, opt_off + 24)[0]
    size_of_image = struct.unpack_from("<I", data, opt_off + 56)[0]
    num_rva = struct.unpack_from("<I", data, opt_off + 108)[0]

    dd_off = opt_off + 112
    data_dirs: list[tuple[int, int]] = []
    for i in range(min(num_rva, 16)):
        rva, sz = struct.unpack_from("<II", data, dd_off + i * 8)
        data_dirs.append((rva, sz))

    sec_off = opt_off + opt_sz
    sections: list[tuple[int, int, int, int]] = []
    sec_names: list[str] = []
    for i in range(num_sec):
        so = sec_off + i * 40
        name = data[so : so + 8].rstrip(b"\x00").decode("latin-1", errors="replace")
        vsize, vaddr, raw_sz, raw_ptr = struct.unpack_from("<IIII", data, so + 8)
        sections.append((vaddr, vsize, raw_ptr, raw_sz))
        sec_names.append(name)

    # Parse Export Directory (Data Directory 0)
    exports: list[str] = []
    if len(data_dirs) > 0 and data_dirs[0][0] != 0 and data_dirs[0][1] != 0:
        exp_off = rva_to_offset(data_dirs[0][0], sections)
        if exp_off is not None and exp_off + 40 <= len(data):
            num_names = struct.unpack_from("<I", data, exp_off + 24)[0]
            names_rva = struct.unpack_from("<I", data, exp_off + 32)[0]
            names_off = rva_to_offset(names_rva, sections)
            if names_off is not None:
                for i in range(num_names):
                    if names_off + i * 4 + 4 > len(data):
                        break
                    nrva = struct.unpack_from("<I", data, names_off + i * 4)[0]
                    noff = rva_to_offset(nrva, sections)
                    if noff is not None:
                        exports.append(read_cstr(data, noff))

    # Parse Import Directory (Data Directory 1)
    imports: dict[str, list[str]] = {}
    if len(data_dirs) > 1 and data_dirs[1][0] != 0 and data_dirs[1][1] != 0:
        imp_off = rva_to_offset(data_dirs[1][0], sections)
        if imp_off is not None:
            pos = imp_off
            while pos + 20 <= len(data):
                ilt_rva, _ts2, _fwd, name_rva, iat_rva = struct.unpack_from("<IIIII", data, pos)
                pos += 20
                if ilt_rva == 0 and name_rva == 0 and iat_rva == 0:
                    break
                noff = rva_to_offset(name_rva, sections)
                dll_name = read_cstr(data, noff).upper() if noff is not None else "<UNKNOWN>"
                thunk_rva = ilt_rva if ilt_rva != 0 else iat_rva
                toff = rva_to_offset(thunk_rva, sections)
                syms: list[str] = []
                if toff is not None:
                    while toff + 8 <= len(data):
                        val = struct.unpack_from("<Q", data, toff)[0]
                        toff += 8
                        if val == 0:
                            break
                        if val & (1 << 63):
                            syms.append(f"#{val & 0xFFFF}")
                        else:
                            hoff = rva_to_offset(val & 0x7FFFFFFF, sections)
                            if hoff is not None:
                                syms.append(read_cstr(data, hoff + 2))
                imports.setdefault(dll_name, []).extend(syms)

    return {
        "bytes": len(data),
        "sha256": sha256_bytes(data),
        "is_dll": bool(chars & 0x2000),
        "entry_rva": entry_rva,
        "image_base": hex(image_base),
        "size_of_image": size_of_image,
        "sections": sec_names,
        "pdata_size": data_dirs[3][1] if len(data_dirs) > 3 else 0,
        "basereloc_size": data_dirs[5][1] if len(data_dirs) > 5 else 0,
        "tls_size": data_dirs[9][1] if len(data_dirs) > 9 else 0,
        "exports": sorted(set(exports)),
        "imports": {k: sorted(set(v)) for k, v in imports.items()},
    }


def extract_apex_core_exports(disk_template: Path) -> dict[str, set[str]]:
    exports_by_dll: dict[str, set[str]] = {}
    with tempfile.TemporaryDirectory(prefix="wo8_apex_dlls_") as td:
        td_path = Path(td)
        img_spec = f"{disk_template}@@{PART_OFFSET}"
        for dll in APEX_CORE_DLLS:
            out_f = td_path / dll
            subprocess.run(
                ["mcopy", "-o", "-i", img_spec, f"::/APEX/{dll}", str(out_f)],
                check=True,
                capture_output=True,
            )
            pe = parse_pe64(out_f.read_bytes())
            exports_by_dll[dll] = set(pe["exports"])  # type: ignore[arg-type]
    return exports_by_dll


def run_self_test() -> None:
    assert is_valid_83_segment("WO8QT.EXE")
    assert is_valid_83_segment("QWINDOWS.DLL")
    assert not is_valid_83_segment("Qt5Widgets.dll")
    assert not is_valid_83_segment("libstdc++-6.dll")
    assert not is_valid_83_segment("platforms")
    print("[WO8_AUDIT_SELF_TEST] PASS (8.3 validation checks passed)")


def main() -> int:
    ap = argparse.ArgumentParser(description="Audit pinned PE32+ Qt closure against Apex OS")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--bundle-dir", help="Directory containing WO8QT.EXE and deployed Qt DLLs")
    ap.add_argument("--disk-template", help="Path to immutable apex-os disk template image")
    ap.add_argument("--out-report", help="Output JSON report path")
    args = ap.parse_args()

    if args.self_test:
        run_self_test()
        return 0

    if not args.bundle_dir or not args.disk_template or not args.out_report:
        ap.error("--bundle-dir, --disk-template, and --out-report are required")

    bundle_dir = Path(args.bundle_dir).resolve()
    disk_tmpl = Path(args.disk_template).resolve()
    out_report = Path(args.out_report).resolve()

    apex_exports = extract_apex_core_exports(disk_tmpl)
    apex_dll_set = set(apex_exports.keys())

    pe_files = sorted(
        p for p in bundle_dir.rglob("*")
        if p.is_file() and p.suffix.lower() in (".exe", ".dll")
    )
    if not pe_files:
        raise FileNotFoundError(f"No PE files found in {bundle_dir}")

    deployed_dll_names = {p.name.upper() for p in pe_files if p.suffix.lower() == ".dll"}

    total_bytes = 0
    largest_file = {"relpath": "", "bytes": 0}
    files_exceeding_pool: list[dict[str, object]] = []
    non_83_paths: list[str] = []
    pdata_users = 0
    tls_users = 0
    dllmain_users = 0

    # Aggregate imports across the entire closure (excluding DLLs supplied inside the bundle itself)
    ext_imports: dict[str, set[str]] = {}
    per_file_summary: list[dict[str, object]] = []

    for fp in pe_files:
        rel = fp.relative_to(bundle_dir).as_posix()
        data = fp.read_bytes()
        pe = parse_pe64(data)
        sz = int(pe["bytes"])  # type: ignore[arg-type]
        total_bytes += sz
        if sz > largest_file["bytes"]:
            largest_file = {"relpath": rel, "bytes": sz}
        if sz > APEX_POOL64_BYTES:
            files_exceeding_pool.append({"relpath": rel, "bytes": sz})

        segs = rel.split("/")
        if any(not is_valid_83_segment(s) for s in segs):
            non_83_paths.append(rel)

        if int(pe["pdata_size"]) > 0:  # type: ignore[arg-type]
            pdata_users += 1
        if int(pe["tls_size"]) > 0:  # type: ignore[arg-type]
            tls_users += 1
        if pe["is_dll"] and int(pe["entry_rva"]) != 0:  # type: ignore[arg-type]
            dllmain_users += 1

        imps: dict[str, list[str]] = pe["imports"]  # type: ignore[assignment]
        for dll, syms in imps.items():
            if dll not in deployed_dll_names:
                ext_imports.setdefault(dll, set()).update(syms)

        per_file_summary.append({
            "relpath": rel,
            "bytes": sz,
            "sha256": pe["sha256"],
            "size_of_image": pe["size_of_image"],
            "pdata_size": pe["pdata_size"],
            "tls_size": pe["tls_size"],
            "basereloc_size": pe["basereloc_size"],
            "direct_import_dlls": sorted(imps.keys()),
        })

    missing_os_dlls = sorted(d for d in ext_imports.keys() if d not in apex_dll_set)
    present_os_dll_gaps: dict[str, dict[str, object]] = {}
    total_missing_symbols_in_present_dlls = 0
    total_missing_symbols_in_missing_dlls = sum(len(ext_imports[d]) for d in missing_os_dlls)

    for dll in APEX_CORE_DLLS:
        needed = ext_imports.get(dll, set())
        avail = apex_exports[dll]
        present = sorted(needed & avail)
        missing = sorted(needed - avail)
        total_missing_symbols_in_present_dlls += len(missing)
        present_os_dll_gaps[dll] = {
            "apex_exported_total": len(avail),
            "closure_imported_total": len(needed),
            "present_count": len(present),
            "missing_count": len(missing),
            "missing_sample_first_25": missing[:25],
        }

    report = {
        "schema": "apex-m45-wo8-pe-closure-audit-v1",
        "apex_baseline_limits": {
            "disk_template_bytes": APEX_DISK_TEMPLATE_BYTES,
            "pool64_bytes": APEX_POOL64_BYTES,
            "fat32_lfn_supported": False,
            "loader_dll_search_dirs": ["\\APEX\\"],
            "core_dll_exports": {k: len(v) for k, v in apex_exports.items()},
        },
        "qt_closure_measurements": {
            "pe_file_count": len(pe_files),
            "total_pe_bytes": total_bytes,
            "exceeds_16mib_disk_template": total_bytes > APEX_DISK_TEMPLATE_BYTES,
            "largest_pe_file": largest_file,
            "files_exceeding_2mib_pool64": files_exceeding_pool,
            "non_83_paths_count": len(non_83_paths),
            "non_83_paths": non_83_paths,
            "files_with_pdata_seh": pdata_users,
            "files_with_tls_callbacks": tls_users,
            "dlls_with_dllmain_entry": dllmain_users,
        },
        "win32_api_gap": {
            "missing_os_dll_count": len(missing_os_dlls),
            "missing_os_dlls": {d: len(ext_imports[d]) for d in missing_os_dlls},
            "missing_symbols_in_missing_os_dlls": total_missing_symbols_in_missing_dlls,
            "present_core_dll_gaps": present_os_dll_gaps,
            "missing_symbols_in_present_core_dlls": total_missing_symbols_in_present_dlls,
            "total_unresolved_win32_imports": (
                total_missing_symbols_in_missing_dlls + total_missing_symbols_in_present_dlls
            ),
        },
        "files": per_file_summary,
    }

    out_report.parent.mkdir(parents=True, exist_ok=True)
    out_report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(
        f"[WO8_PE_AUDIT] files={len(pe_files)} total_bytes={total_bytes} "
        f"over_2mib_pool={len(files_exceeding_pool)} non_83={len(non_83_paths)} "
        f"missing_dlls={len(missing_os_dlls)} unresolved_imports={report['win32_api_gap']['total_unresolved_win32_imports']}",
        flush=True,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
