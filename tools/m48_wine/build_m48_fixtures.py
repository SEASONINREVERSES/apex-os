#!/usr/bin/env python3
"""Apex OS M48 — Build Stock MinGW-w64 Win64 Qualification Fixtures (M48QUAL.EXE + M48VER.DLL)."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

SOURCE_DATE_EPOCH = "1737417600"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def run_cmd(cmd: list[str], cwd: Path, env: dict[str, str]) -> None:
    r = subprocess.run(cmd, cwd=str(cwd), env=env, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(f"[M48_FIXTURES] CMD FAILED ({r.returncode}): {' '.join(cmd)}\n")
        if r.stdout:
            sys.stderr.write(r.stdout + "\n")
        if r.stderr:
            sys.stderr.write(r.stderr + "\n")
        raise RuntimeError(f"Command failed: {' '.join(cmd)}")


def main() -> int:
    ap = argparse.ArgumentParser(description="Build M48 MinGW-w64 Win64 qualification fixtures.")
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--gcc", default="x86_64-w64-mingw32-gcc")
    ap.add_argument("--windres", default="x86_64-w64-mingw32-windres")
    args = ap.parse_args()

    script_dir = Path(__file__).resolve().parent
    fix_dir = script_dir / "fixtures"
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    env = dict(os.environ)
    env["SOURCE_DATE_EPOCH"] = SOURCE_DATE_EPOCH
    env["LC_ALL"] = "C"
    env["TZ"] = "UTC"

    # 1. Compile M48VER.DLL with embedded Win32 VS_VERSION_INFO .rsrc
    rsrc_obj = out_dir / "m48_ver_target.res.o"
    run_cmd(
        [
            args.windres,
            "-O", "coff",
            "-F", "pe-x86-64",
            str(fix_dir / "m48_ver_target.rc"),
            str(rsrc_obj),
        ],
        cwd=out_dir,
        env=env,
    )
    ver_dll = out_dir / "M48VER.DLL"
    run_cmd(
        [
            args.gcc,
            "-O2",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-cast-function-type",
            "-shared",
            "-nostdlib",
            "-Wl,--entry,DllMain",
            "-Wl,--no-insert-timestamp",
            "-Wl,--dynamicbase",
            "-Wl,--nxcompat",
            str(fix_dir / "m48_ver_target.c"),
            str(rsrc_obj),
            "-o",
            str(ver_dll),
        ],
        cwd=out_dir,
        env=env,
    )
    rsrc_obj.unlink(missing_ok=True)

    # 2. Compile M48QUAL.EXE as a stock MinGW-w64 Win64 executable
    qual_exe = out_dir / "M48QUAL.EXE"
    run_cmd(
        [
            args.gcc,
            "-O2",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-cast-function-type",
            "-Wl,--no-insert-timestamp",
            "-Wl,--dynamicbase",
            "-Wl,--nxcompat",
            str(fix_dir / "m48qual.c"),
            "-o",
            str(qual_exe),
        ],
        cwd=out_dir,
        env=env,
    )

    manifest = {
        "fixtures": [
            {"file": ver_dll.name, "size": ver_dll.stat().st_size, "sha256": sha256_file(ver_dll)},
            {"file": qual_exe.name, "size": qual_exe.stat().st_size, "sha256": sha256_file(qual_exe)},
        ]
    }
    (out_dir / "m48_fixtures_manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    for item in manifest["fixtures"]:
        print(f"[M48_FIXTURES] Built {item['file']} ({item['size']} B, sha256={item['sha256']})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
