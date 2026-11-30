#!/usr/bin/env python3
import struct
import sys
from pathlib import Path

IMAGE_BASE = 0x0000000180000000
TEXT_RVA   = 0x1000
FILE_ALIGN = 0x200
SEC_ALIGN  = 0x1000


def align_up(val: int, align: int) -> int:
    return (val + align - 1) & ~(align - 1)


def parse_elf64_symbols(elf_bytes: bytes) -> dict[str, int]:
    e_shoff = struct.unpack_from("<Q", elf_bytes, 40)[0]
    e_shentsize, e_shnum = struct.unpack_from("<HH", elf_bytes, 58)
    shdrs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link = struct.unpack_from("<IIQQQQI", elf_bytes, off)
        shdrs.append((sh_type, sh_offset, sh_size, sh_link))
    syms = {}
    for sh_type, sh_offset, sh_size, sh_link in shdrs:
        if sh_type == 2:
            _, str_off, str_sz, _ = shdrs[sh_link]
            strtab = elf_bytes[str_off : str_off + str_sz]
            for pos in range(sh_offset, sh_offset + sh_size, 24):
                st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from("<IBBHQQ", elf_bytes, pos)
                if st_name != 0 and st_shndx != 0:
                    end = strtab.find(b"\x00", st_name)
                    name = strtab[st_name:end].decode("ascii", errors="ignore")
                    syms[name] = st_value
    return syms


def build_pe64_dll(dll_name: str, elf_bytes: bytes, code_bytes: bytes, export_names: list[str]) -> bytes:
    syms = parse_elf64_symbols(elf_bytes)
    entry_rva = syms["DllMain"] - IMAGE_BASE
    export_rvas = [(name, syms[name] - IMAGE_BASE) for name in sorted(export_names)]

    text_raw = align_up(len(code_bytes), FILE_ALIGN)
    text_vsz = len(code_bytes)
    edata_rva = align_up(TEXT_RVA + text_vsz, SEC_ALIGN)

    num = len(export_rvas)
    eat_off = 0x28
    ent_off = eat_off + num * 4
    eot_off = ent_off + num * 4
    str_off = (eot_off + num * 2 + 3) & ~3

    ebuf = bytearray(0x1000)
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

    struct.pack_into("<IIHHIIIIIII", ebuf, 0, 0, 0, 6, 1, dll_name_rva, 1, num, num,
                     edata_rva + eat_off, edata_rva + ent_off, edata_rva + eot_off)
    edata_raw = align_up(cur, FILE_ALIGN)
    edata_bytes = bytes(ebuf[:edata_raw])

    headers_size = FILE_ALIGN
    image_size = align_up(edata_rva + cur, SEC_ALIGN)

    dos = bytearray(0x80)
    dos[0:2] = b"MZ"
    struct.pack_into("<I", dos, 0x3C, 0x80)
    coff = struct.pack("<HHIIIHH", 0x8664, 2, 0x69280000, 0, 0, 240, 0x2022)
    opt = bytearray(240)
    struct.pack_into("<HBBIIIIIQIIHHHHHHIIIIHHQQQQII", opt, 0,
                     0x020B, 14, 0, text_raw, edata_raw, 0, entry_rva, TEXT_RVA,
                     IMAGE_BASE, SEC_ALIGN, FILE_ALIGN, 6, 1, 1, 0, 6, 1, 0,
                     image_size, headers_size, 0, 3, 0x0160,
                     0x10000, 0x1000, 0x10000, 0x1000, 0, 16)
    struct.pack_into("<II", opt, 112, edata_rva, cur)
    sec_text = struct.pack("<8sIIIIIIHHI", b".text\x00\x00\x00", text_vsz, TEXT_RVA, text_raw, headers_size, 0, 0, 0, 0, 0xE0000020)
    sec_edata = struct.pack("<8sIIIIIIHHI", b".edata\x00\x00", cur, edata_rva, edata_raw, headers_size + text_raw, 0, 0, 0, 0, 0x40000040)
    hdrs = (bytes(dos) + b"PE\x00\x00" + coff + bytes(opt) + sec_text + sec_edata).ljust(headers_size, b"\x00")
    return hdrs + code_bytes.ljust(text_raw, b"\x00") + edata_bytes


def main() -> None:
    dll_name = sys.argv[1]
    pe = build_pe64_dll(dll_name, Path(sys.argv[2]).read_bytes(), Path(sys.argv[3]).read_bytes(), sys.argv[5:])
    Path(sys.argv[4]).parent.mkdir(parents=True, exist_ok=True)
    Path(sys.argv[4]).write_bytes(pe)
    print(f"[MKPE64_DLL] Built real PE32+ {dll_name} ({len(pe)} bytes, {len(sys.argv)-5} exports) -> {sys.argv[4]}")


if __name__ == "__main__":
    main()
