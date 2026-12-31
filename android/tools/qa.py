#!/usr/bin/env python3
"""Freeze or compare offline scheduling results from a private set of phone runs."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from gameplay_trace import read_capture

ANDROID = Path(__file__).resolve().parents[1]
# Version the experiment independently of the APK. Bump on changes to the model,
# perturbation, or metrics. A new scheduler should still face the old reference.
EXPERIMENT = 1
CASES = [(0, 1)] + [(us, k) for us in (250, 1000, 2000) for k in range(1, 31)]
COMPARE = ("drops", "real_drops", "remaining", "late", "severe", "short", "cut_severe",
           "excess_ns", "cut_excess_ns", "peak_ns", "queue95_ns", "boundary")
# Block regressions in a replay of the original workload. Secondary measures
# and changes seen only under artificial perturbations get a separate review.
BLOCK = ("drops", "real_drops", "severe", "cut_severe", "short", "remaining")


def checked(report):
    counts, cases = report["recorded"], report["trials"]
    if not counts["swaps"] or any(counts[key] != counts["swaps"]
                                   for key in ("due", "target", "decisions")):
        raise ValueError("Historical clock mismatch")
    if counts["evictions"] != counts["checked"] or counts["same"] != counts["checked"]:
        raise ValueError("Historical queue mismatch or unchecked eviction")
    if [(t["us"], t["seed"]) for t in cases] != CASES:
        raise ValueError("Unpaired or missing replay scenarios")
    for trial in cases:
        if (not trial["served"] or trial["served"] + trial["drops"] + trial["remaining"] != counts["pictures"]
                or trial["real_drops"] > trial["drops"] or any(trial[k] < 0 for k in COMPARE)):
            raise ValueError("Inconsistent replay accounting")


def exercise(sources, policy):
    results = {}
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / "replay"
        recording = Path(tmp) / "frames.bin"
        subprocess.run([os.getenv("CXX", "c++"), "-std=c++20", "-O3", "-I", ANDROID/"native",
                        ANDROID/"tools/replay_trace.cpp", "-lEGL", "-o", binary], check=True)
        for src in sources:
            data = read_capture(src)["frames.bin"]
            key = hashlib.sha256(data).hexdigest()
            if key in results:
                raise ValueError("Duplicate recording")
            recording.write_bytes(data)
            proc = subprocess.run([binary, "--bench", str(policy), recording],
                                  stdout=subprocess.PIPE, check=True, text=True)
            stats, *cases = map(json.loads, proc.stdout.splitlines())
            entry = {"recorded": stats, "trials": cases}
            checked(entry)
            results[key] = entry
            print(f"{src.name}   {stats['swaps']:,} clock decisions, {stats['same']} evictions verified,"
                  f" {stats['estimated']} initial phases estimated")
    return {"experiment": EXPERIMENT, "policy": policy, "captures": results}


def compare(base, candidate):
    if base["experiment"] != EXPERIMENT or candidate["experiment"] != EXPERIMENT:
        raise ValueError("Experiment changed. Rebuild both sides with identical metrics.")
    previous, current = base["captures"], candidate["captures"]
    if not current or current.keys() != previous.keys():
        raise ValueError("Changed or missing recordings. Compare the same corpus.")
    issues, review, pairs = [], [], []
    for key, data in current.items():
        ref = previous[key]
        checked(ref)
        checked(data)
        if any(ref["recorded"][k] != data["recorded"][k] for k in ref["recorded"] if k != "policy"):
            raise ValueError("Historical coverage changed")
        runs = list(zip(ref["trials"], data["trials"]))
        pairs.extend(runs)
        a, b = runs[0]
        for k in COMPARE:
            if b[k] > a[k]:
                target = issues if k in BLOCK else review
                target.append(f"{key[:10]} {k} {a[k]} -> {b[k]}")
            # Median of the paired changes in each stress band. Never allow
            # wins on one recording to outweigh systematic losses on another.
            for us in (250, 1000, 2000):
                worse = sum(y[k] > x[k] for x, y in runs if x["us"] == us)
                if worse > 15:
                    review.append(f"{key[:10]} {k} higher in {worse}/30 runs at ±{us} us")
    plain = [(x, y) for x, y in pairs if x["us"] == 0]
    stress = [(x, y) for x, y in pairs if x["us"]]
    summary = {}
    for k in COMPARE:
        op = max if k in ("peak_ns", "queue95_ns") else sum
        summary[k] = (op(x[k] for x, y in plain), op(y[k] for x, y in plain),
                      sum(y[k] < x[k] for x, y in stress), sum(y[k] > x[k] for x, y in stress))
    return issues, review, summary


def display(base, candidate):
    issues, review, summary = compare(base, candidate)
    n = len(candidate['captures'])
    print(f"Fixed-cost simulation, policies 0.{base['policy']} and 0.{candidate['policy']}. "
          f"{n} original workloads and {n*(len(CASES)-1)} paired perturbations.")
    print("Swap starts only. These results cannot establish display FPS.")
    print(f"{'Metric':20} {'reference':>12} {'candidate':>12} {'lower':>8} {'higher':>8}")
    for key, (a, b, lower, higher) in summary.items():
        if key.endswith("_ns"):
            key = key[:-3] + "_ms"
            a, b = f"{a/1e6:.3f}", f"{b/1e6:.3f}"
        print(f"{key:20} {a:>12} {b:>12} {lower:8} {higher:8}")
    for kind, findings in (("BLOCK", issues), ("REVIEW", review)):
        for item in findings:
            print(kind, item)
    if issues or review:
        return 1 if issues else 2
    print("PASS   Historical replay and paired regression checks")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--freeze", type=Path, help="create a new reference, never overwrite one")
    mode.add_argument("--against", type=Path, help="compare against a frozen reference")
    parser.add_argument("--policy", type=int, choices=(*range(15, 20), 21), default=21)
    parser.add_argument("inputs", type=Path, nargs="+", help="TLS trace ZIPs or frames.bin files")
    args = parser.parse_args()
    if args.against:
        reference = json.loads(args.against.read_text())
    report = exercise(args.inputs, args.policy)
    if args.freeze:
        with args.freeze.open("x") as dest:
            json.dump(report, dest, separators=(",", ":"))
        print(f"Saved reference for policy 0.{args.policy}")
        return 0
    return display(reference, report)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError, KeyError, subprocess.CalledProcessError) as exc:
        sys.exit(f"QA failed: {exc}")
