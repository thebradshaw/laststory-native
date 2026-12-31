#!/usr/bin/env python3
"""Inspect a TLS Portable 0.15 through 0.5.2 gameplay capture locally with standard Python 3.

python3 android/tools/gameplay_trace.py --input capture.zip --out trace
Open trace/index.html or import trace/trace.json into a trace event viewer.
The HTML embeds available game thumbnails. Keep captures and reports private.
"""
import argparse
import base64
from collections import deque
import csv
from html import escape
import io
import json
import math
from pathlib import Path
from statistics import median
import struct
import sys
import zipfile
import zlib

MiB = 1024 * 1024
MAX_INPUT = 118 * MiB
SCENE_HEADER = struct.Struct("<8s6IQ24x")
SCENE = struct.Struct("<QQQII")
MAX_SCENES = SCENE_HEADER.size + 200 * (SCENE.size + 320 * 180 * 4)
MOTION_HEADER = struct.Struct("<8s3I4xQI4x3Q")
MOTION_PREFIX = struct.Struct("<QQ8I4f")
MOTION_STRIDE, MOTION_SLOTS = 512, 256
MOTION_FIELDS = "frame key draw owner view tag row vertex flags count score limit width height".split()
MOTION_COLUMNS = MOTION_FIELDS + ["slot", "anomaly", "repaired", "middlePicture", "realPicture"]
DRAW_FIELDS = ("pieces groups legacyCalls actualCalls restartGroups restartPieces restartCalls "
               "restartIndices fallbackGroups fallbackCalls stripPieces fanPieces").split()
DRAW_COLUMNS = DRAW_FIELDS + ["callsSaved", "reductionPct"]
DRAW_HEADER = ("id,gameFrame," + ",".join(DRAW_FIELDS)).encode("ascii")
SIZES = {"frames.bin": 8 * MiB, "scenes.bin": MAX_SCENES, "metadata.txt": 16384,
         "draws.csv": 3 * MiB,
         "weapon.bin": 64 + 120 * 524288,
         "motion.bin": MOTION_HEADER.size + MOTION_SLOTS * MOTION_STRIDE}


def read_capture(path):
    """Only read bounded, named members in memory. Never extract paths."""
    if not path.is_file() or not 4 <= path.stat().st_size <= MAX_INPUT:
        raise ValueError(f"Expected a regular capture file up to {MAX_INPUT // MiB} MiB")
    with path.open("rb") as src:
        if src.read(4) != b"PK\x03\x04":
            if path.stat().st_size > SIZES["frames.bin"]:
                raise ValueError("Oversize frames.bin")
            src.seek(0)
            return {"frames.bin": src.read(SIZES["frames.bin"] + 1)}
        # Android exports simple, single-disk archives without a comment.
        src.seek(-22, 2)
        end, a, b, n0, n1, size, offset, comment = struct.unpack("<4s4H2IH", src.read(22))
        if (end != b"PK\x05\x06" or a or b or comment or n0 != n1 or not 1 <= n1 <= len(SIZES)
                or size > 32768 or offset + size != src.tell() - 22):
            raise ValueError("Expected a TLS gameplay ZIP")
        with zipfile.ZipFile(src) as z:
            parts = {}
            for member in z.infolist():
                name = member.orig_filename
                if name in ("motion.bin", "weapon.bin") and member.file_size != SIZES[name]:
                    raise ValueError(f"Unexpected {name} size")
                if (name not in SIZES or name in parts or member.file_size > SIZES[name]
                        or member.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED)
                        or member.flag_bits & 1):
                    raise ValueError("Unexpected ZIP entry or size")
                with z.open(member) as f:
                    parts[name] = f.read(SIZES[name] + 1)
                if len(parts[name]) != member.file_size:
                    raise ValueError("Truncated ZIP member")
            if "frames.bin" not in parts:
                raise ValueError("Missing frames.bin")
            return parts


def png(rgba, width, height):
    def chunk(name, data):
        return (struct.pack(">I", len(data)) + name + data
                + struct.pack(">I", zlib.crc32(name + data)))
    rgb = bytearray(3 * width * height)
    for c in range(3):
        rgb[c::3] = rgba[c::4]
    scan = width * 3
    pixels = b"".join(b"\0" + rgb[i:i+scan] for i in range(0, len(rgb), scan))
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    image = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(pixels)) + chunk(b"IEND", b"")
    return base64.b64encode(image).decode("ascii")


def decode_scenes(data, ids, session):
    if data is None:
        return []
    if len(data) < SCENE_HEADER.size:
        raise ValueError("Unsupported or incomplete scenes.bin")
    header = SCENE_HEADER.unpack_from(data)
    width, height = header[2:4]
    stride = SCENE.size + width * height * 4
    if ((width, height) not in ((160, 90), (320, 180))
            or len(data) != SCENE_HEADER.size + 200 * stride
            or header != (b"TLSSC015", 1, width, height, 4, 200, stride, session)):
        raise ValueError("Unsupported or incomplete scenes.bin")
    matched = {}
    for offset in range(SCENE_HEADER.size, len(data), stride):
        seq, pid, when, flags, _ = SCENE.unpack_from(data, offset)
        if seq and pid in ids and (seq - 1) % 200 == (offset - SCENE_HEADER.size) // stride:
            matched[ids[pid]] = (flags, png(data[offset+SCENE.size:offset+stride], width, height))
    return [[i, *matched[i]] for i in sorted(matched)]


def decode_motion(data, session, rows):
    """Read the bounded selection of renderer decisions, independent of the timing ring."""
    if len(data) != SIZES["motion.bin"]:
        raise ValueError("Unexpected motion.bin size")
    magic, version, stride, slots, stamp, used, checked, flagged, repaired = MOTION_HEADER.unpack_from(data)
    if (magic, version, stride, slots) != (b"TLSMOT38", 1, MOTION_STRIDE, MOTION_SLOTS):
        raise ValueError("Unsupported motion.bin header")
    if not stamp or stamp != session:
        raise ValueError("motion.bin belongs to a different session")
    if used > slots or flagged > checked or repaired > checked:
        raise ValueError("Invalid motion.bin counts")

    # The retained peaks can predate frames.bin. Only link unique picture IDs
    # for a given game frame and kind. A duplicate makes the link ambiguous.
    pictures = {}
    for r in rows:
        key = (r["gameFrame"], r["kind"])
        pictures[key] = r["id"] if key not in pictures else None
    samples = []
    for slot in range(used):
        offset = MOTION_HEADER.size + slot * stride
        sample = dict(zip(MOTION_FIELDS, MOTION_PREFIX.unpack_from(data, offset)))
        frame = sample["frame"]
        if not frame:
            continue  # The writer clears the frame while replacing a slot.
        if (not all(math.isfinite(sample[k]) and sample[k] >= 0 for k in ("score", "limit"))
                or not all(math.isfinite(sample[k]) and sample[k] > 0 for k in ("width", "height"))):
            raise ValueError(f"Invalid motion.bin measurements in slot {slot}")
        sample.update(slot=slot, anomaly=sample["flags"] & 1, repaired=(sample["flags"] >> 1) & 1,
                      middlePicture=pictures.get((frame, "middle")), realPicture=pictures.get((frame, "real")))
        samples.append(sample)
    samples.sort(key=lambda s: (s["frame"], s["draw"], s["slot"]))
    lines = [f"Motion checks   ·   {checked:,} draws checked   ·   {flagged:,} flagged   ·   {repaired:,} repaired",
             f"Retained {len(samples)} complete samples in motion.csv. The renderer makes these decisions "
             "before rasterization. A flag alone cannot confirm a visible glitch."]
    shared = sum(bool(s["flags"] & 2048) for s in samples)
    rigid = sum(bool(s["flags"] & 4096) for s in samples)
    if shared or rigid:
        lines.append(f"Retained samples only   ·   Shared joint repairs {shared}   ·   Rigid draws {rigid}. "
                     "Repairs also include parts that followed a flagged joint.")
    top = max((s for s in samples if s["anomaly"]), key=lambda s: s["score"], default=None)
    if top:
        lines.append(f"Highest flagged score {top['score']:.6g}   ·   Game frame {top['frame']}   ·   Draw {top['draw']}"
                     + ("   ·   Repaired" if top["repaired"] else ""))
    return samples, "\n".join(lines)


def percentile(values, p):
    """Nearest rank. Retain observed times, including individual outliers."""
    return sorted(values)[max(0, math.ceil(p * len(values)) - 1)] if values else None


def fmt(v):
    return "—" if v is None else f"{v:.2f}"


def ms(end, start):
    return round((end - start) / 1e6, 6) if end > 0 and start > 0 else None


HEADER = struct.Struct("<8s4IQ2IQ80x")
RECORD = struct.Struct("<16Q24I4Q")
CAPACITY = 16384
FIELDS = ("id gameFrame enqueueNs beginNs dueNs targetNs blitEndNs swapBeginNs swapEndNs gpuNs "
          "latchNs displayNs evictNs eglId periodNs refreshNs flags depthAtEnqueue depthAtDequeue "
          "draws links learned fallback shaderMaxUs cut behind matched refused byPlace width height segment "
          "loose ghosts pairLeap tagFar tagNew midCpuUs gameQueueUs gameIdleUs "
          "anchorNs latencyNs rendererUs intervalNs").split()
MIDDLE, EVICTED, SWAPPED, SCHEDULED, INVALID, THUMB, ADAPTIVE, FAILED, MARK = (1 << i for i in range(9))
PACING16, SPACING_GUARD, REPHASE = 512, 1024, 2048
GPU_POLICY, EARLY_FLUSH, PRESSURE_SKIP = 4096, 8192, 16384
FENCE_POLL, FENCE_PENDING, HIGH_PRIORITY, GPU_BACKLOG = 32768, 65536, 131072, 262144
ACTIVITIES = ("THP decode", "Event manager update", "Title update", "Loading notice requested",
              "Blocking DVD request", "Camp UI drawn", "Black mask", "Movie task update")
POLICY18, CUT_ADJUSTED, NEXT_REFRESH = 256, 512, 1024
POLICY19, MIDPOINT_SHIFT = 2048, 4096
POLICY21, EXTENDED_TARGET, EGL_INVALID = 8192, 16384, 32768
SAMPLED, FOREGROUND, ACCELERATED, ELIGIBLE, FIELD_MODE, CINEMATIC, STEADY_CLOCK = 1, 2, 4, 8, 16, 32, 64
PACKED = (("depthAtEnqueue", "activity", 16), ("depthAtDequeue", "texWaitUs", 16),
          ("width", "storageUs", 16), ("height", "uploadUs", 16), ("rendererUs", "uploadKiB", 32))


def activity_names(bits):
    return [name for i, name in enumerate(ACTIVITIES) if bits & (1 << i)]


