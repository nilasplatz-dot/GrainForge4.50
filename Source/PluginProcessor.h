#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Params.h"
#include "Effects.h"
#include "LayerArchitecture.h"

//==============================================================================
struct SampleData
{
    juce::AudioBuffer<float> buf;
    double sr = 44100.0;
    juce::String name;
    std::vector<int> transientPositions;
};

// Thread-sicherer Austausch eines Samples: Message-Thread setzt, Audio-Thread holt per try-lock.
// Alte Samples bleiben in einem kleinen Ring am Leben, damit sie nie im Audio-Thread freigegeben werden.
struct SampleSlot
{
    void set (std::shared_ptr<const SampleData> d)
    {
        std::shared_ptr<const SampleData> dropped;
        {
            const juce::SpinLock::ScopedLockType l (lock);
            dropped = std::move (retired[retiredIdx]);
            retired[retiredIdx] = std::move (data);
            retiredIdx = (retiredIdx + 1) % (int) retired.size();
            data = std::move (d);
        }
        // "dropped" wird hier (ausserhalb des Locks, im Message/Loader-Thread) freigegeben
    }
    bool tryGet (std::shared_ptr<const SampleData>& out) const
    {
        const juce::SpinLock::ScopedTryLockType l (lock);
        if (! l.isLocked()) return false;
        if (out != data) out = data;
        return true;
    }
    std::shared_ptr<const SampleData> get() const
    {
        const juce::SpinLock::ScopedLockType l (lock);
        return data;
    }
private:
    mutable juce::SpinLock lock;
    std::shared_ptr<const SampleData> data;
    std::array<std::shared_ptr<const SampleData>, 4> retired;
    int retiredIdx = 0;
};

// Eigene Sample-Quelle pro Layer. Die Anzahl gespeicherter Layer bleibt unbegrenzt;
// die Echtzeit-Playback-Poolgroesse ist bewusst separat und hier auf 64 gleichzeitige
// Quellen begrenzt. Laden/Decoding erfolgt im Loader-Thread, render() allokiert nicht.
class LayerAudioEngine
{
public:
    static constexpr int maxRealtimeSources = 64;

    bool publishSample (int slot, std::shared_ptr<const SampleData> sample)
    {
        if (! juce::isPositiveAndBelow (slot, maxRealtimeSources)) return false;
        sources[(size_t) slot].sample.set (std::move (sample));
        return true;
    }

    void trigger (int slot, float gain = 1.0f, float pan = 0.0f, float pitchSemitones = 0.0f)
    {
        if (! juce::isPositiveAndBelow (slot, maxRealtimeSources)) return;
        auto& s = sources[(size_t) slot];
        s.gain.store (juce::jlimit (0.0f, 4.0f, gain));
        s.pan.store (juce::jlimit (-1.0f, 1.0f, pan));
        s.pitch.store (juce::jlimit (-48.0f, 48.0f, pitchSemitones));
        s.restart.store (true, std::memory_order_release);
    }

    // Sanftes Stoppen: die Release-Phase der Huellkurve laeuft aus (kein Klick).
    void stop (int slot)
    {
        if (juce::isPositiveAndBelow (slot, maxRealtimeSources))
            sources[(size_t) slot].stop.store (true, std::memory_order_release);
    }

    struct LiveParams
    {
        float gain = 1.0f, pan = 0.0f, pitch = 0.0f;
        bool loop = false, audible = true;
        float attackMs = 5.0f, decayMs = 100.0f, sustain = 1.0f, releaseMs = 50.0f;
        int midiNote = -1;
    };

    // Live-Parameter (Message-Thread schreibt, Audio-Thread liest je Block). Aendert nichts am Abspielzustand.
    void setLive (int slot, const LiveParams& lp)
    {
        if (! juce::isPositiveAndBelow (slot, maxRealtimeSources)) return;
        auto& s = sources[(size_t) slot];
        s.gain.store (juce::jlimit (0.0f, 4.0f, lp.gain));
        s.pan.store (juce::jlimit (-1.0f, 1.0f, lp.pan));
        s.pitch.store (juce::jlimit (-48.0f, 48.0f, lp.pitch));
        s.loop.store (lp.loop);
        s.audible.store (lp.audible);
        s.attackMs.store (juce::jlimit (0.0f, 5000.0f, lp.attackMs));
        s.decayMs.store (juce::jlimit (0.0f, 5000.0f, lp.decayMs));
        s.sustain.store (juce::jlimit (0.0f, 1.0f, lp.sustain));
        s.releaseMs.store (juce::jlimit (0.0f, 10000.0f, lp.releaseMs));
        s.midiNote.store (juce::jlimit (-1, 127, lp.midiNote));
    }

