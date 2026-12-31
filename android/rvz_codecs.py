"""Fetch pinned decoder sources or reuse the archives supplied by the source kit."""
import hashlib
from pathlib import Path
import tarfile
import urllib.request

ARCHIVES = (
    ("https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz",
     "eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3"),
    ("https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz",
     "ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269"),
    ("https://www.7-zip.org/a/7z2501-src.tar.xz",
     "ed087f83ee789c1ea5f39c464c55a5c9d4008deb0efe900814f2df262b82c36e"),
)

# Only these public-domain files from the 7-Zip SDK are part of the build.
LZMA = {"C/" + name for name in (
    "7zTypes.h", "Compiler.h", "Precomp.h", "LzmaDec.h", "LzmaDec.c", "Lzma2Dec.h", "Lzma2Dec.c"
)}


def needed(name):
    return (name in LZMA or name == "zstd-1.5.7/LICENSE"
            or name.startswith(("zstd-1.5.7/lib/", "bzip2-1.0.8/"))
            and (name.endswith((".c", ".h")) or name == "bzip2-1.0.8/LICENSE"))


def prepare(root: Path):
    cache = root / "build"
    dest = cache / "android" / "rvz-codecs"
    dest.mkdir(parents=True, exist_ok=True)
    for url, expected in ARCHIVES:
        archive = cache / url.rsplit("/", 1)[-1]
        if not archive.is_file():
            print("Fetching", archive.name, flush=True)
            with urllib.request.urlopen(url, timeout=120) as response:
                data = response.read()
            if hashlib.sha256(data).hexdigest() != expected:
                raise SystemExit(f"Unexpected checksum for {archive.name}")
            archive.write_bytes(data)
        elif hashlib.sha256(archive.read_bytes()).hexdigest() != expected:
            raise SystemExit(f"Checksum mismatch for {archive}")
        stamp = dest / (archive.name + ".sha256")
        if stamp.is_file() and stamp.read_text() == expected:
            continue
        with tarfile.open(archive) as source:
            files = (m for m in source if m.isfile() and needed(m.name))
            source.extractall(dest, members=files, filter="data")
        stamp.write_text(expected)

    # The undub installer also uses librvzimport. The archive contains
    # unmodified decoder sources and licences only. See undub/README.md.
    undub = dest / "undub"
    archive = Path(__file__).parent / "undub/decoders.tar.xz"
    digest = "a1237c4521ec05d7872c70cefb20e450e1ce296205d21057cbcd2f8168738174"
    if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
        raise SystemExit("Unexpected undub decoder archive")
    stamp = undub / "sources.sha256"
    if not stamp.is_file() or stamp.read_text() != digest:
        with tarfile.open(archive) as source:
            source.extractall(undub, filter="data")
        stamp.write_text(digest)

    notices = [
        "xdelta3, Copyright 2016 Joshua MacDonald",
        (undub / "xd3/LICENSE").read_text(encoding="utf-8"),
        "XZ Embedded",
        (undub / "xz/COPYING").read_text(encoding="utf-8"),
        (dest / "zstd-1.5.7/LICENSE").read_text(encoding="utf-8"),
        (dest / "bzip2-1.0.8/LICENSE").read_text(encoding="utf-8"),
        "LZMA and LZMA2 decoder files from 7-Zip 25.01 by Igor Pavlov, public domain.\n",
    ]
    (dest / "NOTICES.txt").write_text("\n".join(notices), encoding="utf-8")


if __name__ == "__main__":
    prepare(Path(__file__).resolve().parents[1])