def texture_ms(micros):
    return "65.535+ ms" if micros == 65535 else f"{micros / 1000:.2f} ms"


def frames(data):
    if len(data) != HEADER.size + CAPACITY * RECORD.size:
        raise ValueError("Unexpected frames.bin size")
    magic, version, header, stride, count, last, options, graphics, session = HEADER.unpack_from(data)
    if version not in (1, 2) or (magic, header, stride, count) != (b"TLSFRM15", HEADER.size, RECORD.size, CAPACITY):
        raise ValueError("Unsupported frames.bin format")
    # EV22 reserves the high bits of three counters. Check the header
    # tag, since older v2 files use those same offsets for full counters.
    guest = version == 2 and data[48:52] == b"EV22"
    cadence = guest and data[56:60] == b"C051"
    extended = cadence and data[60:64] == b"M052"
    rows = []
    for pid in range(max(1, last - CAPACITY + 1), last + 1):
        slot = (pid - 1) % CAPACITY
        values = RECORD.unpack_from(data, header + stride * slot)
        if values[0] != pid or not values[2]:
            continue  # Empty or incomplete slot. Do not bridge it in the timeline.
        row = dict(zip(FIELDS, values))
        # Keep the v1 values intact. The v2 wire format retains the same
        # offsets, packing texture counters and activity into high bits.
        for key, extra, shift in PACKED:
            row[extra] = None
            if version == 2:
                row[extra], row[key] = divmod(row[key], 1 << shift)
        row.update(guestFlags=None, eventId=None, streamed=None)
        if cadence:
            extra, row["intervalNs"] = divmod(row["intervalNs"], 1 << 32)
            offset = extra & 0xffffff
            units = (extra >> 24) & 127
            if extended:
                # Intervals never exceed 500 ms. M052 uses two spare bits.
                if row["intervalNs"] & (1 << 31):
                    units = 128
                row["viFallback"] = bool(row["intervalNs"] & (1 << 30))
                row["intervalNs"] &= (1 << 29) - 1
            row.update(targetShiftNs=offset - 8_000_000 if offset else None,
                       cushionUs=units * 125, highRateHint=bool(extra >> 31))
        if guest:
            lo, row["links"] = divmod(row["links"], 1 << 16)
            hi, row["learned"] = divmod(row["learned"], 1 << 16)
            flags, row["fallback"] = divmod(row["fallback"], 1 << 24)
            stream, row["uploadKiB"] = divmod(row["uploadKiB"], 1 << 31)
            row["streamed"] = bool(stream)
            if flags & SAMPLED:
                row["guestFlags"] = flags
                if flags & FOREGROUND:
                    row["eventId"] = lo | (hi << 16)
        f = row["flags"]
        row["mark"] = bool(f & MARK)
        row["kind"] = "middle" if f & MIDDLE else "real"
        row["status"] = ("evicted" if f & EVICTED else "failed" if f & FAILED else
                         "invalid" if f & INVALID else "shown" if row["displayNs"] and f & SWAPPED else
                         "unobserved" if f & SWAPPED else "pending")
        rows.append(row)
    if not rows:
        raise ValueError("No enqueued pictures. Play with dedicated presentation and trace recording on.")
    textures = version == 2 or any(r["flags"] & GPU_POLICY or r["flags"] >> 19 for r in rows)
    for r in rows:
        r["allocations"] = (r["flags"] >> 19) & 63 if textures else None
        r["uploadBlocks"] = r["flags"] >> 25 if textures else None
    return rows, options, graphics, session


def attach_draws(data, rows):
    """Attach 0.47 multi-piece call deltas by picture ID, allowing gaps after interrupted writes."""
    stream = io.BytesIO(data)
    if len(data) > SIZES["draws.csv"] or stream.readline().rstrip(b"\r\n") != DRAW_HEADER:
        raise ValueError("Unexpected draws.csv header or size")
    by_id = {r["id"]: r for r in rows}
    # Keep columns in the same order for every frames.csv and HTML row.
    missing = dict.fromkeys(DRAW_COLUMNS)
    for r in rows:
        r.update(missing)
    previous = 0
    for number, line in enumerate(stream, 1):
        if number > CAPACITY or len(line) > 175:
            raise ValueError("Oversized draws.csv")
        fields = line.rstrip(b"\r\n").split(b",")
        if len(fields) != 2 + len(DRAW_FIELDS) or any(not v.isdigit() for v in fields):
            raise ValueError("Expected unsigned integer columns in draws.csv")
        pid, game, *values = map(int, fields)
        r = by_id.get(pid)
        if r is None or pid <= previous or game != r["gameFrame"] or max(values) > 0xffffffff:
            raise ValueError("Invalid or mismatched draws.csv record")
        previous = pid
        r.update(zip(DRAW_FIELDS, values))
        before, actual = r["legacyCalls"], r["actualCalls"]
        if not (r["groups"] <= actual <= before <= r["pieces"]
                and r["restartGroups"] <= r["restartCalls"] <= r["restartPieces"] <= r["pieces"]
                and before - actual == r["restartPieces"] - r["restartCalls"]):
            raise ValueError("Inconsistent draws.csv counters")
        r["callsSaved"] = before - actual
        r["reductionPct"] = round(100 * r["callsSaved"] / before, 3) if before else None
    if not previous:
        raise ValueError("Empty draws.csv")


def draw_totals(rows):
    samples = [r for r in rows if r.get("actualCalls") is not None]
    if not samples:
        return None
    totals = {k: sum(r[k] for r in samples) for k in [*DRAW_FIELDS, "callsSaved"]}
    before = totals["legacyCalls"]
    totals["pictures"] = len(samples)
    totals["reductionPct"] = round(100 * totals["callsSaved"] / before, 3) if before else None
    return totals


def measure(rows):
    previous = last_swap = last_shown = None
    span = 0
    uncertain = False
    for r in rows:
        connected = previous and previous["id"] + 1 == r["id"] and previous["segment"] == r["segment"]
        if not connected:
            span += 1
            previous = last_swap = last_shown = None
            uncertain = False
        r["arriveMs"] = ms(r["enqueueNs"], previous["enqueueNs"]) if previous else None
        r["queueMs"] = ms(r["beginNs"] or r["evictNs"], r["enqueueNs"])
        r["lateMs"] = ms(r["beginNs"], r["dueNs"])
        if r["lateMs"] is not None:
            r["lateMs"] = max(0, r["lateMs"])
        r["blitMs"] = ms(r["blitEndNs"], r["beginNs"])
        r["swapMs"] = ms(r["swapEndNs"], r["swapBeginNs"])
        r["priorSwapMs"] = last_swap["swapMs"] if last_swap else None
        r["swapVsPriorGpuMs"] = r["priorFencePending"] = None
        if last_swap and r["flags"] & SWAPPED:
            r["swapVsPriorGpuMs"] = ms(r["swapEndNs"], last_swap["gpuNs"])
            if last_swap["flags"] & FENCE_POLL:
                r["priorFencePending"] = bool(last_swap["flags"] & FENCE_PENDING)
        r["gpuLeadMs"] = ms(r["displayNs"], r["gpuNs"])
        r["latchLeadMs"] = ms(r["displayNs"], r["latchNs"])
        r["targetErrorMs"] = ms(r["displayNs"], r["targetNs"]) if r["flags"] & SCHEDULED else None
        r["gapMs"] = r["uncertainMs"] = r["advance"] = None
        r["normalJump"] = False
        r["pairSkip"] = r["discontinuity"] = False
        r["spacingMs"] = r["nextSwapMs"] = None
        if r["flags"] & SWAPPED:
            if last_swap:
                delta = ms(r["swapBeginNs"], last_swap["swapBeginNs"])
                if delta is not None and 0 < delta <= 500:
                    r["spacingMs"] = last_swap["nextSwapMs"] = delta
            last_swap = r
        elif r["status"] != "evicted":
            last_swap = None
        if r["status"] == "shown":
            if last_shown:
                gap = ms(r["displayNs"], last_shown["displayNs"])
                if not 0 < gap <= 500:
                    r["discontinuity"] = True
                    span += 1
                elif uncertain:
                    r["uncertainMs"] = gap
                else:
                    r["gapMs"] = gap
                    # Each game update has two nominal picture slots. The
                    # interpolated picture belongs just before its real one.
                    step = 2 * (r["gameFrame"] - last_shown["gameFrame"])
                    step += int(last_shown["kind"] == "middle") - int(r["kind"] == "middle")
                    if step > 0:
                        r["advance"] = step
                        r["normalJump"] = step > 1 and 12.5 <= gap <= 20.833333
                    r["pairSkip"] = r["kind"] == last_shown["kind"] == "real"
            last_shown = r
            uncertain = False
        elif r["status"] != "evicted":
            uncertain = True
        r["invalidRun"] = 0
        r["span"] = span
        r["guestEdge"] = ""
        if previous and previous["span"] == span and previous["guestFlags"] and r["guestFlags"]:
            edge = []
            a, b = previous["eventId"], r["eventId"]
            if a != b:
                if a is not None:
                    edge.append("Event end")
                if b is not None:
                    edge.append("Event start")
            if (r["guestFlags"] ^ previous["guestFlags"]) & ACCELERATED:
                edge.append("Fast-forward start" if r["guestFlags"] & ACCELERATED else "Fast-forward end")
            r["guestEdge"] = " / ".join(edge)
        previous = r
    # Compare only adjacent enqueues. A missing or evicted successor does
    # not establish the timing of a transition to a later displayed frame.
    for i, r in enumerate(rows):
        r["afterCutMs"] = None
        if r["cut"] and r["status"] == "shown" and i+1 < len(rows) and rows[i+1]["span"] == r["span"]:
            r["afterCutMs"] = rows[i+1]["gapMs"]
        # At 120 Hz a 3:1 or 1:3 refresh pattern averages 60 fps yet
        # neither interval need exceed 25 ms. Count each interval once.
        r["unevenPair"] = None
        if i and not rows[i-1]["unevenPair"]:
            left = rows[i-1]
            if (r["span"] == left["span"] and r["gapMs"] and left["gapMs"] and
                    all(8_000_000 <= a["refreshNs"] <= 8_700_000 for a in (left, r))):
                ticks = [a["gapMs"] * 1e6 / a["refreshNs"] for a in (left, r)]
                short, long = sorted(ticks)
                if abs(short-1) <= .15 and abs(long-3) <= .15:
                    left["unevenPair"] = "long-short" if ticks[0] > ticks[1] else "short-long"
                    r["unevenPair"] = "end"
    # Only count a missing midpoint if both adjacent real pictures have
    # display times. uncertainMs already rejects ID gaps, segment boundaries,
    # time regressions and pauses. No inference about the unobserved picture.
    streak, last = 0, -3
    for i in range(1, len(rows) - 1):
        left, mid, right = rows[i-1:i+2]
        if (mid["kind"] == "middle" and mid["status"] == "invalid" and mid["flags"] & SWAPPED
                and left["kind"] == right["kind"] == "real" and left["status"] == "shown"
                and right["uncertainMs"] is not None and left["id"] + 2 == right["id"]
                and left["segment"] == right["segment"]):
            streak = streak + 1 if i == last + 2 else 1
            last = i
            if streak >= 3:
                # Store the first invalid ID on each run member, including
                # intervening and closing real pictures, for direct lookup.
                start = i - 2 * (streak - 1)
                for j in range(start if streak == 3 else i, i+2):
                    rows[j]["invalidRun"] = rows[start]["id"]


