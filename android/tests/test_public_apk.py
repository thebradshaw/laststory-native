"""Disc-free tests of the public Android build content check."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import warnings
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_public_apk as public


SYMBOLS = """_Z10f_80004000R10PPCContext T 12345 90
g_ppc_funcs D 123 10
g_ppc_hooks R 123 20
g_ppc_symbols R 123 10
SDL_main T 123 100
tls_portable B 123 1
_Z14tls_accelerateb T 123 20
"""
ARM64 = b"\x7fELF\x02\x01\x01" + bytes(9) + b"\x03\x00\xb7\x00"


class PublicApkTests(unittest.TestCase):
    def setUp(self):
        root = tempfile.TemporaryDirectory()
        self.addCleanup(root.cleanup)
        self.apk = Path(root.name) / "any-name.apk"
        self.files = {n: ARM64 if n in public.LIBS else b"fixture" for n in public.REQUIRED}
        self.files["res/mipmap-anydpi-v26/ic_launcher.xml"] = b"icon"
        self.files["res/drawable-xhdpi-v4/star.png"] = b"star"
        self.files["META-INF/TEST.SF"] = b"metadata"

    def check(self, symbols=SYMBOLS, extra=None):
        with zipfile.ZipFile(self.apk, "w") as z:
            for name, data in self.files.items():
                z.writestr(name, data)
            if extra:
                with warnings.catch_warnings():
                    warnings.simplefilter("ignore", UserWarning)
                    z.writestr(extra, b"unexpected")
        with patch.object(public.subprocess, "check_output", return_value=symbols):
            public.check_apk(self.apk, "llvm-nm")

    def test_hybrid(self):
        self.check()

    def test_static_or_missing_or_truncated_symbols(self):
        for output in ("", SYMBOLS + "_Z10f_80004024R10PPCContext T 246 10\n",
                       SYMBOLS.replace("D 123 10", "D 123 47ee0"),
                       SYMBOLS.replace("R 123 20", "R 123 c40"),
                       SYMBOLS.replace("tls_portable", "missing"), "invalid"):
            with self.subTest(output=output), self.assertRaises(ValueError):
                self.check(output)

    def test_packaged_inputs_and_ambiguous_names(self):
        for extra in ("assets/main.dol", "assets/LastWorld.sel", "TLS-Trace.zip", "classes2.dex",
                      "lib/x86_64/libmain.so", "lib/arm64-v8a/other.so", public.MAIN,
                      "res/raw/game.bin", "res/drawable/../secret.png", "META-INF/game.rvz"):
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                self.check(extra=extra)

    def test_missing_notice(self):
        del self.files["assets/notices.txt"]
        with self.assertRaisesRegex(ValueError, "Missing APK"):
            self.check()

    def test_wrong_architecture(self):
        self.files[public.MAIN] = ARM64[:-2] + b"\x3e\x00"
        with self.assertRaisesRegex(ValueError, "ARM64"):
            self.check()

    def test_no_ndk(self):
        with self.assertRaisesRegex(ValueError, "llvm-nm"):
            public.find_nm(self.apk.parent)


if __name__ == "__main__":
    unittest.main()
