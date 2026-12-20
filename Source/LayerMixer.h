#pragma once
#include "PluginEditor.h"

//==============================================================================
// Layer Mixer (4.2.0): zentrale Liste aller Layer mit Name, Kategorie, Enable/Mute/Solo/Loop,
// Gain/Pan/Pitch, Sample-Laden, Play/Stop sowie Erstellen/Duplizieren/Loeschen/Verschieben.
// Alle Aenderungen laufen ueber die UUID-API des Processors (Message-Thread). Die GUI kennt keine
// Audio-Slots; die Zuordnung UUID -> Slot gehoert dem Modell.
//==============================================================================
namespace gfmixer
{
    inline juce::Colour categoryColour (int category)
    {
        return juce::Colour::fromHSV ((float) juce::jlimit (0, gf::layerCategoryCount - 1, category) / (float) gf::layerCategoryCount,
                                      0.35f, 0.62f, 1.0f);
    }

    inline juce::String gainText (double v)
    {
        if (v <= 0.0001) return "-inf dB";
        return juce::String (juce::roundToInt (20.0 * std::log10 (v))) + " dB";
    }

    inline juce::String panText (double v)
    {
        const int p = juce::roundToInt (v * 100.0);
        if (p == 0) return "C";
        return p < 0 ? "L" + juce::String (-p) : "R" + juce::String (p);
    }

    inline juce::String timeText (double ms)
    {
        if (ms < 1000.0) return juce::String (juce::roundToInt (ms)) + " ms";
        return juce::String (ms / 1000.0, 2) + " s";
    }

    inline double timeFromText (const juce::String& text)
    {
        const auto t = text.trim();
        const double v = t.getDoubleValue();
        if (t.endsWithIgnoreCase ("ms")) return v;
        if (t.endsWithIgnoreCase ("s"))  return v * 1000.0;
        return v;
    }

    inline juce::String midiNoteText (double v)
    {
        const int n = juce::roundToInt (v);
        if (n < 0) return "Off";
        return juce::MidiMessage::getMidiNoteName (juce::jmin (n, 127), true, true, 5);   // FL Studio: C5 = 60
    }

    // Texteingabe fuer die MIDI-Note: "Off", Zahl (0..127) oder Notenname im FL-Schema (C5 = 60),
    // z. B. "C5", "c#4", "Db6", "A-1". Ohne Oktave gilt Oktave 5. Ungueltiges ergibt -1 (Off).
    inline double midiNoteFromText (const juce::String& text)
    {
        const auto s = text.trim();
        if (s.isEmpty() || s.startsWithIgnoreCase ("off")) return -1.0;
        if (s.containsOnly ("0123456789")) return (double) juce::jlimit (0, 127, s.getIntValue());

        const auto letter = juce::CharacterFunctions::toUpperCase (s[0]);
        int semitone = 0;
        switch (letter)
        {
            case 'C': semitone = 0;  break;
            case 'D': semitone = 2;  break;
            case 'E': semitone = 4;  break;
            case 'F': semitone = 5;  break;
            case 'G': semitone = 7;  break;
            case 'A': semitone = 9;  break;
            case 'B': semitone = 11; break;
            default:  return -1.0;
        }
        int pos = 1;
        if (pos < s.length() && (s[pos] == '#' || s[pos] == '+')) { ++semitone; ++pos; }
        else if (pos < s.length() && (s[pos] == 'b' || s[pos] == 'B') && pos + 1 <= s.length()
                 && (pos + 1 == s.length() || s[pos + 1] == '-' || juce::CharacterFunctions::isDigit (s[pos + 1])))
        { --semitone; ++pos; }

        int octave = 5;
        const auto rest = s.substring (pos).trim();
        if (rest.isNotEmpty())
        {
            if (! (rest.containsOnly ("0123456789-") && rest.substring (1).containsOnly ("0123456789"))) return -1.0;
            octave = rest.getIntValue();
        }
        const int note = (octave - 5) * 12 + 60 + semitone;
        return note >= 0 && note <= 127 ? (double) note : -1.0;
    }

    inline bool isAudioFile (const juce::String& path)
    {
        const auto ext = juce::File (path).getFileExtension().toLowerCase();
        return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" || ext == ".ogg" || ext == ".mp3";
    }

