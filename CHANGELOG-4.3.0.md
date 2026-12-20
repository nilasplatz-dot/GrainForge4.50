# GrainForge 4.3.0 – Layer-Waveform, Drag-and-Drop, Layer-ADSR, MIDI-Trigger

Basis: GrainForge 4.2.0 (UUID-Audio-Slot-Binding + Layer Mixer).

## Build- und Teststatus (ehrlich)

| Prüfung | Status |
|---|---|
| Quelltext von Hand geprüft, Klammerbilanz aller geänderten Dateien | Ja |
| Kompiliert (Windows / MSVC / JUCE 8.0.9) | **Nein** |
| GitHub-Actions-Build | **Nein** |
| FL-Studio-Test | **Nein** |

Auch 4.2.0 war nie kompiliert. Erst ein grüner CI-Lauf und ein Test in FL Studio machen den Stand verifiziert.

## Neu

**Layer-Huellkurve (ADSR)** – `LayerAudioEngine`
- Pro Layer Attack/Decay (0–5000 ms), Sustain (0–100 %), Release (0–10000 ms); gespeichert im Layer-ValueTree
  (`attackMs`, `decayMs`, `sustain`, `releaseMs`). Ältere Presets laden mit Standardwerten (5 ms / 100 ms / 100 % / 50 ms).
- `stopLayer` gibt jetzt sanft frei (Release statt hartem Abschneiden). Das Löschen eines Layers stoppt weiterhin hart
  (internes `kill`-Flag), damit ein wiederverwendeter Slot nie Reste spielt.
- Audio-Thread: weiterhin keine Allokation, kein Lock; `juce::ADSR` pro Quelle.

**MIDI-Trigger**
- Pro Layer eine MIDI-Note (`midiNote`, -1 = aus). Note-On startet den Layer, Note-Off gibt Loop-Layer (Gate) frei;
  One-Shots ignorieren Note-Off. Anzeige in FL-Studio-Notennamen (C5 = 60).
- Ausloesung im Audio-Thread über `LayerAudioEngine::midiNote()` (Flags, blocksynchron: Latenz bis zu einem Audioblock).
- Die bestehende Granular-/Chop-Engine reagiert unverändert ebenfalls auf dieselben Noten.

**Waveform pro Layer**
- Peak-Anzeige (400 Buckets) mit Playhead; berechnet im Message-Thread aus dem geladenen Sample, nie im Audio-Thread.
- Neue Engine-Abfragen `sampleFor(slot)` und `positionNormalised(slot)`, Processor: `getLayerSample(UUID)`, `getLayerPlayPosition(UUID)`.

**Drag-and-Drop**
- Audiodatei (wav, aif, aiff, flac, ogg, mp3) auf eine Layer-Zeile ziehen: lädt in diesen Layer.
- Dateien auf die freie Fläche der Liste ziehen: pro Datei (max. 16) ein neuer Layer in der gewählten Kategorie; ist kein Slot frei, wird der Layer nicht angelegt.

**Mixer**
- Zeilenhöhe 154 px (drei Reglerzeilen + Waveform); die Liste aktualisiert sich mit 15 Hz.

## Bekannte Lücken

- Kein Build, kein FL-Studio-Test, keine Preset-Restore-Tests.
- Layer-Regler (inkl. ADSR) sind keine APVTS-Parameter: nicht automatisierbar, nicht per LFO modulierbar.
- MIDI-Noten lassen sich nur als Zahl oder per Regler eingeben (keine Texteingabe wie "C5"); kein MIDI-Learn.
- Waveform-Peaks werden bei jedem Neuaufbau der Liste neu berechnet; bei sehr vielen langen Samples kann das kurz spürbar sein.
- Noch keine Sample-Bearbeitung (Trimmen, Loop-Punkte), kein Sample-Browser, keine Layer-Effekte.
- Kein Master-Regler/Limiter für die Layer-Summe; kein Undo für Layer-Löschen.
