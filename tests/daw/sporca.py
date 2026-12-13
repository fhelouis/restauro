#!/usr/bin/env python3
# FCP RESTAURO - prepara la voce "rovinata" per le prove nelle DAW: 20 s della voce vera (WAV float 32) con
# fruscio a -50 dBFS, ronzio a 50 Hz con armoniche (-45 dBFS) e un click ogni 0,7 s.
#   python3 -I tests/daw/sporca.py VOCE.wav OUT.wav [inizio_s]
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
import math, random, struct, sys

src, dst = sys.argv[1], sys.argv[2]
start = float(sys.argv[3]) if len(sys.argv) > 3 else 30.0
with open(src, 'rb') as f:
    b = f.read()
assert b[:4] == b'RIFF' and b[8:12] == b'WAVE'
p, fmt, data = 12, None, None
while p + 8 <= len(b):
    cid, sz = b[p:p + 4], struct.unpack('<I', b[p + 4:p + 8])[0]
    if cid == b'fmt ':
        fmt = struct.unpack('<HHIIHH', b[p + 8:p + 24])
    elif cid == b'data':
        data = b[p + 8:p + 8 + sz]
    p += 8 + sz + (sz & 1)
tag, ch, fs, _, _, bits = fmt
assert bits == 32 and tag in (3, 0xFFFE), 'serve un WAV float 32'
n = int(20 * fs)
off = int(start * fs) * ch * 4
x = struct.unpack('<%df' % (n * ch), data[off:off + n * ch * 4])
rnd = random.Random(7)
amp = 10 ** (-50 / 20) * math.sqrt(3)  # rumore uniforme con valore efficace -50 dBFS
hum = 10 ** (-45 / 20) * math.sqrt(2)
clicks = {int(fs * (0.35 + 0.7 * k)) for k in range(int(20 / 0.7))}
y = []
for i in range(n):
    h = hum * sum(math.sin(2 * math.pi * 50 * k * i / fs) / k for k in (1, 2, 3, 5))
    c = 0.0
    if i in clicks:
        c = 0.5 * (1 if rnd.random() < 0.5 else -1)
    for j in range(ch):
        y.append(x[i * ch + j] + rnd.uniform(-amp, amp) + h + c)
raw = struct.pack('<%df' % len(y), *y)
hdr = b'RIFF' + struct.pack('<I', 36 + len(raw)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, ch, fs, fs * ch * 4, ch * 4, 32)
with open(dst, 'wb') as f:
    f.write(hdr + b'data' + struct.pack('<I', len(raw)) + raw)
print('ok', dst, ch, 'canali', fs, 'Hz')