    // Waveform eines Layer-Samples (Peaks werden einmal im Message-Thread berechnet) mit Playhead
    class LayerWave : public juce::Component
    {
    public:
        void setData (std::shared_ptr<const SampleData> d)
        {
            data = std::move (d);
            mn.fill (0.0f); mx.fill (0.0f);
            if (data != nullptr && data->buf.getNumSamples() > 1)
            {
                const int n = data->buf.getNumSamples();
                const int chans = juce::jmin (2, data->buf.getNumChannels());
                for (int b = 0; b < buckets; ++b)
                {
                    const int start = (int) ((juce::int64) b * n / buckets);
                    const int end = juce::jmax (start + 1, (int) ((juce::int64) (b + 1) * n / buckets));
                    float lo = 0.0f, hi = 0.0f;
                    for (int c = 0; c < chans; ++c)
                    {
                        const float* p = data->buf.getReadPointer (c);
                        for (int i = start; i < juce::jmin (end, n); ++i) { lo = juce::jmin (lo, p[i]); hi = juce::jmax (hi, p[i]); }
                    }
                    mn[(size_t) b] = lo; mx[(size_t) b] = hi;
                }
            }
            repaint();
        }

        const SampleData* current() const { return data.get(); }

        void setPlayhead (float pos, bool isPlaying)
        {
            if (std::abs (pos - playhead) > 0.0005f || isPlaying != playing)
            {
                playhead = pos; playing = isPlaying;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (gfui::pond);
            g.fillRoundedRectangle (r, 5.0f);
            if (data == nullptr)
            {
                g.setColour (gfui::mint.withAlpha (0.6f));
                g.setFont (juce::FontOptions (12.0f));
                g.drawText ("Drop an audio file here or use Load", getLocalBounds(), juce::Justification::centred);
                return;
            }
            const float midY = r.getCentreY(), halfH = r.getHeight() * 0.5f - 3.0f;
            g.setColour (gfui::mint);
            const int w = juce::jmax (1, getWidth());
            for (int x = 0; x < w; ++x)
            {
                const int b = juce::jlimit (0, buckets - 1, x * buckets / w);
                g.drawVerticalLine (x, midY - mx[(size_t) b] * halfH - 0.5f, midY - mn[(size_t) b] * halfH + 0.5f);
            }
            if (playing)
            {
                g.setColour (gfui::sun);
                g.drawVerticalLine (juce::jlimit (0, w - 1, (int) (playhead * (float) w)), r.getY(), r.getBottom());
            }
        }

    private:
        static constexpr int buckets = 400;
        std::shared_ptr<const SampleData> data;
        std::array<float, buckets> mn {}, mx {};
        float playhead = 0.0f;
        bool playing = false;
    };

    // Kleiner Ein/Aus-Schalter mit Beschriftung (M, S, Loop, On)
    class Chip : public juce::Button
    {
    public:
        Chip (const juce::String& text, juce::Colour onColour) : juce::Button (text), colourOn (onColour)
        {
            setClickingTogglesState (true);
        }
        void paintButton (juce::Graphics& g, bool highlighted, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            const bool on = getToggleState();
            g.setColour (on ? colourOn : (highlighted ? gfui::ink.withAlpha (0.08f) : gfui::card));
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (on ? colourOn.darker (0.3f) : (highlighted ? gfui::sakura : gfui::line));
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
            g.setColour (on ? gfui::card : gfui::ink);
            g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
            g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred);
        }
    private:
        juce::Colour colourOn;
    };
}

