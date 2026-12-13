#!/usr/bin/env python3
# FCP RESTAURO - prova del servizio dell'editor (build/restaurod): ogni modulo nuovo, STOP e vista mentre la rete lavora.
# uso: python3 tests/editor/servizio.py <voce e musica.wav> [riferimento per de-bleed.wav]   (da RESTAURO, dopo make build/restaurod)
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
import json, queue, subprocess, sys, threading, time
P = subprocess.Popen(['build/restaurod', '--null-output'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
Q = queue.Queue()
threading.Thread(target=lambda: [Q.put(json.loads(l)) for l in P.stdout if l.startswith('{')], daemon=True).start()
bad = 0
def send(**c): P.stdin.write(json.dumps(c) + '\n'); P.stdin.flush()
def wait(*types, t=120):
    end = time.time() + t
    while time.time() < end:
        try: e = Q.get(timeout=max(.01, end - time.time()))
        except queue.Empty: break
        if e['type'] in types: return e
    return {'type': 'TIMEOUT'}
def idle(t=240):
    end, last, on = time.time() + t, None, False
    while time.time() < end:
        e = wait('busy', 'error', 'history', 'assist', t=t)
        if e['type'] == 'busy':
            if not e['on']: return last
            on = True
        elif e['type'] in ('error', 'TIMEOUT'):
            last = e
            if not on: return e  # rifiutato prima di cominciare
        elif e['type'] in ('history', 'assist') and (last is None or last['type'] != 'assist'): last = e
    return last
def check(ok, what):
    global bad; bad += not ok; print('  ok   ' if ok else '  FAIL ', what)
def mod(m, sel=None, **p):
    t = time.time(); send(cmd='apply', module=m, label=m, sel=sel or {}, params=p); r = idle()
    return r, time.time() - t
send(cmd='open', path=sys.argv[1]); L = wait('loaded'); wait('history'); D = L['seconds']
print(f"{L['path']}: {D:.1f} s, {L['channels']} canali")
send(cmd='apply', module='isolate', label='x', sel={}, params={'voice': 0, 'rest': -60}); wait('progress'); time.sleep(.3)
t = time.time(); send(cmd='view', id=7, t0=0, t1=D, cols=300, rows=64); v = wait('view', t=5); check('spec' in v and time.time() - t < 1, f'vista mentre la rete lavora: {time.time()-t:.2f} s')
t = time.time(); send(cmd='cancel'); r = wait('error'); idle(); check(r and r['type'] == 'error' and 'cancel' in r['message'], f'STOP in {time.time()-t:.1f} s: {r}')
r, t = mod('isolate', voice=0, rest=-60); check(r['type'] == 'history' and r['pos'] == 1, f'isolate {t:.1f} s')
send(cmd='undo'); wait('history'); r, t2 = mod('isolate', voice=-60, rest=0); check(t2 < t / 4, f'volumi cambiati: la voce separata e\' gia\' pronta ({t2:.2f} s)')
send(cmd='undo'); wait('history')
send(cmd='learn', what='eq', sel={}); e = wait('learned', 'error'); check(len(e.get('ref', [])) == 54, 'EQ imparato')
r, t = mod('eqmatch', sel={'t0': 1, 't1': 4}, ref=[x + (i - 27) * .3 for i, x in enumerate(e['ref'])], amount=100, range=12); check(r['type'] == 'history', f"eqmatch {t:.1f} s: {r.get('steps', [r])[-1]}")
send(cmd='learn', what='ambience', sel={'t0': 0, 't1': .4}); e = wait('learned', 'error'); check(e['type'] == 'learned', 'stanza imparata')
r, t = mod('ambience', sel={'t0': 2, 't1': 2.5}, mode=0, level=0); check(r['type'] == 'history' and r['ambience'], f'ambience {t:.1f} s')
r, t = mod('ambience', mode=0, level=0); check(r['type'] == 'error', f"ambience senza selezione: {r.get('message')}")
r, t = mod('interpolate', sel={'t0': 3, 't1': 3.004}); check(r['type'] == 'history', 'interpolate')
r, t = mod('interpolate'); check(r['type'] == 'error', f"interpolate senza selezione: {r.get('message')}")
r, t = mod('loudness', target=-16, ceiling=-1); check(r['type'] == 'history', f"loudness {t:.1f} s: {r.get('steps', [r])[-1]}")
r, t = mod('azimuth', mode=0); check(r['type'] == ('history' if L['channels'] == 2 else 'error'), f"azimuth {t:.1f} s: {(r.get('steps') or [r])[-1]}")
r, t = mod('phase', mode=0); check(r['type'] == 'history', f"phase {t:.1f} s: {r.get('steps', [r])[-1]}")
r, t = mod('engine', windOn=1); check(r['type'] == 'history', f'de-wind {t:.1f} s')
send(cmd='jump', pos=0); wait('history')
# ---- terza serie
r, t = mod('rustle', sens=50, red=24, top=6000); check(r['type'] == 'history', f"rustle {t:.1f} s: {(r.get('steps') or [r])[-1]}")
r, t = mod('bleed', amount=100, red=24); check(r['type'] == 'error', f"bleed senza riferimento: {r.get('message')}")
r, t = mod('bleed', ref='/non/esiste.wav', amount=100, red=24); check(r['type'] == 'error', f"bleed con un file che non c'e': {r.get('message')}")
if len(sys.argv) > 2:
    r, t = mod('bleed', ref=sys.argv[2], amount=100, red=24); check(r['type'] == 'history', f"bleed {t:.1f} s: {(r.get('steps') or [r])[-1]}")
r, t = mod('center', center=0, sides=-60, focus=50); check(r['type'] == ('history' if L['channels'] == 2 else 'error'), f"center {t:.1f} s {r.get('message', '')}")
r, t = mod('deconstruct', tonal=0, noise=-20, hits=0); check(r['type'] == 'history', f'deconstruct {t:.1f} s')
r, t = mod('wow', mode=0, amount=100); check(r['type'] in ('history', 'error'), f"wow {t:.1f} s: {r.get('message') or r['steps'][-1]}")
r, t = mod('recovery', mode=1, cut=7000, top=16000, level=0); check(r['type'] == 'history', f"recovery {t:.1f} s: {(r.get('steps') or [r])[-1]}")
r, t = mod('timepitch', time=125, pitch=2, mode=0); check(r['type'] == 'history' and abs(r['seconds'] - D * 1.25) < .001, f"timepitch {t:.1f} s: {r.get('seconds')} s, {(r.get('steps') or [r])[-1]}")
send(cmd='view', id=9, t0=0, t1=D * 1.25, cols=300, rows=64); check('spec' in wait('view', t=10), 'vista con la durata nuova')
send(cmd='undo'); r = wait('history'); check(abs(r['seconds'] - D) < .001, 'annulla: torna la durata di prima')
r, t = mod('timepitch', sel={'t0': 2, 't1': 4}, time=50, pitch=0, mode=1); check(r['type'] == 'history' and abs(r['seconds'] - D + 1) < .001 and r['changed'][0] == 2, f"due secondi a meta': {r.get('seconds')} s")
send(cmd='preview', module='timepitch', sel={'t0': 2, 't1': 3}, params={'time': 200, 'pitch': 0, 'mode': 0}); r = wait('state', 'error'); check(r['type'] == 'state', 'anteprima con durata nuova'); send(cmd='stop'); idle(2)
send(cmd='jump', pos=0); r = wait('history'); check(abs(r['seconds'] - D) < .001, 'torna l\'originale')
# ---- quarta serie
def said(r): return r.get('message') or (r.get('steps') or [r])[-1]
for m, p in (('feedback', {}), ('dropouts', {}), ('guitar', {'squeak': 18, 'pick': 10, 'amp': 12})):
    r, t = mod(m, **p); check(r['type'] in ('history', 'error') and 'TIMEOUT' not in r['type'], f'{m} {t:.1f} s: {said(r)}')
r, t = mod('contour', sel={'t0': 2, 't1': 3.2}, end=1.5); check(r['type'] in ('history', 'error'), f'contour {t:.1f} s: {said(r)}')
r, t = mod('eq', lowDb=-3, highDb=2); check(r['type'] == 'history', f'eq {t:.1f} s')
r, t = mod('channels', width=140); check(r['type'] == ('history' if L['channels'] == 2 else 'error'), f'channels {t:.1f} s: {said(r)}')
r, t = mod('signal', hz=1000); check(r['type'] == 'error', f'signal senza selezione: {said(r)}')
r, t = mod('signal', sel={'t0': 2.5, 't1': 2.8}, hz=1000); check(r['type'] == 'history', 'signal')
r, t = mod('align', mode=0); check(r['type'] == 'error', f'align senza riferimento: {said(r)}')
r, t = mod('align', ref=sys.argv[1], mode=0); check(r['type'] in ('history', 'error'), f'align con se stesso {t:.1f} s: {said(r)}')
send(cmd='similar', sel={'t0': 2.5, 't1': 2.8}, sens=50); e = wait('similar', 'error'); idle(); check(e['type'] == 'similar', f"similar: {len(e.get('list', []))} {e.get('message', '')}")
send(cmd='jump', pos=0); r = wait('history')
for it, name in ((0, 'AUTO'), (1, 'DIALOGUE')):
    send(cmd='assist', intent=it, strength=1, apply=True, sel={}); a = wait('assist', 'error'); idle()
    print(f"  {name}:", {k: a.get(k) for k in ('applied', 'isolated', 'voiceAndMusic', 'message')}, (a.get('report') or {}).get('classes', [])[:4])
    send(cmd='jump', pos=0); wait('history')
P.terminate(); print('tutto bene' if not bad else f'{bad} FALLITE'); sys.exit(bad > 0)
