#!/usr/bin/env python3
"""
M45 WO 7 — Repeatable Release Media Comparator & Manifest Verifier.

Compares two independent clean workspace builds of the same revision:
  - Top-level bundle artifacts: ISO, disk-template.img, tar.gz, zip, kernel ELF
  - Full FAT32 disk-template inventories and per-member SHA-256 digests
  - Full ISO9660 inventories and per-member SHA-256 digests (including every
    /boot/grub/i386-pc/*.mod and eltorito.img WITHOUT normalizing boot-module
    or El Torito differences)
  - Fail-closed verification against tools/release_payload_manifest.json
  - Separate recording of container image digest, input hashes, observed build
    tool versions, and host QEMU version
"""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path


PART_OFFSET = 2048 * 512


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def run_cmd(argv: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(argv, capture_output=True, text=True)


def list_fat32_tree(disk_img: Path) -> tuple[list[str], dict[str, dict]]:
    """Return (root_dirs, {'/APEX/NAME': {'size': ..., 'sha256': ...}})."""
    root_dirs: list[str] = []
    members: dict[str, dict] = {}
    img_spec = f"{disk_img}@@{PART_OFFSET}"

    r_root = run_cmd(["mdir", "-b", "-i", img_spec, "::/"])
    if r_root.returncode != 0:
        raise RuntimeError(f"mdir root failed on {disk_img}: {r_root.stderr}")
    for ln in r_root.stdout.splitlines():
        s = ln.strip()
        if s.startswith("::/"):
            entry = s[3:].rstrip("/")
            if entry:
                root_dirs.append(entry.upper())

    r_apex = run_cmd(["mdir", "-b", "-i", img_spec, "::/APEX"])
    if r_apex.returncode != 0:
        raise RuntimeError(f"mdir /APEX failed on {disk_img}: {r_apex.stderr}")

    with tempfile.TemporaryDirectory(prefix="wo7_fat_") as td:
        for ln in r_apex.stdout.splitlines():
            s = ln.strip()
            if not s.startswith("::/APEX/"):
                continue
            name = s.split("/")[-1].strip().upper()
            if not name:
                continue
            dst = Path(td) / name
            r_cp = run_cmd(["mcopy", "-i", img_spec, f"::/APEX/{name}", str(dst)])
            if r_cp.returncode != 0 or not dst.is_file():
                raise RuntimeError(f"mcopy failed for ::/APEX/{name}: {r_cp.stderr}")
            members[f"/APEX/{name}"] = {
                "size": dst.stat().st_size,
                "sha256": sha256_file(dst),
            }
    return sorted(set(root_dirs)), dict(sorted(members.items()))


def extract_and_hash_iso(iso_path: Path) -> dict[str, dict]:
    """Extract ISO9660 tree with xorriso -osirrox and hash every regular file."""
    members: dict[str, dict] = {}
    with tempfile.TemporaryDirectory(prefix="wo7_iso_") as td:
        td_path = Path(td)
        res = run_cmd([
            "xorriso", "-osirrox", "on",
            "-indev", str(iso_path),
            "-extract", "/", str(td_path),
        ])
        if res.returncode != 0:
            raise RuntimeError(f"xorriso extract failed on {iso_path}: {res.stderr}")
        for p in sorted(td_path.rglob("*")):
            if p.is_file():
                rel = "/" + p.relative_to(td_path).as_posix()
                members[rel] = {
                    "size": p.stat().st_size,
                    "sha256": sha256_file(p),
                }
    return members


def validate_manifest(
    manifest: dict,
    version: str,
    root_dirs: list[str],
    fat_members: dict[str, dict],
    iso_members: dict[str, dict],
    bundle_dir: Path,
) -> list[str]:
    errors: list[str] = []
    expected_disk = sorted(manifest["release_disk_files"])
    actual_disk = sorted(k.split("/")[-1] for k in fat_members.keys())
    if actual_disk != expected_disk:
        missing = sorted(set(expected_disk) - set(actual_disk))
        extra = sorted(set(actual_disk) - set(expected_disk))
        errors.append(f"release_disk_files mismatch: missing={missing} extra={extra}")

    forbidden_dev = set(f.upper() for f in manifest["dev_only_excluded_files"])
    leaked_dev = sorted(set(actual_disk) & forbidden_dev)
    if leaked_dev:
        errors.append(f"dev-only files leaked onto release disk: {leaked_dev}")

    forbidden_dirs = set(d.upper() for d in manifest["qualification_forbidden_dirs"])
    leaked_dirs = sorted(set(root_dirs) & forbidden_dirs)
    if leaked_dirs:
        errors.append(f"forbidden qualification directories on release disk: {leaked_dirs}")

    for req_iso in manifest["iso_required_members"]:
        if req_iso not in iso_members:
            errors.append(f"missing required ISO member: {req_iso}")

    expected_bundle = sorted(
        f.replace("{VERSION}", version) for f in manifest["release_bundle_files"]
    )
    actual_bundle = sorted(p.name for p in bundle_dir.iterdir() if p.is_file())
    if actual_bundle != expected_bundle:
        missing = sorted(set(expected_bundle) - set(actual_bundle))
        extra = sorted(set(actual_bundle) - set(expected_bundle))
        errors.append(f"release_bundle_files mismatch: missing={missing} extra={extra}")

    return errors


def compare_member_maps(m1: dict[str, dict], m2: dict[str, dict]) -> dict:
    k1, k2 = set(m1.keys()), set(m2.keys())
    only_1 = sorted(k1 - k2)
    only_2 = sorted(k2 - k1)
    diff_members = []
    for k in sorted(k1 & k2):
        if m1[k]["sha256"] != m2[k]["sha256"] or m1[k]["size"] != m2[k]["size"]:
            diff_members.append({
                "path": k,
                "build1": m1[k],
                "build2": m2[k],
            })
    return {
        "total_build1": len(m1),
        "total_build2": len(m2),
        "only_in_build1": only_1,
        "only_in_build2": only_2,
        "different_members": diff_members,
        "all_identical": (not only_1 and not only_2 and not diff_members),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="WO 7 clean double-build release media comparator")
    ap.add_argument("--manifest", required=True, help="Path to tools/release_payload_manifest.json")
    ap.add_argument("--version", required=True, help="Expected Apex OS version (e.g. 0.4.5)")
    ap.add_argument("--build1-dir", required=True, help="First clean build release-v<VER> directory")
    ap.add_argument("--build2-dir", required=True, help="Second clean build release-v<VER> directory")
    ap.add_argument("--kernel1", required=True, help="Build 1 apex_krnl64.elf")
    ap.add_argument("--kernel2", required=True, help="Build 2 apex_krnl64.elf")
    ap.add_argument("--container-digest", default="unknown", help="Pinned build container image digest")
    ap.add_argument("--host-qemu-version", default="unknown", help="Host QEMU version string")
    ap.add_argument("--input-hashes-json", default="", help="Optional JSON file of declared input hashes")
    ap.add_argument("--tool-versions-json", default="", help="Optional JSON file of observed container tool versions")
    ap.add_argument("--out-report", required=True, help="Output JSON report path")
    args = ap.parse_args()

    ver = args.version
    b1 = Path(args.build1_dir)
    b2 = Path(args.build2_dir)
    manifest = json.loads(Path(args.manifest).read_text(encoding="utf-8"))

    bundle_name = f"apex-os-v{ver}-amd64"
    iso_name = f"{bundle_name}.iso"
    disk_name = f"apex-os-v{ver}-disk-template.img"
    tar_name = f"{bundle_name}.tar.gz"
    zip_name = f"{bundle_name}.zip"

    top_artifacts = {}
    for label, p1, p2 in [
        ("kernel_elf", Path(args.kernel1), Path(args.kernel2)),
        ("iso", b1 / iso_name, b2 / iso_name),
        ("disk_template", b1 / disk_name, b2 / disk_name),
        ("tar_gz", b1 / tar_name, b2 / tar_name),
        ("zip", b1 / zip_name, b2 / zip_name),
    ]:
        h1, s1 = sha256_file(p1), p1.stat().st_size
        h2, s2 = sha256_file(p2), p2.stat().st_size
        top_artifacts[label] = {
            "build1_size": s1,
            "build1_sha256": h1,
            "build2_size": s2,
            "build2_sha256": h2,
            "byte_identical": (h1 == h2 and s1 == s2),
        }

    rdirs1, fat1 = list_fat32_tree(b1 / disk_name)
    rdirs2, fat2 = list_fat32_tree(b2 / disk_name)
    iso1 = extract_and_hash_iso(b1 / iso_name)
    iso2 = extract_and_hash_iso(b2 / iso_name)

    man_err1 = validate_manifest(manifest, ver, rdirs1, fat1, iso1, b1 / bundle_name)
    man_err2 = validate_manifest(manifest, ver, rdirs2, fat2, iso2, b2 / bundle_name)

    fat_cmp = compare_member_maps(fat1, fat2)
    iso_cmp = compare_member_maps(iso1, iso2)

    input_hashes = {}
    if args.input_hashes_json and Path(args.input_hashes_json).is_file():
        input_hashes = json.loads(Path(args.input_hashes_json).read_text(encoding="utf-8"))
    tool_versions = {}
    if args.tool_versions_json and Path(args.tool_versions_json).is_file():
        tool_versions = json.loads(Path(args.tool_versions_json).read_text(encoding="utf-8"))

    all_top_identical = all(v["byte_identical"] for v in top_artifacts.values())
    overall_pass = (
        all_top_identical
        and fat_cmp["all_identical"]
        and iso_cmp["all_identical"]
        and not man_err1
        and not man_err2
    )

    report = {
        "schema_version": 1,
        "version": ver,
        "manifest_version": manifest.get("manifest_version"),
        "container_image_digest": args.container_digest,
        "host_qemu_version": args.host_qemu_version,
        "input_hashes": input_hashes,
        "observed_container_tools": tool_versions,
        "top_level_artifacts": top_artifacts,
        "fat32_member_comparison": fat_cmp,
        "iso9660_member_comparison": iso_cmp,
        "build1_manifest_errors": man_err1,
        "build2_manifest_errors": man_err2,
        "residual_metadata_exceptions": [],
        "overall_pass": overall_pass,
    }

    out_p = Path(args.out_report)
    out_p.parent.mkdir(parents=True, exist_ok=True)
    out_p.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    print(f"[WO7_REPRO] overall_pass={overall_pass}")
    for k, v in top_artifacts.items():
        print(f"  {k:14s}: byte_identical={v['byte_identical']} size={v['build1_size']} sha256={v['build1_sha256']}")
    print(f"  fat32_members : all_identical={fat_cmp['all_identical']} count={fat_cmp['total_build1']}")
    print(f"  iso9660_members: all_identical={iso_cmp['all_identical']} count={iso_cmp['total_build1']}")
    if man_err1 or man_err2:
        print(f"  manifest_errs : b1={man_err1} b2={man_err2}", file=sys.stderr)
    return 0 if overall_pass else 1


if __name__ == "__main__":
    raise SystemExit(main())
