#!/usr/bin/env python3
"""Build the Android importer, a private static version or a disc-free device probe."""
import argparse
import contextlib
import hashlib
import io
import os
from pathlib import Path
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
import zlib

from package_apk import PACKAGE, app_id, package, release_signing

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
BUILD = ROOT / "build/android"
STAGE = BUILD / "stage"
WIIKIT = "241ab87091571df299196d1064eb2791d111eeed"
SDL = "SDL3-3.2.24"
SDL_SHA = "81cc0fc17e5bf2c1754eeca9af9c47a76789ac5efdd165b3b91cbbe4b90bfb76"
SDL_URL = f"https://github.com/libsdl-org/SDL/releases/download/release-3.2.24/{SDL}.tar.gz"
SCRIPTS = ("names.py", "names-manual.tsv", "sigmatch.py", "speed60.py", "counters60.py", "tls-hooks.txt",
           "tls-resume.txt", "cheats.py")
USA_DOL_CRC = 0x4eea8b72
# Match the bounds used by the Android reader in native/symbols.cpp.
STATIC_INPUTS = {"sys/main.dol": (0x100, 64 << 20), "files/LastWorld.sel": (0x58, 8 << 20)}


def call(*cmd, cwd=ROOT, log=None):
    subprocess.run([str(i) for i in cmd], cwd=cwd, check=True, stdout=log)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare_sdl():
    archive = ROOT / "build" / (SDL + ".tar.gz")
    if not archive.exists():
        print("Fetching SDL 3.2.24", flush=True)
        with urllib.request.urlopen(SDL_URL, timeout=120) as src:
            data = src.read()
        if hashlib.sha256(data).hexdigest() != SDL_SHA:
            raise SystemExit("Unexpected SDL archive checksum")
        archive.write_bytes(data)
    if digest(archive) != SDL_SHA:
        raise SystemExit(f"Checksum mismatch: {archive}")
    target = BUILD / SDL
    if not (target / ".extracted").is_file():
        with tarfile.open(archive) as src:
            src.extractall(BUILD, filter="data")
        (target / ".extracted").touch()
    return target


def stage():
    """Rebuild from the pinned Git object even if tools/build.sh patched the submodule."""
    src = ROOT / "wiikit"
    if not (src / "runtime").is_dir():
        raise SystemExit("Missing wiikit. Run git submodule update --init --recursive")
    patches = [ROOT / "patches/wiikit-local.patch", HERE / "wiikit.patch", HERE / "shader_async.patch",
               HERE / "attachment.patch", HERE / "motion.patch", HERE / "continuity.patch", HERE / "pose.patch",
               HERE / "lights.patch", HERE / "placement.patch", HERE / "replay.patch",
               HERE / "skin_match.patch", HERE / "guard.patch", HERE / "shared.patch", HERE / "weapon.patch",
               HERE / "pivot.patch", HERE / "freeze.patch", HERE / "play_pause.patch", HERE / "audio_output.patch",
               HERE / "hd_textures.patch", HERE / "hd_upload.patch", HERE / "shadow.patch", HERE / "smooth49.patch",
               HERE / "materials.patch"]
    dest = STAGE / "wiikit"
    STAGE.mkdir(parents=True, exist_ok=True)
    stamp = STAGE / "source.sha256"
    fingerprint = WIIKIT + "".join(map(digest, patches))
    if not stamp.is_file() or stamp.read_text() != fingerprint or not (dest / "runtime/wiiboot.cpp").exists():
        stamp.unlink(missing_ok=True)
        if dest.exists():
            shutil.rmtree(dest)
        if (src / ".git").exists():
            archive = subprocess.check_output(["git", "-C", src, "archive", "--format=zip", WIIKIT])
            with zipfile.ZipFile(io.BytesIO(archive)) as z:
                z.extractall(dest)
        else:  # The standalone source kit ships the clean, pinned submodule.
            shutil.copytree(src, dest, ignore=shutil.ignore_patterns("__pycache__"))
        for patch in patches:
            call("git", "apply", "--whitespace=nowarn",
                 "--directory=" + dest.relative_to(ROOT).as_posix(), patch)
        stamp.write_text(fingerprint)
    tools = STAGE / "tools"
    tools.mkdir(exist_ok=True)
    for name in SCRIPTS:
        shutil.copyfile(ROOT / "tools" / name, tools / name)
    return fingerprint


