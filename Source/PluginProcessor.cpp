#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace Params;

namespace
{
    // Kubische (Hermite-)Interpolation: deutlich weniger Hoehenverlust/Aliasing bei Pitch-Aenderungen als linear
    inline void readStereo (const juce::AudioBuffer<float>& b, double pos, float& l, float& r)
    {
        const int n = b.getNumSamples();
        if (! (pos >= 0.0) || pos >= (double) (n - 1)) { l = r = 0.0f; return; }   // inkl. NaN, vor dem int-Cast
        const int i = (int) pos;
        const float f = (float) (pos - (double) i);
        const int i0 = juce::jmax (0, i - 1), i2 = i + 1, i3 = juce::jmin (n - 1, i + 2);
        const float* L = b.getReadPointer (0);
        const float* R = b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0);
        auto herm = [f] (float y0, float y1, float y2, float y3)
        {
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * f + c2) * f + c1) * f + y1;
        };
        l = herm (L[i0], L[i], L[i2], L[i3]);
        r = herm (R[i0], R[i], R[i2], R[i3]);
    }

    inline float lfoValue (int shape, float ph, float cur, float prev)
    {
        switch (shape)
        {
            case 0:  return std::sin (2.0f * fx::kPi * ph);
            case 1:  return ph < 0.25f ? 4.0f * ph : (ph < 0.75f ? 2.0f - 4.0f * ph : 4.0f * ph - 4.0f);
            case 2:  return 2.0f * ph - 1.0f;
            case 3:  return ph < 0.5f ? 1.0f : -1.0f;
            case 4:  return cur;                                                   // Sample & Hold (Stufen)
            default: return prev + (cur - prev) * (ph * ph * (3.0f - 2.0f * ph)); // Random (weich interpoliert)
        }
    }
}

void GrainForgeProcessor::applyGainRamp (int stage, float* left, float* right, int numSamples, float gainDb)
{
    auto& r = gainR[stage];
    r.begin (fx::dbToGain (gainDb), numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = r.next();
        left[i] *= g; right[i] *= g;
    }
}

//==============================================================================
PRef GrainForgeProcessor::bind (const juce::String& id)
{
    PRef r;
    r.a = apvts.getRawParameterValue (id);
    auto* par = apvts.getParameter (id);
    jassert (r.a != nullptr && par != nullptr);
    if (par != nullptr) r.r = par->getNormalisableRange();
    return r;
}

TRef GrainForgeProcessor::bindTime (const juce::String& id)
{
    const auto* tp = findTimeParam (id);
    jassert (tp != nullptr);
    TRef t;
    t.v = bind (id);
    t.sync = bind (tp->syncId);
    t.div = bind (tp->divId);
    t.unit = tp->unit;
    return t;
}

GrainForgeProcessor::GrainForgeProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "GRAINFORGE", createLayout())
{
    formats.registerBasicFormats();

   #define GF_BIND(x) p.x = bind (#x);
    GF_BIND(mode) GF_BIND(mix) GF_BIND(pos) GF_BIND(spray) GF_BIND(pitch) GF_BIND(pspray)
    GF_BIND(shape) GF_BIND(rev) GF_BIND(scan) GF_BIND(width) GF_BIND(cloudJitter) GF_BIND(cloudDrift) GF_BIND(cloudSpread) GF_BIND(cloudDistribution) GF_BIND(chops) GF_BIND(autoChop) GF_BIND(autoChopMode) GF_BIND(autoChopAmount) GF_BIND(oneshot)
    GF_BIND(master) GF_BIND(vel) GF_BIND(sus) GF_BIND(rootNote) GF_BIND(keyTrack) GF_BIND(keyAmt) GF_BIND(chopKeyMode) GF_BIND(bendRange) GF_BIND(sampleBpm) GF_BIND(stretch)
    GF_BIND(noiseType) GF_BIND(noiseLvl) GF_BIND(noiseTone) GF_BIND(foleyLvl) GF_BIND(foleyPitch) GF_BIND(foleyKey) GF_BIND(foleyStart)
    GF_BIND(f1On) GF_BIND(f1Type) GF_BIND(f1Cut) GF_BIND(f1Res) GF_BIND(f2On) GF_BIND(f2Type) GF_BIND(f2Cut) GF_BIND(f2Res) GF_BIND(fRoute)
    GF_BIND(distOn) GF_BIND(distType) GF_BIND(distDrive) GF_BIND(distTone) GF_BIND(distOut) GF_BIND(distMix) GF_BIND(distGain)
    GF_BIND(crushOn) GF_BIND(crushBits) GF_BIND(crushRate) GF_BIND(crushLossy) GF_BIND(crushMix) GF_BIND(crushGain)
    GF_BIND(specOn) GF_BIND(specGate) GF_BIND(specReduce) GF_BIND(specSmear) GF_BIND(specShift) GF_BIND(specMix) GF_BIND(specGain)
    GF_BIND(phOn) GF_BIND(phDepth) GF_BIND(phCentre) GF_BIND(phFb) GF_BIND(phMix) GF_BIND(phGain)
    GF_BIND(flOn) GF_BIND(flDepth) GF_BIND(flDelay) GF_BIND(flFb) GF_BIND(flMix) GF_BIND(flGain)
    GF_BIND(dlOn) GF_BIND(dlFb) GF_BIND(dlPing) GF_BIND(dlPitch) GF_BIND(dlFormant) GF_BIND(dlMix) GF_BIND(dlGain)
    GF_BIND(rvOn) GF_BIND(rvRoom) GF_BIND(rvSize) GF_BIND(rvDamp) GF_BIND(rvMix) GF_BIND(rvGain)
    GF_BIND(compOn) GF_BIND(compMode) GF_BIND(compThreshold) GF_BIND(compRatio) GF_BIND(compAttack) GF_BIND(compMakeup) GF_BIND(compDepth) GF_BIND(compTime) GF_BIND(compGain)
    GF_BIND(eqOn) GF_BIND(eqLow) GF_BIND(eqMid) GF_BIND(eqHigh) GF_BIND(eqGain) GF_BIND(stutterOn) GF_BIND(stutterMix) GF_BIND(stutterGain) GF_BIND(stretchOn)
   #undef GF_BIND

   #define GF_BINDT(x) p.x = bindTime (#x);
    GF_BINDT(size) GF_BINDT(dens) GF_BINDT(att) GF_BINDT(dec) GF_BINDT(rel) GF_BINDT(phRate) GF_BINDT(flRate)
    GF_BINDT(dlTime) GF_BINDT(rvDecay) GF_BINDT(rvPre) GF_BINDT(compRelease) GF_BINDT(stutterTime)
   #undef GF_BINDT

    for (int k = 0; k < 12; ++k)
    {
        const juce::String prefix = "l" + juce::String (k + 1);
        p.lRate[k]  = bindTime (prefix + "Rate");
        p.lShape[k] = bind (prefix + "Shape");
        p.lAmt[k]   = bind (prefix + "Amt");
        p.lDest[k]  = bind (prefix + "Dest");
    }

    fadeTable.resize (1024);
    for (int i = 0; i < 1024; ++i)
        fadeTable[(size_t) i] = 0.5f - 0.5f * std::cos (fx::kPi * (float) i / 1023.0f);

    int s = 1;
    for (auto& v : voices) { v.nL.seed (1000 + s++); v.nR.seed (2000 + s++); }
    for (auto& l : lfo) { l.sh = rnd.nextFloat() * 2.0f - 1.0f; l.prev = l.sh; }
}

