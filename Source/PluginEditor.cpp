#include "PluginEditor.h"
#include "LayerMixer.h"

#ifndef JucePlugin_VersionString
 #define JucePlugin_VersionString "3.1.4"
#endif

namespace
{
    const juce::Colour kBg     = gfui::cream;
    const juce::Colour kPanel  = gfui::cream;
    const juce::Colour kAccent = gfui::leaf;
    const juce::Colour kText   = gfui::ink;
    const juce::Colour kSync   = gfui::amber;    // Regler im Tempo-Sync-Modus
    const juce::Colour kLfoTag = gfui::teal;     // Regler ist mit einem LFO verbunden

    int indexOf (juce::RangedAudioParameter* par)
    {
        return par != nullptr ? (int) std::lround (par->convertFrom0to1 (par->getValue())) : 0;
    }

    void setNormalised (juce::RangedAudioParameter* par, float normalised)
    {
        if (par == nullptr) return;
        par->beginChangeGesture();
        par->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, normalised));
        par->endChangeGesture();
    }

    void setPlain (juce::RangedAudioParameter* par, float plain)
    {
        if (par != nullptr) setNormalised (par, par->convertTo0to1 (plain));
    }

    // OTT preset selector and three-band gain-reduction meter.
    class OttControlStrip final : public juce::Component, private juce::Timer
    {
    public:
        OttControlStrip (GrainForgeProcessor& processor, juce::AudioProcessorValueTreeState& state)
            : proc (processor), apvts (state)
        {
            preset.addItem ("Custom", 1);
            preset.addItem ("Light", 2);
            preset.addItem ("Medium", 3);
            preset.addItem ("Heavy", 4);
            preset.addItem ("Extreme", 5);
            preset.setSelectedId (1, juce::dontSendNotification);
            preset.onChange = [this]
            {
                const int id = preset.getSelectedId();
                if (id <= 1) return;
                // Presets are starting points; every value remains editable afterwards.
                const float threshold[] { -18.0f, -24.0f, -30.0f, -36.0f };
                const float ratio[]     { 2.0f, 4.0f, 8.0f, 12.0f };
                const float attack[]    { 15.0f, 8.0f, 4.0f, 2.0f };
                const float release[]   { 180.0f, 120.0f, 80.0f, 55.0f };
                const float depth[]     { 25.0f, 50.0f, 75.0f, 100.0f };
                const int i = juce::jlimit (0, 3, id - 2);
                setPlain (apvts.getParameter ("compOn"), 1.0f);
                setPlain (apvts.getParameter ("compMode"), 1.0f);
                setPlain (apvts.getParameter ("compThreshold"), threshold[i]);
                setPlain (apvts.getParameter ("compRatio"), ratio[i]);
                setPlain (apvts.getParameter ("compAttack"), attack[i]);
                setPlain (apvts.getParameter ("compRelSync"), 0.0f);   // Free, sonst waere der Release-Wert wirkungslos
                setPlain (apvts.getParameter ("compRelease"), release[i]);
                setPlain (apvts.getParameter ("compDepth"), depth[i]);
                setPlain (apvts.getParameter ("compTime"), i == 0 ? 0.75f : (i == 1 ? 1.0f : (i == 2 ? 1.35f : 1.7f)));
            };
            addAndMakeVisible (preset);
            startTimerHz (24);
        }

        void resized() override
        {
            preset.setBounds (8, 8, 150, 28);
            const int meterY = 43;
            const int gap = 12;
            const int meterW = juce::jmax (40, (getWidth() - 32 - gap * 2) / 3);
            for (int i = 0; i < 3; ++i)
                meterBounds[(size_t) i] = { 8 + i * (meterW + gap), meterY, meterW, 17 };
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (gfui::ink.withAlpha (0.04f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
            const char* names[] { "LOW", "MID", "HIGH" };
            for (int i = 0; i < 3; ++i)
            {
                auto r = meterBounds[(size_t) i];
                g.setColour (gfui::ink.withAlpha (0.10f));
                g.fillRoundedRectangle (r.toFloat(), 3.0f);
                const float amount = juce::jlimit (0.0f, 1.0f, reductions[(size_t) i] / 18.0f);
                auto fill = r.withWidth ((int) std::round (r.getWidth() * amount));
                g.setColour (i == 0 ? gfui::leaf : (i == 1 ? gfui::teal : gfui::sakura));
                g.fillRoundedRectangle (fill.toFloat(), 3.0f);
                g.setColour (gfui::ink);
                g.setFont (juce::Font (juce::FontOptions (10.0f)));
                g.drawText (juce::String (names[i]) + "  " + juce::String (reductions[(size_t) i], 1) + " dB", r, juce::Justification::centred);
            }
        }

    private:
        void timerCallback() override
        {
            if (! isShowing()) return;
            for (int i = 0; i < 3; ++i)
            {
                const float target = proc.getOttBandReductionDb (i);
                reductions[(size_t) i] = target > reductions[(size_t) i]
                    ? target : juce::jmax (target, reductions[(size_t) i] - 0.8f);
            }
            repaint();
        }
        GrainForgeProcessor& proc;
        juce::AudioProcessorValueTreeState& apvts;
        juce::ComboBox preset;
        juce::Rectangle<int> meterBounds[3];
        float reductions[3] {};
    };

    // Rechtsklick-Menue fuer Schalter und Auswahlfelder: Reset
    void showResetMenu (juce::RangedAudioParameter* par)
    {
        juce::PopupMenu menu;
        menu.addItem (1, "Reset to default");
        menu.showMenuAsync (juce::PopupMenu::Options(), [par] (int result)
        {
            if (result == 1) setNormalised (par, par->getDefaultValue());
        });
    }

    //==========================================================================
    // Drehregler mit Rechtsklick-Menue: Reset / Tempo Sync (Free, Straight, Dotted, Triplet) / LFO-Zuweisung
    class ParamSlider final : public juce::Slider,
                              private juce::AudioProcessorParameter::Listener,
                              private juce::AsyncUpdater
    {
    public:
        ParamSlider (juce::AudioProcessorValueTreeState& s, const juce::String& id)
            : state (s), ranged (s.getParameter (id))
        {
            jassert (ranged != nullptr);
            setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
            setMouseDragSensitivity (220);

            timeInfo = Params::findTimeParam (id);
            destIndex = Params::destForParam (id);

            if (timeInfo != nullptr)
            {
                syncParam = s.getParameter (timeInfo->syncId);
                divParam  = s.getParameter (timeInfo->divId);
                watch (syncParam); watch (divParam);
            }
            if (destIndex != Params::DestOff)
                for (int k = 0; k < 12; ++k)
                {
                    lfoDest[k] = s.getParameter ("l" + juce::String (k + 1) + "Dest");
                    watch (lfoDest[k]);
                }

            if (id == "pitch" || id == "pspray" || id == "foleyPitch" || id == "bendRange" || id == "sampleBpm")
                setRange (ranged->getNormalisableRange().start, ranged->getNormalisableRange().end, 1.0);

            attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, id, *this);

            // Anzeige: ganzzahlige Pitch-/BPM-Werte, sonst Parameterformatierung; im Sync-Modus der Notenwert
            textFromValueFunction = [this] (double v)
            {
                if (isSynced()) return syncText();
                const auto unit = ranged->getLabel();
                return ranged->getText (ranged->convertTo0to1 ((float) v), 0) + (unit.isEmpty() ? juce::String() : " " + unit);
            };
            valueFromTextFunction = [this] (const juce::String& t)
            {
                if (isSynced()) setPlain (syncParam, 0.0f);     // eine eingetippte Zahl heisst: zurueck auf "Free"
                return (double) ranged->convertFrom0to1 (ranged->getValueForText (t));
            };
            refreshLook();
            updateText();
        }

        ~ParamSlider() override
        {
            for (auto* par : watched) par->removeListener (this);   // zuerst abmelden, dann offene Updates verwerfen
            cancelPendingUpdate();
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { rightDown = true; showMenu(); return; }
            rightDown = false;
            if (isSynced())
            {
                syncDragging = true;
                dragStartPos = divisionPosition();
                return;
            }
            juce::Slider::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (rightDown) return;
            if (syncDragging)
            {
                const int steps = (int) std::floor ((float) (-e.getDistanceFromDragStartY() + e.getDistanceFromDragStartX()) / 14.0f);
                setDivisionPosition (dragStartPos + steps);
                return;
            }
            juce::Slider::mouseDrag (e);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (rightDown)    { rightDown = false; return; }
            if (syncDragging) { syncDragging = false; return; }
            juce::Slider::mouseUp (e);
        }
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (isSynced()) { resetAll(); return; }
            juce::Slider::mouseDoubleClick (e);
        }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (isSynced())
            {
                if (w.deltaY != 0.0f) setDivisionPosition (divisionPosition() + (w.deltaY > 0.0f ? 1 : -1));
                return;
            }
            juce::Slider::mouseWheelMove (e, w);
        }

        void paintOverChildren (juce::Graphics& g) override
        {
            juce::String tag;
            for (int k = 0; k < 12; ++k)
                if (lfoDest[k] != nullptr && indexOf (lfoDest[k]) == destIndex)
                    tag << (tag.isEmpty() ? "" : " ") << "L" << (k + 1);
            if (tag.isEmpty()) return;
            g.setColour (kLfoTag);
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText (tag, getLocalBounds().removeFromTop (12), juce::Justification::centredRight);
        }

    private:
        void watch (juce::RangedAudioParameter* par)
        {
            if (par == nullptr) return;
            par->addListener (this);
            watched.push_back (par);
        }
        void parameterValueChanged (int, float) override { triggerAsyncUpdate(); }
        void parameterGestureChanged (int, bool) override {}
        void handleAsyncUpdate() override { refreshLook(); updateText(); repaint(); }

        bool isSynced() const { return syncParam != nullptr && indexOf (syncParam) > 0; }
        int divisionPosition() const
        {
            const int div = indexOf (divParam);
            for (int p = 0; p < Params::kNumDivs; ++p) if (Params::kDivOrder[p] == div) return p;
            return 0;
        }
        void setDivisionPosition (int pos)
        {
            pos = juce::jlimit (0, Params::kNumDivs - 1, pos);
            const float div = (float) Params::kDivOrder[pos];
            if (indexOf (divParam) != (int) div) setPlain (divParam, div);
        }
        juce::String syncText() const
        {
            const int mode = indexOf (syncParam);
            return Params::divisions()[juce::jlimit (0, Params::kNumDivs - 1, indexOf (divParam))]
                   + (mode == 2 ? " dot" : mode == 3 ? " trip" : "");
        }
        void refreshLook()
        {
            setColour (juce::Slider::rotarySliderFillColourId, isSynced() ? kSync : kAccent);
        }
        void resetAll()
        {
            setNormalised (ranged, ranged->getDefaultValue());
            if (timeInfo != nullptr)
            {
                setNormalised (syncParam, syncParam->getDefaultValue());
                setNormalised (divParam, divParam->getDefaultValue());
            }
        }

        void showMenu()
        {
            juce::PopupMenu menu;
            menu.addItem (1, "Reset to default");

            if (isPitchControl())
            {
                juce::PopupMenu harmonies;
                harmonies.addItem (4101, "Octave (+12 semitones)");
                harmonies.addItem (4102, "Perfect Fifth (+7 semitones)");
                harmonies.addItem (4103, "Perfect Fourth (+5 semitones)");
                harmonies.addItem (4104, "Minor Third (+3 semitones)");
                harmonies.addItem (4105, "Major Third (+4 semitones)");
                menu.addSubMenu ("Pitch Harmony", harmonies);
            }

            if (timeInfo != nullptr)
            {
                const int mode = indexOf (syncParam), div = indexOf (divParam);
                const auto names = Params::divisions();
                const auto unit = ranged->getLabel();
                juce::PopupMenu sync;
                sync.addItem (2000, "Free (" + unit + ")", true, mode == 0);
                const char* modeNames[] = { "Straight (on beat)", "Dotted", "Triplet" };
                for (int m = 1; m <= 3; ++m)
                {
                    juce::PopupMenu sub;
                    for (int pos = 0; pos < Params::kNumDivs; ++pos)
                    {
                        const int d = Params::kDivOrder[pos];
                        sub.addItem (2000 + m * 100 + d, names[d], true, mode == m && div == d);
                    }
                    sync.addSubMenu (modeNames[m - 1], sub, true, nullptr, mode == m);
                }
                menu.addSubMenu ("Tempo Sync", sync);
            }

            if (destIndex != Params::DestOff)
            {
                juce::PopupMenu connect;
                for (int k = 0; k < 12; ++k)
                    connect.addItem (3001 + k, "LFO " + juce::String (k + 1), true, indexOf (lfoDest[k]) == destIndex);
                menu.addSubMenu ("Connect to LFO", connect);
            }

            juce::Component::SafePointer<ParamSlider> safe (this);
            menu.showMenuAsync (juce::PopupMenu::Options(), [safe] (int result)
            {
                if (safe != nullptr && result != 0) safe->handleMenu (result);
            });
        }

        bool isPitchControl() const
        {
            return ranged != nullptr && (ranged->paramID == "pitch" || ranged->paramID == "pspray"
                || ranged->paramID == "foleyPitch" || ranged->paramID == "bendRange");
        }

        void handleMenu (int result)
        {
            if (result == 1) { resetAll(); return; }
            if (isPitchControl() && result >= 4101 && result <= 4105)
            {
                const int semitones[] = { 12, 7, 5, 3, 4 };
                setPlain (ranged, (float) semitones[result - 4101]);
                return;
            }
            if (timeInfo != nullptr && result >= 2000 && result < 2400)
            {
                if (result == 2000) { setPlain (syncParam, 0.0f); return; }
                setPlain (syncParam, (float) ((result - 2000) / 100));
                setPlain (divParam, (float) ((result - 2000) % 100));
                return;
            }
            if (destIndex != Params::DestOff && result >= 3001 && result <= 3012)
            {
                auto* d = lfoDest[result - 3001];
                setPlain (d, indexOf (d) == destIndex ? 0.0f : (float) destIndex);   // nochmal waehlen = trennen
            }
        }

        juce::AudioProcessorValueTreeState& state;
        juce::RangedAudioParameter* ranged = nullptr;
        juce::RangedAudioParameter* syncParam = nullptr;
        juce::RangedAudioParameter* divParam = nullptr;
        juce::RangedAudioParameter* lfoDest[12] {};
        std::vector<juce::RangedAudioParameter*> watched;
        const Params::TimeParam* timeInfo = nullptr;
        int destIndex = 0;
        bool rightDown = false, syncDragging = false;
        int dragStartPos = 0;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    // Schalter / Auswahlfeld: Rechtsklick = Reset (und ein Rechtsklick schaltet nicht mehr um)
    class ResetToggle final : public juce::ToggleButton
    {
    public:
        ResetToggle (juce::RangedAudioParameter* p, const juce::String& name) : juce::ToggleButton (name), par (p) {}
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { swallow = true; showResetMenu (par); return; }
            swallow = false; juce::ToggleButton::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override { if (! swallow) juce::ToggleButton::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (swallow) { swallow = false; return; }
            juce::ToggleButton::mouseUp (e);
        }
    private:
        juce::RangedAudioParameter* par;
        bool swallow = false;
    };

    class ResetCombo final : public juce::ComboBox
    {
    public:
        explicit ResetCombo (juce::RangedAudioParameter* p) : par (p) {}
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { swallow = true; showResetMenu (par); return; }
            swallow = false; juce::ComboBox::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override { if (! swallow) juce::ComboBox::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (swallow) { swallow = false; return; }
            juce::ComboBox::mouseUp (e);
        }
    private:
        juce::RangedAudioParameter* par;
        bool swallow = false;
    };
}

