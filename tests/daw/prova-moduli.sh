#!/bin/bash
# FCP RESTAURO: installa, auval su tutti, 14 moduli in REAPER. Dal Terminale: bash tests/daw/prova-moduli.sh
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
cd "$(dirname "$0")/../.."
make install-plugins | tail -1; sleep 3
bash tests/daw/auval-tutti.sh
rm -f tests/daw/out/mod-*.wav
rm -f tests/daw/out/moduli-log.txt
/Applications/REAPER.app/Contents/MacOS/REAPER -newinst -nosplash -new "$PWD/tests/daw/reaper-moduli.lua" &
R=$!  # la nostra copia: se a lavoro finito resta aperta (succede con un altro REAPER gia' aperto) si chiude solo lei
for i in $(seq 180); do grep -q "^fine" tests/daw/out/moduli-log.txt 2>/dev/null && break; kill -0 $R 2>/dev/null || break; sleep 1; done
sleep 5; kill $R 2>/dev/null; wait $R 2>/dev/null
cat tests/daw/out/moduli-log.txt; echo PROVA FINITA