//==============================================================================
class LayerMixerComponent : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit LayerMixerComponent (GrainForgeProcessor& p) : proc (p)
    {
        filterBox.addItem ("All categories", 1);
        for (int i = 0; i < gf::layerCategoryCount; ++i)
            filterBox.addItem (gf::categoryName (static_cast<gf::LayerCategory> (i)), i + 2);
        filterBox.setSelectedId (1, juce::dontSendNotification);
        filterBox.onChange = [this] { rebuild(); };
        addAndMakeVisible (filterBox);

        newButton.onClick = [this] { createLayer(); };
        addAndMakeVisible (newButton);

        undoButton.onClick = [this] { undoDelete(); };
        undoButton.setTooltip ("Zuletzt geloeschten Layer wiederherstellen (inkl. Einstellungen und Sample)");
        undoButton.setEnabled (false);
        addAndMakeVisible (undoButton);

        masterLabel.setText ("Layer Master", juce::dontSendNotification);
        masterLabel.setColour (juce::Label::textColourId, gfui::ink.withAlpha (0.7f));
        addAndMakeVisible (masterLabel);
        masterSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        masterSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
        masterSlider.setRange (0.0, 1.5, 0.01);
        masterSlider.setDoubleClickReturnValue (true, 1.0);
        masterSlider.setValue (proc.layerMasterGain.load(), juce::dontSendNotification);
        masterSlider.textFromValueFunction = [] (double v) { return gfmixer::gainText (v); };
        masterSlider.valueFromTextFunction = [] (const juce::String& t)
        {
            const auto s = t.trim();
            if (s.containsIgnoreCase ("inf")) return 0.0;
            return std::pow (10.0, s.getDoubleValue() / 20.0);   // Eingabe in dB
        };
        masterSlider.setTooltip ("Gesamtlautstaerke aller Layer (mit Soft-Limiter)");
        masterSlider.onValueChange = [this] { proc.layerMasterGain.store ((float) masterSlider.getValue()); };
        addAndMakeVisible (masterSlider);

        infoLabel.setJustificationType (juce::Justification::centredRight);
        infoLabel.setColour (juce::Label::textColourId, gfui::ink.withAlpha (0.7f));
        addAndMakeVisible (infoLabel);

        emptyLabel.setJustificationType (juce::Justification::centred);
        emptyLabel.setColour (juce::Label::textColourId, gfui::ink.withAlpha (0.55f));
        addChildComponent (emptyLabel);

        viewport.setViewedComponent (&holder, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        rebuild();
        startTimerHz (15);
    }

    ~LayerMixerComponent() override { stopTimer(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (30);
        filterBox.setBounds (top.removeFromLeft (200));
        top.removeFromLeft (8);
        newButton.setBounds (top.removeFromLeft (130));
        top.removeFromLeft (6);
        undoButton.setBounds (top.removeFromLeft (110));
        top.removeFromLeft (12);
        masterLabel.setBounds (top.removeFromLeft (86));
        masterSlider.setBounds (top.removeFromLeft (180));
        top.removeFromLeft (8);
        infoLabel.setBounds (top);
        r.removeFromTop (6);
        viewport.setBounds (r);
        emptyLabel.setBounds (r);
        layoutRows();
    }

    // Dateien auf eine freie Stelle der Liste ziehen: je Datei ein neuer Layer in der gewaehlten Kategorie
    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (auto& f : files) if (gfmixer::isAudioFile (f)) return true;
        return false;
    }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        const int sel = selectedCategory();
        const auto category = static_cast<gf::LayerCategory> (sel >= 0 ? sel : (int) gf::LayerCategory::Sample);
        int created = 0;
        for (auto& path : files)
        {
            if (! gfmixer::isAudioFile (path) || created >= 16) continue;
            const juce::File file (path);
            const auto id = proc.addLayer (category, file.getFileNameWithoutExtension());
            if (proc.getLayerAudioSlot (id) < 0)   // alle 64 Slots belegt: Layer nicht anlegen
            {
                proc.removeLayer (id);
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "GrainForge",
                    "Alle 64 Audio-Slots sind belegt. Bitte zuerst Layer loeschen.");
                break;
            }
            proc.loadLayerFileAsync (id, file, {});
            ++created;
        }
        rebuild();
    }

    // Wird vom Editor aufgerufen, wenn das Modell von aussen ersetzt wurde (Preset, Initial Preset)
    void refreshFromModel() { deletedStack.clear(); updateUndoButton(); rebuild(); }

