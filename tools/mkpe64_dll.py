#!/usr/bin/env python3
"""
Apex OS — PE32+ Core DLL Builder (mkpe64_dll.py)
Wraps a compiled x86_64 ELF (linked at ImageBase + 0x1000) into a fixed-base
PE32+ DLL with strict W^X sections (.text RX, optional .data RW+NX, and
.edata RO) driven by an authoritative JSON export ABI contract.

Fixed-base header contract (no .reloc directory emitted):
  - COFF.Characteristics            = 0x2023 (IMAGE_FILE_RELOCS_STRIPPED |
                                      EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE | DLL)
  - OptionalHeader.DllCharacteristics = 0x0100 (NX_COMPAT only)
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

DEFAULT_IMAGE_BASE = 0x0000000180000000
TEXT_RVA = 0x1000
FILE_ALIGN = 0x200
SEC_ALIGN = 0x1000
SHF_EXECINSTR = 0x4
COFF_CHARS_FIXED_DLL = 0x2023
OPT_DLL_CHARS_NX_ONLY = 0x0100
CONTRACT_SCHEMA = "apex-core-dll-abi-contract-v1"


def align_up(val: int, align: int) -> int:
    return (val + align - 1) & ~(align - 1)


def load_contract(path: Path) -> dict:
    """Load and strictly validate a core DLL export ABI contract JSON file."""
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or data.get("schema") != CONTRACT_SCHEMA:
        raise ValueError(f"{path}: unsupported contract schema {data.get('schema')!r}")

    dll_name = data.get("dll_name")
    if not isinstance(dll_name, str) or not dll_name or not dll_name.isascii():
        raise ValueError(f"{path}: invalid dll_name {dll_name!r}")

    raw_base = data.get("image_base")
    image_base = int(raw_base, 0) if isinstance(raw_base, str) else int(raw_base)
    if image_base <= 0 or (image_base & (SEC_ALIGN - 1)) != 0:
        raise ValueError(f"{path}: image_base must be non-zero page-aligned integer, got {raw_base!r}")

    ord_base = data.get("ordinal_base")
    hwm = data.get("high_water_mark")
    if not isinstance(ord_base, int) or isinstance(ord_base, bool) or ord_base < 1:
        raise ValueError(f"{path}: invalid ordinal_base {ord_base!r}")
    if not isinstance(hwm, int) or isinstance(hwm, bool) or hwm < ord_base:
        raise ValueError(f"{path}: invalid high_water_mark {hwm!r}")
    if hwm - ord_base > 0xFFFF:
        raise ValueError(f"{path}: ordinal span exceeds 16-bit EOT limit")

    raw_retired = data.get("retired_ordinals", [])
    if not isinstance(raw_retired, list):
        raise ValueError(f"{path}: retired_ordinals must be a list")
    retired: set[int] = set()
    for r in raw_retired:
        if not isinstance(r, int) or isinstance(r, bool):
            raise ValueError(f"{path}: retired ordinal must be int, got {r!r}")
        if r < ord_base or r > hwm:
            raise ValueError(f"{path}: retired ordinal {r} outside [{ord_base}, {hwm}]")
        if r in retired:
            raise ValueError(f"{path}: duplicate retired ordinal {r}")
        retired.add(r)

    raw_exports = data.get("exports")
    if not isinstance(raw_exports, list):
        raise ValueError(f"{path}: exports must be a list")
    seen_ords: set[int] = set()
    seen_names: set[str] = set()
    exports: list[dict] = []
    for entry in raw_exports:
        if not isinstance(entry, dict):
            raise ValueError(f"{path}: export entry must be object")
        ordinal = entry.get("ordinal")
        name = entry.get("name")
        kind = entry.get("kind")
        if not isinstance(ordinal, int) or isinstance(ordinal, bool):
            raise ValueError(f"{path}: invalid ordinal {ordinal!r}")
        if ordinal < ord_base or ordinal > hwm:
            raise ValueError(f"{path}: ordinal {ordinal} for {name!r} outside [{ord_base}, {hwm}]")
        if ordinal in retired:
            raise ValueError(f"{path}: ordinal {ordinal} for {name!r} is retired and may never be recycled")
        if ordinal in seen_ords:
            raise ValueError(f"{path}: duplicate ordinal {ordinal}")
        if not isinstance(name, str) or not name or not name.isascii():
            raise ValueError(f"{path}: invalid export name {name!r}")
        if name in seen_names:
            raise ValueError(f"{path}: duplicate export name {name!r}")
        if kind not in ("CODE", "DATA"):
            raise ValueError(f"{path}: invalid export kind {kind!r} for {name!r} (expected CODE or DATA)")
        seen_ords.add(ordinal)
        seen_names.add(name)
        exports.append({"ordinal": ordinal, "name": name, "kind": kind})

    all_used = seen_ords | retired
    if all_used and max(all_used) != hwm:
        raise ValueError(f"{path}: high_water_mark={hwm} does not match max allocated/retired ordinal {max(all_used)}")

    return {
        "dll_name": dll_name,
        "image_base": image_base,
        "ordinal_base": ord_base,
        "high_water_mark": hwm,
        "retired_ordinals": sorted(retired),
        "expected_section_count": data.get("expected_section_count"),
        "expected_sections": data.get("expected_sections"),
        "exports": exports,
    }


def format_module_def(contract: dict) -> str:
    """Render a deterministic Windows/MinGW .def file pinning every ordinal and DATA flag."""
    lines = [
        f"; Auto-generated from core DLL ABI contract for {contract['dll_name']}",
        f"LIBRARY {contract['dll_name']}",
        "EXPORTS",
    ]
    for entry in sorted(contract["exports"], key=lambda e: e["ordinal"]):
        suffix = " DATA" if entry["kind"] == "DATA" else ""
        lines.append(f"    {entry['name']} @{entry['ordinal']}{suffix}")
    return "\n".join(lines) + "\n"


def parse_elf64(
    elf_bytes: bytes,
) -> tuple[dict[str, tuple[int, int, int]], dict[str, tuple[int, int, int, int, int]], list[int]]:
    """Return (symbols {name: (va, shndx, bind)}, sections {name: (type, flags, addr, off, size)}, shdr_flags)."""
    e_shoff = struct.unpack_from("<Q", elf_bytes, 40)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf_bytes, 58)
    shdrs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link = struct.unpack_from("<IIQQQQI", elf_bytes, off)
        shdrs.append((sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link))

    shdr_flags = [s[2] for s in shdrs]
    shstr_off = shdrs[e_shstrndx][4]
    shstr_sz = shdrs[e_shstrndx][5]
    shstrtab = elf_bytes[shstr_off : shstr_off + shstr_sz]

    sections: dict[str, tuple[int, int, int, int, int]] = {}
    syms: dict[str, tuple[int, int, int]] = {}
    for sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link in shdrs:
        end = shstrtab.find(b"\x00", sh_name)
        sec_name = shstrtab[sh_name:end].decode("ascii", errors="ignore")
        sections[sec_name] = (sh_type, sh_flags, sh_addr, sh_offset, sh_size)
        if sh_type == 2:  # SHT_SYMTAB
            _, _, _, _, str_off, str_sz, _ = shdrs[sh_link]
            strtab = elf_bytes[str_off : str_off + str_sz]
            for pos in range(sh_offset, sh_offset + sh_size, 24):
                st_name, st_info, _st_other, st_shndx, st_value, _st_size = struct.unpack_from("<IBBHQQ", elf_bytes, pos)
                if st_name != 0 and st_shndx != 0:
                    st_bind = st_info >> 4
                    send = strtab.find(b"\x00", st_name)
                    name = strtab[st_name:send].decode("ascii", errors="ignore")
                    prev = syms.get(name)
                    # Prefer global/weak (bind 1 or 2) over local (bind 0)
                    if prev is None or (prev[2] == 0 and st_bind in (1, 2)):
                        syms[name] = (st_value, st_shndx, st_bind)
    return syms, sections, shdr_flags


def build_pe64_dll_from_entries(
    dll_name: str,
    elf_bytes: bytes,
    code_bytes: bytes,
    export_entries: list[dict],
    ordinal_base: int,
    high_water_mark: int,
    image_base: int = DEFAULT_IMAGE_BASE,
    expected_section_count: int | None = None,
    expected_sections: list[str] | None = None,
    enforce_kinds: bool = True,
) -> bytes:
    syms, sections, shdr_flags = parse_elf64(elf_bytes)
    entry_info = syms.get("DllMain")
    if entry_info is None:
        raise RuntimeError("DllMain symbol not found in ELF")
    entry_va, entry_shndx, _ = entry_info
    if entry_shndx >= len(shdr_flags) or (shdr_flags[entry_shndx] & SHF_EXECINSTR) == 0:
        raise RuntimeError("DllMain symbol is not in an executable ELF section")
    entry_rva = entry_va - image_base

    num_funcs = (high_water_mark - ordinal_base + 1) if (export_entries or high_water_mark >= ordinal_base) else 0
    eat_rvas = [0] * num_funcs
    named_exports: list[tuple[str, int]] = []
    seen_indices: set[int] = set()

    for entry in export_entries:
        name = entry["name"]
        ordinal = entry["ordinal"]
        kind = entry.get("kind")
        sym_info = syms.get(name)
        if sym_info is None:
            raise RuntimeError(f"Export symbol '{name}' not found in ELF")
        sym_va, sym_shndx, _ = sym_info
        if enforce_kinds:
            if sym_shndx >= len(shdr_flags):
                raise RuntimeError(f"Export symbol '{name}' has special/invalid section index {sym_shndx}")
            is_exec = (shdr_flags[sym_shndx] & SHF_EXECINSTR) != 0
            if kind == "CODE" and not is_exec:
                raise RuntimeError(f"Export '{name}' declared CODE in contract but resides in non-executable section")
            if kind == "DATA" and is_exec:
                raise RuntimeError(f"Export '{name}' declared DATA in contract but resides in executable section")
        ord_idx = ordinal - ordinal_base
        if ord_idx < 0 or ord_idx >= num_funcs or ord_idx in seen_indices:
            raise RuntimeError(f"Invalid or duplicate ordinal {ordinal} for '{name}'")
        fn_rva = sym_va - image_base
        if fn_rva <= 0 or fn_rva > 0xFFFFFFFF:
            raise RuntimeError(f"Export '{name}' RVA 0x{fn_rva:X} out of 32-bit PE range")
        seen_indices.add(ord_idx)
        eat_rvas[ord_idx] = fn_rva
        named_exports.append((name, ord_idx))

    # PE Export Name Table (ENT) must remain strictly sorted in ascending ASCII order
    named_exports.sort(key=lambda item: item[0].encode("ascii"))

    # Extract .text (and optional page-aligned .data / .bss)
    has_data = False
    data_rva = 0
    data_vsz = 0
    data_raw = 0
    data_bytes = b""

    if ".text" in sections and (".data" in sections or ".bss" in sections):
        _, _, t_addr, t_off, t_sz = sections[".text"]
        text_bytes = elf_bytes[t_off : t_off + t_sz]
        text_vsz = len(text_bytes)
        text_raw = align_up(text_vsz, FILE_ALIGN)

        d_start = None
        d_end = 0
        if ".data" in sections and sections[".data"][4] > 0:
            _, _, d_addr, d_off, d_sz = sections[".data"]
            d_start = d_addr
            d_end = max(d_end, d_addr + d_sz)
        if ".bss" in sections and sections[".bss"][4] > 0:
            _, _, b_addr, _, b_sz = sections[".bss"]
            if d_start is None:
                d_start = b_addr
            d_end = max(d_end, b_addr + b_sz)

        if d_start is not None and d_end > d_start:
            has_data = True
            data_rva = d_start - image_base
            assert (data_rva & (SEC_ALIGN - 1)) == 0, f".data RVA 0x{data_rva:x} not page-aligned"
            assert data_rva >= align_up(TEXT_RVA + text_vsz, SEC_ALIGN), ".data overlaps .text page"
            data_vsz = d_end - d_start
            if ".data" in sections and sections[".data"][4] > 0:
                _, _, d_addr, d_off, d_sz = sections[".data"]
                raw_buf = elf_bytes[d_off : d_off + d_sz]
                data_raw = align_up(len(raw_buf), FILE_ALIGN)
                data_bytes = raw_buf.ljust(data_raw, b"\x00")
            else:
                data_raw = FILE_ALIGN
                data_bytes = b"\x00" * FILE_ALIGN
            edata_rva = align_up(data_rva + data_vsz, SEC_ALIGN)
        else:
            edata_rva = align_up(TEXT_RVA + text_vsz, SEC_ALIGN)
    else:
        text_bytes = code_bytes
        text_vsz = len(text_bytes)
        text_raw = align_up(text_vsz, FILE_ALIGN)
        edata_rva = align_up(TEXT_RVA + text_vsz, SEC_ALIGN)

    sec_names = [".text", ".data", ".edata"] if has_data else [".text", ".edata"]
    if expected_section_count is not None and len(sec_names) != expected_section_count:
        raise RuntimeError(f"{dll_name}: expected {expected_section_count} sections, got {len(sec_names)} ({sec_names})")
    if expected_sections is not None and sec_names != expected_sections:
        raise RuntimeError(f"{dll_name}: expected sections {expected_sections}, got {sec_names}")

    # Build .edata section with exact fixed-ordinal EAT slots (retired slots stay 0)
    num_names = len(named_exports)
    eat_off = 0x28
    ent_off = eat_off + num_funcs * 4
    eot_off = ent_off + num_names * 4
    str_off = (eot_off + num_names * 2 + 3) & ~3

    b_dll = dll_name.encode("ascii") + b"\x00"
    b_names = [fn_name.encode("ascii") + b"\x00" for fn_name, _ in named_exports]
    total_edata = str_off + len(b_dll) + sum(len(b) for b in b_names)
    edata_raw = align_up(total_edata, FILE_ALIGN)

    ebuf = bytearray(edata_raw)
    for idx, fn_rva in enumerate(eat_rvas):
        struct.pack_into("<I", ebuf, eat_off + idx * 4, fn_rva)

    cur = str_off
    dll_name_rva = edata_rva + cur
    ebuf[cur : cur + len(b_dll)] = b_dll
    cur += len(b_dll)

    for i, ((_fn_name, ord_idx), b_fn) in enumerate(zip(named_exports, b_names)):
        struct.pack_into("<I", ebuf, ent_off + i * 4, edata_rva + cur)
        struct.pack_into("<H", ebuf, eot_off + i * 2, ord_idx)
        ebuf[cur : cur + len(b_fn)] = b_fn
        cur += len(b_fn)

    assert cur == total_edata
    struct.pack_into(
        "<IIHHIIIIIII",
        ebuf,
        0,
        0,
        0,
        6,
        1,
        dll_name_rva,
        ordinal_base,
        num_funcs,
        num_names,
        edata_rva + eat_off,
        edata_rva + ent_off,
        edata_rva + eot_off,
    )
    edata_bytes = bytes(ebuf)

    headers_size = FILE_ALIGN
    image_size = align_up(edata_rva + cur, SEC_ALIGN)
    num_secs = len(sec_names)

    dos = bytearray(0x80)
    dos[0:2] = b"MZ"
    struct.pack_into("<I", dos, 0x3C, 0x80)

    pe_sig = b"PE\x00\x00"
    coff = struct.pack("<HHIIIHH", 0x8664, num_secs, 0x69280000, 0, 0, 240, COFF_CHARS_FIXED_DLL)

    opt = bytearray(240)
    struct.pack_into(
        "<HBBIIIIIQIIHHHHHHIIIIHHQQQQII",
        opt,
        0,
        0x020B,
        14,
        0,
        text_raw,
        edata_raw + data_raw,
        0,
        entry_rva,
        TEXT_RVA,
        image_base,
        SEC_ALIGN,
        FILE_ALIGN,
        6,
        1,
        1,
        0,
        6,
        1,
        0,
        image_size,
        headers_size,
        0,
        3,
        OPT_DLL_CHARS_NX_ONLY,
        0x10000,
        0x1000,
        0x10000,
        0x1000,
        0,
        16,
    )
    struct.pack_into("<II", opt, 112, edata_rva, cur)

    file_off = headers_size
    sec_text = struct.pack("<8sIIIIIIHHI", b".text\x00\x00\x00", text_vsz, TEXT_RVA, text_raw, file_off, 0, 0, 0, 0, 0x60000020)
    file_off += text_raw
    sec_hdrs = sec_text
    if has_data:
        sec_data = struct.pack("<8sIIIIIIHHI", b".data\x00\x00\x00", data_vsz, data_rva, data_raw, file_off, 0, 0, 0, 0, 0xC0000040)
        file_off += data_raw
        sec_hdrs += sec_data
    sec_edata = struct.pack("<8sIIIIIIHHI", b".edata\x00\x00", cur, edata_rva, edata_raw, file_off, 0, 0, 0, 0, 0x40000040)
    sec_hdrs += sec_edata

    hdrs = (bytes(dos) + pe_sig + coff + bytes(opt) + sec_hdrs).ljust(headers_size, b"\x00")
    return hdrs + text_bytes.ljust(text_raw, b"\x00") + data_bytes + edata_bytes


def build_pe64_dll(
    dll_name: str,
    elf_bytes: bytes,
    code_bytes: bytes,
    export_names: list[str],
    image_base: int = DEFAULT_IMAGE_BASE,
) -> bytes:
    """Legacy wrapper accepting a bare list of export names (assigns ordinals 1..N sorted)."""
    entries = [{"ordinal": i + 1, "name": n} for i, n in enumerate(sorted(export_names))]
    return build_pe64_dll_from_entries(
        dll_name=dll_name,
        elf_bytes=elf_bytes,
        code_bytes=code_bytes,
        export_entries=entries,
        ordinal_base=1,
        high_water_mark=max(1, len(entries)),
        image_base=image_base,
        enforce_kinds=False,
    )


def usage() -> None:
    print(
        "Usage:\n"
        "  mkpe64_dll.py --contract <contract.json> [--emit-def <out.def>] <in.elf> <in.bin> <out.dll>\n"
        "  mkpe64_dll.py --contract <contract.json> --emit-def <out.def>\n"
        "  mkpe64_dll.py [--image-base <hex>] <dll_name> <in.elf> <in.bin> <out.dll> <exp1> [exp2 ...]",
        file=sys.stderr,
    )


def main() -> None:
    args = sys.argv[1:]
    contract_path: Path | None = None
    emit_def_path: Path | None = None
    image_base = DEFAULT_IMAGE_BASE

    while args and args[0].startswith("--"):
        opt = args[0]
        if len(args) < 2:
            usage()
            sys.exit(1)
        if opt == "--contract":
            contract_path = Path(args[1])
        elif opt == "--emit-def":
            emit_def_path = Path(args[1])
        elif opt == "--image-base":
            image_base = int(args[1], 0)
        else:
            usage()
            sys.exit(1)
        args = args[2:]

    if contract_path is not None:
        contract = load_contract(contract_path)
        if emit_def_path is not None:
            emit_def_path.parent.mkdir(parents=True, exist_ok=True)
            emit_def_path.write_text(format_module_def(contract), encoding="utf-8")
            print(f"[MKPE64_DLL] Wrote .def ({len(contract['exports'])} exports) -> {emit_def_path}")
            if not args:
                return
        if len(args) != 3:
            usage()
            sys.exit(1)
        in_elf, in_bin, out_dll = Path(args[0]), Path(args[1]), Path(args[2])
        pe = build_pe64_dll_from_entries(
            dll_name=contract["dll_name"],
            elf_bytes=in_elf.read_bytes(),
            code_bytes=in_bin.read_bytes(),
            export_entries=contract["exports"],
            ordinal_base=contract["ordinal_base"],
            high_water_mark=contract["high_water_mark"],
            image_base=contract["image_base"],
            expected_section_count=contract["expected_section_count"],
            expected_sections=contract["expected_sections"],
            enforce_kinds=True,
        )
        out_dll.parent.mkdir(parents=True, exist_ok=True)
        out_dll.write_bytes(pe)
        print(
            f"[MKPE64_DLL] Built fixed-base PE32+ {contract['dll_name']} "
            f"({len(pe)} bytes, {len(contract['exports'])} exports, hwm={contract['high_water_mark']}, "
            f"retired={len(contract['retired_ordinals'])}, base=0x{contract['image_base']:X}, "
            f"chars=0x{COFF_CHARS_FIXED_DLL:04X}, dll_chars=0x{OPT_DLL_CHARS_NX_ONLY:04X}) -> {out_dll}"
        )
        return

    if emit_def_path is not None or len(args) < 5:
        usage()
        sys.exit(1)
    dll_name = args[0]
    pe = build_pe64_dll(dll_name, Path(args[1]).read_bytes(), Path(args[2]).read_bytes(), args[4:], image_base=image_base)
    Path(args[3]).parent.mkdir(parents=True, exist_ok=True)
    Path(args[3]).write_bytes(pe)
    print(f"[MKPE64_DLL] Built fixed-base PE32+ {dll_name} ({len(pe)} bytes, {len(args)-4} exports, base=0x{image_base:X}) -> {args[3]}")


if __name__ == "__main__":
    main()
