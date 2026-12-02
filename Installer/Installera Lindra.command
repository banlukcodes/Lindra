#!/bin/bash
# Installerar Lindra (AU + VST3) för den inloggade användaren.
# Högerklicka och välj "Öppna" första gången.

set -e
cd "$(dirname "$0")"

AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"

echo ""
echo "  LINDRA – installation"
echo "  ---------------------"

if [ ! -d "Lindra.component" ] || [ ! -d "Lindra.vst3" ]; then
    echo "  Hittar inte Lindra.component och Lindra.vst3 i samma mapp som det här skriptet."
    exit 1
fi

mkdir -p "$AU_DIR" "$VST3_DIR"
rm -rf "$AU_DIR/Lindra.component" "$VST3_DIR/Lindra.vst3"
cp -R "Lindra.component" "$AU_DIR/"
cp -R "Lindra.vst3" "$VST3_DIR/"

# Ta bort macOS-spärren för nedladdade filer (pluginet är inte signerat med ett Apple Developer-ID)
xattr -dr com.apple.quarantine "$AU_DIR/Lindra.component" "$VST3_DIR/Lindra.vst3" 2>/dev/null || true

# Be macOS läsa in Audio Units på nytt
killall -9 AudioComponentRegistrar 2>/dev/null || true

if [ -d "Lindra.app" ]; then
    mkdir -p "$HOME/Applications"
    rm -rf "$HOME/Applications/Lindra.app"
    cp -R "Lindra.app" "$HOME/Applications/"
    xattr -dr com.apple.quarantine "$HOME/Applications/Lindra.app" 2>/dev/null || true
    echo "  ✓ Fristående app:  ~/Applications/Lindra.app"
fi

echo "  ✓ Audio Unit:      $AU_DIR/Lindra.component"
echo "  ✓ VST3:            $VST3_DIR/Lindra.vst3"
echo ""
echo "  Klart! Starta om Logic eller din DAW så dyker Lindra upp under Lindra Audio."
echo ""
