#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "vcdsp/TestEngine.h"
#include "Components.h"

// Host-facing parameters are only the puck position and the 16 macros: every
// DSP setting lives in the morph snapshots, so automation drives the XY field.
class VectorTestProcessor : public juce::AudioProcessor, public ui::Host
{
public:
    VectorTestProcessor();
    ~VectorTestProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- for the editor (message thread) ----
    vcdsp::TestEngine& getEngine() noexcept { return engine; }
    vc::VectorCore& core() noexcept override { return engine.vector(); }
    juce::AudioProcessorValueTreeState& params() noexcept override { return apvts; }
    vcdsp::Meters& meters() noexcept override { return engine.meters(); }
    // Serialises edits to the core's editable state between the editor and
    // host state calls (which some hosts make off the message thread).
    juce::CriticalSection& stateLock() noexcept override { return editLock; }

    static juce::String macroId (int i) { return "macro" + juce::String (i + 1); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    vcdsp::TestEngine engine;
    juce::AudioProcessorValueTreeState apvts;
    juce::CriticalSection editLock;

    std::atomic<float>* xParam = nullptr;
    std::atomic<float>* yParam = nullptr;
    std::array<std::atomic<float>*, vc::kNumMacros> macroParams {};

    bool midiGate = false;
    float midiVelocity = 0.0f, modWheel = 0.0f;
    int notesHeld = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VectorTestProcessor)
};
