#include "PleiadicProcessor.h"
#include "PleiadicEditor.h"

using namespace pleiadic;

PleiadicProcessor::PleiadicProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      engine (std::make_unique<PleiadicEngine>()),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    xParam = apvts.getRawParameterValue ("x");
    yParam = apvts.getRawParameterValue ("y");
    for (int i = 0; i < vc::kNumMacros; ++i) macroParams[size_t (i)] = apvts.getRawParameterValue (macroId (i));
    engine->loadDemoPatch();
}

juce::AudioProcessorValueTreeState::ParameterLayout PleiadicProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "x", 1 }, "Puck X", 0.0f, 1.0f, 0.5f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "y", 1 }, "Puck Y", 0.0f, 1.0f, 0.5f));
    for (int i = 0; i < vc::kNumMacros; ++i)
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { macroId (i), 1 }, "Macro " + juce::String (i + 1), 0.0f, 1.0f, 0.0f));
    return layout;
}

bool PleiadicProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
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

void PleiadicProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    core().setHostPosition (xParam->load(), yParam->load());
    engine->prepare (sampleRate, samplesPerBlock);
}

void PleiadicProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    vc::Transport t;
    t.sampleRate = getSampleRate();
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            t.bpm = pos->getBpm().orFallback (120.0);
            t.ppqPosition = pos->getPpqPosition().orFallback (0.0);
            t.isPlaying = pos->getIsPlaying();
        }

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn()) { ++notesHeld; midiVelocity = m.getFloatVelocity(); core().noteOn(); }
        else if (m.isNoteOff()) notesHeld = juce::jmax (0, notesHeld - 1);
        else if (m.isAllNotesOff() || m.isAllSoundOff()) notesHeld = 0;
        else if (m.isControllerOfType (1)) modWheel = float (m.getControllerValue()) / 127.0f;
    }
    midi.clear();

    auto& c = core();
    c.setHostPosition (xParam->load(), yParam->load());
    for (int i = 0; i < vc::kNumMacros; ++i) c.setMacro (i, macroParams[size_t (i)]->load());
    c.setMidi (notesHeld > 0, midiVelocity, modWheel);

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

    engine->process (buffer.getArrayOfWritePointers(), mainChannels, n, scPtr, scChannels, t);
    for (int ch = mainChannels; ch < getTotalNumOutputChannels(); ++ch) buffer.clear (ch, 0, n);
}

ui::ParamText PleiadicProcessor::describe (int param, float norm)
{
    auto& c = core();
    const auto& spec = c.spec (param);
    const float v = spec.toPlain (norm);
    const auto& ids = engine->paramIds();
    auto pct = [] (float x) { return juce::String (int (std::lround (x * 100.0f))) + "%"; };
    auto idx = [&] (int n) { return juce::jlimit (0, n - 1, spec.toIndex (norm)); };
    const auto& d = ids.d;

    juce::String value;
    if (param == d[dGrid]) value = kGridNames[idx (kNumGrids)];
    else if (param == d[dSlice]) value = kSliceNames[idx (kNumSlices)];
    else if (param == d[dHold]) { const int n = int (std::lround (v)); value = juce::String (n) + (n == 1 ? " step" : " steps"); }
    else if (param == d[dShrink]) value = v >= 0.999f ? juce::String ("None") : "x" + juce::String (v, 2) + " per repeat";
    else if (param == d[dDecay]) value = v >= 0.999f ? juce::String ("None") : juce::String (20.0f * std::log10 (v), 1) + " dB per repeat";
    else if (param == d[dRange]) value = juce::String (v, v < 1.0f ? 2 : 1) + " beats";
    else if (param == d[dPitchRange]) { const int n = int (std::lround (v)); value = "+/- " + juce::String (n) + (n == 1 ? " step" : " steps"); }
    else if (param == d[dRamp]) value = v < 0.0f ? (v <= -0.99f ? juce::String ("Stop") : "To " + pct (1.0f + v) + " speed") : "To " + pct (1.0f + v) + " speed";
    else if (param == d[dGrainSize]) value = juce::String (v, 0) + " ms";
    else if (param == d[dEntropy]) value = std::fabs (v - 0.5f) < 0.01f ? juce::String ("As set") : (v < 0.5f ? "Calmer " : "Wilder ") + pct (std::fabs (v - 0.5f) * 2.0f);
    else if (param == d[dRepeat] || param == d[dReverse] || param == d[dScramble] || param == d[dPitch] || param == d[dRampChance]
             || param == d[dGate] || param == d[dRelease] || param == d[dGrain] || param == d[dSpread]) value = pct (v);
    else if (param == ids.seed) value = "#" + juce::String (int (std::lround (v)));
    else if (param == ids.pattern) value = kPatternNames[idx (kNumPatterns)];
    else if (param == ids.map) value = idx (2) == 1 ? "On" : "Off";
    else if (param == ids.mapRange) value = juce::String (v, 1) + " beats";
    else if (param == ids.ghosts) { const int n = idx (kMaxGhosts + 1); value = n == 0 ? juce::String ("Off") : juce::String (n); }
    else if (param == ids.ghostDelay) value = kGhostDelayNames[idx (kNumGhostDelays)];
    else if (param == ids.ghostLevel) value = juce::String (v, 1) + " dB";
    else if (param == ids.fltTone) value = std::fabs (v) < 0.01f ? juce::String ("Open") : (v < 0 ? "Low-pass " : "High-pass ") + pct (std::fabs (v));
    else if (param == ids.fltMode || param == ids.crushMode || param == ids.dlyMode || param == ids.difMode) value = kTailNames[idx (3)];
    else if (param == ids.dlyTime) value = vc::kDivisionNames[juce::jlimit (0, vc::kNumDivisions - 1, spec.toIndex (norm) + 7)];
    else if (param == ids.crush)
    {
        const float bits = 16.0f - 13.0f * v, step = 1.0f + 31.0f * v * v;
        value = juce::String (bits, 1) + " bits, 1/" + juce::String (step, 1) + " rate";
    }
    else if (param == ids.motion) value = v < 0.001f ? juce::String ("Off") : pct (v);
    else if (param == ids.recursion || param == ids.fltRes || param == ids.fltBlend || param == ids.crushBlend || param == ids.dlyBlend
             || param == ids.dlyFb || param == ids.difSize || param == ids.difDecay || param == ids.difBlend) value = pct (v);
    else return Host::describe (param, norm);
    return { spec.name, value, spec.help };
}

juce::AudioProcessorEditor* PleiadicProcessor::createEditor() { return new PleiadicEditor (*this); }

void PleiadicProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    {
        const juce::ScopedLock sl (editLock);
        xml->createNewChildElement ("VectorCore")->setAttribute ("data", juce::String (core().serialize()));
    }
    copyXmlToBinary (*xml, destData);
}

void PleiadicProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml == nullptr) return;
    if (auto* coreXml = xml->getChildByName ("VectorCore"))
    {
        const juce::ScopedLock sl (editLock);
        core().deserialize (coreXml->getStringAttribute ("data").toStdString());
        xml->removeChildElement (coreXml, true);
    }
    if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PleiadicProcessor(); }
