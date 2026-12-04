# Lindra

**Dynamisk resonansdämpare** för macOS (AU, VST3, AAX och fristående app). Lindra hittar resonanser som skaver,
ringer eller låter burkigt i samma ögonblick som de uppstår, och dämpar dem bara där och då.

- Manual för användare (svenska): [Docs/Lindra-manual.html](Docs/Lindra-manual.html). Den öppnas också från pluginet via menyn ⋯ → User manual.
- Ladda ned senaste versionen: [github.com/banlukcodes/Lindra/releases/latest](https://github.com/banlukcodes/Lindra/releases/latest)
- Färdiga filer att dela: `Release/` (skapas av `scripts/make-release.sh`).
- Lyssningsexempel: `Ljudexempel/`.

## Mappar

| Mapp | Innehåll |
|---|---|
| `Source/dsp/` | Ljudmotorn: `MultiResolutionEngine` (fyra hörselanpassade lager), `SpectralEngine` (ett lager: detektering och filtrering), `AuditoryScale` (örats ERB-skala), `SensitivityCurve` (banden), `GridSmoother`, `LogGrid`, `AnalyzerData` |
| `Source/` | Plugin-processor, parametrar, presets, ångra/gör om och editorn |
| `Source/gui/` | Utseende (`LookAndFeel`), rattar och knappar (`Controls`) och spektrumvyn (`SpectrumView`) |
| `Source/update/` | Knappen UPDATE: kollar efter nya versioner, kontrollerar signaturen och installerar |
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
./build/LindraUpdateTests_artefacts/Release/LindraUpdateTests                         # uppdateringar, signaturer
./build/LindraHostTests_artefacts/Release/LindraHostTests                             # laddar AU och VST3
auval -strict -v aufx Lndr Lnda                                                       # Apples AU-validering
```

DSP-testerna kontrollerar bland annat följande:
- Ren fördröjning vid Depth 0 (fel under −130 dBFS).
- Exakt latens.
- Att resonanser dämpas utan att brus eller harmoniska toner påverkas.
- Hörselanpassad analys: var lagren tar över (ERB-skalan, Glasberg & Moore 1990), inga skarvar vid överlämningarna,
  inget förekon där och att dämpningen i diskanten börjar när ljudet börjar.
- Maskeringsmodellen: att hörselfiltren har roex-formen (Glasberg & Moore 1990), att hörbara resonanser dämpas lika
  mycket med och utan modellen och att toppar som örat inte hör mest lämnas orörda.
- Källa och filter (Fant 1960): att en fast resonans i brus dämpas ungefär lika mycket från 60 Hz till 3 kHz och i alla
  Detail-lägen, att toner (basgång, riff, uthållna toner) inte dämpas mer, att en sjungen melodis deltoner skonas, att en
  resonans som försvinner glöms och att en ton i slag efter tystnad inte lärs in.
- Band och klipp, alla stereolägen och sidechain.
- Inget förekon före transienter med minimumfas.
- Nivåoberoende resultat vid 44,1–192 kHz.
- CPU-belastning.

## Uppdateringar och nya versioner

Pluginet kollar högst en gång om dagen om det finns en nyare version bland projektets releaser på GitHub. Då visas en
grön knapp, UPDATE, i fönstret. Den som klickar ser vad som är nytt och kan installera direkt.

- Var pluginet kollar står i `releaseFeed` i `Source/update/UpdateConfig.h`, nu `https://github.com/banlukcodes/Lindra/releases`.
  Tomt betyder att knappen är avstängd.
- Varje release har filen `lindra-update.json` med version, filnamn och SHA-256 för zip-filen. Filen är signerad med en
  privat nyckel som bara finns på utvecklarens Mac: `~/Library/Application Support/Lindra Release/update-signing-key.pem`.
  Den publika nyckeln ligger i `Source/update/UpdateKey.h`. Pluginet installerar bara det som är signerat med nyckeln
  och har rätt kontrollsumma.
- Gör en säkerhetskopia av den privata nyckeln. Utan den måste alla installera nästa version för hand en gång.
- `scripts/make-update-key.sh` skapar nyckeln (en gång) och skriver `UpdateKey.h`.
- Versionsnumret står bara i `project()` i `CMakeLists.txt`. Pluginet och skripten läser det därifrån. Bipacksedeln
  och LÄS MIG har det i klartext.

Så släpper du en ny version:

```bash
./scripts/make-release.sh
git add -A
git commit -m "Lindra 1.7" -m "Det här är nytt: ..."
git tag -a v1.7 -m "Lindra 1.7"
./scripts/publish-release.sh
```

`publish-release.sh` kräver GitHub CLI (`brew install gh`, sedan `gh auth login`). Skriptet kontrollerar versionen,
taggen och nyckeln, skickar main och taggen till GitHub och skapar releasen med zip-filen och `lindra-update.json`.
Brödtexten i commit-meddelandet (det andra `-m`) blir "What's new" i pluginet, så skriv den för dem som ska uppdatera.
Sist hämtar skriptet uppdateringen från GitHub och installerar den i tillfälliga mappar, precis som pluginet gör
(`LindraUpdateTests --live`). Dina egna plugin-mappar rörs inte.

## Signering och spridning

Pluginet är ad hoc-signerat. Det fungerar på den här datorn, och på andra Mac-datorer efter att installationsskriptet
har tagit bort karantänflaggan. För bred spridning behövs signering och notarisering med ett Apple Developer-ID.
Pro Tools kräver dessutom att AAX-versionen signeras med PACE (wraptool).

## Licens

Byggd med JUCE 9 under AGPLv3 (se [LICENSE.md](LICENSE.md)). Den som delar pluginet ska också dela källkoden.
Den finns på [github.com/banlukcodes/Lindra](https://github.com/banlukcodes/Lindra).
