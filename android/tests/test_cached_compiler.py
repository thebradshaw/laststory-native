"""Exercise the Android object cache and link invocation without game data."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest


class CachedCompilerTests(unittest.TestCase):
    @unittest.skipUnless(os.name == "posix" and shutil.which("javac") and shutil.which("java"),
                         "requires POSIX and a JDK")
    def test_cache(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cache test ") as temp:
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", temp,
                            root / "device/java/CachedCompiler.java",
                            root / "device/java/GameObjectCache.java",
                            root / "tests/CachedCompilerTest.java"], check=True)
            subprocess.run(["java", "-ea", "-cp", temp, "org.laststory.nativeport.CachedCompilerTest",
                            temp], check=True, timeout=30)
