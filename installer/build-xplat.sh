#!/bin/zsh
# FCP RESTAURO - setup Windows (.exe, NSIS) e archivio Linux (.tar.gz) dai plugin di tools/cross-build.sh.
# Ognuno contiene README, LEGGIMI e l'installer di FCP Factory (regola dell'ecosistema FCP).
#   prima: ZIG=/percorso/zig tools/cross-build.sh all
#   uso:   zsh installer/build-xplat.sh [win|linux|all]   ->  build/FCP-RESTAURO-<v>-Windows-x64-setup.exe, build/FCP-RESTAURO-<v>-Linux-x64.tar.gz
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
set -e
cd "${0:A:h}/.."
V=$(sed -n 's/.*kRestauroVersion = "\([^"]*\)".*/\1/p' plugin/core/RestauroCore.h | head -1); [[ -n $V ]] || { echo "versione non trovata in plugin/core/RestauroCore.h"; exit 1; }
FD=../VIXER/FCP-FACTORY-app/dist
NSIS=${NSIS:-$HOME/Library/Caches/electron-builder/nsis/nsis-3.0.4.1}
python3 -I installer/readme-xplat.py >/dev/null
WHAT=${1:-all}
# --- Windows
if [[ $WHAT != linux ]]; then
W="build/win-x64/FCP RESTAURO.vst3"; FW=$FD/FCP-Factory-win-setup.exe; AW=editor/dist/win-unpacked
for f in "$W" "$FW" "$AW/FCP RESTAURO.exe" "$AW/resources/restaurod.exe" "$AW/resources/demucs-vocals.fcpm"; do [[ -e $f ]] || { echo "manca $f"; exit 1; }; done
T=$(mktemp -d "${TMPDIR:-/tmp}/hwin.XXXX")
cp -R "$AW" "$T/app"
# icona .ico (un PNG a 256 punti dentro un ico), per i collegamenti
sips -z 256 256 editor/build/icon.png --out "$T/i.png" >/dev/null
python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); open(sys.argv[2],"wb").write(struct.pack("<HHHBBBBHHII",0,1,1,0,0,0,0,1,32,len(d),22)+d)' "$T/i.png" "$T/restauro.ico"
cp -R "$W" "$T/"; cp installer/win/*.txt "$T/"; cp LICENSE.txt "$T/"; cp "$FW" "$T/"
OUTW=$PWD/build/FCP-RESTAURO-$V-Windows-x64-setup.exe
rm -f "$OUTW"
NSISDIR="$NSIS" "$NSIS/mac/makensis" -V2 -DVERSION=$V -DSRC="$T" -DOUT="$OUTW" installer/win/restauro-setup.nsi
rm -rf "$T"
echo "OK $OUTW ($(du -h "$OUTW" | cut -f1)) — non firmato (Beta)"
fi
# --- Linux
if [[ $WHAT != win ]]; then
L="build/linux-x64/FCP RESTAURO.vst3"; FL=$FD/FCP-Factory-linux-x86_64.AppImage; AL=editor/dist/linux-unpacked
for f in "$L" "$FL" "$AL/fcp-restauro" "$AL/resources/restaurod" "$AL/resources/demucs-vocals.fcpm"; do [[ -e $f ]] || { echo "manca $f"; exit 1; }; done
N=FCP-RESTAURO-$V-Linux-x64
T=$(mktemp -d "${TMPDIR:-/tmp}/hlin.XXXX"); mkdir "$T/$N"
cp -R "$AL" "$T/$N/app"; cp editor/build/icon.png "$T/$N/fcp-restauro.png"
chmod 755 "$T/$N/app/fcp-restauro" "$T/$N/app/resources/restaurod"
cp -R "$L" "$T/$N/"; cp installer/linux/install.sh installer/linux/*.txt LICENSE.txt "$T/$N/"; cp "$FL" "$T/$N/"
chmod 755 "$T/$N/"*.AppImage "$T/$N/install.sh"
rm -f "build/$N.tar.gz"
COPYFILE_DISABLE=1 tar --uid 0 --gid 0 --uname root --gname root -czf "build/$N.tar.gz" -C "$T" "$N"
rm -rf "$T"
echo "OK build/$N.tar.gz ($(du -h "build/$N.tar.gz" | cut -f1))"
fi
