# GrainForge 3.2.0 — Layer Architecture Foundation

This document defines the next implementation milestone on top of 3.1.4.

## Decisions
- Unlimited logical layers per category (bounded only by available memory/CPU).
- 12 categories: Instruments, Synths, Foley, Noise, Sample, Swells, Glitches, FX, Percussion Loops, Percussion One Shots, One Shots, Loops.
- Hybrid UI: a global overview plus category-specific workspaces.
- Preserve the existing GrainForge processor, parameter IDs, granular/chopper engine, sample slots, and current effect DSP while migrating incrementally.

## Current 3.1.4 baseline (verified from source)
- One main sample slot and one Foley sample slot.
- One shared voice/render engine (8 active voices plus 6 tail slots).
- Existing effect processing is a shared wet path with 11 stages.
- The current effect rack exposes one slot per effect type and processes them in a fixed order. Duplicate independent effect instances and freely reorderable routing are not implemented.
- Existing state uses JUCE APVTS and ValueTree migration.
- The current editor has six engine tabs (grain, chop, effects, texture, modulation, filter), not 12 layer-category windows.

## Implementation sequence
1. Add a serializable Layer data model and stable layer IDs.
2. Add a LayerManager with create, duplicate, delete, reorder, enable, mute, solo, and category filtering.
3. Add a per-layer source abstraction (sample / generated noise / synth source).
4. Add per-layer voice/render instances and sum them into the master bus.
5. Move effect processing to per-layer effect-chain instances; retain a separate master chain.
6. Add global overview and category workspaces.
7. Add project/preset migration and stress tests for large layer counts.

## Audio-thread constraints
- Do not allocate, lock, load files, or destroy shared sample data on the audio thread.
- Prepare DSP and buffers off the audio thread; publish immutable render snapshots atomically or via a bounded lock-free handoff.
- “Unlimited” means no arbitrary UI/product cap; practical limits must be governed by resource use and graceful voice stealing / overload handling.

## Compatibility
The 3.1.4 parameter IDs and plugin identity must remain stable. New layer state should be stored in a separate ValueTree subtree so old presets can be migrated to a default single-layer configuration without changing existing APVTS IDs.

## Included in this foundation archive
- `Source/LayerArchitecture.h`: stable category enum/names, serializable layer description, and ValueTree-backed manager operations.
- `PluginProcessor` owns the manager and persists/restores the `LAYERS` subtree in host state and user presets.

Not included yet: audio rendering for each layer, category/global UI, independent effect-chain DSP, or validated Windows compilation. These are intentionally not represented as finished features.