GrainForgeProcessor::~GrainForgeProcessor()
{
    loader.removeAllJobs (true, 20000);
}

bool GrainForgeProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void GrainForgeProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    for (auto& v : voices) { v.adsr.setSampleRate (sr); v.adsr.reset(); v.active = false; }

    dryBuf.setSize (2, 64);
    wetBuf.setSize (2, 64);
    tmpBuf.setSize (2, 64);
    layerBuf.setSize (2, kLayerChunk);

    juce::dsp::ProcessSpec procSpec { sr, 64, 2 };
    filt1.prepare (procSpec); filt2.prepare (procSpec); phaser.prepare (procSpec);
    filt1.reset(); filt2.reset(); phaser.reset();
    filtA = filtB = false;

    dist.prepare (sr); crush.prepare (sr); spec.prepare (sr); dynamics.prepare (sr); equalizer.prepare (sr); stutter.prepare (sr);
    flanger.prepare (sr); delay.prepare (sr); reverb.prepare (sr);

    for (auto& a : stageAmt) a = 0.0f;
    for (auto& r : gainR) r = {};
    mixRamp = {}; masterRamp = {};
    sustainDown = false; bendTarget = bendCur = 0.0f;
}

//==============================================================================
// ---- Slot-basierte Low-Level-API (4.1.0) --------------------------------------------------------------
void GrainForgeProcessor::startLayerLoad (int slot, const juce::File& file, std::function<void (bool)> onDone)
{
    if (! juce::isPositiveAndBelow (slot, LayerAudioEngine::maxRealtimeSources))
    {
        if (onDone) onDone (false);
        return;
    }
    uint32_t generation = 0;
    {
        const juce::ScopedLock l (slotLock);
        generation = slotGeneration[(size_t) slot];
    }
    ++pendingLoads;
    loader.addJob ([this, slot, file, generation, onDone]
    {
        auto decoded = readSampleFile (file);
        bool ok = false;
        if (decoded != nullptr)
        {
            // Wurde der Slot inzwischen freigegeben/neu vergeben, wird das veraltete Ergebnis verworfen.
            const juce::ScopedLock l (slotLock);
            if (slotGeneration[(size_t) slot] == generation)
                ok = layerAudio.publishSample (slot, std::move (decoded));
        }
        --pendingLoads;
        if (onDone) juce::MessageManager::callAsync ([onDone, ok] { onDone (ok); });
    });
}

void GrainForgeProcessor::loadLayerFileAsync (int layerSlot, const juce::File& file, std::function<void (bool)> onDone)
{
    startLayerLoad (layerSlot, file, std::move (onDone));
}

void GrainForgeProcessor::triggerLayer (int layerSlot, float gain, float pan, float pitchSemitones)
{
    layerAudio.trigger (layerSlot, gain, pan, pitchSemitones);
}

void GrainForgeProcessor::stopLayer (int layerSlot)
{
    layerAudio.stop (layerSlot);
}

// ---- UUID-basierte Layer-API ----------------------------------------------------------------------------
void GrainForgeProcessor::releaseSlotLocked (int slot)
{
    if (! juce::isPositiveAndBelow (slot, LayerAudioEngine::maxRealtimeSources)) return;
    ++slotGeneration[(size_t) slot];   // laufende Loader-Jobs fuer diesen Slot werden ungueltig
    layerAudio.clearSlot (slot);
}

void GrainForgeProcessor::resetAllLayerAudio()
{
    const juce::ScopedLock l (slotLock);
    for (int slot = 0; slot < LayerAudioEngine::maxRealtimeSources; ++slot)
        releaseSlotLocked (slot);
}

void GrainForgeProcessor::pushLayerParams()
{
    const juce::ScopedLock l (layerLock);
    const auto layers = layerManager.descriptions();
    bool anySolo = false;
    for (const auto& d : layers)
        if (d.enabled && d.solo) anySolo = true;
    for (const auto& d : layers)
    {
        if (d.audioSlot < 0) continue;
        const bool audible = d.enabled && ! d.muted && (! anySolo || d.solo);
        LayerAudioEngine::LiveParams lp;
        lp.gain = d.gain; lp.pan = d.pan; lp.pitch = d.pitchSemitones; lp.loop = d.loop; lp.audible = audible;
        lp.attackMs = d.attackMs; lp.decayMs = d.decayMs; lp.sustain = d.sustain; lp.releaseMs = d.releaseMs;
        lp.midiNote = d.midiNote;
        layerAudio.setLive (d.audioSlot, lp);
    }
}

juce::Uuid GrainForgeProcessor::addLayer (gf::LayerCategory category, const juce::String& name)
{
    juce::Uuid id;
    {
        const juce::ScopedLock l (layerLock);
        id = layerManager.add (category, name);
        layerManager.ensureAudioSlot (id);
    }
    pushLayerParams();
    return id;
}

bool GrainForgeProcessor::removeLayer (const juce::Uuid& id)
{
    {
        const juce::ScopedLock l (layerLock);
        const int slot = layerManager.releaseAudioSlot (id);
        if (! layerManager.remove (id)) return false;
        const juce::ScopedLock sl (slotLock);
        releaseSlotLocked (slot);
    }
    pushLayerParams();   // Solo-Zustand kann sich durch das Entfernen aendern
    return true;
}

juce::Uuid GrainForgeProcessor::duplicateLayer (const juce::Uuid& id)
{
    juce::Uuid newId;
    juce::File file;
    int slot = -1;
    {
        const juce::ScopedLock l (layerLock);
        gf::LayerDescription source;
        if (! layerManager.find (id, source)) return juce::Uuid::null();
        newId = layerManager.duplicate (id);
        if (layerManager.indexOf (newId) < 0) return juce::Uuid::null();
        slot = layerManager.ensureAudioSlot (newId);
        if (source.sourcePath.isNotEmpty()) file = juce::File (source.sourcePath);
    }
    pushLayerParams();
    if (slot >= 0 && file.existsAsFile()) startLayerLoad (slot, file, {});
    return newId;
}

bool GrainForgeProcessor::restoreLayer (const gf::LayerDescription& description, int index)
{
    juce::File file;
    int slot = -1;
    {
        const juce::ScopedLock l (layerLock);
        auto d = description;
        d.audioSlot = -1;   // der Slot wird neu vergeben (der alte kann inzwischen belegt sein)
        if (! layerManager.insert (d, index)) return false;
        slot = layerManager.ensureAudioSlot (d.id);   // -1 (alle 64 belegt) ist erlaubt: Layer bleibt im Modell
        if (d.sourcePath.isNotEmpty()) file = juce::File (d.sourcePath);
    }
    pushLayerParams();
    if (slot >= 0 && file.existsAsFile()) startLayerLoad (slot, file, {});
    return true;
}

int GrainForgeProcessor::getLayerIndex (const juce::Uuid& id) const
{
    const juce::ScopedLock l (layerLock);
    return layerManager.indexOf (id);
}

