#!/bin/sh
# Prova automatica dell'editor: apre un file, seleziona, Spectral Repair, Assistant, esporta, schermate a piu' larghezze.
# Uso: tests/editor-selftest.sh FILE.wav [CARTELLA] [FILE2.wav]   (account finto, nessun dato al server, nessuna scheda audio)
cd "$(dirname "$0")/.." || exit 1
OUT="${2:-$PWD/build/selftest}"
mkdir -p "$OUT/fcp" "$OUT/userdata"
printf '{"email":"test@example.com","device":"abcd1234","registered":true}\n' > "$OUT/fcp/account.json"
env -u ELECTRON_RUN_AS_NODE FCP_RESTAURO_DIR="$OUT/fcp" FCP_REGISTER_URL="https://127.0.0.1:9/" RESTAURO_USERDATA="$OUT/userdata" \
  RESTAURO_NULL_AUDIO=1 RESTAURO_SELFTEST="$OUT" RESTAURO_SELFTEST_FILE="$1" RESTAURO_SELFTEST_FILE2="$3" \
  ../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron editor
cat "$OUT/selftest.json"
