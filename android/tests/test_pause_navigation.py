"""Run the same input handling used by the Android pause menu."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class PauseNavigationTest(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK needed for pause menu checks")
    def test_pause_navigation(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", tmp, root / "java/PauseNavigation.java",
                            root / "tests/PauseNavigationTest.java"], check=True)
            subprocess.run(["java", "-cp", tmp, "org.laststory.nativeport.PauseNavigationTest"], check=True)