bool GrainForgeProcessor::updateLayer (const gf::LayerDescription& description)
{
    {
        const juce::ScopedLock l (layerLock);
        gf::LayerDescription current;
        if (! layerManager.find (description.id, current)) return false;
        auto merged = description;
        merged.audioSlot = current.audioSlot;   // der Slot gehoert dem Modell, nie der Oberflaeche
        if (! layerManager.update (merged)) return false;
    }
    pushLayerParams();
    return true;
}

bool GrainForgeProcessor::modifyLayer (const juce::Uuid& id, const std::function<void (gf::LayerDescription&)>& change)
{
    {
        const juce::ScopedLock l (layerLock);
        gf::LayerDescription d;
        if (! layerManager.find (id, d)) return false;
        const int slot = d.audioSlot;
        change (d);
        d.id = id;
        d.audioSlot = slot;
        if (! layerManager.update (d)) return false;
    }
    pushLayerParams();
    return true;
}

bool GrainForgeProcessor::moveLayer (const juce::Uuid& id, int newIndex)
{
    const juce::ScopedLock l (layerLock);
    return layerManager.move (id, newIndex);
}

std::vector<gf::LayerDescription> GrainForgeProcessor::getLayers() const
{
    const juce::ScopedLock l (layerLock);
    return layerManager.descriptions();
}

bool GrainForgeProcessor::getLayer (const juce::Uuid& id, gf::LayerDescription& out) const
{
    const juce::ScopedLock l (layerLock);
    return layerManager.find (id, out);
}

int GrainForgeProcessor::ensureLayerAudioSlot (const juce::Uuid& id)
{
    int slot;
    {
        const juce::ScopedLock l (layerLock);
        slot = layerManager.ensureAudioSlot (id);
    }
    if (slot >= 0) pushLayerParams();
    return slot;
}

int GrainForgeProcessor::getLayerAudioSlot (const juce::Uuid& id) const
{
    const juce::ScopedLock l (layerLock);
    return layerManager.audioSlotFor (id);
}

void GrainForgeProcessor::loadLayerFileAsync (const juce::Uuid& id, const juce::File& file, std::function<void (bool)> onDone)
{
    const int slot = ensureLayerAudioSlot (id);
    if (slot < 0) { if (onDone) onDone (false); return; }

    startLayerLoad (slot, file, [this, id, file, onDone] (bool ok)
    {
        if (ok)
        {
            // Pfad erst nach erfolgreichem Dekodieren speichern (Message-Thread, siehe callAsync).
            const juce::ScopedLock l (layerLock);
            gf::LayerDescription d;
            if (layerManager.find (id, d))
            {
                d.sourcePath = file.getFullPathName();
                layerManager.update (d);
            }
        }
        if (onDone) onDone (ok);
    });
}

void GrainForgeProcessor::triggerLayer (const juce::Uuid& id)
{
    gf::LayerDescription d;
    if (! getLayer (id, d) || d.audioSlot < 0) return;
    pushLayerParams();
    layerAudio.trigger (d.audioSlot, d.gain, d.pan, d.pitchSemitones);
}

void GrainForgeProcessor::stopLayer (const juce::Uuid& id)
{
    const int slot = getLayerAudioSlot (id);
    if (slot >= 0) layerAudio.stop (slot);
}

void GrainForgeProcessor::setLayerLooping (const juce::Uuid& id, bool shouldLoop)
{
    {
        const juce::ScopedLock l (layerLock);
        gf::LayerDescription d;
        if (! layerManager.find (id, d)) return;
        d.loop = shouldLoop;
        layerManager.update (d);
    }
    pushLayerParams();
}

bool GrainForgeProcessor::isLayerPlaying (const juce::Uuid& id) const
{
    return layerAudio.isPlaying (getLayerAudioSlot (id));
}

std::shared_ptr<const SampleData> GrainForgeProcessor::getLayerSample (const juce::Uuid& id) const
{
    return layerAudio.sampleFor (getLayerAudioSlot (id));
}

float GrainForgeProcessor::getLayerPlayPosition (const juce::Uuid& id) const
{
    return layerAudio.positionNormalised (getLayerAudioSlot (id));
}

void GrainForgeProcessor::restoreLayerAudio()
{
    // Nach Preset-/Projekt-Restore: Slots fehlender Zuordnungen vergeben, Samples neu laden.
    std::vector<std::pair<int, juce::File>> toLoad;
    {
        const juce::ScopedLock l (layerLock);
        for (const auto& d : layerManager.descriptions())
        {
            const int slot = layerManager.ensureAudioSlot (d.id);
            if (slot >= 0 && d.sourcePath.isNotEmpty())
            {
                const juce::File f (d.sourcePath);
                if (f.existsAsFile()) toLoad.emplace_back (slot, f);
            }
        }
    }
    pushLayerParams();
    for (auto& entry : toLoad) startLayerLoad (entry.first, entry.second, {});
}

//==============================================================================
std::shared_ptr<SampleData> GrainForgeProcessor::readSampleFile (const juce::File& f)
{
    // Laeuft im Loader-Thread. Ausnahmen (z. B. zu wenig Speicher bei sehr grossen Dateien) duerfen
    // niemals bis in den Host durchschlagen.
    try
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels == 0) return nullptr;

        const auto maxLen = (juce::int64) (reader->sampleRate * 120.0);   // max. 2 Minuten
        const int n = (int) juce::jmin (reader->lengthInSamples, maxLen);
        if (n < 64) return nullptr;

        auto d = std::make_shared<SampleData>();
        d->buf.setSize (2, n);
        if (! reader->read (&d->buf, 0, n, 0, true, true)) return nullptr;
        if (reader->numChannels == 1) d->buf.copyFrom (1, 0, d->buf, 0, 0, n);
        d->sr = reader->sampleRate;
        d->name = f.getFileName();

        // Transienten-Kandidaten: Analyse beim Laden, nie im Audio-Thread.
        // Ein Einsatz liegt vor, wenn die Spitze eines 10-ms-Fensters deutlich ueber dem Mittel der
        // vorangehenden ~40 ms liegt (vorher wurde nur mit einem einzelnen Sample verglichen,
        // dadurch entstand bei lauten/gehaltenen Signalen alle 60 ms ein falscher Marker).
        const int hop = juce::jmax (64, (int) (d->sr * 0.010));
        const int numWin = n / hop;
        const float* chL = d->buf.getReadPointer (0);
        const float* chR = d->buf.getReadPointer (1);
        std::vector<float> env ((size_t) juce::jmax (1, numWin), 0.0f);
        float peak = 0.0f;
        for (int w = 0; w < numWin; ++w)
        {
            float e = 0.0f;
            for (int j = w * hop; j < (w + 1) * hop; ++j)
                e = juce::jmax (e, juce::jmax (std::abs (chL[j]), std::abs (chR[j])));
            env[(size_t) w] = e;
            peak = juce::jmax (peak, e);
        }
        const float threshold = juce::jmax (0.025f, peak * 0.12f);
        const int minGap = juce::jmax (1, (int) (d->sr * 0.060));
        int lastTransient = -minGap * 2;
        for (int w = 1; w < numWin; ++w)
        {
            float ref = 0.0f;
            int cnt = 0;
            for (int k = juce::jmax (0, w - 4); k < w; ++k) { ref += env[(size_t) k]; ++cnt; }
            ref /= (float) juce::jmax (1, cnt);
            const int i = w * hop;
            if (env[(size_t) w] >= threshold && env[(size_t) w] > ref * 1.6f && i - lastTransient >= minGap)
            {
                d->transientPositions.push_back (i);
                lastTransient = i;
            }
        }
        if (d->transientPositions.empty() || d->transientPositions.front() != 0)
            d->transientPositions.insert (d->transientPositions.begin(), 0);
        return d;
    }
    catch (...)
    {
        return nullptr;
    }
}

