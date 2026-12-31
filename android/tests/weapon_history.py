"""Restart a pose replay at every adjacent pair and compare all loads of the pinned owners."""
import argparse
import csv
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from weapon_walk import Walk, HEADER, SLOTS, STRIDE, FRAME, PART, restore_anchors


def check(source, executable, pins, folder):
    if source.stat().st_size != HEADER.size + STRIDE*SLOTS:
        raise ValueError("Expected an unpacked weapon.bin")
    walk = Walk(source.read_bytes())
    if walk.dropped:
        raise ValueError("A pose update is incomplete")
    owners = {h["part"]["owner"] for f in pins for h in restore_anchors(f, walk).values()}
    selected, rigid, offsets = set(), {}, {}
    for tick, (start, count, _, _, loads) in walk.frames.items():
        base = start - loads*76
        offsets[tick] = base - FRAME.size
        rigid[tick] = {owner for tag, owner, row, *_ in
                       struct.iter_unpack("<4I15f", walk.data[base:start])
                       if row == 0 and tag & 3 == 2 and owner in owners}
        for i in range(count):
            owner = PART.unpack_from(walk.data, start+i*PART.size)[3]
            if owner in owners:
                selected.add((tick, i))
    if not owners or 0 in owners or set.union(*rigid.values()) != owners:
        raise ValueError("Select landmarks belonging to independent rigid models")

    def run(path, options):
        out = folder/"predicted.csv"
        p = subprocess.run([executable, *options, path, out], capture_output=True, text=True)
        if p.returncode:
            raise ValueError(p.stderr.strip() or "Replay failed")
        with out.open(newline="") as fp:
            return {(int(r["frame"]), int(r["part"])): tuple(r[f"m{i}"] for i in range(12))
                    for r in csv.DictReader(fp) if (int(r["frame"]), int(r["part"])) in selected}

    reference = run(source, [])
    if not reference:
        raise ValueError("No comparable positions for these owners")
    path = folder/"restart.bin"
    with path.open("wb") as fp:
        fp.truncate(len(walk.data))
        fp.write(walk.data[:HEADER.size])
        fp.seek(32)  # Two valid slots in the private copy.
        fp.write(struct.pack("<Q", 2))
    ticks = list(walk.frames)
    total = changed = pairs = 0
    for a, b in zip(ticks, ticks[1:]):
        if b != a+1 or walk.frames[b][2] & 2:
            continue
        expected = {k:v for k,v in reference.items() if k[0] == b}
        if not expected:
            continue
        pairs += 1
        with path.open("r+b") as fp:
            fp.seek(HEADER.size)
            for seq, tick in enumerate((a, b), 1):
                start = offsets[tick]
                fp.write(struct.pack("<Q", seq))
                fp.write(walk.data[start+8:start+STRIDE])
        extra = []
        for owner in sorted(rigid[a] | rigid[b]):
            extra.extend(["--duplicate-pass", str(owner)])
        for options in ([], ["--idle-start"], extra, ["--idle-start", *extra]):
            result = run(path, options)
            if result.keys() != expected.keys():
                raise ValueError(f"Coverage mismatch at update {b}")
            total += len(expected)
            changed += sum(result[k] != v for k,v in expected.items())
    print(f"{pairs} pairs, {total} matrix comparisons, {changed} changed after restart")
    if not total or changed:
        raise ValueError("Check pose history for these owners")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("weapon_bin", type=Path)
    parser.add_argument("replay", type=Path)
    parser.add_argument("landmarks", type=Path, nargs="+")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        try:
            check(args.weapon_bin, args.replay.resolve(), args.landmarks, Path(tmp))
        except (ValueError, OSError, struct.error) as exc:
            sys.exit(str(exc))