    // Audio-Thread: MIDI-Trigger. Note-On startet passende Layer; Note-Off gibt Loop-Layer (Gate) frei.
    void midiNote (int note, bool on) noexcept
    {
        for (auto& s : sources)
            if (s.midiNote.load (std::memory_order_relaxed) == note)
            {
                if (on) s.restart.store (true, std::memory_order_release);
                else if (s.loop.load (std::memory_order_relaxed)) s.stop.store (true, std::memory_order_release);
            }
    }

    bool isPlaying (int slot) const
    {
        return juce::isPositiveAndBelow (slot, maxRealtimeSources) && sources[(size_t) slot].playingFlag.load();
    }

    // 0..1 Wiedergabeposition im Sample (fuer die Anzeige)
    float positionNormalised (int slot) const
    {
        return juce::isPositiveAndBelow (slot, maxRealtimeSources) ? sources[(size_t) slot].posNorm.load() : 0.0f;
    }

    std::shared_ptr<const SampleData> sampleFor (int slot) const
    {
        if (! juce::isPositiveAndBelow (slot, maxRealtimeSources)) return {};
        return sources[(size_t) slot].sample.get();
    }

    void render (juce::AudioBuffer<float>& output, double hostSampleRate) noexcept
    {
        if (output.getNumChannels() < 2 || hostSampleRate <= 0.0) return;
        const int n = output.getNumSamples();
        if (n <= 0) return;
        auto* outL = output.getWritePointer (0);
        auto* outR = output.getWritePointer (1);
        for (auto& source : sources)
        {
            if (source.adsrSr != hostSampleRate) { source.adsr.setSampleRate (hostSampleRate); source.adsrSr = hostSampleRate; }
            if (source.kill.exchange (false, std::memory_order_acq_rel)) { source.playing = false; source.releasing = false; source.adsr.reset(); }
            if (source.stop.exchange (false, std::memory_order_acq_rel) && source.playing && ! source.releasing)
            {
                source.adsr.noteOff();
                source.releasing = true;
            }
            if (source.restart.exchange (false, std::memory_order_acq_rel))
            {
                source.position = 0.0;
                source.playing = true;
                source.rampInit = false;   // kein Einblenden von alten Gain-Werten
                source.releasing = false;
                source.adsr.setParameters (envParams (source));
                source.adsr.reset();
                source.adsr.noteOn();
            }
            source.playingFlag.store (source.playing, std::memory_order_relaxed);
            if (! source.playing) continue;

            std::shared_ptr<const SampleData> sample;
            if (! source.sample.tryGet (sample) || ! sample || sample->buf.getNumSamples() < 2)
                continue;

            if (! source.releasing)   // waehrend der Release-Phase bleibt die Rate vom noteOff() erhalten
                source.adsr.setParameters (envParams (source));

            const int length = sample->buf.getNumSamples();
            const double lastIndex = (double) (length - 1);
            const float* inL = sample->buf.getReadPointer (0);
            const float* inR = sample->buf.getNumChannels() > 1 ? sample->buf.getReadPointer (1) : inL;
            const double ratio = sample->sr / hostSampleRate * std::pow (2.0, source.pitch.load() / 12.0);
            const bool looping = source.loop.load();
            const float gain = source.audible.load() ? source.gain.load() : 0.0f;
            const float pan = source.pan.load();
            const float angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
            const float targetL = gain * std::cos (angle) * 1.41421356f;
            const float targetR = gain * std::sin (angle) * 1.41421356f;
            if (! source.rampInit) { source.curL = targetL; source.curR = targetR; source.rampInit = true; }
            const float stepL = (targetL - source.curL) / (float) n;
            const float stepR = (targetR - source.curR) / (float) n;

            for (int i = 0; i < n; ++i)
            {
                if (source.position >= lastIndex)
                {
                    if (looping) source.position = std::fmod (source.position, lastIndex);
                    else { source.playing = false; source.releasing = false; source.adsr.reset(); break; }
                }
                const float env = source.adsr.getNextSample();
                if (! source.adsr.isActive())   // Release beendet
                {
                    source.playing = false;
                    source.releasing = false;
                    break;
                }
                const int index = (int) source.position;
                const float frac = (float) (source.position - index);
                const float l = inL[index] + (inL[index + 1] - inL[index]) * frac;
                const float r = inR[index] + (inR[index + 1] - inR[index]) * frac;
                source.curL += stepL; source.curR += stepR;
                outL[i] += l * source.curL * env;
                outR[i] += r * source.curR * env;
                source.position += ratio;
            }
            source.curL = targetL; source.curR = targetR;
            source.posNorm.store ((float) juce::jlimit (0.0, 1.0, source.position / lastIndex), std::memory_order_relaxed);
            source.playingFlag.store (source.playing, std::memory_order_relaxed);
        }
    }