def validate_static_files(game):
    for name, (minimum, maximum) in STATIC_INPUTS.items():
        path = game / name
        if not path.is_file() or not minimum <= path.stat().st_size <= maximum:
            raise SystemExit(f"Missing or invalid {name} size. Check your US game revision.")
    if zlib.crc32((game / "sys/main.dol").read_bytes()) != USA_DOL_CRC:
        raise SystemExit("Wrong main.dol revision. Use the unmodified USA extraction supported by SETUP.")

    # names.py reads the export table to label functions in generated C++.
    # Keep table reads in the selected SEL and reject embedded control characters.
    sel = (game / "files/LastWorld.sel").read_bytes()
    start, length, strings = struct.unpack_from(">III", sel, 0x40)
    if (length % 16 or length > 65536 * 16 or start + length > len(sel) or
            strings > len(sel) or (length and min(start, strings) < 0x58)):
        raise SystemExit("Invalid LastWorld.sel export table")
    for entry in range(start, start + length, 16):
        off = strings + struct.unpack_from(">I", sel, entry)[0]
        end = sel.find(b"\0", off, off + 1024)
        if end <= off or not all(32 <= c <= 126 and c != ord("\\") for c in sel[off:end]):
            raise SystemExit("Invalid LastWorld.sel export name")


@contextlib.contextmanager
def static_inputs(archive):
    """Use only the two expected regular files in a disposable private directory."""
    with tempfile.TemporaryDirectory(prefix="tls-translation-") as tmp:
        game = Path(tmp)
        try:
            if archive.stat().st_size > (74 << 20):
                raise SystemExit("Static input ZIP exceeds 74 MiB")
            with zipfile.ZipFile(archive) as src:
                entries = src.infolist()
                if (len(entries) != len(STATIC_INPUTS) or
                        {f.orig_filename for f in entries} != set(STATIC_INPUTS)):
                    raise SystemExit("ZIP must contain only sys/main.dol and files/LastWorld.sel")
                for name, (minimum, maximum) in STATIC_INPUTS.items():
                    item = src.getinfo(name)
                    kind = stat.S_IFMT(item.external_attr >> 16)
                    if (kind not in (0, stat.S_IFREG) or item.flag_bits & 1 or
                            item.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED)):
                        raise SystemExit(f"Expected an unencrypted regular ZIP entry for {name}")
                    if not minimum <= item.file_size <= maximum:
                        raise SystemExit(f"Invalid ZIP entry size for {name}")
                    # No extraction of paths, links or metadata from the archive.
                    dst = game / name
                    dst.parent.mkdir()
                    with src.open(item) as inp, dst.open("xb") as out:
                        shutil.copyfileobj(inp, out, 1 << 20)
                    if dst.stat().st_size != item.file_size:
                        raise SystemExit(f"Incomplete ZIP entry for {name}")
        except (OSError, zipfile.BadZipFile, NotImplementedError, EOFError, zlib.error) as exc:
            raise SystemExit(f"Cannot read static input ZIP: {exc}") from exc
        validate_static_files(game)
        yield game


def validate_game(game):
    for name in ("sys/main.dol", "sys/boot.bin", "sys/fst.bin", "sys/bi2.bin",
                 "sys/apploader.img", "files/LastWorld.sel"):
        if not (game / name).is_file() or not (game / name).stat().st_size:
            raise SystemExit(f"Missing {name} in {game}. Pass the extracted folder containing sys/ and files/.")
    header = (game / "sys/boot.bin").read_bytes()
    if len(header) < 0x440 or header[:6] != b"SLSEXJ":
        raise SystemExit("Only the USA release SLSEXJ is supported")
    validate_static_files(game)


@contextlib.contextmanager
def rvz_inputs(image, jobs):
    """Read just the two inputs locally. No full extraction or intermediate ZIP."""
    from rvz_codecs import prepare
    image = image.resolve()
    if not image.is_file():
        raise SystemExit("Choose a local US game image in RVZ format.")
    prepare(ROOT)
    host = BUILD / "host-inputs"
    call("cmake", "-G", "Ninja", "-S", HERE / "host", "-B", host, "-DCMAKE_BUILD_TYPE=Release")
    call("cmake", "--build", host, "--target", "rvz-inputs", "--parallel", jobs)
    with tempfile.TemporaryDirectory(prefix="tls-rvz-") as tmp:
        game = Path(tmp)
        call(host / "rvz-inputs", image, game)
        validate_static_files(game)
        yield game