def missing_runs(rows):
    runs = {}
    for i, r in enumerate(rows):
        first = r["invalidRun"]
        if first and r["kind"] == "middle":
            summary = runs.setdefault(first, {"index":i, "n":0, "twice":0, "ms":0})
            span = rows[i+1]["uncertainMs"]
            # Count approximate 2:1 cadence against a nominal or measured
            # output period. Real timestamps alone cannot prove a drop.
            period = (r["periodNs"] or 16_666_667) / 1e6
            summary["twice"] += abs(span - 2*period) <= 2
            summary["ms"] += span
            summary["n"] += 1
    return runs


def hold_clusters(rows):
    """Group confirmed holds by display time. Unknown spans never add a hold."""
    groups = []
    for i, r in enumerate(rows):
        if (r["gapMs"] or 0) <= 25:
            continue
        if not groups or r["span"] != rows[groups[-1][-1]]["span"] or (
                r["displayNs"] - rows[groups[-1][-1]]["displayNs"] > 250_000_000):
            groups.append([])
        groups[-1].append(i)
    clusters = {}
    for indices in groups:
        if len(indices) < 2:
            continue
        first, last = indices[0], indices[-1]
        peak = max(indices, key=lambda i: rows[i]["gapMs"])
        window = rows[first:last+1]
        clusters[peak] = dict(first=first, last=last, holds=len(indices),
                              ms=ms(rows[last]["displayNs"], rows[first]["displayNs"]) + rows[first]["gapMs"],
                              excess=sum(rows[i]["gapMs"] - 1000/60 for i in indices),
                              unknown=sum(r["uncertainMs"] is not None for r in window),
                              jumps=sum(r["normalJump"] for r in window))
    return clusters


def by_cut(rows, i):
    """A detected cut or its immediate, measured successor in the same span."""
    return bool(rows[i]["cut"] or (i and rows[i-1]["afterCutMs"] is not None))


def _mark_intervals(rows, start_s, end_s):
    """Rolling windows of display endpoints in (mark + start, mark + end]."""
    out, window, maxima = {}, deque(), deque()
    cursor = count = jumps = unknown = cuts = 0
    span = None
    for i, mark in enumerate(rows):
        if mark["span"] != span:
            span = mark["span"]
            window.clear()
            maxima.clear()
            cursor, count, jumps, unknown, cuts = i, 0, 0, 0, 0
        if not mark["mark"]:
            continue
        start = mark["enqueueNs"] + start_s * 1_000_000_000
        end = mark["enqueueNs"] + end_s * 1_000_000_000
        # A picture already in flight at mark time may be displayed later.
        # Follow display time across that boundary, never across a pause.
        while cursor < len(rows) and rows[cursor]["span"] == span and (
                rows[cursor]["status"] != "shown" or rows[cursor]["displayNs"] <= end):
            r = rows[cursor]
            if r["gapMs"] is not None or r["uncertainMs"] is not None:
                window.append(cursor)
                if r["gapMs"] is not None:
                    while maxima and rows[maxima[-1]]["gapMs"] < r["gapMs"]:
                        maxima.pop()
                    maxima.append(cursor)
                    count += r["gapMs"] > 25
                    cuts += r["gapMs"] > 25 and by_cut(rows, cursor)
                    jumps += r["normalJump"]
                else:
                    unknown += 1
            cursor += 1
        while window and rows[window[0]]["displayNs"] <= start:
            old = window.popleft()
            r = rows[old]
            if maxima and old == maxima[0]:
                maxima.popleft()
            count -= (r["gapMs"] or 0) > 25
            cuts -= (r["gapMs"] or 0) > 25 and by_cut(rows, old)
            jumps -= r["normalJump"]
            unknown -= r["uncertainMs"] is not None
        peak = maxima[0] if maxima else None
        out[i] = dict(known=len(window)-unknown, unknown=unknown, holds=count, jumps=jumps, cutHolds=cuts,
                      peak=peak, worst=rows[peak]["gapMs"] if peak is not None else None,
                      first=window[0] if window else i, last=window[-1] if window else i)
    return out


def quantity(n, noun):
    return f"{n} {noun}" + ("" if n == 1 else "s")


def mark_windows(rows):
    """Keep delayed reactions separate from events which followed the tap."""
    before = _mark_intervals(rows, -3, 0)
    after = _mark_intervals(rows, 0, 1)
    for i, win in before.items():
        win["after"] = after[i]
        for label, part in (("3 s before", win), ("1 s after", after[i])):
            notes = [label, f"{quantity(part['holds'], 'hold')} in {part['known']} known intervals",
                     f"{quantity(part['jumps'], 'jump')} at normal intervals",
                     quantity(part["unknown"], "uncertain span")]
            if part["known"]:
                notes.append(f"Worst {fmt(part['worst'])} ms")
            if part["holds"]:
                r = rows[part["peak"]]
                offset = (r["displayNs"] - rows[i]["enqueueNs"]) / 1e9
                notes.append(f"#{r['id']} ({offset:+.2f} s)")
                if state := guest_label(r):
                    notes.append(state)
                if part["cutHolds"]:
                    notes.append(f"{quantity(part['cutHolds'], 'hold')} at a camera cut or the next picture")
            part["summary"] = " · ".join(notes)
    return before


def guest_label(r):
    flags = r["guestFlags"]
    if flags is None:
        return ""
    labels = []
    if r["eventId"] is not None:
        labels.append(f"Event {r['eventId']:08X}")
    if flags & ACCELERATED:
        labels.append("Fast-forward")
    if flags & CINEMATIC:
        labels.append("Cinematic mode")
    if flags & FIELD_MODE:
        labels.append("Field mode")
    if r["guestEdge"]:
        labels.append(r["guestEdge"])
    return " · ".join(labels)


def guest_summary(rows):
    """Only display-backed gaps count. Windows follow guest sample times."""
    sampled = [r for r in rows if r["guestFlags"]]
    if not sampled:
        return []
    lines = ["Guest state at enqueue · game updates can lead the pictures on screen."]
    def metrics(name, selected):
        gaps = [r["gapMs"] for r in selected if r["gapMs"] is not None]
        lines.append(f"{name} · Known intervals {len(gaps):,} · {sum(g > 25 for g in gaps)} over 25 ms"
                     f" · worst {fmt(max(gaps, default=None))} ms")
    steady = sum(bool(r["guestFlags"] & STEADY_CLOCK) for r in sampled)
    if steady:
        lines.append(f"Drift compensation · {steady} pictures")
        if "viFallback" in sampled[0]:
            fallback = sum(r["viFallback"] for r in sampled)
            lines.append(f"Guest VI fallback during compensation · {fallback} of {steady} pictures")
    if "targetShiftNs" in sampled[0]:
        aligned = sum(r["targetShiftNs"] is not None for r in sampled)
        lead = max(r["cushionUs"] for r in sampled) / 1000
        votes = sum(r["highRateHint"] for r in sampled)
        lines.append(f"Display targets · {aligned} aligned · Peak buffer {lead:.2f} ms"
                     f" · High-rate request active on {votes} pictures")
    metrics("Field mode", [r for r in sampled if r["guestFlags"] & FIELD_MODE])
    metrics("Foreground without fast-forward", [r for r in sampled if r["eventId"] is not None
                                               and not r["guestFlags"] & ACCELERATED])
    metrics("Fast-forward", [r for r in sampled if r["guestFlags"] & ACCELERATED])
    # Merge overlapping edge windows within each class. Do not infer a
    # start from the beginning of a wrapped ring or a resumed surface.
    for name in ("Event start", "Event end", "Fast-forward start", "Fast-forward end"):
        edges = [r for r in sampled if name in r["guestEdge"]]
        if not edges:
            continue
        around = []
        j = 0
        for r in sampled:
            while j < len(edges) and (edges[j]["span"] < r["span"] or
                    (edges[j]["span"] == r["span"] and edges[j]["enqueueNs"] < r["enqueueNs"] - 250_000_000)):
                j += 1
            if j < len(edges) and edges[j]["span"] == r["span"] and edges[j]["enqueueNs"] <= r["enqueueNs"] + 250_000_000:
                around.append(r)
        metrics(f"{name} ({len(edges)}) ±250 ms", around)
    lines.append("Windows overlap across categories. Each interval uses its ending picture.")
    return lines


def observations(rows, i):
    """Describe only nearby facts. Intervals, submission and render costs can overlap."""
    r = rows[i]
    window = [a for a in rows[max(0, i-6):i+1] if a["span"] == r["span"]]
    notes = []
    for field, label in [("evicted", "evictions"), ("cut", "cuts"), ("behind", "behind"),
                         ("links", "links"), ("learned", "learned"), ("fallback", "fallback draws"),
                         ("refused", "refused matches")]:
        value = sum((a["status"] == "evicted") if field == "evicted" else a[field] for a in window)
        if value:
            notes.append(f"{label} {value}")
    for field, name in (("swapMs", "swap"), ("lateMs", "late"), ("blitMs", "blit")):
        peak = max(a[field] or 0 for a in window)
        if peak >= 8:
            notes.append(f"{name} {peak:.2f} ms")
    if max(a["shaderMaxUs"] for a in window) >= 1000:
        notes.append(f"shader {max(a['shaderMaxUs'] for a in window)/1000:.2f} ms")
    if totals := draw_totals(window):
        notes.append(f"multi-piece calls {totals['actualCalls']:,} of {totals['legacyCalls']:,} modeled")
    stores = max(a["allocations"] or 0 for a in window)
    if stores:
        notes.append(f"peak allocations {stores}" + ("+" if stores == 63 else ""))
    if r["activity"] is not None:
        kib = max(a["uploadKiB"] for a in window)
        if kib:
            notes.append(f"peak upload {kib:,} KiB")
        for key, name in (("texWaitUs", "texture wait"), ("storageUs", "storage"), ("uploadUs", "upload")):
            peak = max(a[key] for a in window)
            if peak >= 1000:
                notes.append(f"{name} {texture_ms(peak)}")
        bits = 0
        for a in window:
            bits |= a["activity"]
        notes.extend(activity_names(bits))
        if label := guest_label(r):
            notes.append(label)
        if any(a["streamed"] for a in window):
            notes.append("Streamed texture upload")
    else:
        blocks = max(a["uploadBlocks"] or 0 for a in window)
        if blocks:
            notes.append("peak upload " + (">15.75" if blocks == 127 else f"≤{blocks/8:g}") + " MiB")
    if r["pairSkip"]:
        notes.append("consecutive real pictures")
    return " · ".join(notes) or "No flagged events nearby"


