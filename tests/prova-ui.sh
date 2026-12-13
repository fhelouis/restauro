#!/bin/sh
# Prova automatica dell'editor con due file (sporco e pulito) e confronto.
cd "$(dirname "$0")/.." || exit 1
rm -f build/selftest/selftest.json
./tests/editor-selftest.sh "$PWD/tests/daw/out/sporca.wav" "$PWD/build/selftest" "$PWD/tests/daw/out/cli.wav" | tail -90
echo; echo FINE-SELFTEST