//==============================================================================
ParamPanel::ParamPanel (juce::AudioProcessorValueTreeState& s, const juce::String& t, std::vector<juce::String> ids)
    : title (t)
{
    using A = juce::AudioProcessorValueTreeState;
    items.reserve (ids.size());

    for (auto& id : ids)
    {
        auto* par = s.getParameter (id);
        jassert (par != nullptr);
        if (par == nullptr) continue;

        Item it;
        if (dynamic_cast<juce::AudioParameterBool*> (par) != nullptr)
        {
            it.kind = 2;
            auto b = std::make_unique<ResetToggle> (par, par->getName (40));
            b->setColour (juce::ToggleButton::tickColourId, kAccent);
            b->setColour (juce::ToggleButton::textColourId, kText);
            attachments.push_back (std::make_shared<A::ButtonAttachment> (s, id, *b));
            it.comp = std::move (b);
        }
        else if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (par))
        {
            it.kind = 1;
            auto c = std::make_unique<ResetCombo> (par);
            c->addItemList (ch->choices, 1);
            attachments.push_back (std::make_shared<A::ComboBoxAttachment> (s, id, *c));
            it.comp = std::move (c);
        }
        else
        {
            it.kind = 0;
            it.comp = std::make_unique<ParamSlider> (s, id);
        }

        if (it.kind != 2)
        {
            it.label = std::make_unique<juce::Label>();
            it.label->setText (par->getName (40), juce::dontSendNotification);
            it.label->setJustificationType (juce::Justification::centred);
            it.label->setFont (juce::FontOptions (12.0f));
            it.label->setColour (juce::Label::textColourId, kText.withAlpha (0.85f));
            it.label->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (*it.label);
        }
        addAndMakeVisible (*it.comp);
        items.push_back (std::move (it));
    }
}

