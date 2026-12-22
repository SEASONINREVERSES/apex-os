#!/usr/bin/env python3
"""Independent PE32+ core DLL ABI contract inspector for Apex OS (M45 WO 5).

Shares zero code with tools/mkpe64_dll.py (stdlib struct/json/subprocess only).
Validates built PE32+ core DLLs extracted directly from MBR partition 1 of the
final release disk-template.img (or from a directory) against the authoritative
JSON contracts in base/subsys/contracts/:
  - Exact PE32+ headers (Machine 0x8664, Magic 0x020B, ImageBase)
  - Fixed-base flags (COFF.Characteristics == 0x2023 incl. RELOCS_STRIPPED,
    OptionalHeader.DllCharacteristics == 0x0100 NX_COMPAT only)
  - Section count, exact section names (GDI32.DLL strictly 2 sections),
    strict W^X, and pairwise page-rounded non-overlap
  - Import directory (no forbidden cross-imports; USER32.DLL must not import GDI32.DLL)
  - Data Directory 3 (.pdata) == (0, 0) and Data Directory 5 (.reloc) == (0, 0)
  - Export directory: ordinal_base, NumberOfFunctions == hwm - ordinal_base + 1,
    NumberOfNames == len(exports), strictly ascending ASCII ENT names, exact
    (ordinal, name, kind) for every active export via section EXECUTE bit, and
    zeroed EAT entries for retired/unassigned ordinals
  - Optional live ELF synthetic add-export non-renumbering, retired-gap, and
    negative rejection tests (duplicate ordinal, recycled retired ordinal,
    CODE/DATA kind mismatch)
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

IMAGE_FILE_RELOCS_STRIPPED = 0x0001
IMAGE_DLLCHARACTERISTICS_HIGH_ENTROPY_VA = 0x0020
IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE = 0x0040
IMAGE_DLLCHARACTERISTICS_NX_COMPAT = 0x0100
IMAGE_SCN_MEM_EXECUTE = 0x20000000
IMAGE_SCN_MEM_WRITE = 0x80000000
PAGE_SIZE = 0x1000

CONTRACT_FILES = (
    "kernel32.exports.json",
    "msvcrt.exports.json",
    "user32.exports.json",
    "gdi32.exports.json",
    "ws2_32.exports.json",
    "iphlpapi.exports.json",
    "shell32.exports.json",
    "bcrypt.exports.json",
    "crypt32.exports.json",
    "ntdll.exports.json",
    "advapi32.exports.json",
)


def sha256_bytes(buf: bytes) -> str:
    return hashlib.sha256(buf).hexdigest()


def detect_fat32_offset(img_path: Path) -> int:
    with img_path.open("rb") as f:
        mbr = f.read(512)
        if len(mbr) == 512 and mbr[82:90] == b"FAT32   ":
            return 0
        if len(mbr) == 512 and mbr[510:512] == b"\x55\xaa":
            ptype = mbr[446 + 4]
            lba_start = struct.unpack_from("<I", mbr, 446 + 8)[0]
            if ptype != 0 and lba_start > 0:
                off = lba_start * 512
                f.seek(off)
                vbr = f.read(512)
                if vbr[82:90] == b"FAT32   ":
                    return off
    raise RuntimeError(f"Could not locate FAT32 partition in {img_path}")


def extract_dlls_from_image(img_path: Path, dll_names: list[str], dst_dir: Path) -> dict[str, Path]:
    part_off = detect_fat32_offset(img_path)
    scratch = dst_dir / "inspect_disk.img"
    shutil.copy2(img_path, scratch)
    os.chmod(scratch, 0o644)
    spec = f"{scratch}@@{part_off}" if part_off else str(scratch)
    env = os.environ.copy()
    env["MTOOLS_SKIP_CHECK"] = "1"
    out: dict[str, Path] = {}
    for dll in dll_names:
        target = dst_dir / dll
        proc = subprocess.run(
            ["mcopy", "-i", spec, "-n", f"::/APEX/{dll}", str(target)],
            env=env,
            capture_output=True,
            text=True,
            check=False,
        )
        if proc.returncode != 0:
            raise RuntimeError(f"mcopy ::/APEX/{dll} failed (rc={proc.returncode}): {proc.stderr.strip()}")
        out[dll] = target
    return out


def parse_pe64(data: bytes) -> dict:
    if len(data) < 0x80 or data[0:2] != b"MZ":
        raise ValueError("missing MZ signature")
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if e_lfanew + 24 + 240 > len(data) or data[e_lfanew : e_lfanew + 4] != b"PE\x00\x00":
        raise ValueError("missing PE signature or truncated headers")

    machine, nsec, timestamp, _, _, opt_size, chars = struct.unpack_from("<HHIIIHH", data, e_lfanew + 4)
    opt_off = e_lfanew + 24
    magic = struct.unpack_from("<H", data, opt_off)[0]
    if magic != 0x020B:
        raise ValueError(f"expected PE32+ magic 0x020B, got 0x{magic:04X}")

    entry_rva = struct.unpack_from("<I", data, opt_off + 16)[0]
    image_base = struct.unpack_from("<Q", data, opt_off + 24)[0]
    size_of_image = struct.unpack_from("<I", data, opt_off + 56)[0]
    size_of_headers = struct.unpack_from("<I", data, opt_off + 60)[0]
    dll_chars = struct.unpack_from("<H", data, opt_off + 70)[0]
    num_rva_and_sizes = struct.unpack_from("<I", data, opt_off + 108)[0]

    data_dirs: dict[int, tuple[int, int]] = {}
    for idx in range(min(num_rva_and_sizes, 16)):
        rva, sz = struct.unpack_from("<II", data, opt_off + 112 + idx * 8)
        data_dirs[idx] = (rva, sz)

    sec_off = opt_off + opt_size
    sections = []
    for i in range(nsec):
        so = sec_off + i * 40
        if so + 40 > len(data):
            raise ValueError("truncated section header")
        raw_name = data[so : so + 8]
        sname = raw_name.split(b"\x00", 1)[0].decode("ascii", errors="replace")
        vsz, va, rsz, rptr = struct.unpack_from("<IIII", data, so + 8)
        schars = struct.unpack_from("<I", data, so + 36)[0]
        sections.append({
            "name": sname,
            "virtual_address": va,
            "virtual_size": vsz,
            "raw_size": rsz,
            "raw_ptr": rptr,
            "characteristics": schars,
            "writable": bool(schars & IMAGE_SCN_MEM_WRITE),
            "executable": bool(schars & IMAGE_SCN_MEM_EXECUTE),
        })

    def rva_to_off(rva: int, length: int = 1) -> int:
        for s in sections:
            if s["virtual_address"] <= rva and rva + length <= s["virtual_address"] + s["raw_size"]:
                off = s["raw_ptr"] + (rva - s["virtual_address"])
                if off + length > len(data):
                    raise ValueError(f"RVA 0x{rva:X} maps past EOF")
                return off
        raise ValueError(f"RVA 0x{rva:X} (len {length}) not backed by raw section data")

    def read_cstr(rva: int) -> str:
        off = rva_to_off(rva, 1)
        end = data.find(b"\x00", off)
        if end < 0:
            raise ValueError(f"unterminated C string at RVA 0x{rva:X}")
        return data[off:end].decode("ascii")

    def section_for_rva(rva: int) -> dict | None:
        for s in sections:
            span = max(s["virtual_size"], s["raw_size"])
            if s["virtual_address"] <= rva < s["virtual_address"] + span:
                return s
        return None

    # Imports (Data Directory 1)
    imp_rva, imp_sz = data_dirs.get(1, (0, 0))
    imported_dlls: list[str] = []
    if imp_rva != 0 or imp_sz != 0:
        cur = rva_to_off(imp_rva, 20)
        while cur + 20 <= len(data):
            oft, ts, fwd, name_rva, ft = struct.unpack_from("<IIIII", data, cur)
            if oft == 0 and ts == 0 and fwd == 0 and name_rva == 0 and ft == 0:
                break
            imported_dlls.append(read_cstr(name_rva))
            cur += 20

    # Exports (Data Directory 0)
    exp_rva, exp_sz = data_dirs.get(0, (0, 0))
    export_info: dict = {}
    if exp_rva != 0 and exp_sz != 0:
        eo = rva_to_off(exp_rva, 40)
        _, _, _, _, name_rva, ord_base, n_funcs, n_names, eat_rva, ent_rva, eot_rva = struct.unpack_from("<IIHHIIIIIII", data, eo)
        eat_o = rva_to_off(eat_rva, n_funcs * 4) if n_funcs else 0
        ent_o = rva_to_off(ent_rva, n_names * 4) if n_names else 0
        eot_o = rva_to_off(eot_rva, n_names * 2) if n_names else 0
        eat = [struct.unpack_from("<I", data, eat_o + i * 4)[0] for i in range(n_funcs)]
        ent_names = []
        named = []
        for i in range(n_names):
            srva = struct.unpack_from("<I", data, ent_o + i * 4)[0]
            sym = read_cstr(srva)
            ord_idx = struct.unpack_from("<H", data, eot_o + i * 2)[0]
            if ord_idx >= n_funcs:
                raise ValueError(f"EOT[{i}]={ord_idx} out of EAT bounds ({n_funcs})")
            fn_rva = eat[ord_idx]
            is_fwd = exp_rva <= fn_rva < exp_rva + exp_sz
            sec = section_for_rva(fn_rva) if (fn_rva and not is_fwd) else None
            kind = "FORWARDER" if is_fwd else ("CODE" if (sec and sec["executable"]) else ("DATA" if sec else "UNMAPPED"))
            ent_names.append(sym)
            named.append({
                "ent_index": i,
                "ordinal_index": ord_idx,
                "ordinal": ord_base + ord_idx,
                "name": sym,
                "rva": fn_rva,
                "section": sec["name"] if sec else None,
                "kind": kind,
            })
        export_info = {
            "dll_name": read_cstr(name_rva),
            "ordinal_base": ord_base,
            "number_of_functions": n_funcs,
            "number_of_names": n_names,
            "eat": eat,
            "ent_names": ent_names,
            "named": named,
        }

    return {
        "bytes": len(data),
        "sha256": sha256_bytes(data),
        "machine": machine,
        "timestamp": timestamp,
        "characteristics": chars,
        "magic": magic,
        "entry_rva": entry_rva,
        "image_base": image_base,
        "size_of_image": size_of_image,
        "size_of_headers": size_of_headers,
        "dll_characteristics": dll_chars,
        "data_dirs": data_dirs,
        "sections": sections,
        "imported_dlls": imported_dlls,
        "exports": export_info,
    }


def verify_dll_against_contract(data: bytes, contract: dict, v045_bytes: bytes | None = None, require_fixed_flags: bool = True) -> tuple[bool, list[str], dict]:
    errs: list[str] = []
    pe = parse_pe64(data)
    dll_name = contract["dll_name"]
    require_fixed_flags = require_fixed_flags and bool(contract.get("require_fixed_flags", True))

    if pe["machine"] != 0x8664:
        errs.append(f"machine=0x{pe['machine']:04X} != 0x8664")
    exp_base = int(contract["image_base"], 0) if isinstance(contract["image_base"], str) else int(contract["image_base"])
    if pe["image_base"] != exp_base:
        errs.append(f"image_base=0x{pe['image_base']:X} != 0x{exp_base:X}")

    if require_fixed_flags:
        exp_chars = int(contract.get("expected_characteristics", "0x2023"), 0)
        exp_dchars = int(contract.get("expected_dll_characteristics", "0x0100"), 0)
        if pe["characteristics"] != exp_chars:
            errs.append(f"COFF.Characteristics=0x{pe['characteristics']:04X} != 0x{exp_chars:04X}")
        if (pe["characteristics"] & IMAGE_FILE_RELOCS_STRIPPED) == 0:
            errs.append("IMAGE_FILE_RELOCS_STRIPPED (0x0001) is clear")
        if pe["dll_characteristics"] != exp_dchars:
            errs.append(f"DllCharacteristics=0x{pe['dll_characteristics']:04X} != 0x{exp_dchars:04X}")
        if (pe["dll_characteristics"] & IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE) != 0:
            errs.append("IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE (0x0040) is unexpectedly set")
        if (pe["dll_characteristics"] & IMAGE_DLLCHARACTERISTICS_HIGH_ENTROPY_VA) != 0:
            errs.append("IMAGE_DLLCHARACTERISTICS_HIGH_ENTROPY_VA (0x0020) is unexpectedly set")
        if (pe["dll_characteristics"] & IMAGE_DLLCHARACTERISTICS_NX_COMPAT) == 0:
            errs.append("IMAGE_DLLCHARACTERISTICS_NX_COMPAT (0x0100) is clear")

    sec_names = [s["name"] for s in pe["sections"]]
    exp_sec_cnt = contract.get("expected_section_count")
    exp_secs = contract.get("expected_sections")
    if exp_sec_cnt is not None and len(sec_names) != exp_sec_cnt:
        errs.append(f"section count {len(sec_names)} != {exp_sec_cnt} ({sec_names})")
    if exp_secs is not None and sec_names != exp_secs:
        errs.append(f"sections {sec_names} != {exp_secs}")

    # Strict W^X and pairwise page-rounded non-overlap
    spans = []
    for s in pe["sections"]:
        if s["writable"] and s["executable"]:
            errs.append(f"section {s['name']} violates strict W^X")
        span = max(s["virtual_size"], s["raw_size"])
        if span > 0:
            pg0 = s["virtual_address"] & ~(PAGE_SIZE - 1)
            pg1 = (s["virtual_address"] + span + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1)
            for pname, p0, p1 in spans:
                if pg0 < p1 and p0 < pg1:
                    errs.append(f"sections {pname} and {s['name']} overlap on rounded pages")
            spans.append((s["name"], pg0, pg1))

    # Forbidden cross-imports
    forbidden = {d.upper() for d in contract.get("forbidden_imports", [])}
    for imp_dll in pe["imported_dlls"]:
        if imp_dll.upper() in forbidden:
            errs.append(f"forbidden import detected: {imp_dll}")

    # Exception (dir 3) and BaseReloc (dir 5) directories
    exc_dir = pe["data_dirs"].get(3, (0, 0))
    rel_dir = pe["data_dirs"].get(5, (0, 0))
    if require_fixed_flags:
        if exc_dir != (0, 0):
            errs.append(f"unexpected Exception dir (dir 3)={exc_dir} on mkpe64_dll output")
        if rel_dir != (0, 0):
            errs.append(f"unexpected BaseReloc dir (dir 5)={rel_dir} with RELOCS_STRIPPED")

    # Export table verification
    exp = pe["exports"]
    if not exp:
        errs.append("missing export directory")
    else:
        if exp["dll_name"] != dll_name:
            errs.append(f"export directory name {exp['dll_name']!r} != {dll_name!r}")
        ord_base = contract["ordinal_base"]
        hwm = contract["high_water_mark"]
        exp_nfuncs = hwm - ord_base + 1
        expected_list = contract["exports"]
        if exp["ordinal_base"] != ord_base:
            errs.append(f"ordinal_base={exp['ordinal_base']} != {ord_base}")
        if exp["number_of_functions"] != exp_nfuncs:
            errs.append(f"NumberOfFunctions={exp['number_of_functions']} != {exp_nfuncs}")
        if exp["number_of_names"] != len(expected_list):
            errs.append(f"NumberOfNames={exp['number_of_names']} != {len(expected_list)}")

        ent_bytes = [n.encode("ascii") for n in exp["ent_names"]]
        if ent_bytes != sorted(ent_bytes) or len(set(ent_bytes)) != len(ent_bytes):
            errs.append("ENT is not strictly sorted in unique ascending ASCII order")

        actual_by_name = {e["name"]: e for e in exp["named"]}
        active_indices: set[int] = set()
        for ce in expected_list:
            ae = actual_by_name.get(ce["name"])
            if ae is None:
                errs.append(f"missing export {ce['name']} (@{ce['ordinal']})")
                continue
            if ae["ordinal"] != ce["ordinal"]:
                errs.append(f"ordinal drift for {ce['name']}: got @{ae['ordinal']}, contract @{ce['ordinal']}")
            if ae["kind"] != ce["kind"]:
                errs.append(f"kind drift for {ce['name']}: got {ae['kind']}, contract {ce['kind']}")
            if ae["rva"] == 0:
                errs.append(f"zero RVA for active export {ce['name']} (@{ce['ordinal']})")
            active_indices.add(ce["ordinal"] - ord_base)

        extra = sorted(set(actual_by_name.keys()) - {ce["name"] for ce in expected_list})
        if extra:
            errs.append(f"undeclared exports present: {extra}")

        for idx, rva in enumerate(exp["eat"]):
            if idx not in active_indices and rva != 0:
                errs.append(f"retired/unassigned ordinal @{ord_base + idx} has non-zero EAT RVA 0x{rva:X}")

    byte_diff_vs_v045 = None
    if v045_bytes is not None:
        if len(v045_bytes) != len(data):
            byte_diff_vs_v045 = {"same_length": False, "v045_bytes": len(v045_bytes), "candidate_bytes": len(data)}
        else:
            diffs = [
                {"offset": f"0x{i:X}", "v045": f"0x{v045_bytes[i]:02X}", "candidate": f"0x{data[i]:02X}"}
                for i in range(len(data))
                if v045_bytes[i] != data[i]
            ]
            byte_diff_vs_v045 = {
                "same_length": True,
                "changed_byte_count": len(diffs),
                "diffs": diffs[:32],
            }

    summary = {
        "dll_name": dll_name,
        "bytes": pe["bytes"],
        "sha256": pe["sha256"],
        "baseline_v045_sha256": contract.get("baseline_release_dll_sha256"),
        "image_base": f"0x{pe['image_base']:X}",
        "characteristics": f"0x{pe['characteristics']:04X}",
        "dll_characteristics": f"0x{pe['dll_characteristics']:04X}",
        "sections": sec_names,
        "imported_dlls": pe["imported_dlls"],
        "exception_dir": {"rva": f"0x{exc_dir[0]:X}", "size": exc_dir[1]},
        "basereloc_dir": {"rva": f"0x{rel_dir[0]:X}", "size": rel_dir[1]},
        "ordinal_base": exp.get("ordinal_base"),
        "number_of_functions": exp.get("number_of_functions"),
        "number_of_names": exp.get("number_of_names"),
        "data_exports": sorted(
            [(e["ordinal"], e["name"], f"0x{e['rva']:x}") for e in exp.get("named", []) if e["kind"] == "DATA"]
        ),
        "byte_diff_vs_v045": byte_diff_vs_v045,
        "passed": len(errs) == 0,
        "errors": errs,
    }
    return len(errs) == 0, errs, summary


def run_add_export_suite(mkpe_path: Path, elf_path: Path, bin_path: Path, contract_path: Path) -> tuple[bool, dict]:
    """Verify appending an alphabetically-first export does not renumber any existing ordinal,
    retired ordinal gaps remain zeroed, and invalid contract mutations fail closed."""
    base_contract = json.loads(contract_path.read_text(encoding="utf-8"))
    results: dict = {}
    all_ok = True
    orig_map = {e["name"]: e["ordinal"] for e in base_contract["exports"]}
    new_sym = "AaaSyntheticOrdProbeM45"
    new_ord = base_contract["high_water_mark"] + 1
    first_code = next(e for e in sorted(base_contract["exports"], key=lambda x: x["ordinal"]) if e["kind"] == "CODE")

    with tempfile.TemporaryDirectory(prefix="apex_ord_test_") as td:
        tmp = Path(td)
        aug_elf = tmp / "aug.elf"
        obj_proc = subprocess.run(
            ["objcopy", "--add-symbol", f"{new_sym}=.text:0x10,global,function", str(elf_path), str(aug_elf)],
            capture_output=True,
            text=True,
            check=False,
        )
        if obj_proc.returncode != 0:
            raise RuntimeError(f"objcopy --add-symbol failed: {obj_proc.stderr.strip()}")

        # A. Append alphabetically-first export at high_water_mark + 1
        c_add = copy.deepcopy(base_contract)
        c_add["high_water_mark"] = new_ord
        c_add["exports"].append({"ordinal": new_ord, "name": new_sym, "kind": "CODE"})
        c_add_path = tmp / "add.exports.json"
        out_add = tmp / "add.dll"
        c_add_path.write_text(json.dumps(c_add, indent=2), encoding="utf-8")
        p_add = subprocess.run(
            [sys.executable, "-B", str(mkpe_path), "--contract", str(c_add_path), str(aug_elf), str(bin_path), str(out_add)],
            capture_output=True,
            text=True,
            check=False,
        )
        if p_add.returncode != 0:
            all_ok = False
            results["append_alpha_first"] = {"passed": False, "stderr": p_add.stderr.strip()}
        else:
            add_bytes = out_add.read_bytes()
            ok, errs, _ = verify_dll_against_contract(add_bytes, c_add)
            pe = parse_pe64(add_bytes)
            new_ent = next(e for e in pe["exports"]["named"] if e["name"] == new_sym)
            renumbered = [
                (e["name"], orig_map[e["name"]], e["ordinal"])
                for e in pe["exports"]["named"]
                if e["name"] in orig_map and e["ordinal"] != orig_map[e["name"]]
            ]
            step_ok = ok and new_ent["ent_index"] == 0 and new_ent["ordinal"] == new_ord and len(renumbered) == 0
            if not step_ok:
                all_ok = False
            results["append_alpha_first"] = {
                "passed": step_ok,
                "new_symbol": new_sym,
                "new_ent_index": new_ent["ent_index"],
                "new_ordinal": new_ent["ordinal"],
                "preserved_existing_count": len(orig_map) - len(renumbered),
                "renumbered": renumbered,
                "errors": errs,
            }

        # B. Retire first export ordinal and append new export at high_water_mark + 1
        c_ret = copy.deepcopy(base_contract)
        c_ret["high_water_mark"] = new_ord
        c_ret["retired_ordinals"].append(first_code["ordinal"])
        c_ret["exports"] = [e for e in c_ret["exports"] if e["ordinal"] != first_code["ordinal"]]
        c_ret["exports"].append({"ordinal": new_ord, "name": new_sym, "kind": "CODE"})
        c_ret_path = tmp / "retire.exports.json"
        out_ret = tmp / "retire.dll"
        c_ret_path.write_text(json.dumps(c_ret, indent=2), encoding="utf-8")
        p_ret = subprocess.run(
            [sys.executable, "-B", str(mkpe_path), "--contract", str(c_ret_path), str(aug_elf), str(bin_path), str(out_ret)],
            capture_output=True,
            text=True,
            check=False,
        )
        if p_ret.returncode != 0:
            all_ok = False
            results["retire_gap_zeroed"] = {"passed": False, "stderr": p_ret.stderr.strip()}
        else:
            ret_bytes = out_ret.read_bytes()
            ok, errs, _ = verify_dll_against_contract(ret_bytes, c_ret)
            pe = parse_pe64(ret_bytes)
            gap_idx = first_code["ordinal"] - base_contract["ordinal_base"]
            gap_rva = pe["exports"]["eat"][gap_idx]
            step_ok = ok and gap_rva == 0
            if not step_ok:
                all_ok = False
            results["retire_gap_zeroed"] = {
                "passed": step_ok,
                "retired_ordinal": first_code["ordinal"],
                "retired_symbol": first_code["name"],
                "eat_slot_rva": f"0x{gap_rva:X}",
                "number_of_functions": pe["exports"]["number_of_functions"],
                "number_of_names": pe["exports"]["number_of_names"],
                "errors": errs,
            }

        # Negative tests: duplicate ordinal, recycled retired ordinal, wrong CODE/DATA kind
        neg_cases = []
        c_dup = copy.deepcopy(base_contract)
        c_dup["exports"].append({"ordinal": first_code["ordinal"], "name": new_sym, "kind": "CODE"})
        neg_cases.append(("reject_duplicate_ordinal", c_dup))

        c_rec = copy.deepcopy(base_contract)
        c_rec["retired_ordinals"].append(first_code["ordinal"])
        c_rec["exports"] = [e for e in c_rec["exports"] if e["ordinal"] != first_code["ordinal"]]
        c_rec["exports"].append({"ordinal": first_code["ordinal"], "name": new_sym, "kind": "CODE"})
        neg_cases.append(("reject_recycled_retired_ordinal", c_rec))

        c_kind = copy.deepcopy(base_contract)
        for e in c_kind["exports"]:
            if e["name"] == first_code["name"]:
                e["kind"] = "DATA"
        neg_cases.append(("reject_code_data_kind_mismatch", c_kind))

        for label, mutated in neg_cases:
            cp = tmp / f"{label}.json"
            op = tmp / f"{label}.dll"
            cp.write_text(json.dumps(mutated, indent=2), encoding="utf-8")
            pr = subprocess.run(
                [sys.executable, "-B", str(mkpe_path), "--contract", str(cp), str(aug_elf), str(bin_path), str(op)],
                capture_output=True,
                text=True,
                check=False,
            )
            rejected = pr.returncode != 0 and not op.exists()
            if not rejected:
                all_ok = False
            results[label] = {
                "passed": rejected,
                "returncode": pr.returncode,
                "diagnostic": (pr.stderr or pr.stdout).strip().splitlines()[-1] if (pr.stderr or pr.stdout).strip() else "",
            }

    return all_ok, results


def main() -> int:
    ap = argparse.ArgumentParser()
    src_grp = ap.add_mutually_exclusive_group(required=True)
    src_grp.add_argument("--disk-template", type=Path, help="MBR/FAT32 disk-template.img containing ::/APEX/*.DLL")
    src_grp.add_argument("--dir", type=Path, help="Directory containing built core DLLs")
    ap.add_argument("--contracts-dir", type=Path, default=Path("base/subsys/contracts"))
    ap.add_argument("--v045-ref-dir", type=Path, default=None)
    ap.add_argument("--mkpe64-dll", type=Path, default=Path("tools/mkpe64_dll.py"))
    ap.add_argument("--test-add-export", nargs=3, metavar=("ELF", "BIN", "CONTRACT"), default=None)
    ap.add_argument("--allow-legacy-flags", action="store_true", help="Inspect pre-WO-5 baseline DLLs without failing on 0x2022/0x0160")
    ap.add_argument("--out-json", type=Path, default=None)
    args = ap.parse_args()

    contracts = [json.loads((args.contracts_dir / fn).read_text(encoding="utf-8")) for fn in CONTRACT_FILES]
    dll_names = [c["dll_name"] for c in contracts]

    failures: list[str] = []
    dll_reports: dict[str, dict] = {}
    total_exports = 0

    with tempfile.TemporaryDirectory(prefix="apex_dll_verify_") as td:
        tmp = Path(td)
        if args.disk_template is not None:
            paths = extract_dlls_from_image(args.disk_template, dll_names, tmp)
            source_desc = {"kind": "fat32_disk_template", "path": str(args.disk_template), "sha256": sha256_bytes(args.disk_template.read_bytes())}
        else:
            paths = {name: args.dir / name for name in dll_names}
            source_desc = {"kind": "directory", "path": str(args.dir)}

        for c in contracts:
            name = c["dll_name"]
            data = paths[name].read_bytes()
            ref_bytes = (args.v045_ref_dir / name).read_bytes() if (args.v045_ref_dir and (args.v045_ref_dir / name).exists()) else None
            ok, errs, summary = verify_dll_against_contract(data, c, v045_bytes=ref_bytes, require_fixed_flags=not args.allow_legacy_flags)
            dll_reports[name] = summary
            total_exports += len(c["exports"])
            status = "PASS" if ok else "FAIL"
            print(
                f"[WO5_ABI] {status} {name}: bytes={summary['bytes']} sha256={summary['sha256']} "
                f"base={summary['image_base']} chars={summary['characteristics']} "
                f"dll_chars={summary['dll_characteristics']} secs={summary['sections']} "
                f"exports={summary['number_of_names']}/{summary['number_of_functions']} "
                f"data={len(summary['data_exports'])} imports={len(summary['imported_dlls'])}"
            )
            for e in errs:
                failures.append(f"{name}: {e}")
                print(f"  ERROR: {e}", file=sys.stderr)

    add_export_report = None
    if args.test_add_export is not None:
        elf_p, bin_p, con_p = (Path(x) for x in args.test_add_export)
        ae_ok, add_export_report = run_add_export_suite(args.mkpe64_dll, elf_p, bin_p, con_p)
        print(f"[WO5_ABI] {'PASS' if ae_ok else 'FAIL'} synthetic add-export/retire/negative suite on {con_p.name}")
        for k, v in add_export_report.items():
            print(f"  - {k}: passed={v['passed']}")
            if not v["passed"]:
                failures.append(f"add_export_suite.{k}: {v}")

    report = {
        "schema": "apex-m45-wo5-dll-contract-report-v1",
        "source": source_desc,
        "total_verified_exports": total_exports,
        "dlls": dll_reports,
        "add_export_suite": add_export_report,
        "overall_pass": len(failures) == 0,
        "failures": failures,
    }
    if args.out_json is not None:
        args.out_json.parent.mkdir(parents=True, exist_ok=True)
        args.out_json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    return 0 if not failures else 1


if __name__ == "__main__":
    raise SystemExit(main())
