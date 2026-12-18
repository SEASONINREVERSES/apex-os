#!/usr/bin/env python3
"""Apex OS M48 — Hermetic Offline Reproducible Upstream Wine 10.0 PE64 DLL Builder.

Builds genuine upstream Wine 10.0 PE32+ DLLs (SHLWAPI.DLL, VERSION.DLL) offline
using pinned x86_64-w64-mingw32-gcc inside the WO 7 build container:
  1. Verifies third_party/wine/UPSTREAM_PIN.json (zero silent edits).
  2. Generates import libraries (libapex_kernel32.a, libapex_msvcrt.a) strictly
     from base/subsys/contracts/{kernel32,msvcrt}.exports.json so linking any
     unexported symbol fails at compile time.
  3. Compiles SHLWAPI.DLL and VERSION.DLL TWICE in isolated build dirs and
     asserts bit-for-bit SHA-256 identity (Build 1 == Build 2).
  4. Statically audits PE32+ import tables (100% within locked 331 core exports),
     relocation directory (.reloc), and x64 unwind directory (.pdata).
  5. Emits the LGPL-2.1 corresponding-source bundle (m48-wine-10.0-corresponding-source.tar.gz)
     for M50 binary-to-source parity verification.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tarfile
from pathlib import Path

SOURCE_DATE_EPOCH = "1737417600"  # 2025-01-21T00:00:00Z (Wine 10.0 release date)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def run_cmd(cmd: list[str], cwd: Path, env: dict[str, str] | None = None) -> None:
    r = subprocess.run(cmd, cwd=str(cwd), env=env, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(f"[M48_BUILD] CMD FAILED ({r.returncode}): {' '.join(cmd)}\n")
        if r.stdout:
            sys.stderr.write(r.stdout + "\n")
        if r.stderr:
            sys.stderr.write(r.stderr + "\n")
        raise RuntimeError(f"Command failed: {' '.join(cmd)}")


def generate_apex_implibs(repo: Path, workdir: Path, dlltool: str) -> tuple[Path, Path]:
    """Generate .a import libraries strictly from Apex's locked core ABI contracts."""
    libs: list[Path] = []
    for name in ("kernel32", "msvcrt"):
        contract = json.loads(
            (repo / "base" / "subsys" / "contracts" / f"{name}.exports.json").read_text(
                encoding="utf-8"
            )
        )
        dll_name = contract["dll_name"]
        def_lines = [f"LIBRARY {dll_name}", "EXPORTS"]
        for exp in contract["exports"]:
            sym = exp["name"]
            if exp.get("kind") == "DATA":
                def_lines.append(f"    {sym} DATA")
            else:
                def_lines.append(f"    {sym}")
        def_path = workdir / f"apex_{name}.def"
        lib_path = workdir / f"libapex_{name}.a"
        def_path.write_text("\n".join(def_lines) + "\n", encoding="utf-8")
        run_cmd(
            [
                dlltool,
                "--deterministic-libraries",
                "--temp-prefix",
                f"apex_{name}",
                "-m",
                "i386:x86-64",
                "-d",
                def_path.name,
                "-l",
                lib_path.name,
                "-D",
                dll_name,
            ],
            cwd=workdir,
        )
        libs.append(lib_path)
    return libs[0], libs[1]


