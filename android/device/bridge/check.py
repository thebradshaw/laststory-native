#!/usr/bin/env python3
"""Optional Linux smoke test. Run with shared CPython 3.14 and a C compiler.

    python3.14 android/device/bridge/check.py path/to/staged/assets/wiikit

Build the same C launcher, check its API against Python.h, embed the Android
standard library, reject an invalid DOL and translate a four-instruction probe.
No retail files are needed. Uses temporary directories for all generated data.
"""
import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import sysconfig
import tempfile


def host_launcher(path):
    if sys.version_info[:2] != (3, 14) or sys.platform != "linux":
        raise SystemExit("Run with shared CPython 3.14 on Linux")
    cfg = sysconfig.get_config_var
    lib = Path(cfg("LIBDIR"))
    extensions = [importlib.util.find_spec(name).origin for name in ("_struct", "_bisect", "zlib")]
    subprocess.run([
        "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-I" + sysconfig.get_path("include"), "-include", "Python.h",
        Path(__file__).resolve().with_name("generator.c"),
        *(ext for ext in extensions if ext != "built-in"),
        "-L" + str(lib), "-Wl,-rpath," + str(lib), "-lpython3.14", "-o", path,
    ], check=True)


def check(stage, work, launcher):
    shutil.copyfile(stage / "python314.zip", work / "python314.zip")
    shutil.copytree(stage / "wiikit", work / "wiikit", ignore=shutil.ignore_patterns("__pycache__"))
    script = work / "translate.py"
    shutil.copyfile(stage / script.name, script)
    dol = work / "probe.dol"
    sel = work / "probe.sel"
    generated = work / "generated"
    # Mirror the synthetic lwz/addi/stw/blr fixture in android/build.py.
    data = bytearray(0x100)
    for offset, value in ((0, 0x100), (0x48, 0x80004000), (0x90, 16), (0xe0, 0x80004000)):
        struct.pack_into(">I", data, offset, value)
    dol.write_bytes(data + struct.pack(">4I", 0x80a30000, 0x38a50001, 0x90a40000, 0x4e800020))
    sel.write_bytes(bytes(0x58))

    def run(*args):
        env = dict(os.environ, PYTHONHOME="/missing", PYTHONPATH="/missing")
        return subprocess.run([*launcher, *args], cwd=work, env=env, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)

    assert run().returncode == 2
    rejected = run(dol, sel, generated)
    assert rejected.returncode != 0 and "Expected the unmodified USA main.dol" in rejected.stdout, rejected.stdout
    assert not generated.exists()
    # Exercise WiiKit directly on the same synthetic input. The production
    # translator only accepts one specific retail revision.
    script.write_text('''import sys, runpy, _struct, _bisect, zlib
from pathlib import Path
assert sys.flags.isolated and sys.flags.no_site and sys.flags.dont_write_bytecode
assert sys.path == ["python314.zip", "."], sys.path
assert all(m.__spec__.origin == "built-in" for m in (_struct, _bisect, zlib))
assert [Path(p).name for p in sys.argv[1:]] == ["probe.dol", "probe.sel", "generated"]
sys.argv = ["wiikit.recomp", sys.argv[1], "--out", sys.argv[3]]
runpy.run_module("wiikit.recomp", run_name="__main__", alter_sys=True)
''', encoding="utf-8")
    success = run(dol, sel, generated)
    assert success.returncode == 0, success.stdout
    assert "f_80004000" in (generated / "table.cpp").read_text()
    assert not list(work.rglob("*.pyc"))
    print("PASS generator startup, invalid input, isolation, built-in modules and synthetic translation")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path, help="Staged assets/wiikit directory")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="WiiKit bridge ") as tmp:
        root = Path(tmp).resolve()
        host_launcher(root / "generator")
        check(args.stage.resolve(), root, [root / "generator"])