private:
    //==========================================================================
    class Row : public juce::Component, public juce::FileDragAndDropTarget
    {
    public:
        Row (LayerMixerComponent& o, const gf::LayerDescription& d)
            : id (d.id), owner (o), category (static_cast<int> (d.category)), hasSlot (d.audioSlot >= 0),
              enableChip ("On", gfui::leaf), muteChip ("M", gfui::amber), soloChip ("S", gfui::teal),
              loopChip ("Loop", gfui::leaf)
        {
            nameEditor.setText (d.name, juce::dontSendNotification);
            nameEditor.setSelectAllWhenFocused (true);
            nameEditor.setInputRestrictions (60);
            nameEditor.onTextChange = [this]
            {
                const auto text = nameEditor.getText();
                owner.modify (id, [text] (gf::LayerDescription& l) { l.name = text; });
            };
            addAndMakeVisible (nameEditor);

            for (int i = 0; i < gf::layerCategoryCount; ++i)
                categoryBox.addItem (gf::categoryName (static_cast<gf::LayerCategory> (i)), i + 1);
            categoryBox.setSelectedId (category + 1, juce::dontSendNotification);
            categoryBox.onChange = [this]
            {
                const int c = categoryBox.getSelectedId() - 1;
                if (c < 0) return;
                owner.modify (id, [c] (gf::LayerDescription& l) { l.category = static_cast<gf::LayerCategory> (c); });
                owner.requestRebuild();   // Farbe/Filter koennen sich aendern
            };
            addAndMakeVisible (categoryBox);

            setupChip (enableChip, d.enabled, [] (gf::LayerDescription& l, bool v) { l.enabled = v; });
            setupChip (muteChip,   d.muted,   [] (gf::LayerDescription& l, bool v) { l.muted = v; });
            setupChip (soloChip,   d.solo,    [] (gf::LayerDescription& l, bool v) { l.solo = v; });
            setupChip (loopChip,   d.loop,    [] (gf::LayerDescription& l, bool v) { l.loop = v; });

            playButton.onClick = [this] { owner.proc.triggerLayer (id); };
            stopButton.onClick = [this] { owner.proc.stopLayer (id); };
            addAndMakeVisible (playButton);
            addAndMakeVisible (stopButton);

            const auto fileName = d.sourcePath.isNotEmpty() ? juce::File (d.sourcePath).getFileName() : juce::String();
            loadButton.setButtonText (fileName.isEmpty() ? "Load sample..." : fileName);
            loadButton.setTooltip (d.sourcePath.isEmpty() ? "Audiodatei fuer diesen Layer laden" : d.sourcePath);
            loadButton.onClick = [this] { owner.chooseSample (id); };
            loadButton.setEnabled (hasSlot || owner.proc.ensureLayerAudioSlot (id) >= 0);
            addAndMakeVisible (loadButton);

            setupSlider (gainSlider, gainLabel, "Gain", 0.0, 2.0, 0.01, d.gain, 1.0);
            gainSlider.textFromValueFunction = [] (double v) { return gfmixer::gainText (v); };
            gainSlider.valueFromTextFunction = [] (const juce::String& t)
            {
                const auto s = t.trim();
                if (s.containsIgnoreCase ("inf")) return 0.0;
                return std::pow (10.0, s.getDoubleValue() / 20.0);   // Eingabe in dB
            };
            gainSlider.onValueChange = [this]
            {
                const float v = (float) gainSlider.getValue();
                owner.modify (id, [v] (gf::LayerDescription& l) { l.gain = v; });
            };
            setupSlider (panSlider, panLabel, "Pan", -1.0, 1.0, 0.01, d.pan, 0.0);
            panSlider.textFromValueFunction = [] (double v) { return gfmixer::panText (v); };
            panSlider.onValueChange = [this]
            {
                const float v = (float) panSlider.getValue();
                owner.modify (id, [v] (gf::LayerDescription& l) { l.pan = v; });
            };
            setupSlider (pitchSlider, pitchLabel, "Pitch", -48.0, 48.0, 1.0, d.pitchSemitones, 0.0);
            pitchSlider.setNumDecimalPlacesToDisplay (0);
            pitchSlider.setTextValueSuffix (" st");
            pitchSlider.onValueChange = [this]
            {
                const float v = (float) pitchSlider.getValue();
                owner.modify (id, [v] (gf::LayerDescription& l) { l.pitchSemitones = v; });
            };

            setupSlider (attackSlider, attackLabel, "Atk", 0.0, 5000.0, 1.0, d.attackMs, 5.0, 54);
            attackSlider.setSkewFactorFromMidPoint (200.0);
            attackSlider.textFromValueFunction = [] (double v) { return gfmixer::timeText (v); };
            attackSlider.valueFromTextFunction = [] (const juce::String& t) { return gfmixer::timeFromText (t); };
            attackSlider.onValueChange = [this]
            {
                const float v = (float) attackSlider.getValue();
                owner.modify (id, [v] (gf::LayerDescription& l) { l.attackMs = v; });
            };
            setupSlider (decaySlider, decayLabel, "Dec", 0.0, 5000.0, 1.0, d.decayMs, 100.0, 54);
            decaySlider.setSkewFactorFromMidPoint (300.0);
            decaySlider.textFromValueFunction = [] (double v) { return gfmixer::timeText (v); };
            decaySlider.valueFromTextFunction = [] (const juce::String& t) { return gfmixer::timeFromText (t); };
            decaySlider.onValueChange = [this]
            {
                const float v = (float) decaySlider.getValue();
                owner.modify (id, [v] (gf::LayerDescription& l) { l.decayMs = v; });
            };
            setupSlider (sustainSlider, sustainLabel, "Sus", 0.0, 1.0, 0.01, d.sustain, 1.0, 54);
            sustainSlider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
            sustainSlider.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() / 100.0; };
            sustainSlider.onValueChange = [this]
            {
                const float v = (float) sustainSlider.getValue();
                owner.modify (id, [v] (gf::LayerDescription& l) { l.sustain = v; });
            };
            setupSlider (releaseSlider, releaseLabel, "Rel", 0.0, 10000.0, 1.0, d.releaseMs, 50.0, 54);
            releaseSlider.setSkewFactorFromMidPoint (400.0);
            releaseSlider.textFromValueFunction = [] (double v) { return gfmixer::timeText (v); };
            releaseSlider.valueFromTextFunction = [] (const juce::String& t) { return gfmixer::timeFromText (t); };
            releaseSlider.onValueChange = [this]
            {
                const float v = (float) releaseSlider.getValue();
                owner.modify (id, [v] (gf::LayerDescription& l) { l.releaseMs = v; });
            };
            setupSlider (midiSlider, midiLabel, "MIDI", -1.0, 127.0, 1.0, d.midiNote, -1.0, 54);
            midiSlider.setTooltip ("MIDI-Note, die diesen Layer ausloest (Off = kein Trigger). Doppelklick: Notenname (z. B. C5) oder Zahl eintippen. Loop-Layer: Note-Off gibt frei.");
            midiSlider.textFromValueFunction = [] (double v) { return gfmixer::midiNoteText (v); };
            midiSlider.valueFromTextFunction = [] (const juce::String& t) { return gfmixer::midiNoteFromText (t); };
            midiSlider.onValueChange = [this]
            {
                const int v = juce::roundToInt (midiSlider.getValue());
                owner.modify (id, [v] (gf::LayerDescription& l) { l.midiNote = v; });
            };

            addAndMakeVisible (wave);

            upButton.onClick   = [this] { owner.moveVisible (id, -1); };
            downButton.onClick = [this] { owner.moveVisible (id, +1); };
            dupButton.onClick  = [this] { owner.duplicate (id); };
            delButton.onClick  = [this] { owner.askDelete (id); };
            for (auto* b : { &upButton, &downButton, &dupButton, &delButton })
                addAndMakeVisible (b);
        }

        void setPlaying (bool shouldShowPlaying)
        {
            if (playing == shouldShowPlaying) return;
            playing = shouldShowPlaying;
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (gfui::card);
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (gfui::line);
            g.drawRoundedRectangle (r, 8.0f, 1.0f);
            g.setColour (gfmixer::categoryColour (category));
            g.fillRoundedRectangle (r.getX(), r.getY(), 6.0f, r.getHeight(), 3.0f);
            if (playing)
            {
                g.setColour (gfui::leaf);
                g.fillEllipse (r.getRight() - 14.0f, r.getY() + 6.0f, 8.0f, 8.0f);
            }
            if (dragOver)
            {
                g.setColour (gfui::leaf.withAlpha (0.6f));
                g.drawRoundedRectangle (r.reduced (1.0f), 8.0f, 2.5f);
            }
            if (! hasSlot)
            {
                g.setColour (juce::Colours::darkred);
                g.setFont (juce::FontOptions (11.0f));
                g.drawText ("no audio slot free (64 max)", getLocalBounds().removeFromBottom (14).withTrimmedLeft (14),
                            juce::Justification::centredLeft);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12, 6);
            auto line1 = r.removeFromTop (30);
            r.removeFromTop (4);
            auto line2 = r.removeFromTop (30);
            r.removeFromTop (4);
            auto line3 = r.removeFromTop (26);
            r.removeFromTop (4);
            wave.setBounds (r.removeFromTop (40).withTrimmedLeft (2));

            // Zeile 1: Name | Kategorie | On M S Loop | Play Stop
            stopButton.setBounds (line1.removeFromRight (34)); line1.removeFromRight (4);
            playButton.setBounds (line1.removeFromRight (34)); line1.removeFromRight (12);
            loopChip.setBounds (line1.removeFromRight (46));   line1.removeFromRight (4);
            soloChip.setBounds (line1.removeFromRight (30));   line1.removeFromRight (4);
            muteChip.setBounds (line1.removeFromRight (30));   line1.removeFromRight (4);
            enableChip.setBounds (line1.removeFromRight (36)); line1.removeFromRight (12);
            categoryBox.setBounds (line1.removeFromRight (juce::jmin (170, line1.getWidth() / 2))); line1.removeFromRight (8);
            nameEditor.setBounds (line1);

            // Zeile 2: Load | Gain Pan Pitch | Up Down Dup Del
            delButton.setBounds (line2.removeFromRight (30));  line2.removeFromRight (3);
            dupButton.setBounds (line2.removeFromRight (30));  line2.removeFromRight (3);
            downButton.setBounds (line2.removeFromRight (30)); line2.removeFromRight (3);
            upButton.setBounds (line2.removeFromRight (30));   line2.removeFromRight (10);
            loadButton.setBounds (line2.removeFromLeft (juce::jlimit (120, 220, line2.getWidth() / 4))); line2.removeFromLeft (10);
            const int third = line2.getWidth() / 3;
            auto place = [&] (juce::Label& lab, juce::Slider& sl, int width)
            {
                auto cell = line2.removeFromLeft (width);
                lab.setBounds (cell.removeFromLeft (38));
                sl.setBounds (cell);
            };
            place (gainLabel, gainSlider, third);
            place (panLabel, panSlider, third);
            place (pitchLabel, pitchSlider, line2.getWidth());

            // Zeile 3: Atk Dec Sus Rel | MIDI
            const int fifth = line3.getWidth() / 5;
            auto place3 = [&] (juce::Label& lab, juce::Slider& sl, int width)
            {
                auto cell = line3.removeFromLeft (width);
                lab.setBounds (cell.removeFromLeft (36));
                sl.setBounds (cell);
            };
            place3 (attackLabel, attackSlider, fifth);
            place3 (decayLabel, decaySlider, fifth);
            place3 (sustainLabel, sustainSlider, fifth);
            place3 (releaseLabel, releaseSlider, fifth);
            place3 (midiLabel, midiSlider, line3.getWidth());
        }

        // Aufgerufen vom Mixer-Timer: Waveform und Playhead aktuell halten
        void refreshWave()
        {
            auto sample = owner.proc.getLayerSample (id);
            if (sample.get() != wave.current())
                wave.setData (std::move (sample));
            wave.setPlayhead (owner.proc.getLayerPlayPosition (id), playing);
        }

        // Drag-and-Drop einer Audiodatei auf diese Zeile laedt sie in den Layer
        bool isInterestedInFileDrag (const juce::StringArray& files) override
        {
            for (auto& f : files) if (gfmixer::isAudioFile (f)) return true;
            return false;
        }
        void filesDropped (const juce::StringArray& files, int, int) override
        {
            dragOver = false;
            repaint();
            for (auto& f : files)
                if (gfmixer::isAudioFile (f)) { owner.loadFile (id, juce::File (f)); break; }
        }
        void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
        void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }

        const juce::Uuid id;

    private:
        void setupChip (gfmixer::Chip& chip, bool state, std::function<void (gf::LayerDescription&, bool)> apply)
        {
            chip.setToggleState (state, juce::dontSendNotification);
            chip.onClick = [this, &chip, apply]
            {
                const bool v = chip.getToggleState();
                owner.modify (id, [apply, v] (gf::LayerDescription& l) { apply (l, v); });
            };
            addAndMakeVisible (chip);
        }

        void setupSlider (juce::Slider& s, juce::Label& l, const juce::String& text,
                          double lo, double hi, double step, double value, double defaultValue, int textWidth = 62)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, textWidth, 20);
            s.setRange (lo, hi, step);
            s.setDoubleClickReturnValue (true, defaultValue);
            s.setValue (value, juce::dontSendNotification);
            s.setColour (juce::Slider::trackColourId, gfui::leaf);
            s.setColour (juce::Slider::backgroundColourId, gfui::line);
            s.setColour (juce::Slider::thumbColourId, gfui::leaf);
            l.setText (text, juce::dontSendNotification);
            l.setFont (juce::Font (juce::FontOptions (12.5f)));
            addAndMakeVisible (s);
            addAndMakeVisible (l);
        }

        LayerMixerComponent& owner;
        int category;
        bool hasSlot, playing = false, dragOver = false;
        gfmixer::LayerWave wave;

        juce::TextEditor nameEditor;
        juce::ComboBox categoryBox;
        gfmixer::Chip enableChip, muteChip, soloChip, loopChip;
        juce::TextButton playButton { "Play" }, stopButton { "Stop" };
        juce::TextButton loadButton;
        juce::Slider gainSlider, panSlider, pitchSlider, attackSlider, decaySlider, sustainSlider, releaseSlider, midiSlider;
        juce::Label gainLabel, panLabel, pitchLabel, attackLabel, decayLabel, sustainLabel, releaseLabel, midiLabel;
        juce::TextButton upButton { "^" }, downButton { "v" }, dupButton { "2x" }, delButton { "X" };
    };

    //==========================================================================
    static constexpr int rowHeight = 154;

    int selectedCategory() const { return filterBox.getSelectedId() - 2; }   // -1 = alle

    static juce::String signatureOf (const std::vector<gf::LayerDescription>& layers)
    {
        juce::String s;
        for (const auto& d : layers)
            s << d.id.toString() << '|' << (int) d.category << '|' << d.name << '|' << d.sourcePath << '|'
              << (int) d.enabled << (int) d.muted << (int) d.solo << (int) d.loop << '|'
              << d.gain << '|' << d.pan << '|' << d.pitchSemitones << '|' << d.attackMs << '|' << d.decayMs << '|'
              << d.sustain << '|' << d.releaseMs << '|' << d.midiNote << '|' << d.audioSlot << ';';
        return s;
    }

    void rebuild()
    {
        rows.clear();
        const auto layers = proc.getLayers();
        const int filter = selectedCategory();
        int used = 0;
        for (const auto& d : layers)
        {
            if (d.audioSlot >= 0) ++used;
            if (filter >= 0 && (int) d.category != filter) continue;
            auto* row = rows.add (new Row (*this, d));
            holder.addAndMakeVisible (row);
        }
        lastSignature = signatureOf (layers);
        infoLabel.setText (juce::String ((int) layers.size()) + " layers  |  audio slots " + juce::String (used)
                               + " / " + juce::String (gf::maxAudioSlots),
                           juce::dontSendNotification);
        emptyLabel.setText (layers.empty() ? "No layers yet - press \"+ New Layer\"." : "No layers in this category.",
                            juce::dontSendNotification);
        emptyLabel.setVisible (rows.isEmpty());
        layoutRows();
        sendLookAndFeelChange();
    }

    void requestRebuild()
    {
        juce::Component::SafePointer<LayerMixerComponent> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->rebuild(); });
    }

    void layoutRows()
    {
        const int w = juce::jmax (200, viewport.getWidth() - viewport.getScrollBarThickness());
        int y = 0;
        for (auto* row : rows)
        {
            row->setBounds (0, y, w, rowHeight);
            y += rowHeight + 6;
        }
        holder.setSize (w, juce::jmax (y, 1));
    }

    void modify (const juce::Uuid& id, const std::function<void (gf::LayerDescription&)>& change)
    {
        if (proc.modifyLayer (id, change))
            lastSignature = signatureOf (proc.getLayers());   // eigene Aenderung: kein Neuaufbau (Regler bleiben greifbar)
    }

    void createLayer()
    {
        const int sel = selectedCategory();
        const auto category = static_cast<gf::LayerCategory> (sel >= 0 ? sel : (int) gf::LayerCategory::Sample);
        int n = 1;
        for (const auto& d : proc.getLayers()) if (d.category == category) ++n;
        proc.addLayer (category, gf::categoryName (category) + " " + juce::String (n));
        rebuild();
    }

    void duplicate (const juce::Uuid& id)
    {
        proc.duplicateLayer (id);
        requestRebuild();
    }

    void askDelete (const juce::Uuid& id)
    {
        gf::LayerDescription d;
        if (! proc.getLayer (id, d)) return;
        juce::Component::SafePointer<LayerMixerComponent> safe (this);
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Delete layer",
            "Layer \"" + d.name + "\" wirklich loeschen?", "Delete", "Cancel", this,
            juce::ModalCallbackFunction::create ([safe, id] (int result)
            {
                if (result == 1 && safe != nullptr)
                    safe->deleteLayerWithUndo (id);
            }));
    }

    // Loescht den Layer und merkt sich Beschreibung und Position fuer "Undo" (max. 10 Schritte)
    void deleteLayerWithUndo (const juce::Uuid& id)
    {
        gf::LayerDescription d;
        const int index = proc.getLayerIndex (id);
        if (! proc.getLayer (id, d) || index < 0) return;
        if (proc.removeLayer (id))
        {
            deletedStack.push_back ({ d, index });
            if (deletedStack.size() > 10) deletedStack.erase (deletedStack.begin());
        }
        updateUndoButton();
        rebuild();
    }

    void undoDelete()
    {
        if (deletedStack.empty()) return;
        const auto entry = deletedStack.back();
        deletedStack.pop_back();
        if (! proc.restoreLayer (entry.description, entry.index))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "GrainForge",
                "Der Layer konnte nicht wiederhergestellt werden.");
        updateUndoButton();
        rebuild();
    }

    void updateUndoButton()
    {
        undoButton.setEnabled (! deletedStack.empty());
        undoButton.setButtonText (deletedStack.empty() ? juce::String ("Undo delete")
                                                       : "Undo delete (" + juce::String ((int) deletedStack.size()) + ")");
    }

    void moveVisible (const juce::Uuid& id, int direction)
    {
        const auto layers = proc.getLayers();
        const int filter = selectedCategory();
        int self = -1;
        for (int i = 0; i < (int) layers.size(); ++i)
            if (layers[(size_t) i].id == id) { self = i; break; }
        if (self < 0) return;
        for (int i = self + direction; i >= 0 && i < (int) layers.size(); i += direction)
            if (filter < 0 || (int) layers[(size_t) i].category == filter)
            {
                proc.moveLayer (id, i);
                requestRebuild();
                return;
            }
    }

    void loadFile (const juce::Uuid& id, const juce::File& file)
    {
        juce::Component::SafePointer<LayerMixerComponent> safe (this);
        proc.loadLayerFileAsync (id, file, [safe, file] (bool ok)
        {
            if (safe == nullptr) return;
            if (! ok)
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "GrainForge",
                    "Die Datei konnte nicht geladen werden (oder der Layer existiert nicht mehr):\n" + file.getFullPathName());
            safe->rebuild();
        });
    }

    void chooseSample (const juce::Uuid& id)
    {
        gf::LayerDescription d;
        juce::File start = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
        if (proc.getLayer (id, d) && d.sourcePath.isNotEmpty())
            start = juce::File (d.sourcePath).getParentDirectory();

        chooser = std::make_unique<juce::FileChooser> ("Load layer sample", start, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        juce::Component::SafePointer<LayerMixerComponent> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe, id] (const juce::FileChooser& fc)
            {
                const auto file = fc.getResult();
                if (safe == nullptr || ! file.existsAsFile()) return;
                safe->loadFile (id, file);
            });
    }

    void timerCallback() override
    {
        // Master-Regler folgt Preset-/Projektwechseln (nicht waehrend des Ziehens)
        if (! masterSlider.isMouseButtonDown()
            && std::abs (masterSlider.getValue() - (double) proc.layerMasterGain.load()) > 0.0005)
            masterSlider.setValue (proc.layerMasterGain.load(), juce::dontSendNotification);

        // Modell wurde extern geaendert (Preset geladen, Projekt wiederhergestellt, Sample fertig geladen)?
        const auto layers = proc.getLayers();
        if (signatureOf (layers) != lastSignature)
        {
            rebuild();
            return;
        }
        for (auto* row : rows)
        {
            row->setPlaying (proc.isLayerPlaying (row->id));
            row->refreshWave();
        }
    }

    GrainForgeProcessor& proc;
    juce::ComboBox filterBox;
    juce::TextButton newButton { "+ New Layer" };
    juce::TextButton undoButton { "Undo delete" };
    struct DeletedLayer { gf::LayerDescription description; int index = 0; };
    std::vector<DeletedLayer> deletedStack;
    juce::Label infoLabel, emptyLabel, masterLabel;
    juce::Slider masterSlider;
    juce::Viewport viewport;
    juce::Component holder;
    juce::OwnedArray<Row> rows;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String lastSignature;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LayerMixerComponent)
};
