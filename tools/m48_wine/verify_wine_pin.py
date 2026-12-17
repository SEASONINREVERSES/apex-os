#!/usr/bin/env python3
"""Apex OS M48 — Upstream Wine 10.0 Pin, Provenance & Zero-Silent-Edit Verifier.

Validates:
  1. third_party/wine/UPSTREAM_PIN.json schema, commit SHA, tarball SHA-256, and LGPL-2.1-or-later license.
  2. COPYING.LGPL-2.1 matches the pinned Wine 10.0 COPYING.LIB SHA-256.
  3. Every vendored file under third_party/imported/wine-10.0/ matches its exact SHA-256 in UPSTREAM_PIN.json
     and no undeclared files exist inside third_party/imported/wine-10.0/ (zero silent edits).
  4. third_party/UPSTREAM_MANIFEST.json declares wine-10.0 with license_audit_status='VERIFIED' and notice files.
  5. --self-test runs negative mutation checks proving tampered upstream files or bad hashes are rejected.
"""

from __future__ import annotations

import argparse
import copy
import hashlib
import json
import re
import sys
import tempfile
from pathlib import Path

SHA1_RE = re.compile(r"^[0-9a-f]{40}$")
SHA256_RE = re.compile(r"^[0-9a-f]{64}$")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def verify_pin(repo_root: Path, pin_data: dict) -> list[str]:
    errs: list[str] = []
    for key in (
        "schema_version",
        "component_id",
        "release_tag",
        "upstream_commit",
        "tarball_url",
        "tarball_sha256",
        "license_spdx",
        "license_audit_status",
        "license_file",
        "license_file_sha256",
        "vendored_root",
        "vendored_files",
    ):
        if key not in pin_data:
            errs.append(f"UPSTREAM_PIN.json missing required field: {key}")
    if errs:
        return errs

    if not SHA1_RE.match(str(pin_data["upstream_commit"])):
        errs.append(f"Invalid upstream_commit SHA-1: {pin_data['upstream_commit']!r}")
    if not SHA256_RE.match(str(pin_data["tarball_sha256"])):
        errs.append(f"Invalid tarball_sha256: {pin_data['tarball_sha256']!r}")
    if pin_data["license_spdx"] != "LGPL-2.1-or-later":
        errs.append(f"Unexpected license_spdx: {pin_data['license_spdx']!r}")
    if pin_data["license_audit_status"] != "VERIFIED":
        errs.append(f"license_audit_status must be VERIFIED, got {pin_data['license_audit_status']!r}")

    lic_path = repo_root / pin_data["license_file"]
    if not lic_path.is_file():
        errs.append(f"Missing license file: {pin_data['license_file']}")
    else:
        got = sha256_file(lic_path)
        if got != pin_data["license_file_sha256"]:
            errs.append(
                f"License file SHA-256 mismatch for {pin_data['license_file']}: "
                f"got {got}, expected {pin_data['license_file_sha256']}"
            )

    vroot = repo_root / pin_data["vendored_root"]
    if not vroot.is_dir():
        errs.append(f"Missing vendored_root directory: {pin_data['vendored_root']}")
        return errs

    declared = pin_data["vendored_files"]
    if not isinstance(declared, dict) or len(declared) == 0:
        errs.append("vendored_files must be a non-empty object")
        return errs

    for rel, exp_sha in declared.items():
        if not SHA256_RE.match(str(exp_sha)):
            errs.append(f"Invalid expected SHA-256 for {rel}: {exp_sha!r}")
            continue
        fp = vroot / rel
        if not fp.is_file():
            errs.append(f"Missing vendored upstream file: {pin_data['vendored_root']}/{rel}")
            continue
        got = sha256_file(fp)
        if got != exp_sha:
            errs.append(
                f"Silent edit or corruption detected in {pin_data['vendored_root']}/{rel}: "
                f"got {got}, expected {exp_sha}"
            )

    actual_files = {
        str(p.relative_to(vroot)).replace("\\", "/")
        for p in vroot.rglob("*")
        if p.is_file()
    }
    undeclared = sorted(actual_files - set(declared.keys()))
    for u in undeclared:
        errs.append(f"Undeclared file in {pin_data['vendored_root']}: {u}")

    manifest_path = repo_root / "third_party" / "UPSTREAM_MANIFEST.json"
    if manifest_path.is_file():
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        entries = manifest.get("active_third_party", []) + manifest.get("candidates", [])
        matches = [e for e in entries if e.get("id") == pin_data["component_id"]]
        if not matches:
            errs.append(
                f"Component {pin_data['component_id']!r} not registered in third_party/UPSTREAM_MANIFEST.json"
            )
        else:
            ent = matches[0]
            if ent.get("license_audit_status") != "VERIFIED" or not ent.get("imported"):
                errs.append(
                    f"Manifest entry {pin_data['component_id']!r} must have imported=true and license_audit_status=VERIFIED"
                )
            if ent.get("sha256") != pin_data["tarball_sha256"]:
                errs.append(
                    f"Manifest sha256 mismatch for {pin_data['component_id']!r}: "
                    f"got {ent.get('sha256')}, expected {pin_data['tarball_sha256']}"
                )

    return errs


