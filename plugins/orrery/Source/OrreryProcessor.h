#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "orrery/OrreryEngine.h"
#include "Components.h"

// ORRERY's host-facing parameters are the puck position and 16 macros; every
// sound setting lives in the morph snapshots, so automation drives the XY field.
class OrreryProcessor : public juce::AudioProcessor, public ui::Host
{
public:
    OrreryProcessor();
    ~OrreryProcessor() override = default;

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
    double getTailLengthSeconds() const override { return 10.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ui::Host
    vc::VectorCore& core() noexcept override { return engine.vector(); }
    juce::CriticalSection& stateLock() noexcept override { return editLock; }
    juce::AudioProcessorValueTreeState& params() noexcept override { return apvts; }
    vcdsp::Meters& meters() noexcept override { return engine.meters(); }
    ui::ParamText describe (int param, float norm) override;

    orrery::OrreryEngine& getEngine() noexcept { return engine; }
    // Which slot a parameter belongs to (lane, slot, setting index; setting -1 = type, 6 = mix), or false.
    bool slotOf (int param, int& lane, int& slot, int& setting) const;

    static juce::String macroId (int i) { return "macro" + juce::String (i + 1); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    orrery::OrreryEngine engine;
    juce::AudioProcessorValueTreeState apvts;
    juce::CriticalSection editLock;
    std::atomic<float>* xParam = nullptr;
    std::atomic<float>* yParam = nullptr;
    std::array<std::atomic<float>*, vc::kNumMacros> macroParams {};
    float midiVelocity = 0.0f, modWheel = 0.0f;
    int notesHeld = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OrreryProcessor)
};
