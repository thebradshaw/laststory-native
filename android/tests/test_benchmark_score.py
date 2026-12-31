"""Exercise the same capture scorer used on the device."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class BenchmarkScoreTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK needed for benchmark checks")
    def test_score(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as temp:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", temp, root / "java/BenchmarkScore.java",
                            root / "tests/BenchmarkScoreTest.java"], check=True)
            subprocess.run(["java", "-cp", temp, "org.laststory.nativeport.BenchmarkScoreTest", temp],
                           check=True)
