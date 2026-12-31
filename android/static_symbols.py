"""Complete tools/names.py's static hook table using the two call patterns in
native/symbols.cpp. Run on the revision-checked DOL, before wiikit.recomp.
The optional Dolphin signature database is not needed for either pattern.
"""
from pathlib import Path
import re
import struct
import sys


REQUIRED = {"OSLoadContext", "OSSaveContext", "OSCreateThread", "RealMode",
            "__VIRetraceHandler", "atnGfx_SwapFrame", "WPADProbe", "KPADRead"}
DISC = {"DVDReadAsync", "DiscRead_Done", "DiscWait_Turn"}
READ_A, READ_B = 0x8059DC50, 0x8059DD4C  # blocking readers in tools/tls.cpp


def text_sections(dol):
    raw = dol.read_bytes()
    for i in range(7):
        off, base, size = (struct.unpack_from(">I", raw, pos + i * 4)[0]
                           for pos in (0, 0x48, 0x90))
        if not size:
            continue
        if off < 0x100 or off + size > len(raw) or (base | size) & 3:
            raise ValueError("Invalid DOL text section")
        yield base, memoryview(raw)[off:off + size]


def calls(base, code):
    """Collect constant arguments only within straight-line sequences."""
    reg = [None] * 32
    for i, (w,) in enumerate(struct.iter_unpack(">I", code)):
        op, d, a, b = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31
        if w & 0xfc000003 == 0x48000001:  # relative bl
            pc = base + i * 4
            delta = ((w & 0x03fffffc) ^ 0x02000000) - 0x02000000
            yield pc, pc + delta, reg[3], reg[4], reg[7]
        if op == 15 and not a:  # lis
            reg[d] = w << 16 & 0xffffffff
        elif op == 14 and (not a or reg[a] is not None):  # li, addi
            imm = ((w & 65535) ^ 32768) - 32768
            reg[d] = ((reg[a] if a else 0) + imm) & 0xffffffff
        elif op == 24 and reg[d] is not None:  # ori
            reg[a] = reg[d] | (w & 65535)
        elif op == 31 and (w >> 1 & 1023) == 444 and d == b:  # mr
            reg[a] = reg[d]
        elif op in (20, 21, 23, 24, 25, 26, 27, 28, 29):
            reg[a] = None
        elif op == 31:
            reg[a] = reg[d] = None
        elif op in (7, 8, 12, 13, 14, 15, 32, 33, 34, 35, 40, 41, 42, 43):
            reg[d] = None
            if op >= 32 and op & 1:
                reg[a] = None
        elif op in (37, 39, 45, 49, 51, 53, 55, 57, 61):
            reg[a] = None
        elif op not in (10, 11, 36, 38, 44, 47, 48, 50, 52, 54, 56, 60, 59, 63):
            reg = [None] * 32  # branch, padding, or unknown register effects


def infer(dol, names):
    sections = list(text_sections(dol))

    def executable(addr):
        return addr is not None and addr % 4 == 0 and any(
            base <= addr < base + len(code) for base, code in sections)

    registrars, audio, reads = set(), set(), [set(), set()]
    for base, code in sections:
        for pc, target, arg1, arg2, arg5 in calls(base, code):
            if not executable(target):
                continue
            # The SDK installs both handlers with the same registration function.
            if arg1 == 24 and arg2 is not None and arg2 == names.get("__VIRetraceHandler"):
                registrars.add(target)
            if arg1 == 5 and executable(arg2):
                audio.add((target, arg2))
            if arg5 is not None and arg5 == names.get("DiscRead_Done"):
                for j, start in enumerate((READ_A, READ_B)):
                    if 0 <= pc - start < READ_B - READ_A:
                        reads[j].add(target)
    candidates = {"DVDReadAsync": reads[0] & reads[1]}
    if len(registrars) == 1:
        candidates["__AIDHandler"] = {cb for target, cb in audio if target in registrars}
    # Never replace an existing name or claim the same address twice.
    found = {name: next(iter(addrs)) for name, addrs in candidates.items() if len(addrs) == 1}
    return {name: addr for name, addr in found.items()
            if name not in names and addr not in names.values() and list(found.values()).count(addr) == 1}


def complete(dol, path):
    header, *lines = path.read_text(encoding="utf-8").splitlines()
    if header != "addr\tname\tsource":
        raise ValueError("Unexpected names.tsv format")
    rows = [line.split("\t") for line in lines]
    names = {name: int(addr, 16) for addr, name, _ in rows}
    for name, addr in infer(dol, names).items():
        rows.append([f"{addr:08X}", name, "call"])
        names[name] = addr
        print(f"Static hook {name} at {addr:08X} from call sites")
    if not DISC <= names.keys():
        # The completion flag must be reset by DVDReadAsync. Preserve function
        # boundaries for discovery, but let all three originals run unhooked.
        for row in rows:
            if row[1] in DISC:
                row[1] = "guest_" + row[1]
        print("Using original disc callbacks")
    path.write_text(header + "\n" + "".join("\t".join(row) + "\n" for row in sorted(rows)), encoding="utf-8")


def verify(path):
    # The recompiler can drop names that did not become function entries.
    hooks = set(re.findall(r'\{"(\w+)", 0x[\dA-F]{8}u, orig_', path.read_text(encoding="utf-8")))
    missing = REQUIRED - hooks
    if hooks & DISC:
        missing |= DISC - hooks
    if missing:
        raise SystemExit("Missing static runtime hooks: " + ", ".join(sorted(missing)))
    print(f"Verified {len(hooks)} generated hooks. Audio interrupt hook " +
          ("enabled" if "__AIDHandler" in hooks else "unavailable"))


if __name__ == "__main__":
    if sys.argv[1] == "--verify":
        verify(Path(sys.argv[2]))
    else:
        complete(Path(sys.argv[1]), Path(sys.argv[2]))
