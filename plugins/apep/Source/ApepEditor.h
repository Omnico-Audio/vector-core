#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Components.h"
#include "ApepProcessor.h"

// 3 bands x (transient, body): click a cell to edit it. Each cell shows its live
// level, its blended curve, and whether the grid mode uses it.
class CellGrid : public juce::Component
{
public:
    explicit CellGrid (ApepProcessor& p) : proc (p) {}
    void update (const vc::Telemetry& t) { last = t; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void (int cell)> onSelect;
    int selected = apep::cellIndex (0, 1);
private:
    juce::Rectangle<float> cellBounds (int k) const;
    ApepProcessor& proc;
    vc::Telemetry last;
};

// The selected cell's live transfer curve (curves, morph, drive and bias as the
// morph and modulation set them right now).
class CurveView : public juce::Component
{
public:
    explicit CurveView (ApepProcessor& p) : proc (p) {}
    void update (const vc::Telemetry& t, int cell) { last = t; selected = cell; repaint(); }
    void paint (juce::Graphics&) override;
private:
    ApepProcessor& proc;
    vc::Telemetry last;
    int selected = 1;
};

class ApepEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ApepEditor (ApepProcessor&);
    ~ApepEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void syncControls();
    void selectCell (int cell);
    void focusOn (int param);
    juce::String silentReasonFor (int param);
    void savePreset();
    void loadPreset();
    juce::File presetsFolder() const;

    ApepProcessor& proc;
    ui::XYPad pad;
    ui::ReadoutPanel readout;
    ui::PathRecorder recorder;
    CellGrid grid;
    CurveView curveView;
    ui::MsegEditor msegEditor;
    std::unique_ptr<ui::KnobPage> cellPage, masterPage, gearsPage;
    juce::Component cellHolder;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    std::unique_ptr<ui::ModKnob> inGainKnob, outGainKnob;
    juce::OwnedArray<ui::SourceMeter> meters;
    juce::OwnedArray<juce::Slider> macroSliders;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> macroAttachments;
    juce::ComboBox modeBox, motionBox;
    juce::TextButton recordButton { "Record path" }, demoButton { "Coils demo" }, resetButton { "Init" },
                     savePresetButton { "Save preset" }, loadPresetButton { "Load preset" }, helpButton { "?" };
    juce::Label editLabel, infoLabel;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ApepEditor)
};
