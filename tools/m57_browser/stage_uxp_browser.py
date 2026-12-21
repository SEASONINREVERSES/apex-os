#!/usr/bin/env python3
r"""
Apex OS Milestone 57 — Browser & MPL-2.0 UXP/Firefox Staging + Import Audit Tool.

Prepares the \APEX\BROWSER\ and \APEX\BROWSER\UXP\ directory layout, emits
browser_manifest.json + COPYING.MPL-2.0 compliance metadata, and optionally
runs tools/apex_deps.py against any staged PE32+ browser binaries.
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile


def sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def build_manifest(apexweb_path: str, mpl_path: str, uxp_dir: str) -> dict:
    manifest = {
        "milestone": "M57",
        "version_target": "0.5.1",
        "tier_a_browser": {
            "binary": r"\APEX\BROWSER\APEXWEB.EXE",
            "license": "MIT",
            "sha256": sha256_file(apexweb_path) if apexweb_path and os.path.isfile(apexweb_path) else "",
        },
        "tier_b_uxp_firefox_lineage": {
            "install_dir": r"\APEX\BROWSER\UXP",
            "license": "MPL-2.0",
            "license_notice": r"\APEX\BROWSER\COPYING.MPL-2.0",
            "license_sha256": sha256_file(mpl_path) if mpl_path and os.path.isfile(mpl_path) else "",
            "staged_binaries": [],
        },
    }
    if uxp_dir and os.path.isdir(uxp_dir):
        for name in sorted(os.listdir(uxp_dir)):
            full = os.path.join(uxp_dir, name)
            if os.path.isfile(full) and name.lower().endswith((".exe", ".dll")):
                manifest["tier_b_uxp_firefox_lineage"]["staged_binaries"].append({
                    "name": name,
                    "bytes": os.path.getsize(full),
                    "sha256": sha256_file(full),
                })
    return manifest


def self_test() -> int:
    with tempfile.TemporaryDirectory() as td:
        fake_exe = os.path.join(td, "APEXWEB.EXE")
        fake_mpl = os.path.join(td, "COPYING.MPL-2.0")
        with open(fake_exe, "wb") as f:
            f.write(b"MZ_TEST_APEXWEB")
        with open(fake_mpl, "wb") as f:
            f.write(b"MPL-2.0")
        m = build_manifest(fake_exe, fake_mpl, td)
        assert m["milestone"] == "M57"
        assert len(m["tier_a_browser"]["sha256"]) == 64
        assert len(m["tier_b_uxp_firefox_lineage"]["license_sha256"]) == 64
        assert len(m["tier_b_uxp_firefox_lineage"]["staged_binaries"]) == 1
    print("[M57 STAGE SELF-TEST] PASS")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--apexweb", default="")
    ap.add_argument("--mpl-license", default="COPYING.MPL-2.0")
    ap.add_argument("--uxp-dir", default="")
    ap.add_argument("--manifest-out", default="")
    ap.add_argument("--dll-dir", default="")
    args = ap.parse_args()

    if args.self_test:
        return self_test()

    manifest = build_manifest(args.apexweb, args.mpl_license, args.uxp_dir)
    if args.apexweb and args.dll_dir and os.path.isfile(args.apexweb):
        proc = subprocess.run(
            [sys.executable, "-B", "tools/apex_deps.py", args.apexweb, "--dll-dir", args.dll_dir],
            capture_output=True, text=True
        )
        manifest["tier_a_browser"]["deps_exit_code"] = proc.returncode
        if proc.returncode != 0:
            print(proc.stdout)
            print(proc.stderr, file=sys.stderr)
            return proc.returncode

    if args.manifest_out:
        with open(args.manifest_out, "w", encoding="utf-8") as f:
            json.dump(manifest, f, indent=2)
    print(json.dumps(manifest, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
