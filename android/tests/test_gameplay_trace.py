"""Exercise the exported gameplay trace format without a disc or Android SDK."""
import base64
import csv
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
from zipfile import ZIP_DEFLATED, ZipFile

spec = importlib.util.spec_from_file_location("gameplay_trace", Path(__file__).resolve().parents[1] / "tools/gameplay_trace.py")
trace = importlib.util.module_from_spec(spec)
spec.loader.exec_module(trace)


def capture(entries, last=None, version=1):
    data = bytearray(128 + 16384 * 256)
    trace.HEADER.pack_into(data, 0, b"TLSFRM15", version, 128, 256, 16384, last or max(entries), 1024, 12, 123)
    for i, kwargs in entries.items():
        start = i * 16_666_667
        row = dict(id=i, gameFrame=(i+1)//2, enqueueNs=start, flags=76 | i % 2,
                   beginNs=start+1_000_000, dueNs=start+2_000_000, targetNs=start+18_000_000,
                   blitEndNs=start+1_200_000, swapBeginNs=start+2_000_000, swapEndNs=start+2_300_000,
                   gpuNs=start+3_000_000, latchNs=start+4_000_000, displayNs=start+20_000_000,
                   periodNs=16_666_667, refreshNs=16_666_667, depthAtEnqueue=2, depthAtDequeue=2,
                   draws=1000, shaderMaxUs=320, matched=71, refused=3, width=1920, height=1344,
                   segment=1, rendererUs=14250)
        row.update(kwargs)
        trace.RECORD.pack_into(data, 128 + (i-1)%16384 * 256, *(row.get(k, 0) for k in trace.FIELDS))
    return data


def scenes():
    data = bytearray(11_526_464)
    trace.SCENE_HEADER.pack_into(data, 0, b"TLSSC015", 1, 160, 90, 4, 200, 57632, 123)
    trace.SCENE.pack_into(data, 64, 201, 4, 66_000_000, 6, 0)
    data[96:96+57600] = b"\x01\xca\xb0\x00" * 14400
    trace.SCENE.pack_into(data, 64+57632, 202, 99, 70_000_000, 0, 0)
    return data


def motion():
    data = bytearray(64 + 256 * 512)
    struct.pack_into("<8s4IQ2I3Q", data, 0, b"TLSMOT38", 1, 512, 256, 0, 123, 4, 0, 7001, 11, 3)
    # Slots are selected by score and recency, not written in frame order.
    for slot, frame, draw, flags, score in [(0, 110, 5, 3, 12.), (1, 0, 0, 1, float("nan")),
                                             (2, 7, 11, 1, 1.), (3, 17, 9, 0, 200.)]:
        struct.pack_into("<QQ8I4f", data, 64 + 512 * slot, frame, 2**63 + 4, draw, 9, 3, 47,
                         2, 12, flags, 60, score, 0., 1920., 1344.)
    struct.pack_into("<f", data, 64 + 508, 125.)
    return data


def fixture(path):
    data = capture({1:{}, 2:{}, 3:{"flags":3, "displayNs":0, "beginNs":0, "evictNs":55_000_000,
                                  "blitEndNs":0, "swapBeginNs":0, "swapEndNs":0, "gpuNs":0,"latchNs":0},
                    4:{"flags":76 | trace.MARK, "cut":1, "links":1},
                    5:{"flags":trace.SWAPPED | trace.INVALID,"displayNs":0},
                    6:{}, 7:{}, 8:{"segment":2}, 9:{"segment":2,"displayNs":0}})
    with ZipFile(path, "w", ZIP_DEFLATED) as z:
        z.writestr("metadata.txt", "model=Fake</pre><script>alert('bad')</script>")
        z.writestr("frames.bin", data)
        z.writestr("scenes.bin", scenes())
    return data


