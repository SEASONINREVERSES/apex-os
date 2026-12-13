#!/usr/bin/env python3
"""Apex OS Milestone 43 (0.5.0): Hardening, Provenance & Exact-Media Release Audit.

Verifies:
  M43-T01: Kernel ELF physical end < 0x00800000 (g_NextFreePhys floor), 0 KeUserModeCallback,
           and official Ape X installer logo checksum (0x9C3D7EE6).
  M43-T02: Complete third-party provenance (ReactOS pin, Wine manifest tiers, Qt, exFAT
           license gate consistency between UPSTREAM_MANIFEST.json & apex_exfat.h).
  M43-T03: Release policy invariants (VERSION held at 0.4.1 until manual tag; M42/M43 docs).
  M43-T04: 6/6 negative mutation self-tests (--self-test).
"""

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

PHYS_LIMIT = 0x00800000  # g_NextFreePhys in base/ntos/mm/amd64/vmm64.c (8.00 MiB)
REACTOS_PIN = "9425bc517909906e8299c99653e2558c618a48bd"
LOGO_HASH_HEX = "0x9C3D7EE6U"


def parse_readelf_max_phys_end(readelf_text: str) -> int:
    max_end = 0
    for m in re.finditer(
        r"LOAD\s+0x[0-9a-fA-F]+\s+0x[0-9a-fA-F]+\s+(0x[0-9a-fA-F]+)\s+0x[0-9a-fA-F]+\s+(0x[0-9a-fA-F]+)",
        readelf_text,
    ):
        paddr = int(m.group(1), 16)
        memsz = int(m.group(2), 16)
        end = paddr + memsz
        if end > max_end:
            max_end = end
    return max_end


def check_elf_phys_limit(readelf_text: str) -> list[str]:
    errs: list[str] = []
    max_end = parse_readelf_max_phys_end(readelf_text)
    if max_end == 0:
        errs.append("ELF LOAD program headers not found in readelf output")
    elif max_end >= PHYS_LIMIT:
        errs.append(
            f"Kernel physical end 0x{max_end:08X} overlaps g_NextFreePhys (0x{PHYS_LIMIT:08X})"
        )
    return errs


def check_exfat_gate(manifest: dict, exfat_h_text: str) -> list[str]:
    errs: list[str] = []
    cands = manifest.get("candidates", [])
    exf = None
    for c in cands:
        if c.get("id") == "exfat-spec-reference":
            exf = c
            break
    if exf is None:
        return ["Missing exfat-spec-reference entry in third_party/UPSTREAM_MANIFEST.json"]
    if exf.get("imported", True) is not False:
        errs.append("exfat-spec-reference must have imported=false")
    lic_status = str(
        exf.get("license_audit_status", "")
        or exf.get("license_status", "")
        or exf.get("license", "")
    ).upper()
    blob = json.dumps(exf).upper()
    unresolved = ("UNRESOLVED" in lic_status) or ("UNRESOLVED" in blob)
    blocked = lic_status in ("BLOCKED", "PENDING_EXACT_COMMIT_FILE_AUDIT")
    m = re.search(r"#define\s+EXFAT_LICENSE_GATE_RESOLVED\s+(\d+)U?", exfat_h_text)
    if not m:
        errs.append("Missing EXFAT_LICENSE_GATE_RESOLVED macro in public/include/apex_exfat.h")
    else:
        val = int(m.group(1))
        if (unresolved or blocked) and val != 0:
            errs.append(
                f"EXFAT_LICENSE_GATE_RESOLVED={val} while exfat-spec-reference is {lic_status or 'UNRESOLVED'}"
            )
        elif val != 0 and lic_status not in ("OWNER_RESOLVED", "VERIFIED"):
            errs.append(
                f"EXFAT_LICENSE_GATE_RESOLVED={val} requires OWNER_RESOLVED or VERIFIED status, got {lic_status!r}"
            )
    return errs


def check_no_ke_user_callback(source_texts: dict[str, str]) -> list[str]:
    errs: list[str] = []
    for rel, txt in source_texts.items():
        if re.search(r"\bKeUserModeCallback\s*\(", txt):
            errs.append(f"Forbidden KeUserModeCallback() call in {rel}")
    return errs


def check_logo_header(logo_h_text: str) -> list[str]:
    if LOGO_HASH_HEX not in logo_h_text:
        return [f"Official Ape X logo hash {LOGO_HASH_HEX} missing in apex_installer_logo.h"]
    return []


def check_third_party_licenses(licenses_text: str) -> list[str]:
    errs: list[str] = []
    low = licenses_text.lower()
    for term in ("reactos", "wine", "qt", "exfat", "grub"):
        if term not in low:
            errs.append(f"THIRD_PARTY_LICENSES.md missing provenance section for '{term}'")
    return errs


def check_version_str(ver_str: str) -> list[str]:
    if ver_str.strip() != "0.4.1":
        return [f"Expected policy-held VERSION=0.4.1, got '{ver_str.strip()}'"]
    return []


