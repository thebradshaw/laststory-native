"""Cheats: SETUP's Cheats page, in the recompiled code.

The Gecko codes posted for the USA disc (SLSEXJ) on the WiiRd forum, "The Last Story [SLSEXJ]",
https://wiird.gamehacking.org/forum/index.php?topic=9431.0 (by lee4, from a Japanese list, and Kaoru),
change single instructions of the game's program. The port runs that program translated to C++, so a
code can't be written into memory; this puts each change into the translation instead, behind a switch:

    if (tls_cheat(N)) { the code's instruction } else { the game's own }

tls_cheat (tools/cheats.cpp) reads the switches from TLS_CHEATS once. With all of them off the game
runs as on the disc. Each site is checked against the word the code expects to replace; a disc whose
program differs there gets no cheat at that site (and the build says so).

    python tools/cheats.py build/extract/sys/main.dol build/recomp
"""
import glob, re, struct, sys

# Switch numbers: the same in tools/cheats.cpp.
HEALTH, LIVES, SKILL, ARROWS, EXP, GOLD, SPELLS, RUN, STEAL = range(9)

# (switch, address, the word there on the disc, C++ for the code's version, how it fits)
#   'swap': in place of the game's instruction; 'before': runs, then the game's instruction.
SITES = [
    # Kaoru, "HP doesn't decrease": C212C620 819F0000 2C0C0000 40820008 FC400090 FC020040.
    # Where a character's HP (+4) is held to its maximum, a party member's (first word 0) is set to it.
    (HEALTH, 0x8012C620, 0xFC020040, 'if (ld32(c.r[31]) == 0u) c.f[2] = c.f[0];', 'before'),
    # lee4: 0412DF48 38030000. A character's lives (+0x224) count down when they fall: not here.
    (LIVES, 0x8012DF48, 0x3803FFFF, 'c.r[0] = c.r[3];', 'swap'),
    # lee4, "Skill gauge fills to max": 0412E8C8 D0980008. The gauge (+8) takes its maximum (f4).
    (SKILL, 0x8012E8C8, 0xD0180008, '{ uint32_t ea = (c.r[24] + 0x8u); st32(ea, as_u32((float)c.f[4])); }', 'swap'),
    # lee4, "Never run out of arrows": 041EA100 38A00000. A shot takes 0 arrows, not 1.
    (ARROWS, 0x801EA100, 0x38A00001, 'c.r[5] = 0u;', 'swap'),
    # lee4, "EXP multiplier": C2449E24 1C8400xx 909B008C. The experience a battle gives, times the setting.
    (EXP, 0x80449E24, 0x909B008C, 'c.r[4] *= tls_cheat(%d);' % EXP, 'before'),
    # lee4, "Sell weapons to max out gold": 0444D6A0 60000000. Money that comes in fills the purse (999,999).
    (GOLD, 0x8044D6A0, 0x4C810020, '', 'swap'),
    # lee4, "Spell casting speed x4": 0410CBD8 3860012C, 041A3528 3860012C. The casting-speed bonus 300%.
    (SPELLS, 0x8010CBD8, 0x48027591, 'c.r[3] = 300u;', 'swap'),
    (SPELLS, 0x801A3528, 0x4BF90C41, 'c.r[3] = 300u;', 'swap'),
    # lee4, "Move speed x2": 0410CA68 38600064. The movement-speed bonus (ability 0x1B) 100%.
    (RUN, 0x8010CA68, 0x48027701, 'c.r[3] = 100u;', 'swap'),
    # lee4, "Steal items while attacking": 040FE25C 60000000. The check for the steal ability always passes.
    (STEAL, 0x800FE25C, 0x41820258, '', 'swap'),
]


def word(dol, a):
    off = struct.unpack('>18I', dol[0:72]); addr = struct.unpack('>18I', dol[72:144]); size = struct.unpack('>18I', dol[144:216])
    for k in range(18):
        if size[k] and addr[k] <= a < addr[k] + size[k]:
            return struct.unpack('>I', dol[off[k] + a - addr[k]:off[k] + a - addr[k] + 4])[0]
    return None


def main(dol_path, out_dir):
    dol = open(dol_path, 'rb').read()
    want = {}
    for s in SITES:
        if word(dol, s[1]) == s[2]:
            want[s[1]] = s
        else:
            print('cheats: %08X is not as expected on this disc; that cheat is left out there' % s[1])
    line = re.compile(r'^(\s*)(.*?)(  // ([0-9A-F]{8}) .*)$', re.M)
    done = 0
    for path in sorted(glob.glob(out_dir + '/recomp_*.cpp')):
        t = open(path).read()
        if 'tls_cheat(' in t:
            sys.exit('%s is already patched: run wiikit.recomp again first' % path)
        hit = [0]

        def sub(m):
            s = want.get(int(m.group(4), 16))
            if not s:
                return m.group(0)
            hit[0] += 1
            own = m.group(2)
            new = (s[3] + ' ' + own).strip() if s[4] == 'before' else s[3]
            return '%sif (tls_cheat(%d)) { %s } else { %s }%s' % (m.group(1), s[0], new, own, m.group(3))

        t = line.sub(sub, t)
        if hit[0]:
            k = t.index('\n', t.rindex('#include')) + 1
            t = t[:k] + 'uint32_t tls_cheat(int which);\n' + t[k:]
            open(path, 'w').write(t)
            done += hit[0]
    print('cheats: %d of %d sites' % (done, len(SITES)))
    if done != len(want):
        sys.exit('cheats: some sites were not found in the recompiled code')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