int ParamPanel::layoutFor (int width, bool apply)
{
    const int pad = 10, top = 28;
    int x = pad, y = top, rowH = 0;

    for (auto& it : items)
    {
        const int w = it.kind == 0 ? 84 : 130;
        const int h = it.kind == 0 ? 106 : 54;
        if (x + w > width - pad && x > pad) { x = pad; y += rowH; rowH = 0; }

        if (apply)
        {
            if (it.kind == 0)      { it.comp->setBounds (x, y, 84, 88);       it.label->setBounds (x, y + 88, 84, 16); }
            else if (it.kind == 1) { it.label->setBounds (x, y, w - 6, 16);   it.comp->setBounds (x, y + 18, w - 6, 26); }
            else                   { it.comp->setBounds (x, y + 14, w - 6, 26); }
        }
        x += w;
        rowH = juce::jmax (rowH, h);
    }
    return y + rowH + pad;
}

void ParamPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    // Flaches, helles Papier mit einer einzigen feinen Linie.
    g.setColour (gfui::card);
    g.fillRoundedRectangle (r, 10.0f);
    g.setColour (gfui::line);
    g.drawRoundedRectangle (r, 10.0f, 1.0f);

    // Titel: klein, gesperrt, ohne Symbol - dazu ein kleiner Moos-Punkt
    g.setColour (gfui::leaf);
    g.fillEllipse (16.0f, 12.5f, 5.0f, 5.0f);
    g.setColour (gfui::ink.withAlpha (0.8f));
    g.setFont (juce::FontOptions (12.0f, juce::Font::plain).withKerningFactor (0.08f));
    g.drawText (title.toUpperCase(), 28, 5, getWidth() - 44, 20, juce::Justification::left);
}

