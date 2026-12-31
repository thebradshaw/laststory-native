"""Check benchmark exports without Android or game data."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class BenchmarkArchiveTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK needed for benchmark checks")
    def test_archive(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as temp:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", temp, root / "java/TraceArchive.java",
                            root / "java/BenchmarkArchive.java", root / "tests/BenchmarkArchiveTest.java"],
                           check=True)
            subprocess.run(["java", "-cp", temp, "org.laststory.nativeport.BenchmarkArchiveTest", temp],
                           check=True)
