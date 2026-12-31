"""Run the no-Dolphin path of android/build.py:generate in one isolated process."""
from pathlib import Path
import runpy
import struct
import sys
import zlib


def validate(dol, sel):
    # Same input constraints as build.py:validate_static_files. In particular,
    # export strings end up in C++ line comments and must never continue a line.
    if not (0x100 <= dol.stat().st_size <= 64 << 20 and
            0x58 <= sel.stat().st_size <= 8 << 20):
        raise SystemExit("Invalid DOL or SEL file size")
    if zlib.crc32(dol.read_bytes()) != 0x4eea8b72:
        raise SystemExit("Expected the unmodified USA main.dol")
    data = sel.read_bytes()
    start, size, strings = struct.unpack_from(">III", data, 0x40)
    if (size % 16 or size > 65536 * 16 or start + size > len(data) or
            strings > len(data) or (size and min(start, strings) < 0x58)):
        raise SystemExit("Invalid LastWorld.sel export table")
    for entry in range(start, start + size, 16):
        offset = strings + struct.unpack_from(">I", data, entry)[0]
        end = data.find(b"\0", offset, offset + 1024)
        if end <= offset or not all(32 <= c <= 126 and c != 92 for c in data[offset:end]):
            raise SystemExit("Invalid LastWorld.sel export name")


def run(tool, *args):
    print(f"WiiKit: {tool}", flush=True)
    sys.argv = [tool, *map(str, args)]
    if tool.endswith(".py"):
        runpy.run_path(tool, run_name="__main__")
    else:
        runpy.run_module(tool, run_name="__main__", alter_sys=True)


def main(dol, sel, out):
    validate(dol, sel)
    out.mkdir(parents=True, exist_ok=True)
    names = out / "names.tsv"
    run("tools/names.py", dol, sel, names)
    run("static_symbols.py", dol, names)
    # Save-state resume points (tools/tls-resume.txt: the American program's addresses, as the importer only
    # takes the USA disc; on a PC tools/region.py moves them for the European one).
    run("wiikit.recomp", dol, "--out", out, "--symbols", names, "--hooks", "tools/tls-hooks.txt",
        "--resume", "tools/tls-resume.txt")
    run("static_symbols.py", "--verify", out / "hooks.cpp")
    run("tools/speed60.py", dol, out)
    run("tools/counters60.py", dol, out)
    run("tools/cheats.py", dol, out)


if __name__ == "__main__":
    main(*map(Path, sys.argv[1:]))
