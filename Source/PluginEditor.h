#pragma once
#include "PluginProcessor.h"

//==============================================================================
// Farbpalette: Hypha/Botanica-inspiriert - Papier, Moosgruen, Erdbraun. Bewusst ruhig und schlicht.
// (Die Namen bleiben aus Kompatibilitaetsgruenden gleich, nur die Farbwerte sind neu.)
namespace gfui
{
    const juce::Colour ink    { 0xff3d3226 };   // Text / Konturen (dunkles Erdbraun)
    const juce::Colour cream  { 0xfff2eee3 };   // Papier
    const juce::Colour leaf   { 0xff5f7a45 };   // Hauptakzent (Moos)
    const juce::Colour sakura { 0xffa98562 };   // Hover / zweiter Akzent (helles Braun)
    const juce::Colour sun    { 0xfff2eee3 };   // Marker in der Waveform (Papierweiss)
    const juce::Colour amber  { 0xff9a6b3c };   // Tempo-Sync aktiv (Braun)
    const juce::Colour teal   { 0xff7d8a52 };   // LFO-Verbindung (Olive)
    const juce::Colour pond   { 0xff2a3326 };   // Waveform-Hintergrund (dunkles Waldgruen)
    const juce::Colour mint   { 0xffc9d4ab };   // Waveform-Linie / Auswahl (helles Moos)
    const juce::Colour card   { 0xfffaf8f2 };   // Panel-Flaeche
    const juce::Colour line   { 0xffd6cfbd };   // feine Linien
}

// Flacher, ruhiger Look: duenne Linien, wenig Farbe
class NatureLAF : public juce::LookAndFeel_V4
{
public:
    NatureLAF();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float startAngle, float endAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool isDown, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    void drawTabButton (juce::TabBarButton&, juce::Graphics&, bool highlighted, bool down) override;
    void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics&, int, int) override {}
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return juce::Font (juce::FontOptions (13.0f, juce::Font::bold)); }
};

//==============================================================================
// Bedienfeld, das seine Regler automatisch aus Parameter-IDs aufbaut
class ParamPanel : public juce::Component
{
public:
    ParamPanel (juce::AudioProcessorValueTreeState& state, const juce::String& title, std::vector<juce::String> ids);
    int heightForWidth (int w) { return layoutFor (w, false); }
    void paint (juce::Graphics&) override;
    void resized() override { layoutFor (getWidth(), true); }

private:
    struct Item { int kind = 0; std::unique_ptr<juce::Component> comp; std::unique_ptr<juce::Label> label; };
    int layoutFor (int width, bool apply);

    juce::String title;
    std::vector<Item> items;
    std::vector<std::shared_ptr<void>> attachments;   // vor den Komponenten zerstoert (Reihenfolge!)
};

//==============================================================================
// Waveform-Anzeige mit Drag&Drop fuer Samples / One-Shots / Foley
class WaveView : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    WaveView (GrainForgeProcessor& p, bool foley);
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }

private:
    void timerCallback() override;
    void rebuildPeaks();

    GrainForgeProcessor& proc;
    bool isFoley, dragOver = false;
    juce::TextButton loadBtn { "Load..." };
    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<const SampleData> data;
    std::vector<float> mn, mx;
    int cachedW = 0;
    std::array<float, 10> lastKey {};
    const SampleData* lastData = nullptr;
    bool lastLoading = false;
};

//==============================================================================
class StackTab : public juce::Component
{
public:
    ParamPanel* addPanel (ParamPanel* p) { owned.add (p); addAndMakeVisible (p); entries.push_back ({ p, p, 0, true }); return p; }
    juce::Component* addFixed (juce::Component* c, int h) { owned.add (c); addAndMakeVisible (c); entries.push_back ({ c, nullptr, h, true }); return c; }
    void setEntryVisible (int index, bool shouldShow) { if (juce::isPositiveAndBelow (index, (int) entries.size())) { entries[(size_t) index].visible = shouldShow; entries[(size_t) index].c->setVisible (shouldShow); } }
    int layoutFor (int w)
    {
        int y = 8;
        for (auto& e : entries)
        {
            if (! e.visible) { e.c->setBounds (0, 0, 0, 0); continue; }
            const int h = e.panel != nullptr ? e.panel->heightForWidth (w - 16) : e.h;
            e.c->setBounds (8, y, w - 16, h);
            y += h + 8;
        }
        return y;
    }
private:
    struct Entry { juce::Component* c; ParamPanel* panel; int h; bool visible; };
    juce::OwnedArray<juce::Component> owned;
    std::vector<Entry> entries;
};

class LayerMixerComponent;   // LayerMixer.h

//==============================================================================
class GrainForgeEditor : public juce::AudioProcessorEditor
{
public:
    explicit GrainForgeEditor (GrainForgeProcessor&);
    ~GrainForgeEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Image backdrop;
    GrainForgeProcessor& proc;
    NatureLAF laf;
    class EngineTabs final : public juce::TabbedComponent
    {
    public:
        EngineTabs() : juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop) {}
        std::function<void (int)> onTabChanged;
    private:
        void currentTabChanged (int index, const juce::String&) override
        {
            if (onTabChanged) onTabChanged (index);
        }
    };
    EngineTabs tabs;
    juce::TextButton initialPresetButton { "Initial Preset" }, savePresetButton { "Save Preset" }, loadPresetButton { "Load Preset" };
    void showEffectMenu();
    std::unique_ptr<juce::FileChooser> presetChooser;
    StackTab grainTab, chopTab, effectsTab, textureTab, modTab, filterTab;
    std::unique_ptr<LayerMixerComponent> layerMixer;   // Tab "Layers"
    juce::Viewport vp[6];
    StackTab* stacks[6] { &grainTab, &chopTab, &effectsTab, &textureTab, &modTab, &filterTab };
    std::unique_ptr<juce::ParameterAttachment> modeAttachment;
    // Halten die Sichtbarkeit der Effekt-/LFO-Panels synchron mit den Parametern (Preset laden, Initial Preset, Automation)
    std::vector<std::unique_ptr<juce::ParameterAttachment>> visibilityAttachments;
    juce::TextButton* addLfoButton = nullptr;
    void showLfosUpTo (int count);
    int visibleLfoCount = 6;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GrainForgeEditor)
};
