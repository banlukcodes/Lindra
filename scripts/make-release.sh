#!/bin/bash
# Bygger Lindra i release-läge, kör alla tester och packar en zip att dela.
#
#   ./scripts/make-release.sh

set -euo pipefail
cd "$(dirname "$0")/.."

VERSION=$(sed -n 's/^project(Lindra VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
BUILD=build
OUT=Release
ZIP="$OUT/Lindra-$VERSION-macOS.zip"

echo "==> Konfigurerar"
cmake -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" > /dev/null

echo "==> Bygger AU, VST3, AAX, fristående app och testprogram"
cmake --build "$BUILD" --target Lindra_AU Lindra_VST3 Lindra_AAX Lindra_Standalone \
      LindraDspTests LindraPluginTests LindraUpdateTests LindraHostTests -j "$(sysctl -n hw.ncpu)" > /dev/null

echo "==> Kör tester"
"$BUILD/LindraDspTests_artefacts/Release/LindraDspTests" "$BUILD/test-output" --quick | tail -1
"$BUILD/LindraPluginTests_artefacts/Release/LindraPluginTests" "$BUILD/test-output" | tail -1
"$BUILD/LindraUpdateTests_artefacts/Release/LindraUpdateTests" | tail -1
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2
auval -strict -v aufx Lndr Lnda | grep "AU VALIDATION"
"$BUILD/LindraHostTests_artefacts/Release/LindraHostTests" | tail -1

echo "==> Samlar filer i $OUT/"
ART="$BUILD/Lindra_artefacts/Release"
mkdir -p "$OUT"
rm -rf "$OUT/Lindra.component" "$OUT/Lindra.vst3" "$OUT/Lindra.app"
cp -R "$ART/AU/Lindra.component" "$ART/VST3/Lindra.vst3" "$ART/Standalone/Lindra.app" "$OUT/"
cp "Installer/Installera Lindra.command" "Installer/LÄS MIG.txt" "Docs/Lindra-manual.html" "$OUT/"
chmod +x "$OUT/Installera Lindra.command"
codesign --force --deep --sign - "$OUT/Lindra.app" 2>/dev/null   # ad hoc, like the plug-ins

echo "==> Packar $ZIP"
STAGE="$(mktemp -d)/Lindra $VERSION"
mkdir -p "$STAGE"
cp -R "$OUT/Lindra.component" "$OUT/Lindra.vst3" "$OUT/Lindra.app" \
      "$OUT/Installera Lindra.command" "$OUT/LÄS MIG.txt" "$OUT/Lindra-manual.html" "$STAGE/"
rm -f "$ZIP"
xattr -cr "$STAGE"
ditto -c -k --norsrc --noextattr --noacl --keepParent "$STAGE" "$ZIP"
rm -rf "$(dirname "$STAGE")"

echo ""
echo "Klart: $ZIP ($(du -h "$ZIP" | cut -f1))"