def generate(game, dolphin, revision):
    mode = "private" if game else "probe"
    out = BUILD / mode / "generated"
    out.mkdir(parents=True, exist_ok=True)
    log = out.parent / "translate.log"
    args = [sys.executable, "-B"]
    if not game:
        # Original four-instruction test (lwz, addi, stw, blr). The device
        # executes the actual recompiled code with MEM1 and MEM2 addresses.
        dol = out.parent / "test.dol"
        data = bytearray(0x100)
        for offset, value in [(0, 0x100), (0x48, 0x80004000), (0x90, 16), (0xe0, 0x80004000)]:
            struct.pack_into(">I", data, offset, value)
        data.extend(struct.pack(">4I", 0x80a30000, 0x38a50001, 0x90a40000, 0x4e800020))
        dol.write_bytes(data)
        with log.open("w") as stream:
            call(*args, "-m", "wiikit.recomp", dol, "--out", out, cwd=STAGE, log=stream)
        return out

    dol = game / "sys/main.dol"
    sel = game / "files/LastWorld.sel"
    inputs = [dol, sel, HERE / "static_symbols.py", *(STAGE / "tools" / f for f in SCRIPTS)]
    if dolphin:
        inputs.append(dolphin / "totaldb.dsy")
    key = str(STAGE) + revision + "".join(map(digest, inputs))
    stamp = out.parent / "translated"
    if stamp.is_file() and stamp.read_text() == key and (out / "CMakeLists.txt").exists():
        return out
    stamp.unlink(missing_ok=True)
    signatures = STAGE / "build/sig_guess.tsv"
    signatures.parent.mkdir(exist_ok=True)
    signatures.unlink(missing_ok=True)
    names = out.parent / "names.tsv"
    print("Generating private C++ sources. Progress in", log, flush=True)
    with log.open("w") as stream:
        def run(*command):
            call(*args, *command, cwd=STAGE, log=stream)
        if dolphin:
            run("tools/sigmatch.py", dol, "--dsy", dolphin / "totaldb.dsy", "--out", signatures)
        run("tools/names.py", dol, sel, names)
        run(HERE / "static_symbols.py", dol, names)
        run("-m", "wiikit.recomp", dol, "--out", out, "--symbols", names, "--hooks", "tools/tls-hooks.txt",
            "--resume", "tools/tls-resume.txt")
        run(HERE / "static_symbols.py", "--verify", out / "hooks.cpp")
        for name in ("speed60", "counters60", "cheats"):
            run("tools/" + name + ".py", dol, out)
    stamp.write_text(key)
    return out


