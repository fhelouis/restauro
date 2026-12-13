#!/bin/bash
# FCP RESTAURO · installer .pkg NON firmato con un certificato Apple (manca l'account sviluppatore): aprirlo con clic destro > Apri.
# Contiene l'app FCP RESTAURO in /Applications (prima: make editor-app), il plugin AU (/Library/Audio/Plug-Ins/Components), il plugin
# VST3 (/Library/Audio/Plug-Ins/VST3) e FCP Factory. La rete della voce (84 MB) sta solo nell'app: i plugin la leggono da li'
# (come in tutti gli installer FCP, solo quella del Mac giusto). Leggimi IT/EN dentro l'installer e LEGGIMI.txt accanto.
# uso (dalla cartella RESTAURO):  make pkg   ->  build/FCP-RESTAURO-<versione>-AppleSilicon.pkg e -Intel.pkg
#   installer/build-pkg.sh <versione> [arm64|x86_64|universal]
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
VERSION="${1:-$(sed -n 's/.*kRestauroVersion = "\([^"]*\)".*/\1/p' plugin/core/RestauroCore.h | head -1)}"
[ -n "$VERSION" ] || { echo "versione non trovata in plugin/core/RestauroCore.h"; exit 1; }
ARCH="${2:-}"
if [ -z "$ARCH" ]; then "$0" "$VERSION" arm64; "$0" "$VERSION" x86_64; exit 0; fi
case "$ARCH" in arm64) SUFFIX=-AppleSilicon; FARCH=arm64;; x86_64) SUFFIX=-Intel; FARCH=x64;; universal) SUFFIX=; FARCH=;; *) echo "architettura sconosciuta: $ARCH"; exit 1;; esac
B=build/pkg$SUFFIX
rm -rf "$B"; mkdir -p "$B/root/Library/Audio/Plug-Ins/Components" "$B/root/Library/Audio/Plug-Ins/VST3" "$B/root/Applications" "$B/scripts" "$B/res"
cp -R "build/plugins/FCP RESTAURO.component" "$B/root/Library/Audio/Plug-Ins/Components/"
cp -R "build/plugins/FCP RESTAURO.vst3" "$B/root/Library/Audio/Plug-Ins/VST3/"
APP="editor/dist/mac-universal/FCP RESTAURO.app"
[ -d "$APP" ] || { echo "manca $APP: make editor-app"; exit 1; }
AV=$(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' "$APP/Contents/Info.plist")
[ "$AV" = "$VERSION" ] || { echo "l'app e' la $AV, l'installer la $VERSION: make editor-app"; exit 1; }
for f in demucs-vocals.fcpm yamnet.fcpm restaurod; do [ -s "$APP/Contents/Resources/$f" ] || { echo "nell'app manca $f: make editor-app"; exit 1; }; done
cp -R "$APP" "$B/root/Applications/"
if [ "$ARCH" != universal ]; then
  while IFS= read -r -d '' f; do
    a=$(lipo -archs "$f" 2>/dev/null || true)
    case "$a" in *" "*) lipo -thin "$ARCH" "$f" -output "$f.thin" && mv "$f.thin" "$f";; esac
  done < <(find "$B/root" -type f -print0)
fi
for X in "$B/root/Applications/FCP RESTAURO.app" "$B/root/Library/Audio/Plug-Ins/Components/FCP RESTAURO.component" "$B/root/Library/Audio/Plug-Ins/VST3/FCP RESTAURO.vst3"; do
  codesign --force --deep --sign - --timestamp=none "$X" >/dev/null 2>&1
  codesign --verify --deep --strict "$X"
done
cat > "$B/scripts/postinstall" <<'EOS'
#!/bin/bash
# le DAW rileggono l'elenco delle Audio Unit
/usr/bin/killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOS
chmod +x "$B/scripts/postinstall"
pkgbuild --analyze --root "$B/root" "$B/components.plist" >/dev/null
python3 -I -c 'import plistlib,sys
p=sys.argv[1]; d=plistlib.load(open(p,"rb"))
for c in d: c["BundleIsRelocatable"]=False; c["BundleOverwriteAction"]="upgrade"
plistlib.dump(d,open(p,"wb"))' "$B/components.plist"
pkgbuild --root "$B/root" --component-plist "$B/components.plist" --scripts "$B/scripts" \
  --identifier it.felicianochiriaco.restauro.pkg --version "$VERSION" --install-location / "$B/core.pkg"
source "../VIXER/FCP-FACTORY-app/scripts/pkg-factory.sh" "$B" "$FARCH"
case "$ARCH" in arm64) HOSTS=arm64;; x86_64) HOSTS=x86_64;; *) HOSTS=arm64,x86_64;; esac
cp installer/benvenuto.html installer/leggimi.html "$B/res/"
cat > "$B/distribution.xml" <<EOX
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>FCP RESTAURO $VERSION</title>
  <organization>it.felicianochiriaco</organization>
  <welcome file="benvenuto.html" mime-type="text/html"/>
  <readme file="leggimi.html" mime-type="text/html"/>
  <options customize="never" require-scripts="true" hostArchitectures="$HOSTS"/>
  <volume-check><allowed-os-versions><os-version min="11.0"/></allowed-os-versions></volume-check>
  $FACTORY_DIST_SCRIPT
  <choices-outline><line choice="core"/>$FACTORY_DIST_OUTLINE</choices-outline>
  <choice id="core" title="FCP RESTAURO"><pkg-ref id="it.felicianochiriaco.restauro.pkg"/></choice>
  <pkg-ref id="it.felicianochiriaco.restauro.pkg" version="$VERSION" onConclusion="none">core.pkg</pkg-ref>
  $FACTORY_DIST_CHOICES
</installer-gui-script>
EOX
OUT="build/FCP-RESTAURO-$VERSION$SUFFIX.pkg"
productbuild --distribution "$B/distribution.xml" --resources "$B/res" --package-path "$B" "$OUT"
echo "creato: $OUT ($(du -h "$OUT" | cut -f1)) — NON firmato/notarizzato: aprire con clic destro > Apri"
