#!/usr/bin/env python3
"""
Auberon-OS — PE32+ Core DLL Builder (mkpe64_dll.py)
Wraps a compiled x86_64 ELF (linked at ImageBase + 0x1000) into a
spec-compliant PE32+ DLL with strict W^X sections (.text RX, optional
.data RW+NX, and .edata RO) and an Export Directory extracted from ELF64.
"""
import struct
import sys
from pathlib import Path

DEFAULT_IMAGE_BASE = 0x0000000180000000
TEXT_RVA   = 0x1000
FILE_ALIGN = 0x200
SEC_ALIGN  = 0x1000


def align_up(val: int, align: int) -> int:
    return (val + align - 1) & ~(align - 1)


def parse_elf64(elf_bytes: bytes) -> tuple[dict[str, int], dict[str, tuple[int, int, int, int]]]:
    """Return (symbols {name: va}, sections {name: (sh_type, sh_addr, sh_offset, sh_size)})."""
    e_shoff = struct.unpack_from("<Q", elf_bytes, 40)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf_bytes, 58)
    shdrs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link = struct.unpack_from("<IIQQQQI", elf_bytes, off)
        shdrs.append((sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link))

    shstr_off = shdrs[e_shstrndx][4]
    shstr_sz  = shdrs[e_shstrndx][5]
    shstrtab  = elf_bytes[shstr_off : shstr_off + shstr_sz]

    sections = {}
    syms = {}
    for sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link in shdrs:
        end = shstrtab.find(b"\x00", sh_name)
        sec_name = shstrtab[sh_name:end].decode("ascii", errors="ignore")
        sections[sec_name] = (sh_type, sh_addr, sh_offset, sh_size)
        if sh_type == 2:  # SHT_SYMTAB
            _, _, _, _, str_off, str_sz, _ = shdrs[sh_link]
            strtab = elf_bytes[str_off : str_off + str_sz]
            for pos in range(sh_offset, sh_offset + sh_size, 24):
                st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from("<IBBHQQ", elf_bytes, pos)
                if st_name != 0 and st_shndx != 0:
                    send = strtab.find(b"\x00", st_name)
                    name = strtab[st_name:send].decode("ascii", errors="ignore")
                    syms[name] = st_value
    return syms, sections


