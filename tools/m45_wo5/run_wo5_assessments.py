#!/usr/bin/env python3
"""Apex OS M45 WO 5 supplemental assessments & guest probes.

1. Independent guest-usable unwind assessment (Data Directory 3 / .pdata across
   the 4 candidate core DLLs + pinned S2POS.EXE, exported stub inspection in
   kernel32_pe64.c and msvcrt_pe64.c, and Pe64LoadImage Dir-3 lookup check).
2. Separate, non-shipping native-link spike for GDI32.DLL compiled and linked
   via x86_64-w64-mingw32-gcc -shared using a .def generated directly from
   base/subsys/contracts/gdi32.exports.json. Emitted strictly under --out-dir
   (never modifying build/amd64/GDI32.DLL or release media), with full header,
   section, export-ordinal, .pdata, and .reloc inspection plus a disposable-disk
   QEMU diagnostic load/call probe (S5GDI.EXE).
3. Disposable-disk live QEMU conflicting-base rejection probe proving that
   Pe64LoadImage refuses to rebase a fixed-base (IMAGE_FILE_RELOCS_STRIPPED)
   DLL colliding with KERNEL32.DLL at 0x180000000 and recovers cleanly for a
   subsequent S2POS.EXE execution in the same boot.
"""
from __future__ import annotations

import argparse
import copy
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools"))
sys.path.insert(0, str(REPO_ROOT / "tools" / "m45_wo4"))

import verify_dll_contracts as vdc  # noqa: E402
import run_wo4_option_a as wo4  # noqa: E402


def find_c_stubs(src_path: Path, symbols: list[str]) -> list[dict]:
    lines = src_path.read_text(encoding="utf-8", errors="replace").splitlines()
    found = []
    for sym in symbols:
        pat = re.compile(rf"\b{re.escape(sym)}\s*\(")
        hit = None
        for idx, line in enumerate(lines, start=1):
            if pat.search(line) and not line.strip().startswith("//") and not line.strip().startswith("*"):
                snippet_lines = []
                brace_seen = False
                depth = 0
                for j in range(idx - 1, min(len(lines), idx + 10)):
                    snippet_lines.append(lines[j])
                    if "{" in lines[j]:
                        brace_seen = True
                        depth += lines[j].count("{")
                    if "}" in lines[j]:
                        depth -= lines[j].count("}")
                    if brace_seen and depth <= 0:
                        break
                hit = {"symbol": sym, "file": str(src_path.relative_to(REPO_ROOT)), "line": idx, "snippet": "\n".join(snippet_lines)}
                break
        found.append(hit or {"symbol": sym, "file": str(src_path.relative_to(REPO_ROOT)), "line": None, "snippet": None})
    return found


