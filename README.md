# GrainForge 4.5.0

> **Kompilierfix, Undo fürs Layer-Löschen, Notennamen für MIDI-Trigger.** Siehe `CHANGELOG-4.5.0.md`. **Unter Linux (GCC 13, JUCE 8.0.9) kompiliert, gelinkt und mit einem Headless-Test geprüft. Nicht unter Windows/MSVC gebaut, nicht in FL Studio getestet.**

# GrainForge 4.4.0

> **Layer-Master mit Soft-Limiter.** Siehe `CHANGELOG-4.4.0.md`. **Nicht kompiliert, nicht in FL Studio getestet.**

# GrainForge 4.3.0

> **Layer-Waveform, Drag-and-Drop, Layer-ADSR, MIDI-Trigger.** Siehe `CHANGELOG-4.3.0.md`. **Nicht kompiliert, nicht in FL Studio getestet.**

# GrainForge 4.2.0

> **Layer Mixer + UUID audio slot binding.** Basis: 4.1.0. Siehe `CHANGELOG-4.2.0.md`. **Nicht kompiliert, nicht in FL Studio getestet** – erst ein grüner GitHub-Actions-Lauf macht diese Version verifiziert.

# GrainForge 4.0.0

> Layer architecture foundation. See `CHANGELOG-4.0.0.md` and `README-V4-ROADMAP.md` for implemented scope and remaining DSP/UI migration.

# GrainForge 3.1.4

A JUCE-based VST3 instrument for Windows 11 and FL Studio, featuring granular playback, chopping, modulation, and built-in effects.

> **Build status:** This repository contains source code and a Windows CI build workflow. The 3.1.4 changes were reviewed by hand and the pure-logic parts were unit-tested, but the full plugin has **not** been compiled yet. A successful CI run and an in-host FL Studio test are required before considering a release verified. No prebuilt VST3 binary is included.

## Features in this source version

- Granular and Chopper playback modes
- MIDI note input, sample root-note/key tracking, pitch and pitch bend
- Up to 12 LFO slots
- Cloud Motion controls: Scatter Shape, Spawn Jitter, Position Drift, and Stereo Spread
- Built-in effects and wet/dry routing
- Host automation and saved plugin state through JUCE APVTS

See the source and in-plugin parameter names for the exact implementation. The OTT mode is a three-band upward/downward compressor inspired by classic OTT behaviour. The Stretch control is not a full pitch-preserving phase-vocoder time-stretch.

## Layer Engine roadmap (3.2.0 foundation)

The 3.2.0 architecture foundation introduces a serializable layer-description model
(`Source/LayerArchitecture.h`) with 12 stable categories, generated layer IDs, and
create/duplicate/delete/category-snapshot operations. Layer descriptions are saved
inside the plugin state and presets under a `LAYERS` ValueTree child. Existing APVTS
parameter IDs and the 3.1.4 audio engine remain in place.

**Important:** this is the data/state foundation, not yet the completed multi-layer
audio engine or hybrid UI. The current audio renderer still processes the original
main sample and Foley slots through the existing shared voice/effect path. Per-layer
sample playback, independent per-layer DSP/effect instances, global overview, and
category workspaces are subsequent implementation milestones.

See `CHANGELOG-3.2.0-layer-architecture.md` for the migration plan and audio-thread
constraints.

## Requirements

### GitHub Actions build

No local compiler is required. GitHub Actions uses a Windows Server 2022 runner with Visual Studio 2022 and downloads JUCE 8.0.9 during configuration. The runner needs network access to GitHub.

### Local Windows build

- Windows 11 (64-bit)
- Visual Studio 2022 with **Desktop development with C++**
- CMake 3.22 or newer
- Git (for the JUCE FetchContent download)


## Live Editing während der Wiedergabe

GrainForge liest die aktuellen APVTS-Parameter direkt im Audio-Thread aus. Änderungen
an Reglern und Host-Automation werden deshalb während laufender Wiedergabe übernommen;
ein Stop/Start des Transports ist für normale Parameteränderungen nicht erforderlich.

