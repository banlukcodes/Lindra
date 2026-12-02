# Lindra

**Dynamisk resonansdämpare** för macOS (AU, VST3, AAX och fristående app). Lindra hittar resonanser som skaver,
ringer eller låter burkigt i samma ögonblick som de uppstår, och dämpar dem bara där och då.

- Manual för användare (svenska): [Docs/Lindra-manual.html](Docs/Lindra-manual.html). Den öppnas också från pluginet via menyn ⋯ → User manual.
- Färdiga filer att dela: `Release/` (skapas av `scripts/make-release.sh`).
- Lyssningsexempel: `Ljudexempel/`.

## Mappar

| Mapp | Innehåll |
|---|---|
| `Source/dsp/` | Ljudmotorn: `SpectralEngine` (detektering och filtrering), `SensitivityCurve` (banden), `GridSmoother`, `LogGrid`, `AnalyzerData` |
| `Source/` | Plugin-processor, parametrar, presets, ångra/gör om och editorn |
| `Source/gui/` | Utseende (`LookAndFeel`), rattar och knappar (`Controls`) och spektrumvyn (`SpectrumView`) |
| `Tests/` | `DspTests` (mätningar och WAV-exempel), `PluginTests` (processor och skärmbilder), `HostTests` (laddar AU och VST3 som en DAW) |
| `Docs/` | Manualen (byggs in i pluginet) |
| `Installer/` | Installationsskript och LÄS MIG för zip-filen |
| `Tools/` | `trace_logo.py`, som gjorde om kattfotot till logotypens vektorsilhuett (`Source/gui/CatLogo.h`) |
| `JUCE/` | Ramverket JUCE 9 (nedladdat från github.com/juce-framework/JUCE) |

## Bygga

Kräver Xcode och CMake (`brew install cmake`). JUCE 9.0.6 ligger som git-submodul i `JUCE/`. På en ny klon hämtar du den med `git submodule update --init --depth 1`.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"
cmake --build build --target Lindra_AU Lindra_VST3 Lindra_AAX Lindra_Standalone -j 16
```

AU och VST3 installeras automatiskt i `~/Library/Audio/Plug-Ins`. AAX hamnar osignerad i `Release/AAX (unsigned)`.

Allt i ett steg, med tester och zip-fil:

```bash
./scripts/make-release.sh
```

## Testa

```bash
./build/LindraDspTests_artefacts/Release/LindraDspTests build/test-output             # DSP-mätningar
./build/LindraDspTests_artefacts/Release/LindraDspTests build/test-output --file X.wav # kör en egen fil
./build/LindraPluginTests_artefacts/Release/LindraPluginTests build/test-output       # processor och GUI-bilder
./build/LindraHostTests_artefacts/Release/LindraHostTests                             # laddar AU och VST3
auval -strict -v aufx Lndr Lnda                                                       # Apples AU-validering
```

DSP-testerna kontrollerar bland annat följande:
- Ren fördröjning vid Depth 0 (fel under −140 dBFS).
- Exakt latens.
- Att resonanser dämpas utan att brus eller harmoniska toner påverkas.
- Band och klipp, alla stereolägen och sidechain.
- Inget förekon före transienter med minimumfas.
- Nivåoberoende resultat vid 44,1–192 kHz.
- CPU-belastning.

## Signering och spridning

Pluginet är ad hoc-signerat. Det fungerar på den här datorn, och på andra Mac-datorer efter att installationsskriptet
har tagit bort karantänflaggan. För bred spridning behövs signering och notarisering med ett Apple Developer-ID.
Pro Tools kräver dessutom att AAX-versionen signeras med PACE (wraptool).

## Licens

Byggd med JUCE 9 under AGPLv3. Den som delar pluginet ska också dela källkoden. Lindra har ingen koppling till oeksound eller soothe.
