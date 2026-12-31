"""Exercise the launcher's session report logic on a desktop JDK."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class PerformanceReportTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK needed for report checks")
    def test_report(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as temp:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", temp, root / "java/PerformanceReport.java",
                            root / "tests/PerformanceReportTest.java"], check=True)
            subprocess.run(["java", "-cp", temp, "org.laststory.nativeport.PerformanceReportTest",
                            Path(temp) / "latest.log"], check=True)
