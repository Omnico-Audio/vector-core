#include "ApepProcessor.h"
#include "ApepEditor.h"

using namespace apep;

ApepProcessor::ApepProcessor()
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
    startTimerHz (4);
}

void ApepProcessor::timerCallback()
{
    if (engine.latencySamples() != getLatencySamples()) setLatencySamples (engine.latencySamples());
}

juce::AudioProcessorValueTreeState::ParameterLayout ApepProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "x", 1 }, "Puck X", 0.0f, 1.0f, 0.5f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "y", 1 }, "Puck Y", 0.0f, 1.0f, 0.5f));
    for (int i = 0; i < vc::kNumMacros; ++i)
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { macroId (i), 1 }, "Macro " + juce::String (i + 1), 0.0f, 1.0f, 0.0f));
    return layout;
}

bool ApepProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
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

void ApepProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    core().setHostPosition (xParam->load(), yParam->load());
    engine.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (engine.latencySamples());
}

void ApepProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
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

bool ApepProcessor::cellOf (int param, int& cell, int& setting) const
{
    auto& e = const_cast<ApepEngine&> (engine);
    for (int k = 0; k < kCells; ++k)
        for (int s = 0; s < kCellSettings; ++s)
            if (e.cellParams (k).id[size_t (s)] == param) { cell = k; setting = s; return true; }
    return false;
}

static juce::String cellName (int k)
{
    return juce::String (k / kPaths + 1) + (k % kPaths == 0 ? "T" : "B");
}

ui::ParamText ApepProcessor::describe (int param, float norm)
{
    auto& c = core();
    const auto& spec = c.spec (param);
    const float v = spec.toPlain (norm);
    auto db = [] (float x) { return (x > 0.0f ? "+" : "") + juce::String (x, 1) + " dB"; };
    auto hz = [] (float f) { return f >= 1000.0f ? juce::String (f / 1000.0f, 2) + " kHz" : juce::String (f, f < 10.0f ? 2 : 0) + " Hz"; };
    auto onOff = [] (float x) { return juce::String (x >= 0.5f ? "On" : "Off"); };
    const auto& ids = engine.paramIds();

    int cell, setting;
    if (cellOf (param, cell, setting))
    {
        juce::String value;
        switch (setting)
        {
            case cHp: case cLp: case cTone: value = hz (v); break;
            case cCurveA: case cCurveB: case cCurveC: case cCurveD: value = kCurveNames[juce::jlimit (0, kNumCurves - 1, spec.toIndex (norm))]; break;
            case cMorph:
            {
                const float pos = v * 3.0f; const int i = juce::jmin (2, int (pos));
                const char* letters = "ABCD";
                value = juce::String::charToString (letters[i]) + " > " + juce::String::charToString (letters[i + 1]) + " "
                        + juce::String (int (std::lround ((pos - float (i)) * 100.0f))) + "%";
                break;
            }
            case cDrive: case cLevel: value = (setting == cLevel && v <= -47.9f) ? juce::String ("Off") : db (v); break;
            case cModRate:
            {
                const int trackParam = engine.cellParams (cell).id[size_t (cTrack)];
                value = c.readTelemetry()->finalNorm[size_t (trackParam)] >= 0.5f ? juce::String (v, 0) + "% of pitch" : hz (v);
                break;
            }
            case cTrack: case cRefilter: value = onOff (v); break;
            case cTune:
            {
                static const char* notes[12] = { "A", "A#", "B", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#" };
                const int semis = int (std::lround (v));
                const int octave = 1 + (semis + 9) / 12;
                value = juce::String (notes[semis % 12]) + juce::String (octave) + " (" + juce::String (55.0 * std::exp2 (semis / 12.0), 0) + " Hz)";
                break;
            }
            case cCrossSrc: { const int src = int (std::lround (v)); value = src == 0 ? juce::String ("None") : "Cell " + cellName (src - 1); break; }
            case cCrossMode: value = kCrossModeNames[juce::jlimit (0, 2, spec.toIndex (norm))]; break;
            case cWidth: value = juce::String (int (std::lround (v * 100.0f))) + "%"; break;
            case cBias: case cCrossAmt: value = juce::String (v, 2); break;
            default: value = juce::String (int (std::lround (v * 100.0f))) + "%"; break;
        }
        return { spec.name, value, spec.help };
    }

    juce::String value;
    if (param == ids.gridMode) value = kGridModeNames[juce::jlimit (0, 2, spec.toIndex (norm))];
    else if (param == ids.oversample) value = juce::String (kOversampleFactors[juce::jlimit (0, 4, spec.toIndex (norm))]) + "x";
    else if (param == ids.latencyMode) { const char* m[3] = { "Zero", "Lookahead", "Linear phase" }; value = m[juce::jlimit (0, 2, spec.toIndex (norm))]; }
    else if (param == ids.truePeak || param == ids.delta || param == ids.matchLoudness) value = onOff (v);
    else if (param == ids.clipDrive || param == ids.tilt) value = db (v);
    else if (param == ids.ceiling) value = juce::String (v, 1) + " dBFS";
    else if (param == ids.monoBelow) value = hz (v);
    else if (param == ids.splitLength) value = juce::String (v, 0) + " ms";
    else return Host::describe (param, norm);
    return { spec.name, value, spec.help };
}

juce::AudioProcessorEditor* ApepProcessor::createEditor() { return new ApepEditor (*this); }

void ApepProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    {
        const juce::ScopedLock sl (editLock);
        xml->createNewChildElement ("VectorCore")->setAttribute ("data", juce::String (core().serialize()));
    }
    copyXmlToBinary (*xml, destData);
}

void ApepProcessor::setStateInformation (const void* data, int sizeInBytes)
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

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ApepProcessor(); }
