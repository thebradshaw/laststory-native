"""Compile the synthetic diagnostic and all ARM64 game runtime inputs with NDK r28c."""
from pathlib import Path
import os
import sys

HERE = Path(__file__).resolve().parent
ANDROID = HERE.parent
ROOT = ANDROID.parent
sys.path.insert(0, str(ANDROID))
from build import BUILD, STAGE, call, stage, generate, prepare_sdl
from rvz_codecs import prepare


def native(ndk, jobs):
    work = BUILD / "device-native"
    work.mkdir(parents=True, exist_ok=True)
    generated = generate(None, None, stage())
    sdl = prepare_sdl()
    prepare(ROOT)
    call(sys.executable, ANDROID / "make_symbols.py", work / "symbols.inc")
    options = ["-DCMAKE_BUILD_TYPE=Release", "-DTLS_PORTABLE=ON", "-DTLS_STATIC_GAME=OFF",
               "-DTLS_PROBE=ON", "-DTLS_DEVICE_OBJECTS=ON", "-DANDROID_ABI=arm64-v8a",
               "-DANDROID_PLATFORM=android-28", "-DANDROID_STL=c++_static",
               f"-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake",
               f"-DSDL_ROOT={sdl}", f"-DGENERATED={generated}"]
    # Avoid machine-specific source paths in diagnostic messages and assertions.
    for lang in ("C", "CXX"):
        options.append(f'-DCMAKE_{lang}_FLAGS="-ffile-prefix-map={ROOT}=."')
    call("cmake", "-G", "Ninja", "-S", ANDROID, "-B", work, *options)
    call("cmake", "--build", work, "--target", "device_inputs", "--parallel", jobs)
    return work, sdl


if __name__ == "__main__":
    native(Path(os.environ["ANDROID_NDK_HOME"]), 6)
