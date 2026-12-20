# GrainForge 4.4.0 - Layer-Master und Soft-Limiter

Basis: GrainForge 4.3.0.

## Build- und Teststatus (ehrlich)

| Pruefung | Status |
|---|---|
| Quelltext von Hand geprueft, Klammerbilanz der geaenderten Dateien | Ja |
| Limiter-Formel separat mit g++ getestet (monoton, Ausgang <= 1.0) | Ja |
| Kompiliert (Windows / MSVC / JUCE 8.0.9) | **Nein** |
| GitHub-Actions-Build | **Nein** |
| FL-Studio-Test | **Nein** |

4.2.0 und 4.3.0 waren ebenfalls nie kompiliert.

## Neu

- **Layer-Master-Regler** (0..1.5, Anzeige in dB, Doppelklick = 0 dB) oben im Layers-Tab. Wirkt nur auf die Summe der Layer,
  nicht auf die bestehende Granular-/Chop-Engine.
- **Soft-Limiter** auf der Layer-Summe: linear bis 0.8, darueber tanh-Knie gegen 1.0. Mehrere laute Layer uebersteuern nicht mehr hart.
- Die Layer werden dafuer blockweise (512 Samples) in einen in `prepareToPlay` vorallokierten Puffer gerendert und danach addiert.
  Keine Allokation im Audio-Thread.
- Der Master-Wert wird im Projekt/Preset gespeichert (`layerMasterGain`); aeltere Presets laden mit 1.0, "Initial Preset" setzt zurueck.
- Der Regler folgt Preset-/Projektwechseln automatisch.

## Bekannte Luecken

- Master-Regler ist kein APVTS-Parameter: nicht automatisierbar, nicht per LFO modulierbar.
- Limiter ist ein statischer Soft-Clipper, kein lookahead-Limiter; bei sehr starker Uebersteuerung entstehen Obertoene.
- Alle uebrigen Punkte aus CHANGELOG-4.3.0.md (Sample-Bearbeitung, Layer-Effekte, MIDI-Learn, Undo) bleiben offen.
