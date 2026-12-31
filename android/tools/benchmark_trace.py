#!/usr/bin/env python3
"""Split a private TLS 0.20 through 0.5.2 benchmark into per-pass timings and reusable QA inputs.

python3 android/tools/benchmark_trace.py --input suite.zip --out run20
python3 android/tools/gameplay_trace.py --input run20/pass0/frames.bin --out plots
python3 android/tools/qa.py --freeze baseline.json run20/qa/*.bin

Partial passes stay available for diagnosis. QA uses each complete original
ring, including startup, so the scheduling replay retains its clock history.
"""
import argparse
import csv
import subprocess
import json
from pathlib import Path
import re
import stat
import struct
import sys
import zipfile
import zlib

import gameplay_trace as trace

FRAMES = trace.HEADER.size + trace.CAPACITY * trace.RECORD.size
PASSES = [f"pass{i}" for i in range(6)]
MAX_SUITE = 28 * trace.MiB + len(PASSES) * trace.SIZES["draws.csv"]
LIMITS = {"summary.txt": 128 * 1024}
for name in PASSES:
    LIMITS[name + "/frames.bin"] = FRAMES
    LIMITS[name + "/draws.csv"] = trace.SIZES["draws.csv"]
    LIMITS[name + "/events.tsv"] = LIMITS[name + "/metadata.txt"] = 64 * 1024


def read_suite(path):
    """Accept only the timing members emitted by BenchmarkArchive.java."""
    if path.is_symlink() or not path.is_file() or not 22 <= path.stat().st_size <= MAX_SUITE:
        raise ValueError(f"Expected a regular benchmark ZIP up to {MAX_SUITE // trace.MiB} MiB")
    parts = {}
    with path.open("rb") as src:
        # Bound the central directory before zipfile allocates a list of entries.
        src.seek(-22, 2)
        end, a, b, n, m, size, offset, comment = struct.unpack("<4s4H2IH", src.read(22))
        if (end != b"PK\x05\x06" or a or b or comment or n != m or not 1 <= n <= len(LIMITS)
                or size > 32768 or offset + size != src.tell() - 22):
            raise ValueError("Expected a single benchmark ZIP")
        with zipfile.ZipFile(src) as z:
            if len(z.infolist()) != n:
                raise ValueError("Invalid ZIP entry count")
            for member in z.infolist():
                name = member.orig_filename
                if (name not in LIMITS or name in parts or not 0 < member.file_size <= LIMITS[name]
                        or stat.S_IFMT(member.external_attr >> 16) not in (0, stat.S_IFREG)
                        or member.flag_bits & 1 or member.compress_type not in
                        (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED)):
                    raise ValueError("Unexpected, duplicate or oversized benchmark entry")
                with z.open(member) as f:
                    data = f.read(LIMITS[name] + 1)
                if len(data) != member.file_size or zlib.crc32(data) != member.CRC:
                    raise ValueError("Damaged benchmark member")
                if not name.endswith("/frames.bin"):
                    if "\x00" in data.decode("utf8"):
                        raise ValueError("Expected a text member")
                parts[name] = data
    if "summary.txt" not in parts:
        raise ValueError("Missing summary.txt")
    return parts


def route(data, fast):
    tokens, times = [], {}
    previous = 0
    for line in data.splitlines():
        match = re.fullmatch(rb"([0-9]{1,19})[ \t]([a-z0-9_]+)", line)
        if not match or int(match[1]) < previous:
            return None
        token = match[2].decode("ascii")
        previous = int(match[1])
        if re.fullmatch("state_[0-9a-f]{5}_[0-9a-f]{8}", token):
            continue
        tokens.append(token)
        times[token] = previous
    first = "fast_forward" if fast else "cutscene"
    # Check the native route markers, not the human-readable summary. Holding
    # A alone does not show that the game actually accelerated the scene.
    expected = [first, "a_down", "accelerated"] if fast else [first]
    expected += ["transition", "gameplay"]
    if "motion" in tokens:
        expected.append("motion")
    if (len(tokens) < 3 or tokens[0] != "boot" or tokens[1] not in ("title", "world")
            or not re.fullmatch("event_[0-9a-f]{8}", tokens[2]) or tokens[3:] != expected + ["done"]):
        return None
    edges = [times[key] for key in (first, "transition", "gameplay", "done")]
    if any(x >= y for x, y in zip(edges, edges[1:])):
        return None
    return dict(event=tokens[2][6:], edges_ns=edges, motion="motion" in tokens)


