# GrainForge 4.2.0 – UUID Audio Slot Binding + Layer Mixer

Basis: **GrainForge 4.1.0** (die geplante Version 4.1.2 war nicht vorhanden und wurde nicht vorausgesetzt).
4.2.0 enthält Schritt 1 (UUID-Audio-Slot-Binding) und Schritt 2 (Layer-Mixer-Tab) der Projektübergabe.

## Build- und Teststatus (ehrlich)

| Prüfung | Status |
|---|---|
| Quelltext von Hand geprüft (Typen, Lebenszyklen, Locking) | Ja |
| Kompiliert (Windows / MSVC / JUCE 8.0.9) | **Nein – nicht durchgeführt** |
| GitHub-Actions-Build | **Nein – noch nicht gelaufen** |
| FL-Studio-Test (Laden, Hören, Preset-Restore) | **Nein – nicht durchgeführt** |

Die Änderungen sind nicht mit einer erfolgreich gebauten Plugin-Version gleichzusetzen. Erst ein grüner CI-Lauf
und ein Test in FL Studio machen 4.2.0 „verifiziert“.

## 1. Audio-Architektur (Schritt 1)

`Source/LayerArchitecture.h`
- `LayerDescription` hat neu `audioSlot` (-1 = keiner, sonst 0..63) und `loop`; beides wird im ValueTree gespeichert.
- Abwärtskompatibilität: Presets ohne `audioSlot`/`loop` laden mit -1/false; Slots werden danach vergeben.
- `LayerManager`: `ensureAudioSlot(UUID)`, `audioSlotFor(UUID)`, `releaseAudioSlot(UUID)`, `isSlotUsed`,
  `descriptions()`, `find()`.
- `restore()` verwirft doppelt vergebene Slots (beschädigte Presets) – es gibt nie zwei Layer mit demselben Slot.
- `duplicate()` erzeugt ein Layer ohne Slot (eigener Slot folgt über den Processor) und fügt es direkt hinter dem Original ein.
- `maxAudioSlots = 64`, per `static_assert` gegen `LayerAudioEngine::maxRealtimeSources` abgesichert.

`Source/PluginProcessor.h/.cpp`
- Neue UUID-API (nur Message-Thread): `addLayer`, `removeLayer`, `duplicateLayer`, `updateLayer`, `modifyLayer`,
  `moveLayer`, `getLayers`, `getLayer`, `ensureLayerAudioSlot`, `getLayerAudioSlot`,
  `loadLayerFileAsync(UUID, File, cb)`, `triggerLayer(UUID)`, `stopLayer(UUID)`, `setLayerLooping(UUID, bool)`,
  `isLayerPlaying(UUID)`. Die Slot-basierten 4.1.0-Funktionen bleiben erhalten.
- `layerManager` ist jetzt privat und durch `layerLock` geschützt (auch `getStateInformation` kann aus Host-Threads kommen).
- **Slot-Freigabe:** Löschen stoppt den Slot, leert das Sample und erhöht eine Generationsnummer. Ein verspätet
  fertiger Loader-Job für einen freigegebenen/neu vergebenen Slot wird verworfen (kein „fremdes“ Sample in wiederverwendeten Slots).
- **Restore:** `applyState` setzt alle Layer-Slots zurück, stellt das Modell wieder her und lädt die Samples aller
  Layer mit vorhandenem `sourcePath` neu. Fehlende Dateien bleiben im Modell (Pfad geht nicht verloren), der Layer ist dann stumm.
- „Initial Preset“ leert jetzt zusätzlich alle Layer (vorher blieb das Layer-Modell bestehen).
- `sourcePath` wird erst nach erfolgreichem Dekodieren gespeichert.
- **Fix gegenüber 4.1.0:** `loader.addJob (lambda, true)` in `loadLayerFileAsync` passt zu keiner `ThreadPool::addJob`-Überladung
  und hätte vermutlich nicht kompiliert; das überflüssige `true` wurde entfernt.

`LayerAudioEngine`
- Live-Parameter pro Slot (`setLive`): Gain, Pan, Pitch, Loop, „hörbar“ (Enable/Mute/Solo) wirken sofort auf laufende Wiedergabe.
- Gain/Pan werden pro Block linear geglättet (kein Zipper-Rauschen, kein Knacken bei Mute/Solo).
- Loop-Wiedergabe mit Positions-Wrap; Mute/Solo/Disable lassen die Wiedergabeposition weiterlaufen.
- Solo-Logik: Sobald ein aktivierter Layer Solo hat, sind nur Solo-Layer hörbar.
- Audio-Thread: weiterhin keine Allokationen, keine Locks (nur `tryGet`), keine Dateizugriffe.

## 2. Layer Mixer (Schritt 2)

`Source/LayerMixer.h` (neu), siebter Tab **„Layers“** im Editor; die sechs bestehenden Tabs und ihre Indizes sind unverändert.
- Kategorie-Filter (Alle + 12 Kategorien), „+ New Layer“ (in der gefilterten Kategorie, sonst „Sample“).
- Pro Layer: Name, Kategorie, On, Mute, Solo, Loop, Play, Stop, Sample laden (Dateibrowser), Gain, Pan, Pitch (ganze Halbtöne),
  Hoch/Runter, Duplizieren, Löschen (mit Rückfrage).
- Die Liste erkennt externe Modelländerungen (Preset laden, Projekt-Restore, fertig geladenes Sample) automatisch und baut sich neu auf.
- Anzeige „Layers n | audio slots x / 64“; ein Layer ohne freien Slot wird markiert und kann kein Sample laden.

## Bekannte Lücken (nicht Teil von 4.2.0)

- Kein Build, kein FL-Studio-Test.
- Keine Waveform-Anzeige, kein Drag-and-Drop, kein MIDI-Trigger-Routing, keine Layer-Bearbeitungsfenster, keine Layer-ADSR/-Effekte.
- Layer-Regler sind (noch) keine APVTS-Parameter: nicht automatisierbar und nicht per LFO modulierbar.
- Layer laufen nach der alten Engine ohne Master-Regler/Limiter; mehrere laute Layer können übersteuern.
- Es gibt kein Undo für Layer-Löschen.
- Mehr als 64 Layer sind speicherbar, aber nur 64 haben Audio-Slots.