def deploy(sdk, apk, game, dolphin, portable=False, public=False, release=False):
    """Install only on explicit --install. Keep extracted files out of the APK."""
    adb = sdk / "platform-tools/adb"
    app = app_id(portable, not game, public, release)
    call(adb, "install", "-r", apk)
    if game and not portable:
        # The package owns this folder. Only sync the extraction and build
        # metadata. Never replace saves or copy arbitrary files from the PC.
        files = f"/sdcard/Android/data/{app}/files"
        call(adb, "shell", "mkdir", "-p", files + "/game", files + "/fonts")
        for name in ("sys", "files", "disc", "tmd.bin", "ticket.bin", "cert.bin"):
            if (game / name).exists():
                call(adb, "push", "--sync", game / name, files + "/game/")
        call(adb, "push", BUILD / "private/generated/symbols.tsv", files + "/symbols.tsv")
        call(adb, "push", ROOT / "config/keys-confirm-a.txt", files + "/keys.txt")
        if dolphin:
            for name in ("dsp_coef.bin", "font_japanese.bin", "font_western.bin"):
                for folder in (dolphin / "GC", dolphin):
                    if (folder / name).is_file():
                        call(adb, "push", folder / name, files + "/fonts/")
                        break
    activity = ".ImportActivity" if portable else ".MainActivity"
    call(adb, "shell", "am", "start", "-n", app + "/" + PACKAGE + activity)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--rvz", type=Path,
                      help="build a personal static ARM64 installer directly from a local unmodified US RVZ")
    mode.add_argument("--game", type=Path, help="local USA extraction, with sys/ and files/")
    mode.add_argument("--static-inputs", type=Path,
                      help="private ZIP with sys/main.dol and files/LastWorld.sel (requires --portable)")
    mode.add_argument("--host-test", action="store_true", help="Linux SDL offscreen + Mesa diagnostic")
    mode.add_argument("--public", action="store_true",
                      help="build a checked ARM64 hybrid preview with its own package and no game inputs")
    parser.add_argument("--release", action="store_true",
                        help="use --public with an external keystore and the stable Android package")
    parser.add_argument("--portable", action="store_true",
                        help="use the RVZ importer and touch controls, optionally with a private static translation")
    parser.add_argument("--sys", type=Path, help="optional Dolphin Sys directory with totaldb.dsy")
    parser.add_argument("--install", action="store_true",
                        help="install and launch over ADB, syncing data only for --game without --portable")
    parser.add_argument("--abi", choices=["arm64-v8a", "x86_64"], default="arm64-v8a")
    parser.add_argument("--jobs", type=int, default=min(6, os.cpu_count() or 2))
    a = parser.parse_args()
    if a.release and not a.public:
        parser.error("--release requires --public")
    if a.public:
        if a.abi != "arm64-v8a" or a.sys:
            parser.error("--public accepts only arm64-v8a without --sys")
        if a.release:
            try:
                release_signing()
            except ValueError as exc:
                parser.error(str(exc))
        a.portable = True
    if a.rvz:
        if a.abi != "arm64-v8a" or a.sys:
            parser.error("--rvz uses the static ARM64 pipeline without --sys")
        a.portable = True
    if a.static_inputs and not a.portable:
        parser.error("--static-inputs requires --portable")
    static = bool(a.game or a.static_inputs or a.rvz)
    combined = a.portable and static
    if a.install and a.host_test:
        parser.error("Cannot install a Linux test on Android")
    if a.jobs < 1:
        parser.error("--jobs must be at least 1")
    if a.sys and not static:
        parser.error("--sys requires --game or --static-inputs")
    if a.game:
        a.game = a.game.resolve()
        validate_game(a.game)
    if a.sys:
        a.sys = a.sys.resolve()
        if not (a.sys / "totaldb.dsy").is_file():
            parser.error("--sys must point to a Dolphin Sys directory containing totaldb.dsy")
    options = ["-DCMAKE_BUILD_TYPE=Release", "-DTLS_PORTABLE=" + ("ON" if a.portable else "OFF"),
               "-DTLS_STATIC_GAME=" + ("ON" if combined else "OFF")]
    if a.host_test:
        build = BUILD / ("host-portable" if a.portable else "host")
        options += ["-DSDL_X11=OFF", "-DSDL_WAYLAND=OFF", "-DSDL_OPENGL=OFF",
                    "-DSDL_UNIX_CONSOLE_BUILD=ON", "-DSDL_VULKAN=OFF"]
    else:
        if not os.getenv("ANDROID_HOME") or not os.getenv("JAVA_HOME"):
            parser.error("Set ANDROID_HOME and JAVA_HOME (see android/README.md)")
        sdk = Path(os.environ["ANDROID_HOME"]).resolve()
        ndk = Path(os.environ.get("ANDROID_NDK_HOME", sdk / "ndk/28.2.13676358")).resolve()
        if not (ndk / "build/cmake/android.toolchain.cmake").is_file():
            parser.error("Install NDK r28c or set ANDROID_NDK_HOME")
        variant = "static-portable" if combined else "portable" if a.portable else "private" if static else "probe"
        build = BUILD / ("public" if a.public else variant) / a.abi
        options += [f"-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake",
                    "-DANDROID_ABI=" + a.abi, "-DANDROID_PLATFORM=android-28",
                    "-DANDROID_STL=c++_static", "-DTLS_PROBE=" + ("OFF" if static and not combined else "ON")]
    inputs = (rvz_inputs(a.rvz, a.jobs) if a.rvz else static_inputs(a.static_inputs)
              if a.static_inputs else contextlib.nullcontext(a.game))
    with inputs as source:
        generated = generate(source, a.sys, stage())
    if a.portable:
        from rvz_codecs import prepare
        prepare(ROOT)
        build.mkdir(parents=True, exist_ok=True)
        call(sys.executable, HERE / "make_symbols.py", build / "symbols.inc")
    sdl = prepare_sdl()
    call("cmake", "-G", "Ninja", "-S", HERE, "-B", build, *options,
         f"-DSDL_ROOT={sdl}", f"-DGENERATED={generated}")
    call("cmake", "--build", build, "--target", "wiiboot", "--parallel", a.jobs)
    if a.host_test:
        os.environ.update(SDL_VIDEO_DRIVER="offscreen", SDL_AUDIO_DRIVER="dummy",
                          EGL_PLATFORM="surfaceless", LIBGL_ALWAYS_SOFTWARE="1")
        call(build / "runtime/wiiboot")
        call(build / "es-tests", STAGE / "wiikit/runtime/video.cpp")
        if a.portable:
            os.environ["TLS_RVZ_TEST"] = str(build / "rvz-test")
            call(sys.executable, HERE / "tests/test_rvz.py", "-v")
    else:
        apk = package(sdk, ndk, sdl, build, a.abi, not static, a.portable, public=a.public, release=a.release)
        if a.install:
            deploy(sdk, apk, a.game or a.static_inputs or a.rvz, a.sys, a.portable, a.public, a.release)


if __name__ == "__main__":
    main()
