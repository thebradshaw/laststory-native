"""Frame counters, for 60 frames a second.

The engine counts many things in frames: a field loaded, stepped by 1 (or 2),
stored back. At 60 frames a second those run twice as fast. This finds every
such site in main.dol (load, addi +-1/+-2 of the loaded register, store to
the same field) and, in the recompiled C++, routes the addi's step through
tls_count(site, step) (tools/tls.cpp): which counts each site's hits per
frame (TLS_COUNTSURVEY) and, at 60, gives 0 on every other frame for the
sites listed as frame counters (TLS_COUNTERS60 file), so they keep time.

    python tools/counters60.py build/extract/sys/main.dol build/recomp [sites.tsv]
"""
import glob, re, struct, sys

LOADS = {32: ('w', 36), 40: ('h', 44), 34: ('b', 38)}   # lwz->stw, lhz->sth, lbz->stb


def text_words(dol):
    d = open(dol, 'rb').read()
    off = struct.unpack('>18I', d[0:72]); addr = struct.unpack('>18I', d[72:144]); size = struct.unpack('>18I', d[144:216])
    for k in range(7):
        if size[k]:
            n = size[k] // 4
            yield addr[k], struct.unpack('>%dI' % n, d[off[k]:off[k] + size[k]])


def find_sites(dol):
    sites = []
    for base, w in text_words(dol):
        for i, x in enumerate(w):
            op = x >> 26
            if op not in LOADS:
                continue
            ra, rb, d = (x >> 21) & 31, (x >> 16) & 31, x & 0xFFFF
            if ra == rb:
                continue
            for j in range(i + 1, min(i + 6, len(w))):
                y = w[j]
                if y >> 26 == 14 and (y >> 16) & 31 == ra:            # addi rC, rA, imm
                    imm = y & 0xFFFF
                    imm = imm - 0x10000 if imm & 0x8000 else imm
                    rc = (y >> 21) & 31
                    if imm not in (1, -1, 2, -2) or rc == rb:
                        break
                    for k in range(j + 1, min(j + 6, len(w))):
                        z = w[k]
                        if z >> 26 == LOADS[op][1] and (z >> 21) & 31 == rc and (z >> 16) & 31 == rb and z & 0xFFFF == d:
                            sites.append((base + 4 * j, imm, LOADS[op][0]))
                            break
                        # rB or rC redefined: give up
                        if z >> 26 in (14, 15, 31, 32, 34, 40, 42, 24, 21) and (z >> 21) & 31 in (rb, rc):
                            break
                    break
                # rA or rB redefined first: give up
                if (y >> 21) & 31 in (ra, rb) and y >> 26 not in (36, 37, 38, 39, 44, 45, 52, 53, 54, 55, 11, 10):
                    break
    return sites


def main(dol, out_dir, tsv=None):
    sites = find_sites(dol)
    index = {a: n for n, (a, _, _) in enumerate(sites)}
    if tsv:
        with open(tsv, 'w') as f:
            for n, (a, imm, k) in enumerate(sites):
                f.write('%d\t%08X\t%d\t%s\n' % (n, a, imm, k))
    pat = re.compile(r'^(\s*c\.r\[\d+\] = c\.r\[\d+\] \+ )(0x[0-9A-F]+u);(\s*// )([0-9A-F]{8}) addi ')
    done = 0
    for path in sorted(glob.glob(out_dir + '/recomp_*.cpp')):
        src = open(path).read().split('\n')
        changed = False
        for i, line in enumerate(src):
            if ' addi ' not in line or 'tls_count' in line:
                continue
            m = pat.match(line)
            if not m or int(m.group(4), 16) not in index:
                continue
            src[i] = '%stls_count(%du, %s, %s);%s%s addi %s' % (m.group(1), index[int(m.group(4), 16)], m.group(2), m.group(1).split('= ')[1].split(' +')[0], m.group(3), m.group(4), line.split(' addi ', 1)[1])
            changed = True
            done += 1
        if changed:
            text = '\n'.join(src)
            if 'tls_count(uint32_t' not in text:
                text = text.replace('\n', '\nuint32_t tls_count(uint32_t site, uint32_t step, uint32_t old);\n', 1)
            open(path, 'w').write(text)
    print('%d sites found, %d instrumented' % (len(sites), done))


if __name__ == '__main__':
    main(*sys.argv[1:])
