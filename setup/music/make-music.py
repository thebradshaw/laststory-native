#!/usr/bin/env python3
"""Writes SETUP's background music: an original piece, played by recorded instruments.

    make-music.py VSCO-2-CE MuseScore_General.sf2 OUT.wav [--stems FOLDER]

VSCO-2-CE is a checkout of https://github.com/sgossner/VSCO-2-CE (CC0); the soundfont is MuseScore's (MIT), for its
concert grand (Splendid Grand, public domain), played by fluidsynth. The title screen of the game is a solo violin
over harp, thin held strings and a deep bass. This is the same group in the same key and at the same pace, but the
tune, of its own, is the piano's: the violin arrives with the title screen itself. Like the title's, the tune waits
a beat, climbs by step and leaps to a long note; quick soft sixteenths answer in the long notes. The last bars wait
on G, so both the loop and the title music (C minor) follow on.
"""
import sys, os, re, glob, struct, subprocess, tempfile
import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly, fftconvolve, butter, sosfilt

SR = 44100
BEAT = 60 / 140.0
BAR = 4 * BEAT
NAMES = {n: i for i, n in enumerate("C C# D D# E F F# G G# A A# B".split())}
rng = np.random.default_rng(6)


def midi(name):
    m = re.fullmatch(r"([A-G]#?)(-?\d)", name)
    return NAMES[m[1]] + 12 * (int(m[2]) + 1)


# ---- instruments --------------------------------------------------------------------------------

def read(path):
    rate, x = wavfile.read(path)
    x = x.astype(np.float32) / (np.iinfo(x.dtype).max if x.dtype.kind == "i" else 1.0)
    if x.ndim == 1:
        x = np.stack([x, x], 1)
    if rate != SR:
        x = resample_poly(x, SR, rate, axis=0).astype(np.float32)
    level = np.abs(x).max(1)
    start = int(np.argmax(level > 0.03 * level.max()))
    return x[max(0, start - int(0.004 * SR)):]


class Instrument:
    def __init__(self, files, attack=0.003, release=0.3, octave=0, body=1.2, flat=0.0):
        self.notes, self.attack, self.release = [], attack, release
        for path, m in files:
            x = read(path)
            p = m + 12 * octave - flat
            low = 440 * 2 ** ((p - 69) / 12) * 0.7              # below its own note is only the room
            if low > 60:
                x = sosfilt(butter(4, low, "high", fs=SR, output="sos"), x, axis=0).astype(np.float32)
            self.notes.append((p, x))
        self.notes.sort(key=lambda n: n[0])
        for i, (p, x) in enumerate(self.notes):          # even loudness from sample to sample
            head = x[: int(body * SR)]
            self.notes[i] = (p, x / (np.sqrt((head ** 2).mean()) + 1e-9) * 0.1)

    def play(self, pitch, seconds):
        p, x = min(self.notes, key=lambda n: abs(n[0] - pitch))
        ratio = 2 ** ((pitch - p) / 12)
        n = int((seconds + self.release) * SR)
        at = np.arange(n) * ratio
        end = len(x) - 2
        if at[-1] > end:                                  # held past the recording: go round its middle
            a, b = int(end * 0.35), int(end * 0.80)
            fade = int((b - a) * 0.35)
            loop = x[a:b].copy()
            w = np.linspace(0, 1, fade)[:, None]
            loop[-fade:] = loop[-fade:] * np.sqrt(1 - w) + x[a - fade:a] * np.sqrt(w)
            rounds = int((at[-1] - a) / (b - a)) + 2
            x = np.concatenate([x[:a]] + [loop] * rounds)
        i = at.astype(int)
        f = (at - i)[:, None].astype(np.float32)
        y = x[i] * (1 - f) + x[i + 1] * f
        env = np.ones(n, np.float32)
        a, r = max(1, int(self.attack * SR)), int(self.release * SR)
        env[:a] = np.sin(np.linspace(0, np.pi / 2, a)) ** 2
        env[-r:] *= np.cos(np.linspace(0, np.pi / 2, r)) ** 2
        return y * env[:, None]


