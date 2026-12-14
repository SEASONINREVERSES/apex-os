#!/usr/bin/env python3
"""Independent builder for M45 WO 4 external AMD64 PE console fixtures.

Builds fixtures completely outside Makefile's ext_compat rules, from an isolated
temporary source directory, using stock x86_64-w64-mingw32-gcc (no -nostdlib
Apex stubs and no repository public/include/* headers).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def run_cmd(cmd: list[str], cwd: Path) -> str:
    proc = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True, check=True)
    return proc.stdout + proc.stderr


def build_s2mach_pe32(out_path: Path) -> None:
    """Create a deterministic 1024-byte valid-header PE32 (i386, Machine=0x014C).

    Ensures raw_size - e_lfanew >= 4 + 20 + 240 (264) so Pe64LoadImage reaches
    its coff->Machine != 0x8664 check rather than failing the length guard.
    """
    buf = bytearray(1024)
    e_lfanew = 0x80
    buf[0:2] = b"MZ"
    struct.pack_into("<I", buf, 0x3C, e_lfanew)
    buf[e_lfanew : e_lfanew + 4] = b"PE\x00\x00"
    coff_off = e_lfanew + 4
    # Machine=0x014C (i386), NumberOfSections=1, SizeOfOptionalHeader=0xE0, Characteristics=0x0102
    struct.pack_into("<HHIIIHH", buf, coff_off, 0x014C, 1, 0, 0, 0, 0x00E0, 0x0102)
    opt_off = coff_off + 20
    # PE32 optional header magic 0x010B
    struct.pack_into("<H", buf, opt_off, 0x010B)
    struct.pack_into("<I", buf, opt_off + 16, 0x1000)  # AddressOfEntryPoint
    struct.pack_into("<I", buf, opt_off + 28, 0x00400000)  # ImageBase
    struct.pack_into("<I", buf, opt_off + 32, 0x1000)  # SectionAlignment
    struct.pack_into("<I", buf, opt_off + 36, 0x0200)  # FileAlignment
    struct.pack_into("<I", buf, opt_off + 56, 0x2000)  # SizeOfImage
    struct.pack_into("<I", buf, opt_off + 60, 0x0200)  # SizeOfHeaders
    struct.pack_into("<H", buf, opt_off + 68, 3)  # IMAGE_SUBSYSTEM_WINDOWS_CUI
    struct.pack_into("<I", buf, opt_off + 92, 16)  # NumberOfRvaAndSizes
    sec_off = opt_off + 0xE0
    buf[sec_off : sec_off + 8] = b".text\x00\x00\x00"
    struct.pack_into("<IIIIIIHHI", buf, sec_off + 8, 0x40, 0x1000, 0x0200, 0x0200, 0, 0, 0, 0, 0x60000020)
    # Fill .text with INT3 plus unmistakable never-emit sentinel string
    buf[0x200:0x400] = b"\xcc" * 0x200
    sentinel = b"[WO4_NEG_SENTINEL] S2MACH_ENTERED_UNEXPECTEDLY\n\x00"
    buf[0x210 : 0x210 + len(sentinel)] = sentinel
    out_path.write_bytes(bytes(buf))


def parse_pe_summary(path: Path) -> dict:
    data = path.read_bytes()
    assert data[:2] == b"MZ", f"{path.name}: bad MZ magic"
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[e_lfanew : e_lfanew + 4] == b"PE\x00\x00", f"{path.name}: bad PE signature"
    coff_off = e_lfanew + 4
    machine, nsec, ts, _, _, opt_sz, chars = struct.unpack_from("<HHIIIHH", data, coff_off)
    opt_off = coff_off + 20
    magic = struct.unpack_from("<H", data, opt_off)[0]
    sec_off = opt_off + opt_sz
    sections = []
    for i in range(nsec):
        so = sec_off + i * 40
        name = data[so : so + 8].rstrip(b"\x00").decode("latin-1")
        vsz, va, rsz, rptr = struct.unpack_from("<IIII", data, so + 8)
        schars = struct.unpack_from("<I", data, so + 36)[0]
        sections.append({
            "name": name,
            "va": hex(va),
            "vsize": hex(vsz),
            "rptr": hex(rptr),
            "rsize": hex(rsz),
            "characteristics": hex(schars),
        })

    def rva_to_off(rva: int) -> int | None:
        for s in sections:
            va = int(s["va"], 16)
            rsize = int(s["rsize"], 16)
            rptr = int(s["rptr"], 16)
            if va <= rva < va + rsize:
                return rptr + (rva - va)
        return None

    def read_cstr(off: int) -> str:
        end = data.index(b"\x00", off)
        return data[off:end].decode("ascii", errors="replace")

    imports: dict[str, list[str]] = {}
    info: dict = {
        "file": path.name,
        "bytes": len(data),
        "sha256": sha256_file(path),
        "e_lfanew": hex(e_lfanew),
        "bytes_from_nt": len(data) - e_lfanew,
        "machine": hex(machine),
        "optional_magic": hex(magic),
        "timestamp": hex(ts),
        "characteristics": hex(chars),
        "sections": sections,
    }
    if magic == 0x020B:
        entry = struct.unpack_from("<I", data, opt_off + 16)[0]
        img_base = struct.unpack_from("<Q", data, opt_off + 24)[0]
        img_size = struct.unpack_from("<I", data, opt_off + 56)[0]
        subsys = struct.unpack_from("<H", data, opt_off + 68)[0]
        dll_chars = struct.unpack_from("<H", data, opt_off + 70)[0]
        dd_off = opt_off + 112
        imp_rva, imp_sz = struct.unpack_from("<II", data, dd_off + 8)
        exc_rva, exc_sz = struct.unpack_from("<II", data, dd_off + 24)
        rel_rva, rel_sz = struct.unpack_from("<II", data, dd_off + 40)
        info.update({
            "entry_rva": hex(entry),
            "image_base": hex(img_base),
            "size_of_image": hex(img_size),
            "subsystem": subsys,
            "dll_characteristics": hex(dll_chars),
            "exception_dir": {"rva": hex(exc_rva), "size": exc_sz},
            "basereloc_dir": {"rva": hex(rel_rva), "size": rel_sz},
        })
        if imp_rva and imp_sz:
            doff = rva_to_off(imp_rva)
            assert doff is not None
            while True:
                oft, dts, fwd, name_rva, ft = struct.unpack_from("<IIIII", data, doff)
                doff += 20
                if oft == 0 and dts == 0 and fwd == 0 and name_rva == 0 and ft == 0:
                    break
                noff = rva_to_off(name_rva)
                assert noff is not None
                dll = read_cstr(noff)
                thunk_rva = oft if oft != 0 else ft
                toff = rva_to_off(thunk_rva)
                assert toff is not None
                syms = imports.setdefault(dll.upper(), [])
                while True:
                    val = struct.unpack_from("<Q", data, toff)[0]
                    toff += 8
                    if val == 0:
                        break
                    if val & (1 << 63):
                        syms.append(f"#{val & 0xFFFF}")
                    else:
                        ibn = rva_to_off(val & 0x7FFFFFFF)
                        assert ibn is not None
                        syms.append(read_cstr(ibn + 2))
    info["imports"] = imports
    return info


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--src-dir", type=Path, default=Path(__file__).resolve().parent)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--cc", default="x86_64-w64-mingw32-gcc")
    ap.add_argument("--ld", default="x86_64-w64-mingw32-ld")
    ap.add_argument("--dlltool", default="x86_64-w64-mingw32-dlltool")
    ap.add_argument("--objdump", default="x86_64-w64-mingw32-objdump")
    args = ap.parse_args()

    src_dir = args.src_dir.resolve()
    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    cc_ver = run_cmd([args.cc, "--version"], out_dir).splitlines()[0]
    ld_ver = run_cmd([args.ld, "--version"], out_dir).splitlines()[0]
    dt_ver = run_cmd([args.dlltool, "--version"], out_dir).splitlines()[0]

    build_cmds: dict[str, list[str]] = {}
    with tempfile.TemporaryDirectory(prefix="apex_wo4_build_") as td:
        tmp = Path(td)
        for name in ("s2pos.c", "s2nodll.c", "s2nosym.c"):
            shutil.copy2(src_dir / name, tmp / name)

        # Synthetic minimal import libs for isolated negative controls
        (tmp / "s2miss99.def").write_text("LIBRARY S2MISS99.DLL\nEXPORTS\n    MissingFn\n", encoding="ascii")
        run_cmd([args.dlltool, "-m", "i386:x86-64", "-d", "s2miss99.def", "-l", "libs2miss99.a"], tmp)

        (tmp / "k32miss.def").write_text("LIBRARY KERNEL32.DLL\nEXPORTS\n    ApexMissingSymM45\n", encoding="ascii")
        run_cmd([args.dlltool, "-m", "i386:x86-64", "-d", "k32miss.def", "-l", "libk32miss.a"], tmp)

        c_pos = [args.cc, "-O2", "-Wall", "-Wextra", "-Wl,--no-insert-timestamp", "s2pos.c", "-o", "S2POS.EXE"]
        c_nodll = [args.cc, "-O2", "-Wall", "-Wextra", "-Wl,--no-insert-timestamp", "s2nodll.c", "-L.", "-ls2miss99", "-o", "S2NODLL.EXE"]
        c_nosym = [args.cc, "-O2", "-Wall", "-Wextra", "-Wl,--no-insert-timestamp", "s2nosym.c", "-L.", "-lk32miss", "-o", "S2NOSYM.EXE"]
        for fname, cmd in (("S2POS.EXE", c_pos), ("S2NODLL.EXE", c_nodll), ("S2NOSYM.EXE", c_nosym)):
            run_cmd(cmd, tmp)
            shutil.copy2(tmp / fname, out_dir / fname)
            build_cmds[fname] = cmd

        build_s2mach_pe32(out_dir / "S2MACH.EXE")
        build_cmds["S2MACH.EXE"] = ["python3", "build_wo4_fixtures.py::build_s2mach_pe32"]

    fixtures = {}
    for fname in ("S2POS.EXE", "S2MACH.EXE", "S2NODLL.EXE", "S2NOSYM.EXE"):
        fpath = out_dir / fname
        summary = parse_pe_summary(fpath)
        summary["command"] = build_cmds[fname]
        fixtures[fname] = summary
        if fname != "S2MACH.EXE":
            dump = run_cmd([args.objdump, "-p", str(fpath)], out_dir)
            (out_dir / f"{fname}.objdump.txt").write_text(dump, encoding="utf-8", errors="replace")

    # Sanity assertions on negative fixtures
    assert fixtures["S2MACH.EXE"]["machine"] == "0x14c"
    assert fixtures["S2MACH.EXE"]["bytes_from_nt"] >= 264
    nodll_imps = {k.upper(): v for k, v in fixtures["S2NODLL.EXE"]["imports"].items()}
    assert "MissingFn" in nodll_imps.get("S2MISS99.DLL", []), f"S2NODLL missing S2MISS99.DLL!MissingFn: {nodll_imps}"
    nosym_imps = {k.upper(): v for k, v in fixtures["S2NOSYM.EXE"]["imports"].items()}
    assert "ApexMissingSymM45" in nosym_imps.get("KERNEL32.DLL", []), f"S2NOSYM missing KERNEL32.DLL!ApexMissingSymM45: {nosym_imps}"
    pos_imps = {k.upper(): v for k, v in fixtures["S2POS.EXE"]["imports"].items()}
    for req in ("GetStdHandle", "WriteFile", "ExitProcess"):
        assert req in pos_imps.get("KERNEL32.DLL", []), f"S2POS missing KERNEL32.DLL!{req}: {pos_imps}"

    manifest = {
        "schema": "apex-m45-wo4-fixtures-v1",
        "toolchain": {
            "cc": cc_ver,
            "ld": ld_ver,
            "dlltool": dt_ver,
        },
        "isolated_build_dir": True,
        "uses_nostdlib": False,
        "uses_repo_headers": False,
        "fixtures": fixtures,
    }
    (out_dir / "wo4_fixtures_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"[WO4_BUILD] Toolchain: {cc_ver}")
    for fname, info in fixtures.items():
        print(f"[WO4_BUILD] {fname}: {info['bytes']} B sha256={info['sha256']} machine={info['machine']}")
        for dll, syms in info["imports"].items():
            print(f"  import {dll} ({len(syms)}): {', '.join(syms)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
