# GrainForge 4.0.0 — Layer architecture foundation

## Added
- Versioned project baseline 4.0.0, retaining the existing GrainForge instrument, parameter IDs, sample/foley slots, granular engine, modulation and effect processing.
- Persistent 12-category layer model with stable UUID identity.
- LayerManager operations for lookup, update, reordering and per-category counts, in addition to add/remove/duplicate.
- Defensive state restoration: malformed children are ignored, category and parameter ranges are clamped, and duplicate IDs are repaired.
- Layer descriptions remain serialized in the existing plugin state and preset state.

## Important implementation boundary
This release is the v4 architecture foundation, not yet the completed multi-source audio renderer. Layer descriptions are persisted and managed, but they are not yet independent playable DSP voices with per-layer sample loading, effect racks, envelopes or category windows. The existing legacy sample/foley engine and global effects continue to produce audio. Those systems must be migrated incrementally with audio-thread-safe sample publication and bounded real-time processing.

## Build
- JUCE 8.0.9, C++17, CMake, Windows x64 VST3.
- GitHub Actions builds `GrainForge_VST3` and packages the VST3 bundle.

## 4.1 development increment — Layer source playback
- Added a dedicated per-layer sample source pool with asynchronous decoding.
- Added trigger/stop controls with per-source gain, pan and pitch.
- Layer playback is summed independently after the legacy granular engine.
- Runtime source pool is currently 64 slots; the persistent layer model itself has no fixed count.
- UI binding, automatic UUID-to-source assignment, per-layer effect chains and full state persistence of loaded layer audio remain future work.