def hold_cost(intervals):
    """Excess time in intervals over 25 ms, per minute of known display time.
    Use the observed median to follow the panel oscillator, bounded by the
    ordinary 60 Hz band so a sparse or stalled sample cannot hide its cost.
    """
    if not intervals:
        return None
    base = median(intervals)
    if not 12.5 <= base <= 20.833333:
        base = 1000/60
    return 60_000 * sum(g - base for g in intervals if g > 25) / sum(intervals)


def report(rows, scenes, title="TLS"):
    values = lambda k: [r[k] for r in rows if r[k] is not None]
    count = lambda k: sum(r[k] for r in rows)
    status = lambda s: sum(r["status"] == s for r in rows)
    ts = values("gapMs")
    long = [i for i, r in enumerate(rows) if (r["gapMs"] or 0) > 25]
    long.sort(key=lambda i: -rows[i]["gapMs"])
    lost = [v for v in values("uncertainMs") if v > 25]
    stable = sum(12.5 <= g <= 20.833333 for g in ts)
    def pct(n):
        return f"{100*n/len(ts):.2f}%" if ts else "—"
    elapsed = sum(ts)/1000
    runs = missing_runs(rows)
    invalid_middle = sum(r["status"] == "invalid" and r["kind"] == "middle" for r in rows)
    lines = [
        f"{title}   /   Gameplay trace",
        f"{len(rows):,} pictures from #{rows[0]['id']} to #{rows[-1]['id']}   ·   "
        f"{quantity(len(set(r['segment'] for r in rows)), 'segment')}   ·   {len(scenes)} game thumbnails",
        f"Known screen intervals {len(ts):,} ({elapsed:.2f} s)   ·   "
        f"Within 25% of 60 Hz {stable:,} ({pct(stable)})   ·   "
        f"Gaps over 25 ms {len(long)} ({pct(len(long))})",
        f"Excess hold time {fmt(hold_cost(ts))} ms per known minute   ·   Time above the median interval in holds over 25 ms",
        f"Invalid display timestamps {status('invalid')} ({invalid_middle} middle)   ·   "
        f"Swaps without a result {status('unobserved')}   ·   "
        f"Spans across missing samples {len(values('uncertainMs'))} ({len(lost)} over 25 ms)   ·   "
        f"Discontinuities {count('discontinuity')}",
        f"Queue evictions {status('evicted')}   ·   Failed swaps {status('failed')}   ·   "
        f"Pending {status('pending')}   ·   Peak queued {max(values('depthAtEnqueue'))}",
        f"Real pictures {sum(r['kind']=='real' for r in rows):,}   ·   Middle pictures "
        f"{sum(r['kind']=='middle' for r in rows):,}   ·   Consecutive real display pairs {count('pairSkip')}",
        f"Cuts {count('cut')}   ·   Behind {count('behind')}   ·   Draws {count('draws'):,}   ·   "
        f"Links {count('links')}   ·   New shaders {count('learned')}   ·   Fallback draws {count('fallback'):,}",
        f"Matched {count('matched'):,}   ·   Refused {count('refused'):,}   ·   By place {count('byPlace'):,}",
        f"Loose {count('loose'):,}   ·   Ghosts {count('ghosts'):,}   ·   Pair leaps {count('pairLeap'):,}   ·   "
        f"Far tags {count('tagFar'):,}   ·   New tags {count('tagNew'):,}",
    ]
    if calls := draw_totals(rows):
        peak = max(rows, key=lambda r: r["legacyCalls"] if r["legacyCalls"] is not None else -1)
        reduction = f" ({calls['reductionPct']:.1f}%)" if calls["legacyCalls"] else ""
        lines += [
            f"Multi-piece GL calls   ·   {calls['pictures']:,}/{len(rows):,} pictures   ·   "
            f"0.46 modeled {calls['legacyCalls']:,}   ·   Actual {calls['actualCalls']:,}   ·   "
            f"Saved {calls['callsSaved']:,}{reduction}",
            f"Primitive restart   ·   {calls['restartPieces']:,} pieces in {calls['restartGroups']:,} groups"
            f"   ·   {calls['restartCalls']:,} calls   ·   Individual fallback calls {calls['fallbackCalls']:,}",
            f"Peak modeled calls at #{peak['id']} (game frame {peak['gameFrame']})   ·   "
            f"{peak['legacyCalls']:,} modeled → {peak['actualCalls']:,} actual",
            "Counts cover multi-piece groups since the previous enqueue. Both passes can count toward the first picture.",
            "The model uses this run's geometry and settings. Check display gaps separately to assess frame pacing.",
        ]
    if rows[0]["id"] > 1:
        lines.append(f"Partial recording   ·   The first {rows[0]['id']-1:,} pictures are outside this trace.")
    if ts:
        longest = current = 0
        for r in rows:
            if r["advance"] == 1 and abs(r["gapMs"] - 1000/60) <= 0.5:
                current += 1
                longest = max(longest, current)
            else:
                current = 0
        lines.append(f"Longest uninterrupted sequence at 60 Hz within ±0.5 ms   ·   {longest:,} one-step intervals")
    rolling = {i: flags for i, flags, _ in scenes if flags & 8}
    if rolling:
        tail = sum(bool(flags & 4) for flags in rolling.values())
        complete = 0
        for i in rolling:
            if i - 1 not in rolling or i + 1 not in rolling:
                continue
            a, b, c = rows[i-1:i+2]
            if (a["span"] == b["span"] == c["span"] and a["id"]+2 == b["id"]+1 == c["id"]
                    and a["kind"] == c["kind"] == "real" and b["kind"] == "middle"
                    and a["gameFrame"]+1 == b["gameFrame"] == c["gameFrame"]):
                complete += 1
        lines.append(f"Rolling capture   ·   {len(rolling)-tail} buffered images   ·   {tail} in the tail"
                     f"   ·   Midpoints with both real images {complete}")
    lines.append(f"Normal display intervals advancing multiple picture slots {count('normalJump'):,}")
    cuts = [r for r in rows if r["cut"]]
    if cuts:
        after = values("afterCutMs")
        lines += [f"First interval after a camera cut   ·   {len(after)}/{len(cuts)} measured"
                  f"   ·   {sum(g > 25 for g in after)} over 25 ms   ·   {sum(g > 42 for g in after)} over 42 ms",
                  "A camera jump can suppress one midpoint. A single 33 ms interval can be intentional."]
    if rows[0]["allocations"] is not None:
        peak = max(values("allocations"))
        lines.append(f"Peak texture allocations {peak}" + ("+" if peak == 63 else "") + " per picture")
        if rows[0]["activity"] is not None:
            lines[-1] += f"   ·   Peak upload {max(values('uploadKiB')):,} KiB"
            lines.append(f"Peak host time per picture   ·   Texture wait {texture_ms(max(values('texWaitUs')))}"
                         f"   ·   Storage {texture_ms(max(values('storageUs')))}   ·   Upload {texture_ms(max(values('uploadUs')))}")
            if rows[0]["streamed"] is not None:
                lines.append(f"Pictures with streamed texture uploads {count('streamed'):,}")
            lines += guest_summary(rows) or [
                "Activity covers the time since the previous enqueue. It cannot confirm a cutscene or fast-forward."]
            lines.append("   ·   ".join(f"{name} {sum(bool(r['activity'] & (1 << i)) for r in rows):,}"
                                       for i, name in enumerate(ACTIVITIES)))
            lines.append(f"Cut timing adjusted on {sum(bool(r['activity'] & CUT_ADJUSTED) for r in rows)} pictures"
                         f"   ·   120 Hz latch changes {sum(bool(r['activity'] & NEXT_REFRESH) for r in rows)}")
            if any(r["activity"] & POLICY21 for r in rows):
                protected = [r for r in rows if r["activity"] & EXTENDED_TARGET]
                lines.append(f"Short display prediction · {len(protected):,} targets extended"
                             f" · {sum(r['status']=='invalid' for r in protected):,} missing display timestamps on these pictures")
            if any(r["activity"] & EGL_INVALID for r in rows):
                lines.append(f"EGL explicitly reported no presentation for {sum(bool(r['activity'] & EGL_INVALID) for r in rows):,} pictures")
            if any(r["activity"] & POLICY19 for r in rows):
                lines.append(f"Late midpoint timing adjustments {sum(bool(r['activity'] & MIDPOINT_SHIFT) for r in rows)}")
        else:
            units = max(values("uploadBlocks"))
            lines[-1] += "   ·   Peak upload " + (">15.75" if units == 127 else f"≤{units/8:g}") + " MiB"
    if any(8_000_000 <= r["refreshNs"] <= 8_700_000 for r in rows):
        lines.append(f"Uneven pairs at 120 Hz   ·   {sum(r['unevenPair']=='long-short' for r in rows)} long then short"
                     f"   ·   {sum(r['unevenPair']=='short-long' for r in rows)} short then long"
                     "   ·   Nonoverlapping three- and one-refresh intervals")
    long_swaps = [r for r in rows if r["flags"] & SWAPPED and (r["swapMs"] or 0) > 25]
    if long_swaps:
        offsets = [r["swapVsPriorGpuMs"] for r in long_swaps if r["swapVsPriorGpuMs"] is not None]
        lines.append(f"Swaps over 25 ms {len(long_swaps)}   ·   {sum(abs(v) <= 1 for v in offsets)}/{len(offsets)} "
                     f"timed returns within 1 ms of prior GPU completion   ·   Unknown {len(long_swaps)-len(offsets)}")
    if any(r["flags"] & PACING16 for r in rows):
        for version, floor in (("0.16", "15"), ("0.17", "15.5"), ("0.18", "15.5"), ("0.19", "15.5"), ("0.21", "15.5")):
            policy = [r for r in rows if r["flags"] & PACING16 and
                      ("0.21" if (r["activity"] or 0) & POLICY21 else
                       "0.19" if (r["activity"] or 0) & POLICY19 else
                       "0.18" if (r["activity"] or 0) & POLICY18 else
                       "0.17" if r["flags"] & GPU_POLICY else "0.16") == version]
            if policy:
                guards = sum(bool(r["flags"] & SPACING_GUARD) for r in policy)
                resets = sum(bool(r["flags"] & REPHASE) for r in policy)
                lines.append(f"{version} pacing   ·   {floor} ms spacing guard applied {guards:,}   ·   Queue rephased {resets:,}")
    def flagged(flag):
        return sum(bool(r["flags"] & flag) for r in rows)
    def game_count(flag):
        return len({(r["span"], r["gameFrame"]) for r in rows if r["flags"] & flag})
    if rows[0]["allocations"] is not None or any(r["flags"] & (FENCE_POLL | GPU_BACKLOG) for r in rows):
        lines += [f"GPU policy active on {flagged(GPU_POLICY):,} pictures   ·   Game frames flushed early {game_count(EARLY_FLUSH):,}"
                  f"   ·   Midpoints skipped for GPU pressure {flagged(PRESSURE_SKIP):,}",
                  f"Write fences pending at dequeue {flagged(FENCE_PENDING):,} of {flagged(FENCE_POLL):,} polls"
                  f"   ·   High priority confirmed on {flagged(HIGH_PRIORITY):,} pictures"
                  f"   ·   Two or more GPU frames outstanding before replay on {game_count(GPU_BACKLOG):,} game frames"]
        if long_swaps:
            known = [r["priorFencePending"] for r in long_swaps if r["priorFencePending"] is not None]
            lines.append(f"Prior write fence at dequeue for swaps over 25 ms   ·   {sum(known)} pending"
                         f"   ·   {len(known)-sum(known)} ready   ·   {len(long_swaps)-len(known)} unknown")
    lines += ["", "Time from interpolated submission to the next swap start"]
    for state in ("invalid", "shown"):
        spacing = [r["nextSwapMs"] for r in rows if r["kind"] == "middle"
                   and r["status"] == state and r["nextSwapMs"] is not None]
        if spacing:
            label = "Invalid" if state == "invalid" else "Valid"
            lines.append(f"{label} display timestamp   ·   {sum(t < 11 for t in spacing):,}/{len(spacing):,} under 11 ms"
                         f"   ·   Median {fmt(percentile(spacing, .5))} ms")
    lines += ["", "Milliseconds           p50        p95        p99        Max"]
    for field, label in (("gapMs", "Display"), ("arriveMs", "Enqueue spacing"), ("queueMs", "Queue age"),
                         ("spacingMs", "Swap spacing"), ("swapMs", "Window swap"), ("blitMs", "Blit submission"),
                         ("lateMs", "Late start"), ("gpuLeadMs", "GPU lead"), ("latchLeadMs", "Latch lead")):
        vals = values(field)
        lines.append(label.ljust(16) + "".join(fmt(percentile(vals, p)).rjust(11) for p in (.5, .95, .99, 1)))
    for field, label in (("rendererUs", "Render"), ("midCpuUs", "Midpoint CPU"),
                         ("gameQueueUs", "Game queued"), ("gameIdleUs", "Game idle")):
        # Renderer wall time is shared by a game frame's real and middle pictures.
        if field == "rendererUs":
            vals = [v / 1000 for v in {(r["segment"], r["gameFrame"]): r[field] for r in rows if r[field]}.values()]
        else:
            vals = [v / 1000 for v in values(field) if v]
        lines.append(label.ljust(16) + "".join(fmt(percentile(vals, p)).rjust(11) for p in (.5, .95, .99, 1)))
    def describe(first):
        run = runs[first]
        return (f"#{first}  {run['n']} invalid midpoints over {run['ms']/1000:.3f} s"
                f"  ·  {run['twice']}/{run['n']} real spans near 2×")
    if runs:
        total = sum(run['n'] for run in runs.values())
        twice = sum(run['twice'] for run in runs.values())
        lines += ["", f"Missing midpoint timestamps in runs of 3 or more ({len(runs)} runs, {total} midpoints, {twice}/{total} spans near 2×)",
                  "Spans are measured between visible real pictures. Near 2× means within 2 ms of two output periods.",
                  "These spans stay separate from confirmed display gaps. The midpoint may or may not have appeared."]
        for first in sorted(runs, key=lambda k: -runs[k]["n"])[:12]:
            lines.append(f"{rows[runs[first]['index']]['enqueueNs']/1e9:.3f} s  ·  " + describe(first))
    lines += ["", "A game update spans two picture slots. Normal display intervals are 12.50–20.83 ms.",
              "Advancing several slots in one normal interval can look like a jump. A cut may do this intentionally.",
              "These counters describe picture order. They cannot measure movement within the image."]
    clusters = hold_clusters(rows)
    if clusters:
        lines += ["", f"Clusters of confirmed holds ({len(clusters)})",
                  "Each hold exceeds 25 ms and ends within 250 ms of the previous hold in the group.",
                  "Only confirmed holds contribute excess time."]
        for peak, group in sorted(clusters.items(), key=lambda item: -item[1]["excess"])[:12]:
            lines.append(f"#{rows[group['first']]['id']} – #{rows[group['last']]['id']}  ·  {group['holds']} holds"
                         f" over {group['ms']:.1f} ms  ·  Peak {rows[peak]['gapMs']:.2f} ms"
                         f"  ·  Excess over 16.67 ms per hold {group['excess']:.1f} ms"
                         f"  ·  {quantity(group['unknown'], 'uncertain span')}")
    windows = mark_windows(rows)
    marks = list(windows)
    if marks:
        lines += ["", f"User marks ({len(marks)})",
                  "Display intervals ending up to 3 seconds before and 1 second after mark enqueue.",
                  "Offsets use display time. Scene labels describe the picture with the longest confirmed hold."]
        for i in marks[-20:]:
            r = rows[i]
            info = windows[i]
            window = rows[info["first"]:info["after"]["last"]+1]
            missing = {a["invalidRun"] for a in window + [r] if a["invalidRun"]}
            lines.extend([f"#{r['id']}  {r['enqueueNs']/1e9:.3f} s",
                          "    " + info["summary"], "    " + info["after"]["summary"]])
            for first in sorted(missing):
                where = "Inside" if r["invalidRun"] == first else "Nearby"
                lines.append(f"    {where} run " + describe(first))
    if long:
        lines += ["", "Longest display gaps and observations in the preceding six pictures plus the endpoint"]
        for i in long[:10]:
            r = rows[i]
            lines.append(f"#{r['id']}  {r['displayNs'] / 1e9:.3f} s  {r['kind']}  "
                         f"{r['gapMs']:.2f} ms  ·  {observations(rows, i)}")
    if not ts:
        lines += ["", "No measured display intervals. Swap times alone cannot confirm screen cadence."]
    lines += ["", "Display intervals exclude unknown swaps, segment breaks and spans above 500 ms.",
              "Render, midpoint CPU and game waits show nonzero samples only.",
              "Nearby events can overlap. Timing alone cannot establish the cause of a hitch or a visual glitch."]
    return "\n".join(lines) + "\n", long


