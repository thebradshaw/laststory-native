#!/usr/bin/env python3
"""Bind blade and hilt landmarks to recorded model parts for offline replay.

Use a real picture to pick anchors, then confirm the coloured markers stay
attached across several different poses. A close screen point alone is not
evidence of identity. The HTML and CSV contain private gameplay data.
"""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import sys

import gameplay_trace as trace
from weapon_track import choose, follow, locate

HEADER = struct.Struct("<8s3I4x2Q24x")
FRAME = struct.Struct("<QQ4I4f4I")
PART = struct.Struct("<QQ8I66fII")
SLOTS, STRIDE = 120, 524288
INVALID = 0xffffffff
LABELS = ("blade", "hilt")


class Walk:
    """Read the bounded ring in sequence order. Expand only one tick at a time."""
    def __init__(self, data, session=None):
        if len(data) != HEADER.size + SLOTS * STRIDE:
            raise ValueError("Wrong weapon.bin length")
        magic, version, size, slots, stamp, last = HEADER.unpack_from(data)
        if ((magic, version, size, slots) != (b"TLSWPN40", 1, STRIDE, SLOTS) or not last
                or not stamp or session is not None and stamp != session):
            raise ValueError("Invalid weapon.bin format or session")
        self.data, self.frames = data, {}
        self.dropped = self.skipped = self.nparts = 0
        previous = 0
        for number in range(max(1, last - slots + 1), last + 1):
            at = HEADER.size + ((number - 1) % slots) * size
            seq, tick, loads, parts, flags, skipped, *meta = FRAME.unpack_from(data, at)
            if not seq and number == last - slots + 1:
                continue  # Interrupted overwrite at the wrap boundary.
            start = at + FRAME.size + 76 * loads
            if (seq != number or tick <= previous or start + PART.size * parts > at + size
                    or flags & ~3 or meta[4] > loads):
                raise ValueError(f"Corrupt weapon slot {number}")
            self.frames[tick] = (start, parts, flags, meta[:4], loads)
            self.skipped += skipped
            self.dropped += bool(meta[5])
            self.nparts += parts
            previous = tick
        if not self.frames:
            raise ValueError("No completed weapon updates")

    def parts(self, tick, only=None):
        start, count, flags, crop, loads = self.frames[tick]
        for i in range(count):
            v = PART.unpack_from(self.data, start + i * PART.size)
            if only is not None and v[1] not in only:
                continue
            if (v[5] > 61 or (v[7] != INVALID and v[7] >= loads)
                    or not all(map(math.isfinite, v[10:76]))):
                raise ValueError(f"Invalid part {i} at frame {tick}")
            p = dict(zip("key mesh draw owner tag row view load flags count".split(), v))
            p.update(index=i, frame=tick, crop=crop, vertices=v[76], material=v[77],
                     vp=v[46:50], lens=v[50:54], mid_lens=v[54:58],
                     points=[v[k:k+3] for k in range(58, 76, 3)])
            project(p, "xy", v[10:22])
            if flags & 1 and p["flags"] & 1:
                project(p, "pre", v[22:34])
                project(p, "middle", v[34:46])
            yield p


def project(p, field, matrix):
    """Normalised EFB coordinates carry the recorded viewport flip in the lens."""
    a, b, c, d = p["lens" if field == "xy" else "mid_lens"]
    x0, y0, w, h = p["vp"]
    cx, cy, width, height = p["crop"]
    xy, depth = [], []
    for x, y, z in p["points"]:
        eye = [matrix[j]*x+matrix[j+1]*y+matrix[j+2]*z+matrix[j+3] for j in (0, 4, 8)]
        q = -eye[2]
        depth.append(q)
        if q <= 1e-5 or min(width, height, w, h) <= 0:
            xy.append(None)
            continue
        u = (x0 - cx + w * .5 * (1 + a*eye[0]/q - b)) / width
        v = (y0 - cy + h * .5 * (1 + c*eye[1]/q - d)) / height
        xy.append((320*u, 180*v) if max(abs(u), abs(v)) < 32 else None)
    p[field], p[field+"_depth"] = xy, depth


