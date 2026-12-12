#!/usr/bin/env python3
"""Apex OS Milestone 31 — Upstream Reuse Control & Provenance Verifier.

Validates third_party/UPSTREAM_MANIFEST.json, enforces license-before-import
blocking rules, checks pinned M16/M27 hashes against THIRD_PARTY_LICENSES.md,
ensures zero undeclared files under third_party/imported/, and asserts the
immutable M29 sentinel in apps/ext_compat/ext_m29.c.

Usage:
  python3 -B tools/verify_m31_reuse_controls.py --repo-root .
  python3 -B tools/verify_m31_reuse_controls.py --self-test
"""

from __future__ import annotations

import argparse
import copy
import json
import re
import sys
import tempfile
from pathlib import Path

EXPECTED_REACTOS_REV = "9425bc517909906e8299c99653e2558c618a48bd"
VALID_DECISIONS = {"import", "adapt", "reference", "defer", "pending"}
VALID_AUDIT_STATES = {
    "VERIFIED",
    "OWNER_RESOLVED",
    "PENDING_EXACT_COMMIT_FILE_AUDIT",
    "BLOCKED",
    "UNRESOLVED",
}
M29_SENTINEL = '"APEX-OS-V0.4.0-M29-SENTINEL-0123456789ABCDEF-DO-NOT-CORRUPT-END\\n"'
SHA1_RE = re.compile(r"^[0-9a-f]{40}$")
SHA256_RE = re.compile(r"^[0-9a-f]{64}$")


def validate_manifest(data: object, repo_root: Path | None = None) -> list[str]:
    """Return a list of validation error strings (empty means PASS)."""
    errors: list[str] = []
    if not isinstance(data, dict):
        return ["Manifest root must be a JSON object"]

    for req in ("schema_version", "project", "project_license", "reactos_pin",
                "active_third_party", "candidates"):
        if req not in data:
            errors.append(f"Missing top-level field: {req}")
    if errors:
        return errors

    pin = data["reactos_pin"]
    if not isinstance(pin, dict):
        errors.append("reactos_pin must be an object")
    else:
        rev = pin.get("revision", "")
        if not isinstance(rev, str) or not SHA1_RE.match(rev):
            errors.append(f"reactos_pin.revision must be 40-char lowercase hex SHA-1, got {rev!r}")
        elif rev != EXPECTED_REACTOS_REV:
            errors.append(
                f"reactos_pin.revision mismatch: got {rev}, expected {EXPECTED_REACTOS_REV}"
            )
        repo_url = pin.get("repository", "")
        if not isinstance(repo_url, str) or "reactos/reactos" not in repo_url:
            errors.append(f"reactos_pin.repository invalid: {repo_url!r}")

    seen_ids: set[str] = set()
    declared_imported_ids: set[str] = set()

    def check_entry(entry: object, section: str, idx: int) -> None:
        prefix = f"{section}[{idx}]"
        if not isinstance(entry, dict):
            errors.append(f"{prefix}: must be an object")
            return
        eid = entry.get("id")
        if not isinstance(eid, str) or not eid.strip():
            errors.append(f"{prefix}: missing non-empty id")
            return
        if eid in seen_ids:
            errors.append(f"{prefix}: duplicate id {eid!r}")
        seen_ids.add(eid)

        paths = entry.get("upstream_paths")
        if not isinstance(paths, list) or len(paths) == 0 or not all(
            isinstance(x, str) and x.strip() for x in paths
        ):
            errors.append(f"{prefix} ({eid}): upstream_paths must be a non-empty list of strings")

        prov = entry.get("original_provenance")
        if not isinstance(prov, str) or not prov.strip():
            errors.append(f"{prefix} ({eid}): missing original_provenance")

        decision = entry.get("decision")
        if decision not in VALID_DECISIONS:
            errors.append(f"{prefix} ({eid}): invalid decision {decision!r}")

        audit = entry.get("license_audit_status")
        if audit not in VALID_AUDIT_STATES:
            errors.append(f"{prefix} ({eid}): invalid license_audit_status {audit!r}")

        imported = entry.get("imported")
        if not isinstance(imported, bool):
            errors.append(f"{prefix} ({eid}): imported must be boolean")

        modified = entry.get("modified")
        if not isinstance(modified, bool):
            errors.append(f"{prefix} ({eid}): modified must be boolean")

        # Hard Section 1.4 blocking rule: NO import or adaptation without VERIFIED license audit
        if imported is True or decision in ("import", "adapt"):
            if audit != "VERIFIED":
                errors.append(
                    f"{prefix} ({eid}): BLOCKED — imported/decision={decision!r} requires "
                    f"license_audit_status='VERIFIED', got {audit!r}"
                )
            notices = entry.get("notice_files")
            if not isinstance(notices, list) or len(notices) == 0:
                errors.append(
                    f"{prefix} ({eid}): imported/adapted entry must list non-empty notice_files"
                )
            elif repo_root is not None:
                for nf in notices:
                    if not (repo_root / nf).is_file():
                        errors.append(
                            f"{prefix} ({eid}): referenced notice file missing: {nf}"
                        )

        if modified is True:
            dd = entry.get("delta_doc")
            if not isinstance(dd, str) or not dd.strip() or dd.lower().startswith("none"):
                errors.append(
                    f"{prefix} ({eid}): modified=true requires an explicit delta_doc path/record"
                )

        if section == "active_third_party":
            if not entry.get("license_spdx"):
                errors.append(f"{prefix} ({eid}): active entry missing license_spdx")
            sha = entry.get("sha256")
            if sha is not None:
                if not isinstance(sha, str) or not SHA256_RE.match(sha):
                    errors.append(f"{prefix} ({eid}): invalid sha256 {sha!r}")
                elif repo_root is not None:
                    tpl = repo_root / "THIRD_PARTY_LICENSES.md"
                    if tpl.is_file() and sha not in tpl.read_text(encoding="utf-8"):
                        errors.append(
                            f"{prefix} ({eid}): sha256 {sha} not found in THIRD_PARTY_LICENSES.md"
                        )

        if imported is True:
            declared_imported_ids.add(eid)

    active = data["active_third_party"]
    if not isinstance(active, list) or len(active) == 0:
        errors.append("active_third_party must be a non-empty list")
    else:
        for i, ent in enumerate(active):
            check_entry(ent, "active_third_party", i)

    cands = data["candidates"]
    if not isinstance(cands, list) or len(cands) == 0:
        errors.append("candidates must be a non-empty list")
    else:
        for i, ent in enumerate(cands):
            check_entry(ent, "candidates", i)

    if repo_root is not None:
        imp_dir = repo_root / "third_party" / "imported"
        if imp_dir.is_dir():
            for child in sorted(imp_dir.iterdir()):
                if child.name.startswith(".") or child.name == "README.md":
                    continue
                if child.name not in declared_imported_ids:
                    errors.append(
                        f"Undeclared imported upstream directory/file: third_party/imported/{child.name}"
                    )

        m29 = repo_root / "apps" / "ext_compat" / "ext_m29.c"
        if m29.is_file():
            if M29_SENTINEL not in m29.read_text(encoding="utf-8"):
                errors.append("Immutable M29 sentinel missing or altered in apps/ext_compat/ext_m29.c")

    return errors