def trace_events(rows):
    """Trace Event JSON. Keep independent lanes for work that can overlap."""
    lanes = {1:"Enqueue", 2:"Presenter", 3:"GPU ready", 4:"Compositor latch", 5:"Display", 6:"Queue eviction"}
    for tid, name in lanes.items():
        yield dict(name="thread_name", ph="M", pid=1, tid=tid, args={"name": name})
    for r in rows:
        args = {k: r[k] for k in ("id", "gameFrame", "kind", "segment", "status")}
        if r["mark"]:
            yield dict(name="User mark", cat="TLS", ph="i", s="g", ts=r["enqueueNs"]/1000,
                       pid=1, tid=1, args=args)
        for tid, key, label in ((1, "enqueueNs", "Enqueue"), (6, "evictNs", "Evicted"), (3, "gpuNs", "GPU ready"),
                                (4, "latchNs", "Latched"), (5, "displayNs", "Displayed")):
            if r[key]:
                detail = args.copy()
                if tid == 1:
                    detail.update({k:r[k] for k in FIELDS[17:31]})
                    if r.get("actualCalls") is not None:
                        detail.update({k:r[k] for k in DRAW_COLUMNS})
                    if r["allocations"] is not None:
                        detail.update(allocations=r["allocations"], uploadBlocks=r["uploadBlocks"])
                    if r["activity"] is not None:
                        detail.update({k:r[k] for _, k, _ in PACKED})
                        if r["streamed"] is not None:
                            detail.update({k:r[k] for k in ("guestFlags", "eventId", "guestEdge", "streamed")})
                        if "viFallback" in r:
                            detail.update({k:r[k] for k in ("viFallback", "cushionUs", "highRateHint", "targetShiftNs")})
                elif tid == 5:
                    detail["display gap ms"] = fmt(r["gapMs"])
                yield dict(name=label, cat="TLS", ph="i", s="t", ts=r[key]/1000, pid=1, tid=tid, args=detail)
        for a, b, name in (("beginNs", "blitEndNs", "Blit"), ("swapBeginNs", "swapEndNs", "Swap")):
            if 0 < r[a] <= r[b]:
                yield dict(name=name, cat="TLS", ph="X", ts=r[a]/1000, dur=(r[b]-r[a])/1000,
                           pid=1, tid=2, args=args)