Die Render-Aufteilung wurde in 3.1.1 von 32 auf 16 Samples verkleinert. Bei 48 kHz
entspricht das einem Parameter-Abfragefenster von ungefähr 0,33 ms (zusätzlich zur
Host- und Audio-Buffer-Latenz). Die bestehenden Gain-, Mix- und Effekt-Bypass-Rampen
verhindern bei den dafür vorgesehenen Signalwegen harte Pegelsprünge.

Wichtig zum Verhalten der Granular-Synthese:
- Änderungen an Density, Position, Scatter, Pitch und Grain-Größe steuern die neu
  gestarteten Grains. Bereits laufende Grains behalten ihre beim Start gesetzte
  Abspielrichtung, Länge und Abtastrate und laufen sauber aus.
- Effektparameter werden im nächsten Effekt-Verarbeitungsabschnitt übernommen.
- Sample-Dateien werden im Hintergrund geladen. Beim erfolgreichen Austausch des
  Hauptsamples werden aktuell aktive Stimmen beendet, damit keine Stimme gleichzeitig
  auf alte und neue Sample-Daten zugreift.
- Ein Wechsel der Sample-Datei ist daher nicht dasselbe wie das Drehen eines Reglers.

Für FL Studio: Plugin einmal laden, Wiedergabe starten und Regler direkt bewegen.
Wenn ein Parameter nur bei gestopptem Transport reagiert, bitte prüfen, ob der
betreffende Regler tatsächlich an einen APVTS-Parameter gebunden ist und ob FL Studio
die Plugin-Instanz korrekt aktualisiert.

## Build the VST3 with GitHub Actions

1. Create a new GitHub repository. Choose **Public** or **Private** according to your preference.
2. Extract this archive. Upload the **contents** of the `GrainForge-3.1.4-GitHub` folder to the repository root (so `CMakeLists.txt` and `.github/` are at the root).
3. Commit and push to the `main` (or `master`) branch.
4. Open the repository's **Actions** tab and select **Build GrainForge 3.1.4 VST3 (Windows)**.
5. Wait for the workflow to finish successfully. Open the completed run and download the artifact named `GrainForge-3.1.4-VST3-Windows`.
6. Extract the downloaded ZIP. It contains the `GrainForge.vst3` bundle.

The workflow also runs for pull requests. To create a GitHub Release, push a version tag, for example:

```powershell
git tag v3.1.4
git push origin v3.1.4
```

The tag workflow attaches the VST3 ZIP to the GitHub Release. Only publish a release after checking the build log and testing the plugin in a DAW.

## Build locally on Windows

Open **x64 Native Tools Command Prompt for VS 2022** in the repository root and run:

```bat
build_windows.bat
```

Or run the commands directly:

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target GrainForge_VST3 --parallel
```

Expected VST3 bundle:

```text
build\GrainForge_artefacts\Release\VST3\GrainForge.vst3
```

If you have JUCE checked out locally, you can avoid the automatic download by passing its directory:

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64 -DJUCE_DIR="C:\path\to\JUCE"
cmake --build build --config Release --target GrainForge_VST3 --parallel
```

## Install in FL Studio

