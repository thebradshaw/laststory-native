"""Makes the game's program from the player's own disc: SETUP runs this once the disc is unpacked.

    python kit/build-game.py GAME [--jobs N] [--keep] [--out DIR]       (from the folder SETUP is in)

The download has no code of the game's. This translates the disc's program (GAME/sys/main.dol) to C++ with
wiikit's recompiler, compiles it with the clang in kit/cc and links it with the port's own parts in kit/lib.
What it makes: bin/wiiboot[.exe], bin/symbols.tsv and bin/built.txt (the kit's version, by which SETUP knows
whether the program is this version's). It works in build-temp, which goes away at the end; a run that was cut
off goes on where it was. With --out, bin and build-temp are made in DIR, and it can be started from any folder.

Each line on stdout is "how much is done, 0 to 1 <tab> what is being done".
"""
import concurrent.futures
import contextlib
import gc
import io
import os
import re
import runpy
import shutil
import subprocess
import sys
import threading
import time

KIT = os.path.dirname(os.path.abspath(__file__))
WINDOWS = os.name == "nt"
EXE = ".exe" if WINDOWS else ""
TEMP, BIN = "build-temp", "bin"
sys.path[:0] = [KIT, os.path.join(KIT, "tools")]


def say(done, what):
    print(f"{done:.4f}\t{what}", flush=True)


def put_in(out):
    """bin and build-temp go to another folder. The kit's own files are found from the folder kit is in."""
    global TEMP, BIN
    os.chdir(os.path.dirname(KIT))
    with contextlib.suppress(ValueError):            # (another drive)
        out = os.path.relpath(out)
    TEMP, BIN = os.path.join(out, TEMP), os.path.join(out, BIN)


def quoted(path):
    """For the linker's file of arguments."""
    path = path.replace("\\", "/") if WINDOWS else path.replace("\\", "\\\\").replace('"', '\\"')
    return f'"{path}"' if re.search(r"[^\w./:-]", path, re.ASCII) else path


def tool(script, *args, module=False):
    """Runs one of the port's scripts in this process; what it says goes to the log."""
    was, said = sys.argv, io.StringIO()
    sys.argv = [script, *args]
    try:
        with contextlib.redirect_stdout(said):
            if module:
                runpy.run_module(script, run_name="__main__")
            else:
                runpy.run_path(os.path.join(KIT, "tools", script), run_name="__main__")
    finally:
        sys.argv = was
        print(said.getvalue(), file=sys.stderr, flush=True)


def lines(path):
    with open(path, encoding="utf-8") as f:
        return [x for x in (y.strip() for y in f) if x]


def compiler():
    if WINDOWS:
        return [os.path.join("kit", "cc", "clang.exe")], [os.path.join("kit", "cc", "ld.lld.exe")]
    zig = os.path.join("kit", "cc", "zig")
    return [zig, "clang"], [zig, "ld.lld"]


def quiet():
    # below the other programs in line for the processor: the PC stays usable, and SETUP's page smooth
    return {"creationflags": 0x08004000} if WINDOWS else {"preexec_fn": lambda: os.nice(10)}


def memory_gb():
    try:
        if WINDOWS:
            import ctypes

            class Status(ctypes.Structure):
                _fields_ = [("size", ctypes.c_uint32), ("load", ctypes.c_uint32)] + [(n, ctypes.c_uint64) for n in "abcdefg"]
            s = Status(size=ctypes.sizeof(Status))
            ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s))
            return s.b / 2**30                       # (what is free)
        return os.sysconf("SC_AVPHYS_PAGES") * os.sysconf("SC_PAGE_SIZE") / 2**30
    except (OSError, ValueError, AttributeError):
        return 4