    // Message-Thread: setzt einen Slot komplett zurueck (hartes Stoppen, leeres Sample, Standardwerte).
    void clearSlot (int slot)
    {
        if (! juce::isPositiveAndBelow (slot, maxRealtimeSources)) return;
        auto& s = sources[(size_t) slot];
        s.kill.store (true, std::memory_order_release);
        s.loop.store (false);
        s.audible.store (true);
        s.midiNote.store (-1);
        s.posNorm.store (0.0f);
        s.sample.set ({});
    }

private:
    struct Source
    {
        SampleSlot sample;
        std::atomic<bool> restart { false }, stop { false }, kill { false };
        std::atomic<float> gain { 1.0f }, pan { 0.0f }, pitch { 0.0f };
        std::atomic<bool> loop { false }, audible { true }, playingFlag { false };
        std::atomic<float> attackMs { 5.0f }, decayMs { 100.0f }, sustain { 1.0f }, releaseMs { 50.0f }, posNorm { 0.0f };
        std::atomic<int> midiNote { -1 };
        juce::ADSR adsr;                // Audio-Thread only
        bool releasing = false;         // Audio-Thread only
        double adsrSr = 0.0;            // Audio-Thread only
        double position = 0.0; // Audio-Thread only
        bool playing = false;  // Audio-Thread only
        float curL = 0.0f, curR = 0.0f; // Audio-Thread only: geglaettete Kanal-Gains (kein Zipper-Rauschen)
        bool rampInit = false;          // Audio-Thread only
    };
    static juce::ADSR::Parameters envParams (const Source& s) noexcept
    {
        return { s.attackMs.load() * 0.001f, s.decayMs.load() * 0.001f, s.sustain.load(), s.releaseMs.load() * 0.001f };
    }
    std::array<Source, maxRealtimeSources> sources;
};

static_assert (LayerAudioEngine::maxRealtimeSources == gf::maxAudioSlots,
               "Audio-Slot-Anzahl in LayerArchitecture.h und LayerAudioEngine muss uebereinstimmen");

// Zugriff auf einen Parameter (Rohwert + Normalisierungs-Bereich fuer Modulation)
struct PRef
{
    std::atomic<float>* a = nullptr;
    juce::NormalisableRange<float> r;
    float operator() () const { return a->load(); }
    int   i() const { return (int) std::lround (a->load()); }
    bool  b() const { return a->load() > 0.5f; }
    float mod (float m) const { return modded (a->load(), m); }
    float modded (float v, float m) const
    {
        if (m == 0.0f) return v;
        return r.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, r.convertTo0to1 (v) + m));
    }
};

// Zeit-/Raten-Parameter mit optionaler Tempo-Kopplung (Free / Straight / Dotted / Triplet + Notenwert).
// Liefert den Wert in der Einheit des Reglers (Hz, ms oder s).
struct TRef
{
    PRef v, sync, div;
    Params::TimeUnit unit = Params::TimeUnit::Hz;

