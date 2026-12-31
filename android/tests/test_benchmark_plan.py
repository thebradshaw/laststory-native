"""Test benchmark schedules and scoring with local synthetic captures."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class BenchmarkPlanTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK needed for benchmark checks")
    def test_plan(self):
        root = Path(__file__).resolve().parents[1]
        sources = [root / "java" / name for name in
                   ("GraphicsOptions.java", "BenchmarkScore.java", "BenchmarkPlan.java")]
        sources.extend(root / "tests" / name for name in ("BenchmarkScoreTest.java", "BenchmarkPlanTest.java"))
        with tempfile.TemporaryDirectory() as temp:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", temp, *sources], check=True)
            subprocess.run(["java", "-cp", temp, "org.laststory.nativeport.BenchmarkPlanTest", temp], check=True)
