"""Check that a previously compiled engine is invalidated on an app upgrade."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class RuntimeStampTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK needed")
    def test_stamp(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as temp:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", temp, root / "java/RuntimeStamp.java",
                            root / "tests/RuntimeStampTest.java"], check=True)
            subprocess.run(["java", "-ea", "-cp", temp, "org.laststory.nativeport.RuntimeStampTest",
                            temp], check=True)
