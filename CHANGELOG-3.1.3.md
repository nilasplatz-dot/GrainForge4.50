# GrainForge 3.1.3 – OTT Pro Update

## Added
- OTT starting-point presets: Light, Medium, Heavy and Extreme.
- Selecting a preset enables the compressor and selects OTT (3-Band) mode.
- Preset values are written into the existing automatable compressor parameters; they can be edited afterwards and are saved with the host state.
- Three live Low/Mid/High gain-change meters, driven by lock-free atomic telemetry from the DSP.
- Meter telemetry is calculated once per audio block and read by the UI timer.

## DSP notes
- Existing 3-band Linkwitz-Riley crossover and upward/downward compression path retained.
- Meter magnitude represents absolute gain change in dB; it includes both upward and downward action, not only conventional gain reduction.

## Not included yet
- Duplicate independent instances of the same effect and freely reorderable DSP routing. The current effect rack still maps one parameter set and one DSP instance to each effect type. This requires a dedicated effect graph and plugin-state migration and should be treated as a separate major refactor.
