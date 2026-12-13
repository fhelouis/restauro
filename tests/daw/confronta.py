#!/usr/bin/env python3
# FCP RESTAURO - confronta i render delle DAW con quello della riga di comando (stessi comandi accesi).
#   python3 -I tests/daw/confronta.py SPORCA.wav CLI.wav DAW1.wav [DAW2.wav ...]
# Per ogni render: differenza massima dalla riga di comando (allineato, cercando lo scarto di latenza) e
# livello del rumore tolto (efficace dell'originale meno render).
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
import math, struct, sys

def load(path):
    b = open(path, 'rb').read()
    p, fmt, data = 12, None, None
    while p + 8 <= len(b):
        cid, sz = b[p:p + 4], struct.unpack('<I', b[p + 4:p + 8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', b[p + 8:p + 24])
        elif cid == b'data': data = b[p + 8:p + 8 + sz]
        p += 8 + sz + (sz & 1)
    ch, bits = fmt[1], fmt[5]
    assert bits == 32, path
    x = struct.unpack('<%df' % (len(data) // 4), data)
    return [x[c::ch] for c in range(ch)]

def db(v): return 20 * math.log10(v) if v > 0 else -999

dirty, cli = load(sys.argv[1]), load(sys.argv[2])
n = len(cli[0])
for path in sys.argv[3:]:
    d = load(path)
    best = None
    for lag in (0, 4096, -4096):
        m, k = 0.0, 0
        for i in range(48000, min(n, len(d[0])) - 48000, 7):
            j = i + lag
            if 0 <= j < len(d[0]):
                m = max(m, abs(d[0][j] - cli[0][i])); k += 1
        if best is None or m < best[0]: best = (m, lag)
    m, lag = best
    rem = math.sqrt(sum((dirty[0][i] - d[0][i + lag]) ** 2 for i in range(48000, n - 48000, 3)) / ((n - 96000) / 3))
    print('%-40s scarto %5d  diff max dalla riga di comando %7.1f dB  tolto %6.1f dBFS' % (path.split('/')[-1], lag, db(m), db(rem)))