//==============================================================================
WaveView::WaveView (GrainForgeProcessor& p, bool foley) : proc (p), isFoley (foley)
{
    addAndMakeVisible (loadBtn);
    loadBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (isFoley ? "Foley laden" : "Sample laden", juce::File(),
                                                       "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        juce::Component::SafePointer<WaveView> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
                              {
                                  auto f = fc.getResult();
                                  if (safe != nullptr && f.existsAsFile())
                                      safe->proc.loadFileAsync (f, safe->isFoley, [safe, f] (bool ok)
                                      {
                                          if (safe == nullptr) return;
                                          if (! ok)
                                              juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "GrainForge",
                                                  "Die Audiodatei konnte nicht geladen werden:\n" + f.getFullPathName());
                                          safe->repaint();
                                      });
                              });
    };
    startTimerHz (20);
}

void WaveView::resized() { loadBtn.setBounds (getWidth() - 76, 6, 70, 22); }

// Zeichnet nur neu, wenn sich etwas Sichtbares geaendert hat (spart CPU im Host)
void WaveView::timerCallback()
{
    if (! isShowing()) return;
    auto prm = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const std::array<float, 10> key { prm ("mode"), prm ("pos"), prm ("spray"), prm ("chops"), prm ("foleyStart"),
                                      prm ("autoChop"), prm ("autoChopMode"), prm ("autoChopAmount"),
                                      (float) proc.uiBpm.load(), dragOver ? 1.0f : 0.0f };
    const auto* d = (isFoley ? proc.foleySlot : proc.sampleSlot).get().get();
    const bool loading = proc.isLoading();
    if (key != lastKey || d != lastData || loading != lastLoading)
    {
        lastKey = key; lastData = d; lastLoading = loading;
        repaint();
    }
}

bool WaveView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
    {
        const auto ext = juce::File (f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" || ext == ".mp3" || ext == ".ogg") return true;
    }
    return false;
}

void WaveView::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    for (auto& f : files)
    {
        const auto ext = juce::File (f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" || ext == ".mp3" || ext == ".ogg")
        {
            juce::Component::SafePointer<WaveView> safe (this);
            const juce::File dropped (f);
            proc.loadFileAsync (dropped, isFoley, [safe, dropped] (bool ok)
            {
                if (safe == nullptr) return;
                if (! ok)
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "GrainForge",
                        "Die Audiodatei konnte nicht geladen werden:\n" + dropped.getFullPathName());
                safe->repaint();
            });
            break;
        }
    }
    repaint();
}

void WaveView::rebuildPeaks()
{
    cachedW = getWidth();
    mn.assign ((size_t) juce::jmax (1, cachedW), 0.f);
    mx = mn;
    if (data == nullptr) return;
    const int n = data->buf.getNumSamples();
    const float* L = data->buf.getReadPointer (0);
    for (int x = 0; x < cachedW; ++x)
    {
        const int a = (int) ((int64_t) n * x / cachedW), b = juce::jmax (a + 1, (int) ((int64_t) n * (x + 1) / cachedW));
        const int step = juce::jmax (1, (b - a) / 256);
        float lo = 0.f, hi = 0.f;
        for (int i = a; i < b && i < n; i += step) { lo = juce::jmin (lo, L[i]); hi = juce::jmax (hi, L[i]); }
        mn[(size_t) x] = lo; mx[(size_t) x] = hi;
    }
}

void WaveView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (gfui::pond);
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (dragOver ? gfui::mint : gfui::ink.withAlpha (0.35f));
    g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, dragOver ? 2.0f : 1.0f);

    auto cur = (isFoley ? proc.foleySlot : proc.sampleSlot).get();
    if (cur != data) { data = cur; cachedW = 0; }

    if (data == nullptr)
    {
        g.setColour (gfui::cream.withAlpha (0.7f));
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (proc.isLoading() ? "Lade ..."
                  : isFoley ? "Foley-Sound hierher ziehen (WAV, AIFF, FLAC, MP3, OGG)"
                            : "Sample oder One-Shot hierher ziehen (WAV, AIFF, FLAC, MP3, OGG)",
                    getLocalBounds(), juce::Justification::centred);
        return;
    }
    if (cachedW != getWidth()) rebuildPeaks();

    const float mid = b.getCentreY(), amp = b.getHeight() * 0.42f;
    g.setColour (gfui::mint.withAlpha (0.85f));
    for (int x = 0; x < cachedW; ++x)
        g.drawVerticalLine (x, mid - mx[(size_t) x] * amp - 0.5f, mid - mn[(size_t) x] * amp + 0.5f);

    auto prm = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const float w = (float) getWidth();

    if (isFoley)
    {
        const float x = prm ("foleyStart") * w;
        g.setColour (gfui::sun);
        g.drawVerticalLine ((int) x, b.getY() + 4, b.getBottom() - 4);
    }
    else if (prm ("mode") > 0.5f)   // Chop-Modus: die tatsaechlichen Slices anzeigen (auch bei Autochop)
    {
        std::vector<float> bounds;
        proc.getSliceBoundaries (bounds);
        g.setFont (juce::FontOptions (11.0f));
        for (size_t i = 0; i < bounds.size(); ++i)
        {
            const float x = w * bounds[i];
            g.setColour (gfui::sakura.brighter (0.4f).withAlpha (0.8f));
            g.drawVerticalLine ((int) x, b.getY() + 4, b.getBottom() - 4);
            g.setColour (gfui::cream);
            g.drawText (juce::String ((int) i + 1), (int) x + 3, (int) b.getBottom() - 18, 24, 14, juce::Justification::left);
        }
    }
    else                            // Granular: Position + Spray-Bereich
    {
        const float pos = prm ("pos"), spray = prm ("spray");
        g.setColour (gfui::mint.withAlpha (0.14f));
        const float a = juce::jmax (0.0f, pos - spray * 0.5f) * w, c = juce::jmin (1.0f, pos + spray * 0.5f) * w;
        g.fillRect (a, b.getY() + 2, c - a, b.getHeight() - 4);
        g.setColour (gfui::sun);
        g.drawVerticalLine ((int) (pos * w), b.getY() + 4, b.getBottom() - 4);
    }

    g.setColour (gfui::cream.withAlpha (0.8f));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (data->name, 10, 6, getWidth() - 100, 18, juce::Justification::left);
}