def bind(walk, tick, picks, ranks, radius=5):
    if tick not in walk.frames:
        raise ValueError("Pick a real frame within the recorded movement")
    parts = list(walk.parts(tick))
    result = {}
    for label, (x, y), rank in zip(LABELS, picks, ranks):
        hits = [h for h in choose(parts, x, y) if h["distance"] <= radius]
        for j, hit in enumerate(hits[:max(rank, 5)], 1):
            p = hit["part"]
            print(f"{label} #{j} draw {p['draw']} owner {p['owner']:08x} tag {p['tag']:08x} "
                  f"mesh {p['mesh']:016x} distance {hit['distance']:.2f} preview px")
        if not 1 <= rank <= len(hits):
            raise ValueError(f"No matching {label} at rank {rank}. Pick a clearer frame.")
        hit = hits[rank-1]
        if follow(hit, parts) is not hit["part"]:
            raise ValueError(f"Ambiguous {label} reference. Choose another candidate or frame.")
        result[label] = hit
    return result


def save_anchors(path, walk, anchors):
    # Bind to the actual captured inputs. Never apply numeric IDs from a
    # different launch, even if it happened to allocate the same objects.
    saved = {"capture": hashlib.sha256(walk.data).hexdigest()}
    for label, h in anchors.items():
        p = h["part"]
        saved[label] = {k:p[k] for k in ("frame","index","mesh","owner","tag","view")}
        saved[label].update({k:h[k] for k in ("a","b","t")})
    path.write_text(json.dumps(saved,indent=2)+"\n", encoding="utf8")


def restore_anchors(path, walk):
    if path.stat().st_size > 8192:
        raise ValueError("Unexpected landmark file size")
    data = json.loads(path.read_text(encoding="utf8"))
    if not isinstance(data,dict) or data.get("capture") != hashlib.sha256(walk.data).hexdigest():
        raise ValueError("Landmarks belong to a different capture")
    matches = {}
    for label in LABELS:
        pin = data.get(label)
        keys = ("frame","index","mesh","owner","tag","view")
        if (not isinstance(pin,dict) or any(type(pin.get(k)) is not int for k in (*keys,"a","b"))
                or pin["frame"] not in walk.frames or not 0 <= pin["a"] < 6 or not 0 <= pin["b"] < 6
                or type(pin.get("t")) not in (int,float) or not 0 <= pin["t"] <= 1):
            raise ValueError("Invalid landmark")
        parts = list(walk.parts(pin["frame"]))
        p = next((p for p in parts if all(p[k] == pin[k] for k in keys)),None)
        hit = dict(part=p, a=pin["a"], b=pin["b"], t=pin["t"])
        if p is None or follow(hit, parts) is not p:
            raise ValueError("Lost reference part")
        matches[label] = hit
    return matches


def check_candidate(rows, tolerance):
    """A smoke test for new overshoot. A turn can also follow a curved path."""
    for label in LABELS:
        comparable = [r for r in rows if r["landmark"]==label and r["baseline_excursion"] is not None]
        visible = [r for r in rows if r["landmark"]==label and r["middle_excursion"] is not None]
        if (not comparable or len(comparable)!=len(visible)
                or any(r["candidate_excursion"] is None for r in comparable)):
            raise ValueError(f"{label} incomplete baseline or candidate replay")
        issues = [r["frame"] for r in comparable
                  if r["candidate_excursion"] > r["baseline_excursion"] + tolerance]
        if issues:
            raise ValueError(f"{label} increased pre-draw excursion at updates {issues}")
        print(f"{label} passed {len(comparable)} pre-draw excursion checks")


def replay(binary, source, out, options=()):
    if not binary:
        return {}
    subprocess.run([str(binary.resolve()), *options, str(source), str(out)], check=True)
    result = {}
    with out.open(newline="") as fp:
        for r in csv.DictReader(fp):
            result[int(r["frame"]), int(r["part"])] = (
                int(r["load"]), float(r["error"]), tuple(float(r[f"m{k}"]) for k in range(12)))
    return result


def delta(a, b):
    return math.dist(a, b) if a and b else None


