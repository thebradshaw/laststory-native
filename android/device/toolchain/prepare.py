#!/usr/bin/env python3
"""Prepare the ARM64 compiler dependencies from pinned upstream packages. No APK input."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request
import zipfile

HERE = Path(__file__).resolve().parent
LOCK = json.loads((HERE / "lock.json").read_text())
DEB_PREFIX = "data/data/com.termux/files/usr/"
LIBS = {
    "bin/clang-21": "libtlsclang.so",
    "bin/lld": "libtlslld.so",
    "lib/libclang-cpp.so": "libclang-cpp.so",
    "lib/libLLVM.so": "libLLVM.so",
    "lib/libc++_shared.so": "libc++_shared.so",
    "lib/libffi.so": "libffi.so",
    "lib/libxml2.so.16.1.4": "libxml2-16.so",
    "lib/libz.so.1.4": "libz-1.so",
    "lib/libzstd.so.1.6.0": "libzstd-1.so",
}
DEB_NOTICES = {
    "share/doc/libllvm/LICENSE.TXT": "LLVM",
    "share/doc/libxml2/copyright": "libxml2",
    "share/doc/libffi/copyright": "libffi",
    "share/doc/zlib/copyright": "zlib",
    "share/LICENSES/NCSA.txt": "Termux libc++ package",
}
PY_STDLIB = {"collections", "encodings", "importlib", "pathlib", "re"}
PY_SOURCES = {"libpython3.14.so": "libpython3.14.so"}
for mod in ("_struct", "_bisect", "zlib"):
    PY_SOURCES[f"python3.14/lib-dynload/{mod}.cpython-314-aarch64-linux-android.so"] = f"libtls_py{mod}.so"


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def acquire(cache, offline):
    """Require the pinned bytes even in offline mode. Never execute package scripts."""
    result = {}
    for name, spec in LOCK["sources"].items():
        path = HERE / spec["local"] if "local" in spec else cache / name
        if not path.is_file():
            if offline or "local" in spec:
                raise SystemExit(f"Missing required dependency {path}")
            cache.mkdir(parents=True, exist_ok=True)
            print(f"Fetching {name}", flush=True)
            with tempfile.NamedTemporaryFile(dir=cache, delete=False) as tmp:
                part = Path(tmp.name)
                try:
                    with urllib.request.urlopen(spec["url"], timeout=180) as source:
                        shutil.copyfileobj(source, tmp)
                    tmp.close()
                    if sha(part) != spec["sha256"]:
                        raise SystemExit(f"Download hash mismatch for {name}")
                    os.replace(part, path)
                finally:
                    part.unlink(missing_ok=True)
        if sha(path) != spec["sha256"]:
            raise SystemExit(f"Dependency hash mismatch for {path}")
        result[name] = path
    return result


def write_checked(dest, data):
    if hashlib.sha256(data).hexdigest() != LOCK["outputs"][dest.name]:
        raise SystemExit(f"Unexpected SDK content in {dest.name}")
    dest.write_bytes(data)


def relocate(data):
    # Pinned ELF string-table changes keep all offsets stable. Verify the complete
    # result, including the unmodified code segments, before packaging.
    path = b"/data/data/com.termux/files/usr/lib"
    for old, new in ((path+b":"+path, b"$ORIGIN"), (path, b"$ORIGIN"),
                     (b"libxml2.so.16", b"libxml2-16.so"),
                     (b"libz.so.1", b"libz-1.so"),
                     (b"libzstd.so.1", b"libzstd-1.so")):
        data = data.replace(old+b"\0", new.ljust(len(old)+1, b"\0"))
    return data


def unpack_termux(sources, lib, notices):
    pending = set(LIBS) | set(DEB_NOTICES)
    for name, path in sources.items():
        if not name.endswith(".deb"):
            continue
        # Only regular files on the allow-list. No .deb installation or postinst.
        with subprocess.Popen(["dpkg-deb", "--fsys-tarfile", path], stdout=subprocess.PIPE) as proc:
            with tarfile.open(fileobj=proc.stdout, mode="r|", bufsize=1024*1024) as tar:
                for m in tar:
                    name = m.name.removeprefix("./").removeprefix(DEB_PREFIX)
                    if not m.isfile() or name not in pending:
                        continue
                    pending.remove(name)
                    data = tar.extractfile(m).read()
                    if name in LIBS:
                        write_checked(lib / LIBS[name], relocate(data))
                    else:
                        notices[DEB_NOTICES[name]] = data.decode()
                    del data
            # Drain the tar padding before waiting on dpkg-deb.
            while proc.stdout.read(65536):
                pass
            if proc.wait():
                raise SystemExit(f"Cannot read {path}")
    if pending:
        raise SystemExit(f"Missing Termux input files {sorted(pending)}")


def unpack_python(path, lib, assets, notices):
    files = {}
    pending = set(PY_SOURCES)
    with tarfile.open(path, "r|gz") as tar:
        for m in tar:
            if not m.isfile():
                continue
            name = m.name.removeprefix("./prefix/lib/")
            if name in pending:
                pending.remove(name)
                write_checked(lib / PY_SOURCES[name], tar.extractfile(m).read())
            elif name == "python3.14/LICENSE.txt":
                notices["CPython 3.14.5"] = tar.extractfile(m).read().decode()
            elif name.startswith("python3.14/") and name.endswith(".py"):
                rel = name[len("python3.14/"):]
                if "/" not in rel or rel.split("/")[0] in PY_STDLIB:
                    files[rel] = tar.extractfile(m).read()
    if pending or "CPython 3.14.5" not in notices:
        raise SystemExit("Incomplete Python archive")
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as z:
        for name, text in sorted(files.items()):
            z.writestr(zipfile.ZipInfo(name), text)
    write_checked(assets / "wiikit/python314.zip", data.getvalue())


def build_iconv(source, lib, notices):
    with tempfile.TemporaryDirectory(prefix="tls-iconv-") as tmp:
        with tarfile.open(source) as tar:
            tar.extractall(tmp, filter="data")
        tree = Path(tmp) / "libiconv-1.19.1"
        license_text = (tree / "COPYING.LIB").read_bytes()
        if license_text != (HERE / "licenses/libiconv-LGPL-2.1.txt").read_bytes():
            raise SystemExit("GNU libiconv licence mismatch")
        notices["GNU libiconv 1.19.1 shared library"] = license_text.decode()
        print("Building GNU libiconv for Android", flush=True)
        result = subprocess.run(["bash", HERE / "iconv.sh"], cwd=tree,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if result.returncode:
            raise SystemExit(result.stdout.decode(errors="replace")[-4500:])
        shutil.copyfile(tree / "libiconv.so", lib / "libiconv.so")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("stage", type=Path, help="APK input directory")
    p.add_argument("--cache", type=Path, default=Path(os.getenv("TLS_TOOLCHAIN_CACHE",
                   HERE.parents[2] / "build/android/device-downloads")))
    p.add_argument("--offline", action="store_true", default=os.getenv("TLS_OFFLINE") == "1")
    p.add_argument("--fetch-only", action="store_true")
    args = p.parse_args()
    sources = acquire(args.cache, args.offline)
    if args.fetch_only:
        return
    lib, assets = args.stage / "lib/arm64-v8a", args.stage / "assets"
    lib.mkdir(parents=True, exist_ok=True)
    (assets / "wiikit").mkdir(parents=True, exist_ok=True)
    notices = {
        "Zstandard 1.6.0, BSD option": sources["zstd-license.txt"].read_text(),
        "LLVM C++ library": sources["libcxx-license.txt"].read_text(),
        "Clang": sources["clang-license.txt"].read_text(),
        "LLD": sources["lld-license.txt"].read_text(),
        "libxml2 file-specific notices": (HERE / "licenses/libxml2-extra.txt").read_text(),
    }
    unpack_termux(sources, lib, notices)
    unpack_python(sources["python-3.14.5-aarch64-linux-android.tar.gz"], lib, assets, notices)
    build_iconv(sources["libiconv-1.19.1.tar.gz"], lib, notices)
    data = [(HERE / "NOTICE.txt").read_text(), "Pinned upstream inputs"]
    for filename, spec in LOCK["sources"].items():
        data.append(f"{filename}\n{spec['url']}\nSHA-256 {spec['sha256']}")
    for name, content in sorted(notices.items()):
        data.append(name + "\n" + content)
    (assets / "toolchain-notices.txt").write_text("\n\n".join(data), encoding="utf-8")
    print("Verified 13 pinned ARM64 tools and libraries, the Python standard library and rebuilt GNU libiconv")


if __name__ == "__main__":
    main()