def audit_pe64_dll(dll_path: Path, allowed_imports: dict[str, set[str]]) -> dict[str, object]:
    """Verify PE32+ imports are 100% within locked core contracts, and .reloc + .pdata exist."""
    data = dll_path.read_bytes()
    if len(data) < 0x40 or data[:2] != b"MZ":
        raise ValueError(f"{dll_path.name}: missing MZ signature")
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e_lfanew : e_lfanew + 4] != b"PE\x00\x00":
        raise ValueError(f"{dll_path.name}: missing PE signature")
    coff_off = e_lfanew + 4
    machine, num_sec, _ts, _sym, _nsym, opt_sz, chars = struct.unpack_from("<HHIIIHH", data, coff_off)
    if machine != 0x8664:
        raise ValueError(f"{dll_path.name}: expected AMD64 machine 0x8664, got {hex(machine)}")
    opt_off = coff_off + 20
    if struct.unpack_from("<H", data, opt_off)[0] != 0x20B:
        raise ValueError(f"{dll_path.name}: expected PE32+ magic 0x20B")

    dd_off = opt_off + 112
    dirs = [struct.unpack_from("<II", data, dd_off + i * 8) for i in range(16)]
    exp_rva, exp_sz = dirs[0]
    imp_rva, imp_sz = dirs[1]
    exc_rva, exc_sz = dirs[3]
    rel_rva, rel_sz = dirs[5]

    if exp_rva == 0 or exp_sz == 0:
        raise ValueError(f"{dll_path.name}: missing Export Directory")
    if rel_rva == 0 or rel_sz == 0:
        raise ValueError(f"{dll_path.name}: missing Base Relocation Directory (.reloc)")
    if exc_rva == 0 or exc_sz == 0:
        raise ValueError(f"{dll_path.name}: missing Exception Directory (.pdata)")

    sec_off = opt_off + opt_sz
    sections: list[tuple[int, int, int, int]] = []
    for i in range(num_sec):
        s_off = sec_off + i * 40
        vsize, vaddr, raw_sz, raw_ptr = struct.unpack_from("<IIII", data, s_off + 8)
        sections.append((vaddr, vsize, raw_ptr, raw_sz))

    def rva_to_off(rva: int) -> int:
        for vaddr, vsize, raw_ptr, raw_sz in sections:
            if vaddr <= rva < vaddr + max(vsize, raw_sz):
                return raw_ptr + (rva - vaddr)
        raise ValueError(f"{dll_path.name}: RVA 0x{rva:x} out of sections")

    def read_cstr(off: int) -> str:
        end = data.find(b"\x00", off)
        return data[off:end].decode("ascii", errors="replace")

    imported: dict[str, list[str]] = {}
    if imp_rva and imp_sz:
        desc_off = rva_to_off(imp_rva)
        while True:
            orig_thunk, _td, _fc, name_rva, first_thunk = struct.unpack_from("<IIIII", data, desc_off)
            if orig_thunk == 0 and name_rva == 0 and first_thunk == 0:
                break
            dll_imp = read_cstr(rva_to_off(name_rva)).upper()
            if dll_imp not in allowed_imports:
                raise ValueError(f"{dll_path.name}: forbidden import DLL {dll_imp!r}")
            thunk_rva = orig_thunk if orig_thunk else first_thunk
            t_off = rva_to_off(thunk_rva)
            syms: list[str] = []
            while True:
                val = struct.unpack_from("<Q", data, t_off)[0]
                if val == 0:
                    break
                if val & (1 << 63):
                    raise ValueError(f"{dll_path.name}: ordinal import from {dll_imp} not permitted")
                hint_off = rva_to_off(int(val & 0x7FFFFFFF))
                sym = read_cstr(hint_off + 2)
                if sym not in allowed_imports[dll_imp]:
                    raise ValueError(
                        f"{dll_path.name}: symbol {dll_imp}!{sym} NOT in Apex locked core ABI contracts!"
                    )
                syms.append(sym)
                t_off += 8
            imported[dll_imp] = sorted(syms)
            desc_off += 20

    return {
        "file": dll_path.name,
        "size": len(data),
        "sha256": sha256_file(dll_path),
        "has_reloc": True,
        "has_pdata": True,
        "imports": imported,
    }