    bool isSynced() const { return sync.i() > 0; }
    float operator() (double bpm) const
    {
        const int mode = sync.i();
        if (mode <= 0) return v();
        const double secs = Params::divisionSeconds (div.i(), mode, bpm);
        switch (unit)
        {
            case Params::TimeUnit::Hz:  return (float) (1.0 / secs);
            case Params::TimeUnit::Ms:  return (float) (secs * 1000.0);
            default:                    return (float) secs;
        }
    }
    float mod (double bpm, float m) const { return v.modded ((*this) (bpm), m); }
};

//==============================================================================
class GrainForgeProcessor : public juce::AudioProcessor
{
public:
    GrainForgeProcessor();
    ~GrainForgeProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "GrainForge"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Samples laden: das Dekodieren laeuft in einem Hintergrund-Thread (die Oberflaeche friert nicht ein).
    void loadFileAsync (const juce::File& f, bool foley, std::function<void (bool)> onDone = {});
    // Layer-Samples werden unabhaengig vom Haupt-Sample im Hintergrund dekodiert.
    // Slot-basierte Low-Level-Variante (aus 4.1.0 beibehalten):
    void loadLayerFileAsync (int layerSlot, const juce::File& file, std::function<void (bool)> onDone = {});
    void triggerLayer (int layerSlot, float gain = 1.0f, float pan = 0.0f, float pitchSemitones = 0.0f);
    void stopLayer (int layerSlot);

    // ---- UUID-basierte Layer-API (ab 4.1.2/4.2.0). Nur vom Message-Thread aufrufen. ----
    juce::Uuid addLayer (gf::LayerCategory category, const juce::String& name = {});
    bool removeLayer (const juce::Uuid& id);                 // gibt den Audio-Slot frei
    juce::Uuid duplicateLayer (const juce::Uuid& id);        // eigener Slot, gleiche Sample-Datei
    // Stellt einen geloeschten Layer samt UUID an der Position index wieder her (Undo); laedt das Sample neu.
    bool restoreLayer (const gf::LayerDescription& description, int index);
    int  getLayerIndex (const juce::Uuid& id) const;
    bool updateLayer (const gf::LayerDescription& description); // uebernimmt Parameter, behaelt den Slot
    // Liest den aktuellen Stand, wendet die Aenderung an und schreibt zurueck (Slot/Pfad bleiben konsistent,
    // auch wenn ein asynchroner Ladevorgang zwischenzeitlich den Pfad geaendert hat).
    bool modifyLayer (const juce::Uuid& id, const std::function<void (gf::LayerDescription&)>& change);
    bool moveLayer (const juce::Uuid& id, int newIndex);
    std::vector<gf::LayerDescription> getLayers() const;
    bool getLayer (const juce::Uuid& id, gf::LayerDescription& out) const;

    int  ensureLayerAudioSlot (const juce::Uuid& id);        // -1: Layer unbekannt oder alle 64 Slots belegt
    int  getLayerAudioSlot (const juce::Uuid& id) const;
    void loadLayerFileAsync (const juce::Uuid& id, const juce::File& file, std::function<void (bool)> onDone = {});
    void triggerLayer (const juce::Uuid& id);
    void stopLayer (const juce::Uuid& id);
    void setLayerLooping (const juce::Uuid& id, bool shouldLoop);
    bool isLayerPlaying (const juce::Uuid& id) const;
    std::shared_ptr<const SampleData> getLayerSample (const juce::Uuid& id) const;   // fuer die Waveform-Anzeige
    float getLayerPlayPosition (const juce::Uuid& id) const;                          // 0..1
    bool isLoading() const { return pendingLoads.load() > 0; }
    float getOttBandReductionDb (int band) const { return dynamics.getBandReductionDb (band); }
    bool savePreset (const juce::File& file);
    bool loadPreset (const juce::File& file);
    void loadInitialPreset(); // stellt alle Parameter auf die werkseitigen Startwerte zurueck

    juce::String getSamplePath() const { const juce::ScopedLock l (pathLock); return samplePath; }
    juce::String getFoleyPath() const  { const juce::ScopedLock l (pathLock); return foleyPath; }

