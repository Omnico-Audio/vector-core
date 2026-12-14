#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Components.h"
#include "OrreryProcessor.h"

// The 3 x 4 slot grid: click to select a slot, right-click to choose its module.
class SlotGrid : public juce::Component
{
public:
    explicit SlotGrid (OrreryProcessor& p) : proc (p) {}
    void update (const vc::Telemetry& t) { last = t; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void (int lane, int slot)> onSelect;
    int lane = 0, slot = 0;
private:
    juce::Rectangle<float> cell (int l, int s) const;
    OrreryProcessor& proc;
    vc::Telemetry last;
};

// Settings of the selected slot. Shows only the settings the module uses.
class SlotPage : public juce::Component
{
public:
    explicit SlotPage (OrreryProcessor& p);
    void select (int lane, int slot);
    void update (const vc::Telemetry& t);
    void resized() override;
    std::function<void (int)> onFocus;
private:
    void rebuild();
    int storedType() const;
    OrreryProcessor& proc;
    int lane = 0, slot = 0, shownType = -1;
    juce::ComboBox typeBox;
    juce::Label title;
    std::unique_ptr<ui::KnobPage> knobs;
};

class OrreryEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit OrreryEditor (OrreryProcessor&);
    ~OrreryEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void syncControls();
    void focusOn (int param);
    juce::String silentReasonFor (int param);
    void savePreset();
    void loadPreset();
    juce::File presetsFolder() const;

    OrreryProcessor& proc;
    ui::XYPad pad;
    ui::ReadoutPanel readout;
    ui::PathRecorder recorder;
    SlotGrid grid;
    SlotPage slotPage;
    ui::MsegEditor msegEditor;
    std::unique_ptr<ui::KnobPage> lanesPage, gearsPage, pitchPage;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    std::unique_ptr<ui::ModKnob> inGainKnob, outGainKnob;
    juce::OwnedArray<ui::SourceMeter> meters;
    juce::OwnedArray<juce::Slider> macroSliders;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> macroAttachments;
    juce::ComboBox modeBox, motionBox;
    juce::TextButton recordButton { "Record path" }, demoButton { "Orbit demo" }, resetButton { "Init" },
                     savePresetButton { "Save preset" }, loadPresetButton { "Load preset" }, helpButton { "?" };
    juce::Label editLabel, infoLabel;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OrreryEditor)
};