void GrainForgeProcessor::loadFileAsync (const juce::File& f, bool foley, std::function<void (bool)> onDone)
{
    ++pendingLoads;
    loader.addJob ([this, f, foley, onDone]
    {
        auto d = readSampleFile (f);
        const bool ok = d != nullptr;
        if (ok)
        {
            if (foley) foleySlot.set (d); else sampleSlot.set (d);
            const juce::ScopedLock l (pathLock);
            (foley ? foleyPath : samplePath) = f.getFullPathName();
        }
        --pendingLoads;
        if (onDone) juce::MessageManager::callAsync ([onDone, ok] { onDone (ok); });
    });
}

//==============================================================================
void GrainForgeProcessor::migrateState (juce::ValueTree& state)
{
    const int ver = (int) state.getProperty ("gfStateVersion", 1);
    if (ver >= kStateVersion) return;
    // Die Umrechnung Sekunden -> Millisekunden und das Verschieben der Sync-Auswahl
    // gehoeren ausschliesslich zur Migration auf Version 3. Version-3-Presets
    // enthalten diese Werte bereits in Millisekunden bzw. mit dem neuen Enum.
    if (ver < 3)
    {
        for (auto child : state)
        {
            if (! child.hasType ("PARAM")) continue;
            const auto id = child.getProperty ("id").toString();
            const double v = (double) child.getProperty ("value");
            if (id == "att" || id == "dec" || id == "rel")
                child.setProperty ("value", v * 1000.0, nullptr);
            else if (id == "dlMode" || id == "stutterMode")
                child.setProperty ("value", v + 1.0, nullptr);
        }
    }
    state.setProperty ("gfStateVersion", kStateVersion, nullptr);
}

void GrainForgeProcessor::applyState (juce::ValueTree state)
{
    migrateState (state);
    layerMasterGain.store (juce::jlimit (0.0f, 1.5f, (float) (double) state.getProperty ("layerMasterGain", 1.0)));
    apvts.replaceState (state);
    resetAllLayerAudio();   // alte Layer-Samples/Slots verwerfen, bevor das neue Modell aktiv wird
    {
        const juce::ScopedLock l (layerLock);
        layerManager.restore (state.getChildWithName ("LAYERS"));
    }
    restoreLayerAudio();

    auto restore = [this] (const juce::String& path, bool foley)
    {
        if (path.isEmpty()) return;
        auto& slot = foley ? foleySlot : sampleSlot;
        const juce::File file (path);
        if (file.existsAsFile())
        {
            // Nicht neu laden, wenn genau diese Datei schon aktiv ist (z. B. Undo/Redo im Host)
            if (path != (foley ? getFoleyPath() : getSamplePath()) || slot.get() == nullptr)
                loadFileAsync (file, foley);
        }
        else
        {
            // Datei fehlt (verschoben, externes Laufwerk getrennt): Pfad trotzdem merken, damit er beim
            // naechsten Speichern des Projekts nicht verloren geht. Das alte Sample wird entfernt.
            slot.set ({});
            const juce::ScopedLock l (pathLock);
            (foley ? foleyPath : samplePath) = path;
        }
    };
    restore (state.getProperty ("samplePath").toString(), false);
    restore (state.getProperty ("foleyPath").toString(), true);
}

bool GrainForgeProcessor::savePreset (const juce::File& file)
{
    auto state = apvts.copyState();
    state.setProperty ("samplePath", getSamplePath(), nullptr);
    state.setProperty ("foleyPath", getFoleyPath(), nullptr);
    state.setProperty ("gfStateVersion", kStateVersion, nullptr);
    state.setProperty ("layerMasterGain", (double) layerMasterGain.load(), nullptr);
    {
        const juce::ScopedLock l (layerLock);
        state.addChild (layerManager.state().createCopy(), -1, nullptr);
    }
    if (auto xml = state.createXml()) return xml->writeTo (file);
    return false;
}

bool GrainForgeProcessor::loadPreset (const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml (juce::XmlDocument::parse (file));
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return false;
    applyState (juce::ValueTree::fromXml (*xml));
    return true;
}

void GrainForgeProcessor::loadInitialPreset()
{
    // Reset each host-automatable parameter to the default declared in Params.h.
    // This is a true factory/init state and does not depend on a preset file on disk.
    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
        {
            ranged->beginChangeGesture();
            ranged->setValueNotifyingHost (ranged->getDefaultValue());
            ranged->endChangeGesture();
        }

    // The initial preset starts with empty sample slots and no layers.
    layerMasterGain.store (1.0f);
    resetAllLayerAudio();
    {
        const juce::ScopedLock l (layerLock);
        layerManager.restore ({});
    }
    sampleSlot.set ({});
    foleySlot.set ({});
    {
        const juce::ScopedLock lock (pathLock);
        samplePath.clear();
        foleyPath.clear();
    }
}

void GrainForgeProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("samplePath", getSamplePath(), nullptr);
    state.setProperty ("foleyPath", getFoleyPath(), nullptr);
    state.setProperty ("gfStateVersion", kStateVersion, nullptr);
    state.setProperty ("layerMasterGain", (double) layerMasterGain.load(), nullptr);
    {
        const juce::ScopedLock l (layerLock);
        state.addChild (layerManager.state().createCopy(), -1, nullptr);
    }
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void GrainForgeProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            applyState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* GrainForgeProcessor::createEditor() { return new GrainForgeEditor (*this); }

//==============================================================================
// Slices (Chop-Modus). Wird vom Audio-Thread (noteOn) und von der Anzeige benutzt - ohne Allokation.
GrainForgeProcessor::SliceCfg GrainForgeProcessor::currentSliceCfg() const
{
    return { p.chops.i(), p.autoChop.b(), p.autoChopMode.i(), p.autoChopAmount.i(), (double) p.sampleBpm() };
}

int GrainForgeProcessor::sliceCount (const SampleData& s, const SliceCfg& c)
{
    if (c.autoChop)
    {
        if (c.mode == 3)
        {
            const int stride = c.amount == 0 ? 3 : (c.amount == 2 ? 1 : 2);
            return juce::jmax (1, ((int) s.transientPositions.size() + stride - 1) / stride);
        }
        const double beatSeconds = 60.0 / juce::jmax (30.0, c.bpm);
        const double factor = c.mode == 1 ? 1.5 : (c.mode == 2 ? (2.0 / 3.0) : 1.0);
        const double duration = (double) s.buf.getNumSamples() / s.sr;
        const double amount = c.amount == 0 ? 0.5 : (c.amount == 2 ? 2.0 : 1.0);
        return juce::jlimit (2, 64, (int) std::round (duration / (beatSeconds * factor) * amount));
    }
    return juce::jmax (2, c.chops);
}