# The report contains only inline numeric arrays, fixed labels and generated PNGs.
# The optional, untrusted metadata is rendered as escaped text outside the script.
HTML = r"""<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src data:; style-src 'unsafe-inline'; script-src 'unsafe-inline'">
<title>Gameplay trace · __TITLE__</title>
<style>
*{box-sizing:border-box}
:root{color-scheme:dark;--bg:#0c151b;--panel:#12212c;--ink:#edf5ef;--muted:#adc3ca;--mint:#74decc;--red:#ff967a;--blue:#93bffd;--gold:#ffd277;--edge:#324653}
body{background:var(--bg);color:var(--ink);font:15px/1.5 system-ui,sans-serif;font-variant-numeric:tabular-nums;margin:0 auto;max-width:1200px;padding:2.3vw}
h1{font:500 clamp(29px,3.4vw,48px)/1.1 Georgia,serif;margin:.25em 0 .5em}
h2{font-size:17px;font-weight:600;margin:0}
p{margin:8px 0;color:var(--muted);font-size:14px}
small{font-size:12px;color:var(--muted)}
.mint{color:var(--mint)}.red{color:var(--red)}.blue{color:var(--blue)}.gold{color:var(--gold)}
.upper{text-transform:uppercase;letter-spacing:.16em;font-size:12px}
.panel,details{border-radius:12px;background:var(--panel);padding:18px;margin:14px 0;border:1px solid #213643}
[hidden]{display:none!important}
.flex{display:flex;align-items:center;flex-wrap:wrap;gap:8px}
.space{justify-content:space-between}
.stats{display:grid;grid-template-columns:repeat(4,1fr);gap:1px;background:var(--edge);border:1px solid var(--edge);border-radius:10px;overflow:hidden}
.stats>div{background:var(--panel);padding:12px 18px}
.stat{font-size:clamp(20px,2.4vw,32px);margin-top:4px;line-height:1.1}
button,select{border:1px solid var(--edge);background:#192f3d;border-radius:7px;color:var(--ink);padding:9px;font:500 14px system-ui,sans-serif;cursor:pointer;max-width:100%}
select{padding-right:6px}button:disabled{opacity:.5;cursor:default}
button:enabled:hover,summary:hover,tbody tr:hover{background:#254454}
:focus-visible{outline:2px solid var(--gold)}
button[aria-current=true],.focus{background:#21443f;border-color:var(--mint);color:var(--mint)}
canvas{display:block;cursor:crosshair;touch-action:pan-y;width:100%;height:182px;margin:8px 0 0}
#overview{height:64px;border-bottom:1px solid var(--edge)}
input{width:100%;accent-color:var(--mint);margin:8px 0;cursor:pointer}
#crumbs{display:flex;gap:6px;overflow-x:auto;padding:6px 0 10px;scrollbar-width:thin}
#crumbs button{padding:4px;font:12px system-ui;flex:none;width:155px}
img{display:block;object-fit:contain;max-width:100%;margin:auto auto 5px}
#crumbs img{height:82px;background:#02090c;object-fit:fill}
#preview{display:block;margin:auto;height:180px;object-fit:fill}
#preview[hidden]{display:none}
#shots{padding:10px 0 4px;border-top:1px solid var(--edge)}
#shots button{font-size:13px}
@media(max-width:430px){#preview{width:100%;height:auto}}
.tablewrap{overflow-x:auto;margin-top:12px}
table{border-collapse:collapse;width:100%;white-space:nowrap;font-size:13px}
td,th{padding:5px 9px;text-align:right;border-bottom:1px solid var(--edge)}
td:first-child,th:first-child{text-align:left;position:sticky;left:0;background:var(--panel)}
th{font-weight:500;color:var(--muted)}
tbody tr{cursor:pointer}.focus td:first-child{background:#21443f}
summary{cursor:pointer;font-weight:500}pre{overflow:auto;line-height:1.7;font-size:13px}
#observations{margin:10px 0 0}
#markPanel p{flex:1 1 300px}
@media(max-width:740px){body{padding:14px}.panel,details{padding:12px}.stats{grid-template-columns:1fr 1fr}.stats>div{padding:12px}button,select{font-size:13px}h1{margin-bottom:18px}}
</style></head><body>
<div class="flex space"><span class="upper mint">__TITLE__ &nbsp; / &nbsp; Android</span><small id="context"></small></div>
<h1>Gameplay trace</h1>
<div id="stats" class="stats"></div>
<section class="panel">
<div class="flex space"><h2>Frame pacing</h2><div class="flex">
<select id="marks" aria-label="Go to a user mark"></select>
<select id="clusters" aria-label="Go to the worst hold in a cluster"></select>
<select id="gaps" aria-label="Go to a long display gap"></select>
<select id="callPeaks" aria-label="Go to peak modeled multi-piece draw calls"></select>
<select id="cuts" aria-label="Go to a camera cut and check the next interval"></select>
<select id="uneven" aria-label="Go to an uneven pair on a 120 Hz display"></select>
<select id="jumps" aria-label="Go to a picture jump at a regular display interval"></select>
<select id="guest" aria-label="Go to event or fast-forward change"></select>
<select id="missing" aria-label="Go to a run of missing midpoint timestamps"></select>
<select id="metric" class="blue" aria-label="Blue series"><option value="spacingMs" selected>Swap spacing</option><option value="swapMs">Swap duration</option></select>
<select id="zoom" aria-label="Pictures in focus"><option value="60">60 pictures</option><option value="180">180 pictures</option><option value="300" selected>300 pictures</option><option value="600">600 pictures</option><option value="0">Full trace</option></select>
</div></div>
<div id="markPanel" hidden>
<div class="flex space"><p class="gold" id="markDetail"></p><button id="markPeak">Peak before mark</button></div>
<div class="flex space"><p class="blue" id="afterDetail"></p><button id="afterPeak">Peak after mark</button></div>
<small>Holds exceed 25 ms. Offsets use display time relative to the mark. Scene labels show the game state sampled at enqueue for each peak.</small>
</div>
<p id="clusterDetail" class="red" hidden></p>
<p>Tap the overview to jump. Drag the slider or use arrow keys to step through the capture.</p>
<canvas id="overview" aria-label="All captured pictures"></canvas>
<canvas id="focus" aria-label="Display interval, swap time and queue evictions around selection"></canvas>
<div class="flex space"><small id="bounds"></small><small class="flex"><span class="mint">● Display</span><span class="red">● Over 25 ms</span><span class="blue" id="metricLabel">● Swap spacing</span><span style="color:#dab0ff">▬ Invalid midpoint run</span><span class="gold">◆ User mark</span><span style="color:#f1b2cf">▲ Jump</span><span class="red">× Eviction</span></small></div>
<input type="range" aria-label="Selected picture" id="slider" min="0">
<div class="flex space"><h2 id="picked"></h2><div class="flex"><button id="prev">← Previous</button><button id="next">Next →</button></div></div>
<p id="runDetail" style="color:#dab0ff" hidden></p>
<p id="details"></p>
<p class="mint" id="callDetail" hidden></p>
<p id="transition" class="gold" hidden></p>
<p id="work" hidden></p>
<div class="flex" id="gpuPanel" hidden><button id="gpuButton" aria-pressed="false">Show GPU flags</button><small id="gpuDetail" hidden></small></div>
<div id="shots" hidden><div class="flex space"><div><h2>Game images</h2><small id="sceneCount"></small></div>
<div class="flex"><button id="earlier">← Earlier image</button><button id="later">Later image →</button></div></div>
<div id="crumbs"></div><img id="preview" hidden alt="Game image at the selected picture"></div>
<div class="tablewrap"><table><thead><tr><th>Picture</th><th>Kind</th><th>Display</th><th>Slots</th><th>Spacing</th><th>Queue</th><th>Depth</th><th>Late</th><th>Swap</th><th>GPU lead</th><th>Render</th><th>Mid CPU</th><th>Draws</th><th>Shader</th><th>Refused</th></tr></thead><tbody id="near"></tbody></table></div>
<p id="observations">Times in milliseconds. Each game update spans two slots, one interpolated picture followed by one real picture. A jump advances more than one slot in a normal display interval, including intentional cuts. Spacing is the time between consecutive swap starts. Swap is the time spent inside the call. The display column shows intervals between observed pictures. An asterisk marks a span across missing timestamps. Render time can repeat across pictures sharing a game frame. Missing measurements appear as a dash.</p>
</section>
<details open><summary>Session summary</summary><pre>__SUMMARY__</pre></details>
<details><summary>Capture settings</summary><pre>__METADATA__</pre></details>
<script>
"use strict";
(()=>{
const [keys,data,images,worst,runs,clusters,windows,holdCost,activityNames]=__PAYLOAD__;
const frames=data.map(values=>Object.fromEntries(keys.map((k,i)=>[k,values[i]])));
const $=id=>document.getElementById(id), n=frames.length, last=n-1;
const marks=frames.map((r,i)=>r.mark?i:-1).filter(i=>i>=0);
const f=(v,d=2)=>v==null?"—":v.toFixed(d), t=i=>f(frames[i].enqueueNs/1e9,3)+" s", num=v=>v.toLocaleString("en-US");
const quantity=(count,noun)=>count+" "+noun+(count===1?"":"s");
const observed=frames.map(r=>r.gapMs).filter(v=>v!=null).sort((a,b)=>a-b);
const colour={good:"#74decc",bad:"#ff967a",swap:"#93bffd",mark:"#ffd277",grid:"#395363",text:"#adc3ca"};
const jumps=frames.map((r,i)=>r.normalJump?i:-1).filter(i=>i>=0);
const cuts=frames.map((r,i)=>r.cut?i:-1).filter(i=>i>=0);
const uneven=frames.map((r,i)=>r.unevenPair&&r.unevenPair!=="end"?i:-1).filter(i=>i>=0);
const peaks=Object.keys(clusters).map(Number).sort((a,b)=>clusters[b].excess-clusters[a].excess);
const clusterAt=new Map();
for(const peak of peaks)for(let i=clusters[peak].first;i<=clusters[peak].last;i++)clusterAt.set(i,peak);
const strongest=marks.slice().sort((a,b)=>(windows[b].worst||0)-(windows[a].worst||0))[0];
let selected=(images.some(([,flags])=>flags&8)?marks[0]:undefined)??marks.find(i=>frames[i].invalidRun)??strongest??worst[0]??0;
const gpuNames=[[4096,"GPU policy"],[8192,"Real frame flushed early"],[16384,"Skipped midpoint for GPU pressure"],
                [32768,"Write fence polled"],[65536,"Fence pending"],[131072,"High priority confirmed"],[262144,"2+ GPU frames outstanding"]];
const hasGpu=frames.some(r=>gpuNames.some(([bit])=>r.flags&bit));
$("gpuPanel").hidden=!hasGpu;
let showGpu=false;
$("gpuButton").onclick=()=>{
  showGpu=!showGpu;$("gpuButton").textContent=showGpu?"Hide GPU flags":"Show GPU flags";
  $("gpuButton").setAttribute("aria-pressed",String(showGpu));$("gpuDetail").hidden=!showGpu;charts()
};
function options(id,caption,items) {
  const node=$(id); node.add(new Option(caption+" ("+num(items.length)+")",""));
  if(!items.length&&id!=="marks")node.hidden=true;
  items.forEach(i=>{
    const run=runs[frames[i].id];
    const note=id==="missing"?" · "+run.n+" midpoints · "+f(run.ms/1000)+" s":
      id==="callPeaks"?" · "+num(frames[i].legacyCalls)+" modeled → "+num(frames[i].actualCalls)+" actual":
      id==="guest"?" · "+frames[i].guestEdge:
      id==="cuts"?" · Next "+(frames[i].afterCutMs==null?"unknown":f(frames[i].afterCutMs)+" ms"):
      id==="uneven"?" · "+f(frames[i].gapMs)+" + "+f(frames[i+1].gapMs)+" ms":
      id==="gaps"?" · "+f(frames[i].gapMs)+" ms":id==="clusters"?" · "+clusters[i].holds+" holds":
      id==="jumps"?" · "+frames[i].advance+" slots":id==="marks"?" · "+quantity(windows[i].holds,"hold")+" before, "+windows[i].after.holds+" after":"";
    node.add(new Option("#"+frames[i].id+" · "+t(i)+note,i));
  });
  node.disabled=!items.length; node.onchange=()=>{if(node.value!=="")select(Number(node.value))};
}
options("marks","Marks",marks);
const callPeaks=frames.map((r,i)=>i).filter(i=>frames[i].legacyCalls>0)
  .sort((a,b)=>frames[b].legacyCalls-frames[a].legacyCalls).slice(0,20);
options("callPeaks","Peak multi-piece calls",callPeaks);
options("guest","Event changes",frames.map((r,i)=>r.guestEdge?i:-1).filter(i=>i>=0));
options("cuts","Camera cuts",cuts);options("uneven","Uneven pairs at 120 Hz",uneven);
options("clusters","Hold clusters",peaks);options("jumps","Jumps",jumps);options("gaps","Long gaps",worst);
options("missing","Invalid midpoint runs",Object.values(runs).map(run=>run.index));
$("context").textContent=num(n)+" pictures · "+t(0)+" – "+t(last)+" · "+(frames[last].flags&64?"Adaptive":"Fixed");
if(!observed.length)$("observations").textContent="No display intervals available. Swap timing alone cannot confirm display cadence. "+$("observations").textContent;
const cards=[["Excess hold time per minute",holdCost==null?"—":num(Math.round(holdCost))+" ms",""],["P99 display",observed.length?f(observed[Math.ceil(observed.length*.99)-1])+" ms":"—","mint"],
  ["Gaps over 25 ms",observed.length?(num(worst.length)+" · "+f(100*worst.length/observed.length)+"%"):"—",worst.length?"red":""],
  ["Queue evictions",num(frames.filter(r=>r.status==="evicted").length),""]];
$("stats").innerHTML=cards.map(([k,v,c])=>'<div><small>'+k+'</small><div class="stat '+c+'">'+v+'</div></div>').join("");
const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
// Bin at pixel resolution, keeping the largest hitch and swap in each column.
// Only rebuild the overview when the viewport changes.
const series={};
function bins(id,start,end,pixels) {
  const metric=$("metric").value||"spacingMs";
  const key=[start,end,pixels,metric,showGpu].join("/");
  if(series[id]?.key===key)return series[id];
  const columns=Math.min(pixels,end-start);
  const buckets=Array.from({length:columns},()=>({gap:0,swap:0,drop:false,mark:false}));
  let top=50;
  for(let i=start;i<end;i++){
    const r=frames[i], bin=buckets[Math.floor((i-start)*columns/(end-start))];
    bin.gap=Math.max(bin.gap,r.gapMs||0);bin.swap=Math.max(bin.swap,r[metric]||0);
    bin.jump ||= r.normalJump;
    if(showGpu){bin.pending ||= r.flags&65536;bin.skip ||= r.flags&16384}
    bin.missing ||= r.invalidRun;bin.mark ||= r.mark;bin.drop ||= r.status==="evicted";top=Math.max(top,bin.gap,bin.swap);
  }
  return series[id]={key,buckets,top:Math.ceil(top/10)*10};
}
function chart(id,start,end,focusStart,focusEnd) {
  const el=$(id), full=id==="overview", rect=el.getBoundingClientRect(), scale=Math.min(3,window.devicePixelRatio||1), h=rect.height;
  const w=rect.width; el.width=Math.round(w*scale);el.height=Math.round(h*scale);
  const c=el.getContext("2d"); c.scale(scale,scale);
  const left=36, step=(w-left-2)/(end-start), x=i=>left+step*(i-start+.5), floor=h-12;
  const {top,buckets}=bins(id,start,end,Math.max(1,Math.floor(w-left-2)));
  const y=v=>floor-(floor-12)*clamp(v/top,0,1);
  c.font="11px system-ui";
  for(const v of full?[top]:[top,25,0]){
    c.fillStyle=colour.text;c.fillText(v+(v===top?" ms":""),0,y(v)+3);
    c.fillStyle=colour.grid;c.fillRect(left,y(v),w-left,.7);
  }
  if(full){c.fillStyle="#d7ffff1f";c.fillRect(x(focusStart)-step/2,0,(focusEnd-focusStart)*step,h)}
  const dx=(w-left-2)/buckets.length;
  const win=windows[selected];
  if(win){
    for(const part of [win,win.after])if(part.known){
      c.fillStyle=part===win?"#ffd27716":"#93bffd16";
      c.fillRect(x(part.first)-step/2,0,(part.last-part.first+1)*step,h);
    }
  }
  buckets.forEach(({gap,swap,drop,mark,missing,jump,pending,skip},i)=>{
    const a=left+(i+.5)*dx, width=Math.max(1,dx*.78);
    if(gap){
      c.fillStyle=gap>25?colour.bad:colour.good;
      c.fillRect(a-width/2,y(gap),width,floor-y(gap));
    }
    if(swap&&(!full||!gap)){
      c.fillStyle=colour.swap;c.fillRect(a-width/2,y(swap)-1,width,2);
    }
    if(missing){c.fillStyle="#dab0ff";c.fillRect(a-dx/2,h-6,Math.max(1,dx),3)}
    if(drop){c.fillStyle=colour.bad;c.fillText("×",a-3,h-1)}
    if(jump&&!full){c.fillStyle="#f1b2cf";c.fillText("▲",a-4,22)}
    if(pending||skip){c.fillStyle=skip?"#ff967a":"#93bffd";c.fillRect(a-dx/2,h-11,Math.max(1,dx),3)}
    if(mark){c.fillStyle=colour.mark;c.fillText("◆",a-4,10)}
  });
  c.fillStyle="white";c.fillRect(x(selected)-.7,0,1.4,h);
  el.onclick=e=>select(clamp(start+Math.floor((e.clientX-el.getBoundingClientRect().left-left)/step),start,end-1));
}
function charts() {
  const width=Math.min(n,Number($("zoom").value)||n), win=windows[selected];
  const centre=win?Math.floor((win.first+win.after.last)/2):selected;
  const start=clamp(centre-Math.floor(width/2),Math.max(0,selected-width+1),Math.min(selected,n-width)),end=start+width;
  $("bounds").textContent="#"+frames[start].id+" to #"+frames[end-1].id+" · "+t(start)+" – "+t(end-1);
  chart("overview",0,n,start,end);chart("focus",start,end,start,end);
}
function scenes() {
  const holder=$("crumbs"); holder.replaceChildren();
  if(!images.length)return;
  $("shots").hidden=false;
  const prior=images.filter(([i])=>i<selected).at(-1), after=images.find(([i])=>i>selected);
  $("earlier").disabled=!prior;$("later").disabled=!after;
  $("earlier").onclick=()=>select(prior[0]);$("later").onclick=()=>select(after[0]);
  const preview=$("preview"); preview.hidden=true;
  const near=images.filter(([i])=>frames[i].segment===frames[selected].segment && Math.abs(frames[i].enqueueNs-frames[selected].enqueueNs)<=2e9);
  const list=near.sort(([i],[j])=>Math.abs(i-selected)-Math.abs(j-selected)).slice(0,7).sort(([i],[j])=>i-j);
  $("sceneCount").textContent=(list.length?"Within 2 s · ":"No image within 2 s · ")+images.length+" captured";
  for(const [i,flags,png] of list){
    const b=document.createElement("button"), img=document.createElement("img");
    b.onclick=()=>select(i); b.setAttribute("aria-current",i===selected?"true":"false");
    img.alt="Picture "+frames[i].id;img.width=(flags&2)?146:110;img.src="data:image/png;base64,"+png;
    if(i===selected){
      preview.hidden=false;preview.width=(flags&2)?320:240;
      preview.style.maxWidth=preview.width+"px";preview.style.aspectRatio=(flags&2)?"16/9":"4/3";
      preview.src=img.src;
    }
    b.append(img,"#"+frames[i].id+" · "+frames[i].kind+(flags&8?(flags&4?" · tail":" · rolling"):flags&4?" · burst":""));holder.append(b)
  }
  const chosen=holder.querySelector("[aria-current=true]");
  holder.scrollLeft=chosen?chosen.offsetLeft-holder.firstElementChild.offsetLeft-(holder.clientWidth-chosen.clientWidth)/2:0;
}
function textureCounters(r) {
  if(r.allocations==null)return "";
  const units=r.uploadBlocks;
  const size=r.uploadKiB!=null?num(r.uploadKiB)+" KiB":(units===127?">15.75":units?"≤"+f(units/8):"0")+" MiB";
  return " · Texture allocations "+r.allocations+(r.allocations===63?"+":"")+" · Uploads "+size;
}
function activityDetail(i) {
  const r=frames[i], panel=$("work");
  panel.hidden=r.activity==null;
  if(panel.hidden)return;
  const nearby=frames.slice(Math.max(0,i-6),i+1).filter(a=>a.span===r.span);
  const bits=nearby.reduce((b,a)=>b|a.activity,0);
  const names=activityNames.filter((name,j)=>bits&(1<<j));
  const cost=us=>us===65535?"65.535+ ms":f(us/1000)+" ms";
  panel.textContent="Host time · Texture wait "+cost(r.texWaitUs)+" · Storage "+cost(r.storageUs)+" · Upload "+cost(r.uploadUs)+
    " · Activity #"+nearby[0].id+"–#"+r.id+" · "+(names.join(", ")||"None recorded");
}
function transitionDetail(i) {
  const r=frames[i], panel=$("transition"), notes=[];
  const pair=r.unevenPair==="end"?i-1:i;
  $("guest").value=r.guestEdge?String(i):"";
  if(r.guestEdge)notes.push(r.guestEdge);
  if(r.eventId!=null)notes.push("Guest event "+r.eventId.toString(16).toUpperCase().padStart(8,"0"));
  if(r.guestFlags&4)notes.push("Fast-forward");
  if(r.guestFlags&8)notes.push("Fast-forward available for segment");
  if(r.guestFlags&16)notes.push("Field mode");
  if(r.guestFlags&32)notes.push("Cinematic mode");
  if(r.streamed)notes.push("Streamed texture upload");
  $("cuts").value=r.cut?String(i):"";
  $("uneven").value=r.unevenPair?String(pair):"";
  if(r.cut){
    const next=r.afterCutMs;
    notes.push("Camera cut"+(r.activity&512?" · Timing adjusted":"")+" · Next interval "+
      (next==null?"unknown":f(next)+" ms"+(next>42?" · Over 42 ms":next>25?" · One skipped midpoint can explain 33 ms":"")));
  }
  if(r.activity&4096)notes.push("Adjusted timing after repeated late midpoints");
  if(r.activity&16384)notes.push("Short display prediction · extended target");
  if(r.activity&32768)notes.push("EGL reported no presentation");
  if(r.unevenPair)notes.push("Uneven pair at 120 Hz · "+f(frames[pair].gapMs)+" ms then "+f(frames[pair+1].gapMs)+" ms");
  panel.hidden=!notes.length;panel.textContent=notes.join(" · ");
}
function select(i) {
  selected=clamp(i,0,last);const r=frames[selected];
  const win=windows[selected], peak=clusterAt.get(selected), cluster=clusters[peak];
  $("jumps").value=r.normalJump?String(selected):"";$("clusters").value=cluster?String(peak):"";
  $("markPanel").hidden=!win;
  if(win){
    for(const [prefix,part] of [["mark",win],["after",win.after]]){
      $(prefix+"Detail").textContent=part.summary;
      $(prefix+"Peak").disabled=!part.holds;
      $(prefix+"Peak").onclick=()=>select(part.peak);
    }
  }
  $("clusterDetail").hidden=!cluster;
  $("clusterDetail").textContent=cluster?"Cluster #"+frames[cluster.first].id+" – #"+frames[cluster.last].id+
    " · "+cluster.holds+" holds over "+f(cluster.ms,1)+" ms · Peak "+f(frames[peak].gapMs)+" ms · "+
    f(cluster.excess,1)+" ms beyond 16.67 ms per hold · "+quantity(cluster.unknown,"uncertain span"):"";
  if(hasGpu){
    const labels=gpuNames.filter(([bit])=>r.flags&bit).map(([,name])=>name);
    $("gpuDetail").textContent=(labels.join(" · ")||"No GPU flags")+" · Bottom bars show pending fences in blue and skipped midpoints in red.";
  }
  const run=runs[r.invalidRun];
  $("missing").value=run?String(run.index):"";
  $("runDetail").hidden=!run;
  $("runDetail").textContent=run?"Run #"+r.invalidRun+" · "+run.n+" invalid midpoint timestamps over "+f(run.ms/1000,3)+" s · "+run.twice+"/"+run.n+" real spans near two output periods. Midpoint visibility unknown.":"";
  $("slider").value=selected;$("prev").disabled=selected===0;$("next").disabled=selected===last;
  $("marks").value=r.mark?String(selected):"";$("gaps").value=r.gapMs>25?String(selected):"";
  $("callPeaks").value=callPeaks.includes(selected)?String(selected):"";
  $("picked").textContent=(r.mark?"◆ ":"")+"#"+r.id+" · "+r.kind+" · "+r.status+" · "+t(selected);
  $("details").textContent="Game frame "+r.gameFrame+" · "+r.width+" × "+r.height+" · Segment "+r.segment+" · Display "+(r.displayNs?f(r.displayNs/1e9,3)+" s":"—")+
    " · Advanced "+f(r.advance,0)+" slots · Next swap in "+f(r.nextSwapMs)+" ms · Target error "+f(r.targetErrorMs)+" ms · Latch lead "+f(r.latchLeadMs)+" ms · Matched "+r.matched+
    " · Refused "+r.refused+" · Cuts "+r.cut+" · Behind "+r.behind+" · Links "+r.links+" · Fallback draws "+r.fallback+
    (r.flags&1024?(r.flags&4096?" · 15.5 ms spacing guard":" · 15 ms spacing guard"):"")+(r.flags&2048?" · Queue rephased":"")+textureCounters(r);
  $("callDetail").hidden=r.actualCalls==null;
  if(r.actualCalls!=null)$("callDetail").textContent="Multi-piece GL calls since previous enqueue · "+
    num(r.legacyCalls)+" modeled (0.46) → "+num(r.actualCalls)+" actual · "+num(r.callsSaved)+" saved"+
    (r.reductionPct==null?"":" ("+f(r.reductionPct,1)+"%)")+" · "+num(r.restartPieces)+" restart pieces in "+
    num(r.restartCalls)+" calls · "+num(r.fallbackCalls)+" individual fallback calls";
  activityDetail(selected);transitionDetail(selected);
  const body=$("near");body.replaceChildren();
  for(let j=Math.max(0,selected-5);j<=Math.min(last,selected+5);j++){
    const a=frames[j], tr=body.insertRow();if(j===selected)tr.className="focus";tr.onclick=()=>select(j);
    const vals=[(a.mark?"◆ ":"")+"#"+a.id,a.cut?"cut":a.kind,a.gapMs==null?(a.uncertainMs!=null?f(a.uncertainMs)+"*":a.status==="shown"?"—":a.status):f(a.gapMs),
      f(a.advance,0),f(a.spacingMs),f(a.queueMs),a.depthAtDequeue||"—",f(a.lateMs),f(a.swapMs),f(a.gpuLeadMs),a.rendererUs?f(a.rendererUs/1000):"—",
      a.midCpuUs?f(a.midCpuUs/1000):"—",num(a.draws),f(a.shaderMaxUs/1000),num(a.refused)];
    vals.forEach((v,k)=>{const td=tr.insertCell();td.textContent=v;
      if(k===2&&(a.gapMs>25||a.status==="evicted"))td.className="red";if(k===3&&a.normalJump)td.className="gold";if(k===4&&a.spacingMs!=null&&a.spacingMs<11)td.className="blue";if(k===0&&a.mark)td.className="gold"});
  }
  scenes();charts()
}
$("metric").onchange=()=>{
  $("metricLabel").textContent=$("metric").value==="swapMs"?"● Swap duration":"● Swap spacing";
  charts()
};
$("slider").max=last;$("slider").oninput=e=>select(Number(e.target.value));$("zoom").onchange=charts;
$("prev").onclick=()=>select(selected-1);$("next").onclick=()=>select(selected+1);
window.addEventListener("resize",charts);
window.addEventListener("keydown",e=>{
  if(["SELECT","INPUT"].includes(e.target.tagName))return;
  if(e.key==="ArrowLeft"||e.key==="ArrowRight"){e.preventDefault();select(selected+(e.key==="ArrowLeft"?-1:1))}
});
select(selected);
})();
</script></body></html>
"""