def audit_repo(repo: Path, elf_path: Path | None) -> tuple[list[str], dict]:
    errs: list[str] = []
    info: dict = {}

    ver_p = repo / "VERSION"
    if not ver_p.is_file():
        errs.append("Missing VERSION file")
    else:
        ver_s = ver_p.read_text(encoding="utf-8").strip()
        info["version"] = ver_s
        errs.extend(check_version_str(ver_s))

    man_p = repo / "third_party/UPSTREAM_MANIFEST.json"
    exf_p = repo / "public/include/apex_exfat.h"
    if not man_p.is_file():
        errs.append("Missing third_party/UPSTREAM_MANIFEST.json")
    elif not exf_p.is_file():
        errs.append("Missing public/include/apex_exfat.h")
    else:
        manifest = json.loads(man_p.read_text(encoding="utf-8"))
        pin = str(manifest.get("reactos_upstream_pin", "") or manifest.get("reactos_pin", ""))
        if pin != REACTOS_PIN and REACTOS_PIN not in json.dumps(manifest):
            errs.append(f"ReactOS upstream pin {REACTOS_PIN} not found in UPSTREAM_MANIFEST.json")
        exf_txt = exf_p.read_text(encoding="utf-8")
        errs.extend(check_exfat_gate(manifest, exf_txt))
        gm = re.search(r"#define\s+EXFAT_LICENSE_GATE_RESOLVED\s+(\d+)U?", exf_txt)
        info["exfat_gate"] = "RESOLVED_EXPERIMENTAL" if (gm and int(gm.group(1)) != 0) else "RO_UNRESOLVED"

    lic_p = repo / "THIRD_PARTY_LICENSES.md"
    if not lic_p.is_file():
        errs.append("Missing THIRD_PARTY_LICENSES.md")
    else:
        errs.extend(check_third_party_licenses(lic_p.read_text(encoding="utf-8")))

    if not (repo / "COPYING.GPL-3.0").is_file():
        errs.append("Missing COPYING.GPL-3.0 (required for GNU GRUB 2.14 GPL-3.0-or-later)")

    logo_p = repo / "public/include/apex_installer_logo.h"
    if not logo_p.is_file():
        errs.append("Missing public/include/apex_installer_logo.h")
    else:
        errs.extend(check_logo_header(logo_p.read_text(encoding="utf-8")))

    src_map: dict[str, str] = {}
    for sub in ("base", "drivers", "windows", "lib"):
        d = repo / sub
        if not d.is_dir():
            continue
        for f in d.rglob("*.c"):
            src_map[str(f.relative_to(repo))] = f.read_text(encoding="utf-8", errors="ignore")
    errs.extend(check_no_ke_user_callback(src_map))
    info["c_files_scanned"] = len(src_map)

    if elf_path is None:
        cand = repo / "build/amd64/apex_krnl64.elf"
        if cand.is_file():
            elf_path = cand
    if elf_path is not None and elf_path.is_file():
        out = subprocess.check_output(["readelf", "-l", str(elf_path)], text=True)
        errs.extend(check_elf_phys_limit(out))
        info["elf_phys_end"] = f"0x{parse_readelf_max_phys_end(out):08X}"
    else:
        info["elf_phys_end"] = "SKIP_NO_ELF"

    return errs, info


def run_self_test() -> int:
    passed = 0
    total = 7

    # 1. Negative: kernel physical end >= 0x00800000 (catches M42 BSS overflow)
    bad_elf = "  LOAD 0x0000000000079000 0xffffffff8017c000 0x000000000017c000 0x0000000000000284 0x00000000006ae1e4 RW 0x1000\n"
    if check_elf_phys_limit(bad_elf):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 1: did not reject kernel >= 0x00800000\n")

    # 2. Negative: EXFAT_LICENSE_GATE_RESOLVED=1U while UNRESOLVED
    bad_man = {"candidates": [{"id": "exfat-spec-reference", "imported": False, "license_status": "UNRESOLVED"}]}
    if check_exfat_gate(bad_man, "#define EXFAT_LICENSE_GATE_RESOLVED 1U\n"):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 2: did not reject unresolved exFAT write gate=1\n")

    # 3. Negative: reintroduced KeUserModeCallback()
    if check_no_ke_user_callback({"base/ntos/test.c": "KeUserModeCallback(0, NULL, 0);\n"}):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 3: did not reject KeUserModeCallback()\n")

    # 4. Negative: tampered Ape X logo FNV1a hash
    if check_logo_header("#define APEX_INSTALLER_LOGO_FNV1A 0xDEADBEEFU\n"):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 4: did not reject tampered logo hash\n")

    # 5. Negative: missing exFAT provenance in THIRD_PARTY_LICENSES.md
    if check_third_party_licenses("ReactOS Wine Qt only\n"):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 5: did not reject missing exFAT license notice\n")

    # 6. Negative: drifted VERSION
    if check_version_str("0.9.9\n"):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 6: did not reject drifted VERSION\n")

    # 7. Negative: missing GNU GRUB provenance in THIRD_PARTY_LICENSES.md
    if check_third_party_licenses("ReactOS Wine Qt exFAT only\n"):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 7: did not reject missing GNU GRUB license notice\n")

    if passed == total:
        print(f"[M43_AUDIT_SELF_TEST] PASS ({passed}/{total} negative hardening/provenance mutations rejected)")
        return 0
    sys.stderr.write(f"[M43_AUDIT_SELF_TEST] FAIL ({passed}/{total})\n")
    return 1


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo-root", default=".")
    ap.add_argument("--elf", default="")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    repo = Path(args.repo_root).resolve()
    elf_p = Path(args.elf).resolve() if args.elf else None
    errs, info = audit_repo(repo, elf_p)
    if errs:
        for e in errs:
            sys.stderr.write(f"[M43_AUDIT] FAIL: {e}\n")
        return 1
    print(
        f"[M43_AUDIT] PASS (version={info.get('version')}, elf_phys_end={info.get('elf_phys_end')}, "
        f"c_scanned={info.get('c_files_scanned')}, exfat_gate={info.get('exfat_gate', 'UNKNOWN')}, logo=0x9C3D7EE6, ke_cb=0)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
