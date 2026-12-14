#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Components.h"
#include "PluginProcessor.h"

// Test editor for the Vector Core. It is a working harness, not the final GUI:
// it exists to exercise the morph field, routes, puck motion and state saving.
class VectorTestEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit VectorTestEditor (VectorTestProcessor&);
    ~VectorTestEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void syncControlsFromState();
    void recordPath (const vc::Telemetry& t);
    void focusOn (int param);
    void savePreset();
    void loadPreset();
    juce::File presetsFolder() const;

    VectorTestProcessor& proc;
    ui::XYPad pad;
    ui::ReadoutPanel readout;
    ui::MsegEditor msegEditor;
    juce::OwnedArray<ui::ModKnob> knobs;
    std::unique_ptr<ui::ModKnob> inGainKnob, outGainKnob;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::OwnedArray<ui::SourceMeter> meters;
    juce::OwnedArray<juce::Slider> macroSliders;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> macroAttachments;

    juce::ComboBox modeBox, motionBox;
    juce::TextButton recordButton { "Record path" }, demoButton { "Load demo" }, resetButton { "Reset" },
                     savePresetButton { "Save preset" }, loadPresetButton { "Load preset" }, helpButton { "?" };
    juce::Label editLabel, infoLabel;

    // Path recording (message thread): samples the host puck position each
    // timer tick over one pass of pathBeats, then hands the path to the core.
    bool recording = false, recordArmed = false;
    double recordStartPpq = 0.0;
    std::vector<juce::Point<float>> recorded;
    std::vector<double> recordedPhase;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VectorTestEditor)
};