def build_once(
    repo: Path,
    out_dir: Path,
    gcc: str,
    dlltool: str,
    env: dict[str, str],
) -> dict[str, Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    lib_k32, lib_crt = generate_apex_implibs(repo, out_dir, dlltool)

    shim_dir = repo / "tools" / "m48_wine" / "shim"
    wine_kb = repo / "third_party" / "imported" / "wine-10.0" / "dlls" / "kernelbase"

    common_cflags = [
        "-O2",
        "-fno-ident",
        "-fno-asynchronous-unwind-tables",
        "-funwind-tables",
        "-Wno-attributes",
        "-Wno-unused-function",
        "-Wno-unused-variable",
        "-Wno-unused-parameter",
        "-Wno-missing-field-initializers",
        "-Wno-pointer-sign",
        "-Wno-incompatible-pointer-types",
        f"-fdebug-prefix-map={repo}=/apex-src",
        f"-ffile-prefix-map={repo}=/apex-src",
        "-D_WIN32_WINNT=0x0A00",
        "-DWINVER=0x0A00",
        "-D__WINESRC__",
        "-D_SHLWAPI_",
        "-I", str(shim_dir),
    ]
    common_ldflags = [
        "-shared",
        "-nostdlib",
        "-Wl,--entry,DllMain",
        "-Wl,--no-insert-timestamp",
        "-Wl,--dynamicbase",
        "-Wl,--nxcompat",
        "-Wl,--high-entropy-va",
        "-Wl,--gc-sections",
    ]

    # Compile shim per DLL so SHLWAPI.DLL binds __imp_CharNextA/CharPrevA/lstrcmpA/lstrcmpW
    # directly to wine_string.o's strong symbols without weak-symbol --gc-sections relocation drift
    shim_shlwapi_obj = out_dir / "apex_wine_shim_shlwapi.o"
    run_cmd(
        [gcc, *common_cflags, "-DAPEX_SHLWAPI_BUILD", "-c", str(shim_dir / "apex_wine_shim.c"), "-o", shim_shlwapi_obj.name],
        cwd=out_dir,
        env=env,
    )
    shim_obj = out_dir / "apex_wine_shim.o"
    run_cmd(
        [gcc, *common_cflags, "-c", str(shim_dir / "apex_wine_shim.c"), "-o", shim_obj.name],
        cwd=out_dir,
        env=env,
    )

    # 1. SHLWAPI.DLL (Wine 10.0 path.c + string.c)
    path_obj = out_dir / "wine_path.o"
    str_obj = out_dir / "wine_string.o"
    run_cmd(
        [gcc, *common_cflags, "-c", str(wine_kb / "path.c"), "-o", path_obj.name],
        cwd=out_dir,
        env=env,
    )
    run_cmd(
        [gcc, *common_cflags, "-c", str(wine_kb / "string.c"), "-o", str_obj.name],
        cwd=out_dir,
        env=env,
    )
    shlwapi_dll = out_dir / "SHLWAPI.DLL"
    run_cmd(
        [
            gcc,
            *common_ldflags,
            "-Wl,--image-base,0x192000000",
            str(shim_dir / "shlwapi_exports.def"),
            path_obj.name,
            str_obj.name,
            shim_shlwapi_obj.name,
            lib_k32.name,
            lib_crt.name,
            "-lgcc",
            "-o",
            shlwapi_dll.name,
        ],
        cwd=out_dir,
        env=env,
    )

    # 2. VERSION.DLL (Wine 10.0 version.c)
    ver_obj = out_dir / "wine_version.o"
    run_cmd(
        [gcc, *common_cflags, "-c", str(wine_kb / "version.c"), "-o", ver_obj.name],
        cwd=out_dir,
        env=env,
    )
    version_dll = out_dir / "VERSION.DLL"
    run_cmd(
        [
            gcc,
            *common_ldflags,
            "-Wl,--image-base,0x194000000",
            str(shim_dir / "version_exports.def"),
            ver_obj.name,
            shim_obj.name,
            lib_k32.name,
            lib_crt.name,
            "-lgcc",
            "-o",
            version_dll.name,
        ],
        cwd=out_dir,
        env=env,
    )

    return {"SHLWAPI.DLL": shlwapi_dll, "VERSION.DLL": version_dll}


def create_corresponding_source_bundle(repo: Path, bundle_path: Path) -> str:
    """Create deterministic LGPL-2.1 corresponding-source tar.gz for M50 parity."""
    files = [
        "COPYING.LGPL-2.1",
        "THIRD_PARTY_LICENSES.md",
        "docs/M48_NAMESPACE_BOUNDARY.md",
        "third_party/wine/UPSTREAM_PIN.json",
        "patches/wine/README.md",
        "tools/m48_wine/verify_wine_pin.py",
        "tools/m48_wine/build_wine_dlls.py",
    ]
    for sub in ("third_party/imported/wine-10.0", "tools/m48_wine/shim"):
        for p in sorted((repo / sub).rglob("*")):
            if p.is_file():
                files.append(str(p.relative_to(repo)).replace("\\", "/"))

    def reset_tarinfo(ti: tarfile.TarInfo) -> tarfile.TarInfo:
        ti.uid = 0
        ti.gid = 0
        ti.uname = "root"
        ti.gname = "root"
        ti.mtime = int(SOURCE_DATE_EPOCH)
        return ti

    with tarfile.open(bundle_path, "w:gz", compresslevel=9) as tf:
        for rel in sorted(set(files)):
            tf.add(repo / rel, arcname=f"apex-m48-wine-10.0-source/{rel}", filter=reset_tarinfo)
    return sha256_file(bundle_path)


def main() -> int:
    ap = argparse.ArgumentParser(description="Build reproducible M48 upstream Wine 10.0 PE64 DLLs.")
    ap.add_argument("--repo-root", default=".", help="Apex OS repository root")
    ap.add_argument("--out-dir", required=True, help="Output directory for verified DLLs and manifest")
    ap.add_argument("--gcc", default="x86_64-w64-mingw32-gcc")
    ap.add_argument("--dlltool", default="x86_64-w64-mingw32-dlltool")
    args = ap.parse_args()

    repo = Path(args.repo_root).resolve()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Verify upstream pin first
    run_cmd([sys.executable, "-B", str(repo / "tools" / "m48_wine" / "verify_wine_pin.py"), "--repo-root", str(repo)], cwd=repo)

    # Load allowed locked core exports
    allowed: dict[str, set[str]] = {}
    for name in ("kernel32", "msvcrt"):
        c = json.loads((repo / "base" / "subsys" / "contracts" / f"{name}.exports.json").read_text(encoding="utf-8"))
        allowed[c["dll_name"].upper()] = {e["name"] for e in c["exports"]}

    env = dict(os.environ)
    env["SOURCE_DATE_EPOCH"] = SOURCE_DATE_EPOCH
    env["LC_ALL"] = "C"
    env["TZ"] = "UTC"

    # 2. Two independent builds to prove bit-for-bit reproducibility (Build 1 == Build 2)
    b1_dir = out_dir / "_build1"
    b2_dir = out_dir / "_build2"
    shutil.rmtree(b1_dir, ignore_errors=True)
    shutil.rmtree(b2_dir, ignore_errors=True)

    b1 = build_once(repo, b1_dir, args.gcc, args.dlltool, env)
    b2 = build_once(repo, b2_dir, args.gcc, args.dlltool, env)

    audits: list[dict[str, object]] = []
    for dll_name in ("SHLWAPI.DLL", "VERSION.DLL"):
        h1 = sha256_file(b1[dll_name])
        h2 = sha256_file(b2[dll_name])
        if h1 != h2:
            raise RuntimeError(
                f"[M48_BUILD] REPRODUCIBILITY FAILURE for {dll_name}: build1={h1} != build2={h2}"
            )
        final_path = out_dir / dll_name
        shutil.copy2(b1[dll_name], final_path)
        audits.append(audit_pe64_dll(final_path, allowed))
        print(f"[M48_BUILD] PASS {dll_name}: size={final_path.stat().st_size} B, sha256={h1} (Build1==Build2)")

    # 3. Corresponding-source bundle for LGPL-2.1 / M50 parity
    src_bundle = out_dir / "m48-wine-10.0-corresponding-source.tar.gz"
    src_sha = create_corresponding_source_bundle(repo, src_bundle)

    manifest = {
        "milestone": "M48",
        "upstream_tag": "wine-10.0",
        "upstream_commit": "2e9cb99369e5ead9d7fe9836dcd43c05e42890bc",
        "license_spdx": "LGPL-2.1-or-later",
        "reproducible_build_1_eq_build_2": True,
        "dlls": audits,
        "corresponding_source_bundle": {
            "file": src_bundle.name,
            "size": src_bundle.stat().st_size,
            "sha256": src_sha,
        },
    }
    (out_dir / "m48_wine_build_manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    print(f"[M48_BUILD] PASS corresponding-source bundle: {src_bundle.name} ({src_bundle.stat().st_size} B, sha256={src_sha})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
