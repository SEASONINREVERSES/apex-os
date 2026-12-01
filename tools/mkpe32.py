#!/usr/bin/env python3
"""
Wraps a flat 32-bit x86 binary linked at 0x00401000 into a spec-compliant
PE32/COFF executable (IMAGE_SUBSYSTEM_NATIVE) with valid PE checksum,
and emits a C header embedding the PE image for Phase-2 RAM execution.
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


def build_pe32(code_bytes: bytes) -> bytes:
    file_align = 0x200
    sec_align = 0x1000
    image_base = 0x00400000
    text_rva = 0x1000
    headers_size = file_align

    raw_size = align_up(len(code_bytes), file_align)
    virt_size = len(code_bytes)
    image_size = align_up(text_rva + virt_size, sec_align)

    # 1. DOS Header (64 bytes), e_lfanew = 0x80
    dos_header = bytearray(0x80)
    struct.pack_into("<H", dos_header, 0x00, 0x5A4D)  # "MZ"
    struct.pack_into("<I", dos_header, 0x3C, 0x80)    # e_lfanew

    # 2. PE Signature + COFF File Header (24 bytes)
    pe_sig = b"PE\x00\x00"
    opt_hdr_size = 224  # PE32 Optional Header with 16 DataDirectories
    coff_hdr = struct.pack(
        "<HHIIIHH",
        0x014C,        # Machine = i386
        1,             # NumberOfSections
        0x69280000,    # TimeDateStamp
        0,             # PointerToSymbolTable
        0,             # NumberOfSymbols
        opt_hdr_size,  # SizeOfOptionalHeader
        0x0102,        # Characteristics: EXECUTABLE_IMAGE | 32BIT_MACHINE
    )

    # 3. Optional Header PE32 (224 bytes)
    opt_hdr = struct.pack(
        "<HBBIIIIIIIIIHHHHHHIIIIHHIIIIII",
        0x010B,        # Magic = PE32
        1, 0,          # Linker version
        raw_size,      # SizeOfCode
        0,             # SizeOfInitializedData
        0,             # SizeOfUninitializedData
        text_rva,      # AddressOfEntryPoint
        text_rva,      # BaseOfCode
        text_rva,      # BaseOfData
        image_base,    # ImageBase
        sec_align,     # SectionAlignment
        file_align,    # FileAlignment
        5, 0,          # OS Version
        1, 0,          # Image Version
        5, 0,          # Subsystem Version
        0,             # Win32VersionValue
        image_size,    # SizeOfImage
        headers_size,  # SizeOfHeaders
        0,             # CheckSum (patched below)
        1,             # Subsystem = IMAGE_SUBSYSTEM_NATIVE
        0,             # DllCharacteristics
        0x10000,       # SizeOfStackReserve
        0x4000,        # SizeOfStackCommit
        0x10000,       # SizeOfHeapReserve
        0x1000,        # SizeOfHeapCommit
        0,             # LoaderFlags
        16,            # NumberOfRvaAndSizes
    ) + (b"\x00" * (16 * 8))

    # 4. Section Header (.text, 40 bytes)
    sec_hdr = struct.pack(
        "<8sIIIIIIHHI",
        b".text\x00\x00\x00",
        virt_size,     # VirtualSize
        text_rva,      # VirtualAddress
        raw_size,      # SizeOfRawData
        headers_size,  # PointerToRawData
        0, 0, 0, 0,
        0x60000020,    # CODE | EXECUTE | READ (strict non-writable .text)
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
        print("Usage: mkpe32.py <input.bin> <output.exe> <output.h>", file=sys.stderr)
        sys.exit(1)

    in_bin = Path(sys.argv[1]).read_bytes()
    out_exe = Path(sys.argv[2])
    out_hdr = Path(sys.argv[3])

    pe_bytes = build_pe32(in_bin)
    out_exe.parent.mkdir(parents=True, exist_ok=True)
    out_exe.write_bytes(pe_bytes)

    out_hdr.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "#ifndef APEX_NATIVE_PE_IMAGE_H",
        "#define APEX_NATIVE_PE_IMAGE_H",
        "#include <stdint.h>",
        f"static const uint8_t g_NativePeImage[{len(pe_bytes)}] = {{",
    ]
    for i in range(0, len(pe_bytes), 12):
        chunk = ", ".join(f"0x{b:02X}" for b in pe_bytes[i:i + 12])
        lines.append(f"    {chunk},")
    lines.append("};")
    lines.append("#endif /* APEX_NATIVE_PE_IMAGE_H */")
    out_hdr.write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
