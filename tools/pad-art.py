#!/usr/bin/env python3
"""Makes tools/pad_art.h, the outlines of the Xbox pad in the tutorials' films, from the drawing
styles/xbox/xbox_one_black.svg of https://github.com/datkat21/controlleroverlays (GPL-3.0).

    tools/pad-art.py xbox_one_black.svg > tools/pad_art.h

Only the shapes are taken (the shell, the bumpers and triggers, the centres and sizes of the rest); the
logo is left out, and the ends of
the grips are rounded. Units are the drawing's (1991 wide)."""
import math, re, sys

def outlines(d):
    out, at = [], (0.0, 0.0)
    for c, rest in re.findall(r'([MLHVCZ])([^MLHVCZ]*)', d):
        n = [float(v) for v in re.findall(r'-?\d*\.?\d+(?:e-?\d+)?', rest)]
        if c == 'M':
            out.append([(n[0], n[1])]); at = (n[0], n[1]); n = n[2:]; c = 'L'
        if c == 'L':
            for i in range(0, len(n), 2): at = (n[i], n[i + 1]); out[-1].append(at)
        elif c == 'H':
            for v in n: at = (v, at[1]); out[-1].append(at)
        elif c == 'V':
            for v in n: at = (at[0], v); out[-1].append(at)
        elif c == 'C':
            for i in range(0, len(n), 6):
                p = [at] + [(n[i + k], n[i + k + 1]) for k in (0, 2, 4)]
                for s in range(1, 7):
                    t = s / 6; w = ((1-t)**3, 3*t*(1-t)**2, 3*t*t*(1-t), t**3)
                    out[-1].append(tuple(sum(w[k] * p[k][a] for k in range(4)) for a in (0, 1)))
                at = p[3]
    return out

def rounded(o, reach):
    """The outline with the lowest point of each half rounded, `reach` units each way: the grips' ends."""
    o = [p for i, p in enumerate(o) if math.dist(p, o[i - 1]) > 1]
    middle = (min(p[0] for p in o) + max(p[0] for p in o)) / 2
    for corner in [max((p for p in o if (p[0] < middle) == left), key=lambda p: p[1]) for left in (True, False)]:
        i = o.index(corner); o = o[i:] + o[:i]                  # the corner first
        def walk(q):                                            # along q from the corner, to `reach` from it
            for k in range(1, len(q)):
                if math.dist(q[k], corner) >= reach:
                    a, b = q[k - 1], q[k]; t = (reach - math.dist(a, corner)) / max(math.dist(a, b), 1e-6)
                    t = min(max(t, 0), 1)
                    return k, (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)
        k1, p1 = walk(o); k0, p0 = walk([o[0]] + o[:0:-1])
        w = [((1-t)**2, 2*t*(1-t), t*t) for t in (s / 8 for s in range(9))]
        arc = [tuple(a * p0[c] + b * corner[c] + d * p1[c] for c in (0, 1)) for a, b, d in w]
        o = arc + o[k1:len(o) - k0 + 1]
    return o

def box(o):
    xs, ys = [p[0] for p in o], [p[1] for p in o]
    return min(xs), min(ys), max(xs), max(ys)

def main():
    svg = open(sys.argv[1]).read()
    paths = []
    for a in re.findall(r'<path\b([^>]*)>', svg):
        i = re.search(r'\bid="([^"]*)"', a)
        paths.append((i[1] if i else '', outlines(re.search(r'\bd="([^"]*)"', a)[1])))
    if '--list' in sys.argv:
        for name, os in paths:
            for o in os: print(name, len(o), [round(v) for v in box(o)])
        return
    by = {name: os for name, os in paths}
    shell = max((o for _, os in paths for o in os), key=lambda o: box(o)[2] - box(o)[0])
    print('// Made by tools/pad-art.py from styles/xbox/xbox_one_black.svg of')
    print('// https://github.com/datkat21/controlleroverlays (commit 20271b5), GPL-3.0, by Kat21.')
    print('#pragma once')
    for name, o in (('Shell', rounded(shell, 210)), ('BumperL', by['Button_ZL'][0]), ('BumperR', by['Button_ZR'][0])):
        pts = [(round(x), round(y)) for x, y in o]
        pts = [p for i, p in enumerate(pts) if p != pts[i - 1]]
        print(f'const short kPad{name}[][2] = {{')
        for i in range(0, len(pts), 10): print('    ' + ' '.join(f'{{{x}, {y}}},' for x, y in pts[i:i + 10]))
        print('};')


main()
