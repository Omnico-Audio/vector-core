#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Shell.h"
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

// The back page's sound controls: the cell grid, the live curve, and the
// selected cell's settings.
class ApepSound : public juce::Component
{
public:
    explicit ApepSound (ApepProcessor&);
    void update (const vc::Telemetry&);
    void resized() override;
    void selectCell (int cell);
    std::function<void (ui::KnobPage&)> onNewPage;   // hook up a freshly built page
    int selectedCell() const noexcept { return grid.selected; }
private:
    ApepProcessor& proc;
    CellGrid grid;
    CurveView curveView;
    std::unique_ptr<ui::KnobPage> cellPage;
};

class ApepEditor : public ui::Shell
{
public:
    explicit ApepEditor (ApepProcessor&);
private:
    juce::String silentReasonFor (int param) override;
    void updateSound (const vc::Telemetry& t) override { sound.update (t); }
    void editNodeChanged() override { sound.repaint(); }
    void paintCoils (juce::Graphics&, juce::Rectangle<float>, const vc::Telemetry&);

    ApepProcessor& proc;
    ApepSound sound;
    std::unique_ptr<ui::KnobPage> masterPage;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ApepEditor)
};