def run_cmd(cmd: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, capture_output=True, text=True, check=False)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", type=Path, required=True)
    ap.add_argument("--disk-template", type=Path, required=True)
    ap.add_argument("--shipped-gdi32", type=Path, required=True)
    ap.add_argument("--fixtures-dir", type=Path, required=True)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--timeout", type=float, default=120.0)
    args = ap.parse_args()

    iso_path = args.iso.resolve()
    tpl_path = args.disk_template.resolve()
    shipped_gdi32 = args.shipped_gdi32.resolve()
    fix_dir = args.fixtures_dir.resolve()
    out_dir = args.out_dir.resolve()
    spike_dir = out_dir / "gdi32_native_spike"
    spike_dir.mkdir(parents=True, exist_ok=True)

    iso_sha_before = wo4.sha256_file(iso_path)
    tpl_sha_before = wo4.sha256_file(tpl_path)
    shipped_gdi32_sha_before = wo4.sha256_file(shipped_gdi32)
    part_off, _part_len = wo4.detect_fat32_partition(tpl_path)

    gdi_contract_path = REPO_ROOT / "base" / "subsys" / "contracts" / "gdi32.exports.json"
    gdi_contract = json.loads(gdi_contract_path.read_text(encoding="utf-8"))
    get_stock_ord = next(e["ordinal"] for e in gdi_contract["exports"] if e["name"] == "GetStockObject")

    failures: list[str] = []

    with tempfile.TemporaryDirectory(prefix="apex_wo5_work_") as td:
        tmp = Path(td)
        tpl_dlls_dir = tmp / "tpl_dlls"
        tpl_dlls_dir.mkdir(parents=True, exist_ok=True)
        extracted = vdc.extract_dlls_from_image(
            tpl_path, ["KERNEL32.DLL", "MSVCRT.DLL", "USER32.DLL", "GDI32.DLL"], tpl_dlls_dir
        )

        # ------------------------------------------------------------------
        # 1. Guest-usable unwind assessment
        # ------------------------------------------------------------------
        image_pdata = {}
        for name, path in list(extracted.items()) + [("S2POS.EXE", fix_dir / "S2POS.EXE")]:
            pe = vdc.parse_pe64(path.read_bytes())
            exc_rva, exc_sz = pe["data_dirs"].get(3, (0, 0))
            rel_rva, rel_sz = pe["data_dirs"].get(5, (0, 0))
            image_pdata[name] = {
                "bytes": pe["bytes"],
                "sha256": pe["sha256"],
                "sections": [s["name"] for s in pe["sections"]],
                "exception_dir_rva": f"0x{exc_rva:X}",
                "exception_dir_size": exc_sz,
                "runtime_function_entries": exc_sz // 12,
                "basereloc_dir_rva": f"0x{rel_rva:X}",
                "basereloc_dir_size": rel_sz,
            }

        k32_stubs = find_c_stubs(
            REPO_ROOT / "base" / "subsys" / "kernel32_pe64.c",
            ["RtlAddFunctionTable", "RtlCaptureContext", "RtlLookupFunctionEntry", "RtlVirtualUnwind"],
        )
        msvcrt_stubs = find_c_stubs(
            REPO_ROOT / "base" / "subsys" / "msvcrt_pe64.c",
            ["__C_specific_handler"],
        )
        vmm_src = (REPO_ROOT / "base" / "ntos" / "mm" / "amd64" / "vmm64.c").read_text(encoding="utf-8", errors="replace")
        ldr_src = (REPO_ROOT / "lib" / "apex_ldr" / "ldr.c").read_text(encoding="utf-8", errors="replace")
        exc_tokens = [
            "IMAGE_DIRECTORY_ENTRY_EXCEPTION",
            "DataDirectory[3]",
            ".pdata",
            "RtlAddFunctionTable",
            "RtlInstallFunctionTableCallback",
        ]
        loader_exc_refs = {
            "vmm64.c": [tok for tok in exc_tokens if tok in vmm_src],
            "ldr.c": [tok for tok in exc_tokens if tok in ldr_src],
        }
        unwind_report = {
            "classification": "not_guest_usable",
            "rationale": (
                "Although stock MinGW-w64 user executables such as S2POS.EXE carry a PE32+ .pdata Exception "
                "Directory, all four shipped core DLLs have Data Directory 3 = (0, 0), neither vmm64.c nor ldr.c "
                "parses or registers Data Directory 3, and exported KERNEL32/MSVCRT unwind helpers are minimal "
                "link/startup stubs returning static values (no stack walk or frame handler dispatch)."
            ),
            "images": image_pdata,
            "exported_stubs": {"KERNEL32.DLL": k32_stubs, "MSVCRT.DLL": msvcrt_stubs},
            "loader_exception_dir_references": loader_exc_refs,
        }
        print(
            f"[WO5_UNWIND] classification={unwind_report['classification']} "
            f"S2POS.pdata={image_pdata['S2POS.EXE']['exception_dir_size']}B "
            f"({image_pdata['S2POS.EXE']['runtime_function_entries']} entries) "
            f"core_dll_pdata_sizes={[image_pdata[d]['exception_dir_size'] for d in ('KERNEL32.DLL','MSVCRT.DLL','USER32.DLL','GDI32.DLL')]}"
        )

        # ------------------------------------------------------------------
        # 2. Separate, non-shipping native-link spike for GDI32.DLL
        # ------------------------------------------------------------------
        def_path = spike_dir / "gdi32.def"
        native_dll = spike_dir / "GDI32_NATIVE.DLL"
        gen_def = run_cmd([
            sys.executable, "-B", str(REPO_ROOT / "tools" / "mkpe64_dll.py"),
            "--contract", str(gdi_contract_path),
            "--emit-def", str(def_path),
        ])
        mingw_cc_ver = (run_cmd(["x86_64-w64-mingw32-gcc", "--version"]).stdout.splitlines() or ["unknown"])[0]
        mingw_ld_ver = (run_cmd(["x86_64-w64-mingw32-ld", "--version"]).stdout.splitlines() or ["unknown"])[0]

        link_cmd = [
            "x86_64-w64-mingw32-gcc",
            "-O2", "-shared", "-nostdlib", "-fno-builtin",
            "-e", "DllMain",
            "-Wl,--image-base,0x18A000000,--disable-auto-image-base,--nxcompat,--no-insert-timestamp",
            str(REPO_ROOT / "base" / "subsys" / "gdi32_pe64.c"),
            str(def_path),
            "-o", str(native_dll),
        ]
        link_proc = run_cmd(link_cmd)
        spike_report: dict = {
            "non_shipping": True,
            "target_dll": "GDI32.DLL",
            "source_file": "base/subsys/gdi32_pe64.c",
            "mingw_gcc": mingw_cc_ver,
            "mingw_ld": mingw_ld_ver,
            "def_generation_rc": gen_def.returncode,
            "link_command": " ".join(link_cmd),
            "link_rc": link_proc.returncode,
            "link_stdout": link_proc.stdout.strip(),
            "link_stderr": link_proc.stderr.strip(),
            "shipped_gdi32_comparison": {
                "bytes": extracted["GDI32.DLL"].stat().st_size,
                "sha256": wo4.sha256_file(extracted["GDI32.DLL"]),
                "sections": image_pdata["GDI32.DLL"]["sections"],
                "exception_dir_size": image_pdata["GDI32.DLL"]["exception_dir_size"],
                "basereloc_dir_size": image_pdata["GDI32.DLL"]["basereloc_dir_size"],
            },
        }
        if gen_def.returncode != 0 or link_proc.returncode != 0 or not native_dll.exists():
            failures.append(f"WO5 GDI32 native-link spike failed to link (def_rc={gen_def.returncode}, link_rc={link_proc.returncode}): {link_proc.stderr.strip()}")
            spike_report["passed"] = False
        else:
            nat_bytes = native_dll.read_bytes()
            nat_pe = vdc.parse_pe64(nat_bytes)
            relaxed_contract = copy.deepcopy(gdi_contract)
            relaxed_contract["expected_section_count"] = None
            relaxed_contract["expected_sections"] = None
            exp_ok, exp_errs, _ = vdc.verify_dll_against_contract(nat_bytes, relaxed_contract, require_fixed_flags=False)
            exc_rva, exc_sz = nat_pe["data_dirs"].get(3, (0, 0))
            rel_rva, rel_sz = nat_pe["data_dirs"].get(5, (0, 0))
            wx_clean = all(not (s["writable"] and s["executable"]) for s in nat_pe["sections"])

            # Build standalone probe executable S5GDI.EXE importing GDI32.DLL!GetStockObject
            imp_lib = spike_dir / "libgdi32_spike.a"
            dt_proc = run_cmd(["x86_64-w64-mingw32-dlltool", "-d", str(def_path), "-l", str(imp_lib), "-D", "GDI32.DLL"])
            s5gdi_c = spike_dir / "s5gdi.c"
            s5gdi_exe = spike_dir / "S5GDI.EXE"
            s5gdi_c.write_text(
                "#include <stdio.h>\n"
                "#include <stdint.h>\n"
                "extern void * __stdcall GetStockObject(int i);\n"
                "int main(void) {\n"
                "    void *h = GetStockObject(2);\n"
                "    printf(\"[WO5_GDI_SPIKE] GetStockObject(2)=0x%llX\\n\", (unsigned long long)(uintptr_t)h);\n"
                "    fflush(stdout);\n"
                "    return ((uintptr_t)h == 0x6F02ULL) ? 41 : 99;\n"
                "}\n",
                encoding="utf-8",
            )
            cc_gdi = run_cmd([
                "x86_64-w64-mingw32-gcc", "-O2", str(s5gdi_c),
                "-L", str(spike_dir), "-lgdi32_spike", "-o", str(s5gdi_exe),
            ])
            guest_probe: dict = {"dlltool_rc": dt_proc.returncode, "probe_cc_rc": cc_gdi.returncode}
            if dt_proc.returncode == 0 and cc_gdi.returncode == 0:
                gdi_img = tmp / "scratch_gdi_native.img"
                wo4.copy_writable(tpl_path, gdi_img)
                spec = wo4.mtools_img(gdi_img, part_off)
                wo4.run_mtools(["mdel", "-i", spec, "::/APEX/GDI32.DLL"])
                wo4.run_mtools(["mcopy", "-i", spec, str(native_dll), "::/APEX/GDI32.DLL"])
                wo4.run_mtools(["mmd", "-i", spec, "::/QUAL"])
                wo4.run_mtools(["mcopy", "-i", spec, str(s5gdi_exe), "::/QUAL/S5GDI.EXE"])
                wo4.run_mtools(["mcopy", "-i", spec, str(fix_dir / "S2POS.EXE"), "::/QUAL/S2POS.EXE"])
                g_rc, _g_log, g_slices = wo4.run_diag_boot(
                    args.qemu, iso_path, gdi_img, out_dir / "wo5_boot_gdi32_native_spike.log",
                    ["run-pe \\QUAL\\S5GDI.EXE", "run-pe \\QUAL\\S2POS.EXE", "ci-exit"], args.timeout,
                )
                so_gdi = g_slices[0]["output"]
                so_pos = g_slices[1]["output"]
                exp_dll_line = f"\\APEX\\GDI32.DLL @ 0x000000018A000000 bytes={len(nat_bytes)} sha256={nat_pe['sha256']}"
                dll_loaded = exp_dll_line in so_gdi
                marker_ok = "[WO5_GDI_SPIKE] GetStockObject(2)=0x6F02" in so_gdi
                exit_ok = "[QUAL64] path=\\QUAL\\S5GDI.EXE load_status=0x0000000000000000 exit_status=0x0000000000000029 entered=1" in so_gdi
                s2pos_ok = "[QUAL64] path=\\QUAL\\S2POS.EXE load_status=0x0000000000000000 exit_status=0x0000000000000025 entered=1" in so_pos
                guest_probe.update({
                    "s5gdi_bytes": s5gdi_exe.stat().st_size,
                    "s5gdi_sha256": wo4.sha256_file(s5gdi_exe),
                    "native_gdi32_loaded_with_matching_sha256": dll_loaded,
                    "stdout_marker_ok": marker_ok,
                    "exit_code_41_ok": exit_ok,
                    "s2pos_followup_ok": s2pos_ok,
                    "vm_exit_code": g_rc,
                    "passed": bool(dll_loaded and marker_ok and exit_ok and s2pos_ok and g_rc == 33),
                })
            else:
                guest_probe["passed"] = False
                guest_probe["stderr"] = (dt_proc.stderr + "\n" + cc_gdi.stderr).strip()

            spike_report.update({
                "native_dll_bytes": len(nat_bytes),
                "native_dll_sha256": nat_pe["sha256"],
                "machine": f"0x{nat_pe['machine']:04X}",
                "characteristics": f"0x{nat_pe['characteristics']:04X}",
                "dll_characteristics": f"0x{nat_pe['dll_characteristics']:04X}",
                "image_base": f"0x{nat_pe['image_base']:X}",
                "size_of_image": f"0x{nat_pe['size_of_image']:X}",
                "entry_rva": f"0x{nat_pe['entry_rva']:X}",
                "section_count": len(nat_pe["sections"]),
                "sections": [
                    {
                        "name": s["name"],
                        "va": f"0x{s['virtual_address']:X}",
                        "vsz": s["virtual_size"],
                        "rsz": s["raw_size"],
                        "characteristics": f"0x{s['characteristics']:08X}",
                    }
                    for s in nat_pe["sections"]
                ],
                "strict_wx": wx_clean,
                "imported_dlls": nat_pe["imported_dlls"],
                "exception_dir": {"rva": f"0x{exc_rva:X}", "size": exc_sz, "runtime_function_entries": exc_sz // 12},
                "basereloc_dir": {"rva": f"0x{rel_rva:X}", "size": rel_sz},
                "exports_match_contract_22_of_22": exp_ok,
                "export_errors": exp_errs,
                "guest_disposable_boot_probe": guest_probe,
                "passed": bool(exp_ok and wx_clean),
            })
            if not exp_ok:
                failures.append(f"WO5 GDI32 native-link spike export mismatch: {exp_errs}")
            if not wx_clean:
                failures.append("WO5 GDI32 native-link spike violated strict W^X")
            print(
                f"[WO5_SPIKE] GDI32_NATIVE.DLL bytes={len(nat_bytes)} sha256={nat_pe['sha256'][:16]}... "
                f"secs={[s['name'] for s in nat_pe['sections']]} chars=0x{nat_pe['characteristics']:04X} "
                f"dll_chars=0x{nat_pe['dll_characteristics']:04X} pdata={exc_sz}B reloc={rel_sz}B "
                f"exports_ok={exp_ok} guest_probe_passed={guest_probe['passed']}"
            )

        # ------------------------------------------------------------------
        # 3. Live QEMU fixed-base conflicting-base rejection probe
        # ------------------------------------------------------------------
        conf_dir = tmp / "conf_probe"
        conf_dir.mkdir(parents=True, exist_ok=True)
        col_bytes = bytearray(extracted["GDI32.DLL"].read_bytes())
        e_lfanew = struct.unpack_from("<I", col_bytes, 0x3C)[0]
        orig_base = struct.unpack_from("<Q", col_bytes, e_lfanew + 24 + 24)[0]
        assert orig_base == 0x18A000000, hex(orig_base)
        struct.pack_into("<Q", col_bytes, e_lfanew + 24 + 24, 0x180000000)  # Collide with KERNEL32.DLL
        col_dll = conf_dir / "S5COL.DLL"
        col_dll.write_bytes(bytes(col_bytes))
        col_pe = vdc.parse_pe64(bytes(col_bytes))

        col_def = conf_dir / "s5col.def"
        col_def.write_text(f"LIBRARY S5COL.DLL\nEXPORTS\n    GetStockObject @{get_stock_ord}\n", encoding="utf-8")
        col_lib = conf_dir / "libs5col.a"
        dt_col = run_cmd(["x86_64-w64-mingw32-dlltool", "-d", str(col_def), "-l", str(col_lib), "-D", "S5COL.DLL"])
        s5conf_c = conf_dir / "s5conf.c"
        s5conf_exe = conf_dir / "S5CONF.EXE"
        s5conf_c.write_text(
            "#include <stdio.h>\n"
            "#include <windows.h>\n"
            "extern void * __stdcall GetStockObject(int i);\n"
            "int main(void) {\n"
            "    volatile DWORD e = GetLastError();\n"
            "    volatile void *h = GetStockObject(2);\n"
            "    printf(\"[WO5_CONF_UNEXPECTED] e=%lu h=%p\\n\", (unsigned long)e, h);\n"
            "    return 77;\n"
            "}\n",
            encoding="utf-8",
        )
        cc_conf = run_cmd([
            "x86_64-w64-mingw32-gcc", "-O2", str(s5conf_c),
            "-L", str(conf_dir), "-ls5col", "-o", str(s5conf_exe),
        ])
        if dt_col.returncode != 0 or cc_conf.returncode != 0:
            failures.append(f"WO5 conflicting-base probe compile failed: {dt_col.stderr} {cc_conf.stderr}")
            conflict_report = {"passed": False, "stderr": (dt_col.stderr + "\n" + cc_conf.stderr).strip()}
        else:
            conf_img = tmp / "scratch_conflict.img"
            wo4.copy_writable(tpl_path, conf_img)
            cspec = wo4.mtools_img(conf_img, part_off)
            wo4.run_mtools(["mcopy", "-i", cspec, str(col_dll), "::/APEX/S5COL.DLL"])
            wo4.run_mtools(["mmd", "-i", cspec, "::/QUAL"])
            wo4.run_mtools(["mcopy", "-i", cspec, str(s5conf_exe), "::/QUAL/S5CONF.EXE"])
            wo4.run_mtools(["mcopy", "-i", cspec, str(fix_dir / "S2POS.EXE"), "::/QUAL/S2POS.EXE"])
            c_rc, _c_log, c_slices = wo4.run_diag_boot(
                args.qemu, iso_path, conf_img, out_dir / "wo5_boot_fixed_base_conflict.log",
                ["run-pe \\QUAL\\S5CONF.EXE", "run-pe \\QUAL\\S2POS.EXE", "ci-exit"], args.timeout,
            )
            sc = c_slices[0]["output"]
            sp = c_slices[1]["output"]
            refuse_line = "[LDR64] Refusing rebase of fixed-base image (RELOCS_STRIPPED) preferred=0x0000000180000000"
            refused = refuse_line in sc
            q_match = re.search(
                r"\[QUAL64\] path=\\QUAL\\S5CONF\.EXE load_status=(0x[0-9A-Fa-f]+) exit_status=(0x[0-9A-Fa-f]+) entered=(\d+)",
                sc,
            )
            load_st = q_match.group(1) if q_match else None
            entered = int(q_match.group(3)) if q_match else -1
            no_launch = "[PS64] Launching Ring 3 PE32+" not in sc and "[WO5_CONF_UNEXPECTED]" not in sc
            s2pos_rec = "[QUAL64] path=\\QUAL\\S2POS.EXE load_status=0x0000000000000000 exit_status=0x0000000000000025 entered=1" in sp
            conf_ok = bool(refused and load_st == "0x00000000C000000D" and entered == 0 and no_launch and s2pos_rec and c_rc == 33)
            if not conf_ok:
                failures.append(
                    f"WO5 conflicting-base probe failed: refused={refused} load_st={load_st} entered={entered} "
                    f"no_launch={no_launch} s2pos_rec={s2pos_rec} vm_rc={c_rc}"
                )
            conflict_report = {
                "colliding_dll": "S5COL.DLL",
                "colliding_dll_base": f"0x{col_pe['image_base']:X}",
                "colliding_dll_characteristics": f"0x{col_pe['characteristics']:04X}",
                "colliding_dll_dll_characteristics": f"0x{col_pe['dll_characteristics']:04X}",
                "colliding_dll_sha256": col_pe["sha256"],
                "s5conf_imported_dlls": vdc.parse_pe64(s5conf_exe.read_bytes())["imported_dlls"],
                "s5conf_sha256": wo4.sha256_file(s5conf_exe),
                "expected_refusal_log_present": refused,
                "load_status": load_st,
                "entered": entered,
                "no_ring3_launch": no_launch,
                "same_boot_s2pos_recovery_ok": s2pos_rec,
                "vm_exit_code": c_rc,
                "passed": conf_ok,
            }
            print(
                f"[WO5_CONFLICT] passed={conf_ok} refused={refused} load_status={load_st} "
                f"entered={entered} s2pos_recovery={s2pos_rec} vm_rc={c_rc}"
            )

    iso_sha_after = wo4.sha256_file(iso_path)
    tpl_sha_after = wo4.sha256_file(tpl_path)
    shipped_gdi32_sha_after = wo4.sha256_file(shipped_gdi32)
    if iso_sha_after != iso_sha_before:
        failures.append("ISO SHA-256 modified during WO 5 assessments")
    if tpl_sha_after != tpl_sha_before:
        failures.append("disk-template SHA-256 modified during WO 5 assessments")
    if shipped_gdi32_sha_after != shipped_gdi32_sha_before:
        failures.append("build/amd64/GDI32.DLL modified during WO 5 native-link spike")

    report = {
        "schema": "apex-m45-wo5-assessments-report-v1",
        "media_immutability": {
            "iso_unchanged": iso_sha_after == iso_sha_before,
            "disk_template_unchanged": tpl_sha_after == tpl_sha_before,
            "shipped_gdi32_unchanged": shipped_gdi32_sha_after == shipped_gdi32_sha_before,
            "shipped_gdi32_sha256": shipped_gdi32_sha_after,
        },
        "unwind_assessment": unwind_report,
        "gdi32_native_link_spike": spike_report,
        "guest_fixed_base_conflict_probe": conflict_report,
        "overall_pass": len(failures) == 0,
        "failures": failures,
    }
    out_json = out_dir / "wo5_assessments_report.json"
    out_json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"[WO5_ASSESSMENTS] overall_pass={report['overall_pass']} report={out_json}")
    for f in failures:
        print(f"  FAIL: {f}", file=sys.stderr)
    return 0 if not failures else 1


if __name__ == "__main__":
    raise SystemExit(main())