def excursion(a, m, b):
    """Distance outside the segment between endpoints, in preview pixels."""
    if not (a and b and m):
        return None
    dx, dy = b[0]-a[0], b[1]-a[1]
    length = dx*dx+dy*dy
    t = min(1., max(0., ((m[0]-a[0])*dx+(m[1]-a[1])*dy)/length)) if length else 0.
    return math.dist(m, (a[0]+dx*t, a[1]+dy*t))


def reversal(a, m, b):
    """A turn of more than 90 degrees between the two projected half-steps."""
    if a is None or m is None or b is None:
        return None
    return int(sum((m[i]-a[i])*(b[i]-m[i]) for i in range(2)) < 0)


def track(walk, anchors, predictions):
    meshes = {h["part"]["mesh"] for h in anchors.values()}
    prev, last = {}, 0
    for tick in walk.frames:
        parts = list(walk.parts(tick, meshes))
        uninterrupted = tick == last+1 and not walk.frames[tick][2] & 2
        for label, hit in anchors.items():
            p = follow(hit, parts)
            pos = {field: locate(hit, p, field) for field in ("xy", "pre", "middle")}
            status = "absent or ambiguous"
            if p:
                status = "no midpoint"
                if pos["middle"]:
                    status = "draw correction" if p["flags"] & 2 else "observed"
            row = dict(frame=tick, landmark=label, status=status, draw=p["draw"] if p else None,
                       load=p["load"] if p else None, tag=p["tag"] if p else None)
            valid = False
            for name in ("baseline", "candidate"):
                entry = predictions.get(name, {}).get((tick, p["index"])) if p else None
                pos[name] = None
                if not entry or not pos["pre"] or entry[0] != p["load"]:
                    continue
                if name == "baseline":
                    valid = entry[1] <= 1e-4
                if not valid:
                    continue
                project(p, name, entry[2])
                pos[name] = locate(hit, p, name)
            row["pose_verified"] = int(valid)
            for name, point in pos.items():
                row[name+"_x"], row[name+"_y"] = point or (None, None)
            first = prev.get(label) if uninterrupted else None
            for name in ("middle", "pre", "baseline", "candidate"):
                row[name+"_excursion"] = excursion(first, pos[name], pos["xy"])
                row[name+"_reversal"] = reversal(first, pos[name], pos["xy"])
            row["draw_shift"] = delta(pos["middle"], pos["pre"])
            row["pose_change"] = delta(pos["baseline"], pos["candidate"])
            prev[label] = pos["xy"]
            yield row
        last = tick


