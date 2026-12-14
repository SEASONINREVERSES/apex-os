#!/usr/bin/env python3
"""Independent builder for M45 WO 6 external AMD64 PE lifecycle & fault fixtures.

Builds fixtures completely outside Makefile's ext_compat rules, from an isolated
temporary source directory, using stock x86_64-w64-mingw32-gcc (no -nostdlib
Apex stubs and no repository public/include/* headers).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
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


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--src-dir", type=Path, default=Path(__file__).resolve().parent)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--cc", default="x86_64-w64-mingw32-gcc")
    ap.add_argument("--ld", default="x86_64-w64-mingw32-ld")
    args = ap.parse_args()

    src_dir = args.src_dir.resolve()
    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    cc_ver = run_cmd([args.cc, "--version"], out_dir).splitlines()[0]
    ld_ver = run_cmd([args.ld, "--version"], out_dir).splitlines()[0]

    specs = [
        ("w6grnd.c", "W6GRND.EXE"),
        ("w6chld.c", "W6CHLD.EXE"),
        ("w6life.c", "W6LIFE.EXE"),
        ("w6flt.c", "W6FLT.EXE"),
    ]
    fixtures: dict[str, dict] = {}
    with tempfile.TemporaryDirectory(prefix="apex_wo6_build_") as td:
        tmp = Path(td)
        for src_name, exe_name in specs:
            shutil.copy2(src_dir / src_name, tmp / src_name)
            cmd = [
                args.cc, "-O2", "-Wall", "-Wextra",
                "-Wl,--no-insert-timestamp",
                src_name, "-o", exe_name,
            ]
            run_cmd(cmd, tmp)
            dst = out_dir / exe_name
            shutil.copy2(tmp / exe_name, dst)
            fixtures[exe_name] = {
                "source": src_name,
                "bytes": dst.stat().st_size,
                "sha256": sha256_file(dst),
                "command": cmd,
            }

    manifest = {
        "schema": "apex-m45-wo6-fixtures-v1",
        "toolchain": {"cc": cc_ver, "ld": ld_ver},
        "isolated_build_dir": True,
        "uses_nostdlib": False,
        "uses_repo_headers": False,
        "fixtures": fixtures,
    }
    (out_dir / "wo6_fixtures_manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    print(f"[WO6_BUILD] Toolchain: {cc_ver}")
    for name, info in fixtures.items():
        print(f"[WO6_BUILD] {name}: {info['bytes']} B sha256={info['sha256']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
