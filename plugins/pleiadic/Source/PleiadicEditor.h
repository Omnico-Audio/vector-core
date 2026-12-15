#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Components.h"
#include "PleiadicProcessor.h"

// Drawn over the XY pad: ghost pucks (where your path was, beats ago) and, in
// buffer-map mode, the map's axes.
class GhostOverlay : public juce::Component
{
public:
    explicit GhostOverlay (PleiadicProcessor& p) : proc (p) { setInterceptsMouseClicks (false, false); }
    void update (const vc::Telemetry& t) { last = t; repaint(); }
    void paint (juce::Graphics&) override;
private:
    PleiadicProcessor& proc;
    vc::Telemetry last;
};

// The newest decisions, oldest on the left: what each event chose.
class DecisionStrip : public juce::Component
{
public:
    explicit DecisionStrip (PleiadicProcessor& p) : proc (p) {}
    void update() { repaint(); }
    void paint (juce::Graphics&) override;
private:
    PleiadicProcessor& proc;
};

// The recent past as a timeline: what the current event is playing, and how
// far back scramble (or the buffer map) can reach.
class BufferView : public juce::Component
{
public:
    explicit BufferView (PleiadicProcessor& p) : proc (p) {}
    void update (const vc::Telemetry& t) { last = t; repaint(); }
    void paint (juce::Graphics&) override;
private:
    PleiadicProcessor& proc;
    vc::Telemetry last;
    float shownBack = 0, shownLen = 0, glow = 0;
};

class PleiadicEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PleiadicEditor (PleiadicProcessor&);
    ~PleiadicEditor() override;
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

    PleiadicProcessor& proc;
    ui::XYPad pad;
    GhostOverlay ghosts;
    ui::ReadoutPanel readout;
    ui::PathRecorder recorder;
    DecisionStrip strip;
    BufferView buffer;
    ui::MsegEditor msegEditor;
    std::unique_ptr<ui::KnobPage> glitchPage, motionPage, fxPage, gearsPage;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    std::unique_ptr<ui::ModKnob> inGainKnob, outGainKnob, entropyKnob;
    juce::OwnedArray<ui::SourceMeter> meters;
    juce::OwnedArray<juce::Slider> macroSliders;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> macroAttachments;
    juce::ComboBox modeBox, motionBox;
    juce::TextButton recordButton { "Record path" }, demoButton { "Corners demo" }, resetButton { "Init" },
                     savePresetButton { "Save preset" }, loadPresetButton { "Load preset" }, helpButton { "?" };
    juce::Label editLabel, infoLabel;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PleiadicEditor)
};