def load(lib):
    def named(folder, pattern):
        out = []
        for p in sorted(glob.glob(os.path.join(lib, folder, "*.wav"))):
            m = re.search(pattern, os.path.basename(p))
            if m:
                out.append((p, midi(m[1])))
        assert out, folder
        return out
    # E0 of the plucked bass is left out: it sounds an A. The harp was tuned a little low, and its A4 rattles.
    # the library names its bowed strings an octave below what sounds
    return {
        "harp": Instrument(named("Strings/Harp", r"_(?!A4)([A-G]#?\d)_"), release=0.9, flat=0.08),
        "violas": Instrument(named("Strings/Viola Section/susvib", r"_([A-G]#?\d)_v1"), 0.5, 1.1, 1),
        "cellos": Instrument(named("Strings/Cello Section/susvib", r"_([A-G]#?\d)_v1"), 0.4, 1.0, 1),
        "bass": Instrument(named("Strings/Solo Contrabass/SusVib", r"_([A-G]#?\d)_v1"), 0.25, 0.9, 1),
        "pizz": Instrument(named("Strings/Solo Contrabass/Pizz", r"_(?!E0)([A-G]#?\d)_v1_rr1"), 0.002, 0.6, 1),
    }


# ---- the grand piano ----------------------------------------------------------------------------

def var(n):
    out = [n & 127]
    while n := n >> 7:
        out.insert(0, n & 127 | 128)
    return bytes(out)


