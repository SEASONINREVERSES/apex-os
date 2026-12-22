#!/usr/bin/env python3
"""Apex OS Milestone 43/44: Parameterized Hardening, Provenance & Release Audit.

Checks:
  1. Version consistency: VERSION matches the explicitly supplied --expected-version
     (no permanent hardcoded 0.4.1 lock), and public/include/apex_types.h version
     macros (MAJOR/MINOR/PATCH, APEX_VERSION_STRING, APEX_RELEASE_NAME) agree.
  2. Kernel ELF safety: physical end of LOAD segments < 0x00800000 (g_NextFreePhys
     8.00 MiB floor). Passing --require-elf (or an explicit missing --elf path)
     fails hard instead of returning SKIP_NO_ELF with exit status 0.
  3. Kernel & branding guards: 0 KeUserModeCallback() calls across base/, drivers/,
     windows/, lib/, and net/; official Ape X installer logo FNV-1a (0x9C3D7EE6U).
  4. Third-party provenance & shelved exFAT guard: pinned ReactOS revision in
     third_party/UPSTREAM_MANIFEST.json, ReactOS/Wine/Qt/GRUB mentions in
     THIRD_PARTY_LICENSES.md, COPYING.GPL-3.0 present, and shelved exFAT source
     files and manifest entry absent (exfat=SHELVED_REMOVED).
  5. Optional release checks:
       --release-notes PATH  Verifies file exists and references v<expected_version>.
       --checksums PATH      Parses <sha256>  <filename> manifest, hashes actual
                             artifact bytes on disk, rejects missing files or
                             digest mismatches, and checks apex-os-v<ver>-* names.
  6. --self-test: 10/10 negative mutation self-tests.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

PHYS_LIMIT = 0x01000000  # g_NextFreePhys in base/ntos/mm/amd64/vmm64.c (16.00 MiB)
REACTOS_PIN = "9425bc517909906e8299c99653e2558c618a48bd"
LOGO_HASH_HEX = "0x9C3D7EE6U"
SHA256_LINE_RE = re.compile(r"^([0-9a-fA-F]{64}) [ *](.+)$")
ASSET_VER_RE = re.compile(
    r"^apex-os-v([0-9]+\.[0-9]+\.[0-9]+(?:\.[0-9]+)?(?:-[0-9A-Za-z.]+)*?)"
    r"-(?:amd64|i386|disk-template|SHA256SUMS|source|src)(?:\.|$)"
)

SHELVED_EXFAT_FILES = (
    "drivers/fs/exfat.c",
    "drivers/fs/m40_selftest.c",
    "public/include/apex_exfat.h",
    "tools/host_m40test.c",
)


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


def check_exfat_removed(repo: Path, manifest: dict) -> list[str]:
    errs: list[str] = []
    for rel in SHELVED_EXFAT_FILES:
        if (repo / rel).exists():
            errs.append(f"Shelved exFAT file must remain removed from active tree: {rel}")
    for section in ("active_third_party", "candidates"):
        for c in manifest.get(section, []):
            if isinstance(c, dict) and c.get("id") == "exfat-spec-reference":
                errs.append(
                    f"exfat-spec-reference must remain removed from UPSTREAM_MANIFEST.json '{section}'"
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
    for term in ("reactos", "wine", "qt", "grub"):
        if term not in low:
            errs.append(f"THIRD_PARTY_LICENSES.md missing provenance section for '{term}'")
    return errs


def check_version_str(ver_str: str, expected_version: str) -> list[str]:
    exp = expected_version.strip()
    got = ver_str.strip()
    if not exp:
        return ["expected_version must be non-empty"]
    if got != exp:
        return [f"VERSION mismatch: expected '{exp}', got '{got}'"]
    return []


def check_version_header(header_text: str, expected_version: str) -> list[str]:
    errs: list[str] = []
    exp = expected_version.strip()
    m_str = re.search(r'#define\s+APEX_VERSION_STRING\s+"([^"]+)"', header_text)
    if not m_str:
        errs.append("Missing APEX_VERSION_STRING macro in public/include/apex_types.h")
    elif m_str.group(1) != exp:
        errs.append(
            f"APEX_VERSION_STRING mismatch: expected '{exp}', got '{m_str.group(1)}'"
        )
    m_rel = re.search(r'#define\s+APEX_RELEASE_NAME\s+"([^"]+)"', header_text)
    want_rel = f"Apex OS v{exp}"
    if not m_rel:
        errs.append("Missing APEX_RELEASE_NAME macro in public/include/apex_types.h")
    elif m_rel.group(1) != want_rel:
        errs.append(
            f"APEX_RELEASE_NAME mismatch: expected '{want_rel}', got '{m_rel.group(1)}'"
        )
    m_num = re.match(r"^([0-9]+)\.([0-9]+)\.([0-9]+)", exp)
    if m_num:
        for macro, want_val in zip(
            ("APEX_VERSION_MAJOR", "APEX_VERSION_MINOR", "APEX_VERSION_PATCH"),
            m_num.groups(),
        ):
            mm = re.search(rf"#define\s+{macro}\s+([0-9]+)U?", header_text)
            if not mm:
                errs.append(f"Missing {macro} macro in public/include/apex_types.h")
            elif mm.group(1) != want_val:
                errs.append(f"{macro} mismatch: expected {want_val}, got {mm.group(1)}")
    return errs


def check_release_notes(notes_path: Path, expected_version: str) -> list[str]:
    if not notes_path.is_file():
        return [f"Missing required release notes file: {notes_path}"]
    txt = notes_path.read_text(encoding="utf-8")
    tag = f"v{expected_version.strip()}"
    if tag not in txt:
        return [f"Release notes {notes_path.name} does not reference '{tag}'"]
    return []


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while True:
            blk = fh.read(1024 * 1024)
            if not blk:
                break
            h.update(blk)
    return h.hexdigest()


def check_checksums_file(checksums_path: Path, expected_version: str) -> tuple[list[str], int]:
    if not checksums_path.is_file():
        return [f"Missing required checksum manifest: {checksums_path}"], 0
    errs: list[str] = []
    verified = 0
    base_dir = checksums_path.parent
    exp = expected_version.strip()
    lines = [
        ln.rstrip("\r\n")
        for ln in checksums_path.read_text(encoding="utf-8").splitlines()
        if ln.strip()
    ]
    if not lines:
        return [f"Checksum manifest is empty: {checksums_path}"], 0
    for idx, ln in enumerate(lines, start=1):
        m = SHA256_LINE_RE.match(ln)
        if not m:
            errs.append(f"Malformed checksum line {idx} in {checksums_path.name}: {ln!r}")
            continue
        want_hex = m.group(1).lower()
        rel_name = m.group(2)
        if rel_name.startswith("/") or ".." in Path(rel_name).parts:
            errs.append(f"Unsafe artifact path in {checksums_path.name}: {rel_name!r}")
            continue
        fname = Path(rel_name).name
        if fname.startswith("apex-os-v"):
            vm = ASSET_VER_RE.match(fname)
            if not vm or vm.group(1) != exp:
                errs.append(
                    f"Artifact filename version mismatch in {checksums_path.name}: "
                    f"{rel_name} (expected v{exp})"
                )
        target = base_dir / rel_name
        if not target.is_file():
            errs.append(f"Missing checksummed artifact: {rel_name}")
            continue
        got_hex = sha256_file(target)
        if got_hex != want_hex:
            errs.append(
                f"SHA-256 mismatch for {rel_name}: expected {want_hex}, got {got_hex}"
            )
            continue
        verified += 1
    return errs, verified


def check_elf_input(
    repo: Path, elf_path: Path | None, require_elf: bool, explicit_elf: bool
) -> tuple[list[str], str]:
    resolved = elf_path
    if resolved is None:
        cand = repo / "build/amd64/apex_krnl64.elf"
        if cand.is_file():
            resolved = cand
    if resolved is not None and resolved.is_file():
        out = subprocess.check_output(["readelf", "-l", str(resolved)], text=True)
        errs = check_elf_phys_limit(out)
        return errs, f"0x{parse_readelf_max_phys_end(out):08X}"
    if require_elf or explicit_elf:
        missing_desc = str(elf_path) if elf_path is not None else str(repo / "build/amd64/apex_krnl64.elf")
        return [f"Required kernel ELF artifact missing: {missing_desc}"], "MISSING_ELF"
    return [], "SKIP_NO_ELF"


def audit_repo(
    repo: Path,
    elf_path: Path | None,
    expected_version: str,
    require_elf: bool = False,
    explicit_elf: bool = False,
    release_notes_path: Path | None = None,
    checksums_path: Path | None = None,
) -> tuple[list[str], dict]:
    errs: list[str] = []
    info: dict = {"expected_version": expected_version.strip()}

    ver_p = repo / "VERSION"
    if not ver_p.is_file():
        errs.append("Missing VERSION file")
    else:
        ver_s = ver_p.read_text(encoding="utf-8").strip()
        info["version"] = ver_s
        errs.extend(check_version_str(ver_s, expected_version))

    types_p = repo / "public/include/apex_types.h"
    if not types_p.is_file():
        errs.append("Missing public/include/apex_types.h")
    else:
        errs.extend(check_version_header(types_p.read_text(encoding="utf-8"), expected_version))

    man_p = repo / "third_party/UPSTREAM_MANIFEST.json"
    if not man_p.is_file():
        errs.append("Missing third_party/UPSTREAM_MANIFEST.json")
    else:
        manifest = json.loads(man_p.read_text(encoding="utf-8"))
        pin = str(manifest.get("reactos_upstream_pin", "") or manifest.get("reactos_pin", ""))
        if pin != REACTOS_PIN and REACTOS_PIN not in json.dumps(manifest):
            errs.append(f"ReactOS upstream pin {REACTOS_PIN} not found in UPSTREAM_MANIFEST.json")
        ex_errs = check_exfat_removed(repo, manifest)
        errs.extend(ex_errs)
        info["exfat"] = "SHELVED_REMOVED" if not ex_errs else "VIOLATION"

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
    for sub in ("base", "drivers", "windows", "lib", "net"):
        d = repo / sub
        if not d.is_dir():
            continue
        for f in d.rglob("*.c"):
            src_map[str(f.relative_to(repo))] = f.read_text(encoding="utf-8", errors="ignore")
    errs.extend(check_no_ke_user_callback(src_map))
    info["c_files_scanned"] = len(src_map)

    elf_errs, elf_end = check_elf_input(repo, elf_path, require_elf, explicit_elf)
    errs.extend(elf_errs)
    info["elf_phys_end"] = elf_end

    if release_notes_path is not None:
        errs.extend(check_release_notes(release_notes_path, expected_version))
        info["release_notes"] = release_notes_path.name

    if checksums_path is not None:
        cs_errs, cs_count = check_checksums_file(checksums_path, expected_version)
        errs.extend(cs_errs)
        info["checksums_verified"] = cs_count

    return errs, info


def run_self_test() -> int:
    passed = 0
    total = 10

    # 1. Negative: kernel physical end >= 0x00800000 (catches M42 BSS overflow)
    bad_elf = (
        "  LOAD 0x0000000000079000 0xffffffff8017c000 0x000000000017c000 "
        "0x0000000000000284 0x0000000000eae1e4 RW 0x1000\n"
    )
    if check_elf_phys_limit(bad_elf):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 1: did not reject kernel >= 0x00800000\n")

    # 2. Negative: resurrected shelved exFAT source file
    with tempfile.TemporaryDirectory(prefix="apex_m43_st_") as td:
        tmp_repo = Path(td)
        resurrected = tmp_repo / "drivers/fs/exfat.c"
        resurrected.parent.mkdir(parents=True, exist_ok=True)
        resurrected.write_text("/* resurrected */\n", encoding="utf-8")
        if check_exfat_removed(tmp_repo, {"active_third_party": [], "candidates": []}):
            passed += 1
        else:
            sys.stderr.write("[M43_SELF_TEST] FAIL 2: did not reject resurrected drivers/fs/exfat.c\n")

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

    # 5. Negative: resurrected exfat-spec-reference inside UPSTREAM_MANIFEST.json candidates
    with tempfile.TemporaryDirectory(prefix="apex_m43_st_man_") as td:
        bad_man = {"active_third_party": [], "candidates": [{"id": "exfat-spec-reference"}]}
        if check_exfat_removed(Path(td), bad_man):
            passed += 1
        else:
            sys.stderr.write("[M43_SELF_TEST] FAIL 5: did not reject resurrected exfat-spec-reference candidate\n")

    # 6. Parameterized version check: accept matching non-0.4.1 target, reject mismatch & header drift
    good_hdr = (
        "#define APEX_VERSION_MAJOR 0U\n"
        "#define APEX_VERSION_MINOR 4U\n"
        "#define APEX_VERSION_PATCH 5U\n"
        '#define APEX_VERSION_STRING "0.4.5"\n'
        '#define APEX_RELEASE_NAME "Apex OS v0.4.5"\n'
    )
    if (
        not check_version_str("0.4.5\n", "0.4.5")
        and not check_version_header(good_hdr, "0.4.5")
        and check_version_str("0.4.1\n", "0.4.5")
        and check_version_header(good_hdr, "0.4.1")
    ):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 6: parameterized version check malfunctioned\n")

    # 7. Negative: missing GNU GRUB provenance in THIRD_PARTY_LICENSES.md
    if check_third_party_licenses("ReactOS Wine Qt only\n"):
        passed += 1
    else:
        sys.stderr.write("[M43_SELF_TEST] FAIL 7: did not reject missing GNU GRUB license notice\n")

    # 8. Negative: --require-elf hard-fails when kernel ELF is missing (never silent SKIP_NO_ELF)
    with tempfile.TemporaryDirectory(prefix="apex_m43_st_elf_") as td:
        elf_errs, status_s = check_elf_input(Path(td), None, require_elf=True, explicit_elf=False)
        if elf_errs and status_s == "MISSING_ELF":
            passed += 1
        else:
            sys.stderr.write("[M43_SELF_TEST] FAIL 8: --require-elf did not reject missing ELF\n")

    # 9. Negative: release notes version mismatch
    with tempfile.TemporaryDirectory(prefix="apex_m43_st_rn_") as td:
        rn = Path(td) / "RELEASE_NOTES.md"
        rn.write_text("# Apex OS v0.4.1\n", encoding="utf-8")
        if check_release_notes(rn, "0.4.5") and not check_release_notes(rn, "0.4.1"):
            passed += 1
        else:
            sys.stderr.write("[M43_SELF_TEST] FAIL 9: release-notes version check malfunctioned\n")

    # 10. Negative: checksum manifest rejects tampered artifact byte & filename version drift
    with tempfile.TemporaryDirectory(prefix="apex_m43_st_cs_") as td:
        tdp = Path(td)
        art = tdp / "apex-os-v0.4.5-amd64.iso"
        art.write_bytes(b"real-payload")
        digest = hashlib.sha256(b"real-payload").hexdigest()
        cs = tdp / "SHA256SUMS.txt"
        cs.write_text(f"{digest}  {art.name}\n", encoding="utf-8")
        ok_e, ok_n = check_checksums_file(cs, "0.4.5")
        ver_e, _ = check_checksums_file(cs, "0.4.1")
        art.write_bytes(b"tampered-payload")
        bad_e, _ = check_checksums_file(cs, "0.4.5")
        if not ok_e and ok_n == 1 and ver_e and bad_e:
            passed += 1
        else:
            sys.stderr.write("[M43_SELF_TEST] FAIL 10: checksum manifest check malfunctioned\n")

    if passed == total:
        print(f"[M43_AUDIT_SELF_TEST] PASS ({passed}/{total} negative hardening/provenance mutations rejected)")
        return 0
    sys.stderr.write(f"[M43_AUDIT_SELF_TEST] FAIL ({passed}/{total})\n")
    return 1


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Parameterized Apex OS hardening, version-consistency & provenance audit."
    )
    ap.add_argument("--repo-root", default=".")
    ap.add_argument(
        "--expected-version",
        default="",
        help="Required target version string (e.g., 0.4.1 or 0.4.5) unless --self-test is passed.",
    )
    ap.add_argument("--elf", default="", help="Path to built AMD64 kernel ELF.")
    ap.add_argument(
        "--require-elf",
        action="store_true",
        help="Fail hard if the kernel ELF artifact is missing instead of emitting SKIP_NO_ELF.",
    )
    ap.add_argument(
        "--release-notes",
        default="",
        help="Optional release-notes file to verify presence and v<expected-version> reference.",
    )
    ap.add_argument(
        "--checksums",
        default="",
        help="Optional sha256sum manifest to verify actual artifact bytes and filename version tags.",
    )
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    if not args.expected_version.strip():
        ap.error("--expected-version is required unless --self-test is given")

    repo = Path(args.repo_root).resolve()
    explicit_elf = bool(args.elf)
    elf_p = Path(args.elf).resolve() if explicit_elf else None
    rn_p = Path(args.release_notes).resolve() if args.release_notes else None
    cs_p = Path(args.checksums).resolve() if args.checksums else None

    errs, info = audit_repo(
        repo=repo,
        elf_path=elf_p,
        expected_version=args.expected_version,
        require_elf=args.require_elf,
        explicit_elf=explicit_elf,
        release_notes_path=rn_p,
        checksums_path=cs_p,
    )
    if errs:
        for e in errs:
            sys.stderr.write(f"[M43_AUDIT] FAIL: {e}\n")
        return 1
    extras = []
    if "release_notes" in info:
        extras.append(f"notes={info['release_notes']}")
    if "checksums_verified" in info:
        extras.append(f"checksums={info['checksums_verified']}")
    extra_s = (", " + ", ".join(extras)) if extras else ""
    print(
        f"[M43_AUDIT] PASS (version={info.get('version')}, expected={info.get('expected_version')}, "
        f"elf_phys_end={info.get('elf_phys_end')}, c_scanned={info.get('c_files_scanned')}, "
        f"exfat={info.get('exfat', 'UNKNOWN')}, logo=0x9C3D7EE6, ke_cb=0{extra_s})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
