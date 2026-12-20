#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <vector>

namespace gf
{
    // Stable category identifiers are serialized; do not reorder or rename existing IDs.
    enum class LayerCategory : int
    {
        Instruments = 0, Synths, Foley, Noise, Sample, Swells, Glitches, FX,
        PercussionLoops, PercussionOneShots, OneShots, Loops
    };

    inline constexpr int layerCategoryCount = 12;
    // Muss mit LayerAudioEngine::maxRealtimeSources uebereinstimmen (per static_assert in PluginProcessor.h geprueft).
    inline constexpr int maxAudioSlots = 64;

    inline const std::array<const char*, layerCategoryCount> layerCategoryNames
    {{
        "Instruments", "Synths", "Foley", "Noise", "Sample", "Swells",
        "Glitches", "FX", "Percussion Loops", "Percussion One Shots",
        "One Shots", "Loops"
    }};

    inline juce::String categoryName (LayerCategory category)
    {
        const auto index = juce::jlimit (0, layerCategoryCount - 1, static_cast<int> (category));
        return layerCategoryNames[static_cast<size_t> (index)];
    }

    // Persistent/UI model only. Audio DSP instances are deliberately separate from this
    // object and must be prepared/published using an audio-thread-safe handoff.
    struct LayerDescription
    {
        juce::Uuid id { juce::Uuid() };
        LayerCategory category = LayerCategory::Sample;
        juce::String name { "New Layer" };
        juce::String sourcePath;
        bool enabled = true;
        bool muted = false;
        bool solo = false;
        float gain = 1.0f;
        float pan = 0.0f;
        float pitchSemitones = 0.0f;
        bool loop = false;
        // Layer-Huellkurve (ADSR): Zeiten in Millisekunden, Sustain 0..1
        float attackMs = 5.0f, decayMs = 100.0f, sustain = 1.0f, releaseMs = 50.0f;
        // MIDI-Trigger: -1 = aus, sonst Notennummer 0..127 (Note-On startet, Note-Off gibt bei Loop-Layern frei)
        int midiNote = -1;
        // Index in den 64 Echtzeit-Playback-Slots der LayerAudioEngine; -1 = (noch) kein Slot.
        int audioSlot = -1;

        juce::ValueTree toValueTree() const
        {
            juce::ValueTree v { "LAYER" };
            v.setProperty ("id", id.toString(), nullptr);
            v.setProperty ("category", static_cast<int> (category), nullptr);
            v.setProperty ("name", name, nullptr);
            v.setProperty ("sourcePath", sourcePath, nullptr);
            v.setProperty ("enabled", enabled, nullptr);
            v.setProperty ("muted", muted, nullptr);
            v.setProperty ("solo", solo, nullptr);
            v.setProperty ("gain", gain, nullptr);
            v.setProperty ("pan", pan, nullptr);
            v.setProperty ("pitch", pitchSemitones, nullptr);
            v.setProperty ("loop", loop, nullptr);
            v.setProperty ("attackMs", attackMs, nullptr);
            v.setProperty ("decayMs", decayMs, nullptr);
            v.setProperty ("sustain", sustain, nullptr);
            v.setProperty ("releaseMs", releaseMs, nullptr);
            v.setProperty ("midiNote", midiNote, nullptr);
            v.setProperty ("audioSlot", audioSlot, nullptr);
            return v;
        }