    // Slice-Grenzen (0..1) fuer die Chop-Anzeige, aus den aktuellen Parametern
    void getSliceBoundaries (std::vector<float>& out) const;

    // Aktuelles Host-Tempo (fuer die Oberflaeche)
    std::atomic<double> uiBpm { 120.0 };

    juce::AudioProcessorValueTreeState apvts;
    SampleSlot sampleSlot, foleySlot;

    LayerAudioEngine layerAudio;

    // Layer-Master (nur Layer-Summe): Gain 0..1.5, danach Soft-Limiter. Wird im Projekt mitgespeichert.
    std::atomic<float> layerMasterGain { 1.0f };

private:
    juce::AudioBuffer<float> layerBuf;   // Audio-Thread only; in prepareToPlay vorallokiert
    static constexpr int kLayerChunk = 512;
    // Zustandsloser Soft-Limiter: linear bis 0.8, darueber sanft gegen 1.0 (kein hartes Clipping).
    static float softLimit (float x) noexcept
    {
        constexpr float knee = 0.8f;
        const float a = std::abs (x);
        if (a <= knee) return x;
        const float y = knee + (1.0f - knee) * std::tanh ((a - knee) / (1.0f - knee));
        return x < 0.0f ? -y : y;
    }
    // Persistentes Layer-Modell. Zugriff ausschliesslich ueber die Methoden oben (layerLock schuetzt
    // den ValueTree gegen getStateInformation() aus Host-Threads).
    gf::LayerManager layerManager;
    mutable juce::CriticalSection layerLock;     // Message-/Host-Thread, niemals im Audio-Thread
    juce::CriticalSection slotLock;              // serialisiert Slot-Freigabe und Sample-Veroeffentlichung
    std::array<uint32_t, gf::maxAudioSlots> slotGeneration {};  // unter slotLock; verhindert, dass verspaetete Loader-Jobs in wiederverwendete Slots schreiben
    void pushLayerParams();                      // schreibt Gain/Pan/Pitch/Loop/Mute/Solo/Enable in die Engine
    void releaseSlotLocked (int slot);           // slotLock muss gehalten werden
    void resetAllLayerAudio();
    void restoreLayerAudio();                    // laedt nach Preset-/Projekt-Restore alle Layer-Samples neu
    void startLayerLoad (int slot, const juce::File& file, std::function<void (bool)> onDone);

    // ---- Parameter-Referenzen (Name == Parameter-ID) ----
    struct Refs
    {
        PRef mode, mix, pos, spray, pitch, pspray, shape, rev, scan, width, cloudJitter, cloudDrift, cloudSpread, cloudDistribution, chops, autoChop, autoChopMode, autoChopAmount, oneshot,
             master, vel, sus, rootNote, keyTrack, keyAmt, chopKeyMode, bendRange, sampleBpm, stretch,
             noiseType, noiseLvl, noiseTone, foleyLvl, foleyPitch, foleyKey, foleyStart,
             f1On, f1Type, f1Cut, f1Res, f2On, f2Type, f2Cut, f2Res, fRoute,
             distOn, distType, distDrive, distTone, distOut, distMix, distGain,
             crushOn, crushBits, crushRate, crushLossy, crushMix, crushGain,
             specOn, specGate, specReduce, specSmear, specShift, specMix, specGain,
             phOn, phDepth, phCentre, phFb, phMix, phGain,
             flOn, flDepth, flDelay, flFb, flMix, flGain,
             dlOn, dlFb, dlPing, dlPitch, dlFormant, dlMix, dlGain,
             rvOn, rvRoom, rvSize, rvDamp, rvMix, rvGain,
             compOn, compMode, compThreshold, compRatio, compAttack, compMakeup, compDepth, compTime, compGain,
             eqOn, eqLow, eqMid, eqHigh, eqGain, stutterOn, stutterMix, stutterGain, stretchOn;
        TRef size, dens, att, dec, rel, phRate, flRate, dlTime, rvDecay, rvPre, compRelease, stutterTime;
        TRef lRate[12];
        PRef lShape[12], lAmt[12], lDest[12];
    } p;
    PRef bind (const juce::String& id);
    TRef bindTime (const juce::String& id);

