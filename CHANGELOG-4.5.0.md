# GrainForge 4.5.0

## Behoben
- **Kompilierfehler (seit 4.1.x vorhanden):** `LayerManager::add` rief `juce::ValueTree::add()` auf, das es nicht gibt. Ersetzt durch `addChild (..., -1, nullptr)`. Ohne diese Korrektur ließ sich das Projekt nicht kompilieren.
- `LayerManager::duplicate` und `GrainForgeProcessor::duplicateLayer` lieferten bei unbekannter UUID eine *zufällige* neue UUID (`return {}`) statt einer Null-UUID. Jetzt `juce::Uuid::null()`, sodass Aufrufer Fehlschläge per `isNull()` erkennen.

## Neu
- **Undo fürs Layer-Löschen:** Button „Undo delete (n)“ im Layers-Tab. Stellt den zuletzt gelöschten Layer mit gleicher UUID, Position, allen Einstellungen und neu geladenem Sample wieder her. Bis zu 10 Schritte. Der Undo-Speicher wird beim Laden eines Presets / Initial Preset geleert. Ist kein Audio-Slot mehr frei, bleibt der Layer wie bei >64 Layern im Modell, aber stumm.
  - Neue API: `GrainForgeProcessor::restoreLayer`, `getLayerIndex`, `LayerManager::insert`.
- **Notennamen-Eingabe für den MIDI-Trigger:** Wert per Doppelklick als Text eingeben: `C5`, `c#4`, `Db6`, `A-1`, eine Zahl 0..127 oder `Off`. FL-Schema: C5 = 60, C0 = 0. Ohne Oktave gilt Oktave 5. Ungültige Eingaben ergeben „Off“.

## Geändert
- `CMakeLists.txt`: Version 4.5.0.

## Prüfstatus
- Kompilierung und Link des VST3 unter Linux (GCC 13.3, JUCE 8.0.9): **ja**.
- Headless-Test (Layer anlegen, Sample laden, Trigger, Rendern ohne NaN, Limiter hält Spitze ≤ 1,0 bei 6 lauten Layern, State speichern/laden, Duplizieren, Entfernen, Undo, Notennamen-Rundreise 0..127, Initial Preset): **bestanden**.
- Windows-Build (MSVC) / GitHub-Actions-Lauf: **nein**.
- Test in FL Studio, Bedienoberfläche optisch: **nein**.

## Weiterhin offen
Layer-Effekte, Sample-Bearbeitung, Layer-Regler als APVTS-Parameter, MIDI-Learn.