void GrainForgeProcessor::sliceRange (const SampleData& s, const SliceCfg& c, int index, double& start, double& end)
{
    const double len = (double) s.buf.getNumSamples();
    const int n = sliceCount (s, c);
    index = juce::jlimit (0, n - 1, index);
    if (c.autoChop && c.mode == 3 && ! s.transientPositions.empty())
    {
        const int stride = c.amount == 0 ? 3 : (c.amount == 2 ? 1 : 2);
        const size_t k = (size_t) index * (size_t) stride, nextK = (size_t) (index + 1) * (size_t) stride;
        start = (double) s.transientPositions[juce::jmin (k, s.transientPositions.size() - 1)];
        end = nextK < s.transientPositions.size() ? (double) s.transientPositions[nextK] : len;
    }
    else
    {
        start = len * (double) index / (double) n;
        end = len * (double) (index + 1) / (double) n;
    }
}

void GrainForgeProcessor::getSliceBoundaries (std::vector<float>& out) const
{
    out.clear();
    auto d = sampleSlot.get();
    if (d == nullptr) return;
    const auto cfg = currentSliceCfg();
    const int n = sliceCount (*d, cfg);
    const double len = (double) d->buf.getNumSamples();
    for (int i = 0; i < n; ++i)
    {
        double a, b;
        sliceRange (*d, cfg, i, a, b);
        out.push_back ((float) (a / len));
    }
}

//==============================================================================
void GrainForgeProcessor::killAllVoices() { for (auto& v : voices) { v.active = false; v.stolen = false; v.sustained = false; } }

void GrainForgeProcessor::releaseVoice (Voice& v)
{
    v.adsr.setParameters ({ juce::jmax (0.001f, p.att (bpm) * 0.001f), juce::jmax (0.001f, p.dec (bpm) * 0.001f),
                            p.sus(), juce::jmax (0.002f, p.rel (bpm) * 0.001f) });
    v.adsr.noteOff();
    v.releasing = true;
    v.sustained = false;
}

void GrainForgeProcessor::releaseAllVoices()
{
    for (auto& v : voices) if (v.active && ! v.releasing) releaseVoice (v);
}

void GrainForgeProcessor::handleMidi (const juce::MidiMessage& m)
{
    // Layer-MIDI-Trigger (zusaetzlich zur bestehenden Granular-/Chop-Engine)
    if (m.isNoteOn())       layerAudio.midiNote (m.getNoteNumber(), true);
    else if (m.isNoteOff()) layerAudio.midiNote (m.getNoteNumber(), false);
    if (m.isNoteOn())                  noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())            noteOff (m.getNoteNumber());
    else if (m.isPitchWheel())         bendTarget = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isSustainPedalOn())     sustainDown = true;
    else if (m.isSustainPedalOff())
    {
        sustainDown = false;
        for (auto& v : voices) if (v.active && v.sustained && ! v.releasing) releaseVoice (v);
    }
    else if (m.isAllSoundOff())        killAllVoices();
    else if (m.isAllNotesOff())        { sustainDown = false; releaseAllVoices(); }
}

void GrainForgeProcessor::noteOn (int note, float vel)
{
    // Ohne Haupt-Sample spielen Noise/Foley trotzdem (Texture-Tab)
    const SampleData* s = curSample.get();
    const double len = s != nullptr ? (double) s->buf.getNumSamples() : 0.0;

    // Polyphonie: bei Ueberlauf die aelteste Stimme kurz ausblenden statt hart abzuschneiden (kein Klick)
    int playing = 0;
    Voice* oldest = nullptr;
    for (auto& x : voices)
        if (x.active && ! x.stolen) { ++playing; if (oldest == nullptr || x.age < oldest->age) oldest = &x; }
    if (playing >= kVoices && oldest != nullptr)
    {
        oldest->stolen = true;
        oldest->releasing = true;
        oldest->adsr.setParameters ({ 0.001f, 0.01f, 1.0f, 0.008f });
        oldest->adsr.noteOff();
    }

    Voice* v = nullptr;
    for (auto& x : voices) if (! x.active) { v = &x; break; }
    if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if (x.age < v->age) v = &x; }   // Notfall: hart uebernehmen

    v->active = true; v->releasing = false; v->stolen = false; v->sustained = false;
    v->note = note; v->vel = vel; v->age = ++voiceCounter;
    for (auto& g : v->grains) g.on = false;

    // ---- Key Tracking ----
    // Off: jede Taste klingt in der Originaltonhoehe.  On: chromatisch ab der Root Note, skaliert mit "Key Track Amount".
    // Chop + "Original pitch": die Taste waehlt nur den Slice, die Tonhoehe bleibt.
    const int root = p.rootNote.i();
    const double offset = (double) (note - root);
    const double amount = (double) p.keyAmt();
    v->chop = p.mode.i() == 1 && s != nullptr;
    double semis = p.keyTrack.b() ? offset * amount : 0.0;
    if (v->chop && p.chopKeyMode.i() == 0) semis = 0.0;
    v->noteRatio = std::pow (2.0, semis / 12.0);
    v->foleyRatio = p.foleyKey.b() ? std::pow (2.0, offset * amount / 12.0) : 1.0;

    if (v->chop)
    {
        const auto cfg = currentSliceCfg();
        const int n = sliceCount (*s, cfg);
        const int idx = ((note - root) % n + n) % n;
        sliceRange (*s, cfg, idx, v->regStart, v->regEnd);
        v->dryPos = v->regStart;
    }
    else
    {
        v->regStart = 0.0; v->regEnd = len;
        v->dryPos = (double) p.pos() * len;
    }
    v->dryInc = v->noteRatio * (s != nullptr ? s->sr / sr : 1.0);
    v->scan = 0.0; v->spawnTimer = 0.0;
    v->foleyPos = curFoley != nullptr ? (double) p.foleyStart() * curFoley->buf.getNumSamples() : 0.0;

    v->adsr.reset();
    v->adsr.setParameters ({ juce::jmax (0.001f, p.att (bpm) * 0.001f), juce::jmax (0.001f, p.dec (bpm) * 0.001f),
                             p.sus(), juce::jmax (0.002f, p.rel (bpm) * 0.001f) });
    v->adsr.noteOn();
}

void GrainForgeProcessor::noteOff (int note)
{
    if (p.oneshot.b() && curSample != nullptr) return;   // One-Shot: spielt bis zum Ende
    for (auto& v : voices)
        if (v.active && ! v.releasing && v.note == note)
        {
            if (sustainDown) v.sustained = true;
            else             releaseVoice (v);
        }
}

