"""Exercise the launcher import and its actual JNI decoder without a game or a patch."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ANDROID = Path(__file__).resolve().parents[1]


@unittest.skipUnless(sys.platform.startswith("linux") and shutil.which("javac") and shutil.which("cmake"),
                     "Linux JDK and CMake required for undub JNI tests")
class UndubTests(unittest.TestCase):
    def test_import_and_switch(self):
        env = os.environ.copy()
        env.setdefault("JAVA_HOME", str(Path(shutil.which("javac")).resolve().parents[1]))
        with tempfile.TemporaryDirectory() as td:
            out = Path(td)
            subprocess.run([sys.executable, ANDROID / "rvz_codecs.py"], check=True)
            subprocess.run(["cmake", "-S", ANDROID / "undub", "-B", out], env=env, check=True)
            subprocess.run(["cmake", "--build", out, "--parallel", "2"], check=True)
            subprocess.run(["javac", "-d", out, ANDROID / "java/UndubFiles.java",
                            ANDROID / "java/UndubDelta.java", ANDROID / "tests/UndubFilesTest.java"], check=True)
            subprocess.run(["java", "-Xcheck:jni", f"-Djava.library.path={td}", "-cp", out,
                            "org.laststory.nativeport.UndubFilesTest", out], check=True, timeout=90)