//==============================================================================
GrainForgeEditor::GrainForgeEditor (GrainForgeProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    auto& s = p.apvts;

    setLookAndFeel (&laf);

    // ---- Sample ----
    grainTab.addFixed (new WaveView (p, false), 210);
    grainTab.addPanel (new ParamPanel (s, "Grain Engine", { "mix", "pos", "size", "dens", "spray", "pitch", "pspray", "shape", "rev", "scan", "width" }));
    chopTab.addFixed (new WaveView (p, false), 210);
    chopTab.addPanel (new ParamPanel (s, "Chop Engine", { "chops", "autoChop", "autoChopMode", "autoChopAmount", "oneshot", "att", "dec", "sus", "rel" }));
    grainTab.addPanel (new ParamPanel (s, "Cloud Motion / Stereo", { "cloudDistribution", "cloudJitter", "cloudDrift", "cloudSpread" }));
    grainTab.addPanel (new ParamPanel (s, "Envelope", { "att", "dec", "sus", "rel" }));
    grainTab.addPanel (new ParamPanel (s, "Key Tracking / Timing", { "keyTrack", "rootNote", "keyAmt", "bendRange", "sampleBpm", "stretchOn", "stretch" }));
    chopTab.addPanel (new ParamPanel (s, "Key Tracking", { "chopKeyMode", "keyTrack", "rootNote", "keyAmt", "bendRange", "sampleBpm" }));

    // ---- Dynamisches Effect Rack: Plus-Menue blendet Module ein/aus ----
    auto* addEffect = new juce::TextButton ("+ Add Effect");
    effectsTab.addFixed (addEffect, 42);
    addEffect->onClick = [this] { showEffectMenu(); };

    effectsTab.addFixed (new OttControlStrip (p, s), 70);
    effectsTab.addPanel (new ParamPanel (s, "Compressor / OTT Style", { "compOn", "compMode", "compThreshold", "compRatio", "compAttack", "compRelease", "compMakeup", "compDepth", "compTime", "compGain" }));
    effectsTab.addPanel (new ParamPanel (s, "Simple EQ", { "eqOn", "eqLow", "eqMid", "eqHigh", "eqGain" }));
    effectsTab.addPanel (new ParamPanel (s, "Stutter", { "stutterOn", "stutterTime", "stutterMix", "stutterGain" }));
    effectsTab.addPanel (new ParamPanel (s, "Distortion / Saturation", { "distOn", "distType", "distDrive", "distTone", "distOut", "distMix", "distGain" }));
    effectsTab.addPanel (new ParamPanel (s, "Bitcrusher", { "crushOn", "crushBits", "crushRate", "crushLossy", "crushMix", "crushGain" }));
    effectsTab.addPanel (new ParamPanel (s, "Spectral", { "specOn", "specGate", "specReduce", "specSmear", "specShift", "specMix", "specGain" }));
    effectsTab.addPanel (new ParamPanel (s, "Phaser", { "phOn", "phRate", "phDepth", "phCentre", "phFb", "phMix", "phGain" }));
    effectsTab.addPanel (new ParamPanel (s, "Flanger", { "flOn", "flRate", "flDepth", "flDelay", "flFb", "flMix", "flGain" }));
    effectsTab.addPanel (new ParamPanel (s, "Delay", { "dlOn", "dlTime", "dlFb", "dlPing", "dlPitch", "dlFormant", "dlMix", "dlGain" }));
    effectsTab.addPanel (new ParamPanel (s, "Reverb", { "rvOn", "rvRoom", "rvSize", "rvDecay", "rvDamp", "rvPre", "rvMix", "rvGain" }));

    // Panel-Visibility folgt den gespeicherten On-Parametern; Rack-Index 0 ist die Plus-Leiste.
    const char* effectOnIds[] = { "compOn", "eqOn", "stutterOn", "distOn", "crushOn", "specOn", "phOn", "flOn", "dlOn", "rvOn" };
    for (int i = 0; i < 10; ++i)
    {
        auto* on = s.getRawParameterValue (effectOnIds[i]);
        effectsTab.setEntryVisible (i + 2, on != nullptr && on->load() > 0.5f);
    }

    effectsTab.setEntryVisible (1, s.getRawParameterValue ("compOn") != nullptr && s.getRawParameterValue ("compOn")->load() > 0.5f);

    // Folgt dem Parameter auch bei Preset laden, "Initial Preset" und Host-Automation (vorher blieben aktive Effekte versteckt)
    for (int i = 0; i < 10; ++i)
        if (auto* par = s.getParameter (effectOnIds[i]))
            visibilityAttachments.push_back (std::make_unique<juce::ParameterAttachment> (*par, [this, i] (float v)
            {
                const bool on = v > 0.5f;
                effectsTab.setEntryVisible (i + 2, on);
                if (i == 0) effectsTab.setEntryVisible (1, on);
                if (getWidth() > 0) resized();
            }));

    // ---- Texture ----
    textureTab.addFixed (new WaveView (p, true), 150);
    textureTab.addPanel (new ParamPanel (s, "Foley", { "foleyLvl", "foleyPitch", "foleyKey", "foleyStart" }));
    textureTab.addPanel (new ParamPanel (s, "Texture Envelope", { "att", "dec", "sus", "rel" }));
    textureTab.addPanel (new ParamPanel (s, "Noise", { "noiseType", "noiseLvl", "noiseTone" }));

    // ---- Mod / Misc ----
    // Bis zu 12 LFOs: sechs sind sichtbar, weitere werden per Plus-Schaltflaeche eingeblendet.
    for (int i = 1; i <= 12; ++i)
    {
        const auto prefix = "l" + juce::String (i);
        modTab.addPanel (new ParamPanel (s, "LFO " + juce::String (i),
            { prefix + "Shape", prefix + "Rate", prefix + "Amt", prefix + "Dest" }));
        if (i > 6) modTab.setEntryVisible (i - 1, false);
    }
    addLfoButton = dynamic_cast<juce::TextButton*> (modTab.addFixed (new juce::TextButton ("+ Add LFO"), 34));
    addLfoButton->onClick = [this] { showLfosUpTo (visibleLfoCount + 1); };
    modTab.addPanel (new ParamPanel (s, "Misc", { "master", "vel" }));

    // Aktive LFOs 7-12 (aus Projekt/Preset) duerfen nie versteckt sein; spaeter geladene Presets blenden sie ein.
    {
        int needed = 6;
        for (int k = 12; k > 6; --k)
        {
            auto* dest = s.getRawParameterValue ("l" + juce::String (k) + "Dest");
            auto* amt  = s.getRawParameterValue ("l" + juce::String (k) + "Amt");
            if ((dest != nullptr && dest->load() > 0.5f) || (amt != nullptr && std::abs (amt->load()) > 0.0001f))
            {
                needed = k;
                break;
            }
        }
        showLfosUpTo (needed);
        for (int k = 7; k <= 12; ++k)
            if (auto* par = s.getParameter ("l" + juce::String (k) + "Dest"))
                visibilityAttachments.push_back (std::make_unique<juce::ParameterAttachment> (*par, [this, k] (float v)
                {
                    if (v > 0.5f) showLfosUpTo (k);
                }));
    }

    // ---- Filter ----
    filterTab.addPanel (new ParamPanel (s, "Filter 1", { "f1On", "f1Type", "f1Cut", "f1Res" }));
    filterTab.addPanel (new ParamPanel (s, "Filter 2", { "f2On", "f2Type", "f2Cut", "f2Res" }));
    filterTab.addPanel (new ParamPanel (s, "Routing", { "fRoute" }));

    const char* names[6] = { "Grain", "Chop", "Effects", "Texture", "LFOs / Misc", "Filter" };
    for (int i = 0; i < 6; ++i)
    {
        vp[i].setViewedComponent (stacks[i], false);
        vp[i].setScrollBarsShown (true, false);
        tabs.addTab (names[i], juce::Colours::transparentBlack, &vp[i], false);
    }
    // Layer Mixer als zusaetzlicher, siebter Tab (bestehende Tabs/Indizes bleiben unveraendert)
    layerMixer = std::make_unique<LayerMixerComponent> (proc);
    tabs.addTab ("Layers", juce::Colours::transparentBlack, layerMixer.get(), false);

    tabs.setTabBarDepth (36);
    tabs.setOutline (0);
    tabs.setIndent (0);
    tabs.setColour (juce::TabbedComponent::outlineColourId, juce::Colours::transparentBlack);
    tabs.setColour (juce::TabbedComponent::backgroundColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (tabs);

    // Nur die Tabs "Grain" und "Chop" schalten die Engine um - alle anderen Tabs lassen den Modus unveraendert
    modeAttachment = std::make_unique<juce::ParameterAttachment> (*s.getParameter ("mode"), [this] (float v)
    {
        if (tabs.getCurrentTabIndex() <= 1)
            tabs.setCurrentTabIndex (v > 0.5f ? 1 : 0, false);
    });
    tabs.onTabChanged = [this] (int index)
    {
        if (index <= 1 && modeAttachment != nullptr)
            modeAttachment->setValueAsCompleteGesture (index == 1 ? 1.0f : 0.0f);
    };
    tabs.setCurrentTabIndex (p.apvts.getRawParameterValue ("mode")->load() > 0.5f ? 1 : 0, false);

    addAndMakeVisible (initialPresetButton);
    addAndMakeVisible (savePresetButton);
    addAndMakeVisible (loadPresetButton);
    initialPresetButton.setTooltip ("Alle Parameter auf die GrainForge-Startwerte zuruecksetzen");
    initialPresetButton.onClick = [this] { proc.loadInitialPreset(); };

    auto presetDir = []
    {
        auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GrainForge").getChildFile ("Presets");
        dir.createDirectory();
        return dir;
    };
    savePresetButton.onClick = [this, presetDir]
    {
        presetChooser = std::make_unique<juce::FileChooser> ("Save GrainForge Preset", presetDir(), "*.gfpreset");
        juce::Component::SafePointer<GrainForgeEditor> safe (this);
        presetChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                        | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe] (const juce::FileChooser& fc)
            {
                auto file = fc.getResult();
                if (safe != nullptr && file != juce::File())
                {
                    if (file.getFileExtension().isEmpty()) file = file.withFileExtension ("gfpreset");
                    if (! safe->proc.savePreset (file))
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "GrainForge",
                            "Das Preset konnte nicht gespeichert werden:\n" + file.getFullPathName());
                }
            });
    };
    loadPresetButton.onClick = [this, presetDir]
    {
        presetChooser = std::make_unique<juce::FileChooser> ("Load GrainForge Preset", presetDir(), "*.gfpreset");
        juce::Component::SafePointer<GrainForgeEditor> safe (this);
        presetChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe] (const juce::FileChooser& fc)
            {
                const auto file = fc.getResult();
                if (safe != nullptr && file.existsAsFile() && ! safe->proc.loadPreset (file))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "GrainForge",
                        "Das ist kein gueltiges GrainForge-Preset:\n" + file.getFullPathName());
            });
    };

    sendLookAndFeelChange();   // Farben auch an Komponenten, die erst spaeter eingehaengt wurden

    setResizeLimits (760, 480, 1500, 1100);
    setResizable (true, true);
    setSize (1120, 760);
}

