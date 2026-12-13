#!/usr/bin/env python3
# FCP RESTAURO - render di REAPER dei 14 moduli: allineati all'originale (ritardo 0), VST3 = AU, quanto hanno tolto.
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
import array, math, struct, sys, os
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'out')
M = "Clipping,Clicks,Crackle,Hum,Plosives,Noise,Less Room,Breaths,Esses,Mouth Noise,Tone,Steady Level,Pauses,Wind".split(',')
def wav(p):  # canale sinistro
    b = open(p, 'rb').read(); i = 12; f = None
    while i + 8 <= len(b):
        k, n = b[i:i+4], struct.unpack('<I', b[i+4:i+8])[0]
        if k == b'fmt ': f = struct.unpack('<HHIIHH', b[i+8:i+24])
        if k == b'data':
            d = b[i+8:i+8+n]
            if f[5] == 24: return [int.from_bytes(d[j:j+3], 'little', signed=True) / 8388608 for j in range(0, len(d) - 2, 3 * f[1])]
            a = array.array('f' if f[5] == 32 else 'h'); a.frombytes(d[:len(d)//a.itemsize*a.itemsize])
            assert f[5] in (16, 32), f
            return [v / (1 if f[5] == 32 else 32768) for v in a[::f[1]]]
        i += 8 + n + (n & 1)
db = lambda v: 10*math.log10(sum(x*x for x in v)/len(v) + 1e-20)
def lag(x, y, at=240000, n=24000, L=24):  # ritardo di y rispetto a x entro +-L campioni, e quanto si somigliano
    u = x[at:at+n]; best = (-1, 0); eu = sum(a*a for a in u)
    for l in range(-L, L+1):
        w = y[at+l:at+l+n]; c = sum(map(lambda a, b: a*b, u, w)) / math.sqrt(eu*sum(a*a for a in w) + 1e-20); best = max(best, (c, l))
    return best[1], best[0]
s = wav(D + '/sporca.wav'); bad = 0
for i, m in enumerate(M, 1):
    r = {}
    for k in ('vst3', 'au'):
        p = f'{D}/mod-{k}-{i}.wav'
        if os.path.exists(p): r[k] = wav(p)
    if len(r) < 2: print(f'MANCA {m}: {list(r)}'); bad += 1; continue
    n = min(len(s), len(r['vst3']), len(r['au'])); a, u, x = r['vst3'][:n], r['au'][:n], s[:n]
    l, c = lag(x, a); e = db([p-q for p, q in zip(a, u)])
    ok = l == 0 and c > .5 and e < -80 and db(a) > -60; bad += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {m:15s} ritardo {l:3d} (somiglianza {c:.3f})  VST3-AU {e:7.1f} dB  originale {db(x):6.1f}  uscita {db(a):6.1f}  tolto {db([p-q for p, q in zip(x, a)]):6.1f} dB")
sys.exit(bad > 0)
