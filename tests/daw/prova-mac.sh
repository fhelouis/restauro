#!/bin/bash
# FCP RESTAURO: installa i plugin nel Mac, li fa validare da macOS (auval) e li prova in REAPER (VST3 e AU) sulla
# voce di prova (RESTAURO_VOCE, se no ascolto/voce-prova.wav) con Target -6 dB; poi confronta i render di REAPER con quello della riga di comando.
# Va lanciato dal Terminale (fuori dal sandbox di Claude):  bash "RESTAURO/tests/daw/prova-mac.sh"
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
set -euo pipefail
cd "$(dirname "$0")/../.."
export RESTAURO_VOCE="${RESTAURO_VOCE:-$PWD/ascolto/voce-prova.wav}"; VOCE="$RESTAURO_VOCE"
make plugins build/restauro
make install-plugins
sleep 2
echo "---- auval (Audio Unit) ----"
auval -v aufx Rstr Fcpl | grep -E "AU VALIDATION|Latency|PASS|FAIL" | tail -6
echo "---- REAPER ----"
mkdir -p tests/daw/out
rm -f tests/daw/out/reaper-*.wav
/Applications/REAPER.app/Contents/MacOS/REAPER -newinst -nosplash -new "$PWD/tests/daw/reaper-render.lua" || true
cat tests/daw/out/reaper-log.txt
echo "---- confronto con la riga di comando ----"
build/restauro render "$VOCE" tests/daw/out/cli.wav --target -6 --bits 32 > /dev/null
for k in vst3 au; do
  echo "== $k (misura contro l'originale)"
  build/restauro measure "$VOCE" "tests/daw/out/reaper-$k.wav" | sed -n 2,6p
done
echo "== riga di comando"
build/restauro measure "$VOCE" tests/daw/out/cli.wav | sed -n 2,6p
