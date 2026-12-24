#!/usr/bin/env python3
"""Generate a MinGW-w64 .def file with exact append-only ordinals from an exports JSON contract."""
import json
import sys


def main() -> int:
    if len(sys.argv) != 3:
        sys.stderr.write("Usage: gen_mingw_def.py <contract.exports.json> <out.def>\n")
        return 2
    with open(sys.argv[1], "r", encoding="utf-8") as f:
        data = json.load(f)
    lines = [f"LIBRARY {data['dll_name']}", "EXPORTS"]
    for exp in sorted(data["exports"], key=lambda e: int(e["ordinal"])):
        lines.append(f"  {exp['name']} @{int(exp['ordinal'])}")
    with open(sys.argv[2], "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