def analyze(path, out):
    files = read_capture(path)
    rows, options, graphics, session = frames(files["frames.bin"])
    # Benchmark splits keep the numeric sidecar beside the original ring.
    if path.name == "frames.bin" and len(files) == 1:
        sidecar = path.with_name("draws.csv")
        if sidecar.is_file() and not sidecar.is_symlink():
            with sidecar.open("rb") as fp:
                files["draws.csv"] = fp.read(SIZES["draws.csv"] + 1)
    if "draws.csv" in files:
        attach_draws(files["draws.csv"], rows)
    measure(rows)
    images = decode_scenes(files.get("scenes.bin"), {r["id"]: i for i, r in enumerate(rows)}, session)
    metadata = files.get("metadata.txt", b"").decode("utf8", "replace")
    supported = {f"version=0.{minor}" for minor in range(15, 50)} | {"version=0.34.1", "version=0.42.1", "version=0.49.1", "version=0.49.2", "version=0.49.3", "version=0.5", "version=0.5.1", "version=0.5.2"}
    version = next((line[8:] for line in metadata.splitlines() if line in supported), "")
    title = "TLS " + version if version else "TLS"
    summary, worst = report(rows, images, title)
    outputs = ["frames.bin", "index.html", "summary.txt", "frames.csv", "trace.json"]
    if "weapon.bin" in files:
        magic, revision, stride, slots, stamp, last = struct.unpack_from("<8s3I4xQQ", files["weapon.bin"])
        if (magic, revision, stride, slots, stamp) != (b"TLSWPN40", 1, 524288, 120, session) or not last:
            raise ValueError("Invalid weapon.bin or mismatched session")
        outputs.append("weapon.bin")
        summary += f"\nWeapon motion   ·   Up to {min(last, slots)} updates available for weapon_walk.py\n"
    if "motion.bin" in files:
        samples, motion_summary = decode_motion(files["motion.bin"], session, rows)
        summary += "\n" + motion_summary + "\n"
        outputs += ["motion.bin", "motion.csv"]
    if files["frames.bin"][48:56] == b"EV22HOLD":
        summary += "\nTiming capture stopped to preserve the first marked clip. Later gameplay is outside this trace.\n"
    metadata = f"Performance flags {options}\nGraphics flags {graphics}\n" + metadata
    keys = list(rows[0])
    # All script data comes from integers, hardcoded enum labels and encoded PNGs.
    payload = json.dumps([keys, [list(r.values()) for r in rows], images, worst, missing_runs(rows),
                          hold_clusters(rows), mark_windows(rows),
                          hold_cost([r["gapMs"] for r in rows if r["gapMs"] is not None]), ACTIVITIES], separators=(",", ":"))
    html = (HTML.replace("__TITLE__", title).replace("__PAYLOAD__", payload.replace("<", "\\u003c"))
            .replace("__SUMMARY__", escape(summary)).replace("__METADATA__", escape(metadata)))
    out.mkdir(parents=True, exist_ok=True)
    for name in outputs:
        dest = out / name
        if dest.is_symlink() or (name != "frames.bin" and dest.exists() and dest.samefile(path)):
            raise ValueError("Refusing to overwrite the input or follow an output symlink")
    raw = out / "frames.bin"
    if not raw.exists() or not raw.samefile(path):
        raw.write_bytes(files["frames.bin"])
    if "weapon.bin" in files:
        (out / "weapon.bin").write_bytes(files["weapon.bin"])
    if "motion.bin" in files:
        (out / "motion.bin").write_bytes(files["motion.bin"])
        with (out / "motion.csv").open("w", encoding="utf8", newline="") as fp:
            writer = csv.DictWriter(fp, fieldnames=MOTION_COLUMNS)
            writer.writeheader()
            writer.writerows(samples)
    (out / "index.html").write_text(html, encoding="utf8")
    (out / "summary.txt").write_text(summary, encoding="utf8")
    with (out / "frames.csv").open("w", encoding="utf8", newline="") as fp:
        writer = csv.DictWriter(fp, fieldnames=keys)
        writer.writeheader()
        writer.writerows(rows)
    with (out / "trace.json").open("w", encoding="utf8") as fp:
        fp.write('{"traceEvents":[')
        for i, event in enumerate(trace_events(rows)):
            if i:
                fp.write(",\n")
            fp.write(json.dumps(event, separators=(",", ":")))
        fp.write("]}\n")
    return summary


def main():
    parser = argparse.ArgumentParser(description="Inspect a private Android frame capture locally.")
    parser.add_argument("--input", type=Path, required=True, help="Exported ZIP or raw frames.bin")
    parser.add_argument("--out", type=Path, required=True, help="Output directory for the report and replay input")
    args = parser.parse_args()
    try:
        print(analyze(args.input, args.out))
    except (OSError, ValueError, EOFError, RuntimeError, struct.error, zipfile.BadZipFile, zlib.error) as exc:
        parser.error(str(exc))
    print(f"Open {args.out / 'index.html'}   ·   Replay input {args.out / 'frames.bin'}")


if __name__ == "__main__":
    main()
