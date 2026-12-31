"""Exercise texture pack installation with a fake document provider and synthetic DDS files."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ANDROID = Path(__file__).resolve().parents[1]


@unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK required")
class TexturePackTests(unittest.TestCase):
    def test_install_and_switch(self):
        with tempfile.TemporaryDirectory() as out:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", out,
                            ANDROID / "java/UndubFiles.java", ANDROID / "java/UndubDelta.java",
                            ANDROID / "java/TexturePack.java", ANDROID / "tests/TexturePackTest.java"],
                           check=True)
            subprocess.run(["java", "-cp", out, "org.laststory.nativeport.TexturePackTest", out],
                           check=True, timeout=60)
