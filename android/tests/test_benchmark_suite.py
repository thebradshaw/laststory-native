"""Native scripted input through Java scoring, ZIP export and offline QA import."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


class SuiteTests(unittest.TestCase):
    @unittest.skipUnless(all(shutil.which(cmd) for cmd in ("c++", "javac", "java")), "C++ and JDK required")
    def test_suite(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            for name in ("benchmark_event", "benchmark_field", "benchmark_route"):
                subprocess.run(["c++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", root / "native",
                                root / "tests" / (name + ".cpp"), "-o", folder / name], check=True)
                subprocess.run([folder / name, temp], check=True)
            classes = ("GraphicsOptions", "BenchmarkPlan", "BenchmarkScore", "TraceArchive", "BenchmarkArchive")
            subprocess.run(["javac", "-d", temp, "-encoding", "UTF-8", root / "tests/BenchmarkSuiteTest.java",
                            *(root / "java" / (c + ".java") for c in classes)], check=True)
            subprocess.run(["java", "-cp", temp, "org.laststory.nativeport.BenchmarkSuiteTest", temp], check=True)
            result = folder / "output"
            subprocess.run([sys.executable, root / "tools/benchmark_trace.py", "--input", folder / "suite.zip",
                            "--out", result], check=True)
            index = json.loads((result / "index.json").read_text())
            self.assertEqual(len(index), 6)
            for name, info in index.items():
                self.assertEqual(info["fixture"], "qa/" + name + ".bin")
                self.assertEqual(info["audio_mode"], 1)
                self.assertEqual((info["version"], info["cpu"], info["llvm"], info["optimisation"]),
                                 ("0.5.2", "device-wiikit", "21.1.8", "O1"))
                self.assertEqual((info["prepared_sources"], info["code_age_s"], info["code_bytes"]),
                                 (97, 600, 61215840))
                self.assertTrue(info["route"]["motion"])
                self.assertEqual(info["fast_forward"], int(name[-1]) % 2 == 1)