GrainForgeEditor::~GrainForgeEditor()
{
    tabs.clearTabs();          // Mixer vor dem LookAndFeel-Abbau aus dem Tab-Container loesen
    layerMixer.reset();
    setLookAndFeel (nullptr);
}

void GrainForgeEditor::showLfosUpTo (int count)
{
    count = juce::jlimit (6, 12, count);
    if (count <= visibleLfoCount) return;
    for (int i = visibleLfoCount; i < count; ++i)
        modTab.setEntryVisible (i, true);     // Eintrag i == LFO (i + 1)
    visibleLfoCount = count;
    if (addLfoButton != nullptr)
        addLfoButton->setButtonText (visibleLfoCount < 12 ? "+ Add LFO" : "12 LFOs Active");
    if (getWidth() > 0) resized();
}

void GrainForgeEditor::showEffectMenu()
{
    auto& state = proc.apvts;
    struct EffectChoice { const char* name; const char* onId; };
    static const EffectChoice choices[] =
    {
        { "Compressor / OTT", "compOn" }, { "EQ", "eqOn" }, { "Stutter", "stutterOn" },
        { "Distortion", "distOn" }, { "Bitcrusher", "crushOn" }, { "Spectral", "specOn" },
        { "Phaser", "phOn" }, { "Flanger", "flOn" }, { "Delay", "dlOn" }, { "Reverb", "rvOn" }
    };

    juce::PopupMenu menu;
    for (int i = 0; i < 10; ++i)
    {
        const auto id = juce::String (choices[i].onId);
        auto* value = state.getRawParameterValue (id);
        const bool active = value != nullptr && value->load() > 0.5f;
        menu.addItem (i + 1, choices[i].name, true, active);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
        [this] (int result)
        {
            if (result <= 0 || result > 10) return;
            static const char* ids[] = { "compOn", "eqOn", "stutterOn", "distOn", "crushOn",
                                         "specOn", "phOn", "flOn", "dlOn", "rvOn" };
            const int index = result - 1;
            auto* raw = proc.apvts.getRawParameterValue (ids[index]);
            const bool wasActive = raw != nullptr && raw->load() > 0.5f;
            if (auto* parameter = proc.apvts.getParameter (ids[index]))
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost (wasActive ? 0.0f : 1.0f);
                parameter->endChangeGesture();
            }
            // Die Sichtbarkeit des Panels folgt dem Parameter (siehe visibilityAttachments im Konstruktor).
        });
}

