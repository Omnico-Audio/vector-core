#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Shell.h"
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

// The back page's sound controls: the slot grid and the selected slot.
class OrrerySound : public juce::Component
{
public:
    explicit OrrerySound (OrreryProcessor&);
    void update (const vc::Telemetry& t) { grid.update (t); slotPage.update (t); }
    void resized() override;
    SlotGrid grid;
    SlotPage slotPage;
};

class OrreryEditor : public ui::Shell
{
public:
    explicit OrreryEditor (OrreryProcessor&);
private:
    juce::String silentReasonFor (int param) override;
    void updateSound (const vc::Telemetry& t) override { sound.update (t); }
    void editNodeChanged() override { sound.slotPage.select (sound.grid.lane, sound.grid.slot); }
    void paintOrbits (juce::Graphics&, juce::Rectangle<float>, const vc::Telemetry&);

    OrreryProcessor& proc;
    OrrerySound sound;
    std::unique_ptr<ui::KnobPage> lanesPage, pitchPage;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OrreryEditor)
};
