#!/bin/sh
# FCP RESTAURO - installazione su Linux senza permessi di amministratore.
#   ./install.sh               app in ~/.local/share/fcp-restauro, plugin VST3 in ~/.vst3
#   ./install.sh --uninstall   lo toglie
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
VST3="$HOME/.vst3"
APP="$HOME/.local/share/fcp-restauro"
DESKTOP="$HOME/.local/share/applications/fcp-restauro.desktop"
if [ "${1:-}" = "--uninstall" ]; then
  rm -rf "$VST3/FCP RESTAURO.vst3" "$APP" "$DESKTOP"
  echo "FCP RESTAURO removed / tolto."
  exit 0
fi
[ -d "$HERE/FCP RESTAURO.vst3" ] || { echo "FCP RESTAURO.vst3 not found next to install.sh"; exit 1; }
mkdir -p "$VST3"
rm -rf "$VST3/FCP RESTAURO.vst3"
cp -R "$HERE/FCP RESTAURO.vst3" "$VST3/"
rm -rf "$APP"
mkdir -p "$APP" "$(dirname "$DESKTOP")"
cp -R "$HERE/app" "$APP/app"
cp "$HERE/fcp-restauro.png" "$APP/"
# alcune distribuzioni (Ubuntu 23.10 e dopo) vietano la sandbox di Electron ai programmi fuori dai pacchetti di sistema:
# solo in quel caso l'app parte senza (mostra solo le sue pagine, non naviga in rete)
FLAG=""
unshare -Ur true 2>/dev/null || FLAG=" --no-sandbox"
printf '[Desktop Entry]\nType=Application\nName=FCP RESTAURO\nComment=Audio restoration\nExec="%s"%s %%f\nIcon=%s\nCategories=AudioVideo;Audio;\nTerminal=false\n' \
  "$APP/app/fcp-restauro" "$FLAG" "$APP/fcp-restauro.png" > "$DESKTOP"
chmod +x "$HERE"/*.AppImage 2>/dev/null || true
echo "FCP RESTAURO installed / installato: $APP e $VST3/FCP RESTAURO.vst3"
echo "Rescan the plug-ins in your DAW / Fai ripetere la ricerca dei plugin alla DAW."
echo "Email: start FCP Factory once and enter it there / avvia una volta FCP Factory e inserisci li' l'email."
