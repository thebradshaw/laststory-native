"""Exercise the timing-only benchmark splitter with synthetic phone data."""
from pathlib import Path
import stat
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

with patch.object(sys, "path", [str(Path(__file__).resolve().parents[1] / "tools"), *sys.path]):
    import benchmark_trace as bench
    import gameplay_trace as trace


def fixture(i):
    period = 16_666_667
    perf, graphics = [(3, 12), (16387, 12), (3, 556)][i // 2]
    data = bytearray(bench.FRAMES)
    trace.HEADER.pack_into(data, 0, b"TLSFRM15", 2, 128, 256, 16384, 246, perf, graphics, i+1)
    for pid in range(1, 247):
        t = pid * period
        row = dict(id=pid, gameFrame=(pid+1)//2, enqueueNs=t, flags=76 | pid % 2,
                   beginNs=t+1000, dueNs=t+2000, targetNs=t+period, blitEndNs=t+1500,
                   swapBeginNs=t+2000, swapEndNs=t+2200, displayNs=t+period, periodNs=period,
                   depthAtEnqueue=1, depthAtDequeue=1, width=1920, height=1344, segment=1)
        trace.RECORD.pack_into(data, 128 + (pid-1)*256, *(row.get(k, 0) for k in trace.FIELDS))
    scene = "fast_forward\n40000000 a_down\n90000000 accelerated" if i % 2 else "cutscene"
    events = (f"0 boot\n1 title\n2 event_0000018f\n{2*period} {scene}\n{62*period} transition\n"
              f"{122*period} gameplay\n{125*period} motion\n{242*period} done\n")
    meta = (f"version=0.20\ngraphics={graphics}\nperformance={perf}\npass={i}\n"
            "result=Complete\neligible=true\n")
    return {f"pass{i}/events.tsv": events.encode(), f"pass{i}/frames.bin": data,
            f"pass{i}/metadata.txt": meta.encode()}


class BenchmarkTraceTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.src, self.out = self.root / "suite.zip", self.root / "new"

    def write(self, extra, summary=True):
        with zipfile.ZipFile(self.src, "w", zipfile.ZIP_DEFLATED) as z:
            if summary:
                z.writestr("summary.txt", "Phone · Finished")
            for key, data in extra.items():
                z.writestr(key, data)

    def rejected(self):
        with self.assertRaises((ValueError, zipfile.BadZipFile)):
            bench.split(self.src, self.out)
        self.assertFalse(self.out.exists())

    def test_all_passes(self):
        parts = {}
        for i in range(6):
            parts.update(fixture(i))
        self.write(parts)
        index = bench.split(self.src, self.out)
        self.assertEqual(len(index), 6)
        for name, info in index.items():
            self.assertEqual(info["route"]["event"], "0000018f")
            raw = trace.read_capture(self.out / info["fixture"])["frames.bin"]
            self.assertEqual(raw, parts[name + "/frames.bin"])
            self.assertEqual((self.out / name / "frames.bin").read_bytes(), raw)
        with self.assertRaises(FileExistsError):
            bench.split(self.src, self.out)

    def test_extended_cadence_preset(self):
        parts = fixture(2)
        key = "pass2/metadata.txt"
        parts[key] = parts[key].replace(b"0.20", b"0.5.2").replace(b"16387", b"131075") + b"prepared_sources=97\n"
        ring = parts["pass2/frames.bin"]
        struct.pack_into("<I", ring, 32, 131075)
        ring[48:64] = b"EV22\0\0\0\0C051M052"
        self.assertIn("fixture", bench.inspect(parts, 2))

    def test_fallback_only_gameplay(self):
        parts = fixture(1)
        key = "pass1/metadata.txt"
        parts[key] = parts[key].replace(b"true", b"false").replace(b"0.20", b"0.26")
        data = parts["pass1/frames.bin"]
        data[48:52] = b"EV22"
        for pid in range(1, 247):
            struct.pack_into("<4I", data, 128 + (pid - 1) * 256 + 140,
                             100, 3 << 16, 1 + (9 << 16), 100 + (7 << 24))
        self.write(parts)
        info = bench.split(self.src, self.out)["pass1"]
        self.assertNotIn("fixture", info)
        self.assertEqual(info["reason"], "Only fallback shaders during gameplay")
        self.assertEqual(info["shaders"], dict(draws=24600, fallback=24600, links=0, learned=246))
        self.assertEqual(info["gameplay_shaders"], dict(draws=12000, fallback=12000, links=0, learned=120))

    def test_draws_sidecar_in_pass(self):
        parts = fixture(1)
        key = "pass1/metadata.txt"
        parts[key] = parts[key].replace(b"0.20", b"0.47") + b"prepared_sources=80\n"
        calls = trace.DRAW_HEADER + b"\n1,1,8,1,8,1,1,8,1,39,0,0,8,0\n123,62,3,1,3,1,1,3,1,11,0,0,3,0\n"
        parts["pass1/draws.csv"] = calls
        self.write(parts)
        info = bench.split(self.src, self.out)["pass1"]
        self.assertIn("fixture", info)
        self.assertEqual(info["multi_piece_calls"]["callsSaved"], 9)
        self.assertEqual(info["gameplay_multi_piece_calls"]["callsSaved"], 2)
        self.assertEqual((self.out / "pass1/draws.csv").read_bytes(), calls)
        summary = trace.analyze(self.out / "pass1/frames.bin", self.root / "report")
        self.assertIn("0.46 modeled 11", summary)
        self.assertIn("Saved 9", summary)

    def test_reject_mismatched_draws(self):
        key = "pass0/draws.csv"
        calls = trace.DRAW_HEADER + b"\n1,99,8,1,8,1,1,8,1,39,0,0,8,0\n"
        self.write({key: calls})
        self.rejected()
        self.write({**fixture(0), key: calls})
        self.rejected()

    def test_target_pairs_on_partial_run(self):
        # A partial display report can still have complete request times.
        parts = fixture(1)
        key = "pass1/metadata.txt"
        parts[key] = parts[key].replace(b"true", b"false")
        self.write(parts)
        info = bench.split(self.src, self.out)["pass1"]
        self.assertNotIn("fixture", info)
        rows = trace.frames(parts["pass1/frames.bin"])[0]
        lines = ["id,originalNs,protectedNs,extended"]
        for a in rows:
            due = a["targetNs"]
            shift = int(a["id"] in (62, 122, 242))
            lines.append(f"{a['id']},{due},{due + shift * 7000000},{shift}")
        with patch.object(bench.subprocess, "run") as run:
            run.return_value.stdout = "\n".join(lines)
            result = bench.compare_targets(self.out, "pass1", info, "replay")
            self.assertEqual([(v["swaps"], v["changed"]) for v in result.values()],
                             [(60, 0), (60, 1), (120, 1)])
            self.assertEqual(result["transition"]["max_shift_ns"], 7000000)
            self.assertEqual((self.out / "pass1/targets.csv").read_text(), run.return_value.stdout)
            for broken in (lines[:-1], lines[:1]+lines[2:]+lines[1:2],
                           lines[:1]+["1,1,0,0"]+lines[2:]):
                run.return_value.stdout = "\n".join(broken)
                with self.assertRaises(ValueError):
                    bench.compare_targets(self.out, "pass1", info, "replay")

    def test_partial_and_unverified(self):
        parts = {"pass0/events.tsv": b"0 boot\n"}
        for i in (1, 2, 3, 4):
            parts.update(fixture(i))
        parts["pass1/events.tsv"] = parts["pass1/events.tsv"].replace(b"90000000 accelerated\n", b"")
        parts["pass2/metadata.txt"] = parts["pass2/metadata.txt"].replace(b"true", b"false")
        parts["pass3/events.tsv"] = parts["pass3/events.tsv"].replace(b"done", b"field_lost")
        parts["pass4/frames.bin"][128 + 5 * 256 + 180] = 0
        self.write(parts)
        index = bench.split(self.src, self.out)
        self.assertTrue(all("reason" in value for value in index.values()))
        self.assertEqual((self.out / "pass0/events.tsv").read_bytes(), b"0 boot\n")
        self.assertEqual(list((self.out / "qa").iterdir()), [])

    def test_reject_unsafe(self):
        for key in ("../summary.txt", "/summary.txt", "pass6/events.tsv", "pass0/scenes.bin",
                    "pass1/nand/save", "pass0/frames.bin"):
            self.write({key: b"bad"})
            self.rejected()
        self.write({}, summary=False)
        self.rejected()
        self.write({"pass0/events.tsv": b"x" * 65537})
        self.rejected()
        link = zipfile.ZipInfo("pass1/metadata.txt")
        link.external_attr = (stat.S_IFLNK | 0o777) << 16
        self.write({link: b"other"})
        self.rejected()
        self.write({})
        with self.assertWarns(UserWarning), zipfile.ZipFile(self.src, "a") as z:
            z.writestr("summary.txt", "twice")
        self.rejected()

    def test_crc(self):
        with zipfile.ZipFile(self.src, "w") as z:
            z.writestr("summary.txt", "private")
        self.src.write_bytes(self.src.read_bytes().replace(b"private", b"corrupt"))
        self.rejected()