def grand(soundfont, notes, size):
    """notes: (start in seconds, length, pitch, loudness 0 to 1)."""
    events = []
    for start, length, pitch, loud in notes:
        events.append((int(start * 960), 1, bytes([0x90, pitch, int(np.clip(loud, 0.05, 1) * 127)])))
        events.append((int((start + length) * 960), 0, bytes([0x80, pitch, 0])))
    track, last = b"\x00\xc0\x00", 0                 # 480 ticks to a beat of half a second
    for t, _, data in sorted(events):
        track += var(t - last) + data
        last = t
    track += var(960 * 4) + b"\xff\x2f\x00"
    with tempfile.TemporaryDirectory() as d:
        with open(d + "/p.mid", "wb") as f:
            f.write(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 480) + b"MTrk" + struct.pack(">I", len(track)) + track)
        subprocess.run(["fluidsynth", "-ni", "-R0", "-C0", "-g0.6", "-r", str(SR), "-F", d + "/p.wav", soundfont, d + "/p.mid"],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        x = wavfile.read(d + "/p.wav")[1] / 32768.0
    out = np.zeros((size, 2))
    out[: min(size, len(x))] = x[:size]
    return out


def sing(x, by):
    """Holds a piano's long notes up: what is quieter than the loudest moments comes nearer to them."""
    hop = 256
    power = np.sqrt((x[: len(x) // hop * hop].reshape(-1, hop, 2) ** 2).mean((1, 2)))
    level, now = np.zeros_like(power), 0.0
    for i, p in enumerate(power):
        now += (p - now) * (0.35 if p > now else 0.03)
        level[i] = now
    top = level.max()
    gain = np.clip((np.maximum(level, 1e-6) / top) ** -by, 1, 3.2)
    gain = np.interp(np.arange(len(x)), np.arange(len(gain)) * hop, gain)
    return x * gain[:, None]


# ---- the piece ----------------------------------------------------------------------------------
# One bar each: bass note, the harp's chord, and the two notes the strings hold.

def ch(names):
    flat = {"Db": "C#", "Eb": "D#", "Ab": "G#", "Bb": "A#"}
    return [midi(flat.get(n[:-1], n[:-1]) + n[-1]) for n in names.split()]


Cm = ("C2", "G3 C4 Eb4 G4", "G3 Eb4")
Ab = ("Ab1", "Eb3 Ab3 C4 Eb4", "Ab3 Eb4")
EbG = ("G2", "Eb3 Bb3 Eb4 G4", "Bb3 Eb4")
Bb = ("Bb1", "F3 Bb3 D4 F4", "Bb3 D4")
Fm = ("F2", "C4 F4 Ab4 C5", "Ab3 C4")
Gm = ("G2", "D4 G4 Bb4 D5", "Bb3 D4")
Eb = ("Eb2", "G3 Bb3 Eb4 G4", "Bb3 Eb4")
Db = ("C#2", "F3 Ab3 Db4 F4", "Ab3 Db4")
Gs = ("G1", "G3 C4 D4 G4", "G3 C4")
G7 = ("G1", "F3 G3 B3 D4", "G3 F4")

BARS = [Cm, Ab, EbG, Bb, Cm, Ab, Fm, G7,
        Cm, Ab, EbG, Bb, Cm, Fm, Bb, Eb,
        Ab, Bb, Gm, Cm, Fm, Bb, Eb, G7,
        Ab, Bb, Gm, Cm, Fm, Db, Gs, G7,
        Cm, Ab, EbG, Bb, Cm, Ab, Fm, G7]
SECTION = [0] * 8 + [1] * 8 + [2] * 8 + [3] * 8 + [4] * 8
STRINGS = [0.0, 0.55, 0.85, 1.0, 0.45]      # none at first; never more than a bed
WARM = [0.0, 0.8, 1.0, 1.0, 0.8]            # the tune's own lower voice

# The tune, a line to a bar: "note:beats", "-" a rest. A note after "/" sounds softly beneath.
TUNE = """
-:1 G4:1 C5:1 D5:1 | Eb5:2 D5:1 C5:1 | Bb4:1 G5:3 | F5:2 Eb5:1 D5:1
-:1 C5:1 D5:1 Eb5:1 | G5:2 F5:1 Eb5:1 | F5:1.5 Eb5:.5 C5:2 | D5:4
-:1 G4:1 C5:1 D5:1 | Eb5/Ab4:2 D5:1 C5:1 | Bb4:1 Bb5/G5:3 | Ab5/D5:1 G5:1 F5:1 D5:1
Eb5/G4:1.5 F5:.5 G5/Eb5:2 | Ab5/C5:1 G5:1 F5/Ab4:1 Eb5:1 | F5/Bb4:2 D5:1 Bb4:1 | Eb5/G4:4
C6/Eb5:3 Bb5:1 | Bb5/D5:2 Ab5:1 F5:1 | D5:1 G5/Bb4:3 | -:1 Eb5:1 F5:1 G5:1
Ab5/C5:2 C6/Ab5:2 | Bb5/D5:1.5 Ab5:.5 G5:1 F5:1 | G5/Bb4:1 Eb5:1 Bb4:2 | D5:1 F5:1 G5/B4:2
C6/Eb5:2 D6:1 Eb6/C6:1 | D6/F5:2 Bb5:1 F5:1 | G5:1 Bb5:1 D6/Bb5:2 | C6/Eb5:3 G5:1
Ab5/C5:1 G5:1 F5:1 C5:1 | F5/Ab4:3 Eb5:1 | D5/G4:2 C5:2 | B4:4
-:1 G4:1 C5:1 D5:1 | Eb5:2 D5:1 C5:1 | Bb4:1 G5:3 | F5:2 Eb5:1 D5:1
-:1 C5:1 D5:1 Eb5:1 | G5/C5:2 F5:1 Eb5:1 | F5/Ab4:1 Eb5:1 C5:2 | D5/G4:4
"""

# Quick runs of sixteenths in the tune's long notes: bar -> beat, notes, how long the last one rings.
RUNS = {
    2: (2, "Bb5 Eb6 G6 Eb6 Bb5 G5", 1.5), 7: (1, "G5 B5 D6 F6 G6 F6 D6 B5 G5 F5 D5 B4", 0.6),
    10: (2, "Eb6 G6 Bb6 G6 Eb6 Bb5", 1.0), 15: (1, "G5 Bb5 Eb6 G6 Bb6 G6 Eb6 Bb5 Eb6 G6 Bb6", 1.6),
    16: (1, "Eb5 Ab5 C6 Eb6 Ab6 Eb6 C6 Ab5", 0.6), 18: (2, "Bb5 D6 G6 Bb6 G6 D6 Bb5 G5", 0.6),
    20: (3, "Ab5 C6 F6 Ab6", 0.6), 22: (2, "G5 Bb5 Eb6 G6 Bb6 G6 Eb6 Bb5", 0.6), 23: (2, "B5 D6 F6 G6 B6 G6 F6 D6", 0.6),
    26: (2, "G6 Bb6 G6 D6 Bb5 G5 Bb5 D6", 0.6), 27: (1, "Eb6 G6 C7 G6 Eb6 C6 Eb6 G6", 0.8),
    29: (1, "Ab5 Db6 F6 Ab6 F6 Db6 Ab5 F5", 0.6), 31: (1, "D5 F5 G5 B5 D6 F6 G6 B6 G6 F6 D6", 1.2),
    32: (0, "Eb6 G6 C6 G5", 0.8), 33: (0, "C6 Eb6 Ab5 Eb5 Ab5 C6 Eb6 Ab6", 0.8), 34: (1, "Bb5 Eb6 G6 Bb6 G6 Eb6 Bb5 G5", 1.0),
    35: (0, "D6 F6 Bb5 F5 Bb5 D6 F6 Bb6", 0.8), 39: (1, "G5 B5 D6 G6", 2.2),
}


def tune():
    out = []
    for bar, line in enumerate(TUNE.replace("\n", " | ").strip(" |").split(" | ")):
        beat = bar * 4.0
        for word in line.split():
            name, length = word.split(":")
            length = float(length)
            if name != "-":
                top, _, under = name.partition("/")
                out.append((beat, length, ch(top)[0], under and ch(under)[0]))
            beat += length
        assert abs(beat - bar * 4 - 4) < 1e-6, (bar, line)
    return out


def compose():
    """The notes: (instrument, start in beats, length in beats, pitch, loudness)."""
    out = []
    for bar, (bass, chord, held) in enumerate(BARS):
        b, part = bar * 4, SECTION[bar]
        bass, chord, held = ch(bass)[0], ch(chord), ch(held)
        if part:
            out.append(("bass", b, 4, bass, 0.75 if part < 4 else 0.55))
        out.append(("pizz", b, 3, bass, 0.6))
        for i, n in enumerate(held):
            who = ("cellos", "violas")[i]
            if not part or bar % 8 and ch(BARS[bar - 1][2])[i] == n:
                continue                                   # tied over from the bar before
            length, k = 4, bar + 1
            while k < len(BARS) and k % 8 and ch(BARS[k][2])[i] == n:
                length, k = length + 4, k + 1
            out.append((who, b, length, n, STRINGS[part]))
        # Harp: a note to a beat, climbing, and in the fuller parts one more between.
        out.append(("harp", b, 4, bass + 12, 0.75))
        for beat, step in enumerate(((0, 1, 2), (0, 2, 1), (0, 1, 3), (1, 2, 3))[bar % 4]):
            out.append(("harp", b + 1 + beat, 3, chord[step], 0.55 + 0.04 * beat))
        if part in (2, 3):
            out.append(("harp", b + 2.5, 2, chord[3], 0.4))
        if bar in RUNS:
            beat, names, ring = RUNS[bar]
            names = ch(names)
            for i, n in enumerate(names):
                last = i == len(names) - 1
                out.append(("runs", b + beat + i * 0.25, ring if last else 0.7, n, 0.30 + 0.10 * np.sin(np.pi * i / len(names))))
    for start, length, top, under in tune():
        part = SECTION[int(start // 4)]
        strong = 0.05 if start % 2 == 0 else 0.0
        loud = (0.52, 0.58, 0.66, 0.70, 0.46)[part] + strong + 0.0035 * (top - 72)
        out.append(("tune", start, length + 0.12, top, loud))
        if under and WARM[part]:
            out.append(("tune", start + 0.01, length, under, loud * 0.62 * WARM[part]))
        if part == 4 and start < 36 * 4 or part == 1 and length >= 2:
            out.append(("harp", start, length + 1, top + (12 if part == 1 else 0), 0.5 if part == 1 else 0.7))
    return out


GAIN = dict(tune=3.7, runs=5.2, harp=0.55, violas=0.115, cellos=0.17, bass=1.05, pizz=0.65)
PAN = dict(tune=0.0, runs=0.2, harp=-0.25, violas=0.2, cellos=-0.15, bass=0.0, pizz=0.0)
WET = dict(tune=0.30, runs=0.48, harp=0.34, violas=0.5, cellos=0.45, bass=0.18, pizz=0.2)


def hall(seconds=3.4):
    """A hall drawn from noise: later sound is duller, and different in each ear."""
    n = int(seconds * SR)
    t = np.arange(n) / SR
    out = np.zeros((n, 2))
    for lo, hi, decay in ((120, 500, 2.6), (500, 2000, 2.3), (2000, 5000, 1.5), (5000, 10000, 0.8)):
        band = sosfilt(butter(2, (lo, hi), "band", fs=SR, output="sos"), rng.standard_normal((n, 2)), axis=0)
        out += band * np.exp(-6.9 * t / decay)[:, None]
    out *= np.minimum(1, t / 0.03)[:, None]
    out = np.concatenate([np.zeros((int(0.022 * SR), 2)), out])
    return out / np.sqrt((out ** 2).sum(0))


def main():
    lib, soundfont, target = sys.argv[1:4]
    stems = sys.argv[5] if len(sys.argv) > 5 and sys.argv[4] == "--stems" else None
    band = load(lib)
    size = int(round(len(BARS) * BAR * SR))
    room = hall()
    mix = np.zeros((size, 2))
    notes = compose()
    for who in GAIN:
        dry = np.zeros((size + 14 * SR, 2))
        if who in ("tune", "runs"):
            late = lambda: rng.uniform(0, 0.010)
            dry += grand(soundfont, [(b * BEAT + late(), n * BEAT, p, v) for w, b, n, p, v in notes if w == who], len(dry))
            dry = sing(dry, 0.45 if who == "tune" else 0.2)
        for name, start, length, pitch, loud in notes:
            if name != who or who in ("tune", "runs"):
                continue
            ins = band[who]
            late = rng.uniform(0, 0.012) if who in ("harp", "pizz") else 0
            early = 0.10 if who in ("violas", "cellos") else 0   # bows need a moment to speak
            y = ins.play(pitch, length * BEAT) * loud * rng.uniform(0.94, 1.04)
            at = int((start * BEAT + late - early) * SR) % size
            dry[at:at + len(y)] += y
        p = (PAN[who] + 1) * np.pi / 4
        middle = dry.mean(1, keepdims=True)
        dry = (0.6 * middle + 0.4 * dry) * np.array([np.cos(p), np.sin(p)]) * np.sqrt(2)
        if who in ("tune", "runs", "harp"):
            dry = sosfilt(butter(1, 90, "high", fs=SR, output="sos"), dry, axis=0)
        wet = np.stack([fftconvolve(dry.mean(1), 0.75 * room[:, c] + 0.35 * room.sum(1)) for c in (0, 1)], 1)
        full = np.zeros((len(wet), 2))
        full[:len(dry)] = dry * (1 - 0.4 * WET[who])
        full += wet * WET[who]
        full *= GAIN[who]
        turn = np.zeros((size, 2))                 # what rings past the end sounds over the start
        for a in range(0, len(full), size):
            piece = full[a:a + size]
            turn[:len(piece)] += piece
        if stems:
            os.makedirs(stems, exist_ok=True)
            wavfile.write(os.path.join(stems, who + ".wav"), SR, (turn * 3).astype(np.float32))
        mix += turn
        print(f"{who:8s} {20 * np.log10(np.sqrt((turn ** 2).mean()) + 1e-9):6.1f} dB")
    mix -= mix.mean(0)
    mix *= 0.80 / np.quantile(np.abs(mix), 0.9999)
    mix = np.where(np.abs(mix) > 0.8, np.sign(mix) * (0.8 + 0.18 * np.tanh((np.abs(mix) - 0.8) / 0.18)), mix)
    wavfile.write(target, SR, (mix * 32767).astype(np.int16))
    print(f"{size / SR:.1f} s, rms {20 * np.log10(np.sqrt((mix ** 2).mean())):.1f} dB")


if __name__ == "__main__":
    main()