//==============================================================================
void GrainForgeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    if (buffer.getNumChannels() < 2) { midi.clear(); return; }

    sampleSlot.tryGet (curSample);
    foleySlot.tryGet (curFoley);
    if (curSample.get() != lastSample) { killAllVoices(); lastSample = curSample.get(); }

    double blockPpq = 0.0;
    bool havePpq = false;
    hostPlaying = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) { bpm = juce::jlimit (30.0, 300.0, *b); uiBpm.store (bpm); }
            hostPlaying = pos->getIsPlaying();
            if (auto q = pos->getPpqPosition()) { blockPpq = *q; havePpq = true; }
        }

    const int n = buffer.getNumSamples();
    const double ppqPerSample = bpm / (60.0 * sr);
    int pos = 0;
    auto it = midi.begin();
    while (pos < n)
    {
        while (it != midi.end() && (*it).samplePosition <= pos) { handleMidi ((*it).getMessage()); ++it; }
        int next = juce::jmin (n, pos + kChunk);
        if (it != midi.end()) next = juce::jmin (next, (*it).samplePosition);
        if (next <= pos) next = pos + 1;
        renderChunk (buffer, pos, next - pos, havePpq ? blockPpq + (double) pos * ppqPerSample : -1.0);
        pos = next;
    }
    // Separate Layer playback is summed after the legacy granular voice engine.
    // Layer werden in einen Vorab-Puffer gerendert (blockweise, keine Allokation), mit Master-Gain
    // und Soft-Limiter versehen und danach addiert - so uebersteuern viele laute Layer nicht.
    {
        const float master = layerMasterGain.load (std::memory_order_relaxed);
        for (int start = 0; start < n; start += kLayerChunk)
        {
            const int len = juce::jmin (kLayerChunk, n - start);
            layerBuf.clear (0, len);
            juce::AudioBuffer<float> view (layerBuf.getArrayOfWritePointers(), 2, len);
            layerAudio.render (view, sr);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* src = layerBuf.getReadPointer (ch);
                float* dst = buffer.getWritePointer (ch) + start;
                for (int i = 0; i < len; ++i) dst[i] += softLimit (src[i] * master);
            }
        }
    }
    midi.clear();
}

void GrainForgeProcessor::renderChunk (juce::AudioBuffer<float>& out, int start, int len, double chunkPpq)
{
    const float fs = (float) sr;
    const bool hostSync = hostPlaying && chunkPpq >= 0.0;

    // ---------- LFOs ----------
    float mods[NumDests] {};
    for (int k = 0; k < 12; ++k)
    {
        auto& l = lfo[k];
        const int syncMode = p.lRate[k].sync.i();
        bool newCycle = false;
        if (syncMode > 0 && hostSync)
        {
            // an den Host-Takt gekoppelt: Phase direkt aus der Songposition
            const double cyc = divisionBeats (p.lRate[k].div.i(), syncMode);
            const double x = chunkPpq / cyc;
            const float ph = (float) (x - std::floor (x));
            newCycle = ph < l.phase;
            l.phase = ph;
        }
        else
        {
            l.phase += p.lRate[k] (bpm) * (float) len / fs;
            if (l.phase >= 1.0f) { l.phase -= std::floor (l.phase); newCycle = true; }
        }
        if (newCycle) { l.prev = l.sh; l.sh = rnd.nextFloat() * 2.0f - 1.0f; }

        const int d = p.lDest[k].i();
        if (d > 0 && d < NumDests)
            mods[d] += lfoValue (p.lShape[k].i(), l.phase, l.sh, l.prev) * p.lAmt[k]();
    }

    // ---------- Parameter dieses Chunks ----------
    const float posV    = p.pos.mod (mods[DestPosition]);
    const float sizeMs  = juce::jlimit (1.0f, 4000.0f, p.size.mod (bpm, mods[DestSize]));
    const float densV   = juce::jlimit (0.25f, 400.0f, p.dens.mod (bpm, mods[DestDensity]));
    const float pitchV  = p.pitch.mod (mods[DestPitch]);
    const float sprayV  = p.spray.mod (mods[DestSpray]);
    const float pSpray  = p.pspray.mod (mods[DestPitchSpray]);
    const float widthV  = p.width.mod (mods[DestWidth]);
    const float jitterV = p.cloudJitter();
    const float driftV = p.cloudDrift();
    const float spreadV = p.cloudSpread();
    const int scatterMode = p.cloudDistribution.i();
    const float revProb = p.rev.mod (mods[DestReverse]) / 100.0f;
    const float shapeV  = p.shape.mod (mods[DestWindow]);
    const float scanV   = p.scan.mod (mods[DestScan]);
    const float fadeFrac = juce::jmax (0.02f, 0.5f * shapeV);
    const float scanRate = scanV * 0.5f / fs * (p.stretchOn.b() ? p.stretch() * (float) (bpm / juce::jmax (30.0, (double) p.sampleBpm())) : 1.0f);
    const float velSens = p.vel();
    const bool  oneShot = p.oneshot.b() && curSample != nullptr;

    const int   lenS      = juce::jmax (16, (int) (sizeMs * 0.001f * fs));
    const double interval = (double) fs / (double) densV;
    const float overlap   = juce::jmin ((float) kMaxGrains, densV * (float) lenS / fs);   // mehr als kMaxGrains koennen nie gleichzeitig laufen
    const float gNorm     = 1.0f / std::sqrt (juce::jmax (1.0f, overlap));

    const int   nType   = p.noiseType.i();
    const float nLvl    = p.noiseLvl.mod (mods[DestNoiseLevel]);
    const float nCoef   = 1.0f - std::exp (-2.0f * fx::kPi * juce::jmin (p.noiseTone(), fs * 0.45f) / fs);
    const float fLvl    = p.foleyLvl.mod (mods[DestFoleyLevel]);
    const bool  fKey    = p.foleyKey.b();
    const double foleyBase = curFoley != nullptr ? std::pow (2.0, p.foleyPitch() / 12.0) * curFoley->sr / sr : 1.0;
    const int   foleyN  = curFoley != nullptr ? curFoley->buf.getNumSamples() : 0;

    // Huellkurven-Zeiten live nachfuehren (nicht waehrend der Release-Phase: JUCE-ADSR berechnet dort die Rate neu)
    const juce::ADSR::Parameters envParams { juce::jmax (0.001f, p.att (bpm) * 0.001f), juce::jmax (0.001f, p.dec (bpm) * 0.001f),
                                             p.sus(), juce::jmax (0.002f, p.rel (bpm) * 0.001f) };

    // ---------- Stimmen ----------
    dryBuf.clear (0, len); wetBuf.clear (0, len);
    float* dryL = dryBuf.getWritePointer (0); float* dryR = dryBuf.getWritePointer (1);
    float* wetL = wetBuf.getWritePointer (0); float* wetR = wetBuf.getWritePointer (1);

    bendCur += (bendTarget - bendCur) * 0.2f;
    const double bendRatio = std::pow (2.0, (double) bendCur * (double) p.bendRange() / 12.0);
    {
        const bool hasS = curSample != nullptr;
        const juce::AudioBuffer<float>* sbuf = hasS ? &curSample->buf : nullptr;   // wird nur gelesen, wenn hasS
        const double srRatio = hasS ? curSample->sr / sr : 1.0;

        for (auto& v : voices)
        {
            if (! v.active) continue;
            if (! v.releasing) v.adsr.setParameters (envParams);

            const float velGain = (1.0f - velSens) + velSens * v.vel;
            const double regLen = v.regEnd - v.regStart;
            const double foleyInc = foleyBase * v.foleyRatio * (fKey ? bendRatio : 1.0);

            for (int i = 0; i < len; ++i)
            {
                const float e = v.adsr.getNextSample();
                if (! v.adsr.isActive()) { v.active = false; v.stolen = false; break; }

                // --- Dry: Original-Sample, unbearbeitet ---
                float dl = 0.0f, dr = 0.0f;
                if (hasS && v.dryPos < v.regEnd - 1.0)
                {
                    readStereo (*sbuf, v.dryPos, dl, dr);
                    v.dryPos += v.dryInc * bendRatio;
                }
                else if (hasS && oneShot && ! v.releasing)
                {
                    releaseVoice (v);
                }

                // --- Grains (Wet) ---
                v.scan += (double) scanRate;
                // Subtle, smoothed per-voice drift adds organic motion without random sample jumps.
                if (driftV > 0.0001f)
                    v.scan += (double) ((rnd.nextFloat() * 2.0f - 1.0f) * driftV * 0.000015f);
                v.scan -= std::floor (v.scan);

                v.spawnTimer -= 1.0;
                if (v.spawnTimer <= 0.0)
                {
                    v.spawnTimer += interval * (1.0 + ((double) rnd.nextFloat() * 2.0 - 1.0) * (double) jitterV);
                    for (auto& g : v.grains)
                        if (! g.on)
                        {
                            double scatter = (double) rnd.nextFloat();
                            const double r2 = (double) rnd.nextFloat();
                            if (scatterMode == 1) scatter = (scatter + r2) * 0.5;       // centre-weighted
                            else if (scatterMode == 2) scatter = scatter < 0.5 ? scatter * 0.5 : 0.75 + (scatter - 0.5) * 0.5; // edge-weighted
                            double f = (double) posV + v.scan + (scatter * 2.0 - 1.0) * (double) sprayV * 0.5;
                            f -= std::floor (f);
                            const double centre = v.regStart + f * regLen;
                            const float st = pitchV + (rnd.nextFloat() * 2.0f - 1.0f) * pSpray;
                            const double inc = srRatio * v.noteRatio * bendRatio * std::pow (2.0, (double) st / 12.0);
                            const bool reverse = rnd.nextFloat() < revProb;
                            const double half = 0.5 * (double) lenS * inc;
                            g.pos = reverse ? centre + half : centre - half;
                            g.inc = reverse ? -inc : inc;
                            g.age = 0; g.len = lenS;
                            const float pan = (rnd.nextFloat() * 2.0f - 1.0f) * widthV * spreadV;
                            const float ang = (pan + 1.0f) * fx::kPi * 0.25f;
                            g.gl = std::cos (ang) * 1.4142f; g.gr = std::sin (ang) * 1.4142f;
                            g.amp = gNorm;
                            g.on = true;
                            break;
                        }
                }

                float gl = 0.0f, gr = 0.0f;
                for (auto& g : v.grains)
                {
                    if (! g.on) continue;
                    const float x = (float) g.age / (float) g.len;
                    float w = 1.0f;
                    if (x < fadeFrac)             w = fadeTable[(size_t) juce::jlimit (0, 1023, (int) (x / fadeFrac * 1023.0f))];
                    else if (x > 1.0f - fadeFrac) w = fadeTable[(size_t) juce::jlimit (0, 1023, (int) ((1.0f - x) / fadeFrac * 1023.0f))];
                    if (hasS && g.pos >= v.regStart && g.pos < v.regEnd - 1.0)
                    {
                        float sl, srr;
                        readStereo (*sbuf, g.pos, sl, srr);
                        gl += sl * w * g.amp * g.gl;
                        gr += srr * w * g.amp * g.gr;
                    }
                    g.pos += g.inc;
                    if (++g.age >= g.len) g.on = false;
                }

                // --- Texture (Noise + Foley) fliesst in den Wet-Pfad ---
                if (nType > 0 && nLvl > 0.0f)
                {
                    gl += v.nL.next (nType, fs, nCoef) * nLvl;
                    gr += v.nR.next (nType, fs, nCoef) * nLvl;
                }
                if (foleyN > 1 && fLvl > 0.0f)
                {
                    float fl, fr;
                    readStereo (curFoley->buf, v.foleyPos, fl, fr);
                    gl += fl * fLvl; gr += fr * fLvl;
                    v.foleyPos += foleyInc;
                    const double foleyLen = (double) foleyN - 1.0;
                    if (v.foleyPos >= foleyLen) v.foleyPos = std::fmod (v.foleyPos, foleyLen);
                }

                const float g = e * velGain;
                dryL[i] += dl * g; dryR[i] += dr * g;
                wetL[i] += gl * g; wetR[i] += gr * g;
            }
        }
    }

    // ---------- Effekte NUR auf dem Wet-Signal ----------
    processWet (len, mods, chunkPpq);

    // ---------- Dry/Wet + Master (pro Sample geglaettet) ----------
    mixRamp.begin (juce::jlimit (0.0f, 1.0f, p.mix.mod (mods[DestWetMix]) / 100.0f), len);
    masterRamp.begin (fx::dbToGain (p.master.mod (mods[DestMaster])), len);
    float* oL = out.getWritePointer (0, start);
    float* oR = out.getWritePointer (1, start);
    auto safe = [] (float x) { return std::isfinite (x) ? juce::jlimit (-2.0f, 2.0f, x) : 0.0f; };
    for (int i = 0; i < len; ++i)
    {
        const float m = mixRamp.next(), g = masterRamp.next();
        oL[i] = safe ((dryL[i] * (1.0f - m) + wetL[i] * m) * g);
        oR[i] = safe ((dryR[i] * (1.0f - m) + wetR[i] * m) * g);
    }
}

