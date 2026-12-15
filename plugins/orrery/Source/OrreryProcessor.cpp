#include "OrreryProcessor.h"
#include "OrreryEditor.h"

using namespace orrery;

OrreryProcessor::OrreryProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    xParam = apvts.getRawParameterValue ("x");
    yParam = apvts.getRawParameterValue ("y");
    for (int i = 0; i < vc::kNumMacros; ++i) macroParams[size_t (i)] = apvts.getRawParameterValue (macroId (i));
    engine.loadDemoPatch();
}

juce::AudioProcessorValueTreeState::ParameterLayout OrreryProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "x", 1 }, "Puck X", 0.0f, 1.0f, 0.5f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "y", 1 }, "Puck Y", 0.0f, 1.0f, 0.5f));
    for (int i = 0; i < vc::kNumMacros; ++i)
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { macroId (i), 1 }, "Macro " + juce::String (i + 1), 0.0f, 1.0f, 0.0f));
    return layout;
}

bool OrreryProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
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

void OrreryProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    core().setHostPosition (xParam->load(), yParam->load());
    engine.prepare (sampleRate, samplesPerBlock);
}

void OrreryProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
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

    engine.process (buffer.getArrayOfWritePointers(), mainChannels, n, scPtr, scChannels, t);
    for (int ch = mainChannels; ch < getTotalNumOutputChannels(); ++ch) buffer.clear (ch, 0, n);
}

bool OrreryProcessor::slotOf (int param, int& lane, int& slot, int& setting) const
{
    auto& e = const_cast<OrreryEngine&> (engine);
    for (int l = 0; l < kLanes; ++l)
        for (int s = 0; s < kSlots; ++s)
        {
            const auto& sl = e.slot (l, s);
            if (sl.typeParam == param) { lane = l; slot = s; setting = -1; return true; }
            if (sl.mixParam == param) { lane = l; slot = s; setting = kSlotParams; return true; }
            for (int k = 0; k < kSlotParams; ++k)
                if (sl.params[size_t (k)] == param) { lane = l; slot = s; setting = k; return true; }
        }
    return false;
}

// Slot settings mean different things per module: name, value and help follow
// the module currently in the slot (as the snapshot being edited sets it).
ui::ParamText OrreryProcessor::describe (int param, float norm)
{
    int lane, slot, setting;
    if (! slotOf (param, lane, slot, setting)) return Host::describe (param, norm);

    const auto& st = core().state();
    const int typeParam = engine.slot (lane, slot).typeParam;
    const int type = core().spec (typeParam).toIndex (st.isLocked[size_t (typeParam)] ? st.locked[size_t (typeParam)]
                                                                                        : st.values[size_t (st.editNode)][size_t (typeParam)]);
    const auto& info = kModuleInfo[juce::jlimit (0, kNumModuleTypes - 1, type)];
    const juce::String where = "L" + juce::String (lane + 1) + "." + juce::String (slot + 1) + " ";

    if (setting < 0)
        return { where + "Type", kModuleInfo[juce::jlimit (0, kNumModuleTypes - 1, core().spec (param).toIndex (norm))].name,
                 core().spec (param).help };
    if (setting == kSlotParams)
        return { where + "Mix", juce::String (int (std::lround (norm * 100.0f))) + "%", core().spec (param).help };
    if (setting >= info.numParams)
        return { where + "-", "", "Not used by " + juce::String (info.name) + "." };

    const juce::String name = info.params[setting];
    auto pct = [] (float v) { return juce::String (int (std::lround (v * 100.0f))) + "%"; };
    auto hz = [] (float f) { return f >= 1000.0f ? juce::String (f / 1000.0f, 2) + " kHz" : juce::String (f, f < 10.0f ? 2 : 1) + " Hz"; };
    juce::String value = pct (norm);
    switch (type)
    {
        case int (ModuleType::Chorus):
            if (setting == 0) value = hz (expMap (norm, 0.02f, 1000.0f));
            else if (setting == 2) value = juce::String (expMap (norm, 0.3f, 30.0f), 1) + " ms";
            else if (setting == 3) value = juce::String (int (std::lround (bipolar (norm) * 95.0f))) + "%";
            else if (setting == 4) value = juce::String (1 + stepMap (norm, 4));
            break;
        case int (ModuleType::Phaser):
        {
            static constexpr int stages[7] = { 2, 4, 8, 12, 16, 24, 32 };
            if (setting == 0) value = hz (expMap (norm, 0.02f, 1000.0f));
            else if (setting == 2) value = hz (expMap (norm, 60.0f, 8000.0f));
            else if (setting == 3) value = juce::String (int (std::lround (bipolar (norm) * 90.0f))) + "%";
            else if (setting == 4) value = juce::String (stages[stepMap (norm, 7)]);
            break;
        }
        case int (ModuleType::Shifter):
            if (setting == 0) { const float b = bipolar (norm); value = (b >= 0 ? "+" : "-") + hz (2000.0f * std::fabs (b * b * b)); }
            else if (setting == 2) value = juce::String (expMap (norm, 1.0f, 500.0f), 0) + " ms";
            else if (setting == 4) value = hz (expMap (norm, 500.0f, 18000.0f));
            break;
        case int (ModuleType::Filter):
        {
            static const char* types[5] = { "Low-pass", "Band-pass", "High-pass", "Comb", "Vowel" };
            if (setting == 0) value = types[stepMap (norm, 5)];
            else if (setting == 1) value = hz (expMap (norm, 20.0f, 20000.0f));
            break;
        }
        case int (ModuleType::Tremolo):
            if (setting == 0) value = hz (expMap (norm, 0.05f, 1000.0f));
            else if (setting == 3) value = norm < 0.02f ? juce::String ("Tremolo") : (norm > 0.98f ? juce::String ("Auto-pan") : pct (norm));
            break;
        case int (ModuleType::Width):
            if (setting == 0) value = juce::String (norm * 30.0f, 1) + " ms";
            else if (setting == 1) value = pct (norm * 2.0f);
            else if (setting == 2) value = hz (expMap (norm, 20.0f, 500.0f));
            break;
        case int (ModuleType::Ensemble):
            if (setting == 0) value = hz (expMap (norm, 0.1f, 10.0f));
            break;
        case int (ModuleType::BbdDelay):
            if (setting == 0) value = vc::kDivisionNames[stepMap (norm, vc::kNumDivisions)];
            else if (setting == 1) value = (bipolar (norm) >= 0 ? "+" : "") + juce::String (int (std::lround (bipolar (norm) * 50.0f))) + "%";
            else if (setting == 2) value = juce::String (int (std::lround (norm * 110.0f))) + "%";
            else if (setting == 3) value = juce::String (1 + stepMap (norm, 4)) + (stepMap (norm, 4) == 0 ? " chip" : " chips");
            else if (setting == 5) value = norm >= 0.5f ? "On" : "Off";
            break;
        default: break;
    }
    return { where + name, value, info.help[setting] };
}

juce::AudioProcessorEditor* OrreryProcessor::createEditor() { return new OrreryEditor (*this); }

void OrreryProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    {
        const juce::ScopedLock sl (editLock);
        xml->createNewChildElement ("VectorCore")->setAttribute ("data", juce::String (core().serialize()));
    }
    copyXmlToBinary (*xml, destData);
}

void OrreryProcessor::setStateInformation (const void* data, int sizeInBytes)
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

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new OrreryProcessor(); }