void GrainForgeEditor::paint (juce::Graphics& g)
{
    const int w = getWidth(), h = getHeight();
    if (backdrop.getWidth() != w || backdrop.getHeight() != h)
    {
        backdrop = juce::Image (juce::Image::ARGB, juce::jmax (1, w), juce::jmax (1, h), true);
        juce::Graphics b (backdrop);
        const float fw = (float) w, fh = (float) h;

        // Ruhiges Papier: fast einfarbig, nur ein Hauch Verlauf
        b.setGradientFill (juce::ColourGradient (juce::Colour (0xfff4f0e6), 0.0f, 0.0f,
                                                 juce::Colour (0xffebe5d6), fw, fh, false));
        b.fillAll();

        // Sehr feines, deterministisches Papierkorn
        for (int i = 0; i < 360; ++i)
        {
            const float px = std::fmod (i * 73.17f, fw);
            const float py = std::fmod (i * 37.91f, fh);
            b.setColour (juce::Colour (0xff8c8068).withAlpha ((i % 3 == 0) ? 0.035f : 0.018f));
            b.fillEllipse (px, py, 1.0f + (float) (i % 2), 1.0f + (float) (i % 2));
        }

        // Kopfleiste: nur eine feine Linie
        b.setColour (gfui::line);
        b.fillRect (0.0f, 47.0f, fw, 1.0f);
    }
    g.drawImageAt (backdrop, 0, 0);

    // Wortmarke: klein geschrieben, leicht, mit kleinem Moos-Punkt
    g.setColour (gfui::ink);
    g.setFont (juce::FontOptions (24.0f, juce::Font::plain).withKerningFactor (0.04f));
    g.drawText ("grainforge", 20, 7, 160, 32, juce::Justification::left);
    g.setColour (gfui::leaf);
    g.fillEllipse (151.0f, 28.0f, 6.0f, 6.0f);
    g.setColour (gfui::ink.withAlpha (0.45f));
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("v" + juce::String (JucePlugin_VersionString), 164, 18, 80, 16, juce::Justification::left);
}

void GrainForgeEditor::resized()
{
    initialPresetButton.setBounds (getWidth() - 350, 11, 108, 26);
    savePresetButton.setBounds (getWidth() - 236, 11, 108, 26);
    loadPresetButton.setBounds (getWidth() - 122, 11, 108, 26);
    tabs.setBounds (0, 52, getWidth(), getHeight() - 52);
    const int w = getWidth() - 12 - vp[0].getScrollBarThickness();
    for (auto* st : stacks)
        st->setSize (w, st->layoutFor (w));
}

//==============================================================================
NatureLAF::NatureLAF()
{
    using namespace gfui;
    setColour (juce::ResizableWindow::backgroundColourId, cream);
    setColour (juce::Slider::textBoxTextColourId, ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, sakura.withAlpha (0.4f));
    setColour (juce::Slider::rotarySliderFillColourId, leaf);
    setColour (juce::Label::textColourId, ink);
    setColour (juce::TextEditor::backgroundColourId, cream);
    setColour (juce::TextEditor::textColourId, ink);
    setColour (juce::TextEditor::outlineColourId, line);
    setColour (juce::TextEditor::focusedOutlineColourId, leaf);
    setColour (juce::CaretComponent::caretColourId, ink);
    setColour (juce::ComboBox::backgroundColourId, card);
    setColour (juce::ComboBox::textColourId, ink);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::ComboBox::arrowColourId, ink);
    setColour (juce::TextButton::buttonColourId, card);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, ink);
    setColour (juce::PopupMenu::backgroundColourId, card);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, mint);
    setColour (juce::PopupMenu::highlightedTextColourId, ink);
    setColour (juce::ToggleButton::textColourId, ink);
    setColour (juce::ToggleButton::tickColourId, leaf);
    setColour (juce::ScrollBar::thumbColourId, leaf);
    setColour (juce::AlertWindow::backgroundColourId, cream);
    setColour (juce::AlertWindow::textColourId, ink);
}

