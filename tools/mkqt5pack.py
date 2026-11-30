#!/usr/bin/env python3
"""
Project Monolith: Apex — Phase 16 Qt 5.15 PE Loader Test Fixture Generator (Stub Exports Only — Not a Live Qt Runtime)
Builds valid PE32 (i386) or PE32+ (amd64) DLL binaries with real Export Tables
for QT5CORE.DLL, QT5GUI.DLL, QT5WIDG.DLL, QT5NET.DLL, and QWINDOWS.DLL, plus
a preinstalled FOSS App Suite manifest (SUITE.INF) staged into FAT32 images.
"""
import argparse
import struct
from pathlib import Path

QT5_DLL_SPECS = [
    ("QT5CORE.DLL",  ["qVersion", "qt_version_tag_5_15", "qRegisterResourceData"]),
    ("QT5GUI.DLL",   ["qt_gui_init_5_15", "QGuiApplication_exec"]),
    ("QT5WIDG.DLL",  ["qt_widgets_init_5_15", "QApplication_exec"]),
    ("QT5NET.DLL",   ["qt_network_init_5_15", "QTcpSocket_connect"]),
    ("QWINDOWS.DLL", ["qt_plugin_query_metadata", "qt_plugin_instance"]),
]

SUITE_INF = """\
; Project Monolith: Apex — Preinstalled FOSS Application Suite & Qt 5.15 Runtime
[Runtime]
Qt5Version=5.15.14-LTS
Qt5Platform=windows:fontengine=gdi
Qt5Root=\\APEX\\QT5
WinePolicy=Selective-LGPL-2.1

[PreinstalledFossApps]
01=File Explorer (Clean-Room FOSS)
02=Control Panel & Theme/Wallpaper Manager (Clean-Room FOSS)
03=Apex Web Browser (HTML / NetPing Engine, Firefox-foundation target)
04=Apex Media Player (PIT Synth + Spectrum, VLC-foundation target)
05=Notepad Text Editor (Clean-Room FOSS)
06=Scientific/Standard Calculator (Clean-Room FOSS)
07=Registry Editor (Clean-Room FOSS)
08=Apex Paint (2D Raster Editor, Clean-Room FOSS)
09=Classic Games Suite: Minesweeper, Snake, Tic-Tac-Toe (Clean-Room FOSS)
10=System Monitor & Qt5/SSE2 Runtime Inspector (Clean-Room FOSS)
11=Archive & Asset Pack Inspector (FONTS.PAK / ICONS.PAK)
12=Document & License Reader (README.TXT / THIRD_PARTY_LICENSES)
13=Command Prompt (CMD.EXE) & Task Manager
"""