    // ---- Stimmen ----
    static constexpr int kMaxGrains = 48;
    struct Grain { bool on = false; double pos = 0, inc = 1; int age = 0, len = 1; float gl = 1, gr = 1, amp = 1; };
    struct Voice
    {
        bool active = false, releasing = false, chop = false, stolen = false, sustained = false;
        int note = 60; float vel = 1.0f; uint32_t age = 0;
        juce::ADSR adsr;
        double dryPos = 0, dryInc = 1, regStart = 0, regEnd = 0, noteRatio = 1.0, foleyRatio = 1.0, scan = 0, spawnTimer = 0, foleyPos = 0;
        std::array<Grain, kMaxGrains> grains;
        fx::NoiseGen nL, nR;
    };
    static constexpr int kVoices = 8;      // Polyphonie
    static constexpr int kSlots = 14;      // + Platz fuer ausfadende (gestohlene) Stimmen
    // Smaller chunks reduce the maximum wait until a changed APVTS value is read.
    // At 48 kHz, 16 samples are about 0.33 ms.
    static constexpr int kChunk = 16;
    std::array<Voice, kSlots> voices;
    uint32_t voiceCounter = 0;
    bool sustainDown = false;

    struct Lfo { float phase = 0.f, sh = 0.f, prev = 0.f; } lfo[12];
    juce::Random rnd;

    std::shared_ptr<const SampleData> curSample, curFoley;
    const SampleData* lastSample = nullptr;

    std::vector<float> fadeTable;
    double sr = 44100.0;
    double bpm = 120.0;
    bool hostPlaying = false;
    float bendTarget = 0.0f, bendCur = 0.0f;   // Pitch-Wheel (-1..1), geglaettet

    // ---- Effekte (nur Wet-Pfad) ----
    static constexpr int kNumStages = 11;
    juce::AudioBuffer<float> dryBuf, wetBuf, tmpBuf;
    juce::dsp::StateVariableTPTFilter<float> filt1, filt2;
    juce::dsp::Phaser<float> phaser;
    fx::DistortionFx dist;
    fx::BitcrusherFx crush;
    fx::SpectralFx spec;
    fx::FlangerFx flanger;
    fx::DelayFx delay;
    fx::ReverbFx reverb;
    fx::DynamicsFx dynamics;
    fx::SimpleEqFx equalizer;
    fx::StutterFx stutter;
    float stageAmt[kNumStages] {};          // Ein-/Ausblend-Zustand je Effekt (kein Klicken beim Schalten)
    bool filtA = false, filtB = false;      // zuletzt aktive Filter (fuer sauberes Ausblenden beim Abschalten)
    fx::Ramp gainR[kNumStages], mixRamp, masterRamp;

    juce::AudioFormatManager formats;
    juce::CriticalSection pathLock;
    juce::String samplePath, foleyPath;
    std::atomic<int> pendingLoads { 0 };

    void handleMidi (const juce::MidiMessage&);
    void noteOn (int note, float vel);
    void noteOff (int note);
    void releaseVoice (Voice& v);
    void releaseAllVoices();
    void renderChunk (juce::AudioBuffer<float>& out, int start, int len, double chunkPpq);
    void processWet (int len, const float* mods, double chunkPpq);
    void killAllVoices();
    std::shared_ptr<SampleData> readSampleFile (const juce::File& f);
    void applyState (juce::ValueTree state);
    static void migrateState (juce::ValueTree& state);
    void applyGainRamp (int stage, float* left, float* right, int numSamples, float gainDb);

    // Slice-Berechnung (gemeinsam fuer Audio und Anzeige)
    struct SliceCfg { int chops; bool autoChop; int mode; int amount; double bpm; };
    static int  sliceCount (const SampleData&, const SliceCfg&);
    static void sliceRange (const SampleData&, const SliceCfg&, int index, double& start, double& end);
    SliceCfg currentSliceCfg() const;

    // muss als Letztes deklariert sein: wird zuerst zerstoert
    juce::ThreadPool loader { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("GrainForge Loader") };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GrainForgeProcessor)
};