void NatureLAF::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    using namespace gfui;
    const float d = (float) juce::jmin (w, h) - 12.0f;
    const auto c = juce::Rectangle<float> ((float) x + (float) w * 0.5f - d * 0.5f, (float) y + (float) h * 0.5f - d * 0.5f, d, d);
    const auto fill = s.findColour (juce::Slider::rotarySliderFillColourId);
    const float ang = a0 + pos * (a1 - a0);

    // Duenne Bahn + Wertbogen (bipolar: vom Nullpunkt aus)
    const auto ring = c.reduced (1.5f);
    juce::Path track; track.addCentredArc (ring.getCentreX(), ring.getCentreY(), ring.getWidth() * 0.5f, ring.getHeight() * 0.5f, 0.0f, a0, a1, true);
    g.setColour (ink.withAlpha (0.12f));
    g.strokePath (track, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const double mn = s.getMinimum(), mx = s.getMaximum();
    const float zero = (mn < 0.0 && mx > 0.0) ? a0 + (float) ((0.0 - mn) / (mx - mn)) * (a1 - a0) : a0;
    juce::Path val; val.addCentredArc (ring.getCentreX(), ring.getCentreY(), ring.getWidth() * 0.5f, ring.getHeight() * 0.5f, 0.0f,
                                       juce::jmin (zero, ang), juce::jmax (zero, ang), true);
    g.setColour (fill);
    g.strokePath (val, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Knopf: flache helle Scheibe mit feiner Linie, ein einzelner Zeiger
    const auto k = c.reduced (8.0f);
    g.setColour (card);
    g.fillEllipse (k);
    g.setColour (ink.withAlpha (0.28f));
    g.drawEllipse (k, 1.0f);

    const float r = k.getWidth() * 0.5f;
    const auto cx = k.getCentreX(), cy = k.getCentreY();
    g.setColour (ink.withAlpha (0.85f));
    g.drawLine (cx + std::sin (ang) * r * 0.35f, cy - std::cos (ang) * r * 0.35f,
                cx + std::sin (ang) * (r - 4.0f), cy - std::cos (ang) * (r - 4.0f), 1.8f);
}

void NatureLAF::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool hl, bool)
{
    using namespace gfui;
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const float ph = 18.0f, pw = 34.0f;
    auto pill = juce::Rectangle<float> (r.getX() + 2.0f, r.getCentreY() - ph * 0.5f, pw, ph);
    const bool on = b.getToggleState();
    g.setColour (on ? b.findColour (juce::ToggleButton::tickColourId) : ink.withAlpha (0.10f));
    g.fillRoundedRectangle (pill, ph * 0.5f);
    g.setColour (on ? b.findColour (juce::ToggleButton::tickColourId) : (hl ? sakura : ink.withAlpha (0.3f)));
    g.drawRoundedRectangle (pill.reduced (0.5f), ph * 0.5f, 1.0f);
    const float kx = on ? pill.getRight() - ph * 0.5f : pill.getX() + ph * 0.5f;
    g.setColour (on ? card : ink.withAlpha (0.55f));
    g.fillEllipse (kx - 5.5f, pill.getCentreY() - 5.5f, 11.0f, 11.0f);
    g.setColour (ink);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (b.getButtonText(), (int) pill.getRight() + 8, 0, b.getWidth() - (int) pill.getRight() - 8, b.getHeight(), juce::Justification::centredLeft);
}

void NatureLAF::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hl, bool down)
{
    using namespace gfui;
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (down ? mint.withAlpha (0.6f) : hl ? ink.withAlpha (0.05f) : card);
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (hl ? sakura : line);
    g.drawRoundedRectangle (r, 7.0f, 1.0f);
}

void NatureLAF::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& cb)
{
    using namespace gfui;
    auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (1.0f);
    g.setColour (card);  g.fillRoundedRectangle (r, 7.0f);
    g.setColour (cb.hasKeyboardFocus (true) ? leaf : line);
    g.drawRoundedRectangle (r, 7.0f, 1.0f);
    juce::Path arrow;
    const float ax = (float) w - 15.0f, ay = (float) h * 0.5f;
    arrow.startNewSubPath (ax - 4.0f, ay - 2.0f);
    arrow.lineTo (ax, ay + 2.5f);
    arrow.lineTo (ax + 4.0f, ay - 2.0f);
    g.setColour (ink.withAlpha (0.6f));
    g.strokePath (arrow, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void NatureLAF::positionComboBoxText (juce::ComboBox& cb, juce::Label& l)
{
    l.setBounds (10, 2, cb.getWidth() - 32, cb.getHeight() - 4);
    l.setFont (juce::FontOptions (13.0f));
}

void NatureLAF::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (gfui::card);
    g.setColour (gfui::line);
    g.drawRect (0, 0, w, h, 1);
}

void NatureLAF::drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool hl, bool)
{
    using namespace gfui;
    auto r = b.getLocalBounds().toFloat();
    const bool front = b.isFrontTab();
    // Nur Text, aktiver Tab mit feiner Moos-Linie darunter
    g.setColour (front ? ink : ink.withAlpha (hl ? 0.8f : 0.5f));
    g.setFont (juce::FontOptions (14.0f, front ? juce::Font::bold : juce::Font::plain));
    g.drawText (b.getButtonText(), r.toNearestInt(), juce::Justification::centred);
    if (front)
    {
        g.setColour (leaf);
        g.fillRoundedRectangle (r.getX() + 14.0f, r.getBottom() - 4.0f, r.getWidth() - 28.0f, 2.0f, 1.0f);
    }
}

void NatureLAF::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int ts, int tsz, bool over, bool)
{
    using namespace gfui;
    auto thumb = vertical ? juce::Rectangle<float> ((float) x + 4.0f, (float) (y + ts), (float) w - 8.0f, (float) tsz)
                          : juce::Rectangle<float> ((float) (x + ts), (float) y + 4.0f, (float) tsz, (float) h - 8.0f);
    g.setColour (over ? leaf : leaf.withAlpha (0.45f));
    g.fillRoundedRectangle (thumb, thumb.getWidth() * 0.5f);
}
