# GrainForge 4.0 — Engineering roadmap

## Locked product decisions
- Unlimited user-created layers (bounded in practice by CPU/RAM).
- 12 categories: Instruments, Synths, Foley, Noise, Sample, Swells, Glitches, FX, Percussion Loops, Percussion One Shots, One Shots, Loops.
- Hybrid UI: global overview plus focused category workspaces.
- Existing GrainForge granular instrument, MIDI behavior, modulation, effects and parameter compatibility are retained during migration.

## Migration stages
1. **State/model (included):** persistent layer IDs, category model, CRUD, duplication, ordering, validation.
2. **Per-layer source engine:** independent sample decode on loader thread, immutable sample snapshots, real-time-safe handoff, playback position and pitch.
3. **Per-layer mixer:** gain/pan/mute/solo, voice allocation, normalization/headroom strategy, master summing.
4. **Per-layer processing:** independent effect chains with deterministic order and bypass ramps; reuse DSP modules only where state ownership is safe.
5. **Hybrid interface:** global layer list, category tabs, focused editor, drag/drop, search and browser.
6. **Preset migration and QA:** backward-compatible state migration, stress tests with many layers, automation, host reload, FL Studio validation.

## Real-time constraints
- No file I/O, heap allocation, mutex waits or shared-pointer destruction on the audio thread.
- Sample decoding and waveform analysis run off the audio thread.
- UI edits are published to DSP using immutable snapshots or bounded lock-free queues.
- “Unlimited” means no artificial product cap; expose diagnostics and avoid silently exhausting resources.

## Build validation
Use the included Windows GitHub Actions workflow. A successful CI run is required before calling the VST3 binary verified.

## 4.1 implementation status — source playback foundation
- Added `LayerAudioEngine` with 64 real-time source slots, independent playback positions and per-source gain/pan/pitch.
- Added `loadLayerFileAsync`, `triggerLayer` and `stopLayer` to `GrainForgeProcessor`.
- Layer files are decoded through the existing background loader and published through `SampleSlot`.
- The source pool is deliberately separate from the persistent layer list. At present, UI controls do not yet map layer UUIDs to source slots; this is the next integration task.
- Audio is currently summed post-main-engine; per-layer effect racks, envelopes, voice triggering and persistence of layer source paths are not yet implemented.

## 4.2.0 implementation status — UUID slot binding + Layer Mixer
- Layer-UUIDs sind an Audio-Slots 0..63 gebunden (`audioSlot` im ValueTree, Vergabe/Freigabe/Duplikate, Presets abwärtskompatibel).
- Layer-Gain/Pan/Pitch/Loop/Mute/Solo/Enable wirken live auf die Wiedergabe; Samples werden beim Restore neu geladen.
- Neuer Tab „Layers“ mit Erstellen/Duplizieren/Löschen/Verschieben, Kategorie-Filter, Sample-Laden, Play/Stop.
- Offen: Build/CI-Verifikation, Waveform, Drag-and-Drop, MIDI-Trigger, Layer-ADSR/-Effekte, Automation/LFO-Anbindung der Layer-Regler.

## 4.3.0 implementation status — waveform, drag-and-drop, layer ADSR, MIDI trigger
- Pro Layer: ADSR-Huellkurve, MIDI-Trigger-Note, Waveform mit Playhead, Drag-and-Drop-Laden.
- Offen: Build/CI-Verifikation, Sample-Bearbeitung, Sample Browser, Layer-Effekte, Automation/LFO-Anbindung der Layer-Regler, Master/Limiter.