1. Copy the complete `GrainForge.vst3` **folder** to:
   `C:\Program Files\Common Files\VST3\`
2. In FL Studio, open **Options → Manage plugins**.
3. Run **Find installed plugins** (or rescan the VST3 locations).
4. Find **GrainForge** in the plugin list and load it as an instrument.

Do not copy only a DLL from inside the bundle; VST3 is packaged as a bundle directory on Windows.

## Repository layout

```text
.
├── .github/workflows/build.yml   # Windows VST3 CI build and release workflow
├── Source/                       # JUCE processor, editor, parameters, effects
├── CMakeLists.txt                # CMake/JUCE project definition
├── build_windows.bat             # Local Windows build helper
├── CHANGELOG-3.1.3.md / CHANGELOG-3.1.4.md
├── .gitignore
└── README.md
```

## Dependencies and licensing

- Framework: [JUCE 8.0.9](https://github.com/juce-framework/JUCE) (fetched by CMake)
- Language: C++17
- Build system: CMake
- Plugin format: VST3

JUCE has its own licensing terms; review them before distributing a compiled plugin. No project license has been assigned in this repository. Unless the project owner adds a `LICENSE` file, the source should be treated as **all rights reserved**; do not assume it is open source or freely redistributable.

## Troubleshooting

- **JUCE download fails:** Check that Git is installed and the build machine/runner can access GitHub.
- **CMake cannot find Visual Studio:** Install Visual Studio 2022 and the C++ desktop workload, then use the `Visual Studio 17 2022` generator.
- **Artifact is missing:** Check that the `Build VST3` step succeeded and that the expected `.vst3` bundle exists in the build log.
- **FL Studio does not show the plugin:** Confirm the complete bundle is in the standard VST3 folder and rescan plugins.

## Version notes

### 3.1.4 — Bugfix update

Bug fixes only; parameter IDs are unchanged, so projects and presets from 3.1.3 stay compatible.
Highlights: correct transient detection for Autochop, usable OTT Time knob, click-free filter bypass,
sample paths survive missing files, effect/LFO panels follow loaded presets, error messages when files
cannot be loaded. Full list: [CHANGELOG-3.1.4.md](CHANGELOG-3.1.4.md).

### 3.1.1 — Cloud Motion Update

- Scatter Shape: Uniform, Center-weighted, or Edge-weighted grain placement.
- Spawn Jitter: randomized grain trigger intervals.
- Position Drift: subtle per-voice scan-position movement.
- Stereo Spread: randomized per-grain panning control.
- New controls are exposed as APVTS parameters for host automation and plugin-state persistence.

Existing parameter IDs and the existing VST3 processor identity are intended to remain unchanged in this update.


## Effect Rack (3.1.1 update)

The Effects tab now starts with a `+ Add Effect` control. Its menu lets you add
or remove the existing effect modules from the visible rack. The on/off state
uses the existing APVTS parameters, so enabled modules continue to be processed
by the current wet-signal DSP chain and their state is included in normal plugin
state/preset handling.

Current limitation: this first rack update exposes one slot per existing effect
type. The DSP chain still runs in its established fixed order, and adding the
same effect type multiple times as independent instances (with separate controls
and delay/filter state) is not implemented yet.


### 3.1.3 — OTT-style compressor update

- OTT mode now splits the signal into low, mid and high bands using Linkwitz-Riley crossovers (250 Hz / 5 kHz).
- Each band has its own stereo-linked envelope detector and upward/downward compression curve.
- Added OTT Depth and OTT Time controls; existing threshold, ratio, attack, release and makeup controls remain available.
- Standard compressor mode remains broadband and retains its existing downward-compression behaviour.
- This is an original OTT-style implementation, not a bit-for-bit reproduction of Xfer OTT.


## OTT Pro (3.1.3)

The compressor's OTT mode includes a three-band upward/downward dynamics mode with per-band gain-reduction telemetry. The Effects tab provides Light, Medium, Heavy and Extreme starting-point presets. Presets set the compressor parameters and remain editable afterwards. The Low/Mid/High meters show the maximum absolute gain change measured per audio block (upward and downward action both contribute).

The current effect rack still uses one processor instance per effect type. Independent duplicate instances and freely reorderable serial routing require a separate DSP graph/state migration and are not represented as completed in this release.

### GrainForge 4.1 — Layer source playback foundation
The 4.1 development increment introduces independent sample playback sources alongside the original granular instrument. The processor exposes asynchronous `loadLayerFileAsync(slot, file)`, `triggerLayer(slot, gain, pan, pitchSemitones)` and `stopLayer(slot)` methods. The real-time source pool currently contains 64 slots; the persistent layer-description model remains separately uncapped. This is an engine/API foundation, not yet a finished layer browser: UUID-to-slot UI mapping, per-layer effect racks, envelopes and complete layer-source preset persistence are still pending.
