#!/usr/bin/env python3
# Taratura dello spettro: toni a livello e frequenza noti passano dal servizio dell'editor e si rilegge il dB disegnato.
# uso: python3 tests/colori.py   (da RESTAURO, dopo "make build/restaurod")
import json, math, struct, subprocess, wave, base64, os, sys
p = os.path.abspath('build/selftest/tara.wav'); os.makedirs(os.path.dirname(p), exist_ok=True)
fs = 48000; lev = [0, -10, -20, -40, -60, -80, -100]; hz = [60, 200, 1000, 5000, 12000]
w = wave.open(p, 'wb'); w.setnchannels(1); w.setsampwidth(3); w.setframerate(fs)
for f in hz:
    for L in lev:
        a = 10 ** (L / 20) * 8388607
        w.writeframes(b''.join(struct.pack('<i', int(round(a * math.sin(2 * math.pi * f * i / fs))))[:3] for i in range(fs)))
w.close()
q = subprocess.Popen(['build/restaurod', '--null-output'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
def cmd(c, t):
    q.stdin.write(json.dumps(c) + '\n'); q.stdin.flush()
    while True:
        e = json.loads(q.stdout.readline())
        if e['type'] == t: return e
        if e['type'] == 'error': sys.exit(e)
cmd({'cmd': 'open', 'path': p}, 'loaded'); bad = 0
for sc in (0, 1, 2):
    for i, f in enumerate(hz):
        out = []
        for j, L in enumerate(lev):
            t = i * len(lev) + j
            v = cmd({'cmd': 'view', 'id': 1, 't0': t + .4, 't1': t + .6, 'cols': 60, 'rows': 900, 'scale': sc, 'fmin': 20}, 'view')
            s = base64.b64decode(v['spec']); col = s[30 * 900:31 * 900]; m = max(col); out.append(m / 255 * 130 - 130)
        e = max(abs(a - b) for a, b in zip(out, lev)); bad += e > 1.5
        print(['lin', 'log', 'mel'][sc], f'{f:6d} Hz', ' '.join(f'{x:7.1f}' for x in out), f'  errore max {e:.1f} dB')
q.stdin.close(); q.wait(); os.remove(p)
print('TARATURA OK' if not bad else f'{bad} RIGHE FUORI DI PIU\' DI 1,5 dB'); sys.exit(bool(bad))
