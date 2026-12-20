#!/usr/bin/env python3
"""
Apex OS M52 — Win NT PE32+ Pre-Flight Import & Compatibility Auditor (apex-deps).

Inspects any Windows NT x64 PE32+ executable or DLL (or directory tree) against
Apex OS's live export surface:
  - Apex Core locked contracts (base/subsys/contracts/*.exports.json)
  - Optional Wine 10.0, Tier 2, Qt, or app-local DLL directories (--dll-dir)

Reports:
  - PE32+ header & directory summary (Subsystem, .reloc, .pdata, TLS, Delay-Load)
  - Resolved OS & local DLLs
  - Missing DLLs, missing named symbols, and ordinal-only imports
  - Machine-readable JSON (--json) and deterministic exit code (0=ready, 1=missing)

Supports --self-test offline with synthetic PE32+ binaries.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct
import sys
import tempfile

REPO_ROOT = Path(__file__).resolve().parent.parent

CORE_CONTRACT_NAMES = ("kernel32", "msvcrt", "user32", "gdi32")


def _rva_to_off(rva: int, secs: list[tuple[int, int, int, int]]) -> int | None:
    for va, vsz, rptr, rsz in secs:
        span = max(vsz, rsz)
        if va <= rva < va + span:
            off = rptr + (rva - va)
            if off >= 0:
                return off
    return None


def _read_cstr(data: bytes, off: int) -> str:
    if off < 0 or off >= len(data):
        return ""
    end = data.find(b"\x00", off)
    if end < 0:
        end = len(data)
    return data[off:end].decode("ascii", "replace")


def parse_pe64_metadata(pe_path: Path) -> dict[str, object]:
    data = pe_path.read_bytes()
    if len(data) < 0x80 or data[0:2] != b"MZ":
        raise ValueError(f"{pe_path}: not an MZ executable")
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if e_lfanew + 24 + 112 > len(data) or data[e_lfanew : e_lfanew + 4] != b"PE\x00\x00":
        raise ValueError(f"{pe_path}: invalid PE signature")

    machine, nsec, _, _, _, opt_sz, chars = struct.unpack_from("<HHIIIHH", data, e_lfanew + 4)
    opt_off = e_lfanew + 24
    magic = struct.unpack_from("<H", data, opt_off)[0]
    if machine != 0x8664 or magic != 0x020B:
        raise ValueError(f"{pe_path}: not AMD64 PE32+ (machine=0x{machine:04X}, magic=0x{magic:04X})")

    entry_rva = struct.unpack_from("<I", data, opt_off + 16)[0]
    image_base = struct.unpack_from("<Q", data, opt_off + 24)[0]
    size_of_image = struct.unpack_from("<I", data, opt_off + 56)[0]
    subsystem = struct.unpack_from("<H", data, opt_off + 68)[0]
    dll_chars = struct.unpack_from("<H", data, opt_off + 70)[0]
    num_dd = min(struct.unpack_from("<I", data, opt_off + 108)[0], 16)

    dds: list[tuple[int, int]] = []
    for i in range(16):
        if i < num_dd and opt_off + 112 + (i + 1) * 8 <= len(data):
            dds.append(struct.unpack_from("<II", data, opt_off + 112 + i * 8))
        else:
            dds.append((0, 0))

    secs: list[tuple[int, int, int, int]] = []
    sec_base = opt_off + opt_sz
    for i in range(nsec):
        off = sec_base + i * 40
        if off + 40 > len(data):
            break
        vsz, va, rsz, rptr = struct.unpack_from("<IIII", data, off + 8)
        secs.append((va, vsz, rptr, rsz))

    # Exports
    exports_named: set[str] = set()
    exports_ordinals: set[int] = set()
    exp_rva, exp_sz = dds[0]
    if exp_rva and exp_sz:
        eoff = _rva_to_off(exp_rva, secs)
        if eoff is not None and eoff + 40 <= len(data):
            ord_base, n_funcs, n_names, funcs_rva, names_rva, _ = struct.unpack_from(
                "<IIIIII", data, eoff + 16
            )
            foff = _rva_to_off(funcs_rva, secs)
            if foff is not None:
                for i in range(n_funcs):
                    if foff + (i + 1) * 4 <= len(data):
                        fn_rva = struct.unpack_from("<I", data, foff + i * 4)[0]
                        if fn_rva != 0:
                            exports_ordinals.add(ord_base + i)
            noff = _rva_to_off(names_rva, secs)
            if noff is not None:
                for i in range(n_names):
                    if noff + (i + 1) * 4 <= len(data):
                        nrva = struct.unpack_from("<I", data, noff + i * 4)[0]
                        nstr_off = _rva_to_off(nrva, secs)
                        if nstr_off is not None:
                            exports_named.add(_read_cstr(data, nstr_off))

    # Imports (Data Directory 1)
    imports_named: dict[str, set[str]] = {}
    imports_ordinals: dict[str, set[int]] = {}
    imp_rva, imp_sz = dds[1]
    if imp_rva and imp_sz:
        ioff = _rva_to_off(imp_rva, secs)
        while ioff is not None and ioff + 20 <= len(data):
            ot, _, _, nrva, ft = struct.unpack_from("<IIIII", data, ioff)
            if ot == 0 and nrva == 0 and ft == 0:
                break
            d_off = _rva_to_off(nrva, secs)
            dll = _read_cstr(data, d_off).upper() if d_off is not None else "UNKNOWN.DLL"
            thunk_rva = ot if ot else ft
            toff = _rva_to_off(thunk_rva, secs)
            named_set = imports_named.setdefault(dll, set())
            ord_set = imports_ordinals.setdefault(dll, set())
            while toff is not None and toff + 8 <= len(data):
                val = struct.unpack_from("<Q", data, toff)[0]
                if val == 0:
                    break
                if val & (1 << 63):
                    ord_set.add(int(val & 0xFFFF))
                else:
                    h_off = _rva_to_off(int(val & 0x7FFFFFFF), secs)
                    if h_off is not None and h_off + 2 < len(data):
                        named_set.add(_read_cstr(data, h_off + 2))
                toff += 8
            ioff += 20

    # Delay-load DLL names (Data Directory 13)
    delay_dlls: list[str] = []
    dly_rva, dly_sz = dds[13]
    if dly_rva and dly_sz:
        doff = _rva_to_off(dly_rva, secs)
        while doff is not None and doff + 32 <= len(data):
            attrs, name_rva, _, _, _, _, _, _ = struct.unpack_from("<IIIIIIII", data, doff)
            if attrs == 0 and name_rva == 0:
                break
            if name_rva:
                n_off = _rva_to_off(name_rva, secs)
                if n_off is not None:
                    delay_dlls.append(_read_cstr(data, n_off).upper())
            doff += 32

    return {
        "file": str(pe_path),
        "name": pe_path.name.upper(),
        "is_dll": bool(chars & 0x2000),
        "image_base": f"0x{image_base:016X}",
        "entry_rva": f"0x{entry_rva:08X}",
        "size_of_image": size_of_image,
        "subsystem": subsystem,
        "nx_compat": bool(dll_chars & 0x0100),
        "dynamic_base": bool(dll_chars & 0x0040),
        "has_pdata": bool(dds[3][0] and dds[3][1]),
        "pdata_size": dds[3][1],
        "has_reloc": bool(dds[5][0] and dds[5][1]),
        "has_tls": bool(dds[9][0] and dds[9][1]),
        "delay_load_dlls": sorted(set(delay_dlls)),
        "exports_named": exports_named,
        "exports_ordinals": exports_ordinals,
        "imports_named": imports_named,
        "imports_ordinals": imports_ordinals,
    }


def load_apex_export_surface(
    repo_root: Path, dll_dirs: list[Path]
) -> tuple[dict[str, set[str]], dict[str, set[int]], dict[str, str]]:
    named: dict[str, set[str]] = {}
    ordinals: dict[str, set[int]] = {}
    sources: dict[str, str] = {}

    contracts_dir = repo_root / "base" / "subsys" / "contracts"
    for cname in CORE_CONTRACT_NAMES:
        cp = contracts_dir / f"{cname}.exports.json"
        if cp.is_file():
            c = json.loads(cp.read_text(encoding="utf-8"))
            dname = c["dll_name"].upper()
            named[dname] = {e["name"] for e in c["exports"]}
            ordinals[dname] = {int(e["ordinal"]) for e in c["exports"]}
            sources[dname] = f"contract:{cp.name}"

    for ddir in dll_dirs:
        if not ddir.is_dir():
            continue
        for fp in sorted(ddir.rglob("*")):
            if not fp.is_file() or fp.suffix.lower() != ".dll":
                continue
            try:
                meta = parse_pe64_metadata(fp)
            except ValueError:
                continue
            dname = str(meta["name"])
            if dname not in named:
                named[dname] = set(meta["exports_named"])  # type: ignore[arg-type]
                ordinals[dname] = set(meta["exports_ordinals"])  # type: ignore[arg-type]
                sources[dname] = str(fp)
    return named, ordinals, sources


def audit_targets(
    targets: list[Path], repo_root: Path, dll_dirs: list[Path]
) -> dict[str, object]:
    pe_files: list[Path] = []
    extra_dirs = list(dll_dirs)
    for t in targets:
        if t.is_dir():
            extra_dirs.append(t)
            pe_files.extend(
                sorted(p for p in t.rglob("*") if p.is_file() and p.suffix.lower() in (".exe", ".dll"))
            )
        elif t.is_file():
            extra_dirs.append(t.parent)
            pe_files.append(t)
        else:
            raise FileNotFoundError(f"Target not found: {t}")

    avail_named, avail_ords, avail_src = load_apex_export_surface(repo_root, extra_dirs)

    missing_dlls: set[str] = set()
    missing_symbols: dict[str, set[str]] = {}
    missing_ordinals: dict[str, set[int]] = {}
    resolved_dlls: dict[str, str] = {}
    target_reports: list[dict[str, object]] = []
    total_refs = 0

    for pe in pe_files:
        meta = parse_pe64_metadata(pe)
        imp_named: dict[str, set[str]] = meta["imports_named"]  # type: ignore[assignment]
        imp_ords: dict[str, set[int]] = meta["imports_ordinals"]  # type: ignore[assignment]

        pe_missing_dlls: list[str] = []
        pe_missing_syms: dict[str, list[str]] = {}

        for dll in sorted(set(imp_named.keys()) | set(imp_ords.keys())):
            syms = imp_named.get(dll, set())
            ords = imp_ords.get(dll, set())
            total_refs += len(syms) + len(ords)
            if dll not in avail_named:
                missing_dlls.add(dll)
                pe_missing_dlls.append(dll)
                if syms:
                    missing_symbols.setdefault(dll, set()).update(syms)
                    pe_missing_syms[dll] = sorted(syms)
                if ords:
                    missing_ordinals.setdefault(dll, set()).update(ords)
            else:
                resolved_dlls[dll] = avail_src[dll]
                ms = syms - avail_named[dll]
                mo = ords - avail_ords.get(dll, set())
                if ms:
                    missing_symbols.setdefault(dll, set()).update(ms)
                    pe_missing_syms[dll] = sorted(ms)
                if mo:
                    missing_ordinals.setdefault(dll, set()).update(mo)

        target_reports.append({
            "name": meta["name"],
            "file": meta["file"],
            "subsystem": meta["subsystem"],
            "has_pdata": meta["has_pdata"],
            "pdata_size": meta["pdata_size"],
            "has_reloc": meta["has_reloc"],
            "has_tls": meta["has_tls"],
            "delay_load_dlls": meta["delay_load_dlls"],
            "imported_dll_count": len(set(imp_named.keys()) | set(imp_ords.keys())),
            "missing_dlls": sorted(pe_missing_dlls),
            "missing_symbols": pe_missing_syms,
        })

    closure_complete = (
        len(missing_dlls) == 0 and len(missing_symbols) == 0 and len(missing_ordinals) == 0
    )
    return {
        "schema": "apex-deps-v1",
        "audited_pe_count": len(pe_files),
        "available_dll_count": len(avail_named),
        "checked_import_refs": total_refs,
        "closure_complete": closure_complete,
        "resolved_dlls": dict(sorted(resolved_dlls.items())),
        "missing_dlls": sorted(missing_dlls),
        "missing_symbols": {k: sorted(v) for k, v in sorted(missing_symbols.items())},
        "missing_ordinals": {k: sorted(v) for k, v in sorted(missing_ordinals.items())},
        "targets": target_reports,
    }


def _make_synthetic_pe64(imports: dict[str, list[str]]) -> bytes:
    """Build a minimal valid PE32+ binary with an .idata section for offline self-tests."""
    hdr = bytearray(0x200)
    hdr[0:2] = b"MZ"
    struct.pack_into("<I", hdr, 0x3C, 0x80)
    hdr[0x80:0x84] = b"PE\x00\x00"
    # COFF: Machine=0x8664, Sections=1, OptSize=0xF0, Chars=0x0022
    struct.pack_into("<HHIIIHH", hdr, 0x84, 0x8664, 1, 0, 0, 0, 0xF0, 0x0022)
    opt = 0x98
    struct.pack_into("<H", hdr, opt, 0x020B)
    struct.pack_into("<I", hdr, opt + 16, 0x1000)
    struct.pack_into("<Q", hdr, opt + 24, 0x140000000)
    struct.pack_into("<I", hdr, opt + 56, 0x2000)
    struct.pack_into("<I", hdr, opt + 60, 0x200)
    struct.pack_into("<H", hdr, opt + 68, 3)  # CUI
    struct.pack_into("<H", hdr, opt + 70, 0x0100)  # NX_COMPAT
    struct.pack_into("<I", hdr, opt + 108, 16)

    # Build .idata at RVA 0x1000, raw 0x200
    idata = bytearray()
    n_dlls = len(imports)
    desc_sz = (n_dlls + 1) * 20
    idata.extend(b"\x00" * desc_sz)
    rva_base = 0x1000
    for idx, (dll_name, syms) in enumerate(imports.items()):
        name_rva = rva_base + len(idata)
        idata.extend(dll_name.encode("ascii") + b"\x00")
        while len(idata) % 8:
            idata.append(0)
        thunk_rva = rva_base + len(idata)
        thunk_off = len(idata)
        idata.extend(b"\x00" * ((len(syms) + 1) * 8))
        for si, sym in enumerate(syms):
            hn_rva = rva_base + len(idata)
            idata.extend(b"\x00\x00" + sym.encode("ascii") + b"\x00")
            if len(idata) % 2:
                idata.append(0)
            struct.pack_into("<Q", idata, thunk_off + si * 8, hn_rva)
        struct.pack_into("<IIIII", idata, idx * 20, thunk_rva, 0, 0, name_rva, thunk_rva)

    raw_sz = ((len(idata) + 0x1FF) // 0x200) * 0x200
    idata.extend(b"\x00" * (raw_sz - len(idata)))
    # Import data directory (index 1)
    struct.pack_into("<II", hdr, opt + 112 + 8, rva_base, desc_sz)
    # Section header
    sec = opt + 0xF0
    hdr[sec : sec + 8] = b".idata\x00\x00"
    struct.pack_into("<IIII", hdr, sec + 8, len(idata), rva_base, raw_sz, 0x200)
    struct.pack_into("<I", hdr, sec + 36, 0xC0000040)
    return bytes(hdr) + bytes(idata)


def run_self_test(repo_root: Path) -> int:
    with tempfile.TemporaryDirectory(prefix="apex_deps_st_") as td:
        tdp = Path(td)
        ok_pe = tdp / "OK.EXE"
        ok_pe.write_bytes(_make_synthetic_pe64({"KERNEL32.DLL": ["ExitProcess", "GetTickCount"]}))
        r_ok = audit_targets([ok_pe], repo_root, [])
        assert r_ok["closure_complete"] is True, f"Expected OK.EXE closure complete: {r_ok}"

        miss_dll = tdp / "MISS_DLL.EXE"
        miss_dll.write_bytes(_make_synthetic_pe64({"NONEXISTENT_M52.DLL": ["FakeFunc"]}))
        r_md = audit_targets([miss_dll], repo_root, [])
        assert r_md["closure_complete"] is False
        assert "NONEXISTENT_M52.DLL" in r_md["missing_dlls"]  # type: ignore[operator]

        miss_sym = tdp / "MISS_SYM.EXE"
        miss_sym.write_bytes(_make_synthetic_pe64({"KERNEL32.DLL": ["ExitProcess", "UnimplementedM52Api"]}))
        r_ms = audit_targets([miss_sym], repo_root, [])
        assert r_ms["closure_complete"] is False
        assert r_ms["missing_symbols"] == {"KERNEL32.DLL": ["UnimplementedM52Api"]}

    print("[APEX_DEPS_SELF_TEST] PASS (3/3 valid-closure, missing-DLL & missing-symbol PE32+ audits verified)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Audit Windows NT PE32+ binaries against Apex OS export contracts.")
    ap.add_argument("targets", nargs="*", help="PE32+ .exe/.dll files or directories to audit")
    ap.add_argument("--repo-root", default=str(REPO_ROOT), help="Path to apex-os repository root")
    ap.add_argument("--dll-dir", action="append", default=[], help="Additional DLL directory (repeatable)")
    ap.add_argument("--json", action="store_true", help="Emit JSON report")
    ap.add_argument("--self-test", action="store_true", help="Run offline synthetic PE32+ self-test")
    args = ap.parse_args()

    repo_root = Path(args.repo_root).resolve()
    if args.self_test:
        return run_self_test(repo_root)
    if not args.targets:
        ap.error("Specify one or more PE32+ targets or --self-test")

    report = audit_targets(
        [Path(t).resolve() for t in args.targets],
        repo_root,
        [Path(d).resolve() for d in args.dll_dir],
    )
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        status = "READY" if report["closure_complete"] else "MISSING_IMPORTS"
        print(
            f"[APEX_DEPS] status={status} audited={report['audited_pe_count']} "
            f"refs={report['checked_import_refs']} available_dlls={report['available_dll_count']}"
        )
        if report["missing_dlls"]:
            print(f"  Missing DLLs   : {', '.join(report['missing_dlls'])}")  # type: ignore[arg-type]
        if report["missing_symbols"]:
            for dll, syms in report["missing_symbols"].items():  # type: ignore[union-attr]
                print(f"  Missing {dll}: {', '.join(syms)}")
        if report["missing_ordinals"]:
            for dll, ords in report["missing_ordinals"].items():  # type: ignore[union-attr]
                print(f"  Missing ordinals {dll}: {', '.join(str(o) for o in ords)}")
    return 0 if report["closure_complete"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
