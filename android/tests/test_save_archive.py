"""Compile the save implementation without Android or game files."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class SaveArchiveTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK required")
    def test_save_archive(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as temp:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", temp,
                            root / "java/SaveArchive.java", root / "tests/SaveArchiveTest.java"],
                           check=True)
            command = ["java", "-Xmx32m", "-cp", temp, "org.laststory.nativeport.SaveArchiveTest", temp]
            subprocess.run(command, check=True, timeout=30)
            if os.name == "posix":
                import fcntl
                with (Path(temp) / "save.lock").open("r+b") as held:
                    fcntl.lockf(held, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    subprocess.run(command + ["busy"], check=True, timeout=10)