def translate(game, src, version):
    """The C++ files, their names; and whether they were there already."""
    ready = os.path.join(src, "ready.txt")
    if os.path.exists(ready) and lines(ready)[:1] == [version]:
        return lines(ready)[1:]
    shutil.rmtree(TEMP, ignore_errors=True)
    os.makedirs(TEMP)
    dol, names = os.path.join(game, "sys", "main.dol"), os.path.join(TEMP, "names.tsv")
    say(0.01, "Reading the game's program")
    # (there is nothing to count here: the ring moves with the files as they appear)
    stop = threading.Event()

    def watch():
        while not stop.wait(0.5):
            n = len([x for x in os.listdir(src) if x.startswith("recomp_")]) if os.path.isdir(src) else 0
            if n:
                say(0.03 + 0.12 * min(1, n / 228), "Translating the game's program")
    seer = threading.Thread(target=watch, daemon=True)
    seer.start()
    try:
        tool("names.py", dol, os.path.join(game, "files", "LastWorld.sel"), names)
        resume = os.path.join(TEMP, "tls-resume.txt")          # (American addresses, moved for a European disc)
        tool("region.py", dol, os.path.join(KIT, "tools", "tls-resume.txt"), resume)
        tool("wiikit.recomp", dol, "--out", src, "--symbols", names, "--hooks", os.path.join(KIT, "tools", "tls-hooks.txt"),
             "--resume", resume, module=True)
        tool("speed60.py", dol, src)
        tool("counters60.py", dol, src)
        tool("cheats.py", dol, src)
    finally:
        stop.set()
        seer.join()
    from wiikit.recomp import discover
    discover._kept.clear()                           # (a gigabyte that the compilers can use)
    files = sorted((x for x in os.listdir(src) if x.endswith(".cpp")), key=lambda x: -os.path.getsize(os.path.join(src, x)))
    with open(ready, "w", encoding="utf-8") as f:
        f.write("\n".join([version, *files]) + "\n")
    return files


def main():
    game = sys.argv[1]
    if "--out" in sys.argv:
        game, out = os.path.abspath(game), os.path.abspath(sys.argv[sys.argv.index("--out") + 1])
        put_in(out)
    keep = "--keep" in sys.argv
    jobs = int(sys.argv[sys.argv.index("--jobs") + 1]) if "--jobs" in sys.argv else 0
    jobs = jobs or max(1, min(os.cpu_count() or 4, int(memory_gb() / 0.35)))
    t0 = time.time()
    version = lines(os.path.join(KIT, "version.txt"))[0]
    src = os.path.join(TEMP, "src")
    files = translate(game, src, version)
    gc.collect()
    print(f"translated: {time.time() - t0:.0f} s, {jobs} at a time from here", file=sys.stderr, flush=True)

    cc, ld = compiler()
    flags = lines(os.path.join(KIT, "lib", "compile.txt"))
    bad, done, sizes = [], 0, {f: os.path.getsize(os.path.join(src, f)) for f in files}
    whole = sum(sizes.values())

    def one(name):
        s, o = os.path.join(src, name), os.path.join(TEMP, name[:-4] + ".o")
        if bad or os.path.exists(o):
            return name
        r = subprocess.run([*cc, *flags, "-I", src, "-c", s, "-o", o + ".part"], stdin=subprocess.DEVNULL,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **quiet())
        if r.returncode:
            bad.append(f"{name}: {r.returncode}\n{r.stdout.decode(errors='replace')[:4000]}")
        else:
            os.replace(o + ".part", o)               # (whole or not at all)
        return name
    say(0.15, "Compiling")
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        for f in concurrent.futures.as_completed([pool.submit(one, f) for f in files]):
            done += sizes[f.result()]
            say(0.15 + 0.82 * done / whole, "Compiling")
    if bad:
        sys.exit("compiling failed: " + bad[0])

    say(0.97, "Putting it together")
    print(f"compiled: {time.time() - t0:.0f} s", file=sys.stderr, flush=True)
    os.makedirs(BIN, exist_ok=True)
    out, rsp = os.path.join(BIN, "wiiboot" + EXE), os.path.join(TEMP, "link.txt")
    with open(rsp, "w", encoding="utf-8") as f:
        for x in lines(os.path.join(KIT, "lib", "link.txt")):
            f.write("\n".join(quoted(f"{TEMP}/{n[:-4]}.o") for n in sorted(files)) + "\n" if x == "GAME" else x + "\n")
    r = subprocess.run([*ld, "@" + rsp, "-o", os.path.join(TEMP, "wiiboot" + EXE)], stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **quiet())
    if r.returncode:
        sys.exit("linking failed: " + r.stdout.decode(errors="replace")[:4000])
    with contextlib.suppress(FileNotFoundError):
        os.remove(os.path.join(BIN, "built.txt"))
    os.replace(os.path.join(TEMP, "wiiboot" + EXE), out)
    shutil.copyfile(os.path.join(src, "symbols.tsv"), os.path.join(BIN, "symbols.tsv"))
    with open(os.path.join(BIN, "built.txt"), "w", encoding="utf-8") as f:
        f.write(version + "\n")
    if not keep:
        shutil.rmtree(TEMP, ignore_errors=True)
    print(f"done: {time.time() - t0:.0f} s", file=sys.stderr, flush=True)
    say(1, "Done")


if __name__ == "__main__":
    main()
