#!/usr/bin/env python3
"""
Wraps a flat 64-bit x86-64 binary linked at 0x0000000140001000 into a
spec-compliant PE32+ (Magic 0x020B, Machine 0x8664, IMAGE_SUBSYSTEM_NATIVE)
executable with valid PE checksum and emits a C header for Phase-6 boot.
"""

import struct
import sys
from pathlib import Path


def align_up(val: int, align: int) -> int:
    return (val + align - 1) & ~(align - 1)


def compute_pe_checksum(data: bytes, checksum_offset: int) -> int:
    total = 0
    length = len(data)
    for i in range(0, length - 1, 2):
        if i == checksum_offset or i == checksum_offset + 2:
            continue
        word = data[i] | (data[i + 1] << 8)
        total += word
        total = (total & 0xFFFF) + (total >> 16)
    if length & 1:
        total += data[-1]
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return total + length


def build_pe64(code_bytes: bytes) -> bytes:
    file_align = 0x200
    sec_align = 0x1000
    image_base = 0x0000000140000000
    text_rva = 0x1000
    headers_size = file_align

    raw_size = align_up(len(code_bytes), file_align)
    virt_size = len(code_bytes)
    image_size = align_up(text_rva + virt_size, sec_align)

    dos_header = bytearray(0x80)
    struct.pack_into("<H", dos_header, 0x00, 0x5A4D)
    struct.pack_into("<I", dos_header, 0x3C, 0x80)

    pe_sig = b"PE\x00\x00"
    opt_hdr_size = 240  # PE32+ Optional Header (112 fixed + 128 DataDirectories)
    coff_hdr = struct.pack(
        "<HHIIIHH",
        0x8664,        # Machine = AMD64
        1,             # NumberOfSections
        0x69280000,
        0, 0,
        opt_hdr_size,
        0x0022,        # EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE
    )

    opt_hdr = struct.pack(
        "<HBBIIIIIQIIHHHHHHIIIIHHQQQQII",
        0x020B,        # Magic = PE32+
        1, 0,
        raw_size, 0, 0,
        text_rva,      # AddressOfEntryPoint
        text_rva,      # BaseOfCode
        image_base,    # 64-bit ImageBase
        sec_align,
        file_align,
        5, 2,          # OS Version 5.2 (Server 2003 x64)
        1, 0,
        5, 2,
        0,
        image_size,
        headers_size,
        0,             # CheckSum
        1,             # IMAGE_SUBSYSTEM_NATIVE
        0,
        0x10000, 0x4000,
        0x10000, 0x1000,
        0, 16,
    ) + (b"\x00" * (16 * 8))

    sec_hdr = struct.pack(
        "<8sIIIIIIHHI",
        b".text\x00\x00\x00",
        virt_size,
        text_rva,
        raw_size,
        headers_size,
        0, 0, 0, 0,
        0xE0000020,
    )

    header_blob = bytearray(dos_header + pe_sig + coff_hdr + opt_hdr + sec_hdr)
    assert len(header_blob) <= headers_size
    header_blob.extend(b"\x00" * (headers_size - len(header_blob)))

    padded_code = code_bytes + (b"\x00" * (raw_size - len(code_bytes)))
    pe_image = bytearray(header_blob + padded_code)

    checksum_offset = 0x80 + 4 + 20 + 64
    checksum = compute_pe_checksum(pe_image, checksum_offset)
    struct.pack_into("<I", pe_image, checksum_offset, checksum)
    return bytes(pe_image)


def main() -> None:
    if len(sys.argv) != 4:
        print("Usage: mkpe64.py <input.bin> <output.exe> <output.h>", file=sys.stderr)
        sys.exit(1)
    pe_bytes = build_pe64(Path(sys.argv[1]).read_bytes())
    Path(sys.argv[2]).parent.mkdir(parents=True, exist_ok=True)
    Path(sys.argv[2]).write_bytes(pe_bytes)

    out_hdr = Path(sys.argv[3])
    out_hdr.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "#ifndef APEX_NATIVE_PE64_IMAGE_H",
        "#define APEX_NATIVE_PE64_IMAGE_H",
        "#include <stdint.h>",
        f"static const uint8_t g_NativePe64Image[{len(pe_bytes)}] = {{",
    ]
    for i in range(0, len(pe_bytes), 12):
        chunk = ", ".join(f"0x{b:02X}" for b in pe_bytes[i:i + 12])
        lines.append(f"    {chunk},")
    lines.append("};")
    lines.append("#endif /* APEX_NATIVE_PE64_IMAGE_H */")
    out_hdr.write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