def build_pe64_dll(dll_name: str, elf_bytes: bytes, code_bytes: bytes,
                   export_names: list[str], image_base: int = DEFAULT_IMAGE_BASE) -> bytes:
    syms, sections = parse_elf64(elf_bytes)
    entry_va = syms.get("DllMain")
    if entry_va is None:
        raise RuntimeError("DllMain symbol not found in ELF")
    entry_rva = entry_va - image_base

    export_rvas = []
    for name in sorted(export_names):
        if name not in syms:
            raise RuntimeError(f"Export symbol '{name}' not found in ELF")
        export_rvas.append((name, syms[name] - image_base))

    # Extract .text (and optional page-aligned .data / .bss)
    has_data = False
    data_rva = 0
    data_vsz = 0
    data_raw = 0
    data_bytes = b""

    if ".text" in sections and (".data" in sections or ".bss" in sections):
        _, t_addr, t_off, t_sz = sections[".text"]
        text_bytes = elf_bytes[t_off : t_off + t_sz]
        text_vsz = len(text_bytes)
        text_raw = align_up(text_vsz, FILE_ALIGN)

        d_start = None
        d_end = 0
        raw_end = 0
        if ".data" in sections and sections[".data"][3] > 0:
            _, d_addr, d_off, d_sz = sections[".data"]
            d_start = d_addr
            d_end = max(d_end, d_addr + d_sz)
            raw_end = d_addr + d_sz
        if ".bss" in sections and sections[".bss"][3] > 0:
            _, b_addr, _, b_sz = sections[".bss"]
            if d_start is None:
                d_start = b_addr
            d_end = max(d_end, b_addr + b_sz)

        if d_start is not None and d_end > d_start:
            has_data = True
            data_rva = d_start - image_base
            assert (data_rva & (SEC_ALIGN - 1)) == 0, f".data RVA 0x{data_rva:x} not page-aligned"
            assert data_rva >= align_up(TEXT_RVA + text_vsz, SEC_ALIGN), ".data overlaps .text page"
            data_vsz = d_end - d_start
            if ".data" in sections and sections[".data"][3] > 0:
                _, d_addr, d_off, d_sz = sections[".data"]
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

    # Build .edata section
    num = len(export_rvas)
    eat_off = 0x28
    ent_off = eat_off + num * 4
    eot_off = ent_off + num * 4
    str_off = (eot_off + num * 2 + 3) & ~3

    ebuf = bytearray(0x4000)
    cur = str_off
    dll_name_rva = edata_rva + cur
    b_dll = dll_name.encode("ascii") + b"\x00"
    ebuf[cur : cur + len(b_dll)] = b_dll
    cur += len(b_dll)

    for i, (fn_name, fn_rva) in enumerate(export_rvas):
        struct.pack_into("<I", ebuf, eat_off + i * 4, fn_rva)
        struct.pack_into("<I", ebuf, ent_off + i * 4, edata_rva + cur)
        struct.pack_into("<H", ebuf, eot_off + i * 2, i)
        b_fn = fn_name.encode("ascii") + b"\x00"
        ebuf[cur : cur + len(b_fn)] = b_fn
        cur += len(b_fn)

    struct.pack_into(
        "<IIHHIIIIIII",
        ebuf, 0,
        0, 0, 6, 1,
        dll_name_rva, 1,
        num, num,
        edata_rva + eat_off,
        edata_rva + ent_off,
        edata_rva + eot_off,
    )
    edata_raw = align_up(cur, FILE_ALIGN)
    edata_bytes = bytes(ebuf[:edata_raw])

    headers_size = FILE_ALIGN
    image_size = align_up(edata_rva + cur, SEC_ALIGN)
    num_secs = 3 if has_data else 2

    dos = bytearray(0x80)
    dos[0:2] = b"MZ"
    struct.pack_into("<I", dos, 0x3C, 0x80)

    pe_sig = b"PE\x00\x00"
    coff = struct.pack("<HHIIIHH", 0x8664, num_secs, 0x69280000, 0, 0, 240, 0x2022)

    opt = bytearray(240)
    struct.pack_into(
        "<HBBIIIIIQIIHHHHHHIIIIHHQQQQII",
        opt, 0,
        0x020B, 14, 0,
        text_raw, edata_raw + data_raw, 0,
        entry_rva, TEXT_RVA,
        image_base,
        SEC_ALIGN, FILE_ALIGN,
        6, 1, 1, 0, 6, 1, 0,
        image_size, headers_size, 0,
        3, 0x0160,
        0x10000, 0x1000, 0x10000, 0x1000,
        0, 16,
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


def main() -> None:
    args = sys.argv[1:]
    image_base = DEFAULT_IMAGE_BASE
    if len(args) >= 2 and args[0] == "--image-base":
        image_base = int(args[1], 0)
        args = args[2:]
    if len(args) < 5:
        print("Usage: mkpe64_dll.py [--image-base <hex>] <dll_name> <in.elf> <in.bin> <out.dll> <exp1> [exp2 ...]", file=sys.stderr)
        sys.exit(1)
    dll_name = args[0]
    pe = build_pe64_dll(dll_name, Path(args[1]).read_bytes(), Path(args[2]).read_bytes(), args[4:], image_base=image_base)
    Path(args[3]).parent.mkdir(parents=True, exist_ok=True)
    Path(args[3]).write_bytes(pe)
    print(f"[MKPE64_DLL] Built real PE32+ {dll_name} ({len(pe)} bytes, {len(args)-4} exports, base=0x{image_base:X}) -> {args[3]}")


if __name__ == "__main__":
    main()