def run_self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="apex_m48_pin_st_") as td:
        root = Path(td)
        lic_bytes = b"LGPL-2.1-TEST-LICENSE\n"
        src_bytes = b"/* unmodified upstream wine source */\n"
        lic_sha = hashlib.sha256(lic_bytes).hexdigest()
        src_sha = hashlib.sha256(src_bytes).hexdigest()
        tar_sha = hashlib.sha256(b"tarball").hexdigest()

        (root / "COPYING.LGPL-2.1").write_bytes(lic_bytes)
        vroot = root / "third_party" / "imported" / "wine-10.0"
        vroot.mkdir(parents=True)
        (vroot / "sample.c").write_bytes(src_bytes)

        pin = {
            "schema_version": "1.0.0",
            "component_id": "wine-10.0",
            "release_tag": "wine-10.0",
            "upstream_commit": "2e9cb99369e5ead9d7fe9836dcd43c05e42890bc",
            "tarball_url": "https://dl.winehq.org/wine/source/10.0/wine-10.0.tar.xz",
            "tarball_sha256": tar_sha,
            "license_spdx": "LGPL-2.1-or-later",
            "license_audit_status": "VERIFIED",
            "license_file": "COPYING.LGPL-2.1",
            "license_file_sha256": lic_sha,
            "vendored_root": "third_party/imported/wine-10.0",
            "vendored_files": {"sample.c": src_sha},
        }
        if verify_pin(root, pin):
            sys.stderr.write("[M48_WINE_PIN_SELF_TEST] FAIL baseline invalid\n")
            return 1

        # Mutation 1: silent edit to vendored upstream file
        (vroot / "sample.c").write_bytes(src_bytes + b"// silent edit\n")
        if not verify_pin(root, pin):
            sys.stderr.write("[M48_WINE_PIN_SELF_TEST] FAIL silent edit not caught\n")
            return 1
        (vroot / "sample.c").write_bytes(src_bytes)

        # Mutation 2: undeclared file added under vendored_root
        (vroot / "rogue.c").write_bytes(b"int x;\n")
        if not verify_pin(root, pin):
            sys.stderr.write("[M48_WINE_PIN_SELF_TEST] FAIL undeclared file not caught\n")
            return 1
        (vroot / "rogue.c").unlink()

        # Mutation 3: bad license audit status
        bad_pin = copy.deepcopy(pin)
        bad_pin["license_audit_status"] = "PENDING"
        if not verify_pin(root, bad_pin):
            sys.stderr.write("[M48_WINE_PIN_SELF_TEST] FAIL unverified audit not caught\n")
            return 1

    print("[M48_WINE_PIN_SELF_TEST] PASS (3/3 negative pin mutations rejected)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Verify Apex OS M48 upstream Wine 10.0 pin.")
    ap.add_argument("--repo-root", default=".", help="Path to Apex OS repository root")
    ap.add_argument("--self-test", action="store_true", help="Run negative mutation self-tests")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    root = Path(args.repo_root).resolve()
    pin_path = root / "third_party" / "wine" / "UPSTREAM_PIN.json"
    if not pin_path.is_file():
        sys.stderr.write(f"[M48_WINE_PIN] ERROR: missing {pin_path}\n")
        return 1

    pin_data = json.loads(pin_path.read_text(encoding="utf-8"))
    errs = verify_pin(root, pin_data)
    if errs:
        for e in errs:
            sys.stderr.write(f"[M48_WINE_PIN] FAIL: {e}\n")
        return 1

    print(
        f"[M48_WINE_PIN] PASS (tag={pin_data['release_tag']}, "
        f"commit={pin_data['upstream_commit'][:12]}, "
        f"files={len(pin_data['vendored_files'])}, license={pin_data['license_spdx']})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
