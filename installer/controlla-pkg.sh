#!/bin/bash
# FCP RESTAURO: apre i .pkg in una cartella temporanea e controlla che dentro ci sia tutto, alla versione giusta. Non installa niente.
# uso: bash RESTAURO/installer/controlla-pkg.sh
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
set -uo pipefail
cd "$(dirname "$0")/.."
V=$(sed -n 's/.*kRestauroVersion = "\([^"]*\)".*/\1/p' plugin/core/RestauroCore.h | head -1); err=0
no() { echo "  NO  $1"; err=1; }
for a in AppleSilicon:arm64 Intel:x86_64; do
  P="build/FCP-RESTAURO-$V-${a%%:*}.pkg"; W=${a##*:}; echo "== $P"
  [ -f "$P" ] || { no "manca"; continue; }
  T=$(mktemp -d "${TMPDIR:-/tmp}/ctl.XXXX"); pkgutil --expand-full "$P" "$T/x" || { no "non si apre"; continue; }
  R="$T/x/core.pkg/Payload"
  for b in "Applications/FCP RESTAURO.app" "Library/Audio/Plug-Ins/Components/FCP RESTAURO.component" "Library/Audio/Plug-Ins/VST3/FCP RESTAURO.vst3"; do
    x="$R/$b"; [ -d "$x" ] || { no "$b"; continue; }
    v=$(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' "$x/Contents/Info.plist"); [ "$v" = "$V" ] || no "$b: versione $v"
    codesign --verify --deep --strict "$x" 2>/dev/null || no "$b: firma non valida"
    for e in "$x/Contents/MacOS/"*; do [ "$(lipo -archs "$e")" = "$W" ] || no "$b: $(lipo -archs "$e") invece di $W"; done
    [ -s "$x/Contents/Resources/yamnet.fcpm" ] || no "$b: manca yamnet.fcpm"
  done
  cmp -s "$R/Applications/FCP RESTAURO.app/Contents/Resources/demucs-vocals.fcpm" ../PRECISION/models/demucs-vocals.fcpm || no "rete della voce"
  ls -d "$T"/x/factory-*.pkg/Payload/Applications/"FCP Factory.app" >/dev/null 2>&1 || no "manca FCP Factory"
  grep -rq "rm -rf" "$T/x/core.pkg/Scripts" && no "lo script finale cancella qualcosa"
  echo "  $(du -h "$P" | cut -f1 | tr -d ' ') · controllato"
  rm -rf "${T:?}"
done
[ $err = 0 ] && echo "TUTTO A POSTO" || { echo "CI SONO ERRORI"; exit 1; }