        static LayerDescription fromValueTree (const juce::ValueTree& v)
        {
            LayerDescription d;
            const auto parsed = juce::Uuid (v.getProperty ("id").toString());
            if (! parsed.isNull()) d.id = parsed;
            d.category = static_cast<LayerCategory> (juce::jlimit (0, layerCategoryCount - 1,
                static_cast<int> (v.getProperty ("category", 4))));
            d.name = v.getProperty ("name", "New Layer").toString();
            d.sourcePath = v.getProperty ("sourcePath").toString();
            d.enabled = static_cast<bool> (v.getProperty ("enabled", true));
            d.muted = static_cast<bool> (v.getProperty ("muted", false));
            d.solo = static_cast<bool> (v.getProperty ("solo", false));
            d.gain = juce::jlimit (0.0f, 4.0f, static_cast<float> (v.getProperty ("gain", 1.0f)));
            d.pan = juce::jlimit (-1.0f, 1.0f, static_cast<float> (v.getProperty ("pan", 0.0f)));
            d.pitchSemitones = juce::jlimit (-48.0f, 48.0f, static_cast<float> (v.getProperty ("pitch", 0.0f)));
            d.loop = static_cast<bool> (v.getProperty ("loop", false));
            // Neue Felder in 4.3.0: aeltere Presets liefern die Standardwerte
            d.attackMs  = juce::jlimit (0.0f, 5000.0f,  static_cast<float> (v.getProperty ("attackMs", 5.0f)));
            d.decayMs   = juce::jlimit (0.0f, 5000.0f,  static_cast<float> (v.getProperty ("decayMs", 100.0f)));
            d.sustain   = juce::jlimit (0.0f, 1.0f,     static_cast<float> (v.getProperty ("sustain", 1.0f)));
            d.releaseMs = juce::jlimit (0.0f, 10000.0f, static_cast<float> (v.getProperty ("releaseMs", 50.0f)));
            d.midiNote  = juce::jlimit (-1, 127, static_cast<int> (v.getProperty ("midiNote", -1)));
            // Aeltere Presets (4.0/4.1.0) kennen kein audioSlot -> Default -1, Vergabe erfolgt spaeter ueber ensureAudioSlot().
            const int slot = static_cast<int> (v.getProperty ("audioSlot", -1));
            d.audioSlot = juce::isPositiveAndBelow (slot, maxAudioSlots) ? slot : -1;
            return d;
        }
    };

    class LayerManager
    {
    public:
        juce::Uuid add (LayerCategory category, juce::String name = {})
        {
            LayerDescription layer;
            layer.category = category;
            if (name.isNotEmpty()) layer.name = std::move (name);
            const auto id = layer.id;
            layers.addChild (layer.toValueTree(), -1, nullptr);
            return id;
        }

        bool remove (const juce::Uuid& id)
        {
            for (int i = 0; i < layers.getNumChildren(); ++i)
                if (juce::Uuid (layers.getChild (i).getProperty ("id").toString()) == id)
                { layers.removeChild (i, nullptr); return true; }
            return false;
        }

        juce::Uuid duplicate (const juce::Uuid& id)
        {
            for (int i = 0; i < layers.getNumChildren(); ++i)
            {
                auto source = layers.getChild (i);
                if (juce::Uuid (source.getProperty ("id").toString()) == id)
                {
                    auto copy = LayerDescription::fromValueTree (source);
                    copy.id = juce::Uuid();
                    copy.audioSlot = -1;   // jedes Duplikat bekommt seinen eigenen Slot (ensureAudioSlot)
                    copy.name += " Copy";
                    const auto newId = copy.id;
                    layers.addChild (copy.toValueTree(), i + 1, nullptr);
                    return newId;
                }
            }
            return juce::Uuid::null();
        }

        // Fuegt einen vollstaendigen Layer (z. B. beim Rueckgaengigmachen eines Loeschens) an der Position index ein.
        // Schlaegt fehl, wenn die UUID schon existiert. Ein belegter Slot wird verworfen und spaeter neu vergeben.
        bool insert (const LayerDescription& description, int index)
        {
            if (description.id.isNull() || contains (description.id)) return false;
            auto copy = description;
            if (copy.audioSlot >= 0 && isSlotUsed (copy.audioSlot)) copy.audioSlot = -1;
            layers.addChild (copy.toValueTree(), juce::jlimit (0, layers.getNumChildren(), index), nullptr);
            return true;
        }

        bool contains (const juce::Uuid& id) const { return indexOf (id) >= 0; }

        int indexOf (const juce::Uuid& id) const
        {
            for (int i = 0; i < layers.getNumChildren(); ++i)
                if (juce::Uuid (layers.getChild (i).getProperty ("id").toString()) == id)
                    return i;
            return -1;
        }

        bool update (const LayerDescription& description)
        {
            const int index = indexOf (description.id);
            if (index < 0) return false;
            layers.removeChild (index, nullptr);
            layers.addChild (description.toValueTree(), index, nullptr);
            return true;
        }

        bool move (const juce::Uuid& id, int newIndex)
        {
            const int oldIndex = indexOf (id);
            if (oldIndex < 0 || layers.getNumChildren() < 2) return false;
            auto item = layers.getChild (oldIndex);
            layers.removeChild (oldIndex, nullptr);
            layers.addChild (item, juce::jlimit (0, layers.getNumChildren(), newIndex), nullptr);
            return true;
        }