class TraceTests(unittest.TestCase):
    def test_restart_draw_counts(self):
        # The work for game frame 1 is all visible at its first enqueue.
        # Picture 3 has no sidecar record. This is distinct from a measured zero.
        calls = (b"id,gameFrame,pieces,groups,legacyCalls,actualCalls,restartGroups,restartPieces,"
                 b"restartCalls,restartIndices,fallbackGroups,fallbackCalls,stripPieces,fanPieces\n"
                 b"1,1,110,3,103,4,1,100,1,699,1,2,100,2\n"
                 b"2,1,0,0,0,0,0,0,0,0,0,0,0,0\n"
                 b"4,2,7,1,7,7,0,0,0,0,1,7,7,0\n")
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "trace.zip", Path(temp) / "out"
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("metadata.txt", "version=0.49.3\n")
                z.writestr("frames.bin", capture({1:{}, 2:{}, 3:{}, 4:{"displayNs":130_000_000}}, version=2))
                z.writestr("draws.csv", calls)
            summary = trace.analyze(src, out)
            html = (out / "index.html").read_text(encoding="utf8")
            for text in ("TLS 0.49.3", "3/4 pictures", "0.46 modeled 110", "Actual 11", "Saved 99 (90.0%)",
                         "Peak modeled calls at #1", "multi-piece calls 11 of 110 modeled"):
                self.assertIn(text, summary)
                self.assertIn(text, html)
            with (out / "frames.csv").open(encoding="utf8") as fp:
                rows = list(csv.DictReader(fp))
            self.assertEqual([r["callsSaved"] for r in rows], ["99", "0", "", "0"])
            self.assertEqual([r["actualCalls"] for r in rows], ["4", "0", "", "7"])
            self.assertEqual([r["reductionPct"] for r in rows], ["96.117", "", "", "0.0"])
            self.assertEqual(rows[0]["draws"], "1000")  # Existing WiiKit counter is unchanged.
            events = json.loads((out / "trace.json").read_text())["traceEvents"]
            enqueue = next(e for e in events if e["name"] == "Enqueue")
            self.assertEqual(enqueue["args"]["restartIndices"], 699)

    def test_restart_bad_draw_counts(self):
        data = capture({1:{}, 2:{}}, version=2)
        header = trace.DRAW_HEADER + b"\n"
        row = b"1,1,8,1,8,1,1,8,1,39,0,0,8,0\n"
        for bad in (header, row, header + row * 2, header + row.replace(b"1,1,", b"1,2,", 1),
                    header + row.replace(b",39,", b",4294967296,"),
                    header + row.replace(b",39,", b",-1,"),
                    header + row.replace(b",39,", b",=2*2,"),
                    header + row.replace(b",39,", b",,,,,"),
                    header + row.replace(b",8,1,39,", b",8,2,39,")):
            with self.subTest(data=bad[:200]), self.assertRaisesRegex(ValueError, "draws.csv"):
                trace.attach_draws(bad, trace.frames(data)[0])

    def test_shared_and_rigid_summary(self):
        data = motion()
        # A repair can be inherited from a different draw in the same picture.
        struct.pack_into("<QQ", data, 48, 1, 2)
        struct.pack_into("<I", data, 64 + 512 * 2 + 40, 4096)
        struct.pack_into("<I", data, 64 + 512 * 3 + 40, 2048 | 2)
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "trace.zip", Path(temp) / "out"
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("frames.bin", capture({3: {"gameFrame": 110}}, version=2))
                z.writestr("motion.bin", data)
                z.writestr("metadata.txt", "version=0.46\n")
            report = trace.analyze(src, out)
        for part in ("1 flagged", "2 repaired", "Shared joint repairs 1", "Rigid draws 1"):
            self.assertIn(part, report)

    def test_motion_capture(self):
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "trace.zip", Path(temp) / "out"
            data = motion()
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("frames.bin", capture({3: {"gameFrame": 110}, 4: {"gameFrame": 110}}, version=2))
                z.writestr("motion.bin", data)
                z.writestr("metadata.txt", "version=0.46\n")
                z.writestr("scenes.bin", scenes())
            report = trace.analyze(src, out)
            self.assertEqual((out / "motion.bin").read_bytes(), data)
            self.assertEqual((out / "summary.txt").read_text(encoding="utf8"), report)
            for part in ("7,001 draws checked", "11 flagged", "3 repaired", "3 complete samples",
                         "Game frame 110", "Draw 5", "before rasterization", "cannot confirm a visible glitch"):
                self.assertIn(part, report)
            with (out / "motion.csv").open(encoding="utf8") as fp:
                samples = list(csv.DictReader(fp))
            self.assertEqual([s["frame"] for s in samples], ["7", "17", "110"])
            self.assertEqual([s["anomaly"] for s in samples], ["1", "0", "1"])
            self.assertEqual([s["repaired"] for s in samples], ["0", "0", "1"])
            self.assertFalse(samples[0]["middlePicture"])  # Outside the timing ring.
            self.assertEqual((samples[2]["middlePicture"], samples[2]["realPicture"]), ("3", "4"))
            self.assertEqual(samples[2]["key"], str(2**63 + 4))
            self.assertEqual(len(samples[0]), 19)  # Sample prefix and links only.
            for name in ("motion.csv", "motion.bin"):
                target = out / name
                target.unlink()
                target.symlink_to(src)
                with self.assertRaisesRegex(ValueError, "symlink"):
                    trace.analyze(src, out)
                target.unlink()

    def test_motion_boundaries(self):
        data = motion()
        struct.pack_into("<4f", data, 64 + 48, 0., 3e38, 1e-30, 3e38)
        struct.pack_into("<I", data, 32, 256)
        samples, _ = trace.decode_motion(data, 123, [])
        self.assertEqual(len(samples), 3)
        struct.pack_into("<I", data, 32, 0)
        self.assertEqual(trace.decode_motion(data, 123, [])[0], [])
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "trace.zip", Path(temp) / "out"
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("frames.bin", capture({1: {}}))
                z.writestr("motion.bin", data)
            trace.analyze(src, out)
            self.assertEqual(len((out / "motion.csv").read_text().splitlines()), 1)

    def test_malformed_motion(self):
        for offset, fmt, value in [(0, "I", 0), (8, "I", 2), (12, "I", 64), (16, "I", 128),
                                   (24, "Q", 124), (32, "I", 257), (48, "Q", 7002), (56, "Q", 7002),
                                   (112, "f", -1), (116, "f", float("nan")), (120, "f", 0),
                                   (124, "f", float("inf"))]:
            with self.subTest(offset=offset):
                data = motion()
                struct.pack_into("<" + fmt, data, offset, value)
                with self.assertRaisesRegex(ValueError, "motion.bin"):
                    trace.decode_motion(data, 123, [])
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "trace.zip", Path(temp) / "out"
            for bad in (data, motion()[:-1], motion() + b"x"):
                with ZipFile(src, "w", ZIP_DEFLATED) as z:
                    z.writestr("frames.bin", capture({1: {}}))
                    z.writestr("motion.bin", bad)
                with self.assertRaisesRegex(ValueError, "motion.bin"):
                    trace.analyze(src, out)
                self.assertFalse(out.exists())

    def test_rolling_resolution(self):
        for width, height in [(160, 90), (320, 180)]:
            stride = 32 + 4 * width * height
            data = bytearray(64 + 200 * stride)
            trace.SCENE_HEADER.pack_into(data, 0, b"TLSSC015", 1, width, height, 4, 200, stride, 123)
            trace.SCENE.pack_into(data, 64 + 199 * stride, 400, 1234, 70_000_000, 11, 0)
            with tempfile.TemporaryDirectory() as temp:
                src = Path(temp) / "visual.zip"
                # Store without compression to exercise the input size limit.
                with ZipFile(src, "w") as z:
                    z.writestr("frames.bin", capture({1234: {}}))
                    z.writestr("scenes.bin", data)
                raw = trace.read_capture(src)["scenes.bin"]
                [(index, flags, image)] = trace.decode_scenes(raw, {1234: 42}, 123)
                self.assertEqual((index, flags), (42, 11))
                self.assertEqual(struct.unpack_from(">II", base64.b64decode(image), 16), (width, height))
            with self.assertRaises(ValueError):
                trace.decode_scenes(memoryview(data)[:-1], {1234: 42}, 123)
            struct.pack_into("<II", data, 12, 2 * width, height // 2)
            with self.assertRaises(ValueError):
                trace.decode_scenes(data, {1234: 42}, 123)

    def test_protected_clip(self):
        raw = capture({4: {"flags": 76 | trace.MARK}, 5: {}, 6: {}}, version=2)
        raw[48:56] = b"EV22HOLD"
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "trace.zip", Path(temp) / "out"
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("frames.bin", raw)
                z.writestr("scenes.bin", scenes())
                z.writestr("metadata.txt", "version=0.46\n")
            report = trace.analyze(src, out)
            self.assertIn("TLS 0.46", report)
            self.assertFalse((out / "motion.bin").exists())
            self.assertFalse((out / "motion.csv").exists())
            self.assertIn("Timing capture stopped to preserve", report)
            self.assertIn("iVBORw0KGgo", (out / "index.html").read_text(encoding="utf8"))

    def test_rolling_midpoint(self):
        flags = 76 | trace.PACING16
        depth = 2 | (trace.POLICY18 | trace.POLICY19) << 16
        rows, *_ = trace.frames(capture({
            1: {"flags": flags, "depthAtEnqueue": depth},
            2: {"flags": flags | trace.MIDDLE, "gameFrame": 2, "depthAtEnqueue": depth | trace.MIDPOINT_SHIFT << 16},
            3: {"flags": flags, "depthAtEnqueue": depth}}, version=2))
        trace.measure(rows)
        images = [(0,10,""), (1,11,""), (2,14,"")]
        summary, _ = trace.report(rows, images)
        self.assertIn("0.19 pacing", summary)
        self.assertNotIn("0.18 pacing", summary)
        self.assertIn("Late midpoint timing adjustments 1", summary)
        self.assertIn("2 one-step intervals", summary)
        self.assertIn("2 buffered images   ·   1 in the tail   ·   Midpoints with both real images 1", summary)
        rows[2]["span"] += 1
        self.assertIn("Midpoints with both real images 0", trace.report(rows, images)[0])
        self.assertIn("Midpoints with both real images 0", trace.report(rows, images[:-1])[0])

    def test_short_targets(self):
        flags = 76 | trace.PACING16
        depth = 2 | (trace.POLICY18 | trace.POLICY19 | trace.POLICY21) << 16
        rows, *_ = trace.frames(capture({
            1: {"flags": flags, "depthAtEnqueue": depth},
            2: {"flags": flags | trace.MIDDLE | trace.INVALID, "displayNs": 0,
                "depthAtEnqueue": depth | (trace.EXTENDED_TARGET | trace.EGL_INVALID) << 16},
            3: {"flags": flags, "depthAtEnqueue": depth}}, version=2))
        trace.measure(rows)
        summary, _ = trace.report(rows, [])
        for part in ("0.21 pacing", "1 targets extended", "1 missing display", "no presentation for 1"):
            self.assertIn(part, summary)

    def test_cadence_fields(self):
        packed = (1 << 63) | (80 << 56) | ((8_000_000 - 1_337_000) << 32) | 16_480_555
        data = capture({1: {"intervalNs": packed, "fallback": 81 << 24}}, version=2)
        data[48:52] = b"EV22"
        old, *_ = trace.frames(data)
        self.assertEqual(old[0]["intervalNs"], packed)
        data[56:60] = b"C051"
        rows, *_ = trace.frames(data)
        row = rows[0]
        self.assertEqual((row["intervalNs"], row["targetShiftNs"], row["cushionUs"], row["highRateHint"]),
                         (16_480_555, -1_337_000, 10_000, True))
        trace.measure(rows)
        self.assertIn("Display targets · 1 aligned · Peak buffer 10.00 ms", trace.report(rows, [])[0])

    def test_extended_cadence_fields(self):
        # At the 16 ms cap the original lead saturates at 127. Bit 31
        # distinguishes that case from 15.875 ms without changing the vote.
        packed = (127 << 56) | (8_133_780 << 32)
        data = capture({
            1: {"intervalNs": packed | (1 << 63) | 500_000_000, "fallback": 81 << 24},
            2: {"intervalNs": packed | (1 << 31) | 16_480_555, "fallback": 81 << 24},
            3: {"intervalNs": packed | (1 << 63) | (3 << 30), "fallback": 81 << 24},
            4: {"intervalNs": (1 << 30) | 8_241_000, "fallback": 81 << 24},
        }, version=2)
        data[48:60] = b"EV22HOLDC051"
        old, *_ = trace.frames(data)
        self.assertNotIn("viFallback", old[2])
        self.assertEqual(old[2]["intervalNs"], 3 << 30)
        data[60:64] = b"M052"
        rows, *_ = trace.frames(data)
        self.assertEqual([(r["intervalNs"], r["cushionUs"], r["targetShiftNs"], r["highRateHint"],
                           r["viFallback"], r["guestFlags"]) for r in rows], [
            (500_000_000, 15_875, 133_780, True, False, 81),
            (16_480_555, 16_000, 133_780, False, False, 81),
            (0, 16_000, 133_780, True, True, 81),
            (8_241_000, 0, None, False, True, 81)])
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "trace.zip", Path(temp) / "out"
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("metadata.txt", "version=0.5.2\n")
                z.writestr("frames.bin", data)
            summary = trace.analyze(src, out)
            self.assertIn("TLS 0.5.2", summary)
            self.assertIn("Guest VI fallback during compensation · 2 of 4 pictures", summary)
            self.assertIn("Peak buffer 16.00 ms · High-rate request active on 2 pictures", summary)
            events = json.loads((out / "trace.json").read_text())["traceEvents"]
            self.assertEqual([e["args"]["viFallback"] for e in events if e["name"] == "Enqueue"],
                             [False, False, True, True])

    def test_event_samples(self):
        def event(i, flags=0, event_id=0):
            return {"links": ((event_id & 65535) << 16) | 1,
                    "learned": (event_id & 0xffff0000) | 2,
                    "fallback": ((flags | trace.SAMPLED) << 24) | 3,
                    "displayNs": 20_000_000 + (i + int(i >= 4)) * 16_666_667}
        seq = 0x89abcdef
        active = trace.CINEMATIC | trace.FOREGROUND
        data = capture({1: event(1, trace.FIELD_MODE | trace.STEADY_CLOCK), 2: event(2, active, seq),
                        3: event(3, active | trace.ELIGIBLE, seq),
                        4: dict(event(4, active | trace.ACCELERATED, seq), rendererUs=(0x80006400 << 32) | 999),
                        5: event(5, active, seq), 6: event(6, trace.FIELD_MODE | trace.STEADY_CLOCK),
                        7: dict(event(7, active, seq), segment=2), 8: dict(event(8), segment=2)}, version=2)
        # The same bits in a legacy capture remain full-width counters.
        old, *_ = trace.frames(data)
        self.assertEqual(old[3]["links"], 0xcdef0001)
        self.assertEqual(old[3]["uploadKiB"], 0x80006400)
        self.assertIsNone(old[3]["streamed"])
        self.assertIsNone(old[3]["guestFlags"])
        data[48:52] = b"EV22"
        rows, *_ = trace.frames(data)
        trace.measure(rows)
        self.assertEqual([rows[3][k] for k in ("links", "learned", "fallback", "rendererUs", "uploadKiB",
                                             "streamed", "eventId")], [1, 2, 3, 999, 25600, True, seq])
        self.assertFalse(rows[0]["streamed"])
        self.assertEqual([r["guestEdge"] for r in rows], ["", "Event start", "", "Fast-forward start",
                                                           "Fast-forward end", "Event end", "", "Event end"])
        info, _ = trace.report(rows, [])
        self.assertIn("Drift compensation · 2 pictures", info)
        for part in ("Event 89ABCDEF", "Fast-forward · Known intervals 1 · 1 over 25 ms",
                     "Fast-forward start (1) ±250 ms · Known intervals 5 · 1 over 25 ms",
                     "Pictures with streamed texture uploads 1", "Links 8"):
            self.assertIn(part, info)
        self.assertTrue(any(e.get("args", {}).get("eventId") == seq for e in trace.trace_events(rows)))

    def test_layout(self):
        self.assertEqual((trace.HEADER.size, trace.RECORD.size, len(trace.FIELDS)), (128, 256, 44))
        data = capture({1:{},2:{"rendererUs":13001, "intervalNs":16820555},3:{"flags":trace.EVICTED}})
        self.assertEqual(int.from_bytes(data[128+256+240:128+256+248],"little"),13001)
        self.assertEqual(int.from_bytes(data[128+256+248:128+256+256],"little"),16820555)
        self.assertEqual(int.from_bytes(data[128+512+128:128+512+132],"little"),2)

    def test_report_and_zip(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            out = root / "report"
            src = root / "capture.zip"
            raw = fixture(src)
            result = trace.analyze(src, out)
            self.assertEqual((out / "frames.bin").read_bytes(), raw)
            self.assertIn("Known screen intervals 3", result)
            self.assertIn("Gaps over 25 ms 1 (33.33%)", result)
            self.assertIn("1 game thumbnails", result)
            self.assertIn("Queue evictions 1", result)
            self.assertIn("User marks (1)", result)
            self.assertIn("Consecutive real display pairs 1", result)
            self.assertIn("Spans across missing samples 1 (1 over 25 ms)", result)
            text = (out / "index.html").read_text(encoding="utf8")
            self.assertNotIn("<script>alert(", text)
            self.assertIn("&lt;script&gt;alert(", text)
            self.assertIn("iVBORw0KGgo", text)
            with (out / "frames.csv").open(encoding="utf8") as fp:
                rows = list(csv.DictReader(fp))
            self.assertEqual(rows[3]["gapMs"], "33.333334")
            self.assertEqual(rows[3]["mark"], "True")
            self.assertEqual(rows[3]["gpuLeadMs"], "17.0")
            self.assertEqual(rows[5]["gapMs"], "")
            self.assertEqual(rows[5]["uncertainMs"], "33.333334")
            self.assertEqual(rows[7]["gapMs"], "")
            events = json.loads((out / "trace.json").read_text())["traceEvents"]
            self.assertIn("User mark", [ev["name"] for ev in events])
            self.assertTrue(any(ev.get("dur") == 300 and ev["name"] == "Swap" for ev in events))
            self.assertIn("0 game thumbnails", trace.analyze(out / "frames.bin", out))
            self.assertEqual((out / "frames.bin").read_bytes(), raw)

    def test_wrap_gap_and_resume(self):
        rows, *_ = trace.frames(capture({1:{}, 2:{}, 3:{}, 16382:{}, 16384:{}, 16385:{}, 16386:{}}))
        trace.measure(rows)
        self.assertEqual([r["id"] for r in rows], [3, 16382, 16384, 16385, 16386])
        self.assertEqual([r["gapMs"] for r in rows], [None, None, None, 16.666667, 16.666667])
        rows, *_ = trace.frames(capture({1:{},2:{"displayNs":800000000},3:{"displayNs":700000000}}))
        trace.measure(rows)
        self.assertEqual(sum(r["discontinuity"] for r in rows), 2)

    def test_spacing(self):
        raw = capture({1:{"flags":77 | trace.INVALID,"displayNs":0,"swapBeginNs":20_000_000},
                       2:{"flags":trace.EVICTED, "displayNs":0}, 3:{"swapBeginNs":29_000_000},
                       4:{"segment":2}, 5:{"segment":2}, 6:{"segment":2}})
        rows, *_ = trace.frames(raw)
        trace.measure(rows)
        self.assertEqual([r["spacingMs"] for r in rows[:4]], [None, None, 9.0, None])
        self.assertEqual([r["nextSwapMs"] for r in rows[:3]], [9.0, None, None])
        summary, _ = trace.report(rows, [])
        self.assertIn("Invalid display timestamp   ·   1/1 under 11 ms", summary)
        self.assertIn("Valid display timestamp   ·   0/1 under 11 ms", summary)

    def test_missing_display(self):
        rows, *_ = trace.frames(capture({1:{"displayNs":0}}))
        trace.measure(rows)
        summary, long = trace.report(rows, [])
        self.assertEqual(long, [])
        self.assertIn("0 (—)", summary)

    def test_invalid_midpoint_run_and_mark(self):
        entries = {i:{} for i in range(1, 12)}
        for i in (3, 5, 7):
            entries[i] = {"flags":77 | trace.INVALID | trace.PACING16, "displayNs":0}
        entries[5]["flags"] |= trace.MARK | trace.SPACING_GUARD
        entries[7]["flags"] |= trace.SPACING_GUARD | trace.REPHASE
        entries[8]["displayNs"] = 8 * 16_666_667 + 12_000_000  # 25.33 ms real span
        raw = capture(entries)
        rows, *_ = trace.frames(raw)
        trace.measure(rows)
        runs = trace.missing_runs(rows)
        self.assertEqual(list(runs), [3])
        run = runs[3]
        self.assertEqual((run["index"], run["n"], run["twice"]), (2, 3, 2))
        self.assertAlmostEqual(run["ms"], 92, places=4)
        self.assertEqual([r["id"] for r in rows if r["invalidRun"]], list(range(3, 9)))
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "capture.zip", Path(temp) / "out"
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("frames.bin", raw)
                z.writestr("metadata.txt", "version=0.16\n")
            summary = trace.analyze(src, out)
            self.assertIn("Gaps over 25 ms 0", summary)
            self.assertIn("Spans across missing samples 3 (3 over 25 ms)", summary)
            self.assertIn("Inside run #3  3 invalid midpoints over 0.092 s", summary)
            self.assertIn("2/3 real spans near 2×", summary)
            self.assertIn("15 ms spacing guard applied 2   ·   Queue rephased 1", summary)
            html = (out / "index.html").read_text(encoding="utf8")
            self.assertIn("<title>Gameplay trace · TLS 0.16</title>", html)
            self.assertIn('<select id="missing"', html)

    def test_midpoint_run_discontinuities(self):
        for key, change in [(5, {"flags":77}), (5, {"flags":trace.MIDDLE}),
                            (5, {"flags":trace.MIDDLE | trace.EVICTED}),
                            (5, {"flags":trace.MIDDLE | trace.FAILED}),
                            (5, {"segment":2}), (5, {"enqueueNs":0}),
                            (6, {"displayNs":0}), (6, {"displayNs":1})]:
            with self.subTest(picture=key, change=change):
                entries = {i:{} for i in range(1, 10)}
                for i in (3, 5, 7):
                    entries[i] = {"flags":77 | trace.INVALID, "displayNs":0}
                entries[key].update(change)
                rows, *_ = trace.frames(capture(entries))
                trace.measure(rows)
                self.assertFalse(trace.missing_runs(rows))

    def test_motion_and_clusters(self):
        # #3 was evicted, #6 has no display time. Both intervals across
        # these frames have the same length but only #4 is a known jump.
        raw = capture({1:{"displayNs":100_000_000}, 2:{"displayNs":140_000_000},
                       3:{"flags":trace.EVICTED, "displayNs":0}, 4:{"displayNs":156_000_000},
                       5:{"displayNs":220_000_000}, 6:{"flags":76 | trace.INVALID, "displayNs":0},
                       7:{"displayNs":236_000_000}, 8:{"displayNs":500_000_000},
                       9:{"segment":2, "displayNs":540_000_000},
                       10:{"segment":2,"displayNs":590_000_000}})
        rows, *_ = trace.frames(raw)
        trace.measure(rows)
        self.assertEqual([r["advance"] for r in rows], [None,1,None,2,1,None,None,1,None,1])
        self.assertEqual([r["id"] for r in rows if r["normalJump"]], [4])
        self.assertEqual(rows[6]["uncertainMs"], 16.)
        groups = trace.hold_clusters(rows)
        self.assertEqual(list(groups), [4])
        self.assertEqual(groups[4]["holds"], 2)
        self.assertEqual(groups[4]["jumps"], 1)
        self.assertEqual(groups[4]["ms"], 120.)
        self.assertAlmostEqual(groups[4]["excess"], 104 - 2*1000/60)

    def test_mark_windows_follow_display(self):
        # Display at the mark endpoint is included. The three-second
        # lower bound and displays after the mark are excluded.
        entries = {i:{"enqueueNs":i*16_000_000, "displayNs":i*16_000_000 + 16_000_000}
                   for i in range(1, 195)}
        entries[1]["displayNs"] -= 12_000_000  # #2 has a 28 ms hold
        entries[4]["displayNs"] += 13_000_000  # #4 has a 29 ms hold
        entries[5].update(flags=77 | trace.MARK | trace.INVALID, displayNs=0)
        entries[191].update(flags=77 | trace.MARK, enqueueNs=3_048_000_000)
        entries[192]["flags"] = 76 | trace.MARK
        entries[193].update(segment=2, flags=77 | trace.MARK)
        entries[194]["segment"] = 2
        rows, *_ = trace.frames(capture(entries))
        trace.measure(rows)
        first, lower, later, reset = trace.mark_windows(rows).values()
        self.assertEqual((first["holds"], first["peak"], first["unknown"]), (1, 1, 0))
        self.assertEqual((lower["holds"], lower["peak"], lower["unknown"]), (1, 3, 1))
        self.assertEqual(later["first"], 3)
        self.assertEqual(reset["known"], 0)
        self.assertEqual(later["after"]["known"], 1)
        self.assertEqual(reset["after"]["known"], 1)

    def test_mark_separates_field_cuts_and_following_fast_forward(self):
        # Two field-mode cuts 2.5 s before the tap, then a new event.
        # One hold ends after the tap even though it was enqueued before it.
        entries = {}
        for i in range(1, 265):
            display_ms = 16*i + 16*(int(i >= 32) + int(i >= 33) + int(i >= 190)
                                    + int(i >= 250) + int(i >= 251))
            field = trace.FIELD_MODE if i < 190 else trace.FOREGROUND | trace.ACCELERATED
            entries[i] = dict(displayNs=display_ms*1_000_000, enqueueNs=(display_ms-40)*1_000_000 if i>=3 else i*1_000_000,
                              fallback=(trace.SAMPLED | field) << 24, links=0 if i < 190 else 447 << 16,
                              cut=int(i in (32, 33, 189)))
        mark_ns = entries[250]["displayNs"] - 1_000_000_000
        entries[191].update(enqueueNs=mark_ns, flags=77 | trace.MARK)
        data = capture(entries, version=2)
        data[48:52] = b"EV22"
        rows, *_ = trace.frames(data)
        trace.measure(rows)
        info = trace.mark_windows(rows)[190]
        self.assertEqual((info["holds"], info["cutHolds"], info["peak"]), (2, 2, 31))
        self.assertIn("Field mode", info["summary"])
        self.assertIn("2 holds at a camera cut or the next picture", info["summary"])
        after = info["after"]
        self.assertEqual((after["holds"], after["cutHolds"], after["peak"]), (2, 1, 189))
        self.assertIn("Fast-forward", after["summary"])
        self.assertIn("Event 000001BF", after["summary"])
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "capture.zip", Path(temp) / "out"
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("frames.bin", data)
                z.writestr("metadata.txt", "version=0.23\n")
            summary = trace.analyze(src, out)
            html = (out / "index.html").read_text(encoding="utf8")
            self.assertIn("<title>Gameplay trace · TLS 0.23</title>", html)
            self.assertIn('id="afterPeak"', html)
            for part in (info, after):
                self.assertIn(part["summary"], summary)
                self.assertIn(part["summary"], html)

    def test_017_gpu_flags(self):
        flags = 76 | trace.GPU_POLICY | trace.PACING16 | trace.HIGH_PRIORITY | trace.FENCE_POLL | (127 << 25)
        raw = capture({1:{"flags":flags | 1 | trace.EARLY_FLUSH | trace.SPACING_GUARD | trace.FENCE_PENDING,
                          "gpuNs":70_000_000, "displayNs":95_000_000},
                       2:{"flags":flags | trace.EARLY_FLUSH, "swapEndNs":70_500_000, "displayNs":111_000_000},
                       3:{"flags":flags | trace.GPU_BACKLOG | trace.PRESSURE_SKIP, "displayNs":127_000_000}})
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "capture.zip", Path(temp) / "out"
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("frames.bin", raw)
                z.writestr("metadata.txt", "version=0.17\n")
            summary = trace.analyze(src, out)
            for part in ("15.5 ms spacing guard applied 1", "Game frames flushed early 1",
                         "Midpoints skipped for GPU pressure 1", "Write fences pending at dequeue 1 of 3",
                         "High priority confirmed on 3", "outstanding before replay on 1",
                         "1/1 timed returns within 1 ms", "1 pending   ·   0 ready   ·   0 unknown"):
                self.assertIn(part, summary)
            html = (out / "index.html").read_text(encoding="utf8")
            self.assertIn("<title>Gameplay trace · TLS 0.17</title>", html)
            for control in ("gpuButton", "clusters", "jumps", "markPeak"):
                self.assertIn(f'id="{control}"', html)

    def test_v1_width_and_upload_flags(self):
        legacy = capture({1:{"width":0xFFFF0780, "rendererUs":(3 << 32) | 9200}})
        rows, *_ = trace.frames(legacy)
        self.assertEqual(rows[0]["rendererUs"], (3 << 32) | 9200)
        self.assertEqual(rows[0]["width"], 0xFFFF0780)
        self.assertIsNone(rows[0]["activity"])
        self.assertIsNone(rows[0]["allocations"])
        raw = capture({1:{}, 2:{"flags":76 | (60 << 19) | (127 << 25), "displayNs":140_000_000}})
        rows, *_ = trace.frames(raw)
        trace.measure(rows)
        self.assertEqual((rows[1]["allocations"], rows[1]["uploadBlocks"]), (60, 127))
        self.assertIsNone(rows[1]["uploadKiB"])
        self.assertIn("peak allocations 60 · peak upload >15.75 MiB", trace.observations(rows, 1))

    def test_v2_fields_and_report(self):
        bits = 0xff | trace.POLICY18 | trace.CUT_ADJUSTED
        flags = 76 | trace.GPU_POLICY | trace.PACING16 | trace.SPACING_GUARD | (63 << 19) | (127 << 25)
        raw = capture({1:{}, 2:{"flags":flags, "cut":1, "depthAtEnqueue":(bits << 16) | 3,
                               "depthAtDequeue":(65535 << 16) | 1, "width":(1005 << 16) | 1920,
                               "height":(2700 << 16) | 1344, "rendererUs":(17001 << 32) | 46111},
                       3:{"displayNs":103_333_334}}, version=2)
        rows, *_ = trace.frames(raw)
        trace.measure(rows)
        row = rows[1]
        self.assertEqual([row[k] for k, _, _ in trace.PACKED], [3, 1, 1920, 1344, 46111])
        self.assertEqual([row[k] for _, k, _ in trace.PACKED], [bits, 65535, 1005, 2700, 17001])
        self.assertEqual(row["afterCutMs"], 50.)
        self.assertEqual(trace.activity_names(bits), list(trace.ACTIVITIES))
        self.assertEqual(trace.activity_names(0x300), [])
        summary, _ = trace.report(rows, [])
        for part in ("0.18 pacing", "Cut timing adjusted on 1", "Peak upload 17,001 KiB",
                     "texture wait 65.535+ ms", "THP decode", "Blocking DVD request", "Movie task update"):
            self.assertIn(part, summary)
        with tempfile.TemporaryDirectory() as temp:
            src, out = Path(temp) / "capture.zip", Path(temp) / "out"
            with ZipFile(src, "w", ZIP_DEFLATED) as z:
                z.writestr("frames.bin", raw)
                z.writestr("metadata.txt", "version=0.18\n")
            trace.analyze(src, out)
            html = (out / "index.html").read_text(encoding="utf8")
            self.assertIn("<title>Gameplay trace · TLS 0.18</title>", html)
            self.assertIn('id="cuts"', html)
            self.assertIn('id="uneven"', html)
            events = json.loads((out / "trace.json").read_text())["traceEvents"]
            enqueue = [ev["args"] for ev in events if ev["name"] == "Enqueue"]
            self.assertEqual(enqueue[1]["uploadKiB"], 17001)
            self.assertEqual(enqueue[1]["width"], 1920)

    def test_cut_followup_and_hold_cost(self):
        entries = {i:{"displayNs":ms*1_000_000, "cut":1}
                   for i, ms in enumerate((30, 55, 88, 130, 173, 190, 207, 224, 241, 258), 1)}
        entries[6]["segment"] = 2
        entries[8].update(flags=trace.EVICTED, displayNs=0)
        entries[9]["cut"] = 0
        rows, *_ = trace.frames(capture(entries))
        trace.measure(rows)
        self.assertEqual([r["afterCutMs"] for r in rows], [25, 33, 42, 43, None, None, None, None, None, None])
        summary, _ = trace.report(rows, [])
        self.assertIn("4/9 measured   ·   3 over 25 ms   ·   1 over 42 ms", summary)
        self.assertIsNone(trace.hold_cost([]))
        self.assertEqual(trace.hold_cost([16, 16, 25]), 0.)
        self.assertAlmostEqual(trace.hold_cost([16, 16, 32]), 15_000)
        self.assertAlmostEqual(trace.hold_cost([50]), 40_000)

    def test_nonoverlapping_120hz_pairs(self):
        times = (0, 25, 33, 58, 66, 83, 91, 116, 124, 149, 157, 182, 190)
        entries = {i:{"displayNs":(ms+30)*1_000_000, "refreshNs":8_333_333}
                   for i, ms in enumerate(times, 1)}
        entries[10]["refreshNs"] = 16_666_667
        entries[12].update(flags=trace.INVALID, displayNs=0)
        rows, *_ = trace.frames(capture(entries))
        trace.measure(rows)
        self.assertEqual([(r["id"],r["unevenPair"]) for r in rows if r["unevenPair"] not in (None, "end")],
                         [(2, "long-short"), (4, "long-short"), (7, "short-long")])
        summary, _ = trace.report(rows, [])
        self.assertIn("2 long then short   ·   1 short then long", summary)
        self.assertIn("Excess hold time 0.00", summary)

    def test_invalid_files(self):
        with self.assertRaises(ValueError):
            trace.frames(capture({1:{}}, version=3))
        for data in (b"bad", bytes(128 + 256 * 16384), capture({1:{"enqueueNs":0}})):
            with self.assertRaises(ValueError):
                trace.frames(data)
        with self.assertRaises(ValueError):
            trace.decode_scenes(scenes(), {4:0}, 456)
        with tempfile.TemporaryDirectory() as temp:
            src = Path(temp) / "bad.zip"
            for name, data in [("../frames.bin", b"x"), ("frames.bin", bytes(8*1024*1024+1)),
                               ("metadata.txt", bytes(16385)), ("other", b"x")]:
                with ZipFile(src,"w",ZIP_DEFLATED) as z:
                    z.writestr(name, data)
                with self.assertRaises(ValueError):
                    trace.read_capture(src)
            self.assertFalse((Path(temp) / "frames.bin").exists())


if __name__ == "__main__":
    unittest.main()
