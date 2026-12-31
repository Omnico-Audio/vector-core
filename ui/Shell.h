#pragma once

#include "Components.h"

// The two-page window every plugin shares.
//
//   Front page   the XY field, as large as the window allows.
//   Back page    the plugin's sound controls on top; the MSEG editor and a set
//                of tabs (small XY field, master, gears, macros, sources) below.
//   Side panel   on both pages: presets, page buttons, Puck X and Y, the
//                plugin's one extra control, dry/wet, readout, in/out gain.
namespace ui
{
    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();
        void drawTabButton (juce::TabBarButton&, juce::Graphics&, bool over, bool down) override;
        void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics&, int, int) override {}
        int getTabButtonBestWidth (juce::TabBarButton&, int tabDepth) override;
    };

    // Large knob for the puck's X or Y: the host parameter, with a dot where
    // the (possibly moving) puck really is.
    class PuckKnob : public juce::Component
    {
    public:
        PuckKnob (Host& h, bool isX);
        void update (const vc::Telemetry& t);
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
    private:
        juce::RangedAudioParameter& param;
        const bool x;
        SourceHandle handle;
        float live = 0.5f, shown = -1.0f, dragStart = 0.0f;
        bool dragging = false;
    };

    // Horizontal version of a ModKnob, used for dry/wet.
    class ModSlider : public ModKnob
    {
    public:
        using ModKnob::ModKnob;
        void paint (juce::Graphics&) override;
    protected:
        float dragAmount (const juce::MouseEvent& e) const override
        { return float (e.getDistanceFromDragStartX()) * 200.0f / juce::jmax (40.0f, float (getWidth())); }
    };

    // Round page button with a drawn icon: 0 = field, 1 = sliders.
    class PageButton : public juce::Button
    {
    public:
        explicit PageButton (int iconIndex) : juce::Button (iconIndex == 0 ? "Front page" : "Back page"), icon (iconIndex)
        { setTooltip (iconIndex == 0 ? "Front page: the XY field" : "Back page: every control"); }
        void paintButton (juce::Graphics&, bool over, bool down) override;
    private:
        int icon;
    };

    // All 16 macros, each with a handle to assign it.
    class MacroPage : public juce::Component
    {
    public:
        explicit MacroPage (Host& h);
        void resized() override;
        void paint (juce::Graphics&) override;
    private:
        juce::OwnedArray<juce::Slider> sliders;
        juce::OwnedArray<SourceHandle> handles;
        juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> attachments;
    };

    // Live meters for the modulation sources, each with a handle to assign it.
    class SourcePage : public juce::Component
    {
    public:
        SourcePage();
        void update (const vc::Telemetry& t) { for (auto* m : meters) m->update (t); }
        void resized() override;
    private:
        juce::OwnedArray<SourceMeter> meters;
        juce::OwnedArray<SourceHandle> handles;
    };

    class Shell : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer
    {
    public:
        struct Setup
        {
            juce::String name, demoName;
            std::function<void()> loadDemo;          // called with the state lock held
            int mix = 0, inGain = 0, outGain = 0;
            int extra = 0;                           // one more control for the side panel
            float soundShare = 0.58f;                // the sound controls' share of the back page
            XYPad::Painter paintBehind, paintOver;
        };

        Shell (juce::AudioProcessor&, Host&, juce::Colour accent, juce::Colour node);
        ~Shell() override;
        void paint (juce::Graphics&) override;
        void resized() override;
        void showPage (int page);                    // 0 = front, 1 = back
        void showLowerTab (int index) { lowerTabs.setCurrentTabIndex (index); }

    protected:
        // The plugin's editor calls these at the end of its constructor.
        void addLowerTab (const juce::String& name, KnobPage& page);   // before start()
        void start (Setup, juce::Component& soundControls);
        void hookKnobs (KnobPage& page);             // focus and "no silent controls"
        void focusOn (int param);

        virtual juce::String silentReasonFor (int param) = 0;
        virtual void updateSound (const vc::Telemetry&) = 0;   // back page visible
        virtual void editNodeChanged() {}                      // the edited snapshot or the whole state changed

    private:
        void timerCallback() override;
        void syncControls();
        void say (const juce::String& text);
        juce::File presetsFolder() const;
        juce::Array<juce::File> userPresets() const;
        juce::StringArray presetNames() const;       // demo, Init, then the user's
        void loadPresetAt (int index);
        void loadText (const std::string& text, const juce::String& name);
        void stepPreset (int by);
        void presetMenu();
        void savePreset();
        void loadFromFile();
        juce::String presetName() const;

        // Set before the look and feel (and everything else) reads the colours.
        struct Theme { Theme (juce::Colour a, juce::Colour n) { Colours::accent = a; Colours::node = n; } };

        Host& host;
        Theme theme;
        Setup setup;
        LookAndFeel lnf;
        juce::TooltipWindow tooltips { this, 600 };
        int page = 0;

        XYPad pad, miniPad;
        PathRecorder recorder;
        ReadoutPanel readout;
        MsegEditor mseg;
        MacroPage macroPage;
        SourcePage sourcePage;
        juce::Component back;
        juce::Component* sound = nullptr;
        std::unique_ptr<KnobPage> gearsPage;         // LFOs linked to the master cycle
        juce::Array<KnobPage*> lowerPages;
        juce::TabbedComponent lowerTabs { juce::TabbedButtonBar::TabsAtTop };

        PageButton frontButton { 0 }, backButton { 1 };
        PuckKnob xKnob, yKnob;
        std::unique_ptr<ModKnob> extraKnob, inKnob, outKnob;
        std::unique_ptr<ModSlider> mixSlider;
        juce::TextButton presetButton, prevButton { "<" }, nextButton { ">" }, saveButton { "Save" };
        juce::ComboBox modeBox, motionBox;
        juce::TextButton recordButton { "Record path" }, helpButton { "?" };
        juce::Label editLabel, statusLabel;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::Rectangle<int> sideArea;
        int noticeTicks = 0;
        juce::String notice;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Shell)
    };
}
