#!/usr/bin/env python3
"""Verify that all PE32+ IAT imports of given executables exist in built DLLs."""

from __future__ import annotations

import struct
import sys
from pathlib import Path


def _rva_to_off(b: bytes, pe_off: int, rva: int) -> int:
    num_sec = struct.unpack_from("<H", b, pe_off + 6)[0]
    opt_sz = struct.unpack_from("<H", b, pe_off + 20)[0]
    sec_off = pe_off + 24 + opt_sz
    for i in range(num_sec):
        so = sec_off + i * 40
        vs, va, rs, rp = struct.unpack_from("<IIII", b, so + 8)
        span = max(vs, rs)
        if va <= rva < va + span:
            return rp + (rva - va)
    raise ValueError(f"Unmapped RVA 0x{rva:x}")


def _read_cstr(b: bytes, off: int) -> str:
    end = b.index(b"\0", off)
    return b[off:end].decode("ascii", errors="replace")


def read_pe64_exports(dll_path: Path) -> set[str]:
    b = dll_path.read_bytes()
    pe_off = struct.unpack_from("<I", b, 0x3C)[0]
    if b[pe_off:pe_off + 4] != b"PE\0\0":
        raise ValueError(f"{dll_path}: invalid PE signature")
    magic = struct.unpack_from("<H", b, pe_off + 24)[0]
    if magic != 0x20B:
        raise ValueError(f"{dll_path}: not PE32+ (magic=0x{magic:x})")
    exp_rva, exp_sz = struct.unpack_from("<II", b, pe_off + 24 + 112)
    if exp_rva == 0 or exp_sz == 0:
        return set()
    eo = _rva_to_off(b, pe_off, exp_rva)
    n_names = struct.unpack_from("<I", b, eo + 24)[0]
    names_rva = struct.unpack_from("<I", b, eo + 32)[0]
    no = _rva_to_off(b, pe_off, names_rva)
    out: set[str] = set()
    for i in range(n_names):
        nr = struct.unpack_from("<I", b, no + i * 4)[0]
        out.add(_read_cstr(b, _rva_to_off(b, pe_off, nr)))
    return out


def read_pe64_imports(exe_path: Path) -> list[tuple[str, str]]:
    b = exe_path.read_bytes()
    pe_off = struct.unpack_from("<I", b, 0x3C)[0]
    if b[pe_off:pe_off + 4] != b"PE\0\0":
        raise ValueError(f"{exe_path}: invalid PE signature")
    magic = struct.unpack_from("<H", b, pe_off + 24)[0]
    if magic != 0x20B:
        raise ValueError(f"{exe_path}: not PE32+ (magic=0x{magic:x})")
    imp_rva, imp_sz = struct.unpack_from("<II", b, pe_off + 24 + 120)
    if imp_rva == 0 or imp_sz == 0:
        return []
    io = _rva_to_off(b, pe_off, imp_rva)
    pairs: list[tuple[str, str]] = []
    idx = 0
    while True:
        orig_thunk, _ts, _fwd, name_rva, first_thunk = struct.unpack_from(
            "<IIIII", b, io + idx * 20
        )
        idx += 1
        if orig_thunk == 0 and name_rva == 0 and first_thunk == 0:
            break
        dll = _read_cstr(b, _rva_to_off(b, pe_off, name_rva)).upper()
        t_rva = orig_thunk if orig_thunk != 0 else first_thunk
        to = _rva_to_off(b, pe_off, t_rva)
        ti = 0
        while True:
            val = struct.unpack_from("<Q", b, to + ti * 8)[0]
            ti += 1
            if val == 0:
                break
            if val & (1 << 63):
                pairs.append((dll, f"#{val & 0xFFFF}"))
            else:
                ho = _rva_to_off(b, pe_off, int(val & 0x7FFFFFFF))
                sym = _read_cstr(b, ho + 2)
                pairs.append((dll, sym))
    return pairs


def main(argv: list[str]) -> int:
    if len(argv) < 3:
        sys.stderr.write("Usage: check_pe64_imports.py <dll_dir> <exe1> [exe2 ...]\n")
        return 2
    dll_dir = Path(argv[1])
    exports: dict[str, set[str]] = {}
    for p in sorted(dll_dir.glob("*.DLL")):
        exports[p.name.upper()] = read_pe64_exports(p)
    missing: list[str] = []
    total_checked = 0
    for exe_s in argv[2:]:
        ep = Path(exe_s)
        if not ep.is_file():
            continue
        imps = read_pe64_imports(ep)
        total_checked += len(imps)
        for dll, sym in imps:
            if dll not in exports:
                missing.append(f"{ep.name}: unknown DLL {dll}!{sym}")
            elif sym not in exports[dll]:
                missing.append(f"{ep.name}: missing {dll}!{sym}")
    if missing:
        sys.stderr.write("[CHECK_PE64_IMPORTS] FAIL — unresolved PE32+ IAT imports:\n")
        for m in missing:
            sys.stderr.write(f"  - {m}\n")
        return 1
    print(f"[CHECK_PE64_IMPORTS] PASS ({len(argv) - 2} image(s), {total_checked} imports resolved cleanly)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
