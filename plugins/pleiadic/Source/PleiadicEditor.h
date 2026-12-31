#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Shell.h"
#include "PleiadicProcessor.h"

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

// The back page's sound controls: what is happening now, then the glitch,
// motion and effect settings in tabs.
class PleiadicSound : public juce::Component
{
public:
    explicit PleiadicSound (PleiadicProcessor&);
    void update (const vc::Telemetry&);
    void resized() override;
    std::unique_ptr<ui::KnobPage> glitchPage, motionPage, fxPage;
private:
    DecisionStrip strip;
    BufferView buffer;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
};

class PleiadicEditor : public ui::Shell
{
public:
    explicit PleiadicEditor (PleiadicProcessor&);
private:
    juce::String silentReasonFor (int param) override;
    void updateSound (const vc::Telemetry& t) override { sound.update (t); }
    void paintStars (juce::Graphics&, juce::Rectangle<float>, const vc::Telemetry&);
    void paintGhosts (juce::Graphics&, juce::Rectangle<float>, const vc::Telemetry&);

    PleiadicProcessor& proc;
    PleiadicSound sound;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PleiadicEditor)
};
