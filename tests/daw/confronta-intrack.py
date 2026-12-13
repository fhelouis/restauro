#!/usr/bin/env python3
# FCP RESTAURO - CAPTURE + CLEAN IT + IN TRACK in REAPER: la versione lavorata suona al posto giusto, anche a progetto riaperto.
# La traccia comincia a 2 s del progetto (vedi reaper-intrack.lua). Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
import os
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'confronta-moduli.py')).read().split("s = wav(")[0]
exec(compile(src, 'm', 'exec'))
s = [0.0]*96000 + wav(D + '/sporca.wav'); a = wav(D + '/intrack.wav'); b = wav(D + '/intrack-riaperto.wav'); n = min(len(s), len(a), len(b))
s, a, b = s[:n], a[:n], b[:n]
print('ritardo', lag(s, a, at=288000), ' riaperto = prima: %.1f dB' % db([p-q for p, q in zip(a, b)]))
print('fine della parte lavorata (s):', max((i for i in range(0, n, 480) if db([p-q for p, q in zip(s[i:i+480], a[i:i+480])]) > -90), default=0) / 48000)
for t0, t1 in ((2, 4), (5, 9), (9, 13), (16, 20)):
    x, y = s[t0*48000:t1*48000], a[t0*48000:t1*48000]; print('%2d-%2d s  originale %6.1f  nel progetto %6.1f  differenza %6.1f dB' % (t0, t1, db(x), db(y), db([p-q for p, q in zip(x, y)])))
