#!/usr/bin/env python3
import struct
import sys
from pathlib import Path

IMAGE_BASE = 0x0000000140000000
TEXT_RVA   = 0x1000
IDATA_RVA  = 0x2000
FILE_ALIGN = 0x200
SEC_ALIGN  = 0x1000
IMPORTS = ["SetLastError", "GetLastError", "WriteConsoleA", "ExitProcess"]


def align_up(val: int, align: int) -> int:
    return (val + align - 1) & ~(align - 1)


def build_pe64_with_iat(code_bytes: bytes) -> bytes:
    text_raw = align_up(len(code_bytes), FILE_ALIGN)
    text_vsz = len(code_bytes)
    ibuf = bytearray(0x400)
    iat_off, ilt_off, desc_off, cur = 0x000, 0x040, 0x080, 0x0C0
    dll_name_rva = IDATA_RVA + cur
    b_dll = b"KERNEL32.DLL\x00"
    ibuf[cur : cur + len(b_dll)] = b_dll
    cur = (cur + len(b_dll) + 1) & ~1
    for i, fn in enumerate(IMPORTS):
        hint_rva = IDATA_RVA + cur
        struct.pack_into("<H", ibuf, cur, i)
        b_fn = fn.encode("ascii") + b"\x00"
        ibuf[cur + 2 : cur + 2 + len(b_fn)] = b_fn
        cur = (cur + 2 + len(b_fn) + 1) & ~1
        struct.pack_into("<Q", ibuf, iat_off + i * 8, hint_rva)
        struct.pack_into("<Q", ibuf, ilt_off + i * 8, hint_rva)
    struct.pack_into("<IIIII", ibuf, desc_off, IDATA_RVA + ilt_off, 0, 0, dll_name_rva, IDATA_RVA + iat_off)
    idata_raw = align_up(cur, FILE_ALIGN)
    idata_bytes = bytes(ibuf[:idata_raw])
    headers_size = FILE_ALIGN
    image_size = align_up(IDATA_RVA + cur, SEC_ALIGN)

    dos = bytearray(0x80)
    dos[0:2] = b"MZ"
    struct.pack_into("<I", dos, 0x3C, 0x80)
    coff = struct.pack("<HHIIIHH", 0x8664, 2, 0x69280000, 0, 0, 240, 0x0022)
    opt = bytearray(240)
    struct.pack_into("<HBBIIIIIQIIHHHHHHIIIIHHQQQQII", opt, 0,
                     0x020B, 14, 0, text_raw, idata_raw, 0, TEXT_RVA, TEXT_RVA,
                     IMAGE_BASE, SEC_ALIGN, FILE_ALIGN, 6, 1, 1, 0, 6, 1, 0,
                     image_size, headers_size, 0, 3, 0,
                     0x10000, 0x1000, 0x10000, 0x1000, 0, 16)
    struct.pack_into("<II", opt, 120, IDATA_RVA + desc_off, 40)
    sec_text = struct.pack("<8sIIIIIIHHI", b".text\x00\x00\x00", text_vsz, TEXT_RVA, text_raw, headers_size, 0, 0, 0, 0, 0x60000020)
    sec_idata = struct.pack("<8sIIIIIIHHI", b".idata\x00\x00", cur, IDATA_RVA, idata_raw, headers_size + text_raw, 0, 0, 0, 0, 0xC0000040)
    hdrs = (bytes(dos) + b"PE\x00\x00" + coff + bytes(opt) + sec_text + sec_idata).ljust(headers_size, b"\x00")
    return hdrs + code_bytes.ljust(text_raw, b"\x00") + idata_bytes


def main() -> None:
    pe = build_pe64_with_iat(Path(sys.argv[1]).read_bytes())
    Path(sys.argv[2]).parent.mkdir(parents=True, exist_ok=True)
    Path(sys.argv[2]).write_bytes(pe)
    print(f"[MKPE64_IMP] Built IAT-importing PE32+ executable ({len(pe)} bytes, {len(IMPORTS)} KERNEL32 imports) -> {sys.argv[2]}")


if __name__ == "__main__":
    main()
