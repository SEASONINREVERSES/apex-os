#!/usr/bin/env python3
"""Independent builder for M47-6 non-Qt stock MinGW-w64 PE64 qualification fixtures.

Builds all fixtures outside Makefile's ext_compat rules, from an isolated temporary
source directory, using stock x86_64-w64-mingw32-gcc (no -nostdlib Apex stubs and
no repository public/include/* headers).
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
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def run_cmd(cmd: list[str], cwd: Path) -> str:
    proc = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True, check=True)
    return proc.stdout + proc.stderr


def strip_pe64_relocations(pe_path: Path) -> None:
    """Set IMAGE_FILE_RELOCS_STRIPPED (0x0001) and clear BASERELOC dir (dir 5) in place."""
    data = bytearray(pe_path.read_bytes())
    if data[:2] != b"MZ":
        raise ValueError(f"{pe_path}: invalid MZ header")
    lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[lfanew : lfanew + 4] != b"PE\x00\x00":
        raise ValueError(f"{pe_path}: invalid PE signature")
    # COFF Characteristics is at lfanew + 4 + 18 = lfanew + 22
    chars = struct.unpack_from("<H", data, lfanew + 22)[0]
    chars |= 0x0001  # IMAGE_FILE_RELOCS_STRIPPED
    struct.pack_into("<H", data, lfanew + 22, chars)
    # OptionalHeader starts at lfanew + 24; PE32+ DataDirectory[5] is at +112 + 5*8 = +152
    opt_off = lfanew + 24
    opt_magic = struct.unpack_from("<H", data, opt_off)[0]
    if opt_magic != 0x020B:
        raise ValueError(f"{pe_path}: expected PE32+ (0x20B), got {hex(opt_magic)}")
    # Clear IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE (0x0040) & HIGH_ENTROPY_VA (0x0020)
    dll_chars = struct.unpack_from("<H", data, opt_off + 70)[0]
    dll_chars &= ~(0x0040 | 0x0020)
    struct.pack_into("<H", data, opt_off + 70, dll_chars)
    # Clear DataDirectory[5] (IMAGE_DIRECTORY_ENTRY_BASERELOC)
    struct.pack_into("<II", data, opt_off + 112 + 5 * 8, 0, 0)
    pe_path.write_bytes(data)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument(
        "--src-dir",
        type=Path,
        default=Path(__file__).resolve().parent / "fixtures",
    )
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--cc", default="x86_64-w64-mingw32-gcc")
    ap.add_argument("--ld", default="x86_64-w64-mingw32-ld")
    args = ap.parse_args()

    src_dir = args.src_dir.resolve()
    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    cc_ver = run_cmd([args.cc, "--version"], out_dir).splitlines()[0]
    ld_ver = run_cmd([args.ld, "--version"], out_dir).splitlines()[0]

    build_specs = [
        {
            "src": "m47_long_helper.c",
            "out": "libm47_long_helper-1.0.dll",
            "flags": ["-shared", "-O2", "-Wall", "-Wextra", "-Wl,--no-insert-timestamp"],
            "strip_relocs": False,
        },
        {
            "src": "m47_huge_34mib.c",
            "out": "libm47_huge_34mib-1.0.dll",
            "flags": ["-shared", "-O2", "-Wall", "-Wextra", "-Wl,--no-insert-timestamp"],
            "strip_relocs": False,
        },
        {
            "src": "m47_reloc_dll.c",
            "out": "libm47_reloc_alpha-1.0.dll",
            "flags": [
                "-shared", "-O2", "-Wall", "-Wextra",
                "-DRELOC_TAG=0xA1U",
                "-Wl,--no-insert-timestamp",
                "-Wl,--disable-dynamicbase",
                "-Wl,--image-base,0x142000000",
            ],
            "strip_relocs": False,
        },
        {
            "src": "m47_reloc_dll.c",
            "out": "libm47_reloc_beta-1.0.dll",
            "flags": [
                "-shared", "-O2", "-Wall", "-Wextra",
                "-DRELOC_TAG=0xB2U",
                "-Wl,--no-insert-timestamp",
                "-Wl,--disable-dynamicbase",
                "-Wl,--image-base,0x142000000",
            ],
            "strip_relocs": False,
        },
        {
            "src": "m47_reloc_dll.c",
            "out": "libm47_fixed_conflict.dll",
            "flags": [
                "-shared", "-O2", "-Wall", "-Wextra",
                "-DRELOC_TAG=0xC3U",
                "-Wl,--no-insert-timestamp",
                "-Wl,--disable-dynamicbase",
                "-Wl,--image-base,0x142000000",
            ],
            "strip_relocs": True,
        },
        {
            "src": "m47_tls_lifecycle.c",
            "out": "libm47_tls_lifecycle-1.0.dll",
            "flags": ["-shared", "-O2", "-Wall", "-Wextra", "-Wl,--no-insert-timestamp"],
            "strip_relocs": False,
        },
        {
            "src": "m47_unwind_dll.c",
            "out": "libm47_unwind-1.0.dll",
            "flags": [
                "-shared", "-O2", "-fno-omit-frame-pointer",
                "-Wall", "-Wextra", "-Wl,--no-insert-timestamp",
            ],
            "strip_relocs": False,
        },
        {
            "src": "m47_fail_init.c",
            "out": "libm47_fail_init-1.0.dll",
            "flags": ["-shared", "-O2", "-Wall", "-Wextra", "-Wl,--no-insert-timestamp"],
            "strip_relocs": False,
        },
        {
            "src": "m47qual.c",
            "out": "M47QUAL.EXE",
            "flags": ["-O2", "-fno-omit-frame-pointer", "-Wall", "-Wextra", "-Wl,--no-insert-timestamp"],
            "strip_relocs": False,
        },
    ]

    fixtures: dict[str, dict] = {}
    with tempfile.TemporaryDirectory(prefix="apex_m47_build_") as td:
        tmp = Path(td)
        for spec in build_specs:
            src_name = spec["src"]
            out_name = spec["out"]
            shutil.copy2(src_dir / src_name, tmp / src_name)
            cmd = [args.cc] + spec["flags"] + [src_name, "-o", out_name]
            run_cmd(cmd, tmp)
            built = tmp / out_name
            if spec["strip_relocs"]:
                strip_pe64_relocations(built)
            dst = out_dir / out_name
            shutil.copy2(built, dst)
            raw = dst.read_bytes()
            lfanew = struct.unpack_from("<I", raw, 0x3C)[0]
            opt_off = lfanew + 24
            if out_name == "libm47_huge_34mib-1.0.dll":
                assert len(raw) >= 34 * 1024 * 1024, f"{out_name} too small: {len(raw)}"
            elif out_name == "libm47_tls_lifecycle-1.0.dll":
                tls_rva, tls_sz = struct.unpack_from("<II", raw, opt_off + 112 + 9 * 8)
                assert tls_rva != 0 and tls_sz >= 40, f"{out_name} missing TLS dir 9"
            elif out_name == "libm47_unwind-1.0.dll":
                exc_rva, exc_sz = struct.unpack_from("<II", raw, opt_off + 112 + 3 * 8)
                assert exc_rva != 0 and exc_sz >= 12, f"{out_name} missing .pdata dir 3"
            elif out_name == "libm47_reloc_beta-1.0.dll":
                rel_rva, rel_sz = struct.unpack_from("<II", raw, opt_off + 112 + 5 * 8)
                assert rel_rva != 0 and rel_sz > 0, f"{out_name} missing .reloc dir 5" 
            fixtures[out_name] = {
                "source": src_name,
                "bytes": dst.stat().st_size,
                "sha256": sha256_file(dst),
                "strip_relocs": spec["strip_relocs"],
                "command": cmd,
            }

    manifest = {
        "schema": "apex-m47-pe64-fixtures-v1",
        "toolchain": {"cc": cc_ver, "ld": ld_ver},
        "isolated_build_dir": True,
        "uses_nostdlib": False,
        "uses_repo_headers": False,
        "fixtures": fixtures,
    }
    (out_dir / "m47_fixtures_manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    print(f"[M47_BUILD] Toolchain: {cc_ver}")
    for name, info in fixtures.items():
        print(f"[M47_BUILD] {name}: {info['bytes']} B sha256={info['sha256']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
