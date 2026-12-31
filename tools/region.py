"""Which disc's program this is, and the port's addresses in it.

The port's addresses (tools/names-manual.tsv, tools/tls-resume.txt) are the American program's (SLSEXJ). The
European one (SLSP01) is the same build of the same code but for six online functions: one of them is an
instruction shorter (at 804D0328, MP::Manager2's constructor), so the code from 804D13FC to 805BFABC sits 4 bytes
lower there; the other sections, the SDK and the data are where they are (TheLastStoryDecomp builds both and says
so in its docs/version-usa.md). Both programs are known by their SHA-1.

    python tools/region.py DOL                  prints SLSEXJ, SLSP01 or "unknown"
    python tools/region.py DOL IN OUT           IN with its addresses moved for DOL's program, to OUT
"""
import hashlib
import re
import sys

KNOWN = {
    "ed4f97b86dcca0634e9b6ff33e8648f2a779f1c5": "SLSEXJ",   # USA, build 2365
    "d4275869483fbc681f2ce6eddfbd9742e40c6b64": "SLSP01",   # Europe, build 2350
}
MOVED = (0x804D1400, 0x805BFAC0)                            # the American addresses that are 4 lower in Europe
ADDR = re.compile(r"\b(8[0-9A-Fa-f]{7})\b")


def region(dol):
    with open(dol, "rb") as f:
        return KNOWN.get(hashlib.sha1(f.read()).hexdigest(), "unknown")


def address(a, where):
    """An American address in the program `where`."""
    return a - 4 if where == "SLSP01" and MOVED[0] <= a < MOVED[1] else a


def text(t, where):
    """Every address in t (eight hex digits from 8) moved for `where`, spelled as it was."""
    if where != "SLSP01":
        return t
    def one(m):
        a = int(m.group(1), 16)
        b = address(a, where)
        return m.group(1) if a == b else ("%08X" if m.group(1).isupper() or m.group(1).isdigit() else "%08x") % b
    return ADDR.sub(one, t)


def main():
    where = region(sys.argv[1])
    if len(sys.argv) == 2:
        print(where)
        return
    with open(sys.argv[2], encoding="utf-8") as f:
        t = f.read()
    with open(sys.argv[3], "w", encoding="utf-8") as f:
        f.write(text(t, where))


if __name__ == "__main__":
    main()