def build_valid_fixture() -> dict:
    return {
        "schema_version": "1.0.0",
        "project": "Apex OS / Ape X",
        "project_license": "MIT",
        "reactos_pin": {
            "repository": "https://github.com/reactos/reactos",
            "revision": EXPECTED_REACTOS_REV,
        },
        "active_third_party": [
            {
                "id": "md4c-md2html",
                "upstream_paths": ["v0.6.0.tar.gz"],
                "original_provenance": "Martin Mitas",
                "license_spdx": "MIT",
                "license_audit_status": "VERIFIED",
                "decision": "import",
                "imported": True,
                "modified": False,
                "notice_files": ["THIRD_PARTY_LICENSES.md"],
                "delta_doc": "none",
                "sha256": "4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70",
            }
        ],
        "candidates": [
            {
                "id": "ros-beep-drv",
                "upstream_paths": ["drivers/base/beep/beep.c"],
                "original_provenance": "ReactOS Project",
                "license_audit_status": "PENDING_EXACT_COMMIT_FILE_AUDIT",
                "decision": "pending",
                "imported": False,
                "modified": False,
                "notice_files": [],
                "delta_doc": None,
            }
        ],
    }


def run_self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="apex_m31_st_") as td:
        root = Path(td)
        (root / "THIRD_PARTY_LICENSES.md").write_text(
            "4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70\n",
            encoding="utf-8",
        )
        m29_dir = root / "apps" / "ext_compat"
        m29_dir.mkdir(parents=True)
        (m29_dir / "ext_m29.c").write_text(
            f"static const char S[] = {M29_SENTINEL};\n", encoding="utf-8"
        )

        base = build_valid_fixture()
        errs = validate_manifest(base, root)
        if errs:
            sys.stderr.write(f"[M31_REUSE_SELF_TEST] FAIL baseline invalid: {errs}\n")
            return 1

        def m1_bad_reactos_sha(d: dict, _r: Path) -> None:
            d["reactos_pin"]["revision"] = "deadbeef"

        def m2_wrong_reactos_sha(d: dict, _r: Path) -> None:
            d["reactos_pin"]["revision"] = "0" * 40

        def m3_invalid_decision(d: dict, _r: Path) -> None:
            d["candidates"][0]["decision"] = "copy_paste"

        def m4_unverified_import(d: dict, _r: Path) -> None:
            d["candidates"][0]["decision"] = "adapt"
            d["candidates"][0]["imported"] = True
            d["candidates"][0]["notice_files"] = ["THIRD_PARTY_LICENSES.md"]

        def m5_missing_notice(d: dict, _r: Path) -> None:
            d["active_third_party"][0]["notice_files"] = []

        def m6_modified_no_delta(d: dict, _r: Path) -> None:
            d["active_third_party"][0]["modified"] = True
            d["active_third_party"][0]["delta_doc"] = "none"

        def m7_undeclared_imported_dir(_d: dict, r: Path) -> None:
            (r / "third_party" / "imported" / "rogue_drv").mkdir(parents=True)

        def m8_corrupted_m29_sentinel(_d: dict, r: Path) -> None:
            (r / "apps" / "ext_compat" / "ext_m29.c").write_text("tampered\n", encoding="utf-8")

        mutations = [
            ("m1_bad_reactos_sha", m1_bad_reactos_sha),
            ("m2_wrong_reactos_sha", m2_wrong_reactos_sha),
            ("m3_invalid_decision", m3_invalid_decision),
            ("m4_unverified_import", m4_unverified_import),
            ("m5_missing_notice", m5_missing_notice),
            ("m6_modified_no_delta", m6_modified_no_delta),
            ("m7_undeclared_imported_dir", m7_undeclared_imported_dir),
            ("m8_corrupted_m29_sentinel", m8_corrupted_m29_sentinel),
        ]

        rejected = 0
        for name, fn in mutations:
            with tempfile.TemporaryDirectory(prefix="apex_m31_mut_") as mtd:
                mr = Path(mtd)
                (mr / "THIRD_PARTY_LICENSES.md").write_text(
                    "4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70\n",
                    encoding="utf-8",
                )
                (mr / "apps" / "ext_compat").mkdir(parents=True)
                (mr / "apps" / "ext_compat" / "ext_m29.c").write_text(
                    f"static const char S[] = {M29_SENTINEL};\n", encoding="utf-8"
                )
                cand = copy.deepcopy(base)
                fn(cand, mr)
                m_errs = validate_manifest(cand, mr)
                if not m_errs:
                    sys.stderr.write(f"[M31_REUSE_SELF_TEST] FAIL mutation NOT rejected: {name}\n")
                    return 1
                rejected += 1

    print(
        f"[M31_REUSE_SELF_TEST] PASS ({rejected}/{len(mutations)} negative reuse/license mutations rejected)"
    )
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Verify Apex OS M31 upstream reuse controls.")
    ap.add_argument("--repo-root", default=".", help="Path to Apex OS repository root")
    ap.add_argument(
        "--manifest",
        default="third_party/UPSTREAM_MANIFEST.json",
        help="Manifest path relative to --repo-root",
    )
    ap.add_argument("--self-test", action="store_true", help="Run 8 negative mutation self-tests")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    root = Path(args.repo_root).resolve()
    mp = root / args.manifest
    if not mp.is_file():
        sys.stderr.write(f"[M31_REUSE] ERROR: manifest not found: {mp}\n")
        return 1

    try:
        data = json.loads(mp.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        sys.stderr.write(f"[M31_REUSE] ERROR: invalid JSON in {mp}: {exc}\n")
        return 1

    errs = validate_manifest(data, root)
    if errs:
        for e in errs:
            sys.stderr.write(f"[M31_REUSE] FAIL: {e}\n")
        return 1

    active_n = len(data["active_third_party"])
    cand_n = len(data["candidates"])
    imp_cands = sum(1 for c in data["candidates"] if c.get("imported"))
    print(
        f"[M31_REUSE] PASS (reactos_pin={data['reactos_pin']['revision'][:12]}..., "
        f"active={active_n}, candidates={cand_n}, imported_candidates={imp_cands}, sentinel=OK)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
