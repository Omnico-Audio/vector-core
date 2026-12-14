#include "PluginProcessor.h"
#include "PluginEditor.h"

VectorTestProcessor::VectorTestProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    xParam = apvts.getRawParameterValue ("x");
    yParam = apvts.getRawParameterValue ("y");
    for (int i = 0; i < vc::kNumMacros; ++i)
        macroParams[size_t (i)] = apvts.getRawParameterValue (macroId (i));
    engine.loadDemoPatch();
}

juce::AudioProcessorValueTreeState::ParameterLayout VectorTestProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "x", 1 }, "Puck X", 0.0f, 1.0f, 0.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "y", 1 }, "Puck Y", 0.0f, 1.0f, 0.0f));
    for (int i = 0; i < vc::kNumMacros; ++i)
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { macroId (i), 1 },
                                                                 "Macro " + juce::String (i + 1), 0.0f, 1.0f, 0.0f));
    return layout;
}

bool VectorTestProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    if (layouts.getMainInputChannelSet() != out) return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void VectorTestProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    core().setHostPosition (xParam->load(), yParam->load());
    engine.prepare (sampleRate, samplesPerBlock);
}

void VectorTestProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    // Transport
    vc::Transport t;
    t.sampleRate = getSampleRate();
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            t.bpm = pos->getBpm().orFallback (120.0);
            t.ppqPosition = pos->getPpqPosition().orFallback (0.0);
            t.isPlaying = pos->getIsPlaying();
        }

    // MIDI: notes retrigger flagged sources, velocity and mod wheel are sources.
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn()) { ++notesHeld; midiVelocity = m.getFloatVelocity(); core().noteOn(); }
        else if (m.isNoteOff()) notesHeld = juce::jmax (0, notesHeld - 1);
        else if (m.isAllNotesOff() || m.isAllSoundOff()) notesHeld = 0;
        else if (m.isControllerOfType (1)) modWheel = float (m.getControllerValue()) / 127.0f;
    }
    midiGate = notesHeld > 0;
    midi.clear();

    auto& c = core();
    c.setHostPosition (xParam->load(), yParam->load());
    for (int i = 0; i < vc::kNumMacros; ++i) c.setMacro (i, macroParams[size_t (i)]->load());
    c.setMidi (midiGate, midiVelocity, modWheel);

    // Main bus is the first channels of the buffer; the sidechain follows the
    // main input. Raw pointers only, so nothing here allocates.
    const int mainChannels = juce::jmin (getMainBusNumOutputChannels(), buffer.getNumChannels());
    const float* const* scPtr = nullptr;
    int scChannels = 0;
    if (getBusCount (true) > 1)
        if (auto* scBus = getBus (true, 1); scBus != nullptr && scBus->isEnabled() && scBus->getNumberOfChannels() > 0)
        {
            const int first = scBus->getChannelIndexInProcessBlockBuffer (0);
            if (first + scBus->getNumberOfChannels() <= buffer.getNumChannels())
            {
                scPtr = buffer.getArrayOfReadPointers() + first;
                scChannels = scBus->getNumberOfChannels();
            }
        }

    engine.process (buffer.getArrayOfWritePointers(), mainChannels, n, scPtr, scChannels, t);

    for (int ch = mainChannels; ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, n);
}

juce::AudioProcessorEditor* VectorTestProcessor::createEditor()
{
    return new VectorTestEditor (*this);
}

void VectorTestProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    {
        const juce::ScopedLock sl (editLock);
        auto* coreXml = xml->createNewChildElement ("VectorCore");
        coreXml->setAttribute ("data", juce::String (core().serialize()));
    }
    copyXmlToBinary (*xml, destData);
}

void VectorTestProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml == nullptr) return;
    if (auto* coreXml = xml->getChildByName ("VectorCore"))
    {
        const juce::ScopedLock sl (editLock);
        core().deserialize (coreXml->getStringAttribute ("data").toStdString());
        xml->removeChildElement (coreXml, true);
    }
    if (xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VectorTestProcessor();
}
