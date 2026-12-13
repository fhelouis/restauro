#!/bin/bash
# FCP RESTAURO: compila, installa i plugin nel Mac, li fa validare da macOS (auval) e crea gli installer .pkg.
# Va lanciato dal Terminale (fuori dal sandbox di Claude):  bash "RESTAURO/installer/installa-e-prova.sh"
set -euo pipefail
cd "$(dirname "$0")/.."
make plugins plugin-test
make install-plugins
sleep 2
echo "---- auval (Audio Unit) ----"
auval -v aufx Rstr Fcpl | tail -4
echo "---- installer .pkg ----"
make pkg
ls -la build/*.pkg
