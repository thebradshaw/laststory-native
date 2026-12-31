"""Check fixed-size gameplay exports and POSIX locks without Android or a disc."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest


class TraceArchiveTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK needed for trace checks")
    def test_archive(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as temp:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", temp, root / "java/TraceArchive.java",
                            root / "tests/TraceArchiveTest.java"], check=True)
            command = ["java", "-cp", temp, "org.laststory.nativeport.TraceArchiveTest", temp]
            subprocess.run(command, check=True)
            if os.name == "posix":
                import fcntl
                with (Path(temp) / "trace15/frames.bin").open("r+b") as frames:
                    fcntl.lockf(frames, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    subprocess.run(command + ["busy"], check=True, timeout=10)