def shader_counts(rows):
    # frames() has already removed packed EV22 fields. The counters describe
    # submitted draws, even when Android never displays the corresponding frame.
    return {k: sum(r[k] for r in rows) for k in ("draws", "fallback", "links", "learned")}


def inspect(parts, i):
    name = PASSES[i]
    fast = bool(i % 2)
    evidence = route(parts.get(name + "/events.tsv", b""), fast)
    result = {"fast_forward": fast, "route": evidence}
    data = parts.get(name + "/frames.bin")
    calls = parts.get(name + "/draws.csv")
    if data is None:
        if calls is not None:
            raise ValueError(f"Missing timing ring for {name}/draws.csv")
        return dict(result, reason="No trace")
    rows, perf, graphics, session = trace.frames(data)
    _, version, _, _, _, last, *_ = trace.HEADER.unpack_from(data)
    if version != 2 or not session or not 0 < last <= 1 << 60:
        raise ValueError(f"Invalid benchmark header in {name}")
    result.update(performance=perf, graphics=graphics, pictures=len(rows), shaders=shader_counts(rows))
    if calls is not None:
        trace.attach_draws(calls, rows)
        result["multi_piece_calls"] = trace.draw_totals(rows)
    if not evidence:
        return dict(result, reason="Incomplete or unconfirmed route")
    start, end = evidence["edges_ns"][2:]
    gameplay_rows = [r for r in rows if start <= r["enqueueNs"] < end]
    gameplay = shader_counts(gameplay_rows)
    if calls is not None:
        result["gameplay_multi_piece_calls"] = trace.draw_totals(gameplay_rows)
    result["gameplay_shaders"] = gameplay
    if gameplay["draws"] and gameplay["draws"] == gameplay["fallback"]:
        return dict(result, reason="Only fallback shaders during gameplay")
    # Also require the on-device scorer's coverage checks. Treat a crash
    # after 'done' and before writing metadata as a partial pass.
    meta = {}
    for line in parts.get(name + "/metadata.txt", b"").decode("utf8").splitlines():
        key, sep, value = line.partition("=")
        if not sep or key in meta:
            return dict(result, reason="Ambiguous metadata")
        meta[key] = value
    version = meta.get("version")
    if version not in ("0.20", "0.21", "0.22", "0.23", "0.24", "0.25", "0.26", "0.27", "0.28", "0.29", "0.30", "0.31", "0.32", "0.33", "0.34", "0.34.1", "0.35", "0.36", "0.37", "0.38", "0.39", "0.40", "0.41", "0.42", "0.42.1", "0.43", "0.44", "0.45", "0.46", "0.47", "0.48", "0.49", "0.49.1", "0.49.2", "0.49.3", "0.5", "0.5.1", "0.5.2"):
        return dict(result, reason="Unrecognised benchmark version")
    result["version"] = version
    if meta.get("audio_mode") in ("0", "1", "2"):
        result["audio_mode"] = int(meta["audio_mode"])
    if version in ("0.27", "0.28", "0.29", "0.30", "0.31", "0.32", "0.33", "0.34", "0.34.1", "0.35", "0.36", "0.37", "0.38", "0.39", "0.40", "0.41", "0.42", "0.42.1", "0.43", "0.44", "0.45", "0.46", "0.47", "0.48", "0.49", "0.49.1", "0.49.2", "0.49.3", "0.5", "0.5.1", "0.5.2"):
        result["cpu"] = meta.get("cpu", "")
        for key in ("prepared_sources", "code_bytes", "code_age_s"):
            value = meta.get(key, "")
            if 0 < len(value) <= 18 and value.isascii() and value.isdecimal():
                result[key] = int(value)
        if result.get("prepared_sources", 0) < 64:
            return dict(result, reason="Unverified shader preparation")
        if result["cpu"] == "device-wiikit":
            if not result.get("code_bytes"):
                return dict(result, reason="Missing on-device compilation size")
            result["llvm"] = meta.get("llvm", "")
            result["optimisation"] = meta.get("optimisation", "")
    required = {"graphics": str(graphics), "performance": str(perf),
                "pass": str(i), "result": "Complete", "eligible": "true"}
    if not required.items() <= meta.items():
        return dict(result, reason="Incomplete, mismatched or unscored pass")
    # Match the native preset checks and exclude display interruptions.
    earlier = {"0.20": 16384, "0.21": 65536, "0.22": 131072, "0.23": 131072, "0.24": 131072, "0.25": 131072, "0.26": 131072, "0.27": 131072, "0.28": 131072, "0.29": 131072, "0.30": 131072, "0.31": 131072, "0.32": 131072, "0.33": 131072, "0.34": 131072, "0.34.1": 131072, "0.35": 131072, "0.36": 131072, "0.37": 131072, "0.38": 131072, "0.39": 131072, "0.40": 131072, "0.41": 131072, "0.42": 131072, "0.42.1": 131072, "0.43": 131072, "0.44": 131072, "0.45": 131072, "0.46": 131072, "0.47": 131072, "0.48": 131072, "0.49": 131072, "0.49.1": 131072, "0.49.2": 131072, "0.49.3": 131072, "0.5": 131072, "0.5.1": 131072, "0.5.2": 131072}[version]
    if (perf, graphics) != [(3, 12), (3 | earlier, 12), (3, 12 | 32 | 512)][i // 2]:
        return dict(result, reason="Unexpected preset")
    edges = evidence["edges_ns"]
    if (len(rows) != min(last, trace.CAPACITY) or
            (last > trace.CAPACITY and rows[0]["enqueueNs"] > edges[0]) or
            rows[-1]["enqueueNs"] < edges[3] - 500_000_000):
        return dict(result, reason="Partial timing ring")
    prior = 0
    segment = None
    counts = [0, 0, 0]
    for row in rows:
        ns = row["enqueueNs"]
        if ns < prior:
            return dict(result, reason="Unordered timing ring")
        prior = ns
        if not edges[0] <= ns < edges[3]:
            continue
        if segment is None:
            segment = row["segment"]
        if (segment != row["segment"] or row["flags"] & trace.FAILED
                or (row["width"], row["height"]) != (1920, 1344)):
            return dict(result, reason="Interrupted presentation or changed resolution")
        if row["status"] == "shown":
            counts[int(ns >= edges[1]) + int(ns >= edges[2])] += 1
    if any(n < minimum for n, minimum in zip(counts, (30, 15, 90))):
        return dict(result, reason="Insufficient displayed pictures")
    return dict(result, fixture=f"qa/{name}.bin")


def split(path, out):
    parts = read_suite(path)
    index = {}
    sessions = set()
    for i, name in enumerate(PASSES):
        if not any(key.startswith(name + "/") for key in parts):
            continue
        info = index[name] = inspect(parts, i)
        if "fixture" in info:
            session = trace.HEADER.unpack_from(parts[name + "/frames.bin"])[-1]
            if session in sessions:
                raise ValueError("Duplicate benchmark recording")
            sessions.add(session)
    # Complete all checks before creating anything. Use generated paths only.
    out.mkdir(mode=0o700, parents=True, exist_ok=False)
    (out / "qa").mkdir()
    for name, info in index.items():
        (out / name).mkdir()
        if "fixture" in info:
            (out / info["fixture"]).write_bytes(parts[name + "/frames.bin"])
    for name, data in parts.items():
        (out / name).write_bytes(data)
    (out / "index.json").write_text(json.dumps(index, indent=2) + "\n", encoding="utf8")
    return index


def compare_targets(out, name, info, replay):
    """Pair the two clocks on identical arrivals, regardless of score eligibility."""
    folder = out / name
    recording = folder / "frames.bin"
    if not info.get("route") or not recording.exists():
        return {}
    rows = trace.frames(recording.read_bytes())[0]
    swaps = [r for r in rows if r["flags"] & trace.SWAPPED]
    proc = subprocess.run([replay, "--targets", recording], text=True, check=True, stdout=subprocess.PIPE)
    pairs = list(csv.DictReader(proc.stdout.splitlines()))
    if len(swaps) != len(pairs):
        raise ValueError("Target comparison missing swaps")
    edges = info["route"]["edges_ns"]
    result = {}
    for r, t in zip(swaps, pairs):
        old, protected = int(t["originalNs"]), int(t["protectedNs"])
        reference = protected if (r["activity"] or 0) & trace.POLICY21 else old
        if int(t["id"]) != r["id"] or r["targetNs"] != reference or protected < old:
            raise ValueError("Unmatched clocks or backwards target")
        ns = r["enqueueNs"]
        if not edges[0] <= ns < edges[3]:
            continue
        key = "scene" if ns < edges[1] else "transition" if ns < edges[2] else "gameplay"
        stats = result.setdefault(key, dict(swaps=0, changed=0, short_before=0, short_after=0,
                                            max_shift_ns=0, added_ns=0, missing=0))
        stats["swaps"] += 1
        stats["missing"] += r["status"] != "shown"
        stats["changed"] += protected != old
        stats["short_before"] += old - r["swapBeginNs"] < 12_000_000
        stats["short_after"] += protected - r["swapBeginNs"] < 12_000_000
        stats["max_shift_ns"] = max(stats["max_shift_ns"], protected - old)
        stats["added_ns"] += protected - old
    (folder / "targets.csv").write_text(proc.stdout, encoding="ascii")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path, help="new private folder")
    parser.add_argument("--compare-targets", type=Path, metavar="REPLAY",
                        help="path to compiled replay_trace for paired request times")
    args = parser.parse_args()
    index = split(args.input, args.out)
    for name, info in index.items():
        print(name, info.get("fixture") or info["reason"])
        if calls := info.get("multi_piece_calls"):
            print(f"  Multi-piece GL calls   ·   0.46 modeled {calls['legacyCalls']:,}   ·   "
                  f"Actual {calls['actualCalls']:,}   ·   Saved {calls['callsSaved']:,}")
    if args.compare_targets:
        print("Requests under 12 ms ahead of recorded swap. Actual display FPS requires device timing.")
        results = {}
        for name, info in index.items():
            try:
                results[name] = compare_targets(args.out, name, info, args.compare_targets.resolve())
            except subprocess.CalledProcessError:
                print(f"{name} skipped because exact replay is unavailable", file=sys.stderr)
                continue
            for phase, stats in results[name].items():
                print(f"{name} {phase}   {stats['short_before']} → {stats['short_after']} of {stats['swaps']}"
                      f"   maximum shift {stats['max_shift_ns']/1e6:.2f} ms")
        (args.out / "targets.json").write_text(json.dumps(results, indent=2) + "\n", encoding="ascii")
    print(f"{sum('fixture' in info for info in index.values())} QA fixtures in {args.out / 'qa'}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, zipfile.BadZipFile, zlib.error, struct.error, NotImplementedError) as exc:
        sys.exit(f"Benchmark split failed: {exc}")