def build_pe_dll(dll_name: str, exports: list[str], is_64bit: bool) -> bytes:
    """Construct a valid minimal PE32 or PE32+ DLL with a real .text + .edata section."""
    # DOS header (64 bytes) -> e_lfanew = 0x80
    dos = bytearray(0x80)
    dos[0:2] = b"MZ"
    struct.pack_into("<I", dos, 0x3C, 0x80)

    # .text stub: mov eax, 1; ret (DllMain returns TRUE)
    text_rva = 0x1000
    text_raw = 0x200
    text_code = b"\xB8\x01\x00\x00\x00\xC3"  # mov eax, 1; ret
    text_sec = text_code.ljust(0x200, b"\x00")

    # .edata export directory at RVA 0x2000, file offset 0x400
    edata_rva = 0x2000
    edata_raw = 0x400
    num = len(exports)

    # Layout inside .edata:
    # 0x00: IMAGE_EXPORT_DIRECTORY (40 bytes)
    # 0x28: AddressOfFunctions (num * 4)
    # ... : AddressOfNames (num * 4)
    # ... : AddressOfNameOrdinals (num * 2)
    # ... : DLL name string + export name strings
    eat_off = 0x28
    ent_off = eat_off + num * 4
    eot_off = ent_off + num * 4
    str_off = (eot_off + num * 2 + 3) & ~3

    buf = bytearray(0x200)
    cur = str_off
    dll_name_rva = edata_rva + cur
    b_dll = dll_name.encode("ascii") + b"\x00"
    buf[cur : cur + len(b_dll)] = b_dll
    cur += len(b_dll)

    for i, fn in enumerate(exports):
        struct.pack_into("<I", buf, eat_off + i * 4, text_rva)
        struct.pack_into("<I", buf, ent_off + i * 4, edata_rva + cur)
        struct.pack_into("<H", buf, eot_off + i * 2, i)
        b_fn = fn.encode("ascii") + b"\x00"
        buf[cur : cur + len(b_fn)] = b_fn
        cur += len(b_fn)

    # IMAGE_EXPORT_DIRECTORY
    struct.pack_into(
        "<IIHHIIIIIII",
        buf,
        0,
        0,                  # Characteristics
        0,                  # TimeDateStamp
        5, 15,              # MajorVersion=5, MinorVersion=15
        dll_name_rva,       # Name
        1,                  # Base ordinal
        num,                # NumberOfFunctions
        num,                # NumberOfNames
        edata_rva + eat_off,
        edata_rva + ent_off,
        edata_rva + eot_off,
    )
    edata_sec = bytes(buf)

    # COFF File Header + Optional Header
    pe_sig = b"PE\x00\x00"
    machine = 0x8664 if is_64bit else 0x014C
    opt_size = 240 if is_64bit else 224
    # Characteristics: IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL
    chars = 0x2002 | (0x0020 if is_64bit else 0x0100)
    coff = struct.pack("<HHIIIHH", machine, 2, 0, 0, 0, opt_size, chars)

    opt = bytearray(opt_size)
    if is_64bit:
        struct.pack_into("<HBBIIIII", opt, 0, 0x020B, 14, 0, 0x200, 0x200, 0, text_rva, text_rva)
        struct.pack_into("<QIIHHHHHHIIIIHHQQQQII", opt, 24,
                         0x0000000180000000,  # ImageBase
                         0x1000, 0x200,       # SectionAlign, FileAlign
                         6, 1, 5, 15, 6, 1,   # OS/Img/Subsys versions (Win7 SP1 / Qt 5.15)
                         0, 0x3000, 0x200, 0, # SizeOfImage, SizeOfHeaders
                         3, 0x0160,           # CUI, DLLCharacteristics (DynamicBase|NX|HighEntropy)
                         0x10000, 0x1000, 0x10000, 0x1000,
                         0, 16)
        # DataDirectory[0] = Export Table at offset 112
        struct.pack_into("<II", opt, 112, edata_rva, cur)
    else:
        struct.pack_into("<HBBIIIIII", opt, 0, 0x010B, 14, 0, 0x200, 0x200, 0, text_rva, text_rva, edata_rva)
        struct.pack_into("<IIIHHHHHHIIIIHHIIIIII", opt, 28,
                         0x10000000,          # ImageBase
                         0x1000, 0x200,       # SectionAlign, FileAlign
                         6, 1, 5, 15, 6, 1,
                         0, 0x3000, 0x200, 0,
                         3, 0x0140,
                         0x10000, 0x1000, 0x10000, 0x1000,
                         0, 16)
        # DataDirectory[0] = Export Table at offset 96
        struct.pack_into("<II", opt, 96, edata_rva, cur)

    sec_text_hdr = struct.pack("<8sIIIIIIHHI", b".text\x00\x00\x00", len(text_code), text_rva, 0x200, text_raw, 0, 0, 0, 0, 0x60000020)
    sec_edata_hdr = struct.pack("<8sIIIIIIHHI", b".edata\x00\x00", cur, edata_rva, 0x200, edata_raw, 0, 0, 0, 0, 0x40000040)

    headers = (bytes(dos) + pe_sig + coff + bytes(opt) + sec_text_hdr + sec_edata_hdr).ljust(0x200, b"\x00")
    return headers + text_sec + edata_sec


def main() -> None:
    ap = argparse.ArgumentParser(description="Generate Phase 16 Qt 5.15 ABI DLL pack and FOSS Suite manifest")
    ap.add_argument("--arch", choices=["i386", "amd64"], required=True)
    ap.add_argument("--out-dir", required=True)
    args = ap.parse_args()

    out_dir = Path(args.out_dir)
    qt_dir = out_dir / "qt5"
    apps_dir = out_dir / "apps"
    qt_dir.mkdir(parents=True, exist_ok=True)
    apps_dir.mkdir(parents=True, exist_ok=True)

    is_64 = (args.arch == "amd64")
    for dll_name, exports in QT5_DLL_SPECS:
        payload = build_pe_dll(dll_name, exports, is_64)
        (qt_dir / dll_name).write_bytes(payload)

    (apps_dir / "SUITE.INF").write_text(SUITE_INF, encoding="utf-8")
    print(f"[MKQT5PACK] Generated {len(QT5_DLL_SPECS)} Qt 5.15 PE loader test fixtures (stub exports) PE{'32+' if is_64 else '32'} DLLs + SUITE.INF -> {out_dir}")


if __name__ == "__main__":
    main()