        int count (LayerCategory category) const
        {
            int result = 0;
            for (int i = 0; i < layers.getNumChildren(); ++i)
                if ((int) layers.getChild (i).getProperty ("category", 4) == (int) category)
                    ++result;
            return result;
        }

        // ---- Audio-Slot-Bindung (UUID -> Playback-Slot 0..63) ----
        bool isSlotUsed (int slot, const juce::Uuid& ignore = {}) const
        {
            for (int i = 0; i < layers.getNumChildren(); ++i)
            {
                const auto child = layers.getChild (i);
                if (static_cast<int> (child.getProperty ("audioSlot", -1)) == slot
                    && juce::Uuid (child.getProperty ("id").toString()) != ignore)
                    return true;
            }
            return false;
        }

        // Liefert den Slot des Layers (vergibt bei Bedarf den kleinsten freien); -1 = Layer unbekannt oder alle 64 Slots belegt.
        int ensureAudioSlot (const juce::Uuid& id)
        {
            const int index = indexOf (id);
            if (index < 0) return -1;
            auto node = layers.getChild (index);
            const int current = static_cast<int> (node.getProperty ("audioSlot", -1));
            if (juce::isPositiveAndBelow (current, maxAudioSlots) && ! isSlotUsed (current, id))
                return current;
            for (int slot = 0; slot < maxAudioSlots; ++slot)
                if (! isSlotUsed (slot))
                {
                    node.setProperty ("audioSlot", slot, nullptr);
                    return slot;
                }
            node.setProperty ("audioSlot", -1, nullptr);
            return -1;
        }

        int audioSlotFor (const juce::Uuid& id) const
        {
            const int index = indexOf (id);
            if (index < 0) return -1;
            const int slot = static_cast<int> (layers.getChild (index).getProperty ("audioSlot", -1));
            return juce::isPositiveAndBelow (slot, maxAudioSlots) ? slot : -1;
        }

        // Gibt den Slot frei und liefert die freigegebene Nummer (-1, wenn keiner vergeben war).
        int releaseAudioSlot (const juce::Uuid& id)
        {
            const int index = indexOf (id);
            if (index < 0) return -1;
            auto node = layers.getChild (index);
            const int slot = static_cast<int> (node.getProperty ("audioSlot", -1));
            node.setProperty ("audioSlot", -1, nullptr);
            return juce::isPositiveAndBelow (slot, maxAudioSlots) ? slot : -1;
        }

        int size() const { return layers.getNumChildren(); }
        const juce::ValueTree& state() const { return layers; }

        std::vector<LayerDescription> descriptions() const
        {
            std::vector<LayerDescription> result;
            for (int i = 0; i < layers.getNumChildren(); ++i)
                result.push_back (LayerDescription::fromValueTree (layers.getChild (i)));
            return result;
        }

        bool find (const juce::Uuid& id, LayerDescription& out) const
        {
            const int index = indexOf (id);
            if (index < 0) return false;
            out = LayerDescription::fromValueTree (layers.getChild (index));
            return true;
        }
        void restore (const juce::ValueTree& state)
        {
            layers = juce::ValueTree { "LAYERS" };
            if (! state.hasType ("LAYERS")) return;
            // Sanitize restored data and discard malformed/duplicate IDs.
            for (int i = 0; i < state.getNumChildren(); ++i)
            {
                const auto child = state.getChild (i);
                if (! child.hasType ("LAYER")) continue;
                auto description = LayerDescription::fromValueTree (child);
                if (contains (description.id)) description.id = juce::Uuid();
                // Doppelt vergebene Slots (beschaedigtes/manuell editiertes Preset) werden verworfen und spaeter neu vergeben.
                if (description.audioSlot >= 0 && isSlotUsed (description.audioSlot)) description.audioSlot = -1;
                layers.addChild (description.toValueTree(), -1, nullptr);
            }
        }

        juce::ValueTree snapshotForCategory (LayerCategory category) const
        {
            juce::ValueTree result { "LAYERS" };
            for (int i = 0; i < layers.getNumChildren(); ++i)
            {
                auto child = layers.getChild (i);
                if (static_cast<int> (child.getProperty ("category", 4)) == static_cast<int> (category))
                    result.addChild (child.createCopy(), -1, nullptr);
            }
            return result;
        }

    private:
        juce::ValueTree layers { "LAYERS" };
    };
}
