#!/usr/bin/env python3
"""Apex OS M49 — Deterministic Offline PE64 Builder for Tier 2 OS DLLs.

Builds the 15 Tier 2 PE32+ OS DLLs required by the upstream ICU-free Qt 5.15
closure (105 symbols total; VERSION.DLL and SHLWAPI.DLL come from M48 Wine 10.0):
  ADVAPI32, OLE32, SHELL32, IMM32, UXTHEME, DWMAPI, OLEAUT32, WS2_32,
  WINMM, NETAPI32, WTSAPI32, D3D11, DXGI, MPR, USERENV.

Guarantees:
  1. Generates import libraries strictly from base/subsys/contracts/*.exports.json.
  2. Compiles every DLL TWICE in isolated directories and asserts Build 1 == Build 2.
  3. Statically audits PE32+ Export Directory (100% exact symbol match), Import Directory
     (100% within Apex core contracts), .reloc, and .pdata unwind directory.
  4. Emits m49_tier2_build_manifest.json with sizes, image bases, and SHA-256 hashes.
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
from pathlib import Path

SOURCE_DATE_EPOCH = "1737417600"

TIER2_SPECS: list[dict[str, object]] = [
    {
        "dll": "ADVAPI32.DLL",
        "src": "advapi32.c",
        "image_base": "0x196000000",
        "exports": [
            "AccessCheck", "AllocateAndInitializeSid", "BuildTrusteeWithSidW",
            "CopySid", "DuplicateToken", "FreeSid", "GetEffectiveRightsFromAclW",
            "GetLengthSid", "GetNamedSecurityInfoW", "GetTokenInformation",
            "LookupAccountSidW", "MapGenericMask", "OpenProcessToken",
            "RegCloseKey", "RegCreateKeyExW", "RegDeleteKeyW", "RegDeleteValueW",
            "RegEnumKeyExW", "RegEnumValueW", "RegFlushKey", "RegOpenKeyExW",
            "RegQueryInfoKeyW", "RegQueryValueExW", "RegSetValueExW",
            "SystemFunction036",
        ],
    },
    {
        "dll": "OLE32.DLL",
        "src": "ole32.c",
        "image_base": "0x198000000",
        "exports": [
            "CoCreateGuid", "CoCreateInstance", "CoGetMalloc", "CoInitialize",
            "CoInitializeEx", "CoLockObjectExternal", "CoTaskMemFree",
            "CoUninitialize", "DoDragDrop", "OleFlushClipboard",
            "OleGetClipboard", "OleInitialize", "OleIsCurrentClipboard",
            "OleSetClipboard", "OleUninitialize", "RegisterDragDrop",
            "ReleaseStgMedium", "RevokeDragDrop", "StringFromGUID2",
        ],
    },
    {
        "dll": "SHELL32.DLL",
        "src": "shell32.c",
        "image_base": "0x19A000000",
        "exports": [
            "CommandLineToArgvW", "SHBrowseForFolderW", "SHCreateItemFromIDList",
            "SHCreateItemFromParsingName", "SHFileOperationW", "SHGetFileInfoW",
            "SHGetKnownFolderIDList", "SHGetKnownFolderPath", "SHGetMalloc",
            "SHGetPathFromIDListW", "SHGetStockIconInfo", "ShellExecuteW",
            "Shell_NotifyIconGetRect", "Shell_NotifyIconW",
        ],
    },
    {
        "dll": "IMM32.DLL",
        "src": "imm32.c",
        "image_base": "0x19C000000",
        "exports": [
            "ImmAssociateContext", "ImmAssociateContextEx",
            "ImmGetCompositionStringW", "ImmGetContext", "ImmGetDefaultIMEWnd",
            "ImmGetOpenStatus", "ImmGetVirtualKey", "ImmNotifyIME",
            "ImmReleaseContext", "ImmSetCandidateWindow",
            "ImmSetCompositionWindow",
        ],
    },
    {
        "dll": "UXTHEME.DLL",
        "src": "uxtheme.c",
        "image_base": "0x19E000000",
        "exports": [
            "DrawThemeBackground", "DrawThemeTextEx", "GetThemeColor",
            "GetThemeSysFont", "IsThemeActive", "OpenThemeData",
            "SetWindowThemeAttribute",
        ],
    },
    {
        "dll": "DWMAPI.DLL",
        "src": "dwmapi.c",
        "image_base": "0x1A0000000",
        "exports": [
            "DwmDefWindowProc", "DwmEnableBlurBehindWindow",
            "DwmExtendFrameIntoClientArea", "DwmGetWindowAttribute",
            "DwmIsCompositionEnabled", "DwmSetWindowAttribute",
        ],
    },
    {
        "dll": "OLEAUT32.DLL",
        "src": "oleaut32.c",
        "image_base": "0x1A2000000",
        "exports": [
            "SafeArrayCreateVector", "SafeArrayPutElement", "SysAllocString",
            "SysFreeString", "VariantClear",
        ],
    },
    {
        "dll": "WS2_32.DLL",
        "src": "ws2_32.c",
        "image_base": "0x1A4000000",
        "exports": [
            "WSAAsyncSelect", "WSACleanup", "WSAStartup", "gethostname",
        ],
    },
    {
        "dll": "WINMM.DLL",
        "src": "winmm.c",
        "image_base": "0x1A6000000",
        "exports": [
            "PlaySoundW", "timeKillEvent", "timeSetEvent",
        ],
    },
    {
        "dll": "NETAPI32.DLL",
        "src": "netapi32.c",
        "image_base": "0x1A8000000",
        "exports": [
            "NetApiBufferFree", "NetShareEnum",
        ],
    },
    {
        "dll": "WTSAPI32.DLL",
        "src": "wtsapi32.c",
        "image_base": "0x1AA000000",
        "exports": [
            "WTSFreeMemory", "WTSQuerySessionInformationW",
        ],
    },
    {
        "dll": "D3D11.DLL",
        "src": "d3d11.c",
        "image_base": "0x1AC000000",
        "exports": ["D3D11CreateDevice"],
    },
    {
        "dll": "DXGI.DLL",
        "src": "dxgi.c",
        "image_base": "0x1AE000000",
        "exports": ["CreateDXGIFactory1"],
    },
    {
        "dll": "MPR.DLL",
        "src": "mpr.c",
        "image_base": "0x1B0000000",
        "exports": ["WNetGetUniversalNameW"],
    },
    {
        "dll": "USERENV.DLL",
        "src": "userenv.c",
        "image_base": "0x1B2000000",
        "exports": ["GetUserProfileDirectoryW"],
    },
]


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def run_cmd(cmd: list[str], cwd: Path, env: dict[str, str] | None = None) -> None:
    r = subprocess.run(cmd, cwd=str(cwd), env=env, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(f"[M49_TIER2] CMD FAILED ({r.returncode}): {' '.join(cmd)}\n")
        if r.stdout:
            sys.stderr.write(r.stdout + "\n")
        if r.stderr:
            sys.stderr.write(r.stderr + "\n")
        raise RuntimeError(f"Command failed: {' '.join(cmd)}")


def generate_apex_implibs(repo: Path, workdir: Path, dlltool: str) -> tuple[Path, Path]:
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


def audit_pe64_dll(
    dll_path: Path,
    expected_exports: list[str],
    allowed_imports: dict[str, set[str]],
) -> dict[str, object]:
    data = dll_path.read_bytes()
    if len(data) < 0x40 or data[:2] != b"MZ":
        raise ValueError(f"{dll_path.name}: missing MZ signature")
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e_lfanew : e_lfanew + 4] != b"PE\x00\x00":
        raise ValueError(f"{dll_path.name}: missing PE signature")
    coff_off = e_lfanew + 4
    machine, num_sec, _ts, _sym, _nsym, opt_sz, _chars = struct.unpack_from("<HHIIIHH", data, coff_off)
    if machine != 0x8664:
        raise ValueError(f"{dll_path.name}: expected AMD64 0x8664, got {hex(machine)}")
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
        raise ValueError(f"{dll_path.name}: missing .reloc Directory")
    if exc_rva == 0 or exc_sz == 0:
        raise ValueError(f"{dll_path.name}: missing .pdata Exception Directory")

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

    # Parse exports
    exp_off = rva_to_off(exp_rva)
    num_names = struct.unpack_from("<I", data, exp_off + 24)[0]
    names_rva = struct.unpack_from("<I", data, exp_off + 32)[0]
    names_off = rva_to_off(names_rva)
    actual_exports = sorted(
        read_cstr(rva_to_off(struct.unpack_from("<I", data, names_off + i * 4)[0]))
        for i in range(num_names)
    )
    if actual_exports != sorted(expected_exports):
        missing = sorted(set(expected_exports) - set(actual_exports))
        extra = sorted(set(actual_exports) - set(expected_exports))
        raise ValueError(f"{dll_path.name}: export mismatch missing={missing} extra={extra}")

    # Parse imports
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
                    raise ValueError(f"{dll_path.name}: ordinal import from {dll_imp} forbidden")
                hint_off = rva_to_off(int(val & 0x7FFFFFFF))
                sym = read_cstr(hint_off + 2)
                if sym not in allowed_imports[dll_imp]:
                    raise ValueError(f"{dll_path.name}: symbol {dll_imp}!{sym} not in Apex core contracts")
                syms.append(sym)
                t_off += 8
            imported[dll_imp] = sorted(syms)
            desc_off += 20

    return {
        "file": dll_path.name,
        "size": len(data),
        "sha256": sha256_file(dll_path),
        "export_count": len(actual_exports),
        "exports": actual_exports,
        "imports": imported,
        "has_reloc": True,
        "has_pdata": True,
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
    src_dir = repo / "tools" / "m49_qt" / "tier2"

    cflags = [
        "-O2",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-fno-ident",
        "-fno-asynchronous-unwind-tables",
        "-funwind-tables",
        f"-fdebug-prefix-map={repo}=/apex-src",
        f"-ffile-prefix-map={repo}=/apex-src",
        "-I", str(src_dir),
    ]
    ldflags = [
        "-shared",
        "-nostdlib",
        "-Wl,--entry,DllMain",
        "-Wl,--no-insert-timestamp",
        "-Wl,--dynamicbase",
        "-Wl,--nxcompat",
        "-Wl,--high-entropy-va",
        "-Wl,--gc-sections",
    ]

    built: dict[str, Path] = {}
    for spec in TIER2_SPECS:
        dll_name = str(spec["dll"])
        src_name = str(spec["src"])
        image_base = str(spec["image_base"])
        exports = list(spec["exports"])

        stem = dll_name[:-4].lower()
        obj_path = out_dir / f"{stem}.o"
        def_path = out_dir / f"{stem}.def"
        dll_path = out_dir / dll_name

        def_lines = [f"LIBRARY {dll_name}", "EXPORTS"] + [f"    {s}" for s in sorted(exports)]
        def_path.write_text("\n".join(def_lines) + "\n", encoding="utf-8")

        run_cmd(
            [gcc, *cflags, "-c", str(src_dir / src_name), "-o", obj_path.name],
            cwd=out_dir,
            env=env,
        )
        run_cmd(
            [
                gcc,
                *ldflags,
                f"-Wl,--image-base,{image_base}",
                def_path.name,
                obj_path.name,
                lib_k32.name,
                lib_crt.name,
                "-lgcc",
                "-o",
                dll_path.name,
            ],
            cwd=out_dir,
            env=env,
        )
        built[dll_name] = dll_path
    return built


def verify_sources_host(repo: Path, host_gcc: str) -> int:
    """Host syntax & symbol verification without requiring MinGW-w64."""
    src_dir = repo / "tools" / "m49_qt" / "tier2"
    total_syms = 0
    for spec in TIER2_SPECS:
        dll_name = str(spec["dll"])
        src_path = src_dir / str(spec["src"])
        text = src_path.read_text(encoding="utf-8")
        exports = list(spec["exports"])
        for sym in exports:
            if f"{sym}(" not in text:
                raise RuntimeError(f"{dll_name} ({src_path.name}): missing definition for {sym}")
        run_cmd(
            [host_gcc, "-fsyntax-only", "-Wall", "-Wextra", "-Werror", "-I", str(src_dir), str(src_path)],
            cwd=repo,
        )
        total_syms += len(exports)
    print(f"[M49_TIER2] HOST VERIFY PASS: {len(TIER2_SPECS)} DLLs, {total_syms} exports syntax-clean")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Build reproducible M49 Tier 2 PE64 OS DLLs.")
    ap.add_argument("--repo-root", default=".", help="Apex OS repository root")
    ap.add_argument("--out-dir", help="Output directory for verified DLLs and manifest")
    ap.add_argument("--gcc", default="x86_64-w64-mingw32-gcc")
    ap.add_argument("--dlltool", default="x86_64-w64-mingw32-dlltool")
    ap.add_argument("--verify-sources-only", action="store_true", help="Syntax-check all Tier 2 C sources with host gcc")
    args = ap.parse_args()

    repo = Path(args.repo_root).resolve()
    if args.verify_sources_only:
        return verify_sources_host(repo, "gcc")

    if not args.out_dir:
        ap.error("--out-dir is required unless --verify-sources-only is set")

    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    allowed: dict[str, set[str]] = {}
    for name in ("kernel32", "msvcrt"):
        c = json.loads((repo / "base" / "subsys" / "contracts" / f"{name}.exports.json").read_text(encoding="utf-8"))
        allowed[c["dll_name"].upper()] = {e["name"] for e in c["exports"]}

    env = dict(os.environ)
    env["SOURCE_DATE_EPOCH"] = SOURCE_DATE_EPOCH
    env["LC_ALL"] = "C"
    env["TZ"] = "UTC"

    b1_dir = out_dir / "_build1"
    b2_dir = out_dir / "_build2"
    shutil.rmtree(b1_dir, ignore_errors=True)
    shutil.rmtree(b2_dir, ignore_errors=True)

    b1 = build_once(repo, b1_dir, args.gcc, args.dlltool, env)
    b2 = build_once(repo, b2_dir, args.gcc, args.dlltool, env)

    audits: list[dict[str, object]] = []
    total_exports = 0
    for spec in TIER2_SPECS:
        dll_name = str(spec["dll"])
        exports = list(spec["exports"])
        h1 = sha256_file(b1[dll_name])
        h2 = sha256_file(b2[dll_name])
        if h1 != h2:
            raise RuntimeError(f"[M49_TIER2] REPRODUCIBILITY FAILURE for {dll_name}: {h1} != {h2}")
        final_path = out_dir / dll_name
        shutil.copy2(b1[dll_name], final_path)
        audit = audit_pe64_dll(final_path, exports, allowed)
        audit["image_base"] = spec["image_base"]
        audits.append(audit)
        total_exports += len(exports)
        print(f"[M49_TIER2] PASS {dll_name}: exports={len(exports)} size={final_path.stat().st_size} B sha256={h1[:16]}... (Build1==Build2)")

    manifest = {
        "milestone": "M49",
        "license_spdx": "MIT",
        "reproducible_build_1_eq_build_2": True,
        "dll_count": len(audits),
        "total_exports": total_exports,
        "dlls": audits,
    }
    (out_dir / "m49_tier2_build_manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    print(f"[M49_TIER2] ALL {len(audits)} Tier 2 DLLs ({total_exports} exports) built & verified bit-for-bit reproducible.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