def report(rows):
    for label in LABELS:
        line = [r for r in rows if r["landmark"] == label]
        if not line:
            continue
        n = sum(r["middle_x"] is not None for r in line)
        verified = sum(r["pose_verified"] for r in line)
        print(f"{label} tracked {sum(r['xy_x'] is not None for r in line)}/{len(line)} real, "
              f"{n} interpolated, {verified} verified pre-draw replays")
        for key in ("middle_excursion", "draw_shift", "pose_change", "candidate_excursion"):
            values = [(r[key], r["frame"]) for r in line if r[key] is not None]
            if values:
                value, tick = max(values)
                print(f"  {key} peak {value:.3f} preview px at {tick}, n={len(values)}")
        pairs = [(r["baseline_reversal"], r["candidate_reversal"]) for r in line
                 if r["baseline_reversal"] is not None and r["candidate_reversal"] is not None]
        if pairs:
            print(f"  projected reversals {sum(a for a,b in pairs)} -> {sum(b for a,b in pairs)} "
                  f"over {len(pairs)} verified intervals")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--frame", type=int)
    for label in LABELS:
        parser.add_argument("--"+label, nargs=2, type=float, metavar=("X", "Y"))
    parser.add_argument("--ranks", type=int, nargs=2, default=[1, 1])
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--candidate", type=Path)
    parser.add_argument("--idle-start", action="store_true", help="Simulate two idle ticks before replay")
    parser.add_argument("--duplicate-pass", type=lambda val: int(val, 0), action="append", default=[],
                        metavar="OWNER", help="Simulate an extra orthographic pass for this model ID (repeatable)")
    parser.add_argument("--landmarks", type=Path, help="Reuse the exact anchors selected in a previous analysis")
    parser.add_argument("--max-extra", type=float, help="Fail for added pre-draw excursion above this many preview pixels")
    args = parser.parse_args()
    options = ["--idle-start"] if args.idle_start else []
    for owner in args.duplicate_pass:
        if not 1 <= owner <= 0xffffffff:
            parser.error("--duplicate-pass requires a nonzero 32-bit model ID")
        options.extend(("--duplicate-pass", str(owner)))
    if options and not args.baseline:
        parser.error("Simulated inputs require a baseline executable")
    if args.landmarks and args.frame:
        parser.error("Use a reference frame or saved landmarks, not both")
    if args.candidate and not args.baseline:
        parser.error("Supply the capture version as --baseline before comparing a candidate")
    if args.max_extra is not None and (not args.candidate or not (args.frame or args.landmarks)
                                       or not math.isfinite(args.max_extra) or args.max_extra<0):
        parser.error("--max-extra requires a candidate, landmarks and a nonnegative tolerance")
    if any(v is not None for v in (args.blade,args.hilt,args.frame)) and not all((args.blade,args.hilt,args.frame)):
        parser.error("Choose --frame, --blade and --hilt together")
    raw = args.input.suffix == ".bin"
    files = {} if raw else trace.read_capture(args.input)
    images, session, timings = [], None, {}
    if raw:
        if args.input.stat().st_size != trace.SIZES["weapon.bin"]:
            raise ValueError("Wrong input size")
        data = args.input.read_bytes()
    else:
        frames, _, _, session = trace.frames(files["frames.bin"])
        trace.measure(frames)
        if "weapon.bin" not in files:
            raise ValueError("This session has no weapon recording")
        data = files["weapon.bin"]
        timings = {r["id"]: r for r in frames}
        images = trace.decode_scenes(files.get("scenes.bin"), {k:k for k in timings}, session)
    walk = Walk(data, session)
    print(f"{len(walk.frames)} updates, {walk.nparts} parts, {walk.skipped} omitted parts, "
          f"{walk.dropped} updates with missing loads")
    args.out.mkdir(parents=True, exist_ok=True)
    for name in ("weapon.bin","baseline.csv","candidate.csv","tracks.csv","walk.html","landmarks.json"):
        path = args.out/name
        if path.is_symlink() or (path.exists() and path.samefile(args.input)):
            raise ValueError("Choose a separate output directory")
    source = args.out/"weapon.bin"
    source.write_bytes(data)
    predictions = {name:replay(getattr(args,name),source,args.out/(name+".csv"),options)
                   for name in ("baseline","candidate")}
    tracks = []
    if args.frame or args.landmarks:
        anchors = (restore_anchors(args.landmarks,walk) if args.landmarks
                   else bind(walk, args.frame, (args.blade,args.hilt), args.ranks))
        if not args.landmarks:
            save_anchors(args.out/"landmarks.json",walk,anchors)
        tracks = list(track(walk, anchors, predictions))
        with (args.out/"tracks.csv").open("w",newline="") as fp:
            w = csv.DictWriter(fp, fieldnames=list(tracks[0]))
            w.writeheader()
            w.writerows(tracks)
        report(tracks)
    film = []
    for pid, flags, image in images:
        r = timings[pid]
        if r["gameFrame"] in walk.frames and (r["kind"]=="middle") == bool(flags & 1):
            film.append([r["gameFrame"],r["kind"],r["gapMs"],image])
    if not film:
        print("No matched images. Numeric replay only. Pick coordinates require a known reference.")
        film = [[tick,kind,None,None] for tick in walk.frames for kind in ("middle","real")
                if kind=="real" or walk.frames[tick][2]&1]
    template = Path(__file__).with_name("weapon_walk.html").read_text(encoding="utf8")
    payload = json.dumps([film,tracks], allow_nan=False, separators=(",",":")).replace("<","\\u003c")
    (args.out/"walk.html").write_text(template.replace("__DATA__",payload),encoding="utf8")
    if args.max_extra is not None:
        check_candidate(tracks,args.max_extra)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError, struct.error) as exc:
        sys.exit(str(exc))