//==============================================================================
void GrainForgeProcessor::processWet (int len, const float* mods, double chunkPpq)
{
    float* l = wetBuf.getWritePointer (0);
    float* r = wetBuf.getWritePointer (1);
    const float fs = (float) sr;
    const bool hostSync = hostPlaying && chunkPpq >= 0.0;

    // Jeder Effekt wird beim Ein-/Ausschalten ueber ~10 ms ein- bzw. ausgeblendet (kein Knacken) und beim
    // Einschalten zurueckgesetzt (keine alten Delay-/Reverb-Reste).
    auto stage = [&] (int idx, bool on, auto&& process, auto&& reset)
    {
        float& amt = stageAmt[idx];
        if (! on && amt <= 0.0f) return;
        if (on && amt <= 0.0f) reset();
        const bool fading = amt < 1.0f || ! on;
        float dl[kChunk], dr[kChunk];
        if (fading)
        {
            std::memcpy (dl, l, sizeof (float) * (size_t) len);
            std::memcpy (dr, r, sizeof (float) * (size_t) len);
        }
        process();
        if (fading)
        {
            const float step = 1.0f / juce::jmax (1.0f, 0.010f * fs);
            for (int i = 0; i < len; ++i)
            {
                amt = on ? juce::jmin (1.0f, amt + step) : juce::jmax (0.0f, amt - step);
                l[i] = dl[i] + (l[i] - dl[i]) * amt;
                r[i] = dr[i] + (r[i] - dr[i]) * amt;
            }
        }
    };

    // ---- Filter ----
    {
        const bool a = p.f1On.b(), b = p.f2On.b();
        if (a || b) { filtA = a; filtB = b; }   // merken: beim Abschalten wird mit dieser Konfiguration ausgeblendet
        stage (0, a || b,
        [&]
        {
            const bool ua = (a || b) ? a : filtA, ub = (a || b) ? b : filtB;
            using T = juce::dsp::StateVariableTPTFilterType;
            auto setF = [&] (juce::dsp::StateVariableTPTFilter<float>& f, int type, float cut, float res)
            {
                f.setType (type == 0 ? T::lowpass : type == 1 ? T::highpass : T::bandpass);
                f.setCutoffFrequency (juce::jlimit (20.0f, fs * 0.45f, cut));
                f.setResonance (res);
            };
            if (ua) setF (filt1, p.f1Type.i(), p.f1Cut.mod (mods[DestFilterCut]), p.f1Res.mod (mods[DestFilterRes]));
            if (ub) setF (filt2, p.f2Type.i(), p.f2Cut.mod (mods[DestFilter2Cut]), p.f2Res.mod (mods[DestFilter2Res]));

            juce::dsp::AudioBlock<float> blk (wetBuf);
            auto sub = blk.getSubBlock (0, (size_t) len);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);

            if (ua && ub)
            {
                if (p.fRoute.i() == 0) { filt1.process (ctx); filt2.process (ctx); }
                else
                {
                    for (int c = 0; c < 2; ++c) tmpBuf.copyFrom (c, 0, wetBuf, c, 0, len);
                    juce::dsp::AudioBlock<float> tb (tmpBuf);
                    auto tsub = tb.getSubBlock (0, (size_t) len);
                    juce::dsp::ProcessContextReplacing<float> tctx (tsub);
                    filt1.process (ctx); filt2.process (tctx);
                    for (int i = 0; i < len; ++i) { l[i] = (l[i] + tmpBuf.getSample (0, i)) * 0.7f; r[i] = (r[i] + tmpBuf.getSample (1, i)) * 0.7f; }
                }
            }
            else if (ua) filt1.process (ctx);
            else if (ub) filt2.process (ctx);
        },
        [&] { filt1.reset(); filt2.reset(); });
    }

    // ---- Dynamics / OTT-inspired compression ----
    stage (1, p.compOn.b(),
        [&]
        {
            dynamics.process (l, r, len, p.compMode.i(), p.compThreshold(), p.compRatio(),
                              p.compAttack(), p.compRelease (bpm), p.compMakeup(), p.compDepth(), p.compTime());
            applyGainRamp (1, l, r, len, p.compGain());
        },
        [&] { dynamics.reset(); });

    // ---- Three-band tone EQ ----
    stage (2, p.eqOn.b(),
        [&]
        {
            equalizer.process (l, r, len, p.eqLow(), p.eqMid(), p.eqHigh());
            applyGainRamp (2, l, r, len, p.eqGain());
        },
        [&] { equalizer.reset(); });

    // ---- Stutter / Beat-Repeat ----
    stage (3, p.stutterOn.b(),
        [&]
        {
            const double sliceSec = (double) p.stutterTime (bpm) * 0.001;
            double hostFrac = -1.0;
            if (p.stutterTime.isSynced() && hostSync)
            {
                const double cycleBeats = divisionBeats (p.stutterTime.div.i(), p.stutterTime.sync.i()) * fx::StutterFx::kRepeats;
                const double x = chunkPpq / cycleBeats;
                hostFrac = x - std::floor (x);
            }
            stutter.process (l, r, len, (int) (sliceSec * sr), hostFrac, p.stutterMix() / 100.0f);
            applyGainRamp (3, l, r, len, p.stutterGain());
        },
        [&] { stutter.reset(); });

    // ---- Distortion ----
    stage (4, p.distOn.b(),
        [&]
        {
            dist.process (l, r, len, p.distType.i(), p.distDrive.mod (mods[DestDistDrive]), p.distTone(), p.distOut(), p.distMix() / 100.0f);
            applyGainRamp (4, l, r, len, p.distGain());
        },
        [&] { dist.reset(); });

    // ---- Bitcrusher ----
    stage (5, p.crushOn.b(),
        [&]
        {
            crush.process (l, r, len, p.crushBits(), p.crushRate(), p.crushLossy(), p.crushMix() / 100.0f);
            applyGainRamp (5, l, r, len, p.crushGain());
        },
        [&] { crush.reset(); });

    // ---- Spectral ----
    stage (6, p.specOn.b(),
        [&]
        {
            spec.process (l, r, len, p.specGate(), p.specReduce(), p.specSmear(), (int) std::round (p.specShift()), p.specMix() / 100.0f);
            applyGainRamp (6, l, r, len, p.specGain());
        },
        [&] { spec.reset(); });

    // ---- Phaser ----
    stage (7, p.phOn.b(),
        [&]
        {
            phaser.setRate (juce::jlimit (0.01f, 40.0f, p.phRate (bpm)));
            phaser.setDepth (p.phDepth.mod (mods[DestPhaserDepth]));
            phaser.setCentreFrequency (p.phCentre());
            phaser.setFeedback (p.phFb());
            phaser.setMix (p.phMix() / 100.0f);
            juce::dsp::AudioBlock<float> blk (wetBuf);
            auto sub = blk.getSubBlock (0, (size_t) len);
            phaser.process (juce::dsp::ProcessContextReplacing<float> (sub));
            applyGainRamp (7, l, r, len, p.phGain());
        },
        [&] { phaser.reset(); });

    // ---- Flanger ----
    stage (8, p.flOn.b(),
        [&]
        {
            flanger.process (l, r, len, juce::jlimit (0.01f, 40.0f, p.flRate (bpm)),
                             p.flDepth.mod (mods[DestFlangerDepth]), p.flDelay(), p.flFb(), p.flMix() / 100.0f);
            applyGainRamp (8, l, r, len, p.flGain());
        },
        [&] { flanger.reset(); });

    // ---- Delay (frei oder BPM-synchron) ----
    stage (9, p.dlOn.b(),
        [&]
        {
            fx::DelayFx::Params dp;
            dp.timeSec = p.dlTime (bpm) * 0.001f;
            dp.fb = p.dlFb.mod (mods[DestDelayFeedback]); dp.ping = p.dlPing.b();
            dp.pitch = p.dlPitch(); dp.formant = p.dlFormant();
            dp.mix = juce::jlimit (0.0f, 1.0f, p.dlMix.mod (mods[DestDelayMix]) / 100.0f);
            delay.process (l, r, len, dp);
            applyGainRamp (9, l, r, len, p.dlGain());
        },
        [&] { delay.reset(); });

    // ---- Reverb ----
    stage (10, p.rvOn.b(),
        [&]
        {
            struct Room { float bias, damp, width; };
            static const Room rooms[6] = { { -0.25f, 0.75f, 0.8f }, { -0.10f, 0.6f, 0.9f }, { 0.0f, 0.45f, 1.0f },
                                           { 0.08f, 0.30f, 1.0f }, { 0.0f, 0.15f, 1.0f }, { 0.10f, 0.7f, 0.7f } };
            const auto& rm = rooms[juce::jlimit (0, 5, p.rvRoom.i())];
            const float decay = juce::jlimit (0.2f, 40.0f, p.rvDecay (bpm));
            const float decayNorm = std::log (decay / 0.2f) / std::log (100.0f);
            const float size = p.rvSize.mod (mods[DestReverbSize]);
            fx::ReverbFx::Params rp;
            rp.roomSize = juce::jlimit (0.0f, 1.0f, 0.1f + 0.7f * decayNorm + 0.2f * size + rm.bias);
            rp.damping  = juce::jlimit (0.0f, 1.0f, 0.5f * (rm.damp + p.rvDamp()));
            rp.width    = rm.width;
            rp.preMs    = p.rvPre (bpm) + size * 30.0f;
            rp.mix      = juce::jlimit (0.0f, 1.0f, p.rvMix.mod (mods[DestReverbMix]) / 100.0f);
            reverb.process (l, r, len, rp);
            applyGainRamp (10, l, r, len, p.rvGain());
        },
        [&] { reverb.reset(); });
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GrainForgeProcessor(); }
